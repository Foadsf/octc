/*
 * gb_cocoa.c - macOS (Cocoa) backend of the octc GUI runtime (contract: octgui.h).
 *
 * No Apple header, no framework on the link line: libobjc / AppKit / Foundation /
 * CoreGraphics are dlopen()ed at run time and every Objective-C message is sent through
 * objc_msgSend cast to the exact C prototype of the method. Classes (OctcView,
 * OctcDelegate) are created with the Objective-C runtime API. Any failure (or
 * OCTC_GUI=headless, or no window-server session) leaves the backend headless.
 *
 * Part of ONE amalgamated translation unit: every symbol is static and prefixed gbc_/gb_.
 */
#if defined(__APPLE__)

#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <time.h>
#include <unistd.h>

/* ----------------------------------------------------------------- minimal Cocoa types */

typedef struct { double x, y; } gbc_pt;                    /* NSPoint / CGPoint */
typedef struct { double w, h; } gbc_sz;                    /* NSSize / CGSize */
typedef struct { gbc_pt o; gbc_sz s; } gbc_rect;           /* NSRect / CGRect (32 bytes) */
typedef void (*gbc_imp_t)(void);

#define GBC_QCAP 256

struct gb_win {
  void *user;
  void *window;      /* NSWindow, owned */
  void *view;        /* OctcView, owned */
  uint32_t *buf;     /* private copy of the last presented framebuffer */
  int pw, ph;        /* its size in device px */
  int cursor;
  int inside;        /* pointer is inside the view */
  gb_win *next;
};

typedef struct { gb_win *w; gb_event e; } gbc_qe;

static struct {
  int inited, ok, in_poll, activated;
  long count;
  void *h_objc, *h_appkit, *h_found, *h_cg;

  /* objc runtime */
  void *msg, *msg_stret;
  void *(*getClass)(const char *);
  void *(*selReg)(const char *);
  void *(*allocPair)(void *, const char *, size_t);
  void (*regPair)(void *);
  signed char (*addMethod)(void *, void *, gbc_imp_t, const char *);
  void *(*poolPush)(void);
  void (*poolPop)(void *);
  /* AppKit */
  void (*beep)(void);
  void *runMode;     /* NSDefaultRunLoopMode (NSString *) */
  /* CoreGraphics (all required except those marked optional) */
  void *(*csRGB)(void);
  void *(*dpCreate)(void *, const void *, size_t, void (*)(void *, const void *, size_t));
  void *(*imgCreate)(size_t, size_t, size_t, size_t, size_t, void *, uint32_t, void *,
                     const double *, _Bool, int);
  void (*imgRelease)(void *);
  void (*dpRelease)(void *);
  void (*ctxDraw)(void *, gbc_rect, void *);
  void (*ctxSave)(void *);
  void (*ctxRestore)(void *);
  void (*ctxTranslate)(void *, double, double);
  void (*ctxScale)(void *, double, double);
  void (*ctxFill)(void *, gbc_rect);                          /* optional */
  void (*ctxSetRGB)(void *, double, double, double, double);  /* optional */
  void (*ctxInterp)(void *, int);                             /* optional */
  void *(*sessionDict)(void);                                 /* optional */
  void (*cfRelease)(const void *);                            /* optional */
  void *colorspace;

  /* objects */
  void *app, *delegate, *viewClass, *delegateClass, *caTransaction;
  gb_win *head;
  gb_win *dead;      /* windows destroyed from inside an event callback, freed at end of poll */
  gb_win *dead_tail;
  gbc_qe q[GBC_QCAP];
  int q_head, q_count;
} gbc_g;

/* ----------------------------------------------------------------- message sending */

#define GBC_F(R, ...) ((R (*)(void *, void *, __VA_ARGS__))gbc_g.msg)
#define GBC_F0(R) ((R (*)(void *, void *))gbc_g.msg)
#define GBC_UNUSED(x) ((void)(x))

#if defined(__arm64__) || defined(__aarch64__)
#define GBC_BE "B"
#else
#define GBC_BE "c"
#endif

static void *gbc_sel(const char *n) { return gbc_g.selReg(n); }
static void *gbc_cls(const char *n) { return gbc_g.getClass(n); }

static void *gbc_s0(void *o, const char *s) { return GBC_F0(void *)(o, gbc_sel(s)); }
static void *gbc_s1(void *o, const char *s, void *a) { return GBC_F(void *, void *)(o, gbc_sel(s), a); }
static void gbc_v0(void *o, const char *s) { GBC_F0(void)(o, gbc_sel(s)); }
static void gbc_v1(void *o, const char *s, void *a) { GBC_F(void, void *)(o, gbc_sel(s), a); }
static void gbc_vb(void *o, const char *s, int b) { GBC_F(void, signed char)(o, gbc_sel(s), (signed char)(b ? 1 : 0)); }
static int gbc_b0(void *o, const char *s) { return GBC_F0(unsigned char)(o, gbc_sel(s)) != 0; }
static double gbc_d0(void *o, const char *s) { return GBC_F0(double)(o, gbc_sel(s)); }
static unsigned long gbc_u0(void *o, const char *s) { return GBC_F0(unsigned long)(o, gbc_sel(s)); }

static gbc_rect gbc_rect0(void *o, const char *s) {
  gbc_rect r;
#if defined(__x86_64__)
  memset(&r, 0, sizeof r);
  ((void (*)(gbc_rect *, void *, void *))gbc_g.msg_stret)(&r, o, gbc_sel(s));
#else
  r = ((gbc_rect(*)(void *, void *))gbc_g.msg)(o, gbc_sel(s));
#endif
  return r;
}

static gbc_rect gbc_rect1r(void *o, const char *s, gbc_rect a) {
  gbc_rect r;
#if defined(__x86_64__)
  memset(&r, 0, sizeof r);
  ((void (*)(gbc_rect *, void *, void *, gbc_rect))gbc_g.msg_stret)(&r, o, gbc_sel(s), a);
#else
  r = ((gbc_rect(*)(void *, void *, gbc_rect))gbc_g.msg)(o, gbc_sel(s), a);
#endif
  return r;
}

static void *gbc_nsstr(const char *s) {
  return GBC_F(void *, const char *)(gbc_cls("NSString"), gbc_sel("stringWithUTF8String:"), s ? s : "");
}

static void *gbc_pool(void) { return gbc_g.poolPush ? gbc_g.poolPush() : NULL; }
static void gbc_unpool(void *p) { if (gbc_g.poolPop && p) gbc_g.poolPop(p); }

/* ----------------------------------------------------------------- window table, events */

static gb_win *gbc_by_view(void *v) {
  gb_win *w;
  for (w = gbc_g.head; w; w = w->next) if (w->view == v) return w;
  return NULL;
}

static gb_win *gbc_by_window(void *win) {
  gb_win *w;
  if (!win) return NULL;
  for (w = gbc_g.head; w; w = w->next) if (w->window == win) return w;
  return NULL;
}

static int gbc_valid(gb_win *x) {
  gb_win *w;
  for (w = gbc_g.head; w; w = w->next) if (w == x) return 1;
  return 0;
}

static void gbc_dispatch(gb_win *w, const gb_event *e) {
  gbc_g.count++;
  gui_on_event(w->user, e);
}

/* Events are delivered from inside gb_poll only (contract); anything produced elsewhere
   (setFrame, makeKey, modal panels...) is queued and flushed by the next gb_poll. */
static void gbc_emit(gb_win *w, const gb_event *e) {
  if (!w) return;
  if (gbc_g.in_poll) { gbc_dispatch(w, e); return; }
  if (gbc_g.q_count < GBC_QCAP) {
    gbc_qe *s = &gbc_g.q[(gbc_g.q_head + gbc_g.q_count) % GBC_QCAP];
    s->w = w;
    s->e = *e;
    gbc_g.q_count++;
  }
}

static void gbc_emit_simple(gb_win *w, int type) {
  gb_event e;
  memset(&e, 0, sizeof e);
  e.type = type;
  gbc_emit(w, &e);
}

static void gbc_flush_queue(void) {
  while (gbc_g.q_count > 0) {
    gbc_qe s = gbc_g.q[gbc_g.q_head];
    gbc_g.q_head = (gbc_g.q_head + 1) % GBC_QCAP;
    gbc_g.q_count--;
    if (gbc_valid(s.w)) gbc_dispatch(s.w, &s.e);
  }
}

static void gbc_purge_queue(gb_win *w) {
  int i, n = 0;
  gbc_qe tmp[GBC_QCAP];
  for (i = 0; i < gbc_g.q_count; i++) {
    gbc_qe *s = &gbc_g.q[(gbc_g.q_head + i) % GBC_QCAP];
    if (s->w != w) tmp[n++] = *s;
  }
  for (i = 0; i < n; i++) gbc_g.q[i] = tmp[i];
  gbc_g.q_head = 0;
  gbc_g.q_count = n;
}

static int gbc_mods_from(unsigned long f) {
  int m = 0;
  if (f & (1UL << 17)) m |= GB_MOD_SHIFT;
  if (f & (1UL << 18)) m |= GB_MOD_CTRL;
  if (f & (1UL << 19)) m |= GB_MOD_ALT;
  if (f & (1UL << 20)) m |= GB_MOD_META;
  return m;
}

static int gbc_mods(void *ev) { return gbc_mods_from(gbc_u0(ev, "modifierFlags")); }

/* ----------------------------------------------------------------- view IMPs */

static signed char gbc_imp_yes(void *self, void *sel) { GBC_UNUSED(self); GBC_UNUSED(sel); return 1; }
static signed char gbc_imp_no(void *self, void *sel) { GBC_UNUSED(self); GBC_UNUSED(sel); return 0; }
static signed char gbc_imp_yes1(void *self, void *sel, void *a) {
  GBC_UNUSED(self); GBC_UNUSED(sel); GBC_UNUSED(a);
  return 1;
}

static void gbc_imp_drawRect(void *self, void *sel, gbc_rect dirty) {
  gb_win *w = gbc_by_view(self);
  void *nsctx, *ctx, *dp, *img, *window;
  gbc_rect bounds;
  double sc, iw, ih;
  GBC_UNUSED(sel); GBC_UNUSED(dirty);
  if (!w || !w->buf || w->pw <= 0 || w->ph <= 0) return;
  nsctx = gbc_s0(gbc_cls("NSGraphicsContext"), "currentContext");
  if (!nsctx) return;
  if (GBC_F(unsigned char, void *)(nsctx, gbc_sel("respondsToSelector:"), gbc_sel("CGContext")))
    ctx = gbc_s0(nsctx, "CGContext");
  else
    ctx = gbc_s0(nsctx, "graphicsPort");
  if (!ctx) return;
  window = gbc_s0(self, "window");
  sc = window ? gbc_d0(window, "backingScaleFactor") : 1.0;
  if (!(sc >= 1.0)) sc = 1.0;
  bounds = gbc_rect0(self, "bounds");
  iw = w->pw / sc;
  ih = w->ph / sc;

  dp = gbc_g.dpCreate(NULL, w->buf, (size_t)w->pw * (size_t)w->ph * 4u, NULL);
  if (!dp) return;
  /* kCGImageAlphaNoneSkipFirst (6) | kCGBitmapByteOrder32Little (2 << 12) */
  img = gbc_g.imgCreate((size_t)w->pw, (size_t)w->ph, 8, 32, (size_t)w->pw * 4u, gbc_g.colorspace,
                        6u | (2u << 12), dp, NULL, 0, 0);
  if (!img) { gbc_g.dpRelease(dp); return; }

  gbc_g.ctxSave(ctx);
  if (gbc_g.ctxFill && gbc_g.ctxSetRGB &&
      (fabs(bounds.s.w - iw) > 0.5 || fabs(bounds.s.h - ih) > 0.5)) {
    uint32_t p = w->buf[(size_t)w->pw * (size_t)w->ph - 1];
    gbc_g.ctxSetRGB(ctx, ((p >> 16) & 255) / 255.0, ((p >> 8) & 255) / 255.0, (p & 255) / 255.0, 1.0);
    gbc_g.ctxFill(ctx, bounds);
  }
  if (gbc_g.ctxInterp) gbc_g.ctxInterp(ctx, 1 /* kCGInterpolationNone */);
  /* The view is flipped (CTM already y-down); undo that locally so the image is upright and
     pin it to the top-left corner. */
  gbc_g.ctxTranslate(ctx, 0.0, bounds.s.h);
  gbc_g.ctxScale(ctx, 1.0, -1.0);
  {
    gbc_rect r;
    r.o.x = 0.0; r.o.y = bounds.s.h - ih; r.s.w = iw; r.s.h = ih;
    gbc_g.ctxDraw(ctx, r, img);
  }
  gbc_g.ctxRestore(ctx);
  gbc_g.imgRelease(img);
  gbc_g.dpRelease(dp);
}

static void gbc_mouse(void *self, void *ev, int type, int button) {
  gb_win *w = gbc_by_view(self);
  gb_event e;
  gbc_pt p;
  if (!w) return;
  memset(&e, 0, sizeof e);
  e.type = type;
  p = GBC_F0(gbc_pt)(ev, gbc_sel("locationInWindow"));
  p = GBC_F(gbc_pt, gbc_pt, void *)(self, gbc_sel("convertPoint:fromView:"), p, NULL);
  e.x = (int)floor(p.x);
  e.y = (int)floor(p.y);
  e.mods = gbc_mods(ev);
  e.button = button;
  if (type == GB_EV_MOUSE_DOWN) {
    long c = GBC_F0(long)(ev, gbc_sel("clickCount"));
    e.clicks = c >= 2 ? 2 : 1;
  }
  w->inside = 1;
  gbc_emit(w, &e);
}

static void gbc_imp_mouseDown(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_DOWN, 1); }
static void gbc_imp_mouseUp(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_UP, 1); }
static void gbc_imp_rightDown(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_DOWN, 3); }
static void gbc_imp_rightUp(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_UP, 3); }
static void gbc_imp_otherDown(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_DOWN, 2); }
static void gbc_imp_otherUp(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_UP, 2); }
static void gbc_imp_moved(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_mouse(self, ev, GB_EV_MOUSE_MOVE, 0); }

static void gbc_imp_entered(void *self, void *sel, void *ev) {
  gb_win *w = gbc_by_view(self);
  GBC_UNUSED(sel); GBC_UNUSED(ev);
  if (w) w->inside = 1;
}

static void gbc_imp_exited(void *self, void *sel, void *ev) {
  gb_win *w = gbc_by_view(self);
  GBC_UNUSED(sel); GBC_UNUSED(ev);
  if (!w) return;
  w->inside = 0;
  gbc_emit_simple(w, GB_EV_LEAVE);
}

static void gbc_imp_scroll(void *self, void *sel, void *ev) {
  gb_win *w = gbc_by_view(self);
  gb_event e;
  gbc_pt p;
  double dy;
  GBC_UNUSED(sel);
  if (!w) return;
  if (GBC_F0(unsigned char)(ev, gbc_sel("hasPreciseScrollingDeltas")))
    dy = gbc_d0(ev, "scrollingDeltaY") / 10.0;
  else
    dy = gbc_d0(ev, "scrollingDeltaY");
  if (dy == 0.0) return;
  memset(&e, 0, sizeof e);
  e.type = GB_EV_WHEEL;
  p = GBC_F0(gbc_pt)(ev, gbc_sel("locationInWindow"));
  p = GBC_F(gbc_pt, gbc_pt, void *)(self, gbc_sel("convertPoint:fromView:"), p, NULL);
  e.x = (int)floor(p.x);
  e.y = (int)floor(p.y);
  e.mods = gbc_mods(ev);
  e.wheel = dy; /* Cocoa: positive = wheel rotated away from the user */
  gbc_emit(w, &e);
}

/* UTF-8 of an NSString, or NULL */
static const char *gbc_utf8(void *nsstr) {
  if (!nsstr) return NULL;
  return GBC_F0(const char *)(nsstr, gbc_sel("UTF8String"));
}

/* private-use code points U+F700..U+F8FF (Cocoa function-key characters): EF 9C 80 .. EF A3 BF */
static int gbc_is_pua(const char *s) {
  unsigned char a = (unsigned char)s[0], b = (unsigned char)s[1];
  return a == 0xEF && b >= 0x9C && b <= 0xA3;
}

static void gbc_key(void *self, void *ev, int down) {
  gb_win *w = gbc_by_view(self);
  gb_event e;
  unsigned short code;
  const char *nm = NULL;
  char fk[8];
  static const unsigned short fcodes[12] = {122, 120, 99, 118, 96, 97, 98, 100, 101, 109, 103, 111};
  int i;
  if (!w) return;
  memset(&e, 0, sizeof e);
  e.type = down ? GB_EV_KEY_DOWN : GB_EV_KEY_UP;
  e.mods = gbc_mods(ev);
  code = GBC_F0(unsigned short)(ev, gbc_sel("keyCode"));
  switch (code) {
    case 36: case 76: nm = "return"; break;
    case 53: nm = "escape"; break;
    case 51: nm = "backspace"; break;
    case 117: nm = "delete"; break;
    case 48: nm = "tab"; break;
    case 49: nm = "space"; break;
    case 123: nm = "leftarrow"; break;
    case 124: nm = "rightarrow"; break;
    case 125: nm = "downarrow"; break;
    case 126: nm = "uparrow"; break;
    case 115: nm = "home"; break;
    case 119: nm = "end"; break;
    case 116: nm = "pageup"; break;
    case 121: nm = "pagedown"; break;
    case 114: nm = "insert"; break;
    default:
      for (i = 0; i < 12; i++)
        if (fcodes[i] == code) { snprintf(fk, sizeof fk, "f%d", i + 1); nm = fk; break; }
      break;
  }
  if (nm) {
    snprintf(e.key, sizeof e.key, "%s", nm);
  } else {
    const char *c = gbc_utf8(gbc_s0(ev, "charactersIgnoringModifiers"));
    if (c && c[0] && !gbc_is_pua(c)) {
      unsigned char lead = (unsigned char)c[0];
      size_t n = lead < 0x80 ? 1 : (lead >= 0xF0 ? 4 : (lead >= 0xE0 ? 3 : 2));
      if (lead >= 0x20 && lead != 0x7F && n < sizeof e.key && strlen(c) >= n) {
        memcpy(e.key, c, n);
        e.key[n] = 0;
        if (n == 1 && e.key[0] >= 'A' && e.key[0] <= 'Z') e.key[0] = (char)(e.key[0] - 'A' + 'a');
      }
    }
  }
  if (down && !(e.mods & (GB_MOD_CTRL | GB_MOD_META))) {
    if (code == 51) {
      e.text[0] = '\b';
    } else if (code == 76) {
      e.text[0] = '\r';
    } else {
      const char *t = gbc_utf8(gbc_s0(ev, "characters"));
      if (t && t[0] && !gbc_is_pua(t) && strlen(t) < sizeof e.text) {
        if (!((unsigned char)t[0] < 0x20 && t[0] != '\r' && t[0] != '\t' && t[0] != 0x1b))
          strcpy(e.text, t);
      }
    }
  }
  gbc_emit(w, &e);
}

static void gbc_imp_keyDown(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_key(self, ev, 1); }
static void gbc_imp_keyUp(void *self, void *sel, void *ev) { GBC_UNUSED(sel); gbc_key(self, ev, 0); }

static void gbc_imp_flagsChanged(void *self, void *sel, void *ev) {
  gb_win *w = gbc_by_view(self);
  gb_event e;
  unsigned short code;
  unsigned long flags, bit;
  const char *nm;
  GBC_UNUSED(sel);
  if (!w) return;
  code = GBC_F0(unsigned short)(ev, gbc_sel("keyCode"));
  flags = gbc_u0(ev, "modifierFlags");
  switch (code) {
    case 56: case 60: nm = "shift"; bit = 1UL << 17; break;
    case 59: case 62: nm = "control"; bit = 1UL << 18; break;
    case 58: case 61: nm = "alt"; bit = 1UL << 19; break;
    case 55: case 54: nm = "meta"; bit = 1UL << 20; break;
    default: return; /* caps lock, fn */
  }
  memset(&e, 0, sizeof e);
  e.type = (flags & bit) ? GB_EV_KEY_DOWN : GB_EV_KEY_UP;
  e.mods = gbc_mods_from(flags);
  snprintf(e.key, sizeof e.key, "%s", nm);
  gbc_emit(w, &e);
}

static void *gbc_cursor_obj(int c) {
  void *k = gbc_cls("NSCursor");
  switch (c) {
    case GB_CURSOR_IBEAM: return gbc_s0(k, "IBeamCursor");
    case GB_CURSOR_HAND: return gbc_s0(k, "pointingHandCursor");
    default: return gbc_s0(k, "arrowCursor"); /* WAIT: no public busy cursor */
  }
}

static void gbc_imp_resetCursorRects(void *self, void *sel) {
  gb_win *w = gbc_by_view(self);
  GBC_UNUSED(sel);
  if (!w) return;
  GBC_F(void, gbc_rect, void *)(self, gbc_sel("addCursorRect:cursor:"), gbc_rect0(self, "bounds"),
                                gbc_cursor_obj(w->cursor));
}

/* ----------------------------------------------------------------- delegate IMPs */

static void gbc_win_geometry(void *window, int *x, int *y, int *cw, int *ch) {
  gbc_rect f = gbc_rect0(window, "frame");
  gbc_rect c = gbc_rect1r(window, "contentRectForFrameRect:", f);
  if (x) *x = (int)lround(f.o.x);
  if (y) *y = (int)lround(c.o.y);
  if (cw) *cw = (int)lround(c.s.w);
  if (ch) *ch = (int)lround(c.s.h);
}

static signed char gbc_imp_shouldClose(void *self, void *sel, void *sender) {
  gb_win *w = gbc_by_window(sender);
  GBC_UNUSED(self); GBC_UNUSED(sel);
  if (w) gbc_emit_simple(w, GB_EV_CLOSE);
  return 0;
}

static void gbc_imp_didResize(void *self, void *sel, void *note) {
  gb_win *w = gbc_by_window(gbc_s0(note, "object"));
  gb_event e;
  GBC_UNUSED(self); GBC_UNUSED(sel);
  if (!w) return;
  memset(&e, 0, sizeof e);
  e.type = GB_EV_RESIZE;
  gbc_win_geometry(w->window, NULL, NULL, &e.w, &e.h);
  gbc_emit(w, &e);
}

static void gbc_imp_didMove(void *self, void *sel, void *note) {
  gb_win *w = gbc_by_window(gbc_s0(note, "object"));
  gb_event e;
  GBC_UNUSED(self); GBC_UNUSED(sel);
  if (!w) return;
  memset(&e, 0, sizeof e);
  e.type = GB_EV_MOVE;
  gbc_win_geometry(w->window, &e.x, &e.y, NULL, NULL);
  gbc_emit(w, &e);
}

static void gbc_imp_becomeKey(void *self, void *sel, void *note) {
  gb_win *w = gbc_by_window(gbc_s0(note, "object"));
  GBC_UNUSED(self); GBC_UNUSED(sel);
  if (w) gbc_emit_simple(w, GB_EV_FOCUS_IN);
}

static void gbc_imp_resignKey(void *self, void *sel, void *note) {
  gb_win *w = gbc_by_window(gbc_s0(note, "object"));
  GBC_UNUSED(self); GBC_UNUSED(sel);
  if (w) gbc_emit_simple(w, GB_EV_FOCUS_OUT);
}

static void gbc_imp_backing(void *self, void *sel, void *note) {
  gb_win *w = gbc_by_window(gbc_s0(note, "object"));
  GBC_UNUSED(self); GBC_UNUSED(sel);
  if (w) gbc_emit_simple(w, GB_EV_EXPOSE);
}

static void gbc_close_all(void) {
  gb_win *list[64];
  int n = 0, i;
  gb_win *w;
  for (w = gbc_g.head; w && n < 64; w = w->next) list[n++] = w;
  for (i = 0; i < n; i++)
    if (gbc_valid(list[i])) gbc_emit_simple(list[i], GB_EV_CLOSE);
}

static void gbc_imp_quit(void *self, void *sel, void *sender) {
  GBC_UNUSED(self); GBC_UNUSED(sel); GBC_UNUSED(sender);
  gbc_close_all();
}

static void gbc_imp_closeKey(void *self, void *sel, void *sender) {
  gb_win *w;
  GBC_UNUSED(self); GBC_UNUSED(sel); GBC_UNUSED(sender);
  w = gbc_by_window(gbc_s0(gbc_g.app, "keyWindow"));
  if (w) gbc_emit_simple(w, GB_EV_CLOSE);
}

static unsigned long gbc_imp_shouldTerminate(void *self, void *sel, void *sender) {
  GBC_UNUSED(self); GBC_UNUSED(sel); GBC_UNUSED(sender);
  gbc_close_all();
  return 0; /* NSTerminateCancel: the core decides */
}

/* ----------------------------------------------------------------- init */

static void *gbc_sym(const char *name) {
  void *p = NULL;
  if (gbc_g.h_objc) p = dlsym(gbc_g.h_objc, name);
  if (!p && gbc_g.h_appkit) p = dlsym(gbc_g.h_appkit, name);
  if (!p && gbc_g.h_found) p = dlsym(gbc_g.h_found, name);
  if (!p && gbc_g.h_cg) p = dlsym(gbc_g.h_cg, name);
#ifdef RTLD_DEFAULT
  if (!p) p = dlsym(RTLD_DEFAULT, name);
#endif
  return p;
}

#define GBC_REQ(field, name) \
  do { gbc_g.field = (__typeof__(gbc_g.field))gbc_sym(name); if (!gbc_g.field) return 0; } while (0)
#define GBC_OPT(field, name) \
  do { gbc_g.field = (__typeof__(gbc_g.field))gbc_sym(name); } while (0)

static int gbc_load(void) {
  const char *e = getenv("OCTC_GUI");
  void *p;
  if (e && strcmp(e, "headless") == 0) return 0;
  gbc_g.h_objc = dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY);
  gbc_g.h_found = dlopen("/System/Library/Frameworks/Foundation.framework/Foundation", RTLD_LAZY);
  gbc_g.h_appkit = dlopen("/System/Library/Frameworks/AppKit.framework/AppKit", RTLD_LAZY);
  gbc_g.h_cg = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_LAZY);
  if (!gbc_g.h_cg)
    gbc_g.h_cg = dlopen("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices", RTLD_LAZY);
  (void)dlopen("/System/Library/Frameworks/QuartzCore.framework/QuartzCore", RTLD_LAZY); /* optional */
  if (!gbc_g.h_objc || !gbc_g.h_appkit || !gbc_g.h_found || !gbc_g.h_cg) return 0;

  gbc_g.msg = gbc_sym("objc_msgSend");
  if (!gbc_g.msg) return 0;
#if defined(__x86_64__)
  gbc_g.msg_stret = gbc_sym("objc_msgSend_stret");
  if (!gbc_g.msg_stret) return 0;
#endif
  GBC_REQ(getClass, "objc_getClass");
  GBC_REQ(selReg, "sel_registerName");
  GBC_REQ(allocPair, "objc_allocateClassPair");
  GBC_REQ(regPair, "objc_registerClassPair");
  GBC_REQ(addMethod, "class_addMethod");
  GBC_REQ(poolPush, "objc_autoreleasePoolPush");
  GBC_REQ(poolPop, "objc_autoreleasePoolPop");
  GBC_REQ(beep, "NSBeep");
  GBC_REQ(csRGB, "CGColorSpaceCreateDeviceRGB");
  GBC_REQ(dpCreate, "CGDataProviderCreateWithData");
  GBC_REQ(imgCreate, "CGImageCreate");
  GBC_REQ(imgRelease, "CGImageRelease");
  GBC_REQ(dpRelease, "CGDataProviderRelease");
  GBC_REQ(ctxDraw, "CGContextDrawImage");
  GBC_REQ(ctxSave, "CGContextSaveGState");
  GBC_REQ(ctxRestore, "CGContextRestoreGState");
  GBC_REQ(ctxTranslate, "CGContextTranslateCTM");
  GBC_REQ(ctxScale, "CGContextScaleCTM");
  GBC_OPT(ctxFill, "CGContextFillRect");
  GBC_OPT(ctxSetRGB, "CGContextSetRGBFillColor");
  GBC_OPT(ctxInterp, "CGContextSetInterpolationQuality");
  GBC_OPT(sessionDict, "CGSessionCopyCurrentDictionary");
  GBC_OPT(cfRelease, "CFRelease");
  p = gbc_sym("NSDefaultRunLoopMode");
  if (!p) return 0;
  gbc_g.runMode = *(void **)p;
  if (!gbc_g.runMode) return 0;
  return 1;
}

static void *gbc_make_class(const char *name, const char *super) {
  void *sup = gbc_cls(super), *c;
  if (!sup) return NULL;
  c = gbc_g.allocPair(sup, name, 0);
  return c; /* NULL if it already exists */
}

#define GBC_ADD(cls, selname, fn, enc) \
  gbc_g.addMethod((cls), gbc_sel(selname), (gbc_imp_t)(fn), (enc))

static int gbc_register_classes(void) {
  void *v, *d;
  const char *rect_enc = "v@:{CGRect={CGPoint=dd}{CGSize=dd}}";
  v = gbc_make_class("OctcView", "NSView");
  if (v) {
    GBC_ADD(v, "isFlipped", gbc_imp_yes, GBC_BE "@:");
    GBC_ADD(v, "isOpaque", gbc_imp_yes, GBC_BE "@:");
    GBC_ADD(v, "acceptsFirstResponder", gbc_imp_yes, GBC_BE "@:");
    GBC_ADD(v, "mouseDownCanMoveWindow", gbc_imp_no, GBC_BE "@:");
    GBC_ADD(v, "acceptsFirstMouse:", gbc_imp_yes1, GBC_BE "@:@");
    GBC_ADD(v, "drawRect:", gbc_imp_drawRect, rect_enc);
    GBC_ADD(v, "mouseDown:", gbc_imp_mouseDown, "v@:@");
    GBC_ADD(v, "mouseUp:", gbc_imp_mouseUp, "v@:@");
    GBC_ADD(v, "mouseDragged:", gbc_imp_moved, "v@:@");
    GBC_ADD(v, "mouseMoved:", gbc_imp_moved, "v@:@");
    GBC_ADD(v, "mouseEntered:", gbc_imp_entered, "v@:@");
    GBC_ADD(v, "mouseExited:", gbc_imp_exited, "v@:@");
    GBC_ADD(v, "rightMouseDown:", gbc_imp_rightDown, "v@:@");
    GBC_ADD(v, "rightMouseUp:", gbc_imp_rightUp, "v@:@");
    GBC_ADD(v, "rightMouseDragged:", gbc_imp_moved, "v@:@");
    GBC_ADD(v, "otherMouseDown:", gbc_imp_otherDown, "v@:@");
    GBC_ADD(v, "otherMouseUp:", gbc_imp_otherUp, "v@:@");
    GBC_ADD(v, "otherMouseDragged:", gbc_imp_moved, "v@:@");
    GBC_ADD(v, "scrollWheel:", gbc_imp_scroll, "v@:@");
    GBC_ADD(v, "keyDown:", gbc_imp_keyDown, "v@:@");
    GBC_ADD(v, "keyUp:", gbc_imp_keyUp, "v@:@");
    GBC_ADD(v, "flagsChanged:", gbc_imp_flagsChanged, "v@:@");
    GBC_ADD(v, "resetCursorRects", gbc_imp_resetCursorRects, "v@:");
    gbc_g.regPair(v);
  } else {
    v = gbc_cls("OctcView");
  }
  d = gbc_make_class("OctcDelegate", "NSObject");
  if (d) {
    GBC_ADD(d, "windowShouldClose:", gbc_imp_shouldClose, GBC_BE "@:@");
    GBC_ADD(d, "windowDidResize:", gbc_imp_didResize, "v@:@");
    GBC_ADD(d, "windowDidMove:", gbc_imp_didMove, "v@:@");
    GBC_ADD(d, "windowDidBecomeKey:", gbc_imp_becomeKey, "v@:@");
    GBC_ADD(d, "windowDidResignKey:", gbc_imp_resignKey, "v@:@");
    GBC_ADD(d, "windowDidChangeBackingProperties:", gbc_imp_backing, "v@:@");
    GBC_ADD(d, "octcQuit:", gbc_imp_quit, "v@:@");
    GBC_ADD(d, "octcCloseKey:", gbc_imp_closeKey, "v@:@");
    GBC_ADD(d, "applicationShouldTerminate:", gbc_imp_shouldTerminate, "Q@:@");
    gbc_g.regPair(d);
  } else {
    d = gbc_cls("OctcDelegate");
  }
  gbc_g.viewClass = v;
  gbc_g.delegateClass = d;
  return v && d;
}

static void gbc_build_menu(void) {
  void *menubar = gbc_s0(gbc_s0(gbc_cls("NSMenu"), "alloc"), "init");
  void *appItem = gbc_s0(gbc_s0(gbc_cls("NSMenuItem"), "alloc"), "init");
  void *appMenu = gbc_s0(gbc_s0(gbc_cls("NSMenu"), "alloc"), "init");
  void *quit, *close;
  gbc_v1(menubar, "addItem:", appItem);

  close = GBC_F(void *, void *, void *, void *)(gbc_s0(gbc_cls("NSMenuItem"), "alloc"),
              gbc_sel("initWithTitle:action:keyEquivalent:"), gbc_nsstr("Close Window"),
              gbc_sel("octcCloseKey:"), gbc_nsstr("w"));
  gbc_v1(close, "setTarget:", gbc_g.delegate);
  gbc_v1(appMenu, "addItem:", close);

  quit = GBC_F(void *, void *, void *, void *)(gbc_s0(gbc_cls("NSMenuItem"), "alloc"),
              gbc_sel("initWithTitle:action:keyEquivalent:"), gbc_nsstr("Quit"),
              gbc_sel("octcQuit:"), gbc_nsstr("q"));
  gbc_v1(quit, "setTarget:", gbc_g.delegate);
  gbc_v1(appMenu, "addItem:", quit);

  gbc_v1(appItem, "setSubmenu:", appMenu);
  gbc_v1(gbc_g.app, "setMainMenu:", menubar);
  /* menubar/appItem/appMenu/quit/close intentionally kept alive for the process lifetime */
}

static int gb_init(void) {
  void *pool;
  if (gbc_g.inited) return gbc_g.ok;
  gbc_g.inited = 1;
  gbc_g.ok = 0;
  if (!gbc_load()) return 0;
  if (gbc_g.sessionDict) { /* no window-server session (ssh, launchd daemon): stay headless */
    void *d = gbc_g.sessionDict();
    if (!d) return 0;
    if (gbc_g.cfRelease) gbc_g.cfRelease(d);
  }
  gbc_g.colorspace = gbc_g.csRGB();
  if (!gbc_g.colorspace) return 0;
  pool = gbc_pool();
  if (!gbc_cls("NSApplication") || !gbc_cls("NSWindow") || !gbc_cls("NSString") || !gbc_cls("NSView") ||
      !gbc_register_classes()) {
    gbc_unpool(pool);
    return 0;
  }
  gbc_g.caTransaction = gbc_cls("CATransaction");
  gbc_g.app = gbc_s0(gbc_cls("NSApplication"), "sharedApplication");
  if (!gbc_g.app) { gbc_unpool(pool); return 0; }
  gbc_g.delegate = gbc_s0(gbc_s0(gbc_g.delegateClass, "alloc"), "init");
  GBC_F(unsigned char, long)(gbc_g.app, gbc_sel("setActivationPolicy:"), 0 /* Regular */);
  gbc_v1(gbc_g.app, "setDelegate:", gbc_g.delegate);
  gbc_build_menu();
  gbc_v0(gbc_g.app, "finishLaunching");
  gbc_unpool(pool);
  gbc_g.ok = 1;
  return 1;
}

/* ----------------------------------------------------------------- screens */

static void *gbc_primary_screen(void) {
  void *k = gbc_cls("NSScreen");
  void *arr = gbc_s0(k, "screens");
  if (arr && gbc_u0(arr, "count") > 0)
    return GBC_F(void *, unsigned long)(arr, gbc_sel("objectAtIndex:"), 0UL);
  return gbc_s0(k, "mainScreen");
}

static void gb_screen_size(int *w, int *h) {
  int ow = 1920, oh = 1080;
  if (gb_init()) {
    void *pool = gbc_pool();
    void *s = gbc_primary_screen();
    if (s) {
      gbc_rect f = gbc_rect0(s, "frame");
      if (f.s.w >= 1 && f.s.h >= 1) { ow = (int)lround(f.s.w); oh = (int)lround(f.s.h); }
    }
    gbc_unpool(pool);
  }
  if (w) *w = ow;
  if (h) *h = oh;
}

static void gb_screen_mm(double *w, double *h) {
  typedef struct { double w, h; } cg_size;
  *w = *h = 0;
  if (gb_init()) {
    uint32_t (*mainid)(void) = (uint32_t(*)(void))gbc_sym("CGMainDisplayID");
    cg_size (*sz)(uint32_t) = (cg_size(*)(uint32_t))gbc_sym("CGDisplayScreenSize");
    if (mainid && sz) {
      cg_size s = sz(mainid());
      if (s.w > 0 && s.h > 0) { *w = s.w; *h = s.h; }
    }
  }
}

static double gb_screen_scale(void) {
  double sc = 1.0;
  if (gb_init()) {
    void *pool = gbc_pool();
    void *s = gbc_primary_screen();
    if (s) sc = gbc_d0(s, "backingScaleFactor");
    gbc_unpool(pool);
  }
  return sc >= 1.0 ? sc : 1.0;
}

/* ----------------------------------------------------------------- windows */

static unsigned long gbc_style(int resizable) {
  /* titled | closable | miniaturizable [| resizable] */
  return 1UL | 2UL | 4UL | (resizable ? 8UL : 0UL);
}

static gb_win *gb_create(void *user, const char *title_utf8, int x, int y, int cw, int ch,
                         int resizable, int min_w, int min_h) {
  gb_win *w;
  void *pool, *win, *view, *ta;
  gbc_rect r;
  gbc_sz mn;
  if (!gb_init()) return NULL;
  if (cw < 1) cw = 1;
  if (ch < 1) ch = 1;
  pool = gbc_pool();
  w = (gb_win *)calloc(1, sizeof *w);
  if (!w) { gbc_unpool(pool); return NULL; }
  w->user = user;

  r.o.x = x; r.o.y = y; r.s.w = cw; r.s.h = ch;
  view = GBC_F(void *, gbc_rect)(gbc_s0(gbc_g.viewClass, "alloc"), gbc_sel("initWithFrame:"), r);
  win = GBC_F(void *, gbc_rect, unsigned long, unsigned long, signed char)(
      gbc_s0(gbc_cls("NSWindow"), "alloc"), gbc_sel("initWithContentRect:styleMask:backing:defer:"), r,
      gbc_style(resizable), 2UL /* NSBackingStoreBuffered */, 0);
  if (!view || !win) {
    free(w);
    gbc_unpool(pool);
    return NULL;
  }
  w->view = view;
  w->window = win;
  w->cursor = GB_CURSOR_ARROW;

  gbc_vb(win, "setReleasedWhenClosed:", 0);
  gbc_v1(win, "setDelegate:", gbc_g.delegate);
  gbc_vb(win, "setAcceptsMouseMovedEvents:", 1);
  gbc_v1(win, "setTitle:", gbc_nsstr(title_utf8));
  mn.w = resizable && min_w > 0 ? min_w : 0;
  mn.h = resizable && min_h > 0 ? min_h : 0;
  GBC_F(void, gbc_sz)(win, gbc_sel("setContentMinSize:"), mn);
  gbc_v1(win, "setContentView:", view);
  gbc_v1(win, "makeFirstResponder:", view);

  {
    gbc_rect z;
    memset(&z, 0, sizeof z);
    /* NSTrackingMouseEnteredAndExited(1) | MouseMoved(2) | ActiveAlways(0x80) | InVisibleRect(0x200) */
    ta = GBC_F(void *, gbc_rect, unsigned long, void *, void *)(
        gbc_s0(gbc_cls("NSTrackingArea"), "alloc"), gbc_sel("initWithRect:options:owner:userInfo:"), z,
        0x283UL, view, NULL);
    if (ta) {
      gbc_v1(view, "addTrackingArea:", ta);
      gbc_v0(ta, "release");
    }
  }

  w->next = gbc_g.head;
  gbc_g.head = w;
  gbc_unpool(pool);
  return w;
}

static void gbc_free_win(gb_win *w) {
  void *pool = gbc_pool();
  gbc_v1(w->window, "setDelegate:", NULL);
  gbc_v1(w->window, "orderOut:", NULL);
  gbc_v1(w->window, "setContentView:", NULL);
  gbc_v0(w->window, "close");
  gbc_v0(w->window, "release");
  gbc_v0(w->view, "release");
  gbc_unpool(pool);
  free(w->buf);
  free(w);
}

static void gb_destroy(gb_win *w) {
  gb_win **pp;
  if (!w) return;
  for (pp = &gbc_g.head; *pp; pp = &(*pp)->next)
    if (*pp == w) { *pp = w->next; break; }
  gbc_purge_queue(w);
  if (!gbc_g.ok) { free(w); return; }
  if (gbc_g.in_poll) { /* may be called from inside one of our own callbacks: free later */
    gbc_vb(w->window, "setReleasedWhenClosed:", 0);
    w->next = gbc_g.dead;
    gbc_g.dead = w;
    if (!gbc_g.dead_tail) gbc_g.dead_tail = w;
    return;
  }
  gbc_free_win(w);
}

static void gbc_reap(void) {
  gb_win *w = gbc_g.dead, *n;
  gbc_g.dead = NULL;
  gbc_g.dead_tail = NULL;
  for (; w; w = n) { n = w->next; gbc_free_win(w); }
}

static void gb_show(gb_win *w, int visible) {
  void *pool;
  if (!w || !gbc_g.ok) return;
  pool = gbc_pool();
  if (visible) {
    if (!gbc_g.activated) {
      gbc_vb(gbc_g.app, "activateIgnoringOtherApps:", 1);
      gbc_g.activated = 1;
    }
    gbc_v1(w->window, "makeKeyAndOrderFront:", NULL);
  } else {
    gbc_v1(w->window, "orderOut:", NULL);
  }
  gbc_unpool(pool);
}

static void gb_set_title(gb_win *w, const char *title_utf8) {
  void *pool;
  if (!w || !gbc_g.ok) return;
  pool = gbc_pool();
  gbc_v1(w->window, "setTitle:", gbc_nsstr(title_utf8));
  gbc_unpool(pool);
}

static void gb_set_geometry(gb_win *w, int x, int y, int cw, int ch) {
  void *pool;
  gbc_rect c, f;
  if (!w || !gbc_g.ok) return;
  if (cw < 1) cw = 1;
  if (ch < 1) ch = 1;
  pool = gbc_pool();
  c.o.x = x; c.o.y = y; c.s.w = cw; c.s.h = ch;
  f = gbc_rect1r(w->window, "frameRectForContentRect:", c);
  GBC_F(void, gbc_rect, signed char)(w->window, gbc_sel("setFrame:display:"), f, 1);
  gbc_unpool(pool);
}

static void gb_set_resizable(gb_win *w, int resizable, int min_w, int min_h) {
  void *pool;
  gbc_sz mn;
  if (!w || !gbc_g.ok) return;
  pool = gbc_pool();
  GBC_F(void, unsigned long)(w->window, gbc_sel("setStyleMask:"), gbc_style(resizable));
  mn.w = resizable && min_w > 0 ? min_w : 0;
  mn.h = resizable && min_h > 0 ? min_h : 0;
  GBC_F(void, gbc_sz)(w->window, gbc_sel("setContentMinSize:"), mn);
  gbc_unpool(pool);
}

static double gb_scale(gb_win *w) {
  double sc = 1.0;
  if (w && gbc_g.ok) sc = gbc_d0(w->window, "backingScaleFactor");
  return sc >= 1.0 ? sc : 1.0;
}

static void gb_present(gb_win *w, const uint32_t *argb, int pw, int ph) {
  void *pool;
  size_t n;
  if (!w || !argb || pw <= 0 || ph <= 0 || !gbc_g.ok) return;
  n = (size_t)pw * (size_t)ph;
  if (!w->buf || w->pw != pw || w->ph != ph) {
    uint32_t *nb = (uint32_t *)realloc(w->buf, n * sizeof(uint32_t));
    if (!nb) return;
    w->buf = nb;
    w->pw = pw;
    w->ph = ph;
  }
  memcpy(w->buf, argb, n * sizeof(uint32_t));
  pool = gbc_pool();
  gbc_vb(w->view, "setNeedsDisplay:", 1);
  gbc_v0(w->view, "displayIfNeeded");
  if (gbc_g.caTransaction) gbc_v0(gbc_g.caTransaction, "flush");
  gbc_unpool(pool);
}

static void gb_set_cursor(gb_win *w, int cursor) {
  void *pool;
  if (!w || !gbc_g.ok) return;
  w->cursor = cursor;
  pool = gbc_pool();
  gbc_v1(w->window, "invalidateCursorRectsForView:", w->view);
  if (w->inside) gbc_v0(gbc_cursor_obj(cursor), "set");
  gbc_unpool(pool);
}

static void gb_raise(gb_win *w) {
  void *pool;
  if (!w || !gbc_g.ok) return;
  pool = gbc_pool();
  gbc_vb(gbc_g.app, "activateIgnoringOtherApps:", 1);
  gbc_g.activated = 1;
  gbc_v1(w->window, "makeKeyAndOrderFront:", NULL);
  gbc_unpool(pool);
}

static void gbc_sleep(double s) {
  struct timespec ts;
  if (s <= 0) return;
  ts.tv_sec = (time_t)s;
  ts.tv_nsec = (long)((s - (double)ts.tv_sec) * 1e9);
  nanosleep(&ts, NULL);
}

static int gb_poll(double timeout_s) {
  long before;
  int first = 1, iter, saved;
  if (!gb_init()) {
    double t = timeout_s < 0 || timeout_s > 0.05 ? 0.05 : timeout_s;
    gbc_sleep(t);
    return 0;
  }
  saved = gbc_g.in_poll;
  gbc_g.in_poll = 1;
  before = gbc_g.count;
  gbc_flush_queue();
  for (iter = 0; iter < 512; iter++) {
    void *pool = gbc_pool();
    void *date, *ev, *cls = gbc_cls("NSDate");
    if (first && timeout_s < 0) date = gbc_s0(cls, "distantFuture");
    else if (first && timeout_s > 0)
      date = GBC_F(void *, double)(cls, gbc_sel("dateWithTimeIntervalSinceNow:"), timeout_s);
    else date = gbc_s0(cls, "distantPast");
    ev = GBC_F(void *, unsigned long, void *, void *, signed char)(
        gbc_g.app, gbc_sel("nextEventMatchingMask:untilDate:inMode:dequeue:"), ~0UL, date, gbc_g.runMode, 1);
    first = 0;
    if (!ev) { gbc_unpool(pool); break; }
    gbc_v1(gbc_g.app, "sendEvent:", ev);
    gbc_v0(gbc_g.app, "updateWindows");
    gbc_unpool(pool);
    gbc_flush_queue();
  }
  gbc_reap();
  gbc_g.in_poll = saved;
  return (int)(gbc_g.count - before);
}

/* ----------------------------------------------------------------- file dialog, beep */

static void gbc_add_types(void *arr, const char *pattern) {
  char buf[512], *tok, *save = NULL;
  size_t i;
  if (!pattern) return;
  snprintf(buf, sizeof buf, "%s", pattern);
  for (i = 0; buf[i]; i++) if (buf[i] == ',' || buf[i] == ' ') buf[i] = ';';
  for (tok = buf; tok; tok = save) {
    char *semi = strchr(tok, ';');
    if (semi) { *semi = 0; save = semi + 1; } else save = NULL;
    if (tok[0] == '*' && tok[1] == '.') tok += 2;
    else if (tok[0] == '.') tok += 1;
    if (!tok[0] || strchr(tok, '*') || strchr(tok, '?')) continue; /* "*" / "*.*" = anything */
    gbc_v1(arr, "addObject:", gbc_nsstr(tok));
  }
}

static int gb_file_dialog(int save, const char *title, const char *filters, const char *initial, int multi,
                          char *out, int outlen, int *index) {
  void *pool, *panel, *types, *res;
  long rc;
  const char *path;
  int ok = 0;
  (void)index;
  if (!gb_init()) return -1;
  if (!out || outlen < 2) return 0;
  pool = gbc_pool();
  panel = gbc_s0(gbc_cls(save ? "NSSavePanel" : "NSOpenPanel"), save ? "savePanel" : "openPanel");
  if (!panel) { gbc_unpool(pool); return -1; }
  if (title && title[0]) {
    gbc_v1(panel, "setTitle:", gbc_nsstr(title));
    gbc_v1(panel, "setMessage:", gbc_nsstr(title));
  }
  if (!save) {
    gbc_vb(panel, "setCanChooseFiles:", 1);
    gbc_vb(panel, "setCanChooseDirectories:", 0);
    gbc_vb(panel, "setAllowsMultipleSelection:", multi != 0);
  }
  if (initial && initial[0]) {
    const char *slash = strrchr(initial, '/');
    char dir[1024];
    const char *name = initial;
    dir[0] = 0;
    if (slash) {
      size_t n = (size_t)(slash - initial);
      if (n == 0) n = 1; /* "/foo" -> "/" */
      if (n < sizeof dir) { memcpy(dir, initial, n); dir[n] = 0; }
      name = slash + 1;
    }
    if (dir[0]) {
      void *url = GBC_F(void *, void *, signed char)(gbc_cls("NSURL"), gbc_sel("fileURLWithPath:isDirectory:"),
                                                      gbc_nsstr(dir), 1);
      if (url) gbc_v1(panel, "setDirectoryURL:", url);
    }
    if (save && name[0]) gbc_v1(panel, "setNameFieldStringValue:", gbc_nsstr(name));
  }
  types = gbc_s0(gbc_cls("NSMutableArray"), "array");
  if (types) {
    while (filters && *filters) { /* the panel has one list of types: those of all filters */
      size_t n = strcspn(filters, "\n"), t = strcspn(filters, "\t\n");
      char pat[512];
      snprintf(pat, sizeof pat, "%.*s", (int)t, filters);
      gbc_add_types(types, pat);
      filters += n + (filters[n] == '\n');
    }
    if (gbc_u0(types, "count") > 0) gbc_v1(panel, "setAllowedFileTypes:", types);
  }
  gbc_vb(gbc_g.app, "activateIgnoringOtherApps:", 1);
  rc = GBC_F0(long)(panel, gbc_sel("runModal"));
  if (rc == 1 /* NSModalResponseOK */) {
    void *urls = multi && !save ? gbc_s0(panel, "URLs") : NULL;
    unsigned long k, n = urls ? gbc_u0(urls, "count") : 1;
    out[0] = 0;
    for (k = 0; k < n; k++) {
      size_t used = strlen(out);
      res = urls ? GBC_F(void *, unsigned long)(urls, gbc_sel("objectAtIndex:"), k) : gbc_s0(panel, "URL");
      path = res ? gbc_utf8(gbc_s0(res, "path")) : NULL;
      if (path && path[0] && used + strlen(path) + 2 < (size_t)outlen) {
        sprintf(out + used, "%s%s", used ? "\n" : "", path);
        ok = 1;
      }
    }
  }
  gbc_unpool(pool);
  return ok;
}

static void gb_beep(void) {
  if (gb_init() && gbc_g.beep) gbc_g.beep();
}

#endif /* __APPLE__ */
