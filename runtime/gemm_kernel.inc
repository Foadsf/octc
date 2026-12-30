/* gemm_kernel.inc - one instruction-set variant of the matrix-multiplication kernels.
 *
 * octrt_gemm.c includes this file once per variant, after defining
 *   GM_FN(x)          name of function x in this variant
 *   GM_ATTR           function attribute that enables the instruction set
 *   GM_V, GM_VL       vector type and its number of doubles
 *   GM_LD, GM_ST      unaligned load and store
 *   GM_SPL            broadcast
 *   GM_FMA(a, b, c)   a * b + c on vectors (fused in the fused variants)
 *   GM_SFMA(a, b, c)  the same on scalars
 *   GM_NV             vectors per micro-panel of A (2 or 3)
 *   GM_NR             columns per micro-panel of B (4 or 8)
 *   GM_FUSED, GM_MC   1 when GM_FMA rounds once; rows of A packed at a time
 *
 * Every element of a product is summed in order from zero, whatever path computes it, so the result
 * does not depend on the vector length or on which of the functions below handled it.
 *
 * SPDX-License-Identifier: MIT
 */
#define GM_MR (GM_NV * GM_VL)

#if GM_NV == 3
#define GM_DECL(j) GM_V s##j##0 = GM_SPL(0.0), s##j##1 = s##j##0, s##j##2 = s##j##0;
#define GM_LOADA GM_V a0 = GM_LD(a), a1 = GM_LD(a + GM_VL), a2 = GM_LD(a + 2 * GM_VL);
#define GM_STEP(j) { GM_V q = GM_SPL(b[j]); s##j##0 = GM_FMA(a0, q, s##j##0); s##j##1 = GM_FMA(a1, q, s##j##1); s##j##2 = GM_FMA(a2, q, s##j##2); }
#define GM_PUT(j) { double *p = c + j * ldc; GM_ST(p, GM_FMA(s##j##0, av, GM_LD(p))); GM_ST(p + GM_VL, GM_FMA(s##j##1, av, GM_LD(p + GM_VL))); GM_ST(p + 2 * GM_VL, GM_FMA(s##j##2, av, GM_LD(p + 2 * GM_VL))); }
#else
#define GM_DECL(j) GM_V s##j##0 = GM_SPL(0.0), s##j##1 = s##j##0;
#define GM_LOADA GM_V a0 = GM_LD(a), a1 = GM_LD(a + GM_VL);
#define GM_STEP(j) { GM_V q = GM_SPL(b[j]); s##j##0 = GM_FMA(a0, q, s##j##0); s##j##1 = GM_FMA(a1, q, s##j##1); }
#define GM_PUT(j) { double *p = c + j * ldc; GM_ST(p, GM_FMA(s##j##0, av, GM_LD(p))); GM_ST(p + GM_VL, GM_FMA(s##j##1, av, GM_LD(p + GM_VL))); }
#endif
#if GM_NR == 8
#define GM_ALL(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#else
#define GM_ALL(X) X(0) X(1) X(2) X(3)
#endif

/* C(MR x NR) += al * A * B from packed panels; al is 1 or -1, so scaling is exact */
GM_ATTR static void GM_FN(ker)(oc_idx k, const double *a, const double *b, double al, double *c, oc_idx ldc) {
  GM_V av = GM_SPL(al);
  GM_ALL(GM_DECL)
  for (; k > 0; k--, a += GM_MR, b += GM_NR) {
    GM_LOADA
    GM_ALL(GM_STEP)
  }
  GM_ALL(GM_PUT)
}

/* A (m x k) into panels of MR rows, short panels padded with zeros */
GM_ATTR static void GM_FN(packa)(oc_idx m, oc_idx k, const double *A, oc_idx lda, double *q) {
  oc_idx i, l, x;
  for (i = 0; i + GM_MR <= m; i += GM_MR)
    for (l = 0; l < k; l++, q += GM_MR) {
      const double *a = A + i + l * lda;
      for (x = 0; x < GM_NV; x++) GM_ST(q + x * GM_VL, GM_LD(a + x * GM_VL));
    }
  if (i < m)
    for (l = 0; l < k; l++, q += GM_MR)
      for (x = 0; x < GM_MR; x++) q[x] = i + x < m ? A[i + x + l * lda] : 0;
}

/* B (k x n) into panels of NR columns, short panels padded with zeros */
GM_ATTR static void GM_FN(packb)(oc_idx k, oc_idx n, const double *B, oc_idx ldb, double *q) {
  oc_idx j, l, x;
  for (j = 0; j + GM_NR <= n; j += GM_NR) {
    const double *b = B + j * ldb;
    for (l = 0; l < k; l++, q += GM_NR)
      for (x = 0; x < GM_NR; x++) q[x] = b[l + x * ldb];
  }
  if (j < n)
    for (l = 0; l < k; l++, q += GM_NR)
      for (x = 0; x < GM_NR; x++) q[x] = j + x < n ? B[l + (j + x) * ldb] : 0;
}

/* y += al * x, one rounding per element in the fused variants */
GM_ATTR static void GM_FN(axpy)(oc_idx n, double al, const double *x, double *y) {
  GM_V av = GM_SPL(al);
  oc_idx i = 0;
  for (; i + GM_VL <= n; i += GM_VL) GM_ST(y + i, GM_FMA(av, GM_LD(x + i), GM_LD(y + i)));
  for (; i < n; i++) y[i] = GM_SFMA(al, x[i], y[i]);
}

/* y += al * A' * x. Each dot product runs in eight interleaved sums whatever the vector length, so every
   fused variant rounds alike; GM_VL columns go together, which makes eight vector sums. */
#define GM_LV (8 / GM_VL)
#define GM_SLOTS(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define GM_TDECL(t) const double *p##t = A + (j + t / GM_LV) * lda + (t % GM_LV) * GM_VL; GM_V s##t = GM_SPL(0.0);
#define GM_TSTEP(t) s##t = GM_FMA(GM_LD(p##t + l), GM_LD(x + l + (t % GM_LV) * GM_VL), s##t);
#define GM_TPUT(t) GM_ST(r + t * GM_VL, s##t);
GM_ATTR static void GM_FN(gemvt)(oc_idx m, oc_idx n, double al, const double *A, oc_idx lda, const double *x, double *y) {
  oc_idx i, j = 0, l, m8 = m & ~(oc_idx)7;
  double r[64];
  int q;
  for (; j < n; j += q) {
    if (j + GM_VL <= n) {
      GM_SLOTS(GM_TDECL)
      for (l = 0; l < m8; l += 8) { GM_SLOTS(GM_TSTEP) }
      GM_SLOTS(GM_TPUT)
      q = GM_VL;
    } else {
      const double *p = A + j * lda;
      GM_V s[GM_LV];
      for (q = 0; q < GM_LV; q++) s[q] = GM_SPL(0.0);
      for (l = 0; l < m8; l += 8)
        for (q = 0; q < GM_LV; q++) s[q] = GM_FMA(GM_LD(p + l + q * GM_VL), GM_LD(x + l + q * GM_VL), s[q]);
      for (q = 0; q < GM_LV; q++) GM_ST(r + q * GM_VL, s[q]);
      q = 1;
    }
    for (i = 0; i < q; i++) {
      const double *p = A + (j + i) * lda;
      double *t = r + 8 * i;
      for (l = m8; l < m; l++) t[l - m8] = GM_SFMA(p[l], x[l], t[l - m8]);
      y[j + i] += al * (((t[0] + t[1]) + (t[2] + t[3])) + ((t[4] + t[5]) + (t[6] + t[7])));
    }
  }
}

/* The dot product of x and y in the order that OpenBLAS adds on AVX-512 machines, so that the last digits are Octave's
   there: 32 interleaved sums folded into 16, one more step of 16, then groups of four with two roundings per term and
   up to three single terms. The vector length does not matter. */
#define GM_DV (32 / GM_VL)
GM_ATTR static double GM_FN(dot)(oc_idx n, const double *x, const double *y) {
  oc_idx i = 0;
  double r[32], v[4], t;
  int q, j;
  memset(r, 0, sizeof r);
  if (n >= 32) {
    GM_V s[GM_DV];
    for (q = 0; q < GM_DV; q++) s[q] = GM_SPL(0.0);
    for (; i + 32 <= n; i += 32)
      for (q = 0; q < GM_DV; q++) s[q] = GM_FMA(GM_LD(x + i + q * GM_VL), GM_LD(y + i + q * GM_VL), s[q]);
    for (q = 0; q < GM_DV; q++) GM_ST(r + q * GM_VL, s[q]);
    for (q = 0; q < 4; q++)
      for (j = 0; j < 4; j++) r[4 * q + j] = r[8 * q + j] + r[8 * q + j + 4];
  }
  if (i + 16 <= n) {
    for (q = 0; q < 16; q++) r[q] = GM_SFMA(x[i + q], y[i + q], r[q]);
    i += 16;
  }
  for (j = 0; j < 4; j++) v[j] = ((r[j] + r[4 + j]) + r[8 + j]) + r[12 + j];
  t = (v[0] + v[2]) + (v[1] + v[3]);
  for (; i + 4 <= n; i += 4)
    for (q = 0; q < 4; q++) t += x[i + q] * y[i + q];
  for (; i < n; i++) t = GM_SFMA(x[i], y[i], t);
  return t;
}
#undef GM_DV

/* cnt plane rotations on adjacent columns: columns j and j+1 of the m-row A become c x + s y and c y - s x,
   for j = 0 .. cnt-1, or from cnt-1 down to 0 when back is set */
GM_ATTR static void GM_FN(rots)(oc_idx m, oc_idx cnt, const double *c, const double *s, double *A, oc_idx lda, int back) {
  oc_idx i = 0, q, j;
  for (; i + GM_VL <= m;) {
    int w = i + 4 * GM_VL <= m;
    GM_V z = GM_SPL(0.0), h0, h1 = z, h2 = z, h3 = z;
    double *p = A + i + (back ? cnt * lda : 0);
    h0 = GM_LD(p);
    if (w) { h1 = GM_LD(p + GM_VL); h2 = GM_LD(p + 2 * GM_VL); h3 = GM_LD(p + 3 * GM_VL); }
#define GM_ROTF(h, o) { GM_V y = GM_LD(p + lda + (o)); GM_ST(p + (o), GM_FMA(cv, h, GM_FMA(sv, y, z))); h = GM_FMA(cv, y, GM_FMA(nv, h, z)); }
#define GM_ROTB(h, o) { GM_V x = GM_LD(p - lda + (o)); GM_ST(p + (o), GM_FMA(cv, h, GM_FMA(nv, x, z))); h = GM_FMA(cv, x, GM_FMA(sv, h, z)); }
    for (q = 0; q < cnt; q++) {
      GM_V cv, sv, nv;
      j = back ? cnt - 1 - q : q;
      cv = GM_SPL(c[j]); sv = GM_SPL(s[j]); nv = GM_SPL(-s[j]);
      if (back) {
        GM_ROTB(h0, 0)
        if (w) { GM_ROTB(h1, GM_VL) GM_ROTB(h2, 2 * GM_VL) GM_ROTB(h3, 3 * GM_VL) }
        p -= lda;
      } else {
        GM_ROTF(h0, 0)
        if (w) { GM_ROTF(h1, GM_VL) GM_ROTF(h2, 2 * GM_VL) GM_ROTF(h3, 3 * GM_VL) }
        p += lda;
      }
    }
    GM_ST(p, h0);
    if (w) { GM_ST(p + GM_VL, h1); GM_ST(p + 2 * GM_VL, h2); GM_ST(p + 3 * GM_VL, h3); }
    i += w ? 4 * GM_VL : GM_VL;
  }
  for (; i < m; i++)
    for (q = 0; q < cnt; q++) {
      double x, y, *p;
      j = back ? cnt - 1 - q : q;
      p = A + i + j * lda;
      x = p[0];
      y = p[lda];
      p[0] = GM_SFMA(c[j], x, GM_SFMA(s[j], y, 0.0));
      p[lda] = GM_SFMA(c[j], y, GM_SFMA(-s[j], x, 0.0));
    }
}

/* C += al * A * B without packing: for small products and for those with a vector */
GM_ATTR static void GM_FN(direct)(oc_idx m, oc_idx n, oc_idx k, double al, const double *A, oc_idx lda,
                                  const double *B, oc_idx ldb, double *C, oc_idx ldc) {
  oc_idx i, j = 0, l;
  if (m > 64) { /* tall: follow the columns of A, a block of rows at a time */
    double t[GM_DROWS];
    oc_idx r0, r;
    for (r0 = 0; r0 < m; r0 += r) {
      r = m - r0 < GM_DROWS ? m - r0 : GM_DROWS;
      for (j = 0; j < n; j++) {
        const double *b = B + j * ldb;
        double *c = C + r0 + j * ldc;
        memset(t, 0, (size_t)r * sizeof(double));
        for (l = 0; l + 4 <= k; l += 4) {
          const double *a = A + r0 + l * lda;
          GM_V b0 = GM_SPL(b[l]), b1 = GM_SPL(b[l + 1]), b2 = GM_SPL(b[l + 2]), b3 = GM_SPL(b[l + 3]);
          for (i = 0; i + GM_VL <= r; i += GM_VL) {
            GM_V s = GM_FMA(GM_LD(a + i), b0, GM_LD(t + i));
            s = GM_FMA(GM_LD(a + i + lda), b1, s);
            s = GM_FMA(GM_LD(a + i + 2 * lda), b2, s);
            GM_ST(t + i, GM_FMA(GM_LD(a + i + 3 * lda), b3, s));
          }
          for (; i < r; i++) {
            double s = GM_SFMA(a[i], b[l], t[i]);
            s = GM_SFMA(a[i + lda], b[l + 1], s);
            s = GM_SFMA(a[i + 2 * lda], b[l + 2], s);
            t[i] = GM_SFMA(a[i + 3 * lda], b[l + 3], s);
          }
        }
        for (; l < k; l++) GM_FN(axpy)(r, b[l], A + r0 + l * lda, t);
        for (i = 0; i < r; i++) c[i] += al * t[i];
      }
    }
    return;
  }
  for (; j < n; j++) {
    const double *b = B + j * ldb;
    double *c = C + j * ldc;
    if (m == 1 && j + 4 <= n) { /* row vector * matrix: four columns at a time */
      const double *a = A, *b1 = b + ldb, *b2 = b1 + ldb, *b3 = b2 + ldb;
      double s0 = 0, s1 = 0, s2 = 0, s3 = 0;
      for (l = 0; l < k; l++, a += lda) {
        s0 = GM_SFMA(*a, b[l], s0);
        s1 = GM_SFMA(*a, b1[l], s1);
        s2 = GM_SFMA(*a, b2[l], s2);
        s3 = GM_SFMA(*a, b3[l], s3);
      }
      c[0] += al * s0;
      c[ldc] += al * s1;
      c[2 * ldc] += al * s2;
      c[3 * ldc] += al * s3;
      j += 3;
      continue;
    }
    for (i = 0; i + 4 * GM_VL <= m; i += 4 * GM_VL) {
      const double *a = A + i;
      GM_V s0 = GM_SPL(0.0), s1 = s0, s2 = s0, s3 = s0, av = GM_SPL(al);
      for (l = 0; l < k; l++, a += lda) {
        GM_V q = GM_SPL(b[l]);
        s0 = GM_FMA(GM_LD(a), q, s0);
        s1 = GM_FMA(GM_LD(a + GM_VL), q, s1);
        s2 = GM_FMA(GM_LD(a + 2 * GM_VL), q, s2);
        s3 = GM_FMA(GM_LD(a + 3 * GM_VL), q, s3);
      }
      GM_ST(c + i, GM_FMA(s0, av, GM_LD(c + i)));
      GM_ST(c + i + GM_VL, GM_FMA(s1, av, GM_LD(c + i + GM_VL)));
      GM_ST(c + i + 2 * GM_VL, GM_FMA(s2, av, GM_LD(c + i + 2 * GM_VL)));
      GM_ST(c + i + 3 * GM_VL, GM_FMA(s3, av, GM_LD(c + i + 3 * GM_VL)));
    }
    for (; i + GM_VL <= m; i += GM_VL) {
      const double *a = A + i;
      GM_V s = GM_SPL(0.0);
      for (l = 0; l < k; l++, a += lda) s = GM_FMA(GM_LD(a), GM_SPL(b[l]), s);
      GM_ST(c + i, GM_FMA(s, GM_SPL(al), GM_LD(c + i)));
    }
    for (; i < m; i++) {
      const double *a = A + i;
      double s = 0;
      for (l = 0; l < k; l++, a += lda) s = GM_SFMA(*a, b[l], s);
      c[i] += al * s;
    }
  }
}

static const gm_ops GM_FN(ops) = {GM_MR, GM_NR, GM_MC, GM_FUSED, GM_FN(ker), GM_FN(packa), GM_FN(packb), GM_FN(axpy), GM_FN(direct),
                                  GM_FN(gemvt), GM_FN(rots), GM_FN(dot)};

#undef GM_MR
#undef GM_LV
#undef GM_SLOTS
#undef GM_TDECL
#undef GM_TSTEP
#undef GM_TPUT
#undef GM_ROTF
#undef GM_ROTB
#undef GM_DECL
#undef GM_LOADA
#undef GM_STEP
#undef GM_PUT
#undef GM_ALL
#undef GM_FN
#undef GM_ATTR
#undef GM_V
#undef GM_VL
#undef GM_LD
#undef GM_ST
#undef GM_SPL
#undef GM_FMA
#undef GM_SFMA
#undef GM_NV
#undef GM_NR
#undef GM_FUSED
#undef GM_MC
