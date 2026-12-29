/*
 * gb_x11.c - octc GUI platform backend for X11 without libX11/libxcb.
 *
 * Speaks the X11 wire protocol directly over a Unix/TCP socket so that compiled programs can be
 * linked fully statically (musl). Implements the "backend contract" of octgui.h. Amalgamated
 * into one translation unit: everything is static, private helpers are prefixed gbx_.
 */
#if !defined(_WIN32) && !defined(__APPLE__)

#ifndef OCTGUI_H
#include "octgui.h"
#endif

#include <stdarg.h>
#include <stddef.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

static int gbx_resolve(const char *host, char *out, size_t n);

#ifndef MSG_NOSIGNAL
#define GBX_MSG_NOSIGNAL 0
#else
#define GBX_MSG_NOSIGNAL MSG_NOSIGNAL
#endif

struct gb_win {
  struct gb_win *next;
  uint32_t id, gc;
  void *user;
  int w, h;             /* current client size, device px */
  int x, y;             /* client top-left in root coordinates, device px */
  int raw_x, raw_y;     /* last raw (parent relative) ConfigureNotify position */
  int have_raw;
  int last_ox, last_oy; /* last reported Octave-convention position (logical) */
  int resizable, minw, minh; /* minw/minh logical */
  int mapped;
  int cursor;
  int focused;
};

static struct {
  int init_done, ok;           /* ok: connected */
  int fd, dead, dead_notified;
  int debug;
  /* output */
  uint8_t *obuf;
  size_t olen, ocap;
  /* input */
  uint8_t *rbuf;
  size_t roff, rlen, rcap;
  uint8_t *rep;
  size_t replen;
  int rep_have;
  unsigned rep_seq;
  int err_have;
  unsigned err_seq;
  unsigned seq;
  /* event queue (32-byte events) */
  uint8_t (*q)[32];
  size_t qhead, qtail, qcap;
  /* server info */
  uint32_t rid_base, rid_mask, rid_next;
  int rid_shift;
  unsigned maxreq;             /* words */
  int img_msb;
  int min_kc, max_kc;
  uint32_t root, root_visual, visual, cmap;
  int root_depth, depth;
  int custom_visual;
  uint32_t rmask, gmask, bmask;
  int fast;                    /* straight memcpy of 0xAARRGGBB */
  int sw_px, sh_px;            /* screen size in device px */
  int sw_mm, sh_mm;            /* and in millimetres */
  double scale;
  /* atoms */
  uint32_t a_protocols, a_delete, a_netname, a_utf8, a_active;
  /* keyboard */
  uint32_t *kmap;
  int kpk;
  /* cursors */
  uint32_t cursor_font;
  uint32_t cursors[4];
  /* windows */
  gb_win *wins;
  /* double click */
  uint32_t dc_time;
  int dc_x, dc_y, dc_button;
  /* scratch */
  uint8_t *tmp;
  size_t tmpcap;
} gbx_g = { 0 };

#define G gbx_g

static void gbx_dbg(const char *fmt, ...) {
  va_list ap;
  if (!G.debug) return;
  fputs("[gb_x11] ", stderr);
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fputc('\n', stderr);
}

/* ------------------------------------------------------------------ byte helpers */

static void gbx_p16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void gbx_p32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static unsigned gbx_u16(const uint8_t *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static int gbx_s16(const uint8_t *p) { return (int16_t)gbx_u16(p); }
static uint32_t gbx_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t gbx_now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void gbx_sleep_ms(int ms) {
  if (ms > 0) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
  }
}

/* ------------------------------------------------------------------ transport */

static void gbx_die(void) {
  if (G.fd >= 0) close(G.fd);
  G.fd = -1;
  G.dead = 1;
  G.olen = 0;
}

static void gbx_write_all(const uint8_t *p, size_t n) {
  size_t off = 0;
  while (off < n && G.fd >= 0) {
    ssize_t r = send(G.fd, p + off, n - off, GBX_MSG_NOSIGNAL);
    if (r < 0) {
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        struct pollfd pf;
        pf.fd = G.fd; pf.events = POLLOUT; pf.revents = 0;
        poll(&pf, 1, 1000);
        continue;
      }
      gbx_dbg("send failed: %s", strerror(errno));
      gbx_die();
      return;
    }
    off += (size_t)r;
  }
}

static void gbx_flush(void) {
  if (G.olen && G.fd >= 0) gbx_write_all(G.obuf, G.olen);
  G.olen = 0;
}

static void gbx_send(const void *data, size_t n) {
  if (G.fd < 0 || n == 0) return;
  if (G.olen + n > G.ocap) {
    gbx_flush();
    if (G.fd < 0) return;
    if (n > G.ocap) { gbx_write_all((const uint8_t *)data, n); return; }
  }
  memcpy(G.obuf + G.olen, data, n);
  G.olen += n;
}

/* A request is counted when its header is sent. */
static void gbx_count(void) { G.seq = (G.seq + 1) & 0xffffu; }

static int gbx_pump(int timeout_ms) {
  struct pollfd pf;
  ssize_t n;
  int r;
  if (G.fd < 0) return -1;
  pf.fd = G.fd; pf.events = POLLIN; pf.revents = 0;
  r = poll(&pf, 1, timeout_ms);
  if (r < 0) {
    if (errno == EINTR) return 0;
    gbx_die();
    return -1;
  }
  if (r == 0) return 0;
  if (!(pf.revents & POLLIN)) {
    if (pf.revents & (POLLERR | POLLHUP | POLLNVAL)) { gbx_die(); return -1; }
    return 0;
  }
  if (G.roff == G.rlen) G.roff = G.rlen = 0;
  if (G.rcap - G.rlen < 16384) {
    if (G.roff > 0) {
      memmove(G.rbuf, G.rbuf + G.roff, G.rlen - G.roff);
      G.rlen -= G.roff; G.roff = 0;
    }
    if (G.rcap - G.rlen < 16384) {
      size_t nc = G.rcap ? G.rcap * 2 : 65536;
      uint8_t *nb = (uint8_t *)realloc(G.rbuf, nc);
      if (!nb) { gbx_die(); return -1; }
      G.rbuf = nb; G.rcap = nc;
    }
  }
  n = recv(G.fd, G.rbuf + G.rlen, G.rcap - G.rlen, 0);
  if (n > 0) { G.rlen += (size_t)n; return (int)n; }
  if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
  gbx_dbg("connection closed");
  gbx_die();
  return -1;
}

static void gbx_qpush(const uint8_t *ev) {
  if (G.qtail == G.qcap) { /* indices stay stable: dispatch iterates by index */
    size_t nc = G.qcap ? G.qcap * 2 : 256;
    uint8_t (*nq)[32] = (uint8_t (*)[32])realloc(G.q, nc * 32);
    if (!nq) return;
    G.q = nq; G.qcap = nc;
  }
  memcpy(G.q[G.qtail++], ev, 32);
}

/* Split the input stream into events (queued), errors (logged) and the awaited reply. */
static void gbx_parse(void) {
  for (;;) {
    size_t avail = G.rlen - G.roff;
    const uint8_t *p;
    size_t need = 32;
    if (avail < 32) break;
    p = G.rbuf + G.roff;
    if (p[0] == 1 || p[0] == 35) need += (size_t)gbx_u32(p + 4) * 4;
    if (avail < need) break;
    if (p[0] == 0) {
      G.err_have = 1;
      G.err_seq = gbx_u16(p + 2);
      gbx_dbg("X error code=%u seq=%u major=%u minor=%u value=0x%x", p[1], gbx_u16(p + 2),
              p[10], gbx_u16(p + 8), gbx_u32(p + 4));
    } else if (p[0] == 1) {
      uint8_t *nr = (uint8_t *)realloc(G.rep, need);
      if (nr) {
        G.rep = nr;
        memcpy(G.rep, p, need);
        G.replen = need;
        G.rep_have = 1;
        G.rep_seq = gbx_u16(p + 2);
      }
    } else if (p[0] != 35) {
      gbx_qpush(p);
    }
    G.roff += need;
  }
  if (G.roff == G.rlen) G.roff = G.rlen = 0;
}

/* Synchronous wait for the reply (or error) of request number seq16. */
static const uint8_t *gbx_wait(unsigned seq16) {
  int spins = 0;
  G.rep_have = 0;
  G.err_have = 0;
  gbx_flush();
  for (;;) {
    if (G.fd < 0) return NULL;
    gbx_parse();
    if (G.rep_have && G.rep_seq == seq16) return G.rep;
    if (G.err_have && G.err_seq == seq16) return NULL;
    if (gbx_pump(1000) == 0 && ++spins > 10) { gbx_dbg("timeout waiting for reply"); return NULL; }
  }
}

/* ------------------------------------------------------------------ requests */

static uint32_t gbx_newid(void) {
  uint32_t n = ++G.rid_next;
  return G.rid_base | ((n << G.rid_shift) & G.rid_mask);
}

static const uint8_t gbx_zero[4] = { 0, 0, 0, 0 };

static void gbx_send_padded(const void *d, size_t n) {
  gbx_send(d, n);
  if (n & 3) gbx_send(gbx_zero, 4 - (n & 3));
}

static uint32_t gbx_intern(const char *name) {
  size_t n = strlen(name);
  uint8_t h[8];
  const uint8_t *r;
  uint32_t a;
  h[0] = 16; h[1] = 0;
  gbx_p16(h + 2, (unsigned)(2 + (n + 3) / 4));
  gbx_p16(h + 4, (unsigned)n); h[6] = h[7] = 0;
  gbx_send(h, 8);
  gbx_send_padded(name, n);
  gbx_count();
  r = gbx_wait(G.seq);
  if (!r) return 0;
  a = gbx_u32(r + 8);
  return a;
}

static void gbx_prop(uint32_t win, uint32_t prop, uint32_t type, int fmt, const void *data, size_t units) {
  size_t bytes = units * (size_t)(fmt / 8), pad = (4 - (bytes & 3)) & 3;
  uint8_t h[24];
  memset(h, 0, sizeof h);
  h[0] = 18; h[1] = 0;
  gbx_p16(h + 2, (unsigned)((24 + bytes + pad) / 4));
  gbx_p32(h + 4, win); gbx_p32(h + 8, prop); gbx_p32(h + 12, type);
  h[16] = (uint8_t)fmt;
  gbx_p32(h + 20, (uint32_t)units);
  gbx_send(h, 24);
  gbx_send(data, bytes);
  if (pad) gbx_send(gbx_zero, pad);
  gbx_count();
}

static void gbx_prop32(uint32_t win, uint32_t prop, uint32_t type, const uint32_t *v, size_t n) {
  uint8_t buf[18 * 4];
  size_t i;
  if (n > 18) n = 18;
  for (i = 0; i < n; i++) gbx_p32(buf + 4 * i, v[i]);
  gbx_prop(win, prop, type, 32, buf, n);
}

static void gbx_set_title_props(uint32_t win, const char *utf8) {
  char lat[4001];
  size_t n = 0, i = 0, len = strlen(utf8);
  if (len > 4000) len = 4000;
  while (i < len && n < 4000) {
    unsigned char c = (unsigned char)utf8[i];
    if (c < 0x80) { lat[n++] = (char)c; i++; }
    else if ((c & 0xe0) == 0xc0 && i + 1 < len) {
      unsigned cp = ((unsigned)(c & 0x1f) << 6) | ((unsigned char)utf8[i + 1] & 0x3f);
      lat[n++] = cp < 256 ? (char)cp : '?';
      i += 2;
    } else {
      lat[n++] = '?';
      i++;
      while (i < len && ((unsigned char)utf8[i] & 0xc0) == 0x80) i++;
    }
  }
  gbx_prop(win, 39 /* WM_NAME */, 31 /* STRING */, 8, lat, n);
  gbx_prop(win, G.a_netname, G.a_utf8, 8, utf8, len);
}

static void gbx_set_hints(gb_win *w, int dw, int dh) {
  uint32_t v[18];
  uint32_t flags = 1u /*USPosition*/ | 2u /*USSize*/ | 16u /*PMinSize*/;
  int minw = (int)(w->minw * G.scale + 0.5), minh = (int)(w->minh * G.scale + 0.5);
  memset(v, 0, sizeof v);
  if (!w->resizable) {
    flags |= 32u /*PMaxSize*/;
    minw = dw; minh = dh;
    v[7] = (uint32_t)dw; v[8] = (uint32_t)dh;
  }
  if (minw < 1) minw = 1;
  if (minh < 1) minh = 1;
  v[0] = flags;
  v[1] = (uint32_t)w->x; v[2] = (uint32_t)w->y;
  v[3] = (uint32_t)dw; v[4] = (uint32_t)dh;
  v[5] = (uint32_t)minw; v[6] = (uint32_t)minh;
  gbx_prop32(w->id, 40 /* WM_NORMAL_HINTS */, 41 /* WM_SIZE_HINTS */, v, 18);
}

static void gbx_send_client_msg(uint32_t dest, uint32_t win, uint32_t type, const uint32_t d[5]) {
  uint8_t r[44];
  int i;
  memset(r, 0, sizeof r);
  r[0] = 25; r[1] = 0;
  gbx_p16(r + 2, 11);
  gbx_p32(r + 4, dest);
  gbx_p32(r + 8, 0x100000u | 0x80000u); /* SubstructureRedirect | SubstructureNotify */
  r[12] = 33; r[13] = 32;
  gbx_p32(r + 16, win);
  gbx_p32(r + 20, type);
  for (i = 0; i < 5; i++) gbx_p32(r + 24 + 4 * i, d[i]);
  gbx_send(r, 44);
  gbx_count();
}

static void gbx_configure(uint32_t win, unsigned mask, const int32_t *vals, int n) {
  uint8_t r[12 + 4 * 7];
  int i;
  memset(r, 0, sizeof r);
  r[0] = 12;
  gbx_p16(r + 2, (unsigned)(3 + n));
  gbx_p32(r + 4, win);
  gbx_p16(r + 8, mask);
  for (i = 0; i < n; i++) gbx_p32(r + 12 + 4 * i, (uint32_t)vals[i]);
  gbx_send(r, (size_t)(12 + 4 * n));
  gbx_count();
}

/* ------------------------------------------------------------------ keyboard */

static int gbx_fetch_keymap(void) {
  uint8_t r[8];
  const uint8_t *rep;
  size_t n;
  int count = G.max_kc - G.min_kc + 1;
  if (count <= 0) return 0;
  r[0] = 101; r[1] = 0;
  gbx_p16(r + 2, 2);
  r[4] = (uint8_t)G.min_kc; r[5] = (uint8_t)count; r[6] = r[7] = 0;
  gbx_send(r, 8);
  gbx_count();
  rep = gbx_wait(G.seq);
  if (!rep) return 0;
  G.kpk = rep[1];
  n = (size_t)gbx_u32(rep + 4);
  if (G.kpk <= 0 || n < (size_t)count * (size_t)G.kpk) { G.kpk = 0; return 0; }
  free(G.kmap);
  G.kmap = (uint32_t *)malloc((size_t)count * (size_t)G.kpk * 4);
  if (!G.kmap) { G.kpk = 0; return 0; }
  {
    int i;
    for (i = 0; i < count * G.kpk; i++) G.kmap[i] = gbx_u32(rep + 32 + 4 * (size_t)i);
  }
  return 1;
}

static int gbx_is_lower(uint32_t k) { return (k >= 'a' && k <= 'z') || (k >= 0xe0 && k <= 0xfe && k != 0xf7); }
static int gbx_is_upper(uint32_t k) { return (k >= 'A' && k <= 'Z') || (k >= 0xc0 && k <= 0xde && k != 0xd7); }
static uint32_t gbx_up(uint32_t k) { return gbx_is_lower(k) ? k - 0x20 : k; }
static uint32_t gbx_low(uint32_t k) { return gbx_is_upper(k) ? k + 0x20 : k; }

/* keysym honouring Shift/Lock/NumLock/AltGr; *base = unshifted keysym (lower-cased letters) */
static uint32_t gbx_keysym(int code, unsigned st, uint32_t *base) {
  const uint32_t *c;
  uint32_t k0, k1, sym;
  int shift = (st & 1) != 0, lock = (st & 2) != 0, num = (st & 16) != 0;
  *base = 0;
  if (!G.kmap || G.kpk <= 0 || code < G.min_kc || code > G.max_kc) return 0;
  c = G.kmap + (size_t)(code - G.min_kc) * (size_t)G.kpk;
  k0 = c[0];
  k1 = G.kpk > 1 ? c[1] : 0;
  if ((st & 0x80) && G.kpk >= 6 && c[4] != 0) { /* Mod5 = AltGr / level 3 */
    k0 = c[4];
    k1 = c[5];
  }
  if (k1 == 0) {
    if (gbx_is_lower(k0) || gbx_is_upper(k0)) { k1 = gbx_up(k0); k0 = gbx_low(k0); }
    else k1 = k0;
  }
  *base = gbx_low(k0);
  if (k1 >= 0xff80 && k1 <= 0xffbd && num) sym = shift ? k0 : k1;
  else if (!shift && !lock) sym = k0;
  else if (!shift && lock) sym = gbx_up(k0);
  else if (shift && !lock) sym = k1;
  else sym = gbx_low(k1);
  return sym;
}

static int gbx_utf8(uint32_t cp, char *o) {
  if (cp < 0x80) { o[0] = (char)cp; return 1; }
  if (cp < 0x800) { o[0] = (char)(0xc0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3f)); return 2; }
  if (cp < 0x10000) {
    o[0] = (char)(0xe0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
    o[2] = (char)(0x80 | (cp & 0x3f)); return 3;
  }
  o[0] = (char)(0xf0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
  o[2] = (char)(0x80 | ((cp >> 6) & 0x3f)); o[3] = (char)(0x80 | (cp & 0x3f));
  return 4;
}

/* keysym -> Unicode code point for printing keys, 0 if none */
static uint32_t gbx_cp(uint32_t k) {
  if (k >= 0x20 && k <= 0x7e) return k;
  if (k >= 0xa0 && k <= 0xff) return k;
  if (k >= 0x01000100 && k <= 0x0110ffff) return k - 0x01000000;
  if (k >= 0xffb0 && k <= 0xffb9) return '0' + (k - 0xffb0);
  switch (k) {
    case 0xff80: return ' ';
    case 0xffaa: return '*';
    case 0xffab: return '+';
    case 0xffac: return ',';
    case 0xffad: return '-';
    case 0xffae: return '.';
    case 0xffaf: return '/';
    case 0xffbd: return '=';
    case 0x20ac: return 0x20ac;
    default: return 0;
  }
}

static void gbx_keyname(uint32_t k, char *out, size_t n) {
  const char *s = NULL;
  char tmp[8];
  out[0] = 0;
  if (k >= 0xffbe && k <= 0xffc9) { snprintf(out, n, "f%u", (unsigned)(k - 0xffbe + 1)); return; }
  if (k >= 0xff91 && k <= 0xff94) { snprintf(out, n, "f%u", (unsigned)(k - 0xff91 + 1)); return; }
  switch (k) {
    case 0xff0d: case 0xff8d: s = "return"; break;
    case 0xff1b: s = "escape"; break;
    case 0xff08: s = "backspace"; break;
    case 0xffff: case 0xff9f: s = "delete"; break;
    case 0xff09: case 0xfe20: case 0xff89: s = "tab"; break;
    case 0x20: case 0xff80: s = "space"; break;
    case 0xff51: case 0xff96: s = "leftarrow"; break;
    case 0xff52: case 0xff97: s = "uparrow"; break;
    case 0xff53: case 0xff98: s = "rightarrow"; break;
    case 0xff54: case 0xff99: s = "downarrow"; break;
    case 0xff50: case 0xff95: s = "home"; break;
    case 0xff57: case 0xff9c: s = "end"; break;
    case 0xff55: case 0xff9a: s = "pageup"; break;
    case 0xff56: case 0xff9b: s = "pagedown"; break;
    case 0xff63: case 0xff9e: s = "insert"; break;
    case 0xffe1: case 0xffe2: s = "shift"; break;
    case 0xffe3: case 0xffe4: s = "control"; break;
    case 0xffe9: case 0xffea: s = "alt"; break;
    case 0xffe7: case 0xffe8: case 0xffeb: case 0xffec: s = "meta"; break;
    default: break;
  }
  if (s) { snprintf(out, n, "%s", s); return; }
  {
    uint32_t cp = gbx_cp(k);
    if (cp) {
      int l = gbx_utf8(cp, tmp);
      if ((size_t)l < n) { memcpy(out, tmp, (size_t)l); out[l] = 0; }
    }
  }
}

static void gbx_keytext(uint32_t k, char *out, size_t n) {
  char tmp[8];
  int l = 0;
  uint32_t cp;
  out[0] = 0;
  switch (k) {
    case 0xff0d: case 0xff8d: tmp[0] = '\r'; l = 1; break;
    case 0xff08: tmp[0] = '\b'; l = 1; break;
    case 0xff09: case 0xfe20: case 0xff89: tmp[0] = '\t'; l = 1; break;
    case 0xff1b: tmp[0] = '\x1b'; l = 1; break;
    default:
      cp = gbx_cp(k);
      if (cp >= 0x20) l = gbx_utf8(cp, tmp);
      break;
  }
  if (l > 0 && (size_t)l < n) { memcpy(out, tmp, (size_t)l); out[l] = 0; }
}

static int gbx_mods(unsigned st) {
  int m = 0;
  if (st & 1) m |= GB_MOD_SHIFT;
  if (st & 4) m |= GB_MOD_CTRL;
  if (st & 8) m |= GB_MOD_ALT;
  if (st & 64) m |= GB_MOD_META;
  return m;
}

/* ------------------------------------------------------------------ connection */

static int gbx_read_xauth(const char *dispnum, int local, uint8_t *cookie, size_t *clen) {
  char path[1024];
  const char *p = getenv("XAUTHORITY");
  FILE *f;
  uint8_t *buf;
  size_t len, off = 0;
  char host[256];
  int found = 0;
  if (!p || !*p) {
    const char *home = getenv("HOME");
    if (!home) return 0;
    snprintf(path, sizeof path, "%s/.Xauthority", home);
    p = path;
  }
  f = fopen(p, "rb");
  if (!f) return 0;
  buf = (uint8_t *)malloc(1 << 20);
  if (!buf) { fclose(f); return 0; }
  len = fread(buf, 1, 1 << 20, f);
  fclose(f);
  if (gethostname(host, sizeof host) != 0) host[0] = 0;
  host[sizeof host - 1] = 0;
  while (off + 2 <= len && !found) {
    unsigned fam = ((unsigned)buf[off] << 8) | buf[off + 1];
    size_t alen, nlen, klen, dlen;
    const uint8_t *a, *n, *k, *d;
    off += 2;
    if (off + 2 > len) break;
    alen = ((size_t)buf[off] << 8) | buf[off + 1]; off += 2;
    if (off + alen + 2 > len) break;
    a = buf + off; off += alen;
    nlen = ((size_t)buf[off] << 8) | buf[off + 1]; off += 2;
    if (off + nlen + 2 > len) break;
    n = buf + off; off += nlen;
    klen = ((size_t)buf[off] << 8) | buf[off + 1]; off += 2;
    if (off + klen + 2 > len) break;
    k = buf + off; off += klen;
    dlen = ((size_t)buf[off] << 8) | buf[off + 1]; off += 2;
    if (off + dlen > len) break;
    d = buf + off; off += dlen;
    if (klen != 18 || memcmp(k, "MIT-MAGIC-COOKIE-1", 18) != 0 || dlen > 64) continue;
    if (nlen != 0 && !(nlen == strlen(dispnum) && memcmp(n, dispnum, nlen) == 0)) continue;
    if (fam == 65535 /* wild */ ||
        (fam == 256 /* local */ && alen == strlen(host) && memcmp(a, host, alen) == 0) ||
        (fam == 0 /* internet */ && !local)) {
      memcpy(cookie, d, dlen);
      *clen = dlen;
      found = 1;
    }
  }
  free(buf);
  return found;
}

static int gbx_connect(const char *host, int dnum) {
  int fd = -1;
  int local = (host[0] == 0 || strcmp(host, "unix") == 0);
  if (local) {
    struct sockaddr_un sa;
    char name[108];
    size_t nl;
    snprintf(name, sizeof name, "/tmp/.X11-unix/X%d", dnum);
    nl = strlen(name);
#ifdef __linux__
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) {
      memset(&sa, 0, sizeof sa);
      sa.sun_family = AF_UNIX;
      memcpy(sa.sun_path + 1, name, nl);
      if (connect(fd, (struct sockaddr *)&sa, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + nl)) == 0)
        return fd;
      close(fd);
    }
#endif
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    memcpy(sa.sun_path, name, nl + 1);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0) return fd;
    close(fd);
    return -1;
  } else {
    /* TCP display. Resolution avoids getaddrinfo so static glibc builds link cleanly:
     * numeric IPv4/IPv6, "localhost" (ssh -X uses localhost:10.0) and /etc/hosts. */
    char addr[256];
    struct sockaddr_in s4;
    struct sockaddr_in6 s6;
    if (!gbx_resolve(host, addr, sizeof addr)) return -1;
    memset(&s4, 0, sizeof s4);
    memset(&s6, 0, sizeof s6);
    fd = -1;
    if (inet_pton(AF_INET, addr, &s4.sin_addr) == 1) {
      s4.sin_family = AF_INET;
      s4.sin_port = htons((unsigned short)(6000 + dnum));
      fd = socket(AF_INET, SOCK_STREAM, 0);
      if (fd >= 0 && connect(fd, (struct sockaddr *)&s4, sizeof s4) != 0) {
        close(fd);
        fd = -1;
      }
    } else if (inet_pton(AF_INET6, addr, &s6.sin6_addr) == 1) {
      s6.sin6_family = AF_INET6;
      s6.sin6_port = htons((unsigned short)(6000 + dnum));
      fd = socket(AF_INET6, SOCK_STREAM, 0);
      if (fd >= 0 && connect(fd, (struct sockaddr *)&s6, sizeof s6) != 0) {
        close(fd);
        fd = -1;
      }
    }
    return fd;
  }
}

static int gbx_ctz(uint32_t m) {
  int n = 0;
  if (!m) return 0;
  while (!(m & 1u)) { m >>= 1; n++; }
  return n;
}

static void gbx_load_scale(void) {
  uint8_t r[24];
  const uint8_t *rep;
  G.scale = 1.0;
  r[0] = 20; r[1] = 0;
  gbx_p16(r + 2, 6);
  gbx_p32(r + 4, G.root);
  gbx_p32(r + 8, 23 /* RESOURCE_MANAGER */);
  gbx_p32(r + 12, 31 /* STRING */);
  gbx_p32(r + 16, 0);
  gbx_p32(r + 20, 16384);
  gbx_send(r, 24);
  gbx_count();
  rep = gbx_wait(G.seq);
  if (rep && rep[1] == 8) {
    size_t n = gbx_u32(rep + 16), i;
    const char *s = (const char *)rep + 32;
    if (32 + n <= G.replen) {
      for (i = 0; i + 8 < n; i++) {
        if ((i == 0 || s[i - 1] == '\n') && strncmp(s + i, "Xft.dpi:", 8) == 0) {
          double dpi = atof(s + i + 8);
          if (dpi >= 48 && dpi < 1000) {
            double sc = (double)(long)(dpi / 96.0 * 4.0 + 0.5) / 4.0;
            G.scale = sc < 1.0 ? 1.0 : sc;
          }
          break;
        }
      }
    }
  }
}

static int gbx_setup(int fd, const uint8_t *cookie, size_t clen, int screen_no) {
  static const char aname[] = "MIT-MAGIC-COOKIE-1";
  uint8_t h[12];
  size_t an = clen ? sizeof aname - 1 : 0;
  size_t need, i, off, nfmt, nroots, vlen;
  const uint8_t *p;
  int found_fmt = 0;
  G.fd = fd;
  memset(h, 0, sizeof h);
  h[0] = 'l';
  gbx_p16(h + 2, 11);
  gbx_p16(h + 4, 0);
  gbx_p16(h + 6, (unsigned)an);
  gbx_p16(h + 8, (unsigned)clen);
  gbx_send(h, 12);
  if (an) {
    gbx_send_padded(aname, an);
    gbx_send_padded(cookie, clen);
  }
  gbx_flush();
  /* read header */
  for (i = 0; G.rlen - G.roff < 8 && i < 50; i++) if (gbx_pump(100) < 0) return 0;
  if (G.rlen - G.roff < 8) return 0;
  p = G.rbuf + G.roff;
  need = 8 + (size_t)gbx_u16(p + 6) * 4;
  for (i = 0; G.rlen - G.roff < need && i < 50; i++) if (gbx_pump(100) < 0) return 0;
  if (G.rlen - G.roff < need) return 0;
  p = G.rbuf + G.roff;
  if (p[0] != 1) {
    if (G.debug) gbx_dbg("setup refused: %.*s", (int)p[1], (const char *)p + 8);
    return 0;
  }
  G.rid_base = gbx_u32(p + 12);
  G.rid_mask = gbx_u32(p + 16);
  G.rid_shift = gbx_ctz(G.rid_mask);
  G.maxreq = gbx_u16(p + 26);
  vlen = gbx_u16(p + 24);
  nroots = p[28];
  nfmt = p[29];
  G.img_msb = (p[30] == 1);
  G.min_kc = p[34];
  G.max_kc = p[35];
  off = 40 + ((vlen + 3) & ~(size_t)3);
  {
    const uint8_t *fm = p + off;
    const uint8_t *sc;
    size_t s;
    int fmt_bpp[256];
    memset(fmt_bpp, 0, sizeof fmt_bpp);
    for (i = 0; i < nfmt; i++) fmt_bpp[fm[8 * i]] = fm[8 * i + 1];
    sc = fm + 8 * nfmt;
    if (nroots == 0) return 0;
    if ((size_t)screen_no >= nroots) screen_no = 0;
    for (s = 0; s < nroots; s++) {
      size_t nd = sc[39], d;
      const uint8_t *dp = sc + 40;
      if ((int)s == screen_no) {
        G.root = gbx_u32(sc);
        G.root_visual = gbx_u32(sc + 32);
        G.root_depth = sc[38];
        G.sw_px = (int)gbx_u16(sc + 20);
        G.sh_px = (int)gbx_u16(sc + 22);
        G.sw_mm = (int)gbx_u16(sc + 24);
        G.sh_mm = (int)gbx_u16(sc + 26);
      }
      for (d = 0; d < nd; d++) {
        int depth = dp[0];
        size_t nv = gbx_u16(dp + 2), v;
        const uint8_t *vp = dp + 8;
        if ((int)s == screen_no) {
          for (v = 0; v < nv; v++, vp += 24) {
            int cls = vp[4];
            uint32_t vid = gbx_u32(vp);
            int rank_new, rank_old;
            if (cls != 4 || (depth != 24 && depth != 32) || fmt_bpp[depth] != 32) continue;
            /* prefer the root visual, then depth 24 */
            rank_new = (vid == G.root_visual ? 2 : 0) + (depth == 24 ? 1 : 0);
            rank_old = !found_fmt ? -1 : ((G.visual == G.root_visual ? 2 : 0) + (G.depth == 24 ? 1 : 0));
            if (rank_new > rank_old) {
              G.visual = vid;
              G.depth = depth;
              G.rmask = gbx_u32(vp + 8);
              G.gmask = gbx_u32(vp + 12);
              G.bmask = gbx_u32(vp + 16);
              found_fmt = 1;
            }
          }
        }
        dp += 8 + 24 * nv;
      }
      if ((int)s == screen_no) {
        /* keep scanning only to validate; we stop here */
        break;
      }
      sc = dp;
    }
  }
  if (!found_fmt) { gbx_dbg("no 32bpp TrueColor visual"); return 0; }
  G.custom_visual = (G.visual != G.root_visual);
  G.fast = !G.img_msb && G.rmask == 0x00ff0000u && G.gmask == 0x0000ff00u && G.bmask == 0x000000ffu &&
           G.depth == 24;
  {
    const uint16_t one = 1;
    if (*(const uint8_t *)&one != 1) G.fast = 0; /* big-endian host */
  }
  G.roff += need;
  if (G.roff == G.rlen) G.roff = G.rlen = 0;
  return 1;
}

/* Map a display host name to a numeric address without the resolver library. */
static int gbx_resolve(const char *host, char *out, size_t n) {
  unsigned char tmp[16];
  FILE *f;
  char ln[512];
  if (inet_pton(AF_INET, host, tmp) == 1 || inet_pton(AF_INET6, host, tmp) == 1) {
    snprintf(out, n, "%s", host);
    return 1;
  }
  if (!strcmp(host, "localhost")) {
    snprintf(out, n, "127.0.0.1");
    return 1;
  }
  f = fopen("/etc/hosts", "r");
  if (!f) return 0;
  while (fgets(ln, sizeof ln, f)) {
    char *w[16];
    int nw = 0, i;
    char *q = ln;
    while (*q && nw < 16) {
      while (*q == ' ' || *q == '\t') q++;
      if (!*q || *q == '#' || *q == '\n' || *q == '\r') break;
      w[nw++] = q;
      while (*q && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r' && *q != '#') q++;
      if (*q == '#') { *q = 0; break; }
      if (*q) *q++ = 0;
    }
    for (i = 1; i < nw; i++)
      if (!strcmp(w[i], host)) {
        snprintf(out, n, "%s", w[0]);
        fclose(f);
        return 1;
      }
  }
  fclose(f);
  return 0;
}

static int gbx_open(void) {
  const char *disp = getenv("DISPLAY");
  const char *hv = getenv("OCTC_GUI");
  char host[256];
  const char *colon, *q;
  int dnum = 0, scr = 0, fd;
  char dispnum[16];
  uint8_t cookie[64];
  size_t clen = 0;
  int local, have_cookie;
  if (hv && strcmp(hv, "headless") == 0) return 0;
  if (!disp || !*disp) return 0;
  colon = strrchr(disp, ':');
  if (!colon || colon[1] < '0' || colon[1] > '9') return 0;
  if ((size_t)(colon - disp) >= sizeof host) return 0;
  memcpy(host, disp, (size_t)(colon - disp));
  host[colon - disp] = 0;
  q = colon + 1;
  dnum = atoi(q);
  while (*q >= '0' && *q <= '9') q++;
  if (*q == '.') scr = atoi(q + 1);
  snprintf(dispnum, sizeof dispnum, "%d", dnum);
  local = (host[0] == 0 || strcmp(host, "unix") == 0);
  fd = gbx_connect(host, dnum);
  if (fd < 0) { gbx_dbg("cannot connect to display %s", disp); return 0; }
  G.obuf = (uint8_t *)malloc((G.ocap = 65536));
  if (!G.obuf) { close(fd); return 0; }
  have_cookie = gbx_read_xauth(dispnum, local, cookie, &clen);
  if (!have_cookie) clen = 0;
  if (!gbx_setup(fd, cookie, clen, scr)) {
    if (G.fd >= 0) close(G.fd);
    G.fd = -1;
    return 0;
  }
  return 1;
}

/* ------------------------------------------------------------------ backend: init & info */

static int gb_init(void) {
  if (G.init_done) return G.ok;
  G.init_done = 1;
  G.fd = -1;
  G.scale = 1.0;
  G.debug = getenv("OCTC_GUI_DEBUG") != NULL;
  if (!gbx_open()) { G.ok = 0; return 0; }
  G.ok = 1;
  G.cursors[0] = G.cursors[1] = G.cursors[2] = G.cursors[3] = 0;
  G.a_protocols = gbx_intern("WM_PROTOCOLS");
  G.a_delete = gbx_intern("WM_DELETE_WINDOW");
  G.a_netname = gbx_intern("_NET_WM_NAME");
  G.a_utf8 = gbx_intern("UTF8_STRING");
  G.a_active = gbx_intern("_NET_ACTIVE_WINDOW");
  gbx_fetch_keymap();
  gbx_load_scale();
  if (G.custom_visual) {
    uint8_t r[16];
    G.cmap = gbx_newid();
    r[0] = 78; r[1] = 0;
    gbx_p16(r + 2, 4);
    gbx_p32(r + 4, G.cmap);
    gbx_p32(r + 8, G.root);
    gbx_p32(r + 12, G.visual);
    gbx_send(r, 16);
    gbx_count();
  }
  gbx_flush();
  if (G.fd < 0) { G.ok = 0; return 0; }
  gbx_dbg("connected: depth=%d visual=0x%x fast=%d scale=%.2f screen=%dx%d maxreq=%u", G.depth, G.visual,
          G.fast, G.scale, G.sw_px, G.sh_px, G.maxreq);
  return 1;
}

static void gb_screen_size(int *w, int *h) {
  gb_init();
  if (!G.ok) { *w = 1920; *h = 1080; return; }
  *w = (int)(G.sw_px / G.scale + 0.5);
  *h = (int)(G.sh_px / G.scale + 0.5);
}

static void gb_screen_mm(double *w, double *h) {
  gb_init();
  *w = G.ok ? G.sw_mm : 0;
  *h = G.ok ? G.sh_mm : 0;
}

static double gb_screen_scale(void) {
  gb_init();
  return G.ok ? G.scale : 1.0;
}

static double gb_scale(gb_win *w) {
  (void)w;
  return G.ok ? G.scale : 1.0;
}

/* ------------------------------------------------------------------ windows */

static gb_win *gbx_find(uint32_t id) {
  gb_win *w;
  for (w = G.wins; w; w = w->next) if (w->id == id) return w;
  return NULL;
}

static int gbx_dev(int logical) { return (int)(logical * G.scale + 0.5); }
static int gbx_log(int dev) { return (int)(dev / G.scale + (dev >= 0 ? 0.5 : -0.5)); }

static int gbx_clamp16(int v) { return v < -32768 ? -32768 : (v > 32767 ? 32767 : v); }

/* Octave position (logical; x = left, y = client bottom from screen bottom) -> X top-left, device px */
static void gbx_to_x(int x, int y, int dh, int *ox, int *oy) {
  double sh_log = G.sh_px / G.scale;
  *ox = gbx_dev(x);
  *oy = (int)((sh_log - y) * G.scale + 0.5) - dh;
}

static gb_win *gb_create(void *user, const char *title_utf8, int x, int y, int cw, int ch, int resizable,
                         int min_w, int min_h) {
  gb_win *w;
  uint8_t r[48];
  int nval, dw, dh, px, py;
  uint32_t mask, v[4];
  uint32_t delete_atom[1];
  if (!gb_init() || G.fd < 0) return NULL;
  w = (gb_win *)calloc(1, sizeof *w);
  if (!w) return NULL;
  dw = gbx_dev(cw < 1 ? 1 : cw);
  dh = gbx_dev(ch < 1 ? 1 : ch);
  gbx_to_x(x, y, dh, &px, &py);
  w->user = user;
  w->w = dw; w->h = dh;
  w->x = px; w->y = py;
  w->last_ox = x; w->last_oy = y;
  w->resizable = resizable;
  w->minw = min_w; w->minh = min_h;
  w->focused = 0;
  w->id = gbx_newid();
  w->gc = gbx_newid();
  /* CreateWindow */
  memset(r, 0, sizeof r);
  r[0] = 1;
  r[1] = (uint8_t)G.depth;
  gbx_p32(r + 4, w->id);
  gbx_p32(r + 8, G.root);
  gbx_p16(r + 12, (unsigned)gbx_clamp16(px));
  gbx_p16(r + 14, (unsigned)gbx_clamp16(py));
  gbx_p16(r + 16, (unsigned)dw);
  gbx_p16(r + 18, (unsigned)dh);
  gbx_p16(r + 20, 0);
  gbx_p16(r + 22, 1); /* InputOutput */
  gbx_p32(r + 24, G.visual);
  mask = 0x1u | 0x800u;
  nval = 0;
  v[nval++] = 0; /* background pixmap: None */
  if (G.custom_visual) { mask |= 0x8u; v[nval++] = 0; }
  v[nval++] = 1u | 2u | 4u | 8u | 0x20u | 0x40u | 0x8000u | 0x20000u | 0x200000u;
  if (G.custom_visual) { mask |= 0x2000u; v[nval++] = G.cmap; }
  gbx_p32(r + 28, mask);
  {
    int i;
    for (i = 0; i < nval; i++) gbx_p32(r + 32 + 4 * i, v[i]);
  }
  gbx_p16(r + 2, (unsigned)(8 + nval));
  gbx_send(r, (size_t)(32 + 4 * nval));
  gbx_count();
  /* CreateGC (no graphics-exposure events) */
  memset(r, 0, 20);
  r[0] = 55;
  gbx_p16(r + 2, 5);
  gbx_p32(r + 4, w->gc);
  gbx_p32(r + 8, w->id);
  gbx_p32(r + 12, 0x10000u);
  gbx_p32(r + 16, 0);
  gbx_send(r, 20);
  gbx_count();
  /* properties */
  gbx_set_title_props(w->id, title_utf8 ? title_utf8 : "");
  gbx_prop(w->id, 67 /* WM_CLASS */, 31, 8, "octc\0octc\0", 10);
  delete_atom[0] = G.a_delete;
  gbx_prop32(w->id, G.a_protocols, 4 /* ATOM */, delete_atom, 1);
  {
    uint32_t wmh[9] = { 1u /*InputHint*/, 1u, 0, 0, 0, 0, 0, 0, 0 };
    gbx_prop32(w->id, 35 /* WM_HINTS */, 35, wmh, 9);
  }
  gbx_set_hints(w, dw, dh);
  gbx_flush();
  w->next = G.wins;
  G.wins = w;
  return w;
}

static void gb_destroy(gb_win *w) {
  gb_win **pp;
  uint8_t r[8];
  if (!w) return;
  for (pp = &G.wins; *pp; pp = &(*pp)->next) {
    if (*pp == w) { *pp = w->next; break; }
  }
  if (G.fd >= 0) {
    r[0] = 60; /* FreeGC */
    r[1] = 0; gbx_p16(r + 2, 2); gbx_p32(r + 4, w->gc);
    gbx_send(r, 8); gbx_count();
    r[0] = 4; /* DestroyWindow */
    r[1] = 0; gbx_p16(r + 2, 2); gbx_p32(r + 4, w->id);
    gbx_send(r, 8); gbx_count();
    gbx_flush();
  }
  free(w);
}

static void gb_show(gb_win *w, int visible) {
  uint8_t r[8];
  if (!w || G.fd < 0) return;
  r[0] = visible ? 8 : 10; /* MapWindow / UnmapWindow */
  r[1] = 0; gbx_p16(r + 2, 2); gbx_p32(r + 4, w->id);
  gbx_send(r, 8); gbx_count();
  if (!visible && w->mapped) {
    /* ICCCM withdrawal: synthetic UnmapNotify to the root */
    uint8_t e[44];
    memset(e, 0, sizeof e);
    e[0] = 25; gbx_p16(e + 2, 11);
    gbx_p32(e + 4, G.root);
    gbx_p32(e + 8, 0x100000u | 0x80000u);
    e[12] = 18;
    gbx_p32(e + 16, G.root);
    gbx_p32(e + 20, w->id);
    gbx_send(e, 44); gbx_count();
  }
  w->mapped = visible ? 1 : 0;
  gbx_flush();
}

static void gb_set_title(gb_win *w, const char *title_utf8) {
  if (!w || G.fd < 0) return;
  gbx_set_title_props(w->id, title_utf8 ? title_utf8 : "");
  gbx_flush();
}

static void gb_set_geometry(gb_win *w, int x, int y, int cw, int ch) {
  int dw, dh, px, py;
  int32_t v[4];
  if (!w || G.fd < 0) return;
  dw = gbx_dev(cw < 1 ? 1 : cw);
  dh = gbx_dev(ch < 1 ? 1 : ch);
  gbx_to_x(x, y, dh, &px, &py);
  w->x = px; w->y = py;
  w->last_ox = x; w->last_oy = y;
  gbx_set_hints(w, dw, dh);
  v[0] = px; v[1] = py; v[2] = dw; v[3] = dh;
  gbx_configure(w->id, 0xfu, v, 4);
  gbx_flush();
}

static void gb_set_resizable(gb_win *w, int resizable, int min_w, int min_h) {
  if (!w || G.fd < 0) return;
  w->resizable = resizable;
  w->minw = min_w; w->minh = min_h;
  gbx_set_hints(w, w->w, w->h);
  gbx_flush();
}

static void gb_set_cursor(gb_win *w, int cursor) {
  static const unsigned glyph[4] = { 68, 152, 60, 150 };
  uint8_t r[32];
  if (!w || G.fd < 0) return;
  if (cursor < 0 || cursor > 3) cursor = 0;
  if (!G.cursors[cursor]) {
    if (!G.cursor_font) {
      G.cursor_font = gbx_newid();
      memset(r, 0, 16);
      r[0] = 45; gbx_p16(r + 2, 5);
      gbx_p32(r + 4, G.cursor_font);
      gbx_p16(r + 8, 6);
      gbx_send(r, 12);
      gbx_send("cursor", 6);
      gbx_send(gbx_zero, 2);
      gbx_count();
    }
    G.cursors[cursor] = gbx_newid();
    memset(r, 0, sizeof r);
    r[0] = 94; gbx_p16(r + 2, 8);
    gbx_p32(r + 4, G.cursors[cursor]);
    gbx_p32(r + 8, G.cursor_font);
    gbx_p32(r + 12, G.cursor_font);
    gbx_p16(r + 16, glyph[cursor]);
    gbx_p16(r + 18, glyph[cursor] + 1);
    /* foreground rgb (black) at 20,22,24; background rgb (white) at 26,28,30 */
    gbx_p16(r + 26, 0xffff); gbx_p16(r + 28, 0xffff); gbx_p16(r + 30, 0xffff);
    gbx_send(r, 32);
    gbx_count();
  }
  w->cursor = cursor;
  r[0] = 2; r[1] = 0; gbx_p16(r + 2, 4);
  gbx_p32(r + 4, w->id);
  gbx_p32(r + 8, 0x4000u);
  gbx_p32(r + 12, G.cursors[cursor]);
  gbx_send(r, 16);
  gbx_count();
  gbx_flush();
}

static void gb_raise(gb_win *w) {
  int32_t v[1];
  uint32_t d[5];
  if (!w || G.fd < 0) return;
  v[0] = 0; /* Above */
  gbx_configure(w->id, 0x40u, v, 1);
  d[0] = 1; d[1] = 0; d[2] = 0; d[3] = 0; d[4] = 0;
  gbx_send_client_msg(G.root, w->id, G.a_active, d);
  gbx_flush();
}

static void gb_beep(void) {
  uint8_t r[4];
  if (!G.ok || G.fd < 0) return;
  r[0] = 104; r[1] = 0; gbx_p16(r + 2, 1);
  gbx_send(r, 4); gbx_count();
  gbx_flush();
}

/* ------------------------------------------------------------------ presenting */

static uint32_t gbx_conv(uint32_t argb) {
  uint32_t r = (argb >> 16) & 0xff, g = (argb >> 8) & 0xff, b = argb & 0xff, v;
  int rs = gbx_ctz(G.rmask), gs = gbx_ctz(G.gmask), bs = gbx_ctz(G.bmask);
  int rb = 0, gb = 0, bb = 0;
  uint32_t m;
  for (m = G.rmask >> rs; m; m >>= 1) rb++;
  for (m = G.gmask >> gs; m; m >>= 1) gb++;
  for (m = G.bmask >> bs; m; m >>= 1) bb++;
  v = ((r >> (8 - rb)) << rs) | ((g >> (8 - gb)) << gs) | ((b >> (8 - bb)) << bs);
  if (G.depth == 32) v |= ~(G.rmask | G.gmask | G.bmask);
  return v;
}

static void gb_present(gb_win *w, const uint32_t *argb, int pw, int ph) {
  int dw, dh, y, rows, maxrows, cw;
  size_t limit;
  uint8_t h[24];
  if (!w || !argb || pw < 1 || ph < 1 || G.fd < 0) return;
  dw = w->w; dh = w->h;
  limit = (size_t)G.maxreq * 4;
  if (limit < 256) limit = 256;
  if (limit > (1u << 20)) limit = 1u << 20;
  limit -= 24;
  maxrows = (int)(limit / ((size_t)dw * 4));
  if (maxrows < 1) maxrows = 1;
  cw = pw < dw ? pw : dw;
  for (y = 0; y < dh; y += rows) {
    int direct, i;
    const uint8_t *data;
    rows = dh - y < maxrows ? dh - y : maxrows;
    direct = G.fast && pw == dw && y + rows <= ph;
    if (direct) {
      data = (const uint8_t *)(argb + (size_t)y * (size_t)pw);
    } else {
      size_t need = (size_t)rows * (size_t)dw * 4;
      uint32_t *dst;
      if (G.tmpcap < need) {
        uint8_t *nt = (uint8_t *)realloc(G.tmp, need);
        if (!nt) return;
        G.tmp = nt; G.tmpcap = need;
      }
      dst = (uint32_t *)(void *)G.tmp;
      for (i = 0; i < rows; i++) {
        int sy = y + i < ph ? y + i : ph - 1, x;
        const uint32_t *src = argb + (size_t)sy * (size_t)pw;
        uint32_t *d = dst + (size_t)i * (size_t)dw;
        if (G.fast) {
          memcpy(d, src, (size_t)cw * 4);
          for (x = cw; x < dw; x++) d[x] = src[pw - 1];
        } else {
          for (x = 0; x < dw; x++) {
            uint32_t v = gbx_conv(src[x < cw ? x : pw - 1]);
            uint8_t *o = (uint8_t *)&d[x];
            if (G.img_msb) { o[0] = (uint8_t)(v >> 24); o[1] = (uint8_t)(v >> 16); o[2] = (uint8_t)(v >> 8); o[3] = (uint8_t)v; }
            else { o[0] = (uint8_t)v; o[1] = (uint8_t)(v >> 8); o[2] = (uint8_t)(v >> 16); o[3] = (uint8_t)(v >> 24); }
          }
        }
      }
      data = G.tmp;
    }
    memset(h, 0, sizeof h);
    h[0] = 72; h[1] = 2; /* PutImage, ZPixmap */
    gbx_p16(h + 2, (unsigned)((24 + (size_t)rows * (size_t)dw * 4) / 4));
    gbx_p32(h + 4, w->id);
    gbx_p32(h + 8, w->gc);
    gbx_p16(h + 12, (unsigned)dw);
    gbx_p16(h + 14, (unsigned)rows);
    gbx_p16(h + 16, 0);
    gbx_p16(h + 18, (unsigned)y);
    h[20] = 0; h[21] = (uint8_t)G.depth;
    gbx_send(h, 24);
    gbx_send(data, (size_t)rows * (size_t)dw * 4);
    gbx_count();
    if (G.fd < 0) return;
  }
  gbx_flush();
}

/* ------------------------------------------------------------------ events */

static int gbx_peek_next(uint8_t **ev) {
  if (G.qhead + 1 >= G.qtail) {
    /* try to pull in whatever is already readable without blocking */
    if (G.fd >= 0 && gbx_pump(0) > 0) gbx_parse();
  }
  if (G.qhead + 1 < G.qtail) { *ev = G.q[G.qhead + 1]; return 1; }
  return 0;
}

static void gbx_translate_pos(gb_win *w) {
  uint8_t r[16];
  const uint8_t *rep;
  r[0] = 40; r[1] = 0; gbx_p16(r + 2, 4);
  gbx_p32(r + 4, w->id);
  gbx_p32(r + 8, G.root);
  gbx_p16(r + 12, 0); gbx_p16(r + 14, 0);
  gbx_send(r, 16);
  gbx_count();
  rep = gbx_wait(G.seq);
  if (rep) { w->x = gbx_s16(rep + 12); w->y = gbx_s16(rep + 14); }
}

/* Handle one queued event. Returns the number of gui_on_event calls made. */
static int gbx_dispatch(const uint8_t *p) {
  unsigned type = p[0] & 0x7fu;
  int synthetic = (p[0] & 0x80) != 0;
  gb_event e;
  gb_win *w;
  memset(&e, 0, sizeof e);
  switch (type) {
    case 2: case 3: { /* KeyPress / KeyRelease */
      unsigned st = gbx_u16(p + 28);
      uint32_t base, sym;
      w = gbx_find(gbx_u32(p + 12));
      if (!w) return 0;
      if (type == 3) {
        uint8_t *nx;
        if (gbx_peek_next(&nx) && (nx[0] & 0x7f) == 2 && nx[1] == p[1] && gbx_u32(nx + 4) == gbx_u32(p + 4))
          return 0; /* auto-repeat: the release is fake */
      }
      sym = gbx_keysym(p[1], st, &base);
      e.type = type == 2 ? GB_EV_KEY_DOWN : GB_EV_KEY_UP;
      e.x = gbx_log(gbx_s16(p + 24)); e.y = gbx_log(gbx_s16(p + 26));
      e.mods = gbx_mods(st);
      gbx_keyname((sym >= 0xff80 && sym <= 0xffbd) || sym >= 0xff00 ? sym : base, e.key, sizeof e.key);
      if (!e.key[0]) gbx_keyname(base, e.key, sizeof e.key);
      if (type == 2 && !(st & (4u | 8u | 64u))) gbx_keytext(sym, e.text, sizeof e.text);
      gui_on_event(w->user, &e);
      return 1;
    }
    case 4: case 5: { /* ButtonPress / ButtonRelease */
      unsigned b = p[1], st = gbx_u16(p + 28);
      int x, y;
      w = gbx_find(gbx_u32(p + 12));
      if (!w) return 0;
      x = gbx_log(gbx_s16(p + 24)); y = gbx_log(gbx_s16(p + 26));
      e.x = x; e.y = y; e.mods = gbx_mods(st);
      if (b >= 4 && b <= 7) {
        if (type == 4 && b <= 5) {
          e.type = GB_EV_WHEEL;
          e.wheel = b == 4 ? 1.0 : -1.0;
          gui_on_event(w->user, &e);
          return 1;
        }
        return 0;
      }
      if (b < 1 || b > 3) return 0;
      e.button = (int)b;
      if (type == 4) {
        uint32_t t = gbx_u32(p + 4);
        int dx = x - G.dc_x, dy = y - G.dc_y;
        e.type = GB_EV_MOUSE_DOWN;
        e.clicks = 1;
        if (G.dc_time && G.dc_button == (int)b && (uint32_t)(t - G.dc_time) <= 400u &&
            dx >= -4 && dx <= 4 && dy >= -4 && dy <= 4) {
          e.clicks = 2;
          G.dc_time = 0;
        } else {
          G.dc_time = t ? t : 1;
          G.dc_x = x; G.dc_y = y; G.dc_button = (int)b;
        }
      } else {
        e.type = GB_EV_MOUSE_UP;
      }
      gui_on_event(w->user, &e);
      return 1;
    }
    case 6: { /* MotionNotify */
      uint8_t *nx;
      w = gbx_find(gbx_u32(p + 12));
      if (!w) return 0;
      if (gbx_peek_next(&nx) && (nx[0] & 0x7f) == 6 && gbx_u32(nx + 12) == gbx_u32(p + 12)) return 0;
      e.type = GB_EV_MOUSE_MOVE;
      e.x = gbx_log(gbx_s16(p + 24)); e.y = gbx_log(gbx_s16(p + 26));
      e.mods = gbx_mods(gbx_u16(p + 28));
      gui_on_event(w->user, &e);
      return 1;
    }
    case 8: /* LeaveNotify */
      w = gbx_find(gbx_u32(p + 12));
      if (!w || p[1] == 2 /* Inferior */) return 0;
      e.type = GB_EV_LEAVE;
      e.x = gbx_log(gbx_s16(p + 24)); e.y = gbx_log(gbx_s16(p + 26));
      e.mods = gbx_mods(gbx_u16(p + 28));
      gui_on_event(w->user, &e);
      return 1;
    case 9: case 10: { /* FocusIn / FocusOut */
      int in = type == 9;
      w = gbx_find(gbx_u32(p + 4));
      if (!w) return 0;
      if (p[1] == 1 || p[1] == 4 || p[1] >= 5) return 0;
      if (p[8] != 0 && p[8] != 3) return 0;
      if (w->focused == in) return 0;
      w->focused = in;
      e.type = in ? GB_EV_FOCUS_IN : GB_EV_FOCUS_OUT;
      gui_on_event(w->user, &e);
      return 1;
    }
    case 12: /* Expose */
      w = gbx_find(gbx_u32(p + 4));
      if (!w || gbx_u16(p + 16) != 0) return 0;
      e.type = GB_EV_EXPOSE;
      gui_on_event(w->user, &e);
      return 1;
    case 22: { /* ConfigureNotify */
      int rx = gbx_s16(p + 16), ry = gbx_s16(p + 18);
      int nw = (int)gbx_u16(p + 20), nh = (int)gbx_u16(p + 22);
      int n = 0, ox, oy;
      w = gbx_find(gbx_u32(p + 8));
      if (!w) return 0;
      if (synthetic) {
        w->x = rx; w->y = ry;
      } else if (!w->have_raw || w->raw_x != rx || w->raw_y != ry) {
        w->raw_x = rx; w->raw_y = ry; w->have_raw = 1;
        gbx_translate_pos(w);
      }
      if (nw != w->w || nh != w->h) {
        w->w = nw; w->h = nh;
        e.type = GB_EV_RESIZE;
        e.w = gbx_log(nw); e.h = gbx_log(nh);
        gui_on_event(w->user, &e);
        n++;
        if (!gbx_find(gbx_u32(p + 8))) return n;
      }
      ox = gbx_log(w->x);
      oy = gbx_log((int)(G.sh_px - (w->y + w->h)));
      if (ox != w->last_ox || oy != w->last_oy) {
        w->last_ox = ox; w->last_oy = oy;
        memset(&e, 0, sizeof e);
        e.type = GB_EV_MOVE;
        e.x = ox; e.y = oy;
        gui_on_event(w->user, &e);
        n++;
      }
      return n;
    }
    case 33: /* ClientMessage */
      w = gbx_find(gbx_u32(p + 4));
      if (!w) return 0;
      if (gbx_u32(p + 8) == G.a_protocols && gbx_u32(p + 12) == G.a_delete) {
        e.type = GB_EV_CLOSE;
        gui_on_event(w->user, &e);
        return 1;
      }
      return 0;
    case 19: /* MapNotify */
      w = gbx_find(gbx_u32(p + 8));
      if (w) w->mapped = 1;
      return 0;
    case 18: /* UnmapNotify */
      w = gbx_find(gbx_u32(p + 8));
      if (w) w->mapped = 0;
      return 0;
    case 34: /* MappingNotify */
      if (p[4] != 2) gbx_fetch_keymap();
      return 0;
    default:
      return 0;
  }
}

static int gbx_drain(void) {
  int n = 0;
  while (G.qhead < G.qtail) {
    uint8_t ev[32];
    memcpy(ev, G.q[G.qhead], 32);
    n += gbx_dispatch(ev);
    G.qhead++;
  }
  G.qhead = G.qtail = 0;
  return n;
}

static void gbx_notify_dead(void) {
  gb_win *w;
  if (!G.dead || G.dead_notified) return;
  G.dead_notified = 1;
  for (w = G.wins; w; ) {
    gb_event e;
    gb_win *next = w->next;
    memset(&e, 0, sizeof e);
    e.type = GB_EV_CLOSE;
    gui_on_event(w->user, &e);
    w = next;
  }
}

static int gb_poll(double timeout_s) {
  uint32_t start, deadline_ms = 0;
  int infinite = timeout_s < 0, n = 0;
  if (!G.ok || G.fd < 0) {
    int ms = 0;
    if (G.ok && G.dead) { gbx_notify_dead(); return 0; }
    if (timeout_s > 0) ms = (int)(timeout_s * 1000.0);
    if (infinite) ms = 50;
    if (ms > 50) ms = 50;
    gbx_sleep_ms(ms);
    return 0;
  }
  gbx_flush();
  start = gbx_now_ms();
  if (!infinite) deadline_ms = (uint32_t)(timeout_s * 1000.0 + 0.5);
  for (;;) {
    int guard;
    gbx_parse();
    if (G.qhead >= G.qtail) {
      int wait;
      if (infinite) wait = 1000;
      else {
        uint32_t el = gbx_now_ms() - start;
        wait = el >= deadline_ms ? 0 : (int)(deadline_ms - el);
      }
      if (n == 0 && wait > 0) gbx_pump(wait);
      else gbx_pump(0);
      gbx_parse();
    }
    for (guard = 0; guard < 1000 && G.qhead < G.qtail; guard++) {
      n += gbx_drain();
      gbx_flush();
      if (G.fd < 0) break;
      if (gbx_pump(0) > 0) gbx_parse();
    }
    if (G.fd < 0) { gbx_notify_dead(); break; }
    if (n > 0) break;
    if (!infinite && gbx_now_ms() - start >= deadline_ms) break;
  }
  return n;
}

/* ------------------------------------------------------------------ file dialog */

static int gbx_which(const char *name, char *out, size_t outlen) {
  const char *path = getenv("PATH");
  const char *p;
  if (!path) path = "/usr/local/bin:/usr/bin:/bin";
  p = path;
  while (*p) {
    const char *e = strchr(p, ':');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l == 0) { p = e ? e + 1 : p + strlen(p); continue; }
    if (l + strlen(name) + 2 < outlen) {
      memcpy(out, p, l);
      out[l] = '/';
      strcpy(out + l + 1, name);
      if (access(out, X_OK) == 0) return 1;
    }
    if (!e) break;
    p = e + 1;
  }
  return 0;
}

static int gb_file_dialog(int save, const char *title, const char *filters, const char *initial, int multi, char *out,
                          int outlen, int *index) {
  char exe[1024], a_title[600], a_file[1200], a_filter[16][1100], a_start[1200], a_list[17000] = "";
  const char *argv[40], *f;
  int nf = 0;
  int n = 0, pfd[2], status = 0, got = 0, is_zen;
  pid_t pid;
  size_t i;
  if (!out || outlen < 2) return -1;
  out[0] = 0;
  if (!title) title = "";
  if (!filters) filters = "";
  (void)index;
  if (!initial) initial = "";
  if (gbx_which("zenity", exe, sizeof exe)) is_zen = 1;
  else if (gbx_which("kdialog", exe, sizeof exe)) is_zen = 0;
  else return -1;
  for (f = filters; *f && nf < 16; nf++) { /* "Tables | *.csv *.txt" for zenity, "*.csv *.txt|Tables" for kdialog */
    size_t l = strcspn(f, "\n"), t = strcspn(f, "\t\n");
    char pats[500], desc[500];
    snprintf(pats, sizeof pats, "%.*s", (int)t, f);
    snprintf(desc, sizeof desc, "%.*s", t + 1 < l ? (int)(l - t - 1) : (int)t, t + 1 < l ? f + t + 1 : f);
    for (i = 0; pats[i]; i++) if (pats[i] == ';' || pats[i] == ',') pats[i] = ' ';
    for (i = 0; desc[i]; i++) if (desc[i] == '|') desc[i] = '/';
    if (is_zen) snprintf(a_filter[nf], sizeof a_filter[nf], "--file-filter=%s | %s", desc, pats);
    else snprintf(a_list + strlen(a_list), sizeof a_list - strlen(a_list), "%s%s|%s", nf ? "\n" : "", pats, desc);
    f += l + (f[l] == '\n');
  }
  if (is_zen) {
    argv[n++] = "zenity";
    argv[n++] = "--file-selection";
    if (save) { argv[n++] = "--save"; argv[n++] = "--confirm-overwrite"; }
    else if (multi) { argv[n++] = "--multiple"; argv[n++] = "--separator=\n"; }
    snprintf(a_title, sizeof a_title, "--title=%s", title);
    argv[n++] = a_title;
    if (initial[0]) {
      snprintf(a_file, sizeof a_file, "--filename=%s", initial);
      argv[n++] = a_file;
    }
    if (nf) {
      int k;
      for (k = 0; k < nf; k++) argv[n++] = a_filter[k];
      argv[n++] = "--file-filter=All files | *";
    }
  } else {
    argv[n++] = "kdialog";
    argv[n++] = save ? "--getsavefilename" : "--getopenfilename";
    snprintf(a_start, sizeof a_start, "%s", initial[0] && initial[0] != '-' ? initial : ".");
    argv[n++] = a_start;
    if (nf) {
      snprintf(a_list + strlen(a_list), sizeof a_list - strlen(a_list), "\n*|All files");
      argv[n++] = a_list;
    }
    if (!save && multi) { argv[n++] = "--multiple"; argv[n++] = "--separate-output"; }
    argv[n++] = "--title";
    snprintf(a_title, sizeof a_title, "%s", title);
    argv[n++] = a_title;
  }
  argv[n] = NULL;
  gbx_flush();
  if (pipe(pfd) != 0) return -1;
  pid = fork();
  if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
  if (pid == 0) {
    int nul;
    close(pfd[0]);
    dup2(pfd[1], 1);
    close(pfd[1]);
    nul = open("/dev/null", O_WRONLY);
    if (nul >= 0) { dup2(nul, 2); close(nul); }
    if (G.fd >= 0) close(G.fd);
    execv(exe, (char *const *)argv);
    _exit(127);
  }
  close(pfd[1]);
  for (;;) {
    ssize_t r;
    if (got >= outlen - 1) break;
    r = read(pfd[0], out + got, (size_t)(outlen - 1 - got));
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) break;
    got += (int)r;
  }
  close(pfd[0]);
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  out[got] = 0;
  if (multi && !save) { /* one path per line; only the last line end goes */
    while (got > 0 && out[got - 1] == '\n') out[--got] = 0;
  } else
    for (i = 0; out[i]; i++) if (out[i] == '\n') { out[i] = 0; break; }
  if (WIFEXITED(status) && WEXITSTATUS(status) == 127) { out[0] = 0; return -1; }
  if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && out[0]) return 1;
  out[0] = 0;
  return 0;
}

#undef G

#endif /* !_WIN32 && !__APPLE__ */
