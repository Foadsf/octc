/*
 * octrt_num.c - numerical builtins: sparse matrices, interpolation, triangulation,
 * 2-D transforms and filters.
 *
 * Sparse matrices are compressed-column OSparse payloads hanging off an OV (sp != NULL, re == NULL).
 * The core calls the oc_sp_* hooks below when an operand is sparse; every builtin defined with OCB
 * sees only dense operands (oc_sp_call converts, or dispatches to the name-keyed sparse handlers).
 */
#include "octrt.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================== */
/* Sparse storage                                                      */
/* ================================================================== */

static OSparse *nm_sp_alloc(oc_idx c, oc_idx cap) {
  OSparse *s = (OSparse *)oc_calloc(1, sizeof(OSparse));
  if (cap < 1) cap = 1;
  s->cap = cap;
  s->cp = (oc_idx *)oc_calloc((size_t)c + 1, sizeof(oc_idx));
  s->ri = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)cap);
  s->x = (double *)oc_malloc(sizeof(double) * (size_t)cap);
  return s;
}

void oc_sp_free(OSparse *s) {
  if (!s) return;
  free(s->cp);
  free(s->ri);
  free(s->x);
  free(s);
}

static void nm_sp_reserve(OSparse *s, oc_idx need) {
  if (need <= s->cap) return;
  oc_idx nc = s->cap * 2;
  if (nc < need) nc = need;
  s->ri = (oc_idx *)oc_realloc(s->ri, sizeof(oc_idx) * (size_t)nc);
  s->x = (double *)oc_realloc(s->x, sizeof(double) * (size_t)nc);
  s->cap = nc;
}

/* Wrap a payload into a new OV (consumes s). */
static OV *nm_sp_wrap(int cls, oc_idx r, oc_idx c, OSparse *s) {
  OV *v = oc_alloc(OC_DOUBLE, 0, 0);
  if (v->re && v->re != v->sbuf) free(v->re);
  v->re = NULL;
  v->cap = 0;
  v->cls = (uint8_t)cls;
  v->r = r;
  v->c = c;
  v->sp = s;
  return v;
}

static OV *nm_sp_empty(int cls, oc_idx r, oc_idx c, oc_idx cap) { return nm_sp_wrap(cls, r, c, nm_sp_alloc(c, cap)); }

static void nm_sp_trim(OSparse *s, oc_idx c) {
  oc_idx n = s->cp[c], cap = n < 1 ? 1 : n;
  s->nnz = n;
  if (cap < s->cap) {
    s->ri = (oc_idx *)oc_realloc(s->ri, sizeof(oc_idx) * (size_t)cap);
    s->x = (double *)oc_realloc(s->x, sizeof(double) * (size_t)cap);
    s->cap = cap;
  }
}

OV *oc_sp_copy(const OV *v) {
  OSparse *s = v->sp, *t = nm_sp_alloc(v->c, s->nnz);
  memcpy(t->cp, s->cp, sizeof(oc_idx) * (size_t)(v->c + 1));
  if (s->nnz) {
    memcpy(t->ri, s->ri, sizeof(oc_idx) * (size_t)s->nnz);
    memcpy(t->x, s->x, sizeof(double) * (size_t)s->nnz);
  }
  t->nnz = s->nnz;
  return nm_sp_wrap(v->cls, v->r, v->c, t);
}

static void nm_nocomplex(const OV *v, const char *fn) {
  if (v->im) oc_error("%s: complex sparse matrices are not supported", fn);
}

/* Sparse copy of a real 2-D array. */
OV *oc_sp_from_dense(const OV *d) {
  oc_idx i, j, R = d->r, C = d->c, nz = 0, k = 0;
  int cls = d->cls == OC_LOGICAL ? OC_LOGICAL : OC_DOUBLE;
  OSparse *s;
  if (d->sp) return oc_sp_copy(d);
  if (d->cls > OC_UINT64) oc_error("sparse: wrong type argument '%s'", oc_class_name(d->cls));
  nm_nocomplex(d, "sparse");
  for (i = 0; i < R * C; i++)
    if (d->re[i] != 0) nz++;
  s = nm_sp_alloc(C, nz);
  for (j = 0; j < C; j++) {
    for (i = 0; i < R; i++) {
      double x = d->re[i + j * R];
      if (x != 0) {
        s->ri[k] = i;
        s->x[k++] = x;
      }
    }
    s->cp[j + 1] = k;
  }
  s->nnz = k;
  return nm_sp_wrap(cls, R, C, s);
}

OV *oc_sp_full(const OV *v) {
  oc_idx j, p;
  OV *d;
  OSparse *s = v->sp;
  if (!s) return oc_ref((OV *)v);
  d = oc_alloc((oc_class)v->cls, v->r, v->c);
  for (j = 0; j < v->c; j++)
    for (p = s->cp[j]; p < s->cp[j + 1]; p++) d->re[s->ri[p] + j * v->r] = s->x[p];
  return d;
}

int oc_sp_any(int nin, OV *const *in) {
  int i;
  for (i = 0; i < nin; i++)
    if (in[i] && in[i]->sp) return 1;
  return 0;
}

/* Triplets -> CSC. mode 0: sum duplicates, 1: last wins, 2: logical or. Drops zeros.
 * Sorting is two stable counting passes (by row, then by column). Consumes nothing. */
static OSparse *nm_sp_from_triplets(oc_idx R, oc_idx C, oc_idx n, const oc_idx *ii, const oc_idx *jj, const double *vv,
                                    double vscalar, int mode) {
  oc_idx *cnt, *tmp, *ord, *ord2, k, p, nz;
  OSparse *s;
  double *xs;
  cnt = (oc_idx *)oc_calloc((size_t)(R > C ? R : C) + 2, sizeof(oc_idx));
  ord = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  ord2 = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  tmp = ord2;
  /* pass 1: by row */
  for (k = 0; k < n; k++) cnt[ii[k] + 1]++;
  for (k = 0; k < R; k++) cnt[k + 1] += cnt[k];
  for (k = 0; k < n; k++) ord[cnt[ii[k]]++] = k;
  /* pass 2: by column (stable) */
  memset(cnt, 0, sizeof(oc_idx) * ((size_t)(R > C ? R : C) + 2));
  for (k = 0; k < n; k++) cnt[jj[k] + 1]++;
  for (k = 0; k < C; k++) cnt[k + 1] += cnt[k];
  for (p = 0; p < n; p++) {
    k = ord[p];
    tmp[cnt[jj[k]]++] = k;
  }
  free(ord);
  ord = ord2;
  s = nm_sp_alloc(C, n);
  xs = s->x;
  nz = 0;
  {
    oc_idx pj = 0;
    for (p = 0; p < n; p++) {
      oc_idx kk = ord[p], r0 = ii[kk], c0 = jj[kk];
      double v = vv ? vv[kk] : vscalar;
      while (pj < c0) s->cp[++pj] = nz; /* close finished columns */
      if (nz > s->cp[c0] && s->ri[nz - 1] == r0) {
        if (mode == 0) xs[nz - 1] += v;
        else if (mode == 1) xs[nz - 1] = v;
        else xs[nz - 1] = (xs[nz - 1] != 0 || v != 0) ? 1.0 : 0.0;
      } else {
        s->ri[nz] = r0;
        xs[nz++] = mode == 2 ? (v != 0 ? 1.0 : 0.0) : v;
      }
    }
    while (pj < C) s->cp[++pj] = nz;
  }
  free(cnt);
  free(ord);
  /* drop explicit zeros */
  {
    oc_idx j, w = 0, q;
    oc_idx *cp = s->cp, start = 0;
    for (j = 0; j < C; j++) {
      oc_idx end = cp[j + 1];
      for (q = start; q < end; q++)
        if (xs[q] != 0) {
          s->ri[w] = s->ri[q];
          xs[w++] = xs[q];
        }
      start = end;
      cp[j + 1] = w;
    }
    s->nnz = w;
  }
  return s;
}

static OV *nm_sp_to_sparse(const OV *v) { return v->sp ? oc_ref((OV *)v) : oc_sp_from_dense(v); }

/* ------------------------------------------------------------------ */
/* Kernels                                                             */
/* ------------------------------------------------------------------ */

static OV *nm_sp_transpose_k(const OV *v) {
  OSparse *s = v->sp, *t;
  oc_idx R = v->r, C = v->c, i, j, p, *w;
  t = nm_sp_alloc(R, s->nnz);
  for (p = 0; p < s->nnz; p++) t->cp[s->ri[p] + 1]++;
  for (i = 0; i < R; i++) t->cp[i + 1] += t->cp[i];
  w = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(R + 1));
  memcpy(w, t->cp, sizeof(oc_idx) * (size_t)R);
  for (j = 0; j < C; j++)
    for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
      oc_idx q = w[s->ri[p]]++;
      t->ri[q] = j;
      t->x[q] = s->x[p];
    }
  free(w);
  t->nnz = s->nnz;
  return nm_sp_wrap(v->cls, C, R, t);
}

OV *oc_sp_transpose(const OV *v, int conj) {
  (void)conj;
  return nm_sp_transpose_k(v);
}

OV *oc_sp_index_cols(const OV *x, oc_idx col) {
  OSparse *s = x->sp, *t;
  oc_idx n = s->cp[col + 1] - s->cp[col];
  t = nm_sp_alloc(1, n);
  if (n) {
    memcpy(t->ri, s->ri + s->cp[col], sizeof(oc_idx) * (size_t)n);
    memcpy(t->x, s->x + s->cp[col], sizeof(double) * (size_t)n);
  }
  t->cp[1] = n;
  t->nnz = n;
  return nm_sp_wrap(x->cls, x->r, 1, t);
}

/* Elementwise merge of two same-size sparse matrices. f(x,y) applied on the union (or intersection). */
typedef double (*nm_f2)(double, double);
static double nm_add(double a, double b) { return a + b; }
static double nm_sub(double a, double b) { return a - b; }
static double nm_mul(double a, double b) { return a * b; }
static double nm_lt(double a, double b) { return a < b; }
static double nm_le(double a, double b) { return a <= b; }
static double nm_gt(double a, double b) { return a > b; }
static double nm_ge(double a, double b) { return a >= b; }
static double nm_eq(double a, double b) { return a == b; }
static double nm_ne(double a, double b) { return a != b; }
static double nm_and(double a, double b) { return (a != 0 && b != 0); }
static double nm_or(double a, double b) { return (a != 0 || b != 0); }

static OV *nm_sp_merge(const OV *a, const OV *b, nm_f2 f, int inter, int cls) {
  OSparse *x = a->sp, *y = b->sp, *z;
  oc_idx C = a->c, j, p, q, pe, qe, k = 0;
  z = nm_sp_alloc(C, inter ? (x->nnz < y->nnz ? x->nnz : y->nnz) : x->nnz + y->nnz);
  for (j = 0; j < C; j++) {
    p = x->cp[j];
    pe = x->cp[j + 1];
    q = y->cp[j];
    qe = y->cp[j + 1];
    while (p < pe || q < qe) {
      oc_idx ri;
      double v;
      if (q >= qe || (p < pe && x->ri[p] < y->ri[q])) {
        ri = x->ri[p];
        v = inter ? 0 : f(x->x[p], 0.0);
        p++;
        if (inter) continue;
      } else if (p >= pe || y->ri[q] < x->ri[p]) {
        ri = y->ri[q];
        v = inter ? 0 : f(0.0, y->x[q]);
        q++;
        if (inter) continue;
      } else {
        ri = x->ri[p];
        v = f(x->x[p], y->x[q]);
        p++;
        q++;
      }
      if (v != 0) {
        z->ri[k] = ri;
        z->x[k++] = v;
      }
    }
    z->cp[j + 1] = k;
  }
  z->nnz = k;
  return nm_sp_wrap(cls, a->r, C, z);
}

/* Map a function over the stored values (f(0) must be 0). */
static OV *nm_sp_map(const OV *a, double (*f)(double), int cls) {
  OSparse *s = a->sp, *t = nm_sp_alloc(a->c, s->nnz);
  oc_idx j, p, k = 0;
  for (j = 0; j < a->c; j++) {
    for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
      double v = f(s->x[p]);
      if (v != 0) {
        t->ri[k] = s->ri[p];
        t->x[k++] = v;
      }
    }
    t->cp[j + 1] = k;
  }
  t->nnz = k;
  return nm_sp_wrap(cls, a->r, a->c, t);
}

static double nm_sc_s; /* scalar operand for nm_sc_* */
static double nm_sc_mul(double v) { return v * nm_sc_s; }
static double nm_sc_div(double v) { return v / nm_sc_s; }
static double nm_sc_pow(double v) { return pow(v, nm_sc_s); }
static double nm_sc_lt(double v) { return v < nm_sc_s; }
static double nm_sc_le(double v) { return v <= nm_sc_s; }
static double nm_sc_gt(double v) { return v > nm_sc_s; }
static double nm_sc_ge(double v) { return v >= nm_sc_s; }
static double nm_sc_eq(double v) { return v == nm_sc_s; }
static double nm_sc_ne(double v) { return v != nm_sc_s; }
static double nm_sc_and(double v) { return v != 0 && nm_sc_s != 0; }
static double nm_neg(double v) { return -v; }

static int nm_cmp_idx(const void *a, const void *b) {
  oc_idx x = *(const oc_idx *)a, y = *(const oc_idx *)b;
  return x < y ? -1 : x > y;
}

/* A*B for sparse A (m x k), sparse B (k x n). */
static OV *nm_sp_matmul_ss(const OV *a, const OV *b) {
  OSparse *x = a->sp, *y = b->sp, *z;
  oc_idx m = a->r, n = b->c, j, p, q, k = 0, *mark, *rows, nr;
  double *acc;
  mark = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(m ? m : 1));
  acc = (double *)oc_malloc(sizeof(double) * (size_t)(m ? m : 1));
  rows = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(m ? m : 1));
  for (p = 0; p < m; p++) mark[p] = -1;
  z = nm_sp_alloc(n, x->nnz + y->nnz);
  for (j = 0; j < n; j++) {
    nr = 0;
    for (q = y->cp[j]; q < y->cp[j + 1]; q++) {
      oc_idx kk = y->ri[q];
      double bv = y->x[q];
      for (p = x->cp[kk]; p < x->cp[kk + 1]; p++) {
        oc_idx i = x->ri[p];
        if (mark[i] != j) {
          mark[i] = j;
          acc[i] = x->x[p] * bv;
          rows[nr++] = i;
        } else acc[i] += x->x[p] * bv;
      }
    }
    /* sort the touched rows of this column */
    if (nr > 1) {
      oc_idx t;
      if (nr < 24) {
        oc_idx u, w;
        for (u = 1; u < nr; u++) {
          t = rows[u];
          for (w = u - 1; w >= 0 && rows[w] > t; w--) rows[w + 1] = rows[w];
          rows[w + 1] = t;
        }
      } else {
        /* radix-free: heap-less merge sort via qsort on idx */
        qsort(rows, (size_t)nr, sizeof(oc_idx), nm_cmp_idx);
      }
    }
    nm_sp_reserve(z, k + nr);
    for (p = 0; p < nr; p++) {
      double v = acc[rows[p]];
      if (v != 0) {
        z->ri[k] = rows[p];
        z->x[k++] = v;
      }
    }
    z->cp[j + 1] = k;
  }
  z->nnz = k;
  free(mark);
  free(acc);
  free(rows);
  return nm_sp_wrap(OC_DOUBLE, m, n, z);
}

/* sparse (m x k) * dense (k x n) -> dense */
static OV *nm_sp_matmul_sd(const OV *a, const OV *b) {
  OSparse *x = a->sp;
  oc_idx m = a->r, K = a->c, n = b->c, j, kk, p;
  OV *z = oc_alloc(OC_DOUBLE, m, n);
  for (j = 0; j < n; j++) {
    double *zj = z->re + j * m;
    for (kk = 0; kk < K; kk++) {
      double bv = b->re[kk + j * K];
      if (bv == 0 && !0) {
        /* NaN/Inf propagation: 0*Inf in column kk must still produce NaN. Check the column. */
        int bad = 0;
        for (p = x->cp[kk]; p < x->cp[kk + 1]; p++)
          if (!isfinite(x->x[p])) bad = 1;
        if (!bad) continue;
      }
      for (p = x->cp[kk]; p < x->cp[kk + 1]; p++) zj[x->ri[p]] += x->x[p] * bv;
    }
  }
  return z;
}

/* dense (m x k) * sparse (k x n) -> dense */
static OV *nm_sp_matmul_ds(const OV *a, const OV *b) {
  OSparse *y = b->sp;
  oc_idx m = a->r, K = a->c, n = b->c, j, p, i;
  OV *z = oc_alloc(OC_DOUBLE, m, n);
  (void)K;
  for (j = 0; j < n; j++) {
    double *zj = z->re + j * m;
    for (p = y->cp[j]; p < y->cp[j + 1]; p++) {
      const double *ak = a->re + y->ri[p] * m;
      double bv = y->x[p];
      for (i = 0; i < m; i++) zj[i] += ak[i] * bv;
    }
  }
  return z;
}

/* ------------------------------------------------------------------ */
/* Direct solver: Gilbert-Peierls LU with partial pivoting             */
/* ------------------------------------------------------------------ */

typedef struct {
  oc_idx n;
  oc_idx *Lp, *Li, *Up, *Ui, *pinv; /* L unit lower (diag first), U upper (diag last) */
  double *Lx, *Ux;
  int singular;
} NmLU;

static void nm_lu_free(NmLU *f) {
  free(f->Lp); free(f->Li); free(f->Lx); free(f->Up); free(f->Ui); free(f->Ux); free(f->pinv);
  memset(f, 0, sizeof(*f));
}

/* Factor the square CSC matrix (Ap, Ai, Ax) of order n (row indices need not be sorted). */
static void nm_lu_factor(NmLU *f, oc_idx n, const oc_idx *Ap, const oc_idx *Ai, const double *Ax) {
  oc_idx k, p, lnz = 0, unz = 0, lcap, ucap;
  oc_idx *xi, *stack, *pstack, *mark;
  double *x;
  const double tol = 0.1;
  memset(f, 0, sizeof(*f));
  f->n = n;
  lcap = 4 * Ap[n] + n + 16;
  ucap = lcap;
  f->Lp = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx));
  f->Up = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx));
  f->Li = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)lcap);
  f->Lx = (double *)oc_malloc(sizeof(double) * (size_t)lcap);
  f->Ui = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)ucap);
  f->Ux = (double *)oc_malloc(sizeof(double) * (size_t)ucap);
  f->pinv = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  xi = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  stack = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  pstack = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  mark = (oc_idx *)oc_calloc((size_t)(n ? n : 1), sizeof(oc_idx));
  x = (double *)oc_calloc((size_t)(n ? n : 1), sizeof(double));
  for (k = 0; k < n; k++) f->pinv[k] = -1;
  for (k = 0; k < n; k++) {
    oc_idx top = n, ipiv = -1, stamp = k + 1, px;
    double a = -1, pivot;
    f->Lp[k] = lnz;
    f->Up[k] = unz;
    if (lnz + n + 1 > lcap) {
      lcap = 2 * lcap + n;
      f->Li = (oc_idx *)oc_realloc(f->Li, sizeof(oc_idx) * (size_t)lcap);
      f->Lx = (double *)oc_realloc(f->Lx, sizeof(double) * (size_t)lcap);
    }
    if (unz + n + 1 > ucap) {
      ucap = 2 * ucap + n;
      f->Ui = (oc_idx *)oc_realloc(f->Ui, sizeof(oc_idx) * (size_t)ucap);
      f->Ux = (double *)oc_realloc(f->Ux, sizeof(double) * (size_t)ucap);
    }
    /* symbolic: nonzero pattern of L \ A(:,k) by depth-first search */
    for (p = Ap[k]; p < Ap[k + 1]; p++) {
      oc_idx j0 = Ai[p], head;
      if (mark[j0] == stamp) continue;
      head = 0;
      stack[0] = j0;
      mark[j0] = stamp;
      pstack[0] = f->pinv[j0] < 0 ? 0 : f->Lp[f->pinv[j0]];
      while (head >= 0) {
        oc_idx j = stack[head], J = f->pinv[j], p2 = J < 0 ? 0 : f->Lp[J + 1], pp;
        int done = 1;
        for (pp = pstack[head]; pp < p2; pp++) {
          oc_idx i = f->Li[pp];
          if (mark[i] == stamp) continue;
          pstack[head] = pp;
          mark[i] = stamp;
          head++;
          stack[head] = i;
          pstack[head] = f->pinv[i] < 0 ? 0 : f->Lp[f->pinv[i]];
          done = 0;
          break;
        }
        if (done) {
          head--;
          xi[--top] = j;
        }
      }
    }
    /* numeric: sparse triangular solve */
    for (px = top; px < n; px++) x[xi[px]] = 0;
    for (p = Ap[k]; p < Ap[k + 1]; p++) x[Ai[p]] += Ax[p];
    for (px = top; px < n; px++) {
      oc_idx j = xi[px], J = f->pinv[j], q;
      double xj;
      if (J < 0) continue;
      xj = x[j];
      for (q = f->Lp[J] + 1; q < f->Lp[J + 1]; q++) x[f->Li[q]] -= f->Lx[q] * xj;
    }
    for (px = top; px < n; px++) {
      oc_idx i = xi[px];
      if (f->pinv[i] < 0) {
        double t = fabs(x[i]);
        if (t > a || ipiv < 0) {
          a = t;
          ipiv = i;
        }
      } else {
        f->Ui[unz] = f->pinv[i];
        f->Ux[unz++] = x[i];
      }
    }
    if (ipiv < 0 || !(a > 0)) {
      f->singular = 1;
      break;
    }
    /* prefer the diagonal when it is acceptable */
    if (f->pinv[k] < 0 && mark[k] == stamp && fabs(x[k]) >= a * tol) ipiv = k;
    pivot = x[ipiv];
    f->Ui[unz] = k;
    f->Ux[unz++] = pivot;
    f->pinv[ipiv] = k;
    f->Li[lnz] = ipiv;
    f->Lx[lnz++] = 1;
    for (px = top; px < n; px++) {
      oc_idx i = xi[px];
      if (f->pinv[i] < 0) {
        f->Li[lnz] = i;
        f->Lx[lnz++] = x[i] / pivot;
      }
      x[i] = 0;
    }
  }
  if (!f->singular) {
    f->Lp[n] = lnz;
    f->Up[n] = unz;
    for (p = 0; p < lnz; p++) f->Li[p] = f->pinv[f->Li[p]];
  }
  free(xi); free(stack); free(pstack); free(mark); free(x);
}

/* Solve with one dense right-hand side in place: b := A \ b (work has n entries). */
static void nm_lu_solve(const NmLU *f, double *b, double *work) {
  oc_idx n = f->n, j, p;
  for (j = 0; j < n; j++) work[f->pinv[j]] = b[j];
  for (j = 0; j < n; j++) {
    double xj = work[j];
    if (xj != 0)
      for (p = f->Lp[j] + 1; p < f->Lp[j + 1]; p++) work[f->Li[p]] -= f->Lx[p] * xj;
  }
  for (j = n - 1; j >= 0; j--) {
    double xj;
    work[j] /= f->Ux[f->Up[j + 1] - 1];
    xj = work[j];
    if (xj != 0)
      for (p = f->Up[j]; p < f->Up[j + 1] - 1; p++) work[f->Ui[p]] -= f->Ux[p] * xj;
  }
  memcpy(b, work, sizeof(double) * (size_t)n);
}

/* Reverse Cuthill-McKee ordering of the pattern of A + A'. perm[new] = old. */
static oc_idx nm_bandwidth(oc_idx n, const oc_idx *Ap, const oc_idx *Ai, const oc_idx *inv) {
  oc_idx j, p, bw = 0;
  for (j = 0; j < n; j++)
    for (p = Ap[j]; p < Ap[j + 1]; p++) {
      oc_idx a = inv ? inv[Ai[p]] : Ai[p], b = inv ? inv[j] : j, d = a > b ? a - b : b - a;
      if (d > bw) bw = d;
    }
  return bw;
}

static oc_idx *nm_deg_g;
static int nm_cmp_deg(const void *a, const void *b) {
  oc_idx x = nm_deg_g[*(const oc_idx *)a], y = nm_deg_g[*(const oc_idx *)b];
  return x < y ? -1 : x > y;
}

static void nm_rcm(oc_idx n, const oc_idx *Ap, const oc_idx *Ai, oc_idx *perm) {
  oc_idx *ap, *ai, *deg, *fill, *queue, *lvl, i, j, p, qh, qt, nvis = 0, nz = Ap[n];
  char *seen;
  deg = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx));
  for (j = 0; j < n; j++)
    for (p = Ap[j]; p < Ap[j + 1]; p++)
      if (Ai[p] != j) {
        deg[Ai[p]]++;
        deg[j]++;
      }
  ap = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  ap[0] = 0;
  for (i = 0; i < n; i++) ap[i + 1] = ap[i] + deg[i];
  ai = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(ap[n] ? ap[n] : 1));
  fill = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  memcpy(fill, ap, sizeof(oc_idx) * (size_t)n);
  for (j = 0; j < n; j++)
    for (p = Ap[j]; p < Ap[j + 1]; p++)
      if (Ai[p] != j) {
        ai[fill[Ai[p]]++] = j;
        ai[fill[j]++] = Ai[p];
      }
  (void)nz;
  nm_deg_g = deg;
  queue = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  lvl = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  seen = (char *)oc_calloc((size_t)(n ? n : 1), 1);
  /* order starts by degree so each component starts at a low-degree node */
  {
    oc_idx *byd = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) byd[i] = i;
    qsort(byd, (size_t)n, sizeof(oc_idx), nm_cmp_deg);
    for (i = 0; i < n; i++) {
      oc_idx s = byd[i];
      int pass;
      if (seen[s]) continue;
      /* pseudo-peripheral start: two BFS sweeps */
      for (pass = 0; pass < 2; pass++) {
        oc_idx last = s, maxl = -1, cnt, q;
        char *mk = (char *)oc_calloc((size_t)n, 1); /* local visited for the sweep */
        (void)mk;
        free(mk);
        /* BFS using lvl as level array, restricted to this component: reuse queue/seen marks via stamps */
        qh = qt = 0;
        queue[qt++] = s;
        lvl[s] = 0;
        seen[s] = 2;
        cnt = 1;
        while (qh < qt) {
          oc_idx u = queue[qh++];
          if (lvl[u] > maxl || (lvl[u] == maxl && deg[u] < deg[last])) {
            maxl = lvl[u];
            last = u;
          }
          for (q = ap[u]; q < ap[u + 1]; q++) {
            oc_idx w = ai[q];
            if (!seen[w]) {
              seen[w] = 2;
              lvl[w] = lvl[u] + 1;
              queue[qt++] = w;
              cnt++;
            }
          }
        }
        for (q = 0; q < qt; q++) seen[queue[q]] = 0;
        if (pass == 0) s = last;
      }
      /* Cuthill-McKee from s */
      {
        oc_idx start = nvis, tmp[64], *nb = tmp, nbcap = 64;
        perm[nvis++] = s;
        seen[s] = 1;
        qh = start;
        while (qh < nvis) {
          oc_idx u = perm[qh++], q, m = 0;
          for (q = ap[u]; q < ap[u + 1]; q++)
            if (!seen[ai[q]]) {
              oc_idx w = ai[q];
              seen[w] = 1;
              if (m >= nbcap) {
                oc_idx *nn = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)nbcap * 2);
                memcpy(nn, nb, sizeof(oc_idx) * (size_t)m);
                if (nb != tmp) free(nb);
                nb = nn;
                nbcap *= 2;
              }
              nb[m++] = w;
            }
          if (m > 1) qsort(nb, (size_t)m, sizeof(oc_idx), nm_cmp_deg);
          for (q = 0; q < m; q++) perm[nvis++] = nb[q];
          if (nb != tmp) {
            free(nb);
            nb = tmp;
            nbcap = 64;
          }
        }
      }
    }
    free(byd);
  }
  /* reverse */
  for (i = 0; i < n / 2; i++) {
    oc_idx t = perm[i];
    perm[i] = perm[n - 1 - i];
    perm[n - 1 - i] = t;
  }
  free(ap); free(ai); free(deg); free(fill); free(queue); free(lvl); free(seen);
}

/* x = A \ B for sparse square A (n x n). B is n x m dense (bv != NULL, column-major) or sparse. Returns
 * dense n x m values in a malloc'd array, or NULL when A is numerically singular. */
static double *nm_sp_lusolve(const OV *A, const double *bv, oc_idx m) {
  oc_idx n = A->r, j, p, k, bw, bw2 = -1;
  OSparse *s = A->sp;
  oc_idx *perm = NULL, *inv = NULL;
  const oc_idx *Ap = s->cp, *Ai = s->ri;
  const double *Ax = s->x;
  oc_idx *Pp = NULL, *Pi = NULL;
  double *Px = NULL, *res, *w1, *w2;
  NmLU f;
  bw = nm_bandwidth(n, Ap, Ai, NULL);
  if (bw > 64 && n > 512) {
    perm = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
    inv = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
    nm_rcm(n, Ap, Ai, perm);
    for (j = 0; j < n; j++) inv[perm[j]] = j;
    bw2 = nm_bandwidth(n, Ap, Ai, inv);
    if (bw2 >= bw) {
      free(perm); free(inv);
      perm = inv = NULL;
    }
  }
  if (perm) {
    Pp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
    Pi = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(s->nnz ? s->nnz : 1));
    Px = (double *)oc_malloc(sizeof(double) * (size_t)(s->nnz ? s->nnz : 1));
    Pp[0] = 0;
    k = 0;
    for (j = 0; j < n; j++) {
      oc_idx oj = perm[j];
      for (p = Ap[oj]; p < Ap[oj + 1]; p++) {
        Pi[k] = inv[Ai[p]];
        Px[k++] = Ax[p];
      }
      Pp[j + 1] = k;
    }
    Ap = Pp;
    Ai = Pi;
    Ax = Px;
  }
  nm_lu_factor(&f, n, Ap, Ai, Ax);
  free(Pp); free(Pi); free(Px);
  if (f.singular) {
    nm_lu_free(&f);
    free(perm); free(inv);
    return NULL;
  }
  res = (double *)oc_malloc(sizeof(double) * (size_t)(n * m ? n * m : 1));
  w1 = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  w2 = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  for (j = 0; j < m; j++) {
    if (perm)
      for (k = 0; k < n; k++) w1[k] = bv[perm[k] + j * n];
    else memcpy(w1, bv + j * n, sizeof(double) * (size_t)n);
    nm_lu_solve(&f, w1, w2);
    if (perm)
      for (k = 0; k < n; k++) res[perm[k] + j * n] = w1[k];
    else memcpy(res + j * n, w1, sizeof(double) * (size_t)n);
  }
  free(w1); free(w2); free(perm); free(inv);
  nm_lu_free(&f);
  return res;
}

/* A \ B with A sparse. */
static OV *nm_sp_mldivide(OV *A, OV *B) {
  oc_idx n = A->r, m = B->c;
  OV *Bd, *R;
  double *x;
  if (A->r != B->r)
    oc_error_id("Octave:nonconformant-args", "operator \\: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)",
                (long long)A->r, (long long)A->c, (long long)B->r, (long long)B->c);
  if (A->r != A->c || n == 0) {
    OV *fa = oc_sp_full(A), *fb = oc_sp_full(B), *z = oc_mldivide(fa, fb), *w;
    oc_unref(fa);
    oc_unref(fb);
    if (B->sp) {
      w = oc_sp_from_dense(z);
      oc_unref(z);
      return w;
    }
    return z;
  }
  Bd = oc_sp_full(B);
  x = nm_sp_lusolve(A, Bd->re, m);
  if (!x) {
    OV *fa = oc_sp_full(A);
    oc_warning_id("Octave:singular-matrix", "matrix singular to machine precision");
    R = oc_mldivide(fa, Bd);
    oc_unref(fa);
  } else {
    R = oc_alloc(OC_DOUBLE, n, m);
    memcpy(R->re, x, sizeof(double) * (size_t)(n * m));
    free(x);
  }
  oc_unref(Bd);
  if (B->sp) {
    OV *w = oc_sp_from_dense(R);
    oc_unref(R);
    return w;
  }
  return R;
}

/* ------------------------------------------------------------------ */
/* Operators                                                           */
/* ------------------------------------------------------------------ */

static double nm_scalar_val(const OV *v) {
  if (v->sp) {
    OSparse *s = v->sp;
    return s->cp[1] > s->cp[0] ? s->x[s->cp[0]] : 0.0;
  }
  return v->re[0];
}

static void nm_nonconf(int op, const OV *a, const OV *b) {
  oc_error_id("Octave:nonconformant-args", "operator %s: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)",
              oc_op_name(op), (long long)a->r, (long long)a->c, (long long)b->r, (long long)b->c);
}

static OV *nm_sparsify_unref(OV *r) {
  OV *s;
  if (r->cls > OC_UINT64 || r->im || r->sp) return r;
  s = oc_sp_from_dense(r);
  oc_unref(r);
  return s;
}

static OV *nm_sp_fallback(int op, OV *a, OV *b, int make_sparse) {
  OV *fa = oc_sp_full(a), *fb = oc_sp_full(b), *r = oc_binary(op, fa, fb);
  oc_unref(fa);
  oc_unref(fb);
  return make_sparse ? nm_sparsify_unref(r) : r;
}

static int nm_flip_cmp(int op) {
  switch (op) {
  case OC_OP_LT: return OC_OP_GT;
  case OC_OP_GT: return OC_OP_LT;
  case OC_OP_LE: return OC_OP_GE;
  case OC_OP_GE: return OC_OP_LE;
  }
  return op;
}

static nm_f2 nm_cmpfn(int op) {
  switch (op) {
  case OC_OP_LT: return nm_lt;
  case OC_OP_LE: return nm_le;
  case OC_OP_GT: return nm_gt;
  case OC_OP_GE: return nm_ge;
  case OC_OP_EQ: return nm_eq;
  case OC_OP_NE: return nm_ne;
  case OC_OP_AND: return nm_and;
  case OC_OP_OR: return nm_or;
  }
  return NULL;
}

static int nm_is_cmp(int op) { return op >= OC_OP_LT && op <= OC_OP_OR; }

/* sparse matrix S op scalar s (S on the left). Returns NULL when no sparse-preserving rule applies. */
static OV *nm_sp_scalar_op(int op, const OV *S, double s) {
  double (*f)(double) = NULL;
  int cls = OC_DOUBLE;
  nm_sc_s = s;
  switch (op) {
  case OC_OP_EMUL:
    if (!isfinite(s)) return NULL;
    f = nm_sc_mul;
    break;
  case OC_OP_EDIV:
    if (s == 0 || !isfinite(s)) return NULL;
    f = nm_sc_div;
    break;
  case OC_OP_EPOW:
    if (!(s > 0) || !isfinite(s)) return NULL;
    f = nm_sc_pow;
    break;
  case OC_OP_LT: if (0 < s) return NULL; f = nm_sc_lt; cls = OC_LOGICAL; break;
  case OC_OP_LE: if (0 <= s) return NULL; f = nm_sc_le; cls = OC_LOGICAL; break;
  case OC_OP_GT: if (0 > s) return NULL; f = nm_sc_gt; cls = OC_LOGICAL; break;
  case OC_OP_GE: if (0 >= s) return NULL; f = nm_sc_ge; cls = OC_LOGICAL; break;
  case OC_OP_EQ: if (0 == s) return NULL; f = nm_sc_eq; cls = OC_LOGICAL; break;
  case OC_OP_NE: if (0 != s) return NULL; f = nm_sc_ne; cls = OC_LOGICAL; break;
  case OC_OP_AND: f = nm_sc_and; cls = OC_LOGICAL; break;
  default: return NULL;
  }
  return nm_sp_map(S, f, cls);
}

static OV *nm_sp_matpow(OV *a, double p) {
  OV *result = NULL, *base = oc_ref(a);
  long long e = (long long)p;
  if (a->r != a->c) oc_error("for x^y, only square matrix arguments are permitted and one argument must be scalar.  Use .^ for elementwise power.");
  if (e == 0) {
    oc_idx i, n = a->r;
    OSparse *s = nm_sp_alloc(n, n);
    for (i = 0; i < n; i++) {
      s->cp[i + 1] = i + 1;
      s->ri[i] = i;
      s->x[i] = 1;
    }
    s->nnz = n;
    oc_unref(base);
    return nm_sp_wrap(OC_DOUBLE, n, n, s);
  }
  while (e > 0) {
    if (e & 1) {
      if (!result) result = oc_ref(base);
      else {
        OV *t = nm_sp_matmul_ss(result, base);
        oc_unref(result);
        result = t;
      }
    }
    e >>= 1;
    if (e) {
      OV *t = nm_sp_matmul_ss(base, base);
      oc_unref(base);
      base = t;
    }
  }
  oc_unref(base);
  return result;
}

OV *oc_sp_binary(int op, OV *a, OV *b) {
  int sa = a->sp != NULL, sb = b->sp != NULL;
  oc_idx na = oc_numel(a), nb = oc_numel(b);
  int mk;
  if (a->cls > OC_UINT64 || b->cls > OC_UINT64 || a->im || b->im ||
      (!sa && a->cls > OC_CHAR && a->cls != OC_LOGICAL && a->cls != OC_DOUBLE && a->cls != OC_SINGLE) ||
      (!sb && b->cls > OC_CHAR && b->cls != OC_LOGICAL && b->cls != OC_DOUBLE && b->cls != OC_SINGLE))
    return nm_sp_fallback(op, a, b, 0);
  /* make_sparse rule for fallbacks */
  mk = (sa && sb) || ((op != OC_OP_ADD && op != OC_OP_SUB) && ((sa && na != 1) || (sb && nb != 1)));
  switch (op) {
  case OC_OP_MUL:
    if (na == 1 || nb == 1) op = OC_OP_EMUL;
    else {
      if (a->c != b->r) nm_nonconf(op, a, b);
      if (sa && sb) return nm_sp_matmul_ss(a, b);
      if (sa) return nm_sp_matmul_sd(a, b);
      return nm_sp_matmul_ds(a, b);
    }
    break;
  case OC_OP_DIV:
    if (nb == 1) op = OC_OP_EDIV;
    else {
      OV *At, *Bt, *X, *Y;
      if (a->c != b->c)
        oc_error_id("Octave:nonconformant-args", "operator /: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)",
                    (long long)a->r, (long long)a->c, (long long)b->r, (long long)b->c);
      if (!sb) {
        OV *fa = oc_sp_full(a);
        Y = oc_mrdivide(fa, b);
        oc_unref(fa);
        return Y;
      }
      At = oc_transpose(a, 0);
      Bt = oc_transpose(b, 0);
      X = nm_sp_mldivide(Bt, At);
      Y = oc_transpose(X, 0);
      oc_unref(At);
      oc_unref(Bt);
      oc_unref(X);
      return Y;
    }
    break;
  case OC_OP_LDIV:
    if (na == 1) op = OC_OP_ELDIV;
    else {
      if (sa) return nm_sp_mldivide(a, b);
      {
        OV *fb = oc_sp_full(b), *r = oc_mldivide(a, fb);
        oc_unref(fb);
        return r;
      }
    }
    break;
  case OC_OP_POW:
    if (na == 1 && nb == 1) op = OC_OP_EPOW;
    else if (sa && nb == 1 && nm_scalar_val(b) >= 0 && nm_scalar_val(b) == floor(nm_scalar_val(b))) return nm_sp_matpow(a, nm_scalar_val(b));
    else return nm_sp_fallback(op, a, b, 1);
    break;
  }
  /* elementwise */
  if (na == 1 && nb == 1) return nm_sp_fallback(op, a, b, sa && sb);
  if (nb == 1) { /* matrix op scalar */
    double s = nm_scalar_val(b);
    if (sa) {
      OV *r = nm_sp_scalar_op(op, a, s);
      if (r) return r;
    }
    return nm_sp_fallback(op, a, b, mk);
  }
  if (na == 1) { /* scalar op matrix */
    double s = nm_scalar_val(a);
    if (sb) {
      OV *r = NULL;
      if (op == OC_OP_EMUL) r = nm_sp_scalar_op(OC_OP_EMUL, b, s);
      else if (op == OC_OP_ELDIV) r = nm_sp_scalar_op(OC_OP_EDIV, b, s);
      else if (nm_is_cmp(op) && op != OC_OP_AND && op != OC_OP_OR) r = nm_sp_scalar_op(nm_flip_cmp(op), b, s);
      else if (op == OC_OP_AND) r = nm_sp_scalar_op(OC_OP_AND, b, s);
      if (r) return r;
    }
    return nm_sp_fallback(op, a, b, mk);
  }
  if (a->r != b->r || a->c != b->c) {
    /* broadcasting (row/column vectors) is delegated to the dense engine */
    return nm_sp_fallback(op, a, b, mk);
  }
  if (sa && sb) {
    nm_f2 f = NULL;
    int inter = 0, cls = OC_DOUBLE;
    switch (op) {
    case OC_OP_ADD: f = nm_add; break;
    case OC_OP_SUB: f = nm_sub; break;
    case OC_OP_EMUL: f = nm_mul; inter = 1; break;
    case OC_OP_AND: f = nm_and; inter = 1; cls = OC_LOGICAL; break;
    case OC_OP_OR: f = nm_or; cls = OC_LOGICAL; break;
    default:
      if (nm_is_cmp(op) && nm_cmpfn(op)(0, 0) == 0) {
        f = nm_cmpfn(op);
        cls = OC_LOGICAL;
      }
    }
    if (f) {
      int k, bad = 0;
      OSparse *x;
      /* NaN in a logical operation is an error (as in the dense path) */
      if (op == OC_OP_AND || op == OC_OP_OR)
        for (k = 0; k < 2 && !bad; k++) {
          x = (k ? b : a)->sp;
          oc_idx p;
          for (p = 0; p < x->nnz; p++)
            if (x->x[p] != x->x[p]) bad = 1;
        }
      if (bad) oc_error("logical: NaN can't be converted to logical value");
      return nm_sp_merge(a, b, f, inter, cls);
    }
    return nm_sp_fallback(op, a, b, 1);
  }
  if (op == OC_OP_EMUL) { /* sparse .* dense -> sparse with the sparse pattern */
    const OV *S = sa ? a : b, *D = sa ? b : a;
    OSparse *s = S->sp, *t = nm_sp_alloc(S->c, s->nnz);
    oc_idx j, p, k = 0;
    for (j = 0; j < S->c; j++) {
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
        double v = s->x[p] * D->re[s->ri[p] + j * S->r];
        if (v != 0) {
          t->ri[k] = s->ri[p];
          t->x[k++] = v;
        }
      }
      t->cp[j + 1] = k;
    }
    t->nnz = k;
    return nm_sp_wrap(OC_DOUBLE, S->r, S->c, t);
  }
  return nm_sp_fallback(op, a, b, mk);
}

OV *oc_sp_unary(int op, OV *a) {
  switch (op) {
  case OC_OP_TRANSPOSE:
  case OC_OP_CTRANSPOSE: return nm_sp_transpose_k(a);
  case OC_OP_UPLUS: return a->cls == OC_LOGICAL ? oc_sp_convert(a, OC_DOUBLE) : oc_ref(a);
  case OC_OP_NEG: return nm_sp_map(a, nm_neg, OC_DOUBLE);
  case OC_OP_NOT: {
    OV *f = oc_sp_full(a), *r = oc_unary(OC_OP_NOT, f);
    oc_unref(f);
    return nm_sparsify_unref(r);
  }
  }
  return oc_ref(a);
}

static double nm_one(double v) { return v != 0 ? 1.0 : 0.0; }
static double nm_id(double v) { return v; }

OV *oc_sp_convert(const OV *v, int cls) {
  if (cls == OC_DOUBLE) {
    OV *r = oc_sp_copy(v);
    r->cls = OC_DOUBLE;
    return r;
  }
  if (cls == OC_LOGICAL) {
    oc_idx p;
    for (p = 0; p < v->sp->nnz; p++)
      if (v->sp->x[p] != v->sp->x[p]) oc_error("logical: NaN can't be converted to logical value");
    return nm_sp_map(v, nm_one, OC_LOGICAL);
  }
  {
    OV *f = oc_sp_full(v), *r = oc_convert(f, cls);
    oc_unref(f);
    return r;
  }
}

int oc_sp_istrue(const OV *v) {
  oc_idx n = oc_numel(v);
  return n > 0 && v->sp->nnz == n;
}

int oc_sp_isequal(const OV *a, const OV *b) {
  OV *fa, *fb;
  int r;
  if (a->r != b->r || a->c != b->c) return 0;
  if (a->sp && b->sp) {
    OSparse *x = a->sp, *y = b->sp;
    oc_idx p;
    if (x->nnz != y->nnz) return 0;
    for (p = 0; p <= a->c; p++)
      if (x->cp[p] != y->cp[p]) return 0;
    for (p = 0; p < x->nnz; p++)
      if (x->ri[p] != y->ri[p] || x->x[p] != y->x[p]) return 0;
    return 1;
  }
  fa = oc_sp_full(a);
  fb = oc_sp_full(b);
  r = oc_isequal(fa, fb);
  oc_unref(fa);
  oc_unref(fb);
  return r;
}

/* ------------------------------------------------------------------ */
/* Indexing                                                            */
/* ------------------------------------------------------------------ */

typedef struct {
  oc_idx n, *v; /* 0-based indices (v == NULL for a colon) */
  int colon;
  oc_idx ir, ic; /* shape of the index value */
  int isl;       /* logical mask */
  oc_idx maxv;   /* largest index + 1 */
} NmIdx;

static void nm_idx_free(NmIdx *x) {
  free(x->v);
  x->v = NULL;
}

static void nm_posstr(char *buf, size_t bs, int pos, int npos, const char *val) {
  if (npos == 1) snprintf(buf, bs, "%s", val);
  else if (pos == 0) snprintf(buf, bs, "%s,_", val);
  else snprintf(buf, bs, "_,%s", val);
}

static OV *nm_idx_lastx;

static void nm_idx_bad(const char *name, int pos, int npos, double val) {
  char vs[64], ps[96];
  if (val == floor(val) && fabs(val) < 1e15) snprintf(vs, sizeof vs, "%lld", (long long)val);
  else snprintf(vs, sizeof vs, "%g", val);
  nm_posstr(ps, sizeof ps, pos, npos, vs);
  if (val < 0 || !name) oc_error_id("Octave:index-out-of-bounds", "index (%s): out of bound; value %s out of bound %s", ps, vs, "?");
  oc_error_id("Octave:bad-index", "%s(%s): subscripts must be either integers 1 to (2^63)-1 or logicals", name, ps);
}

static void nm_idx_oob(const char *name, int pos, int npos, oc_idx val, oc_idx ext, const OV *x) {
  char vs[64], ps[96];
  snprintf(vs, sizeof vs, "%lld", (long long)val);
  nm_posstr(ps, sizeof ps, pos, npos, vs);
  if (name)
    oc_error_id("Octave:index-out-of-bounds", "%s(%s): out of bound %lld (dimensions are %lldx%lld)", name, ps, (long long)ext,
                (long long)x->r, (long long)x->c);
  oc_error_id("Octave:index-out-of-bounds", "index (%s): out of bound; value %lld out of bound %lld", ps, (long long)val,
              (long long)ext);
}

/* extent < 0 disables the bound check (assignment may grow). */
static void nm_idx_parse(const OV *x, OV *ix, oc_idx extent, NmIdx *o, const char *name, int pos, int npos) {
  oc_idx i, n, k;
  OV *tmp = NULL;
  memset(o, 0, sizeof(*o));
  if (ix->sp) ix = tmp = oc_sp_full(ix);
  if (ix->magic == 1) {
    o->colon = 1;
    o->n = extent < 0 ? 0 : extent;
    o->ir = o->n;
    o->ic = 1;
    o->maxv = o->n;
    oc_unref(tmp);
    return;
  }
  if (ix->cls > OC_UINT64) oc_error("subscript indices must be either positive integers or logicals");
  n = oc_numel(ix);
  o->ir = ix->r;
  o->ic = ix->c;
  if (ix->cls == OC_LOGICAL) {
    oc_idx cnt = 0;
    o->isl = 1;
    if (extent >= 0 && n > extent) {
      for (i = extent; i < n; i++)
        if (ix->re[i] != 0) nm_idx_oob(name, pos, npos, i + 1, extent, x);
    }
    for (i = 0; i < n; i++)
      if (ix->re[i] != 0) cnt++;
    o->v = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(cnt ? cnt : 1));
    for (i = 0, k = 0; i < n; i++)
      if (ix->re[i] != 0) {
        o->v[k++] = i;
        o->maxv = i + 1;
      }
    o->n = cnt;
    if (ix->r == 1 && ix->c >= 1) {
      o->ir = 1;
      o->ic = cnt;
    } else {
      o->ir = cnt;
      o->ic = 1;
    }
    oc_unref(tmp);
    return;
  }
  o->v = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  o->n = n;
  for (i = 0; i < n; i++) {
    double d = ix->re[i];
    if (d != floor(d) || d < 1 || d != d) {
      oc_unref(tmp);
      free(o->v);
      o->v = NULL;
      nm_idx_bad(name, pos, npos, d);
    }
    if (extent >= 0 && d > (double)extent) {
      oc_unref(tmp);
      free(o->v);
      o->v = NULL;
      nm_idx_oob(name, pos, npos, (oc_idx)d, extent, x);
    }
    o->v[i] = (oc_idx)d - 1;
    if (o->v[i] + 1 > o->maxv) o->maxv = o->v[i] + 1;
  }
  oc_unref(tmp);
}

static oc_idx nm_idx_at(const NmIdx *x, oc_idx k) { return x->colon ? k : x->v[k]; }

/* position of row i in column j, or -1 */
static oc_idx nm_sp_find(const OSparse *s, oc_idx j, oc_idx i) {
  oc_idx lo = s->cp[j], hi = s->cp[j + 1] - 1;
  while (lo <= hi) {
    oc_idx mid = (lo + hi) >> 1;
    if (s->ri[mid] < i) lo = mid + 1;
    else if (s->ri[mid] > i) hi = mid - 1;
    else return mid;
  }
  return -1;
}

typedef struct {
  oc_idx k;
  double v;
} NmEnt;
static int nm_cmp_ent(const void *a, const void *b) {
  oc_idx x = ((const NmEnt *)a)->k, y = ((const NmEnt *)b)->k;
  return x < y ? -1 : x > y;
}

OV *oc_sp_index(OV *x, int n, OV **idx, const char *name) {
  OSparse *s = x->sp;
  oc_idx R = x->r, C = x->c;
  if (n == 0) return oc_ref(x);
  if (n == 1) {
    NmIdx I;
    oc_idx total = R * C, m, rr, cc, k = 0, cur;
    OSparse *t;
    OV *res;
    nm_idx_parse(x, idx[0], total, &I, name, 0, 1);
    if (I.colon) {
      rr = total;
      cc = 1;
    } else if (I.isl) {
      rr = I.ir;
      cc = I.ic;
      if (I.ir == 1 && R != 1 && C == 1) { rr = I.n; cc = 1; }
      if (I.ir > 1 || I.ic == 1) { rr = I.n; cc = 1; }
      if (R == 1 && C != 1) { rr = 1; cc = I.n; }
    } else {
      rr = I.ir;
      cc = I.ic;
      if ((I.ir == 1 || I.ic == 1) && (R == 1 || C == 1) && !(R == 1 && C == 1)) {
        if (R == 1) { rr = 1; cc = I.n; }
        else { rr = I.n; cc = 1; }
      }
    }
    if (I.colon) {
      /* x(:) */
      t = nm_sp_alloc(1, s->nnz);
      {
        oc_idx j, p;
        for (j = 0; j < C; j++)
          for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
            t->ri[k] = s->ri[p] + j * R;
            t->x[k++] = s->x[p];
          }
      }
      t->cp[1] = k;
      t->nnz = k;
      return nm_sp_wrap(x->cls, total, 1, t);
    }
    t = nm_sp_alloc(cc, I.n < 16 ? I.n : (s->nnz < I.n ? s->nnz : I.n));
    cur = 0;
    for (m = 0; m < I.n; m++) {
      oc_idx lin = I.v[m], i = lin % R, j = lin / R, pos = nm_sp_find(s, j, i), col = rr ? m / rr : 0;
      while (cur < col) t->cp[++cur] = k;
      if (pos >= 0) {
        nm_sp_reserve(t, k + 1);
        t->ri[k] = rr ? m % rr : 0;
        t->x[k++] = s->x[pos];
      }
    }
    while (cur < cc) t->cp[++cur] = k;
    t->nnz = k;
    res = nm_sp_wrap(x->cls, rr, cc, t);
    nm_idx_free(&I);
    return res;
  }
  {
    NmIdx I, J;
    OSparse *t;
    oc_idx jj, k = 0, p, *newrow = NULL, nI;
    int increasing = 1;
    int e;
    for (e = 2; e < n; e++)
      if (!(idx[e]->magic == 1) && !(oc_numel(idx[e]) == 1 && idx[e]->re && idx[e]->re[0] == 1))
        nm_idx_oob(name, e, n, idx[e]->re ? (oc_idx)idx[e]->re[0] : 0, 1, x);
    nm_idx_parse(x, idx[0], R, &I, name, 0, 2);
    nm_idx_parse(x, idx[1], C, &J, name, 1, 2);
    nI = I.n;
    t = nm_sp_alloc(J.n, s->nnz < 16 ? 16 : (I.colon ? s->nnz : 16));
    if (!I.colon) {
      oc_idx a;
      for (a = 1; a < nI; a++)
        if (I.v[a] <= I.v[a - 1]) increasing = 0;
      if (increasing) {
        newrow = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(R ? R : 1));
        for (a = 0; a < R; a++) newrow[a] = -1;
        for (a = 0; a < nI; a++) newrow[I.v[a]] = a;
      }
    }
    for (jj = 0; jj < J.n; jj++) {
      oc_idx j = nm_idx_at(&J, jj);
      if (I.colon) {
        nm_sp_reserve(t, k + s->cp[j + 1] - s->cp[j]);
        for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
          t->ri[k] = s->ri[p];
          t->x[k++] = s->x[p];
        }
      } else if (increasing) {
        for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
          oc_idx nr = newrow[s->ri[p]];
          if (nr >= 0) {
            nm_sp_reserve(t, k + 1);
            t->ri[k] = nr;
            t->x[k++] = s->x[p];
          }
        }
      } else {
        oc_idx a, k0 = k;
        for (a = 0; a < nI; a++) {
          oc_idx pos = nm_sp_find(s, j, I.v[a]);
          if (pos >= 0) {
            nm_sp_reserve(t, k + 1);
            t->ri[k] = a;
            t->x[k++] = s->x[pos];
          }
        }
        (void)k0;
      }
      t->cp[jj + 1] = k;
    }
    free(newrow);
    t->nnz = k;
    (void)nm_cmp_ent;
    {
      OV *res = nm_sp_wrap(x->cls, nI, J.n, t);
      nm_idx_free(&I);
      nm_idx_free(&J);
      return res;
    }
  }
}

/* ------------------------------------------------------------------ */
/* Indexed assignment                                                  */
/* ------------------------------------------------------------------ */

typedef struct {
  oc_idx key, ord;
  double v;
} NmAsg;
static int nm_cmp_asg(const void *a, const void *b) {
  const NmAsg *x = (const NmAsg *)a, *y = (const NmAsg *)b;
  if (x->key != y->key) return x->key < y->key ? -1 : 1;
  return x->ord < y->ord ? -1 : x->ord > y->ord;
}

void oc_sp_assign(OV **slot, int depth, const oc_sub *subs, OV *rhs) {
  OV *x = *slot, *rd, *res;
  OSparse *s = x->sp, *t;
  NmIdx I, J;
  oc_idx R = x->r, C = x->c, NR, NC, na, a, ii, jj, nI, nJ, rn;
  NmAsg *as;
  oc_idx *ui;
  double *uv;
  oc_idx nu, p, j, k, q;
  int n;
  if (depth != 1 || subs[0].kind != OC_SUB_PAREN) oc_error("invalid use of a N_-D array in indexed assignment");
  n = subs[0].n;
  if (rhs->cls > OC_UINT64 || rhs->im) oc_error("operator = undefined for 'sparse matrix' by '%s' operations", oc_class_name(rhs->cls));
  if (rhs->r == 0 && rhs->c == 0 && !rhs->sp && rhs->cls == OC_DOUBLE) { /* x(idx) = [] */
    OV *f = oc_sp_full(x), *d = oc_delete_elements(f, subs[0].n, subs[0].idx), *r2 = oc_sp_from_dense(d);
    oc_unref(f);
    oc_unref(d);
    oc_set(slot, r2);
    return;
  }
  rd = oc_sp_full(rhs);
  rn = oc_numel(rd);
  if (n != 1 && n != 2) oc_error("invalid use of a N_-D array in indexed assignment");
  if (n == 1) {
    nm_idx_parse(x, subs[0].idx[0], -1, &I, NULL, 0, 1);
    if (I.colon) {
      I.n = R * C;
      I.maxv = I.n;
    }
    if (rn != 1 && rn != I.n) {
      oc_unref(rd);
      oc_error("=: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)", (long long)1, (long long)I.n, (long long)rd->r, (long long)rd->c);
    }
    NR = R;
    NC = C;
    if (I.maxv > R * C) {
      if (R == 0 && C == 0) {
        NR = 1;
        NC = I.maxv;
      } else if (R == 1) NC = I.maxv;
      else if (C == 1) NR = I.maxv;
      else {
        oc_unref(rd);
        nm_idx_free(&I);
        oc_error_id("Octave:index-out-of-bounds", "Octave:index out of bound; value %lld out of bound %lld", (long long)I.maxv, (long long)(R * C));
      }
    }
    na = I.n;
    as = (NmAsg *)oc_malloc(sizeof(NmAsg) * (size_t)(na ? na : 1));
    for (a = 0; a < na; a++) {
      oc_idx lin = I.colon ? a : I.v[a];
      /* position in the (possibly resized) matrix */
      oc_idx i, jc;
      if (R == 0 && C == 0) { i = 0; jc = lin; }
      else if (R == 1) { i = 0; jc = lin; }
      else if (C == 1) { i = lin; jc = 0; }
      else { i = lin % R; jc = lin / R; }
      as[a].key = jc * NR + i;
      as[a].ord = a;
      as[a].v = rn == 1 ? rd->re[0] : rd->re[a];
    }
    nm_idx_free(&I);
  } else {
    oc_idx need0, need1;
    nm_idx_parse(x, subs[0].idx[0], -1, &I, NULL, 0, 2);
    nm_idx_parse(x, subs[0].idx[1], -1, &J, NULL, 1, 2);
    if (I.colon) {
      I.n = (R == 0 && rn != 1) ? rd->r : R;
      I.maxv = I.n;
    }
    if (J.colon) {
      J.n = (C == 0 && rn != 1) ? (I.n ? rn / I.n : rd->c) : C;
      if (C == 0 && rn != 1 && rd->r == I.n) J.n = rd->c;
      J.maxv = J.n;
    }
    nI = I.n;
    nJ = J.n;
    if (rn != 1 && !(rn == nI * nJ && (rd->r == nI || rd->r == 1 || rd->c == 1))) {
      oc_unref(rd);
      oc_error("=: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)", (long long)nI, (long long)nJ, (long long)rd->r, (long long)rd->c);
    }
    need0 = I.maxv > R ? I.maxv : R;
    need1 = J.maxv > C ? J.maxv : C;
    NR = need0;
    NC = need1;
    na = nI * nJ;
    as = (NmAsg *)oc_malloc(sizeof(NmAsg) * (size_t)(na ? na : 1));
    q = 0;
    for (jj = 0; jj < nJ; jj++)
      for (ii = 0; ii < nI; ii++) {
        oc_idx i = nm_idx_at(&I, ii), jc = nm_idx_at(&J, jj);
        as[q].key = jc * NR + i;
        as[q].ord = q;
        as[q].v = rn == 1 ? rd->re[0] : rd->re[q];
        q++;
      }
    nm_idx_free(&I);
    nm_idx_free(&J);
  }
  oc_unref(rd);
  qsort(as, (size_t)na, sizeof(NmAsg), nm_cmp_asg);
  /* unique, keep the last */
  ui = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(na ? na : 1));
  uv = (double *)oc_malloc(sizeof(double) * (size_t)(na ? na : 1));
  nu = 0;
  for (a = 0; a < na; a++) {
    if (nu && ui[nu - 1] == as[a].key) uv[nu - 1] = as[a].v;
    else {
      ui[nu] = as[a].key;
      uv[nu++] = as[a].v;
    }
  }
  free(as);
  /* merge old entries (key = col * NR + row) with the assigned ones */
  t = nm_sp_alloc(NC, s->nnz + nu);
  k = 0;
  p = 0;
  q = 0;
  {
    oc_idx cur = 0;
    for (j = 0; j < C; j++) {
      oc_idx pe = s->cp[j + 1];
      for (; p < pe; p++) {
        oc_idx key = j * NR + s->ri[p];
        while (q < nu && ui[q] < key) {
          if (uv[q] != 0) {
            oc_idx cc = ui[q] / NR;
            while (cur < cc) t->cp[++cur] = k;
            t->ri[k] = ui[q] % NR;
            t->x[k++] = uv[q];
          }
          q++;
        }
        if (q < nu && ui[q] == key) continue; /* overwritten */
        while (cur < j) t->cp[++cur] = k;
        t->ri[k] = s->ri[p];
        t->x[k++] = s->x[p];
      }
    }
    while (q < nu) {
      if (uv[q] != 0) {
        oc_idx cc = ui[q] / NR;
        while (cur < cc) t->cp[++cur] = k;
        t->ri[k] = ui[q] % NR;
        t->x[k++] = uv[q];
      }
      q++;
    }
    while (cur < NC) t->cp[++cur] = k;
  }
  t->nnz = k;
  free(ui);
  free(uv);
  res = nm_sp_wrap(x->cls == OC_LOGICAL && rhs->cls != OC_LOGICAL ? OC_DOUBLE : x->cls, NR, NC, t);
  oc_set(slot, res);
}

/* ------------------------------------------------------------------ */
/* Concatenation                                                       */
/* ------------------------------------------------------------------ */

OV *oc_sp_cat(int dim, int n, OV **v) {
  OV **sv = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
  int i, m = 0, alllog = 1;
  oc_idx R = 0, C = 0, j, p;
  OV *res;
  OSparse *t;
  for (i = 0; i < n; i++) {
    if (v[i]->cls > OC_UINT64 || v[i]->im) {
      int k;
      for (k = 0; k < m; k++) oc_unref(sv[k]);
      free(sv);
      oc_error("concatenation operator not implemented for 'sparse matrix' by '%s' operations", oc_class_name(v[i]->cls));
    }
    if (v[i]->r == 0 && v[i]->c == 0) continue; /* [] */
    sv[m++] = nm_sp_to_sparse(v[i]);
    if (v[i]->cls != OC_LOGICAL) alllog = 0;
  }
  if (m == 0) {
    free(sv);
    return nm_sp_empty(OC_DOUBLE, 0, 0, 1);
  }
  R = sv[0]->r;
  C = sv[0]->c;
  for (i = 1; i < m; i++) {
    if (dim == 2 && sv[i]->r != R) {
      oc_idx a = sv[i - 1]->r, b = sv[i - 1]->c, c2 = sv[i]->r, d = sv[i]->c;
      int k;
      for (k = 0; k < m; k++) oc_unref(sv[k]);
      free(sv);
      oc_error("horizontal dimensions mismatch (%lldx%lld vs %lldx%lld)", (long long)a, (long long)b, (long long)c2, (long long)d);
    }
    if (dim == 1 && sv[i]->c != C) {
      oc_idx a = i > 0 ? R : 0, b = C, c2 = sv[i]->r, d = sv[i]->c;
      int k;
      for (k = 0; k < m; k++) oc_unref(sv[k]);
      free(sv);
      oc_error("vertical dimensions mismatch (%lldx%lld vs %lldx%lld)", (long long)a, (long long)b, (long long)c2, (long long)d);
    }
    if (dim == 2) C += sv[i]->c;
    else R += sv[i]->r;
  }
  {
    oc_idx tot = 0;
    for (i = 0; i < m; i++) tot += sv[i]->sp->nnz;
    t = nm_sp_alloc(C, tot);
  }
  if (dim == 2) {
    oc_idx col = 0, k = 0;
    for (i = 0; i < m; i++) {
      OSparse *s = sv[i]->sp;
      for (j = 0; j < sv[i]->c; j++) {
        for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
          t->ri[k] = s->ri[p];
          t->x[k++] = s->x[p];
        }
        t->cp[++col] = k;
      }
    }
    t->nnz = k;
  } else {
    oc_idx k = 0;
    for (j = 0; j < C; j++) {
      oc_idx off = 0;
      for (i = 0; i < m; i++) {
        OSparse *s = sv[i]->sp;
        for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
          t->ri[k] = s->ri[p] + off;
          t->x[k++] = s->x[p];
        }
        off += sv[i]->r;
      }
      t->cp[j + 1] = k;
    }
    t->nnz = k;
  }
  for (i = 0; i < m; i++) oc_unref(sv[i]);
  free(sv);
  res = nm_sp_wrap(alllog ? OC_LOGICAL : OC_DOUBLE, R, C, t);
  return res;
}

/* ------------------------------------------------------------------ */
/* Display                                                             */
/* ------------------------------------------------------------------ */

void oc_sp_print(OV *v, const char *name, int disp_only) {
  OSparse *s = v->sp;
  oc_idx j, p, nz = s->nnz;
  double dnel = (double)v->r * (double)v->c;
  char pct[64] = "";
  if (dnel > 0) {
    double pc = (double)nz / dnel * 100.0;
    int prec = 2;
    if (pc == 100) prec = 3;
    else {
      if (pc > 99.9) prec = 4;
      else if (pc > 99) prec = 3;
      if (pc > 99.99) pc = 99.99;
    }
    snprintf(pct, sizeof pct, " [%.*g%%]", prec, pc);
  }
  if (!disp_only) {
    if (oc_numel(v) == 1) printf("%s = ", name);
    else printf("%s =\n\n", name);
  }
  printf("Compressed Column Sparse (rows = %lld, cols = %lld, nnz = %lld%s)\n\n", (long long)v->r, (long long)v->c, (long long)nz, pct);
  for (j = 0; j < v->c; j++)
    for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
      OV *e = v->cls == OC_LOGICAL ? oc_logical(s->x[p] != 0) : oc_scalar(s->x[p]);
      printf("  (%lld, %lld) -> ", (long long)(s->ri[p] + 1), (long long)(j + 1));
      oc_disp(e);
      oc_unref(e);
    }
  if (!disp_only && oc_numel(v) != 1) putchar('\n');
}

/* ------------------------------------------------------------------ */
/* Sparse builtins                                                     */
/* ------------------------------------------------------------------ */

static oc_idx nm_dimarg(const OV *v, const char *fn) {
  double d;
  if (v->cls > OC_UINT64 || oc_numel(v) != 1) oc_error("%s: dimensions M and N must be scalar integers", fn);
  d = v->re ? v->re[0] : nm_scalar_val(v);
  if (d != floor(d) || d < 0) oc_error("%s: dimensions M and N must be non-negative integers", fn);
  return (oc_idx)d;
}

static OV *nm_zeros_sp(oc_idx m, oc_idx n, oc_idx cap) { return nm_sp_wrap(OC_DOUBLE, m, n, nm_sp_alloc(n, cap)); }

OCS(sparse) {
  OC_BI_PROLOGUE;
  oc_nargchk("sparse", nin, 1, 6);
  if (nin == 1) {
    if (in[0]->sp) out[0] = oc_ref(in[0]);
    else out[0] = oc_sp_from_dense(in[0]);
    return;
  }
  if (nin == 2) {
    oc_idx m = nm_dimarg(in[0], "sparse"), n = nm_dimarg(in[1], "sparse");
    out[0] = nm_zeros_sp(m, n, 1);
    return;
  }
  {
    OV *I = in[0], *J = in[1], *V = in[2], *fi = NULL, *fj = NULL, *fv = NULL;
    oc_idx ni, nj, nv, n, k, m = -1, nc = -1, *ii, *jj;
    int mode = 0, cls;
    double vscal = 0;
    OSparse *s;
    int nargs = nin;
    if (nargs >= 4 && in[nargs - 1]->cls == OC_CHAR) {
      char *o = oc_to_cstr(in[nargs - 1]);
      if (!strcmp(o, "unique")) mode = 1;
      else if (!strcmp(o, "sum") || !strcmp(o, "summation")) mode = 0;
      else {
        free(o);
        oc_error("sparse: invalid option: %s", "?");
      }
      free(o);
      nargs--;
    }
    if (V->cls > OC_UINT64 || V->im || I->cls > OC_UINT64 || J->cls > OC_UINT64) oc_error("sparse: arguments must be real numeric");
    fi = oc_sp_full(I);
    fj = oc_sp_full(J);
    fv = oc_sp_full(V);
    ni = oc_numel(fi);
    nj = oc_numel(fj);
    nv = oc_numel(fv);
    n = ni > nj ? ni : nj;
    if (nv > n) n = nv;
    if ((ni != 1 && ni != n) || (nj != 1 && nj != n) || (nv != 1 && nv != n)) {
      oc_unref(fi); oc_unref(fj); oc_unref(fv);
      oc_error("sparse: dimension mismatch");
    }
    if (ni == 0 || nj == 0 || nv == 0) n = 0;
    if (nargs >= 5) {
      m = nm_dimarg(in[3], "sparse");
      nc = nm_dimarg(in[4], "sparse");
    }
    ii = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
    jj = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
    {
      oc_idx mx = 0, my = 0;
      for (k = 0; k < n; k++) {
        double a = fi->re[ni == 1 ? 0 : k], b = fj->re[nj == 1 ? 0 : k];
        if (a != floor(a) || a < 1 || a != a) {
          free(ii); free(jj); oc_unref(fi); oc_unref(fj); oc_unref(fv);
          nm_idx_bad(NULL, 0, 2, a);
        }
        if (b != floor(b) || b < 1 || b != b) {
          free(ii); free(jj); oc_unref(fi); oc_unref(fj); oc_unref(fv);
          nm_idx_bad(NULL, 1, 2, b);
        }
        ii[k] = (oc_idx)a - 1;
        jj[k] = (oc_idx)b - 1;
        if (ii[k] + 1 > mx) mx = ii[k] + 1;
        if (jj[k] + 1 > my) my = jj[k] + 1;
      }
      if (m < 0) {
        m = mx;
        nc = my;
      } else {
        if (mx > m) {
          free(ii); free(jj); oc_unref(fi); oc_unref(fj); oc_unref(fv);
          oc_error("sparse: row index %lld out of bound %lld", (long long)mx, (long long)m);
        }
        if (my > nc) {
          free(ii); free(jj); oc_unref(fi); oc_unref(fj); oc_unref(fv);
          oc_error("sparse: column index %lld out of bound %lld", (long long)my, (long long)nc);
        }
      }
    }
    cls = V->cls == OC_LOGICAL ? OC_LOGICAL : OC_DOUBLE;
    if (cls == OC_LOGICAL && mode == 0) mode = 2;
    if (nv == 1) vscal = fv->re[0];
    {
      double *vv = NULL;
      if (nv != 1) {
        vv = fv->re;
      }
      s = nm_sp_from_triplets(m, nc, n, ii, jj, vv, vscal, mode);
    }
    nm_sp_trim(s, nc);
    out[0] = nm_sp_wrap(cls, m, nc, s);
    free(ii);
    free(jj);
    oc_unref(fi);
    oc_unref(fj);
    oc_unref(fv);
  }
}

OCS(spalloc) {
  oc_idx m, n, nz = 1;
  OC_BI_PROLOGUE;
  oc_nargchk("spalloc", nin, 1, 3);
  m = nm_dimarg(in[0], "spalloc");
  n = nin >= 2 ? nm_dimarg(in[1], "spalloc") : m;
  if (nin >= 3) nz = nm_dimarg(in[2], "spalloc");
  out[0] = nm_zeros_sp(m, n, nz < 1 ? 1 : nz);
}

OCS(speye) {
  oc_idx m, n, i, d;
  OSparse *s;
  OC_BI_PROLOGUE;
  oc_nargchk("speye", nin, 1, 2);
  if (nin == 1 && oc_numel(in[0]) == 2) {
    m = (oc_idx)in[0]->re[0];
    n = (oc_idx)in[0]->re[1];
  } else {
    m = nm_dimarg(in[0], "speye");
    n = nin == 2 ? nm_dimarg(in[1], "speye") : m;
  }
  d = m < n ? m : n;
  s = nm_sp_alloc(n, d);
  for (i = 0; i < n; i++) {
    if (i < m) {
      s->ri[i] = i;
      s->x[i] = 1;
      s->cp[i + 1] = i + 1;
    } else s->cp[i + 1] = s->cp[i];
  }
  s->nnz = d;
  out[0] = nm_sp_wrap(OC_DOUBLE, m, n, s);
}

OCS(full) {
  OC_BI_PROLOGUE;
  oc_nargchk("full", nin, 1, 1);
  out[0] = in[0]->sp ? oc_sp_full(in[0]) : oc_ref(in[0]);
}

OCS(issparse) {
  OC_BI_PROLOGUE;
  oc_nargchk("issparse", nin, 1, 1);
  out[0] = oc_logical(in[0]->sp != NULL);
}

OCS(nzmax) {
  OC_BI_PROLOGUE;
  oc_nargchk("nzmax", nin, 1, 1);
  out[0] = oc_scalar(in[0]->sp ? (double)in[0]->sp->cap : (double)oc_numel(in[0]));
}

/* column-major (i, j, v) triplets of the nonzeros of any real matrix */
static void nm_triplets(const OV *x, oc_idx *cnt, oc_idx **ri, oc_idx **ci, double **vv) {
  oc_idx j, p, k = 0;
  if (x->sp) {
    OSparse *s = x->sp;
    *ri = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(s->nnz ? s->nnz : 1));
    *ci = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(s->nnz ? s->nnz : 1));
    *vv = (double *)oc_malloc(sizeof(double) * (size_t)(s->nnz ? s->nnz : 1));
    for (j = 0; j < x->c; j++)
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
        (*ri)[k] = s->ri[p];
        (*ci)[k] = j;
        (*vv)[k++] = s->x[p];
      }
  } else {
    oc_idx n = oc_numel(x), q, c = 0;
    for (q = 0; q < n; q++)
      if (x->re[q] != 0) c++;
    *ri = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(c ? c : 1));
    *ci = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(c ? c : 1));
    *vv = (double *)oc_malloc(sizeof(double) * (size_t)(c ? c : 1));
    for (q = 0; q < n; q++)
      if (x->re[q] != 0) {
        (*ri)[k] = q % x->r;
        (*ci)[k] = q / x->r;
        (*vv)[k++] = x->re[q];
      }
  }
  *cnt = k;
}

OCS(nonzeros) {
  oc_idx cnt, *ri, *ci, k;
  double *vv;
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("nonzeros", nin, 1, 1);
  nm_triplets(in[0], &cnt, &ri, &ci, &vv);
  o = oc_alloc(in[0]->cls == OC_LOGICAL || in[0]->cls == OC_DOUBLE || in[0]->cls == OC_SINGLE || oc_isint_cls(in[0]->cls) ? (oc_class)in[0]->cls : OC_DOUBLE, cnt, 1);
  for (k = 0; k < cnt; k++) o->re[k] = vv[k];
  free(ri); free(ci); free(vv);
  out[0] = o;
}

OCS(spones) {
  oc_idx cnt, *ri, *ci, k;
  double *vv;
  OSparse *s;
  OC_BI_PROLOGUE;
  oc_nargchk("spones", nin, 1, 1);
  nm_triplets(in[0], &cnt, &ri, &ci, &vv);
  s = nm_sp_alloc(in[0]->c, cnt);
  for (k = 0; k < cnt; k++) {
    s->ri[k] = ri[k];
    s->x[k] = 1;
    s->cp[ci[k] + 1]++;
  }
  for (k = 0; k < in[0]->c; k++) s->cp[k + 1] += s->cp[k];
  s->nnz = cnt;
  free(ri); free(ci); free(vv);
  out[0] = nm_sp_wrap(OC_DOUBLE, in[0]->r, in[0]->c, s);
}

OCS(spfun) {
  oc_idx cnt, *ri, *ci, k;
  double *vv;
  OV *v, *fv, *res, *args[1];
  OSparse *s;
  OC_BI_PROLOGUE;
  oc_nargchk("spfun", nin, 2, 2);
  nm_triplets(in[1], &cnt, &ri, &ci, &vv);
  v = oc_alloc(OC_DOUBLE, cnt, 1);
  for (k = 0; k < cnt; k++) v->re[k] = vv[k];
  args[0] = v;
  {
    OV *fo[1] = {NULL};
    if (in[0]->cls == OC_CHAR) {
      char *nm = oc_to_cstr(in[0]);
      fo[0] = oc_call_named(nm, 1, args);
      free(nm);
    } else {
      oc_call(in[0], 1, args, 1, fo);
    }
    fv = fo[0];
  }
  if (!fv || oc_numel(fv) != cnt) oc_error("spfun: function must return a value for each nonzero");
  {
    double *x = fv->re;
    OV *fd = oc_sp_full(fv);
    x = fd->re;
    s = nm_sp_from_triplets(in[1]->r, in[1]->c, cnt, ri, ci, x, 0, 0);
    nm_sp_trim(s, in[1]->c);
    res = nm_sp_wrap(OC_DOUBLE, in[1]->r, in[1]->c, s);
    oc_unref(fd);
  }
  oc_unref(fv);
  oc_unref(v);
  free(ri); free(ci); free(vv);
  out[0] = res;
}

/* ---- spdiags ---- */
static OV *nm_spdiags_build(const OV *Bv, const double *d, oc_idx nd, oc_idx m, oc_idx n) {
  OV *Bf = oc_sp_full(Bv);
  oc_idx rows = Bf->r, j, i, cnt = 0, k = 0;
  oc_idx *ii, *jj;
  double *vv;
  OSparse *s;
  for (j = 0; j < Bf->c * rows; j++)
    if (Bf->re[j] != 0) cnt++;
  ii = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(cnt ? cnt : 1));
  jj = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(cnt ? cnt : 1));
  vv = (double *)oc_malloc(sizeof(double) * (size_t)(cnt ? cnt : 1));
  for (i = 0; i < Bf->c; i++)
    for (j = 0; j < rows; j++) {
      double v = Bf->re[j + i * rows];
      double dk, off, jr, ir;
      if (v == 0) continue;
      dk = i < nd ? d[i] : 0;
      if (m >= n) {
        double t = dk < (double)(n - m) ? dk : (double)(n - m);
        off = t > 0 ? t : 0;
      } else off = dk;
      jr = (double)(j + 1) + off;
      ir = jr - dk;
      if (ir > 0 && ir <= (double)m && jr > 0 && jr <= (double)n) {
        ii[k] = (oc_idx)ir - 1;
        jj[k] = (oc_idx)jr - 1;
        vv[k++] = v;
      }
    }
  s = nm_sp_from_triplets(m, n, k, ii, jj, vv, 0, 0);
  nm_sp_trim(s, n);
  free(ii); free(jj); free(vv);
  oc_unref(Bf);
  return nm_sp_wrap(OC_DOUBLE, m, n, s);
}

static OV *nm_spdiags_extract(const OV *v, const double *d, oc_idx nd) {
  OV *vf = oc_sp_full(v), *B;
  oc_idx nr = vf->r, nc = vf->c, Brows = nr < nc ? nr : nc, k, t;
  B = oc_alloc(OC_DOUBLE, Brows, nd);
  for (k = 0; k < nd; k++) {
    double dn = d[k];
    oc_idx len, off, di = (oc_idx)dn;
    if (dn <= -(double)nr || dn > (double)nc) continue;
    if (di >= 0) len = nr < nc - di ? nr : nc - di;
    else len = nr + di < nc ? nr + di : nc;
    if (len < 0) len = 0;
    if (nr >= nc) off = di > 0 ? Brows - len : 0;
    else off = di < 0 ? Brows - len : 0;
    for (t = 0; t < len; t++) {
      oc_idx r = di >= 0 ? t : t - di, c = di >= 0 ? t + di : t;
      B->re[off + t + k * Brows] = vf->re[r + c * nr];
    }
  }
  oc_unref(vf);
  return B;
}

static int nm_cmp_dbl(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

OCS(spdiags) {
  OC_BI_PROLOGUE;
  oc_nargchk("spdiags", nin, 1, 4);
  if (nin <= 2) {
    OV *dv = NULL;
    double *d;
    oc_idx nd, k;
    if (nin == 1) {
      oc_idx cnt, *ri, *ci, u = 0;
      double *vv;
      nm_triplets(in[0], &cnt, &ri, &ci, &vv);
      d = (double *)oc_malloc(sizeof(double) * (size_t)(cnt ? cnt : 1));
      for (k = 0; k < cnt; k++) d[k] = (double)(ci[k] - ri[k]);
      qsort(d, (size_t)cnt, sizeof(double), nm_cmp_dbl);
      for (k = 0; k < cnt; k++)
        if (k == 0 || d[k] != d[k - 1]) d[u++] = d[k];
      nd = u;
      free(ri); free(ci); free(vv);
      dv = oc_alloc(OC_DOUBLE, nd, 1);
      memcpy(dv->re, d, sizeof(double) * (size_t)nd);
    } else {
      OV *df = oc_sp_full(in[1]);
      nd = oc_numel(df);
      d = (double *)oc_malloc(sizeof(double) * (size_t)(nd ? nd : 1));
      memcpy(d, df->re, sizeof(double) * (size_t)nd);
      dv = df;
    }
    out[0] = nm_spdiags_extract(in[0], d, nd);
    if (nout > 1) out[1] = dv;
    else oc_unref(dv);
    free(d);
    return;
  }
  if (nin == 3) {
    OV *A = in[2], *dfv = oc_sp_full(in[1]), *Bd, *X1, *X2, *t, *r;
    oc_idx nd = oc_numel(dfv);
    Bd = nm_spdiags_extract(A, dfv->re, nd);
    X1 = nm_spdiags_build(Bd, dfv->re, nd, A->r, A->c);
    X2 = nm_spdiags_build(in[0], dfv->re, nd, A->r, A->c);
    t = oc_binary(OC_OP_SUB, A, X1);
    r = oc_binary(OC_OP_ADD, t, X2);
    oc_unref(dfv); oc_unref(Bd); oc_unref(X1); oc_unref(X2); oc_unref(t);
    out[0] = r;
    return;
  }
  {
    OV *dfv = oc_sp_full(in[1]);
    oc_idx m = nm_dimarg(in[2], "spdiags"), n = nm_dimarg(in[3], "spdiags");
    out[0] = nm_spdiags_build(in[0], dfv->re, oc_numel(dfv), m, n);
    oc_unref(dfv);
  }
}

/* ------------------------------------------------------------------ */
/* Sparse-aware versions of ordinary builtins                          */
/* ------------------------------------------------------------------ */

typedef int (*nm_sph)(int nin, OV **in, int nout, OV **out);

static int nm_h_find(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  OSparse *s = x->sp;
  oc_idx cnt = s->nnz, limit = -1, outn, lo = 0, k, R, C, j, p, q;
  int last = 0, rowout;
  if (nin > 3) return 0;
  if (nin >= 2) {
    double l = oc_to_double(in[1], "find");
    if (!(l >= 1) || l != floor(l)) oc_error("find: N must be an integer greater than zero");
    limit = (oc_idx)l;
  }
  if (nin == 3) {
    if (oc_str_ieq(in[2], "last")) last = 1;
    else if (!oc_str_ieq(in[2], "first")) oc_error("find: DIRECTION must be \"first\" or \"last\"");
  }
  outn = cnt;
  if (limit >= 0 && outn > limit) {
    if (last) lo = cnt - limit;
    outn = limit;
  }
  rowout = (x->r == 1 && x->c != 1) || (x->r == 1 && x->c == 1);
  R = rowout ? 1 : outn;
  C = rowout ? outn : 1;
  if (x->r == 0 && x->c == 0) R = C = 0;
  {
    OV *a = oc_alloc(OC_DOUBLE, R, C), *b = NULL, *v = NULL;
    if (nout > 1) b = oc_alloc(OC_DOUBLE, R, C);
    if (nout > 2) v = oc_alloc((oc_class)x->cls, R, C);
    q = 0;
    k = 0;
    for (j = 0; j < x->c; j++)
      for (p = s->cp[j]; p < s->cp[j + 1]; p++, k++) {
        if (k < lo || k >= lo + outn) continue;
        if (nout <= 1) a->re[q] = (double)(s->ri[p] + j * x->r + 1);
        else {
          a->re[q] = (double)(s->ri[p] + 1);
          b->re[q] = (double)(j + 1);
          if (v) v->re[q] = s->x[p];
        }
        q++;
      }
    out[0] = a;
    if (b) out[1] = b;
    if (v) out[2] = v;
  }
  return 1;
}

static int nm_h_nnz(int nin, OV **in, int nout, OV **out) {
  (void)nout;
  if (nin != 1) return 0;
  out[0] = oc_scalar((double)in[0]->sp->nnz);
  return 1;
}

static int nm_h_sum(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  OSparse *s = x->sp, *t;
  int dim = 0;
  oc_idx j, p, k = 0;
  (void)nout;
  if (nin >= 2) {
    if (in[1]->cls == OC_CHAR) {
      if (nin > 2) return 0;
    } else {
      double d = oc_to_double(in[1], "sum");
      if (d != floor(d) || d < 1) oc_error("sum: invalid dimension DIM = %g", d);
      dim = (int)d;
    }
  }
  if (dim == 0) dim = x->r == 1 ? 2 : 1;
  if (dim == 1) {
    t = nm_sp_alloc(x->c, x->c);
    for (j = 0; j < x->c; j++) {
      double sum = 0;
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) sum += s->x[p];
      if (sum != 0) {
        t->ri[k] = 0;
        t->x[k++] = sum;
      }
      t->cp[j + 1] = k;
    }
    t->nnz = k;
    out[0] = nm_sp_wrap(OC_DOUBLE, 1, x->c, t);
  } else if (dim == 2) {
    double *acc = (double *)oc_calloc((size_t)(x->r ? x->r : 1), sizeof(double));
    oc_idx i, cnt = 0;
    for (j = 0; j < x->c; j++)
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) acc[s->ri[p]] += s->x[p];
    for (i = 0; i < x->r; i++)
      if (acc[i] != 0) cnt++;
    t = nm_sp_alloc(1, cnt);
    for (i = 0; i < x->r; i++)
      if (acc[i] != 0) {
        t->ri[k] = i;
        t->x[k++] = acc[i];
      }
    t->cp[1] = k;
    t->nnz = k;
    free(acc);
    out[0] = nm_sp_wrap(OC_DOUBLE, x->r, 1, t);
  } else {
    out[0] = nm_sp_map(x, nm_id, OC_DOUBLE);
  }
  return 1;
}

static double nm_fabs(double v) { return fabs(v); }
static double nm_fsign(double v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }
static double nm_isnan_(double v) { return v != v; }
static double nm_isinf_(double v) { return isinf(v) ? 1.0 : 0.0; }
static double nm_ffloor(double v) { return floor(v); }
static double nm_fceil(double v) { return ceil(v); }
static double nm_fround(double v) { return round(v); }
static double nm_ffix(double v) { return trunc(v); }
static double nm_fsqrt(double v) { return sqrt(v); }

static int nm_mapnamed(int nin, OV **in, OV **out, double (*f)(double), int cls) {
  if (nin != 1) return 0;
  out[0] = nm_sp_map(in[0], f, cls);
  return 1;
}
static int nm_h_abs(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_fabs, OC_DOUBLE); }
static int nm_h_sign(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_fsign, OC_DOUBLE); }
static int nm_h_floor(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_ffloor, OC_DOUBLE); }
static int nm_h_ceil(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_fceil, OC_DOUBLE); }
static int nm_h_round(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_fround, OC_DOUBLE); }
static int nm_h_fix(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_ffix, OC_DOUBLE); }
static int nm_h_real(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_id, OC_DOUBLE); }
static int nm_h_isnan(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_isnan_, OC_LOGICAL); }
static int nm_h_isinf(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_mapnamed(nin, in, out, nm_isinf_, OC_LOGICAL); }
static int nm_h_sqrt(int nin, OV **in, int nout, OV **out) {
  oc_idx p;
  (void)nout;
  if (nin != 1) return 0;
  for (p = 0; p < in[0]->sp->nnz; p++)
    if (in[0]->sp->x[p] < 0) return 0;
  return nm_mapnamed(nin, in, out, nm_fsqrt, OC_DOUBLE);
}
static int nm_h_double(int nin, OV **in, int nout, OV **out) {
  (void)nout;
  if (nin != 1) return 0;
  out[0] = oc_sp_convert(in[0], OC_DOUBLE);
  return 1;
}
static int nm_h_logical(int nin, OV **in, int nout, OV **out) {
  (void)nout;
  if (nin != 1) return 0;
  out[0] = oc_sp_convert(in[0], OC_LOGICAL);
  return 1;
}
static int nm_h_transpose(int nin, OV **in, int nout, OV **out) {
  (void)nout;
  if (nin != 1) return 0;
  out[0] = nm_sp_transpose_k(in[0]);
  return 1;
}
static int nm_h_uminus(int nin, OV **in, int nout, OV **out) { (void)nout; if (nin != 1) return 0; out[0] = oc_sp_unary(OC_OP_NEG, in[0]); return 1; }
static int nm_h_uplus(int nin, OV **in, int nout, OV **out) { (void)nout; if (nin != 1) return 0; out[0] = oc_sp_unary(OC_OP_UPLUS, in[0]); return 1; }
static int nm_h_not(int nin, OV **in, int nout, OV **out) { (void)nout; if (nin != 1) return 0; out[0] = oc_sp_unary(OC_OP_NOT, in[0]); return 1; }

static int nm_bin2(int op, int nin, OV **in, OV **out) {
  if (nin != 2) return 0;
  out[0] = oc_binary(op, in[0], in[1]);
  return 1;
}
#define NM_BINH(nm, op) static int nm(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_bin2(op, nin, in, out); }
NM_BINH(nm_h_plus, OC_OP_ADD)
NM_BINH(nm_h_minus, OC_OP_SUB)
NM_BINH(nm_h_times, OC_OP_EMUL)
NM_BINH(nm_h_mtimes, OC_OP_MUL)
NM_BINH(nm_h_rdivide, OC_OP_EDIV)
NM_BINH(nm_h_ldivide, OC_OP_ELDIV)
NM_BINH(nm_h_mrdivide, OC_OP_DIV)
NM_BINH(nm_h_mldivide, OC_OP_LDIV)
NM_BINH(nm_h_power, OC_OP_EPOW)
NM_BINH(nm_h_mpower, OC_OP_POW)
NM_BINH(nm_h_and, OC_OP_AND)
NM_BINH(nm_h_or, OC_OP_OR)
NM_BINH(nm_h_eq, OC_OP_EQ)
NM_BINH(nm_h_ne, OC_OP_NE)
NM_BINH(nm_h_lt, OC_OP_LT)
NM_BINH(nm_h_le, OC_OP_LE)
NM_BINH(nm_h_gt, OC_OP_GT)
NM_BINH(nm_h_ge, OC_OP_GE)

static int nm_h_isequal(int nin, OV **in, int nout, OV **out) {
  int i, ok = 1;
  (void)nout;
  if (nin < 2) return 0;
  for (i = 1; i < nin && ok; i++) ok = oc_isequal(in[0], in[i]);
  out[0] = oc_logical(ok);
  return 1;
}

static int nm_h_diag(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  OSparse *s = x->sp, *t;
  oc_idx kd = 0, j, p, k = 0;
  (void)nout;
  if (nin > 2) return 0;
  if (nin == 2) kd = (oc_idx)oc_to_double(in[1], "diag");
  if (x->r == 1 || x->c == 1) {
    /* vector -> matrix */
    oc_idx n = x->r == 1 ? x->c : x->r, N = n + (kd < 0 ? -kd : kd), *ii, *jj, cnt, *ri, *ci;
    double *vv;
    nm_triplets(x, &cnt, &ri, &ci, &vv);
    ii = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(cnt ? cnt : 1));
    jj = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(cnt ? cnt : 1));
    for (k = 0; k < cnt; k++) {
      oc_idx e = x->r == 1 ? ci[k] : ri[k];
      ii[k] = kd >= 0 ? e : e - kd;
      jj[k] = kd >= 0 ? e + kd : e;
    }
    t = nm_sp_from_triplets(N, N, cnt, ii, jj, vv, 0, 1);
    nm_sp_trim(t, N);
    free(ii); free(jj); free(ri); free(ci); free(vv);
    out[0] = nm_sp_wrap(x->cls, N, N, t);
    return 1;
  }
  {
    oc_idx len = kd >= 0 ? (x->r < x->c - kd ? x->r : x->c - kd) : (x->r + kd < x->c ? x->r + kd : x->c);
    if (len < 0) len = 0;
    t = nm_sp_alloc(1, len < 16 ? 16 : s->nnz);
    for (j = 0; j < len; j++) {
      oc_idx r = kd >= 0 ? j : j - kd, c = kd >= 0 ? j + kd : j;
      oc_idx pos = nm_sp_find(s, c, r);
      if (pos >= 0 && s->x[pos] != 0) {
        nm_sp_reserve(t, k + 1);
        t->ri[k] = j;
        t->x[k++] = s->x[pos];
      }
    }
    (void)p;
    t->cp[1] = k;
    t->nnz = k;
    out[0] = nm_sp_wrap(x->cls, len, 1, t);
  }
  return 1;
}

static int nm_trifilter(int nin, OV **in, OV **out, int upper) {
  OV *x = in[0];
  OSparse *s = x->sp, *t;
  oc_idx kd = 0, j, p, k = 0;
  if (nin > 2) return 0;
  if (nin == 2) {
    if (in[1]->cls == OC_CHAR) return 0;
    kd = (oc_idx)oc_to_double(in[1], "triu");
  }
  t = nm_sp_alloc(x->c, s->nnz);
  for (j = 0; j < x->c; j++) {
    for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
      oc_idx i = s->ri[p];
      int keep = upper ? (j - i >= kd) : (j - i <= kd);
      if (keep) {
        t->ri[k] = i;
        t->x[k++] = s->x[p];
      }
    }
    t->cp[j + 1] = k;
  }
  t->nnz = k;
  out[0] = nm_sp_wrap(x->cls, x->r, x->c, t);
  return 1;
}
static int nm_h_triu(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_trifilter(nin, in, out, 1); }
static int nm_h_tril(int nin, OV **in, int nout, OV **out) { (void)nout; return nm_trifilter(nin, in, out, 0); }

static int nm_h_trace(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  oc_idx i, n = x->r < x->c ? x->r : x->c;
  double t = 0;
  (void)nout;
  if (nin != 1) return 0;
  if (x->r != x->c) oc_error("trace: only valid on square matrix");
  for (i = 0; i < n; i++) {
    oc_idx pos = nm_sp_find(x->sp, i, i);
    if (pos >= 0) t += x->sp->x[pos];
  }
  { OV *sc = oc_scalar(t); out[0] = oc_sp_from_dense(sc); oc_unref(sc); }
  return 1;
}

static int nm_h_norm(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  OSparse *s = x->sp;
  oc_idx j, p;
  int kind = -1; /* 0 = 1-norm, 1 = inf, 2 = fro */
  double res = 0;
  (void)nout;
  if (nin != 2) return 0;
  if (in[1]->cls == OC_CHAR) {
    if (oc_str_ieq(in[1], "fro")) kind = 2;
    else if (oc_str_ieq(in[1], "inf")) kind = 1;
  } else if (oc_numel(in[1]) == 1) {
    double pv = in[1]->re[0];
    if (pv == 1) kind = 0;
    else if (isinf(pv) && pv > 0) kind = 1;
  }
  if (kind < 0 || x->r == 1 || x->c == 1) return 0;
  if (kind == 0) {
    for (j = 0; j < x->c; j++) {
      double c = 0;
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) c += fabs(s->x[p]);
      if (c > res || c != c) res = c;
    }
  } else if (kind == 1) {
    double *acc = (double *)oc_calloc((size_t)(x->r ? x->r : 1), sizeof(double));
    oc_idx i;
    for (p = 0; p < s->nnz; p++) acc[s->ri[p]] += fabs(s->x[p]);
    for (i = 0; i < x->r; i++)
      if (acc[i] > res || acc[i] != acc[i]) res = acc[i];
    free(acc);
  } else {
    double sc = 0;
    for (p = 0; p < s->nnz; p++) sc += s->x[p] * s->x[p];
    res = sqrt(sc);
  }
  out[0] = oc_scalar(res);
  return 1;
}

static int nm_h_reshape(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  oc_idx nr = -1, nc = -1, total = x->r * x->c, k, j, p, cur = 0, cnt = 0;
  OSparse *s = x->sp, *t;
  (void)nout;
  if (nin == 2 && oc_numel(in[1]) == 2) {
    nr = (oc_idx)in[1]->re[0];
    nc = (oc_idx)in[1]->re[1];
  } else if (nin == 3) {
    int unknown = 0;
    if (oc_numel(in[1]) == 0) unknown = 1;
    else nr = (oc_idx)in[1]->re[0];
    if (oc_numel(in[2]) == 0) unknown += 2;
    else nc = (oc_idx)in[2]->re[0];
    if (unknown == 1 && nc > 0) nr = total / nc;
    else if (unknown == 2 && nr > 0) nc = total / nr;
    else if (unknown) return 0;
  } else return 0;
  if (nr < 0 || nc < 0 || nr * nc != total)
    oc_error("reshape: can't reshape %lldx%lld array to %lldx%lld array", (long long)x->r, (long long)x->c, (long long)nr, (long long)nc);
  t = nm_sp_alloc(nc, s->nnz);
  for (j = 0; j < x->c; j++)
    for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
      oc_idx lin = s->ri[p] + j * x->r, col = nr ? lin / nr : 0;
      while (cur < col) t->cp[++cur] = cnt;
      t->ri[cnt] = lin % nr;
      t->x[cnt++] = s->x[p];
    }
  (void)k;
  while (cur < nc) t->cp[++cur] = cnt;
  t->nnz = cnt;
  out[0] = nm_sp_wrap(x->cls, nr, nc, t);
  return 1;
}

static int nm_h_disp(int nin, OV **in, int nout, OV **out) {
  (void)out;
  if (nin != 1 || nout > 0 || !in[0]->sp) return 0;
  oc_sp_print(in[0], NULL, 1);
  return 1;
}

static int nm_h_numel(int nin, OV **in, int nout, OV **out) {
  (void)nout;
  if (nin != 1) return 0;
  out[0] = oc_scalar((double)in[0]->r * (double)in[0]->c);
  return 1;
}

static const struct {
  const char *name;
  nm_sph fn;
} nm_sp_table[] = {
    {"find", nm_h_find}, {"nnz", nm_h_nnz}, {"sum", nm_h_sum}, {"abs", nm_h_abs}, {"sign", nm_h_sign},
    {"floor", nm_h_floor}, {"ceil", nm_h_ceil}, {"round", nm_h_round}, {"fix", nm_h_fix}, {"real", nm_h_real},
    {"conj", nm_h_real}, {"isnan", nm_h_isnan}, {"isinf", nm_h_isinf}, {"sqrt", nm_h_sqrt}, {"double", nm_h_double},
    {"logical", nm_h_logical}, {"transpose", nm_h_transpose}, {"ctranspose", nm_h_transpose}, {"uminus", nm_h_uminus},
    {"uplus", nm_h_uplus}, {"not", nm_h_not}, {"plus", nm_h_plus}, {"minus", nm_h_minus}, {"times", nm_h_times},
    {"mtimes", nm_h_mtimes}, {"rdivide", nm_h_rdivide}, {"ldivide", nm_h_ldivide}, {"mrdivide", nm_h_mrdivide},
    {"mldivide", nm_h_mldivide}, {"power", nm_h_power}, {"mpower", nm_h_mpower}, {"and", nm_h_and}, {"or", nm_h_or},
    {"eq", nm_h_eq}, {"ne", nm_h_ne}, {"lt", nm_h_lt}, {"le", nm_h_le}, {"gt", nm_h_gt}, {"ge", nm_h_ge},
    {"isequal", nm_h_isequal}, {"diag", nm_h_diag}, {"triu", nm_h_triu}, {"tril", nm_h_tril}, {"trace", nm_h_trace},
    {"norm", nm_h_norm}, {"reshape", nm_h_reshape}, {"numel", nm_h_numel}, {"disp", nm_h_disp}, {NULL, NULL}};

/* builtins that only look at the class or the size are safe on a sparse operand */
static const char *const nm_sp_passthrough[] = {
    "size", "length", "ndims", "rows", "columns", "isempty", "isscalar", "isvector", "isrow", "iscolumn", "ismatrix",
    "issquare", "isnumeric", "isfloat", "isreal", "iscomplex", "islogical", "isbool", "ischar", "iscell", "isstruct",
    "iscellstr", "is_function_handle", "isa", "class", "isfield", NULL};

static const char *const nm_binary_names = " plus minus times mtimes rdivide ldivide mrdivide mldivide power mpower and or eq ne lt le gt ge isequal ";

static const char *const nm_sp_keep[] = {"any", "all", "max", "min", "cumsum", "cumprod", "prod", "mean", "kron", "repmat", "fliplr", "flipud", "flip", "circshift", "sort", "cummax", "cummin", "sin", "tan", "sinh", "tanh", "asin", "atan", "asinh", "atanh", "expm1", "log1p", "rot90", "permute", "squeeze", "imag", NULL};

void oc_sp_call(const char *name, oc_fn impl, OV *const *caps, int nin, OV **in, int nout, OV **out) {
  int i, k;
  OV **cv;
  for (i = 0; nm_sp_passthrough[i]; i++)
    if (!strcmp(nm_sp_passthrough[i], name)) {
      impl(caps, nin, in, nout, out);
      return;
    }
  for (i = 0; nm_sp_table[i].name; i++)
    if (!strcmp(nm_sp_table[i].name, name)) {
      if ((in[0]->sp || strstr(nm_binary_names, nm_sp_table[i].name) != NULL) && nm_sp_table[i].fn(nin, in, nout, out)) return;
      break;
    }
  /* generic: densify and run the ordinary implementation (results of these stay sparse in Octave) */
  cv = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nin ? nin : 1));
  for (k = 0; k < nin; k++) cv[k] = in[k] && in[k]->sp ? oc_sp_full(in[k]) : in[k];
  impl(caps, nin, cv, nout, out);
  for (k = 0; k < nin; k++)
    if (cv[k] != in[k]) oc_unref(cv[k]);
  if (in[0]->sp)
    for (i = 0; nm_sp_keep[i]; i++)
      if (!strcmp(nm_sp_keep[i], name)) {
        if (out[0] && !out[0]->sp && out[0]->cls <= OC_UINT64 && !out[0]->im && out[0]->cls != OC_CHAR && oc_ndims(out[0]) == 2) out[0] = nm_sparsify_unref(out[0]);
        break;
      }
  free(cv);
}

