/*
 * gui_contour.c - contourc (the contour matrix, ordered exactly like Octave's __contourc__),
 * and the contour / contourf / contour3 / clabel objects built from it (an hggroup holding
 * one patch per contour line, or per filled region, plus text labels).
 */

/* ================================================================== contour tracing */

typedef struct {
  double *v;
  size_t n, cap;
} cc_buf;

static void cc_push(cc_buf *b, double x, double y) {
  if (b->n + 2 > b->cap) {
    b->cap = b->cap ? b->cap * 2 : 256;
    b->v = (double *)oc_realloc(b->v, sizeof(double) * b->cap);
  }
  b->v[b->n++] = x;
  b->v[b->n++] = y;
}

typedef struct {
  const double *Z; /* column-major nr x nc */
  int nr, nc;
  const double *X, *Y; /* vectors (nc / nr) or full matrices */
  int xmat, ymat;
} cc_grid;

static double cc_X(const cc_grid *g, int r, int c) { return g->xmat ? g->X[(size_t)c * (size_t)g->nr + (size_t)r] : g->X[c]; }
static double cc_Y(const cc_grid *g, int r, int c) { return g->ymat ? g->Y[(size_t)c * (size_t)g->nr + (size_t)r] : g->Y[r]; }
static double cc_Z(const cc_grid *g, int r, int c) { return g->Z[(size_t)c * (size_t)g->nr + (size_t)r]; }

/* edges of cell (r,c): 0 bottom, 1 right, 2 top, 3 left; nodes are (row, col) */
static void cc_edge_nodes(int r, int c, int e, int *r0, int *c0, int *r1, int *c1) {
  switch (e) {
  case 0: *r0 = r; *c0 = c; *r1 = r; *c1 = c + 1; break;
  case 1: *r0 = r; *c0 = c + 1; *r1 = r + 1; *c1 = c + 1; break;
  case 2: *r0 = r + 1; *c0 = c; *r1 = r + 1; *c1 = c + 1; break;
  default: *r0 = r; *c0 = c; *r1 = r + 1; *c1 = c; break;
  }
}

static int cc_cross(const cc_grid *g, int r, int c, int e, double lvl) {
  int r0, c0, r1, c1;
  double za, zb;
  cc_edge_nodes(r, c, e, &r0, &c0, &r1, &c1);
  za = cc_Z(g, r0, c0);
  zb = cc_Z(g, r1, c1);
  if (isnan(za) || isnan(zb)) return 0;
  return (za < lvl) != (zb < lvl);
}

static void cc_point(const cc_grid *g, int r, int c, int e, double lvl, double *x, double *y) {
  int r0, c0, r1, c1;
  double za, zb, t;
  cc_edge_nodes(r, c, e, &r0, &c0, &r1, &c1);
  za = cc_Z(g, r0, c0);
  zb = cc_Z(g, r1, c1);
  if (isinf(za) && !isinf(zb)) t = 1;
  else if (isinf(zb) && !isinf(za)) t = 0;
  else t = (lvl - za) / (zb - za);
  *x = cc_X(g, r0, c0) + t * (cc_X(g, r1, c1) - cc_X(g, r0, c0));
  *y = cc_Y(g, r0, c0) + t * (cc_Y(g, r1, c1) - cc_Y(g, r0, c0));
}

/* identifier of the edge shared by neighbouring cells: horizontal edges first, then vertical ones */
static size_t cc_edge_id(const cc_grid *g, int r, int c, int e) {
  size_t nh = (size_t)g->nr * (size_t)(g->nc - 1);
  switch (e) {
  case 0: return (size_t)r * (size_t)(g->nc - 1) + (size_t)c;
  case 2: return (size_t)(r + 1) * (size_t)(g->nc - 1) + (size_t)c;
  case 3: return nh + (size_t)r * (size_t)g->nc + (size_t)c;
  default: return nh + (size_t)r * (size_t)g->nc + (size_t)(c + 1);
  }
}

static int cc_exit_edge(const cc_grid *g, int r, int c, double lvl, int ein) {
  int es[4], n = 0, e;
  for (e = 0; e < 4; e++)
    if (cc_cross(g, r, c, e, lvl)) es[n++] = e;
  if (n == 2) return es[0] == ein ? es[1] : es[0];
  if (n == 4) { /* saddle: Octave pairs bottom/right and top/left */
    switch (ein) {
    case 0: return 1;
    case 1: return 0;
    case 2: return 3;
    default: return 2;
    }
  }
  return -1;
}

static void cc_neighbor(int r, int c, int e, int *nr, int *nc, int *ne) {
  switch (e) {
  case 0: *nr = r - 1; *nc = c; *ne = 2; break;
  case 1: *nr = r; *nc = c + 1; *ne = 3; break;
  case 2: *nr = r + 1; *nc = c; *ne = 0; break;
  default: *nr = r; *nc = c - 1; *ne = 1; break;
  }
}

/* follow a contour that enters cell (r,c) through edge ein; appends header + points to out */
static void cc_trace(const cc_grid *g, double lvl, int r, int c, int ein, uint8_t *seen, cc_buf *out) {
  size_t hdr = out->n, npts = 0;
  int sr = r, sc = c, se = ein;
  double x, y;
  cc_push(out, lvl, 0);
  cc_point(g, r, c, ein, lvl, &x, &y);
  cc_push(out, x, y);
  npts++;
  seen[cc_edge_id(g, r, c, ein)] = 1;
  for (;;) {
    int e = cc_exit_edge(g, r, c, lvl, ein), nr, nc, ne;
    if (e < 0) break;
    cc_point(g, r, c, e, lvl, &x, &y);
    cc_push(out, x, y);
    npts++;
    seen[cc_edge_id(g, r, c, e)] = 1;
    cc_neighbor(r, c, e, &nr, &nc, &ne);
    if (nr < 0 || nr >= g->nr - 1 || nc < 0 || nc >= g->nc - 1) break;
    if (cc_edge_id(g, nr, nc, ne) == cc_edge_id(g, sr, sc, se)) break;
    r = nr;
    c = nc;
    ein = ne;
  }
  if (npts < 2) { /* drop degenerate one-point contours */
    out->n = hdr;
    return;
  }
  out->v[hdr + 1] = (double)npts;
}

/* all contours of the grid at the given ascending levels; result is the 2 x N contour matrix (column-major) */
static void cc_contourc(const cc_grid *g, const double *lev, int nl, cc_buf *out) {
  int l, r, c;
  size_t nedges = (size_t)g->nr * (size_t)(g->nc - 1) + (size_t)(g->nr - 1) * (size_t)g->nc;
  uint8_t *seen = (uint8_t *)oc_malloc(nedges ? nedges : 1);
  for (l = 0; l < nl; l++) {
    double lvl = lev[l];
    memset(seen, 0, nedges);
    /* contours that start on the boundary: bottom and top edges by column, then left and right edges by row */
    for (c = 0; c < g->nc - 1; c++) {
      if (!seen[cc_edge_id(g, 0, c, 0)] && cc_cross(g, 0, c, 0, lvl)) cc_trace(g, lvl, 0, c, 0, seen, out);
      if (!seen[cc_edge_id(g, g->nr - 2, c, 2)] && cc_cross(g, g->nr - 2, c, 2, lvl))
        cc_trace(g, lvl, g->nr - 2, c, 2, seen, out);
    }
    for (r = 0; r < g->nr - 1; r++) {
      if (!seen[cc_edge_id(g, r, 0, 3)] && cc_cross(g, r, 0, 3, lvl)) cc_trace(g, lvl, r, 0, 3, seen, out);
      if (!seen[cc_edge_id(g, r, g->nc - 2, 1)] && cc_cross(g, r, g->nc - 2, 1, lvl))
        cc_trace(g, lvl, r, g->nc - 2, 1, seen, out);
    }
    /* closed contours: first unvisited crossing in row-major cell order, entering through the top edge */
    for (r = 0; r < g->nr - 1; r++)
      for (c = 0; c < g->nc - 1; c++) {
        static const int pref[4] = {2, 3, 1, 0};
        int k;
        for (k = 0; k < 4; k++) {
          int e = pref[k];
          if (cc_cross(g, r, c, e, lvl) && !seen[cc_edge_id(g, r, c, e)]) {
            cc_trace(g, lvl, r, c, e, seen, out);
            break;
          }
        }
      }
  }
  free(seen);
}

static int cc_cmp_dbl(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y ? 1 : 0;
}

/* sorted unique copy of a level vector */
static int cc_levels(OV *v, double *out, int cap) {
  int n = 0, i, m = 0;
  oc_idx k;
  for (k = 0; k < oc_numel(v) && n < cap; k++) out[n++] = v->re[k];
  qsort(out, (size_t)n, sizeof(double), cc_cmp_dbl);
  for (i = 0; i < n; i++)
    if (i == 0 || out[i] != out[m - 1]) out[m++] = out[i];
  return m;
}

/* z, x, y -> contour matrix. x/y: vectors or matrices (size of z). */
static OV *cc_matrix(OV *xo, OV *yo, OV *zo, const double *lev, int nl) {
  cc_grid g;
  cc_buf b;
  OV *r;
  g.Z = zo->re;
  g.nr = (int)zo->r;
  g.nc = (int)zo->c;
  g.X = xo->re;
  g.Y = yo->re;
  g.xmat = !(xo->r == 1 || xo->c == 1);
  g.ymat = !(yo->r == 1 || yo->c == 1);
  memset(&b, 0, sizeof b);
  cc_contourc(&g, lev, nl, &b);
  r = oc_alloc(OC_DOUBLE, 2, (oc_idx)(b.n / 2));
  if (b.n) memcpy(r->re, b.v, sizeof(double) * b.n);
  free(b.v);
  return r;
}

/* default x / y for contourc(z...) */
static OV *cc_seq(oc_idx n, int col) {
  OV *v = col ? oc_alloc(OC_DOUBLE, n, 1) : oc_alloc(OC_DOUBLE, 1, n);
  oc_idx i;
  for (i = 0; i < n; i++) v->re[i] = (double)(i + 1);
  return v;
}

static void cc_zrange(OV *z, double *lo, double *hi) {
  oc_idx k;
  *lo = INFINITY;
  *hi = -INFINITY;
  for (k = 0; k < oc_numel(z); k++) {
    double v = z->re[k];
    if (!isfinite(v)) continue;
    if (v < *lo) *lo = v;
    if (v > *hi) *hi = v;
  }
}

OCB(contourc) {
  OV *x, *y, *z, *vn = NULL, *c;
  double lev[4096], lo, hi;
  int nl, k;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 4) oc_error("Invalid call to contourc");
  if (nin == 1 || nin == 2) {
    z = g3a_dbl(in[0], "contourc");
    x = cc_seq(z->c, 0);
    y = cc_seq(z->r, 0);
    if (nin == 2) vn = in[1];
  } else {
    x = g3a_dbl(in[0], "contourc");
    y = g3a_dbl(in[1], "contourc");
    z = g3a_dbl(in[2], "contourc");
    if (nin == 4) vn = in[3];
  }
  if (z->r < 2 || z->c < 2) {
    oc_unref(x);
    oc_unref(y);
    oc_unref(z);
    oc_error("contourc: Z data must have at least 2 rows and 2 columns");
  }
  if (!(x->r == 1 || x->c == 1) || !(y->r == 1 || y->c == 1)) {
    if (!(x->r == z->r && x->c == z->c && y->r == z->r && y->c == z->c)) {
      oc_unref(x);
      oc_unref(y);
      oc_unref(z);
      oc_error("contourc: size of X and Y must match Z");
    }
  } else if (oc_numel(x) != z->c || oc_numel(y) != z->r) {
    oc_unref(x);
    oc_unref(y);
    oc_unref(z);
    oc_error("contourc: X and Y vectors must match the size of Z");
  }
  cc_zrange(z, &lo, &hi);
  if (!vn || oc_numel(vn) == 1) {
    int n = vn ? (int)vn->re[0] : 10;
    if (n < 1) n = 1;
    if (n > 4000) n = 4000;
    nl = n;
    for (k = 0; k < n; k++) lev[k] = lo + (hi - lo) * (double)(k + 1) / (double)(n + 1);
  } else
    nl = cc_levels(vn, lev, 4096);
  c = cc_matrix(x, y, z, lev, nl);
  out[0] = c;
  if (nout > 1) out[1] = gui_vecv(nl, lev);
  oc_unref(x);
  oc_unref(y);
  oc_unref(z);
}

/* ================================================================== contour objects */

static double cc_lvl_eps(const double *lev, int n) {
  double tmin = INFINITY;
  int i;
  if (n == 1) return fabs(lev[0]) * sqrt(2.220446049250313e-16) + sqrt(2.220446049250313e-16);
  for (i = 0; i + 1 < n; i++)
    if (fabs(lev[i + 1] - lev[i]) < tmin) tmin = fabs(lev[i + 1] - lev[i]);
  if (!(tmin >= 10 * 2.220446049250313e-16)) return sqrt(2.220446049250313e-16);
  return tmin / 1000.0;
}

static double cc_polyarea(const double *x, const double *y, int n) {
  double a = 0;
  int i;
  for (i = 0; i < n; i++) {
    int j = (i + 1) % n;
    a += x[i] * y[j] - x[j] * y[i];
  }
  return fabs(a) / 2;
}

static int cc_inpoly(double px, double py, const double *x, const double *y, int n) {
  int i, j, in = 0;
  for (i = 0, j = n - 1; i < n; j = i++)
    if (((y[i] > py) != (y[j] > py)) && (px < (x[j] - x[i]) * (py - y[i]) / (y[j] - y[i]) + x[i])) in = !in;
  return in;
}

static gui_obj *cc_patch(gui_obj *hg, const double *x, const double *y, int n, int nan_tail, double zlev, int has_z,
                         double clev) {
  gui_obj *p = gui_new(GT_PATCH, hg);
  OV *xd = oc_alloc(OC_DOUBLE, n + nan_tail, 1), *yd = oc_alloc(OC_DOUBLE, n + nan_tail, 1),
     *vt = oc_alloc(OC_DOUBLE, n + nan_tail, has_z ? 3 : 2), *fc = oc_alloc(OC_DOUBLE, 1, n + nan_tail);
  int i, m = n + nan_tail;
  for (i = 0; i < m; i++) {
    double px = i < n ? x[i] : NAN, py = i < n ? y[i] : NAN;
    xd->re[i] = px;
    yd->re[i] = py;
    vt->re[i] = px;
    vt->re[m + i] = py;
    if (has_z) vt->re[2 * m + i] = i < n ? zlev : NAN;
    fc->re[i] = (double)(i + 1);
  }
  gui_put(p, "XData", xd);
  gui_put(p, "YData", yd);
  if (has_z) {
    OV *zd = oc_alloc(OC_DOUBLE, m, 1);
    for (i = 0; i < m; i++) zd->re[i] = i < n ? zlev : NAN;
    gui_put(p, "ZData", zd);
  }
  gui_put(p, "Vertices", vt);
  gui_put(p, "Faces", fc);
  gui_put(p, "CData", oc_scalar(clev));
  gui_put(p, "FaceColor", oc_str("none"));
  return p;
}

static void cc_text_labels(gui_obj *hg, gui_obj *ax, const double *c, size_t nc, const double *want, int nwant,
                           double spacing, int zmode, double zlev);

static OV *cc_col(OV *m, oc_idx col) { return m; (void)col; }

/* children of the contour group: patches (and text labels) from the stored contour matrix */
static void cc_build_children(gui_obj *hg) {
  gui_obj *ax = hg->parent;
  OV *cm = gui_get(hg, "ContourMatrix"), *lv = gui_get(hg, "LevelList");
  int filled = gui_is(hg, "Fill", "on"), nlev = lv ? (int)oc_numel(lv) : 0, k;
  double zlev = gui_num(hg, "ZLevel", 0), lw = gui_num(hg, "LineWidth", 0.5);
  char zmode[16], ls[8], lc[16];
  const double *c = cm ? cm->re : NULL;
  size_t ncol = cm ? (size_t)cm->c : 0, i;
  OV *lcv = gui_get(hg, "LineColor");
  (void)cc_col;
  gui_strp(hg, "ZLevelMode", zmode, sizeof zmode);
  gui_strp(hg, "LineStyle", ls, sizeof ls);
  lc[0] = 0;
  if (lcv && lcv->cls == OC_CHAR) gui_strp(hg, "LineColor", lc, sizeof lc);
  if (!c) return;
  if (filled) {
    int ncont = 0, cap = 64;
    double *clev = (double *)oc_malloc(sizeof(double) * (size_t)cap), *area = (double *)oc_malloc(sizeof(double) * (size_t)cap);
    int *clen = (int *)oc_malloc(sizeof(int) * (size_t)cap), *cidx = (int *)oc_malloc(sizeof(int) * (size_t)cap);
    int *order, *alive;
    double eps = cc_lvl_eps(lv->re, nlev);
    int ndel = 0, n;
    i = 0;
    while (i + 1 < ncol) {
      int len = (int)c[2 * i + 1];
      if (ncont == cap) {
        cap *= 2;
        clev = (double *)oc_realloc(clev, sizeof(double) * (size_t)cap);
        area = (double *)oc_realloc(area, sizeof(double) * (size_t)cap);
        clen = (int *)oc_realloc(clen, sizeof(int) * (size_t)cap);
        cidx = (int *)oc_realloc(cidx, sizeof(int) * (size_t)cap);
      }
      clev[ncont] = c[2 * i];
      clen[ncont] = len;
      cidx[ncont] = (int)i + 1;
      {
        double *px = (double *)oc_malloc(sizeof(double) * (size_t)len * 2), *py = px + len;
        int q;
        for (q = 0; q < len; q++) {
          px[q] = c[2 * (i + 1 + (size_t)q)];
          py[q] = c[2 * (i + 1 + (size_t)q) + 1];
        }
        area[ncont] = cc_polyarea(px, py, len);
        free(px);
      }
      ncont++;
      i += (size_t)len + 1;
    }
    for (k = 0; k < nlev; k++) {
      int *idx = (int *)oc_malloc(sizeof(int) * (size_t)(ncont ? ncont : 1)), len = 0, j, a;
      uint8_t *mark;
      for (j = 0; j < ncont; j++)
        if (fabs(clev[j] - lv->re[k]) < eps) idx[len++] = j;
      if (len > 1) {
        mark = (uint8_t *)oc_calloc((size_t)len, 1);
        for (a = 0; a < len - 1; a++) {
          int pa = idx[a], b, q;
          double *cx = (double *)oc_malloc(sizeof(double) * (size_t)clen[pa] * 2), *cy = cx + clen[pa];
          for (q = 0; q < clen[pa]; q++) {
            cx[q] = c[2 * ((size_t)cidx[pa] + (size_t)q)];
            cy[q] = c[2 * ((size_t)cidx[pa] + (size_t)q) + 1];
          }
          for (b = a + 1; b < len; b++) {
            double bx = c[2 * (size_t)cidx[idx[b]]], by = c[2 * (size_t)cidx[idx[b]] + 1];
            if (cc_inpoly(bx, by, cx, cy, clen[pa])) mark[b] = (uint8_t)!mark[b];
          }
          free(cx);
        }
        for (a = 0; a < len; a++)
          if (mark[a]) {
            if (k > 0) {
              int tj = -1;
              for (j = 0; j < ncont; j++)
                if (fabs(clev[j] - lv->re[k - 1]) < eps) {
                  tj = j;
                  break;
                }
              clev[idx[a]] = tj >= 0 ? clev[tj] : NAN;
            } else
              clev[idx[a]] = NAN;
          }
        free(mark);
      }
      free(idx);
    }
    /* drop duplicate maximal-area contours (keep the last), draw by decreasing area */
    alive = (int *)oc_malloc(sizeof(int) * (size_t)(ncont ? ncont : 1));
    order = (int *)oc_malloc(sizeof(int) * (size_t)(ncont ? ncont : 1));
    {
      double amax = -1;
      int cnt = 0, j;
      for (j = 0; j < ncont; j++) alive[j] = 1;
      for (j = 0; j < ncont; j++)
        if (area[j] > amax) amax = area[j];
      for (j = 0; j < ncont; j++)
        if (area[j] == amax) cnt++;
      if (cnt > 1) {
        int seen = 0;
        for (j = 0; j < ncont; j++)
          if (area[j] == amax && ++seen < cnt) {
            alive[j] = 0;
            ndel++;
          }
      }
      n = 0;
      for (j = 0; j < ncont; j++)
        if (alive[j]) order[n++] = j;
      /* stable sort ascending by area */
      for (j = 1; j < n; j++) {
        int t = order[j], q = j - 1;
        while (q >= 0 && area[order[q]] > area[t]) {
          order[q + 1] = order[q];
          q--;
        }
        order[q + 1] = t;
      }
    }
    for (k = n - 1; k >= 0; k--) {
      int idx = order[k], len = clen[idx], q;
      double *px = (double *)oc_malloc(sizeof(double) * (size_t)len * 2), *py = px + len;
      gui_obj *p;
      for (q = 0; q < len; q++) {
        px[q] = c[2 * ((size_t)cidx[idx] + (size_t)q)];
        py[q] = c[2 * ((size_t)cidx[idx] + (size_t)q) + 1];
      }
      if (px[0] == px[len - 1] && py[0] == py[len - 1]) len--;
      p = cc_patch(hg, px, py, len, 0, zlev, !gui_ieq(zmode, "none"), clev[idx]);
      if (isnan(clev[idx])) {
        double bg[3] = {1, 1, 1};
        if (ax && gui_color(ax, "Color", bg)) {
        }
        gui_put(p, "FaceColor", gui_rgbv(bg[0], bg[1], bg[2]));
      } else
        gui_put(p, "FaceColor", oc_str("flat"));
      gui_put(p, "EdgeColor", lc[0] && !gui_ieq(lc, "auto") ? oc_str(lc) : oc_str("flat"));
      gui_put(p, "LineStyle", oc_str(ls));
      gui_put(p, "LineWidth", oc_scalar(lw));
      if (lcv && lcv->cls != OC_CHAR && oc_numel(lcv) == 3) gui_put(p, "EdgeColor", oc_ref(lcv));
      free(px);
    }
    free(clev);
    free(area);
    free(clen);
    free(cidx);
    free(order);
    free(alive);
    if (nlev > 0) {
      double cl[2];
      cl[0] = lv->re[0];
      cl[1] = lv->re[nlev - 1];
      if (cl[0] == cl[1]) {
        cl[0] -= 1;
        cl[1] += 1;
      }
      gui_put(ax, "CLim", gui_vecv(2, cl));
    }
  } else {
    i = 0;
    while (i + 1 < ncol) {
      double clevel = c[2 * i];
      int len = (int)c[2 * i + 1], q, closed;
      double *px = (double *)oc_malloc(sizeof(double) * (size_t)len * 2), *py = px + len;
      gui_obj *p;
      for (q = 0; q < len; q++) {
        px[q] = c[2 * (i + 1 + (size_t)q)];
        py[q] = c[2 * (i + 1 + (size_t)q) + 1];
      }
      closed = px[0] == px[len - 1] && py[0] == py[len - 1];
      p = cc_patch(hg, px, py, closed ? len - 1 : len, closed ? 0 : 1, !gui_ieq(zmode, "manual") && !gui_ieq(zmode, "none") ? clevel : zlev,
                   !gui_ieq(zmode, "none"), clevel);
      gui_put(p, "EdgeColor", lcv && lcv->cls != OC_CHAR && oc_numel(lcv) == 3 ? oc_ref(lcv)
                              : lc[0] && !gui_ieq(lc, "auto") ? oc_str(lc) : oc_str("flat"));
      gui_put(p, "LineStyle", oc_str(ls));
      gui_put(p, "LineWidth", oc_scalar(lw));
      free(px);
      i += (size_t)len + 1;
    }
  }
  (void)cc_text_labels;
  if (gui_is(hg, "ShowText", "on")) {
    OV *tl = gui_get(hg, "TextList");
    double sp = gui_num(hg, "LabelSpacing", 144);
    cc_text_labels(hg, ax, c, ncol, tl ? tl->re : NULL, tl ? (int)oc_numel(tl) : 0, sp,
                   gui_ieq(zmode, "manual") ? 2 : gui_ieq(zmode, "auto") ? 1 : 0, zlev);
  }
  gui_dirty(ax);
}

static void cc_delete_children(gui_obj *hg) {
  while (hg->nkids > 0) {
    gui_obj *k = hg->kids[hg->nkids - 1];
    gui_delete(k);
    if (hg->nkids > 0 && hg->kids[hg->nkids - 1] == k) hg->nkids--;
  }
}

/* contour labels, placed like __clabel__ */
static void cc_text_labels(gui_obj *hg, gui_obj *ax, const double *c, size_t ncol, const double *want, int nwant,
                           double spacing, int zmode, double zlev) {
  double lim[4], axpos[4], xs, ys, xmin = INFINITY, xmax = -INFINITY, ymin = INFINITY, ymax = -INFINITY;
  double pxs[4];
  size_t i = 0;
  double xl[2], yl[2];
  gui_obj *parent = hg ? hg : ax;
  gui_axes_limits(ax, xl, yl);
  lim[0] = xl[0];
  lim[1] = xl[1];
  lim[2] = yl[0];
  lim[3] = yl[1];
  gui_rect(ax, &pxs[0], &pxs[1], &pxs[2], &pxs[3]);
  axpos[2] = pxs[2] * 72.0 / 96.0; /* points */
  axpos[3] = pxs[3] * 72.0 / 96.0;
  xs = axpos[2] / (lim[1] - lim[0]);
  ys = axpos[3] / (lim[3] - lim[2]);
  while (i + 1 < ncol) {
    int len = (int)c[2 * i + 1], q;
    for (q = 0; q < len; q++) {
      double x = c[2 * (i + 1 + (size_t)q)], y = c[2 * (i + 1 + (size_t)q) + 1];
      if (x < xmin) xmin = x;
      if (x > xmax) xmax = x;
      if (y < ymin) ymin = y;
      if (y > ymax) ymax = y;
    }
    i += (size_t)len + 1;
  }
  i = 0;
  while (i + 1 < ncol) {
    double clev = c[2 * i];
    int len = (int)c[2 * i + 1], q, ntag, t, skip = 0;
    double td = 0, *cum, pos;
    if (nwant > 0) {
      int w, any = 0;
      for (w = 0; w < nwant; w++)
        if (want[w] == clev) any = 1;
      skip = !any;
    }
    if (skip || len < 2) {
      i += (size_t)len + 1;
      continue;
    }
    cum = (double *)oc_malloc(sizeof(double) * (size_t)len);
    for (q = 0; q + 1 < len; q++) {
      double dx = (c[2 * (i + 2 + (size_t)q)] - c[2 * (i + 1 + (size_t)q)]) * xs,
             dy = (c[2 * (i + 2 + (size_t)q) + 1] - c[2 * (i + 1 + (size_t)q) + 1]) * ys;
      td += hypot(dx, dy);
      cum[q] = td;
    }
    ntag = (int)ceil(td / spacing);
    if (ntag < 1) ntag = 1;
    {
      int closed = c[2 * (i + 1)] == c[2 * (i + (size_t)len)] && c[2 * (i + 1) + 1] == c[2 * (i + (size_t)len) + 1];
      double *poss = (double *)oc_malloc(sizeof(double) * (size_t)ntag);
      if (closed) {
        double sp = td / ntag;
        for (t = 0; t < ntag; t++) poss[t] = sp / 2 + sp * t;
      } else {
        poss[0] = (td - spacing * (ntag - 1)) / 2;
        for (t = 1; t < ntag; t++) poss[t] = poss[0] + spacing * t;
      }
      for (t = 0; t < ntag; t++) {
        int j = -1;
        pos = poss[t];
        for (q = 0; q + 1 < len; q++)
          if (cum[q] > pos) {
            j = q + 1;
            break;
          }
        if (j < 0) j = len - 1;
        {
          /* midpoint of the segment (j, j+1) in 1-based c indices i+j .. i+j+1 */
          size_t a = i + (size_t)j, b = a + 1;
          double tx, ty, trot, ddx, ddy;
          if (b > i + (size_t)len) b = i + (size_t)len;
          tx = (c[2 * a] + c[2 * b]) / 2;
          ty = (c[2 * a + 1] + c[2 * b + 1]) / 2;
          if (tx != xmin && tx != xmax && ty != ymin && ty != ymax) {
            gui_obj *tobj;
            char lab[64];
            double p3[3];
            ddx = (c[2 * b] - c[2 * a]) * xs;
            ddy = (c[2 * b + 1] - c[2 * a + 1]) * ys;
            trot = atan2(ddy, ddx) * 180.0 / G3_PI;
            if (fabs(trot) > 90) trot += 180;
            snprintf(lab, sizeof lab, "%.5g", clev);
            p3[0] = tx;
            p3[1] = ty;
            p3[2] = zmode == 1 ? clev : zmode == 2 ? zlev : 0;
            tobj = gui_new(GT_TEXT, parent);
            gui_put(tobj, "Position", gui_vecv(3, p3));
            gui_put(tobj, "String", oc_str(lab));
            gui_put(tobj, "Rotation", oc_scalar(trot));
            gui_put(tobj, "Clipping", oc_str("on"));
            gui_put(tobj, "HorizontalAlignment", oc_str("center"));
            gui_put(tobj, "UserData", oc_scalar(clev));
          }
        }
      }
      free(poss);
    }
    free(cum);
    i += (size_t)len + 1;
  }
  (void)axpos;
}

static void gui_contour_rebuild(gui_obj *hg, int recompute) {
  OV *xd = gui_get(hg, "XData"), *yd = gui_get(hg, "YData"), *zd = gui_get(hg, "ZData");
  cc_delete_children(hg);
  if (recompute && xd && yd && zd) {
    double lev[4096];
    int nl;
    OV *lv = gui_get(hg, "LevelList"), *cm;
    cc_grid g;
    cc_buf b;
    int filled = gui_is(hg, "Fill", "on");
    OV *X = xd, *Y = yd, *Zz = zd, *Xp = NULL, *Yp = NULL, *Zp = NULL;
    nl = lv ? cc_levels(lv, lev, 4096) : 0;
    memset(&b, 0, sizeof b);
    if (filled) {
      /* pad the grid with -Inf like contourf so that regions close along the data boundary */
      int nr = (int)Zz->r, nc = (int)Zz->c, i, j;
      OV *xm = oc_alloc(OC_DOUBLE, nr + 2, nc + 2), *ym = oc_alloc(OC_DOUBLE, nr + 2, nc + 2),
         *zm = oc_alloc(OC_DOUBLE, nr + 2, nc + 2);
      double dxl, dxr, dyl, dyr;
      int xvec = X->r == 1 || X->c == 1, yvec = Y->r == 1 || Y->c == 1;
      #define XV(r, c) (xvec ? X->re[c] : X->re[(size_t)(c) * (size_t)nr + (size_t)(r)])
      #define YV(r, c) (yvec ? Y->re[r] : Y->re[(size_t)(c) * (size_t)nr + (size_t)(r)])
      dxl = 2 * XV(0, 0) - XV(0, 1);
      dxr = 2 * XV(0, nc - 1) - XV(0, nc - 2);
      dyl = 2 * YV(0, 0) - YV(1, 0);
      dyr = 2 * YV(nr - 1, 0) - YV(nr - 2, 0);
      for (j = 0; j < nc + 2; j++)
        for (i = 0; i < nr + 2; i++) {
          size_t q = (size_t)j * (size_t)(nr + 2) + (size_t)i;
          int ii = i - 1, jj = j - 1;
          double xv = j == 0 ? dxl : j == nc + 1 ? dxr : XV(i == 0 ? 0 : i == nr + 1 ? nr - 1 : ii, jj);
          double yv = i == 0 ? dyl : i == nr + 1 ? dyr : YV(ii, j == 0 ? 0 : j == nc + 1 ? nc - 1 : jj);
          xm->re[q] = xv;
          ym->re[q] = yv;
          zm->re[q] = (i >= 1 && i <= nr && j >= 1 && j <= nc) ? Zz->re[(size_t)jj * (size_t)nr + (size_t)ii] : -INFINITY;
        }
      #undef XV
      #undef YV
      Xp = xm;
      Yp = ym;
      Zp = zm;
      g.Z = zm->re;
      g.nr = nr + 2;
      g.nc = nc + 2;
      g.X = xm->re;
      g.Y = ym->re;
      g.xmat = 1;
      g.ymat = 1;
    } else {
      g.Z = Zz->re;
      g.nr = (int)Zz->r;
      g.nc = (int)Zz->c;
      g.X = X->re;
      g.Y = Y->re;
      g.xmat = !(X->r == 1 || X->c == 1);
      g.ymat = !(Y->r == 1 || Y->c == 1);
    }
    cc_contourc(&g, lev, nl, &b);
    cm = oc_alloc(OC_DOUBLE, 2, (oc_idx)(b.n / 2));
    if (b.n) memcpy(cm->re, b.v, sizeof(double) * b.n);
    free(b.v);
    gui_put(hg, "ContourMatrix", cm);
    oc_unref(Xp);
    oc_unref(Yp);
    oc_unref(Zp);
  }
  cc_build_children(hg);
}

/* the user-facing creator: contour(ax, [x y] z [n|v] [linespec] [prop val ...]) */
static gui_obj *gui_contour_create(gui_obj *ax, int nin, OV **in, int k, int filled, int zauto, const char *fname,
                                   int force_black) {
  int j, nnum = 0;
  OV *x = NULL, *y = NULL, *z = NULL, *vn = NULL;
  double lev[4096], lo, hi;
  int nl, vnauto = 1;
  gui_obj *hg;
  char linecolor_str[16] = "auto";
  double linecolor_rgb[3];
  int have_rgb = 0, have_ls = 0;
  char ls[8] = "-";
  OV *extra[64];
  int nextra = 0;
  double zl = 0;
  (void)zl;
  /* split numeric arguments from trailing options */
  while (k + nnum < nin && in[k + nnum]->cls != OC_CHAR) nnum++;
  if (force_black) {
    linecolor_rgb[0] = linecolor_rgb[1] = linecolor_rgb[2] = 0;
    have_rgb = 1;
  }
  for (j = k + nnum; j < nin;) {
    char *s = oc_to_cstr(in[j]);
    if (j + 1 < nin && gui_ieq(s, "fill")) {
      char *v = oc_to_cstr(in[j + 1]);
      filled = gui_ieq(v, "on");
      free(v);
      j += 2;
    } else if (j + 1 < nin && gui_ieq(s, "linecolor")) {
      if (in[j + 1]->cls == OC_CHAR) {
        char *v = oc_to_cstr(in[j + 1]);
        double rgb[3];
        if (gui_ieq(v, "auto") || gui_ieq(v, "none")) snprintf(linecolor_str, sizeof linecolor_str, "%s", v);
        else if (gui_parse_color(in[j + 1], rgb)) {
          memcpy(linecolor_rgb, rgb, sizeof rgb);
          have_rgb = 1;
        }
        free(v);
      } else if (oc_numel(in[j + 1]) == 3) {
        memcpy(linecolor_rgb, in[j + 1]->re, sizeof linecolor_rgb);
        have_rgb = 1;
      }
      j += 2;
    } else {
      char l2[4];
      int mk, hc;
      double rgb[3];
      if (gui_linespec(s, l2, &mk, rgb, &hc)) {
        if (hc) {
          memcpy(linecolor_rgb, rgb, sizeof rgb);
          have_rgb = 1;
        }
        if (l2[0]) {
          snprintf(ls, sizeof ls, "%s", l2);
          have_ls = 1;
        }
        j++;
      } else {
        if (j + 1 >= nin) {
          free(s);
          oc_error("__contour__: Uneven number of PROP/VAL pairs");
        }
        if (nextra + 2 <= 64) {
          extra[nextra++] = in[j];
          extra[nextra++] = in[j + 1];
        }
        j += 2;
      }
    }
    free(s);
  }
  (void)have_ls;
  if (nnum == 1 || nnum == 2) {
    z = g3a_dbl(in[k], fname);
    x = cc_seq(z->c, 0);
    y = cc_seq(z->r, 0);
    if (nnum == 2) vn = in[k + 1];
  } else if (nnum == 3 || nnum == 4) {
    x = g3a_dbl(in[k], fname);
    y = g3a_dbl(in[k + 1], fname);
    z = g3a_dbl(in[k + 2], fname);
    if (nnum == 4) vn = in[k + 3];
    if (x->r == 1 || x->c == 1) {
      if (oc_numel(x) != z->c) oc_error("%s: size of X must match number of columns in Z", fname);
    } else if (!(x->r == z->r && x->c == z->c))
      oc_error("%s: size of X and Z must match", fname);
    if (y->r == 1 || y->c == 1) {
      if (oc_numel(y) != z->r) oc_error("%s: size of Y must match number of rows in Z", fname);
    } else if (!(y->r == z->r && y->c == z->c))
      oc_error("%s: size of Y and Z must match", fname);
  } else
    oc_error("Invalid call to %s", fname);
  if (z->r < 2 || z->c < 2) oc_error("%s: Z data must have at least 2 rows and 2 columns", fname);
  cc_zrange(z, &lo, &hi);
  if (vn) vnauto = 0;
  if (!vn || oc_numel(vn) == 1) {
    int n = vn ? (int)vn->re[0] : 10, q;
    if (n < 1) n = 1;
    if (n > 4000) n = 4000;
    double tmp[4100];
    int m = 0;
    for (q = 0; q <= n; q++) tmp[q] = lo + (hi - lo) * (double)q / (double)(n + 1); /* linspace(lo, hi, n+2)(1:end-1) */
    qsort(tmp, (size_t)(n + 1), sizeof(double), cc_cmp_dbl);
    for (q = 0; q <= n; q++)
      if (q == 0 || tmp[q] != lev[m - 1]) lev[m++] = tmp[q];
    nl = m;  } else
    nl = cc_levels(vn, lev, 4096);
  hg = gui_new(GT_HGGROUP, ax);
  gui_put(hg, "XData", oc_ref(x));
  gui_put(hg, "YData", oc_ref(y));
  gui_put(hg, "ZData", oc_ref(z));
  gui_put(hg, "ContourMatrix", oc_alloc(OC_DOUBLE, 2, 0));
  gui_put(hg, "Fill", oc_str(filled ? "on" : "off"));
  gui_put(hg, "ZLevel", oc_scalar(0));
  gui_put(hg, "ZLevelMode", oc_str(zauto ? "auto" : "none"));
  gui_put(hg, "LevelList", gui_vecv(nl, lev));
  {
    double step = nl > 1 ? (lev[nl - 1] - lev[0]) / (nl - 1) : 0;
    gui_put(hg, "LevelStep", oc_scalar(step));
    gui_put(hg, "TextStep", oc_scalar(step));
  }
  gui_put(hg, "LevelListMode", oc_str(vn && oc_numel(vn) > 1 ? "manual" : "auto"));
  gui_put(hg, "LevelStepMode", oc_str(vn && oc_numel(vn) == 1 ? "manual" : "auto"));
  (void)vnauto;
  gui_put(hg, "LabelSpacing", oc_scalar(144));
  gui_put(hg, "TextList", gui_vecv(nl, lev));
  gui_put(hg, "TextListMode", oc_str("auto"));
  gui_put(hg, "TextStepMode", oc_str("auto"));  gui_put(hg, "ShowText", oc_str("off"));
  if (have_rgb) gui_put(hg, "LineColor", gui_rgbv(linecolor_rgb[0], linecolor_rgb[1], linecolor_rgb[2]));
  else gui_put(hg, "LineColor", oc_str(linecolor_str));
  gui_put(hg, "LineStyle", oc_str(ls));
  gui_put(hg, "LineWidth", oc_scalar(0.5));
  gui_put(hg, "FaceColor", oc_str("none"));
  gui_put(hg, "HitTestArea", oc_str("off"));
  gui_put(hg, "__contour__", oc_str("on"));
  {
    OV *Xv = oc_ref(x);
    (void)Xv;
    oc_unref(Xv);
  }
  /* axes limits follow the data when both are still automatic */
  if (gui_is(ax, "XLimMode", "auto") && gui_is(ax, "YLimMode", "auto")) {
    double xl[2] = {INFINITY, -INFINITY}, yl[2] = {INFINITY, -INFINITY};
    oc_idx q;
    for (q = 0; q < oc_numel(x); q++) {
      if (x->re[q] < xl[0]) xl[0] = x->re[q];
      if (x->re[q] > xl[1]) xl[1] = x->re[q];
    }
    for (q = 0; q < oc_numel(y); q++) {
      if (y->re[q] < yl[0]) yl[0] = y->re[q];
      if (y->re[q] > yl[1]) yl[1] = y->re[q];
    }
    if (xl[1] > xl[0] && yl[1] > yl[0]) {
      gui_put(ax, "XLim", gui_vecv(2, xl));
      gui_put(ax, "XLimMode", oc_str("manual"));
      gui_put(ax, "YLim", gui_vecv(2, yl));
      gui_put(ax, "YLimMode", oc_str("manual"));
    }
  }
  oc_unref(x);
  oc_unref(y);
  oc_unref(z);
  {
    OV *cmode = oc_ref(gui_get(ax, "CLimMode"));
    gui_contour_rebuild(hg, 1);
    gui_put(ax, "CLimMode", cmode);
    gui_put(ax, "CLim", gui_get(ax, "CLim") ? oc_ref(gui_get(ax, "CLim")) : gui_vecv(2, (double[2]){0, 1}));
  }
  if (nextra) gui_set_pairs_no_parent(hg, nextra, extra, fname);
  if (filled) {
    gui_put(ax, "Layer", oc_str("top"));
  }
  return hg;
}

/* property changes on a contour group */
static void gui_contour_changed(gui_obj *hg, const char *canon) {
  if (gui_ieq(canon, "LineColor") || gui_ieq(canon, "LineStyle") || gui_ieq(canon, "LineWidth")) {
    int i;
    OV *lc = gui_get(hg, "LineColor");
    for (i = 0; i < hg->nkids; i++) {
      gui_obj *p = hg->kids[i];
      if (!p->alive || p->type != GT_PATCH) continue;
      if (lc && lc->cls == OC_CHAR) {
        char b[16];
        gui_strp(hg, "LineColor", b, sizeof b);
        gui_put(p, "EdgeColor", oc_str(gui_ieq(b, "auto") ? "flat" : b));
      } else if (lc)
        gui_put(p, "EdgeColor", oc_ref(lc));
      gui_put(p, "LineWidth", oc_ref(gui_get(hg, "LineWidth")));
      gui_put(p, "LineStyle", oc_ref(gui_get(hg, "LineStyle")));
    }
  } else if (gui_ieq(canon, "ShowText") || gui_ieq(canon, "TextList") || gui_ieq(canon, "TextStep") ||
             gui_ieq(canon, "LabelSpacing") || gui_ieq(canon, "TextListMode") || gui_ieq(canon, "TextStepMode")) {
    int i;
    if (gui_ieq(canon, "TextList")) gui_put(hg, "TextListMode", oc_str("manual"));
    for (i = hg->nkids - 1; i >= 0; i--)
      if (hg->kids[i]->alive && hg->kids[i]->type == GT_TEXT) gui_delete(hg->kids[i]);
    if (gui_is(hg, "ShowText", "on")) {
      OV *cm = gui_get(hg, "ContourMatrix"), *tl = gui_get(hg, "TextList");
      char zmode[16];
      gui_strp(hg, "ZLevelMode", zmode, sizeof zmode);
      if (cm)
        cc_text_labels(hg, hg->parent, cm->re, (size_t)cm->c, tl && gui_is(hg, "TextListMode", "manual") ? tl->re : NULL,
                       tl && gui_is(hg, "TextListMode", "manual") ? (int)oc_numel(tl) : 0,
                       gui_num(hg, "LabelSpacing", 144), gui_ieq(zmode, "manual") ? 2 : gui_ieq(zmode, "auto") ? 1 : 0,
                       gui_num(hg, "ZLevel", 0));
    }
  } else if (gui_ieq(canon, "LevelList")) {
    gui_put(hg, "LevelListMode", oc_str("manual"));
    gui_contour_rebuild(hg, 1);
  } else if (gui_ieq(canon, "LevelStep")) {
    OV *z = gui_get(hg, "ZData");
    double st = gui_num(hg, "LevelStep", 0), lo, hi;
    if (z && st > 0) {
      double lev[4096];
      int n = 0;
      double v;
      cc_zrange(z, &lo, &hi);
      for (v = ceil(lo / st) * st; v <= floor(hi / st) * st + st * 1e-9 && n < 4096; v += st) lev[n++] = v;
      if (n == 0) lev[n++] = (lo + hi) / 2;
      gui_put(hg, "LevelList", gui_vecv(n, lev));
      gui_put(hg, "LevelStepMode", oc_str("manual"));
      gui_contour_rebuild(hg, 1);
    }
  } else if (gui_ieq(canon, "Fill") || gui_ieq(canon, "XData") || gui_ieq(canon, "YData") || gui_ieq(canon, "ZData")) {
    gui_contour_rebuild(hg, 1);
  } else if (gui_ieq(canon, "ZLevel") || gui_ieq(canon, "ZLevelMode")) {
    gui_contour_rebuild(hg, 0);
  }
}

static void gui_contour_on_surface(gui_obj *ax, gui_obj *sf, int three) {
  OV *x = gui_get(sf, "XData"), *y = gui_get(sf, "YData"), *z = gui_get(sf, "ZData");
  OV *a[3];
  double zl[2];
  gui_obj *hg;
  (void)three;
  if (!x || !y || !z) return;
  gui_axis_lim(ax, 0, zl);
  gui_put(ax, "XLim", gui_vecv(2, zl));
  gui_put(ax, "XLimMode", oc_str("manual"));
  gui_axis_lim(ax, 1, zl);
  gui_put(ax, "YLim", gui_vecv(2, zl));
  gui_put(ax, "YLimMode", oc_str("manual"));
  gui_axis_lim(ax, 2, zl);
  a[0] = x;
  a[1] = y;
  a[2] = z;
  hg = gui_contour_create(ax, 3, a, 0, 0, 0, "contour", 0);
  gui_put(hg, "ZLevelMode", oc_str("manual"));
  gui_put(hg, "ZLevel", oc_scalar(zl[0]));
  gui_contour_rebuild(hg, 0);
}

static void cc_finish(int nin, OV **in, int nout, OV **out, int filled, int is3, const char *fname) {
  int k = 0, hold;
  gui_obj *ax = gui_target_axes(nin, in, &k), *hg;
  hold = gui_is(ax, "NextPlot", "add");
  gui_newplot(ax);
  hg = gui_contour_create(ax, nin, in, k, filled, is3, fname, filled);
  if (!hold) {
    if (is3) {
      double v[2] = {-37.5, 30};
      gui_put(ax, "View", gui_vecv(2, v));
      gui_put(ax, "Box", oc_str("on"));
      gui_put(ax, "XGrid", oc_str("on"));
      gui_put(ax, "YGrid", oc_str("on"));
      gui_put(ax, "ZGrid", oc_str("on"));
    } else
      gui_put(ax, "Box", oc_str("on"));
  }
  gui_dirty(ax);
  if (nout > 0) {
    OV *cm = gui_get(hg, "ContourMatrix");
    out[0] = cm ? oc_ref(cm) : oc_empty();
    if (nout > 1) out[1] = oc_scalar(hg->h);
  }
}

OCB(contour) { OC_BI_PROLOGUE; cc_finish(nin, in, nout, out, 0, 0, "contour"); }
OCB(contourf) { OC_BI_PROLOGUE; cc_finish(nin, in, nout, out, 1, 0, "contourf"); }
OCB(contour3) { OC_BI_PROLOGUE; cc_finish(nin, in, nout, out, 0, 1, "contour3"); }

OCB(clabel) {
  int k = 1, i;
  gui_obj *hg = NULL, *ax;
  OV *v = NULL, *cm;
  oc_list res;
  OC_BI_PROLOGUE;
  memset(&res, 0, sizeof res);
  if (nin < 1) oc_error("Invalid call to clabel");
  cm = in[0];
  if (k < nin && in[k]->cls != OC_CHAR && oc_hasdata_cls(in[k]->cls) && oc_numel(in[k]) == 1) {
    gui_obj *o = gui_from_handle(in[k]->re[0]);
    if (o && o->type == GT_HGGROUP && gui_get(o, "ContourMatrix")) {
      hg = o;
      k++;
    }
  }
  if (k < nin && in[k]->cls != OC_CHAR && oc_hasdata_cls(in[k]->cls)) v = in[k++];
  for (i = k; i + 1 < nin; i += 2) {
    char *s = oc_to_cstr(in[i]);
    if (gui_ieq(s, "manual")) {
      free(s);
      oc_error("clabel: \"manual\" contour mode is not supported");
    }
    free(s);
  }
  if (hg) {
    int j;
    char nm[16] = "LabelSpacing";
    for (i = k; i + 1 < nin; i += 2) {
      char *s = oc_to_cstr(in[i]);
      if (gui_ieq(s, "labelspacing")) gui_set(hg, nm, in[i + 1]);
      free(s);
    }
    if (v) {
      gui_set(hg, "TextList", v);
      gui_put(hg, "TextListMode", oc_str("manual"));
    }
    {
      OV *on = oc_str("on");
      gui_set(hg, "ShowText", on);
      oc_unref(on);
    }
    for (j = hg->nkids - 1; j >= 0; j--)
      if (hg->kids[j]->alive && hg->kids[j]->type == GT_TEXT) {
        gui_obj *t = hg->kids[j];
        for (i = k; i + 1 < nin; i += 2) {
          char *s = oc_to_cstr(in[i]);
          if (!gui_ieq(s, "labelspacing")) gui_set(t, s, in[i + 1]);
          free(s);
        }
        oc_list_push(&res, oc_scalar(t->h));
      }
  } else {
    double sp = 144;
    int before;
    ax = gui_current_axes(1);
    for (i = k; i + 1 < nin; i += 2) {
      char *s = oc_to_cstr(in[i]);
      if (gui_ieq(s, "labelspacing")) sp = in[i + 1]->re[0];
      free(s);
    }
    before = ax->nkids;
    if (!oc_hasdata_cls(cm->cls) || cm->r != 2) oc_error("clabel: invalid contour matrix");
    cc_text_labels(NULL, ax, cm->re, (size_t)cm->c, v ? v->re : NULL, v ? (int)oc_numel(v) : 0, sp, 0, 0);
    for (i = before; i < ax->nkids; i++) {
      gui_obj *t = ax->kids[i];
      int q;
      for (q = k; q + 1 < nin; q += 2) {
        char *s = oc_to_cstr(in[q]);
        if (!gui_ieq(s, "labelspacing")) gui_set(t, s, in[q + 1]);
        free(s);
      }
      oc_list_push(&res, oc_scalar(t->h));
    }
  }
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, res.n, res.n ? 1 : 0);
    for (i = 0; i < res.n; i++) r->re[i] = res.v[i]->re[0];
    out[0] = r;
  }
  oc_list_free(&res);
}
