/*
 * octrt_core.c - object management, errors, calls, display and formatted I/O.
 * SPDX-License-Identifier: MIT
 */
#include "octrt.h"

#include <ctype.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

/* ================================================================== */
/* Memory                                                              */
/* ================================================================== */
static OV *cr_freelist = NULL;

/* Checked size arithmetic (bug-hunt cross-cutting pattern): dimension
 * products are computed in signed oc_idx arithmetic, so an unchecked
 * product can wrap to a small/negative value and allocate a too-small
 * buffer. All sizes feeding an allocation go through these helpers. */
static OC_NORETURN void cr_nomem(size_t n) {
  /* a program can go on after a refused large request, but not without memory for the error itself */
  if (n && n < 65536) {
    fputs("error: out of memory\n", stderr);
    exit(1);
  }
  oc_error_id("Octave:bad-alloc", "out of memory or dimension too large for Octave's index type");
}
static int cr_mul_ok(oc_idx a, oc_idx b, oc_idx *out) {
  if (a < 0 || b < 0) return 0;
  if (a != 0 && b > INT64_MAX / a) return 0;
  *out = a * b;
  return 1;
}
static oc_idx cr_mul_or_err(oc_idx a, oc_idx b, const char *what) {
  oc_idx r;
  (void)what;
  if (!cr_mul_ok(a, b, &r)) cr_nomem(0);
  return r;
}
/* Checked double -> oc_idx cast: out-of-range, NaN and infinite values are
 * undefined behaviour when cast directly, so validate first. */
static int cr_dbl_to_idx(double d, oc_idx *out) {
  if (d != d || d < 1 || d >= 9.223372036854776e18 || d != floor(d)) return 0;
  *out = (oc_idx)d;
  return 1;
}

void *oc_malloc(size_t n) {
  void *p = malloc(n ? n : 1);
  if (!p) cr_nomem(n ? n : 1);
  return p;
}
void *oc_calloc(size_t n, size_t sz) {
  void *p = calloc(n ? n : 1, sz ? sz : 1);
  if (!p) cr_nomem(n > SIZE_MAX / (sz ? sz : 1) ? SIZE_MAX : n * sz + 1);
  return p;
}
void *oc_realloc(void *p, size_t n) {
  void *q = realloc(p, n ? n : 1);
  if (!q) cr_nomem(n ? n : 1);
  return q;
}
char *oc_strdup(const char *s) {
  size_t n = strlen(s);
  char *d = (char *)oc_malloc(n + 1);
  memcpy(d, s, n + 1);
  return d;
}

static OV *cr_newov(void) {
  OV *v;
  if (cr_freelist) {
    v = cr_freelist;
    cr_freelist = *(OV **)v;
  } else {
    v = (OV *)oc_malloc(sizeof(OV));
  }
  memset(v, 0, sizeof(OV));
  v->refc = 1;
  return v;
}

static void cr_free_func(OFunc *f) {
  int i;
  if (!f) return;
  for (i = 0; i < f->ncap; i++) oc_unref(f->caps[i]);
  free(f->caps);
  free(f->name);
  free(f->text);
  free(f);
}

static char *cr_err_msg; /* defined with the error machinery below */
/* onCleanup objects: a function handle whose release runs the stored function */
static void cr_oncleanup_fn(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  (void)caps; (void)nin; (void)in; (void)nout; (void)out;
}
static void cr_run_oncleanup(OFunc *f) {
  oc_try t;
  if (!f || f->ncap < 1 || !f->caps[0]) return;
  oc_try_push(&t);
  if (setjmp(t.jb) == 0) {
    oc_call(f->caps[0], 0, NULL, 0, NULL);
    oc_try_pop();
  } else {
    oc_try_caught(&t);
    fflush(stdout);
    fprintf(stderr, "warning: onCleanup: error caught while executing cleanup function:\n%s\n", cr_err_msg ? cr_err_msg : "");
  }
}
OCB(onCleanup) {
  OC_BI_PROLOGUE;
  oc_nargchk("onCleanup", nin, 1, 1);
  if (in[0]->cls != OC_FUNC) oc_error("onCleanup: argument must be a function handle");
  out[0] = oc_anon(cr_oncleanup_fn, "onCleanup", 1, in);
}

void oc_free(OV *v) {
  oc_idx i, n;
  if (!v) return;
  if (v->magic == 1) { v->refc = 1 << 30; return; } /* static colon */
  if (v->cls == OC_FUNC && v->f && v->f->fn == cr_oncleanup_fn) {
    OFunc *f = v->f;
    v->f = NULL; /* run once */
    v->refc = 1;
    cr_run_oncleanup(f);
    v->f = f;
  }
  if (v->sp) oc_sp_free(v->sp);
  n = oc_numel(v);
  if (v->re && v->re != v->sbuf) free(v->re);
  if (v->im && v->im != v->sbuf + 1) free(v->im);
  if (v->cls == OC_CELL && v->cell) {
    for (i = 0; i < n; i++) oc_unref(v->cell[i]);
    free(v->cell);
  }
  if (v->cls == OC_STRUCT || v->cls == OC_OBJECT) {
    oc_idx tot = (oc_idx)v->nf * n;
    for (i = 0; i < tot; i++) oc_unref(v->sv[i]);
    free(v->sv);
    for (i = 0; i < v->nf; i++) free(v->fn[i]);
    free(v->fn);
  }
  if (v->cls == OC_FUNC) cr_free_func(v->f);
  free(v->dims);
  *(OV **)v = cr_freelist;
  cr_freelist = v;
}

OV *oc_alloc(oc_class cls, oc_idx r, oc_idx c) {
  OV *v = cr_newov();
  oc_idx n;
  if (r < 0) r = 0;
  if (c < 0) c = 0;
  v->cls = (uint8_t)cls;
  v->r = r;
  v->c = c;
  n = cr_mul_or_err(r, c, "allocation");
  if (cls <= OC_UINT64) {
    if (n <= 1) {
      v->re = v->sbuf;
      v->sbuf[0] = 0;
      v->cap = 1;
    } else {
      v->re = (double *)oc_calloc((size_t)n, sizeof(double));
      v->cap = n;
    }
  } else if (cls == OC_CELL) {
    oc_idx i;
    v->cell = (OV **)oc_malloc(sizeof(OV *) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) v->cell[i] = oc_empty();
    v->cap = n;
  }
  return v;
}

/* ------------------------------------------------------------------ N-D shape */
static int cr_dims_valid(const OV *v) {
  oc_idx p = 1;
  int k;
  if (!v->dims || v->nd < 3 || v->dims[0] != v->r) return 0;
  for (k = 1; k < v->nd; k++) p *= v->dims[k];
  return p == v->c;
}
int oc_ndims(const OV *v) { return cr_dims_valid(v) ? v->nd : 2; }
oc_idx oc_dim(const OV *v, int k) {
  if (cr_dims_valid(v)) return k < v->nd ? v->dims[k] : 1;
  return k == 0 ? v->r : k == 1 ? v->c : 1;
}
int oc_get_dims(const OV *v, oc_idx *dims) {
  int k, nd = oc_ndims(v);
  for (k = 0; k < OC_MAXDIMS; k++) dims[k] = oc_dim(v, k);
  return nd;
}
void oc_set_dims(OV *v, int nd, const oc_idx *dims) {
  oc_idx c = 1;
  int k;
  while (nd > 2 && dims[nd - 1] == 1) nd--; /* trailing singletons are implicit */
  if (nd > OC_MAXDIMS) oc_error("arrays with more than %d dimensions are not supported", OC_MAXDIMS);
  for (k = 1; k < (nd < 2 ? 2 : nd); k++) c = cr_mul_or_err(c, k < nd ? dims[k] : 1, "array dimensions");
  v->r = nd >= 1 ? dims[0] : 1;
  v->c = nd >= 2 ? c : 1;
  free(v->dims);
  v->dims = NULL;
  v->nd = 0;
  if (nd > 2) {
    v->dims = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)nd);
    memcpy(v->dims, dims, sizeof(oc_idx) * (size_t)nd);
    v->nd = nd;
  }
}
void oc_copy_dims(OV *dst, const OV *src) {
  oc_idx d[OC_MAXDIMS];
  int nd;
  if (dst == src || oc_numel(dst) != oc_numel(src)) return;
  nd = oc_get_dims(src, d);
  oc_set_dims(dst, nd, d);
}
OV *oc_alloc_nd(oc_class cls, int nd, const oc_idx *dims) {
  oc_idx c = 1;
  int k;
  OV *v;
  for (k = 1; k < nd; k++) c = cr_mul_or_err(c, dims[k] < 0 ? 0 : dims[k], "array dimensions");
  v = oc_alloc(cls, nd >= 1 ? dims[0] : 1, nd >= 2 ? c : 1);
  if (nd > 2) oc_set_dims(v, nd, dims);
  return v;
}

OV *oc_alloc_cplx(oc_class cls, oc_idx r, oc_idx c) {
  OV *v = oc_alloc(cls, r, c);
  oc_make_complex(v);
  return v;
}

void oc_make_complex(OV *v) {
  oc_idx n = oc_numel(v);
  if (v->im) return;
  if (v->re == v->sbuf) {
    v->im = v->sbuf + 1;
    v->sbuf[1] = 0;
  } else {
    v->im = (double *)oc_calloc((size_t)(v->cap ? v->cap : (n ? n : 1)), sizeof(double));
  }
  v->cplx = 1;
}

void oc_narrow(OV *v) {
  oc_idx i, n;
  if (!v->im) return;
  n = oc_numel(v);
  for (i = 0; i < n; i++)
    if (v->im[i] != 0) return;
  if (v->im != v->sbuf + 1) free(v->im);
  v->im = NULL;
  v->cplx = 0;
}

void oc_ensure_cap(OV *v, oc_idx n) {
  oc_idx old = oc_numel(v), nc;
  if (n <= v->cap) return;
  nc = cr_mul_or_err(v->cap, 2, "array growth");
  if (nc < n) nc = n;
  if (nc < 4) nc = 4;
  if (v->cls <= OC_UINT64) {
    double *nre = (double *)oc_calloc((size_t)nc, sizeof(double));
    if (old) memcpy(nre, v->re, sizeof(double) * (size_t)old);
    if (v->re != v->sbuf) free(v->re);
    v->re = nre;
    if (v->im) {
      double *nim = (double *)oc_calloc((size_t)nc, sizeof(double));
      if (old) memcpy(nim, v->im, sizeof(double) * (size_t)old);
      if (v->im != v->sbuf + 1) free(v->im);
      v->im = nim;
    }
  } else if (v->cls == OC_CELL) {
    v->cell = (OV **)oc_realloc(v->cell, sizeof(OV *) * (size_t)nc);
  }
  v->cap = nc;
}

OV *oc_scalar(double x) {
  OV *v = cr_newov();
  v->cls = OC_DOUBLE;
  v->r = v->c = 1;
  v->re = v->sbuf;
  v->sbuf[0] = x;
  v->cap = 1;
  return v;
}
OV *oc_complex(double re, double im) {
  OV *v = oc_scalar(re);
  if (im != 0) {
    v->im = v->sbuf + 1;
    v->sbuf[1] = im;
    v->cplx = 1;
  }
  return v;
}
OV *oc_logical(int b) {
  OV *v = oc_scalar(b ? 1.0 : 0.0);
  v->cls = OC_LOGICAL;
  return v;
}
OV *oc_typed_scalar(oc_class cls, double x) {
  OV *v = oc_scalar(oc_saturate(cls, x));
  v->cls = (uint8_t)cls;
  return v;
}
OV *oc_empty(void) { return oc_alloc(OC_DOUBLE, 0, 0); }
OV *oc_null(int cls) {
  OV *v = oc_alloc((oc_class)cls, 0, 0);
  v->magic = OC_NULL_MAGIC;
  return v;
}

OV *oc_strn(const char *s, size_t n) {
  OV *v;
  size_t i;
  if (n == 0) return oc_alloc(OC_CHAR, 0, 0);
  v = oc_alloc(OC_CHAR, 1, (oc_idx)n);
  for (i = 0; i < n; i++) v->re[i] = (double)(unsigned char)s[i];
  return v;
}
OV *oc_str(const char *s) { return oc_strn(s, strlen(s)); }
OV *oc_str_dq(const char *s, size_t n) {
  OV *v = oc_strn(s, n);
  v->dq = 1;
  return v;
}
static void cr_quote(OV **slot, int dq, int cells) {
  OV *v = *slot;
  oc_idx i;
  if (!v) return;
  if (v->cls == OC_CHAR && v->dq != dq) {
    if (v->refc > 1) {
      *slot = oc_copy(v);
      oc_unref(v);
    }
    (*slot)->dq = (uint8_t)dq;
  } else if (v->cls == OC_CELL && cells) {
    for (i = 0; i < oc_numel(v); i++) {
      OV *e = v->cell[i];
      if (e->cls != OC_CELL && (e->cls != OC_CHAR || e->dq == dq)) continue;
      if (v->refc > 1) {
        *slot = oc_copy(v);
        oc_unref(v);
        v = *slot;
      }
      cr_quote(&v->cell[i], dq, 1);
    }
  }
}
void oc_quote_results(int mode, int nin, OV *const *in, int nout, OV **out) {
  int k, dq = mode == OC_Q_DQ;
  if (mode == OC_Q_ARG) {
    if (nin < 1 || in[0]->cls != OC_CHAR) return;
    dq = in[0]->dq;
  }
  for (k = 0; k < (nout > 1 ? nout : 1); k++) cr_quote(&out[k], dq, mode == OC_Q_SQ_ALL);
}
void oc_class_results(int mode, int nin, OV *const *in, int nout, OV **out) {
  int k, cls = OC_DOUBLE, first = mode == OC_C_SINGLE1 || mode == OC_C_FIRST1;
  for (k = 0; k < nin && !(first && k); k++) {
    if (in[k]->cls == OC_SINGLE) cls = OC_SINGLE;
    else if (cls == OC_DOUBLE && (mode == OC_C_ANY || mode == OC_C_FIRST1) && oc_isint_cls(in[k]->cls)) cls = in[k]->cls;
  }
  if (cls == OC_DOUBLE) return;
  for (k = 0; k < (nout > 1 && mode != OC_C_FIRST1 ? nout : 1); k++) {
    OV *v = out[k];
    if (!v || v->cls != OC_DOUBLE || v->sp) continue;
    out[k] = oc_convert(v, cls);
    oc_unref(v);
  }
}
OV *oc_like_single(OV *v, const OV *other) {
  return v->cls == OC_DOUBLE && other->cls == OC_SINGLE ? oc_convert(v, OC_SINGLE) : oc_ref(v);
}
OV *oc_charmat(int nrows, const char **rows) {
  size_t w = 0;
  int i;
  OV *v;
  for (i = 0; i < nrows; i++) {
    size_t l = strlen(rows[i]);
    if (l > w) w = l;
  }
  if (nrows == 0) return oc_alloc(OC_CHAR, 0, 0);
  v = oc_alloc(OC_CHAR, nrows, (oc_idx)w);
  for (i = 0; i < nrows; i++) {
    size_t l = strlen(rows[i]), k;
    for (k = 0; k < w; k++) v->re[i + (oc_idx)k * nrows] = k < l ? (double)(unsigned char)rows[i][k] : 32.0;
  }
  return v;
}
OV *oc_cell_new(oc_idx r, oc_idx c) { return oc_alloc(OC_CELL, r, c); }
OV *oc_struct_new(oc_idx r, oc_idx c) {
  OV *v = cr_newov();
  v->cls = OC_STRUCT;
  v->r = r < 0 ? 0 : r;
  v->c = c < 0 ? 0 : c;
  return v;
}

static OFunc *cr_func_dup(const OFunc *f) {
  OFunc *g = (OFunc *)oc_calloc(1, sizeof(OFunc));
  int i;
  if (!f) return g;
  g->fn = f->fn;
  g->name = f->name ? oc_strdup(f->name) : NULL;
  g->text = f->text ? oc_strdup(f->text) : NULL;
  g->ncap = f->ncap;
  if (f->ncap) {
    g->caps = (OV **)oc_malloc(sizeof(OV *) * (size_t)f->ncap);
    for (i = 0; i < f->ncap; i++) g->caps[i] = oc_ref(f->caps[i]);
  }
  return g;
}

OV *oc_copy(const OV *v) {
  OV *w;
  oc_idx n = oc_numel(v), i;
  if (v->cls == OC_OBJECT) return oc_obj_copy(v);
  if (v->sp) return oc_sp_copy(v);
  if (v->cls <= OC_UINT64) {
    w = v->im ? oc_alloc_cplx((oc_class)v->cls, v->r, v->c) : oc_alloc((oc_class)v->cls, v->r, v->c);
    if (n) memcpy(w->re, v->re, sizeof(double) * (size_t)n);
    if (v->im && n) memcpy(w->im, v->im, sizeof(double) * (size_t)n);
    w->dq = v->dq;
#ifdef OCTC_SCILAB
    w->sk = v->sk;
#endif
    oc_copy_dims(w, v);
    return w;
  }
  if (v->cls == OC_CELL) {
    w = cr_newov();
    w->cls = OC_CELL;
    w->r = v->r;
    w->c = v->c;
    w->cell = (OV **)oc_malloc(sizeof(OV *) * (size_t)(n ? n : 1));
    w->cap = n;
    for (i = 0; i < n; i++) w->cell[i] = oc_ref(v->cell[i]);
#ifdef OCTC_SCILAB
    w->sk = v->sk;
    memcpy(w->pv, v->pv, sizeof w->pv);
#endif
    oc_copy_dims(w, v);
    return w;
  }
  if (v->cls == OC_STRUCT) {
    oc_idx tot = (oc_idx)v->nf * n;
    w = oc_struct_new(v->r, v->c);
    w->nf = v->nf;
    w->fcap = v->nf;
    if (v->nf) {
      w->fn = (char **)oc_malloc(sizeof(char *) * (size_t)v->nf);
      for (i = 0; i < v->nf; i++) w->fn[i] = oc_strdup(v->fn[i]);
    }
    if (tot) {
      w->sv = (OV **)oc_malloc(sizeof(OV *) * (size_t)tot);
      for (i = 0; i < tot; i++) w->sv[i] = oc_ref(v->sv[i]);
    }
    oc_copy_dims(w, v);
    return w;
  }
  w = cr_newov();
  w->cls = OC_FUNC;
  w->r = w->c = 1;
  w->f = v->f ? cr_func_dup(v->f) : NULL; /* copying an empty handle stays empty */
  return w;
}

OV *oc_unique(OV **slot) {
  if (!*slot) *slot = oc_empty();
  else if ((*slot)->refc > 1) {
    OV *c = oc_copy(*slot);
    oc_unref(*slot);
    *slot = c;
  }
  return *slot;
}

static OV cr_colon_obj;
static int cr_colon_init = 0;
OV *oc_colon(void) {
  if (!cr_colon_init) {
    memset(&cr_colon_obj, 0, sizeof(cr_colon_obj));
    cr_colon_obj.cls = OC_CHAR;
    cr_colon_obj.r = cr_colon_obj.c = 1;
    cr_colon_obj.re = cr_colon_obj.sbuf;
    cr_colon_obj.sbuf[0] = ':';
    cr_colon_obj.cap = 1;
    cr_colon_obj.magic = 1;
    cr_colon_obj.refc = 1 << 30;
    cr_colon_init = 1;
  }
  return &cr_colon_obj;
}
OV *oc_magic_colon(void) { return oc_colon(); }

OV *oc_var(OV *v, const char *name) {
  if (!v) oc_undefined(name);
  v->refc++;
  return v;
}
void oc_undefined(const char *name) { oc_error_id("Octave:undefined-function", "'%s' undefined", name); }
/* in code compiled from a file Octave names the identifier's position */
void oc_undefined_at(const char *name, int line, int col) {
  if (line > 0) oc_error_id("Octave:undefined-function", "'%s' undefined near line %d, column %d", name, line, col);
  oc_undefined(name);
}
OV *oc_var_at(OV *v, const char *name, int line, int col) {
  if (!v) oc_undefined_at(name, line, col);
  v->refc++;
  return v;
}

/* ================================================================== */
/* Classes                                                             */
/* ================================================================== */
static const char *cr_class_names[] = {"double", "single", "logical", "char", "int8", "uint8", "int16", "uint16",
                                       "int32", "uint32", "int64", "uint64", "cell", "struct", "function_handle", "object"};
const char *oc_class_name(int cls) { return (cls >= 0 && cls <= OC_OBJECT) ? cr_class_names[cls] : "unknown"; }
int oc_class_from_name(const char *name) {
  int i;
  for (i = 0; i <= OC_FUNC; i++)
    if (strcmp(name, cr_class_names[i]) == 0) return i;
  return -1;
}
double oc_intmin(int cls) {
  switch (cls) {
  case OC_INT8: return -128.0;
  case OC_INT16: return -32768.0;
  case OC_INT32: return -2147483648.0;
  case OC_INT64: return -9223372036854775808.0;
  default: return 0.0;
  }
}
double oc_intmax(int cls) {
  switch (cls) {
  case OC_INT8: return 127.0;
  case OC_UINT8: return 255.0;
  case OC_INT16: return 32767.0;
  case OC_UINT16: return 65535.0;
  case OC_INT32: return 2147483647.0;
  case OC_UINT32: return 4294967295.0;
  case OC_INT64: return 9223372036854775807.0;
  case OC_UINT64: return 18446744073709551615.0;
  default: return 0.0;
  }
}
double oc_saturate(int cls, double x) {
  if (oc_isint_cls(cls)) {
    double lo = oc_intmin(cls), hi = oc_intmax(cls);
    if (x != x) return 0.0;
    x = oc_round(x);
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
  }
  if (cls == OC_SINGLE) return x != x ? x : (double)(float)x;
  if (cls == OC_LOGICAL) return x != 0 ? 1.0 : 0.0;
  return x;
}

/* ================================================================== */
/* Conversions                                                         */
/* ================================================================== */
double oc_to_double(const OV *v, const char *ctx) {
  if (!v) oc_error("%s: value is undefined", ctx ? ctx : "value");
  if (v->sp) { OV *f = oc_sp_full(v); double d = oc_to_double(f, ctx); oc_unref(f); return d; }
  if (v->cls > OC_UINT64) oc_error("%s: wrong type argument '%s'", ctx ? ctx : "value", oc_class_name(v->cls));
  if (oc_numel(v) < 1) oc_error("%s: argument must not be empty", ctx ? ctx : "value");
  return v->re[0];
}
oc_idx oc_to_index(const OV *v, const char *ctx) {
  double d = oc_to_double(v, ctx);
  oc_idx q;
  if (d != floor(d) || d < 1) oc_error("%s: index must be a positive integer", ctx ? ctx : "index");
  if (!cr_dbl_to_idx(d, &q)) oc_error("%s: index is too large", ctx ? ctx : "index");
  return q;
}
int oc_to_int(const OV *v, const char *ctx) {
  double d = oc_to_double(v, ctx);
  if (d != d) oc_error("%s: NaN is not a valid integer", ctx ? ctx : "value");
  if (d < (double)INT_MIN || d > (double)INT_MAX) oc_error("%s: integer is out of range", ctx ? ctx : "value");
  return (int)d;
}
char *oc_to_cstr(const OV *v) {
  oc_idx n = oc_numel(v), i, r, c, k = 0;
  char *s;
  if (v->cls > OC_UINT64) oc_error("expected a string value, found %s", oc_class_name(v->cls));
  s = (char *)oc_malloc((size_t)n + 1);
  for (r = 0; r < v->r; r++)
    for (c = 0; c < v->c; c++) s[k++] = (char)(int)v->re[r + c * v->r];
  (void)i;
  s[k] = 0;
  return s;
}
char *oc_row_cstr(const OV *v, oc_idx row) {
  oc_idx c;
  char *s = (char *)oc_malloc((size_t)v->c + 1);
  for (c = 0; c < v->c; c++) s[c] = (char)(int)v->re[row + c * v->r];
  s[v->c] = 0;
  return s;
}
int oc_istrue(const OV *v) {
  if (v->sp) return oc_sp_istrue(v);
  oc_idx n = oc_numel(v), i;
  if (v->cls > OC_UINT64) {
    if (v->cls == OC_CELL) oc_error("wrong type argument 'cell array'");
    oc_error("wrong type argument '%s'", oc_class_name(v->cls));
  }
  if (n == 0) return 0;
  if (v->cls == OC_DOUBLE || v->cls == OC_SINGLE)
    for (i = 0; i < n; i++)
      if (v->re[i] != v->re[i] || (v->im && v->im[i] != v->im[i])) oc_error("invalid conversion from NaN to logical");
  for (i = 0; i < n; i++) {
    if (v->re[i] == 0 && (!v->im || v->im[i] == 0)) return 0;
  }
  return 1;
}
int oc_istrue_sc(const OV *v, const char *op) {
  if (v->cls <= OC_UINT64 && oc_numel(v) == 0)
    oc_error("invalid conversion from empty value to real scalar");
  (void)op;
  return oc_istrue(v);
}

int oc_str_eq(const OV *v, const char *s) {
  oc_idx n, i;
  if (v->cls != OC_CHAR || (v->r > 1)) return 0;
  n = oc_numel(v);
  if ((size_t)n != strlen(s)) return 0;
  for (i = 0; i < n; i++)
    if ((int)v->re[i] != (unsigned char)s[i]) return 0;
  return 1;
}
int oc_str_ieq(const OV *v, const char *s) {
  oc_idx n, i;
  if (v->cls != OC_CHAR || (v->r > 1)) return 0;
  n = oc_numel(v);
  if ((size_t)n != strlen(s)) return 0;
  for (i = 0; i < n; i++)
    if (tolower((int)v->re[i]) != tolower((unsigned char)s[i])) return 0;
  return 1;
}

OV *oc_convert(const OV *v, int cls) {
  if (v->sp) return oc_sp_convert(v, cls);
  oc_idx n = oc_numel(v), i;
  OV *w;
  if (cls == OC_CELL || cls == OC_STRUCT || cls == OC_FUNC) {
    if (v->cls == cls) return oc_copy(v);
    oc_error("invalid conversion from %s to %s", oc_class_name(v->cls), oc_class_name(cls));
  }
  if (v->cls == OC_CELL) {
    if (cls == OC_CHAR) {
      /* char(cellstr) -> padded char matrix */
      const char **rows = (const char **)oc_malloc(sizeof(char *) * (size_t)(n ? n : 1));
      char **tmp = (char **)oc_malloc(sizeof(char *) * (size_t)(n ? n : 1));
      int k = 0;
      for (i = 0; i < n; i++) {
        OV *e = v->cell[i];
        oc_idx r;
        if (e->cls != OC_CHAR && !oc_isempty(e)) oc_error("char: wrong type argument 'cell array'");
        if (e->r <= 1) {
          tmp[k] = oc_row_cstr(e, 0);
          if (e->r == 0) tmp[k][0] = 0;
          rows[k] = tmp[k];
          k++;
        } else {
          for (r = 0; r < e->r; r++) {
            tmp = (char **)oc_realloc(tmp, sizeof(char *) * (size_t)(k + 1 + n));
            rows = (const char **)oc_realloc((void *)rows, sizeof(char *) * (size_t)(k + 1 + n));
            tmp[k] = oc_row_cstr(e, r);
            rows[k] = tmp[k];
            k++;
          }
        }
      }
      w = oc_charmat(k, rows);
      for (i = 0; i < k; i++) free(tmp[i]);
      free(tmp);
      free((void *)rows);
      return w;
    }
    oc_error("invalid conversion from cell array");
  }
  if (v->cls > OC_UINT64) oc_error("invalid conversion from %s to %s", oc_class_name(v->cls), oc_class_name(cls));
  w = oc_alloc((oc_class)cls, v->r, v->c); oc_copy_dims(w, v);
  if (cls == OC_LOGICAL) {
    if (v->im) oc_error("logical: complex values cannot be converted to logical");
    for (i = 0; i < n; i++) {
      if (v->re[i] != v->re[i]) {
        oc_unref(w);
        oc_error("invalid conversion from NaN to logical");
      }
      w->re[i] = v->re[i] != 0 ? 1.0 : 0.0;
    }
    return w;
  }
  for (i = 0; i < n; i++) w->re[i] = oc_saturate(cls, v->re[i]);
  if (v->im && (cls == OC_DOUBLE || cls == OC_SINGLE)) {
    oc_make_complex(w);
    for (i = 0; i < n; i++) w->im[i] = oc_saturate(cls, v->im[i]);
  }
  return w;
}

static int cr_field_order_eq(const OV *a, const OV *b, int *map) {
  int i;
  if (a->nf != b->nf) return 0;
  for (i = 0; i < a->nf; i++) {
    map[i] = oc_struct_findfield(b, a->fn[i]);
    if (map[i] < 0) return 0;
  }
  return 1;
}

int oc_isequal(const OV *a, const OV *b) {
  if (oc_ndims(a) != oc_ndims(b)) return 0;
  if (oc_ndims(a) > 2) {
    oc_idx da_[OC_MAXDIMS], db_[OC_MAXDIMS];
    int k_, nd_ = oc_get_dims(a, da_);
    oc_get_dims(b, db_);
    for (k_ = 0; k_ < nd_; k_++)
      if (da_[k_] != db_[k_]) return 0;
  }
  oc_idx n, i;
  if (a->cls == OC_OBJECT || b->cls == OC_OBJECT) {
    int f;
    if (a->cls != b->cls) return 0;
    if (a->f != b->f) return 0; /* different classes */
    /* Octave isequal compares property-wise for value AND handle classes */
    if (a->nf != b->nf) return 0;
    for (f = 0; f < a->nf; f++) {
      int bf = oc_struct_findfield(b, a->fn[f]);
      if (bf < 0) return 0;
      if (!oc_isequal(a->sv[f], b->sv[bf])) return 0;
    }
    return 1;
  }
  if (a->sp || b->sp) return oc_sp_isequal(a, b);
  if (a->r != b->r || a->c != b->c) return 0;
  n = oc_numel(a);
  if (oc_mixed_floats(a, b)) {
    for (i = 0; i < n; i++) {
      if ((float)a->re[i] != (float)b->re[i]) return 0;
      if ((float)(a->im ? a->im[i] : 0.0) != (float)(b->im ? b->im[i] : 0.0)) return 0;
    }
    return 1;
  }
  if (a->cls <= OC_UINT64 && b->cls <= OC_UINT64) {
    for (i = 0; i < n; i++) {
      if (a->re[i] != b->re[i]) return 0;
      if ((a->im ? a->im[i] : 0.0) != (b->im ? b->im[i] : 0.0)) return 0;
    }
    return 1;
  }
  if (a->cls != b->cls) return 0;
  if (a->cls == OC_CELL) {
    for (i = 0; i < n; i++)
      if (!oc_isequal(a->cell[i], b->cell[i])) return 0;
    return 1;
  }
  if (a->cls == OC_STRUCT) {
    int *map = (int *)oc_malloc(sizeof(int) * (size_t)(a->nf + 1));
    int f, ok = cr_field_order_eq(a, b, map);
    for (f = 0; ok && f < a->nf; f++)
      for (i = 0; ok && i < n; i++)
        if (!oc_isequal(a->sv[f * n + i], b->sv[map[f] * n + i])) ok = 0;
    free(map);
    return ok;
  }
  if (a->cls == OC_FUNC) {
    if (!a->f || !b->f) return a->f == b->f;
    return a->f->fn == b->f->fn;
  }
  return 0;
}

/* ================================================================== */
/* Errors, warnings, try/catch                                         */
/* ================================================================== */
static oc_try *cr_try_top = NULL;
static char *cr_err_msg = NULL;
static char *cr_err_id = NULL;

typedef struct {
  OV **f;
  int n;
  int pinned; /* frame captured by a nested-function handle: outlives its function */
} cr_frame;
static cr_frame *cr_frames = NULL;
static int cr_nframes = 0, cr_capframes = 0;

static char *cr_vformat(const char *fmt, va_list ap) {
  va_list ap2;
  int n;
  char *s;
  va_copy(ap2, ap);
  n = vsnprintf(NULL, 0, fmt, ap2);
  va_end(ap2);
  if (n < 0) n = 0;
  s = (char *)oc_malloc((size_t)n + 1);
  vsnprintf(s, (size_t)n + 1, fmt, ap);
  return s;
}

/* ---- traceback: the call stack captured when the current error was raised */
oc_tbf *oc_tb_top = NULL;
typedef struct {
  char *name;
  int line, col;
} cr_tbent;
static cr_tbent *cr_err_tb = NULL;
static int cr_err_ntb = 0;

static void cr_tb_clear(void) {
  int i;
  for (i = 0; i < cr_err_ntb; i++) free(cr_err_tb[i].name);
  free(cr_err_tb);
  cr_err_tb = NULL;
  cr_err_ntb = 0;
}
static void cr_tb_snapshot(void) {
  oc_tbf *f;
  int n = 0;
  cr_tb_clear();
  for (f = oc_tb_top; f; f = f->prev) n++;
  if (!n) return;
  cr_err_tb = (cr_tbent *)oc_malloc(sizeof(cr_tbent) * (size_t)n);
  for (f = oc_tb_top; f; f = f->prev, cr_err_ntb++) {
    cr_err_tb[cr_err_ntb].name = oc_strdup(f->name);
    cr_err_tb[cr_err_ntb].line = f->line;
    cr_err_tb[cr_err_ntb].col = f->col;
  }
}
static void cr_tb_print_live(FILE *o, const char *kind) {
  oc_tbf *f;
  if (!oc_tb_top) return;
  fprintf(o, "%s: called from\n", kind);
  for (f = oc_tb_top; f; f = f->prev)
    if (f->line > 0) fprintf(o, "    %s at line %d column %d\n", f->name, f->line, f->col);
    else fprintf(o, "    %s\n", f->name);
}
static void cr_tb_print_err(FILE *o) {
  int i;
  if (!cr_err_ntb) return;
  fprintf(o, "error: called from\n");
  for (i = 0; i < cr_err_ntb; i++)
    if (cr_err_tb[i].line > 0) fprintf(o, "    %s at line %d column %d\n", cr_err_tb[i].name, cr_err_tb[i].line, cr_err_tb[i].col);
    else fprintf(o, "    %s\n", cr_err_tb[i].name);
}

static void cr_set_error(const char *id, char *msg) {
  free(cr_err_msg);
  free(cr_err_id);
  cr_err_msg = msg;
  cr_err_id = oc_strdup(id ? id : "");
  cr_tb_snapshot();
}

/* an uncaught error: Octave prints the message and where it was raised; a message ending in a
 * newline is printed as it is, without the traceback */
static OC_NORETURN void cr_raise(void) {
  const char *m;
  size_t len;
  if (cr_try_top) longjmp(cr_try_top->jb, 1);
  fflush(stdout);
  m = cr_err_msg ? cr_err_msg : "unknown error";
#ifdef OCTC_SCILAB
  if (sci_aborting) sci_abort_exit();
  sci_error_report(m);
  fflush(stderr);
  exit(999);
#endif
  len = strlen(m);
  if (len && m[len - 1] == '\n') fprintf(stderr, "error: %s", m);
  else {
    fprintf(stderr, "error: %s\n", m);
    cr_tb_print_err(stderr);
  }
  fflush(stderr);
  exit(1);
}

void oc_error(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  cr_set_error("", cr_vformat(fmt, ap));
  va_end(ap);
  cr_raise();
}
void oc_error_id(const char *id, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  cr_set_error(id, cr_vformat(fmt, ap));
  va_end(ap);
  cr_raise();
}

void oc_throw_value(OV *err) {
  OV *m = NULL, *id = NULL;
  char *ms, *is;
  if (err->cls == OC_STRUCT && oc_numel(err) >= 1) {
    m = oc_struct_get(err, 0, "message");
    id = oc_struct_get(err, 0, "identifier");
  } else if (err->cls == OC_CHAR) {
    m = err;
  }
  ms = m && m->cls == OC_CHAR ? oc_to_cstr(m) : oc_strdup("unspecified error");
  is = id && id->cls == OC_CHAR ? oc_to_cstr(id) : oc_strdup("");
  cr_set_error(is, ms);
  free(is);
  /* rethrow(err) / error(err): the traceback is the one err.stack records, when it has one */
  if (err->cls == OC_STRUCT && oc_numel(err) >= 1) {
    OV *st = oc_struct_get(err, 0, "stack");
    if (st && st->cls == OC_STRUCT && oc_numel(st) > 0) {
      oc_idx i, n = oc_numel(st);
      cr_tb_clear();
      cr_err_tb = (cr_tbent *)oc_malloc(sizeof(cr_tbent) * (size_t)n);
      for (i = 0; i < n; i++) {
        OV *nm = oc_struct_get(st, i, "name"), *ln = oc_struct_get(st, i, "line"), *cl = oc_struct_get(st, i, "column");
        cr_err_tb[i].name = nm && nm->cls == OC_CHAR ? oc_to_cstr(nm) : oc_strdup("");
        cr_err_tb[i].line = ln && oc_numel(ln) == 1 && oc_hasdata_cls(ln->cls) ? (int)ln->re[0] : -1;
        cr_err_tb[i].col = cl && oc_numel(cl) == 1 && oc_hasdata_cls(cl->cls) ? (int)cl->re[0] : -1;
      }
      cr_err_ntb = (int)n;
    }
  }
  cr_raise();
}

void oc_rethrow_last(void) { cr_raise(); }

int oc_switch_match(OV *v, OV *c) {
  oc_idx i, n;
  if (c->cls == OC_CELL) {
    n = oc_numel(c);
    for (i = 0; i < n; i++)
      if (oc_switch_match(v, c->cell[i])) return 1;
    return 0;
  }
  if (v->cls == OC_CHAR || c->cls == OC_CHAR) {
    if (v->cls != OC_CHAR || c->cls != OC_CHAR) return 0;
    if (oc_numel(v) == 0 && oc_numel(c) == 0) return 1;
    return oc_isequal(v, c);
  }
  if (v->cls > OC_UINT64 || c->cls > OC_UINT64) return 0;
  if (oc_numel(c) == 0) return oc_numel(v) == 0;
  if (oc_numel(v) == 0) return 0;
  /* numeric: case value must equal the switch value (scalar comparison) */
  if (oc_numel(v) == 1 && !oc_mixed_floats(v, c)) return v->re[0] == c->re[0] && (v->im ? v->im[0] : 0.0) == (c->im ? c->im[0] : 0.0);
  if (oc_numel(v) == 1) return (float)v->re[0] == (float)c->re[0] && (float)(v->im ? v->im[0] : 0.0) == (float)(c->im ? c->im[0] : 0.0);
  return oc_isequal(v, c);
}

/* Warning states: "all" plus one entry per identifier, in the order they were set. As in Octave,
 * setting "all" forgets the individual entries, and "backtrace" is a separate switch. */
enum { CR_W_ON, CR_W_OFF, CR_W_ERROR };
typedef struct cr_wstate {
  char *id;
  int st;
  struct cr_wstate *next;
} cr_wstate;
static cr_wstate *cr_wlist = NULL;
static int cr_warn_all_off = 0;
static int cr_backtrace_off = 0;
static char *cr_last_warn = NULL, *cr_last_warn_id = NULL;

static void cr_warning_put(const char *id, int st) {
  cr_wstate **w = &cr_wlist;
  for (; *w; w = &(*w)->next)
    if (strcmp((*w)->id, id) == 0) {
      (*w)->st = st;
      return;
    }
  *w = (cr_wstate *)oc_calloc(1, sizeof(cr_wstate));
  (*w)->id = oc_strdup(id);
  (*w)->st = st;
}
/* the identifiers Octave starts with switched off */
static void cr_warning_init(void) {
  static const char *const ids[] = {"array-as-logical", "array-to-scalar", "array-to-vector", "imag-to-real",
                                    "language-extension", "missing-semicolon", "neg-dim-as-zero", "separator-insert",
                                    "single-quote-string", "str-to-num", "mixed-string-concat", "variable-switch-label"};
  static int done;
  size_t k;
  char id[64];
  if (done) return;
  done = 1;
  for (k = 0; k < sizeof ids / sizeof ids[0]; k++) {
    sprintf(id, "Octave:%s", ids[k]);
    cr_warning_put(id, CR_W_OFF);
  }
}
static int cr_warning_state(const char *id) {
  cr_wstate *w;
  cr_warning_init();
  if (id && *id)
    for (w = cr_wlist; w; w = w->next)
      if (strcmp(w->id, id) == 0) return w->st;
  return cr_warn_all_off ? CR_W_OFF : CR_W_ON;
}
static void cr_warning_set(const char *id, int st) {
  cr_warning_init();
  if (strcmp(id, "all") == 0) {
    while (cr_wlist) {
      cr_wstate *w = cr_wlist;
      cr_wlist = w->next;
      free(w->id);
      free(w);
    }
    cr_warn_all_off = st == CR_W_OFF;
  } else if (strcmp(id, "backtrace") == 0)
    cr_backtrace_off = st == CR_W_OFF;
  else
    cr_warning_put(id, st);
}

static void cr_set_last_warn(char *msg, const char *id) { /* takes msg over */
  char *nid = oc_strdup(id ? id : "");
  free(cr_last_warn);
  free(cr_last_warn_id);
  cr_last_warn = msg;
  cr_last_warn_id = nid;
}
static void cr_emit_warning(const char *id, char *msg) {
  int st = cr_warning_state(id);
  if (st == CR_W_OFF) { /* not shown, but lastwarn has it */
    cr_set_last_warn(msg, id);
    return;
  }
  if (st == CR_W_ERROR) oc_error_id(id, "%s", msg);
  fflush(stdout);
  fprintf(stderr, "warning: %s\n", msg);
  /* Octave follows a warning raised in a function or script with where it came from (unless
   * warning ("off", "backtrace")) and a blank line */
  if (oc_tb_top && !cr_backtrace_off) {
    cr_tb_print_live(stderr, "warning");
    fputc('\n', stderr);
  }
  fflush(stderr);
  cr_set_last_warn(msg, id);
}
void oc_warning(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  cr_emit_warning("", cr_vformat(fmt, ap));
  va_end(ap);
}
void oc_warning_id(const char *id, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  cr_emit_warning(id, cr_vformat(fmt, ap));
  va_end(ap);
}

void oc_try_push(oc_try *t) {
  t->prev = cr_try_top;
  t->fdepth = cr_nframes;
  t->tb = oc_tb_top;
  cr_try_top = t;
}
void oc_try_pop(void) {
  if (cr_try_top) cr_try_top = cr_try_top->prev;
}
void oc_try_caught(oc_try *t) {
  cr_try_top = t->prev;
  oc_tb_top = t->tb; /* the frames the error unwound are gone */
  while (cr_nframes > t->fdepth) {
    cr_frame *fr = &cr_frames[cr_nframes - 1];
    int i;
    if (!fr->pinned) {
      for (i = 0; i < fr->n; i++) oc_unref(fr->f[i]);
      free(fr->f);
    }
    cr_nframes--;
  }
}

OV *oc_lasterror(void) {
  OV *s = oc_struct_new(1, 1);
  OV *st;
  oc_struct_set(s, 0, "message", oc_str(cr_err_msg ? cr_err_msg : ""));
  oc_struct_set(s, 0, "identifier", oc_str(cr_err_id ? cr_err_id : ""));
  st = oc_struct_new(cr_err_ntb, 1);
  oc_struct_addfield(st, "file");
  oc_struct_addfield(st, "name");
  oc_struct_addfield(st, "line");
  oc_struct_addfield(st, "column");
  {
    int i;
    for (i = 0; i < cr_err_ntb; i++) {
      oc_struct_set(st, i, "file", oc_str(""));
      oc_struct_set(st, i, "name", oc_str(cr_err_tb[i].name));
      oc_struct_set(st, i, "line", oc_scalar(cr_err_tb[i].line > 0 ? cr_err_tb[i].line : -1));
      oc_struct_set(st, i, "column", oc_scalar(cr_err_tb[i].line > 0 ? cr_err_tb[i].col : -1));
    }
  }
  oc_struct_set(s, 0, "stack", st);
  return s;
}

OV **oc_frame_push(int n) {
  OV **f = (OV **)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(OV *));
  if (cr_nframes == cr_capframes) {
    cr_capframes = cr_capframes ? cr_capframes * 2 : 64;
    cr_frames = (cr_frame *)oc_realloc(cr_frames, sizeof(cr_frame) * (size_t)cr_capframes);
  }
  cr_frames[cr_nframes].f = f;
  cr_frames[cr_nframes].n = n;
  cr_frames[cr_nframes].pinned = 0;
  cr_nframes++;
  if (cr_nframes > 256 * 1024) oc_error("max_recursion_depth exceeded");
  return f;
}
void oc_frame_pop(OV **frame, int n) {
  int i;
  if (cr_nframes > 0 && cr_frames[cr_nframes - 1].f == frame && cr_frames[cr_nframes - 1].pinned) {
    cr_nframes--; /* captured by a nested-function handle: keep the variables alive */
    return;
  }
  for (i = 0; i < n; i++) oc_unref(frame[i]);
  free(frame);
  if (cr_nframes > 0) cr_nframes--;
}
void oc_frame_pin(OV **frame) {
  int i;
  for (i = cr_nframes - 1; i >= 0; i--)
    if (cr_frames[i].f == frame) {
      cr_frames[i].pinned = 1;
      return;
    }
}

/* ================================================================== */
/* Globals                                                             */
/* ================================================================== */
typedef struct cr_global {
  char *name;
  OV *val;
  struct cr_global *next;
} cr_global;
static cr_global *cr_globals = NULL;

OV **oc_global(const char *name) {
  cr_global *g;
  for (g = cr_globals; g; g = g->next)
    if (strcmp(g->name, name) == 0) return &g->val;
  g = (cr_global *)oc_calloc(1, sizeof(cr_global));
  g->name = oc_strdup(name);
  g->val = oc_empty();
  g->next = cr_globals;
  cr_globals = g;
  return &g->val;
}

/* ================================================================== */
/* Lists, calls, handles                                               */
/* ================================================================== */
void oc_list_push(oc_list *l, OV *v) {
  if (l->n == l->cap) {
    l->cap = l->cap ? l->cap * 2 : 8;
    l->v = (OV **)oc_realloc(l->v, sizeof(OV *) * (size_t)l->cap);
  }
  l->v[l->n++] = v;
}
void oc_list_push_cs(oc_list *l, int n, OV **v) {
  int i;
  for (i = 0; i < n; i++) oc_list_push(l, v[i]);
  free(v);
}
void oc_list_free(oc_list *l) {
  int i;
  for (i = 0; i < l->n; i++) oc_unref(l->v[i]);
  free(l->v);
  l->v = NULL;
  l->n = l->cap = 0;
}

typedef struct {
  const char *name;
  oc_fn fn;
} cr_fnent;
static cr_fnent *cr_userfns = NULL;
static int cr_nuser = 0, cr_capuser = 0;
static cr_fnent *cr_sorted_bi = NULL;

void oc_register_fn(const char *name, oc_fn f) {
  if (cr_nuser == cr_capuser) {
    cr_capuser = cr_capuser ? cr_capuser * 2 : 32;
    cr_userfns = (cr_fnent *)oc_realloc(cr_userfns, sizeof(cr_fnent) * (size_t)cr_capuser);
  }
  cr_userfns[cr_nuser].name = name;
  cr_userfns[cr_nuser].fn = f;
  cr_nuser++;
}
static int cr_fnent_cmp(const void *a, const void *b) {
  return strcmp(((const cr_fnent *)a)->name, ((const cr_fnent *)b)->name);
}
oc_fn oc_lookup_fn(const char *name) {
  int i;
  cr_fnent key, *hit;
  for (i = 0; i < cr_nuser; i++)
    if (strcmp(cr_userfns[i].name, name) == 0) return cr_userfns[i].fn;
#ifdef OCTC_SCILAB
  return sci_lookup_builtin(name);
#endif
  if (!cr_sorted_bi) {
    cr_sorted_bi = (cr_fnent *)oc_malloc(sizeof(cr_fnent) * (size_t)oc_builtin_count);
    for (i = 0; i < oc_builtin_count; i++) {
      cr_sorted_bi[i].name = oc_builtin_table[i].name;
      cr_sorted_bi[i].fn = oc_builtin_table[i].fn;
    }
    qsort(cr_sorted_bi, (size_t)oc_builtin_count, sizeof(cr_fnent), cr_fnent_cmp);
  }
  key.name = name;
  key.fn = NULL;
  hit = (cr_fnent *)bsearch(&key, cr_sorted_bi, (size_t)oc_builtin_count, sizeof(cr_fnent), cr_fnent_cmp);
  return hit ? hit->fn : NULL;
}

void oc_call(OV *fh, int nin, OV **in, int nout, OV **out) {
  if (!out) {
    /* Callers that discard results (callbacks, onCleanup) pass no output
     * array; builtins may still store an 'ans' value into out[0]. */
    OV *scratch[1] = {NULL};
    oc_call(fh, nin, in, 0, scratch);
    if (scratch[0]) oc_unref(scratch[0]);
    return;
  }
  if (!fh) oc_error("attempt to call an undefined value as a function");
  if (fh->cls == OC_FUNC) {
    if (!fh->f || !fh->f->fn) oc_error("attempt to call an empty function handle");
    fh->f->fn(fh->f->caps, nin, in, nout, out);
    return;
  }
  if (fh->cls == OC_CHAR) {
    char *nm = oc_to_cstr(fh);
    oc_fn f = oc_lookup_fn(nm);
    if (!f) {
      oc_error_id("Octave:undefined-function", "feval: function '%s' not found", nm);
    }
    free(nm);
    f(NULL, nin, in, nout, out);
    return;
  }
  oc_error("invalid use of a %s as a function", oc_class_name(fh->cls));
}

OV *oc_call1(oc_fn f, const char *name, int nin, OV **in) {
  OV *out[1] = {NULL};
  if (!f) oc_error("attempt to call undefined function '%s'", name);
  f(NULL, nin, in, 1, out);
  if (!out[0]) oc_error("value on right hand side of assignment undefined: %s did not return a value", name);
  return out[0];
}
void oc_calln(oc_fn f, const char *name, int nin, OV **in, int nout, OV **out) {
  int i;
  f(NULL, nin, in, nout, out);
  for (i = 0; i < nout; i++)
    if (!out[i]) oc_error("%s: element number %d undefined in return list", name, i + 1);
}
OV *oc_fhandle(oc_fn f, const char *name) {
  OV *v = cr_newov();
  v->cls = OC_FUNC;
  v->r = v->c = 1;
  v->f = (OFunc *)oc_calloc(1, sizeof(OFunc));
  v->f->fn = f;
  v->f->name = oc_strdup(name);
  return v;
}
OV *oc_anon(oc_fn f, const char *text, int ncap, OV **caps) {
  OV *v = cr_newov();
  int i;
  v->cls = OC_FUNC;
  v->r = v->c = 1;
  v->f = (OFunc *)oc_calloc(1, sizeof(OFunc));
  v->f->fn = f;
  v->f->text = oc_strdup(text);
  v->f->ncap = ncap;
  if (ncap) {
    v->f->caps = (OV **)oc_malloc(sizeof(OV *) * (size_t)ncap);
    for (i = 0; i < ncap; i++) v->f->caps[i] = oc_ref(caps[i]);
  }
  return v;
}
OV *oc_call_named(const char *name, int nin, OV **in) {
  oc_fn f = oc_lookup_fn(name);
  if (!f) oc_error_id("Octave:undefined-function", "'%s' undefined", name);
  return oc_call1(f, name, nin, in);
}
OV *oc_call_named_at(const char *name, int nin, OV **in, int line, int col) {
  oc_fn f = oc_lookup_fn(name);
  if (!f) oc_undefined_at(name, line, col);
  return oc_call1(f, name, nin, in);
}

/* ================================================================== */
/* Helpers                                                             */
/* ================================================================== */
void oc_nargchk(const char *fname, int nin, int lo, int hi) {
  if (nin < lo || (hi >= 0 && nin > hi)) oc_error("Invalid call to %s", fname);
}
void oc_nargoutchk(const char *fname, int nout, int hi) {
  if (nout > hi) oc_error("%s: function called with too many outputs", fname);
}
/* A dimension must be a finite integer; negatives are treated as zero
 * (Octave/MATLAB compatibility, per the zeros/ones documentation). */
static oc_idx cr_dim_value(const char *fname, double x) {
  if (x != x) oc_error("%s: NaN is invalid as size specification", fname);
  if (!isfinite(x)) oc_error("%s: Inf is invalid as size specification", fname);
  if (x != floor(x)) oc_error("%s: dimension must be an integer", fname);
  if (x >= 9.223372036854776e18) oc_error("%s: dimension is too large", fname);
  return x < 0 ? 0 : (oc_idx)x;
}
int oc_parse_dims_nd(const char *fname, int nin, OV **in, int *ndp, oc_idx *dims, int def_cls) {
  int cls = def_cls, n = nin, i, nd = 0;
  while (n > 0 && in[n - 1]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[n - 1]);
    int k = oc_class_from_name(s);
    free(s);
    if (n >= 2 && in[n - 2]->cls == OC_CHAR && oc_str_eq(in[n - 2], "like"))
      /* Octave: a char prototype for "like" is an error, even when the
       * string happens to be a class name (zeros(2,2,"like","double")) */
      oc_error("%s: invalid data type specified", fname);
    if (k < 0) oc_error("%s: invalid class name or dimension argument", fname);
    cls = k;
    n--;
  }
  if (n >= 2 && in[n - 2]->cls == OC_CHAR && oc_str_eq(in[n - 2], "like")) {
    if (in[n - 1]->cls == OC_STRUCT || in[n - 1]->cls == OC_CELL || in[n - 1]->cls == OC_FUNC)
      oc_error("%s: invalid data type specified", fname);
    cls = in[n - 1]->cls;
    n -= 2;
  }
  if (n == 0) {
    dims[0] = dims[1] = 1;
    nd = 2;
  } else if (n == 1) {
    OV *d = in[0];
    oc_idx k = oc_numel(d);
    if (d->cls > OC_UINT64) oc_error("%s: dimensions must be numeric", fname);
    if (k == 1) {
      double x = d->re[0];
      dims[0] = dims[1] = cr_dim_value(fname, x);
      nd = 2;
    } else if (k >= 2) {
      if (k > OC_MAXDIMS) oc_error("%s: too many dimensions", fname);
      for (i = 0; i < k; i++) dims[i] = cr_dim_value(fname, d->re[i]);
      nd = (int)k;
    } else {
      dims[0] = dims[1] = 0;
      nd = 2;
    }
  } else {
    if (n > OC_MAXDIMS) oc_error("%s: too many dimensions", fname);
    for (i = 0; i < n; i++) dims[i] = cr_dim_value(fname, oc_to_double(in[i], fname));
    nd = n;
  }
  while (nd > 2 && dims[nd - 1] == 1) nd--;
  *ndp = nd;
  return cls;
}

int oc_parse_dims(const char *fname, int nin, OV **in, oc_idx *r, oc_idx *c, int def_cls) {
  oc_idx d[OC_MAXDIMS];
  int nd, cls = oc_parse_dims_nd(fname, nin, in, &nd, d, def_cls), k;
  *r = d[0];
  *c = 1;
  for (k = 1; k < nd; k++) *c = cr_mul_or_err(*c, d[k], fname);
  return cls;
}
OV *oc_real_part(const OV *v) {
  OV *w;
  if (v->cls > OC_UINT64) oc_error("real: wrong type argument '%s'", oc_class_name(v->cls));
  w = oc_alloc(v->cls == OC_CHAR || v->cls == OC_LOGICAL ? OC_DOUBLE : (oc_class)v->cls, v->r, v->c); oc_copy_dims(w, v);
  if (oc_numel(v)) memcpy(w->re, v->re, sizeof(double) * (size_t)oc_numel(v));
  return w;
}
OV *oc_imag_part(const OV *v) {
  OV *w;
  if (v->cls > OC_UINT64) oc_error("imag: wrong type argument '%s'", oc_class_name(v->cls));
  w = oc_alloc(v->cls == OC_CHAR || v->cls == OC_LOGICAL ? OC_DOUBLE : (oc_class)v->cls, v->r, v->c); oc_copy_dims(w, v);
  if (v->im && oc_numel(v)) memcpy(w->re, v->im, sizeof(double) * (size_t)oc_numel(v));
  return w;
}
OV *oc_reshape(const OV *v, oc_idx r, oc_idx c) {
  OV *w;
  oc_idx prod;
  if (r < 0 || c < 0 || !cr_mul_ok(r, c, &prod) || prod != oc_numel(v))
    oc_error("reshape: can't reshape %s array to %lldx%lld array", oc_dims_str(v), (long long)r, (long long)c);
  w = oc_copy(v);
  if (w->cls == OC_STRUCT || w->cls == OC_CELL || w->cls <= OC_UINT64) {
    oc_idx d[2]; /* 2-D now, whatever v was */
    d[0] = r;
    d[1] = c;
    oc_set_dims(w, 2, d);
  }
  return w;
}
OV *oc_transpose(const OV *v, int conj) {
  OV *w;
  if (v->sp) return oc_sp_transpose(v, conj);
  oc_idx i, j, R = v->r, C = v->c;
  if (v->cls <= OC_UINT64) {
    w = v->im ? oc_alloc_cplx((oc_class)v->cls, C, R) : oc_alloc((oc_class)v->cls, C, R);
    for (j = 0; j < C; j++)
      for (i = 0; i < R; i++) {
        w->re[j + i * C] = v->re[i + j * R];
        if (v->im) w->im[j + i * C] = conj ? -v->im[i + j * R] : v->im[i + j * R];
      }
    w->dq = v->dq;
    return w;
  }
  if (v->cls == OC_CELL) {
    w = oc_copy(v);
    for (j = 0; j < C; j++)
      for (i = 0; i < R; i++) w->cell[j + i * C] = v->cell[i + j * R];
    w->r = C;
    w->c = R;
    return w;
  }
  if (v->cls == OC_STRUCT) {
    int f;
    w = oc_copy(v);
    for (f = 0; f < v->nf; f++)
      for (j = 0; j < C; j++)
        for (i = 0; i < R; i++) w->sv[f * R * C + j + i * C] = v->sv[f * R * C + i + j * R];
    w->r = C;
    w->c = R;
    return w;
  }
  return oc_copy(v);
}
OV *oc_index_cols(const OV *x, oc_idx col) {
  OV *w;
  if (x->sp) return oc_sp_index_cols(x, col);
  oc_idx i, R = x->r;
  if (x->cls <= OC_UINT64) {
    w = x->im ? oc_alloc_cplx((oc_class)x->cls, R, 1) : oc_alloc((oc_class)x->cls, R, 1);
    for (i = 0; i < R; i++) {
      w->re[i] = x->re[i + col * R];
      if (x->im) w->im[i] = x->im[i + col * R];
    }
    if (w->im) oc_narrow(w);
    return w;
  }
  if (x->cls == OC_CELL) {
    w = oc_cell_new(R, 1);
    for (i = 0; i < R; i++) oc_set(&w->cell[i], oc_ref(x->cell[i + col * R]));
    return w;
  }
  if (x->cls == OC_STRUCT) {
    int f;
    w = oc_struct_new(R, 1);
    for (f = 0; f < x->nf; f++) oc_struct_addfield(w, x->fn[f]);
    for (f = 0; f < x->nf; f++)
      for (i = 0; i < R; i++) oc_set(&w->sv[f * R + i], oc_ref(x->sv[f * oc_numel(x) + i + col * R]));
    return w;
  }
  return oc_copy(x);
}
OV *oc_cell_from_values(int n, OV **v, int row) {
  OV *c = row ? oc_cell_new(1, n) : oc_cell_new(n, 1);
  int i;
  for (i = 0; i < n; i++) oc_set(&c->cell[i], oc_ref(v[i]));
  return c;
}
int oc_dims_match(const OV *a, const OV *b) { return a->r == b->r && a->c == b->c; }
const char *oc_dims_str(const OV *v) {
  static char buf[4][160];
  static int k = 0;
  oc_idx d[OC_MAXDIMS];
  int nd = oc_get_dims(v, d), i;
  size_t m = 0;
  k = (k + 1) & 3;
  for (i = 0; i < nd && m < sizeof(buf[k]); i++)
    m += (size_t)snprintf(buf[k] + m, sizeof(buf[k]) - m, i ? "x%lld" : "%lld", (long long)d[i]);
  return buf[k];
}
/* wall-clock seconds since the Unix epoch, sub-second resolution (time, now, clock, tic) */
double oc_wall(void) {
#ifdef _WIN32
  typedef void(WINAPI * cr_ftfn)(LPFILETIME);
  static cr_ftfn fn = NULL;
  FILETIME ft;
  ULARGE_INTEGER u;
  if (!fn) { /* the precise clock exists from Windows 8; older headers do not declare it */
    FARPROC p = GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetSystemTimePreciseAsFileTime");
    fn = p ? (cr_ftfn)(void (*)(void))p : GetSystemTimeAsFileTime;
  }
  fn(&ft);
  u.LowPart = ft.dwLowDateTime;
  u.HighPart = ft.dwHighDateTime;
  return (double)(u.QuadPart - 116444736000000000ULL) / 1e7;
#else
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
#endif
}
/* monotonic seconds (GUI timing) */
double oc_now(void) {
#ifdef _WIN32
  LARGE_INTEGER f, c;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&c);
  return (double)c.QuadPart / (double)f.QuadPart;
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
#endif
}

/* ================================================================== */
/* String buffer                                                       */
/* ================================================================== */
typedef struct {
  char *s;
  size_t n, cap;
} cr_buf;
static void cr_bput(cr_buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    b->cap = (b->n + n + 1) * 2;
    b->s = (char *)oc_realloc(b->s, b->cap);
  }
  memcpy(b->s + b->n, s, n);
  b->n += n;
  b->s[b->n] = 0;
}
static void cr_bputs(cr_buf *b, const char *s) { cr_bput(b, s, strlen(s)); }
static void cr_bputc(cr_buf *b, char c) { cr_bput(b, &c, 1); }
static void cr_bprintf(cr_buf *b, const char *fmt, ...) {
  va_list ap;
  char *s;
  va_start(ap, fmt);
  s = cr_vformat(fmt, ap);
  va_end(ap);
  cr_bputs(b, s);
  free(s);
}
/* Normalize 3-digit exponents produced by some C runtimes ("1e+010"). */
static void cr_fix_exp(char *s) {
  char *e = strchr(s, 'e');
  if (!e) e = strchr(s, 'E');
  if (e && (e[1] == '+' || e[1] == '-') && e[2] == '0' && isdigit((unsigned char)e[3]) &&
      isdigit((unsigned char)e[4]) && !isdigit((unsigned char)e[5])) {
    memmove(e + 2, e + 3, strlen(e + 3) + 1);
  }
}

/* ================================================================== */
/* Display                                                             */
/* ================================================================== */
static int cr_prec = 5; /* output_precision: 5 (format short) or 16 (format long) */

typedef struct {
  int kind; /* 0 integer, 1 fixed, 2 exponent */
  int fw;   /* field width (including sign slot) */
  int rd;   /* digits after decimal point */
  int prec;
} cr_rfmt;

static int cr_ndig(double x) { return x == 0 ? 0 : (int)floor(log10(x)) + 1; }

static void cr_calc_fmt(const OV *v, int scalar, cr_rfmt *f) {
  oc_idx n = oc_numel(v), i;
  int all_int = 1, inf_nan = 0, any = 0;
  double mx = 0, mn = DBL_MAX;
  int prec = cr_prec;
  int pass;
  if (v->cls == OC_SINGLE && prec > 8) prec = 8;
  f->prec = prec;
  for (pass = 0; pass < (v->im ? 2 : 1); pass++) {
    const double *d = pass ? v->im : v->re;
    for (i = 0; i < n; i++) {
      double x = d[i];
      if (x != x) {
        inf_nan = 1;
        continue;
      }
      if (isinf(x)) {
        inf_nan = 1;
        all_int = 0;
        continue;
      }
      if (x != floor(x)) all_int = 0;
      x = fabs(x);
      any = 1;
      if (x > mx) mx = x;
      if (x < mn) mn = x;
    }
  }
  if (!any) mx = mn = 0;
  if (all_int) {
    int dg = cr_ndig(mx);
    f->kind = 0;
    f->rd = 0;
    if (scalar) {
      f->fw = dg + 1;
      if (dg > prec + 2) f->kind = 2;
    } else {
      f->fw = dg <= 0 ? 2 : dg + 1;
      if (inf_nan && f->fw < 4) f->fw = 4;
      if (dg + 1 > prec + 2) f->kind = 2;
    }
  } else {
    int xmax = cr_ndig(mx), xmin = cr_ndig(mn);
    int ldmax, rdmax, ldmin, rdmin, ld, rd;
    if (xmax > 0) { ldmax = xmax; rdmax = prec > xmax ? prec - xmax : prec; }
    else if (xmax < 0) { ldmax = 1; rdmax = prec > xmax ? prec - xmax : prec; }
    else { ldmax = 1; rdmax = prec > 1 ? prec - 1 : prec; }
    if (xmin > 0) { ldmin = xmin; rdmin = prec > xmin ? prec - xmin : prec; }
    else if (xmin < 0) { ldmin = 1; rdmin = prec > xmin ? prec - xmin : prec; }
    else { ldmin = 1; rdmin = prec > 1 ? prec - 1 : prec; }
    if (scalar && !v->im) { ld = ldmax; rd = rdmax; }
    else { ld = ldmax > ldmin ? ldmax : ldmin; rd = rdmax > rdmin ? rdmax : rdmin; }
    f->kind = 1;
    f->rd = rd;
    f->fw = 1 + ld + 1 + rd;
    if (inf_nan && f->fw < 4) f->fw = 4;
    if (v->magic == 2 && !scalar) f->fw++;
    if (ld + rd > prec + 2) f->kind = 2;
  }
  if (f->kind == 2) {
    f->fw = prec + 6;
    f->rd = prec - 1;
  }
}

static void cr_fmt_num(char *buf, size_t bs, double x, const cr_rfmt *f, int width) {
  if (x != x) snprintf(buf, bs, "%*s", oc_isna(x) && width < 3 ? 3 : width, oc_nan_name(x));
  else if (isinf(x)) snprintf(buf, bs, "%*s", width, x < 0 ? "-Inf" : "Inf");
  else if (f->kind == 0) snprintf(buf, bs, "%*.0f", width, x == 0 ? 0.0 : x);
  else if (x == 0) snprintf(buf, bs, "%*s", width, "0");
  else if (f->kind == 1) snprintf(buf, bs, "%*.*f", width, f->rd, x);
  else {
    snprintf(buf, bs, "%*.*e", width, f->rd, x);
    cr_fix_exp(buf);
  }
}

static void cr_pad(int n) {
  while (n-- > 0) putchar(' ');
}

/* width and iwidth: fields of the real and the imaginary part */
static void cr_fmt_cplx(char *buf, size_t bs, double re, double im, const cr_rfmt *f, int width, int iwidth) {
  char a[64], b[64];
  cr_rfmt fi = *f;
  cr_fmt_num(a, sizeof(a), re, f, width);
  cr_fmt_num(b, sizeof(b), fabs(im), &fi, iwidth);
  snprintf(buf, bs, "%s %c %si", a, (im < 0 || (im == 0 && signbit(im))) ? '-' : '+', b);
}

static void cr_int_str(char *buf, size_t bs, double x) {
  if (x == 0) x = 0;
  snprintf(buf, bs, "%.0f", x);
}

/* Print matrix rows of a numeric/logical value with indentation. */
static void cr_print_numeric_rows(const OV *v, int ind, int with_blank) {
  oc_idx R = v->r, C = v->c, i, j;
  char buf[128];
  if (v->cls == OC_LOGICAL || oc_isint_cls(v->cls) || v->cls == OC_CHAR) {
    int w = 1;
    for (i = 0; i < R * C; i++) {
      int l;
      cr_int_str(buf, sizeof(buf), v->re[i]);
      l = (int)strlen(buf);
      if (l > w) w = l;
    }
    for (i = 0; i < R; i++) {
      cr_pad(ind);
      for (j = 0; j < C; j++) {
        cr_int_str(buf, sizeof(buf), v->re[i + j * R]);
        printf("  %*s", w, buf);
      }
      putchar('\n');
    }
    if (with_blank) putchar('\n');
    return;
  }
  {
    cr_rfmt f;
    int colw, total = 80, per, chunk;
    oc_idx c0;
    cr_calc_fmt(v, 0, &f);
    if (v->im) {
      int iw = f.kind == 2 ? f.fw : f.fw - 1;
      colw = 2 + f.fw + 3 + iw + 1;
    } else {
      colw = 2 + f.fw;
    }
    per = total / colw;
    if (per < 1) per = 1;
    chunk = C > per;
    for (c0 = 0; c0 < C; c0 += per) {
      oc_idx c1 = c0 + per < C ? c0 + per : C;
      if (chunk) {
        cr_pad(ind);
        if (c1 - c0 == 1) printf(" Column %lld:\n\n", (long long)(c0 + 1));
        else if (c1 - c0 == 2 && c1 == C) printf(" Columns %lld and %lld:\n\n", (long long)(c0 + 1), (long long)c1);
        else printf(" Columns %lld through %lld:\n\n", (long long)(c0 + 1), (long long)c1);
      }
      for (i = 0; i < R; i++) {
        cr_pad(ind);
        for (j = c0; j < c1; j++) {
          if (v->im) {
            cr_fmt_cplx(buf, sizeof(buf), v->re[i + j * R], v->im[i + j * R], &f, f.fw, f.fw - 1);
          } else {
            cr_fmt_num(buf, sizeof(buf), v->re[i + j * R], &f, f.fw);
          }
          printf("  %s", buf);
        }
        putchar('\n');
      }
      if (with_blank || (chunk && c1 < C)) putchar('\n');
    }
  }
}

static void cr_scalar_str(char *buf, size_t bs, const OV *v) {
  if (v->cls == OC_LOGICAL || oc_isint_cls(v->cls) || v->cls == OC_CHAR) {
    cr_int_str(buf, bs, v->re[0]);
    return;
  }
  {
    cr_rfmt f;
    cr_calc_fmt(v, 1, &f);
    if (v->im) {
      cr_fmt_cplx(buf, bs, v->re[0], v->im[0], &f, f.fw, 0);
    } else {
      cr_fmt_num(buf, bs, v->re[0], &f, 0);
    }
  }
}

static void cr_print_charmat(const OV *v, int ind) {
  oc_idx i;
  for (i = 0; i < v->r; i++) {
    char *s = oc_row_cstr(v, i);
    cr_pad(ind);
    fputs(s, stdout);
    putchar('\n');
    free(s);
  }
}

static const char *cr_func_text(const OV *v) {
  return v->f->text ? v->f->text : (v->f->name ? v->f->name : "<function>");
}

/* N-D numeric/char/logical display: one "ans(:,:,k,...) =" block per page,
 * each formatted on its own like Octave. disp leaves out the blank line after the
 * last one (blank = 0). Returns 1 if v was handled. */
static int cr_print_nd_pages(OV *v, int ind, int blank) {
  oc_idx d[OC_MAXDIMS], cnt[OC_MAXDIMS], pages = 1, p, psz;
  int nd = oc_get_dims(v, d), k;
  if (nd <= 2 || v->cls == OC_CELL || v->cls == OC_STRUCT || v->cls == OC_FUNC || oc_numel(v) == 0) return 0;
  for (k = 2; k < nd; k++) {
    pages *= d[k];
    cnt[k] = 0;
  }
  psz = d[0] * d[1];
  for (p = 0; p < pages; p++) {
    OV *pg = v->im ? oc_alloc_cplx((oc_class)v->cls, d[0], d[1]) : oc_alloc((oc_class)v->cls, d[0], d[1]);
    char lbl[256];
    size_t m = 0;
    if (psz) memcpy(pg->re, v->re + p * psz, sizeof(double) * (size_t)psz);
    if (v->im && psz) memcpy(pg->im, v->im + p * psz, sizeof(double) * (size_t)psz);
    pg->dq = v->dq;
    m += (size_t)snprintf(lbl + m, sizeof lbl - m, "ans(:,:");
    for (k = 2; k < nd && m < sizeof lbl; k++) m += (size_t)snprintf(lbl + m, sizeof lbl - m, ",%lld", (long long)(cnt[k] + 1));
    if (m < sizeof lbl) snprintf(lbl + m, sizeof lbl - m, ")");
    cr_pad(ind);
    if (psz != 1 || pg->cls == OC_CHAR) printf("%s =\n\n", lbl);
    if (pg->cls == OC_CHAR) {
      cr_print_charmat(pg, ind);
      if (blank || p + 1 < pages) putchar('\n');
    } else if (psz == 1) {
      char buf[160];
      cr_scalar_str(buf, sizeof(buf), pg);
      printf("%s = %s\n", lbl, buf);
      if (blank && p + 1 == pages) putchar('\n');
    } else
      cr_print_numeric_rows(pg, ind, blank || p + 1 < pages);
    oc_unref(pg);
    for (k = 2; k < nd && ++cnt[k] == d[k]; k++) cnt[k] = 0;
  }
  return 1;
}

void oc_print_value(OV *v, const char *name, int ind) {  oc_idx n = oc_numel(v), i, j;
  char buf[160];
  if (v->sp) { oc_sp_print(v, name, 0); return; }
  switch (v->cls) {
  case OC_CELL:
    if (n == 0) {
      cr_pad(ind);
      printf("%s = {}(%s)\n", name, oc_dims_str(v));
      return;
    }
    if (oc_ndims(v) > 2) {
      cr_pad(ind);
      printf("%s = {%s Cell Array}\n", name, oc_dims_str(v));
      return;
    }
    cr_pad(ind);
    printf("%s =\n", name);
    cr_pad(ind);
    printf("{\n");
    for (j = 0; j < v->c; j++)
      for (i = 0; i < v->r; i++) {
        char nm[64];
        snprintf(nm, sizeof(nm), "[%lld,%lld]", (long long)(i + 1), (long long)(j + 1));
        oc_print_value(v->cell[i + j * v->r], nm, ind + 2);
      }
    cr_pad(ind);
    printf("}\n");
    if (ind == 0 || 1) putchar('\n');
    return;
  case OC_STRUCT:
    if (n == 1) {
      int f;
      cr_pad(ind);
      printf("%s =\n\n", name);
      cr_pad(ind + 2);
      printf("scalar structure containing the fields:\n\n");
      for (f = 0; f < v->nf; f++) oc_print_value(v->sv[f], v->fn[f], ind + 4);
      putchar('\n');
    } else {
      int f;
      cr_pad(ind);
      printf("%s =\n\n", name);
      cr_pad(ind + 2);
      printf("%s struct array ", oc_dims_str(v));
      if (v->nf == 0) {
        printf("with no fields\n");
      } else {
        printf("containing the fields:\n\n");
        for (f = 0; f < v->nf; f++) {
          cr_pad(ind + 4);
          printf("%s\n", v->fn[f]);
        }
      }
      putchar('\n');
    }
    return;
  case OC_OBJECT:
    oc_obj_print(v, name, ind);
    return;
  case OC_FUNC:
    cr_pad(ind);
    if (v->f->text) printf("%s =\n\n%s\n\n", name, v->f->text);
    else printf("%s = @%s\n", name, v->f->name);
    return;
  case OC_CHAR:
    if (oc_ndims(v) > 2 && n > 0) {
      cr_pad(ind);
      printf("%s =\n\n", name);
      cr_print_nd_pages(v, ind, 1);
      return;
    }
    if (v->r == 1 || n == 0) {
      char *s = n ? oc_row_cstr(v, 0) : oc_strdup("");
      cr_pad(ind);
      if (v->r > 1 || v->c > 1 || n == 1 || n == 0) printf("%s = %s\n", name, s);
      free(s);
      return;
    }
    cr_pad(ind);
    printf("%s =\n\n", name);
    cr_print_charmat(v, ind);
    putchar('\n');
    return;
  default:
    break;
  }
  if (n == 0) {
    cr_pad(ind);
    printf("%s = [](%s)\n", name, oc_dims_str(v));
    return;
  }
  if (n == 1) {
    cr_scalar_str(buf, sizeof(buf), v);
    cr_pad(ind);
    printf("%s = %s\n", name, buf);
    return;
  }
  cr_pad(ind);
  printf("%s =\n\n", name);
  if (cr_print_nd_pages(v, ind, 1)) return;
  if (v->magic == 3) printf("Diagonal Matrix\n\n");
  cr_print_numeric_rows(v, ind, 1);
}

void oc_display(OV *v, const char *name) { oc_print_value(v, name, 0); }

void oc_disp(OV *v) {
  oc_idx n = oc_numel(v), i, j;
  char buf[160];
  if (v->sp) { oc_sp_print(v, NULL, 1); return; }
  if (n == 0 && v->cls <= OC_UINT64 && v->cls != OC_CHAR) {
    printf("[](%s)\n", oc_dims_str(v));
    return;
  }
  switch (v->cls) {
  case OC_CHAR:
    if (n == 0) {
      putchar('\n');
      return;
    }
    if (!cr_print_nd_pages(v, 0, 0)) cr_print_charmat(v, 0);
    return;
  case OC_CELL:
    if (n == 0) {
      printf("{}(%s)\n", oc_dims_str(v));
      return;
    }
    if (oc_ndims(v) > 2) {
      printf("{%s Cell Array}\n", oc_dims_str(v));
      return;
    }
    printf("{\n");
    for (j = 0; j < v->c; j++)
      for (i = 0; i < v->r; i++) {
        char nm[64];
        snprintf(nm, sizeof(nm), "[%lld,%lld]", (long long)(i + 1), (long long)(j + 1));
        oc_print_value(v->cell[i + j * v->r], nm, 2);
      }
    printf("}\n");
    return;
  case OC_STRUCT: {
    int f;
    if (n == 1) {
      for (f = 0; f < v->nf; f++) oc_print_value(v->sv[f], v->fn[f], 4);
    } else {
      printf("  %s struct array containing the fields:\n\n", oc_dims_str(v));
      for (f = 0; f < v->nf; f++) printf("    %s\n", v->fn[f]);
    }
    return;
  }
  case OC_OBJECT:
    oc_obj_disp(v);
    return;
  case OC_FUNC:
    printf("%s%s\n", v->f->text ? "" : "@", v->f->text ? v->f->text : v->f->name);
    return;
  default:
    break;
  }
  if (n == 0) return;
  if (cr_print_nd_pages(v, 0, 0)) return;
  if (n == 1) {
    cr_scalar_str(buf, sizeof(buf), v);
    printf("%s\n", buf);
    return;
  }
  if (v->magic == 3) printf("Diagonal Matrix\n\n");
  cr_print_numeric_rows(v, 0, 0);
}

/* ================================================================== */
/* printf engine                                                       */
/* ================================================================== */
char *oc_do_escapes(const char *s, size_t n, size_t *outlen) {
  char *o = (char *)oc_malloc(n + 1);
  size_t i, k = 0;
  for (i = 0; i < n; i++) {
    char ch = s[i];
    if (ch != '\\' || i + 1 >= n) {
      o[k++] = ch;
      continue;
    }
    ch = s[++i];
    switch (ch) {
    case 'n': o[k++] = '\n'; break;
    case 't': o[k++] = '\t'; break;
    case 'r': o[k++] = '\r'; break;
    case 'a': o[k++] = '\a'; break;
    case 'b': o[k++] = '\b'; break;
    case 'f': o[k++] = '\f'; break;
    case 'v': o[k++] = '\v'; break;
    case '\\': o[k++] = '\\'; break;
    case '"': o[k++] = '"'; break;
    case '\'': o[k++] = '\''; break;
    case 'x': {
      int val = 0, d = 0;
      while (d < 2 && i + 1 < n && isxdigit((unsigned char)s[i + 1])) {
        char h = s[++i];
        val = val * 16 + (isdigit((unsigned char)h) ? h - '0' : (tolower((unsigned char)h) - 'a' + 10));
        d++;
      }
      o[k++] = (char)val;
      break;
    }
    default:
      if (ch >= '0' && ch <= '7') {
        int val = ch - '0', d = 1;
        while (d < 3 && i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '7') {
          val = val * 8 + (s[++i] - '0');
          d++;
        }
        o[k++] = (char)val;
      } else {
        o[k++] = '\\';
        o[k++] = ch;
      }
    }
  }
  o[k] = 0;
  if (outlen) *outlen = k;
  return o;
}

typedef struct {
  int nargs;
  OV **args;
  int ai;      /* current argument */
  oc_idx ei;   /* element within current argument */
  oc_idx total;/* total elements remaining (approx check) */
} cr_pfdata;

static int cr_pf_has(cr_pfdata *d) {
  while (d->ai < d->nargs) {
    OV *a = d->args[d->ai];
    if (d->ei < oc_numel(a)) return 1;
    if (oc_numel(a) == 0 && d->ei == 0) return 1; /* an empty argument consumes one conversion */
    d->ai++;
    d->ei = 0;
  }
  return 0;
}

/* Fetch next element. If want_str and current arg is char at element 0,
 * returns whole string via *str (malloc'd). */
static int cr_pf_next(cr_pfdata *d, int want_str, double *val, char **str) {
  OV *a;
  if (!cr_pf_has(d)) return 0;
  a = d->args[d->ai];
  if (oc_numel(a) == 0) {
    d->ai++;
    d->ei = 0;
    *str = NULL;
    return 4;
  }
  if (a->cls > OC_UINT64) {
    oc_error("printf: wrong type argument '%s'", a->cls == OC_CELL ? "cell array" : oc_class_name(a->cls));
  }
  if (want_str) {
    /* Octave printf_value_cache: %s takes the rest of a char value, or the
       longest run of integers 0..255 of a numeric value, as one string */
    oc_idx k, n = oc_numel(a), e = d->ei;
    if (a->cls != OC_CHAR)
      while (e < n && a->re[e] == floor(a->re[e]) && a->re[e] >= 0 && a->re[e] <= 255) e++;
    else e = n;
    if (e > d->ei) {
      *str = (char *)oc_malloc((size_t)(e - d->ei) + 1);
      for (k = d->ei; k < e; k++) (*str)[k - d->ei] = (char)(int)a->re[k]; /* column-major */
      (*str)[e - d->ei] = 0;
      d->ei = e;
      return 2;
    }
  }
  *val = a->re[d->ei++];
  *str = NULL;
  return a->cls == OC_CHAR ? 3 : 1;
}

/* Format with a dynamically sized buffer (no fixed-size truncation). */
static char *cr_pf_vformat(const char *spec, va_list ap) {
  va_list aq;
  int need;
  char *out;
  va_copy(aq, ap);
  need = vsnprintf(NULL, 0, spec, aq);
  va_end(aq);
  if (need < 0) return oc_strdup("");
  out = (char *)oc_malloc((size_t)need + 1);
  va_copy(aq, ap);
  vsnprintf(out, (size_t)need + 1, spec, aq);
  va_end(aq);
  return out;
}
static char *cr_pf_format(const char *spec, ...) {
  va_list ap;
  char *out;
  va_start(ap, spec);
  out = cr_pf_vformat(spec, ap);
  va_end(ap);
  return out;
}
static void cr_pf_emit_fmt(cr_buf *b, const char *spec, ...) {
  va_list ap;
  char *out;
  va_start(ap, spec);
  out = cr_pf_vformat(spec, ap);
  va_end(ap);
  cr_bputs(b, out);
  free(out);
}
/* A '*' width/precision argument: Octave requires an integer in
 * [0, INT_MAX] and errors otherwise. */
static int cr_pf_int(double v, const char *what) {
  if (v != v || v < 0 || v > 2147483647.0)
    oc_error("sprintf: invalid %s, must be integer >= 0 and <= INT_MAX", what);
  return (int)v;
}

static void cr_pf_emit_num(cr_buf *b, const char *flags, int width, int prec, char conv, double x) {
  char spec[64];
  int isint = (x == floor(x)) && fabs(x) < 9.2e18;
  if (x != x || isinf(x)) {
    int plus = strchr(flags, '+') != NULL;
    const char *t = oc_isna(x) ? "NA" : x != x ? (plus ? "+NaN" : "NaN") : x < 0 ? "-Inf" : plus ? "+Inf" : "Inf";
    snprintf(spec, sizeof(spec), "%%%s%s*s", strchr(flags, '-') ? "-" : "", "");
    cr_pf_emit_fmt(b, spec, width, t);
    return;
  }
  switch (conv) {
  case 'd':
  case 'i':
  case 'u':
  case 'c':
    if (!isint) {
      /* Octave switches non-integer values of integer conversions to %f/%g */
      if (prec >= 0) {
        char *out;
        snprintf(spec, sizeof(spec), "%%%s*.*f", flags);
        out = cr_pf_format(spec, width, prec, x);
        cr_fix_exp(out);
        cr_bputs(b, out);
        free(out);
      } else {
        char *out;
        snprintf(spec, sizeof(spec), "%%%s*g", flags);
        out = cr_pf_format(spec, width, x);
        cr_fix_exp(out);
        cr_bputs(b, out);
        free(out);
      }
    } else if (conv == 'c') {
      snprintf(spec, sizeof(spec), "%%%s*c", flags);
      cr_pf_emit_fmt(b, spec, width, (int)x);
    } else if (prec < 0) {
      snprintf(spec, sizeof(spec), "%%%s*lld", flags);
      cr_pf_emit_fmt(b, spec, width, (long long)x);
    } else {
      snprintf(spec, sizeof(spec), "%%%s*.*lld", flags);
      cr_pf_emit_fmt(b, spec, width, prec, (long long)x);
    }
    break;
  case 'x':
  case 'X':
  case 'o':
    if (!isint || x < 0) {
      char *out;
      snprintf(spec, sizeof(spec), "%%%s*g", flags);
      out = cr_pf_format(spec, width, x);
      cr_fix_exp(out);
      cr_bputs(b, out);
      free(out);
    } else if (prec < 0) {
      snprintf(spec, sizeof(spec), "%%%s*ll%c", flags, conv);
      cr_pf_emit_fmt(b, spec, width, (unsigned long long)x);
    } else {
      snprintf(spec, sizeof(spec), "%%%s*.*ll%c", flags, conv);
      cr_pf_emit_fmt(b, spec, width, prec, (unsigned long long)x);
    }
    break;
  default: /* f F e E g G a */
    {
      char *out;
      snprintf(spec, sizeof(spec), "%%%s*.*%c", flags, conv);
      out = cr_pf_format(spec, width, prec < 0 ? 6 : prec, x);
      cr_fix_exp(out);
      cr_bputs(b, out);
      free(out);
    }
    break;
  }
}

char *oc_format(OV *fmtv, int nargs, OV **args, size_t *len) {
  cr_buf b = {NULL, 0, 0};
  char *fmt;
  size_t flen;
  cr_pfdata d;
  if (fmtv->cls != OC_CHAR) {
    if (fmtv->cls <= OC_UINT64 && oc_numel(fmtv) == 0) fmtv = NULL;
    else oc_error("printf: format TEMPLATE must be a string");
  }
  {
    char *raw = fmtv ? oc_to_cstr(fmtv) : oc_strdup("");
    size_t rl = strlen(raw);
    if (fmtv && !fmtv->dq) {
      fmt = oc_do_escapes(raw, rl, &flen);
      free(raw);
    } else {
      fmt = raw;
      flen = rl;
    }
  }
  d.nargs = nargs;
  d.args = args;
  d.ai = 0;
  d.ei = 0;
  d.total = 0;
  cr_bputs(&b, "");
  for (;;) {
    size_t p = 0;
    int consumed = 0, stop = 0, nconv = 0;
    while (p < flen && !stop) {
      char ch = fmt[p];
      if (ch != '%') {
        cr_bputc(&b, ch);
        p++;
        continue;
      }
      if (p + 1 < flen && fmt[p + 1] == '%') {
        cr_bputc(&b, '%');
        p += 2;
        continue;
      }
      {
        char flags[16];
        int nf = 0, width = 0, prec = -1, over = 0;
        char conv;
        size_t start = p, q = p + 1;
        while (q < flen && strchr("-+ #0", fmt[q]) && nf < 15) flags[nf++] = fmt[q++];
        flags[nf] = 0;
        if (q < flen && fmt[q] == '*') {
          double wv;
          char *ws = NULL;
          q++;
          if (cr_pf_next(&d, 0, &wv, &ws)) width = cr_pf_int(wv, "field width");
        } else {
          while (q < flen && isdigit((unsigned char)fmt[q])) {
            int dig = fmt[q++] - '0';
            /* Octave: a literal width overflowing int yields an empty
             * numeric field (unpadded for %s), not an error */
            if (width > (2147483647 - dig) / 10) over = 1;
            else width = width * 10 + dig;
          }
        }
        if (q < flen && fmt[q] == '.') {
          q++;
          prec = 0;
          if (q < flen && fmt[q] == '*') {
            double pv;
            char *ps = NULL;
            q++;
            if (cr_pf_next(&d, 0, &pv, &ps)) prec = cr_pf_int(pv, "precision");
          } else {
            while (q < flen && isdigit((unsigned char)fmt[q])) {
              int dig = fmt[q++] - '0';
              if (prec > (2147483647 - dig) / 10) over = 1;
              else prec = prec * 10 + dig;
            }
          }
        }
        while (q < flen && strchr("lhLqjzt", fmt[q])) q++;
        if (q >= flen) {
          cr_bput(&b, fmt + p, flen - p);
          p = flen;
          break;
        }
        conv = fmt[q];
        p = q + 1;
        nconv++;
        if (!strchr("diucsfFeEgGxXoa", conv)) {
          cr_bput(&b, fmt + start, p - start);
          continue;
        }
        if (!cr_pf_has(&d)) {
          stop = 1; /* the output ends at the first conversion without a value, also when there were none at all */
          break;
        }
        {
          double val = 0;
          char *str = NULL;
          int kind = cr_pf_next(&d, conv == 's', &val, &str);
          consumed = 1;
          if (over) {
            /* width/precision overflowed int: Octave prints the string
             * unpadded for %s and nothing for numeric conversions */
            if (kind == 2) { cr_bputs(&b, str); free(str); }
            continue;
          }
          if (kind == 4) { /* an empty value: only the string conversions fill the field */
            if (conv == 's' || conv == 'c') cr_pf_emit_fmt(&b, "%*s", width, "");
          } else if (kind == 2) {
            char spec[32];
            char *out;
            int need;
            snprintf(spec, sizeof(spec), "%%%s*.*s", flags);
            need = snprintf(NULL, 0, spec, width, prec < 0 ? INT_MAX : prec, str);
            out = (char *)oc_malloc((size_t)need + 1);
            snprintf(out, (size_t)need + 1, spec, width, prec < 0 ? INT_MAX : prec, str);
            cr_bputs(&b, out);
            free(out);
            free(str);
          } else if ((conv == 's' || conv == 'c') && !isfinite(val)) {
            cr_pf_emit_num(&b, flags, width, -1, conv, val);
          } else if (conv == 's' || conv == 'c') {
            if (val == floor(val) && val >= 0 && val < 256) {
              char spec[32], cs[2];
              cs[0] = (char)(int)val;
              cs[1] = 0;
              snprintf(spec, sizeof(spec), "%%%s*s", flags);
              cr_pf_emit_fmt(&b, spec, width, cs);
            } else if (conv == 's') {
              /* Octave 11 prints nothing for a %s value that is not a character code */
            } else {
              char spec[32], *out;
              snprintf(spec, sizeof(spec), "%%%s*.*g", flags);
              out = cr_pf_format(spec, width, prec < 0 ? 6 : prec, val);
              cr_fix_exp(out);
              cr_bputs(&b, out);
              free(out);
            }
          } else {
            cr_pf_emit_num(&b, flags, width, prec, conv, val);
          }
        }
      }
    }
    if (stop) break;
    if (!cr_pf_has(&d) || !consumed || nconv == 0) break;
  }
  free(fmt);
  if (len) *len = b.n;
  if (!b.s) b.s = oc_strdup("");
  return b.s;
}

/* ================================================================== */
/* File ids                                                            */
/* ================================================================== */
typedef struct {
  FILE *f;
  char *name;
  char *mode;
} cr_fent;
static cr_fent *cr_files = NULL;
static int cr_nfiles = 0;

FILE *oc_fid_file(int fid) {
  if (fid == 0) return stdin;
  if (fid == 1) return stdout;
  if (fid == 2) return stderr;
  if (fid >= 3 && fid - 3 < cr_nfiles && cr_files[fid - 3].f) return cr_files[fid - 3].f;
  oc_error("invalid stream number = %d", fid);
}
int oc_fid_open(FILE *f, const char *name, const char *mode) {
  int i;
  for (i = 0; i < cr_nfiles; i++)
    if (!cr_files[i].f) break;
  if (i == cr_nfiles) {
    cr_files = (cr_fent *)oc_realloc(cr_files, sizeof(cr_fent) * (size_t)(cr_nfiles + 1));
    cr_nfiles++;
  }
  cr_files[i].f = f;
  cr_files[i].name = oc_strdup(name);
  cr_files[i].mode = oc_strdup(mode);
  return i + 3;
}
int oc_fid_close(int fid) {
  if (fid >= 3 && fid - 3 < cr_nfiles && cr_files[fid - 3].f) {
    fclose(cr_files[fid - 3].f);
    cr_files[fid - 3].f = NULL;
    free(cr_files[fid - 3].name);
    free(cr_files[fid - 3].mode);
    return 0;
  }
  return -1;
}
const char *oc_fid_name(int fid) {
  if (fid == 0) return "stdin";
  if (fid == 1) return "stdout";
  if (fid == 2) return "stderr";
  if (fid >= 3 && fid - 3 < cr_nfiles && cr_files[fid - 3].f) return cr_files[fid - 3].name;
  return "";
}

/* ================================================================== */
/* Lifecycle                                                           */
/* ================================================================== */
static int cr_argc = 0;
static char **cr_argv = NULL;
static char cr_outbuf[1 << 16];
static void cr_libm_init(void);

void oc_init(int argc, char **argv) {
  cr_libm_init();
  cr_argc = argc;
  cr_argv = argv;
#ifdef _WIN32
  {
    /* GUI-subsystem executables (--windowed) have no console: attach to the parent's, if any */
    HANDLE ho = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((ho == NULL || ho == INVALID_HANDLE_VALUE) && AttachConsole((DWORD)-1)) {
      if (!freopen("CONOUT$", "w", stdout)) { /* ignore */
      }
      if (!freopen("CONOUT$", "w", stderr)) { /* ignore */
      }
    }
  }
#endif
  setvbuf(stdout, cr_outbuf, _IOFBF, sizeof(cr_outbuf));
}
void oc_exit(int status) {
  int i;
  fflush(stdout);
  for (i = 0; i < cr_nfiles; i++)
    if (cr_files[i].f) fclose(cr_files[i].f);
  fflush(stderr);
  exit(status);
}
int oc_argc(void) { return cr_argc; }
char **oc_argv(void) { return cr_argv; }
void oc_run_main(void (*entry)(void)) {
  entry();
  if (oc_hook_main_end) oc_hook_main_end();
  oc_exit(0);
}

/* ================================================================== */
/* Core builtins                                                       */
/* ================================================================== */
static int cr_get_fid(OV *v) {
  if (v->cls == OC_CHAR) oc_error("fprintf: invalid stream number");
  return (int)oc_to_double(v, "fprintf");
}

/* STR = disp (X): the text disp prints. Scalars and plain strings are formatted directly, everything else is captured. */
static OV *cr_disp_text(OV *v) {
  OV *r;
  if (v->cls == OC_CHAR && v->r == 1 && v->c > 0 && oc_ndims(v) == 2) {
    r = oc_alloc(OC_CHAR, 1, v->c + 1);
    memcpy(r->re, v->re, sizeof(double) * (size_t)v->c);
    r->re[v->c] = '\n';
  } else if (v->cls <= OC_UINT64 && v->cls != OC_CHAR && !v->sp && oc_numel(v) == 1) {
    char buf[164];
    cr_scalar_str(buf, 160, v);
    strcat(buf, "\n");
    r = oc_str(buf);
  } else {
    int tok = oc_capture_begin();
    oc_try t;
    oc_try_push(&t);
    if (setjmp(t.jb) == 0) {
      oc_disp(v);
      oc_try_pop();
    } else {
      oc_try_caught(&t);
      oc_capture_abort(tok);
      oc_rethrow_last();
    }
    r = oc_capture_end(tok);
  }
  r->dq = v->cls == OC_CHAR && v->dq;
  return r;
}
OCS(disp) {
  OC_BI_PROLOGUE;
  if (nin != 1)
    oc_error_id("Octave:invalid-fun-call", "Invalid call to disp.  Correct usage is:\n\n -- disp (X)\n -- STR = disp (X)");
  if (nout > 0) out[0] = cr_disp_text(in[0]);
  else oc_disp(in[0]);
}
OCB(display) {
  OC_BI_PROLOGUE;
  oc_nargchk("display", nin, 1, 1);
  oc_display(in[0], "ans");
}
static void cr_disp_to_file(OV *v, FILE *f);
OCB(fdisp) {
  FILE *f;
  OC_BI_PROLOGUE;
  oc_nargchk("fdisp", nin, 2, 2);
  f = oc_fid_file(cr_get_fid(in[0]));
  if (f == stdout) oc_disp(in[1]);
  else cr_disp_to_file(in[1], f);
}

/* Display a value to a file. oc_disp prints to stdout, so temporarily
 * redirect fd 1 onto the file (flushing first), then restore it; the
 * redirection is undone even if displaying the value errors. */
static void cr_disp_to_file(OV *v, FILE *f) {
#ifdef _WIN32
  int saved = _dup(1);
  oc_try t;
  if (saved < 0) oc_error("fdisp: cannot redirect output");
  fflush(stdout);
  fflush(f); /* buffered fprintf data must land before stdout writes via the fd */
  if (_dup2(_fileno(f), 1) != 0) {
    _close(saved);
    oc_error("fdisp: cannot redirect output");
  }
  oc_try_push(&t);
  if (setjmp(t.jb) == 0) {
    oc_disp(v);
    oc_try_pop();
  } else {
    oc_try_caught(&t);
    fflush(stdout);
    _dup2(saved, 1);
    _close(saved);
    oc_rethrow_last();
  }
  fflush(stdout);
  _dup2(saved, 1);
  _close(saved);
  fflush(stdout);
#else
  int saved = dup(1);
  oc_try t;
  if (saved < 0) oc_error("fdisp: cannot redirect output");
  fflush(stdout);
  fflush(f); /* buffered fprintf data must land before stdout writes via the fd */
  if (dup2(fileno(f), 1) < 0) {
    close(saved);
    oc_error("fdisp: cannot redirect output");
  }
  oc_try_push(&t);
  if (setjmp(t.jb) == 0) {
    oc_disp(v);
    oc_try_pop();
  } else {
    oc_try_caught(&t);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    oc_rethrow_last();
  }
  fflush(stdout);
  dup2(saved, 1);
  close(saved);
  fflush(stdout);
#endif
}
OCB(printf) {
  size_t n;
  char *s;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to printf");
  s = oc_format(in[0], nin - 1, in + 1, &n);
  fwrite(s, 1, n, stdout);
  free(s);
}
OCB(fprintf) {
  size_t n;
  char *s;
  FILE *f = stdout;
  int k = 0;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to fprintf");
  if (in[0]->cls != OC_CHAR) {
    f = oc_fid_file(cr_get_fid(in[0]));
    k = 1;
  }
  if (k >= nin) {
    if (nout > 0) out[0] = oc_scalar(0);
    return;
  }
  s = oc_format(in[k], nin - k - 1, in + k + 1, &n);
  if (f == stderr) fflush(stdout);
  fwrite(s, 1, n, f);
  if (f == stderr) fflush(stderr);
  free(s);
  if (nout > 0) out[0] = oc_scalar((double)n);
}
OCBQ(sprintf, OC_Q_ARG) {
  size_t n;
  char *s;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to sprintf");
  s = oc_format(in[0], nin - 1, in + 1, &n);
  out[0] = n ? oc_strn(s, n) : oc_alloc(OC_CHAR, 1, 0);
  free(s);
}
OCB(puts) {
  char *s;
  OC_BI_PROLOGUE;
  oc_nargchk("puts", nin, 1, 1);
  s = oc_to_cstr(in[0]);
  fputs(s, stdout);
  free(s);
}
OCB(fputs) {
  char *s;
  FILE *f;
  OC_BI_PROLOGUE;
  oc_nargchk("fputs", nin, 2, 2);
  f = oc_fid_file(cr_get_fid(in[0]));
  s = oc_to_cstr(in[1]);
  fputs(s, f);
  free(s);
}
OCB(fflush) {
  OC_BI_PROLOGUE;
  if (nin >= 1) fflush(oc_fid_file(cr_get_fid(in[0])));
  else fflush(stdout);
}
OCB(stdout) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(1);
}
OCB(stderr) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(2);
}

static int cr_looks_like_id(const OV *v) {
  char *s;
  int ok = 0;
  size_t i, n;
  if (v->cls != OC_CHAR || v->r != 1) return 0;
  s = oc_to_cstr(v);
  n = strlen(s);
  for (i = 0; i < n; i++) {
    if (isspace((unsigned char)s[i])) {
      ok = 0;
      break;
    }
    if (s[i] == ':' && i > 0 && i + 1 < n) ok = 1;
  }
  free(s);
  return ok;
}

static char *cr_message_from_args(int nin, OV **in, char **id) {
  int k = 0;
  size_t n;
  char *s;
  *id = NULL;
  if (nin >= 2 && cr_looks_like_id(in[0])) {
    *id = oc_to_cstr(in[0]);
    k = 1;
  }
  if (nin == 1) {
    /* a lone message is used as it is: no format conversions, no escape sequences */
    s = oc_to_cstr(in[0]);
    (void)n;
  } else if (nin - k == 1) {
    /* ID and template: the template is a format (%% and escapes are processed) */
    s = oc_format(in[k], 0, NULL, &n);
  } else {
    s = oc_format(in[k], nin - k - 1, in + k + 1, &n);
  }
  return s;
}

OCB(error) {
  char *id = NULL, *msg;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to error");
  if (in[0]->cls == OC_STRUCT) oc_throw_value(in[0]);
  msg = cr_message_from_args(nin, in, &id);
  {
    /* a message ending in a newline is reported without the traceback (and without the newline) */
    size_t l = strlen(msg);
    int nl = l > 0 && msg[l - 1] == '\n';
    while (l > 0 && msg[l - 1] == '\n') msg[--l] = 0;
    cr_set_error(id ? id : "", msg);
    if (nl) cr_tb_clear();
  }
  free(id);
  cr_raise();
}
/* The names Octave's typeinfo () lists, in its order. */
static const char *const cr_typeinfo_names[] = {
  "<unknown type>", "cell", "scalar", "complex scalar", "matrix", "diagonal matrix", "complex matrix",
  "complex diagonal matrix", "range", "double_range", "bool", "bool matrix", "string", "sq_string", "int8 scalar",
  "int16 scalar", "int32 scalar", "int64 scalar", "uint8 scalar", "uint16 scalar", "uint32 scalar", "uint64 scalar",
  "int8 matrix", "int16 matrix", "int32 matrix", "int64 matrix", "uint8 matrix", "uint16 matrix", "uint32 matrix",
  "uint64 matrix", "sparse bool matrix", "sparse matrix", "sparse complex matrix", "struct", "scalar struct", "class",
  "cs-list", "magic-colon", "built-in function", "user-defined function", "dynamically-linked function",
  "function handle", "float scalar", "float complex scalar", "float matrix", "float diagonal matrix",
  "float complex matrix", "float complex diagonal matrix", "permutation matrix", "magic_int", "magic_uint",
  "null_matrix", "null_string", "null_sq_string", "lazy_index", "onCleanup", "octave_java", "trivial range", "object"};
/* The name of Octave's type for a value. Where octc keeps no trace of how a matrix was made (permutation matrices), the
 * answer is that of the plain matrix; the compiler answers for a literal [], '' or "" itself. */
OCS(typeinfo) {
  const OV *v;
  char buf[64];
  int one;
  OC_BI_PROLOGUE;
  if (nin > 1)
    oc_error_id("Octave:invalid-fun-call",
                "Invalid call to typeinfo.  Correct usage is:\n\n -- TYPESTR = typeinfo (EXPR)\n -- CSTR = typeinfo ()");
  if (nin == 0) {
    int i, n = (int)(sizeof cr_typeinfo_names / sizeof cr_typeinfo_names[0]);
    out[0] = oc_cell_new(n, 1);
    for (i = 0; i < n; i++) oc_set(&out[0]->cell[i], oc_str(cr_typeinfo_names[i]));
    return;
  }
  v = in[0];
  one = oc_numel(v) == 1 && oc_ndims(v) == 2;
  buf[0] = 0;
  if (v->sp) {
    strcpy(buf, v->cls == OC_LOGICAL ? "sparse bool matrix" : "sparse matrix");
  } else if (v->cls == OC_DOUBLE || v->cls == OC_SINGLE) {
    if (v->cls == OC_DOUBLE && !v->im && (v->magic == 2 || v->magic == OC_RANGE_MAGIC)) strcpy(buf, "double_range");
    else snprintf(buf, sizeof buf, "%s%s%s", v->cls == OC_SINGLE ? "float " : "", v->im ? "complex " : "",
                  one ? "scalar" : v->magic == 3 ? "diagonal matrix" : "matrix");
  } else if (v->cls == OC_LOGICAL) strcpy(buf, one ? "bool" : "bool matrix");
  else if (v->cls == OC_CHAR) strcpy(buf, v->dq ? "string" : "sq_string");
  else if (oc_isint_cls(v->cls)) snprintf(buf, sizeof buf, "%s %s", oc_class_name(v->cls), one ? "scalar" : "matrix");
  else if (v->cls == OC_STRUCT) strcpy(buf, one ? "scalar struct" : "struct");
  else if (v->cls == OC_FUNC) strcpy(buf, v->f && v->f->fn == cr_oncleanup_fn ? "onCleanup" : "function handle");
  else strcpy(buf, v->cls == OC_CELL ? "cell" : "object");
  out[0] = oc_str(buf);
}
OCB(rethrow) {
  OC_BI_PROLOGUE;
  oc_nargchk("rethrow", nin, 1, 1);
  oc_throw_value(in[0]);
}
OCB(lasterr) {
  OC_BI_PROLOGUE;
  out[0] = oc_str(cr_err_msg ? cr_err_msg : "");
  if (nout > 1) out[1] = oc_str(cr_err_id ? cr_err_id : "");
}
/* [MSG, MSGID] = lastwarn (), lastwarn (MSG), lastwarn (MSG, MSGID): setting returns the old values */
OCB(lastwarn) {
  int k;
  char *msg, *id;
  OC_BI_PROLOGUE;
  if (nin > 2) oc_error("Invalid call to lastwarn");
  for (k = 0; k < nin; k++)
    if (in[k]->cls != OC_CHAR) oc_error("lastwarn: all arguments must be strings");
  if (nin == 0 || nout > 0) {
    out[0] = oc_str(cr_last_warn ? cr_last_warn : "");
    if (nout > 1) out[1] = oc_str(cr_last_warn_id ? cr_last_warn_id : "");
  }
  if (nin == 0) return;
  msg = oc_to_cstr(in[0]);
  id = nin > 1 ? oc_to_cstr(in[1]) : oc_strdup("");
  cr_set_last_warn(msg, id);
  free(id);
}
OCB(MException) {
  char *id, *msg;
  size_t n;
  OV *s;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to MException");
  id = oc_to_cstr(in[0]);
  msg = oc_format(in[1], nin - 2, in + 2, &n);
  s = oc_struct_new(1, 1);
  oc_struct_set(s, 0, "message", oc_str(msg));
  oc_struct_set(s, 0, "identifier", oc_str(id));
  oc_struct_set(s, 0, "stack", oc_struct_new(0, 1));
  free(id);
  free(msg);
  out[0] = s;
}
OCB(print_usage) {
  OC_BI_PROLOGUE;
  oc_error("Invalid call");
}
static int cr_assert_close(const OV *a, const OV *b, double tol) {
  oc_idx i, n;
  if (a->cls > OC_UINT64 || b->cls > OC_UINT64) return oc_isequal(a, b);
  if (!oc_dims_match(a, b)) {
    if (oc_numel(b) != 1) return 0;
  }
  n = oc_numel(a);
  for (i = 0; i < n; i++) {
    double x = a->re[i], y = oc_numel(b) == 1 ? b->re[0] : b->re[i];
    double xi = a->im ? a->im[i] : 0, yi = b->im ? (oc_numel(b) == 1 ? b->im[0] : b->im[i]) : 0;
    if (x != x && y != y) continue;
    if (tol == 0) {
      if (x != y || xi != yi) return 0;
    } else {
      double d = sqrt((x - y) * (x - y) + (xi - yi) * (xi - yi));
      double lim = tol > 0 ? tol : -tol * sqrt(y * y + yi * yi);
      if (!(d <= lim)) return 0;
    }
  }
  return 1;
}
OCB(assert) {
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to assert");
  /* Octave's rule: (cond, errmsg, ...) only when cond is logical and the
   * next argument is a string; otherwise (observed, expected[, tol]).
   * In particular assert (1, "x") compares 1 with "x" and must fail. */
  if (nin == 1 || (nin >= 2 && in[0]->cls == OC_LOGICAL && in[1]->cls == OC_CHAR)) {
    oc_idx i, n = oc_numel(in[0]);
    int ok;
    if (in[0]->sp) ok = oc_istrue(in[0]);
    else {
      ok = in[0]->cls <= OC_UINT64;
      for (i = 0; ok && i < n; i++)
        if (in[0]->re[i] == 0 && (!in[0]->im || in[0]->im[i] == 0)) ok = 0;
    }
    if (!ok) {
      if (nin >= 2) {
        size_t len;
        char *m;
        /* assert (cond, msg_id, errmsg, ...): the message is the third
         * argument when the second looks like an identifier ("a:b") */
        if (nin >= 3 && in[2]->cls == OC_CHAR && cr_looks_like_id(in[1])) m = oc_format(in[2], nin - 3, in + 3, &len);
        else m = oc_format(in[1], nin - 2, in + 2, &len);
        cr_set_error("", m);
        cr_raise();
      }
      oc_error("assert (cond) failed");
    }
    return;
  }
  {
    double tol = nin >= 3 ? oc_to_double(in[2], "assert") : 0.0;
    if ((in[0]->cls == OC_CHAR) != (in[1]->cls == OC_CHAR) ||
        !cr_assert_close(in[0], in[1], tol))
      oc_error("ASSERT errors for:  assert (cond,expected,tol)\n\n  Observed and expected values differ");
  }
}
static const char *cr_warn_name(int st) { return st == CR_W_ERROR ? "error" : st == CR_W_OFF ? "off" : "on"; }
static void cr_warn_field(OV *s, oc_idx k, const char *ident, int st) {
  oc_struct_set(s, k, "identifier", oc_str(ident));
  oc_struct_set(s, k, "state", oc_str(cr_warn_name(st)));
}
/* The state of one identifier (scalar struct), or with NULL of all of them ("all" first). */
static OV *cr_warn_struct(const char *ident) {
  cr_wstate *w;
  oc_idx n = 1;
  OV *s;
  cr_warning_init();
  if (ident) {
    s = oc_struct_new(1, 1);
    /* for "backtrace" Octave reports the state of "all" too */
    cr_warn_field(s, 0, ident, cr_warning_state(ident));
    return s;
  }
  for (w = cr_wlist; w; w = w->next) n++;
  s = oc_struct_new(1, n);
  cr_warn_field(s, 0, "all", cr_warn_all_off ? CR_W_OFF : CR_W_ON);
  for (n = 1, w = cr_wlist; w; w = w->next, n++) cr_warn_field(s, n, w->id, w->st);
  return s;
}
OCB(warning) {
  char *id = NULL, *msg;
  OC_BI_PROLOGUE;
  if (nin == 0) {
    if (nout > 0) out[0] = cr_warn_struct(NULL);
    return;
  }
  if (in[0]->cls == OC_CHAR && (oc_str_eq(in[0], "off") || oc_str_eq(in[0], "on") || oc_str_eq(in[0], "query") ||
                                oc_str_eq(in[0], "error"))) {
    int st = oc_str_eq(in[0], "off") ? CR_W_OFF : oc_str_eq(in[0], "error") ? CR_W_ERROR : CR_W_ON;
    int query = oc_str_eq(in[0], "query");
    char *s;
    if (nin >= 2 && in[1]->cls != OC_CHAR) oc_error("warning: ID must be a string");
    s = nin >= 2 ? oc_to_cstr(in[1]) : oc_strdup("all");
    if (st == CR_W_ERROR && strcmp(s, "all") == 0) oc_error("warning: cannot specify \"all\" warning ID with state \"error\"");
    /* the result is the state before the change */
    if (nout > 0) out[0] = cr_warn_struct(nin < 2 || (!query && strcmp(s, "all") == 0) ? NULL : s);
    if (!query) cr_warning_set(s, st);
    free(s);
    return;
  }
  if (in[0]->cls == OC_STRUCT) {
    /* warning (s): set the state of each warning in the struct (array) */
    oc_idx e, n = oc_numel(in[0]);
    OV *old = nout > 0 ? cr_warn_struct(NULL) : NULL;
    for (e = 0; e < n; e++) {
      OV *ident = oc_struct_get(in[0], e, "identifier");
      OV *state = oc_struct_get(in[0], e, "state");
      char *sid, *sst;
      int st;
      if (!ident || !state || ident->cls != OC_CHAR || state->cls != OC_CHAR)
        oc_error("warning: struct argument must have 'identifier' and 'state' fields");
      sid = oc_to_cstr(ident);
      sst = oc_to_cstr(state);
      if (strcmp(sst, "off") == 0) st = CR_W_OFF;
      else if (strcmp(sst, "on") == 0) st = CR_W_ON;
      else if (strcmp(sst, "error") == 0) st = CR_W_ERROR;
      else oc_error("warning: unsupported state '%s'", sst);
      if (strcmp(sid, "all") == 0) cr_warn_all_off = st == CR_W_OFF; /* the others keep their state here */
      else cr_warning_set(sid, st);
      free(sid);
      free(sst);
    }
    if (old) out[0] = old;
    return;
  }
  msg = cr_message_from_args(nin, in, &id);
  cr_emit_warning(id ? id : "", msg);
  free(id);
}

OCB(feval) {
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to feval");
  oc_call(in[0], nin - 1, in + 1, nout, out);
}
OCB(func2str) {
  OC_BI_PROLOGUE;
  oc_nargchk("func2str", nin, 1, 1);
  if (in[0]->cls != OC_FUNC) oc_error("func2str: FCN_HANDLE argument must be a valid function handle");
  out[0] = oc_str(cr_func_text(in[0]));
}
OCB(str2func) {
  char *s;
  oc_fn f;
  OC_BI_PROLOGUE;
  oc_nargchk("str2func", nin, 1, 2);
  if (in[0]->cls != OC_CHAR) oc_error("str2func: FCN_NAME must be a string");
  s = oc_to_cstr(in[0]);
  if (s[0] == '@') {
    free(s);
    oc_error("str2func: creating anonymous functions from text at run time is not supported by octc");
  }
  f = oc_lookup_fn(s);
  if (!f) {
    oc_error("str2func: function '%s' not found", s);
  }
  out[0] = oc_fhandle(f, s);
  free(s);
}
OCB(is_function_handle) {
  OC_BI_PROLOGUE;
  oc_nargchk("is_function_handle", nin, 1, 1);
  out[0] = oc_logical(in[0]->cls == OC_FUNC);
}

/* cellfun / arrayfun */
static OV *cr_fn_arg(OV *f, const char *who) {
  if (f->cls == OC_FUNC) return oc_ref(f);
  if (f->cls == OC_CHAR) {
    char *s = oc_to_cstr(f);
    oc_fn fn = oc_lookup_fn(s);
    OV *h;
    if (!fn) oc_error("%s: invalid function NAME: %s", who, s);
    h = oc_fhandle(fn, s);
    free(s);
    return h;
  }
  oc_error("%s: FCN must be a function handle or name", who);
}

static OV *cr_elem_of(OV *a, oc_idx k, int cellmode) {
  if (cellmode) return oc_ref(a->cell[k]);
  if (a->cls == OC_CELL) {
    OV *c = oc_cell_new(1, 1);
    oc_set(&c->cell[0], oc_ref(a->cell[k]));
    return c;
  }
  if (a->cls == OC_STRUCT) {
    OV *s = oc_struct_new(1, 1);
    int f;
    for (f = 0; f < a->nf; f++) oc_struct_set(s, 0, a->fn[f], oc_ref(a->sv[f * oc_numel(a) + k]));
    return s;
  }
  if (a->cls == OC_FUNC) return oc_ref(a);
  {
    OV *v = a->im ? oc_alloc_cplx((oc_class)a->cls, 1, 1) : oc_alloc((oc_class)a->cls, 1, 1);
    v->re[0] = a->re[k];
    v->dq = a->dq;
    if (a->im) {
      v->im[0] = a->im[k];
      oc_narrow(v);
    }
    return v;
  }
}

static void cr_mapfun(const char *who, int cellmode, int nin, OV **in, int nout, OV **out) {
  OV *fh, *errh = NULL;
  int nargs = nin - 1, uniform = 1, i, k, no = nout < 1 ? 1 : nout;
  oc_idx n, e;
  OV **results;
  if (nin < 2) oc_error("Invalid call to %s", who);
  /* trailing 'UniformOutput' / 'ErrorHandler' options */
  for (;;) {
    if (nargs >= 3 && in[nargs - 1]->cls == OC_CHAR && in[nargs - 1]->r == 1) {
      if (oc_str_ieq(in[nargs - 1], "UniformOutput")) {
        uniform = oc_istrue(in[nargs]);
        nargs -= 2;
        continue;
      }
      if (oc_str_ieq(in[nargs - 1], "ErrorHandler")) {
        errh = in[nargs];
        nargs -= 2;
        continue;
      }
    }
    break;
  }
  fh = cr_fn_arg(in[0], who);
  if (nargs < 1) oc_error("Invalid call to %s", who);
  for (i = 1; i <= nargs; i++) {
    if (cellmode && in[i]->cls != OC_CELL) oc_error("cellfun: C must be a cell array");
    if (!oc_dims_match(in[i], in[1])) oc_error("%s: all the input arguments must have the same size and shape", who);
  }
  n = oc_numel(in[1]);
  results = (OV **)oc_calloc((size_t)(n * no + 1), sizeof(OV *));
  {
    OV **args = (OV **)oc_calloc((size_t)nargs + 1, sizeof(OV *));
    OV **o = (OV **)oc_calloc((size_t)no + 1, sizeof(OV *));
    for (e = 0; e < n; e++) {
      for (i = 0; i < nargs; i++) args[i] = cr_elem_of(in[i + 1], e, cellmode);
      for (k = 0; k < no; k++) o[k] = NULL;
      if (errh) {
        /* a failing function calls the error handler with the error struct
         * and the inputs for that element, and its return values are used */
        oc_try t;
        oc_try_push(&t);
        if (setjmp(t.jb) == 0) {
          oc_call(fh, nargs, args, nout, o);
          oc_try_pop();
        } else {
          OV *es, **ha;
          int j;
          oc_try_caught(&t);
          for (k = 0; k < no; k++) o[k] = NULL; /* drop partial outputs */
          es = oc_struct_new(1, 1);
          oc_struct_set(es, 0, "message", oc_str(cr_err_msg ? cr_err_msg : ""));
          oc_struct_set(es, 0, "identifier", oc_str(cr_err_id ? cr_err_id : ""));
          ha = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nargs + 2));
          ha[0] = es;
          for (j = 0; j < nargs; j++) ha[j + 1] = args[j];
          oc_call(errh, nargs + 1, ha, nout, o);
          free(ha);
          oc_unref(es);
        }
      } else {
        oc_call(fh, nargs, args, nout, o);
      }
      for (i = 0; i < nargs; i++) oc_unref(args[i]);
      for (k = 0; k < no; k++) {
        if (!o[k]) {
          if (nout == 0 && k == 0) continue;
          oc_error("%s: function returned fewer than nargout values", who);
        }
        results[k * n + e] = o[k];
      }
    }
    free(args);
    free(o);
  }
  for (k = 0; k < no; k++) {
    OV *res;
    if (nout == 0 && k == 0) {
      int anyv = 0;
      for (e = 0; e < n; e++)
        if (results[e]) anyv = 1;
      if (!anyv && n > 0) break;
    }
    if (uniform && n > 0 && results[k * n] && results[k * n]->cls == OC_CELL) {
      /* 1x1 cell results concatenate into a cell array (Octave allows this) */
      res = oc_cell_new(in[1]->r, in[1]->c);
      for (e = 0; e < n; e++) {
        OV *r = results[k * n + e];
        if (!r || r->cls != OC_CELL || oc_numel(r) != 1)
          oc_error("%s: all values must be scalars when UniformOutput = true; use the 'UniformOutput', false options", who);
        oc_set(&res->cell[e], oc_ref(r->cell[0]));
      }
    } else if (uniform) {
      int cls = OC_DOUBLE, cplx = 0;
      for (e = 0; e < n; e++) {
        OV *r = results[k * n + e];
        if (!r || r->cls > OC_UINT64 || oc_numel(r) != 1)
          oc_error("%s: all values must be scalars when UniformOutput = true; use the 'UniformOutput', false options", who);
        if (e == 0) cls = r->cls;
        else if (r->cls != cls) {
          if (cls == OC_LOGICAL || cls == OC_CHAR) cls = r->cls;
          else if (r->cls != OC_LOGICAL && r->cls != OC_CHAR && oc_isint_cls(r->cls)) cls = r->cls;
        }
        if (r->im) cplx = 1;
      }
      res = cplx ? oc_alloc_cplx((oc_class)cls, in[1]->r, in[1]->c) : oc_alloc((oc_class)cls, in[1]->r, in[1]->c);
      for (e = 0; e < n; e++) {
        res->re[e] = results[k * n + e]->re[0];
        if (cplx && results[k * n + e]->im) res->im[e] = results[k * n + e]->im[0];
      }
      if (cplx) oc_narrow(res);
    } else {
      res = oc_cell_new(in[1]->r, in[1]->c);
      for (e = 0; e < n; e++) {
        if (results[k * n + e]) oc_set(&res->cell[e], oc_ref(results[k * n + e]));
      }
    }
    oc_copy_dims(res, in[1]);
    out[k] = res;
  }
  for (e = 0; e < n * no; e++) oc_unref(results[e]);
  free(results);
  oc_unref(fh);
}
OCB(cellfun) {
  OC_BI_PROLOGUE;
  if (nin >= 2 && in[0]->cls == OC_CHAR && in[1]->cls == OC_CELL) {
    /* legacy fast names */
    static const char *legacy[] = {"isempty", "length", "numel", "ndims", "prodofsize", "isreal", "isclass", NULL};
    int li;
    for (li = 0; legacy[li]; li++) {
      if (oc_str_eq(in[0], legacy[li])) {
        oc_idx e, n = oc_numel(in[1]);
        OV *res = oc_alloc(li == 0 || li == 5 || li == 6 ? OC_LOGICAL : OC_DOUBLE, in[1]->r, in[1]->c);
        char *cn = (li == 6 && nin >= 3) ? oc_to_cstr(in[2]) : NULL;
        if (li == 6 && !cn) oc_error("cellfun: 'isclass' requires a class name argument");
        for (e = 0; e < n; e++) {
          OV *x = in[1]->cell[e];
          double v = 0;
          switch (li) {
          case 0: v = oc_isempty(x); break;
          case 1: v = oc_isempty(x) ? 0 : (double)(x->r > x->c ? x->r : x->c); break;
          case 2:
          case 4: v = (double)oc_numel(x); break;
          case 3: v = (double)oc_ndims(x); break;
          case 5: v = x->cls <= OC_UINT64 ? (x->im == NULL) : (x->cls == OC_CHAR); break;
          case 6: v = cn ? strcmp(cn, oc_class_name(x->cls)) == 0 : 0; break;
          }
          res->re[e] = v;
        }
        free(cn);
        out[0] = res;
        return;
      }
    }
  }
  cr_mapfun("cellfun", 1, nin, in, nout, out);
}
OCB(arrayfun) {
  OC_BI_PROLOGUE;
  cr_mapfun("arrayfun", 0, nin, in, nout, out);
}

OCB(exit) {
  int st = 0;
  OC_BI_PROLOGUE;
  if (nin >= 1) st = (int)oc_to_double(in[0], "exit");
  oc_exit(st);
}
OCB(quit) {
  int st = 0;
  OC_BI_PROLOGUE;
  if (nin >= 1) st = (int)oc_to_double(in[0], "quit");
  oc_exit(st);
}
OCB(argv) {
  int i, n = cr_argc > 1 ? cr_argc - 1 : 0;
  OV *c = oc_cell_new(n, 1);
  OC_BI_PROLOGUE;
  for (i = 0; i < n; i++) oc_set(&c->cell[i], oc_str(cr_argv[i + 1]));
  out[0] = c;
}
OCB(program_name) {
  const char *p = cr_argc > 0 ? cr_argv[0] : "octc";
  const char *b = p, *q;
  OC_BI_PROLOGUE;
  for (q = p; *q; q++)
    if (*q == '/' || *q == '\\') b = q + 1;
  out[0] = oc_str(b);
}

/* ---- file I/O ---- */
static OV *cr_getline(int fid, int keepnl) {
  FILE *f = oc_fid_file(fid);
  cr_buf b = {NULL, 0, 0};
  int ch, got = 0, hit_nl = 0;
  if (f == stdin) fflush(stdout);
  while ((ch = fgetc(f)) != EOF) {
    got = 1;
    if (ch == '\r') {
      int c2 = fgetc(f);
      if (c2 != '\n' && c2 != EOF) ungetc(c2, f);
      if (keepnl) cr_bputc(&b, '\n');
      hit_nl = 1;
      break;
    }
    if (ch == '\n') {
      if (keepnl) cr_bputc(&b, '\n');
      hit_nl = 1;
      break;
    }
    cr_bputc(&b, (char)ch);
  }
  if (hit_nl) {
    /* like Octave, end-of-file is flagged as soon as the last line has been read */
    int c3 = fgetc(f);
    if (c3 != EOF) ungetc(c3, f);
  }
  if (!got) {
    free(b.s);
    return oc_scalar(-1);
  }
  {
    OV *r = oc_strn(b.s ? b.s : "", b.n);
    if (b.n == 0) {
      oc_unref(r);
      r = oc_alloc(OC_CHAR, 1, 0);
    }
    free(b.s);
    return r;
  }
}
OCB(fgetl) {
  OC_BI_PROLOGUE;
  oc_nargchk("fgetl", nin, 1, 2);
  out[0] = cr_getline((int)oc_to_double(in[0], "fgetl"), 0);
}
OCB(fgets) {
  OC_BI_PROLOGUE;
  oc_nargchk("fgets", nin, 1, 2);
  out[0] = cr_getline((int)oc_to_double(in[0], "fgets"), 1);
}
OCB(fileread) {
  char *name;
  FILE *f;
  cr_buf b = {NULL, 0, 0};
  char tmp[8192];
  size_t got;
  OC_BI_PROLOGUE;
  oc_nargchk("fileread", nin, 1, 1);
  name = oc_to_cstr(in[0]);
  f = fopen(name, "rb");
  if (!f) oc_error("fileread: cannot open file %s", name);
  while ((got = fread(tmp, 1, sizeof(tmp), f)) > 0) cr_bput(&b, tmp, got);
  fclose(f);
  free(name);
  out[0] = b.n ? oc_strn(b.s, b.n) : oc_alloc(OC_CHAR, 1, 0);
  free(b.s);
}
OCB(input) {
  OV *line;
  OC_BI_PROLOGUE;
  oc_nargchk("input", nin, 1, 2);
  {
    char *p = oc_to_cstr(in[0]);
    fputs(p, stdout);
    fflush(stdout);
    free(p);
  }
  line = cr_getline(0, 0);
  if (line->cls != OC_CHAR) {
    oc_unref(line);
    line = oc_alloc(OC_CHAR, 0, 0);
  }
  if (nin >= 2) {
    out[0] = line;
    return;
  }
  {
    char *s = oc_to_cstr(line), *end;
    double v;
    oc_unref(line);
    while (*s && isspace((unsigned char)*s)) memmove(s, s + 1, strlen(s));
    if (!*s) {
      free(s);
      out[0] = oc_empty();
      return;
    }
    v = strtod(s, &end);
    while (*end && isspace((unsigned char)*end)) end++;
    if (end == s || *end) {
      OV *a[1];
      a[0] = oc_str(s);
      free(s);
      out[0] = oc_call_named("str2num", 1, a);
      oc_unref(a[0]);
      return;
    }
    free(s);
    out[0] = oc_scalar(v);
  }
}

/* ---- num2str / int2str / mat2str ---- */
static char *cr_rows_trim(char **rows, oc_idx nr) {
  /* remove common leading blanks and trailing blanks; join with '\n' */
  size_t lead = (size_t)-1, i;
  oc_idx r;
  cr_buf b = {NULL, 0, 0};
  for (r = 0; r < nr; r++) {
    size_t k = 0;
    size_t l = strlen(rows[r]);
    while (l > 0 && rows[r][l - 1] == ' ') rows[r][--l] = 0;
    while (rows[r][k] == ' ') k++;
    if (rows[r][k] && k < lead) lead = k;
  }
  if (lead == (size_t)-1) lead = 0;
  for (r = 0; r < nr; r++) {
    size_t l = strlen(rows[r]);
    if (r) cr_bputc(&b, '\n');
    if (l > lead) cr_bputs(&b, rows[r] + lead);
  }
  (void)i;
  if (!b.s) b.s = oc_strdup("");
  return b.s;
}

static OV *cr_rows_to_charmat(char *joined) {
  /* split on '\n' into padded char matrix */
  int nr = 1, i;
  char *p;
  const char **rows;
  OV *v;
  for (p = joined; *p; p++)
    if (*p == '\n') nr++;
  rows = (const char **)oc_malloc(sizeof(char *) * (size_t)nr);
  rows[0] = joined;
  i = 1;
  for (p = joined; *p; p++)
    if (*p == '\n') {
      *p = 0;
      rows[i++] = p + 1;
    }
  if (nr == 1 && !*joined) v = oc_alloc(OC_CHAR, 1, 0);
  else v = oc_charmat(nr, rows);
  free((void *)rows);
  return v;
}

/* one number in a field of width w: right-aligned, or as an imaginary part with its sign and an i, then blanks */
static void cr_num2str_one(cr_buf *b, double v, int w, int p, int whole, int imag) {
  char t[512], u[520];
  if (v != v || isinf(v)) snprintf(t, sizeof t, "%s", v != v ? oc_nan_name(v) : v < 0 ? "-Inf" : "Inf");
  else {
    snprintf(t, sizeof t, whole ? "%.*f" : "%.*g", p > 400 ? 400 : p, v);
    cr_fix_exp(t);
  }
  if (!imag) {
    int pad = w - (int)strlen(t);
    while (pad-- > 0) cr_bputc(b, ' ');
    cr_bputs(b, t);
  } else {
    int len = snprintf(u, sizeof u, "%s%s", t[0] == '-' ? "" : "+", t);
    cr_bputs(b, u);
    cr_bputc(b, 'i');
    while (len++ < w) cr_bputc(b, ' ');
  }
}
static OV *cr_num2str_impl(OV *x, OV *arg) {
  oc_idx n = oc_numel(x), R = x->r, C = x->c, i, j;
  char **rows;
  char *joined;
  OV *res;
  if (x->cls == OC_CHAR) return oc_ref(x);
  if (x->cls > OC_UINT64) oc_error("num2str: X must be a numeric, logical, or character array");
  if (n == 0) return oc_alloc(OC_CHAR, 0, 0);
  if (arg && arg->cls == OC_CHAR && !x->im) {
    rows = (char **)oc_malloc(sizeof(char *) * (size_t)R);
    for (i = 0; i < R; i++) {
      OV *rowv = oc_alloc(OC_DOUBLE, 1, C);
      OV *a[1];
      size_t l;
      for (j = 0; j < C; j++) rowv->re[j] = x->re[i + j * R];
      a[0] = rowv;
      rows[i] = oc_format(arg, 1, a, &l);
      oc_unref(rowv);
    }
    joined = cr_rows_trim(rows, R);
    for (i = 0; i < R; i++) free(rows[i]);
    free(rows);
    res = cr_rows_to_charmat(joined);
    free(joined);
    return res;
  }
  {
    /* Columns are as wide as the largest finite magnitude needs, not counting signs; what all rows share at the
       start is removed afterwards. Rules observed in Octave 11. */
    int whole = 1, bad = 0, dig, w, p;
    int kind = x->cls == OC_LOGICAL || oc_isint_cls(x->cls);
    double mx = 0;
    for (i = 0; i < n * (x->im ? 2 : 1); i++) {
      double v = i < n ? x->re[i] : x->im[i - n];
      if (!isfinite(v)) { bad = 1; continue; }
      if (v != floor(v)) whole = 0;
      if (fabs(v) > mx) mx = fabs(v);
    }
    dig = mx > 0 ? (int)floor(log10(mx)) : 0;
    if (!x->im && dig > 15) whole = 0;
    if (arg && arg->cls != OC_CHAR && !kind) {
      p = (int)oc_to_double(arg, "num2str");
      if (p < 0) p = 0;
      w = p + 7;
      whole = 0;
    } else if (whole) {
      p = 0;
      w = (dig > 0 ? dig : 0) + 1;
      if (bad && !x->im && w < 3) w = 3;
      w += 2;
    } else {
      p = dig + 5 < 5 ? 5 : dig + 5 > 16 ? 16 : dig + 5;
      w = p + 7;
    }
    if (n == 1) w = 0;
    rows = (char **)oc_malloc(sizeof(char *) * (size_t)R);
    for (i = 0; i < R; i++) {
      cr_buf b = {NULL, 0, 0};
      for (j = 0; j < C; j++) {
        cr_num2str_one(&b, x->re[i + j * R], w, p, whole, 0);
        if (x->im) cr_num2str_one(&b, x->im[i + j * R], w, p, whole, 1);
      }
      rows[i] = b.s ? b.s : oc_strdup("");
    }
    joined = cr_rows_trim(rows, R);
    for (i = 0; i < R; i++) free(rows[i]);
    free(rows);
    res = cr_rows_to_charmat(joined);
    free(joined);
    return res;
  }
}
OCB(num2str) {
  OC_BI_PROLOGUE;
  oc_nargchk("num2str", nin, 1, 2);
  out[0] = cr_num2str_impl(in[0], nin > 1 ? in[1] : NULL);
}
OCBQ(int2str, OC_Q_ARG) {
  OV *r;
  oc_idx i, n;
  OC_BI_PROLOGUE;
  oc_nargchk("int2str", nin, 1, 1);
  if (in[0]->cls > OC_UINT64) oc_error("int2str: N must be a numeric, logical, or character array");
  r = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
  n = oc_numel(r);
  for (i = 0; i < n; i++) {
    double v = in[0]->re[i];
    r->re[i] = copysign(oc_round(v), v);
  }
  out[0] = cr_num2str_impl(r, NULL);
  oc_unref(r);
}
static void cr_mat2str_num(cr_buf *b, double v, int prec) {
  char t[64];
  if (v != v) cr_bputs(b, oc_nan_name(v));
  else if (isinf(v)) cr_bputs(b, v < 0 ? "-Inf" : "Inf");
  else {
    snprintf(t, sizeof(t), "%.*g", prec, v);
    cr_fix_exp(t);
    cr_bputs(b, t);
  }
}
OCB(mat2str) {
  OV *x;
  int prec = 15, iprec, k, cls = 0;
  oc_idx i, j;
  cr_buf b = {NULL, 0, 0};
  int brackets;
  OC_BI_PROLOGUE;
  oc_nargchk("mat2str", nin, 1, 3);
  x = in[0];
  iprec = prec;
  for (k = 1; k < nin; k++) {
    if (in[k]->cls == OC_CHAR) cls = oc_str_eq(in[k], "class");
    else if (oc_numel(in[k]) == 2 && in[k]->re) { prec = (int)in[k]->re[0]; iprec = (int)in[k]->re[1]; }
    else if (oc_numel(in[k])) iprec = prec = (int)oc_to_double(in[k], "mat2str");
  }
  if (x->cls > OC_UINT64) oc_error("mat2str: X must be two dimensional");
  if (x->nd) oc_error("mat2str: X must be 2-D array");
  brackets = !(x->r == 1 && x->c == 1);
  if (x->cls == OC_CHAR) {
    cr_bputs(&b, x->r > 1 ? "[" : "");
    for (i = 0; i < x->r; i++) {
      char *s = oc_row_cstr(x, i);
      if (i) cr_bputc(&b, ';');
      cr_bputc(&b, '"');
      cr_bputs(&b, s);
      cr_bputc(&b, '"');
      free(s);
    }
    if (x->r == 0) cr_bputs(&b, "\"\"");
    cr_bputs(&b, x->r > 1 ? "]" : "");
  } else {
    int empty = oc_numel(x) == 0, whole = 1; /* 1+NaNi would be read back as NaN+NaNi, so then all use complex() */
    if (x->im)
      for (i = 0; i < oc_numel(x); i++) whole &= isfinite(x->im[i]) != 0;
    if (cls) cr_bprintf(&b, "%s(", oc_class_name(x->cls));
    if (brackets) cr_bputc(&b, '[');
    for (i = 0; i < x->r && !empty; i++) {
      if (i) cr_bputc(&b, ';');
      for (j = 0; j < x->c; j++) {
        double v = x->re[i + j * x->r];
        if (j) cr_bputc(&b, ' ');
        if (x->cls == OC_LOGICAL) cr_bputs(&b, v != 0 ? "true" : "false");
        else if (x->im) {
          double im = x->im[i + j * x->r];
          if (!whole) cr_bputs(&b, "complex(");
          cr_mat2str_num(&b, v, prec);
          if (!whole) cr_bputc(&b, ',');
          else if (!signbit(im)) cr_bputc(&b, '+');
          cr_mat2str_num(&b, im, iprec);
          cr_bputc(&b, whole ? 'i' : ')');
        } else
          cr_mat2str_num(&b, v, prec);
      }
    }
    if (brackets) cr_bputc(&b, ']');
    if (cls) cr_bputc(&b, ')');
  }
  out[0] = oc_str(b.s ? b.s : "");
  out[0]->dq = !cls;
  free(b.s);
}
OCB(format) {
  OC_BI_PROLOGUE;
  if (nin == 0) {
    cr_prec = 5;
    return;
  }
  if (oc_str_ieq(in[0], "long")) cr_prec = 16;
  else if (oc_str_ieq(in[0], "short")) cr_prec = 5;
}

const char *const *oc_cur_argnames = NULL;
int oc_cur_nargnames = 0;

OCB(inputname) {
  oc_idx k;
  OC_BI_PROLOGUE;
  oc_nargchk("inputname", nin, 1, 1);
  if (in[0]->cls > OC_UINT64 || oc_numel(in[0]) != 1) oc_error("inputname: N must be a scalar integer");
  k = (oc_idx)in[0]->re[0];
  if (k >= 1 && k <= oc_cur_nargnames && oc_cur_argnames && oc_cur_argnames[k - 1] && oc_cur_argnames[k - 1][0])
    out[0] = oc_str(oc_cur_argnames[k - 1]);
  else
    out[0] = oc_str("");
}

/* ================================================================== */
/* Builtin table                                                       */
/* ================================================================== */
#define OC_BUILTIN(name) {#name, oc_bi_##name},
const oc_builtin_entry oc_builtin_table[] = {
#include "builtins.def"
};
#undef OC_BUILTIN
const int oc_builtin_count = (int)(sizeof(oc_builtin_table) / sizeof(oc_builtin_table[0]));

/* ---- nargin (FCN) / nargout (FCN): declared argument counts of compiled functions ---- */
typedef struct { char *name; int nin, nout; } cr_arity;
static cr_arity *cr_ar;
static int cr_nar, cr_capar;
void oc_register_arity(const char *name, int nin, int nout) {
  if (cr_nar == cr_capar) {
    cr_capar = cr_capar ? 2 * cr_capar : 64;
    cr_ar = (cr_arity *)oc_realloc(cr_ar, sizeof(cr_arity) * (size_t)cr_capar);
  }
  cr_ar[cr_nar].name = oc_strdup(name);
  cr_ar[cr_nar].nin = nin;
  cr_ar[cr_nar].nout = nout;
  cr_nar++;
}
OV *oc_nargin_of(const OV *f, int out) {
  const char *who = out ? "nargout" : "nargin";
  char *name = NULL;
  int k;
  if (f->cls == OC_FUNC && f->f && !f->f->name) {
    /* anonymous function: count the parameters in its text "@(a, b, varargin) ..." */
    const char *t = f->f->text ? f->f->text : "";
    const char *a = strchr(t, '('), *b = a ? strchr(a, ')') : NULL;
    int n = 0, var = 0;
    if (out) return oc_scalar(-1);
    if (a && b) {
      const char *p = a + 1;
      while (p < b) {
        const char *q = p, *e;
        while (q < b && *q != ',') q++;
        e = q;
        while (p < e && (*p == ' ' || *p == '\t')) p++;
        while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--;
        if (e > p) {
          n++;
          var = (e - p == 8 && !strncmp(p, "varargin", 8));
        }
        p = q + 1;
      }
    }
    return oc_scalar(var ? -n : n);
  }
  if (f->cls == OC_FUNC && f->f && f->f->name) name = oc_strdup(f->f->name);
  else if (f->cls == OC_CHAR) name = oc_to_cstr(f);
  else oc_error("%s: FCN must be a string or function handle", who);
  for (k = cr_nar - 1; k >= 0; k--)
    if (!strcmp(cr_ar[k].name, name)) {
      int v = out ? cr_ar[k].nout : cr_ar[k].nin;
      free(name);
      return oc_scalar(v);
    }
  {
    char msg[300];
    if (oc_lookup_fn(name))
      snprintf(msg, sizeof msg, "%s: number of %s arguments unavailable for built-in function objects", who,
               out ? "output" : "input");
    else
      snprintf(msg, sizeof msg, "%s: invalid function name: %s", who, name);
    free(name);
    oc_error("%s", msg);
  }
  return NULL;
}

/* ================================================================== */
/* UCRT libm routing (see octrt.h)                                     */
/* ================================================================== */
#ifdef OC_UCRT_LIBM
#undef acos
#undef asin
#undef atan
#undef acosh
#undef asinh
#undef atanh
#undef cbrt
#undef cos
#undef cosh
#undef erf
#undef erfc
#undef exp
#undef exp2
#undef expm1
#undef log
#undef log10
#undef log1p
#undef log2
#undef sin
#undef sinh
#undef tan
#undef tanh
#undef tgamma
#undef atan2
#undef hypot
#undef pow
#undef acosf
#undef asinf
#undef atanf
#undef acoshf
#undef asinhf
#undef atanhf
#undef cbrtf
#undef cosf
#undef coshf
#undef erff
#undef erfcf
#undef expf
#undef exp2f
#undef expm1f
#undef logf
#undef log10f
#undef log1pf
#undef log2f
#undef sinf
#undef sinhf
#undef tanf
#undef tanhf
#undef tgammaf
#undef atan2f
#undef powf
static double (*cr_lm_acos)(double) = acos;
double oc_m_acos(double x) { return cr_lm_acos(x); }
static double (*cr_lm_asin)(double) = asin;
double oc_m_asin(double x) { return cr_lm_asin(x); }
static double (*cr_lm_atan)(double) = atan;
double oc_m_atan(double x) { return cr_lm_atan(x); }
static double (*cr_lm_acosh)(double) = acosh;
double oc_m_acosh(double x) { return cr_lm_acosh(x); }
static double (*cr_lm_asinh)(double) = asinh;
double oc_m_asinh(double x) { return cr_lm_asinh(x); }
static double (*cr_lm_atanh)(double) = atanh;
double oc_m_atanh(double x) { return cr_lm_atanh(x); }
static double (*cr_lm_cbrt)(double) = cbrt;
double oc_m_cbrt(double x) { return cr_lm_cbrt(x); }
static double (*cr_lm_cos)(double) = cos;
double oc_m_cos(double x) { return cr_lm_cos(x); }
static double (*cr_lm_cosh)(double) = cosh;
double oc_m_cosh(double x) { return cr_lm_cosh(x); }
static double (*cr_lm_erf)(double) = erf;
double oc_m_erf(double x) { return cr_lm_erf(x); }
static double (*cr_lm_erfc)(double) = erfc;
double oc_m_erfc(double x) { return cr_lm_erfc(x); }
static double (*cr_lm_exp)(double) = exp;
double oc_m_exp(double x) { return cr_lm_exp(x); }
static double (*cr_lm_exp2)(double) = exp2;
double oc_m_exp2(double x) { return cr_lm_exp2(x); }
static double (*cr_lm_expm1)(double) = expm1;
double oc_m_expm1(double x) { return cr_lm_expm1(x); }
static double (*cr_lm_log)(double) = log;
double oc_m_log(double x) { return cr_lm_log(x); }
static double (*cr_lm_log10)(double) = log10;
double oc_m_log10(double x) { return cr_lm_log10(x); }
static double (*cr_lm_log1p)(double) = log1p;
double oc_m_log1p(double x) { return cr_lm_log1p(x); }
static double (*cr_lm_log2)(double) = log2;
double oc_m_log2(double x) { return cr_lm_log2(x); }
static double (*cr_lm_sin)(double) = sin;
double oc_m_sin(double x) { return cr_lm_sin(x); }
static double (*cr_lm_sinh)(double) = sinh;
double oc_m_sinh(double x) { return cr_lm_sinh(x); }
static double (*cr_lm_tan)(double) = tan;
double oc_m_tan(double x) { return cr_lm_tan(x); }
static double (*cr_lm_tanh)(double) = tanh;
double oc_m_tanh(double x) { return cr_lm_tanh(x); }
static double (*cr_lm_tgamma)(double) = tgamma;
double oc_m_tgamma(double x) { return cr_lm_tgamma(x); }
static double (*cr_lm_atan2)(double, double) = atan2;
double oc_m_atan2(double x, double y) { return cr_lm_atan2(x, y); }
static double (*cr_lm_hypot)(double, double) = hypot;
double oc_m_hypot(double x, double y) { return cr_lm_hypot(x, y); }
static double (*cr_lm_pow)(double, double) = pow;
double oc_m_pow(double x, double y) { return cr_lm_pow(x, y); }
static float (*cr_lm_acosf)(float) = acosf;
float oc_m_acosf(float x) { return cr_lm_acosf(x); }
static float (*cr_lm_asinf)(float) = asinf;
float oc_m_asinf(float x) { return cr_lm_asinf(x); }
static float (*cr_lm_atanf)(float) = atanf;
float oc_m_atanf(float x) { return cr_lm_atanf(x); }
static float (*cr_lm_acoshf)(float) = acoshf;
float oc_m_acoshf(float x) { return cr_lm_acoshf(x); }
static float (*cr_lm_asinhf)(float) = asinhf;
float oc_m_asinhf(float x) { return cr_lm_asinhf(x); }
static float (*cr_lm_atanhf)(float) = atanhf;
float oc_m_atanhf(float x) { return cr_lm_atanhf(x); }
static float (*cr_lm_cbrtf)(float) = cbrtf;
float oc_m_cbrtf(float x) { return cr_lm_cbrtf(x); }
static float (*cr_lm_cosf)(float) = cosf;
float oc_m_cosf(float x) { return cr_lm_cosf(x); }
static float (*cr_lm_coshf)(float) = coshf;
float oc_m_coshf(float x) { return cr_lm_coshf(x); }
static float (*cr_lm_erff)(float) = erff;
float oc_m_erff(float x) { return cr_lm_erff(x); }
static float (*cr_lm_erfcf)(float) = erfcf;
float oc_m_erfcf(float x) { return cr_lm_erfcf(x); }
static float (*cr_lm_expf)(float) = expf;
float oc_m_expf(float x) { return cr_lm_expf(x); }
static float (*cr_lm_exp2f)(float) = exp2f;
float oc_m_exp2f(float x) { return cr_lm_exp2f(x); }
static float (*cr_lm_expm1f)(float) = expm1f;
float oc_m_expm1f(float x) { return cr_lm_expm1f(x); }
static float (*cr_lm_logf)(float) = logf;
float oc_m_logf(float x) { return cr_lm_logf(x); }
static float (*cr_lm_log10f)(float) = log10f;
float oc_m_log10f(float x) { return cr_lm_log10f(x); }
static float (*cr_lm_log1pf)(float) = log1pf;
float oc_m_log1pf(float x) { return cr_lm_log1pf(x); }
static float (*cr_lm_log2f)(float) = log2f;
float oc_m_log2f(float x) { return cr_lm_log2f(x); }
static float (*cr_lm_sinf)(float) = sinf;
float oc_m_sinf(float x) { return cr_lm_sinf(x); }
static float (*cr_lm_sinhf)(float) = sinhf;
float oc_m_sinhf(float x) { return cr_lm_sinhf(x); }
static float (*cr_lm_tanf)(float) = tanf;
float oc_m_tanf(float x) { return cr_lm_tanf(x); }
static float (*cr_lm_tanhf)(float) = tanhf;
float oc_m_tanhf(float x) { return cr_lm_tanhf(x); }
static float (*cr_lm_tgammaf)(float) = tgammaf;
float oc_m_tgammaf(float x) { return cr_lm_tgammaf(x); }
static float (*cr_lm_atan2f)(float, float) = atan2f;
float oc_m_atan2f(float x, float y) { return cr_lm_atan2f(x, y); }
static float (*cr_lm_powf)(float, float) = powf;
float oc_m_powf(float x, float y) { return cr_lm_powf(x, y); }
static void cr_libm_init(void) {
  HMODULE h;
  FARPROC p;
  if (getenv("OCTC_STATIC_LIBM")) return; /* keep the toolchain's libm */
  h = LoadLibraryA("ucrtbase.dll");
  if (!h) return;
  if ((p = GetProcAddress(h, "acos")) != NULL) memcpy(&cr_lm_acos, &p, sizeof p);
  if ((p = GetProcAddress(h, "asin")) != NULL) memcpy(&cr_lm_asin, &p, sizeof p);
  if ((p = GetProcAddress(h, "atan")) != NULL) memcpy(&cr_lm_atan, &p, sizeof p);
  if ((p = GetProcAddress(h, "acosh")) != NULL) memcpy(&cr_lm_acosh, &p, sizeof p);
  if ((p = GetProcAddress(h, "asinh")) != NULL) memcpy(&cr_lm_asinh, &p, sizeof p);
  if ((p = GetProcAddress(h, "atanh")) != NULL) memcpy(&cr_lm_atanh, &p, sizeof p);
  if ((p = GetProcAddress(h, "cbrt")) != NULL) memcpy(&cr_lm_cbrt, &p, sizeof p);
  if ((p = GetProcAddress(h, "cos")) != NULL) memcpy(&cr_lm_cos, &p, sizeof p);
  if ((p = GetProcAddress(h, "cosh")) != NULL) memcpy(&cr_lm_cosh, &p, sizeof p);
  if ((p = GetProcAddress(h, "erf")) != NULL) memcpy(&cr_lm_erf, &p, sizeof p);
  if ((p = GetProcAddress(h, "erfc")) != NULL) memcpy(&cr_lm_erfc, &p, sizeof p);
  if ((p = GetProcAddress(h, "exp")) != NULL) memcpy(&cr_lm_exp, &p, sizeof p);
  if ((p = GetProcAddress(h, "exp2")) != NULL) memcpy(&cr_lm_exp2, &p, sizeof p);
  if ((p = GetProcAddress(h, "expm1")) != NULL) memcpy(&cr_lm_expm1, &p, sizeof p);
  if ((p = GetProcAddress(h, "log")) != NULL) memcpy(&cr_lm_log, &p, sizeof p);
  if ((p = GetProcAddress(h, "log10")) != NULL) memcpy(&cr_lm_log10, &p, sizeof p);
  if ((p = GetProcAddress(h, "log1p")) != NULL) memcpy(&cr_lm_log1p, &p, sizeof p);
  if ((p = GetProcAddress(h, "log2")) != NULL) memcpy(&cr_lm_log2, &p, sizeof p);
  if ((p = GetProcAddress(h, "sin")) != NULL) memcpy(&cr_lm_sin, &p, sizeof p);
  if ((p = GetProcAddress(h, "sinh")) != NULL) memcpy(&cr_lm_sinh, &p, sizeof p);
  if ((p = GetProcAddress(h, "tan")) != NULL) memcpy(&cr_lm_tan, &p, sizeof p);
  if ((p = GetProcAddress(h, "tanh")) != NULL) memcpy(&cr_lm_tanh, &p, sizeof p);
  if ((p = GetProcAddress(h, "tgamma")) != NULL) memcpy(&cr_lm_tgamma, &p, sizeof p);
  if ((p = GetProcAddress(h, "atan2")) != NULL) memcpy(&cr_lm_atan2, &p, sizeof p);
  if ((p = GetProcAddress(h, "hypot")) != NULL) memcpy(&cr_lm_hypot, &p, sizeof p);
  if ((p = GetProcAddress(h, "pow")) != NULL) memcpy(&cr_lm_pow, &p, sizeof p);
  if ((p = GetProcAddress(h, "acosf")) != NULL) memcpy(&cr_lm_acosf, &p, sizeof p);
  if ((p = GetProcAddress(h, "asinf")) != NULL) memcpy(&cr_lm_asinf, &p, sizeof p);
  if ((p = GetProcAddress(h, "atanf")) != NULL) memcpy(&cr_lm_atanf, &p, sizeof p);
  if ((p = GetProcAddress(h, "acoshf")) != NULL) memcpy(&cr_lm_acoshf, &p, sizeof p);
  if ((p = GetProcAddress(h, "asinhf")) != NULL) memcpy(&cr_lm_asinhf, &p, sizeof p);
  if ((p = GetProcAddress(h, "atanhf")) != NULL) memcpy(&cr_lm_atanhf, &p, sizeof p);
  if ((p = GetProcAddress(h, "cbrtf")) != NULL) memcpy(&cr_lm_cbrtf, &p, sizeof p);
  if ((p = GetProcAddress(h, "cosf")) != NULL) memcpy(&cr_lm_cosf, &p, sizeof p);
  if ((p = GetProcAddress(h, "coshf")) != NULL) memcpy(&cr_lm_coshf, &p, sizeof p);
  if ((p = GetProcAddress(h, "erff")) != NULL) memcpy(&cr_lm_erff, &p, sizeof p);
  if ((p = GetProcAddress(h, "erfcf")) != NULL) memcpy(&cr_lm_erfcf, &p, sizeof p);
  if ((p = GetProcAddress(h, "expf")) != NULL) memcpy(&cr_lm_expf, &p, sizeof p);
  if ((p = GetProcAddress(h, "exp2f")) != NULL) memcpy(&cr_lm_exp2f, &p, sizeof p);
  if ((p = GetProcAddress(h, "expm1f")) != NULL) memcpy(&cr_lm_expm1f, &p, sizeof p);
  if ((p = GetProcAddress(h, "logf")) != NULL) memcpy(&cr_lm_logf, &p, sizeof p);
  if ((p = GetProcAddress(h, "log10f")) != NULL) memcpy(&cr_lm_log10f, &p, sizeof p);
  if ((p = GetProcAddress(h, "log1pf")) != NULL) memcpy(&cr_lm_log1pf, &p, sizeof p);
  if ((p = GetProcAddress(h, "log2f")) != NULL) memcpy(&cr_lm_log2f, &p, sizeof p);
  if ((p = GetProcAddress(h, "sinf")) != NULL) memcpy(&cr_lm_sinf, &p, sizeof p);
  if ((p = GetProcAddress(h, "sinhf")) != NULL) memcpy(&cr_lm_sinhf, &p, sizeof p);
  if ((p = GetProcAddress(h, "tanf")) != NULL) memcpy(&cr_lm_tanf, &p, sizeof p);
  if ((p = GetProcAddress(h, "tanhf")) != NULL) memcpy(&cr_lm_tanhf, &p, sizeof p);
  if ((p = GetProcAddress(h, "tgammaf")) != NULL) memcpy(&cr_lm_tgammaf, &p, sizeof p);
  if ((p = GetProcAddress(h, "atan2f")) != NULL) memcpy(&cr_lm_atan2f, &p, sizeof p);
  if ((p = GetProcAddress(h, "powf")) != NULL) memcpy(&cr_lm_powf, &p, sizeof p);
}
/* the runtime is also built as one translation unit: re-enable the routing for what follows */
#define acos(x) oc_m_acos(x)
#define asin(x) oc_m_asin(x)
#define atan(x) oc_m_atan(x)
#define acosh(x) oc_m_acosh(x)
#define asinh(x) oc_m_asinh(x)
#define atanh(x) oc_m_atanh(x)
#define cbrt(x) oc_m_cbrt(x)
#define cos(x) oc_m_cos(x)
#define cosh(x) oc_m_cosh(x)
#define erf(x) oc_m_erf(x)
#define erfc(x) oc_m_erfc(x)
#define exp(x) oc_m_exp(x)
#define exp2(x) oc_m_exp2(x)
#define expm1(x) oc_m_expm1(x)
#define log(x) oc_m_log(x)
#define log10(x) oc_m_log10(x)
#define log1p(x) oc_m_log1p(x)
#define log2(x) oc_m_log2(x)
#define sin(x) oc_m_sin(x)
#define sinh(x) oc_m_sinh(x)
#define tan(x) oc_m_tan(x)
#define tanh(x) oc_m_tanh(x)
#define tgamma(x) oc_m_tgamma(x)
#define acosf(x) oc_m_acosf(x)
#define asinf(x) oc_m_asinf(x)
#define atanf(x) oc_m_atanf(x)
#define acoshf(x) oc_m_acoshf(x)
#define asinhf(x) oc_m_asinhf(x)
#define atanhf(x) oc_m_atanhf(x)
#define cbrtf(x) oc_m_cbrtf(x)
#define cosf(x) oc_m_cosf(x)
#define coshf(x) oc_m_coshf(x)
#define erff(x) oc_m_erff(x)
#define erfcf(x) oc_m_erfcf(x)
#define expf(x) oc_m_expf(x)
#define exp2f(x) oc_m_exp2f(x)
#define expm1f(x) oc_m_expm1f(x)
#define logf(x) oc_m_logf(x)
#define log10f(x) oc_m_log10f(x)
#define log1pf(x) oc_m_log1pf(x)
#define log2f(x) oc_m_log2f(x)
#define sinf(x) oc_m_sinf(x)
#define sinhf(x) oc_m_sinhf(x)
#define tanf(x) oc_m_tanf(x)
#define tanhf(x) oc_m_tanhf(x)
#define tgammaf(x) oc_m_tgammaf(x)
#define atan2(x, y) oc_m_atan2(x, y)
#define hypot(x, y) oc_m_hypot(x, y)
#define pow(x, y) oc_m_pow(x, y)
#define atan2f(x, y) oc_m_atan2f(x, y)
#define powf(x, y) oc_m_powf(x, y)
#else
static void cr_libm_init(void) {}
#endif
