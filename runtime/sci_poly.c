/*
 * sci_poly.c - Scilab polynomials, rationals and linear systems (part of octrt_sci.c).
 * A polynomial matrix is a cell of coefficient rows in ascending order; a rational is the tlist
 * ["r","num","den","dt"], as in Scilab.
 * SPDX-License-Identifier: MIT
 */

/* ------------------------------------------------------------------ coefficient rows */
static OV *sci_pc_new(oc_idx n, int cplx) { return cplx ? oc_alloc_cplx(OC_DOUBLE, 1, n) : oc_alloc(OC_DOUBLE, 1, n); }
static oc_idx sci_pc_deg(const OV *p) { /* index of the last nonzero coefficient, 0 for the zero polynomial */
  oc_idx i = oc_numel(p) - 1;
  while (i > 0 && p->re[i] == 0 && !(p->im && p->im[i] != 0)) i--;
  return i < 0 ? 0 : i;
}
static OV *sci_pc_trim(OV *p) { /* consumes p */
  oc_idx n = sci_pc_deg(p) + 1, i;
  OV *q;
  if (n == oc_numel(p)) return p;
  q = sci_pc_new(n, p->im != NULL);
  for (i = 0; i < n; i++) {
    q->re[i] = p->re[i];
    if (p->im) q->im[i] = p->im[i];
  }
  oc_unref(p);
  return q;
}
static OV *sci_pc_add(const OV *a, const OV *b, double sb) {
  oc_idx na = oc_numel(a), nb = oc_numel(b), n = na > nb ? na : nb, i;
  OV *r = sci_pc_new(n, a->im || b->im);
  for (i = 0; i < n; i++) {
    r->re[i] = (i < na ? a->re[i] : 0) + sb * (i < nb ? b->re[i] : 0);
    if (r->im) r->im[i] = (i < na && a->im ? a->im[i] : 0) + sb * (i < nb && b->im ? b->im[i] : 0);
  }
  return sci_pc_trim(r);
}
static OV *sci_pc_mul(const OV *a, const OV *b) {
  oc_idx na = oc_numel(a), nb = oc_numel(b), i, j;
  OV *r = sci_pc_new(na + nb - 1, a->im || b->im);
  for (i = 0; i < na; i++)
    for (j = 0; j < nb; j++) {
      double ar = a->re[i], ai = a->im ? a->im[i] : 0, br = b->re[j], bi = b->im ? b->im[j] : 0;
      r->re[i + j] += ar * br - ai * bi;
      if (r->im) r->im[i + j] += ar * bi + ai * br;
    }
  return sci_pc_trim(r);
}
static int sci_pc_zero(const OV *p) { return sci_pc_deg(p) == 0 && p->re[0] == 0 && !(p->im && p->im[0] != 0); }
/* real long division a = q*b + r */
static void sci_pc_div(const OV *a, const OV *b, OV **q, OV **r) {
  oc_idx da = sci_pc_deg(a), db = sci_pc_deg(b), i, j;
  OV *rr = oc_copy(a), *qq = oc_alloc(OC_DOUBLE, 1, da >= db ? da - db + 1 : 1);
  if (sci_pc_zero(b)) oc_error("Division by zero...");
  for (i = da - db; i >= 0; i--) {
    double t = rr->re[i + db] / b->re[db];
    qq->re[i] = t;
    for (j = 0; j < db; j++) rr->re[i + j] -= t * b->re[j];
    rr->re[i + db] = 0;
  }
  if (q) *q = sci_pc_trim(qq); else oc_unref(qq);
  if (r) *r = sci_pc_trim(rr); else oc_unref(rr);
}
static double sci_pc_norm(const OV *p) {
  double m = 0;
  oc_idx i;
  for (i = 0; i < oc_numel(p); i++)
    if (fabs(p->re[i]) > m) m = fabs(p->re[i]);
  return m;
}
/* monic greatest common divisor by Euclid's algorithm; remainders at rounding level count as zero */
static OV *sci_pc_gcd(const OV *a, const OV *b) {
  OV *x = oc_copy(a), *y = oc_copy(b), *r;
  oc_idx i;
  double s;
  while (!sci_pc_zero(y)) {
    double tol = 1e-10 * (sci_pc_norm(x) + 1e-300);
    sci_pc_div(x, y, NULL, &r);
    for (i = 0; i < oc_numel(r); i++)
      if (fabs(r->re[i]) <= tol) r->re[i] = 0;
    r = sci_pc_trim(r);
    oc_unref(x);
    x = y;
    y = r;
    if (!sci_pc_zero(y)) { /* keep the sequence scaled */
      s = sci_pc_norm(y);
      for (i = 0; i < oc_numel(y); i++) y->re[i] /= s;
    }
  }
  oc_unref(y);
  x = sci_pc_trim(x);
  s = x->re[oc_numel(x) - 1];
  if (s != 0)
    for (i = 0; i < oc_numel(x); i++) x->re[i] /= s;
  return x;
}

/* ------------------------------------------------------------------ polynomial matrices */
static OV *sci_pm_new(oc_idx r, oc_idx c, const char *var) {
  OV *v = oc_cell_new(r, c);
  v->sk = SK_POLY;
  snprintf(v->pv, sizeof v->pv, "%s", var);
  return v;
}
static OV *sci_topoly(const OV *v, const char *var) {
  OV *p;
  oc_idx i, n = oc_numel(v);
  if (v->sk == SK_POLY) return oc_ref((OV *)v);
  if (!SCI_NUM(v)) oc_error("Undefined operation for the given operands.");
  p = sci_pm_new(v->r, v->c, var);
  for (i = 0; i < n; i++) oc_set(&p->cell[i], v->im ? oc_complex(v->re[i], v->im[i]) : oc_scalar(v->re[i]));
  oc_copy_dims(p, v);
  return p;
}
static OV *sci_pm_mul(OV *a, OV *b) { /* matrix product, or scalar times matrix */
  int sa = oc_numel(a) == 1, sb = oc_numel(b) == 1;
  oc_idx i, j, k;
  OV *r;
  if (sa || sb) {
    OV *m = sa ? b : a, *s = sa ? a : b;
    r = sci_pm_new(m->r, m->c, a->pv);
    for (i = 0; i < oc_numel(m); i++) oc_set(&r->cell[i], sci_pc_mul(s->cell[0], m->cell[i]));
    return r;
  }
  if (a->c != b->r) oc_error("Operator *: Wrong dimensions for operation [%s] * [%s].", sci_dims(a), sci_dims(b));
  r = sci_pm_new(a->r, b->c, a->pv);
  for (i = 0; i < a->r; i++)
    for (j = 0; j < b->c; j++) {
      OV *s = oc_scalar(0);
      for (k = 0; k < a->c; k++) {
        OV *t = sci_pc_mul(a->cell[k * a->r + i], b->cell[j * b->r + k]);
        oc_set(&s, sci_pc_add(s, t, 1));
        oc_unref(t);
      }
      oc_set(&r->cell[j * r->r + i], s);
    }
  return r;
}

static OV *sci_poly_binary(int op, OV *a0, OV *b0) {
  const char *var = a0->sk == SK_POLY ? a0->pv : b0->pv;
  OV *a, *b, *r = NULL;
  oc_idx i, n;
  int sa, sb;
  if (a0->sk == SK_POLY && b0->sk == SK_POLY && strcmp(a0->pv, b0->pv)) {
    if (op == OC_OP_EQ || op == OC_OP_NE) return oc_logical(op == OC_OP_NE);
    return sci_overload(sci_opcode[op], a0, b0);
  }
  if (oc_numel(a0) == 0 || oc_numel(b0) == 0) return op == OC_OP_EQ || op == OC_OP_NE ? oc_logical(op == OC_OP_NE) : oc_empty();
  if ((op == OC_OP_DIV || op == OC_OP_EDIV) && b0->sk != SK_POLY && (op == OC_OP_EDIV || oc_numel(b0) == 1)) { /* p/2 stays a polynomial */
    OV *one = oc_scalar(1), *inv = oc_binary(OC_OP_EDIV, one, b0);
    r = sci_poly_binary(OC_OP_EMUL, a0, inv);
    oc_unref(one);
    oc_unref(inv);
    return r;
  }
  if (op == OC_OP_DIV || op == OC_OP_EDIV || op == OC_OP_LDIV || op == OC_OP_ELDIV) return sci_rat_binary(op, a0, b0);
  if (op == OC_OP_POW || op == OC_OP_EPOW) {
    double e;
    int k;
    if (b0->sk == SK_POLY || (oc_numel(b0) != 1 && !(op == OC_OP_EPOW && oc_numel(a0) == 1))) return sci_overload(sci_opcode[op], a0, b0);
    if (oc_numel(b0) != 1) { /* s.^[0 1 2] */
      r = sci_pm_new(b0->r, b0->c, var);
      for (i = 0; i < oc_numel(b0); i++) {
        OV *q = oc_scalar(b0->re[i]), *t = sci_poly_binary(op, a0, q);
        if (t->sk != SK_POLY) oc_error("Invalid exponent.");
        oc_set(&r->cell[i], oc_ref(t->cell[0]));
        oc_unref(q);
        oc_unref(t);
      }
      return r;
    }
    e = b0->re[0];
    if (e != floor(e)) oc_error("Invalid exponent: expected finite integers values.");
    if (e < 0) {
      OV *one = oc_scalar(1), *pe = oc_scalar(-e), *q = sci_poly_binary(op, a0, pe);
      r = sci_rat_binary(OC_OP_EDIV, one, q);
      oc_unref(one);
      oc_unref(pe);
      oc_unref(q);
      return r;
    }
    if (op == OC_OP_POW && oc_numel(a0) > 1) {
      if (a0->r != a0->c) oc_error("%%p_p_s: Wrong size: Square matrix expected.");
      if (e == 0) {
        r = sci_pm_new(a0->r, a0->c, var);
        for (i = 0; i < oc_numel(r); i++) oc_set(&r->cell[i], oc_scalar(i % (r->r + 1) == 0));
        return r;
      }
      r = oc_ref(a0);
      for (k = 1; k < (int)e; k++) oc_set(&r, sci_pm_mul(r, a0));
      return r;
    }
    r = sci_pm_new(a0->r, a0->c, var);
    for (i = 0; i < oc_numel(a0); i++) {
      OV *t = oc_scalar(1);
      for (k = 0; k < (int)e; k++) oc_set(&t, sci_pc_mul(t, a0->cell[i]));
      oc_set(&r->cell[i], t);
    }
    return r;
  }
  a = sci_topoly(a0, var);
  b = sci_topoly(b0, var);
  sa = oc_numel(a) == 1;
  sb = oc_numel(b) == 1;
  if (op == OC_OP_MUL) {
    r = sci_pm_mul(a, b);
    oc_unref(a);
    oc_unref(b);
    return r;
  }
  if (!sa && !sb && (a->r != b->r || a->c != b->c)) {
    if (op == OC_OP_EQ || op == OC_OP_NE) return oc_logical(op == OC_OP_NE);
    sci_checkdims(op, a, b);
  }
  if (op == OC_OP_EQ || op == OC_OP_NE) {
    r = sci_boolfill(sa ? b->r : a->r, sa ? b->c : a->c, 0);
    n = oc_numel(r);
    for (i = 0; i < n; i++) r->re[i] = oc_isequal(a->cell[sa ? 0 : i], b->cell[sb ? 0 : i]) == (op == OC_OP_EQ);
  } else if (op == OC_OP_ADD || op == OC_OP_SUB || op == OC_OP_EMUL) {
    r = sci_pm_new(sa ? b->r : a->r, sa ? b->c : a->c, var);
    n = oc_numel(r);
    for (i = 0; i < n; i++) {
      OV *p = a->cell[sa ? 0 : i], *q = b->cell[sb ? 0 : i];
      oc_set(&r->cell[i], op == OC_OP_EMUL ? sci_pc_mul(p, q) : sci_pc_add(p, q, op == OC_OP_SUB ? -1 : 1));
    }
  } else
    return sci_overload(sci_opcode[op], a0, b0);
  oc_unref(a);
  oc_unref(b);
  return r;
}
static OV *sci_poly_unary(int op, OV *a) {
  OV *r;
  oc_idx i, j;
  if (op == OC_OP_UPLUS) return oc_ref(a);
  if (op == OC_OP_NEG) {
    OV *m = oc_scalar(-1);
    r = sci_poly_binary(OC_OP_EMUL, m, a);
    oc_unref(m);
    return r;
  }
  if (op == OC_OP_NOT) return sci_overload("5", a, NULL);
  r = sci_pm_new(a->c, a->r, a->pv);
  for (i = 0; i < a->r; i++)
    for (j = 0; j < a->c; j++) {
      OV *p = oc_ref(a->cell[j * a->r + i]);
      if (op == OC_OP_CTRANSPOSE && p->im) {
        oc_idx k;
        p = oc_unique(&p);
        for (k = 0; k < oc_numel(p); k++) p->im[k] = -p->im[k];
      }
      oc_set(&r->cell[i * a->c + j], p);
    }
  return r;
}

/* ------------------------------------------------------------------ rationals */
static int sci_simp_on = 1; /* simp_mode() */
static void sci_simp_pair(OV **np, OV **dp) { /* cancel common factors of two real polynomials, in place */
  OV *g, *q;
  oc_idx i;
  if ((*np)->im || (*dp)->im) return;
  if (sci_pc_zero(*dp)) return;
  if (sci_pc_deg(*np) > 0 || sci_pc_zero(*np)) {
    g = sci_pc_gcd(*np, *dp);
    if (sci_pc_deg(g) > 0) {
      sci_pc_div(*np, g, &q, NULL);
      oc_set(np, q);
      sci_pc_div(*dp, g, &q, NULL);
      oc_set(dp, q);
    }
    oc_unref(g);
  }
  if (sci_pc_deg(*dp) == 0 && (*dp)->re[0] != 1) { /* a constant denominator becomes 1 */
    double d = (*dp)->re[0];
    OV *n = oc_unique(np);
    for (i = 0; i < oc_numel(n); i++) n->re[i] /= d;
    oc_set(dp, oc_scalar(1));
  }
}
static OV *sci_rat_make(OV *num, OV *den, OV *dt) {
  OV *r = sci_list_new(4), *h = sci_smat(1, 4);
  sci_sset(h, 0, "r");
  sci_sset(h, 1, "num");
  sci_sset(h, 2, "den");
  sci_sset(h, 3, "dt");
  oc_set(&r->cell[0], h);
  oc_set(&r->cell[1], num);
  oc_set(&r->cell[2], den);
  oc_set(&r->cell[3], dt ? oc_ref(dt) : oc_empty());
  r->sk = SK_TLIST;
  return r;
}
static const char *sci_ratvar(const OV *v) {
  if (v->sk == SK_POLY) return v->pv;
  if (sci_israt(v)) return SCI_ISPOLY(v->cell[2]) ? v->cell[2]->pv : (SCI_ISPOLY(v->cell[1]) ? v->cell[1]->pv : NULL);
  return NULL;
}
static void sci_rat_parts(OV *v, const char *var, OV **n, OV **d, OV **dt) { /* new references */
  if (sci_israt(v)) {
    *n = sci_topoly(v->cell[1], var);
    *d = sci_topoly(v->cell[2], var);
    if (oc_numel(v->cell[3])) *dt = v->cell[3];
  } else {
    oc_idx i;
    if (!(v->sk == SK_POLY || v->cls == OC_DOUBLE)) oc_error("Undefined operation for the given operands.");
    *n = sci_topoly(v, var);
    *d = sci_pm_new(v->r, v->c, var);
    for (i = 0; i < oc_numel(v); i++) oc_set(&(*d)->cell[i], oc_scalar(1));
  }
}
/* one entry: an/ad op bn/bd */
static void sci_rat_entry(int op, OV *an, OV *ad, OV *bn, OV *bd, OV **rn, OV **rd) {
  OV *n, *d;
  if (op == OC_OP_ADD || op == OC_OP_SUB) {
    double s = op == OC_OP_SUB ? -1 : 1;
    if (oc_isequal(ad, bd)) {
      n = sci_pc_add(an, bn, s);
      d = oc_ref(ad);
    } else {
      OV *x = sci_pc_mul(an, bd), *y = sci_pc_mul(bn, ad);
      n = sci_pc_add(x, y, s);
      d = sci_pc_mul(ad, bd);
      oc_unref(x);
      oc_unref(y);
    }
  } else if (op == OC_OP_MUL) {
    n = sci_pc_mul(an, bn);
    d = sci_pc_mul(ad, bd);
  } else {
    if (sci_pc_zero(bn)) oc_error("Division by zero...");
    n = sci_pc_mul(an, bd);
    d = sci_pc_mul(ad, bn);
  }
  if (sci_simp_on) sci_simp_pair(&n, &d);
  *rn = n;
  *rd = d;
}
static OV *sci_rat_inv(OV *a);
static OV *sci_rat_binary(int op, OV *a, OV *b) {
  const char *va = sci_ratvar(a), *vb = sci_ratvar(b), *var = va ? va : (vb ? vb : "s");
  OV *an, *ad, *bn, *bd, *dt = NULL, *n, *d, *r;
  oc_idx i, j, k, m;
  int sa, sb;
  if (va && vb && strcmp(va, vb)) return sci_overload(sci_opcode[op], a, b);
  if (op == OC_OP_LDIV || op == OC_OP_ELDIV) return sci_rat_binary(op == OC_OP_LDIV ? OC_OP_DIV : OC_OP_EDIV, b, a);
  if (op == OC_OP_POW || op == OC_OP_EPOW) {
    double e;
    OV *t;
    if (!sci_israt(a) || b->cls != OC_DOUBLE || oc_numel(b) != 1 || b->re[0] != floor(b->re[0])) return sci_overload(sci_opcode[op], a, b);
    e = b->re[0];
    if (e == 0) {
      t = oc_scalar(1);
      r = sci_rat_binary(OC_OP_DIV, t, t);
      oc_unref(t);
      return r;
    }
    if (e < 0) {
      t = oc_scalar(1);
      r = sci_rat_binary(op == OC_OP_POW ? OC_OP_DIV : OC_OP_EDIV, t, a);
      oc_unref(t);
    } else
      r = oc_ref(a);
    t = oc_ref(r);
    for (k = 1; k < (oc_idx)fabs(e); k++) oc_set(&r, sci_rat_binary(op == OC_OP_POW ? OC_OP_MUL : OC_OP_EMUL, r, t));
    oc_unref(t);
    return r;
  }
  if (op > OC_OP_EDIV && op != OC_OP_EQ && op != OC_OP_NE) return sci_overload(sci_opcode[op], a, b);
  if ((op == OC_OP_DIV || op == OC_OP_EDIV) && b->cls == OC_DOUBLE && oc_numel(b) == 1 && sci_israt(a) && b->re[0] != 0) /* r / constant */
    return sci_rat_make(sci_poly_binary(OC_OP_EDIV, sci_topoly(a->cell[1], var), b), sci_topoly(a->cell[2], var), oc_numel(a) > 3 ? a->cell[3] : NULL);
  sci_rat_parts(a, var, &an, &ad, &dt);
  sci_rat_parts(b, var, &bn, &bd, &dt);
  sa = oc_numel(an) == 1;
  sb = oc_numel(bn) == 1;
  if (op == OC_OP_DIV && !sb) { /* A/B = A*inv(B) */
    OV *t = sci_rat_make(bn, bd, dt), *q = sci_rat_inv(t);
    r = sci_rat_binary(OC_OP_MUL, a, q);
    oc_unref(t);
    oc_unref(q);
    oc_unref(an);
    oc_unref(ad);
    return r;
  }
  if (op == OC_OP_MUL && !sa && !sb) {
    if (an->c != bn->r) oc_error("Operator *: Wrong dimensions for operation [%s] * [%s].", sci_dims(an), sci_dims(bn));
    n = sci_pm_new(an->r, bn->c, var);
    d = sci_pm_new(an->r, bn->c, var);
    for (i = 0; i < an->r; i++)
      for (j = 0; j < bn->c; j++) {
        OV *sn = oc_scalar(0), *sd = oc_scalar(1);
        for (k = 0; k < an->c; k++) {
          OV *tn, *td, *un, *ud;
          sci_rat_entry(OC_OP_MUL, an->cell[k * an->r + i], ad->cell[k * an->r + i], bn->cell[j * bn->r + k], bd->cell[j * bn->r + k], &tn, &td);
          sci_rat_entry(OC_OP_ADD, sn, sd, tn, td, &un, &ud);
          oc_set(&sn, un);
          oc_set(&sd, ud);
          oc_unref(tn);
          oc_unref(td);
        }
        oc_set(&n->cell[j * n->r + i], sn);
        oc_set(&d->cell[j * n->r + i], sd);
      }
  } else {
    int eop = op == OC_OP_EMUL ? OC_OP_MUL : (op == OC_OP_EDIV ? OC_OP_DIV : op);
    if (!sa && !sb && (an->r != bn->r || an->c != bn->c)) sci_checkdims(op, an, bn);
    n = sci_pm_new(sa ? bn->r : an->r, sa ? bn->c : an->c, var);
    d = sci_pm_new(n->r, n->c, var);
    m = oc_numel(n);
    for (i = 0; i < m; i++) {
      OV *tn, *td;
      sci_rat_entry(eop, an->cell[sa ? 0 : i], ad->cell[sa ? 0 : i], bn->cell[sb ? 0 : i], bd->cell[sb ? 0 : i], &tn, &td);
      oc_set(&n->cell[i], tn);
      oc_set(&d->cell[i], td);
    }
  }
  r = sci_rat_make(n, d, dt);
  oc_unref(an);
  oc_unref(ad);
  oc_unref(bn);
  oc_unref(bd);
  return r;
}
static OV *sci_rat_unary(int op, OV *a) {
  if (op == OC_OP_UPLUS) return oc_ref(a);
  if (op == OC_OP_NOT) return sci_overload("5", a, NULL);
  return sci_rat_make(sci_unary(op, a->cell[1]), op == OC_OP_NEG ? oc_ref(a->cell[2]) : sci_unary(op, a->cell[2]), a->cell[3]);
}
static OV *sci_rat_cat(int dim, int n, OV **v) {
  OV **p = (OV **)oc_malloc(sizeof(OV *) * (size_t)n), **q = (OV **)oc_malloc(sizeof(OV *) * (size_t)n), *dt = NULL, *r;
  const char *var = NULL;
  int i;
  for (i = 0; i < n && !var; i++) var = sci_ratvar(v[i]);
  for (i = 0; i < n; i++) sci_rat_parts(v[i], var ? var : "s", &p[i], &q[i], &dt);
  r = sci_rat_make(sci_cat(dim, n, p), sci_cat(dim, n, q), dt);
  for (i = 0; i < n; i++) {
    oc_unref(p[i]);
    oc_unref(q[i]);
  }
  free(p);
  free(q);
  return r;
}
/* Gauss-Jordan over the rationals */
static OV *sci_rat_elim(OV *a, OV **detout) {
  OV *an, *ad, *dt = NULL, *one = oc_scalar(1), *zero = oc_scalar(0), **m, *det, *r;
  const char *var = sci_ratvar(a);
  oc_idx n, i, j, k;
  if (!var) var = "s";
  sci_rat_parts(a, var, &an, &ad, &dt);
  n = an->r;
  if (n != an->c) oc_error("Wrong size for input argument #1: Square matrix expected.");
  det = sci_rat_binary(OC_OP_DIV, one, one);
  m = (OV **)oc_malloc(sizeof(OV *) * (size_t)(2 * n * n + 1));
#define M_(i, j) m[(j) * n + (i)]
  for (i = 0; i < n; i++)
    for (j = 0; j < n; j++) {
      OV *x = sci_pm_new(1, 1, var), *y = sci_pm_new(1, 1, var);
      oc_set(&x->cell[0], oc_ref(an->cell[j * n + i]));
      oc_set(&y->cell[0], oc_ref(ad->cell[j * n + i]));
      M_(i, j) = sci_rat_make(x, y, NULL);
      M_(i, n + j) = sci_rat_binary(OC_OP_DIV, i == j ? one : zero, one);
    }
  for (k = 0; k < n; k++) {
    OV *pv;
    for (i = k; i < n && sci_pc_zero(M_(i, k)->cell[1]->cell[0]); i++) {}
    if (i == n) {
      if (!detout) oc_error("Problem is singular.");
      oc_set(&det, sci_rat_binary(OC_OP_DIV, zero, one));
      break;
    }
    if (i != k) {
      for (j = 0; j < 2 * n; j++) {
        OV *t = M_(i, j);
        M_(i, j) = M_(k, j);
        M_(k, j) = t;
      }
      oc_set(&det, sci_rat_unary(OC_OP_NEG, det));
    }
    pv = oc_ref(M_(k, k));
    oc_set(&det, sci_rat_binary(OC_OP_MUL, det, pv));
    for (j = 0; j < 2 * n; j++) oc_set(&M_(k, j), sci_rat_binary(OC_OP_DIV, M_(k, j), pv));
    oc_unref(pv);
    for (i = 0; i < n; i++) {
      OV *f;
      if (i == k || sci_pc_zero(M_(i, k)->cell[1]->cell[0])) continue;
      f = oc_ref(M_(i, k));
      for (j = 0; j < 2 * n; j++) {
        OV *t = sci_rat_binary(OC_OP_MUL, f, M_(k, j));
        oc_set(&M_(i, j), sci_rat_binary(OC_OP_SUB, M_(i, j), t));
        oc_unref(t);
      }
      oc_unref(f);
    }
  }
  {
    OV *rn = sci_pm_new(n, n, var), *rd = sci_pm_new(n, n, var);
    for (i = 0; i < n; i++)
      for (j = 0; j < n; j++) {
        oc_set(&rn->cell[j * n + i], oc_ref(M_(i, n + j)->cell[1]->cell[0]));
        oc_set(&rd->cell[j * n + i], oc_ref(M_(i, n + j)->cell[2]->cell[0]));
      }
    r = sci_rat_make(rn, rd, dt);
  }
  for (i = 0; i < 2 * n * n; i++) oc_unref(m[i]);
#undef M_
  free(m);
  oc_unref(an);
  oc_unref(ad);
  oc_unref(one);
  oc_unref(zero);
  if (detout) *detout = det; else oc_unref(det);
  return r;
}
static OV *sci_rat_inv(OV *a) { return sci_rat_elim(a, NULL); }

/* ------------------------------------------------------------------ builtins */
#define SCB(sym) void sci_bi_##sym(OV *const *caps, int nin, OV **in, int nout, OV **out)
#define SCI_PRO (void)caps; (void)nin; (void)in; (void)nout; (void)out

static OV *sci_roots_of(const OV *coef) { /* ascending coefficients -> complex column */
  oc_idx d = sci_pc_deg(coef), i;
  OV *p, *o[1] = {NULL}, *r;
  if (d < 1) return oc_empty();
  p = sci_pc_new(d + 1, coef->im != NULL);
  for (i = 0; i <= d; i++) {
    p->re[i] = coef->re[d - i];
    if (p->im) p->im[i] = coef->im[d - i];
  }
  oc_bi_roots(NULL, 1, &p, 1, o);
  oc_unref(p);
  r = oc_unique(&o[0]);
  if (!r->im) oc_make_complex(r);
  if (!coef->im) /* one or two Newton steps give well separated roots to the last digit */
    for (i = 0; i < oc_numel(r); i++) {
      int k;
      for (k = 0; k < 2; k++) {
        double x = r->re[i], y = r->im[i], a = 0, b = 0, c = 0, e = 0, t, q, s = 0;
        oc_idx j;
        for (j = d; j >= 0; j--) { /* a + ib = p(z), c + ie = p'(z), s = sum |c_j| |z|^j */
          t = c * x - e * y + a;
          e = c * y + e * x + b;
          c = t;
          t = a * x - b * y + coef->re[j];
          b = a * y + b * x;
          a = t;
          s = s * hypot(x, y) + fabs(coef->re[j]);
        }
        q = c * c + e * e;
        if (q == 0 || hypot(a, b) == 0) break;
        t = (a * c + b * e) / q;
        e = (b * c - a * e) / q;
        if (hypot(t, e) > 1e-7 * hypot(x, y) || 1e3 * 2.2e-16 * s / sqrt(q) > 1e-7 * hypot(x, y)) break; /* multiple roots stay as they are */
        r->re[i] = x - t;
        r->im[i] = y - e;
      }
      if (fabs(r->im[i]) < 1e-9 && fabs(r->re[i] - floor(r->re[i] + 0.5)) < 1e-9 * (1 + fabs(r->re[i]))) { /* a whole root that is exact */
        double x = floor(r->re[i] + 0.5), a = 0;
        oc_idx j;
        for (j = d; j >= 0; j--) a = a * x + coef->re[j];
        if (a == 0) {
          r->re[i] = x;
          r->im[i] = 0;
        }
      }
    }
  return r;
}
static OV *sci_poly_from_roots(const OV *z) {
  OV *p = oc_scalar(1);
  oc_idx i;
  int allreal = 1;
  double nrm = 0;
  for (i = 0; i < oc_numel(z); i++) {
    OV *t = sci_pc_new(2, z->im != NULL);
    t->re[0] = -z->re[i];
    t->re[1] = 1;
    if (z->im) t->im[0] = -z->im[i];
    oc_set(&p, sci_pc_mul(p, t));
    oc_unref(t);
  }
  if (p->im) { /* conjugate pairs give real coefficients */
    for (i = 0; i < oc_numel(p); i++) nrm += fabs(p->re[i]);
    for (i = 0; i < oc_numel(p); i++)
      if (fabs(p->im[i]) > 1e-12 * (nrm + 1)) allreal = 0;
    if (allreal) oc_set(&p, oc_real_part(p));
  }
  return p;
}
SCB(poly) { /* poly(a, "x" [, "roots" | "coeff"]) */
  char *var, *flag = NULL, var7[8];
  OV *a, *r;
  int co;
  SCI_PRO;
  sci_nargs("poly", nin, 2, 3);
  var = sci_argstr("poly", nin, in, 1);
  if (nin > 2) flag = sci_argstr("poly", nin, in, 2);
  a = in[0];
  if (!SCI_NUM(a)) oc_error("poly: Wrong type for input argument #1: Real or complex matrix expected.");
  snprintf(var7, sizeof var7, "%.6s", var);
  r = sci_pm_new(1, 1, var7);
  co = flag && flag[0] == 'c';
  if (co) {
    OV *c = oc_reshape(a, 1, oc_numel(a));
    oc_set(&r->cell[0], sci_pc_trim(oc_unique(&c)));
  } else if (oc_numel(a) == 0)
    oc_set(&r->cell[0], oc_scalar(1));
  else if (a->r == a->c && a->r > 1) { /* characteristic polynomial */
    OV *e[1] = {NULL};
    oc_bi_eig(NULL, 1, &a, 1, e);
    oc_set(&r->cell[0], sci_poly_from_roots(e[0]));
    oc_unref(e[0]);
    { /* integer matrices have integer coefficients */
      OV *c = oc_unique(&r->cell[0]);
      oc_idx i, ok = 1;
      for (i = 0; i < oc_numel(a); i++) ok = ok && a->re[i] == floor(a->re[i]) && !a->im;
      for (i = 0; ok && i < oc_numel(c); i++)
        if (fabs(c->re[i] - round(c->re[i])) < 1e-8 * (1 + fabs(c->re[i]))) c->re[i] = round(c->re[i]);
    }
  } else
    oc_set(&r->cell[0], sci_poly_from_roots(a));
  free(var);
  free(flag);
  out[0] = r;
}
SCB(roots) {
  SCI_PRO;
  sci_nargs("roots", nin, 1, 2);
  if (SCI_ISPOLY(in[0])) out[0] = sci_roots_of(in[0]->cell[0]);
  else {
    OV *t = oc_reshape(in[0], 1, oc_numel(in[0])), *u = oc_unique(&t);
    oc_idx i, n = oc_numel(u);
    for (i = 0; i < n / 2; i++) {
      double x = u->re[i];
      u->re[i] = u->re[n - 1 - i];
      u->re[n - 1 - i] = x;
      if (u->im) {
        x = u->im[i];
        u->im[i] = u->im[n - 1 - i];
        u->im[n - 1 - i] = x;
      }
    }
    out[0] = sci_roots_of(u);
    oc_unref(t);
  }
}
SCB(coeff) { /* coeff(p [, k]) */
  OV *p, *r;
  oc_idx i, j, k, d = 0, m;
  SCI_PRO;
  sci_nargs("coeff", nin, 1, 2);
  p = sci_topoly(in[0], "s");
  for (i = 0; i < oc_numel(p); i++)
    if (oc_numel(p->cell[i]) - 1 > d) d = oc_numel(p->cell[i]) - 1;
  m = nin > 1 ? oc_numel(in[1]) : d + 1;
  r = oc_alloc(OC_DOUBLE, p->r, p->c * m);
  for (k = 0; k < m; k++) {
    oc_idx q = nin > 1 ? (oc_idx)in[1]->re[k] : k;
    for (j = 0; j < oc_numel(p); j++) {
      OV *c = p->cell[j];
      if (q < oc_numel(c)) {
        r->re[k * oc_numel(p) + j] = c->re[q];
        if (c->im) {
          if (!r->im) oc_make_complex(r);
          r->im[k * oc_numel(p) + j] = c->im[q];
        }
      }
    }
  }
  oc_unref(p);
  out[0] = r;
}
SCB(degree) {
  OV *r;
  oc_idx i;
  SCI_PRO;
  sci_nargs("degree", nin, 1, 1);
  r = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
  if (SCI_ISPOLY(in[0]))
    for (i = 0; i < oc_numel(r); i++) r->re[i] = (double)sci_pc_deg(in[0]->cell[i]);
  out[0] = r;
}
SCB(varn) {
  SCI_PRO;
  sci_nargs("varn", nin, 1, 2);
  if (nin == 2) {
    char *s = sci_argstr("varn", nin, in, 1);
    out[0] = oc_copy(in[0]);
    snprintf(out[0]->pv, sizeof out[0]->pv, "%.6s", s);
    free(s);
    return;
  }
  if (SCI_ISPOLY(in[0])) out[0] = sci_str(in[0]->pv);
  else if (sci_israt(in[0])) out[0] = sci_str(sci_ratvar(in[0]));
  else out[0] = oc_empty();
}
static OV *sci_horner1(const OV *c, OV *x) { /* c(x), x any value supporting * and + */
  oc_idx i = oc_numel(c) - 1;
  OV *r = c->im ? oc_complex(c->re[i], c->im[i]) : oc_scalar(c->re[i]);
  for (i--; i >= 0; i--) {
    OV *t = sci_binary(OC_OP_EMUL, r, x), *k = c->im ? oc_complex(c->re[i], c->im[i]) : oc_scalar(c->re[i]);
    oc_set(&r, sci_binary(OC_OP_ADD, t, k));
    oc_unref(t);
    oc_unref(k);
  }
  if (oc_numel(c) == 1 && oc_numel(x) != 1 && SCI_NUM(x)) {
    OV *z = sci_boolfill(x->r, x->c, 0);
    z->cls = OC_DOUBLE;
    oc_set(&r, sci_binary(OC_OP_ADD, z, r));
    oc_unref(z);
  }
  return r;
}
static OV *sci_horner(OV *p, OV *x) {
  OV *r = NULL;
  oc_idx i, j;
  if (sci_israt(p)) {
    OV *n = sci_horner(p->cell[1], x), *d = sci_horner(p->cell[2], x);
    r = sci_binary(OC_OP_EDIV, n, d);
    oc_unref(n);
    oc_unref(d);
    return r;
  }
  if (!SCI_ISPOLY(p)) p = sci_topoly(p, "s");
  if (oc_numel(p) == 1) return sci_horner1(p->cell[0], x);
  for (i = 0; i < p->r; i++) {
    OV *row = NULL;
    for (j = 0; j < p->c; j++) {
      OV *e = sci_horner1(p->cell[j * p->r + i], x);
      if (!row) row = e;
      else {
        OV *v[2];
        v[0] = row;
        v[1] = e;
        row = sci_cat(2, 2, v);
      }
    }
    if (!r) r = row;
    else {
      OV *v[2];
      v[0] = r;
      v[1] = row;
      r = sci_cat(1, 2, v);
    }
  }
  return r ? r : oc_empty();
}
SCB(horner) {
  SCI_PRO;
  sci_nargs("horner", nin, 2, 3);
  out[0] = sci_horner(in[0], in[1]);
}
SCB(derivat) {
  OV *p, *r;
  oc_idx i, k;
  SCI_PRO;
  sci_nargs("derivat", nin, 1, 1);
  if (sci_israt(in[0])) { /* (n'd - nd')/d^2 */
    OV *n = in[0]->cell[1], *d = in[0]->cell[2], *dn[1], *dd[1], *a, *b, *c, *e;
    sci_bi_derivat(NULL, 1, &n, 1, dn);
    sci_bi_derivat(NULL, 1, &d, 1, dd);
    a = sci_binary(OC_OP_EMUL, dn[0], d);
    b = sci_binary(OC_OP_EMUL, n, dd[0]);
    c = sci_binary(OC_OP_SUB, a, b);
    e = sci_binary(OC_OP_EMUL, d, d);
    out[0] = sci_rat_binary(OC_OP_EDIV, c, e);
    oc_unref(dn[0]); oc_unref(dd[0]); oc_unref(a); oc_unref(b); oc_unref(c); oc_unref(e);
    return;
  }
  if (!SCI_ISPOLY(in[0])) {
    out[0] = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
    return;
  }
  p = in[0];
  r = sci_pm_new(p->r, p->c, p->pv);
  for (i = 0; i < oc_numel(p); i++) {
    OV *c = p->cell[i], *q;
    oc_idx n = oc_numel(c);
    if (n < 2) {
      oc_set(&r->cell[i], oc_scalar(0));
      continue;
    }
    q = sci_pc_new(n - 1, c->im != NULL);
    for (k = 1; k < n; k++) {
      q->re[k - 1] = (double)k * c->re[k];
      if (c->im) q->im[k - 1] = (double)k * c->im[k];
    }
    oc_set(&r->cell[i], q);
  }
  out[0] = r;
}
static OV *sci_p1(OV *c, const char *var) { /* wrap coefficients; a constant becomes a number */
  OV *p;
  if (sci_pc_deg(c) == 0) return sci_pc_trim(c);
  p = sci_pm_new(1, 1, var);
  oc_set(&p->cell[0], c);
  return p;
}
SCB(pdiv) { /* [r, q] = pdiv(a, b); one output: q */
  OV *a, *b, *q, *r;
  const char *var;
  SCI_PRO;
  sci_nargs("pdiv", nin, 2, 2);
  var = SCI_ISPOLY(in[0]) ? in[0]->pv : (SCI_ISPOLY(in[1]) ? in[1]->pv : "s");
  a = sci_topoly(in[0], var);
  b = sci_topoly(in[1], var);
  sci_pc_div(a->cell[0], b->cell[0], &q, &r);
  if (nout < 2) {
    out[0] = sci_p1(q, var);
    oc_unref(r);
  } else {
    out[0] = sci_p1(r, var);
    out[1] = sci_p1(q, var);
  }
  oc_unref(a);
  oc_unref(b);
}
SCB(simp) {
  OV *n, *d;
  oc_idx i;
  SCI_PRO;
  sci_nargs("simp", nin, 1, 2);
  if (nin == 1 && !sci_israt(in[0])) {
    out[0] = oc_ref(in[0]);
    return;
  }
  n = nin == 2 ? sci_topoly(in[0], "s") : oc_ref(in[0]->cell[1]);
  d = nin == 2 ? sci_topoly(in[1], n->pv) : oc_ref(in[0]->cell[2]);
  n = oc_unique(&n);
  d = oc_unique(&d);
  for (i = 0; i < oc_numel(n) && SCI_ISPOLY(n) && SCI_ISPOLY(d); i++) sci_simp_pair(&n->cell[i], &d->cell[i]);
  if (nin == 2) {
    out[0] = n;
    if (nout > 1) out[1] = d; else oc_unref(d);
  } else
    out[0] = sci_rat_make(n, d, in[0]->cell[3]);
}
SCB(simp_mode) {
  SCI_PRO;
  if (nin == 0) out[0] = oc_logical(sci_simp_on);
  else sci_simp_on = sci_istrue(in[0]);
}
/* syslin(dom, H) or syslin(dom, A, B, C [, D [, x0]]) */
SCB(syslin) {
  OV *dom;
  SCI_PRO;
  sci_nargs("syslin", nin, 2, 6);
  dom = in[0];
  if (SCI_ISSTR(dom)) {
    char *s = sci_sget(dom, 0);
    if (strcmp(s, "c") && strcmp(s, "d")) oc_error("syslin: Wrong value for input argument #1: Must be in the set {\"c\",\"d\"}.");
    free(s);
  }
  if (nin == 2 && (sci_israt(in[1]) || SCI_ISPOLY(in[1]) || SCI_NUM(in[1]))) {
    OV *n, *d, *dt = NULL;
    sci_rat_parts(in[1], sci_ratvar(in[1]) ? sci_ratvar(in[1]) : "s", &n, &d, &dt);
    out[0] = sci_rat_make(n, d, dom);
    return;
  }
  if (nin == 2 && SCI_ISTL(in[1])) {
    out[0] = oc_copy(in[1]);
    oc_set(&out[0]->cell[oc_numel(out[0]) - 1], oc_ref(dom));
    return;
  }
  if (nin == 3) { /* syslin(domain, numerator, denominator) */
    OV *q = sci_binary(OC_OP_EDIV, in[1], in[2]);
    OV *n, *d, *dt = NULL;
    sci_rat_parts(q, sci_ratvar(q) ? sci_ratvar(q) : "s", &n, &d, &dt);
    out[0] = sci_rat_make(n, d, dom);
    oc_unref(q);
    return;
  }
  if (nin < 4) oc_error("syslin: Wrong number of input arguments.");
  {
    OV *h = sci_smat(1, 7), *r = sci_list_new(7);
    static const char *const nm[] = {"lss", "A", "B", "C", "D", "X0", "dt"};
    int i;
    for (i = 0; i < 7; i++) sci_sset(h, i, nm[i]);
    oc_set(&r->cell[0], h);
    for (i = 1; i <= 3; i++) oc_set(&r->cell[i], oc_ref(in[i]));
    if (in[1]->r != in[1]->c || in[2]->r != in[1]->r || in[3]->c != in[1]->c) oc_error("syslin: Wrong size for input arguments: Incompatible sizes.");
    oc_set(&r->cell[4], nin > 4 && oc_numel(in[4]) ? oc_ref(in[4]) : oc_alloc(OC_DOUBLE, in[3]->r, in[2]->c));
    oc_set(&r->cell[5], nin > 5 ? oc_ref(in[5]) : oc_alloc(OC_DOUBLE, in[1]->r, 1));
    oc_set(&r->cell[6], oc_ref(dom));
    r->sk = SK_TLIST;
    out[0] = r;
  }
}
