/*
 * octrt_str.c - octc runtime builtins: types & predicates, cells & structs,
 * strings (incl. a compact backtracking regex engine), time & system, and
 * no-op compatibility shims for graphics/session commands.
 *
 * Amalgamated into one translation unit with the other runtime files: every
 * non-API helper is static and prefixed sx_.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "octrt.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <float.h>
#include <sys/types.h>
#include <sys/stat.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define SX_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#else
#include <unistd.h>
int setenv(const char *name, const char *value, int overwrite);
FILE *popen(const char *command, const char *type);
int pclose(FILE *stream);
int nanosleep(const struct timespec *req, struct timespec *rem);
#define SX_POPEN popen
#define SX_PCLOSE pclose
#if defined(S_ISDIR)
#define SX_ISDIR(m) S_ISDIR(m)
#elif defined(S_IFMT) && defined(S_IFDIR)
#define SX_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#else
#define SX_ISDIR(m) (((m) & 0170000) == 0040000)
#endif
#endif

/* ================================================================== */
/* Small helpers                                                       */
/* ================================================================== */
typedef struct { char *p; size_t n, cap; } sx_sb;

static void sx_sb_putn(sx_sb *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    size_t nc = b->cap ? b->cap * 2 : 64;
    while (nc < b->n + n + 1) nc *= 2;
    b->p = (char *)oc_realloc(b->p, nc);
    b->cap = nc;
  }
  if (n) memcpy(b->p + b->n, s, n);
  b->n += n;
  b->p[b->n] = 0;
}
static void sx_sb_putc(sx_sb *b, char c) { sx_sb_putn(b, &c, 1); }
static void sx_sb_puts(sx_sb *b, const char *s) { sx_sb_putn(b, s, strlen(s)); }

/* String value; empty results are 1x0 like Octave's computed strings. */
static OV *sx_s(const char *s, size_t n) {
  OV *v;
  size_t i;
  if (n == 0) return oc_alloc(OC_CHAR, 1, 0);
  v = oc_alloc(OC_CHAR, 1, (oc_idx)n);
  for (i = 0; i < n; i++) v->re[i] = (double)(unsigned char)s[i];
  return v;
}
static OV *sx_sz(const char *s) { return sx_s(s, strlen(s)); }

/* All elements as chars (column-major), NUL-terminated, malloc'd. */
static char *sx_buf(const OV *v, size_t *n) {
  size_t k = oc_hasdata_cls(v->cls) ? (size_t)oc_numel(v) : 0, i;
  char *s = (char *)oc_malloc(k + 1);
  for (i = 0; i < k; i++) s[i] = (char)(int)v->re[i];
  s[k] = 0;
  if (n) *n = k;
  return s;
}
static int sx_isstrrow(const OV *v) { return oc_isstr(v); }
static int sx_iscellstr(const OV *v) {
  oc_idx i;
  if (v->cls != OC_CELL) return 0;
  for (i = 0; i < oc_numel(v); i++)
    if (v->cell[i]->cls != OC_CHAR) return 0;
  return 1;
}
static char *sx_arg_str(OV *v, const char *fname, const char *what) {
  if (!sx_isstrrow(v)) oc_error("%s: %s must be a string", fname, what);
  return sx_buf(v, NULL);
}
static OV *sx_bool(int b) { return oc_logical(b ? 1 : 0); }
static OV *sx_rowvec(const double *x, oc_idx n) {
  OV *v = oc_alloc(OC_DOUBLE, 1, n);
  oc_idx i;
  for (i = 0; i < n; i++) v->re[i] = x[i];
  return v;
}
static int sx_isws(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r' || c == 0; }
static int sx_lc(int c) { return tolower((unsigned char)c); }

/* Rows collector for char(), strvcat(), strcat() */
typedef struct { char **r; size_t *len; int n, cap; } sx_rows;
static void sx_rows_add(sx_rows *R, const char *s, size_t n) {
  if (R->n == R->cap) {
    R->cap = R->cap ? R->cap * 2 : 8;
    R->r = (char **)oc_realloc(R->r, (size_t)R->cap * sizeof(char *));
    R->len = (size_t *)oc_realloc(R->len, (size_t)R->cap * sizeof(size_t));
  }
  R->r[R->n] = (char *)oc_malloc(n + 1);
  if (n) memcpy(R->r[R->n], s, n);
  R->r[R->n][n] = 0;
  R->len[R->n] = n;
  R->n++;
}
static void sx_rows_free(sx_rows *R) {
  int i;
  for (i = 0; i < R->n; i++) free(R->r[i]);
  free(R->r);
  free(R->len);
  R->r = NULL; R->len = NULL; R->n = R->cap = 0;
}
static void sx_rows_from(sx_rows *R, const OV *v, int keep_empty, const char *fname) {
  oc_idx i, j;
  if (v->cls == OC_CELL) {
    for (i = 0; i < oc_numel(v); i++) sx_rows_from(R, v->cell[i], keep_empty, fname);
    return;
  }
  if (!oc_hasdata_cls(v->cls)) oc_error("%s: wrong type argument '%s'", fname, oc_class_name(v->cls));
  if (oc_numel(v) == 0) {
    if (keep_empty) sx_rows_add(R, "", 0);
    return;
  }
  {
    char *tmp = (char *)oc_malloc((size_t)v->c + 1);
    for (i = 0; i < v->r; i++) {
      for (j = 0; j < v->c; j++) tmp[j] = (char)(int)v->re[i + j * v->r];
      sx_rows_add(R, tmp, (size_t)v->c);
    }
    free(tmp);
  }
}
static OV *sx_rows_mat(const sx_rows *R) {
  size_t mx = 0, k;
  int i;
  OV *m;
  if (R->n == 0) return oc_alloc(OC_CHAR, 0, 0);
  for (i = 0; i < R->n; i++) if (R->len[i] > mx) mx = R->len[i];
  m = oc_alloc(OC_CHAR, R->n, (oc_idx)mx);
  for (i = 0; i < R->n; i++)
    for (k = 0; k < mx; k++)
      m->re[i + (oc_idx)k * R->n] = k < R->len[i] ? (double)(unsigned char)R->r[i][k] : 32.0;
  return m;
}

/* ================================================================== */
/* Types & predicates                                                  */
/* ================================================================== */
static void sx_conv(const char *fname, int cls, int nin, OV **in, OV **out) {
  if (nin != 1) oc_error("Invalid call to %s", fname);
  out[0] = oc_convert(in[0], cls);
}
OCB(double) { OC_BI_PROLOGUE; sx_conv("double", OC_DOUBLE, nin, in, out); }
OCB(single) { OC_BI_PROLOGUE; sx_conv("single", OC_SINGLE, nin, in, out); }
OCB(logical) { OC_BI_PROLOGUE; sx_conv("logical", OC_LOGICAL, nin, in, out); }
OCB(int8) { OC_BI_PROLOGUE; sx_conv("int8", OC_INT8, nin, in, out); }
OCB(uint8) { OC_BI_PROLOGUE; sx_conv("uint8", OC_UINT8, nin, in, out); }
OCB(int16) { OC_BI_PROLOGUE; sx_conv("int16", OC_INT16, nin, in, out); }
OCB(uint16) { OC_BI_PROLOGUE; sx_conv("uint16", OC_UINT16, nin, in, out); }
OCB(int32) { OC_BI_PROLOGUE; sx_conv("int32", OC_INT32, nin, in, out); }
OCB(uint32) { OC_BI_PROLOGUE; sx_conv("uint32", OC_UINT32, nin, in, out); }
OCB(int64) { OC_BI_PROLOGUE; sx_conv("int64", OC_INT64, nin, in, out); }
OCB(uint64) { OC_BI_PROLOGUE; sx_conv("uint64", OC_UINT64, nin, in, out); }

OCB(char) {
  sx_rows R = {0};
  int k;
  OC_BI_PROLOGUE;
  if (nin == 0) { out[0] = oc_alloc(OC_CHAR, 0, 0); return; }
  if (nin == 1 && in[0]->cls == OC_CHAR) { out[0] = oc_ref(in[0]); return; }
  if (nin == 1 && in[0]->cls != OC_CELL) { out[0] = oc_convert(in[0], OC_CHAR); return; }
  for (k = 0; k < nin; k++) sx_rows_from(&R, in[k], 1, "char");
  out[0] = sx_rows_mat(&R);
  sx_rows_free(&R);
}

OCB(cast) {
  char *cn;
  int cls;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to cast");
  cn = sx_arg_str(in[1], "cast", "TYPE");
  cls = oc_class_from_name(cn);
  if (cls < 0 || cls >= OC_CELL) {
    free(cn);
    oc_error("cast: TYPE name '%s' is not a built-in type", oc_class_name(cls < 0 ? OC_DOUBLE : cls));
  }
  free(cn);
  out[0] = oc_convert(in[0], cls);
}

OCB(class) {
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to class");
  if (in[0]->cls == OC_OBJECT) {
    oc_obj_bi_class(out, in[0]);
    return;
  }
  out[0] = sx_sz(oc_class_name(in[0]->cls));
}

OCB(isa) {
  char *cn;
  int c, r;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to isa");
  c = in[0]->cls;
  if (in[1]->cls == OC_CELL) {
    OV *res = oc_alloc(OC_LOGICAL, in[1]->r, in[1]->c);
    oc_idx i;
    for (i = 0; i < oc_numel(in[1]); i++) {
      OV *a[2];
      OV *o[1] = {NULL};
      a[0] = in[0]; a[1] = in[1]->cell[i];
      oc_bi_isa(NULL, 2, a, 1, o);
      res->re[i] = o[0]->re[0];
      oc_unref(o[0]);
    }
    out[0] = res;
    return;
  }
  cn = sx_arg_str(in[1], "isa", "CLASSNAME");
  if (c == OC_OBJECT) r = oc_obj_bi_isa(in[0], cn);
  else if (!strcmp(cn, "numeric")) r = oc_isnumeric_cls(c);
  else if (!strcmp(cn, "float")) r = oc_isfloat_cls(c);
  else if (!strcmp(cn, "integer")) r = oc_isint_cls(c);
  else r = !strcmp(cn, oc_class_name(c));
  free(cn);
  out[0] = sx_bool(r);
}

#define SX_PRED(nm, expr)                                   \
  OCB(nm) {                                                 \
    OC_BI_PROLOGUE;                                         \
    if (nin != 1) oc_error("Invalid call to " #nm);         \
    { const OV *x = in[0]; out[0] = sx_bool(expr); }        \
  }
SX_PRED(isnumeric, oc_isnumeric_cls(x->cls))
SX_PRED(isfloat, oc_isfloat_cls(x->cls))
SX_PRED(isinteger, oc_isint_cls(x->cls))
SX_PRED(islogical, x->cls == OC_LOGICAL)
SX_PRED(isbool, x->cls == OC_LOGICAL)
SX_PRED(ischar, x->cls == OC_CHAR)
SX_PRED(iscell, x->cls == OC_CELL)
SX_PRED(isstruct, x->cls == OC_STRUCT)
SX_PRED(iscellstr, sx_iscellstr(x))

OCB(isfield) {
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to isfield");
  if (in[1]->cls == OC_CELL) {
    OV *res = oc_alloc(OC_LOGICAL, in[1]->r, in[1]->c);
    oc_idx i;
    for (i = 0; i < oc_numel(in[1]); i++) {
      OV *e = in[1]->cell[i];
      if (in[0]->cls == OC_STRUCT && sx_isstrrow(e)) {
        char *nm = sx_buf(e, NULL);
        res->re[i] = oc_struct_findfield(in[0], nm) >= 0;
        free(nm);
      }
    }
    out[0] = res;
    return;
  }
  if (in[0]->cls != OC_STRUCT || !sx_isstrrow(in[1])) { out[0] = sx_bool(0); return; }
  {
    char *nm = sx_buf(in[1], NULL);
    out[0] = sx_bool(oc_struct_findfield(in[0], nm) >= 0);
    free(nm);
  }
}

OCB(isequal) {
  int k, r = 1;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to isequal");
  for (k = 1; k < nin && r; k++) r = oc_isequal(in[0], in[k]);
  out[0] = sx_bool(r);
}

static int sx_c_space(int c) { return c == ' ' || (c >= 9 && c <= 13); }
static int sx_c_digit(int c) { return c >= '0' && c <= '9'; }
static int sx_c_alpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int sx_c_upper(int c) { return c >= 'A' && c <= 'Z'; }
static int sx_c_lower(int c) { return c >= 'a' && c <= 'z'; }
static OV *sx_charpred(const char *fname, int nin, OV **in, int (*f)(int)) {
  OV *x, *res;
  oc_idx i;
  if (nin != 1) oc_error("Invalid call to %s", fname);
  x = in[0];
  if (x->cls == OC_CELL || x->cls == OC_STRUCT || x->cls == OC_FUNC)
    oc_error("%s: wrong type argument '%s'", fname, oc_class_name(x->cls));
  res = oc_alloc(OC_LOGICAL, x->r, x->c); oc_copy_dims(res, x);
  if (x->cls == OC_CHAR)
    for (i = 0; i < oc_numel(x); i++) res->re[i] = f((int)x->re[i]) ? 1 : 0;
  return res;
}
OCB(isspace) { OC_BI_PROLOGUE; out[0] = sx_charpred("isspace", nin, in, sx_c_space); }
OCB(isdigit) { OC_BI_PROLOGUE; out[0] = sx_charpred("isdigit", nin, in, sx_c_digit); }
OCB(isalpha) { OC_BI_PROLOGUE; out[0] = sx_charpred("isalpha", nin, in, sx_c_alpha); }
OCB(isletter) { OC_BI_PROLOGUE; out[0] = sx_charpred("isletter", nin, in, sx_c_alpha); }
OCB(isupper) { OC_BI_PROLOGUE; out[0] = sx_charpred("isupper", nin, in, sx_c_upper); }
OCB(islower) { OC_BI_PROLOGUE; out[0] = sx_charpred("islower", nin, in, sx_c_lower); }

static const char *const sx_keywords[] = {
  "__FILE__", "__LINE__", "break", "case", "catch", "classdef", "continue", "do", "else", "elseif",
  "end", "end_try_catch", "end_unwind_protect", "endclassdef", "endenumeration", "endevents",
  "endfor", "endfunction", "endif", "endmethods", "endparfor", "endproperties", "endspmd",
  "endswitch", "endwhile", "enumeration", "events", "for", "function", "global", "if", "methods",
  "otherwise", "parfor", "persistent", "properties", "return", "spmd", "switch", "try", "until",
  "unwind_protect", "unwind_protect_cleanup", "while", NULL};

static int sx_validname(const char *s, size_t n) {
  size_t i;
  int k;
  if (n == 0 || n > 63) return 0;
  if (!(sx_c_alpha((unsigned char)s[0]) || s[0] == '_')) return 0;
  for (i = 1; i < n; i++)
    if (!(sx_c_alpha((unsigned char)s[i]) || sx_c_digit((unsigned char)s[i]) || s[i] == '_')) return 0;
  for (k = 0; sx_keywords[k]; k++)
    if (strlen(sx_keywords[k]) == n && !memcmp(sx_keywords[k], s, n)) return 0;
  return 1;
}
OCB(isvarname) {
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to isvarname");
  if (!sx_isstrrow(in[0])) { out[0] = sx_bool(0); return; }
  {
    size_t n;
    char *s = sx_buf(in[0], &n);
    out[0] = sx_bool(sx_validname(s, n));
    free(s);
  }
}

OCB(validatestring) {
  char *s, *best = NULL;
  size_t n, bl = 0;
  oc_idx i, nm = 0;
  int exact = -1;
  OV *opts;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to validatestring");
  if (!sx_isstrrow(in[0])) oc_error("validatestring: STR must be a character string");
  opts = in[1];
  if (!sx_iscellstr(opts)) oc_error("validatestring: STRARRAY must be a cellstr");
  s = sx_buf(in[0], &n);
  for (i = 0; i < oc_numel(opts); i++) {
    size_t on, k;
    char *o = sx_buf(opts->cell[i], &on);
    int ok = on >= n;
    for (k = 0; ok && k < n; k++) ok = sx_lc(o[k]) == sx_lc(s[k]);
    if (ok) {
      nm++;
      if (on == n) exact = (int)i;
      if (!best || on < bl) { free(best); best = o; bl = on; o = NULL; }
    }
    free(o);
  }
  if (nm == 0 || (nm > 1 && exact < 0)) {
    sx_sb b = {0};
    int multi = nm > 1;
    /* Multiple matches are fine when the shortest is a prefix of all others. */
    if (multi) {
      int allpre = 1;
      for (i = 0; i < oc_numel(opts) && allpre; i++) {
        size_t on, k;
        char *o = sx_buf(opts->cell[i], &on);
        int ok = on >= n;
        for (k = 0; ok && k < n; k++) ok = sx_lc(o[k]) == sx_lc(s[k]);
        if (ok)
          for (k = 0; k < bl && allpre; k++) allpre = on >= bl && sx_lc(o[k]) == sx_lc(best[k]);
        free(o);
      }
      if (allpre) { out[0] = sx_s(best, bl); free(best); free(s); return; }
    }
    for (i = 0; i < oc_numel(opts); i++) {
      char *o = sx_buf(opts->cell[i], NULL);
      sx_sb_puts(&b, "\n");
      sx_sb_puts(&b, o);
      free(o);
    }
    free(best);
    {
      char *msg = b.p ? b.p : oc_strdup("");
      char *ss = s;
      if (multi) oc_error("validatestring: '%s' allows multiple unique matches:%s", ss, msg);
      oc_error("validatestring: '%s' does not match any valid string:%s", ss, msg);
    }
  }
  if (exact >= 0) {
    free(best);
    out[0] = oc_ref(opts->cell[exact]);
  } else {
    out[0] = sx_s(best, bl);
    free(best);
  }
  free(s);
}

/* ================================================================== */
/* Cells & structs                                                     */
/* ================================================================== */
OCB(cell) {
  oc_idx r, c;
  OC_BI_PROLOGUE;
  if (nin == 0) { out[0] = oc_cell_new(0, 0); return; }
  {
    oc_idx d[OC_MAXDIMS];
    int nd;
    oc_parse_dims_nd("cell", nin, in, &nd, d, OC_DOUBLE);
    r = d[0];
    c = 1;
    for (nd = nd; nd > 1; nd--) c *= d[nd - 1];
    out[0] = oc_cell_new(r, c);
    oc_parse_dims_nd("cell", nin, in, &nd, d, OC_DOUBLE);
    oc_set_dims(out[0], nd, d);
  }
}

static void sx_setfield(OV *s, oc_idx e, const char *name, OV *v) {
  if (oc_struct_findfield(s, name) < 0) oc_struct_addfield(s, name);
  oc_struct_set(s, e, name, v);
}

OCB(struct) {
  oc_idx r = 1, c = 1, e, ne;
  int k, dimset = 0;
  OV *s, *shape = NULL;
  OC_BI_PROLOGUE;
  if (nin == 0) { out[0] = oc_struct_new(1, 1); return; }
  if (nin == 1 && in[0]->cls == OC_STRUCT) { out[0] = oc_ref(in[0]); return; }
  if (nin == 1 && in[0]->cls <= OC_UINT64 && in[0]->r == 0 && in[0]->c == 0) { out[0] = oc_struct_new(0, 0); return; }
  if (nin % 2) oc_error("struct: additional arguments must occur as \"field\", VALUE pairs");
  for (k = 0; k < nin; k += 2) {
    if (!sx_isstrrow(in[k])) oc_error("struct: additional arguments must occur as \"field\", VALUE pairs");
    if (in[k + 1]->cls == OC_CELL && !oc_isscalar(in[k + 1])) {
      if (!dimset) { r = in[k + 1]->r; c = in[k + 1]->c; dimset = 1; shape = in[k + 1]; }
      else if (r != in[k + 1]->r || c != in[k + 1]->c)
        oc_error("struct: dimensions of parameter 2 do not match those of parameter %d", k + 2);
    }
  }
  s = oc_struct_new(r, c);
  if (shape) oc_copy_dims(s, shape);
  ne = r * c;
  for (k = 0; k < nin; k += 2) {
    char *nm = sx_buf(in[k], NULL);
    OV *v = in[k + 1];
    oc_struct_addfield(s, nm);
    for (e = 0; e < ne; e++) {
      OV *val;
      if (v->cls == OC_CELL) val = oc_ref(oc_isscalar(v) ? v->cell[0] : v->cell[e]);
      else val = oc_ref(v);
      oc_struct_set(s, e, nm, val);
    }
    free(nm);
  }
  out[0] = s;
}

OCB(fieldnames) {
  OV *s, *c;
  int f;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to fieldnames");
  s = in[0];
  if (s->cls == OC_OBJECT) {
    out[0] = oc_obj_bi_fieldnames(s);
    return;
  }
  if (s->cls != OC_STRUCT) oc_error("fieldnames: Invalid input argument");
  c = oc_cell_new(s->nf, 1);
  for (f = 0; f < s->nf; f++) oc_set(&c->cell[f], sx_sz(s->fn[f]));
  out[0] = c;
}

OCB(numfields) {
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to numfields");
  out[0] = oc_scalar(in[0]->cls == OC_STRUCT ? in[0]->nf : 0);
}

/* Build a struct with fields reordered by perm (perm[k] = old index). */
static OV *sx_struct_perm(const OV *s, const int *perm, int nf) {
  OV *t = oc_struct_new(s->r, s->c);
  oc_idx e, ne = oc_numel(s);
  int k;
  for (k = 0; k < nf; k++) {
    oc_struct_addfield(t, s->fn[perm[k]]);
    for (e = 0; e < ne; e++) oc_struct_set(t, e, s->fn[perm[k]], oc_ref(s->sv[(oc_idx)perm[k] * ne + e]));
  }
  return t;
}

OCB(rmfield) {
  OV *s = NULL, *names;
  int *keep, nk = 0, f;
  oc_idx i;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to rmfield");
  s = in[0];
  if (s->cls != OC_STRUCT) oc_error("rmfield: first argument must be a struct");
  names = in[1];
  keep = (int *)oc_calloc((size_t)(s->nf + 1), sizeof(int));
  for (f = 0; f < s->nf; f++) keep[f] = 1;
  if (names->cls == OC_CELL) {
    for (i = 0; i < oc_numel(names); i++) {
      char *nm = sx_buf(names->cell[i], NULL);
      int idx = oc_struct_findfield(s, nm);
      if (idx < 0) { free(keep); oc_error("rmfield: structure does not contain remaining field %s", nm); }
      keep[idx] = 0;
      free(nm);
    }
  } else {
    sx_rows R = {0};
    int k;
    sx_rows_from(&R, names, 0, "rmfield");
    for (k = 0; k < R.n; k++) {
      size_t L = R.len[k];
      int idx;
      while (L > 0 && sx_isws(R.r[k][L - 1])) L--;
      R.r[k][L] = 0;
      idx = oc_struct_findfield(s, R.r[k]);
      if (idx < 0) { free(keep); oc_error("rmfield: structure does not contain remaining field %s", R.r[k]); }
      keep[idx] = 0;
    }
    sx_rows_free(&R);
  }
  {
    int *perm = (int *)oc_calloc((size_t)(s->nf + 1), sizeof(int));
    for (f = 0; f < s->nf; f++) if (keep[f]) perm[nk++] = f;
    out[0] = sx_struct_perm(s, perm, nk);
    free(perm);
  }
  free(keep);
}

OCB(setfield) {
  OV *s;
  char *nm;
  OC_BI_PROLOGUE;
  if (nin != 3) oc_error("setfield: invalid number of arguments (use setfield (S, FIELD, VAL))");
  nm = sx_arg_str(in[1], "setfield", "FIELD");
  if (in[0]->cls == OC_STRUCT) s = oc_copy(in[0]);
  else if (oc_isempty(in[0])) s = oc_struct_new(1, 1);
  else { free(nm); oc_error("setfield: invalid input"); }
  if (oc_numel(s) != 1) { free(nm); oc_unref(s); oc_error("setfield: S must be a scalar structure"); }
  sx_setfield(s, 0, nm, oc_ref(in[2]));
  free(nm);
  out[0] = s;
}

OCB(getfield) {
  char *nm;
  OV *v;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("getfield: invalid number of arguments (use getfield (S, FIELD))");
  if (in[0]->cls != OC_STRUCT) oc_error("getfield: S must be a struct");
  nm = sx_arg_str(in[1], "getfield", "FIELD");
  if (oc_numel(in[0]) < 1) { free(nm); oc_error("index (_,0): out of bound; value 0 out of bound 0"); }
  v = oc_struct_get(in[0], 0, nm);
  if (!v) { free(nm); oc_error("invalid use of undefined value"); }
  free(nm);
  out[0] = oc_ref(v);
}

static int sx_fncmp_base;
static const OV *sx_fncmp_s;
static int sx_fncmp(const void *a, const void *b) {
  (void)sx_fncmp_base;
  return strcmp(sx_fncmp_s->fn[*(const int *)a], sx_fncmp_s->fn[*(const int *)b]);
}
OCB(orderfields) {
  OV *s;
  int *perm, k, nf;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to orderfields");
  s = in[0];
  if (s->cls != OC_STRUCT) oc_error("orderfields: argument must be a struct");
  nf = s->nf;
  perm = (int *)oc_calloc((size_t)(nf + 1), sizeof(int));
  for (k = 0; k < nf; k++) perm[k] = k;
  if (nin == 1) {
    sx_fncmp_s = s;
    qsort(perm, (size_t)nf, sizeof(int), sx_fncmp);
  } else {
    OV *o = in[1];
    if (o->cls == OC_STRUCT || o->cls == OC_CELL) {
      int cnt = o->cls == OC_STRUCT ? o->nf : (int)oc_numel(o);
      if (cnt != nf) { free(perm); oc_error("orderfields: FORMAT does not match fields of S1"); }
      for (k = 0; k < nf; k++) {
        char *nm = o->cls == OC_STRUCT ? oc_strdup(o->fn[k]) : sx_buf(o->cell[k], NULL);
        int idx = oc_struct_findfield(s, nm);
        free(nm);
        if (idx < 0) { free(perm); oc_error("orderfields: FORMAT does not match fields of S1"); }
        perm[k] = idx;
      }
    } else {
      if (oc_numel(o) != nf) { free(perm); oc_error("orderfields: invalid permutation vector"); }
      for (k = 0; k < nf; k++) {
        int p = (int)o->re[k] - 1;
        if (p < 0 || p >= nf) { free(perm); oc_error("orderfields: invalid permutation vector"); }
        perm[k] = p;
      }
    }
  }
  out[0] = sx_struct_perm(s, perm, nf);
  if (nout > 1) {
    OV *p = oc_alloc(OC_DOUBLE, nf, 1);
    for (k = 0; k < nf; k++) p->re[k] = perm[k] + 1;
    out[1] = p;
  }
  free(perm);
}

OCB(cell2mat) {
  OV *c, **rowv, *res;
  oc_idx i, j;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to cell2mat");
  c = in[0];
  if (c->cls != OC_CELL) oc_error("cell2mat: C must be a cell array");
  if (oc_numel(c) == 0) { out[0] = oc_empty(); return; }
  for (i = 0; i < oc_numel(c); i++) {
    int k = c->cell[i]->cls;
    if (k == OC_CELL || k == OC_FUNC) oc_error("cell2mat: wrong type elements or mixed cells, structs, and matrices");
  }
  rowv = (OV **)oc_calloc((size_t)c->r, sizeof(OV *));
  for (i = 0; i < c->r; i++) {
    OV **items = (OV **)oc_calloc((size_t)c->c, sizeof(OV *));
    for (j = 0; j < c->c; j++) items[j] = c->cell[i + j * c->r];
    rowv[i] = oc_horzcat((int)c->c, items);
    free(items);
  }
  res = oc_vertcat((int)c->r, rowv);
  for (i = 0; i < c->r; i++) oc_unref(rowv[i]);
  free(rowv);
  out[0] = res;
}

OCB(num2cell) {
  OV *x, *c;
  oc_idx i, n;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to num2cell");
  x = in[0];
  c = oc_cell_new(x->r, x->c);
  oc_copy_dims(c, x);
  n = oc_numel(x);
  for (i = 0; i < n; i++) {
    OV *e;
    if (x->cls == OC_CELL) {
      e = oc_cell_new(1, 1);
      oc_set(&e->cell[0], oc_ref(x->cell[i]));
    } else if (x->cls == OC_STRUCT) {
      int f;
      e = oc_struct_new(1, 1);
      for (f = 0; f < x->nf; f++) {
        oc_struct_addfield(e, x->fn[f]);
        oc_struct_set(e, 0, x->fn[f], oc_ref(x->sv[(oc_idx)f * n + i]));
      }
    } else if (x->cls == OC_FUNC) {
      e = oc_ref(x);
    } else {
      e = x->cplx ? oc_alloc_cplx((oc_class)x->cls, 1, 1) : oc_alloc((oc_class)x->cls, 1, 1);
      e->re[0] = x->re[i];
      if (x->cplx) e->im[0] = x->im[i];
    }
    oc_set(&c->cell[i], e);
  }
  out[0] = c;
}

OCB(struct2cell) {
  OV *s, *c;
  oc_idx e, ne;
  int f;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to struct2cell");
  s = in[0];
  if (s->cls != OC_STRUCT) oc_error("struct2cell: argument STRUCT must be of type structure");
  ne = oc_numel(s);
  c = oc_cell_new(s->nf, ne);
  for (f = 0; f < s->nf; f++)
    for (e = 0; e < ne; e++) oc_set(&c->cell[f + e * s->nf], oc_ref(s->sv[(oc_idx)f * ne + e]));
  out[0] = c;
}

OCB(cell2struct) {
  OV *c, *s;
  sx_rows R = {0};
  int dim = 1, k;
  oc_idx j, n;
  OC_BI_PROLOGUE;
  if (nin < 2 || nin > 3) oc_error("Invalid call to cell2struct");
  c = in[0];
  if (c->cls != OC_CELL) oc_error("cell2struct: argument CELL must be of type cell array");
  if (nin == 3) dim = (int)oc_to_double(in[2], "cell2struct");
  if (dim != 1 && dim != 2) oc_error("cell2struct: DIM must be a valid dimension");
  if (in[1]->cls == OC_CELL) {
    oc_idx i;
    for (i = 0; i < oc_numel(in[1]); i++) {
      size_t L;
      char *nm;
      if (in[1]->cell[i]->cls != OC_CHAR) oc_error("cell2struct: FIELDS must be a cell array of strings or a character matrix");
      nm = sx_buf(in[1]->cell[i], &L);
      sx_rows_add(&R, nm, L);
      free(nm);
    }
  } else if (in[1]->cls == OC_CHAR) {
    sx_rows_from(&R, in[1], 1, "cell2struct");
    for (k = 0; k < R.n; k++) {
      while (R.len[k] > 0 && sx_isws(R.r[k][R.len[k] - 1])) R.len[k]--;
      R.r[k][R.len[k]] = 0;
    }
  } else {
    oc_error("cell2struct: FIELDS must be a cell array of strings or a character matrix");
  }
  if ((dim == 1 ? c->r : c->c) != R.n) {
    sx_rows_free(&R);
    oc_error("cell2struct: number of FIELDS does not match dimension");
  }
  n = dim == 1 ? c->c : c->r;
  s = oc_struct_new(n, 1);
  for (k = 0; k < R.n; k++) {
    oc_struct_addfield(s, R.r[k]);
    for (j = 0; j < n; j++) {
      OV *v = dim == 1 ? c->cell[k + j * c->r] : c->cell[j + (oc_idx)k * c->r];
      oc_struct_set(s, j, R.r[k], oc_ref(v));
    }
  }
  sx_rows_free(&R);
  out[0] = s;
}

OCB(deal) {
  int k, no = nout < 1 ? 1 : nout;
  OC_BI_PROLOGUE;
  if (nin == 1) {
    for (k = 0; k < no; k++) out[k] = oc_ref(in[0]);
  } else if (nin == no) {
    for (k = 0; k < no; k++) out[k] = oc_ref(in[k]);
  } else {
    oc_error("deal: nargin > 1 and nargin != nargout");
  }
}

OCB(cellstr) {
  OV *x, *c;
  int k;
  sx_rows R = {0};
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to cellstr");
  x = in[0];
  if (x->cls == OC_CELL) {
    if (!sx_iscellstr(x)) oc_error("cellstr: argument STRING must be a 2-D character array");
    out[0] = oc_ref(x);
    return;
  }
  if (x->cls != OC_CHAR) oc_error("cellstr: argument STRING must be a 2-D character array");
  sx_rows_from(&R, x, 1, "cellstr");
  if (x->r == 0) { sx_rows_free(&R); R.n = 0; }
  c = oc_cell_new(R.n == 0 ? 1 : R.n, 1);
  if (R.n == 0) oc_set(&c->cell[0], sx_s("", 0));
  for (k = 0; k < R.n; k++) {
    size_t L = R.len[k];
    while (L > 0 && sx_isws(R.r[k][L - 1])) L--;
    oc_set(&c->cell[k], sx_s(R.r[k], L));
  }
  sx_rows_free(&R);
  out[0] = c;
}

/* ================================================================== */
/* Strings                                                             */
/* ================================================================== */
OCB(blanks) {
  oc_idx n, i;
  OV *v;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to blanks");
  n = (oc_idx)oc_to_double(in[0], "blanks");
  if (n < 0) oc_error("blanks: N must be a non-negative integer");
  v = oc_alloc(OC_CHAR, 1, n);
  for (i = 0; i < n; i++) v->re[i] = 32;
  out[0] = v;
}

/* Trim char matrix columns: lead/trail flags. */
static OV *sx_trim(const OV *x, int lead, int trail) {
  oc_idx c0 = 0, c1, i, j;
  OV *v;
  if (x->cls != OC_CHAR) return oc_ref((OV *)x);
  if (oc_numel(x) == 0) return oc_ref((OV *)x);
  c1 = x->c;
  if (trail)
    while (c1 > 0) {
      int allws = 1;
      for (i = 0; i < x->r && allws; i++) allws = sx_isws((int)x->re[i + (c1 - 1) * x->r]);
      if (!allws) break;
      c1--;
    }
  if (lead)
    while (c0 < c1) {
      int allws = 1;
      for (i = 0; i < x->r && allws; i++) allws = sx_isws((int)x->re[i + c0 * x->r]);
      if (!allws) break;
      c0++;
    }
  v = oc_alloc(OC_CHAR, x->r, c1 - c0);
  for (j = c0; j < c1; j++)
    for (i = 0; i < x->r; i++) v->re[i + (j - c0) * x->r] = x->re[i + j * x->r];
  return v;
}
static OV *sx_trim_any(const char *fname, const OV *x, int lead, int trail) {
  if (x->cls == OC_CELL) {
    OV *c = oc_cell_new(x->r, x->c);
    oc_idx i;
    for (i = 0; i < oc_numel(x); i++) {
      if (x->cell[i]->cls != OC_CHAR && !oc_isempty(x->cell[i]))
        oc_error("%s: S argument must be a string or cellstring", fname);
      oc_set(&c->cell[i], sx_trim_any(fname, x->cell[i], lead, trail));
    }
    return c;
  }
  if (x->cls != OC_CHAR) {
    if (oc_isempty(x)) return oc_ref((OV *)x);
    oc_error("%s: S argument must be a string or cellstring", fname);
  }
  return sx_trim(x, lead, trail);
}
OCB(deblank) {
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to deblank");
  out[0] = sx_trim_any("deblank", in[0], 0, 1);
}
OCB(strtrim) {
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to strtrim");
  out[0] = sx_trim_any("strtrim", in[0], 1, 1);
}

static OV *sx_case(const OV *x, int up) {
  OV *v;
  oc_idx i;
  if (x->cls == OC_CELL) {
    v = oc_cell_new(x->r, x->c);
    for (i = 0; i < oc_numel(x); i++) oc_set(&v->cell[i], sx_case(x->cell[i], up));
    return v;
  }
  if (x->cls != OC_CHAR) return oc_ref((OV *)x);
  v = oc_copy(x);
  for (i = 0; i < oc_numel(v); i++) {
    int c = (int)v->re[i];
    if (c >= 0 && c < 256) v->re[i] = up ? toupper(c) : tolower(c);
  }
  return v;
}
OCB(upper) { OC_BI_PROLOGUE; if (nin != 1) oc_error("Invalid call to upper"); out[0] = sx_case(in[0], 1); }
OCB(toupper) { OC_BI_PROLOGUE; if (nin != 1) oc_error("Invalid call to toupper"); out[0] = sx_case(in[0], 1); }
OCB(lower) { OC_BI_PROLOGUE; if (nin != 1) oc_error("Invalid call to lower"); out[0] = sx_case(in[0], 0); }
OCB(tolower) { OC_BI_PROLOGUE; if (nin != 1) oc_error("Invalid call to tolower"); out[0] = sx_case(in[0], 0); }

OCB(strcat) {
  int k, anycell = 0;
  OC_BI_PROLOGUE;
  if (nin == 0) oc_error("Invalid call to strcat");
  for (k = 0; k < nin; k++) if (in[k]->cls == OC_CELL) anycell = 1;
  if (anycell) {
    oc_idx r = 1, c = 1, e, ne;
    int set = 0;
    OV *res;
    for (k = 0; k < nin; k++)
      if (in[k]->cls == OC_CELL && !oc_isscalar(in[k])) {
        if (!set) { r = in[k]->r; c = in[k]->c; set = 1; }
        else if (in[k]->r != r || in[k]->c != c) oc_error("strcat: nonconformant arguments");
      }
    res = oc_cell_new(r, c);
    ne = r * c;
    for (e = 0; e < ne; e++) {
      sx_sb b = {0};
      for (k = 0; k < nin; k++) {
        const OV *a = in[k];
        size_t L;
        char *s;
        if (a->cls == OC_CELL) a = oc_isscalar(a) ? a->cell[0] : a->cell[e];
        s = sx_buf(a, &L);
        sx_sb_putn(&b, s, L);
        free(s);
      }
      oc_set(&res->cell[e], sx_s(b.p ? b.p : "", b.n));
      free(b.p);
    }
    out[0] = res;
    return;
  }
  {
    sx_rows *A = (sx_rows *)oc_calloc((size_t)nin, sizeof(sx_rows));
    sx_rows R = {0};
    int nr = 1, i;
    for (k = 0; k < nin; k++) {
      sx_rows_from(&A[k], in[k], 0, "strcat");
      if (in[k]->cls == OC_CHAR)
        for (i = 0; i < A[k].n; i++)
          while (A[k].len[i] > 0 && sx_isws(A[k].r[i][A[k].len[i] - 1])) A[k].len[i]--;
      if (A[k].n > 1) {
        if (nr > 1 && A[k].n != nr) oc_error("strcat: nonconformant arguments");
        nr = A[k].n;
      }
    }
    for (i = 0; i < nr; i++) {
      sx_sb b = {0};
      for (k = 0; k < nin; k++) {
        if (A[k].n == 0) continue;
        {
          int ri = A[k].n == 1 ? 0 : i;
          sx_sb_putn(&b, A[k].r[ri], A[k].len[ri]);
        }
      }
      sx_rows_add(&R, b.p ? b.p : "", b.n);
      free(b.p);
    }
    for (k = 0; k < nin; k++) sx_rows_free(&A[k]);
    free(A);
    out[0] = sx_rows_mat(&R);
    if (R.n == 1 && R.len[0] == 0) { oc_unref(out[0]); out[0] = sx_s("", 0); }
    sx_rows_free(&R);
  }
}

OCB(strvcat) {
  sx_rows R = {0};
  int k;
  OC_BI_PROLOGUE;
  for (k = 0; k < nin; k++) sx_rows_from(&R, in[k], 0, "strvcat");
  out[0] = sx_rows_mat(&R);
  sx_rows_free(&R);
}

/* strcmp family. n < 0: full comparison. */
static int sx_streq1(const OV *a, const OV *b, int ci, long n) {
  oc_idx i, na, nb;
  if (a->cls != OC_CHAR || b->cls != OC_CHAR) return 0;
  na = oc_numel(a);
  nb = oc_numel(b);
  if (n < 0) {
    if (na == 0 && nb == 0) return 1;
    if (a->r != b->r || a->c != b->c) return 0;
    for (i = 0; i < na; i++) {
      int x = (int)a->re[i], y = (int)b->re[i];
      if (ci ? sx_lc(x) != sx_lc(y) : x != y) return 0;
    }
    return 1;
  }
  if (n == 0 || na < n || nb < n) return 0;
  for (i = 0; i < n; i++) {
    int x = (int)a->re[i], y = (int)b->re[i];
    if (ci ? sx_lc(x) != sx_lc(y) : x != y) return 0;
  }
  return 1;
}
static OV *sx_strcmp(const char *fname, int nin, OV **in, int ci, int withn) {
  const OV *a, *b;
  long n = -1;
  if (nin != (withn ? 3 : 2)) oc_error("Invalid call to %s", fname);
  a = in[0];
  b = in[1];
  if (withn) {
    double d = oc_to_double(in[2], fname);
    if (d <= 0) oc_error("%s: N must be greater than 0", fname);
    n = (long)d;
  }
  if (a->cls == OC_CELL || b->cls == OC_CELL) {
    const OV *cc, *other;
    OV *res;
    oc_idx i;
    if (a->cls == OC_CELL && b->cls == OC_CELL) {
      if (oc_isscalar(a) || oc_isscalar(b) || (a->r == b->r && a->c == b->c)) {
        const OV *big = oc_isscalar(a) ? b : a;
        res = oc_alloc(OC_LOGICAL, big->r, big->c); oc_copy_dims(res, big);
        for (i = 0; i < oc_numel(big); i++) {
          const OV *x = oc_isscalar(a) ? a->cell[0] : a->cell[i];
          const OV *y = oc_isscalar(b) ? b->cell[0] : b->cell[i];
          res->re[i] = sx_streq1(x, y, ci, n);
        }
        return res;
      }
      return oc_logical(0);
    }
    cc = a->cls == OC_CELL ? a : b;
    other = a->cls == OC_CELL ? b : a;
    res = oc_alloc(OC_LOGICAL, cc->r, cc->c); oc_copy_dims(res, cc);
    if (other->cls == OC_CHAR && other->r <= 1)
      for (i = 0; i < oc_numel(cc); i++) res->re[i] = sx_streq1(cc->cell[i], other, ci, n);
    return res;
  }
  return oc_logical(sx_streq1(a, b, ci, n));
}
OCB(strcmp) { OC_BI_PROLOGUE; out[0] = sx_strcmp("strcmp", nin, in, 0, 0); }
OCB(strcmpi) { OC_BI_PROLOGUE; out[0] = sx_strcmp("strcmpi", nin, in, 1, 0); }
OCB(strncmp) { OC_BI_PROLOGUE; out[0] = sx_strcmp("strncmp", nin, in, 0, 1); }
OCB(strncmpi) { OC_BI_PROLOGUE; out[0] = sx_strcmp("strncmpi", nin, in, 1, 1); }

static OV *sx_strfind1(const OV *s, const char *p, size_t pn, int overlaps) {
  size_t sn, i, cnt = 0, cap = 8;
  char *buf;
  double *pos;
  OV *r;
  if (s->cls != OC_CHAR && !oc_isempty(s)) oc_error("strfind: STR must be a string or cell array of strings");
  buf = sx_buf(s, &sn);
  pos = (double *)oc_malloc(cap * sizeof(double));
  if (pn > 0 && pn <= sn) {
    for (i = 0; i + pn <= sn;) {
      const char *q = (const char *)memchr(buf + i, p[0], sn - pn + 1 - i);
      if (!q) break;
      i = (size_t)(q - buf);
      if (!memcmp(q, p, pn)) {
        if (cnt == cap) { cap *= 2; pos = (double *)oc_realloc(pos, cap * sizeof(double)); }
        pos[cnt++] = (double)(i + 1);
        i += overlaps ? 1 : pn;
      } else {
        i++;
      }
    }
  }
  r = cnt ? sx_rowvec(pos, (oc_idx)cnt) : oc_alloc(OC_DOUBLE, 0, 0);
  free(pos);
  free(buf);
  return r;
}
OCB(strfind) {
  size_t pn;
  char *p;
  int overlaps = 1;
  OC_BI_PROLOGUE;
  if (nin != 2 && nin != 4) oc_error("Invalid call to strfind");
  if (nin == 4) {
    if (!oc_str_ieq(in[2], "overlaps")) oc_error("strfind: unknown option: %s", "");
    overlaps = oc_istrue(in[3]);
  }
  if (in[1]->cls != OC_CHAR && !oc_isempty(in[1])) oc_error("strfind: PATTERN must be a string or cell array of strings");
  p = sx_buf(in[1], &pn);
  if (in[0]->cls == OC_CELL) {
    OV *c = oc_cell_new(in[0]->r, in[0]->c);
    oc_idx i;
    for (i = 0; i < oc_numel(in[0]); i++) oc_set(&c->cell[i], sx_strfind1(in[0]->cell[i], p, pn, overlaps));
    out[0] = c;
  } else {
    out[0] = sx_strfind1(in[0], p, pn, overlaps);
  }
  free(p);
}

static OV *sx_strrep1(const OV *s, const char *p, size_t pn, const char *r, size_t rn) {
  size_t sn, i = 0;
  char *buf;
  sx_sb b = {0};
  OV *res;
  if (s->cls != OC_CHAR) {
    if (oc_isempty(s)) return oc_ref((OV *)s);
    oc_error("strrep: STR, PTN, and REP arguments must be strings or cell arrays of strings");
  }
  buf = sx_buf(s, &sn);
  if (pn == 0) { free(buf); return oc_ref((OV *)s); }
  while (i < sn) {
    if (i + pn <= sn && !memcmp(buf + i, p, pn)) {
      sx_sb_putn(&b, r, rn);
      i += pn;
    } else {
      sx_sb_putc(&b, buf[i++]);
    }
  }
  res = sx_s(b.p ? b.p : "", b.n);
  free(b.p);
  free(buf);
  return res;
}
OCB(strrep) {
  size_t pn, rn;
  char *p, *r;
  OC_BI_PROLOGUE;
  if (nin != 3 && nin != 5) oc_error("Invalid call to strrep");
  if ((in[1]->cls != OC_CHAR && !oc_isempty(in[1])) || (in[2]->cls != OC_CHAR && !oc_isempty(in[2])))
    oc_error("strrep: PTN and REP arguments must be strings or cell arrays of strings");
  p = sx_buf(in[1], &pn);
  r = sx_buf(in[2], &rn);
  if (in[0]->cls == OC_CELL) {
    OV *c = oc_cell_new(in[0]->r, in[0]->c);
    oc_idx i;
    for (i = 0; i < oc_numel(in[0]); i++) oc_set(&c->cell[i], sx_strrep1(in[0]->cell[i], p, pn, r, rn));
    out[0] = c;
  } else {
    out[0] = sx_strrep1(in[0], p, pn, r, rn);
  }
  free(p);
  free(r);
}

/* Escape-processed delimiter from a value. */
static char *sx_esc(const OV *v, size_t *n) {
  size_t L;
  char *s = sx_buf(v, &L), *e;
  e = oc_do_escapes(s, L, n);
  free(s);
  return e;
}

OCB(strsplit) {
  char *s, **del = NULL;
  size_t sn, *dl = NULL, i, start = 0;
  int nd = 0, collapse = 1, k, a;
  OV *res, *mat;
  oc_list parts = {0}, ms = {0};
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to strsplit");
  if (!sx_isstrrow(in[0])) oc_error("strsplit: S and SEP must be string values");
  s = sx_buf(in[0], &sn);
  a = 1;
  if (nin >= 2 && !(nin >= 3 && sx_isstrrow(in[1]) && oc_str_ieq(in[1], "collapsedelimiters"))) {
    OV *d = in[1];
    a = 2;
    if (d->cls == OC_CELL) {
      nd = (int)oc_numel(d);
      del = (char **)oc_calloc((size_t)nd + 1, sizeof(char *));
      dl = (size_t *)oc_calloc((size_t)nd + 1, sizeof(size_t));
      for (k = 0; k < nd; k++) del[k] = sx_esc(d->cell[k], &dl[k]);
    } else if (sx_isstrrow(d)) {
      nd = 1;
      del = (char **)oc_calloc(2, sizeof(char *));
      dl = (size_t *)oc_calloc(2, sizeof(size_t));
      del[0] = sx_esc(d, &dl[0]);
    } else {
      oc_error("strsplit: S and SEP must be string values");
    }
  } else {
    static const char ws[] = " \f\n\r\t\v";
    nd = 6;
    del = (char **)oc_calloc(7, sizeof(char *));
    dl = (size_t *)oc_calloc(7, sizeof(size_t));
    for (k = 0; k < nd; k++) { del[k] = (char *)oc_malloc(2); del[k][0] = ws[k]; del[k][1] = 0; dl[k] = 1; }
  }
  for (; a + 1 < nin; a += 2) {
    if (oc_str_ieq(in[a], "collapsedelimiters")) collapse = oc_istrue(in[a + 1]);
    else oc_error("strsplit: invalid parameter name");
  }
  for (k = 0; k < nd; k++) if (dl[k] == 0) oc_error("strsplit: empty delimiter");
  /* longest delimiters first */
  for (k = 0; k < nd; k++) {
    int m;
    for (m = k + 1; m < nd; m++)
      if (dl[m] > dl[k]) {
        char *t = del[k];
        size_t tl = dl[k];
        del[k] = del[m]; dl[k] = dl[m]; del[m] = t; dl[m] = tl;
      }
  }
  i = 0;
  while (i < sn) {
    int hit = -1;
    for (k = 0; k < nd && hit < 0; k++)
      if (i + dl[k] <= sn && !memcmp(s + i, del[k], dl[k])) hit = k;
    if (hit < 0) { i++; continue; }
    {
      size_t ds = i;
      oc_list_push(&parts, sx_s(s + start, i - start));
      i += dl[hit];
      if (collapse) {
        int again = 1;
        while (again && i < sn) {
          again = 0;
          for (k = 0; k < nd; k++)
            if (i + dl[k] <= sn && !memcmp(s + i, del[k], dl[k])) { i += dl[k]; again = 1; break; }
        }
      }
      oc_list_push(&ms, sx_s(s + ds, i - ds));
      start = i;
    }
  }
  oc_list_push(&parts, sx_s(s + start, sn - start));
  res = oc_cell_from_values(parts.n, parts.v, 1);
  mat = oc_cell_from_values(ms.n, ms.v, 1);
  oc_list_free(&parts);
  oc_list_free(&ms);
  out[0] = res;
  if (nout > 1) out[1] = mat; else oc_unref(mat);
  for (k = 0; k < nd; k++) free(del[k]);
  free(del);
  free(dl);
  free(s);
}

OCB(strjoin) {
  OV *c;
  sx_sb b = {0};
  oc_idx i, n;
  char *d = NULL;
  size_t dn = 1;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to strjoin");
  c = in[0];
  if (!sx_iscellstr(c)) oc_error("strjoin: CSTR must be a cell array of strings");
  n = oc_numel(c);
  if (nin == 2 && in[1]->cls == OC_CELL) {
    if (oc_numel(in[1]) != (n > 0 ? n - 1 : 0)) oc_error("strjoin: the number of delimiters does not match the number of strings");
  } else if (nin == 2) {
    if (!sx_isstrrow(in[1])) oc_error("strjoin: DELIMITER must be a string");
    d = sx_esc(in[1], &dn);
  } else {
    d = oc_strdup(" ");
  }
  for (i = 0; i < n; i++) {
    size_t L;
    char *s = sx_buf(c->cell[i], &L);
    if (i > 0) {
      if (d) sx_sb_putn(&b, d, dn);
      else {
        size_t L2;
        char *dd = sx_esc(in[1]->cell[i - 1], &L2);
        sx_sb_putn(&b, dd, L2);
        free(dd);
      }
    }
    sx_sb_putn(&b, s, L);
    free(s);
  }
  out[0] = sx_s(b.p ? b.p : "", b.n);
  free(b.p);
  free(d);
}

static void sx_strtok1(const OV *s, const char *d, size_t dn, OV **tok, OV **rem) {
  size_t n, i = 0, j;
  char *b = sx_buf(s, &n);
#define SX_ISD(ch) (memchr(d, (ch), dn) != NULL)
  while (i < n && SX_ISD(b[i])) i++;
  j = i;
  while (j < n && !SX_ISD(b[j])) j++;
#undef SX_ISD
  *tok = sx_s(b + i, j - i);
  *rem = sx_s(b + j, n - j);
  free(b);
}
OCB(strtok) {
  char *d;
  size_t dn;
  OV *t, *r;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to strtok");
  if (nin == 2) d = sx_buf(in[1], &dn);
  else { d = (char *)oc_malloc(8); memcpy(d, " \f\n\r\t\v", 7); d[6] = 0; dn = 6; } /* S2: the NUL terminator is not a delimiter */
  if (in[0]->cls == OC_CELL) {
    OV *ct = oc_cell_new(in[0]->r, in[0]->c), *cr = oc_cell_new(in[0]->r, in[0]->c);
    oc_idx i;
    for (i = 0; i < oc_numel(in[0]); i++) {
      sx_strtok1(in[0]->cell[i], d, dn, &t, &r);
      oc_set(&ct->cell[i], t);
      oc_set(&cr->cell[i], r);
    }
    out[0] = ct;
    if (nout > 1) out[1] = cr; else oc_unref(cr);
  } else {
    if (in[0]->cls != OC_CHAR && !oc_isempty(in[0])) { free(d); oc_error("strtok: STR must be a string or cell array of strings."); }
    sx_strtok1(in[0], d, dn, &t, &r);
    out[0] = t;
    if (nout > 1) out[1] = r; else oc_unref(r);
  }
  free(d);
}

OCB(substr) {
  size_t n;
  char *s;
  double off, len;
  OC_BI_PROLOGUE;
  if (nin < 2 || nin > 3) oc_error("Invalid call to substr");
  s = sx_arg_str(in[0], "substr", "S");
  n = strlen(s);
  n = (size_t)oc_numel(in[0]);
  off = oc_to_double(in[1], "substr");
  len = nin == 3 ? oc_to_double(in[2], "substr") : (double)n - off + 1;
  if (off < 1 || off > (double)n + 1 || len < 0 || off + len - 1 > (double)n) {
    free(s);
    oc_error("substr: OFFSET and LEN must be within the bounds of the string");
  }
  out[0] = sx_s(s + (size_t)off - 1, (size_t)len);
  free(s);
}

static OV *sx_index1(const OV *s, const char *t, size_t tn, int last) {
  size_t n, i, res = 0;
  char *b;
  if (s->cls != OC_CHAR && !oc_isempty(s)) oc_error("index: S must be a string or cell array of strings");
  b = sx_buf(s, &n);
  if (tn > 0 && tn <= n) {
    for (i = 0; i + tn <= n; i++)
      if (!memcmp(b + i, t, tn)) {
        res = i + 1;
        if (!last) break;
      }
  }
  free(b);
  return oc_scalar((double)res);
}
static void sx_index_impl(const char *fname, int nin, OV **in, OV **out, int last) {
  size_t tn;
  char *t;
  if (nin < 2 || nin > 3) oc_error("Invalid call to %s", fname);
  if (nin == 3) {
    if (oc_str_ieq(in[2], "last")) last = 1;
    else if (oc_str_ieq(in[2], "first")) last = 0;
    else oc_error("%s: DIRECTION must be either \"first\" or \"last\"", fname);
  }
  t = sx_buf(in[1], &tn);
  if (in[0]->cls == OC_CELL) {
    OV *r = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
    oc_idx i;
    for (i = 0; i < oc_numel(in[0]); i++) {
      OV *x = sx_index1(in[0]->cell[i], t, tn, last);
      r->re[i] = x->re[0];
      oc_unref(x);
    }
    out[0] = r;
  } else {
    out[0] = sx_index1(in[0], t, tn, last);
  }
  free(t);
}
OCB(index) { OC_BI_PROLOGUE; sx_index_impl("index", nin, in, out, 0); }
OCB(rindex) { OC_BI_PROLOGUE; sx_index_impl("rindex", nin, in, out, 1); }

OCB(ostrsplit) {
  char *s, *sep;
  size_t sn, pn, i, start = 0;
  int strip = 0;
  oc_list L = {0};
  OC_BI_PROLOGUE;
  if (nin < 2 || nin > 3) oc_error("Invalid call to ostrsplit");
  if (in[0]->cls != OC_CHAR && !oc_isempty(in[0])) oc_error("ostrsplit: S and SEP must be string values");
  if (in[1]->cls != OC_CHAR) oc_error("ostrsplit: S and SEP must be string values");
  if (nin == 3) strip = oc_istrue(in[2]);
  s = sx_buf(in[0], &sn);
  sep = sx_buf(in[1], &pn);
  for (i = 0; i <= sn; i++) {
    if (i == sn || memchr(sep, s[i], pn)) {
      if (!(strip && i == start)) oc_list_push(&L, sx_s(s + start, i - start));
      start = i + 1;
    }
  }
  out[0] = oc_cell_from_values(L.n, L.v, 1);
  oc_list_free(&L);
  free(s);
  free(sep);
}

/* ---- number parsing (str2double / str2num) ---- */
static const char *sx_skipws(const char *p, const char *e) {
  while (p < e && sx_isws((unsigned char)*p)) p++;
  return p;
}
/* Parse one real number at p (no leading ws). Returns end pointer or NULL. */
static const char *sx_real(const char *p, const char *e, double *v) {
  char tmp[128];
  size_t n = (size_t)(e - p), k;
  const char *q = p;
  int sign = 1;
  char *endp;
  if (q < e && (*q == '+' || *q == '-')) { if (*q == '-') sign = -1; q++; }
  {
    size_t rem = (size_t)(e - q);
    if (rem >= 3 && sx_lc(q[0]) == 'i' && sx_lc(q[1]) == 'n' && sx_lc(q[2]) == 'f') {
      q += 3;
      if ((size_t)(e - q) >= 5 && sx_lc(q[0]) == 'i' && sx_lc(q[1]) == 'n' && sx_lc(q[2]) == 'i' &&
          sx_lc(q[3]) == 't' && sx_lc(q[4]) == 'y')
        q += 5;
      *v = sign * HUGE_VAL;
      return q;
    }
    if (rem >= 3 && sx_lc(q[0]) == 'n' && sx_lc(q[1]) == 'a' && sx_lc(q[2]) == 'n') {
      *v = NAN;
      return q + 3;
    }
    if (rem >= 2 && q[0] == 'N' && q[1] == 'A') {
      *v = NAN;
      return q + 2;
    }
  }
  if (n >= sizeof tmp) n = sizeof tmp - 1;
  for (k = 0; k < n; k++) {
    char c = p[k];
    if (!(isdigit((unsigned char)c) || c == '.' || c == 'e' || c == 'E' || c == 'd' || c == 'D' || c == '+' || c == '-')) break;
    tmp[k] = (c == 'd' || c == 'D') ? 'e' : c;
  }
  tmp[k] = 0;
  if (k == 0) return NULL;
  /* reject hex/inf forms strtod would accept: only digits/./e allowed above */
  *v = strtod(tmp, &endp);
  if (endp == tmp) return NULL;
  {
    const char *t = tmp;
    if (*t == '+' || *t == '-') t++;
    if (!(isdigit((unsigned char)*t) || (*t == '.' && isdigit((unsigned char)t[1])))) return NULL;
  }
  return p + (endp - tmp);
}
/* Parse a full token as real or complex number. */
static int sx_parse_num(const char *p, const char *e, double *re, double *im) {
  const char *q;
  double a, b;
  p = sx_skipws(p, e);
  while (e > p && sx_isws((unsigned char)e[-1])) e--;
  if (p >= e) return 0;
  *re = 0;
  *im = 0;
  if ((e - p == 1 && (*p == 'i' || *p == 'j' || *p == 'I' || *p == 'J'))) { *im = 1; return 1; }
  q = sx_real(p, e, &a);
  if (!q) {
    /* "+i" / "-i" */
    if (e - p == 2 && (p[0] == '+' || p[0] == '-') && strchr("ijIJ", p[1])) { *im = p[0] == '-' ? -1 : 1; return 1; }
    return 0;
  }
  q = sx_skipws(q, e);
  if (q == e) { *re = a; return 1; }
  if (strchr("ijIJ", *q) && q + 1 == e) { *im = a; return 1; }
  if (*q == '*' && q + 2 == e && strchr("ijIJ", q[1])) { *im = a; return 1; }
  if (*q != '+' && *q != '-') return 0;
  {
    int sg = *q == '-' ? -1 : 1;
    const char *r = sx_skipws(q + 1, e);
    if (r < e && strchr("ijIJ", *r) && r + 1 == e) { *re = a; *im = sg; return 1; }
    r = sx_real(r, e, &b);
    if (!r) return 0;
    r = sx_skipws(r, e);
    if (r < e && *r == '*') r++;
    if (r < e && strchr("ijIJ", *r) && r + 1 == e) { *re = a; *im = sg * b; return 1; }
  }
  return 0;
}

static void sx_s2d_store(OV **res, oc_idx k, double re, double im) {
  if (im != 0 && !(*res)->cplx) oc_make_complex(*res);
  (*res)->re[k] = re;
  if ((*res)->cplx) (*res)->im[k] = im;
}
OCB(str2double) {
  OV *x, *res;
  oc_idx i;
  double re, im;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to str2double");
  x = in[0];
  if (x->cls == OC_CELL) {
    res = oc_alloc(OC_DOUBLE, x->r, x->c); oc_copy_dims(res, x);
    for (i = 0; i < oc_numel(x); i++) {
      OV *e = x->cell[i];
      res->re[i] = NAN;
      if (e->cls == OC_CHAR && e->r == 1) {
        size_t n;
        char *s = sx_buf(e, &n);
        if (sx_parse_num(s, s + n, &re, &im)) sx_s2d_store(&res, i, re, im);
        free(s);
      }
    }
  } else if (x->cls == OC_CHAR) {
    oc_idx r;
    res = oc_alloc(OC_DOUBLE, x->r > 0 ? x->r : 1, 1);
    res->re[0] = NAN;
    for (r = 0; r < x->r; r++) {
      char *s = oc_row_cstr(x, r);
      res->re[r] = NAN;
      if (sx_parse_num(s, s + strlen(s), &re, &im)) sx_s2d_store(&res, r, re, im);
      free(s);
    }
  } else if (oc_isempty(x)) {
    res = oc_scalar(NAN);
  } else {
    res = oc_alloc(OC_DOUBLE, x->r, x->c); oc_copy_dims(res, x);
    for (i = 0; i < oc_numel(res); i++) res->re[i] = NAN;
  }
  oc_narrow(res);
  out[0] = res;
}

OCB(str2num) {
  char *s;
  size_t n, i;
  OV *res = NULL;
  int ok = 1, rows = 0, cols = -1;
  double *vr = NULL, *vi = NULL;
  size_t cnt = 0, cap = 0;
  int cplx = 0;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to str2num");
  if (in[0]->cls != OC_CHAR) oc_error("str2num: S must be a string or string array");
  {
    /* rows of a char matrix are joined as separate rows */
    sx_sb b = {0};
    oc_idx r;
    for (r = 0; r < in[0]->r; r++) {
      char *row = oc_row_cstr(in[0], r);
      if (r) sx_sb_putc(&b, ';');
      sx_sb_puts(&b, row);
      free(row);
    }
    s = b.p ? b.p : oc_strdup("");
    n = b.n;
  }
  for (i = 0; i < n; i++) if (s[i] == '[' || s[i] == ']') s[i] = ' ';
  i = 0;
  while (ok) {
    size_t rs = i;
    int rc = 0;
    while (i < n && s[i] != ';' && s[i] != '\n') i++;
    {
      size_t a = rs;
      while (a < i) {
        size_t b;
        double re, im;
        while (a < i && (sx_isws((unsigned char)s[a]) || s[a] == ',')) a++;
        if (a >= i) break;
        b = a;
        /* token extends to whitespace or comma, but keep "1 + 2i" style out (no spaces inside) */
        while (b < i && !sx_isws((unsigned char)s[b]) && s[b] != ',') b++;
        {
          char save = s[b];
          int got;
          s[b] = 0;
          if (!strcmp(s + a, "true")) { re = 1; im = 0; got = 1; }
          else if (!strcmp(s + a, "false")) { re = 0; im = 0; got = 1; }
          else if (!strcmp(s + a, "pi")) { re = 3.14159265358979323846; im = 0; got = 1; }
          else if (!strcmp(s + a, "-pi")) { re = -3.14159265358979323846; im = 0; got = 1; }
          else if (!strcmp(s + a, "e")) { re = 2.71828182845904523536; im = 0; got = 1; }
          else got = sx_parse_num(s + a, s + b, &re, &im);
          s[b] = save;
          if (!got) { ok = 0; break; }
          if (cnt == cap) {
            cap = cap ? cap * 2 : 16;
            vr = (double *)oc_realloc(vr, cap * sizeof(double));
            vi = (double *)oc_realloc(vi, cap * sizeof(double));
          }
          vr[cnt] = re;
          vi[cnt] = im;
          if (im != 0) cplx = 1;
          cnt++;
          rc++;
        }
        a = b;
      }
    }
    if (ok && rc > 0) {
      if (cols >= 0 && rc != cols) ok = 0;
      cols = rc;
      rows++;
    }
    if (i >= n) break;
    i++;
  }
  if (ok) {
    if (rows == 0) res = oc_empty();
    else {
      int r, c;
      res = cplx ? oc_alloc_cplx(OC_DOUBLE, rows, cols) : oc_alloc(OC_DOUBLE, rows, cols);
      for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
          res->re[r + (oc_idx)c * rows] = vr[(size_t)r * (size_t)cols + (size_t)c];
          if (cplx) res->im[r + (oc_idx)c * rows] = vi[(size_t)r * (size_t)cols + (size_t)c];
        }
    }
  } else {
    res = oc_empty();
  }
  free(vr);
  free(vi);
  free(s);
  out[0] = res;
  if (nout > 1) out[1] = sx_bool(ok);
}

/* ---- base conversion ---- */
static OV *sx_dec2base(const char *fname, int nin, OV **in, int base) {
  OV *d = in[0], *res;
  oc_idx n, i;
  int len = 0, mx = 1, k;
  char *buf;
  static const char dig[] = "0123456789ABCDEF";
  if (nin < 1 || nin > 2) oc_error("Invalid call to %s", fname);
  if (d->cls == OC_CELL || !oc_hasdata_cls(d->cls)) oc_error("%s: input must be real non-negative integers", fname);
  if (nin == 2) len = (int)oc_to_double(in[1], fname);
  n = oc_numel(d);
  for (i = 0; i < n; i++) {
    double v = d->re[i];
    int w = 0;
    if (v < 0 || v != floor(v)) oc_error("%s: input must be real non-negative integers", fname);
    do { w++; v = floor(v / base); } while (v > 0);
    if (w > mx) mx = w;
  }
  if (len > mx) mx = len;
  /* S1: mx is user-controlled (huge inputs or a large LEN); the old
   * fixed 80-byte stack buffer overflowed for mx > 80. */
  buf = (char *)oc_malloc((size_t)mx + 1);
  res = oc_alloc(OC_CHAR, n, n ? mx : 0);
  for (i = 0; i < n; i++) {
    double v = d->re[i];
    for (k = 0; k < mx; k++) buf[k] = '0';
    k = mx - 1;
    while (v > 0 && k >= 0) {
      double q = floor(v / base);
      int r = (int)(v - q * base);
      buf[k--] = dig[r];
      v = q;
    }
    for (k = 0; k < mx; k++) res->re[i + (oc_idx)k * n] = buf[k];
  }
  free(buf);
  if (n == 0) { oc_unref(res); res = sx_s("", 0); }
  return res;
}
OCB(dec2bin) { OC_BI_PROLOGUE; out[0] = sx_dec2base("dec2bin", nin, in, 2); }
OCB(dec2hex) { OC_BI_PROLOGUE; out[0] = sx_dec2base("dec2hex", nin, in, 16); }

static OV *sx_base2dec(const char *fname, int nin, OV **in, int base) {
  sx_rows R = {0};
  OV *res;
  int k;
  if (nin != 1) oc_error("Invalid call to %s", fname);
  if (in[0]->cls != OC_CHAR && in[0]->cls != OC_CELL) oc_error("%s: S must be a string or cellstring", fname);
  sx_rows_from(&R, in[0], 1, fname);
  res = oc_alloc(OC_DOUBLE, R.n, 1);
  for (k = 0; k < R.n; k++) {
    double v = 0;
    size_t j;
    int any = 0;
    for (j = 0; j < R.len[k]; j++) {
      int c = (unsigned char)R.r[k][j], dv;
      if (c == ' ') continue;
      if (c >= '0' && c <= '9') dv = c - '0';
      else if (c >= 'a' && c <= 'f') dv = c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') dv = c - 'A' + 10;
      else dv = 99;
      if (dv >= base) { v = NAN; break; }
      v = v * base + dv;
      any = 1;
    }
    res->re[k] = any ? v : NAN;
  }
  sx_rows_free(&R);
  return res;
}
OCB(bin2dec) { OC_BI_PROLOGUE; out[0] = sx_base2dec("bin2dec", nin, in, 2); }
OCB(hex2dec) { OC_BI_PROLOGUE; out[0] = sx_base2dec("hex2dec", nin, in, 16); }

static int sx_csize(int cls) {
  switch (cls) {
  case OC_INT8: case OC_UINT8: case OC_CHAR: case OC_LOGICAL: return 1;
  case OC_INT16: case OC_UINT16: return 2;
  case OC_INT32: case OC_UINT32: case OC_SINGLE: return 4;
  case OC_INT64: case OC_UINT64: case OC_DOUBLE: return 8;
  default: return 0;
  }
}
static void sx_put_native(unsigned char *p, int cls, double v) {
  switch (cls) {
  case OC_INT8: { int8_t t = (int8_t)v; memcpy(p, &t, 1); break; }
  case OC_UINT8: case OC_CHAR: case OC_LOGICAL: { uint8_t t = (uint8_t)v; memcpy(p, &t, 1); break; }
  case OC_INT16: { int16_t t = (int16_t)v; memcpy(p, &t, 2); break; }
  case OC_UINT16: { uint16_t t = (uint16_t)v; memcpy(p, &t, 2); break; }
  case OC_INT32: { int32_t t = (int32_t)v; memcpy(p, &t, 4); break; }
  case OC_UINT32: { uint32_t t = (uint32_t)v; memcpy(p, &t, 4); break; }
  case OC_INT64: { int64_t t = (int64_t)v; memcpy(p, &t, 8); break; }
  case OC_UINT64: { uint64_t t = (uint64_t)v; memcpy(p, &t, 8); break; }
  case OC_SINGLE: { float t = (float)v; memcpy(p, &t, 4); break; }
  default: memcpy(p, &v, 8); break;
  }
}
static double sx_get_native(const unsigned char *p, int cls) {
  switch (cls) {
  case OC_INT8: { int8_t t; memcpy(&t, p, 1); return t; }
  case OC_UINT8: case OC_CHAR: case OC_LOGICAL: { uint8_t t; memcpy(&t, p, 1); return t; }
  case OC_INT16: { int16_t t; memcpy(&t, p, 2); return t; }
  case OC_UINT16: { uint16_t t; memcpy(&t, p, 2); return t; }
  case OC_INT32: { int32_t t; memcpy(&t, p, 4); return t; }
  case OC_UINT32: { uint32_t t; memcpy(&t, p, 4); return t; }
  case OC_INT64: { int64_t t; memcpy(&t, p, 8); return (double)t; }
  case OC_UINT64: { uint64_t t; memcpy(&t, p, 8); return (double)t; }
  case OC_SINGLE: { float t; memcpy(&t, p, 4); return t; }
  default: { double t; memcpy(&t, p, 8); return t; }
  }
}
OCB(typecast) {
  OV *x, *res;
  char *cn;
  int to, fs, ts;
  oc_idx n, i, m;
  unsigned char *buf;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to typecast");
  x = in[0];
  if (!oc_isnumeric_cls(x->cls) && x->cls != OC_LOGICAL && x->cls != OC_CHAR)
    oc_error("typecast: X must be a numeric array");
  if (x->cplx) oc_error("typecast: X must be a real numeric array");
  if (x->r != 1 && x->c != 1 && !oc_isempty(x)) oc_error("typecast: X must be a vector");
  cn = sx_arg_str(in[1], "typecast", "CLASS");
  to = oc_class_from_name(cn);
  free(cn);
  if (to < 0 || !(oc_isnumeric_cls(to) || to == OC_CHAR || to == OC_LOGICAL)) oc_error("typecast: TYPE name not valid");
  fs = sx_csize(x->cls);
  ts = sx_csize(to);
  n = oc_numel(x);
  if ((n * fs) % ts) oc_error("typecast: incorrect number of input values to make output value");
  buf = (unsigned char *)oc_malloc((size_t)(n * fs) + 8);
  for (i = 0; i < n; i++) sx_put_native(buf + i * fs, x->cls, x->re[i]);
  m = n * fs / ts;
  res = x->c == 1 && x->r != 1 ? oc_alloc((oc_class)to, m, 1) : oc_alloc((oc_class)to, 1, m);
  for (i = 0; i < m; i++) res->re[i] = sx_get_native(buf + i * ts, to);
  free(buf);
  out[0] = res;
}

/* num2hex / hex2num: the bytes of each element, most significant first */
static const char *sx_cls_errname(const OV *x) {
  switch (x->cls) {
  case OC_LOGICAL: return oc_numel(x) == 1 ? "bool" : "bool matrix";
  case OC_CELL: return "cell";
  case OC_STRUCT: return oc_numel(x) == 1 ? "scalar struct" : "struct";
  default: return oc_class_name(x->cls);
  }
}
OCB(num2hex) {
  OV *x, *res;
  int sz, asCell = 0;
  oc_idx n, i, k;
  unsigned char b[8];
  static const char hx[] = "0123456789abcdef";
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to num2hex");
  x = in[0];
  if (nin == 2) {
    char *o = sx_arg_str(in[1], "num2hex", "CELL");
    asCell = strcmp(o, "cell") == 0;
    free(o);
  }
  if (!oc_isnumeric_cls(x->cls) && x->cls != OC_CHAR) oc_error("num2hex: wrong type argument '%s'", sx_cls_errname(x));
  if (x->cplx) oc_error("num2hex: N must be real");
  sz = sx_csize(x->cls);
  n = oc_numel(x);
  if (asCell) {
    res = oc_alloc(OC_CELL, x->r, x->c);
    for (i = 0; i < n; i++) {
      char s[17];
      sx_put_native(b, x->cls, x->re[i]);
      for (k = 0; k < sz; k++) {
        s[2 * k] = hx[b[sz - 1 - k] >> 4];
        s[2 * k + 1] = hx[b[sz - 1 - k] & 15];
      }
      s[2 * sz] = 0;
      oc_set(&res->cell[i], oc_str(s)); /* S5: oc_set unrefs the placeholder empty value */
    }
  } else {
    res = oc_alloc(OC_CHAR, n, n ? 2 * sz : 0);
    for (i = 0; i < n; i++) {
      sx_put_native(b, x->cls, x->re[i]);
      for (k = 0; k < sz; k++) {
        res->re[i + (2 * k) * n] = hx[b[sz - 1 - k] >> 4];
        res->re[i + (2 * k + 1) * n] = hx[b[sz - 1 - k] & 15];
      }
    }
  }
  out[0] = res;
}
OCB(hex2num) {
  OV *s, *res;
  int to = OC_DOUBLE, sz, cellIn;
  oc_idx n, i, k, len;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to hex2num");
  s = in[0];
  if (nin == 2) {
    char *cn = sx_arg_str(in[1], "hex2num", "CLASS");
    to = oc_class_from_name(cn);
    if (to < 0 || to == OC_LOGICAL || !(oc_isnumeric_cls(to) || to == OC_CHAR)) {
      oc_error("hex2num: unrecognized CLASS '%s'", cn);
    }
    free(cn);
  }
  cellIn = s->cls == OC_CELL;
  if (!cellIn && s->cls != OC_CHAR)
    oc_error("octave_base_value::cellstr_value(): wrong type argument '%s'",
             s->cls == OC_LOGICAL ? sx_cls_errname(s) : (oc_numel(s) == 1 ? "scalar" : "matrix"));
  sz = sx_csize(to);
  n = cellIn ? oc_numel(s) : s->r;
  res = cellIn ? oc_alloc((oc_class)to, s->r, s->c) : oc_alloc((oc_class)to, n, 1);
  for (i = 0; i < n; i++) {
    unsigned char b[8] = {0};
    char *str;
    if (cellIn) {
      if (s->cell[i]->cls != OC_CHAR) oc_error("hex2num: S must be a string or cellstring");
      str = oc_to_cstr(s->cell[i]);
    } else {
      str = (char *)oc_malloc((size_t)s->c + 1);
      for (k = 0; k < s->c; k++) str[k] = (char)s->re[i + k * s->r];
      str[s->c] = 0;
    }
    len = (oc_idx)strlen(str);
    if (len > 2 * sz) oc_error("hex2num: S must be no more than %d characters", 2 * sz);
    for (k = 0; k < len; k++) {
      int c = (unsigned char)str[k], v;
      if (c >= '0' && c <= '9') v = c - '0';
      else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
      else oc_error("hex2num: invalid character '%c' found in string S", c);
      b[sz - 1 - k / 2] |= (unsigned char)(k % 2 ? v : v << 4);
    }
    free(str);
    res->re[i] = sx_get_native(b, to);
  }
  out[0] = res;
}

/* ================================================================== */
/* Regular expressions (compact backtracking engine)                   */
/* ================================================================== */
enum { SX_RCH, SX_RANY, SX_RSET, SX_RBOL, SX_REOL, SX_RWB, SX_RNWB, SX_RGRP, SX_RALT, SX_RREP, SX_RBREF, SX_RLOOK };
#define SX_MAXG 64
typedef struct sx_rn {
  int t, c, mn, mx, lazy, grp, neg, nalt;
  unsigned char set[32];
  struct sx_rn *child, *next, **alts;
} sx_rn;
typedef struct {
  const char *p;
  size_t i, n;
  sx_rn **all;
  int nall, call, ngrp;
  char *gname[SX_MAXG + 1];
  int icase, dotall, lineanch;
  sx_rn *head;
} sx_rx;

static sx_rn *sx_rnew(sx_rx *R, int t) {
  sx_rn *x = (sx_rn *)oc_calloc(1, sizeof(sx_rn));
  if (R->nall == R->call) {
    R->call = R->call ? 2 * R->call : 32;
    R->all = (sx_rn **)oc_realloc(R->all, (size_t)R->call * sizeof(sx_rn *));
  }
  R->all[R->nall++] = x;
  x->t = t;
  x->grp = -1;
  return x;
}
static void sx_rfree(sx_rx *R) {
  int k;
  for (k = 0; k < R->nall; k++) { free(R->all[k]->alts); free(R->all[k]); }
  free(R->all);
  for (k = 0; k <= SX_MAXG; k++) free(R->gname[k]);
  R->all = NULL;
  R->nall = 0;
}
static void sx_sadd(unsigned char *s, int c) { s[(c >> 3) & 31] |= (unsigned char)(1u << (c & 7)); }
static int sx_stest(const unsigned char *s, int c) { return (s[(c >> 3) & 31] >> (c & 7)) & 1; }
static int sx_isw(int c) { return isalnum(c) || c == '_'; }
static void sx_class_esc(unsigned char *set, int e) {
  unsigned char tmp[32];
  int c, low = tolower(e);
  memset(tmp, 0, sizeof tmp);
  for (c = 0; c < 256; c++) {
    int in = low == 'd' ? (c >= '0' && c <= '9') : low == 'w' ? sx_isw(c) : (c == ' ' || (c >= 9 && c <= 13));
    if (in) sx_sadd(tmp, c);
  }
  for (c = 0; c < 256; c++) {
    int in = sx_stest(tmp, c);
    if (isupper(e)) in = !in;
    if (in) sx_sadd(set, c);
  }
}
static int sx_esc_char(int e) {
  switch (e) {
  case 'n': return '\n';
  case 't': return '\t';
  case 'r': return '\r';
  case 'f': return '\f';
  case 'v': return '\v';
  case 'a': return 7;
  case 'e': return 27;
  case '0': return 0;
  default: return e;
  }
}
static int sx_hexv(int c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
static sx_rn *sx_ralt(sx_rx *R);

static sx_rn *sx_rset(sx_rx *R) {
  sx_rn *x = sx_rnew(R, SX_RSET);
  int first = 1, c;
  if (R->i < R->n && R->p[R->i] == '^') { x->neg = 1; R->i++; }
  while (R->i < R->n && (R->p[R->i] != ']' || first)) {
    first = 0;
    c = (unsigned char)R->p[R->i++];
    if (c == '[' && R->i < R->n && R->p[R->i] == ':') {
      const char *end = strstr(R->p + R->i, ":]");
      if (end && (size_t)(end - R->p) < R->n) {
        size_t L = (size_t)(end - (R->p + R->i + 1));
        const char *nm = R->p + R->i + 1;
        int k;
        for (k = 0; k < 256; k++) {
          int in = 0;
          if (L == 5 && !strncmp(nm, "alpha", 5)) in = isalpha(k);
          else if (L == 5 && !strncmp(nm, "digit", 5)) in = isdigit(k);
          else if (L == 5 && !strncmp(nm, "alnum", 5)) in = isalnum(k);
          else if (L == 5 && !strncmp(nm, "space", 5)) in = isspace(k);
          else if (L == 5 && !strncmp(nm, "upper", 5)) in = isupper(k);
          else if (L == 5 && !strncmp(nm, "lower", 5)) in = islower(k);
          else if (L == 5 && !strncmp(nm, "punct", 5)) in = ispunct(k);
          else if (L == 6 && !strncmp(nm, "xdigit", 6)) in = isxdigit(k);
          else if (L == 5 && !strncmp(nm, "print", 5)) in = isprint(k);
          else if (L == 5 && !strncmp(nm, "graph", 5)) in = isgraph(k);
          else if (L == 5 && !strncmp(nm, "cntrl", 5)) in = iscntrl(k);
          else if (L == 5 && !strncmp(nm, "blank", 5)) in = k == ' ' || k == '\t';
          if (k >= 128) in = 0;
          if (in) sx_sadd(x->set, k);
        }
        R->i = (size_t)(end - R->p) + 2;
        continue;
      }
    }
    if (c == '\\' && R->i < R->n) {
      int e = (unsigned char)R->p[R->i++];
      if (strchr("dwsDWS", e)) { sx_class_esc(x->set, e); continue; }
      c = sx_esc_char(e);
    }
    if (R->i + 1 < R->n && R->p[R->i] == '-' && R->p[R->i + 1] != ']') {
      int hi, k;
      R->i++;
      hi = (unsigned char)R->p[R->i++];
      if (hi == '\\' && R->i < R->n) hi = sx_esc_char((unsigned char)R->p[R->i++]);
      for (k = c; k <= hi; k++) sx_sadd(x->set, k);
    } else {
      sx_sadd(x->set, c);
    }
  }
  if (R->i >= R->n) oc_error("regexp: unmatched [ in pattern");
  R->i++;
  if (R->icase) {
    int k;
    for (k = 0; k < 256; k++)
      if (sx_stest(x->set, k)) { sx_sadd(x->set, tolower(k)); sx_sadd(x->set, toupper(k)); }
  }
  return x;
}

static sx_rn *sx_ratom(sx_rx *R) {
  int c = (unsigned char)R->p[R->i++];
  sx_rn *x;
  switch (c) {
  case '(': {
    int grp = -2, look = 0, neg = 0;
    char *name = NULL;
    sx_rn *body;
    if (R->i < R->n && R->p[R->i] == '?') {
      R->i++;
      if (R->i < R->n && R->p[R->i] == ':') { R->i++; grp = -1; }
      else if (R->i < R->n && (R->p[R->i] == '=' || R->p[R->i] == '!')) { look = 1; neg = R->p[R->i] == '!'; R->i++; grp = -1; }
      else if (R->i + 1 < R->n && ((R->p[R->i] == '<' && R->p[R->i + 1] != '=' && R->p[R->i + 1] != '!') ||
                                   (R->p[R->i] == 'P' && R->p[R->i + 1] == '<'))) {
        size_t s;
        if (R->p[R->i] == 'P') R->i++;
        s = ++R->i;
        while (R->i < R->n && R->p[R->i] != '>') R->i++;
        if (R->i >= R->n) oc_error("regexp: unterminated named token");
        name = (char *)oc_malloc(R->i - s + 1);
        memcpy(name, R->p + s, R->i - s);
        name[R->i - s] = 0;
        R->i++;
      } else if (R->i < R->n && R->p[R->i] == '<') {
        oc_error("regexp: lookbehind assertions are not supported");
      } else {
        oc_error("regexp: unsupported group construct in pattern");
      }
    }
    if (grp == -2) {
      if (R->ngrp >= SX_MAXG) oc_error("regexp: too many capture groups");
      grp = ++R->ngrp;
      R->gname[grp] = name;
    } else {
      free(name);
    }
    body = sx_ralt(R);
    if (R->i >= R->n || R->p[R->i] != ')') oc_error("regexp: unmatched ( in pattern");
    R->i++;
    x = sx_rnew(R, look ? SX_RLOOK : SX_RGRP);
    x->child = body;
    x->grp = look ? -1 : grp;
    x->neg = neg;
    return x;
  }
  case '[':
    return sx_rset(R);
  case '.':
    return sx_rnew(R, SX_RANY);
  case '^':
    return sx_rnew(R, SX_RBOL);
  case '$':
    return sx_rnew(R, SX_REOL);
  case '\\': {
    int e;
    if (R->i >= R->n) { x = sx_rnew(R, SX_RCH); x->c = '\\'; return x; }
    e = (unsigned char)R->p[R->i++];
    if (strchr("dwsDWS", e)) { x = sx_rnew(R, SX_RSET); sx_class_esc(x->set, e); return x; }
    if (e == 'b') return sx_rnew(R, SX_RWB);
    if (e == 'B') return sx_rnew(R, SX_RNWB);
    if (e >= '1' && e <= '9') { x = sx_rnew(R, SX_RBREF); x->c = e - '0'; return x; }
    x = sx_rnew(R, SX_RCH);
    if (e == 'x') {
      int v = 0, k = 0;
      if (R->i < R->n && R->p[R->i] == '{') {
        R->i++;
        while (R->i < R->n && R->p[R->i] != '}') { int h = sx_hexv((unsigned char)R->p[R->i++]); if (h >= 0) v = v * 16 + h; }
        if (R->i < R->n) R->i++;
      } else {
        while (k < 2 && R->i < R->n && sx_hexv((unsigned char)R->p[R->i]) >= 0) { v = v * 16 + sx_hexv((unsigned char)R->p[R->i++]); k++; }
      }
      x->c = v & 255;
    } else {
      x->c = sx_esc_char(e);
    }
    return x;
  }
  default:
    x = sx_rnew(R, SX_RCH);
    x->c = c;
    return x;
  }
}

static int sx_rquant(sx_rx *R, int *mn, int *mx) {
  int c;
  if (R->i >= R->n) return 0;
  c = R->p[R->i];
  if (c == '*') { *mn = 0; *mx = -1; R->i++; return 1; }
  if (c == '+') { *mn = 1; *mx = -1; R->i++; return 1; }
  if (c == '?') { *mn = 0; *mx = 1; R->i++; return 1; }
  if (c == '{') {
    size_t j = R->i + 1;
    int a = 0, b, any = 0;
    while (j < R->n && isdigit((unsigned char)R->p[j])) { a = a * 10 + (R->p[j++] - '0'); any = 1; }
    if (!any) return 0;
    b = a;
    if (j < R->n && R->p[j] == ',') {
      j++;
      if (j < R->n && isdigit((unsigned char)R->p[j])) {
        b = 0;
        while (j < R->n && isdigit((unsigned char)R->p[j])) b = b * 10 + (R->p[j++] - '0');
      } else {
        b = -1;
      }
    }
    if (j >= R->n || R->p[j] != '}') return 0;
    R->i = j + 1;
    *mn = a;
    *mx = b;
    return 1;
  }
  return 0;
}

static sx_rn *sx_rseq(sx_rx *R) {
  sx_rn *head = NULL, *tail = NULL;
  while (R->i < R->n && R->p[R->i] != '|' && R->p[R->i] != ')') {
    sx_rn *a = sx_ratom(R);
    int mn, mx;
    while (sx_rquant(R, &mn, &mx)) {
      sx_rn *q = sx_rnew(R, SX_RREP);
      q->child = a;
      q->mn = mn;
      q->mx = mx;
      if (R->i < R->n && R->p[R->i] == '?') { q->lazy = 1; R->i++; }
      else if (R->i < R->n && R->p[R->i] == '+') R->i++;
      a = q;
    }
    if (tail) tail->next = a; else head = a;
    tail = a;
  }
  return head;
}
static sx_rn *sx_ralt(sx_rx *R) {
  sx_rn *first = sx_rseq(R), *a;
  if (R->i >= R->n || R->p[R->i] != '|') return first;
  a = sx_rnew(R, SX_RALT);
  a->alts = (sx_rn **)oc_malloc(sizeof(sx_rn *) * 4);
  a->alts[a->nalt++] = first;
  while (R->i < R->n && R->p[R->i] == '|') {
    R->i++;
    if ((a->nalt & 3) == 0) a->alts = (sx_rn **)oc_realloc(a->alts, sizeof(sx_rn *) * (size_t)(a->nalt + 4));
    a->alts[a->nalt++] = sx_rseq(R);
  }
  return a;
}
static void sx_rcomp(sx_rx *R, const char *p, size_t n, int icase) {
  memset(R, 0, sizeof *R);
  R->p = p;
  R->n = n;
  R->icase = icase;
  R->dotall = 1;
  R->head = sx_ralt(R);
  if (R->i < R->n) oc_error("regexp: unmatched ) in pattern");
}

typedef struct sx_k { int t; sx_rn *n; int cnt, st; struct sx_k *nx; } sx_k;
enum { SX_KN, SX_KG, SX_KR, SX_KL };
typedef struct { sx_rx *R; const unsigned char *s; int len; int *cap; int mend; } sx_rm;
static int sx_rmn(sx_rm *M, sx_rn *n, int i, sx_k *k);
static int sx_rrep(sx_rm *M, sx_rn *n, int i, int cnt, int last, sx_k *k);

static int sx_rpop(sx_rm *M, int i, sx_k *k) {
  if (!k) { M->mend = i; return 1; }
  switch (k->t) {
  case SX_KN:
    return sx_rmn(M, k->n, i, k->nx);
  case SX_KG: {
    int g = k->cnt, os = M->cap[2 * g], oe = M->cap[2 * g + 1];
    M->cap[2 * g] = k->st;
    M->cap[2 * g + 1] = i;
    if (sx_rmn(M, k->n, i, k->nx)) return 1;
    M->cap[2 * g] = os;
    M->cap[2 * g + 1] = oe;
    return 0;
  }
  case SX_KR:
    return sx_rrep(M, k->n, i, k->cnt, k->st, k->nx);
  default:
    M->mend = i;
    return 1;
  }
}
static int sx_ceq(const sx_rm *M, int a, int b) { return a == b || (M->R->icase && tolower(a) == tolower(b)); }
/* single-character node test */
static int sx_r1(const sx_rm *M, const sx_rn *n, int i) {
  int c;
  if (i >= M->len) return 0;
  c = M->s[i];
  if (n->t == SX_RCH) return sx_ceq(M, c, n->c);
  if (n->t == SX_RANY) return M->R->dotall || c != '\n';
  return sx_stest(n->set, c) != n->neg;
}
static int sx_rmn(sx_rm *M, sx_rn *n, int i, sx_k *k) {
  sx_k f;
  if (!n) return sx_rpop(M, i, k);
  switch (n->t) {
  case SX_RCH:
  case SX_RANY:
  case SX_RSET:
    return sx_r1(M, n, i) ? sx_rmn(M, n->next, i + 1, k) : 0;
  case SX_RBOL:
    return (i == 0 || (M->R->lineanch && M->s[i - 1] == '\n')) ? sx_rmn(M, n->next, i, k) : 0;
  case SX_REOL:
    return (i == M->len || (M->R->lineanch && M->s[i] == '\n')) ? sx_rmn(M, n->next, i, k) : 0;
  case SX_RWB:
  case SX_RNWB: {
    int a = i > 0 && sx_isw(M->s[i - 1]), b = i < M->len && sx_isw(M->s[i]);
    return ((a != b) == (n->t == SX_RWB)) ? sx_rmn(M, n->next, i, k) : 0;
  }
  case SX_RGRP:
    f.t = n->grp >= 0 ? SX_KG : SX_KN;
    f.n = n->next;
    f.cnt = n->grp;
    f.st = i;
    f.nx = k;
    return sx_rmn(M, n->child, i, &f);
  case SX_RALT: {
    int j;
    f.t = SX_KN;
    f.n = n->next;
    f.cnt = 0;
    f.st = i;
    f.nx = k;
    for (j = 0; j < n->nalt; j++)
      if (sx_rmn(M, n->alts[j], i, &f)) return 1;
    return 0;
  }
  case SX_RREP: {
    sx_rn *ch = n->child;
    if (ch->t == SX_RCH || ch->t == SX_RANY || ch->t == SX_RSET) {
      int m = 0, j;
      while ((n->mx < 0 || m < n->mx) && sx_r1(M, ch, i + m)) m++;
      if (m < n->mn) return 0;
      if (!n->lazy) {
        for (j = m; j >= n->mn; j--)
          if (sx_rmn(M, n->next, i + j, k)) return 1;
      } else {
        for (j = n->mn; j <= m; j++)
          if (sx_rmn(M, n->next, i + j, k)) return 1;
      }
      return 0;
    }
    return sx_rrep(M, n, i, 0, -1, k);
  }
  case SX_RBREF: {
    int g = n->c, L, j;
    if (g > M->R->ngrp || M->cap[2 * g] < 0) return 0;
    L = M->cap[2 * g + 1] - M->cap[2 * g];
    if (i + L > M->len) return 0;
    for (j = 0; j < L; j++)
      if (!sx_ceq(M, M->s[M->cap[2 * g] + j], M->s[i + j])) return 0;
    return sx_rmn(M, n->next, i + L, k);
  }
  case SX_RLOOK: {
    int save = M->mend, r;
    f.t = SX_KL;
    f.n = NULL;
    f.cnt = 0;
    f.st = i;
    f.nx = NULL;
    r = sx_rmn(M, n->child, i, &f);
    M->mend = save;
    return (r != n->neg) ? sx_rmn(M, n->next, i, k) : 0;
  }
  default:
    return 0;
  }
}
static int sx_rrep(sx_rm *M, sx_rn *n, int i, int cnt, int last, sx_k *k) {
  int more = (n->mx < 0 || cnt < n->mx) && !(i == last && cnt >= n->mn);
  sx_k f;
  f.t = SX_KR;
  f.n = n;
  f.cnt = cnt + 1;
  f.st = i;
  f.nx = k;
  if (!n->lazy) {
    if (more && sx_rmn(M, n->child, i, &f)) return 1;
    return cnt >= n->mn && sx_rmn(M, n->next, i, k);
  }
  if (cnt >= n->mn && sx_rmn(M, n->next, i, k)) return 1;
  return more && sx_rmn(M, n->child, i, &f);
}
static int sx_rexec(sx_rx *R, const char *s, int len, int from, int *cap) {
  sx_rm M;
  int st, g;
  M.R = R;
  M.s = (const unsigned char *)s;
  M.len = len;
  M.cap = cap;
  M.mend = -1;
  for (st = from; st <= len; st++) {
    for (g = 0; g < 2 * (R->ngrp + 1); g++) cap[g] = -1;
    if (sx_rmn(&M, R->head, st, NULL)) {
      cap[0] = st;
      cap[1] = M.mend;
      return 1;
    }
  }
  return 0;
}

/* All matches of R in s. caps stored per match, stride 2*(G+1). */
typedef struct { int n, cap, stride; int *c; } sx_ml;
static void sx_rall(sx_rx *R, const char *s, int len, int once, int emptyok, sx_ml *L) {
  int pos = 0;
  int *cap = (int *)oc_malloc(sizeof(int) * 2 * (size_t)(R->ngrp + 1));
  L->n = 0;
  L->stride = 2 * (R->ngrp + 1);
  while (pos <= len && sx_rexec(R, s, len, pos, cap)) {
    if (cap[1] == cap[0] && !emptyok) { pos = cap[0] + 1; continue; }
    if (L->n == L->cap) {
      L->cap = L->cap ? 2 * L->cap : 8;
      L->c = (int *)oc_realloc(L->c, sizeof(int) * (size_t)L->cap * (size_t)L->stride);
    }
    memcpy(L->c + (size_t)L->n * (size_t)L->stride, cap, sizeof(int) * (size_t)L->stride);
    L->n++;
    if (once) break;
    pos = cap[1] == cap[0] ? cap[1] + 1 : cap[1];
  }
  free(cap);
}

static OV *sx_tokcell(const sx_rx *R, const char *s, const int *c) {
  int G = R->ngrp, g;
  OV *t;
  if (G == 0) {
    t = oc_cell_new(1, 1);
    oc_set(&t->cell[0], sx_s(s + c[0], (size_t)(c[1] - c[0])));
    return t;
  }
  t = oc_cell_new(1, G);
  for (g = 1; g <= G; g++)
    oc_set(&t->cell[g - 1], c[2 * g] >= 0 ? sx_s(s + c[2 * g], (size_t)(c[2 * g + 1] - c[2 * g])) : sx_s("", 0));
  return t;
}
static OV *sx_tokext(const sx_rx *R, const int *c) {
  int G = R->ngrp, g;
  OV *m;
  if (G == 0) {
    m = oc_alloc(OC_DOUBLE, 1, 2);
    m->re[0] = c[0] + 1;
    m->re[1] = c[1];
    return m;
  }
  m = oc_alloc(OC_DOUBLE, G, 2);
  for (g = 1; g <= G; g++) {
    m->re[g - 1] = c[2 * g] >= 0 ? c[2 * g] + 1 : 0;
    m->re[g - 1 + G] = c[2 * g] >= 0 ? c[2 * g + 1] : -1;
  }
  return m;
}
static OV *sx_names(const sx_rx *R, const char *s, const sx_ml *L) {
  int g, any = 0;
  oc_idx e, ne = L->n > 1 ? L->n : 1;
  OV *st;
  for (g = 1; g <= R->ngrp; g++) if (R->gname[g]) any = 1;
  if (!any) return oc_struct_new(1, 1);
  st = oc_struct_new(1, ne);
  for (g = 1; g <= R->ngrp; g++) {
    if (!R->gname[g]) continue;
    if (oc_struct_findfield(st, R->gname[g]) < 0) oc_struct_addfield(st, R->gname[g]);
    for (e = 0; e < ne; e++) {
      const int *c = e < L->n ? L->c + (size_t)e * (size_t)L->stride : NULL;
      OV *v = (c && c[2 * g] >= 0) ? sx_s(s + c[2 * g], (size_t)(c[2 * g + 1] - c[2 * g])) : sx_s("", 0);
      oc_struct_set(st, e, R->gname[g], v);
    }
  }
  return st;
}

/* output codes: 0 start, 1 end, 2 te, 3 match, 4 tokens, 5 names, 6 split */
static void sx_regexp1(sx_rx *R, const OV *str, int once, int emptyok, const int *order, int norder, OV **res) {
  size_t sn;
  char *s;
  sx_ml L = {0};
  int j;
  oc_idx m;
  if (str->cls != OC_CHAR && !oc_isempty(str)) oc_error("regexp: the input string is invalid");
  s = sx_buf(str, &sn);
  sx_rall(R, s, (int)sn, once, emptyok, &L);
  for (j = 0; j < norder; j++) {
    OV *v = NULL;
    switch (order[j]) {
    case 0:
    case 1:
      if (once) {
        v = L.n ? oc_scalar(order[j] == 0 ? L.c[0] + 1 : L.c[1]) : oc_alloc(OC_DOUBLE, 1, 0);
      } else {
        v = oc_alloc(OC_DOUBLE, 1, L.n);
        for (m = 0; m < L.n; m++) v->re[m] = order[j] == 0 ? L.c[m * L.stride] + 1 : L.c[m * L.stride + 1];
      }
      break;
    case 2:
      if (once) v = L.n ? sx_tokext(R, L.c) : oc_alloc(OC_DOUBLE, 1, 0);
      else {
        v = oc_cell_new(1, L.n);
        for (m = 0; m < L.n; m++) oc_set(&v->cell[m], sx_tokext(R, L.c + m * L.stride));
      }
      break;
    case 3:
      if (once) v = L.n ? sx_s(s + L.c[0], (size_t)(L.c[1] - L.c[0])) : sx_s("", 0);
      else {
        v = oc_cell_new(1, L.n);
        for (m = 0; m < L.n; m++) {
          const int *c = L.c + m * L.stride;
          oc_set(&v->cell[m], sx_s(s + c[0], (size_t)(c[1] - c[0])));
        }
      }
      break;
    case 4:
      if (once) v = L.n ? sx_tokcell(R, s, L.c) : oc_cell_new(1, 0);
      else {
        v = oc_cell_new(1, L.n);
        for (m = 0; m < L.n; m++) oc_set(&v->cell[m], sx_tokcell(R, s, L.c + m * L.stride));
      }
      break;
    case 5:
      v = sx_names(R, s, &L);
      break;
    default: {
      int prev = 0;
      v = oc_cell_new(1, L.n + 1);
      for (m = 0; m < L.n; m++) {
        const int *c = L.c + m * L.stride;
        oc_set(&v->cell[m], sx_s(s + prev, (size_t)(c[0] - prev)));
        prev = c[1];
      }
      oc_set(&v->cell[L.n], sx_s(s + prev, sn - (size_t)prev));
      break;
    }
    }
    res[j] = v;
  }
  free(L.c);
  free(s);
}

static void sx_regexp_impl(const char *fname, int icase, int nin, OV **in, int nout, OV **out) {
  int order[16], norder = 0, once = 0, emptyok = 0, dotall = 1, lineanch = 0, k, j;
  OV *res[16];
  sx_rx R;
  size_t pn;
  char *pat;
  if (nin < 2) oc_error("Invalid call to %s", fname);
  for (k = 2; k < nin; k++) {
    char *o;
    if (!sx_isstrrow(in[k])) oc_error("%s: all optional arguments must be strings", fname);
    o = sx_buf(in[k], NULL);
    if (!strcmp(o, "once")) once = 1;
    else if (!strcmp(o, "ignorecase")) icase = 1;
    else if (!strcmp(o, "matchcase")) icase = 0;
    else if (!strcmp(o, "emptymatch")) emptyok = 1;
    else if (!strcmp(o, "noemptymatch")) emptyok = 0;
    else if (!strcmp(o, "dotall")) dotall = 1;
    else if (!strcmp(o, "dotexceptnewline")) dotall = 0;
    else if (!strcmp(o, "lineanchors")) lineanch = 1;
    else if (!strcmp(o, "stringanchors")) lineanch = 0;
    else if (!strcmp(o, "literalspacing") || !strcmp(o, "freespacing")) { /* accepted */ }
    else if (norder < 16 && !strcmp(o, "start")) order[norder++] = 0;
    else if (norder < 16 && !strcmp(o, "end")) order[norder++] = 1;
    else if (norder < 16 && !strcmp(o, "tokenExtents")) order[norder++] = 2;
    else if (norder < 16 && !strcmp(o, "match")) order[norder++] = 3;
    else if (norder < 16 && !strcmp(o, "tokens")) order[norder++] = 4;
    else if (norder < 16 && !strcmp(o, "names")) order[norder++] = 5;
    else if (norder < 16 && !strcmp(o, "split")) order[norder++] = 6;
    else { char msg[256]; snprintf(msg, sizeof msg, "%s: unknown option \"%s\"", fname, o); free(o); oc_error("%s", msg); }
    free(o);
  }
  if (norder == 0) for (norder = 0; norder < 7; norder++) order[norder] = norder;
  if (in[1]->cls != OC_CHAR && !oc_isempty(in[1])) oc_error("%s: PATTERN must be a string", fname);
  pat = sx_buf(in[1], &pn);
  sx_rcomp(&R, pat, pn, icase);
  R.dotall = dotall;
  R.lineanch = lineanch;
  {
    int nfill = nout < 1 ? 1 : nout;
    if (nfill > norder) nfill = norder;
    if (in[0]->cls == OC_CELL) {
      OV *cells[16];
      oc_idx e;
      for (j = 0; j < norder; j++) cells[j] = oc_cell_new(in[0]->r, in[0]->c);
      for (e = 0; e < oc_numel(in[0]); e++) {
        sx_regexp1(&R, in[0]->cell[e], once, emptyok, order, norder, res);
        for (j = 0; j < norder; j++) oc_set(&cells[j]->cell[e], res[j]);
      }
      for (j = 0; j < norder; j++) res[j] = cells[j];
    } else {
      sx_regexp1(&R, in[0], once, emptyok, order, norder, res);
    }
    for (j = 0; j < norder; j++) {
      if (j < nfill) out[j] = res[j];
      else oc_unref(res[j]);
    }
  }
  sx_rfree(&R);
  free(pat);
}
OCB(regexp) { OC_BI_PROLOGUE; sx_regexp_impl("regexp", 0, nin, in, nout, out); }
OCB(regexpi) { OC_BI_PROLOGUE; sx_regexp_impl("regexpi", 1, nin, in, nout, out); }

static char *sx_rep_one(sx_rx *R, const char *s, size_t sn, const char *rep, size_t rn, int once, size_t *outn) {
  sx_sb b = {0};
  int *cap = (int *)oc_malloc(sizeof(int) * 2 * (size_t)(R->ngrp + 1));
  int pos = 0, copied = 0;
  while (pos <= (int)sn && sx_rexec(R, s, (int)sn, pos, cap)) {
    size_t k;
    sx_sb_putn(&b, s + copied, (size_t)(cap[0] - copied));
    for (k = 0; k < rn; k++) {
      char c = rep[k];
      if (c == '$' && k + 1 < rn && isdigit((unsigned char)rep[k + 1])) {
        int g = rep[++k] - '0';
        if (g <= R->ngrp && cap[2 * g] >= 0) sx_sb_putn(&b, s + cap[2 * g], (size_t)(cap[2 * g + 1] - cap[2 * g]));
      } else if (c == '\\' && k + 1 < rn) {
        char e = rep[++k];
        if (e == '$' || e == '\\') sx_sb_putc(&b, e);
        else sx_sb_putc(&b, (char)sx_esc_char((unsigned char)e));
      } else {
        sx_sb_putc(&b, c);
      }
    }
    copied = cap[1];
    if (cap[1] == cap[0]) {
      if (cap[0] < (int)sn) sx_sb_putc(&b, s[cap[0]]);
      copied = cap[0] + 1;
      pos = cap[0] + 1;
    } else {
      pos = cap[1];
    }
    if (once) break;
  }
  if (copied < (int)sn) sx_sb_putn(&b, s + copied, sn - (size_t)copied);
  free(cap);
  *outn = b.n;
  if (!b.p) b.p = oc_strdup("");
  return b.p;
}
static OV *sx_regexprep1(const OV *str, int np, char **pats, size_t *pl, char **reps, size_t *rl, int nr, int once, int icase) {
  size_t sn;
  char *s;
  int k;
  OV *res;
  if (str->cls != OC_CHAR && !oc_isempty(str)) oc_error("regexprep: all arguments must be strings or cell arrays of strings");
  s = sx_buf(str, &sn);
  for (k = 0; k < np; k++) {
    sx_rx R;
    size_t nn;
    char *ns;
    int ri = nr == 1 ? 0 : k;
    sx_rcomp(&R, pats[k], pl[k], icase);
    ns = sx_rep_one(&R, s, sn, reps[ri], rl[ri], once, &nn);
    sx_rfree(&R);
    free(s);
    s = ns;
    sn = nn;
  }
  res = sx_s(s, sn);
  free(s);
  return res;
}
OCB(regexprep) {
  int once = 0, icase = 0, k, np, nr;
  char **pats, **reps;
  size_t *pl, *rl;
  OC_BI_PROLOGUE;
  if (nin < 3) oc_error("Invalid call to regexprep");
  for (k = 3; k < nin; k++) {
    if (oc_str_eq(in[k], "once")) once = 1;
    else if (oc_str_eq(in[k], "ignorecase")) icase = 1;
    else if (oc_str_eq(in[k], "matchcase")) icase = 0;
    else if (sx_isstrrow(in[k])) { /* other PCRE options accepted and ignored */ }
    else oc_error("regexprep: all optional arguments must be strings");
  }
  np = in[1]->cls == OC_CELL ? (int)oc_numel(in[1]) : 1;
  nr = in[2]->cls == OC_CELL ? (int)oc_numel(in[2]) : 1;
  if (nr != 1 && nr != np) oc_error("regexprep: inconsistent cell array dimensions");
  pats = (char **)oc_calloc((size_t)np + 1, sizeof(char *));
  pl = (size_t *)oc_calloc((size_t)np + 1, sizeof(size_t));
  reps = (char **)oc_calloc((size_t)nr + 1, sizeof(char *));
  rl = (size_t *)oc_calloc((size_t)nr + 1, sizeof(size_t));
  for (k = 0; k < np; k++) pats[k] = sx_buf(in[1]->cls == OC_CELL ? in[1]->cell[k] : in[1], &pl[k]);
  for (k = 0; k < nr; k++) reps[k] = sx_buf(in[2]->cls == OC_CELL ? in[2]->cell[k] : in[2], &rl[k]);
  if (in[0]->cls == OC_CELL) {
    OV *c = oc_cell_new(in[0]->r, in[0]->c);
    oc_idx e;
    for (e = 0; e < oc_numel(in[0]); e++)
      oc_set(&c->cell[e], sx_regexprep1(in[0]->cell[e], np, pats, pl, reps, rl, nr, once, icase));
    out[0] = c;
  } else {
    out[0] = sx_regexprep1(in[0], np, pats, pl, reps, rl, nr, once, icase);
  }
  for (k = 0; k < np; k++) free(pats[k]);
  for (k = 0; k < nr; k++) free(reps[k]);
  free(pats);
  free(pl);
  free(reps);
  free(rl);
}

/* ================================================================== */
/* Time & system                                                       */
/* ================================================================== */
static double sx_tic_t = -1;

OCB(tic) {
  double t = oc_wall();
  OC_BI_PROLOGUE;
  if (nout > 0) out[0] = oc_typed_scalar(OC_UINT64, floor(t * 1e6));
  else sx_tic_t = t;
}
OCB(toc) {
  double start, el;
  OC_BI_PROLOGUE;
  if (nin > 1) oc_error("Invalid call to toc");
  if (nin == 1) start = oc_to_double(in[0], "toc") / 1e6;
  else {
    if (sx_tic_t < 0) oc_error("toc: function called before timer initialization with tic()");
    start = sx_tic_t;
  }
  el = oc_wall() - start;
  if (nout > 0) out[0] = oc_scalar(el);
  else fprintf(oc_fid_file(1), "Elapsed time is %g seconds.\n", el);
}

static struct tm sx_localtime(double t) {
  time_t tt = (time_t)floor(t);
  struct tm r, *p = localtime(&tt);
  if (p) r = *p;
  else memset(&r, 0, sizeof r);
  return r;
}
OCB(clock) {
  double t = oc_wall();
  struct tm tm = sx_localtime(t);
  OV *v = oc_alloc(OC_DOUBLE, 1, 6);
  OC_BI_PROLOGUE;
  v->re[0] = tm.tm_year + 1900;
  v->re[1] = tm.tm_mon + 1;
  v->re[2] = tm.tm_mday;
  v->re[3] = tm.tm_hour;
  v->re[4] = tm.tm_min;
  v->re[5] = tm.tm_sec + (t - floor(t));
  out[0] = v;
}
OCB(cputime) {
  double t = (double)clock() / (double)CLOCKS_PER_SEC;
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(t);
  if (nout > 1) out[1] = oc_scalar(t);
  if (nout > 2) out[2] = oc_scalar(0);
}
OCB(time) { OC_BI_PROLOGUE; out[0] = oc_scalar(oc_wall()); }

static const char *const sx_mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *const sx_monl[] = {"January", "February", "March", "April", "May", "June", "July",
                                      "August", "September", "October", "November", "December"};
static const char *const sx_wday[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *const sx_wdayl[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static int sx_leap(double y) { return (fmod(y, 4) == 0 && fmod(y, 100) != 0) || fmod(y, 400) == 0; }
static double sx_datenum(double y, double m, double d) {
  static const int cum[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  int mi;
  /* normalise month overflow */
  while (m > 12) { m -= 12; y++; }
  while (m < 1) { m += 12; y--; }
  mi = (int)m - 1;
  return 365 * y + ceil(y / 4) - ceil(y / 100) + ceil(y / 400) + cum[mi] + d + ((mi > 1 && sx_leap(y)) ? 1 : 0);
}
static void sx_datevec(double dn, double *v) {
  double day = floor(dn), secs = (dn - day) * 86400.0, y, m;
  secs = floor(secs * 1000 + 0.5) / 1000;
  if (secs >= 86400) { day++; secs -= 86400; }
  y = floor(day / 365.2425);
  while (sx_datenum(y + 1, 1, 1) <= day) y++;
  while (sx_datenum(y, 1, 1) > day) y--;
  m = 1;
  while (m < 12 && sx_datenum(y, m + 1, 1) <= day) m++;
  v[0] = y;
  v[1] = m;
  v[2] = day - sx_datenum(y, m, 1) + 1;
  v[3] = floor(secs / 3600);
  v[4] = floor((secs - v[3] * 3600) / 60);
  v[5] = secs - v[3] * 3600 - v[4] * 60;
}
static double sx_now_dn(void) {
  double t = oc_wall();
  struct tm tm = sx_localtime(t);
  return sx_datenum(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) +
         (tm.tm_hour * 3600.0 + tm.tm_min * 60.0 + tm.tm_sec + (t - floor(t))) / 86400.0;
}
OCB(now) { OC_BI_PROLOGUE; out[0] = oc_scalar(sx_now_dn()); }

static void sx_datefmt(sx_sb *b, const double *v, double dn, const char *f) {
  int pm = strstr(f, "AM") || strstr(f, "PM");
  size_t i = 0, n = strlen(f);
  char tmp[64];
  int wd = (int)fmod(fmod(floor(dn) - 2, 7) + 7, 7);
  while (i < n) {
#define SX_TOK(t) (!strncmp(f + i, t, strlen(t)) ? (i += strlen(t), 1) : 0)
    if (SX_TOK("yyyy")) { snprintf(tmp, sizeof tmp, "%04d", (int)v[0]); sx_sb_puts(b, tmp); }
    else if (SX_TOK("yy")) { snprintf(tmp, sizeof tmp, "%02d", ((int)v[0]) % 100); sx_sb_puts(b, tmp); }
    else if (SX_TOK("mmmm")) sx_sb_puts(b, sx_monl[(int)v[1] - 1]);
    else if (SX_TOK("mmm")) sx_sb_puts(b, sx_mon[(int)v[1] - 1]);
    else if (SX_TOK("mm")) { snprintf(tmp, sizeof tmp, "%02d", (int)v[1]); sx_sb_puts(b, tmp); }
    else if (SX_TOK("dddd")) sx_sb_puts(b, sx_wdayl[wd]);
    else if (SX_TOK("ddd")) sx_sb_puts(b, sx_wday[wd]);
    else if (SX_TOK("dd")) { snprintf(tmp, sizeof tmp, "%02d", (int)v[2]); sx_sb_puts(b, tmp); }
    else if (SX_TOK("HH")) {
      int h = (int)v[3];
      if (pm) { h %= 12; if (h == 0) h = 12; }
      snprintf(tmp, sizeof tmp, "%02d", h);
      sx_sb_puts(b, tmp);
    }
    else if (SX_TOK("MM")) { snprintf(tmp, sizeof tmp, "%02d", (int)v[4]); sx_sb_puts(b, tmp); }
    else if (SX_TOK("SS")) { snprintf(tmp, sizeof tmp, "%02d", (int)floor(v[5])); sx_sb_puts(b, tmp); }
    else if (SX_TOK("FFF")) { snprintf(tmp, sizeof tmp, "%03d", (int)floor((v[5] - floor(v[5])) * 1000 + 0.5) % 1000); sx_sb_puts(b, tmp); }
    else if (SX_TOK("AM") || SX_TOK("PM")) sx_sb_puts(b, v[3] >= 12 ? "PM" : "AM");
    else if (f[i] == 'm') { sx_sb_putc(b, sx_mon[(int)v[1] - 1][0]); i++; }
    else if (f[i] == 'd') { sx_sb_putc(b, sx_wday[wd][0]); i++; }
    else sx_sb_putc(b, f[i++]);
#undef SX_TOK
  }
}
OCB(date) {
  double v[6], dn = sx_now_dn();
  sx_sb b = {0};
  OC_BI_PROLOGUE;
  sx_datevec(dn, v);
  sx_datefmt(&b, v, dn, "dd-mmm-yyyy");
  out[0] = sx_s(b.p, b.n);
  free(b.p);
}
OCB(datestr) {
  OV *d;
  double *dns;
  oc_idx n, i;
  const char *fmt = NULL;
  char *fbuf = NULL;
  sx_rows R = {0};
  OC_BI_PROLOGUE;
  if (nin > 3) oc_error("Invalid call to datestr");
  if (nin == 0) {
    dns = (double *)oc_malloc(sizeof(double));
    dns[0] = sx_now_dn();
    n = 1;
  } else {
    d = in[0];
    if (d->cls == OC_CHAR || d->cls == OC_CELL) { out[0] = oc_ref(d); return; }
    if (d->c == 6 || (d->c == 3 && d->r >= 1 && d->re[0] > 31)) {
      n = d->r;
      dns = (double *)oc_malloc(sizeof(double) * (size_t)(n + 1));
      for (i = 0; i < n; i++) {
        double y = d->re[i], m = d->re[i + n], dd = d->re[i + 2 * n];
        double h = d->c == 6 ? d->re[i + 3 * n] : 0, mi = d->c == 6 ? d->re[i + 4 * n] : 0, s = d->c == 6 ? d->re[i + 5 * n] : 0;
        dns[i] = sx_datenum(y, m, dd) + (h * 3600 + mi * 60 + s) / 86400.0;
      }
    } else {
      n = oc_numel(d);
      dns = (double *)oc_malloc(sizeof(double) * (size_t)(n + 1));
      for (i = 0; i < n; i++) dns[i] = d->re[i];
    }
  }
  if (nin >= 2) {
    if (in[1]->cls == OC_CHAR) { fbuf = sx_buf(in[1], NULL); fmt = fbuf; }
    else {
      int code = (int)oc_to_double(in[1], "datestr");
      switch (code) {
      case 0: fmt = "dd-mmm-yyyy HH:MM:SS"; break;
      case 1: fmt = "dd-mmm-yyyy"; break;
      case 2: fmt = "mm/dd/yy"; break;
      case 13: fmt = "HH:MM:SS"; break;
      case 23: fmt = "mm/dd/yyyy"; break;
      case 29: fmt = "yyyy-mm-dd"; break;
      case 30: fmt = "yyyymmddTHHMMSS"; break;
      case 31: fmt = "yyyy-mm-dd HH:MM:SS"; break;
      default: free(dns); oc_error("datestr: unsupported numeric format %d", code);
      }
    }
  } else {
    int allmid = 1;
    for (i = 0; i < n; i++) if (dns[i] != floor(dns[i])) allmid = 0;
    fmt = allmid ? "dd-mmm-yyyy" : "dd-mmm-yyyy HH:MM:SS";
  }
  for (i = 0; i < n; i++) {
    double v[6];
    sx_sb b = {0};
    sx_datevec(dns[i], v);
    sx_datefmt(&b, v, dns[i], fmt);
    sx_rows_add(&R, b.p ? b.p : "", b.n);
    free(b.p);
  }
  out[0] = sx_rows_mat(&R);
  sx_rows_free(&R);
  free(fbuf);
  free(dns);
}

OCB(pause) {
  double s;
  OC_BI_PROLOGUE;
  if (nin == 0) return;
  s = oc_to_double(in[0], "pause");
  if (oc_hook_pause) {
    oc_hook_pause(isinf(s) ? -1 : s);
    return;
  }
  if (!(s > 0) || isinf(s)) return;
  fflush(oc_fid_file(1));
#ifdef _WIN32
  Sleep((unsigned long)(s * 1000.0));
#else
  {
    struct timespec ts;
    ts.tv_sec = (time_t)floor(s);
    ts.tv_nsec = (long)((s - floor(s)) * 1e9);
    nanosleep(&ts, NULL);
  }
#endif
}

OCB(getenv) {
  char *nm;
  const char *v;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to getenv");
  nm = sx_arg_str(in[0], "getenv", "VAR");
  v = getenv(nm);
  out[0] = v ? oc_str(v) : oc_str("");
  free(nm);
}
OCB(setenv) {
  char *nm, *val;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to setenv");
  nm = sx_arg_str(in[0], "setenv", "VAR");
  val = nin == 2 ? sx_arg_str(in[1], "setenv", "VALUE") : oc_strdup("");
#ifdef _WIN32
  {
    size_t L = strlen(nm) + strlen(val) + 2;
    char *kv = (char *)oc_malloc(L);
    snprintf(kv, L, "%s=%s", nm, val);
    _putenv(kv); /* the CRT copies the string */
    free(kv);
  }
#else
  setenv(nm, val, 1);
#endif
  free(nm);
  free(val);
}

#ifdef _WIN32
/* COMMAND through the command interpreter, as system() and _popen() of the C library run it, except that
   a program without a console (--windowed) does not make Windows open one for the interpreter. Output goes
   to B unless that is NULL. Returns 0 if the interpreter does not start. */
static int sx_shell(const char *cmd, sx_sb *b, int *status) {
  const char *sh = getenv("COMSPEC");
  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  SECURITY_ATTRIBUTES sa;
  HANDLE rd = NULL, wr = NULL, nul;
  char *line;
  DWORD code = (DWORD)-1;
  BOOL ok;
  if (!sh || !*sh) sh = "cmd.exe";
  line = (char *)oc_malloc(strlen(sh) + strlen(cmd) + 8);
  sprintf(line, "%s /c %s", sh, cmd);
  memset(&si, 0, sizeof si);
  memset(&sa, 0, sizeof sa);
  si.cb = sizeof si;
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
  si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
  if (b) {
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
      if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
      free(line);
      return 0;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    si.hStdOutput = wr;
  }
  if (!si.hStdInput || si.hStdInput == INVALID_HANDLE_VALUE) si.hStdInput = nul;
  if (!si.hStdOutput || si.hStdOutput == INVALID_HANDLE_VALUE) si.hStdOutput = nul;
  if (!si.hStdError || si.hStdError == INVALID_HANDLE_VALUE) si.hStdError = nul;
  ok = CreateProcessA(NULL, line, NULL, NULL, TRUE, GetConsoleCP() ? 0 : CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
  if (wr) CloseHandle(wr);
  if (ok && b) {
    char buf[4096];
    DWORD got, i, w;
    int nap = 1;
    for (;;) {
      if (oc_hook_serve) {
        DWORD there = 0;
        if (PeekNamedPipe(rd, NULL, 0, NULL, &there, NULL) && there == 0) {
          oc_hook_serve(nap);
          if (nap < 20) nap++;
          continue;
        }
        nap = 1;
      }
      if (!ReadFile(rd, buf, sizeof buf, &got, NULL) || got == 0) break;
      for (i = w = 0; i < got; i++) { /* text mode, as _popen: CR LF is LF */
        if (buf[i] == '\n' && w == 0 && b->n && b->p[b->n - 1] == '\r') b->n--;
        else if (buf[i] == '\n' && w > 0 && buf[w - 1] == '\r') w--;
        buf[w++] = buf[i];
      }
      sx_sb_putn(b, buf, w);
    }
  }
  if (rd) CloseHandle(rd);
  if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
  free(line);
  if (!ok) return 0;
  if (oc_hook_serve) {
    int nap = 1;
    while (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
      oc_hook_serve(nap);
      if (nap < 20) nap++;
    }
  }
  WaitForSingleObject(pi.hProcess, INFINITE);
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  *status = (int)code;
  return 1;
}
#endif

OCB(system) {
  char *cmd;
  int capture, status;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 3) oc_error("Invalid call to system");
  cmd = sx_arg_str(in[0], "system", "STRING");
  capture = nout >= 2 || (nin >= 2 && oc_istrue(in[1]));
  fflush(oc_fid_file(1));
  fflush(stdout);
  if (capture) {
    sx_sb b = {0};
#ifdef _WIN32
    if (!sx_shell(cmd, &b, &status)) { free(cmd); oc_error("system: unable to start subprocess for '%s'", "command"); }
#else
    FILE *p = SX_POPEN(cmd, "r");
    char buf[4096];
    size_t k;
    if (!p) { free(cmd); oc_error("system: unable to start subprocess for '%s'", "command"); }
    while ((k = fread(buf, 1, sizeof buf, p)) > 0) sx_sb_putn(&b, buf, k);
    status = SX_PCLOSE(p);
    if (status != -1) status = (status >> 8) & 0xff;
#endif
    out[0] = oc_scalar(status);
    {
      OV *o = sx_s(b.p ? b.p : "", b.n);
      if (nout >= 2) out[1] = o;
      else oc_unref(o);
    }
    free(b.p);
  } else {
#ifdef _WIN32
    if (!sx_shell(cmd, NULL, &status)) status = -1;
#else
    status = system(cmd);
    if (status != -1) status = (status >> 8) & 0xff;
#endif
    out[0] = oc_scalar(status);
  }
  free(cmd);
}

OCB(exist) {
  char *nm, *ty = NULL;
  int r = 0, k, isb = 0;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to exist");
  nm = sx_arg_str(in[0], "exist", "NAME");
  if (nin == 2) ty = sx_arg_str(in[1], "exist", "TYPE");
  for (k = 0; k < oc_builtin_count; k++)
    if (!strcmp(oc_builtin_table[k].name, nm)) { isb = 1; break; }
  if (!ty) {
    if (isb) r = 5;
    else if (oc_lookup_fn(nm)) r = 2;
    else {
#ifdef _WIN32
      struct _stat st;
      if (_stat(nm, &st) == 0) r = SX_ISDIR(st.st_mode) ? 7 : 2;
      else if (oc_added_file(nm, NULL, NULL)) r = 2;
#else
      struct stat st;
      if (stat(nm, &st) == 0) r = SX_ISDIR(st.st_mode) ? 7 : 2;
      else if (oc_added_file(nm, NULL, NULL)) r = 2;
#endif
    }
  } else if (!strcmp(ty, "var")) {
    r = 0;
  } else if (!strcmp(ty, "builtin")) {
    r = isb ? 5 : 0;
  } else if (!strcmp(ty, "file") || !strcmp(ty, "dir")) {
#ifdef _WIN32
    struct _stat st;
    int ok = _stat(nm, &st) == 0;
#else
    struct stat st;
    int ok = stat(nm, &st) == 0;
#endif
    if (ok) {
      int dir = SX_ISDIR(st.st_mode);
      if (!strcmp(ty, "dir")) r = dir ? 7 : 0;
      else r = dir ? 7 : 2;
    } else if (!strcmp(ty, "file") && (oc_added_file(nm, NULL, NULL) || (!isb && oc_lookup_fn(nm)))) {
      r = 2;
    }
  } else if (!strcmp(ty, "class")) {
    r = 0;
  } else {
    free(nm);
    free(ty);
    oc_error("exist: unrecognized type argument \"%s\"", "TYPE");
  }
  free(nm);
  free(ty);
  out[0] = oc_scalar(r);
}

OCB(isdeployed) { OC_BI_PROLOGUE; out[0] = oc_logical(1); }

OCB(nproc) {
  long n = 1;
  OC_BI_PROLOGUE;
#ifdef _WIN32
  {
    const char *e = getenv("NUMBER_OF_PROCESSORS");
    if (e) n = strtol(e, NULL, 10);
  }
#elif defined(_SC_NPROCESSORS_ONLN)
  n = sysconf(_SC_NPROCESSORS_ONLN);
#endif
  if (n < 1) n = 1;
  out[0] = oc_scalar((double)n);
}

/* ================================================================== */
/* No-op compatibility                                                 */
/* ================================================================== */
OCB(clc) { OC_BI_PROLOGUE; }
OCB(more) { OC_BI_PROLOGUE; }
/* pkg load NAME...: the program installs a hook that knows the Forge packages compiled into it (their
 * functions were resolved at compile time) and replays their PKG_ADD registrations once */
int (*oc_pkg_load_hook)(const char *name);
OCB(pkg) {
  char *verb;
  int k;
  OC_BI_PROLOGUE;
  if (nin < 1 || in[0]->cls != OC_CHAR) return;
  verb = oc_to_cstr(in[0]);
  if (!strcmp(verb, "load")) {
    for (k = 1; k < nin; k++) {
      char *nm;
      if (in[k]->cls != OC_CHAR) continue;
      nm = oc_to_cstr(in[k]);
      if (nm[0] == '-' || (oc_pkg_load_hook && oc_pkg_load_hook(nm))) {
        free(nm);
        continue;
      }
      {
        char msg[256];
        snprintf(msg, sizeof msg, "package %s is not installed", nm);
        free(nm);
        free(verb);
        oc_error("%s", msg);
      }
    }
  }
  free(verb);
}
OCB(beep) { OC_BI_PROLOGUE; }

static int sx_contains_one(const char *hay, size_t hlen, const char *ned, size_t nlen, int icase) {
  size_t i, j;
  if (nlen == 0) return 1;
  if (nlen > hlen) return 0;
  for (i = 0; i + nlen <= hlen; i++) {
    for (j = 0; j < nlen; j++) {
      unsigned char a = (unsigned char)hay[i + j], b = (unsigned char)ned[j];
      if (icase) { a = (unsigned char)tolower(a); b = (unsigned char)tolower(b); }
      if (a != b) break;
    }
    if (j == nlen) return 1;
  }
  return 0;
}

static int sx_contains_pat(const OV *s, const OV *pat, int icase) {
  char *hs;
  size_t hlen;
  int found = 0;
  if (s->cls != OC_CHAR) return 0;
  hs = oc_to_cstr(s);
  hlen = strlen(hs);
  if (pat->cls == OC_CHAR) {
    char *ns = oc_to_cstr(pat);
    found = sx_contains_one(hs, hlen, ns, strlen(ns), icase);
    free(ns);
  } else if (pat->cls == OC_CELL) {
    oc_idx k, np = oc_numel(pat);
    for (k = 0; k < np && !found; k++) {
      if (pat->cell[k]->cls == OC_CHAR) {
        char *ns = oc_to_cstr(pat->cell[k]);
        found = sx_contains_one(hs, hlen, ns, strlen(ns), icase);
        free(ns);
      }
    }
  }
  free(hs);
  return found;
}

OCB(contains) {
  int icase = 0;
  int k;
  OC_BI_PROLOGUE;
  oc_nargchk("contains", nin, 2, 4);
  for (k = 2; k + 1 < nin; k += 2) {
    if (in[k]->cls == OC_CHAR && oc_str_ieq(in[k], "IgnoreCase")) {
      icase = (in[k + 1]->cls <= OC_UINT64 && oc_numel(in[k + 1]) > 0 && in[k + 1]->re[0] != 0.0);
    }
  }
  if (in[0]->cls == OC_CHAR) {
    out[0] = oc_logical(sx_contains_pat(in[0], in[1], icase));
  } else if (in[0]->cls == OC_CELL) {
    oc_idx i, n = oc_numel(in[0]);
    oc_idx d2[2] = {in[0]->r, in[0]->c};
    OV *res = oc_alloc_nd(OC_LOGICAL, oc_ndims(in[0]), in[0]->dims ? in[0]->dims : d2);
    for (i = 0; i < n; i++) res->re[i] = sx_contains_pat(in[0]->cell[i], in[1], icase) ? 1.0 : 0.0;
    out[0] = res;
  } else {
    oc_error("contains: first argument must be a string or cell array of strings");
  }
}
