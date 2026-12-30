/*
 * octrt_gemm.c - matrix multiplication C += +-A * B on doubles.
 *
 * Packed panels and a register-sized micro-kernel, in variants for AVX-512, AVX2 + FMA, NEON and plain C;
 * x86-64 programs pick theirs when they run, so one executable is safe on any CPU and fast on a recent one.
 *
 * Rounding: each element is accumulated in order with fused multiply-add, as the OpenBLAS inside GNU Octave
 * does it, and long inner dimensions are split where OpenBLAS splits them (GEMM_Q = 384). All variants
 * with fused arithmetic therefore agree to the bit with each other, and with Octave on an AVX-512 machine
 * except for a few rows at the edge of some sizes. x86 CPUs without FMA (before 2013) and 32-bit targets
 * multiply and add separately.
 *
 * SPDX-License-Identifier: MIT
 */
#include "octrt.h"

typedef struct {
  oc_idx mr, nr, mc;
  int fused;
  void (*ker)(oc_idx k, const double *a, const double *b, double al, double *c, oc_idx ldc);
  void (*packa)(oc_idx m, oc_idx k, const double *A, oc_idx lda, double *q);
  void (*packb)(oc_idx k, oc_idx n, const double *B, oc_idx ldb, double *q);
  void (*axpy)(oc_idx n, double al, const double *x, double *y);
  void (*direct)(oc_idx m, oc_idx n, oc_idx k, double al, const double *A, oc_idx lda, const double *B, oc_idx ldb,
                 double *C, oc_idx ldc);
  void (*gemvt)(oc_idx m, oc_idx n, double al, const double *A, oc_idx lda, const double *x, double *y);
  void (*rots)(oc_idx m, oc_idx cnt, const double *c, const double *s, double *A, oc_idx lda, int back);
  double (*dot)(oc_idx n, const double *x, const double *y);
} gm_ops;

#define GM_Q 384      /* longest inner dimension summed in one go */
#define GM_NC 4096    /* columns of B packed at a time (a multiple of every GM_NR) */
#define GM_DROWS 512  /* rows handled at a time by the unpacked path */
#define GM_MAXMRNR (24 * 8)

#if defined(__clang__) || defined(__GNUC__)
#define GM_GNUC 1
#endif
#if defined(__x86_64__) || (defined(_M_X64) && !defined(_M_ARM64EC))
#define GM_X64 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#define GM_ARM64 1
#endif

#if defined(GM_X64)
#if defined(GM_GNUC)
#include <cpuid.h>
#else
#include <intrin.h>
#endif
#if !defined(__clang__)
#include <immintrin.h>
#endif
#elif defined(GM_ARM64) && !defined(__clang__)
#include <arm_neon.h>
#endif

/* 2: AVX-512 (F, DQ, VL), 1: AVX2 and FMA, 0: neither (or not x86-64). Compile with -DOC_CPU_MAX=n to cap it. */
int oc_cpu_level(void) {
  static int level = -1;
#if defined(GM_X64)
  if (level < 0) {
    unsigned b7 = 0, c1 = 0, xcr = 0;
    int lv = 0;
#if defined(GM_GNUC)
    unsigned a, b, c, d;
    if (__get_cpuid(1, &a, &b, &c, &d)) c1 = c;
    if (c1 & (1u << 27)) __asm__ volatile("xgetbv" : "=a"(xcr), "=d"(d) : "c"(0));
    if (__get_cpuid_count(7, 0, &a, &b, &c, &d)) b7 = b;
#else
    int r[4];
    __cpuid(r, 0);
    if (r[0] >= 7) {
      __cpuidex(r, 7, 0);
      b7 = (unsigned)r[1];
    }
    __cpuid(r, 1);
    c1 = (unsigned)r[2];
    if (c1 & (1u << 27)) xcr = (unsigned)_xgetbv(0);
#endif
    if ((xcr & 0x6) == 0x6 && (c1 & (1u << 28)) && (c1 & (1u << 12)) && (b7 & (1u << 5))) lv = 1;
    /* F, DQ and VL: all AVX-512 CPUs but Xeon Phi; LLVM 20 cannot compile some loops for F without VL */
    if (lv && (xcr & 0xE6) == 0xE6 && (b7 & (1u << 16)) && (b7 & (1u << 17)) && (b7 & (1u << 31))) lv = 2;
#if defined(OC_CPU_MAX)
    if (lv > OC_CPU_MAX) lv = OC_CPU_MAX;
#endif
    level = lv;
  }
  return level;
#else
  return level = 0;
#endif
}

/* ---- variants ---- */
#if defined(__clang__)
/* vector types instead of intrinsics: no large headers, and one spelling for every instruction set */
#if defined(__has_builtin)
#if __has_builtin(__builtin_elementwise_fma)
#define GM_VFMA(T, N, a, b, c) __builtin_elementwise_fma(a, b, c)
#endif
#endif
#endif

#if defined(GM_X64)

/* LLVM 18 to 20 (Zig 0.15 has 20) use 512-bit registers only with "evex512"; later versions reject the name */
#if defined(__clang__) && !defined(__apple_build_version__) && __clang_major__ >= 18 && __clang_major__ <= 20
#define GM_AVX512 "evex512,avx512f,avx512vl,avx512dq,avx2,fma"
#else
#define GM_AVX512 "avx512f,avx512vl,avx512dq,avx2,fma"
#endif

#if defined(__clang__)
typedef double gm_v8 __attribute__((vector_size(64)));
typedef double gm_v8u __attribute__((vector_size(64), aligned(8), may_alias));
typedef double gm_v4 __attribute__((vector_size(32)));
typedef double gm_v4u __attribute__((vector_size(32), aligned(8), may_alias));
#ifndef GM_VFMA /* clang before 19: lane by lane, which the optimiser joins again */
#define GM_LANE(a, b, c, i) __builtin_fma((a)[i], (b)[i], (c)[i])
__attribute__((target("avx2,fma"), always_inline)) static inline gm_v4 gm_fma4(gm_v4 a, gm_v4 b, gm_v4 c) {
  return (gm_v4){GM_LANE(a, b, c, 0), GM_LANE(a, b, c, 1), GM_LANE(a, b, c, 2), GM_LANE(a, b, c, 3)};
}
__attribute__((target(GM_AVX512), always_inline)) static inline gm_v8 gm_fma8(gm_v8 a, gm_v8 b, gm_v8 c) {
  return (gm_v8){GM_LANE(a, b, c, 0), GM_LANE(a, b, c, 1), GM_LANE(a, b, c, 2), GM_LANE(a, b, c, 3),
                 GM_LANE(a, b, c, 4), GM_LANE(a, b, c, 5), GM_LANE(a, b, c, 6), GM_LANE(a, b, c, 7)};
}
#define GM_VFMA(T, N, a, b, c) gm_fma##N(a, b, c)
#endif
#endif

#if defined(GM_GNUC)
#define GM_TARGET(s) __attribute__((target(s)))
#else
#define GM_TARGET(s)
#endif
#if defined(GM_GNUC)
#define GM_SFMA_HW(a, b, c) __builtin_fma(a, b, c)
#else
#define GM_SFMA_HW(a, b, c) _mm_cvtsd_f64(_mm_fmadd_sd(_mm_set_sd(a), _mm_set_sd(b), _mm_set_sd(c)))
#endif

#define GM_FN(x) gm_avx512_##x
#define GM_ATTR GM_TARGET(GM_AVX512)
#define GM_VL 8
#if defined(__clang__)
#define GM_V gm_v8
#define GM_LD(p) ((gm_v8) * (const gm_v8u *)(p))
#define GM_ST(p, v) (*(gm_v8u *)(p) = (v))
#define GM_SPL(x) ((gm_v8){x, x, x, x, x, x, x, x})
#define GM_FMA(a, b, c) GM_VFMA(gm_v8, 8, a, b, c)
#else
#define GM_V __m512d
#define GM_LD(p) _mm512_loadu_pd(p)
#define GM_ST(p, v) _mm512_storeu_pd(p, v)
#define GM_SPL(x) _mm512_set1_pd(x)
#define GM_FMA(a, b, c) _mm512_fmadd_pd(a, b, c)
#endif
#define GM_SFMA GM_SFMA_HW
#define GM_NV 3
#define GM_NR 8
#define GM_FUSED 1
#define GM_MC 192
#include "gemm_kernel.inc"

#define GM_FN(x) gm_avx2_##x
#define GM_ATTR GM_TARGET("avx2,fma")
#define GM_VL 4
#if defined(__clang__)
#define GM_V gm_v4
#define GM_LD(p) ((gm_v4) * (const gm_v4u *)(p))
#define GM_ST(p, v) (*(gm_v4u *)(p) = (v))
#define GM_SPL(x) ((gm_v4){x, x, x, x})
#define GM_FMA(a, b, c) GM_VFMA(gm_v4, 4, a, b, c)
#else
#define GM_V __m256d
#define GM_LD(p) _mm256_loadu_pd(p)
#define GM_ST(p, v) _mm256_storeu_pd(p, v)
#define GM_SPL(x) _mm256_set1_pd(x)
#define GM_FMA(a, b, c) _mm256_fmadd_pd(a, b, c)
#endif
#define GM_SFMA GM_SFMA_HW
#define GM_NV 3
#define GM_NR 4
#define GM_FUSED 1
#define GM_MC 72
#include "gemm_kernel.inc"

#define GM_FN(x) gm_base_##x
#define GM_ATTR
#define GM_VL 2
#if defined(__clang__)
typedef double gm_v2 __attribute__((vector_size(16)));
typedef double gm_v2u __attribute__((vector_size(16), aligned(8), may_alias));
#define GM_V gm_v2
#define GM_LD(p) ((gm_v2) * (const gm_v2u *)(p))
#define GM_ST(p, v) (*(gm_v2u *)(p) = (v))
#define GM_SPL(x) ((gm_v2){x, x})
#define GM_FMA(a, b, c) ((a) * (b) + (c))
#else
#define GM_V __m128d
#define GM_LD(p) _mm_loadu_pd(p)
#define GM_ST(p, v) _mm_storeu_pd(p, v)
#define GM_SPL(x) _mm_set1_pd(x)
#define GM_FMA(a, b, c) _mm_add_pd(_mm_mul_pd(a, b), c)
#endif
#define GM_SFMA(a, b, c) ((a) * (b) + (c))
#define GM_NV 2
#define GM_NR 4
#define GM_FUSED 0
#define GM_MC 64
#include "gemm_kernel.inc"

static const gm_ops *gm_get(void) {
  int lv = oc_cpu_level();
  return lv == 2 ? &gm_avx512_ops : lv == 1 ? &gm_avx2_ops : &gm_base_ops;
}

#elif defined(GM_ARM64)

#define GM_FN(x) gm_neon_##x
#define GM_ATTR
#define GM_VL 2
#if defined(__clang__)
typedef double gm_v2 __attribute__((vector_size(16)));
typedef double gm_v2u __attribute__((vector_size(16), aligned(8), may_alias));
#ifndef GM_VFMA
#define GM_VFMA(T, N, a, b, c) ((T){__builtin_fma((a)[0], (b)[0], (c)[0]), __builtin_fma((a)[1], (b)[1], (c)[1])})
#endif
#define GM_V gm_v2
#define GM_LD(p) ((gm_v2) * (const gm_v2u *)(p))
#define GM_ST(p, v) (*(gm_v2u *)(p) = (v))
#define GM_SPL(x) ((gm_v2){x, x})
#define GM_FMA(a, b, c) GM_VFMA(gm_v2, 2, a, b, c)
#else
#define GM_V float64x2_t
#define GM_LD(p) vld1q_f64(p)
#define GM_ST(p, v) vst1q_f64(p, v)
#define GM_SPL(x) vdupq_n_f64(x)
#define GM_FMA(a, b, c) vfmaq_f64(c, a, b)
#endif
#define GM_SFMA(a, b, c) fma(a, b, c)
#define GM_NV 3
#define GM_NR 8
#define GM_FUSED 1
#define GM_MC 96
#include "gemm_kernel.inc"

static const gm_ops *gm_get(void) { return &gm_neon_ops; }

#else /* any other CPU: plain C, fused where the baseline instruction set has a fused multiply-add */

#if (defined(__riscv_flen) && __riscv_flen >= 64) || defined(__powerpc64__) || defined(__s390x__) || \
    (defined(__loongarch_frlen) && __loongarch_frlen >= 64)
#define GM_HAVE_FMA 1
#else
#define GM_HAVE_FMA 0
#endif
#define GM_FN(x) gm_c_##x
#define GM_ATTR
#define GM_V double
#define GM_VL 1
#define GM_LD(p) (*(p))
#define GM_ST(p, v) (*(p) = (v))
#define GM_SPL(x) (x)
#if GM_HAVE_FMA
#define GM_FMA(a, b, c) fma(a, b, c)
#define GM_SFMA(a, b, c) fma(a, b, c)
#else
#define GM_FMA(a, b, c) ((a) * (b) + (c))
#define GM_SFMA(a, b, c) ((a) * (b) + (c))
#endif
#define GM_NV 3
#define GM_NR 4
#define GM_FUSED GM_HAVE_FMA
#define GM_MC 48
#include "gemm_kernel.inc"

static const gm_ops *gm_get(void) { return &gm_c_ops; }

#endif

int oc_gemm_fused(void) { return gm_get()->fused; }
void oc_daxpy(oc_idx n, double al, const double *x, double *y) { gm_get()->axpy(n, al, x, y); }

double oc_dsumsq(oc_idx n, const double *x) {
  double s = 0;
  gm_get()->direct(1, 1, n, 1.0, x, 1, x, n, &s, 1);
  return s;
}
double oc_ddot(oc_idx n, const double *x, const double *y) { return gm_get()->dot(n, x, y); }
void oc_dgemv_t(oc_idx m, oc_idx n, double al, const double *A, oc_idx lda, const double *x, double *y) {
  gm_get()->gemvt(m, n, al, A, lda, x, y);
}
void oc_drots(oc_idx m, oc_idx cnt, const double *c, const double *s, double *A, oc_idx lda, int back) {
  gm_get()->rots(m, cnt, c, s, A, lda, back);
}

/* C (m x n) += al * A (m x k) * B (k x n), al = 1 or -1; leading dimensions lda, ldb, ldc. C must not overlap A or B. */
void oc_dgemm(oc_idx m, oc_idx n, oc_idx k, double al, const double *A, oc_idx lda, const double *B, oc_idx ldb,
              double *C, oc_idx ldc) {
  const gm_ops *o = gm_get();
  double work = (double)m * (double)n * (double)k, tmp[GM_MAXMRNR], *raw, *pa, *pb;
  oc_idx jc, p, ic, j, i, x, y, nc, kc, mc, kmax, na, nb;
  int split = work > 1e6 && m > 1 && n > 1; /* OpenBLAS: small products go through in one piece */
  if (m <= 0 || n <= 0 || k <= 0) return;
  if (m == 1 && n == 1 && lda == 1) { *C += al * o->dot(k, A, B); return; }
  if (m < 4 || n < 4 || k < 4 || work < 4096) {
    for (p = 0; p < k; p += kc) {
      kc = k - p;
      if (split) kc = kc >= 2 * GM_Q ? GM_Q : kc > GM_Q ? (kc + 1) / 2 : kc;
      o->direct(m, n, kc, al, A + p * lda, lda, B + p, ldb, C, ldc);
    }
    return;
  }
  kmax = split && k > GM_Q ? GM_Q : k;
  na = ((m < o->mc ? m : o->mc) + o->mr - 1) / o->mr * o->mr * kmax;
  nb = ((n < GM_NC ? n : GM_NC) + o->nr - 1) / o->nr * o->nr * kmax;
  raw = (double *)oc_malloc((size_t)(na + nb + 16) * sizeof(double));
  pa = (double *)(((uintptr_t)raw + 63) & ~(uintptr_t)63);
  pb = pa + ((na + 7) & ~(oc_idx)7);
  for (jc = 0; jc < n; jc += nc) {
    nc = n - jc < GM_NC ? n - jc : GM_NC;
    for (p = 0; p < k; p += kc) {
      kc = k - p;
      if (split) kc = kc >= 2 * GM_Q ? GM_Q : kc > GM_Q ? (kc + 1) / 2 : kc;
      o->packb(kc, nc, B + p + jc * ldb, ldb, pb);
      for (ic = 0; ic < m; ic += mc) {
        mc = m - ic < o->mc ? m - ic : o->mc;
        o->packa(mc, kc, A + ic + p * lda, lda, pa);
        for (j = 0; j < nc; j += o->nr)
          for (i = 0; i < mc; i += o->mr) {
            double *c = C + ic + i + (jc + j) * ldc;
            if (j + o->nr <= nc && i + o->mr <= mc) o->ker(kc, pa + i * kc, pb + j * kc, al, c, ldc);
            else {
              memset(tmp, 0, sizeof tmp);
              o->ker(kc, pa + i * kc, pb + j * kc, al, tmp, o->mr);
              for (y = 0; y < o->nr && j + y < nc; y++)
                for (x = 0; x < o->mr && i + x < mc; x++) c[x + y * ldc] += tmp[x + y * o->mr];
            }
          }
      }
    }
  }
  free(raw);
}
