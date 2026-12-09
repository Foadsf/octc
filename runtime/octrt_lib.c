/*
 * octrt_lib.c - numeric builtins for the octc runtime: constants, array
 * construction and shape, elementwise math, reductions/sorting/sets,
 * polynomials, interpolation, optimisation, ODEs, FFT and dense linear algebra.
 *
 * Amalgamated with the rest of the runtime into one translation unit: every
 * private helper is static and prefixed lb_.
 *
 * SPDX-License-Identifier: MIT
 */
#include "octrt.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <float.h>
#include <time.h>

#define LB_PI 3.14159265358979323846264338327950288
#define LB_E 2.71828182845904523536028747135266250

typedef struct { double re, im; } lb_cx;

/* ------------------------------------------------------------------ */
/* Small utilities                                                     */
/* ------------------------------------------------------------------ */
static double lb_na(void) {
  /* Octave's NA: a quiet NaN with a distinctive payload. */
  uint64_t b = 0x7FF840F440000000ULL;
  double d;
  memcpy(&d, &b, sizeof d);
  return d;
}

static void lb_req_num(const OV *x, const char *fn) {
  if (!oc_hasdata_cls(x->cls))
    oc_error("%s: wrong type argument '%s'", fn,
             x->cls == OC_CELL ? "cell array" : oc_class_name(x->cls));
}

static int lb_isopt(const OV *v, const char *s) {
  return v && v->cls == OC_CHAR && oc_str_ieq(v, s);
}

static double lb_scal(const OV *v, const char *fn) { return oc_to_double(v, fn); }

static double lb_im(const OV *x, oc_idx k) { return x->im ? x->im[k] : 0.0; }

/* floating result class for a numeric input */
static int lb_fcls(int cls) { return cls == OC_SINGLE ? OC_SINGLE : OC_DOUBLE; }

/* class result for arithmetic-like combination of two inputs */
static int lb_rescls(const OV *a, const OV *b) {
  if (oc_isint_cls(a->cls)) return a->cls;
  if (b && oc_isint_cls(b->cls)) return b->cls;
  if (a->cls == OC_SINGLE || (b && b->cls == OC_SINGLE)) return OC_SINGLE;
  return OC_DOUBLE;
}

static void lb_fixcls(OV *o) {
  oc_idx k, n = oc_numel(o);
  if (o->cls == OC_DOUBLE || o->cls == OC_LOGICAL || o->cls == OC_CHAR) return;
  for (k = 0; k < n; k++) {
    o->re[k] = oc_saturate(o->cls, o->re[k]);
    if (o->im) o->im[k] = oc_saturate(o->cls, o->im[k]);
  }
}

static OV *lb_dmat(oc_idx r, oc_idx c) { return oc_alloc(OC_DOUBLE, r, c); }

static OV *lb_row_from(const double *v, oc_idx n) {
  OV *o = lb_dmat(1, n);
  if (n) memcpy(o->re, v, (size_t)n * sizeof(double));
  return o;
}
static OV *lb_col_from(const double *v, oc_idx n) {
  OV *o = lb_dmat(n, 1);
  if (n) memcpy(o->re, v, (size_t)n * sizeof(double));
  return o;
}

static double *lb_dup(const double *p, oc_idx n) {
  double *q = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  if (n && p) memcpy(q, p, (size_t)n * sizeof(double));
  else if (n) memset(q, 0, (size_t)n * sizeof(double));
  return q;
}

static int lb_isint(double x) { return isfinite(x) && x == floor(x); }

/* first non-singleton dimension (1-based) */
static int lb_defdim(const OV *x) {
  oc_idx d[OC_MAXDIMS];
  int nd = oc_get_dims(x, d), k;
  for (k = 0; k < nd; k++)
    if (d[k] != 1) return k + 1;
  return 1;
}

static int lb_getdim(const OV *v, const char *fn) {
  double d;
  if (!oc_hasdata_cls(v->cls) || oc_numel(v) != 1) oc_error("%s: DIM must be a valid dimension", fn);
  d = v->re[0];
  if (!(d >= 1) || d != floor(d)) oc_error("%s: DIM must be a valid dimension", fn);
  return (int)d;
}

/* index vector helper: 1xn double with given 1-based values */
static OV *lb_ivec(oc_idx n) { return lb_dmat(1, n); }

/* x(ri, ci); consumes ri and ci */
static OV *lb_take(OV *x, OV *ri, OV *ci) {
  OV *a[2];
  OV *r;
  a[0] = ri;
  a[1] = ci;
  r = oc_index(x, 2, a);
  oc_unref(ri);
  oc_unref(ci);
  return r;
}

static char *lb_cstr(const OV *v) { return oc_to_cstr(v); }

/* ------------------------------------------------------------------ */
/* Complex scalar arithmetic                                           */
/* ------------------------------------------------------------------ */
static lb_cx lb_c(double re, double im) { lb_cx z; z.re = re; z.im = im; return z; }
static lb_cx lb_cadd(lb_cx a, lb_cx b) { return lb_c(a.re + b.re, a.im + b.im); }
static lb_cx lb_csub(lb_cx a, lb_cx b) { return lb_c(a.re - b.re, a.im - b.im); }
static lb_cx lb_cmul(lb_cx a, lb_cx b) { return lb_c(a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re); }
static lb_cx lb_cdiv(lb_cx a, lb_cx b) {
  double r, d;
  if (fabs(b.re) >= fabs(b.im)) {
    if (b.re == 0 && b.im == 0) return lb_c(a.re / 0.0, a.im == 0 ? (a.re == 0 ? NAN : 0) : a.im / 0.0);
    r = b.im / b.re; d = b.re + r * b.im;
    return lb_c((a.re + r * a.im) / d, (a.im - r * a.re) / d);
  }
  r = b.re / b.im; d = b.im + r * b.re;
  return lb_c((r * a.re + a.im) / d, (r * a.im - a.re) / d);
}
static double lb_cabs(lb_cx a) { return hypot(a.re, a.im); }
static lb_cx lb_cexp(lb_cx z) { double e = exp(z.re); if (z.im == 0) return lb_c(e, 0); return lb_c(e * cos(z.im), e * sin(z.im)); }
static lb_cx lb_clog(lb_cx z) { return lb_c(log(lb_cabs(z)), atan2(z.im, z.re)); }
static lb_cx lb_csqrt(lb_cx z) {
  double t;
  if (z.re == 0 && z.im == 0) return lb_c(0, z.im);
  t = sqrt((fabs(z.re) + lb_cabs(z)) / 2);
  if (z.re >= 0) return lb_c(t, z.im / (2 * t));
  return lb_c(fabs(z.im) / (2 * t), z.im < 0 || (z.im == 0 && signbit(z.im)) ? -t : t);
}
static lb_cx lb_csin(lb_cx z) { return lb_c(sin(z.re) * cosh(z.im), cos(z.re) * sinh(z.im)); }
static lb_cx lb_ccos(lb_cx z) { return lb_c(cos(z.re) * cosh(z.im), -sin(z.re) * sinh(z.im)); }
static lb_cx lb_ctan(lb_cx z) { return lb_cdiv(lb_csin(z), lb_ccos(z)); }
static lb_cx lb_csinh(lb_cx z) { return lb_c(sinh(z.re) * cos(z.im), cosh(z.re) * sin(z.im)); }
static lb_cx lb_ccosh(lb_cx z) { return lb_c(cosh(z.re) * cos(z.im), sinh(z.re) * sin(z.im)); }
static lb_cx lb_ctanh(lb_cx z) { return lb_cdiv(lb_csinh(z), lb_ccosh(z)); }
static lb_cx lb_casin(lb_cx z) {
  /* -i * log(i z + sqrt(1 - z^2)) */
  lb_cx iz = lb_c(-z.im, z.re), w;
  if (z.im == 0 && fabs(z.re) > 1) {
    double l = log(fabs(z.re) + sqrt(z.re * z.re - 1));
    return z.re > 0 ? lb_c(LB_PI / 2, -l) : lb_c(-LB_PI / 2, l);
  }
  w = lb_cadd(iz, lb_csqrt(lb_csub(lb_c(1, 0), lb_cmul(z, z))));
  w = lb_clog(w);
  return lb_c(w.im, -w.re);
}
static lb_cx lb_cacos(lb_cx z) { lb_cx a = lb_casin(z); return lb_c(LB_PI / 2 - a.re, -a.im); }
static lb_cx lb_catan(lb_cx z) {
  /* (i/2) * log((i + z)/(i - z)) */
  lb_cx w = lb_clog(lb_cdiv(lb_c(z.re, 1 + z.im), lb_c(-z.re, 1 - z.im)));
  return lb_c(-w.im / 2, w.re / 2);
}
static lb_cx lb_casinh(lb_cx z) { return lb_clog(lb_cadd(z, lb_csqrt(lb_cadd(lb_cmul(z, z), lb_c(1, 0))))); }
static lb_cx lb_cacosh(lb_cx z) {
  if (z.im == 0 && fabs(z.re) <= 1) return lb_c(0, -acos(z.re));
  if (z.im == 0 && z.re < -1) return lb_c(log(-z.re + sqrt(z.re * z.re - 1)), LB_PI);
  return lb_clog(lb_cadd(z, lb_cmul(lb_csqrt(lb_cadd(z, lb_c(1, 0))), lb_csqrt(lb_csub(z, lb_c(1, 0))))));
}
static lb_cx lb_catanh(lb_cx z) {
  if (z.im == 0 && fabs(z.re) > 1)
    return lb_c(0.5 * log(fabs((1 + z.re) / (1 - z.re))), z.re > 0 ? LB_PI / 2 : -LB_PI / 2);
  {
    lb_cx w = lb_clog(lb_cdiv(lb_c(1 + z.re, z.im), lb_c(1 - z.re, -z.im)));
    return lb_c(w.re / 2, w.im / 2);
  }
}

/* ------------------------------------------------------------------ */
/* Random numbers, stream-compatible with GNU Octave                   */
/*  'state'/'twister' (default): MT19937 with one saved state per      */
/*    distribution, randu53/randu24 uniforms, 256-level ziggurat       */
/*    normals and exponentials (liboctave/numeric/randmtzig.cc).       */
/*  'seed': the legacy RANLIB L'Ecuyer generators, one per             */
/*    distribution, evaluated in single precision like the Fortran.    */
/* ------------------------------------------------------------------ */
#define LB_MTN 624
#define LB_MTM 397
enum { LB_DUNIF = 1, LB_DNORM = 2, LB_DEXP = 3, LB_DPOIS = 4, LB_DGAM = 5, LB_NDIST = 6 };
typedef struct {
  uint32_t st[LB_MTN];
  int left, nxt, init;
} lb_mt;
static lb_mt lb_mts[LB_NDIST];
static int lb_dist = LB_DUNIF; /* distribution whose stream is drawn from */
static int lb_old_gen = 0;     /* Octave's m_use_old_generators */
static int32_t lb_cg1[LB_NDIST], lb_cg2[LB_NDIST];
static int lb_rl_ready = 0;

static void lb_mt_init1(lb_mt *m, uint32_t s) {
  int j;
  m->st[0] = s;
  for (j = 1; j < LB_MTN; j++) m->st[j] = 1812433253u * (m->st[j - 1] ^ (m->st[j - 1] >> 30)) + (uint32_t)j;
  m->left = 1;
  m->nxt = 0;
  m->init = 1;
}
static void lb_mt_init_arr(lb_mt *m, const uint32_t *key, int len) {
  int i = 1, j = 0, k;
  lb_mt_init1(m, 19650218u);
  for (k = (LB_MTN > len ? LB_MTN : len); k; k--) {
    m->st[i] = (m->st[i] ^ ((m->st[i - 1] ^ (m->st[i - 1] >> 30)) * 1664525u)) + key[j] + (uint32_t)j;
    i++;
    j++;
    if (i >= LB_MTN) { m->st[0] = m->st[LB_MTN - 1]; i = 1; }
    if (j >= len) j = 0;
  }
  for (k = LB_MTN - 1; k; k--) {
    m->st[i] = (m->st[i] ^ ((m->st[i - 1] ^ (m->st[i - 1] >> 30)) * 1566083941u)) - (uint32_t)i;
    i++;
    if (i >= LB_MTN) { m->st[0] = m->st[LB_MTN - 1]; i = 1; }
  }
  m->st[0] = 0x80000000u;
  m->left = 1;
  m->nxt = 0;
  m->init = 1;
}
/* fresh entropy, as Octave does at startup and for rand("state","reset") */
static void lb_mt_entropy(lb_mt *m) {
  static uint32_t ctr = 0;
  uint32_t e[6];
  e[0] = (uint32_t)time(NULL);
  e[1] = (uint32_t)clock();
  e[2] = (uint32_t)(uintptr_t)m;
  e[3] = (uint32_t)((uintptr_t)&ctr >> 12);
  e[4] = ++ctr;
  e[5] = (uint32_t)(oc_now() * 1e6);
  lb_mt_init_arr(m, e, 6);
}
static void lb_mt_next_state(lb_mt *m) {
  uint32_t *p = m->st;
  int j;
#define LB_MIX(u, v) (((u) & 0x80000000u) | ((v) & 0x7fffffffu))
#define LB_TWIST(u, v) ((LB_MIX(u, v) >> 1) ^ (((v) & 1u) ? 0x9908b0dfu : 0u))
  m->left = LB_MTN;
  m->nxt = 0;
  for (j = LB_MTN - LB_MTM + 1; --j; p++) *p = p[LB_MTM] ^ LB_TWIST(p[0], p[1]);
  for (j = LB_MTM; --j; p++) *p = p[LB_MTM - LB_MTN] ^ LB_TWIST(p[0], p[1]);
  *p = p[LB_MTM - LB_MTN] ^ LB_TWIST(p[0], m->st[0]);
#undef LB_MIX
#undef LB_TWIST
}
static uint32_t lb_randi32(void) {
  lb_mt *m = &lb_mts[lb_dist];
  uint32_t y;
  if (!m->init) lb_mt_entropy(m);
  if (--m->left == 0) lb_mt_next_state(m);
  y = m->st[m->nxt++];
  y ^= (y >> 11);
  y ^= (y << 7) & 0x9d2c5680u;
  y ^= (y << 15) & 0xefc60000u;
  return y ^ (y >> 18);
}
static uint64_t lb_randi53(void) {
  uint32_t lo = lb_randi32(), hi = lb_randi32() & 0x1FFFFFu;
  return ((uint64_t)hi << 32) | lo;
}
static uint64_t lb_randi54(void) {
  uint32_t lo = lb_randi32(), hi = lb_randi32() & 0x3FFFFFu;
  return ((uint64_t)hi << 32) | lo;
}
static float lb_randu24(void) {
  uint32_t i;
  do i = lb_randi32() & 0xFFFFFFu; while (i == 0);
  return (float)i * (1.0f / 16777216.0f);
}
static double lb_randu53(void) {
  int32_t a, b;
  do {
    a = (int32_t)(lb_randi32() >> 5);
    b = (int32_t)(lb_randi32() >> 6);
  } while (a == 0 && b == 0);
  return (a * 67108864.0 + b) * (1.0 / 9007199254740992.0);
}

/* ziggurat tables (randmtzig.cc create_ziggurat_tables / _float_tables) */
#define LB_ZNOR_R 3.6541528853610088
#define LB_ZNOR_INV_R 0.27366123732975828
#define LB_NOR_AREA 0.00492867323399
#define LB_ZEXP_R 7.69711747013104972
#define LB_EXP_AREA 0.0039496598225815571993
static uint64_t lb_ki[256], lb_ke[256];
static double lb_wi[256], lb_fi[256], lb_we[256], lb_fe[256];
static uint32_t lb_fki[256], lb_fke[256];
static float lb_fwi[256], lb_ffi[256], lb_fwe[256], lb_ffe[256];
static int lb_zig_ready = 0, lb_zigf_ready = 0;
static void lb_zig_tables(void) {
  int i;
  double x, x1;
  const double NM = 9007199254740992.0, EM = 9007199254740992.0;
  x1 = LB_ZNOR_R;
  lb_wi[255] = x1 / NM;
  lb_fi[255] = exp(-0.5 * x1 * x1);
  lb_ki[0] = (uint64_t)(x1 * lb_fi[255] / LB_NOR_AREA * NM);
  lb_wi[0] = LB_NOR_AREA / lb_fi[255] / NM;
  lb_fi[0] = 1.;
  for (i = 254; i > 0; i--) {
    x = sqrt(-2. * log(LB_NOR_AREA / x1 + lb_fi[i + 1]));
    lb_ki[i + 1] = (uint64_t)(x / x1 * NM);
    lb_wi[i] = x / NM;
    lb_fi[i] = exp(-0.5 * x * x);
    x1 = x;
  }
  lb_ki[1] = 0;
  x1 = LB_ZEXP_R;
  lb_we[255] = x1 / EM;
  lb_fe[255] = exp(-x1);
  lb_ke[0] = (uint64_t)(x1 * lb_fe[255] / LB_EXP_AREA * EM);
  lb_we[0] = LB_EXP_AREA / lb_fe[255] / EM;
  lb_fe[0] = 1.;
  for (i = 254; i > 0; i--) {
    x = -log(LB_EXP_AREA / x1 + lb_fe[i + 1]);
    lb_ke[i + 1] = (uint64_t)(x / x1 * EM);
    lb_we[i] = x / EM;
    lb_fe[i] = exp(-x);
    x1 = x;
  }
  lb_ke[1] = 0;
  lb_zig_ready = 1;
}
static void lb_zig_ftables(void) {
  int i;
  float x, x1;
  const double NM = 2147483648.0, EM = 4294967296.0;
  x1 = (float)LB_ZNOR_R;
  lb_fwi[255] = (float)(x1 / NM);
  lb_ffi[255] = (float)exp(-0.5 * x1 * x1);
  lb_fki[0] = (uint32_t)(x1 * lb_ffi[255] / LB_NOR_AREA * NM);
  lb_fwi[0] = (float)(LB_NOR_AREA / lb_ffi[255] / NM);
  lb_ffi[0] = 1.f;
  for (i = 254; i > 0; i--) {
    x = (float)sqrt(-2. * log(LB_NOR_AREA / x1 + lb_ffi[i + 1]));
    lb_fki[i + 1] = (uint32_t)(x / x1 * NM);
    lb_fwi[i] = (float)(x / NM);
    lb_ffi[i] = (float)exp(-0.5 * x * x);
    x1 = x;
  }
  lb_fki[1] = 0;
  x1 = (float)LB_ZEXP_R;
  lb_fwe[255] = (float)(x1 / EM);
  lb_ffe[255] = (float)exp(-x1);
  lb_fke[0] = (uint32_t)(x1 * lb_ffe[255] / LB_EXP_AREA * EM);
  lb_fwe[0] = (float)(LB_EXP_AREA / lb_ffe[255] / EM);
  lb_ffe[0] = 1.f;
  for (i = 254; i > 0; i--) {
    x = (float)(-log(LB_EXP_AREA / x1 + lb_ffe[i + 1]));
    lb_fke[i + 1] = (uint32_t)(x / x1 * EM);
    lb_fwe[i] = (float)(x / EM);
    lb_ffe[i] = (float)exp(-x);
    x1 = x;
  }
  lb_fke[1] = 0;
  lb_zigf_ready = 1;
}
static double lb_mt_normal(void) {
  if (!lb_zig_ready) lb_zig_tables();
  for (;;) {
    const uint64_t r = lb_randi54();
    const int64_t rabs = (int64_t)(r >> 1);
    const int idx = (int)(rabs & 0xFF);
    const double x = (double)((r & 1) ? -rabs : rabs) * lb_wi[idx];
    if (rabs < (int64_t)lb_ki[idx]) return x;
    if (idx == 0) {
      double xx, yy;
      do {
        xx = -LB_ZNOR_INV_R * log(lb_randu53());
        yy = -log(lb_randu53());
      } while (yy + yy <= xx * xx);
      return (rabs & 0x100) ? -LB_ZNOR_R - xx : LB_ZNOR_R + xx;
    }
    if ((lb_fi[idx - 1] - lb_fi[idx]) * lb_randu53() + lb_fi[idx] < exp(-0.5 * x * x)) return x;
  }
}
static float lb_mt_normalf(void) {
  if (!lb_zigf_ready) lb_zig_ftables();
  for (;;) {
    const uint32_t r = lb_randi32();
    const uint32_t rabs = r & 0x7fffffffu;
    const int idx = (int)(r & 0xFF);
    const float x = (float)(int32_t)r * lb_fwi[idx];
    if (rabs < lb_fki[idx]) return x;
    if (idx == 0) {
      float xx, yy;
      do {
        xx = (float)(-LB_ZNOR_INV_R * logf(lb_randu24()));
        yy = -logf(lb_randu24());
      } while (yy + yy <= xx * xx);
      return (float)((rabs & 0x100) ? -LB_ZNOR_R - xx : LB_ZNOR_R + xx);
    }
    if ((lb_ffi[idx - 1] - lb_ffi[idx]) * lb_randu24() + lb_ffi[idx] < exp(-0.5 * x * x)) return x;
  }
}
static double lb_mt_expo(void) {
  if (!lb_zig_ready) lb_zig_tables();
  for (;;) {
    const uint64_t ri = lb_randi53();
    const int idx = (int)(ri & 0xFF);
    const double x = (double)ri * lb_we[idx];
    if (ri < lb_ke[idx]) return x;
    if (idx == 0) return LB_ZEXP_R - log(lb_randu53());
    if ((lb_fe[idx - 1] - lb_fe[idx]) * lb_randu53() + lb_fe[idx] < exp(-x)) return x;
  }
}
static float lb_mt_expof(void) {
  if (!lb_zigf_ready) lb_zig_ftables();
  for (;;) {
    const uint32_t ri = lb_randi32();
    const int idx = (int)(ri & 0xFF);
    const float x = (float)ri * lb_fwe[idx];
    if (ri < lb_fke[idx]) return x;
    if (idx == 0) return (float)(LB_ZEXP_R - logf(lb_randu24()));
    if ((lb_ffe[idx - 1] - lb_ffe[idx]) * lb_randu24() + lb_ffe[idx] < exp(-x)) return x;
  }
}

/* --- legacy RANLIB ('seed') --- */
static int32_t lb_fit_range(int32_t i, int32_t lo, int32_t hi) {
  if (i < 0 && i != INT32_MIN) i = -i;
  if (i < lo) i = lo;
  else if (i > hi) i = i % hi;
  return i;
}
static void lb_rl_timeinit(void) {
  /* Octave seeds RANLIB from the clock at startup (initialize_randlib_generators) */
  time_t t = time(NULL);
  struct tm *tm = localtime(&t);
  int h = (tm ? tm->tm_hour : 0) + 1, mi = (tm ? tm->tm_min : 0) + 1, s = (tm ? tm->tm_sec : 0) + 1;
  int32_t s0 = lb_fit_range((int32_t)((tm ? tm->tm_mday : 1) * h * mi * s), 1, 2147483563);
  int32_t s1 = lb_fit_range((int32_t)(h * mi * s), 1, 2147483399);
  int g;
  for (g = 0; g < LB_NDIST; g++) {
    /* distinct streams per generator; exact RANLIB setall spacing is not needed for a clock seed */
    lb_cg1[g] = lb_fit_range(s0 + 7919 * g, 1, 2147483563);
    lb_cg2[g] = lb_fit_range(s1 + 104729 * g, 1, 2147483399);
  }
  lb_rl_ready = 1;
}
static int32_t lb_ignlgi(void) {
  int g = lb_dist;
  int32_t s1, s2, k, z;
  if (!lb_rl_ready) lb_rl_timeinit();
  s1 = lb_cg1[g];
  s2 = lb_cg2[g];
  k = s1 / 53668;
  s1 = 40014 * (s1 - k * 53668) - k * 12211;
  if (s1 < 0) s1 += 2147483563;
  k = s2 / 52774;
  s2 = 40692 * (s2 - k * 52774) - k * 3791;
  if (s2 < 0) s2 += 2147483399;
  lb_cg1[g] = s1;
  lb_cg2[g] = s2;
  z = s1 - s2;
  if (z < 1) z += 2147483563 - 1;
  return z;
}
static float lb_ranf(void) {
  float f = (float)lb_ignlgi();
  return f * 4.656613057E-10f;
}
static float lb_snorm(void) {
  static const float a[33] = {0, 0.0f, .3917609E-1f, .7841241E-1f, .1177699f, .1573107f, .1970991f, .2372021f,
                              .2776904f, .3186394f, .3601299f, .4022501f, .4450965f, .4887764f, .5334097f,
                              .5791322f, .6260990f, .6744898f, .7245144f, .7764218f, .8305109f, .8871466f,
                              .9467818f, 1.009990f, 1.077516f, 1.150349f, 1.229859f, 1.318011f, 1.417797f,
                              1.534121f, 1.675940f, 1.862732f, 2.153875f};
  static const float d[32] = {0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, .2636843f, .2425085f, .2255674f, .2116342f, .1999243f,
                              .1899108f, .1812252f, .1736014f, .1668419f, .1607967f, .1553497f, .1504094f,
                              .1459026f, .1417700f, .1379632f, .1344418f, .1311722f, .1281260f, .1252791f,
                              .1226109f, .1201036f, .1177417f, .1155119f, .1134023f, .1114027f, .1095039f};
  static const float t[32] = {0, .7673828E-3f, .2306870E-2f, .3860618E-2f, .5438454E-2f, .7050699E-2f,
                              .8708396E-2f, .1042357E-1f, .1220953E-1f, .1408125E-1f, .1605579E-1f,
                              .1815290E-1f, .2039573E-1f, .2281177E-1f, .2543407E-1f, .2830296E-1f,
                              .3146822E-1f, .3499233E-1f, .3895483E-1f, .4345878E-1f, .4864035E-1f,
                              .5468334E-1f, .6184222E-1f, .7047983E-1f, .8113195E-1f, .9462444E-1f,
                              .1123001f, .1364980f, .1716886f, .2276241f, .3304980f, .5847031f};
  static const float h[32] = {0, .3920617E-1f, .3932705E-1f, .3950999E-1f, .3975703E-1f, .4007093E-1f,
                              .4045533E-1f, .4091481E-1f, .4145507E-1f, .4208311E-1f, .4280748E-1f,
                              .4363863E-1f, .4458932E-1f, .4567523E-1f, .4691571E-1f, .4833487E-1f,
                              .4996298E-1f, .5183859E-1f, .5401138E-1f, .5654656E-1f, .5953130E-1f,
                              .6308489E-1f, .6737503E-1f, .7264544E-1f, .7926471E-1f, .8781922E-1f,
                              .9930398E-1f, .1155599f, .1404344f, .1836142f, .2790016f, .7010474f};
  float aa, s, tt, u, ustar, w, y;
  int i;
  u = lb_ranf();
  s = 0.0f;
  if (u > 0.5f) s = 1.0f;
  u = u + u - s;
  u = 32.0f * u;
  i = (int)u;
  if (i == 32) i = 31;
  if (i == 0) goto L100;
  ustar = u - (float)i;
  aa = a[i];
L40:
  if (ustar <= t[i]) goto L60;
  w = (ustar - t[i]) * h[i];
L50:
  y = aa + w;
  return s == 1.0f ? -y : y;
L60:
  u = lb_ranf();
  w = u * (a[i + 1] - aa);
  tt = (0.5f * w + aa) * w;
  goto L80;
L70:
  tt = u;
  ustar = lb_ranf();
L80:
  if (ustar > tt) goto L50;
  u = lb_ranf();
  if (ustar >= u) goto L70;
  ustar = lb_ranf();
  goto L40;
L100:
  i = 6;
  aa = a[32];
  goto L120;
L110:
  aa = aa + d[i];
  i = i + 1;
L120:
  u = u + u;
  if (u < 1.0f) goto L110;
  u = u - 1.0f;
L140:
  w = u * d[i];
  tt = (0.5f * w + aa) * w;
  goto L160;
L150:
  tt = u;
L160:
  ustar = lb_ranf();
  if (ustar > tt) goto L50;
  u = lb_ranf();
  if (ustar >= u) goto L150;
  u = lb_ranf();
  goto L140;
}
static float lb_sexpo(void) {
  static const float q[9] = {0, .6931472f, .9333737f, .9888778f, .9984959f, .9998293f, .9999833f, .9999986f,
                             .9999999f};
  float a = 0.0f, u, umin, ustar;
  int i;
  u = lb_ranf();
  goto L30;
L20:
  a = a + q[1];
L30:
  u = u + u;
  if (u < 1.0f) goto L20;
  u = u - 1.0f;
  if (u > q[1]) goto L60;
  return a + u;
L60:
  i = 1;
  ustar = lb_ranf();
  umin = ustar;
L70:
  ustar = lb_ranf();
  if (ustar < umin) umin = ustar;
  i = i + 1;
  if (u > q[i]) goto L70;
  return a + umin * q[1];
}

/* draws from the current distribution's stream (Octave rand::fill) */
static double lb_unif(void) { return lb_old_gen ? (double)lb_ranf() : lb_randu53(); }
static double lb_draw(int dist, int single) {
  int save = lb_dist;
  double v;
  lb_dist = dist;
  if (lb_old_gen) {
    float f = dist == LB_DNORM ? lb_snorm() : dist == LB_DEXP ? lb_sexpo() : lb_ranf();
    v = (double)f;
  } else if (single) {
    v = (double)(dist == LB_DNORM ? lb_mt_normalf() : dist == LB_DEXP ? lb_mt_expof() : lb_randu24());
  } else {
    v = dist == LB_DNORM ? lb_mt_normal() : dist == LB_DEXP ? lb_mt_expo() : lb_randu53();
  }
  lb_dist = save;
  return v;
}
static double lb_normal(void) { return lb_draw(LB_DNORM, 0); }

/* ------------------------------------------------------------------ */
/* Constants                                                           */
/* ------------------------------------------------------------------ */
/* Strip a trailing ("like", x) pair; returns class override or -1. */
static int lb_strip_like(int *nin, OV **in) {
  if (*nin >= 2 && lb_isopt(in[*nin - 2], "like")) {
    int c = in[*nin - 1]->cls;
    *nin -= 2;
    if (!oc_hasdata_cls(c)) oc_error("invalid class for \"like\"");
    return c;
  }
  return -1;
}

static OV *lb_fill(const char *fn, int nin, OV **in, double val, int defcls) {
  oc_idx d[OC_MAXDIMS] = {1, 1}, k, n;
  int cls = defcls, like = lb_strip_like(&nin, in), nd = 2;
  OV *o;
  if (nin > 0) cls = oc_parse_dims_nd(fn, nin, in, &nd, d, defcls);
  if (like >= 0) cls = like;
  if (cls == OC_LOGICAL && val != 0 && val != 1) cls = OC_DOUBLE;
  o = oc_alloc_nd((oc_class)cls, nd, d);
  n = oc_numel(o);
  val = oc_saturate(cls, val);
  if (val != 0)
    for (k = 0; k < n; k++) o->re[k] = val;
  return o;
}

OCB(pi) { OC_BI_PROLOGUE; out[0] = lb_fill("pi", nin, in, LB_PI, OC_DOUBLE); }
OCB(e) { OC_BI_PROLOGUE; out[0] = lb_fill("e", nin, in, LB_E, OC_DOUBLE); }
OCB(Inf) { OC_BI_PROLOGUE; out[0] = lb_fill("Inf", nin, in, INFINITY, OC_DOUBLE); }
OCB(inf) { OC_BI_PROLOGUE; out[0] = lb_fill("inf", nin, in, INFINITY, OC_DOUBLE); }
OCB(NaN) { OC_BI_PROLOGUE; out[0] = lb_fill("NaN", nin, in, NAN, OC_DOUBLE); }
OCB(nan) { OC_BI_PROLOGUE; out[0] = lb_fill("nan", nin, in, NAN, OC_DOUBLE); }
OCB(NA) { OC_BI_PROLOGUE; out[0] = lb_fill("NA", nin, in, lb_na(), OC_DOUBLE); }
OCB(realmax) { OC_BI_PROLOGUE; out[0] = (nin == 1 && lb_isopt(in[0], "single")) ? oc_typed_scalar(OC_SINGLE, FLT_MAX) : lb_fill("realmax", nin, in, DBL_MAX, OC_DOUBLE); }
OCB(realmin) { OC_BI_PROLOGUE; out[0] = (nin == 1 && lb_isopt(in[0], "single")) ? oc_typed_scalar(OC_SINGLE, FLT_MIN) : lb_fill("realmin", nin, in, DBL_MIN, OC_DOUBLE); }
OCB(flintmax) {
  OC_BI_PROLOGUE;
  if (nin == 1 && (lb_isopt(in[0], "single") || in[0]->cls == OC_SINGLE)) out[0] = oc_typed_scalar(OC_SINGLE, 16777216.0);
  else out[0] = oc_scalar(9007199254740992.0);
}

static double lb_spacing(double x, int single) {
  int e;
  x = fabs(x);
  if (!isfinite(x)) return NAN;
  if (single) {
    if (x < FLT_MIN) return ldexp(1.0, -149);
    frexp(x, &e);
    return ldexp(1.0, e - 24);
  }
  if (x < DBL_MIN) return ldexp(1.0, -1074);
  frexp(x, &e);
  return ldexp(1.0, e - 53);
}

OCB(eps) {
  OC_BI_PROLOGUE;
  if (nin == 1 && in[0]->cls == OC_CHAR) {
    if (lb_isopt(in[0], "single")) out[0] = oc_typed_scalar(OC_SINGLE, FLT_EPSILON);
    else if (lb_isopt(in[0], "double")) out[0] = oc_scalar(DBL_EPSILON);
    else oc_error("eps: invalid class name");
    return;
  }
  if (nin == 1 && oc_hasdata_cls(in[0]->cls)) {
    OV *x = in[0], *o;
    oc_idx k, n = oc_numel(x);
    int single = x->cls == OC_SINGLE;
    if (!oc_isfloat_cls(x->cls)) oc_error("eps: X must be of a floating point type");
    o = oc_alloc(single ? OC_SINGLE : OC_DOUBLE, x->r, x->c); oc_copy_dims(o, x);
    for (k = 0; k < n; k++) o->re[k] = lb_spacing(x->im ? hypot(x->re[k], x->im[k]) : x->re[k], single);
    out[0] = o;
    return;
  }
  out[0] = lb_fill("eps", nin, in, DBL_EPSILON, OC_DOUBLE);
}

static int lb_intcls_arg(int nin, OV **in, const char *fn) {
  int cls = OC_INT32;
  if (nin >= 1) {
    if (in[0]->cls == OC_CHAR) {
      char *s = lb_cstr(in[0]);
      cls = oc_class_from_name(s);
      free(s);
    } else {
      cls = in[0]->cls;
    }
    if (!oc_isint_cls(cls)) oc_error("%s: invalid class name '%s'", fn, cls >= 0 ? oc_class_name(cls) : "?");
  }
  return cls;
}
OCB(intmax) { int c; OC_BI_PROLOGUE; c = lb_intcls_arg(nin, in, "intmax"); out[0] = oc_typed_scalar((oc_class)c, oc_intmax(c)); }
OCB(intmin) { int c; OC_BI_PROLOGUE; c = lb_intcls_arg(nin, in, "intmin"); out[0] = oc_typed_scalar((oc_class)c, oc_intmin(c)); }

OCB(true) { OC_BI_PROLOGUE; out[0] = lb_fill("true", nin, in, 1, OC_LOGICAL); if (out[0]->cls != OC_LOGICAL) { OV *t = oc_convert(out[0], OC_LOGICAL); oc_unref(out[0]); out[0] = t; } }
OCB(false) { OC_BI_PROLOGUE; out[0] = lb_fill("false", nin, in, 0, OC_LOGICAL); if (out[0]->cls != OC_LOGICAL) { OV *t = oc_convert(out[0], OC_LOGICAL); oc_unref(out[0]); out[0] = t; } }

static OV *lb_imagunit(const char *fn, int nin, OV **in) {
  OV *o;
  oc_idx k, n;
  if (nin == 0) return oc_complex(0, 1);
  o = lb_fill(fn, nin, in, 0, OC_DOUBLE);
  oc_make_complex(o);
  n = oc_numel(o);
  for (k = 0; k < n; k++) o->im[k] = 1;
  return o;
}
OCB(i) { OC_BI_PROLOGUE; out[0] = lb_imagunit("i", nin, in); }
OCB(j) { OC_BI_PROLOGUE; out[0] = lb_imagunit("j", nin, in); }
OCB(I) { OC_BI_PROLOGUE; out[0] = lb_imagunit("I", nin, in); }
OCB(J) { OC_BI_PROLOGUE; out[0] = lb_imagunit("J", nin, in); }

OCB(OCTAVE_VERSION) { OC_BI_PROLOGUE; out[0] = oc_str("11.3.0"); }
OCB(version) { OC_BI_PROLOGUE; out[0] = oc_str("11.3.0"); }

#if defined(_WIN32)
#if defined(_M_ARM64) || defined(__aarch64__)
#define LB_TRIPLE "aarch64-w64-mingw32"
#else
#define LB_TRIPLE "x86_64-w64-mingw32"
#endif
#elif defined(__APPLE__)
#if defined(__aarch64__) || defined(__arm64__)
#define LB_TRIPLE "aarch64-apple-darwin"
#else
#define LB_TRIPLE "x86_64-apple-darwin"
#endif
#elif defined(__aarch64__)
#define LB_TRIPLE "aarch64-unknown-linux-gnu"
#elif defined(__riscv)
#define LB_TRIPLE "riscv64-unknown-linux-gnu"
#elif defined(__arm__)
#define LB_TRIPLE "arm-unknown-linux-gnueabihf"
#elif defined(__i386__) || defined(_M_IX86)
#define LB_TRIPLE "i686-pc-linux-gnu"
#elif defined(__wasm__)
#define LB_TRIPLE "wasm32-unknown-wasi"
#else
#define LB_TRIPLE "x86_64-pc-linux-gnu"
#endif

OCB(computer) {
  OC_BI_PROLOGUE;
  if (nout == 0 && nin == 0) {
    FILE *f = oc_fid_file(1);
    fputs(LB_TRIPLE "\n", f ? f : stdout);
    return;
  }
  out[0] = oc_str(LB_TRIPLE);
  if (nout > 1) out[1] = oc_scalar(9.2233720368547758e18);
  if (nout > 2) out[2] = oc_str("L");
}
OCB(ispc) {
  OC_BI_PROLOGUE;
#if defined(_WIN32)
  out[0] = oc_logical(1);
#else
  out[0] = oc_logical(0);
#endif
}
OCB(isunix) {
  OC_BI_PROLOGUE;
#if defined(_WIN32)
  out[0] = oc_logical(0);
#else
  out[0] = oc_logical(1);
#endif
}
OCB(ismac) {
  OC_BI_PROLOGUE;
#if defined(__APPLE__)
  out[0] = oc_logical(1);
#else
  out[0] = oc_logical(0);
#endif
}

/* ------------------------------------------------------------------ */
/* Construction                                                        */
/* ------------------------------------------------------------------ */
OCB(zeros) { OC_BI_PROLOGUE; out[0] = lb_fill("zeros", nin, in, 0, OC_DOUBLE); }
OCB(ones) { OC_BI_PROLOGUE; out[0] = lb_fill("ones", nin, in, 1, OC_DOUBLE); }

OCB(eye) {
  oc_idx r = 1, c = 1, k, n;
  int cls = OC_DOUBLE;
  OV *o;
  OC_BI_PROLOGUE;
  if (nin > 0) cls = oc_parse_dims("eye", nin, in, &r, &c, OC_DOUBLE);
  o = oc_alloc((oc_class)cls, r, c);
  n = r < c ? r : c;
  for (k = 0; k < n; k++) o->re[k + k * r] = 1;
  if (r * c > 1) o->magic = 3; /* displayed as "Diagonal Matrix" like Octave */
  out[0] = o;
}

/* Octave's conversion of a state vector element to uint32 (octave_int) */
static uint32_t lb_d2u32(double d) {
  if (d != d || isinf(d) || d <= 0) return 0;
  if (d >= 4294967295.0) return 4294967295u;
  return (uint32_t)floor(d + 0.5);
}
/* rand family control forms: 'seed'/'state'/'twister' query/set/reset; returns 1 if handled */
static int lb_rand_state(int dist, int nin, OV **in, OV **out) {
  int isseed;
  if (nin >= 1 && in[nin - 1]->cls == OC_CHAR && (lb_isopt(in[nin - 1], "double") || lb_isopt(in[nin - 1], "single")) &&
      nin >= 2 && in[0]->cls == OC_CHAR)
    nin--;
  if (nin < 1 || in[0]->cls != OC_CHAR) return 0;
  if (!(lb_isopt(in[0], "seed") || lb_isopt(in[0], "state") || lb_isopt(in[0], "twister"))) return 0;
  isseed = lb_isopt(in[0], "seed");
  if (nin == 1) {
    if (isseed) {
      union { double d; int32_t i[2]; } u;
      if (!lb_rl_ready) lb_rl_timeinit();
      u.i[0] = lb_cg1[dist];
      u.i[1] = lb_cg2[dist];
      out[0] = oc_scalar(u.d);
    } else {
      lb_mt *m = &lb_mts[dist];
      OV *o;
      int k;
      if (!m->init) lb_mt_entropy(m);
      o = oc_alloc(OC_UINT32, LB_MTN + 1, 1);
      for (k = 0; k < LB_MTN; k++) o->re[k] = (double)m->st[k];
      o->re[LB_MTN] = (double)m->left;
      out[0] = o;
    }
    return 1;
  }
  if (nin > 2) oc_error("Invalid call to rand");
  if (isseed) {
    lb_old_gen = 1;
    if (in[1]->cls == OC_CHAR && lb_isopt(in[1], "reset")) {
      lb_rl_timeinit();
    } else {
      union { double d; int32_t i[2]; } u;
      if (oc_numel(in[1]) != 1 || in[1]->im) oc_error("%s: seed must be a real scalar", dist == LB_DNORM ? "randn" : dist == LB_DEXP ? "rande" : "rand");
      if (!lb_rl_ready) lb_rl_timeinit();
      u.d = in[1]->re[0];
      lb_cg1[dist] = lb_fit_range(u.i[0], 1, 2147483563);
      lb_cg2[dist] = lb_fit_range(u.i[1], 1, 2147483399);
    }
  } else {
    lb_mt *m = &lb_mts[dist];
    lb_old_gen = 0;
    if (in[1]->cls == OC_CHAR && lb_isopt(in[1], "reset")) {
      lb_mt_entropy(m);
    } else {
      oc_idx k, n = oc_numel(in[1]);
      uint32_t *key = (uint32_t *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(uint32_t));
      key[0] = 0;
      for (k = 0; k < n; k++) key[k] = lb_d2u32(in[1]->re[k]);
      if (n == LB_MTN + 1 && key[LB_MTN] <= LB_MTN && key[LB_MTN] > 0) {
        memcpy(m->st, key, LB_MTN * sizeof(uint32_t));
        m->left = (int)key[LB_MTN];
        m->nxt = LB_MTN - m->left + 1;
        m->init = 1;
      } else {
        lb_mt_init_arr(m, key, n > 0 ? (int)n : 1);
      }
      free(key);
    }
  }
  return 1;
}

static OV *lb_randgen(const char *fn, int nin, OV **in, int dist) {
  oc_idx d[OC_MAXDIMS] = {1, 1}, k, n;
  int cls = OC_DOUBLE, nd = 2, single;
  OV *o;
  if (nin > 0) cls = oc_parse_dims_nd(fn, nin, in, &nd, d, OC_DOUBLE);
  if (cls != OC_SINGLE) cls = OC_DOUBLE;
  single = cls == OC_SINGLE;
  o = oc_alloc_nd((oc_class)cls, nd, d);
  n = oc_numel(o);
  for (k = 0; k < n; k++) o->re[k] = lb_draw(dist, single);
  return o;
}
OCB(rand) { OC_BI_PROLOGUE; if (lb_rand_state(LB_DUNIF, nin, in, out)) return; out[0] = lb_randgen("rand", nin, in, LB_DUNIF); }
OCB(randn) { OC_BI_PROLOGUE; if (lb_rand_state(LB_DNORM, nin, in, out)) return; out[0] = lb_randgen("randn", nin, in, LB_DNORM); }
OCB(rande) { OC_BI_PROLOGUE; if (lb_rand_state(LB_DEXP, nin, in, out)) return; out[0] = lb_randgen("rande", nin, in, LB_DEXP); }

/* randi: Octave 11 rand.cc do_randi_array (rejection on floor(u*flintmax)) */
OCB(randi) {
  const double FM = 9007199254740992.0;
  double imin = 1, imax, rng, K, KR;
  int cls = OC_DOUBLE;
  oc_idx k, n, nb;
  OV *o;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to randi");
  if (!oc_isnumeric_cls(in[0]->cls) && in[0]->cls != OC_LOGICAL) oc_error("randi: IMIN and IMAX must be integer bounds");
  nb = oc_numel(in[0]);
  if (nb < 1 || nb > 2) oc_error("randi: first argument must be scalar IMIN or 2-element vector [IMIN, IMAX]");
  for (k = 0; k < nb; k++)
    if (in[0]->re[k] != trunc(in[0]->re[k])) oc_error("randi: IMIN and IMAX must be integer bounds");
  if (nb == 1) {
    imax = in[0]->re[0];
    if (imax < 1) oc_error("randi: IMAX must be >= 1");
  } else {
    imin = in[0]->re[0];
    imax = in[0]->re[1];
    if (imax < imin) oc_error("randi: IMIN must be <= IMAX");
  }
  if (fabs(imax) >= FM || fabs(imin) >= FM) oc_error("randi: IMIN and IMAX must be smaller than flintmax");
  if (imax - imin >= FM - 1.0) oc_error("randi: integer range must be smaller than flintmax-1");
  {
    oc_idx d[OC_MAXDIMS] = {1, 1};
    int nd = 2;
    if (nin > 1) cls = oc_parse_dims_nd("randi", nin - 1, in + 1, &nd, d, OC_DOUBLE);
    o = oc_alloc_nd((oc_class)cls, nd, d);
  }
  rng = (imax - imin) + 1.0;
  K = floor(FM / rng);
  KR = K * rng;
  n = oc_numel(o);
  for (k = 0; k < n; k++) o->re[k] = lb_unif(); /* rand::nd_array first, as Octave */
  for (k = 0; k < n; k++) {
    double r = floor(o->re[k] * FM);
    while (r >= KR) r = floor(lb_unif() * FM);
    o->re[k] = oc_saturate(cls, imin + floor(r / K));
  }
  out[0] = o;
}

OCB(randperm) {
  oc_idx n, m, k;
  double *p;
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("randperm", nin, 1, 2);
  n = (oc_idx)lb_scal(in[0], "randperm");
  m = nin > 1 ? (oc_idx)lb_scal(in[1], "randperm") : n;
  if (n < 0 || m < 0 || m > n) oc_error("randperm: M and N must be non-negative integers with M <= N");
  p = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  for (k = 0; k < n; k++) p[k] = (double)(k + 1);
  for (k = 0; k < m; k++) {
    oc_idx j = k + (oc_idx)floor(lb_unif() * (double)(n - k));
    double t;
    if (j >= n) j = n - 1;
    t = p[k]; p[k] = p[j]; p[j] = t;
  }
  o = lb_row_from(p, m);
  free(p);
  out[0] = o;
}

static void lb_linfill(double *dst, oc_idx stride, double a, double b, oc_idx n) {
  oc_idx k;
  double d;
  if (n == 1) { dst[0] = b; return; }
  d = (b - a) / (double)(n - 1);
  for (k = 0; k < n; k++) {
    if (k < n / 2) dst[k * stride] = a + (double)k * d;
    else dst[k * stride] = b - (double)(n - 1 - k) * d;
  }
  if (n > 0) { dst[0] = a; dst[(n - 1) * stride] = b; }
}

OCB(linspace) {
  oc_idx n = 100, m, i;
  OV *a, *b, *o;
  int cls;
  OC_BI_PROLOGUE;
  oc_nargchk("linspace", nin, 2, 3);
  a = in[0];
  b = in[1];
  lb_req_num(a, "linspace");
  lb_req_num(b, "linspace");
  if (nin == 3) {
    double nn = lb_scal(in[2], "linspace");
    if (isnan(nn)) oc_error("linspace: N must be a scalar");
    n = nn < 1 ? 1 : (oc_idx)floor(nn);
  }
  m = oc_numel(a) > oc_numel(b) ? oc_numel(a) : oc_numel(b);
  if ((oc_numel(a) != 1 && oc_numel(a) != m) || (oc_numel(b) != 1 && oc_numel(b) != m))
    oc_error("linspace: vectors START and END must be the same length");
  cls = (a->cls == OC_SINGLE || b->cls == OC_SINGLE) ? OC_SINGLE : OC_DOUBLE;
  if (a->im || b->im) {
    o = oc_alloc_cplx((oc_class)cls, m, n);
    for (i = 0; i < m; i++) {
      oc_idx ia = oc_numel(a) == 1 ? 0 : i, ib = oc_numel(b) == 1 ? 0 : i;
      lb_linfill(o->re + i, m, a->re[ia], b->re[ib], n);
      lb_linfill(o->im + i, m, lb_im(a, ia), lb_im(b, ib), n);
    }
    oc_narrow(o);
  } else {
    o = oc_alloc((oc_class)cls, m, n);
    for (i = 0; i < m; i++)
      lb_linfill(o->re + i, m, a->re[oc_numel(a) == 1 ? 0 : i], b->re[oc_numel(b) == 1 ? 0 : i], n);
  }
  lb_fixcls(o);
  out[0] = o;
}

OCB(logspace) {
  double a, b;
  oc_idx n = 50, k;
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("logspace", nin, 2, 3);
  a = lb_scal(in[0], "logspace");
  b = lb_scal(in[1], "logspace");
  if (nin == 3) n = (oc_idx)lb_scal(in[2], "logspace");
  if (n < 1) n = 1;
  o = lb_dmat(1, n);
  lb_linfill(o->re, 1, a, b, n);
  for (k = 0; k < n; k++) o->re[k] = pow(10.0, o->re[k]);
  out[0] = o;
}

OCB(colon) {
  OC_BI_PROLOGUE;
  oc_nargchk("colon", nin, 2, 3);
  if (nin == 2) out[0] = oc_range(in[0], NULL, in[1]);
  else out[0] = oc_range(in[0], in[1], in[2]);
}

/* read m, n replication/size factors from args (repmat-style) */
static void lb_two_dims(const char *fn, int nin, OV **in, oc_idx *m, oc_idx *n) {
  if (nin == 1) {
    OV *v = in[0];
    lb_req_num(v, fn);
    if (oc_numel(v) == 1) { *m = *n = (oc_idx)v->re[0]; }
    else if (oc_numel(v) >= 2) {
      oc_idx k;
      *m = (oc_idx)v->re[0];
      *n = (oc_idx)v->re[1];
      for (k = 2; k < oc_numel(v); k++)
        if (v->re[k] != 1) oc_error("%s: N-D arrays are not supported", fn);
    } else oc_error("Invalid call to %s", fn);
  } else {
    int k;
    *m = (oc_idx)lb_scal(in[0], fn);
    *n = (oc_idx)lb_scal(in[1], fn);
    for (k = 2; k < nin; k++)
      if (lb_scal(in[k], fn) != 1) oc_error("%s: N-D arrays are not supported", fn);
  }
  if (*m < 0) *m = 0;
  if (*n < 0) *n = 0;
}

static OV *lb_empty_like(const OV *x, oc_idx r, oc_idx c) {
  if (x->cls == OC_CELL) return oc_cell_new(r, c);
  if (x->cls == OC_STRUCT) {
    OV *s = oc_struct_new(r, c);
    int f;
    for (f = 0; f < x->nf; f++) oc_struct_addfield(s, x->fn[f]);
    return s;
  }
  if (!oc_hasdata_cls(x->cls)) return oc_empty();
  return x->im ? oc_alloc_cplx((oc_class)x->cls, r, c) : oc_alloc((oc_class)x->cls, r, c);
}

OCB(repmat) {
  oc_idx m, n, R, C, k;
  OV *x, *ri, *ci;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to repmat");
  x = in[0];
  if (oc_ndims(x) > 2 || (nin == 2 && oc_numel(in[1]) > 2) || nin > 3) {
    oc_idx rep_[OC_MAXDIMS], xd[OC_MAXDIMS], D[OC_MAXDIMS], cnt[OC_MAXDIMS], t, tot = 1, Dc = 1;
    int nr = 0, nd, q;
    OV *o;
    if (nin == 2) {
      for (k = 0; k < oc_numel(in[1]) && nr < OC_MAXDIMS; k++) rep_[nr++] = in[1]->re[k] < 0 ? 0 : (oc_idx)in[1]->re[k];
      if (nr == 1) rep_[nr++] = rep_[0];
    } else
      for (q = 1; q < nin && nr < OC_MAXDIMS; q++) rep_[nr++] = (oc_idx)lb_scal(in[q], "repmat");
    nd = oc_get_dims(x, xd);
    if (nr > nd) nd = nr;
    for (q = 0; q < nd; q++) {
      D[q] = xd[q] * (q < nr ? rep_[q] : 1);
      tot *= D[q];
      cnt[q] = 0;
      if (q) Dc *= D[q];
    }
    o = x->cls == OC_CELL ? oc_cell_new(D[0], Dc) : (x->im ? oc_alloc_cplx((oc_class)x->cls, D[0], Dc) : oc_alloc((oc_class)x->cls, D[0], Dc));
    for (t = 0; t < tot; t++) {
      oc_idx src = 0, s = 1;
      for (q = 0; q < nd; q++) {
        src += (cnt[q] % xd[q]) * s;
        s *= xd[q];
      }
      if (x->cls == OC_CELL) oc_set(&o->cell[t], oc_ref(x->cell[src]));
      else {
        o->re[t] = x->re[src];
        if (x->im) o->im[t] = x->im[src];
      }
      for (q = 0; q < nd && ++cnt[q] == D[q]; q++) cnt[q] = 0;
    }
    o->dq = x->dq;
    oc_set_dims(o, nd, D);
    out[0] = o;
    return;
  }
  lb_two_dims("repmat", nin - 1, in + 1, &m, &n);
  R = x->r * m;
  C = x->c * n;
  if (R == 0 || C == 0) { out[0] = lb_empty_like(x, R, C); return; }
  ri = lb_ivec(R);
  ci = lb_ivec(C);
  for (k = 0; k < R; k++) ri->re[k] = (double)(k % x->r + 1);
  for (k = 0; k < C; k++) ci->re[k] = (double)(k % x->c + 1);
  out[0] = lb_take(x, ri, ci);
}

OCB(reshape) {
  oc_idx dims[OC_MAXDIMS], prod = 1, numel;
  int nd = 0, hole = -1, k;
  OV *x;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to reshape");
  x = in[0];
  numel = oc_numel(x);
  if (nin == 2) {
    OV *v = in[1];
    lb_req_num(v, "reshape");
    if (oc_numel(v) < 2) oc_error("reshape: SIZE must have 2 or more dimensions");
    for (k = 0; k < oc_numel(v) && k < OC_MAXDIMS; k++) dims[nd++] = (oc_idx)v->re[k];
  } else {
    for (k = 1; k < nin && nd < OC_MAXDIMS; k++) {
      if (oc_isempty(in[k])) { if (hole >= 0) oc_error("reshape: only a single dimension can be unknown"); hole = nd; dims[nd++] = 1; }
      else dims[nd++] = (oc_idx)lb_scal(in[k], "reshape");
    }
  }
  for (k = 0; k < nd; k++) {
    if (dims[k] < 0) oc_error("reshape: SIZE must be non-negative");
    if (k != hole) prod *= dims[k];
  }
  if (hole >= 0) {
    if (prod == 0 || numel % prod != 0)
      oc_error("reshape: SIZE is not divisible by the product of known dimensions (= %lld)", (long long)prod);
    dims[hole] = numel / prod;
    prod *= dims[hole];
  }
  if (prod != numel) {
    char buf[128];
    size_t L = 0;
    for (k = 0; k < nd && L < 100; k++) L += (size_t)snprintf(buf + L, sizeof buf - L, k ? "x%lld" : "%lld", (long long)dims[k]);
    oc_error("reshape: can't reshape %s array to %s array", oc_dims_str(x), buf);
  }
  {
    oc_idx cc = 1;
    for (k = 1; k < nd; k++) cc *= dims[k];
    out[0] = oc_reshape(x, dims[0], cc);
    if (nd > 2) {
      if (out[0]->refc > 1 || out[0] == x) {
        OV *t = oc_copy(out[0]);
        oc_unref(out[0]);
        out[0] = t;
      }
      oc_set_dims(out[0], nd, dims);
    }
  }
}

/* Concatenate along dimension d (1-based) with N-D shapes. Empty [] arguments
 * are skipped; the others must agree in every dimension except d. */
OV *oc_cat_nd(int d, int n, OV **v) {
  oc_idx D[OC_MAXDIMS], xd[OC_MAXDIMS], before = 1, after = 1, tot, Dc = 1, off = 0;
  int k, q, first = -1, nd = 2, cls = OC_DOUBLE, cplx = 0, anycell = 0, anychar = 0, anyint = -1, allbool = 1, single = 0;
  OV *res;
  if (d > OC_MAXDIMS) oc_error("cat: dimension too large");
  for (k = 0; k < n; k++) {
    OV *x = v[k];
    int xn;
    if (x->r == 0 && x->c == 0 && oc_ndims(x) == 2) continue;
    xn = oc_get_dims(x, xd);
    if (x->cls == OC_CELL) anycell = 1;
    else if (x->cls == OC_STRUCT || x->cls == OC_FUNC) oc_error("cat: concatenation of %s values is not supported along dimension %d", oc_class_name(x->cls), d);
    if (x->cls == OC_CHAR) anychar = 1;
    if (oc_isint_cls(x->cls) && anyint < 0) anyint = x->cls;
    if (x->cls != OC_LOGICAL) allbool = 0;
    if (x->cls == OC_SINGLE) single = 1;
    if (x->im) cplx = 1;
    if (first < 0) {
      first = k;
      nd = xn > d ? xn : d;
      for (q = 0; q < OC_MAXDIMS; q++) D[q] = xd[q];
      D[d - 1] = 0;
    } else {
      if (xn > nd) nd = xn;
      for (q = 0; q < nd; q++)
        if (q != d - 1 && xd[q] != D[q])
          oc_error("concatenation operator not implemented for '%s' by '%s' operations", oc_dims_str(v[first]), oc_dims_str(x));
    }
    D[d - 1] += xd[d - 1];
  }
  if (first < 0) return oc_empty();
  if (anycell) {
    for (k = 0; k < n; k++)
      if (v[k]->cls != OC_CELL && oc_numel(v[k])) oc_error("concatenation operator not implemented for 'cell' by 'matrix' operations");
    cls = OC_CELL;
  } else if (anyint >= 0) cls = anyint;
  else if (anychar) cls = OC_CHAR;
  else if (single) cls = OC_SINGLE;
  else if (allbool) cls = OC_LOGICAL;
  for (q = 0; q < d - 1; q++) before *= D[q];
  for (q = d; q < nd; q++) after *= D[q];
  for (q = 1; q < nd; q++) Dc *= D[q];
  res = cls == OC_CELL ? oc_cell_new(D[0], Dc) : (cplx ? oc_alloc_cplx((oc_class)cls, D[0], Dc) : oc_alloc((oc_class)cls, D[0], Dc));
  tot = D[d - 1];
  for (k = 0; k < n; k++) {
    OV *x = v[k];
    oc_idx len, a, b, j;
    if (x->r == 0 && x->c == 0 && oc_ndims(x) == 2) continue;
    oc_get_dims(x, xd);
    len = xd[d - 1];
    for (a = 0; a < after; a++)
      for (j = 0; j < len; j++)
        for (b = 0; b < before; b++) {
          oc_idx src = b + j * before + a * before * len;
          oc_idx dst = b + (off + j) * before + a * before * tot;
          if (cls == OC_CELL) oc_set(&res->cell[dst], oc_ref(x->cell[src]));
          else {
            res->re[dst] = oc_saturate(cls, x->re[src]);
            if (cplx) res->im[dst] = x->im ? x->im[src] : 0;
          }
        }
    off += len;
  }
  oc_set_dims(res, nd, D);
  if (cplx) oc_narrow(res);
  return res;
}

OCB(cat) {
  int d;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to cat");
  d = lb_getdim(in[0], "cat");
  if (nin == 1) { out[0] = oc_empty(); return; }
  {
    int k, nd3 = 0;
    for (k = 1; k < nin; k++)
      if (oc_ndims(in[k]) > 2) nd3 = 1;
    if (d == 1 && !nd3) { out[0] = oc_vertcat(nin - 1, in + 1); return; }
    if (d == 2 && !nd3) { out[0] = oc_horzcat(nin - 1, in + 1); return; }
  }
  out[0] = oc_cat_nd(d, nin - 1, in + 1);
}
OCB(horzcat) { OC_BI_PROLOGUE; out[0] = nin ? oc_horzcat(nin, in) : oc_empty(); }
OCB(vertcat) { OC_BI_PROLOGUE; out[0] = nin ? oc_vertcat(nin, in) : oc_empty(); }

/* ------------------------------------------------------------------ */
/* Shape queries                                                       */
/* ------------------------------------------------------------------ */
static double lb_dimof(const OV *x, oc_idx d) { return d >= 1 && d <= OC_MAXDIMS ? (double)oc_dim(x, (int)d - 1) : 1.0; }

OCB(size) {
  OV *x;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to size");
  x = in[0];
  if (nin >= 2) {
    if (nin == 2 && oc_numel(in[1]) == 1) {
      double d = lb_scal(in[1], "size");
      if (!(d >= 1) || d != floor(d)) oc_error("size: requested dimension DIM (= %g) out of range", d);
      out[0] = oc_scalar(lb_dimof(x, (oc_idx)d));
    } else {
      oc_idx cnt = 0, k;
      OV *o;
      int a;
      for (a = 1; a < nin; a++) cnt += oc_numel(in[a]);
      o = lb_dmat(1, cnt);
      cnt = 0;
      for (a = 1; a < nin; a++)
        for (k = 0; k < oc_numel(in[a]); k++) {
          double d = in[a]->re[k];
          if (!(d >= 1) || d != floor(d)) oc_error("size: requested dimension DIM (= %g) out of range", d);
          o->re[cnt++] = lb_dimof(x, (oc_idx)d);
        }
      if (nout <= 1) out[0] = o;
      else {
        for (k = 0; k < nout && k < cnt; k++) out[k] = oc_scalar(o->re[k]);
        oc_unref(o);
      }
    }
    return;
  }
  {
    oc_idx d[OC_MAXDIMS];
    int nd = oc_get_dims(x, d), k;
    if (nout <= 1) {
      OV *o = lb_dmat(1, nd);
      for (k = 0; k < nd; k++) o->re[k] = (double)d[k];
      out[0] = o;
    } else {
      for (k = 0; k < nout; k++) {
        double v = 1;
        if (k < nout - 1) v = k < nd ? (double)d[k] : 1;
        else {
          int q;
          for (q = k; q < nd; q++) v *= (double)d[q];
        }
        out[k] = oc_scalar(v);
      }
    }
  }
}
OCB(numel) {
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to numel");
  if (nin > 1) {
    /* numel(x, idx...) = product of index counts */
    double p = 1;
    int k;
    for (k = 1; k < nin; k++) {
      if (in[k]->magic) p *= lb_dimof(in[0], k);
      else if (in[k]->cls == OC_CHAR && oc_str_eq(in[k], ":")) p *= (nin == 2 ? (double)oc_numel(in[0]) : lb_dimof(in[0], k));
      else p *= (double)oc_numel(in[k]);
    }
    out[0] = oc_scalar(p);
    return;
  }
  out[0] = oc_scalar((double)oc_numel(in[0]));
}
OCB(length) {
  OV *x;
  OC_BI_PROLOGUE;
  oc_nargchk("length", nin, 1, 1);
  x = in[0];
  {
    oc_idx d[OC_MAXDIMS], mx = 0;
    int nd = oc_get_dims(x, d), k;
    for (k = 0; k < nd; k++)
      if (d[k] > mx) mx = d[k];
    out[0] = oc_scalar(oc_numel(x) == 0 ? 0.0 : (double)mx);
  }
}
OCB(ndims) { OC_BI_PROLOGUE; oc_nargchk("ndims", nin, 1, 1); out[0] = oc_scalar((double)oc_ndims(in[0])); }
OCB(rows) { OC_BI_PROLOGUE; oc_nargchk("rows", nin, 1, 1); out[0] = oc_scalar((double)in[0]->r); }
OCB(columns) { OC_BI_PROLOGUE; oc_nargchk("columns", nin, 1, 1); out[0] = oc_scalar((double)in[0]->c); }
OCB(isempty) { OC_BI_PROLOGUE; oc_nargchk("isempty", nin, 1, 1); out[0] = oc_logical(oc_numel(in[0]) == 0); }
OCB(isscalar) { OC_BI_PROLOGUE; oc_nargchk("isscalar", nin, 1, 1); out[0] = oc_logical(in[0]->r == 1 && in[0]->c == 1); }
OCB(isvector) { OC_BI_PROLOGUE; oc_nargchk("isvector", nin, 1, 1); out[0] = oc_logical((in[0]->r == 1 || in[0]->c == 1) && oc_numel(in[0]) >= 1); }
OCB(isrow) { OC_BI_PROLOGUE; oc_nargchk("isrow", nin, 1, 1); out[0] = oc_logical(in[0]->r == 1); }
OCB(iscolumn) { OC_BI_PROLOGUE; oc_nargchk("iscolumn", nin, 1, 1); out[0] = oc_logical(in[0]->c == 1); }
OCB(ismatrix) { OC_BI_PROLOGUE; oc_nargchk("ismatrix", nin, 1, 1); out[0] = oc_logical(1); }
OCB(issquare) { OC_BI_PROLOGUE; oc_nargchk("issquare", nin, 1, 1); out[0] = oc_logical(in[0]->r == in[0]->c); }

/* ------------------------------------------------------------------ */
/* Matrix shape manipulation                                           */
/* ------------------------------------------------------------------ */
OCB(diag) {
  OV *a, *o;
  oc_idx k = 0, n, i, N, len;
  OC_BI_PROLOGUE;
  oc_nargchk("diag", nin, 1, 3);
  a = in[0];
  lb_req_num(a, "diag");
  if (nin == 3) {
    oc_idx m = (oc_idx)lb_scal(in[1], "diag"), nn = (oc_idx)lb_scal(in[2], "diag");
    if (a->r != 1 && a->c != 1) oc_error("diag: V must be a vector");
    o = a->im ? oc_alloc_cplx((oc_class)a->cls, m, nn) : oc_alloc((oc_class)a->cls, m, nn);
    n = oc_numel(a);
    for (i = 0; i < n && i < m && i < nn; i++) {
      o->re[i + i * m] = a->re[i];
      if (a->im) o->im[i + i * m] = a->im[i];
    }
    out[0] = o;
    return;
  }
  if (nin == 2) k = (oc_idx)lb_scal(in[1], "diag");
  if (a->r == 0 && a->c == 0) { out[0] = oc_alloc((oc_class)a->cls, 0, 0); return; }
  if (a->r == 1 || a->c == 1) {
    oc_idx ro = k < 0 ? -k : 0, co = k > 0 ? k : 0;
    n = oc_numel(a);
    N = n + (k < 0 ? -k : k);
    o = a->im ? oc_alloc_cplx((oc_class)a->cls, N, N) : oc_alloc((oc_class)a->cls, N, N);
    for (i = 0; i < n; i++) {
      o->re[(i + ro) + (i + co) * N] = a->re[i];
      if (a->im) o->im[(i + ro) + (i + co) * N] = a->im[i];
    }
  } else {
    if (k >= 0) len = a->r < a->c - k ? a->r : a->c - k;
    else len = a->r + k < a->c ? a->r + k : a->c;
    if (len < 0) len = 0;
    o = a->im ? oc_alloc_cplx((oc_class)a->cls, len, 1) : oc_alloc((oc_class)a->cls, len, 1);
    for (i = 0; i < len; i++) {
      oc_idx rr = k < 0 ? i - k : i, cc = k > 0 ? i + k : i;
      o->re[i] = a->re[rr + cc * a->r];
      if (a->im) o->im[i] = a->im[rr + cc * a->r];
    }
    if (o->im) oc_narrow(o);
  }
  out[0] = o;
}

static void lb_tri(int upper, int nin, OV **in, OV **out) {
  OV *a, *o;
  oc_idx k = 0, i, j;
  const char *fn = upper ? "triu" : "tril";
  oc_nargchk(fn, nin, 1, 3);
  a = in[0];
  lb_req_num(a, fn);
  if (nin >= 2) k = (oc_idx)lb_scal(in[1], fn);
  o = oc_copy(a);
  for (j = 0; j < o->c; j++)
    for (i = 0; i < o->r; i++) {
      int keep = upper ? (j - i >= k) : (j - i <= k);
      if (!keep) {
        o->re[i + j * o->r] = 0;
        if (o->im) o->im[i + j * o->r] = 0;
      }
    }
  out[0] = o;
}
OCB(tril) { OC_BI_PROLOGUE; lb_tri(0, nin, in, out); }
OCB(triu) { OC_BI_PROLOGUE; lb_tri(1, nin, in, out); }

static OV *lb_flip(OV *x, int dim) {
  OV *v;
  oc_idx k, n;
  if (dim > 2) return oc_ref(x);
  n = dim == 1 ? x->r : x->c;
  if (oc_numel(x) == 0) return oc_ref(x);
  v = lb_ivec(n);
  for (k = 0; k < n; k++) v->re[k] = (double)(n - k);
  if (dim == 1) return lb_take(x, v, oc_magic_colon());
  return lb_take(x, oc_magic_colon(), v);
}
OCB(fliplr) { OC_BI_PROLOGUE; oc_nargchk("fliplr", nin, 1, 1); out[0] = lb_flip(in[0], 2); }
OCB(flipud) { OC_BI_PROLOGUE; oc_nargchk("flipud", nin, 1, 1); out[0] = lb_flip(in[0], 1); }
/* Run a column-wise builtin along dimension dim (>= 2) of an N-D array: move dim
 * to the front, view the rest as columns, call f with args[0] = that matrix and
 * args[dimslot] = 1, then restore every output's shape (its first extent may
 * differ, e.g. diff) and the dimension order. Returns 0 when not applicable. */
static OV *lb_permute_by(OV *x, const int *perm, int np) {
  OV *pv = lb_dmat(1, np), *a[2], *o[1] = {NULL};
  int k;
  for (k = 0; k < np; k++) pv->re[k] = perm[k] + 1;
  a[0] = x;
  a[1] = pv;
  oc_bi_permute(NULL, 2, a, 1, o);
  oc_unref(pv);
  return o[0];
}
static int lb_along(oc_fn f, OV *x, int dim, int nargs, OV **args, int dimslot, int nout, OV **out) {
  oc_idx d[OC_MAXDIMS], pd[OC_MAXDIMS], L, rest = 1;
  int nd = oc_get_dims(x, d), np, k, j, perm[OC_MAXDIMS], inv[OC_MAXDIMS], no;
  OV *xp, *x2, *one;
  if (nd <= 2 || dim < 2 || dim > OC_MAXDIMS) return 0;
  np = nd > dim ? nd : dim;
  perm[0] = dim - 1;
  for (k = 1, j = 0; j < np; j++)
    if (j != dim - 1) perm[k++] = j;
  for (k = 0; k < np; k++) {
    inv[perm[k]] = k;
    pd[k] = d[perm[k]];
    if (k) rest *= pd[k];
  }
  L = pd[0];
  xp = lb_permute_by(x, perm, np);
  x2 = oc_reshape(xp, L, rest);
  oc_unref(xp);
  one = oc_scalar(1);
  args[0] = x2;
  args[dimslot] = one;
  f(NULL, nargs, args, nout, out);
  oc_unref(x2);
  oc_unref(one);
  no = nout > 0 ? nout : 1;
  for (k = 0; k < no; k++) {
    OV *o = out[k], *t;
    oc_idx qd[OC_MAXDIMS];
    int q;
    if (!o || o->c != rest || o->cls > OC_UINT64 + 2) continue;
    for (q = 0; q < np; q++) qd[q] = pd[q];
    qd[0] = o->r;
    t = oc_copy(o);
    oc_set_dims(t, np, qd);
    oc_unref(o);
    out[k] = lb_permute_by(t, inv, np);
    oc_unref(t);
  }
  return 1;
}

OCB(ipermute) {
  OV *p, *a[2];
  int k, np, inv[OC_MAXDIMS], seen[OC_MAXDIMS] = {0};
  OC_BI_PROLOGUE;
  oc_nargchk("ipermute", nin, 2, 2);
  p = in[1];
  lb_req_num(p, "ipermute");
  np = (int)oc_numel(p);
  if (np > OC_MAXDIMS) oc_error("ipermute: PERM is not a valid permutation vector");
  for (k = 0; k < np; k++) {
    double q = p->re[k];
    if (q != floor(q) || q < 1 || q > np || seen[(int)q - 1]) oc_error("ipermute: PERM is not a valid permutation vector");
    seen[(int)q - 1] = 1;
    inv[(int)q - 1] = k;
  }
  a[0] = in[0];
  a[1] = lb_dmat(1, np);
  for (k = 0; k < np; k++) a[1]->re[k] = inv[k] + 1;
  oc_bi_permute(NULL, 2, a, nout, out);
  oc_unref(a[1]);
}

OCB(flip) {
  int d;
  OC_BI_PROLOGUE;
  oc_nargchk("flip", nin, 1, 2);
  d = nin > 1 ? lb_getdim(in[1], "flip") : lb_defdim(in[0]);
  if (oc_ndims(in[0]) > 2 && d >= 2) {
    OV *a[2];
    if (lb_along(oc_bi_flip, in[0], d, 2, a, 1, 1, out)) return;
  }
  out[0] = lb_flip(in[0], d);
}

OCB(rot90) {
  int k = 1;
  OV *t, *r;
  OC_BI_PROLOGUE;
  oc_nargchk("rot90", nin, 1, 2);
  if (nin > 1) {
    double kk = lb_scal(in[1], "rot90");
    if (kk != floor(kk)) oc_error("rot90: K must be a single real integer");
    k = (int)fmod(kk, 4.0);
  }
  k = ((k % 4) + 4) % 4;
  if (k == 0) { out[0] = oc_ref(in[0]); return; }
  if (k == 2) {
    t = lb_flip(in[0], 1);
    out[0] = lb_flip(t, 2);
    oc_unref(t);
    return;
  }
  t = oc_transpose(in[0], 0);
  r = lb_flip(t, k == 1 ? 1 : 2);
  oc_unref(t);
  out[0] = r;
}

static OV *lb_shiftidx(oc_idx len, oc_idx sh) {
  OV *v = lb_ivec(len);
  oc_idx k;
  for (k = 0; k < len; k++) {
    oc_idx s = ((k - sh) % len + len) % len;
    v->re[k] = (double)(s + 1);
  }
  return v;
}

OCB(circshift) {
  OV *x, *n;
  oc_idx sr = 0, sc = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("circshift", nin, 2, 3);
  x = in[0];
  n = in[1];
  lb_req_num(n, "circshift");
  if (oc_numel(x) == 0) { out[0] = oc_ref(x); return; }
  if (oc_ndims(x) > 2) {
    if (nin == 3) {
      int d = lb_getdim(in[2], "circshift");
      if (d >= 2) {
        OV *a[3];
        a[1] = n;
        if (lb_along(oc_bi_circshift, x, d, 3, a, 2, 1, out)) return;
      }
    } else if (oc_numel(n) >= 2) {
      /* shift each dimension in turn */
      OV *cur = oc_ref(x);
      oc_idx q;
      for (q = 0; q < oc_numel(n); q++) {
        OV *a[3], *o[1] = {NULL};
        if (n->re[q] == 0) continue;
        a[0] = cur;
        a[1] = oc_scalar(n->re[q]);
        a[2] = oc_scalar((double)(q + 1));
        oc_bi_circshift(NULL, 3, a, 1, o);
        oc_unref(a[1]);
        oc_unref(a[2]);
        oc_unref(cur);
        cur = o[0];
      }
      out[0] = cur;
      return;
    } else {
      int d = lb_defdim(x);
      if (d >= 2) {
        OV *a[3];
        a[1] = n;
        if (lb_along(oc_bi_circshift, x, d, 3, a, 2, 1, out)) return;
      }
    }
  }
  if (nin == 3) {
    int d = lb_getdim(in[2], "circshift");
    oc_idx s = (oc_idx)lb_scal(n, "circshift");
    if (d == 1) sr = s; else if (d == 2) sc = s;
  } else if (oc_numel(n) >= 2) {
    sr = (oc_idx)n->re[0];
    sc = (oc_idx)n->re[1];
  } else if (oc_numel(n) == 1) {
    if (lb_defdim(x) == 1) sr = (oc_idx)n->re[0];
    else sc = (oc_idx)n->re[0];
  }
  out[0] = lb_take(x, lb_shiftidx(x->r, sr), lb_shiftidx(x->c, sc));
}

static OV *lb_kron2(const OV *a, const OV *b) {
  oc_idx R = a->r * b->r, C = a->c * b->c, i, j, k, l;
  int cplx = a->im || b->im;
  OV *o = cplx ? oc_alloc_cplx((oc_class)lb_rescls(a, b), R, C) : oc_alloc((oc_class)lb_rescls(a, b), R, C);
  for (j = 0; j < a->c; j++)
    for (i = 0; i < a->r; i++) {
      lb_cx av = lb_c(a->re[i + j * a->r], lb_im(a, i + j * a->r));
      for (l = 0; l < b->c; l++)
        for (k = 0; k < b->r; k++) {
          oc_idx d = (i * b->r + k) + (j * b->c + l) * R;
          lb_cx bv = lb_c(b->re[k + l * b->r], lb_im(b, k + l * b->r));
          lb_cx p = lb_cmul(av, bv);
          o->re[d] = p.re;
          if (cplx) o->im[d] = p.im;
        }
    }
  if (cplx) oc_narrow(o);
  lb_fixcls(o);
  return o;
}
OCB(kron) {
  OV *acc;
  int k;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to kron");
  for (k = 0; k < nin; k++) lb_req_num(in[k], "kron");
  acc = lb_kron2(in[0], in[1]);
  for (k = 2; k < nin; k++) {
    OV *t = lb_kron2(acc, in[k]);
    oc_unref(acc);
    acc = t;
  }
  out[0] = acc;
}

static void lb_grid(int nd, int nin, OV **in, int nout, OV **out) {
  OV *x, *y, *X, *Y;
  oc_idx nx, ny, i, j;
  const char *fn = nd ? "ndgrid" : "meshgrid";
  if (nin < 1) oc_error("Invalid call to %s", fn);
  x = in[0];
  y = nin > 1 ? in[1] : in[0];
  lb_req_num(x, fn);
  lb_req_num(y, fn);
  nx = oc_numel(x);
  ny = oc_numel(y);
  if (!nd) {
    X = oc_alloc((oc_class)x->cls, ny, nx);
    Y = oc_alloc((oc_class)y->cls, ny, nx);
    for (j = 0; j < nx; j++)
      for (i = 0; i < ny; i++) {
        X->re[i + j * ny] = x->re[j];
        Y->re[i + j * ny] = y->re[i];
      }
  } else {
    if (nin == 1 && nout < 2) {
      out[0] = oc_reshape(x, nx, 1);
      return;
    }
    X = oc_alloc((oc_class)x->cls, nx, ny);
    Y = oc_alloc((oc_class)y->cls, nx, ny);
    for (j = 0; j < ny; j++)
      for (i = 0; i < nx; i++) {
        X->re[i + j * nx] = x->re[i];
        Y->re[i + j * nx] = y->re[j];
      }
  }
  out[0] = X;
  if (nout > 1) out[1] = Y;
  else oc_unref(Y);
  if (nout > 2) oc_error("%s: 3-D grids are not supported", fn);
}
OCB(meshgrid) { OC_BI_PROLOGUE; lb_grid(0, nin, in, nout, out); }
OCB(ndgrid) { OC_BI_PROLOGUE; lb_grid(1, nin, in, nout, out); }

static void lb_magic_fill(double *A, oc_idx n) {
  oc_idx i, j, k;
#define LBM(i, j) A[(i) + (j) * n]
  if (n == 0) return;
  if (n % 2 == 1) {
    for (k = 0; k < n * n; k++) {
      oc_idx shift = k / n;
      oc_idx cc = (((k + 1) - shift + (n - 3) / 2) % n + n) % n;
      oc_idx rr = (((n * n - k) + 2 * shift) % n + n) % n;
      A[cc * n + rr] = (double)(k + 1);
    }
  } else if (n % 4 == 0) {
    for (i = 0; i < n; i++)
      for (j = 0; j < n; j++) {
        double v = (double)(i * n + j + 1);
        int si = (i % 4 == 0 || i % 4 == 3), sj = (j % 4 == 0 || j % 4 == 3);
        /* Octave flips A(I,J) for I,J = {1,4} mod 4 and again for {2,3} mod 4 */
        LBM(i, j) = (si == sj) ? (double)(n * n + 1) - v : v;
      }
  } else {
    oc_idx m = n / 2, kk;
    double *B = (double *)oc_malloc((size_t)(m * m) * sizeof(double));
    double mm = (double)(m * m), t;
    lb_magic_fill(B, m);
    for (i = 0; i < m; i++)
      for (j = 0; j < m; j++) {
        double b = B[i + j * m];
        LBM(i, j) = b;
        LBM(i, j + m) = b + 2 * mm;
        LBM(i + m, j) = b + 3 * mm;
        LBM(i + m, j + m) = b + mm;
      }
    free(B);
    kk = (m - 1) / 2;
    if (kk > 1) {
      /* J = [2:k, n-k+2:n] (1-based) */
      for (j = 1; j < n; j++) {
        int inJ = (j >= 1 && j <= kk - 1) || (j >= n - kk + 1 && j <= n - 1);
        if (!inJ) continue;
        for (i = 0; i < m; i++) { t = LBM(i, j); LBM(i, j) = LBM(i + m, j); LBM(i + m, j) = t; }
      }
    }
    /* I = [1:k, k+2:m] on column 1 */
    for (i = 0; i < m; i++) {
      if (i == kk) continue;
      if (!(i <= kk - 1 || (i >= kk + 1 && i <= m - 1))) continue;
      t = LBM(i, 0); LBM(i, 0) = LBM(i + m, 0); LBM(i + m, 0) = t;
    }
    /* I = k+1 on column k+1 */
    t = LBM(kk, kk); LBM(kk, kk) = LBM(kk + m, kk); LBM(kk + m, kk) = t;
  }
#undef LBM
}
OCB(magic) {
  oc_idx n;
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("magic", nin, 1, 1);
  n = (oc_idx)floor(lb_scal(in[0], "magic"));
  if (n < 0) n = 0;
  if (n == 2) { o = lb_dmat(2, 2); o->re[0] = 4; o->re[1] = 1; o->re[2] = 3; o->re[3] = 2; out[0] = o; return; }
  o = lb_dmat(n, n);
  lb_magic_fill(o->re, n);
  out[0] = o;
}

OCB(hilb) {
  oc_idx n, i, j;
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("hilb", nin, 1, 1);
  n = (oc_idx)lb_scal(in[0], "hilb");
  if (n < 0) n = 0;
  o = lb_dmat(n, n);
  for (j = 0; j < n; j++)
    for (i = 0; i < n; i++) o->re[i + j * n] = 1.0 / (double)(i + j + 1);
  out[0] = o;
}

OCB(vander) {
  OV *c, *o;
  oc_idx m, n, i, j;
  OC_BI_PROLOGUE;
  oc_nargchk("vander", nin, 1, 2);
  c = in[0];
  lb_req_num(c, "vander");
  m = oc_numel(c);
  n = nin > 1 ? (oc_idx)lb_scal(in[1], "vander") : m;
  o = lb_dmat(m, n);
  for (i = 0; i < m; i++) {
    double p = 1;
    for (j = n - 1; j >= 0; j--) { o->re[i + j * m] = p; p *= c->re[i]; }
  }
  out[0] = o;
}

OCB(toeplitz) {
  OV *c, *r, *o;
  oc_idx m, n, i, j;
  OC_BI_PROLOGUE;
  oc_nargchk("toeplitz", nin, 1, 2);
  c = in[0];
  r = nin > 1 ? in[1] : in[0];
  lb_req_num(c, "toeplitz");
  lb_req_num(r, "toeplitz");
  m = oc_numel(c);
  n = oc_numel(r);
  o = oc_alloc((oc_class)lb_rescls(c, r), m, n);
  for (j = 0; j < n; j++)
    for (i = 0; i < m; i++) o->re[i + j * m] = i >= j ? c->re[i - j] : r->re[j - i];
  out[0] = o;
}

static void lb_pad(int pre, int nin, OV **in, OV **out) {
  const char *fn = pre ? "prepad" : "postpad";
  OV *x, *o;
  oc_idx l, i, j, R, C, n;
  double cv = 0;
  int dim;
  oc_nargchk(fn, nin, 2, 4);
  x = in[0];
  lb_req_num(x, fn);
  l = (oc_idx)lb_scal(in[1], fn);
  if (l < 0) oc_error("%s: L must be a non-negative integer", fn);
  if (nin > 2 && !oc_isempty(in[2])) cv = lb_scal(in[2], fn);
  dim = nin > 3 ? lb_getdim(in[3], fn) : lb_defdim(x);
  if (dim > 2) oc_error("%s: N-D arrays are not supported", fn);
  R = dim == 1 ? l : x->r;
  C = dim == 2 ? l : x->c;
  n = dim == 1 ? x->r : x->c;
  o = x->im ? oc_alloc_cplx((oc_class)x->cls, R, C) : oc_alloc((oc_class)x->cls, R, C);
  for (j = 0; j < C; j++)
    for (i = 0; i < R; i++) {
      oc_idx p = dim == 1 ? i : j, src;
      int have;
      if (pre) { src = p - (l - n); have = src >= 0 && src < n; }
      else { src = p; have = src < n; }
      if (have) {
        oc_idx si = dim == 1 ? src : i, sj = dim == 2 ? src : j;
        o->re[i + j * R] = x->re[si + sj * x->r];
        if (o->im) o->im[i + j * R] = x->im[si + sj * x->r];
      } else {
        o->re[i + j * R] = oc_saturate(x->cls, cv);
      }
    }
  out[0] = o;
}
OCB(postpad) { OC_BI_PROLOGUE; lb_pad(0, nin, in, out); }
OCB(prepad) { OC_BI_PROLOGUE; lb_pad(1, nin, in, out); }

OCB(squeeze) {
  oc_idx d[OC_MAXDIMS], nd2[OC_MAXDIMS];
  int nd, k, m = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("squeeze", nin, 1, 1);
  nd = oc_get_dims(in[0], d);
  if (nd <= 2) { out[0] = oc_ref(in[0]); return; }
  for (k = 0; k < nd; k++)
    if (d[k] != 1) nd2[m++] = d[k];
  while (m < 2) nd2[m++] = 1;
  if (m == 2 && d[0] == 1 && d[1] != 1 && nd2[1] == 1 && 0) { }
  out[0] = oc_copy(in[0]);
  oc_set_dims(out[0], m, nd2);
}
OCB(permute) {
  OV *p;
  OC_BI_PROLOGUE;
  oc_nargchk("permute", nin, 2, 2);
  p = in[1];
  lb_req_num(p, "permute");
  {
    OV *x = in[0], *o;
    oc_idx xd[OC_MAXDIMS], od[OC_MAXDIMS], xs[OC_MAXDIMS], cnt[OC_MAXDIMS], t, tot, oc_ = 1;
    int np = (int)oc_numel(p), k, xn, seen[OC_MAXDIMS] = {0}, perm[OC_MAXDIMS];
    xn = oc_get_dims(x, xd);
    if (np < xn || np > OC_MAXDIMS) oc_error("permute: PERM does not match array dimensions");
    for (k = 0; k < np; k++) {
      double q = p->re[k];
      if (q != floor(q) || q < 1 || q > np || seen[(int)q - 1]) oc_error("permute: PERM is not a valid permutation vector");
      seen[(int)q - 1] = 1;
      perm[k] = (int)q - 1;
    }
    for (k = 0; k < np; k++) {
      xs[k] = k ? xs[k - 1] * xd[k - 1] : 1;
    }
    for (k = 0; k < np; k++) {
      od[k] = xd[perm[k]];
      cnt[k] = 0;
      if (k) oc_ *= od[k];
    }
    tot = oc_numel(x);
    if (x->cls == OC_CELL) o = oc_cell_new(od[0], oc_);
    else if (x->cls == OC_STRUCT) oc_error("permute: struct arrays are not supported");
    else o = x->im ? oc_alloc_cplx((oc_class)x->cls, od[0], oc_) : oc_alloc((oc_class)x->cls, od[0], oc_);
    for (t = 0; t < tot; t++) {
      oc_idx src = 0;
      for (k = 0; k < np; k++) src += cnt[k] * xs[perm[k]];
      if (x->cls == OC_CELL) oc_set(&o->cell[t], oc_ref(x->cell[src]));
      else {
        o->re[t] = x->re[src];
        if (x->im) o->im[t] = x->im[src];
      }
      for (k = 0; k < np && ++cnt[k] == od[k]; k++) cnt[k] = 0;
    }
    o->dq = x->dq;
    oc_set_dims(o, np, od);
    out[0] = o;
  }
}
OCB(vec) { OC_BI_PROLOGUE; oc_nargchk("vec", nin, 1, 2); out[0] = oc_reshape(in[0], oc_numel(in[0]), 1); }

/* ------------------------------------------------------------------ */
/* Elementwise math                                                    */
/* ------------------------------------------------------------------ */
typedef double (*lb_rf)(double);
typedef lb_cx (*lb_cf)(lb_cx);
typedef int (*lb_dom)(double);

/* keepint: 1 = int classes keep their class (abs, rounding...), 0 = double */
static OV *lb_map(const char *fn, OV *x, lb_rf rf, lb_cf cf, lb_dom dom, int keepint) {
  oc_idx n, k;
  int cls, ocls, needc;
  OV *o;
  lb_req_num(x, fn);
  n = oc_numel(x);
  cls = x->cls;
  ocls = oc_isint_cls(cls) ? (keepint ? cls : OC_DOUBLE) : lb_fcls(cls);
  needc = x->im != NULL;
  if (!needc && dom)
    for (k = 0; k < n; k++)
      if (dom(x->re[k])) { needc = 1; break; }
  if (needc) {
    if (!cf) oc_error("%s: not defined for complex arguments", fn);
    o = oc_alloc_cplx((oc_class)ocls, x->r, x->c); oc_copy_dims(o, x);
    for (k = 0; k < n; k++) {
      lb_cx z = cf(lb_c(x->re[k], lb_im(x, k)));
      o->re[k] = z.re;
      o->im[k] = z.im;
    }
    lb_fixcls(o);
    oc_narrow(o);
    return o;
  }
  o = oc_alloc((oc_class)ocls, x->r, x->c); oc_copy_dims(o, x);
  for (k = 0; k < n; k++) o->re[k] = rf(x->re[k]);
  lb_fixcls(o);
  return o;
}

static int lb_dom_neg(double x) { return x < 0; }
static int lb_dom_unit(double x) { return x < -1 || x > 1; }
static int lb_dom_lt1(double x) { return x < 1; }
static int lb_dom_ltm1(double x) { return x < -1; }

static lb_cx lb_cfloor(lb_cx z) { return lb_c(floor(z.re), floor(z.im)); }
static lb_cx lb_cceil(lb_cx z) { return lb_c(ceil(z.re), ceil(z.im)); }
static lb_cx lb_cround(lb_cx z) { return lb_c(round(z.re), round(z.im)); }
static lb_cx lb_cfix(lb_cx z) { return lb_c(trunc(z.re), trunc(z.im)); }
static lb_cx lb_clog2(lb_cx z) { lb_cx l = lb_clog(z); return lb_c(l.re / log(2.0), l.im / log(2.0)); }
static lb_cx lb_clog10(lb_cx z) { lb_cx l = lb_clog(z); return lb_c(l.re / log(10.0), l.im / log(10.0)); }
static lb_cx lb_clog1p(lb_cx z) { return lb_clog(lb_c(1 + z.re, z.im)); }
static lb_cx lb_cexpm1(lb_cx z) { lb_cx e = lb_cexp(z); return lb_c(e.re - 1, e.im); }
static lb_cx lb_csec(lb_cx z) { return lb_cdiv(lb_c(1, 0), lb_ccos(z)); }
static lb_cx lb_ccsc(lb_cx z) { return lb_cdiv(lb_c(1, 0), lb_csin(z)); }
static lb_cx lb_ccot(lb_cx z) { return lb_cdiv(lb_c(1, 0), lb_ctan(z)); }
static lb_cx lb_csign(lb_cx z) { double a = lb_cabs(z); return a == 0 ? lb_c(0, 0) : lb_c(z.re / a, z.im / a); }
static double lb_sign(double x) { return x > 0 ? 1 : x < 0 ? -1 : x == 0 ? 0 : NAN; }
static double lb_sec(double x) { return 1 / cos(x); }
static double lb_csc(double x) { return 1 / sin(x); }
static double lb_cot(double x) { return 1 / tan(x); }
static double lb_log2r(double x) { return log2(x); }
static double lb_gamma(double x) {
  if (x == 0) return signbit(x) ? -INFINITY : INFINITY;
  if (x < 0 && x == floor(x)) return INFINITY;
  if (isinf(x) && x < 0) return NAN;
  return tgamma(x);
}
static double lb_lgamma(double x) {
  if (x < 0 && x == floor(x)) return INFINITY;
  return lgamma(x);
}
static double lb_deg_red(double x, int *quad) {
  /* reduce degrees to [0,360) and report exact quadrant multiple (or -1) */
  double r = fmod(x, 360.0);
  if (r < 0) r += 360.0;
  *quad = (r == floor(r) && fmod(r, 90.0) == 0) ? (int)(r / 90.0) : -1;
  return r;
}
static double lb_sind(double x) {
  int q;
  double r;
  if (!isfinite(x)) return NAN;
  r = lb_deg_red(x, &q);
  if (q >= 0) { static const double v[4] = {0, 1, 0, -1}; return v[q]; }
  return sin(r * LB_PI / 180.0);
}
static double lb_cosd(double x) {
  int q;
  double r;
  if (!isfinite(x)) return NAN;
  r = lb_deg_red(x, &q);
  if (q >= 0) { static const double v[4] = {1, 0, -1, 0}; return v[q]; }
  return cos(r * LB_PI / 180.0);
}
static double lb_tand(double x) {
  int q;
  double r;
  if (!isfinite(x)) return NAN;
  r = lb_deg_red(x, &q);
  if (q >= 0) { static const double v[4] = {0, INFINITY, 0, -INFINITY}; return v[q]; }
  return tan(r * LB_PI / 180.0);
}
static double lb_deg2rad(double x) { return x * LB_PI / 180.0; }
static double lb_rad2deg(double x) { return x * 180.0 / LB_PI; }
static double lb_round(double x) { return round(x); }
static double lb_fix(double x) { return trunc(x); }
static double lb_cbrt(double x) { return cbrt(x); }
static double lb_absr(double x) { return fabs(x); }

#define LB_MAP1(name, rf, cf, dom, keepint)                    \
  OCB(name) {                                                  \
    OC_BI_PROLOGUE;                                            \
    oc_nargchk(#name, nin, 1, 1);                              \
    out[0] = lb_map(#name, in[0], rf, cf, dom, keepint);       \
  }

LB_MAP1(sqrt, sqrt, lb_csqrt, lb_dom_neg, 0)
LB_MAP1(exp, exp, lb_cexp, NULL, 0)
LB_MAP1(expm1, expm1, lb_cexpm1, NULL, 0)
LB_MAP1(log, log, lb_clog, lb_dom_neg, 0)
LB_MAP1(log10, log10, lb_clog10, lb_dom_neg, 0)
LB_MAP1(log1p, log1p, lb_clog1p, lb_dom_ltm1, 0)
LB_MAP1(gamma, lb_gamma, NULL, NULL, 0)
LB_MAP1(lgamma, lb_lgamma, NULL, NULL, 0)
LB_MAP1(gammaln, lb_lgamma, NULL, NULL, 0)
LB_MAP1(erf, erf, NULL, NULL, 0)
LB_MAP1(erfc, erfc, NULL, NULL, 0)
LB_MAP1(sin, sin, lb_csin, NULL, 0)
LB_MAP1(cos, cos, lb_ccos, NULL, 0)
LB_MAP1(tan, tan, lb_ctan, NULL, 0)
LB_MAP1(asin, asin, lb_casin, lb_dom_unit, 0)
LB_MAP1(acos, acos, lb_cacos, lb_dom_unit, 0)
LB_MAP1(atan, atan, lb_catan, NULL, 0)
LB_MAP1(sinh, sinh, lb_csinh, NULL, 0)
LB_MAP1(cosh, cosh, lb_ccosh, NULL, 0)
LB_MAP1(tanh, tanh, lb_ctanh, NULL, 0)
LB_MAP1(asinh, asinh, lb_casinh, NULL, 0)
LB_MAP1(acosh, acosh, lb_cacosh, lb_dom_lt1, 0)
LB_MAP1(atanh, atanh, lb_catanh, lb_dom_unit, 0)
LB_MAP1(sec, lb_sec, lb_csec, NULL, 0)
LB_MAP1(csc, lb_csc, lb_ccsc, NULL, 0)
LB_MAP1(cot, lb_cot, lb_ccot, NULL, 0)
LB_MAP1(sind, lb_sind, NULL, NULL, 0)
LB_MAP1(cosd, lb_cosd, NULL, NULL, 0)
LB_MAP1(tand, lb_tand, NULL, NULL, 0)
LB_MAP1(deg2rad, lb_deg2rad, NULL, NULL, 0)
LB_MAP1(rad2deg, lb_rad2deg, NULL, NULL, 0)
LB_MAP1(floor, floor, lb_cfloor, NULL, 1)
LB_MAP1(ceil, ceil, lb_cceil, NULL, 1)
LB_MAP1(round, lb_round, lb_cround, NULL, 1)
LB_MAP1(fix, lb_fix, lb_cfix, NULL, 1)
LB_MAP1(cbrt, lb_cbrt, NULL, NULL, 0)

OCB(log2) {
  OC_BI_PROLOGUE;
  oc_nargchk("log2", nin, 1, 1);
  if (nout < 2) { out[0] = lb_map("log2", in[0], lb_log2r, lb_clog2, lb_dom_neg, 0); return; }
  {
    OV *x = in[0], *f, *e;
    oc_idx k, n = oc_numel(x);
    lb_req_num(x, "log2");
    f = lb_dmat(x->r, x->c);
    e = lb_dmat(x->r, x->c);
    for (k = 0; k < n; k++) {
      int ex = 0;
      double v = x->re[k];
      if (isfinite(v)) { f->re[k] = frexp(v, &ex); e->re[k] = ex; }
      else { f->re[k] = v; e->re[k] = 0; }
    }
    out[0] = f;
    out[1] = e;
  }
}

OCB(abs) {
  OV *x, *o;
  oc_idx k, n;
  OC_BI_PROLOGUE;
  oc_nargchk("abs", nin, 1, 1);
  x = in[0];
  if (!x->im) { out[0] = lb_map("abs", x, lb_absr, NULL, NULL, 1); return; }
  n = oc_numel(x);
  o = oc_alloc((oc_class)lb_fcls(x->cls), x->r, x->c); oc_copy_dims(o, x);
  for (k = 0; k < n; k++) o->re[k] = hypot(x->re[k], x->im[k]);
  lb_fixcls(o);
  out[0] = o;
}
OCB(sign) {
  OC_BI_PROLOGUE;
  oc_nargchk("sign", nin, 1, 1);
  out[0] = lb_map("sign", in[0], lb_sign, lb_csign, NULL, 1);
}

static OV *lb_angle(OV *x) {
  OV *o;
  oc_idx k, n = oc_numel(x);
  lb_req_num(x, "angle");
  o = oc_alloc((oc_class)lb_fcls(x->cls), x->r, x->c); oc_copy_dims(o, x);
  for (k = 0; k < n; k++) o->re[k] = atan2(lb_im(x, k), x->re[k]);
  lb_fixcls(o);
  return o;
}
OCB(angle) { OC_BI_PROLOGUE; oc_nargchk("angle", nin, 1, 1); out[0] = lb_angle(in[0]); }
OCB(arg) { OC_BI_PROLOGUE; oc_nargchk("arg", nin, 1, 1); out[0] = lb_angle(in[0]); }
OCB(real) { OC_BI_PROLOGUE; oc_nargchk("real", nin, 1, 1); lb_req_num(in[0], "real"); out[0] = oc_real_part(in[0]); }
OCB(imag) { OC_BI_PROLOGUE; oc_nargchk("imag", nin, 1, 1); lb_req_num(in[0], "imag"); out[0] = oc_imag_part(in[0]); }
OCB(conj) {
  OV *o;
  oc_idx k, n;
  OC_BI_PROLOGUE;
  oc_nargchk("conj", nin, 1, 1);
  lb_req_num(in[0], "conj");
  if (!in[0]->im) { out[0] = oc_ref(in[0]); return; }
  o = oc_copy(in[0]);
  n = oc_numel(o);
  for (k = 0; k < n; k++) o->im[k] = -o->im[k];
  out[0] = o;
}

/* broadcasting check: result dims or error */
static void lb_bdims(const char *fn, const OV *a, const OV *b, oc_idx *r, oc_idx *c) {
  if ((a->r == b->r || a->r == 1 || b->r == 1) && (a->c == b->c || a->c == 1 || b->c == 1)) {
    *r = (a->r == 1) ? b->r : a->r;
    *c = (a->c == 1) ? b->c : a->c;
    if (a->r == 1 && b->r == 1) *r = 1;
    if (a->c == 1 && b->c == 1) *c = 1;
    return;
  }
  oc_error("%s: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)", fn, (long long)a->r,
           (long long)a->c, (long long)b->r, (long long)b->c);
}
static oc_idx lb_bix(const OV *x, oc_idx i, oc_idx j) {
  return (x->r == 1 ? 0 : i) + (x->c == 1 ? 0 : j) * x->r;
}

typedef double (*lb_rf2)(double, double);
/* outmode: 0 = arithmetic class rules, 1 = logical result, 2 = double result */
static OV *lb_map2(const char *fn, OV *a, OV *b, lb_rf2 f, int outmode) {
  oc_idx r, c, i, j;
  int cls;
  OV *o;
  lb_req_num(a, fn);
  lb_req_num(b, fn);
  if (a->im || b->im) oc_error("%s: not defined for complex numbers", fn);
  {
    oc_idx D[OC_MAXDIMS];
    OV *ea = a, *eb = b;
    int nd = oc_bcast_nd(fn, &ea, &eb, D);
    if (nd) {
      o = lb_map2(fn, ea, eb, f, outmode);
      oc_unref(ea);
      oc_unref(eb);
      oc_set_dims(o, nd, D);
      return o;
    }
  }
  lb_bdims(fn, a, b, &r, &c);
  cls = outmode == 1 ? OC_LOGICAL : outmode == 2 ? OC_DOUBLE : lb_rescls(a, b);
  if (oc_isint_cls(a->cls) && oc_isint_cls(b->cls) && a->cls != b->cls && outmode == 0)
    oc_error("binary operator '%s' not implemented for '%s matrix' by '%s matrix' operations", fn,
             oc_class_name(a->cls), oc_class_name(b->cls));
  o = oc_alloc((oc_class)cls, r, c);
  for (j = 0; j < c; j++)
    for (i = 0; i < r; i++) o->re[i + j * r] = f(a->re[lb_bix(a, i, j)], b->re[lb_bix(b, i, j)]);
  if (outmode == 0) lb_fixcls(o);
  return o;
}

static double lb_mod(double x, double y) {
  double r;
  if (y == 0) return x;
  if (!isfinite(x) || isnan(y)) return NAN;
  if (isinf(y)) return (x == 0 || (x > 0) == (y > 0)) ? x : y;
  {
    double q = x / y;
    if (y != round(y) && fabs((q - round(q)) / round(q)) < DBL_EPSILON) return 0;
    r = x - y * floor(q);
  }
  if (r != 0 && ((r < 0) != (y < 0))) r += y;
  if (fabs(r) >= fabs(y)) r = 0;
  return r;
}
static double lb_rem(double x, double y) {
  double r;
  if (y == 0) return x;
  if (!isfinite(x) || isnan(y)) return NAN;
  if (isinf(y)) return x;
  {
    double q = x / y;
    if (y != round(y) && fabs((q - round(q)) / round(q)) < DBL_EPSILON) return 0;
    r = x - y * trunc(q);
  }
  if (r != 0 && ((r < 0) != (x < 0))) r -= y;
  return r;
}
static double lb_hypot2(double a, double b) { return hypot(a, b); }
static double lb_atan2(double a, double b) { return atan2(a, b); }

OCB(atan2) { OC_BI_PROLOGUE; oc_nargchk("atan2", nin, 2, 2); out[0] = lb_map2("atan2", in[0], in[1], lb_atan2, 0); if (oc_isint_cls(out[0]->cls)) { OV *t = oc_convert(out[0], OC_DOUBLE); oc_unref(out[0]); out[0] = t; } }
OCB(hypot) { OC_BI_PROLOGUE; oc_nargchk("hypot", nin, 2, 2); out[0] = lb_map2("hypot", in[0], in[1], lb_hypot2, 0); }

static OV *lb_intop(const char *fn, OV *a, OV *b, lb_rf2 f) {
  /* integer-class operands are computed exactly on their (integer) values */
  return lb_map2(fn, a, b, f, 0);
}
OCB(mod) { OC_BI_PROLOGUE; oc_nargchk("mod", nin, 2, 2); out[0] = lb_intop("mod", in[0], in[1], lb_mod); }
OCB(rem) { OC_BI_PROLOGUE; oc_nargchk("rem", nin, 2, 2); out[0] = lb_intop("rem", in[0], in[1], lb_rem); }

static double lb_div_fix(double a, double b) { return trunc(a / b); }
static double lb_div_round(double a, double b) { return round(a / b); }
static double lb_div_floor(double a, double b) { return floor(a / b); }
static double lb_div_ceil(double a, double b) { return ceil(a / b); }
OCB(idivide) {
  lb_rf2 f = lb_div_fix;
  OC_BI_PROLOGUE;
  oc_nargchk("idivide", nin, 2, 3);
  if (!oc_isint_cls(in[0]->cls) && !oc_isint_cls(in[1]->cls))
    oc_error("idivide: at least one input (A or B) must be an integer type");
  if (nin == 3) {
    if (lb_isopt(in[2], "fix")) f = lb_div_fix;
    else if (lb_isopt(in[2], "round")) f = lb_div_round;
    else if (lb_isopt(in[2], "floor")) f = lb_div_floor;
    else if (lb_isopt(in[2], "ceil")) f = lb_div_ceil;
    else oc_error("idivide: unrecognized rounding type \"%s\"", oc_to_cstr(in[2]));
  }
  out[0] = lb_map2("idivide", in[0], in[1], f, 0);
}

/* operator function forms */
static OV *lb_fold(int op, int nin, OV **in, const char *fn) {
  OV *acc;
  int k;
  if (nin < 2) oc_error("Invalid call to %s", fn);
  acc = oc_binary(op, in[0], in[1]);
  for (k = 2; k < nin; k++) {
    OV *t = oc_binary(op, acc, in[k]);
    oc_unref(acc);
    acc = t;
  }
  return acc;
}
OCB(power) { OC_BI_PROLOGUE; oc_nargchk("power", nin, 2, 2); out[0] = oc_binary(OC_OP_EPOW, in[0], in[1]); }
OCB(mpower) { OC_BI_PROLOGUE; oc_nargchk("mpower", nin, 2, 2); out[0] = oc_binary(OC_OP_POW, in[0], in[1]); }
OCB(times) { OC_BI_PROLOGUE; out[0] = lb_fold(OC_OP_EMUL, nin, in, "times"); }
OCB(mtimes) { OC_BI_PROLOGUE; out[0] = lb_fold(OC_OP_MUL, nin, in, "mtimes"); }
OCB(plus) { OC_BI_PROLOGUE; out[0] = lb_fold(OC_OP_ADD, nin, in, "plus"); }
OCB(minus) { OC_BI_PROLOGUE; oc_nargchk("minus", nin, 2, 2); out[0] = oc_binary(OC_OP_SUB, in[0], in[1]); }
OCB(rdivide) { OC_BI_PROLOGUE; oc_nargchk("rdivide", nin, 2, 2); out[0] = oc_binary(OC_OP_EDIV, in[0], in[1]); }
OCB(ldivide) { OC_BI_PROLOGUE; oc_nargchk("ldivide", nin, 2, 2); out[0] = oc_binary(OC_OP_ELDIV, in[0], in[1]); }
OCB(mrdivide) { OC_BI_PROLOGUE; oc_nargchk("mrdivide", nin, 2, 2); out[0] = oc_binary(OC_OP_DIV, in[0], in[1]); }
OCB(mldivide) { OC_BI_PROLOGUE; oc_nargchk("mldivide", nin, 2, 2); out[0] = oc_binary(OC_OP_LDIV, in[0], in[1]); }
OCB(uminus) { OC_BI_PROLOGUE; oc_nargchk("uminus", nin, 1, 1); out[0] = oc_unary(OC_OP_NEG, in[0]); }
OCB(uplus) { OC_BI_PROLOGUE; oc_nargchk("uplus", nin, 1, 1); out[0] = oc_unary(OC_OP_UPLUS, in[0]); }
OCB(not) { OC_BI_PROLOGUE; oc_nargchk("not", nin, 1, 1); out[0] = oc_unary(OC_OP_NOT, in[0]); }
OCB(and) { OC_BI_PROLOGUE; out[0] = lb_fold(OC_OP_AND, nin, in, "and"); }
OCB(or) { OC_BI_PROLOGUE; out[0] = lb_fold(OC_OP_OR, nin, in, "or"); }
static double lb_xor2(double a, double b) {
  if (isnan(a) || isnan(b)) oc_error("logical: NaN can't be converted to logical value");
  return (double)((a != 0) != (b != 0));
}
OCB(xor) {
  OV *acc;
  int k;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to xor");
  acc = lb_map2("xor", in[0], in[1], lb_xor2, 1);
  for (k = 2; k < nin; k++) {
    OV *t = lb_map2("xor", acc, in[k], lb_xor2, 1);
    oc_unref(acc);
    acc = t;
  }
  out[0] = acc;
}
OCB(eq) { OC_BI_PROLOGUE; oc_nargchk("eq", nin, 2, 2); out[0] = oc_binary(OC_OP_EQ, in[0], in[1]); }
OCB(ne) { OC_BI_PROLOGUE; oc_nargchk("ne", nin, 2, 2); out[0] = oc_binary(OC_OP_NE, in[0], in[1]); }
OCB(lt) { OC_BI_PROLOGUE; oc_nargchk("lt", nin, 2, 2); out[0] = oc_binary(OC_OP_LT, in[0], in[1]); }
OCB(le) { OC_BI_PROLOGUE; oc_nargchk("le", nin, 2, 2); out[0] = oc_binary(OC_OP_LE, in[0], in[1]); }
OCB(gt) { OC_BI_PROLOGUE; oc_nargchk("gt", nin, 2, 2); out[0] = oc_binary(OC_OP_GT, in[0], in[1]); }
OCB(ge) { OC_BI_PROLOGUE; oc_nargchk("ge", nin, 2, 2); out[0] = oc_binary(OC_OP_GE, in[0], in[1]); }
OCB(transpose) { OC_BI_PROLOGUE; oc_nargchk("transpose", nin, 1, 1); out[0] = oc_unary(OC_OP_TRANSPOSE, in[0]); }
OCB(ctranspose) { OC_BI_PROLOGUE; oc_nargchk("ctranspose", nin, 1, 1); out[0] = oc_unary(OC_OP_CTRANSPOSE, in[0]); }

OCB(complex) {
  OV *a, *b, *o;
  oc_idx r, c, i, j;
  OC_BI_PROLOGUE;
  oc_nargchk("complex", nin, 1, 2);
  a = in[0];
  lb_req_num(a, "complex");
  if (nin == 1) {
    oc_idx k, n = oc_numel(a);
    if (a->im) { out[0] = oc_ref(a); return; }
    o = oc_alloc_cplx((oc_class)lb_fcls(a->cls), a->r, a->c); oc_copy_dims(o, a);
    for (k = 0; k < n; k++) o->re[k] = a->re[k];
    out[0] = o;
    return;
  }
  b = in[1];
  lb_req_num(b, "complex");
  if (a->im || b->im) oc_error("complex: invalid conversion");
  {
    oc_idx D[OC_MAXDIMS];
    OV *ea = a, *eb = b, *t[2];
    int nd = oc_bcast_nd("complex", &ea, &eb, D);
    if (nd) {
      t[0] = ea;
      t[1] = eb;
      oc_bi_complex(NULL, 2, t, 1, out);
      oc_unref(ea);
      oc_unref(eb);
      oc_set_dims(out[0], nd, D);
      return;
    }
  }
  lb_bdims("complex", a, b, &r, &c);
  o = oc_alloc_cplx((oc_class)((a->cls == OC_SINGLE || b->cls == OC_SINGLE) ? OC_SINGLE : OC_DOUBLE), r, c);
  for (j = 0; j < c; j++)
    for (i = 0; i < r; i++) {
      o->re[i + j * r] = a->re[lb_bix(a, i, j)];
      o->im[i + j * r] = b->re[lb_bix(b, i, j)];
    }
  out[0] = o; /* deliberately not narrowed: complex(1,0) stays complex */
}
OCB(isreal) { OC_BI_PROLOGUE; oc_nargchk("isreal", nin, 1, 1); out[0] = oc_logical(oc_hasdata_cls(in[0]->cls) && !in[0]->im); }
OCB(iscomplex) { OC_BI_PROLOGUE; oc_nargchk("iscomplex", nin, 1, 1); out[0] = oc_logical(oc_hasdata_cls(in[0]->cls) && in[0]->im != NULL); }

static OV *lb_pred(const char *fn, OV *x, int which) {
  OV *o;
  oc_idx k, n;
  if (!oc_hasdata_cls(x->cls)) oc_error("%s: wrong type argument '%s'", fn, x->cls == OC_CELL ? "cell array" : oc_class_name(x->cls));
  n = oc_numel(x);
  o = oc_alloc(OC_LOGICAL, x->r, x->c); oc_copy_dims(o, x);
  for (k = 0; k < n; k++) {
    double re = x->re[k], im = lb_im(x, k);
    int v;
    if (which == 0) v = isnan(re) || isnan(im);
    else if (which == 1) v = isinf(re) || isinf(im);
    else v = isfinite(re) && isfinite(im);
    o->re[k] = v;
  }
  return o;
}
OCB(isnan) { OC_BI_PROLOGUE; oc_nargchk("isnan", nin, 1, 1); out[0] = lb_pred("isnan", in[0], 0); }
OCB(isinf) { OC_BI_PROLOGUE; oc_nargchk("isinf", nin, 1, 1); out[0] = lb_pred("isinf", in[0], 1); }
OCB(isfinite) { OC_BI_PROLOGUE; oc_nargchk("isfinite", nin, 1, 1); out[0] = lb_pred("isfinite", in[0], 2); }

static double lb_gcd2(double a, double b) {
  if (!lb_isint(a) || !lb_isint(b)) oc_error("gcd: all values must be integers");
  a = fabs(a);
  b = fabs(b);
  while (b != 0) { double t = fmod(a, b); a = b; b = t; }
  return a;
}
static double lb_lcm2(double a, double b) {
  double g;
  if (!lb_isint(a) || !lb_isint(b)) oc_error("lcm: all arguments must be integer");
  if (a == 0 || b == 0) return 0;
  g = lb_gcd2(a, b);
  return fabs(a / g * b);
}
OCB(gcd) {
  OV *acc;
  int k;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to gcd");
  acc = lb_map2("gcd", in[0], in[1], lb_gcd2, 0);
  for (k = 2; k < nin; k++) { OV *t = lb_map2("gcd", acc, in[k], lb_gcd2, 0); oc_unref(acc); acc = t; }
  out[0] = acc;
}
OCB(lcm) {
  OV *acc;
  int k;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to lcm");
  acc = lb_map2("lcm", in[0], in[1], lb_lcm2, 0);
  for (k = 2; k < nin; k++) { OV *t = lb_map2("lcm", acc, in[k], lb_lcm2, 0); oc_unref(acc); acc = t; }
  out[0] = acc;
}

OCB(primes) {
  double nd;
  oc_idx n, k, cnt = 0, i;
  char *sieve;
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("primes", nin, 1, 1);
  nd = lb_scal(in[0], "primes");
  if (nd < 2 || isnan(nd)) { out[0] = lb_dmat(1, 0); return; }
  if (nd > 4e9) oc_error("primes: N is too large");
  n = (oc_idx)floor(nd);
  sieve = (char *)oc_calloc((size_t)n + 1, 1);
  for (i = 2; i * i <= n; i++)
    if (!sieve[i])
      for (k = i * i; k <= n; k += i) sieve[k] = 1;
  for (i = 2; i <= n; i++) if (!sieve[i]) cnt++;
  o = oc_alloc((oc_class)(oc_isint_cls(in[0]->cls) || in[0]->cls == OC_SINGLE ? in[0]->cls : OC_DOUBLE), 1, cnt);
  cnt = 0;
  for (i = 2; i <= n; i++) if (!sieve[i]) o->re[cnt++] = (double)i;
  free(sieve);
  out[0] = o;
}

static int lb_isprime1(double x) {
  double d, lim;
  if (x < 2) return 0;
  if (x < 4) return 1;
  if (fmod(x, 2) == 0 || fmod(x, 3) == 0) return 0;
  lim = floor(sqrt(x));
  for (d = 5; d <= lim; d += 6)
    if (fmod(x, d) == 0 || fmod(x, d + 2) == 0) return 0;
  return 1;
}
OCB(isprime) {
  OV *x, *o;
  oc_idx k, n;
  OC_BI_PROLOGUE;
  oc_nargchk("isprime", nin, 1, 1);
  x = in[0];
  lb_req_num(x, "isprime");
  n = oc_numel(x);
  o = oc_alloc(OC_LOGICAL, x->r, x->c); oc_copy_dims(o, x);
  for (k = 0; k < n; k++) {
    double v = x->re[k];
    if (!lb_isint(v) || lb_im(x, k) != 0) oc_error("isprime: X contains non-integer entries");
    o->re[k] = lb_isprime1(fabs(v));
  }
  out[0] = o;
}

OCB(factor) {
  double q, d;
  double *f;
  oc_idx nf = 0, cap = 64;
  OC_BI_PROLOGUE;
  oc_nargchk("factor", nin, 1, 1);
  q = lb_scal(in[0], "factor");
  if (!lb_isint(q) || q < 0) oc_error("factor: Q must be a real non-negative integer");
  f = (double *)oc_malloc((size_t)cap * sizeof(double));
  if (q < 4) f[nf++] = q;
  else {
    for (d = 2; d * d <= q; d += (d == 2 ? 1 : 2)) {
      while (fmod(q, d) == 0) {
        if (nf == cap) { cap *= 2; f = (double *)oc_realloc(f, (size_t)cap * sizeof(double)); }
        f[nf++] = d;
        q /= d;
      }
    }
    if (q > 1) {
      if (nf == cap) { cap *= 2; f = (double *)oc_realloc(f, (size_t)cap * sizeof(double)); }
      f[nf++] = q;
    }
  }
  if (nout < 2) out[0] = lb_row_from(f, nf);
  else {
    oc_idx k, nu = 0;
    double *p = (double *)oc_malloc((size_t)nf * sizeof(double)), *c = (double *)oc_malloc((size_t)nf * sizeof(double));
    for (k = 0; k < nf; k++) {
      if (nu > 0 && p[nu - 1] == f[k]) c[nu - 1]++;
      else { p[nu] = f[k]; c[nu] = 1; nu++; }
    }
    out[0] = lb_row_from(p, nu);
    out[1] = lb_row_from(c, nu);
    free(p);
    free(c);
  }
  free(f);
}

static double lb_nthroot2(double x, double n) {
  double y;
  if (n == 0 || n != floor(n)) oc_error("nthroot: N must be a nonzero integer");
  if (x < 0 && fmod(n, 2) == 0) oc_error("nthroot: N must be an odd integer if X contains negative values");
  if (n == 1) return x;
  if (n == -1) return 1 / x;
  if (x == 0) return n > 0 ? 0 : INFINITY;
  if (isinf(x)) return n > 0 ? x : (x > 0 ? 0 : -0.0);
  y = x < 0 ? -pow(-x, 1 / n) : pow(x, 1 / n);
  if (n > 0 && isfinite(y) && y != 0) {
    /* one Newton correction step, as Octave does */
    double yn = pow(y, n);
    y = y - (yn - x) / (n * yn / y);
  }
  return y;
}
OCB(nthroot) {
  OC_BI_PROLOGUE;
  oc_nargchk("nthroot", nin, 2, 2);
  if (oc_numel(in[1]) != 1) oc_error("nthroot: N must be a nonzero scalar");
  out[0] = lb_map2("nthroot", in[0], in[1], lb_nthroot2, 2);
}

static uint64_t lb_u64(double v, const char *fn) {
  if (!(v >= 0) || v != floor(v)) oc_error("%s: inputs must be non-negative integers", fn);
  if (v >= 18446744073709551616.0) return UINT64_MAX;
  return (uint64_t)v;
}
static double lb_band(double a, double b) { return (double)(lb_u64(a, "bitand") & lb_u64(b, "bitand")); }
static double lb_bor(double a, double b) { return (double)(lb_u64(a, "bitor") | lb_u64(b, "bitor")); }
static double lb_bxor(double a, double b) { return (double)(lb_u64(a, "bitxor") ^ lb_u64(b, "bitxor")); }
static OV *lb_bitop(const char *fn, OV *a, OV *b, lb_rf2 f) {
  OV *o = lb_map2(fn, a, b, f, 0);
  return o;
}
OCB(bitand) { OC_BI_PROLOGUE; oc_nargchk("bitand", nin, 2, 2); out[0] = lb_bitop("bitand", in[0], in[1], lb_band); }
OCB(bitor) { OC_BI_PROLOGUE; oc_nargchk("bitor", nin, 2, 2); out[0] = lb_bitop("bitor", in[0], in[1], lb_bor); }
OCB(bitxor) { OC_BI_PROLOGUE; oc_nargchk("bitxor", nin, 2, 2); out[0] = lb_bitop("bitxor", in[0], in[1], lb_bxor); }
static double lb_bshift(double a, double n) {
  if (n >= 0) return a * ldexp(1.0, (int)n);
  return floor(a / ldexp(1.0, (int)-n));
}
OCB(bitshift) {
  OV *o;
  OC_BI_PROLOGUE;
  oc_nargchk("bitshift", nin, 2, 3);
  o = lb_map2("bitshift", in[0], in[1], lb_bshift, 0);
  if (oc_isint_cls(o->cls)) {
    /* wrap into the class width like Octave's masking of shifted-out bits */
    oc_idx k, n = oc_numel(o);
    double lim = oc_intmax(o->cls);
    for (k = 0; k < n; k++)
      if (o->re[k] > lim) o->re[k] = fmod(o->re[k], lim + 1);
  } else {
    oc_idx k, n = oc_numel(o);
    for (k = 0; k < n; k++) o->re[k] = fmod(o->re[k], 9007199254740992.0);
  }
  out[0] = o;
}

static double lb_factorial1(double n) {
  if (!(n >= 0) || n != floor(n)) oc_error("factorial: all N must be real non-negative integers");
  if (n > 170) return INFINITY;
  return round(tgamma(n + 1));
}
OCB(factorial) {
  OC_BI_PROLOGUE;
  oc_nargchk("factorial", nin, 1, 1);
  out[0] = lb_map("factorial", in[0], lb_factorial1, NULL, NULL, 0);
}

static double lb_binom(double n, double k) {
  double r = 1, i;
  if (k > n - k) k = n - k;
  for (i = 1; i <= k; i++) r = r * (n - k + i) / i;
  return round(r);
}
OCB(nchoosek) {
  OV *nv;
  double k;
  OC_BI_PROLOGUE;
  oc_nargchk("nchoosek", nin, 2, 2);
  nv = in[0];
  lb_req_num(nv, "nchoosek");
  k = lb_scal(in[1], "nchoosek");
  if (!(k >= 0) || k != floor(k)) oc_error("nchoosek: K must be an integer >= 0");
  if (oc_numel(nv) == 1) {
    double n = nv->re[0];
    if (!(n >= 0) || n != floor(n)) oc_error("nchoosek: N must be a non-negative integer");
    if (k > n) oc_error("nchoosek: K must be between 0 and N");
    out[0] = oc_typed_scalar((oc_class)(oc_isint_cls(nv->cls) ? nv->cls : OC_DOUBLE), lb_binom(n, k));
  } else {
    oc_idx n = oc_numel(nv), kk = (oc_idx)k, rows, r, i;
    oc_idx *idx;
    OV *o;
    if (kk > n) { out[0] = oc_alloc((oc_class)nv->cls, 0, kk); return; }
    rows = (oc_idx)lb_binom((double)n, (double)kk);
    o = oc_alloc((oc_class)nv->cls, rows, kk);
    idx = (oc_idx *)oc_malloc((size_t)(kk > 0 ? kk : 1) * sizeof(oc_idx));
    for (i = 0; i < kk; i++) idx[i] = i;
    for (r = 0; r < rows; r++) {
      for (i = 0; i < kk; i++) o->re[r + i * rows] = nv->re[idx[i]];
      /* next combination in lexicographic order */
      i = kk - 1;
      while (i >= 0 && idx[i] == n - kk + i) i--;
      if (i < 0) break;
      idx[i]++;
      for (i = i + 1; i < kk; i++) idx[i] = idx[i - 1] + 1;
    }
    free(idx);
    out[0] = o;
  }
}

/* ------------------------------------------------------------------ */
/* Reductions                                                          */
/* ------------------------------------------------------------------ */
/* Parse (x, dim, trailing string options) for sum-like reductions. */
static int lb_red_args(const char *fn, int nin, OV **in, int *dim, int *outdouble) {
  int k, explicit_dim = 0;
  *outdouble = 0;
  for (k = nin - 1; k >= 1 && in[k]->cls == OC_CHAR; k--) {
    if (lb_isopt(in[k], "double")) *outdouble = 1;
    else if (lb_isopt(in[k], "native") || lb_isopt(in[k], "extra") || lb_isopt(in[k], "default")) { }
    else if (lb_isopt(in[k], "all")) { *dim = -1; explicit_dim = 1; }
    else oc_error("%s: unrecognized type argument '%s'", fn, oc_to_cstr(in[k]));
    nin = k;
  }
  if (nin >= 2 && !explicit_dim) {
    *dim = lb_getdim(in[1], fn);
    explicit_dim = 1;
  }
  return explicit_dim;
}

/* treat 0x0 as 0x1 for reductions without an explicit dimension */
static int lb_red_dim(const OV *x, int dim, int explicit_dim, oc_idx *r, oc_idx *c) {
  *r = x->r;
  *c = x->c;
  if (!explicit_dim) {
    if (x->r == 0 && x->c == 0) *c = 1;
    if (oc_ndims(x) > 2) return lb_defdim(x);
    return (*r != 1) ? 1 : 2;
  }
  return dim;
}

/* Slices of an N-D array along dimension dim (1-based): slice s has n elements
 * at base + k*stride, base = (s % stride) + (s / stride) * stride * n; there are
 * m slices. od gets the dims with the reduced one set to 1 (or 0 when empty_zero
 * and the dimension is empty). r and c override a 2-D shape (0x0 -> 0x1). */
typedef struct {
  oc_idx n, m, stride;
  int nd;
  oc_idx od[OC_MAXDIMS];
} lb_slicer;
static void lb_slicer_init(lb_slicer *S, const OV *x, int dim, oc_idx r, oc_idx c, int empty_zero) {
  oc_idx d[OC_MAXDIMS], before = 1, after = 1;
  int nd = oc_get_dims(x, d), k;
  if (nd == 2) {
    d[0] = r;
    d[1] = c;
  }
  if (dim > OC_MAXDIMS) dim = OC_MAXDIMS;
  for (k = 0; k < dim - 1; k++) before *= d[k];
  for (k = dim; k < nd; k++) after *= d[k];
  S->n = dim <= nd ? d[dim - 1] : 1;
  S->stride = before;
  S->m = before * after;
  S->nd = nd > dim ? nd : dim;
  for (k = 0; k < S->nd; k++) S->od[k] = d[k];
  S->od[dim - 1] = (empty_zero && S->n == 0) ? 0 : 1;
  if (empty_zero && S->n == 0) S->m = 0;
}
static oc_idx lb_slice_base(const lb_slicer *S, oc_idx s) {
  return S->stride ? (s % S->stride) + (s / S->stride) * S->stride * S->n : 0;
}

enum { LB_SUM, LB_PROD, LB_ANY, LB_ALL, LB_SUMSQ };

static OV *lb_reduce(const char *fn, OV *x, int op, int dim, int explicit_dim, int outdouble) {
  oc_idx r, c, n, m, stride, s, k;
  int cls, cplx;
  OV *o;
  lb_req_num(x, fn);
  if (dim == -1) {
    OV *v = oc_reshape(x, oc_numel(x), 1);
    o = lb_reduce(fn, v, op, 1, 1, outdouble);
    oc_unref(v);
    return o;
  }
  dim = lb_red_dim(x, dim, explicit_dim, &r, &c);
  if (op == LB_ANY || op == LB_ALL) cls = OC_LOGICAL;
  else if (outdouble) cls = OC_DOUBLE;
  else if (oc_isint_cls(x->cls)) cls = x->cls;
  else if (x->cls == OC_SINGLE) cls = OC_SINGLE;
  else cls = OC_DOUBLE;
  cplx = x->im != NULL && (op == LB_SUM || op == LB_PROD);
  {
    lb_slicer S;
    lb_slicer_init(&S, x, dim, r, c, 0);
    n = S.n;
    m = S.m;
    stride = S.stride;
    o = oc_alloc_nd((oc_class)cls, S.nd, S.od);
    if (cplx) oc_make_complex(o);
  }
  for (s = 0; s < m; s++) {
    oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0;
    double acc = (op == LB_PROD || op == LB_ALL) ? 1 : 0, acci = 0;
    for (k = 0; k < n; k++) {
      oc_idx p = base + k * stride;
      double v = x->re[p], vi = lb_im(x, p);
      switch (op) {
        case LB_SUM: acc += v; acci += vi; break;
        case LB_SUMSQ: acc += v * v + vi * vi; break;
        case LB_PROD:
          if (cplx) { double t = acc * v - acci * vi; acci = acc * vi + acci * v; acc = t; }
          else acc *= v;
          break;
        case LB_ANY: if (v != 0 || vi != 0) acc = 1; break;
        case LB_ALL: if (v == 0 && vi == 0) acc = 0; break;
      }
    }
    o->re[s] = acc;
    if (cplx) o->im[s] = acci;
  }
  lb_fixcls(o);
  if (cplx) oc_narrow(o);
  return o;
}

static void lb_redbi(const char *fn, int op, int nin, OV **in, OV **out) {
  int dim = 1, od, ex;
  if (nin < 1) oc_error("Invalid call to %s", fn);
  ex = lb_red_args(fn, nin, in, &dim, &od);
  out[0] = lb_reduce(fn, in[0], op, dim, ex, od);
}
OCB(sum) { OC_BI_PROLOGUE; lb_redbi("sum", LB_SUM, nin, in, out); }
OCB(prod) { OC_BI_PROLOGUE; lb_redbi("prod", LB_PROD, nin, in, out); }
OCB(any) {
  OC_BI_PROLOGUE;
  oc_nargchk("any", nin, 1, 2);
  if (nin == 1 && (in[0]->r == 1 || in[0]->c == 1)) { OV *v = oc_reshape(in[0], oc_numel(in[0]), 1); out[0] = lb_reduce("any", v, LB_ANY, 1, 1, 0); oc_unref(v); return; }
  lb_redbi("any", LB_ANY, nin, in, out);
}
OCB(all) {
  OC_BI_PROLOGUE;
  oc_nargchk("all", nin, 1, 2);
  if (nin == 1 && (in[0]->r == 1 || in[0]->c == 1)) { OV *v = oc_reshape(in[0], oc_numel(in[0]), 1); out[0] = lb_reduce("all", v, LB_ALL, 1, 1, 0); oc_unref(v); return; }
  lb_redbi("all", LB_ALL, nin, in, out);
}

static void lb_cumop(const char *fn, int isprod, int nin, OV **in, OV **out) {
  OV *x, *o;
  int dim;
  oc_idx n, m, stride, s, k;
  oc_nargchk(fn, nin, 1, 2);
  x = in[0];
  lb_req_num(x, fn);
  dim = nin > 1 ? lb_getdim(in[1], fn) : lb_defdim(x);
  o = oc_alloc_cplx((oc_class)(oc_isint_cls(x->cls) || x->cls == OC_SINGLE ? x->cls : OC_DOUBLE), x->r, x->c); oc_copy_dims(o, x);
  {
    lb_slicer S;
    lb_slicer_init(&S, x, dim, x->r, x->c, 0);
    n = S.n;
    m = S.m;
    stride = S.stride;
  }
  for (s = 0; s < m; s++) {
    oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0;
    double a = isprod, ai = 0;
    for (k = 0; k < n; k++) {
      oc_idx p = base + k * stride;
      double v = x->re[p], vi = lb_im(x, p);
      if (isprod) { double t = a * v - ai * vi; ai = a * vi + ai * v; a = t; }
      else { a += v; ai += vi; }
      o->re[p] = a;
      o->im[p] = ai;
    }
  }
  lb_fixcls(o);
  oc_narrow(o);
  out[0] = o;
}
OCB(cumsum) { OC_BI_PROLOGUE; lb_cumop("cumsum", 0, nin, in, out); }
OCB(cumprod) { OC_BI_PROLOGUE; lb_cumop("cumprod", 1, nin, in, out); }

/* comparison key for min/max: magnitude for complex values */
static int lb_better(int ismax, double v, double vi, double b, double bi, int cplx) {
  if (cplx) {
    double av = hypot(v, vi), ab = hypot(b, bi);
    if (av != ab) return ismax ? av > ab : av < ab;
    return ismax ? atan2(vi, v) > atan2(bi, b) : atan2(vi, v) < atan2(bi, b);
  }
  return ismax ? v > b : v < b;
}

static void lb_minmax(int ismax, int nin, OV **in, int nout, OV **out) {
  const char *fn = ismax ? "max" : "min";
  OV *x;
  int dim, cls, cplx;
  oc_nargchk(fn, nin, 1, 3);
  if (nin == 2 || (nin == 3 && !oc_isempty(in[1]))) {
    /* elementwise max(a, b) */
    OV *a = in[0], *b = in[1], *o;
    oc_idx r, c, i, j;
    if (nin == 3) oc_error("%s: DIM must be a valid dimension", fn);
    if (nout > 1) oc_error("%s: number of output arguments must be 1 when called with two input arguments", fn);
    lb_req_num(a, fn);
    lb_req_num(b, fn);
    {
      oc_idx D[OC_MAXDIMS];
      OV *ea = a, *eb = b, *t[2];
      int nd = oc_bcast_nd(fn, &ea, &eb, D);
      if (nd) {
        t[0] = ea;
        t[1] = eb;
        lb_minmax(ismax, 2, t, 1, out);
        oc_unref(ea);
        oc_unref(eb);
        oc_set_dims(out[0], nd, D);
        return;
      }
    }
    lb_bdims(fn, a, b, &r, &c);
    cls = lb_rescls(a, b);
    cplx = a->im || b->im;
    o = cplx ? oc_alloc_cplx((oc_class)cls, r, c) : oc_alloc((oc_class)cls, r, c);
    for (j = 0; j < c; j++)
      for (i = 0; i < r; i++) {
        oc_idx pa = lb_bix(a, i, j), pb = lb_bix(b, i, j), d = i + j * r;
        double av = a->re[pa], ai = lb_im(a, pa), bv = b->re[pb], bi = lb_im(b, pb);
        int takeb;
        if (isnan(av)) takeb = 1;
        else if (isnan(bv)) takeb = 0;
        else takeb = lb_better(ismax, bv, bi, av, ai, cplx);
        o->re[d] = takeb ? bv : av;
        if (cplx) o->im[d] = takeb ? bi : ai;
      }
    lb_fixcls(o);
    if (cplx) oc_narrow(o);
    out[0] = o;
    return;
  }
  x = in[0];
  lb_req_num(x, fn);
  dim = nin == 3 ? lb_getdim(in[2], fn) : lb_defdim(x);
  cls = (oc_isint_cls(x->cls) || x->cls == OC_SINGLE) ? x->cls : OC_DOUBLE;
  cplx = x->im != NULL;
  if (x->r == 0 && x->c == 0 && nin < 3) {
    out[0] = oc_alloc((oc_class)cls, 0, 0);
    if (nout > 1) out[1] = lb_dmat(0, 0);
    return;
  }
  {
    oc_idx n, m, stride, s, k, rr, rc;
    OV *o, *ix;
    lb_slicer S;
    lb_slicer_init(&S, x, dim, x->r, x->c, 1);
    n = S.n;
    m = S.m;
    stride = S.stride;
    o = oc_alloc_nd((oc_class)cls, S.nd, S.od);
    if (cplx) oc_make_complex(o);
    ix = oc_alloc_nd(OC_DOUBLE, S.nd, S.od);
    rr = o->r;
    rc = o->c;
    (void)rr;
    (void)rc;
    for (s = 0; s < m; s++) {
      oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0, best = -1;
      double bv = NAN, bi = 0;
      for (k = 0; k < n; k++) {
        oc_idx p = base + k * stride;
        double v = x->re[p], vi = lb_im(x, p);
        if (isnan(v) || isnan(vi)) continue;
        if (best < 0 || lb_better(ismax, v, vi, bv, bi, cplx)) { best = k; bv = v; bi = vi; }
      }
      if (best < 0) { best = 0; bv = NAN; bi = 0; }
      o->re[s] = bv;
      if (cplx) o->im[s] = bi;
      ix->re[s] = (double)(best + 1);
    }
    if (cplx) oc_narrow(o);
    out[0] = o;
    if (nout > 1) out[1] = ix;
    else oc_unref(ix);
  }
}
OCB(max) { OC_BI_PROLOGUE; lb_minmax(1, nin, in, nout, out); }
OCB(min) { OC_BI_PROLOGUE; lb_minmax(0, nin, in, nout, out); }

static void lb_cumminmax(int ismax, int nin, OV **in, int nout, OV **out) {
  const char *fn = ismax ? "cummax" : "cummin";
  OV *x, *o, *ix;
  int dim;
  oc_idx n, m, stride, s, k;
  oc_nargchk(fn, nin, 1, 2);
  x = in[0];
  lb_req_num(x, fn);
  if (x->im) oc_error("%s: complex input not supported", fn);
  dim = nin > 1 ? lb_getdim(in[1], fn) : lb_defdim(x);
  o = oc_alloc((oc_class)(oc_isint_cls(x->cls) || x->cls == OC_SINGLE ? x->cls : OC_DOUBLE), x->r, x->c); oc_copy_dims(o, x);
  ix = lb_dmat(x->r, x->c);
  oc_copy_dims(ix, x);
  {
    lb_slicer S;
    lb_slicer_init(&S, x, dim, x->r, x->c, 0);
    n = S.n;
    m = S.m;
    stride = S.stride;
  }
  for (s = 0; s < m; s++) {
    oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0, bi = 0;
    double bv = NAN;
    for (k = 0; k < n; k++) {
      oc_idx p = base + k * stride;
      double v = x->re[p];
      if (!isnan(v) && (isnan(bv) || (ismax ? v >= bv : v <= bv))) { bv = v; bi = k; }
      else if (isnan(bv)) bi = k;
      o->re[p] = bv;
      ix->re[p] = (double)(bi + 1);
    }
  }
  out[0] = o;
  if (nout > 1) out[1] = ix;
  else oc_unref(ix);
}
OCB(cummax) { OC_BI_PROLOGUE; lb_cumminmax(1, nin, in, nout, out); }
OCB(cummin) { OC_BI_PROLOGUE; lb_cumminmax(0, nin, in, nout, out); }

/* Generic "apply f to each slice along dim" producing one value per slice.
 * f receives a contiguous copy of the slice. */
typedef void (*lb_slicefn)(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx);

static OV *lb_per_slice(const char *fn, OV *x, int dim, int explicit_dim, lb_slicefn f, void *ctx, int cplx_out) {
  oc_idx r, c, n, m, stride, s, k;
  double *bre, *bim;
  OV *o;
  lb_req_num(x, fn);
  dim = lb_red_dim(x, dim, explicit_dim, &r, &c);
  {
    lb_slicer S;
    lb_slicer_init(&S, x, dim, r, c, 0);
    n = S.n;
    m = S.m;
    stride = S.stride;
    o = oc_alloc_nd(OC_DOUBLE, S.nd, S.od);
    if (cplx_out) oc_make_complex(o);
  }
  bre = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  bim = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  for (s = 0; s < m; s++) {
    oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0;
    double ore = 0, oim = 0;
    for (k = 0; k < n; k++) {
      bre[k] = x->re[base + k * stride];
      bim[k] = lb_im(x, base + k * stride);
    }
    f(bre, x->im ? bim : NULL, n, &ore, &oim, ctx);
    o->re[s] = ore;
    if (cplx_out) o->im[s] = oim;
  }
  free(bre);
  free(bim);
  if (cplx_out) oc_narrow(o);
  return o;
}

static void lb_f_mean(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx) {
  oc_idx k;
  double s = 0, si = 0;
  (void)ctx;
  if (n == 0) { *ore = NAN; *oim = 0; return; }
  for (k = 0; k < n; k++) { s += re[k]; if (im) si += im[k]; }
  *ore = s / (double)n;
  *oim = si / (double)n;
}

static int lb_dblcmp(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  if (isnan(x)) return isnan(y) ? 0 : 1;
  if (isnan(y)) return -1;
  return x < y ? -1 : x > y ? 1 : 0;
}

static void lb_f_median(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx) {
  double *t;
  oc_idx k;
  (void)im; (void)ctx;
  *oim = 0;
  if (n == 0) { *ore = NAN; return; }
  for (k = 0; k < n; k++) if (isnan(re[k])) { *ore = NAN; return; }
  t = lb_dup(re, n);
  qsort(t, (size_t)n, sizeof(double), lb_dblcmp);
  if (n % 2) *ore = t[n / 2];
  else {
    double a = t[n / 2 - 1], b = t[n / 2];
    *ore = (isinf(a) && isinf(b) && a != b) ? NAN : a + (b - a) / 2;
    if (a == b) *ore = a;
  }
  free(t);
}

typedef struct { double opt; int sd; } lb_varctx;
static void lb_f_var(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx) {
  lb_varctx *v = (lb_varctx *)ctx;
  oc_idx k;
  double m = 0, mi = 0, s = 0;
  *oim = 0;
  if (n == 0) { *ore = NAN; return; }
  if (n == 1) { *ore = isfinite(re[0]) && (!im || isfinite(im[0])) ? 0 : NAN; return; }
  for (k = 0; k < n; k++) { m += re[k]; if (im) mi += im[k]; }
  m /= (double)n;
  mi /= (double)n;
  for (k = 0; k < n; k++) {
    double d = re[k] - m, di = im ? im[k] - mi : 0;
    s += d * d + di * di;
  }
  s /= (v->opt == 1 ? (double)n : (double)(n - 1));
  *ore = v->sd ? sqrt(s) : s;
}

OCB(mean) {
  int dim = 1, ex = 0;
  OV *x, *o;
  OC_BI_PROLOGUE;
  oc_nargchk("mean", nin, 1, 4);
  x = in[0];
  lb_req_num(x, "mean");
  if (nin >= 2) {
    int k;
    for (k = 1; k < nin; k++) {
      if (lb_isopt(in[k], "all")) dim = -1, ex = 1;
      else if (in[k]->cls == OC_CHAR) { /* "a", "g", "h", "omitnan" etc: arithmetic only */
        if (!lb_isopt(in[k], "a") && !lb_isopt(in[k], "double") && !lb_isopt(in[k], "native") && !lb_isopt(in[k], "default"))
          oc_error("mean: OPT '%s' not supported", oc_to_cstr(in[k]));
      } else { dim = lb_getdim(in[k], "mean"); ex = 1; }
    }
  }
  if (dim == -1) {
    OV *v = oc_reshape(x, oc_numel(x), 1);
    o = lb_per_slice("mean", v, 1, 1, lb_f_mean, NULL, v->im != NULL);
    oc_unref(v);
  } else {
    o = lb_per_slice("mean", x, dim, ex, lb_f_mean, NULL, x->im != NULL);
  }
  if (x->cls == OC_SINGLE) { OV *t = oc_convert(o, OC_SINGLE); oc_unref(o); o = t; }
  out[0] = o;
}

OCB(median) {
  int dim = 1, ex = 0;
  OV *x;
  OC_BI_PROLOGUE;
  oc_nargchk("median", nin, 1, 3);
  x = in[0];
  lb_req_num(x, "median");
  if (nin >= 2 && !lb_isopt(in[1], "all") && in[1]->cls != OC_CHAR) { dim = lb_getdim(in[1], "median"); ex = 1; }
  if (nin >= 2 && lb_isopt(in[1], "all")) {
    OV *v = oc_reshape(x, oc_numel(x), 1);
    out[0] = lb_per_slice("median", v, 1, 1, lb_f_median, NULL, 0);
    oc_unref(v);
    return;
  }
  if (x->im) oc_error("median: complex input not supported");
  out[0] = lb_per_slice("median", x, dim, ex, lb_f_median, NULL, 0);
}

static void lb_stdvar(int sd, int nin, OV **in, OV **out) {
  const char *fn = sd ? "std" : "var";
  lb_varctx v;
  int dim = 1, ex = 0;
  oc_nargchk(fn, nin, 1, 3);
  v.opt = 0;
  v.sd = sd;
  if (nin >= 2 && !oc_isempty(in[1])) {
    if (oc_numel(in[1]) != 1) oc_error("%s: weights are not supported", fn);
    v.opt = lb_scal(in[1], fn);
    if (v.opt != 0 && v.opt != 1) oc_error("%s: normalization OPT must be 0 or 1", fn);
  }
  if (nin >= 3) {
    if (lb_isopt(in[2], "all")) {
      OV *t = oc_reshape(in[0], oc_numel(in[0]), 1);
      out[0] = lb_per_slice(fn, t, 1, 1, lb_f_var, &v, 0);
      oc_unref(t);
      return;
    }
    dim = lb_getdim(in[2], fn);
    ex = 1;
  }
  out[0] = lb_per_slice(fn, in[0], dim, ex, lb_f_var, &v, 0);
}
OCB(std) { OC_BI_PROLOGUE; lb_stdvar(1, nin, in, out); }
OCB(var) { OC_BI_PROLOGUE; lb_stdvar(0, nin, in, out); }

OCB(range) {
  OV *mx[2], *mn[2], *args[3];
  int k;
  OC_BI_PROLOGUE;
  oc_nargchk("range", nin, 1, 2);
  mx[0] = mn[0] = NULL;
  args[0] = in[0];
  k = 1;
  if (nin > 1) { args[1] = oc_empty(); args[2] = in[1]; k = 3; }
  lb_minmax(1, k, args, 1, mx);
  lb_minmax(0, k, args, 1, mn);
  if (nin > 1) oc_unref(args[1]);
  out[0] = oc_binary(OC_OP_SUB, mx[0], mn[0]);
  oc_unref(mx[0]);
  oc_unref(mn[0]);
}

static void lb_f_mode(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx) {
  double *t, best = NAN, *freq = (double *)ctx;
  oc_idx k, run = 0, bestrun = 0;
  (void)im;
  *oim = 0;
  if (n == 0) { *ore = NAN; if (freq) *freq = 0; return; }
  t = lb_dup(re, n);
  qsort(t, (size_t)n, sizeof(double), lb_dblcmp);
  for (k = 0; k < n; k++) {
    run = (k > 0 && t[k] == t[k - 1]) ? run + 1 : 1;
    if (run > bestrun) { bestrun = run; best = t[k]; }
  }
  free(t);
  *ore = best;
  if (freq) *freq = (double)bestrun;
}
OCB(mode) {
  OV *x, *m;
  int dim, ex = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("mode", nin, 1, 2);
  x = in[0];
  lb_req_num(x, "mode");
  dim = 1;
  if (nin > 1) { dim = lb_getdim(in[1], "mode"); ex = 1; }
  m = lb_per_slice("mode", x, dim, ex, lb_f_mode, NULL, 0);
  if (nout > 1) {
    /* frequency: count occurrences of the mode in each slice */
    OV *f = lb_dmat(m->r, m->c);
    oc_idx r, c, n, mm, stride, s, k;
    int d = lb_red_dim(x, dim, ex, &r, &c);
    if (d == 1) { n = r; mm = c; stride = 1; }
    else if (d == 2) { n = c; mm = r; stride = r; }
    else { n = 1; mm = r * c; stride = 1; }
    for (s = 0; s < mm; s++) {
      oc_idx base = d == 1 ? s * x->r : s, cnt = 0;
      for (k = 0; k < n; k++) if (x->re[base + k * stride] == m->re[s]) cnt++;
      f->re[s] = (double)cnt;
    }
    out[1] = f;
    if (nout > 2) {
      oc_idx k2, nm = oc_numel(m);
      OV *cc = oc_cell_new(m->r, m->c);
      for (k2 = 0; k2 < nm; k2++) oc_set(&cc->cell[k2], oc_scalar(m->re[k2]));
      out[2] = cc;
    }
  }
  if (oc_isint_cls(x->cls) || x->cls == OC_SINGLE) { OV *t = oc_convert(m, x->cls); oc_unref(m); m = t; }
  out[0] = m;
}

/* ------------------------------------------------------------------ */
/* find / nnz                                                          */
/* ------------------------------------------------------------------ */
OCB(find) {
  OV *x;
  oc_idx n, k, cnt = 0, limit = -1, *pos, outn;
  int last = 0, rowout;
  OC_BI_PROLOGUE;
  oc_nargchk("find", nin, 1, 3);
  x = in[0];
  if (x->cls == OC_CELL || x->cls == OC_STRUCT || x->cls == OC_FUNC) lb_req_num(x, "find");
  if (nin >= 2) {
    double l = lb_scal(in[1], "find");
    if (!(l >= 1) || l != floor(l)) oc_error("find: N must be an integer greater than zero");
    limit = (oc_idx)l;
  }
  if (nin == 3) {
    if (lb_isopt(in[2], "last")) last = 1;
    else if (!lb_isopt(in[2], "first")) oc_error("find: DIRECTION must be \"first\" or \"last\"");
  }
  n = oc_numel(x);
  pos = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx));
  for (k = 0; k < n; k++)
    if (x->re[k] != 0 || lb_im(x, k) != 0) pos[cnt++] = k;
  outn = cnt;
  if (limit >= 0 && outn > limit) {
    if (last) memmove(pos, pos + (cnt - limit), (size_t)limit * sizeof(oc_idx));
    outn = limit;
  }
  rowout = (x->r == 1 && x->c != 1) || (x->r == 1 && x->c == 1);
  if (x->r == 0 && x->c == 0) rowout = -1;
  {
    oc_idx R = rowout == 1 ? 1 : outn, C = rowout == 1 ? outn : 1;
    if (rowout == -1) { R = 0; C = 0; }
    if (nout <= 1) {
      OV *o = lb_dmat(R, C);
      for (k = 0; k < outn; k++) o->re[k] = (double)(pos[k] + 1);
      out[0] = o;
    } else {
      OV *ri = lb_dmat(R, C), *ci = lb_dmat(R, C);
      for (k = 0; k < outn; k++) {
        oc_idx p = pos[k];
        ri->re[k] = (double)(x->r ? p % x->r + 1 : 0);
        ci->re[k] = (double)(x->r ? p / x->r + 1 : 0);
      }
      out[0] = ri;
      out[1] = ci;
      if (nout > 2) {
        OV *v = x->im ? oc_alloc_cplx((oc_class)x->cls, R, C) : oc_alloc((oc_class)x->cls, R, C);
        for (k = 0; k < outn; k++) {
          v->re[k] = x->re[pos[k]];
          if (x->im) v->im[k] = x->im[pos[k]];
        }
        out[2] = v;
      }
    }
  }
  free(pos);
}

OCB(nnz) {
  oc_idx k, n, cnt = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("nnz", nin, 1, 1);
  lb_req_num(in[0], "nnz");
  n = oc_numel(in[0]);
  for (k = 0; k < n; k++) if (in[0]->re[k] != 0 || lb_im(in[0], k) != 0) cnt++;
  out[0] = oc_scalar((double)cnt);
}

/* ------------------------------------------------------------------ */
/* Sorting                                                             */
/* ------------------------------------------------------------------ */
typedef int (*lb_cmpfn)(void *ctx, oc_idx a, oc_idx b);

static void lb_msort_rec(oc_idx *a, oc_idx *tmp, oc_idx n, lb_cmpfn cmp, void *ctx) {
  oc_idx mid, i, j, k;
  if (n < 2) return;
  if (n <= 16) {
    for (i = 1; i < n; i++) {
      oc_idx v = a[i];
      j = i;
      while (j > 0 && cmp(ctx, a[j - 1], v) > 0) { a[j] = a[j - 1]; j--; }
      a[j] = v;
    }
    return;
  }
  mid = n / 2;
  lb_msort_rec(a, tmp, mid, cmp, ctx);
  lb_msort_rec(a + mid, tmp, n - mid, cmp, ctx);
  if (cmp(ctx, a[mid - 1], a[mid]) <= 0) return;
  memcpy(tmp, a, (size_t)mid * sizeof(oc_idx));
  i = 0; j = mid; k = 0;
  while (i < mid && j < n) a[k++] = (cmp(ctx, a[j], tmp[i]) < 0) ? a[j++] : tmp[i++];
  while (i < mid) a[k++] = tmp[i++];
}
static void lb_msort(oc_idx *a, oc_idx n, lb_cmpfn cmp, void *ctx) {
  oc_idx *tmp = (oc_idx *)oc_malloc((size_t)(n / 2 + 1) * sizeof(oc_idx));
  lb_msort_rec(a, tmp, n, cmp, ctx);
  free(tmp);
}

typedef struct { const double *re, *im; int desc; } lb_numctx;
static int lb_numcmp(void *vctx, oc_idx a, oc_idx b) {
  lb_numctx *c = (lb_numctx *)vctx;
  double x = c->re[a], y = c->re[b];
  int r;
  if (c->im) {
    double xi = c->im[a], yi = c->im[b];
    int xn = isnan(x) || isnan(xi), yn = isnan(y) || isnan(yi);
    if (xn || yn) {
      if (xn && yn) return 0;
      r = xn ? 1 : -1;
      return c->desc ? -r : r;
    }
    {
      double ax = hypot(x, xi), ay = hypot(y, yi);
      if (ax != ay) r = ax < ay ? -1 : 1;
      else {
        double px = atan2(xi, x), py = atan2(yi, y);
        r = px < py ? -1 : px > py ? 1 : 0;
      }
    }
    return c->desc ? -r : r;
  }
  if (isnan(x) || isnan(y)) {
    if (isnan(x) && isnan(y)) return 0;
    r = isnan(x) ? 1 : -1;
    return c->desc ? -r : r;
  }
  r = x < y ? -1 : x > y ? 1 : 0;
  return c->desc ? -r : r;
}

typedef struct { char **s; int desc; } lb_strctx;
static int lb_strcmp_ctx(void *vctx, oc_idx a, oc_idx b) {
  lb_strctx *c = (lb_strctx *)vctx;
  int r = strcmp(c->s[a], c->s[b]);
  r = r < 0 ? -1 : r > 0 ? 1 : 0;
  return c->desc ? -r : r;
}

static int lb_iscellstr(const OV *x) {
  oc_idx k, n;
  if (x->cls != OC_CELL) return 0;
  n = oc_numel(x);
  for (k = 0; k < n; k++)
    if (x->cell[k]->cls != OC_CHAR || (x->cell[k]->r > 1)) return 0;
  return 1;
}
static char **lb_cellstrs(const OV *x) {
  oc_idx k, n = oc_numel(x);
  char **s = (char **)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(char *));
  for (k = 0; k < n; k++) s[k] = oc_to_cstr(x->cell[k]);
  return s;
}
static void lb_freestrs(char **s, oc_idx n) {
  oc_idx k;
  for (k = 0; k < n; k++) free(s[k]);
  free(s);
}

OCB(sort) {
  OV *x, *o, *ix;
  int dim, desc = 0, k;
  oc_idx n, m, stride, s, i, *perm;
  OC_BI_PROLOGUE;
  oc_nargchk("sort", nin, 1, 3);
  x = in[0];
  dim = lb_defdim(x);
  for (k = 1; k < nin; k++) {
    if (in[k]->cls == OC_CHAR) {
      if (lb_isopt(in[k], "descend")) desc = 1;
      else if (lb_isopt(in[k], "ascend")) desc = 0;
      else oc_error("sort: MODE must be either \"ascend\" or \"descend\"");
    } else dim = lb_getdim(in[k], "sort");
  }
  if (oc_ndims(x) > 2 && dim >= 2) {
    OV *a[3];
    a[2] = oc_str(desc ? "descend" : "ascend");
    if (lb_along(oc_bi_sort, x, dim, 3, a, 1, nout, out)) {
      oc_unref(a[2]);
      return;
    }
    oc_unref(a[2]);
  }
  if (x->cls == OC_CELL) {
    char **strs;
    lb_strctx sc;
    if (!lb_iscellstr(x)) oc_error("sort: only cell arrays of character strings may be sorted");
    n = oc_numel(x);
    strs = lb_cellstrs(x);
    perm = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx));
    for (i = 0; i < n; i++) perm[i] = i;
    sc.s = strs;
    sc.desc = desc;
    lb_msort(perm, n, lb_strcmp_ctx, &sc);
    o = oc_cell_new(x->r, x->c);
    ix = lb_dmat(x->r, x->c);
    for (i = 0; i < n; i++) {
      oc_set(&o->cell[i], oc_ref(x->cell[perm[i]]));
      ix->re[i] = (double)(perm[i] + 1);
    }
    lb_freestrs(strs, n);
    free(perm);
    out[0] = o;
    if (nout > 1) out[1] = ix; else oc_unref(ix);
    return;
  }
  lb_req_num(x, "sort");
  o = oc_copy(x);
  ix = lb_dmat(x->r, x->c);
  if (dim == 1) { n = x->r; m = x->c; stride = 1; }
  else if (dim == 2) { n = x->c; m = x->r; stride = x->r; }
  else { n = 1; m = oc_numel(x); stride = 1; }
  perm = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx));
  {
    double *bre = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
    double *bim = x->im ? (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double)) : NULL;
    lb_numctx nc;
    nc.re = bre;
    nc.im = bim;
    nc.desc = desc;
    for (s = 0; s < m; s++) {
      oc_idx base = dim == 1 ? s * x->r : s;
      for (i = 0; i < n; i++) {
        bre[i] = x->re[base + i * stride];
        if (bim) bim[i] = x->im[base + i * stride];
        perm[i] = i;
      }
      lb_msort(perm, n, lb_numcmp, &nc);
      for (i = 0; i < n; i++) {
        o->re[base + i * stride] = bre[perm[i]];
        if (bim) o->im[base + i * stride] = bim[perm[i]];
        ix->re[base + i * stride] = (double)(perm[i] + 1);
      }
    }
    free(bre);
    free(bim);
  }
  free(perm);
  out[0] = o;
  if (nout > 1) out[1] = ix; else oc_unref(ix);
}

typedef struct { const OV *x; const int *cols; int ncols; } lb_rowctx;
static int lb_rowcmp(void *vctx, oc_idx a, oc_idx b) {
  lb_rowctx *c = (lb_rowctx *)vctx;
  int k;
  for (k = 0; k < c->ncols; k++) {
    int col = c->cols[k] < 0 ? -c->cols[k] - 1 : c->cols[k] - 1;
    double x = c->x->re[a + (oc_idx)col * c->x->r], y = c->x->re[b + (oc_idx)col * c->x->r];
    int r;
    if (isnan(x) || isnan(y)) r = (isnan(x) && isnan(y)) ? 0 : isnan(x) ? 1 : -1;
    else r = x < y ? -1 : x > y ? 1 : 0;
    if (c->cols[k] < 0) r = -r;
    if (r) return r;
  }
  return 0;
}
static oc_idx *lb_sortrows_perm(const OV *x, const int *cols, int ncols) {
  oc_idx i, *perm = (oc_idx *)oc_malloc((size_t)(x->r > 0 ? x->r : 1) * sizeof(oc_idx));
  lb_rowctx rc;
  for (i = 0; i < x->r; i++) perm[i] = i;
  rc.x = x;
  rc.cols = cols;
  rc.ncols = ncols;
  lb_msort(perm, x->r, lb_rowcmp, &rc);
  return perm;
}

OCB(sortrows) {
  OV *x, *o, *ix;
  int *cols, ncols, k, desc = 0;
  oc_idx i, j, *perm;
  OC_BI_PROLOGUE;
  oc_nargchk("sortrows", nin, 1, 2);
  x = in[0];
  if (x->cls == OC_CELL) {
    OV *args[1];
    OV *res[2] = {NULL, NULL};
    args[0] = x;
    oc_bi_sort(NULL, 1, args, 2, res);
    out[0] = res[0];
    if (nout > 1) out[1] = res[1]; else oc_unref(res[1]);
    return;
  }
  lb_req_num(x, "sortrows");
  if (nin > 1 && lb_isopt(in[1], "descend")) { desc = 1; nin = 1; }
  else if (nin > 1 && lb_isopt(in[1], "ascend")) nin = 1;
  if (nin > 1) {
    ncols = (int)oc_numel(in[1]);
    cols = (int *)oc_malloc((size_t)(ncols > 0 ? ncols : 1) * sizeof(int));
    for (k = 0; k < ncols; k++) {
      cols[k] = (int)in[1]->re[k];
      if (cols[k] == 0 || (cols[k] < 0 ? -cols[k] : cols[k]) > x->c) oc_error("sortrows: invalid column specification");
    }
  } else {
    ncols = (int)x->c;
    cols = (int *)oc_malloc((size_t)(ncols > 0 ? ncols : 1) * sizeof(int));
    for (k = 0; k < ncols; k++) cols[k] = desc ? -(k + 1) : k + 1;
  }
  perm = lb_sortrows_perm(x, cols, ncols);
  o = oc_copy(x);
  ix = lb_dmat(x->r, 1);
  for (i = 0; i < x->r; i++) {
    for (j = 0; j < x->c; j++) {
      o->re[i + j * x->r] = x->re[perm[i] + j * x->r];
      if (x->im) o->im[i + j * x->r] = x->im[perm[i] + j * x->r];
    }
    ix->re[i] = (double)(perm[i] + 1);
  }
  free(perm);
  free(cols);
  out[0] = o;
  if (nout > 1) out[1] = ix; else oc_unref(ix);
}

/* ------------------------------------------------------------------ */
/* Sets                                                                */
/* ------------------------------------------------------------------ */
/* Unique over a flat list of keys (numeric or strings). Produces sorted
 * (or stable) unique positions, first/last occurrence and the j map. */
typedef struct {
  oc_idx nu;
  oc_idx *upos; /* position (into source) of representative of each unique */
  oc_idx *j;    /* for each source element: index of its unique (0-based) */
} lb_uniq;

static lb_uniq lb_unique_core(oc_idx n, lb_cmpfn cmp, void *ctx, int last, int stable, int nan_distinct_numeric, const double *re) {
  lb_uniq u;
  oc_idx *perm = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx)), i, g;
  u.upos = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx));
  u.j = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx));
  u.nu = 0;
  for (i = 0; i < n; i++) perm[i] = i;
  lb_msort(perm, n, cmp, ctx);
  for (i = 0; i < n; i++) {
    int same = i > 0 && cmp(ctx, perm[i - 1], perm[i]) == 0;
    if (same && nan_distinct_numeric && re && isnan(re[perm[i]])) same = 0;
    if (!same) u.upos[u.nu++] = perm[i];
    else if (last) u.upos[u.nu - 1] = perm[i];
    u.j[perm[i]] = u.nu - 1;
  }
  if (stable) {
    /* reorder uniques by first occurrence */
    oc_idx *first = (oc_idx *)oc_malloc((size_t)(u.nu > 0 ? u.nu : 1) * sizeof(oc_idx));
    oc_idx *ord = (oc_idx *)oc_malloc((size_t)(u.nu > 0 ? u.nu : 1) * sizeof(oc_idx));
    oc_idx *inv = (oc_idx *)oc_malloc((size_t)(u.nu > 0 ? u.nu : 1) * sizeof(oc_idx));
    for (g = 0; g < u.nu; g++) first[g] = n;
    for (i = 0; i < n; i++) if (i < first[u.j[i]]) first[u.j[i]] = i;
    /* order groups by first occurrence: insertion via counting over positions */
    {
      oc_idx cnt = 0;
      char *seen = (char *)oc_calloc((size_t)(u.nu > 0 ? u.nu : 1), 1);
      for (i = 0; i < n; i++) {
        oc_idx gg = u.j[i];
        if (!seen[gg]) { seen[gg] = 1; ord[cnt++] = gg; }
      }
      free(seen);
    }
    for (g = 0; g < u.nu; g++) inv[ord[g]] = g;
    {
      oc_idx *np = (oc_idx *)oc_malloc((size_t)(u.nu > 0 ? u.nu : 1) * sizeof(oc_idx));
      for (g = 0; g < u.nu; g++) np[g] = last ? u.upos[ord[g]] : first[ord[g]];
      free(u.upos);
      u.upos = np;
    }
    for (i = 0; i < n; i++) u.j[i] = inv[u.j[i]];
    free(first);
    free(ord);
    free(inv);
  } else if (!last) {
    /* representative = first occurrence: stable sort keeps it first already */
  }
  free(perm);
  return u;
}
static void lb_uniq_free(lb_uniq *u) { free(u->upos); free(u->j); }

static OV *lb_idxvec(const oc_idx *p, oc_idx n, int row) {
  OV *o = row ? lb_dmat(1, n) : lb_dmat(n, 1);
  oc_idx k;
  for (k = 0; k < n; k++) o->re[k] = (double)(p[k] + 1);
  return o;
}

OCB(unique) {
  OV *x;
  int k, rows = 0, last = 0, stable = 0;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to unique");
  x = in[0];
  for (k = 1; k < nin; k++) {
    if (lb_isopt(in[k], "rows")) rows = 1;
    else if (lb_isopt(in[k], "last")) last = 1;
    else if (lb_isopt(in[k], "first")) last = 0;
    else if (lb_isopt(in[k], "stable")) stable = 1;
    else if (lb_isopt(in[k], "sorted") || lb_isopt(in[k], "legacy")) { }
    else oc_error("unique: invalid option");
  }
  if (x->cls == OC_CELL) {
    oc_idx n = oc_numel(x), g;
    char **strs;
    lb_strctx sc;
    lb_uniq u;
    OV *o;
    int rowout = x->r == 1 && n > 0;
    if (!lb_iscellstr(x)) oc_error("unique: X must be an array or cell array of strings");
    strs = lb_cellstrs(x);
    sc.s = strs;
    sc.desc = 0;
    u = lb_unique_core(n, lb_strcmp_ctx, &sc, last, stable, 0, NULL);
    o = rowout ? oc_cell_new(1, u.nu) : oc_cell_new(u.nu, n ? 1 : 0);
    if (n == 0) { oc_unref(o); o = oc_cell_new(x->r, x->c); }
    for (g = 0; g < u.nu; g++) oc_set(&o->cell[g], oc_ref(x->cell[u.upos[g]]));
    out[0] = o;
    if (nout > 1) out[1] = lb_idxvec(u.upos, u.nu, 0);
    if (nout > 2) out[2] = lb_idxvec(u.j, n, 0);
    lb_uniq_free(&u);
    lb_freestrs(strs, n);
    return;
  }
  lb_req_num(x, "unique");
  if (rows && x->c > 0) {
    int *cols = (int *)oc_malloc((size_t)x->c * sizeof(int));
    lb_rowctx rc;
    lb_uniq u;
    oc_idx i, j2;
    OV *o;
    for (k = 0; k < (int)x->c; k++) cols[k] = k + 1;
    rc.x = x;
    rc.cols = cols;
    rc.ncols = (int)x->c;
    u = lb_unique_core(x->r, lb_rowcmp, &rc, last, stable, 0, NULL);
    o = oc_alloc((oc_class)x->cls, u.nu, x->c);
    for (i = 0; i < u.nu; i++)
      for (j2 = 0; j2 < x->c; j2++) o->re[i + j2 * u.nu] = x->re[u.upos[i] + j2 * x->r];
    out[0] = o;
    if (nout > 1) out[1] = lb_idxvec(u.upos, u.nu, 0);
    if (nout > 2) out[2] = lb_idxvec(u.j, x->r, 0);
    lb_uniq_free(&u);
    free(cols);
    return;
  }
  {
    oc_idx n = oc_numel(x), g;
    lb_numctx nc;
    lb_uniq u;
    OV *o;
    int rowout = (x->r == 1 && x->c >= 1);
    if (n == 0) {
      out[0] = oc_copy(x);
      if (nout > 1) out[1] = lb_dmat(0, 1);
      if (nout > 2) out[2] = lb_dmat(0, 1);
      return;
    }
    nc.re = x->re;
    nc.im = x->im;
    nc.desc = 0;
    u = lb_unique_core(n, lb_numcmp, &nc, last, stable, 1, x->re);
    o = x->im ? oc_alloc_cplx((oc_class)x->cls, rowout ? 1 : u.nu, rowout ? u.nu : 1)
              : oc_alloc((oc_class)x->cls, rowout ? 1 : u.nu, rowout ? u.nu : 1);
    for (g = 0; g < u.nu; g++) {
      o->re[g] = x->re[u.upos[g]];
      if (x->im) o->im[g] = x->im[u.upos[g]];
    }
    out[0] = o;
    if (nout > 1) out[1] = lb_idxvec(u.upos, u.nu, 0);
    if (nout > 2) out[2] = lb_idxvec(u.j, n, 0);
    lb_uniq_free(&u);
  }
}

/* helpers for set operations on numeric vectors or cellstrs */
typedef struct {
  int iscell;
  oc_idx n;
  double *v;   /* numeric values */
  char **s;    /* strings */
} lb_set;

static lb_set lb_set_from(const OV *x, const char *fn) {
  lb_set s;
  s.iscell = 0;
  s.v = NULL;
  s.s = NULL;
  if (x->cls == OC_CELL) {
    if (!lb_iscellstr(x)) oc_error("%s: cell array of strings cannot be combined with a nonstring value", fn);
    s.iscell = 1;
    s.n = oc_numel(x);
    s.s = lb_cellstrs(x);
  } else if (x->cls == OC_CHAR && x->r <= 1) {
    s.n = oc_numel(x);
    s.v = lb_dup(x->re, s.n);
  } else {
    lb_req_num(x, fn);
    if (x->im) oc_error("%s: complex input not supported", fn);
    s.n = oc_numel(x);
    s.v = lb_dup(x->re, s.n);
  }
  return s;
}
static void lb_set_free(lb_set *s) {
  if (s->s) lb_freestrs(s->s, s->n);
  free(s->v);
}
/* promote a char string to a one-element cellstr set when mixing with cells */
static lb_set lb_set_from_mixed(const OV *x, int want_cell, const char *fn) {
  if (want_cell && x->cls == OC_CHAR) {
    lb_set s;
    s.iscell = 1;
    s.n = 1;
    s.v = NULL;
    s.s = (char **)oc_malloc(sizeof(char *));
    s.s[0] = oc_to_cstr(x);
    return s;
  }
  return lb_set_from(x, fn);
}

/* combined key comparator over two sets laid end to end */
typedef struct { lb_set *a, *b; } lb_pair;
static int lb_paircmp(void *vctx, oc_idx i, oc_idx j) {
  lb_pair *p = (lb_pair *)vctx;
  if (p->a->iscell) {
    const char *x = i < p->a->n ? p->a->s[i] : p->b->s[i - p->a->n];
    const char *y = j < p->a->n ? p->a->s[j] : p->b->s[j - p->a->n];
    int r = strcmp(x, y);
    return r < 0 ? -1 : r > 0 ? 1 : 0;
  } else {
    double x = i < p->a->n ? p->a->v[i] : p->b->v[i - p->a->n];
    double y = j < p->a->n ? p->a->v[j] : p->b->v[j - p->a->n];
    if (isnan(x) || isnan(y)) return (isnan(x) && isnan(y)) ? 0 : isnan(x) ? 1 : -1;
    return x < y ? -1 : x > y ? 1 : 0;
  }
}

static OV *lb_set_out(lb_pair *p, const oc_idx *pos, oc_idx n, int row, int numcls) {
  OV *o;
  oc_idx k;
  if (p->a->iscell) {
    o = row ? oc_cell_new(1, n) : oc_cell_new(n, 1);
    for (k = 0; k < n; k++) {
      const char *s = pos[k] < p->a->n ? p->a->s[pos[k]] : p->b->s[pos[k] - p->a->n];
      oc_set(&o->cell[k], oc_str(s));
    }
    return o;
  }
  o = row ? oc_alloc((oc_class)numcls, 1, n) : oc_alloc((oc_class)numcls, n, 1);
  for (k = 0; k < n; k++) o->re[k] = pos[k] < p->a->n ? p->a->v[pos[k]] : p->b->v[pos[k] - p->a->n];
  return o;
}

static int lb_set_rowout(const OV *a, const OV *b) {
  int ra = a->r == 1 || oc_numel(a) == 0, rb = b->r == 1 || oc_numel(b) == 0;
  if (a->cls == OC_CHAR && b->cls == OC_CELL) ra = 1;
  if (b->cls == OC_CHAR && a->cls == OC_CELL) rb = 1;
  return ra && rb;
}

static int lb_set_numcls(const OV *a, const OV *b) {
  if (a->cls == OC_CHAR && b->cls == OC_CHAR) return OC_CHAR;
  if (oc_isint_cls(a->cls)) return a->cls;
  if (oc_isint_cls(b->cls)) return b->cls;
  if (a->cls == OC_SINGLE || b->cls == OC_SINGLE) return OC_SINGLE;
  if (a->cls == OC_LOGICAL && b->cls == OC_LOGICAL) return OC_LOGICAL;
  return OC_DOUBLE;
}

/* op: 0 union, 1 intersect, 2 setdiff */
static void lb_setop(int op, const char *fn, int nin, OV **in, int nout, OV **out) {
  OV *A, *B;
  lb_set sa, sb;
  lb_pair p;
  oc_idx N, i, *perm, *res, nres = 0, *ia, *ib;
  int wantcell, row;
  if (nin < 2) oc_error("Invalid call to %s", fn);
  if (nin > 2) {
    int k;
    for (k = 2; k < nin; k++)
      if (!lb_isopt(in[k], "stable") && !lb_isopt(in[k], "sorted") && !lb_isopt(in[k], "legacy"))
        oc_error("%s: option not supported", fn);
  }
  A = in[0];
  B = in[1];
  wantcell = A->cls == OC_CELL || B->cls == OC_CELL;
  sa = lb_set_from_mixed(A, wantcell, fn);
  sb = lb_set_from_mixed(B, wantcell, fn);
  p.a = &sa;
  p.b = &sb;
  N = sa.n + sb.n;
  perm = (oc_idx *)oc_malloc((size_t)(N > 0 ? N : 1) * sizeof(oc_idx));
  res = (oc_idx *)oc_malloc((size_t)(N > 0 ? N : 1) * sizeof(oc_idx));
  ia = (oc_idx *)oc_malloc((size_t)(N > 0 ? N : 1) * sizeof(oc_idx));
  ib = (oc_idx *)oc_malloc((size_t)(N > 0 ? N : 1) * sizeof(oc_idx));
  for (i = 0; i < N; i++) perm[i] = i;
  lb_msort(perm, N, lb_paircmp, &p);
  i = 0;
  while (i < N) {
    oc_idx j = i, firsta = -1, firstb = -1, lasta = -1, lastb = -1;
    int isnanv = !sa.iscell && isnan(perm[i] < sa.n ? sa.v[perm[i]] : sb.v[perm[i] - sa.n]);
    while (j < N && lb_paircmp(&p, perm[i], perm[j]) == 0 && (j == i || !isnanv)) {
      oc_idx q = perm[j];
      if (q < sa.n) { if (firsta < 0 || q < firsta) firsta = q; if (q > lasta) lasta = q; }
      else { oc_idx qb = q - sa.n; if (firstb < 0 || qb < firstb) firstb = qb; if (qb > lastb) lastb = qb; }
      j++;
    }
    if (op == 0) {
      res[nres] = lasta >= 0 ? lasta : lastb + sa.n;
      ia[nres] = lasta;
      ib[nres] = lastb;
      nres++;
    } else if (op == 1) {
      if (firsta >= 0 && firstb >= 0) {
        res[nres] = firsta;
        ia[nres] = firsta;
        ib[nres] = firstb;
        nres++;
      }
    } else {
      if (firsta >= 0 && firstb < 0) {
        res[nres] = firsta;
        ia[nres] = firsta;
        nres++;
      }
    }
    i = j;
  }
  if (op == 2) row = A->r == 1 || (A->cls == OC_CHAR && wantcell) || (oc_numel(A) == 0 && A->r <= 1);
  else row = lb_set_rowout(A, B);
  out[0] = lb_set_out(&p, res, nres, row, lb_set_numcls(A, B));
  if (nout > 1) {
    if (op == 0) {
      /* union: ia/ib index unique elements contributed from each input */
      oc_idx na = 0, nb = 0;
      OV *oa, *ob;
      for (i = 0; i < nres; i++) { if (ia[i] >= 0) na++; else nb++; }
      oa = lb_dmat(na, 1);
      ob = lb_dmat(nb, 1);
      na = nb = 0;
      for (i = 0; i < nres; i++) {
        if (ia[i] >= 0) oa->re[na++] = (double)(ia[i] + 1);
        else ob->re[nb++] = (double)(ib[i] + 1);
      }
      out[1] = oa;
      if (nout > 2) out[2] = ob; else oc_unref(ob);
    } else {
      out[1] = lb_idxvec(ia, nres, 0);
      if (nout > 2 && op == 1) out[2] = lb_idxvec(ib, nres, 0);
    }
  }
  free(perm);
  free(res);
  free(ia);
  free(ib);
  lb_set_free(&sa);
  lb_set_free(&sb);
}
OCB(union) { OC_BI_PROLOGUE; lb_setop(0, "union", nin, in, nout, out); }
OCB(intersect) { OC_BI_PROLOGUE; lb_setop(1, "intersect", nin, in, nout, out); }
OCB(setdiff) { OC_BI_PROLOGUE; lb_setop(2, "setdiff", nin, in, nout, out); }

OCB(ismember) {
  OV *a, *s;
  OC_BI_PROLOGUE;
  oc_nargchk("ismember", nin, 2, 3);
  a = in[0];
  s = in[1];
  if (nin == 3 && lb_isopt(in[2], "rows")) {
    oc_idx i, j, k;
    OV *tf, *loc;
    if (a->c != s->c) oc_error("ismember: number of columns in A and S must match");
    tf = oc_alloc(OC_LOGICAL, a->r, 1);
    loc = lb_dmat(a->r, 1);
    for (i = 0; i < a->r; i++)
      for (j = s->r - 1; j >= 0; j--) {
        int eq = 1;
        for (k = 0; k < a->c && eq; k++) eq = a->re[i + k * a->r] == s->re[j + k * s->r];
        if (eq) { tf->re[i] = 1; loc->re[i] = (double)(j + 1); break; }
      }
    out[0] = tf;
    if (nout > 1) out[1] = loc; else oc_unref(loc);
    return;
  }
  if (s->cls == OC_CELL) {
    char **ss;
    oc_idx ns = oc_numel(s), i, k;
    if (!lb_iscellstr(s)) oc_error("ismember: S must be a cell array of strings");
    ss = lb_cellstrs(s);
    if (a->cls == OC_CHAR) {
      char *as = oc_to_cstr(a);
      double l = 0;
      for (k = ns - 1; k >= 0; k--) if (strcmp(as, ss[k]) == 0) { l = (double)(k + 1); break; }
      out[0] = oc_logical(l > 0);
      if (nout > 1) out[1] = oc_scalar(l);
      free(as);
    } else if (a->cls == OC_CELL) {
      oc_idx na = oc_numel(a);
      OV *tf = oc_alloc(OC_LOGICAL, a->r, a->c), *loc = lb_dmat(a->r, a->c);
      for (i = 0; i < na; i++) {
        char *as;
        if (a->cell[i]->cls != OC_CHAR) continue;
        as = oc_to_cstr(a->cell[i]);
        for (k = ns - 1; k >= 0; k--) if (strcmp(as, ss[k]) == 0) { tf->re[i] = 1; loc->re[i] = (double)(k + 1); break; }
        free(as);
      }
      out[0] = tf;
      if (nout > 1) out[1] = loc; else oc_unref(loc);
    } else {
      out[0] = oc_alloc(OC_LOGICAL, a->r, a->c);
      if (nout > 1) out[1] = lb_dmat(a->r, a->c);
    }
    lb_freestrs(ss, ns);
    return;
  }
  if (a->cls == OC_CELL) oc_error("ismember: A and S must be the same type");
  lb_req_num(a, "ismember");
  lb_req_num(s, "ismember");
  {
    oc_idx ns = oc_numel(s), na = oc_numel(a), i, *perm;
    lb_numctx nc;
    OV *tf = oc_alloc(OC_LOGICAL, a->r, a->c), *loc = lb_dmat(a->r, a->c);
    perm = (oc_idx *)oc_malloc((size_t)(ns > 0 ? ns : 1) * sizeof(oc_idx));
    for (i = 0; i < ns; i++) perm[i] = i;
    nc.re = s->re;
    nc.im = NULL;
    nc.desc = 0;
    lb_msort(perm, ns, lb_numcmp, &nc);
    for (i = 0; i < na; i++) {
      double v = a->re[i];
      oc_idx lo = 0, hi = ns;
      if (isnan(v)) continue;
      while (lo < hi) {
        oc_idx mid = (lo + hi) / 2;
        double sv = s->re[perm[mid]];
        if (isnan(sv) || sv > v) hi = mid;
        else lo = mid + 1;
      }
      /* lo-1 is the last element <= v in sorted order (largest original index among equals) */
      if (lo > 0 && s->re[perm[lo - 1]] == v) {
        oc_idx best = perm[lo - 1], q = lo - 1;
        while (q >= 0 && s->re[perm[q]] == v) { if (perm[q] > best) best = perm[q]; q--; }
        tf->re[i] = 1;
        loc->re[i] = (double)(best + 1);
      }
    }
    free(perm);
    out[0] = tf;
    if (nout > 1) out[1] = loc; else oc_unref(loc);
  }
}

OCB(histc) {
  OV *x, *e, *n, *idx;
  oc_idx ne, nx, k;
  OC_BI_PROLOGUE;
  oc_nargchk("histc", nin, 2, 3);
  x = in[0];
  e = in[1];
  lb_req_num(x, "histc");
  lb_req_num(e, "histc");
  ne = oc_numel(e);
  nx = oc_numel(x);
  if (ne == 0) oc_error("histc: EDGES must not be empty");
  if (x->r != 1 && x->c != 1) {
    /* matrix: count per column */
    oc_idx j, i;
    n = lb_dmat(ne, x->c);
    idx = lb_dmat(x->r, x->c);
    for (j = 0; j < x->c; j++)
      for (i = 0; i < x->r; i++) {
        double v = x->re[i + j * x->r];
        oc_idx lo = 0, hi = ne;
        if (isnan(v)) continue;
        if (v == e->re[ne - 1]) { n->re[(ne - 1) + j * ne]++; idx->re[i + j * x->r] = (double)ne; continue; }
        while (lo < hi) { oc_idx mid = (lo + hi) / 2; if (e->re[mid] <= v) lo = mid + 1; else hi = mid; }
        if (lo >= 1 && lo < ne) { n->re[(lo - 1) + j * ne]++; idx->re[i + j * x->r] = (double)lo; }
      }
  } else {
    n = x->r == 1 ? lb_dmat(1, ne) : lb_dmat(ne, 1);
    idx = lb_dmat(x->r, x->c);
    for (k = 0; k < nx; k++) {
      double v = x->re[k];
      oc_idx lo = 0, hi = ne;
      if (isnan(v)) continue;
      if (v == e->re[ne - 1]) { n->re[ne - 1]++; idx->re[k] = (double)ne; continue; }
      while (lo < hi) { oc_idx mid = (lo + hi) / 2; if (e->re[mid] <= v) lo = mid + 1; else hi = mid; }
      if (lo >= 1 && lo < ne) { n->re[lo - 1]++; idx->re[k] = (double)lo; }
    }
  }
  out[0] = n;
  if (nout > 1) out[1] = idx; else oc_unref(idx);
}

OCB(accumarray) {
  OV *subs, *vals, *o, *fn = NULL;
  oc_idx ns, R = 0, C = 1, k;
  int twod;
  double fill = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("accumarray", nin, 2, 6);
  subs = in[0];
  vals = in[1];
  lb_req_num(subs, "accumarray");
  lb_req_num(vals, "accumarray");
  twod = subs->c == 2 && subs->r != 1;
  ns = twod ? subs->r : oc_numel(subs);
  if (oc_numel(vals) != 1 && oc_numel(vals) != ns) oc_error("accumarray: dimension mismatch");
  for (k = 0; k < ns; k++) {
    double r = twod ? subs->re[k] : subs->re[k];
    if (!(r >= 1) || r != floor(r)) oc_error("accumarray: all SUBS must be positive integers");
    if ((oc_idx)r > R) R = (oc_idx)r;
    if (twod) {
      double c = subs->re[k + subs->r];
      if (!(c >= 1) || c != floor(c)) oc_error("accumarray: all SUBS must be positive integers");
      if ((oc_idx)c > C) C = (oc_idx)c;
    }
  }
  if (nin > 2 && !oc_isempty(in[2])) {
    OV *sz = in[2];
    if (oc_numel(sz) >= 2) {
      if (sz->re[0] < R || sz->re[1] < C) oc_error("accumarray: dimensions mismatch");
      R = (oc_idx)sz->re[0];
      C = (oc_idx)sz->re[1];
    }
  }
  if (nin > 3 && !oc_isempty(in[3])) fn = in[3];
  if (nin > 4 && !oc_isempty(in[4])) fill = lb_scal(in[4], "accumarray");
  o = lb_dmat(R, C);
  if (!fn) {
    char *touched = (char *)oc_calloc((size_t)(R * C > 0 ? R * C : 1), 1);
    for (k = 0; k < ns; k++) {
      oc_idx r = (oc_idx)subs->re[k] - 1, c = twod ? (oc_idx)subs->re[k + subs->r] - 1 : 0;
      o->re[r + c * R] += oc_numel(vals) == 1 ? vals->re[0] : vals->re[k];
      touched[r + c * R] = 1;
    }
    if (fill != 0)
      for (k = 0; k < R * C; k++) if (!touched[k]) o->re[k] = fill;
    free(touched);
  } else {
    oc_idx cell, cnt;
    double *buf = (double *)oc_malloc((size_t)(ns > 0 ? ns : 1) * sizeof(double));
    for (cell = 0; cell < R * C; cell++) {
      OV *arg, *res = NULL;
      cnt = 0;
      for (k = 0; k < ns; k++) {
        oc_idx r = (oc_idx)subs->re[k] - 1, c = twod ? (oc_idx)subs->re[k + subs->r] - 1 : 0;
        if (r + c * R == cell) buf[cnt++] = oc_numel(vals) == 1 ? vals->re[0] : vals->re[k];
      }
      if (cnt == 0) { o->re[cell] = fill; continue; }
      arg = lb_col_from(buf, cnt);
      oc_call(fn, 1, &arg, 1, &res);
      oc_unref(arg);
      if (!res) oc_error("accumarray: FCN must return a value");
      o->re[cell] = oc_to_double(res, "accumarray");
      oc_unref(res);
    }
    free(buf);
  }
  out[0] = o;
}

/* ------------------------------------------------------------------ */
/* Differences, products, integration                                  */
/* ------------------------------------------------------------------ */
static OV *lb_diff1(const OV *x, int dim) {
  OV *o;
  oc_idx i, j;
  int cplx = x->im != NULL;
  int cls = (oc_isint_cls(x->cls) || x->cls == OC_SINGLE) ? x->cls : OC_DOUBLE;
  if (dim == 1) {
    oc_idx R = x->r > 0 ? x->r - 1 : 0;
    o = cplx ? oc_alloc_cplx((oc_class)cls, R, x->c) : oc_alloc((oc_class)cls, R, x->c);
    for (j = 0; j < x->c; j++)
      for (i = 0; i < R; i++) {
        o->re[i + j * R] = x->re[i + 1 + j * x->r] - x->re[i + j * x->r];
        if (cplx) o->im[i + j * R] = x->im[i + 1 + j * x->r] - x->im[i + j * x->r];
      }
  } else {
    oc_idx C = x->c > 0 ? x->c - 1 : 0;
    o = cplx ? oc_alloc_cplx((oc_class)cls, x->r, C) : oc_alloc((oc_class)cls, x->r, C);
    for (j = 0; j < C; j++)
      for (i = 0; i < x->r; i++) {
        o->re[i + j * x->r] = x->re[i + (j + 1) * x->r] - x->re[i + j * x->r];
        if (cplx) o->im[i + j * x->r] = x->im[i + (j + 1) * x->r] - x->im[i + j * x->r];
      }
  }
  lb_fixcls(o);
  return o;
}
OCB(diff) {
  OV *x, *cur;
  oc_idx k = 1, t;
  int dim;
  OC_BI_PROLOGUE;
  oc_nargchk("diff", nin, 1, 3);
  x = in[0];
  lb_req_num(x, "diff");
  if (nin > 1 && !oc_isempty(in[1])) {
    double kk = lb_scal(in[1], "diff");
    if (!(kk >= 0) || kk != floor(kk)) oc_error("diff: order K must be non-negative");
    k = (oc_idx)kk;
  }
  if (nin > 2) dim = lb_getdim(in[2], "diff");
  if (oc_ndims(x) > 2) {
    int dd = nin > 2 ? dim : lb_defdim(x);
    if (dd >= 2) {
      OV *a[3], *ko = oc_scalar((double)k);
      a[1] = ko;
      if (lb_along(oc_bi_diff, x, dd, 3, a, 2, 1, out)) {
        oc_unref(ko);
        return;
      }
      oc_unref(ko);
    }
  }
  else dim = lb_defdim(x);
  cur = oc_ref(x);
  if (cur->cls == OC_LOGICAL || cur->cls == OC_CHAR) { OV *t2 = oc_convert(cur, OC_DOUBLE); oc_unref(cur); cur = t2; }
  for (t = 0; t < k; t++) {
    OV *nx;
    if (dim > 2) {
      /* differencing along a singleton (3rd) dimension yields an empty array */
      oc_unref(cur);
      cur = lb_dmat(x->r, 0);
      break;
    }
    nx = lb_diff1(cur, dim);
    oc_unref(cur);
    cur = nx;
  }
  out[0] = cur;
}

OCB(dot) {
  OV *a, *b, *o;
  OC_BI_PROLOGUE;
  oc_nargchk("dot", nin, 2, 3);
  a = in[0];
  b = in[1];
  lb_req_num(a, "dot");
  lb_req_num(b, "dot");
  if ((a->r == 1 || a->c == 1) && (b->r == 1 || b->c == 1) && nin == 2) {
    oc_idx n = oc_numel(a), k;
    double s = 0, si = 0;
    if (n != oc_numel(b)) oc_error("dot: sizes of X and Y must match");
    for (k = 0; k < n; k++) {
      double ar = a->re[k], ai = -lb_im(a, k), br = b->re[k], bi = lb_im(b, k);
      s += ar * br - ai * bi;
      si += ar * bi + ai * br;
    }
    out[0] = si != 0 ? oc_complex(s, si) : oc_scalar(s);
    return;
  }
  {
    OV *ca, *p, *args[2];
    int dim = nin > 2 ? lb_getdim(in[2], "dot") : lb_defdim(a);
    if (a->r != b->r || a->c != b->c) oc_error("dot: sizes of X and Y must match");
    ca = oc_unary(OC_OP_CTRANSPOSE, a);
    {
      OV *cc = oc_unary(OC_OP_TRANSPOSE, ca); /* conj(a) */
      oc_unref(ca);
      ca = cc;
    }
    p = oc_binary(OC_OP_EMUL, ca, b);
    oc_unref(ca);
    o = lb_reduce("dot", p, LB_SUM, dim, 1, 1);
    oc_unref(p);
    (void)args;
    out[0] = o;
  }
}

OCB(cross) {
  OV *a, *b, *o;
  oc_idx j;
  OC_BI_PROLOGUE;
  oc_nargchk("cross", nin, 2, 3);
  a = in[0];
  b = in[1];
  lb_req_num(a, "cross");
  lb_req_num(b, "cross");
  if (a->im || b->im) oc_error("cross: complex input not supported");
  if (oc_numel(a) == 3 && oc_numel(b) == 3 && (a->r == 1 || a->c == 1)) {
    const double *x = a->re, *y = b->re;
    o = oc_alloc((oc_class)lb_rescls(a, b), a->r, a->c); oc_copy_dims(o, a);
    o->re[0] = x[1] * y[2] - x[2] * y[1];
    o->re[1] = x[2] * y[0] - x[0] * y[2];
    o->re[2] = x[0] * y[1] - x[1] * y[0];
    out[0] = o;
    return;
  }
  if (a->r != b->r || a->c != b->c) oc_error("cross: X and Y must have the same dimensions");
  if (a->r == 3) {
    o = lb_dmat(3, a->c);
    for (j = 0; j < a->c; j++) {
      const double *x = a->re + 3 * j, *y = b->re + 3 * j;
      o->re[3 * j] = x[1] * y[2] - x[2] * y[1];
      o->re[3 * j + 1] = x[2] * y[0] - x[0] * y[2];
      o->re[3 * j + 2] = x[0] * y[1] - x[1] * y[0];
    }
  } else if (a->c == 3) {
    oc_idx R = a->r, i;
    o = lb_dmat(R, 3);
    for (i = 0; i < R; i++) {
      double x0 = a->re[i], x1 = a->re[i + R], x2 = a->re[i + 2 * R];
      double y0 = b->re[i], y1 = b->re[i + R], y2 = b->re[i + 2 * R];
      o->re[i] = x1 * y2 - x2 * y1;
      o->re[i + R] = x2 * y0 - x0 * y2;
      o->re[i + 2 * R] = x0 * y1 - x1 * y0;
    }
  } else {
    oc_error("cross: must have at least one dimension with 3 elements");
  }
  out[0] = o;
}

/* trapz: implemented in octrt_num.c (shares argument handling with cumtrapz) */

/* ------------------------------------------------------------------ */
/* Dense linear algebra kernels (real, column-major)                    */
/* ------------------------------------------------------------------ */
#define LB_A(M, ld, i, j) (M)[(i) + (j) * (ld)]

/* LU with partial pivoting of an m x n matrix in place; piv[k] = row swapped
 * with row k. Returns 0 or the (1-based) index of the first zero pivot. */
static oc_idx lb_getrf(double *A, oc_idx m, oc_idx n, oc_idx *piv) {
  oc_idx k, i, j, kmax = m < n ? m : n, info = 0;
  for (k = 0; k < kmax; k++) {
    oc_idx p = k;
    double best = fabs(LB_A(A, m, k, k)), pv;
    for (i = k + 1; i < m; i++)
      if (fabs(LB_A(A, m, i, k)) > best) { best = fabs(LB_A(A, m, i, k)); p = i; }
    piv[k] = p;
    if (p != k)
      for (j = 0; j < n; j++) { double t = LB_A(A, m, k, j); LB_A(A, m, k, j) = LB_A(A, m, p, j); LB_A(A, m, p, j) = t; }
    pv = LB_A(A, m, k, k);
    if (pv == 0) { if (!info) info = k + 1; continue; }
    for (i = k + 1; i < m; i++) LB_A(A, m, i, k) /= pv;
    for (j = k + 1; j < n; j++) {
      double akj = LB_A(A, m, k, j);
      if (akj == 0) continue;
      for (i = k + 1; i < m; i++) LB_A(A, m, i, j) -= LB_A(A, m, i, k) * akj;
    }
  }
  return info;
}

/* solve A x = b in place using LU factors (square n) */
static void lb_getrs(const double *LU, oc_idx n, const oc_idx *piv, double *b) {
  oc_idx i, k;
  for (k = 0; k < n; k++)
    if (piv[k] != k) { double t = b[k]; b[k] = b[piv[k]]; b[piv[k]] = t; }
  for (k = 0; k < n; k++) {
    double bk = b[k];
    if (bk != 0)
      for (i = k + 1; i < n; i++) b[i] -= LB_A(LU, n, i, k) * bk;
  }
  for (k = n - 1; k >= 0; k--) {
    b[k] /= LB_A(LU, n, k, k);
    if (b[k] != 0)
      for (i = 0; i < k; i++) b[i] -= LB_A(LU, n, i, k) * b[k];
  }
}
/* solve A^T x = b using LU factors */
static void lb_getrs_t(const double *LU, oc_idx n, const oc_idx *piv, double *b) {
  oc_idx i, k;
  for (k = 0; k < n; k++) {
    double s = b[k];
    for (i = 0; i < k; i++) s -= LB_A(LU, n, i, k) * b[i];
    b[k] = s / LB_A(LU, n, k, k);
  }
  for (k = n - 1; k >= 0; k--) {
    double s = b[k];
    for (i = k + 1; i < n; i++) s -= LB_A(LU, n, i, k) * b[i];
    b[k] = s;
  }
  for (k = n - 1; k >= 0; k--)
    if (piv[k] != k) { double t = b[k]; b[k] = b[piv[k]]; b[piv[k]] = t; }
}

static double lb_norm1(const double *A, oc_idx m, oc_idx n) {
  oc_idx i, j;
  double best = 0;
  for (j = 0; j < n; j++) {
    double s = 0;
    for (i = 0; i < m; i++) s += fabs(LB_A(A, m, i, j));
    if (s > best || isnan(s)) best = s;
  }
  return best;
}

/* Hager/Higham estimate of 1-norm reciprocal condition number from LU */
static double lb_rcond_lu(const double *LU, oc_idx n, const oc_idx *piv, double anorm) {
  double *x, *y, est = 0, ainv;
  oc_idx i, it, j = 0;
  if (n == 0) return INFINITY;
  for (i = 0; i < n; i++) if (LB_A(LU, n, i, i) == 0) return 0;
  if (anorm == 0) return 0;
  x = (double *)oc_malloc((size_t)n * sizeof(double));
  y = (double *)oc_malloc((size_t)n * sizeof(double));
  for (i = 0; i < n; i++) x[i] = 1.0 / (double)n;
  for (it = 0; it < 5; it++) {
    double ny = 0, zmax = -1, ztx = 0;
    oc_idx jn = 0;
    memcpy(y, x, (size_t)n * sizeof(double));
    lb_getrs(LU, n, piv, y);
    for (i = 0; i < n; i++) ny += fabs(y[i]);
    if (it > 0 && ny <= est) { break; }
    est = ny;
    for (i = 0; i < n; i++) y[i] = y[i] >= 0 ? 1.0 : -1.0;
    lb_getrs_t(LU, n, piv, y);
    for (i = 0; i < n; i++) {
      ztx += y[i] * x[i];
      if (fabs(y[i]) > zmax) { zmax = fabs(y[i]); jn = i; }
    }
    if (it > 0 && (zmax <= ztx || jn == j)) break;
    j = jn;
    for (i = 0; i < n; i++) x[i] = 0;
    x[j] = 1;
  }
  /* alternative estimate (Higham) for robustness */
  {
    double alt = 0, sgn = 1;
    for (i = 0; i < n; i++) { x[i] = sgn * (1.0 + (double)i / (double)(n > 1 ? n - 1 : 1)); sgn = -sgn; }
    lb_getrs(LU, n, piv, x);
    for (i = 0; i < n; i++) alt += fabs(x[i]);
    alt = 2 * alt / (3.0 * (double)n);
    if (alt > est) est = alt;
  }
  free(x);
  free(y);
  ainv = est;
  if (!isfinite(ainv)) return 0;
  return 1.0 / (anorm * ainv);
}

static void lb_warn_singular(double rc) {
  if (rc == 0 || isnan(rc)) oc_warning_id("Octave:singular-matrix", "matrix singular to machine precision");
  else oc_warning_id("Octave:nearly-singular-matrix", "matrix singular to machine precision, rcond = %g", rc);
}

/* one-sided Jacobi SVD for m >= n: A (m x n) -> U (m x n), s (n), V (n x n) */
static void lb_svd_tall(const double *A, oc_idx m, oc_idx n, double *U, double *s, double *V) {
  oc_idx i, j, p, q;
  int sweep, rot;
  memcpy(U, A, (size_t)(m * n) * sizeof(double));
  for (j = 0; j < n; j++)
    for (i = 0; i < n; i++) LB_A(V, n, i, j) = i == j ? 1 : 0;
  for (sweep = 0; sweep < 80; sweep++) {
    rot = 0;
    for (p = 0; p < n - 1; p++)
      for (q = p + 1; q < n; q++) {
        double alpha = 0, beta = 0, gamma = 0, zeta, t, c, sn;
        double *up = U + p * m, *uq = U + q * m;
        for (i = 0; i < m; i++) { alpha += up[i] * up[i]; beta += uq[i] * uq[i]; gamma += up[i] * uq[i]; }
        if (gamma == 0 || fabs(gamma) <= DBL_EPSILON * sqrt(alpha * beta)) continue;
        rot = 1;
        zeta = (beta - alpha) / (2 * gamma);
        t = (zeta >= 0 ? 1.0 : -1.0) / (fabs(zeta) + sqrt(1 + zeta * zeta));
        c = 1 / sqrt(1 + t * t);
        sn = c * t;
        for (i = 0; i < m; i++) {
          double a = up[i], b = uq[i];
          up[i] = c * a - sn * b;
          uq[i] = sn * a + c * b;
        }
        for (i = 0; i < n; i++) {
          double a = LB_A(V, n, i, p), b = LB_A(V, n, i, q);
          LB_A(V, n, i, p) = c * a - sn * b;
          LB_A(V, n, i, q) = sn * a + c * b;
        }
      }
    if (!rot) break;
  }
  for (j = 0; j < n; j++) {
    double nr = 0;
    for (i = 0; i < m; i++) nr += LB_A(U, m, i, j) * LB_A(U, m, i, j);
    nr = sqrt(nr);
    s[j] = nr;
    if (nr > 0)
      for (i = 0; i < m; i++) LB_A(U, m, i, j) /= nr;
  }
  /* sort descending */
  for (j = 0; j < n; j++) {
    oc_idx b = j;
    for (p = j + 1; p < n; p++) if (s[p] > s[b]) b = p;
    if (b != j) {
      double t = s[j]; s[j] = s[b]; s[b] = t;
      for (i = 0; i < m; i++) { t = LB_A(U, m, i, j); LB_A(U, m, i, j) = LB_A(U, m, i, b); LB_A(U, m, i, b) = t; }
      for (i = 0; i < n; i++) { t = LB_A(V, n, i, j); LB_A(V, n, i, j) = LB_A(V, n, i, b); LB_A(V, n, i, b) = t; }
    }
  }
}

/* fill columns j with valid[j]==0 (and keep valid ones) to an orthonormal set */
static void lb_orth_complete(double *Q, oc_idx m, oc_idx ncol, char *valid) {
  oc_idx j, i, cand = 0, k;
  double *v = (double *)oc_malloc((size_t)(m > 0 ? m : 1) * sizeof(double));
  for (j = 0; j < ncol; j++) {
    if (valid[j]) continue;
    for (; cand < m + ncol; cand++) {
      double nr;
      int pass;
      for (i = 0; i < m; i++) v[i] = (i == cand % m) ? 1 : 0;
      for (pass = 0; pass < 2; pass++)
        for (k = 0; k < ncol; k++) {
          double d = 0;
          if (!valid[k]) continue;
          for (i = 0; i < m; i++) d += LB_A(Q, m, i, k) * v[i];
          for (i = 0; i < m; i++) v[i] -= d * LB_A(Q, m, i, k);
        }
      nr = 0;
      for (i = 0; i < m; i++) nr += v[i] * v[i];
      nr = sqrt(nr);
      if (nr > 1e-3) {
        for (i = 0; i < m; i++) LB_A(Q, m, i, j) = v[i] / nr;
        valid[j] = 1;
        cand++;
        break;
      }
    }
  }
  free(v);
}

/* thin SVD for any shape: U (m x k), s (k), V (n x k), k = min(m, n) */
static void lb_svd_thin(const double *A, oc_idx m, oc_idx n, double **U, double **s, double **V) {
  oc_idx k = m < n ? m : n;
  *s = (double *)oc_malloc((size_t)(k > 0 ? k : 1) * sizeof(double));
  if (m >= n) {
    *U = (double *)oc_malloc((size_t)(m * n > 0 ? m * n : 1) * sizeof(double));
    *V = (double *)oc_malloc((size_t)(n * n > 0 ? n * n : 1) * sizeof(double));
    lb_svd_tall(A, m, n, *U, *s, *V);
  } else {
    double *At = (double *)oc_malloc((size_t)(m * n) * sizeof(double));
    oc_idx i, j;
    for (j = 0; j < n; j++)
      for (i = 0; i < m; i++) LB_A(At, n, j, i) = LB_A(A, m, i, j);
    *V = (double *)oc_malloc((size_t)(m * n) * sizeof(double));
    *U = (double *)oc_malloc((size_t)(m * m) * sizeof(double));
    lb_svd_tall(At, n, m, *V, *s, *U);
    free(At);
  }
}

/* minimum-norm least squares solution X = pinv(A) * B with tolerance tol (<0: eps*s1) */
static double *lb_lstsq(const double *A, oc_idx m, oc_idx n, const double *B, oc_idx nb, double tol, oc_idx *rank) {
  double *U, *s, *V, *X, *tmp;
  oc_idx k = m < n ? m : n, i, j, c, r = 0;
  X = (double *)oc_calloc((size_t)(n * nb > 0 ? n * nb : 1), sizeof(double));
  if (k == 0) { if (rank) *rank = 0; return X; }
  lb_svd_thin(A, m, n, &U, &s, &V);
  if (tol < 0) tol = DBL_EPSILON * s[0];
  tmp = (double *)oc_malloc((size_t)k * sizeof(double));
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  for (c = 0; c < nb; c++) {
    for (i = 0; i < r; i++) {
      double d = 0;
      for (j = 0; j < m; j++) d += LB_A(U, m, j, i) * LB_A(B, m, j, c);
      tmp[i] = d / s[i];
    }
    for (j = 0; j < n; j++) {
      double d = 0;
      for (i = 0; i < r; i++) d += LB_A(V, n, j, i) * tmp[i];
      LB_A(X, n, j, c) = d;
    }
  }
  if (rank) *rank = r;
  free(tmp);
  free(U);
  free(s);
  free(V);
  return X;
}

/* Householder QR with LAPACK sign conventions. W (m x n) is overwritten with R
 * in the upper triangle and reflectors below; tau has min(m,n) entries.
 * If jpvt != NULL performs column pivoting (jpvt receives 0-based perm). */
static void lb_geqrf(double *W, oc_idx m, oc_idx n, double *tau, oc_idx *jpvt) {
  oc_idx k = m < n ? m : n, j, i, c;
  double *cn = NULL;
  if (jpvt) {
    cn = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
    for (c = 0; c < n; c++) {
      double s2 = 0;
      jpvt[c] = c;
      for (i = 0; i < m; i++) s2 += LB_A(W, m, i, c) * LB_A(W, m, i, c);
      cn[c] = s2;
    }
  }
  for (j = 0; j < k; j++) {
    double alpha, xnorm = 0, beta;
    if (jpvt) {
      oc_idx best = j;
      for (c = j; c < n; c++) {
        double s2 = 0;
        for (i = j; i < m; i++) s2 += LB_A(W, m, i, c) * LB_A(W, m, i, c);
        cn[c] = s2;
        if (cn[c] > cn[best]) best = c;
      }
      if (best != j) {
        oc_idx tp = jpvt[j];
        jpvt[j] = jpvt[best];
        jpvt[best] = tp;
        for (i = 0; i < m; i++) { double t = LB_A(W, m, i, j); LB_A(W, m, i, j) = LB_A(W, m, i, best); LB_A(W, m, i, best) = t; }
      }
    }
    alpha = LB_A(W, m, j, j);
    for (i = j + 1; i < m; i++) xnorm += LB_A(W, m, i, j) * LB_A(W, m, i, j);
    xnorm = sqrt(xnorm);
    if (xnorm == 0) { tau[j] = 0; continue; }
    beta = -copysign(hypot(alpha, xnorm), alpha);
    tau[j] = (beta - alpha) / beta;
    for (i = j + 1; i < m; i++) LB_A(W, m, i, j) /= (alpha - beta);
    LB_A(W, m, j, j) = beta;
    for (c = j + 1; c < n; c++) {
      double d = LB_A(W, m, j, c);
      for (i = j + 1; i < m; i++) d += LB_A(W, m, i, j) * LB_A(W, m, i, c);
      d *= tau[j];
      LB_A(W, m, j, c) -= d;
      for (i = j + 1; i < m; i++) LB_A(W, m, i, c) -= d * LB_A(W, m, i, j);
    }
  }
  free(cn);
}
/* form Q (m x qc) from reflectors */
static void lb_orgqr(const double *W, oc_idx m, oc_idx n, const double *tau, double *Q, oc_idx qc) {
  oc_idx k = m < n ? m : n, j, i, c;
  for (c = 0; c < qc; c++)
    for (i = 0; i < m; i++) LB_A(Q, m, i, c) = i == c ? 1 : 0;
  for (j = k - 1; j >= 0; j--) {
    if (tau[j] == 0) continue;
    for (c = 0; c < qc; c++) {
      double d = LB_A(Q, m, j, c);
      for (i = j + 1; i < m; i++) d += LB_A(W, m, i, j) * LB_A(Q, m, i, c);
      d *= tau[j];
      LB_A(Q, m, j, c) -= d;
      for (i = j + 1; i < m; i++) LB_A(Q, m, i, c) -= d * LB_A(W, m, i, j);
    }
  }
}

/* Cholesky: upper R with R'R = A (uses upper triangle). Returns 0 or failing column (1-based). */
static oc_idx lb_potrf(const double *A, oc_idx n, double *R) {
  oc_idx i, j, k;
  memset(R, 0, (size_t)(n * n) * sizeof(double));
  for (j = 0; j < n; j++) {
    double s = LB_A(A, n, j, j);
    for (k = 0; k < j; k++) s -= LB_A(R, n, k, j) * LB_A(R, n, k, j);
    if (!(s > 0)) return j + 1;
    LB_A(R, n, j, j) = sqrt(s);
    for (i = j + 1; i < n; i++) {
      double t = LB_A(A, n, j, i);
      for (k = 0; k < j; k++) t -= LB_A(R, n, k, j) * LB_A(R, n, k, i);
      LB_A(R, n, j, i) = t / LB_A(R, n, j, j);
    }
  }
  return 0;
}

static int lb_is_upper(const double *A, oc_idx n) {
  oc_idx i, j;
  for (j = 0; j < n; j++)
    for (i = j + 1; i < n; i++) if (LB_A(A, n, i, j) != 0) return 0;
  return 1;
}
static int lb_is_lower(const double *A, oc_idx n) {
  oc_idx i, j;
  for (j = 0; j < n; j++)
    for (i = 0; i < j; i++) if (LB_A(A, n, i, j) != 0) return 0;
  return 1;
}

/* 1-norm rcond for triangular matrix by explicit inverse norm estimate */
static double lb_rcond_tri(const double *T, oc_idx n, int upper) {
  /* build LU-like structure: for upper, A = I*U (piv identity, unit L) */
  double *LU = (double *)oc_calloc((size_t)(n * n), sizeof(double)), rc;
  oc_idx *piv = (oc_idx *)oc_malloc((size_t)n * sizeof(oc_idx)), i, j;
  for (i = 0; i < n; i++) piv[i] = i;
  if (upper) {
    for (j = 0; j < n; j++) for (i = 0; i <= j; i++) LB_A(LU, n, i, j) = LB_A(T, n, i, j);
    rc = lb_rcond_lu(LU, n, piv, lb_norm1(T, n, n));
  } else {
    /* lower triangular: rcond(L) == rcond(L') in 1-norm/inf-norm duality; use transpose */
    for (j = 0; j < n; j++) for (i = 0; i <= j; i++) LB_A(LU, n, i, j) = LB_A(T, n, j, i);
    {
      double nrm = 0;
      for (i = 0; i < n; i++) {
        double s = 0;
        for (j = 0; j < n; j++) s += fabs(LB_A(T, n, i, j));
        if (s > nrm) nrm = s;
      }
      rc = lb_rcond_lu(LU, n, piv, nrm); /* ||L'||_1 == ||L||_inf */
    }
  }
  free(LU);
  free(piv);
  return rc;
}

/* Solve square real system A X = B (A n x n, B n x nb). Returns new X. */
static double *lb_solve_square(const double *A, oc_idx n, const double *B, oc_idx nb, int warn) {
  double *X = lb_dup(B, n * nb), rc;
  oc_idx c, i, k;
  if (n == 0) return X;
  if (lb_is_upper(A, n)) {
    int sing = 0;
    for (i = 0; i < n; i++) if (LB_A(A, n, i, i) == 0) sing = 1;
    rc = sing ? 0 : lb_rcond_tri(A, n, 1);
    if (rc < DBL_EPSILON) {
      if (warn) lb_warn_singular(rc);
      free(X);
      return lb_lstsq(A, n, n, B, nb, -1, NULL);
    }
    for (c = 0; c < nb; c++) {
      double *x = X + c * n;
      for (k = n - 1; k >= 0; k--) {
        x[k] /= LB_A(A, n, k, k);
        for (i = 0; i < k; i++) x[i] -= LB_A(A, n, i, k) * x[k];
      }
    }
    return X;
  }
  if (lb_is_lower(A, n)) {
    int sing = 0;
    for (i = 0; i < n; i++) if (LB_A(A, n, i, i) == 0) sing = 1;
    rc = sing ? 0 : lb_rcond_tri(A, n, 0);
    if (rc < DBL_EPSILON) {
      if (warn) lb_warn_singular(rc);
      free(X);
      return lb_lstsq(A, n, n, B, nb, -1, NULL);
    }
    for (c = 0; c < nb; c++) {
      double *x = X + c * n;
      for (k = 0; k < n; k++) {
        x[k] /= LB_A(A, n, k, k);
        for (i = k + 1; i < n; i++) x[i] -= LB_A(A, n, i, k) * x[k];
      }
    }
    return X;
  }
  {
    double *LU = lb_dup(A, n * n), anorm = lb_norm1(A, n, n);
    oc_idx *piv = (oc_idx *)oc_malloc((size_t)n * sizeof(oc_idx)), info;
    info = lb_getrf(LU, n, n, piv);
    rc = info ? 0 : lb_rcond_lu(LU, n, piv, anorm);
    if (rc < DBL_EPSILON || isnan(rc)) {
      if (warn) lb_warn_singular(rc);
      free(LU);
      free(piv);
      free(X);
      return lb_lstsq(A, n, n, B, nb, -1, NULL);
    }
    for (c = 0; c < nb; c++) lb_getrs(LU, n, piv, X + c * n);
    free(LU);
    free(piv);
  }
  return X;
}

static void lb_req_real(const OV *x, const char *fn) {
  lb_req_num(x, fn);
  if (x->im) oc_error("%s: complex matrices are not supported", fn);
}

/* real double copy of the data of a numeric value */
static double *lb_data(const OV *x) { return lb_dup(x->re, oc_numel(x)); }

static OV *lb_wrap(double *d, oc_idx r, oc_idx c, int cls) {
  OV *o = oc_alloc((oc_class)cls, r, c);
  if (r > 0 && c > 0) memcpy(o->re, d, (size_t)(r * c) * sizeof(double));
  free(d);
  lb_fixcls(o);
  return o;
}

static int lb_lacls(const OV *a, const OV *b) {
  return (a->cls == OC_SINGLE || (b && b->cls == OC_SINGLE)) ? OC_SINGLE : OC_DOUBLE;
}

OV *oc_matmul(const OV *a, const OV *b) {
  oc_idx m, n, k, i, j, l;
  int cls, cplx;
  OV *o;
  if (oc_numel(a) == 1 || oc_numel(b) == 1) return oc_binary(OC_OP_EMUL, (OV *)a, (OV *)b);
  lb_req_num(a, "operator *");
  lb_req_num(b, "operator *");
  if (a->c != b->r)
    oc_error_id("Octave:nonconformant-args", "operator *: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)", (long long)a->r,
             (long long)a->c, (long long)b->r, (long long)b->c);
  m = a->r;
  k = a->c;
  n = b->c;
  cls = lb_rescls(a, b);
  cplx = a->im || b->im;
  o = cplx ? oc_alloc_cplx((oc_class)cls, m, n) : oc_alloc((oc_class)cls, m, n);
  if (!cplx) {
    const double *A = a->re, *B = b->re;
    double *C = o->re;
    for (j = 0; j < n; j++) {
      double *cj = C + j * m;
      for (l = 0; l < k; l++) {
        double blj = B[l + j * k];
        const double *al = A + l * m;
        for (i = 0; i < m; i++) cj[i] += al[i] * blj;
      }
    }
  } else {
    for (j = 0; j < n; j++)
      for (l = 0; l < k; l++) {
        double br = b->re[l + j * k], bi = lb_im(b, l + j * k);
        for (i = 0; i < m; i++) {
          double ar = a->re[i + l * m], ai = lb_im(a, i + l * m);
          o->re[i + j * m] += ar * br - ai * bi;
          o->im[i + j * m] += ar * bi + ai * br;
        }
      }
    oc_narrow(o);
  }
  lb_fixcls(o);
  return o;
}

OV *oc_mldivide(const OV *a, const OV *b) {
  oc_idx m, n, nb;
  double *X;
  int cls;
  if (oc_numel(a) == 1) return oc_binary(OC_OP_ELDIV, (OV *)a, (OV *)b);
  lb_req_num(a, "operator \\");
  lb_req_num(b, "operator \\");
  if (a->r != b->r)
    oc_error_id("Octave:nonconformant-args", "operator \\: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)", (long long)a->r,
             (long long)a->c, (long long)b->r, (long long)b->c);
  if (a->im || b->im) {
    /* complex solve via real 2n x 2n embedding: [Ar -Ai; Ai Ar][xr; xi] = [br; bi] */
    oc_idx i, j, M = a->r, N = a->c, NB = b->c;
    double *A2, *B2;
    OV *o;
    A2 = (double *)oc_calloc((size_t)(4 * M * N), sizeof(double));
    B2 = (double *)oc_calloc((size_t)(2 * M * NB), sizeof(double));
    for (j = 0; j < N; j++)
      for (i = 0; i < M; i++) {
        double ar = a->re[i + j * M], ai = lb_im(a, i + j * M);
        LB_A(A2, 2 * M, i, j) = ar;
        LB_A(A2, 2 * M, i, j + N) = -ai;
        LB_A(A2, 2 * M, i + M, j) = ai;
        LB_A(A2, 2 * M, i + M, j + N) = ar;
      }
    for (j = 0; j < NB; j++)
      for (i = 0; i < M; i++) {
        LB_A(B2, 2 * M, i, j) = b->re[i + j * M];
        LB_A(B2, 2 * M, i + M, j) = lb_im(b, i + j * M);
      }
    if (M == N) X = lb_solve_square(A2, 2 * M, B2, NB, 1);
    else X = lb_lstsq(A2, 2 * M, 2 * N, B2, NB, -1, NULL);
    o = oc_alloc_cplx((oc_class)lb_lacls(a, b), N, NB);
    for (j = 0; j < NB; j++)
      for (i = 0; i < N; i++) {
        o->re[i + j * N] = LB_A(X, 2 * N, i, j);
        o->im[i + j * N] = LB_A(X, 2 * N, i + N, j);
      }
    free(A2);
    free(B2);
    free(X);
    lb_fixcls(o);
    oc_narrow(o);
    return o;
  }
  m = a->r;
  n = a->c;
  nb = b->c;
  cls = lb_lacls(a, b);
  if (m == 0 || n == 0) return oc_alloc((oc_class)cls, n, nb);
  if (m == n) X = lb_solve_square(a->re, n, b->re, nb, 1);
  else X = lb_lstsq(a->re, m, n, b->re, nb, -1, NULL);
  return lb_wrap(X, n, nb, cls);
}

OV *oc_mrdivide(const OV *a, const OV *b) {
  OV *at, *bt, *x, *r;
  if (oc_numel(b) == 1) return oc_binary(OC_OP_EDIV, (OV *)a, (OV *)b);
  lb_req_num(a, "operator /");
  lb_req_num(b, "operator /");
  if (a->c != b->c)
    oc_error_id("Octave:nonconformant-args", "operator /: nonconformant arguments (op1 is %lldx%lld, op2 is %lldx%lld)", (long long)a->r,
             (long long)a->c, (long long)b->r, (long long)b->c);
  at = oc_transpose(a, 1);
  bt = oc_transpose(b, 1);
  x = oc_mldivide(bt, at);
  r = oc_transpose(x, 1);
  oc_unref(at);
  oc_unref(bt);
  oc_unref(x);
  return r;
}

OV *oc_inv(const OV *a, int warn) {
  oc_idx n, i;
  double *LU, *X, rc;
  oc_idx *piv, info;
  int cls;
  lb_req_num(a, "inverse");
  if (a->r != a->c) oc_error("inverse: argument must be a square matrix");
  n = a->r;
  cls = lb_lacls(a, NULL);
  if (a->im) {
    /* complex inverse via mldivide against identity */
    OV *I = oc_alloc(OC_DOUBLE, n, n), *r;
    for (i = 0; i < n; i++) I->re[i + i * n] = 1;
    r = oc_mldivide(a, I);
    oc_unref(I);
    return r;
  }
  if (n == 0) return oc_alloc((oc_class)cls, 0, 0);
  LU = lb_data(a);
  piv = (oc_idx *)oc_malloc((size_t)n * sizeof(oc_idx));
  info = lb_getrf(LU, n, n, piv);
  rc = info ? 0 : lb_rcond_lu(LU, n, piv, lb_norm1(a->re, n, n));
  if (info) {
    OV *o = oc_alloc((oc_class)cls, n, n);
    for (i = 0; i < n * n; i++) o->re[i] = INFINITY;
    if (warn) lb_warn_singular(0);
    free(LU);
    free(piv);
    return o;
  }
  X = (double *)oc_calloc((size_t)(n * n), sizeof(double));
  for (i = 0; i < n; i++) {
    X[i + i * n] = 1;
    lb_getrs(LU, n, piv, X + i * n);
  }
  if (warn && rc < DBL_EPSILON) lb_warn_singular(rc);
  free(LU);
  free(piv);
  return lb_wrap(X, n, n, cls);
}

OV *oc_mpower(const OV *a, const OV *b) {
  double p;
  OV *base, *acc;
  oc_idx n, i;
  if (oc_numel(a) == 1 && oc_numel(b) == 1) return oc_binary(OC_OP_EPOW, (OV *)a, (OV *)b);
  if (oc_numel(b) != 1) oc_error("operator ^: exponent must be a scalar for matrix power (scalar ^ matrix is not implemented)");
  lb_req_num(a, "operator ^");
  if (a->r != a->c) oc_error("for x^y, only square matrix arguments are permitted and one argument must be scalar.  Use .^ for elementwise power.");
  if (b->im) oc_error("operator ^: complex exponent not implemented for matrices");
  p = b->re[0];
  if (p != floor(p)) oc_error("operator ^: non-integer matrix power is not implemented");
  n = a->r;
  if (p < 0) { base = oc_inv(a, 1); p = -p; }
  else base = oc_ref((OV *)a);
  acc = oc_alloc((oc_class)lb_lacls(a, NULL), n, n);
  for (i = 0; i < n; i++) acc->re[i + i * n] = 1;
  while (p > 0) {
    if (fmod(p, 2) == 1) {
      OV *t = oc_matmul(acc, base);
      oc_unref(acc);
      acc = t;
    }
    p = floor(p / 2);
    if (p > 0) {
      OV *t = oc_matmul(base, base);
      oc_unref(base);
      base = t;
    }
  }
  oc_unref(base);
  return acc;
}

/* ------------------------------------------------------------------ */
/* Eigenvalues (ported from the public-domain JAMA algorithms)          */
/* ------------------------------------------------------------------ */
typedef struct {
  oc_idx n;
  double *V, *H, *d, *e, *ort;
} lb_eig;

#define LV(i, j) E->V[(i) + (j) * n]
#define LH(i, j) E->H[(i) + (j) * n]

static void lb_tred2(lb_eig *E) {
  oc_idx n = E->n, i, j, k;
  double *d = E->d, *e = E->e;
  for (j = 0; j < n; j++) d[j] = LV(n - 1, j);
  for (i = n - 1; i > 0; i--) {
    double scale = 0, h = 0;
    for (k = 0; k < i; k++) scale += fabs(d[k]);
    if (scale == 0) {
      e[i] = d[i - 1];
      for (j = 0; j < i; j++) { d[j] = LV(i - 1, j); LV(i, j) = 0; LV(j, i) = 0; }
    } else {
      double f, g, hh;
      for (k = 0; k < i; k++) { d[k] /= scale; h += d[k] * d[k]; }
      f = d[i - 1];
      g = sqrt(h);
      if (f > 0) g = -g;
      e[i] = scale * g;
      h = h - f * g;
      d[i - 1] = f - g;
      for (j = 0; j < i; j++) e[j] = 0;
      for (j = 0; j < i; j++) {
        f = d[j];
        LV(j, i) = f;
        g = e[j] + LV(j, j) * f;
        for (k = j + 1; k <= i - 1; k++) { g += LV(k, j) * d[k]; e[k] += LV(k, j) * f; }
        e[j] = g;
      }
      f = 0;
      for (j = 0; j < i; j++) { e[j] /= h; f += e[j] * d[j]; }
      hh = f / (h + h);
      for (j = 0; j < i; j++) e[j] -= hh * d[j];
      for (j = 0; j < i; j++) {
        f = d[j];
        g = e[j];
        for (k = j; k <= i - 1; k++) LV(k, j) -= (f * e[k] + g * d[k]);
        d[j] = LV(i - 1, j);
        LV(i, j) = 0;
      }
    }
    d[i] = h;
  }
  for (i = 0; i < n - 1; i++) {
    double h;
    LV(n - 1, i) = LV(i, i);
    LV(i, i) = 1;
    h = d[i + 1];
    if (h != 0) {
      for (k = 0; k <= i; k++) d[k] = LV(k, i + 1) / h;
      for (j = 0; j <= i; j++) {
        double g = 0;
        for (k = 0; k <= i; k++) g += LV(k, i + 1) * LV(k, j);
        for (k = 0; k <= i; k++) LV(k, j) -= g * d[k];
      }
    }
    for (k = 0; k <= i; k++) LV(k, i + 1) = 0;
  }
  for (j = 0; j < n; j++) { d[j] = LV(n - 1, j); LV(n - 1, j) = 0; }
  LV(n - 1, n - 1) = 1;
  e[0] = 0;
}

static void lb_tql2(lb_eig *E) {
  oc_idx n = E->n, i, j, k, l, m;
  double *d = E->d, *e = E->e, f = 0, tst1 = 0, eps = DBL_EPSILON;
  for (i = 1; i < n; i++) e[i - 1] = e[i];
  e[n - 1] = 0;
  for (l = 0; l < n; l++) {
    int iter = 0;
    tst1 = fmax(tst1, fabs(d[l]) + fabs(e[l]));
    m = l;
    while (m < n) {
      if (fabs(e[m]) <= eps * tst1) break;
      m++;
    }
    if (m >= n) m = n - 1;
    if (m > l) {
      do {
        double g = d[l], p = (d[l + 1] - g) / (2 * e[l]), r = hypot(p, 1.0), dl1, h, c, c2, c3, el1, s, s2;
        iter++;
        if (iter > 300) break;
        if (p < 0) r = -r;
        d[l] = e[l] / (p + r);
        d[l + 1] = e[l] * (p + r);
        dl1 = d[l + 1];
        h = g - d[l];
        for (i = l + 2; i < n; i++) d[i] -= h;
        f += h;
        p = d[m];
        c = 1; c2 = c; c3 = c;
        el1 = e[l + 1];
        s = 0; s2 = 0;
        for (i = m - 1; i >= l; i--) {
          c3 = c2;
          c2 = c;
          s2 = s;
          g = c * e[i];
          h = c * p;
          r = hypot(p, e[i]);
          e[i + 1] = s * r;
          s = e[i] / r;
          c = p / r;
          p = c * d[i] - s * g;
          d[i + 1] = h + s * (c * g + s * d[i]);
          for (k = 0; k < n; k++) {
            h = LV(k, i + 1);
            LV(k, i + 1) = s * LV(k, i) + c * h;
            LV(k, i) = c * LV(k, i) - s * h;
          }
        }
        p = -s * s2 * c3 * el1 * e[l] / dl1;
        e[l] = s * p;
        d[l] = c * p;
      } while (fabs(e[l]) > eps * tst1);
    }
    d[l] = d[l] + f;
    e[l] = 0;
  }
  for (i = 0; i < n - 1; i++) {
    double p = d[i];
    k = i;
    for (j = i + 1; j < n; j++) if (d[j] < p) { k = j; p = d[j]; }
    if (k != i) {
      d[k] = d[i];
      d[i] = p;
      for (j = 0; j < n; j++) { p = LV(j, i); LV(j, i) = LV(j, k); LV(j, k) = p; }
    }
  }
}

static void lb_orthes(lb_eig *E) {
  oc_idx n = E->n, low = 0, high = n - 1, m, i, j;
  double *ort = E->ort;
  for (m = low + 1; m <= high - 1; m++) {
    double scale = 0;
    for (i = m; i <= high; i++) scale += fabs(LH(i, m - 1));
    if (scale != 0) {
      double h = 0, g;
      for (i = high; i >= m; i--) { ort[i] = LH(i, m - 1) / scale; h += ort[i] * ort[i]; }
      g = sqrt(h);
      if (ort[m] > 0) g = -g;
      h = h - ort[m] * g;
      ort[m] = ort[m] - g;
      for (j = m; j < n; j++) {
        double f = 0;
        for (i = high; i >= m; i--) f += ort[i] * LH(i, j);
        f /= h;
        for (i = m; i <= high; i++) LH(i, j) -= f * ort[i];
      }
      for (i = 0; i <= high; i++) {
        double f = 0;
        for (j = high; j >= m; j--) f += ort[j] * LH(i, j);
        f /= h;
        for (j = m; j <= high; j++) LH(i, j) -= f * ort[j];
      }
      ort[m] = scale * ort[m];
      LH(m, m - 1) = scale * g;
    }
  }
  for (i = 0; i < n; i++)
    for (j = 0; j < n; j++) LV(i, j) = i == j ? 1 : 0;
  for (m = high - 1; m >= low + 1; m--) {
    if (LH(m, m - 1) != 0) {
      for (i = m + 1; i <= high; i++) ort[i] = LH(i, m - 1);
      for (j = m; j <= high; j++) {
        double g = 0;
        for (i = m; i <= high; i++) g += ort[i] * LV(i, j);
        g = (g / ort[m]) / LH(m, m - 1);
        for (i = m; i <= high; i++) LV(i, j) += g * ort[i];
      }
    }
  }
}

static void lb_cdiv2(double xr, double xi, double yr, double yi, double *cr, double *ci) {
  double r, d;
  if (fabs(yr) > fabs(yi)) {
    r = yi / yr; d = yr + r * yi;
    *cr = (xr + r * xi) / d;
    *ci = (xi - r * xr) / d;
  } else {
    r = yr / yi; d = yi + r * yr;
    *cr = (r * xr + xi) / d;
    *ci = (r * xi - xr) / d;
  }
}

static int lb_hqr2(lb_eig *E) {
  oc_idx nn = E->n, n = nn - 1, low = 0, high = nn - 1, i, j, k, l, m;
  double *d = E->d, *e = E->e;
  double eps = DBL_EPSILON, exshift = 0, p = 0, q = 0, r = 0, s = 0, z = 0, t, w, x, y, norm = 0;
  int iter = 0, total = 0;
  for (i = 0; i < nn; i++)
    for (j = (i - 1 > 0 ? i - 1 : 0); j < nn; j++) norm += fabs(E->H[i + j * nn]);
  (void)n;
  {
    oc_idx n2 = nn - 1;
#undef LH
#define LH(i, j) E->H[(i) + (j) * nn]
#undef LV
#define LV(i, j) E->V[(i) + (j) * nn]
    while (n2 >= low) {
      l = n2;
      while (l > low) {
        s = fabs(LH(l - 1, l - 1)) + fabs(LH(l, l));
        if (s == 0) s = norm;
        if (fabs(LH(l, l - 1)) < eps * s) break;
        l--;
      }
      if (l == n2) {
        LH(n2, n2) = LH(n2, n2) + exshift;
        d[n2] = LH(n2, n2);
        e[n2] = 0;
        n2--;
        iter = 0;
      } else if (l == n2 - 1) {
        w = LH(n2, n2 - 1) * LH(n2 - 1, n2);
        p = (LH(n2 - 1, n2 - 1) - LH(n2, n2)) / 2.0;
        q = p * p + w;
        z = sqrt(fabs(q));
        LH(n2, n2) = LH(n2, n2) + exshift;
        LH(n2 - 1, n2 - 1) = LH(n2 - 1, n2 - 1) + exshift;
        x = LH(n2, n2);
        if (q >= 0) {
          z = p >= 0 ? p + z : p - z;
          d[n2 - 1] = x + z;
          d[n2] = d[n2 - 1];
          if (z != 0) d[n2] = x - w / z;
          e[n2 - 1] = 0;
          e[n2] = 0;
          x = LH(n2, n2 - 1);
          s = fabs(x) + fabs(z);
          p = x / s;
          q = z / s;
          r = sqrt(p * p + q * q);
          p = p / r;
          q = q / r;
          for (j = n2 - 1; j < nn; j++) {
            z = LH(n2 - 1, j);
            LH(n2 - 1, j) = q * z + p * LH(n2, j);
            LH(n2, j) = q * LH(n2, j) - p * z;
          }
          for (i = 0; i <= n2; i++) {
            z = LH(i, n2 - 1);
            LH(i, n2 - 1) = q * z + p * LH(i, n2);
            LH(i, n2) = q * LH(i, n2) - p * z;
          }
          for (i = low; i <= high; i++) {
            z = LV(i, n2 - 1);
            LV(i, n2 - 1) = q * z + p * LV(i, n2);
            LV(i, n2) = q * LV(i, n2) - p * z;
          }
        } else {
          d[n2 - 1] = x + p;
          d[n2] = x + p;
          e[n2 - 1] = z;
          e[n2] = -z;
        }
        n2 = n2 - 2;
        iter = 0;
      } else {
        x = LH(n2, n2);
        y = 0;
        w = 0;
        if (l < n2) {
          y = LH(n2 - 1, n2 - 1);
          w = LH(n2, n2 - 1) * LH(n2 - 1, n2);
        }
        if (iter == 10) {
          exshift += x;
          for (i = low; i <= n2; i++) LH(i, i) -= x;
          s = fabs(LH(n2, n2 - 1)) + fabs(LH(n2 - 1, n2 - 2));
          x = y = 0.75 * s;
          w = -0.4375 * s * s;
        }
        if (iter == 30) {
          s = (y - x) / 2.0;
          s = s * s + w;
          if (s > 0) {
            s = sqrt(s);
            if (y < x) s = -s;
            s = x - w / ((y - x) / 2.0 + s);
            for (i = low; i <= n2; i++) LH(i, i) -= s;
            exshift += s;
            x = y = w = 0.964;
          }
        }
        iter++;
        if (++total > 100 * (int)(nn + 10)) return 0;
        m = n2 - 2;
        while (m >= l) {
          z = LH(m, m);
          r = x - z;
          s = y - z;
          p = (r * s - w) / LH(m + 1, m) + LH(m, m + 1);
          q = LH(m + 1, m + 1) - z - r - s;
          r = LH(m + 2, m + 1);
          s = fabs(p) + fabs(q) + fabs(r);
          p = p / s;
          q = q / s;
          r = r / s;
          if (m == l) break;
          if (fabs(LH(m, m - 1)) * (fabs(q) + fabs(r)) <
              eps * (fabs(p) * (fabs(LH(m - 1, m - 1)) + fabs(z) + fabs(LH(m + 1, m + 1)))))
            break;
          m--;
        }
        for (i = m + 2; i <= n2; i++) {
          LH(i, i - 2) = 0;
          if (i > m + 2) LH(i, i - 3) = 0;
        }
        for (k = m; k <= n2 - 1; k++) {
          int notlast = (k != n2 - 1);
          if (k != m) {
            p = LH(k, k - 1);
            q = LH(k + 1, k - 1);
            r = notlast ? LH(k + 2, k - 1) : 0;
            x = fabs(p) + fabs(q) + fabs(r);
            if (x == 0) continue;
            p = p / x;
            q = q / x;
            r = r / x;
          }
          s = sqrt(p * p + q * q + r * r);
          if (p < 0) s = -s;
          if (s != 0) {
            if (k != m) LH(k, k - 1) = -s * x;
            else if (l != m) LH(k, k - 1) = -LH(k, k - 1);
            p = p + s;
            x = p / s;
            y = q / s;
            z = r / s;
            q = q / p;
            r = r / p;
            for (j = k; j < nn; j++) {
              p = LH(k, j) + q * LH(k + 1, j);
              if (notlast) {
                p = p + r * LH(k + 2, j);
                LH(k + 2, j) = LH(k + 2, j) - p * z;
              }
              LH(k, j) = LH(k, j) - p * x;
              LH(k + 1, j) = LH(k + 1, j) - p * y;
            }
            for (i = 0; i <= (n2 < k + 3 ? n2 : k + 3); i++) {
              p = x * LH(i, k) + y * LH(i, k + 1);
              if (notlast) {
                p = p + z * LH(i, k + 2);
                LH(i, k + 2) = LH(i, k + 2) - p * r;
              }
              LH(i, k) = LH(i, k) - p;
              LH(i, k + 1) = LH(i, k + 1) - p * q;
            }
            for (i = low; i <= high; i++) {
              p = x * LV(i, k) + y * LV(i, k + 1);
              if (notlast) {
                p = p + z * LV(i, k + 2);
                LV(i, k + 2) = LV(i, k + 2) - p * r;
              }
              LV(i, k) = LV(i, k) - p;
              LV(i, k + 1) = LV(i, k + 1) - p * q;
            }
          }
        }
      }
    }
    if (norm == 0) return 1;
    for (n2 = nn - 1; n2 >= 0; n2--) {
      p = d[n2];
      q = e[n2];
      if (q == 0) {
        l = n2;
        LH(n2, n2) = 1.0;
        for (i = n2 - 1; i >= 0; i--) {
          w = LH(i, i) - p;
          r = 0;
          for (j = l; j <= n2; j++) r = r + LH(i, j) * LH(j, n2);
          if (e[i] < 0) {
            z = w;
            s = r;
          } else {
            l = i;
            if (e[i] == 0) {
              LH(i, n2) = w != 0 ? -r / w : -r / (eps * norm);
            } else {
              x = LH(i, i + 1);
              y = LH(i + 1, i);
              q = (d[i] - p) * (d[i] - p) + e[i] * e[i];
              t = (x * s - z * r) / q;
              LH(i, n2) = t;
              LH(i + 1, n2) = fabs(x) > fabs(z) ? (-r - w * t) / x : (-s - y * t) / z;
            }
            t = fabs(LH(i, n2));
            if ((eps * t) * t > 1)
              for (j = i; j <= n2; j++) LH(j, n2) = LH(j, n2) / t;
          }
        }
      } else if (q < 0) {
        double cr, ci;
        l = n2 - 1;
        if (fabs(LH(n2, n2 - 1)) > fabs(LH(n2 - 1, n2))) {
          LH(n2 - 1, n2 - 1) = q / LH(n2, n2 - 1);
          LH(n2 - 1, n2) = -(LH(n2, n2) - p) / LH(n2, n2 - 1);
        } else {
          lb_cdiv2(0.0, -LH(n2 - 1, n2), LH(n2 - 1, n2 - 1) - p, q, &cr, &ci);
          LH(n2 - 1, n2 - 1) = cr;
          LH(n2 - 1, n2) = ci;
        }
        LH(n2, n2 - 1) = 0.0;
        LH(n2, n2) = 1.0;
        for (i = n2 - 2; i >= 0; i--) {
          double ra = 0, sa = 0, vr, vi;
          for (j = l; j <= n2; j++) {
            ra = ra + LH(i, j) * LH(j, n2 - 1);
            sa = sa + LH(i, j) * LH(j, n2);
          }
          w = LH(i, i) - p;
          if (e[i] < 0) {
            z = w;
            r = ra;
            s = sa;
          } else {
            l = i;
            if (e[i] == 0) {
              lb_cdiv2(-ra, -sa, w, q, &cr, &ci);
              LH(i, n2 - 1) = cr;
              LH(i, n2) = ci;
            } else {
              x = LH(i, i + 1);
              y = LH(i + 1, i);
              vr = (d[i] - p) * (d[i] - p) + e[i] * e[i] - q * q;
              vi = (d[i] - p) * 2.0 * q;
              if (vr == 0.0 && vi == 0.0) vr = eps * norm * (fabs(w) + fabs(q) + fabs(x) + fabs(y) + fabs(z));
              lb_cdiv2(x * r - z * ra + q * sa, x * s - z * sa - q * ra, vr, vi, &cr, &ci);
              LH(i, n2 - 1) = cr;
              LH(i, n2) = ci;
              if (fabs(x) > (fabs(z) + fabs(q))) {
                LH(i + 1, n2 - 1) = (-ra - w * LH(i, n2 - 1) + q * LH(i, n2)) / x;
                LH(i + 1, n2) = (-sa - w * LH(i, n2) - q * LH(i, n2 - 1)) / x;
              } else {
                lb_cdiv2(-r - y * LH(i, n2 - 1), -s - y * LH(i, n2), z, q, &cr, &ci);
                LH(i + 1, n2 - 1) = cr;
                LH(i + 1, n2) = ci;
              }
            }
            t = fmax(fabs(LH(i, n2 - 1)), fabs(LH(i, n2)));
            if ((eps * t) * t > 1)
              for (j = i; j <= n2; j++) {
                LH(j, n2 - 1) = LH(j, n2 - 1) / t;
                LH(j, n2) = LH(j, n2) / t;
              }
          }
        }
      }
    }
    for (j = nn - 1; j >= low; j--)
      for (i = low; i <= high; i++) {
        z = 0.0;
        for (k = low; k <= (j < high ? j : high); k++) z = z + LV(i, k) * LH(k, j);
        LV(i, j) = z;
      }
  }
  return 1;
}
#undef LV
#undef LH

/* 2x2 symmetric case exactly as LAPACK dsteqr/dlaev2 does it (same signs). */
static void lb_eig_sym2(const double *A, double *w, double *V) {
  double a = A[0], b = A[2], c = A[3];
  double sm = a + c, df = a - c, adf = fabs(df), tb = b + b, ab = fabs(tb), acmx, acmn, rt, rt1, rt2, cs, ct, tn, cs1, sn1;
  int sgn1, sgn2;
  if (fabs(a) > fabs(c)) { acmx = a; acmn = c; } else { acmx = c; acmn = a; }
  if (adf > ab) rt = adf * sqrt(1 + (ab / adf) * (ab / adf));
  else if (adf < ab) rt = ab * sqrt(1 + (adf / ab) * (adf / ab));
  else rt = ab * sqrt(2.0);
  if (sm < 0) { rt1 = 0.5 * (sm - rt); sgn1 = -1; rt2 = (acmx / rt1) * acmn - (b / rt1) * b; }
  else if (sm > 0) { rt1 = 0.5 * (sm + rt); sgn1 = 1; rt2 = (acmx / rt1) * acmn - (b / rt1) * b; }
  else { rt1 = 0.5 * rt; rt2 = -0.5 * rt; sgn1 = 1; }
  if (df >= 0) { cs = df + rt; sgn2 = 1; } else { cs = df - rt; sgn2 = -1; }
  if (fabs(cs) > ab) { ct = -tb / cs; sn1 = 1 / sqrt(1 + ct * ct); cs1 = ct * sn1; }
  else if (ab == 0) { cs1 = 1; sn1 = 0; }
  else { tn = -cs / tb; cs1 = 1 / sqrt(1 + tn * tn); sn1 = tn * cs1; }
  if (sgn1 == sgn2) { tn = cs1; cs1 = -sn1; sn1 = tn; }
  if (b == 0) {
    /* already diagonal: dsteqr leaves Z = I and only sorts */
    w[0] = a; w[1] = c;
    V[0] = 1; V[1] = 0; V[2] = 0; V[3] = 1;
  } else {
    /* Z = [c -s; s c] holding (rt1, rt2) */
    w[0] = rt1; w[1] = rt2;
    V[0] = cs1; V[1] = sn1; V[2] = -sn1; V[3] = cs1;
  }
  if (w[1] < w[0]) {
    double t = w[0];
    w[0] = w[1]; w[1] = t;
    t = V[0]; V[0] = V[2]; V[2] = t;
    t = V[1]; V[1] = V[3]; V[3] = t;
  }
}

/* cyclic Jacobi for symmetric matrices: very accurate (exact on "nice" inputs) */
static void lb_eig_jacobi(const double *A, oc_idx n, double *w, double *V) {
  double *a = lb_dup(A, n * n);
  oc_idx p, q, r, i, j;
  int sweep;
#define LJA(i, j) a[(i) + (j) * n]
#define LJV(i, j) V[(i) + (j) * n]
  for (j = 0; j < n; j++)
    for (i = 0; i < n; i++) LJV(i, j) = i == j ? 1 : 0;
  for (sweep = 0; sweep < 100; sweep++) {
    double off = 0;
    for (q = 1; q < n; q++)
      for (p = 0; p < q; p++) off += fabs(LJA(p, q));
    if (off == 0) break;
    for (p = 0; p < n - 1; p++)
      for (q = p + 1; q < n; q++) {
        double apq = LJA(p, q), app = LJA(p, p), aqq = LJA(q, q), theta, t, c, s, tau;
        if (apq == 0) continue;
        if (sweep > 3 && fabs(app) + 100 * fabs(apq) == fabs(app) && fabs(aqq) + 100 * fabs(apq) == fabs(aqq)) {
          LJA(p, q) = LJA(q, p) = 0;
          continue;
        }
        theta = (aqq - app) / (2 * apq);
        if (fabs(theta) > 1e150) t = 1 / (2 * theta);
        else t = (theta >= 0 ? 1.0 : -1.0) / (fabs(theta) + sqrt(theta * theta + 1));
        c = 1 / sqrt(t * t + 1);
        s = t * c;
        tau = s / (1 + c);
        LJA(p, p) = app - t * apq;
        LJA(q, q) = aqq + t * apq;
        LJA(p, q) = LJA(q, p) = 0;
        for (r = 0; r < n; r++) {
          double arp, arq;
          if (r == p || r == q) continue;
          arp = LJA(r, p);
          arq = LJA(r, q);
          LJA(r, p) = LJA(p, r) = arp - s * (arq + tau * arp);
          LJA(r, q) = LJA(q, r) = arq + s * (arp - tau * arq);
        }
        for (r = 0; r < n; r++) {
          double vrp = LJV(r, p), vrq = LJV(r, q);
          LJV(r, p) = vrp - s * (vrq + tau * vrp);
          LJV(r, q) = vrq + s * (vrp - tau * vrq);
        }
      }
  }
  for (i = 0; i < n; i++) w[i] = LJA(i, i);
  for (i = 0; i < n - 1; i++) {
    oc_idx k = i;
    for (j = i + 1; j < n; j++) if (w[j] < w[k]) k = j;
    if (k != i) {
      double t = w[i];
      w[i] = w[k];
      w[k] = t;
      for (r = 0; r < n; r++) { t = LJV(r, i); LJV(r, i) = LJV(r, k); LJV(r, k) = t; }
    }
  }
#undef LJA
#undef LJV
  free(a);
}

/* Real eigen decomposition. vals: wr/wi (n); vecs: V (n x n, JAMA layout). */
static int lb_eig_real(const double *A, oc_idx n, double *wr, double *wi, double *V, int *symmetric) {
  lb_eig E;
  oc_idx i, j;
  int sym = 1, ok = 1;
  for (j = 0; j < n && sym; j++)
    for (i = 0; i < j; i++) if (A[i + j * n] != A[j + i * n]) { sym = 0; break; }
  E.n = n;
  E.V = V;
  E.d = wr;
  E.e = wi;
  E.H = NULL;
  E.ort = NULL;
  if (sym) {
    if (n == 1) { wr[0] = A[0]; V[0] = 1; }
    else if (n == 2) lb_eig_sym2(A, wr, V);
    else if (n <= 64) lb_eig_jacobi(A, n, wr, V);
    else {
      memcpy(V, A, (size_t)(n * n) * sizeof(double));
      lb_tred2(&E);
      lb_tql2(&E);
    }
    for (i = 0; i < n; i++) wi[i] = 0;
  } else {
    E.H = lb_dup(A, n * n);
    E.ort = (double *)oc_calloc((size_t)n, sizeof(double));
    lb_orthes(&E);
    ok = lb_hqr2(&E);
    free(E.H);
    free(E.ort);
  }
  *symmetric = sym;
  return ok;
}

OCB(eig) {
  OV *a;
  oc_idx n, i, j;
  double *wr, *wi, *V;
  int sym, anyc = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("eig", nin, 1, 3);
  a = in[0];
  lb_req_num(a, "eig");
  if (nin > 1 && !(in[1]->cls == OC_CHAR)) oc_error("eig: the generalized eigenvalue problem is not supported");
  if (a->im) oc_error("eig: complex matrices are not supported");
  if (a->r != a->c) oc_error("eig: argument must be a square matrix");
  n = a->r;
  for (i = 0; i < n * n; i++) if (!isfinite(a->re[i])) oc_error("eig: input matrix must not contain Inf or NaN values");
  wr = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
  wi = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
  V = (double *)oc_calloc((size_t)(n * n > 0 ? n * n : 1), sizeof(double));
  if (n > 0 && !lb_eig_real(a->re, n, wr, wi, V, &sym)) oc_error("eig: QR iteration failed to converge");
  for (i = 0; i < n; i++) if (wi[i] != 0) anyc = 1;
  if (nout <= 1) {
    OV *o = anyc ? oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, 1) : oc_alloc((oc_class)lb_lacls(a, NULL), n, 1);
    for (i = 0; i < n; i++) { o->re[i] = wr[i]; if (anyc) o->im[i] = wi[i]; }
    lb_fixcls(o);
    out[0] = o;
  } else {
    OV *Vo = anyc ? oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, n) : oc_alloc((oc_class)lb_lacls(a, NULL), n, n);
    OV *D = anyc ? oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, n) : oc_alloc((oc_class)lb_lacls(a, NULL), n, n);
    for (j = 0; j < n; j++) {
      D->re[j + j * n] = wr[j];
      if (anyc) D->im[j + j * n] = wi[j];
      if (wi[j] == 0) {
        double nr = 0;
        for (i = 0; i < n; i++) nr += V[i + j * n] * V[i + j * n];
        nr = sqrt(nr);
        if (nr == 0) nr = 1;
        for (i = 0; i < n; i++) Vo->re[i + j * n] = V[i + j * n] / nr;
      } else if (wi[j] > 0 && j + 1 < n) {
        /* pair: hqr2 leaves (Re, Im) of the eigenvector of wr - i*wi in columns
         * j, j+1; so wr + i*wi (wi > 0) has v = V(:,j) - i V(:,j+1). */
        double nr = 0, best = -1, br = 1, bi = 0, mag;
        oc_idx bk = 0;
        for (i = 0; i < n; i++) {
          double vr = V[i + j * n], vi = -V[i + (j + 1) * n], m2 = vr * vr + vi * vi;
          nr += m2;
          if (m2 > best) { best = m2; bk = i; }
        }
        nr = sqrt(nr);
        br = V[bk + j * n];
        bi = -V[bk + (j + 1) * n];
        mag = hypot(br, bi);
        if (mag == 0) mag = 1;
        /* scale by conj(phase)/nr so the largest component is real */
        for (i = 0; i < n; i++) {
          double vr = V[i + j * n], vi = -V[i + (j + 1) * n];
          double cr = br / mag, ci = -bi / mag;
          double rr = (vr * cr - vi * ci) / nr, ii = (vr * ci + vi * cr) / nr;
          Vo->re[i + j * n] = rr;
          Vo->im[i + j * n] = ii;
          Vo->re[i + (j + 1) * n] = rr;
          Vo->im[i + (j + 1) * n] = -ii;
        }
        D->re[(j + 1) + (j + 1) * n] = wr[j + 1];
        D->im[(j + 1) + (j + 1) * n] = wi[j + 1];
        j++;
      }
    }
    (void)sym;
    lb_fixcls(Vo);
    lb_fixcls(D);
    out[0] = Vo;
    out[1] = D;
  }
  free(wr);
  free(wi);
  free(V);
}

OCB(svd) {
  OV *a;
  oc_idx m, n, k, i, j;
  double *U, *s, *V;
  int econ = 0, cls;
  OC_BI_PROLOGUE;
  oc_nargchk("svd", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "svd");
  if (nin > 1) econ = 1;
  m = a->r;
  n = a->c;
  k = m < n ? m : n;
  cls = lb_lacls(a, NULL);
  for (i = 0; i < m * n; i++) if (!isfinite(a->re[i])) oc_error("svd: cannot take SVD of matrix containing Inf or NaN values");
  if (k == 0) {
    if (nout <= 1) { out[0] = oc_alloc((oc_class)cls, 0, 1); return; }
    {
      OV *Uo = oc_alloc((oc_class)cls, m, econ ? 0 : m), *So = oc_alloc((oc_class)cls, econ ? 0 : m, econ ? 0 : n), *Vo = oc_alloc((oc_class)cls, n, econ ? 0 : n);
      for (i = 0; i < (econ ? 0 : m); i++) Uo->re[i + i * m] = 1;
      for (i = 0; i < (econ ? 0 : n); i++) Vo->re[i + i * n] = 1;
      out[0] = Uo; out[1] = So; if (nout > 2) out[2] = Vo; else oc_unref(Vo);
      return;
    }
  }
  lb_svd_thin(a->re, m, n, &U, &s, &V);
  if (nout <= 1) {
    OV *o = oc_alloc((oc_class)cls, k, 1);
    for (i = 0; i < k; i++) o->re[i] = s[i];
    lb_fixcls(o);
    out[0] = o;
  } else {
    oc_idx uc = econ ? k : m, vc = econ ? k : n;
    OV *Uo = oc_alloc((oc_class)cls, m, uc), *So = oc_alloc((oc_class)cls, econ ? k : m, econ ? k : n), *Vo = oc_alloc((oc_class)cls, n, vc);
    char *valid = (char *)oc_calloc((size_t)(m > n ? m : n) + 1, 1);
    for (j = 0; j < k; j++) {
      for (i = 0; i < m; i++) Uo->re[i + j * m] = U[i + j * m];
      valid[j] = s[j] > 0;
    }
    lb_orth_complete(Uo->re, m, uc, valid);
    memset(valid, 0, (size_t)(m > n ? m : n) + 1);
    for (j = 0; j < k; j++) {
      for (i = 0; i < n; i++) Vo->re[i + j * n] = V[i + j * n];
      valid[j] = 1;
    }
    lb_orth_complete(Vo->re, n, vc, valid);
    free(valid);
    for (i = 0; i < k; i++) So->re[i + i * So->r] = s[i];
    lb_fixcls(Uo);
    lb_fixcls(So);
    lb_fixcls(Vo);
    out[0] = Uo;
    out[1] = So;
    if (nout > 2) out[2] = Vo; else oc_unref(Vo);
  }
  free(U);
  free(s);
  free(V);
}

OCB(det) {
  OV *a;
  oc_idx n, i, *piv;
  double *LU, d = 1;
  OC_BI_PROLOGUE;
  oc_nargchk("det", nin, 1, 1);
  a = in[0];
  lb_req_real(a, "det");
  if (a->r != a->c) oc_error("det: A must be a square matrix");
  n = a->r;
  if (n == 0) { out[0] = oc_scalar(1); return; }
  LU = lb_data(a);
  piv = (oc_idx *)oc_malloc((size_t)n * sizeof(oc_idx));
  lb_getrf(LU, n, n, piv);
  for (i = 0; i < n; i++) {
    d *= LU[i + i * n];
    if (piv[i] != i) d = -d;
  }
  free(LU);
  free(piv);
  out[0] = oc_typed_scalar((oc_class)lb_lacls(a, NULL), d);
}

OCB(inv) {
  OV *a;
  OC_BI_PROLOGUE;
  oc_nargchk("inv", nin, 1, 1);
  a = in[0];
  lb_req_num(a, "inverse");
  if (a->r != a->c) oc_error("inverse: argument must be a square matrix");
  if (nout > 1 && !a->im) {
    oc_idx n = a->r, *piv;
    double *LU, rc;
    out[0] = oc_inv(a, 0);
    if (n == 0) { out[1] = oc_scalar(INFINITY); return; }
    LU = lb_data(a);
    piv = (oc_idx *)oc_malloc((size_t)n * sizeof(oc_idx));
    rc = lb_getrf(LU, n, n, piv) ? 0 : lb_rcond_lu(LU, n, piv, lb_norm1(a->re, n, n));
    free(LU);
    free(piv);
    out[1] = oc_scalar(rc);
    return;
  }
  if (oc_numel(a) == 1 && !a->im) {
    double v = a->re[0];
    if (v == 0) lb_warn_singular(0);
    out[0] = oc_typed_scalar((oc_class)lb_lacls(a, NULL), 1.0 / v);
    return;
  }
  out[0] = oc_inv(a, 1);
}

static OV *lb_pinv(const OV *a, double tol) {
  oc_idx m = a->r, n = a->c, k = m < n ? m : n, i, j, l, r = 0;
  double *U, *s, *V;
  OV *o = oc_alloc((oc_class)lb_lacls(a, NULL), n, m);
  if (k == 0) return o;
  lb_svd_thin(a->re, m, n, &U, &s, &V);
  if (tol < 0) tol = (double)(m > n ? m : n) * s[0] * DBL_EPSILON;
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  for (j = 0; j < m; j++)
    for (i = 0; i < n; i++) {
      double acc = 0;
      for (l = 0; l < r; l++) acc += V[i + l * n] * U[j + l * m] / s[l];
      o->re[i + j * n] = acc;
    }
  free(U);
  free(s);
  free(V);
  lb_fixcls(o);
  return o;
}
OCB(pinv) {
  OC_BI_PROLOGUE;
  oc_nargchk("pinv", nin, 1, 2);
  lb_req_real(in[0], "pinv");
  out[0] = lb_pinv(in[0], nin > 1 ? lb_scal(in[1], "pinv") : -1);
}

OCB(trace) {
  OV *a;
  oc_idx i;
  double s = 0, si = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("trace", nin, 1, 1);
  a = in[0];
  lb_req_num(a, "trace");
  if (a->r != a->c && !(oc_numel(a) == 0)) oc_error("trace: only valid on square matrix");
  for (i = 0; i < a->r && i < a->c; i++) { s += a->re[i + i * a->r]; si += lb_im(a, i + i * a->r); }
  out[0] = si != 0 ? oc_complex(s, si) : oc_scalar(s);
}

OCB(rank) {
  OV *a;
  oc_idx m, n, k, i, r = 0;
  double *U, *s, *V, tol;
  OC_BI_PROLOGUE;
  oc_nargchk("rank", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "rank");
  m = a->r;
  n = a->c;
  k = m < n ? m : n;
  if (k == 0) { out[0] = oc_scalar(0); return; }
  lb_svd_thin(a->re, m, n, &U, &s, &V);
  tol = nin > 1 ? lb_scal(in[1], "rank") : (double)(m > n ? m : n) * s[0] * DBL_EPSILON;
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  free(U);
  free(s);
  free(V);
  out[0] = oc_scalar((double)r);
}

static double lb_matnorm(const OV *a, double p, int fro) {
  oc_idx m = a->r, n = a->c, i, j;
  if (oc_numel(a) == 0) return 0;
  if (fro) {
    double s = 0, sc = 0;
    for (i = 0; i < m * n; i++) {
      double v = hypot(a->re[i], lb_im(a, i));
      if (v > sc) { s = s * (sc / v) * (sc / v) + 1; sc = v; }
      else if (v > 0) s += (v / sc) * (v / sc);
      if (isnan(v)) return NAN;
    }
    return sc * sqrt(s);
  }
  if (a->r == 1 || a->c == 1) {
    oc_idx N = m * n;
    double s = 0, mx = 0, mn = INFINITY;
    if (isinf(p)) {
      for (i = 0; i < N; i++) {
        double v = hypot(a->re[i], lb_im(a, i));
        if (isnan(v)) return NAN;
        if (v > mx) mx = v;
        if (v < mn) mn = v;
      }
      return p > 0 ? mx : mn;
    }
    if (p == 0) {
      for (i = 0; i < N; i++) if (a->re[i] != 0 || lb_im(a, i) != 0) s += 1;
      return s;
    }
    if (p == 2) {
      double sc = 0;
      for (i = 0; i < N; i++) {
        double v = hypot(a->re[i], lb_im(a, i));
        if (isnan(v)) return NAN;
        if (v > sc) { s = s * (sc / v) * (sc / v) + 1; sc = v; }
        else if (v > 0) s += (v / sc) * (v / sc);
      }
      return sc * sqrt(s);
    }
    if (p == 1) {
      for (i = 0; i < N; i++) s += hypot(a->re[i], lb_im(a, i));
      return s;
    }
    for (i = 0; i < N; i++) s += pow(hypot(a->re[i], lb_im(a, i)), p);
    return pow(s, 1 / p);
  }
  if (p == 1) {
    double best = 0;
    for (j = 0; j < n; j++) {
      double s = 0;
      for (i = 0; i < m; i++) s += hypot(a->re[i + j * m], lb_im(a, i + j * m));
      if (s > best || isnan(s)) best = s;
    }
    return best;
  }
  if (isinf(p) && p > 0) {
    double best = 0;
    for (i = 0; i < m; i++) {
      double s = 0;
      for (j = 0; j < n; j++) s += hypot(a->re[i + j * m], lb_im(a, i + j * m));
      if (s > best || isnan(s)) best = s;
    }
    return best;
  }
  if (p == 2) {
    double *U, *s, *V, r;
    for (i = 0; i < m * n; i++) if (!isfinite(a->re[i])) return isnan(a->re[i]) ? NAN : INFINITY;
    if (a->im) {
      /* 2-norm of complex matrix via the real embedding [Ar -Ai; Ai Ar] */
      double *A2 = (double *)oc_malloc((size_t)(4 * m * n) * sizeof(double));
      for (j = 0; j < n; j++)
        for (i = 0; i < m; i++) {
          double ar = a->re[i + j * m], ai = lb_im(a, i + j * m);
          LB_A(A2, 2 * m, i, j) = ar;
          LB_A(A2, 2 * m, i, j + n) = -ai;
          LB_A(A2, 2 * m, i + m, j) = ai;
          LB_A(A2, 2 * m, i + m, j + n) = ar;
        }
      lb_svd_thin(A2, 2 * m, 2 * n, &U, &s, &V);
      free(A2);
    } else {
      lb_svd_thin(a->re, m, n, &U, &s, &V);
    }
    r = s[0];
    free(U);
    free(s);
    free(V);
    return r;
  }
  oc_error("norm: only P = 1, 2, Inf or \"fro\" supported for matrices");
  return 0;
}

OCB(norm) {
  OV *a;
  double p = 2;
  int fro = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("norm", nin, 1, 3);
  a = in[0];
  lb_req_num(a, "norm");
  if (nin > 1) {
    if (in[1]->cls == OC_CHAR) {
      if (lb_isopt(in[1], "fro")) fro = 1;
      else if (lb_isopt(in[1], "inf") || lb_isopt(in[1], "Inf")) p = INFINITY;
      else if (lb_isopt(in[1], "-inf")) p = -INFINITY;
      else oc_error("norm: unrecognized option: %s", oc_to_cstr(in[1]));
    } else p = lb_scal(in[1], "norm");
  }
  if (fro && (a->r == 1 || a->c == 1)) { fro = 0; p = 2; }
  out[0] = oc_typed_scalar((oc_class)lb_lacls(a, NULL), lb_matnorm(a, p, fro));
}

OCB(lu) {
  OV *a, *L, *U, *P;
  oc_idx m, n, k, i, j, *piv, *perm;
  double *W;
  int cls, vec = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("lu", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "lu");
  if (nin > 1 && lb_isopt(in[1], "vector")) vec = 1;
  m = a->r;
  n = a->c;
  k = m < n ? m : n;
  cls = lb_lacls(a, NULL);
  W = lb_data(a);
  piv = (oc_idx *)oc_malloc((size_t)(k > 0 ? k : 1) * sizeof(oc_idx));
  lb_getrf(W, m, n, piv);
  perm = (oc_idx *)oc_malloc((size_t)(m > 0 ? m : 1) * sizeof(oc_idx));
  for (i = 0; i < m; i++) perm[i] = i;
  for (i = 0; i < k; i++) if (piv[i] != i) { oc_idx t = perm[i]; perm[i] = perm[piv[i]]; perm[piv[i]] = t; }
  if (nout <= 1) {
    OV *Y = oc_alloc((oc_class)cls, m, n);
    memcpy(Y->re, W, (size_t)(m * n) * sizeof(double));
    lb_fixcls(Y);
    out[0] = Y;
  } else {
    L = oc_alloc((oc_class)cls, m, k);
    U = oc_alloc((oc_class)cls, k, n);
    for (j = 0; j < k; j++)
      for (i = 0; i < m; i++) {
        if (i == j) L->re[i + j * m] = 1;
        else if (i > j) L->re[i + j * m] = W[i + j * m];
      }
    for (j = 0; j < n; j++)
      for (i = 0; i <= j && i < k; i++) U->re[i + j * k] = W[i + j * m];
    if (nout == 2) {
      /* L := P' * L */
      OV *PL = oc_alloc((oc_class)cls, m, k);
      for (j = 0; j < k; j++)
        for (i = 0; i < m; i++) PL->re[perm[i] + j * m] = L->re[i + j * m];
      oc_unref(L);
      L = PL;
      out[0] = L;
      out[1] = U;
    } else {
      if (vec) {
        P = lb_dmat(m, 1);
        for (i = 0; i < m; i++) P->re[i] = (double)(perm[i] + 1);
      } else {
        P = lb_dmat(m, m);
        for (i = 0; i < m; i++) P->re[i + perm[i] * m] = 1;
      }
      out[0] = L;
      out[1] = U;
      out[2] = P;
    }
  }
  free(W);
  free(piv);
  free(perm);
}

OCB(qr) {
  OV *a;
  oc_idx m, n, k, i, j, *jpvt = NULL;
  double *W, *tau;
  int econ = 0, cls, vecperm = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("qr", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "qr");
  if (nin > 1) {
    if (in[1]->cls == OC_CHAR) { if (lb_isopt(in[1], "econ") || lb_isopt(in[1], "0")) { econ = 1; vecperm = 1; } else if (lb_isopt(in[1], "vector")) vecperm = 1; }
    else if (oc_numel(in[1]) == 1 && in[1]->re[0] == 0) { econ = 1; vecperm = 1; }
  }
  m = a->r;
  n = a->c;
  k = m < n ? m : n;
  cls = lb_lacls(a, NULL);
  W = lb_data(a);
  tau = (double *)oc_calloc((size_t)(k > 0 ? k : 1), sizeof(double));
  if (nout > 2) jpvt = (oc_idx *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(oc_idx));
  lb_geqrf(W, m, n, tau, jpvt);
  {
    oc_idx rr = (econ && m > n) ? n : m;
    OV *R = oc_alloc((oc_class)cls, rr, n);
    for (j = 0; j < n; j++)
      for (i = 0; i <= j && i < rr; i++) R->re[i + j * rr] = W[i + j * m];
    lb_fixcls(R);
    if (nout <= 1) out[0] = R;
    else {
      oc_idx qc = (econ && m > n) ? n : m;
      OV *Q = oc_alloc((oc_class)cls, m, qc);
      lb_orgqr(W, m, n, tau, Q->re, qc);
      lb_fixcls(Q);
      out[0] = Q;
      out[1] = R;
      if (nout > 2) {
        OV *P;
        if (vecperm) {
          P = lb_dmat(1, n);
          for (j = 0; j < n; j++) P->re[j] = (double)(jpvt[j] + 1);
        } else {
          P = lb_dmat(n, n);
          for (j = 0; j < n; j++) P->re[jpvt[j] + j * n] = 1;
        }
        out[2] = P;
      }
    }
  }
  free(W);
  free(tau);
  free(jpvt);
}

OCB(chol) {
  OV *a, *R;
  oc_idx n, p, i, j;
  int lower = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("chol", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "chol");
  if (nin > 1) {
    if (lb_isopt(in[1], "lower")) lower = 1;
    else if (!lb_isopt(in[1], "upper")) oc_error("chol: optional argument must be one of \"vector\", \"lower\", or \"upper\"");
  }
  if (a->r != a->c) oc_error("chol: A must be a square matrix");
  n = a->r;
  R = oc_alloc((oc_class)lb_lacls(a, NULL), n, n);
  {
    double *A = lb_data(a);
    if (lower) {
      /* use the lower triangle: chol(A,'lower') = chol(A_sym_from_lower)' */
      for (j = 0; j < n; j++) for (i = 0; i < j; i++) A[i + j * n] = A[j + i * n];
    }
    p = lb_potrf(A, n, R->re);
    free(A);
  }
  if (p) {
    if (nout < 2) oc_error("chol: input matrix must be positive definite");
    {
      OV *Rp = oc_alloc((oc_class)lb_lacls(a, NULL), p - 1, p - 1);
      for (j = 0; j < p - 1; j++)
        for (i = 0; i <= j; i++) Rp->re[i + j * (p - 1)] = R->re[i + j * n];
      oc_unref(R);
      R = Rp;
    }
  }
  if (lower) {
    OV *t = oc_transpose(R, 0);
    oc_unref(R);
    R = t;
  }
  lb_fixcls(R);
  out[0] = R;
  if (nout > 1) out[1] = oc_scalar((double)p);
}

OCB(expm) {
  OV *a, *o;
  oc_idx n, i, j, l;
  int s = 0, k;
  double nrm, *A, *X, *N, *D, *T, c;
  static const double pc[7] = {1.0, 0.5, 5.0 / 44.0, 1.0 / 66.0, 1.0 / 792.0, 1.0 / 15840.0, 1.0 / 665280.0};
  OC_BI_PROLOGUE;
  oc_nargchk("expm", nin, 1, 1);
  a = in[0];
  lb_req_real(a, "expm");
  if (a->r != a->c) oc_error("expm: A must be a square matrix");
  n = a->r;
  if (n == 0) { out[0] = lb_dmat(0, 0); return; }
  if (n == 1) { out[0] = oc_scalar(exp(a->re[0])); return; }
  A = lb_data(a);
  nrm = 0;
  for (i = 0; i < n; i++) {
    double rs = 0;
    for (j = 0; j < n; j++) rs += fabs(A[i + j * n]);
    if (rs > nrm) nrm = rs;
  }
  if (nrm > 0.5) {
    s = (int)ceil(log2(nrm / 0.5));
    if (s < 0) s = 0;
    c = ldexp(1.0, -s);
    for (i = 0; i < n * n; i++) A[i] *= c;
  }
  X = (double *)oc_malloc((size_t)(n * n) * sizeof(double));
  N = (double *)oc_calloc((size_t)(n * n), sizeof(double));
  D = (double *)oc_calloc((size_t)(n * n), sizeof(double));
  T = (double *)oc_malloc((size_t)(n * n) * sizeof(double));
  for (i = 0; i < n; i++) { N[i + i * n] = 1; D[i + i * n] = 1; }
  memcpy(X, A, (size_t)(n * n) * sizeof(double));
  for (k = 1; k <= 6; k++) {
    double sg = (k % 2) ? -1 : 1;
    for (i = 0; i < n * n; i++) { N[i] += pc[k] * X[i]; D[i] += sg * pc[k] * X[i]; }
    if (k < 6) {
      for (j = 0; j < n; j++)
        for (i = 0; i < n; i++) {
          double acc = 0;
          for (l = 0; l < n; l++) acc += A[i + l * n] * X[l + j * n];
          T[i + j * n] = acc;
        }
      memcpy(X, T, (size_t)(n * n) * sizeof(double));
    }
  }
  free(X);
  X = lb_solve_square(D, n, N, n, 0);
  for (k = 0; k < s; k++) {
    for (j = 0; j < n; j++)
      for (i = 0; i < n; i++) {
        double acc = 0;
        for (l = 0; l < n; l++) acc += X[i + l * n] * X[l + j * n];
        T[i + j * n] = acc;
      }
    memcpy(X, T, (size_t)(n * n) * sizeof(double));
  }
  o = lb_dmat(n, n);
  memcpy(o->re, X, (size_t)(n * n) * sizeof(double));
  free(A);
  free(X);
  free(N);
  free(D);
  free(T);
  out[0] = o;
}

static void lb_nullorth(int isnull, int nin, OV **in, OV **out) {
  const char *fn = isnull ? "null" : "orth";
  OV *a, *o;
  oc_idx m, n, k, i, j, r = 0;
  double *U, *s, *V, tol;
  oc_nargchk(fn, nin, 1, 2);
  a = in[0];
  lb_req_real(a, fn);
  m = a->r;
  n = a->c;
  k = m < n ? m : n;
  if (oc_numel(a) == 0) {
    if (isnull) {
      o = lb_dmat(n, n);
      for (i = 0; i < n; i++) o->re[i + i * n] = 1;
    } else o = lb_dmat(m, 0);
    out[0] = o;
    return;
  }
  lb_svd_thin(a->re, m, n, &U, &s, &V);
  tol = nin > 1 ? lb_scal(in[1], fn) : (double)(m > n ? m : n) * s[0] * DBL_EPSILON;
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  if (isnull) {
    /* complete V to n x n and take columns r..n-1 */
    double *Vf = (double *)oc_calloc((size_t)(n * n), sizeof(double));
    char *valid = (char *)oc_calloc((size_t)n + 1, 1);
    for (j = 0; j < k; j++) {
      for (i = 0; i < n; i++) Vf[i + j * n] = V[i + j * n];
      valid[j] = 1;
    }
    lb_orth_complete(Vf, n, n, valid);
    o = lb_dmat(n, n - r);
    for (j = r; j < n; j++)
      for (i = 0; i < n; i++) {
        double v = Vf[i + j * n];
        o->re[i + (j - r) * n] = fabs(v) < DBL_EPSILON ? 0 : v;
      }
    free(Vf);
    free(valid);
  } else {
    o = lb_dmat(m, r);
    for (j = 0; j < r; j++)
      for (i = 0; i < m; i++) o->re[i + j * m] = U[i + j * m];
  }
  free(U);
  free(s);
  free(V);
  out[0] = o;
}
OCB(null) { OC_BI_PROLOGUE; lb_nullorth(1, nin, in, out); }
OCB(orth) { OC_BI_PROLOGUE; lb_nullorth(0, nin, in, out); }

OCB(cond) {
  OV *a;
  OC_BI_PROLOGUE;
  oc_nargchk("cond", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "cond");
  if (nin == 1 || (in[1]->cls != OC_CHAR && lb_scal(in[1], "cond") == 2)) {
    oc_idx m = a->r, n = a->c, k = m < n ? m : n, i;
    double *U, *s, *V, c;
    if (k == 0) { out[0] = oc_scalar(0); return; }
    for (i = 0; i < m * n; i++) if (!isfinite(a->re[i])) oc_error("cond: A must not contain Inf or NaN values");
    lb_svd_thin(a->re, m, n, &U, &s, &V);
    c = s[k - 1] == 0 ? INFINITY : s[0] / s[k - 1];
    free(U);
    free(s);
    free(V);
    out[0] = oc_scalar(c);
  } else {
    double p = 1;
    int fro = 0;
    OV *ia;
    if (in[1]->cls == OC_CHAR) {
      if (lb_isopt(in[1], "fro")) fro = 1;
      else if (lb_isopt(in[1], "inf")) p = INFINITY;
      else oc_error("cond: invalid norm type");
    } else p = lb_scal(in[1], "cond");
    if (a->r != a->c) oc_error("cond: A must be a square matrix if P != 2");
    ia = oc_inv(a, 0);
    out[0] = oc_scalar(lb_matnorm(a, p, fro) * lb_matnorm(ia, p, fro));
    oc_unref(ia);
  }
}

OCB(linsolve) {
  OC_BI_PROLOGUE;
  oc_nargchk("linsolve", nin, 2, 3);
  if (nin == 3 && in[2]->cls == OC_STRUCT) {
    OV *t = oc_struct_get(in[2], 0, "TRANSA");
    if (t && oc_istrue(t)) {
      OV *at = oc_transpose(in[0], 1);
      out[0] = oc_mldivide(at, in[1]);
      oc_unref(at);
      return;
    }
  }
  out[0] = oc_mldivide(in[0], in[1]);
}

/* ------------------------------------------------------------------ */
/* Polynomials, filtering                                              */
/* ------------------------------------------------------------------ */
OCB(polyval) {
  OV *p, *x, *o;
  oc_idx np, nx, k, i;
  int cplx;
  double mu0 = 0, mu1 = 1;
  OC_BI_PROLOGUE;
  oc_nargchk("polyval", nin, 2, 4);
  p = in[0];
  x = in[1];
  lb_req_num(p, "polyval");
  lb_req_num(x, "polyval");
  if (p->r != 1 && p->c != 1 && oc_numel(p) > 0) oc_error("polyval: P must be a vector");
  if (nin == 4 && !oc_isempty(in[3])) {
    if (oc_numel(in[3]) < 2) oc_error("polyval: MU must be a 2-element vector");
    mu0 = in[3]->re[0];
    mu1 = in[3]->re[1];
  }
  np = oc_numel(p);
  nx = oc_numel(x);
  cplx = p->im || x->im;
  o = cplx ? oc_alloc_cplx(OC_DOUBLE, x->r, x->c) : lb_dmat(x->r, x->c);
  for (k = 0; k < nx; k++) {
    lb_cx z = lb_c((x->re[k] - mu0) / mu1, lb_im(x, k) / mu1), acc = lb_c(0, 0);
    for (i = 0; i < np; i++) acc = lb_cadd(lb_cmul(acc, z), lb_c(p->re[i], lb_im(p, i)));
    if (np == 0) acc = lb_c(0, 0);
    o->re[k] = acc.re;
    if (cplx) o->im[k] = acc.im;
  }
  if (cplx) oc_narrow(o);
  out[0] = o;
}

OCB(polyfit) {
  OV *x, *y, *p;
  oc_idx m, n, i, j;
  double *A, *b, *X, mu0 = 0, mu1 = 1;
  OC_BI_PROLOGUE;
  oc_nargchk("polyfit", nin, 3, 3);
  x = in[0];
  y = in[1];
  lb_req_real(x, "polyfit");
  lb_req_real(y, "polyfit");
  m = oc_numel(x);
  if (m != oc_numel(y)) oc_error("polyfit: X and Y must be vectors of the same size");
  {
    double nd = lb_scal(in[2], "polyfit");
    if (!(nd >= 0) || nd != floor(nd)) oc_error("polyfit: N must be a non-negative integer");
    n = (oc_idx)nd + 1;
  }
  if (nout > 2) {
    double s = 0, ss = 0;
    for (i = 0; i < m; i++) s += x->re[i];
    mu0 = m ? s / (double)m : 0;
    for (i = 0; i < m; i++) ss += (x->re[i] - mu0) * (x->re[i] - mu0);
    mu1 = m > 1 ? sqrt(ss / (double)(m - 1)) : 0;
    if (mu1 == 0) mu1 = 1;
  }
  A = (double *)oc_malloc((size_t)(m * n > 0 ? m * n : 1) * sizeof(double));
  b = (double *)oc_malloc((size_t)(m > 0 ? m : 1) * sizeof(double));
  for (i = 0; i < m; i++) {
    double xv = (x->re[i] - mu0) / mu1, pw = 1;
    for (j = n - 1; j >= 0; j--) { A[i + j * m] = pw; pw *= xv; }
    b[i] = y->re[i];
  }
  if (m >= n) {
    /* Householder QR least squares (full rank path), falls back to SVD */
    double *W = lb_dup(A, m * n), *tau = (double *)oc_calloc((size_t)n, sizeof(double)), *qb = lb_dup(b, m);
    int deficient = 0;
    lb_geqrf(W, m, n, tau, NULL);
    for (j = 0; j < n; j++) if (fabs(W[j + j * m]) <= DBL_EPSILON * fabs(W[0]) * (double)m) deficient = 1;
    if (!deficient) {
      for (j = 0; j < n; j++) {
        double d = qb[j];
        if (tau[j] == 0) continue;
        for (i = j + 1; i < m; i++) d += W[i + j * m] * qb[i];
        d *= tau[j];
        qb[j] -= d;
        for (i = j + 1; i < m; i++) qb[i] -= d * W[i + j * m];
      }
      X = (double *)oc_malloc((size_t)n * sizeof(double));
      for (j = n - 1; j >= 0; j--) {
        double s = qb[j];
        for (i = j + 1; i < n; i++) s -= W[j + i * m] * X[i];
        X[j] = s / W[j + j * m];
      }
    } else {
      X = lb_lstsq(A, m, n, b, 1, -1, NULL);
    }
    free(W);
    free(tau);
    free(qb);
  } else {
    X = lb_lstsq(A, m, n, b, 1, -1, NULL);
  }
  p = lb_row_from(X, n);
  out[0] = p;
  if (nout > 1) {
    OV *S = oc_struct_new(1, 1), *yf;
    double normr = 0;
    yf = lb_dmat(y->r, y->c);
    for (i = 0; i < m; i++) {
      double acc = 0;
      for (j = 0; j < n; j++) acc += A[i + j * m] * X[j];
      yf->re[i] = acc;
      normr += (y->re[i] - acc) * (y->re[i] - acc);
    }
    oc_struct_set(S, 0, "yf", yf);
    {
      OV *Xo = lb_dmat(m, n);
      memcpy(Xo->re, A, (size_t)(m * n) * sizeof(double));
      oc_struct_set(S, 0, "X", Xo);
    }
    {
      double *W = lb_dup(A, m * n), *tau = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
      oc_idx rr = m < n ? m : n;
      OV *R = lb_dmat(rr, n);
      lb_geqrf(W, m, n, tau, NULL);
      for (j = 0; j < n; j++) for (i = 0; i <= j && i < rr; i++) R->re[i + j * rr] = W[i + j * m];
      oc_struct_set(S, 0, "R", R);
      free(W);
      free(tau);
    }
    oc_struct_set(S, 0, "df", oc_scalar((double)(m - n > 0 ? m - n : 0)));
    oc_struct_set(S, 0, "normr", oc_scalar(sqrt(normr)));
    out[1] = S;
  }
  if (nout > 2) {
    OV *mu = lb_dmat(2, 1);
    mu->re[0] = mu0;
    mu->re[1] = mu1;
    out[2] = mu;
  }
  free(A);
  free(b);
  free(X);
}

OCB(roots) {
  OV *v, *o;
  oc_idx n, lead = 0, tail = 0, k, i, N;
  double *A, *wr, *wi, *V;
  int sym;
  OC_BI_PROLOGUE;
  oc_nargchk("roots", nin, 1, 1);
  v = in[0];
  lb_req_real(v, "roots");
  n = oc_numel(v);
  if (n > 0 && v->r != 1 && v->c != 1) oc_error("roots: input must be a vector");
  for (k = 0; k < n; k++) if (!isfinite(v->re[k])) oc_error("roots: inputs must not contain Inf or NaN");
  while (lead < n && v->re[lead] == 0) lead++;
  while (tail < n - lead && v->re[n - 1 - tail] == 0) tail++;
  N = n - lead - tail; /* number of coefficients of the reduced polynomial */
  if (N <= 1) {
    o = lb_dmat(tail > 0 && N >= 1 ? tail : 0, tail > 0 && N >= 1 ? 1 : 0);
    out[0] = o;
    return;
  }
  {
    oc_idx d = N - 1;
    A = (double *)oc_calloc((size_t)(d * d), sizeof(double));
    for (i = 0; i < d; i++) A[0 + i * d] = -v->re[lead + 1 + i] / v->re[lead];
    for (i = 1; i < d; i++) A[i + (i - 1) * d] = 1;
    wr = (double *)oc_calloc((size_t)d, sizeof(double));
    wi = (double *)oc_calloc((size_t)d, sizeof(double));
    V = (double *)oc_calloc((size_t)(d * d), sizeof(double));
    if (!lb_eig_real(A, d, wr, wi, V, &sym)) oc_error("roots: eigenvalue computation failed");
    {
      int anyc = 0;
      for (i = 0; i < d; i++) if (wi[i] != 0) anyc = 1;
      o = anyc ? oc_alloc_cplx(OC_DOUBLE, d + tail, 1) : lb_dmat(d + tail, 1);
      for (i = 0; i < d; i++) { o->re[i] = wr[i]; if (anyc) o->im[i] = wi[i]; }
    }
    free(A);
    free(wr);
    free(wi);
    free(V);
  }
  out[0] = o;
}

static OV *lb_conv_full(const OV *a, const OV *b) {
  oc_idx la = oc_numel(a), lb = oc_numel(b), ly = la + lb - 1, i, j;
  int cplx = a->im || b->im, row;
  const OV *longer = la > lb ? a : b;
  OV *o;
  if (la == 0 || lb == 0) return lb_dmat(1, 0);
  row = longer->r == 1;
  if (la == lb) row = b->r == 1;
  o = cplx ? oc_alloc_cplx(OC_DOUBLE, row ? 1 : ly, row ? ly : 1) : lb_dmat(row ? 1 : ly, row ? ly : 1);
  for (i = 0; i < la; i++) {
    double ar = a->re[i], ai = lb_im(a, i);
    for (j = 0; j < lb; j++) {
      double br = b->re[j], bi = lb_im(b, j);
      o->re[i + j] += ar * br - ai * bi;
      if (cplx) o->im[i + j] += ar * bi + ai * br;
    }
  }
  if (cplx) oc_narrow(o);
  return o;
}
OCB(conv) {
  OV *a, *b, *y;
  OC_BI_PROLOGUE;
  oc_nargchk("conv", nin, 2, 3);
  a = in[0];
  b = in[1];
  lb_req_num(a, "conv");
  lb_req_num(b, "conv");
  if ((a->r != 1 && a->c != 1) || (b->r != 1 && b->c != 1)) oc_error("conv: both arguments A and B must be vectors");
  y = lb_conv_full(a, b);
  if (nin == 3) {
    if (lb_isopt(in[2], "same")) {
      oc_idx la = oc_numel(a), lb = oc_numel(b), start = (lb - 1) / 2 + ((lb - 1) % 2 ? 1 : 0), k;
      OV *s;
      start = (oc_idx)ceil((double)(lb - 1) / 2.0);
      s = y->im ? oc_alloc_cplx(OC_DOUBLE, y->r == 1 ? 1 : la, y->r == 1 ? la : 1) : lb_dmat(y->r == 1 ? 1 : la, y->r == 1 ? la : 1);
      for (k = 0; k < la; k++) {
        s->re[k] = y->re[start + k];
        if (y->im) s->im[k] = y->im[start + k];
      }
      oc_unref(y);
      y = s;
    } else if (lb_isopt(in[2], "valid")) {
      oc_idx la = oc_numel(a), lb = oc_numel(b), lv = la >= lb ? la - lb + 1 : 0, k;
      OV *s = lb_dmat(y->r == 1 ? 1 : lv, y->r == 1 ? lv : 1);
      for (k = 0; k < lv; k++) s->re[k] = y->re[lb - 1 + k];
      oc_unref(y);
      y = s;
    } else if (!lb_isopt(in[2], "full")) oc_error("conv: SHAPE argument must be \"full\", \"same\", or \"valid\"");
  }
  out[0] = y;
}

OCB(deconv) {
  OV *y, *a, *b, *r;
  oc_idx ly, la, lb, i, j;
  OC_BI_PROLOGUE;
  oc_nargchk("deconv", nin, 2, 2);
  y = in[0];
  a = in[1];
  lb_req_real(y, "deconv");
  lb_req_real(a, "deconv");
  ly = oc_numel(y);
  la = oc_numel(a);
  if (la == 0 || a->re[0] == 0) oc_error("deconv: divisor cannot be zero");
  if (ly < la) {
    out[0] = oc_scalar(0);
    if (nout > 1) out[1] = oc_ref(y);
    return;
  }
  lb = ly - la + 1;
  b = lb_dmat(1, lb);
  {
    double *rem = lb_dup(y->re, ly);
    for (i = 0; i < lb; i++) {
      double q = rem[i] / a->re[0];
      b->re[i] = q;
      for (j = 0; j < la; j++) rem[i + j] -= q * a->re[j];
    }
    r = lb_dmat(y->r, y->c);
    for (i = 0; i < ly; i++) r->re[i] = i < lb ? 0 : rem[i];
    free(rem);
  }
  out[0] = b;
  if (nout > 1) out[1] = r; else oc_unref(r);
}

OCB(filter) {
  OV *bv, *av, *x, *y, *zi = NULL, *zf;
  oc_idx nb, na, n, nz, k, j, col, ncol, len;
  double *b, *a, *z, a0;
  int along_rows;
  OC_BI_PROLOGUE;
  oc_nargchk("filter", nin, 3, 5);
  bv = in[0];
  av = in[1];
  x = in[2];
  lb_req_real(bv, "filter");
  lb_req_real(av, "filter");
  lb_req_real(x, "filter");
  if (nin > 3 && !oc_isempty(in[3])) zi = in[3];
  nb = oc_numel(bv);
  na = oc_numel(av);
  if (na == 0 || av->re[0] == 0) oc_error("filter: a(1) must be nonzero");
  n = nb > na ? nb : na;
  nz = n - 1;
  a0 = av->re[0];
  b = (double *)oc_calloc((size_t)n, sizeof(double));
  a = (double *)oc_calloc((size_t)n, sizeof(double));
  for (k = 0; k < nb; k++) b[k] = bv->re[k] / a0;
  for (k = 0; k < na; k++) a[k] = av->re[k] / a0;
  along_rows = x->r == 1;
  if (nin > 4) along_rows = lb_getdim(in[4], "filter") == 2;
  ncol = along_rows ? x->r : x->c;
  len = along_rows ? x->c : x->r;
  y = lb_dmat(x->r, x->c);
  zf = lb_dmat(nz, ncol);
  z = (double *)oc_calloc((size_t)(nz > 0 ? nz : 1), sizeof(double));
  for (col = 0; col < ncol; col++) {
    for (k = 0; k < nz; k++) z[k] = zi ? (oc_numel(zi) == nz ? zi->re[k] : zi->re[k + col * nz]) : 0;
    for (j = 0; j < len; j++) {
      oc_idx p = along_rows ? col + j * x->r : j + col * x->r;
      double xv = x->re[p], yv = (nz > 0 ? z[0] : 0) + b[0] * xv;
      for (k = 0; k < nz - 1; k++) z[k] = z[k + 1] + b[k + 1] * xv - a[k + 1] * yv;
      if (nz > 0) z[nz - 1] = b[nz] * xv - a[nz] * yv;
      y->re[p] = yv;
    }
    for (k = 0; k < nz; k++) zf->re[k + col * nz] = z[k];
  }
  free(b);
  free(a);
  free(z);
  out[0] = y;
  if (nout > 1) out[1] = zf; else oc_unref(zf);
}

/* ------------------------------------------------------------------ */
/* Interpolation                                                       */
/* ------------------------------------------------------------------ */
/* Hermite cubic evaluation given knots x, values y, slopes s */
static double lb_hermite(const double *x, const double *y, const double *s, oc_idx n, double xi, oc_idx seg) {
  double h = x[seg + 1] - x[seg], t = (xi - x[seg]) / h, t2 = t * t, t3 = t2 * t;
  double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
  (void)n;
  return h00 * y[seg] + h10 * h * s[seg] + h01 * y[seg + 1] + h11 * h * s[seg + 1];
}

static void lb_spline_slopes(const double *x, const double *y, oc_idx n, double *s) {
  oc_idx i;
  double *dx, *dd, *sub, *dia, *sup, *rhs;
  if (n == 2) { s[0] = s[1] = (y[1] - y[0]) / (x[1] - x[0]); return; }
  if (n == 3) {
    /* parabola through 3 points */
    double d1 = (y[1] - y[0]) / (x[1] - x[0]), d2 = (y[2] - y[1]) / (x[2] - x[1]);
    double c2 = (d2 - d1) / (x[2] - x[0]);
    s[0] = d1 - c2 * (x[1] - x[0]);
    s[1] = d1 + c2 * (x[1] - x[0]);
    s[2] = d2 + c2 * (x[2] - x[1]);
    return;
  }
  dx = (double *)oc_malloc((size_t)n * sizeof(double));
  dd = (double *)oc_malloc((size_t)n * sizeof(double));
  sub = (double *)oc_calloc((size_t)n, sizeof(double));
  dia = (double *)oc_calloc((size_t)n, sizeof(double));
  sup = (double *)oc_calloc((size_t)n, sizeof(double));
  rhs = (double *)oc_calloc((size_t)n, sizeof(double));
  for (i = 0; i < n - 1; i++) { dx[i] = x[i + 1] - x[i]; dd[i] = (y[i + 1] - y[i]) / dx[i]; }
  {
    double x31 = x[2] - x[0], xn = x[n - 1] - x[n - 3];
    dia[0] = dx[1];
    sup[0] = x31;
    rhs[0] = ((dx[0] + 2 * x31) * dx[1] * dd[0] + dx[0] * dx[0] * dd[1]) / x31;
    for (i = 1; i < n - 1; i++) {
      sub[i] = dx[i];
      dia[i] = 2 * (dx[i - 1] + dx[i]);
      sup[i] = dx[i - 1];
      rhs[i] = 3 * (dx[i] * dd[i - 1] + dx[i - 1] * dd[i]);
    }
    sub[n - 1] = xn;
    dia[n - 1] = dx[n - 3];
    rhs[n - 1] = (dx[n - 2] * dx[n - 2] * dd[n - 3] + (2 * xn + dx[n - 2]) * dx[n - 3] * dd[n - 2]) / xn;
  }
  /* general tridiagonal solve with partial pivoting is overkill; Thomas algorithm */
  for (i = 1; i < n; i++) {
    double w = sub[i] / dia[i - 1];
    dia[i] -= w * sup[i - 1];
    rhs[i] -= w * rhs[i - 1];
  }
  s[n - 1] = rhs[n - 1] / dia[n - 1];
  for (i = n - 2; i >= 0; i--) s[i] = (rhs[i] - sup[i] * s[i + 1]) / dia[i];
  free(dx);
  free(dd);
  free(sub);
  free(dia);
  free(sup);
  free(rhs);
}

static double lb_pchip_end(double h1, double h2, double d1, double d2) {
  double s = ((2 * h1 + h2) * d1 - h1 * d2) / (h1 + h2);
  if (lb_sign(s) != lb_sign(d1)) s = 0;
  else if (lb_sign(d1) != lb_sign(d2) && fabs(s) > fabs(3 * d1)) s = 3 * d1;
  return s;
}
static void lb_pchip_slopes(const double *x, const double *y, oc_idx n, double *s) {
  oc_idx i;
  double *h, *d;
  if (n == 2) { s[0] = s[1] = (y[1] - y[0]) / (x[1] - x[0]); return; }
  h = (double *)oc_malloc((size_t)n * sizeof(double));
  d = (double *)oc_malloc((size_t)n * sizeof(double));
  for (i = 0; i < n - 1; i++) { h[i] = x[i + 1] - x[i]; d[i] = (y[i + 1] - y[i]) / h[i]; }
  for (i = 1; i < n - 1; i++) {
    if (d[i - 1] * d[i] <= 0) s[i] = 0;
    else {
      double w1 = 2 * h[i] + h[i - 1], w2 = h[i] + 2 * h[i - 1];
      s[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i]);
    }
  }
  s[0] = lb_pchip_end(h[0], h[1], d[0], d[1]);
  s[n - 1] = lb_pchip_end(h[n - 2], h[n - 3], d[n - 2], d[n - 3]);
  free(h);
  free(d);
}

OCB(interp1) {
  OV *xv, *yv, *xi, *o;
  oc_idx n, ni, k, col, ncols;
  int method = 0, extrap = 0, k2, rev = 0;
  double extval = lb_na();
  double *x, *s = NULL;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to interp1");
  /* separate numeric args from options */
  {
    int nnum = nin;
    for (k2 = 2; k2 < nin; k2++) {
      if (in[k2]->cls == OC_CHAR) {
        if (nnum == nin) nnum = k2;
        if (lb_isopt(in[k2], "linear") || lb_isopt(in[k2], "*linear")) method = 0;
        else if (lb_isopt(in[k2], "nearest") || lb_isopt(in[k2], "*nearest")) method = 1;
        else if (lb_isopt(in[k2], "previous")) method = 2;
        else if (lb_isopt(in[k2], "next")) method = 3;
        else if (lb_isopt(in[k2], "spline") || lb_isopt(in[k2], "*spline")) method = 4;
        else if (lb_isopt(in[k2], "pchip") || lb_isopt(in[k2], "cubic") || lb_isopt(in[k2], "*pchip") || lb_isopt(in[k2], "*cubic")) method = 5;
        else if (lb_isopt(in[k2], "extrap")) extrap = 1;
        else if (lb_isopt(in[k2], "left") || lb_isopt(in[k2], "right")) { }
        else oc_error("interp1: invalid METHOD '%s'", oc_to_cstr(in[k2]));
      } else if (nnum != nin) {
        extval = lb_scal(in[k2], "interp1");
        extrap = 2;
      }
    }
    if (nnum == 2) { xv = NULL; yv = in[0]; xi = in[1]; }
    else if (nnum >= 3) {
      xv = in[0]; yv = in[1]; xi = in[2];
      if (nnum == 4) { extval = lb_scal(in[3], "interp1"); extrap = 2; }
    } else oc_error("Invalid call to interp1");
  }
  lb_req_real(yv, "interp1");
  lb_req_real(xi, "interp1");
  if (yv->r == 1 || yv->c == 1) { n = oc_numel(yv); ncols = 1; }
  else { n = yv->r; ncols = yv->c; }
  if (n < 2) oc_error("interp1: minimum of 2 points required in each dimension");
  x = (double *)oc_malloc((size_t)n * sizeof(double));
  if (xv) {
    lb_req_real(xv, "interp1");
    if (oc_numel(xv) != n) oc_error("interp1: X and Y must be vectors of the same length");
    for (k = 0; k < n; k++) x[k] = xv->re[k];
  } else for (k = 0; k < n; k++) x[k] = (double)(k + 1);
  if (x[n - 1] < x[0]) rev = 1;
  for (k = 1; k < n; k++)
    if (rev ? !(x[k] < x[k - 1]) : !(x[k] > x[k - 1])) {
      if (x[k] == x[k - 1] && method != 0) oc_error("interp1: X must be strictly monotonic");
      if (x[k] != x[k - 1]) oc_error("interp1: X must be strictly monotonic");
    }
  ni = oc_numel(xi);
  if (ncols == 1) o = lb_dmat(xi->r, xi->c);
  else o = lb_dmat((xi->r == 1 || xi->c == 1) ? ni : xi->r, ncols);
  {
    double *xs = lb_dup(x, n), *ys = (double *)oc_malloc((size_t)n * sizeof(double));
    if (rev) for (k = 0; k < n; k++) xs[k] = x[n - 1 - k];
    if (method >= 4) s = (double *)oc_malloc((size_t)n * sizeof(double));
    for (col = 0; col < ncols; col++) {
      for (k = 0; k < n; k++) ys[k] = yv->re[(rev ? n - 1 - k : k) + col * n];
      if (method == 4) lb_spline_slopes(xs, ys, n, s);
      else if (method == 5) lb_pchip_slopes(xs, ys, n, s);
      for (k = 0; k < ni; k++) {
        double q = xi->re[k], v;
        oc_idx lo = 0, hi = n - 1, seg;
        int outside = q < xs[0] || q > xs[n - 1];
        if (isnan(q)) { o->re[k + col * ni] = NAN; continue; }
        if (outside && extrap != 1) { o->re[k + col * ni] = extrap == 2 ? extval : lb_na(); continue; }
        while (hi - lo > 1) { oc_idx mid = (lo + hi) / 2; if (xs[mid] <= q) lo = mid; else hi = mid; }
        seg = q < xs[0] ? 0 : q >= xs[n - 1] ? n - 2 : lo;
        switch (method) {
          case 0: v = ys[seg] + (ys[seg + 1] - ys[seg]) * (q - xs[seg]) / (xs[seg + 1] - xs[seg]); break;
          case 1: v = (q - xs[seg] < xs[seg + 1] - q) ? ys[seg] : ys[seg + 1]; break;
          case 2: v = q >= xs[seg + 1] ? ys[seg + 1] : ys[seg]; break;
          case 3: v = q <= xs[seg] ? ys[seg] : ys[seg + 1]; break;
          default: v = lb_hermite(xs, ys, s, n, q, seg); break;
        }
        if (q == xs[n - 1] && method <= 3) v = ys[n - 1];
        o->re[k + col * ni] = v;
      }
    }
    free(xs);
    free(ys);
  }
  free(s);
  free(x);
  out[0] = o;
}

/* ------------------------------------------------------------------ */
/* Function evaluation helpers for solvers                             */
/* ------------------------------------------------------------------ */
static OV *lb_fhandle(OV *f, const char *fn) {
  if (f->cls == OC_FUNC) return oc_ref(f);
  if (f->cls == OC_CHAR) {
    char *name = oc_to_cstr(f);
    oc_fn p = oc_lookup_fn(name);
    OV *h;
    if (!p) { char buf[256]; snprintf(buf, sizeof buf, "%s", name); free(name); oc_error("%s: function '%s' not found", fn, buf); }
    h = oc_fhandle(p, name);
    free(name);
    return h;
  }
  oc_error("%s: FCN must be a function handle or name", fn);
  return NULL;
}
static OV *lb_call1v(OV *fh, int nargs, OV **args, const char *fn) {
  OV *r = NULL;
  oc_call(fh, nargs, args, 1, &r);
  if (!r) oc_error("%s: function returned no value", fn);
  return r;
}
static double lb_feval_s(OV *fh, double x, const char *fn) {
  OV *a = oc_scalar(x), *r;
  double v;
  r = lb_call1v(fh, 1, &a, fn);
  oc_unref(a);
  if (oc_numel(r) < 1 || !oc_hasdata_cls(r->cls)) oc_error("%s: function must return a numeric value", fn);
  v = r->re[0];
  oc_unref(r);
  return v;
}
static double lb_optnum(OV *opts, const char *name, double def) {
  OV *v;
  if (!opts || opts->cls != OC_STRUCT || oc_numel(opts) < 1) return def;
  v = oc_struct_get(opts, 0, name);
  if (!v || oc_numel(v) < 1 || !oc_hasdata_cls(v->cls)) return def;
  return v->re[0];
}

static OV *lb_outstruct(int iters, int fevals) {
  OV *s = oc_struct_new(1, 1);
  oc_struct_set(s, 0, "iterations", oc_scalar(iters));
  oc_struct_set(s, 0, "funcCount", oc_scalar(fevals));
  return s;
}

OCB(fzero) {
  OV *fh, *x0, *opts = NULL;
  double a, b, fa, fb, c, fc, d, e, tol, tolx;
  int iter = 0, nfev = 0, maxit;
  OC_BI_PROLOGUE;
  oc_nargchk("fzero", nin, 2, 3);
  fh = lb_fhandle(in[0], "fzero");
  x0 = in[1];
  if (nin > 2) opts = in[2];
  tolx = lb_optnum(opts, "TolX", DBL_EPSILON);
  maxit = (int)lb_optnum(opts, "MaxIter", 400);
  lb_req_real(x0, "fzero");
  if (oc_numel(x0) >= 2) {
    a = x0->re[0];
    b = x0->re[1];
    fa = lb_feval_s(fh, a, "fzero");
    fb = lb_feval_s(fh, b, "fzero");
    nfev = 2;
    if (lb_sign(fa) * lb_sign(fb) > 0) oc_error("fzero: not a valid initial bracketing");
  } else {
    static const double srch[] = {-.01, .025, -.05, .10, -.25, .50, -1, 2.5, -5, 10, -50, 100, -500, 1000};
    int k, found = 0;
    a = x0->re[0];
    fa = lb_feval_s(fh, a, "fzero");
    nfev = 1;
    b = a;
    fb = fa;
    if (fa == 0) found = 1;
    for (k = 0; k < 14 && !found; k++) {
      b = a == 0 ? a + srch[k] : a + a * srch[k];
      fb = lb_feval_s(fh, b, "fzero");
      nfev++;
      if (lb_sign(fa) * lb_sign(fb) <= 0) found = 1;
    }
    if (!found) oc_error("fzero: unable to find a valid initial bracketing");
  }
  /* Brent's method */
  if (fa == 0) { b = a; fb = fa; }
  c = a; fc = fa; d = e = b - a;
  while (fb != 0 && iter < maxit) {
    double m, p, q, r, s;
    iter++;
    if (lb_sign(fb) == lb_sign(fc)) { c = a; fc = fa; d = e = b - a; }
    if (fabs(fc) < fabs(fb)) { a = b; b = c; c = a; fa = fb; fb = fc; fc = fa; }
    tol = 2 * DBL_EPSILON * fabs(b) + tolx / 2;
    m = 0.5 * (c - b);
    if (fabs(m) <= tol || fb == 0) break;
    if (fabs(e) < tol || fabs(fa) <= fabs(fb)) { d = m; e = m; }
    else {
      s = fb / fa;
      if (a == c) { p = 2 * m * s; q = 1 - s; }
      else {
        q = fa / fc;
        r = fb / fc;
        p = s * (2 * m * q * (q - r) - (b - a) * (r - 1));
        q = (q - 1) * (r - 1) * (s - 1);
      }
      if (p > 0) q = -q; else p = -p;
      if (2 * p < 3 * m * q - fabs(tol * q) && p < fabs(0.5 * e * q)) { e = d; d = p / q; }
      else { d = m; e = m; }
    }
    a = b;
    fa = fb;
    b += fabs(d) > tol ? d : (m > 0 ? tol : -tol);
    fb = lb_feval_s(fh, b, "fzero");
    nfev++;
  }
  out[0] = oc_scalar(b);
  if (nout > 1) out[1] = oc_scalar(fb);
  if (nout > 2) out[2] = oc_scalar(iter < maxit ? 1 : 0);
  if (nout > 3) out[3] = lb_outstruct(iter, nfev);
  oc_unref(fh);
}

OCB(fminbnd) {
  OV *fh, *opts = NULL;
  double a, b, v, w, x, e = 0, d = 0, fv, fw, fx, tolx, c = 0.5 * (3.0 - sqrt(5.0));
  int iter = 0, nfev = 0, maxit;
  OC_BI_PROLOGUE;
  oc_nargchk("fminbnd", nin, 3, 4);
  fh = lb_fhandle(in[0], "fminbnd");
  a = lb_scal(in[1], "fminbnd");
  b = lb_scal(in[2], "fminbnd");
  if (nin > 3) opts = in[3];
  if (a > b) oc_error("fminbnd: the lower bound cannot be greater than the upper one");
  tolx = lb_optnum(opts, "TolX", 1e-4);
  maxit = (int)lb_optnum(opts, "MaxIter", 500);
  v = w = x = a + c * (b - a);
  fv = fw = fx = lb_feval_s(fh, x, "fminbnd");
  nfev = 1;
  while (iter < maxit) {
    double xm = 0.5 * (a + b), tol1 = sqrt(DBL_EPSILON) * fabs(x) + tolx / 3, tol2 = 2 * tol1, u, fu;
    if (fabs(x - xm) <= tol2 - 0.5 * (b - a)) break;
    iter++;
    if (fabs(e) > tol1) {
      double r = (x - w) * (fx - fv), q = (x - v) * (fx - fw), p = (x - v) * q - (x - w) * r, etemp;
      q = 2 * (q - r);
      if (q > 0) p = -p;
      q = fabs(q);
      etemp = e;
      e = d;
      if (fabs(p) >= fabs(0.5 * q * etemp) || p <= q * (a - x) || p >= q * (b - x)) {
        e = x >= xm ? a - x : b - x;
        d = c * e;
      } else {
        d = p / q;
        u = x + d;
        if (u - a < tol2 || b - u < tol2) d = xm - x >= 0 ? tol1 : -tol1;
      }
    } else {
      e = x >= xm ? a - x : b - x;
      d = c * e;
    }
    u = fabs(d) >= tol1 ? x + d : x + (d >= 0 ? tol1 : -tol1);
    fu = lb_feval_s(fh, u, "fminbnd");
    nfev++;
    if (fu <= fx) {
      if (u >= x) a = x; else b = x;
      v = w; fv = fw; w = x; fw = fx; x = u; fx = fu;
    } else {
      if (u < x) a = u; else b = u;
      if (fu <= fw || w == x) { v = w; fv = fw; w = u; fw = fu; }
      else if (fu <= fv || v == x || v == w) { v = u; fv = fu; }
    }
  }
  out[0] = oc_scalar(x);
  if (nout > 1) out[1] = oc_scalar(fx);
  if (nout > 2) out[2] = oc_scalar(iter < maxit ? 1 : 0);
  if (nout > 3) out[3] = lb_outstruct(iter, nfev);
  oc_unref(fh);
}

/* evaluate f at a vector shaped like the template */
static double lb_feval_vec(OV *fh, const double *xv, const OV *tmpl, const char *fn) {
  OV *a = oc_alloc(OC_DOUBLE, tmpl->r, tmpl->c), *r;
  double v;
  memcpy(a->re, xv, (size_t)oc_numel(tmpl) * sizeof(double));
  r = lb_call1v(fh, 1, &a, fn);
  oc_unref(a);
  if (oc_numel(r) < 1 || !oc_hasdata_cls(r->cls)) oc_error("%s: function must return a numeric value", fn);
  v = r->re[0];
  oc_unref(r);
  return v;
}

OCB(fminsearch) {
  OV *fh, *x0, *opts = NULL, *xo;
  oc_idx n, i, j;
  double *S, *f, *xr, *xe, *xc, *cen, tolx, tolf;
  int iter = 0, nfev = 0, maxit, maxfev;
  OC_BI_PROLOGUE;
  oc_nargchk("fminsearch", nin, 2, 3);
  fh = lb_fhandle(in[0], "fminsearch");
  x0 = in[1];
  lb_req_real(x0, "fminsearch");
  if (nin > 2) opts = in[2];
  n = oc_numel(x0);
  tolx = lb_optnum(opts, "TolX", 1e-4);
  tolf = lb_optnum(opts, "TolFun", 1e-4);
  maxit = (int)lb_optnum(opts, "MaxIter", 200.0 * (double)n);
  maxfev = (int)lb_optnum(opts, "MaxFunEvals", 200.0 * (double)n);
  S = (double *)oc_malloc((size_t)((n + 1) * n > 0 ? (n + 1) * n : 1) * sizeof(double));
  f = (double *)oc_malloc((size_t)(n + 1) * sizeof(double));
  xr = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  xe = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  xc = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
  cen = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
#define LBS(v, k) S[(k) + (v) * n]
  for (i = 0; i < n; i++) LBS(0, i) = x0->re[i];
  f[0] = lb_feval_vec(fh, S, x0, "fminsearch");
  nfev++;
  for (j = 0; j < n; j++) {
    for (i = 0; i < n; i++) LBS(j + 1, i) = x0->re[i];
    LBS(j + 1, j) = x0->re[j] != 0 ? 1.05 * x0->re[j] : 0.00025;
    f[j + 1] = lb_feval_vec(fh, &LBS(j + 1, 0), x0, "fminsearch");
    nfev++;
  }
  for (;;) {
    double fr, fe, fcv, dx = 0, df = 0;
    /* sort vertices by f (insertion sort, stable) */
    for (j = 1; j <= n; j++) {
      double fv = f[j];
      oc_idx k = j;
      double *tmp = (double *)oc_malloc((size_t)(n > 0 ? n : 1) * sizeof(double));
      memcpy(tmp, &LBS(j, 0), (size_t)n * sizeof(double));
      while (k > 0 && f[k - 1] > fv) {
        f[k] = f[k - 1];
        memcpy(&LBS(k, 0), &LBS(k - 1, 0), (size_t)n * sizeof(double));
        k--;
      }
      f[k] = fv;
      memcpy(&LBS(k, 0), tmp, (size_t)n * sizeof(double));
      free(tmp);
    }
    for (j = 1; j <= n; j++) {
      df = fmax(df, fabs(f[j] - f[0]));
      for (i = 0; i < n; i++) dx = fmax(dx, fabs(LBS(j, i) - LBS(0, i)));
    }
    if ((dx <= tolx && df <= tolf) || iter >= maxit || nfev >= maxfev) break;
    iter++;
    for (i = 0; i < n; i++) {
      cen[i] = 0;
      for (j = 0; j < n; j++) cen[i] += LBS(j, i);
      cen[i] /= (double)n;
    }
    for (i = 0; i < n; i++) xr[i] = 2 * cen[i] - LBS(n, i);
    fr = lb_feval_vec(fh, xr, x0, "fminsearch");
    nfev++;
    if (fr < f[0]) {
      for (i = 0; i < n; i++) xe[i] = 3 * cen[i] - 2 * LBS(n, i);
      fe = lb_feval_vec(fh, xe, x0, "fminsearch");
      nfev++;
      if (fe < fr) { memcpy(&LBS(n, 0), xe, (size_t)n * sizeof(double)); f[n] = fe; }
      else { memcpy(&LBS(n, 0), xr, (size_t)n * sizeof(double)); f[n] = fr; }
    } else if (fr < f[n - 1]) {
      memcpy(&LBS(n, 0), xr, (size_t)n * sizeof(double));
      f[n] = fr;
    } else {
      int shrink = 0;
      if (fr < f[n]) {
        for (i = 0; i < n; i++) xc[i] = 1.5 * cen[i] - 0.5 * LBS(n, i);
        fcv = lb_feval_vec(fh, xc, x0, "fminsearch");
        nfev++;
        if (fcv <= fr) { memcpy(&LBS(n, 0), xc, (size_t)n * sizeof(double)); f[n] = fcv; }
        else shrink = 1;
      } else {
        for (i = 0; i < n; i++) xc[i] = 0.5 * cen[i] + 0.5 * LBS(n, i);
        fcv = lb_feval_vec(fh, xc, x0, "fminsearch");
        nfev++;
        if (fcv < f[n]) { memcpy(&LBS(n, 0), xc, (size_t)n * sizeof(double)); f[n] = fcv; }
        else shrink = 1;
      }
      if (shrink) {
        for (j = 1; j <= n; j++) {
          for (i = 0; i < n; i++) LBS(j, i) = LBS(0, i) + 0.5 * (LBS(j, i) - LBS(0, i));
          f[j] = lb_feval_vec(fh, &LBS(j, 0), x0, "fminsearch");
          nfev++;
        }
      }
    }
  }
  xo = oc_alloc(OC_DOUBLE, x0->r, x0->c); oc_copy_dims(xo, x0);
  for (i = 0; i < n; i++) xo->re[i] = LBS(0, i);
#undef LBS
  out[0] = xo;
  if (nout > 1) out[1] = oc_scalar(f[0]);
  if (nout > 2) out[2] = oc_scalar(iter < maxit && nfev < maxfev ? 1 : 0);
  if (nout > 3) out[3] = lb_outstruct(iter, nfev);
  free(S);
  free(f);
  free(xr);
  free(xe);
  free(xc);
  free(cen);
  oc_unref(fh);
}

/* ------------------------------------------------------------------ */
/* Quadrature: adaptive Gauss-Kronrod (7,15) with interval transforms   */
/* ------------------------------------------------------------------ */
typedef struct { OV *fh; int mode; double a, b; int nfev; const char *fn; } lb_qctx;

static double lb_qf(lb_qctx *q, double t) {
  double x, w;
  switch (q->mode) {
    case 1: x = q->a + t / (1 - t); w = 1 / ((1 - t) * (1 - t)); break;          /* [a, Inf) */
    case 2: x = q->b - t / (1 - t); w = 1 / ((1 - t) * (1 - t)); break;          /* (-Inf, b] */
    case 3: x = t / (1 - t * t); w = (1 + t * t) / ((1 - t * t) * (1 - t * t)); break; /* (-Inf, Inf) */
    default: x = t; w = 1; break;
  }
  q->nfev++;
  return w * lb_feval_s(q->fh, x, q->fn);
}

static const double lb_xgk[8] = {0.991455371120812639206854697526329, 0.949107912342758524526189684047851,
                                  0.864864423359769072789712788640926, 0.741531185599394439863864773280788,
                                  0.586087235467691130294144845693013, 0.405845151377397166906606412076961,
                                  0.207784955007898467600689403773245, 0.000000000000000000000000000000000};
static const double lb_wgk[8] = {0.022935322010529224963732008058970, 0.063092092629978553290700663189204,
                                  0.104790010322250183839876322541518, 0.140653259715525918745189590510238,
                                  0.169004726639267902826583426598550, 0.190350578064785409913256402421014,
                                  0.204432940075298892414161999234649, 0.209482141084727828012999174891714};
static const double lb_wg[4] = {0.129484966168869693270611432679082, 0.279705391489276667901467771423780,
                                 0.381830050505118944950369775488975, 0.417959183673469387755102040816327};

static double lb_gk15(lb_qctx *q, double a, double b, double *err) {
  double c = 0.5 * (a + b), h = 0.5 * (b - a), fc = lb_qf(q, c), rk = fc * lb_wgk[7], rg = fc * lb_wg[3];
  int j;
  for (j = 0; j < 7; j++) {
    double x = h * lb_xgk[j], f1 = lb_qf(q, c - x), f2 = lb_qf(q, c + x);
    rk += lb_wgk[j] * (f1 + f2);
    if (j % 2 == 1) rg += lb_wg[j / 2] * (f1 + f2);
  }
  *err = fabs((rk - rg) * h);
  return rk * h;
}

static double lb_integrate(OV *fh, double a, double b, double abstol, double reltol, double *errout, int *nfev, const char *fn) {
  lb_qctx q;
  double lo, hi, total = 0, toterr = 0, sign = 1;
  int nint = 1, cap = 64, k, iter;
  double *ia, *ib, *iv, *ie;
  q.fh = fh;
  q.nfev = 0;
  q.fn = fn;
  q.a = a;
  q.b = b;
  if (a == b) { *errout = 0; *nfev = 0; return 0; }
  if (a > b) { double t = a; a = b; b = t; sign = -1; q.a = a; q.b = b; }
  if (isinf(a) && isinf(b)) { q.mode = 3; lo = -1; hi = 1; }
  else if (isinf(b)) { q.mode = 1; lo = 0; hi = 1; }
  else if (isinf(a)) { q.mode = 2; lo = 0; hi = 1; }
  else { q.mode = 0; lo = a; hi = b; }
  ia = (double *)oc_malloc((size_t)cap * sizeof(double));
  ib = (double *)oc_malloc((size_t)cap * sizeof(double));
  iv = (double *)oc_malloc((size_t)cap * sizeof(double));
  ie = (double *)oc_malloc((size_t)cap * sizeof(double));
  ia[0] = lo;
  ib[0] = hi;
  iv[0] = lb_gk15(&q, lo, hi, &ie[0]);
  for (iter = 0; iter < 2000; iter++) {
    int worst = 0;
    total = 0;
    toterr = 0;
    for (k = 0; k < nint; k++) {
      total += iv[k];
      toterr += ie[k];
      if (ie[k] > ie[worst]) worst = k;
    }
    if (toterr <= fmax(abstol, reltol * fabs(total)) || !isfinite(total)) break;
    if (nint + 1 >= cap) {
      cap *= 2;
      ia = (double *)oc_realloc(ia, (size_t)cap * sizeof(double));
      ib = (double *)oc_realloc(ib, (size_t)cap * sizeof(double));
      iv = (double *)oc_realloc(iv, (size_t)cap * sizeof(double));
      ie = (double *)oc_realloc(ie, (size_t)cap * sizeof(double));
    }
    {
      double m = 0.5 * (ia[worst] + ib[worst]);
      if (m <= ia[worst] || m >= ib[worst]) break;
      ia[nint] = m;
      ib[nint] = ib[worst];
      ib[worst] = m;
      iv[worst] = lb_gk15(&q, ia[worst], ib[worst], &ie[worst]);
      iv[nint] = lb_gk15(&q, ia[nint], ib[nint], &ie[nint]);
      nint++;
    }
  }
  free(ia);
  free(ib);
  free(iv);
  free(ie);
  *errout = toterr;
  *nfev = q.nfev;
  return sign * total;
}

OCB(quad) {
  OV *fh;
  double a, b, tol = 1e-10, rtol = 1e-6, err, q;
  int nfev;
  OC_BI_PROLOGUE;
  oc_nargchk("quad", nin, 3, 5);
  fh = lb_fhandle(in[0], "quad");
  a = lb_scal(in[1], "quad");
  b = lb_scal(in[2], "quad");
  if (nin > 3 && !oc_isempty(in[3])) {
    tol = in[3]->re[0];
    if (oc_numel(in[3]) > 1) rtol = in[3]->re[1];
  }
  q = lb_integrate(fh, a, b, tol, rtol, &err, &nfev, "quad");
  out[0] = oc_scalar(q);
  if (nout > 1) out[1] = oc_scalar(err <= fmax(tol, rtol * fabs(q)) ? 0 : 1);
  if (nout > 2) out[2] = oc_scalar(nfev);
  if (nout > 3) out[3] = oc_scalar(err);
  oc_unref(fh);
}

OCB(integral) {
  OV *fh;
  double a, b, at = 1e-10, rt = 1e-6, err, q;
  int nfev, k;
  OC_BI_PROLOGUE;
  if (nin < 3) oc_error("Invalid call to integral");
  fh = lb_fhandle(in[0], "integral");
  a = lb_scal(in[1], "integral");
  b = lb_scal(in[2], "integral");
  for (k = 3; k + 1 < nin; k += 2) {
    if (lb_isopt(in[k], "AbsTol")) at = lb_scal(in[k + 1], "integral");
    else if (lb_isopt(in[k], "RelTol")) rt = lb_scal(in[k + 1], "integral");
    else if (lb_isopt(in[k], "ArrayValued") || lb_isopt(in[k], "Waypoints")) { }
    else oc_error("integral: unknown property '%s'", oc_to_cstr(in[k]));
  }
  q = lb_integrate(fh, a, b, at, rt, &err, &nfev, "integral");
  out[0] = oc_scalar(q);
  if (nout > 1) out[1] = oc_scalar(err);
  oc_unref(fh);
}

/* ------------------------------------------------------------------ */
/* FFT                                                                 */
/* ------------------------------------------------------------------ */
/* cached tables of cos/sin(2*pi*k/n), k = 0..n-1 (oc_twiddle reduces k/n,
   so tw_n[k*(n/len)] is bit-identical to oc_twiddle(k, len)) */
#define LB_TWC 8
static struct { oc_idx n; double *c, *s; unsigned long use; } lb_twc[LB_TWC];
static unsigned long lb_twclock = 0;
static void lb_twtab(oc_idx n, const double **c, const double **s) {
  int i, victim = 0;
  oc_idx k;
  for (i = 0; i < LB_TWC; i++)
    if (lb_twc[i].n == n && lb_twc[i].c) {
      lb_twc[i].use = ++lb_twclock;
      *c = lb_twc[i].c;
      *s = lb_twc[i].s;
      return;
    }
  for (i = 1; i < LB_TWC; i++)
    if (lb_twc[i].use < lb_twc[victim].use) victim = i;
  free(lb_twc[victim].c);
  free(lb_twc[victim].s);
  lb_twc[victim].c = (double *)oc_malloc(sizeof(double) * (size_t)n);
  lb_twc[victim].s = (double *)oc_malloc(sizeof(double) * (size_t)n);
  for (k = 0; k < n; k++) oc_twiddle(k, n, &lb_twc[victim].c[k], &lb_twc[victim].s[k]);
  lb_twc[victim].n = n;
  lb_twc[victim].use = ++lb_twclock;
  *c = lb_twc[victim].c;
  *s = lb_twc[victim].s;
}

static void lb_fft_pow2(double *re, double *im, oc_idx n, int inv) {
  oc_idx i, j, k, len;
  const double *tc, *ts;
  for (i = 1, j = 0; i < n; i++) {
    oc_idx bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      double t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  if (n < 2) return;
  lb_twtab(n, &tc, &ts);
  for (len = 2; len <= n; len <<= 1) {
    oc_idx step = n / len, h = len / 2;
    for (i = 0; i < n; i += len) {
      for (k = 0; k < h; k++) {
        double wr = tc[k * step], wi = inv ? ts[k * step] : -ts[k * step];
        oc_idx p = i + k, q = i + k + h;
        double xr = re[q] * wr - im[q] * wi, xi = re[q] * wi + im[q] * wr;
        re[q] = re[p] - xr;
        im[q] = im[p] - xi;
        re[p] += xr;
        im[p] += xi;
      }
    }
  }
}

/* mixed-radix decimation in time (generic butterflies), out of place */
static void lb_fft_mr(double *or_, double *oi, const double *ir, const double *ii, oc_idx fstride, const oc_idx *fac,
                      const double *tc, const double *ts, oc_idx N, int inv, double *scr, double *sci) {
  oc_idx p = fac[0], m = fac[1], q, u, k;
  if (m == 1) {
    for (q = 0; q < p; q++) {
      or_[q] = ir[q * fstride];
      oi[q] = ii[q * fstride];
    }
  } else {
    for (q = 0; q < p; q++) lb_fft_mr(or_ + q * m, oi + q * m, ir + q * fstride, ii + q * fstride, fstride * p, fac + 2, tc, ts, N, inv, scr, sci);
  }
#define LB_TW(j, wr, wi) do { oc_idx tj_ = (j); wr = tc[tj_]; wi = inv ? ts[tj_] : -ts[tj_]; } while (0)
#define LB_CMUL(ar, ai, br, bi, cr, ci) do { double tr_ = (ar) * (br) - (ai) * (bi); ci = (ar) * (bi) + (ai) * (br); cr = tr_; } while (0)
  if (p == 2) {
    for (u = 0; u < m; u++) {
      double wr, wi, xr, xi;
      LB_TW(u * fstride, wr, wi);
      LB_CMUL(or_[u + m], oi[u + m], wr, wi, xr, xi);
      or_[u + m] = or_[u] - xr;
      oi[u + m] = oi[u] - xi;
      or_[u] += xr;
      oi[u] += xi;
    }
    return;
  }
  if (p == 3) {
    double er, ei;
    LB_TW(fstride * m, er, ei);
    for (u = 0; u < m; u++) {
      double w1r, w1i, w2r, w2i, s1r, s1i, s2r, s2i, s3r, s3i, s0r, s0i, f1r, f1i;
      LB_TW(u * fstride, w1r, w1i);
      LB_TW(2 * u * fstride, w2r, w2i);
      LB_CMUL(or_[u + m], oi[u + m], w1r, w1i, s1r, s1i);
      LB_CMUL(or_[u + 2 * m], oi[u + 2 * m], w2r, w2i, s2r, s2i);
      s3r = s1r + s2r; s3i = s1i + s2i;
      s0r = (s1r - s2r) * ei; s0i = (s1i - s2i) * ei;
      f1r = or_[u] - s3r * 0.5; f1i = oi[u] - s3i * 0.5;
      or_[u] += s3r; oi[u] += s3i;
      or_[u + 2 * m] = f1r + s0i; oi[u + 2 * m] = f1i - s0r;
      or_[u + m] = f1r - s0i; oi[u + m] = f1i + s0r;
    }
    return;
  }
  if (p == 4) {
    for (u = 0; u < m; u++) {
      double w1r, w1i, w2r, w2i, w3r, w3i, a0r, a0i, a1r, a1i, a2r, a2i, s3r, s3i, s4r, s4i, s5r, s5i;
      LB_TW(u * fstride, w1r, w1i);
      LB_TW(2 * u * fstride, w2r, w2i);
      LB_TW(3 * u * fstride, w3r, w3i);
      LB_CMUL(or_[u + m], oi[u + m], w1r, w1i, a0r, a0i);
      LB_CMUL(or_[u + 2 * m], oi[u + 2 * m], w2r, w2i, a1r, a1i);
      LB_CMUL(or_[u + 3 * m], oi[u + 3 * m], w3r, w3i, a2r, a2i);
      s5r = or_[u] - a1r; s5i = oi[u] - a1i;
      or_[u] += a1r; oi[u] += a1i;
      s3r = a0r + a2r; s3i = a0i + a2i;
      s4r = a0r - a2r; s4i = a0i - a2i;
      or_[u + 2 * m] = or_[u] - s3r; oi[u + 2 * m] = oi[u] - s3i;
      or_[u] += s3r; oi[u] += s3i;
      if (inv) {
        or_[u + m] = s5r - s4i; oi[u + m] = s5i + s4r;
        or_[u + 3 * m] = s5r + s4i; oi[u + 3 * m] = s5i - s4r;
      } else {
        or_[u + m] = s5r + s4i; oi[u + m] = s5i - s4r;
        or_[u + 3 * m] = s5r - s4i; oi[u + 3 * m] = s5i + s4r;
      }
    }
    return;
  }
  if (p == 5) {
    double yar, yai, ybr, ybi;
    LB_TW(fstride * m, yar, yai);
    LB_TW(2 * fstride * m, ybr, ybi);
    for (u = 0; u < m; u++) {
      double w1r, w1i, w2r, w2i, w3r, w3i, w4r, w4i, s0r, s0i, s1r, s1i, s2r, s2i, s3r, s3i, s4r, s4i;
      double s5r, s5i, s6r, s6i, s7r, s7i, s8r, s8i, s9r, s9i, s10r, s10i, s11r, s11i, s12r, s12i;
      LB_TW(u * fstride, w1r, w1i);
      LB_TW(2 * u * fstride, w2r, w2i);
      LB_TW(3 * u * fstride, w3r, w3i);
      LB_TW(4 * u * fstride, w4r, w4i);
      s0r = or_[u]; s0i = oi[u];
      LB_CMUL(or_[u + m], oi[u + m], w1r, w1i, s1r, s1i);
      LB_CMUL(or_[u + 2 * m], oi[u + 2 * m], w2r, w2i, s2r, s2i);
      LB_CMUL(or_[u + 3 * m], oi[u + 3 * m], w3r, w3i, s3r, s3i);
      LB_CMUL(or_[u + 4 * m], oi[u + 4 * m], w4r, w4i, s4r, s4i);
      s7r = s1r + s4r; s7i = s1i + s4i;
      s10r = s1r - s4r; s10i = s1i - s4i;
      s8r = s2r + s3r; s8i = s2i + s3i;
      s9r = s2r - s3r; s9i = s2i - s3i;
      or_[u] = s0r + s7r + s8r; oi[u] = s0i + s7i + s8i;
      s5r = s0r + s7r * yar + s8r * ybr; s5i = s0i + s7i * yar + s8i * ybr;
      s6r = s10i * yai + s9i * ybi; s6i = -(s10r * yai + s9r * ybi);
      or_[u + m] = s5r - s6r; oi[u + m] = s5i - s6i;
      or_[u + 4 * m] = s5r + s6r; oi[u + 4 * m] = s5i + s6i;
      s11r = s0r + s7r * ybr + s8r * yar; s11i = s0i + s7i * ybr + s8i * yar;
      s12r = -s10i * ybi + s9i * yai; s12i = s10r * ybi - s9r * yai;
      or_[u + 2 * m] = s11r + s12r; oi[u + 2 * m] = s11i + s12i;
      or_[u + 3 * m] = s11r - s12r; oi[u + 3 * m] = s11i - s12i;
    }
    return;
  }
#undef LB_TW
#undef LB_CMUL
  for (u = 0; u < m; u++) {
    k = u;
    for (q = 0; q < p; q++, k += m) {
      scr[q] = or_[k];
      sci[q] = oi[k];
    }
    k = u;
    for (q = 0; q < p; q++, k += m) {
      oc_idx tw = 0, j;
      double sr = scr[0], si = sci[0];
      for (j = 1; j < p; j++) {
        double wr, wi;
        tw += fstride * k;
        if (tw >= N) tw -= N;
        wr = tc[tw];
        wi = inv ? ts[tw] : -ts[tw];
        sr += scr[j] * wr - sci[j] * wi;
        si += scr[j] * wi + sci[j] * wr;
      }
      or_[k] = sr;
      oi[k] = si;
    }
  }
}

static void lb_fft_any(double *re, double *im, oc_idx n, int inv) {
  oc_idx k, j, m;
  if (n <= 1) return;
  if ((n & (n - 1)) == 0) { lb_fft_pow2(re, im, n, inv); return; }
  if (n <= 64) {
    double *or_ = (double *)oc_malloc((size_t)n * sizeof(double)), *oi = (double *)oc_malloc((size_t)n * sizeof(double));
    double sg = inv ? 1 : -1;
    for (k = 0; k < n; k++) {
      /* pair x[j] with x[n-j]: exact cancellations for symmetric data, as in FFTW's small codelets */
      double sr = re[0], si = im[0];
      for (j = 1; j <= (n - 1) / 2; j++) {
        double c, s, ar = re[j] + re[n - j], ai = im[j] + im[n - j], br = re[j] - re[n - j], bi = im[j] - im[n - j];
        oc_twiddle((k * j) % n, n, &c, &s);
        sr += ar * c - sg * s * bi;
        si += ai * c + sg * s * br;
      }
      if ((n & 1) == 0) {
        double sgn = (k & 1) ? -1.0 : 1.0;
        sr += re[n / 2] * sgn;
        si += im[n / 2] * sgn;
      }
      or_[k] = sr;
      oi[k] = si;
    }
    memcpy(re, or_, (size_t)n * sizeof(double));
    memcpy(im, oi, (size_t)n * sizeof(double));
    free(or_);
    free(oi);
    return;
  }
  {
    /* factor n; mixed radix when every prime factor is small */
    oc_idx fac[128], rest = n, pmax = 1;
    int nf = 0;
    while (rest % 4 == 0 && nf < 60) { fac[2 * nf] = 4; rest /= 4; nf++; }
    while (rest % 2 == 0 && nf < 60) { fac[2 * nf] = 2; rest /= 2; nf++; }
    for (k = 3; k * k <= rest && nf < 60; k += 2)
      while (rest % k == 0 && nf < 60) { fac[2 * nf] = k; rest /= k; nf++; }
    if (rest > 1 && nf < 60) { fac[2 * nf] = rest; nf++; }
    for (j = 0; j < nf; j++)
      if (fac[2 * j] > pmax) pmax = fac[2 * j];
    if (pmax <= 64) {
      const double *tc, *ts;
      double *or_ = (double *)oc_malloc((size_t)n * sizeof(double)), *oi = (double *)oc_malloc((size_t)n * sizeof(double));
      double scr[64], sci[64];
      oc_idx rem = n;
      for (j = 0; j < nf; j++) {
        rem /= fac[2 * j];
        fac[2 * j + 1] = rem;
      }
      lb_twtab(n, &tc, &ts);
      lb_fft_mr(or_, oi, re, im, 1, fac, tc, ts, n, inv, scr, sci);
      memcpy(re, or_, (size_t)n * sizeof(double));
      memcpy(im, oi, (size_t)n * sizeof(double));
      free(or_);
      free(oi);
      return;
    }
  }
  /* Bluestein for lengths with a large prime factor */
  m = 1;
  while (m < 2 * n - 1) m <<= 1;
  {
    double *ar = (double *)oc_calloc((size_t)m, sizeof(double)), *ai = (double *)oc_calloc((size_t)m, sizeof(double));
    double *br = (double *)oc_calloc((size_t)m, sizeof(double)), *bi = (double *)oc_calloc((size_t)m, sizeof(double));
    double *wr = (double *)oc_malloc((size_t)n * sizeof(double)), *wi = (double *)oc_malloc((size_t)n * sizeof(double));
    double sg = inv ? 1 : -1;
    for (k = 0; k < n; k++) {
      oc_idx kk = (oc_idx)(((uint64_t)k * (uint64_t)k) % (uint64_t)(2 * n));
      oc_twiddle(kk, 2 * n, &wr[k], &wi[k]);
      wi[k] *= sg;
    }
    for (k = 0; k < n; k++) {
      ar[k] = re[k] * wr[k] - im[k] * wi[k];
      ai[k] = re[k] * wi[k] + im[k] * wr[k];
    }
    br[0] = wr[0];
    bi[0] = -wi[0];
    for (k = 1; k < n; k++) {
      br[k] = br[m - k] = wr[k];
      bi[k] = bi[m - k] = -wi[k];
    }
    lb_fft_pow2(ar, ai, m, 0);
    lb_fft_pow2(br, bi, m, 0);
    for (k = 0; k < m; k++) {
      double xr = ar[k] * br[k] - ai[k] * bi[k], xi = ar[k] * bi[k] + ai[k] * br[k];
      ar[k] = xr;
      ai[k] = xi;
    }
    lb_fft_pow2(ar, ai, m, 1);
    for (k = 0; k < n; k++) {
      double xr = ar[k] / (double)m, xi = ai[k] / (double)m;
      re[k] = xr * wr[k] - xi * wi[k];
      im[k] = xr * wi[k] + xi * wr[k];
    }
    free(ar);
    free(ai);
    free(br);
    free(bi);
    free(wr);
    free(wi);
  }
}

void oc_fft1d(double *re, double *im, oc_idx n, int inv) { lb_fft_any(re, im, n, inv); } /* used by octrt_num.c */

static void lb_fftbi(int inv, int nin, OV **in, OV **out) {
  const char *fn = inv ? "ifft" : "fft";
  OV *x, *o;
  oc_idx N, len, m, s, k, stride;
  int dim;
  double *br, *bi;
  oc_nargchk(fn, nin, 1, 3);
  x = in[0];
  lb_req_num(x, fn);
  dim = (nin > 2) ? lb_getdim(in[2], fn) : lb_defdim(x);
  if (oc_ndims(x) > 2 && dim >= 2) {
    OV *a[3];
    a[1] = nin > 1 ? in[1] : NULL;
    if (!a[1]) a[1] = oc_empty();
    if (lb_along(inv ? oc_bi_ifft : oc_bi_fft, x, dim, 3, a, 2, 1, out)) {
      if (nin <= 1) oc_unref(a[1]);
      return;
    }
  }
  if (dim > 2) {
    /* a dimension beyond the array: transform of length-1 slices (or padded) */
    if (nin > 1 && !oc_isempty(in[1])) oc_error("%s: N-D arrays are not supported", fn);
    out[0] = oc_copy(x);
    return;
  }
  len = dim == 1 ? x->r : x->c;
  N = len;
  if (nin > 1 && !oc_isempty(in[1])) {
    double nn = lb_scal(in[1], fn);
    if (!(nn >= 1) || nn != floor(nn)) oc_error("%s: number of points N must be greater than zero", fn);
    N = (oc_idx)nn;
  }
  if (oc_numel(x) == 0) { out[0] = lb_dmat(x->r, x->c); return; }
  if (dim == 1) { o = oc_alloc_cplx((oc_class)lb_fcls(x->cls), N, x->c); m = x->c; stride = 1; }
  else { o = oc_alloc_cplx((oc_class)lb_fcls(x->cls), x->r, N); m = x->r; stride = x->r; }
  br = (double *)oc_calloc((size_t)N, sizeof(double));
  bi = (double *)oc_calloc((size_t)N, sizeof(double));
  for (s = 0; s < m; s++) {
    oc_idx ib = dim == 1 ? s * x->r : s, ob = dim == 1 ? s * N : s;
    int herm = 1;
    for (k = 0; k < N; k++) {
      if (k < len) { br[k] = x->re[ib + k * stride]; bi[k] = lb_im(x, ib + k * stride); }
      else { br[k] = 0; bi[k] = 0; }
    }
    if (inv) {
      for (k = 1; k < N && herm; k++)
        if (br[k] != br[N - k] || bi[k] != -bi[N - k]) herm = 0;
      if (bi[0] != 0) herm = 0;
    }
    lb_fft_any(br, bi, N, inv);
    if (!inv && !x->im) {
      /* real input: make the spectrum exactly conjugate-symmetric (as r2c FFTs do) */
      bi[0] = 0;
      for (k = 1; k < N - k; k++) { br[N - k] = br[k]; bi[N - k] = -bi[k]; }
      if (N % 2 == 0) bi[N / 2] = 0;
    }
    for (k = 0; k < N; k++) {
      o->re[ob + k * stride] = inv ? br[k] / (double)N : br[k];
      o->im[ob + k * stride] = inv ? (herm ? 0 : bi[k] / (double)N) : bi[k];
    }
  }
  free(br);
  free(bi);
  lb_fixcls(o);
  oc_narrow(o);
  out[0] = o;
}
OCB(fft) { OC_BI_PROLOGUE; lb_fftbi(0, nin, in, out); }
OCB(ifft) { OC_BI_PROLOGUE; lb_fftbi(1, nin, in, out); }
