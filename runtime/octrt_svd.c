/*
 * octrt_svd.c - singular value decomposition of a real matrix.
 *
 * The method of LAPACK's DGESVD, which GNU Octave uses by default: Householder reduction to bidiagonal form
 * (after a QR factorisation when one side is at least 1.6 times the other), then implicit-shift QR iteration
 * with the zero-shift sweep of Demmel and Kahan (LAPACK Working Note 3). The choices that fix the signs of the
 * singular vectors (reflector signs, direction of the sweeps, shifts, deflation tests, 2x2 blocks) follow
 * DGEBRD, DBDSQR, DLASV2 and DLARTG, so U and V come out with Octave's signs. The code is octc's own: reflectors
 * are applied in blocks through oc_dgemm, and rotations are queued and applied to a few rows at a time.
 *
 * SPDX-License-Identifier: MIT
 */
#include "octrt.h"
#include <float.h>

#define SV_NB 32                      /* reflectors per block */
#define SV_EPS (DBL_EPSILON / 2)      /* LAPACK's unit roundoff */
#define SV_AT(M, ld, i, j) (M)[(i) + (j) * (ld)]

static double *sv_new(oc_idx n) { return (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double)); }

static double sv_nrm2(const double *x, oc_idx n) {
  double s = 0, mx = 0;
  oc_idx i;
  oc_dgemv_t(n, 1, 1.0, x, n > 0 ? n : 1, x, &s);
  if ((s > 1e-280 && s < 1e280) || n <= 0) return n <= 0 ? 0 : sqrt(s);
  for (i = 0; i < n; i++) if (fabs(x[i]) > mx) mx = fabs(x[i]);
  if (mx == 0) return 0;
  for (s = 0, i = 0; i < n; i++) s += (x[i] / mx) * (x[i] / mx);
  return mx * sqrt(s);
}

/* reflector H = I - tau v v', v = [1; x], that maps [*alpha; x] to [beta; 0]; x becomes v(2:end), *alpha beta */
static double sv_house(double *alpha, double *x, oc_idx n) {
  double nr = sv_nrm2(x, n), a = *alpha, beta, tau, d;
  oc_idx i;
  if (nr == 0) return 0;
  beta = -copysign(hypot(a, nr), a);
  if (fabs(beta) < DBL_MIN / DBL_EPSILON) { /* negligible next to the scaled matrix */
    for (i = 0; i < n; i++) x[i] = 0;
    return 0;
  }
  tau = (beta - a) / beta;
  d = a - beta;
  for (i = 0; i < n; i++) x[i] /= d;
  *alpha = beta;
  return tau;
}

/* C (m x nc) := H C with H = H1 H2 .. Hk (or its transpose), Hi = I - tau(i) v(i) v(i)'. The v are the columns of
   W (leading dimension ldw), unit lower trapezoidal; the diagonal and what lies above are not read. */
static void sv_block_apply(oc_idx m, oc_idx k, const double *W, oc_idx ldw, const double *tau, int trans, double *C,
                           oc_idx ldc, oc_idx nc) {
  double *V, *Vt, *T, *Z, *X, *w;
  oc_idx i, j, l, c;
  if (m <= 0 || nc <= 0 || k <= 0) return;
  V = sv_new(m * k);
  Vt = sv_new(m * k);
  T = (double *)oc_calloc((size_t)(k * k), sizeof(double));
  Z = (double *)oc_calloc((size_t)(k * nc), sizeof(double));
  X = sv_new(k * nc);
  w = sv_new(k);
  for (j = 0; j < k; j++)
    for (i = 0; i < m; i++) SV_AT(V, m, i, j) = i < j ? 0 : i == j ? 1 : SV_AT(W, ldw, i, j);
  for (j = 0; j < k; j++)
    for (i = 0; i < m; i++) SV_AT(Vt, k, j, i) = SV_AT(V, m, i, j);
  for (j = 0; j < k; j++) { /* T(0:j, j) = -tau(j) T(0:j, 0:j) V(:, 0:j)' v(j) */
    for (i = 0; i < j; i++) w[i] = 0;
    oc_dgemv_t(m - j, j, 1.0, V + j, m, V + j + j * m, w);
    for (i = 0; i < j; i++) {
      double t = 0;
      for (l = i; l < j; l++) t += SV_AT(T, k, i, l) * w[l];
      SV_AT(T, k, i, j) = -tau[j] * t;
    }
    SV_AT(T, k, j, j) = tau[j];
  }
  oc_dgemm(k, nc, m, 1.0, Vt, k, C, ldc, Z, k);
  for (c = 0; c < nc; c++)
    for (i = 0; i < k; i++) {
      double t = 0;
      if (trans) for (l = 0; l <= i; l++) t += SV_AT(T, k, l, i) * SV_AT(Z, k, l, c);
      else for (l = i; l < k; l++) t += SV_AT(T, k, i, l) * SV_AT(Z, k, l, c);
      SV_AT(X, k, i, c) = t;
    }
  oc_dgemm(m, nc, k, -1.0, V, m, X, k, C, ldc);
  free(V);
  free(Vt);
  free(T);
  free(Z);
  free(X);
  free(w);
}

/* QR factorisation of W (m x n, m >= n) in place */
static void sv_geqrf(double *W, oc_idx m, oc_idx n, double *tau) {
  oc_idx j0, j, c, nb;
  double w[SV_NB];
  for (j0 = 0; j0 < n; j0 += nb) {
    nb = n - j0 < SV_NB ? n - j0 : SV_NB;
    for (j = j0; j < j0 + nb; j++) {
      double *v = W + j + j * m, beta;
      oc_idx r = j0 + nb - j - 1;
      tau[j] = sv_house(v, v + 1, m - j - 1);
      if (tau[j] == 0 || r == 0) continue;
      beta = *v;
      *v = 1;
      for (c = 0; c < r; c++) w[c] = 0;
      oc_dgemv_t(m - j, r, 1.0, v + m, m, v, w);
      for (c = 0; c < r; c++) oc_daxpy(m - j, -tau[j] * w[c], v, v + (c + 1) * m);
      *v = beta;
    }
    sv_block_apply(m - j0, nb, W + j0 + j0 * m, m, tau + j0, 1, W + j0 + (j0 + nb) * m, m, n - j0 - nb);
  }
}

/* Q (m x qc) := the first qc columns of H1 H2 .. Hk */
static void sv_orgqr(const double *W, oc_idx ldw, oc_idx m, oc_idx k, const double *tau, double *Q, oc_idx ldq, oc_idx qc) {
  oc_idx i, j, j0, nb;
  for (j = 0; j < qc; j++)
    for (i = 0; i < m; i++) SV_AT(Q, ldq, i, j) = i == j;
  if (k <= 0) return;
  for (j0 = (k - 1) / SV_NB * SV_NB; j0 >= 0; j0 -= SV_NB) {
    nb = k - j0 < SV_NB ? k - j0 : SV_NB;
    sv_block_apply(m - j0, nb, W + j0 + j0 * ldw, ldw, tau + j0, 0, Q + j0 + j0 * ldq, ldq, qc - j0);
  }
}

/* A (m x n, m >= n) = Q B P' with B upper bidiagonal (d, e). The reflectors of Q stay below the diagonal of A; those
   of P go to the lower triangle of G (n x n), the i-th starting with its implicit 1 at row i + 1. */
static void sv_gebrd(double *A, oc_idx m, oc_idx n, double *d, double *e, double *tauq, double *taup, double *G) {
  oc_idx k0, i, j, nb, nc = n > 0 ? n : 1;
  double *X = sv_new(m * SV_NB), *Y = sv_new(n * SV_NB), *Yt = sv_new(n * SV_NB), t[SV_NB + 1], r[SV_NB + 1];
  for (k0 = 0; k0 < n; k0 += nb) {
    double *a = A + k0 + k0 * m, *g = G + k0 + k0 * nc; /* g holds the rows of U' as columns */
    oc_idx M = m - k0, N = n - k0;
    nb = N < SV_NB ? N : SV_NB;
    for (i = 0; i < nb; i++) {
      double *ai = a + i + i * m, *y = Y + i * N, *x = X + i * M, *u = g + i * nc;
      /* bring column i up to date: a -= V Y(i,:)' + X U(:,i) */
      for (j = 0; j < i; j++) { t[j] = SV_AT(Y, N, i, j); r[j] = SV_AT(g, nc, i, j); }
      if (i > 0) {
        oc_dgemm(M - i, 1, i, -1.0, a + i, m, t, i, ai, m);
        oc_dgemm(M - i, 1, i, -1.0, X + i, M, r, i, ai, m);
      }
      tauq[k0 + i] = sv_house(ai, ai + 1, M - i - 1);
      d[k0 + i] = *ai;
      if (i == N - 1) { e[k0 + i] = 0; taup[k0 + i] = 0; continue; }
      *ai = 1;
      /* y = tauq (A - V Y' - X U')' v over the columns that follow */
      for (j = i + 1; j < N; j++) y[j] = 0;
      oc_dgemv_t(M - i, N - i - 1, 1.0, ai + m, m, ai, y + i + 1);
      for (j = 0; j < i; j++) t[j] = r[j] = 0;
      if (i > 0) {
        oc_dgemv_t(M - i, i, 1.0, a + i, m, ai, t);
        oc_dgemm(N - i - 1, 1, i, -1.0, Y + i + 1, N, t, i, y + i + 1, N);
        oc_dgemv_t(M - i, i, 1.0, X + i, M, ai, r);
        oc_dgemm(N - i - 1, 1, i, -1.0, g + i + 1, nc, r, i, y + i + 1, N);
      }
      for (j = i + 1; j < N; j++) y[j] *= tauq[k0 + i];
      /* bring row i up to date and reduce it */
      for (j = i + 1; j < N; j++) u[j] = SV_AT(a, m, i, j);
      for (j = 0; j <= i; j++) t[j] = SV_AT(a, m, i, j);
      for (j = 0; j < i; j++) r[j] = SV_AT(X, M, i, j);
      oc_dgemm(N - i - 1, 1, i + 1, -1.0, Y + i + 1, N, t, i + 1, u + i + 1, nc);
      if (i > 0) oc_dgemm(N - i - 1, 1, i, -1.0, g + i + 1, nc, r, i, u + i + 1, nc);
      taup[k0 + i] = sv_house(u + i + 1, u + i + 2, N - i - 2);
      e[k0 + i] = u[i + 1];
      u[i + 1] = 1;
      /* x = taup (A - V Y' - X U') u over the rows that follow */
      for (j = i + 1; j < M; j++) x[j] = 0;
      oc_dgemm(M - i - 1, 1, N - i - 1, 1.0, ai + 1 + m, m, u + i + 1, nc, x + i + 1, M);
      for (j = 0; j <= i; j++) t[j] = r[j] = 0;
      oc_dgemv_t(N - i - 1, i + 1, 1.0, Y + i + 1, N, u + i + 1, t);
      oc_dgemm(M - i - 1, 1, i + 1, -1.0, a + i + 1, m, t, i + 1, x + i + 1, M);
      if (i > 0) {
        oc_dgemv_t(N - i - 1, i, 1.0, g + i + 1, nc, u + i + 1, r);
        oc_dgemm(M - i - 1, 1, i, -1.0, X + i + 1, M, r, i, x + i + 1, M);
      }
      for (j = i + 1; j < M; j++) x[j] *= taup[k0 + i];
    }
    if (nb < N) { /* A22 -= V Y' + X U' */
      oc_idx R = N - nb;
      for (j = 0; j < nb; j++)
        for (i = 0; i < R; i++) SV_AT(Yt, nb, j, i) = SV_AT(Y, N, nb + i, j);
      oc_dgemm(M - nb, R, nb, -1.0, a + nb, m, Yt, nb, a + nb + nb * m, m);
      for (j = 0; j < nb; j++)
        for (i = 0; i < R; i++) SV_AT(Yt, nb, j, i) = SV_AT(g, nc, nb + i, j);
      oc_dgemm(M - nb, R, nb, -1.0, X + nb, M, Yt, nb, a + nb + nb * m, m);
    }
  }
  free(X);
  free(Y);
  free(Yt);
}

/* ---- rotations waiting to be applied to the columns of a matrix ---- */
#define SV_QRUN 256 /* sweeps held back at most */
typedef struct {
  double *A;
  oc_idx m, ld, nrot, nrun, cap;
  double *c, *s;
  struct { oc_idx col, cnt, at; int back; } run[SV_QRUN];
} sv_queue;

static void sv_flush(sv_queue *q) {
  oc_idx i, k, r;
  for (i = 0; i < q->m; i += r) {
    r = q->m - i < 32 ? q->m - i : 32;
    for (k = 0; k < q->nrun; k++)
      oc_drots(r, q->run[k].cnt, q->c + q->run[k].at, q->s + q->run[k].at, q->A + i + q->run[k].col * q->ld, q->ld, q->run[k].back);
  }
  q->nrot = q->nrun = 0;
}
/* room for cnt more rotations on columns col .. col+cnt; the caller fills q->c and q->s from the index returned */
static oc_idx sv_push(sv_queue *q, oc_idx col, oc_idx cnt, int back) {
  oc_idx at;
  if (q->nrun == SV_QRUN || q->nrot + cnt > q->cap) sv_flush(q);
  at = q->nrot;
  q->run[q->nrun].col = col;
  q->run[q->nrun].cnt = cnt;
  q->run[q->nrun].at = at;
  q->run[q->nrun].back = back;
  q->nrun++;
  q->nrot += cnt;
  return at;
}
static sv_queue *sv_queue_new(double *A, oc_idx m, oc_idx n) {
  sv_queue *q;
  if (!A || m <= 0) return NULL;
  q = (sv_queue *)oc_malloc(sizeof *q);
  q->nrot = q->nrun = 0;
  q->cap = 32 * n; /* a sweep has at most n - 1 rotations */
  q->A = A;
  q->m = q->ld = m;
  q->c = sv_new(q->cap);
  q->s = sv_new(q->cap);
  return q;
}
static void sv_queue_free(sv_queue *q) {
  if (!q) return;
  sv_flush(q);
  free(q->c);
  free(q->s);
  free(q);
}

/* [c s; -s c] * [f; g] = [r; 0], c >= 0 */
static void sv_lartg(double f, double g, double *c, double *s, double *r) {
  double f1 = fabs(f), g1 = fabs(g), u = 1, d;
  if (g == 0) { *c = 1; *s = 0; *r = f; return; }
  if (f == 0) { *c = 0; *s = copysign(1, g); *r = g1; return; }
  if (f1 < 1.5e-154 || g1 < 1.5e-154 || f1 > 4e153 || g1 > 4e153) {
    u = f1 > g1 ? f1 : g1;
    if (u < DBL_MIN) u = DBL_MIN;
    f /= u;
    g /= u;
    f1 = fabs(f);
  }
  d = sqrt(f * f + g * g);
  *c = f1 / d;
  *r = copysign(d, f);
  *s = g / *r;
  *r *= u;
}

/* smaller singular value of [f g; 0 h] */
static double sv_las2(double f, double g, double h) {
  double fa = fabs(f), ga = fabs(g), ha = fabs(h), mn = fa < ha ? fa : ha, mx = fa < ha ? ha : fa, as, at, au, c;
  if (mn == 0) return 0;
  if (ga < mx) {
    as = 1 + mn / mx;
    at = (mx - mn) / mx;
    au = (ga / mx) * (ga / mx);
    c = 2 / (sqrt(as * as + au) + sqrt(at * at + au));
    return mn * c;
  }
  au = mx / ga;
  if (au == 0) return (mn * mx) / ga;
  as = 1 + mn / mx;
  at = (mx - mn) / mx;
  c = 1 / (sqrt(1 + (as * au) * (as * au)) + sqrt(1 + (at * au) * (at * au)));
  mn = (mn * c) * au;
  return mn + mn;
}

/* [csl snl; -snl csl] * [f g; 0 h] * [csr -snr; snr csr] = diag(ssmax, ssmin) */
static void sv_lasv2(double f, double g, double h, double *ssmin, double *ssmax, double *snr, double *csr, double *snl, double *csl) {
  double ft = f, fa = fabs(f), ht = h, ha = fabs(h), gt = g, ga = fabs(g), clt, crt, slt, srt, sgn;
  int pmax = 1, swap = ha > fa;
  if (swap) {
    double t = ft;
    pmax = 3;
    ft = ht; ht = t;
    t = fa; fa = ha; ha = t;
  }
  if (ga == 0) {
    *ssmin = ha; *ssmax = fa;
    clt = crt = 1;
    slt = srt = 0;
  } else {
    int gasmal = 1;
    if (ga > fa) {
      pmax = 2;
      if (fa / ga < SV_EPS) {
        gasmal = 0;
        *ssmax = ga;
        *ssmin = ha > 1 ? fa / (ga / ha) : (fa / ga) * ha;
        clt = 1; slt = ht / gt; srt = 1; crt = ft / gt;
      }
    }
    if (gasmal) {
      double d = fa - ha, l = d == fa ? 1 : d / fa, m = gt / ft, t = 2 - l, mm = m * m, tt = t * t;
      double s = sqrt(tt + mm), r = l == 0 ? fabs(m) : sqrt(l * l + mm), a = 0.5 * (s + r);
      *ssmin = ha / a;
      *ssmax = fa * a;
      if (mm == 0) t = l == 0 ? copysign(2, ft) * copysign(1, gt) : gt / copysign(d, ft) + m / t;
      else t = (m / (s + t) + m / (r + l)) * (1 + a);
      l = sqrt(t * t + 4);
      crt = 2 / l;
      srt = t / l;
      clt = (crt + srt * m) / a;
      slt = (ht / ft) * srt / a;
    }
  }
  if (swap) { *csl = srt; *snl = crt; *csr = slt; *snr = clt; }
  else { *csl = clt; *snl = slt; *csr = crt; *snr = srt; }
  sgn = pmax == 1 ? copysign(1, *csr) * copysign(1, *csl) * copysign(1, f)
      : pmax == 2 ? copysign(1, *snr) * copysign(1, *csl) * copysign(1, g)
                  : copysign(1, *snr) * copysign(1, *snl) * copysign(1, h);
  *ssmax = copysign(*ssmax, sgn);
  *ssmin = copysign(*ssmin, sgn * copysign(1, f) * copysign(1, h));
}

/* Singular values of the n x n bidiagonal matrix (d, e), upper or lower, into d in descending order; the rotations
   go to the first n columns of U (mu rows) and V (mv rows) unless these are NULL. Returns 0, or 1 when the
   iteration does not converge. */
static int sv_bdsqr(int lower, oc_idx n, double *d, double *e, double *U, oc_idx mu, double *V, oc_idx mv) {
  const double tol = pow(SV_EPS, -0.125) * SV_EPS; /* LAPACK: max(10, min(100, eps^(-1/8))) * eps */
  sv_queue *qu = sv_queue_new(U, mu, n), *qv = sv_queue_new(V, mv, n);
  double *w = sv_new(4 * n), *cr = w, *sr = w + n, *cl = w + 2 * n, *sl = w + 3 * n;
  double smax, sminl = 0, sminoa, mu0, thresh, c, s, r;
  oc_idx i, j, k, ll, m = n, oldll = -2, oldm = -2;
  double iter = 0, maxit = 6.0 * (double)n * (double)n;
  int dir = 0, fail = 0;
  if (n > 1) {
    if (lower) {
      oc_idx at = qu ? sv_push(qu, 0, n - 1, 0) : 0;
      for (i = 0; i < n - 1; i++) {
        sv_lartg(d[i], e[i], &c, &s, &r);
        d[i] = r;
        e[i] = s * d[i + 1];
        d[i + 1] = c * d[i + 1];
        if (qu) { qu->c[at + i] = c; qu->s[at + i] = s; }
      }
    }
    sminoa = mu0 = fabs(d[0]);
    for (i = 1; i < n && sminoa != 0; i++) {
      mu0 = fabs(d[i]) * (mu0 / (mu0 + fabs(e[i - 1])));
      if (mu0 < sminoa) sminoa = mu0;
    }
    thresh = tol * (sminoa / sqrt((double)n));
    if (thresh < maxit * DBL_MIN) thresh = maxit * DBL_MIN;
    while (m > 1) { /* rows and columns m .. n-1 are done */
      oc_idx last = m - 1;
      int cut = 0;
      if (iter > maxit) { fail = 1; break; }
      smax = fabs(d[last]);
      for (ll = last - 1; ll >= 0; ll--) {
        double ad = fabs(d[ll]), ae = fabs(e[ll]);
        if (ae <= thresh) { e[ll] = 0; cut = 1; break; }
        if (ad > smax) smax = ad;
        if (ae > smax) smax = ae;
      }
      if (cut && ll == last - 1) { m--; continue; }
      ll++; /* the unreduced block is ll .. last */
      if (ll == last - 1) {
        double smn, smx, csr, snr, csl, snl;
        sv_lasv2(d[ll], e[ll], d[last], &smn, &smx, &snr, &csr, &snl, &csl);
        d[ll] = smx;
        e[ll] = 0;
        d[last] = smn;
        if (qv) { k = sv_push(qv, ll, 1, 0); qv->c[k] = csr; qv->s[k] = snr; }
        if (qu) { k = sv_push(qu, ll, 1, 0); qu->c[k] = csl; qu->s[k] = snl; }
        m -= 2;
        continue;
      }
      if (ll > oldm || last < oldll || oldm < 0) dir = fabs(d[ll]) >= fabs(d[last]) ? 1 : 2; /* chase from large to small */
      cut = 0;
      if (dir == 1) {
        if (fabs(e[last - 1]) <= tol * fabs(d[last])) { e[last - 1] = 0; continue; }
        sminl = mu0 = fabs(d[ll]);
        for (i = ll; i < last; i++) {
          if (fabs(e[i]) <= tol * mu0) { e[i] = 0; cut = 1; break; }
          mu0 = fabs(d[i + 1]) * (mu0 / (mu0 + fabs(e[i])));
          if (mu0 < sminl) sminl = mu0;
        }
      } else {
        if (fabs(e[ll]) <= tol * fabs(d[ll])) { e[ll] = 0; continue; }
        sminl = mu0 = fabs(d[last]);
        for (i = last - 1; i >= ll; i--) {
          if (fabs(e[i]) <= tol * mu0) { e[i] = 0; cut = 1; break; }
          mu0 = fabs(d[i]) * (mu0 / (mu0 + fabs(e[i])));
          if (mu0 < sminl) sminl = mu0;
        }
      }
      if (cut) continue;
      oldll = ll;
      oldm = last;
      {
        double shift = 0, sll, f, g, cs = 1, ocs = 1, osn = 0, h;
        k = last - ll;
        if ((double)n * tol * (sminl / smax) > (SV_EPS > 0.01 * tol ? SV_EPS : 0.01 * tol)) {
          if (dir == 1) { sll = fabs(d[ll]); shift = sv_las2(d[last - 1], e[last - 1], d[last]); }
          else { sll = fabs(d[last]); shift = sv_las2(d[ll], e[ll], d[ll + 1]); }
          if (sll > 0 && (shift / sll) * (shift / sll) < SV_EPS) shift = 0;
        }
        iter += (double)k;
        if (shift == 0 && dir == 1) {
          for (i = ll; i < last; i++) {
            j = i - ll;
            sv_lartg(d[i] * cs, e[i], &cs, &s, &r);
            if (i > ll) e[i - 1] = osn * r;
            sv_lartg(ocs * r, d[i + 1] * s, &ocs, &osn, &d[i]);
            cr[j] = cs; sr[j] = s; cl[j] = ocs; sl[j] = osn;
          }
          h = d[last] * cs;
          d[last] = h * ocs;
          e[last - 1] = h * osn;
        } else if (shift == 0) {
          for (i = last; i > ll; i--) {
            j = i - ll - 1;
            sv_lartg(d[i] * cs, e[i - 1], &cs, &s, &r);
            if (i < last) e[i] = osn * r;
            sv_lartg(ocs * r, d[i - 1] * s, &ocs, &osn, &d[i]);
            cl[j] = cs; sl[j] = -s; cr[j] = ocs; sr[j] = -osn;
          }
          h = d[ll] * cs;
          d[ll] = h * ocs;
          e[ll] = h * osn;
        } else if (dir == 1) {
          f = (fabs(d[ll]) - shift) * (copysign(1, d[ll]) + shift / d[ll]);
          g = e[ll];
          for (i = ll; i < last; i++) {
            j = i - ll;
            sv_lartg(f, g, &c, &s, &r);
            cr[j] = c; sr[j] = s;
            if (i > ll) e[i - 1] = r;
            f = c * d[i] + s * e[i];
            e[i] = c * e[i] - s * d[i];
            g = s * d[i + 1];
            d[i + 1] = c * d[i + 1];
            sv_lartg(f, g, &c, &s, &d[i]);
            cl[j] = c; sl[j] = s;
            f = c * e[i] + s * d[i + 1];
            d[i + 1] = c * d[i + 1] - s * e[i];
            if (i < last - 1) {
              g = s * e[i + 1];
              e[i + 1] = c * e[i + 1];
            }
          }
          e[last - 1] = f;
        } else {
          f = (fabs(d[last]) - shift) * (copysign(1, d[last]) + shift / d[last]);
          g = e[last - 1];
          for (i = last; i > ll; i--) {
            j = i - ll - 1;
            sv_lartg(f, g, &c, &s, &r);
            cl[j] = c; sl[j] = -s;
            if (i < last) e[i] = r;
            f = c * d[i] + s * e[i - 1];
            e[i - 1] = c * e[i - 1] - s * d[i];
            g = s * d[i - 1];
            d[i - 1] = c * d[i - 1];
            sv_lartg(f, g, &c, &s, &d[i]);
            cr[j] = c; sr[j] = -s;
            f = c * e[i - 1] + s * d[i - 1];
            d[i - 1] = c * d[i - 1] - s * e[i - 1];
            if (i > ll + 1) {
              g = s * e[i - 2];
              e[i - 2] = c * e[i - 2];
            }
          }
          e[ll] = f;
        }
        if (qv) { j = sv_push(qv, ll, k, dir == 2); memcpy(qv->c + j, cr, (size_t)k * sizeof(double)); memcpy(qv->s + j, sr, (size_t)k * sizeof(double)); }
        if (qu) { j = sv_push(qu, ll, k, dir == 2); memcpy(qu->c + j, cl, (size_t)k * sizeof(double)); memcpy(qu->s + j, sl, (size_t)k * sizeof(double)); }
        j = dir == 1 ? last - 1 : ll;
        if (fabs(e[j]) <= thresh) e[j] = 0;
      }
    }
  }
  sv_queue_free(qu);
  sv_queue_free(qv);
  free(w);
  for (i = 0; i < n; i++)
    if (d[i] < 0) {
      d[i] = -d[i];
      if (V) for (j = 0; j < mv; j++) V[j + i * mv] = -V[j + i * mv];
    } else if (d[i] == 0) d[i] = 0; /* no negative zero */
  for (i = 0; i < n - 1; i++) { /* the smallest of what is left goes last, as DBDSQR orders ties */
    oc_idx e1 = n - 1 - i;
    k = 0;
    for (j = 1; j <= e1; j++) if (d[j] <= d[k]) k = j;
    if (k == e1) continue;
    r = d[k]; d[k] = d[e1]; d[e1] = r;
    if (V) for (j = 0; j < mv; j++) { r = V[j + k * mv]; V[j + k * mv] = V[j + e1 * mv]; V[j + e1 * mv] = r; }
    if (U) for (j = 0; j < mu; j++) { r = U[j + k * mu]; U[j + k * mu] = U[j + e1 * mu]; U[j + e1 * mu] = r; }
  }
  return fail;
}

void oc_dgesvd(const double *A, oc_idx m, oc_idx n, double *s, double *U, oc_idx uc, double *V, oc_idx vc) {
  /* W is the tall one of A and A': W = L diag(s) R', L with lc columns; for a wide A the roles of U and V swap */
  int wide = m < n, want = U && V, qr, fail;
  oc_idx M = wide ? n : m, N = wide ? m : n, lc = wide ? vc : uc, i, j;
  double *W, *L = wide ? V : U, *R = wide ? U : V, *e, *tauq, *taup, *G, *B, *Q0 = NULL, big = 0, scale = 1;
  if (N <= 0) return;
  W = sv_new(M * N);
  for (j = 0; j < n; j++)
    for (i = 0; i < m; i++) {
      double v = A[i + j * m];
      if (fabs(v) > big) big = fabs(v);
      if (wide) W[j + i * M] = v;
      else W[i + j * M] = v;
    }
  if (big > 0 && (big < 1e-140 || big > 1e140)) { /* a power of two, so exact */
    int x;
    frexp(big, &x);
    scale = ldexp(1, x < -1000 ? -1000 : x);
    for (i = 0; i < M * N; i++) W[i] /= scale;
  }
  e = sv_new(N);
  tauq = sv_new(N);
  taup = sv_new(N);
  G = (double *)oc_calloc((size_t)(N * N), sizeof(double));
  qr = M > N && M >= (oc_idx)(1.6 * (double)N);
  B = W;
  if (qr) { /* W = Q0 R0; a wide A continues with the lower triangular R0', as DGESVD does */
    sv_geqrf(W, M, N, tauq);
    if (want) {
      Q0 = sv_new(M * lc);
      sv_orgqr(W, M, M, N, tauq, Q0, M, lc);
    }
    B = (double *)oc_calloc((size_t)(N * N), sizeof(double));
    for (j = 0; j < N; j++)
      for (i = 0; i <= j; i++) {
        if (wide) B[j + i * N] = W[i + j * M];
        else B[i + j * N] = W[i + j * M];
      }
  }
  sv_gebrd(B, qr ? N : M, N, s, e, tauq, taup, G);
  if (!want) fail = sv_bdsqr(wide && !qr, N, s, e, NULL, 0, NULL, 0);
  else {
    double *q = qr ? sv_new(N * N) : L, *P = qr && wide ? sv_new(N * N) : R, *Z;
    oc_idx mq = qr ? N : M;
    sv_orgqr(B, mq, mq, N, tauq, q, mq, qr ? N : lc);
    for (i = 0; i < N * N; i++) P[i] = 0;
    P[0] = 1;
    if (N > 1) sv_orgqr(G + 1, N, N - 1, N - 1, taup, P + 1 + N, N, N - 1);
    if (!qr) fail = wide ? sv_bdsqr(1, N, s, e, P, N, q, mq) : sv_bdsqr(0, N, s, e, q, mq, P, N);
    else {
      fail = sv_bdsqr(0, N, s, e, q, N, P, N);
      Z = wide ? P : q; /* the factor on the side of Q0 */
      for (i = 0; i < M * lc; i++) L[i] = i < M * N ? 0 : Q0[i];
      oc_dgemm(M, N, N, 1.0, Q0, M, Z, N, L, M);
      if (wide) memcpy(R, q, (size_t)(N * N) * sizeof(double));
      free(q);
      if (wide) free(P);
    }
  }
  if (scale != 1) for (i = 0; i < N; i++) s[i] *= scale;
  if (fail) oc_warning("svd: the QR iteration did not converge; result may be inaccurate");
  if (qr) free(B);
  free(Q0);
  free(W);
  free(e);
  free(tauq);
  free(taup);
  free(G);
}
