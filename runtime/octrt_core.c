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
#include <windows.h>
#endif

/* ================================================================== */
/* Memory                                                              */
/* ================================================================== */
static OV *cr_freelist = NULL;

void *oc_malloc(size_t n) {
  void *p = malloc(n ? n : 1);
  if (!p) { fputs("error: out of memory\n", stderr); exit(1); }
  return p;
}
void *oc_calloc(size_t n, size_t sz) {
  void *p = calloc(n ? n : 1, sz ? sz : 1);
  if (!p) { fputs("error: out of memory\n", stderr); exit(1); }
  return p;
}
void *oc_realloc(void *p, size_t n) {
  void *q = realloc(p, n ? n : 1);
  if (!q) { fputs("error: out of memory\n", stderr); exit(1); }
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
  n = r * c;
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
  for (k = 1; k < (nd < 2 ? 2 : nd); k++) c *= k < nd ? dims[k] : 1;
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
  for (k = 1; k < nd; k++) c *= dims[k] < 0 ? 0 : dims[k];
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
  nc = v->cap * 2;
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
  w->f = cr_func_dup(v->f);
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
    x = x < 0 ? -floor(-x + 0.5) : floor(x + 0.5);
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
  }
  if (cls == OC_SINGLE) return (double)(float)x;
  if (cls == OC_LOGICAL) return x != 0 ? 1.0 : 0.0;
  return x;
}

/* ================================================================== */
/* Conversions                                                         */
/* ================================================================== */
double oc_to_double(const OV *v, const char *ctx) {
  if (v->sp) { OV *f = oc_sp_full(v); double d = oc_to_double(f, ctx); oc_unref(f); return d; }
  if (v->cls > OC_UINT64) oc_error("%s: wrong type argument '%s'", ctx ? ctx : "value", oc_class_name(v->cls));
  if (oc_numel(v) < 1) oc_error("%s: argument must not be empty", ctx ? ctx : "value");
  return v->re[0];
}
oc_idx oc_to_index(const OV *v, const char *ctx) {
  double d = oc_to_double(v, ctx);
  if (d != floor(d) || d < 1) oc_error("%s: index must be a positive integer", ctx ? ctx : "index");
  return (oc_idx)d;
}
int oc_to_int(const OV *v, const char *ctx) {
  double d = oc_to_double(v, ctx);
  if (d != d) oc_error("%s: NaN is not a valid integer", ctx ? ctx : "value");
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
        oc_error("logical: NaN can't be converted to logical value");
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
  if (a->cls == OC_OBJECT || b->cls == OC_OBJECT) return a == b;
  if (a->sp || b->sp) return oc_sp_isequal(a, b);
  if (a->r != b->r || a->c != b->c) return 0;
  n = oc_numel(a);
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
  if (a->cls == OC_FUNC) return a->f->fn == b->f->fn;
  return 0;
}

/* ================================================================== */
/* Errors, warnings, try/catch                                         */
/* ================================================================== */
static oc_try *cr_try_top = NULL;
static char *cr_err_msg = NULL;
static char *cr_err_id = NULL;
static OV *cr_err_stack = NULL;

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

static void cr_set_error(const char *id, char *msg) {
  free(cr_err_msg);
  free(cr_err_id);
  cr_err_msg = msg;
  cr_err_id = oc_strdup(id ? id : "");
}

static OC_NORETURN void cr_raise(void) {
  if (cr_try_top) longjmp(cr_try_top->jb, 1);
  fflush(stdout);
  fprintf(stderr, "error: %s\n", cr_err_msg ? cr_err_msg : "unknown error");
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
  if (oc_numel(v) == 1) return v->re[0] == c->re[0] && (v->im ? v->im[0] : 0.0) == (c->im ? c->im[0] : 0.0);
  return oc_isequal(v, c);
}

typedef struct cr_wstate {
  char *id;
  int off;
  struct cr_wstate *next;
} cr_wstate;
static cr_wstate *cr_wlist = NULL;
static int cr_warn_all_off = 0;
static char *cr_last_warn = NULL;

static int cr_warning_enabled(const char *id) {
  cr_wstate *w;
  if (id && *id)
    for (w = cr_wlist; w; w = w->next)
      if (strcmp(w->id, id) == 0) return !w->off;
  return !cr_warn_all_off;
}
static void cr_warning_set(const char *id, int off) {
  cr_wstate *w;
  for (w = cr_wlist; w; w = w->next)
    if (strcmp(w->id, id) == 0) {
      w->off = off;
      return;
    }
  w = (cr_wstate *)oc_calloc(1, sizeof(cr_wstate));
  w->id = oc_strdup(id);
  w->off = off;
  w->next = cr_wlist;
  cr_wlist = w;
}

static void cr_emit_warning(const char *id, char *msg) {
  if (!cr_warning_enabled(id)) {
    free(msg);
    return;
  }
  fflush(stdout);
  fprintf(stderr, "warning: %s\n", msg);
  fflush(stderr);
  free(cr_last_warn);
  cr_last_warn = msg;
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
  cr_try_top = t;
}
void oc_try_pop(void) {
  if (cr_try_top) cr_try_top = cr_try_top->prev;
}
void oc_try_caught(oc_try *t) {
  cr_try_top = t->prev;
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
  st = oc_struct_new(0, 1);
  oc_struct_addfield(st, "file");
  oc_struct_addfield(st, "name");
  oc_struct_addfield(st, "line");
  oc_struct_addfield(st, "column");
  oc_struct_set(s, 0, "stack", cr_err_stack ? oc_ref(cr_err_stack) : st);
  if (cr_err_stack) oc_unref(st);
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
  if (fh->cls == OC_FUNC) {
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

/* ================================================================== */
/* Helpers                                                             */
/* ================================================================== */
void oc_nargchk(const char *fname, int nin, int lo, int hi) {
  if (nin < lo || (hi >= 0 && nin > hi)) oc_error("Invalid call to %s", fname);
}
void oc_nargoutchk(const char *fname, int nout, int hi) {
  if (nout > hi) oc_error("%s: function called with too many outputs", fname);
}
int oc_parse_dims_nd(const char *fname, int nin, OV **in, int *ndp, oc_idx *dims, int def_cls) {
  int cls = def_cls, n = nin, i, nd = 0;
  while (n > 0 && in[n - 1]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[n - 1]);
    int k = oc_class_from_name(s);
    free(s);
    if (k < 0) {
      if (n >= 2 && oc_str_eq(in[n - 2], "like")) {
        cls = in[n - 1]->cls;
        n -= 2;
        continue;
      }
      oc_error("%s: invalid class name or dimension argument", fname);
    }
    cls = k;
    n--;
  }
  if (n >= 2 && in[n - 2]->cls == OC_CHAR && oc_str_eq(in[n - 2], "like")) {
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
      if (x != x) oc_error("%s: NaN is invalid as size specification", fname);
      dims[0] = dims[1] = x < 0 ? 0 : (oc_idx)x;
      nd = 2;
    } else if (k >= 2) {
      if (k > OC_MAXDIMS) oc_error("%s: too many dimensions", fname);
      for (i = 0; i < k; i++) {
        if (d->re[i] != d->re[i]) oc_error("%s: NaN is invalid as size specification", fname);
        dims[i] = d->re[i] < 0 ? 0 : (oc_idx)d->re[i];
      }
      nd = (int)k;
    } else {
      dims[0] = dims[1] = 0;
      nd = 2;
    }
  } else {
    if (n > OC_MAXDIMS) oc_error("%s: too many dimensions", fname);
    for (i = 0; i < n; i++) {
      double x = oc_to_double(in[i], fname);
      if (x != x) oc_error("%s: NaN is invalid as size specification", fname);
      dims[i] = x < 0 ? 0 : (oc_idx)x;
    }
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
  for (k = 1; k < nd; k++) *c *= d[k];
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
  if (r * c != oc_numel(v))
    oc_error("reshape: can't reshape %s array to %lldx%lld array", oc_dims_str(v), (long long)r, (long long)c);
  w = oc_copy(v);
  if (w->cls == OC_STRUCT || w->cls == OC_CELL || w->cls <= OC_UINT64) {
    w->r = r;
    w->c = c;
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
    if (scalar) { ld = ldmax; rd = rdmax; }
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
  if (x != x) snprintf(buf, bs, "%*s", width, "NaN");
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

static void cr_fmt_cplx(char *buf, size_t bs, double re, double im, const cr_rfmt *f, int width) {
  char a[64], b[64];
  cr_rfmt fi = *f;
  cr_fmt_num(a, sizeof(a), re, f, width);
  cr_fmt_num(b, sizeof(b), fabs(im), &fi, 0);
  if (im != im) snprintf(b, sizeof(b), "NaN");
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
            cr_fmt_cplx(buf, sizeof(buf), v->re[i + j * R], v->im[i + j * R], &f, f.fw);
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
      cr_fmt_cplx(buf, bs, v->re[0], v->im[0], &f, f.fw);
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
 * each formatted on its own like Octave. Returns 1 if v was handled. */
static int cr_print_nd_pages(OV *v, int ind) {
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
    printf("%s =\n\n", lbl);
    if (pg->cls == OC_CHAR) {
      cr_print_charmat(pg, ind);
      putchar('\n');
    } else if (psz == 1) {
      char buf[160];
      cr_scalar_str(buf, sizeof(buf), pg);
      cr_pad(ind);
      printf("%s\n\n", buf);
    } else
      cr_print_numeric_rows(pg, ind, 1);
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
      cr_print_nd_pages(v, ind);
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
  if (cr_print_nd_pages(v, ind)) return;
  if (v->magic == 3) printf("Diagonal Matrix\n\n");
  cr_print_numeric_rows(v, ind, 1);
}

void oc_display(OV *v, const char *name) { oc_print_value(v, name, 0); }

void oc_disp(OV *v) {
  oc_idx n = oc_numel(v), i, j;
  char buf[160];
  if (v->sp) { oc_sp_print(v, NULL, 1); return; }
  switch (v->cls) {
  case OC_CHAR:
    if (n == 0) {
      putchar('\n');
      return;
    }
    cr_print_charmat(v, 0);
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
    printf("%s\n", v->f->text ? v->f->text : v->f->name);
    return;
  default:
    break;
  }
  if (n == 0) return;
  if (cr_print_nd_pages(v, 0)) return;
  if (n == 1) {
    cr_scalar_str(buf, sizeof(buf), v);
    printf("%s\n", buf);
    return;
  }
  if (v->magic == 3) printf("Diagonal Matrix\n\n");
  cr_print_numeric_rows(v, 0, 0);
  if (v->magic == 3) putchar('\n');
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
  if (want_str && a->cls == OC_CHAR && d->ei == 0) {
    *str = oc_to_cstr(a);
    /* column-major order of a char matrix */
    if (a->r > 1) {
      oc_idx k, n = oc_numel(a);
      for (k = 0; k < n; k++) (*str)[k] = (char)(int)a->re[k];
    }
    d->ei = oc_numel(a);
    return 2;
  }
  *val = a->re[d->ei++];
  *str = NULL;
  return a->cls == OC_CHAR ? 3 : 1;
}

static void cr_pf_emit_num(cr_buf *b, const char *flags, int width, int prec, char conv, double x) {
  char spec[64], out[512];
  int isint = (x == floor(x)) && fabs(x) < 9.2e18;
  if (x != x || isinf(x)) {
    const char *t = x != x ? "NaN" : (x < 0 ? "-Inf" : "Inf");
    snprintf(spec, sizeof(spec), "%%%s%s*s", strchr(flags, '-') ? "-" : "", "");
    snprintf(out, sizeof(out), spec, width, t);
    cr_bputs(b, out);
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
        snprintf(spec, sizeof(spec), "%%%s*.*f", flags);
        snprintf(out, sizeof(out), spec, width, prec, x);
      } else {
        snprintf(spec, sizeof(spec), "%%%s*g", flags);
        snprintf(out, sizeof(out), spec, width, x);
      }
      cr_fix_exp(out);
    } else if (conv == 'c') {
      snprintf(spec, sizeof(spec), "%%%s*c", flags);
      snprintf(out, sizeof(out), spec, width, (int)x);
    } else if (prec < 0) {
      snprintf(spec, sizeof(spec), "%%%s*lld", flags);
      snprintf(out, sizeof(out), spec, width, (long long)x);
    } else {
      snprintf(spec, sizeof(spec), "%%%s*.*lld", flags);
      snprintf(out, sizeof(out), spec, width, prec, (long long)x);
    }
    break;
  case 'x':
  case 'X':
  case 'o':
    if (!isint || x < 0) {
      snprintf(spec, sizeof(spec), "%%%s*g", flags);
      snprintf(out, sizeof(out), spec, width, x);
    } else if (prec < 0) {
      snprintf(spec, sizeof(spec), "%%%s*ll%c", flags, conv);
      snprintf(out, sizeof(out), spec, width, (unsigned long long)x);
    } else {
      snprintf(spec, sizeof(spec), "%%%s*.*ll%c", flags, conv);
      snprintf(out, sizeof(out), spec, width, prec, (unsigned long long)x);
    }
    break;
  default: /* f F e E g G a */
    snprintf(spec, sizeof(spec), "%%%s*.*%c", flags, conv);
    snprintf(out, sizeof(out), spec, width, prec < 0 ? 6 : prec, x);
    cr_fix_exp(out);
    break;
  }
  cr_bputs(b, out);
}

char *oc_format(OV *fmtv, int nargs, OV **args, size_t *len) {
  cr_buf b = {NULL, 0, 0};
  char *fmt;
  size_t flen;
  cr_pfdata d;
  int any_args = 0, i;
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
  for (i = 0; i < nargs; i++)
    if (oc_numel(args[i]) > 0) any_args = 1;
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
        int nf = 0, width = 0, prec = -1;
        char conv;
        size_t start = p, q = p + 1;
        while (q < flen && strchr("-+ #0", fmt[q]) && nf < 15) flags[nf++] = fmt[q++];
        flags[nf] = 0;
        if (q < flen && fmt[q] == '*') {
          double wv;
          char *ws = NULL;
          q++;
          if (cr_pf_next(&d, 0, &wv, &ws)) width = (int)wv;
        } else {
          while (q < flen && isdigit((unsigned char)fmt[q])) width = width * 10 + (fmt[q++] - '0');
        }
        if (q < flen && fmt[q] == '.') {
          q++;
          prec = 0;
          if (q < flen && fmt[q] == '*') {
            double pv;
            char *ps = NULL;
            q++;
            if (cr_pf_next(&d, 0, &pv, &ps)) prec = (int)pv;
          } else {
            while (q < flen && isdigit((unsigned char)fmt[q])) prec = prec * 10 + (fmt[q++] - '0');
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
          if (any_args) {
            stop = 1;
            break;
          }
          /* no data at all: empty conversion */
          if (conv == 's' || conv == 'c') {
            char spec[32], out[256];
            snprintf(spec, sizeof(spec), "%%%s*s", flags);
            snprintf(out, sizeof(out), spec, width, "");
            cr_bputs(&b, out);
          }
          continue;
        }
        {
          double val = 0;
          char *str = NULL;
          int kind = cr_pf_next(&d, conv == 's', &val, &str);
          consumed = 1;
          if (kind == 4) {
            char spec[32], out[256];
            snprintf(spec, sizeof(spec), "%%%s*s", strchr(flags, '-') ? "-" : "");
            snprintf(out, sizeof(out), spec, width, "");
            cr_bputs(&b, out);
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
          } else if (conv == 's' || conv == 'c') {
            if (val == floor(val) && val >= 0 && val < 256) {
              char spec[32], out[256], cs[2];
              cs[0] = (char)(int)val;
              cs[1] = 0;
              snprintf(spec, sizeof(spec), "%%%s*s", flags);
              snprintf(out, sizeof(out), spec, width, cs);
              cr_bputs(&b, out);
            } else {
              char spec[32], out[256];
              snprintf(spec, sizeof(spec), "%%%s*.*g", flags);
              snprintf(out, sizeof(out), spec, width, prec < 0 ? 6 : prec, val);
              cr_fix_exp(out);
              cr_bputs(&b, out);
            }
          } else {
            cr_pf_emit_num(&b, flags, width, prec, conv, val);
          }
        }
      }
    }
    if (stop) break;
    if (!any_args || !cr_pf_has(&d) || !consumed || nconv == 0) break;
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

void oc_init(int argc, char **argv) {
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

OCB(disp) {
  OC_BI_PROLOGUE;
  oc_nargchk("disp", nin, 1, 2);
  if (nout > 0) {
    oc_error("disp: output capture is not supported by octc; use sprintf");
  }
  oc_disp(in[0]);
}
OCB(display) {
  OC_BI_PROLOGUE;
  oc_nargchk("display", nin, 1, 1);
  oc_display(in[0], "ans");
}
OCB(fdisp) {
  FILE *f;
  OC_BI_PROLOGUE;
  oc_nargchk("fdisp", nin, 2, 2);
  f = oc_fid_file(cr_get_fid(in[0]));
  if (f == stdout) oc_disp(in[1]);
  else {
    fflush(stdout);
    oc_disp(in[1]);
  }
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
OCB(sprintf) {
  size_t n;
  char *s;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to sprintf");
  s = oc_format(in[0], nin - 1, in + 1, &n);
  out[0] = oc_strn(s, n);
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
  if (nin - k == 1) {
    /* single template argument: still a format (Octave processes it) */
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
    size_t l = strlen(msg);
    while (l > 0 && msg[l - 1] == '\n') msg[--l] = 0;
  }
  cr_set_error(id ? id : "", msg);
  free(id);
  cr_raise();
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
  if (nin == 1 || (nin >= 2 && in[1]->cls == OC_CHAR && in[0]->cls != OC_CHAR)) {
    oc_idx i, n = oc_numel(in[0]);
    int ok = in[0]->cls <= OC_UINT64;
    for (i = 0; ok && i < n; i++)
      if (in[0]->re[i] == 0) ok = 0;
    if (!ok) {
      if (nin >= 2) {
        size_t len;
        char *m = oc_format(in[1], nin - 2, in + 2, &len);
        cr_set_error("", m);
        cr_raise();
      }
      oc_error("assert (cond) failed");
    }
    return;
  }
  {
    double tol = nin >= 3 ? oc_to_double(in[2], "assert") : 0.0;
    if (!cr_assert_close(in[0], in[1], tol)) oc_error("ASSERT errors for:  assert (cond,expected,tol)\n\n  Observed and expected values differ");
  }
}
OCB(warning) {
  char *id = NULL, *msg;
  OC_BI_PROLOGUE;
  if (nin == 0) return;
  if (in[0]->cls == OC_CHAR && (oc_str_eq(in[0], "off") || oc_str_eq(in[0], "on") || oc_str_eq(in[0], "query") ||
                                oc_str_eq(in[0], "error"))) {
    int off = oc_str_eq(in[0], "off");
    if (oc_str_eq(in[0], "query")) return;
    if (nin < 2 || oc_str_eq(in[1], "all")) {
      cr_warn_all_off = off;
      if (!off) {
        cr_wstate *w;
        for (w = cr_wlist; w; w = w->next) w->off = 0;
      }
    } else {
      char *s = oc_to_cstr(in[1]);
      cr_warning_set(s, off);
      free(s);
    }
    return;
  }
  if (in[0]->cls == OC_STRUCT) return;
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
  (void)errh;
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
      oc_call(fh, nargs, args, nout, o);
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
        for (e = 0; e < n; e++) {
          OV *x = in[1]->cell[e];
          double v = 0;
          switch (li) {
          case 0: v = oc_isempty(x); break;
          case 1: v = oc_isempty(x) ? 0 : (double)(x->r > x->c ? x->r : x->c); break;
          case 2:
          case 4: v = (double)oc_numel(x); break;
          case 3: v = 2; break;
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
OCB(fopen) {
  char *name, *mode;
  FILE *f;
  OC_BI_PROLOGUE;
  oc_nargchk("fopen", nin, 1, 4);
  if (in[0]->cls != OC_CHAR) oc_error("fopen: FILENAME must be a string");
  if (oc_str_eq(in[0], "all")) {
    out[0] = oc_empty();
    return;
  }
  name = oc_to_cstr(in[0]);
  mode = nin >= 2 ? oc_to_cstr(in[1]) : oc_strdup("r");
  {
    /* Octave accepts 'rt', 'wt', 'r+' ... ; C needs 'b' for binary semantics */
    char m[8];
    size_t k = 0, i;
    for (i = 0; mode[i] && k < 5; i++)
      if (mode[i] != 't' && mode[i] != 'b') m[k++] = mode[i];
    m[k++] = 'b';
    m[k] = 0;
    f = fopen(name, m);
  }
  if (!f) {
    out[0] = oc_scalar(-1);
    if (nout > 1) out[1] = oc_str("No such file or directory");
  } else {
    out[0] = oc_scalar(oc_fid_open(f, name, mode));
    if (nout > 1) out[1] = oc_str("");
  }
  free(name);
  free(mode);
}
OCB(fclose) {
  OC_BI_PROLOGUE;
  oc_nargchk("fclose", nin, 1, 1);
  if (in[0]->cls == OC_CHAR && oc_str_eq(in[0], "all")) {
    int i;
    for (i = 0; i < cr_nfiles; i++)
      if (cr_files[i].f) oc_fid_close(i + 3);
    out[0] = oc_scalar(0);
    return;
  }
  out[0] = oc_scalar(oc_fid_close((int)oc_to_double(in[0], "fclose")));
}
static OV *cr_getline(int fid, int keepnl) {
  FILE *f = oc_fid_file(fid);
  cr_buf b = {NULL, 0, 0};
  int ch, got = 0;
  if (f == stdin) fflush(stdout);
  while ((ch = fgetc(f)) != EOF) {
    got = 1;
    if (ch == '\r') {
      int c2 = fgetc(f);
      if (c2 != '\n' && c2 != EOF) ungetc(c2, f);
      if (keepnl) cr_bputc(&b, '\n');
      break;
    }
    if (ch == '\n') {
      if (keepnl) cr_bputc(&b, '\n');
      break;
    }
    cr_bputc(&b, (char)ch);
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
OCB(feof) {
  FILE *f;
  int ch;
  OC_BI_PROLOGUE;
  oc_nargchk("feof", nin, 1, 1);
  f = oc_fid_file((int)oc_to_double(in[0], "feof"));
  ch = fgetc(f);
  if (ch == EOF) {
    out[0] = oc_logical(1);
    return;
  }
  ungetc(ch, f);
  out[0] = oc_logical(0);
}
OCB(fread) {
  FILE *f;
  cr_buf b = {NULL, 0, 0};
  double lim = INFINITY;
  int as_char = 0;
  oc_idx i;
  OV *r;
  char tmp[4096];
  OC_BI_PROLOGUE;
  oc_nargchk("fread", nin, 1, 5);
  f = oc_fid_file((int)oc_to_double(in[0], "fread"));
  if (nin >= 2 && oc_numel(in[1]) >= 1) lim = in[1]->re[0] * (oc_numel(in[1]) > 1 ? in[1]->re[1] : 1);
  if (nin >= 3 && in[2]->cls == OC_CHAR) {
    char *p = oc_to_cstr(in[2]);
    if (strstr(p, "=>char") || strcmp(p, "*char") == 0) as_char = 1;
    free(p);
  }
  while ((double)b.n < lim) {
    size_t want = sizeof(tmp), got;
    if (lim - (double)b.n < (double)want) want = (size_t)(lim - (double)b.n);
    got = fread(tmp, 1, want, f);
    if (got == 0) break;
    cr_bput(&b, tmp, got);
  }
  r = oc_alloc(as_char ? OC_CHAR : OC_DOUBLE, (oc_idx)b.n, b.n ? 1 : 0);
  for (i = 0; i < (oc_idx)b.n; i++) r->re[i] = (double)(unsigned char)b.s[i];
  free(b.s);
  out[0] = r;
  if (nout > 1) out[1] = oc_scalar((double)oc_numel(r));
}
OCB(fwrite) {
  FILE *f;
  oc_idx i, n;
  OC_BI_PROLOGUE;
  oc_nargchk("fwrite", nin, 2, 5);
  f = oc_fid_file((int)oc_to_double(in[0], "fwrite"));
  if (in[1]->cls > OC_UINT64) oc_error("fwrite: invalid DATA");
  n = oc_numel(in[1]);
  for (i = 0; i < n; i++) fputc((int)(unsigned char)(int)in[1]->re[i], f);
  out[0] = oc_scalar((double)n);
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

static OV *cr_num2str_impl(OV *x, OV *arg) {
  oc_idx n = oc_numel(x), R = x->r, C = x->c, i, j;
  char **rows;
  char *joined;
  OV *res;
  char fmt[64];
  if (x->cls == OC_CHAR) return oc_ref(x);
  if (x->cls > OC_UINT64) oc_error("num2str: X must be a numeric, logical, or character array");
  if (n == 0) return oc_alloc(OC_CHAR, 0, 0);
  if (arg && arg->cls == OC_CHAR) {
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
  if (x->im) {
    /* complex: real+imag i */
    cr_buf b = {NULL, 0, 0};
    for (i = 0; i < R; i++) {
      if (i) cr_bputc(&b, '\n');
      for (j = 0; j < C; j++) {
        double re = x->re[i + j * R], im = x->im[i + j * R];
        char t[128];
        snprintf(t, sizeof(t), "%s%.5g%c%.5gi", j ? "  " : "", re, im < 0 ? '-' : '+', fabs(im));
        cr_fix_exp(t);
        cr_bputs(&b, t);
      }
    }
    res = cr_rows_to_charmat(b.s ? b.s : oc_strdup(""));
    free(b.s);
    return res;
  }
  {
    int all_int = 1, anyneg = 0;
    double mx = 0;
    for (i = 0; i < n; i++) {
      double v = x->re[i];
      if (v != v || isinf(v)) {
        if (isinf(v) && v < 0) anyneg = 1;
        continue;
      }
      if (v != floor(v)) all_int = 0;
      if (v < 0) anyneg = 1;
      if (fabs(v) > mx) mx = fabs(v);
    }
    if (arg) {
      int p = (int)oc_to_double(arg, "num2str");
      if (n == 1) snprintf(fmt, sizeof(fmt), "%%.%dg", p);
      else snprintf(fmt, sizeof(fmt), "%%%d.%dg", p + 7 + anyneg, p);
    } else if (all_int || x->cls == OC_LOGICAL || oc_isint_cls(x->cls)) {
      int ndgt = mx > 0 ? (int)floor(log10(mx)) : 0;
      ndgt += 3;
      if (anyneg) ndgt++;
      if (n == 1) snprintf(fmt, sizeof(fmt), "%%d");
      else snprintf(fmt, sizeof(fmt), "%%%d.0f", ndgt);
    } else {
      int ndgt = mx > 0 ? (int)floor(log10(mx)) : 0;
      ndgt = ndgt + 5;
      if (ndgt < 5) ndgt = 5;
      if (ndgt > 16) ndgt = 16;
      if (n == 1) snprintf(fmt, sizeof(fmt), "%%%d.%dg", ndgt + 7 + anyneg, ndgt);
      else snprintf(fmt, sizeof(fmt), "%%%d.%dg", ndgt + 7 + anyneg, ndgt);
    }
    rows = (char **)oc_malloc(sizeof(char *) * (size_t)R);
    for (i = 0; i < R; i++) {
      cr_buf b = {NULL, 0, 0};
      for (j = 0; j < C; j++) {
        double v = x->re[i + j * R];
        char t[128];
        if (v != v || isinf(v)) {
          int w = 0;
          const char *q = fmt + 1;
          while (isdigit((unsigned char)*q)) w = w * 10 + (*q++ - '0');
          snprintf(t, sizeof(t), "%*s", w, v != v ? "NaN" : (v < 0 ? "-Inf" : "Inf"));
        } else if (strcmp(fmt, "%d") == 0) {
          snprintf(t, sizeof(t), "%.0f", v);
        } else {
          snprintf(t, sizeof(t), fmt, v);
          cr_fix_exp(t);
        }
        cr_bputs(&b, t);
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
OCB(int2str) {
  OV *r;
  oc_idx i, n;
  OC_BI_PROLOGUE;
  oc_nargchk("int2str", nin, 1, 1);
  if (in[0]->cls > OC_UINT64) oc_error("int2str: N must be a numeric, logical, or character array");
  r = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
  n = oc_numel(r);
  for (i = 0; i < n; i++) {
    double v = in[0]->re[i];
    r->re[i] = (v != v || isinf(v)) ? v : (v < 0 ? -floor(-v + 0.5) : floor(v + 0.5));
  }
  out[0] = cr_num2str_impl(r, NULL);
  oc_unref(r);
}
static void cr_mat2str_num(cr_buf *b, double v, int prec) {
  char t[64];
  if (v != v) cr_bputs(b, "NaN");
  else if (isinf(v)) cr_bputs(b, v < 0 ? "-Inf" : "Inf");
  else {
    snprintf(t, sizeof(t), "%.*g", prec, v);
    cr_fix_exp(t);
    cr_bputs(b, t);
  }
}
OCB(mat2str) {
  OV *x;
  int prec = 15;
  oc_idx i, j;
  cr_buf b = {NULL, 0, 0};
  int brackets;
  OC_BI_PROLOGUE;
  oc_nargchk("mat2str", nin, 1, 3);
  x = in[0];
  if (nin >= 2 && in[1]->cls != OC_CHAR) prec = (int)oc_to_double(in[1], "mat2str");
  if (x->cls > OC_UINT64) oc_error("mat2str: X must be two dimensional");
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
    if (brackets) cr_bputc(&b, '[');
    for (i = 0; i < x->r; i++) {
      if (i) cr_bputc(&b, ';');
      for (j = 0; j < x->c; j++) {
        double v = x->re[i + j * x->r];
        if (j) cr_bputc(&b, ' ');
        if (x->cls == OC_LOGICAL) cr_bputs(&b, v != 0 ? "true" : "false");
        else {
          cr_mat2str_num(&b, v, prec);
          if (x->im) {
            double im = x->im[i + j * x->r];
            if (im >= 0 || im != im) cr_bputc(&b, '+');
            cr_mat2str_num(&b, im, prec);
            cr_bputc(&b, 'i');
          }
        }
      }
    }
    if (oc_numel(x) == 0) {
      free(b.s);
      b.s = NULL;
      b.n = b.cap = 0;
      cr_bprintf(&b, "zeros(%lld,%lld)", (long long)x->r, (long long)x->c);
    } else if (brackets) cr_bputc(&b, ']');
  }
  out[0] = oc_str(b.s ? b.s : "");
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

/* ================================================================== */
/* Builtin table                                                       */
/* ================================================================== */
#define OC_BUILTIN(name) {#name, oc_bi_##name},
const oc_builtin_entry oc_builtin_table[] = {
#include "builtins.def"
};
#undef OC_BUILTIN
const int oc_builtin_count = (int)(sizeof(oc_builtin_table) / sizeof(oc_builtin_table[0]));
