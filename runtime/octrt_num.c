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

/* Nested dissection of the graph of A + A' (George): split a part at the middle level of a
 * breadth-first level structure from a pseudo-peripheral node, order both halves first and the
 * separator last, recursively. Fill for 2-D/3-D grid problems is far below a banded ordering. */
typedef struct {
  const oc_idx *ap, *ai;
  oc_idx *lab, *lvl, *queue, *perm, nout;
  oc_idx next_label;
} NmND;

static oc_idx nm_nd_bfs(NmND *g, oc_idx s, oc_idx label, oc_idx *last) {
  oc_idx qh = 0, qt = 0, q, maxl = -1;
  g->queue[qt++] = s;
  g->lvl[s] = 0;
  g->lab[s] = -label - 2; /* visited mark for this sweep */
  *last = s;
  while (qh < qt) {
    oc_idx u = g->queue[qh++];
    if (g->lvl[u] > maxl) {
      maxl = g->lvl[u];
      *last = u;
    }
    for (q = g->ap[u]; q < g->ap[u + 1]; q++) {
      oc_idx w = g->ai[q];
      if (g->lab[w] == label) {
        g->lab[w] = -label - 2;
        g->lvl[w] = g->lvl[u] + 1;
        g->queue[qt++] = w;
      }
    }
  }
  for (q = 0; q < qt; q++) g->lab[g->queue[q]] = label;
  return qt;
}

static void nm_nd_part(NmND *g, oc_idx *S, oc_idx ns, oc_idx label) {
  oc_idx i, s, last, nreach, maxl, m, cnt, na = 0, nb = 0, nsep = 0, *A, *B, *Sep, *hist;
  if (ns <= 64) {
    for (i = 0; i < ns; i++) g->perm[g->nout++] = S[i];
    return;
  }
  s = S[0];
  nm_nd_bfs(g, s, label, &last);
  s = last;
  nreach = nm_nd_bfs(g, s, label, &last);
  if (nreach < ns) {
    /* disconnected: the component reached from s, then the rest */
    oc_idx la = g->next_label++, lb = g->next_label++, *C = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)ns);
    for (i = 0; i < nreach; i++) C[na++] = g->queue[i];
    for (i = 0; i < na; i++) g->lab[C[i]] = la;
    nb = na;
    for (i = 0; i < ns; i++)
      if (g->lab[S[i]] == label) {
        C[nb++] = S[i];
        g->lab[S[i]] = lb;
      }
    nm_nd_part(g, C, na, la);
    nm_nd_part(g, C + na, nb - na, lb);
    free(C);
    return;
  }
  maxl = g->lvl[last];
  if (maxl < 2) {
    for (i = 0; i < ns; i++) g->perm[g->nout++] = S[i];
    return;
  }
  hist = (oc_idx *)oc_calloc((size_t)maxl + 1, sizeof(oc_idx));
  for (i = 0; i < ns; i++) hist[g->lvl[S[i]]]++;
  {
    /* the smallest level whose split leaves between 35% and 65% of the part on one side */
    oc_idx best = -1, l;
    double lo = 0.35 * (double)ns, hi = 0.65 * (double)ns;
    for (l = 1, cnt = hist[0]; l < maxl; l++) {
      if ((double)cnt >= lo && (double)(cnt + hist[l]) <= hi + hist[l] && (double)cnt <= hi)
        if (best < 0 || hist[l] < hist[best]) best = l;
      cnt += hist[l];
    }
    if (best < 0) {
      for (m = 0, cnt = 0; m < maxl; m++) {
        cnt += hist[m];
        if (2 * cnt >= ns) break;
      }
      best = m;
    }
    m = best;
  }
  if (m == 0) m = 1;
  if (m >= maxl) m = maxl - 1;
  free(hist);
  A = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)ns);
  B = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)ns);
  Sep = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)ns);
  for (i = 0; i < ns; i++) {
    oc_idx u = S[i], l = g->lvl[u];
    if (l < m) A[na++] = u;
    else if (l > m) B[nb++] = u;
    else {
      /* a level-m node without neighbours beyond the separator joins side A */
      oc_idx q;
      int touches = 0;
      for (q = g->ap[u]; q < g->ap[u + 1]; q++) {
        oc_idx w = g->ai[q];
        if (g->lab[w] == label && g->lvl[w] == m + 1) {
          touches = 1;
          break;
        }
      }
      if (touches) Sep[nsep++] = u;
      else A[na++] = u;
    }
  }
  {
    oc_idx la = g->next_label++, lb = g->next_label++, ls = g->next_label++;
    for (i = 0; i < na; i++) g->lab[A[i]] = la;
    for (i = 0; i < nb; i++) g->lab[B[i]] = lb;
    for (i = 0; i < nsep; i++) g->lab[Sep[i]] = ls;
    nm_nd_part(g, A, na, la);
    nm_nd_part(g, B, nb, lb);
    for (i = 0; i < nsep; i++) g->perm[g->nout++] = Sep[i];
  }
  free(A);
  free(B);
  free(Sep);
}

/* perm[new] = old */
static void nm_nested_dissection(oc_idx n, const oc_idx *Ap, const oc_idx *Ai, oc_idx *perm) {
  oc_idx *deg = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx)), *ap, *ai, *fill, *S, i, j, p;
  NmND g;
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
  g.ap = ap;
  g.ai = ai;
  g.lab = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx));
  g.lvl = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  g.queue = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  g.perm = perm;
  g.nout = 0;
  g.next_label = 1;
  S = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  for (i = 0; i < n; i++) S[i] = i; /* all labelled 0 */
  nm_nd_part(&g, S, n, 0);
  free(S); free(g.lab); free(g.lvl); free(g.queue); free(ap); free(ai); free(fill); free(deg);
}

/* ------------------------------------------------------------------ */
/* Sparse Cholesky (up-looking, elimination tree), tried first for     */
/* symmetric matrices with a positive diagonal, as Octave's mldivide   */
/* does; any non-positive pivot falls back to LU.                      */
/* ------------------------------------------------------------------ */

/* transpose (CSC) with sorted row indices in each column */
static void nm_csc_transpose(oc_idx n, const oc_idx *Ap, const oc_idx *Ai, const double *Ax, oc_idx *Tp, oc_idx *Ti,
                             double *Tx) {
  oc_idx *w = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx)), j, p;
  for (p = 0; p < Ap[n]; p++) w[Ai[p]]++;
  Tp[0] = 0;
  for (j = 0; j < n; j++) Tp[j + 1] = Tp[j] + w[j];
  for (j = 0; j < n; j++) w[j] = Tp[j];
  for (j = 0; j < n; j++)
    for (p = Ap[j]; p < Ap[j + 1]; p++) {
      oc_idx q = w[Ai[p]]++;
      Ti[q] = j;
      Tx[q] = Ax[p];
    }
  free(w);
}

/* 1 when A equals A' exactly and every diagonal entry is positive */
static int nm_sp_sympd_candidate(oc_idx n, const oc_idx *Ap, const oc_idx *Ai, const double *Ax) {
  oc_idx nz = Ap[n], j, p;
  oc_idx *Tp, *Ti, *Sp, *Si;
  double *Tx, *Sx;
  int ok = 1;
  for (j = 0; j < n && ok; j++) {
    double d = 0;
    for (p = Ap[j]; p < Ap[j + 1]; p++)
      if (Ai[p] == j) d += Ax[p];
    if (!(d > 0)) ok = 0;
  }
  if (!ok) return 0;
  Tp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  Sp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  Ti = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nz ? nz : 1));
  Si = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nz ? nz : 1));
  Tx = (double *)oc_malloc(sizeof(double) * (size_t)(nz ? nz : 1));
  Sx = (double *)oc_malloc(sizeof(double) * (size_t)(nz ? nz : 1));
  nm_csc_transpose(n, Ap, Ai, Ax, Tp, Ti, Tx); /* T = A' (sorted) */
  nm_csc_transpose(n, Tp, Ti, Tx, Sp, Si, Sx); /* S = A (sorted) */
  for (j = 0; j <= n && ok; j++)
    if (Sp[j] != Tp[j]) ok = 0;
  for (p = 0; p < nz && ok; p++)
    if (Si[p] != Ti[p] || Sx[p] != Tx[p]) ok = 0;
  free(Tp); free(Ti); free(Tx); free(Sp); free(Si); free(Sx);
  return ok;
}

typedef struct {
  oc_idx n, nsn;   /* order, number of supernodes */
  oc_idx *q;       /* q[new] = old: elimination-tree postorder of the input */
  oc_idx *sf;      /* supernode s holds columns sf[s] .. sf[s+1]-1 */
  oc_idx *rp, *ri; /* rows of supernode s: ri[rp[s] .. rp[s+1]), its own columns first, then ascending */
  oc_idx *xp;      /* dense column-major block (rows x columns) of s starts at Lx + xp[s] */
  double *Lx;
} NmChol;

static void nm_chol_free(NmChol *f) {
  free(f->q); free(f->sf); free(f->rp); free(f->ri); free(f->xp); free(f->Lx);
  memset(f, 0, sizeof(*f));
}

/* elimination tree of the upper part of the symmetric CSC matrix C */
static void nm_etree(oc_idx n, const oc_idx *Cp, const oc_idx *Ci, oc_idx *parent, oc_idx *anc) {
  oc_idx k, p;
  for (k = 0; k < n; k++) {
    parent[k] = -1;
    anc[k] = -1;
    for (p = Cp[k]; p < Cp[k + 1]; p++) {
      oc_idx i = Ci[p], inext;
      for (; i != -1 && i < k; i = inext) {
        inext = anc[i];
        anc[i] = k;
        if (inext == -1) parent[i] = k;
      }
    }
  }
}

/* pattern of row k of L (columns < k), using the upper part of column k of C; returns top, s[top..n) */
static oc_idx nm_ereach(const oc_idx *Cp, const oc_idx *Ci, oc_idx k, const oc_idx *parent, oc_idx *s, oc_idx *w,
                        oc_idx n) {
  oc_idx top = n, p, len, stamp = k + 1;
  w[k] = stamp;
  for (p = Cp[k]; p < Cp[k + 1]; p++) {
    oc_idx i = Ci[p];
    if (i > k) continue;
    for (len = 0; w[i] != stamp; i = parent[i]) {
      s[len++] = i;
      w[i] = stamp;
    }
    while (len > 0) s[--top] = s[--len];
  }
  return top;
}

/* Supernodal left-looking Cholesky of the symmetric matrix C (both triangles stored). Returns 1 on success;
 * 0 when a pivot is not positive (the caller then uses LU). */
static int nm_chol_factor(NmChol *f, oc_idx n, const oc_idx *Cp0, const oc_idx *Ci0, const double *Cx0) {
  oc_idx nz = Cp0[n], j, k, p, s, top, nsn, maxblk = 1;
  oc_idx *parent, *anc, *nextc, *stack, *qinv, *Cp, *Ci, *cnt, *st, *w, *snode, *rel, *lhead, *lnext, *lptr, *chead,
      *cnext;
  double *Cx, *U, *Lx;
  int ok = 1;
  memset(f, 0, sizeof(*f));
  f->n = n;
  parent = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  anc = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  nextc = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  stack = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  nm_etree(n, Cp0, Ci0, parent, anc);
  /* postorder the elimination tree, so every supernode's columns are contiguous */
  f->q = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  for (j = 0; j < n; j++) anc[j] = -1; /* anc = first child */
  for (j = n - 1; j >= 0; j--)
    if (parent[j] != -1) {
      nextc[j] = anc[parent[j]];
      anc[parent[j]] = j;
    }
  k = 0;
  for (j = 0; j < n; j++) {
    oc_idx tp = 0;
    if (parent[j] != -1) continue;
    stack[0] = j;
    while (tp >= 0) {
      oc_idx v = stack[tp], c = anc[v];
      if (c == -1) {
        tp--;
        f->q[k++] = v;
      } else {
        anc[v] = nextc[c];
        stack[++tp] = c;
      }
    }
  }
  qinv = nextc;
  for (j = 0; j < n; j++) qinv[f->q[j]] = j;
  Cp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  Ci = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nz ? nz : 1));
  Cx = (double *)oc_malloc(sizeof(double) * (size_t)(nz ? nz : 1));
  Cp[0] = 0;
  for (j = 0, k = 0; j < n; j++) {
    oc_idx oj = f->q[j];
    for (p = Cp0[oj]; p < Cp0[oj + 1]; p++) {
      Ci[k] = qinv[Ci0[p]];
      Cx[k++] = Cx0[p];
    }
    Cp[j + 1] = k;
  }
  for (j = 0; j < n; j++) anc[qinv[j]] = parent[j] == -1 ? -1 : qinv[parent[j]];
  memcpy(parent, anc, sizeof(oc_idx) * (size_t)n);
  free(anc);
  free(stack);
  /* column counts of L (row patterns via ereach) */
  st = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  w = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx));
  cnt = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  for (k = 0; k < n; k++) cnt[k] = 1;
  for (k = 0; k < n; k++) {
    top = nm_ereach(Cp, Ci, k, parent, st, w, n);
    for (; top < n; top++) cnt[st[top]]++;
  }
  /* fundamental supernodes: column j+1 continues j when it is j's parent and L(:,j) = {j} + L(:,j+1) */
  snode = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  f->sf = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
  nsn = 0;
  for (j = 0; j < n; j++) {
    if (!(j > 0 && parent[j - 1] == j && cnt[j - 1] == cnt[j] + 1)) f->sf[nsn++] = j;
    snode[j] = nsn - 1;
  }
  f->sf[nsn] = n;
  f->nsn = nsn;
  /* row structure of every supernode: own columns, then rows below from A and from the child supernodes */
  f->rp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
  f->xp = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
  f->rp[0] = 0;
  f->xp[0] = 0;
  for (s = 0; s < nsn; s++) {
    oc_idx nc = f->sf[s + 1] - f->sf[s], nr = cnt[f->sf[s]];
    f->rp[s + 1] = f->rp[s] + nr;
    f->xp[s + 1] = f->xp[s] + nr * nc;
    if (nr * nc > maxblk) maxblk = nr * nc;
  }
  f->ri = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(f->rp[nsn] ? f->rp[nsn] : 1));
  chead = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
  cnext = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
  for (s = 0; s < nsn; s++) chead[s] = -1;
  for (s = nsn - 1; s >= 0; s--) {
    oc_idx pa = parent[f->sf[s + 1] - 1];
    if (pa != -1) {
      cnext[s] = chead[snode[pa]];
      chead[snode[pa]] = s;
    }
  }
  memset(w, 0, sizeof(oc_idx) * (size_t)(n + 1));
  for (s = 0; s < nsn && ok; s++) {
    oc_idx fc = f->sf[s], lc = f->sf[s + 1] - 1, pos = f->rp[s], stamp = s + 1, c;
    for (j = fc; j <= lc; j++) {
      f->ri[pos++] = j;
      w[j] = stamp;
    }
    for (j = fc; j <= lc; j++)
      for (p = Cp[j]; p < Cp[j + 1]; p++) {
        oc_idx i = Ci[p];
        if (i > lc && w[i] != stamp && pos < f->rp[s + 1]) {
          w[i] = stamp;
          f->ri[pos++] = i;
        }
      }
    for (c = chead[s]; c != -1; c = cnext[c])
      for (p = f->rp[c] + (f->sf[c + 1] - f->sf[c]); p < f->rp[c + 1]; p++) {
        oc_idx i = f->ri[p];
        if (i > lc && w[i] != stamp && pos < f->rp[s + 1]) {
          w[i] = stamp;
          f->ri[pos++] = i;
        }
      }
    if (pos != f->rp[s + 1]) ok = 0; /* inconsistent structure: let LU handle it */
    else qsort(f->ri + f->rp[s] + (lc - fc + 1), (size_t)(pos - f->rp[s] - (lc - fc + 1)), sizeof(oc_idx), nm_cmp_idx);
  }
  free(chead); free(cnext); free(st); free(w); free(cnt);
  /* numeric factorization */
  Lx = NULL;
  U = NULL;
  rel = lhead = lnext = lptr = NULL;
  if (ok) {
    f->Lx = Lx = (double *)oc_malloc(sizeof(double) * (size_t)(f->xp[nsn] ? f->xp[nsn] : 1));
    U = (double *)oc_malloc(sizeof(double) * (size_t)maxblk);
    rel = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n + 1));
    lhead = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
    lnext = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
    lptr = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nsn + 1));
    for (s = 0; s < nsn; s++) lhead[s] = -1;
  }
  for (s = 0; s < nsn && ok; s++) {
    oc_idx fc = f->sf[s], lc = f->sf[s + 1] - 1, nc = lc - fc + 1, nr = f->rp[s + 1] - f->rp[s], d, i;
    const oc_idx *R = f->ri + f->rp[s];
    double *X = Lx + f->xp[s];
    for (i = 0; i < nr; i++) rel[R[i]] = i;
    memset(X, 0, sizeof(double) * (size_t)(nr * nc));
    for (j = fc; j <= lc; j++)
      for (p = Cp[j]; p < Cp[j + 1]; p++)
        if (Ci[p] >= j) X[rel[Ci[p]] + (j - fc) * nr] += Cx[p];
    /* updates from every supernode with a row among this one's columns */
    d = lhead[s];
    lhead[s] = -1;
    while (d != -1) {
      oc_idx dn = lnext[d], ncd = f->sf[d + 1] - f->sf[d], nrd = f->rp[d + 1] - f->rp[d], p0 = lptr[d], m, qn, c, r;
      const oc_idx *Rd = f->ri + f->rp[d];
      const double *Xd = Lx + f->xp[d];
      m = nrd - p0;
      for (qn = 0; p0 + qn < nrd && Rd[p0 + qn] <= lc; qn++) {}
      memset(U, 0, sizeof(double) * (size_t)(m * qn));
      for (k = 0; k < ncd; k++) {
        const double *colk = Xd + k * nrd + p0;
        for (c = 0; c < qn; c++) {
          double a = colk[c];
          double *Uc = U + c * m;
          if (a == 0) continue;
          for (r = c; r < m; r++) Uc[r] += colk[r] * a;
        }
      }
      for (c = 0; c < qn; c++) {
        double *Xc = X + (Rd[p0 + c] - fc) * nr;
        const double *Uc = U + c * m;
        for (r = c; r < m; r++) Xc[rel[Rd[p0 + r]]] -= Uc[r];
      }
      p0 += qn;
      if (p0 < nrd) {
        oc_idx t = snode[Rd[p0]];
        lptr[d] = p0;
        lnext[d] = lhead[t];
        lhead[t] = d;
      }
      d = dn;
    }
    /* dense Cholesky of the panel (diagonal block and the rows below it) */
    for (j = 0; j < nc && ok; j++) {
      double *colj = X + j * nr, dd;
      for (k = 0; k < j; k++) {
        const double *colk = X + k * nr;
        double a = colk[j];
        if (a == 0) continue;
        for (i = j; i < nr; i++) colj[i] -= colk[i] * a;
      }
      dd = colj[j];
      if (!(dd > 0)) {
        ok = 0;
        break;
      }
      dd = sqrt(dd);
      colj[j] = dd;
      for (i = j + 1; i < nr; i++) colj[i] /= dd;
    }
    if (ok && nr > nc) {
      oc_idx t = snode[R[nc]];
      lptr[s] = nc;
      lnext[s] = lhead[t];
      lhead[t] = s;
    }
  }
  free(parent); free(Cp); free(Ci); free(Cx); free(snode); free(U); free(rel); free(lhead); free(lnext); free(lptr);
  if (!ok) nm_chol_free(f);
  return ok;
}

/* b := C \ b using the factorization (work has n entries) */
static void nm_chol_solve(const NmChol *f, double *b, double *x) {
  oc_idx n = f->n, s, j, i;
  for (j = 0; j < n; j++) x[j] = b[f->q[j]];
  for (s = 0; s < f->nsn; s++) {
    oc_idx fc = f->sf[s], nc = f->sf[s + 1] - fc, nr = f->rp[s + 1] - f->rp[s];
    const oc_idx *R = f->ri + f->rp[s];
    const double *X = f->Lx + f->xp[s];
    for (j = 0; j < nc; j++) {
      const double *colj = X + j * nr;
      double xj = x[fc + j] / colj[j];
      x[fc + j] = xj;
      if (xj != 0)
        for (i = j + 1; i < nr; i++) x[R[i]] -= colj[i] * xj;
    }
  }
  for (s = f->nsn - 1; s >= 0; s--) {
    oc_idx fc = f->sf[s], nc = f->sf[s + 1] - fc, nr = f->rp[s + 1] - f->rp[s];
    const oc_idx *R = f->ri + f->rp[s];
    const double *X = f->Lx + f->xp[s];
    for (j = nc - 1; j >= 0; j--) {
      const double *colj = X + j * nr;
      double t = x[fc + j];
      for (i = j + 1; i < nr; i++) t -= colj[i] * x[R[i]];
      x[fc + j] = t / colj[j];
    }
  }
  for (j = 0; j < n; j++) b[f->q[j]] = x[j];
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
  int sympd, isdiag = 1;
  /* matrix-type dispatch as in Octave's sparse solver: diagonal, then tridiagonal Hermitian (dptsv) */
  for (j = 0; j < n && isdiag; j++)
    for (p = Ap[j]; p < Ap[j + 1]; p++)
      if (Ai[p] != j) {
        isdiag = 0;
        break;
      }
  if (isdiag) {
    double *dg = (double *)oc_calloc((size_t)(n ? n : 1), sizeof(double));
    for (j = 0; j < n; j++)
      for (p = Ap[j]; p < Ap[j + 1]; p++) dg[j] += Ax[p];
    for (j = 0; j < n; j++)
      if (dg[j] == 0) {
        free(dg);
        return NULL;
      }
    res = (double *)oc_malloc(sizeof(double) * (size_t)(n * m ? n * m : 1));
    for (k = 0; k < m; k++)
      for (j = 0; j < n; j++) res[j + k * n] = bv[j + k * n] / dg[j];
    free(dg);
    return res;
  }
  sympd = nm_sp_sympd_candidate(n, Ap, Ai, Ax);
  bw = nm_bandwidth(n, Ap, Ai, NULL);
  if (sympd && bw == 1) {
    /* LAPACK dpttrf/dpttrs: L D L' of a symmetric positive definite tridiagonal matrix */
    double *d = (double *)oc_calloc((size_t)n, sizeof(double)), *e = (double *)oc_calloc((size_t)n, sizeof(double));
    int pd = 1;
    for (j = 0; j < n; j++)
      for (p = Ap[j]; p < Ap[j + 1]; p++) {
        if (Ai[p] == j) d[j] += Ax[p];
        else if (Ai[p] == j + 1) e[j] += Ax[p];
      }
    for (j = 0; j + 1 < n && pd; j++) {
      double ei;
      if (!(d[j] > 0)) pd = 0;
      ei = e[j];
      e[j] = ei / d[j];
      d[j + 1] -= e[j] * ei;
    }
    if (pd && !(d[n - 1] > 0)) pd = 0;
    if (pd) {
      res = (double *)oc_malloc(sizeof(double) * (size_t)(n * m ? n * m : 1));
      for (k = 0; k < m; k++) {
        double *b = res + k * n;
        memcpy(b, bv + k * n, sizeof(double) * (size_t)n);
        for (j = 1; j < n; j++) b[j] -= b[j - 1] * e[j - 1];
        b[n - 1] /= d[n - 1];
        for (j = n - 2; j >= 0; j--) b[j] = b[j] / d[j] - b[j + 1] * e[j];
      }
      free(d); free(e);
      return res;
    }
    free(d); free(e);
  }
  if (bw > 64 && n > 512) {
    /* not narrow-banded: nested dissection keeps the fill of grid-like problems low */
    perm = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
    inv = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)n);
    nm_nested_dissection(n, Ap, Ai, perm);
    for (j = 0; j < n; j++) inv[perm[j]] = j;
    (void)bw2;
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
  if (sympd) {
    NmChol ch;
    if (nm_chol_factor(&ch, n, Ap, Ai, Ax)) {
      free(Pp); free(Pi); free(Px);
      res = (double *)oc_malloc(sizeof(double) * (size_t)(n * m ? n * m : 1));
      w1 = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
      w2 = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
      for (j = 0; j < m; j++) {
        if (perm)
          for (k = 0; k < n; k++) w1[k] = bv[perm[k] + j * n];
        else memcpy(w1, bv + j * n, sizeof(double) * (size_t)n);
        nm_chol_solve(&ch, w1, w2);
        if (perm)
          for (k = 0; k < n; k++) res[perm[k] + j * n] = w1[k];
        else memcpy(res + j * n, w1, sizeof(double) * (size_t)n);
      }
      free(w1); free(w2); free(perm); free(inv);
      nm_chol_free(&ch);
      return res;
    }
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
      if (bad) oc_error("invalid conversion from NaN to logical");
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
      if (v->sp->x[p] != v->sp->x[p]) oc_error("invalid conversion from NaN to logical");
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
        /* Octave: linear out-of-bounds assignment to a 2-D sparse matrix
         * is an error (only vectors/empty grow) */
        oc_unref(rd);
        nm_idx_free(&I);
        oc_error("Invalid resizing operation or ambiguous assignment to an out-of-bounds array element");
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
    /* vector form: validate exactly like the scalar form (C59) */
    if (in[0]->cls > OC_UINT64 || !in[0]->re) oc_error("speye: dimensions M and N must be scalar integers");
    {
      double d0 = in[0]->re[0], d1 = in[0]->re[1];
      if (d0 != floor(d0) || d1 != floor(d1))
        oc_error("speye: dimensions M and N must be integers");
      m = d0 < 0 ? 0 : (oc_idx)d0; /* negative dims are zero, as in Octave */
      n = d1 < 0 ? 0 : (oc_idx)d1;
    }
  } else {
    /* scalar form: same validation, negative dims clamp to zero */
    double d0, d1;
    if (in[0]->cls > OC_UINT64 || oc_numel(in[0]) != 1 || !in[0]->re)
      oc_error("speye: dimensions M and N must be scalar integers");
    d0 = in[0]->re[0];
    d1 = d0;
    if (nin == 2) {
      if (in[1]->cls > OC_UINT64 || oc_numel(in[1]) != 1 || !in[1]->re)
        oc_error("speye: dimensions M and N must be scalar integers");
      d1 = in[1]->re[0];
    }
    if (d0 != floor(d0) || d1 != floor(d1))
      oc_error("speye: dimensions M and N must be integers");
    m = d0 < 0 ? 0 : (oc_idx)d0;
    n = d1 < 0 ? 0 : (oc_idx)d1;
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
  int dim = 0, omitnan = 0, all = 0, k;
  oc_idx j, p, k2 = 0;
  (void)nout;
  /* C60: parse the string options ("all", "omitnan", "includenan",
   * "native") in any trailing position; anything else falls through to
   * the dense handler. */
  for (k = 1; k < nin; k++) {
    if (in[k]->cls == OC_CHAR) {
      if (oc_str_ieq(in[k], "all")) all = 1;
      else if (oc_str_ieq(in[k], "omitnan")) omitnan = 1;
      else if (oc_str_ieq(in[k], "includenan")) omitnan = 0;
      else if (oc_str_ieq(in[k], "native")) { /* same class as input */ }
      else return 0;
    } else if (k == 1) {
      double d = oc_to_double(in[k], "sum");
      if (d != floor(d) || d < 1) oc_error("sum: invalid dimension DIM = %g", d);
      dim = (int)d;
    } else return 0;
  }
  if (all) {
    double tot = 0;
    if (dim) return 0; /* "all" does not combine with an explicit DIM */
    for (p = 0; p < s->nnz; p++) {
      double v = s->x[p];
      if (omitnan && v != v) continue;
      tot += v;
    }
    /* Octave 11: sum(sparse, 'all') stays sparse (1x1). */
    t = nm_sp_alloc(1, tot != 0 ? 1 : 0);
    if (tot != 0) {
      t->ri[0] = 0;
      t->x[0] = tot;
      t->cp[1] = 1;
      t->nnz = 1;
    }
    out[0] = nm_sp_wrap(OC_DOUBLE, 1, 1, t);
    return 1;
  }
  if (dim == 0) dim = x->r == 1 ? 2 : 1;
  if (dim == 1) {
    t = nm_sp_alloc(x->c, x->c);
    for (j = 0; j < x->c; j++) {
      double sum = 0;
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
        if (omitnan && s->x[p] != s->x[p]) continue;
        sum += s->x[p];
      }
      if (sum != 0) {
        t->ri[k2] = 0;
        t->x[k2++] = sum;
      }
      t->cp[j + 1] = k2;
    }
    t->nnz = k2;
    out[0] = nm_sp_wrap(OC_DOUBLE, 1, x->c, t);
  } else if (dim == 2) {
    double *acc = (double *)oc_calloc((size_t)(x->r ? x->r : 1), sizeof(double));
    oc_idx i, cnt = 0;
    for (j = 0; j < x->c; j++)
      for (p = s->cp[j]; p < s->cp[j + 1]; p++) {
        if (omitnan && s->x[p] != s->x[p]) continue;
        acc[s->ri[p]] += s->x[p];
      }
    for (i = 0; i < x->r; i++)
      if (acc[i] != 0) cnt++;
    t = nm_sp_alloc(1, cnt);
    for (i = 0; i < x->r; i++)
      if (acc[i] != 0) {
        t->ri[k2] = i;
        t->x[k2++] = acc[i];
      }
    t->cp[1] = k2;
    t->nnz = k2;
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
  if (nin == 2) {
    double kv = oc_to_double(in[1], "diag");
    if (kv != floor(kv)) oc_error("diag: invalid argument K");
    kd = (oc_idx)kv;
  }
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
  const char *fn = upper ? "triu" : "tril";
  if (nin > 2) return 0;
  if (nin == 2) {
    if (in[1]->cls == OC_CHAR) return 0;
    {
      double kv = oc_to_double(in[1], fn);
      if (kv != floor(kv)) oc_error("%s: K must be an integer", fn); /* C75 */
      kd = (oc_idx)kv;
    }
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

/* Portable checked multiplication (audit: __builtin_mul_overflow is a
 * GCC/Clang extension and breaks MSVC). Dimensions are non-negative. */
static int nm_mul_ok(oc_idx a, oc_idx b, oc_idx *out) {
  if (a < 0 || b < 0) return 0;
  if (a != 0 && b > INT64_MAX / a) return 0;
  *out = a * b;
  return 1;
}

static int nm_h_reshape(int nin, OV **in, int nout, OV **out) {
  OV *x = in[0];
  oc_idx nr = -1, nc = -1, total, prod, k, j, p, cur = 0, cnt = 0;
  OSparse *s = x->sp, *t;
  (void)nout;
  /* C61: checked multiplication -- the product of two huge sparse
   * dimensions must not wrap past the size check below. */
  if (!nm_mul_ok(x->r, x->c, &total))
    oc_error("reshape: dimensions are too large");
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
  if (nr < 0 || nc < 0 || !nm_mul_ok(nr, nc, &prod) || prod != total)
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

#define NM_PI 3.14159265358979323846

static int nm_orient2d(const double *a, const double *b, const double *c);
/* ================================================================== */
/* Array utilities, searching, FFT family, convolution                 */
/* ================================================================== */

/* current shape of a value padded to at least `want` dimensions */
static int nm_shape(const OV *v, oc_idx *d, int want) {
  int nd = oc_get_dims(v, d), k;
  if (nd < want) {
    for (k = nd; k < want; k++) d[k] = 1;
    nd = want;
  }
  return nd;
}
/* Validate a user-supplied 1-based dimension given as a double: it must be
 * a positive integer that fits the fixed OC_MAXDIMS-sized shape arrays
 * used throughout this file (C62-C64). Returns the 0-based dimension.
 * Errors cleanly instead of overflowing those arrays. */
static oc_idx nm_dim_check(double dd, const char *fn) {
  if (!(dd >= 1 && dd == floor(dd)) || dd > OC_MAXDIMS)
    oc_error("%s: DIM must be a positive integer no greater than %d", fn, OC_MAXDIMS);
  return (oc_idx)dd - 1;
}

static OV *nm_alloc_dims(oc_class cls, int nd, const oc_idx *dims) {
  if (nd <= 2) return oc_alloc(cls, nd >= 1 ? dims[0] : 1, nd >= 2 ? dims[1] : 1);
  return oc_alloc_nd(cls, nd, dims);
}

static OV *nm_dmat(oc_idx r, oc_idx c) { return oc_alloc(OC_DOUBLE, r, c); }

/* Index-gather: out(i0,i1,...) = x(idx0[i0], idx1[i1], ...), idx are 0-based; nidx >= ndims(x). */
static OV *nm_gather(const OV *x, int nidx, oc_idx *const *idx, const oc_idx *cnt) {
  oc_idx xd[OC_MAXDIMS], stride[OC_MAXDIMS], total = 1, k, off, pos[OC_MAXDIMS];
  int d, nd = nm_shape(x, xd, nidx);
  OV *o;
  (void)nd;
  stride[0] = 1;
  for (d = 1; d < nidx; d++) stride[d] = stride[d - 1] * xd[d - 1];
  for (d = 0; d < nidx; d++) total *= cnt[d];
  if (x->cls == OC_CELL) {
    oc_idx cc = 1;
    for (d = 1; d < nidx; d++) cc *= cnt[d];
    o = oc_cell_new(cnt[0], cc);
    if (nidx > 2) oc_set_dims(o, nidx, cnt);
  } else {
    oc_idx c0 = cnt[0] ? total / cnt[0] : 0;
    (void)c0;
    o = nm_alloc_dims((oc_class)x->cls, nidx, cnt);
    if (x->im) oc_make_complex(o);
    if (x->cls == OC_CHAR) o->dq = x->dq;
  }
  for (d = 0; d < nidx; d++) pos[d] = 0;
  for (k = 0; k < total; k++) {
    off = 0;
    for (d = 0; d < nidx; d++) off += idx[d][pos[d]] * stride[d];
    if (x->cls == OC_CELL) {
      oc_unref(o->cell[k]);
      o->cell[k] = oc_ref(x->cell[off]);
    } else {
      o->re[k] = x->re[off];
      if (x->im) o->im[k] = x->im[off];
    }
    for (d = 0; d < nidx; d++) {
      if (++pos[d] < cnt[d]) break;
      pos[d] = 0;
    }
  }
  if (x->cls != OC_CELL && nidx > 2 && o->r * o->c == total) {
    /* nm_alloc_dims already set the N-D shape */
  }
  return o;
}

static oc_idx *nm_iota(oc_idx n) {
  oc_idx i, *v = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) v[i] = i;
  return v;
}

static int nm_isvec(const OV *v) { return oc_ndims(v) == 2 && (v->r == 1 || v->c == 1) && oc_numel(v) >= 1; }

static void nm_req_real_num(const OV *v, const char *fn) {
  if (v->cls > OC_UINT64 || v->im) oc_error("%s: argument must be a real numeric array", fn);
}

/* ---------------- lookup ---------------- */

static int nm_is_cellstr(const OV *v) {
  oc_idx i;
  if (v->cls != OC_CELL) return 0;
  for (i = 0; i < oc_numel(v); i++)
    if (v->cell[i]->cls != OC_CHAR) return 0;
  return 1;
}

/* blkdiag (scripts/general/blkdiag.m): zeros or sparse result, then one block assignment per argument */
OCB(blkdiag) {
  oc_idx r = 0, c = 0;
  int k, sp = 0;
  OV *M;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to blkdiag");
  for (k = 0; k < nin; k++)
    if (!oc_isnumeric_cls(in[k]->cls)) oc_error("blkdiag: all arguments must be numeric");
  for (k = 0; k < nin; k++)
    if (oc_ndims(in[k]) != 2) oc_error("blkdiag: all arguments must be two-dimensional matrices");
  for (k = 0; k < nin; k++) {
    r += in[k]->r;
    c += in[k]->c;
    if (in[k]->sp) sp = 1;
  }
  M = sp ? nm_sp_empty(OC_DOUBLE, r, c, 0) : oc_alloc(OC_DOUBLE, r, c);
  r = c = 0;
  for (k = 0; k < nin; k++) {
    OV *vp = in[k];
    if (oc_numel(vp) > 0) {
      OV *b1 = oc_scalar((double)r + 1), *e1 = oc_scalar((double)(r + vp->r)), *b2 = oc_scalar((double)c + 1),
         *e2 = oc_scalar((double)(c + vp->c)), *ix[2];
      oc_sub sb;
      ix[0] = oc_range(b1, NULL, e1);
      ix[1] = oc_range(b2, NULL, e2);
      sb.kind = OC_SUB_PAREN;
      sb.n = 2;
      sb.idx = ix;
      sb.name = NULL;
      oc_assign(&M, 1, &sb, vp);
      oc_unref(ix[0]); oc_unref(ix[1]); oc_unref(b1); oc_unref(e1); oc_unref(b2); oc_unref(e2);
    }
    r += vp->r;
    c += vp->c;
  }
  out[0] = M;
}

OCB(lookup) {
  OV *tab, *y, *o;
  oc_idx n, i, ny, xd[OC_MAXDIMS];
  int opt_m = 0, opt_b = 0, opt_l = 0, opt_r = 0, desc = 0, ndy;
  OC_BI_PROLOGUE;
  oc_nargchk("lookup", nin, 2, 3);
  if (oc_mixed_floats(in[0], in[1])) {      /* compared in single precision */
    OV *t[3];
    t[0] = oc_like_single(in[0], in[1]);
    t[1] = oc_like_single(in[1], in[0]);
    t[2] = nin > 2 ? in[2] : NULL;
    oc_bi_lookup(caps, nin, t, nout, out);
    oc_unref(t[0]);
    oc_unref(t[1]);
    return;
  }
  tab = in[0];
  y = in[1];
  if (nin == 3) {
    char *s;
    const char *p;
    if (in[2]->cls != OC_CHAR) oc_error("lookup: OPT must be a string");
    s = oc_to_cstr(in[2]);
    for (p = s; *p; p++) {
      if (*p == 'm') opt_m = 1;
      else if (*p == 'b') opt_b = 1;
      else if (*p == 'l') opt_l = 1;
      else if (*p == 'r') opt_r = 1;
      else {
        free(s);
        oc_error("lookup: unrecognized option: %c", *p);
      }
    }
    free(s);
    if (opt_b && (opt_m || opt_l || opt_r)) oc_error("lookup: only one of 'm' or 'b' can be specified");
    if (opt_m && (opt_l || opt_r)) oc_error("lookup: only one of 'm' or 'b' can be specified");
  }
  if (tab->cls == OC_CELL) {
    /* cellstr table */
    char **ts;
    oc_idx nt = oc_numel(tab);
    if (!nm_is_cellstr(tab)) oc_error("lookup: TABLE must be a numeric vector or cellstr");
    ts = (char **)oc_malloc(sizeof(char *) * (size_t)(nt ? nt : 1));
    for (i = 0; i < nt; i++) ts[i] = oc_to_cstr(tab->cell[i]);
    if (y->cls == OC_CHAR || y->cls == OC_CELL) {
      oc_idx m = y->cls == OC_CELL ? oc_numel(y) : 1;
      o = oc_alloc(opt_b ? OC_LOGICAL : OC_DOUBLE, y->cls == OC_CELL ? y->r : 1, y->cls == OC_CELL ? y->c : 1);
      for (i = 0; i < m; i++) {
        char *q = oc_to_cstr(y->cls == OC_CELL ? y->cell[i] : y);
        oc_idx lo = 0, hi = nt;
        while (lo < hi) {
          oc_idx mid = (lo + hi) / 2;
          if (strcmp(q, ts[mid]) < 0) hi = mid;
          else lo = mid + 1;
        }
        {
          double idxv = (double)lo;
          int match = lo > 0 && !strcmp(ts[lo - 1], q);
          if (opt_b) idxv = match;
          else if (opt_m) idxv = match ? (double)lo : 0;
          else {
            if (opt_l && idxv == 0) idxv = 1;
            if (opt_r && idxv == (double)nt && nt > 1) idxv = (double)(nt - 1);
          }
          o->re[i] = idxv;
        }
        free(q);
      }
      for (i = 0; i < nt; i++) free(ts[i]);
      free(ts);
      out[0] = o;
      return;
    }
    for (i = 0; i < nt; i++) free(ts[i]);
    free(ts);
    oc_error("lookup: Y must be a string or cellstr when TABLE is a cellstr");
  }
  nm_req_real_num(tab, "lookup");
  nm_req_real_num(y, "lookup");
  n = oc_numel(tab);
  if (n > 0 && !(tab->r == 1 || tab->c == 1)) oc_warning("lookup: table is not a vector");
  if (n > 1 && tab->re[0] > tab->re[n - 1]) desc = 1;
  ny = oc_numel(y);
  ndy = nm_shape(y, xd, 2);
  o = nm_alloc_dims(opt_b ? OC_LOGICAL : OC_DOUBLE, ndy, xd);
  {
  const double *t = tab->re;
  oc_idx last = 0;
#define NM_LESS(v, e) (desc ? ((v) > (e)) : ((v) < (e)))
  for (i = 0; i < ny; i++) {
    double v = y->re[i];
    oc_idx lo = 0, hi = n, idx;
    /* partition point of the monotone predicate v < t[k]; galloping from the
       previous answer makes sorted queries O(1) amortised, as Octave's lookup */
    if (v == v && n > 0) {
      if (last > 0 && NM_LESS(v, t[last - 1])) {
        oc_idx step = 1;
        hi = last - 1;
        while (hi - step >= 0 && NM_LESS(v, t[hi - step])) { hi -= step; step <<= 1; }
        lo = hi - step >= 0 ? hi - step + 1 : 0;
      } else if (last < n && !NM_LESS(v, t[last])) {
        oc_idx step = 1;
        lo = last + 1;
        while (lo + step - 1 < n && !NM_LESS(v, t[lo + step - 1])) { lo += step; step <<= 1; }
        hi = lo + step - 1 < n ? lo + step - 1 : n;
      } else {
        lo = hi = last;
      }
    }
    while (lo < hi) {
      oc_idx mid = lo + (hi - lo) / 2;
      if (NM_LESS(v, t[mid])) hi = mid;
      else lo = mid + 1;
    }
    idx = lo;
    if (v == v) last = idx;
    if (opt_b) o->re[i] = (idx > 0 && tab->re[idx - 1] == v) ? 1 : 0;
    else if (opt_m) o->re[i] = (idx > 0 && tab->re[idx - 1] == v) ? (double)idx : 0;
    else {
      if (opt_l && idx == 0) idx = 1;
      if (opt_r && idx == n && n > 1) idx = n - 1;
      o->re[i] = (double)idx;
    }
  }
#undef NM_LESS
  }
  out[0] = o;
}

/* ---------------- sub2ind / ind2sub ---------------- */

static void nm_badsub(int pos, int npos, double v) {
  char vs[64], ps[96];
  if (v == floor(v)) snprintf(vs, sizeof vs, "%lld", (long long)v);
  else snprintf(vs, sizeof vs, "%g", v);
  nm_posstr(ps, sizeof ps, pos, npos, vs);
  oc_error_id("Octave:invalid-index", "index (%s): subscripts must be either integers 1 to (2^63)-1 or logicals", ps);
}

OCB(sub2ind) {
  OV *dv;
  oc_idx nd, k, n, total = 1, j;
  int a, nsub = nin - 1;
  oc_idx *dims;
  OV *o;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to sub2ind");
  dv = in[0];
  nm_req_real_num(dv, "sub2ind");
  nd = oc_numel(dv);
  dims = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nd ? nd : 1));
  for (k = 0; k < nd; k++) {
    if (dv->re[k] != floor(dv->re[k]) || dv->re[k] < 0) {
      free(dims);
      oc_error("sub2ind: DIMS must contain integers");
    }
    dims[k] = (oc_idx)dv->re[k];
  }
  for (a = 1; a < nin; a++) {
    nm_req_real_num(in[a], "sub2ind");
    if (!oc_dims_match(in[a], in[1])) {
      free(dims);
      oc_error("sub2ind: all subscripts must be of the same size");
    }
  }
  n = oc_numel(in[1]);
  {
    oc_idx od[OC_MAXDIMS];
    int ond = nm_shape(in[1], od, 2);
    o = nm_alloc_dims(OC_DOUBLE, ond, od);
  }
  for (k = 0; k < n; k++) {
    oc_idx mult = 1, lin = 0;
    for (a = 0; a < nsub; a++) {
      double sv = in[a + 1]->re[k];
      oc_idx ext;
      if (sv != floor(sv) || sv < 1) {
        free(dims);
        oc_unref(o);
        nm_badsub(a, nsub, sv);
      }
      /* extent of this subscript: dims[a], with the last subscript folding the remaining dims */
      if (a < nsub - 1) ext = a < nd ? dims[a] : 1;
      else {
        ext = 1;
        for (j = a; j < nd; j++) ext *= dims[j];
        if (a >= nd) ext = 1;
      }
      if ((oc_idx)sv > ext) {
        char ps[96], vs[32];
        free(dims);
        oc_unref(o);
        snprintf(vs, sizeof vs, "%lld", (long long)sv);
        nm_posstr(ps, sizeof ps, a, nsub, vs);
        {
          char dd[160] = "";
          oc_idx q;
          size_t len = 0;
          dv = in[0];
          for (q = 0; q < nd; q++) len += (size_t)snprintf(dd + len, sizeof dd - len, "%s%lld", q ? "x" : "", (long long)(oc_idx)dv->re[q]);
          oc_error_id("Octave:index-out-of-bounds", "index (%s): out of bound %lld (dimensions are %s)", ps, (long long)ext, dd);
        }
      }
      lin += ((oc_idx)sv - 1) * mult;
      mult *= (a < nd) ? dims[a] : 1;
    }
    o->re[k] = (double)(lin + 1);
  }
  total = 0;
  (void)total;
  free(dims);
  out[0] = o;
}

OCB(ind2sub) {
  OV *dv, *ind;
  oc_idx nd, k, n, j;
  int no = nout < 1 ? 1 : nout, a;
  oc_idx *dims, maxlin = 1;
  OV **o;
  OC_BI_PROLOGUE;
  oc_nargchk("ind2sub", nin, 2, 2);
  dv = in[0];
  ind = in[1];
  nm_req_real_num(dv, "ind2sub");
  nm_req_real_num(ind, "ind2sub");
  nd = oc_numel(dv);
  dims = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nd ? nd : 1));
  for (k = 0; k < nd; k++) {
    dims[k] = (oc_idx)dv->re[k];
    maxlin *= dims[k];
  }
  n = oc_numel(ind);
  o = (OV **)oc_malloc(sizeof(OV *) * (size_t)no);
  {
    oc_idx od[OC_MAXDIMS];
    int ond = nm_shape(ind, od, 2);
    for (a = 0; a < no; a++) o[a] = nm_alloc_dims(OC_DOUBLE, ond, od);
  }
  /* effective dims for `no` outputs: fold the tail into the last output */
  for (k = 0; k < n; k++) {
    double v = ind->re[k];
    oc_idx rem;
    if (v != floor(v) || v < 1) {
      char vs[64];
      if (v == floor(v)) snprintf(vs, sizeof vs, "%lld", (long long)v);
      else snprintf(vs, sizeof vs, "%g", v);
      free(dims);
      for (a = 0; a < no; a++) oc_unref(o[a]);
      free(o);
      oc_error("ind2sub: invalid index index %s: subscripts must be either integers 1 to (2^63)-1 or logicals", vs);
    }
    if ((oc_idx)v > maxlin) {
      free(dims);
      for (a = 0; a < no; a++) oc_unref(o[a]);
      free(o);
      oc_error_id("Octave:index-out-of-bounds", "ind2sub: index out of range");
    }
    rem = (oc_idx)v - 1;
    for (a = 0; a < no; a++) {
      if (a == no - 1) {
        o[a]->re[k] = (double)(rem + 1);
      } else {
        oc_idx dd = a < nd ? dims[a] : 1;
        o[a]->re[k] = (double)(rem % dd + 1);
        rem /= dd;
      }
    }
  }
  (void)j;
  free(dims);
  for (a = 0; a < no; a++) out[a] = o[a];
  free(o);
}

/* ---------------- isequaln ---------------- */

static int nm_eqn(const OV *a, const OV *b) {
  oc_idx i, n;
  if (a->sp || b->sp) {
    OV *fa = oc_sp_full(a), *fb = oc_sp_full(b);
    int r = nm_eqn(fa, fb);
    oc_unref(fa);
    oc_unref(fb);
    return r;
  }
  if (a->cls == OC_CELL || b->cls == OC_CELL) {
    if (a->cls != b->cls || !oc_dims_match(a, b)) return 0;
    n = oc_numel(a);
    for (i = 0; i < n; i++)
      if (!nm_eqn(a->cell[i], b->cell[i])) return 0;
    return 1;
  }
  if (a->cls == OC_STRUCT || b->cls == OC_STRUCT) {
    int f;
    if (a->cls != b->cls || !oc_dims_match(a, b) || a->nf != b->nf) return 0;
    n = oc_numel(a);
    for (f = 0; f < a->nf; f++) {
      int g = oc_struct_findfield(b, a->fn[f]);
      if (g < 0) return 0;
      for (i = 0; i < n; i++)
        if (!nm_eqn(a->sv[(oc_idx)f * n + i], b->sv[(oc_idx)g * n + i])) return 0;
    }
    return 1;
  }
  if (a->cls == OC_FUNC || b->cls == OC_FUNC) return a->cls == b->cls && oc_isequal(a, b);
  {
    oc_idx da[OC_MAXDIMS], db[OC_MAXDIMS];
    int na = oc_get_dims(a, da), nb = oc_get_dims(b, db), k;
    if (na != nb) return 0;
    for (k = 0; k < na; k++)
      if (da[k] != db[k]) return 0;
  }
  n = oc_numel(a);
  for (i = 0; i < n; i++) {
    double x = a->re[i], y = b->re[i];
    double xi = a->im ? a->im[i] : 0, yi = b->im ? b->im[i] : 0;
    if (!(x == y || (x != x && y != y))) return 0;
    if (!(xi == yi || (xi != xi && yi != yi))) return 0;
  }
  return 1;
}

OCB(isequaln) {
  int i, ok = 1;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to isequaln");
  for (i = 1; i < nin && ok; i++) ok = nm_eqn(in[0], in[i]);
  out[0] = oc_logical(ok);
}

/* ---------------- nth_element ---------------- */

static int nm_nth_cmp(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  int xn = x != x, yn = y != y;
  if (xn || yn) return xn - yn;
  return x < y ? -1 : x > y;
}

static double nm_quickselect(double *a, oc_idx n, oc_idx k) {
  oc_idx lo = 0, hi = n - 1;
  while (lo < hi) {
    double pivot = a[(lo + hi) / 2];
    oc_idx i = lo, j = hi;
    while (i <= j) {
      while (a[i] < pivot) i++;
      while (a[j] > pivot) j--;
      if (i <= j) {
        double t = a[i];
        a[i] = a[j];
        a[j] = t;
        i++;
        j--;
      }
    }
    if (k <= j) hi = j;
    else if (k >= i) lo = i;
    else return a[k];
  }
  return a[k];
}

OCB(nth_element) {
  OV *x, *nv, *o;
  oc_idx xd[OC_MAXDIMS], od[OC_MAXDIMS], len, stride, outer, nn, i, j, k, m;
  int nd, dim = -1;
  double *buf;
  OC_BI_PROLOGUE;
  oc_nargchk("nth_element", nin, 2, 3);
  x = in[0];
  nv = in[1];
  nm_req_real_num(x, "nth_element");
  nd = nm_shape(x, xd, 2);
  if (nin == 3) {
    double dd = oc_to_double(in[2], "nth_element");
    if (dd > OC_MAXDIMS) {
      /* slice length along a trailing singleton dimension is 1 */
      oc_idx i2;
      if (!(dd >= 1 && dd == floor(dd))) oc_error("nth_element: DIM must be a positive integer");
      if (oc_numel(nv) == 0) oc_error("nth_element: n must be valid index");
      for (i2 = 0; i2 < oc_numel(nv); i2++)
        if (nv->re[i2] != 1) oc_error("nth_element: invalid element index");
      out[0] = oc_copy(x);
      return;
    }
    dim = (int)nm_dim_check(dd, "nth_element");
    if (dim >= nd) {
      for (k = nd; k <= dim; k++) xd[k] = 1;
      nd = dim + 1;
    }
  } else {
    for (k = 0; k < nd; k++)
      if (xd[k] != 1) {
        dim = (int)k;
        break;
      }
    if (dim < 0) dim = 0;
  }
  len = xd[dim];
  nn = oc_numel(nv);
  if (nn == 0) oc_error("nth_element: n must be valid index");
  for (i = 0; i < nn; i++) {
    double q = nv->re[i];
    if (q != floor(q) || q < 1) oc_error("nth_element: invalid index index %g: subscripts must be either integers 1 to (2^63)-1 or logicals", q);
    if (q > (double)len) oc_error("nth_element: invalid element index");
  }
  for (k = 0; k < nd; k++) od[k] = xd[k];
  od[dim] = nn;
  o = nm_alloc_dims((oc_class)x->cls, nd, od);
  stride = 1;
  for (k = 0; k < dim; k++) stride *= xd[k];
  outer = 1;
  for (k = dim + 1; k < nd; k++) outer *= xd[k];
  buf = (double *)oc_malloc(sizeof(double) * (size_t)(len ? len : 1));
  for (j = 0; j < outer; j++)
    for (i = 0; i < stride; i++) {
      oc_idx base = i + j * stride * len, obase = i + j * stride * nn, nonnan = 0;
      for (k = 0; k < len; k++) {
        double v = x->re[base + k * stride];
        if (v == v) buf[nonnan++] = v;
      }
      if (nn == 1) {
        oc_idx q = (oc_idx)nv->re[0] - 1;
        o->re[obase] = q < nonnan ? nm_quickselect(buf, nonnan, q) : NAN;
      } else {
        qsort(buf, (size_t)nonnan, sizeof(double), nm_nth_cmp);
        for (m = 0; m < nn; m++) {
          oc_idx q = (oc_idx)nv->re[m] - 1;
          o->re[obase + m * stride] = q < nonnan ? buf[q] : NAN;
        }
      }
    }
  free(buf);
  out[0] = o;
}

/* ---------------- repelem ---------------- */

static oc_idx *nm_prepare_idx(const OV *v, oc_idx n, oc_idx *cnt) {
  oc_idx i, j, tot = 0, k = 0, *r;
  if (oc_numel(v) == 1) {
    double c = v->re[0];
    if (c < 0 || c != floor(c)) oc_error("repelem: R must be a non-negative integer");
    tot = (oc_idx)c * n;
    r = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(tot ? tot : 1));
    for (i = 0; i < n; i++)
      for (j = 0; j < (oc_idx)c; j++) r[k++] = i;
  } else {
    for (i = 0; i < oc_numel(v); i++) {
      if (v->re[i] < 0 || v->re[i] != floor(v->re[i])) oc_error("repelem: R must be a non-negative integer");
      tot += (oc_idx)v->re[i];
    }
    r = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(tot ? tot : 1));
    for (i = 0; i < oc_numel(v); i++)
      for (j = 0; j < (oc_idx)v->re[i]; j++) r[k++] = i;
  }
  *cnt = tot;
  return r;
}

OCB(repelem) {
  OV *x, *o;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to repelem");
  x = in[0];
  if (nin == 2) {
    OV *R = in[1];
    oc_idx n = oc_numel(x), cnt, *idx;
    int isvec = nm_isvec(x) || (x->r == 1 && x->c == 1);
    if (oc_numel(R) == 1) {
      if (!isvec) oc_error("repelem: %dD Array requires %d or more input arguments, but only %d given", oc_ndims(x), oc_ndims(x) + 1, nin);
      idx = nm_prepare_idx(R, n, &cnt);
      {
        oc_idx *ix[2], cc[2];
        if (x->r == 1 && x->c != 1) { ix[0] = nm_iota(1); ix[1] = idx; cc[0] = 1; cc[1] = cnt; }
        else if (x->c == 1 && x->r != 1) { ix[0] = idx; ix[1] = nm_iota(1); cc[0] = cnt; cc[1] = 1; }
        else { ix[0] = nm_iota(1); ix[1] = idx; cc[0] = 1; cc[1] = cnt; }
        o = nm_gather(x, 2, ix, cc);
        free(ix[0]);
        free(ix[1]);
      }
      out[0] = o;
      return;
    }
    if (isvec && nm_isvec(R)) {
      if (oc_numel(R) != n) oc_error("repelem: R1 must either be scalar or have the same number of elements as the vector to be replicated");
      idx = nm_prepare_idx(R, n, &cnt);
      {
        oc_idx *ix[2], cc[2];
        if (x->c == 1 && x->r != 1) { ix[0] = idx; ix[1] = nm_iota(1); cc[0] = cnt; cc[1] = 1; }
        else { ix[0] = nm_iota(1); ix[1] = idx; cc[0] = 1; cc[1] = cnt; }
        o = nm_gather(x, 2, ix, cc);
        free(ix[0]);
        free(ix[1]);
      }
      out[0] = o;
      return;
    }
    oc_error("repelem: when called with only two inputs they must be either scalars or vectors, not %s and %s.", "matrix", "matrix");
  }
  {
    oc_idx xd[OC_MAXDIMS], cnt[OC_MAXDIMS];
    oc_idx *ix[OC_MAXDIMS];
    int nrep = nin - 1, nd = nm_shape(x, xd, 2), d, nt;
    int ndx = oc_ndims(x);
    while (nrep > OC_MAXDIMS) {
      /* trailing scalar-1 replication counts are no-ops in Octave */
      OV *r = in[nrep];
      if (oc_numel(r) != 1 || r->re[0] != 1) oc_error("repelem: too many dimensions");
      nrep--;
    }
    nt = nrep > nd ? nrep : nd;
    for (d = 0; d < nrep; d++) {
      if (!(oc_numel(in[d + 1]) == 1 || nm_isvec(in[d + 1]))) oc_error("repelem: R_j must all be scalars or vectors");
      if (oc_numel(in[d + 1]) != 1 && d >= ndx) oc_error("repelem: R_j for trailing singleton dimensions must be scalar");
      if (oc_numel(in[d + 1]) != 1 && oc_numel(in[d + 1]) != (d < nd ? xd[d] : 1))
        oc_error("repelem: R_j vectors must have the same number of elements as the size of dimension j of X");
    }
    for (d = 0; d < nt; d++) {
      oc_idx ext = d < nd ? xd[d] : 1;
      if (d < nrep) ix[d] = nm_prepare_idx(in[d + 1], ext, &cnt[d]);
      else {
        ix[d] = nm_iota(ext);
        cnt[d] = ext;
      }
    }
    o = nm_gather(x, nt, ix, cnt);
    for (d = 0; d < nt; d++) free(ix[d]);
    out[0] = o;
  }
}

/* ---------------- fftshift / ifftshift ---------------- */

static void nm_shift_common(const char *fn, int inverse, int nin, OV **in, OV **out) {
  OV *x = in[0];
  oc_idx xd[OC_MAXDIMS], cnt[OC_MAXDIMS];
  oc_idx *ix[OC_MAXDIMS];
  int nd, d, dimsel = -1;
  if (nin < 1 || nin > 2) oc_error("Invalid call to %s", fn);
  if (!(x->cls <= OC_UINT64)) oc_error("%s: %s must be a vector or matrix", fn, inverse ? "Y" : "X");
  if (nin == 2) {
    double dd = oc_to_double(in[1], fn);
    if (!(dd > 0 && dd == floor(dd))) oc_error("%s: dimension DIM must be a positive integer", fn);
    if (dd > oc_ndims(x)) oc_error("%s: DIM must be a valid dimension", fn);
    dimsel = (int)nm_dim_check(dd, fn);
  }
  nd = nm_shape(x, xd, dimsel + 1 > 2 ? dimsel + 1 : 2);
  for (d = 0; d < nd; d++) {
    oc_idx n = xd[d], s, i, k = 0;
    int doit = nin == 2 ? d == dimsel : (nm_isvec(x) && oc_ndims(x) == 2 ? (n == oc_numel(x)) : 1);
    ix[d] = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
    cnt[d] = n;
    s = doit ? (inverse ? n / 2 : (n + 1) / 2) : 0;
    if (doit)
      for (i = s; i < n; i++) ix[d][k++] = i;
    if (doit)
      for (i = 0; i < s; i++) ix[d][k++] = i;
    else
      for (i = 0; i < n; i++) ix[d][k++] = i;
  }
  /* a vector without DIM shifts along its own dimension only */
  out[0] = nm_gather(x, nd, ix, cnt);
  for (d = 0; d < nd; d++) free(ix[d]);
}
OCB(fftshift) { OC_BI_PROLOGUE; nm_shift_common("fftshift", 0, nin, in, out); }
OCB(ifftshift) { OC_BI_PROLOGUE; nm_shift_common("ifftshift", 1, nin, in, out); }

/* ---------------- FFT family ---------------- */

static int nm_herm_nd(const double *re, const double *im, int nd, const oc_idx *d) {
  oc_idx total = 1, i, pos[OC_MAXDIMS];
  int k;
  for (k = 0; k < nd; k++) total *= d[k];
  for (k = 0; k < nd; k++) pos[k] = 0;
  for (i = 0; i < total; i++) {
    oc_idx j = 0, mult = 1;
    for (k = 0; k < nd; k++) {
      oc_idx pk = pos[k] == 0 ? 0 : d[k] - pos[k];
      j += pk * mult;
      mult *= d[k];
    }
    if (re[i] != re[j] || im[i] != -im[j]) return 0;
    for (k = 0; k < nd; k++) {
      if (++pos[k] < d[k]) break;
      pos[k] = 0;
    }
  }
  return 1;
}

static void nm_hermitize(double *re, double *im, int nd, const oc_idx *d) {
  oc_idx total = 1, i, pos[OC_MAXDIMS];
  int k;
  for (k = 0; k < nd; k++) total *= d[k];
  for (k = 0; k < nd; k++) pos[k] = 0;
  for (i = 0; i < total; i++) {
    oc_idx j = 0, mult = 1;
    for (k = 0; k < nd; k++) {
      oc_idx pk = pos[k] == 0 ? 0 : d[k] - pos[k];
      j += pk * mult;
      mult *= d[k];
    }
    if (j == i) im[i] = 0;
    else if (j > i) {
      re[j] = re[i];
      im[j] = -im[i];
    }
    for (k = 0; k < nd; k++) {
      if (++pos[k] < d[k]) break;
      pos[k] = 0;
    }
  }
}

/* Transform dims 0..ntrans-1 of x; len[d] >= 0 resizes dim d (zero pad / truncate). */
static OV *nm_fftn_core(const OV *x, int ntrans, const oc_idx *len, int inv) {
  oc_idx d[OC_MAXDIMS], total, k, i, j;
  int nd = nm_shape(x, d, ntrans), dim, herm = 0, realin = !x->im, resized = 0;
  double *re, *im;
  OV *o;
  total = 1;
  for (k = 0; k < nd; k++) total *= d[k];
  re = (double *)oc_malloc(sizeof(double) * (size_t)(total ? total : 1));
  im = (double *)oc_calloc((size_t)(total ? total : 1), sizeof(double));
  memcpy(re, x->re, sizeof(double) * (size_t)total);
  if (x->im) memcpy(im, x->im, sizeof(double) * (size_t)total);
  if (inv && total > 0) herm = nm_herm_nd(re, im, nd, d);
  for (dim = 0; dim < ntrans; dim++) {
    oc_idx L = d[dim], M = len && len[dim] >= 0 ? len[dim] : L, stride = 1, outer = 1, ntot;
    double *nre, *nim, *br, *bi;
    if (M != L) resized = 1; /* C68: resizing breaks Hermitian symmetry */
    for (k = 0; k < dim; k++) stride *= d[k];
    for (k = dim + 1; k < nd; k++) outer *= d[k];
    ntot = stride * M * outer;
    /* in place unless the size changes; along rows several at a time, or every element would cost a cache miss */
    nre = M == L ? re : (double *)oc_calloc((size_t)(ntot ? ntot : 1), sizeof(double));
    nim = M == L ? im : (double *)oc_calloc((size_t)(ntot ? ntot : 1), sizeof(double));
    br = (double *)oc_malloc(sizeof(double) * (size_t)(M ? M : 1) * 16);
    bi = (double *)oc_malloc(sizeof(double) * (size_t)(M ? M : 1) * 16);
    for (j = 0; j < outer; j++)
      for (i = 0; i < stride; i += 16) {
        oc_idx sb = i + j * stride * L, ob = i + j * stride * M, q, nb = stride - i < 16 ? stride - i : 16;
        for (k = 0; k < M; k++)
          for (q = 0; q < nb; q++) {
            br[q * M + k] = k < L ? re[sb + q + k * stride] : 0;
            bi[q * M + k] = k < L ? im[sb + q + k * stride] : 0;
          }
        for (q = 0; q < nb; q++) {
          oc_fft1d(br + q * M, bi + q * M, M, inv);
          if (inv)
            for (k = 0; k < M; k++) { br[q * M + k] /= (double)M; bi[q * M + k] /= (double)M; }
        }
        for (k = 0; k < M; k++)
          for (q = 0; q < nb; q++) {
            nre[ob + q + k * stride] = br[q * M + k];
            nim[ob + q + k * stride] = bi[q * M + k];
          }
      }
    free(br);
    free(bi);
    if (nre != re) {
      free(re);
      free(im);
    }
    re = nre;
    im = nim;
    d[dim] = M;
    total = ntot;
  }
  if (inv && herm && !resized) {
    for (k = 0; k < total; k++) im[k] = 0;
  } else if (!inv && realin && total > 0) nm_hermitize(re, im, nd, d);
  o = nm_alloc_dims(x->cls == OC_SINGLE ? OC_SINGLE : OC_DOUBLE, nd, d);
  oc_make_complex(o);
  memcpy(o->re, re, sizeof(double) * (size_t)total);
  memcpy(o->im, im, sizeof(double) * (size_t)total);
  if (x->cls == OC_SINGLE)
    for (k = 0; k < total; k++) {
      o->re[k] = (double)(float)o->re[k];
      o->im[k] = (double)(float)o->im[k];
    }
  free(re);
  free(im);
  oc_narrow(o);
  return o;
}

static void nm_fft_req(const OV *x, const char *fn) {
  if (x->cls > OC_UINT64) oc_error("%s: invalid argument", fn);
}

static void nm_fft2_common(const char *fn, int inv, int nin, OV **in, OV **out) {
  oc_idx len[2] = {-1, -1};
  OV *x;
  if (nin != 1 && nin != 3) oc_error("Invalid call to %s", fn);
  x = in[0];
  nm_fft_req(x, fn);
  if (nin == 3) {
    double m = oc_to_double(in[1], fn), n = oc_to_double(in[2], fn);
    if (m < 0 || n < 0 || m != floor(m) || n != floor(n)) oc_error("%s: M and N must be non-negative integers", fn);
    len[0] = (oc_idx)m;
    len[1] = (oc_idx)n;
  }
  if (oc_numel(x) == 0 && nin == 1) {
    out[0] = oc_alloc(OC_DOUBLE, x->r, x->c);
    return;
  }
  out[0] = nm_fftn_core(x, 2, len, inv);
}
OCB(fft2) { OC_BI_PROLOGUE; nm_fft2_common("fft2", 0, nin, in, out); }
OCB(ifft2) { OC_BI_PROLOGUE; nm_fft2_common("ifft2", 1, nin, in, out); }

static void nm_fftn_common(const char *fn, int inv, int nin, OV **in, OV **out) {
  oc_idx len[OC_MAXDIMS], d[OC_MAXDIMS];
  OV *x;
  int nd, k;
  if (nin != 1 && nin != 2) oc_error("Invalid call to %s", fn);
  x = in[0];
  nm_fft_req(x, fn);
  nd = nm_shape(x, d, 2);
  for (k = 0; k < OC_MAXDIMS; k++) len[k] = -1;
  if (nin == 2) {
    OV *sz = in[1];
    if (!nm_isvec(sz) && oc_numel(sz) != 1) oc_error("%s: SIZE must be a vector of length dim", fn);
    if (oc_numel(sz) != nd) oc_error("%s: SIZE must be a vector of length dim", fn);
    for (k = 0; k < nd; k++) {
      double v = sz->re[k];
      if (v < 0 || v != floor(v)) oc_error("%s: all dimensions in SIZE must be greater than zero", fn);
      len[k] = (oc_idx)v;
    }
  }
  if (oc_numel(x) == 0 && nin == 1) {
    out[0] = oc_ref(x);
    return;
  }
  out[0] = nm_fftn_core(x, nd, len, inv);
}
OCB(fftn) { OC_BI_PROLOGUE; nm_fftn_common("fftn", 0, nin, in, out); }
OCB(ifftn) { OC_BI_PROLOGUE; nm_fftn_common("ifftn", 1, nin, in, out); }

/* ---------------- conv2 / filter2 ---------------- */

typedef struct {
  double *re, *im;
  oc_idx r, c;
} NmMat;

static void nm_conv_full(const OV *a, const OV *b, NmMat *z) {
  oc_idx ar = a->r, ac = a->c, br = b->r, bc = b->c, R = ar + br - 1, C = ac + bc - 1, i, j, k, l;
  int cplx = a->im || b->im;
  if (ar == 0 || ac == 0 || br == 0 || bc == 0) {
    R = ar + br - 1 < 0 ? 0 : (ar && br ? R : 0);
    C = ac && bc ? C : 0;
  }
  z->r = R;
  z->c = C;
  z->re = (double *)oc_calloc((size_t)(R * C ? R * C : 1), sizeof(double));
  z->im = cplx ? (double *)oc_calloc((size_t)(R * C ? R * C : 1), sizeof(double)) : NULL;
  if (R == 0 || C == 0) return;
  for (l = 0; l < bc; l++)
    for (k = 0; k < br; k++) {
      double wr = b->re[k + l * br], wi = b->im ? b->im[k + l * br] : 0;
      for (j = 0; j < ac; j++) {
        double *zr = z->re + (k) + (j + l) * R;
        double *zi = cplx ? z->im + (k) + (j + l) * R : NULL;
        const double *xr = a->re + j * ar, *xi = a->im ? a->im + j * ar : NULL;
        if (!cplx) {
          for (i = 0; i < ar; i++) zr[i] += xr[i] * wr;
        } else {
          for (i = 0; i < ar; i++) {
            double ur = xr[i], ui = xi ? xi[i] : 0;
            zr[i] += ur * wr - ui * wi;
            zi[i] += ur * wi + ui * wr;
          }
        }
      }
    }
}

static OV *nm_conv_crop(NmMat *z, oc_idx ar, oc_idx ac, oc_idx br, oc_idx bc, int shape) {
  oc_idx r0 = 0, c0 = 0, R, C, i, j;
  OV *o;
  if (shape == 0) {
    R = z->r;
    C = z->c;
  } else if (shape == 1) { /* same */
    r0 = (br - 1 + 1) / 2;
    c0 = (bc - 1 + 1) / 2;
    R = ar;
    C = ac;
    if (br == 0 || bc == 0) {
      R = ar;
      C = ac;
    }
  } else { /* valid */
    r0 = br - 1;
    c0 = bc - 1;
    R = ar - br + 1;
    C = ac - bc + 1;
    if (R < 0) R = 0;
    if (C < 0) C = 0;
    if (ar == 0 || ac == 0 || br == 0 || bc == 0) R = C = 0;
  }
  o = oc_alloc(OC_DOUBLE, R, C);
  if (z->im) oc_make_complex(o);
  for (j = 0; j < C; j++)
    for (i = 0; i < R; i++) {
      o->re[i + j * R] = z->re[(i + r0) + (j + c0) * z->r];
      if (z->im) o->im[i + j * R] = z->im[(i + r0) + (j + c0) * z->r];
    }
  free(z->re);
  free(z->im);
  if (z->im) oc_narrow(o);
  return o;
}

static int nm_shape_arg(const OV *v, const char *fn) {
  char *s;
  int r;
  if (v->cls != OC_CHAR) oc_error("%s: SHAPE type not valid", fn);
  s = oc_to_cstr(v);
  if (oc_str_ieq(v, "full")) r = 0;
  else if (oc_str_ieq(v, "same")) r = 1;
  else if (oc_str_ieq(v, "valid")) r = 2;
  else {
    free(s);
    oc_error("%s: invalid SHAPE type", fn);
  }
  free(s);
  return r;
}

OCB(conv2) {
  OV *a, *b, *o;
  int shape = 0;
  NmMat z;
  OC_BI_PROLOGUE;
  if (nin < 2 || nin > 4) oc_error("Invalid call to conv2");
  if (in[nin - 1]->cls == OC_CHAR) {
    shape = nm_shape_arg(in[nin - 1], "conv2");
    nin--;
  }
  if (nin == 3) {
    /* separable: conv2(v1, v2, M) */
    OV *v1 = in[0], *v2 = in[1], *M = in[2], *c1, *c2;
    NmMat z1;
    OV *t;
    if (!nm_isvec(v1) || !nm_isvec(v2)) oc_error("conv2: arguments must be vectors");
    if (M->cls > OC_UINT64 || oc_ndims(M) > 2) oc_error("conv2: A and B must be 1-D vectors or 2-D matrices");
    c1 = oc_reshape(v1, oc_numel(v1), 1);
    c2 = oc_reshape(v2, 1, oc_numel(v2));
    nm_conv_full(M, c1, &z1);
    t = oc_alloc(OC_DOUBLE, z1.r, z1.c);
    if (z1.im) oc_make_complex(t);
    memcpy(t->re, z1.re, sizeof(double) * (size_t)(z1.r * z1.c));
    if (z1.im) memcpy(t->im, z1.im, sizeof(double) * (size_t)(z1.r * z1.c));
    free(z1.re);
    free(z1.im);
    nm_conv_full(t, c2, &z);
    o = nm_conv_crop(&z, M->r, M->c, oc_numel(v1), oc_numel(v2), shape);
    oc_unref(t);
    oc_unref(c1);
    oc_unref(c2);
    out[0] = o;
    return;
  }
  if (nin != 2) oc_error("Invalid call to conv2");
  a = in[0];
  b = in[1];
  if (a->cls > OC_UINT64 || b->cls > OC_UINT64) oc_error("conv2: A and B must be numeric");
  if (oc_ndims(a) > 2 || oc_ndims(b) > 2) oc_error("conv2: A and B must be 1-D vectors or 2-D matrices");
  nm_conv_full(a, b, &z);
  o = nm_conv_crop(&z, a->r, a->c, b->r, b->c, shape);
  if (a->cls == OC_SINGLE || b->cls == OC_SINGLE) {
    oc_idx k;
    OV *s = oc_convert(o, OC_SINGLE);
    (void)k;
    oc_unref(o);
    o = s;
  }
  out[0] = o;
}

OCB(filter2) {
  OV *b, *x, *rb, *args[3], *r;
  oc_idx i, j, R, C;
  OC_BI_PROLOGUE;
  oc_nargchk("filter2", nin, 2, 3);
  b = in[0];
  x = in[1];
  R = b->r;
  C = b->c;
  rb = oc_alloc(OC_DOUBLE, R, C);
  if (b->im) oc_make_complex(rb);
  for (j = 0; j < C; j++)
    for (i = 0; i < R; i++) {
      rb->re[i + j * R] = b->re[(R - 1 - i) + (C - 1 - j) * R];
      if (b->im) rb->im[i + j * R] = b->im[(R - 1 - i) + (C - 1 - j) * R];
    }
  args[0] = x;
  args[1] = rb;
  args[2] = nin == 3 ? in[2] : oc_str("same");
  r = oc_call_named("conv2", 3, args);
  if (nin < 3) oc_unref(args[2]);
  oc_unref(rb);
  out[0] = r;
}

/* ---------------- bsxfun ---------------- */

OCB(bsxfun) {
  OV *f, *a, *b, *ea, *eb, *res, *args[2], *fh = NULL;
  oc_idx da[OC_MAXDIMS], db[OC_MAXDIMS], dd[OC_MAXDIMS], *ia[OC_MAXDIMS], *ib[OC_MAXDIMS];
  int nd, d;
  OC_BI_PROLOGUE;
  oc_nargchk("bsxfun", nin, 3, 3);
  f = in[0];
  a = in[1];
  b = in[2];
  if (f->cls == OC_CHAR) {
    char *nm = oc_to_cstr(f);
    oc_fn p = oc_lookup_fn(nm);
    if (!p) {
      free(nm);
      oc_error("bsxfun: invalid function name: %s", "?");
    }
    fh = oc_fhandle(p, nm);
    free(nm);
    f = fh;
  } else if (f->cls != OC_FUNC) oc_error("bsxfun: F must be a string or function handle");
  {
    int na = oc_ndims(a), nb = oc_ndims(b);
    nd = na > nb ? na : nb;
    nm_shape(a, da, nd);
    nm_shape(b, db, nd);
  }
  for (d = 0; d < nd; d++) {
    if (da[d] != db[d] && da[d] != 1 && db[d] != 1) {
      char s1[128], s2[128];
      oc_idx t[OC_MAXDIMS];
      int q, n1 = oc_get_dims(a, t);
      size_t l = 0;
      for (q = 0; q < n1; q++) l += (size_t)snprintf(s1 + l, sizeof s1 - l, "%s%lld", q ? "x" : "", (long long)t[q]);
      n1 = oc_get_dims(b, t);
      l = 0;
      for (q = 0; q < n1; q++) l += (size_t)snprintf(s2 + l, sizeof s2 - l, "%s%lld", q ? "x" : "", (long long)t[q]);
      oc_unref(fh);
      oc_error("bsxfun: nonconformant dimensions: %s and %s", s1, s2);
    }
    dd[d] = da[d] == 1 ? db[d] : da[d];
    if (da[d] == 0 || db[d] == 0) dd[d] = 0;
  }
  for (d = 0; d < nd; d++) {
    oc_idx k;
    ia[d] = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(dd[d] ? dd[d] : 1));
    ib[d] = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(dd[d] ? dd[d] : 1));
    for (k = 0; k < dd[d]; k++) {
      ia[d][k] = da[d] == 1 ? 0 : k;
      ib[d][k] = db[d] == 1 ? 0 : k;
    }
  }
  ea = nm_gather(a, nd, ia, dd);
  eb = nm_gather(b, nd, ib, dd);
  for (d = 0; d < nd; d++) {
    free(ia[d]);
    free(ib[d]);
  }
  args[0] = ea;
  args[1] = eb;
  res = NULL;
  oc_call(f, 2, args, 1, &res);
  oc_unref(ea);
  oc_unref(eb);
  oc_unref(fh);
  if (!res) oc_error("bsxfun: function returned no value");
  out[0] = res;
}

/* ---------------- degree-valued inverse trig ---------------- */

static OV *nm_call1(const char *name, OV *x) {
  OV *a[1];
  a[0] = x;
  return oc_call_named(name, 1, a);
}

OCB(asind) {
  OV *t, *u, *v, *k180, *kpi;
  OC_BI_PROLOGUE;
  oc_nargchk("asind", nin, 1, 1);
  t = nm_call1("asin", in[0]);
  k180 = oc_scalar(180);
  kpi = oc_scalar(NM_PI);
  u = oc_binary(OC_OP_EMUL, t, k180);
  v = oc_binary(OC_OP_EDIV, u, kpi);
  oc_unref(t); oc_unref(u); oc_unref(k180); oc_unref(kpi);
  out[0] = v;
}
OCB(acosd) {
  OV *t, *u, *v, *k180, *kpi;
  OC_BI_PROLOGUE;
  oc_nargchk("acosd", nin, 1, 1);
  t = nm_call1("acos", in[0]);
  k180 = oc_scalar(180);
  kpi = oc_scalar(NM_PI);
  u = oc_binary(OC_OP_EMUL, t, k180);
  v = oc_binary(OC_OP_EDIV, u, kpi);
  oc_unref(t); oc_unref(u); oc_unref(k180); oc_unref(kpi);
  out[0] = v;
}
OCB(atand) {
  OV *t, *u, *v, *k180, *kpi;
  OC_BI_PROLOGUE;
  oc_nargchk("atand", nin, 1, 1);
  t = nm_call1("atan", in[0]);
  k180 = oc_scalar(180);
  kpi = oc_scalar(NM_PI);
  u = oc_binary(OC_OP_EDIV, k180, kpi);
  v = oc_binary(OC_OP_EMUL, u, t);
  oc_unref(t); oc_unref(u); oc_unref(k180); oc_unref(kpi);
  out[0] = v;
}

/* ================================================================== */
/* Piecewise polynomials, spline, pchip, interp2                       */
/* ================================================================== */


static double nm_na(void) {
  static double na_val;
  static int have = 0;
  if (!have) {
    OV *r = oc_call_named("NA", 0, NULL);
    na_val = r->re[0];
    oc_unref(r);
    have = 1;
  }
  return na_val;
}

/* interval index 0..n-2 of v in the ascending breaks x[0..n-1], leftmost/rightmost intervals extended */
static oc_idx nm_interval(const double *x, oc_idx n, double v) {
  oc_idx lo = 0, hi = n;
  if (n < 2) return 0;
  while (lo < hi) {
    oc_idx mid = (lo + hi) / 2;
    if (v < x[mid]) hi = mid;
    else lo = mid + 1;
  }
  /* lo = count of breaks <= v */
  if (lo < 1) lo = 1;
  if (lo > n - 1) lo = n - 1;
  return lo - 1;
}

static OV *nm_mkpp_struct(const double *breaks, oc_idx nb, const double *coefs, oc_idx pieces_times_D, oc_idx order, int dnd, const oc_idx *dvec) {
  OV *s = oc_struct_new(1, 1), *c, *b;
  oc_idx i, D = 1, pieces;
  for (i = 0; i < dnd; i++) D *= dvec[i];
  pieces = nb - 1;
  b = oc_alloc(OC_DOUBLE, 1, nb);
  memcpy(b->re, breaks, sizeof(double) * (size_t)nb);
  c = oc_alloc(OC_DOUBLE, pieces_times_D, order);
  memcpy(c->re, coefs, sizeof(double) * (size_t)(pieces_times_D * order));
  oc_struct_set(s, 0, "form", oc_str("pp"));
  oc_struct_set(s, 0, "breaks", b);
  oc_struct_set(s, 0, "coefs", c);
  oc_struct_set(s, 0, "pieces", oc_scalar((double)pieces));
  oc_struct_set(s, 0, "order", oc_scalar((double)order));
  if (dnd <= 1) oc_struct_set(s, 0, "dim", oc_scalar(dnd == 1 ? (double)dvec[0] : 1.0));
  else {
    OV *d = oc_alloc(OC_DOUBLE, 1, dnd);
    for (i = 0; i < dnd; i++) d->re[i] = (double)dvec[i];
    oc_struct_set(s, 0, "dim", d);
  }
  return s;
}

OCB(mkpp) {
  OV *br, *cf, *s, *dimv = NULL;
  oc_idx len, order_total, order, D = 1, i;
  OC_BI_PROLOGUE;
  oc_nargchk("mkpp", nin, 2, 3);
  br = in[0];
  cf = in[1];
  if (!(nm_isvec(br) || (br->r == 1 && br->c == 1))) oc_error("mkpp: BREAKS must be a vector");
  if (oc_numel(br) < 2) oc_error("mkpp: BREAKS must have at least one interval");
  nm_req_real_num(br, "mkpp");
  len = oc_numel(br) - 1;
  order_total = oc_numel(cf);
  if (nin == 3) {
    dimv = in[2];
    for (i = 0; i < oc_numel(dimv); i++) D *= (oc_idx)dimv->re[i];
  }
  if (order_total % len != 0 || (D && (order_total / len) % D != 0)) {
    oc_error("reshape: can't reshape %s array to %lldx%lld array", oc_dims_str(cf), (long long)(len * D),
             (long long)(D ? order_total / len / D : 0));
  }
  order = order_total / len / (D ? D : 1);
  {
    OV *fc = oc_sp_full(cf);
    oc_idx dv[OC_MAXDIMS];
    int dn = 0;
    if (dimv)
      for (i = 0; i < oc_numel(dimv) && i < OC_MAXDIMS; i++) dv[dn++] = (oc_idx)dimv->re[i];
    else dv[dn++] = 1;
    if (!dimv) {
      s = nm_mkpp_struct(br->re, len + 1, fc->re, len, order, 0, dv);
    } else s = nm_mkpp_struct(br->re, len + 1, fc->re, len * D, order, dn, dv);
    oc_unref(fc);
  }
  out[0] = s;
}

static int nm_is_pp(const OV *pp) {
  return pp->cls == OC_STRUCT && oc_numel(pp) == 1 && oc_struct_findfield(pp, "form") >= 0 && oc_str_eq(oc_struct_get(pp, 0, "form"), "pp");
}

OCB(unmkpp) {
  OV *pp;
  OC_BI_PROLOGUE;
  oc_nargchk("unmkpp", nin, 1, 1);
  pp = in[0];
  if (!nm_is_pp(pp)) oc_error("unmkpp: PP must be a piecewise polynomial structure");
  out[0] = oc_ref(oc_struct_get(pp, 0, "breaks"));
  if (nout > 1) out[1] = oc_ref(oc_struct_get(pp, 0, "coefs"));
  if (nout > 2) out[2] = oc_ref(oc_struct_get(pp, 0, "pieces"));
  if (nout > 3) out[3] = oc_ref(oc_struct_get(pp, 0, "order"));
  if (nout > 4) out[4] = oc_ref(oc_struct_get(pp, 0, "dim"));
}

/* evaluate pp-form (breaks x[0..n], D series, coefficient matrix P (n*D) x k) at m points */
static void nm_pp_eval(const double *x, oc_idx n, const double *P, oc_idx k, oc_idx D, const double *xi, oc_idx m, double *yi /* D x m */) {
  oc_idx q, s, c;
  oc_idx rows = n * D;
  for (q = 0; q < m; q++) {
    oc_idx idx = nm_interval(x, n + 1, xi[q]);
    double dx = xi[q] - x[idx];
    for (s = 0; s < D; s++) {
      double y = P[(s + idx * D)];
      for (c = 1; c < k; c++) y = y * dx + P[(s + idx * D) + c * rows];
      yi[s + q * D] = y;
    }
  }
}

static OV *nm_ppval(const OV *pp, const OV *xi) {
  const OV *bv = oc_struct_get(pp, 0, "breaks"), *cv = oc_struct_get(pp, 0, "coefs"), *dv = oc_struct_get(pp, 0, "dim");
  oc_idx n = (oc_idx)oc_struct_get(pp, 0, "pieces")->re[0], k = (oc_idx)oc_struct_get(pp, 0, "order")->re[0], D = 1, m = oc_numel(xi), i;
  oc_idx od[OC_MAXDIMS];
  int ond = 0, nd = (int)oc_numel(dv), isv = nm_isvec(xi) || (xi->r == 1 && xi->c == 1);
  OV *o;
  nm_req_real_num(xi, "ppval");
  for (i = 0; i < nd; i++) D *= (oc_idx)dv->re[i];
  if (D != 1 || nd > 1 || (oc_idx)dv->re[0] != 1) {
    for (i = 0; i < nd; i++) od[ond++] = (oc_idx)dv->re[i];
    if (isv) od[ond++] = m;
    else {
      oc_idx sd[OC_MAXDIMS];
      int sn = nm_shape(xi, sd, 2), q;
      for (q = 0; q < sn; q++) od[ond++] = sd[q];
    }
  } else {
    ond = nm_shape(xi, od, 2);
  }
  o = nm_alloc_dims(OC_DOUBLE, ond, od);
  nm_pp_eval(bv->re, n, cv->re, k, D, xi->re, m, o->re);
  return o;
}

OCB(ppval) {
  OC_BI_PROLOGUE;
  oc_nargchk("ppval", nin, 2, 2);
  if (!nm_is_pp(in[0])) oc_error("ppval: first argument must be a pp-form structure");
  out[0] = nm_ppval(in[0], in[1]);
}

/* ---------------- tridiagonal solver (LAPACK dgtsv algorithm) ---------------- */
static void nm_gtsv(oc_idx n, double *dl, double *d, double *du, double *b, oc_idx nrhs) {
  oc_idx i, j;
  if (n == 0) return;
  for (i = 0; i < n - 1; i++) {
    if (fabs(d[i]) >= fabs(dl[i])) {
      if (d[i] != 0) {
        double fact = dl[i] / d[i];
        d[i + 1] -= fact * du[i];
        for (j = 0; j < nrhs; j++) b[i + 1 + j * n] -= fact * b[i + j * n];
      }
      if (i < n - 2) dl[i] = 0;
    } else {
      double fact = d[i] / dl[i], temp;
      d[i] = dl[i];
      temp = d[i + 1];
      d[i + 1] = du[i] - fact * temp;
      if (i < n - 2) {
        dl[i] = du[i + 1];
        du[i + 1] = -fact * dl[i];
      }
      du[i] = temp;
      for (j = 0; j < nrhs; j++) {
        double t = b[i + j * n];
        b[i + j * n] = b[i + 1 + j * n];
        b[i + 1 + j * n] = t - fact * b[i + 1 + j * n];
      }
    }
  }
  for (j = 0; j < nrhs; j++) {
    double *bj = b + j * n;
    bj[n - 1] /= d[n - 1];
    if (n > 1) bj[n - 2] = (bj[n - 2] - du[n - 2] * bj[n - 1]) / d[n - 2];
    for (i = n - 3; i >= 0; i--) bj[i] = (bj[i] - du[i] * bj[i + 1] - dl[i] * bj[i + 2]) / d[i];
  }
}

/* ---------------- spline ---------------- */

/* Cubic spline coefficients for m series stored in a (n x m, column-major). x has n sorted points.
 * complete: dfs/dfe (m each) end slopes. Output: breaks (nb), coefs (pieces*m rows, order cols). */
static void nm_spline_coefs(const double *x, oc_idx n, const double *a, oc_idx m, int complete, const double *dfs, const double *dfe,
                            double **breaks, oc_idx *nb, double **coefs, oc_idx *order) {
  oc_idx i, s, np = n - 1;
  double *h = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  double *b, *c, *d, *A = (double *)oc_malloc(sizeof(double) * (size_t)(n * m ? n * m : 1));
  for (i = 0; i < n - 1; i++) h[i] = x[i + 1] - x[i];
  memcpy(A, a, sizeof(double) * (size_t)(n * m));
#define AA(i, s) A[(i) + (s) * n]
  if (complete && n == 2) {
    double *cf = (double *)oc_malloc(sizeof(double) * (size_t)(m * 4));
    double hh = x[1] - x[0];
    for (s = 0; s < m; s++) {
      double dd = (dfs[s] + dfe[s]) / (hh * hh) + 2 * (AA(0, s) - AA(1, s)) / (hh * hh * hh);
      double cc = (-2 * dfs[s] - dfe[s]) / hh - 3 * (AA(0, s) - AA(1, s)) / (hh * hh);
      cf[s] = dd;
      cf[s + m] = cc;
      cf[s + 2 * m] = dfs[s];
      cf[s + 3 * m] = AA(0, s);
    }
    *breaks = (double *)oc_malloc(sizeof(double) * 2);
    (*breaks)[0] = x[0];
    (*breaks)[1] = x[1];
    *nb = 2;
    *coefs = cf;
    *order = 4;
    free(h); free(A);
    return;
  }
  if (!complete && n == 2) {
    double *cf = (double *)oc_malloc(sizeof(double) * (size_t)(m * 2));
    for (s = 0; s < m; s++) {
      cf[s] = (AA(1, s) - AA(0, s)) / (x[1] - x[0]);
      cf[s + m] = AA(0, s);
    }
    *breaks = (double *)oc_malloc(sizeof(double) * 2);
    (*breaks)[0] = x[0];
    (*breaks)[1] = x[1];
    *nb = 2;
    *coefs = cf;
    *order = 2;
    free(h); free(A);
    return;
  }
  if (!complete && n == 3) {
    double *cf = (double *)oc_malloc(sizeof(double) * (size_t)(m * 3));
    for (s = 0; s < m; s++) {
      double cc = (AA(0, s) - AA(2, s)) / ((x[2] - x[0]) * (x[1] - x[2])) + (AA(1, s) - AA(0, s)) / ((x[1] - x[0]) * (x[1] - x[2]));
      double bb = (AA(1, s) - AA(0, s)) * (x[2] - x[0]) / ((x[1] - x[0]) * (x[2] - x[1])) +
                  (AA(0, s) - AA(2, s)) * (x[1] - x[0]) / ((x[2] - x[0]) * (x[2] - x[1]));
      cf[s] = cc;
      cf[s + m] = bb;
      cf[s + 2 * m] = AA(0, s);
    }
    *breaks = (double *)oc_malloc(sizeof(double) * 2);
    (*breaks)[0] = x[0] < x[2] ? x[0] : x[2];
    (*breaks)[1] = x[0] > x[2] ? x[0] : x[2];
    /* min/max of x as in the reference (x is sorted so these are the end points) */
    (*breaks)[0] = x[0];
    (*breaks)[1] = x[2];
    *nb = 2;
    *coefs = cf;
    *order = 3;
    free(h); free(A);
    return;
  }
  b = (double *)oc_calloc((size_t)(n * m), sizeof(double));
  c = (double *)oc_calloc((size_t)(n * m), sizeof(double));
  d = (double *)oc_calloc((size_t)(n * m), sizeof(double));
  if (complete) {
    double *dl = (double *)oc_malloc(sizeof(double) * (size_t)n), *dg = (double *)oc_malloc(sizeof(double) * (size_t)n),
           *du = (double *)oc_malloc(sizeof(double) * (size_t)n), *g = (double *)oc_malloc(sizeof(double) * (size_t)(n * m));
    for (s = 0; s < m; s++) {
      g[0 + s * n] = (AA(1, s) - AA(0, s)) / h[0] - dfs[s];
      for (i = 1; i < n - 1; i++) g[i + s * n] = (AA(i + 1, s) - AA(i, s)) / h[i] - (AA(i, s) - AA(i - 1, s)) / h[i - 1];
      g[(n - 1) + s * n] = dfe[s] - (AA(n - 1, s) - AA(n - 2, s)) / h[n - 2];
      for (i = 0; i < n; i++) g[i + s * n] /= 2;
    }
    for (i = 0; i < n - 1; i++) dl[i] = h[i] / 6;
    dg[0] = h[0] / 3;
    for (i = 1; i < n - 1; i++) dg[i] = (h[i - 1] + h[i]) / 3;
    dg[n - 1] = h[n - 2] / 3;
    for (i = 0; i < n - 1; i++) du[i] = h[i] / 6;
    nm_gtsv(n, dl, dg, du, g, m);
    for (s = 0; s < m; s++)
      for (i = 0; i < n; i++) c[i + s * n] = g[i + s * n];
    free(dl); free(dg); free(du); free(g);
    for (s = 0; s < m; s++)
      for (i = 0; i < n - 1; i++) {
        b[i + s * n] = (AA(i + 1, s) - AA(i, s)) / h[i] - h[i] / 3 * (c[(i + 1) + s * n] + 2 * c[i + s * n]);
        d[i + s * n] = (c[(i + 1) + s * n] - c[i + s * n]) / (3 * h[i]);
      }
  } else {
    oc_idx nn = n - 2;
    double *g = (double *)oc_calloc((size_t)(nn * m), sizeof(double)), *dl = (double *)oc_malloc(sizeof(double) * (size_t)(nn + 1)),
           *dg = (double *)oc_malloc(sizeof(double) * (size_t)(nn + 1)), *du = (double *)oc_malloc(sizeof(double) * (size_t)(nn + 1));
    for (s = 0; s < m; s++) {
      g[0 + s * nn] = 3 / (h[0] + h[1]) * (AA(2, s) - AA(1, s) - h[1] / h[0] * (AA(1, s) - AA(0, s)));
      g[(nn - 1) + s * nn] = 3 / (h[n - 2] + h[n - 3]) * (h[n - 3] / h[n - 2] * (AA(n - 1, s) - AA(n - 2, s)) - (AA(n - 2, s) - AA(n - 3, s)));
      if (n > 4)
        for (i = 1; i <= n - 4; i++)
          /* g(2:n-3) = 3*diff(a(3:n-1))./h(3:n-2) - 3*diff(a(2:n-2))./h(2:n-3) (1-based) */
          g[i + s * nn] = 3 * (AA(i + 2, s) - AA(i + 1, s)) / h[i + 1] - 3 * (AA(i + 1, s) - AA(i, s)) / h[i];
    }
    if (n > 4) {
      for (i = 0; i < nn; i++) dg[i] = 2 * (h[i] + h[i + 1]);
      dg[0] -= h[0];
      dg[nn - 1] -= h[n - 2];
      for (i = 0; i < nn - 1; i++) {
        dl[i] = h[i + 1];
        du[i] = h[i + 1];
      }
      du[0] -= h[0];
      dl[nn - 2] -= h[n - 2];
    } else { /* n == 4 */
      dg[0] = h[0] + 2 * h[1];
      dg[1] = 2 * h[1] + h[2];
      dl[0] = h[1] - h[2];
      du[0] = h[1] - h[0];
    }
    nm_gtsv(nn, dl, dg, du, g, m);
    for (s = 0; s < m; s++) {
      for (i = 0; i < nn; i++) c[(i + 1) + s * n] = g[i + s * nn];
      c[0 + s * n] = c[1 + s * n] + h[0] / h[1] * (c[1 + s * n] - c[2 + s * n]);
      c[(n - 1) + s * n] = c[(n - 2) + s * n] + h[n - 2] / h[n - 3] * (c[(n - 2) + s * n] - c[(n - 3) + s * n]);
      for (i = 0; i < n - 1; i++) {
        b[i + s * n] = (AA(i + 1, s) - AA(i, s)) / h[i] - h[i] / 3 * (c[(i + 1) + s * n] + 2 * c[i + s * n]);
        d[i + s * n] = (c[(i + 1) + s * n] - c[i + s * n]) / (3 * h[i]);
      }
    }
    free(g); free(dl); free(dg); free(du);
  }
  {
    double *cf = (double *)oc_malloc(sizeof(double) * (size_t)(np * m * 4));
    for (s = 0; s < m; s++)
      for (i = 0; i < np; i++) {
        oc_idx row = s + i * m;
        cf[row] = d[i + s * n];
        cf[row + np * m] = c[i + s * n];
        cf[row + 2 * np * m] = b[i + s * n];
        cf[row + 3 * np * m] = AA(i, s);
      }
    *breaks = (double *)oc_malloc(sizeof(double) * (size_t)n);
    memcpy(*breaks, x, sizeof(double) * (size_t)n);
    *nb = n;
    *coefs = cf;
    *order = 4;
  }
#undef AA
  free(h); free(A); free(b); free(c); free(d);
}

typedef struct {
  double a;
  oc_idx i;
} NmSortX;
static int nm_cmp_sx(const void *p, const void *q) {
  const NmSortX *a = (const NmSortX *)p, *b = (const NmSortX *)q;
  if (a->a < b->a) return -1;
  if (a->a > b->a) return 1;
  return a->i < b->i ? -1 : a->i > b->i;
}

/* spline of one series (valid points only) evaluated at points: used to fill NaN data */
static void nm_spline_fill(const double *x, const double *y, oc_idx n, const double *xq, oc_idx nq, double *res) {
  double *br, *cf;
  oc_idx nb, ord;
  if (n < 2) {
    oc_idx q;
    for (q = 0; q < nq; q++) res[q] = NAN;
    return;
  }
  nm_spline_coefs(x, n, y, 1, 0, NULL, NULL, &br, &nb, &cf, &ord);
  nm_pp_eval(br, nb - 1, cf, ord, 1, xq, nq, res);
  free(br);
  free(cf);
}

OCBC(spline, OC_C_ANY) {
  OV *xv, *yv, *res;
  oc_idx n, m, szy[OC_MAXDIMS], i, s, ordv;
  int ndy, nbpts = 0, complete = 0, dnd = 0;
  oc_idx dvec[OC_MAXDIMS];
  double *x, *a, *dfs = NULL, *dfe = NULL, *br, *cf;
  oc_idx nb;
  OC_BI_PROLOGUE;
  oc_nargchk("spline", nin, 2, 3);
  xv = in[0];
  yv = in[1];
  nm_req_real_num(xv, "spline");
  nm_req_real_num(yv, "spline");
  n = oc_numel(xv);
  if (n < 2) oc_error("spline: requires at least 2 points");
  ndy = nm_shape(yv, szy, 2);
  /* orient so that a is n x m (points down the columns) */
  {
    oc_idx pts;
    int ptsdim = -1;
    if (ndy == 2 && (szy[0] == n || szy[1] == n || szy[0] == n + 2 || szy[1] == n + 2)) {
      if (szy[1] == n || szy[1] == n + 2) {
        ptsdim = 1; /* rows are series */
        pts = szy[1];
        m = szy[0];
        dvec[0] = szy[0];
        dnd = 1;
      } else {
        ptsdim = 0;
        pts = szy[0];
        m = szy[1];
        dvec[0] = szy[1];
        dnd = 1;
      }
    } else {
      pts = szy[ndy - 1];
      m = 1;
      for (i = 0; i < ndy - 1; i++) {
        m *= szy[i];
        dvec[dnd++] = szy[i];
      }
      ptsdim = 2;
    }
    nbpts = (int)pts;
    a = (double *)oc_malloc(sizeof(double) * (size_t)(pts * m ? pts * m : 1));
    for (s = 0; s < m; s++)
      for (i = 0; i < pts; i++) {
        if (ptsdim == 1) a[i + s * pts] = yv->re[s + i * m];
        else a[i + s * pts] = yv->re[i + s * pts];
      }
    if (dnd == 1 && ptsdim != 2 && m == 1) dvec[0] = 1;
  }
  if (nbpts == n + 2) complete = 1;
  else if (nbpts != n) {
    free(a);
    oc_error("spline: first dimension of Y must match the number of X points");
  }
  x = (double *)oc_malloc(sizeof(double) * (size_t)n);
  for (i = 0; i < n; i++) x[i] = xv->re[i];
  /* NaN data: refill from a spline through the valid points */
  for (s = 0; s < m; s++) {
    oc_idx pts = nbpts, nv = 0, q;
    int anynan = 0;
    if (complete) continue;
    for (i = 0; i < pts; i++)
      if (a[i + s * pts] != a[i + s * pts]) anynan = 1;
    if (!anynan) continue;
    {
      double *vx = (double *)oc_malloc(sizeof(double) * (size_t)pts), *vy = (double *)oc_malloc(sizeof(double) * (size_t)pts),
             *qx = (double *)oc_malloc(sizeof(double) * (size_t)pts), *qr = (double *)oc_malloc(sizeof(double) * (size_t)pts);
      oc_idx nq = 0;
      for (i = 0; i < pts; i++) {
        if (a[i + s * pts] == a[i + s * pts]) {
          vx[nv] = x[i];
          vy[nv++] = a[i + s * pts];
        } else qx[nq++] = x[i];
      }
      /* sort valid points */
      {
        NmSortX *sx = (NmSortX *)oc_malloc(sizeof(NmSortX) * (size_t)(nv ? nv : 1));
        double *tx = (double *)oc_malloc(sizeof(double) * (size_t)(nv ? nv : 1)), *ty = (double *)oc_malloc(sizeof(double) * (size_t)(nv ? nv : 1));
        for (q = 0; q < nv; q++) {
          sx[q].a = vx[q];
          sx[q].i = q;
        }
        qsort(sx, (size_t)nv, sizeof(NmSortX), nm_cmp_sx);
        for (q = 0; q < nv; q++) {
          tx[q] = vx[sx[q].i];
          ty[q] = vy[sx[q].i];
        }
        nm_spline_fill(tx, ty, nv, qx, nq, qr);
        free(sx); free(tx); free(ty);
      }
      nq = 0;
      for (i = 0; i < pts; i++)
        if (a[i + s * pts] != a[i + s * pts]) a[i + s * pts] = qr[nq++];
      free(vx); free(vy); free(qx); free(qr);
    }
  }
  if (complete) {
    oc_idx pts = nbpts;
    double *a2 = (double *)oc_malloc(sizeof(double) * (size_t)(n * m));
    dfs = (double *)oc_malloc(sizeof(double) * (size_t)m);
    dfe = (double *)oc_malloc(sizeof(double) * (size_t)m);
    for (s = 0; s < m; s++) {
      dfs[s] = a[0 + s * pts];
      dfe[s] = a[(pts - 1) + s * pts];
      for (i = 0; i < n; i++) a2[i + s * n] = a[(i + 1) + s * pts];
    }
    free(a);
    a = a2;
  }
  /* sort x */
  {
    int sorted = 1;
    for (i = 1; i < n; i++)
      if (x[i] < x[i - 1]) sorted = 0;
    if (!sorted) {
      NmSortX *sx = (NmSortX *)oc_malloc(sizeof(NmSortX) * (size_t)n);
      double *tx = (double *)oc_malloc(sizeof(double) * (size_t)n), *ta = (double *)oc_malloc(sizeof(double) * (size_t)(n * m));
      for (i = 0; i < n; i++) {
        sx[i].a = x[i];
        sx[i].i = i;
      }
      qsort(sx, (size_t)n, sizeof(NmSortX), nm_cmp_sx);
      for (i = 0; i < n; i++) {
        tx[i] = x[sx[i].i];
        for (s = 0; s < m; s++) ta[i + s * n] = a[sx[i].i + s * n];
      }
      free(x); free(a); free(sx);
      x = tx;
      a = ta;
    }
  }
  /* Duplicate x values are NOT an error in Octave: they divide by zero
   * in the coefficient computation, yielding non-finite coefs and NaN
   * ppval results. Let that propagate. */
  nm_spline_coefs(x, n, a, m, complete, dfs, dfe, &br, &nb, &cf, &ordv);
  {
    oc_idx np = nb - 1;
    OV *pp = nm_mkpp_struct(br, nb, cf, np * m, ordv, dnd, dvec);
    if (nin == 3) {
      res = nm_ppval(pp, in[2]);
      oc_unref(pp);
    } else res = pp;
  }
  free(br); free(cf); free(x); free(a); free(dfs); free(dfe);
  out[0] = res;
}

/* ---------------- pchip ---------------- */

static double nm_pchst(double a, double b) { return (a == 0 || b == 0) ? 0 : ((a < 0) == (b < 0) ? 1 : -1); }

/* derivative estimates (Fritsch-Carlson as in SLATEC PCHIM) for one series f[0..n-1] */
static void nm_pchim(const double *x, const double *f, oc_idx n, double *d) {
  oc_idx i;
  double h1, h2, del1, del2, hsum, w1, w2, dmax, dmin, drat1, drat2, hsumt3;
  if (n < 2) return;
  h1 = x[1] - x[0];
  del1 = (f[1] - f[0]) / h1;
  if (n == 2) {
    d[0] = d[1] = del1;
    return;
  }
  h2 = x[2] - x[1];
  del2 = (f[2] - f[1]) / h2;
  hsum = h1 + h2;
  w1 = (h1 + hsum) / hsum;
  w2 = -h1 / hsum;
  d[0] = w1 * del1 + w2 * del2;
  if (nm_pchst(d[0], del1) <= 0) d[0] = 0;
  else if (nm_pchst(del1, del2) < 0) {
    dmax = 3 * del1;
    if (fabs(d[0]) > fabs(dmax)) d[0] = dmax;
  }
  for (i = 1; i < n - 1; i++) {
    if (i > 1) {
      h1 = h2;
      h2 = x[i + 1] - x[i];
      hsum = h1 + h2;
      del1 = del2;
      del2 = (f[i + 1] - f[i]) / h2;
    }
    d[i] = 0;
    if (nm_pchst(del1, del2) > 0) {
      hsumt3 = hsum + hsum + hsum;
      w1 = (hsum + h1) / hsumt3;
      w2 = (hsum + h2) / hsumt3;
      dmax = fmax(fabs(del1), fabs(del2));
      dmin = fmin(fabs(del1), fabs(del2));
      drat1 = del1 / dmax;
      drat2 = del2 / dmax;
      d[i] = dmin / (w1 * drat1 + w2 * drat2);
    }
  }
  w1 = -h2 / hsum;
  w2 = (h2 + hsum) / hsum;
  d[n - 1] = w1 * del1 + w2 * del2;
  if (nm_pchst(d[n - 1], del2) <= 0) d[n - 1] = 0;
  else if (nm_pchst(del1, del2) < 0) {
    dmax = 3 * del2;
    if (fabs(d[n - 1]) > fabs(dmax)) d[n - 1] = dmax;
  }
}

OCBC(pchip, OC_C_ANY) {
  OV *xv, *yv, *res;
  oc_idx n, m, szy[OC_MAXDIMS], i, s, nd2;
  int ndy, dnd = 0, rev = 0;
  oc_idx dvec[OC_MAXDIMS];
  double *x, *Y, *d, *cf;
  OC_BI_PROLOGUE;
  oc_nargchk("pchip", nin, 2, 3);
  xv = in[0];
  yv = in[1];
  nm_req_real_num(xv, "pchip");
  nm_req_real_num(yv, "pchip");
  n = oc_numel(xv);
  ndy = nm_shape(yv, szy, 2);
  if (nm_isvec(yv) || oc_numel(yv) == 1) {
    if (oc_numel(yv) != n) oc_error("pchip: length of X and Y must match");
    m = 1;
    dvec[0] = 1;
    dnd = 1;
  } else {
    if (szy[ndy - 1] != n) oc_error("pchip: length of X and last dimension of Y must match");
    m = 1;
    for (i = 0; i < ndy - 1; i++) {
      m *= szy[i];
      dvec[dnd++] = szy[i];
    }
  }
  x = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) x[i] = xv->re[i];
  Y = (double *)oc_malloc(sizeof(double) * (size_t)(n * m ? n * m : 1));
  /* Y as m rows x n cols (series in rows), as in the reference */
  for (s = 0; s < m; s++)
    for (i = 0; i < n; i++) Y[s + i * m] = (nm_isvec(yv) || oc_numel(yv) == 1) ? yv->re[i] : yv->re[s + i * m];
  {
    int alln = 1, anyle = 0;
    for (i = 0; i + 1 < n; i++) {
      double h = x[i + 1] - x[i];
      if (!(h < 0)) alln = 0;
      if (h <= 0) anyle = 1;
    }
    if (n > 1 && alln) {
      double *tx = (double *)oc_malloc(sizeof(double) * (size_t)n), *tY = (double *)oc_malloc(sizeof(double) * (size_t)(n * m));
      for (i = 0; i < n; i++) {
        tx[i] = x[n - 1 - i];
        for (s = 0; s < m; s++) tY[s + i * m] = Y[s + (n - 1 - i) * m];
      }
      free(x); free(Y);
      x = tx;
      Y = tY;
      rev = 1;
    } else if (anyle) {
      free(x); free(Y);
      oc_error("pchip: X must be strictly monotonic");
    }
  }
  (void)rev;
  if (n < 2) {
    free(x); free(Y);
    oc_error("pchip: requires at least 2 points");
  }
  d = (double *)oc_malloc(sizeof(double) * (size_t)(n * m));
  nd2 = n - 1;
  cf = (double *)oc_malloc(sizeof(double) * (size_t)(nd2 * m * 4));
  {
    double *f = (double *)oc_malloc(sizeof(double) * (size_t)n), *dd = (double *)oc_malloc(sizeof(double) * (size_t)n);
    for (s = 0; s < m; s++) {
      for (i = 0; i < n; i++) f[i] = Y[s + i * m];
      nm_pchim(x, f, n, dd);
      for (i = 0; i < n; i++) d[s + i * m] = dd[i];
      for (i = 0; i < nd2; i++) {
        double h = x[i + 1] - x[i], delta = (f[i + 1] - f[i]) / h;
        double del1 = (dd[i] - delta) / h, del2 = (dd[i + 1] - delta) / h;
        double c3 = del1 + del2, c2 = -c3 - del1;
        c3 /= h;
        cf[(s + i * m)] = c3;
        cf[(s + i * m) + nd2 * m] = c2;
        cf[(s + i * m) + 2 * nd2 * m] = dd[i];
        cf[(s + i * m) + 3 * nd2 * m] = f[i];
      }
    }
    free(f); free(dd);
  }
  {
    OV *pp = nm_mkpp_struct(x, n, cf, nd2 * m, 4, dnd, dvec);
    if (nin == 3) {
      res = nm_ppval(pp, in[2]);
      oc_unref(pp);
    } else res = pp;
  }
  free(x); free(Y); free(d); free(cf);
  out[0] = res;
}

/* ---------------- interp2 ---------------- */

static oc_idx nm_lookup_l(const double *x, oc_idx n, double v) {
  oc_idx lo = 0, hi = n;
  while (lo < hi) {
    oc_idx mid = (lo + hi) / 2;
    if (v < x[mid]) hi = mid;
    else lo = mid + 1;
  }
  return lo < 1 ? 1 : lo; /* 1-based */
}

static double nm_cubic_k(double h) {
  double a = fabs(h), a2 = a * a, a3 = a2 * a;
  int a01 = a <= 1, a12 = a <= 2 && !a01;
  return (1.5 * a3 - 2.5 * a2 + 1) * a01 + (-0.5 * a3 + 2.5 * a2 - 4 * a + 2) * a12;
}

/* pchip derivatives of every row (dim == 2) or column (dim == 1) of a zr x zc matrix */
static double *nm_pchip_deriv_mat(const double *x, const double *Z, oc_idx zr, oc_idx zc, int dim) {
  double *D = (double *)oc_malloc(sizeof(double) * (size_t)(zr * zc ? zr * zc : 1));
  oc_idx i, j;
  if (dim == 2) {
    double *f = (double *)oc_malloc(sizeof(double) * (size_t)zc), *d = (double *)oc_malloc(sizeof(double) * (size_t)zc);
    for (i = 0; i < zr; i++) {
      for (j = 0; j < zc; j++) f[j] = Z[i + j * zr];
      nm_pchim(x, f, zc, d);
      for (j = 0; j < zc; j++) D[i + j * zr] = d[j];
    }
    free(f); free(d);
  } else {
    for (j = 0; j < zc; j++) nm_pchim(x, Z + j * zr, zr, D + j * zr);
  }
  return D;
}

static int nm_match_method(const OV *v, const char *const *names, int nnames) {
  char *s = oc_to_cstr(v);
  size_t l = strlen(s);
  int k, hit = -1;
  for (k = 0; k < nnames; k++) {
    if (strlen(names[k]) >= l && !strncmp(names[k], s, l)) {
      if (!strcmp(names[k], s)) {
        hit = k;
        break;
      }
      if (hit < 0) hit = k;
    }
  }
  free(s);
  return hit;
}

static int nm_issorted_strict_desc(const double *x, oc_idx n, int *anyle) {
  oc_idx i;
  int alld = n > 1;
  *anyle = 0;
  for (i = 0; i + 1 < n; i++) {
    double d = x[i + 1] - x[i];
    if (!(d < 0)) alld = 0;
    if (d <= 0) *anyle = 1;
  }
  return alld;
}

OCBC(interp2, OC_C_ANY) {
  static const char *const methods[] = {"nearest", "linear", "pchip", "cubic", "spline"};
  OV *Z = NULL, *X = NULL, *Y = NULL, *XI = NULL, *YI = NULL, *Zf, *o = NULL;
  int nargs = nin, method = 1, have_extrap = 0, i;
  double extrap = 0, *xs, *ys, *Zd;
  oc_idx zr, zc, n, k, j;
  OV *tmpXI = NULL, *tmpYI = NULL;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 7) oc_error("Invalid call to interp2");
  if (nargs > 1 && in[nargs - 2]->cls == OC_CHAR) {
    if (in[nargs - 1]->cls > OC_UINT64 || oc_numel(in[nargs - 1]) != 1) oc_error("interp2: EXTRAP must be a numeric scalar");
    extrap = in[nargs - 1]->re[0];
    have_extrap = 1;
    {
      OV *mv = in[nargs - 2];
      char *ms = oc_to_cstr(mv);
      OV *m2 = oc_str(ms[0] == '*' ? ms + 1 : ms);
      method = nm_match_method(m2, methods, 5);
      free(ms);
      if (method < 0) {
        oc_unref(m2);
        oc_error("validatestring: '%s' does not match any valid string:\nnearest\nlinear\npchip\ncubic\nspline", "?");
      }
      oc_unref(m2);
    }
    nargs -= 2;
  } else if (in[nargs - 1]->cls == OC_CHAR) {
    char *ms = oc_to_cstr(in[nargs - 1]);
    OV *m2 = oc_str(ms[0] == '*' ? ms + 1 : ms);
    method = nm_match_method(m2, methods, 5);
    if (method < 0) {
      char *q = oc_strdup(ms);
      free(ms);
      oc_unref(m2);
      oc_error("validatestring: '%s' does not match any valid string:\nnearest\nlinear\npchip\ncubic\nspline", q);
    }
    free(ms);
    oc_unref(m2);
    nargs -= 1;
  }
  switch (nargs) {
  case 1: Z = in[0]; break;
  case 2: Z = in[0]; break;
  case 3: Z = in[0]; XI = in[1]; YI = in[2]; break;
  case 5: X = in[0]; Y = in[1]; Z = in[2]; XI = in[3]; YI = in[4]; break;
  default: oc_error("Invalid call to interp2");
  }
  if (Z->cls > OC_UINT64 || nm_isvec(Z) || oc_ndims(Z) > 2) oc_error("interp2: Z must be a numeric 2-D matrix");
  Zf = oc_sp_full(Z);
  zr = Zf->r;
  zc = Zf->c;
  if (nargs <= 2) {
    double p = 1;
    if (nargs == 2) {
      double nv = oc_to_double(in[1], "interp2");
      if (!(nv >= 0 && nv == floor(nv))) oc_error("interp2: N must be an integer >= 0");
      p = pow(2, nv);
    } else p = 2;
    if (nargs == 1) p = 2; /* n = 1 */
    tmpXI = nm_dmat(1, (oc_idx)(p * (double)zc - p + 1));
    for (k = 0; k < oc_numel(tmpXI); k++) tmpXI->re[k] = (p + (double)k) / p;
    tmpYI = nm_dmat((oc_idx)(p * (double)zr - p + 1), 1);
    for (k = 0; k < oc_numel(tmpYI); k++) tmpYI->re[k] = (p + (double)k) / p;
    XI = tmpXI;
    YI = tmpYI;
  }
  if (XI->cls > OC_UINT64 || YI->cls > OC_UINT64) oc_error("interp2: XI, YI must be numeric");
  /* axes */
  xs = (double *)oc_malloc(sizeof(double) * (size_t)(zc ? zc : 1));
  ys = (double *)oc_malloc(sizeof(double) * (size_t)(zr ? zr : 1));
  if (!X) {
    for (k = 0; k < zc; k++) xs[k] = (double)(k + 1);
    for (k = 0; k < zr; k++) ys[k] = (double)(k + 1);
  } else {
    if (X->cls > OC_UINT64 || Y->cls > OC_UINT64) oc_error("interp2: X, Y must be numeric matrices");
    if (nm_isvec(X) && nm_isvec(Y)) {
      if (oc_numel(X) != zc || oc_numel(Y) != zr) oc_error("interp2: X and Y size must match the dimensions of Z");
      for (k = 0; k < zc; k++) xs[k] = X->re[k];
      for (k = 0; k < zr; k++) ys[k] = Y->re[k];
    } else if (oc_dims_match(X, Y)) {
      if (X->c != zc || Y->r != zr) oc_error("interp2: X and Y size must match the dimensions of Z");
      for (k = 0; k < zc; k++) xs[k] = X->re[k * X->r];
      for (k = 0; k < zr; k++) ys[k] = Y->re[k];
    } else oc_error("interp2: X and Y must be matrices of equal size");
  }
  Zd = (double *)oc_malloc(sizeof(double) * (size_t)(zr * zc ? zr * zc : 1));
  memcpy(Zd, Zf->re, sizeof(double) * (size_t)(zr * zc));
  oc_unref(Zf);
  {
    int anyle;
    if (nm_issorted_strict_desc(xs, zc, &anyle)) {
      double *t = (double *)oc_malloc(sizeof(double) * (size_t)zc), *tz = (double *)oc_malloc(sizeof(double) * (size_t)(zr * zc));
      for (k = 0; k < zc; k++) t[k] = xs[zc - 1 - k];
      for (j = 0; j < zc; j++) memcpy(tz + j * zr, Zd + (zc - 1 - j) * zr, sizeof(double) * (size_t)zr);
      free(xs); free(Zd);
      xs = t;
      Zd = tz;
    } else if (anyle) oc_error("interp2: X must be strictly monotonic");
    if (nm_issorted_strict_desc(ys, zr, &anyle)) {
      double *t = (double *)oc_malloc(sizeof(double) * (size_t)zr), *tz = (double *)oc_malloc(sizeof(double) * (size_t)(zr * zc));
      for (k = 0; k < zr; k++) t[k] = ys[zr - 1 - k];
      for (j = 0; j < zc; j++)
        for (i = 0; i < zr; i++) tz[i + j * zr] = Zd[(zr - 1 - i) + j * zr];
      free(ys); free(Zd);
      ys = t;
      Zd = tz;
    } else if (anyle) oc_error("interp2: Y must be strictly monotonic");
  }
  if (method == 3 && (zr < 3 || zc < 3)) {
    oc_warning("interp2: cubic requires at least 3 points in each dimension.  Falling back to linear interpolation.");
    method = 1;
  }
  {
    OV *xi = oc_sp_full(XI), *yi = oc_sp_full(YI);
    oc_idx ni, nq;
    double *xd, *yd, *zi;
    oc_idx ro, co;
    int grid_x = 0;
    (void)grid_x;
    if (method <= 2) {
      int rowx = xi->r == 1, colx = xi->c == 1, rowy = yi->r == 1, coly = yi->c == 1;
      if ((rowx && coly) || (colx && rowy)) {
        /* meshgrid(XI, YI) */
        oc_idx nx = oc_numel(xi), ny = oc_numel(yi);
        OV *gx = nm_dmat(ny, nx), *gy = nm_dmat(ny, nx);
        for (j = 0; j < nx; j++)
          for (i = 0; i < ny; i++) {
            gx->re[i + j * ny] = xi->re[j];
            gy->re[i + j * ny] = yi->re[i];
          }
        oc_unref(xi);
        oc_unref(yi);
        xi = gx;
        yi = gy;
      } else if (!oc_dims_match(xi, yi)) oc_error("interp2: XI and YI must be matrices of equal size");
      ni = oc_numel(xi);
      ro = xi->r;
      co = xi->c;
      o = oc_alloc(OC_DOUBLE, ro, co);
      if (xi->nd >= 3 || oc_ndims(xi) > 2) oc_copy_dims(o, xi);
      zi = o->re;
      xd = xi->re;
      yd = yi->re;
      if (method == 1) { /* linear */
        for (k = 0; k < ni; k++) {
          oc_idx xj = nm_interval(xs, zc, xd[k]), yj = nm_interval(ys, zr, yd[k]);
          double a, b, c, d, xsc, ysc;
          a = Zd[yj + xj * zr];
          b = Zd[yj + (xj + 1) * zr] - a;
          c = Zd[(yj + 1) + xj * zr] - a;
          d = Zd[(yj + 1) + (xj + 1) * zr] - a - b - c;
          xsc = (xd[k] - xs[xj]) / (xs[xj + 1] - xs[xj]);
          ysc = (yd[k] - ys[yj]) / (ys[yj + 1] - ys[yj]);
          zi[k] = a + b * xsc + c * ysc + d * xsc * ysc;
        }
      } else if (method == 0) { /* nearest */
        for (k = 0; k < ni; k++) {
          oc_idx xj = nm_interval(xs, zc, xd[k]), yj = nm_interval(ys, zr, yd[k]);
          int ii = (xd[k] - xs[xj] >= xs[xj + 1] - xd[k]), jj = (yd[k] - ys[yj] >= ys[yj + 1] - yd[k]);
          zi[k] = Zd[(yj + jj) + (xj + ii) * zr];
        }
      } else { /* pchip */
        double *DX, *DY, *DXY, *t1, *t2;
        if (zc < 2 || zr < 2) oc_error("interp2: pchip requires at least 2 points in each dimension");
        DX = nm_pchip_deriv_mat(xs, Zd, zr, zc, 2);
        DY = nm_pchip_deriv_mat(ys, Zd, zr, zc, 1);
        t1 = nm_pchip_deriv_mat(xs, DY, zr, zc, 2);
        t2 = nm_pchip_deriv_mat(ys, DX, zr, zc, 1);
        DXY = (double *)oc_malloc(sizeof(double) * (size_t)(zr * zc));
        for (k = 0; k < zr * zc; k++) DXY[k] = (t1[k] + t2[k]) / 2;
        free(t1); free(t2);
        for (k = 0; k < ni; k++) {
          oc_idx xj = nm_interval(xs, zc, xd[k]), yj = nm_interval(ys, zr, yd[k]);
          double hx = xs[xj + 1] - xs[xj], hy = ys[yj + 1] - ys[yj];
          double tx = (xd[k] - xs[xj]) / hx, ty = (yd[k] - ys[yj]) / hy;
          double xb[2][2], yb[2][2], t1v, t2v, acc = 0;
          int ix, iy;
          t1v = tx * tx;
          t2v = tx * t1v - t1v;
          xb[1][1] = hx * t2v;
          t1v = t2v - t1v;
          xb[1][0] = hx * (t1v + tx);
          t2v += t1v;
          xb[0][1] = -t2v;
          xb[0][0] = t2v + 1;
          t1v = ty * ty;
          t2v = ty * t1v - t1v;
          yb[1][1] = hy * t2v;
          t1v = t2v - t1v;
          yb[1][0] = hy * (t1v + ty);
          t2v += t1v;
          yb[0][1] = -t2v;
          yb[0][0] = t2v + 1;
          for (ix = 0; ix < 2; ix++)
            for (iy = 0; iy < 2; iy++) {
              oc_idx zidx = (yj + iy) + (xj + ix) * zr;
              acc += xb[0][ix] * yb[0][iy] * Zd[zidx];
              acc += xb[1][ix] * yb[0][iy] * DX[zidx];
              acc += xb[0][ix] * yb[1][iy] * DY[zidx];
              acc += xb[1][ix] * yb[1][iy] * DXY[zidx];
            }
          zi[k] = acc;
        }
        free(DX); free(DY); free(DXY);
      }
    } else {
      /* cubic and spline: grid-style (meshgrid) query points */
      int isgrid = 1;
      oc_idx nxq, nyq;
      if (nm_isvec(xi) && nm_isvec(yi) && !oc_dims_match(xi, yi)) {
        nxq = oc_numel(xi);
        nyq = oc_numel(yi);
      } else if (!oc_dims_match(xi, yi)) {
        oc_error("interp2: XI and YI must be matrices of equal size");
      } else {
        nxq = xi->c;
        nyq = xi->r;
        isgrid = 0;
      }
      if (method == 4) { /* spline */
        double *qx = (double *)oc_malloc(sizeof(double) * (size_t)(nxq ? nxq : 1)), *qy = (double *)oc_malloc(sizeof(double) * (size_t)(nyq ? nyq : 1));
        if (!isgrid) {
          for (j = 0; j < nxq; j++) qx[j] = xi->re[j * xi->r];
          for (i = 0; i < nyq; i++) qy[i] = yi->re[i];
          for (j = 0; j < xi->c; j++)
            for (i = 0; i < xi->r; i++)
              if (xi->re[i + j * xi->r] != qx[j]) oc_error("interp2: XI, YI must have uniform spacing ('meshgrid' format)");
          for (j = 0; j < yi->c; j++)
            for (i = 0; i < yi->r; i++)
              if (yi->re[i + j * yi->r] != qy[i]) oc_error("interp2: XI, YI must have uniform spacing ('meshgrid' format)");
        } else {
          for (j = 0; j < nxq; j++) qx[j] = xi->re[j];
          for (i = 0; i < nyq; i++) qy[i] = yi->re[i];
        }
        {
          double *br, *cf, *t1, *t2, *r2;
          oc_idx nb, ord;
          /* along Y for every column of Z */
          nm_spline_coefs(ys, zr, Zd, zc, 0, NULL, NULL, &br, &nb, &cf, &ord);
          t1 = (double *)oc_malloc(sizeof(double) * (size_t)(zc * nyq ? zc * nyq : 1));
          nm_pp_eval(br, nb - 1, cf, ord, zc, qy, nyq, t1); /* zc x nyq */
          free(br); free(cf);
          /* along X for every row: series = nyq rows, points = zc */
          nm_spline_coefs(xs, zc, t1, nyq, 0, NULL, NULL, &br, &nb, &cf, &ord);
          free(t1);
          /* t1 above is zc x nyq with points down the columns: exactly the n x m layout needed */
          r2 = (double *)oc_malloc(sizeof(double) * (size_t)(nyq * nxq ? nyq * nxq : 1));
          nm_pp_eval(br, nb - 1, cf, ord, nyq, qx, nxq, r2); /* nyq x nxq */
          free(br); free(cf);
          o = oc_alloc(OC_DOUBLE, nyq, nxq);
          memcpy(o->re, r2, sizeof(double) * (size_t)(nyq * nxq));
          free(r2);
        }
        /* C67: no early return -- build grid-shaped XI/YI so the
         * extrapolation mask below applies to the spline result too. */
        {
          OV *gx = nm_dmat(nyq, nxq), *gy = nm_dmat(nyq, nxq);
          for (j = 0; j < nxq; j++)
            for (i = 0; i < nyq; i++) {
              gx->re[i + j * nyq] = qx[j];
              gy->re[i + j * nyq] = qy[i];
            }
          oc_unref(xi);
          oc_unref(yi);
          xi = gx;
          yi = gy;
        }
        free(qx); free(qy);
      } else {
      /* cubic convolution */
      {
        oc_idx pr = zr + 3, pc = zc + 3;
        double *P = (double *)oc_calloc((size_t)(pr * pc), sizeof(double));
        double *r1 = (double *)oc_malloc(sizeof(double) * (size_t)zc), *re_ = (double *)oc_malloc(sizeof(double) * (size_t)zc);
        double spx = fabs(xs[0] - xs[1]), spy = fabs(ys[0] - ys[1]);
        int pairs = 0;
        if (!isgrid) {
          /* all rows of XI equal and all columns of YI equal -> grid */
          int uni = 1;
          for (j = 0; j < xi->c && uni; j++)
            for (i = 0; i < xi->r; i++)
              if (xi->re[i + j * xi->r] != xi->re[j * xi->r] || yi->re[i + j * yi->r] != yi->re[i]) {
                uni = 0;
                break;
              }
          if (uni) isgrid = 1;
          else pairs = 1;
        }
        /* build padded matrix */
        for (j = 0; j < zc; j++) {
          r1[j] = 3 * Zd[0 + j * zr] - 3 * Zd[1 + j * zr] + Zd[2 + j * zr];
          re_[j] = 3 * Zd[(zr - 1) + j * zr] - 3 * Zd[(zr - 2) + j * zr] + Zd[(zr - 3) + j * zr];
        }
#define PP(i, j) P[(i) + (j) * pr]
        for (j = 0; j < zc; j++) {
          PP(0, j + 1) = r1[j];
          PP(zr + 1, j + 1) = re_[j];
          for (i = 0; i < zr; i++) PP(i + 1, j + 1) = Zd[i + j * zr];
        }
        for (i = 0; i < zr; i++) {
          PP(i + 1, 0) = 3 * Zd[i] - 3 * Zd[i + zr] + Zd[i + 2 * zr];
          PP(i + 1, zc + 1) = 3 * Zd[i + (zc - 1) * zr] - 3 * Zd[i + (zc - 2) * zr] + Zd[i + (zc - 3) * zr];
        }
        PP(0, 0) = 3 * r1[0] - 3 * r1[1] + r1[2];
        PP(0, zc + 1) = 3 * r1[zc - 1] - 3 * r1[zc - 2] + r1[zc - 3];
        PP(zr + 1, 0) = 3 * re_[0] - 3 * re_[1] + re_[2];
        PP(zr + 1, zc + 1) = 3 * re_[zc - 1] - 3 * re_[zc - 2] + re_[zc - 3];
        free(r1); free(re_);
        if (!pairs) {
          double *qx = (double *)oc_malloc(sizeof(double) * (size_t)(nxq ? nxq : 1)), *qy = (double *)oc_malloc(sizeof(double) * (size_t)(nyq ? nyq : 1));
          double *T = (double *)oc_calloc((size_t)(nyq * pc ? nyq * pc : 1), sizeof(double));
          oc_idx q;
          int shift;
          if (xi->r == 1 || xi->c == 1 || nm_isvec(xi)) {
            for (j = 0; j < nxq; j++) qx[j] = xi->re[j];
          } else for (j = 0; j < nxq; j++) qx[j] = xi->re[j * xi->r];
          if (yi->r == 1 || yi->c == 1 || nm_isvec(yi)) {
            for (i = 0; i < nyq; i++) qy[i] = yi->re[i];
          } else for (i = 0; i < nyq; i++) qy[i] = yi->re[i];
          /* axis 1 */
          for (q = 0; q < nyq; q++) {
            oc_idx idx = nm_lookup_l(ys, zr, qy[q]);
            double h = (qy[q] - ys[idx - 1]) / spy;
            oc_idx base = idx + 1;
            for (shift = -1; shift <= 2; shift++) {
              double kv = nm_cubic_k((double)shift - h);
              for (j = 0; j < pc; j++) T[q + j * nyq] += PP(base + shift - 1, j) * kv;
            }
          }
          o = oc_alloc(OC_DOUBLE, nyq, nxq);
          for (q = 0; q < nxq; q++) {
            oc_idx idx = nm_lookup_l(xs, zc, qx[q]);
            double h = (qx[q] - xs[idx - 1]) / spx;
            oc_idx base = idx + 1;
            for (shift = -1; shift <= 2; shift++) {
              double kv = nm_cubic_k((double)shift - h);
              for (i = 0; i < nyq; i++) o->re[i + q * nyq] += T[i + (base + shift - 1) * nyq] * kv;
            }
          }
          /* NaN query points propagate through the kernel */
          free(T); free(qx); free(qy);
          /* output shape: if XI/YI were full matrices of grid points keep their shape */
          if (xi->r == nyq && xi->c == nxq && !nm_isvec(xi)) { /* same */ }
        } else {
          oc_idx q, total = oc_numel(xi);
          o = oc_alloc(OC_DOUBLE, xi->r, xi->c);
          for (q = 0; q < total; q++) {
            oc_idx ix = nm_lookup_l(xs, zc, xi->re[q]), iy = nm_lookup_l(ys, zr, yi->re[q]);
            double hx = (xi->re[q] - xs[ix - 1]) / spx, hy = (yi->re[q] - ys[iy - 1]) / spy, acc = 0;
            int sy, sx;
            for (sy = -1; sy <= 2; sy++) {
              double ox = 0;
              for (sx = -1; sx <= 2; sx++) ox += PP(iy + sy, ix + sx) * nm_cubic_k((double)sx - hx);
              acc += ox * nm_cubic_k((double)sy - hy);
            }
            o->re[q] = acc;
          }
        }
#undef PP
        free(P);
        /* the masks below need grid-shaped XI/YI */
        if (isgrid && !pairs) {
          OV *gx = nm_dmat(nyq, nxq), *gy = nm_dmat(nyq, nxq);
          for (j = 0; j < nxq; j++)
            for (i = 0; i < nyq; i++) {
              gx->re[i + j * nyq] = nm_isvec(xi) ? xi->re[j] : xi->re[j * xi->r];
              gy->re[i + j * nyq] = nm_isvec(yi) ? yi->re[i] : yi->re[i];
            }
          oc_unref(xi);
          oc_unref(yi);
          xi = gx;
          yi = gy;
        }
      }
      } /* else: cubic convolution (C67) */
      zi = o->re;
      ni = oc_numel(o);
      xd = xi->re;
      yd = yi->re;
    }
    /* extrapolation mask: spline extrapolates by default in Octave;
     * other methods yield NA outside unless EXTRAP is given */
    if (have_extrap || method != 4) {
      double ev = have_extrap ? extrap : nm_na();
      for (k = 0; k < ni; k++) {
        double xv = xd[k], yv = yd[k];
        if (xv < xs[0] || xv > xs[zc - 1] || yv < ys[0] || yv > ys[zr - 1]) zi[k] = ev;
      }
    }
    (void)nq;
    oc_unref(xi);
    oc_unref(yi);
  }
  free(xs); free(ys); free(Zd);
  oc_unref(tmpXI);
  oc_unref(tmpYI);
  out[0] = o;
}

/* ================================================================== */
/* Geometry: exact predicates, Delaunay triangulation, point location  */
/* ================================================================== */

/* ---- Shewchuk-style expansion arithmetic (exact fallback for the predicates) ---- */
#define NM_TWO_SUM(a, b, x, y) do { double bv_ = (b), av_ = (a); (x) = av_ + bv_; { double bvirt_ = (x) - av_; double avirt_ = (x) - bvirt_; double bround_ = bv_ - bvirt_; double around_ = av_ - avirt_; (y) = around_ + bround_; } } while (0)
#define NM_FAST_TWO_SUM(a, b, x, y) do { double av_ = (a), bv_ = (b); (x) = av_ + bv_; (y) = bv_ - ((x) - av_); } while (0)
#define NM_TWO_DIFF(a, b, x, y) do { double av_ = (a), bv_ = (b); (x) = av_ - bv_; { double bvirt_ = av_ - (x); double avirt_ = (x) + bvirt_; double bround_ = bvirt_ - bv_; double around_ = av_ - avirt_; (y) = around_ + bround_; } } while (0)
#define NM_TWO_PROD(a, b, x, y) do { double av_ = (a), bv_ = (b); (x) = av_ * bv_; (y) = fma(av_, bv_, -(x)); } while (0)

static int nm_exp_sum(int en, const double *e, int fn, const double *f, double *h) {
  double Q, Qnew, hh, enow = e[0], fnow = f[0];
  int ei = 0, fi = 0, hi = 0;
  if ((fnow > enow) == (fnow > -enow)) {
    Q = enow;
    enow = (++ei < en) ? e[ei] : 0;
  } else {
    Q = fnow;
    fnow = (++fi < fn) ? f[fi] : 0;
  }
  if (ei < en && fi < fn) {
    if ((fnow > enow) == (fnow > -enow)) {
      NM_FAST_TWO_SUM(enow, Q, Qnew, hh);
      enow = (++ei < en) ? e[ei] : 0;
    } else {
      NM_FAST_TWO_SUM(fnow, Q, Qnew, hh);
      fnow = (++fi < fn) ? f[fi] : 0;
    }
    Q = Qnew;
    if (hh != 0.0) h[hi++] = hh;
    while (ei < en && fi < fn) {
      if ((fnow > enow) == (fnow > -enow)) {
        NM_TWO_SUM(Q, enow, Qnew, hh);
        enow = (++ei < en) ? e[ei] : 0;
      } else {
        NM_TWO_SUM(Q, fnow, Qnew, hh);
        fnow = (++fi < fn) ? f[fi] : 0;
      }
      Q = Qnew;
      if (hh != 0.0) h[hi++] = hh;
    }
  }
  while (ei < en) {
    NM_TWO_SUM(Q, enow, Qnew, hh);
    enow = (++ei < en) ? e[ei] : 0;
    Q = Qnew;
    if (hh != 0.0) h[hi++] = hh;
  }
  while (fi < fn) {
    NM_TWO_SUM(Q, fnow, Qnew, hh);
    fnow = (++fi < fn) ? f[fi] : 0;
    Q = Qnew;
    if (hh != 0.0) h[hi++] = hh;
  }
  if (Q != 0.0 || hi == 0) h[hi++] = Q;
  return hi;
}

static int nm_exp_scale(int en, const double *e, double b, double *h) {
  double Q, sum, hh, p1, p0;
  int hi = 0, i;
  NM_TWO_PROD(e[0], b, Q, hh);
  if (hh != 0) h[hi++] = hh;
  for (i = 1; i < en; i++) {
    NM_TWO_PROD(e[i], b, p1, p0);
    NM_TWO_SUM(Q, p0, sum, hh);
    if (hh != 0) h[hi++] = hh;
    NM_FAST_TWO_SUM(p1, sum, Q, hh);
    if (hh != 0) h[hi++] = hh;
  }
  if (Q != 0 || hi == 0) h[hi++] = Q;
  return hi;
}

#define NM_EXPMAX 4096
/* h = a * b for expansions */
static int nm_exp_mul(int an, const double *a, int bn, const double *b, double *h) {
  static double *acc, *t, *s; /* single-threaded runtime: scratch space is allocated once */
  int accn = 0, i, tn, sn;
  if (!acc) {
    acc = (double *)oc_malloc(sizeof(double) * NM_EXPMAX);
    t = (double *)oc_malloc(sizeof(double) * NM_EXPMAX);
    s = (double *)oc_malloc(sizeof(double) * NM_EXPMAX);
  }
  for (i = 0; i < bn; i++) {
    tn = nm_exp_scale(an, a, b[i], t);
    if (accn == 0) {
      memcpy(acc, t, sizeof(double) * (size_t)tn);
      accn = tn;
    } else {
      sn = nm_exp_sum(accn, acc, tn, t, s);
      memcpy(acc, s, sizeof(double) * (size_t)sn);
      accn = sn;
    }
  }
  memcpy(h, acc, sizeof(double) * (size_t)accn);
  return accn;
}
static int nm_exp_neg(int n, const double *e, double *h) {
  int i;
  for (i = 0; i < n; i++) h[i] = -e[i];
  return n;
}
static int nm_exp_addp(int an, const double *a, int bn, const double *b, double *h) {
  static double *tmp;
  int n;
  if (!tmp) tmp = (double *)oc_malloc(sizeof(double) * NM_EXPMAX);
  n = nm_exp_sum(an, a, bn, b, tmp);
  memcpy(h, tmp, sizeof(double) * (size_t)n);
  return n;
}
static int nm_exp_sign(int n, const double *e) {
  double top = e[n - 1];
  return top > 0 ? 1 : top < 0 ? -1 : 0;
}

/* sign of (b - a) x (c - a), exact */
static int nm_orient2d(const double *a, const double *b, const double *c) {
  double detleft = (a[0] - c[0]) * (b[1] - c[1]), detright = (a[1] - c[1]) * (b[0] - c[0]), det = detleft - detright, detsum, errbound;
  if (detleft > 0) {
    if (detright <= 0) return det > 0 ? 1 : det < 0 ? -1 : 0;
    detsum = detleft + detright;
  } else if (detleft < 0) {
    if (detright >= 0) return det > 0 ? 1 : det < 0 ? -1 : 0;
    detsum = -detleft - detright;
  } else return det > 0 ? 1 : det < 0 ? -1 : 0;
  errbound = 3.3306690738754716e-16 * detsum; /* ccwerrboundA = (3 + 16 eps) eps */
  if (det >= errbound || -det >= errbound) return det > 0 ? 1 : -1;
  {
    double ax, axt, ay, ayt, bx, bxt, by, byt;
    double ea[2], eb[2], ec[2], ed[2];
    double p1[16], p2[16], r[40];
    int n1, n2, n;
    NM_TWO_DIFF(a[0], c[0], ax, axt);
    NM_TWO_DIFF(a[1], c[1], ay, ayt);
    NM_TWO_DIFF(b[0], c[0], bx, bxt);
    NM_TWO_DIFF(b[1], c[1], by, byt);
    ea[0] = axt; ea[1] = ax;
    eb[0] = ayt; eb[1] = ay;
    ec[0] = bxt; ec[1] = bx;
    ed[0] = byt; ed[1] = by;
    n1 = nm_exp_mul(2, ea, 2, ed, p1);
    n2 = nm_exp_mul(2, eb, 2, ec, p2);
    n2 = nm_exp_neg(n2, p2, p2);
    n = nm_exp_addp(n1, p1, n2, p2, r);
    return nm_exp_sign(n, r);
  }
}

/* > 0 when d is strictly inside the circle through a, b, c (a, b, c counter-clockwise) */
static int nm_incircle(const double *a, const double *b, const double *c, const double *d) {
  double adx = a[0] - d[0], bdx = b[0] - d[0], cdx = c[0] - d[0], ady = a[1] - d[1], bdy = b[1] - d[1], cdy = c[1] - d[1];
  double bdxcdy = bdx * cdy, cdxbdy = cdx * bdy, alift = adx * adx + ady * ady;
  double cdxady = cdx * ady, adxcdy = adx * cdy, blift = bdx * bdx + bdy * bdy;
  double adxbdy = adx * bdy, bdxady = bdx * ady, clift = cdx * cdx + cdy * cdy;
  double det = alift * (bdxcdy - cdxbdy) + blift * (cdxady - adxcdy) + clift * (adxbdy - bdxady);
  double permanent = (fabs(bdxcdy) + fabs(cdxbdy)) * alift + (fabs(cdxady) + fabs(adxcdy)) * blift + (fabs(adxbdy) + fabs(bdxady)) * clift;
  double errbound = 1.1102230246251565e-15 * permanent; /* iccerrboundA = (10 + 96 eps) eps */
  if (det > errbound || -det > errbound) return det > 0 ? 1 : -1;
  {
    /* exact evaluation with expansions */
    double ax[2], ay[2], bx[2], by[2], cx[2], cy[2];
    static double *B;
    double *al, *bl, *cl, *t1, *t2, *t3, *s1, *s2, *s3, *s4, *s5;
    int nal, nbl, ncl, n1, n2, n3, m1, m2, m3, k1, k2, r;
    if (!B) B = (double *)oc_malloc(sizeof(double) * NM_EXPMAX * 12);
    al = B; bl = B + NM_EXPMAX; cl = B + 2 * NM_EXPMAX; t1 = B + 3 * NM_EXPMAX; t2 = B + 4 * NM_EXPMAX; t3 = B + 5 * NM_EXPMAX;
    s1 = B + 6 * NM_EXPMAX; s2 = B + 7 * NM_EXPMAX; s3 = B + 8 * NM_EXPMAX; s4 = B + 9 * NM_EXPMAX; s5 = B + 10 * NM_EXPMAX;
    NM_TWO_DIFF(a[0], d[0], ax[1], ax[0]);
    NM_TWO_DIFF(a[1], d[1], ay[1], ay[0]);
    NM_TWO_DIFF(b[0], d[0], bx[1], bx[0]);
    NM_TWO_DIFF(b[1], d[1], by[1], by[0]);
    NM_TWO_DIFF(c[0], d[0], cx[1], cx[0]);
    NM_TWO_DIFF(c[1], d[1], cy[1], cy[0]);
    n1 = nm_exp_mul(2, ax, 2, ax, t1);
    n2 = nm_exp_mul(2, ay, 2, ay, t2);
    nal = nm_exp_addp(n1, t1, n2, t2, al);
    n1 = nm_exp_mul(2, bx, 2, bx, t1);
    n2 = nm_exp_mul(2, by, 2, by, t2);
    nbl = nm_exp_addp(n1, t1, n2, t2, bl);
    n1 = nm_exp_mul(2, cx, 2, cx, t1);
    n2 = nm_exp_mul(2, cy, 2, cy, t2);
    ncl = nm_exp_addp(n1, t1, n2, t2, cl);
    /* alift * (bdx*cdy - cdx*bdy) */
    m1 = nm_exp_mul(2, bx, 2, cy, t1);
    m2 = nm_exp_mul(2, cx, 2, by, t2);
    m2 = nm_exp_neg(m2, t2, t2);
    m3 = nm_exp_addp(m1, t1, m2, t2, t3);
    n1 = nm_exp_mul(nal, al, m3, t3, s1);
    /* blift * (cdx*ady - adx*cdy) */
    m1 = nm_exp_mul(2, cx, 2, ay, t1);
    m2 = nm_exp_mul(2, ax, 2, cy, t2);
    m2 = nm_exp_neg(m2, t2, t2);
    m3 = nm_exp_addp(m1, t1, m2, t2, t3);
    n2 = nm_exp_mul(nbl, bl, m3, t3, s2);
    /* clift * (adx*bdy - bdx*ady) */
    m1 = nm_exp_mul(2, ax, 2, by, t1);
    m2 = nm_exp_mul(2, bx, 2, ay, t2);
    m2 = nm_exp_neg(m2, t2, t2);
    m3 = nm_exp_addp(m1, t1, m2, t2, t3);
    n3 = nm_exp_mul(ncl, cl, m3, t3, s3);
    k1 = nm_exp_addp(n1, s1, n2, s2, s4);
    k2 = nm_exp_addp(k1, s4, n3, s3, s5);
    r = nm_exp_sign(k2, s5);
    return r;
  }
}
/* ---- Bowyer-Watson with a symbolic vertex at infinity ---- */
typedef struct {
  unsigned long long k;
  int i;
} NmKP;
static int nm_cmp_kp(const void *p, const void *q) {
  const NmKP *a = (const NmKP *)p, *b = (const NmKP *)q;
  if (a->k != b->k) return a->k < b->k ? -1 : 1;
  return a->i < b->i ? -1 : a->i > b->i;
}
static const double *nm_cmp_xs, *nm_cmp_ys;
static int nm_cmp_xy(const void *p, const void *q) {
  int a = *(const int *)p, b = *(const int *)q;
  if (nm_cmp_xs[a] != nm_cmp_xs[b]) return nm_cmp_xs[a] < nm_cmp_xs[b] ? -1 : 1;
  if (nm_cmp_ys[a] != nm_cmp_ys[b]) return nm_cmp_ys[a] < nm_cmp_ys[b] ? -1 : 1;
  return a < b ? -1 : a > b;
}

typedef struct {
  int v[3];
  int nb[3]; /* nb[i]: triangle across the edge opposite vertex i */
  int alive;
} NmTri;

typedef struct {
  const double *px, *py; /* coordinates, interleaved copy in xy */
  double *xy;
  int n;       /* number of points; INF = n */
  NmTri *t;
  int nt, capt, nfree, capfree, *freel;
  int *mark;
  int stamp;
} NmDT;

#define NM_INF(d) ((d)->n)

static int nm_dt_newtri(NmDT *d) {
  int id;
  if (d->nfree > 0) id = d->freel[--d->nfree];
  else {
    if (d->nt == d->capt) {
      d->capt = d->capt * 2 + 16;
      d->t = (NmTri *)oc_realloc(d->t, sizeof(NmTri) * (size_t)d->capt);
      d->mark = (int *)oc_realloc(d->mark, sizeof(int) * (size_t)d->capt);
    }
    id = d->nt++;
  }
  d->t[id].alive = 1;
  d->mark[id] = 0;
  return id;
}

/* does p lie strictly inside the circumcircle of triangle t (ghost triangles: half-plane rule)? */
static int nm_dt_contains(const NmDT *d, int ti, const double *p) {
  const NmTri *t = &d->t[ti];
  int inf = NM_INF(d), k;
  for (k = 0; k < 3; k++)
    if (t->v[k] == inf) {
      /* ghost (a, b, INF) in cyclic order: finite triangle lies to the right of a->b? Edge a->b with the
         ghost to its left: p is in the circle when it is strictly left of a->b, or collinear and between */
      const double *a = d->xy + 2 * t->v[(k + 1) % 3], *b = d->xy + 2 * t->v[(k + 2) % 3];
      int o = nm_orient2d(a, b, p);
      if (o > 0) return 1;
      if (o == 0) {
        double lo, hi, v;
        if (a[0] != b[0]) {
          lo = a[0] < b[0] ? a[0] : b[0];
          hi = a[0] < b[0] ? b[0] : a[0];
          v = p[0];
        } else {
          lo = a[1] < b[1] ? a[1] : b[1];
          hi = a[1] < b[1] ? b[1] : a[1];
          v = p[1];
        }
        return v > lo && v < hi;
      }
      return 0;
    }
  return nm_incircle(d->xy + 2 * t->v[0], d->xy + 2 * t->v[1], d->xy + 2 * t->v[2], p) > 0;
}

/* Build the Delaunay triangulation of the points (indices `order` of the unique points to insert). */
typedef struct {
  int *tri; /* ntri x 3, finite triangles, CCW */
  int ntri;
} NmDTOut;

static unsigned long long nm_rng_state = 88172645463325252ULL;
static unsigned nm_rng(void) {
  nm_rng_state ^= nm_rng_state << 13;
  nm_rng_state ^= nm_rng_state >> 7;
  nm_rng_state ^= nm_rng_state << 17;
  return (unsigned)(nm_rng_state >> 11);
}

static void nm_dt_link(NmDT *d, int a, int ia, int b, int ib) {
  d->t[a].nb[ia] = b;
  d->t[b].nb[ib] = a;
}

/* index of the edge in triangle `t` opposite vertex slot k whose endpoints are (u, v) as directed edge u->v;
 * returns the slot of the vertex opposite to the shared edge in neighbour n */
static int nm_dt_slot_of(const NmDT *d, int tri, int tneighbor) {
  int k;
  for (k = 0; k < 3; k++)
    if (d->t[tri].nb[k] == tneighbor) return k;
  return -1;
}

static void nm_delaunay_core(const double *x, const double *y, int n, NmDTOut *res) {
  NmDT D;
  int *order, i, a = -1, b = -1, c = -1, last, inf;
  int *byU, *byV, *stack, *cav, ncav, nstack, *bt, *be, nb, capb;
  double *xy;
  memset(&D, 0, sizeof D);
  xy = (double *)oc_malloc(sizeof(double) * (size_t)(2 * n + 2));
  for (i = 0; i < n; i++) {
    xy[2 * i] = x[i];
    xy[2 * i + 1] = y[i];
  }
  xy[2 * n] = xy[2 * n + 1] = 0;
  D.xy = xy;
  D.n = n;
  inf = n;
  res->tri = NULL;
  res->ntri = 0;
  /* spatial (Hilbert-like via Morton on 16 bits) order for locality, unique points only */
  {
    double minx = x[0], maxx = x[0], miny = y[0], maxy = y[0], sx, sy;
    unsigned long long *keys = (unsigned long long *)oc_malloc(sizeof(unsigned long long) * (size_t)n);
    int *idx = (int *)oc_malloc(sizeof(int) * (size_t)n), cnt = 0;
    for (i = 1; i < n; i++) {
      if (x[i] < minx) minx = x[i];
      if (x[i] > maxx) maxx = x[i];
      if (y[i] < miny) miny = y[i];
      if (y[i] > maxy) maxy = y[i];
    }
    sx = maxx > minx ? 65535.0 / (maxx - minx) : 0;
    sy = maxy > miny ? 65535.0 / (maxy - miny) : 0;
    for (i = 0; i < n; i++) {
      unsigned qx = (unsigned)((x[i] - minx) * sx), qy = (unsigned)((y[i] - miny) * sy);
      /* Hilbert curve index (xy2d) on a 65536 grid */
      unsigned long long dd = 0;
      unsigned s;
      for (s = 32768; s > 0; s >>= 1) {
        unsigned rx = (qx & s) > 0, ry = (qy & s) > 0;
        dd += (unsigned long long)s * s * ((3 * rx) ^ ry);
        if (ry == 0) {
          if (rx == 1) {
            qx = 65535 - qx;
            qy = 65535 - qy;
          }
          { unsigned t = qx; qx = qy; qy = t; }
        }
      }
      keys[i] = dd;
      idx[i] = i;
    }
    {
      NmKP *kp = (NmKP *)oc_malloc(sizeof(NmKP) * (size_t)n);
      for (i = 0; i < n; i++) {
        kp[i].k = keys[i];
        kp[i].i = i;
      }
      qsort(kp, (size_t)n, sizeof(NmKP), nm_cmp_kp);
      for (i = 0; i < n; i++) idx[i] = kp[i].i;
      free(kp);
    }
    order = idx;
    free(keys);
    (void)cnt;
  }  /* exact duplicates: stable sort of indices by (x, y) to find them */
  {
    int *byxy = (int *)oc_malloc(sizeof(int) * (size_t)n), k;
    char *isdup = (char *)oc_calloc((size_t)n, 1);
    nm_cmp_xs = x;
    nm_cmp_ys = y;
    for (k = 0; k < n; k++) byxy[k] = k;
    qsort(byxy, (size_t)n, sizeof(int), nm_cmp_xy);
    for (k = 1; k < n; k++)
      if (x[byxy[k]] == x[byxy[k - 1]] && y[byxy[k]] == y[byxy[k - 1]]) isdup[byxy[k]] = 1; /* later index is the duplicate */
    {
      int w = 0;
      for (k = 0; k < n; k++)
        if (!isdup[order[k]]) order[w++] = order[k];
      n = w;
    }
    free(byxy);
    free(isdup);
  }
  if (n < 3) {
    free(order); free(xy);
    return;
  }
  /* initial triangle from the first points in `order` */
  a = order[0];
  b = order[1];
  {
    int k;
    for (k = 2; k < n; k++) {
      int o = nm_orient2d(xy + 2 * a, xy + 2 * b, xy + 2 * order[k]);
      if (o != 0) {
        c = order[k];
        if (o < 0) {
          int t = a; a = b; b = t;
        }
        /* remove c from the insertion list by marking */
        {
          int j;
          for (j = k; j < n - 1; j++) order[j] = order[j + 1];
          n--; /* c removed */
        }
        break;
      }
    }
    if (c < 0) { /* all collinear: no triangles */
      free(order); free(xy);
      return;
    }
  }
  /* order now excludes c; a and b are order[0], order[1] (possibly swapped) - remove them from the list too */
  {
    int w = 0, k;
    for (k = 0; k < n; k++)
      if (order[k] != a && order[k] != b) order[w++] = order[k];
    n = w;
  }
  D.n = D.n; /* n of the point array stays */
  D.capt = 0;
  D.t = NULL;
  D.mark = NULL;
  {
    int t0, g0, g1, g2;
    t0 = nm_dt_newtri(&D);
    D.t[t0].v[0] = a; D.t[t0].v[1] = b; D.t[t0].v[2] = c;
    g0 = nm_dt_newtri(&D); /* across edge opposite a: (b, c) -> ghost (c, b, INF) */
    D.t[g0].v[0] = c; D.t[g0].v[1] = b; D.t[g0].v[2] = inf;
    g1 = nm_dt_newtri(&D); /* edge opposite b: (c, a) -> ghost (a, c, INF) */
    D.t[g1].v[0] = a; D.t[g1].v[1] = c; D.t[g1].v[2] = inf;
    g2 = nm_dt_newtri(&D); /* edge opposite c: (a, b) -> ghost (b, a, INF) */
    D.t[g2].v[0] = b; D.t[g2].v[1] = a; D.t[g2].v[2] = inf;
    /* link finite triangle with its ghosts */
    D.t[t0].nb[0] = g0; D.t[t0].nb[1] = g1; D.t[t0].nb[2] = g2;
    /* ghost g0 = (c, b, INF): edge opposite INF (slot 2) is (c,b) shared with t0 */
    D.t[g0].nb[2] = t0; D.t[g1].nb[2] = t0; D.t[g2].nb[2] = t0;
    /* ghost-ghost links: ghost (c,b,INF) edges: opposite c (slot0) = (b, INF); opposite b (slot1) = (INF, c) */
    /* g0 slot0 edge (b,INF) shared with g2 = (b,a,INF) whose slot 1 (opposite a) edge is (INF, b) */
    D.t[g0].nb[0] = g2; D.t[g2].nb[1] = g0;
    /* g0 slot1 edge (INF, c) shared with g1 = (a,c,INF) slot 0 (opposite a) edge (c, INF) */
    D.t[g0].nb[1] = g1; D.t[g1].nb[0] = g0;
    /* g1 slot1 (opposite c): edge (INF, a) shared with g2 slot 0 (opposite b)... g2 = (b,a,INF): slot0 opposite b: edge (a, INF) */
    D.t[g1].nb[1] = g2; D.t[g2].nb[0] = g1;
    last = t0;
  }
  byU = (int *)oc_malloc(sizeof(int) * (size_t)(D.n + 1));
  byV = (int *)oc_malloc(sizeof(int) * (size_t)(D.n + 1));
  for (i = 0; i <= D.n; i++) byU[i] = byV[i] = -1;
  stack = (int *)oc_malloc(sizeof(int) * 64);
  cav = (int *)oc_malloc(sizeof(int) * 64);
  capb = 64;
  bt = (int *)oc_malloc(sizeof(int) * (size_t)capb);
  be = (int *)oc_malloc(sizeof(int) * (size_t)capb);
  {
    int capstack = 64, capcav = 64, step;
    for (step = 0; step < n; step++) {
      int p = order[step], cur = last, guard = 0, found = -1, k;
      const double *pp = xy + 2 * p;
      D.stamp++;
      /* locate by a stochastic visibility walk */
      while (found < 0) {
        const NmTri *T;
        int inf_slot = -1, s0, tries, moved = 0;
        if (!D.t[cur].alive) cur = last;
        T = &D.t[cur];
        for (k = 0; k < 3; k++)
          if (T->v[k] == inf) inf_slot = k;
        if (inf_slot >= 0) {
          if (nm_dt_contains(&D, cur, pp)) {
            found = cur;
            break;
          }
          cur = T->nb[inf_slot]; /* step to the finite neighbour */
          if (++guard > 4 * D.nt + 100) { found = cur; break; }
          continue;
        }
        s0 = (int)(nm_rng() % 3);
        for (tries = 0; tries < 3; tries++) {
          int s = (s0 + tries) % 3;
          const double *e0 = xy + 2 * T->v[(s + 1) % 3], *e1 = xy + 2 * T->v[(s + 2) % 3];
          if (nm_orient2d(e0, e1, pp) < 0) {
            cur = T->nb[s];
            moved = 1;
            break;
          }
        }
        if (!moved) {
          found = cur;
          break;
        }
        if (++guard > 8 * D.nt + 100) {
          /* fall back to an exhaustive search for a containing triangle */
          int q;
          for (q = 0; q < D.nt; q++)
            if (D.t[q].alive && nm_dt_contains(&D, q, pp)) {
              found = q;
              break;
            }
          if (found < 0) found = cur;
        }
      }
      /* flood-fill the cavity */
      ncav = 0;
      nstack = 0;
      nb = 0;
      stack[nstack++] = found;
      D.mark[found] = D.stamp;
      while (nstack > 0) {
        int tcur = stack[--nstack], s;
        if (ncav == capcav) {
          capcav *= 2;
          cav = (int *)oc_realloc(cav, sizeof(int) * (size_t)capcav);
        }
        cav[ncav++] = tcur;
        for (s = 0; s < 3; s++) {
          int nbt = D.t[tcur].nb[s];
          if (D.mark[nbt] == D.stamp) continue;
          if (D.mark[nbt] == -D.stamp) { /* known outside */
            goto boundary;
          }
          if (nm_dt_contains(&D, nbt, pp)) {
            D.mark[nbt] = D.stamp;
            if (nstack == capstack) {
              capstack *= 2;
              stack = (int *)oc_realloc(stack, sizeof(int) * (size_t)capstack);
            }
            stack[nstack++] = nbt;
            continue;
          }
          D.mark[nbt] = -D.stamp;
        boundary:
          if (nb == capb) {
            capb *= 2;
            bt = (int *)oc_realloc(bt, sizeof(int) * (size_t)capb);
            be = (int *)oc_realloc(be, sizeof(int) * (size_t)capb);
          }
          bt[nb] = tcur;
          be[nb++] = s;
        }
      }
      /* create the fan of new triangles */
      {
        int *newt = (int *)oc_malloc(sizeof(int) * (size_t)(nb ? nb : 1)), q;
        for (q = 0; q < nb; q++) {
          int tc = bt[q], s = be[q], u = D.t[tc].v[(s + 1) % 3], v = D.t[tc].v[(s + 2) % 3], outside = D.t[tc].nb[s], nt2;
          nt2 = nm_dt_newtri(&D);
          D.t[nt2].v[0] = u;
          D.t[nt2].v[1] = v;
          D.t[nt2].v[2] = p;
          D.t[nt2].nb[2] = outside;
          /* repoint the outside neighbour: its slot facing tc */
          {
            int k2;
            for (k2 = 0; k2 < 3; k2++)
              if (D.t[outside].nb[k2] == tc) {
                D.t[outside].nb[k2] = nt2;
                break;
              }
          }
          byU[u] = nt2;
          byV[v] = nt2;
          newt[q] = nt2;
        }
        for (q = 0; q < nb; q++) {
          int tn = newt[q], u = D.t[tn].v[0], v = D.t[tn].v[1];
          /* edge (v,p), opposite u (slot 0): shared with the new triangle whose u' == v */
          D.t[tn].nb[0] = byU[v];
          /* edge (p,u), opposite v (slot 1): shared with the new triangle whose v' == u */
          D.t[tn].nb[1] = byV[u];
        }
        for (q = 0; q < nb; q++) {
          byU[D.t[newt[q]].v[0]] = -1;
          byV[D.t[newt[q]].v[1]] = -1;
        }
        last = nb > 0 ? newt[0] : last;
        {
          int ci;
          for (ci = 0; ci < ncav; ci++) {
            D.t[cav[ci]].alive = 0;
            D.mark[cav[ci]] = 0;
            if (D.nfree == D.capfree) {
              D.capfree = D.capfree * 2 + 16;
              D.freel = (int *)oc_realloc(D.freel, sizeof(int) * (size_t)D.capfree);
            }
            D.freel[D.nfree++] = cav[ci];
          }
        }
        free(newt);
      }
    }
  }
  /* collect finite triangles */
  {
    int cnt = 0, q;
    for (q = 0; q < D.nt; q++)
      if (D.t[q].alive && D.t[q].v[0] != inf && D.t[q].v[1] != inf && D.t[q].v[2] != inf) cnt++;
    res->tri = (int *)oc_malloc(sizeof(int) * (size_t)(3 * (cnt ? cnt : 1)));
    res->ntri = cnt;
    cnt = 0;
    for (q = 0; q < D.nt; q++)
      if (D.t[q].alive && D.t[q].v[0] != inf && D.t[q].v[1] != inf && D.t[q].v[2] != inf) {
        res->tri[3 * cnt] = D.t[q].v[0];
        res->tri[3 * cnt + 1] = D.t[q].v[1];
        res->tri[3 * cnt + 2] = D.t[q].v[2];
        cnt++;
      }
  }
  free(D.t); free(D.mark); free(D.freel); free(byU); free(byV); free(stack); free(cav); free(bt); free(be); free(order); free(xy);
}

/* ---------------- delaunay / delaunayn ---------------- */

static int nm_cmp_rows3(const void *p, const void *q) {
  const int *a = (const int *)p, *b = (const int *)q;
  int k;
  for (k = 0; k < 3; k++)
    if (a[k] != b[k]) return a[k] < b[k] ? -1 : 1;
  return 0;
}

/* Triangles of the Delaunay triangulation: counter-clockwise, each row rotated so that its smallest index comes
 * first, rows sorted lexicographically. (Qhull's order is not reproducible; the set of triangles is the same
 * whenever the triangulation is unique.) */
static OV *nm_delaunay_xy(const double *x, const double *y, int n) {
  NmDTOut r;
  OV *o;
  int i;
  nm_delaunay_core(x, y, n, &r);
  for (i = 0; i < r.ntri; i++) {
    int *t = r.tri + 3 * i, m = 0;
    if (t[1] < t[m]) m = 1;
    if (t[2] < t[m]) m = 2;
    if (m) {
      int a = t[0], b = t[1], c = t[2];
      if (m == 1) { t[0] = b; t[1] = c; t[2] = a; }
      else { t[0] = c; t[1] = a; t[2] = b; }
    }
  }
  qsort(r.tri, (size_t)r.ntri, 3 * sizeof(int), nm_cmp_rows3);
  o = oc_alloc(OC_DOUBLE, r.ntri, 3);
  for (i = 0; i < r.ntri; i++) {
    o->re[i] = (double)(r.tri[3 * i] + 1);
    o->re[i + r.ntri] = (double)(r.tri[3 * i + 1] + 1);
    o->re[i + 2 * r.ntri] = (double)(r.tri[3 * i + 2] + 1);
  }
  free(r.tri);
  return o;
}

OCB(delaunay) {
  OV *X, *Y;
  oc_idx n, i;
  double *x, *y;
  OV *res;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 4) oc_error("Invalid call to delaunay");
  if (nin == 1 || (nin == 2 && in[1]->cls == OC_CHAR)) {
    OV *P = in[0];
    if (P->cls > OC_UINT64 || oc_ndims(P) > 2 || (P->c != 2 && P->c != 3)) oc_error("delaunay: X must be a matrix with 2 or 3 columns");
    if (P->c == 3) oc_error("delaunay: 3-D triangulation is not supported");
    n = P->r;
    x = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
    y = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) {
      x[i] = P->re[i];
      y[i] = P->re[i + n];
    }
  } else {
    X = in[0];
    Y = in[1];
    if (X->cls > OC_UINT64 || Y->cls > OC_UINT64) oc_error("delaunay: X and Y must be numeric");
    if (oc_numel(X) != oc_numel(Y)) oc_error("delaunay: X and Y must be the same size");
    if (nin >= 3 && in[2]->cls != OC_CHAR) oc_error("delaunay: 3-D triangulation is not supported");
    n = oc_numel(X);
    x = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
    y = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) {
      x[i] = X->re[i];
      y[i] = Y->re[i];
    }
  }
  for (i = 0; i < n; i++)
    if (!isfinite(x[i]) || !isfinite(y[i])) {
      free(x); free(y);
      oc_error("delaunayn: PTS must not contain Inf or NaN values");
    }
  res = nm_delaunay_xy(x, y, (int)n);
  free(x);
  free(y);
  out[0] = res;
}

OCB(delaunayn) {
  OV *P;
  oc_idx n, i;
  double *x, *y;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to delaunayn");
  P = in[0];
  if (P->cls > OC_UINT64 || oc_ndims(P) > 2) oc_error("delaunayn: PTS must be a 2-dimensional numeric array");
  if (P->c != 2) oc_error("delaunayn: only 2-D point sets are supported");
  n = P->r;
  x = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  y = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) {
    x[i] = P->re[i];
    y[i] = P->re[i + n];
    if (!isfinite(x[i]) || !isfinite(y[i])) {
      free(x); free(y);
      oc_error("delaunayn: PTS must not contain Inf or NaN values");
    }
  }
  out[0] = nm_delaunay_xy(x, y, (int)n);
  free(x);
  free(y);
}

/* ---------------- tsearch ---------------- */

static void nm_tsearch_core(const double *x, const double *y, const OV *T, oc_idx nt, const double *xi, const double *yi, oc_idx np, double *res) {
  const double eps = 1.0e-12;
  double *minx = (double *)oc_malloc(sizeof(double) * (size_t)(nt ? nt : 1)), *maxx = (double *)oc_malloc(sizeof(double) * (size_t)(nt ? nt : 1)),
         *miny = (double *)oc_malloc(sizeof(double) * (size_t)(nt ? nt : 1)), *maxy = (double *)oc_malloc(sizeof(double) * (size_t)(nt ? nt : 1));
  double gx0 = 1e300, gx1 = -1e300, gy0 = 1e300, gy1 = -1e300, cw, ch;
  oc_idx k, q, gn, *cstart, *clist, *cnt, total = 0, ncx, ncy;
  oc_idx last = -1;
  for (k = 0; k < nt; k++) {
    oc_idx a = (oc_idx)T->re[k] - 1, b = (oc_idx)T->re[k + nt] - 1, c = (oc_idx)T->re[k + 2 * nt] - 1;
    double xa = x[a], xb = x[b], xc = x[c], ya = y[a], yb = y[b], yc = y[c];
    minx[k] = fmin(xa, fmin(xb, xc)) - eps;
    maxx[k] = fmax(xa, fmax(xb, xc)) + eps;
    miny[k] = fmin(ya, fmin(yb, yc)) - eps;
    maxy[k] = fmax(ya, fmax(yb, yc)) + eps;
    if (minx[k] < gx0) gx0 = minx[k];
    if (maxx[k] > gx1) gx1 = maxx[k];
    if (miny[k] < gy0) gy0 = miny[k];
    if (maxy[k] > gy1) gy1 = maxy[k];
  }
  /* uniform grid of candidate lists (ascending triangle order inside each cell) */
  gn = (oc_idx)sqrt((double)(nt > 0 ? nt : 1)) + 1;
  if (gn > 2048) gn = 2048;
  ncx = ncy = gn;
  cw = (gx1 - gx0) / (double)ncx;
  ch = (gy1 - gy0) / (double)ncy;
  if (!(cw > 0)) cw = 1;
  if (!(ch > 0)) ch = 1;
  cnt = (oc_idx *)oc_calloc((size_t)(ncx * ncy + 1), sizeof(oc_idx));
  for (k = 0; k < nt; k++) {
    oc_idx i0 = (oc_idx)((minx[k] - gx0) / cw), i1 = (oc_idx)((maxx[k] - gx0) / cw), j0 = (oc_idx)((miny[k] - gy0) / ch), j1 = (oc_idx)((maxy[k] - gy0) / ch), i, j;
    if (i1 >= ncx) i1 = ncx - 1;
    if (j1 >= ncy) j1 = ncy - 1;
    for (j = j0; j <= j1; j++)
      for (i = i0; i <= i1; i++) cnt[i + j * ncx + 1]++;
  }
  for (k = 0; k < ncx * ncy; k++) cnt[k + 1] += cnt[k];
  total = cnt[ncx * ncy];
  cstart = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(ncx * ncy + 1));
  memcpy(cstart, cnt, sizeof(oc_idx) * (size_t)(ncx * ncy + 1));
  clist = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(total ? total : 1));
  for (k = 0; k < nt; k++) {
    oc_idx i0 = (oc_idx)((minx[k] - gx0) / cw), i1 = (oc_idx)((maxx[k] - gx0) / cw), j0 = (oc_idx)((miny[k] - gy0) / ch), j1 = (oc_idx)((maxy[k] - gy0) / ch), i, j;
    if (i1 >= ncx) i1 = ncx - 1;
    if (j1 >= ncy) j1 = ncy - 1;
    for (j = j0; j <= j1; j++)
      for (i = i0; i <= i1; i++) clist[cnt[i + j * ncx]++] = k;
  }
#define NM_TS_TEST(tk, px, py, outv)                                                                     \
  do {                                                                                                    \
    oc_idx a_ = (oc_idx)T->re[tk] - 1, b_ = (oc_idx)T->re[(tk) + nt] - 1, c_ = (oc_idx)T->re[(tk) + 2 * nt] - 1; \
    double x0_ = x[a_], y0_ = y[a_];                                                                      \
    double a11 = x[b_] - x0_, a12 = y[b_] - y0_, a21 = x[c_] - x0_, a22 = y[c_] - y0_;                    \
    double det = a11 * a22 - a21 * a12, xx = (px) - x0_, yy = (py) - y0_;                                 \
    double c1 = (a22 * xx - a21 * yy) / det, c2 = (-a12 * xx + a11 * yy) / det;                           \
    (outv) = (c1 >= -eps && c2 >= -eps && (c1 + c2) <= (1 + eps));                                        \
  } while (0)
  for (q = 0; q < np; q++) {
    double px = xi[q], py = yi[q];
    int ok = 0;
    res[q] = NAN;
    if (last >= 0 && px >= minx[last] && px <= maxx[last] && py >= miny[last] && py <= maxy[last]) {
      NM_TS_TEST(last, px, py, ok);
      if (ok) {
        res[q] = (double)(last + 1);
        continue;
      }
    }
    if (px != px || py != py || px < gx0 || px > gx1 || py < gy0 || py > gy1) continue;
    {
      oc_idx ci = (oc_idx)((px - gx0) / cw), cj = (oc_idx)((py - gy0) / ch), cell, p;
      if (ci >= ncx) ci = ncx - 1;
      if (cj >= ncy) cj = ncy - 1;
      cell = ci + cj * ncx;
      for (p = cstart[cell]; p < cstart[cell + 1]; p++) {
        oc_idx tk = clist[p];
        if (px >= minx[tk] && px <= maxx[tk] && py >= miny[tk] && py <= maxy[tk]) {
          NM_TS_TEST(tk, px, py, ok);
          if (ok) {
            res[q] = (double)(tk + 1);
            last = tk;
            break;
          }
        }
      }
    }
  }
#undef NM_TS_TEST
  free(minx); free(maxx); free(miny); free(maxy); free(cnt); free(cstart); free(clist);
}

OCB(tsearch) {
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("tsearch", nin, 5, 5);
  if (in[2]->cls > OC_UINT64 || in[2]->c != 3) oc_error("tsearch: T must be a matrix with 3 columns");
  if (oc_numel(in[0]) != oc_numel(in[1])) oc_error("tsearch: X and Y must have the same size");
  if (!oc_dims_match(in[3], in[4])) oc_error("tsearch: XI and YI must have the same size");
  o = oc_alloc(OC_DOUBLE, oc_numel(in[3]), 1);
  nm_tsearch_core(in[0]->re, in[1]->re, in[2], in[2]->r, in[3]->re, in[4]->re, oc_numel(in[3]), o->re);
  out[0] = o;
}

/* ---------------- inpolygon ---------------- */

OCB(inpolygon) {
  OV *x, *y, *xv, *yv, *in_, *on_;
  oc_idx n, np, i, k, j;
  OC_BI_PROLOGUE;
  oc_nargchk("inpolygon", nin, 4, 4);
  x = in[0];
  y = in[1];
  xv = in[2];
  yv = in[3];
  if (x->cls > OC_UINT64 || y->cls > OC_UINT64 || x->im || y->im || !oc_dims_match(x, y))
    oc_error("inpolygon: X and Y must be real arrays of the same size");
  if (xv->cls > OC_UINT64 || yv->cls > OC_UINT64 || xv->im || yv->im || !nm_isvec(xv) || !nm_isvec(yv) || oc_numel(xv) != oc_numel(yv))
    oc_error("inpolygon: XV and YV must be real vectors of the same size");
  n = oc_numel(x);
  np = oc_numel(xv);
  in_ = oc_alloc(OC_LOGICAL, x->r, x->c);
  on_ = oc_alloc(OC_LOGICAL, x->r, x->c);
  oc_copy_dims(in_, x);
  oc_copy_dims(on_, x);
  j = np - 1;
  for (i = 0; i < np; i++) {
    double xi_ = xv->re[i], yi_ = yv->re[i], xj = xv->re[j], yj = yv->re[j];
    double dxv = xj - xi_, dyv = yj - yi_;
    for (k = 0; k < n; k++) {
      double px = x->re[k], py = y->re[k], distance = dxv * (py - yi_) - (px - xi_) * dyv;
      int idx1 = (((yi_ <= py && py < yj) || (yj <= py && py < yi_)) && 0 < distance * dyv);
      int idx2 = (((yi_ <= py && py <= yj) || (yj <= py && py <= yi_)) && ((xi_ <= px && px <= xj) || (xj <= px && px <= xi_)) &&
                  (0 == distance || !dxv));
      if (idx1) in_->re[k] = in_->re[k] != 0 ? 0 : 1;
      if (idx2) on_->re[k] = 1;
    }
    j = i;
  }
  for (k = 0; k < n; k++)
    if (on_->re[k] != 0) in_->re[k] = 1;
  out[0] = in_;
  if (nout > 1) out[1] = on_;
  else oc_unref(on_);
}

/* ---------------- convhull (2-D) ---------------- */

typedef struct {
  double x, y;
  oc_idx i;
} NmPt;
static int nm_cmp_pt(const void *p, const void *q) {
  const NmPt *a = (const NmPt *)p, *b = (const NmPt *)q;
  if (a->x != b->x) return a->x < b->x ? -1 : 1;
  if (a->y != b->y) return a->y < b->y ? -1 : 1;
  return a->i < b->i ? -1 : a->i > b->i;
}

/* Counter-clockwise hull as a closed index list. The start vertex is the lowest x (then lowest y) point;
 * Octave/Qhull's start vertex is not reproducible, the cyclic order and vertex set are. */
OCB(convhull) {
  OV *X, *Y, *H;
  oc_idx n, i, m = 0, t;
  NmPt *p;
  oc_idx *h;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 4) oc_error("Invalid call to convhull");
  if (nin == 1 || (nin == 2 && in[1]->cls == OC_CHAR)) {
    OV *P = in[0];
    if (P->cls > OC_UINT64 || oc_ndims(P) > 2 || (P->c != 2 && P->c != 3)) oc_error("convhull: X must be a matrix with 2 or 3 columns");
    if (P->c == 3) oc_error("convhull: 3-D hulls are not supported");
    n = P->r;
    p = (NmPt *)oc_malloc(sizeof(NmPt) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) {
      p[i].x = P->re[i];
      p[i].y = P->re[i + n];
      p[i].i = i;
    }
  } else {
    X = in[0];
    Y = in[1];
    if (oc_numel(X) != oc_numel(Y)) oc_error("convhull: X and Y must be the same size");
    if (nin >= 3 && in[2]->cls != OC_CHAR) oc_error("convhull: 3-D hulls are not supported");
    n = oc_numel(X);
    p = (NmPt *)oc_malloc(sizeof(NmPt) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) {
      p[i].x = X->re[i];
      p[i].y = Y->re[i];
      p[i].i = i;
    }
  }
  if (n < 3) {
    free(p);
    oc_error("convhull: not enough points to build a hull");
  }
  qsort(p, (size_t)n, sizeof(NmPt), nm_cmp_pt);
  h = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(2 * n + 2));
#define NM_CRS(a, b, c) nm_orient2d(&p[a].x, &p[b].x, &p[c].x)
  /* Andrew's monotone chain, exact orientation, strictly convex */
  for (i = 0; i < n; i++) {
    while (m >= 2 && NM_CRS(h[m - 2], h[m - 1], i) <= 0) m--;
    h[m++] = i;
  }
  for (i = n - 2, t = m + 1; i >= 0; i--) {
    while (m >= t && NM_CRS(h[m - 2], h[m - 1], i) <= 0) m--;
    h[m++] = i;
  }
#undef NM_CRS
  /* h[0..m-1] closed polygon (h[m-1] == h[0]) */
  if (m < 4) {
    free(p);
    free(h);
    oc_error("convhull: points are collinear");
  }
  H = oc_alloc(OC_DOUBLE, m, 1);
  for (i = 0; i < m; i++) H->re[i] = (double)(p[h[i]].i + 1);
  out[0] = H;
  if (nout > 1) {
    double area = 0;
    for (i = 0; i + 1 < m; i++) area += p[h[i]].x * p[h[i + 1]].y - p[h[i + 1]].x * p[h[i]].y;
    out[1] = oc_scalar(fabs(area) / 2);
  }
  free(p);
  free(h);
}

/* ---------------- dsearchn / griddata ---------------- */

OCB(dsearchn) {
  OV *X, *XI, *idx, *dist = NULL;
  oc_idx n, m, d, i, k, q;
  OC_BI_PROLOGUE;
  if (nin < 2 || nin > 4) oc_error("Invalid call to dsearchn");
  X = in[0];
  XI = in[nin == 2 ? 1 : 2];
  if (X->cls > OC_UINT64 || XI->cls > OC_UINT64) oc_error("dsearchn: X and XI must be numeric");
  n = X->r;
  d = X->c;
  m = XI->r;
  if (XI->c != d) oc_error("dsearchn: dimensional mismatch");
  idx = oc_alloc(OC_DOUBLE, m, 1);
  if (nout > 1) dist = oc_alloc(OC_DOUBLE, m, 1);
  for (i = 0; i < m; i++) {
    double best = INFINITY;
    oc_idx bi = 0;
    for (k = 0; k < n; k++) {
      double s = 0;
      for (q = 0; q < d; q++) {
        double df = X->re[k + q * n] - XI->re[i + q * m];
        s += df * df;
      }
      if (s < best) {
        best = s;
        bi = k;
      }
    }
    idx->re[i] = (double)(bi + 1);
    if (dist) dist->re[i] = sqrt(best);
  }
  out[0] = idx;
  if (dist) out[1] = dist;
}

OCB(griddata) {
  OV *x, *y, *z, *xi, *yi, *Z, *tri;
  oc_idx n, m, k, i, j;
  int linear = 1;
  double *xd, *yd, *zd;
  OV *meshx = NULL, *meshy = NULL;
  OC_BI_PROLOGUE;
  if (nin < 5) oc_error("Invalid call to griddata");
  if (nin > 6) oc_error("griddata: 3-D interpolation is not supported");
  x = in[0];
  y = in[1];
  z = in[2];
  xi = in[3];
  yi = in[4];
  if (nin == 6) {
    char *ms;
    if (oc_isempty(in[5])) linear = 1;
    else {
      if (in[5]->cls != OC_CHAR) oc_error("griddata: METHOD must be a string");
      ms = oc_to_cstr(in[5]);
      for (i = 0; ms[i]; i++)
        if (ms[i] >= 'A' && ms[i] <= 'Z') ms[i] = (char)(ms[i] + 32);
      if (!strcmp(ms, "linear")) linear = 1;
      else if (!strcmp(ms, "nearest")) linear = 0;
      else if (!strcmp(ms, "cubic") || !strcmp(ms, "natural")) {
        char buf[64];
        snprintf(buf, sizeof buf, "%s", ms);
        free(ms);
        oc_error("griddata: \"%s\" interpolation not yet implemented", buf);
      } else if (!strcmp(ms, "v4")) {
        free(ms);
        oc_error("griddata: \"v4\" interpolation is not supported");
      } else {
        char buf[64];
        snprintf(buf, sizeof buf, "%s", ms);
        free(ms);
        oc_error("griddata: unknown interpolation METHOD: \"%s\"", buf);
      }
      free(ms);
    }
  }
  if (nm_isvec(x) && nm_isvec(y) && oc_numel(y) == z->r && oc_numel(x) == z->c) {
    /* [x, y] = meshgrid (x, y) */
    oc_idx nx = oc_numel(x), ny = oc_numel(y);
    meshx = nm_dmat(ny, nx);
    meshy = nm_dmat(ny, nx);
    for (j = 0; j < nx; j++)
      for (i = 0; i < ny; i++) {
        meshx->re[i + j * ny] = x->re[j];
        meshy->re[i + j * ny] = y->re[i];
      }
    x = meshx;
    y = meshy;
  }
  if (nm_isvec(x) && nm_isvec(y) && nm_isvec(z)) {
    if (oc_numel(x) != oc_numel(y) || oc_numel(x) != oc_numel(z)) oc_error("griddata: X, Y, and Z must be vectors of the same length");
  } else if (!oc_dims_match(x, y) || !oc_dims_match(x, z)) oc_error("griddata: lengths of X, Y must match the columns and rows of Z");
  n = oc_numel(x);
  Z = NULL;
  if ((xi->r == 1 && yi->c == 1) || (xi->c == 1 && yi->r == 1)) {
    oc_idx nx = oc_numel(xi), ny = oc_numel(yi);
    OV *gx = nm_dmat(ny, nx), *gy = nm_dmat(ny, nx);
    for (j = 0; j < nx; j++)
      for (i = 0; i < ny; i++) {
        gx->re[i + j * ny] = xi->re[j];
        gy->re[i + j * ny] = yi->re[i];
      }
    xi = gx;
    yi = gy;
    Z = gx; /* marks ownership */
    meshy = meshy ? meshy : NULL;
    (void)Z;
  } else {
    if (!oc_dims_match(xi, yi)) oc_error("griddata: XI and YI must be vectors or matrices of same size");
    oc_ref(xi);
    oc_ref(yi);
  }
  m = oc_numel(xi);
  xd = x->re;
  yd = y->re;
  zd = z->re;
  Z = oc_alloc(OC_DOUBLE, xi->r, xi->c);
  for (k = 0; k < m; k++) Z->re[k] = NAN;
  tri = nm_delaunay_xy(xd, yd, (int)n);
  if (linear) {
    OV *ts = oc_alloc(OC_DOUBLE, m, 1);
    nm_tsearch_core(xd, yd, tri, tri->r, xi->re, yi->re, m, ts->re);
    for (k = 0; k < m; k++) {
      oc_idx t, a, b, c;
      double x1, x2, x3, y1, y2, y3, z1, z2, z3, nx_, ny_, nz_, nrm, D;
      if (ts->re[k] != ts->re[k]) continue;
      t = (oc_idx)ts->re[k] - 1;
      a = (oc_idx)tri->re[t] - 1;
      b = (oc_idx)tri->re[t + tri->r] - 1;
      c = (oc_idx)tri->re[t + 2 * tri->r] - 1;
      x1 = xd[a]; x2 = xd[b]; x3 = xd[c];
      y1 = yd[a]; y2 = yd[b]; y3 = yd[c];
      z1 = zd[a]; z2 = zd[b]; z3 = zd[c];
      /* N = cross([x2-x1, y2-y1, z2-z1], [x3-x1, y3-y1, z3-z1]) */
      nx_ = (y2 - y1) * (z3 - z1) - (z2 - z1) * (y3 - y1);
      ny_ = (z2 - z1) * (x3 - x1) - (x2 - x1) * (z3 - z1);
      nz_ = (x2 - x1) * (y3 - y1) - (y2 - y1) * (x3 - x1);
      nrm = sqrt(nx_ * nx_ + ny_ * ny_ + nz_ * nz_);
      nx_ /= nrm;
      ny_ /= nrm;
      nz_ /= nrm;
      D = -(nx_ * x1 + ny_ * y1 + nz_ * z1);
      Z->re[k] = -(nx_ * xi->re[k] + ny_ * yi->re[k] + D) / nz_;
    }
    oc_unref(ts);
  } else {
    for (k = 0; k < m; k++) {
      double best = INFINITY;
      oc_idx bi = 0, q;
      for (q = 0; q < n; q++) {
        double dx = xd[q] - xi->re[k], dy = yd[q] - yi->re[k], s = dx * dx + dy * dy;
        if (s < best) {
          best = s;
          bi = q;
        }
      }
      Z->re[k] = zd[bi];
    }
  }
  oc_unref(tri);
  oc_unref(meshx);
  oc_unref(meshy);
  if (nout > 1) {
    out[0] = xi;
    out[1] = yi;
    out[2] = Z;
    if (nout < 3) oc_unref(Z);
  } else {
    out[0] = Z;
    oc_unref(xi);
    oc_unref(yi);
  }
}


/* ---------------- accurate twiddle factors (used by the FFT routines in octrt_lib.c) ---------------- */
void oc_twiddle(oc_idx k, oc_idx n, double *c, double *s) {
  oc_idx kk = k % n, q, rn, g, a, b;
  double cc, ss;
  if (kk < 0) kk += n;
  g = kk, a = n;
  while (a) { b = g % a; g = a; a = b; } /* gcd(kk, n) */
  if (g > 1) { kk /= g; n /= g; }
  q = (4 * kk) / n;
  rn = 4 * kk - q * n; /* remainder in units of n: angle within the quadrant = (pi/2) * rn / n */
  if (rn == 0) { cc = 1; ss = 0; }
  else if (2 * rn == n) { cc = 0.70710678118654752440; ss = cc; }
  else if (3 * rn == n) { cc = 0.86602540378443864676; ss = 0.5; }
  else if (3 * rn == 2 * n) { cc = 0.5; ss = 0.86602540378443864676; }
  else if (2 * rn < n) {
    double ang = 1.57079632679489661923 * (double)rn / (double)n;
    cc = cos(ang);
    ss = sin(ang);
  } else {
    double ang = 1.57079632679489661923 * (double)(n - rn) / (double)n;
    cc = sin(ang);
    ss = cos(ang);
  }
  switch ((int)q) {
  case 0: *c = cc; *s = ss; break;
  case 1: *c = -ss; *s = cc; break;
  case 2: *c = -cc; *s = -ss; break;
  default: *c = ss; *s = -cc; break;
  }
}/* ================================================================== */
/* hist, gradient, cumtrapz, quantile, prctile                         */
/* ================================================================== */

/* default dimension: first non-singleton, else 1 (0-based) */
static int nm_defdim(const oc_idx *d, int nd) {
  int k;
  for (k = 0; k < nd; k++)
    if (d[k] != 1) return k;
  return 0;
}

OCB(hist) {
  OV *y, *xarg = NULL, *normv = NULL, *x, *freq, *nn;
  oc_idx ny, ncol, n, i, j, k, nb = 0;
  double minv = 0, maxv = 0, *xc, *cut;
  int have_fin = 0, equal_spacing = 1, arg_is_vector;
  double *yd;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to hist");
  y = in[0];
  if (y->cls > OC_UINT64 || y->im) oc_error("hist: Y must be real-valued");
  arg_is_vector = nm_isvec(y) || oc_numel(y) == 1;
  {
    OV *fy = oc_sp_full(y);
    ny = arg_is_vector ? oc_numel(fy) : fy->r;
    ncol = arg_is_vector ? 1 : (oc_numel(fy) / (fy->r ? fy->r : 1));
    yd = (double *)oc_malloc(sizeof(double) * (size_t)(oc_numel(fy) ? oc_numel(fy) : 1));
    memcpy(yd, fy->re, sizeof(double) * (size_t)oc_numel(fy));
    oc_unref(fy);
  }
  for (k = 0; k < ny * ncol; k++)
    if (isfinite(yd[k])) {
      if (!have_fin) {
        minv = maxv = yd[k];
        have_fin = 1;
      } else {
        if (yd[k] < minv) minv = yd[k];
        if (yd[k] > maxv) maxv = yd[k];
      }
    }
  if (nin >= 2 && in[1]->cls != OC_CHAR) {
    xarg = in[1];
    if (xarg->cls > OC_UINT64 || xarg->im) {
      free(yd);
      oc_error("hist: bin specification must be a numeric scalar or vector");
    }
  }
  if (!xarg || oc_numel(xarg) == 1) {
    double nv = 10;
    if (xarg) {
      nv = trunc(xarg->re[0]);
      if (nv <= 0) {
        free(yd);
        oc_error("hist: number of bins NBINS must be positive");
      }
    }
    n = (oc_idx)nv;
    xc = (double *)oc_malloc(sizeof(double) * (size_t)n);
    if (minv != maxv && (maxv - minv) > 20 * DBL_EPSILON) {
      for (i = 0; i < n; i++) xc[i] = ((maxv - minv) * (double)(1 + 2 * i) + 2.0 * (double)n * minv) / (2.0 * (double)n);
    } else {
      double lo = -floor((double)(n - 1) / 2.0);
      for (i = 0; i < n; i++) xc[i] = (lo + (double)i) + minv;
    }
  } else if (nm_isvec(xarg)) {
    n = oc_numel(xarg);
    xc = (double *)oc_malloc(sizeof(double) * (size_t)n);
    for (i = 0; i < n; i++) xc[i] = xarg->re[i];
    {
      double mx = 0, d0 = n > 1 ? xc[1] - xc[0] : 0;
      int anyd = 0;
      for (i = 0; i < n; i++)
        if (fabs(xc[i]) > mx) mx = fabs(xc[i]);
      for (i = 1; i + 1 < n; i++)
        if (fabs((xc[i + 1] - xc[i]) - d0) > nextafter(mx, INFINITY) - mx) anyd = 1;
      equal_spacing = !anyd;
    }
    {
      int sorted = 1;
      for (i = 1; i < n; i++)
        if (xc[i] < xc[i - 1]) sorted = 0;
      if (!sorted) {
        oc_warning("hist: bin values X not sorted on input");
        qsort(xc, (size_t)n, sizeof(double), nm_cmp_dbl);
      }
    }
  } else {
    free(yd);
    oc_error("hist: bin specification must be a scalar or vector");
  }
  if (xarg && nin > 2 && in[2]->cls != OC_CHAR) {
    normv = in[2];
    if (normv->cls > OC_UINT64) {
      free(yd); free(xc);
      oc_error("hist: NORM must be a numeric constant > 0");
    }
    for (i = 0; i < oc_numel(normv); i++)
      if (!(normv->re[i] > 0)) {
        free(yd); free(xc);
        oc_error("hist: NORM must be a numeric constant > 0");
      }
    if (!(oc_numel(normv) == 1 || oc_numel(normv) == ncol)) {
      free(yd); free(xc);
      oc_error("hist: NORM must be scalar or vector of length 'columns (Y)'");
    }
  }
  if (nout == 0) {
    free(yd); free(xc);
    oc_error("hist: plotting is not available; call with output arguments");
  }
  cut = (double *)oc_malloc(sizeof(double) * (size_t)(n > 1 ? n - 1 : 1));
  for (i = 0; i + 1 < n; i++) cut[i] = (xc[i] + xc[i + 1]) / 2;
  freq = oc_alloc(OC_DOUBLE, n, ncol);
  nb = n;
  for (j = 0; j < ncol; j++) {
    double *yj = yd + j * ny;
    double *fr = freq->re + j * nb;
    oc_idx nonnan = 0;
    for (k = 0; k < ny; k++)
      if (yj[k] == yj[k]) nonnan++;
    if (n < 11 * (1 + (!equal_spacing))) {
      double *chist = (double *)oc_calloc((size_t)(n + 1), sizeof(double));
      for (i = 0; i + 1 < n; i++) {
        oc_idx c = 0;
        for (k = 0; k < ny; k++)
          if (yj[k] <= cut[i]) c++;
        chist[i + 1] = (double)c;
      }
      chist[n] = (double)nonnan;
      for (i = 0; i < n; i++) fr[i] = chist[i + 1] - chist[i];
      free(chist);
    } else if (equal_spacing) {
      double d = n < 3 ? 1 : (xc[n - 1] - xc[0]) / (double)(n - 1);
      oc_idx cutlen = n - 1;
      for (k = 0; k < ny; k++) {
        double v;
        if (yj[k] != yj[k]) continue;
        v = ceil((yj[k] - cut[0]) / d);
        v = v < 0 ? 0 : v;
        v = v > (double)cutlen ? (double)cutlen : v;
        fr[(oc_idx)v] += 1;
      }
    } else {
      for (k = 0; k < ny; k++) {
        oc_idx lo = 0, hi = n - 1, id, at;
        double v = yj[k];
        if (v != v) continue;
        while (lo < hi) {
          oc_idx mid = (lo + hi) / 2;
          if (v < cut[mid]) hi = mid;
          else lo = mid + 1;
        }
        id = lo; /* count of cutoffs <= v */
        at = id < 1 ? 0 : id - 1;
        id = 1 + id - (n > 1 && cut[at < n - 1 ? at : n - 2] == v ? 1 : 0);
        fr[id - 1] += 1;
      }
    }
    if (normv) {
      double nv = normv->re[oc_numel(normv) == 1 ? 0 : j];
      for (i = 0; i < n; i++) fr[i] = fr[i] * (nv / (double)nonnan);
    }
  }
  if (arg_is_vector) {
    nn = oc_alloc(OC_DOUBLE, 1, n);
    memcpy(nn->re, freq->re, sizeof(double) * (size_t)n);
    out[0] = nn;
    if (nout > 1) {
      OV *xo = oc_alloc(OC_DOUBLE, 1, n);
      memcpy(xo->re, xc, sizeof(double) * (size_t)n);
      out[1] = xo;
    }
    oc_unref(freq);
  } else {
    out[0] = freq;
    if (nout > 1) {
      OV *xo = oc_alloc(OC_DOUBLE, n, 1);
      memcpy(xo->re, xc, sizeof(double) * (size_t)n);
      out[1] = xo;
    }
  }
  (void)x;
  free(yd); free(xc); free(cut);
}

/* ---------------- gradient ---------------- */

OCB(gradient) {
  OV *m, *o;
  oc_idx dims[OC_MAXDIMS], len, stride, outer, i, j, k;
  int nd, i_out, nsp = nin - 1, transposed = 0;
  double **sp = NULL;
  oc_idx *splen = NULL;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to gradient");
  m = in[0];
  if (m->cls == OC_FUNC || m->cls == OC_CHAR) oc_error("gradient: function handle form is not supported");
  if (m->cls != OC_DOUBLE && m->cls != OC_SINGLE) oc_error("gradient: M must be a floating point vector or array");
  if (m->im) oc_error("gradient: complex arrays are not supported");
  nd = nm_shape(m, dims, 2);
  if (nm_isvec(m) && oc_ndims(m) == 2) {
    transposed = m->c == 1;
    if (transposed) {
      dims[0] = 1;
      dims[1] = m->r;
    }
  }
  if (nsp > 0 && nsp != 1 && nsp != nd) oc_error("Invalid call to gradient");
  /* output i differentiates along dimension perm[i]: 2, 1, 3, 4, ... */
  sp = (double **)oc_calloc((size_t)(nd + 1), sizeof(double *));
  splen = (oc_idx *)oc_calloc((size_t)(nd + 1), sizeof(oc_idx));
  {
    int q;
    for (q = 0; q < nd; q++) {
      int dimidx = q == 0 ? 1 : (q == 1 ? 0 : q);
      oc_idx L = dims[dimidx], t;
      double *dd = (double *)oc_malloc(sizeof(double) * (size_t)(L > 1 ? L - 1 : 1));
      OV *arg = nsp == 0 ? NULL : (nsp == 1 ? (q == 0 ? in[1] : in[1]) : in[1 + q]);
      if (!arg) {
        for (t = 0; t + 1 < L; t++) dd[t] = 1;
      } else if (oc_numel(arg) == 1) {
        for (t = 0; t + 1 < L; t++) dd[t] = arg->re[0] * 1.0;
      } else {
        if (nsp == 1 && q > 0) {
          /* C71: a single vector spacing applies to the first output
           * only (Octave sets d{2} and leaves the rest unset, so a
           * second output errors there); it is not a unit spacing. */
          if (!nm_isvec(m)) {
            free(dd);
            oc_error("gradient: vector spacing applies to the first dimension only; specify a spacing value for each dimension");
          }
          for (t = 0; t + 1 < L; t++) dd[t] = 1;
        } else {
          if (oc_numel(arg) != L) {
            free(dd);
            oc_error("gradient: spacing vector length must match the dimension of M");
          }
          for (t = 0; t + 1 < L; t++) dd[t] = arg->re[t + 1] - arg->re[t];
        }
      }
      sp[q] = dd;
      splen[q] = L;
    }
  }
  for (i_out = 0; i_out < nout || i_out < 1; i_out++) {
    int dim, q = i_out;
    double *d;
    if (q >= nd) {
      /* beyond the dimensions: Octave errors */
      oc_error("gradient: number of outputs exceeds the number of dimensions");
    }
    dim = q == 0 ? 1 : (q == 1 ? 0 : q);
    d = sp[q];
    len = dims[dim];
    stride = 1;
    for (k = 0; k < dim; k++) stride *= dims[k];
    outer = 1;
    for (k = dim + 1; k < nd; k++) outer *= dims[k];
    o = nm_alloc_dims((oc_class)m->cls, nd, dims);
    if (transposed) {
      o->r = 1;
      o->c = oc_numel(m);
    }
    for (j = 0; j < outer; j++)
      for (i = 0; i < stride; i++) {
        oc_idx base = i + j * stride * len;
        const double *a = m->re + base;
        double *y = o->re + base;
        if (len > 1) {
          y[0] = (a[stride] - a[0]) / d[0];
          y[(len - 1) * stride] = a[(len - 1) * stride] / d[len - 2] - a[(len - 2) * stride] / d[len - 2];
        }
        for (k = 1; k + 1 < len; k++) y[k * stride] = (a[(k + 1) * stride] - a[(k - 1) * stride]) / (d[k - 1] + d[k]);
      }
    if (transposed) {
      o->r = m->r;
      o->c = 1;
    }
    out[i_out] = o;
  }
  {
    int q;
    for (q = 0; q < nd; q++) free(sp[q]);
  }
  free(sp);
  free(splen);
}

/* ---------------- cumtrapz ---------------- */

static void oc_bic_cumtrapz(OV *const *caps, int nin, OV **in, int nout, OV **out);
OCB(cumtrapz) {
  oc_bic_cumtrapz(caps, nin, in, nout, out);
  oc_class_results(OC_C_ANY, nin - (nin == 3 || (nin == 2 && oc_numel(in[1]) == 1 && oc_numel(in[0]) != 1)), in, nout, out);
}
static void oc_bic_cumtrapz(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  OV *x = NULL, *y, *o;
  int have_xy = 0, have_dim = 0, dim = 0, nd;
  oc_idx d[OC_MAXDIMS], n, stride, outer, i, j, k;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 3) oc_error("Invalid call to cumtrapz");
  if (nin == 3) {
    x = in[0];
    y = in[1];
    have_xy = have_dim = 1;
  } else if (nin == 2) {
    if (oc_numel(in[1]) == 1 && oc_numel(in[0]) != 1) {
      y = in[0];
      have_dim = 1;
    } else {
      x = in[0];
      y = in[1];
      have_xy = 1;
    }
  } else y = in[0];
  nm_req_real_num(y, "cumtrapz");
  nd = nm_shape(y, d, 2);
  if (have_dim) {
    double dv = oc_to_double(in[nin - 1], "cumtrapz");
    if (!(dv == floor(dv)) || !(1 <= dv && dv <= nd)) oc_error("trapz: DIM must be an integer and a valid dimension");
    dim = (int)dv - 1;
  } else dim = nm_defdim(d, nd);
  n = d[dim];
  stride = 1;
  for (k = 0; k < dim; k++) stride *= d[k];
  outer = 1;
  for (k = dim + 1; k < nd; k++) outer *= d[k];
  if (have_xy) {
    nm_req_real_num(x, "cumtrapz");
    if (oc_numel(x) != 1) {
      if (nm_isvec(x)) {
        if (oc_numel(x) != n) oc_error("cumtrapz: length of X and length of Y along DIM must match");
      } else if (!oc_dims_match(x, y)) oc_error("cumtrapz: X and Y must have same shape");
    }
  }
  o = nm_alloc_dims(OC_DOUBLE, nd, d);
  for (j = 0; j < outer; j++)
    for (i = 0; i < stride; i++) {
      oc_idx base = i + j * stride * n;
      double acc = 0;
      o->re[base] = 0;
      for (k = 1; k < n; k++) {
        double t = y->re[base + k * stride] + y->re[base + (k - 1) * stride], term;
        if (!have_xy) term = t;
        else if (oc_numel(x) == 1) term = t;
        else if (nm_isvec(x)) term = (x->re[k] - x->re[k - 1]) * t;
        else term = (x->re[base + k * stride] - x->re[base + (k - 1) * stride]) * t;
        acc += term;
        if (!have_xy) o->re[base + k * stride] = 0.5 * acc;
        else if (oc_numel(x) == 1) o->re[base + k * stride] = x->re[0] * 0.5 * acc;
        else o->re[base + k * stride] = 0.5 * acc;
      }
    }
  out[0] = o;
}

/* ---------------- quantile / prctile ---------------- */

static void nm_quantile_fiber(const double *sorted, oc_idx nrows, oc_idx m, const double *p, oc_idx np, int method, double *res) {
  oc_idx q;
  for (q = 0; q < np; q++) {
    double pv = p[q], val;
    if (nrows == 1) {
      res[q] = sorted[0];
      continue;
    }
    if (method >= 1 && method <= 3) {
      double t;
      oc_idx idx;
      if (method == 1) {
        t = ceil(pv * (double)m);
        if (t < 1) t = 1;
        idx = (oc_idx)t;
        val = sorted[idx - 1];
      } else if (method == 2) {
        double pp = pv * (double)m, lr = ceil(pp), rl = floor(pp + 1);
        if (lr < 1) lr = 1;
        if (rl > (double)m) rl = (double)m;
        val = (sorted[(oc_idx)lr - 1] + sorted[(oc_idx)rl - 1]) / 2;
      } else {
        t = pv * (double)m;
        if (t < 1) t = 1;
        t = rint(t);
        val = sorted[(oc_idx)t - 1];
      }
    } else {
      double pp, pi_, pr, lo, hi;
      switch (method) {
      case 4: pp = pv * (double)m; break;
      case 5: pp = pv * (double)m + 0.5; break;
      case 6: pp = pv * (double)(m + 1); break;
      case 7: pp = pv * (double)(m - 1) + 1; break;
      case 8: pp = pv * ((double)m + 1.0 / 3.0) + 1.0 / 3.0; break;
      default: pp = pv * ((double)m + 0.25) + 0.375; break;
      }
      pi_ = fmax(fmin(floor(pp), (double)(m - 1)), 1);
      pr = fmax(fmin(pp - pi_, 1), 0);
      lo = sorted[(oc_idx)pi_ - 1];
      hi = (m == 1 && (oc_idx)pi_ == 1) ? sorted[0] : sorted[(oc_idx)pi_];
      if (m == 1) hi = lo;
      val = (1 - pr) * lo + pr * hi;
    }
    res[q] = val;
  }
}

static OV *nm_quantile_impl(const char *fn, OV *x, double *p, oc_idx np, int have_dim, double dimv, int method, int prow) {
  oc_idx d[OC_MAXDIMS], len, stride, outer, i, j, k, od[OC_MAXDIMS];
  int nd, dim;
  OV *o;
  double *buf, *res;
  nm_req_real_num(x, fn);
  nd = nm_shape(x, d, 2);
  if (!have_dim) dim = nm_defdim(d, nd);
  else if (dimv > OC_MAXDIMS) {
    /* trailing singleton dimension: each fiber is the element itself;
     * with a single probability the result equals X (as double) */
    if (!(dimv >= 1 && dimv == floor(dimv))) oc_error("%s: DIM must be a positive integer", fn);
    if (np != 1) oc_error("%s: DIM too large", fn);
    o = oc_convert(x, OC_DOUBLE);
    return o;
  } else {
    dim = (int)nm_dim_check(dimv, fn);
    if (dim >= nd) {
      for (k = nd; k <= dim; k++) d[k] = 1;
      nd = dim + 1;
    }
  }
  if (oc_numel(x) == 0) {
    oc_idx sz[OC_MAXDIMS];
    for (k = 0; k < nd; k++) sz[k] = d[k];
    if (!have_dim && nd == 2 && (d[0] <= 1 && d[1] <= 1)) {
      sz[0] = prow ? 1 : np;
      sz[1] = prow ? np : 1;
    } else sz[dim] = np;
    for (k = 0; k < nd; k++)
      if (k != dim && sz[k] == 0 && have_dim && k >= 2) sz[k] = 1;
    o = nm_alloc_dims(OC_DOUBLE, nd, sz);
    for (k = 0; k < oc_numel(o); k++) o->re[k] = NAN;
    return o;
  }
  len = d[dim];
  stride = 1;
  for (k = 0; k < dim; k++) stride *= d[k];
  outer = 1;
  for (k = dim + 1; k < nd; k++) outer *= d[k];
  for (k = 0; k < nd; k++) od[k] = d[k];
  od[dim] = np;
  o = nm_alloc_dims(OC_DOUBLE, nd, od);
  buf = (double *)oc_malloc(sizeof(double) * (size_t)(len ? len : 1));
  res = (double *)oc_malloc(sizeof(double) * (size_t)(np ? np : 1));
  for (j = 0; j < outer; j++)
    for (i = 0; i < stride; i++) {
      oc_idx base = i + j * stride * len, m = 0, obase = i + j * stride * np;
      for (k = 0; k < len; k++) buf[k] = x->re[base + k * stride];
      qsort(buf, (size_t)len, sizeof(double), nm_nth_cmp);
      for (k = 0; k < len; k++)
        if (buf[k] == buf[k]) m++;
      nm_quantile_fiber(buf, len, m, p, np, method, res);
      for (k = 0; k < np; k++) o->re[obase + k * stride] = res[k];
    }
  free(buf);
  free(res);
  /* a vector result takes the orientation of P (Octave quirk) */
  if (oc_ndims(o) == 2 && (o->r == 1 || o->c == 1) && oc_numel(o) > 1 && np > 1) {
    if (prow) {
      o->c = oc_numel(o);
      o->r = 1;
    } else {
      o->r = oc_numel(o);
      o->c = 1;
    }
  }
  return o;
}

static void nm_quantile_args(const char *fn, int is_pct, int nin, OV **in, OV **out) {
  OV *x, *pv = NULL;
  double *p;
  oc_idx np, i;
  int have_dim = 0, method = 5, prow = 1;
  double dimv = 0;
  if (nin < 1 || nin > 4) oc_error("Invalid call to %s", fn);
  x = in[0];
  if (x->cls > OC_UINT64 || x->cls == OC_CHAR) oc_error("%s: X must be a numeric array", fn);
  if (nin >= 2 && !oc_isempty(in[1])) pv = in[1];
  if (nin >= 3 && !oc_isempty(in[2])) {
    have_dim = 1;
    dimv = oc_to_double(in[2], fn);
  }
  if (nin >= 4) method = (int)oc_to_double(in[3], fn);
  if (!pv) {
    np = 5;
    p = (double *)oc_malloc(sizeof(double) * 5);
    for (i = 0; i < 5; i++) p[i] = 0.25 * (double)i;
    prow = 1;
  } else {
    if (pv->cls > OC_UINT64 || !(nm_isvec(pv) || oc_numel(pv) == 1)) oc_error("%s: P must be a numeric vector", fn);
    np = oc_numel(pv);
    p = (double *)oc_malloc(sizeof(double) * (size_t)np);
    for (i = 0; i < np; i++) p[i] = pv->re[i];
    prow = pv->r == 1;
    if (is_pct) {
      for (i = 0; i < np; i++)
        if (p[i] < 0 || p[i] > 100) {
          free(p);
          oc_error("prctile: P values must range from 0 to 100");
        }
      for (i = 0; i < np; i++) p[i] /= 100;
    } else if (np == 1 && p[0] == floor(p[0]) && p[0] > 1) {
      oc_idx nq = (oc_idx)p[0];
      double den = p[0] + 1;
      free(p);
      p = (double *)oc_malloc(sizeof(double) * (size_t)nq);
      for (i = 0; i < nq; i++) p[i] = (double)(i + 1) / den;
      np = nq;
      prow = 1;
    } else {
      for (i = 0; i < np; i++)
        if (p[i] < 0 || p[i] > 1) {
          free(p);
          oc_error("quantile: P values must range from 0 to 1, unless specifying N evenly spaced cumulative probabilities");
        }
    }
  }
  if (method < 1 || method > 9) {
    free(p);
    oc_error("quantile: Unknown METHOD, '%d'", method);
  }
  out[0] = nm_quantile_impl(fn, x, p, np, have_dim, dimv, method, prow);
  free(p);
}
OCBC(quantile, OC_C_SINGLE1) { OC_BI_PROLOGUE; nm_quantile_args("quantile", 0, nin, in, out); }
OCBC(prctile, OC_C_SINGLE1) { OC_BI_PROLOGUE; nm_quantile_args("prctile", 1, nin, in, out); }


/* trapz (declared in builtins.def; the old octrt_lib.c version mishandled trapz (x, dim)) */
static void oc_bic_trapz(OV *const *caps, int nin, OV **in, int nout, OV **out);
OCB(trapz) {
  oc_bic_trapz(caps, nin, in, nout, out);
  oc_class_results(OC_C_SINGLE, nin - (nin == 3 || (nin == 2 && oc_numel(in[1]) == 1 && oc_numel(in[0]) != 1)), in, nout, out);
}
static void oc_bic_trapz(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  OV *x = NULL, *y, *o;
  int have_xy = 0, have_dim = 0, dim = 0, nd;
  oc_idx d[OC_MAXDIMS], od[OC_MAXDIMS], n, stride, outer, i, j, k;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 3) oc_error("Invalid call to trapz");
  if (nin == 3) {
    x = in[0];
    y = in[1];
    have_xy = have_dim = 1;
  } else if (nin == 2) {
    if (oc_numel(in[1]) == 1 && oc_numel(in[0]) != 1) {
      y = in[0];
      have_dim = 1;
    } else {
      x = in[0];
      y = in[1];
      have_xy = 1;
    }
  } else y = in[0];
  nm_req_real_num(y, "trapz");
  nd = nm_shape(y, d, 2);
  if (have_dim) {
    double dv = oc_to_double(in[nin - 1], "trapz");
    if (!(dv == floor(dv)) || !(1 <= dv && dv <= nd)) oc_error("trapz: DIM must be an integer and a valid dimension");
    dim = (int)dv - 1;
  } else dim = nm_defdim(d, nd);
  n = d[dim];
  stride = 1;
  for (k = 0; k < dim; k++) stride *= d[k];
  outer = 1;
  for (k = dim + 1; k < nd; k++) outer *= d[k];
  if (have_xy) {
    nm_req_real_num(x, "trapz");
    if (oc_numel(x) != 1) {
      if (nm_isvec(x)) {
        if (oc_numel(x) != n) oc_error("trapz: length of X and length of Y along DIM must match");
      } else if (!oc_dims_match(x, y)) oc_error("trapz: X and Y must have same shape");
    }
  }
  for (k = 0; k < nd; k++) od[k] = d[k];
  od[dim] = 1;
  o = nm_alloc_dims(OC_DOUBLE, nd, od);
  for (j = 0; j < outer; j++)
    for (i = 0; i < stride; i++) {
      oc_idx base = i + j * stride * n;
      double acc = 0;
      for (k = 1; k < n; k++) {
        double t = y->re[base + k * stride] + y->re[base + (k - 1) * stride];
        if (have_xy && oc_numel(x) != 1) {
          if (nm_isvec(x)) t = (x->re[k] - x->re[k - 1]) * t;
          else t = (x->re[base + k * stride] - x->re[base + (k - 1) * stride]) * t;
        }
        acc += t;
      }
      if (n < 2) acc = 0;
      o->re[i + j * stride] = (have_xy && oc_numel(x) == 1) ? x->re[0] * 0.5 * acc : 0.5 * acc;
    }
  out[0] = o;
}/* ================================================================== */
/* ODE: odeset/odeget, ode23/ode45 (explicit RK), ode15s/lsode (stiff)  */
/* ================================================================== */

static const char *const nm_ode_names[] = {"AbsTol", "BDF", "Events", "InitialSlope", "InitialStep", "JConstant", "JPattern", "Jacobian",
                                           "MStateDependence", "Mass", "MassSingular", "MaxOrder", "MaxStep", "MvPattern", "NonNegative",
                                           "NormControl", "OutputFcn", "OutputSel", "Refine", "RelTol", "Stats", "Vectorized"};
#define NM_NODE 22

static const char *nm_ieq_prefix(const char *a, const char *b) { /* b starts with a (case-insensitive) */
  size_t i;
  for (i = 0; a[i]; i++) {
    char x = a[i], y = b[i];
    if (!y) return NULL;
    if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
    if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
    if (x != y) return NULL;
  }
  return b;
}

/* index of a known option, -1 if none; errors when the abbreviation is ambiguous */
static int nm_ode_match(const char *name) {
  int k, hit = -1, nhit = 0, exact = -1;
  size_t l = strlen(name);
  for (k = 0; k < NM_NODE; k++)
    if (strlen(nm_ode_names[k]) == l && nm_ieq_prefix(name, nm_ode_names[k])) exact = k;
  if (exact >= 0) return exact;
  for (k = 0; k < NM_NODE; k++)
    if (nm_ieq_prefix(name, nm_ode_names[k])) {
      hit = k;
      nhit++;
    }
  if (nhit == 1) return hit;
  if (nhit > 1) {
    char buf[512] = "";
    size_t len = 0;
    int first = 1;
    for (k = 0; k < NM_NODE; k++)
      if (nm_ieq_prefix(name, nm_ode_names[k])) {
        len += (size_t)snprintf(buf + len, sizeof buf - len, "%s'%s'", first ? "" : ", ", nm_ode_names[k]);
        first = 0;
      }
    oc_error("argument '%s' matches more than one Parameter: %s.", name, buf);
  }
  return -1;
}

typedef struct {
  OV *val[NM_NODE];
  int nx;
  char **xname;
  OV **xval;
} NmOdeOpts;

static void nm_odeopts_init(NmOdeOpts *o) { memset(o, 0, sizeof *o); }
static void nm_odeopts_free(NmOdeOpts *o) {
  int k;
  for (k = 0; k < NM_NODE; k++) oc_unref(o->val[k]);
  for (k = 0; k < o->nx; k++) {
    free(o->xname[k]);
    oc_unref(o->xval[k]);
  }
  free(o->xname);
  free(o->xval);
}
static void nm_odeopts_set(NmOdeOpts *o, const char *name, OV *v) {
  int k = nm_ode_match(name);
  if (k >= 0) {
    oc_unref(o->val[k]);
    o->val[k] = oc_ref(v);
    return;
  }
  for (k = 0; k < o->nx; k++)
    if (!strcmp(o->xname[k], name)) {
      oc_unref(o->xval[k]);
      o->xval[k] = oc_ref(v);
      return;
    }
  o->xname = (char **)oc_realloc(o->xname, sizeof(char *) * (size_t)(o->nx + 1));
  o->xval = (OV **)oc_realloc(o->xval, sizeof(OV *) * (size_t)(o->nx + 1));
  o->xname[o->nx] = oc_strdup(name);
  o->xval[o->nx++] = oc_ref(v);
}

static int nm_cmp_cstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void nm_odeopts_parse(NmOdeOpts *o, int nin, OV **in, const char *fn) {
  int i = 0, f;
  while (i < nin) {
    OV *a = in[i];
    if (a->cls == OC_STRUCT) {
      for (f = 0; f < a->nf; f++) nm_odeopts_set(o, a->fn[f], a->sv[f]);
      i++;
    } else if (a->cls == OC_CHAR) {
      char *nm = oc_to_cstr(a);
      if (i + 1 >= nin) {
        free(nm);
        oc_error("%s: no value for parameter '%s'", fn, "?");
      }
      nm_odeopts_set(o, nm, in[i + 1]);
      free(nm);
      i += 2;
    } else oc_error("%s: argument must be a struct or a name/value pair", fn);
  }
}

static OV *nm_odeopts_to_struct(NmOdeOpts *o) {
  OV *s = oc_struct_new(1, 1);
  int k;
  for (k = 0; k < NM_NODE; k++) oc_struct_set(s, 0, nm_ode_names[k], o->val[k] ? oc_ref(o->val[k]) : oc_empty());
  if (o->nx) {
    int *ord = (int *)oc_malloc(sizeof(int) * (size_t)o->nx), q, r;
    for (q = 0; q < o->nx; q++) ord[q] = q;
    for (q = 1; q < o->nx; q++) {
      int t = ord[q];
      for (r = q - 1; r >= 0 && strcmp(o->xname[ord[r]], o->xname[t]) > 0; r--) ord[r + 1] = ord[r];
      ord[r + 1] = t;
    }
    for (q = 0; q < o->nx; q++) {
      oc_warning_id("Octave:invalid-input-arg", "odeset: unknown option \"%s\"\n", o->xname[ord[q]]);
      oc_struct_set(s, 0, o->xname[ord[q]], oc_ref(o->xval[ord[q]]));
    }
    free(ord);
  }
  (void)nm_cmp_cstr;
  return s;
}

OCB(odeset) {
  NmOdeOpts o;
  OC_BI_PROLOGUE;
  if (nin == 0 && nout == 0) {
    static const char *const lines[] = {
        "List of the most common ODE solver options.", "Default values are in square brackets.", "",
        "             AbsTol:  scalar or vector, >0, [1e-6]", "                BDF:  binary, {[\"off\"], \"on\"}",
        "             Events:  function_handle, []", "       InitialSlope:  vector, []", "        InitialStep:  scalar, >0, []",
        "           Jacobian:  matrix or function_handle, []", "          JConstant:  binary, {[\"off\"], \"on\"}",
        "           JPattern:  sparse matrix, []", "               Mass:  matrix or function_handle, []",
        "       MassSingular:  switch, {[\"maybe\"], \"no\", \"yes\"}", "           MaxOrder:  switch, {[5], 1, 2, 3, 4, }",
        "            MaxStep:  scalar, >0, []", "   MStateDependence:  switch, {[\"weak\"], \"none\", \"strong\"}",
        "          MvPattern:  sparse matrix, []", "        NonNegative:  vector of integers, []",
        "        NormControl:  binary, {[\"off\"], \"on\"}", "          OutputFcn:  function_handle, []",
        "          OutputSel:  scalar or vector, []", "             Refine:  scalar, integer, >0, []",
        "             RelTol:  scalar, >0, [1e-3]", "              Stats:  binary, {[\"off\"], \"on\"}",
        "         Vectorized:  binary, {[\"off\"], \"on\"}"};
    size_t k;
    for (k = 0; k < sizeof(lines) / sizeof(lines[0]); k++) printf("%s\n", lines[k]);
    return;
  }
  nm_odeopts_init(&o);
  nm_odeopts_parse(&o, nin, in, "odeset");
  out[0] = nm_odeopts_to_struct(&o);
  nm_odeopts_free(&o);
}

OCB(odeget) {
  OV *s, *v;
  char *f;
  int idx;
  OC_BI_PROLOGUE;
  oc_nargchk("odeget", nin, 2, 3);
  s = in[0];
  if (s->cls != OC_STRUCT || oc_numel(s) < 1) oc_error("odeget: ODE_OPT must be a non-empty struct");
  if (in[1]->cls != OC_CHAR || oc_numel(in[1]) < 1) oc_error("odeget: FIELD must be a non-empty string");
  f = oc_to_cstr(in[1]);
  idx = oc_struct_findfield(s, f);
  if (idx < 0) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", f);
    free(f);
    oc_error_id("Octave:odeget:InvalidPropName", "odeget: Unrecognized property name \"%s\".", buf);
  }
  free(f);
  v = oc_struct_get(s, 0, s->fn[idx]);
  if (oc_isempty(v) && v->cls != OC_CHAR) out[0] = nin == 3 ? oc_ref(in[2]) : oc_empty();
  else if (oc_isempty(v)) out[0] = nin == 3 ? oc_ref(in[2]) : oc_empty();
  else out[0] = oc_ref(v);
}

/* ---------------- lsode_options ---------------- */

static struct {
  int init;
  double rtol, hinit, hmax, hmin, maxord, steplimit, ml, mu;
  int stiff, banded;
  double *atol;
  oc_idx natol;
} nm_lso;

static void nm_lso_init(void) {
  if (nm_lso.init) return;
  nm_lso.init = 1;
  nm_lso.rtol = 1.4901161193847656e-08;
  nm_lso.hinit = -1;
  nm_lso.hmax = -1;
  nm_lso.hmin = 0;
  nm_lso.maxord = -1;
  nm_lso.steplimit = 100000;
  nm_lso.stiff = 1;
  nm_lso.banded = 0;
  nm_lso.atol = (double *)oc_malloc(sizeof(double));
  nm_lso.atol[0] = 1.4901161193847656e-08;
  nm_lso.natol = 1;
}

static const char *const nm_lso_keys[] = {"absolute tolerance", "relative tolerance", "integration method", "initial step size", "maximum order",
                                          "maximum step size", "minimum step size", "step limit", "jacobian type", "lower jacobian subdiagonals",
                                          "upper jacobian subdiagonals"};

static OV *nm_lso_get(int k) {
  switch (k) {
  case 0:
    if (nm_lso.natol == 1) return oc_scalar(nm_lso.atol[0]);
    else {
      OV *v = oc_alloc(OC_DOUBLE, nm_lso.natol, 1);
      memcpy(v->re, nm_lso.atol, sizeof(double) * (size_t)nm_lso.natol);
      return v;
    }
  case 1: return oc_scalar(nm_lso.rtol);
  case 2: return oc_str(nm_lso.stiff ? "stiff" : "non-stiff");
  case 3: return oc_scalar(nm_lso.hinit);
  case 4: return oc_scalar(nm_lso.maxord);
  case 5: return oc_scalar(nm_lso.hmax);
  case 6: return oc_scalar(nm_lso.hmin);
  case 7: return oc_scalar(nm_lso.steplimit);
  case 8: return oc_str(nm_lso.banded ? "banded" : "full");
  case 9: return oc_scalar(nm_lso.ml);
  default: return oc_scalar(nm_lso.mu);
  }
}

OCB(lsode_options) {
  int k, hit = -1;
  OC_BI_PROLOGUE;
  nm_lso_init();
  if (nin > 2) oc_error("Invalid call to lsode_options");
  if (nin == 0) {
    printf("\nOptions for LSODE include:\n\n  keyword                                             value\n  -------                                             -----\n");
    for (k = 0; k < 11; k++) {
      OV *v = nm_lso_get(k);
      char buf[160];
      if (v->cls == OC_CHAR) {
        char *s = oc_to_cstr(v);
        snprintf(buf, sizeof buf, "%s", s);
        free(s);
      } else if (oc_numel(v) == 1) snprintf(buf, sizeof buf, "%.6g", v->re[0]);
      else {
        oc_idx q;
        size_t l = 0;
        buf[0] = 0;
        for (q = 0; q < oc_numel(v) && l < 140; q++) l += (size_t)snprintf(buf + l, sizeof buf - l, "%s%.6g", q ? " " : "", v->re[q]);
      }
      printf("  %-52s%s\n", nm_lso_keys[k], buf);
      oc_unref(v);
    }
    printf("\n");
    return;
  }
  if (in[0]->cls != OC_CHAR) oc_error("lsode_options: expecting keyword as first argument");
  {
    char *kw = oc_to_cstr(in[0]);
    size_t l = strlen(kw);
    for (k = 0; k < 11; k++) {
      size_t q;
      int ok = strlen(nm_lso_keys[k]) >= l;
      for (q = 0; ok && q < l; q++) {
        char a = kw[q], b = nm_lso_keys[k][q];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (a != b) ok = 0;
      }
      if (ok) {
        hit = k;
        break;
      }
    }
    if (hit < 0) {
      oc_warning("lsode_options: no match for `%s'", kw);
      free(kw);
      return;
    }
    free(kw);
  }
  if (nin == 1) {
    out[0] = nm_lso_get(hit);
    return;
  }
  {
    OV *v = in[1];
    switch (hit) {
    case 0: {
      oc_idx n = oc_numel(v), q;
      if (v->cls > OC_UINT64 || n < 1) oc_error("lsode_options: absolute tolerance must be a numeric vector");
      free(nm_lso.atol);
      nm_lso.atol = (double *)oc_malloc(sizeof(double) * (size_t)n);
      for (q = 0; q < n; q++) nm_lso.atol[q] = v->re[q];
      nm_lso.natol = n;
      break;
    }
    case 1: nm_lso.rtol = oc_to_double(v, "lsode_options"); break;
    case 2: {
      char *s;
      if (v->cls != OC_CHAR) oc_error("lsode_options: expecting a string value for method");
      s = oc_to_cstr(v);
      if (!strcmp(s, "stiff") || !strcmp(s, "bdf")) nm_lso.stiff = 1;
      else if (!strcmp(s, "non-stiff") || !strcmp(s, "adams")) nm_lso.stiff = 0;
      else {
        free(s);
        oc_error("lsode_options: method must be \"stiff\", \"bdf\", \"non-stiff\", or \"adams\"");
      }
      free(s);
      break;
    }
    case 3: nm_lso.hinit = oc_to_double(v, "lsode_options"); break;
    case 4: nm_lso.maxord = oc_to_double(v, "lsode_options"); break;
    case 5: nm_lso.hmax = oc_to_double(v, "lsode_options"); break;
    case 6: nm_lso.hmin = oc_to_double(v, "lsode_options"); break;
    case 7: nm_lso.steplimit = oc_to_double(v, "lsode_options"); break;
    case 8: {
      char *s;
      if (v->cls != OC_CHAR) oc_error("lsode_options: expecting a string value for jacobian type");
      s = oc_to_cstr(v);
      nm_lso.banded = !strcmp(s, "banded");
      free(s);
      break;
    }
    case 9: nm_lso.ml = oc_to_double(v, "lsode_options"); break;
    default: nm_lso.mu = oc_to_double(v, "lsode_options"); break;
    }
  }
}

/* ---------------- hamming / hanning ---------------- */

static void nm_window(const char *fn, int nin, OV **in, OV **out, int hann) {
  double m;
  int periodic = 0;
  oc_idx n, i;
  OV *w;
  if (nin < 1 || nin > 2) oc_error("Invalid call to %s", fn);
  m = oc_to_double(in[0], fn);
  if (!(oc_numel(in[0]) == 1 && m == floor(m) && m > 0)) oc_error("%s: M must be a positive integer", fn);
  if (nin == 2) {
    char *s;
    if (in[1]->cls != OC_CHAR) oc_error("%s: window type must be either \"periodic\" or \"symmetric\"", fn);
    s = oc_to_cstr(in[1]);
    if (!strcmp(s, "periodic")) periodic = 1;
    else if (strcmp(s, "symmetric")) {
      free(s);
      oc_error("%s: window type must be either \"periodic\" or \"symmetric\"", fn);
    }
    free(s);
  }
  n = (oc_idx)m;
  w = oc_alloc(OC_DOUBLE, n, 1);
  if (n == 1) {
    w->re[0] = 1;
  } else {
    double N = periodic ? (double)n : (double)(n - 1);
    for (i = 0; i < n; i++) {
      double arg = 2 * NM_PI * (double)i / N;
      w->re[i] = hann ? 0.5 - 0.5 * cos(arg) : 0.54 - 0.46 * cos(arg);
    }
  }
  out[0] = w;
}
OCBC(hamming, OC_C_SINGLE1) { OC_BI_PROLOGUE; nm_window("hamming", nin, in, out, 0); }
OCBC(hanning, OC_C_SINGLE1) { OC_BI_PROLOGUE; nm_window("hanning", nin, in, out, 1); }

/* ---------------- explicit Runge-Kutta solvers (ode23, ode45), following integrate_adaptive ---------------- */

typedef struct {
  OV *fh;
  int nextra;
  OV **extra;
  oc_idx n;
  int swap;          /* lsode: f (x, t) */
  OV *mass_fh;       /* function handle returning the mass matrix */
  int mass_state;    /* mass function takes (t, x) */
  int nfev;
  const char *name;
} NmOdeFn;

static void nm_ode_eval(NmOdeFn *F, double t, const double *x, double *dx) {
  OV *a[16], *xv, *tv, *r = NULL;
  int na = 0, k;
  oc_idx i;
  if (F->nextra > 12) oc_error("%s: too many extra arguments", F->name);
  xv = oc_alloc(OC_DOUBLE, F->n, 1);
  memcpy(xv->re, x, sizeof(double) * (size_t)F->n);
  tv = oc_scalar(t);
  if (F->swap) {
    a[na++] = xv;
    a[na++] = tv;
  } else {
    a[na++] = tv;
    a[na++] = xv;
  }
  for (k = 0; k < F->nextra; k++) a[na++] = F->extra[k];
  oc_call(F->fh, na, a, 1, &r);
  if (!r) oc_error("%s: FCN returned no value", F->name);
  if (r->sp) {
    OV *f = oc_sp_full(r);
    oc_unref(r);
    r = f;
  }
  if (r->cls > OC_UINT64 || oc_numel(r) != F->n) {
    oc_unref(xv);
    oc_unref(tv);
    oc_unref(r);
    oc_error("%s: FCN must return a vector of length %lld", F->name, (long long)F->n);
  }
  for (i = 0; i < F->n; i++) dx[i] = r->re[i];
  if (F->mass_fh) {
    OV *m, *sol, *margs[16];
    int nm = 0;
    if (F->mass_state) {
      margs[nm++] = tv;
      margs[nm++] = xv;
    } else margs[nm++] = tv;
    for (k = 0; k < F->nextra; k++) margs[nm++] = F->extra[k];
    m = NULL;
    oc_call(F->mass_fh, nm, margs, 1, &m);
    sol = oc_mldivide(m, r);
    for (i = 0; i < F->n; i++) dx[i] = sol->re[i];
    oc_unref(m);
    oc_unref(sol);
  }
  F->nfev++;
  oc_unref(xv);
  oc_unref(tv);
  oc_unref(r);
}

typedef struct {
  double *t, *x;
  oc_idx n, cnt, cap;
} NmSeries;
static void nm_series_push(NmSeries *s, double t, const double *x) {
  if (s->cnt == s->cap) {
    s->cap = s->cap * 2 + 16;
    s->t = (double *)oc_realloc(s->t, sizeof(double) * (size_t)s->cap);
    s->x = (double *)oc_realloc(s->x, sizeof(double) * (size_t)(s->cap * s->n));
  }
  s->t[s->cnt] = t;
  memcpy(s->x + s->cnt * s->n, x, sizeof(double) * (size_t)s->n);
  s->cnt++;
}

static double nm_absrel_norm(const double *x, const double *xold, const double *y, oc_idx n, const double *atol, oc_idx nat, double rtol, int normcontrol) {
  oc_idx i;
  if (normcontrol) {
    double nx = 0, no = 0, ne = 0, sc, at = 0;
    for (i = 0; i < n; i++) {
      nx += x[i] * x[i];
      no += xold[i] * xold[i];
      ne += (x[i] - y[i]) * (x[i] - y[i]);
    }
    for (i = 0; i < nat; i++)
      if (atol[i] > at) at = atol[i];
    sc = fmax(at, rtol * fmax(sqrt(nx), sqrt(no)));
    return sqrt(ne) / sc;
  } else {
    double r = 0;
    for (i = 0; i < n; i++) {
      double sc = fmax(atol[nat == 1 ? 0 : i], rtol * fmax(fabs(x[i]), fabs(xold[i]))), v = fabs(x[i] - y[i]) / sc;
      if (v > r || v != v) r = v;
    }
    return r;
  }
}

static double nm_start_step(int order, NmOdeFn *F, double t0, const double *x0, const double *atol, oc_idx nat, double rtol, int normcontrol) {
  oc_idx n = F->n, i;
  double *y = (double *)oc_malloc(sizeof(double) * (size_t)n), *x1 = (double *)oc_malloc(sizeof(double) * (size_t)n),
         *yh = (double *)oc_malloc(sizeof(double) * (size_t)n), *z = (double *)oc_calloc((size_t)n, sizeof(double)), *dd = (double *)oc_malloc(sizeof(double) * (size_t)n);
  double d0, d1, d2, h0, h1, h;
  d0 = nm_absrel_norm(x0, x0, z, n, atol, nat, rtol, normcontrol);
  nm_ode_eval(F, t0, x0, y);
  d1 = nm_absrel_norm(y, y, z, n, atol, nat, rtol, normcontrol);
  if (d0 < 1e-5 || d1 < 1e-5) h0 = 1e-6;
  else h0 = .01 * (d0 / d1);
  for (i = 0; i < n; i++) x1[i] = x0[i] + h0 * y[i];
  nm_ode_eval(F, t0 + h0, x1, yh);
  for (i = 0; i < n; i++) dd[i] = yh[i] - y[i];
  d2 = (1 / h0) * nm_absrel_norm(dd, dd, z, n, atol, nat, rtol, normcontrol);
  if (fmax(d1, d2) <= 1e-15) h1 = fmax(1e-6, h0 * 1e-3);
  else h1 = pow(1e-2 / fmax(d1, d2), 1.0 / (double)(order + 1));
  h = fmin(100 * h0, h1);
  free(y); free(x1); free(yh); free(z); free(dd);
  return h;
}

static void nm_rk_interp(int order, double t0, double t1, const double *x0, const double *x1, const double *k, int nk, oc_idx n, double tq, double *xq) {
  double dt = t1 - t0, s = (tq - t0) / dt;
  oc_idx i;
  if (order == 3) {
    double c1 = (1 + 2 * s) * pow(1 - s, 2), c2 = s * pow(1 - s, 2) * dt, c3 = (3 - 2 * s) * pow(s, 2), c4 = (s - 1) * pow(s, 2) * dt;
    for (i = 0; i < n; i++) xq[i] = c1 * x0[i] + c2 * k[i] + c3 * x1[i] + c4 * k[i + (nk - 1) * n];
  } else {
    static const double cu[7] = {6025192743.0 / 30085553152.0, 0.0, 51252292925.0 / 65400821598.0, -2691868925.0 / 45128329728.0,
                                 187940372067.0 / 1594534317056.0, -1776094331.0 / 19743644256.0, 11237099.0 / 235043384.0};
    double s2 = pow(s, 2), s3 = pow(s, 3), s4 = pow(s, 4);
    double c1 = 1 - 11 * s2 + 18 * s3 - 8 * s4, c2 = s - 4 * s2 + 5 * s3 - 2 * s4, c3 = 16 * s2 - 32 * s3 + 16 * s4, c4 = -5 * s2 + 14 * s3 - 8 * s4,
           c5 = s2 - 3 * s3 + 2 * s4;
    for (i = 0; i < n; i++) {
      double acc = 0, uh;
      int j;
      for (j = 0; j < 7; j++) acc += k[i + j * n] * cu[j];
      uh = x0[i] + (1.0 / 2.0) * dt * acc;
      xq[i] = c1 * x0[i] + c2 * (dt * k[i]) + c3 * uh + c4 * x1[i] + c5 * (dt * k[i + 6 * n]);
    }
  }
}

/* one step of the Runge-Kutta pair; k has n x nk entries (first column preset when fsal != 0) */
static void nm_rk_step(int order, NmOdeFn *F, double t, const double *x, double dt, double t_next, int fsal, double *k, double *xnext, double *xest) {
  oc_idx n = F->n, i;
  int j, m;
  double *xt = (double *)oc_malloc(sizeof(double) * (size_t)n);
  if (order == 3) {
    static const double c[3] = {2.0 / 9, 1.0 / 3, 4.0 / 9}, cp[4] = {7.0 / 24, 1.0 / 4, 1.0 / 3, 1.0 / 8};
    double a21 = dt * (1.0 / 2), a32 = dt * (3.0 / 4);
    if (!fsal) nm_ode_eval(F, t, x, k);
    for (i = 0; i < n; i++) xt[i] = x[i] + k[i] * a21;
    nm_ode_eval(F, t + dt * (1.0 / 2), xt, k + n);
    for (i = 0; i < n; i++) xt[i] = x[i] + k[i + n] * a32;
    nm_ode_eval(F, t + dt * (3.0 / 4), xt, k + 2 * n);
    for (i = 0; i < n; i++) {
      double acc = 0;
      for (j = 0; j < 3; j++) acc += k[i + j * n] * (dt * c[j]);
      xnext[i] = x[i] + acc;
    }
    nm_ode_eval(F, t_next, xnext, k + 3 * n);
    for (i = 0; i < n; i++) {
      double acc = 0;
      for (j = 0; j < 4; j++) acc += k[i + j * n] * (dt * cp[j]);
      xest[i] = x[i] + acc;
    }
  } else {
    static const double a[6][6] = {{0, 0, 0, 0, 0, 0},
                                   {1.0 / 5, 0, 0, 0, 0, 0},
                                   {3.0 / 40, 9.0 / 40, 0, 0, 0, 0},
                                   {44.0 / 45, -56.0 / 15, 32.0 / 9, 0, 0, 0},
                                   {19372.0 / 6561, -25360.0 / 2187, 64448.0 / 6561, -212.0 / 729, 0, 0},
                                   {9017.0 / 3168, -355.0 / 33, 46732.0 / 5247, 49.0 / 176, -5103.0 / 18656, 0}};
    static const double b[7] = {0, 1.0 / 5, 3.0 / 10, 4.0 / 5, 8.0 / 9, 1, 1};
    static const double c[6] = {35.0 / 384, 0, 500.0 / 1113, 125.0 / 192, -2187.0 / 6784, 11.0 / 84};
    static const double cp[7] = {5179.0 / 57600, 0, 7571.0 / 16695, 393.0 / 640, -92097.0 / 339200, 187.0 / 2100, 1.0 / 40};
    if (!fsal) nm_ode_eval(F, t, x, k);
    for (j = 1; j < 6; j++) {
      for (i = 0; i < n; i++) {
        double acc = 0;
        for (m = 0; m < j; m++) acc += k[i + m * n] * (dt * a[j][m]);
        xt[i] = x[i] + acc;
      }
      nm_ode_eval(F, t + dt * b[j], xt, k + j * n);
    }
    for (i = 0; i < n; i++) {
      double acc = 0;
      for (j = 0; j < 6; j++) acc += k[i + j * n] * (dt * c[j]);
      xnext[i] = x[i] + acc;
    }
    nm_ode_eval(F, t_next, xnext, k + 6 * n);
    for (i = 0; i < n; i++) {
      double acc = 0;
      for (j = 0; j < 7; j++) acc += k[i + j * n] * (dt * cp[j]);
      xest[i] = x[i] + acc;
    }
  }
  free(xt);
}

static void nm_kahan(double *sum, double *comp, double term) {
  double y = term - *comp, t = *sum + y;
  *comp = (t - *sum) - y;
  *sum = t;
}

typedef struct {
  NmSeries ode, outp;
  int nsteps, ncycles;
} NmRkResult;

static void nm_integrate_adaptive(int order, NmOdeFn *F, const double *tspan, int nt, const double *x0, const double *atol, oc_idx nat, double rtol,
                                  double dt0, int have_dt0, double hmax, int refine, int normcontrol, const OV *nonneg, NmRkResult *R) {
  oc_idx n = F->n, i;
  int fixed_times = nt > 2, nk = order == 3 ? 4 : 7, dir = tspan[nt - 1] > tspan[0] ? 1 : -1, have_k = 0, iout = 0;
  double t_old = tspan[0], t_new, dt, comp = 0, facmin = 0.8, facmax = 1.5, fac = pow(0.38, 1.0 / (double)(order + 1));
  double *x_old = (double *)oc_malloc(sizeof(double) * (size_t)n), *x_new = (double *)oc_malloc(sizeof(double) * (size_t)n),
         *x_est = (double *)oc_malloc(sizeof(double) * (size_t)n), *k = (double *)oc_malloc(sizeof(double) * (size_t)(n * nk)),
         *kold = (double *)oc_malloc(sizeof(double) * (size_t)(n * nk)), *xq = (double *)oc_malloc(sizeof(double) * (size_t)n);
  int ireject = 0;
  memset(R, 0, sizeof *R);
  R->ode.n = R->outp.n = n;
  memcpy(x_old, x0, sizeof(double) * (size_t)n);
  nm_series_push(&R->ode, t_old, x_old);
  nm_series_push(&R->outp, t_old, x_old);
  dt = have_dt0 ? dt0 : nm_start_step(order, F, t_old, x_old, atol, nat, rtol, normcontrol) * (double)dir;
  dt = (double)dir * fmin(fabs(dt), hmax);
  if (refine < 1) refine = 1;
  while (dir * t_old < dir * tspan[nt - 1]) {
    double err, t_next;
    t_new = t_old;
    nm_kahan(&t_new, &comp, dt);
    t_next = t_new;
    if (have_k) memcpy(k, kold, sizeof(double) * (size_t)n); /* FSAL: last stage of the previous step */
    if (have_k) {
      /* kold holds the previous k; its last column is the first stage of this step */
      memcpy(k, kold + (nk - 1) * n, sizeof(double) * (size_t)n);
    }
    nm_rk_step(order, F, t_old, x_old, dt, t_next, have_k, k, x_new, x_est);
    R->ncycles++;
    if (nonneg)
      for (i = 0; i < oc_numel(nonneg); i++) {
        oc_idx q = (oc_idx)nonneg->re[i] - 1;
        if (q >= 0 && q < n) {
          /* Octave reflects NonNegative components with abs() after
           * each step (verified against the oracle; not a clamp). */
          x_new[q] = fabs(x_new[q]);
          x_est[q] = fabs(x_est[q]);
        }
      }
    err = nm_absrel_norm(x_new, x_old, x_est, n, atol, nat, rtol, normcontrol);
    if (err <= 1) {
      R->nsteps++;
      ireject = 0;
      nm_series_push(&R->ode, t_new, x_new);
      if (fixed_times) {
        int q;
        for (q = iout + 1; q < nt; q++) {
          if (dir * tspan[q] > dir * t_old && dir * tspan[q] <= dir * t_new) {
            nm_rk_interp(order, t_old, t_new, x_old, x_new, k, nk, n, tspan[q], xq);
            nm_series_push(&R->outp, tspan[q], xq);
            iout = q;
          } else if (dir * tspan[q] > dir * t_new) break;
        }
      } else if (refine > 1) {
        int r;
        for (r = 1; r <= refine; r++) {
          double tq = t_old + (t_new - t_old) * (double)r / (double)refine;
          if (r == refine) tq = t_new;
          nm_rk_interp(order, t_old, t_new, x_old, x_new, k, nk, n, tq, xq);
          nm_series_push(&R->outp, tq, xq);
        }
      } else nm_series_push(&R->outp, t_new, x_new);
      t_old = t_new;
      memcpy(x_old, x_new, sizeof(double) * (size_t)n);
      memcpy(kold, k, sizeof(double) * (size_t)(n * nk));
      have_k = 1;
    } else {
      ireject++;
      if (ireject >= 5000)
        oc_error("integrate_adaptive: Solving was not successful.  The iterative integration loop exited at time t = %f before the endpoint at "
                 "tend = %f was reached.  This happened because the iterative integration loop did not find a valid solution at this time stamp.  Try "
                 "to reduce the value of 'InitialStep' and/or 'MaxStep' with the command 'odeset'.\n",
                 t_old, tspan[nt - 1]);
    }
    err += DBL_EPSILON;
    dt *= fmin(facmax, fmax(facmin, fac * pow(1 / err, 1.0 / (double)(order + 1))));
    dt = (double)dir * fmin(fabs(dt), hmax);
    {
      double tl = R->ode.t[R->ode.cnt - 1], sp = nextafter(fabs(tl), INFINITY) - fabs(tl);
      if (!(fabs(dt) > sp)) break;
    }
    dt = (double)dir * fmin(fabs(dt), fabs(tspan[nt - 1] - t_old));
  }
  if (dir * R->ode.t[R->ode.cnt - 1] < dir * tspan[nt - 1])
    oc_warning_id("integrate_adaptive:unexpected_termination",
                  " Solving was not successful.  The iterative integration loop exited at time t = %f before the endpoint at tend = %f was reached.  "
                  "This may happen if the stepsize becomes too small.  Try to reduce the value of 'InitialStep' and/or 'MaxStep' with the command 'odeset'.",
                  R->ode.t[R->ode.cnt - 1], tspan[nt - 1]);
  free(x_old); free(x_new); free(x_est); free(k); free(kold); free(xq);
}

/* option fetch helpers */
static OV *nm_ofield(const OV *opts, const char *name) {
  OV *v;
  if (!opts || opts->cls != OC_STRUCT || oc_numel(opts) < 1) return NULL;
  v = oc_struct_get(opts, 0, name);
  if (!v || oc_isempty(v)) return NULL;
  return v;
}
static int nm_ostr_on(const OV *opts, const char *name) {
  OV *v = nm_ofield(opts, name);
  return v && v->cls == OC_CHAR && oc_str_ieq(v, "on");
}

static OV *nm_fn_arg(OV *f, const char *solver) {
  if (f->cls == OC_FUNC) return oc_ref(f);
  if (f->cls == OC_CHAR) {
    char *nm = oc_to_cstr(f);
    oc_fn p = oc_lookup_fn(nm);
    char buf[200];
    OV *h;
    if (!p) {
      snprintf(buf, sizeof buf, "%s", nm);
      free(nm);
      oc_error_id("Octave:invalid-input-arg", "%s: function \"%s\" not found", solver, buf);
    }
    h = oc_fhandle(p, nm);
    free(nm);
    return h;
  }
  oc_error_id("Octave:invalid-input-arg", "%s: FCN must be a valid function handle", solver);
  return NULL;
}

static void nm_ode_common_args(const char *solver, int nin, OV **in, OV **fh, const OV **opts, int *nextra, OV ***extra, double **tspan, int *nt,
                               double **y0, oc_idx *n) {
  OV *tr = in[1], *init = in[2];
  oc_idx i;
  if (nin < 3) oc_error("Invalid call to %s", solver);
  if (tr->cls > OC_UINT64 || !(nm_isvec(tr)) || tr->cls == OC_CHAR) oc_error_id("Octave:invalid-input-arg", "%s: TRANGE must be a numeric vector", solver);
  if (oc_numel(tr) < 2) oc_error_id("Octave:invalid-input-arg", "%s: TRANGE must contain at least 2 elements", solver);
  if (tr->re[1] == tr->re[0]) oc_error_id("Octave:invalid-input-arg", "%s: invalid time span, TRANGE(1) == TRANGE(2)", solver);
  /* C80: tspan must be monotonic (the fixed-times interpolation loop
   * assumes it); only the 2-element case was checked before. */
  {
    double dir = tr->re[oc_numel(tr) - 1] > tr->re[0] ? 1 : -1;
    for (i = 1; i < oc_numel(tr); i++)
      if (dir * tr->re[i] <= dir * tr->re[i - 1])
        oc_error_id("Octave:invalid-input-arg", "%s: TRANGE must be monotonic", solver);
  }
  if (init->cls > OC_UINT64 || init->cls == OC_CHAR || !(nm_isvec(init) || oc_numel(init) == 1)) oc_error_id("Octave:invalid-input-arg", "%s: INIT must be a numeric vector", solver);
  *fh = nm_fn_arg(in[0], solver);
  *nt = (int)oc_numel(tr);
  *tspan = (double *)oc_malloc(sizeof(double) * (size_t)*nt);
  for (i = 0; i < *nt; i++) (*tspan)[i] = tr->re[i];
  *n = oc_numel(init);
  *y0 = (double *)oc_malloc(sizeof(double) * (size_t)*n);
  for (i = 0; i < *n; i++) (*y0)[i] = init->re[i];
  *opts = NULL;
  *nextra = 0;
  *extra = NULL;
  if (nin >= 4) {
    if (in[3]->cls != OC_STRUCT) {
      *nextra = nin - 3;
      *extra = in + 3;
    } else {
      *opts = in[3];
      *nextra = nin - 4;
      *extra = in + 4;
    }
  }
}

static OV *nm_series_to_t(const NmSeries *s, int row) {
  OV *t = oc_alloc(OC_DOUBLE, row ? 1 : s->cnt, row ? s->cnt : 1);
  memcpy(t->re, s->t, sizeof(double) * (size_t)s->cnt);
  return t;
}
static OV *nm_series_to_x(const NmSeries *s, int rows_are_times) {
  oc_idx i, k;
  OV *x = rows_are_times ? oc_alloc(OC_DOUBLE, s->cnt, s->n) : oc_alloc(OC_DOUBLE, s->n, s->cnt);
  for (i = 0; i < s->cnt; i++)
    for (k = 0; k < s->n; k++) {
      if (rows_are_times) x->re[i + k * s->cnt] = s->x[k + i * s->n];
      else x->re[k + i * s->n] = s->x[k + i * s->n];
    }
  return x;
}

static void nm_ode_rk_builtin(const char *solver, int order, int refine_default, int nin, OV **in, int nout, OV **out) {
  OV *fh, **extra;
  const OV *opts;
  int nextra, nt, normcontrol, refine;
  double *tspan, *y0, rtol = 1e-3, hmax, dt0 = 0;
  oc_idx n, i;
  double *atol;
  oc_idx nat = 1;
  NmOdeFn F;
  NmRkResult R;
  OV *v, *nonneg = NULL;
  int have_dt0 = 0;
  nm_ode_common_args(solver, nin, in, &fh, &opts, &nextra, &extra, &tspan, &nt, &y0, &n);
  memset(&F, 0, sizeof F);
  F.fh = fh;
  F.nextra = nextra;
  F.extra = extra;
  F.n = n;
  F.name = solver;
  atol = (double *)oc_malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
  atol[0] = 1e-6;
  if ((v = nm_ofield(opts, "AbsTol")) != NULL) {
    nat = oc_numel(v);
    if (nat != 1 && nat != n) oc_error("%s: AbsTol must be a scalar or a vector of the same length as INIT", solver);
    for (i = 0; i < nat; i++) atol[i] = v->re[i];
  }
  if ((v = nm_ofield(opts, "RelTol")) != NULL) rtol = oc_to_double(v, solver);
  hmax = 0.1 * fabs(tspan[nt - 1] - tspan[0]);
  if ((v = nm_ofield(opts, "MaxStep")) != NULL) hmax = oc_to_double(v, solver);
  refine = refine_default;
  if ((v = nm_ofield(opts, "Refine")) != NULL) refine = (int)oc_to_double(v, solver);
  if (nt > 2) refine = 1;
  normcontrol = nm_ostr_on(opts, "NormControl");
  if ((v = nm_ofield(opts, "InitialStep")) != NULL) {
    dt0 = (tspan[nt - 1] > tspan[0] ? 1.0 : -1.0) * oc_to_double(v, solver);
    have_dt0 = 1;
  }
  if ((v = nm_ofield(opts, "Mass")) != NULL && v->cls == OC_FUNC) {
    F.mass_fh = v;
    F.mass_state = !(nm_ofield(opts, "MStateDependence") && oc_str_ieq(nm_ofield(opts, "MStateDependence"), "none"));
  }
  /* A constant Mass matrix is silently ignored by Octave's ode23/ode45
   * (only a mass function handle is honoured); match the oracle. */
  if ((v = nm_ofield(opts, "NonNegative")) != NULL && !nm_ofield(opts, "Mass")) nonneg = v;
  if (nout == 0) oc_error("%s: plotting is not available; call with output arguments", solver);
  nm_integrate_adaptive(order, &F, tspan, nt, y0, atol, nat, rtol, dt0, have_dt0, hmax, refine, normcontrol, nonneg, &R);
  if (nm_ostr_on(opts, "Stats")) {
    printf("Number of successful steps: %d\n", R.nsteps);
    printf("Number of failed attempts:  %d\n", R.ncycles - R.nsteps);
    printf("Number of function calls:   %d\n", (order == 3 ? 3 : 6) * R.ncycles + 1);
  }
  if (nout == 1) {
    OV *s = oc_struct_new(1, 1);
    oc_struct_set(s, 0, "x", nm_series_to_t(&R.ode, 1));
    oc_struct_set(s, 0, "y", nm_series_to_x(&R.ode, 0));
    oc_struct_set(s, 0, "solver", oc_str(solver));
    out[0] = s;
  } else {
    out[0] = nm_series_to_t(&R.outp, 0);
    out[1] = nm_series_to_x(&R.outp, 1);
    for (i = 2; i < nout && i < 5; i++) out[i] = oc_empty();
  }
  free(R.ode.t); free(R.ode.x); free(R.outp.t); free(R.outp.x);
  free(tspan); free(y0); free(atol);
  oc_unref(fh);
}

OCB(ode23) { OC_BI_PROLOGUE; nm_ode_rk_builtin("ode23", 3, 1, nin, in, nout, out); }
OCB(ode45) { OC_BI_PROLOGUE; nm_ode_rk_builtin("ode45", 5, 4, nin, in, nout, out); }

/* ---------------- stiff solver: Radau IIA (order 5) with step doubling ---------------- */

static int nm_dense_lu(double *A, int *piv, int m) {
  int i, j, k;
  for (k = 0; k < m; k++) {
    int p = k;
    double mx = fabs(A[k + k * m]);
    for (i = k + 1; i < m; i++)
      if (fabs(A[i + k * m]) > mx) {
        mx = fabs(A[i + k * m]);
        p = i;
      }
    piv[k] = p;
    if (mx == 0) return -1;
    if (p != k)
      for (j = 0; j < m; j++) {
        double t = A[k + j * m];
        A[k + j * m] = A[p + j * m];
        A[p + j * m] = t;
      }
    for (i = k + 1; i < m; i++) {
      double f = A[i + k * m] /= A[k + k * m];
      if (f != 0)
        for (j = k + 1; j < m; j++) A[i + j * m] -= f * A[k + j * m];
    }
  }
  return 0;
}
static void nm_dense_lusolve(const double *A, const int *piv, int m, double *b) {
  int i, k;
  for (k = 0; k < m; k++) {
    double t;
    if (piv[k] != k) {
      t = b[k];
      b[k] = b[piv[k]];
      b[piv[k]] = t;
    }
    for (i = k + 1; i < m; i++) b[i] -= A[i + k * m] * b[k];
  }
  for (k = m - 1; k >= 0; k--) {
    b[k] /= A[k + k * m];
    for (i = 0; i < k; i++) b[i] -= A[i + k * m] * b[k];
  }
}

static void nm_fd_jac(NmOdeFn *F, double t, const double *y, const double *f0, double *J) {
  oc_idx n = F->n, i, j;
  double *yp = (double *)oc_malloc(sizeof(double) * (size_t)n), *fp = (double *)oc_malloc(sizeof(double) * (size_t)n);
  memcpy(yp, y, sizeof(double) * (size_t)n);
  for (j = 0; j < n; j++) {
    double d = sqrt(DBL_EPSILON) * fmax(fabs(y[j]), 1e-3);
    yp[j] = y[j] + d;
    d = yp[j] - y[j];
    nm_ode_eval(F, t, yp, fp);
    for (i = 0; i < n; i++) J[i + j * n] = (fp[i] - f0[i]) / d;
    yp[j] = y[j];
  }
  free(yp);
  free(fp);
}

/* one Radau IIA step of size h from (t,y) with Jacobian J; returns 0 on success */
static int nm_radau_step(NmOdeFn *F, double t, const double *y, double h, const double *J, const double *atol, oc_idx nat, double rtol, double *ynew) {
  static const double s6 = 2.449489742783178;
  const double c[3] = {(4 - s6) / 10, (4 + s6) / 10, 1};
  const double A[3][3] = {{(88 - 7 * s6) / 360, (296 - 169 * s6) / 1800, (-2 + 3 * s6) / 225},
                          {(296 + 169 * s6) / 1800, (88 + 7 * s6) / 360, (-2 - 3 * s6) / 225},
                          {(16 - s6) / 36, (16 + s6) / 36, 1.0 / 9}};
  oc_idx n = F->n, i, j;
  int m = (int)(3 * n), it, a, b, rc;
  double *M = (double *)oc_malloc(sizeof(double) * (size_t)m * (size_t)m), *Z = (double *)oc_calloc((size_t)m, sizeof(double)),
         *G = (double *)oc_malloc(sizeof(double) * (size_t)m), *Fv = (double *)oc_malloc(sizeof(double) * (size_t)m),
         *yt = (double *)oc_malloc(sizeof(double) * (size_t)n);
  int *piv = (int *)oc_malloc(sizeof(int) * (size_t)m);
  int ok = -1;
  for (a = 0; a < 3; a++)
    for (b = 0; b < 3; b++)
      for (j = 0; j < n; j++)
        for (i = 0; i < n; i++) M[(a * n + i) + (b * n + j) * m] = (a == b && i == j ? 1.0 : 0.0) - h * A[a][b] * J[i + j * n];
  rc = nm_dense_lu(M, piv, m);
  if (rc == 0) {
    double prev = 1e300;
    for (it = 0; it < 15; it++) {
      double dn = 0;
      for (a = 0; a < 3; a++) {
        for (i = 0; i < n; i++) yt[i] = y[i] + Z[a * n + i];
        nm_ode_eval(F, t + c[a] * h, yt, Fv + a * n);
      }
      for (a = 0; a < 3; a++)
        for (i = 0; i < n; i++) {
          double s = 0;
          for (b = 0; b < 3; b++) s += A[a][b] * Fv[b * n + i];
          G[a * n + i] = -(Z[a * n + i] - h * s);
        }
      nm_dense_lusolve(M, piv, m, G);
      for (a = 0; a < 3; a++)
        for (i = 0; i < n; i++) {
          double sc = atol[nat == 1 ? 0 : i] + rtol * fabs(y[i]), v = fabs(G[a * n + i]) / sc;
          Z[a * n + i] += G[a * n + i];
          if (v > dn) dn = v;
        }
      if (!(dn == dn)) break;
      if (dn < 1e-4) {
        ok = 0;
        break;
      }
      if (it > 2 && dn > 2 * prev) break;
      prev = dn;
    }
  }
  if (ok == 0)
    for (i = 0; i < n; i++) ynew[i] = y[i] + Z[2 * n + i];
  free(M); free(Z); free(G); free(Fv); free(yt); free(piv);
  return ok;
}

/* integrate across tspan; outputs at tspan entries (nt>2 or force_out) else all steps */
static int nm_stiff_integrate(NmOdeFn *F, const double *tspan, int nt, const double *y0, const double *atol, oc_idx nat, double rtol, double h0,
                              double hmax, long steplimit, int steps_out, NmSeries *outp, int *nsteps) {
  oc_idx n = F->n, i;
  int dir = tspan[nt - 1] > tspan[0] ? 1 : -1, iout = 1;
  double t = tspan[0], tend = tspan[nt - 1], h;
  double *y = (double *)oc_malloc(sizeof(double) * (size_t)n), *f0 = (double *)oc_malloc(sizeof(double) * (size_t)n),
         *J = (double *)oc_malloc(sizeof(double) * (size_t)(n * n)), *y1 = (double *)oc_malloc(sizeof(double) * (size_t)n),
         *ya = (double *)oc_malloc(sizeof(double) * (size_t)n), *y2 = (double *)oc_malloc(sizeof(double) * (size_t)n);
  long taken = 0;
  int fail = 0;
  *nsteps = 0;
  memcpy(y, y0, sizeof(double) * (size_t)n);
  nm_series_push(outp, t, y);
  nm_ode_eval(F, t, y, f0);
  if (h0 > 0) h = h0;
  else {
    double d0 = 0, d1 = 0;
    for (i = 0; i < n; i++) {
      double sc = atol[nat == 1 ? 0 : i] + rtol * fabs(y[i]);
      d0 = fmax(d0, fabs(y[i]) / sc);
      d1 = fmax(d1, fabs(f0[i]) / sc);
    }
    h = (d0 < 1e-5 || d1 < 1e-5) ? 1e-6 : 0.01 * d0 / d1;
    h = fmin(h, fabs(tend - t));
  }
  h = fmin(h, hmax);
  while (dir * t < dir * tend) {
    double hs = h, err = 0, tn, fac;
    int last = 0, ok;
    double nextout = tspan[iout < nt ? iout : nt - 1];
    if (taken++ > steplimit) {
      fail = 1;
      break;
    }
    if (nt > 2 || !steps_out) {
      if (dir * (t + hs) >= dir * nextout * (1 - 0.0) - 1e-14 * fabs(nextout)) {
        hs = nextout - t;
        last = 1;
      }
    } else if (dir * (t + hs) >= dir * tend) {
      hs = tend - t;
      last = 1;
    }
    nm_ode_eval(F, t, y, f0);
    nm_fd_jac(F, t, y, f0, J);
    ok = nm_radau_step(F, t, y, hs, J, atol, nat, rtol, y1);
    if (ok == 0) {
      ok = nm_radau_step(F, t, y, hs / 2, J, atol, nat, rtol, ya);
      if (ok == 0) ok = nm_radau_step(F, t + hs / 2, ya, hs / 2, J, atol, nat, rtol, y2);
    }
    if (ok != 0) {
      h = fabs(hs) / 4;
      h *= dir;
      h = fabs(h);
      if (!(h > 16 * DBL_EPSILON * fabs(t)) || h < DBL_MIN) { /* step underflow relative to t */
        fail = 2;
        break;
      }
      continue;
    }
    for (i = 0; i < n; i++) {
      double sc = atol[nat == 1 ? 0 : i] + rtol * fmax(fabs(y[i]), fabs(y2[i])), v = fabs(y2[i] - y1[i]) / 31.0 / sc;
      if (v > err || v != v) err = v;
    }
    if (err <= 1) {
      tn = last ? (nt > 2 || !steps_out ? nextout : tend) : t + hs;
      for (i = 0; i < n; i++) y[i] = y2[i] + (y2[i] - y1[i]) / 31.0;
      t = tn;
      (*nsteps)++;
      if (nt > 2 || !steps_out) {
        if (last) {
          nm_series_push(outp, t, y);
          iout++;
        }
      } else nm_series_push(outp, t, y);
    }
    fac = 0.9 * pow(1.0 / fmax(err, 1e-10), 1.0 / 6.0);
    fac = fmin(5.0, fmax(0.2, fac));
    if (err > 1 && fac > 0.9) fac = 0.9;
    h = fmin(fabs(hs) * fac, hmax);
    if (err <= 1 && last) h = fmax(h, fabs(hs));
    if (!(h > 16 * DBL_EPSILON * fabs(t)) || h < DBL_MIN) { /* step underflow relative to t */
      fail = 2;
      break;
    }
    (void)dir;
  }
  free(y); free(f0); free(J); free(y1); free(ya); free(y2);
  return fail;
}

OCB(ode15s) {
  OC_BI_PROLOGUE;
  OV *fh, **extra, *v;
  const OV *opts;
  int nextra, nt, nsteps = 0, fail;
  double *tspan, *y0, rtol = 1e-3, hmax, h0 = 0, *atol;
  oc_idx n, nat = 1, i;
  NmOdeFn F;
  NmSeries S;
  nm_ode_common_args("ode15s", nin, in, &fh, &opts, &nextra, &extra, &tspan, &nt, &y0, &n);
  memset(&F, 0, sizeof F);
  F.fh = fh;
  F.nextra = nextra;
  F.extra = extra;
  F.n = n;
  F.name = "ode15s";
  atol = (double *)oc_malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
  atol[0] = 1e-6;
  if ((v = nm_ofield(opts, "AbsTol")) != NULL) {
    nat = oc_numel(v);
    if (nat != 1 && nat != n) oc_error("ode15s: AbsTol must be a scalar or a vector of the same length as INIT");
    for (i = 0; i < nat; i++) atol[i] = v->re[i];
  }
  if ((v = nm_ofield(opts, "RelTol")) != NULL) rtol = oc_to_double(v, "ode15s");
  hmax = fabs(tspan[nt - 1] - tspan[0]);
  if ((v = nm_ofield(opts, "MaxStep")) != NULL) hmax = oc_to_double(v, "ode15s");
  if ((v = nm_ofield(opts, "InitialStep")) != NULL) h0 = fabs(oc_to_double(v, "ode15s"));
  if ((v = nm_ofield(opts, "Mass")) != NULL && v->cls == OC_FUNC) {
    F.mass_fh = v;
    /* C74: derive mass_state from MStateDependence exactly as the
     * ode23/ode45 path does, so M(t, y) is called with (t, y). */
    F.mass_state = !(nm_ofield(opts, "MStateDependence") && oc_str_ieq(nm_ofield(opts, "MStateDependence"), "none"));
  } else if (v != NULL && v->cls <= OC_UINT64 && oc_numel(v) == n * n) {
    OV *mv = v;
    (void)mv;
    oc_error("ode15s: constant Mass matrices are not supported; pass a function handle");
  }
  memset(&S, 0, sizeof S);
  S.n = n;
  fail = nm_stiff_integrate(&F, tspan, nt, y0, atol, nat, rtol, h0, hmax, 1000000, 1, &S, &nsteps);
  if (fail)
    oc_warning_id("Octave:ode15s:unexpected-termination", "ode15s: solver failed before reaching the end of the time span");
  if (nout <= 1) {
    OV *s = oc_struct_new(1, 1);
    oc_struct_set(s, 0, "x", nm_series_to_t(&S, 1));
    oc_struct_set(s, 0, "y", nm_series_to_x(&S, 0));
    oc_struct_set(s, 0, "solver", oc_str("ode15s"));
    out[0] = s;
  } else {
    out[0] = nm_series_to_t(&S, 0);
    out[1] = nm_series_to_x(&S, 1);
    for (i = 2; i < nout && i < 5; i++) out[i] = oc_empty();
  }
  free(S.t); free(S.x); free(tspan); free(y0); free(atol);
  oc_unref(fh);
}

/* ---------------- lsode: a C transliteration of ODEPACK's DLSODE --------------------------------
 * ODEPACK (A. C. Hindmarsh, LLNL) is in the public domain. Octave's lsode calls the Fortran DLSODE once
 * per output time (ITASK = 1) with MF = 22 (stiff BDF, finite-difference Jacobian), 21 (user Jacobian)
 * or 10 (Adams, functional iteration). The routines below (DLSODE's driver part for ITASK 1, DSTODE,
 * DCFODE, DPREPJ, DSOLSY with LINPACK DGEFA/DGESL, DINTDY, DEWSET, DVNORM) keep the Fortran control
 * flow (labels as in the original) and operation order, so step sizes, orders and results follow
 * Octave's to rounding. Arrays are 1-based in the comments as in the Fortran. */
typedef struct {
  NmOdeFn *F;
  OV *jfh;                      /* user Jacobian (MITER 1) or NULL */
  oc_idx n;
  int meth, miter, maxord, mxstep;
  double rtol, hmin, hmxi, h0user, uround;
  const double *atol;
  oc_idx nat;
  double *yh, *ewt, *savf, *acor, *wm, *ftem; /* yh: n x (maxord+1); wm: n x n */
  oc_idx *ipvt;
  double srur;
  /* DLS001 common */
  double ccmax, el0, h, hmin_, hmxi_, hu, rc, tn, crate, rmax, hold, conit;
  double el[14], elco[13][14], tesco[13][4]; /* elco[nq][i], tesco[nq][k], 1-based */
  int ialth, ipup, lmax, meo, nqnyh, nslp, icf, ierpj, iersl, jcur, jstart, kflag, l, maxcor, msbp, mxncf, nq, nst,
      nfe, nje, nqu, nslast, istate, nhnil;
} NmLso;

#define LSO_YH(s, i, j) (s)->yh[(i) - 1 + ((oc_idx)(j) - 1) * (s)->n]

static double nm_lso_vnorm(oc_idx n, const double *v, const double *w) {
  double sum = 0;
  oc_idx i;
  for (i = 0; i < n; i++) sum = sum + (v[i] * w[i]) * (v[i] * w[i]);
  return sqrt(sum / (double)n);
}

static void nm_lso_ewset(NmLso *s, const double *ycur) {
  oc_idx i;
  for (i = 0; i < s->n; i++) s->ewt[i] = s->rtol * fabs(ycur[i]) + s->atol[s->nat > 1 ? i : 0];
}

static void nm_lso_cfode(NmLso *s) {
  double pc[13], rqfac, rq1fac, pint, xpin, tsign, agamq, ragq, fnq, fnqm1;
  int nq, i, ib, nqm1, nqp1;
  if (s->meth == 1) {
    s->elco[1][1] = 1;
    s->elco[1][2] = 1;
    s->tesco[1][1] = 0;
    s->tesco[1][2] = 2;
    s->tesco[2][1] = 1;
    s->tesco[12][3] = 0;
    pc[1] = 1;
    rqfac = 1;
    for (nq = 2; nq <= 12; nq++) {
      rq1fac = rqfac;
      rqfac = rqfac / nq;
      nqm1 = nq - 1;
      fnqm1 = nqm1;
      nqp1 = nq + 1;
      pc[nq] = 0;
      for (ib = 1; ib <= nqm1; ib++) {
        i = nqp1 - ib;
        pc[i] = pc[i - 1] + fnqm1 * pc[i];
      }
      pc[1] = fnqm1 * pc[1];
      pint = pc[1];
      xpin = pc[1] / 2.0;
      tsign = 1;
      for (i = 2; i <= nq; i++) {
        tsign = -tsign;
        pint = pint + tsign * pc[i] / i;
        xpin = xpin + tsign * pc[i] / (i + 1);
      }
      s->elco[nq][1] = pint * rq1fac;
      s->elco[nq][2] = 1;
      for (i = 2; i <= nq; i++) s->elco[nq][i + 1] = rq1fac * pc[i] / i;
      agamq = rqfac * xpin;
      ragq = 1.0 / agamq;
      s->tesco[nq][2] = ragq;
      if (nq < 12) s->tesco[nqp1][1] = ragq * rqfac / nqp1;
      s->tesco[nqm1][3] = ragq;
    }
    return;
  }
  pc[1] = 1;
  rq1fac = 1;
  for (nq = 1; nq <= 5; nq++) {
    fnq = nq;
    nqp1 = nq + 1;
    pc[nqp1] = 0;
    for (ib = 1; ib <= nq; ib++) {
      i = nq + 2 - ib;
      pc[i] = pc[i - 1] + fnq * pc[i];
    }
    pc[1] = fnq * pc[1];
    for (i = 1; i <= nqp1; i++) s->elco[nq][i] = pc[i] / pc[2];
    s->elco[nq][2] = 1;
    s->tesco[nq][1] = rq1fac;
    s->tesco[nq][2] = nqp1 / s->elco[nq][1];
    s->tesco[nq][3] = (nq + 2) / s->elco[nq][1];
    rq1fac = rq1fac / fnq;
  }
}

static void nm_lso_f(NmLso *s, double t, const double *y, double *ydot) {
  nm_ode_eval(s->F, t, y, ydot);
  s->nfe++;
}

/* DPREPJ: P = I - h*el(1)*J (J by forward differences for MITER 2, from the user for MITER 1), LU */
static void nm_lso_prepj(NmLso *s, double *y) {
  oc_idx n = s->n, i, j;
  double hl0, fac, r0, r, yj;
  s->nje++;
  s->ierpj = 0;
  s->jcur = 1;
  hl0 = s->h * s->el0;
  if (s->miter == 1) {
    OV *a[2], *J = NULL, *xv = oc_alloc(OC_DOUBLE, n, 1);
    memcpy(xv->re, y, sizeof(double) * (size_t)n);
    a[0] = xv;
    a[1] = oc_scalar(s->tn);
    oc_call(s->jfh, 2, a, 1, &J);
    oc_unref(a[0]);
    oc_unref(a[1]);
    if (!J || J->cls > OC_UINT64 || J->r != n || J->c != n) {
      oc_unref(J);
      oc_error("lsode: inconsistent sizes for state and Jacobian matrix");
    }
    for (i = 0; i < n * n; i++) s->wm[i] = J->re[i] * -hl0;
    oc_unref(J);
  } else {
    fac = nm_lso_vnorm(n, s->savf, s->ewt);
    r0 = 1000.0 * fabs(s->h) * s->uround * (double)n * fac;
    if (r0 == 0) r0 = 1;
    for (j = 0; j < n; j++) {
      yj = y[j];
      r = fmax(s->srur * fabs(yj), r0 / s->ewt[j]);
      y[j] = y[j] + r;
      fac = -hl0 / r;
      nm_ode_eval(s->F, s->tn, y, s->ftem);
      for (i = 0; i < n; i++) s->wm[i + j * n] = (s->ftem[i] - s->savf[i]) * fac;
      y[j] = yj;
    }
    s->nfe += (int)n;
  }
  for (i = 0; i < n; i++) s->wm[i + i * n] = s->wm[i + i * n] + 1.0;
  if (oc_lu_getrf(s->wm, n, s->ipvt) != 0) s->ierpj = 1; /* Octave's ODEPACK factors P with DGETRF */
}

/* DSTODE: one step (JSTART 0 on the first call, 1 afterwards) */
static void nm_lso_stode(NmLso *s, double *y) {
  oc_idx n = s->n, i, j, i1, jb;
  int m = 0, iret = 3, iredo = 0, newq = 0;
  double told, del, delp, dcon, dsm, dup, ddn, exup, exsm, exdn, rh = 1, rhup, rhsm, rhdn, r;
  double *yh1 = s->yh;
  s->kflag = 0;
  told = s->tn;
  s->icf = 0;
  s->ierpj = 0;
  s->iersl = 0;
  s->jcur = 0;
  {
    int ncf = 0;
    delp = 0;
    if (s->jstart > 0) goto L200;
    s->lmax = s->maxord + 1;
    s->nq = 1;
    s->l = 2;
    s->ialth = 2;
    s->rmax = 10000.0;
    s->rc = 0;
    s->el0 = 1;
    s->crate = 0.7;
    s->hold = s->h;
    s->meo = s->meth;
    s->nslp = 0;
    s->ipup = s->miter;
    iret = 3;
    nm_lso_cfode(s);
  L150:
    for (i = 1; i <= s->l; i++) s->el[i] = s->elco[s->nq][i];
    s->nqnyh = s->nq * (int)n;
    s->rc = s->rc * s->el[1] / s->el0;
    s->el0 = s->el[1];
    s->conit = 0.5 / (s->nq + 2);
    if (iret == 2) goto L170;
    goto L200;
  L170:
    rh = fmax(rh, s->hmin / fabs(s->h));
    rh = fmin(rh, s->rmax);
    rh = rh / fmax(1.0, fabs(s->h) * s->hmxi * rh);
    r = 1;
    for (j = 2; j <= s->l; j++) {
      r = r * rh;
      for (i = 1; i <= n; i++) LSO_YH(s, i, j) = LSO_YH(s, i, j) * r;
    }
    s->h = s->h * rh;
    s->rc = s->rc * rh;
    s->ialth = s->l;
    if (iredo == 0) goto L690;
  L200:
    if (fabs(s->rc - 1.0) > s->ccmax) s->ipup = s->miter;
    if (s->nst >= s->nslp + s->msbp) s->ipup = s->miter;
    s->tn = s->tn + s->h;
    i1 = s->nqnyh + 1;
    for (jb = 1; jb <= s->nq; jb++) {
      i1 = i1 - n;
      for (i = i1; i <= s->nqnyh; i++) yh1[i - 1] = yh1[i - 1] + yh1[i - 1 + n];
    }
  L220:
    m = 0;
    for (i = 0; i < n; i++) y[i] = s->yh[i];
    nm_lso_f(s, s->tn, y, s->savf);
    if (s->ipup > 0) {
      nm_lso_prepj(s, y);
      s->ipup = 0;
      s->rc = 1;
      s->nslp = s->nst;
      s->crate = 0.7;
      if (s->ierpj != 0) goto L430;
    }
    for (i = 0; i < n; i++) s->acor[i] = 0;
  L270:
    if (s->miter == 0) {
      for (i = 0; i < n; i++) {
        s->savf[i] = s->h * s->savf[i] - LSO_YH(s, i + 1, 2);
        y[i] = s->savf[i] - s->acor[i];
      }
      del = nm_lso_vnorm(n, y, s->ewt);
      for (i = 0; i < n; i++) {
        y[i] = s->yh[i] + s->el[1] * s->savf[i];
        s->acor[i] = s->savf[i];
      }
    } else {
      for (i = 0; i < n; i++) y[i] = s->h * s->savf[i] - (LSO_YH(s, i + 1, 2) + s->acor[i]);
      oc_lu_getrs(s->wm, n, s->ipvt, y); /* DSOLSY: DGETRS */
      del = nm_lso_vnorm(n, y, s->ewt);
      for (i = 0; i < n; i++) {
        s->acor[i] = s->acor[i] + y[i];
        y[i] = s->yh[i] + s->el[1] * s->acor[i];
      }
    }
    if (m != 0) s->crate = fmax(0.2 * s->crate, del / delp);
    dcon = del * fmin(1.0, 1.5 * s->crate) / (s->tesco[s->nq][2] * s->conit);
    if (dcon <= 1.0) goto L450;
    m = m + 1;
    if (m == s->maxcor) goto L410;
    if (m >= 2 && del > 2.0 * delp) goto L410;
    delp = del;
    nm_lso_f(s, s->tn, y, s->savf);
    goto L270;
  L410:
    if (s->miter == 0 || s->jcur == 1) goto L430;
    s->icf = 1;
    s->ipup = s->miter;
    goto L220;
  L430:
    s->icf = 2;
    ncf = ncf + 1;
    s->rmax = 2.0;
    s->tn = told;
    i1 = s->nqnyh + 1;
    for (jb = 1; jb <= s->nq; jb++) {
      i1 = i1 - n;
      for (i = i1; i <= s->nqnyh; i++) yh1[i - 1] = yh1[i - 1] - yh1[i - 1 + n];
    }
    if (s->ierpj < 0 || s->iersl < 0) goto L680;
    if (fabs(s->h) <= s->hmin * 1.00001) goto L670;
    if (ncf == s->mxncf) goto L670;
    rh = 0.25;
    s->ipup = s->miter;
    iredo = 1;
    goto L170;
  L450:
    s->jcur = 0;
    if (m == 0) dsm = del / s->tesco[s->nq][2];
    else dsm = nm_lso_vnorm(n, s->acor, s->ewt) / s->tesco[s->nq][2];
    if (dsm > 1.0) goto L500;
    s->kflag = 0;
    iredo = 0;
    s->nst = s->nst + 1;
    s->hu = s->h;
    s->nqu = s->nq;
    for (j = 1; j <= s->l; j++)
      for (i = 1; i <= n; i++) LSO_YH(s, i, j) = LSO_YH(s, i, j) + s->el[j] * s->acor[i - 1];
    s->ialth = s->ialth - 1;
    if (s->ialth == 0) goto L520;
    if (s->ialth > 1) goto L700;
    if (s->l == s->lmax) goto L700;
    for (i = 1; i <= n; i++) LSO_YH(s, i, s->lmax) = s->acor[i - 1];
    goto L700;
  L500:
    s->kflag = s->kflag - 1;
    s->tn = told;
    i1 = s->nqnyh + 1;
    for (jb = 1; jb <= s->nq; jb++) {
      i1 = i1 - n;
      for (i = i1; i <= s->nqnyh; i++) yh1[i - 1] = yh1[i - 1] - yh1[i - 1 + n];
    }
    s->rmax = 2.0;
    if (fabs(s->h) <= s->hmin * 1.00001) goto L660;
    if (s->kflag <= -3) goto L640;
    iredo = 2;
    rhup = 0;
    goto L540;
  L520:
    rhup = 0;
    if (s->l == s->lmax) goto L540;
    for (i = 1; i <= n; i++) s->savf[i - 1] = s->acor[i - 1] - LSO_YH(s, i, s->lmax);
    dup = nm_lso_vnorm(n, s->savf, s->ewt) / s->tesco[s->nq][3];
    exup = 1.0 / (s->l + 1);
    rhup = 1.0 / (1.4 * pow(dup, exup) + 0.0000014);
  L540:
    exsm = 1.0 / s->l;
    rhsm = 1.0 / (1.2 * pow(dsm, exsm) + 0.0000012);
    rhdn = 0;
    if (s->nq != 1) {
      ddn = nm_lso_vnorm(n, &LSO_YH(s, 1, s->l), s->ewt) / s->tesco[s->nq][1];
      exdn = 1.0 / s->nq;
      rhdn = 1.0 / (1.3 * pow(ddn, exdn) + 0.0000013);
    }
    if (rhsm >= rhup) goto L570;
    if (rhup > rhdn) goto L590;
    goto L580;
  L570:
    if (rhsm < rhdn) goto L580;
    newq = s->nq;
    rh = rhsm;
    goto L620;
  L580:
    newq = s->nq - 1;
    rh = rhdn;
    if (s->kflag < 0 && rh > 1.0) rh = 1.0;
    goto L620;
  L590:
    newq = s->l;
    rh = rhup;
    if (rh < 1.1) goto L610;
    r = s->el[s->l] / s->l;
    for (i = 1; i <= n; i++) LSO_YH(s, i, newq + 1) = s->acor[i - 1] * r;
    goto L630;
  L610:
    s->ialth = 3;
    goto L700;
  L620:
    if (s->kflag == 0 && rh < 1.1) goto L610;
    if (s->kflag <= -2) rh = fmin(rh, 0.2);
    if (newq == s->nq) goto L170;
  L630:
    s->nq = newq;
    s->l = s->nq + 1;
    iret = 2;
    goto L150;
  L640:
    if (s->kflag == -10) goto L660;
    rh = 0.1;
    rh = fmax(s->hmin / fabs(s->h), rh);
    s->h = s->h * rh;
    for (i = 0; i < n; i++) y[i] = s->yh[i];
    nm_lso_f(s, s->tn, y, s->savf);
    for (i = 1; i <= n; i++) LSO_YH(s, i, 2) = s->h * s->savf[i - 1];
    s->ipup = s->miter;
    s->ialth = 5;
    if (s->nq == 1) goto L200;
    s->nq = 1;
    s->l = 2;
    iret = 3;
    goto L150;
  L660:
    s->kflag = -1;
    goto L720;
  L670:
    s->kflag = -2;
    goto L720;
  L680:
    s->kflag = -3;
    goto L720;
  L690:
    s->rmax = 10.0;
  L700:
    r = 1.0 / s->tesco[s->nqu][2];
    for (i = 0; i < n; i++) s->acor[i] = s->acor[i] * r;
  L720:
    s->hold = s->h;
    s->jstart = 1;
  }
}

/* DINTDY with K = 0: the interpolated solution at t from the Nordsieck history */
static void nm_lso_intdy(NmLso *s, double t, double *dky) {
  oc_idx n = s->n, i;
  int j;
  double sv = (t - s->tn) / s->h;
  for (i = 1; i <= n; i++) dky[i - 1] = LSO_YH(s, i, s->nq + 1);
  for (j = s->nq - 1; j >= 0; j--)
    for (i = 1; i <= n; i++) dky[i - 1] = LSO_YH(s, i, j + 1) + sv * dky[i - 1];
}

/* DLSODE with ITASK = 1: advance to tout; returns ISTATE (2 = success, < 0 = failure). y in/out. */
/* Fortran Dw.d edit descriptor (D21.13) as ODEPACK's XERRWD prints it */
static void nm_lso_dfmt(char *b, double x) {
  char m[40];
  int e = 0, k = 0, neg = x < 0;
  char dig[16];
  if (x != 0 && isfinite(x)) {
    snprintf(m, sizeof m, "%.12e", fabs(x));
    dig[k++] = m[0];
    memcpy(dig + 1, m + 2, 12);
    k = 13;
    e = atoi(strchr(m, 'e') + 1) + 1;
  } else {
    memset(dig, '0', 13);
    k = 13;
  }
  dig[k] = 0;
  if (e >= -99 && e <= 99)
    snprintf(m, sizeof m, "%s0.%sD%c%02d", neg ? "-" : "", dig, e < 0 ? '-' : '+', e < 0 ? -e : e);
  else
    snprintf(m, sizeof m, "%s0.%s%c%03d", neg ? "-" : "", dig, e < 0 ? '-' : '+', e < 0 ? -e : e);
  snprintf(b, 32, "%21s", m);
}

/* ODEPACK XERRWD: the message, then the integer and real values it names */
static void nm_lso_xerr(const char *msg, int ni, int i1, int nr, double r1, double r2) {
  char a[32], b[32];
  fflush(stdout);
  printf(" %s\n", msg);
  if (ni == 1) printf("      In above message,  I1 =%10d\n", i1);
  if (nr == 1) {
    nm_lso_dfmt(a, r1);
    printf("      In above message,  R1 =%s\n", a);
  } else if (nr == 2) {
    nm_lso_dfmt(a, r1);
    nm_lso_dfmt(b, r2);
    printf("      In above,  R1 =%s   R2 =%s\n", a, b);
  }
}

static int nm_lso_call(NmLso *s, double *t, double tout, double *y) {
  oc_idx n = s->n, i;
  double tolsf;
  if (s->istate == 1) {
    double h0 = s->h0user, tdist, w0, tol, sum, rh;
    s->jstart = 0;
    if (s->miter > 0) s->srur = sqrt(s->uround);
    s->ccmax = 0.3;
    s->maxcor = 3;
    s->msbp = 20;
    s->mxncf = 10;
    s->nst = s->nje = s->nslast = s->nqu = 0;
    s->nfe = 0;
    s->hu = 0;
    s->tn = *t;
    nm_lso_f(s, *t, y, &LSO_YH(s, 1, 2));
    for (i = 0; i < n; i++) s->yh[i] = y[i];
    s->nq = 1;
    s->h = 1.0;
    nm_lso_ewset(s, s->yh);
    for (i = 0; i < n; i++) {
      if (s->ewt[i] <= 0) return -3;
      s->ewt[i] = 1.0 / s->ewt[i];
    }
    if (h0 == 0) {
      tdist = fabs(tout - *t);
      w0 = fmax(fabs(*t), fabs(tout));
      if (tdist < 2.0 * s->uround * w0) return -3;
      tol = s->rtol;
      if (!(tol > 0)) {
        double atoli = s->atol[0];
        for (i = 0; i < n; i++) {
          double ayi;
          if (s->nat > 1) atoli = s->atol[i];
          ayi = fabs(y[i]);
          if (ayi != 0) tol = fmax(tol, atoli / ayi);
        }
      }
      tol = fmax(tol, 100.0 * s->uround);
      tol = fmin(tol, 0.001);
      sum = nm_lso_vnorm(n, &LSO_YH(s, 1, 2), s->ewt);
      sum = 1.0 / (tol * w0 * w0) + tol * sum * sum;
      h0 = 1.0 / sqrt(sum);
      h0 = fmin(h0, tdist);
      h0 = copysign(h0, tout - *t);
    }
    rh = fabs(h0) * s->hmxi;
    if (rh > 1.0) h0 = h0 / rh;
    s->h = h0;
    for (i = 1; i <= n; i++) LSO_YH(s, i, 2) = h0 * LSO_YH(s, i, 2);
    s->istate = 2;
    goto L270;
  }
  s->nslast = s->nst;
  if ((s->tn - tout) * s->h >= 0) {
    nm_lso_intdy(s, tout, y);
    *t = tout;
    return 2;
  }
L250:
  if (s->nst - s->nslast >= s->mxstep) goto L500;
  nm_lso_ewset(s, s->yh);
  for (i = 0; i < n; i++) {
    if (s->ewt[i] <= 0) goto L510;
    s->ewt[i] = 1.0 / s->ewt[i];
  }
L270:
  tolsf = s->uround * nm_lso_vnorm(n, s->yh, s->ewt);
  if (tolsf > 1.0) {
    tolsf *= 2.0;
    if (s->nst == 0) return -3;
    goto L520;
  }
  if (s->tn + s->h == s->tn) {
    s->nhnil++;
    if (s->nhnil <= 10) {
      nm_lso_xerr("DLSODE-  Warning..internal T (=R1) and H (=R2) are", 0, 0, 0, 0, 0);
      nm_lso_xerr("      such that in the machine, T + H = T on the next step  ", 0, 0, 0, 0, 0);
      nm_lso_xerr("      (H = step size). Solver will continue anyway", 0, 0, 2, s->tn, s->h);
      if (s->nhnil == 10) {
        nm_lso_xerr("DLSODE-  Above warning has been issued I1 times.  ", 0, 0, 0, 0, 0);
        nm_lso_xerr("      It will not be issued again for this problem", 1, 10, 0, 0, 0);
      }
    }
  }
  nm_lso_stode(s, y);
  if (s->kflag == -1) goto L530;
  if (s->kflag < -1) goto L540;
  if ((s->tn - tout) * s->h < 0) goto L250;
  nm_lso_intdy(s, tout, y);
  *t = tout;
  return 2;
L500:
  nm_lso_xerr("DLSODE-  At current T (=R1), MXSTEP (=I1) steps   ", 0, 0, 0, 0, 0);
  nm_lso_xerr("      taken on this call before reaching TOUT     ", 1, s->mxstep, 1, s->tn, 0);
  s->istate = -1;
  goto L580;
L510:
  nm_lso_xerr("DLSODE-  At T (=R1), EWT(I1) has become R2 .le. 0.", 1, (int)i + 1, 2, s->tn, s->ewt[i]);
  s->istate = -6;
  goto L580;
L520:
  nm_lso_xerr("DLSODE-  At T (=R1), too much accuracy requested  ", 0, 0, 0, 0, 0);
  nm_lso_xerr("      for precision of machine..  see TOLSF (=R2) ", 0, 0, 2, s->tn, tolsf);
  s->istate = -2;
  goto L580;
L530:
  nm_lso_xerr("DLSODE-  At T(=R1) and step size H(=R2), the error", 0, 0, 0, 0, 0);
  nm_lso_xerr("      test failed repeatedly or with ABS(H) = HMIN", 0, 0, 2, s->tn, s->h);
  s->istate = -4;
  goto L580;
L540:
  nm_lso_xerr("DLSODE-  At T (=R1) and step size H (=R2), the    ", 0, 0, 0, 0, 0);
  nm_lso_xerr("      corrector convergence failed repeatedly     ", 0, 0, 0, 0, 0);
  nm_lso_xerr("      or with ABS(H) = HMIN   ", 0, 0, 2, s->tn, s->h);
  s->istate = -5;
L580:
  for (i = 0; i < n; i++) y[i] = s->yh[i];
  *t = s->tn;
  return s->istate;
}

/* Octave's LSODE::error_message; t is the time the solver stopped at */
static OV *nm_lso_msg(int istate, double t) {
  char b[400];
  switch (istate) {
  case 2: return oc_str("successful exit");
  case -1: snprintf(b, sizeof b, "excess work on this call (t = %g; perhaps wrong integration method)", t); break;
  case -2: return oc_str("excess accuracy requested (tolerances too small)");
  case -3: return oc_str("invalid input detected (see printed message)");
  case -4: snprintf(b, sizeof b, "repeated error test failures (t = %g; check all inputs)", t); break;
  case -5:
    snprintf(b, sizeof b,
             "repeated convergence failures (t = %g; perhaps bad Jacobian supplied or wrong choice of integration method "
             "or tolerances)",
             t);
    break;
  case -6:
    snprintf(b, sizeof b,
             "error weight became zero during problem. (t = %g; solution component i vanished, and ATOL or ATOL(i) = 0)",
             t);
    break;
  default: return oc_str("unknown error state");
  }
  return oc_str(b);
}

OCB(lsode) {
  OC_BI_PROLOGUE;
  OV *fh, *jfh = NULL, *x0, *tv, *X;
  NmOdeFn F;
  NmLso S;
  oc_idx n, i, k;
  int nt, istate = 2;
  double t, *y;
  if (nin < 3 || nin > 4) oc_error("Invalid call to lsode");
  nm_lso_init();
  x0 = in[1];
  tv = in[2];
  if (in[0]->cls == OC_CELL && oc_numel(in[0]) >= 1) {
    fh = nm_fn_arg(in[0]->cell[0], "lsode");
    if (oc_numel(in[0]) >= 2) jfh = nm_fn_arg(in[0]->cell[1], "lsode");
  } else
    fh = nm_fn_arg(in[0], "lsode");
  if (x0->cls > OC_UINT64 || tv->cls > OC_UINT64) oc_error("lsode: initial state X_0 and time vector T must be numeric");
  n = oc_numel(x0);
  nt = (int)oc_numel(tv);
  memset(&F, 0, sizeof F);
  F.fh = fh;
  F.n = n;
  F.swap = 1;
  F.name = "lsode";
  memset(&S, 0, sizeof S);
  S.F = &F;
  S.jfh = jfh;
  S.n = n;
  S.meth = nm_lso.stiff ? 2 : 1;
  S.miter = nm_lso.stiff ? (jfh ? 1 : 2) : 0;
  S.maxord = nm_lso.stiff ? 5 : 12;
  if (nm_lso.maxord > 0 && nm_lso.maxord < S.maxord) S.maxord = (int)nm_lso.maxord;
  S.mxstep = nm_lso.steplimit > 0 ? (int)nm_lso.steplimit : 500;
  S.rtol = nm_lso.rtol;
  S.atol = nm_lso.atol;
  S.nat = nm_lso.natol == n ? n : 1;
  S.hmin = nm_lso.hmin > 0 ? nm_lso.hmin : 0;
  S.hmxi = nm_lso.hmax > 0 ? 1.0 / nm_lso.hmax : 0;
  S.h0user = nm_lso.hinit > 0 ? nm_lso.hinit : 0;
  S.uround = DBL_EPSILON;
  S.istate = 1;
  S.yh = (double *)oc_calloc((size_t)(n * (S.maxord + 1)) + 1, sizeof(double));
  S.ewt = (double *)oc_calloc((size_t)n + 1, sizeof(double));
  S.savf = (double *)oc_calloc((size_t)n + 1, sizeof(double));
  S.acor = (double *)oc_calloc((size_t)n + 1, sizeof(double));
  S.ftem = S.acor; /* DPREPJ's FTEM is the ACOR array */
  S.wm = (double *)oc_calloc((size_t)(n * n) + 1, sizeof(double));
  S.ipvt = (oc_idx *)oc_calloc((size_t)n + 1, sizeof(oc_idx));
  y = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) y[i] = x0->re[i];
  X = oc_alloc(OC_DOUBLE, nt, n);
  for (k = 0; k < n && nt > 0; k++) X->re[k * nt] = y[k];
  t = nt > 0 ? tv->re[0] : 0;
  for (i = 1; i < nt; i++) {
    istate = nm_lso_call(&S, &t, tv->re[i], y);
    if (istate < 0) { /* Octave returns an empty solution when integration fails */
      oc_unref(X);
      X = oc_alloc(OC_DOUBLE, 0, 0);
      break;
    }
    for (k = 0; k < n; k++) X->re[i + k * nt] = y[k];
  }
  free(S.yh); free(S.ewt); free(S.savf); free(S.acor); free(S.wm); free(S.ipvt); free(y);
  oc_unref(fh);
  oc_unref(jfh);
  if (nout <= 1 && istate != 2) {
    OV *m = nm_lso_msg(istate, t);
    char *ms = oc_to_cstr(m);
    oc_unref(X);
    oc_unref(m);
    oc_error("lsode: %s", ms);
  }
  out[0] = X;
  if (nout > 1) out[1] = oc_scalar(istate);
  if (nout > 2) out[2] = nm_lso_msg(istate, t);
}

/* ------------------------------------------------------------------ */
/* Forge image package natives: __spatial_filtering__ and labelling    */
/* ------------------------------------------------------------------ */

static int nm_cmp_dbl_nanlast(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  if (isnan(x)) return isnan(y) ? 0 : 1;
  if (isnan(y)) return -1;
  return x < y ? -1 : x > y;
}

/* __spatial_filtering__ (A, DOMAIN, METHOD, S, ARG): local statistics of the (already padded) array A
 * over the neighbourhood DOMAIN; the result is the "valid" part, size (A) - size (DOMAIN) + 1. */
OCB(__spatial_filtering__) {
  OV *A, *D, *S, *o;
  oc_idx ad[OC_MAXDIMS], dd[OC_MAXDIMS], od[OC_MAXDIMS], st[OC_MAXDIMS], cnt[OC_MAXDIMS], ntot = 1, nd_dom, m = 0, i, k;
  oc_idx *off;
  double *sv, *vals;
  int nd, na, ndd, method, ocls;
  long nth = 1;
  char *meth;
  OC_BI_PROLOGUE;
  if (nin != 5) oc_error("Invalid call to __spatial_filtering__");
  A = in[0];
  D = in[1];
  S = in[3];
  meth = oc_to_cstr(in[2]);
  method = !strcmp(meth, "ordered") ? 0 : !strcmp(meth, "std") ? 1 : !strcmp(meth, "range") ? 2 : -1;
  if (method < 0) {
    char msg[96];
    snprintf(msg, sizeof msg, "__spatial_filtering__: unknown method '%s'", meth);
    free(meth);
    oc_error("%s", msg);
  }
  free(meth);
  if (method == 0) nth = (long)oc_to_double(in[4], "__spatial_filtering__");
  na = oc_get_dims(A, ad);
  ndd = oc_get_dims(D, dd);
  nd = na > ndd ? na : ndd;
  for (k = 0; k < nd; k++) {
    if (k >= na) ad[k] = 1;
    if (k >= ndd) dd[k] = 1;
    od[k] = ad[k] >= dd[k] ? ad[k] - dd[k] + 1 : 0;
    st[k] = k ? st[k - 1] * ad[k - 1] : 1;
    ntot *= od[k];
  }
  nd_dom = oc_numel(D);
  off = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(nd_dom ? nd_dom : 1));
  sv = (double *)oc_malloc(sizeof(double) * (size_t)(nd_dom ? nd_dom : 1));
  vals = (double *)oc_malloc(sizeof(double) * (size_t)(nd_dom ? nd_dom : 1));
  for (i = 0; i < nd_dom; i++) {
    oc_idx rem = i, lin = 0;
    if (D->re[i] == 0) continue;
    for (k = 0; k < nd; k++) {
      lin += (rem % dd[k]) * st[k];
      rem /= dd[k];
    }
    off[m] = lin;
    sv[m] = (S && oc_numel(S) == nd_dom) ? S->re[i] : 0;
    m++;
  }
  ocls = method == 1 ? OC_DOUBLE : (int)A->cls;
  o = oc_alloc_nd((oc_class)(ocls == OC_CHAR ? OC_DOUBLE : ocls), nd, od);
  for (k = 0; k < nd; k++) cnt[k] = 0;
  for (i = 0; i < ntot; i++) {
    oc_idx base = 0, j;
    double r = 0;
    for (k = 0; k < nd; k++) base += cnt[k] * st[k];
    for (j = 0; j < m; j++) vals[j] = A->re[base + off[j]] + sv[j];
    if (m == 0) r = 0;
    else if (method == 0) {
      long q = nth < 1 ? 1 : (nth > (long)m ? (long)m : nth);
      qsort(vals, (size_t)m, sizeof(double), nm_cmp_dbl_nanlast);
      r = vals[q - 1];
    } else if (method == 2) {
      double lo = vals[0], hi = vals[0];
      for (j = 1; j < m; j++) {
        if (vals[j] < lo) lo = vals[j];
        if (vals[j] > hi) hi = vals[j];
      }
      r = hi - lo;
    } else {
      double mean = 0, ss = 0;
      for (j = 0; j < m; j++) mean += vals[j];
      mean /= (double)m;
      for (j = 0; j < m; j++) ss += (vals[j] - mean) * (vals[j] - mean);
      r = m > 1 ? sqrt(ss / (double)(m - 1)) : 0;
    }
    o->re[i] = r;
    for (k = 0; k < nd; k++) {
      if (++cnt[k] < od[k]) break;
      cnt[k] = 0;
    }
  }
  free(off); free(sv); free(vals);
  out[0] = o;
}

static oc_idx nm_uf_find(oc_idx *par, oc_idx x) {
  while (par[x] != x) {
    par[x] = par[par[x]];
    x = par[x];
  }
  return x;
}

/* [L, NUM] = __octc_bwlabeln__ (BW, CONN): labels in column-major order of each object's first element.
 * CONN: 4/8 (2-D), 6/18/26 (3-D), 0 = full connectivity, or a 3x3x... logical mask. */
OCB(__octc_bwlabeln__) {
  OV *bw = in[0], *L;
  oc_idx dims[OC_MAXDIMS], st[OC_MAXDIMS], n, i, k, nlab = 0;
  oc_idx *par, *lab, *nbo = NULL;
  int nd, nn = 0, (*deltas)[OC_MAXDIMS] = NULL;
  OC_BI_PROLOGUE;
  nd = oc_get_dims(bw, dims);
  n = oc_numel(bw);
  for (k = 0; k < nd; k++) st[k] = k ? st[k - 1] * dims[k - 1] : 1;
  {
    /* neighbour deltas that come earlier in column-major scan order */
    oc_idx tot = 1, e;
    int conn = 0, ismask = 0;
    OV *mask = nin > 1 ? in[1] : NULL;
    if (mask && oc_numel(mask) > 1) ismask = 1;
    else if (mask) conn = (int)oc_to_double(mask, "bwlabeln");
    if (nd > 9) oc_error("bwlabeln: too many dimensions");
    for (k = 0; k < nd; k++) tot *= 3;
    /* C66: the number of earlier neighbours is (3^nd - 1)/2 (1093 for
     * nd=7, 9841 for nd=9); the old fixed 1024-entry tables overflowed.
     * Allocate for the worst case. */
    {
      oc_idx maxnn = (tot - 1) / 2;
      deltas = (int (*)[OC_MAXDIMS])oc_malloc(sizeof(int[OC_MAXDIMS]) * (size_t)(maxnn ? maxnn : 1));
      nbo = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(maxnn ? maxnn : 1));
    }
    for (e = 0; e < tot; e++) {
      int d[OC_MAXDIMS], nz = 0, before = 0;
      oc_idx rem = e;
      for (k = 0; k < nd; k++) {
        d[k] = (int)(rem % 3) - 1;
        rem /= 3;
        if (d[k]) nz++;
      }
      if (!nz) continue;
      for (k = nd - 1; k >= 0; k--)
        if (d[k]) {
          before = d[k] < 0;
          break;
        }
      if (!before) continue;
      if (ismask) {
        if (oc_numel(mask) != tot || mask->re[e] == 0) continue;
      } else if (conn == 4 || conn == 6) {
        if (nz > 1) continue;
      } else if (conn == 18) {
        if (nz > 2) continue;
      } else if (conn != 0 && conn != 8 && conn != 26) {
        oc_error("bwlabeln: unsupported connectivity %d", conn);
      }
      for (k = 0; k < nd; k++) deltas[nn][k] = d[k];
      nbo[nn] = 0;
      for (k = 0; k < nd; k++) nbo[nn] += d[k] * st[k];
      nn++;
    }
  }
  par = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  lab = (oc_idx *)oc_calloc((size_t)(n ? n : 1), sizeof(oc_idx));
  for (i = 0; i < n; i++) par[i] = i;
  {
    oc_idx sub[OC_MAXDIMS];
    for (k = 0; k < nd; k++) sub[k] = 0;
    for (i = 0; i < n; i++) {
      if (bw->re[i] != 0) {
        int j;
        for (j = 0; j < nn; j++) {
          int ok = 1;
          for (k = 0; k < nd && ok; k++) {
            oc_idx s2 = sub[k] + deltas[j][k];
            if (s2 < 0 || s2 >= dims[k]) ok = 0;
          }
          if (ok && bw->re[i + nbo[j]] != 0) {
            oc_idx a = nm_uf_find(par, i), b = nm_uf_find(par, i + nbo[j]);
            if (a != b) par[a > b ? a : b] = a < b ? a : b;
          }
        }
      }
      for (k = 0; k < nd; k++) {
        if (++sub[k] < dims[k]) break;
        sub[k] = 0;
      }
    }
  }
  free(deltas);
  free(nbo);
  L = oc_alloc_nd(OC_DOUBLE, nd, dims);
  for (i = 0; i < n; i++) {
    oc_idx r;
    if (bw->re[i] == 0) continue;
    r = nm_uf_find(par, i);
    if (!lab[r]) lab[r] = ++nlab;
    L->re[i] = (double)lab[r];
  }
  free(par);
  free(lab);
  out[0] = L;
  if (nout > 1) out[1] = oc_scalar((double)nlab);
}

static int nm_dbl_cmp(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  if (x < y) return -1;
  if (x > y) return 1;
  return 0;
}

static oc_idx nm_sym_idx(oc_idx i, oc_idx n) {
  if (n <= 1) return 0;
  while (i < 0 || i >= n) {
    if (i < 0) i = -i - 1;
    if (i >= n) i = 2 * n - 1 - i;
  }
  return i;
}

OCB(medfilt2) {
  OV *a, *res;
  oc_idx R, C, m = 3, n = 3, hr0, hr1, hc0, hc1, r, c, dr, dc;
  int pad = 0; /* 0=zeros, 1=symmetric, 2=ones, 3=nan/omitnan */
  int omitnan = 0;
  double *buf;
  size_t wcap;
  OC_BI_PROLOGUE;
  oc_nargchk("medfilt2", nin, 1, 4);
  a = in[0];
  if (a->cls > OC_UINT64) oc_error("medfilt2: A must be a numeric or logical 2-D matrix");
  if (oc_ndims(a) > 2) oc_error("medfilt2: A must be 2-D");
  for (r = 1; r < nin; r++) {
    if (in[r]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[r]);
      if (!strcmp(s, "symmetric")) pad = 1;
      else if (!strcmp(s, "zeros") || !strcmp(s, "zero")) pad = 0;
      else if (!strcmp(s, "ones")) pad = 2;
      else if (!strcmp(s, "indexed")) pad = (a->cls == OC_DOUBLE || a->cls == OC_SINGLE) ? 2 : 0;
      else if (!strcmp(s, "omitnan")) omitnan = 1;
      else if (!strcmp(s, "nan")) pad = 3;
      free(s);
    } else if (in[r]->cls <= OC_UINT64) {
      oc_idx nel = oc_numel(in[r]);
      if (nel == 1) {
        m = n = (oc_idx)in[r]->re[0];
      } else if (nel == 2) {
        m = (oc_idx)in[r]->re[0];
        n = (oc_idx)in[r]->re[1];
      } else {
        m = in[r]->r;
        n = in[r]->c;
      }
      if (m < 1 || n < 1) oc_error("medfilt2: window dimensions must be positive");
    }
  }
  R = a->r;
  C = a->c;
  res = oc_alloc(a->cls, R, C);
  if (R == 0 || C == 0) {
    out[0] = res;
    return;
  }
  /* Window offsets: -floor((m-1)/2) .. floor(m/2) match GNU Octave image medfilt2 */
  hr0 = (m - 1) / 2;
  hr1 = m - 1 - hr0;
  hc0 = (n - 1) / 2;
  hc1 = n - 1 - hc0;
  wcap = (size_t)(m * n);
  buf = (double *)oc_malloc(sizeof(double) * (wcap > 0 ? wcap : 1));
  for (c = 0; c < C; c++) {
    for (r = 0; r < R; r++) {
      size_t cnt = 0;
      int has_nan = 0;
      for (dc = -hc0; dc <= hc1; dc++) {
        oc_idx cc = c + dc;
        int oob_c = (cc < 0 || cc >= C);
        if (oob_c && pad == 1) { cc = nm_sym_idx(cc, C); oob_c = 0; }
        for (dr = -hr0; dr <= hr1; dr++) {
          oc_idx rr = r + dr;
          int oob = oob_c || (rr < 0 || rr >= R);
          double val;
          if (oob && pad == 1) { rr = nm_sym_idx(rr, R); oob = 0; }
          if (oob) {
            if (pad == 2) val = 1.0;
            else if (pad == 3) val = NAN;
            else val = 0.0;
          } else {
            val = a->re[rr + cc * R];
          }
          if (isnan(val)) {
            if (omitnan) continue;
            has_nan = 1;
            break;
          }
          buf[cnt++] = val;
        }
        if (has_nan) break;
      }
      if (has_nan || cnt == 0) {
        res->re[r + c * R] = NAN;
      } else {
        if (cnt <= 49) {
          size_t i, j;
          for (i = 1; i < cnt; i++) {
            double key = buf[i];
            j = i;
            while (j > 0 && buf[j - 1] > key) { buf[j] = buf[j - 1]; j--; }
            buf[j] = key;
          }
        } else {
          qsort(buf, cnt, sizeof(double), nm_dbl_cmp);
        }
        double mv = (cnt & 1u) ? buf[cnt / 2] : 0.5 * (buf[cnt / 2 - 1] + buf[cnt / 2]);
        res->re[r + c * R] = oc_isint_cls(a->cls) ? oc_saturate(a->cls, mv) : mv;
      }
    }
  }
  free(buf);
  out[0] = res;
}