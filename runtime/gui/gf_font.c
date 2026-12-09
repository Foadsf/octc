/*
 * gf_font.c - TrueType text renderer for the octc GUI runtime (see octgui.h, "fonts (gf_)").
 *
 * Written from scratch, no external libraries:
 *   - sfnt / TrueType Collection parser (head hhea hmtx maxp loca glyf cmap kern OS/2),
 *     simple + composite glyphs; CFF/OTF outlines are not supported (such files are skipped)
 *   - exact-area anti-aliased scan converter (signed-area accumulation, quadratic curves are
 *     flattened to 0.05 px); coverage is |winding area| clamped to 1
 *   - glyph bitmap cache keyed by (face, glyph, size in 1/4 px, subpixel x in 1/4 px), bounded
 *     (clear-when-full), blending in a gamma-ish space so thin UI text keeps its weight
 *   - font discovery (Windows / macOS / Linux) with embedded DejaVu Sans / Sans Mono fallback
 *
 * Text layout is the single routine gfi_run(); gf_text_width and gf_draw_text both go through
 * it, so the measured width is exactly the advance of the drawn text. The baseline y is snapped
 * to a whole device pixel (crisp horizontal stems), x is positioned in 1/4 pixel steps.
 *
 * Prefixes: gf_ (public, octgui.h)  gfi_ (private).  Included into the amalgamated runtime.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "gf_embedded.inc"

/* ------------------------------------------------------------------ data structures */

struct gf_face {
  const uint8_t *d;
  size_t len;
  uint8_t *owned; /* malloc'd file image (NULL for embedded data) */
  int id;
  uint32_t glyf, glyf_len, loca, loca_len, hmtx, hmtx_len;
  int upem, locfmt, nglyphs, nhm, asc, desc, bold, italic, weight;
  uint32_t cm_off;
  int cm_fmt; /* 0 = none, 4, 12 */
  uint32_t kern_off;
  int kern_n;
};

typedef struct {
  float *x, *y;
  unsigned char *on;
  int n, cap;
  int *end;
  int nc, ccap;
  int fail;
} gfi_outline;

typedef struct {
  float *a;
  int w, h, stride;
} gfi_rast;

typedef struct {
  int face, gid, sizeq, sub;
  int left, top, w, h;
  uint8_t *a;
  int used;
} gfi_gl;

typedef struct {
  uint32_t *dst;
  int w, h, cx0, cy0, cx1, cy1;
  uint32_t argb;
  int rot;
  double ox, oy;
  const float *lut; /* 256 coverage -> alpha 0..1 */
} gfi_dctx;

typedef struct {
  const char *reg, *bold;
} gfi_pair;

/* ------------------------------------------------------------------ byte access (bounds checked) */

static unsigned gfi_u8(const gf_face *f, size_t o) { return o < f->len ? f->d[o] : 0u; }
static unsigned gfi_u16(const gf_face *f, size_t o) {
  if (o > f->len || f->len - o < 2) return 0;
  return ((unsigned)f->d[o] << 8) | f->d[o + 1];
}
static int gfi_s16(const gf_face *f, size_t o) {
  unsigned v = gfi_u16(f, o);
  return (int)(v >= 0x8000u ? (int)v - 0x10000 : (int)v);
}
static uint32_t gfi_u32(const gf_face *f, size_t o) {
  if (o > f->len || f->len - o < 4) return 0;
  return ((uint32_t)f->d[o] << 24) | ((uint32_t)f->d[o + 1] << 16) | ((uint32_t)f->d[o + 2] << 8) | f->d[o + 3];
}

/* ------------------------------------------------------------------ sfnt parsing */

static int gfi_parse(gf_face *f, const uint8_t *data, size_t len, int index) {
  uint32_t sf = 0, tag;
  uint32_t t_head = 0, t_hhea = 0, t_maxp = 0, t_cmap = 0, t_os2 = 0, t_kern = 0, l_os2 = 0;
  int i, nt, have_head = 0, have_hhea = 0, have_maxp = 0;
  unsigned mac;
  uint32_t nsub, s;
  int best = -1, bscore = -1;

  memset(f, 0, sizeof *f);
  f->d = data;
  f->len = len;
  if (len < 16) return 0;
  tag = gfi_u32(f, 0);
  if (tag == 0x74746366u) { /* 'ttcf' */
    uint32_t nf = gfi_u32(f, 8);
    if ((uint32_t)index >= nf) return 0;
    sf = gfi_u32(f, 12 + 4u * (uint32_t)index);
    if (sf >= len) return 0;
    tag = gfi_u32(f, sf);
  }
  if (tag != 0x00010000u && tag != 0x74727565u) return 0; /* not TrueType-flavoured (OTTO = CFF) */
  nt = (int)gfi_u16(f, sf + 4);
  for (i = 0; i < nt; i++) {
    size_t e = (size_t)sf + 12 + 16u * (size_t)i;
    uint32_t off = gfi_u32(f, e + 8), ln = gfi_u32(f, e + 12);
    tag = gfi_u32(f, e);
    if (off > len || ln > len - off) continue;
    switch (tag) {
    case 0x68656164u: t_head = off; have_head = ln >= 54; break;
    case 0x68686561u: t_hhea = off; have_hhea = ln >= 36; break;
    case 0x6d617870u: t_maxp = off; have_maxp = ln >= 6; break;
    case 0x686d7478u: f->hmtx = off; f->hmtx_len = ln; break;
    case 0x6c6f6361u: f->loca = off; f->loca_len = ln; break;
    case 0x676c7966u: f->glyf = off; f->glyf_len = ln; break;
    case 0x636d6170u: t_cmap = off; break;
    case 0x6b65726eu: t_kern = off; break;
    case 0x4f532f32u: t_os2 = off; l_os2 = ln; break;
    default: break;
    }
  }
  if (!have_head || !have_hhea || !have_maxp || !f->hmtx || !f->loca || !f->glyf || !t_cmap) return 0;
  f->upem = (int)gfi_u16(f, t_head + 18);
  if (f->upem < 16 || f->upem > 16384) return 0;
  f->locfmt = gfi_s16(f, t_head + 50);
  mac = gfi_u16(f, t_head + 44);
  f->bold = (int)(mac & 1u);
  f->italic = (int)((mac >> 1) & 1u);
  f->nglyphs = (int)gfi_u16(f, t_maxp + 4);
  f->asc = gfi_s16(f, t_hhea + 4);
  f->desc = gfi_s16(f, t_hhea + 6);
  f->nhm = (int)gfi_u16(f, t_hhea + 34);
  if (f->nhm < 1) return 0;
  if ((uint32_t)f->nhm * 4u > f->hmtx_len) f->nhm = (int)(f->hmtx_len / 4u);
  if (f->nhm < 1) return 0;
  {
    uint32_t need = (uint32_t)(f->nglyphs + 1) * (f->locfmt ? 4u : 2u);
    if (need > f->loca_len) {
      f->nglyphs = (int)(f->loca_len / (f->locfmt ? 4u : 2u)) - 1;
    }
    if (f->nglyphs < 1) return 0;
  }
  if (t_os2 && l_os2 >= 6) {
    f->weight = (int)gfi_u16(f, t_os2 + 4);
    if (f->weight >= 600) f->bold = 1;
    else if (f->weight > 0 && f->weight <= 500 && !(mac & 1u)) f->bold = 0;
  }
  /* cmap: prefer (3,10) > (3,1) > (0,*) */
  nsub = gfi_u16(f, t_cmap + 2);
  for (s = 0; s < nsub && s < 64; s++) {
    uint32_t pid = gfi_u16(f, t_cmap + 4 + 8 * s), eid = gfi_u16(f, t_cmap + 6 + 8 * s);
    uint32_t off = gfi_u32(f, t_cmap + 8 + 8 * s) + t_cmap;
    unsigned fmt;
    int score;
    if (off >= len) continue;
    fmt = gfi_u16(f, off);
    if (fmt != 4 && fmt != 12) continue;
    if (pid == 3 && eid == 10) score = 5;
    else if (pid == 3 && eid == 1) score = 4;
    else if (pid == 0 && fmt == 12) score = 3;
    else if (pid == 0) score = 2;
    else continue;
    if (score > bscore) { bscore = score; best = (int)off; f->cm_fmt = (int)fmt; }
  }
  if (best < 0) return 0;
  f->cm_off = (uint32_t)best;
  /* kern table format 0 (optional) */
  if (t_kern && gfi_u16(f, t_kern) == 0) {
    uint32_t nt2 = gfi_u16(f, t_kern + 2), o = t_kern + 4, k;
    for (k = 0; k < nt2; k++) {
      unsigned cov = gfi_u16(f, o + 4), ln = gfi_u16(f, o + 2);
      if ((cov >> 8) == 0 && (cov & 1u) && !(cov & 6u)) {
        uint32_t np = gfi_u16(f, o + 6), po = o + 14;
        if (po <= len && np > (len - po) / 6u) np = (uint32_t)((len - po) / 6u);
        f->kern_off = po;
        f->kern_n = (int)np;
        break;
      }
      if (ln < 6) break;
      o += ln;
    }
  }
  return 1;
}

static int gfi_cmap(const gf_face *f, uint32_t cp) {
  uint32_t o = f->cm_off;
  if (f->cm_fmt == 4) {
    uint32_t segx2 = gfi_u16(f, o + 6), seg = segx2 / 2, lo = 0, hi = seg;
    uint32_t endc = o + 14, startc, delta, ro;
    if (cp > 0xFFFF || seg == 0) return 0;
    startc = endc + segx2 + 2;
    delta = startc + segx2;
    ro = delta + segx2;
    while (lo < hi) { /* first segment with end >= cp */
      uint32_t mid = (lo + hi) / 2;
      if (gfi_u16(f, endc + 2 * mid) < cp) lo = mid + 1; else hi = mid;
    }
    if (lo >= seg) return 0;
    {
      uint32_t st = gfi_u16(f, startc + 2 * lo), dl = gfi_u16(f, delta + 2 * lo), r = gfi_u16(f, ro + 2 * lo);
      uint32_t g;
      if (cp < st) return 0;
      if (r == 0) g = (cp + dl) & 0xFFFFu;
      else {
        g = gfi_u16(f, ro + 2 * lo + r + 2 * (cp - st));
        if (g) g = (g + dl) & 0xFFFFu;
      }
      return (int)g;
    }
  } else if (f->cm_fmt == 12) {
    uint32_t ng = gfi_u32(f, o + 12), lo = 0, hi = ng, g0 = o + 16;
    if (g0 > f->len) return 0;
    if (ng > (f->len - g0) / 12u) ng = hi = (uint32_t)((f->len - g0) / 12u);
    while (lo < hi) {
      uint32_t mid = (lo + hi) / 2, e = gfi_u32(f, g0 + 12 * mid + 4);
      if (e < cp) lo = mid + 1; else hi = mid;
    }
    if (lo >= ng) return 0;
    {
      uint32_t st = gfi_u32(f, g0 + 12 * lo), gs = gfi_u32(f, g0 + 12 * lo + 8);
      if (cp < st) return 0;
      return (int)(gs + (cp - st));
    }
  }
  return 0;
}

static int gfi_advance(const gf_face *f, int gid) {
  if (gid < 0 || gid >= f->nglyphs) gid = 0;
  if (gid >= f->nhm) gid = f->nhm - 1;
  return (int)gfi_u16(f, (size_t)f->hmtx + 4u * (uint32_t)gid);
}

static int gfi_kern(const gf_face *f, int l, int r) {
  uint32_t key = ((uint32_t)l << 16) | (uint32_t)r, lo = 0, hi;
  if (f->kern_n <= 0) return 0;
  hi = (uint32_t)f->kern_n;
  while (lo < hi) {
    uint32_t mid = (lo + hi) / 2, k = gfi_u32(f, f->kern_off + 6 * mid);
    if (k == key) return gfi_s16(f, f->kern_off + 6 * mid + 4);
    if (k < key) lo = mid + 1; else hi = mid;
  }
  return 0;
}

/* ------------------------------------------------------------------ outlines */

static int gfi_ol_pt(gfi_outline *o, float x, float y, int on) {
  if (o->n >= o->cap) {
    int nc = o->cap ? o->cap * 2 : 128;
    float *nx = (float *)realloc(o->x, sizeof(float) * (size_t)nc);
    float *ny;
    unsigned char *no;
    if (!nx) { o->fail = 1; return 0; }
    o->x = nx;
    ny = (float *)realloc(o->y, sizeof(float) * (size_t)nc);
    if (!ny) { o->fail = 1; return 0; }
    o->y = ny;
    no = (unsigned char *)realloc(o->on, (size_t)nc);
    if (!no) { o->fail = 1; return 0; }
    o->on = no;
    o->cap = nc;
  }
  o->x[o->n] = x;
  o->y[o->n] = y;
  o->on[o->n] = (unsigned char)on;
  o->n++;
  return 1;
}

static int gfi_ol_end(gfi_outline *o, int idx) {
  if (o->nc >= o->ccap) {
    int nc = o->ccap ? o->ccap * 2 : 16;
    int *ne = (int *)realloc(o->end, sizeof(int) * (size_t)nc);
    if (!ne) { o->fail = 1; return 0; }
    o->end = ne;
    o->ccap = nc;
  }
  o->end[o->nc++] = idx;
  return 1;
}

static int gfi_glyph_range(const gf_face *f, int gid, uint32_t *off, uint32_t *ln) {
  uint32_t a, b;
  if (gid < 0 || gid >= f->nglyphs) return 0;
  if (f->locfmt) {
    a = gfi_u32(f, f->loca + 4u * (uint32_t)gid);
    b = gfi_u32(f, f->loca + 4u * (uint32_t)gid + 4);
  } else {
    a = 2u * gfi_u16(f, f->loca + 2u * (uint32_t)gid);
    b = 2u * gfi_u16(f, f->loca + 2u * (uint32_t)gid + 2);
  }
  if (b <= a || a >= f->glyf_len) return 0;
  if (b > f->glyf_len) b = f->glyf_len;
  *off = f->glyf + a;
  *ln = b - a;
  return 1;
}

static void gfi_load_glyph(const gf_face *f, int gid, gfi_outline *o, int depth) {
  uint32_t g, gl;
  int nc, i;
  if (depth > 6 || o->fail) return;
  if (!gfi_glyph_range(f, gid, &g, &gl) || gl < 10) return;
  nc = gfi_s16(f, g);
  if (nc > 0) {
    uint32_t p = g + 10;
    int npts = (int)gfi_u16(f, p + 2u * (uint32_t)(nc - 1)) + 1;
    int base = o->n, il;
    unsigned char *fl;
    int x, y, k;
    uint32_t q;
    for (i = 1; i < nc; i++)
      if (gfi_u16(f, p + 2u * (uint32_t)i) < gfi_u16(f, p + 2u * (uint32_t)(i - 1))) return;
    il = (int)gfi_u16(f, p + 2u * (uint32_t)nc);
    q = p + 2u * (uint32_t)nc + 2u + (uint32_t)il;
    fl = (unsigned char *)malloc((size_t)npts);
    if (!fl) { o->fail = 1; return; }
    for (i = 0; i < npts;) {
      unsigned v = gfi_u8(f, q++), rep = 0;
      if (v & 8) rep = gfi_u8(f, q++);
      fl[i++] = (unsigned char)v;
      while (rep-- && i < npts) fl[i++] = (unsigned char)v;
      if (q > f->len) break;
    }
    for (i = 0; i < nc; i++) gfi_ol_end(o, base + (int)gfi_u16(f, p + 2u * (uint32_t)i));
    x = 0;
    for (k = 0; k < npts; k++) {
      unsigned v = fl[k];
      if (v & 2) { int dx = (int)gfi_u8(f, q++); x += (v & 16) ? dx : -dx; }
      else if (!(v & 16)) { x += gfi_s16(f, q); q += 2; }
      if (!gfi_ol_pt(o, (float)x, 0.0f, v & 1)) { free(fl); return; }
    }
    y = 0;
    for (k = 0; k < npts; k++) {
      unsigned v = fl[k];
      if (v & 4) { int dy = (int)gfi_u8(f, q++); y += (v & 32) ? dy : -dy; }
      else if (!(v & 32)) { y += gfi_s16(f, q); q += 2; }
      o->y[base + k] = (float)y;
    }
    free(fl);
  } else if (nc < 0) {
    uint32_t p = g + 10;
    unsigned flags;
    do {
      int gi, a1, a2, start = o->n;
      float m[4] = {1.0f, 0.0f, 0.0f, 1.0f}, dx = 0, dy = 0;
      flags = gfi_u16(f, p);
      gi = (int)gfi_u16(f, p + 2);
      p += 4;
      if (flags & 1) {
        if (flags & 2) { a1 = gfi_s16(f, p); a2 = gfi_s16(f, p + 2); }
        else { a1 = (int)gfi_u16(f, p); a2 = (int)gfi_u16(f, p + 2); }
        p += 4;
      } else {
        if (flags & 2) { a1 = (int)(signed char)gfi_u8(f, p); a2 = (int)(signed char)gfi_u8(f, p + 1); }
        else { a1 = (int)gfi_u8(f, p); a2 = (int)gfi_u8(f, p + 1); }
        p += 2;
      }
      if (flags & 8) { m[0] = m[3] = (float)gfi_s16(f, p) / 16384.0f; p += 2; }
      else if (flags & 0x40) { m[0] = (float)gfi_s16(f, p) / 16384.0f; m[3] = (float)gfi_s16(f, p + 2) / 16384.0f; p += 4; }
      else if (flags & 0x80) {
        m[0] = (float)gfi_s16(f, p) / 16384.0f; m[1] = (float)gfi_s16(f, p + 2) / 16384.0f;
        m[2] = (float)gfi_s16(f, p + 4) / 16384.0f; m[3] = (float)gfi_s16(f, p + 6) / 16384.0f;
        p += 8;
      }
      gfi_load_glyph(f, gi, o, depth + 1);
      if (o->fail) return;
      for (i = start; i < o->n; i++) {
        float xx = o->x[i], yy = o->y[i];
        o->x[i] = m[0] * xx + m[2] * yy;
        o->y[i] = m[1] * xx + m[3] * yy;
      }
      if (flags & 2) {
        dx = (float)a1; dy = (float)a2;
        if (flags & 0x800) { float tx = dx, ty = dy; dx = m[0] * tx + m[2] * ty; dy = m[1] * tx + m[3] * ty; }
      } else if (a1 >= 0 && a1 < start && start + a2 < o->n && a2 >= 0) {
        dx = o->x[a1] - o->x[start + a2];
        dy = o->y[a1] - o->y[start + a2];
      }
      if (dx != 0.0f || dy != 0.0f)
        for (i = start; i < o->n; i++) { o->x[i] += dx; o->y[i] += dy; }
      if (p > f->len) return;
    } while (flags & 0x20);
  }
}

/* ------------------------------------------------------------------ scan conversion */

static void gfi_line(gfi_rast *r, float x0, float y0, float x1, float y1) {
  float dir, dxdy, x, lim = (float)(r->stride - 2);
  int y, ys, ye;
  if (y0 == y1) return;
  if (y0 < y1) dir = 1.0f;
  else {
    float t;
    dir = -1.0f;
    t = x0; x0 = x1; x1 = t;
    t = y0; y0 = y1; y1 = t;
  }
  dxdy = (x1 - x0) / (y1 - y0);
  x = x0;
  if (y0 < 0.0f) x -= y0 * dxdy;
  ys = y0 < 0.0f ? 0 : (int)y0;
  ye = (int)ceilf(y1);
  if (ye > r->h) ye = r->h;
  for (y = ys; y < ye; y++) {
    float *row = r->a + (size_t)y * (size_t)r->stride;
    float top = y0 > (float)y ? y0 : (float)y;
    float bot = y1 < (float)(y + 1) ? y1 : (float)(y + 1);
    float dy = bot - top, xn = x + dxdy * dy, d = dy * dir;
    float xa = x < xn ? x : xn, xb = x < xn ? xn : x;
    float xaf, xbc;
    int xai, xbi;
    if (xa < 0.0f) xa = 0.0f;
    if (xb > lim) xb = lim;
    if (xa > lim) xa = lim;
    if (xb < xa) xb = xa;
    xaf = floorf(xa);
    xbc = ceilf(xb);
    xai = (int)xaf;
    xbi = (int)xbc;
    if (xbi <= xai + 1) {
      float xmf = 0.5f * (xa + xb) - xaf;
      row[xai] += d - d * xmf;
      row[xai + 1] += d * xmf;
    } else {
      float s = 1.0f / (xb - xa), x0f = xa - xaf, a0 = 0.5f * s * (1.0f - x0f) * (1.0f - x0f);
      float x1f = xb - xbc + 1.0f, am = 0.5f * s * x1f * x1f;
      row[xai] += d * a0;
      if (xbi == xai + 2) {
        row[xai + 1] += d * (1.0f - a0 - am);
      } else {
        float a1 = s * (1.5f - x0f), a2;
        int xi;
        row[xai + 1] += d * (a1 - a0);
        for (xi = xai + 2; xi < xbi - 1; xi++) row[xi] += d * s;
        a2 = a1 + (float)(xbi - xai - 3) * s;
        row[xbi - 1] += d * (1.0f - a2 - am);
      }
      row[xbi] += d * am;
    }
    x = xn;
  }
}

static void gfi_quad(gfi_rast *r, float x0, float y0, float cx, float cy, float x1, float y1) {
  float ddx = x0 - 2.0f * cx + x1, ddy = y0 - 2.0f * cy + y1;
  float dd = sqrtf(ddx * ddx + ddy * ddy);
  int n = (int)ceilf(sqrtf(dd * 5.0f)), i;
  float px = x0, py = y0;
  if (n < 1) n = 1;
  if (n > 40) n = 40;
  for (i = 1; i <= n; i++) {
    float t = (float)i / (float)n, u = 1.0f - t;
    float qx = u * u * x0 + 2.0f * u * t * cx + t * t * x1;
    float qy = u * u * y0 + 2.0f * u * t * cy + t * t * y1;
    if (i == n) { qx = x1; qy = y1; }
    gfi_line(r, px, py, qx, qy);
    px = qx;
    py = qy;
  }
}

static void gfi_contour(gfi_rast *r, const gfi_outline *o, int st, int en) {
  int m = en - st + 1, i0, cnt, k, have_c = 0;
  float sx, sy, cx = 0, cy = 0, ux, uy;
  if (m < 2 || en >= o->n) return;
  if (o->on[st]) { sx = o->x[st]; sy = o->y[st]; i0 = 1; cnt = m - 1; }
  else if (o->on[en]) { sx = o->x[en]; sy = o->y[en]; i0 = 0; cnt = m - 1; }
  else { sx = 0.5f * (o->x[st] + o->x[en]); sy = 0.5f * (o->y[st] + o->y[en]); i0 = 0; cnt = m; }
  ux = sx;
  uy = sy;
  for (k = 0; k < cnt; k++) {
    int idx = st + i0 + k;
    float px = o->x[idx], py = o->y[idx];
    if (o->on[idx]) {
      if (have_c) { gfi_quad(r, ux, uy, cx, cy, px, py); have_c = 0; }
      else gfi_line(r, ux, uy, px, py);
      ux = px; uy = py;
    } else if (have_c) {
      float mx = 0.5f * (cx + px), my = 0.5f * (cy + py);
      gfi_quad(r, ux, uy, cx, cy, mx, my);
      ux = mx; uy = my;
      cx = px; cy = py;
    } else {
      cx = px; cy = py; have_c = 1;
    }
  }
  if (have_c) gfi_quad(r, ux, uy, cx, cy, sx, sy);
  else gfi_line(r, ux, uy, sx, sy);
}

/* ------------------------------------------------------------------ glyph bitmap cache */

#define GFI_TAB 4096
#define GFI_MAXENT 2048
#define GFI_MAXBYTES (4u * 1024u * 1024u)
static gfi_gl *gfi_tab;
static int gfi_count;
static size_t gfi_bytes;
static int gfi_next_id = 1;

static void gfi_cache_clear(void) {
  int i;
  if (!gfi_tab) return;
  for (i = 0; i < GFI_TAB; i++) free(gfi_tab[i].a);
  memset(gfi_tab, 0, sizeof(gfi_gl) * GFI_TAB);
  gfi_count = 0;
  gfi_bytes = 0;
}

static unsigned gfi_hash(int face, int gid, int sizeq, int sub) {
  uint32_t h = (uint32_t)face * 73856093u;
  h ^= (uint32_t)gid * 19349663u;
  h ^= (uint32_t)sizeq * 83492791u;
  h ^= (uint32_t)(sub + 1) * 2654435761u;
  h ^= h >> 15;
  return (unsigned)(h & (GFI_TAB - 1));
}

static void gfi_render(const gf_face *f, int gid, int sizeq, int sub, gfi_gl *out) {
  gfi_outline o;
  float s = ((float)sizeq * 0.25f) / (float)f->upem, subf = (float)sub * 0.25f;
  float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
  int i, ox, oy, w, h, c, st;
  gfi_rast r;
  uint8_t *bm;
  memset(&o, 0, sizeof o);
  out->w = out->h = out->left = out->top = 0;
  out->a = NULL;
  gfi_load_glyph(f, gid, &o, 0);
  if (!o.fail && o.n > 0 && o.nc > 0) {
    for (i = 0; i < o.n; i++) {
      o.x[i] = o.x[i] * s + subf;
      o.y[i] = -o.y[i] * s;
      if (o.x[i] < minx) minx = o.x[i];
      if (o.x[i] > maxx) maxx = o.x[i];
      if (o.y[i] < miny) miny = o.y[i];
      if (o.y[i] > maxy) maxy = o.y[i];
    }
    ox = (int)floorf(minx) - 1;
    oy = (int)floorf(miny) - 1;
    w = (int)ceilf(maxx) - ox + 1;
    h = (int)ceilf(maxy) - oy + 1;
    if (w > 0 && h > 0 && w <= 4096 && h <= 4096 && (long)w * (long)h <= 6000000L) {
      r.w = w;
      r.h = h;
      r.stride = w + 2;
      r.a = (float *)calloc((size_t)r.stride * (size_t)h + 4, sizeof(float));
      bm = (uint8_t *)malloc((size_t)w * (size_t)h);
      if (r.a && bm) {
        for (i = 0; i < o.n; i++) { o.x[i] -= (float)ox; o.y[i] -= (float)oy; }
        st = 0;
        for (c = 0; c < o.nc; c++) {
          if (o.end[c] >= st && o.end[c] < o.n) gfi_contour(&r, &o, st, o.end[c]);
          st = o.end[c] + 1;
        }
        for (i = 0; i < h; i++) {
          float acc = 0.0f;
          const float *row = r.a + (size_t)i * (size_t)r.stride;
          int x;
          for (x = 0; x < w; x++) {
            float v;
            acc += row[x];
            v = acc < 0.0f ? -acc : acc;
            if (v > 1.0f) v = 1.0f;
            bm[(size_t)i * (size_t)w + (size_t)x] = (uint8_t)(v * 255.0f + 0.5f);
          }
        }
        out->a = bm;
        out->w = w;
        out->h = h;
        out->left = ox;
        out->top = oy;
        bm = NULL;
      }
      free(r.a);
      free(bm);
    }
  }
  free(o.x);
  free(o.y);
  free(o.on);
  free(o.end);
}

static const gfi_gl *gfi_glyph(const gf_face *f, int gid, int sizeq, int sub) {
  unsigned h;
  gfi_gl *e;
  if (!gfi_tab) {
    gfi_tab = (gfi_gl *)calloc(GFI_TAB, sizeof(gfi_gl));
    if (!gfi_tab) return NULL;
  }
  if (gfi_count >= GFI_MAXENT || gfi_bytes > GFI_MAXBYTES) gfi_cache_clear();
  h = gfi_hash(f->id, gid, sizeq, sub);
  for (;;) {
    e = &gfi_tab[h];
    if (!e->used) break;
    if (e->face == f->id && e->gid == gid && e->sizeq == sizeq && e->sub == sub) return e;
    h = (h + 1) & (GFI_TAB - 1);
  }
  gfi_render(f, gid, sizeq, sub, e);
  e->used = 1;
  e->face = f->id;
  e->gid = gid;
  e->sizeq = sizeq;
  e->sub = sub;
  gfi_count++;
  gfi_bytes += (size_t)e->w * (size_t)e->h + 64;
  return e;
}

/* ------------------------------------------------------------------ blending */

static float gfi_tolin[256];
static uint8_t gfi_fromlin[4097];
static float gfi_covlut[17][256];
static int gfi_covok[17];
static int gfi_blend_init_done;

static const double gfi_blend_gamma = 1.45; /* blending space gamma (1 = plain sRGB blend) */
static const double gfi_cov_dark = 0.74;    /* coverage exponent for black text (<1 = heavier) */
static const double gfi_cov_light = 1.0;    /* ... for white text */

static void gfi_blend_init(void) {
  int i;
  if (gfi_blend_init_done) return;
  for (i = 0; i < 256; i++) gfi_tolin[i] = (float)pow((double)i / 255.0, gfi_blend_gamma);
  for (i = 0; i <= 4096; i++) {
    double v = pow((double)i / 4096.0, 1.0 / gfi_blend_gamma) * 255.0 + 0.5;
    gfi_fromlin[i] = (uint8_t)(v > 255.0 ? 255.0 : v);
  }
  gfi_blend_init_done = 1;
}

static const float *gfi_lut_for(uint32_t argb) {
  double L = (0.2126 * (double)((argb >> 16) & 255) + 0.7152 * (double)((argb >> 8) & 255) +
              0.0722 * (double)(argb & 255)) / 255.0;
  int b = (int)(L * 16.0 + 0.5), i;
  double e = gfi_cov_dark + (gfi_cov_light - gfi_cov_dark) * ((double)b / 16.0);
  if (!gfi_covok[b]) {
    for (i = 0; i < 256; i++) gfi_covlut[b][i] = (float)pow((double)i / 255.0, e);
    gfi_covok[b] = 1;
  }
  return gfi_covlut[b];
}

static void gfi_put(uint32_t *p, float a, uint32_t fg) {
  uint32_t d;
  unsigned da, fr = (fg >> 16) & 255, fgc = (fg >> 8) & 255, fb = fg & 255;
  if (a <= 0.002f) return;
  if (a >= 0.998f) { *p = 0xFF000000u | (fg & 0xFFFFFFu); return; }
  d = *p;
  da = d >> 24;
  if (da == 255) {
    float ia = 1.0f - a, l;
    unsigned r, g, b;
    l = gfi_tolin[fr] * a + gfi_tolin[(d >> 16) & 255] * ia;
    r = gfi_fromlin[(int)(l * 4096.0f + 0.5f)];
    l = gfi_tolin[fgc] * a + gfi_tolin[(d >> 8) & 255] * ia;
    g = gfi_fromlin[(int)(l * 4096.0f + 0.5f)];
    l = gfi_tolin[fb] * a + gfi_tolin[d & 255] * ia;
    b = gfi_fromlin[(int)(l * 4096.0f + 0.5f)];
    *p = 0xFF000000u | (r << 16) | (g << 8) | b;
  } else {
    float fa = (float)da / 255.0f, oa = a + fa * (1.0f - a);
    float k1 = a / oa, k2 = 1.0f - k1;
    unsigned r = (unsigned)((float)fr * k1 + (float)((d >> 16) & 255) * k2 + 0.5f);
    unsigned g = (unsigned)((float)fgc * k1 + (float)((d >> 8) & 255) * k2 + 0.5f);
    unsigned b = (unsigned)((float)fb * k1 + (float)(d & 255) * k2 + 0.5f);
    unsigned al = (unsigned)(oa * 255.0f + 0.5f);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    if (al > 255) al = 255;
    *p = (al << 24) | (r << 16) | (g << 8) | b;
  }
}

/* draw one cached glyph; gx = integer origin along the text axis, in the frame described below */
static void gfi_blit(const gfi_dctx *dc, const gfi_gl *g, int gx_int) {
  int px, py;
  float fa = (float)(dc->argb >> 24) / 255.0f;
  if (!g || !g->a) return;
  if (!dc->rot) {
    int x0 = gx_int + g->left, y0 = (int)floor(dc->oy + 0.5) + g->top;
    for (py = 0; py < g->h; py++) {
      int sy = y0 + py;
      const uint8_t *src = g->a + (size_t)py * (size_t)g->w;
      if (sy < dc->cy0 || sy >= dc->cy1 || sy < 0 || sy >= dc->h) continue;
      for (px = 0; px < g->w; px++) {
        int sx = x0 + px;
        if (!src[px] || sx < dc->cx0 || sx >= dc->cx1 || sx < 0 || sx >= dc->w) continue;
        gfi_put(dc->dst + (size_t)sy * (size_t)dc->w + (size_t)sx, dc->lut[src[px]] * fa, dc->argb);
      }
    }
  } else {
    /* 90 degrees counter-clockwise: glyph cell (gx,gy) -> screen (X0 + gy, -(u + gx) - 1) where u is
       the integer origin along the rotated axis (u = -screen y) */
    int X0 = (int)floor(dc->ox + 0.5);
    for (py = 0; py < g->h; py++) {
      int sx = X0 + g->top + py;
      const uint8_t *src = g->a + (size_t)py * (size_t)g->w;
      if (sx < dc->cx0 || sx >= dc->cx1 || sx < 0 || sx >= dc->w) continue;
      for (px = 0; px < g->w; px++) {
        int sy = -(gx_int + g->left + px) - 1;
        if (!src[px] || sy < dc->cy0 || sy >= dc->cy1 || sy < 0 || sy >= dc->h) continue;
        gfi_put(dc->dst + (size_t)sy * (size_t)dc->w + (size_t)sx, dc->lut[src[px]] * fa, dc->argb);
      }
    }
  }
}

/* ------------------------------------------------------------------ face loading / discovery */

static gf_face *gfi_emb_face(int mono, int bold);

static gf_face *gfi_make_face(const uint8_t *data, size_t len, uint8_t *owned, int want_bold, int *ok) {
  gf_face tmp, *res;
  int i, nf = 1, best = -1, bscore = -1;
  *ok = 0;
  if (len >= 16 && data[0] == 't' && data[1] == 't' && data[2] == 'c' && data[3] == 'f')
    nf = (int)(((unsigned)data[8] << 24 | (unsigned)data[9] << 16 | (unsigned)data[10] << 8 | data[11]));
  if (nf > 64) nf = 64;
  for (i = 0; i < nf; i++) {
    if (gfi_parse(&tmp, data, len, i)) {
      int score = (tmp.italic ? 0 : 4) + ((tmp.bold != 0) == (want_bold != 0) ? 8 : 0);
      if (score > bscore) { bscore = score; best = i; }
    }
  }
  if (best < 0) return NULL;
  res = (gf_face *)malloc(sizeof *res);
  if (!res) return NULL;
  gfi_parse(res, data, len, best);
  res->owned = owned;
  res->id = gfi_next_id++;
  *ok = 1;
  return res;
}

static gf_face *gfi_emb_face(int mono, int bold) {
  static gf_face *cache[2][2];
  gf_face *f = cache[mono ? 1 : 0][bold ? 1 : 0];
  if (!f) {
    const uint8_t *d;
    size_t n;
    int ok;
    if (mono) {
      d = bold ? gf_emb_mono_bold : gf_emb_mono;
      n = bold ? sizeof gf_emb_mono_bold : sizeof gf_emb_mono;
    } else {
      d = bold ? gf_emb_sans_bold : gf_emb_sans;
      n = bold ? sizeof gf_emb_sans_bold : sizeof gf_emb_sans;
    }
    f = gfi_make_face(d, n, NULL, bold, &ok);
    cache[mono ? 1 : 0][bold ? 1 : 0] = f;
  }
  return f; /* never NULL unless out of memory */
}

static uint8_t *gfi_read_file(const char *path, size_t *len) {
  FILE *fp = fopen(path, "rb");
  long sz;
  uint8_t *buf;
  if (!fp) return NULL;
  if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
  sz = ftell(fp);
  if (sz < 64 || sz > 80L * 1024L * 1024L || fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return NULL; }
  buf = (uint8_t *)malloc((size_t)sz);
  if (!buf) { fclose(fp); return NULL; }
  if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) { free(buf); fclose(fp); return NULL; }
  fclose(fp);
  *len = (size_t)sz;
  return buf;
}

#if !defined(_WIN32) && !defined(__APPLE__)
static int gfi_ieq(const char *a, const char *b) {
  for (;; a++, b++) {
    int ca = (unsigned char)*a, cb = (unsigned char)*b;
    if (ca >= 'A' && ca <= 'Z') ca += 32;
    if (cb >= 'A' && cb <= 'Z') cb += 32;
    if (ca != cb) return 0;
    if (!ca) return 1;
  }
}

#endif

#ifndef _WIN32
static const char *gfi_home(void) {
  const char *h = getenv("HOME");
  if (!h || !*h) h = getenv("USERPROFILE");
  return (h && *h) ? h : NULL;
}
#endif

#ifdef _WIN32
static int gfi_locate(const char *base, char *out, size_t n) {
  char dir[512];
  const char *w = getenv("WINDIR"), *la = getenv("LOCALAPPDATA");
  int k;
  if (!w || !*w) w = getenv("SystemRoot");
  if (!w || !*w) w = "C:\\Windows";
  for (k = 0; k < 2; k++) {
    FILE *fp;
    if (k == 0) snprintf(dir, sizeof dir, "%s/Fonts", w);
    else if (la && *la) snprintf(dir, sizeof dir, "%s/Microsoft/Windows/Fonts", la);
    else continue;
    snprintf(out, n, "%s/%s", dir, base);
    fp = fopen(out, "rb");
    if (fp) { fclose(fp); return 1; }
  }
  return 0;
}
#elif defined(__APPLE__)
static int gfi_locate(const char *base, char *out, size_t n) {
  static const char *dirs[] = {"/System/Library/Fonts", "/System/Library/Fonts/Supplemental", "/Library/Fonts"};
  const char *h = gfi_home();
  int k;
  for (k = 0; k < 4; k++) {
    FILE *fp;
    if (k < 3) snprintf(out, n, "%s/%s", dirs[k], base);
    else if (h) snprintf(out, n, "%s/Library/Fonts/%s", h, base);
    else break;
    fp = fopen(out, "rb");
    if (fp) { fclose(fp); return 1; }
  }
  return 0;
}
#else
typedef struct {
  char *path;
  const char *base;
} gfi_fe;
static gfi_fe *gfi_fidx;
static int gfi_fn, gfi_fcap, gfi_fbuilt;

static void gfi_scan(const char *dir, int depth) {
  DIR *d;
  struct dirent *de;
  if (depth > 6 || gfi_fn >= 20000) return;
  d = opendir(dir);
  if (!d) return;
  while ((de = readdir(d)) != NULL && gfi_fn < 20000) {
    char p[1024];
    struct stat st;
    size_t l;
    if (de->d_name[0] == '.') continue;
    if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, de->d_name) >= sizeof p) continue;
    if (stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { gfi_scan(p, depth + 1); continue; }
    l = strlen(de->d_name);
    if (l > 4 && (gfi_ieq(de->d_name + l - 4, ".ttf") || gfi_ieq(de->d_name + l - 4, ".ttc"))) {
      if (gfi_fn >= gfi_fcap) {
        int nc = gfi_fcap ? gfi_fcap * 2 : 512;
        gfi_fe *ne = (gfi_fe *)realloc(gfi_fidx, sizeof(gfi_fe) * (size_t)nc);
        if (!ne) break;
        gfi_fidx = ne;
        gfi_fcap = nc;
      }
      gfi_fidx[gfi_fn].path = (char *)malloc(strlen(p) + 1);
      if (!gfi_fidx[gfi_fn].path) break;
      strcpy(gfi_fidx[gfi_fn].path, p);
      gfi_fidx[gfi_fn].base = gfi_fidx[gfi_fn].path + strlen(p) - l;
      gfi_fn++;
    }
  }
  closedir(d);
}

static int gfi_locate(const char *base, char *out, size_t n) {
  int i;
  if (!gfi_fbuilt) {
    const char *h = gfi_home();
    char p[1024];
    gfi_fbuilt = 1;
    gfi_scan("/usr/share/fonts", 0);
    gfi_scan("/usr/local/share/fonts", 0);
    if (h) {
      snprintf(p, sizeof p, "%s/.local/share/fonts", h);
      gfi_scan(p, 0);
      snprintf(p, sizeof p, "%s/.fonts", h);
      gfi_scan(p, 0);
    }
  }
  for (i = 0; i < gfi_fn; i++)
    if (gfi_ieq(gfi_fidx[i].base, base)) {
      snprintf(out, n, "%s", gfi_fidx[i].path);
      return 1;
    }
  return 0;
}
#endif

typedef struct {
  char path[512];
  int bold;
  gf_face *f;
} gfi_loaded;
static gfi_loaded gfi_ld[48];
static int gfi_nld;

static gf_face *gfi_load_path(const char *path, int bold) {
  int i, ok;
  uint8_t *buf;
  size_t len = 0;
  gf_face *f;
  for (i = 0; i < gfi_nld; i++)
    if (gfi_ld[i].bold == bold && strcmp(gfi_ld[i].path, path) == 0) return gfi_ld[i].f;
  buf = gfi_read_file(path, &len);
  f = NULL;
  if (buf) {
    f = gfi_make_face(buf, len, buf, bold, &ok);
    if (!f) free(buf);
  }
  if (gfi_nld < 48 && strlen(path) < sizeof gfi_ld[0].path) {
    snprintf(gfi_ld[gfi_nld].path, sizeof gfi_ld[0].path, "%s", path);
    gfi_ld[gfi_nld].bold = bold;
    gfi_ld[gfi_nld].f = f;
    gfi_nld++;
  }
  return f;
}

static gf_face *gfi_try_base(const char *base, int bold) {
  char path[1024];
  if (!base || !*base) return NULL;
  if (!gfi_locate(base, path, sizeof path)) return NULL;
  return gfi_load_path(path, bold);
}

static gf_face *gfi_try_pairs(const gfi_pair *p, int bold) {
  for (; p->reg; p++) {
    const char *b = bold ? p->bold : p->reg;
    gf_face *f;
    if (!b) continue;
    f = gfi_try_base(b, bold);
    if (f) return f;
  }
  return NULL;
}

static const gfi_pair gfi_l_sans[] = {
  {"segoeui.ttf", "segoeuib.ttf"}, {"Helvetica.ttc", "Helvetica.ttc"}, {"HelveticaNeue.ttc", "HelveticaNeue.ttc"},
  {"Arial.ttf", "Arial Bold.ttf"}, {"arial.ttf", "arialbd.ttf"},
  {"LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf"}, {"NotoSans-Regular.ttf", "NotoSans-Bold.ttf"},
  {"Ubuntu-R.ttf", "Ubuntu-B.ttf"}, {"Arimo-Regular.ttf", "Arimo-Bold.ttf"},
  {"DejaVuSans.ttf", "DejaVuSans-Bold.ttf"}, {"FreeSans.ttf", "FreeSansBold.ttf"},
  {"tahoma.ttf", "tahomabd.ttf"}, {"calibri.ttf", "calibrib.ttf"}, {"verdana.ttf", "verdanab.ttf"}, {NULL, NULL}};
static const gfi_pair gfi_l_arial[] = {
  {"arial.ttf", "arialbd.ttf"}, {"Arial.ttf", "Arial Bold.ttf"}, {"LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf"},
  {"Arimo-Regular.ttf", "Arimo-Bold.ttf"}, {NULL, NULL}};
static const gfi_pair gfi_l_mono[] = {
  {"consola.ttf", "consolab.ttf"}, {"Menlo.ttc", "Menlo.ttc"}, {"DejaVuSansMono.ttf", "DejaVuSansMono-Bold.ttf"},
  {"LiberationMono-Regular.ttf", "LiberationMono-Bold.ttf"}, {"NotoSansMono-Regular.ttf", "NotoSansMono-Bold.ttf"},
  {"UbuntuMono-R.ttf", "UbuntuMono-B.ttf"}, {"cour.ttf", "courbd.ttf"}, {"Courier New.ttf", "Courier New Bold.ttf"},
  {"FreeMono.ttf", "FreeMonoBold.ttf"}, {"lucon.ttf", NULL}, {NULL, NULL}};
static const gfi_pair gfi_l_courier[] = {
  {"cour.ttf", "courbd.ttf"}, {"Courier New.ttf", "Courier New Bold.ttf"}, {"LiberationMono-Regular.ttf", "LiberationMono-Bold.ttf"},
  {"Cousine-Regular.ttf", "Cousine-Bold.ttf"}, {NULL, NULL}};
static const gfi_pair gfi_l_serif[] = {
  {"times.ttf", "timesbd.ttf"}, {"Times New Roman.ttf", "Times New Roman Bold.ttf"},
  {"LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf"}, {"georgia.ttf", "georgiab.ttf"}, {NULL, NULL}};
static const gfi_pair gfi_l_dejavu[] = {{"DejaVuSans.ttf", "DejaVuSans-Bold.ttf"}, {NULL, NULL}};
static const gfi_pair gfi_l_dejavum[] = {{"DejaVuSansMono.ttf", "DejaVuSansMono-Bold.ttf"}, {NULL, NULL}};

static int gfi_in(const char *s, const char *const *list) {
  for (; *list; list++)
    if (strcmp(s, *list) == 0) return 1;
  return 0;
}

static gf_face *gfi_resolve(const char *fam, int bold) {
  char low[96], nospace[96];
  size_t i, j = 0, k = 0;
  int cls; /* 0 sans-default 1 arial 2 mono 3 courier 4 serif 5 dejavu sans 6 dejavu mono 7 other */
  gf_face *f = NULL;
  static const char *const c_sans[] = {"", "*", "helvetica", "helvetica neue", "sans-serif", "sans", "system", "default",
                                       "segoe ui", "ms shell dlg", "ms shell dlg 2", "ms sans serif", "san francisco",
                                       "sf pro", "sf pro text", "-apple-system", "system-ui", "tahoma", NULL};
  static const char *const c_mono[] = {"monospace", "fixedwidth", "fixed width", "fixed", "consolas", "menlo", "monaco",
                                       "lucida console", "terminal", "mono", NULL};
  static const char *const c_cour[] = {"courier", "courier new", NULL};
  static const char *const c_serif[] = {"serif", "times", "times new roman", "georgia", NULL};
  if (!fam) fam = "";
  while (*fam == ' ') fam++;
  for (i = 0; fam[i] && j < sizeof low - 1; i++) {
    int c = (unsigned char)fam[i];
    if (c >= 'A' && c <= 'Z') c += 32;
    low[j++] = (char)c;
    if (c != ' ' && k < sizeof nospace - 1) nospace[k++] = (char)c;
  }
  while (j > 0 && low[j - 1] == ' ') j--;
  low[j] = 0;
  nospace[k] = 0;
  if (gfi_in(low, c_sans)) cls = 0;
  else if (strcmp(low, "arial") == 0) cls = 1;
  else if (gfi_in(low, c_mono)) cls = 2;
  else if (gfi_in(low, c_cour)) cls = 3;
  else if (gfi_in(low, c_serif)) cls = 4;
  else if (strcmp(low, "dejavu sans") == 0 || strcmp(low, "dejavusans") == 0 || strcmp(low, "dejavu") == 0) cls = 5;
  else if (strcmp(low, "dejavu sans mono") == 0) cls = 6;
  else cls = 7;
  switch (cls) {
  case 0: f = gfi_try_pairs(gfi_l_sans, bold); break;
  case 1: f = gfi_try_pairs(gfi_l_arial, bold); if (!f) f = gfi_try_pairs(gfi_l_sans, bold); break;
  case 2: f = gfi_try_pairs(gfi_l_mono, bold); break;
  case 3: f = gfi_try_pairs(gfi_l_courier, bold); if (!f) f = gfi_try_pairs(gfi_l_mono, bold); break;
  case 4: f = gfi_try_pairs(gfi_l_serif, bold); if (!f) f = gfi_try_pairs(gfi_l_sans, bold); break;
  case 5: f = gfi_try_pairs(gfi_l_dejavu, bold); break;
  case 6: f = gfi_try_pairs(gfi_l_dejavum, bold); break;
  default: {
    /* unknown family: try derived file names, else the embedded fonts */
    static const char *const sfx_r[] = {".ttf", "-regular.ttf", "-r.ttf", NULL};
    static const char *const sfx_b[] = {"bd.ttf", "b.ttf", "-bold.ttf", "-b.ttf", "bold.ttf", NULL};
    const char *const *sfx = bold ? sfx_b : sfx_r;
    char base[160];
    int s;
    for (s = 0; sfx[s] && !f; s++) {
      snprintf(base, sizeof base, "%s%s", nospace, sfx[s]);
      f = gfi_try_base(base, bold);
    }
    if (!f) { /* "Family Name Bold.ttf" style (macOS) */
      snprintf(base, sizeof base, bold ? "%s Bold.ttf" : "%s.ttf", fam);
      f = gfi_try_base(base, bold);
    }
    break;
  }
  }
  if (!f) {
    int mono = cls == 2 || cls == 3 || cls == 6 ||
               (cls == 7 && (strstr(low, "mono") || strstr(low, "courier") || strstr(low, "consol") ||
                             strstr(low, "typewriter")));
    f = gfi_emb_face(mono, bold);
  }
  return f;
}

typedef struct {
  char fam[64];
  int bold;
  gf_face *f;
} gfi_fent;
static gfi_fent gfi_fc[48];
static int gfi_nfc;

static gf_face *gf_get(const char *family, int bold) {
  int i;
  gf_face *f;
  char key[64];
  size_t n = 0;
  const char *s = family ? family : "";
  bold = bold ? 1 : 0;
  while (s[n] && n < sizeof key - 1) {
    int c = (unsigned char)s[n];
    key[n] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
    n++;
  }
  key[n] = 0;
  for (i = 0; i < gfi_nfc; i++)
    if (gfi_fc[i].bold == bold && strcmp(gfi_fc[i].fam, key) == 0) return gfi_fc[i].f;
  f = gfi_resolve(family, bold);
  if (!f) f = gfi_emb_face(0, bold);
  if (gfi_nfc < 48) {
    memcpy(gfi_fc[gfi_nfc].fam, key, n + 1);
    gfi_fc[gfi_nfc].bold = bold;
    gfi_fc[gfi_nfc].f = f;
    gfi_nfc++;
  }
  return f;
}

/* ------------------------------------------------------------------ metrics, layout, drawing */

static double gf_ascent(gf_face *f, double px) {
  int a;
  if (!f) return 0.0;
  a = f->asc;
  if (a == 0 && f->desc == 0) a = (int)(0.8 * f->upem);
  return (double)a * px / (double)f->upem;
}

static double gf_descent(gf_face *f, double px) {
  int d;
  if (!f) return 0.0;
  d = -f->desc;
  if (d < 0) d = -d;
  if (f->asc == 0 && f->desc == 0) d = (int)(0.2 * f->upem);
  return (double)d * px / (double)f->upem;
}

static uint32_t gfi_utf8(const char *s, int n, int *i) {
  unsigned c = (unsigned char)s[*i];
  uint32_t cp;
  int need, k;
  (*i)++;
  if (c < 0x80) return c;
  if (c >= 0xC2 && c <= 0xDF) { cp = c & 0x1F; need = 1; }
  else if (c >= 0xE0 && c <= 0xEF) { cp = c & 0x0F; need = 2; }
  else if (c >= 0xF0 && c <= 0xF4) { cp = c & 0x07; need = 3; }
  else return 0xFFFD;
  for (k = 0; k < need; k++) {
    unsigned cc;
    if (*i >= n) return 0xFFFD;
    cc = (unsigned char)s[*i];
    if ((cc & 0xC0) != 0x80) return 0xFFFD;
    cp = (cp << 6) | (cc & 0x3F);
    (*i)++;
  }
  if ((need == 2 && cp < 0x800) || (need == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
    return 0xFFFD;
  return cp;
}

static int gfi_is_mono_face(const gf_face *f) {
  return f == gfi_emb_face(1, 0) || f == gfi_emb_face(1, 1);
}

/* the one layout routine: returns the total advance in device px; draws when dc != NULL */
static double gfi_run(gf_face *f, double px, const char *s, int n, gfi_dctx *dc) {
  double pen = 0.0;
  int i = 0, prev_gid = -1, sizeq;
  const gf_face *prev_face = NULL;
  gf_face *fb;
  if (!f || !s || px <= 0.0) return 0.0;
  if (n < 0) n = (int)strlen(s);
  sizeq = (int)(px * 4.0 + 0.5);
  if (sizeq < 1) sizeq = 1;
  fb = gfi_emb_face(gfi_is_mono_face(f), f->bold);
  while (i < n) {
    uint32_t cp = gfi_utf8(s, n, &i);
    gf_face *g = f;
    int gid;
    double sc;
    if (cp == '\t') cp = ' ';
    if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) continue;
    gid = gfi_cmap(f, cp);
    if (gid == 0 && fb && fb != f) {
      int g2 = gfi_cmap(fb, cp);
      if (g2) { g = fb; gid = g2; }
    }
    sc = px / (double)g->upem;
    if (prev_face == g && prev_gid >= 0) pen += (double)gfi_kern(g, prev_gid, gid) * sc;
    if (dc) {
      double pos, base;
      int ip, sub;
      const gfi_gl *gl;
      if (!dc->rot) { base = dc->ox; pos = base + pen; }
      else { base = -dc->oy; pos = base + pen; }
      ip = (int)floor(pos);
      sub = (int)((pos - (double)ip) * 4.0 + 0.5);
      if (sub >= 4) { sub = 0; ip++; }
      gl = gfi_glyph(g, gid, sizeq, sub);
      gfi_blit(dc, gl, ip);
    }
    pen += (double)gfi_advance(g, gid) * sc;
    prev_face = g;
    prev_gid = gid;
  }
  return pen;
}

static double gf_text_width(gf_face *f, double px, const char *utf8, int nbytes) {
  return gfi_run(f, px, utf8, nbytes, NULL);
}

static void gf_draw_text(gf_face *f, double px, const char *utf8, int nbytes, double x, double baseline,
                         uint32_t argb, uint32_t *dst, int w, int h, int cx0, int cy0, int cx1, int cy1,
                         int rot90) {
  gfi_dctx dc;
  if (!f || !utf8 || !dst || px <= 0.0 || (argb >> 24) == 0) return;
  if (cx0 < 0) cx0 = 0;
  if (cy0 < 0) cy0 = 0;
  if (cx1 > w) cx1 = w;
  if (cy1 > h) cy1 = h;
  if (cx0 >= cx1 || cy0 >= cy1) return;
  gfi_blend_init();
  dc.dst = dst;
  dc.w = w;
  dc.h = h;
  dc.cx0 = cx0;
  dc.cy0 = cy0;
  dc.cx1 = cx1;
  dc.cy1 = cy1;
  dc.argb = argb;
  dc.rot = rot90 ? 1 : 0;
  dc.ox = x;
  dc.oy = baseline;
  dc.lut = gfi_lut_for(argb);
  gfi_run(f, px, utf8, nbytes, &dc);
}

#undef GFI_TAB
#undef GFI_MAXENT
#undef GFI_MAXBYTES
