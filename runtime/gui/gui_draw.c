/*
 * gui_draw.c - software rasteriser (anti-aliased polygons, strokes, text) and the
 * painting of every Handle Graphics object: figures, panels, uicontrols, axes, lines,
 * patches, images, text and legends.
 */

/* ================================================================== raster core */

#define GR_SUB 16 /* vertical sub-scanlines per pixel row */

typedef struct {
  double x0, y0, x1, y1; /* y0 < y1 */
  double dxdy;
  int dir;
} gr_edge;

static gr_edge *gr_E;
static int gr_nE, gr_cE;
static float *gr_acc, *gr_dif;
static int gr_cacc;
static int *gr_act;
static int gr_cact;
static double *gr_xs;
static int *gr_ws;

static uint32_t gr_rgb(const double *c, double alpha) {
  int r = (int)lround(fmin(fmax(c[0], 0), 1) * 255), g = (int)lround(fmin(fmax(c[1], 0), 1) * 255),
      b = (int)lround(fmin(fmax(c[2], 0), 1) * 255), a = (int)lround(fmin(fmax(alpha, 0), 1) * 255);
  return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static uint32_t gr_mix(uint32_t a, uint32_t b, double t) {
  int k, r = 0;
  uint32_t out = 0;
  if (t <= 0) return a;
  if (t >= 1) return b;
  for (k = 0; k < 32; k += 8) {
    double ca = (double)((a >> k) & 255), cb = (double)((b >> k) & 255);
    r = (int)lround(ca + (cb - ca) * t);
    out |= (uint32_t)r << k;
  }
  return out;
}

static inline void gr_blend(uint32_t *d, uint32_t c, double cov) {
  double a = ((c >> 24) & 255) / 255.0 * cov;
  uint32_t v;
  int dr, dg, db;
  if (a <= 0.002) return;
  if (a >= 0.998) {
    *d = c | 0xFF000000u;
    return;
  }
  v = *d;
  dr = (int)((v >> 16) & 255);
  dg = (int)((v >> 8) & 255);
  db = (int)(v & 255);
  dr += (int)lround(((int)((c >> 16) & 255) - dr) * a);
  dg += (int)lround(((int)((c >> 8) & 255) - dg) * a);
  db += (int)lround(((int)(c & 255) - db) * a);
  *d = 0xFF000000u | ((uint32_t)dr << 16) | ((uint32_t)dg << 8) | (uint32_t)db;
}

static void gr_clip_push(gcv *cv, double x0, double y0, double x1, double y1, int *save) {
  int a = (int)floor(x0), b = (int)floor(y0), c = (int)ceil(x1), d = (int)ceil(y1);
  save[0] = cv->cx0;
  save[1] = cv->cy0;
  save[2] = cv->cx1;
  save[3] = cv->cy1;
  if (a > cv->cx0) cv->cx0 = a;
  if (b > cv->cy0) cv->cy0 = b;
  if (c < cv->cx1) cv->cx1 = c;
  if (d < cv->cy1) cv->cy1 = d;
  if (cv->cx1 < cv->cx0) cv->cx1 = cv->cx0;
  if (cv->cy1 < cv->cy0) cv->cy1 = cv->cy0;
}

static void gr_clip_pop(gcv *cv, const int *save) {
  cv->cx0 = save[0];
  cv->cy0 = save[1];
  cv->cx1 = save[2];
  cv->cy1 = save[3];
}

static void gr_edges_reset(void) { gr_nE = 0; }

static void gr_edge_add(double x0, double y0, double x1, double y1) {
  gr_edge *e;
  int dir = 1;
  if (!(isfinite(x0) && isfinite(y0) && isfinite(x1) && isfinite(y1))) return;
  if (y0 == y1) return;
  if (y0 > y1) {
    double t = x0;
    x0 = x1;
    x1 = t;
    t = y0;
    y0 = y1;
    y1 = t;
    dir = -1;
  }
  if (gr_nE == gr_cE) {
    gr_cE = gr_cE ? gr_cE * 2 : 256;
    gr_E = (gr_edge *)oc_realloc(gr_E, sizeof(gr_edge) * (size_t)gr_cE);
  }
  e = &gr_E[gr_nE++];
  e->x0 = x0;
  e->y0 = y0;
  e->x1 = x1;
  e->y1 = y1;
  e->dxdy = (x1 - x0) / (y1 - y0);
  e->dir = dir;
}

static void gr_contour(const double *x, const double *y, int n) {
  int i;
  for (i = 0; i < n; i++) gr_edge_add(x[i], y[i], x[(i + 1) % n], y[(i + 1) % n]);
}

static int gr_edge_cmp(const void *a, const void *b) {
  double d = ((const gr_edge *)a)->y0 - ((const gr_edge *)b)->y0;
  return d < 0 ? -1 : d > 0 ? 1 : 0;
}

static void gr_span(double a, double b, int x0, int x1, double w) {
  int ia, ib;
  if (a < x0) a = x0;
  if (b > x1) b = x1;
  if (b <= a) return;
  ia = (int)floor(a);
  ib = (int)floor(b);
  if (ia == ib) {
    gr_acc[ia - x0] += (float)((b - a) * w);
    return;
  }
  gr_acc[ia - x0] += (float)((ia + 1 - a) * w);
  gr_dif[ia + 1 - x0] += (float)w;
  gr_dif[ib - x0] -= (float)w;
  if (ib < x1) gr_acc[ib - x0] += (float)((b - ib) * w);
}

/* Fill the accumulated edges with the non-zero winding rule, anti-aliased. */
static void gr_fill_edges(gcv *cv, uint32_t c) {
  double ymin = 1e300, ymax = -1e300, xmin = 1e300, xmax = -1e300;
  int i, py, y0, y1, x0, x1, W, nact = 0, next = 0, s;
  if (gr_nE == 0 || ((c >> 24) & 255) == 0) return;
  for (i = 0; i < gr_nE; i++) {
    gr_edge *e = &gr_E[i];
    if (e->y0 < ymin) ymin = e->y0;
    if (e->y1 > ymax) ymax = e->y1;
    if (e->x0 < xmin) xmin = e->x0;
    if (e->x1 < xmin) xmin = e->x1;
    if (e->x0 > xmax) xmax = e->x0;
    if (e->x1 > xmax) xmax = e->x1;
  }
  y0 = (int)floor(ymin);
  y1 = (int)ceil(ymax);
  x0 = (int)floor(xmin);
  x1 = (int)ceil(xmax) + 1;
  if (y0 < cv->cy0) y0 = cv->cy0;
  if (y1 > cv->cy1) y1 = cv->cy1;
  if (x0 < cv->cx0) x0 = cv->cx0;
  if (x1 > cv->cx1) x1 = cv->cx1;
  if (y1 <= y0 || x1 <= x0) return;
  W = x1 - x0;
  if (W + 2 > gr_cacc) {
    gr_cacc = W + 64;
    gr_acc = (float *)oc_realloc(gr_acc, sizeof(float) * (size_t)gr_cacc);
    gr_dif = (float *)oc_realloc(gr_dif, sizeof(float) * (size_t)gr_cacc);
  }
  if (gr_nE > gr_cact) {
    gr_cact = gr_nE + 64;
    gr_act = (int *)oc_realloc(gr_act, sizeof(int) * (size_t)gr_cact);
    gr_xs = (double *)oc_realloc(gr_xs, sizeof(double) * (size_t)gr_cact);
    gr_ws = (int *)oc_realloc(gr_ws, sizeof(int) * (size_t)gr_cact);
  }
  qsort(gr_E, (size_t)gr_nE, sizeof(gr_edge), gr_edge_cmp);
  while (next < gr_nE && gr_E[next].y1 <= y0) next++;
  for (py = y0; py < y1; py++) {
    uint32_t *row = cv->p + (size_t)py * (size_t)cv->w;
    float run = 0;
    int any = 0;
    memset(gr_acc, 0, sizeof(float) * (size_t)(W + 1));
    memset(gr_dif, 0, sizeof(float) * (size_t)(W + 1));
    for (s = 0; s < GR_SUB; s++) {
      double sy = py + (s + 0.5) / GR_SUB;
      int k, n = 0, w = 0;
      while (next < gr_nE && gr_E[next].y0 <= sy) gr_act[nact++] = next++;
      for (k = 0; k < nact;) {
        gr_edge *e = &gr_E[gr_act[k]];
        if (e->y1 <= sy) {
          gr_act[k] = gr_act[--nact];
          continue;
        }
        if (e->y0 <= sy) {
          double xv = e->x0 + (sy - e->y0) * e->dxdy;
          int j = n++;
          while (j > 0 && gr_xs[j - 1] > xv) {
            gr_xs[j] = gr_xs[j - 1];
            gr_ws[j] = gr_ws[j - 1];
            j--;
          }
          gr_xs[j] = xv;
          gr_ws[j] = e->dir;
        }
        k++;
      }
      for (k = 0; k < n; k++) {
        int pw = w;
        w += gr_ws[k];
        if (pw != 0 && k > 0) {
          gr_span(gr_xs[k - 1], gr_xs[k], x0, x1, 1.0 / GR_SUB);
          any = 1;
        }
      }
    }
    if (!any) continue;
    for (i = 0; i < W; i++) {
      double cov;
      run += gr_dif[i];
      cov = run + gr_acc[i];
      if (cov > 0.002) gr_blend(&row[x0 + i], c, cov > 1 ? 1 : cov);
    }
  }
}

static void gr_polygon(gcv *cv, const double *x, const double *y, int n, uint32_t c) {
  if (n < 3) return;
  gr_edges_reset();
  gr_contour(x, y, n);
  gr_fill_edges(cv, c);
}

static void gr_fill_rect(gcv *cv, double x0, double y0, double x1, double y1, uint32_t c) {
  int ix0, iy0, ix1, iy1, px, py;
  if (x1 <= x0 || y1 <= y0) return;
  ix0 = (int)floor(x0);
  iy0 = (int)floor(y0);
  ix1 = (int)ceil(x1);
  iy1 = (int)ceil(y1);
  if (ix0 < cv->cx0) ix0 = cv->cx0;
  if (iy0 < cv->cy0) iy0 = cv->cy0;
  if (ix1 > cv->cx1) ix1 = cv->cx1;
  if (iy1 > cv->cy1) iy1 = cv->cy1;
  for (py = iy0; py < iy1; py++) {
    double cy = fmin(y1, py + 1.0) - fmax(y0, (double)py);
    uint32_t *row = cv->p + (size_t)py * (size_t)cv->w;
    if (cy <= 0) continue;
    for (px = ix0; px < ix1; px++) {
      double cx = fmin(x1, px + 1.0) - fmax(x0, (double)px);
      if (cx > 0) gr_blend(&row[px], c, cx * cy);
    }
  }
}

static void gr_rect_outline(gcv *cv, double x0, double y0, double x1, double y1, double bw, uint32_t c) {
  gr_fill_rect(cv, x0, y0, x1, y0 + bw, c);
  gr_fill_rect(cv, x0, y1 - bw, x1, y1, c);
  gr_fill_rect(cv, x0, y0 + bw, x0 + bw, y1 - bw, c);
  gr_fill_rect(cv, x1 - bw, y0 + bw, x1, y1 - bw, c);
}

static void gr_rr_contour(double x0, double y0, double x1, double y1, double r) {
  double xs[72], ys[72];
  int n = 0, k, q;
  double cx[4], cy[4], a0[4];
  if (r > (x1 - x0) / 2) r = (x1 - x0) / 2;
  if (r > (y1 - y0) / 2) r = (y1 - y0) / 2;
  if (r < 0.5) {
    xs[0] = x0;
    ys[0] = y0;
    xs[1] = x1;
    ys[1] = y0;
    xs[2] = x1;
    ys[2] = y1;
    xs[3] = x0;
    ys[3] = y1;
    gr_contour(xs, ys, 4);
    return;
  }
  cx[0] = x1 - r; cy[0] = y0 + r; a0[0] = -M_PI / 2;
  cx[1] = x1 - r; cy[1] = y1 - r; a0[1] = 0;
  cx[2] = x0 + r; cy[2] = y1 - r; a0[2] = M_PI / 2;
  cx[3] = x0 + r; cy[3] = y0 + r; a0[3] = M_PI;
  for (q = 0; q < 4; q++)
    for (k = 0; k <= 8; k++) {
      double a = a0[q] + (M_PI / 2) * k / 8.0;
      xs[n] = cx[q] + r * cos(a);
      ys[n] = cy[q] + r * sin(a);
      n++;
    }
  gr_contour(xs, ys, n);
}

static void gr_round_rect(gcv *cv, double x0, double y0, double x1, double y1, double r, uint32_t fill, uint32_t border,
                          double bw) {
  if (x1 - x0 <= 0 || y1 - y0 <= 0) return;
  if (bw > 0 && (border >> 24)) {
    gr_edges_reset();
    gr_rr_contour(x0, y0, x1, y1, r);
    gr_fill_edges(cv, border);
    x0 += bw;
    y0 += bw;
    x1 -= bw;
    y1 -= bw;
    r = r - bw > 0 ? r - bw : 0;
    if (x1 <= x0 || y1 <= y0) return;
  }
  if (fill >> 24) {
    gr_edges_reset();
    gr_rr_contour(x0, y0, x1, y1, r);
    gr_fill_edges(cv, fill);
  }
}

static void gr_circle_contour(double cx, double cy, double r, int ccw_neg) {
  double xs[64], ys[64];
  int n = r < 4 ? 16 : r < 12 ? 32 : 64, k;
  for (k = 0; k < n; k++) {
    double a = 2 * M_PI * k / n * (ccw_neg ? -1 : 1);
    xs[k] = cx + r * cos(a);
    ys[k] = cy + r * sin(a);
  }
  gr_contour(xs, ys, n);
}

static void gr_circle(gcv *cv, double cx, double cy, double r, uint32_t fill, uint32_t border, double bw) {
  if (bw > 0 && (border >> 24)) {
    if (fill >> 24 && fill != border) {
      gr_edges_reset();
      gr_circle_contour(cx, cy, r, 0);
      gr_fill_edges(cv, border);
      gr_edges_reset();
      gr_circle_contour(cx, cy, r - bw, 0);
      gr_fill_edges(cv, fill);
    } else if (fill >> 24) {
      gr_edges_reset();
      gr_circle_contour(cx, cy, r, 0);
      gr_fill_edges(cv, fill);
    } else {
      gr_edges_reset();
      gr_circle_contour(cx, cy, r, 0);
      gr_circle_contour(cx, cy, r - bw, 1); /* opposite winding = hole */
      gr_fill_edges(cv, border);
    }
    return;
  }
  gr_edges_reset();
  gr_circle_contour(cx, cy, r, 0);
  gr_fill_edges(cv, fill);
}

/* stroke one solid polyline piece into the edge list (quads + round joins) */
static void gr_stroke_piece(const double *x, const double *y, int n, double hw, int closed) {
  int i, m = closed ? n : n - 1;
  for (i = 0; i < m; i++) {
    double ax = x[i], ay = y[i], bx = x[(i + 1) % n], by = y[(i + 1) % n];
    double dx = bx - ax, dy = by - ay, len = sqrt(dx * dx + dy * dy), nx, ny;
    double qx[4], qy[4];
    if (len < 1e-9) continue;
    nx = -dy / len * hw;
    ny = dx / len * hw;
    qx[0] = ax + nx; qy[0] = ay + ny;
    qx[1] = bx + nx; qy[1] = by + ny;
    qx[2] = bx - nx; qy[2] = by - ny;
    qx[3] = ax - nx; qy[3] = ay - ny;
    gr_contour(qx, qy, 4);
  }
  if (hw > 0.9) { /* round joins only matter for visibly thick lines */
    for (i = closed ? 0 : 1; i < (closed ? n : n - 1); i++) gr_circle_contour(x[i], y[i], hw, 1);
  }
}

/* style: 0 solid, 1 dashed, 2 dotted, 3 dash-dot */
static void gr_polyline(gcv *cv, const double *x, const double *y, int n, double width, int style, uint32_t c,
                        int closed) {
  double hw = width / 2;
  int i, start = 0;
  if (n < 2 || width <= 0) return;
  gr_edges_reset();
  if (style == 0) {
    /* split at NaN */
    for (i = 0; i <= n; i++) {
      if (i == n || !isfinite(x[i]) || !isfinite(y[i])) {
        if (i - start >= 2) gr_stroke_piece(x + start, y + start, i - start, hw, closed && start == 0 && i == n);
        start = i + 1;
      }
    }
  } else {
    double unit = width < 1 ? 1 : width;
    double pat[4];
    int np, pi = 0;
    double left, px[2], py[2];
    int on = 1;
    if (style == 1) { pat[0] = 6 * unit; pat[1] = 4 * unit; np = 2; }
    else if (style == 2) { pat[0] = 1.2 * unit; pat[1] = 2.6 * unit; np = 2; }
    else { pat[0] = 6 * unit; pat[1] = 3 * unit; pat[2] = 1.2 * unit; pat[3] = 3 * unit; np = 4; }
    left = pat[0];
    for (i = 0; i + 1 < n + (closed ? 1 : 0); i++) {
      double ax = x[i], ay = y[i], bx = x[(i + 1) % n], by = y[(i + 1) % n];
      double dx = bx - ax, dy = by - ay, len = sqrt(dx * dx + dy * dy), pos = 0;
      if (!isfinite(len) || len < 1e-12) continue;
      while (pos < len) {
        double step = fmin(left, len - pos);
        if (on) {
          px[0] = ax + dx * pos / len;
          py[0] = ay + dy * pos / len;
          px[1] = ax + dx * (pos + step) / len;
          py[1] = ay + dy * (pos + step) / len;
          gr_stroke_piece(px, py, 2, hw, 0);
        }
        pos += step;
        left -= step;
        if (left <= 1e-9) {
          pi = (pi + 1) % np;
          left = pat[pi];
          on = !(pi & 1);
        }
      }
    }
  }
  gr_fill_edges(cv, c);
}

static void gr_hline(gcv *cv, double x0, double x1, double y, double width, uint32_t c) {
  gr_fill_rect(cv, x0, y - width / 2, x1, y + width / 2, c);
}
static void gr_vline(gcv *cv, double x, double y0, double y1, double width, uint32_t c) {
  gr_fill_rect(cv, x - width / 2, y0, x + width / 2, y1, c);
}

/* marker kinds: characters as in Octave line specs */
static void gr_marker(gcv *cv, int kind, double x, double y, double size, uint32_t edge, uint32_t face, double lw) {
  double r = size / 2, xs[12], ys[12];
  int k;
  switch (kind) {
  case 'o':
    gr_circle(cv, x, y, r, face, edge, lw);
    break;
  case '.':
    gr_circle(cv, x, y, fmax(size / 6, 1.0), edge, 0, 0);
    break;
  case '+':
  case 'x':
  case '*': {
    double a[2] = {0, 0};
    if (kind == '+' || kind == '*') {
      xs[0] = x - r; ys[0] = y; xs[1] = x + r; ys[1] = y;
      gr_polyline(cv, xs, ys, 2, lw, 0, edge, 0);
      xs[0] = x; ys[0] = y - r; xs[1] = x; ys[1] = y + r;
      gr_polyline(cv, xs, ys, 2, lw, 0, edge, 0);
    }
    if (kind == 'x' || kind == '*') {
      double d = r * 0.7071;
      xs[0] = x - d; ys[0] = y - d; xs[1] = x + d; ys[1] = y + d;
      gr_polyline(cv, xs, ys, 2, lw, 0, edge, 0);
      xs[0] = x - d; ys[0] = y + d; xs[1] = x + d; ys[1] = y - d;
      gr_polyline(cv, xs, ys, 2, lw, 0, edge, 0);
    }
    (void)a;
    break;
  }
  case 's':
    xs[0] = x - r; ys[0] = y - r; xs[1] = x + r; ys[1] = y - r; xs[2] = x + r; ys[2] = y + r; xs[3] = x - r; ys[3] = y + r;
    if (face >> 24) gr_polygon(cv, xs, ys, 4, face);
    gr_polyline(cv, xs, ys, 4, lw, 0, edge, 1);
    break;
  case 'd':
    xs[0] = x; ys[0] = y - r; xs[1] = x + r; ys[1] = y; xs[2] = x; ys[2] = y + r; xs[3] = x - r; ys[3] = y;
    if (face >> 24) gr_polygon(cv, xs, ys, 4, face);
    gr_polyline(cv, xs, ys, 4, lw, 0, edge, 1);
    break;
  case '^':
  case 'v':
  case '<':
  case '>': {
    double ang = kind == '^' ? -M_PI / 2 : kind == 'v' ? M_PI / 2 : kind == '<' ? M_PI : 0;
    for (k = 0; k < 3; k++) {
      xs[k] = x + r * cos(ang + 2 * M_PI * k / 3);
      ys[k] = y + r * sin(ang + 2 * M_PI * k / 3);
    }
    if (face >> 24) gr_polygon(cv, xs, ys, 3, face);
    gr_polyline(cv, xs, ys, 3, lw, 0, edge, 1);
    break;
  }
  case 'p':
  case 'h': {
    int np = kind == 'p' ? 5 : 6;
    double ri = kind == 'p' ? r * 0.38 : r * 0.5;
    for (k = 0; k < 2 * np; k++) {
      double a = -M_PI / 2 + M_PI * k / np, rr = (k & 1) ? ri : r;
      xs[k] = x + rr * cos(a);
      ys[k] = y + rr * sin(a);
    }
    if (face >> 24) gr_polygon(cv, xs, ys, 2 * np, face);
    gr_polyline(cv, xs, ys, 2 * np, lw, 0, edge, 1);
    break;
  }
  default:
    break;
  }
}

/* ------------------------------------------------------------------ text */

static double gr_text_w(gf_face *f, double px, const char *s) { return gf_text_width(f, px, s, -1); }

static double gr_text(gcv *cv, gf_face *f, double px, const char *s, double x, double y, int halign, int valign,
                      uint32_t c, int rot90) {
  double w = gf_text_width(f, px, s, -1), asc = gf_ascent(f, px), desc = gf_descent(f, px), base;
  double off = halign == 1 ? -w / 2 : halign == 2 ? -w : 0;
  if (valign == 0) base = asc;
  else if (valign == 1) base = (asc - desc) / 2;
  else if (valign == 2) base = -desc;
  else base = 0;
  if (!rot90)
    gf_draw_text(f, px, s, -1, x + off, y + base, c, cv->p, cv->w, cv->h, cv->cx0, cv->cy0, cv->cx1, cv->cy1, 0);
  else /* baseline runs upwards: along -y; "up" (ascender side) is -x */
    gf_draw_text(f, px, s, -1, x + base, y - off, c, cv->p, cv->w, cv->h, cv->cx0, cv->cy0, cv->cx1, cv->cy1, 1);
  return w;
}

/* ---- minimal TeX interpreter for axis labels, titles and text objects ---- */

static const struct {
  const char *name;
  const char *utf8;
} gr_texsym[] = {
    {"alpha", "\xCE\xB1"},  {"beta", "\xCE\xB2"},    {"gamma", "\xCE\xB3"},   {"delta", "\xCE\xB4"},
    {"epsilon", "\xCE\xB5"}, {"zeta", "\xCE\xB6"},   {"eta", "\xCE\xB7"},     {"theta", "\xCE\xB8"},
    {"iota", "\xCE\xB9"},   {"kappa", "\xCE\xBA"},   {"lambda", "\xCE\xBB"},  {"mu", "\xCE\xBC"},
    {"nu", "\xCE\xBD"},     {"xi", "\xCE\xBE"},      {"pi", "\xCF\x80"},      {"rho", "\xCF\x81"},
    {"sigma", "\xCF\x83"},  {"tau", "\xCF\x84"},     {"upsilon", "\xCF\x85"}, {"phi", "\xCF\x86"},
    {"chi", "\xCF\x87"},    {"psi", "\xCF\x88"},     {"omega", "\xCF\x89"},   {"Gamma", "\xCE\x93"},
    {"Delta", "\xCE\x94"},  {"Theta", "\xCE\x98"},   {"Lambda", "\xCE\x9B"},  {"Xi", "\xCE\x9E"},
    {"Pi", "\xCE\xA0"},     {"Sigma", "\xCE\xA3"},   {"Phi", "\xCE\xA6"},     {"Psi", "\xCE\xA8"},
    {"Omega", "\xCE\xA9"},  {"pm", "\xC2\xB1"},      {"times", "\xC3\x97"},   {"div", "\xC3\xB7"},
    {"circ", "\xC2\xB0"},   {"deg", "\xC2\xB0"},     {"cdot", "\xC2\xB7"},    {"infty", "\xE2\x88\x9E"},
    {"leq", "\xE2\x89\xA4"}, {"geq", "\xE2\x89\xA5"}, {"neq", "\xE2\x89\xA0"}, {"approx", "\xE2\x89\x88"},
    {"rightarrow", "\xE2\x86\x92"}, {"leftarrow", "\xE2\x86\x90"}, {"partial", "\xE2\x88\x82"},
    {"nabla", "\xE2\x88\x87"}, {"sqrt", "\xE2\x88\x9A"}, {"int", "\xE2\x88\xAB"}, {"sum", "\xE2\x88\x91"},
    {"varepsilon", "\xCE\xB5"}, {"vartheta", "\xCF\x91"}, {"varphi", "\xCF\x95"}, {"ldots", "\xE2\x80\xA6"},
    {"bullet", "\xE2\x80\xA2"}, {"prime", "\xE2\x80\xB2"}, {"AA", "\xC3\x85"},
    {NULL, NULL}};

/* Expands TeX into runs: level 0 normal, +1 superscript, -1 subscript. */
typedef struct {
  char txt[256];
  int lvl;
} gr_run;

static int gr_tex_parse(const char *s, gr_run *runs, int maxr) {
  int nr = 0, lvl = 0, k;
  size_t len = 0;
  int stack[16], sp = 0;
  int pending = 0; /* single-char sub/sup without braces */
  runs[0].txt[0] = 0;
  runs[0].lvl = 0;
#define GR_NEWRUN(L)                                                                                                   \
  do {                                                                                                                 \
    if (len > 0 && nr < maxr - 1) nr++;                                                                                \
    len = 0;                                                                                                           \
    runs[nr].txt[0] = 0;                                                                                               \
    runs[nr].lvl = (L);                                                                                                \
  } while (0)
  while (*s) {
    if (*s == '\\') {
      char name[32];
      int n = 0;
      s++;
      if (*s == '\\' || *s == '{' || *s == '}' || *s == '_' || *s == '^' || *s == '%' || *s == '$') {
        if (len < 250) runs[nr].txt[len++] = *s;
        runs[nr].txt[len] = 0;
        s++;
      } else {
        while (*s && ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')) && n < 30) name[n++] = *s++;
        name[n] = 0;
        for (k = 0; gr_texsym[k].name; k++)
          if (!strcmp(gr_texsym[k].name, name)) {
            size_t ul = strlen(gr_texsym[k].utf8);
            if (len + ul < 250) {
              memcpy(runs[nr].txt + len, gr_texsym[k].utf8, ul);
              len += ul;
              runs[nr].txt[len] = 0;
            }
            break;
          }
        /* \bf \it \rm \fontname{..} etc: ignored; skip a following {arg} for \fontname/\color */
        if (!gr_texsym[k].name && (!strcmp(name, "fontname") || !strcmp(name, "color") || !strcmp(name, "fontsize")) &&
            *s == '{') {
          while (*s && *s != '}') s++;
          if (*s) s++;
        }
        if (*s == ' ' && gr_texsym[k].name == NULL) s++;
      }
    } else if ((*s == '^' || *s == '_') && s[1]) {
      int nl = lvl + (*s == '^' ? 1 : -1);
      s++;
      if (sp < 16) stack[sp++] = lvl;
      lvl = nl;
      GR_NEWRUN(lvl);
      if (*s == '{') {
        s++;
        pending = 0;
      } else {
        pending = 1;
      }
      if (pending) {
        /* one UTF-8 character */
        int cl = ((unsigned char)*s >= 0xF0) ? 4 : ((unsigned char)*s >= 0xE0) ? 3 : ((unsigned char)*s >= 0xC0) ? 2 : 1;
        while (cl-- && *s) runs[nr].txt[len++] = *s++;
        runs[nr].txt[len] = 0;
        lvl = sp > 0 ? stack[--sp] : 0;
        GR_NEWRUN(lvl);
        pending = 0;
      }
    } else if (*s == '{') {
      if (sp < 16) stack[sp++] = lvl;
      s++;
    } else if (*s == '}') {
      lvl = sp > 0 ? stack[--sp] : 0;
      GR_NEWRUN(lvl);
      s++;
    } else {
      if (len < 250) runs[nr].txt[len++] = *s;
      runs[nr].txt[len] = 0;
      s++;
    }
  }
#undef GR_NEWRUN
  return len > 0 || nr == 0 ? nr + 1 : nr;
}

static double gr_tex(gcv *cv, gf_face *f, double px, const char *s, double x, double y, int halign, int valign,
                     uint32_t c, int rot90, int measure_only) {
  gr_run runs[24];
  int n, k;
  double total = 0, asc = gf_ascent(f, px), desc = gf_descent(f, px), base, pos, off;
  if (strchr(s, '\n')) {
    /* multi-line text (cellstr or char-matrix strings): stack the lines around the anchor */
    int nl = 1, i = 0;
    const char *p, *q;
    double lh = (asc + desc) * 1.15, w = 0, first;
    for (p = s; *p; p++) nl += *p == '\n';
    first = valign == 0 ? 0 : valign == 1 ? -(nl - 1) * lh / 2 : -(nl - 1) * lh;
    for (p = s;; p = q + 1, i++) {
      char line[1024];
      size_t len;
      double d = first + i * lh, lw;
      q = strchr(p, '\n');
      len = q ? (size_t)(q - p) : strlen(p);
      if (len >= sizeof line) len = sizeof line - 1;
      memcpy(line, p, len);
      line[len] = 0;
      lw = rot90 ? gr_tex(cv, f, px, line, x + d, y, halign, valign, c, rot90, measure_only)
                 : gr_tex(cv, f, px, line, x, y + d, halign, valign, c, rot90, measure_only);
      if (lw > w) w = lw;
      if (!q) break;
    }
    return w;
  }
  n = gr_tex_parse(s, runs, 24);
  for (k = 0; k < n; k++) {
    double sz = runs[k].lvl ? px * 0.72 : px;
    total += gf_text_width(f, sz, runs[k].txt, -1);
  }
  if (measure_only) return total;
  off = halign == 1 ? -total / 2 : halign == 2 ? -total : 0;
  if (valign == 0) base = asc;
  else if (valign == 1) base = (asc - desc) / 2;
  else if (valign == 2) base = -desc;
  else base = 0;
  pos = off;
  for (k = 0; k < n; k++) {
    double sz = runs[k].lvl ? px * 0.72 : px;
    double shift = runs[k].lvl > 0 ? -asc * 0.42 : runs[k].lvl < 0 ? desc * 0.9 : 0;
    double w = gf_text_width(f, sz, runs[k].txt, -1);
    if (!rot90)
      gf_draw_text(f, sz, runs[k].txt, -1, x + pos, y + base + shift, c, cv->p, cv->w, cv->h, cv->cx0, cv->cy0, cv->cx1,
                   cv->cy1, 0);
    else
      gf_draw_text(f, sz, runs[k].txt, -1, x + base + shift, y - pos, c, cv->p, cv->w, cv->h, cv->cx0, cv->cy0,
                   cv->cx1, cv->cy1, 1);
    pos += w;
  }
  return total;
}

/* ================================================================== widget painting */

static uint32_t gui_col(gui_obj *o, const char *prop, const double *def, double alpha) {
  double c[3];
  if (gui_color(o, prop, c)) return gr_rgb(c, alpha);
  if (def) return gr_rgb(def, alpha);
  return 0;
}

static double gui_luma(uint32_t c) {
  return (0.299 * ((c >> 16) & 255) + 0.587 * ((c >> 8) & 255) + 0.114 * (c & 255)) / 255.0;
}

/* a border colour that works on both light and dark backgrounds */
static uint32_t gui_border_for(uint32_t bg) {
  return gui_luma(bg) > 0.5 ? gr_mix(bg, 0xFF000000u, 0.22) : gr_mix(bg, 0xFFFFFFFFu, 0.28);
}

static void gui_draw_focus(gcv *cv, double x0, double y0, double x1, double y1, double r) {
  double s = cv->s;
  uint32_t ring = gr_rgb(gui_accent, 0.55);
  gr_edges_reset();
  gr_rr_contour(x0 - 2 * s, y0 - 2 * s, x1 + 2 * s, y1 + 2 * s, r + 2 * s);
  gr_rr_contour(x0 - 0.5 * s, y0 - 0.5 * s, x1 + 0.5 * s, y1 + 0.5 * s, r);
  /* inner contour has the same orientation: emulate a ring by drawing outer minus inner */
  gr_nE = 0;
  gr_rr_contour(x0 - 2 * s, y0 - 2 * s, x1 + 2 * s, y1 + 2 * s, r + 2 * s);
  {
    /* reverse the inner contour to punch a hole */
    int start = gr_nE, k;
    gr_rr_contour(x0 - 0.5 * s, y0 - 0.5 * s, x1 + 0.5 * s, y1 + 0.5 * s, r);
    for (k = start; k < gr_nE; k++) gr_E[k].dir = -gr_E[k].dir;
  }
  gr_fill_edges(cv, ring);
}

static int gui_enabled(gui_obj *o) { return !gui_is(o, "Enable", "off"); }

/* Draw multi-line text (rows separated by '\n') inside a box. valign: 0 top 1 middle. */
static double gr_tex(gcv *cv, gf_face *f, double px, const char *s, double x, double y, int halign, int valign,
                     uint32_t c, int rot90, int measure_only);
static int gui_block_tex; /* the control being drawn has a formula as its text (Scilab: "$...$") */
static void gui_text_block(gcv *cv, gf_face *f, double px, const char *txt, double x0, double y0, double x1, double y1,
                           int halign, int valign, uint32_t col, double pad) {
  int nl = 1, k;
  const char *p;
  double lh = (gf_ascent(f, px) + gf_descent(f, px)) * 1.15, y;
  char line[1024];
  for (p = txt; *p; p++)
    if (*p == '\n') nl++;
  y = valign == 1 ? (y0 + y1) / 2 - nl * lh / 2 : y0 + pad;
  p = txt;
  for (k = 0; k < nl; k++) {
    size_t n = 0;
    double x;
    while (*p && *p != '\n' && n < sizeof(line) - 1) line[n++] = *p++;
    line[n] = 0;
    if (*p == '\n') p++;
    x = halign == 0 ? x0 + pad : halign == 1 ? (x0 + x1) / 2 : x1 - pad;
    if (gui_block_tex) gr_tex(cv, f, px, line, x, y + lh / 2, halign, 1, col, 0, 0);
    else gr_text(cv, f, px, line, x, y + lh / 2 + (lh / 1.15 - lh) / 2 + (gf_ascent(f, px) - gf_descent(f, px)) / 2 -
                                     (gf_ascent(f, px) - gf_descent(f, px)) / 2,
            halign, 1, col, 0);
    y += lh;
  }
}

static int gui_halign(gui_obj *o, int def) {
  if (gui_is(o, "HorizontalAlignment", "left")) return 0;
  if (gui_is(o, "HorizontalAlignment", "right")) return 2;
  if (gui_is(o, "HorizontalAlignment", "center")) return 1;
  return def;
}

static double gui_slider_frac(gui_obj *o) {
  double mn = gui_num(o, "Min", 0), mx = gui_num(o, "Max", 1), v = gui_num(o, "Value", mn);
  if (mx <= mn) return 0;
  v = (v - mn) / (mx - mn);
  return v < 0 ? 0 : v > 1 ? 1 : v;
}

static int gui_is_checked(gui_obj *o) {
  double mx = gui_num(o, "Max", 1);
  return gui_num(o, "Value", 0) == mx && mx != gui_num(o, "Min", 0);
}

/* geometry of a slider: returns 1 for horizontal; track in device px */
static int gui_slider_geom(gui_obj *o, double s, double *t0, double *t1, double *cross, double *thumb_r) {
  double x = o->lx * s, y = o->ly * s, w = o->lw * s, h = o->lh * s;
  int horiz = w >= h;
  double r = fmin(7 * s, (horiz ? h : w) / 2 - 1);
  if (r < 3 * s) r = 3 * s;
  *thumb_r = r;
  if (horiz) {
    *t0 = x + r + 1;
    *t1 = x + w - r - 1;
    *cross = y + h / 2;
  } else {
    *t0 = y + h - r - 1;
    *t1 = y + r + 1;
    *cross = x + w / 2;
  }
  return horiz;
}

static void gui_paint_uicontrol(gui_obj *o, gcv *cv, gui_obj *fig) {
  static const double def_bg[3] = {0.94, 0.94, 0.94}, def_fg[3] = {0, 0, 0}, white[3] = {1, 1, 1};
  double s = cv->s, x0 = o->lx * s, y0 = o->ly * s, x1 = (o->lx + o->lw) * s, y1 = (o->ly + o->lh) * s;
  int st = gui_style(o), en = gui_enabled(o), hot = fig->hover == o && en, down = fig->press == o && hot;
  int focus = fig->focus == o;
  uint32_t bg = gui_col(o, "BackgroundColor", def_bg, 1), fg = gui_col(o, "ForegroundColor", def_fg, en ? 1 : 0.45);
  double fpx;
  gf_face *f = gui_font(o, &fpx);
  char *txt;
  int save[4];
  fpx *= s;
  if (x1 - x0 < 1 || y1 - y0 < 1) return;
  gr_clip_push(cv, x0 - 3 * s, y0 - 3 * s, x1 + 3 * s, y1 + 3 * s, save);
  gui_block_tex = gui_is(o, "__tex__", "on");
  switch (st) {
  case US_TEXT:
  case US_FRAME:
    gr_fill_rect(cv, x0, y0, x1, y1, bg);
    if (st == US_TEXT) {
      int sv2[4];
      txt = gui_string_all(o);
      gr_clip_push(cv, x0, y0, x1, y1, sv2);
      gui_text_block(cv, f, fpx, txt, x0, y0, x1, y1, gui_halign(o, 1), gui_is(o, "__valign__", "middle"), fg, 1 * s);
      gr_clip_pop(cv, sv2);
      free(txt);
    } else {
      gr_rect_outline(cv, x0, y0, x1, y1, s, gui_border_for(bg));
    }
    break;
  case US_PUSH:
  case US_TOGGLE: {
    int on = st == US_TOGGLE && gui_is_checked(o);
    uint32_t fill = bg, border = gui_border_for(bg);
    double r = fmin(5 * s, (y1 - y0) / 2);
    if (on) fill = gr_mix(bg, gui_luma(bg) > 0.5 ? 0xFF000000u : 0xFFFFFFFFu, 0.16);
    if (hot) {
      fill = gr_mix(fill, gui_luma(bg) > 0.5 ? 0xFF000000u : 0xFFFFFFFFu, down ? 0.14 : 0.06);
      border = gr_rgb(gui_accent, 1);
    }
    if (!en) fill = gr_mix(fill, 0xFFFFFFFFu, 0.25);
    gr_round_rect(cv, x0 + 0.5 * s, y0 + 0.5 * s, x1 - 0.5 * s, y1 - 0.5 * s, r, fill, border, s);
    txt = gui_string_all(o);
    {
      int sv2[4];
      gr_clip_push(cv, x0 + 2 * s, y0, x1 - 2 * s, y1, sv2);
      gui_text_block(cv, f, fpx, txt, x0 + 4 * s, y0 + (down ? s : 0), x1 - 4 * s, y1 + (down ? s : 0),
                     gui_halign(o, 1), 1, fg, 2 * s);
      gr_clip_pop(cv, sv2);
    }
    free(txt);
    if (focus && fig->focus_visible) gui_draw_focus(cv, x0, y0, x1, y1, r);
    break;
  }
  case US_CHECK:
  case US_RADIO: {
    double bs = fmin(15 * s, (y1 - y0) - 2 * s), bx = x0 + 2 * s, by = (y0 + y1) / 2 - bs / 2;
    int on = gui_is_checked(o);
    uint32_t acc = gr_rgb(gui_accent, en ? 1 : 0.4), boxbg = gr_rgb(white, 1);
    uint32_t border = hot ? acc : gui_border_for(bg);
    gr_fill_rect(cv, x0, y0, x1, y1, bg);
    if (bs < 6 * s) bs = 6 * s;
    if (gui_is(o, "__valign__", "middle") && gui_halign(o, 0)) { /* Scilab aligns the box together with its text */
      double w;
      txt = gui_string_all(o);
      w = bs + 7 * s + gf_text_width(f, fpx, txt, -1);
      free(txt);
      if (w < x1 - x0) bx = gui_halign(o, 0) == 1 ? (x0 + x1 - w) / 2 : x1 - w;
    }
    if (st == US_CHECK) {
      if (on) {
        double cx[3], cy[3];
        gr_round_rect(cv, bx, by, bx + bs, by + bs, 3 * s, acc, 0, 0);
        cx[0] = bx + bs * 0.24; cy[0] = by + bs * 0.52;
        cx[1] = bx + bs * 0.43; cy[1] = by + bs * 0.71;
        cx[2] = bx + bs * 0.77; cy[2] = by + bs * 0.30;
        {
          int k;
          gr_edges_reset();
          for (k = 0; k < 2; k++) {
            double px2[2] = {cx[k], cx[k + 1]}, py2[2] = {cy[k], cy[k + 1]};
            gr_stroke_piece(px2, py2, 2, 1.05 * s, 0);
          }
          gr_circle_contour(cx[1], cy[1], 1.05 * s, 1);
          gr_fill_edges(cv, 0xFFFFFFFFu);
        }
      } else {
        gr_round_rect(cv, bx, by, bx + bs, by + bs, 3 * s, boxbg, border, s);
      }
    } else {
      double r = bs / 2;
      if (on) {
        gr_circle(cv, bx + r, by + r, r, acc, 0, 0);
        gr_circle(cv, bx + r, by + r, r * 0.42, 0xFFFFFFFFu, 0, 0);
      } else {
        gr_circle(cv, bx + r, by + r, r, boxbg, border, s);
      }
    }
    txt = gui_string_all(o);
    {
      int sv2[4];
      gr_clip_push(cv, x0, y0, x1, y1, sv2);
      gui_text_block(cv, f, fpx, txt, bx + bs + 3 * s, y0, x1, y1, 0, 1, fg, 3 * s);
      gr_clip_pop(cv, sv2);
    }
    free(txt);
    if (focus && fig->focus_visible) gui_draw_focus(cv, bx, by, bx + bs, by + bs, 3 * s);
    break;
  }
  case US_SLIDER: {
    double t0, t1, cr, r, fr = gui_slider_frac(o), pos;
    int horiz = gui_slider_geom(o, s, &t0, &t1, &cr, &r);
    uint32_t acc = gr_rgb(gui_accent, en ? 1 : 0.4), groove = gui_luma(bg) > 0.5 ? gr_mix(bg, 0xFF000000u, 0.13)
                                                                               : gr_mix(bg, 0xFFFFFFFFu, 0.22);
    double gh = 2.5 * s;
    gr_fill_rect(cv, x0, y0, x1, y1, bg);
    pos = t0 + (t1 - t0) * fr;
    if (horiz) {
      gr_round_rect(cv, t0 - r * 0.5, cr - gh, t1 + r * 0.5, cr + gh, gh, groove, 0, 0);
      if (pos > t0) gr_round_rect(cv, t0 - r * 0.5, cr - gh, pos, cr + gh, gh, acc, 0, 0);
      gr_circle(cv, pos, cr + 0.6 * s, r, gr_rgb(def_fg, 0.12), 0, 0);
      gr_circle(cv, pos, cr, r, hot || fig->capture == o ? acc : 0xFFFFFFFFu, hot || fig->capture == o ? 0xFFFFFFFFu : acc,
                2 * s);
      if (focus && fig->focus_visible) gui_draw_focus(cv, pos - r, cr - r, pos + r, cr + r, r);
    } else {
      gr_round_rect(cv, cr - gh, t1 - r * 0.5, cr + gh, t0 + r * 0.5, gh, groove, 0, 0);
      if (pos < t0) gr_round_rect(cv, cr - gh, pos, cr + gh, t0 + r * 0.5, gh, acc, 0, 0);
      gr_circle(cv, cr, pos, r, hot || fig->capture == o ? acc : 0xFFFFFFFFu, hot || fig->capture == o ? 0xFFFFFFFFu : acc,
                2 * s);
      if (focus && fig->focus_visible) gui_draw_focus(cv, cr - r, pos - r, cr + r, pos + r, r);
    }
    break;
  }
  case US_EDIT: {
    double r = 4 * s, pad = 5 * s;
    int multi = gui_num(o, "Max", 1) - gui_num(o, "Min", 0) > 1;
    uint32_t border = focus ? gr_rgb(gui_accent, 1) : hot ? gr_mix(gui_border_for(bg), gr_rgb(gui_accent, 1), 0.5)
                                                          : gui_border_for(bg);
    int sv2[4];
    gr_round_rect(cv, x0 + 0.5 * s, y0 + 0.5 * s, x1 - 0.5 * s, y1 - 0.5 * s, r, bg, border, focus ? 1.6 * s : s);
    gr_clip_push(cv, x0 + 2 * s, y0 + 2 * s, x1 - 2 * s, y1 - 2 * s, sv2);
    if (focus && o->ebuf && !multi) {
      /* single-line editor with caret, selection and horizontal scrolling */
      const char *b = o->ebuf;
      double asc = gf_ascent(f, fpx), dsc = gf_descent(f, fpx), base = (y0 + y1) / 2 + (asc - dsc) / 2;
      double wc = gf_text_width(f, fpx, b, o->ecaret), wtot = gf_text_width(f, fpx, b, -1), avail = x1 - x0 - 2 * pad;
      double xs, scroll = o->escroll * s;
      int ha = gui_halign(o, 1);
      if (wtot <= avail) {
        scroll = 0;
        xs = ha == 0 ? x0 + pad : ha == 1 ? (x0 + x1) / 2 - wtot / 2 : x1 - pad - wtot;
      } else {
        if (wc - scroll > avail) scroll = wc - avail;
        if (wc - scroll < 0) scroll = wc;
        xs = x0 + pad - scroll;
      }
      o->escroll = (int)(scroll / s);
      if (o->eanchor != o->ecaret) {
        int a = o->eanchor < o->ecaret ? o->eanchor : o->ecaret, bnd = o->eanchor < o->ecaret ? o->ecaret : o->eanchor;
        double sx0 = xs + gf_text_width(f, fpx, b, a), sx1 = xs + gf_text_width(f, fpx, b, bnd);
        gr_fill_rect(cv, sx0, base - asc, sx1, base + dsc, gr_rgb(gui_accent, 0.28));
      }
      gf_draw_text(f, fpx, b, -1, xs, base, fg, cv->p, cv->w, cv->h, cv->cx0, cv->cy0, cv->cx1, cv->cy1, 0);
      if (fmod(gui_time() - fig->blink0, 1.06) < 0.53)
        gr_vline(cv, floor(xs + wc) + 0.5, base - asc, base + dsc, fmax(1, s), fg);
    } else {
      txt = focus && o->ebuf ? oc_strdup(o->ebuf) : gui_string_all(o);
      gui_text_block(cv, f, fpx, txt, x0 + pad, y0, x1 - pad, y1, multi ? 0 : gui_halign(o, 1), multi ? 0 : 1, fg,
                     multi ? 3 * s : 0);
      if (focus && multi && fmod(gui_time() - fig->blink0, 1.06) < 0.53) {
        /* caret at end of text for multi-line editing */
        const char *lastnl = strrchr(txt, '\n');
        int nl = 0;
        const char *p;
        double lh = (gf_ascent(f, fpx) + gf_descent(f, fpx)) * 1.15;
        for (p = txt; *p; p++)
          if (*p == '\n') nl++;
        gr_vline(cv, x0 + pad + gf_text_width(f, fpx, lastnl ? lastnl + 1 : txt, -1) + 1, y0 + 3 * s + nl * lh,
                 y0 + 3 * s + (nl + 1) * lh, fmax(1, s), fg);
      }
      free(txt);
    }
    gr_clip_pop(cv, sv2);
    break;
  }
  case US_POPUP: {
    double r = 4 * s;
    int v = (int)gui_num(o, "Value", 1);
    uint32_t border = hot || fig->popup == o ? gr_rgb(gui_accent, 1) : gui_border_for(bg);
    uint32_t fill = hot ? gr_mix(bg, gui_luma(bg) > 0.5 ? 0xFF000000u : 0xFFFFFFFFu, 0.05) : bg;
    char *item = v >= 1 && v <= gui_nstrings(o) ? gui_string_at(o, v - 1) : oc_strdup("");
    double ax = x1 - 14 * s, ay = (y0 + y1) / 2, xs[3], ys[3];
    int sv2[4];
    gr_round_rect(cv, x0 + 0.5 * s, y0 + 0.5 * s, x1 - 0.5 * s, y1 - 0.5 * s, r, fill, border, s);
    gr_clip_push(cv, x0 + 2 * s, y0, x1 - 24 * s, y1, sv2);
    gr_text(cv, f, fpx, item, x0 + 7 * s, ay, 0, 1, fg, 0);
    gr_clip_pop(cv, sv2);
    free(item);
    xs[0] = ax - 4 * s; ys[0] = ay - 2 * s;
    xs[1] = ax; ys[1] = ay + 2.5 * s;
    xs[2] = ax + 4 * s; ys[2] = ay - 2 * s;
    gr_polyline(cv, xs, ys, 3, 1.5 * s, 0, fg, 0);
    if (focus && fig->focus_visible) gui_draw_focus(cv, x0, y0, x1, y1, r);
    break;
  }
  case US_LIST: {
    int n = gui_nstrings(o), k, nsel = 0;
    double vals[256];
    double lh = (gf_ascent(f, fpx) + gf_descent(f, fpx)) * 1.35, yy;
    int vis, sv2[4];
    uint32_t sel = gr_rgb(gui_accent, focus ? 1 : 0.55), white_c = 0xFFFFFFFFu;
    OV *vv = gui_get(o, "Value");
    if (vv && oc_hasdata_cls(vv->cls))
      for (k = 0; k < oc_numel(vv) && nsel < 256; k++) vals[nsel++] = vv->re[k];
    gr_fill_rect(cv, x0, y0, x1, y1, bg);
    gr_rect_outline(cv, x0, y0, x1, y1, s, focus ? gr_rgb(gui_accent, 1) : gui_border_for(bg));
    vis = (int)((y1 - y0 - 2 * s) / lh);
    if (vis < 1) vis = 1;
    if (o->ltop > n - vis) o->ltop = n - vis;
    if (o->ltop < 0) o->ltop = 0;
    gr_clip_push(cv, x0 + s, y0 + s, x1 - s, y1 - s, sv2);
    yy = y0 + s;
    for (k = o->ltop; k < n && yy < y1; k++) {
      char *it = gui_string_at(o, k);
      int j, on = 0;
      for (j = 0; j < nsel; j++)
        if ((int)vals[j] == k + 1) on = 1;
      if (on) gr_fill_rect(cv, x0 + s, yy, x1 - s, yy + lh, sel);
      gr_text(cv, f, fpx, it, x0 + 5 * s, yy + lh / 2, 0, 1, on ? white_c : fg, 0);
      free(it);
      yy += lh;
    }
    if (n > vis) { /* scroll indicator */
      double th = (y1 - y0) * vis / n, ty = y0 + (y1 - y0 - th) * o->ltop / (double)(n - vis);
      gr_round_rect(cv, x1 - 6 * s, ty + 2 * s, x1 - 3 * s, ty + th - 2 * s, 1.5 * s, gr_rgb(def_fg, 0.3), 0, 0);
    }
    gr_clip_pop(cv, sv2);
    break;
  }
  default:
    break;
  }
  gr_clip_pop(cv, save);
}

/* dropdown list of an open popupmenu (painted last, on top of everything) */
static void gui_popup_geom(gui_obj *fig, gui_obj *o, double *x, double *y, double *w, double *h, double *lh, int *vis) {
  double fpx, fw, fh;
  gf_face *f = gui_font(o, &fpx);
  int n = gui_nstrings(o);
  (void)f;
  gui_fig_size(fig, &fw, &fh);
  *lh = fpx * 1.75;
  *vis = n;
  if (*vis > 14) *vis = 14;
  *w = o->lw;
  *h = *vis * *lh + 4;
  *x = o->lx;
  *y = o->ly + o->lh + 1;
  if (*y + *h > fh && o->ly - *h - 1 >= 0) *y = o->ly - *h - 1;
  else if (*y + *h > fh) {
    *vis = (int)((fh - *y - 4) / *lh);
    if (*vis < 1) *vis = 1;
    *h = *vis * *lh + 4;
  }
}

static void gui_paint_popup(gui_obj *fig, gcv *cv) {
  static const double def_fg[3] = {0, 0, 0};
  gui_obj *o = fig->popup;
  double x, y, w, h, lh, s = cv->s, fpx;
  int vis, k, n, v;
  gf_face *f;
  uint32_t fg, bg = 0xFFFFFFFFu;
  if (!o || !o->alive) return;
  f = gui_font(o, &fpx);
  fg = gui_col(o, "ForegroundColor", def_fg, 1);
  {
    double c[3];
    if (gui_color(o, "BackgroundColor", c)) bg = gr_mix(gr_rgb(c, 1), 0xFFFFFFFFu, gui_luma(gr_rgb(c, 1)) > 0.5 ? 0.6 : 0);
  }
  gui_popup_geom(fig, o, &x, &y, &w, &h, &lh, &vis);
  n = gui_nstrings(o);
  v = (int)gui_num(o, "Value", 1);
  if (fig->popup_top > n - vis) fig->popup_top = n - vis;
  if (fig->popup_top < 0) fig->popup_top = 0;
  gr_round_rect(cv, (x - 1) * s, (y + 2) * s, (x + w + 1) * s, (y + h + 3) * s, 6 * s, 0x22000000u, 0, 0);
  gr_round_rect(cv, x * s, y * s, (x + w) * s, (y + h) * s, 5 * s, bg, gui_border_for(bg), s);
  for (k = 0; k < vis && fig->popup_top + k < n; k++) {
    int i = fig->popup_top + k;
    double iy = (y + 2 + k * lh) * s;
    char *it = gui_string_at(o, i);
    int sv2[4];
    if (i == fig->popup_hot) gr_round_rect(cv, (x + 3) * s, iy, (x + w - 3) * s, iy + lh * s, 3 * s, gr_rgb(gui_accent, 1), 0, 0);
    else if (i + 1 == v) gr_round_rect(cv, (x + 3) * s, iy, (x + w - 3) * s, iy + lh * s, 3 * s, gr_rgb(gui_accent, 0.14), 0, 0);
    gr_clip_push(cv, (x + 3) * s, iy, (x + w - 3) * s, iy + lh * s, sv2);
    gr_text(cv, f, fpx * s, it, (x + 9) * s, iy + lh * s / 2, 0, 1, i == fig->popup_hot ? 0xFFFFFFFFu : fg, 0);
    gr_clip_pop(cv, sv2);
    free(it);
  }
}

static void gui_paint_tooltip(gui_obj *fig, gcv *cv) {
  gui_obj *o = fig->tip;
  char buf[512];
  const char *t;
  double s = cv->s, fpx = 12 * s, w, x, y, fw, fh;
  gf_face *f;
  if (!o || !o->alive || fig->press || fig->popup) return;
  if (gui_time() - fig->tip_at < 0.7) return;
  t = gui_strp(o, "TooltipString", buf, sizeof buf);
  if (!t[0]) t = gui_strp(o, "Tooltip", buf, sizeof buf);
  if (!t[0]) return;
  f = gf_get("*", 0);
  w = gf_text_width(f, fpx, t, -1) + 12 * s;
  gui_fig_size(fig, &fw, &fh);
  x = fig->mx * s + 4 * s;
  y = fig->my * s + 20 * s;
  if (x + w > fw * s) x = fw * s - w - 2 * s;
  if (y + 24 * s > fh * s) y = fig->my * s - 28 * s;
  gr_round_rect(cv, x, y, x + w, y + 22 * s, 4 * s, 0xF0303438u, 0, 0);
  gr_text(cv, f, fpx, t, x + 6 * s, y + 11 * s, 0, 1, 0xFFFFFFFFu, 0);
}

static void gui_paint_panel(gui_obj *o, gcv *cv) {
  static const double def_bg[3] = {0.94, 0.94, 0.94}, def_fg[3] = {0, 0, 0}, def_hl[3] = {1, 1, 1},
                      def_sh[3] = {0.7, 0.7, 0.7};
  double s = cv->s, x0 = o->lx * s, y0 = o->ly * s, x1 = (o->lx + o->lw) * s, y1 = (o->ly + o->lh) * s;
  uint32_t bg = gui_col(o, "BackgroundColor", def_bg, 1);
  char title[512];
  const char *t = gui_strp(o, "Title", title, sizeof title);
  double bw = gui_num(o, "BorderWidth", 1) * s, ty = y0;
  gr_fill_rect(cv, x0, y0, x1, y1, bg);
  if (t[0]) {
    double fpx;
    gf_face *f = gui_font(o, &fpx);
    fpx *= s;
    ty = y0 + (gf_ascent(f, fpx) + gf_descent(f, fpx)) / 2;
  }
  if (!gui_is(o, "BorderType", "none")) {
    if (gui_is(o, "BorderType", "line")) {
      gr_rect_outline(cv, x0, ty, x1, y1, bw, gui_col(o, "HighlightColor", def_hl, 1));
    } else if (gui_is(o, "BorderType", "etchedin") || gui_is(o, "BorderType", "etchedout")) {
      uint32_t sh = gui_col(o, "ShadowColor", def_sh, 1), hl = gui_col(o, "HighlightColor", def_hl, 1);
      int in = gui_is(o, "BorderType", "etchedin");
      gr_rect_outline(cv, x0, ty, x1 - s, y1 - s, s, in ? sh : hl);
      gr_rect_outline(cv, x0 + s, ty + s, x1, y1, s, in ? hl : sh);
    } else {
      uint32_t sh = gui_col(o, "ShadowColor", def_sh, 1);
      gr_rect_outline(cv, x0, ty, x1, y1, bw, sh);
    }
  }
  if (t[0]) {
    double fpx, tw;
    gf_face *f = gui_font(o, &fpx);
    uint32_t fg = gui_col(o, "ForegroundColor", def_fg, 1);
    int ha = 0;
    double tx;
    fpx *= s;
    if (gui_is(o, "TitlePosition", "centertop") || gui_is(o, "TitlePosition", "centerbottom")) ha = 1;
    if (gui_is(o, "TitlePosition", "righttop") || gui_is(o, "TitlePosition", "rightbottom")) ha = 2;
    tw = gf_text_width(f, fpx, t, -1);
    tx = ha == 0 ? x0 + 8 * s : ha == 1 ? (x0 + x1) / 2 - tw / 2 : x1 - 8 * s - tw;
    gr_fill_rect(cv, tx - 3 * s, y0, tx + tw + 3 * s, ty + 2 * s, bg);
    gr_text(cv, f, fpx, t, tx, y0, 0, 0, fg, 0);
  }
}

/* ================================================================== axes */

/* Octave's tick spacing: the smallest of 1, 2, 5 x 10^k that gives at most 7 divisions over the range. */
static double gui_tick_sep(double lo, double hi) {
  double range = hi - lo, e;
  int k, m;
  static const double mult[3] = {1, 2, 5};
  if (!(range > 0) || !isfinite(range)) return 1;
  e = floor(log10(range)) - 2;
  for (k = 0; k < 8; k++)
    for (m = 0; m < 3; m++) {
      double sep = mult[m] * pow(10, e + k);
      if (range / sep <= 7.0 + 1e-9) return sep;
    }
  return pow(10, e + 8);
}

static void gui_nice_ticks(double lo, double hi, int target, double *ticks, int *n, double *step_out) {
  double range = hi - lo, step, t;
  int k = 0;
  (void)target;
  *n = 0;
  if (!(range > 0) || !isfinite(range)) {
    if (isfinite(lo)) {
      ticks[0] = lo;
      *n = 1;
    }
    *step_out = 1;
    return;
  }
  step = gui_tick_sep(lo, hi);
  *step_out = step;
  {
    double i0 = ceil(lo / step - 1e-9);
    for (t = i0 * step; t <= hi + step * 1e-9 && k < 60; t = (i0 + k) * step) {
      ticks[k] = fabs(t) < step * 1e-9 ? 0 : t;
      k++;
    }
  }
  *n = k;
}

static void gui_extent_data(OV *d, double *lo, double *hi, int logscale) {
  oc_idx k, n;
  if (!d || !oc_hasdata_cls(d->cls) || d->cls == OC_CHAR) return;
  n = oc_numel(d);
  for (k = 0; k < n; k++) {
    double v = d->re[k];
    if (!isfinite(v) || (logscale && v <= 0)) continue;
    if (v < *lo) *lo = v;
    if (v > *hi) *hi = v;
  }
}

/* M x N x 3 image data holds colours; its c is 3 N */
static int gui_is_truecolor(const OV *C) { return oc_ndims(C) == 3 && oc_dim(C, 2) == 3; }
static oc_idx gui_image_cols(const OV *C) { return gui_is_truecolor(C) ? oc_dim(C, 1) : C->c; }

/* k: 0 X, 1 Y, 2 Z. Walks hggroup children too. */
static void gui_child_extent_walk(gui_obj *ax, gui_obj *par, int k, double *lo, double *hi, int *tight, int logscale) {
  int i;
  static const char *const dn[3] = {"XData", "YData", "ZData"};
  for (i = 0; i < par->nkids; i++) {
    gui_obj *c = par->kids[i];
    OV *d = NULL;
    if (!c->alive || gui_is(c, "Visible", "off")) continue;
    if (c->type == GT_HGGROUP) {
      gui_child_extent_walk(ax, c, k, lo, hi, tight, logscale);
      continue;
    }
    if (c->type == GT_SURFACE) {
      d = gui_get(c, dn[k]);
      gui_extent_data(d, lo, hi, logscale);
      continue;
    }
    if (c->type == GT_LINE && gui_get(c, "__constline__")) continue;
    if (c->type == GT_LINE || c->type == GT_PATCH) {
      d = gui_get(c, dn[k]);
      if (c->type == GT_PATCH && k < 2 && (!d || oc_isempty(d))) {
        /* Faces/Vertices form */
        OV *vt = gui_get(c, "Vertices");
        if (vt && oc_hasdata_cls(vt->cls) && vt->r > 0 && vt->c > k) {
          oc_idx q;
          for (q = 0; q < vt->r; q++) {
            double v = vt->re[(oc_idx)k * vt->r + q];
            if (isfinite(v) && (!logscale || v > 0)) {
              if (v < *lo) *lo = v;
              if (v > *hi) *hi = v;
            }
          }
        }
        continue;
      }
      if (c->type == GT_PATCH && k == 2 && (!d || oc_isempty(d))) {
        OV *vt = gui_get(c, "Vertices");
        if (vt && oc_hasdata_cls(vt->cls) && vt->r > 0 && vt->c > 2) gui_extent_data(vt, lo, hi, 0); /* approximate */
        continue;
      }
      gui_extent_data(d, lo, hi, logscale);
      continue;
    }
    if (c->type == GT_TEXT) {
      double p[3];
      if (k < 2 && gui_vec(c, "Position", p, 3) >= 2 && gui_is(c, "Units", "data")) {
        double v = p[k];
        if (v < *lo) *lo = v;
        if (v > *hi) *hi = v;
      }
      continue;
    }
    if (c->type == GT_IMAGE && k < 2) {
      OV *cd = gui_get(c, "CData");
      double r[2];
      int nr;
      *tight = 1;
      if (!cd || oc_isempty(cd)) continue;
      nr = gui_vec(c, dn[k], r, 2);
      if (nr < 1) {
        r[0] = 1;
        r[1] = (double)(k ? cd->r : gui_image_cols(cd));
      } else if (nr < 2)
        r[1] = r[0];
      {
        double cnt = (double)(k ? cd->r : gui_image_cols(cd)), half = cnt > 1 ? (r[1] - r[0]) / (cnt - 1) / 2 : 0.5;
        double a = fmin(r[0], r[1]) - half, b = fmax(r[0], r[1]) + half;
        if (a < *lo) *lo = a;
        if (b > *hi) *hi = b;
      }
    }
  }
}

static void gui_child_extent(gui_obj *ax, int k, double *lo, double *hi, int *tight, int logscale) {
  *lo = INFINITY;
  *hi = -INFINITY;
  *tight = 0;
  gui_child_extent_walk(ax, ax, k, lo, hi, tight, logscale);
}

static void gui_axis_lim(gui_obj *ax, int ylim, double *out) {
  static const char *const lims[3] = {"XLim", "YLim", "ZLim"}, *const modes[3] = {"XLimMode", "YLimMode", "ZLimMode"},
                           *const scales[3] = {"XScale", "YScale", "ZScale"};
  const char *lim = lims[ylim];
  const char *mode = modes[ylim];
  int logscale = gui_is(ax, scales[ylim], "log");
  double lo, hi, ticks[64], step;
  int tight, n;
  if (gui_is(ax, mode, "manual")) {
    double v[2];
    if (gui_vec(ax, lim, v, 2) == 2) {
      out[0] = v[0];
      out[1] = v[1];
      if (!isfinite(out[0]) || !isfinite(out[1])) { /* [-Inf Inf] style: auto per side */
        double a, b;
        int t2;
        gui_child_extent(ax, ylim, &a, &b, &t2, logscale);
        if (!isfinite(out[0])) out[0] = isfinite(a) ? a : 0;
        if (!isfinite(out[1])) out[1] = isfinite(b) ? b : 1;
      }
      return;
    }
  }
  gui_child_extent(ax, ylim, &lo, &hi, &tight, logscale);
  {
    static const char *const lm[3] = {"XLimitMethod", "YLimitMethod", "ZLimitMethod"};
    if (gui_is(ax, lm[ylim], "tight")) tight = 1;
  }
  if (!isfinite(lo) || !isfinite(hi)) {
    lo = logscale ? 1 : (ylim == 2 ? -1 : 0);
    hi = logscale ? 10 : 1;
  } else if (lo == hi) {
    double d = lo == 0 ? 1 : fabs(lo) * 0.1;
    lo -= d;
    hi += d;
  }
  if (logscale && tight && lo > 0) {
    /* the data's own limits */
  } else if (logscale) {
    lo = pow(10, floor(log10(lo)));
    hi = pow(10, ceil(log10(hi)));
    if (lo == hi) hi = lo * 10;
  } else if (!tight && !gui_is(ax, "__tight__", "on")) {
    gui_nice_ticks(lo, hi, 6, ticks, &n, &step);
    lo = floor(lo / step + 1e-9) * step;
    hi = ceil(hi / step - 1e-9) * step;
  } else if (gui_is(ax, "__tight__", "on") && !tight && ylim == 2) {
    /* axis tight on a Z extent without surfaces: keep data limits */
  }
  out[0] = lo;
  out[1] = hi;
}

/* effective colour limits: CLim when manual, otherwise the extent of the mapped data of the children */
static void gui_clim_walk(gui_obj *par, double *lo, double *hi) {
  int i;
  for (i = 0; i < par->nkids; i++) {
    gui_obj *c = par->kids[i];
    OV *d = NULL;
    if (!c->alive || gui_is(c, "Visible", "off")) continue;
    if (c->type == GT_HGGROUP) {
      gui_clim_walk(c, lo, hi);
      continue;
    }
    if (c->type == GT_SURFACE) {
      d = gui_get(c, "CData");
      if (!d || oc_isempty(d)) d = gui_get(c, "ZData");
    } else if (c->type == GT_PATCH) {
      if (gui_is(c, "CDataMapping", "direct")) continue;
      d = gui_get(c, "CData");
      if (d && d->c == 3 && d->r == 1) d = NULL;
    } else if (c->type == GT_IMAGE) {
      if (!gui_is(c, "CDataMapping", "scaled")) continue;
      d = gui_get(c, "CData");
      if (d && gui_is_truecolor(d)) d = NULL;
    }
    gui_extent_data(d, lo, hi, 0);
  }
}

static void gui_clim(gui_obj *ax, double *cl) {
  if (gui_is(ax, "CLimMode", "manual") && gui_vec(ax, "CLim", cl, 2) == 2) return;
  cl[0] = INFINITY;
  cl[1] = -INFINITY;
  gui_clim_walk(ax, &cl[0], &cl[1]);
  if (!isfinite(cl[0]) || !isfinite(cl[1])) {
    cl[0] = 0;
    cl[1] = 1;
  } else if (!(cl[1] > cl[0])) {
    if (cl[0] == cl[1]) {
      cl[0] -= 1;
      cl[1] += 1;
    }
  }
}
static void gui_axes_limits(gui_obj *ax, double *xl, double *yl) {
  gui_axis_lim(ax, 0, xl);
  gui_axis_lim(ax, 1, yl);
}

static double gui_axmap(double v, double lo, double hi, int logscale) {
  if (logscale) {
    if (v <= 0) return NAN;
    return (log10(v) - log10(lo)) / (log10(hi) - log10(lo));
  }
  return (v - lo) / (hi - lo);
}

/* data -> logical px (figure top-left origin) using the last rendered state */
static void gui_data_to_px(gui_obj *ax, double x, double y, double *px, double *py) {
  int xr = gui_is(ax, "XDir", "reverse"), yr = gui_is(ax, "YDir", "reverse");
  double fx = gui_axmap(x, ax->cache_xl[0], ax->cache_xl[1], gui_is(ax, "XScale", "log"));
  double fy = gui_axmap(y, ax->cache_yl[0], ax->cache_yl[1], gui_is(ax, "YScale", "log"));
  if (xr) fx = 1 - fx;
  if (yr) fy = 1 - fy;
  *px = ax->prx + fx * ax->prw;
  *py = ax->pry + (1 - fy) * ax->prh;
}

static void gui_px_to_data(gui_obj *ax, double px, double py, double *x, double *y) {
  double fx = ax->prw > 0 ? (px - ax->prx) / ax->prw : 0, fy = ax->prh > 0 ? 1 - (py - ax->pry) / ax->prh : 0;
  if (gui_is(ax, "XDir", "reverse")) fx = 1 - fx;
  if (gui_is(ax, "YDir", "reverse")) fy = 1 - fy;
  if (gui_is(ax, "XScale", "log")) *x = pow(10, log10(ax->cache_xl[0]) + fx * (log10(ax->cache_xl[1]) - log10(ax->cache_xl[0])));
  else *x = ax->cache_xl[0] + fx * (ax->cache_xl[1] - ax->cache_xl[0]);
  if (gui_is(ax, "YScale", "log")) *y = pow(10, log10(ax->cache_yl[0]) + fy * (log10(ax->cache_yl[1]) - log10(ax->cache_yl[0])));
  else *y = ax->cache_yl[0] + fy * (ax->cache_yl[1] - ax->cache_yl[0]);
}

static void gui_fmt_tick(double v, double step, char *buf, size_t n) {
  int dec = 0;
  if (step < 1) dec = (int)ceil(-log10(step) - 1e-9);
  if (dec > 10) dec = 10;
  if (fabs(v) < step * 1e-6) v = 0;
  snprintf(buf, n, "%.*f", dec, v);
  if (strchr(buf, '.')) { /* Octave prints the shortest form: 1, 0.5, 0.25 */
    size_t l = strlen(buf);
    while (l > 0 && buf[l - 1] == '0') buf[--l] = 0;
    if (l > 0 && buf[l - 1] == '.') buf[--l] = 0;
  }
  if (!strcmp(buf, "-0")) strcpy(buf, "0");
}

static int gui_linestyle(gui_obj *o) {
  char b[8];
  const char *ls = gui_strp(o, "LineStyle", b, sizeof b);
  if (!strcmp(ls, "none")) return -1;
  if (!strcmp(ls, "--")) return 1;
  if (!strcmp(ls, ":")) return 2;
  if (!strcmp(ls, "-.")) return 3;
  return 0;
}

static double gui_pt(double pt, double s) { return pt * (96.0 / 72.0) * s; }

static void gui_paint_line(gui_obj *ax, gui_obj *ln, gcv *cv) {
  OV *X = gui_get(ln, "XData"), *Y = gui_get(ln, "YData");
  double s = cv->s, c[3] = {0, 0.447, 0.741}, lw, *px, *py;
  oc_idx n, k;
  int ls, mk;
  char mb[8];
  uint32_t col;
  if (!Y || !oc_hasdata_cls(Y->cls) || oc_isempty(Y)) return;
  n = oc_numel(Y);
  if (X && oc_hasdata_cls(X->cls) && oc_numel(X) < n) n = oc_numel(X);
  gui_color(ln, "Color", c);
  col = gr_rgb(c, 1);
  lw = gui_pt(gui_num(ln, "LineWidth", 0.5), s);
  if (lw < 0.9 * s) lw = 0.9 * s;
  px = (double *)oc_malloc(sizeof(double) * (size_t)(n + 1));
  py = (double *)oc_malloc(sizeof(double) * (size_t)(n + 1));
  for (k = 0; k < n; k++) {
    double xv = X && oc_hasdata_cls(X->cls) ? X->re[k] : (double)(k + 1), yv = Y->re[k], a, b;
    gui_data_to_px(ax, xv, yv, &a, &b);
    px[k] = a * s;
    py[k] = b * s;
  }
  ls = gui_linestyle(ln);
  if (ls >= 0) gr_polyline(cv, px, py, (int)n, lw, ls, col, 0);
  gui_strp(ln, "Marker", mb, sizeof mb);
  mk = mb[0];
  if (!strcmp(mb, "none")) mk = 0;
  if (!strcmp(mb, "square")) mk = 's';
  if (!strcmp(mb, "diamond")) mk = 'd';
  if (!strcmp(mb, "pentagram")) mk = 'p';
  if (!strcmp(mb, "hexagram")) mk = 'h';
  if (mk) {
    double ms = gui_pt(gui_num(ln, "MarkerSize", 6), s), ec[3], fc[3];
    uint32_t edge = col, face = 0;
    char b2[16];
    if (gui_color(ln, "MarkerEdgeColor", ec)) edge = gr_rgb(ec, 1);
    if (gui_color(ln, "MarkerFaceColor", fc)) face = gr_rgb(fc, 1);
    else if (!strcmp(gui_strp(ln, "MarkerFaceColor", b2, sizeof b2), "auto")) face = col;
    for (k = 0; k < n; k++)
      if (isfinite(px[k]) && isfinite(py[k])) gr_marker(cv, mk, px[k], py[k], ms, edge, face, fmax(lw * 0.9, s));
  }
  free(px);
  free(py);
}

/* colour of face f of a patch from its CData (flat mapping through the colormap and CLim) */
static int gui_patch_flat_color(gui_obj *ax, gui_obj *pa, int f, int nfaces, double *rgb) {
  OV *cd = gui_get(pa, "CData");
  gui_obj *fig = gui_figure_of(ax);
  double v, cl[2];
  if (!cd || !oc_hasdata_cls(cd->cls) || oc_isempty(cd) || cd->cls == OC_CHAR) return 0;
  if (cd->r == 1 && cd->c == 3 && nfaces == 1 && 0) return 0;
  if (cd->r == 1 || cd->c == 1) v = cd->re[(oc_idx)f < oc_numel(cd) ? f : oc_numel(cd) - 1];
  else v = cd->re[(oc_idx)(f < cd->c ? f : cd->c - 1) * cd->r];
  if (gui_is(pa, "CDataMapping", "direct")) {
    OV *cm = fig ? gui_get(fig, "Colormap") : NULL;
    oc_idx n = cm && cm->c == 3 && cm->r > 0 ? cm->r : 64;
    gui_colormap(fig, (floor(v) - 1 + 0.5) / (double)n, rgb);
    return 1;
  }
  gui_clim(ax, cl);
  gui_colormap(fig, (v - cl[0]) / (cl[1] - cl[0]), rgb);
  return 1;
}

static void gui_paint_patch(gui_obj *ax, gui_obj *pa, gcv *cv) {
  OV *X = gui_get(pa, "XData"), *Y = gui_get(pa, "YData"), *F = gui_get(pa, "Faces"), *Vt = gui_get(pa, "Vertices");
  double s = cv->s, fc[3] = {0, 0, 0}, ec[3] = {0, 0, 0};
  int hasf, hase, fflat, eflat, use_fv, nfaces, f;
  double alpha = gui_num(pa, "FaceAlpha", 1);
  use_fv = F && Vt && oc_hasdata_cls(F->cls) && oc_hasdata_cls(Vt->cls) && !oc_isempty(F) && !oc_isempty(Vt) && Vt->c >= 2;
  if (!use_fv && (!X || !Y || !oc_hasdata_cls(X->cls) || !oc_hasdata_cls(Y->cls) || oc_isempty(X))) return;
  hasf = gui_color(pa, "FaceColor", fc);
  hase = gui_color(pa, "EdgeColor", ec);
  fflat = !hasf && (gui_is(pa, "FaceColor", "flat") || gui_is(pa, "FaceColor", "interp"));
  eflat = !hase && (gui_is(pa, "EdgeColor", "flat") || gui_is(pa, "EdgeColor", "interp"));
  nfaces = use_fv ? (int)F->r : (int)X->c;
  for (f = 0; f < nfaces; f++) {
    double xs[1024], ys[1024];
    int m = 0, brk = 0, k;
    double facec[3], edgec[3];
    if (use_fv) {
      for (k = 0; k < F->c && m < 1024; k++) {
        double idx = F->re[(oc_idx)k * F->r + f], a, b;
        int ii;
        if (!isfinite(idx)) {
          brk = 1;
          continue;
        }
        ii = (int)idx - 1;
        if (ii < 0 || ii >= Vt->r) continue;
        if (!isfinite(Vt->re[ii]) || !isfinite(Vt->re[Vt->r + ii])) {
          brk = 1;
          xs[m] = NAN;
          ys[m] = NAN;
          m++;
          continue;
        }
        gui_data_to_px(ax, Vt->re[ii], Vt->re[Vt->r + ii], &a, &b);
        xs[m] = a * s;
        ys[m] = b * s;
        m++;
      }
    } else {
      oc_idx r;
      for (r = 0; r < X->r && m < 1024; r++) {
        double a, b, xv = X->re[(oc_idx)f * X->r + r],
                     yv = ((oc_idx)f * Y->r + r) < oc_numel(Y) ? Y->re[(oc_idx)f * Y->r + r] : 0;
        if (!isfinite(xv) || !isfinite(yv)) {
          brk = 1;
          continue;
        }
        gui_data_to_px(ax, xv, yv, &a, &b);
        xs[m] = a * s;
        ys[m] = b * s;
        m++;
      }
    }
    facec[0] = fc[0];
    facec[1] = fc[1];
    facec[2] = fc[2];
    edgec[0] = ec[0];
    edgec[1] = ec[1];
    edgec[2] = ec[2];
    if (fflat && !gui_patch_flat_color(ax, pa, f, nfaces, facec)) {
      facec[0] = 0;
      facec[1] = 0.447;
      facec[2] = 0.741;
    }
    if (eflat && !gui_patch_flat_color(ax, pa, f, nfaces, edgec)) {
      edgec[0] = 0;
      edgec[1] = 0.447;
      edgec[2] = 0.741;
    }
    if (m >= 3 && (hasf || fflat) && !brk) gr_polygon(cv, xs, ys, m, gr_rgb(facec, alpha));
    if (m >= 2 && (hase || eflat) && gui_linestyle(pa) >= 0) {
      double lw = fmax(gui_pt(gui_num(pa, "LineWidth", 0.5), s), 0.9 * s);
      int ea = 0;
      uint32_t ecol = gr_rgb(edgec, gui_num(pa, "EdgeAlpha", 1));
      (void)ea;
      if (!brk) gr_polyline(cv, xs, ys, m, lw, gui_linestyle(pa), ecol, m >= 3);
      else { /* runs separated by NaN vertices stay open */
        int start = 0;
        for (k = 0; k <= m; k++)
          if (k == m || !isfinite(xs[k])) {
            if (k - start >= 2) gr_polyline(cv, xs + start, ys + start, k - start, lw, gui_linestyle(pa), ecol, 0);
            start = k + 1;
          }
      }
    }
  }
}
/* colour at 0 <= t <= 1 of the colormap cm (may be NULL: gray) */
static void gui_cmap_color(const OV *cm, double t, double *rgb) {
  if (cm && oc_hasdata_cls(cm->cls) && cm->c == 3 && cm->r > 0) {
    oc_idx n = cm->r, i;
    if (!isfinite(t)) t = 0;
    i = (oc_idx)floor(t * n);
    if (i < 0) i = 0;
    if (i >= n) i = n - 1;
    rgb[0] = cm->re[i];
    rgb[1] = cm->re[n + i];
    rgb[2] = cm->re[2 * n + i];
    return;
  }
  rgb[0] = rgb[1] = rgb[2] = t;
}
static void gui_colormap(gui_obj *fig, double t, double *rgb) { gui_cmap_color(fig ? gui_get(fig, "Colormap") : NULL, t, rgb); }

/* Cell edges of an image along one direction in whole device pixels, so that neighbouring cells meet
   without seams: cell k of the n between the data positions d[0] and d[1] covers e[2k] to e[2k+1]. */
static double *gui_image_edges(gui_obj *ax, int vert, const double *d, oc_idx n, double s) {
  double *e = (double *)oc_malloc(sizeof(double) * 2 * (size_t)n);
  double half = n > 1 ? (d[1] - d[0]) / (double)(n - 1) / 2 : (d[1] - d[0]) / 2 + 0.5;
  oc_idx k;
  for (k = 0; k < n; k++) {
    double m = n > 1 ? d[0] + (d[1] - d[0]) * k / (double)(n - 1) : (d[0] + d[1]) / 2, a, b, unused;
    if (vert) {
      gui_data_to_px(ax, ax->cache_xl[0], m - half, &unused, &a);
      gui_data_to_px(ax, ax->cache_xl[0], m + half, &unused, &b);
    } else {
      gui_data_to_px(ax, m - half, ax->cache_yl[0], &a, &unused);
      gui_data_to_px(ax, m + half, ax->cache_yl[0], &b, &unused);
    }
    e[2 * k] = floor(fmin(a, b) * s + 0.5);
    e[2 * k + 1] = floor(fmax(a, b) * s + 0.5);
    if (e[2 * k + 1] <= e[2 * k] && fmax(a, b) > fmin(a, b)) e[2 * k + 1] = e[2 * k] + 1;
  }
  return e;
}

static void gui_paint_image(gui_obj *ax, gui_obj *im, gcv *cv) {
  OV *C = gui_get(im, "CData");
  gui_obj *fig = gui_figure_of(ax);
  double xd[2], yd[2], cl[2], s = cv->s, *ex, *ey;
  OV *cm = fig ? gui_get(fig, "Colormap") : NULL;
  oc_idx r, c, nmap = cm && cm->c == 3 ? cm->r : 64;
  oc_idx nc;
  int nx, ny, scaled = gui_is(im, "CDataMapping", "scaled"), truecolor;
  if (!C || !oc_hasdata_cls(C->cls) || oc_isempty(C)) return;
  nc = gui_image_cols(C);
  truecolor = gui_is_truecolor(C);
  nx = gui_vec(im, "XData", xd, 2);
  ny = gui_vec(im, "YData", yd, 2);
  if (nx < 1) { xd[0] = 1; xd[1] = (double)nc; } else if (nx < 2) xd[1] = xd[0] + (double)nc - 1;
  if (ny < 1) { yd[0] = 1; yd[1] = (double)C->r; } else if (ny < 2) yd[1] = yd[0] + (double)C->r - 1;
  if (!truecolor && (gui_vec(ax, "CLim", cl, 2) < 2 || gui_is(ax, "CLimMode", "auto"))) {
    oc_idx k;
    cl[0] = INFINITY;
    cl[1] = -INFINITY;
    for (k = 0; k < oc_numel(C); k++)
      if (isfinite(C->re[k])) {
        if (C->re[k] < cl[0]) cl[0] = C->re[k];
        if (C->re[k] > cl[1]) cl[1] = C->re[k];
      }
    if (!(cl[1] > cl[0])) cl[1] = cl[0] + 1;
  }
  ex = gui_image_edges(ax, 0, xd, nc, s);
  ey = gui_image_edges(ax, 1, yd, C->r, s);
  for (r = 0; r < C->r; r++)
    for (c = 0; c < nc; c++) {
      double rgb[3], v = C->re[c * C->r + r], t;
      if (truecolor) {
        double top = C->cls == OC_UINT8 ? 255.0 : C->cls == OC_UINT16 ? 65535.0 : 1.0;
        int k;
        for (k = 0; k < 3; k++) {
          v = C->re[(c + k * nc) * C->r + r] / top;
          rgb[k] = v > 0 ? (v < 1 ? v : 1) : 0; /* NaN is black */
        }
        gr_fill_rect(cv, ex[2 * c], ey[2 * r], ex[2 * c + 1], ey[2 * r + 1], gr_rgb(rgb, 1));
        continue;
      }
      if (scaled) t = (v - cl[0]) / (cl[1] - cl[0]);
      else t = (floor(v) - 1 + 0.5) / (double)nmap;
      if (C->cls == OC_LOGICAL || C->cls == OC_UINT8) {
        if (C->cls == OC_LOGICAL) t = v;
        else if (!scaled) t = (v + 0.5) / 256.0;
      }
      gui_cmap_color(cm, t, rgb);
      gr_fill_rect(cv, ex[2 * c], ey[2 * r], ex[2 * c + 1], ey[2 * r + 1], gr_rgb(rgb, 1));
    }
  free(ex);
  free(ey);
}

/* text at an arbitrary angle (degrees, counter-clockwise): drawn upright into a coverage mask and resampled */
static void gr_text_angle(gcv *cv, gf_face *f, double px, const char *s, double x, double y, int halign, int valign,
                          uint32_t c, double deg) {
  double w = gr_text_w(f, px, s), asc = gf_ascent(f, px), desc = gf_descent(f, px), h = asc + desc;
  int bw = (int)ceil(w) + 6, bh = (int)ceil(h) + 6, i, j;
  uint32_t *buf;
  gcv t;
  double th = deg * 3.14159265358979323846 / 180.0, cs = cos(th), sn = sin(th), ax0, ay0, half;
  int x0, y0, x1, y1;
  if (bw < 4 || bh < 4) return;
  buf = (uint32_t *)oc_malloc(sizeof(uint32_t) * (size_t)bw * (size_t)bh);
  for (i = 0; i < bw * bh; i++) buf[i] = 0xFF000000u;
  t.p = buf;
  t.w = bw;
  t.h = bh;
  t.cx0 = 0;
  t.cy0 = 0;
  t.cx1 = bw;
  t.cy1 = bh;
  t.s = 1.0;
  gr_text(&t, f, px, s, 3, 3, 0, 0, 0xFFFFFFFFu, 0);
  ax0 = halign == 1 ? 3 + w / 2 : halign == 2 ? 3 + w : 3;
  ay0 = valign == 0 ? 3 : valign == 1 ? 3 + h / 2 : valign == 2 ? 3 + h : 3 + asc;
  half = hypot(w, h) + 4;
  x0 = (int)floor(x - half);
  x1 = (int)ceil(x + half);
  y0 = (int)floor(y - half);
  y1 = (int)ceil(y + half);
  for (j = y0; j < y1; j++) {
    if (j < cv->cy0 || j >= cv->cy1) continue;
    for (i = x0; i < x1; i++) {
      double dx = i + 0.5 - x, dy = j + 0.5 - y, u, v, fx, fy, cov;
      int ix, iy;
      if (i < cv->cx0 || i >= cv->cx1) continue;
      u = dx * cs - dy * sn;
      v = dx * sn + dy * cs;
      fx = ax0 + u - 0.5;
      fy = ay0 + v - 0.5;
      ix = (int)floor(fx);
      iy = (int)floor(fy);
      if (ix < 0 || iy < 0 || ix + 1 >= bw || iy + 1 >= bh) continue;
      {
        double tx = fx - ix, ty = fy - iy;
        double c00 = (buf[iy * bw + ix] & 255) / 255.0, c10 = (buf[iy * bw + ix + 1] & 255) / 255.0,
               c01 = (buf[(iy + 1) * bw + ix] & 255) / 255.0, c11 = (buf[(iy + 1) * bw + ix + 1] & 255) / 255.0;
        cov = (c00 * (1 - tx) + c10 * tx) * (1 - ty) + (c01 * (1 - tx) + c11 * tx) * ty;
      }
      if (cov > 0.01) gr_blend(cv->p + (size_t)j * (size_t)cv->w + (size_t)i, c, cov);
    }
  }
  free(buf);
}

static void gui_paint_text_obj(gui_obj *ax, gui_obj *t, gcv *cv) {
  double p[3] = {0, 0, 0}, s = cv->s, x, y, fpx, c[3] = {0, 0, 0}, rot = gui_num(t, "Rotation", 0);
  gf_face *f;
  char *str;
  int ha = 0, va = 1;
  gui_vec(t, "Position", p, 3);
  if (gui_is(t, "Units", "normalized")) {
    x = ax->prx + p[0] * ax->prw;
    y = ax->pry + (1 - p[1]) * ax->prh;
  } else if (gui_is(t, "Units", "pixels")) {
    x = ax->prx + p[0];
    y = ax->pry + ax->prh - p[1];
  } else if (!gui_project3d(ax, p, &x, &y))
    gui_data_to_px(ax, p[0], p[1], &x, &y);
  f = gui_font(t, &fpx);
  gui_color(t, "Color", c);
  if (gui_is(t, "HorizontalAlignment", "center")) ha = 1;
  else if (gui_is(t, "HorizontalAlignment", "right")) ha = 2;
  if (gui_is(t, "VerticalAlignment", "top") || gui_is(t, "VerticalAlignment", "cap")) va = 0;
  else if (gui_is(t, "VerticalAlignment", "bottom")) va = 2;
  else if (gui_is(t, "VerticalAlignment", "baseline")) va = 3;
  str = gui_string_all(t);
  {
    double bgc[3];
    if (gui_color(t, "BackgroundColor", bgc)) {
      double w = gr_tex(cv, f, fpx * s, str, 0, 0, 0, 0, 0, 0, 1), h = fpx * s * 1.3;
      double bx = x * s - (ha == 1 ? w / 2 : ha == 2 ? w : 0), by = y * s - (va == 0 ? 0 : va == 1 ? h / 2 : h);
      gr_fill_rect(cv, bx - 2 * s, by, bx + w + 2 * s, by + h, gr_rgb(bgc, 1));
    }
  }
  if (fabs(rot) > 0.5 && fabs(rot - 90) >= 1 && isfinite(rot))
    gr_text_angle(cv, f, fpx * s, str, x * s, y * s, ha, va, gr_rgb(c, 1), rot);
  else if (gui_is(t, "Interpreter", "none"))
    gr_text(cv, f, fpx * s, str, x * s, y * s, ha, va, gr_rgb(c, 1), fabs(rot - 90) < 1);
  else
    gr_tex(cv, f, fpx * s, str, x * s, y * s, ha, va, gr_rgb(c, 1), fabs(rot - 90) < 1, 0);
  free(str);
}

static void gui_paint_legend(gui_obj *ax, gui_obj *lg, gcv *cv);

/* T (freed or returned) as gr_tex shall get it: with Interpreter "none" of L its special characters are escaped */
static char *gui_tex_literal(gui_obj *l, char *t) {
  char *r, *w;
  const char *p;
  if (!gui_is(l, "Interpreter", "none") || !strpbrk(t, "\\{}_^")) return t;
  w = r = (char *)oc_malloc(2 * strlen(t) + 1);
  for (p = t; *p; p++) {
    if (strchr("\\{}_^", *p)) *w++ = '\\';
    *w++ = *p;
  }
  *w = 0;
  free(t);
  return r;
}

static char *gui_label_text(gui_obj *l) { return gui_tex_literal(l, gui_string_all(l)); }

static gui_obj *gui_label_obj(gui_obj *ax, const char *prop) {
  OV *v = gui_get(ax, prop);
  if (!v || !oc_hasdata_cls(v->cls) || oc_numel(v) != 1) return NULL;
  return gui_from_handle(v->re[0]);
}

static int g3_patch_scene(gui_obj *c);

/* children of an axes (or of an hggroup inside it) painted with the 2-D primitives */
static void gui_paint_children2d(gui_obj *ax, gui_obj *par, gcv *cv, double x0, double y0, double x1, double y1, int *save) {
  int i;
  for (i = 0; i < par->nkids; i++) {
    gui_obj *c = par->kids[i];
    int sv2[4];
    if (!c->alive || gui_is(c, "Visible", "off") || gui_is(c, "__axlabel__", "on")) continue;
    if (c->type == GT_HGGROUP) {
      gui_paint_children2d(ax, c, cv, x0, y0, x1, y1, save);
      continue;
    }
    if (c->type == GT_SURFACE || c->type == GT_LIGHT) continue;
    if (c->type == GT_PATCH && g3_patch_scene(c)) continue;
    if (c->type == GT_TEXT && gui_is(c, "Clipping", "off")) gr_clip_pop(cv, save), gr_clip_push(cv, 0, 0, cv->w, cv->h, sv2);
    if (c->type == GT_LINE && gui_get(c, "__constline__")) { /* xline / yline: span the current limits */
      double a[2], b[2];
      int yl = gui_is(c, "__constline__", "y");
      OV *Xd = gui_get(c, "XData"), *Yd = gui_get(c, "YData");
      if (Xd && Yd && oc_numel(Xd) == 2 && oc_numel(Yd) == 2) {
        if (yl) {
          a[0] = ax->cache_xl[0];
          a[1] = ax->cache_xl[1];
          b[0] = b[1] = Yd->re[0];
          gui_put(c, "XData", gui_vecv(2, a));
        } else {
          a[0] = ax->cache_yl[0];
          a[1] = ax->cache_yl[1];
          b[0] = b[1] = Xd->re[0];
          gui_put(c, "YData", gui_vecv(2, a));
        }
      }
    }
    if (c->type == GT_LINE) gui_paint_line(ax, c, cv);
    else if (c->type == GT_PATCH) gui_paint_patch(ax, c, cv);
    else if (c->type == GT_IMAGE) gui_paint_image(ax, c, cv);
    else if (c->type == GT_TEXT) gui_paint_text_obj(ax, c, cv);
    if (c->type == GT_TEXT && gui_is(c, "Clipping", "off")) gr_clip_pop(cv, sv2), gr_clip_push(cv, x0, y0, x1, y1, save);
  }
}

/* Minor ticks between and around the N major ones of T: 2..9 of every decade on a log axis, else four
   between two major ticks, as in Octave. Returns their number, at most 640 (the size of OUT). */
static int gui_minor_ticks(int logscale, const double *lim, const double *t, int n, double *out) {
  int m = 0, k, i;
  if (logscale) {
    double d;
    if (!(lim[0] > 0) || log10(lim[1] / lim[0]) > 60) return 0;
    for (d = floor(log10(lim[0])); d <= ceil(log10(lim[1])); d++)
      for (i = 2; i <= 9; i++) {
        double v = i * pow(10, d);
        if (v > lim[0] && v < lim[1] && m < 640) out[m++] = v;
      }
    return m;
  }
  for (k = -1; k < n && n > 1; k++) {
    double a = k < 0 ? 2 * t[0] - t[1] : t[k], step = k < 0 ? t[1] - t[0] : k + 1 < n ? t[k + 1] - t[k] : t[k] - t[k - 1];
    for (i = 1; i <= 4; i++) {
      double v = a + step * i / 5;
      if (v > lim[0] && v < lim[1] && m < 640) out[m++] = v;
    }
  }
  return m;
}

static void gui_paint_axes(gui_obj *ax, gcv *cv) {  static const double def_axc[3] = {0.15, 0.15, 0.15}, def_grid[3] = {0.15, 0.15, 0.15};
  double s = cv->s, x0, y0, x1, y1, xl[2], yl[2], fpx, xt[64], yt[64], xstep, ystep, tl;
  int nxt = 0, nyt = 0, k, save[4], i;
  double axc[3], ayc[3], gc[3];
  gf_face *f = gui_font(ax, &fpx);
  double ga = gui_num(ax, "GridAlpha", 0.15), lw = fmax(gui_pt(gui_num(ax, "LineWidth", 0.5), s), 0.9 * s);
  int box = gui_on(ax, "Box"), xlog = gui_is(ax, "XScale", "log"), ylog = gui_is(ax, "YScale", "log");
  int visible = !gui_is(ax, "Visible", "off");
  double maxytw = 0;
  gui_obj *lbl;
  if (gui_axes_is3d(ax)) {
    gui_paint_axes3d(ax, cv);
    return;
  }
  x0 = ax->lx;
  y0 = ax->ly;
  x1 = ax->lx + ax->lw;
  y1 = ax->ly + ax->lh;
  ax->prx = x0;
  ax->pry = y0;
  ax->prw = ax->lw;
  ax->prh = ax->lh;
  gui_axes_limits(ax, xl, yl);
  if (!xlog && !ylog && (gui_is(ax, "DataAspectRatioMode", "manual") || gui_is(ax, "PlotBoxAspectRatioMode", "manual")) &&
      xl[1] > xl[0] && yl[1] > yl[0]) {
    /* axis equal / square / daspect / pbaspect: the plot box shrinks to the required aspect, centred */
    double da[3] = {1, 1, 1}, pb[3] = {1, 1, 1}, ar, w = x1 - x0, h = y1 - y0;
    if (gui_is(ax, "DataAspectRatioMode", "manual")) {
      gui_vec(ax, "DataAspectRatio", da, 3);
      ar = da[0] > 0 && da[1] > 0 ? ((yl[1] - yl[0]) / da[1]) / ((xl[1] - xl[0]) / da[0]) : 1;
    } else {
      gui_vec(ax, "PlotBoxAspectRatio", pb, 3);
      ar = pb[0] > 0 && pb[1] > 0 ? pb[1] / pb[0] : 1;
    }
    if (w > 0 && h > 0 && ar > 0) {
      if (h / w > ar) {
        double nh = w * ar;
        y0 += (h - nh) / 2;
        y1 = y0 + nh;
      } else {
        double nw = h / ar;
        x0 += (w - nw) / 2;
        x1 = x0 + nw;
      }
      ax->prx = x0;
      ax->pry = y0;
      ax->prw = x1 - x0;
      ax->prh = y1 - y0;
    }
  }
  ax->cache_xl[0] = xl[0];
  ax->cache_xl[1] = xl[1];
  ax->cache_yl[0] = yl[0];
  ax->cache_yl[1] = yl[1];
  if (!gui_color(ax, "XColor", axc)) memcpy(axc, def_axc, sizeof axc);
  if (!gui_color(ax, "YColor", ayc)) memcpy(ayc, def_axc, sizeof ayc);
  if (!gui_color(ax, "GridColor", gc)) memcpy(gc, def_grid, sizeof gc);
  fpx *= s;
  x0 *= s;
  y0 *= s;
  x1 *= s;
  y1 *= s;
  tl = fmax(4 * s, 0.01 * fmax(x1 - x0, y1 - y0));
  if (visible) {
    double bgc[3];
    if (gui_color(ax, "Color", bgc)) gr_fill_rect(cv, x0, y0, x1, y1, gr_rgb(bgc, 1));
  }
  /* ticks */
  if (xlog) {
    double d;
    for (d = floor(log10(xl[0])); d <= ceil(log10(xl[1])) && nxt < 60; d++)
      if (pow(10, d) >= xl[0] * (1 - 1e-9) && pow(10, d) <= xl[1] * (1 + 1e-9)) xt[nxt++] = pow(10, d);
    xstep = 1;
  } else {
    OV *tv = gui_is(ax, "XTickMode", "manual") ? gui_get(ax, "XTick") : NULL;
    if (tv && oc_hasdata_cls(tv->cls)) {
      for (k = 0; k < oc_numel(tv) && nxt < 64; k++) xt[nxt++] = tv->re[k];
      xstep = nxt > 1 ? fabs(xt[1] - xt[0]) : 1;
    } else
      gui_nice_ticks(xl[0], xl[1], (int)fmax(2, fmin(10, (x1 - x0) / (fpx * 5.5))), xt, &nxt, &xstep);
  }
  if (ylog) {
    double d;
    for (d = floor(log10(yl[0])); d <= ceil(log10(yl[1])) && nyt < 60; d++)
      if (pow(10, d) >= yl[0] * (1 - 1e-9) && pow(10, d) <= yl[1] * (1 + 1e-9)) yt[nyt++] = pow(10, d);
    ystep = 1;
  } else {
    OV *tv = gui_is(ax, "YTickMode", "manual") ? gui_get(ax, "YTick") : NULL;
    if (tv && oc_hasdata_cls(tv->cls)) {
      for (k = 0; k < oc_numel(tv) && nyt < 64; k++) yt[nyt++] = tv->re[k];
      ystep = nyt > 1 ? fabs(yt[1] - yt[0]) : 1;
    } else
      gui_nice_ticks(yl[0], yl[1], (int)fmax(2, fmin(10, (y1 - y0) / (fpx * 2.6))), yt, &nyt, &ystep);
  }
  /* grid */
  if (visible) {
    double mt[640], ma = gui_num(ax, "MinorGridAlpha", 0.25) * 0.6;
    int mx = gui_on(ax, "XMinorGrid"), my = gui_on(ax, "YMinorGrid"), nm;
    uint32_t mc = gr_rgb(gc, ma);
    nm = mx ? gui_minor_ticks(xlog, xl, xt, nxt, mt) : 0;
    for (k = 0; k < nm; k++) {
      double px[2], py[2] = {y0, y1}, y_;
      gui_data_to_px(ax, mt[k], yl[0], &px[0], &y_);
      px[0] = px[1] = floor(px[0] * s) + 0.5;
      gr_polyline(cv, px, py, 2, fmax(0.8 * s, 1), 2, mc, 0);
    }
    nm = my ? gui_minor_ticks(ylog, yl, yt, nyt, mt) : 0;
    for (k = 0; k < nm; k++) {
      double px[2] = {x0, x1}, py[2], x_;
      gui_data_to_px(ax, xl[0], mt[k], &x_, &py[0]);
      py[0] = py[1] = floor(py[0] * s) + 0.5;
      gr_polyline(cv, px, py, 2, fmax(0.8 * s, 1), 2, mc, 0);
    }
  }
  if (visible && gui_on(ax, "XGrid"))
    for (k = 0; k < nxt; k++) {
      double px, py;
      gui_data_to_px(ax, xt[k], yl[0], &px, &py);
      px *= s;
      if (px > x0 + 0.5 && px < x1 - 0.5) gr_vline(cv, px, y0, y1, fmax(0.8 * s, 1), gr_rgb(gc, ga));
    }
  if (visible && gui_on(ax, "YGrid"))
    for (k = 0; k < nyt; k++) {
      double px, py;
      gui_data_to_px(ax, xl[0], yt[k], &px, &py);
      py *= s;
      if (py > y0 + 0.5 && py < y1 - 0.5) gr_hline(cv, x0, x1, py, fmax(0.8 * s, 1), gr_rgb(gc, ga));
    }
  /* children */
  gr_clip_push(cv, x0, y0, x1, y1, save);
  gui_paint_scene2d(ax, cv, x0, y0, x1, y1);
  gui_paint_children2d(ax, ax, cv, x0, y0, x1, y1, save);
  gr_clip_pop(cv, save);
  if (!visible) goto labels;
  /* axis lines, ticks and labels */
  {
    uint32_t cx = gr_rgb(axc, 1), cy = gr_rgb(ayc, 1);
    int xtop = gui_is(ax, "XAxisLocation", "top"), yright = gui_is(ax, "YAxisLocation", "right");
    double ax_y = xtop ? y0 : y1, ay_x = yright ? x1 : x0;
    int tin = !gui_is(ax, "TickDir", "out");
    char buf[64];
    gr_hline(cv, x0 - lw / 2, x1 + lw / 2, ax_y, lw, cx);
    gr_vline(cv, ay_x, y0 - lw / 2, y1 + lw / 2, lw, cy);
    if (box) {
      gr_hline(cv, x0 - lw / 2, x1 + lw / 2, xtop ? y1 : y0, lw, cx);
      gr_vline(cv, yright ? x0 : x1, y0 - lw / 2, y1 + lw / 2, lw, cy);
    }
    {
      double mt[640], ml = tl / 2, p, q;
      int nm = gui_on(ax, "XMinorTick") ? gui_minor_ticks(xlog, xl, xt, nxt, mt) : 0;
      for (k = 0; k < nm; k++) {
        gui_data_to_px(ax, mt[k], yl[0], &p, &q);
        p *= s;
        gr_vline(cv, p, tin == xtop ? ax_y : ax_y - ml, tin == xtop ? ax_y + ml : ax_y, lw, cx);
        if (box) gr_vline(cv, p, xtop ? y1 - ml : y0, xtop ? y1 : y0 + ml, lw, cx);
      }
      nm = gui_on(ax, "YMinorTick") ? gui_minor_ticks(ylog, yl, yt, nyt, mt) : 0;
      for (k = 0; k < nm; k++) {
        gui_data_to_px(ax, xl[0], mt[k], &p, &q);
        q *= s;
        gr_hline(cv, tin == yright ? ay_x - ml : ay_x, tin == yright ? ay_x : ay_x + ml, q, lw, cy);
        if (box) gr_hline(cv, yright ? x0 : x1 - ml, yright ? x0 + ml : x1, q, lw, cy);
      }
    }
    for (k = 0; k < nxt; k++) {
      double px, py;
      gui_data_to_px(ax, xt[k], yl[0], &px, &py);
      px *= s;
      if (px < x0 - 0.5 || px > x1 + 0.5) continue;
      gr_vline(cv, px, tin ? (xtop ? ax_y : ax_y - tl) : (xtop ? ax_y - tl : ax_y), tin ? (xtop ? ax_y + tl : ax_y) : (xtop ? ax_y : ax_y + tl), lw, cx);
      if (box) gr_vline(cv, px, xtop ? y1 - tl : y0, xtop ? y1 : y0 + tl, lw, cx);
      if (xlog) {
        snprintf(buf, sizeof buf, "10^{%d}", (int)lround(log10(xt[k])));
        gr_tex(cv, f, fpx, buf, px, xtop ? ax_y - (tin ? 3 : tl + 3) * 1 - 3 * s : ax_y + (tin ? 4 * s : tl + 4 * s), 1,
               xtop ? 2 : 0, cx, 0, 0);
      } else {
        OV *lv = gui_is(ax, "XTickLabelMode", "manual") ? gui_get(ax, "XTickLabel") : NULL;
        if (lv) {
          gui_obj tmp;
          memset(&tmp, 0, sizeof tmp);
          (void)tmp;
          if (lv->cls == OC_CELL && k < oc_numel(lv)) {
            char *t = oc_to_cstr(lv->cell[k]);
            snprintf(buf, sizeof buf, "%s", t);
            free(t);
          } else if (lv->cls == OC_CHAR && k < lv->r) {
            char *t = oc_row_cstr(lv, k);
            snprintf(buf, sizeof buf, "%s", t);
            free(t);
          } else
            buf[0] = 0;
        } else
          gui_fmt_tick(xt[k], xstep, buf, sizeof buf);
        gr_text(cv, f, fpx, buf, px, xtop ? ax_y - (tin ? 4 * s : tl + 4 * s) : ax_y + (tin ? 4 * s : tl + 4 * s), 1,
                xtop ? 2 : 0, cx, 0);
      }
    }
    for (k = 0; k < nyt; k++) {
      double px, py, tw;
      gui_data_to_px(ax, xl[0], yt[k], &px, &py);
      py *= s;
      if (py < y0 - 0.5 || py > y1 + 0.5) continue;
      gr_hline(cv, tin ? (yright ? ay_x - tl : ay_x) : (yright ? ay_x : ay_x - tl), tin ? (yright ? ay_x : ay_x + tl) : (yright ? ay_x + tl : ay_x), py, lw, cy);
      if (box) gr_hline(cv, yright ? x0 : x1 - tl, yright ? x0 + tl : x1, py, lw, cy);
      if (ylog) {
        snprintf(buf, sizeof buf, "10^{%d}", (int)lround(log10(yt[k])));
        tw = gr_tex(cv, f, fpx, buf, 0, 0, 0, 0, 0, 0, 1);
        gr_tex(cv, f, fpx, buf, yright ? ay_x + (tin ? 5 * s : tl + 5 * s) : ay_x - (tin ? 5 * s : tl + 5 * s), py,
               yright ? 0 : 2, 1, cy, 0, 0);
      } else {
        OV *lv = gui_is(ax, "YTickLabelMode", "manual") ? gui_get(ax, "YTickLabel") : NULL;
        if (lv) {
          if (lv->cls == OC_CELL && k < oc_numel(lv)) {
            char *t = oc_to_cstr(lv->cell[k]);
            snprintf(buf, sizeof buf, "%s", t);
            free(t);
          } else if (lv->cls == OC_CHAR && k < lv->r) {
            char *t = oc_row_cstr(lv, k);
            snprintf(buf, sizeof buf, "%s", t);
            free(t);
          } else
            buf[0] = 0;
        } else
          gui_fmt_tick(yt[k], ystep, buf, sizeof buf);
        tw = gr_text(cv, f, fpx, buf, yright ? ay_x + (tin ? 5 * s : tl + 5 * s) : ay_x - (tin ? 5 * s : tl + 5 * s), py,
                     yright ? 0 : 2, 1, cy, 0);
      }
      if (tw > maxytw) maxytw = tw;
    }
  }
labels:
  /* xlabel / ylabel / title */
  {
    double lfpx = fpx * gui_num(ax, "LabelFontSizeMultiplier", 1.1);
    double tfpx = fpx * gui_num(ax, "TitleFontSizeMultiplier", 1.1);
    double tick_h = gf_ascent(f, fpx) + gf_descent(f, fpx);
    /* a hidden axes shows its title but not its axis labels; Scilab shows them too */
    int labels = visible || gui_is(ax, "__labels__", "on");
    if (labels && (lbl = gui_label_obj(ax, "XLabel")) && lbl->alive && !gui_is(lbl, "Visible", "off")) {
      char *t = gui_label_text(lbl);
      double c[3];
      gf_face *lf = gf_get(gui_strp(lbl, "FontName", (char[64]){0}, 64), gui_is(lbl, "FontWeight", "bold"));
      if (!gui_color(lbl, "Color", c)) memcpy(c, axc, sizeof c);
      if (gui_get(lbl, "FontSize") && gui_is(lbl, "__fontsizeset__", "on")) lfpx = gui_pt(gui_num(lbl, "FontSize", 10), s);
      if (t[0]) gr_tex(cv, lf, lfpx, t, (x0 + x1) / 2, y1 + (visible ? tl * 0 + 6 * s + tick_h : 4 * s), 1, 0, gr_rgb(c, 1), 0, 0);
      free(t);
    }
    if (labels && (lbl = gui_label_obj(ax, "YLabel")) && lbl->alive && !gui_is(lbl, "Visible", "off")) {
      char *t = gui_label_text(lbl);
      double c[3];
      gf_face *lf = gf_get(gui_strp(lbl, "FontName", (char[64]){0}, 64), gui_is(lbl, "FontWeight", "bold"));
      if (!gui_color(lbl, "Color", c)) memcpy(c, ayc, sizeof c);
      if (gui_get(lbl, "FontSize") && gui_is(lbl, "__fontsizeset__", "on")) lfpx = gui_pt(gui_num(lbl, "FontSize", 10), s);
      if (t[0] && gui_is(ax, "YAxisLocation", "right")) /* beyond the right-hand tick labels, still reading upwards */
        gr_tex(cv, lf, lfpx, t, x1 + (visible ? maxytw + 9 * s + gf_descent(lf, lfpx) : 4 * s), (y0 + y1) / 2, 1, 0,
               gr_rgb(c, 1), 1, 0);
      else if (t[0])
        gr_tex(cv, lf, lfpx, t, x0 - (visible ? maxytw + 9 * s + gf_descent(lf, lfpx) : 4 * s), (y0 + y1) / 2, 1, 2,
               gr_rgb(c, 1), 1, 0);
      free(t);
    }
    if ((lbl = gui_label_obj(ax, "Title")) && lbl->alive && !gui_is(lbl, "Visible", "off")) {
      char *t = gui_label_text(lbl);
      double c[3];
      gf_face *lf = gf_get(gui_strp(lbl, "FontName", (char[64]){0}, 64), gui_is(lbl, "FontWeight", "bold") || gui_is(ax, "TitleFontWeight", "bold"));
      if (!gui_color(lbl, "Color", c)) memcpy(c, axc, sizeof c);
      if (gui_get(lbl, "FontSize") && gui_is(lbl, "__fontsizeset__", "on")) tfpx = gui_pt(gui_num(lbl, "FontSize", 10), s);
      if (t[0]) gr_tex(cv, lf, tfpx, t, (x0 + x1) / 2, y0 - 6 * s, 1, 2, gr_rgb(c, 1), 0, 0);
      free(t);
    }
  }
  /* legends attached to this axes */
  for (i = 0; i < ax->nkids; i++)
    if (ax->kids[i]->alive && ax->kids[i]->type == GT_LEGEND && !gui_is(ax->kids[i], "Visible", "off"))
      gui_paint_legend(ax, ax->kids[i], cv);
}

static void gui_paint_legend(gui_obj *ax, gui_obj *lg, gcv *cv) {
  OV *hs = gui_get(lg, "__handles__"), *labels = gui_get(lg, "String");
  double s = cv->s, fpx, pad = 6 * s, sample = 26 * s, rowh, w = 0, h, x, y, maxw = 0;
  int n = 0, k, horiz = gui_is(lg, "Orientation", "horizontal");
  gf_face *f = gui_font(lg, &fpx);
  double tc[3] = {0.15, 0.15, 0.15}, bgc[3] = {1, 1, 1}, ec[3] = {0.15, 0.15, 0.15};
  char loc[32];
  int hasbg, box = !gui_is(lg, "Box", "off");
  char *texts[64];
  gui_obj *objs[64];
  if (!hs || !oc_hasdata_cls(hs->cls)) return;
  fpx *= s;
  for (k = 0; k < oc_numel(hs) && n < 64; k++) {
    gui_obj *o = gui_from_handle(hs->re[k]);
    char *t = NULL;
    if (!o || !o->alive) continue;
    if (labels && labels->cls == OC_CELL && k < oc_numel(labels)) t = oc_to_cstr(labels->cell[k]);
    else if (labels && labels->cls == OC_CHAR && k < labels->r) t = oc_row_cstr(labels, k);
    else t = gui_get(o, "DisplayName") ? oc_to_cstr(gui_get(o, "DisplayName")) : oc_strdup("");
    t = gui_tex_literal(lg, t);
    objs[n] = o;
    texts[n] = t;
    {
      double tw = gr_tex(cv, f, fpx, t, 0, 0, 0, 0, 0, 0, 1);
      if (tw > maxw) maxw = tw;
      if (horiz) w += sample + 6 * s + tw + 12 * s;
    }
    n++;
  }
  if (!n) return;
  rowh = (gf_ascent(f, fpx) + gf_descent(f, fpx)) * 1.35;
  if (horiz) {
    w += 2 * pad - 12 * s;
    h = rowh + 2 * pad;
  } else {
    w = 2 * pad + sample + 6 * s + maxw;
    h = n * rowh + 2 * pad;
  }
  gui_strp(lg, "Location", loc, sizeof loc);
  {
    double bx0 = ax->prx * s, by0 = ax->pry * s, bx1 = (ax->prx + ax->prw) * s, by1 = (ax->pry + ax->prh) * s,
           m = 8 * s;
    int east = strstr(loc, "east") != NULL, west = strstr(loc, "west") != NULL, north = !strncmp(loc, "north", 5),
        south = !strncmp(loc, "south", 5), outside = strstr(loc, "outside") != NULL;
    if (!strcmp(loc, "best") || !loc[0]) north = east = 1;
    x = east ? bx1 - w - m : west ? bx0 + m : (bx0 + bx1) / 2 - w / 2;
    y = north ? by0 + m : south ? by1 - h - m : (by0 + by1) / 2 - h / 2;
    if (outside) {
      if (east && !north && !south) x = bx1 + m;
      else if (west && !north && !south) x = bx0 - w - m;
      else if (north) y = by0 - h - m;
      else if (south) y = by1 + m;
    }
  }
  gui_color(lg, "TextColor", tc);
  hasbg = gui_color(lg, "Color", bgc);
  gui_color(lg, "EdgeColor", ec);
  if (hasbg) gr_fill_rect(cv, x, y, x + w, y + h, gr_rgb(bgc, 1));
  if (box) gr_rect_outline(cv, x, y, x + w, y + h, fmax(s * 0.75, 1), gr_rgb(ec, 1));
  {
    double cx = x + pad, cy = y + pad;
    for (k = 0; k < n; k++) {
      gui_obj *o = objs[k];
      double mid = cy + rowh / 2, c[3] = {0, 0.447, 0.741};
      if (o->type == GT_LINE) {
        double lx[2] = {cx, cx + sample}, ly[2] = {mid, mid};
        char mb[16];
        int ls = gui_linestyle(o);
        gui_color(o, "Color", c);
        if (ls >= 0)
          gr_polyline(cv, lx, ly, 2, fmax(gui_pt(gui_num(o, "LineWidth", 0.5), s), 0.9 * s), ls, gr_rgb(c, 1), 0);
        gui_strp(o, "Marker", mb, sizeof mb);
        if (strcmp(mb, "none") && mb[0])
          gr_marker(cv, mb[0], cx + sample / 2, mid, gui_pt(gui_num(o, "MarkerSize", 6), s), gr_rgb(c, 1), 0, s);
      } else if (o->type == GT_PATCH) {
        double fc[3];
        if (!gui_color(o, "FaceColor", fc)) memcpy(fc, c, sizeof fc);
        gr_fill_rect(cv, cx + 4 * s, mid - rowh * 0.3, cx + sample - 4 * s, mid + rowh * 0.3, gr_rgb(fc, 1));
      }
      gr_tex(cv, f, fpx, texts[k], cx + sample + 6 * s, mid, 0, 1, gr_rgb(tc, 1), 0, 0);
      if (horiz) cx += sample + 6 * s + gr_tex(cv, f, fpx, texts[k], 0, 0, 0, 0, 0, 0, 1) + 12 * s;
      else cy += rowh;
      free(texts[k]);
    }
  }
}

/* ================================================================== figure */

static void gui_paint_children(gui_obj *parent, gcv *cv, gui_obj *fig) {
  int i, save[4];
  double cx, cy, cw, ch;
  gui_client_rect(parent, &cx, &cy, &cw, &ch);
  gr_clip_push(cv, cx * cv->s, cy * cv->s, (cx + cw) * cv->s, (cy + ch) * cv->s, save);
  for (i = 0; i < parent->nkids; i++) {
    gui_obj *c = parent->kids[i];
    if (!c->alive) continue;
    /* an axes with Visible off still shows its plots; __hidden__ (Scilab's visible = "off") hides everything */
    if (gui_is(c, "Visible", "off") && (c->type != GT_AXES || gui_is(c, "__colorbar__", "on"))) continue;
    if (gui_is(c, "__hidden__", "on")) continue;
    if (c->type == GT_UIMENU || c->type == GT_LEGEND) continue;
    gui_rect(c, &c->lx, &c->ly, &c->lw, &c->lh);
    if (c->type == GT_UIPANEL || c->type == GT_UIBUTTONGROUP) {
      int sv2[4];
      gr_clip_push(cv, c->lx * cv->s, c->ly * cv->s, (c->lx + c->lw) * cv->s, (c->ly + c->lh) * cv->s, sv2);
      gui_paint_panel(c, cv);
      gui_paint_children(c, cv, fig);
      gr_clip_pop(cv, sv2);
    } else if (c->type == GT_UICONTROL) {
      gui_paint_uicontrol(c, cv, fig);
    } else if (c->type == GT_UITABLE) {
      gui_paint_uitable(c, cv, fig);
    } else if (c->type == GT_AXES) {
      if (gui_is(c, "__colorbar__", "on")) gui_paint_colorbar(c, cv);
      else gui_paint_axes(c, cv);
    }
  }
  gr_clip_pop(cv, save);
}

static void gui_paint_menubar(gui_obj *fig, gcv *cv);

static void (*gui_layout_hook)(gui_obj *fig); /* layout managers of the Scilab layer (gui_scilab.c) */
static void gui_render_figure(gui_obj *fig, gcv *cv) {
  static const double def_bg[3] = {0.94, 0.94, 0.94};
  uint32_t bg = gui_col(fig, "Color", def_bg, 1);
  size_t k, n = (size_t)cv->w * (size_t)cv->h;
  if (gui_layout_hook) gui_layout_hook(fig);
  for (k = 0; k < n; k++) cv->p[k] = bg;
  gui_paint_children(fig, cv, fig);
  gui_paint_menubar(fig, cv);
  gui_paint_popup(fig, cv);
  gui_paint_tooltip(fig, cv);
}
