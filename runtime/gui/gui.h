/*
 * gui.h - internal declarations shared by the Handle Graphics core files
 * (gui_draw.c, gui_core.c, gui_plot.c, gui_dialogs.c). See octgui.h for the
 * backend/font/PNG contracts. Everything is static: the runtime is one translation unit.
 */
#ifndef OCTGUI_INTERNAL_H
#define OCTGUI_INTERNAL_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ objects */

enum {
  GT_ROOT = 0,
  GT_FIGURE,
  GT_UIPANEL,
  GT_UIBUTTONGROUP,
  GT_UICONTROL,
  GT_UIMENU,
  GT_AXES,
  GT_LINE,
  GT_TEXT,
  GT_PATCH,
  GT_IMAGE,
  GT_LEGEND,
  GT_UITABLE,
  GT_SURFACE,
  GT_LIGHT,
  GT_HGGROUP,
  GT_NTYPES
};

/* uicontrol styles */
enum { US_PUSH = 0, US_TOGGLE, US_CHECK, US_RADIO, US_EDIT, US_TEXT, US_SLIDER, US_POPUP, US_LIST, US_FRAME };

typedef struct gui_prop {
  char *name; /* canonical spelling (owned) */
  OV *v;      /* owned reference, never NULL */
} gui_prop;

typedef struct gui_obj gui_obj;
struct gui_obj {
  int type;
  int alive;
  double h; /* handle value */
  gui_obj *parent;
  gui_obj **kids; /* creation order: kids[0] is the oldest (drawn first) */
  int nkids, ckids;
  gui_prop *pr;
  int npr, cpr;

  /* figure */
  gb_win *win;
  uint32_t *fb;
  int fbw, fbh;
  double scale;
  int dirty;
  int shown;
  int waiting;  /* nesting depth of uiwait on this figure */
  int resumed;  /* uiresume was called */
  int closing;  /* CloseRequestFcn is running */
  int size_pending;  /* the program changed the size: SizeChangedFcn is due when events are next processed */
  gui_obj *focus, *hover, *press, *capture;
  int tb_hot;         /* toolbar button under the pointer, from 1 */
  gui_obj *td_ax;     /* axes a mouse tool is dragging in, the tool, where and with what it began */
  int td_mode, td_band;
  double td_x, td_y, td_st[9];
  uint32_t *td_base;  /* the frame without the zoom rectangle */
  int press_part;     /* control-specific: which part was pressed */
  int focus_visible;  /* focus ring after keyboard navigation */
  gui_obj *popup;     /* open popupmenu dropdown */
  int popup_hot;      /* hovered item in the dropdown */
  int popup_top;      /* first visible item */
  gui_obj *tip;       /* control showing a tooltip */
  double tip_at;      /* time the pointer settled on `tip` */
  int mx, my;         /* last pointer position (logical px, top-left origin) */
  double blink0;      /* caret blink phase origin */
  int menu_open;      /* index of the open top-level menu, -1 none */
  int menu_hot;

  /* uicontrol edit/list state */
  char *ebuf;    /* edit buffer (UTF-8, owned) while focused */
  int ecaret, eanchor, escroll, edirty;
  int ltop;      /* listbox first visible row */
  int lanchor;   /* listbox shift-selection anchor */
  double drag_off;

  /* uitable state (gui_table.c) */
  int t_sr, t_sc, t_sr2, t_sc2; /* selection anchor / active cell, 0-based, -1 none */
  int t_er, t_ec;               /* cell being edited, -1 none */
  int t_drag;                   /* 1 selecting by dragging, 2 dragging a scrollbar thumb */
  double t_sx, t_sy;            /* scroll offsets, logical px */
  double t_dragoff;
  int t_pop_r, t_pop_c, t_pop_hot; /* open popup cell */
  int t_vbar, t_hbar;           /* scrollbars shown by the last paint */
  double t_cw[256];             /* last computed column widths */
  int t_ncw;
  double t_rowh, t_hdrh, t_rnw; /* row height, column header height, row header width */
  int t_fs[4];                  /* selection last reported to CellSelectionCallback */

  /* axes */
  int color_index;
  double cache_xl[2], cache_yl[2]; /* limits used by the last render (for CurrentPoint) */
  double cache_zl[2];
  double vz, vpx, vpy;                     /* 3-D: magnification (0 = 1) and shift in parts of the axes, by zoom and pan */
  double home_st[9], tool_st[9];           /* what "Reset view" restores; the state the tools left (gui_tool_state) */
  int home_set, home_auto;
  double prx, pry, prw, prh;       /* last rendered plot box (logical px, figure top-left) */

  /* layout cache: last computed rect in logical px relative to the figure's top-left */
  double lx, ly, lw, lh;
};

/* ------------------------------------------------------------------ canvas (gui_draw.c) */

typedef struct {
  uint32_t *p;
  int w, h;
  int cx0, cy0, cx1, cy1; /* clip, device px, [x0,x1) */
  double s;               /* device px per logical px */
} gcv;

static uint32_t gr_rgb(const double *c, double alpha);
static uint32_t gr_mix(uint32_t a, uint32_t b, double t); /* a*(1-t) + b*t */
static void gr_clip_push(gcv *cv, double x0, double y0, double x1, double y1, int *save);
static void gr_clip_pop(gcv *cv, const int *save);
static void gr_fill_rect(gcv *cv, double x0, double y0, double x1, double y1, uint32_t c);
static void gr_rect_outline(gcv *cv, double x0, double y0, double x1, double y1, double bw, uint32_t c);
static void gr_round_rect(gcv *cv, double x0, double y0, double x1, double y1, double r, uint32_t fill, uint32_t border,
                          double bw);
static void gr_circle(gcv *cv, double cx, double cy, double r, uint32_t fill, uint32_t border, double bw);
static void gr_polyline(gcv *cv, const double *x, const double *y, int n, double width, int style, uint32_t c,
                        int closed);
static void gr_polygon(gcv *cv, const double *x, const double *y, int n, uint32_t c);
static void gr_hline(gcv *cv, double x0, double x1, double y, double width, uint32_t c);
static void gr_vline(gcv *cv, double x, double y0, double y1, double width, uint32_t c);
static void gr_marker(gcv *cv, int kind, double x, double y, double size, uint32_t edge, uint32_t face, double lw);

/* text: x,y device px; halign 0 left 1 center 2 right; valign 0 top 1 middle 2 bottom 3 baseline */
static double gr_text(gcv *cv, gf_face *f, double px, const char *s, double x, double y, int halign, int valign,
                      uint32_t c, int rot90);
static double gr_text_w(gf_face *f, double px, const char *s);
static double gr_tex(gcv *cv, gf_face *f, double px, const char *s, double x, double y, int halign, int valign,
                     uint32_t c, int rot90, int measure_only);

/* ------------------------------------------------------------------ core (gui_core.c) */

static gui_obj *gui_root(void);
static gui_obj *gui_from_handle(double h);
static gui_obj *gui_from_ov(OV *v, const char *fname, int argi); /* errors if not a valid handle */
static gui_obj *gui_new(int type, gui_obj *parent);
static void gui_delete(gui_obj *o);
static gui_obj *gui_figure_of(gui_obj *o);
static void gui_dirty(gui_obj *o);

static OV *gui_get(gui_obj *o, const char *name);               /* borrowed or NULL */
static void gui_put(gui_obj *o, const char *name, OV *v);      /* consumes v, no side effects */
static void gui_set(gui_obj *o, const char *name, OV *v);      /* user-level set: normalises + side effects, borrows v */
static void gui_set_pairs(gui_obj *o, int n, OV **in, const char *fname);
static int gui_is(gui_obj *o, const char *name, const char *val); /* string property equals (case-insens.) */
static int gui_on(gui_obj *o, const char *name);                  /* on/off property is on */
static double gui_num(gui_obj *o, const char *name, double def);
static int gui_vec(gui_obj *o, const char *name, double *out, int n); /* copies up to n numbers, returns count */
static int gui_color(gui_obj *o, const char *name, double *rgb);     /* 0 if 'none' / absent */
static const char *gui_strp(gui_obj *o, const char *name, char *buf, size_t n); /* string value */
static int gui_style(gui_obj *o);
static void gui_rect(gui_obj *o, double *x, double *y, double *w, double *h); /* logical px, figure top-left */
static void gui_client_rect(gui_obj *o, double *x, double *y, double *w, double *h);
static void gui_fig_size(gui_obj *fig, double *w, double *h);
static gf_face *gui_font(gui_obj *o, double *px_logical); /* face + size in logical px */
static int gui_nstrings(gui_obj *o);
static char *gui_string_at(gui_obj *o, int k); /* malloc'd item k of String (cellstr / char rows / '|' list) */
static char *gui_string_all(gui_obj *o);       /* malloc'd String as one text with '\n' between rows */
static void gui_queue_callback(gui_obj *o, const char *prop, OV *evt); /* evt consumed (may be NULL) */
static void gui_run_queue(void);
static void gui_flush(int wait_s_unused);
static double gui_time(void);
static OV *gui_vecv(int n, const double *v);
static OV *gui_rgbv(double r, double g, double b);
static int gui_ieq(const char *a, const char *b);
static void gui_nice_ticks(double lo, double hi, int target, double *ticks, int *n, double *step_out);
static gui_obj *gui_new_axes(gui_obj *parent);
static gui_obj *gui_current_axes(int create);
static gui_obj *gui_current_figure(int create);
static void gui_set_pairs_no_parent(gui_obj *o, int n, OV **in, const char *fname);
static void gui_created(gui_obj *o);

/* ------------------------------------------------------------------ painting (gui_draw.c) */

static void gui_render_figure(gui_obj *fig, gcv *cv);
static void gui_axes_limits(gui_obj *ax, double *xl, double *yl);
static void gui_axis_lim(gui_obj *ax, int k, double *out); /* k: 0 X, 1 Y, 2 Z */
static void gui_clim(gui_obj *ax, double *cl);                /* effective CLim */
static void gui_colormap(gui_obj *fig, double t, double *rgb);
static int gui_axes_is3d(gui_obj *ax);
static int gui_project3d(gui_obj *ax, const double *p, double *x, double *y); /* data -> logical px; 0 if not a 3-D axes being painted */
static void gui_view_get(gui_obj *ax, double *az, double *el);
static void g3_basis(double az_deg, double el_deg, double *r, double *u, double *d);
static void gui_paint_axes3d(gui_obj *ax, gcv *cv);
static void gui_paint_scene2d(gui_obj *ax, gcv *cv, double x0, double y0, double x1, double y1);
static void gui_paint_uitable(gui_obj *t, gcv *cv, gui_obj *fig);
static void gui_paint_colorbar(gui_obj *cb, gcv *cv);
static int gui_table_event(gui_obj *fig, gui_obj *t, const gb_event *e); /* 1 if consumed */
static void gui_table_init(gui_obj *t);
static void gui_constline_sync(gui_obj *gp);
static void gui_table_blur(gui_obj *fig, gui_obj *t);
static void gui_table_changed(gui_obj *t, const char *canon);
static void gui_table_extent(gui_obj *t, double *e4);
static void gui_on_event(void *user, const gb_event *e);
static void gui_contour_changed(gui_obj *hg, const char *canon);
static void gui_contour_on_surface(gui_obj *ax, gui_obj *sf, int three);
static int gui_parse_color(OV *v, double *rgb);
static void gui_data_to_px(gui_obj *ax, double x, double y, double *px, double *py);
static void gui_px_to_data(gui_obj *ax, double px, double py, double *x, double *y);

/* accent colour used for focus rings, checked boxes and slider fill */
static const double gui_accent[3] = {0.0, 0.40, 0.75};

#endif
