/*
 * octrt.h - octc runtime: dynamically typed GNU Octave values in portable C11.
 *
 * The compiler (octc) translates .m sources into C that calls this API. The
 * runtime is embedded inside the octc binary and amalgamated into every
 * generated program, so compiled executables have zero external dependencies
 * beyond the C library and libm.
 *
 * Conventions
 *   - Every function returning OV* returns a NEW (owned) reference unless the
 *     comment says "borrowed".
 *   - Arguments are BORROWED unless the comment says "consumes".
 *   - oc_unref(NULL) and oc_ref(NULL) are no-ops.
 *   - All callable things (user functions, builtins, anonymous functions)
 *     share the signature oc_fn. Outputs are written to out[0..nout-1] as
 *     owned references. A function may set out[0] even when nout == 0 (that
 *     value becomes `ans`).
 *   - Errors longjmp to the innermost try frame (or abort the program with
 *     "error: <msg>" on stderr and exit status 1).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef OCTRT_H
#define OCTRT_H

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1 /* keep Darwin extensions visible next to POSIX */
#endif
#if defined(_WIN32) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS 1
#endif
#if defined(__MINGW32__) && defined(__x86_64__) && !defined(__USE_MINGW_SETJMP_NON_SEH)
#define __USE_MINGW_SETJMP_NON_SEH 1 /* a plain longjmp: unwinding frame by frame crashed programs built by MinGW GCC */
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <math.h>   /* generated code uses NAN, INFINITY, floor, ... */
#include <stdlib.h> /* ... free, malloc */
#include <string.h> /* ... memcpy, strcmp */
#if defined(_MSC_VER) && !defined(__clang__)
/* The sign of Microsoft's NAN depends on the processor; Octave's NaN is positive, which typecast and num2hex show. */
static __inline double oc_plain_nan(void) {
  uint64_t b = 0x7FF8000000000000ULL;
  double d;
  memcpy(&d, &b, sizeof d);
  return d;
}
#undef NAN
#define NAN (oc_plain_nan())
#endif

/* Octave for Windows takes its inexact libm functions from the UCRT (ucrtbase.dll); other Windows
   toolchains link their own libm (or a static UCRT of another version), whose last bits differ.
   Route those functions through a table oc_init points at ucrtbase.dll, so results match Octave
   bit for bit. */
#if defined(_WIN32)
double oc_m_acos(double); double oc_m_asin(double); double oc_m_atan(double); double oc_m_acosh(double); double oc_m_asinh(double); double oc_m_atanh(double); double oc_m_cbrt(double); double oc_m_cos(double); double oc_m_cosh(double); double oc_m_erf(double); double oc_m_erfc(double); double oc_m_exp(double); double oc_m_exp2(double); double oc_m_expm1(double); double oc_m_log(double); double oc_m_log10(double); double oc_m_log1p(double); double oc_m_log2(double); double oc_m_sin(double); double oc_m_sinh(double); double oc_m_tan(double); double oc_m_tanh(double); double oc_m_tgamma(double);
double oc_m_atan2(double, double); double oc_m_hypot(double, double); double oc_m_pow(double, double);
float oc_m_acosf(float); float oc_m_asinf(float); float oc_m_atanf(float); float oc_m_acoshf(float); float oc_m_asinhf(float); float oc_m_atanhf(float); float oc_m_cbrtf(float); float oc_m_cosf(float); float oc_m_coshf(float); float oc_m_erff(float); float oc_m_erfcf(float); float oc_m_expf(float); float oc_m_exp2f(float); float oc_m_expm1f(float); float oc_m_logf(float); float oc_m_log10f(float); float oc_m_log1pf(float); float oc_m_log2f(float); float oc_m_sinf(float); float oc_m_sinhf(float); float oc_m_tanf(float); float oc_m_tanhf(float); float oc_m_tgammaf(float);
float oc_m_atan2f(float, float); float oc_m_powf(float, float);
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
#define OC_UCRT_LIBM 1
#define OC_LM(f) oc_m_##f /* the routed function, where one is passed by name */
#else
#define OC_LM(f) f
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_MSC_VER)
#define OC_NORETURN __declspec(noreturn)
#define OC_INLINE static __inline
#else
#define OC_NORETURN __attribute__((noreturn))
#define OC_INLINE static inline
#endif

typedef int64_t oc_idx;

typedef enum {
  OC_DOUBLE = 0,
  OC_SINGLE,
  OC_LOGICAL,
  OC_CHAR,
  OC_INT8,
  OC_UINT8,
  OC_INT16,
  OC_UINT16,
  OC_INT32,
  OC_UINT32,
  OC_INT64,
  OC_UINT64,
  OC_CELL,
  OC_STRUCT,
  OC_FUNC,
  OC_OBJECT /* classdef object: 1x1, properties stored like struct fields, class in the `f` slot */
} oc_class;

typedef struct OV OV;

/* Compressed-column sparse payload. A sparse OV has cls OC_DOUBLE or OC_LOGICAL, r/c the matrix size,
 * re == im == NULL and sp != NULL. cp has c+1 entries, ri/x hold nnz entries (row indices ascending per
 * column, no explicit zeros after normalisation). */
typedef struct OSparse {
  oc_idx nnz, cap;
  oc_idx *cp;
  oc_idx *ri;
  double *x;
} OSparse;

/* Uniform calling convention for every callable. */
typedef void (*oc_fn)(OV *const *caps, int nin, OV **in, int nout, OV **out);

typedef struct OFunc {
  oc_fn fn;
  char *name;   /* "sin" for @sin, NULL for anonymous functions */
  char *text;   /* "@(x) x .^ 2" for anonymous functions          */
  int ncap;
  OV **caps;    /* captured values (owned)                         */
} OFunc;

struct OV {
  int32_t refc;
  uint8_t cls;   /* oc_class */
  uint8_t cplx;  /* 1 if im != NULL (complex numeric) */
  uint8_t dq;    /* char array came from a double-quoted literal */
  uint8_t magic; /* 1 = magic colon ':' in an index list, 2 = range with fractions, 3 = diagonal matrix (both for display), 4 = see oc_range_ix, OC_RANGE_MAGIC */
  oc_idx r, c;   /* dimensions (2-D) */
  oc_idx cap;    /* allocated element capacity of re/im/cell */
  double *re;    /* numeric/char/logical data, column-major */
  double *im;    /* imaginary part or NULL */
  OV **cell;     /* OC_CELL elements (never NULL entries) */
  int nf;        /* OC_STRUCT: number of fields */
  int fcap;
  char **fn;     /* OC_STRUCT: field names */
  OV **sv;       /* OC_STRUCT: values, field-major: sv[f * numel + e] */
  OFunc *f;      /* OC_FUNC */
  double sbuf[2];/* inline storage for scalars (re, im) */
  int nd;        /* N-D arrays: number of dims (>= 3) in dims, else 0 */
  oc_idx *dims;  /* N-D arrays: all dims; see oc_ndims */
  struct OSparse *sp; /* sparse matrix payload (re/im are NULL then); see octrt_num.c */
#ifdef OCTC_SCILAB
  uint8_t sk;    /* Scilab type, see octrt_sci.h */
  char pv[8];    /* polynomial variable name */
#endif
};

/* ------------------------------------------------------------------ */
/* Core object management                                              */
/* ------------------------------------------------------------------ */
OC_INLINE oc_idx oc_numel(const OV *v) { return v->r * v->c; }
OC_INLINE OV *oc_ref(OV *v) { if (v) v->refc++; return v; }
void oc_free(OV *v);
OC_INLINE void oc_unref(OV *v) { if (v && --v->refc <= 0) oc_free(v); }
/* Replace *slot with v (consumes v, releases old value). */
OC_INLINE void oc_set(OV **slot, OV *v) { OV *old = *slot; *slot = v; oc_unref(old); }

OV *oc_alloc(oc_class cls, oc_idx r, oc_idx c);       /* zero-filled numeric/char/logical */
/* N-D arrays. An array with more than two dimensions keeps r == dims[0] and
 * c == dims[1] * dims[2] * ...: every 2-D routine sees it as r-by-c with the pages
 * side by side, which is exactly the column-major layout, so elementwise code and
 * linear indexing need no changes. Only shape-aware code asks for the dims. A dims
 * vector that no longer matches r and c (after a 2-D resize) is ignored. */
#define OC_MAXDIMS 32
int oc_ndims(const OV *v);                             /* >= 2 */
oc_idx oc_dim(const OV *v, int k);                     /* k 0-based; 1 beyond ndims */
int oc_get_dims(const OV *v, oc_idx *dims);            /* fills OC_MAXDIMS slots, returns ndims */
void oc_set_dims(OV *v, int nd, const oc_idx *dims);   /* reshape in place; numel must match */
void oc_copy_dims(OV *dst, const OV *src);             /* give dst src's shape if numel matches */
OV *oc_alloc_nd(oc_class cls, int nd, const oc_idx *dims);
int oc_bcast_nd(const char *fn, OV **a, OV **b, oc_idx *dims); /* N-D broadcast of two operands */
OV *oc_cat_nd(int dim, int n, OV **v);                 /* concatenate along dim (1-based), N-D aware */
OV *oc_alloc_cplx(oc_class cls, oc_idx r, oc_idx c);  /* zero-filled with imaginary part  */
OV *oc_scalar(double x);
OV *oc_complex(double re, double im);
OV *oc_logical(int b);
OV *oc_typed_scalar(oc_class cls, double x);          /* saturates for int classes */
#define OC_NULL_MAGIC 5
#define OC_RANGE_MAGIC 6                              /* a range of whole numbers, for typeinfo */
OV *oc_null(int cls);                                 /* the literal [] or '' assigned to x(...): deletes */
OV *oc_empty(void);                                   /* 0x0 double */
OV *oc_str(const char *s);                            /* 1xN char (0x0 for "") */
OV *oc_strn(const char *s, size_t n);
OV *oc_str_dq(const char *s, size_t n);               /* double-quoted literal */
OV *oc_charmat(int nrows, const char **rows);         /* pad rows with blanks */
OV *oc_cell_new(oc_idx r, oc_idx c);                  /* filled with [] */
OV *oc_struct_new(oc_idx r, oc_idx c);                /* struct array with no fields */
OV *oc_copy(const OV *v);                             /* shallow-unique copy (children ref'd) */
OV *oc_unique(OV **slot);                             /* make *slot uniquely owned; returns *slot (borrowed) */
void oc_ensure_cap(OV *v, oc_idx n);                  /* grow storage capacity */
void oc_make_complex(OV *v);                          /* add zeroed imaginary part */
void oc_narrow(OV *v);                                /* drop all-zero imaginary part */
OV *oc_colon(void);                                   /* magic ':' (borrowed singleton, do not unref) */
OV *oc_magic_colon(void);                             /* new ref to magic colon */

/* Read a variable: errors "'name' undefined" when v is NULL. Returns new ref. */
OV *oc_var(OV *v, const char *name);
OC_NORETURN void oc_undefined(const char *name);
OC_NORETURN void oc_undefined_at(const char *name, int line, int col); /* "... undefined near line L, column C" */
OV *oc_var_at(OV *v, const char *name, int line, int col);             /* oc_var naming the source position */
OV *oc_call_named_at(const char *name, int nin, OV **in, int line, int col);

/* ------------------------------------------------------------------ */
/* Type predicates and conversions                                     */
/* ------------------------------------------------------------------ */
OC_INLINE int oc_isnumeric_cls(int c) { return c == OC_DOUBLE || c == OC_SINGLE || (c >= OC_INT8 && c <= OC_UINT64); }
OC_INLINE int oc_isint_cls(int c) { return c >= OC_INT8 && c <= OC_UINT64; }
OC_INLINE int oc_isfloat_cls(int c) { return c == OC_DOUBLE || c == OC_SINGLE; }
OC_INLINE int oc_hasdata_cls(int c) { return c <= OC_UINT64; } /* uses re/im */
OC_INLINE int oc_isempty(const OV *v) { return v->r == 0 || v->c == 0; }
OC_INLINE int oc_isscalar(const OV *v) { return v->r == 1 && v->c == 1; }
OC_INLINE int oc_ischar(const OV *v) { return v->cls == OC_CHAR; }
OC_INLINE int oc_isstr(const OV *v) { return v->cls == OC_CHAR && (v->r == 1 || oc_numel(v) == 0); }
const char *oc_class_name(int cls);
int oc_class_from_name(const char *name); /* -1 if unknown */
/* the nearest whole number, halves away from zero, never -0; floor(x + 0.5) would be wrong just below 0.5 and above 2^52 */
static inline double oc_round(double x) {
  double t, d;
  if (!(x > -4503599627370496.0 && x < 4503599627370496.0)) return x;
  t = (double)(int64_t)x;
  d = x - t;
  return d >= 0.5 ? t + 1 : d <= -0.5 ? t - 1 : t;
}
double oc_saturate(int cls, double x);   /* round+saturate for int classes, float rounding for single */
double oc_intmin(int cls);
double oc_intmax(int cls);

double oc_to_double(const OV *v, const char *ctx);       /* scalar real value (errors otherwise) */
oc_idx oc_to_index(const OV *v, const char *ctx);        /* positive integer */
int oc_to_int(const OV *v, const char *ctx);
char *oc_to_cstr(const OV *v);                           /* malloc'd; char rows concatenated row-major; numbers -> chars */
char *oc_row_cstr(const OV *v, oc_idx row);              /* malloc'd one row of a char matrix */
/* NA, a NaN with a payload of its own, which arithmetic keeps (but not on RISC-V, whose results are always the plain NaN) */
static inline double oc_na(void) {
  uint64_t b = 0x7FF840F440000000ULL;
  double d;
  memcpy(&d, &b, sizeof d);
  return d;
}
static inline int oc_isna(double x) {
  uint64_t b;
  memcpy(&b, &x, sizeof b);
  return b == 0x7FF840F440000000ULL; /* -NA is NaN */
}
static inline const char *oc_nan_name(double x) { return oc_isna(x) ? "NA" : "NaN"; }
int oc_istrue(const OV *v);                              /* if/while semantics */
int oc_istrue_sc(const OV *v, const char *op);           /* || && operands */
OV *oc_convert(const OV *v, int cls);                    /* class conversion (double(), int32(), char()...) */
int oc_isequal(const OV *a, const OV *b);
int oc_str_eq(const OV *v, const char *s);               /* v is char row equal to s */
int oc_str_ieq(const OV *v, const char *s);              /* case-insensitive */

/* ------------------------------------------------------------------ */
/* Errors, warnings, try/catch, frames                                 */
/* ------------------------------------------------------------------ */
/* Call-stack positions for Octave's "error: called from" / "warning: called from" traceback and
 * err.stack: each compiled user function links a record while it runs and stores the line and column
 * of the statement it is executing (Octave's convention: an assignment's first target, a condition's
 * leftmost token, a for/switch keyword). line 0 = no statement started yet (shown without a position). */
typedef struct oc_tbf {
  const char *name;
  int line, col;
  struct oc_tbf *prev;
#ifdef OCTC_SCILAB
  const char *const *vn; /* names and slots of the variables: Scilab looks names up in the callers */
  OV **vl;
  int nv, nin, nout, mode;
  const char *const *gn; /* names declared global here */
  int ng;
#endif
} oc_tbf;
extern oc_tbf *oc_tb_top;

typedef struct oc_try {
  jmp_buf jb;
  struct oc_try *prev;
  int fdepth;
  oc_tbf *tb;
} oc_try;

OC_NORETURN void oc_error(const char *fmt, ...);
OC_NORETURN void oc_error_id(const char *id, const char *fmt, ...);
OC_NORETURN void oc_throw_value(OV *err);   /* err: struct with message/identifier (borrowed) */
OC_NORETURN void oc_rethrow_last(void);     /* re-raise the most recent error (unwind_protect) */
int oc_switch_match(OV *v, OV *casev);      /* switch/case comparison (cell cases match any) */
void oc_warning(const char *fmt, ...);
void oc_warning_id(const char *id, const char *fmt, ...);
void oc_try_push(oc_try *t);
void oc_try_pop(void);
void oc_try_caught(oc_try *t);              /* call first thing in the catch branch */
OV *oc_lasterror(void);                     /* MException-like struct (new ref) */
OC_INLINE jmp_buf *oc_try_jb(oc_try *t) { return &t->jb; }

/* Function frames: every compiled function stores its variables in a frame
 * registered on a global stack so errors can unwind and release them. */
OV **oc_frame_push(int n);
void oc_frame_pop(OV **frame, int n);

/* ------------------------------------------------------------------ */
/* Globals                                                             */
/* ------------------------------------------------------------------ */
OV **oc_global(const char *name);  /* stable slot for a global variable */

/* ------------------------------------------------------------------ */
/* Operators                                                           */
/* ------------------------------------------------------------------ */
enum {
  OC_OP_ADD, OC_OP_SUB, OC_OP_MUL, OC_OP_DIV, OC_OP_LDIV, OC_OP_POW,
  OC_OP_EMUL, OC_OP_EDIV, OC_OP_ELDIV, OC_OP_EPOW,
  OC_OP_LT, OC_OP_LE, OC_OP_GT, OC_OP_GE, OC_OP_EQ, OC_OP_NE,
  OC_OP_AND, OC_OP_OR
};
enum { OC_OP_NEG, OC_OP_NOT, OC_OP_UPLUS, OC_OP_TRANSPOSE, OC_OP_CTRANSPOSE };

OV *oc_binary(int op, OV *a, OV *b);
OV *oc_unary(int op, OV *a);
OV *oc_range(OV *base, OV *inc, OV *limit);           /* inc may be NULL */
OV *oc_range_ix(OV *base, OV *inc, OV *limit);        /* the same as an argument of oc_index, not stored in full */
void oc_index_args(const OV *x, int n, OV **idx);      /* store such ranges in full unless x is an array */
oc_idx oc_range_count(double base, double inc, double limit);
OV *oc_horzcat(int n, OV **v);
OV *oc_vertcat(int n, OV **v);
OV *oc_plain_matrix(OV *v);                            /* [v]: no longer a range or diagonal matrix; consumes v */
void oc_append(OV **slot, int n, OV **v, int vert);     /* *slot = [v[0], ...], v[0] being *slot; takes the refs in v */
const char *oc_op_name(int op);

/* Linear algebra kernels used by operators (implemented in octrt_lib.c). */
OV *oc_matmul(const OV *a, const OV *b);
OV *oc_mldivide(const OV *a, const OV *b);             /* a \ b */
oc_idx oc_lu_getrf(double *a, oc_idx n, oc_idx *piv);  /* LU as Octave's LAPACK rounds it; INFO */
void oc_lu_getrs(const double *lu, oc_idx n, const oc_idx *piv, double *b);
/* octrt_gemm.c: C += al * A * B on doubles, al = 1 or -1 (m x n result, k inner dimension) */
void oc_dgemm(oc_idx m, oc_idx n, oc_idx k, double al, const double *A, oc_idx lda, const double *B, oc_idx ldb, double *C, oc_idx ldc);
void oc_daxpy(oc_idx n, double al, const double *x, double *y); /* y += al * x, rounded as oc_dgemm rounds */
OV *oc_tmul(int op, OV *a, OV *b);                    /* a' * b; op tells which transpose */
double oc_dsumsq(oc_idx n, const double *x);          /* one running sum, rounded as oc_dgemm rounds */
double oc_ddot(oc_idx n, const double *x, const double *y); /* as row * column in oc_dgemm */
void oc_dgemv_t(oc_idx m, oc_idx n, double al, const double *A, oc_idx lda, const double *x, double *y); /* y += al * A' * x */
/* cnt plane rotations on adjacent columns of the m-row A, first to last or (back) last to first */
void oc_drots(oc_idx m, oc_idx cnt, const double *c, const double *s, double *A, oc_idx lda, int back);
/* octrt_svd.c: A (m x n, finite) = U * diag(s) * V', s descending with min(m,n) entries. U has uc columns and V
   vc columns (each min(m,n) or, for the full basis, m and n); pass U = V = NULL for the values alone. */
void oc_dgesvd(const double *A, oc_idx m, oc_idx n, double *s, double *U, oc_idx uc, double *V, oc_idx vc);
int oc_gemm_fused(void);  /* 1 when the two above use fused multiply-add on this CPU */
int oc_cpu_level(void);   /* x86-64: 2 AVX-512, 1 AVX2 + FMA, 0 older; 0 elsewhere */
OV *oc_mrdivide(const OV *a, const OV *b);             /* a / b */
OV *oc_mpower(const OV *a, const OV *b);               /* a ^ b (matrix) */
OV *oc_inv(const OV *a, int warn);

/* ------------------------------------------------------------------ */
/* Indexing                                                            */
/* ------------------------------------------------------------------ */
enum { OC_SUB_PAREN = 0, OC_SUB_BRACE = 1, OC_SUB_FIELD = 2 };

typedef struct oc_sub {
  int kind;
  int n;
  OV **idx;         /* PAREN / BRACE index values */
  const char *name; /* FIELD name */
} oc_sub;

OV *oc_index(OV *x, int n, OV **idx);                  /* x(idx...) ; calls x if function handle */
OV *oc_index_named(OV *x, int n, OV **idx, const char *name); /* same, with variable name for errors */
OV *oc_brace(OV *x, int n, OV **idx);                  /* x{idx...} single value */
int oc_brace_list(OV *x, int n, OV **idx, OV ***out);  /* cs-list, returns count, *out malloc'd owned refs */
OV *oc_field(OV *x, const char *name);                 /* x.name single value */
int oc_field_list(OV *x, const char *name, OV ***out); /* cs-list over struct array */
OV *oc_dynfield_name(OV *namev);                       /* validate dynamic field name; returns new ref */
OV *oc_end(OV *x, int k, int n);                       /* value of `end` in position k (0-based) of n */
void oc_assign(OV **slot, int depth, const oc_sub *subs, OV *rhs); /* rhs borrowed */
OV *oc_peek(OV *x, int depth, const oc_sub *subs);     /* value at path or [] if absent (new ref) */
void oc_save_hook(int nargs, OV **args, int nv, OV **names, OV **vals); /* `save` command (io_save.c) */
OV *oc_load_field(const OV *s, const char *name);      /* variable `name` of a `load` result (io_save.c) */
OV *oc_delete_elements(OV *x, int n, OV **idx);        /* x(idx) = [] */
OV *oc_struct_get(const OV *s, oc_idx e, const char *name);   /* borrowed or NULL */
void oc_struct_set(OV *s, oc_idx e, const char *name, OV *v); /* consumes v; s must be unique */
int oc_struct_findfield(const OV *s, const char *name);       /* -1 if absent */
int oc_struct_addfield(OV *s, const char *name);              /* returns field index */

/* ------------------------------------------------------------------ */
/* Calls, function handles, cs-lists                                    */
/* ------------------------------------------------------------------ */
typedef struct oc_list {
  int n, cap;
  OV **v;
} oc_list;

void oc_list_push(oc_list *l, OV *v);                 /* consumes v */
void oc_list_push_cs(oc_list *l, int n, OV **v);      /* consumes v[i] and frees v */
void oc_list_free(oc_list *l);

void oc_call(OV *fh, int nin, OV **in, int nout, OV **out);
OV *oc_call1(oc_fn f, const char *name, int nin, OV **in);   /* single output required */
void oc_calln(oc_fn f, const char *name, int nin, OV **in, int nout, OV **out); /* checks outputs */
OV *oc_fhandle(oc_fn f, const char *name);
OV *oc_anon(oc_fn f, const char *text, int ncap, OV **caps); /* caps borrowed (ref'd internally) */
oc_fn oc_lookup_fn(const char *name);                  /* user functions then builtins; NULL if none */
extern int (*oc_pkg_load_hook)(const char *name); /* set by programs that pkg load Forge packages */
void oc_register_fn(const char *name, oc_fn f);
/* Files compiled in with --add-file. Reading <directory of the executable>/<name> gives the compiled-in
   contents when no such file is there; every fopen of the runtime goes through oc_fopen. */
void oc_add_file(const char *name, const unsigned char *data, size_t n);
int oc_added_file(const char *path, const unsigned char **data, size_t *n);
FILE *oc_fopen(const char *path, const char *mode);
#define fopen(p, m) oc_fopen(p, m)
#ifdef _WIN32
/* With open windows: wait up to MS milliseconds and meanwhile answer Windows and repaint, but leave mouse
   and keyboard input (and so all callbacks) for later. NULL while there is no window. */
extern void (*oc_hook_serve)(int ms);
#endif
void oc_compiled_dir(const char *d); /* addpath argument whose functions were compiled in */
void oc_register_arity(const char *name, int nin, int nout); /* declared counts, negative = varargin/varargout */
OV *oc_nargin_of(const OV *fcn, int out);              /* nargin (FCN) / nargout (FCN) */        /* user function registry (feval, str2func) */
OV *oc_call_named(const char *name, int nin, OV **in); /* feval by name, single result */

/* ------------------------------------------------------------------ */
/* Output                                                              */
/* ------------------------------------------------------------------ */
void oc_display(OV *v, const char *name);   /* `x = ...` auto display */
void oc_disp(OV *v);                        /* disp(x) */
void oc_print_value(OV *v, const char *name, int indent);
char *oc_format(OV *fmt, int nargs, OV **args, size_t *len); /* sprintf engine, malloc'd */
char *oc_do_escapes(const char *s, size_t n, size_t *outlen); /* printf escape processing */
FILE *oc_fid_file(int fid);                 /* 1 = stdout, 2 = stderr, others from fopen */
int oc_fid_open(FILE *f, const char *name, const char *mode);
int oc_fid_close(int fid);
const char *oc_fid_name(int fid);

/* ------------------------------------------------------------------ */
/* Program lifecycle                                                   */
/* ------------------------------------------------------------------ */
void oc_init(int argc, char **argv);
OC_NORETURN void oc_exit(int status);
int oc_argc(void);
char **oc_argv(void);
void oc_run_main(void (*entry)(void));
/* Hooks set by the GUI runtime (octrt_sys.c defines them; NULL without GUI). */
extern void (*oc_hook_main_end)(void);   /* after the main program: serve open figures */
extern void (*oc_hook_pause)(double);    /* pause(s) that keeps windows responsive (-1 = forever) */
extern void (*oc_hook_delete_handles)(OV *); /* delete(h) for graphics handles */
OV *oc_mfilename_full(const char *base, int with_ext); /* run-time mfilename('fullpath') */      /* runs entry with top-level error handler, then exits */
int oc_capture_begin(void);                            /* evalc: redirect stdout/stderr */
OV *oc_capture_end(int tok);                           /* restore and return captured text */
void oc_capture_abort(int tok);                        /* restore on error, discard text */

/* ------------------------------------------------------------------ */
/* Helpers for builtin implementations                                  */
/* ------------------------------------------------------------------ */
/* Sparse operands: a sparse OV (sp != NULL) reaching a builtin is either handled by the name-keyed
 * sparse dispatcher (octrt_num.c) or converted to full first, so ordinary builtins never see re == NULL.
 * OCS defines a builtin that accepts sparse operands itself. */
int oc_sp_any(int nin, OV *const *in);
void oc_sp_call(const char *name, oc_fn impl, OV *const *caps, int nin, OV **in, int nout, OV **out);
#define OCS(name) void oc_bi_##name(OV *const *caps, int nin, OV **in, int nout, OV **out)
#define OCB(name) \
  static void oc_bid_##name(OV *const *caps, int nin, OV **in, int nout, OV **out); \
  void oc_bi_##name(OV *const *caps, int nin, OV **in, int nout, OV **out) { \
    if (oc_sp_any(nin, in)) oc_sp_call(#name, oc_bid_##name, caps, nin, in, nout, out); \
    else oc_bid_##name(caps, nin, in, nout, out); \
  } \
  static void oc_bid_##name(OV *const *caps, int nin, OV **in, int nout, OV **out)
/* Octave remembers whether a string came from "..." or '...' (is_dq_string, save, regexp patterns). OCBQ defines a
 * builtin whose text results carry a fixed mark: OC_Q_SQ '...', OC_Q_SQ_ALL the same inside cells too, OC_Q_DQ "...",
 * OC_Q_ARG the mark of the first argument. */
enum { OC_Q_SQ, OC_Q_SQ_ALL, OC_Q_DQ, OC_Q_ARG };
void oc_quote_results(int mode, int nin, OV *const *in, int nout, OV **out);
#define OCBQ(name, mode) \
  static void oc_biq_##name(OV *const *caps, int nin, OV **in, int nout, OV **out); \
  OCB(name) { \
    oc_biq_##name(caps, nin, in, nout, out); \
    oc_quote_results(mode, nin, in, nout, out); \
  } \
  static void oc_biq_##name(OV *const *caps, int nin, OV **in, int nout, OV **out)
/* Functions that compute in double but whose result has the class of their input. OCBC defines a builtin whose double
 * results are converted: OC_C_SINGLE to single if any argument is single, OC_C_SINGLE1 if the first one is, OC_C_ANY
 * to single or else to the integer class of any argument, OC_C_FIRST1 the first result to the class of the first
 * argument. */
enum { OC_C_SINGLE, OC_C_SINGLE1, OC_C_ANY, OC_C_FIRST1 };
void oc_class_results(int mode, int nin, OV *const *in, int nout, OV **out);
/* Octave computes and compares a double with a single in single precision: single (0.1) == 0.1. A new reference to V,
 * converted to single if it is double and OTHER is single. */
OV *oc_like_single(OV *v, const OV *other);
static inline int oc_mixed_floats(const OV *a, const OV *b) {
  return (a->cls == OC_SINGLE && b->cls == OC_DOUBLE) || (a->cls == OC_DOUBLE && b->cls == OC_SINGLE);
}
#define OCBC(name, mode) \
  static void oc_bic_##name(OV *const *caps, int nin, OV **in, int nout, OV **out); \
  OCB(name) { \
    oc_bic_##name(caps, nin, in, nout, out); \
    oc_class_results(mode, nin, in, nout, out); \
  } \
  static void oc_bic_##name(OV *const *caps, int nin, OV **in, int nout, OV **out)
#define OC_UNUSED(x) (void)(x)
#define OC_BI_PROLOGUE (void)caps; (void)nout; (void)nin; (void)in; (void)out

void oc_nargchk(const char *fname, int nin, int lo, int hi);       /* hi < 0 = unlimited */
void oc_nargoutchk(const char *fname, int nout, int hi);
/* Parse dimension arguments like zeros(n), zeros(r,c), zeros([r c]), zeros(..., 'class').
 * Returns class (default def_cls) and fills r,c. */
int oc_parse_dims(const char *fname, int nin, OV **in, oc_idx *r, oc_idx *c, int def_cls);
int oc_parse_dims_nd(const char *fname, int nin, OV **in, int *nd, oc_idx *dims, int def_cls); /* N-D sizes */
OV *oc_real_part(const OV *v);
OV *oc_imag_part(const OV *v);
OV *oc_reshape(const OV *v, oc_idx r, oc_idx c);
OV *oc_transpose(const OV *v, int conj);
OV *oc_index_cols(const OV *x, oc_idx col); /* column `col` (0-based) as new value (for loops) */
OV *oc_cell_from_values(int n, OV **v, int row); /* 1xn (row) or nx1 cell, refs taken */
void *oc_malloc(size_t n);
void *oc_calloc(size_t n, size_t sz);
void *oc_realloc(void *p, size_t n);
extern const char *const *oc_cur_argnames;
extern int oc_cur_nargnames;
extern int oc_rx_all; /* regexp reports every group, as Scilab does */
char *oc_strdup(const char *s);
int oc_dims_match(const OV *a, const OV *b);
const char *oc_dims_str(const OV *v);          /* "2x3" (static rotating buffer) */
double oc_now(void);                           /* monotonic seconds */
double oc_wall(void);                          /* wall-clock seconds since the Unix epoch */


void oc_twiddle(oc_idx k, oc_idx n, double *c, double *s);   /* cos and sin of 2*pi*k/n, exact at the special angles (octrt_num.c) */
void oc_fft1d(double *re, double *im, oc_idx n, int inv); /* unnormalised 1-D DFT in place (octrt_lib.c) */

/* Sparse matrix API (octrt_num.c). Hooks in the core call these when an operand has sp != NULL. */
OV *oc_sp_full(const OV *s);                          /* dense copy */
OV *oc_sp_from_dense(const OV *d);                    /* sparse copy of a real 2-D array */
OV *oc_sp_copy(const OV *s);
void oc_sp_free(OSparse *sp);
OV *oc_sp_binary(int op, OV *a, OV *b);               /* either operand sparse */
OV *oc_sp_unary(int op, OV *a);
OV *oc_sp_index(OV *x, int n, OV **idx, const char *name);
void oc_sp_assign(OV **slot, int depth, const struct oc_sub *subs, OV *rhs); /* *slot is sparse */
OV *oc_sp_cat(int dim, int n, OV **v);                /* dim 1 = vertcat, 2 = horzcat; some operand sparse */
void oc_sp_print(OV *v, const char *name, int disp_only);
int oc_sp_isequal(const OV *a, const OV *b);
OV *oc_sp_convert(const OV *v, int cls);
int oc_sp_istrue(const OV *v);
OV *oc_sp_transpose(const OV *v, int conj);
OV *oc_sp_index_cols(const OV *x, oc_idx col);
/* Builtin declarations (generated from builtins.def). */
#define OC_BUILTIN(name) void oc_bi_##name(OV *const *caps, int nin, OV **in, int nout, OV **out);
#include "builtins.def"
#undef OC_BUILTIN

#include "octrt_lang.h"
#ifdef OCTC_SCILAB
#include "octrt_sci.h"
#endif

typedef struct oc_builtin_entry {
  const char *name;
  oc_fn fn;
} oc_builtin_entry;
extern const oc_builtin_entry oc_builtin_table[];
extern const int oc_builtin_count;

#ifdef __cplusplus
}
#endif
#endif /* OCTRT_H */

