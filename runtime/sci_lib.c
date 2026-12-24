/*
 * sci_lib.c - the Scilab function library in C (part of octrt_sci.c): types, shapes, reductions,
 * sorting and sets, linear algebra, numerical methods, random numbers. Where the mathematics is the
 * same as in Octave the functions below are adapters around the oc_bi_* kernels.
 * SPDX-License-Identifier: MIT
 */

/* ------------------------------------------------------------------ calling Octave kernels */
static OV *sci_to_oct(OV *v) { /* new reference: strings become char rows (or cellstr) */
  OV *r;
  if (v->sk != SK_STR) return oc_ref(v);
  if (oc_numel(v) == 1) return oc_ref(v->cell[0]);
  r = oc_copy(v);
  r->sk = 0;
  return r;
}
static OV *sci_from_oct(OV *v) { /* consumes v */
  oc_idx i;
  if (!v || v->sk) return v;
  if (v->cls == OC_CHAR) {
    OV *r = sci_smat(1, 1);
    oc_set(&r->cell[0], v);
    return r;
  }
  if (v->cls == OC_CELL && oc_numel(v)) {
    for (i = 0; i < oc_numel(v); i++)
      if (v->cell[i]->cls != OC_CHAR) return v;
    v = oc_unique(&v);
    v->sk = SK_STR;
  }
  return v;
}
static void sci_via(oc_fn f, const char *name, int nin, OV **in, int nout, OV **out) {
  OV *a[64];
  int i;
  if (nin > 64) oc_error("%s: Wrong number of input arguments.", name);
  for (i = 0; i < nin; i++) {
    if (in[i]->sk >= SK_POLY) oc_error("%s: Wrong type for input argument #%d.", name, i + 1);
    a[i] = sci_to_oct(in[i]);
  }
  f(NULL, nin, a, nout, out);
  for (i = 0; i < nin; i++) oc_unref(a[i]);
  for (i = 0; i < (nout ? nout : 1); i++) out[i] = sci_from_oct(out[i]);
}
/* one-result kernel call with borrowed arguments */
static OV *sci_oct1(oc_fn f, int nin, OV *a, OV *b, OV *c) {
  OV *in[3], *o[1] = {NULL};
  in[0] = a;
  in[1] = b;
  in[2] = c;
  f(NULL, nin, in, 1, o);
  return o[0];
}

/* a function argument: a function, its name, or list(function, extra arguments...) -> OC_FUNC (new reference) */
static void sci_fn_extra(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  OV *a[64], *l = caps[0];
  int i, n = (int)oc_numel(l) - 1;
  for (i = 0; i < nin; i++) a[i] = in[i];
  for (i = 0; i < n; i++) a[nin + i] = l->cell[i + 1];
  oc_call(l->cell[0], nin + n, a, nout, out);
}
static OV *sci_fnarg(const char *fn, int nin, OV **in, int k) {
  OV *v, *c[1], *r;
  if (k >= nin) oc_error("%s: Wrong number of input arguments.", fn);
  v = in[k];
  if (v->cls == OC_FUNC) return oc_ref(v);
  if (sci_isstr1(v)) {
    char *s = sci_sget(v, 0);
    oc_fn f = oc_lookup_fn(s);
    if (!f) oc_error("%s: Wrong value for input argument #%d: unknown function '%s'.", fn, k + 1, s);
    r = oc_fhandle(f, s);
    free(s);
    return r;
  }
  if (v->sk == SK_LIST && oc_numel(v) >= 1 && oc_numel(v) < 32) {
    OV *l = oc_copy(v);
    OV *f = sci_fnarg(fn, 1, &v->cell[0], 0);
    oc_set(&l->cell[0], f);
    if (oc_numel(v) == 1) {
      f = oc_ref(l->cell[0]);
      oc_unref(l);
      return f;
    }
    c[0] = l;
    r = oc_anon(sci_fn_extra, "", 1, c);
    oc_unref(l);
    return r;
  }
  oc_error("%s: Wrong type for input argument #%d: A function expected.", fn, k + 1);
  return NULL;
}
static OV *sci_fcall1(OV *f, int nin, OV **in) {
  OV *o[1] = {NULL};
  oc_call(f, nin, in, 1, o);
  if (!o[0]) oc_error("Wrong number of output arguments.");
  return o[0];
}

/* ------------------------------------------------------------------ types */
const sci_sig *oc_sci_sigs;
int oc_sci_nsigs;
static const char *sci_macro_sig(const char *name);
static int sci_isbuiltin(const OV *v) { return v->f && v->f->name && !sci_macro_sig(v->f->name); }
static const char *sci_typeof(const OV *v) {
  if (v->magic == 1) return "implicitlist";
  switch (v->sk) {
    case SK_IMPL: return "implicitlist";
    case SK_STR: return "string";
    case SK_POLY: return "polynomial";
    case SK_LIST: return "list";
    case SK_HANDLE: return "handle";
    case SK_TLIST: case SK_MLIST:
      if (sci_israt(v)) return "rational";
      if (!strcmp(sci_tltype(v), "lss")) return "state-space";
      return sci_tltype(v);
    default: break;
  }
  if (v->sp) return v->cls == OC_LOGICAL ? "boolean sparse" : "sparse";
  switch (v->cls) {
    case OC_LOGICAL: return "boolean";
    case OC_CELL: return "ce";
    case OC_STRUCT: return "st";
    case OC_FUNC: return sci_isbuiltin(v) ? "fptr" : "function";
    case OC_DOUBLE: return "constant";
    default: return oc_class_name(v->cls);
  }
}
SCB(typeof) { SCI_PRO; sci_nargs("typeof", nin, 1, 1); out[0] = sci_str(sci_typeof(in[0])); }
SCB(type) {
  const OV *v;
  int t = 1;
  SCI_PRO;
  sci_nargs("type", nin, 1, 1);
  v = in[0];
  if (v->sk == SK_STR) t = 10;
  else if (v->sk == SK_POLY) t = 2;
  else if (v->sk == SK_LIST) t = 15;
  else if (v->sk == SK_TLIST) t = 16;
  else if (v->sk == SK_MLIST) t = 17;
  else if (v->sk == SK_HANDLE) t = 9;
  else if (v->sp) t = v->cls == OC_LOGICAL ? 6 : 5;
  else if (v->cls == OC_LOGICAL) t = 4;
  else if (oc_isint_cls(v->cls)) t = 8;
  else if (v->cls == OC_CELL || v->cls == OC_STRUCT) t = 17;
  else if (v->cls == OC_FUNC) t = sci_isbuiltin(v) ? 130 : 13;
  out[0] = oc_scalar(t);
}
static int sci_intcode(int cls) { /* inttype(): 1 2 4 8, +10 when unsigned */
  static const int w[] = {1, 2, 4, 8};
  int k = cls - OC_INT8;
  if (!oc_isint_cls(cls)) return 0;
  return cls >= OC_INT8 && strncmp(oc_class_name(cls), "uint", 4) ? w[sci_intrank(cls)] : 10 + w[sci_intrank(cls)] + 0 * k;
}
SCB(inttype) { SCI_PRO; out[0] = oc_scalar(sci_intcode(in[0]->cls)); }
static int sci_code2cls(int code) {
  switch (code) {
    case 0: return OC_DOUBLE;
    case 1: return OC_INT8;
    case 2: return OC_INT16;
    case 4: return OC_INT32;
    case 8: return OC_INT64;
    case 11: return OC_UINT8;
    case 12: return OC_UINT16;
    case 14: return OC_UINT32;
    case 18: return OC_UINT64;
    default: return -1;
  }
}
static void sci_conv(const char *fn, int cls, int nin, OV **in, OV **out) {
  sci_nargs(fn, nin, 1, 1);
  if (!SCI_NUM(in[0])) oc_error("%s: Wrong type of input arguments: integer, boolean or double expected.", fn);
  if (cls == OC_DOUBLE) out[0] = sci_todouble(in[0]);
  else {
    OV *v = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]);
    out[0] = sci_toint(v, cls);
    oc_unref(v);
  }
}
SCB(double) { SCI_PRO; sci_conv("double", OC_DOUBLE, nin, in, out); }
SCB(int8) { SCI_PRO; sci_conv("int8", OC_INT8, nin, in, out); }
SCB(int16) { SCI_PRO; sci_conv("int16", OC_INT16, nin, in, out); }
SCB(int32) { SCI_PRO; sci_conv("int32", OC_INT32, nin, in, out); }
SCB(int64) { SCI_PRO; sci_conv("int64", OC_INT64, nin, in, out); }
SCB(uint8) { SCI_PRO; sci_conv("uint8", OC_UINT8, nin, in, out); }
SCB(uint16) { SCI_PRO; sci_conv("uint16", OC_UINT16, nin, in, out); }
SCB(uint32) { SCI_PRO; sci_conv("uint32", OC_UINT32, nin, in, out); }
SCB(uint64) { SCI_PRO; sci_conv("uint64", OC_UINT64, nin, in, out); }
SCB(iconvert) {
  int c = sci_code2cls((int)sci_argnum("iconvert", nin, in, 1));
  SCI_PRO;
  if (c < 0) oc_error("iconvert: Wrong value for input argument #2.");
  sci_conv("iconvert", c, 1, in, out);
}
SCB(bool2s) {
  OV *v;
  oc_idx i;
  SCI_PRO;
  sci_nargs("bool2s", nin, 1, 1);
  if (!SCI_NUM(in[0])) oc_error("bool2s: Wrong type for input argument #1.");
  v = sci_todouble(in[0]);
  if (!v->sp) {
    v = oc_unique(&v);
    for (i = 0; i < oc_numel(v); i++) v->re[i] = v->re[i] != 0;
  }
  out[0] = v;
}
static int sci_isnumtype(const OV *v) { return SCI_NUM(v); }
#define SCI_PRED(sym, cond) \
  SCB(sym) { \
    const OV *v; \
    SCI_PRO; \
    sci_nargs(#sym, nin, 1, 1); \
    v = in[0]; \
    (void)v; \
    out[0] = oc_logical(cond); \
  }
SCB(imult) { SCI_PRO; sci_nargs("imult", nin, 1, 1); out[0] = sci_binary(OC_OP_MUL, in[0], sci_const("%i")); }
static int sci_argpos(const char *fn, int nin, OV **in, int k) { return (int)sci_argnum(fn, nin, in, k); }
SCB(sci_argcount) { /* (function, min, max) at the top of a function with an arguments block */
  int lo = sci_argpos("arguments", nin, in, 1), hi = (int)(in[2]->re[0] > 1e6 ? 1e6 : in[2]->re[0]), n = oc_tb_top ? oc_tb_top->nin : 0;
  SCI_PRO;
  if (n < lo) {
    char *f = sci_sget(in[0], 0);
    if (lo == hi) oc_error("%s: Wrong number of input argument(s): %d expected.", f, lo);
    if (hi == 1000000) oc_error("%s: Wrong number of input arguments: At least %d expected.", f, lo);
    oc_error("%s: Wrong number of input arguments: %d to %d expected.", f, lo, hi);
  }
}
SCB(sci_argsize) { /* (function, position, value, rows, columns); -1 = any */
  int k, bad = 0;
  char want[128] = "";
  SCI_PRO;
  for (k = 3; k < nin; k++) {
    double d = in[k]->re[0];
    if (d >= 0 && (double)oc_dim(in[2], k - 3) != d) bad = 1;
    if (d < 0) snprintf(want + strlen(want), sizeof want - strlen(want), "%s%c", k > 3 ? " x " : "", k > 5 ? '?' : "mnp"[k - 3]);
    else snprintf(want + strlen(want), sizeof want - strlen(want), "%s%.0f", k > 3 ? " x " : "", d);
  }
  if (bad) oc_error("%s: Wrong size of input argument #%d: %s expected.", sci_sget(in[0], 0), sci_argpos("arguments", nin, in, 1), want);
}
SCB(sci_argconv) { /* (type, value): numbers convert to the declared numeric type, anything to string */
  char *t = sci_argstr("arguments", nin, in, 0);
  int c = oc_class_from_name(t);
  SCI_PRO;
  if (!strcmp(t, "string")) sci_bi_string(NULL, 1, in + 1, 1, out);
  else if (SCI_NUM(in[1]) && in[1]->cls != c && (c == OC_DOUBLE || (c >= 0 && oc_isint_cls(c)))) sci_conv(t, c, 1, in + 1, out);
  else out[0] = oc_ref(in[1]);
  free(t);
}
SCI_PRED(iscell, v->cls == OC_CELL && !v->sk)
SCI_PRED(isstruct, v->cls == OC_STRUCT)
SCI_PRED(isscalar, oc_numel(v) == 1 && !SCI_ISLIST(v))
SCI_PRED(isrow, v->r == 1 && v->c > 0 && !SCI_ISLIST(v))
SCI_PRED(iscolumn, v->c == 1 && v->r > 0 && !SCI_ISLIST(v))
SCI_PRED(isvector, (v->r == 1) != (v->c == 1) && oc_numel(v) > 1 && !SCI_ISLIST(v))
SCI_PRED(issquare, v->r == v->c && !SCI_ISLIST(v))
SCI_PRED(ismatrix, !SCI_ISLIST(v))
SCI_PRED(ishypermat, oc_ndims(v) > 2)
SCI_PRED(issparse, v->sp != NULL)
SCB(iscellstr) {
  oc_idx i;
  int r;
  SCI_PRO;
  sci_nargs("iscellstr", nin, 1, 1);
  r = in[0]->cls == OC_CELL && !in[0]->sk;
  for (i = 0; r && i < oc_numel(in[0]); i++) r = SCI_ISSTR(in[0]->cell[i]);
  out[0] = oc_logical(r);
}
SCB(isempty) { /* [], "" and lists or cells without elements */
  SCI_PRO;
  sci_nargs("isempty", nin, 1, 1);
  if (SCI_ISSTR(in[0])) { /* "" counts as empty */
    oc_idx i;
    int e = 1;
    for (i = 0; i < oc_numel(in[0]); i++) e &= oc_numel(in[0]->cell[i]) == 0;
    out[0] = oc_logical(e);
    return;
  }
  out[0] = oc_logical(oc_numel(in[0]) == 0);
}
SCB(isreal) {
  oc_idx i;
  int r = 1;
  double eps = nin > 1 ? sci_argnum("isreal", nin, in, 1) : -1;
  SCI_PRO;
  sci_nargs("isreal", nin, 1, 2);
  if (SCI_ISPOLY(in[0])) {
    for (i = 0; i < oc_numel(in[0]); i++) r &= !in[0]->cell[i]->im;
  } else if (!SCI_NUM(in[0])) oc_error("isreal: Wrong type for input argument #1.");
  else if (in[0]->im) {
    r = eps >= 0;
    for (i = 0; r && i < oc_numel(in[0]); i++) r = fabs(in[0]->im[i]) <= eps;
  }
  out[0] = oc_logical(r);
}
SCB(isequal) {
  int k, r = 1;
  SCI_PRO;
  if (nin < 2) oc_error("isequal: Wrong number of input arguments.");
  for (k = 1; k < nin; k++) {
    if (in[0]->sk != in[k]->sk) r = 0;
    else if (!in[0]->sk && in[0]->cls != in[k]->cls && !(SCI_NUM(in[0]) && SCI_NUM(in[k]))) r = 0;
    else if (!in[0]->sk && SCI_NUM(in[0]) && in[0]->cls != in[k]->cls) {
      OV *a = sci_todouble(in[0]), *b = sci_todouble(in[k]);
      r &= sci_equal(a, b);
      oc_unref(a);
      oc_unref(b);
    } else
      r &= sci_equal(in[0], in[k]);
  }
  out[0] = oc_logical(r);
}
static const char *sci_macro_sig(const char *name) {
  int i;
  for (i = 0; i < oc_sci_nsigs; i++)
    if (!strcmp(oc_sci_sigs[i].name, name)) return oc_sci_sigs[i].sig;
  return NULL;
}
static void sci_func_head(const OV *v, const char *name) { /* the declaration line of a displayed function */
  const char *s = v->f && v->f->name ? sci_macro_sig(v->f->name) : NULL, *p;
  if (v->f && !v->f->name && v->f->text && v->f->text[0] == '@') { /* "@(x, y) body" -> "f: (x,y)" */
    printf("%s: ", name ? name : "anonymous");
    for (p = v->f->text + 1; *p; p++) {
      if (*p != ' ') putchar(*p);
      if (*p == ')') break;
    }
    printf("\n");
    return;
  }
  if (!s) return;
  p = strchr(s, '\001');
  if (!p) return;
  printf("%.*s%s%s\n", (int)(p - s), s, name ? name : v->f->name, p + 1);
}

/* ------------------------------------------------------------------ sizes and constructors */
static OV *sci_empty_norm(OV *v) { /* Scilab has one empty matrix */
  if (oc_numel(v) == 0 && !v->sp && (v->r || v->c)) {
    oc_unref(v);
    return oc_empty();
  }
  return v;
}
static int sci_dimsel(const char *fn, OV *v, int k) { /* "*" -> 0, "r" or 1 -> 1, "c" or 2 -> 2, n -> n */
  if (SCI_ISSTR(v)) {
    char *s = sci_sget(v, 0);
    int c = s[0];
    free(s);
    if (c == '*') return 0;
    if (c == 'r') return 1;
    if (c == 'c') return 2;
    if (c == 'm') return -1;
    oc_error("%s: Wrong value for input argument #%d: Must be in the set {\"*\",\"r\",\"c\",\"m\"}.", fn, k + 1);
  }
  if (SCI_NUM(v) && oc_numel(v) == 1 && v->re[0] >= 1 && v->re[0] == floor(v->re[0])) return (int)v->re[0];
  oc_error("%s: Wrong value for input argument #%d: Must be a positive integer.", fn, k + 1);
  return 0;
}
SCB(size) {
  OV *v;
  int k, nd;
  oc_idx d[OC_MAXDIMS];
  SCI_PRO;
  sci_nargs("size", nin, 1, 2);
  v = in[0];
  if (v->cls == OC_FUNC) {
    out[0] = oc_scalar(1);
    return;
  }
  if (v->sk == SK_LIST || (SCI_ISTL(v) && !sci_israt(v) && strcmp(sci_tltype(v), "lss"))) {
    OV *r = sci_try_overload("size", v, NULL);
    if (r) { out[0] = r; return; }
    if (nin > 1) oc_error("size: Wrong number of input arguments: 1 expected.");
    out[0] = oc_scalar((double)oc_numel(v));
    return;
  }
  if (SCI_ISTL(v)) { /* rational: size of the numerator; state space: outputs x inputs */
    OV *m = sci_israt(v) ? v->cell[1] : v->cell[4];
    d[0] = m->r;
    d[1] = m->c;
    nd = 2;
  } else
    nd = oc_get_dims(v, d);
  if (nin == 2) {
    int s = sci_dimsel("size", in[1], 1);
    if (s == 0) {
      double p = 1;
      for (k = 0; k < nd; k++) p *= (double)d[k];
      out[0] = oc_scalar(p);
    } else {
      if (s > nd) oc_error("size: Wrong value for input argument #2: Must be in the interval [1, %d].", nd);
      out[0] = oc_scalar((double)d[s - 1]);
    }
    return;
  }
  if (nout <= 1) {
    out[0] = oc_alloc(OC_DOUBLE, 1, nd);
    for (k = 0; k < nd; k++) out[0]->re[k] = (double)d[k];
    return;
  }
  for (k = 0; k < nout; k++) {
    double p = k < nd ? (double)d[k] : 1;
    int j;
    if (k == nout - 1)
      for (j = nout; j < nd; j++) p *= (double)d[j];
    out[k] = oc_scalar(p);
  }
}
SCB(ndims) { SCI_PRO; out[0] = oc_scalar(oc_ndims(in[0])); }
/* dims from the arguments: none -> 1x1, one -> the size of that argument, more -> the numbers */
static int sci_argdims(const char *fn, int nin, OV **in, oc_idx *d) {
  int k;
  if (nin == 0) {
    d[0] = d[1] = 1;
    return 2;
  }
  if (nin == 1) return oc_get_dims(in[0], d);
  for (k = 0; k < nin && k < OC_MAXDIMS; k++) {
    double x = sci_argnum(fn, nin, in, k);
    d[k] = x > 0 ? (oc_idx)x : 0;
  }
  while (nin > 2 && d[nin - 1] == 1) nin--;
  return nin;
}
static OV *sci_filled(const char *fn, int nin, OV **in, double x, int cls) {
  oc_idx d[OC_MAXDIMS], i, n;
  int nd = sci_argdims(fn, nin, in, d);
  OV *r = oc_alloc_nd((oc_class)cls, nd, d);
  n = oc_numel(r);
  if (x != 0)
    for (i = 0; i < n; i++) r->re[i] = x;
  return sci_empty_norm(r);
}
SCB(zeros) { SCI_PRO; out[0] = sci_filled("zeros", nin, in, 0, OC_DOUBLE); }
SCB(ones) { SCI_PRO; out[0] = sci_filled("ones", nin, in, 1, OC_DOUBLE); }
SCB(eye) {
  oc_idx d[OC_MAXDIMS], i;
  OV *r;
  SCI_PRO;
  sci_argdims("eye", nin, in, d);
  r = oc_alloc(OC_DOUBLE, d[0], d[1]);
  for (i = 0; i < d[0] && i < d[1]; i++) r->re[i * d[0] + i] = 1;
  out[0] = sci_empty_norm(r);
}
SCB(cell) {
  oc_idx d[OC_MAXDIMS], k;
  int nd = 2;
  SCI_PRO;
  d[0] = d[1] = 0;
  if (nin == 1 && oc_numel(in[0]) == 1) d[0] = d[1] = (oc_idx)sci_argnum("cell", nin, in, 0);
  else if (nin == 1) {
    nd = (int)oc_numel(in[0]);
    for (k = 0; k < nd && k < OC_MAXDIMS; k++) d[k] = (oc_idx)in[0]->re[k];
  } else if (nin > 1)
    nd = sci_argdims("cell", nin, in, d);
  {
    oc_idx c = 1;
    for (k = 1; k < nd; k++) c *= d[k];
    out[0] = oc_cell_new(d[0], c);
    if (nd > 2) oc_set_dims(out[0], nd, d);
  }
}
SCB(matrix) { /* matrix(v, n, m, ...) or matrix(v, [sizes]); one -1 is computed */
  oc_idx d[OC_MAXDIMS], n = oc_numel(in[0]), p = 1;
  int nd, k, neg = -1;
  OV *r;
  SCI_PRO;
  if (nin < 2) oc_error("matrix: Wrong number of input arguments: At least 2 expected.");
  if (nin == 2 && oc_numel(in[1]) > 1) {
    nd = (int)oc_numel(in[1]);
    for (k = 0; k < nd; k++) d[k] = (oc_idx)in[1]->re[k];
  } else {
    nd = nin - 1;
    for (k = 0; k < nd; k++) d[k] = (oc_idx)sci_argnum("matrix", nin, in, k + 1);
    if (nd == 1) d[nd++] = 1;
  }
  for (k = 0; k < nd; k++)
    if (d[k] < 0) neg = k;
    else p *= d[k];
  if (neg >= 0) {
    d[neg] = p ? n / p : 0;
    p *= d[neg];
  }
  if (p != n) oc_error("matrix: Wrong size for input argument #2: The product of the dimensions must match the number of elements.");
  if (in[0]->sp) {
    out[0] = sci_oct1(oc_bi_reshape, 3, in[0], oc_scalar((double)d[0]), oc_scalar((double)(p / (d[0] ? d[0] : 1))));
    return;
  }
  while (nd > 2 && d[nd - 1] == 1) nd--;
  r = oc_reshape(in[0], d[0], d[0] ? p / d[0] : 0);
  r = oc_unique(&r);
  r->sk = in[0]->sk;
  memcpy(r->pv, in[0]->pv, sizeof r->pv);
  if (nd > 2) oc_set_dims(r, nd, d);
  out[0] = r;
}
SCB(linspace) {
  oc_idx n = nin > 2 ? (oc_idx)sci_argnum("linspace", nin, in, 2) : 100, i, j, m;
  OV *a, *b, *r;
  SCI_PRO;
  sci_nargs("linspace", nin, 2, 3);
  a = in[0];
  b = in[1];
  if (!SCI_NUM(a) || !SCI_NUM(b) || oc_numel(a) != oc_numel(b)) oc_error("linspace: Wrong size for input arguments #1 and #2: Same size expected.");
  m = oc_numel(a);
  r = a->im || b->im ? oc_alloc_cplx(OC_DOUBLE, m, n) : oc_alloc(OC_DOUBLE, m, n);
  for (i = 0; i < m; i++) {
    for (j = 0; j < n; j++) r->re[j * m + i] = j == n - 1 ? b->re[i] : a->re[i] + (double)j * ((b->re[i] - a->re[i]) / (double)(n - 1));
    if (r->im)
      for (j = 0; j < n; j++) {
        double x = a->im ? a->im[i] : 0, y = b->im ? b->im[i] : 0;
        r->im[j * m + i] = j == n - 1 ? y : x + (double)j * ((y - x) / (double)(n - 1));
      }
  }
  out[0] = r;
}
SCB(repmat) {
  int k;
  double m, n;
  OV *row, *r, **p;
  SCI_PRO;
  if (nin < 2) oc_error("repmat: Wrong number of input arguments.");
  if (nin == 2 && oc_numel(in[1]) >= 2) {
    m = in[1]->re[0];
    n = in[1]->re[1];
  } else {
    m = sci_argnum("repmat", nin, in, 1);
    n = nin > 2 ? sci_argnum("repmat", nin, in, 2) : m;
  }
  if (m <= 0 || n <= 0) {
    out[0] = oc_empty();
    return;
  }
  if (nin > 3 || oc_ndims(in[0]) > 2) {
    sci_via(oc_bi_repmat, "repmat", nin, in, 1, out);
    return;
  }
  p = (OV **)oc_malloc(sizeof(OV *) * (size_t)(m > n ? m : n));
  for (k = 0; k < n; k++) p[k] = in[0];
  row = sci_horzcat((int)n, p);
  for (k = 0; k < m; k++) p[k] = row;
  r = sci_vertcat((int)m, p);
  oc_unref(row);
  free(p);
  out[0] = r;
}
SCB(cat) {
  int d = (int)sci_argnum("cat", nin, in, 0), k;
  OV *a[64];
  SCI_PRO;
  if (d > 2) {
    sci_via(oc_bi_cat, "cat", nin, in, 1, out);
    return;
  }
  for (k = 1; k < nin && k < 64; k++) a[k - 1] = in[k];
  out[0] = d == 1 ? sci_vertcat(nin - 1, a) : sci_horzcat(nin - 1, a);
}
SCB(diag) {
  oc_idx i, n;
  double k = nin > 1 ? sci_argnum("diag", nin, in, 1) : 0;
  OV *v, *r;
  SCI_PRO;
  sci_nargs("diag", nin, 1, 2);
  v = in[0];
  if (SCI_NUM(v)) {
    sci_via(oc_bi_diag, "diag", nin, in, 1, out);
    out[0] = sci_empty_norm(out[0]);
    return;
  }
  if (!SCI_ISPOLY(v) && !SCI_ISSTR(v)) oc_error("diag: Wrong type for input argument #1.");
  if (v->r == 1 || v->c == 1) {
    oc_idx a = (oc_idx)fabs(k);
    n = oc_numel(v) + a;
    r = SCI_ISPOLY(v) ? sci_pm_new(n, n, v->pv) : sci_smat(n, n);
    for (i = 0; i < oc_numel(v); i++) oc_set(&r->cell[(i + (k > 0 ? a : 0)) * n + i + (k < 0 ? a : 0)], oc_ref(v->cell[i]));
  } else {
    n = v->r < v->c ? v->r : v->c;
    r = SCI_ISPOLY(v) ? sci_pm_new(n, 1, v->pv) : sci_smat(n, 1);
    for (i = 0; i < n; i++) oc_set(&r->cell[i], oc_ref(v->cell[i * v->r + i]));
  }
  out[0] = r;
}
/* rows or columns picked in a new order: works for every matrix type */
static OV *sci_take(OV *v, OV *ix, int dim) {
  OV *id[2];
  id[0] = dim == 1 ? ix : oc_colon();
  id[1] = dim == 1 ? oc_colon() : ix;
  return sci_index(v, 2, id);
}
SCB(flipdim) {
  int d = (int)sci_argnum("flipdim", nin, in, 1);
  oc_idx n, i;
  OV *ix;
  SCI_PRO;
  if (d > 2 || oc_ndims(in[0]) > 2) {
    sci_via(oc_bi_flip, "flipdim", 2, in, 1, out);
    return;
  }
  n = d == 1 ? in[0]->r : in[0]->c;
  ix = oc_alloc(OC_DOUBLE, 1, n);
  for (i = 0; i < n; i++) ix->re[i] = (double)(n - i);
  out[0] = n ? sci_take(in[0], ix, d) : oc_ref(in[0]);
  oc_unref(ix);
}
SCB(circshift) {
  int d;
  double s = sci_argnum("circshift", nin, in, 1);
  oc_idx n, i;
  OV *ix;
  SCI_PRO;
  d = nin > 2 ? (int)sci_argnum("circshift", nin, in, 2) : (in[0]->r == 1 ? 2 : 1);
  n = d == 1 ? in[0]->r : in[0]->c;
  ix = oc_alloc(OC_DOUBLE, 1, n);
  for (i = 0; i < n; i++) {
    double k = fmod((double)i - s, (double)n);
    ix->re[i] = (k < 0 ? k + (double)n : k) + 1;
  }
  out[0] = n ? sci_take(in[0], ix, d) : oc_ref(in[0]);
  oc_unref(ix);
}
SCB(find) {
  OV *v;
  oc_idx i, n, m = 0, lim;
  SCI_PRO;
  sci_nargs("find", nin, 1, 2);
  if (!SCI_NUM(in[0])) oc_error("find: Wrong type for input argument #1.");
  v = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]);
  n = oc_numel(v);
  lim = nin > 1 ? (oc_idx)sci_argnum("find", nin, in, 1) : n;
  if (lim < 0) lim = n;
  for (i = 0; i < n && m < lim; i++) m += v->re[i] != 0 || (v->im && v->im[i] != 0);
  if (!m) {
    out[0] = oc_empty();
    for (i = 1; i < nout; i++) out[i] = oc_empty();
  } else {
    oc_idx k = 0;
    out[0] = oc_alloc(OC_DOUBLE, 1, m);
    if (nout > 1) out[1] = oc_alloc(OC_DOUBLE, 1, m);
    for (i = 0; i < n && k < m; i++)
      if (v->re[i] != 0 || (v->im && v->im[i] != 0)) {
        if (nout > 1) {
          out[0]->re[k] = (double)(i % v->r) + 1;
          out[1]->re[k] = (double)(i / v->r) + 1;
        } else
          out[0]->re[k] = (double)i + 1;
        k++;
      }
  }
  oc_unref(v);
}

/* ------------------------------------------------------------------ lists, structures */
SCB(list) {
  int i;
  SCI_PRO;
  out[0] = sci_list_new(nin);
  for (i = 0; i < nin; i++) oc_set(&out[0]->cell[i], oc_ref(in[i]));
}
static void sci_mktl(const char *fn, int sk, int nin, OV **in, OV **out) {
  oc_idx i, nf;
  if (nin < 1 || !SCI_ISSTR(in[0])) oc_error("%s: Wrong type for input argument #1: string expected.", fn);
  nf = oc_numel(in[0]);
  out[0] = sci_list_new(nf > nin ? nf : nin);
  for (i = 0; i < nin; i++) oc_set(&out[0]->cell[i], oc_ref(in[i]));
  for (; i < nf; i++) oc_set(&out[0]->cell[i], sci_void());
  out[0]->sk = (uint8_t)sk;
}
SCB(tlist) { SCI_PRO; sci_mktl("tlist", SK_TLIST, nin, in, out); }
SCB(mlist) { SCI_PRO; sci_mktl("mlist", SK_MLIST, nin, in, out); }
SCB(null) {
  SCI_PRO;
  out[0] = oc_empty();
  out[0]->sk = SK_NULL;
}
SCB(lstcat) {
  int k;
  oc_idx n = 0, i, j = 0;
  SCI_PRO;
  for (k = 0; k < nin; k++) n += SCI_ISLIST(in[k]) ? oc_numel(in[k]) : 1;
  out[0] = sci_list_new(n);
  for (k = 0; k < nin; k++)
    if (SCI_ISLIST(in[k]))
      for (i = 0; i < oc_numel(in[k]); i++) oc_set(&out[0]->cell[j++], oc_ref(in[k]->cell[i]));
    else
      oc_set(&out[0]->cell[j++], oc_ref(in[k]));
}
SCB(struct) {
  int k;
  oc_idx n = 1, r = 1, c = 1, e;
  SCI_PRO;
  if (nin % 2) oc_error("struct: Wrong number of input arguments: An even number is expected.");
  for (k = 1; k < nin; k += 2)
    if (in[k]->cls == OC_CELL && !in[k]->sk && oc_numel(in[k]) != 1) {
      n = oc_numel(in[k]);
      r = in[k]->r;
      c = in[k]->c;
    }
  out[0] = nin ? oc_struct_new(r, c) : oc_struct_new(0, 0);
  for (k = 0; k < nin; k += 2) {
    char *f = sci_argstr("struct", nin, in, k);
    OV *v = in[k + 1];
    for (e = 0; e < n; e++)
      oc_struct_set(out[0], e, f, oc_ref(v->cls == OC_CELL && !v->sk ? v->cell[oc_numel(v) == 1 ? 0 : e] : v));
    free(f);
  }
}
static oc_idx sci_nfields(const OV *v) {
  if (v->cls == OC_STRUCT) return v->nf;
  if (SCI_ISTL(v)) return oc_numel(v->cell[0]) - 1;
  return -1;
}
static char *sci_fieldname(const OV *v, oc_idx i) { return v->cls == OC_STRUCT ? oc_strdup(v->fn[i]) : sci_sget(v->cell[0], i + 1); }
SCB(fieldnames) {
  oc_idx n, i;
  SCI_PRO;
  sci_nargs("fieldnames", nin, 1, 1);
  n = sci_nfields(in[0]);
  if (n < 0) oc_error("fieldnames: Wrong type for input argument #1: struct array or tlist or mlist expected.");
  out[0] = n ? sci_smat(n, 1) : oc_empty();
  for (i = 0; i < n; i++) {
    char *s = sci_fieldname(in[0], i);
    sci_sset(out[0], i, s);
    free(s);
  }
}
SCB(isfield) {
  OV *f;
  oc_idx i, j, n;
  SCI_PRO;
  sci_nargs("isfield", nin, 2, 2);
  f = sci_need_str("isfield", nin, in, 1);
  n = sci_nfields(in[0]);
  out[0] = oc_alloc(OC_LOGICAL, f->r, f->c);
  for (i = 0; i < oc_numel(f); i++) {
    char *s = sci_sget(f, i);
    for (j = 0; j < n; j++) {
      char *t = sci_fieldname(in[0], j);
      if (!strcmp(s, t)) out[0]->re[i] = 1;
      free(t);
    }
    free(s);
  }
}
SCB(definedfields) {
  oc_idx i, n = 0;
  OV *v, *t;
  SCI_PRO;
  v = in[0];
  if (!SCI_ISLIST(v)) oc_error("definedfields: Wrong type for input argument #1: List expected.");
  t = oc_alloc(OC_DOUBLE, 1, oc_numel(v));
  for (i = 0; i < oc_numel(v); i++)
    if (v->cell[i]->sk != SK_VOID) t->re[n++] = (double)i + 1;
  out[0] = n ? oc_alloc(OC_DOUBLE, 1, n) : oc_empty();
  if (n) memcpy(out[0]->re, t->re, sizeof(double) * (size_t)n);
  oc_unref(t);
}
SCB(getfield) { /* getfield(name | index, value) */
  SCI_PRO;
  sci_nargs("getfield", nin, 2, 2);
  if (SCI_ISSTR(in[0])) {
    char *s = sci_sget(in[0], 0);
    out[0] = sci_get_field(in[1], s);
    free(s);
  } else {
    double d = sci_argnum("getfield", nin, in, 0);
    if (!SCI_ISLIST(in[1]) || d < 1 || d > (double)oc_numel(in[1])) oc_error("Invalid index.");
    out[0] = oc_ref(in[1]->cell[(oc_idx)d - 1]);
  }
}
SCB(setfield) { /* setfield(name | index, value, container): the modified container */
  OV *r;
  SCI_PRO;
  sci_nargs("setfield", nin, 3, 3);
  r = oc_ref(in[2]);
  if (SCI_ISSTR(in[0])) {
    char *s = sci_sget(in[0], 0);
    oc_sub sb;
    memset(&sb, 0, sizeof sb);
    sb.kind = OC_SUB_FIELD;
    sb.name = s;
    sci_assign(&r, 1, &sb, in[1]);
    free(s);
  } else
    sci_list_put(&r, sci_argnum("setfield", nin, in, 0), in[1]);
  out[0] = r;
}
SCB(rmfield) {
  SCI_PRO;
  sci_nargs("rmfield", nin, 2, 2);
  sci_via(oc_bi_rmfield, "rmfield", nin, in, 1, out);
}

/* ------------------------------------------------------------------ reductions */
static int sci_reddim(const char *fn, int nin, OV **in, int k, const OV *v) {
  int d;
  if (nin <= k) return 0;
  d = sci_dimsel(fn, in[k], k);
  if (d == -1) d = v->r == 1 && v->c != 1 ? 2 : 1;
  return d;
}
typedef struct { oc_idx pre, n, post; } sci_walk;
static sci_walk sci_walker(const OV *v, int d) { /* elements of slice (i, j): i + k * pre + j * pre * n */
  sci_walk w;
  oc_idx dd[OC_MAXDIMS];
  int nd = oc_get_dims(v, dd), k;
  w.pre = 1;
  w.post = 1;
  if (d == 0) {
    w.n = oc_numel(v);
    return w;
  }
  for (k = 0; k < d - 1 && k < nd; k++) w.pre *= dd[k];
  w.n = d <= nd ? dd[d - 1] : 1;
  for (k = d; k < nd; k++) w.post *= dd[k];
  return w;
}
static OV *sci_redshape(const OV *v, int d, int cls, int cplx) { /* the result of reducing dimension d */
  oc_idx dd[OC_MAXDIMS];
  OV *r;
  int nd;
  if (d == 0) return cplx ? oc_alloc_cplx((oc_class)cls, 1, 1) : oc_alloc((oc_class)cls, 1, 1);
  nd = oc_get_dims(v, dd);
  if (d <= nd) dd[d - 1] = 1;
  while (nd > 2 && dd[nd - 1] == 1) nd--;
  r = oc_alloc_nd((oc_class)cls, nd, dd);
  if (cplx) oc_make_complex(r);
  return r;
}
/* op: 0 sum, 1 product; cum: running results */
static OV *sci_accum(const char *fn, int nin, OV **in, int op, int cum) {
  OV *v, *r;
  int d, cls;
  sci_walk w;
  oc_idx i, j, k;
  sci_nargs(fn, nin, 1, 3);
  if (nin > 1 && SCI_ISSTR(in[nin - 1])) { /* "native" / "double" result types */
    char *s = sci_sget(in[nin - 1], 0);
    if (!strcmp(s, "native") || !strcmp(s, "double")) nin--;
    free(s);
  }
  v = in[0];
  d = sci_reddim(fn, nin, in, 1, v);
  if (SCI_ISPOLY(v) || sci_israt(v)) { /* fold with the operators */
    OV *acc = NULL;
    oc_idx n;
    if (sci_israt(v) || cum) oc_error("%s: Wrong type for input argument #1.", fn);
    n = d == 0 ? 1 : (d == 1 ? v->c : v->r);
    r = d == 0 ? NULL : sci_pm_new(d == 1 ? 1 : n, d == 1 ? n : 1, v->pv);
    for (j = 0; j < n; j++) {
      oc_idx m = d == 0 ? oc_numel(v) : (d == 1 ? v->r : v->c);
      acc = oc_scalar(op);
      for (k = 0; k < m; k++) {
        OV *e = sci_pm_new(1, 1, v->pv);
        oc_set(&e->cell[0], oc_ref(v->cell[d == 0 ? k : (d == 1 ? j * v->r + k : k * v->r + j)]));
        oc_set(&acc, sci_poly_binary(op ? OC_OP_EMUL : OC_OP_ADD, acc, e));
        oc_unref(e);
      }
      if (!r) return acc;
      {
        OV *t = sci_topoly(acc, v->pv);
        oc_set(&r->cell[j], oc_ref(t->cell[0]));
        oc_unref(t);
        oc_unref(acc);
      }
    }
    return r;
  }
  if (!SCI_NUM(v)) {
    r = sci_try_overload(fn, in[0], NULL);
    if (r) return r;
    oc_error("%s: Wrong type for input argument #1.", fn);
  }
  if (oc_numel(v) == 0) return cum ? oc_empty() : (d == 0 ? oc_scalar(op) : oc_empty());
  v = v->sp ? oc_sp_full(v) : oc_ref(v);
  cls = oc_isint_cls(v->cls) ? v->cls : OC_DOUBLE;
  w = sci_walker(v, d);
  if (cum) {
    r = v->im ? oc_alloc_cplx((oc_class)cls, v->r, v->c) : oc_alloc((oc_class)cls, v->r, v->c);
    oc_copy_dims(r, v);
  } else
    r = sci_redshape(v, d, cls, v->im != NULL);
  for (j = 0; j < w.post; j++)
    for (i = 0; i < w.pre; i++) {
      double a = op, b = 0;
      for (k = 0; k < w.n; k++) {
        oc_idx p = i + (k + j * w.n) * w.pre;
        double x = v->re[p], y = v->im ? v->im[p] : 0;
        if (!op) {
          a += x;
          b += y;
        } else if (v->im) {
          double t = a * x - b * y;
          b = a * y + b * x;
          a = t;
        } else
          a *= x;
        if (cls != OC_DOUBLE) a = sci_wrap(cls, a);
        if (cum) {
          r->re[p] = a;
          if (r->im) r->im[p] = b;
        }
      }
      if (!cum) {
        r->re[i + j * w.pre] = a;
        if (r->im) r->im[i + j * w.pre] = b;
      }
    }
  if (in[0]->sp && d) {
    OV *s = oc_sp_from_dense(r);
    oc_unref(r);
    r = s;
  }
  oc_unref(v);
  return r;
}
SCB(sum) { SCI_PRO; out[0] = sci_accum("sum", nin, in, 0, 0); }
SCB(prod) { SCI_PRO; out[0] = sci_accum("prod", nin, in, 1, 0); }
SCB(cumsum) { SCI_PRO; out[0] = sci_accum("cumsum", nin, in, 0, 1); }
SCB(cumprod) { SCI_PRO; out[0] = sci_accum("cumprod", nin, in, 1, 1); }
static void sci_andor(const char *fn, int isand, int nin, OV **in, OV **out) {
  OV *v, *r;
  sci_walk w;
  oc_idx i, j, k;
  int d;
  sci_nargs(fn, nin, 1, 2);
  if (!SCI_NUM(in[0])) oc_error("%s: Wrong type for input argument #1: Boolean matrix expected.", fn);
  v = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]);
  d = sci_reddim(fn, nin, in, 1, v);
  if (oc_numel(v) == 0) {
    out[0] = oc_logical(isand);
    return;
  }
  w = sci_walker(v, d);
  r = sci_redshape(v, d, OC_LOGICAL, 0);
  for (j = 0; j < w.post; j++)
    for (i = 0; i < w.pre; i++) {
      int a = isand;
      for (k = 0; k < w.n; k++) {
        int b = v->re[i + (k + j * w.n) * w.pre] != 0;
        a = isand ? a && b : a || b;
      }
      r->re[i + j * w.pre] = a;
    }
  oc_unref(v);
  out[0] = r;
}
SCB(and) { SCI_PRO; sci_andor("and", 1, nin, in, out); }
SCB(or) { SCI_PRO; sci_andor("or", 0, nin, in, out); }
static void sci_extremum(const char *fn, int mx, int nin, OV **in, int nout, OV **out) {
  OV *v, *r, *ix = NULL;
  sci_walk w;
  oc_idx i, j, k;
  int d;
  if (nin < 1) oc_error("%s: Wrong number of input arguments: At least 1 expected.", fn);
  if (in[0]->sk == SK_LIST && nin == 1) {
    int n = (int)oc_numel(in[0]);
    sci_extremum(fn, mx, n, in[0]->cell, nout, out);
    return;
  }
  for (k = 0; k < nin; k++)
    if (!SCI_NUM(in[k]) && !(SCI_ISSTR(in[k]) && k == 1 && nin == 2)) {
      if ((out[0] = sci_try_overload(fn, in[0], nin > 1 ? in[1] : NULL))) return;
      oc_error("%s: Wrong type for input argument #%d: Real matrix expected.", fn, (int)k + 1);
    }
  if (nin >= 2 && !SCI_ISSTR(in[1])) { /* elementwise maximum of several arrays */
    OV *a = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]), *kk = NULL;
    for (k = 1; k < nin; k++) {
      OV *b = in[k]->sp ? oc_sp_full(in[k]) : oc_ref(in[k]), *t;
      oc_idx na = oc_numel(a), nb = oc_numel(b), n = na == 1 ? nb : na;
      if (na == 0 || nb == 0) {
        t = oc_ref(na == 0 ? b : a);
        oc_set(&a, t);
        oc_unref(b);
        continue;
      }
      if (na != 1 && nb != 1 && (a->r != b->r || a->c != b->c)) oc_error("%s: Wrong size for input argument #%d: Same size expected.", fn, (int)k + 1);
      t = oc_alloc(oc_isint_cls(a->cls) ? (oc_class)a->cls : (oc_isint_cls(b->cls) ? (oc_class)b->cls : OC_DOUBLE), na == 1 ? b->r : a->r, na == 1 ? b->c : a->c);
      oc_copy_dims(t, na == 1 ? b : a);
      if (nout > 1) {
        OV *k2 = oc_alloc(OC_DOUBLE, t->r, t->c);
        for (i = 0; i < n; i++) k2->re[i] = kk ? kk->re[oc_numel(kk) == 1 ? 0 : i] : 1;
        oc_set(&kk, k2);
      }
      for (i = 0; i < n; i++) {
        double x = a->re[na == 1 ? 0 : i], y = b->re[nb == 1 ? 0 : i];
        int take = x != x || (mx ? y > x : y < x);
        t->re[i] = take ? y : x;
        if (nout > 1 && take) kk->re[i] = (double)k + 1;
      }
      oc_unref(a);
      oc_unref(b);
      a = t;
    }
    out[0] = a;
    if (nout > 1) out[1] = kk ? kk : oc_scalar(1);
    return;
  }
  v = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]);
  if (oc_numel(v) == 0) {
    out[0] = oc_empty();
    if (nout > 1) out[1] = oc_empty();
    return;
  }
  d = sci_reddim(fn, nin, in, 1, v);
  w = sci_walker(v, d);
  r = sci_redshape(v, d, v->cls == OC_LOGICAL ? OC_DOUBLE : v->cls, 0);
  if (nout > 1) ix = sci_redshape(v, d, OC_DOUBLE, 0);
  for (j = 0; j < w.post; j++)
    for (i = 0; i < w.pre; i++) {
      double a = NAN;
      oc_idx b = 0;
      for (k = 0; k < w.n; k++) {
        double x = v->re[i + (k + j * w.n) * w.pre];
        if (a != a ? x == x : (mx ? x > a : x < a)) {
          a = x;
          b = k;
        }
      }
      r->re[i + j * w.pre] = a;
      if (ix) ix->re[i + j * w.pre] = (double)b + 1;
    }
  out[0] = r;
  if (nout > 1) {
    if (d == 0 && v->r != 1 && v->c != 1) { /* position as [row, column] */
      oc_idx p = (oc_idx)ix->re[0] - 1;
      out[1] = oc_alloc(OC_DOUBLE, 1, 2);
      out[1]->re[0] = (double)(p % v->r) + 1;
      out[1]->re[1] = (double)(p / v->r) + 1;
      oc_unref(ix);
    } else
      out[1] = ix;
  }
  oc_unref(v);
}
SCB(max) { SCI_PRO; sci_extremum("max", 1, nin, in, nout, out); }
SCB(min) { SCI_PRO; sci_extremum("min", 0, nin, in, nout, out); }

/* ------------------------------------------------------------------ sorting and sets */
typedef struct {
  const OV *v;
  oc_idx stride, n, step; /* lexicographic keys: element p + k * step, k < n */
  int dec;
} sci_ctx;
static int sci_cmpel(const OV *v, oc_idx a, oc_idx b) {
  if (v->sk == SK_STR) {
    char *x = sci_sget(v, a), *y = sci_sget(v, b);
    int c = strcmp(x, y);
    free(x);
    free(y);
    return c;
  } else {
    double x = v->re[a], y = v->re[b];
    if (v->im) {
      double p = hypot(x, v->im[a]), q = hypot(y, v->im[b]);
      if (p != q) return p < q ? -1 : 1;
      p = atan2(v->im[a], x);
      q = atan2(v->im[b], y);
      return p < q ? -1 : p > q;
    }
    if (x != x || y != y) return (x != x) - (y != y);
    return x < y ? -1 : x > y;
  }
}
static int sci_cmpkey(const sci_ctx *c, oc_idx a, oc_idx b) {
  oc_idx k;
  for (k = 0; k < c->n; k++) {
    int r = sci_cmpel(c->v, a * c->stride + k * c->step, b * c->stride + k * c->step);
    if (r) return c->dec ? -r : r;
  }
  return 0;
}
static void sci_msort(const sci_ctx *c, oc_idx *p, oc_idx *t, oc_idx n) { /* stable merge sort of positions */
  oc_idx m = n / 2, i = 0, j = m, k = 0;
  if (n < 2) return;
  sci_msort(c, p, t, m);
  sci_msort(c, p + m, t, n - m);
  if (sci_cmpkey(c, p[m - 1], p[m]) <= 0) return;
  while (i < m && j < n) t[k++] = sci_cmpkey(c, p[i], p[j]) <= 0 ? p[i++] : p[j++];
  while (i < m) t[k++] = p[i++];
  while (j < n) t[k++] = p[j++];
  memcpy(p, t, sizeof(oc_idx) * (size_t)n);
}
static oc_idx *sci_order(const sci_ctx *c, oc_idx n, oc_idx off) {
  oc_idx *p = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1)), *t = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1)), i;
  for (i = 0; i < n; i++) p[i] = i;
  (void)off;
  sci_msort(c, p, t, n);
  free(t);
  return p;
}
SCB(gsort) { /* [s, k] = gsort(a [, "g"|"r"|"c"|"lr"|"lc" [, "d"|"i"]]) */
  char *opt = nin > 1 ? sci_argstr("gsort", nin, in, 1) : oc_strdup("g");
  OV *v, *r, *ix;
  sci_ctx c;
  oc_idx i, j, n, *p;
  SCI_PRO;
  sci_nargs("gsort", nin, 1, 3);
  if (!SCI_NUM(in[0]) && !SCI_ISSTR(in[0])) oc_error("gsort: Wrong type for input argument #1.");
  c.dec = 1;
  if (nin > 2) {
    char *s = sci_argstr("gsort", nin, in, 2);
    c.dec = s[0] != 'i';
    free(s);
  }
  v = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]);
  if (oc_numel(v) == 0) {
    out[0] = oc_empty();
    if (nout > 1) out[1] = oc_empty();
    return;
  }
  if (opt[0] == 'l') { /* lexicographic order of the rows or columns */
    int rows = opt[1] == 'r';
    n = rows ? v->r : v->c;
    c.v = v;
    c.stride = rows ? 1 : v->r;
    c.step = rows ? v->r : 1;
    c.n = rows ? v->c : v->r;
    p = sci_order(&c, n, 0);
    ix = rows ? oc_alloc(OC_DOUBLE, n, 1) : oc_alloc(OC_DOUBLE, 1, n);
    for (i = 0; i < n; i++) ix->re[i] = (double)p[i] + 1;
    free(p);
    out[0] = sci_take(v, ix, rows ? 1 : 2);
    if (nout > 1) out[1] = ix;
    else oc_unref(ix);
  } else {
    int d = opt[0] == 'r' ? 1 : (opt[0] == 'c' ? 2 : 0);
    oc_idx slices = d == 0 ? 1 : (d == 1 ? v->c : v->r), str = d == 2 ? v->r : 1;
    n = d == 0 ? oc_numel(v) : (d == 1 ? v->r : v->c);
    r = oc_copy(v);
    ix = oc_alloc(OC_DOUBLE, v->r, v->c);
    for (j = 0; j < slices; j++) {
      oc_idx base = d == 1 ? j * v->r : (d == 2 ? j : 0);
      OV w = *v; /* a view that starts at the slice */
      w.re = v->re ? v->re + base : NULL;
      w.im = v->im ? v->im + base : NULL;
      w.cell = v->cell ? v->cell + base : NULL;
      c.v = &w;
      c.stride = str;
      c.step = 0;
      c.n = 1;
      p = sci_order(&c, n, 0);
      for (i = 0; i < n; i++) {
        oc_idx a = base + i * str, b = base + p[i] * str;
        if (v->cell) oc_set(&r->cell[a], oc_ref(v->cell[b]));
        else {
          r->re[a] = v->re[b];
          if (v->im) r->im[a] = v->im[b];
        }
        ix->re[a] = (double)p[i] + 1;
      }
      free(p);
    }
    out[0] = r;
    if (nout > 1) out[1] = ix;
    else oc_unref(ix);
  }
  oc_unref(v);
  free(opt);
}
/* distinct elements (or rows/columns) of v in increasing order: positions of the first occurrences;
 * grp receives the group of every element when wanted */
static oc_idx *sci_uniq(const OV *v, int d, oc_idx *cnt, oc_idx *grp, oc_idx *mult) {
  sci_ctx c;
  oc_idx n = d == 0 ? oc_numel(v) : (d == 1 ? v->r : v->c), i, m = 0, *p;
  c.v = v;
  c.dec = 0;
  c.stride = d == 2 ? v->r : 1;
  c.step = d == 1 ? v->r : 1;
  c.n = d == 0 ? 1 : (d == 1 ? v->c : v->r);
  p = sci_order(&c, n, 0);
  for (i = 0; i < n; i++) {
    if (i == 0 || sci_cmpkey(&c, p[m - 1], p[i]) != 0) {
      if (mult) mult[m] = 0;
      p[m++] = p[i];
      if (grp) grp[p[m - 1]] = m - 1;
    } else if (grp)
      grp[p[i]] = m - 1;
    if (mult) mult[m - 1]++;
  }
  *cnt = m;
  return p;
}
static OV *sci_idxvec(const oc_idx *p, oc_idx n, int col) {
  OV *r;
  oc_idx i;
  if (!n) return oc_empty();
  r = col ? oc_alloc(OC_DOUBLE, n, 1) : oc_alloc(OC_DOUBLE, 1, n);
  for (i = 0; i < n; i++) r->re[i] = (double)p[i] + 1;
  return r;
}
static OV *sci_pick(OV *v, OV *ix) {
  OV *id[1];
  id[0] = ix;
  return oc_numel(ix) ? sci_index(v, 1, id) : oc_empty();
}
SCB(unique) { /* [u, k, kk, nb] = unique(x [, "r"|"c"] [, "keepOrder"]) */
  int d = 0, k, keep = 0;
  oc_idx m, n, *p, *grp, *mult, i;
  OV *v, *ix;
  SCI_PRO;
  sci_nargs("unique", nin, 1, 3);
  for (k = 1; k < nin; k++) {
    char *s = SCI_ISSTR(in[k]) ? sci_sget(in[k], 0) : NULL;
    if (s && !strcmp(s, "keepOrder")) keep = 1;
    else d = sci_dimsel("unique", in[k], k);
    free(s);
  }
  v = in[0]->sp ? oc_sp_full(in[0]) : in[0];
  if (oc_numel(v) == 0) {
    for (k = 0; k < (nout ? nout : 1); k++) out[k] = oc_empty();
    return;
  }
  n = d == 0 ? oc_numel(v) : (d == 1 ? v->r : v->c);
  grp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
  mult = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
  p = sci_uniq(v, d, &m, grp, mult);
  if (keep) { /* order of first appearance */
    OV *o = oc_alloc(OC_DOUBLE, 1, m);
    oc_idx *rk = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)m), *q = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)m), *mm = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)m), *s;
    sci_ctx c;
    for (i = 0; i < m; i++) o->re[i] = (double)p[i];
    c.v = o; c.dec = 0; c.stride = 1; c.step = 1; c.n = 1;
    s = sci_order(&c, m, 0);
    for (i = 0; i < m; i++) { rk[s[i]] = i; q[i] = p[s[i]]; mm[i] = mult[s[i]]; }
    memcpy(p, q, sizeof(oc_idx) * (size_t)m);
    memcpy(mult, mm, sizeof(oc_idx) * (size_t)m);
    for (i = 0; i < n; i++) grp[i] = rk[grp[i]];
    free(rk); free(q); free(mm); free(s);
    oc_unref(o);
  }
  ix = sci_idxvec(p, m, d == 1 || (d == 0 && v->r != 1));
  out[0] = d == 0 ? sci_pick(v, ix) : sci_take(v, ix, d);
  if (nout > 1) out[1] = oc_ref(ix);
  if (nout > 2) {
    out[2] = d == 0 ? oc_alloc(OC_DOUBLE, v->r, v->c) : oc_alloc(OC_DOUBLE, d == 1 ? n : 1, d == 1 ? 1 : n);
    for (i = 0; i < n; i++) out[2]->re[i] = (double)grp[i] + 1;
  }
  if (nout > 3) {
    out[3] = oc_alloc(OC_DOUBLE, ix->r, ix->c);
    for (i = 0; i < m; i++) out[3]->re[i] = (double)mult[i];
  }
  oc_unref(ix);
  free(p);
  free(grp);
  free(mult);
}
static OV *sci_ascol(OV *v) { return oc_numel(v) == 0 ? oc_empty() : sci_mark(oc_reshape(v, oc_numel(v), 1), v); }
/* which: 0 union, 1 intersect, 2 setdiff. Works on the concatenation of both operands. */
static void sci_setop(const char *fn, int which, int nin, OV **in, int nout, OV **out) {
  int d = 0, k, colres;
  oc_idx na, nb, n, i, m, cnt = 0, *p, *grp, *fa, *fb;
  OV *pr[2], *z, *ia, *ib;
  sci_nargs(fn, nin, 2, 3);
  if (nin > 2) d = sci_dimsel(fn, in[2], 2);
  if (oc_numel(in[0]) == 0 || oc_numel(in[1]) == 0) {
    OV *r = which == 1 ? oc_empty() : oc_ref(which == 0 && oc_numel(in[0]) == 0 ? in[1] : in[0]);
    OV *q[2], *o[4] = {0};
    q[0] = r;
    q[1] = nin > 2 ? in[2] : NULL;
    sci_bi_unique(NULL, nin > 2 ? 2 : 1, q, 2, o);
    out[0] = o[0];
    if (which == 0 && oc_numel(out[0]) && d == 0 && out[0]->c == 1 && out[0]->r > 1) {
      OV *t = sci_mark(oc_reshape(out[0], 1, oc_numel(out[0])), out[0]);
      oc_set(&out[0], t);
    }
    if (nout > 1) out[1] = oc_numel(in[0]) ? oc_ref(o[1]) : oc_empty();
    if (nout > 2) out[2] = which == 0 && !oc_numel(in[0]) ? oc_ref(o[1]) : oc_empty();
    return;
  }
  colres = which == 2 && in[0]->c == 1 && in[0]->r > 1;
  if (d == 0) {
    pr[0] = sci_ascol(in[0]);
    pr[1] = sci_ascol(in[1]);
  } else {
    pr[0] = oc_ref(in[0]);
    pr[1] = oc_ref(in[1]);
  }
  na = d == 0 ? oc_numel(in[0]) : (d == 1 ? in[0]->r : in[0]->c);
  nb = d == 0 ? oc_numel(in[1]) : (d == 1 ? in[1]->r : in[1]->c);
  z = d == 2 ? sci_horzcat(2, pr) : sci_vertcat(2, pr);
  oc_unref(pr[0]);
  oc_unref(pr[1]);
  n = na + nb;
  grp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
  p = sci_uniq(z, d, &m, grp, NULL);
  fa = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)m);
  fb = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)m);
  for (i = 0; i < m; i++) fa[i] = fb[i] = -1;
  for (i = n - 1; i >= 0; i--) (i < na ? fa : fb)[grp[i]] = i < na ? i : i - na;
  ia = oc_alloc(OC_DOUBLE, 1, m);
  ib = oc_alloc(OC_DOUBLE, 1, m);
  {
    OV *sel = oc_alloc(OC_DOUBLE, colres || d == 1 ? m : 1, colres || d == 1 ? 1 : m);
    oc_idx nia = 0, nib = 0;
    for (i = 0; i < m; i++) {
      int ok = which == 0 || (which == 1 ? fa[i] >= 0 && fb[i] >= 0 : fa[i] >= 0 && fb[i] < 0);
      if (!ok) continue;
      sel->re[cnt++] = (double)p[i] + 1;
      if (fa[i] >= 0) ia->re[nia++] = (double)fa[i] + 1;
      if (fb[i] >= 0 && (which == 1 || fa[i] < 0)) ib->re[nib++] = (double)fb[i] + 1;
    }
    if (cnt == 0) {
      out[0] = oc_empty();
      for (k = 1; k < nout; k++) out[k] = oc_empty();
    } else {
      OV *s2 = sel->r == 1 ? oc_alloc(OC_DOUBLE, 1, cnt) : oc_alloc(OC_DOUBLE, cnt, 1);
      memcpy(s2->re, sel->re, sizeof(double) * (size_t)cnt);
      out[0] = d == 0 ? sci_pick(z, s2) : sci_take(z, s2, d);
      if (d == 0 && !colres && out[0]->c == 1 && out[0]->r > 1) {
        OV *t = sci_mark(oc_reshape(out[0], 1, oc_numel(out[0])), out[0]);
        oc_set(&out[0], t);
      }
      if (nout > 1) {
        out[1] = nia ? oc_alloc(OC_DOUBLE, 1, nia) : oc_empty();
        if (nia) memcpy(out[1]->re, ia->re, sizeof(double) * (size_t)nia);
      }
      if (nout > 2) {
        out[2] = nib ? oc_alloc(OC_DOUBLE, 1, nib) : oc_empty();
        if (nib) memcpy(out[2]->re, ib->re, sizeof(double) * (size_t)nib);
      }
      oc_unref(s2);
    }
    oc_unref(sel);
  }
  oc_unref(ia);
  oc_unref(ib);
  oc_unref(z);
  free(fa);
  free(fb);
  free(grp);
  free(p);
}
SCB(union) { SCI_PRO; sci_setop("union", 0, nin, in, nout, out); }
SCB(intersect) { SCI_PRO; sci_setop("intersect", 1, nin, in, nout, out); }
SCB(setdiff) { SCI_PRO; sci_setop("setdiff", 2, nin, in, nout, out); }
SCB(members) { /* [nb, loc] = members(N, H): occurrences of the elements of N in H */
  OV *a, *b;
  oc_idx i, j;
  SCI_PRO;
  sci_nargs("members", nin, 2, 4);
  a = in[0];
  b = in[1];
  out[0] = oc_alloc(OC_DOUBLE, a->r, a->c);
  if (nout > 1) out[1] = oc_alloc(OC_DOUBLE, a->r, a->c);
  for (i = 0; i < oc_numel(a); i++)
    for (j = 0; j < oc_numel(b); j++) {
      int eq;
      if (SCI_ISSTR(a) && SCI_ISSTR(b)) eq = oc_isequal(a->cell[i], b->cell[j]);
      else eq = SCI_NUM(a) && SCI_NUM(b) && a->re[i] == b->re[j];
      if (eq) {
        if (nout > 1 && out[0]->re[i] == 0) out[1]->re[i] = (double)j + 1;
        out[0]->re[i]++;
      }
    }
}

/* ------------------------------------------------------------------ elementwise */
#define SCI_EW(sym, expr) \
  SCB(sym) { \
    OV *v, *r; \
    oc_idx i; \
    SCI_PRO; \
    sci_nargs(#sym, nin, 1, 1); \
    v = in[0]; \
    if (!SCI_NUM(v)) { \
      if ((out[0] = sci_try_overload(#sym, v, NULL))) return; \
      oc_error(#sym ": Wrong type for input argument #1."); \
    } \
    if (v->sp) v = oc_sp_full(v); \
    r = oc_alloc(OC_DOUBLE, v->r, v->c); \
    for (i = 0; i < oc_numel(v); i++) { \
      double x = v->re[i]; \
      r->re[i] = expr; \
    } \
    oc_copy_dims(r, v); \
    out[0] = r; \
  }
SCI_EW(cotg, 1 / tan(x))
SCI_EW(coth, 1 / tanh(x))
SCI_EW(sec, 1 / cos(x))
SCI_EW(csc, 1 / sin(x))
SCI_EW(sinc, x == 0 ? 1 : sin(x) / x)
SCI_EW(sind, fmod(x, 180) == 0 ? 0 : sin(x / 180 * 3.14159265358979323846))
SCI_EW(cosd, fmod(fabs(x), 180) == 90 ? 0 : cos(x / 180 * 3.14159265358979323846))
SCI_EW(tand, fmod(x, 180) == 0 ? 0 : tan(x / 180 * 3.14159265358979323846))
SCI_EW(acosd, acos(x) * 180 / 3.14159265358979323846)
SCI_EW(asind, asin(x) * 180 / 3.14159265358979323846)
SCI_EW(atand, atan(x) * 180 / 3.14159265358979323846)
SCI_EW(acot, atan(1 / x))
SCI_EW(nextpow2, x == 0 ? 0 : ceil(log2(fabs(x))))
/* rounding: complex, integer and polynomial arguments keep their type */
static void sci_rounding(const char *fn, int kind, int nin, OV **in, OV **out) {
  OV *v, *r;
  oc_idx i;
  int part;
  sci_nargs(fn, nin, 1, 1);
  v = in[0];
  if (SCI_ISPOLY(v)) {
    r = oc_copy(v);
    for (i = 0; i < oc_numel(v); i++) {
      OV *o[1] = {NULL};
      sci_rounding(fn, kind, 1, &v->cell[i], o);
      oc_set(&r->cell[i], o[0]);
    }
    out[0] = r;
    return;
  }
  if (!SCI_NUM(v)) oc_error("%s: Wrong type for input argument #1.", fn);
  if (oc_isint_cls(v->cls)) {
    out[0] = oc_ref(v);
    return;
  }
  r = v->sp ? oc_sp_full(v) : sci_todouble(v);
  r = oc_unique(&r);
  for (part = 0; part < 2; part++) {
    double *p = part ? r->im : r->re;
    for (i = 0; p && i < oc_numel(r); i++)
      p[i] = kind == 0 ? floor(p[i]) : (kind == 1 ? ceil(p[i]) : (kind == 2 ? trunc(p[i]) : (p[i] - p[i] != 0 ? p[i] : (p[i] < 0 ? -floor(-p[i] + 0.5) : floor(p[i] + 0.5)))));
  }
  out[0] = r;
}
SCB(floor) { SCI_PRO; sci_rounding("floor", 0, nin, in, out); }
SCB(ceil) { SCI_PRO; sci_rounding("ceil", 1, nin, in, out); }
SCB(int) { SCI_PRO; sci_rounding("int", 2, nin, in, out); }
SCB(round) { SCI_PRO; sci_rounding("round", 3, nin, in, out); }
static OV *sci_modfn(const char *fn, int nin, OV **in, int positive) {
  OV *a, *b, *r;
  oc_idx i, na, nb, n;
  int cls;
  sci_nargs(fn, nin, 2, 2);
  if (SCI_ISPOLY(in[0]) || SCI_ISPOLY(in[1])) { /* remainder of the polynomial division */
    OV *o[2] = {0};
    sci_bi_pdiv(NULL, 2, in, 2, o);
    oc_unref(o[1]);
    return o[0];
  }
  if (!SCI_NUM(in[0]) || !SCI_NUM(in[1])) oc_error("%s: Wrong type for input argument #1: Real or integer matrix expected.", fn);
  a = in[0]->sp ? oc_sp_full(in[0]) : in[0];
  b = in[1]->sp ? oc_sp_full(in[1]) : in[1];
  na = oc_numel(a);
  nb = oc_numel(b);
  if (!na || !nb) return oc_empty();
  if (na != 1 && nb != 1 && (a->r != b->r || a->c != b->c)) oc_error("%s: Wrong size for input arguments: Same size expected.", fn);
  n = na == 1 ? nb : na;
  cls = oc_isint_cls(a->cls) ? a->cls : (oc_isint_cls(b->cls) ? b->cls : OC_DOUBLE);
  r = oc_alloc((oc_class)cls, na == 1 ? b->r : a->r, na == 1 ? b->c : a->c);
  for (i = 0; i < n; i++) {
    double x = a->re[na == 1 ? 0 : i], y = b->re[nb == 1 ? 0 : i], q;
    if (y == 0) q = x;
    else {
      q = fmod(x, y);
      if (positive && q < 0) q += fabs(y);
    }
    r->re[i] = q == 0 ? 0 : q;
  }
  oc_copy_dims(r, na == 1 ? b : a);
  return r;
}
SCB(modulo) { SCI_PRO; out[0] = sci_modfn("modulo", nin, in, 0); }
SCB(pmodulo) { SCI_PRO; out[0] = sci_modfn("pmodulo", nin, in, 1); }
SCB(atan) {
  SCI_PRO;
  sci_nargs("atan", nin, 1, 2);
  sci_via(nin == 2 ? oc_bi_atan2 : oc_bi_atan, "atan", nin, in, 1, out);
}
static void sci_polypart(const char *fn, oc_fn f, int nin, OV **in, OV **out) { /* real/imag/conj, also of polynomials */
  sci_nargs(fn, nin, 1, 1);
  if (SCI_ISPOLY(in[0])) {
    OV *r = oc_copy(in[0]);
    oc_idx i;
    for (i = 0; i < oc_numel(r); i++) oc_set(&r->cell[i], sci_pc_trim(sci_oct1(f, 1, in[0]->cell[i], NULL, NULL)));
    out[0] = r;
    return;
  }
  sci_via(f, fn, 1, in, 1, out);
}
SCB(real) { SCI_PRO; sci_polypart("real", oc_bi_real, nin, in, out); }
SCB(imag) { SCI_PRO; sci_polypart("imag", oc_bi_imag, nin, in, out); }
SCB(conj) { SCI_PRO; sci_polypart("conj", oc_bi_conj, nin, in, out); }
SCB(isnan) { SCI_PRO; if (!SCI_NUM(in[0])) oc_error("isnan: Wrong type for input argument #1."); sci_via(oc_bi_isnan, "isnan", 1, in, 1, out); }
static OV *sci_foldgcd(int lcm, const char *fn, int nin, OV **in, OV **uo) { /* gcd/lcm of all elements */
  OV *v, *r;
  oc_idx i;
  sci_nargs(fn, nin, 1, 1);
  v = in[0];
  if (SCI_ISPOLY(v)) {
    OV *g = oc_ref(v->cell[0]);
    for (i = 1; i < oc_numel(v); i++) {
      OV *h = sci_pc_gcd(g, v->cell[i]);
      if (lcm) {
        OV *m = sci_pc_mul(g, v->cell[i]), *q = NULL, *rr = NULL;
        sci_pc_div(m, h, &q, &rr);
        oc_unref(m);
        oc_unref(rr);
        oc_unref(h);
        h = q;
      }
      oc_set(&g, h);
    }
    r = sci_pm_new(1, 1, v->pv);
    oc_set(&r->cell[0], g);
    return r;
  }
  (void)uo;
  if (!SCI_NUM(v) || !oc_numel(v)) oc_error("%s: Wrong type for input argument #1.", fn);
  r = oc_alloc((oc_class)(oc_isint_cls(v->cls) ? v->cls : OC_DOUBLE), 1, 1);
  r->re[0] = fabs(v->re[0]);
  for (i = 1; i < oc_numel(v); i++) {
    double a = r->re[0], b = fabs(v->re[i]), x = a, y = b;
    while (y) {
      double t = fmod(x, y);
      x = y;
      y = t;
    }
    r->re[0] = lcm ? (x ? a / x * b : 0) : x;
  }
  return r;
}
SCB(gcd) { SCI_PRO; out[0] = sci_foldgcd(0, "gcd", nin, in, NULL); }
SCB(lcm) { SCI_PRO; out[0] = sci_foldgcd(1, "lcm", nin, in, NULL); }

/* ------------------------------------------------------------------ linear algebra */
static void sci_needsq(const char *fn, const OV *v) {
  if (v->r != v->c) oc_error("%s: Wrong type for input argument #1: Square matrix expected.", fn);
}
SCB(inv) {
  OV *v;
  SCI_PRO;
  sci_nargs("inv", nin, 1, 1);
  v = in[0];
  if (sci_israt(v) || SCI_ISPOLY(v)) {
    OV *r = SCI_ISPOLY(v) ? sci_rat_make(oc_ref(v), oc_alloc(OC_DOUBLE, v->r, v->c), NULL) : oc_ref(v);
    if (SCI_ISPOLY(v)) {
      OV *one = sci_filled("ones", 1, &v, 1, OC_DOUBLE);
      oc_unref(r);
      r = sci_rat_make(oc_ref(v), sci_topoly(one, v->pv), NULL);
      oc_unref(one);
    }
    out[0] = sci_rat_inv(r);
    oc_unref(r);
    return;
  }
  if (!SCI_NUM(v)) {
    if ((out[0] = sci_try_overload("inv", v, NULL))) return;
    oc_error("inv: Wrong type for input argument #1.");
  }
  sci_needsq("inv", v);
  if (oc_numel(v) == 0) {
    out[0] = oc_empty();
    return;
  }
  {
    OV *e = v->sp ? oc_sp_full(v) : oc_ref(v), *o[3] = {0};
    int i, sing = 0;
    oc_bi_lu(NULL, 1, &e, 3, o);
    for (i = 0; i < v->r; i++) sing |= o[1]->re[i * v->r + i] == 0 && !(o[1]->im && o[1]->im[i * v->r + i] != 0);
    if (sing) oc_error_id("sci:19", "inv: Problem is singular.");
    for (i = 0; i < 3; i++) oc_unref(o[i]);
    out[0] = sci_oct1(oc_bi_inv, 1, e, NULL, NULL);
    if (v->sp) {
      OV *s = oc_sp_from_dense(out[0]);
      oc_set(&out[0], s);
    }
    oc_unref(e);
  }
}
SCB(det) {
  SCI_PRO;
  sci_nargs("det", nin, 1, 1);
  if (sci_israt(in[0]) || SCI_ISPOLY(in[0])) {
    OV *r = oc_ref(in[0]), *d = NULL;
    if (SCI_ISPOLY(r)) {
      OV *one = sci_filled("ones", 1, in, 1, OC_DOUBLE);
      r = sci_rat_make(r, sci_topoly(one, in[0]->pv), NULL);
      oc_unref(one);
    }
    oc_unref(sci_rat_elim(r, &d));
    oc_unref(r);
    if (SCI_ISPOLY(in[0]) && sci_israt(d)) { /* the denominator is a constant */
      OV *q = sci_binary(OC_OP_EDIV, d->cell[1], oc_scalar(SCI_ISPOLY(d->cell[2]) ? d->cell[2]->cell[0]->re[0] : d->cell[2]->re[0]));
      oc_set(&d, q);
    }
    out[0] = d;
    return;
  }
  sci_needsq("det", in[0]);
  sci_via(oc_bi_det, "det", 1, in, 1, out);
}
SCB(spec) { /* [R, diagevals] = spec(A [, B]) */
  SCI_PRO;
  sci_nargs("spec", nin, 1, 2);
  sci_needsq("spec", in[0]);
  if (nout <= 1) {
    int sym = !in[0]->im;
    oc_idx i, j, n = in[0]->r;
    sci_via(oc_bi_eig, "spec", nin, in, 1, out);
    for (i = 0; sym && i < n; i++)
      for (j = 0; sym && j < i; j++) sym = in[0]->re[j * n + i] == in[0]->re[i * n + j];
    if ((!sym || nin > 1) && !out[0]->im) {
      out[0] = oc_unique(&out[0]);
      oc_make_complex(out[0]);
    }
    return;
  }
  sci_via(oc_bi_eig, "spec", nin, in, 2, out);
}
SCB(norm) { /* norm(x [, 1 | 2 | %inf | "fro" | "inf" | p]) */
  SCI_PRO;
  sci_nargs("norm", nin, 1, 2);
  if (oc_numel(in[0]) == 0) {
    out[0] = oc_scalar(0);
    return;
  }
  if (nin == 2 && SCI_NUM(in[1]) && in[1]->re[0] - in[1]->re[0] != 0) {
    OV *q[2];
    q[0] = in[0];
    q[1] = sci_str(in[1]->re[0] > 0 ? "inf" : "-inf");
    if (in[1]->re[0] > 0) sci_via(oc_bi_norm, "norm", 2, q, 1, out);
    else sci_via(oc_bi_norm, "norm", 2, in, 1, out);
    return;
  }
  sci_via(oc_bi_norm, "norm", nin, in, 1, out);
}
SCB(orth) { /* U itself, where Octave's orth returns -U */
  oc_idx i;
  SCI_PRO;
  sci_via(oc_bi_orth, "orth", nin, in, nout, out);
  for (i = 0; i < oc_numel(out[0]); i++) out[0]->re[i] = -out[0]->re[i];
}
SCB(svd) { SCI_PRO; sci_via(oc_bi_svd, "svd", nin, in, nout, out); if (nout > 3) out[3] = NULL; }
SCB(lu) { SCI_PRO; sci_via(oc_bi_lu, "lu", 1, in, nout < 2 ? 2 : nout, out); }
SCB(chol) { SCI_PRO; sci_via(oc_bi_chol, "chol", 1, in, 1, out); }
SCB(linsolve) { /* [x0, kerA] = linsolve(A, b): solutions of A * x + b = 0 */
  OV *mb;
  SCI_PRO;
  sci_nargs("linsolve", nin, 2, 3);
  mb = sci_unary(OC_OP_NEG, in[1]);
  out[0] = sci_oct1(oc_bi_mldivide, 2, in[0], mb, NULL);
  if (nout > 1) out[1] = sci_empty_norm(sci_oct1(oc_bi_null, 1, in[0], NULL, NULL));
  oc_unref(mb);
}
SCB(sparse) { /* sparse(A), sparse(ij, v [, mn]) */
  SCI_PRO;
  sci_nargs("sparse", nin, 1, 3);
  if (nin == 1) {
    out[0] = in[0]->sp ? oc_ref(in[0]) : sci_oct1(oc_bi_sparse, 1, in[0], NULL, NULL);
    return;
  } else {
    OV *ij = in[0], *v = in[1], *a[5];
    oc_idx n = oc_numel(v), i;
    int k, na = 3;
    if (oc_numel(ij) == 0) {
      double m0 = nin > 2 ? in[2]->re[0] : 0, n0 = nin > 2 ? in[2]->re[1] : 0;
      out[0] = sci_oct1(oc_bi_sparse, 2, oc_scalar(m0), oc_scalar(n0), NULL);
      return;
    }
    if (ij->c != 2 || ij->r != n) oc_error("sparse: Wrong size for input argument #1.");
    a[0] = oc_alloc(OC_DOUBLE, n, 1);
    a[1] = oc_alloc(OC_DOUBLE, n, 1);
    for (i = 0; i < n; i++) {
      a[0]->re[i] = ij->re[i];
      a[1]->re[i] = ij->re[n + i];
    }
    if (v->im) oc_error("sparse: complex sparse matrices are not supported by octc.");
    a[2] = oc_ref(v);
    if (nin > 2) {
      a[3] = oc_scalar(in[2]->re[0]);
      a[4] = oc_scalar(in[2]->re[1]);
      na = 5;
    }
    oc_bi_sparse(NULL, na, a, 1, out);
    for (k = 0; k < na; k++) oc_unref(a[k]);
  }
}
SCB(full) { SCI_PRO; out[0] = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]); }
SCB(spget) { /* [ij, v, mn] = spget(sp) */
  OV *s;
  oc_idx i, j, k = 0, n;
  SCI_PRO;
  s = in[0]->sp ? oc_ref(in[0]) : oc_sp_from_dense(in[0]);
  n = s->sp->nnz;
  { /* row by row, as Scilab stores them */
    OV *ij = n ? oc_alloc(OC_DOUBLE, n, 2) : oc_empty(), *v = n ? oc_alloc(OC_DOUBLE, n, 1) : oc_empty();
    for (i = 0; i < s->r; i++)
      for (j = 0; j < s->c; j++) {
        oc_idx p;
        for (p = s->sp->cp[j]; p < s->sp->cp[j + 1]; p++)
          if (s->sp->ri[p] == i) {
            ij->re[k] = (double)i + 1;
            ij->re[n + k] = (double)j + 1;
            v->re[k++] = s->sp->x[p];
          }
      }
    out[0] = ij;
    if (nout > 1) out[1] = v; else oc_unref(v);
    if (nout > 2) {
      out[2] = oc_alloc(OC_DOUBLE, 1, 2);
      out[2]->re[0] = (double)s->r;
      out[2]->re[1] = (double)s->c;
    }
  }
  oc_unref(s);
}

/* ------------------------------------------------------------------ numerical methods */
static void sci_swap2(OV *const *caps, int nin, OV **in, int nout, OV **out) { /* g(y, t) = f(t, y) */
  OV *a[2], *o[1] = {NULL};
  a[0] = in[1];
  a[1] = in[0];
  (void)nin;
  (void)nout;
  oc_call(caps[0], 2, a, 1, o);
  if (o[0] && o[0]->c != 1) {
    OV *t = oc_reshape(o[0], oc_numel(o[0]), 1);
    oc_set(&o[0], t);
  }
  out[0] = o[0];
}
SCB(ode) { /* y = ode([type,] y0, t0, t [, rtol [, atol]], f [, jac]) */
  int k = 0, disc = 0, kf;
  OV *y0, *t, *f, *g, *r;
  double t0;
  oc_idx i, n, m;
  SCI_PRO;
  if (nin && SCI_ISSTR(in[0])) {
    char *s = sci_sget(in[0], 0);
    disc = !strcmp(s, "discrete");
    if (!disc && strcmp(s, "rk") && strcmp(s, "rkf") && strcmp(s, "adams") && strcmp(s, "stiff") && strcmp(s, "fix"))
      oc_error("ode: the \"%s\" method is not supported by octc.", s);
    free(s);
    k = 1;
  }
  if (nin < k + 4) oc_error("ode: Wrong number of input arguments.");
  y0 = in[k];
  t0 = sci_argnum("ode", nin, in, k + 1);
  t = in[k + 2];
  for (kf = k + 3; kf < nin && SCI_NUM(in[kf]); kf++) {}
  f = sci_fnarg("ode", nin, in, kf);
  n = oc_numel(y0);
  m = oc_numel(t);
  if (disc) { /* y(k+1) = f(k, y(k)) */
    double kk;
    OV *y = oc_ref(y0);
    r = oc_alloc(OC_DOUBLE, y0->r, y0->c * m);
    for (i = 0, kk = t0; i < m; i++) {
      for (; kk < t->re[i]; kk++) {
        OV *a[2];
        a[0] = oc_scalar(kk);
        a[1] = y;
        oc_set(&y, sci_fcall1(f, 2, a));
        oc_unref(a[0]);
      }
      memcpy(r->re + i * n, y->re, sizeof(double) * (size_t)n);
    }
    out[0] = r;
    return;
  }
  g = oc_anon(sci_swap2, "", 1, &f);
  {
    OV *tt = oc_alloc(OC_DOUBLE, m + 1, 1), *yc = oc_reshape(y0, n, 1), *s, *a[3], *o[3] = {0};
    int same = m > 0 && t->re[0] == t0;
    tt->re[0] = t0;
    for (i = 0; i < m; i++) tt->re[i + 1] = t->re[i];
    if (same) { /* the first time is the initial time */
      for (i = 0; i < m; i++) tt->re[i] = t->re[i];
      tt->r = m;
    }
    a[0] = g;
    a[1] = yc;
    a[2] = tt;
    if (oc_numel(tt) > 1) {
      oc_bi_lsode(NULL, 3, a, 3, o);
      if (o[1] && o[1]->re[0] != 2) printf("WARNING: ode: integration stopped before the last time.\n");
      s = o[0];
    } else
      s = oc_reshape(yc, 1, n);
    r = oc_alloc(OC_DOUBLE, y0->r, y0->c * m);
    for (i = 0; i < m; i++) {
      oc_idx j, row = i + (same ? 0 : 1);
      for (j = 0; j < n; j++) r->re[i * n + j] = s->re[j * s->r + row];
    }
    out[0] = r;
  }
}
SCB(intg) { /* [v, err] = intg(a, b, f [, ea [, er]]) */
  OV *a[4], *f = sci_fnarg("intg", nin, in, 2), *o[4] = {0};
  SCI_PRO;
  a[0] = f;
  a[1] = in[0];
  a[2] = in[1];
  oc_bi_quad(NULL, 3, a, 4, o);
  out[0] = o[0];
  if (nout > 1) out[1] = o[3];
}
SCB(integrate) { /* the compiler turns the expression text into a function: integrate(f, name, a, b [, ea, er]) */
  OV *f, *b;
  oc_idx i;
  double x0;
  SCI_PRO;
  if (nin < 4) oc_error("integrate: Wrong number of input arguments: 4 to 6 expected.");
  if (in[0]->cls != OC_FUNC) oc_error("integrate: the expression must be a literal text in a compiled program.");
  f = in[0];
  x0 = sci_argnum("integrate", nin, in, 2);
  b = in[3];
  out[0] = oc_alloc(OC_DOUBLE, b->r, b->c);
  for (i = 0; i < oc_numel(b); i++) {
    OV *a[3], *o[1] = {NULL};
    a[0] = f;
    a[1] = oc_scalar(x0);
    a[2] = oc_scalar(b->re[i]);
    oc_bi_quad(NULL, 3, a, 1, o);
    out[0]->re[i] = o[0]->re[0];
  }
}
SCB(fminsearch) { /* [x, fval, exitflag] = fminsearch(f, x0 [, options]) */
  OV *a[2];
  SCI_PRO;
  a[0] = sci_fnarg("fminsearch", nin, in, 0);
  a[1] = in[1];
  oc_bi_fminsearch(NULL, 2, a, nout, out);
}
SCB(feval) { /* feval(x, f) and feval(x, y, f): f at every point of the grid */
  OV *f, *r = NULL;
  oc_idx i, j, m, n;
  SCI_PRO;
  sci_nargs("feval", nin, 2, 3);
  f = sci_fnarg("feval", nin, in, nin - 1);
  m = oc_numel(in[0]);
  n = nin == 3 ? oc_numel(in[1]) : 1;
  r = nin == 3 ? oc_alloc(OC_DOUBLE, m, n) : oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
  for (j = 0; j < n; j++)
    for (i = 0; i < m; i++) {
      OV *a[2], *y;
      a[0] = oc_scalar(in[0]->re[i]);
      if (nin == 3) a[1] = oc_scalar(in[1]->re[j]);
      y = sci_fcall1(f, nin - 1, a);
      if (y->im && !r->im) oc_make_complex(r);
      r->re[j * m + i] = y->re[0];
      if (y->im) r->im[j * m + i] = y->im[0];
      oc_unref(y);
      oc_unref(a[0]);
      if (nin == 3) oc_unref(a[1]);
    }
  out[0] = r;
  oc_unref(f);
}
SCB(fft) { /* fft(x [, sign]): one transform over a vector or a matrix (2-D), as in Scilab */
  double sg = nin > 1 ? sci_argnum("fft", nin, in, 1) : -1;
  int mat;
  SCI_PRO;
  mat = in[0]->r > 1 && in[0]->c > 1;
  if (oc_numel(in[0]) == 0) {
    out[0] = oc_empty();
    return;
  }
  sci_via(sg > 0 ? (mat ? oc_bi_ifft2 : oc_bi_ifft) : (mat ? oc_bi_fft2 : oc_bi_fft), "fft", 1, in, 1, out);
}
SCB(ifft) { SCI_PRO; sci_via(in[0]->r > 1 && in[0]->c > 1 ? oc_bi_ifft2 : oc_bi_ifft, "ifft", 1, in, 1, out); }
SCB(hypermat) {
  oc_idx d[OC_MAXDIMS], k, c = 1;
  OV *r;
  SCI_PRO;
  if (nin < 1) oc_error("hypermat: Wrong number of input arguments.");
  for (k = 0; k < oc_numel(in[0]) && k < OC_MAXDIMS; k++) d[k] = (oc_idx)in[0]->re[k];
  for (k = 1; k < oc_numel(in[0]); k++) c *= d[k];
  r = nin > 1 ? oc_reshape(in[1], d[0], c) : oc_alloc(OC_DOUBLE, d[0], c);
  r = oc_unique(&r);
  if (oc_numel(in[0]) > 2) oc_set_dims(r, (int)oc_numel(in[0]), d);
  out[0] = r;
}

/* ------------------------------------------------------------------ random numbers */
static double sci_rseed = 0, sci_rspare;
static int sci_rnormal = 0, sci_rhave = 0;
static double sci_urand(void) { /* Scilab's rand(): a linear congruential generator modulo 2^31 */
  uint64_t s = (uint64_t)sci_rseed;
  s = (s * 843314861u + 453816693u) & 0x7fffffffu;
  sci_rseed = (double)s;
  return (double)s / 2147483648.0;
}
static double sci_nrand(void) { /* polar method, both values of a pair are used */
  double a, b, t;
  if (sci_rhave) {
    sci_rhave = 0;
    return sci_rspare;
  }
  do {
    a = 2 * sci_urand() - 1;
    b = 2 * sci_urand() - 1;
    t = a * a + b * b;
  } while (t > 1);
  t = sqrt(-2 * log(t) / t);
  sci_rspare = b * t;
  sci_rhave = 1;
  return a * t;
}
SCB(rand) {
  oc_idx d[OC_MAXDIMS], i;
  int nd, normal = sci_rnormal;
  OV *r;
  SCI_PRO;
  if (nin && SCI_ISSTR(in[0])) {
    char *s = sci_sget(in[0], 0);
    if (s[0] == 's') {
      if (nin > 1) {
        sci_rseed = fabs(floor(sci_argnum("rand", nin, in, 1)));
        sci_rhave = 0;
      } else
        out[0] = oc_scalar(sci_rseed);
    } else if (s[0] == 'i')
      out[0] = sci_str(sci_rnormal ? "normal" : "uniform");
    else
      sci_rnormal = s[0] == 'n' || s[0] == 'g';
    free(s);
    return;
  }
  if (nin && SCI_ISSTR(in[nin - 1])) {
    char *s = sci_sget(in[nin - 1], 0);
    normal = s[0] == 'n' || s[0] == 'g';
    free(s);
    nin--;
  }
  nd = sci_argdims("rand", nin, in, d);
  r = oc_alloc_nd(OC_DOUBLE, nd, d);
  for (i = 0; i < oc_numel(r); i++) r->re[i] = normal ? sci_nrand() : sci_urand();
  out[0] = sci_empty_norm(r);
}
static uint32_t sci_mt[624];
static int sci_mti = 625;
static void sci_mtseed(uint32_t s) {
  sci_mt[0] = s;
  for (sci_mti = 1; sci_mti < 624; sci_mti++) sci_mt[sci_mti] = 1812433253u * (sci_mt[sci_mti - 1] ^ (sci_mt[sci_mti - 1] >> 30)) + (uint32_t)sci_mti;
}
static uint32_t sci_mtnext(void) {
  uint32_t y;
  if (sci_mti >= 624) {
    int k;
    if (sci_mti == 625) sci_mtseed(5489u);
    for (k = 0; k < 624; k++) {
      y = (sci_mt[k] & 0x80000000u) | (sci_mt[(k + 1) % 624] & 0x7fffffffu);
      sci_mt[k] = sci_mt[(k + 397) % 624] ^ (y >> 1) ^ (y & 1 ? 0x9908b0dfu : 0u);
    }
    sci_mti = 0;
  }
  y = sci_mt[sci_mti++];
  y ^= y >> 11;
  y ^= (y << 7) & 0x9d2c5680u;
  y ^= (y << 15) & 0xefc60000u;
  y ^= y >> 18;
  return y;
}
static double sci_ranf(void) { return (double)sci_mtnext() * 2.3283064365386963e-10; }
static double sci_ranp(void) { double u; do u = sci_ranf(); while (u <= 0); return u; }
static double sci_gnor(void) {
  double a, b, t;
  do {
    a = 2 * sci_ranf() - 1;
    b = 2 * sci_ranf() - 1;
    t = a * a + b * b;
  } while (t >= 1 || t == 0);
  return a * sqrt(-2 * log(t) / t);
}
static double sci_ggam(double a) { /* standard gamma, Marsaglia and Tsang */
  double d, c, x, v, u;
  if (a < 1) return sci_ggam(a + 1) * pow(sci_ranp(), 1 / a);
  d = a - 1.0 / 3;
  c = 1 / sqrt(9 * d);
  for (;;) {
    do {
      x = sci_gnor();
      v = 1 + c * x;
    } while (v <= 0);
    v = v * v * v;
    u = sci_ranp();
    if (log(u) < 0.5 * x * x + d - d * v + d * log(v)) return d * v;
  }
}
static double sci_guin(double a, double b) {
  double d = b - a + 1, lim = floor(4294967296.0 / d) * d, k;
  do k = (double)sci_mtnext(); while (k >= lim);
  return a + fmod(k, d);
}
static double sci_gpoi(double mu) {
  double n = 0;
  while (mu > 30) { /* split large means with a gamma variate */
    double m = floor(mu * 7 / 8), x = sci_ggam(m);
    if (x > mu) {
      double p = mu / x, c = 0, i;
      for (i = 1; i < m; i++) c += sci_ranf() < p;
      return n + c;
    }
    n += m;
    mu -= x;
  }
  {
    double l = exp(-mu), p = sci_ranp();
    while (p > l) {
      n++;
      p *= sci_ranp();
    }
  }
  return n;
}
SCB(grand) { /* grand(m, n, type, params...), grand(X, type, ...), grand("setsd", s), grand(n, "prm", v) */
  oc_idx dm[OC_MAXDIMS], i;
  int nd, k = 0;
  char *t;
  double a, b;
  OV *r;
  SCI_PRO;
  if (nin < 1) oc_error("grand: Wrong number of input arguments: At least 1 expected.");
  if (SCI_ISSTR(in[0])) {
    t = sci_sget(in[0], 0);
    if (!strcmp(t, "setsd")) sci_mtseed((uint32_t)sci_argnum("grand", nin, in, 1));
    else if (!strcmp(t, "getgen")) out[0] = sci_str("mt");
    else if (!strcmp(t, "phr2sd")) out[0] = oc_scalar(0);
    else if (!strcmp(t, "setgen")) {
      char *g = sci_argstr("grand", nin, in, 1);
      if (strcmp(g, "mt")) oc_error("grand: only the \"mt\" generator is supported by octc.");
      free(g);
    } else
      oc_error("grand: Wrong value for input argument #1: '%s' is not supported by octc.", t);
    free(t);
    return;
  }
  while (k < nin && !SCI_ISSTR(in[k])) k++;
  t = sci_argstr("grand", nin, in, k);
  if (!strcmp(t, "prm")) { /* grand(n, "prm", column): n random permutations */
    oc_idx n = (oc_idx)sci_argnum("grand", nin, in, 0), m = oc_numel(in[k + 1]), j;
    r = oc_alloc(OC_DOUBLE, m, n);
    for (j = 0; j < n; j++) {
      memcpy(r->re + j * m, in[k + 1]->re, sizeof(double) * (size_t)m);
      for (i = m - 1; i > 0; i--) {
        oc_idx q = (oc_idx)sci_guin(0, (double)i);
        double x = r->re[j * m + i];
        r->re[j * m + i] = r->re[j * m + q];
        r->re[j * m + q] = x;
      }
    }
    out[0] = r;
    return;
  }
  nd = sci_argdims("grand", k, in, dm);
  r = oc_alloc_nd(OC_DOUBLE, nd, dm);
  a = k + 1 < nin ? sci_argnum("grand", nin, in, k + 1) : 0;
  b = k + 2 < nin ? sci_argnum("grand", nin, in, k + 2) : 0;
  for (i = 0; i < oc_numel(r); i++) {
    double x = 0;
    if (!strcmp(t, "def")) x = sci_ranf();
    else if (!strcmp(t, "lgi")) x = (double)sci_mtnext();
    else if (!strcmp(t, "unf")) x = a + (b - a) * sci_ranf();
    else if (!strcmp(t, "uin")) x = sci_guin(a, b);
    else if (!strcmp(t, "nor")) x = a + b * sci_gnor();
    else if (!strcmp(t, "exp")) x = -a * log(sci_ranp());
    else if (!strcmp(t, "gam")) x = sci_ggam(a) / b;
    else if (!strcmp(t, "chi")) x = 2 * sci_ggam(a / 2);
    else if (!strcmp(t, "bet")) {
      double u = sci_ggam(a), v = sci_ggam(b);
      x = u / (u + v);
    } else if (!strcmp(t, "poi")) x = sci_gpoi(a);
    else if (!strcmp(t, "bin")) {
      double j;
      for (j = 0; j < a; j++) x += sci_ranf() < b;
    } else if (!strcmp(t, "geom")) x = a >= 1 ? 1 : ceil(log(sci_ranp()) / log1p(-a));
    else oc_error("grand: Wrong value for input argument #%d: '%s' is not supported by octc.", k + 1, t);
    r->re[i] = x;
  }
  free(t);
  out[0] = sci_empty_norm(r);
}

/* ------------------------------------------------------------------ adapters to Octave functions of the same meaning */
#define SCI_FN(name, sym)
#define SCI_OCT(name, fn) void sci_oa_##name(OV *const *caps, int nin, OV **in, int nout, OV **out) { \
    (void)caps; \
    if (nin && in[0]->sk) { \
      OV *r = sci_try_overload(#name, in[0], nin > 1 ? in[1] : NULL); \
      if (r) { out[0] = r; return; } \
    } \
    if (!nin && strcmp(#name, "pwd") && strcmp(#name, "getpid")) oc_error("%s: Wrong number of input argument(s): %d expected.", #name, 1); \
    sci_via(oc_bi_##fn, #name, nin, in, nout, out); \
    if (out[0] && !out[0]->sk) out[0] = sci_empty_norm(out[0]); \
  }
#include "sci_builtins.def"
#undef SCI_FN
#undef SCI_OCT

#if !defined(OCTC_GUI) || !OCTC_GUI /* with the GUI runtime these live in gui/gui_scilab.c */
#define SCI_NOGUI(sym, name) \
  void sym(OV *const *caps, int nin, OV **in, int nout, OV **out) { \
    (void)caps; (void)nin; (void)in; (void)nout; (void)out; \
    oc_error("%s: this program was built without graphics (--no-gui).", name); \
  }
#define SCI_GUI(name) SCI_NOGUI(sci_gui_##name, #name)
#define SCI_HG(name, sym) SCI_NOGUI(sci_hg_##sym, name)
#define SCI_HGA(name, sym)
#include "sci_gui.def"
#undef SCI_GUI
#undef SCI_HG
#undef SCI_HGA
#endif

#define SCI_FN(name, sym) {name, sci_bi_##sym},
#define SCI_OCT(name, fn) {#name, sci_oa_##name},
#define SCI_GUI(name)
#define SCI_HG(name, sym) {name, sci_hg_##sym},
#define SCI_HGA(name, sym) {name, sci_hg_##sym},
static const oc_builtin_entry sci_table[] = {
#include "sci_builtins.def"
#if defined(OCTC_GUI) && OCTC_GUI
#include "sci_gui.def"
#endif
};
#undef SCI_FN
#undef SCI_OCT
#undef SCI_GUI
#undef SCI_HG
#undef SCI_HGA
static int sci_bycmp(const void *a, const void *b) { return strcmp(((const oc_builtin_entry *)a)->name, ((const oc_builtin_entry *)b)->name); }
oc_fn sci_lookup_builtin(const char *name) {
  static oc_builtin_entry *s;
  oc_builtin_entry k, *h;
  const size_t n = sizeof sci_table / sizeof sci_table[0];
  if (!s) {
    s = (oc_builtin_entry *)oc_malloc(sizeof sci_table);
    memcpy(s, sci_table, sizeof sci_table);
    qsort(s, n, sizeof *s, sci_bycmp);
  }
  k.name = name;
  k.fn = NULL;
  h = (oc_builtin_entry *)bsearch(&k, s, n, sizeof *s, sci_bycmp);
  return h ? h->fn : NULL;
}
