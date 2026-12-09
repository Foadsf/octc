/*
 * gui_3dapi.c - the user-level graphics functions that build 3-D content: surface, surf,
 * mesh, pcolor, plot3, view, light, lighting, shading, material, caxis, colorbar, zlim ...
 * They follow the semantics of Octave 11's plot/ m-files.
 */

static OV *g3a_dbl(OV *v, const char *fname) {
  if (!v || !oc_hasdata_cls(v->cls) || v->cls == OC_CELL || v->cls == OC_STRUCT) oc_error("%s: arguments must be numeric", fname);
  if (v->cplx) oc_error("%s: arguments must be real", fname);
  return oc_convert(v, OC_DOUBLE);
}

static int g3a_isvec(OV *v) { return v->r == 1 || v->c == 1; }

static void g3a_str(gui_obj *o, const char *prop, const char *val) {
  OV *v = oc_str(val);
  gui_set(o, prop, v);
  oc_unref(v);
}

static void g3a_put_view(gui_obj *ax, double az, double el) {
  double v[2];
  v[0] = az;
  v[1] = el;
  gui_put(ax, "View", gui_vecv(2, v));
  gui_dirty(ax);
}

static int g3a_ishold(gui_obj *ax) { return gui_is(ax, "NextPlot", "add"); }

/* collect surfaces/patches below an axes; hggroups holding contours are not entered */
static void g3a_collect(gui_obj *par, int types, gui_obj **out, int *n, int max) {
  int i;
  for (i = 0; i < par->nkids; i++) {
    gui_obj *c = par->kids[i];
    if (!c->alive) continue;
    if (c->type == GT_HGGROUP) {
      if (!gui_get(c, "LevelStep")) g3a_collect(c, types, out, n, max);
      continue;
    }
    if (((types & 1) && c->type == GT_SURFACE) || ((types & 2) && c->type == GT_PATCH)) {
      if (*n < max) out[(*n)++] = c;
    }
  }
}

/* ================================================================== surface family */

static gui_obj *g3a_surface_obj(gui_obj *ax, int nin, OV **in, int k, const char *fname) {
  int nnum = 0, first;
  OV *x = NULL, *y = NULL, *z = NULL, *c = NULL;
  gui_obj *sf;
  while (k + nnum < nin && in[k + nnum]->cls != OC_CHAR) nnum++;
  first = k + nnum;
  if (nnum == 0) { /* default surface: eye(3) */
    oc_idx i;
    z = oc_alloc(OC_DOUBLE, 3, 3);
    for (i = 0; i < 3; i++) z->re[i * 3 + i] = 1;
    c = oc_ref(z);
    x = oc_alloc(OC_DOUBLE, 1, 3);
    y = oc_alloc(OC_DOUBLE, 3, 1);
    for (i = 0; i < 3; i++) x->re[i] = y->re[i] = (double)(i + 1);
  } else if (nnum == 1 || nnum == 2) {
    oc_idx i;
    z = g3a_dbl(in[k], fname);
    if (z->r < 2 || z->c < 2) {
      oc_unref(z);
      oc_error("%s: Z argument must be a matrix", fname);
    }
    c = nnum == 2 ? g3a_dbl(in[k + 1], fname) : oc_ref(z);
    x = oc_alloc(OC_DOUBLE, 1, z->c);
    y = oc_alloc(OC_DOUBLE, z->r, 1);
    for (i = 0; i < z->c; i++) x->re[i] = (double)(i + 1);
    for (i = 0; i < z->r; i++) y->re[i] = (double)(i + 1);
  } else if (nnum == 3 || nnum == 4) {
    x = g3a_dbl(in[k], fname);
    y = g3a_dbl(in[k + 1], fname);
    z = g3a_dbl(in[k + 2], fname);
    c = nnum == 4 ? g3a_dbl(in[k + 3], fname) : oc_ref(z);
    if (nnum == 4 && !(c->r == z->r && c->c == z->c)) {
      oc_unref(x);
      oc_unref(y);
      oc_unref(z);
      oc_unref(c);
      oc_error("%s: Z and C must have the same size", fname);
    }
    if (g3a_isvec(x) && g3a_isvec(y) && z->r > 0) {
      if (z->r == oc_numel(y) && z->c == oc_numel(x)) {
        OV *xr = oc_alloc(OC_DOUBLE, 1, oc_numel(x)), *yc = oc_alloc(OC_DOUBLE, oc_numel(y), 1);
        memcpy(xr->re, x->re, sizeof(double) * (size_t)oc_numel(x));
        memcpy(yc->re, y->re, sizeof(double) * (size_t)oc_numel(y));
        oc_unref(x);
        oc_unref(y);
        x = xr;
        y = yc;
      } else {
        oc_unref(x);
        oc_unref(y);
        oc_unref(z);
        oc_unref(c);
        oc_error("%s: rows (Z) must be the same as length (Y) and columns (Z) must be the same as length (X)", fname);
      }
    } else if (!(x->r == y->r && x->c == y->c && x->r == z->r && x->c == z->c)) {
      oc_unref(x);
      oc_unref(y);
      oc_unref(z);
      oc_unref(c);
      oc_error("%s: X, Y, and Z must have the same dimensions", fname);
    }
  } else
    oc_error("Invalid call to %s", fname);
  sf = gui_new(GT_SURFACE, ax);
  gui_put(sf, "XData", x);
  gui_put(sf, "YData", y);
  gui_put(sf, "ZData", z);
  gui_put(sf, "CData", c);
  gui_set_pairs_no_parent(sf, nin - first, in + first, fname);
  gui_dirty(ax);
  return sf;
}

OCB(surface) {
  int k = 0;
  gui_obj *ax, *sf;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  sf = g3a_surface_obj(ax, nin, in, k, "surface");
  if (!g3a_ishold(ax)) g3a_put_view(ax, 0, 90);
  gui_created(sf);
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

static void g3a_grids(gui_obj *ax, const char *v) {
  g3a_str(ax, "XGrid", v);
  g3a_str(ax, "YGrid", v);
  g3a_str(ax, "ZGrid", v);
}

static gui_obj *g3a_surf_common(int nin, OV **in, const char *fname, int mesh) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k), *sf;
  int hold, nnum = 0, i;
  OV **a;
  hold = g3a_ishold(ax);
  gui_newplot(ax);
  while (k + nnum < nin && in[k + nnum]->cls != OC_CHAR) nnum++;
  /* insert the mesh properties before the user's own property pairs */
  a = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nin + 10));
  for (i = 0; i < nnum; i++) a[i] = in[k + i];
  i = nnum;
  if (mesh) {
    a[i++] = oc_str("FaceColor");
    a[i++] = oc_str("w");
    a[i++] = oc_str("EdgeColor");
    a[i++] = oc_str("flat");
    a[i++] = oc_str("FaceLighting");
    a[i++] = oc_str("none");
    a[i++] = oc_str("EdgeLighting");
    a[i++] = oc_str("flat");
  }
  {
    int j, base = i;
    for (j = k + nnum; j < nin; j++) a[i++] = in[j];
    sf = g3a_surface_obj(ax, i, a, 0, fname);
    for (j = nnum; j < base; j++) oc_unref(a[j]);
  }
  free(a);
  if (!hold) {
    g3a_put_view(ax, -37.5, 30);
    g3a_grids(ax, "on");
    g3a_str(ax, "Box", "off");
  }
  gui_created(sf);
  return sf;
}

OCB(surf) {
  gui_obj *sf;
  OC_BI_PROLOGUE;
  sf = g3a_surf_common(nin, in, "surf", 0);
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

OCB(mesh) {
  gui_obj *sf;
  OC_BI_PROLOGUE;
  sf = g3a_surf_common(nin, in, "mesh", 1);
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

static void gui_contour_on_surface(gui_obj *ax, gui_obj *sf, int three);

OCB(surfc) {
  gui_obj *sf;
  OC_BI_PROLOGUE;
  sf = g3a_surf_common(nin, in, "surfc", 0);
  gui_contour_on_surface(sf->parent, sf, 1);
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

OCB(meshc) {
  gui_obj *sf;
  OC_BI_PROLOGUE;
  sf = g3a_surf_common(nin, in, "meshc", 1);
  gui_contour_on_surface(sf->parent, sf, 1);
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

OCB(surfl) {
  gui_obj *sf;
  int k;
  OC_BI_PROLOGUE;
  /* surfl: shaded surface; the light object stands in for Octave's pre-computed shading */
  sf = g3a_surf_common(nin, in, "surfl", 0);
  g3a_str(sf, "EdgeColor", "none");
  g3a_str(sf, "FaceColor", "interp");
  g3a_str(sf, "FaceLighting", "gouraud");
  {
    gui_obj *l = gui_new(GT_LIGHT, sf->parent);
    double p[3] = {-1, -1, 1};
    gui_put(l, "Position", gui_vecv(3, p));
  }
  (void)k;
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

OCB(pcolor) {
  int k = 0, hold, nn;
  gui_obj *ax, *sf;
  OV *a[4];
  OV *xx = NULL, *yy = NULL, *zz = NULL, *cc = NULL;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  nn = nin - k;
  if (nn == 1) {
    oc_idx i;
    cc = g3a_dbl(in[k], "pcolor");
    xx = oc_alloc(OC_DOUBLE, 1, cc->c);
    yy = oc_alloc(OC_DOUBLE, cc->r, 1);
    for (i = 0; i < cc->c; i++) xx->re[i] = (double)(i + 1);
    for (i = 0; i < cc->r; i++) yy->re[i] = (double)(i + 1);
  } else if (nn == 3) {
    xx = g3a_dbl(in[k], "pcolor");
    yy = g3a_dbl(in[k + 1], "pcolor");
    cc = g3a_dbl(in[k + 2], "pcolor");
  } else
    oc_error("Invalid call to pcolor");
  zz = oc_alloc(OC_DOUBLE, cc->r, cc->c);
  hold = g3a_ishold(ax);
  gui_newplot(ax);
  a[0] = xx;
  a[1] = yy;
  a[2] = zz;
  a[3] = cc;
  sf = g3a_surface_obj(ax, 4, a, 0, "pcolor");
  oc_unref(xx);
  oc_unref(yy);
  oc_unref(zz);
  oc_unref(cc);
  g3a_str(sf, "FaceColor", "flat");
  if (!hold) {
    g3a_put_view(ax, 0, 90);
    g3a_str(ax, "Box", "on");
    gui_put(ax, "XLimMode", oc_str("auto"));
    gui_put(ax, "YLimMode", oc_str("auto"));
    gui_put(ax, "ZLimMode", oc_str("auto"));
    gui_put(ax, "XLimitMethod", oc_str("tight"));
    gui_put(ax, "YLimitMethod", oc_str("tight"));
    gui_put(ax, "ZLimitMethod", oc_str("tight"));
  }
  gui_created(sf);
  if (nout > 0) out[0] = oc_scalar(sf->h);
}

/* plot3 / scatter3 */
OCB(plot3) {
  int k = 0, hold, i, nl = 0;
  gui_obj *ax;
  oc_list hs;
  OC_BI_PROLOGUE;
  memset(&hs, 0, sizeof hs);
  ax = gui_target_axes(nin, in, &k);
  hold = g3a_ishold(ax);
  gui_newplot(ax);
  while (k < nin) {
    OV *x, *y, *z, **xs, **ys;
    char spec[64] = "";
    int n, j, prop_start = 0;
    if (in[k]->cls == OC_CHAR) break;
    if (k + 2 >= nin || in[k + 1]->cls == OC_CHAR || in[k + 2]->cls == OC_CHAR) oc_error("plot3: invalid arguments");
    x = g3a_dbl(in[k], "plot3");
    y = g3a_dbl(in[k + 1], "plot3");
    z = g3a_dbl(in[k + 2], "plot3");
    k += 3;
    if (k < nin && in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      char ls[4];
      int mk, hc;
      double rgb[3];
      if (gui_linespec(s, ls, &mk, rgb, &hc)) {
        snprintf(spec, sizeof spec, "%s", s);
        k++;
      }
      free(s);
    }
    (void)prop_start;
    /* columns of matrices become separate lines */
    {
      oc_idx nc = g3a_isvec(x) ? 1 : x->c, q, m = g3a_isvec(x) ? oc_numel(x) : x->r;
      n = (int)nc;
      xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
      ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
      for (j = 0; j < n; j++) {
        OV *xc = oc_alloc(OC_DOUBLE, 1, m), *yc = oc_alloc(OC_DOUBLE, 1, m), *zc = oc_alloc(OC_DOUBLE, 1, m);
        gui_obj *ln;
        double rgb[3];
        char ls[4];
        int mk = 0, hc = 0;
        for (q = 0; q < m; q++) {
          xc->re[q] = x->re[(oc_idx)j * m + q];
          yc->re[q] = (oc_idx)j * m + q < oc_numel(y) ? y->re[(oc_idx)j * m + q] : y->re[q];
          zc->re[q] = (oc_idx)j * m + q < oc_numel(z) ? z->re[(oc_idx)j * m + q] : z->re[q];
        }
        ln = gui_new(GT_LINE, ax);
        gui_put(ln, "XData", xc);
        gui_put(ln, "YData", yc);
        gui_put(ln, "ZData", zc);
        if (spec[0] && gui_linespec(spec, ls, &mk, rgb, &hc)) {
          if (!hc) gui_next_color(ax, rgb);
          gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
          if (ls[0]) gui_put(ln, "LineStyle", oc_str(ls));
          else if (mk) gui_put(ln, "LineStyle", oc_str("none"));
          if (mk) {
            char mm[2] = {(char)mk, 0};
            gui_put(ln, "Marker", oc_str(mm));
          }
        } else {
          gui_next_color(ax, rgb);
          gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
        }
        oc_list_push(&hs, oc_scalar(ln->h));
        nl++;
      }
      free(xs);
      free(ys);
    }
    oc_unref(x);
    oc_unref(y);
    oc_unref(z);
  }
  for (i = 0; i < hs.n; i++) {
    gui_obj *ln = gui_from_handle(hs.v[i]->re[0]);
    gui_set_pairs_no_parent(ln, nin - k, in + k, "plot3");
  }
  if (!hold) {
    g3a_put_view(ax, -37.5, 30);
    g3a_grids(ax, "on");
  }
  gui_dirty(ax);
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, hs.n, hs.n ? 1 : 0);
    for (i = 0; i < hs.n; i++) r->re[i] = hs.v[i]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
  (void)nl;
}

OCB(scatter3) {
  int k = 0, hold;
  gui_obj *ax, *ln;
  OV *x, *y, *z;
  double rgb[3] = {0, 0.447, 0.741}, ms = 6;
  char mk[16] = "o";
  int filled = 0;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (nin - k < 3) oc_error("Invalid call to scatter3");
  hold = g3a_ishold(ax);
  gui_newplot(ax);
  x = g3a_dbl(in[k], "scatter3");
  y = g3a_dbl(in[k + 1], "scatter3");
  z = g3a_dbl(in[k + 2], "scatter3");
  k += 3;
  if (k < nin && in[k]->cls != OC_CHAR) {
    if (oc_numel(in[k]) == 1) ms = sqrt(in[k]->re[0]) * 0.9;
    k++;
  }
  if (k < nin && in[k]->cls != OC_CHAR && in[k]->c == 3 && in[k]->r == 1) {
    rgb[0] = in[k]->re[0];
    rgb[1] = in[k]->re[1];
    rgb[2] = in[k]->re[2];
    k++;
  }
  while (k < nin && in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    if (gui_ieq(s, "filled")) {
      filled = 1;
      k++;
      free(s);
      continue;
    }
    if (strlen(s) == 1 && strchr("o+*.xsdv^<>ph", s[0])) {
      mk[0] = s[0];
      mk[1] = 0;
      k++;
      free(s);
      continue;
    }
    free(s);
    break;
  }
  ln = gui_new(GT_LINE, ax);
  gui_put(ln, "XData", x);
  gui_put(ln, "YData", y);
  gui_put(ln, "ZData", z);
  gui_put(ln, "LineStyle", oc_str("none"));
  gui_put(ln, "Marker", oc_str(mk));
  gui_put(ln, "MarkerSize", oc_scalar(ms));
  gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  if (filled) gui_put(ln, "MarkerFaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  gui_set_pairs_no_parent(ln, nin - k, in + k, "scatter3");
  if (!hold) {
    g3a_put_view(ax, -37.5, 30);
    g3a_grids(ax, "on");
  }
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

/* ================================================================== view, camera, aspect */

OCB(view) {
  int k = 0;
  gui_obj *ax;
  double az, el;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (nin - k == 1) {
    OV *v = in[k];
    if (!oc_hasdata_cls(v->cls) || v->cls == OC_CHAR) oc_error("view: invalid input");
    if (oc_numel(v) == 1) {
      if (v->re[0] == 2) {
        az = 0;
        el = 90;
      } else if (v->re[0] == 3) {
        az = -37.5;
        el = 30;
      } else
        oc_error("view: DIMS must be 2 or 3");
    } else if (oc_numel(v) == 2) {
      az = v->re[0];
      el = v->re[1];
    } else if (oc_numel(v) == 3) {
      double x = v->re[0], y = v->re[1], z = v->re[2];
      if (x == 0 && y == 0) {
        az = 0;
        el = z >= 0 ? 90 : -90;
      } else {
        az = atan2(x, -y) * 180 / G3_PI;
        el = atan2(z, hypot(x, y)) * 180 / G3_PI;
      }
    } else
      oc_error("view: invalid input");
    g3a_put_view(ax, az, el);
  } else if (nin - k == 2) {
    if (!oc_hasdata_cls(in[k]->cls) || !oc_hasdata_cls(in[k + 1]->cls) || oc_numel(in[k]) != 1 || oc_numel(in[k + 1]) != 1)
      oc_error("view: AZIMUTH and ELEVATION must be scalars");
    g3a_put_view(ax, in[k]->re[0], in[k + 1]->re[0]);
  } else if (nin - k > 2)
    oc_error("Invalid call to view");
  if (nout > 0 || nin - k == 0) {
    gui_view_get(ax, &az, &el);
    if (nout >= 2) {
      out[0] = oc_scalar(az);
      out[1] = oc_scalar(el);
    } else {
      double v[2];
      v[0] = az;
      v[1] = el;
      out[0] = gui_vecv(2, v);
    }
  }
}

OCB(daspect) {
  int k = 0;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "mode")) {
        free(s);
        out[0] = oc_ref(gui_get(ax, "DataAspectRatioMode"));
        return;
      }
      g3a_str(ax, "DataAspectRatioMode", gui_ieq(s, "manual") ? "manual" : "auto");
      free(s);
    } else {
      OV *v = g3a_dbl(in[k], "daspect");
      if (oc_numel(v) != 3) {
        oc_unref(v);
        oc_error("daspect: invalid data aspect ratio");
      }
      gui_put(ax, "DataAspectRatio", v);
      g3a_str(ax, "DataAspectRatioMode", "manual");
    }
    gui_dirty(ax);
    if (nout == 0) return;
  }
  {
    double da[3] = {1, 1, 1};
    if (!gui_is(ax, "DataAspectRatioMode", "manual")) {
      int q;
      double lim[3][2], m = 0;
      for (q = 0; q < 3; q++) {
        gui_axis_lim(ax, q, lim[q]);
        da[q] = lim[q][1] - lim[q][0];
        if (da[q] > m) m = da[q];
      }
      if (gui_axes_is3d(ax)) {
        for (q = 0; q < 3; q++) da[q] = m > 0 ? da[q] / m * (1.0 / 1.0) : 1;
        for (q = 0; q < 3; q++) da[q] = da[q] > 0 ? (lim[q][1] - lim[q][0]) / da[q] : 1;
      } else {
        da[0] = da[1] = da[2] = 1;
      }
    } else
      gui_vec(ax, "DataAspectRatio", da, 3);
    out[0] = gui_vecv(3, da);
  }
}

OCB(pbaspect) {
  int k = 0;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "mode")) {
        free(s);
        out[0] = oc_ref(gui_get(ax, "PlotBoxAspectRatioMode"));
        return;
      }
      g3a_str(ax, "PlotBoxAspectRatioMode", gui_ieq(s, "manual") ? "manual" : "auto");
      free(s);
    } else {
      OV *v = g3a_dbl(in[k], "pbaspect");
      if (oc_numel(v) != 3) {
        oc_unref(v);
        oc_error("pbaspect: invalid plot box aspect ratio");
      }
      gui_put(ax, "PlotBoxAspectRatio", v);
      g3a_str(ax, "PlotBoxAspectRatioMode", "manual");
    }
    gui_dirty(ax);
    if (nout == 0) return;
  }
  {
    double pb[3] = {1, 1, 1};
    gui_vec(ax, "PlotBoxAspectRatio", pb, 3);
    out[0] = gui_vecv(3, pb);
  }
}

/* interactive-mode toggles have no effect on a static render: accepted and ignored */
OCB(rotate3d) {
  OC_BI_PROLOGUE;
  if (nout > 0) out[0] = oc_empty();
}
OCB(zoom) {
  OC_BI_PROLOGUE;
  if (nout > 0) out[0] = oc_empty();
}
OCB(pan) {
  OC_BI_PROLOGUE;
  if (nout > 0) out[0] = oc_empty();
}
OCB(datacursormode) {
  OC_BI_PROLOGUE;
  if (nout > 0) out[0] = oc_empty();
}
OCB(brush) {
  OC_BI_PROLOGUE;
  if (nout > 0) out[0] = oc_empty();
}

/* ================================================================== light, lighting, shading, material */

OCB(light) {
  int k = 0;
  gui_obj *ax, *l;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  l = gui_new(GT_LIGHT, ax);
  gui_set_pairs_no_parent(l, nin - k, in + k, "light");
  gui_dirty(ax);
  gui_created(l);
  if (nout > 0) out[0] = oc_scalar(l->h);
}

static void g3a_light_at(gui_obj *ax, gui_obj *l, double az, double el, int local) {
  double vaz, vel, r[3], u[3], d[3], dir[3], lim[3][2], p[3], c3[3];
  int q;
  gui_view_get(ax, &vaz, &vel);
  g3_basis(vaz, vel, r, u, d);
  for (q = 0; q < 3; q++) {
    dir[q] = d[q] * cos(el * G3_PI / 180) * cos(az * G3_PI / 180) + r[q] * cos(el * G3_PI / 180) * sin(az * G3_PI / 180) +
             u[q] * sin(el * G3_PI / 180);
    gui_axis_lim(ax, q, lim[q]);
    c3[q] = (lim[q][0] + lim[q][1]) / 2;
    p[q] = dir[q];
  }
  for (q = 0; q < 3; q++) {
    double span = lim[q][1] - lim[q][0];
    p[q] = local ? c3[q] + dir[q] * 1.5 * span : dir[q] * span;
  }
  gui_put(l, "Position", gui_vecv(3, p));
  g3a_str(l, "Style", local ? "local" : "infinite");
}

OCB(camlight) {
  int k = 0, local = 1, nn;
  gui_obj *ax, *l;
  double az = 30, el = 30;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  nn = nin - k;
  if (nn >= 1 && in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    if (gui_ieq(s, "left")) az = -30;
    else if (gui_ieq(s, "right")) az = 30;
    else if (gui_ieq(s, "headlight")) az = el = 0;
    else if (gui_ieq(s, "infinite")) local = 0;
    free(s);
    if (nn >= 2 && in[k + 1]->cls == OC_CHAR) {
      char *s2 = oc_to_cstr(in[k + 1]);
      local = !gui_ieq(s2, "infinite");
      free(s2);
    }
  } else if (nn >= 2 && in[k]->cls != OC_CHAR) {
    az = in[k]->re[0];
    el = in[k + 1]->re[0];
    if (nn >= 3 && in[k + 2]->cls == OC_CHAR) {
      char *s2 = oc_to_cstr(in[k + 2]);
      local = !gui_ieq(s2, "infinite");
      free(s2);
    }
  }
  l = gui_new(GT_LIGHT, ax);
  g3a_light_at(ax, l, az, el, local);
  if (nout > 0) out[0] = oc_scalar(l->h);
}

OCB(lightangle) {
  int k = 0;
  gui_obj *ax, *l = NULL;
  double az, el;
  OC_BI_PROLOGUE;
  if (nin >= 3) {
    gui_obj *o = gui_from_handle(in[0]->re[0]);
    if (o && o->type == GT_LIGHT) {
      l = o;
      k = 1;
    } else if (o && o->type == GT_AXES)
      k = 1;
  }
  ax = l ? l->parent : (k == 1 ? gui_from_handle(in[0]->re[0]) : gui_current_axes(1));
  if (nin - k < 2) oc_error("Invalid call to lightangle");
  az = in[k]->re[0];
  el = in[k + 1]->re[0];
  if (!l) l = gui_new(GT_LIGHT, ax);
  g3a_light_at(ax, l, az, el, 0);
  if (nout > 0) out[0] = oc_scalar(l->h);
}

OCB(lighting) {
  int k = 0, n = 0, i;
  gui_obj *ax, *list[4096];
  char *mode;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (nin - k != 1) oc_error("Invalid call to lighting");
  if (in[k]->cls != OC_CHAR) oc_error("lighting: MODE must be a string");
  mode = oc_to_cstr(in[k]);
  if (!(gui_ieq(mode, "flat") || gui_ieq(mode, "gouraud") || gui_ieq(mode, "none") || gui_ieq(mode, "phong"))) {
    char m[64];
    snprintf(m, sizeof m, "%s", mode);
    free(mode);
    oc_error("lighting: Invalid MODE \"%s\"", m);
  }
  if (gui_ieq(mode, "phong")) strcpy(mode, "gouraud");
  g3a_collect(ax, 3, list, &n, 4096);
  for (i = 0; i < n; i++) {
    gui_obj *o = list[i];
    double fc[3], bg[3] = {1, 1, 1};
    int is_mesh = gui_is(o, "FaceColor", "none");
    if (gui_color(ax, "Color", bg) && gui_color(o, "FaceColor", fc) && fc[0] == bg[0] && fc[1] == bg[1] && fc[2] == bg[2])
      is_mesh = 1;
    if (is_mesh) {
      g3a_str(o, "EdgeLighting", mode);
      g3a_str(o, "FaceLighting", "none");
    } else {
      g3a_str(o, "FaceLighting", mode);
      g3a_str(o, "EdgeLighting", "none");
    }
  }
  free(mode);
  gui_dirty(ax);
}

OCB(shading) {
  int k = 0, n = 0, i;
  gui_obj *ax, *list[4096];
  char *mode;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (nin - k != 1) oc_error("Invalid call to shading");
  if (in[k]->cls != OC_CHAR) oc_error("shading: MODE must be a valid string");
  mode = oc_to_cstr(in[k]);
  if (!(gui_ieq(mode, "flat") || gui_ieq(mode, "interp") || gui_ieq(mode, "faceted"))) {
    char m[64];
    snprintf(m, sizeof m, "%s", mode);
    free(mode);
    oc_error("shading: Invalid MODE \"%s\"", m);
  }
  g3a_collect(ax, 3, list, &n, 4096);
  for (i = 0; i < n; i++) {
    gui_obj *o = list[i];
    double fc[3], bg[3] = {1, 1, 1};
    int is_mesh = gui_is(o, "FaceColor", "none");
    OV *ec;
    if (gui_color(ax, "Color", bg) && gui_color(o, "FaceColor", fc) && fc[0] == bg[0] && fc[1] == bg[1] && fc[2] == bg[2])
      is_mesh = 1;
    if (gui_ieq(mode, "faceted")) {
      ec = gui_rgbv(0, 0, 0);
      if (!is_mesh) g3a_str(o, "FaceColor", "flat");
      gui_set(o, "EdgeColor", ec);
      oc_unref(ec);
    } else {
      if (!is_mesh) {
        g3a_str(o, "FaceColor", mode);
        g3a_str(o, "EdgeColor", "none");
      } else
        g3a_str(o, "EdgeColor", mode);
    }
  }
  free(mode);
  gui_dirty(ax);
}

OCB(material) {
  int k = 0, n = 0, i;
  gui_obj *ax = NULL, *list[4096];
  double as = 0.3, ds = 0.6, ss = 0.9, se = 10, scr = 1;
  int has_se = 1, has_scr = 1;
  OC_BI_PROLOGUE;
  if (nin >= 2) {
    gui_obj *o = gui_from_handle(in[0]->re[0]);
    if (o) {
      ax = o;
      k = 1;
    }
  }
  if (nin - k != 1) oc_error("Invalid call to material");
  if (in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    if (gui_ieq(s, "shiny")) {
      as = .3; ds = .6; ss = .9; se = 20; scr = 1;
    } else if (gui_ieq(s, "dull")) {
      as = .3; ds = .8; ss = 0; se = 10; scr = 1;
    } else if (gui_ieq(s, "metal")) {
      as = .3; ds = .3; ss = 1; se = 25; scr = .5;
    } else if (gui_ieq(s, "default")) {
      as = .3; ds = .6; ss = .9; se = 10; scr = 1;
    } else {
      char m[64];
      snprintf(m, sizeof m, "%s", s);
      free(s);
      oc_error("material: unknown material type '%s'", m);
    }
    free(s);
  } else {
    OV *v = in[k];
    if (oc_numel(v) < 3 || oc_numel(v) > 5) oc_error("material: incorrect number of elements in material vector");
    as = v->re[0];
    ds = v->re[1];
    ss = v->re[2];
    has_se = oc_numel(v) >= 4;
    has_scr = oc_numel(v) == 5;
    if (has_se) se = v->re[3];
    if (has_scr) scr = v->re[4];
  }
  if (!ax || ax->type != GT_AXES) ax = ax && ax->type != GT_AXES ? ax : gui_current_axes(1);
  if (ax->type == GT_AXES) g3a_collect(ax, 3, list, &n, 4096);
  else {
    list[0] = ax;
    n = 1;
  }
  for (i = 0; i < n; i++) {
    gui_put(list[i], "AmbientStrength", oc_scalar(as));
    gui_put(list[i], "DiffuseStrength", oc_scalar(ds));
    gui_put(list[i], "SpecularStrength", oc_scalar(ss));
    if (has_se) gui_put(list[i], "SpecularExponent", oc_scalar(se));
    if (has_se && has_scr) gui_put(list[i], "SpecularColorReflectance", oc_scalar(scr));
  }
  gui_dirty(ax);
}

/* ================================================================== caxis / clim / zlim / z ticks */

static void g3a_caxis(int nin, OV **in, int nout, OV **out, const char *fname) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  (void)fname;
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "auto")) g3a_str(ax, "CLimMode", "auto");
      else if (gui_ieq(s, "manual")) {
        double cl[2];
        gui_clim(ax, cl);
        gui_put(ax, "CLim", gui_vecv(2, cl));
        g3a_str(ax, "CLimMode", "manual");
      } else if (gui_ieq(s, "mode")) {
        free(s);
        out[0] = oc_ref(gui_get(ax, "CLimMode"));
        return;
      }
      free(s);
    } else {
      OV *v = in[k];
      if (!oc_hasdata_cls(v->cls) || oc_numel(v) != 2) oc_error("%s: LIMITS must be a 2-element vector", fname);
      if (!(v->re[1] > v->re[0])) oc_error("%s: LIMITS(1) must be less than LIMITS(2)", fname);
      gui_put(ax, "CLim", gui_vecv(2, v->re));
      g3a_str(ax, "CLimMode", "manual");
    }
    gui_dirty(ax);
    if (nout == 0) return;
  }
  {
    double cl[2];
    gui_clim(ax, cl);
    out[0] = gui_vecv(2, cl);
  }
}

OCB(caxis) { OC_BI_PROLOGUE; g3a_caxis(nin, in, nout, out, "caxis"); }
OCB(clim) { OC_BI_PROLOGUE; g3a_caxis(nin, in, nout, out, "clim"); }

static void g3a_zlim(int nin, OV **in, int nout, OV **out) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "auto")) g3a_str(ax, "ZLimMode", "auto");
      else if (gui_ieq(s, "manual")) {
        double l[2];
        gui_axis_lim(ax, 2, l);
        gui_put(ax, "ZLim", gui_vecv(2, l));
        g3a_str(ax, "ZLimMode", "manual");
      } else if (gui_ieq(s, "mode")) {
        free(s);
        out[0] = oc_ref(gui_get(ax, "ZLimMode"));
        return;
      }
      free(s);
    } else {
      OV *v = in[k];
      if (!oc_hasdata_cls(v->cls) || oc_numel(v) != 2) oc_error("zlim: LIMITS must be a 2-element vector");
      if (isfinite(v->re[0]) && isfinite(v->re[1]) && !(v->re[1] > v->re[0])) oc_error("zlim: axis limits must be increasing");
      gui_put(ax, "ZLim", gui_vecv(2, v->re));
      g3a_str(ax, "ZLimMode", "manual");
    }
    gui_dirty(ax);
    if (nout == 0) return;
  }
  {
    double l[2];
    gui_axis_lim(ax, 2, l);
    out[0] = gui_vecv(2, l);
  }
}

OCB(zlim) { OC_BI_PROLOGUE; g3a_zlim(nin, in, nout, out); }

static void g3a_ztick(int nin, OV **in, int nout, OV **out, int labels) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  const char *p = labels ? "ZTickLabel" : "ZTick";
  if (k < nin) {
    gui_set(ax, p, in[k]);
    g3a_str(ax, labels ? "ZTickLabelMode" : "ZTickMode", "manual");
    gui_dirty(ax);
    if (nout == 0) return;
  }
  if (!labels && !gui_is(ax, "ZTickMode", "manual")) {
    double l[2], t[64], st;
    int n;
    gui_axis_lim(ax, 2, l);
    gui_nice_ticks(l[0], l[1], 5, t, &n, &st);
    out[0] = gui_vecv(n, t);
    return;
  }
  out[0] = oc_ref(gui_get(ax, p));
}
OCB(zticks) { OC_BI_PROLOGUE; g3a_ztick(nin, in, nout, out, 0); }
OCB(zticklabels) { OC_BI_PROLOGUE; g3a_ztick(nin, in, nout, out, 1); }

/* ================================================================== colorbar */

static gui_obj *g3a_find_colorbar(gui_obj *hax) {
  gui_obj *f = gui_figure_of(hax->parent ? hax->parent : hax);
  int i;
  for (i = 0; i < gui_nall; i++) {
    gui_obj *c = gui_all[i];
    if (c->alive && c->type == GT_AXES && gui_is(c, "__colorbar__", "on")) {
      OV *h = gui_get(c, "__axes_handle__");
      if (h && oc_numel(h) == 1 && h->re[0] == hax->h) return c;
    }
  }
  (void)f;
  return NULL;
}

/* keep the colour strip in step with the parent's CLim and the figure's colormap */
static void g3a_colorbar_refresh(gui_obj *cb) {
  OV *h = gui_get(cb, "__axes_handle__");
  gui_obj *hax = h && oc_numel(h) == 1 ? gui_from_handle(h->re[0]) : NULL, *fig = gui_figure_of(cb), *im = NULL;
  OV *cm;
  double cl[2], cdiff, v[2];
  oc_idx clen, i;
  int vertical = !gui_is(cb, "__vertical__", "off");
  if (!hax || !hax->alive) return;
  cm = fig ? gui_get(fig, "Colormap") : NULL;
  clen = cm && cm->c == 3 && cm->r > 0 ? cm->r : 64;
  gui_clim(hax, cl);
  for (i = 0; i < cb->nkids; i++)
    if (cb->kids[i]->alive && cb->kids[i]->type == GT_IMAGE) im = cb->kids[i];
  cdiff = (cl[1] - cl[0]) / (double)clen / 2;
  if (im) {
    OV *cd = oc_alloc(OC_DOUBLE, vertical ? clen : 1, vertical ? 1 : clen);
    double two[2] = {0, 1};
    for (i = 0; i < clen; i++) cd->re[i] = (double)(i + 1);
    v[0] = cl[0] + cdiff;
    v[1] = cl[1] - cdiff;
    gui_put(im, "CData", cd);
    if (vertical) {
      gui_put(im, "XData", gui_vecv(2, two));
      gui_put(im, "YData", gui_vecv(2, v));
    } else {
      gui_put(im, "XData", gui_vecv(2, v));
      gui_put(im, "YData", gui_vecv(2, two));
    }
  }
  if (!gui_is(cb, "LimitsMode", "manual")) {
    gui_put(cb, vertical ? "YLim" : "XLim", gui_vecv(2, cl));
    gui_put(cb, vertical ? "YLimMode" : "XLimMode", oc_str("manual"));
  }
}

static void gui_paint_colorbar(gui_obj *cb, gcv *cv) {
  g3a_colorbar_refresh(cb);
  gui_paint_axes(cb, cv);
}

static void g3a_colorbar_restore(gui_obj *cb) {
  OV *h = gui_get(cb, "__axes_handle__"), *op = gui_get(cb, "__orig_position__");
  gui_obj *hax = h && oc_numel(h) == 1 ? gui_from_handle(h->re[0]) : NULL;
  if (hax && hax->alive && op) gui_put(hax, "Position", oc_ref(op));
}

OCB(colorbar) {
  int k = 0, i, del = 0;
  gui_obj *hax = NULL, *cb = NULL, *parent;
  char loc[32] = "";
  OC_BI_PROLOGUE;
  if (k < nin && in[k]->cls != OC_CHAR && oc_hasdata_cls(in[k]->cls) && oc_numel(in[k]) == 1) {
    gui_obj *o = gui_from_handle(in[k]->re[0]);
    if (o && o->type == GT_AXES) {
      if (gui_is(o, "__colorbar__", "on")) cb = o;
      else hax = o;
      k++;
    }
  }
  {
    int j, np = 0;
    OV *pairs[32];
    for (j = k; j < nin; j++) {
      char *s;
      if (in[j]->cls != OC_CHAR) oc_error("colorbar: expected string argument at position %d", j + 1);
      s = oc_to_cstr(in[j]);
      if (gui_ieq(s, "north") || gui_ieq(s, "south") || gui_ieq(s, "east") || gui_ieq(s, "west") ||
          gui_ieq(s, "northoutside") || gui_ieq(s, "southoutside") || gui_ieq(s, "eastoutside") ||
          gui_ieq(s, "westoutside")) {
        if (j != 0 && j != k) oc_error("colorbar: LOC specification must occur as first argument");
        snprintf(loc, sizeof loc, "%s", s);
        for (i = 0; loc[i]; i++) loc[i] = (char)tolower((unsigned char)loc[i]);
      } else if (gui_ieq(s, "location")) {
        char *v;
        if (j + 1 >= nin) oc_error("colorbar: missing value after \"location\"");
        v = oc_to_cstr(in[++j]);
        snprintf(loc, sizeof loc, "%s", v);
        for (i = 0; loc[i]; i++) loc[i] = (char)tolower((unsigned char)loc[i]);
        free(v);
      } else if (gui_ieq(s, "delete") || gui_ieq(s, "hide") || gui_ieq(s, "off")) {
        del = 1;
      } else if (gui_ieq(s, "peer")) {
        if (j + 1 >= nin) oc_error("colorbar: missing axes handle after \"peer\"");
        hax = gui_from_ov(in[++j], "colorbar", 0);
      } else {
        if (j + 1 >= nin) oc_error("colorbar: PROP/VAL inputs must occur in pairs");
        if (np + 2 <= 32) {
          pairs[np++] = in[j];
          pairs[np++] = in[j + 1];
        }
        j++;
      }
      free(s);
    }
    if (!hax && !cb) hax = gui_current_axes(1);
    if (cb && !hax) {
      OV *h = gui_get(cb, "__axes_handle__");
      hax = h ? gui_from_handle(h->re[0]) : NULL;
    }
    if (!cb && hax) cb = g3a_find_colorbar(hax);
    if (del) {
      if (cb) {
        g3a_colorbar_restore(cb);
        gui_delete(cb);
      }
      if (nout > 0) out[0] = oc_empty();
      return;
    }
    if (!loc[0]) {
      OV *l0 = cb ? gui_get(cb, "Location") : NULL;
      if (l0 && l0->cls == OC_CHAR) {
        char *t = oc_to_cstr(l0);
        snprintf(loc, sizeof loc, "%s", t);
        free(t);
      } else
        strcpy(loc, "eastoutside");
    }
    if (!(strcmp(loc, "eastoutside") == 0 || strcmp(loc, "east") == 0 || strcmp(loc, "westoutside") == 0 ||
          strcmp(loc, "west") == 0 || strcmp(loc, "northoutside") == 0 || strcmp(loc, "north") == 0 ||
          strcmp(loc, "southoutside") == 0 || strcmp(loc, "south") == 0 || strcmp(loc, "manual") == 0))
      oc_error("colorbar: unrecognized colorbar location '%s'", loc);
    /* geometry (calc_cbar_position) */
    {
      double axpos[4], sz[2], origin[2], cbpos[4];
      int vertical, mirror = 1, haspos = 0;
      parent = hax->parent;
      if (cb) {
        OV *op = gui_get(cb, "__orig_position__");
        if (op) gui_put(hax, "Position", oc_ref(op));
      }
      gui_vec(hax, "Position", axpos, 4);
      for (j = 0; j + 1 < np; j += 2) {
        char *s = oc_to_cstr(pairs[j]);
        if (gui_ieq(s, "position") && oc_numel(pairs[j + 1]) == 4) {
          haspos = 1;
          memcpy(cbpos, pairs[j + 1]->re, sizeof cbpos);
          strcpy(loc, "manual");
        }
        free(s);
      }
      if (!cb) gui_put(hax, "__cb_saved_position__", oc_empty());
      {
        double orig[4];
        memcpy(orig, axpos, sizeof orig);
        sz[0] = axpos[2];
        sz[1] = axpos[3];
        vertical = 1;
        if (!haspos) {
          if (!strcmp(loc, "northoutside")) {
            origin[0] = axpos[0];
            origin[1] = axpos[1] + 0.9 * sz[1];
            sz[1] *= 0.06;
            axpos[3] *= 0.8;
            mirror = 1;
            vertical = 0;
          } else if (!strcmp(loc, "north")) {
            origin[0] = axpos[0] + 0.05 * sz[0];
            origin[1] = axpos[1] + 0.9 * sz[1];
            sz[0] *= 0.9;
            sz[1] *= 0.06 * 0.9;
            mirror = 0;
            vertical = 0;
          } else if (!strcmp(loc, "southoutside")) {
            origin[0] = axpos[0];
            origin[1] = axpos[1];
            sz[1] *= 0.06;
            axpos[1] += axpos[3] * 0.2;
            axpos[3] *= 0.8;
            mirror = 0;
            vertical = 0;
          } else if (!strcmp(loc, "south")) {
            origin[0] = axpos[0] + 0.05 * sz[0];
            origin[1] = axpos[1] + 0.05 * sz[1];
            sz[0] *= 0.9;
            sz[1] *= 0.06 * 0.9;
            mirror = 1;
            vertical = 0;
          } else if (!strcmp(loc, "east")) {
            origin[0] = axpos[0] + 0.9 * sz[0];
            origin[1] = axpos[1] + 0.05 * sz[1];
            sz[0] *= 0.06 * 0.9;
            sz[1] *= 0.9;
            mirror = 0;
            vertical = 1;
          } else if (!strcmp(loc, "westoutside")) {
            origin[0] = axpos[0];
            origin[1] = axpos[1];
            sz[0] *= 0.06;
            axpos[0] += axpos[2] * 0.2;
            axpos[2] *= 0.8;
            mirror = 0;
            vertical = 1;
          } else if (!strcmp(loc, "west")) {
            origin[0] = axpos[0] + 0.05 * sz[0];
            origin[1] = axpos[1] + 0.05 * sz[1];
            sz[0] *= 0.06 * 0.9;
            sz[1] *= 0.9;
            mirror = 1;
            vertical = 1;
          } else { /* eastoutside */
            origin[0] = axpos[0] + 0.9 * sz[0];
            origin[1] = axpos[1];
            sz[0] *= 0.06;
            axpos[2] *= 0.8;
            mirror = 1;
            vertical = 1;
          }
          cbpos[0] = origin[0];
          cbpos[1] = origin[1];
          cbpos[2] = sz[0];
          cbpos[3] = sz[1];
        }
        if (!cb) {
          cb = gui_new_axes(parent);
          gui_put(cb, "__colorbar__", oc_str("on"));
          gui_put(cb, "__axes_handle__", oc_scalar(hax->h));
          gui_put(cb, "__orig_position__", gui_vecv(4, orig));
          {
            gui_obj *f = gui_figure_of(parent);
            if (f) gui_put(f, "CurrentAxes", oc_scalar(hax->h));
          }
          {
            gui_obj *im = gui_new(GT_IMAGE, cb);
            gui_put(im, "CDataMapping", oc_str("direct"));
          }
        }
        {
          char u[32];
          gui_strp(hax, "Units", u, sizeof u);
          g3a_str(cb, "Units", u);
        }
        if (!haspos) gui_put(hax, "Position", gui_vecv(4, axpos));
        gui_put(hax, "__posset__", oc_str("on"));
        gui_put(cb, "Position", gui_vecv(4, cbpos));
        gui_put(cb, "__posset__", oc_str("on"));
        gui_put(cb, "Tag", oc_str("colorbar"));
        gui_put(cb, "Location", oc_str(loc));
        gui_put(cb, "__vertical__", oc_str(vertical ? "on" : "off"));
        gui_put(cb, "Box", oc_str("on"));
        gui_put(cb, "Layer", oc_str("top"));
        if (vertical) {
          double xl[2] = {-0.5, 1.5};
          gui_put(cb, "XTick", oc_empty());
          gui_put(cb, "XTickMode", oc_str("manual"));
          gui_put(cb, "XLim", gui_vecv(2, xl));
          gui_put(cb, "XLimMode", oc_str("manual"));
          gui_put(cb, "YAxisLocation", oc_str(mirror ? "right" : "left"));
        } else {
          double yl[2] = {-0.5, 1.5};
          gui_put(cb, "YTick", oc_empty());
          gui_put(cb, "YTickMode", oc_str("manual"));
          gui_put(cb, "YLim", gui_vecv(2, yl));
          gui_put(cb, "YLimMode", oc_str("manual"));
          gui_put(cb, "XAxisLocation", oc_str(mirror ? "top" : "bottom"));
        }
        gui_put(cb, "ColorOrderIndex", oc_scalar(1));
        g3a_colorbar_refresh(cb);
        if (np) gui_set_pairs_no_parent(cb, np, pairs, "colorbar");
      }
    }
  }
  gui_dirty(cb);
  if (nout > 0) out[0] = oc_scalar(cb->h);
}

/* ================================================================== xline / yline */

/* push an xline/yline group's Value, Color, LineStyle and LineWidth into its line child */
static void gui_constline_sync(gui_obj *gp) {
  int yl = gui_is(gp, "__constline__", "y"), i;
  double v = gui_num(gp, "Value", 0), l[2];
  for (i = 0; i < gp->nkids; i++) {
    gui_obj *ln = gp->kids[i];
    OV *c;
    if (!ln->alive || ln->type != GT_LINE) continue;
    gui_axis_lim(gp->parent, yl ? 0 : 1, l);
    if (yl) {
      double yd[2];
      yd[0] = yd[1] = v;
      gui_put(ln, "XData", gui_vecv(2, l));
      gui_put(ln, "YData", gui_vecv(2, yd));
    } else {
      double xd[2];
      xd[0] = xd[1] = v;
      gui_put(ln, "XData", gui_vecv(2, xd));
      gui_put(ln, "YData", gui_vecv(2, l));
    }
    if ((c = gui_get(gp, "Color")) != NULL) gui_put(ln, "Color", oc_ref(c));
    if ((c = gui_get(gp, "LineStyle")) != NULL) gui_put(ln, "LineStyle", oc_ref(c));
    if ((c = gui_get(gp, "LineWidth")) != NULL) gui_put(ln, "LineWidth", oc_ref(c));
    gui_dirty(ln);
  }
}

static void g3a_constline(int nin, OV **in, int nout, OV **out, int yline) {
  int k = 0, i, n, hold;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  OV *v;
  OV *hs;
  char spec[32] = "", label[256] = "";
  const char *fname = yline ? "yline" : "xline";
  if (k >= nin) oc_error("Invalid call to %s", fname);
  if (in[k]->cls == OC_CHAR || !oc_hasdata_cls(in[k]->cls) || in[k]->cplx)
    oc_error("%s: %s must be a real numeric scalar or vector", fname, yline ? "Y" : "X");
  if (!(in[k]->r == 1 || in[k]->c == 1) && !oc_isempty(in[k]))
    oc_error("%s: %s must be a scalar or vector, not a matrix", fname, yline ? "Y" : "X");
  v = in[k];
  k++;
  if (oc_isempty(v)) {
    if (nout > 0) out[0] = oc_alloc(OC_DOUBLE, 0, 1);
    return;
  }
  n = (int)oc_numel(v);
  hold = g3a_ishold(ax);
  (void)hold;
  if (k < nin && in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    char ls[4];
    int mk, hc;
    double rgb[3];
    if (gui_linespec(s, ls, &mk, rgb, &hc)) {
      snprintf(spec, sizeof spec, "%s", s);
      k++;
    }
    free(s);
  }
    /* the line spans the axes: the painter uses the current limits (Octave uses +-Inf style constant lines) */
  if (k < nin && in[k]->cls == OC_CHAR && ((nin - k) & 1)) { /* positional label */
    char *s = oc_to_cstr(in[k]);
    snprintf(label, sizeof label, "%s", s);
    free(s);
    k++;
  }
  hs = oc_alloc(OC_DOUBLE, n, 1);
  for (i = 0; i < n; i++) {
    double xd[2], yd[2], rgb[3] = {0, 0, 0};
    gui_obj *gp, *ln;
    char ls[4] = "-";
    int mk = 0, hc = 0;
    if (!isfinite(v->re[i])) continue;
    gp = gui_new(GT_HGGROUP, ax);
    gui_put(gp, "Value", oc_scalar(v->re[i]));
    gui_put(gp, "Label", oc_str(label));
    gui_put(gp, "LabelHorizontalAlignment", oc_str(yline ? "right" : "right"));
    gui_put(gp, "LabelVerticalAlignment", oc_str("top"));
    if (spec[0]) gui_linespec(spec, ls, &mk, rgb, &hc);
    if (!ls[0]) snprintf(ls, sizeof ls, "-");
    gui_put(gp, "LineStyle", oc_str(ls));
    gui_put(gp, "LineWidth", oc_scalar(0.5));
    gui_put(gp, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    gui_put(gp, "__constline__", oc_str(yline ? "y" : "x"));
    ln = gui_new(GT_LINE, gp);
    gui_axis_lim(ax, yline ? 0 : 1, xd);
    if (yline) {
      yd[0] = yd[1] = v->re[i];
      gui_put(ln, "XData", gui_vecv(2, xd));
      gui_put(ln, "YData", gui_vecv(2, yd));
    } else {
      yd[0] = xd[0];
      yd[1] = xd[1];
      xd[0] = xd[1] = v->re[i];
      gui_put(ln, "XData", gui_vecv(2, xd));
      gui_put(ln, "YData", gui_vecv(2, yd));
    }
    gui_put(ln, "__constline__", oc_str(yline ? "y" : "x"));
    gui_constline_sync(gp);
    hs->re[i] = gp->h;
  }
  if (hs->re[0] > 0) gui_set_pairs_no_parent(gui_from_handle(hs->re[0]), nin - k, in + k, fname);
  gui_dirty(ax);
  if (nout > 0) out[0] = hs;
  else oc_unref(hs);
}
OCB(xline) { OC_BI_PROLOGUE; g3a_constline(nin, in, nout, out, 0); }
OCB(yline) { OC_BI_PROLOGUE; g3a_constline(nin, in, nout, out, 1); }
