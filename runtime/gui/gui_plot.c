/*
 * gui_plot.c - high-level plotting builtins on top of the object system:
 * plot/line/text/patch/fill/area/bar/stairs/scatter/image/imagesc, hold, grid, box,
 * axis, xlim/ylim, labels, legend, subplot, colormaps.
 */

/* ------------------------------------------------------------------ colormaps */

static void gui_interp_map(const double (*tab)[3], int nt, int n, OV *m) {
  int i, c;
  for (i = 0; i < n; i++) {
    double t = n > 1 ? (double)i / (n - 1) * (nt - 1) : 0;
    int a = (int)floor(t), b = a + 1 < nt ? a + 1 : a;
    double f = t - a;
    for (c = 0; c < 3; c++) m->re[c * n + i] = tab[a][c] * (1 - f) + tab[b][c] * f;
  }
}

static OV *gui_viridis(int n) {
  static const double tab[9][3] = {{0.267, 0.005, 0.329}, {0.283, 0.141, 0.458}, {0.254, 0.265, 0.530},
                                   {0.207, 0.372, 0.553}, {0.164, 0.471, 0.558}, {0.128, 0.567, 0.551},
                                   {0.135, 0.659, 0.518}, {0.267, 0.749, 0.441}, {0.993, 0.906, 0.144}};
  OV *m = oc_alloc(OC_DOUBLE, n, 3);
  if (n > 0) {
    /* insert the bright yellow-green knee for a closer match */
    static const double tab2[11][3] = {{0.267, 0.005, 0.329}, {0.283, 0.141, 0.458}, {0.254, 0.265, 0.530},
                                       {0.207, 0.372, 0.553}, {0.164, 0.471, 0.558}, {0.128, 0.567, 0.551},
                                       {0.135, 0.659, 0.518}, {0.267, 0.749, 0.441}, {0.478, 0.821, 0.318},
                                       {0.741, 0.873, 0.150}, {0.993, 0.906, 0.144}};
    (void)tab;
    gui_interp_map(tab2, 11, n, m);
  }
  return m;
}

static int gui_map_n(int nin, OV **in) {
  int n = 64;
  gui_obj *f = gui_current_figure(0);
  if (nin >= 1) n = (int)oc_to_double(in[0], "colormap");
  else if (f) {
    OV *cm = gui_get(f, "Colormap");
    if (cm && cm->c == 3) n = (int)cm->r;
  }
  if (n < 0) n = 0;
  return n;
}

OCB(viridis) {
  OC_BI_PROLOGUE;
  out[0] = gui_viridis(gui_map_n(nin, in));
}

OCB(parula) {
  static const double tab[9][3] = {{0.208, 0.166, 0.529}, {0.012, 0.388, 0.882}, {0.020, 0.517, 0.831},
                                   {0.078, 0.613, 0.761}, {0.024, 0.702, 0.629}, {0.335, 0.748, 0.431},
                                   {0.680, 0.738, 0.243}, {0.950, 0.732, 0.224}, {0.976, 0.984, 0.081}};
  int n;
  OC_BI_PROLOGUE;
  n = gui_map_n(nin, in);
  out[0] = oc_alloc(OC_DOUBLE, n, 3);
  gui_interp_map(tab, 9, n, out[0]);
}

OCB(jet) {
  int n, i;
  OV *m;
  OC_BI_PROLOGUE;
  n = gui_map_n(nin, in);
  m = oc_alloc(OC_DOUBLE, n, 3);
  for (i = 0; i < n; i++) {
    double x = n > 1 ? (double)i / (n - 1) : 0.5;
    double r = fmin(fmax(fmin(4 * x - 1.5, -4 * x + 4.5), 0), 1);
    double g = fmin(fmax(fmin(4 * x - 0.5, -4 * x + 3.5), 0), 1);
    double b = fmin(fmax(fmin(4 * x + 0.5, -4 * x + 2.5), 0), 1);
    m->re[i] = r;
    m->re[n + i] = g;
    m->re[2 * n + i] = b;
  }
  out[0] = m;
}

static void gui_simple_map(int nin, OV **in, OV **out, int kind) {
  int n = gui_map_n(nin, in), i;
  OV *m = oc_alloc(OC_DOUBLE, n, 3);
  for (i = 0; i < n; i++) {
    double x = n > 1 ? (double)i / (n - 1) : 0, r = x, g = x, b = x;
    switch (kind) {
    case 1: /* hot */
      r = fmin(1, x * 8.0 / 3);
      g = fmin(1, fmax(0, x * 8.0 / 3 - 1));
      b = fmin(1, fmax(0, x * 4 - 3));
      break;
    case 2: /* cool */
      r = x; g = 1 - x; b = 1;
      break;
    case 3: { /* hsv */
      double h = x * 6, f = h - floor(h);
      int s = (int)floor(h) % 6;
      double q = 1 - f, t = f;
      r = s == 0 || s == 5 ? 1 : s == 1 ? q : s == 4 ? t : 0;
      g = s == 1 || s == 2 ? 1 : s == 0 ? t : s == 3 ? q : 0;
      b = s == 3 || s == 4 ? 1 : s == 2 ? t : s == 5 ? q : 0;
      break;
    }
    case 4: /* bone */
      r = (7 * x + fmin(1, fmax(0, x * 4 - 3))) / 8;
      g = (7 * x + fmin(1, fmax(0, x * 8.0 / 3 - 1))) / 8;
      b = (7 * x + fmin(1, x * 8.0 / 3)) / 8;
      break;
    case 5: /* copper */
      r = fmin(1, 1.25 * x); g = 0.7812 * x; b = 0.4975 * x;
      break;
    case 6: r = 1; g = x; b = 0; break;          /* autumn */
    case 7: r = 1; g = x; b = 1 - x; break;      /* spring */
    case 8: r = x; g = 0.5 + x / 2; b = 0.4; break; /* summer */
    case 9: r = 0; g = x; b = 1 - x / 2; break;  /* winter */
    default: break;                              /* gray */
    }
    m->re[i] = r;
    m->re[n + i] = g;
    m->re[2 * n + i] = b;
  }
  out[0] = m;
}

OCB(gray) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 0); }
OCB(hot) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 1); }
OCB(cool) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 2); }
OCB(hsv) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 3); }
OCB(bone) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 4); }
OCB(copper) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 5); }
OCB(autumn) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 6); }
OCB(spring) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 7); }
OCB(summer) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 8); }
OCB(winter) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 9); }

OCB(colormap) {
  gui_obj *f;
  int k = 0;
  OC_BI_PROLOGUE;
  if (nin >= 1 && in[0]->cls != OC_CHAR && gui_is_handle_ov(in[0]) && oc_numel(in[0]) == 1) {
    f = gui_figure_of(gui_from_handle(in[0]->re[0]));
    k = 1;
  } else
    f = gui_current_figure(1);
  if (k < nin) {
    OV *m = in[k];
    if (m->cls == OC_CHAR) {
      char *nm = oc_to_cstr(m);
      OV *r = NULL;
      oc_fn fn = NULL;
      OV *nv = oc_scalar(64);
      if (gui_ieq(nm, "default")) {
        r = gui_viridis(64);
      } else {
        fn = oc_lookup_fn(nm);
        if (!fn) oc_error("colormap: unknown colormap '%s'", nm);
        fn(NULL, 1, &nv, 1, &r);
      }
      oc_unref(nv);
      free(nm);
      gui_put(f, "Colormap", r);
    } else {
      if (!oc_hasdata_cls(m->cls) || m->c != 3) oc_error("colormap: MAP must be an N x 3 matrix");
      gui_put(f, "Colormap", oc_convert(m, OC_DOUBLE));
    }
    f->dirty = 1;
  }
  if (nout > 0 || k >= nin) out[0] = oc_ref(gui_get(f, "Colormap"));
}

/* ------------------------------------------------------------------ plot target */

static gui_obj *gui_newplot(gui_obj *ax) {
  if (!gui_is(ax, "NextPlot", "add")) {
    gui_cla(ax, 1);
    gui_put(ax, "Box", oc_str("on"));
    gui_put(ax, "XScale", oc_str("linear"));
    gui_put(ax, "YScale", oc_str("linear"));
    gui_put(ax, "YDir", oc_str("normal"));
    gui_put(ax, "__tight__", oc_str("off"));
    gui_put(ax, "XGrid", oc_str("off"));
    gui_put(ax, "YGrid", oc_str("off"));
    gui_put(ax, "ZGrid", oc_str("off"));
    gui_put(ax, "View", gui_vecv(2, (double[2]){0, 90}));
    gui_put(ax, "ZScale", oc_str("linear"));
    gui_put(ax, "ZDir", oc_str("normal"));
    gui_put(ax, "XDir", oc_str("normal"));
    gui_put(ax, "DataAspectRatioMode", oc_str("auto"));
    gui_put(ax, "PlotBoxAspectRatioMode", oc_str("auto"));
    gui_put(ax, "XLimitMethod", oc_str("tickaligned"));
    gui_put(ax, "YLimitMethod", oc_str("tickaligned"));
    gui_put(ax, "ZLimitMethod", oc_str("tickaligned"));
    {
      OV *l;
      gui_obj *t;
      if ((l = gui_get(ax, "Title")) && (t = gui_from_handle(l->re[0]))) gui_put(t, "String", oc_str(""));
      if ((l = gui_get(ax, "XLabel")) && (t = gui_from_handle(l->re[0]))) gui_put(t, "String", oc_str(""));
      if ((l = gui_get(ax, "YLabel")) && (t = gui_from_handle(l->re[0]))) gui_put(t, "String", oc_str(""));
    }
  }
  return ax;
}

/* leading axes handle (plot(ax, ...)) or the current axes */
static gui_obj *gui_target_axes(int nin, OV **in, int *k) {
  if (*k < nin && in[*k]->cls != OC_CHAR && oc_hasdata_cls(in[*k]->cls) && oc_numel(in[*k]) == 1) {
    gui_obj *o = gui_from_handle(in[*k]->re[0]);
    if (o && o->type == GT_AXES) {
      gui_obj *f = gui_figure_of(o);
      (*k)++;
      if (f) {
        gui_put(f, "CurrentAxes", oc_scalar(o->h));
      }
      return o;
    }
  }
  return gui_current_axes(1);
}

static void gui_next_color(gui_obj *ax, double *rgb) {
  OV *co = gui_get(ax, "ColorOrder");
  int n = co && co->c == 3 && co->r > 0 ? (int)co->r : 0, i;
  if (!n) {
    rgb[0] = 0;
    rgb[1] = 0.447;
    rgb[2] = 0.741;
    return;
  }
  i = ax->color_index % n;
  rgb[0] = co->re[i];
  rgb[1] = co->re[n + i];
  rgb[2] = co->re[2 * n + i];
  ax->color_index++;
  gui_put(ax, "ColorOrderIndex", oc_scalar(ax->color_index % n + 1));
}

/* parse an Octave line spec; returns 1 if s is a valid spec */
static int gui_linespec(const char *s, char *ls, int *marker, double *rgb, int *hascol) {
  int i = 0;
  ls[0] = 0;
  *marker = 0;
  *hascol = 0;
  if (!s[0]) return 0;
  while (s[i]) {
    char c = s[i];
    if (c == '-' && s[i + 1] == '-') {
      strcpy(ls, "--");
      i += 2;
    } else if (c == '-' && s[i + 1] == '.') {
      strcpy(ls, "-.");
      i += 2;
    } else if (c == '-') {
      strcpy(ls, "-");
      i++;
    } else if (c == ':') {
      strcpy(ls, ":");
      i++;
    } else if (strchr("o+*.xsd^v<>ph", c)) {
      *marker = c;
      i++;
    } else if (strchr("rgbcmykw", c)) {
      double r = 0, g = 0, b = 0;
      switch (c) {
      case 'r': r = 1; break;
      case 'g': g = 1; break;
      case 'b': b = 1; break;
      case 'c': g = 1; b = 1; break;
      case 'm': r = 1; b = 1; break;
      case 'y': r = 1; g = 1; break;
      case 'w': r = g = b = 1; break;
      default: break;
      }
      rgb[0] = r;
      rgb[1] = g;
      rgb[2] = b;
      *hascol = 1;
      i++;
    } else if (c == ';') { /* legend text "-;label;" */
      while (s[i] && s[++i] != ';') {}
      if (s[i]) i++;
    } else
      return 0;
  }
  return 1;
}

static OV *gui_col_of(OV *m, oc_idx col, oc_idx n) {
  OV *r = oc_alloc(OC_DOUBLE, 1, n);
  oc_idx k;
  for (k = 0; k < n; k++) {
    oc_idx idx = m->r == 1 || m->c == 1 ? k : col * m->r + k;
    r->re[k] = idx < oc_numel(m) ? m->re[idx] : NAN;
  }
  return r;
}

/* x/y matrix pairing: returns number of lines and fills per-line column vectors */
static int gui_xy_lines(OV *x, OV *y, OV ***xs, OV ***ys) {
  int n, k;
  oc_idx len;
  int xv = x->r == 1 || x->c == 1, yv = y->r == 1 || y->c == 1;
  if (yv && xv) {
    *xs = (OV **)oc_malloc(sizeof(OV *));
    *ys = (OV **)oc_malloc(sizeof(OV *));
    len = oc_numel(y);
    if (oc_numel(x) != len) oc_error("plot: X and Y must have the same number of elements");
    (*xs)[0] = gui_col_of(x, 0, len);
    (*ys)[0] = gui_col_of(y, 0, len);
    return 1;
  }
  if (xv && !yv) {
    oc_idx nx = oc_numel(x);
    int bycols = y->r == nx;
    n = bycols ? (int)y->c : (int)y->r;
    if (!bycols && y->c != nx) oc_error("plot: X and Y dimensions do not match");
    *xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    *ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    for (k = 0; k < n; k++) {
      OV *col = oc_alloc(OC_DOUBLE, 1, nx);
      oc_idx j;
      for (j = 0; j < nx; j++) col->re[j] = bycols ? y->re[(oc_idx)k * y->r + j] : y->re[j * y->r + k];
      (*xs)[k] = gui_col_of(x, 0, nx);
      (*ys)[k] = col;
    }
    return n;
  }
  if (!xv && yv) {
    oc_idx ny = oc_numel(y);
    int bycols = x->r == ny;
    n = bycols ? (int)x->c : (int)x->r;
    *xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    *ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    for (k = 0; k < n; k++) {
      OV *col = oc_alloc(OC_DOUBLE, 1, ny);
      oc_idx j;
      for (j = 0; j < ny; j++) col->re[j] = bycols ? x->re[(oc_idx)k * x->r + j] : x->re[j * x->r + k];
      (*xs)[k] = col;
      (*ys)[k] = gui_col_of(y, 0, ny);
    }
    return n;
  }
  if (x->r != y->r || x->c != y->c) oc_error("plot: X and Y dimensions do not match");
  n = (int)y->c;
  *xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
  *ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
  for (k = 0; k < n; k++) {
    OV *cx = oc_alloc(OC_DOUBLE, 1, y->r), *cy = oc_alloc(OC_DOUBLE, 1, y->r);
    oc_idx j;
    for (j = 0; j < y->r; j++) {
      cx->re[j] = x->re[(oc_idx)k * x->r + j];
      cy->re[j] = y->re[(oc_idx)k * y->r + j];
    }
    (*xs)[k] = cx;
    (*ys)[k] = cy;
  }
  return n;
}

static OV *gui_num_ov(OV *v, const char *fname) {
  if (v->cls == OC_CELL || v->cls == OC_STRUCT || v->cls == OC_FUNC) oc_error("%s: invalid data argument", fname);
  if (v->cplx) return oc_real_part(v);
  return oc_convert(v, OC_DOUBLE);
}

/* plot(...) family: logx/logy set the axis scales */
static void gui_plot_impl(int nin, OV **in, int nout, OV **out, const char *fname, int logx, int logy) {
  int k = 0, nlines = 0, i;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  oc_list hs;
  int prop_start;
  memset(&hs, 0, sizeof hs);
  gui_newplot(ax);
  /* find where property pairs start: first char arg that is not a linespec following data */
  prop_start = nin;
  {
    int j = k, after_data = 0;
    while (j < nin) {
      if (in[j]->cls == OC_CHAR) {
        char *s = oc_to_cstr(in[j]);
        char ls[4];
        int mk, hc;
        double rgb[3];
        int spec = after_data && gui_linespec(s, ls, &mk, rgb, &hc);
        free(s);
        if (!spec) {
          prop_start = j;
          break;
        }
        after_data = 0;
      } else
        after_data = 1;
      j++;
    }
  }
  while (k < prop_start) {
    OV *x = NULL, *y = NULL;
    char spec[64] = "";
    OV **xs, **ys;
    int n, j;
    if (in[k]->cls == OC_CHAR) {
      k++;
      continue;
    }
    if (k + 1 < prop_start && in[k + 1]->cls != OC_CHAR) {
      x = gui_num_ov(in[k], fname);
      y = gui_num_ov(in[k + 1], fname);
      k += 2;
    } else {
      OV *yy = in[k];
      if (yy->cplx) {
        x = oc_real_part(yy);
        y = oc_imag_part(yy);
      } else {
        oc_idx m = yy->r == 1 || yy->c == 1 ? oc_numel(yy) : yy->r, q;
        y = oc_convert(yy, OC_DOUBLE);
        x = oc_alloc(OC_DOUBLE, m, 1);
        for (q = 0; q < m; q++) x->re[q] = (double)(q + 1);
      }
      k++;
    }
    if (k < prop_start && in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      snprintf(spec, sizeof spec, "%s", s);
      free(s);
      k++;
    }
    n = gui_xy_lines(x, y, &xs, &ys);
    for (j = 0; j < n; j++) {
      gui_obj *ln = gui_new(GT_LINE, ax);
      double rgb[3];
      char ls[4];
      int mk = 0, hc = 0;
      gui_put(ln, "XData", xs[j]);
      gui_put(ln, "YData", ys[j]);
      if (spec[0] && gui_linespec(spec, ls, &mk, rgb, &hc)) {
        if (!hc) gui_next_color(ax, rgb);
        gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
        if (ls[0]) gui_put(ln, "LineStyle", oc_str(ls));
        else if (mk) gui_put(ln, "LineStyle", oc_str("none"));
        if (mk) {
          char m[2] = {(char)mk, 0};
          gui_put(ln, "Marker", oc_str(m));
        }
        {
          const char *semi = strchr(spec, ';');
          if (semi) {
            char lab[64];
            const char *end = strchr(semi + 1, ';');
            size_t l = end ? (size_t)(end - semi - 1) : strlen(semi + 1);
            if (l >= sizeof lab) l = sizeof lab - 1;
            memcpy(lab, semi + 1, l);
            lab[l] = 0;
            gui_put(ln, "DisplayName", oc_str(lab));
          }
        }
      } else {
        gui_next_color(ax, rgb);
        gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
      }
      oc_list_push(&hs, oc_scalar(ln->h));
      nlines++;
    }
    free(xs);
    free(ys);
    oc_unref(x);
    oc_unref(y);
  }
  /* trailing property pairs apply to every line */
  for (i = 0; i < hs.n; i++) {
    gui_obj *ln = gui_from_handle(hs.v[i]->re[0]);
    gui_set_pairs(ln, nin - prop_start, in + prop_start, fname);
  }
  if (logx) gui_put(ax, "XScale", oc_str("log"));
  if (logy) gui_put(ax, "YScale", oc_str("log"));
  gui_dirty(ax);
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, hs.n, hs.n ? 1 : 0);
    for (i = 0; i < hs.n; i++) r->re[i] = hs.v[i]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
  (void)nlines;
}

OCB(plot) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "plot", 0, 0); }
OCB(semilogx) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "semilogx", 1, 0); }
OCB(semilogy) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "semilogy", 0, 1); }
OCB(loglog) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "loglog", 1, 1); }

OCB(line) {
  int k = 0;
  gui_obj *ax, *ln;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  {
    gui_obj *pp = gui_pairs_parent(nin, in, k + (k < nin && in[k]->cls != OC_CHAR ? 2 : 0));
    if (pp) ax = pp;
  }
  ln = gui_new(GT_LINE, ax);
  {
    double rgb[3];
    gui_next_color(ax, rgb);
    gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  }
  if (k + 1 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    gui_put(ln, "XData", gui_num_ov(in[k], "line"));
    gui_put(ln, "YData", gui_num_ov(in[k + 1], "line"));
    k += 2;
    if (k < nin && in[k]->cls != OC_CHAR) k++; /* z ignored */
  }
  gui_set_pairs_no_parent(ln, nin - k, in + k, "line");
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

OCB(text) {
  int k = 0;
  gui_obj *ax, *t;
  double p[3] = {0, 0, 0};
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  t = gui_new(GT_TEXT, ax);
  if (k + 2 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    p[0] = oc_to_double(in[k], "text");
    p[1] = oc_to_double(in[k + 1], "text");
    k += 2;
    if (k < nin && in[k]->cls != OC_CHAR && in[k]->cls != OC_CELL) {
      p[2] = oc_to_double(in[k], "text");
      k++;
    }
    gui_put(t, "Position", gui_vecv(3, p));
    if (k < nin) {
      gui_put(t, "String", oc_ref(in[k]));
      k++;
    }
  }
  gui_set_pairs_no_parent(t, nin - k, in + k, "text");
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(t->h);
}

static gui_obj *gui_patch_new(gui_obj *ax, OV *x, OV *y, OV *c) {
  gui_obj *pa = gui_new(GT_PATCH, ax);
  double rgb[3];
  OV *xx = gui_num_ov(x, "patch"), *yy = gui_num_ov(y, "patch");
  if (xx->r == 1) {
    OV *t = oc_transpose(xx, 0);
    oc_unref(xx);
    xx = t;
  }
  if (yy->r == 1) {
    OV *t = oc_transpose(yy, 0);
    oc_unref(yy);
    yy = t;
  }
  gui_put(pa, "XData", xx);
  gui_put(pa, "YData", yy);
  if (c) {
    if (c->cls == OC_CHAR && gui_parse_color(c, rgb)) gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    else if (oc_hasdata_cls(c->cls) && oc_numel(c) == 3) {
      gui_parse_color(c, rgb);
      gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    } else if (oc_hasdata_cls(c->cls)) {
      /* colour index through the colormap */
      gui_obj *f = gui_figure_of(ax);
      double t = oc_numel(c) ? c->re[0] : 0;
      double lim[2] = {0, 1};
      gui_colormap(f, fmin(fmax((t - lim[0]) / (lim[1] - lim[0] > 0 ? lim[1] - lim[0] : 1), 0), 0.999), rgb);
      gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
      gui_put(pa, "CData", oc_ref(c));
    }
  }
  return pa;
}

OCB(patch) {
  int k = 0;
  gui_obj *ax, *pa;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (k + 1 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    OV *c = k + 2 < nin && (in[k + 2]->cls != OC_CHAR || (k + 3 >= nin || (nin - k - 3) % 2 == 0)) ? in[k + 2] : NULL;
    if (c && c->cls == OC_CHAR) {
      /* a colour string only if what follows pairs up */
      char *s = oc_to_cstr(c);
      double rgb[3];
      if (!gui_parse_color(c, rgb)) c = NULL;
      free(s);
    }
    pa = gui_patch_new(ax, in[k], in[k + 1], c);
    k += c ? 3 : 2;
  } else {
    pa = gui_new(GT_PATCH, ax);
  }
  gui_set_pairs_no_parent(pa, nin - k, in + k, "patch");
  /* Faces/Vertices form -> XData/YData */
  {
    OV *F = gui_get(pa, "Faces"), *V = gui_get(pa, "Vertices");
    if (F && V && oc_hasdata_cls(F->cls) && oc_hasdata_cls(V->cls) && !oc_isempty(F) && V->c >= 2) {
      OV *X = oc_alloc(OC_DOUBLE, F->c, F->r), *Y = oc_alloc(OC_DOUBLE, F->c, F->r);
      oc_idx f, v;
      for (f = 0; f < F->r; f++)
        for (v = 0; v < F->c; v++) {
          double idx = F->re[v * F->r + f];
          oc_idx i = isfinite(idx) ? (oc_idx)idx - 1 : -1;
          X->re[f * F->c + v] = i >= 0 && i < V->r ? V->re[i] : NAN;
          Y->re[f * F->c + v] = i >= 0 && i < V->r ? V->re[V->r + i] : NAN;
        }
      gui_put(pa, "XData", X);
      gui_put(pa, "YData", Y);
    }
  }
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(pa->h);
}

OCB(fill) {
  int k = 0;
  gui_obj *ax, *pa = NULL;
  oc_list hs;
  OC_BI_PROLOGUE;
  memset(&hs, 0, sizeof hs);
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  while (k + 2 < nin + 1 && k + 1 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    OV *c = k + 2 < nin ? in[k + 2] : NULL;
    pa = gui_patch_new(ax, in[k], in[k + 1], c);
    oc_list_push(&hs, oc_scalar(pa->h));
    k += c ? 3 : 2;
  }
  if (pa) gui_set_pairs_no_parent(pa, nin - k, in + k, "fill");
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, hs.n, hs.n ? 1 : 0);
    int i;
    for (i = 0; i < hs.n; i++) r->re[i] = hs.v[i]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
}

/* bar(y), bar(x, y), bar(..., width), bar(..., color) */
static void gui_bar_impl(int nin, OV **in, int nout, OV **out, int horiz) {
  int k = 0, j;
  gui_obj *ax;
  OV *x = NULL, *y;
  double width = 0.8, rgbc[3];
  int hascol = 0, stacked = 0;
  oc_list hs;
  oc_idx n, i, ns;
  OC_UNUSED(nout);
  memset(&hs, 0, sizeof hs);
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k >= nin) oc_error("bar: Y is required");
  if (k + 1 < nin && in[k + 1]->cls != OC_CHAR && oc_numel(in[k + 1]) > 1) {
    x = gui_num_ov(in[k], "bar");
    y = gui_num_ov(in[k + 1], "bar");
    k += 2;
  } else {
    y = gui_num_ov(in[k], "bar");
    k++;
  }
  if (k < nin && in[k]->cls != OC_CHAR && oc_numel(in[k]) == 1) width = oc_to_double(in[k++], "bar");
  while (k < nin && in[k]->cls == OC_CHAR) { /* style words: grouped, stacked, hist, histc; then a colour */
    char *w = oc_to_cstr(in[k]);
    int used = 1;
    if (gui_ieq(w, "stacked")) stacked = 1;
    else if (gui_ieq(w, "grouped")) stacked = 0;
    else if (gui_ieq(w, "hist") || gui_ieq(w, "histc")) width = 1;
    else if (gui_parse_color(in[k], rgbc)) hascol = 1;
    else used = 0;
    free(w);
    if (!used) break;
    k++;
  }
  if (y->r == 1) {
    OV *t = oc_transpose(y, 0);
    oc_unref(y);
    y = t;
  }
  n = y->r;
  ns = y->c;
  for (j = 0; j < ns; j++) {
    double rgb[3], gw = stacked ? width : width / (double)ns;
    OV *X = oc_alloc(OC_DOUBLE, 4, n), *Y = oc_alloc(OC_DOUBLE, 4, n);
    gui_obj *pa;
    if (hascol) memcpy(rgb, rgbc, sizeof rgb);
    else gui_next_color(ax, rgb);
    for (i = 0; i < n; i++) {
      double xc = x ? x->re[i] : (double)(i + 1), v = y->re[(oc_idx)j * n + i], base = 0;
      int grp = ns > 1 && !stacked;
      double x0 = xc - width / 2 + (stacked ? 0 : gw * j) + (grp ? gw * 0.05 : 0), x1 = x0 + gw - (grp ? gw * 0.1 : 0);
      double *bx = horiz ? Y->re : X->re, *by = horiz ? X->re : Y->re;
      if (stacked) {
        oc_idx q;
        for (q = 0; q < j; q++) base += y->re[q * n + i];
        v += base;
      }
      bx[i * 4 + 0] = x0; by[i * 4 + 0] = base;
      bx[i * 4 + 1] = x0; by[i * 4 + 1] = v;
      bx[i * 4 + 2] = x1; by[i * 4 + 2] = v;
      bx[i * 4 + 3] = x1; by[i * 4 + 3] = base;
    }
    pa = gui_new(GT_PATCH, ax);
    gui_put(pa, "XData", X);
    gui_put(pa, "YData", Y);
    gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    gui_put(pa, "EdgeColor", gui_rgbv(0, 0, 0));
    gui_set_pairs_no_parent(pa, nin - k, in + k, "bar");
    oc_list_push(&hs, oc_scalar(pa->h));
  }
  oc_unref(x);
  oc_unref(y);
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, 1, hs.n);
    int q;
    for (q = 0; q < hs.n; q++) r->re[q] = hs.v[q]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
}

OCB(bar) { OC_BI_PROLOGUE; gui_bar_impl(nin, in, nout, out, 0); }
OCB(barh) { OC_BI_PROLOGUE; gui_bar_impl(nin, in, nout, out, 1); }

OCB(area) {
  int k = 0;
  gui_obj *ax, *pa;
  OV *x, *y, *X, *Y;
  oc_idx n, i;
  double rgb[3];
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k + 1 < nin && in[k + 1]->cls != OC_CHAR) {
    x = gui_num_ov(in[k], "area");
    y = gui_num_ov(in[k + 1], "area");
    k += 2;
  } else {
    y = gui_num_ov(in[k], "area");
    x = oc_alloc(OC_DOUBLE, 1, oc_numel(y));
    for (i = 0; i < oc_numel(y); i++) x->re[i] = (double)(i + 1);
    k++;
  }
  n = oc_numel(y);
  X = oc_alloc(OC_DOUBLE, n + 2, 1);
  Y = oc_alloc(OC_DOUBLE, n + 2, 1);
  for (i = 0; i < n; i++) {
    X->re[i] = x->re[i];
    Y->re[i] = y->re[i];
  }
  X->re[n] = x->re[n - 1];
  Y->re[n] = 0;
  X->re[n + 1] = x->re[0];
  Y->re[n + 1] = 0;
  pa = gui_new(GT_PATCH, ax);
  gui_put(pa, "XData", X);
  gui_put(pa, "YData", Y);
  gui_next_color(ax, rgb);
  gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  gui_set_pairs_no_parent(pa, nin - k, in + k, "area");
  oc_unref(x);
  oc_unref(y);
  if (nout > 0) out[0] = oc_scalar(pa->h);
}

OCB(stairs) {
  int k = 0;
  gui_obj *ax, *ln;
  OV *x, *y, *X, *Y;
  oc_idx n, i;
  double rgb[3];
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k + 1 < nin && in[k + 1]->cls != OC_CHAR) {
    x = gui_num_ov(in[k], "stairs");
    y = gui_num_ov(in[k + 1], "stairs");
    k += 2;
  } else {
    y = gui_num_ov(in[k], "stairs");
    x = oc_alloc(OC_DOUBLE, 1, oc_numel(y));
    for (i = 0; i < oc_numel(y); i++) x->re[i] = (double)(i + 1);
    k++;
  }
  n = oc_numel(y);
  X = oc_alloc(OC_DOUBLE, 1, n > 0 ? 2 * n - 1 : 0);
  Y = oc_alloc(OC_DOUBLE, 1, n > 0 ? 2 * n - 1 : 0);
  for (i = 0; i < n; i++) {
    X->re[2 * i] = x->re[i];
    Y->re[2 * i] = y->re[i];
    if (i + 1 < n) {
      X->re[2 * i + 1] = x->re[i + 1];
      Y->re[2 * i + 1] = y->re[i];
    }
  }
  ln = gui_new(GT_LINE, ax);
  gui_put(ln, "XData", X);
  gui_put(ln, "YData", Y);
  gui_next_color(ax, rgb);
  gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  if (k < nin && in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    char ls[4];
    int mk, hc;
    if (gui_linespec(s, ls, &mk, rgb, &hc)) {
      if (hc) gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
      if (ls[0]) gui_put(ln, "LineStyle", oc_str(ls));
      k++;
    }
    free(s);
  }
  gui_set_pairs_no_parent(ln, nin - k, in + k, "stairs");
  oc_unref(x);
  oc_unref(y);
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

OCB(scatter) {
  int k = 0;
  gui_obj *ax, *ln;
  double rgb[3], ms = 6;
  int filled = 0, j;
  char mk[2] = "o";
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k + 1 >= nin) oc_error("scatter: X and Y are required");
  ln = gui_new(GT_LINE, ax);
  gui_put(ln, "XData", gui_num_ov(in[k], "scatter"));
  gui_put(ln, "YData", gui_num_ov(in[k + 1], "scatter"));
  k += 2;
  gui_next_color(ax, rgb);
  if (k < nin && in[k]->cls != OC_CHAR) {
    if (oc_numel(in[k]) >= 1 && !oc_isempty(in[k])) ms = sqrt(in[k]->re[0]);
    k++;
  }
  if (k < nin && in[k]->cls != OC_CHAR) {
    if (oc_numel(in[k]) == 3) gui_parse_color(in[k], rgb);
    k++;
  }
  for (j = k; j < nin; j++)
    if (in[j]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[j]);
      char ls[4];
      int m, hc;
      double c2[3];
      if (gui_ieq(s, "filled")) {
        filled = 1;
        k = j + 1;
      } else if (gui_linespec(s, ls, &m, c2, &hc) && j == k) {
        if (m) mk[0] = (char)m;
        if (hc) memcpy(rgb, c2, sizeof rgb);
        k = j + 1;
      }
      free(s);
    }
  gui_put(ln, "LineStyle", oc_str("none"));
  gui_put(ln, "Marker", oc_str(mk));
  gui_put(ln, "MarkerSize", oc_scalar(ms));
  gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  if (filled) gui_put(ln, "MarkerFaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  gui_set_pairs_no_parent(ln, nin - k, in + k, "scatter");
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

static void gui_image_impl(int nin, OV **in, int nout, OV **out, int scaled) {
  int k = 0;
  gui_obj *ax, *im;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  im = gui_new(GT_IMAGE, ax);
  if (k + 2 < nin + 0 && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR && in[k + 2]->cls != OC_CHAR) {
    double v[2];
    v[0] = in[k]->re[0];
    v[1] = in[k]->re[oc_numel(in[k]) - 1];
    gui_put(im, "XData", gui_vecv(2, v));
    v[0] = in[k + 1]->re[0];
    v[1] = in[k + 1]->re[oc_numel(in[k + 1]) - 1];
    gui_put(im, "YData", gui_vecv(2, v));
    k += 2;
  }
  if (k < nin && in[k]->cls != OC_CHAR) {
    gui_put(im, "CData", oc_ref(in[k]));
    k++;
  }
  if (scaled) {
    gui_put(im, "CDataMapping", oc_str("scaled"));
    if (k < nin && in[k]->cls != OC_CHAR && oc_numel(in[k]) == 2) {
      gui_put(ax, "CLim", oc_convert(in[k], OC_DOUBLE));
      gui_put(ax, "CLimMode", oc_str("manual"));
      k++;
    }
  }
  gui_set_pairs_no_parent(im, nin - k, in + k, scaled ? "imagesc" : "image");
  gui_put(ax, "YDir", oc_str("reverse"));
  gui_put(ax, "__tight__", oc_str("on"));
  gui_put(ax, "Box", oc_str("on"));
  if (nout > 0) out[0] = oc_scalar(im->h);
}

OCB(image) { OC_BI_PROLOGUE; gui_image_impl(nin, in, nout, out, 0); }
OCB(imagesc) { OC_BI_PROLOGUE; gui_image_impl(nin, in, nout, out, 1); }
OCB(imshow) {
  OC_BI_PROLOGUE;
  gui_image_impl(nin > 1 ? 1 : nin, in, nout, out, 0);
  {
    gui_obj *ax = gui_current_axes(1);
    int k;
    gui_put(ax, "Visible", oc_str("off"));
    for (k = ax->nkids - 1; k >= 0; k--)
      if (ax->kids[k]->type == GT_IMAGE && ax->kids[k]->alive) {
        OV *c = gui_get(ax->kids[k], "CData");
        if (c && c->cls != OC_UINT8 && c->cls != OC_LOGICAL) {
          /* grayscale doubles in [0 1] */
          gui_put(ax->kids[k], "CDataMapping", oc_str("scaled"));
          gui_put(ax, "CLim", gui_vecv(2, (double[2]){0, 1}));
          gui_put(ax, "CLimMode", oc_str("manual"));
        }
        break;
      }
    {
      OV *g = NULL, *n256 = oc_scalar(256);
      oc_bi_gray(NULL, 1, &n256, 1, &g);
      oc_unref(n256);
      gui_put(gui_figure_of(ax), "Colormap", g);
    }
  }
}

/* ------------------------------------------------------------------ hold, grid, box, axis, limits */

static int gui_onoff_arg(int nin, OV **in, int k, int cur, const char *fname) {
  char *s;
  int r;
  if (k >= nin) return !cur;
  s = oc_to_cstr(in[k]);
  if (gui_ieq(s, "on") || gui_ieq(s, "all")) r = 1;
  else if (gui_ieq(s, "off")) r = 0;
  else if (gui_ieq(s, "toggle")) r = !cur;
  else if (gui_ieq(s, "minor")) r = 2;
  else {
    free(s);
    oc_error("%s: invalid option", fname);
    return 0;
  }
  free(s);
  return r;
}

OCB(hold) {
  int k = 0;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  {
    int r = gui_onoff_arg(nin, in, k, gui_is(ax, "NextPlot", "add"), "hold");
    gui_put(ax, "NextPlot", oc_str(r ? "add" : "replace"));
  }
}

OCB(ishold) {
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_axes(0);
  out[0] = oc_logical(ax && gui_is(ax, "NextPlot", "add"));
}

OCB(grid) {
  int k = 0, r;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  r = gui_onoff_arg(nin, in, k, gui_on(ax, "XGrid"), "grid");
  if (r == 2) {
    gui_put(ax, "XMinorGrid", oc_str("on"));
    gui_put(ax, "YMinorGrid", oc_str("on"));
    r = 1;
  }
  gui_put(ax, "XGrid", oc_str(r ? "on" : "off"));
  gui_put(ax, "YGrid", oc_str(r ? "on" : "off"));
  gui_dirty(ax);
}

OCB(box) {
  int k = 0, r;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  r = gui_onoff_arg(nin, in, k, gui_on(ax, "Box"), "box");
  gui_put(ax, "Box", oc_str(r ? "on" : "off"));
  gui_dirty(ax);
}

OCB(axis) {
  int k = 0, is3;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  for (; k < nin; k++) {
    if (in[k]->cls != OC_CHAR) {
      OV *v = in[k];
      if (oc_hasdata_cls(v->cls) && (oc_numel(v) == 4 || oc_numel(v) == 6 || oc_numel(v) == 2)) {
        int ax_i, nax = (int)oc_numel(v) / 2;
        static const char *const lim[3] = {"XLim", "YLim", "ZLim"}, *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"};
        for (ax_i = 0; ax_i < nax; ax_i++) {
          double a[2];
          gui_axis_lim(ax, ax_i, a); /* non-finite entries keep their automatic value */
          if (isfinite(v->re[2 * ax_i])) a[0] = v->re[2 * ax_i];
          if (isfinite(v->re[2 * ax_i + 1])) a[1] = v->re[2 * ax_i + 1];
          if (!(a[0] < a[1])) oc_error("axis: LIMIT vector must have strictly increasing elements");
          gui_put(ax, lim[ax_i], gui_vecv(2, a));
          gui_put(ax, md[ax_i], oc_str("manual"));
        }
      }
      continue;
    }
    {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "tight") || gui_ieq(s, "image")) {
        int ai;
        static const char *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"},
                                 *const lm[3] = {"XLimitMethod", "YLimitMethod", "ZLimitMethod"};
        gui_put(ax, "__tight__", oc_str("on"));
        for (ai = 0; ai < 3; ai++) { /* like Octave: automatic limits that hug the data */
          gui_put(ax, lm[ai], oc_str("tight"));
          gui_put(ax, md[ai], oc_str("auto"));
        }
        if (gui_ieq(s, "image")) {
          static const double one[3] = {1, 1, 1};
          gui_put(ax, "DataAspectRatio", gui_vecv(3, one));
          gui_put(ax, "DataAspectRatioMode", oc_str("manual"));
        }
      } else if (gui_ieq(s, "auto") || gui_ieq(s, "normal") || gui_ieq(s, "fill")) {
        int ai;
        static const char *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"},
                                 *const lm[3] = {"XLimitMethod", "YLimitMethod", "ZLimitMethod"};
        for (ai = 0; ai < 3; ai++) {
          gui_put(ax, md[ai], oc_str("auto"));
          gui_put(ax, lm[ai], oc_str("tickaligned"));
        }
        gui_put(ax, "__tight__", oc_str("off"));
        if (!gui_ieq(s, "auto")) {
          gui_put(ax, "DataAspectRatioMode", oc_str("auto"));
          gui_put(ax, "PlotBoxAspectRatioMode", oc_str("auto"));
        }
      } else if (gui_ieq(s, "manual")) {
        double l[2];
        int ai;
        static const char *const lim[3] = {"XLim", "YLim", "ZLim"}, *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"};
        for (ai = 0; ai < 3; ai++) {
          gui_axis_lim(ax, ai, l);
          gui_put(ax, lim[ai], gui_vecv(2, l));
          gui_put(ax, md[ai], oc_str("manual"));
        }
      } else if (gui_ieq(s, "off")) gui_put(ax, "Visible", oc_str("off"));
      else if (gui_ieq(s, "on")) gui_put(ax, "Visible", oc_str("on"));
      else if (gui_ieq(s, "ij")) gui_put(ax, "YDir", oc_str("reverse"));
      else if (gui_ieq(s, "xy")) gui_put(ax, "YDir", oc_str("normal"));
      else if (gui_ieq(s, "equal")) {
        static const double one[3] = {1, 1, 1};
        gui_put(ax, "DataAspectRatio", gui_vecv(3, one));
        gui_put(ax, "DataAspectRatioMode", oc_str("manual"));
      } else if (gui_ieq(s, "square")) {
        static const double one[3] = {1, 1, 1};
        gui_put(ax, "PlotBoxAspectRatio", gui_vecv(3, one));
        gui_put(ax, "PlotBoxAspectRatioMode", oc_str("manual"));
      }
      /* vis3d / padded / tickaligned / label / nolabel: accepted */
      free(s);
    }
  }
  gui_dirty(ax);
  is3 = gui_axes_is3d(ax);
  if (nout > 0) {
    double v[6], l[2];
    int ai;
    for (ai = 0; ai < 3; ai++) {
      gui_axis_lim(ax, ai, l);
      v[2 * ai] = l[0];
      v[2 * ai + 1] = l[1];
    }
    out[0] = gui_vecv(is3 ? 6 : 4, v);
  }
}
static void gui_lim_impl(int nin, OV **in, int nout, OV **out, int y, const char *fname) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  const char *lim = y ? "YLim" : "XLim", *mode = y ? "YLimMode" : "XLimMode";
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "auto")) gui_put(ax, mode, oc_str("auto"));
      else if (gui_ieq(s, "manual")) {
        double l[2];
        gui_axis_lim(ax, y, l);
        gui_put(ax, lim, gui_vecv(2, l));
        gui_put(ax, mode, oc_str("manual"));
      } else if (gui_ieq(s, "mode")) {
        free(s);
        out[0] = oc_ref(gui_get(ax, mode));
        return;
      }
      free(s);
    } else {
      OV *v = in[k];
      double l[2];
      if (oc_numel(v) != 2) oc_error("%s: LIMITS must be a 2-element vector", fname);
      l[0] = v->re[0];
      l[1] = v->re[1];
      if (isfinite(l[0]) && isfinite(l[1]) && !(l[1] > l[0])) oc_error("%s: axis limits must be increasing", fname);
      gui_put(ax, lim, gui_vecv(2, l));
      gui_put(ax, mode, oc_str("manual"));
    }
    gui_dirty(ax);
    if (nout == 0) return;
  }
  {
    double l[2];
    gui_axis_lim(ax, y, l);
    out[0] = gui_vecv(2, l);
  }
}

OCB(xlim) { OC_BI_PROLOGUE; gui_lim_impl(nin, in, nout, out, 0, "xlim"); }
OCB(ylim) { OC_BI_PROLOGUE; gui_lim_impl(nin, in, nout, out, 1, "ylim"); }
static void gui_ticks_impl(int nin, OV **in, int nout, OV **out, int y, int labels) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  const char *p = labels ? (y ? "YTickLabel" : "XTickLabel") : (y ? "YTick" : "XTick");
  if (k < nin) {
    gui_set(ax, p, in[k]);
    if (nout == 0) return;
  }
  out[0] = gui_get_value(ax, p);
}
OCB(xticks) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 0, 0); }
OCB(yticks) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 1, 0); }
OCB(xticklabels) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 0, 1); }
OCB(yticklabels) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 1, 1); }

/* ------------------------------------------------------------------ labels */

static void gui_label_impl(int nin, OV **in, int nout, OV **out, const char *prop, const char *fname) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k), *t;
  OV *hv = gui_get(ax, prop);
  t = hv && oc_numel(hv) == 1 ? gui_from_handle(hv->re[0]) : NULL;
  if (!t) t = gui_label_new(ax, prop);
  if (k < nin) {
    gui_put(t, "String", oc_ref(in[k]));
    k++;
  }
  gui_set_pairs(t, nin - k, in + k, fname);
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(t->h);
}

OCB(xlabel) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "XLabel", "xlabel"); }
OCB(ylabel) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "YLabel", "ylabel"); }
OCB(zlabel) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "ZLabel", "zlabel"); }
OCB(title) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "Title", "title"); }

/* ------------------------------------------------------------------ legend */

static gui_obj *gui_find_legend(gui_obj *ax) {
  int k;
  for (k = 0; k < ax->nkids; k++)
    if (ax->kids[k]->alive && ax->kids[k]->type == GT_LEGEND) return ax->kids[k];
  return NULL;
}

OCB(legend) {
  int k = 0, i;
  gui_obj *ax, *lg;
  OV *handles = NULL, *labels = NULL;
  oc_list lab;
  OC_BI_PROLOGUE;
  memset(&lab, 0, sizeof lab);
  ax = gui_target_axes(nin, in, &k);
  lg = gui_find_legend(ax);
  /* explicit handle vector */
  if (k < nin && in[k]->cls != OC_CHAR && in[k]->cls != OC_CELL) {
    handles = oc_convert(in[k], OC_DOUBLE);
    k++;
  }
  if (k < nin && in[k]->cls == OC_CELL) {
    labels = oc_ref(in[k]);
    k++;
  }
  /* string labels until a known option keyword */
  while (k < nin && in[k]->cls == OC_CHAR && !labels) {
    char *s = oc_to_cstr(in[k]);
    if (gui_ieq(s, "off")) {
      free(s);
      if (lg) gui_delete(lg);
      oc_list_free(&lab);
      oc_unref(handles);
      if (nout > 0) out[0] = oc_empty();
      return;
    }
    if (gui_ieq(s, "show") || gui_ieq(s, "hide") || gui_ieq(s, "toggle") || gui_ieq(s, "boxoff") ||
        gui_ieq(s, "boxon")) {
      if (!lg) lg = gui_new(GT_LEGEND, ax);
      if (gui_ieq(s, "hide")) gui_put(lg, "Visible", oc_str("off"));
      else if (gui_ieq(s, "show")) gui_put(lg, "Visible", oc_str("on"));
      else if (gui_ieq(s, "toggle")) gui_put(lg, "Visible", oc_str(gui_on(lg, "Visible") ? "off" : "on"));
      else gui_put(lg, "Box", oc_str(gui_ieq(s, "boxon") ? "on" : "off"));
      free(s);
      k++;
      continue;
    }
    {
      static const char *opts[] = {"Location", "Orientation", "Box", "TextColor", "Color", "EdgeColor", "FontSize",
                                   "FontName", "FontWeight", "Interpreter", "Visible", "NumColumns", "AutoUpdate",
                                   "Title", NULL};
      int isopt = 0, q;
      for (q = 0; opts[q]; q++)
        if (gui_ieq(opts[q], s)) isopt = 1;
      if (isopt && k + 1 < nin) {
        free(s);
        break;
      }
    }
    oc_list_push(&lab, oc_str(s));
    free(s);
    k++;
  }
  if (!lg) lg = gui_new(GT_LEGEND, ax);
  gui_put(lg, "HandleVisibility", oc_str("on"));
  /* plottable children in creation order */
  if (!handles) {
    int n = 0;
    for (i = 0; i < ax->nkids; i++)
      if (ax->kids[i]->alive && (ax->kids[i]->type == GT_LINE || ax->kids[i]->type == GT_PATCH)) n++;
    handles = oc_alloc(OC_DOUBLE, 1, n);
    n = 0;
    for (i = 0; i < ax->nkids; i++)
      if (ax->kids[i]->alive && (ax->kids[i]->type == GT_LINE || ax->kids[i]->type == GT_PATCH))
        handles->re[n++] = ax->kids[i]->h;
  }
  if (!labels && lab.n > 0) {
    labels = oc_cell_new(1, lab.n);
    for (i = 0; i < lab.n; i++) {
      oc_unref(labels->cell[i]);
      labels->cell[i] = oc_ref(lab.v[i]);
    }
  }
  if (labels) {
    /* only as many entries as labels */
    oc_idx nl = labels->cls == OC_CELL ? oc_numel(labels) : labels->r;
    if (oc_numel(handles) > nl) {
      OV *h2 = oc_alloc(OC_DOUBLE, 1, nl);
      oc_idx q;
      for (q = 0; q < nl; q++) h2->re[q] = handles->re[q];
      oc_unref(handles);
      handles = h2;
    }
    if (labels->cls == OC_CELL) {
      oc_idx q;
      for (q = 0; q < oc_numel(labels) && q < oc_numel(handles); q++) {
        gui_obj *o = gui_from_handle(handles->re[q]);
        if (o) gui_put(o, "DisplayName", oc_ref(labels->cell[q]));
      }
    }
    gui_put(lg, "String", labels);
  } else {
    OV *c = oc_cell_new(1, oc_numel(handles));
    oc_idx q;
    for (q = 0; q < oc_numel(handles); q++) {
      gui_obj *o = gui_from_handle(handles->re[q]);
      OV *dn = o ? gui_get(o, "DisplayName") : NULL;
      char nm[32];
      oc_unref(c->cell[q]);
      if (dn && oc_numel(dn) > 0) c->cell[q] = oc_ref(dn);
      else {
        snprintf(nm, sizeof nm, "data%d", (int)q + 1);
        c->cell[q] = oc_str(nm);
        if (o) gui_put(o, "DisplayName", oc_str(nm));
      }
    }
    gui_put(lg, "String", c);
  }
  gui_put(lg, "__handles__", handles);
  gui_set_pairs(lg, nin - k, in + k, "legend");
  oc_list_free(&lab);
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(lg->h);
}

/* ------------------------------------------------------------------ subplot */

OCB(subplot) {
  int m, n, p0, p1, k;
  gui_obj *f, *a = NULL;
  double pos[4];
  OC_BI_PROLOGUE;
  if (nin == 1) {
    int v = (int)oc_to_double(in[0], "subplot");
    m = v / 100;
    n = (v / 10) % 10;
    p0 = p1 = v % 10;
    k = 1;
  } else {
    if (nin < 3) oc_error("Invalid call to subplot");
    m = (int)oc_to_double(in[0], "subplot");
    n = (int)oc_to_double(in[1], "subplot");
    p0 = (int)in[2]->re[0];
    p1 = (int)in[2]->re[oc_numel(in[2]) - 1];
    k = 3;
  }
  if (m < 1 || n < 1 || p0 < 1 || p1 > m * n) oc_error("subplot: index value exceeds number of subplots");
  f = gui_current_figure(1);
  {
    int r0 = (p0 - 1) / n, c0 = (p0 - 1) % n, r1 = (p1 - 1) / n, c1 = (p1 - 1) % n;
    double cw = 1.0 / n, rh = 1.0 / m, ml = 0.13, mr = 0.095, mb = 0.11, mt = 0.075;
    int rmin = r0 < r1 ? r0 : r1, rmax = r0 < r1 ? r1 : r0, cmin = c0 < c1 ? c0 : c1, cmax = c0 < c1 ? c1 : c0;
    double x0 = cmin * cw, x1 = (cmax + 1) * cw, y1 = 1 - rmin * rh, y0 = 1 - (rmax + 1) * rh;
    pos[0] = x0 + cw * ml * (n > 1 ? 1.2 : 1);
    pos[1] = y0 + rh * mb * (m > 1 ? 1.4 : 1);
    pos[2] = (x1 - x0) - cw * (ml + mr) * (n > 1 ? 1.2 : 1);
    pos[3] = (y1 - y0) - rh * (mb + mt) * (m > 1 ? 1.4 : 1);
    if (m == 1 && n == 1) {
      pos[0] = 0.13;
      pos[1] = 0.11;
      pos[2] = 0.775;
      pos[3] = 0.815;
    }
  }
  /* reuse an axes at the same position */
  for (k = 0; k < f->nkids; k++) {
    gui_obj *c = f->kids[k];
    double p[4];
    if (c->alive && c->type == GT_AXES && gui_is(c, "Units", "normalized") && gui_vec(c, "Position", p, 4) == 4 &&
        fabs(p[0] - pos[0]) < 1e-6 && fabs(p[1] - pos[1]) < 1e-6 && fabs(p[2] - pos[2]) < 1e-6 &&
        fabs(p[3] - pos[3]) < 1e-6)
      a = c;
  }
  if (!a) {
    a = gui_new_axes(f);
    gui_put(a, "Position", gui_vecv(4, pos));
  }
  gui_put(f, "CurrentAxes", oc_scalar(a->h));
  if (nout > 0) out[0] = oc_scalar(a->h);
}
