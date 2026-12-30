/*
 * octrt_ops.c - operators, ranges, concatenation, indexing and assignment.
 * SPDX-License-Identifier: MIT
 */
#include "octrt.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *op_names[] = {"+", "-", "*", "/", "\\", "^", ".*", "./", ".\\", ".^",
                                 "<", "<=", ">", ">=", "==", "!=", "&", "|"};
const char *oc_op_name(int op) { return (op >= 0 && op <= OC_OP_OR) ? op_names[op] : "?"; }

static const char *op_type_desc(const OV *v) {
  static char buf[4][64];
  static int k = 0;
  const char *base;
  int scalar = oc_numel(v) == 1;
  k = (k + 1) & 3;
  switch (v->cls) {
  case OC_DOUBLE: base = v->im ? (scalar ? "complex scalar" : "complex matrix") : (scalar ? "scalar" : "matrix"); break;
  case OC_LOGICAL: base = "bool"; break;
  case OC_CHAR: base = "string"; break;
  case OC_CELL: base = "cell array"; break;
  case OC_STRUCT: base = scalar ? "scalar struct" : "struct"; break;
  case OC_FUNC: base = "function handle"; break;
  default:
    snprintf(buf[k], sizeof(buf[k]), "%s %s", oc_class_name(v->cls), scalar ? "scalar" : "matrix");
    return buf[k];
  }
  snprintf(buf[k], sizeof(buf[k]), "%s", base);
  return buf[k];
}

static OC_NORETURN void op_type_error(int op, const OV *a, const OV *b) {
  oc_error("binary operator '%s' not implemented for '%s' by '%s' operations", oc_op_name(op), op_type_desc(a),
           op_type_desc(b));
}

/* Checked size arithmetic (bug-hunt cross-cutting pattern): dimension
 * products are computed in signed oc_idx arithmetic, so an unchecked
 * product can wrap to a small/negative value and allocate a too-small
 * buffer. Products feeding an allocation go through these helpers. */
static int op_mul_ok(oc_idx a, oc_idx b, oc_idx *out) {
  if (a < 0 || b < 0) return 0;
  if (a != 0 && b > INT64_MAX / a) return 0;
  *out = a * b;
  return 1;
}
static oc_idx op_mul_or_err(oc_idx a, oc_idx b, const char *what) {
  oc_idx r;
  if (!op_mul_ok(a, b, &r)) oc_error("%s: size overflow", what);
  return r;
}
/* Checked double -> oc_idx cast: out-of-range, NaN and infinite values are
 * undefined behaviour when cast directly, so validate first. Only integers
 * in [1, 2^63) pass (indices are 1-based). */
static int op_dbl_to_idx(double d, oc_idx *out) {
  if (d != d || d < 1 || d >= 9.223372036854776e18 || d != floor(d)) return 0;
  *out = (oc_idx)d;
  return 1;
}

/* Result class of arithmetic between a and b. */
static int op_arith_class(int op, const OV *a, const OV *b) {
  int ai = oc_isint_cls(a->cls), bi = oc_isint_cls(b->cls);
  if (ai && bi) {
    if (a->cls != b->cls) op_type_error(op, a, b);
    return a->cls;
  }
  if (ai) return a->cls;
  if (bi) return b->cls;
  if (a->cls == OC_SINGLE || b->cls == OC_SINGLE) return OC_SINGLE;
  return OC_DOUBLE;
}

static int op_is_cmp(int op) { return op >= OC_OP_LT && op <= OC_OP_OR; }

static double op_real(int op, double x, double y) {
  switch (op) {
  case OC_OP_ADD: return x + y;
  case OC_OP_SUB: return x - y;
  case OC_OP_MUL:
  case OC_OP_EMUL: return x * y;
  case OC_OP_DIV:
  case OC_OP_EDIV: return x / y;
  case OC_OP_LDIV:
  case OC_OP_ELDIV: return y / x;
  case OC_OP_POW:
  case OC_OP_EPOW: return pow(x, y);
  case OC_OP_LT: return x < y;
  case OC_OP_LE: return x <= y;
  case OC_OP_GT: return x > y;
  case OC_OP_GE: return x >= y;
  case OC_OP_EQ: return x == y;
  case OC_OP_NE: return x != y;
  case OC_OP_AND: return (x != 0) && (y != 0);
  case OC_OP_OR: return (x != 0) || (y != 0);
  }
  return 0;
}

/* Complex helpers. The formulas give NaN + NaNi for some operands with an infinity in them; like C and C++ (and so
   Octave) the result is then worked out from which parts were infinite. */
static double op_box(double x) { return copysign(isinf(x) ? 1 : 0, x); }
static void op_cmul(double a, double b, double c, double d, double *re, double *im) {
  double ac = a * c, bd = b * d, ad = a * d, bc = b * c;
  *re = ac - bd;
  *im = ad + bc;
  if (*re != *re && *im != *im) {
    int again = 0;
    if (isinf(a) || isinf(b)) {
      a = op_box(a);
      b = op_box(b);
      if (c != c) c = copysign(0, c);
      if (d != d) d = copysign(0, d);
      again = 1;
    }
    if (isinf(c) || isinf(d)) {
      c = op_box(c);
      d = op_box(d);
      if (a != a) a = copysign(0, a);
      if (b != b) b = copysign(0, b);
      again = 1;
    }
    if (!again && (isinf(ac) || isinf(bd) || isinf(ad) || isinf(bc))) {
      if (a != a) a = copysign(0, a);
      if (b != b) b = copysign(0, b);
      if (c != c) c = copysign(0, c);
      if (d != d) d = copysign(0, d);
      again = 1;
    }
    if (again) {
      *re = INFINITY * (a * c - b * d);
      *im = INFINITY * (a * d + b * c);
    }
  }
}
/* the same with every step rounded to single */
static void op_cmulf(double a, double b, double c, double d, double *re, double *im) {
  op_cmul(a, b, c, d, re, im);
  if (isfinite(*re) && isfinite(*im)) {
    *re = (double)(float)(a * c) - (double)(float)(b * d);
    *im = (double)(float)(a * d) + (double)(float)(b * c);
  }
}
static void op_cdiv(double a, double b, double c, double d, double *re, double *im) {
  if (d == 0) {
    *re = a / c;
    *im = b / c;
    return;
  }
  if (fabs(c) >= fabs(d)) {
    double r = d / c, den = c + d * r;
    *re = (a + b * r) / den;
    *im = (b - a * r) / den;
  } else {
    double r = c / d, den = c * r + d;
    *re = (a * r + b) / den;
    *im = (b * r - a) / den;
  }
  if (*re != *re && *im != *im) {
    if ((isinf(a) || isinf(b)) && isfinite(c) && isfinite(d)) {
      a = op_box(a);
      b = op_box(b);
      *re = INFINITY * (a * c + b * d);
      *im = INFINITY * (b * c - a * d);
    } else if ((isinf(c) || isinf(d)) && isfinite(a) && isfinite(b)) {
      c = op_box(c);
      d = op_box(d);
      *re = 0 * (a * c + b * d);
      *im = 0 * (b * c - a * d);
    }
  }
}
/* exp and friends for single: every step is rounded, as in Octave */
static inline double op_rnd(double x, int single) { return single ? (double)(float)x : x; }
/* Complex powers with the steps of the C++ library that Octave uses, so that the last bits agree. ca, cb: the operand
   was a complex array (and not a real one, taken along because another element has a complex result). */
static void op_cpow(double a, double b, int ca, double c, double d, int cb, int single, double *re, double *im) {
  double lr, li, er, ei, m;
  if (!cb && ca && c == floor(c) && fabs(c) <= INT_MAX) { /* a whole exponent multiplies */
    unsigned n = (unsigned)fabs(c);
    double zr = 1, zi = 0;
    if (n & 1) { zr = a; zi = b; }
    while (n >>= 1) {
      double tr, ti;
      (single ? op_cmulf : op_cmul)(a, b, a, b, &tr, &ti);
      a = op_rnd(tr, single);
      b = op_rnd(ti, single);
      if (n & 1) {
        (single ? op_cmulf : op_cmul)(zr, zi, a, b, &tr, &ti);
        zr = op_rnd(tr, single);
        zi = op_rnd(ti, single);
      }
    }
    if (c < 0) op_cdiv(1, 0, zr, zi, re, im);
    else {
      *re = zr;
      *im = zi;
    }
    return;
  }
  if (!cb && b == 0 && a > 0) {
    *re = pow(a, c);
    *im = 0;
    return;
  }
  if (cb && a == 0 && b == 0) {
    *re = c > 0 ? 0 : c < 0 ? INFINITY : NAN;
    *im = c > 0 ? 0 : NAN;
    return;
  }
  if (cb && !ca && a > 0) {
    m = op_rnd(pow(a, c), single);
    ei = op_rnd(d * op_rnd(log(a), single), single);
  } else {
    lr = op_rnd(log(hypot(a, b)), single);
    li = op_rnd(atan2(b, a), single);
    er = op_rnd(cb ? c * lr - d * li : c * lr, single);
    ei = op_rnd(cb ? c * li + d * lr : c * li, single);
    m = op_rnd(exp(er), single);
  }
  *re = m * op_rnd(cos(ei), single);
  *im = m * op_rnd(sin(ei), single);
}
static double op_cabs(double a, double b) { return hypot(a, b); }

static double op_cmp_complex(int op, double a, double b, double c, double d) {
  double ma, mb, pa, pb;
  if (op == OC_OP_EQ) return a == c && b == d;
  if (op == OC_OP_NE) return a != c || b != d;
  if (op == OC_OP_AND) return (a != 0 || b != 0) && (c != 0 || d != 0);
  if (op == OC_OP_OR) return (a != 0 || b != 0) || (c != 0 || d != 0);
  ma = op_cabs(a, b);
  mb = op_cabs(c, d);
  pa = atan2(b, a);
  pb = atan2(d, c);
  /* Octave maps arg = -pi to +pi when ordering complex values */
  if (pa == -3.14159265358979323846) pa = 3.14159265358979323846;
  if (pb == -3.14159265358979323846) pb = 3.14159265358979323846;
  switch (op) {
  case OC_OP_LT: return ma < mb || (ma == mb && pa < pb);
  case OC_OP_LE: return ma < mb || (ma == mb && pa <= pb);
  case OC_OP_GT: return ma > mb || (ma == mb && pa > pb);
  case OC_OP_GE: return ma > mb || (ma == mb && pa >= pb);
  }
  return 0;
}

static OV *op_elementwise2d(int op, OV *a, OV *b) {
  oc_idx R, C, i, j;
  oc_idx ars, acs, brs, bcs;
  int cls, cplx, cmp = op_is_cmp(op);
  OV *res;
  if (a->r == b->r) R = a->r;
  else if (a->r == 1) R = b->r;
  else if (b->r == 1) R = a->r;
  else
    oc_error_id("Octave:nonconformant-args", "operator %s: nonconformant arguments (op1 is %s, op2 is %s)",
                oc_op_name(op), oc_dims_str(a), oc_dims_str(b));
  if (a->c == b->c) C = a->c;
  else if (a->c == 1) C = b->c;
  else if (b->c == 1) C = a->c;
  else
    oc_error_id("Octave:nonconformant-args", "operator %s: nonconformant arguments (op1 is %s, op2 is %s)",
                oc_op_name(op), oc_dims_str(a), oc_dims_str(b));
  ars = a->r == 1 ? 0 : 1;
  acs = a->c == 1 ? 0 : a->r;
  brs = b->r == 1 ? 0 : 1;
  bcs = b->c == 1 ? 0 : b->r;
  cls = cmp ? OC_LOGICAL : op_arith_class(op, a, b);
  cplx = (a->im != NULL) || (b->im != NULL);
  if (!cplx && (op == OC_OP_EPOW || op == OC_OP_POW) && !oc_isint_cls(cls) && !(oc_numel(b) == 1 && b->re[0] == floor(b->re[0]))) {
    /* negative base with non-integer exponent -> complex */
    for (j = 0; j < C && !cplx; j++)
      for (i = 0; i < R; i++) {
        double x = a->re[i * ars + j * acs], y = b->re[i * brs + j * bcs];
        if (x < 0 && y != floor(y)) {
          cplx = 1;
          break;
        }
      }
  }
  if (!cplx) {
    double *ra = a->re, *rb = b->re, *rr;
    res = oc_alloc((oc_class)cls, R, C);
    rr = res->re;
    if (op == OC_OP_EPOW && !oc_isint_cls(cls) && oc_numel(b) == 1 && oc_numel(a) != 1 && (rb[0] == 2 || rb[0] == 3 || rb[0] == -1)) {
      /* Octave multiplies here: faster than pow, and x*x*x is not always pow(x,3) */
      oc_idx n = R * C;
      if (rb[0] == -1) for (i = 0; i < n; i++) rr[i] = 1 / ra[i];
      else if (rb[0] == 2) for (i = 0; i < n; i++) rr[i] = ra[i] * ra[i];
      else if (cls == OC_SINGLE) for (i = 0; i < n; i++) rr[i] = (double)(float)(ra[i] * ra[i]) * ra[i];
      else for (i = 0; i < n; i++) rr[i] = ra[i] * ra[i] * ra[i];
      if (cls == OC_SINGLE) for (i = 0; i < n; i++) rr[i] = (float)rr[i];
      return res;
    }
    if (oc_isint_cls(cls) || cls == OC_SINGLE) {
      for (j = 0; j < C; j++)
        for (i = 0; i < R; i++) rr[i + j * R] = oc_saturate(cls, op_real(op, ra[i * ars + j * acs], rb[i * brs + j * bcs]));
      if (oc_isint_cls(cls) && (op == OC_OP_EDIV || op == OC_OP_DIV)) { /* already rounded by saturate */
      }
    } else if (ars == brs && acs == bcs && ars == 1) {
      oc_idx n = R * C;
      switch (op) {
      case OC_OP_ADD: for (i = 0; i < n; i++) rr[i] = ra[i] + rb[i]; break;
      case OC_OP_SUB: for (i = 0; i < n; i++) rr[i] = ra[i] - rb[i]; break;
      case OC_OP_EMUL: for (i = 0; i < n; i++) rr[i] = ra[i] * rb[i]; break;
      case OC_OP_EDIV: for (i = 0; i < n; i++) rr[i] = ra[i] / rb[i]; break;
      default: for (i = 0; i < n; i++) rr[i] = op_real(op, ra[i], rb[i]); break;
      }
    } else if (oc_numel(b) == 1) {
      double y = rb[0];
      oc_idx n = R * C;
      switch (op) {
      case OC_OP_ADD: for (i = 0; i < n; i++) rr[i] = ra[i] + y; break;
      case OC_OP_SUB: for (i = 0; i < n; i++) rr[i] = ra[i] - y; break;
      case OC_OP_MUL:
      case OC_OP_EMUL: for (i = 0; i < n; i++) rr[i] = ra[i] * y; break;
      case OC_OP_DIV:
      case OC_OP_EDIV: for (i = 0; i < n; i++) rr[i] = ra[i] / y; break;
      default:
        for (j = 0; j < C; j++)
          for (i = 0; i < R; i++) rr[i + j * R] = op_real(op, ra[i * ars + j * acs], y);
        break;
      }
    } else {
      for (j = 0; j < C; j++)
        for (i = 0; i < R; i++) rr[i + j * R] = op_real(op, ra[i * ars + j * acs], rb[i * brs + j * bcs]);
    }
    return res;
  }
  res = cmp ? oc_alloc(OC_LOGICAL, R, C) : oc_alloc_cplx((oc_class)cls, R, C);
  for (j = 0; j < C; j++)
    for (i = 0; i < R; i++) {
      oc_idx ia = i * ars + j * acs, ib = i * brs + j * bcs, ir = i + j * R;
      double x = a->re[ia], xi = a->im ? a->im[ia] : 0, y = b->re[ib], yi = b->im ? b->im[ib] : 0;
      double zr = 0, zi = 0;
      if (cmp) {
        res->re[ir] = op_cmp_complex(op, x, xi, y, yi);
        continue;
      }
      switch (op) {
      case OC_OP_ADD: zr = x + y; zi = !a->im ? yi : !b->im ? xi : xi + yi; break;
      case OC_OP_SUB: zr = x - y; zi = !a->im ? -yi : !b->im ? xi : xi - yi; break;
      case OC_OP_MUL:
      case OC_OP_EMUL: /* a real operand has no imaginary part, not one of zero: 2*(Inf+1i) is Inf+2i */
        if (!a->im) { zr = x * y; zi = x * yi; }
        else if (!b->im) { zr = x * y; zi = xi * y; }
        else (cls == OC_SINGLE ? op_cmulf : op_cmul)(x, xi, y, yi, &zr, &zi);
        break;
      case OC_OP_DIV:
      case OC_OP_EDIV: op_cdiv(x, xi, y, yi, &zr, &zi); break;
      case OC_OP_LDIV:
      case OC_OP_ELDIV: op_cdiv(y, yi, x, xi, &zr, &zi); break;
      case OC_OP_POW:
      case OC_OP_EPOW: op_cpow(x, xi, a->im != NULL, y, yi, b->im != NULL, cls == OC_SINGLE, &zr, &zi); break;
      }
      res->re[ir] = oc_saturate(cls, zr);
      res->im[ir] = oc_saturate(cls, zi);
    }
  if (!cmp) oc_narrow(res);
  return res;
}

/* Replicate x (whose dims broadcast to D) to the full shape D. */
static OV *op_bexpand(const OV *x, int n, const oc_idx *D) {
  oc_idx xd[OC_MAXDIMS], cnt[OC_MAXDIMS], t, tot = 1, Dc = 1;
  OV *r;
  int k;
  oc_get_dims(x, xd);
  for (k = 0; k < n; k++) {
    tot = op_mul_or_err(tot, D[k], "broadcasting");
    cnt[k] = 0;
    if (k) Dc = op_mul_or_err(Dc, D[k], "broadcasting");
  }
  r = x->im ? oc_alloc_cplx((oc_class)x->cls, D[0], Dc) : oc_alloc((oc_class)x->cls, D[0], Dc);
  for (t = 0; t < tot; t++) {
    oc_idx src = 0, s = 1;
    for (k = 0; k < n; k++) {
      if (xd[k] != 1) src += cnt[k] * s;
      s *= xd[k];
    }
    r->re[t] = x->re[src];
    if (x->im) r->im[t] = x->im[src];
    for (k = 0; k < n && ++cnt[k] == D[k]; k++) cnt[k] = 0;
  }
  oc_set_dims(r, n, D);
  return r;
}

/* For library functions with two array operands: when either is N-D, replace
 * *pa and *pb by new references expanded to their common broadcast shape (a
 * scalar stays scalar) and return the number of dims in D; return 0 (nothing
 * changed) when both are 2-D. */
int oc_bcast_nd(const char *fn, OV **pa, OV **pb, oc_idx *D) {
  oc_idx da[OC_MAXDIMS], db[OC_MAXDIMS];
  int na = oc_ndims(*pa), nb = oc_ndims(*pb), n, k, sa = 1, sb = 1;
  OV *a = *pa, *b = *pb;
  if (na <= 2 && nb <= 2) return 0;
  oc_get_dims(a, da);
  oc_get_dims(b, db);
  n = na > nb ? na : nb;
  for (k = 0; k < n; k++) {
    if (da[k] == db[k]) D[k] = da[k];
    else if (da[k] == 1) D[k] = db[k];
    else if (db[k] == 1) D[k] = da[k];
    else oc_error_id("Octave:nonconformant-args", "%s: nonconformant arguments (op1 is %s, op2 is %s)", fn, oc_dims_str(a), oc_dims_str(b));
    if (da[k] != D[k]) sa = 0;
    if (db[k] != D[k]) sb = 0;
  }
  *pa = (sa || oc_numel(a) == 1) ? oc_ref(a) : op_bexpand(a, n, D);
  *pb = (sb || oc_numel(b) == 1) ? oc_ref(b) : op_bexpand(b, n, D);
  /* hand back 2-D views (same data, dims dropped) so 2-D kernels can be reused */
  for (k = 0; k < 2; k++) {
    OV **pp = k ? pb : pa;
    if (oc_ndims(*pp) > 2) {
      oc_idx d2[2];
      OV *t = (*pp)->refc == 1 ? *pp : oc_copy(*pp);
      if (t != *pp) oc_unref(*pp);
      d2[0] = t->r;
      d2[1] = t->c;
      oc_set_dims(t, 2, d2);
      *pp = t;
    }
  }
  return n;
}

/* Elementwise operation with Octave's N-D broadcasting. Arrays of equal shape
 * (or a scalar operand) are handled by the 2-D kernel, which sees N-D arrays
 * as r-by-(product of the other dims); other shapes are expanded first. */
static OV *op_elementwise(int op, OV *a, OV *b) {
  oc_idx da[OC_MAXDIMS], db[OC_MAXDIMS], D[OC_MAXDIMS];
  int na, nb, n, k, sa = 1, sb = 1;
  OV *res, *ea, *eb;
  na = oc_ndims(a);
  nb = oc_ndims(b);
  if (na <= 2 && nb <= 2) return op_elementwise2d(op, a, b);
  oc_get_dims(a, da);
  oc_get_dims(b, db);
  n = na > nb ? na : nb;
  for (k = 0; k < n; k++) {
    if (da[k] == db[k]) D[k] = da[k];
    else if (da[k] == 1) D[k] = db[k];
    else if (db[k] == 1) D[k] = da[k];
    else
      oc_error_id("Octave:nonconformant-args", "operator %s: nonconformant arguments (op1 is %s, op2 is %s)",
                  oc_op_name(op), oc_dims_str(a), oc_dims_str(b));
    if (da[k] != D[k]) sa = 0;
    if (db[k] != D[k]) sb = 0;
  }
  ea = (sa || oc_numel(a) == 1) ? oc_ref(a) : op_bexpand(a, n, D);
  eb = (sb || oc_numel(b) == 1) ? oc_ref(b) : op_bexpand(b, n, D);
  res = op_elementwise2d(op, ea, eb);
  oc_unref(ea);
  oc_unref(eb);
  oc_set_dims(res, n, D);
  return res;
}

OV *oc_binary(int op, OV *a, OV *b) {
  if (a->sp || b->sp) return oc_sp_binary(op, a, b);
  /* fast path: real double scalars */
  if (a->cls == OC_DOUBLE && b->cls == OC_DOUBLE && a->r == 1 && a->c == 1 && b->r == 1 && b->c == 1 && !a->im &&
      !b->im) {
    double x = a->re[0], y = b->re[0];
    switch (op) {
    case OC_OP_ADD: return oc_scalar(x + y);
    case OC_OP_SUB: return oc_scalar(x - y);
    case OC_OP_MUL:
    case OC_OP_EMUL: return oc_scalar(x * y);
    case OC_OP_DIV:
    case OC_OP_EDIV: return oc_scalar(x / y);
    case OC_OP_LDIV:
    case OC_OP_ELDIV: return oc_scalar(y / x);
    case OC_OP_POW:
    case OC_OP_EPOW:
      if (x < 0 && y != floor(y)) break;
      return oc_scalar(pow(x, y));
    case OC_OP_LT: return oc_logical(x < y);
    case OC_OP_LE: return oc_logical(x <= y);
    case OC_OP_GT: return oc_logical(x > y);
    case OC_OP_GE: return oc_logical(x >= y);
    case OC_OP_EQ: return oc_logical(x == y);
    case OC_OP_NE: return oc_logical(x != y);
    case OC_OP_AND:
    case OC_OP_OR:
      if (x != x || y != y) oc_error("invalid conversion from NaN to logical");
      return oc_logical(op == OC_OP_AND ? x != 0 && y != 0 : x != 0 || y != 0);
    }
  }
  if (a->cls > OC_UINT64 || b->cls > OC_UINT64) {
    if (a->cls == OC_OBJECT || b->cls == OC_OBJECT) return oc_obj_binary(op, a, b);
    if ((op == OC_OP_EQ || op == OC_OP_NE) && a->cls == OC_CELL && b->cls == OC_CELL) op_type_error(op, a, b);
    op_type_error(op, a, b);
  }
  if ((op == OC_OP_AND || op == OC_OP_OR) && (oc_numel(a) != 1 || oc_numel(b) != 1 || (!oc_isint_cls(a->cls) && !oc_isint_cls(b->cls)))) {
    const OV *v = a;
    int both = oc_numel(a) != 1 || oc_numel(b) != 1; /* Octave looks only at the real parts of two scalars */
    for (;; v = b) {
      oc_idx k, n = oc_numel(v);
      for (k = 0; k < n; k++)
        if (v->re[k] != v->re[k] || (both && v->im && v->im[k] != v->im[k])) oc_error("invalid conversion from NaN to logical");
      if (v == b) break;
    }
  }
  if (oc_mixed_floats(a, b) && op != OC_OP_AND && op != OC_OP_OR) {
    OV *x = oc_like_single(a, b), *y = oc_like_single(b, a), *r = oc_binary(op, x, y);
    oc_unref(x);
    oc_unref(y);
    return r;
  }
  switch (op) {
  case OC_OP_MUL:
    if (oc_numel(a) == 1 || oc_numel(b) == 1) return op_elementwise(OC_OP_EMUL, a, b);
    return oc_matmul(a, b);
  case OC_OP_DIV:
    if (oc_numel(b) == 1) return op_elementwise(OC_OP_EDIV, a, b);
    return oc_mrdivide(a, b);
  case OC_OP_LDIV:
    if (oc_numel(a) == 1) return op_elementwise(OC_OP_ELDIV, a, b);
    return oc_mldivide(a, b);
  case OC_OP_POW:
    if (oc_numel(a) == 1 && oc_numel(b) == 1) return op_elementwise(OC_OP_EPOW, a, b);
    return oc_mpower(a, b);
  }
  return op_elementwise(op, a, b);
}

OV *oc_unary(int op, OV *a) {
  oc_idx n = oc_numel(a), i;
  OV *r;
  if (a->cls == OC_OBJECT) return oc_obj_unary(op, a);
  if (a->sp) return oc_sp_unary(op, a);
  if (op == OC_OP_TRANSPOSE || op == OC_OP_CTRANSPOSE) {
    if (a->cls == OC_FUNC) oc_error("transpose not defined for function handle");
    r = oc_transpose(a, op == OC_OP_CTRANSPOSE);
    if (r->im && r->refc == 1) oc_narrow(r);
    return r;
  }
  if (a->cls > OC_UINT64) {
    oc_error("unary operator '%s' not implemented for '%s' operations",
             op == OC_OP_NEG ? "-" : (op == OC_OP_NOT ? "!" : "+"), op_type_desc(a));
  }
  if (op == OC_OP_NOT) {
    r = oc_alloc(OC_LOGICAL, a->r, a->c);
    oc_copy_dims(r, a);
    {
      const double *p = a->re, *q = a->im;
      int nans = 0;
      if (a->cls == OC_DOUBLE || a->cls == OC_SINGLE)
        for (i = 0; i < n; i++) nans |= p[i] != p[i];
      if (nans) {
        oc_unref(r);
        oc_error("invalid conversion from NaN to logical");
      }
      if (q) for (i = 0; i < n; i++) r->re[i] = p[i] == 0 && q[i] == 0;
      else for (i = 0; i < n; i++) r->re[i] = p[i] == 0;
    }
    return r;
  }
  {
    int cls = (a->cls == OC_CHAR || a->cls == OC_LOGICAL) ? OC_DOUBLE : a->cls;
    if (op == OC_OP_UPLUS) {
      if (cls == a->cls) return oc_ref(a);
      r = oc_convert(a, cls);
      return r;
    }
    if (n == 1 && cls == OC_DOUBLE && !a->im) return oc_scalar(-a->re[0]);
    r = a->im ? oc_alloc_cplx((oc_class)cls, a->r, a->c) : oc_alloc((oc_class)cls, a->r, a->c);
    oc_copy_dims(r, a);
    for (i = 0; i < n; i++) {
      r->re[i] = oc_saturate(cls, -a->re[i]);
      if (a->im) r->im[i] = -a->im[i];
    }
    if (a->im) oc_narrow(r);
    return r;
  }
}

static oc_idx op_range_count(double base, double inc, double limit, double eps) {
  double q, f;
  oc_idx n;
  if (base != base || inc != inc || limit != limit) return -1;
  if (inc == 0 || (inc > 0 && limit < base) || (inc < 0 && limit > base)) return 0;
  q = (limit - base) / inc;
  if (isinf(q)) oc_error("range with infinite number of elements cannot be stored");
  f = floor(q + fabs(q) * 4 * eps + 4 * eps);
  if (f >= 9.223372036854776e18) oc_error("range with too many elements cannot be stored");
  n = (oc_idx)f + 1;
  if (n < 0) oc_error("range with too many elements cannot be stored");
  return n;
}

oc_idx oc_range_count(double base, double inc, double limit) { return op_range_count(base, inc, limit, DBL_EPSILON); }

OV *oc_range(OV *basev, OV *incv, OV *limitv) {
  double base, inc = 1, limit;
  oc_idx n, k;
  OV *r;
  int cls = OC_DOUBLE, nonint = 0;
  if (basev->cls > OC_UINT64 || limitv->cls > OC_UINT64 || (incv && incv->cls > OC_UINT64))
    oc_error("invalid types found in range");
  if (basev->cls == OC_LOGICAL || limitv->cls == OC_LOGICAL || (incv && incv->cls == OC_LOGICAL))
    oc_error("invalid types found in range expression");
  if (oc_numel(basev) == 0 || oc_numel(limitv) == 0 || (incv && oc_numel(incv) == 0)) return oc_alloc(OC_DOUBLE, 1, 0);
  base = basev->re[0];
  limit = limitv->re[0];
  if (incv) inc = incv->re[0];
  if (basev->cls == OC_CHAR && limitv->cls == OC_CHAR) cls = OC_CHAR; /* 'a':'z' */
  else if (oc_isint_cls(basev->cls)) cls = basev->cls;
  else if (oc_isint_cls(limitv->cls)) cls = limitv->cls;
  else if (incv && oc_isint_cls(incv->cls)) cls = incv->cls;
  else if (basev->cls == OC_SINGLE || limitv->cls == OC_SINGLE || (incv && incv->cls == OC_SINGLE)) cls = OC_SINGLE;
  if (cls == OC_SINGLE) {
    base = (float)base;
    inc = (float)inc;
    limit = (float)limit;
  }
  n = op_range_count(base, inc, limit, cls == OC_SINGLE ? FLT_EPSILON : DBL_EPSILON);
  if (n < 0) {
    r = oc_alloc(OC_DOUBLE, 1, 1);
    r->re[0] = NAN;
    return r;
  }
  r = oc_alloc((oc_class)cls, 1, n);
  for (k = 0; k < n; k++) {
    double x = base + (cls == OC_SINGLE ? (float)((double)k * inc) : (double)k * inc);
    if (cls == OC_SINGLE) x = (float)x;
    if ((inc > 0 && x > limit) || (inc < 0 && x < limit)) x = limit;
    r->re[k] = cls == OC_DOUBLE ? x : oc_saturate(cls, x);
    if (r->re[k] != floor(r->re[k])) nonint = 1;
  }
  if (nonint && n > 1) r->magic = 2;
  else if (n > 1 && cls == OC_DOUBLE) r->magic = OC_RANGE_MAGIC;
  return r;
}

/* The range of an index expression x(a:b), x(a:s:b). When it is a plain list of whole numbers only its
   start and step are stored (magic 4, in re[0] and re[1]; r and c are the full size). The compiler
   uses this for arguments of oc_index and oc_index_named alone; oc_index_args expands it whenever
   the indexed value is something other than an array. */
OV *oc_range_ix(OV *basev, OV *incv, OV *limitv) {
  double base, inc = 1, limit;
  oc_idx n;
  OV *r;
  if (basev->cls != OC_DOUBLE || limitv->cls != OC_DOUBLE || oc_numel(basev) != 1 || oc_numel(limitv) != 1 || basev->sp ||
      limitv->sp || (incv && (incv->cls != OC_DOUBLE || oc_numel(incv) != 1 || incv->sp)))
    return oc_range(basev, incv, limitv);
  base = basev->re[0];
  limit = limitv->re[0];
  if (incv) inc = incv->re[0];
  if (!(fabs(base) < 4503599627370496.0 && fabs(limit) < 4503599627370496.0 && fabs(inc) < 4503599627370496.0) ||
      base != floor(base) || inc != floor(inc) || (n = oc_range_count(base, inc, limit)) < 2)
    return oc_range(basev, incv, limitv);
  r = oc_alloc(OC_DOUBLE, 1, 1);
  r->c = n;
  r->magic = 4;
  r->re[0] = base;
  r->re[1] = inc;
  return r;
}
void oc_index_args(const OV *x, int n, OV **idx) {
  int i;
  oc_idx k, m;
  if (x->cls <= OC_STRUCT && !x->sp) return;
  for (i = 0; i < n; i++)
    if (idx[i]->magic == 4) {
      double base = idx[i]->re[0], inc = idx[i]->re[1], *p;
      m = idx[i]->c;
      p = (double *)oc_malloc(sizeof(double) * (size_t)m);
      for (k = 0; k < m; k++) p[k] = base + (double)k * inc;
      idx[i]->re = p;
      idx[i]->cap = m;
      idx[i]->magic = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Concatenation                                                       */
/* ------------------------------------------------------------------ */
/* [x]: a range or diagonal matrix in brackets becomes a plain matrix (consumes v) */
OV *oc_plain_matrix(OV *v) {
  if (v->magic != 2 && v->magic != 3 && v->magic != OC_RANGE_MAGIC) return v;
  oc_unique(&v);
  v->magic = 0;
  return v;
}
static int op_concat_class(int n, OV **v, int *cplx) {
  int i, cls = -1, any_char = 0, any_single = 0, any_double = 0, all_logical = 1, any_int = -1, any = 0;
  int any_cell = 0, any_struct = 0, any_func = 0;
  *cplx = 0;
  for (i = 0; i < n; i++) {
    OV *x = v[i];
    if (x->cls == OC_CELL) any_cell = 1;
    else if (x->cls == OC_STRUCT) any_struct = 1;
    else if (x->cls == OC_FUNC) any_func = 1;
    else {
      if (x->cls == OC_DOUBLE && oc_numel(x) == 0 && x->r == 0 && x->c == 0) continue;
      any = 1;
      if (oc_isint_cls(x->cls) && any_int < 0) any_int = x->cls;
      if (x->cls == OC_CHAR) any_char = 1;
      if (x->cls == OC_SINGLE) any_single = 1;
      if (x->cls == OC_DOUBLE) any_double = 1;
      if (x->cls != OC_LOGICAL) all_logical = 0;
      if (x->im) *cplx = 1;
    }
  }
  if (any_func) oc_error("concatenation of function handles is not allowed; use a cell array");
  if (any_cell) {
    for (i = 0; i < n; i++)
      if (v[i]->cls != OC_CELL && !(v[i]->cls <= OC_UINT64 && oc_numel(v[i]) == 0))
        oc_error("concatenation operator not implemented for 'cell' by '%s' operations", op_type_desc(v[i]));
    return OC_CELL;
  }
  if (any_struct) {
    for (i = 0; i < n; i++)
      if (v[i]->cls != OC_STRUCT && !(v[i]->cls <= OC_UINT64 && oc_numel(v[i]) == 0))
        oc_error("concatenation operator not implemented for 'struct' by '%s' operations", op_type_desc(v[i]));
    return OC_STRUCT;
  }
  if (!any) {
    /* all were [] : keep class of first non-double if any */
    for (i = 0; i < n; i++)
      if (v[i]->cls != OC_DOUBLE) return v[i]->cls;
    return OC_DOUBLE;
  }
  /* Octave promotion: char > integer > single > double > logical
   * ([1 'a'] is char in Octave, unlike MATLAB) */
  if (any_char) cls = OC_CHAR;
  else if (any_int >= 0) cls = any_int;
  else if (any_single) cls = OC_SINGLE;
  else if (any_double) cls = OC_DOUBLE;
  else if (all_logical) cls = OC_LOGICAL;
  else cls = OC_DOUBLE;
  if (cls == OC_CHAR) *cplx = 0;
  return cls;
}

static int op_skip(const OV *x) { return x->r == 0 && x->c == 0 && x->cls != OC_STRUCT; }

static OV *op_struct_concat(int n, OV **v, int horiz) {
  /* struct arrays: all must share the same field names */
  int i, f, first = -1, firstf = -1;
  oc_idx R = 0, C = 0, off = 0, e;
  OV *res;
  for (i = 0; i < n; i++) {
    if (v[i]->cls != OC_STRUCT) continue;
    if (firstf < 0) firstf = i;
    if (oc_numel(v[i]) == 0) continue;
    if (first < 0) {
      first = i;
      R = v[i]->r;
      C = v[i]->c;
    } else if (horiz) {
      if (v[i]->r != R) oc_error("horizontal dimensions mismatch (%s vs %s)", oc_dims_str(v[first]), oc_dims_str(v[i]));
      C += v[i]->c;
    } else {
      if (v[i]->c != C) oc_error("vertical dimensions mismatch (%s vs %s)", oc_dims_str(v[first]), oc_dims_str(v[i]));
      R += v[i]->r;
    }
  }
  if (first < 0) {
    /* all operands empty: Octave drops the field names entirely */
    (void)firstf;
    return oc_struct_new(0, 0);
  }
  res = oc_struct_new(R, C);
  for (f = 0; f < v[first]->nf; f++) oc_struct_addfield(res, v[first]->fn[f]);
  for (i = 0; i < n; i++) {
    OV *x = v[i];
    oc_idx xn;
    if (x->cls != OC_STRUCT || oc_numel(x) == 0) continue;
    if (x->nf != res->nf) oc_error("concatenation of structs requires same field names");
    xn = oc_numel(x);
    for (f = 0; f < res->nf; f++) {
      int xf = oc_struct_findfield(x, res->fn[f]);
      if (xf < 0) oc_error("concatenation of structs requires same field names");
      if (horiz) {
        for (e = 0; e < xn; e++) oc_set(&res->sv[f * R * C + off + e], oc_ref(x->sv[xf * xn + e]));
      } else {
        oc_idx rr, cc;
        for (cc = 0; cc < x->c; cc++)
          for (rr = 0; rr < x->r; rr++)
            oc_set(&res->sv[f * R * C + (off + rr) + cc * R], oc_ref(x->sv[xf * xn + rr + cc * x->r]));
      }
    }
    off += horiz ? xn : x->r;
  }
  return res;
}

/* joined strings count as double-quoted only when every part is */
static uint8_t op_all_dq(int n, OV **v) {
  int k;
  for (k = 0; k < n; k++)
    if (v[k]->cls != OC_CHAR || !v[k]->dq) return 0;
  return 1;
}
OV *oc_horzcat(int n, OV **v) {
  { int k; for (k = 0; k < n; k++) if (v[k]->cls == OC_OBJECT && oc_obj_has_method(v[k], "horzcat")) return oc_obj_cat("horzcat", n, v); }
  { int k; for (k = 0; k < n; k++) if (v[k]->sp) return oc_sp_cat(2, n, v); }
  int i, cls, cplx, first = -1;
  oc_idx R = 0, C = 0, off;
  OV *res;
  if (n == 0) return oc_empty();
  if (n == 1) return oc_ref(v[0]);
  for (i = 0; i < n; i++)
    if (oc_ndims(v[i]) > 2) return oc_cat_nd(2, n, v);
  cls = op_concat_class(n, v, &cplx);
  if (cls == OC_STRUCT) return op_struct_concat(n, v, 1);
  for (i = 0; i < n; i++) {
    if (op_skip(v[i])) continue;
    if (first < 0) {
      first = i;
      R = v[i]->r;
      C = v[i]->c;
    } else {
      if (v[i]->r != R) {
        if (oc_numel(v[i]) == 0 && v[i]->c == 0) continue;
        oc_error("horizontal dimensions mismatch (%s vs %s)", oc_dims_str(v[first]), oc_dims_str(v[i]));
      }
      C += v[i]->c;
    }
  }
  if (first < 0) {
    if (cls == OC_CELL) return oc_cell_new(0, 0);
    res = oc_alloc((oc_class)cls, 0, 0);
    return res;
  }
  if (cls == OC_CELL) {
    res = oc_cell_new(R, C);
    off = 0;
    for (i = 0; i < n; i++) {
      oc_idx k, xn;
      if (op_skip(v[i]) || v[i]->cls != OC_CELL || v[i]->r != R) continue;
      xn = oc_numel(v[i]);
      for (k = 0; k < xn; k++) oc_set(&res->cell[off + k], oc_ref(v[i]->cell[k]));
      off += xn;
    }
    return res;
  }
  res = cplx ? oc_alloc_cplx((oc_class)cls, R, C) : oc_alloc((oc_class)cls, R, C);
  off = 0;
  for (i = 0; i < n; i++) {
    OV *x = v[i];
    oc_idx k, xn;
    if (op_skip(x) || x->r != R) continue;
    xn = oc_numel(x);
    if (x->cls == cls && !oc_isint_cls(cls)) memcpy(res->re + off, x->re, sizeof(double) * (size_t)xn);
    else
      for (k = 0; k < xn; k++) res->re[off + k] = oc_saturate(cls, x->re[k]);
    if (cplx && x->im) memcpy(res->im + off, x->im, sizeof(double) * (size_t)xn);
    off += xn;
  }
  res->dq = op_all_dq(n, v);
  if (cplx) oc_narrow(res);
  return res;
}

OV *oc_vertcat(int n, OV **v) {
  { int k; for (k = 0; k < n; k++) if (v[k]->cls == OC_OBJECT && oc_obj_has_method(v[k], "vertcat")) return oc_obj_cat("vertcat", n, v); }
  { int k; for (k = 0; k < n; k++) if (v[k]->sp) return oc_sp_cat(1, n, v); }
  int i, cls, cplx, first = -1;
  oc_idx R = 0, C = 0, roff;
  OV *res;
  if (n == 0) return oc_empty();
  if (n == 1) return oc_ref(v[0]);
  for (i = 0; i < n; i++)
    if (oc_ndims(v[i]) > 2) return oc_cat_nd(1, n, v);
  cls = op_concat_class(n, v, &cplx);
  if (cls == OC_STRUCT) return op_struct_concat(n, v, 0);
  for (i = 0; i < n; i++) {
    if (op_skip(v[i])) continue;
    if (first < 0) {
      first = i;
      R = v[i]->r;
      C = v[i]->c;
    } else {
      if (v[i]->c != C) {
        if (oc_numel(v[i]) == 0 && v[i]->r == 0) continue;
        if (cls == OC_CHAR) oc_error("vertical dimensions mismatch (%s vs %s)", oc_dims_str(v[first]), oc_dims_str(v[i]));
        oc_error("vertical dimensions mismatch (%s vs %s)", oc_dims_str(v[first]), oc_dims_str(v[i]));
      }
      R += v[i]->r;
    }
  }
  if (first < 0) {
    if (cls == OC_CELL) return oc_cell_new(0, 0);
    return oc_alloc((oc_class)cls, 0, 0);
  }
  if (cls == OC_CELL) {
    res = oc_cell_new(R, C);
    roff = 0;
    for (i = 0; i < n; i++) {
      OV *x = v[i];
      oc_idx rr, cc;
      if (op_skip(x) || x->cls != OC_CELL || x->c != C) continue;
      for (cc = 0; cc < C; cc++)
        for (rr = 0; rr < x->r; rr++) oc_set(&res->cell[(roff + rr) + cc * R], oc_ref(x->cell[rr + cc * x->r]));
      roff += x->r;
    }
    return res;
  }
  res = cplx ? oc_alloc_cplx((oc_class)cls, R, C) : oc_alloc((oc_class)cls, R, C);
  roff = 0;
  for (i = 0; i < n; i++) {
    OV *x = v[i];
    oc_idx rr, cc;
    if (op_skip(x) || x->c != C) continue;
    for (cc = 0; cc < C; cc++)
      for (rr = 0; rr < x->r; rr++) {
        res->re[(roff + rr) + cc * R] = oc_saturate(cls, x->re[rr + cc * x->r]);
        if (cplx && x->im) res->im[(roff + rr) + cc * R] = x->im[rr + cc * x->r];
      }
    roff += x->r;
  }
  res->dq = op_all_dq(n, v);
  if (cplx) oc_narrow(res);
  return res;
}

/* Whether [x, ...] (or [x; ...]) can be made by adding to x: same plain class, matching sizes, x used nowhere else */
static int op_can_append(const OV *x, int n, OV **v, int vert) {
  int k;
  if (x->refc != 2 || x->sp || x->im || oc_ndims(x) > 2 || (x->cls > OC_UINT64 && x->cls != OC_CELL)) return 0;
  if (oc_numel(x) == 0 || (vert ? x->c != 1 : 0)) return 0;
  for (k = 1; k < n; k++)
    if (v[k]->cls != x->cls || v[k] == x || v[k]->sp || v[k]->im || v[k]->magic == 1 || oc_ndims(v[k]) > 2 || oc_numel(v[k]) == 0 ||
        (vert ? v[k]->c != 1 : v[k]->r != x->r))
      return 0;
  return 1;
}
void oc_append(OV **slot, int n, OV **v, int vert) {
  OV *x = v[0];
  int k;
  if (x == *slot && op_can_append(x, n, v, vert)) {
    oc_idx old = oc_numel(x), tot = old;
    uint8_t dq = op_all_dq(n, v);
    for (k = 1; k < n; k++) tot += oc_numel(v[k]);
    oc_ensure_cap(x, tot);
    for (k = 1; k < n; k++) {
      oc_idx m = oc_numel(v[k]), i;
      if (x->cls == OC_CELL)
        for (i = 0; i < m; i++) x->cell[old + i] = oc_ref(v[k]->cell[i]);
      else memcpy(x->re + old, v[k]->re, sizeof(double) * (size_t)m);
      old += m;
    }
    if (vert) x->r = tot;
    else x->c = tot / x->r;
    x->dq = dq;
    x->magic = 0;
  } else
    oc_set(slot, vert ? oc_vertcat(n, v) : oc_horzcat(n, v));
  for (k = 0; k < n; k++) oc_unref(v[k]);
}

/* ------------------------------------------------------------------ */
/* Index lists                                                         */
/* ------------------------------------------------------------------ */
typedef struct {
  oc_idx *p;     /* 0-based positions, or NULL: lo, lo + step, ... (a colon is 0, 1, ...) */
  oc_idx lo, step;
  oc_idx n;      /* count */
  int colon;
  int logical;
  oc_idx r, c;   /* shape of the index expression */
  oc_idx maxp;   /* max position + 1 */
  oc_idx sbuf;   /* storage for single index */
} op_ix;

static int op_is_colon(const OV *v) { return v->magic == 1 || (v->cls == OC_CHAR && oc_numel(v) == 1 && v->re[0] == ':'); }

/* Name of the variable being indexed (for Octave-style error messages). */
static const char *op_ixname = NULL;
static const OV *op_ixval = NULL;

static void op_pos_str(char *buf, size_t bs, const char *val, int pos, int npos) {
  size_t m = 0;
  int k;
  if (npos <= 1) {
    snprintf(buf, bs, "(%s)", val);
    return;
  }
  m += (size_t)snprintf(buf + m, bs - m, "(");
  for (k = 0; k < npos && m < bs; k++)
    m += (size_t)snprintf(buf + m, bs - m, "%s%s", k ? "," : "", k == pos ? val : "_");
  if (m < bs) snprintf(buf + m, bs - m, ")");
}
static OC_NORETURN void op_oob(oc_idx val, int pos, int npos, oc_idx extent) {
  char v[48], p[64];
  snprintf(v, sizeof(v), "%lld", (long long)val);
  op_pos_str(p, sizeof(p), v, pos, npos);
  if (op_ixval)
    oc_error_id("Octave:index-out-of-bounds", "%s%s: out of bound %lld (dimensions are %s)",
                op_ixname ? op_ixname : "index ", p, (long long)extent, oc_dims_str(op_ixval));
  oc_error_id("Octave:index-out-of-bounds", "%s%s: out of bound; value %lld out of bound %lld",
              op_ixname ? op_ixname : "index ", p, (long long)val, (long long)extent);
}
static OC_NORETURN void op_badidx(double val, int pos, int npos) {
  char v[48], p[64];
  snprintf(v, sizeof(v), "%.15g", val);
  op_pos_str(p, sizeof(p), v, pos, npos);
  oc_error_id("Octave:invalid-index", "%s%s: subscripts must be either integers 1 to (2^63)-1 or logicals",
              op_ixname ? op_ixname : "index ", p);
}

static void op_ix_free(op_ix *ix) {
  if (ix->p && ix->p != &ix->sbuf) free(ix->p);
}

/* Build an index list for one subscript position. `extent` is the size of
 * the dimension (or numel for linear indexing). When `grow` is 0, indices
 * beyond extent are errors. */
static void op_ix_make(const OV *v, oc_idx extent, op_ix *ix, int pos, int npos, int grow) {
  oc_idx k, n;
  memset(ix, 0, sizeof(*ix));
  ix->step = 1;
  if (op_is_colon(v)) {
    ix->colon = 1;
    ix->n = extent;
    ix->r = extent;
    ix->c = 1;
    ix->maxp = extent;
    return;
  }
  if (v->cls == OC_LOGICAL) {
    oc_idx cnt = 0, nn = oc_numel(v);
    for (k = 0; k < nn; k++)
      if (v->re[k] != 0) cnt++;
    ix->logical = 1;
    ix->p = cnt <= 1 ? &ix->sbuf : (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)cnt);
    ix->n = 0;
    for (k = 0; k < nn; k++)
      if (v->re[k] != 0) {
        ix->p[ix->n++] = k;
        ix->maxp = k + 1;
      }
    if (!grow && ix->maxp > extent) {
      op_ix_free(ix);
      op_oob(ix->maxp, pos, npos, extent);
    }
    if (v->r == 1) {
      ix->r = 1;
      ix->c = ix->n;
    } else {
      ix->r = ix->n;
      ix->c = 1;
    }
    return;
  }
  if (v->cls > OC_UINT64) oc_error("subscript indices must be either positive integers or logicals");
  n = oc_numel(v);
  if (v->magic == 4) {
    double a = v->re[0], b = a + (double)(n - 1) * v->re[1];
    if (a < 1 || b < 1) op_badidx(a < b ? a : b, pos, npos);
    ix->lo = (oc_idx)a - 1;
    ix->step = (oc_idx)v->re[1];
    ix->n = n;
    ix->r = 1;
    ix->c = n;
    ix->maxp = (oc_idx)(a > b ? a : b);
    if (!grow && ix->maxp > extent) op_oob(ix->maxp, pos, npos, extent);
    return;
  }
  ix->p = n <= 1 ? &ix->sbuf : (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
  ix->n = n;
  ix->r = v->r;
  ix->c = v->c;
  for (k = 0; k < n; k++) {
    double d = v->re[k];
    oc_idx q;
    if (d != floor(d) || d < 1) {
      op_ix_free(ix);
      op_badidx(d, pos, npos);
    }
    if (!op_dbl_to_idx(d, &q)) {
      op_ix_free(ix);
      op_badidx(d, pos, npos);
    }
    ix->p[k] = q - 1;
    if (q > ix->maxp) ix->maxp = q;
  }
  if (!grow && ix->maxp > extent) { /* Octave names the largest one */
    op_ix_free(ix);
    op_oob(ix->maxp, pos, npos, extent);
  }
}

static oc_idx op_ixat(const op_ix *ix, oc_idx k) { return ix->p ? ix->p[k] : ix->lo + k * ix->step; }
/* do the positions follow one another? */
static int op_ix_block(const op_ix *ix) { return !ix->p && ix->step == 1; }

/* Copy element `src` of x into element `dst` of res (same class family). */
static void op_copy_elem(OV *res, oc_idx dst, const OV *x, oc_idx src) {
  if (x->cls <= OC_UINT64) {
    res->re[dst] = x->re[src];
    if (res->im) res->im[dst] = x->im ? x->im[src] : 0;
  } else if (x->cls == OC_CELL) {
    oc_set(&res->cell[dst], oc_ref(x->cell[src]));
  } else if (x->cls == OC_STRUCT) {
    int f;
    oc_idx xn = oc_numel(x), rn = oc_numel(res);
    for (f = 0; f < x->nf; f++) oc_set(&res->sv[f * rn + dst], oc_ref(x->sv[f * xn + src]));
  }
}

static OV *op_alloc_like(const OV *x, oc_idx r, oc_idx c) {
  OV *res;
  if (x->cls == OC_CELL) return oc_cell_new(r, c);
  if (x->cls == OC_STRUCT) {
    int f;
    res = oc_struct_new(r, c);
    for (f = 0; f < x->nf; f++) oc_struct_addfield(res, x->fn[f]);
    return res;
  }
  res = x->im ? oc_alloc_cplx((oc_class)x->cls, r, c) : oc_alloc((oc_class)x->cls, r, c);
  res->dq = x->dq;
  return res;
}

/* ------------------------------------------------------------------ N-D indexing
 * With n subscripts an array of dims d is indexed as an n-D array whose last
 * extent is the product of the remaining dims (Octave's rule); missing dims are 1. */
static void op_eff_dims(const OV *x, int n, oc_idx *E) {
  oc_idx d[OC_MAXDIMS];
  int nd = oc_get_dims(x, d), k, m;
  for (k = 0; k < n; k++) {
    if (k < n - 1) E[k] = k < OC_MAXDIMS ? d[k] : 1;
    else {
      E[k] = 1;
      for (m = k; m < nd; m++) E[k] *= d[m];
    }
  }
}

static OV *op_index_nd(OV *x, int n, OV **idx) {
  oc_idx E[OC_MAXDIMS], rd[OC_MAXDIMS], cnt[OC_MAXDIMS], stride[OC_MAXDIMS], total = 1, t;
  op_ix ix[OC_MAXDIMS];
  OV *res;
  int k;
  if (n > OC_MAXDIMS) oc_error("index: too many subscripts");
  op_eff_dims(x, n, E);
  for (k = 0; k < n; k++) {
    op_ix_make(idx[k], E[k], &ix[k], k, n, 0);
    rd[k] = ix[k].n;
    total = op_mul_or_err(total, rd[k], "indexing");
    stride[k] = k ? stride[k - 1] * E[k - 1] : 1;
    cnt[k] = 0;
  }
  res = op_alloc_like(x, rd[0], total / (rd[0] ? rd[0] : 1));
  if (!rd[0]) {
    oc_idx c = 1;
    for (k = 1; k < n; k++) c *= rd[k];
    oc_unref(res);
    res = op_alloc_like(x, 0, c);
  }
  for (t = 0; t < total; t++) {
    oc_idx src = 0;
    for (k = 0; k < n; k++) src += op_ixat(&ix[k], cnt[k]) * stride[k];
    op_copy_elem(res, t, x, src);
    for (k = 0; k < n && ++cnt[k] == rd[k]; k++) cnt[k] = 0;
  }
  for (k = 0; k < n; k++) op_ix_free(&ix[k]);
  oc_set_dims(res, n, rd);
  if (res->im) oc_narrow(res);
  return res;
}

/* Give a (unique) value new dims D (n entries), keeping element (i0,i1,...) at
 * the same subscripts; old dims are E (n entries, same meaning). */
static OV *op_regrid(OV *v, int n, const oc_idx *E, const oc_idx *D) {
  oc_idx on = 1, cnt[OC_MAXDIMS], t, Dc = 1;
  OV *nv;
  int k;
  for (k = 0; k < n; k++) {
    on = op_mul_or_err(on, E[k], "indexed assignment");
    cnt[k] = 0;
    if (k) Dc = op_mul_or_err(Dc, D[k], "indexed assignment");
  }
  nv = op_alloc_like(v, D[0], Dc);
  if (v->im && !nv->im) oc_make_complex(nv);
  for (t = 0; t < on; t++) {
    oc_idx dst = 0, s = 1;
    for (k = 0; k < n; k++) {
      dst += cnt[k] * s;
      s *= D[k];
    }
    op_copy_elem(nv, dst, v, t);
    for (k = 0; k < n && ++cnt[k] == E[k]; k++) cnt[k] = 0;
  }
  oc_set_dims(nv, n, D);
  return nv;
}

/* Prepare N-D indexed assignment: compute index lists against base (growing
 * it as needed). rhs (may be NULL) sizes colons of an empty base. On return
 * *slot may hold a new, unique base; D gets its dims (n entries). */
static void op_nd_prepare(OV **slot, int n, OV **idx, const OV *rhs, op_ix *ix, oc_idx *D) {
  OV *base = *slot;
  oc_idx E[OC_MAXDIMS], rdims[OC_MAXDIMS];
  int k, nr = 0, ri = 0, grow = 0;
  if (n > OC_MAXDIMS) oc_error("index: too many subscripts");
  op_eff_dims(base, n, E);
  if (rhs) {
    oc_idx d[OC_MAXDIMS];
    int nd = oc_get_dims(rhs, d);
    for (k = 0; k < nd; k++)
      if (d[k] != 1) rdims[nr++] = d[k];
  }
  for (k = 0; k < n; k++) {
    oc_idx ext = E[k];
    /* a colon over an empty dimension of an empty base takes the next
       non-singleton extent of the right-hand side (A = []; A(:,:,2) = ones(2,3)) */
    if (op_is_colon(idx[k]) && oc_numel(base) == 0 && ext == 0) ext = ri < nr ? rdims[ri++] : 1;
    op_ix_make(idx[k], ext, &ix[k], k, n, 1);
    D[k] = ix[k].maxp > E[k] ? ix[k].maxp : E[k];
    if (ix[k].colon && D[k] < ext) D[k] = ext;
    if (D[k] != E[k]) grow = 1;
  }
  if (grow) {
    oc_idx on = 1;
    for (k = 0; k < n; k++) on = op_mul_or_err(on, E[k], "indexed assignment");
    if (on == 0) {
      /* empty base: just allocate the new shape */
      oc_idx c = 1;
      OV *nv;
      for (k = 1; k < n; k++) c = op_mul_or_err(c, D[k], "indexed assignment");
      nv = op_alloc_like(base, D[0], c);
      if (base->im) oc_make_complex(nv);
      oc_set_dims(nv, n, D);
      oc_set(slot, nv);
    } else {
      oc_set(slot, op_regrid(base, n, E, D));
    }
  }
}

/* A(idx...) = rhs is conformant when the non-singleton extents agree in order. */
static int op_nd_conform(const op_ix *ix, int n, const OV *rhs) {
  oc_idx a[OC_MAXDIMS], b[OC_MAXDIMS], d[OC_MAXDIMS];
  int na = 0, nb = 0, k, nd = oc_get_dims(rhs, d);
  for (k = 0; k < n; k++)
    if (ix[k].n != 1) a[na++] = ix[k].n;
  for (k = 0; k < nd; k++)
    if (d[k] != 1) b[nb++] = d[k];
  if (na != nb) return 0;
  for (k = 0; k < na; k++)
    if (a[k] != b[k]) return 0;
  return 1;
}

/* Exchange the contents of two values (not their reference counts). */
static void op_swap_contents(OV *a, OV *b) {
  OV t = *a;
  int32_t ra = a->refc, rb = b->refc;
  *a = *b;
  *b = t;
  a->refc = ra;
  b->refc = rb;
  /* inline scalar storage moved with the struct: repoint it */
  if (a->re == b->sbuf) a->re = a->sbuf;
  if (a->im == b->sbuf + 1) a->im = a->sbuf + 1;
  if (b->re == a->sbuf) b->re = b->sbuf;
  if (b->im == a->sbuf + 1) b->im = b->sbuf + 1;
}

static OV *op_index_impl(OV *x, int n, OV **idx);

OV *oc_index(OV *x, int n, OV **idx) {
  op_ixname = NULL;
  op_ixval = x;
  oc_index_args(x, n, idx);
  return op_index_impl(x, n, idx);
}

OV *oc_index_named(OV *x, int n, OV **idx, const char *name) {
  OV *r;
  if (x->cls == OC_FUNC) return oc_index(x, n, idx);
  oc_index_args(x, n, idx);
  op_ixname = name;
  op_ixval = x;
  r = op_index_impl(x, n, idx);
  op_ixname = NULL;
  return r;
}

static OV *op_index_impl(OV *x, int n, OV **idx) {
  OV *res;
  if (x->cls == OC_OBJECT) return oc_obj_index(x, n, idx);
  if (x->sp) return oc_sp_index(x, n, idx, op_ixname);
  if (x->cls == OC_FUNC) {
    OV *out[1] = {NULL};
    oc_call(x, n, idx, 1, out);
    if (!out[0]) oc_error("value on right hand side of assignment undefined");
    return out[0];
  }
  if (n == 0) return oc_ref(x);
  /* fast path: scalar numeric index into numeric array */
  if (n == 1 && x->cls <= OC_UINT64 && idx[0]->cls == OC_DOUBLE && idx[0]->r == 1 && idx[0]->c == 1 && !idx[0]->im &&
      idx[0]->magic != 1) {
    double d = idx[0]->re[0];
    oc_idx q;
    if (op_dbl_to_idx(d, &q) && q <= oc_numel(x)) {
      if (x->im) {
        res = oc_complex(x->re[q - 1], x->im[q - 1]);
        res->cls = x->cls;
        return res;
      }
      res = oc_scalar(x->re[q - 1]);
      res->cls = x->cls;
      res->dq = x->dq;
      return res;
    }
  }
  if (n == 2 && x->cls <= OC_UINT64 && idx[0]->cls == OC_DOUBLE && idx[1]->cls == OC_DOUBLE && oc_numel(idx[0]) == 1 &&
      oc_numel(idx[1]) == 1 && idx[0]->magic != 1 && idx[1]->magic != 1) {
    double d0 = idx[0]->re[0], d1 = idx[1]->re[0];
    oc_idx i0, i1;
    if (op_dbl_to_idx(d0, &i0) && op_dbl_to_idx(d1, &i1) && i0 <= x->r && i1 <= x->c) {
      oc_idx k = (i0 - 1) + (i1 - 1) * x->r;
      res = x->im ? oc_complex(x->re[k], x->im[k]) : oc_scalar(x->re[k]);
      res->cls = x->cls;
      res->dq = x->dq;
      return res;
    }
  }
  if (n == 1) {
    op_ix ix;
    oc_idx N = oc_numel(x), k, rr, rc;
    op_ix_make(idx[0], N, &ix, 0, 1, 0);
    if (ix.colon) {
      rr = N;
      rc = 1;
    } else {
      int idx_vec = ix.r == 1 || ix.c == 1;
      int x_vec = (x->r == 1 || x->c == 1) && N != 1;
      if (idx_vec && x_vec && !(ix.logical && 0)) {
        if (x->r == 1) {
          rr = 1;
          rc = ix.n;
        } else {
          rr = ix.n;
          rc = 1;
        }
      } else {
        rr = ix.r;
        rc = ix.c;
      }
      if (ix.logical && !(x->r == 1 && N > 0) && !(idx[0]->r == 1 && x->r == 1)) {
        /* logical mask: column unless both row */
        if (!(x->r == 1 && idx[0]->r == 1)) {
          if (x->r == 1 && N > 1) {
            rr = 1;
            rc = ix.n;
          } else {
            rr = ix.n;
            rc = 1;
          }
        }
      }
    }
    res = op_alloc_like(x, rr, rc);
    if (x->cls <= OC_UINT64 && !x->im && res->re) {
      if (op_ix_block(&ix)) memcpy(res->re, x->re + ix.lo, sizeof(double) * (size_t)ix.n);
      else
        for (k = 0; k < ix.n; k++) res->re[k] = x->re[op_ixat(&ix, k)];
    } else
      for (k = 0; k < ix.n; k++) op_copy_elem(res, k, x, op_ixat(&ix, k));
    /* an N-D numeric index gives its shape to the result */
    if (!ix.colon && !ix.logical && rr == idx[0]->r && rc == idx[0]->c) oc_copy_dims(res, idx[0]);
    op_ix_free(&ix);
    if (res->im) oc_narrow(res);
    return res;
  }
  if (n >= 3) return op_index_nd(x, n, idx);
  {
    op_ix ir, ic;
    oc_idx i, j;
    op_ix_make(idx[0], x->r, &ir, 0, 2, 0);
    op_ix_make(idx[1], x->c, &ic, 1, 2, 0);
    res = op_alloc_like(x, ir.n, ic.n);
    if (x->cls <= OC_UINT64 && !x->im && res->re) {
      for (j = 0; j < ic.n; j++) {
        oc_idx cj = op_ixat(&ic, j) * x->r;
        double *dp = res->re + j * ir.n;
        if (op_ix_block(&ir)) memcpy(dp, x->re + cj + ir.lo, sizeof(double) * (size_t)ir.n);
        else
          for (i = 0; i < ir.n; i++) dp[i] = x->re[op_ixat(&ir, i) + cj];
      }
    } else
      for (j = 0; j < ic.n; j++) {
        oc_idx cj = op_ixat(&ic, j) * x->r;
        for (i = 0; i < ir.n; i++) op_copy_elem(res, i + j * ir.n, x, op_ixat(&ir, i) + cj);
      }
    op_ix_free(&ir);
    op_ix_free(&ic);
    if (res->im) oc_narrow(res);
    return res;
  }
}

int oc_brace_list(OV *x, int n, OV **idx, OV ***out) {
  OV *sub;
  oc_idx k, m;
  if (x->cls == OC_OBJECT) {
    *out = (OV **)oc_malloc(sizeof(OV *));
    (*out)[0] = oc_obj_brace(x, n, idx);
    return 1;
  }
  if (x->cls != OC_CELL) {
    if (x->cls == OC_FUNC) oc_error("'{' undefined for arguments of type 'function_handle'");
    if (x->cls == OC_STRUCT) oc_error("scalar struct cannot be indexed with {");
    oc_error("%s cannot be indexed with {", oc_numel(x) == 1 ? "scalar" : "matrix");
  }
  sub = n == 0 ? oc_ref(x) : oc_index(x, n, idx);
  m = oc_numel(sub);
  *out = (OV **)oc_malloc(sizeof(OV *) * (size_t)(m ? m : 1));
  for (k = 0; k < m; k++) (*out)[k] = oc_ref(sub->cell[k]);
  oc_unref(sub);
  return (int)m;
}

OV *oc_brace(OV *x, int n, OV **idx) {
  OV **lst;
  int m, k;
  OV *r;
  if (x->cls == OC_CELL && n == 1 && idx[0]->cls == OC_DOUBLE && oc_numel(idx[0]) == 1 && idx[0]->magic != 1) {
    double d = idx[0]->re[0];
    oc_idx q;
    if (op_dbl_to_idx(d, &q) && q <= oc_numel(x)) return oc_ref(x->cell[q - 1]);
  }
  m = oc_brace_list(x, n, idx, &lst);
  if (m == 0) {
    free(lst);
    oc_error("indexing produces no results");
  }
  r = lst[0];
  for (k = 1; k < m; k++) oc_unref(lst[k]);
  free(lst);
  return r;
}

int oc_struct_findfield(const OV *s, const char *name) {
  int i;
  for (i = 0; i < s->nf; i++)
    if (strcmp(s->fn[i], name) == 0) return i;
  return -1;
}

int oc_struct_addfield(OV *s, const char *name) {
  oc_idx n = oc_numel(s), e;
  int f = oc_struct_findfield(s, name);
  OV **nsv;
  if (f >= 0) return f;
  if (s->nf == s->fcap) {
    s->fcap = s->fcap ? s->fcap * 2 : 4;
    s->fn = (char **)oc_realloc(s->fn, sizeof(char *) * (size_t)s->fcap);
  }
  s->fn[s->nf] = oc_strdup(name);
  nsv = (OV **)oc_malloc(sizeof(OV *) * (size_t)((s->nf + 1) * n + 1));
  if (s->nf > 0 && n > 0) memcpy(nsv, s->sv, sizeof(OV *) * (size_t)(s->nf * n));
  for (e = 0; e < n; e++) nsv[s->nf * n + e] = oc_empty();
  free(s->sv);
  s->sv = nsv;
  return s->nf++;
}

OV *oc_struct_get(const OV *s, oc_idx e, const char *name) {
  int f;
  if (s->cls != OC_STRUCT) return NULL;
  f = oc_struct_findfield(s, name);
  if (f < 0 || e >= oc_numel(s)) return NULL;
  return s->sv[f * oc_numel(s) + e];
}

void oc_struct_set(OV *s, oc_idx e, const char *name, OV *v) {
  int f;
  /* (e == 0 on an empty struct is the historical slack slot allocated by
   * oc_struct_addfield; anything else out of range is a heap overflow) */
  if (e < 0 || (e >= oc_numel(s) && !(e == 0 && oc_numel(s) == 0)))
    oc_error("structure assignment: element %lld out of bound %lld", (long long)e + 1, (long long)oc_numel(s));
  f = oc_struct_addfield(s, name);
  oc_set(&s->sv[f * oc_numel(s) + e], v);
}

OV *oc_field(OV *x, const char *name) {
  int f;
  if (x->cls == OC_OBJECT) return oc_obj_get(x, name);
  if (x->cls != OC_STRUCT) {
    if (x->cls == OC_FUNC) oc_error("invalid use of a function handle");
    oc_error("%s cannot be indexed with .", oc_numel(x) == 1 ? "scalar" : "matrix");
  }
  f = oc_struct_findfield(x, name);
  if (f < 0) oc_error_id("Octave:invalid-indexing", "structure has no member '%s'", name);
  if (oc_numel(x) < 1) oc_error("index (_): out of bound; value 1 out of bound 0");
  return oc_ref(x->sv[f * oc_numel(x)]);
}

int oc_field_list(OV *x, const char *name, OV ***out) {
  int f;
  oc_idx n, e;
  if (x->cls == OC_OBJECT) {
    *out = (OV **)oc_malloc(sizeof(OV *));
    (*out)[0] = oc_obj_get(x, name);
    return 1;
  }
  if (x->cls != OC_STRUCT) oc_error("%s cannot be indexed with .", oc_numel(x) == 1 ? "scalar" : "matrix");
  f = oc_struct_findfield(x, name);
  if (f < 0) oc_error("invalid use of undefined value");
  n = oc_numel(x);
  *out = (OV **)oc_malloc(sizeof(OV *) * (size_t)(n ? n : 1));
  for (e = 0; e < n; e++) (*out)[e] = oc_ref(x->sv[f * n + e]);
  return (int)n;
}

OV *oc_dynfield_name(OV *namev) {
  if (namev->cls != OC_CHAR || namev->r > 1) oc_error("dynamic structure field names must be strings");
  return oc_ref(namev);
}

OV *oc_end(OV *x, int k, int n) {
  if (!x) return oc_scalar(0);
  if (x->cls == OC_OBJECT) return oc_obj_end(x, k, n);
  if (x->cls == OC_FUNC) oc_error("'end': nonconformant arguments");
  if (n == 1) return oc_scalar((double)oc_numel(x));
  {
    oc_idx E[OC_MAXDIMS];
    if (n > OC_MAXDIMS || k >= n) return oc_scalar(1);
    op_eff_dims(x, n, E);
    return oc_scalar((double)E[k]);
  }
}

/* ------------------------------------------------------------------ */
/* Assignment                                                          */
/* ------------------------------------------------------------------ */
static int op_is_fresh(const OV *v) { return !v || (v->cls == OC_DOUBLE && v->r == 0 && v->c == 0); }

/* Resize data/cell/struct value in place to R x C (must be unique). */
static void op_resize(OV *v, oc_idx R, oc_idx C) {
  oc_idx oR = v->r, oC = v->c, on = oR * oC, nn = R * C, i, j;
  if (R == oR && C == oC) return;
  if (v->cls <= OC_UINT64) {
    if (R == oR || (oR <= 1 && R <= 1) || (oC <= 1 && C == 1 && oC == 1) || on == 0) {
      if (on == 0 || R == oR || (oC == 1 && C == 1) || (oR == 1 && R == 1)) {
        /* contiguous growth */
        oc_ensure_cap(v, nn);
        for (i = on; i < nn; i++) {
          v->re[i] = 0;
          if (v->im) v->im[i] = 0;
        }
        v->r = R;
        v->c = C;
        return;
      }
    }
    {
      double *nre = (double *)oc_calloc((size_t)(nn ? nn : 1), sizeof(double));
      double *nim = v->im ? (double *)oc_calloc((size_t)(nn ? nn : 1), sizeof(double)) : NULL;
      for (j = 0; j < oC && j < C; j++)
        for (i = 0; i < oR && i < R; i++) {
          nre[i + j * R] = v->re[i + j * oR];
          if (nim) nim[i + j * R] = v->im[i + j * oR];
        }
      if (v->re != v->sbuf) free(v->re);
      if (v->im && v->im != v->sbuf + 1) free(v->im);
      v->re = nre;
      v->im = nim;
      v->cap = nn ? nn : 1;
      v->r = R;
      v->c = C;
    }
    return;
  }
  if (v->cls == OC_CELL) {
    if (on == 0 || R == oR || (oC == 1 && C == 1) || (oR == 1 && R == 1)) {
      oc_ensure_cap(v, nn);
      for (i = on; i < nn; i++) v->cell[i] = oc_empty();
      v->r = R;
      v->c = C;
      return;
    }
    {
      OV **nc = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nn ? nn : 1));
      for (i = 0; i < nn; i++) nc[i] = NULL;
      for (j = 0; j < oC; j++)
        for (i = 0; i < oR; i++) {
          if (i < R && j < C) nc[i + j * R] = v->cell[i + j * oR];
          else oc_unref(v->cell[i + j * oR]);
        }
      for (i = 0; i < nn; i++)
        if (!nc[i]) nc[i] = oc_empty();
      free(v->cell);
      v->cell = nc;
      v->cap = nn;
      v->r = R;
      v->c = C;
    }
    return;
  }
  if (v->cls == OC_STRUCT) {
    int f;
    OV **nsv = (OV **)oc_malloc(sizeof(OV *) * (size_t)(v->nf * nn + 1));
    for (f = 0; f < v->nf; f++) {
      for (i = 0; i < nn; i++) nsv[f * nn + i] = NULL;
      for (j = 0; j < oC; j++)
        for (i = 0; i < oR; i++) {
          OV *e = v->sv[f * on + i + j * oR];
          if (i < R && j < C) nsv[f * nn + i + j * R] = e;
          else oc_unref(e);
        }
      for (i = 0; i < nn; i++)
        if (!nsv[f * nn + i]) nsv[f * nn + i] = oc_empty();
    }
    free(v->sv);
    v->sv = nsv;
    v->r = R;
    v->c = C;
  }
}

/* Convert data value in place to class cls (unique). */
static void op_recast(OV *v, int cls) {
  oc_idx n = oc_numel(v), i;
  if (v->cls == cls) return;
  for (i = 0; i < n; i++) v->re[i] = oc_saturate(cls, v->re[i]);
  v->cls = (uint8_t)cls;
}

static int op_assign_class(const OV *base, const OV *rhs) {
  int bc = base->cls, rc = rhs->cls;
  if (bc == rc) return bc;
#ifndef OCTC_SCILAB
  /* the array keeps its class; exceptions are values it cannot hold */
  if (bc == OC_DOUBLE || bc == OC_SINGLE) return bc;
  if (rhs->im) return oc_isint_cls(bc) && rc == OC_SINGLE ? OC_SINGLE : OC_DOUBLE;
  if (oc_isint_cls(bc)) return bc;
  if (bc == OC_LOGICAL) return rc == OC_SINGLE ? OC_DOUBLE : bc;
  return rc == OC_LOGICAL || rc == OC_DOUBLE ? bc : OC_DOUBLE; /* char */
#endif
  if (oc_isint_cls(bc)) return bc;
  if (oc_isint_cls(rc)) return rc;
  if (bc == OC_SINGLE || rc == OC_SINGLE) return OC_SINGLE;
  return OC_DOUBLE;
}

static void op_struct_merge_fields(OV *base, const OV *rhs) {
  int f;
  for (f = 0; f < rhs->nf; f++) oc_struct_addfield(base, rhs->fn[f]);
}

#ifndef OCTC_SCILAB
/* rhs as the values of a logical or char array */
static OV *op_as_class(const OV *rhs, int cls) {
  oc_idx i, n = oc_numel(rhs);
  OV *t = oc_alloc((oc_class)cls, rhs->r, rhs->c);
  int range = 0;
  oc_copy_dims(t, rhs);
  for (i = 0; i < n; i++) {
    double d = rhs->re[i];
    if (d != d) oc_error("invalid conversion from NaN to %s", cls == OC_CHAR ? "character" : "logical");
    if (cls == OC_LOGICAL) t->re[i] = d != 0;
    else {
      d = oc_round(d);
      if (!(d >= 0 && d <= 255)) { range = 1; d = 0; }
      t->re[i] = d;
    }
  }
  if (range) oc_warning("range error for conversion to character value");
  return t;
}
#endif

/* Set element dst of base from element src of rhs (classes already reconciled). */
static void op_put_elem(OV *base, oc_idx dst, const OV *rhs, oc_idx src) {
  if (base->cls <= OC_UINT64) {
    base->re[dst] = (base->cls == rhs->cls) ? rhs->re[src] : oc_saturate(base->cls, rhs->re[src]);
    if (base->im) base->im[dst] = rhs->im ? rhs->im[src] : 0;
  } else if (base->cls == OC_CELL) {
    oc_set(&base->cell[dst], oc_ref(rhs->cell[src]));
  } else if (base->cls == OC_STRUCT) {
    int f;
    oc_idx bn = oc_numel(base), rn = oc_numel(rhs);
    for (f = 0; f < base->nf; f++) {
      int rf = oc_struct_findfield(rhs, base->fn[f]);
      oc_set(&base->sv[f * bn + dst], rf >= 0 ? oc_ref(rhs->sv[rf * rn + src]) : oc_empty());
    }
  }
}

/* x(k) = [] for one element of a vector that nothing else refers to; 0 when the general way is needed */
static int op_delete_one(OV *x, int n, OV **idx) {
  oc_idx q, tot = oc_numel(x);
  if (n != 1 || x->refc != 1 || x->sp || x->im || (x->cls > OC_UINT64 && x->cls != OC_CELL) || tot < 2 || (x->r != 1 && x->c != 1) ||
      oc_ndims(x) > 2 || idx[0]->cls != OC_DOUBLE || idx[0]->magic || oc_numel(idx[0]) != 1 || !idx[0]->re)
    return 0;
  if (!op_dbl_to_idx(idx[0]->re[0], &q) || q > tot) return 0;
  if (x->cls == OC_CELL) {
    oc_unref(x->cell[q - 1]);
    memmove(x->cell + q - 1, x->cell + q, sizeof(OV *) * (size_t)(tot - q));
  } else
    memmove(x->re + q - 1, x->re + q, sizeof(double) * (size_t)(tot - q));
  if (x->r == 1) x->c--;
  else x->r--;
  x->magic = 0;
  return 1;
}
static void op_paren_assign(OV **slot, int n, OV **idx, OV *rhs) {
  OV *base;
  oc_idx K, rn = oc_numel(rhs);
  op_ixname = NULL;
  op_ixval = NULL;
#ifdef OCTC_SCILAB
  if (rhs->cls == OC_DOUBLE && rhs->r == 0 && rhs->c == 0 && *slot && !op_is_fresh(*slot)) {
#else
  if (rhs->magic == OC_NULL_MAGIC) { /* a literal [], '' or "" deletes; a variable that is empty does not */
    if (!*slot) *slot = oc_empty();
#endif
    if (op_delete_one(*slot, n, idx)) return;
    OV *nv = oc_delete_elements(*slot, n, idx);
    oc_set(slot, nv);
    return;
  }
#ifdef OCTC_SCILAB
  if (rhs->cls == OC_DOUBLE && rhs->r == 0 && rhs->c == 0 && op_is_fresh(*slot)) {
    if (!*slot) *slot = oc_empty();
    return;
  }
#endif
  /* fast path: scalar into numeric by scalar index */
  base = *slot;
  if (base && base->refc == 1 && base->cls <= OC_UINT64 && rhs->cls == base->cls && rn == 1 && !rhs->im &&
      !base->im && n == 1 && idx[0]->cls == OC_DOUBLE && oc_numel(idx[0]) == 1 && idx[0]->magic != 1) {
    double d = idx[0]->re[0];
    oc_idx q;
    if (op_dbl_to_idx(d, &q) && q <= oc_numel(base)) {
      base->re[q - 1] = rhs->re[0];
      base->magic = 0;
      return;
    }
  }
  if (base && base->refc == 1 && base->cls <= OC_UINT64 && rhs->cls == base->cls && rn == 1 && !rhs->im &&
      !base->im && n == 2 && idx[0]->cls == OC_DOUBLE && idx[1]->cls == OC_DOUBLE && oc_numel(idx[0]) == 1 &&
      oc_numel(idx[1]) == 1 && idx[0]->magic != 1 && idx[1]->magic != 1) {
    double d0 = idx[0]->re[0], d1 = idx[1]->re[0];
    oc_idx i0, i1;
    if (op_dbl_to_idx(d0, &i0) && op_dbl_to_idx(d1, &i1) && i0 <= base->r && i1 <= base->c) {
      base->re[(i0 - 1) + (i1 - 1) * base->r] = rhs->re[0];
      base->magic = 0;
      return;
    }
  }
  /* establish base class */
  if (op_is_fresh(*slot)) {
    OV *nb;
    if (rhs->cls == OC_CELL) nb = oc_cell_new(0, 0);
    else if (rhs->cls == OC_STRUCT) {
      nb = oc_struct_new(0, 0);
      op_struct_merge_fields(nb, rhs);
    } else if (rhs->cls == OC_FUNC) {
      if (n >= 1 && oc_numel(idx[0]) == 1 && idx[0]->re && idx[0]->re[0] == 1 && (n == 1 || (oc_numel(idx[1]) == 1 && idx[1]->re[0] == 1))) {
        oc_set(slot, oc_ref(rhs));
        return;
      }
      oc_error("operator = undefined for 'matrix' by 'function handle' operations");
    } else {
#ifndef OCTC_SCILAB
      if (*slot) nb = oc_empty(); /* an empty double array stays double, a new variable takes the class of the value */
      else
#endif
        nb = oc_alloc((oc_class)rhs->cls, 0, 0);
      if (rhs->im) oc_make_complex(nb);
    }
    oc_set(slot, nb);
  }
#ifndef OCTC_SCILAB
  if (((*slot)->cls == OC_LOGICAL || (*slot)->cls == OC_CHAR) && rhs->cls <= OC_UINT64 && !rhs->sp && rhs->cls != (*slot)->cls &&
      op_assign_class(*slot, rhs) == (*slot)->cls) {
    OV *t = op_as_class(rhs, (*slot)->cls);
    op_paren_assign(slot, n, idx, t);
    oc_unref(t);
    return;
  }
#endif
  base = oc_unique(slot);
  base->magic = 0;
  if (base->cls == OC_CELL) {
    if (rhs->cls != OC_CELL) {
#ifdef OCTC_SCILAB
      oc_error("conversion to cell array from %s is not possible; use '{' instead of '('", oc_class_name(rhs->cls));
#else
      OV *t = oc_cell_new(1, 1); /* c(i) = v is c(i) = {v} */
      oc_set(&t->cell[0], oc_ref(rhs));
      op_paren_assign(slot, n, idx, t);
      oc_unref(t);
      return;
#endif
    }
  } else if (base->cls == OC_STRUCT) {
    if (rhs->cls != OC_STRUCT) oc_error("invalid assignment to struct array element");
    op_struct_merge_fields(base, rhs);
  } else if (base->cls == OC_FUNC) {
    oc_error("invalid use of a function handle in indexed assignment");
  } else {
    if (rhs->cls > OC_UINT64) {
      if (oc_numel(base) == 0) {
        OV *nb = rhs->cls == OC_CELL ? oc_cell_new(base->r, base->c) : oc_struct_new(base->r, base->c);
        if (rhs->cls == OC_STRUCT) op_struct_merge_fields(nb, rhs);
        oc_set(slot, nb);
        base = nb;
      } else {
        oc_error("operator =: no conversion for assignment of '%s' to indexed '%s'",
                 rhs->cls == OC_CELL ? "cell" : rhs->cls == OC_FUNC ? "function handle" : rhs->cls == OC_STRUCT ? (rn == 1 ? "scalar struct" : "struct") : op_type_desc(rhs),
                 oc_numel(base) == 1 && base->cls == OC_DOUBLE ? "scalar" : "matrix");
      }
    } else {
      int cls = op_assign_class(base, rhs);
      op_recast(base, cls);
      if (rhs->im && !base->im) oc_make_complex(base);
    }
  }
  if (n == 1) {
    op_ix ix;
    oc_idx N = oc_numel(base), k, newN;
    op_ix_make(idx[0], N, &ix, 0, 1, 1);
    K = ix.n;
    if (rn != 1 && rn != K) {
      op_ix_free(&ix);
      oc_error_id("Octave:nonconformant-args", "=: nonconformant arguments (op1 is 1x%lld, op2 is %s)", (long long)K,
                  oc_dims_str(rhs));
    }
    newN = ix.maxp;
    if (newN > N) {
      if (base->r == 0 && base->c == 0) op_resize(base, 1, newN);
      else if (base->c == 1 && base->r != 1) op_resize(base, newN, 1);
      else if (base->r == 1) op_resize(base, 1, newN);
      else if (base->r == 0 || base->c == 0) op_resize(base, rhs->r > 1 && rhs->c == 1 ? newN : 1, rhs->r > 1 && rhs->c == 1 ? 1 : newN);
      else {
        op_ix_free(&ix);
        oc_error_id("Octave:index-out-of-bounds", "Octave:index out of bound; value %lld out of bound %lld",
                    (long long)newN, (long long)N);
      }
    }
    for (k = 0; k < K; k++) op_put_elem(base, op_ixat(&ix, k), rhs, rn == 1 ? 0 : k);
    op_ix_free(&ix);
  } else if (n >= 3) {
    op_ix ix[OC_MAXDIMS];
    oc_idx D[OC_MAXDIMS], cnt[OC_MAXDIMS], stride[OC_MAXDIMS], t;
    int k;
    op_nd_prepare(slot, n, idx, rhs, ix, D);
    base = *slot;
    K = 1;
    for (k = 0; k < n; k++) {
      K *= ix[k].n;
      stride[k] = k ? stride[k - 1] * D[k - 1] : 1;
      cnt[k] = 0;
    }
    if (rn != 1 && !op_nd_conform(ix, n, rhs)) {
      char a[256];
      int m = 0;
      int last = n;
      while (last > 2 && ix[last - 1].n == 1) last--;
      for (k = 0; k < last; k++) m += snprintf(a + m, sizeof a - (size_t)m, k ? "x%lld" : "%lld", (long long)ix[k].n);
      for (k = 0; k < n; k++) op_ix_free(&ix[k]);
      oc_error_id("Octave:nonconformant-args", "=: nonconformant arguments (op1 is %s, op2 is %s)", a, oc_dims_str(rhs));
    }
    {
      /* walk runs along the first subscript; numeric same-class real data is copied directly */
      oc_idx n0 = ix[0].n, i;
      int fast = base->cls <= OC_UINT64 && base->cls == rhs->cls && !base->im && !rhs->im;
      for (t = 0; t < K; t += n0) {
        oc_idx off = 0;
        for (k = 1; k < n; k++) off += op_ixat(&ix[k], cnt[k]) * stride[k];
        if (fast && ix[0].colon) {
          if (rn == 1) {
            double v = rhs->re[0], *dp = base->re + off;
            for (i = 0; i < n0; i++) dp[i] = v;
          } else memcpy(base->re + off, rhs->re + t, sizeof(double) * (size_t)n0);
        } else if (fast) {
          for (i = 0; i < n0; i++) base->re[off + op_ixat(&ix[0], i)] = rhs->re[rn == 1 ? 0 : t + i];
        } else {
          for (i = 0; i < n0; i++) op_put_elem(base, off + op_ixat(&ix[0], i), rhs, rn == 1 ? 0 : t + i);
        }
        for (k = 1; k < n && ++cnt[k] == ix[k].n; k++) cnt[k] = 0;
      }
    }
    for (k = 0; k < n; k++) op_ix_free(&ix[k]);
  } else {
    op_ix ir, ic;
    oc_idx i, j, R, C;
    if (op_is_colon(idx[0]) && base->r == 0)
      op_ix_make(idx[0], (rn == 1) ? 1 : (op_is_colon(idx[1]) ? rhs->r : (oc_numel(idx[1]) == 1 ? rn : rhs->r)), &ir,
                 0, 2, 1);
    else op_ix_make(idx[0], base->r, &ir, 0, 2, 1);
    if (op_is_colon(idx[1]) && base->c == 0)
      op_ix_make(idx[1], (rn == 1) ? 1 : (ir.n == 1 && rhs->r == 1 ? rn : (ir.n == rn ? 1 : rhs->c)), &ic, 1, 2, 1);
    else op_ix_make(idx[1], base->c, &ic, 1, 2, 1);
    K = ir.n * ic.n;
    if (rn != 1 && rn != K) {
      op_ix_free(&ir);
      op_ix_free(&ic);
      oc_error_id("Octave:nonconformant-args", "=: nonconformant arguments (op1 is %lldx%lld, op2 is %s)",
                  (long long)ir.n, (long long)ic.n, oc_dims_str(rhs));
    }
    R = ir.maxp > base->r ? ir.maxp : base->r;
    C = ic.maxp > base->c ? ic.maxp : base->c;
    if (R != base->r || C != base->c) op_resize(base, R, C);
    for (j = 0; j < ic.n; j++) {
      oc_idx cj = op_ixat(&ic, j) * base->r;
      for (i = 0; i < ir.n; i++) op_put_elem(base, op_ixat(&ir, i) + cj, rhs, rn == 1 ? 0 : i + j * ir.n);
    }
    op_ix_free(&ir);
    op_ix_free(&ic);
  }
  if (base->im) oc_narrow(base);
}

/* Resolve a single element position for brace/struct-element assignment,
 * growing the container as needed. */
static oc_idx op_single_pos(OV *base, int n, OV **idx) {
  op_ixname = NULL;
  op_ixval = NULL;
  if (n == 1) {
    op_ix ix;
    oc_idx N = oc_numel(base), p;
    op_ix_make(idx[0], N, &ix, 0, 1, 1);
    if (ix.n != 1) {
      op_ix_free(&ix);
      oc_error("invalid number of elements in indexed assignment; a single element is required");
    }
    p = op_ixat(&ix, 0);
    op_ix_free(&ix);
    if (p >= N) {
      if (base->r == 0 && base->c == 0) op_resize(base, 1, p + 1);
      else if (base->c == 1 && base->r != 1) op_resize(base, p + 1, 1);
      else if (base->r <= 1) op_resize(base, 1, p + 1);
      else oc_error("Octave:index out of bound; value %lld out of bound %lld", (long long)(p + 1), (long long)N);
    }
    return p;
  } else if (n >= 3) {
    /* caller holds base == *slot-equivalent; regridding replaces its contents */
    op_ix ix[OC_MAXDIMS];
    oc_idx D[OC_MAXDIMS], p = 0, s = 1;
    OV *tmp = oc_ref(base);
    int k, bad = 0;
    op_nd_prepare(&tmp, n, idx, NULL, ix, D);
    for (k = 0; k < n; k++) {
      if (ix[k].n != 1) bad = 1;
      else p += op_ixat(&ix[k], 0) * s;
      s *= D[k];
      op_ix_free(&ix[k]);
    }
    if (tmp != base) op_swap_contents(base, tmp);
    oc_unref(tmp);
    if (bad) oc_error("invalid number of elements in indexed assignment; a single element is required");
    return p;
  } else {
    op_ix ir, ic;
    oc_idx pr, pc, R, C;
    op_ix_make(idx[0], base->r, &ir, 0, 2, 1);
    op_ix_make(idx[1], base->c, &ic, 1, 2, 1);
    if (ir.n != 1 || ic.n != 1) {
      op_ix_free(&ir);
      op_ix_free(&ic);
      oc_error("invalid number of elements in indexed assignment; a single element is required");
    }
    pr = op_ixat(&ir, 0);
    pc = op_ixat(&ic, 0);
    op_ix_free(&ir);
    op_ix_free(&ic);
    R = pr + 1 > base->r ? pr + 1 : base->r;
    C = pc + 1 > base->c ? pc + 1 : base->c;
    if (R != base->r || C != base->c) op_resize(base, R, C);
    return pr + pc * base->r;
  }
}

static void op_assign_rec(OV **slot, int depth, const oc_sub *s, OV *rhs);

static void op_leaf(OV **slot, const oc_sub *s, OV *rhs) {
  OV *base;
  if (s->kind == OC_SUB_PAREN) {
    if (*slot && (*slot)->cls == OC_FUNC && !op_is_fresh(*slot)) oc_error("invalid use of a function handle in indexed assignment");
    op_paren_assign(slot, s->n, s->idx, rhs);
    return;
  }
  if (s->kind == OC_SUB_BRACE) {
    oc_idx p;
    if (op_is_fresh(*slot)) oc_set(slot, oc_cell_new(0, 0));
    base = oc_unique(slot);
    if (base->cls != OC_CELL) oc_error("matrix cannot be indexed with {");
    if (s->n == 0) oc_error("invalid empty index list");
    p = op_single_pos(base, s->n, s->idx);
    oc_set(&base->cell[p], oc_ref(rhs));
    return;
  }
  /* FIELD */
  if (op_is_fresh(*slot)) oc_set(slot, oc_struct_new(1, 1));
  base = oc_unique(slot);
  if (base->cls != OC_STRUCT) {
    if (base->cls == OC_CELL) oc_error("invalid use of a N_-D array in indexed assignment");
    oc_error("invalid use of a N_-D array in indexed assignment");
  }
  if (oc_numel(base) != 1) {
    if (oc_numel(base) == 0) {
      op_resize(base, 1, 1);
    } else {
      oc_error("invalid number of output arguments for expression X.name");
    }
  }
  oc_struct_set(base, 0, s->name, oc_ref(rhs));
}

/* s.f(i) = v and c{k}(i) = v on a 0x0 value take the class of v, as a new variable does */
static void op_renew(OV **sub, int depth, const oc_sub *s) {
#ifndef OCTC_SCILAB
  if (depth == 1 && s->kind == OC_SUB_PAREN && *sub && (*sub)->cls <= OC_UINT64 && !(*sub)->sp && (*sub)->r == 0 && (*sub)->c == 0)
    oc_set(sub, NULL);
#else
  (void)sub; (void)depth; (void)s;
#endif
}
static void op_assign_rec(OV **slot, int depth, const oc_sub *s, OV *rhs) {
  OV *base, *sub;
  if (*slot && (*slot)->cls == OC_OBJECT) {
    oc_obj_assign(slot, depth, s, rhs);
    return;
  }
  if (depth == 1) {
    op_leaf(slot, s, rhs);
    return;
  }
  switch (s->kind) {
  case OC_SUB_FIELD: {
    int f;
    if (op_is_fresh(*slot)) oc_set(slot, oc_struct_new(1, 1));
    base = oc_unique(slot);
    if (base->cls != OC_STRUCT) oc_error("scalar cannot be indexed with .");
    if (oc_numel(base) == 0) op_resize(base, 1, 1);
    if (oc_numel(base) != 1) oc_error("invalid use of a N_-D array in indexed assignment");
    f = oc_struct_addfield(base, s->name);
    sub = base->sv[f];
    base->sv[f] = NULL;
    {
      /* the slot is restored if the recursion errors (longjmp), so the
       * struct stays intact for a try/catch that continues afterwards */
      oc_try t;
      oc_try_push(&t);
      if (setjmp(t.jb) == 0) {
        op_renew(&sub, depth - 1, s + 1);
        op_assign_rec(&sub, depth - 1, s + 1, rhs);
        oc_try_pop();
      } else {
        oc_try_caught(&t);
        base->sv[f] = sub ? sub : oc_empty();
        oc_rethrow_last();
      }
    }
    base->sv[f] = sub;
    return;
  }
  case OC_SUB_BRACE: {
    oc_idx p;
    if (op_is_fresh(*slot)) oc_set(slot, oc_cell_new(0, 0));
    base = oc_unique(slot);
    if (base->cls != OC_CELL) oc_error("matrix cannot be indexed with {");
    p = op_single_pos(base, s->n, s->idx);
    sub = base->cell[p];
    base->cell[p] = NULL;
    {
      oc_try t;
      oc_try_push(&t);
      if (setjmp(t.jb) == 0) {
        op_renew(&sub, depth - 1, s + 1);
        op_assign_rec(&sub, depth - 1, s + 1, rhs);
        oc_try_pop();
      } else {
        oc_try_caught(&t);
        if (!sub) sub = oc_empty();
        base->cell[p] = sub;
        oc_rethrow_last();
      }
    }
    if (!sub) sub = oc_empty();
    base->cell[p] = sub;
    return;
  }
  default: { /* PAREN followed by more */
    oc_idx p, bn;
    int f;
    if (op_is_fresh(*slot)) {
      if (s[1].kind == OC_SUB_FIELD) oc_set(slot, oc_struct_new(0, 0));
      else if (s[1].kind == OC_SUB_BRACE) oc_set(slot, oc_cell_new(0, 0));
    }
    base = oc_unique(slot);
    if (base->cls == OC_CELL && s[1].kind == OC_SUB_BRACE) {
      /* c(i){...} is invalid in Octave, but treat as c{i}{...} is wrong; error */
      oc_error("'()' indexing of a cell followed by '{' is invalid in assignment");
    }
    if (base->cls != OC_STRUCT) {
      if (base->cls == OC_FUNC) oc_error("invalid use of a function handle");
      oc_error("scalar cannot be indexed with .");
    }
    p = op_single_pos(base, s->n, s->idx);
    bn = oc_numel(base);
    sub = oc_struct_new(1, 1);
    for (f = 0; f < base->nf; f++) {
      oc_struct_addfield(sub, base->fn[f]);
      oc_set(&sub->sv[f], oc_ref(base->sv[f * bn + p]));
    }
    op_assign_rec(&sub, depth - 1, s + 1, rhs);
    op_struct_merge_fields(base, sub);
    bn = oc_numel(base);
    for (f = 0; f < base->nf; f++) {
      int sf = oc_struct_findfield(sub, base->fn[f]);
      if (sf >= 0) oc_set(&base->sv[f * bn + p], oc_ref(sub->sv[sf]));
    }
    oc_unref(sub);
    return;
  }
  }
}

void oc_assign(OV **slot, int depth, const oc_sub *subs, OV *rhs) {
  if (depth > 0 && *slot && (*slot)->sp) { oc_sp_assign(slot, depth, subs, rhs); return; }
  if (depth == 1 && subs[0].kind == OC_SUB_PAREN && rhs && rhs->sp && *slot && (*slot)->cls <= OC_UINT64 && !(*slot)->sp) { OV *f = oc_sp_full(rhs); oc_assign(slot, depth, subs, f); oc_unref(f); return; }
  if (depth == 0) {
    oc_set(slot, oc_ref(rhs));
    return;
  }
  op_assign_rec(slot, depth, subs, rhs);
}

/* A peek index value as a 0-based position, or -1 when the subscript cannot
 * select a single element (colon, empty, non-numeric, out-of-range cast). */
static oc_idx op_peek_pos(const OV *v) {
  oc_idx q;
  if (!v || v->magic == 1 || v->cls > OC_UINT64 || v->sp || !v->re || oc_numel(v) != 1) return -1;
  if (!op_dbl_to_idx(v->re[0], &q)) return -1;
  return q - 1;
}

OV *oc_peek(OV *x, int depth, const oc_sub *subs) {
  int d;
  OV *cur = x ? oc_ref(x) : NULL;
  for (d = 0; d < depth && cur; d++) {
    const oc_sub *s = &subs[d];
    OV *nx = NULL;
    if (s->kind == OC_SUB_FIELD) {
      if (cur->cls == OC_OBJECT) {
        nx = oc_obj_get(cur, s->name);
      } else if (cur->cls == OC_STRUCT && oc_numel(cur) == 1) {
        OV *v = oc_struct_get(cur, 0, s->name);
        nx = v ? oc_ref(v) : NULL;
      }
    } else if (s->kind == OC_SUB_BRACE) {
      if (cur->cls == OC_CELL) {
        oc_idx p = -1;
        if (s->n == 1 && !op_is_colon(s->idx[0])) {
          p = op_peek_pos(s->idx[0]);
        } else if (s->n == 2 && !op_is_colon(s->idx[0]) && !op_is_colon(s->idx[1])) {
          oc_idx a = op_peek_pos(s->idx[0]), b = op_peek_pos(s->idx[1]);
          if (a >= 0 && b >= 0 && a + 1 <= cur->r) p = a + b * cur->r;
        }
        if (p >= 0 && p < oc_numel(cur)) nx = oc_ref(cur->cell[p]);
      }
    } else {
      if (cur->cls == OC_STRUCT) {
        oc_idx p = -1;
        if (s->n == 1 && !op_is_colon(s->idx[0])) p = op_peek_pos(s->idx[0]);
        if (p >= 0 && p < oc_numel(cur)) {
          int f;
          nx = oc_struct_new(1, 1);
          for (f = 0; f < cur->nf; f++) oc_struct_set(nx, 0, cur->fn[f], oc_ref(cur->sv[f * oc_numel(cur) + p]));
        }
      } else {
        nx = NULL;
      }
    }
    oc_unref(cur);
    cur = nx;
  }
  return cur ? cur : oc_empty();
}

#define OP_DEL 1 /* the subscripts may be too large at first; op_del_check tells */
static void op_del_check(op_ix *ix, oc_idx extent, int n) {
  long long top = (long long)ix->maxp;
  if (ix->colon || ix->maxp <= extent) return;
  op_ix_free(ix);
  oc_error_id("Octave:index-out-of-bounds", "A(%s) = []: index out of bounds: value %lld out of bound %lld", n == 1 ? "I" : "..,I,..", top,
              (long long)extent);
}
OV *oc_delete_elements(OV *x, int n, OV **idx) {
  OV *res;
  if (x->sp) { OV *f = oc_sp_full(x), *d = oc_delete_elements(f, n, idx), *s = oc_sp_from_dense(d); oc_unref(f); oc_unref(d); return s; }
  op_ixname = NULL;
  op_ixval = x;
  if (n == 1) {
    op_ix ix;
    oc_idx N = oc_numel(x), k, m = 0;
    char *del;
    op_ix_make(idx[0], N, &ix, 0, 1, OP_DEL);
    if (ix.colon) {
      op_ix_free(&ix);
      return op_alloc_like(x, 0, 0);
    }
    op_del_check(&ix, N, 1);
    if (ix.n == 0) {
      op_ix_free(&ix);
      return oc_copy(x);
    }
    del = (char *)oc_calloc((size_t)(N ? N : 1), 1);
    for (k = 0; k < ix.n; k++) del[op_ixat(&ix, k)] = 1;
    for (k = 0; k < N; k++)
      if (!del[k]) m++;
    if (x->c == 1 && x->r != 1) res = op_alloc_like(x, m, 1);
    else res = op_alloc_like(x, 1, m);
    m = 0;
    for (k = 0; k < N; k++)
      if (!del[k]) op_copy_elem(res, m++, x, k);
    free(del);
    op_ix_free(&ix);
    return res;
  }
  if (n >= 3) {
    /* exactly one subscript may select less than its whole extent; those
       slices are removed along that dimension */
    op_ix ix[OC_MAXDIMS];
    oc_idx E[OC_MAXDIMS], D[OC_MAXDIMS], cnt[OC_MAXDIMS], t, on = 1, keep = 0, Dc = 1;
    char *del = NULL;
    int k, which = -1;
    if (n > OC_MAXDIMS) oc_error("index: too many subscripts");
    op_eff_dims(x, n, E);
    for (k = 0; k < n; k++) {
      op_ix_make(idx[k], E[k], &ix[k], k, n, OP_DEL);
      op_del_check(&ix[k], E[k], n);
      on *= E[k];
      cnt[k] = 0;
    }
    for (k = 0; k < n; k++) {
      int full = ix[k].colon;
      if (!full) {
        char *seen = (char *)oc_calloc((size_t)(E[k] ? E[k] : 1), 1);
        oc_idx q, m = 0;
        for (q = 0; q < ix[k].n; q++)
          if (!seen[op_ixat(&ix[k], q)]) {
            seen[op_ixat(&ix[k], q)] = 1;
            m++;
          }
        full = m == E[k];
        if (!full) {
          if (which >= 0) {
            free(seen);
            free(del);
            for (k = 0; k < n; k++) op_ix_free(&ix[k]);
            oc_error("a null assignment can only have one non-colon index");
          }
          which = k;
          del = seen;
        } else
          free(seen);
      }
    }
    if (which < 0) {
      /* everything deleted: Octave keeps the shape with a zero first extent */
      for (k = 0; k < n; k++) op_ix_free(&ix[k]);
      res = op_alloc_like(x, 0, 0);
      for (k = 0; k < n; k++) D[k] = k == 0 ? 0 : E[k];
      oc_set_dims(res, n, D);
      return res;
    }
    for (k = 0; k < n; k++) D[k] = E[k];
    for (t = 0; t < E[which]; t++)
      if (!del[t]) keep++;
    D[which] = keep;
    for (k = 1; k < n; k++) Dc *= D[k];
    res = op_alloc_like(x, D[0], Dc);
    {
      oc_idx dst = 0;
      for (t = 0; t < on; t++) {
        if (!del[cnt[which]]) op_copy_elem(res, dst++, x, t);
        for (k = 0; k < n && ++cnt[k] == E[k]; k++) cnt[k] = 0;
      }
    }
    free(del);
    for (k = 0; k < n; k++) op_ix_free(&ix[k]);
    oc_set_dims(res, n, D);
    return res;
  }
  {
    op_ix ir, ic;
    oc_idx i, j, m;
    char *del;
    int rows_all, cols_all;
    op_ix_make(idx[0], x->r, &ir, 0, 2, OP_DEL);
    op_ix_make(idx[1], x->c, &ic, 1, 2, OP_DEL);
    op_del_check(&ir, x->r, 2);
    op_del_check(&ic, x->c, 2);
    rows_all = ir.colon;
    cols_all = ic.colon;
    if (!rows_all) {
      char *seen = (char *)oc_calloc((size_t)(x->r ? x->r : 1), 1);
      oc_idx cnt = 0;
      for (i = 0; i < ir.n; i++)
        if (!seen[op_ixat(&ir, i)]) {
          seen[op_ixat(&ir, i)] = 1;
          cnt++;
        }
      rows_all = cnt == x->r;
      free(seen);
    }
    if (!cols_all) {
      char *seen = (char *)oc_calloc((size_t)(x->c ? x->c : 1), 1);
      oc_idx cnt = 0;
      for (j = 0; j < ic.n; j++)
        if (!seen[op_ixat(&ic, j)]) {
          seen[op_ixat(&ic, j)] = 1;
          cnt++;
        }
      cols_all = cnt == x->c;
      free(seen);
    }
    if (rows_all && cols_all) {
      /* Both extents fully selected: Octave deletes rows when the column
       * subscript is a colon (A(:,:)=[] -> [0 c], A(1:2,:)=[] -> [0 c]),
       * columns when only the row subscript is (A(:,1:3)=[] -> [r 0]),
       * and errors when neither is a colon. */
      if (!ir.colon && !ic.colon) {
        op_ix_free(&ir);
        op_ix_free(&ic);
        oc_error("a null assignment can only have one non-colon index");
      }
      if (ic.colon) rows_all = 0; /* fall through to row deletion */
    }
    if (rows_all) {
      del = (char *)oc_calloc((size_t)(x->c ? x->c : 1), 1);
      for (j = 0; j < ic.n; j++) del[op_ixat(&ic, j)] = 1;
      m = 0;
      for (j = 0; j < x->c; j++)
        if (!del[j]) m++;
      res = op_alloc_like(x, x->r, m);
      m = 0;
      for (j = 0; j < x->c; j++)
        if (!del[j]) {
          for (i = 0; i < x->r; i++) op_copy_elem(res, i + m * x->r, x, i + j * x->r);
          m++;
        }
    } else if (cols_all) {
      del = (char *)oc_calloc((size_t)(x->r ? x->r : 1), 1);
      for (i = 0; i < ir.n; i++) del[op_ixat(&ir, i)] = 1;
      m = 0;
      for (i = 0; i < x->r; i++)
        if (!del[i]) m++;
      res = op_alloc_like(x, m, x->c);
      for (j = 0; j < x->c; j++) {
        oc_idx q = 0;
        for (i = 0; i < x->r; i++)
          if (!del[i]) op_copy_elem(res, (q++) + j * m, x, i + j * x->r);
      }
    } else {
      op_ix_free(&ir);
      op_ix_free(&ic);
      oc_error("a null assignment can only have one non-colon index");
    }
    free(del);
    op_ix_free(&ir);
    op_ix_free(&ic);
    return res;
  }
}
