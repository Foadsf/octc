/*
 * gui_3d.c - three-dimensional rendering for Handle Graphics axes: the camera
 * (View), a supersampled z-buffered triangle rasteriser with Gouraud colour
 * interpolation, Octave's light model (ambient / diffuse / specular), surface,
 * patch and line painting, and the 3-D axes box with grid, ticks and labels.
 *
 * The same scene renderer paints surfaces and patches inside ordinary 2-D axes
 * (view(2)): there the projection is the axes' data-to-pixel map and depth is -Z.
 */

/* ================================================================== camera */

typedef struct {
  gui_obj *ax;
  int mode3d;        /* 0: 2-D axes (view 2), 1: full 3-D camera */
  double lim[3][2];
  int lg[3], rev[3];
  double box[3];     /* plot box extents (box space is centred on the origin) */
  double az, el;
  double r[3], u[3], d[3]; /* screen right / up / towards-camera, in box space */
  double rx0, ry0, rx1, ry1; /* target rectangle, device px */
  double bx0, bx1, by0, by1; /* bounding box of the projected plot box (unit scale) */
  double uni;                /* >0: uniform scale (device px per box unit), 0: stretch to fill */
  double s;
  double vz, vsx, vsy;       /* magnification about the middle of the target rectangle, shift in device px */
} g3;

#define G3_PI 3.14159265358979323846

static void g3_basis(double az_deg, double el_deg, double *r, double *u, double *d) {
  double az = az_deg * G3_PI / 180.0, el = el_deg * G3_PI / 180.0;
  d[0] = sin(az) * cos(el);
  d[1] = -cos(az) * cos(el);
  d[2] = sin(el);
  r[0] = cos(az);
  r[1] = sin(az);
  r[2] = 0;
  u[0] = -sin(el) * sin(az);
  u[1] = sin(el) * cos(az);
  u[2] = cos(el);
}

static void gui_view_get(gui_obj *ax, double *az, double *el) {
  double v[2] = {0, 90};
  gui_vec(ax, "View", v, 2);
  *az = v[0];
  *el = v[1];
}

static int gui_axes_is3d(gui_obj *ax) {
  double az, el;
  gui_view_get(ax, &az, &el);
  return !(fabs(az) < 1e-9 && fabs(el - 90) < 1e-9);
}

static double g3_norm(const g3 *g, int k, double v) {
  double lo = g->lim[k][0], hi = g->lim[k][1], f;
  if (g->lg[k]) {
    if (!(v > 0)) return NAN;
    f = (log10(v) - log10(lo)) / (log10(hi) - log10(lo));
  } else
    f = (v - lo) / (hi - lo);
  if (g->rev[k]) f = 1 - f;
  return (f - 0.5) * g->box[k];
}

/* box-space coordinates -> device px and depth (smaller depth = nearer to the viewer) */
static void g3_boxproj(const g3 *g, const double *b, double *px, double *py, double *dp) {
  double sx = b[0] * g->r[0] + b[1] * g->r[1] + b[2] * g->r[2];
  double sy = b[0] * g->u[0] + b[1] * g->u[1] + b[2] * g->u[2];
  double sz = b[0] * g->d[0] + b[1] * g->d[1] + b[2] * g->d[2];
  if (g->uni > 0) {
    *px = (g->rx0 + g->rx1) / 2 + (sx - (g->bx0 + g->bx1) / 2) * g->uni;
    *py = (g->ry0 + g->ry1) / 2 - (sy - (g->by0 + g->by1) / 2) * g->uni;
  } else {
    *px = g->rx0 + (sx - g->bx0) / (g->bx1 - g->bx0) * (g->rx1 - g->rx0);
    *py = g->ry1 - (sy - g->by0) / (g->by1 - g->by0) * (g->ry1 - g->ry0);
  }
  if (g->vz > 0) {
    double cx = (g->rx0 + g->rx1) / 2, cy = (g->ry0 + g->ry1) / 2;
    *px = cx + (*px - cx) * g->vz + g->vsx;
    *py = cy + (*py - cy) * g->vz + g->vsy;
  }
  *dp = -sz;
}

static void g3_project(const g3 *g, double x, double y, double z, double *px, double *py, double *dp) {
  if (!g->mode3d) {
    double a, b;
    gui_data_to_px(g->ax, x, y, &a, &b);
    *px = a * g->s;
    *py = b * g->s;
    *dp = -z;
    return;
  }
  {
    double b[3];
    b[0] = g3_norm(g, 0, x);
    b[1] = g3_norm(g, 1, y);
    b[2] = g3_norm(g, 2, z);
    g3_boxproj(g, b, px, py, dp);
  }
}

static void g3_init(g3 *g, gui_obj *ax, int mode3d, double s, double rx0, double ry0, double rx1, double ry1) {
  static const char *const sc[3] = {"XScale", "YScale", "ZScale"}, *const dr[3] = {"XDir", "YDir", "ZDir"};
  int k, c;
  memset(g, 0, sizeof *g);
  g->ax = ax;
  g->mode3d = mode3d;
  g->s = s;
  g->rx0 = rx0;
  g->ry0 = ry0;
  g->rx1 = rx1;
  g->ry1 = ry1;
  for (k = 0; k < 3; k++) {
    gui_axis_lim(ax, k, g->lim[k]);
    g->lg[k] = gui_is(ax, sc[k], "log");
    g->rev[k] = gui_is(ax, dr[k], "reverse");
    if (!(g->lim[k][1] > g->lim[k][0])) g->lim[k][1] = g->lim[k][0] + 1;
    g->box[k] = 1;
  }
  ax->cache_xl[0] = g->lim[0][0];
  ax->cache_xl[1] = g->lim[0][1];
  ax->cache_yl[0] = g->lim[1][0];
  ax->cache_yl[1] = g->lim[1][1];
  ax->cache_zl[0] = g->lim[2][0];
  ax->cache_zl[1] = g->lim[2][1];
  gui_view_get(ax, &g->az, &g->el);
  g3_basis(g->az, g->el, g->r, g->u, g->d);
  if (!mode3d) return;
  g->vz = ax->vz;
  g->vsx = ax->vpx * ax->lw * s;
  g->vsy = ax->vpy * ax->lh * s;
  /* plot box proportions */
  if (gui_is(ax, "DataAspectRatioMode", "manual")) {
    double da[3] = {1, 1, 1}, m = 0;
    gui_vec(ax, "DataAspectRatio", da, 3);
    for (k = 0; k < 3; k++) {
      double rg = g->lg[k] ? log10(g->lim[k][1] / g->lim[k][0]) : g->lim[k][1] - g->lim[k][0];
      g->box[k] = rg / (da[k] > 0 ? da[k] : 1);
      if (g->box[k] > m) m = g->box[k];
    }
    for (k = 0; k < 3; k++) g->box[k] = m > 0 ? g->box[k] / m : 1;
    g->uni = 1;
  } else if (gui_is(ax, "PlotBoxAspectRatioMode", "manual")) {
    double pb[3] = {1, 1, 1}, m = 0;
    gui_vec(ax, "PlotBoxAspectRatio", pb, 3);
    for (k = 0; k < 3; k++) {
      g->box[k] = pb[k] > 0 ? pb[k] : 1;
      if (g->box[k] > m) m = g->box[k];
    }
    for (k = 0; k < 3; k++) g->box[k] /= m;
    g->uni = 1;
  }
  /* projected bounding box of the plot box */
  g->bx0 = g->by0 = INFINITY;
  g->bx1 = g->by1 = -INFINITY;
  for (c = 0; c < 8; c++) {
    double b[3], sx, sy;
    for (k = 0; k < 3; k++) b[k] = ((c >> k) & 1 ? 0.5 : -0.5) * g->box[k];
    sx = b[0] * g->r[0] + b[1] * g->r[1] + b[2] * g->r[2];
    sy = b[0] * g->u[0] + b[1] * g->u[1] + b[2] * g->u[2];
    if (sx < g->bx0) g->bx0 = sx;
    if (sx > g->bx1) g->bx1 = sx;
    if (sy < g->by0) g->by0 = sy;
    if (sy > g->by1) g->by1 = sy;
  }
  if (g->bx1 - g->bx0 < 1e-9) g->bx1 = g->bx0 + 1e-9;
  if (g->by1 - g->by0 < 1e-9) g->by1 = g->by0 + 1e-9;
  if (g->uni > 0) {
    double sxs = (rx1 - rx0) / (g->bx1 - g->bx0), sys = (ry1 - ry0) / (g->by1 - g->by0);
    g->uni = sxs < sys ? sxs : sys;
  }
}

/* ================================================================== scene rasteriser */

typedef struct {
  int w, h, S;
  int px0, py0;
  uint8_t *c;  /* RGBA per sample; A is coverage */
  float *z;
} gscene;

static gscene *gsc_new(int px0, int py0, int pw, int ph, int S) {
  gscene *g = (gscene *)oc_calloc(1, sizeof(gscene));
  size_t n;
  g->S = S;
  g->px0 = px0;
  g->py0 = py0;
  g->w = pw * S;
  g->h = ph * S;
  n = (size_t)g->w * (size_t)g->h;
  g->c = (uint8_t *)oc_calloc(n, 4);
  g->z = (float *)oc_malloc(n * sizeof(float));
  {
    size_t k;
    for (k = 0; k < n; k++) g->z[k] = 1e30f;
  }
  return g;
}

static void gsc_free(gscene *g) {
  if (!g) return;
  free(g->c);
  free(g->z);
  free(g);
}

/* vertex: {x, y, depth, r, g, b}, x/y in device px of the canvas. alpha < 1 blends without writing depth. */
static void gsc_tri(gscene *g, const double *a, const double *b, const double *c, double alpha, double bias) {
  double v0x, v0y, v1x, v1y, v2x, v2y, area, minx, maxx, miny, maxy;
  const double *p0 = a, *p1 = b, *p2 = c;
  int ix0, ix1, iy0, iy1, x, y, S = g->S, opaque = alpha >= 0.999;
  double invarea;
  if (!(isfinite(a[0]) && isfinite(a[1]) && isfinite(b[0]) && isfinite(b[1]) && isfinite(c[0]) && isfinite(c[1]))) return;
  v0x = (p0[0] - g->px0) * S;
  v0y = (p0[1] - g->py0) * S;
  v1x = (p1[0] - g->px0) * S;
  v1y = (p1[1] - g->py0) * S;
  v2x = (p2[0] - g->px0) * S;
  v2y = (p2[1] - g->py0) * S;
  area = (v1x - v0x) * (v2y - v0y) - (v2x - v0x) * (v1y - v0y);
  if (fabs(area) < 1e-12) return;
  if (area < 0) { /* make it positive by swapping vertices 1 and 2 */
    double t;
    const double *tp = p1;
    p1 = p2;
    p2 = tp;
    t = v1x;
    v1x = v2x;
    v2x = t;
    t = v1y;
    v1y = v2y;
    v2y = t;
    area = -area;
  }
  invarea = 1.0 / area;
  minx = fmin(v0x, fmin(v1x, v2x));
  maxx = fmax(v0x, fmax(v1x, v2x));
  miny = fmin(v0y, fmin(v1y, v2y));
  maxy = fmax(v0y, fmax(v1y, v2y));
  ix0 = (int)floor(minx - 0.5);
  ix1 = (int)ceil(maxx + 0.5);
  iy0 = (int)floor(miny - 0.5);
  iy1 = (int)ceil(maxy + 0.5);
  if (ix0 < 0) ix0 = 0;
  if (iy0 < 0) iy0 = 0;
  if (ix1 > g->w) ix1 = g->w;
  if (iy1 > g->h) iy1 = g->h;
  for (y = iy0; y < iy1; y++) {
    double cy = y + 0.5;
    for (x = ix0; x < ix1; x++) {
      double cx = x + 0.5;
      double w0 = ((v2x - v1x) * (cy - v1y) - (v2y - v1y) * (cx - v1x)) * invarea;
      double w1 = ((v0x - v2x) * (cy - v2y) - (v0y - v2y) * (cx - v2x)) * invarea;
      double w2 = 1.0 - w0 - w1;
      size_t idx;
      float zz;
      if (opaque ? (w0 < 0 || w1 < 0 || w2 < 0) : (w0 <= 0 || w1 <= 0 || w2 <= 0)) continue;
      zz = (float)(w0 * p0[2] + w1 * p1[2] + w2 * p2[2] - bias);
      idx = (size_t)y * (size_t)g->w + (size_t)x;
      if (zz >= g->z[idx]) continue;
      {
        double r = w0 * p0[3] + w1 * p1[3] + w2 * p2[3], gg = w0 * p0[4] + w1 * p1[4] + w2 * p2[4],
               bb = w0 * p0[5] + w1 * p1[5] + w2 * p2[5];
        uint8_t *q = g->c + idx * 4;
        int ri = (int)(fmin(fmax(r, 0), 1) * 255 + 0.5), gi = (int)(fmin(fmax(gg, 0), 1) * 255 + 0.5),
            bi = (int)(fmin(fmax(bb, 0), 1) * 255 + 0.5);
        if (opaque) {
          q[0] = (uint8_t)ri;
          q[1] = (uint8_t)gi;
          q[2] = (uint8_t)bi;
          q[3] = 255;
          g->z[idx] = zz;
        } else {
          double a0 = q[3] / 255.0, oa = alpha + a0 * (1 - alpha);
          if (oa > 0) {
            q[0] = (uint8_t)((ri * alpha + q[0] * a0 * (1 - alpha)) / oa + 0.5);
            q[1] = (uint8_t)((gi * alpha + q[1] * a0 * (1 - alpha)) / oa + 0.5);
            q[2] = (uint8_t)((bi * alpha + q[2] * a0 * (1 - alpha)) / oa + 0.5);
            q[3] = (uint8_t)(oa * 255 + 0.5);
          }
        }
      }
    }
  }
}

/* a thick segment as a quad; endpoints are {x, y, depth, r, g, b} */
static void gsc_line(gscene *g, const double *a, const double *b, double width, double alpha, double bias) {
  double dx = b[0] - a[0], dy = b[1] - a[1], len = hypot(dx, dy), nx, ny, ex, ey, hw = width / 2;
  double q[4][6];
  int k;
  if (!(len > 1e-9)) {
    dx = 1;
    dy = 0;
    len = 1;
  }
  ex = dx / len * hw;
  ey = dy / len * hw;
  nx = -dy / len * hw;
  ny = dx / len * hw;
  for (k = 0; k < 6; k++) {
    q[0][k] = a[k];
    q[1][k] = a[k];
    q[2][k] = b[k];
    q[3][k] = b[k];
  }
  q[0][0] = a[0] - ex + nx;
  q[0][1] = a[1] - ey + ny;
  q[1][0] = a[0] - ex - nx;
  q[1][1] = a[1] - ey - ny;
  q[2][0] = b[0] + ex - nx;
  q[2][1] = b[1] + ey - ny;
  q[3][0] = b[0] + ex + nx;
  q[3][1] = b[1] + ey + ny;
  gsc_tri(g, q[0], q[1], q[2], alpha, bias);
  gsc_tri(g, q[0], q[2], q[3], alpha, bias);
}

/* composite the supersampled scene onto the canvas (clipped by the canvas clip rectangle) */
static void gsc_resolve(gscene *g, gcv *cv) {
  int px, py, pw = g->w / g->S, ph = g->h / g->S, S = g->S, i, j;
  double norm = 1.0 / (S * S);
  for (py = 0; py < ph; py++) {
    int cy = g->py0 + py;
    if (cy < cv->cy0 || cy >= cv->cy1 || cy < 0 || cy >= cv->h) continue;
    for (px = 0; px < pw; px++) {
      int cx = g->px0 + px;
      double sr = 0, sg = 0, sb = 0, sa = 0;
      uint32_t *d;
      if (cx < cv->cx0 || cx >= cv->cx1 || cx < 0 || cx >= cv->w) continue;
      for (j = 0; j < S; j++) {
        const uint8_t *q = g->c + (((size_t)(py * S + j)) * (size_t)g->w + (size_t)px * S) * 4;
        for (i = 0; i < S; i++, q += 4) {
          double a = q[3] / 255.0;
          if (q[3] == 0) continue;
          sr += q[0] * a;
          sg += q[1] * a;
          sb += q[2] * a;
          sa += a;
        }
      }
      if (sa <= 0) continue;
      d = cv->p + (size_t)cy * (size_t)cv->w + (size_t)cx;
      {
        double A = sa * norm, v = *d;
        double dr = (double)((*d >> 16) & 255), dg = (double)((*d >> 8) & 255), db = (double)(*d & 255);
        (void)v;
        dr = dr * (1 - A) + sr * norm;
        dg = dg * (1 - A) + sg * norm;
        db = db * (1 - A) + sb * norm;
        *d = 0xFF000000u | ((uint32_t)(int)(dr + 0.5) << 16) | ((uint32_t)(int)(dg + 0.5) << 8) | (uint32_t)(int)(db + 0.5);
      }
    }
  }
}

/* ================================================================== lights */

typedef struct {
  double pos[3];  /* box space: direction (infinite) or position (local) */
  double col[3];
  int infinite;
} g3light;

typedef struct {
  g3light l[8];
  int n;
  double view[3]; /* towards the viewer (box space) */
  double ambient[3];
} g3lights;

static void g3_collect_lights(const g3 *g, gui_obj *par, g3lights *L) {
  int i;
  for (i = 0; i < par->nkids && L->n < 8; i++) {
    gui_obj *c = par->kids[i];
    double p[3] = {1, 0, 1}, col[3] = {1, 1, 1};
    g3light *ls;
    int k;
    if (!c->alive || gui_is(c, "Visible", "off")) continue;
    if (c->type == GT_HGGROUP) {
      g3_collect_lights(g, c, L);
      continue;
    }
    if (c->type != GT_LIGHT) continue;
    gui_vec(c, "Position", p, 3);
    gui_color(c, "Color", col);
    ls = &L->l[L->n++];
    ls->infinite = !gui_is(c, "Style", "local");
    for (k = 0; k < 3; k++) {
      double span = g->lim[k][1] - g->lim[k][0];
      if (ls->infinite) ls->pos[k] = p[k] / span * g->box[k] * (g->rev[k] ? -1 : 1);
      else ls->pos[k] = g3_norm(g, k, p[k]);
      ls->col[k] = col[k];
    }
    if (ls->infinite) {
      double n = sqrt(ls->pos[0] * ls->pos[0] + ls->pos[1] * ls->pos[1] + ls->pos[2] * ls->pos[2]);
      if (n > 0)
        for (k = 0; k < 3; k++) ls->pos[k] /= n;
    }
  }
}

static void g3_lights_init(const g3 *g, g3lights *L) {
  int k;
  memset(L, 0, sizeof *L);
  if (g->mode3d) {
    for (k = 0; k < 3; k++) L->view[k] = g->d[k];
  } else {
    L->view[2] = 1;
  }
  L->ambient[0] = L->ambient[1] = L->ambient[2] = 1;
  gui_color(g->ax, "AmbientLightColor", L->ambient);
  g3_collect_lights(g, g->ax, L);
}

typedef struct {
  double as, ds, ss, se, scr;
} g3mat;

/* lit colour of a surface point: base colour, position and normal in box space */
static void g3_shade(const g3lights *L, const g3mat *m, const double *pos, const double *nrm, const double *base,
                     double *out) {
  double n[3], nl, i, rgb[3];
  int k, q;
  nl = sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
  if (nl < 1e-30) {
    out[0] = base[0] * m->as;
    out[1] = base[1] * m->as;
    out[2] = base[2] * m->as;
    return;
  }
  for (k = 0; k < 3; k++) n[k] = nrm[k] / nl;
  /* two-sided: reverse the normal when it faces away from the viewer */
  if (n[0] * L->view[0] + n[1] * L->view[1] + n[2] * L->view[2] < 0)
    for (k = 0; k < 3; k++) n[k] = -n[k];
  for (k = 0; k < 3; k++) rgb[k] = base[k] * m->as * L->ambient[k];
  for (q = 0; q < L->n; q++) {
    const g3light *ls = &L->l[q];
    double ld[3], ln, dn, hv[3], hn, sp;
    if (ls->infinite) {
      for (k = 0; k < 3; k++) ld[k] = ls->pos[k];
    } else {
      for (k = 0; k < 3; k++) ld[k] = ls->pos[k] - pos[k];
      ln = sqrt(ld[0] * ld[0] + ld[1] * ld[1] + ld[2] * ld[2]);
      if (ln > 0)
        for (k = 0; k < 3; k++) ld[k] /= ln;
    }
    dn = n[0] * ld[0] + n[1] * ld[1] + n[2] * ld[2];
    if (dn <= 0) continue;
    for (k = 0; k < 3; k++) rgb[k] += base[k] * ls->col[k] * m->ds * dn;
    for (k = 0; k < 3; k++) hv[k] = ld[k] + L->view[k];
    hn = sqrt(hv[0] * hv[0] + hv[1] * hv[1] + hv[2] * hv[2]);
    if (hn > 0) {
      sp = (n[0] * hv[0] + n[1] * hv[1] + n[2] * hv[2]) / hn;
      if (sp > 0) {
        sp = pow(sp, m->se) * m->ss;
        for (k = 0; k < 3; k++) rgb[k] += sp * ls->col[k];
      }
    }
  }
  (void)i;
  for (k = 0; k < 3; k++) out[k] = rgb[k] > 1 ? 1 : rgb[k];
}

/* ================================================================== surfaces and patches */

typedef struct {
  const double *v;
  oc_idx r, c;
} g3mat2;

static int g3_matrix(OV *o, g3mat2 *m) {
  if (!o || !oc_hasdata_cls(o->cls) || o->cls == OC_CHAR || oc_isempty(o)) return 0;
  m->v = o->re;
  m->r = o->r;
  m->c = o->c;
  return 1;
}

static void g3_map_color(gui_obj *ax, gui_obj *fig, double v, int scaled, const double *cl, double *rgb) {
  double t;
  OV *cm = fig ? gui_get(fig, "Colormap") : NULL;
  oc_idx n = cm && cm->c == 3 && cm->r > 0 ? cm->r : 64;
  (void)ax;
  if (!isfinite(v)) {
    rgb[0] = rgb[1] = rgb[2] = 1;
    return;
  }
  if (scaled) t = (v - cl[0]) / (cl[1] - cl[0]);
  else t = (floor(v) - 1 + 0.5) / (double)n;
  gui_colormap(fig, t, rgb);
}

/* parse FaceColor / EdgeColor: 0 none, 1 flat, 2 interp, 3 rgb, 4 auto(black edge) */
static int g3_colormode(gui_obj *o, const char *prop, double *rgb) {
  char b[16];
  OV *v = gui_get(o, prop);
  if (!v) return 0;
  if (v->cls == OC_CHAR) {
    gui_strp(o, prop, b, sizeof b);
    if (gui_ieq(b, "none")) return 0;
    if (gui_ieq(b, "flat")) return 1;
    if (gui_ieq(b, "interp")) return 2;
    if (gui_ieq(b, "texturemap")) return 1;
    if (gui_ieq(b, "auto")) return 4;
    return 0;
  }
  if (gui_color(o, prop, rgb)) return 3;
  return 0;
}

typedef struct {
  double depth;
  int idx;
} g3sortkey;

static int g3_cmp_depth(const void *a, const void *b) {
  double d = ((const g3sortkey *)b)->depth - ((const g3sortkey *)a)->depth; /* far first */
  return d < 0 ? -1 : d > 0 ? 1 : 0;
}

/* draw one polyline (screen space, with depth/colour) in the scene, honouring the dash pattern */
static void g3_dashed(gscene *sc, const double *a, const double *b, int style, double width, double alpha, double bias,
                      double *phase) {
  double dx = b[0] - a[0], dy = b[1] - a[1], len = hypot(dx, dy), pos = 0;
  double pat_on, pat_off;
  if (style <= 0) {
    gsc_line(sc, a, b, width, alpha, bias);
    return;
  }
  if (style == 1) {
    pat_on = 4.5 * width + 2;
    pat_off = 2.5 * width + 2;
  } else if (style == 2) {
    pat_on = 1.0 * width;
    pat_off = 2.0 * width + 1;
  } else {
    pat_on = 4.0 * width + 2;
    pat_off = 2.0 * width + 2;
  }
  while (pos < len) {
    double cyc = pat_on + pat_off, ph = fmod(*phase, cyc), seg;
    int on = ph < pat_on;
    seg = on ? pat_on - ph : cyc - ph;
    if (seg > len - pos) seg = len - pos;
    if (on) {
      double t0 = pos / len, t1 = (pos + seg) / len, p[6], q[6];
      int k;
      for (k = 0; k < 6; k++) {
        p[k] = a[k] + (b[k] - a[k]) * t0;
        q[k] = a[k] + (b[k] - a[k]) * t1;
      }
      gsc_line(sc, p, q, width, alpha, bias);
    }
    pos += seg;
    *phase += seg;
  }
}

static void g3_surface(const g3 *g, gscene *sc, gui_obj *sf, const g3lights *L, int pass_alpha) {
  gui_obj *ax = g->ax, *fig = gui_figure_of(ax);
  g3mat2 X, Y, Z, C;
  OV *xo = gui_get(sf, "XData"), *yo = gui_get(sf, "YData"), *zo = gui_get(sf, "ZData"), *co = gui_get(sf, "CData");
  oc_idx nr, nc, i, j;
  double cl[2], frgb[3] = {1, 1, 1}, ergb[3] = {0, 0, 0}, alpha = gui_num(sf, "FaceAlpha", 1),
         ealpha = gui_num(sf, "EdgeAlpha", 1);
  int fm, em, scaled = !gui_is(sf, "CDataMapping", "direct"), light_f, light_e, flat_light, s = (int)g->s;
  double *P, *V, *Cc, *Nv, *Sx, *Sy, *Dp;
  g3mat m;
  double lw;
  int ls;
  char lb[16];
  (void)s;
  if (!g3_matrix(zo, &Z)) return;
  nr = Z.r;
  nc = Z.c;
  if (nr < 2 || nc < 2) {
    if (!(nr >= 1 && nc >= 1)) return;
  }
  if (alpha < 0.999 && !pass_alpha) return;
  if (alpha >= 0.999 && pass_alpha) {
    if (!(ealpha < 0.999)) return;
  }
  P = (double *)oc_malloc(sizeof(double) * (size_t)nr * (size_t)nc * 3);
  Sx = (double *)oc_malloc(sizeof(double) * (size_t)nr * (size_t)nc * 3);
  Sy = Sx + (size_t)nr * (size_t)nc;
  Dp = Sy + (size_t)nr * (size_t)nc;
  V = (double *)oc_malloc(sizeof(double) * (size_t)nr * (size_t)nc * 3); /* base vertex colours */
  Cc = (double *)oc_malloc(sizeof(double) * (size_t)nr * (size_t)nc * 3); /* lit vertex colours */
  Nv = (double *)oc_calloc((size_t)nr * (size_t)nc * 3, sizeof(double));
  if (!g3_matrix(xo, &X)) X.v = NULL;
  if (!g3_matrix(yo, &Y)) Y.v = NULL;
  if (!g3_matrix(co, &C)) C = Z;
  gui_clim(ax, cl);
  for (j = 0; j < nc; j++)
    for (i = 0; i < nr; i++) {
      size_t q = (size_t)j * (size_t)nr + (size_t)i;
      double xv, yv, zv = Z.v[q], px, py, dp, b[3];
      if (X.v) {
        if (X.r == nr && X.c == nc) xv = X.v[q];
        else if (X.r * X.c == nc) xv = X.v[j];
        else if (X.r * X.c == nr * nc) xv = X.v[q];
        else xv = (double)(j + 1);
      } else
        xv = (double)(j + 1);
      if (Y.v) {
        if (Y.r == nr && Y.c == nc) yv = Y.v[q];
        else if (Y.r * Y.c == nr) yv = Y.v[i];
        else if (Y.r * Y.c == nr * nc) yv = Y.v[q];
        else yv = (double)(i + 1);
      } else
        yv = (double)(i + 1);
      if (g->mode3d) {
        b[0] = g3_norm(g, 0, xv);
        b[1] = g3_norm(g, 1, yv);
        b[2] = g3_norm(g, 2, zv);
        P[q * 3] = b[0];
        P[q * 3 + 1] = b[1];
        P[q * 3 + 2] = b[2];
        if (isfinite(b[0]) && isfinite(b[1]) && isfinite(b[2])) g3_boxproj(g, b, &px, &py, &dp);
        else px = py = dp = NAN;
      } else {
        P[q * 3] = xv;
        P[q * 3 + 1] = yv;
        P[q * 3 + 2] = zv;
        if (isfinite(xv) && isfinite(yv) && isfinite(zv)) g3_project(g, xv, yv, zv, &px, &py, &dp);
        else px = py = dp = NAN;
      }
      Sx[q] = px;
      Sy[q] = py;
      Dp[q] = dp;
      {
        double cv0 = (C.r == nr && C.c == nc) ? C.v[q] : zv;
        g3_map_color(ax, fig, cv0, scaled, cl, &V[q * 3]);
        if (!(C.r == nr && C.c == nc) || !isfinite(cv0)) {
          if (!isfinite(cv0)) V[q * 3] = V[q * 3 + 1] = V[q * 3 + 2] = NAN;
        }
      }
    }
  fm = g3_colormode(sf, "FaceColor", frgb);
  em = g3_colormode(sf, "EdgeColor", ergb);
  if (em == 4) {
    em = 3;
    ergb[0] = ergb[1] = ergb[2] = 0;
  }
  gui_strp(sf, "FaceLighting", lb, sizeof lb);
  light_f = L->n > 0 && (gui_ieq(lb, "flat") || gui_ieq(lb, "gouraud"));
  flat_light = gui_ieq(lb, "flat");
  gui_strp(sf, "EdgeLighting", lb, sizeof lb);
  light_e = L->n > 0 && (gui_ieq(lb, "flat") || gui_ieq(lb, "gouraud"));
  m.as = gui_num(sf, "AmbientStrength", 0.3);
  m.ds = gui_num(sf, "DiffuseStrength", 0.6);
  m.ss = gui_num(sf, "SpecularStrength", 0.9);
  m.se = gui_num(sf, "SpecularExponent", 10);
  m.scr = gui_num(sf, "SpecularColorReflectance", 1);
  /* vertex normals (box space; in 2-D mode the data space) */
  if (light_f || light_e) {
    for (j = 0; j + 1 < nc; j++)
      for (i = 0; i + 1 < nr; i++) {
        size_t q00 = (size_t)j * (size_t)nr + (size_t)i, q10 = q00 + 1, q01 = q00 + (size_t)nr, q11 = q01 + 1;
        const double *a = P + q00 * 3, *b = P + q11 * 3, *c = P + q10 * 3, *d = P + q01 * 3;
        double d1[3], d2[3], n[3];
        int k;
        for (k = 0; k < 3; k++) {
          d1[k] = b[k] - a[k];
          d2[k] = d[k] - c[k];
        }
        n[0] = d1[1] * d2[2] - d1[2] * d2[1];
        n[1] = d1[2] * d2[0] - d1[0] * d2[2];
        n[2] = d1[0] * d2[1] - d1[1] * d2[0];
        if (!(isfinite(n[0]) && isfinite(n[1]) && isfinite(n[2]))) continue;
        {
          double nn = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
          if (nn > 0)
            for (k = 0; k < 3; k++) n[k] /= nn;
        }
        for (k = 0; k < 3; k++) {
          Nv[q00 * 3 + k] += n[k];
          Nv[q10 * 3 + k] += n[k];
          Nv[q01 * 3 + k] += n[k];
          Nv[q11 * 3 + k] += n[k];
        }
      }
  }
  for (j = 0; j < nc; j++)
    for (i = 0; i < nr; i++) {
      size_t q = (size_t)j * (size_t)nr + (size_t)i;
      if (light_f && !flat_light && isfinite(V[q * 3])) g3_shade(L, &m, P + q * 3, Nv + q * 3, V + q * 3, Cc + q * 3);
      else
        for (int k = 0; k < 3; k++) Cc[q * 3 + k] = V[q * 3 + k];
    }
  /* faces */
  if (fm != 0 && nr >= 2 && nc >= 2 && (pass_alpha ? alpha < 0.999 : alpha >= 0.999)) {
    size_t nf = (size_t)(nr - 1) * (size_t)(nc - 1), f;
    g3sortkey *order = NULL;
    if (pass_alpha) {
      order = (g3sortkey *)oc_malloc(sizeof(g3sortkey) * nf);
      for (f = 0; f < nf; f++) {
        size_t jj = f / (size_t)(nr - 1), ii = f % (size_t)(nr - 1), q00 = jj * (size_t)nr + ii;
        order[f].idx = (int)f;
        order[f].depth = (Dp[q00] + Dp[q00 + 1] + Dp[q00 + (size_t)nr] + Dp[q00 + (size_t)nr + 1]) / 4;
        if (!isfinite(order[f].depth)) order[f].depth = 1e30;
      }
      qsort(order, nf, sizeof(g3sortkey), g3_cmp_depth);
    }
    for (f = 0; f < nf; f++) {
      size_t ff = order ? (size_t)order[f].idx : f, jj = ff / (size_t)(nr - 1), ii = ff % (size_t)(nr - 1);
      size_t q[4];
      double vt[4][6], fcol[3];
      int k, ok = 1;
      q[0] = jj * (size_t)nr + ii;
      q[1] = q[0] + (size_t)nr;
      q[2] = q[1] + 1;
      q[3] = q[0] + 1;
      for (k = 0; k < 4; k++)
        if (!isfinite(Sx[q[k]]) || !isfinite(Sy[q[k]]) || !isfinite(Dp[q[k]])) ok = 0;
      if (!ok) continue;
      /* flat colour: CData of the face's first vertex (row i, column j) */
      for (k = 0; k < 3; k++) fcol[k] = fm == 3 ? frgb[k] : V[q[0] * 3 + k];
      if (fm == 1 && !isfinite(fcol[0])) continue;
      if (fm == 2 && !(isfinite(V[q[0] * 3]) && isfinite(V[q[1] * 3]) && isfinite(V[q[2] * 3]) && isfinite(V[q[3] * 3])))
        continue;
      if (fm == 3 || fm == 1) {
        if (light_f) {
          double cen[3] = {0, 0, 0}, nf3[3] = {0, 0, 0}, out[3];
          for (k = 0; k < 4; k++) {
            int a;
            for (a = 0; a < 3; a++) {
              cen[a] += P[q[k] * 3 + a] / 4;
              nf3[a] += Nv[q[k] * 3 + a];
            }
          }
          g3_shade(L, &m, cen, nf3, fcol, out);
          for (k = 0; k < 3; k++) fcol[k] = out[k];
        }
      }
      for (k = 0; k < 4; k++) {
        vt[k][0] = Sx[q[k]];
        vt[k][1] = Sy[q[k]];
        vt[k][2] = Dp[q[k]];
        if (fm == 2) {
          vt[k][3] = Cc[q[k] * 3];
          vt[k][4] = Cc[q[k] * 3 + 1];
          vt[k][5] = Cc[q[k] * 3 + 2];
        } else {
          vt[k][3] = fcol[0];
          vt[k][4] = fcol[1];
          vt[k][5] = fcol[2];
        }
      }
      gsc_tri(sc, vt[0], vt[1], vt[2], alpha, 0);
      gsc_tri(sc, vt[0], vt[2], vt[3], alpha, 0);
    }
    free(order);
  }
  /* edges */
  lw = gui_num(sf, "LineWidth", 0.5) * (96.0 / 72.0) * g->s;
  if (lw < 0.9 * g->s) lw = 0.9 * g->s;
  ls = gui_linestyle(sf);
  gui_strp(sf, "MeshStyle", lb, sizeof lb);
  if (em != 0 && ls >= 0 && (pass_alpha ? ealpha < 0.999 : ealpha >= 0.999)) {
    int rows_on = !gui_ieq(lb, "column"), cols_on = !gui_ieq(lb, "row");
    for (j = 0; j < nc; j++) {
      double phase = 0;
      for (i = 0; i + 1 < nr && cols_on; i++) {
        size_t q0 = (size_t)j * (size_t)nr + (size_t)i, q1 = q0 + 1;
        double a[6], b[6];
        int k;
        if (!(isfinite(Sx[q0]) && isfinite(Sx[q1]) && isfinite(Sy[q0]) && isfinite(Sy[q1]))) continue;
        a[0] = Sx[q0]; a[1] = Sy[q0]; a[2] = Dp[q0];
        b[0] = Sx[q1]; b[1] = Sy[q1]; b[2] = Dp[q1];
        for (k = 0; k < 3; k++) {
          double c0 = em == 3 ? ergb[k] : (light_e && em == 2) ? Cc[q0 * 3 + k] : V[q0 * 3 + k];
          double c1 = em == 3 ? ergb[k] : em == 1 ? c0 : (light_e ? Cc[q1 * 3 + k] : V[q1 * 3 + k]);
          a[3 + k] = c0;
          b[3 + k] = c1;
        }
        if (!isfinite(a[3]) || !isfinite(b[3])) continue;
        g3_dashed(sc, a, b, ls, lw, ealpha, 0.004, &phase);
      }
    }
    for (i = 0; i < nr && rows_on; i++) {
      double phase = 0;
      for (j = 0; j + 1 < nc; j++) {
        size_t q0 = (size_t)j * (size_t)nr + (size_t)i, q1 = q0 + (size_t)nr;
        double a[6], b[6];
        int k;
        if (!(isfinite(Sx[q0]) && isfinite(Sx[q1]) && isfinite(Sy[q0]) && isfinite(Sy[q1]))) continue;
        a[0] = Sx[q0]; a[1] = Sy[q0]; a[2] = Dp[q0];
        b[0] = Sx[q1]; b[1] = Sy[q1]; b[2] = Dp[q1];
        for (k = 0; k < 3; k++) {
          double c0 = em == 3 ? ergb[k] : (light_e && em == 2) ? Cc[q0 * 3 + k] : V[q0 * 3 + k];
          double c1 = em == 3 ? ergb[k] : em == 1 ? c0 : (light_e ? Cc[q1 * 3 + k] : V[q1 * 3 + k]);
          a[3 + k] = c0;
          b[3 + k] = c1;
        }
        if (!isfinite(a[3]) || !isfinite(b[3])) continue;
        g3_dashed(sc, a, b, ls, lw, ealpha, 0.004, &phase);
      }
    }
  }
  /* markers */
  {
    char mb[16];
    gui_strp(sf, "Marker", mb, sizeof mb);
    if (!pass_alpha && mb[0] && !gui_ieq(mb, "none")) {
      double msz = gui_num(sf, "MarkerSize", 6) * (96.0 / 72.0) * g->s, mc[3] = {0, 0, 0};
      gui_color(sf, "MarkerEdgeColor", mc);
      for (j = 0; j < nc; j++)
        for (i = 0; i < nr; i++) {
          size_t q = (size_t)j * (size_t)nr + (size_t)i;
          double a[6], b[6];
          if (!isfinite(Sx[q]) || !isfinite(Sy[q])) continue;
          a[0] = Sx[q] - msz / 2; a[1] = Sy[q]; a[2] = Dp[q] - 0.006;
          b[0] = Sx[q] + msz / 2; b[1] = Sy[q]; b[2] = Dp[q] - 0.006;
          a[3] = b[3] = mc[0]; a[4] = b[4] = mc[1]; a[5] = b[5] = mc[2];
          gsc_line(sc, a, b, msz, 1, 0);
        }
    }
  }
  free(P);
  free(Sx);
  free(V);
  free(Cc);
  free(Nv);
}

/* plain lines (also plot3) into the scene */
static void g3_line(const g3 *g, gscene *sc, gui_obj *ln) {
  OV *X = gui_get(ln, "XData"), *Y = gui_get(ln, "YData"), *Z = gui_get(ln, "ZData");
  double c[3] = {0, 0.447, 0.741}, lw, phase = 0, prev[6];
  oc_idx n, k;
  int ls, have = 0;
  char mb[16];
  if (!Y || !oc_hasdata_cls(Y->cls) || oc_isempty(Y)) return;
  n = oc_numel(Y);
  if (X && oc_hasdata_cls(X->cls) && oc_numel(X) < n) n = oc_numel(X);
  gui_color(ln, "Color", c);
  lw = gui_num(ln, "LineWidth", 0.5) * (96.0 / 72.0) * g->s;
  if (lw < 0.9 * g->s) lw = 0.9 * g->s;
  ls = gui_linestyle(ln);
  gui_strp(ln, "Marker", mb, sizeof mb);
  for (k = 0; k < n; k++) {
    double xv = X && oc_hasdata_cls(X->cls) ? X->re[k] : (double)(k + 1), yv = Y->re[k],
           zv = Z && oc_hasdata_cls(Z->cls) && k < oc_numel(Z) ? Z->re[k] : 0, p[6];
    g3_project(g, xv, yv, zv, &p[0], &p[1], &p[2]);
    p[3] = c[0];
    p[4] = c[1];
    p[5] = c[2];
    if (!(isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]))) {
      have = 0;
      continue;
    }
    if (have && ls >= 0) g3_dashed(sc, prev, p, ls, lw, 1, 0.003, &phase);
    if (mb[0] && !gui_ieq(mb, "none")) {
      double ms = gui_num(ln, "MarkerSize", 6) * (96.0 / 72.0) * g->s, a[6], b[6], mc[3];
      if (!gui_color(ln, "MarkerEdgeColor", mc)) memcpy(mc, c, sizeof mc);
      a[0] = p[0] - ms / 2; a[1] = p[1]; a[2] = p[2] - 0.006;
      b[0] = p[0] + ms / 2; b[1] = p[1]; b[2] = p[2] - 0.006;
      a[3] = b[3] = mc[0]; a[4] = b[4] = mc[1]; a[5] = b[5] = mc[2];
      gsc_line(sc, a, b, ms * 0.8, 1, 0);
    }
    memcpy(prev, p, sizeof p);
    have = 1;
  }
}

/* patches in the scene: XData/YData/ZData columns or Faces/Vertices, flat / interp / RGB colours */
static void g3_patch(const g3 *g, gscene *sc, gui_obj *pa, const g3lights *L, int pass_alpha) {
  gui_obj *fig = gui_figure_of(g->ax);
  OV *X = gui_get(pa, "XData"), *Y = gui_get(pa, "YData"), *Z = gui_get(pa, "ZData"), *F = gui_get(pa, "Faces"),
     *Vt = gui_get(pa, "Vertices"), *Cd = gui_get(pa, "CData");
  double cl[2], frgb[3] = {0, 0, 0}, ergb[3] = {0, 0, 0}, alpha = gui_num(pa, "FaceAlpha", 1),
         ealpha = gui_num(pa, "EdgeAlpha", 1), lw;
  int fm, em, scaled = !gui_is(pa, "CDataMapping", "direct"), ls, nface = 0, f;
  g3mat m;
  int use_fv = F && Vt && !oc_isempty(F) && !oc_isempty(Vt) && oc_hasdata_cls(F->cls) && oc_hasdata_cls(Vt->cls);
  (void)L;
  (void)m;
  if (alpha < 0.999 && !pass_alpha) return;
  if (alpha >= 0.999 && pass_alpha) {
    if (!(ealpha < 0.999)) return;
  }
  if (!use_fv && (!X || !Y || oc_isempty(X) || !oc_hasdata_cls(X->cls))) return;
  gui_clim(g->ax, cl);
  fm = g3_colormode(pa, "FaceColor", frgb);
  em = g3_colormode(pa, "EdgeColor", ergb);
  if (em == 4) {
    em = 3;
    ergb[0] = ergb[1] = ergb[2] = 0;
  }
  lw = gui_num(pa, "LineWidth", 0.5) * (96.0 / 72.0) * g->s;
  if (lw < 0.9 * g->s) lw = 0.9 * g->s;
  ls = gui_linestyle(pa);
  nface = use_fv ? (int)F->r : (int)X->c;
  for (f = 0; f < nface; f++) {
    double vx[256], vy[256], vz[256], vc[256][3];
    int nv = 0, k, ncv;
    double fcol[3], px[256][6];
    if (use_fv) {
      for (k = 0; k < F->c && nv < 256; k++) {
        double idx = F->re[(oc_idx)k * F->r + f];
        int ii;
        if (!isfinite(idx)) continue;
        ii = (int)idx - 1;
        if (ii < 0 || ii >= Vt->r) continue;
        vx[nv] = Vt->re[ii];
        vy[nv] = Vt->re[Vt->r + ii];
        vz[nv] = Vt->c > 2 ? Vt->re[2 * Vt->r + ii] : 0;
        nv++;
      }
    } else {
      oc_idx r;
      for (r = 0; r < X->r && nv < 256; r++) {
        double xv = X->re[(oc_idx)f * X->r + r];
        double yv = Y && (oc_idx)f * Y->r + r < oc_numel(Y) ? Y->re[(oc_idx)f * Y->r + r] : 0;
        double zv = Z && oc_hasdata_cls(Z->cls) && (oc_idx)f * Z->r + r < oc_numel(Z) ? Z->re[(oc_idx)f * Z->r + r] : 0;
        if (!isfinite(xv) || !isfinite(yv)) continue;
        vx[nv] = xv;
        vy[nv] = yv;
        vz[nv] = zv;
        nv++;
      }
    }
    if (nv < 2) continue;
    /* colours */
    fcol[0] = frgb[0];
    fcol[1] = frgb[1];
    fcol[2] = frgb[2];
    ncv = 0;
    if (Cd && oc_hasdata_cls(Cd->cls) && !oc_isempty(Cd)) {
      if (Cd->r == 1 && Cd->c == 3 && (fm == 1 || fm == 2) && 0) {
      }
      if (fm == 1 || em == 1) {
        double cv0;
        if (Cd->r == 1 || Cd->c == 1) cv0 = f < oc_numel(Cd) ? Cd->re[f] : Cd->re[0];
        else cv0 = Cd->re[(oc_idx)f * Cd->r];
        g3_map_color(g->ax, fig, cv0, scaled, cl, fcol);
      } else if (fm == 2) {
        for (k = 0; k < nv; k++) {
          double cv0;
          if (Cd->r == 1 || Cd->c == 1) cv0 = Cd->re[(oc_idx)(f < oc_numel(Cd) ? f : 0)];
          else cv0 = Cd->re[(oc_idx)f * Cd->r + (k < Cd->r ? k : Cd->r - 1)];
          g3_map_color(g->ax, fig, cv0, scaled, cl, vc[k]);
        }
        ncv = nv;
      }
    } else if (fm == 1 || fm == 2) {
      fcol[0] = 0;
      fcol[1] = 0.447;
      fcol[2] = 0.741;
    }
    for (k = 0; k < nv; k++) {
      double b3[3];
      if (g->mode3d) {
        b3[0] = g3_norm(g, 0, vx[k]);
        b3[1] = g3_norm(g, 1, vy[k]);
        b3[2] = g3_norm(g, 2, vz[k]);
        g3_boxproj(g, b3, &px[k][0], &px[k][1], &px[k][2]);
      } else
        g3_project(g, vx[k], vy[k], vz[k], &px[k][0], &px[k][1], &px[k][2]);
      px[k][3] = ncv ? vc[k][0] : fcol[0];
      px[k][4] = ncv ? vc[k][1] : fcol[1];
      px[k][5] = ncv ? vc[k][2] : fcol[2];
    }
    if (fm != 0 && nv >= 3 && (pass_alpha ? alpha < 0.999 : alpha >= 0.999)) {
      for (k = 1; k + 1 < nv; k++) gsc_tri(sc, px[0], px[k], px[k + 1], alpha, 0);
    }
    if (em != 0 && ls >= 0 && (pass_alpha ? ealpha < 0.999 : ealpha >= 0.999)) {
      double phase = 0;
      for (k = 0; k < nv; k++) {
        double a[6], b[6];
        int kk = (k + 1) % nv, q;
        if (nv == 2 && k == 1) break;
        if (!isfinite(px[k][0]) || !isfinite(px[kk][0])) continue;
        memcpy(a, px[k], sizeof a);
        memcpy(b, px[kk], sizeof b);
        if (em == 3)
          for (q = 0; q < 3; q++) a[3 + q] = b[3 + q] = ergb[q];
        else if (em == 1)
          for (q = 0; q < 3; q++) b[3 + q] = a[3 + q];
        g3_dashed(sc, a, b, ls, lw, ealpha, 0.003, &phase);
      }
    }
  }
}

static int g3_patch_scene(gui_obj *c);

/* ================================================================== scene driver */

static void g3_scene_children(const g3 *g, gscene *sc, gui_obj *par, const g3lights *L, int pass_alpha) {
  int i;
  for (i = 0; i < par->nkids; i++) {
    gui_obj *c = par->kids[i];
    if (!c->alive || gui_is(c, "Visible", "off") || gui_is(c, "__axlabel__", "on")) continue;
    switch (c->type) {
    case GT_SURFACE:
      g3_surface(g, sc, c, L, pass_alpha);
      break;
    case GT_PATCH:
      if (g->mode3d || g3_patch_scene(c)) g3_patch(g, sc, c, L, pass_alpha);
      break;
    case GT_LINE:
      if (!pass_alpha && g->mode3d) g3_line(g, sc, c);
      break;
    case GT_HGGROUP:
      g3_scene_children(g, sc, c, L, pass_alpha);
      break;
    default:
      break;
    }
  }
}

/* patches the 2-D painter cannot handle (interpolated colours) go through the scene renderer */
static int g3_patch_scene(gui_obj *c) { return gui_is(c, "FaceColor", "interp") || gui_is(c, "EdgeColor", "interp"); }
static int g3_has_scene(gui_obj *par, int mode3d) {
  int i;
  for (i = 0; i < par->nkids; i++) {
    gui_obj *c = par->kids[i];
    if (!c->alive || gui_is(c, "Visible", "off")) continue;
    if (c->type == GT_SURFACE) return 1;
    if (mode3d && (c->type == GT_PATCH || c->type == GT_LINE)) return 1;
    if (c->type == GT_PATCH && g3_patch_scene(c)) return 1;
    if (c->type == GT_HGGROUP && g3_has_scene(c, mode3d)) return 1;
  }
  return 0;
}
/* render every surface / patch / 3-D line of an axes into a supersampled buffer and composite it */
static void g3_render_scene(const g3 *g, gcv *cv, double x0, double y0, double x1, double y1) {
  int S = 3, px0, py0, pw, ph, save[4];
  gscene *sc;
  g3lights L;
  double area = (x1 - x0) * (y1 - y0);
  if (area > 2.5e6) S = 2;
  if (area > 9e6) S = 1;
  px0 = (int)floor(x0);
  py0 = (int)floor(y0);
  pw = (int)ceil(x1) - px0;
  ph = (int)ceil(y1) - py0;
  if (pw < 1 || ph < 1) return;
  gr_clip_push(cv, x0, y0, x1, y1, save);
  sc = gsc_new(px0, py0, pw, ph, S);
  g3_lights_init(g, &L);
  g3_scene_children(g, sc, g->ax, &L, 0);
  g3_scene_children(g, sc, g->ax, &L, 1);
  gsc_resolve(sc, cv);
  gsc_free(sc);
  gr_clip_pop(cv, save);
}

/* surfaces / flat-or-interpolated patches inside an ordinary 2-D axes (view 2) */
static void gui_paint_scene2d(gui_obj *ax, gcv *cv, double x0, double y0, double x1, double y1) {
  g3 g;
  if (!g3_has_scene(ax, 0)) return;
  g3_init(&g, ax, 0, cv->s, x0, y0, x1, y1);
  g3_render_scene(&g, cv, x0, y0, x1, y1);
}
/* ================================================================== 3-D axes */

static void g3_fmt(gui_obj *ax, int k, double v, double step, char *buf, size_t n, int idx, int log) {
  static const char *const lab[3] = {"XTickLabel", "YTickLabel", "ZTickLabel"},
                           *const mode[3] = {"XTickLabelMode", "YTickLabelMode", "ZTickLabelMode"};
  OV *lv = gui_is(ax, mode[k], "manual") ? gui_get(ax, lab[k]) : NULL;
  buf[0] = 0;
  if (lv) {
    if (lv->cls == OC_CELL && oc_numel(lv) > 0) {
      char *t = oc_to_cstr(lv->cell[idx % oc_numel(lv)]);
      snprintf(buf, n, "%s", t);
      free(t);
    } else if (lv->cls == OC_CHAR && lv->r > 0) {
      char *t = oc_row_cstr(lv, idx % lv->r);
      snprintf(buf, n, "%s", t);
      free(t);
    }
    return;
  }
  if (log) snprintf(buf, n, "10^{%d}", (int)lround(log10(v)));
  else gui_fmt_tick(v, step, buf, n);
}

static int g3_ticks(gui_obj *ax, const g3 *g, int k, double *t, double *step) {
  static const char *const tk[3] = {"XTick", "YTick", "ZTick"}, *const tm[3] = {"XTickMode", "YTickMode", "ZTickMode"};
  int n = 0, q;
  *step = 1;
  if (g->lg[k]) {
    double d;
    for (d = floor(log10(g->lim[k][0])); d <= ceil(log10(g->lim[k][1])) && n < 60; d++)
      if (pow(10, d) >= g->lim[k][0] * (1 - 1e-9) && pow(10, d) <= g->lim[k][1] * (1 + 1e-9)) t[n++] = pow(10, d);
    return n;
  }
  if (gui_is(ax, tm[k], "manual")) {
    OV *tv = gui_get(ax, tk[k]);
    if (tv && oc_hasdata_cls(tv->cls)) {
      for (q = 0; q < oc_numel(tv) && n < 64; q++) t[n++] = tv->re[q];
      *step = n > 1 ? fabs(t[1] - t[0]) : 1;
      return n;
    }
  }
  gui_nice_ticks(g->lim[k][0], g->lim[k][1], 5, t, &n, step);
  return n;
}

static void g3_text_dir(gcv *cv, gf_face *f, double fpx, const char *txt, double px, double py, double dx, double dy,
                        uint32_t col, int tex) {
  int ha = dx > 0.35 ? 0 : dx < -0.35 ? 2 : 1;
  int va = dy > 0.35 ? 0 : dy < -0.35 ? 2 : 1;
  if (tex) gr_tex(cv, f, fpx, txt, px, py, ha, va, col, 0, 0);
  else gr_text(cv, f, fpx, txt, px, py, ha, va, col, 0);
}

/* screen-space unit vector (device px, y down) of a box-space direction */
static void g3_dir2(const g3 *g, const double *o, double *dx, double *dy) {
  double sx = o[0] * g->r[0] + o[1] * g->r[1] + o[2] * g->r[2];
  double sy = o[0] * g->u[0] + o[1] * g->u[1] + o[2] * g->u[2];
  double n = hypot(sx, sy);
  if (n < 1e-9) {
    *dx = 0;
    *dy = 1;
    return;
  }
  *dx = sx / n;
  *dy = -sy / n;
}

static g3 g3_cur;
static int g3_cur_valid;

static int gui_project3d(gui_obj *ax, const double *p, double *x, double *y) {
  double dp;
  if (!g3_cur_valid || g3_cur.ax != ax || !g3_cur.mode3d) return 0;
  g3_project(&g3_cur, p[0], p[1], p[2], x, y, &dp);
  *x /= g3_cur.s;
  *y /= g3_cur.s;
  return 1;
}

static void gui_paint_axes3d(gui_obj *ax, gcv *cv) {
  static const double def_axc[3] = {0.15, 0.15, 0.15};
  double s = cv->s, x0 = ax->lx * s, y0 = ax->ly * s, x1 = (ax->lx + ax->lw) * s, y1 = (ax->ly + ax->lh) * s;
  double fpx, axc[3], ayc[3], azc[3], gcol[3], ga = gui_num(ax, "GridAlpha", 0.15);
  double lw = fmax(gui_pt(gui_num(ax, "LineWidth", 0.5), s), 0.9 * s), tl;
  double tk[3][64], step[3];
  int nt[3], k, i, visible = !gui_is(ax, "Visible", "off"), box = gui_on(ax, "Box"), nfar[3], near_[3];
  gf_face *f = gui_font(ax, &fpx);
  g3 g;
  gui_obj *lbl;
  double inset = 0.02;
  int vsave[4];
  double ix0, iy0, ix1, iy1;
  uint32_t cax, cay, caz, cgrid;
  double cen[3] = {0, 0, 0};
  (void)cen;
  ax->prx = ax->lx;
  ax->pry = ax->ly;
  ax->prw = ax->lw;
  ax->prh = ax->lh;
  fpx *= s;
  ix0 = x0 + (x1 - x0) * inset;
  ix1 = x1 - (x1 - x0) * inset;
  iy0 = y0 + (y1 - y0) * inset;
  iy1 = y1 - (y1 - y0) * inset;
  g3_init(&g, ax, 1, s, ix0, iy0, ix1, iy1);
  g3_cur = g;
  g3_cur_valid = 1;
  if (!gui_color(ax, "XColor", axc)) memcpy(axc, def_axc, sizeof axc);
  if (!gui_color(ax, "YColor", ayc)) memcpy(ayc, def_axc, sizeof ayc);
  if (!gui_color(ax, "ZColor", azc)) memcpy(azc, def_axc, sizeof azc);
  if (!gui_color(ax, "GridColor", gcol)) memcpy(gcol, def_axc, sizeof gcol);
  cax = gr_rgb(axc, 1);
  cay = gr_rgb(ayc, 1);
  caz = gr_rgb(azc, 1);
  cgrid = gr_rgb(gcol, ga);
  tl = fmax(4 * s, 0.01 * fmax(x1 - x0, y1 - y0));
  if (visible) {
    double bgc[3];
    if (gui_color(ax, "Color", bgc)) gr_fill_rect(cv, x0, y0, x1, y1, gr_rgb(bgc, 1));
  }
  if (ax->vz > 0) gr_clip_push(cv, x0 - 24 * s, y0 - 24 * s, x1 + 24 * s, y1 + 24 * s, vsave);
  for (k = 0; k < 3; k++) {
    nt[k] = g3_ticks(ax, &g, k, tk[k], &step[k]);
    near_[k] = g.d[k] > 0 ? 1 : 0; /* box side nearest to the viewer */
    nfar[k] = 1 - near_[k];
  }
  /* corners of the plot box in box space */
#define BC(a, b, c) ((double[3]){((a) ? 0.5 : -0.5) * g.box[0], ((b) ? 0.5 : -0.5) * g.box[1], ((c) ? 0.5 : -0.5) * g.box[2]})
  {
    /* the z axis stands on the screen-left vertical edge */
    int za = 0, zb = 0, best = -1;
    double bestx = INFINITY, bestd = INFINITY;
    int ca, cb;
    for (ca = 0; ca < 2; ca++)
      for (cb = 0; cb < 2; cb++) {
        double *p = BC(ca, cb, 0), px, py, dp;
        g3_boxproj(&g, p, &px, &py, &dp);
        if (px < bestx - 1e-6 || (fabs(px - bestx) <= 1e-6 && dp < bestd)) {
          bestx = px;
          bestd = dp;
          za = ca;
          zb = cb;
          best = 1;
        }
      }
    (void)best;
    {
      int xa_y = near_[1], ya_x = near_[0], fz = nfar[2];
      double pa[3], pb[3], px0, py0, px1, py1, dp, o[3], dx, dy;
      int ca2, cb2;
      uint32_t colx = cax;
      (void)colx;
      /* ---- back planes: grid lines ---- */
      if (visible) {
        /* grid lines: x ticks on the floor (along y) and on the back wall y (along z) etc. */
        int gx = gui_on(ax, "XGrid"), gy = gui_on(ax, "YGrid"), gz = gui_on(ax, "ZGrid");
        double lwg = fmax(0.8 * s, 1);
        for (k = 0; k < nt[0] && gx; k++) {
          double xb = g3_norm(&g, 0, tk[0][k]);
          if (!isfinite(xb)) continue;
          /* floor: along y at z = far z */
          pa[0] = pb[0] = xb;
          pa[1] = -0.5 * g.box[1];
          pb[1] = 0.5 * g.box[1];
          pa[2] = pb[2] = (fz ? 0.5 : -0.5) * g.box[2];
          g3_boxproj(&g, pa, &px0, &py0, &dp);
          g3_boxproj(&g, pb, &px1, &py1, &dp);
          gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lwg, 0, cgrid, 0);
          /* back wall y: along z */
          pa[1] = pb[1] = (nfar[1] ? 0.5 : -0.5) * g.box[1];
          pa[2] = -0.5 * g.box[2];
          pb[2] = 0.5 * g.box[2];
          g3_boxproj(&g, pa, &px0, &py0, &dp);
          g3_boxproj(&g, pb, &px1, &py1, &dp);
          gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lwg, 0, cgrid, 0);
        }
        for (k = 0; k < nt[1] && gy; k++) {
          double yb = g3_norm(&g, 1, tk[1][k]);
          if (!isfinite(yb)) continue;
          pa[1] = pb[1] = yb;
          pa[0] = -0.5 * g.box[0];
          pb[0] = 0.5 * g.box[0];
          pa[2] = pb[2] = (fz ? 0.5 : -0.5) * g.box[2];
          g3_boxproj(&g, pa, &px0, &py0, &dp);
          g3_boxproj(&g, pb, &px1, &py1, &dp);
          gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lwg, 0, cgrid, 0);
          pa[0] = pb[0] = (nfar[0] ? 0.5 : -0.5) * g.box[0];
          pa[2] = -0.5 * g.box[2];
          pb[2] = 0.5 * g.box[2];
          g3_boxproj(&g, pa, &px0, &py0, &dp);
          g3_boxproj(&g, pb, &px1, &py1, &dp);
          gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lwg, 0, cgrid, 0);
        }
        for (k = 0; k < nt[2] && gz; k++) {
          double zb2 = g3_norm(&g, 2, tk[2][k]);
          if (!isfinite(zb2)) continue;
          pa[2] = pb[2] = zb2;
          pa[0] = -0.5 * g.box[0];
          pb[0] = 0.5 * g.box[0];
          pa[1] = pb[1] = (nfar[1] ? 0.5 : -0.5) * g.box[1];
          g3_boxproj(&g, pa, &px0, &py0, &dp);
          g3_boxproj(&g, pb, &px1, &py1, &dp);
          gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lwg, 0, cgrid, 0);
          pa[1] = -0.5 * g.box[1];
          pb[1] = 0.5 * g.box[1];
          pa[0] = pb[0] = (nfar[0] ? 0.5 : -0.5) * g.box[0];
          g3_boxproj(&g, pa, &px0, &py0, &dp);
          g3_boxproj(&g, pb, &px1, &py1, &dp);
          gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lwg, 0, cgrid, 0);
        }
        /* minor grid is not drawn in 3-D */
      }
      /* ---- box edges (all twelve) when Box is on; back ones first ---- */
      if (visible && box) {
        int e;
        for (e = 0; e < 12; e++) {
          int axis = e / 4, o1 = (e % 4) & 1, o2 = ((e % 4) >> 1) & 1, a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
          double p0b[3], p1b[3], ax0, ay0, ax1, ay1, dd;
          p0b[axis] = -0.5 * g.box[axis];
          p1b[axis] = 0.5 * g.box[axis];
          p0b[a1] = p1b[a1] = (o1 ? 0.5 : -0.5) * g.box[a1];
          p0b[a2] = p1b[a2] = (o2 ? 0.5 : -0.5) * g.box[a2];
          g3_boxproj(&g, p0b, &ax0, &ay0, &dd);
          g3_boxproj(&g, p1b, &ax1, &ay1, &dd);
          gr_polyline(cv, (double[]){ax0, ax1}, (double[]){ay0, ay1}, 2, lw, 0, axis == 0 ? cax : axis == 1 ? cay : caz, 0);
        }
      }
      /* ---- content ---- */
      {
        int save[4], sv2[4];
        g3_render_scene(&g, cv, x0, y0, x1, y1);
        /* text objects positioned in data space */
        gr_clip_push(cv, x0, y0, x1, y1, save);
        for (i = 0; i < ax->nkids; i++) {
          gui_obj *c = ax->kids[i];
          if (!c->alive || c->type != GT_TEXT || gui_is(c, "Visible", "off") || gui_is(c, "__axlabel__", "on")) continue;
          if (gui_is(c, "Clipping", "off")) {
            gr_clip_push(cv, 0, 0, cv->w, cv->h, sv2);
            gui_paint_text_obj(ax, c, cv);
            gr_clip_pop(cv, sv2);
          } else
            gui_paint_text_obj(ax, c, cv);
        }
        gr_clip_pop(cv, save);
      }
      if (!visible) goto labels3;
      /* ---- axis lines ---- */
      {
        double ptA[3], ptB[3], mid[3];
        double xo[3], yo[3], zo[3], ldx, ldy;
        double maxw[3] = {0, 0, 0}, maxh[3] = {0, 0, 0};
        char buf[64];
        double tick_dir_in[3];
        (void)tick_dir_in;
        /* x axis: y near, z far */
        ptA[0] = -0.5 * g.box[0];
        ptB[0] = 0.5 * g.box[0];
        ptA[1] = ptB[1] = (xa_y ? 0.5 : -0.5) * g.box[1];
        ptA[2] = ptB[2] = (fz ? 0.5 : -0.5) * g.box[2];
        g3_boxproj(&g, ptA, &px0, &py0, &dp);
        g3_boxproj(&g, ptB, &px1, &py1, &dp);
        gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lw, 0, cax, 0);
        xo[0] = 0;
        xo[1] = xa_y ? 1 : -1;
        xo[2] = 0;
        g3_dir2(&g, xo, &dx, &dy);
        for (k = 0; k < nt[0]; k++) {
          double xb = g3_norm(&g, 0, tk[0][k]), tx, ty, tdp, tin[3], ix, iy;
          if (!isfinite(xb)) continue;
          ptA[0] = xb;
          g3_boxproj(&g, ptA, &tx, &ty, &tdp);
          tin[0] = 0;
          tin[1] = xa_y ? -1 : 1;
          tin[2] = 0;
          g3_dir2(&g, tin, &ix, &iy);
          gr_polyline(cv, (double[]){tx, tx + ix * tl}, (double[]){ty, ty + iy * tl}, 2, lw, 0, cax, 0);
          g3_fmt(ax, 0, tk[0][k], step[0], buf, sizeof buf, k, g.lg[0]);
          g3_text_dir(cv, f, fpx, buf, tx + dx * (tl * 0 + 5 * s), ty + dy * (5 * s), dx, dy, cax, g.lg[0]);
          {
            double w = gr_tex(cv, f, fpx, buf, 0, 0, 0, 0, 0, 0, 1);
            if (w > maxw[0]) maxw[0] = w;
          }
        }
        maxh[0] = gf_ascent(f, fpx) + gf_descent(f, fpx);
        /* y axis: x near, z far */
        ptA[1] = -0.5 * g.box[1];
        ptB[1] = 0.5 * g.box[1];
        ptA[0] = ptB[0] = (ya_x ? 0.5 : -0.5) * g.box[0];
        ptA[2] = ptB[2] = (fz ? 0.5 : -0.5) * g.box[2];
        g3_boxproj(&g, ptA, &px0, &py0, &dp);
        g3_boxproj(&g, ptB, &px1, &py1, &dp);
        gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lw, 0, cay, 0);
        yo[0] = ya_x ? 1 : -1;
        yo[1] = 0;
        yo[2] = 0;
        g3_dir2(&g, yo, &ldx, &ldy);
        for (k = 0; k < nt[1]; k++) {
          double yb = g3_norm(&g, 1, tk[1][k]), tx, ty, tdp, tin[3], ix, iy;
          if (!isfinite(yb)) continue;
          ptA[1] = yb;
          g3_boxproj(&g, ptA, &tx, &ty, &tdp);
          tin[0] = ya_x ? -1 : 1;
          tin[1] = 0;
          tin[2] = 0;
          g3_dir2(&g, tin, &ix, &iy);
          gr_polyline(cv, (double[]){tx, tx + ix * tl}, (double[]){ty, ty + iy * tl}, 2, lw, 0, cay, 0);
          g3_fmt(ax, 1, tk[1][k], step[1], buf, sizeof buf, k, g.lg[1]);
          g3_text_dir(cv, f, fpx, buf, tx + ldx * 5 * s, ty + ldy * 5 * s, ldx, ldy, cay, g.lg[1]);
          {
            double w = gr_tex(cv, f, fpx, buf, 0, 0, 0, 0, 0, 0, 1);
            if (w > maxw[1]) maxw[1] = w;
          }
        }
        maxh[1] = maxh[0];
        /* z axis on the left vertical edge */
        ptA[0] = ptB[0] = (za ? 0.5 : -0.5) * g.box[0];
        ptA[1] = ptB[1] = (zb ? 0.5 : -0.5) * g.box[1];
        ptA[2] = -0.5 * g.box[2];
        ptB[2] = 0.5 * g.box[2];
        g3_boxproj(&g, ptA, &px0, &py0, &dp);
        g3_boxproj(&g, ptB, &px1, &py1, &dp);
        gr_polyline(cv, (double[]){px0, px1}, (double[]){py0, py1}, 2, lw, 0, caz, 0);
        zo[0] = za ? 1 : -1;
        zo[1] = zb ? 1 : -1;
        zo[2] = 0;
        {
          double zdx, zdy, zl;
          g3_dir2(&g, zo, &zdx, &zdy);
          zl = zdx >= 0 ? 1 : -1;
          (void)zl;
          for (k = 0; k < nt[2]; k++) {
            double zb2 = g3_norm(&g, 2, tk[2][k]), tx, ty, tdp, tin[3], ix, iy;
            if (!isfinite(zb2)) continue;
            ptA[2] = zb2;
            g3_boxproj(&g, ptA, &tx, &ty, &tdp);
            tin[0] = za ? -1 : 1;
            tin[1] = zb ? -1 : 1;
            tin[2] = 0;
            g3_dir2(&g, tin, &ix, &iy);
            gr_polyline(cv, (double[]){tx, tx + ix * tl}, (double[]){ty, ty + iy * tl}, 2, lw, 0, caz, 0);
            g3_fmt(ax, 2, tk[2][k], step[2], buf, sizeof buf, k, g.lg[2]);
            /* Octave keeps z labels beside the axis: right aligned, vertically centred */
            if (zdx >= 0) gr_tex(cv, f, fpx, buf, tx + 6 * s, ty, 0, 1, caz, 0, 0);
            else gr_tex(cv, f, fpx, buf, tx - 6 * s, ty, 2, 1, caz, 0, 0);
            {
              double w = gr_tex(cv, f, fpx, buf, 0, 0, 0, 0, 0, 0, 1);
              if (w > maxw[2]) maxw[2] = w;
            }
          }
          maxh[2] = maxh[0];
          /* axis labels */
          {
            double lfpx = fpx * gui_num(ax, "LabelFontSizeMultiplier", 1.1);
            for (k = 0; k < 3; k++) {
              static const char *const props[3] = {"XLabel", "YLabel", "ZLabel"};
              char *t;
              double c[3], mx, my, mdp, edge[3], ox, oy, lwid, lhei, dist;
              gf_face *lf;
              uint32_t colr = k == 0 ? cax : k == 1 ? cay : caz;
              lbl = gui_label_obj(ax, props[k]);
              if (!lbl || !lbl->alive || gui_is(lbl, "Visible", "off")) continue;
              t = gui_label_text(lbl);
              if (!t[0]) {
                free(t);
                continue;
              }
              lf = gf_get(gui_strp(lbl, "FontName", (char[64]){0}, 64), gui_is(lbl, "FontWeight", "bold"));
              if (gui_color(lbl, "Color", c)) colr = gr_rgb(c, 1);
              if (gui_get(lbl, "FontSize") && gui_is(lbl, "__fontsizeset__", "on"))
                lfpx = gui_pt(gui_num(lbl, "FontSize", 10), s);
              lwid = gr_tex(cv, lf, lfpx, t, 0, 0, 0, 0, 0, 0, 1);
              lhei = gf_ascent(lf, lfpx) + gf_descent(lf, lfpx);
              if (k == 0) {
                edge[0] = 0;
                edge[1] = (xa_y ? 0.5 : -0.5) * g.box[1];
                edge[2] = (fz ? 0.5 : -0.5) * g.box[2];
                ox = dx;
                oy = dy;
              } else if (k == 1) {
                edge[0] = (ya_x ? 0.5 : -0.5) * g.box[0];
                edge[1] = 0;
                edge[2] = (fz ? 0.5 : -0.5) * g.box[2];
                ox = ldx;
                oy = ldy;
              } else {
                edge[0] = (za ? 0.5 : -0.5) * g.box[0];
                edge[1] = (zb ? 0.5 : -0.5) * g.box[1];
                edge[2] = 0;
                ox = zdx >= 0 ? 1 : -1;
                oy = 0;
              }
              g3_boxproj(&g, edge, &mx, &my, &mdp);
              if (k == 2) {
                dist = 6 * s + maxw[2] + 8 * s + gf_descent(lf, lfpx) + lhei / 2;
                gr_tex(cv, lf, lfpx, t, mx + ox * dist, my, 1, 1, colr, 1, 0);
              } else {
                double hw = fabs(ox) * maxw[k] + fabs(oy) * maxh[k];
                dist = 5 * s + hw + 8 * s + (fabs(ox) * lwid + fabs(oy) * lhei) / 2;
                gr_tex(cv, lf, lfpx, t, mx + ox * dist, my + oy * dist, 1, 1, colr, 0, 0);
              }
              free(t);
            }
          }
        }
      }
    }
  }
labels3:
  if (ax->vz > 0) gr_clip_pop(cv, vsave);
  g3_cur_valid = 0;
  {
    double tfpx = fpx * gui_num(ax, "TitleFontSizeMultiplier", 1.1);
    lbl = gui_label_obj(ax, "Title");
    if (lbl && lbl->alive && !gui_is(lbl, "Visible", "off")) {
      char *t = gui_label_text(lbl);
      double c[3];
      gf_face *lf = gf_get(gui_strp(lbl, "FontName", (char[64]){0}, 64),
                           gui_is(lbl, "FontWeight", "bold") || gui_is(ax, "TitleFontWeight", "bold"));
      if (!gui_color(lbl, "Color", c)) memcpy(c, axc, sizeof c);
      if (gui_get(lbl, "FontSize") && gui_is(lbl, "__fontsizeset__", "on")) tfpx = gui_pt(gui_num(lbl, "FontSize", 10), s);
      if (t[0]) gr_tex(cv, lf, tfpx, t, (x0 + x1) / 2, y0 - 6 * s, 1, 2, gr_rgb(c, 1), 0, 0);
      free(t);
    }
  }
  for (i = 0; i < ax->nkids; i++)
    if (ax->kids[i]->alive && ax->kids[i]->type == GT_LEGEND && !gui_is(ax->kids[i], "Visible", "off"))
      gui_paint_legend(ax, ax->kids[i], cv);
}
