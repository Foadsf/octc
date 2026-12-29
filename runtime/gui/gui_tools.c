/*
 * gui_tools.c - the figure toolbar and the mouse tools behind it (pan, rotate, zoom), and the functions
 * zoom, pan and rotate3d.
 *
 * The toolbar is a strip above the drawing area: as in Octave the figure's Position does not include it,
 * so the window is that much taller and a layout in pixels does not change. A figure shows it when
 * ToolBar is "figure", or "auto" with MenuBar "figure". The active tool is the figure's __mouse_mode__:
 * "none", "pan", "rotate", "zoom in" or "zoom out".
 */

#define GUI_TOOLBAR_H 30
enum { TB_PAN = 0, TB_ROTATE, TB_ZOOMIN, TB_ZOOMOUT, TB_RESET, TB_AXES, TB_GRID, TB_N };
static const char *const gui_tb_names[TB_N] = {"Pan", "Rotate", "Zoom in", "Zoom out", "Reset view", "Show or hide the axes",
                                               "Show or hide the grid"};
static const char *const gui_tb_modes[4] = {"pan", "rotate", "zoom in", "zoom out"};

static int gui_toolbar_wanted(gui_obj *fig) {
  return gui_is(fig, "ToolBar", "figure") || (gui_is(fig, "ToolBar", "auto") && gui_is(fig, "MenuBar", "figure"))
             ? GUI_TOOLBAR_H : 0;
}
static int gui_toolbar_h(gui_obj *fig) { return fig && fig->type == GT_FIGURE && fig->win ? gui_toolbar_wanted(fig) : 0; }

/* ---- painting ---- */

static double gui_tb_x(int k) { return 6 + 30 * k + (k > TB_RESET ? 10 : 0); }

static int gui_tool_mode(gui_obj *fig) { /* TB_PAN .. TB_ZOOMOUT, or -1 */
  int k;
  for (k = 0; k < 4; k++)
    if (gui_is(fig, "__mouse_mode__", gui_tb_modes[k])) return k;
  return -1;
}

static void gui_tb_icon(gcv *cv, int k, double cx, double cy, uint32_t c) {
  double s = cv->s, w = 1.4 * s;
  int i, j;
#define TBL(x0, y0, x1, y1) \
  gr_polyline(cv, (double[]){cx + (x0) * s, cx + (x1) * s}, (double[]){cy + (y0) * s, cy + (y1) * s}, 2, w, 0, c, 0)
  switch (k) {
  case TB_PAN:
    TBL(-7, 0, 7, 0);
    TBL(0, -7, 0, 7);
    for (i = -1; i <= 1; i += 2)
      for (j = -1; j <= 1; j += 2) {
        TBL(7 * i, 0, 4.5 * i, 2.5 * j);
        TBL(0, 7 * i, 2.5 * j, 4.5 * i);
      }
    break;
  case TB_ROTATE: {
    double x[25], y[25];
    for (i = 0; i < 25; i++) {
      double a = (-50 + 290.0 * i / 24) * 3.14159265358979 / 180;
      x[i] = cx + 6 * s * cos(a);
      y[i] = cy + 6 * s * sin(a);
    }
    gr_polyline(cv, x, y, 25, w, 0, c, 0);
    TBL(3.9, -4.6, 4.4, -8);
    TBL(3.9, -4.6, 0.6, -4.2);
    break;
  }
  case TB_ZOOMIN:
  case TB_ZOOMOUT:
    gr_circle(cv, cx - 1.5 * s, cy - 1.5 * s, 5.2 * s, 0, c, w);
    TBL(2.4, 2.4, 7, 7);
    TBL(-4, -1.5, 1, -1.5);
    if (k == TB_ZOOMIN) TBL(-1.5, -4, -1.5, 1);
    break;
  case TB_RESET:
    for (i = -1; i <= 1; i += 2)
      for (j = -1; j <= 1; j += 2) {
        TBL(6.5 * i, 6.5 * j, 2.8 * i, 6.5 * j);
        TBL(6.5 * i, 6.5 * j, 6.5 * i, 2.8 * j);
      }
    gr_fill_rect(cv, cx - 2 * s, cy - 2 * s, cx + 2 * s, cy + 2 * s, c);
    break;
  case TB_AXES:
    TBL(-5.5, -7, -5.5, 5.5);
    TBL(-5.5, 5.5, 7, 5.5);
    for (i = 0; i < 3; i++) {
      TBL(-7.5, -5 + 4 * i, -5.5, -5 + 4 * i);
      TBL(-2 + 4 * i, 5.5, -2 + 4 * i, 7.5);
    }
    break;
  case TB_GRID:
    for (i = 0; i < 4; i++) {
      TBL(-6, -6 + 4 * i, 6, -6 + 4 * i);
      TBL(-6 + 4 * i, -6, -6 + 4 * i, 6);
    }
    break;
  }
#undef TBL
}

static gcv gui_fb_canvas(gui_obj *fig, int row0, int rows) {
  gcv cv;
  cv.p = fig->fb + (size_t)row0 * (size_t)fig->fbw;
  cv.w = fig->fbw;
  cv.h = rows;
  cv.cx0 = cv.cy0 = 0;
  cv.cx1 = cv.w;
  cv.cy1 = cv.h;
  cv.s = fig->scale;
  return cv;
}

/* the strip at the top of the frame buffer */
static void gui_paint_toolbar(gui_obj *fig) {
  int k, mode = gui_tool_mode(fig), tb = (int)lround(gui_toolbar_h(fig) * fig->scale), label;
  gcv cv;
  double s = fig->scale;
  if (!tb || !fig->fb || tb > fig->fbh) return;
  cv = gui_fb_canvas(fig, 0, tb);
  gr_fill_rect(&cv, 0, 0, cv.w, cv.h, 0xFFF7F7F8u);
  gr_hline(&cv, 0, cv.w, cv.h - 0.5 * s, s, 0xFFDADCE0u);
  for (k = 0; k < TB_N; k++) {
    double x = gui_tb_x(k) * s, y = 2 * s, h = 25 * s;
    int hot = fig->tb_hot == k + 1;
    if (k == mode || hot)
      gr_round_rect(&cv, x, y, x + 26 * s, y + h, 4 * s, k == mode ? 0xFFD5E5F7u : 0xFFE8EAEDu, k == mode ? 0xFF7FAEDFu : 0, k == mode ? s : 0);
    gui_tb_icon(&cv, k, x + 13 * s, y + h / 2, 0xFF3C4654u);
  }
  label = fig->tb_hot ? fig->tb_hot - 1 : mode;
  if (label >= 0)
    gr_text(&cv, gf_get("*", 0), 12.5 * s, gui_tb_names[label], (gui_tb_x(TB_N) + 8) * s, cv.h / 2.0, 0, 1, 0xFF6B7280u, 0);
}

static void gui_toolbar_refresh(gui_obj *fig) {
  if (!gui_toolbar_h(fig) || !fig->fb) return;
  gui_paint_toolbar(fig);
  gb_present(fig->win, fig->fb, fig->fbw, fig->fbh);
}

/* the zoom rectangle while it is dragged, over a copy of the frame so that the figure is not drawn again */
static void gui_tool_band(gui_obj *fig) {
  size_t n = (size_t)fig->fbw * (size_t)fig->fbh * sizeof(uint32_t);
  double s = fig->scale;
  int top = (int)lround(gui_toolbar_h(fig) * s);
  gcv cv;
  if (!fig->td_ax || !fig->win || !fig->fb || !fig->td_band) return;
  if (!fig->td_base) {
    fig->td_base = (uint32_t *)oc_malloc(n);
    memcpy(fig->td_base, fig->fb, n);
  } else
    memcpy(fig->fb, fig->td_base, n);
  cv = gui_fb_canvas(fig, top, fig->fbh - top);
  gr_rect_outline(&cv, fmin(fig->td_x, fig->mx) * s, fmin(fig->td_y, fig->my) * s, fmax(fig->td_x, fig->mx) * s,
                  fmax(fig->td_y, fig->my) * s, 1.5 * s, gr_rgb(gui_accent, 1));
  gb_present(fig->win, fig->fb, fig->fbw, fig->fbh);
}

/* ---- changing limits and view ---- */

static int gui_has_depth(gui_obj *ax) {
  int i;
  if (gui_axes_is3d(ax)) return 1;
  for (i = 0; i < ax->nkids; i++) {
    gui_obj *c = ax->kids[i];
    OV *z;
    if (!c->alive || gui_is(c, "Visible", "off")) continue;
    if (c->type == GT_SURFACE) return 1;
    if ((c->type == GT_LINE || c->type == GT_PATCH) && (z = gui_get(c, "ZData")) != NULL && !oc_isempty(z)) return 1;
  }
  return 0;
}

static void gui_tool_state(gui_obj *ax, double *st) { /* limits, view and magnification */
  gui_axes_limits(ax, st, st + 2);
  gui_view_get(ax, &st[4], &st[5]);
  st[6] = ax->vz > 0 ? ax->vz : 1;
  st[7] = ax->vpx;
  st[8] = ax->vpy;
}

/* remembers where "Reset view" goes back to; a program that sets limits or view itself starts anew */
static void gui_tool_home(gui_obj *ax, int force) {
  double st[9];
  gui_tool_state(ax, st);
  if (!force && ax->home_set && !memcmp(st, ax->tool_st, sizeof st)) return;
  memcpy(ax->home_st, st, sizeof st);
  ax->home_auto = (gui_is(ax, "XLimMode", "auto") ? 1 : 0) | (gui_is(ax, "YLimMode", "auto") ? 2 : 0);
  ax->home_set = 1;
}

static void gui_tool_done(gui_obj *ax) {
  gui_tool_state(ax, ax->tool_st);
  gui_dirty(ax);
}

static void gui_put_lim(gui_obj *ax, int k, double lo, double hi) {
  if (!isfinite(lo) || !isfinite(hi) || !(hi > lo) || hi - lo < 1e-13 * fmax(fabs(lo), fabs(hi))) return;
  gui_put(ax, k ? "YLim" : "XLim", gui_vecv(2, (double[]){lo, hi}));
  gui_put(ax, k ? "YLimMode" : "XLimMode", oc_str("manual"));
}

static void gui_tool_reset(gui_obj *ax) {
  double st[9];
  gui_tool_state(ax, st);
  if (!ax->home_set || memcmp(st, ax->tool_st, sizeof st)) return; /* nothing was moved since */
  gui_put_lim(ax, 0, ax->home_st[0], ax->home_st[1]);
  gui_put_lim(ax, 1, ax->home_st[2], ax->home_st[3]);
  if (ax->home_auto & 1) gui_put(ax, "XLimMode", oc_str("auto"));
  if (ax->home_auto & 2) gui_put(ax, "YLimMode", oc_str("auto"));
  g3a_put_view(ax, ax->home_st[4], ax->home_st[5]);
  ax->vz = ax->home_st[6];
  ax->vpx = ax->home_st[7];
  ax->vpy = ax->home_st[8];
  gui_tool_done(ax);
}

/* new limits from two positions along the axis: 0 and 1 are the present limits */
static void gui_tool_span(gui_obj *ax, int k, const double *lim, double f0, double f1) {
  int lg = gui_is(ax, k ? "YScale" : "XScale", "log");
  double a = lg ? log10(lim[0]) : lim[0], b = lg ? log10(lim[1]) : lim[1], lo = a + f0 * (b - a), hi = a + f1 * (b - a);
  if (lg && (fabs(lo) > 300 || fabs(hi) > 300)) return;
  gui_put_lim(ax, k, lg ? pow(10, lo) : lo, lg ? pow(10, hi) : hi);
}

static double gui_tool_frac(gui_obj *ax, int k, double px) { /* logical px -> position along the axis */
  double f = k ? (ax->prh > 0 ? 1 - (px - ax->pry) / ax->prh : 0.5) : (ax->prw > 0 ? (px - ax->prx) / ax->prw : 0.5);
  return gui_is(ax, k ? "YDir" : "XDir", "reverse") ? 1 - f : f;
}

/* magnifies fx times along x and fy times along y; the point x,y (logical px) stays where it is */
static void gui_tool_zoom(gui_obj *ax, double x, double y, double fx, double fy) {
  gui_tool_home(ax, 0);
  if (gui_axes_is3d(ax)) {
    double z = ax->vz > 0 ? ax->vz : 1, f = fmax(fx, fy) > 1 ? fmax(fx, fy) : fmin(fx, fy), nz = z * f;
    double px = ax->prw > 0 ? (x - ax->prx) / ax->prw - 0.5 : 0, py = ax->prh > 0 ? (y - ax->pry) / ax->prh - 0.5 : 0;
    if (nz < 0.05 || nz > 1000) return;
    ax->vpx = px - (px - ax->vpx) * f;
    ax->vpy = py - (py - ax->vpy) * f;
    ax->vz = nz;
  } else {
    double xl[2], yl[2], a = gui_tool_frac(ax, 0, x), b = gui_tool_frac(ax, 1, y);
    gui_axes_limits(ax, xl, yl);
    if (fx != 1) gui_tool_span(ax, 0, xl, a - a / fx, a + (1 - a) / fx);
    if (fy != 1) gui_tool_span(ax, 1, yl, b - b / fy, b + (1 - b) / fy);
  }
  gui_tool_done(ax);
}

/* which axes a tool may change: bit 0 x, bit 1 y ("xon", "yon") */
static int gui_tool_dirs(gui_obj *fig, int mode) {
  double d = gui_num(fig, mode == TB_PAN ? "__pan_dirs__" : "__zoom_dirs__", 3);
  return d == 1 ? 1 : d == 2 ? 2 : 3;
}

static void gui_tool_drag(gui_obj *fig, double x, double y) {
  gui_obj *ax = fig->td_ax;
  int mode = fig->td_mode, dirs = gui_tool_dirs(fig, mode);
  double dx = x - fig->td_x, dy = y - fig->td_y;
  if (mode == TB_ROTATE) {
    /* across the whole axes is half a turn, as in Octave */
    double az = fig->td_st[4] - (ax->prw > 0 ? dx / ax->prw * 180 : 0), el = fig->td_st[5] + (ax->prh > 0 ? dy / ax->prh * 180 : 0), q;
    el = el > 90 ? 90 : el < -90 ? -90 : el;
    q = 90 * floor(az / 90 + 0.5);
    if (fabs(az - q) < 1) az = q;
    q = 90 * floor(el / 90 + 0.5);
    if (fabs(el - q) < 1) el = q;
    az -= 360 * floor((az + 180) / 360);
    if (az == -180) az = 180;
    g3a_put_view(ax, az, el);
  } else if (mode == TB_PAN && gui_axes_is3d(ax)) {
    if (dirs & 1) ax->vpx = fig->td_st[7] + (ax->prw > 0 ? dx / ax->prw : 0);
    if (dirs & 2) ax->vpy = fig->td_st[8] + (ax->prh > 0 ? dy / ax->prh : 0);
    if (!(ax->vz > 0)) ax->vz = 1;
  } else if (mode == TB_PAN) {
    double a = gui_tool_frac(ax, 0, x) - gui_tool_frac(ax, 0, fig->td_x), b = gui_tool_frac(ax, 1, y) - gui_tool_frac(ax, 1, fig->td_y);
    if (dirs & 1) gui_tool_span(ax, 0, fig->td_st, -a, 1 - a);
    if (dirs & 2) gui_tool_span(ax, 1, fig->td_st + 2, -b, 1 - b);
  }
  gui_tool_done(ax);
}

static void gui_tool_end(gui_obj *fig) {
  free(fig->td_base);
  fig->td_base = NULL;
  fig->td_ax = NULL;
  fig->td_band = 0;
  fig->dirty = 1;
}

static void gui_tool_button(gui_obj *fig, int k) {
  OV *ca = gui_get(fig, "CurrentAxes");
  gui_obj *ax = ca && oc_numel(ca) == 1 ? gui_from_handle(ca->re[0]) : NULL;
  if (k < TB_RESET) {
    gui_put(fig, "__mouse_mode__", oc_str(gui_tool_mode(fig) == k ? "none" : gui_tb_modes[k]));
    return;
  }
  if (!ax || !ax->alive || ax->type != GT_AXES) return;
  if (k == TB_RESET) gui_tool_reset(ax);
  else if (k == TB_AXES) gui_put(ax, "Visible", oc_str(gui_is(ax, "Visible", "off") ? "on" : "off"));
  else {
    const char *on = gui_on(ax, "XGrid") || gui_on(ax, "YGrid") ? "off" : "on";
    gui_put(ax, "XGrid", oc_str(on));
    gui_put(ax, "YGrid", oc_str(on));
    gui_put(ax, "ZGrid", oc_str(on));
  }
  gui_dirty(ax);
}

static gui_obj *gui_tool_axes(gui_obj *fig, double x, double y) {
  gui_obj *ax = gui_hit(fig, x, y);
  if (!ax || ax->type != GT_AXES) return NULL;
  if (!(ax->prw > 0)) { /* not drawn yet */
    ax->prx = ax->lx;
    ax->pry = ax->ly;
    ax->prw = ax->lw;
    ax->prh = ax->lh;
  }
  return ax;
}

/* first look at every event, in figure coordinates (the toolbar is at y < 0); 1 = used up */
static int gui_tool_event(gui_obj *fig, const gb_event *e) {
  int mode, busy = fig->popup || fig->menu_open >= 0;
  gui_obj *ax;
  if (fig->td_ax && !fig->td_ax->alive) gui_tool_end(fig);
  switch (e->type) {
  case GB_EV_LEAVE:
    if (fig->tb_hot) {
      fig->tb_hot = 0;
      gui_toolbar_refresh(fig);
    }
    return 0;
  case GB_EV_FOCUS_OUT:
    if (fig->td_ax) gui_tool_end(fig);
    return 0;
  case GB_EV_MOUSE_MOVE: {
    int k, hot = 0;
    if (fig->td_ax) {
      fig->mx = e->x;
      fig->my = e->y;
      if (fig->td_mode == TB_ZOOMIN || fig->td_mode == TB_ZOOMOUT) {
        if (hypot(e->x - fig->td_x, e->y - fig->td_y) > 4) fig->td_band = 1;
        gui_tool_band(fig);
      } else
        gui_tool_drag(fig, e->x, e->y);
      return 1;
    }
    if (e->y < 0 && !busy && !fig->capture)
      for (k = 0; k < TB_N; k++)
        if (e->x >= gui_tb_x(k) && e->x < gui_tb_x(k) + 26) hot = k + 1;
    if (hot != fig->tb_hot) {
      fig->tb_hot = hot;
      gui_toolbar_refresh(fig);
    }
    return 0;
  }
  case GB_EV_MOUSE_DOWN:
    if (busy) return 0;
    if (fig->td_ax) return 1;
    if (e->y < 0) {
      int k;
      if (e->button != 1) return 1;
      for (k = 0; k < TB_N; k++)
        if (e->x >= gui_tb_x(k) && e->x < gui_tb_x(k) + 26) {
          gui_tool_button(fig, k);
          gui_toolbar_refresh(fig);
          break;
        }
      return 1;
    }
    mode = gui_tool_mode(fig);
    if (mode < 0 || e->button == 2) return 0;
    ax = gui_tool_axes(fig, e->x, e->y);
    if (!ax) return 0;
    gui_set_focus(fig, NULL);
    if (!fig->alive || !ax->alive) return 1;
    gui_put(fig, "CurrentAxes", oc_scalar(ax->h));
    gui_put(fig, "CurrentObject", oc_scalar(ax->h));
    if (e->clicks >= 2 && e->button == 1) {
      gui_tool_reset(ax);
      return 1;
    }
    if (mode == TB_ROTATE && !gui_has_depth(ax)) return 1;
    if (e->button == 3 && mode != TB_ZOOMIN && mode != TB_ZOOMOUT) return 1;
    if (e->button == 3) mode = mode == TB_ZOOMIN ? TB_ZOOMOUT : TB_ZOOMIN; /* the right button does the opposite */
    gui_tool_home(ax, 0);
    gui_tool_state(ax, fig->td_st);
    fig->td_ax = ax;
    fig->td_mode = mode;
    fig->td_band = 0;
    fig->td_x = fig->mx = e->x;
    fig->td_y = fig->my = e->y;
    return 1;
  case GB_EV_MOUSE_UP: {
    int dirs;
    double x0, x1, y0, y1;
    if (!(ax = fig->td_ax)) return e->y < 0 && !fig->capture && !busy;
    mode = fig->td_mode;
    dirs = gui_tool_dirs(fig, mode);
    x0 = fmax(fmin(fig->td_x, e->x), ax->prx);
    x1 = fmin(fmax(fig->td_x, e->x), ax->prx + ax->prw);
    y0 = fmax(fmin(fig->td_y, e->y), ax->pry);
    y1 = fmin(fmax(fig->td_y, e->y), ax->pry + ax->prh);
    if (mode == TB_PAN || mode == TB_ROTATE) {
      if (e->x != fig->td_x || e->y != fig->td_y) gui_tool_drag(fig, e->x, e->y);
    } else if (hypot(e->x - fig->td_x, e->y - fig->td_y) <= 4 || mode == TB_ZOOMOUT) {
      double f = mode == TB_ZOOMIN ? 2 : 0.5;
      gui_tool_zoom(ax, fig->td_x, fig->td_y, dirs & 1 ? f : 1, dirs & 2 ? f : 1);
    } else if (((dirs & 1) == 0 || x1 - x0 >= 2) && ((dirs & 2) == 0 || y1 - y0 >= 2)) {
      if (gui_axes_is3d(ax)) {
        double z = ax->vz > 0 ? ax->vz : 1, f = fmin(ax->prw / fmax(x1 - x0, 1), ax->prh / fmax(y1 - y0, 1));
        double px = ((x0 + x1) / 2 - ax->prx) / ax->prw - 0.5, py = ((y0 + y1) / 2 - ax->pry) / ax->prh - 0.5;
        if (z * f <= 1000) {
          ax->vz = z * f;
          ax->vpx = -(px - ax->vpx) * f;
          ax->vpy = -(py - ax->vpy) * f;
        }
      } else {
        double a = gui_tool_frac(ax, 0, x0), b = gui_tool_frac(ax, 0, x1), c = gui_tool_frac(ax, 1, y0), d = gui_tool_frac(ax, 1, y1);
        if (dirs & 1) gui_tool_span(ax, 0, fig->td_st, fmin(a, b), fmax(a, b));
        if (dirs & 2) gui_tool_span(ax, 1, fig->td_st + 2, fmin(c, d), fmax(c, d));
      }
      gui_tool_done(ax);
    }
    gui_tool_end(fig);
    return 1;
  }
  case GB_EV_WHEEL: {
    int dirs;
    double f = pow(1.25, e->wheel);
    mode = gui_tool_mode(fig);
    if (mode < 0 || busy || e->y < 0 || fig->td_ax) return 0;
    ax = gui_tool_axes(fig, e->x, e->y);
    if (!ax) return 0;
    if (mode == TB_ROTATE && !gui_has_depth(ax)) return 0;
    dirs = gui_tool_dirs(fig, mode);
    gui_tool_zoom(ax, e->x, e->y, dirs & 1 ? f : 1, dirs & 2 ? f : 1);
    return 1;
  }
  default:
    return 0;
  }
}

/* ---- zoom, pan, rotate3d ---- */

/* the figure and the option string (NULL without one); sets *num to a non-string argument */
static gui_obj *gui_tool_args(const char *fn, int nin, OV **in, char **opt, OV **num) {
  gui_obj *fig = NULL;
  int k = 0;
  *opt = NULL;
  if (num) *num = NULL;
  if (nin > 2) oc_error("Invalid call to %s", fn);
  if (nin >= 1 && in[0]->cls != OC_CHAR && oc_hasdata_cls(in[0]->cls) && (nin == 2 || !num)) {
    fig = oc_numel(in[0]) == 1 ? gui_from_handle(in[0]->re[0]) : NULL;
    if (fig && fig->type == GT_AXES) fig = gui_figure_of(fig);
    if (!fig || fig->type != GT_FIGURE) oc_error("%s: invalid figure handle HFIG", fn);
    k = 1;
  }
  if (!fig) fig = gui_figure_of(gui_current_axes(1));
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) *opt = oc_to_cstr(in[k]);
    else if (num && oc_hasdata_cls(in[k]->cls)) *num = in[k];
    else oc_error("%s: OPTION must be a %sstring", fn, num ? "number or a " : "");
  }
  return fig;
}

/* on, off, xon, yon or no option (switches); returns 0 for any other option */
static int gui_tool_switch(gui_obj *fig, const char *opt, int mode, const char *dirs) {
  int on = 1, d = 3;
  if (!opt) on = gui_tool_mode(fig) != mode;
  else if (gui_ieq(opt, "off")) on = 0;
  else if (dirs && gui_ieq(opt, "xon")) d = 1;
  else if (dirs && gui_ieq(opt, "yon")) d = 2;
  else if (!gui_ieq(opt, "on")) return 0;
  if (dirs && on) gui_put(fig, dirs, oc_scalar(d));
  if (on || gui_tool_mode(fig) == mode || (mode == TB_ZOOMIN && gui_tool_mode(fig) == TB_ZOOMOUT))
    gui_put(fig, "__mouse_mode__", oc_str(on ? gui_tb_modes[mode] : "none"));
  gui_toolbar_refresh(fig);
  return 1;
}

static void gui_tool_unknown(const char *fn, char *opt) {
  char b[128];
  snprintf(b, sizeof b, "%s", opt);
  free(opt);
  oc_error("%s: unrecognized OPTION '%s'", fn, b);
}

OCB(rotate3d) {
  char *opt;
  gui_obj *fig;
  OC_BI_PROLOGUE;
  fig = gui_tool_args("rotate3d", nin, in, &opt, NULL);
  if (!gui_tool_switch(fig, opt, TB_ROTATE, NULL)) gui_tool_unknown("rotate3d", opt);
  free(opt);
  if (nout > 0) out[0] = oc_empty();
}

OCB(pan) {
  char *opt;
  gui_obj *fig;
  OC_BI_PROLOGUE;
  fig = gui_tool_args("pan", nin, in, &opt, NULL);
  if (!gui_tool_switch(fig, opt, TB_PAN, "__pan_dirs__")) gui_tool_unknown("pan", opt);
  free(opt);
  if (nout > 0) out[0] = oc_empty();
}

OCB(zoom) {
  char *opt;
  OV *num, *ca;
  gui_obj *fig, *ax;
  OC_BI_PROLOGUE;
  fig = gui_tool_args("zoom", nin, in, &opt, &num);
  ca = gui_get(fig, "CurrentAxes");
  ax = ca && oc_numel(ca) == 1 ? gui_from_handle(ca->re[0]) : NULL;
  if (num) {
    int n = (int)oc_numel(num), k;
    if (n < 1 || n > 3) oc_error("zoom: FACTOR must be a 1- or 2-element vector");
    for (k = 0; k < n; k++)
      if (!(num->re[k] > 0)) oc_error("zoom: FACTOR must be greater than 0");
    if (ax && ax->alive) {
      double x = ax->prx, y = ax->pry, w = ax->prw, h = ax->prh;
      ax->prx = ax->pry = 0; /* about the middle, also before the axes was drawn */
      ax->prw = ax->prh = 2;
      gui_tool_zoom(ax, 1, 1, num->re[0], num->re[n > 1 ? 1 : 0]);
      ax->prx = x;
      ax->pry = y;
      ax->prw = w;
      ax->prh = h;
    }
  } else if (opt && gui_ieq(opt, "out")) {
    if (ax && ax->alive) gui_tool_reset(ax);
  } else if (opt && gui_ieq(opt, "reset")) {
    if (ax && ax->alive) {
      gui_tool_home(ax, 1);
      gui_tool_done(ax);
    }
  } else if (!gui_tool_switch(fig, opt, TB_ZOOMIN, "__zoom_dirs__"))
    gui_tool_unknown("zoom", opt);
  free(opt);
  if (nout > 0) out[0] = oc_empty();
}
