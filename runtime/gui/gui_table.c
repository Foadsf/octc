/* gui_table.c - uitable: model, layout, painting, selection, in-place editing, callbacks.
 *
 * Data is a cell array or a numeric/logical matrix.  Everything is laid out in logical pixels
 * relative to the figure's top-left corner (the same space as gui_rect) and scaled when painted. */

#define TB_SB 10.0 /* scrollbar thickness */
#define TB_MAXC 256

enum { TK_TEXT, TK_NUM, TK_CHECK, TK_POP };

typedef struct {
  int nr, nc, showcol, showrow, vbar, hbar;
  double hdrh, rowh, rnw, fpx, tw, th;
  double vx, vy, vw, vh; /* data viewport */
  double cx[TB_MAXC + 1], cw[TB_MAXC];
  gf_face *f;
} tbg;

typedef struct {
  int kind, right, checked, empty, fmt;
  double v;
  char s[512];
  OV *choices;
} tbc;

static void gui_table_init(gui_obj *t) {
  t->t_sr = t->t_sc = t->t_sr2 = t->t_sc2 = -1;
  t->t_er = t->t_ec = -1;
  t->t_pop_r = t->t_pop_c = -1;
  t->t_pop_hot = -1;
  t->t_fs[0] = t->t_fs[1] = t->t_fs[2] = t->t_fs[3] = -1;
  t->t_drag = 0;
  t->t_sx = t->t_sy = 0;
}

/* ---------------------------------------------------------------- model */

static void tb_dims(gui_obj *t, int *nr, int *nc) {
  OV *d = gui_get(t, "Data");
  *nr = *nc = 0;
  if (d && (d->cls == OC_CELL || (oc_hasdata_cls(d->cls) && d->cls != OC_CHAR))) {
    *nr = (int)d->r;
    *nc = (int)d->c;
  }
  if (*nr * *nc == 0) {
    OV *cn = gui_get(t, "ColumnName");
    *nr = 0;
    *nc = 0;
    if (cn && cn->cls == OC_CELL) *nc = (int)oc_numel(cn);
  }
  if (*nc > TB_MAXC) *nc = TB_MAXC;
}

/* 0 numbered, 1 hidden, 2 explicit list */
static int tb_namekind(gui_obj *t, const char *prop) {
  OV *v = gui_get(t, prop);
  if (!v) return 0;
  if (v->cls == OC_CHAR) {
    char *s;
    int k;
    if (oc_numel(v) == 0) return 1;
    s = oc_to_cstr(v);
    k = gui_ieq(s, "numbered") ? 0 : 1;
    free(s);
    return k;
  }
  if (v->cls == OC_CELL) return oc_numel(v) ? 2 : 1;
  return 1;
}

static void tb_name(gui_obj *t, const char *prop, int kind, int i, char *buf, size_t n) {
  buf[0] = 0;
  if (kind == 0) snprintf(buf, n, "%d", i + 1);
  else if (kind == 2) {
    OV *v = gui_get(t, prop);
    if (v && i < oc_numel(v) && v->cell[i]->cls == OC_CHAR) {
      char *s = oc_to_cstr(v->cell[i]);
      snprintf(buf, n, "%s", s);
      free(s);
    }
  }
}

static int tb_fmtcode(OV *cf, int c, OV **choices) {
  *choices = NULL;
  if (!cf || cf->cls != OC_CELL || c >= oc_numel(cf)) return 0;
  {
    OV *e = cf->cell[c];
    if (e->cls == OC_CELL && oc_numel(e) > 0) {
      *choices = e;
      return 3;
    }
    if (e->cls == OC_CHAR && oc_numel(e)) {
      char *s = oc_to_cstr(e);
      int k = 0;
      if (gui_ieq(s, "char")) k = 1;
      else if (gui_ieq(s, "logical")) k = 2;
      else if (gui_ieq(s, "numeric")) k = 4;
      else if (gui_ieq(s, "short")) k = 11;
      else if (gui_ieq(s, "long")) k = 12;
      else if (gui_ieq(s, "short e")) k = 13;
      else if (gui_ieq(s, "long e")) k = 14;
      else if (gui_ieq(s, "short g")) k = 15;
      else if (gui_ieq(s, "long g")) k = 16;
      else if (gui_ieq(s, "bank")) k = 17;
      else if (gui_ieq(s, "+")) k = 18;
      else if (gui_ieq(s, "rat")) k = 19;
      free(s);
      return k;
    }
  }
  return 0;
}

static void tb_fmtnum(int fmt, double v, char *b, size_t n) {
  if (isnan(v)) snprintf(b, n, "NaN");
  else if (isinf(v)) snprintf(b, n, v < 0 ? "-Inf" : "Inf");
  else
    switch (fmt) {
    case 11: case 15: snprintf(b, n, "%.5g", v); break;
    case 12: case 16: snprintf(b, n, "%.15g", v); break;
    case 13: snprintf(b, n, "%.4e", v); break;
    case 14: snprintf(b, n, "%.14e", v); break;
    case 17: snprintf(b, n, "%.2f", v); break;
    case 18: snprintf(b, n, "%s", v > 0 ? "+" : v < 0 ? "-" : " "); break;
    case 19: snprintf(b, n, "%g", v); break;
    default:
      if (v == floor(v) && fabs(v) < 1e15) snprintf(b, n, "%.0f", v);
      else snprintf(b, n, "%.4f", v);
    }
}

/* describe cell (r,c) of Data d */
static void tb_cell(gui_obj *t, OV *d, int nr, int r, int c, tbc *o) {
  OV *cf = gui_get(t, "ColumnFormat");
  int dt = 3; /* 0 number, 1 char, 2 logical, 3 empty */
  char *str = NULL;
  o->v = 0;
  o->s[0] = 0;
  o->checked = o->right = o->empty = 0;
  o->fmt = tb_fmtcode(cf, c, &o->choices);
  if (d->cls == OC_CELL) {
    OV *e = d->cell[r + (size_t)c * nr];
    if (e->cls == OC_CHAR) {
      dt = 1;
      str = oc_to_cstr(e);
    } else if (oc_hasdata_cls(e->cls) && oc_numel(e) >= 1) {
      dt = e->cls == OC_LOGICAL ? 2 : 0;
      o->v = e->re[0];
    }
  } else {
    o->v = d->re[r + (size_t)c * nr];
    dt = d->cls == OC_LOGICAL ? 2 : 0;
  }
  if (o->fmt == 3) {
    o->kind = TK_POP;
    if (str) snprintf(o->s, sizeof o->s, "%s", str);
    else if (dt != 3) tb_fmtnum(0, o->v, o->s, sizeof o->s);
  } else if (o->fmt == 2 || (o->fmt == 0 && dt == 2)) {
    o->kind = TK_CHECK;
    o->checked = dt == 1 ? 0 : o->v != 0;
  } else if (o->fmt == 1 || dt == 1) {
    o->kind = TK_TEXT;
    if (str) snprintf(o->s, sizeof o->s, "%s", str);
    else if (dt != 3) tb_fmtnum(0, o->v, o->s, sizeof o->s);
  } else {
    o->kind = TK_NUM;
    o->right = d->cls == OC_CELL;
    if (dt == 3) o->empty = 1;
    else tb_fmtnum(o->fmt, o->v, o->s, sizeof o->s);
  }
  free(str);
}

static int tb_editable(gui_obj *t, int c) {
  OV *e = gui_get(t, "ColumnEditable");
  if (!gui_is(t, "Enable", "on")) return 0;
  if (!e || !oc_hasdata_cls(e->cls) || e->cls == OC_CHAR || oc_numel(e) == 0) return 0;
  if (oc_numel(e) == 1) return e->re[0] != 0;
  return c < oc_numel(e) && e->re[c] != 0;
}

static void tb_fit(gf_face *f, double px, const char *s, double maxw, char *out, size_t n) {
  char tmp[600];
  int len;
  snprintf(out, n, "%s", s);
  if (gf_text_width(f, px, out, -1) <= maxw) return;
  len = (int)strlen(out);
  for (;;) {
    if (len <= 0) {
      snprintf(out, n, "...");
      return;
    }
    len = gui_utf8_prev(out, len);
    snprintf(tmp, sizeof tmp, "%.*s...", len, out);
    if (gf_text_width(f, px, tmp, -1) <= maxw || len == 0) {
      snprintf(out, n, "%s", tmp);
      return;
    }
  }
}

/* ---------------------------------------------------------------- geometry */

static void tb_geom(gui_obj *t, tbg *g) {
  double fpx, aw, ah;
  int c, r, ck, rk;
  OV *cwv;
  char buf[256];
  gui_rect(t, &t->lx, &t->ly, &t->lw, &t->lh);
  g->f = gui_font(t, &fpx);
  g->fpx = fpx;
  tb_dims(t, &g->nr, &g->nc);
  g->rowh = floor(gf_ascent(g->f, fpx) + gf_descent(g->f, fpx) + 0.5) + 6;
  ck = tb_namekind(t, "ColumnName");
  rk = tb_namekind(t, "RowName");
  g->showcol = ck != 1;
  g->showrow = rk != 1;
  g->hdrh = g->showcol ? g->rowh : 0;
  g->rnw = 0;
  if (g->showrow) {
    double m = 0, w;
    if (rk == 0) {
      tb_name(t, "RowName", 0, g->nr > 0 ? g->nr - 1 : 0, buf, sizeof buf);
      m = gf_text_width(g->f, fpx, buf, -1);
    } else
      for (r = 0; r < g->nr; r++) {
        tb_name(t, "RowName", rk, r, buf, sizeof buf);
        w = gf_text_width(g->f, fpx, buf, -1);
        if (w > m) m = w;
      }
    g->rnw = ceil(m) + 18;
    if (g->rnw < 30) g->rnw = 30;
  }
  cwv = gui_get(t, "ColumnWidth");
  g->tw = 0;
  for (c = 0; c < g->nc; c++) {
    double w = -1;
    if (cwv && cwv->cls == OC_CELL) {
      if (c < oc_numel(cwv)) {
        OV *e = cwv->cell[c];
        if (e->cls != OC_CHAR && oc_hasdata_cls(e->cls) && oc_numel(e) >= 1) w = e->re[0];
      }
    } else if (cwv && cwv->cls != OC_CHAR && oc_hasdata_cls(cwv->cls) && oc_numel(cwv) >= 1) {
      w = oc_numel(cwv) == 1 ? cwv->re[0] : (c < oc_numel(cwv) ? cwv->re[c] : -1);
    }
    if (!(w > 0)) {
      w = 75;
      if (g->showcol) {
        double hw;
        tb_name(t, "ColumnName", ck, c, buf, sizeof buf);
        hw = gf_text_width(g->f, fpx, buf, -1) + 20;
        if (hw > w) w = hw;
      }
    }
    g->cw[c] = w;
    g->cx[c] = g->tw;
    g->tw += w;
  }
  g->cx[g->nc] = g->tw;
  g->th = g->nr * g->rowh;
  aw = t->lw - 2 - g->rnw;
  ah = t->lh - 2 - g->hdrh;
  if (aw < 0) aw = 0;
  if (ah < 0) ah = 0;
  g->vbar = g->th > ah;
  g->hbar = g->tw > aw - (g->vbar ? TB_SB : 0);
  if (!g->vbar && g->hbar) g->vbar = g->th > ah - TB_SB;
  g->vw = aw - (g->vbar ? TB_SB : 0);
  g->vh = ah - (g->hbar ? TB_SB : 0);
  if (g->vw < 0) g->vw = 0;
  if (g->vh < 0) g->vh = 0;
  g->vx = t->lx + 1 + g->rnw;
  g->vy = t->ly + 1 + g->hdrh;
  if (t->t_sx > g->tw - g->vw) t->t_sx = g->tw - g->vw;
  if (t->t_sy > g->th - g->vh) t->t_sy = g->th - g->vh;
  if (t->t_sx < 0) t->t_sx = 0;
  if (t->t_sy < 0) t->t_sy = 0;
  t->t_vbar = g->vbar;
  t->t_hbar = g->hbar;
  t->t_rowh = g->rowh;
  t->t_hdrh = g->hdrh;
  t->t_rnw = g->rnw;
  t->t_ncw = g->nc;
  for (c = 0; c < g->nc; c++) t->t_cw[c] = g->cw[c];
}

static void gui_table_extent(gui_obj *t, double *e4) {
  tbg g;
  tb_geom(t, &g);
  e4[0] = 0;
  e4[1] = 0;
  e4[2] = g.rnw + g.tw;
  e4[3] = g.hdrh + g.th;
}

static int tb_colat(tbg *g, double xr) { /* xr: x relative to the scrolled content */
  int c;
  if (xr < 0) return -1;
  for (c = 0; c < g->nc; c++)
    if (xr < g->cx[c + 1]) return c;
  return -1;
}

/* scrollbar thumb [p0,p1) along the bar's axis, absolute logical coordinates */
static void tb_thumb(gui_obj *t, tbg *g, int vertical, double *p0, double *p1) {
  double view = vertical ? g->vh : g->vw, total = vertical ? g->th : g->tw, sc = vertical ? t->t_sy : t->t_sx;
  double origin = vertical ? g->vy : g->vx, len = view * view / (total > 0 ? total : 1), range = total - view;
  if (len < 20) len = 20;
  if (len > view) len = view;
  *p0 = origin + (range > 0 ? sc / range : 0) * (view - len);
  *p1 = *p0 + len;
}

static void tb_reveal(gui_obj *t, tbg *g, int r, int c) {
  if (r >= 0 && r < g->nr) {
    double y0 = r * g->rowh, y1 = y0 + g->rowh;
    if (y0 < t->t_sy) t->t_sy = y0;
    else if (y1 > t->t_sy + g->vh) t->t_sy = y1 - g->vh;
  }
  if (c >= 0 && c < g->nc) {
    double x0 = g->cx[c], x1 = g->cx[c + 1];
    if (x0 < t->t_sx) t->t_sx = x0;
    else if (x1 > t->t_sx + g->vw) t->t_sx = x1 - g->vw;
  }
  if (t->t_sx < 0) t->t_sx = 0;
  if (t->t_sy < 0) t->t_sy = 0;
}

static int tb_selrect(gui_obj *t, int *r0, int *c0, int *r1, int *c1) {
  if (t->t_sr < 0 || t->t_sc < 0 || t->t_sr2 < 0 || t->t_sc2 < 0) return 0;
  *r0 = t->t_sr < t->t_sr2 ? t->t_sr : t->t_sr2;
  *r1 = t->t_sr < t->t_sr2 ? t->t_sr2 : t->t_sr;
  *c0 = t->t_sc < t->t_sc2 ? t->t_sc : t->t_sc2;
  *c1 = t->t_sc < t->t_sc2 ? t->t_sc2 : t->t_sc;
  return 1;
}

/* ---------------------------------------------------------------- painting */

static uint32_t tb_rowbg(gui_obj *t, int r) {
  static const double def[3] = {1, 1, 1};
  OV *b = gui_get(t, "BackgroundColor");
  double c3[3];
  if (b && b->cls != OC_CHAR && oc_hasdata_cls(b->cls) && b->c == 3 && b->r >= 1) {
    int row = gui_on(t, "RowStriping") ? r % (int)b->r : 0;
    c3[0] = b->re[row];
    c3[1] = b->re[row + b->r];
    c3[2] = b->re[row + 2 * b->r];
    return gr_rgb(c3, 1);
  }
  return gr_rgb(def, 1);
}

static void tb_poprect(gui_obj *fig, gui_obj *t, tbg *g, double *x, double *y, double *w, double *h, double *ih) {
  double fw, fh, mw = 0;
  OV *ch = NULL;
  int k, n = 0;
  tb_fmtcode(gui_get(t, "ColumnFormat"), t->t_pop_c, &ch);
  if (ch) n = (int)oc_numel(ch);
  for (k = 0; k < n; k++)
    if (ch->cell[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(ch->cell[k]);
      double tw = gf_text_width(g->f, g->fpx, s, -1);
      free(s);
      if (tw > mw) mw = tw;
    }
  *ih = g->rowh;
  *w = g->cw[t->t_pop_c] > mw + 24 ? g->cw[t->t_pop_c] : mw + 24;
  *h = n * *ih + 4;
  *x = g->vx + g->cx[t->t_pop_c] - t->t_sx;
  *y = g->vy + (t->t_pop_r + 1) * g->rowh - t->t_sy;
  gui_fig_size(fig, &fw, &fh);
  if (*y + *h > fh && *y - g->rowh - *h >= 0) *y = *y - g->rowh - *h;
}

static void tb_draw_check(gcv *cv, double cx, double cy, double s, int on, uint32_t acc) {
  double bs = 14 * s, bx = cx - bs / 2, by = cy - bs / 2;
  static const double wh[3] = {1, 1, 1};
  if (on) {
    double xs[3], ys[3];
    gr_round_rect(cv, bx, by, bx + bs, by + bs, 3 * s, acc, 0, 0);
    xs[0] = bx + bs * 0.24; ys[0] = by + bs * 0.52;
    xs[1] = bx + bs * 0.43; ys[1] = by + bs * 0.71;
    xs[2] = bx + bs * 0.77; ys[2] = by + bs * 0.30;
    gr_polyline(cv, xs, ys, 3, 1.8 * s, 0, gr_rgb(wh, 1), 0);
  } else
    gr_round_rect(cv, bx, by, bx + bs, by + bs, 3 * s, 0xFFFFFFFFu, 0xFF8A8A90u, s);
}

static void gui_paint_uitable(gui_obj *t, gcv *cv, gui_obj *fig) {
  static const double def_fg[3] = {0, 0, 0};
  const uint32_t gridc = 0xFFD9D9DDu, hdrbg = 0xFFF1F1F3u, hdrfg = 0xFF262626u, sepc = 0xFFCFCFD4u;
  double s = cv->s, fpx;
  tbg g;
  int en = gui_enabled(t), focus = fig->focus == t, r, c, r0 = 0, r1 = -1, has;
  int sr0 = 0, sc0 = 0, sr1 = -1, sc1 = -1, sv[4], sv2[4];
  uint32_t fg = gui_col(t, "ForegroundColor", def_fg, en ? 1 : 0.45), acc = gr_rgb(gui_accent, en ? 1 : 0.4);
  OV *d;
  double X0, Y0, X1, Y1;
  char buf[600];
  tb_geom(t, &g);
  fpx = g.fpx * s;
  X0 = t->lx * s;
  Y0 = t->ly * s;
  X1 = (t->lx + t->lw) * s;
  Y1 = (t->ly + t->lh) * s;
  if (X1 - X0 < 2 || Y1 - Y0 < 2) return;
  d = gui_get(t, "Data");
  has = tb_selrect(t, &sr0, &sc0, &sr1, &sc1);
  gr_clip_push(cv, X0, Y0, X1, Y1, sv);
  gr_fill_rect(cv, X0, Y0, X1, Y1, tb_rowbg(t, 0));
  /* ---- cells ---- */
  gr_clip_push(cv, g.vx * s, g.vy * s, (g.vx + g.vw) * s, (g.vy + g.vh) * s, sv2);
  /* the area below the last row keeps the first stripe colour */
  gr_fill_rect(cv, g.vx * s, g.vy * s, (g.vx + g.vw) * s, (g.vy + g.vh) * s, tb_rowbg(t, 0));
  if (g.nr > 0 && g.nc > 0 && d) {
    r0 = (int)floor(t->t_sy / g.rowh);
    r1 = (int)floor((t->t_sy + g.vh) / g.rowh);
    if (r1 >= g.nr) r1 = g.nr - 1;
    for (r = r0; r <= r1; r++) {
      double y0 = (g.vy + r * g.rowh - t->t_sy) * s, y1 = y0 + g.rowh * s;
      uint32_t rbg = tb_rowbg(t, r);
      gr_fill_rect(cv, g.vx * s, y0, (g.vx + g.vw) * s, y1, rbg);
      for (c = 0; c < g.nc; c++) {
        double x0 = (g.vx + g.cx[c] - t->t_sx) * s, x1 = x0 + g.cw[c] * s, ym = (y0 + y1) / 2;
        tbc cell;
        int sel = has && r >= sr0 && r <= sr1 && c >= sc0 && c <= sc1;
        uint32_t bg = rbg;
        if (x1 < g.vx * s || x0 > (g.vx + g.vw) * s) continue;
        if (sel) {
          bg = gr_mix(rbg, gr_rgb(gui_accent, 1), focus ? 0.24 : 0.14);
          gr_fill_rect(cv, x0, y0, x1, y1, bg);
        }
        if (r == t->t_er && c == t->t_ec && t->ebuf) continue; /* editor painted later */
        tb_cell(t, d, g.nr, r, c, &cell);
        switch (cell.kind) {
        case TK_CHECK:
          tb_draw_check(cv, (x0 + x1) / 2, ym, s, cell.checked, acc);
          break;
        default:
          if (cell.s[0]) {
            double aw = (g.cw[c] - 10 - (cell.kind == TK_POP ? 14 : 0)) * s, tw;
            if (cell.kind != TK_POP && (tw = gf_text_width(g.f, fpx, cell.s, -1)) > aw && tw <= g.cw[c] * s) {
              /* too wide for the margins only: a symbol in a narrow column stays readable */
              gr_text(cv, g.f, fpx, cell.s, (x0 + x1 - tw) / 2, ym, 0, 1, fg, 0);
              break;
            }
            tb_fit(g.f, fpx, cell.s, aw, buf, sizeof buf);
            if (cell.right) gr_text(cv, g.f, fpx, buf, x1 - 5 * s, ym, 2, 1, fg, 0);
            else gr_text(cv, g.f, fpx, buf, x0 + 5 * s, ym, 0, 1, fg, 0);
          }
          if (cell.kind == TK_POP) {
            double ax = x1 - 10 * s, xs[3], ys[3];
            xs[0] = ax - 3.5 * s; ys[0] = ym - 1.5 * s;
            xs[1] = ax; ys[1] = ym + 2.5 * s;
            xs[2] = ax + 3.5 * s; ys[2] = ym - 1.5 * s;
            gr_polyline(cv, xs, ys, 3, 1.4 * s, 0, gr_rgb(def_fg, 0.55), 0);
          }
        }
      }
    }
    /* grid */
    for (r = r0; r <= r1; r++) {
      double y = floor((g.vy + (r + 1) * g.rowh - t->t_sy) * s) + 0.5;
      gr_hline(cv, g.vx * s, (g.vx + g.vw) * s, y, fmax(1, s), gridc);
    }
    for (c = 0; c < g.nc; c++) {
      double x = floor((g.vx + g.cx[c + 1] - t->t_sx) * s) + 0.5;
      if (x < g.vx * s || x > (g.vx + g.vw) * s) continue;
      gr_vline(cv, x, g.vy * s, fmin(g.vy + g.vh, g.vy + g.th - t->t_sy) * s, fmax(1, s), gridc);
    }
    /* active cell */
    if (has && t->t_sr2 >= 0 && t->t_sr2 < g.nr && t->t_sc2 >= 0 && t->t_sc2 < g.nc) {
      double x0 = (g.vx + g.cx[t->t_sc2] - t->t_sx) * s, y0 = (g.vy + t->t_sr2 * g.rowh - t->t_sy) * s;
      if (!(t->t_er == t->t_sr2 && t->t_ec == t->t_sc2))
        gr_rect_outline(cv, x0, y0, x0 + g.cw[t->t_sc2] * s, y0 + g.rowh * s, focus ? 1.6 * s : s,
                        focus ? acc : gr_mix(acc, 0xFFFFFFFFu, 0.5));
    }
    /* editor */
    if (t->t_er >= 0 && t->t_ec >= 0 && t->ebuf && t->t_er < g.nr && t->t_ec < g.nc) {
      double x0 = (g.vx + g.cx[t->t_ec] - t->t_sx) * s, y0 = (g.vy + t->t_er * g.rowh - t->t_sy) * s;
      double x1 = x0 + g.cw[t->t_ec] * s, y1 = y0 + g.rowh * s, ym = (y0 + y1) / 2;
      const char *b = t->ebuf;
      double asc = gf_ascent(g.f, fpx), dsc = gf_descent(g.f, fpx), base = ym + (asc - dsc) / 2;
      double wc = gf_text_width(g.f, fpx, b, t->ecaret), wtot = gf_text_width(g.f, fpx, b, -1);
      double avail = x1 - x0 - 10 * s, scroll = t->escroll * s, xs;
      gr_fill_rect(cv, x0, y0, x1, y1, 0xFFFFFFFFu);
      if (wtot <= avail) scroll = 0;
      else {
        if (wc - scroll > avail) scroll = wc - avail;
        if (wc - scroll < 0) scroll = wc;
      }
      t->escroll = (int)(scroll / s);
      xs = x0 + 5 * s - scroll;
      gr_clip_push(cv, x0 + 2 * s, y0 + s, x1 - 2 * s, y1 - s, sv2);
      if (t->eanchor != t->ecaret) {
        int a = t->eanchor < t->ecaret ? t->eanchor : t->ecaret, bn = t->eanchor < t->ecaret ? t->ecaret : t->eanchor;
        gr_fill_rect(cv, xs + gf_text_width(g.f, fpx, b, a), base - asc, xs + gf_text_width(g.f, fpx, b, bn), base + dsc,
                     gr_rgb(gui_accent, 0.28));
      }
      gf_draw_text(g.f, fpx, b, -1, xs, base, fg, cv->p, cv->w, cv->h, cv->cx0, cv->cy0, cv->cx1, cv->cy1, 0);
      if (fmod(gui_time() - fig->blink0, 1.06) < 0.53)
        gr_vline(cv, floor(xs + wc) + 0.5, base - asc, base + dsc, fmax(1, s), fg);
      gr_clip_pop(cv, sv2);
      gr_rect_outline(cv, x0, y0, x1, y1, 1.6 * s, acc);
    }
  }
  gr_clip_pop(cv, sv2);
  /* ---- column headers ---- */
  if (g.showcol) {
    int ck = tb_namekind(t, "ColumnName");
    gr_fill_rect(cv, (t->lx + 1) * s, (t->ly + 1) * s, (t->lx + t->lw - 1) * s, (g.vy) * s, hdrbg);
    gr_clip_push(cv, g.vx * s, (t->ly + 1) * s, (g.vx + g.vw) * s, g.vy * s, sv2);
    for (c = 0; c < g.nc; c++) {
      double x0 = (g.vx + g.cx[c] - t->t_sx) * s, x1 = x0 + g.cw[c] * s, ym = (t->ly + 1 + g.hdrh / 2) * s;
      if (x1 < g.vx * s || x0 > (g.vx + g.vw) * s) continue;
      if (has && c >= sc0 && c <= sc1 && sr0 == 0 && sr1 == g.nr - 1)
        gr_fill_rect(cv, x0, (t->ly + 1) * s, x1, g.vy * s, gr_mix(hdrbg, gr_rgb(gui_accent, 1), 0.2));
      tb_name(t, "ColumnName", ck, c, buf, sizeof buf);
      if (buf[0]) {
        char fit[300];
        tb_fit(g.f, fpx, buf, (g.cw[c] - 8) * s, fit, sizeof fit);
        gr_text(cv, g.f, fpx, fit, (x0 + x1) / 2, ym, 1, 1, hdrfg, 0);
      }
      gr_vline(cv, floor(x1) - 0.5, (t->ly + 1) * s, g.vy * s, fmax(1, s), sepc);
    }
    gr_clip_pop(cv, sv2);
    gr_hline(cv, (t->lx + 1) * s, (t->lx + t->lw - 1) * s, floor(g.vy * s) - 0.5, fmax(1, s), sepc);
  }
  /* ---- row headers ---- */
  if (g.showrow) {
    int rk = tb_namekind(t, "RowName");
    gr_fill_rect(cv, (t->lx + 1) * s, g.vy * s, g.vx * s, (t->ly + t->lh - 1) * s, hdrbg);
    gr_clip_push(cv, (t->lx + 1) * s, g.vy * s, g.vx * s, (g.vy + g.vh) * s, sv2);
    for (r = 0; r < g.nr; r++) {
      double y0 = (g.vy + r * g.rowh - t->t_sy) * s, y1 = y0 + g.rowh * s;
      if (y1 < g.vy * s || y0 > (g.vy + g.vh) * s) continue;
      if (has && r >= sr0 && r <= sr1 && sc0 == 0 && sc1 == g.nc - 1)
        gr_fill_rect(cv, (t->lx + 1) * s, y0, g.vx * s, y1, gr_mix(hdrbg, gr_rgb(gui_accent, 1), 0.2));
      tb_name(t, "RowName", rk, r, buf, sizeof buf);
      if (buf[0]) {
        char fit[300];
        tb_fit(g.f, fpx, buf, (g.rnw - 8) * s, fit, sizeof fit);
        gr_text(cv, g.f, fpx, fit, (t->lx + 1 + g.rnw / 2) * s, (y0 + y1) / 2, 1, 1, hdrfg, 0);
      }
      gr_hline(cv, (t->lx + 1) * s, g.vx * s, floor(y1) - 0.5, fmax(1, s), sepc);
    }
    gr_clip_pop(cv, sv2);
    gr_vline(cv, floor(g.vx * s) - 0.5, g.showcol ? g.vy * s : (t->ly + 1) * s, (t->ly + t->lh - 1) * s, fmax(1, s), sepc);
  }
  if (g.showrow && g.showcol) gr_fill_rect(cv, (t->lx + 1) * s, (t->ly + 1) * s, g.vx * s, g.vy * s, hdrbg);
  /* ---- scrollbars ---- */
  if (g.vbar) {
    double p0, p1, x0 = (g.vx + g.vw) * s;
    gr_fill_rect(cv, x0, g.vy * s, x0 + TB_SB * s, (g.vy + g.vh) * s, 0xFFF6F6F7u);
    tb_thumb(t, &g, 1, &p0, &p1);
    gr_round_rect(cv, x0 + 2 * s, p0 * s + s, x0 + (TB_SB - 2) * s, p1 * s - s, 3 * s, 0xFFB9B9BEu, 0, 0);
  }
  if (g.hbar) {
    double p0, p1, y0 = (g.vy + g.vh) * s;
    gr_fill_rect(cv, g.vx * s, y0, (g.vx + g.vw) * s, y0 + TB_SB * s, 0xFFF6F6F7u);
    tb_thumb(t, &g, 0, &p0, &p1);
    gr_round_rect(cv, p0 * s + s, y0 + 2 * s, p1 * s - s, y0 + (TB_SB - 2) * s, 3 * s, 0xFFB9B9BEu, 0, 0);
  }
  if (g.vbar && g.hbar)
    gr_fill_rect(cv, (g.vx + g.vw) * s, (g.vy + g.vh) * s, (g.vx + g.vw + TB_SB) * s, (g.vy + g.vh + TB_SB) * s,
                 0xFFF6F6F7u);
  gr_rect_outline(cv, X0, Y0, X1, Y1, s, focus ? acc : 0xFFB5B5BAu);
  gr_clip_pop(cv, sv);
  /* ---- open popup list ---- */
  if (t->t_pop_r >= 0 && t->t_pop_c >= 0 && t->t_pop_c < g.nc) {
    double px, py, pw, ph, ih;
    OV *ch = NULL;
    int k, n;
    tb_fmtcode(gui_get(t, "ColumnFormat"), t->t_pop_c, &ch);
    n = ch ? (int)oc_numel(ch) : 0;
    tb_poprect(fig, t, &g, &px, &py, &pw, &ph, &ih);
    gr_round_rect(cv, px * s, py * s, (px + pw) * s, (py + ph) * s, 3 * s, 0xFFFFFFFFu, 0xFF9A9AA0u, s);
    for (k = 0; k < n; k++) {
      double y0 = (py + 2 + k * ih) * s;
      char *it = ch->cell[k]->cls == OC_CHAR ? oc_to_cstr(ch->cell[k]) : oc_strdup("");
      if (k == t->t_pop_hot) gr_fill_rect(cv, (px + 2) * s, y0, (px + pw - 2) * s, y0 + ih * s, acc);
      gr_text(cv, g.f, fpx, it, (px + 7) * s, y0 + ih * s / 2, 0, 1, k == t->t_pop_hot ? 0xFFFFFFFFu : fg, 0);
      free(it);
    }
  }
}

/* ---------------------------------------------------------------- callbacks */

static void tb_fire_sel(gui_obj *fig, gui_obj *t) {
  int r0, c0, r1, c1, r, c, n, k = 0;
  OV *ind, *ev;
  (void)fig;
  if (!tb_selrect(t, &r0, &c0, &r1, &c1)) return;
  if (t->t_fs[0] == r0 && t->t_fs[1] == c0 && t->t_fs[2] == r1 && t->t_fs[3] == c1) return;
  t->t_fs[0] = r0;
  t->t_fs[1] = c0;
  t->t_fs[2] = r1;
  t->t_fs[3] = c1;
  if (gui_cb_empty(gui_get(t, "CellSelectionCallback"))) return;
  n = (r1 - r0 + 1) * (c1 - c0 + 1);
  ind = oc_alloc(OC_DOUBLE, n, 2);
  for (r = r0; r <= r1; r++)
    for (c = c0; c <= c1; c++, k++) {
      ind->re[k] = r + 1;
      ind->re[k + n] = c + 1;
    }
  ev = oc_struct_new(1, 1);
  oc_struct_set(ev, 0, "Indices", ind);
  oc_struct_set(ev, 0, "Source", oc_scalar(t->h));
  oc_struct_set(ev, 0, "EventName", oc_str("CellSelection"));
  gui_fire(t, "CellSelectionCallback", ev);
}

static OV *tb_elem(gui_obj *t, int r, int c) { /* current value of a cell as a fresh value */
  OV *d = gui_get(t, "Data");
  size_t k;
  if (!d || r < 0 || c < 0 || r >= d->r || c >= d->c) return oc_empty();
  k = (size_t)r + (size_t)c * (size_t)d->r;
  if (d->cls == OC_CELL) return oc_ref(d->cell[k]);
  if (d->cls == OC_LOGICAL) return oc_logical(d->re[k] != 0);
  return oc_typed_scalar((oc_class)d->cls, d->re[k]);
}

/* write a value into Data and fire CellEditCallback; consumes newv and editd */
static void tb_assign(gui_obj *t, int r, int c, OV *newv, OV *editd, const char *err) {
  OV *d = gui_get(t, "Data"), *prev = tb_elem(t, r, c), *ev, *ind;
  if (d && !err[0] && r >= 0 && c >= 0 && r < d->r && c < d->c) {
    size_t k = (size_t)r + (size_t)c * (size_t)d->r;
    OV *nd = oc_copy(d);
    if (d->cls == OC_CELL) {
      oc_unref(nd->cell[k]);
      nd->cell[k] = oc_ref(newv);
    } else if (oc_hasdata_cls(newv->cls) && newv->cls != OC_CHAR && oc_numel(newv) >= 1) {
      nd->re[k] = d->cls == OC_LOGICAL ? (newv->re[0] != 0) : oc_saturate(d->cls, newv->re[0]);
    }
    gui_put(t, "Data", nd);
    gui_dirty(t);
  }
  ind = oc_alloc(OC_DOUBLE, 1, 2);
  ind->re[0] = r + 1;
  ind->re[1] = c + 1;
  ev = oc_struct_new(1, 1);
  oc_struct_set(ev, 0, "Indices", ind);
  oc_struct_set(ev, 0, "PreviousData", prev);
  oc_struct_set(ev, 0, "EditData", editd);
  oc_struct_set(ev, 0, "NewData", err[0] ? tb_elem(t, r, c) : newv);
  oc_struct_set(ev, 0, "Error", oc_str(err));
  oc_struct_set(ev, 0, "Source", oc_scalar(t->h));
  oc_struct_set(ev, 0, "EventName", oc_str("CellEdit"));
  if (err[0]) oc_unref(newv);
  gui_fire(t, "CellEditCallback", ev);
}

/* ---------------------------------------------------------------- editing */

static void tb_edit_end(gui_obj *t) {
  free(t->ebuf);
  t->ebuf = NULL;
  t->t_er = t->t_ec = -1;
  t->edirty = 0;
}

static void tb_edit_begin(gui_obj *fig, gui_obj *t, int r, int c, const char *initial) {
  OV *d = gui_get(t, "Data");
  tbc cell;
  tbg g;
  tb_geom(t, &g);
  if (!d || r < 0 || c < 0 || r >= g.nr || c >= g.nc || !tb_editable(t, c)) return;
  tb_cell(t, d, g.nr, r, c, &cell);
  if (cell.kind == TK_CHECK || cell.kind == TK_POP) return;
  free(t->ebuf);
  if (cell.kind == TK_NUM && !cell.empty && !initial) {
    char b[64];
    if (cell.v == floor(cell.v) && fabs(cell.v) < 1e15) snprintf(b, sizeof b, "%.0f", cell.v);
    else snprintf(b, sizeof b, "%.15g", cell.v);
    t->ebuf = oc_strdup(b);
  } else
    t->ebuf = oc_strdup(initial ? initial : cell.s);
  t->t_er = r;
  t->t_ec = c;
  t->ecaret = (int)strlen(t->ebuf);
  t->eanchor = initial ? t->ecaret : 0;
  t->escroll = 0;
  t->edirty = initial ? 1 : 0;
  fig->blink0 = gui_time();
  tb_reveal(t, &g, r, c);
  gui_dirty(t);
}

static void tb_commit(gui_obj *fig, gui_obj *t, int accept) {
  int r = t->t_er, c = t->t_ec, dirty = t->edirty;
  char *txt = t->ebuf;
  (void)fig;
  t->ebuf = NULL;
  tb_edit_end(t);
  gui_dirty(t);
  if (r >= 0 && txt && accept && dirty) {
    OV *d = gui_get(t, "Data");
    tbg g;
    tbc cell;
    tb_geom(t, &g);
    if (d && r < g.nr && c < g.nc) {
      tb_cell(t, d, g.nr, r, c, &cell);
      if (cell.kind == TK_NUM) {
        char *e, *p = txt;
        double v;
        while (*p == ' ' || *p == '\t') p++;
        v = strtod(p, &e);
        while (*e == ' ' || *e == '\t') e++;
        if (e != p && !*e) tb_assign(t, r, c, oc_scalar(v), oc_scalar(v), "");
        else tb_assign(t, r, c, oc_empty(), oc_str(txt), "Invalid numeric input");
      } else if (d->cls == OC_CELL)
        tb_assign(t, r, c, oc_str(txt), oc_str(txt), "");
      else
        tb_assign(t, r, c, oc_empty(), oc_str(txt), "Invalid input");
    }
  }
  free(txt);
}

static void gui_table_blur(gui_obj *fig, gui_obj *t) {
  if (t->t_er >= 0) tb_commit(fig, t, 1);
  t->t_pop_r = t->t_pop_c = -1;
  t->t_drag = 0;
  gui_dirty(t);
}

static void gui_table_changed(gui_obj *t, const char *canon) {
  if (!gui_ieq(canon, "Data")) return;
  {
    int nr, nc;
    tb_dims(t, &nr, &nc);
    if (t->t_er >= 0) tb_edit_end(t);
    t->t_pop_r = t->t_pop_c = -1;
    if (t->t_sr >= nr || t->t_sr2 >= nr || t->t_sc >= nc || t->t_sc2 >= nc) {
      t->t_sr = t->t_sc = t->t_sr2 = t->t_sc2 = -1;
      t->t_fs[0] = t->t_fs[1] = t->t_fs[2] = t->t_fs[3] = -1;
    }
  }
}

static void tb_pop_pick(gui_obj *t, int k) {
  OV *ch = NULL, *nv;
  int r = t->t_pop_r, c = t->t_pop_c;
  tb_fmtcode(gui_get(t, "ColumnFormat"), c, &ch);
  t->t_pop_r = t->t_pop_c = -1;
  gui_dirty(t);
  if (!ch || k < 0 || k >= oc_numel(ch)) return;
  nv = oc_ref(ch->cell[k]);
  tb_assign(t, r, c, nv, oc_ref(nv), "");
}

static void tb_toggle(gui_obj *t, int r, int c) {
  OV *d = gui_get(t, "Data");
  tbg g;
  tbc cell;
  int on;
  tb_geom(t, &g);
  if (!d || r >= g.nr || c >= g.nc || !tb_editable(t, c)) return;
  tb_cell(t, d, g.nr, r, c, &cell);
  if (cell.kind != TK_CHECK) return;
  on = !cell.checked;
  tb_assign(t, r, c, oc_logical(on), oc_logical(on), "");
}

static void tb_popup_open(gui_obj *t, int r, int c) {
  t->t_pop_r = r;
  t->t_pop_c = c;
  t->t_pop_hot = -1;
  gui_dirty(t);
}

/* ---------------------------------------------------------------- selection */

static void tb_select(gui_obj *t, int ar, int ac, int br, int bc, int extend) {
  if (!extend || t->t_sr < 0) {
    t->t_sr = ar;
    t->t_sc = ac;
  }
  t->t_sr2 = br;
  t->t_sc2 = bc;
  gui_dirty(t);
}

static int tb_edit_hit(gui_obj *t, tbg *g, double mx) {
  double xs = g->vx + g->cx[t->t_ec] - t->t_sx + 5 - t->escroll, best = 1e30;
  int i = 0, b = 0, n = (int)strlen(t->ebuf);
  for (;;) {
    double dd = fabs(xs + gf_text_width(g->f, g->fpx, t->ebuf, i) - mx);
    if (dd < best) {
      best = dd;
      b = i;
    }
    if (i >= n) break;
    i = gui_utf8_next(t->ebuf, i);
  }
  return b;
}

/* ---------------------------------------------------------------- input */

static void tb_scroll_to(gui_obj *t, tbg *g, int vertical, double thumb_pos) { /* thumb_pos: thumb start, absolute */
  double view = vertical ? g->vh : g->vw, total = vertical ? g->th : g->tw, origin = vertical ? g->vy : g->vx;
  double p0, p1, len, range = total - view, f;
  tb_thumb(t, g, vertical, &p0, &p1);
  len = p1 - p0;
  f = view - len > 0 ? (thumb_pos - origin) / (view - len) : 0;
  if (f < 0) f = 0;
  if (f > 1) f = 1;
  if (vertical) t->t_sy = f * range;
  else t->t_sx = f * range;
}

static int tb_mouse(gui_obj *fig, gui_obj *t, const gb_event *e) {
  tbg g;
  int r = -1, c = -1, part = 0;
  double x = e->x, y = e->y;
  int shift = (e->mods & GB_MOD_SHIFT) != 0;
  tb_geom(t, &g);
  if (e->type == GB_EV_MOUSE_UP) {
    int was = t->t_drag;
    t->t_drag = 0;
    if (was == 1) tb_fire_sel(fig, t);
    return was != 0;
  }
  /* open popup list */
  if (t->t_pop_r >= 0) {
    double px, py, pw, ph, ih;
    int inside, k;
    tb_poprect(fig, t, &g, &px, &py, &pw, &ph, &ih);
    inside = x >= px && x < px + pw && y >= py && y < py + ph;
    k = inside ? (int)((y - py - 2) / ih) : -1;
    if (e->type == GB_EV_MOUSE_MOVE) {
      if (k != t->t_pop_hot) {
        t->t_pop_hot = k;
        gui_dirty(t);
      }
      return 1;
    }
    if (e->type == GB_EV_MOUSE_DOWN) {
      if (inside) tb_pop_pick(t, k);
      else {
        t->t_pop_r = t->t_pop_c = -1;
        gui_dirty(t);
      }
      if (inside) return 1;
    } else
      return 1;
  }
  if (e->type == GB_EV_MOUSE_MOVE) {
    if (t->t_drag == 1) { /* extend selection while dragging */
      int rr, cc;
      double yy = y < g.vy ? g.vy : y >= g.vy + g.vh ? g.vy + g.vh - 1 : y;
      double xx = x < g.vx ? g.vx : x >= g.vx + g.vw ? g.vx + g.vw - 1 : x;
      rr = (int)floor((yy - g.vy + t->t_sy) / g.rowh);
      cc = tb_colat(&g, xx - g.vx + t->t_sx);
      if (rr >= g.nr) rr = g.nr - 1;
      if (cc < 0) cc = g.nc - 1;
      if (rr >= 0 && cc >= 0 && (rr != t->t_sr2 || cc != t->t_sc2)) {
        t->t_sr2 = rr;
        t->t_sc2 = cc;
        tb_reveal(t, &g, rr, cc);
        gui_dirty(t);
      }
      return 1;
    }
    if (t->t_drag == 2) {
      tb_scroll_to(t, &g, 1, y - t->t_dragoff);
      gui_dirty(t);
      return 1;
    }
    if (t->t_drag == 3) {
      tb_scroll_to(t, &g, 0, x - t->t_dragoff);
      gui_dirty(t);
      return 1;
    }
    return 0;
  }
  if (e->type != GB_EV_MOUSE_DOWN) return 0;
  /* hit test */
  {
    double rx = x - t->lx, ry = y - t->ly;
    if (rx < 0 || ry < 0 || rx >= t->lw || ry >= t->lh) part = 0;
    else if (g.vbar && x >= g.vx + g.vw && x < g.vx + g.vw + TB_SB && y >= g.vy && y < g.vy + g.vh) part = 5;
    else if (g.hbar && y >= g.vy + g.vh && y < g.vy + g.vh + TB_SB && x >= g.vx && x < g.vx + g.vw) part = 6;
    else if (x >= g.vx && x < g.vx + g.vw && y >= g.vy && y < g.vy + g.vh) {
      c = tb_colat(&g, x - g.vx + t->t_sx);
      r = (int)floor((y - g.vy + t->t_sy) / g.rowh);
      part = (c >= 0 && r >= 0 && r < g.nr) ? 1 : 0;
    } else if (g.showcol && y < g.vy && x >= g.vx && x < g.vx + g.vw) {
      c = tb_colat(&g, x - g.vx + t->t_sx);
      part = c >= 0 ? 2 : 0;
    } else if (g.showrow && x < g.vx && y >= g.vy && y < g.vy + g.vh) {
      r = (int)floor((y - g.vy + t->t_sy) / g.rowh);
      part = (r >= 0 && r < g.nr) ? 3 : 0;
    } else if (x < g.vx && y < g.vy && g.nr * g.nc > 0)
      part = 4;
  }
  /* editing: clicks inside the editor move the caret, anything else commits */
  if (t->t_er >= 0 && t->ebuf) {
    if (part == 1 && r == t->t_er && c == t->t_ec) {
      if (e->clicks >= 2) {
        t->eanchor = 0;
        t->ecaret = (int)strlen(t->ebuf);
      } else {
        t->ecaret = tb_edit_hit(t, &g, x);
        if (!shift) t->eanchor = t->ecaret;
        t->t_drag = 0;
      }
      fig->blink0 = gui_time();
      gui_dirty(t);
      return 1;
    }
    tb_commit(fig, t, 1);
  }
  if (e->button == 3) return part != 0;
  switch (part) {
  case 5:
  case 6: {
    double p0, p1;
    int v = part == 5;
    tb_thumb(t, &g, v, &p0, &p1);
    if ((v ? y : x) >= p0 && (v ? y : x) < p1) {
      t->t_drag = v ? 2 : 3;
      t->t_dragoff = (v ? y : x) - p0;
    } else {
      double page = v ? g.vh : g.vw;
      if ((v ? y : x) < p0) page = -page;
      if (v) t->t_sy += page;
      else t->t_sx += page;
    }
    gui_dirty(t);
    return 1;
  }
  case 1: {
    OV *d = gui_get(t, "Data");
    tbc cell;
    tb_cell(t, d, g.nr, r, c, &cell);
    tb_select(t, r, c, r, c, shift && t->t_sr >= 0);
    tb_reveal(t, &g, r, c);
    tb_fire_sel(fig, t);
    if (!t->alive) return 1;
    if (cell.kind == TK_CHECK && tb_editable(t, c)) {
      double cx = g.vx + g.cx[c] - t->t_sx + g.cw[c] / 2, cy = g.vy + r * g.rowh - t->t_sy + g.rowh / 2;
      if (fabs(x - cx) <= 10 && fabs(y - cy) <= 10) tb_toggle(t, r, c);
    } else if (cell.kind == TK_POP && tb_editable(t, c)) {
      tb_popup_open(t, r, c);
    } else if (e->clicks >= 2) {
      tb_edit_begin(fig, t, r, c, NULL);
    }
    if (t->alive && !shift && t->t_pop_r < 0) t->t_drag = 1;
    return 1;
  }
  case 2:
    tb_select(t, 0, c, g.nr - 1, c, shift && t->t_sc >= 0);
    tb_fire_sel(fig, t);
    return 1;
  case 3:
    tb_select(t, r, 0, r, g.nc - 1, shift && t->t_sr >= 0);
    tb_fire_sel(fig, t);
    return 1;
  case 4:
    tb_select(t, 0, 0, g.nr - 1, g.nc - 1, 0);
    tb_fire_sel(fig, t);
    return 1;
  default:
    return part != 0;
  }
}

static void tb_move(gui_obj *fig, gui_obj *t, tbg *g, int dr, int dc, int extend) {
  int r = t->t_sr2 < 0 ? 0 : t->t_sr2 + dr, c = t->t_sc2 < 0 ? 0 : t->t_sc2 + dc;
  if (r < 0) r = 0;
  if (c < 0) c = 0;
  if (r >= g->nr) r = g->nr - 1;
  if (c >= g->nc) c = g->nc - 1;
  if (r < 0 || c < 0) return;
  if (extend && t->t_sr >= 0) {
    t->t_sr2 = r;
    t->t_sc2 = c;
  } else
    tb_select(t, r, c, r, c, 0);
  tb_reveal(t, g, r, c);
  tb_fire_sel(fig, t);
  gui_dirty(t);
}

static int tb_key(gui_obj *fig, gui_obj *t, const gb_event *e) {
  tbg g;
  const char *k = e->key;
  int ctrl = (e->mods & (GB_MOD_CTRL | GB_MOD_META)) != 0, shift = (e->mods & GB_MOD_SHIFT) != 0;
  tb_geom(t, &g);
  if (t->t_pop_r >= 0) {
    OV *ch = NULL;
    int n;
    tb_fmtcode(gui_get(t, "ColumnFormat"), t->t_pop_c, &ch);
    n = ch ? (int)oc_numel(ch) : 0;
    if (!strcmp(k, "escape")) t->t_pop_r = t->t_pop_c = -1;
    else if (!strcmp(k, "downarrow") && t->t_pop_hot < n - 1) t->t_pop_hot++;
    else if (!strcmp(k, "uparrow") && t->t_pop_hot > 0) t->t_pop_hot--;
    else if (!strcmp(k, "return") || !strcmp(k, "space")) tb_pop_pick(t, t->t_pop_hot);
    gui_dirty(t);
    return 1;
  }
  if (t->t_er >= 0 && t->ebuf) {
    int n = (int)strlen(t->ebuf), consumed = 1;
    fig->blink0 = gui_time();
    if (!strcmp(k, "return")) {
      int r = t->t_er;
      tb_commit(fig, t, 1);
      if (t->alive) tb_move(fig, t, &g, r + 1 - (t->t_sr2 < 0 ? 0 : t->t_sr2), 0, 0);
    } else if (!strcmp(k, "escape")) tb_commit(fig, t, 0);
    else if (!strcmp(k, "tab")) {
      tb_commit(fig, t, 1);
      consumed = 1;
      if (t->alive) tb_move(fig, t, &g, 0, shift ? -1 : 1, 0);
    } else if (!strcmp(k, "leftarrow")) {
      t->ecaret = gui_utf8_prev(t->ebuf, t->ecaret);
      if (!shift) t->eanchor = t->ecaret;
    } else if (!strcmp(k, "rightarrow")) {
      t->ecaret = gui_utf8_next(t->ebuf, t->ecaret);
      if (!shift) t->eanchor = t->ecaret;
    } else if (!strcmp(k, "home")) {
      t->ecaret = 0;
      if (!shift) t->eanchor = 0;
    } else if (!strcmp(k, "end")) {
      t->ecaret = n;
      if (!shift) t->eanchor = n;
    } else if (!strcmp(k, "backspace")) {
      if (t->eanchor == t->ecaret) t->eanchor = gui_utf8_prev(t->ebuf, t->ecaret);
      gui_edit_insert(t, "");
    } else if (!strcmp(k, "delete")) {
      if (t->eanchor == t->ecaret) t->eanchor = gui_utf8_next(t->ebuf, t->ecaret);
      gui_edit_insert(t, "");
    } else if (ctrl && !strcmp(k, "a")) {
      t->eanchor = 0;
      t->ecaret = n;
    } else if (!ctrl && e->text[0] && (unsigned char)e->text[0] >= 32 && e->text[0] != 127)
      gui_edit_insert(t, e->text);
    else
      consumed = ctrl ? 0 : 1;
    gui_dirty(t);
    return consumed;
  }
  if (ctrl || g.nr * g.nc == 0) return 0;
  if (!strcmp(k, "uparrow")) tb_move(fig, t, &g, -1, 0, shift);
  else if (!strcmp(k, "downarrow")) tb_move(fig, t, &g, 1, 0, shift);
  else if (!strcmp(k, "leftarrow")) tb_move(fig, t, &g, 0, -1, shift);
  else if (!strcmp(k, "rightarrow")) tb_move(fig, t, &g, 0, 1, shift);
  else if (!strcmp(k, "pageup")) tb_move(fig, t, &g, -(int)(g.vh / g.rowh > 1 ? g.vh / g.rowh - 1 : 1), 0, shift);
  else if (!strcmp(k, "pagedown")) tb_move(fig, t, &g, (int)(g.vh / g.rowh > 1 ? g.vh / g.rowh - 1 : 1), 0, shift);
  else if (!strcmp(k, "home")) tb_move(fig, t, &g, 0, -g.nc, shift);
  else if (!strcmp(k, "end")) tb_move(fig, t, &g, 0, g.nc, shift);
  else if (!strcmp(k, "tab")) {
    int r = t->t_sr2, c = t->t_sc2;
    if (r < 0) return 0;
    if (shift) {
      if (c > 0) c--;
      else if (r > 0) {
        r--;
        c = g.nc - 1;
      } else
        return 0;
    } else {
      if (c < g.nc - 1) c++;
      else if (r < g.nr - 1) {
        r++;
        c = 0;
      } else
        return 0;
    }
    tb_select(t, r, c, r, c, 0);
    tb_reveal(t, &g, r, c);
    tb_fire_sel(fig, t);
  } else if (!strcmp(k, "return") || !strcmp(k, "f2") || !strcmp(k, "space")) {
    int r = t->t_sr2, c = t->t_sc2;
    OV *d = gui_get(t, "Data");
    tbc cell;
    if (r < 0 || c < 0 || r >= g.nr || c >= g.nc || !d) return 1;
    tb_cell(t, d, g.nr, r, c, &cell);
    if (cell.kind == TK_CHECK && strcmp(k, "return")) tb_toggle(t, r, c);
    else if (cell.kind == TK_POP && tb_editable(t, c)) tb_popup_open(t, r, c);
    else if (strcmp(k, "space") && tb_editable(t, c)) tb_edit_begin(fig, t, r, c, NULL);
    else if (!strcmp(k, "return")) tb_move(fig, t, &g, 1, 0, 0);
  } else if (e->text[0] && (unsigned char)e->text[0] >= 32 && e->text[0] != 127) {
    int r = t->t_sr2, c = t->t_sc2;
    if (r >= 0 && c >= 0 && r < g.nr && c < g.nc && tb_editable(t, c)) tb_edit_begin(fig, t, r, c, e->text);
  } else
    return 0;
  gui_dirty(t);
  return 1;
}

static int gui_table_event(gui_obj *fig, gui_obj *t, const gb_event *e) {
  tbg g;
  switch (e->type) {
  case GB_EV_MOUSE_DOWN:
  case GB_EV_MOUSE_MOVE:
  case GB_EV_MOUSE_UP:
    return tb_mouse(fig, t, e);
  case GB_EV_WHEEL:
    tb_geom(t, &g);
    if (!g.vbar && !g.hbar) return 0;
    if ((e->mods & GB_MOD_SHIFT) || !g.vbar) t->t_sx -= e->wheel * 3 * 20;
    else t->t_sy -= e->wheel * 3 * g.rowh;
    tb_geom(t, &g);
    gui_dirty(t);
    return 1;
  case GB_EV_KEY_DOWN:
    return tb_key(fig, t, e);
  default:
    return 0;
  }
}

OCB(uitable) {
  int k;
  gui_obj *o;
  OC_BI_PROLOGUE;
  o = gui_make_child(GT_UITABLE, "uitable", nin, in, &k);
  gui_set_pairs_no_parent(o, nin - k, in + k, "uitable");
  gui_created(o);
  if (nout > 0) out[0] = oc_scalar(o->h);
}

/* hidden test hook: __gui_inject__(fig, "mousedown"|"mouseup"|"mousemove"|"wheel"|"key", ...)
 *   mouse*: x, y [, button, clicks, mods]     wheel: x, y, amount [, mods]     key: name [, text [, mods]] */
OCB(__gui_inject__) {
  gui_obj *fig;
  gb_event e;
  char *kind;
  OC_BI_PROLOGUE;
  (void)nout;
  (void)out;
  if (nin < 2) oc_error("__gui_inject__: usage: __gui_inject__ (fig, kind, ...)");
  fig = gui_from_ov(in[0], "__gui_inject__", 0);
  kind = oc_to_cstr(in[1]);
  memset(&e, 0, sizeof e);
  e.button = 1;
  e.clicks = 1;
  if (!strcmp(kind, "key") || !strcmp(kind, "keyup")) {
    char *nm = nin > 2 ? oc_to_cstr(in[2]) : oc_strdup("");
    char *tx = nin > 3 ? oc_to_cstr(in[3]) : oc_strdup("");
    e.type = !strcmp(kind, "key") ? GB_EV_KEY_DOWN : GB_EV_KEY_UP;
    snprintf(e.key, sizeof e.key, "%s", nm);
    snprintf(e.text, sizeof e.text, "%s", tx);
    if (nin > 4) e.mods = (int)oc_to_double(in[4], "__gui_inject__");
    free(nm);
    free(tx);
  } else {
    if (nin < 4) oc_error("__gui_inject__: x and y are required");
    e.x = (int)oc_to_double(in[2], "__gui_inject__");
    e.y = (int)oc_to_double(in[3], "__gui_inject__");
    if (!strcmp(kind, "wheel")) {
      e.type = GB_EV_WHEEL;
      e.wheel = nin > 4 ? oc_to_double(in[4], "__gui_inject__") : 1;
      if (nin > 5) e.mods = (int)oc_to_double(in[5], "__gui_inject__");
    } else {
      e.type = !strcmp(kind, "mousedown") ? GB_EV_MOUSE_DOWN : !strcmp(kind, "mouseup") ? GB_EV_MOUSE_UP : GB_EV_MOUSE_MOVE;
      if (nin > 4) e.button = (int)oc_to_double(in[4], "__gui_inject__");
      if (nin > 5) e.clicks = (int)oc_to_double(in[5], "__gui_inject__");
      if (nin > 6) e.mods = (int)oc_to_double(in[6], "__gui_inject__");
    }
  }
  free(kind);
  gui_on_event(fig, &e);
}
