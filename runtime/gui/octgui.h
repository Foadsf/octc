/*
 * octgui.h - internal contracts of the octc native GUI (Handle Graphics) runtime.
 *
 * The GUI runtime draws every pixel itself (software renderer, anti-aliased) into a
 * 32-bit framebuffer and hands that framebuffer to a thin platform backend that only
 * has to: open a window, show pixels, and report input events. This keeps compiled
 * GUI programs monolithic (no Qt, no toolkit libraries), statically linkable on Linux,
 * and visually identical on every OS.
 *
 * All runtime sources are amalgamated into ONE C translation unit, so every function
 * here is `static`, and every file uses its own prefix:
 *   gui_   core (objects, widgets, axes, builtins)     gui/octrt_gui.c
 *   gb_    platform backend (exactly one compiled):    gui/gb_win32.c | gui/gb_x11.c | gui/gb_cocoa.c
 *   gf_    fonts (TrueType rasterizer + embedded font) gui/gf_font.c
 *   gp_    PNG encoder                                 gui/gp_png.c
 * Backend-private helpers use the backend's own longer prefix (gbw_, gbx_, gbc_).
 *
 * Pixel format everywhere: uint32_t 0xAARRGGBB in host order (little-endian memory
 * bytes B,G,R,A). Rows are top-to-bottom, no padding (stride == width).
 *
 * Coordinates: "logical px" are Octave's pixel units. On HiDPI screens the backend
 * reports scale > 1 and the core renders at device resolution (round(w*scale)).
 * Event coordinates are logical px with the origin at the TOP-LEFT of the client area
 * (the core flips to Octave's bottom-left convention itself).
 */
#ifndef OCTGUI_H
#define OCTGUI_H

#include <stdint.h>

/* ------------------------------------------------------------------ backend contract */

typedef struct gb_win gb_win; /* opaque, owned by the backend */

enum {
  GB_EV_EXPOSE = 1,  /* window needs repaint: core calls gb_present again */
  GB_EV_RESIZE,      /* client area changed: w,h = new logical size */
  GB_EV_MOVE,        /* window moved: x,y = new Octave-convention position (bottom-left origin) */
  GB_EV_MOUSE_DOWN,  /* x,y,button,clicks,mods */
  GB_EV_MOUSE_UP,    /* x,y,button,mods */
  GB_EV_MOUSE_MOVE,  /* x,y,mods (also while a button is held: backend must capture the mouse) */
  GB_EV_WHEEL,       /* x,y,wheel (+1 per notch away from the user), mods */
  GB_EV_KEY_DOWN,    /* key, text, mods (auto-repeat sends repeated KEY_DOWN) */
  GB_EV_KEY_UP,      /* key, mods */
  GB_EV_CLOSE,       /* user asked to close the window (title-bar X, Alt+F4, Cmd+W) - do NOT destroy */
  GB_EV_FOCUS_IN,
  GB_EV_FOCUS_OUT,
  GB_EV_LEAVE        /* pointer left the client area */
};

enum { GB_MOD_SHIFT = 1, GB_MOD_CTRL = 2, GB_MOD_ALT = 4, GB_MOD_META = 8 /* Cmd / Win key */ };
enum { GB_CURSOR_ARROW = 0, GB_CURSOR_IBEAM, GB_CURSOR_HAND, GB_CURSOR_WAIT };

typedef struct {
  int type;
  int x, y;      /* logical px, top-left origin of the client area (MOVE: see above) */
  int w, h;      /* RESIZE */
  int button;    /* 1 left, 2 middle, 3 right */
  int clicks;    /* 1 single, 2 double click */
  int mods;      /* GB_MOD_* bit set */
  double wheel;
  /* KEY_DOWN/KEY_UP: Octave key name (lower case): "a".."z", "0".."9", "return", "escape",
     "backspace", "delete", "tab", "space", "leftarrow", "rightarrow", "uparrow", "downarrow",
     "home", "end", "pageup", "pagedown", "insert", "f1".."f12", "shift", "control", "alt",
     "meta"; for other printable keys the unshifted character itself (e.g. "comma" is NOT used,
     just ","). Empty if unknown. */
  char key[24];
  /* KEY_DOWN: UTF-8 text the key produces with the current modifiers/layout ("A" for Shift+a,
     "\r" for Return, "\b" for Backspace, "\t" for Tab, "\x1b" for Escape); empty when the key
     produces no character or when Ctrl/Alt/Meta is held. */
  char text[8];
} gb_event;

/* Implemented by the core; backends call it for every event, from inside gb_poll only. */
static void gui_on_event(void *user, const gb_event *e);

/* Implemented by the one compiled backend. */
static int gb_init(void);                           /* 1 = a display is usable, 0 = headless (no
                                                       display, or OCTC_GUI=headless). Idempotent. */
static void gb_screen_size(int *w, int *h);          /* primary screen, logical px (1920x1080 if headless) */
static void gb_screen_mm(double *w, double *h);      /* physical size of the primary screen in mm (0 if unknown) */
static double gb_screen_scale(void);                 /* device px per logical px of the primary screen */
static gb_win *gb_create(void *user, const char *title_utf8, int x, int y, int cw, int ch,
                         int resizable, int min_w, int min_h);
                                                    /* hidden until gb_show. x,y = Octave convention:
                                                       outer-window left / client-area BOTTOM measured
                                                       from the bottom-left of the primary screen.
                                                       cw,ch = client area size. NULL on failure. */
static void gb_destroy(gb_win *w);
static void gb_show(gb_win *w, int visible);
static void gb_set_title(gb_win *w, const char *title_utf8);
static void gb_set_geometry(gb_win *w, int x, int y, int cw, int ch); /* same convention as gb_create */
static void gb_set_resizable(gb_win *w, int resizable, int min_w, int min_h);
static double gb_scale(gb_win *w);                   /* device px per logical px for this window (>= 1) */
static void gb_present(gb_win *w, const uint32_t *argb, int pw, int ph);
                                                    /* copy a device-px framebuffer to the window now;
                                                       pw x ph may differ by a pixel from the window,
                                                       clip or pad with the last colour. */
static void gb_set_cursor(gb_win *w, int cursor);
static void gb_raise(gb_win *w);
static int gb_poll(double timeout_s);                /* process pending input; wait up to timeout_s
                                                       seconds for the first event (0 = don't wait,
                                                       < 0 = wait indefinitely). Dispatches every
                                                       event via gui_on_event. Returns number handled. */
static int gb_file_dialog(int save, const char *title, const char *filters, const char *initial, int multi,
                          char *out, int outlen, int *index);
                                                    /* native file chooser. filters: one line for each,
                                                       "*.csv;*.txt<TAB>description" (may be ""); "all files"
                                                       is added. initial = suggested file name or path.
                                                       Writes the chosen FULL path to out, with multi (open
                                                       only) one path per line. *index: the filter in use
                                                       (from 1), where the platform tells.
                                                       1 = chosen, 0 = cancelled, -1 = no native dialog
                                                       available (core then shows its own). */
static void gb_beep(void);

/* ------------------------------------------------------------------ fonts (gf_) */

typedef struct gf_face gf_face;

/* Never NULL: resolves a family name ("Segoe UI", "Helvetica", "DejaVu Sans", "Arial",
   "Courier New", "monospace", "FixedWidth", "*" ...) to an installed TrueType font when one is
   found, otherwise to the embedded DejaVu Sans / DejaVu Sans Mono (regular or bold). Cached. */
static gf_face *gf_get(const char *family, int bold);
static double gf_ascent(gf_face *f, double px);      /* px = em size in device pixels */
static double gf_descent(gf_face *f, double px);     /* positive number */
static double gf_text_width(gf_face *f, double px, const char *utf8, int nbytes); /* nbytes < 0: strlen */
/* Anti-aliased, alpha-blended onto dst (w x h, 0xAARRGGBB). (x, baseline) in device px, may be
   fractional. Clipped to [cx0,cx1) x [cy0,cy1). rot90: 0 = normal, 1 = rotated 90 degrees
   counter-clockwise (text reads bottom-to-top; (x, baseline) is then the pen start, the baseline
   runs upwards along x = const). */
static void gf_draw_text(gf_face *f, double px, const char *utf8, int nbytes, double x, double baseline,
                         uint32_t argb, uint32_t *dst, int w, int h, int cx0, int cy0, int cx1, int cy1,
                         int rot90);

/* ------------------------------------------------------------------ PNG (gp_) */

/* Writes an 8-bit RGB (or RGBA when alpha != 0) PNG, deflate-compressed. 0 on success. */
static int gp_write_png(const char *path, const uint32_t *argb, int w, int h, int alpha);

#endif
