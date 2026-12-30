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
static double lb_na(void) { return oc_na(); }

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
  if (o->cls == OC_SINGLE) {
    for (k = 0; k < n; k++) o->re[k] = (double)(float)o->re[k];
    if (o->im) for (k = 0; k < n; k++) o->im[k] = (double)(float)o->im[k];
    return;
  }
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
    if (b.re == 0 && b.im == 0) return lb_c(a.re / 0.0, a.im / 0.0);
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
  if (z.im == 0 && !signbit(z.im) && !(z.re < 0)) return lb_c(sqrt(z.re), z.im);
  if (z.re == 0 && z.im == 0) return lb_c(0, z.im);
  t = sqrt((fabs(z.re) + lb_cabs(z)) / 2);
  if (z.re >= 0) return lb_c(t, z.im / (2 * t));
  return lb_c(fabs(z.im) / (2 * t), z.im < 0 || (z.im == 0 && signbit(z.im)) ? -t : t);
}
/* Complex gamma via Lanczos (g=7) with the reflection formula; log-gamma
 * via the same coefficients. Accurate to ~1e-15 for the values Octave
 * defines (poles at non-positive integers return Inf, as in the real path). */
static lb_cx lb_csin(lb_cx z);
static const double lb_lanczos[9] = {0.99999999999980993, 676.5203681218851,
  -1259.1392167224028, 771.32342877765313, -176.61502916214059,
  12.507343278686905, -0.13857109526572012, 9.9843695780195716e-6,
  1.5056327351493116e-7};
static lb_cx lb_cgamma(lb_cx z) {
  int i;
  if (z.im == 0 && z.re <= 0 && z.re == floor(z.re)) return lb_c(INFINITY, 0);
  if (z.re < 0.5) {
    lb_cx s = lb_csin(lb_cmul(lb_c(LB_PI, 0), z));
    lb_cx g = lb_cgamma(lb_c(1 - z.re, -z.im));
    return lb_cdiv(lb_c(LB_PI, 0), lb_cmul(s, g));
  }
  {
    lb_cx zz = lb_c(z.re - 1, z.im), x = lb_c(lb_lanczos[0], 0), t, pw;
    for (i = 1; i < 9; i++) x = lb_cadd(x, lb_cdiv(lb_c(lb_lanczos[i], 0), lb_cadd(zz, lb_c((double)i, 0))));
    t = lb_cadd(zz, lb_c(7.5, 0));
    pw = lb_cexp(lb_cmul(lb_cadd(zz, lb_c(0.5, 0)), lb_clog(t)));
    return lb_cmul(lb_cmul(lb_c(sqrt(2 * LB_PI), 0), pw), lb_cmul(lb_cexp(lb_c(-t.re, -t.im)), x));
  }
}
static lb_cx lb_clgamma(lb_cx z) {
  int i;
  if (z.im == 0 && z.re <= 0 && z.re == floor(z.re)) return lb_c(INFINITY, 0);
  if (z.re < 0.5) {
    lb_cx s = lb_csin(lb_cmul(lb_c(LB_PI, 0), z));
    lb_cx g = lb_clgamma(lb_c(1 - z.re, -z.im));
    return lb_csub(lb_csub(lb_c(log(LB_PI), 0), lb_clog(s)), g);
  }
  {
    lb_cx zz = lb_c(z.re - 1, z.im), x = lb_c(lb_lanczos[0], 0), t;
    for (i = 1; i < 9; i++) x = lb_cadd(x, lb_cdiv(lb_c(lb_lanczos[i], 0), lb_cadd(zz, lb_c((double)i, 0))));
    t = lb_cadd(zz, lb_c(7.5, 0));
    return lb_cadd(lb_cadd(lb_c(0.5 * log(2 * LB_PI), 0),
                           lb_cmul(lb_cadd(zz, lb_c(0.5, 0)), lb_clog(t))),
                   lb_csub(lb_clog(x), t));
  }
}
/* Complex erf: Taylor series for |z| <= 3, asymptotic expansion for erfc
 * for |z| > 3 (with erf(-z) = -erf(z), erfc(-z) = 2 - erfc(z)). */
static lb_cx lb_cerf_series(lb_cx z) {
  lb_cx z2 = lb_cmul(z, z), term = z, sum = z;
  int n;
  for (n = 1; n < 300; n++) {
    double f = (double)(2 * n - 1) / ((double)n * (2 * n + 1));
    term = lb_cmul(lb_cmul(term, z2), lb_c(-f, 0));
    sum = lb_cadd(sum, term);
    if (lb_cabs(term) < 1e-17 * lb_cabs(sum)) break;
  }
  return lb_cmul(sum, lb_c(2.0 / sqrt(LB_PI), 0));
}
static lb_cx lb_cerfc_asym(lb_cx z) { /* Re(z) > 0, |z| > 3 */
  lb_cx z2 = lb_cmul(z, z), sum = lb_c(1, 0), term = lb_c(1, 0), e;
  double prev = 1;
  int n;
  for (n = 1; n < 60; n++) {
    double mag;
    term = lb_cdiv(lb_cmul(term, lb_c((double)(-(2 * n - 1)), 0)), lb_cmul(lb_c(2, 0), z2));
    mag = lb_cabs(term);
    /* asymptotic series: stop at the smallest term (optimal truncation),
     * before the terms start to diverge again */
    if (mag > prev) break;
    prev = mag;
    sum = lb_cadd(sum, term);
    if (mag < 1e-16 * lb_cabs(sum)) break;
  }
  e = lb_cexp(lb_c(-z2.re, -z2.im));
  return lb_cdiv(lb_cmul(e, sum), lb_cmul(z, lb_c(sqrt(LB_PI), 0)));
}
static lb_cx lb_cerf(lb_cx z) {
  if (lb_cabs(z) <= 3) return lb_cerf_series(z);
  /* On the imaginary axis erf(iy) = i*erfi(y) is purely imaginary; the
   * 1 - erfc_asym(z) form is invalid there (Stokes phenomenon: the
   * asymptotic erfc expansion drops the constant 1), which gave
   * erf(4i) a spurious real part of 1. The Taylor series has no
   * cancellation on the axis (all terms share one sign). */
  if (z.re == 0) return lb_cerf_series(z);
  if (z.re >= 0) return lb_csub(lb_c(1, 0), lb_cerfc_asym(z));
  { lb_cx e = lb_cerf(lb_c(-z.re, -z.im)); return lb_c(-e.re, -e.im); }
}
static lb_cx lb_cerfc(lb_cx z) {
  if (lb_cabs(z) <= 3) return lb_csub(lb_c(1, 0), lb_cerf_series(z));
  if (z.re == 0) return lb_csub(lb_c(1, 0), lb_cerf_series(z)); /* see lb_cerf */
  if (z.re >= 0) return lb_cerfc_asym(z);
  return lb_csub(lb_c(2, 0), lb_cerfc_asym(lb_c(-z.re, -z.im)));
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
  e[5] = (uint32_t)(uint64_t)(oc_wall() * 1e6);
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
/* Ziggurat tables of Octave's randmtzig.cc (create_ziggurat_tables / create_ziggurat_float_tables), evaluated
 * once and stored, so the streams do not depend on the C library's exp/log (glibc and the UCRT agree bit for
 * bit; some bundled libms differ in the last place). */
static const uint64_t lb_ki[256] = {
  8416190284920948u, 0u, 6774628846754132u, 7677520152659052u,
  8061537608569706u, 8273463477662850u, 8407514496123960u, 8499835136350465u,
  8567234683134558u, 8618578446237483u, 8658979550320583u, 8691591814763085u,
  8718465117470087u, 8740989007458224u, 8760138492417274u, 8776617738072653u,
  8790947915088034u, 8803522963558493u, 8814646152034174u, 8824554724428979u,
  8833436927219712u, 8841444029026801u, 8848698969548666u, 8855302690813572u,
  8861338844005866u, 8866877337946155u, 8871977048552789u, 8876687911856517u,
  8881052558151494u, 8885107600466198u, 8888884659728808u, 8892411187313549u,
  8895711130184076u, 8898805472677839u, 8901712680814989u, 8904449068990837u,
  8907029104419008u, 8909465661311690u, 8911770234216932u, 8913953117968370u,
  8916023560187258u, 8917989891099221u, 8919859634506764u, 8921639603032983u,
  8923335980176995u, 8924954391263249u, 8926499964999537u, 8927977387062535u,
  8929390946889872u, 8930744578662654u, 8932041897302797u, 8933286230178526u,
  8934480645103322u, 8935627975124157u, 8936730840520449u, 8937791668373126u,
  8938812710011249u, 8939796056599925u, 8940743653096490u, 8941657310770789u,
  8942538718458958u, 8943389452697679u, 8944210986866669u, 8945004699450818u,
  8945771881519230u, 8946513743506430u, 8947231421370463u, 8947925982193667u,
  8948598429284025u, 8949249706828286u, 8949880704142075u, 8950492259557096u,
  8951085163981048u, 8951660164161897u, 8952217965684740u, 8952759235726383u,
  8953284605590188u, 8953794673041287u, 8954290004460246u, 8954771136831346u,
  8955238579580123u, 8955692816273207u, 8956134306192367u, 8956563485793388u,
  8956980770059460u, 8957386553757799u, 8957781212607453u, 8958165104365423u,
  8958538569837653u, 8958901933820840u, 8959255505980417u, 8959599581669657u,
  8959934442694393u, 8960260358027436u, 8960577584476434u, 8960886367308626u,
  8961186940835588u, 8961479528960890u, 8961764345693266u, 8962041595627745u,
  8962311474396955u, 8962574169094642u, 8962829858673310u, 8963078714317695u,
  8963320899795673u, 8963556571788085u, 8963785880198839u, 8964008968446530u,
  8964225973738754u, 8964437027330181u, 8964642254765379u, 8964841776107297u,
  8965035706152275u, 8965224154632340u, 8965407226405534u, 8965585021634947u,
  8965757635957052u, 8965925160639953u, 8966087682732055u, 8966245285201657u,
  8966398047067923u, 8966546043523656u, 8966689346050266u, 8966828022525266u,
  8966962137322676u, 8967091751406581u, 8967216922418168u, 8967337704756474u,
  8967454149653080u, 8967566305240962u, 8967674216617702u, 8967777925903211u,
  8967877472292128u, 8967972892101036u, 8968064218810590u, 8968151483102689u,
  8968234712892753u, 8968313933357176u, 8968389166956015u, 8968460433450955u,
  8968527749918546u, 8968591130758759u, 8968650587698807u, 8968706129792232u,
  8968757763413213u, 8968805492246014u, 8968849317269534u, 8968889236736817u,
  8968925246149460u, 8968957338226741u, 8968985502869353u, 8969009727117536u,
  8969029995103450u, 8969046287997544u, 8969058583948667u, 8969066858017693u,
  8969071082104321u, 8969071224866729u, 8969067251633735u, 8969059124309045u,
  8969046801267160u, 8969030237240468u, 8969009383196996u, 8968984186208218u,
  8968954589306352u, 8968920531330395u, 8968881946760199u, 8968838765537728u,
  8968790912874633u, 8968738309045138u, 8968680869163176u, 8968618502942615u,
  8968551114439256u, 8968478601773210u, 8968400856830126u, 8968317764939530u,
  8968229204528444u, 8968135046748221u, 8968035155072334u, 8967929384862633u,
  8967817582901332u, 8967699586885679u, 8967575224881977u, 8967444314735228u,
  8967306663430302u, 8967162066400074u, 8967010306775436u, 8966851154571576u,
  8966684365804223u, 8966509681528852u, 8966326826795004u, 8966135509506982u,
  8965935419181038u, 8965726225588057u, 8965507577269295u, 8965279099911185u,
  8965040394563353u, 8964791035682066u, 8964530568978732u, 8964258509050525u,
  8963974336766888u, 8963677496382064u, 8963367392339478u, 8963043385728847u,
  8962704790351056u, 8962350868339047u, 8961980825274930u, 8961593804734187u,
  8961188882176582u, 8960765058090368u, 8960321250280539u, 8959856285173244u,
  8959368887986041u, 8958857671586717u, 8958321123830820u, 8957757593128693u,
  8957165271944704u, 8956542177872731u, 8955886131859835u, 8955194733060995u,
  8954465329697326u, 8953694985152301u, 8952880438367481u, 8952018057380786u,
  8951103784572767u, 8950133071831210u, 8949100803386929u, 8948001203479725u,
  8946827725236315u, 8945572916116506u, 8944228253917923u, 8942783945492901u,
  8941228677835351u, 8939549307766225u, 8937730471677702u, 8935754090078970u,
  8933598732090616u, 8931238791116700u, 8928643402399174u, 8925775002338468u,
  8922587382248582u, 8919023015271841u, 8915009316506028u, 8910453300649909u,
  8905233768484580u, 8899189566881475u, 8892101391295202u, 8883662533319100u,
  8873429784347971u, 8860736633794510u, 8844529650149292u, 8823034015404043u,
  8792993062619681u, 8747665408408210u, 8670250209926708u, 8502199523357717u};
static const double lb_wi[256] = {
  0x1.f493b78164498p-52, 0x1.b8d0be3d69918p-56, 0x1.250af3c200a69p-55, 0x1.57cb9383ae55p-55,
  0x1.801fce827fac5p-55, 0x1.a230c2e46389ep-55, 0x1.c004d2f328d93p-55, 0x1.dac2f5a6f312p-55,
  0x1.f32482d4807a6p-55, 0x1.04d32278c832ep-54, 0x1.0f5053b004b4ep-54, 0x1.192a6973f450ap-54,
  0x1.227a28f78456ap-54, 0x1.2b52e38621b3p-54, 0x1.33c3fc055e9edp-54, 0x1.3bd9ec1a11c06p-54,
  0x1.439ef8dfe170ap-54, 0x1.4b1bb363c898dp-54, 0x1.5257562196c1cp-54, 0x1.59580a70673c9p-54,
  0x1.60231cfd82f9bp-54, 0x1.66bd261a2377ep-54, 0x1.6d2a291feca73p-54, 0x1.736dad345c6b6p-54,
  0x1.798ad10b200fp-54, 0x1.7f845ad45d397p-54, 0x1.855cc5341f023p-54, 0x1.8b1649e7a632cp-54,
  0x1.90b2ea94dc2a8p-54, 0x1.96347822b1818p-54, 0x1.9b9c98e37c43bp-54, 0x1.a0eccdca3ab98p-54,
  0x1.a62676d76d6f5p-54, 0x1.ab4ad6e0f24bap-54, 0x1.b05b16d127fd5p-54, 0x1.b5584874191dap-54,
  0x1.ba4368e51bb3p-54, 0x1.bf1d62abea23bp-54, 0x1.c3e70f95872ep-54, 0x1.c8a13a531630bp-54,
  0x1.cd4c9fe7151cap-54, 0x1.d1e9f0e7fe5f7p-54, 0x1.d679d29e3510dp-54, 0x1.dafce0022edeep-54,
  0x1.df73aa9f0ae8dp-54, 0x1.e3debb5d2292dp-54, 0x1.e83e93379ad08p-54, 0x1.ec93abdf8c395p-54,
  0x1.f0de784efa595p-54, 0x1.f51f654d83c88p-54, 0x1.f956d9e87202bp-54, 0x1.fd8537df97991p-54,
  0x1.00d56e041db89p-53, 0x1.02e40f5393759p-53, 0x1.04eea9e164ed4p-53, 0x1.06f565b7249f9p-53,
  0x1.08f8690719efdp-53, 0x1.0af7d84bc0d06p-53, 0x1.0cf3d664b796dp-53, 0x1.0eec84b15b64dp-53,
  0x1.10e203294c4bdp-53, 0x1.12d470730bf74p-53, 0x1.14c3e9f8e41d8p-53, 0x1.16b08bfc3d191p-53,
  0x1.189a71a788c7ep-53, 0x1.1a81b51ee20a3p-53, 0x1.1c666f8f7deb3p-53, 0x1.1e48b93e088dcp-53,
  0x1.2028a9940561p-53, 0x1.2206572c47d17p-53, 0x1.23e1d7de97a07p-53, 0x1.25bb40ca92399p-53,
  0x1.2792a661d8bcdp-53, 0x1.29681c7199017p-53, 0x1.2b3bb62b7e88p-53, 0x1.2d0d862e172a1p-53,
  0x1.2edd9e8cb647fp-53, 0x1.30ac10d6e0469p-53, 0x1.3278ee1f4755fp-53, 0x1.3444470261b6ap-53,
  0x1.360e2baca1034p-53, 0x1.37d6abe05165dp-53, 0x1.399dd6fb270e9p-53, 0x1.3b63bbfb7fc17p-53,
  0x1.3d2869855dd8p-53, 0x1.3eebede721aacp-53, 0x1.40ae571e05f24p-53, 0x1.426fb2da63591p-53,
  0x1.44300e83bf25ap-53, 0x1.45ef773ca8993p-53, 0x1.47adf9e6685eap-53, 0x1.496ba3248525ep-53,
  0x1.4b287f6020506p-53, 0x1.4ce49acb2d5fdp-53, 0x1.4ea0016386a9cp-53, 0x1.505abef5e1a6dp-53,
  0x1.5214df20a50d8p-53, 0x1.53ce6d56a2c3dp-53, 0x1.558774e1b7925p-53, 0x1.574000e552644p-53,
  0x1.58f81c60e4c4cp-53, 0x1.5aafd2323e2fbp-53, 0x1.5c672d17d3b48p-53, 0x1.5e1e37b2f5545p-53,
  0x1.5fd4fc89f270fp-53, 0x1.618b860a2e8ffp-53, 0x1.6341de8a27a41p-53, 0x1.64f8104b6f00cp-53,
  0x1.66ae257c960d3p-53, 0x1.6864283b0fbf7p-53, 0x1.6a1a229507dcfp-53, 0x1.6bd01e8b30f36p-53,
  0x1.6d86261289f28p-53, 0x1.6f3c43161c483p-53, 0x1.70f27f78b3573p-53, 0x1.72a8e5168e1a6p-53,
  0x1.745f7dc70bc13p-53, 0x1.7616535e540adp-53, 0x1.77cd6faefc22dp-53, 0x1.7984dc8ba8bcbp-53,
  0x1.7b3ca3c8ae294p-53, 0x1.7cf4cf3daf1d9p-53, 0x1.7ead68c73ae15p-53, 0x1.80667a486b99ep-53,
  0x1.82200dac85645p-53, 0x1.83da2ce896f32p-53, 0x1.8594e1fd1c628p-53, 0x1.875036f7a4f7ep-53,
  0x1.890c35f47c831p-53, 0x1.8ac8e92059192p-53, 0x1.8c865aba0de35p-53, 0x1.8e44951443c0ap-53,
  0x1.9003a297387bcp-53, 0x1.91c38dc2855bcp-53, 0x1.9384612eeddb8p-53, 0x1.954627903758cp-53,
  0x1.9708ebb70a936p-53, 0x1.98ccb892dfdbfp-53, 0x1.9a919933f6d92p-53, 0x1.9c5798cd5ad43p-53,
  0x1.9e1ec2b6f486dp-53, 0x1.9fe7226faa6eap-53, 0x1.a1b0c39f90b75p-53, 0x1.a37bb21a29d81p-53,
  0x1.a547f9e0b90efp-53, 0x1.a715a724a7f4dp-53, 0x1.a8e4c64a00726p-53, 0x1.aab563e9fc731p-53,
  0x1.ac878cd5acc36p-53, 0x1.ae5b4e18b89dep-53, 0x1.b030b4fc378p-53, 0x1.b207cf09a6f7ep-53,
  0x1.b3e0aa0dfe361p-53, 0x1.b5bb541ce14a1p-53, 0x1.b797db93f6101p-53, 0x1.b9764f1e5cf51p-53,
  0x1.bb56bdb84fdbep-53, 0x1.bd3936b2e992ep-53, 0x1.bf1dc9b81874ap-53, 0x1.c10486cebefa2p-53,
  0x1.c2ed7e5f05369p-53, 0x1.c4d8c136de693p-53, 0x1.c6c6608ec60b5p-53, 0x1.c8b66e0eb8p-53,
  0x1.caa8fbd367ccdp-53, 0x1.cc9e1c73bb0eap-53, 0x1.ce95e3068bacap-53, 0x1.d0906328b6a39p-53,
  0x1.d28db1037ca23p-53, 0x1.d48de1533a181p-53, 0x1.d691096e7cc94p-53, 0x1.d8973f4d7d74dp-53,
  0x1.daa0999204a4dp-53, 0x1.dcad2f8fc252p-53, 0x1.debd195520a7ep-53, 0x1.e0d06fb49ae98p-53,
  0x1.e2e74c4ea23a7p-53, 0x1.e501c99c1ae6fp-53, 0x1.e72002f97db41p-53, 0x1.e94214b2a9c5cp-53,
  0x1.eb681c0f74c9p-53, 0x1.ed923761084f7p-53, 0x1.efc086101ca9bp-53, 0x1.f1f328ac23146p-53,
  0x1.f42a40fb72bc7p-53, 0x1.f665f20c8dff6p-53, 0x1.f8a6604897644p-53, 0x1.faebb187101b4p-53,
  0x1.fd360d22fc6aep-53, 0x1.ff859c118d567p-53, 0x1.00ed447d3903dp-52, 0x1.021a8028fb929p-52,
  0x1.034a983a8f2a6p-52, 0x1.047da4e3ee5dbp-52, 0x1.05b3bf6ada3acp-52, 0x1.06ed023a716bp-52,
  0x1.082988f631e79p-52, 0x1.0969708e892dp-52, 0x1.0aacd7571b15ap-52, 0x1.0bf3dd1eec4f7p-52,
  0x1.0d3ea34aa2df9p-52, 0x1.0e8d4cf115675p-52, 0x1.0fdffefa690b2p-52, 0x1.1136e04206156p-52,
  0x1.129219bbb4e64p-52, 0x1.13f1d69c3fab5p-52, 0x1.1556448601f9dp-52, 0x1.16bf93b9de06ep-52,
  0x1.182df74d203f5p-52, 0x1.19a1a564edd5ap-52, 0x1.1b1ad777f2157p-52, 0x1.1c99ca9719877p-52,
  0x1.1e1ebfbe4a036p-52, 0x1.1fa9fc2e2cb18p-52, 0x1.213bc9d04beb3p-52, 0x1.22d477a6fc63bp-52,
  0x1.24745a4ac8e8bp-52, 0x1.261bcc7764b62p-52, 0x1.27cb2faa84bcbp-52, 0x1.2982ecd770131p-52,
  0x1.2b4375329fd27p-52, 0x1.2d0d43196ce88p-52, 0x1.2ee0db1a96c02p-52, 0x1.30becd256a217p-52,
  0x1.32a7b5e6897e9p-52, 0x1.349c405ae0606p-52, 0x1.369d27a339bc1p-52, 0x1.38ab3925634a9p-52,
  0x1.3ac7570ae7cb8p-52, 0x1.3cf27b316f883p-52, 0x1.3f2dbaa60e871p-52, 0x1.417a49cb9d9f6p-52,
  0x1.43d98155452d1p-52, 0x1.464ce44a72e74p-52, 0x1.48d62759c383dp-52, 0x1.4b7739d6b4eccp-52,
  0x1.4e3250dcd7dccp-52, 0x1.5109f53e9a131p-52, 0x1.54011523a7359p-52, 0x1.571b1a94ad95ap-52,
  0x1.5a5c08b718342p-52, 0x1.5dc8a243ac693p-52, 0x1.61669cf86140fp-52, 0x1.653ce7b0060dfp-52,
  0x1.69540be9fdbedp-52, 0x1.6db6b8d09d896p-52, 0x1.72728f05f70d7p-52, 0x1.779955608fd5bp-52,
  0x1.7d42df4d6c5c3p-52, 0x1.839030529e9c6p-52, 0x1.8ab0fbfaa7412p-52, 0x1.92ee0946f3d1ap-52,
  0x1.9cbee014050dfp-52, 0x1.a8fdc7894718cp-52, 0x1.b981f3878f995p-52, 0x1.d3bb48209ad33p-52};
static const double lb_fi[256] = {
  0x1p+0, 0x1.f446ac97c0265p-1, 0x1.eb7545b6e5a2dp-1, 0x1.e3f11e0296bb2p-1,
  0x1.dd36fa70635f9p-1, 0x1.d70920658fa12p-1, 0x1.d144978a24289p-1, 0x1.cbd33a8a84602p-1,
  0x1.c6a5eceaa82b8p-1, 0x1.c1b1cd9efb947p-1, 0x1.bceeb4ee2d08dp-1, 0x1.b85653a90e04p-1,
  0x1.b3e3a8235bfdap-1, 0x1.af92a3f6dc413p-1, 0x1.ab5fef17af9c6p-1, 0x1.a748bd5519883p-1,
  0x1.a34aafdf6780cp-1, 0x1.9f63bee65e399p-1, 0x1.9b9228d24c563p-1, 0x1.97d4657623514p-1,
  0x1.94291c21c3052p-1, 0x1.908f1bd322352p-1, 0x1.8d0554fe6b8dcp-1, 0x1.898ad48bb899ap-1,
  0x1.861ebfc3863d6p-1, 0x1.82c050f577355p-1, 0x1.7f6ed4b218395p-1, 0x1.7c29a779d0627p-1,
  0x1.78f033ca14bc9p-1, 0x1.75c1f0771708dp-1, 0x1.729e5f44002a7p-1, 0x1.6f850baeb0dfbp-1,
  0x1.6c7589e63eb25p-1, 0x1.696f75e51c96bp-1, 0x1.667272a936f1ep-1, 0x1.637e2985595dfp-1,
  0x1.609249880ae0ap-1, 0x1.5dae86f4b84fep-1, 0x1.5ad29acc8e01cp-1, 0x1.57fe4264d0f3p-1,
  0x1.55313f08e1e03p-1, 0x1.526b55a65eabbp-1, 0x1.4fac4e8213283p-1, 0x1.4cf3f4f49c91ep-1,
  0x1.4a42172dccb23p-1, 0x1.479685fdfc714p-1, 0x1.44f114a49abddp-1, 0x1.425198a35d3b3p-1,
  0x1.3fb7e9958cdc7p-1, 0x1.3d23e10afa266p-1, 0x1.3a955a6633c57p-1, 0x1.380c32bda6eadp-1,
  0x1.358848bf5bd57p-1, 0x1.33097c970a541p-1, 0x1.308fafd64a29fp-1, 0x1.2e1ac55eaa449p-1,
  0x1.2baaa14d7fc57p-1, 0x1.293f28e9432dbp-1, 0x1.26d8429056971p-1, 0x1.2475d5a913eccp-1,
  0x1.2217ca9305a04p-1, 0x1.1fbe0a992f702p-1, 0x1.1d687fe54f92p-1, 0x1.1b17157402fa1p-1,
  0x1.18c9b709b99bdp-1, 0x1.168051286962ap-1, 0x1.143ad105f04d3p-1, 0x1.11f924831795cp-1,
  0x1.0fbb3a232b228p-1, 0x1.0d81010419aaap-1, 0x1.0b4a68d7130b1p-1, 0x1.091761d99b381p-1,
  0x1.06e7dccf09138p-1, 0x1.04bbcafa69335p-1, 0x1.02931e18bd539p-1, 0x1.006dc85b91cdep-1,
  0x1.fc9778c7c5ff1p-2, 0x1.f859da7a9a13dp-2, 0x1.f4229cb30199p-2, 0x1.eff1a717f2c62p-2,
  0x1.ebc6e20bdba59p-2, 0x1.e7a236a4f5d07p-2, 0x1.e3838ea603307p-2, 0x1.df6ad4776cfd2p-2,
  0x1.db57f320beac8p-2, 0x1.d74ad6427709cp-2, 0x1.d3436a102a142p-2, 0x1.cf419b4aeea8ep-2,
  0x1.cb45573c135cbp-2, 0x1.c74e8bb0163b2p-2, 0x1.c35d26f1db70fp-2, 0x1.bf7117c61f2dep-2,
  0x1.bb8a4d671f4cdp-2, 0x1.b7a8b780798dp-2, 0x1.b3cc462b3b5fcp-2, 0x1.aff4e9ea20806p-2,
  0x1.ac2293a5fdbd7p-2, 0x1.a85534aa55844p-2, 0x1.a48cbea213e9ep-2, 0x1.a0c923947011ep-2,
  0x1.9d0a55e1f0f53p-2, 0x1.9950484193ad3p-2, 0x1.959aedbe1183bp-2, 0x1.91ea39b34426p-2,
  0x1.8e3e1fcba6703p-2, 0x1.8a9693fdf061cp-2, 0x1.86f38a8accdf4p-2, 0x1.8354f7faa7fc5p-2,
  0x1.7fbad11b949adp-2, 0x1.7c250aff484p-2, 0x1.78939af92c0f3p-2, 0x1.7506769c81eafp-2,
  0x1.717d93ba9cccdp-2, 0x1.6df8e8612b6ecp-2, 0x1.6a786ad894727p-2, 0x1.66fc11a2633afp-2,
  0x1.6383d377c4babp-2, 0x1.600fa74813828p-2, 0x1.5c9f843772671p-2, 0x1.5933619d751bcp-2,
  0x1.55cb3703d62d1p-2, 0x1.5266fc2539c94p-2, 0x1.4f06a8ebfcd13p-2, 0x1.4baa35710fafep-2,
  0x1.485199fadc80dp-2, 0x1.44fccefc38117p-2, 0x1.41abcd135d515p-2, 0x1.3e5e8d08f2cbbp-2,
  0x1.3b1507cf19c77p-2, 0x1.37cf368086b2cp-2, 0x1.348d125fa283fp-2, 0x1.314e94d5b4bbep-2,
  0x1.2e13b77215be5p-2, 0x1.2adc73e96934ep-2, 0x1.27a8c414e0385p-2, 0x1.2478a1f182fe8p-2,
  0x1.214c079f81cf7p-2, 0x1.1e22ef618d06bp-2, 0x1.1afd539c33ea1p-2, 0x1.17db2ed54a239p-2,
  0x1.14bc7bb353ab8p-2, 0x1.11a134fcf6f75p-2, 0x1.0e8955987541ap-2, 0x1.0b74d88b28c36p-2,
  0x1.0863b8f908b9bp-2, 0x1.0555f22433149p-2, 0x1.024b7f6c7baf9p-2, 0x1.fe88b89e01ed8p-3,
  0x1.f88108cb8bb6bp-3, 0x1.f27fe6cea202ap-3, 0x1.ec854a4ca21c2p-3, 0x1.e6912b228c089p-3,
  0x1.e0a381645f35fp-3, 0x1.dabc455c81015p-3, 0x1.d4db6f8b2cf92p-3, 0x1.cf00f8a5eec4bp-3,
  0x1.c92cd99725a1p-3, 0x1.c35f0b7d91641p-3, 0x1.bd9787abe8fdep-3, 0x1.b7d647a87a72bp-3,
  0x1.b21b452cd4505p-3, 0x1.ac667a2578a1bp-3, 0x1.a6b7e0b1996ep-3, 0x1.a10f7322decf1p-3,
  0x1.9b6d2bfd36b63p-3, 0x1.95d105f6ae788p-3, 0x1.903afbf756425p-3, 0x1.8aab09192e973p-3,
  0x1.852128a8200bp-3, 0x1.7f9d5621fd65p-3, 0x1.7a1f8d3690665p-3, 0x1.74a7c9c7b1751p-3,
  0x1.6f3607e96a72fp-3, 0x1.69ca43e2250e8p-3, 0x1.64647a2ae4e9cp-3, 0x1.5f04a76f8df6fp-3,
  0x1.59aac88f3775cp-3, 0x1.5456da9c8c09dp-3, 0x1.4f08dade376a4p-3, 0x1.49c0c6cf6238ep-3,
  0x1.447e9c203c9b4p-3, 0x1.3f4258b69841p-3, 0x1.3a0bfaae928d4p-3, 0x1.34db805b4fafap-3,
  0x1.2fb0e847c7863p-3, 0x1.2a8c3137a53a6p-3, 0x1.256d5a283a9d2p-3, 0x1.20546251885e5p-3,
  0x1.1b4149275c58ap-3, 0x1.16340e5a87443p-3, 0x1.112cb1da2b434p-3, 0x1.0c2b33d524dd1p-3,
  0x1.072f94bb9023dp-3, 0x1.0239d5406be88p-3, 0x1.fa93ecb6ba232p-4, 0x1.f0bff29528b67p-4,
  0x1.e6f7bf29b1feap-4, 0x1.dd3b561776082p-4, 0x1.d38abb9be0731p-4, 0x1.c9e5f493be6bdp-4,
  0x1.c04d0680b802cp-4, 0x1.b6bff78f34fb7p-4, 0x1.ad3ece9cb6128p-4, 0x1.a3c9933eacaf5p-4,
  0x1.9a604dc9dc0fep-4, 0x1.9103075a50413p-4, 0x1.87b1c9dbf893ep-4, 0x1.7e6ca013f4e4dp-4,
  0x1.753395aaa6d7fp-4, 0x1.6c06b7369a3e7p-4, 0x1.62e612485a445p-4, 0x1.59d1b5774bb6bp-4,
  0x1.50c9b06fa7e17p-4, 0x1.47ce1401b7223p-4, 0x1.3edef2326e83cp-4, 0x1.35fc5e4d989dp-4,
  0x1.2d266cf9b7a28p-4, 0x1.245d344dd546p-4, 0x1.1ba0cbe97ce08p-4, 0x1.12f14d0f259e6p-4,
  0x1.0a4ed2c15d631p-4, 0x1.01b979e31226fp-4, 0x1.f262c2b6ce583p-5, 0x1.e16d547b2c47cp-5,
  0x1.d092efeae600ap-5, 0x1.bfd3e0f289491p-5, 0x1.af3079038c597p-5, 0x1.9ea90f929b758p-5,
  0x1.8e3e02a691375p-5, 0x1.7defb77af80c9p-5, 0x1.6dbe9b39926p-5, 0x1.5dab23cf2ff69p-5,
  0x1.4db5d0e1174f2p-5, 0x1.3ddf2ce993869p-5, 0x1.2e27ce83e3a4fp-5, 0x1.1e9059f1fac92p-5,
  0x1.0f1982e96be0fp-5, 0x1.ff881d7191a2cp-6, 0x1.e121adb82f964p-6, 0x1.c301983cd6ea9p-6,
  0x1.a529f4e234a42p-6, 0x1.879d1b6011823p-6, 0x1.6a5daf40c0f87p-6, 0x1.4d6eaf2fbf966p-6,
  0x1.30d388daba032p-6, 0x1.1490334606b67p-6, 0x1.f152a4f734696p-7, 0x1.ba48d274febdcp-7,
  0x1.841040d8df3cap-7, 0x1.4eb96421b129fp-7, 0x1.1a5922995660bp-7, 0x1.ce160f8ecbd47p-8,
  0x1.69ea8d90cf658p-8, 0x1.08a1f03b0d9d6p-8, 0x1.55f9f43c1d644p-9, 0x1.4a605b6b9f70fp-10};
static const uint64_t lb_ke[256] = {
  7971545857431494u, 0u, 5485857970336037u, 6877400373607409u,
  7489560515621019u, 7829793950745714u, 8045251395085587u, 8193552821270896u,
  8301707212298418u, 8384003209374830u, 8448689755168200u, 8500854585063477u,
  8543802742323104u, 8579772857648237u, 8610334328270396u, 8636619566280862u,
  8659465946817879u, 8679505875409357u, 8697225801520777u, 8713005977443535u,
  8727147906454691u, 8739893704890037u, 8751440024696698u, 8761948238062960u,
  8771552003860597u, 8780362968290612u, 8788475114930439u, 8795968123070796u,
  8802909988292859u, 8809359087581713u, 8815365821575971u, 8820973931588801u,
  8826221564107157u, 8831142137483406u, 8835765052397424u, 8840116277974650u,
  8844218838221543u, 8848093218006260u, 8851757703688505u, 8855228670347737u,
  8858520825126080u, 8861647414312949u, 8864620400320394u, 8867450613535033u,
  8870147883110754u, 8872721150032147u, 8875178565190243u, 8877527574738172u,
  8879774994610605u, 8881927075778635u, 8883989561556502u, 8885967738067170u,
  8887866478800855u, 8889690284057819u, 8891443315947668u, 8893129429518481u,
  8894752200505985u, 8896314950123265u, 8897820767252858u, 8899272528353284u,
  8900672915349967u, 8902024431744704u, 8903329417147195u, 8904590060406012u,
  8905808411494019u, 8906986392283811u, 8908125806332287u, 8909228347778946u,
  8910295609450181u, 8911329090250870u, 8912330201915376u, 8913300275181656u,
  8914240565445169u, 8915152257942917u, 8916036472512491u, 8916894267966146u,
  8917726646115692u, 8918534555480191u, 8919318894705171u, 8920080515719157u,
  8920820226650620u, 8921538794526265u, 8922236947769419u, 8922915378515481u,
  8923574744759821u, 8924215672351959u, 8924838756848638u, 8925444565237162u,
  8926033637539418u, 8926606488305931u, 8927163608008600u, 8927705464339880u,
  8928232503425546u, 8928745150957558u, 8929243813252980u, 8929728878244356u,
  8930200716406566u, 8930659681624711u, 8931106112007191u, 8931540330647877u,
  8931962646340836u, 8932373354250909u, 8932772736543126u, 8933161062973653u,
  8933538591444896u, 8933905568527004u, 8934262229948012u, 8934608801054530u,
  8934945497244895u, 8935272524376416u, 8935590079148329u, 8935898349461877u,
  8936197514758883u, 8936487746340036u, 8936769207664050u, 8937042054628745u,
  8937306435835060u, 8937562492834856u, 8937810360363403u, 8938050166557285u,
  8938282033158467u, 8938506075705164u, 8938722403710132u, 8938931120826947u,
  8939132325004767u, 8939326108632064u, 8939512558669762u, 8939691756774160u,
  8939863779409990u, 8940028697953973u, 8940186578789102u, 8940337483389967u,
  8940481468399304u, 8940618585695992u, 8940748882454663u, 8940872401197050u,
  8940989179835209u, 8941099251706688u, 8941202645601705u, 8941299385782369u,
  8941389491993960u, 8941472979468231u, 8941549858918699u, 8941620136527849u,
  8941683813926149u, 8941740888162738u, 8941791351667642u, 8941835192205303u,
  8941872392819228u, 8941902931767473u, 8941926782448692u, 8941943913318396u,
  8941954287795085u, 8941957864155807u, 8941954595420726u, 8941944429226145u,
  8941927307685494u, 8941903167237603u, 8941871938481652u, 8941833545998017u,
  8941787908154234u, 8941734936895207u, 8941674537516675u, 8941606608420920u,
  8941531040853538u, 8941447718620058u, 8941356517781006u, 8941257306323959u,
  8941149943810914u, 8941034280999230u, 8940910159434165u, 8940777411010893u,
  8940635857503636u, 8940485310059378u, 8940325568653339u, 8940156421503112u,
  8939977644438116u, 8939789000220576u, 8939590237814000u, 8939381091594596u,
  8939161280500638u, 8938930507114327u, 8938688456670013u, 8938434795982095u,
  8938169172285112u, 8937891211977750u, 8937600519261604u, 8937296674664433u,
  8936979233436517u, 8936647723807418u, 8936301645088912u, 8935940465608205u,
  8935563620453574u, 8935170509012444u, 8934760492279317u, 8934332889908232u,
  8933886976981030u, 8933421980459035u, 8932937075281381u, 8932431380068266u,
  8931903952381602u, 8931353783488910u, 8930779792568493u, 8930180820284954u,
  8929555621653500u, 8928902858099224u, 8928221088602964u, 8927508759808349u,
  8926764194944404u, 8925985581394243u, 8925170956711906u, 8924318192855507u,
  8923424978364231u, 8922488798157888u, 8921506910578772u, 8920476321224197u,
  8919393753031107u, 8918255611967911u, 8917057947558150u, 8915796407299443u,
  8914466183841291u, 8913061953535785u, 8911577804662434u, 8910007153233213u,
  8908342643782163u, 8906576031902208u, 8904698044465301u, 8902698212389654u,
  8900564669414923u, 8898283908495805u, 8895840484961221u, 8893216652275641u,
  8890391911743354u, 8887342451323379u, 8884040440144925u, 8880453133239800u,
  8876541723776520u, 8872259855113104u, 8867551668208539u, 8862349204777254u,
  8856568902200014u, 8850106784293917u, 8842831740745004u, 8834575940248167u,
  8825120832349126u, 8814176156651891u, 8801347484544987u, 8786084197194148u,
  8767592496903177u, 8744682338845716u, 8715480686119911u, 8676850260251934u,
  8623083654098354u, 8542525795804797u, 8406823688997809u, 8122426762520768u};
static const double lb_we[256] = {
  0x1.164ec94bf5dc3p-50, 0x1.0589d8b5d408fp-57, 0x1.ad6b2495b4cc6p-57, 0x1.19335a95b8d8ep-56,
  0x1.522e6e54a2a4ep-56, 0x1.85090fbc27a5ep-56, 0x1.b38d1ef79b7aep-56, 0x1.decd8b76dbd7bp-56,
  0x1.03bf049c65c2dp-55, 0x1.170db24d6f662p-55, 0x1.2980290da2625p-55, 0x1.3b388fe3d6ebdp-55,
  0x1.4c515c60bfe16p-55, 0x1.5cdf89d024ab7p-55, 0x1.6cf40f0a72bb2p-55, 0x1.7c9cdda17d00ep-55,
  0x1.8be5954d36063p-55, 0x1.9ad80552237c7p-55, 0x1.a97c8be5d51f8p-55, 0x1.b7da5dddda3b9p-55,
  0x1.c5f7bd78c3f7fp-55, 0x1.d3da24df17c2dp-55, 0x1.e186678f17352p-55, 0x1.ef00ccf5f4fa3p-55,
  0x1.fc4d25d683201p-55, 0x1.04b76ed6a7553p-54, 0x1.0b348479b80f7p-54, 0x1.119f38749f5aap-54,
  0x1.17f8ceb4bdf9bp-54, 0x1.1e426e93e49e1p-54, 0x1.247d26538ff28p-54, 0x1.2aa9ee1236804p-54,
  0x1.30c9aa526da45p-54, 0x1.36dd2e26d81fbp-54, 0x1.3ce53d121629ap-54, 0x1.42e28ca706742p-54,
  0x1.48d5c5f35e70cp-54, 0x1.4ebf86bcd0b8dp-54, 0x1.54a0629786f47p-54, 0x1.5a78e3db8bef6p-54,
  0x1.60498c7dd2ec8p-54, 0x1.6612d6d0c68dap-54, 0x1.6bd5362faa93ep-54, 0x1.71911797990b5p-54,
  0x1.7746e2307796dp-54, 0x1.7cf6f7c7e816cp-54, 0x1.82a1b53fed593p-54, 0x1.884772f2be1e5p-54,
  0x1.8de8850d0c523p-54, 0x1.93853bdfda23dp-54, 0x1.991de42ad1332p-54, 0x1.9eb2c75ff03b8p-54,
  0x1.a4442be148844p-54, 0x1.a9d255396d25bp-54, 0x1.af5d844f224c2p-54, 0x1.b4e5f794c9795p-54,
  0x1.ba6beb33f8f83p-54, 0x1.bfef99359fe92p-54, 0x1.c57139a70d298p-54, 0x1.caf102bc25ad4p-54,
  0x1.d06f28ef0e6f4p-54, 0x1.d5ebdf1d86b87p-54, 0x1.db6756a42905p-54, 0x1.e0e1bf77c31f8p-54,
  0x1.e65b483cf103ep-54, 0x1.ebd41e5e21b5dp-54, 0x1.f14c6e2029499p-54, 0x1.f6c462b57febp-54,
  0x1.fc3c26504a99cp-54, 0x1.00d9f119a3cd6p-53, 0x1.0395df60db15fp-53, 0x1.0651f1c7276f5p-53,
  0x1.090e3bb4b007p-53, 0x1.0bcad03710135p-53, 0x1.0e87c207a2f64p-53, 0x1.114523917ac13p-53,
  0x1.140306f707dbcp-53, 0x1.16c17e1777ff9p-53, 0x1.19809a93d2394p-53, 0x1.1c406dd3d5281p-53,
  0x1.1f01090a9c4ep-53, 0x1.21c27d3b10e04p-53, 0x1.2484db3c2a329p-53, 0x1.274833bd0189fp-53,
  0x1.2a0c9748bcda9p-53, 0x1.2cd2164a53b5dp-53, 0x1.2f98c1103172p-53, 0x1.3260a7cfb7611p-53,
  0x1.3529daa8a1bap-53, 0x1.37f469a851aefp-53, 0x1.3ac064ccfeffcp-53, 0x1.3d8ddc08d336ep-53,
  0x1.405cdf44f09c4p-53, 0x1.432d7e6466cdp-53, 0x1.45ffc94716ca7p-53, 0x1.48d3cfcc883c4p-53,
  0x1.4ba9a1d6b18a5p-53, 0x1.4e814f4cb45ebp-53, 0x1.515ae81d900fcp-53, 0x1.54367c42cb5f9p-53,
  0x1.57141bc316f27p-53, 0x1.59f3d6b4e9cfap-53, 0x1.5cd5bd4119336p-53, 0x1.5fb9dfa56cf28p-53,
  0x1.62a04e3731a2fp-53, 0x1.65891965c9b8ep-53, 0x1.687451bd3ebfp-53, 0x1.6b6207e8d3ce1p-53,
  0x1.6e524cb59a609p-53, 0x1.714531150a9fcp-53, 0x1.743ac61fa041dp-53, 0x1.77331d177d131p-53,
  0x1.7a2e476b1240cp-53, 0x1.7d2c56b7d17f9p-53, 0x1.802d5ccce7278p-53, 0x1.83316badfe62bp-53,
  0x1.86389596108e8p-53, 0x1.8942ecfa40f55p-53, 0x1.8c50848cc6095p-53, 0x1.8f616f3fe1514p-53,
  0x1.9275c048e73e2p-53, 0x1.958d8b235828bp-53, 0x1.98a8e3940bbf5p-53, 0x1.9bc7ddac7035ep-53,
  0x1.9eea8dcdde952p-53, 0x1.a21108ad0592ep-53, 0x1.a53b63556c691p-53, 0x1.a869b32d0f31p-53,
  0x1.ab9c0df81657bp-53, 0x1.aed289dcaadp-53, 0x1.b20d3d66e8bb6p-53, 0x1.b54c3f8cf2543p-53,
  0x1.b88fa7b324fb7p-53, 0x1.bbd78db072612p-53, 0x1.bf2409d2dfd87p-53, 0x1.c27534e42e02fp-53,
  0x1.c5cb282eab1a7p-53, 0x1.c925fd82323fep-53, 0x1.cc85cf395a56ep-53, 0x1.cfeab83ed7182p-53,
  0x1.d354d4130f2bp-53, 0x1.d6c43ed1ea401p-53, 0x1.da391538da50cp-53, 0x1.ddb374ad23581p-53,
  0x1.e1337b426509dp-53, 0x1.e4b947c16a454p-53, 0x1.e844f9af42381p-53, 0x1.ebd6b154a767ap-53,
  0x1.ef6e8fc5b9169p-53, 0x1.f30cb6ea0bc81p-53, 0x1.f6b1498515ed1p-53, 0x1.fa5c6b3efe1e6p-53,
  0x1.fe0e40add09d9p-53, 0x1.00e377af911d5p-52, 0x1.02c34ef11391bp-52, 0x1.04a6b9e9224a3p-52,
  0x1.068dccf1126dbp-52, 0x1.08789cf3aad0fp-52, 0x1.0a673f733c81ap-52, 0x1.0c59ca900947p-52,
  0x1.0e50550efcfb8p-52, 0x1.104af660befcfp-52, 0x1.1249c6a92154bp-52, 0x1.144cdec6f3a2cp-52,
  0x1.1654585c404c1p-52, 0x1.18604dd6fae9ep-52, 0x1.1a70da7a27821p-52, 0x1.1c861a6782a5bp-52,
  0x1.1ea02aa9b3371p-52, 0x1.20bf293f0f4a2p-52, 0x1.22e33524fe55p-52, 0x1.250c6e6403bbap-52,
  0x1.273af61c7daa6p-52, 0x1.296eee942532bp-52, 0x1.2ba87b445db5p-52, 0x1.2de7c0e962d7p-52,
  0x1.302ce59265964p-52, 0x1.327810b2aa7cfp-52, 0x1.34c96b33bc965p-52, 0x1.37211f88ca856p-52,
  0x1.397f59c345143p-52, 0x1.3be447a8d8b83p-52, 0x1.3e5018caddecfp-52, 0x1.40c2fe9f5eeadp-52,
  0x1.433d2c9bd42f8p-52, 0x1.45bed851bc92cp-52, 0x1.4848398d39432p-52, 0x1.4ad98a75da14cp-52,
  0x1.4d7307b1cb127p-52, 0x1.5014f08b99508p-52, 0x1.52bf871acaab1p-52, 0x1.5573106f8a759p-52,
  0x1.582fd4c1b446p-52, 0x1.5af61fa38e106p-52, 0x1.5dc640388bd9cp-52, 0x1.60a0897081877p-52,
  0x1.63855247b2e93p-52, 0x1.6674f60c3f431p-52, 0x1.696fd4a9748eep-52, 0x1.6c7652f9a7b1ep-52,
  0x1.6f88db1f42507p-52, 0x1.72a7dce5cd218p-52, 0x1.75d3ce2bd71c3p-52, 0x1.790d2b56b71f9p-52,
  0x1.7c5477d1476d3p-52, 0x1.7faa3e96e1412p-52, 0x1.830f12cc0bec3p-52, 0x1.8683906687341p-52,
  0x1.8a085ce695baap-52, 0x1.8d9e2823b3695p-52, 0x1.9145ad2f37543p-52, 0x1.94ffb34fc2a0dp-52,
  0x1.98cd0f18d1ad7p-52, 0x1.9caea3a24d9e9p-52, 0x1.a0a563e49f177p-52, 0x1.a4b2543e84c3ap-52,
  0x1.a8d68c2ad86e8p-52, 0x1.ad13382d845c3p-52, 0x1.b1699c003b608p-52, 0x1.b5db15091ea0ep-52,
  0x1.ba691d276da5dp-52, 0x1.bf154de4bef76p-52, 0x1.c3e1641c2e0a6p-52, 0x1.c8cf442c8c8f3p-52,
  0x1.cde0fecf2a97fp-52, 0x1.d318d6b2738c5p-52, 0x1.d87946fec3becp-52, 0x1.de050af4ef19fp-52,
  0x1.e3bf26e19096p-52, 0x1.e9aaf2af383c1p-52, 0x1.efcc26750ea4ap-52, 0x1.f626e9791f7a7p-52,
  0x1.fcbfe43f6c6e6p-52, 0x1.01ce2b362ec2ep-51, 0x1.056118bf58eefp-51, 0x1.091c1cdcba54ep-51,
  0x1.0d031785d48ap-51, 0x1.111a8034392a6p-51, 0x1.156786775442ap-51, 0x1.19f03bcb3c2d6p-51,
  0x1.1ebbca0c9fa7cp-51, 0x1.23d2bb659919fp-51, 0x1.293f5ae49aaa5p-51, 0x1.2f0e38a4411fp-51,
  0x1.354ee27ccf75dp-51, 0x1.3c14ec7c8b86p-51, 0x1.4379766e41361p-51, 0x1.4b9d7cd4751dp-51,
  0x1.54ad83ccf73f5p-51, 0x1.5ee7ae17313d2p-51, 0x1.6aa676d4bbf72p-51, 0x1.78750d6eac62fp-51,
  0x1.8939fe6f2ed19p-51, 0x1.9e9dc0d487b85p-51, 0x1.bc39e51da71fcp-51, 0x1.ec9d9297ebb83p-51};
static const double lb_fe[256] = {
  0x1p+0, 0x1.e0545e5881147p-1, 0x1.cd0a65081fffcp-1, 0x1.be5007beb7b31p-1,
  0x1.b210f0ee67f32p-1, 0x1.a76baa562faeep-1, 0x1.9de9715556da1p-1, 0x1.95431c455aa3fp-1,
  0x1.8d4a376d3d235p-1, 0x1.85de87806c5bdp-1, 0x1.7ee8a2d24312bp-1, 0x1.7856e9b09d483p-1,
  0x1.721bb5ba94b67p-1, 0x1.6c2c3498418cap-1, 0x1.667fa6d4f5c0ap-1, 0x1.610edc1a7af6ap-1,
  0x1.5bd3d694cac79p-1, 0x1.56c9882da8777p-1, 0x1.51eba1578899ep-1, 0x1.4d366c151f8b2p-1,
  0x1.48a6afb8ee06cp-1, 0x1.44399afa8e128p-1, 0x1.3fecb2bb18b82p-1, 0x1.3bbdc44e1d116p-1,
  0x1.37aada708dddcp-1, 0x1.33b23450e631bp-1, 0x1.2fd23e345da61p-1, 0x1.2c098b61f4f27p-1,
  0x1.2856d111132cp-1, 0x1.24b8e228c50a6p-1, 0x1.212eaba813eccp-1, 0x1.1db7319877b8dp-1,
  0x1.1a518c71e3b29p-1, 0x1.16fce6dce6ff2p-1, 0x1.13b87bc33169fp-1, 0x1.108394a1cc39p-1,
  0x1.0d5d8812b1e2ep-1, 0x1.0a45b8854d02dp-1, 0x1.073b931ee3b8p-1, 0x1.043e8ebd2654bp-1,
  0x1.014e2b160f327p-1, 0x1.fcd3dfe21457cp-2, 0x1.f722d8ebfc6p-2, 0x1.f1886d1eb4253p-2,
  0x1.ec03d4b969d96p-2, 0x1.e6945367dd357p-2, 0x1.e139375e13802p-2, 0x1.dbf1d88a72112p-2,
  0x1.d6bd97db9ed8p-2, 0x1.d19bde97e1a11p-2, 0x1.cc8c1dc40e098p-2, 0x1.c78dcd983fb66p-2,
  0x1.c2a06d00ea588p-2, 0x1.bdc3812aeeebbp-2, 0x1.b8f6951990b8ep-2, 0x1.b439394548075p-2,
  0x1.af8b03428ef65p-2, 0x1.aaeb8d6fdf6ebp-2, 0x1.a65a76aa30145p-2, 0x1.a1d76207521f9p-2,
  0x1.9d61f695a3797p-2, 0x1.98f9df2097badp-2, 0x1.949ec9f9a8115p-2, 0x1.905068c545d09p-2,
  0x1.8c0e704b75d3ep-2, 0x1.87d8984bc3f9p-2, 0x1.83ae9b544613dp-2, 0x1.7f90369b6ce5dp-2,
  0x1.7b7d29dc68022p-2, 0x1.77753735e72e7p-2, 0x1.7378230b08deep-2, 0x1.6f85b3e649ea1p-2,
  0x1.6b9db25e4e99fp-2, 0x1.67bfe8fc60da1p-2, 0x1.63ec2424827e7p-2, 0x1.602231fef5879p-2,
  0x1.5c61e2631ee6fp-2, 0x1.58ab06c3aa9f1p-2, 0x1.54fd721bda3e9p-2, 0x1.5158f8dde89f7p-2,
  0x1.4dbd70e26f92p-2, 0x1.4a2ab158bdad4p-2, 0x1.46a092b80beefp-2, 0x1.431eeeb1841e2p-2,
  0x1.3fa5a0230a14fp-2, 0x1.3c34830abb285p-2, 0x1.38cb747b17defp-2, 0x1.356a528fcd0ddp-2,
  0x1.3210fc6312436p-2, 0x1.2ebf520394271p-2, 0x1.2b75346ae2263p-2, 0x1.2832857457628p-2,
  0x1.24f727d4776fdp-2, 0x1.21c2ff10b7effp-2, 0x1.1e95ef77b09dap-2, 0x1.1b6fde19abc59p-2,
  0x1.1850b0c191981p-2, 0x1.15384dee291eep-2, 0x1.12269ccba9fb9p-2, 0x1.0f1b852d9a66bp-2,
  0x1.0c16ef88f5332p-2, 0x1.0918c4ee93e12p-2, 0x1.0620ef05d90d1p-2, 0x1.032f580797c2bp-2,
  0x1.0043eab934769p-2, 0x1.fabd24cff9351p-3, 0x1.f4fe75c963e7bp-3, 0x1.ef4ba0fe8e098p-3,
  0x1.e9a48005940efp-3, 0x1.e408ed62f83a4p-3, 0x1.de78c48224f37p-3, 0x1.d8f3e1ae3eeb6p-3,
  0x1.d37a220b431fap-3, 0x1.ce0b638f6d09bp-3, 0x1.c8a784fce17ffp-3, 0x1.c34e65db9afecp-3,
  0x1.bdffe67394433p-3, 0x1.b8bbe7c72e4a3p-3, 0x1.b3824b8dcef3cp-3, 0x1.ae52f42eb5b0ap-3,
  0x1.a92dc4bc03c47p-3, 0x1.a412a0edf5cbap-3, 0x1.9f016d1e4c51p-3, 0x1.99fa0e43e1621p-3,
  0x1.94fc69ee6929fp-3, 0x1.900866425bb78p-3, 0x1.8b1de9f5062d3p-3, 0x1.863cdc48c1af8p-3,
  0x1.816525094e7e4p-3, 0x1.7c96ac8851badp-3, 0x1.77d15b99f46fdp-3, 0x1.73151b91a2838p-3,
  0x1.6e61d63ee84e9p-3, 0x1.69b775ea6da26p-3, 0x1.6515e5530d1a9p-3, 0x1.607d0fab06a2ep-3,
  0x1.5bece0954c2b2p-3, 0x1.57654422e78f1p-3, 0x1.52e626d078c46p-3, 0x1.4e6f7583cb6f7p-3,
  0x1.4a011d8983093p-3, 0x1.459b0c92dccc3p-3, 0x1.413d30b386a97p-3, 0x1.3ce7785f8a903p-3,
  0x1.3899d2694d5c7p-3, 0x1.34542dffa0cadp-3, 0x1.30167aabe7d6cp-3, 0x1.2be0a8504cf32p-3,
  0x1.27b2a7260993ep-3, 0x1.238c67bbbe876p-3, 0x1.1f6ddaf3dca63p-3, 0x1.1b56f2031d665p-3,
  0x1.17479e6f0ae77p-3, 0x1.133fd20c9712ep-3, 0x1.0f3f7efec171fp-3, 0x1.0b4697b54b62fp-3,
  0x1.07550eeb7a5bfp-3, 0x1.036ad7a6e7f04p-3, 0x1.ff0fca6cbea8bp-4, 0x1.f758566190412p-4,
  0x1.efaf3ae83c339p-4, 0x1.e8146048eb9c9p-4, 0x1.e087af561baf8p-4, 0x1.d909116ad9396p-4,
  0x1.d198706914dd5p-4, 0x1.ca35b6b80fd56p-4, 0x1.c2e0cf42e10adp-4, 0x1.bb99a5771268cp-4,
  0x1.b460254356546p-4, 0x1.ad343b1655464p-4, 0x1.a615d3dd938b6p-4, 0x1.9f04dd046f428p-4,
  0x1.9801447336b7p-4, 0x1.910af88e574bap-4, 0x1.8a21e835a533dp-4, 0x1.834602c3bc4bbp-4,
  0x1.7c77380d7a6f5p-4, 0x1.75b5786193c21p-4, 0x1.6f00b488416b8p-4, 0x1.6858ddc30b621p-4,
  0x1.61bde5ccadef8p-4, 0x1.5b2fbed91bb4p-4, 0x1.54ae5b959d037p-4, 0x1.4e39af290d929p-4,
  0x1.47d1ad343985cp-4, 0x1.417649d25b10fp-4, 0x1.3b277999b9f9fp-4, 0x1.34e5319c6e718p-4,
  0x1.2eaf676948dd1p-4, 0x1.2886110ce0571p-4, 0x1.22692512c9d8dp-4, 0x1.1c589a86fa342p-4,
  0x1.165468f755395p-4, 0x1.105c88756ca53p-4, 0x1.0a70f19871b3fp-4, 0x1.04919d7f5c81ap-4,
  0x1.fd7d0ba69967cp-5, 0x1.f1ef49944e838p-5, 0x1.e679ea52eb2e7p-5, 0x1.db1ce4931581p-5,
  0x1.cfd83031e7949p-5, 0x1.c4abc640721e8p-5, 0x1.b997a10bed984p-5, 0x1.ae9bbc26a8083p-5,
  0x1.a3b81471bf138p-5, 0x1.98eca827b7c4dp-5, 0x1.8e3976e80776ep-5, 0x1.839e81c3a396dp-5,
  0x1.791bcb4ab08ap-5, 0x1.6eb1579b6af53p-5, 0x1.645f2c726a043p-5, 0x1.5a25513c5d2cdp-5,
  0x1.5003cf296c5eep-5, 0x1.45fab14266b1bp-5, 0x1.3c0a047ff1901p-5, 0x1.3231d7e3f14b1p-5,
  0x1.28723c956c00fp-5, 0x1.1ecb45ff312d7p-5, 0x1.153d09f19b3a5p-5, 0x1.0bc7a0c7cd654p-5,
  0x1.026b2590dfafp-5, 0x1.f24f6c7af9895p-6, 0x1.dffae7a51746dp-6, 0x1.cdd9054331b0fp-6,
  0x1.bbea150fa5871p-6, 0x1.aa2e6e6924e9cp-6, 0x1.98a670f132a49p-6, 0x1.8752853ec9968p-6,
  0x1.76331da87fc96p-6, 0x1.6548b72a24077p-6, 0x1.5493da6ab025p-6, 0x1.44151ce87f0bdp-6,
  0x1.33cd225315d82p-6, 0x1.23bc9e1b93a3p-6, 0x1.13e4554725f5dp-6, 0x1.04452091e02eep-6,
  0x1.e9bfdde89c7cep-7, 0x1.cb6b9146e275ap-7, 0x1.ad8fa5542c92dp-7, 0x1.902ea688fa7bbp-7,
  0x1.734b6e6aa74f7p-7, 0x1.56e930be416ccp-7, 0x1.3b0b8c1516f63p-7, 0x1.1fb69edb37672p-7,
  0x1.04ef2295fd7fbp-7, 0x1.d5751fa745dcdp-8, 0x1.a23e9d497483bp-8, 0x1.7049f37ec3627p-8,
  0x1.3fa97cee32301p-8, 0x1.1073d69574045p-8, 0x1.c58b381cd4b11p-9, 0x1.6d888f3a1fefep-9,
  0x1.1946ba8e1a326p-9, 0x1.92bb5540c3e26p-10, 0x1.fb20af78dfcb7p-11, 0x1.dc31c329f0b48p-12};
static const uint32_t lb_fki[256] = {
  2006576117u, 0u, 1615171328u, 1830454400u, 1922015488u, 1972544640u, 2004505984u, 2026517248u,
  2042586880u, 2054828288u, 2064460800u, 2072236544u, 2078643840u, 2084013696u, 2088579456u, 2092508416u,
  2095924864u, 2098923392u, 2101575168u, 2103937536u, 2106055296u, 2107964544u, 2109694208u, 2111268480u,
  2112707584u, 2114028288u, 2115244032u, 2116367232u, 2117407744u, 2118374656u, 2119275136u, 2120115968u,
  2120902656u, 2121640576u, 2122333568u, 2122985984u, 2123601152u, 2124182144u, 2124731648u, 2125252096u,
  2125745664u, 2126214400u, 2126660224u, 2127084544u, 2127489024u, 2127874816u, 2128243456u, 2128595584u,
  2128932736u, 2129255424u, 2129564672u, 2129861376u, 2130146304u, 2130419584u, 2130682752u, 2130935552u,
  2131179136u, 2131413376u, 2131639424u, 2131857280u, 2132067456u, 2132270080u, 2132466048u, 2132655360u,
  2132838144u, 2133015040u, 2133186304u, 2133351808u, 2133511936u, 2133667328u, 2133817856u, 2133963520u,
  2134105216u, 2134242048u, 2134375040u, 2134504192u, 2134629376u, 2134750976u, 2134868992u, 2134983680u,
  2135095168u, 2135203584u, 2135308672u, 2135411200u, 2135510528u, 2135607424u, 2135701376u, 2135793024u,
  2135881984u, 2135968768u, 2136052992u, 2136134912u, 2136214912u, 2136292480u, 2136368256u, 2136441728u,
  2136513408u, 2136583296u, 2136651136u, 2136717184u, 2136781568u, 2136844160u, 2136905216u, 2136964608u,
  2137022080u, 2137078400u, 2137133184u, 2137186304u, 2137238144u, 2137288448u, 2137337344u, 2137384832u,
  2137431040u, 2137476096u, 2137519744u, 2137561984u, 2137603072u, 2137643136u, 2137681920u, 2137719552u,
  2137755776u, 2137791104u, 2137825280u, 2137858304u, 2137890432u, 2137921152u, 2137951232u, 2137980032u,
  2138007552u, 2138034304u, 2138060160u, 2138084864u, 2138108544u, 2138131456u, 2138153088u, 2138173952u,
  2138193792u, 2138212608u, 2138230656u, 2138247552u, 2138263680u, 2138278784u, 2138292864u, 2138306176u,
  2138318464u, 2138329856u, 2138340224u, 2138349824u, 2138358528u, 2138365952u, 2138372864u, 2138378496u,
  2138383360u, 2138387328u, 2138390144u, 2138392192u, 2138393216u, 2138393088u, 2138392320u, 2138390272u,
  2138387328u, 2138383488u, 2138378368u, 2138372480u, 2138365440u, 2138357376u, 2138348160u, 2138337792u,
  2138326400u, 2138313856u, 2138300160u, 2138285312u, 2138269184u, 2138251904u, 2138233344u, 2138213632u,
  2138192512u, 2138169984u, 2138146176u, 2138120960u, 2138094336u, 2138066176u, 2138036608u, 2138005376u,
  2137972480u, 2137937920u, 2137901824u, 2137863808u, 2137824128u, 2137782528u, 2137739008u, 2137693184u,
  2137645568u, 2137595776u, 2137543680u, 2137489152u, 2137432320u, 2137372672u, 2137310720u, 2137245696u,
  2137177984u, 2137107200u, 2137033344u, 2136956032u, 2136875264u, 2136791040u, 2136702720u, 2136610304u,
  2136513920u, 2136412928u, 2136307072u, 2136196096u, 2136079872u, 2135958144u, 2135830144u, 2135695872u,
  2135554688u, 2135406080u, 2135249536u, 2135084672u, 2134910976u, 2134727168u, 2134532992u, 2134327424u,
  2134109568u, 2133878016u, 2133631872u, 2133369728u, 2133089920u, 2132790784u, 2132470144u, 2132125696u,
  2131755008u, 2131354752u, 2130920960u, 2130449792u, 2129935872u, 2129373312u, 2128754432u, 2128070528u,
  2127310592u, 2126460800u, 2125503872u, 2124417664u, 2123173248u, 2121732224u, 2120042240u, 2118030208u,
  2115590528u, 2112564352u, 2108700160u, 2103575168u, 2096412928u, 2085605888u, 2067148800u, 2027082368u};
static const float lb_fwi[256] = {
  0x1.f493b6p-30f, 0x1.b8cd44p-34f, 0x1.2509dap-33f, 0x1.57cab8p-33f,
  0x1.801f18p-33f, 0x1.a23022p-33f, 0x1.c0044p-33f, 0x1.dac26ep-33f,
  0x1.f32404p-33f, 0x1.04d2e8p-32f, 0x1.0f501ep-32f, 0x1.192a36p-32f,
  0x1.2279f6p-32f, 0x1.2b52b4p-32f, 0x1.33c3cep-32f, 0x1.3bd9cp-32f,
  0x1.439edp-32f, 0x1.4b1b8ap-32f, 0x1.52572ep-32f, 0x1.5957e4p-32f,
  0x1.6022f8p-32f, 0x1.66bdp-32f, 0x1.6d2a02p-32f, 0x1.736d88p-32f,
  0x1.798aaep-32f, 0x1.7f8438p-32f, 0x1.855ca4p-32f, 0x1.8b162ap-32f,
  0x1.90b2ccp-32f, 0x1.96345ap-32f, 0x1.9b9c7cp-32f, 0x1.a0ecb2p-32f,
  0x1.a6265cp-32f, 0x1.ab4abcp-32f, 0x1.b05afep-32f, 0x1.b5583p-32f,
  0x1.ba4352p-32f, 0x1.bf1d4cp-32f, 0x1.c3e6f8p-32f, 0x1.c8a122p-32f,
  0x1.cd4c88p-32f, 0x1.d1e9dap-32f, 0x1.d679bcp-32f, 0x1.dafccap-32f,
  0x1.df7396p-32f, 0x1.e3dea8p-32f, 0x1.e83e8p-32f, 0x1.ec939ap-32f,
  0x1.f0de66p-32f, 0x1.f51f52p-32f, 0x1.f956c8p-32f, 0x1.fd8526p-32f,
  0x1.00d564p-31f, 0x1.02e406p-31f, 0x1.04eeap-31f, 0x1.06f55cp-31f,
  0x1.08f85ep-31f, 0x1.0af7cep-31f, 0x1.0cf3ccp-31f, 0x1.0eec7ap-31f,
  0x1.10e1f8p-31f, 0x1.12d466p-31f, 0x1.14c3ep-31f, 0x1.16b082p-31f,
  0x1.189a68p-31f, 0x1.1a81acp-31f, 0x1.1c6666p-31f, 0x1.1e48bp-31f,
  0x1.2028a2p-31f, 0x1.22065p-31f, 0x1.23e1dp-31f, 0x1.25bb3ap-31f,
  0x1.27929ep-31f, 0x1.296814p-31f, 0x1.2b3baep-31f, 0x1.2d0d7ep-31f,
  0x1.2edd96p-31f, 0x1.30ac08p-31f, 0x1.3278e6p-31f, 0x1.34444p-31f,
  0x1.360e26p-31f, 0x1.37d6a6p-31f, 0x1.399dd2p-31f, 0x1.3b63b6p-31f,
  0x1.3d2864p-31f, 0x1.3eebe8p-31f, 0x1.40ae52p-31f, 0x1.426faep-31f,
  0x1.44300ap-31f, 0x1.45ef72p-31f, 0x1.47adf4p-31f, 0x1.496b9ep-31f,
  0x1.4b287ap-31f, 0x1.4ce496p-31f, 0x1.4e9ffcp-31f, 0x1.505abap-31f,
  0x1.5214dap-31f, 0x1.53ce68p-31f, 0x1.55877p-31f, 0x1.573ffcp-31f,
  0x1.58f818p-31f, 0x1.5aafcep-31f, 0x1.5c6728p-31f, 0x1.5e1e32p-31f,
  0x1.5fd4f8p-31f, 0x1.618b82p-31f, 0x1.6341dap-31f, 0x1.64f80cp-31f,
  0x1.66ae2p-31f, 0x1.686422p-31f, 0x1.6a1a1cp-31f, 0x1.6bd018p-31f,
  0x1.6d862p-31f, 0x1.6f3c3cp-31f, 0x1.70f278p-31f, 0x1.72a8dep-31f,
  0x1.745f78p-31f, 0x1.76164ep-31f, 0x1.77cd6ap-31f, 0x1.7984d6p-31f,
  0x1.7b3c9ep-31f, 0x1.7cf4cap-31f, 0x1.7ead64p-31f, 0x1.806676p-31f,
  0x1.822008p-31f, 0x1.83da28p-31f, 0x1.8594dcp-31f, 0x1.87503p-31f,
  0x1.890c3p-31f, 0x1.8ac8e4p-31f, 0x1.8c8656p-31f, 0x1.8e449p-31f,
  0x1.90039ep-31f, 0x1.91c388p-31f, 0x1.93845cp-31f, 0x1.954622p-31f,
  0x1.9708e6p-31f, 0x1.98ccb4p-31f, 0x1.9a9194p-31f, 0x1.9c5794p-31f,
  0x1.9e1ebep-31f, 0x1.9fe71ep-31f, 0x1.a1b0cp-31f, 0x1.a37baep-31f,
  0x1.a547f6p-31f, 0x1.a715a4p-31f, 0x1.a8e4c4p-31f, 0x1.aab562p-31f,
  0x1.ac878ap-31f, 0x1.ae5b4cp-31f, 0x1.b030b2p-31f, 0x1.b207ccp-31f,
  0x1.b3e0a8p-31f, 0x1.b5bb52p-31f, 0x1.b797dap-31f, 0x1.b9764ep-31f,
  0x1.bb56bcp-31f, 0x1.bd3936p-31f, 0x1.bf1dc8p-31f, 0x1.c10486p-31f,
  0x1.c2ed7ep-31f, 0x1.c4d8cp-31f, 0x1.c6c66p-31f, 0x1.c8b66ep-31f,
  0x1.caa8fcp-31f, 0x1.cc9e1cp-31f, 0x1.ce95e2p-31f, 0x1.d09062p-31f,
  0x1.d28dbp-31f, 0x1.d48dep-31f, 0x1.d69108p-31f, 0x1.d8973ep-31f,
  0x1.daa098p-31f, 0x1.dcad2ep-31f, 0x1.debd18p-31f, 0x1.e0d06ep-31f,
  0x1.e2e74ap-31f, 0x1.e501c8p-31f, 0x1.e72002p-31f, 0x1.e94214p-31f,
  0x1.eb681cp-31f, 0x1.ed9238p-31f, 0x1.efc086p-31f, 0x1.f1f328p-31f,
  0x1.f42a4p-31f, 0x1.f665f2p-31f, 0x1.f8a66p-31f, 0x1.faebb2p-31f,
  0x1.fd360ep-31f, 0x1.ff859cp-31f, 0x1.00ed44p-30f, 0x1.021a8p-30f,
  0x1.034a98p-30f, 0x1.047da4p-30f, 0x1.05b3bep-30f, 0x1.06edp-30f,
  0x1.082986p-30f, 0x1.09696ep-30f, 0x1.0aacd4p-30f, 0x1.0bf3dap-30f,
  0x1.0d3eap-30f, 0x1.0e8d4ap-30f, 0x1.0fdffcp-30f, 0x1.1136dep-30f,
  0x1.129218p-30f, 0x1.13f1d4p-30f, 0x1.155642p-30f, 0x1.16bf92p-30f,
  0x1.182df6p-30f, 0x1.19a1a4p-30f, 0x1.1b1ad6p-30f, 0x1.1c99cap-30f,
  0x1.1e1ecp-30f, 0x1.1fa9fcp-30f, 0x1.213bcap-30f, 0x1.22d478p-30f,
  0x1.24745ap-30f, 0x1.261bccp-30f, 0x1.27cb3p-30f, 0x1.2982eep-30f,
  0x1.2b4376p-30f, 0x1.2d0d44p-30f, 0x1.2ee0dcp-30f, 0x1.30becep-30f,
  0x1.32a7b6p-30f, 0x1.349c4p-30f, 0x1.369d28p-30f, 0x1.38ab3ap-30f,
  0x1.3ac758p-30f, 0x1.3cf27cp-30f, 0x1.3f2dbcp-30f, 0x1.417a4cp-30f,
  0x1.43d984p-30f, 0x1.464ce6p-30f, 0x1.48d62ap-30f, 0x1.4b773cp-30f,
  0x1.4e3254p-30f, 0x1.5109f8p-30f, 0x1.540118p-30f, 0x1.571b1ep-30f,
  0x1.5a5c0cp-30f, 0x1.5dc8a6p-30f, 0x1.6166ap-30f, 0x1.653ceap-30f,
  0x1.69540ep-30f, 0x1.6db6bap-30f, 0x1.72729p-30f, 0x1.779956p-30f,
  0x1.7d42ep-30f, 0x1.83903p-30f, 0x1.8ab0fcp-30f, 0x1.92ee0ap-30f,
  0x1.9cbeep-30f, 0x1.a8fdc8p-30f, 0x1.b981f4p-30f, 0x1.d3bb48p-30f};
static const float lb_ffi[256] = {
  0x1p+0f, 0x1.f446dcp-1f, 0x1.eb756cp-1f, 0x1.e3f14p-1f,
  0x1.dd371ap-1f, 0x1.d7093ep-1f, 0x1.d144b4p-1f, 0x1.cbd356p-1f,
  0x1.c6a608p-1f, 0x1.c1b1e8p-1f, 0x1.bceecep-1f, 0x1.b8566cp-1f,
  0x1.b3e3cp-1f, 0x1.af92bcp-1f, 0x1.ab6006p-1f, 0x1.a748d4p-1f,
  0x1.a34ac6p-1f, 0x1.9f63d4p-1f, 0x1.9b923ep-1f, 0x1.97d47ap-1f,
  0x1.94293p-1f, 0x1.908f3p-1f, 0x1.8d056ap-1f, 0x1.898aeap-1f,
  0x1.861ed4p-1f, 0x1.82c064p-1f, 0x1.7f6ee8p-1f, 0x1.7c29bap-1f,
  0x1.78f046p-1f, 0x1.75c202p-1f, 0x1.729e7p-1f, 0x1.6f851cp-1f,
  0x1.6c759ap-1f, 0x1.696f86p-1f, 0x1.667282p-1f, 0x1.637e38p-1f,
  0x1.609258p-1f, 0x1.5dae94p-1f, 0x1.5ad2a8p-1f, 0x1.57fe5p-1f,
  0x1.55314ep-1f, 0x1.526b64p-1f, 0x1.4fac5cp-1f, 0x1.4cf402p-1f,
  0x1.4a4224p-1f, 0x1.479692p-1f, 0x1.44f12p-1f, 0x1.4251a4p-1f,
  0x1.3fb7f4p-1f, 0x1.3d23ecp-1f, 0x1.3a9566p-1f, 0x1.380c3ep-1f,
  0x1.358854p-1f, 0x1.330988p-1f, 0x1.308fbcp-1f, 0x1.2e1ad2p-1f,
  0x1.2baaaep-1f, 0x1.293f36p-1f, 0x1.26d85p-1f, 0x1.2475e2p-1f,
  0x1.2217d8p-1f, 0x1.1fbe18p-1f, 0x1.1d688cp-1f, 0x1.1b1722p-1f,
  0x1.18c9c2p-1f, 0x1.16805cp-1f, 0x1.143adcp-1f, 0x1.11f93p-1f,
  0x1.0fbb44p-1f, 0x1.0d810ap-1f, 0x1.0b4a72p-1f, 0x1.09176ap-1f,
  0x1.06e7e6p-1f, 0x1.04bbd4p-1f, 0x1.029328p-1f, 0x1.006dd2p-1f,
  0x1.fc978cp-2f, 0x1.f859fp-2f, 0x1.f422bp-2f, 0x1.eff1b8p-2f,
  0x1.ebc6fp-2f, 0x1.e7a244p-2f, 0x1.e3839ap-2f, 0x1.df6ae2p-2f,
  0x1.db58p-2f, 0x1.d74ae4p-2f, 0x1.d34376p-2f, 0x1.cf41a6p-2f,
  0x1.cb4562p-2f, 0x1.c74e98p-2f, 0x1.c35d34p-2f, 0x1.bf7124p-2f,
  0x1.bb8a5ap-2f, 0x1.b7a8c2p-2f, 0x1.b3cc52p-2f, 0x1.aff4f4p-2f,
  0x1.ac229ep-2f, 0x1.a8554p-2f, 0x1.a48ccap-2f, 0x1.a0c92ep-2f,
  0x1.9d0a6p-2f, 0x1.995052p-2f, 0x1.959af8p-2f, 0x1.91ea46p-2f,
  0x1.8e3e2ap-2f, 0x1.8a969cp-2f, 0x1.86f394p-2f, 0x1.835502p-2f,
  0x1.7fbadcp-2f, 0x1.7c2518p-2f, 0x1.7893a8p-2f, 0x1.750684p-2f,
  0x1.717dap-2f, 0x1.6df8f6p-2f, 0x1.6a787ap-2f, 0x1.66fc2p-2f,
  0x1.6383ep-2f, 0x1.600fb2p-2f, 0x1.5c9f9p-2f, 0x1.59336ep-2f,
  0x1.55cb42p-2f, 0x1.526706p-2f, 0x1.4f06b2p-2f, 0x1.4baa3ep-2f,
  0x1.4851a4p-2f, 0x1.44fcd8p-2f, 0x1.41abd8p-2f, 0x1.3e5e9ap-2f,
  0x1.3b1514p-2f, 0x1.37cf4p-2f, 0x1.348d1cp-2f, 0x1.314e9ep-2f,
  0x1.2e13cp-2f, 0x1.2adc7ep-2f, 0x1.27a8cep-2f, 0x1.2478acp-2f,
  0x1.214c12p-2f, 0x1.1e22f8p-2f, 0x1.1afd5cp-2f, 0x1.17db38p-2f,
  0x1.14bc84p-2f, 0x1.11a13cp-2f, 0x1.0e895cp-2f, 0x1.0b74ep-2f,
  0x1.0863cp-2f, 0x1.0555f8p-2f, 0x1.024b84p-2f, 0x1.fe88bep-3f,
  0x1.f88112p-3f, 0x1.f27feep-3f, 0x1.ec8554p-3f, 0x1.e69134p-3f,
  0x1.e0a388p-3f, 0x1.dabc4cp-3f, 0x1.d4db74p-3f, 0x1.cf00fcp-3f,
  0x1.c92cdep-3f, 0x1.c35f0ep-3f, 0x1.bd978cp-3f, 0x1.b7d64ap-3f,
  0x1.b21b46p-3f, 0x1.ac667ep-3f, 0x1.a6b7e2p-3f, 0x1.a10f74p-3f,
  0x1.9b6d2cp-3f, 0x1.95d108p-3f, 0x1.903afep-3f, 0x1.8aab0cp-3f,
  0x1.85212cp-3f, 0x1.7f9d5ap-3f, 0x1.7a1f92p-3f, 0x1.74a7cep-3f,
  0x1.6f360cp-3f, 0x1.69ca48p-3f, 0x1.64647ep-3f, 0x1.5f04acp-3f,
  0x1.59aacep-3f, 0x1.5456dep-3f, 0x1.4f08dep-3f, 0x1.49c0c8p-3f,
  0x1.447e9cp-3f, 0x1.3f4258p-3f, 0x1.3a0bfap-3f, 0x1.34db82p-3f,
  0x1.2fb0eap-3f, 0x1.2a8c32p-3f, 0x1.256d5ap-3f, 0x1.205462p-3f,
  0x1.1b4148p-3f, 0x1.16340ep-3f, 0x1.112cb4p-3f, 0x1.0c2b34p-3f,
  0x1.072f96p-3f, 0x1.0239d8p-3f, 0x1.fa93f8p-4f, 0x1.f0c004p-4f,
  0x1.e6f7d6p-4f, 0x1.dd3b6ap-4f, 0x1.d38ad6p-4f, 0x1.c9e60cp-4f,
  0x1.c04d1ep-4f, 0x1.b6c00cp-4f, 0x1.ad3ee4p-4f, 0x1.a3c9a4p-4f,
  0x1.9a605ap-4f, 0x1.910318p-4f, 0x1.87b1dap-4f, 0x1.7e6cacp-4f,
  0x1.75339ep-4f, 0x1.6c06cp-4f, 0x1.62e61cp-4f, 0x1.59d1bap-4f,
  0x1.50c9aep-4f, 0x1.47ce16p-4f, 0x1.3edef2p-4f, 0x1.35fc5cp-4f,
  0x1.2d266ep-4f, 0x1.245d36p-4f, 0x1.1ba0cap-4f, 0x1.12f148p-4f,
  0x1.0a4ecep-4f, 0x1.01b976p-4f, 0x1.f262bap-5f, 0x1.e16d4cp-5f,
  0x1.d092fp-5f, 0x1.bfd3e4p-5f, 0x1.af3076p-5f, 0x1.9ea908p-5f,
  0x1.8e3dfcp-5f, 0x1.7defb2p-5f, 0x1.6dbe92p-5f, 0x1.5dab14p-5f,
  0x1.4db5cp-5f, 0x1.3ddf22p-5f, 0x1.2e27bep-5f, 0x1.1e904ep-5f,
  0x1.0f1972p-5f, 0x1.ff88p-6f, 0x1.e12192p-6f, 0x1.c30178p-6f,
  0x1.a529d8p-6f, 0x1.879cfcp-6f, 0x1.6a5d98p-6f, 0x1.4d6e9ep-6f,
  0x1.30d37ap-6f, 0x1.14902cp-6f, 0x1.f1529ap-7f, 0x1.ba48ccp-7f,
  0x1.84103ap-7f, 0x1.4eb966p-7f, 0x1.1a5922p-7f, 0x1.ce1608p-8f,
  0x1.69ea8ep-8f, 0x1.08a1eep-8f, 0x1.55f9fp-9f, 0x1.4a605cp-10f};
static const uint32_t lb_fke[256] = {
  3801129888u, 0u, 2615955968u, 3279435520u, 3571319552u, 3733547264u, 3836282368u, 3906995456u,
  3958566912u, 3997807360u, 4028651264u, 4053525504u, 4074003968u, 4091155968u, 4105728256u, 4118262272u,
  4129155584u, 4138711808u, 4147161344u, 4154685440u, 4161428992u, 4167506432u, 4173012224u, 4178022656u,
  4182601984u, 4186803456u, 4190672128u, 4194244608u, 4197554944u, 4200630016u, 4203494144u, 4206168576u,
  4208670720u, 4211016960u, 4213221888u, 4215296000u, 4217252096u, 4219099392u, 4220847104u, 4222502144u,
  4224071680u, 4225562880u, 4226980352u, 4228329984u, 4229616384u, 4230843136u, 4232014848u, 4233135104u,
  4234206720u, 4235233024u, 4236216576u, 4237159680u, 4238065152u, 4238934528u, 4239770624u, 4240574464u,
  4241348352u, 4242093568u, 4242811648u, 4243504128u, 4244171776u, 4244816128u, 4245438464u, 4246039552u,
  4246620160u, 4247182080u, 4247725568u, 4248251136u, 4248760064u, 4249252864u, 4249730304u, 4250192896u,
  4250641152u, 4251076096u, 4251497472u, 4251906560u, 4252303360u, 4252688640u, 4253062912u, 4253426176u,
  4253778944u, 4254121216u, 4254454272u, 4254777856u, 4255091968u, 4255397376u, 4255694592u, 4255983872u,
  4256264192u, 4256537856u, 4256803584u, 4257061888u, 4257313280u, 4257557248u, 4257795328u, 4258026752u,
  4258251520u, 4258470400u, 4258683136u, 4258890240u, 4259091968u, 4259287296u, 4259478016u, 4259663104u,
  4259843328u, 4260017920u, 4260188416u, 4260353536u, 4260514304u, 4260669952u, 4260821504u, 4260968192u,
  4261111040u, 4261249280u, 4261383680u, 4261513984u, 4261639680u, 4261762048u, 4261880064u, 4261994496u,
  4262104832u, 4262211584u, 4262315008u, 4262414592u, 4262510592u, 4262602752u, 4262691840u, 4262777088u,
  4262859264u, 4262937856u, 4263013120u, 4263085056u, 4263153920u, 4263219200u, 4263281408u, 4263340032u,
  4263396096u, 4263448320u, 4263497728u, 4263543552u, 4263586816u, 4263626496u, 4263663360u, 4263696640u,
  4263727104u, 4263754496u, 4263778304u, 4263799296u, 4263817216u, 4263831808u, 4263843072u, 4263851008u,
  4263856128u, 4263857920u, 4263856128u, 4263851520u, 4263843584u, 4263831808u, 4263816960u, 4263798784u,
  4263776768u, 4263751424u, 4263722752u, 4263690240u, 4263654144u, 4263614464u, 4263571200u, 4263523840u,
  4263472640u, 4263417600u, 4263358208u, 4263294720u, 4263227392u, 4263155712u, 4263079680u, 4262998784u,
  4262913792u, 4262823936u, 4262728960u, 4262629120u, 4262524416u, 4262414080u, 4262298624u, 4262177792u,
  4262051072u, 4261918464u, 4261779968u, 4261635328u, 4261484032u, 4261325568u, 4261160704u, 4260988416u,
  4260808704u, 4260621056u, 4260425984u, 4260221696u, 4260009472u, 4259787520u, 4259556352u, 4259315200u,
  4259063808u, 4258801408u, 4258527488u, 4258241792u, 4257944064u, 4257632512u, 4257307648u, 4256967936u,
  4256612864u, 4256241408u, 4255853056u, 4255446528u, 4255020544u, 4254574080u, 4254106112u, 4253614592u,
  4253098240u, 4252555776u, 4251984640u, 4251383296u, 4250748672u, 4250079232u, 4249371392u, 4248622592u,
  4247828992u, 4246986496u, 4246091008u, 4245137408u, 4244120064u, 4243032320u, 4241867264u, 4240616192u,
  4239269376u, 4237815040u, 4236240384u, 4234530048u, 4232665088u, 4230623232u, 4228378112u, 4225897216u,
  4223141120u, 4220059648u, 4216590592u, 4212654080u, 4208145408u, 4202926592u, 4196809472u, 4189531392u,
  4180713728u, 4169789440u, 4155865088u, 4137444608u, 4111806976u, 4073393664u, 4008685824u, 3873074944u};
static const float lb_fwe[256] = {
  0x1.164ec6p-29f, 0x1.058e44p-36f, 0x1.ad6e68p-36f, 0x1.1934b6p-35f,
  0x1.522f9cp-35f, 0x1.850a22p-35f, 0x1.b38e1ap-35f, 0x1.dece78p-35f,
  0x1.03bf72p-34f, 0x1.170e1ap-34f, 0x1.29808ep-34f, 0x1.3b38fp-34f,
  0x1.4c51bap-34f, 0x1.5cdfe4p-34f, 0x1.6cf468p-34f, 0x1.7c9d34p-34f,
  0x1.8be5ecp-34f, 0x1.9ad85ap-34f, 0x1.a97cdep-34f, 0x1.b7dabp-34f,
  0x1.c5f80ep-34f, 0x1.d3da76p-34f, 0x1.e186b8p-34f, 0x1.ef011ep-34f,
  0x1.fc4d78p-34f, 0x1.04b798p-33f, 0x1.0b34acp-33f, 0x1.119f6p-33f,
  0x1.17f8f6p-33f, 0x1.1e4296p-33f, 0x1.247d4ep-33f, 0x1.2aaa14p-33f,
  0x1.30c9dp-33f, 0x1.36dd54p-33f, 0x1.3ce56p-33f, 0x1.42e2bp-33f,
  0x1.48d5eap-33f, 0x1.4ebfacp-33f, 0x1.54a088p-33f, 0x1.5a790ap-33f,
  0x1.6049b4p-33f, 0x1.6612fep-33f, 0x1.6bd55ep-33f, 0x1.71914p-33f,
  0x1.77470ap-33f, 0x1.7cf72p-33f, 0x1.82a1dep-33f, 0x1.88479cp-33f,
  0x1.8de8aep-33f, 0x1.938564p-33f, 0x1.991e0cp-33f, 0x1.9eb2fp-33f,
  0x1.a44454p-33f, 0x1.a9d27ep-33f, 0x1.af5daep-33f, 0x1.b4e622p-33f,
  0x1.ba6c16p-33f, 0x1.bfefc4p-33f, 0x1.c57164p-33f, 0x1.caf12cp-33f,
  0x1.d06f52p-33f, 0x1.d5ec08p-33f, 0x1.db677ep-33f, 0x1.e0e1e6p-33f,
  0x1.e65b7p-33f, 0x1.ebd446p-33f, 0x1.f14c94p-33f, 0x1.f6c488p-33f,
  0x1.fc3c4cp-33f, 0x1.00da04p-32f, 0x1.0395f2p-32f, 0x1.065204p-32f,
  0x1.090e4ep-32f, 0x1.0bcae2p-32f, 0x1.0e87d4p-32f, 0x1.114536p-32f,
  0x1.14031ap-32f, 0x1.16c192p-32f, 0x1.1980aep-32f, 0x1.1c408p-32f,
  0x1.1f011ap-32f, 0x1.21c28ep-32f, 0x1.2484ecp-32f, 0x1.274844p-32f,
  0x1.2a0ca8p-32f, 0x1.2cd228p-32f, 0x1.2f98d4p-32f, 0x1.3260bap-32f,
  0x1.3529eep-32f, 0x1.37f47cp-32f, 0x1.3ac076p-32f, 0x1.3d8decp-32f,
  0x1.405ceep-32f, 0x1.432d8ep-32f, 0x1.45ffd8p-32f, 0x1.48d3dep-32f,
  0x1.4ba9bp-32f, 0x1.4e815ep-32f, 0x1.515af8p-32f, 0x1.54368cp-32f,
  0x1.57142ap-32f, 0x1.59f3e6p-32f, 0x1.5cd5ccp-32f, 0x1.5fb9eep-32f,
  0x1.62a05cp-32f, 0x1.658928p-32f, 0x1.68746p-32f, 0x1.6b6216p-32f,
  0x1.6e525ap-32f, 0x1.71453ep-32f, 0x1.743ad2p-32f, 0x1.77332ap-32f,
  0x1.7a2e54p-32f, 0x1.7d2c64p-32f, 0x1.802d6ap-32f, 0x1.833178p-32f,
  0x1.8638a2p-32f, 0x1.8942f8p-32f, 0x1.8c509p-32f, 0x1.8f617ap-32f,
  0x1.9275ccp-32f, 0x1.958d98p-32f, 0x1.98a8fp-32f, 0x1.9bc7eap-32f,
  0x1.9eea9ap-32f, 0x1.a21116p-32f, 0x1.a53b7p-32f, 0x1.a869cp-32f,
  0x1.ab9c1ap-32f, 0x1.aed296p-32f, 0x1.b20d4ap-32f, 0x1.b54c4cp-32f,
  0x1.b88fb4p-32f, 0x1.bbd79ap-32f, 0x1.bf2416p-32f, 0x1.c27542p-32f,
  0x1.c5cb34p-32f, 0x1.c9260ap-32f, 0x1.cc85dcp-32f, 0x1.cfeac6p-32f,
  0x1.d354e2p-32f, 0x1.d6c44ep-32f, 0x1.da3924p-32f, 0x1.ddb384p-32f,
  0x1.e1338ap-32f, 0x1.e4b956p-32f, 0x1.e84508p-32f, 0x1.ebd6cp-32f,
  0x1.ef6e9ep-32f, 0x1.f30cc4p-32f, 0x1.f6b156p-32f, 0x1.fa5c78p-32f,
  0x1.fe0e4ep-32f, 0x1.00e37ep-31f, 0x1.02c356p-31f, 0x1.04a6cp-31f,
  0x1.068dd2p-31f, 0x1.0878a2p-31f, 0x1.0a6744p-31f, 0x1.0c59cep-31f,
  0x1.0e5058p-31f, 0x1.104afap-31f, 0x1.1249cap-31f, 0x1.144ce2p-31f,
  0x1.16545cp-31f, 0x1.186052p-31f, 0x1.1a70dep-31f, 0x1.1c861ep-31f,
  0x1.1ea02ep-31f, 0x1.20bf2cp-31f, 0x1.22e338p-31f, 0x1.250c72p-31f,
  0x1.273afap-31f, 0x1.296ef2p-31f, 0x1.2ba87ep-31f, 0x1.2de7c4p-31f,
  0x1.302ce8p-31f, 0x1.327812p-31f, 0x1.34c96cp-31f, 0x1.37212p-31f,
  0x1.397f5ap-31f, 0x1.3be448p-31f, 0x1.3e501ap-31f, 0x1.40c3p-31f,
  0x1.433d2ep-31f, 0x1.45bedap-31f, 0x1.48483cp-31f, 0x1.4ad98cp-31f,
  0x1.4d7308p-31f, 0x1.5014f2p-31f, 0x1.52bf88p-31f, 0x1.557312p-31f,
  0x1.582fd6p-31f, 0x1.5af622p-31f, 0x1.5dc642p-31f, 0x1.60a08cp-31f,
  0x1.638554p-31f, 0x1.6674f8p-31f, 0x1.696fd6p-31f, 0x1.6c7654p-31f,
  0x1.6f88dcp-31f, 0x1.72a7dep-31f, 0x1.75d3dp-31f, 0x1.790d2ep-31f,
  0x1.7c547ap-31f, 0x1.7faa42p-31f, 0x1.830f16p-31f, 0x1.868394p-31f,
  0x1.8a086p-31f, 0x1.8d9e2cp-31f, 0x1.9145b2p-31f, 0x1.94ffb8p-31f,
  0x1.98cd14p-31f, 0x1.9caeaap-31f, 0x1.a0a56ap-31f, 0x1.a4b25ap-31f,
  0x1.a8d692p-31f, 0x1.ad133ep-31f, 0x1.b169a2p-31f, 0x1.b5db1ap-31f,
  0x1.ba6922p-31f, 0x1.bf1552p-31f, 0x1.c3e168p-31f, 0x1.c8cf48p-31f,
  0x1.cde102p-31f, 0x1.d318dap-31f, 0x1.d8794ap-31f, 0x1.de050ep-31f,
  0x1.e3bf2ap-31f, 0x1.e9aaf6p-31f, 0x1.efcc2ap-31f, 0x1.f626ecp-31f,
  0x1.fcbfe6p-31f, 0x1.01ce2cp-30f, 0x1.05611ap-30f, 0x1.091c1ep-30f,
  0x1.0d0318p-30f, 0x1.111a8p-30f, 0x1.156786p-30f, 0x1.19f03cp-30f,
  0x1.1ebbcap-30f, 0x1.23d2bcp-30f, 0x1.293f5cp-30f, 0x1.2f0e3ap-30f,
  0x1.354ee4p-30f, 0x1.3c14eep-30f, 0x1.437978p-30f, 0x1.4b9d7ep-30f,
  0x1.54ad86p-30f, 0x1.5ee7bp-30f, 0x1.6aa678p-30f, 0x1.78750ep-30f,
  0x1.8939fep-30f, 0x1.9e9dcp-30f, 0x1.bc39e4p-30f, 0x1.ec9d92p-30f};
static const float lb_ffe[256] = {
  0x1p+0f, 0x1.e053dap-1f, 0x1.cd0a06p-1f, 0x1.be4fbcp-1f,
  0x1.b210bp-1f, 0x1.a76b72p-1f, 0x1.9de93ep-1f, 0x1.9542eep-1f,
  0x1.8d4a0cp-1f, 0x1.85de6p-1f, 0x1.7ee87ep-1f, 0x1.7856c6p-1f,
  0x1.721b94p-1f, 0x1.6c2c14p-1f, 0x1.667f88p-1f, 0x1.610ebep-1f,
  0x1.5bd3bap-1f, 0x1.56c96cp-1f, 0x1.51eb86p-1f, 0x1.4d3652p-1f,
  0x1.48a696p-1f, 0x1.443982p-1f, 0x1.3fec9ap-1f, 0x1.3bbdacp-1f,
  0x1.37aac2p-1f, 0x1.33b21cp-1f, 0x1.2fd226p-1f, 0x1.2c0974p-1f,
  0x1.2856bap-1f, 0x1.24b8ccp-1f, 0x1.212e96p-1f, 0x1.1db71cp-1f,
  0x1.1a5178p-1f, 0x1.16fcd2p-1f, 0x1.13b868p-1f, 0x1.108382p-1f,
  0x1.0d5d76p-1f, 0x1.0a45a6p-1f, 0x1.073b8p-1f, 0x1.043e7cp-1f,
  0x1.014e18p-1f, 0x1.fcd3b8p-2f, 0x1.f722b2p-2f, 0x1.f18846p-2f,
  0x1.ec03aep-2f, 0x1.e6942ep-2f, 0x1.e13912p-2f, 0x1.dbf1b2p-2f,
  0x1.d6bd72p-2f, 0x1.d19bbap-2f, 0x1.cc8bfap-2f, 0x1.c78daap-2f,
  0x1.c2a04ap-2f, 0x1.bdc35ep-2f, 0x1.b8f672p-2f, 0x1.b43916p-2f,
  0x1.af8aep-2f, 0x1.aaeb6ap-2f, 0x1.a65a54p-2f, 0x1.a1d74p-2f,
  0x1.9d61d6p-2f, 0x1.98f9bep-2f, 0x1.949eaap-2f, 0x1.90504ap-2f,
  0x1.8c0e52p-2f, 0x1.87d87ap-2f, 0x1.83ae7ep-2f, 0x1.7f901ap-2f,
  0x1.7b7d0ep-2f, 0x1.77751cp-2f, 0x1.737808p-2f, 0x1.6f859ap-2f,
  0x1.6b9d98p-2f, 0x1.67bfdp-2f, 0x1.63ec0cp-2f, 0x1.602218p-2f,
  0x1.5c61c8p-2f, 0x1.58aaecp-2f, 0x1.54fd58p-2f, 0x1.5158ep-2f,
  0x1.4dbd5ap-2f, 0x1.4a2a9cp-2f, 0x1.46a07ep-2f, 0x1.431edap-2f,
  0x1.3fa58cp-2f, 0x1.3c346ep-2f, 0x1.38cb5ep-2f, 0x1.356a3cp-2f,
  0x1.3210e6p-2f, 0x1.2ebf3cp-2f, 0x1.2b752p-2f, 0x1.283272p-2f,
  0x1.24f716p-2f, 0x1.21c2eep-2f, 0x1.1e95dep-2f, 0x1.1b6fcep-2f,
  0x1.1850a2p-2f, 0x1.15383ep-2f, 0x1.12268cp-2f, 0x1.0f1b74p-2f,
  0x1.0c16ep-2f, 0x1.0918b6p-2f, 0x1.0620ep-2f, 0x1.032f4ap-2f,
  0x1.0043dcp-2f, 0x1.fabd08p-3f, 0x1.f4fe5ap-3f, 0x1.ef4b86p-3f,
  0x1.e9a466p-3f, 0x1.e408d4p-3f, 0x1.de78aep-3f, 0x1.d8f3cap-3f,
  0x1.d37a0cp-3f, 0x1.ce0b4cp-3f, 0x1.c8a76ep-3f, 0x1.c34e5p-3f,
  0x1.bdffdp-3f, 0x1.b8bbd4p-3f, 0x1.b38238p-3f, 0x1.ae52e2p-3f,
  0x1.a92db2p-3f, 0x1.a4128cp-3f, 0x1.9f0158p-3f, 0x1.99f9fap-3f,
  0x1.94fc56p-3f, 0x1.900852p-3f, 0x1.8b1dd6p-3f, 0x1.863cc8p-3f,
  0x1.816512p-3f, 0x1.7c969ap-3f, 0x1.77d14ap-3f, 0x1.73150ap-3f,
  0x1.6e61c4p-3f, 0x1.69b764p-3f, 0x1.6515d4p-3f, 0x1.607cfep-3f,
  0x1.5becdp-3f, 0x1.576534p-3f, 0x1.52e616p-3f, 0x1.4e6f64p-3f,
  0x1.4a010cp-3f, 0x1.459afap-3f, 0x1.413d1ep-3f, 0x1.3ce766p-3f,
  0x1.3899cp-3f, 0x1.34541cp-3f, 0x1.30166ap-3f, 0x1.2be098p-3f,
  0x1.27b296p-3f, 0x1.238c58p-3f, 0x1.1f6dccp-3f, 0x1.1b56e4p-3f,
  0x1.17479p-3f, 0x1.133fc4p-3f, 0x1.0f3f7p-3f, 0x1.0b468ap-3f,
  0x1.075504p-3f, 0x1.036acep-3f, 0x1.ff0fb8p-4f, 0x1.f75848p-4f,
  0x1.efaf3p-4f, 0x1.e81452p-4f, 0x1.e087a2p-4f, 0x1.d90906p-4f,
  0x1.d19864p-4f, 0x1.ca35a8p-4f, 0x1.c2e0c2p-4f, 0x1.bb999ap-4f,
  0x1.b4601ap-4f, 0x1.ad3432p-4f, 0x1.a615cap-4f, 0x1.9f04d2p-4f,
  0x1.980138p-4f, 0x1.910aeep-4f, 0x1.8a21ep-4f, 0x1.8345fap-4f,
  0x1.7c773p-4f, 0x1.75b574p-4f, 0x1.6f00b2p-4f, 0x1.6858dcp-4f,
  0x1.61bde6p-4f, 0x1.5b2fbep-4f, 0x1.54ae58p-4f, 0x1.4e39acp-4f,
  0x1.47d1aap-4f, 0x1.417646p-4f, 0x1.3b2774p-4f, 0x1.34e52ep-4f,
  0x1.2eaf66p-4f, 0x1.28860ep-4f, 0x1.226924p-4f, 0x1.1c5898p-4f,
  0x1.165466p-4f, 0x1.105c84p-4f, 0x1.0a70eep-4f, 0x1.049198p-4f,
  0x1.fd7d04p-5f, 0x1.f1ef42p-5f, 0x1.e679e6p-5f, 0x1.db1cep-5f,
  0x1.cfd82ep-5f, 0x1.c4abc2p-5f, 0x1.b9979ap-5f, 0x1.ae9bb4p-5f,
  0x1.a3b80ep-5f, 0x1.98ec9ep-5f, 0x1.8e396cp-5f, 0x1.839e76p-5f,
  0x1.791bc2p-5f, 0x1.6eb14cp-5f, 0x1.645f2p-5f, 0x1.5a2544p-5f,
  0x1.5003c2p-5f, 0x1.45faa2p-5f, 0x1.3c09f6p-5f, 0x1.3231cap-5f,
  0x1.28723p-5f, 0x1.1ecb38p-5f, 0x1.153cfcp-5f, 0x1.0bc796p-5f,
  0x1.026b1cp-5f, 0x1.f24f5cp-6f, 0x1.dffadap-6f, 0x1.cdd8f8p-6f,
  0x1.bbea0ap-6f, 0x1.aa2e64p-6f, 0x1.98a668p-6f, 0x1.87527cp-6f,
  0x1.763314p-6f, 0x1.6548aep-6f, 0x1.5493dp-6f, 0x1.441516p-6f,
  0x1.33cd1ep-6f, 0x1.23bc9ap-6f, 0x1.13e45p-6f, 0x1.04451cp-6f,
  0x1.e9bfdap-7f, 0x1.cb6b92p-7f, 0x1.ad8fa8p-7f, 0x1.902ea6p-7f,
  0x1.734b6ep-7f, 0x1.56e92ep-7f, 0x1.3b0b86p-7f, 0x1.1fb698p-7f,
  0x1.04ef1cp-7f, 0x1.d57514p-8f, 0x1.a23e94p-8f, 0x1.7049ecp-8f,
  0x1.3fa972p-8f, 0x1.1073cep-8f, 0x1.c58b3p-9f, 0x1.6d888cp-9f,
  0x1.1946bcp-9f, 0x1.92bb5ap-10f, 0x1.fb20b8p-11f, 0x1.dc31c8p-12f};
static double lb_mt_normal(void) {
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
    /* Octave: char/struct/cell prototypes are errors, even a class-name
     * string (zeros(2,2,"like","double")) */
    if (!oc_hasdata_cls(c) || c == OC_CHAR) oc_error("invalid data type specified");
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

/* isna: true where the value carries Octave's NA bit pattern (NaN with payload 1954 in the R style) */
OCB(isna) {
  OV *x, *r;
  oc_idx i, n;
  OC_BI_PROLOGUE;
  oc_nargchk("isna", nin, 1, 1);
  x = in[0];
  n = oc_numel(x);
  if (x->dims && oc_ndims(x) > 2) r = oc_alloc_nd(OC_LOGICAL, oc_ndims(x), x->dims);
  else r = oc_alloc(OC_LOGICAL, x->r, x->c);
  if (x->cls == OC_DOUBLE || x->cls == OC_SINGLE) {
    const double na = lb_na();
    uint64_t nb, b;
    memcpy(&nb, &na, sizeof nb);
    for (i = 0; i < n; i++) {
      double v = x->re[i], w = x->im ? x->im[i] : 0;
      int hit = 0;
      memcpy(&b, &v, sizeof b);
      if (b == nb) hit = 1;
      memcpy(&b, &w, sizeof b);
      if (x->im && b == nb) hit = 1;
      r->re[i] = hit;
    }
  }
  out[0] = r;
}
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
  if (n % 2 && isfinite(d)) dst[n / 2 * stride] = a == -b ? 0 : (a + b) / 2;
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
    n = nn < 1 ? 0 : (oc_idx)floor(nn);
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

static void lb_logspace(int nin, OV **in, OV **out) {
  double a, b;
  oc_idx n = 50, k;
  OV *o;
  oc_nargchk("logspace", nin, 2, 3);
  a = lb_scal(in[0], "logspace");
  b = lb_scal(in[1], "logspace");
  if (nin == 3) n = (oc_idx)lb_scal(in[2], "logspace");
  if (n < 0) n = 0;
  o = lb_dmat(1, n);
  lb_linfill(o->re, 1, a, b, n);
  for (k = 0; k < n; k++) o->re[k] = pow(10.0, o->re[k]);
  out[0] = o;
}
OCB(logspace) {
  OC_BI_PROLOGUE;
  lb_logspace(nin, in, out);
  oc_class_results(OC_C_SINGLE, nin > 2 ? 2 : nin, in, 1, out);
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

OCBQ(repmat, OC_Q_SQ) {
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

/* a size argument as an index; what does not fit becomes the largest one and fits no array */
static oc_idx lb_dimval(double d) { return d != d ? 0 : d >= 9.2e18 ? INT64_MAX : d < -9.2e18 ? -INT64_MAX : (oc_idx)d; }

OCBQ(reshape, OC_Q_SQ) {
  oc_idx dims[OC_MAXDIMS], prod = 1, numel;
  int nd = 0, hole = -1, empty = 0, k;
  OV *x;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to reshape");
  x = in[0];
  numel = oc_numel(x);
  if (nin == 2) {
    OV *v = in[1];
    lb_req_num(v, "reshape");
    if (oc_numel(v) < 2) oc_error("reshape: SIZE must have 2 or more dimensions");
    for (k = 0; k < oc_numel(v) && k < OC_MAXDIMS; k++) dims[nd++] = lb_dimval(v->re[k]);
  } else {
    for (k = 1; k < nin && nd < OC_MAXDIMS; k++) {
      if (oc_isempty(in[k])) { if (hole >= 0) oc_error("reshape: only a single dimension can be unknown"); hole = nd; dims[nd++] = 1; }
      else dims[nd++] = lb_dimval(lb_scal(in[k], "reshape"));
    }
  }
  for (k = 0; k < nd; k++) {
    if (dims[k] < 0) oc_error("reshape: SIZE must be non-negative");
    if (k != hole) empty |= dims[k] == 0;
  }
  for (k = 0; k < nd && prod >= 0; k++) /* prod = -1: more than any array has */
    if (k != hole) prod = empty ? 0 : prod > INT64_MAX / dims[k] ? -1 : prod * dims[k];
  if (hole >= 0) {
    if (prod <= 0 || numel % prod != 0)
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
    for (k = 1; k < nd; k++) cc = cr_mul_or_err(cc, dims[k], "reshape");
    out[0] = oc_reshape(x, dims[0], cc);
    if (nd > 2) {
      if (out[0]->refc > 1 || out[0] == x) {
        OV *t = oc_copy(out[0]);
        oc_unref(out[0]);
        out[0] = t;
      }
      oc_set_dims(out[0], nd, dims);
    }
    if (out[0]->im && out[0]->refc == 1) oc_narrow(out[0]);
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
      if (in[k]->magic == 1) p *= lb_dimof(in[0], k);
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
OCB(columns) { OC_BI_PROLOGUE; oc_nargchk("columns", nin, 1, 1); out[0] = oc_scalar((double)oc_dim(in[0], 1)); }
OCB(isempty) { OC_BI_PROLOGUE; oc_nargchk("isempty", nin, 1, 1); out[0] = oc_logical(oc_numel(in[0]) == 0); }
OCB(isscalar) { OC_BI_PROLOGUE; oc_nargchk("isscalar", nin, 1, 1); out[0] = oc_logical(in[0]->r == 1 && in[0]->c == 1); }
OCB(isvector) { OC_BI_PROLOGUE; oc_nargchk("isvector", nin, 1, 1); out[0] = oc_logical(oc_ndims(in[0]) == 2 && (in[0]->r == 1 || in[0]->c == 1) && oc_numel(in[0]) >= 1); }
OCB(isrow) { OC_BI_PROLOGUE; oc_nargchk("isrow", nin, 1, 1); out[0] = oc_logical(oc_ndims(in[0]) == 2 && in[0]->r == 1); }
OCB(iscolumn) { OC_BI_PROLOGUE; oc_nargchk("iscolumn", nin, 1, 1); out[0] = oc_logical(oc_ndims(in[0]) == 2 && in[0]->c == 1); }
OCB(ismatrix) { OC_BI_PROLOGUE; oc_nargchk("ismatrix", nin, 1, 1); out[0] = oc_logical(oc_ndims(in[0]) == 2); }
OCB(issquare) { OC_BI_PROLOGUE; oc_nargchk("issquare", nin, 1, 1); out[0] = oc_logical(oc_ndims(in[0]) == 2 && in[0]->r == in[0]->c); }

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

OCBQ(rot90, OC_Q_SQ) {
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
  int cls = a->cls == OC_SINGLE || b->cls == OC_SINGLE ? OC_SINGLE : OC_DOUBLE;
  OV *o = cplx ? oc_alloc_cplx((oc_class)cls, R, C) : oc_alloc((oc_class)cls, R, C);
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
    X = x->im ? oc_alloc_cplx((oc_class)x->cls, ny, nx) : oc_alloc((oc_class)x->cls, ny, nx);
    Y = y->im ? oc_alloc_cplx((oc_class)y->cls, ny, nx) : oc_alloc((oc_class)y->cls, ny, nx);
    for (j = 0; j < nx; j++)
      for (i = 0; i < ny; i++) {
        X->re[i + j * ny] = x->re[j];
        if (X->im) X->im[i + j * ny] = lb_im(x, j);
        Y->re[i + j * ny] = y->re[i];
        if (Y->im) Y->im[i + j * ny] = lb_im(y, i);
      }
  } else {
    if (nin == 1 && nout < 2) {
      out[0] = oc_reshape(x, nx, 1);
      return;
    }
    X = x->im ? oc_alloc_cplx((oc_class)x->cls, nx, ny) : oc_alloc((oc_class)x->cls, nx, ny);
    Y = y->im ? oc_alloc_cplx((oc_class)y->cls, nx, ny) : oc_alloc((oc_class)y->cls, nx, ny);
    for (j = 0; j < ny; j++)
      for (i = 0; i < nx; i++) {
        X->re[i + j * nx] = x->re[i];
        if (X->im) X->im[i + j * nx] = lb_im(x, i);
        Y->re[i + j * nx] = y->re[j];
        if (Y->im) Y->im[i + j * nx] = lb_im(y, j);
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
  if (n == 2) { o = lb_dmat(2, 2); o->re[0] = 4; o->re[1] = 1; o->re[2] = 3; o->re[3] = 2; /* Octave magic(2) = [4 3; 1 2] */ out[0] = o; return; }
  o = lb_dmat(n, n);
  lb_magic_fill(o->re, n);
  out[0] = o;
}

OCBC(hilb, OC_C_FIRST1) {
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

OCBC(vander, OC_C_FIRST1) {
  OV *c, *o;
  oc_idx m, n, i, j;
  OC_BI_PROLOGUE;
  oc_nargchk("vander", nin, 1, 2);
  c = in[0];
  lb_req_num(c, "vander");
  m = oc_numel(c);
  n = nin > 1 ? (oc_idx)lb_scal(in[1], "vander") : m;
  o = c->im ? oc_alloc_cplx((oc_class)c->cls, m, n) : lb_dmat(m, n);
  for (i = 0; i < m; i++) {
    lb_cx p = lb_c(1, 0), z = lb_c(c->re[i], lb_im(c, i));
    for (j = n - 1; j >= 0; j--) { o->re[i + j * m] = p.re; if (o->im) o->im[i + j * m] = p.im; p = lb_cmul(p, z); }
  }
  if (o->im) oc_narrow(o);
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
  o = (c->im || r->im) ? oc_alloc_cplx((oc_class)lb_rescls(c, r), m, n) : oc_alloc((oc_class)lb_rescls(c, r), m, n);
  for (j = 0; j < n; j++)
    for (i = 0; i < m; i++) {
      oc_idx k = i >= j ? i - j : j - i;
      if (nin == 1) {
        /* Octave 1-arg form: first row is c, first column below the
         * diagonal is conj(c) */
        o->re[i + j * m] = c->re[k];
        if (o->im) o->im[i + j * m] = i > j ? -lb_im(c, k) : lb_im(c, k);
      } else {
        const OV *src = i >= j ? c : r;
        o->re[i + j * m] = src->re[k];
        if (o->im) o->im[i + j * m] = lb_im(src, k);
      }
    }
  if (o->im) oc_narrow(o);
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

OCBQ(squeeze, OC_Q_SQ) {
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
OCBQ(permute, OC_Q_SQ) {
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

/* not through a pointer: some C libraries need 300 ns for what is one instruction */
OCB(sqrt) {
  OV *x;
  OC_BI_PROLOGUE;
  oc_nargchk("sqrt", nin, 1, 1);
  x = in[0];
  if (x->cls == OC_DOUBLE && !x->im) {
    oc_idx k, n = oc_numel(x);
    int neg = 0;
    for (k = 0; k < n; k++) neg |= x->re[k] < 0;
    if (!neg) {
      out[0] = oc_alloc(OC_DOUBLE, x->r, x->c);
      oc_copy_dims(out[0], x);
      for (k = 0; k < n; k++) out[0]->re[k] = sqrt(x->re[k]);
      return;
    }
  }
  out[0] = lb_map("sqrt", x, sqrt, lb_csqrt, lb_dom_neg, 0);
}
LB_MAP1(exp, OC_LM(exp), lb_cexp, NULL, 0)
LB_MAP1(expm1, OC_LM(expm1), lb_cexpm1, NULL, 0)
LB_MAP1(log, OC_LM(log), lb_clog, lb_dom_neg, 0)
LB_MAP1(log10, OC_LM(log10), lb_clog10, lb_dom_neg, 0)
LB_MAP1(log1p, OC_LM(log1p), lb_clog1p, lb_dom_ltm1, 0)
LB_MAP1(gamma, lb_gamma, NULL, NULL, 0) /* Octave: complex gamma is an error */
LB_MAP1(lgamma, lb_lgamma, NULL, NULL, 0)
LB_MAP1(gammaln, lb_lgamma, NULL, NULL, 0)
LB_MAP1(erf, OC_LM(erf), lb_cerf, NULL, 0)
LB_MAP1(erfc, OC_LM(erfc), lb_cerfc, NULL, 0)
LB_MAP1(sin, OC_LM(sin), lb_csin, NULL, 0)
LB_MAP1(cos, OC_LM(cos), lb_ccos, NULL, 0)
LB_MAP1(tan, OC_LM(tan), lb_ctan, NULL, 0)
LB_MAP1(asin, OC_LM(asin), lb_casin, lb_dom_unit, 0)
LB_MAP1(acos, OC_LM(acos), lb_cacos, lb_dom_unit, 0)
LB_MAP1(atan, OC_LM(atan), lb_catan, NULL, 0)
LB_MAP1(sinh, OC_LM(sinh), lb_csinh, NULL, 0)
LB_MAP1(cosh, OC_LM(cosh), lb_ccosh, NULL, 0)
LB_MAP1(tanh, OC_LM(tanh), lb_ctanh, NULL, 0)
LB_MAP1(asinh, OC_LM(asinh), lb_casinh, NULL, 0)
LB_MAP1(acosh, OC_LM(acosh), lb_cacosh, lb_dom_lt1, 0)
LB_MAP1(atanh, OC_LM(atanh), lb_catanh, lb_dom_unit, 0)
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

OCBC(log2, OC_C_SINGLE1) {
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
  if (!in[0]->im) { out[0] = in[0]->cls == OC_LOGICAL ? oc_convert(in[0], OC_DOUBLE) : oc_ref(in[0]); return; }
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
  if (oc_mixed_floats(a, b)) {      /* computed in single precision */
    OV *x = oc_like_single(a, b), *y = oc_like_single(b, a);
    o = lb_map2(fn, x, y, f, outmode);
    oc_unref(x);
    oc_unref(y);
    return o;
  }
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
  for (j = 0; j < c; j++) {
    const double *pa = a->re + (a->c == 1 ? 0 : j * a->r), *pb = b->re + (b->c == 1 ? 0 : j * b->r);
    const int sa = a->r != 1, sb = b->r != 1;
    for (i = 0; i < r; i++) o->re[i + j * r] = f(pa[sa ? i : 0], pb[sb ? i : 0]);
  }
  if (outmode == 0) lb_fixcls(o);
  return o;
}

/* A zero has the sign of y (mod) or x (rem), except for x == y. */
static double lb_mod(double x, double y) {
  double r;
  if (y == 0) return x;
  if (!isfinite(x) || !isfinite(y)) return NAN;
  {
    double q = x / y;
    if (y != round(y) && fabs((q - round(q)) / round(q)) < DBL_EPSILON) return copysign(0, x == y ? 1 : y);
    r = x - y * floor(q);
  }
  if (r != 0 && ((r < 0) != (y < 0))) r += y;
  if (fabs(r) >= fabs(y)) r = 0;
  return r == 0 && x != y ? copysign(0, y) : r;
}
static double lb_rem(double x, double y) {
  double r;
  if (y == 0 || !isfinite(x) || !isfinite(y)) return NAN;
  {
    double q = x / y;
    if (y != round(y) && fabs((q - round(q)) / round(q)) < DBL_EPSILON) return copysign(0, x == y ? 1 : x);
    r = x - y * trunc(q);
  }
  if (r != 0 && ((r < 0) != (x < 0))) r -= y;
  return r == 0 && x != y ? copysign(0, x) : r;
}
/* the same in single precision: the tolerance for whole quotients is that of single, too */
static double lb_modf1(double x_, double y_) {
  float x = (float)x_, y = (float)y_, r, q, t;
  if (y == 0 || !isfinite(x) || !isfinite(y)) return lb_mod(x, y);
  q = x / y;
  if (y != roundf(y) && fabsf((q - roundf(q)) / roundf(q)) < FLT_EPSILON) return copysign(0, x == y ? 1 : y);
  t = y * floorf(q);
  r = x - t;
  if (r != 0 && ((r < 0) != (y < 0))) r += y;
  if (fabsf(r) >= fabsf(y)) r = 0;
  return r == 0 && x != y ? copysign(0, y) : r;
}
static double lb_remf1(double x_, double y_) {
  float x = (float)x_, y = (float)y_, r, q, t;
  if (y == 0 || !isfinite(x) || !isfinite(y)) return lb_rem(x, y);
  q = x / y;
  if (y != roundf(y) && fabsf((q - roundf(q)) / roundf(q)) < FLT_EPSILON) return copysign(0, x == y ? 1 : x);
  t = y * truncf(q);
  r = x - t;
  if (r != 0 && ((r < 0) != (x < 0))) r -= y;
  return r == 0 && x != y ? copysign(0, x) : r;
}
static int lb_single2(OV *const *in) {
  return (in[0]->cls == OC_SINGLE || in[1]->cls == OC_SINGLE) && !oc_isint_cls(in[0]->cls) && !oc_isint_cls(in[1]->cls);
}
static double lb_hypot2(double a, double b) { return hypot(a, b); }
static double lb_atan2(double a, double b) { return atan2(a, b); }

OCBC(atan2, OC_C_SINGLE) { OC_BI_PROLOGUE; oc_nargchk("atan2", nin, 2, 2); out[0] = lb_map2("atan2", in[0], in[1], lb_atan2, 2); }
OCBC(hypot, OC_C_SINGLE) { OC_BI_PROLOGUE; oc_nargchk("hypot", nin, 2, 2); out[0] = lb_map2("hypot", in[0], in[1], lb_hypot2, 2); }

static OV *lb_intop1(const char *fn, OV *a, OV *b, lb_rf2 f) {
  /* next to an integer class, the other operand is first rounded to that class */
  OV *t = NULL, *r;
  if (oc_isint_cls(a->cls) && !oc_isint_cls(b->cls) && b->cls <= OC_UINT64) b = t = oc_convert(b, a->cls);
  else if (oc_isint_cls(b->cls) && !oc_isint_cls(a->cls) && a->cls <= OC_UINT64) a = t = oc_convert(a, b->cls);
  r = lb_map2(fn, a, b, f, 0);
  if (t) oc_unref(t);
  return r;
}
static OV *lb_intop(const char *fn, OV *a, OV *b, lb_rf2 f) {
  OV *x = oc_like_single(a, b), *y = oc_like_single(b, a);      /* a double with a single: in single precision */
  OV *o = lb_intop1(fn, x, y, f);
  oc_unref(x);
  oc_unref(y);
  return o;
}
OCB(mod) { OC_BI_PROLOGUE; oc_nargchk("mod", nin, 2, 2); out[0] = lb_intop("mod", in[0], in[1], lb_single2(in) ? lb_modf1 : lb_mod); }
OCB(rem) { OC_BI_PROLOGUE; oc_nargchk("rem", nin, 2, 2); out[0] = lb_intop("rem", in[0], in[1], lb_single2(in) ? lb_remf1 : lb_rem); }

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
  if (isnan(a) || isnan(b)) oc_error("invalid conversion from NaN to logical");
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
  if (!x->im) {
    const double *p = x->re;
    double *q = o->re;
    if (which == 0) for (k = 0; k < n; k++) q[k] = p[k] != p[k];
    else if (which == 1) for (k = 0; k < n; k++) q[k] = fabs(p[k]) == INFINITY;
    else for (k = 0; k < n; k++) q[k] = fabs(p[k]) < INFINITY;
    return o;
  }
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

OCBC(factor, OC_C_FIRST1) {
  double q;
  double *f;
  oc_idx nf = 0, cap = 64;
  OC_BI_PROLOGUE;
  oc_nargchk("factor", nin, 1, 1);
  q = lb_scal(in[0], "factor");
  if (!lb_isint(q) || q < 0) oc_error("factor: Q must be a real non-negative integer");
  f = (double *)oc_malloc((size_t)cap * sizeof(double));
  if (q < 4) f[nf++] = q;
  else {
    /* Octave refuses Q > flintmax (2^53): above that a double cannot
     * represent every integer, so exact factorisation is meaningless.
     * (Audit: the previous __int128 path both broke MSVC/32-bit builds
     * and accepted inputs Octave rejects.) Q <= 2^53 fits in uint64_t,
     * and trial division up to sqrt(Q) with the 6k+/-1 wheel is bounded
     * (~3e7 steps), unlike the old double loop which could run ~1e10
     * steps for a large prime factor. */
    uint64_t q64, d = 5, step = 2;
    if (q > 9007199254740992.0) /* 2^53 = flintmax */
      oc_error("factor: Q too large to factor (> flintmax)");
    q64 = (uint64_t)q;
    while ((q64 & 1) == 0) {
      if (nf == cap) { cap *= 2; f = (double *)oc_realloc(f, (size_t)cap * sizeof(double)); }
      f[nf++] = 2;
      q64 >>= 1;
    }
    {
      while (q64 % 3 == 0) {
        if (nf == cap) { cap *= 2; f = (double *)oc_realloc(f, (size_t)cap * sizeof(double)); }
        f[nf++] = 3;
        q64 /= 3;
      }
      while (d * d <= q64) {
        while (q64 % d == 0) {
          if (nf == cap) { cap *= 2; f = (double *)oc_realloc(f, (size_t)cap * sizeof(double)); }
          f[nf++] = (double)d;
          q64 /= d;
        }
        d += step;
        step = 6 - step;
      }
      if (q64 > 1) {
        if (nf == cap) { cap *= 2; f = (double *)oc_realloc(f, (size_t)cap * sizeof(double)); }
        f[nf++] = (double)q64;
      }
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
OCBC(nthroot, OC_C_SINGLE1) {
  OC_BI_PROLOGUE;
  oc_nargchk("nthroot", nin, 2, 2);
  if (oc_numel(in[1]) != 1) oc_error("nthroot: N must be a nonzero scalar");
  out[0] = lb_map2("nthroot", in[0], in[1], lb_nthroot2, 2);
}

/* bitand, bitor, bitxor. Two integer arrays, or an integer array and any other number (which is rounded and clipped to
 * the integer class first), are combined in the integer class; everything else as unsigned 64-bit numbers. */
enum { LB_BAND, LB_BOR, LB_BXOR };
static uint64_t lb_bits(double v, int cls) {
  if (oc_isint_cls(cls)) v = oc_saturate(cls, v);
  if (v < 0) return cls == OC_UINT64 ? 0 : (uint64_t)(v <= -9223372036854775808.0 ? INT64_MIN : (int64_t)v);
  if (v >= 9223372036854775808.0) return cls == OC_INT64 ? INT64_MAX : v >= 18446744073709551616.0 ? UINT64_MAX : (uint64_t)v;
  return v > 0 ? (uint64_t)(int64_t)v : 0;
}
static OV *lb_bitop(const char *fn, OV *a, OV *b, int op) {
  oc_idx k, na, nb, n;
  int cls, via;
  double top;      /* whole numbers up to here need no rounding or clipping, and neither does the result */
  OV *o;
  if (!oc_hasdata_cls(a->cls) || !oc_hasdata_cls(b->cls) || a->cls == OC_CHAR || b->cls == OC_CHAR) oc_error("%s: invalid operand type", fn);
  if (oc_isint_cls(a->cls) && oc_isint_cls(b->cls) && a->cls != b->cls) oc_error("%s: must have matching operand types", fn);
  na = oc_numel(a);
  nb = oc_numel(b);
  if (na != 1 && nb != 1) {
    oc_idx da[OC_MAXDIMS], db[OC_MAXDIMS];
    int nd = oc_get_dims(a, da), i, same = nd == oc_get_dims(b, db);
    for (i = 0; same && i < nd; i++) same = da[i] == db[i];
    if (!same) oc_error("%s: size of X and Y must match, or one operand must be a scalar", fn);
  }
  cls = a->cls == OC_LOGICAL && b->cls == OC_LOGICAL ? OC_LOGICAL : lb_rescls(a, b);
  via = oc_isint_cls(cls) ? cls : OC_UINT64;
  top = cls == OC_SINGLE ? 16777215.0 : cls == OC_LOGICAL ? 1 : 9007199254740991.0;
  if (oc_isint_cls(cls) && oc_intmax(cls) < top) top = oc_intmax(cls);
  n = na == 1 ? nb : na;
  o = na == 1 ? oc_alloc((oc_class)cls, b->r, b->c) : oc_alloc((oc_class)cls, a->r, a->c);
  oc_copy_dims(o, na == 1 ? b : a);
  for (k = 0; k < n; k++) {
    double x = a->re[na == 1 ? 0 : k], y = b->re[nb == 1 ? 0 : k];
    int64_t u, v;
    if (x >= 0 && y >= 0 && x <= top && y <= top && x == (double)(u = (int64_t)x) && y == (double)(v = (int64_t)y)) {
      o->re[k] = (double)(op == LB_BAND ? u & v : op == LB_BOR ? u | v : u ^ v);
    } else {
      uint64_t s = lb_bits(x, via), t = lb_bits(y, via), r = op == LB_BAND ? s & t : op == LB_BOR ? s | t : s ^ t;
      double d = oc_isint_cls(cls) && oc_intmin(cls) < 0 ? (double)(int64_t)r : (double)r;
      o->re[k] = cls == OC_SINGLE ? (double)(float)d : d;
    }
  }
  return o;
}
OCB(bitand) { OC_BI_PROLOGUE; oc_nargchk("bitand", nin, 2, 2); out[0] = lb_bitop("bitand", in[0], in[1], LB_BAND); }
OCB(bitor) { OC_BI_PROLOGUE; oc_nargchk("bitor", nin, 2, 2); out[0] = lb_bitop("bitor", in[0], in[1], LB_BOR); }
OCB(bitxor) { OC_BI_PROLOGUE; oc_nargchk("bitxor", nin, 2, 2); out[0] = lb_bitop("bitxor", in[0], in[1], LB_BXOR); }
/* A shift to the left drops the bits above the width of the class (53 bits for double, 24 for single); a shift to the
 * right rounds towards zero: bitshift(-3,-1) == -1. The result has the class of the first argument. */
static double lb_bshift1(double a, double n, double mod) {
  if (n != floor(n) || fabs(n) > 1023) oc_error("bitshift: K must be an integer with absolute value at most 1023");
  if (n < 0) return trunc(ldexp(a, (int)n));
  a = ldexp(a, (int)n);
  return fabs(a) < mod ? a : fmod(a, mod);
}
OCB(bitshift) {
  OV *o, *a, *b;
  oc_idx k, na, nb;
  double mod;
  OC_BI_PROLOGUE;
  oc_nargchk("bitshift", nin, 2, 3);
  a = in[0];
  b = in[1];
  lb_req_num(a, "bitshift");
  lb_req_num(b, "bitshift");
  if (a->im || b->im) oc_error("bitshift: not defined for complex numbers");
  na = oc_numel(a);
  nb = oc_numel(b);
  if (na != 1 && nb != 1 && !oc_dims_match(a, b)) oc_error("bitshift: size of A and N must match, or one operand must be a scalar");
  mod = a->cls == OC_SINGLE ? 16777216.0 : 9007199254740992.0;
  if (oc_isint_cls(a->cls)) mod = oc_intmin(a->cls) < 0 ? -2 * oc_intmin(a->cls) : a->cls == OC_UINT64 ? 18446744073709551616.0 : oc_intmax(a->cls) + 1;
  o = oc_alloc(oc_isint_cls(a->cls) || a->cls == OC_SINGLE ? (oc_class)a->cls : OC_DOUBLE, na == 1 ? b->r : a->r, na == 1 ? b->c : a->c);
  oc_copy_dims(o, na == 1 ? b : a);
  for (k = 0; k < (na == 1 ? nb : na); k++) o->re[k] = lb_bshift1(a->re[na == 1 ? 0 : k], b->re[nb == 1 ? 0 : k], mod);
  if (oc_isint_cls(o->cls) && oc_intmin(o->cls) < 0)      /* the top bit is the sign */
    for (k = 0; k < (na == 1 ? nb : na); k++) {
      if (o->re[k] >= mod / 2) o->re[k] -= mod;
      else if (o->re[k] < -mod / 2) o->re[k] += mod;
    }
  lb_fixcls(o);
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
OCBC(nchoosek, OC_C_ANY) {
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
/* Parse (x, dim, trailing string options) for sum-like reductions. OUTDOUBLE: 1 for "double", 2 for "native". */
static int lb_red_args(const char *fn, int nin, OV **in, int *dim, int *outdouble, int *extra, int *omitnan) {
  int k, explicit_dim = 0;
  *outdouble = 0;
  *extra = 0;
  *omitnan = 0;
  for (k = nin - 1; k >= 1 && in[k]->cls == OC_CHAR; k--) {
    if (lb_isopt(in[k], "double")) *outdouble = 1;
    else if (lb_isopt(in[k], "native")) *outdouble = 2;
    else if (lb_isopt(in[k], "extra")) *extra = 1;
    else if (lb_isopt(in[k], "default")) { }
    else if (lb_isopt(in[k], "all")) { *dim = -1; explicit_dim = 1; }
    else if (lb_isopt(in[k], "omitnan")) *omitnan = 1;
    else if (lb_isopt(in[k], "includenan")) *omitnan = 0;
    else oc_error("%s: unrecognized optional argument '%s'", fn, oc_to_cstr(in[k]));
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

/* LB_SUMX: sum with the rounding errors added back at the end ("extra", and mean) */
enum { LB_SUM, LB_PROD, LB_ANY, LB_ALL, LB_SUMSQ, LB_SUMX };

/* s += v; e collects what the rounding of s lost (Knuth's two-sum) */
static inline void lb_twosum(double *s, double *e, double v) {
  double t = *s + v, y = t - *s;
  *e += (*s - (t - y)) + (v - y);
  *s = t;
}
/* the errors are meaningless once the sum is Inf or NaN */
static inline double lb_twosum_end(double s, double e) { return isfinite(s) ? s + e : s; }

static OV *lb_reduce(const char *fn, OV *x, int op, int dim, int explicit_dim, int outdouble, int omitnan) {
  oc_idx r, c, n, m, stride, s, k;
  int cls, cplx, flt;
  OV *o;
  lb_req_num(x, fn);
  if (dim == -1) {
    OV *v = oc_reshape(x, oc_numel(x), 1);
    o = lb_reduce(fn, v, op, 1, 1, outdouble, omitnan);
    oc_unref(v);
    return o;
  }
  dim = lb_red_dim(x, dim, explicit_dim, &r, &c);
  /* integers and logicals add up in double, unless "native" asks for their own class */
  if (outdouble == 2 && x->cls == OC_LOGICAL) op = op == LB_PROD || op == LB_ALL ? LB_ALL : LB_ANY;
  if (op == LB_ANY || op == LB_ALL) cls = OC_LOGICAL;
  else if (outdouble != 1 && (x->cls == OC_SINGLE || (outdouble == 2 && oc_isint_cls(x->cls)))) cls = x->cls;
  else cls = OC_DOUBLE;
  cplx = x->im != NULL && (op == LB_SUM || op == LB_PROD || op == LB_SUMX);
  flt = cls == OC_SINGLE && op != LB_SUMX; /* single precision adds up in single precision, as Octave does */
  if (op == LB_SUMX && (oc_isint_cls(cls) || x->cls == OC_SINGLE)) op = LB_SUM; /* exact enough in double */
  {
    lb_slicer S;
    lb_slicer_init(&S, x, dim, r, c, 0);
    n = S.n;
    m = S.m;
    stride = S.stride;
    o = oc_alloc_nd((oc_class)cls, S.nd, S.od);
    if (cplx) oc_make_complex(o);
  }
  if (!x->im && !omitnan && !flt && (op == LB_SUM || op == LB_ANY || op == LB_ALL)) {
    /* the additions keep their order; along rows all sums advance together, column by column */
    double *q = o->re;
    for (s = 0; s < m; s++) q[s] = op == LB_ALL;
    for (s = 0; s < m; s += stride) {
      const double *p = x->re + s * n;
      for (k = 0; k < n; k++, p += stride) {
        oc_idx i;
        if (stride == 1) {
          double acc = q[s];
          if (op == LB_SUM) for (; k < n; k++) acc += *p++;
          else if (op == LB_ANY) { while (k < n && !(*p < 0 || *p > 0)) { k++; p++; } acc = k < n; } /* NaN is not true */
          else { while (k < n && *p != 0) { k++; p++; } acc = k == n; }
          q[s] = acc;
          break;
        }
        if (op == LB_SUM) for (i = 0; i < stride; i++) q[s + i] += p[i];
        else if (op == LB_ANY) { for (i = 0; i < stride; i++) if (p[i] < 0 || p[i] > 0) q[s + i] = 1; }
        else for (i = 0; i < stride; i++) if (p[i] == 0) q[s + i] = 0;
      }
    }
    lb_fixcls(o);
    return o;
  }
  for (s = 0; s < m; s++) {
    oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0;
    double acc = (op == LB_PROD || op == LB_ALL) ? 1 : 0, acci = 0, err = 0, erri = 0;
    for (k = 0; k < n; k++) {
      oc_idx p = base + k * stride;
      double v = x->re[p], vi = lb_im(x, p);
      if (omitnan && (isnan(v) || isnan(vi))) continue;
      switch (op) {
        case LB_SUM: acc += v; acci += vi; break;
        case LB_SUMX: lb_twosum(&acc, &err, v); lb_twosum(&acci, &erri, vi); break;
        case LB_SUMSQ: acc += flt ? (double)((float)(v * v) + (float)(vi * vi)) : v * v + vi * vi; break;
        case LB_PROD:
          if (cplx) { double t = acc * v - acci * vi; acci = acc * vi + acci * v; acc = t; }
          else acc *= v;
          break;
        case LB_ANY: if ((v != 0 || vi != 0) && v == v && vi == vi) acc = 1; break; /* NaN is not true */
        case LB_ALL: if (v == 0 && vi == 0) acc = 0; break;
      }
      if (flt) { acc = (float)acc; acci = (float)acci; }
    }
    if (op == LB_SUMX) { acc = lb_twosum_end(acc, err); acci = lb_twosum_end(acci, erri); }
    o->re[s] = acc;
    if (cplx) o->im[s] = acci;
  }
  lb_fixcls(o);
  if (cplx) oc_narrow(o);
  return o;
}

static void lb_redbi(const char *fn, int op, int nin, OV **in, OV **out) {
  int dim = 1, od, ex, omit = 0, extra;
  if (nin < 1) oc_error("Invalid call to %s", fn);
  ex = lb_red_args(fn, nin, in, &dim, &od, &extra, &omit);
  out[0] = lb_reduce(fn, in[0], extra && op == LB_SUM ? LB_SUMX : op, dim, ex, od, omit);
}
OCB(sum) { OC_BI_PROLOGUE; lb_redbi("sum", LB_SUM, nin, in, out); }
OCB(prod) { OC_BI_PROLOGUE; lb_redbi("prod", LB_PROD, nin, in, out); }
OCB(any) {
  OC_BI_PROLOGUE;
  oc_nargchk("any", nin, 1, 2);
  if (nin == 1 && (in[0]->r == 1 || in[0]->c == 1)) { OV *v = oc_reshape(in[0], oc_numel(in[0]), 1); out[0] = lb_reduce("any", v, LB_ANY, 1, 1, 0, 0); oc_unref(v); return; }
  lb_redbi("any", LB_ANY, nin, in, out);
}
OCB(all) {
  OC_BI_PROLOGUE;
  oc_nargchk("all", nin, 1, 2);
  if (nin == 1 && (in[0]->r == 1 || in[0]->c == 1)) { OV *v = oc_reshape(in[0], oc_numel(in[0]), 1); out[0] = lb_reduce("all", v, LB_ALL, 1, 1, 0, 0); oc_unref(v); return; }
  lb_redbi("all", LB_ALL, nin, in, out);
}

static void lb_cumop(const char *fn, int isprod, int nin, OV **in, OV **out) {
  OV *x, *o;
  int dim, isint;
  oc_idx n, m, stride, s, k;
  oc_nargchk(fn, nin, 1, 2);
  x = in[0];
  lb_req_num(x, fn);
  dim = nin > 1 ? lb_getdim(in[1], fn) : lb_defdim(x);
  if (!x->im && !isprod && !oc_isint_cls(x->cls) && x->cls != OC_SINGLE) {
    lb_slicer S;
    oc_idx i;
    lb_slicer_init(&S, x, dim, x->r, x->c, 0);
    o = oc_alloc(OC_DOUBLE, x->r, x->c); oc_copy_dims(o, x);
    for (s = 0; s < S.m && S.n; s += S.stride) {
      const double *p = x->re + s * S.n;
      double *q = o->re + s * S.n;
      if (S.stride == 1) {
        double a = q[0] = p[0];
        for (k = 1; k < S.n; k++) q[k] = a += p[k];
        continue;
      }
      for (i = 0; i < S.stride; i++) q[i] = p[i];
      for (k = S.stride; k < S.n * S.stride; k++) q[k] = q[k - S.stride] + p[k];
    }
    out[0] = o;
    return;
  }
  o = oc_alloc_cplx((oc_class)(oc_isint_cls(x->cls) || x->cls == OC_SINGLE ? x->cls : OC_DOUBLE), x->r, x->c); oc_copy_dims(o, x);
  {
    lb_slicer S;
    lb_slicer_init(&S, x, dim, x->r, x->c, 0);
    n = S.n;
    m = S.m;
    stride = S.stride;
  }
  isint = oc_isint_cls(o->cls);
  for (s = 0; s < m; s++) {
    oc_idx base = stride ? (s % stride) + (s / stride) * stride * n : 0;
    double a = isprod, ai = 0;
    for (k = 0; k < n; k++) {
      oc_idx p = base + k * stride;
      double v = x->re[p], vi = lb_im(x, p);
      if (isprod) { double t = a * v - ai * vi; ai = a * vi + ai * v; a = t; }
      else { a += v; ai += vi; }
      if (o->cls == OC_SINGLE) { a = (float)a; ai = (float)ai; }
      else if (isint) a = oc_saturate(o->cls, a);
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
    cls = a->cls == OC_LOGICAL && b->cls == OC_LOGICAL ? OC_LOGICAL : lb_rescls(a, b);
    cplx = a->im || b->im;
    o = cplx ? oc_alloc_cplx((oc_class)cls, r, c) : oc_alloc((oc_class)cls, r, c);
    if (!cplx && cls == OC_DOUBLE && oc_numel(a) == r * c && (oc_numel(b) == r * c || oc_numel(b) == 1)) {
      const double *p = a->re, *q = b->re;
      oc_idx n = r * c, st = oc_numel(b) == n; /* NaN loses to a number */
      if (st) {
        if (ismax) for (i = 0; i < n; i++) o->re[i] = q[i] > p[i] || p[i] != p[i] ? q[i] : p[i];
        else for (i = 0; i < n; i++) o->re[i] = q[i] < p[i] || p[i] != p[i] ? q[i] : p[i];
      } else {
        double y = q[0];
        if (ismax) for (i = 0; i < n; i++) o->re[i] = y > p[i] || p[i] != p[i] ? y : p[i];
        else for (i = 0; i < n; i++) o->re[i] = y < p[i] || p[i] != p[i] ? y : p[i];
      }
      out[0] = o;
      return;
    }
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
  cls = x->cls == OC_CHAR ? OC_DOUBLE : x->cls;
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
      k = 0;
      if (!cplx) { /* a comparison with NaN is false, so only the start needs a number */
        const double *q = x->re + base;
        while (k < n && q[k * stride] != q[k * stride]) k++;
        if (k < n) { best = k; bv = q[k * stride]; }
        if (ismax) { for (; k < n; k++) if (q[k * stride] > bv) { best = k; bv = q[k * stride]; } }
        else for (; k < n; k++) if (q[k * stride] < bv) { best = k; bv = q[k * stride]; }
      }
      for (; k < n; k++) {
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
  o = oc_alloc((oc_class)(x->cls == OC_CHAR ? OC_DOUBLE : x->cls), x->r, x->c); oc_copy_dims(o, x);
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

/* ctx: optional int*, nonzero = "omitnan" */
static void lb_f_mean(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx) {
  oc_idx k, cnt = 0;
  double s = 0, si = 0, e = 0, ei = 0;
  int omit = ctx ? *(const int *)ctx : 0;
#define LB_SKIP(k) (omit && (isnan(re[k]) || (im && isnan(im[k]))))
  for (k = 0; k < n; k++) {
    if (LB_SKIP(k)) continue;
    lb_twosum(&s, &e, re[k]);
    if (im) lb_twosum(&si, &ei, im[k]);
    cnt++;
  }
  if (cnt == 0) { *ore = NAN; *oim = 0; return; }
  *ore = lb_twosum_end(s, e) / (double)cnt;
  *oim = lb_twosum_end(si, ei) / (double)cnt;
  if (isfinite(*ore) && isfinite(*oim)) return;
  for (k = 0; k < n; k++)
    if (!LB_SKIP(k) && !(isfinite(re[k]) && (!im || isfinite(im[k])))) return;
  /* finite numbers whose sum is too large: divide first */
  s = si = 0;
  for (k = 0; k < n; k++) {
    if (LB_SKIP(k)) continue;
    s += re[k] / (double)cnt;
    if (im) si += im[k] / (double)cnt;
  }
#undef LB_SKIP
  *ore = s;
  *oim = si;
}

static void lb_dsort(double *a, oc_idx *ix, oc_idx n, int desc);

/* The number that sorting would put at position K; everything before it ends up no larger. No NaN. */
static double lb_nth(double *a, oc_idx n, oc_idx k) {
  oc_idx lo = 0, hi = n, work = 0;
  while (hi - lo > 32) {
    oc_idx step = (hi - lo) / 9, i, m = lo, e;
    double v[9], p;
    int g, h;
    if (work > 8 * n) break;      /* unlucky pivots: sort what is left */
    work += hi - lo;
    for (g = 0; g < 9; g++) {
      const double x = a[lo + step / 2 + g * step];
      for (h = g; h > 0 && v[h - 1] > x; h--) v[h] = v[h - 1];
      v[h] = x;
    }
    p = v[4];
    for (i = lo; i < hi; i++) { const double x = a[i]; a[i] = a[m]; a[m] = x; m += x < p; }
    if (k < m) { hi = m; continue; }
    for (i = e = m; i < hi; i++) { const double x = a[i]; a[i] = a[e]; a[e] = x; e += x == p; }
    if (k < e) return a[k];
    lo = e;
  }
  lb_dsort(a + lo, NULL, hi - lo, 0);
  return a[k];
}
static void lb_f_median(const double *re, const double *im, oc_idx n, double *ore, double *oim, void *ctx) {
  double *t;
  oc_idx k;
  int omit = ctx ? *(const int *)ctx & 1 : 0, whole = ctx ? *(const int *)ctx & 2 : 0;      /* 2: integers or logicals */
  (void)im;
  *oim = 0;
  if (omit) {
    oc_idx m = 0;
    t = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
    for (k = 0; k < n; k++)
      if (!isnan(re[k])) t[m++] = re[k];
    if (m == 0) { free(t); *ore = NAN; return; }
    lb_f_median(t, NULL, m, ore, oim, NULL);
    free(t);
    return;
  }
  if (n == 0) { *ore = NAN; return; }
  for (k = 0; k < n; k++) if (isnan(re[k])) { *ore = NAN; return; }
  t = lb_dup(re, n);
  *ore = lb_nth(t, n, n / 2);
  if (n % 2 == 0) {
    double a = t[0], b = *ore;
    for (k = 1; k < n / 2; k++) if (t[k] > a) a = t[k];
    *ore = (isinf(a) && isinf(b) && a != b) ? NAN : a + (whole ? round((b - a) / 2) : (b - a) / 2);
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
  int dim = 1, ex = 0, omit = 0, dbl = 0, native = 0;
  OV *x, *o;
  OC_BI_PROLOGUE;
  oc_nargchk("mean", nin, 1, 4);
  x = in[0];
  if (!oc_isnumeric_cls(x->cls) && x->cls != OC_LOGICAL) oc_error("mean: X must be a numeric or logical array");
  if (nin >= 2) {
    int k;
    for (k = 1; k < nin; k++) {
      if (lb_isopt(in[k], "all")) dim = -1, ex = 1;
      else if (lb_isopt(in[k], "omitnan")) omit = 1;
      else if (lb_isopt(in[k], "includenan")) omit = 0;
      else if (in[k]->cls == OC_CHAR) { /* "a", "double", "native", "default": arithmetic mean */
        if (lb_isopt(in[k], "double")) dbl = 1;
        else if (lb_isopt(in[k], "native")) native = 1;
        else if (!lb_isopt(in[k], "a") && !lb_isopt(in[k], "default"))
          oc_error("mean: OPT '%s' not supported", oc_to_cstr(in[k]));
      } else { dim = lb_getdim(in[k], "mean"); ex = 1; }
    }
  }
  if (dim == -1) {
    OV *v = oc_reshape(x, oc_numel(x), 1);
    o = lb_per_slice("mean", v, 1, 1, lb_f_mean, &omit, v->im != NULL);
    oc_unref(v);
  } else {
    o = lb_per_slice("mean", x, dim, ex, lb_f_mean, &omit, x->im != NULL);
  }
  if ((x->cls == OC_SINGLE && !dbl) || (native && oc_isint_cls(x->cls))) { OV *t = oc_convert(o, x->cls); oc_unref(o); o = t; }
  out[0] = o;
}

OCB(median) {
  int dim = 1, ex = 0, omit = 0, all = 0, k, dbl = 0;
  OV *x;
  OC_BI_PROLOGUE;
  oc_nargchk("median", nin, 1, 4);
  x = in[0];
  if (!oc_isnumeric_cls(x->cls) && x->cls != OC_LOGICAL) oc_error("median: X must be either numeric or logical");
  for (k = 1; k < nin; k++) {
    if (lb_isopt(in[k], "all")) all = 1;
    else if (lb_isopt(in[k], "omitnan")) omit = 1;
    else if (lb_isopt(in[k], "includenan")) omit = 0;
    else if (in[k]->cls == OC_CHAR) {
      if (lb_isopt(in[k], "double")) dbl = 1;
      else if (!lb_isopt(in[k], "native") && !lb_isopt(in[k], "default"))
        oc_error("median: OPT '%s' not supported", oc_to_cstr(in[k]));
    } else { dim = lb_getdim(in[k], "median"); ex = 1; }
  }
  if (x->im) oc_error("median: complex input not supported");
  if (oc_isint_cls(x->cls) || (x->cls == OC_LOGICAL && !dbl)) omit |= 2;
  if (all) {
    OV *v = oc_reshape(x, oc_numel(x), 1);
    out[0] = lb_per_slice("median", v, 1, 1, lb_f_median, &omit, 0);
    oc_unref(v);
  } else out[0] = lb_per_slice("median", x, dim, ex, lb_f_median, &omit, 0);
  if (!dbl && x->cls != OC_DOUBLE) {
    OV *t = oc_convert(out[0], x->cls);
    oc_unref(out[0]);
    out[0] = t;
  }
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
OCBC(std, OC_C_SINGLE1) { OC_BI_PROLOGUE; lb_stdvar(1, nin, in, out); }
OCBC(var, OC_C_SINGLE1) { OC_BI_PROLOGUE; lb_stdvar(0, nin, in, out); }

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
  lb_dsort(t, NULL, n, 0);
  for (k = 0; k < n; k++) {
    if (isnan(t[k])) continue; /* Octave mode ignores NaN */
    run = (k > 0 && t[k] == t[k - 1]) ? run + 1 : 1;
    if (run > bestrun) { bestrun = run; best = t[k]; }
  }
  if (bestrun == 0) bestrun = 1; /* all NaN: mode is NaN with frequency 1 */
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
    OV *f;
    oc_idx r, c, n, mm, stride, s, k;
    int d = lb_red_dim(x, dim, ex, &r, &c);
    {
      lb_slicer S;
      oc_idx md[OC_MAXDIMS];
      int mnd = oc_get_dims(m, md);
      lb_slicer_init(&S, x, d, r, c, 0);
      n = S.n; mm = S.m; stride = S.stride;
      f = oc_alloc_nd(OC_DOUBLE, mnd, md);
      for (s = 0; s < mm; s++) {
        oc_idx base = lb_slice_base(&S, s), cnt = 0;
        if (isnan(m->re[s])) cnt = n > 0 ? 1 : 0; /* all-NaN slice: frequency 1 in Octave */
        else for (k = 0; k < n; k++) {
          double v = x->re[base + k * stride];
          if (v == m->re[s]) cnt++;
        }
        f->re[s] = (double)cnt;
      }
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
  if (in[0]->im) for (k = 0; k < n; k++) cnt += in[0]->re[k] != 0 || in[0]->im[k] != 0;
  else for (k = 0; k < n; k++) cnt += in[0]->re[k] != 0;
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

/* Stable merge sort of real numbers without NaN; ix, if given, moves along. */
static void lb_dsort_rec(double *a, oc_idx *ix, double *t, oc_idx *ti, oc_idx n, int desc) {
  oc_idx mid = n / 2, i, j, k;
  if (n <= 16) {
    for (i = 1; i < n; i++) {
      double v = a[i];
      oc_idx vi = ix ? ix[i] : 0;
      for (j = i; j > 0 && (desc ? a[j - 1] < v : a[j - 1] > v); j--) {
        a[j] = a[j - 1];
        if (ix) ix[j] = ix[j - 1];
      }
      a[j] = v;
      if (ix) ix[j] = vi;
    }
    return;
  }
  lb_dsort_rec(a, ix, t, ti, mid, desc);
  lb_dsort_rec(a + mid, ix ? ix + mid : NULL, t, ti, n - mid, desc);
  if (desc ? a[mid - 1] >= a[mid] : a[mid - 1] <= a[mid]) return;
  memcpy(t, a, (size_t)mid * sizeof(double));
  if (ix) memcpy(ti, ix, (size_t)mid * sizeof(oc_idx));
  for (i = 0, j = mid, k = 0; i < mid && j < n; k++) { /* no branches: they would be guesses */
    double x = t[i], y = a[j];
    int right = desc ? y > x : y < x;
    a[k] = right ? y : x;
    if (ix) ix[k] = right ? ix[j] : ti[i];
    j += right;
    i += !right;
  }
  memcpy(a + k, t + i, (size_t)(mid - i) * sizeof(double));
  if (ix) memcpy(ix + k, ti + i, (size_t)(mid - i) * sizeof(oc_idx));
}
/* a[0..n-1] sorted, NaN last (first when descending); ix receives the positions, from 0 */
static void lb_dsort(double *a, oc_idx *ix, oc_idx n, int desc) {
  oc_idx i, k = 0, nn = 0, half = n / 2 + 1;
  double *t = (double *)oc_malloc((size_t)half * sizeof(double));
  oc_idx *ti = ix ? (oc_idx *)oc_malloc((size_t)half * sizeof(oc_idx)) : NULL;
  for (i = 0; i < n; i++) nn += a[i] != a[i];
  if (nn) {
    double *b = (double *)oc_malloc((size_t)n * sizeof(double));
    oc_idx p = desc ? nn : 0, q = desc ? 0 : n - nn;
    for (i = 0; i < n; i++) {
      oc_idx at = a[i] != a[i] ? q++ : p++;
      b[at] = a[i];
      if (ix) ix[at] = i;
    }
    memcpy(a, b, (size_t)n * sizeof(double));
    free(b);
    k = desc ? nn : 0;
  } else if (ix) {
    for (i = 0; i < n; i++) ix[i] = i;
  }
  lb_dsort_rec(a + k, ix ? ix + k : NULL, t, ti, n - nn, desc);
  free(t);
  free(ti);
}

/* the stable order of real numbers (NaN last), as positions from 0 */
static void lb_dorder(const double *a, oc_idx *perm, oc_idx n) {
  double *t = lb_dup(a, n);
  lb_dsort(t, perm, n, 0);
  free(t);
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

OCBQ(sort, OC_Q_SQ_ALL) {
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
      if (!bim) {
        lb_dsort(bre, nout > 1 ? perm : NULL, n, desc);
        for (i = 0; i < n; i++) o->re[base + i * stride] = bre[i];
        if (nout > 1)
          for (i = 0; i < n; i++) ix->re[base + i * stride] = (double)(perm[i] + 1);
        continue;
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
typedef struct { const OV *x; const int *cols; int ncols; } lb_cellrowctx;
static int lb_cellrowcmp(void *vctx, oc_idx a, oc_idx b) {
  lb_cellrowctx *c = (lb_cellrowctx *)vctx;
  int k;
  for (k = 0; k < c->ncols; k++) {
    int col = c->cols[k] < 0 ? -c->cols[k] - 1 : c->cols[k] - 1;
    char *sa = oc_to_cstr(c->x->cell[a + (oc_idx)col * c->x->r]);
    char *sb = oc_to_cstr(c->x->cell[b + (oc_idx)col * c->x->r]);
    int r = strcmp(sa, sb);
    free(sa);
    free(sb);
    if (c->cols[k] < 0) r = -r;
    if (r) return r < 0 ? -1 : 1;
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
    /* Row-wise sort for cellstr matrices; fall back to flat sort otherwise. */
    oc_idx ci, allstr = 1;
    for (ci = 0; ci < oc_numel(x); ci++)
      if (x->cell[ci]->cls != OC_CHAR) { allstr = 0; break; }
    if (allstr) {
      int *ccols, cncols, ck, cdesc = 0;
      oc_idx *cperm, cr, cj;
      lb_cellrowctx crc;
      OV *co, *cix;
      if (nin > 1 && lb_isopt(in[1], "descend")) { cdesc = 1; nin = 1; }
      else if (nin > 1 && lb_isopt(in[1], "ascend")) nin = 1;
      if (nin > 1) {
        cncols = (int)oc_numel(in[1]);
        ccols = (int *)oc_malloc((size_t)(cncols > 0 ? cncols : 1) * sizeof(int));
        for (ck = 0; ck < cncols; ck++) {
          ccols[ck] = (int)in[1]->re[ck];
          if (ccols[ck] == 0 || (ccols[ck] < 0 ? -ccols[ck] : ccols[ck]) > x->c) oc_error("sortrows: invalid column specification");
        }
      } else {
        cncols = (int)x->c;
        ccols = (int *)oc_malloc((size_t)(cncols > 0 ? cncols : 1) * sizeof(int));
        for (ck = 0; ck < cncols; ck++) ccols[ck] = cdesc ? -(ck + 1) : ck + 1;
      }
      cperm = (oc_idx *)oc_malloc((size_t)(x->r > 0 ? x->r : 1) * sizeof(oc_idx));
      for (cr = 0; cr < x->r; cr++) cperm[cr] = cr;
      crc.x = x; crc.cols = ccols; crc.ncols = cncols;
      lb_msort(cperm, x->r, lb_cellrowcmp, &crc);
      co = oc_cell_new(x->r, x->c);
      cix = lb_dmat(x->r, 1);
      for (cr = 0; cr < x->r; cr++) {
        for (cj = 0; cj < x->c; cj++) oc_set(&co->cell[cr + cj * x->r], oc_ref(x->cell[cperm[cr] + cj * x->r]));
        cix->re[cr] = (double)(cperm[cr] + 1);
      }
      free(cperm);
      free(ccols);
      out[0] = co;
      if (nout > 1) out[1] = cix; else oc_unref(cix);
      return;
    }
    {
      OV *args[1];
      OV *res[2] = {NULL, NULL};
      args[0] = x;
      oc_bi_sort(NULL, 1, args, 2, res);
      out[0] = res[0];
      if (nout > 1) out[1] = res[1]; else oc_unref(res[1]);
      return;
    }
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
  if (cmp == lb_numcmp && !((lb_numctx *)ctx)->im && !((lb_numctx *)ctx)->desc) lb_dorder(((lb_numctx *)ctx)->re, perm, n);
  else lb_msort(perm, n, cmp, ctx);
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

OCBQ(unique, OC_Q_SQ_ALL) {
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
  if (want_cell && x->cls != OC_CELL) { /* [] next to a cell is an empty set of strings */
    lb_set s;
    if (oc_numel(x)) oc_error("%s: A and B must be arrays or cell arrays of strings", fn);
    s.iscell = 1;
    s.n = 0;
    s.v = NULL;
    s.s = NULL;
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
  int ra = a->r == 1, rb = b->r == 1;
  if (a->cls == OC_CELL || b->cls == OC_CELL) ra = ra && (oc_numel(a) || a->cls == OC_CHAR) && (oc_numel(b) || b->cls == OC_CHAR);
  if (a->cls == OC_CHAR && b->cls == OC_CELL) ra = 1;
  if (b->cls == OC_CHAR && a->cls == OC_CELL) rb = 1;
  return ra && rb;
}

static int lb_set_numcls(const OV *a, const OV *b) {
  if (a->cls == OC_CHAR || b->cls == OC_CHAR) return OC_CHAR;
  if (oc_isint_cls(a->cls)) return a->cls;
  if (oc_isint_cls(b->cls)) return b->cls;
  if (a->cls == OC_SINGLE || b->cls == OC_SINGLE) return OC_SINGLE;
  if (a->cls == OC_LOGICAL && b->cls == OC_LOGICAL) return OC_LOGICAL;
  return OC_DOUBLE;
}

/* op: 0 union, 1 intersect, 2 setdiff */
static int lb_keycmp(void *vctx, oc_idx a, oc_idx b) {
  oc_idx *key = (oc_idx *)vctx;
  return key[a] < key[b] ? -1 : key[a] > key[b] ? 1 : 0;
}
static void lb_setop(int op, const char *fn, int nin, OV **in, int nout, OV **out) {
  OV *A, *B;
  lb_set sa, sb;
  lb_pair p;
  oc_idx N, i, *perm, *res, nres = 0, *ia, *ib, *key;
  int wantcell, row, stable = 0;
  if (nin < 2) oc_error("Invalid call to %s", fn);
  if (nin >= 2 && oc_mixed_floats(in[0], in[1])) {      /* compared in single precision */
    OV *t[8];
    int k_;
    for (k_ = 0; k_ < nin && k_ < 8; k_++) t[k_] = k_ == 0 ? oc_like_single(in[0], in[1]) : k_ == 1 ? oc_like_single(in[1], in[0]) : in[k_];
    lb_setop(op, fn, nin > 8 ? 8 : nin, t, nout, out);
    oc_unref(t[0]);
    oc_unref(t[1]);
    return;
  }
  if (nin > 2) {
    int k;
    for (k = 2; k < nin; k++)
      if (lb_isopt(in[k], "stable")) stable = 1;
      else if (!lb_isopt(in[k], "sorted") && !lb_isopt(in[k], "legacy"))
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
  key = (oc_idx *)oc_malloc((size_t)(N > 0 ? N : 1) * sizeof(oc_idx));
  for (i = 0; i < N; i++) perm[i] = i;
  if (sa.iscell) lb_msort(perm, N, lb_paircmp, &p);
  else {
    double *v = (double *)oc_malloc((size_t)(N > 0 ? N : 1) * sizeof(double));
    if (sa.n) memcpy(v, sa.v, (size_t)sa.n * sizeof(double));
    if (sb.n) memcpy(v + sa.n, sb.v, (size_t)sb.n * sizeof(double));
    lb_dsort(v, perm, N, 0);
    free(v);
  }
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
      res[nres] = firsta >= 0 ? firsta : firstb + sa.n;
      ia[nres] = firsta;
      ib[nres] = firstb;
      key[nres] = firsta >= 0 ? firsta : sa.n + firstb;
      nres++;
    } else if (op == 1) {
      if (firsta >= 0 && firstb >= 0) {
        res[nres] = firsta;
        ia[nres] = firsta;
        ib[nres] = firstb;
        key[nres] = firsta;
        nres++;
      }
    } else {
      if (firsta >= 0 && firstb < 0) {
        res[nres] = firsta;
        ia[nres] = firsta;
        key[nres] = firsta;
        nres++;
      }
    }
    i = j;
  }
  if (stable && nres > 1) {
    /* reorder the (sorted) groups by first occurrence */
    oc_idx *ord = (oc_idx *)oc_malloc((size_t)nres * sizeof(oc_idx));
    oc_idx *nres_arr = (oc_idx *)oc_malloc((size_t)nres * sizeof(oc_idx));
    oc_idx *nia = (oc_idx *)oc_malloc((size_t)nres * sizeof(oc_idx));
    oc_idx *nib = (oc_idx *)oc_malloc((size_t)nres * sizeof(oc_idx));
    for (i = 0; i < nres; i++) ord[i] = i;
    lb_msort(ord, nres, lb_keycmp, key);
    for (i = 0; i < nres; i++) { nres_arr[i] = res[ord[i]]; nia[i] = ia[ord[i]]; nib[i] = ib[ord[i]]; }
    memcpy(res, nres_arr, (size_t)nres * sizeof(oc_idx));
    memcpy(ia, nia, (size_t)nres * sizeof(oc_idx));
    memcpy(ib, nib, (size_t)nres * sizeof(oc_idx));
    free(ord);
    free(nres_arr);
    free(nia);
    free(nib);
  }
  if (op == 2) row = A->r == 1 || (A->cls == OC_CHAR && wantcell) || (oc_numel(A) == 0 && A->r <= 1);
  else row = lb_set_rowout(A, B);
  out[0] = lb_set_out(&p, res, nres, row, op == 2 && B->cls == OC_CHAR ? lb_set_numcls(A, A) : op == 2 && A->cls == OC_CHAR ? OC_CHAR : lb_set_numcls(A, B));
  if (nres == 0) { /* the shapes that Octave gives to an empty result */
    OV *o = out[0];
    if (op == 0) { o->r = 0; o->c = 1; }
    else if (op == 1 ? !sa.n || !sb.n : !sa.n && (B->cls == OC_CELL || A->r + A->c == 0)) o->r = o->c = 0;
    else if (op == 2 && !sa.n) { o->r = 0; o->c = 1; }
  }
  if (nout > 1) {
    if (op == 0) {
      /* union: ia/ib are disjoint in Octave -- a value present in both
       * A and B is indexed via ia only */
      oc_idx na = 0, nb = 0;
      OV *oa, *ob;
      for (i = 0; i < nres; i++) { if (ia[i] >= 0) na++; else if (ib[i] >= 0) nb++; }
      oa = lb_dmat(na, 1);
      ob = lb_dmat(nb, 1);
      na = nb = 0;
      for (i = 0; i < nres; i++) {
        if (ia[i] >= 0) oa->re[na++] = (double)(ia[i] + 1);
        else if (ib[i] >= 0) ob->re[nb++] = (double)(ib[i] + 1);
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
  free(key);
  lb_set_free(&sa);
  lb_set_free(&sb);
}
OCB(union) { OC_BI_PROLOGUE; lb_setop(0, "union", nin, in, nout, out); }
OCB(intersect) { OC_BI_PROLOGUE; lb_setop(1, "intersect", nin, in, nout, out); }
OCB(setdiff) {
  OC_BI_PROLOGUE;
  if (nin >= 2 && in[0]->cls == OC_DOUBLE && in[1]->cls == OC_SINGLE) {      /* compared in single, but the numbers of A stay as they are */
    OV *r[2] = {NULL, NULL};
    oc_idx k;
    lb_setop(2, "setdiff", nin, in, 2, r);
    out[0] = oc_convert(r[0], OC_DOUBLE);
    for (k = 0; k < oc_numel(out[0]) && k < oc_numel(r[1]); k++) out[0]->re[k] = in[0]->re[(oc_idx)r[1]->re[k] - 1];
    oc_unref(r[0]);
    if (nout > 1) out[1] = r[1]; else oc_unref(r[1]);
    return;
  }
  lb_setop(2, "setdiff", nin, in, nout, out);
  if (oc_isnumeric_cls(in[0]->cls) && out[0]->cls != in[0]->cls && oc_isnumeric_cls(out[0]->cls)) {      /* B does not matter */
    OV *t = oc_convert(out[0], in[0]->cls);
    oc_unref(out[0]);
    out[0] = t;
  }
}

OCB(ismember) {
  OV *a, *s;
  OC_BI_PROLOGUE;
  oc_nargchk("ismember", nin, 2, 3);
  if (nin >= 2 && oc_mixed_floats(in[0], in[1])) {      /* compared in single precision */
    OV *t[8];
    int k_;
    for (k_ = 0; k_ < nin && k_ < 8; k_++) t[k_] = k_ == 0 ? oc_like_single(in[0], in[1]) : k_ == 1 ? oc_like_single(in[1], in[0]) : in[k_];
    oc_bi_ismember(caps, nin, t, nout, out);
    oc_unref(t[0]);
    oc_unref(t[1]);
    return;
  }
  a = in[0];
  s = in[1];
  if (nin == 3 && lb_isopt(in[2], "rows")) {
    oc_idx i, j, k;
    OV *tf, *loc;
    if (a->c != s->c) oc_error("ismember: number of columns in A and S must match");
    tf = oc_alloc(OC_LOGICAL, a->r, 1);
    loc = lb_dmat(a->r, 1);
    for (i = 0; i < a->r; i++)
      for (j = 0; j < s->r; j++) {
        int eq = 1;
        for (k = 0; k < a->c && eq; k++) eq = a->re[i + k * a->r] == s->re[j + k * s->r];
        if (eq) { tf->re[i] = 1; loc->re[i] = (double)(j + 1); } /* last occurrence (Octave) */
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
      for (k = 0; k < ns; k++) if (strcmp(as, ss[k]) == 0) l = (double)(k + 1);
      out[0] = oc_logical(l > 0);
      if (nout > 1) out[1] = oc_scalar(l);
      free(as);
    } else if (a->cls == OC_CELL) {
      oc_idx na = oc_numel(a), *perm = (oc_idx *)oc_malloc((size_t)(ns > 0 ? ns : 1) * sizeof(oc_idx));
      OV *tf = oc_alloc(OC_LOGICAL, a->r, a->c), *loc = lb_dmat(a->r, a->c);
      lb_strctx sc;
      sc.s = ss;
      sc.desc = 0;
      for (k = 0; k < ns; k++) perm[k] = k;
      if (na > 1) lb_msort(perm, ns, lb_strcmp_ctx, &sc);
      for (i = 0; i < na; i++) {
        char *as;
        if (a->cell[i]->cls != OC_CHAR) continue;
        as = oc_to_cstr(a->cell[i]);
        if (na == 1) {
          for (k = 0; k < ns; k++) if (strcmp(as, ss[k]) == 0) { tf->re[i] = 1; loc->re[i] = (double)(k + 1); }
        } else { /* the last one <= as; the stable sort leaves equal ones in their order */
          oc_idx lo = 0, hi = ns;
          while (lo < hi) {
            oc_idx mid = (lo + hi) / 2;
            if (strcmp(ss[perm[mid]], as) > 0) hi = mid;
            else lo = mid + 1;
          }
          if (lo > 0 && strcmp(ss[perm[lo - 1]], as) == 0) { tf->re[i] = 1; loc->re[i] = (double)(perm[lo - 1] + 1); }
        }
        free(as);
      }
      free(perm);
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
    OV *tf = oc_alloc(OC_LOGICAL, a->r, a->c), *loc = lb_dmat(a->r, a->c);
    perm = (oc_idx *)oc_malloc((size_t)(ns > 0 ? ns : 1) * sizeof(oc_idx));
    lb_dorder(s->re, perm, ns);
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
      /* lo-1 is the last element <= v in sorted order; the sort is stable, so among equal ones it is also the last
       * in S, which Octave reports */
      if (lo > 0 && s->re[perm[lo - 1]] == v) {
        oc_idx best = perm[lo - 1];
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

/* Zero-based cell number of every row of SUBS (a matrix with one column per dimension, or a cell array of index
 * vectors); the size of the result goes to DIMS, grown from what SZ asks for. */
static oc_idx *lb_accum_cells(const OV *subs, const OV *sz, oc_idx *pns, int *pnd, oc_idx *dims) {
  const double *col[OC_MAXDIMS];
  oc_idx ns, k, stride = 1, *at;
  int nc, d;
  if (subs->cls == OC_CELL) {
    nc = (int)oc_numel(subs);
    if (nc < 2 || oc_numel(subs) > OC_MAXDIMS) oc_error("accumarray: SUBS must be a matrix or a cell array of index vectors");
    ns = oc_numel(subs->cell[0]);
    for (d = 0; d < nc; d++) {
      const OV *v = subs->cell[d];
      lb_req_num(v, "accumarray");
      if (v->sp || oc_numel(v) != ns) oc_error("accumarray: all index vectors in SUBS must have the same length");
      col[d] = v->re;
    }
  } else {
    lb_req_num(subs, "accumarray");
    if (subs->c > OC_MAXDIMS) oc_error("accumarray: dimension mismatch");
    nc = subs->c > 0 ? (int)subs->c : 1;
    ns = subs->r;
    for (d = 0; d < nc; d++) col[d] = subs->re + d * ns;
  }
  for (d = 0; d < OC_MAXDIMS; d++) dims[d] = d < nc ? 0 : 1;
  *pnd = nc < 2 ? 2 : nc;
  for (d = 0; d < nc; d++)
    for (k = 0; k < ns; k++) {
      double v = col[d][k];
      if (!(v >= 1) || (v < 9e15 && v != (double)(oc_idx)v)) oc_error("accumarray: indices must be positive integers");
      if (v >= 9e15) oc_error("out of memory or dimension too large for Octave's index type");
      if ((oc_idx)v > dims[d]) dims[d] = (oc_idx)v;
    }
  if (sz && !oc_isempty(sz)) {
    oc_idx nsz = oc_numel(sz);
    int row = 0;
    if (nsz < 2) oc_error("accumarray: needs at least 2 dimensions");
    if (nc == 1) row = nsz == 2 && sz->re[0] == 1;
    else if (nsz != nc) oc_error("accumarray: dimensions mismatch");
    if (nc == 1 && nsz != 2) oc_error("accumarray: dimensions mismatch");
    if (row && sz->re[1] >= dims[0]) { dims[1] = (oc_idx)sz->re[1]; dims[0] = 1; }
    else
      for (d = 0; d < nc; d++) {
        if (!(sz->re[d] >= dims[d])) oc_error("accumarray: index out of range");
        dims[d] = (oc_idx)sz->re[d];
      }
    if (nc == 1 && !row) {
      if (sz->re[1] != 1) {      /* a matrix filled down its columns */
        if (!(sz->re[1] >= 0)) oc_error("accumarray: index out of range");
        dims[1] = (oc_idx)sz->re[1];
      }
    }
  }
  at = (oc_idx *)oc_calloc((size_t)(ns > 0 ? ns : 1), sizeof(oc_idx));
  for (d = 0; d < nc; d++) {
    for (k = 0; k < ns; k++) at[k] += ((oc_idx)col[d][k] - 1) * stride;
    if (dims[d] > 0 && stride > INT64_MAX / dims[d]) oc_error("out of memory or dimension too large for Octave's index type");
    stride *= dims[d];
  }
  *pns = ns;
  return at;
}

static OV *lb_accum_out(int cls, int cplx, int nd, const oc_idx *dims) {
  OV *o = oc_alloc_nd((oc_class)cls, nd, dims);
  if (cplx) {
    OV *z = oc_alloc_cplx((oc_class)cls, o->r, o->c);
    oc_copy_dims(z, o);
    oc_unref(o);
    o = z;
  }
  return o;
}

OCB(accumarray) {
  OV *vals, *o, *fn = NULL;
  oc_idx ns, k, cells, nv, dims[OC_MAXDIMS], *at;
  int nd, cls, isfill = 0, how = 0;      /* how: 0 sum, 1 max, 2 min, 3 any other function */
  double fill = 0;
  char *touched;
  OC_BI_PROLOGUE;
  oc_nargchk("accumarray", nin, 2, 6);
  vals = in[1];
  lb_req_num(vals, "accumarray");
  if (nin > 3 && !oc_isempty(in[3])) {
    fn = in[3];
    if (fn->cls != OC_FUNC) oc_error("accumarray: FCN must be a function handle");
    how = fn->f->fn == oc_bi_sum ? 0 : fn->f->fn == oc_bi_max ? 1 : fn->f->fn == oc_bi_min ? 2 : 3;
    if (vals->im && how) how = 3;
  }
  at = lb_accum_cells(in[0], nin > 2 ? in[2] : NULL, &ns, &nd, dims);
  nv = oc_numel(vals);
  if (nv != 1 && nv != ns) oc_error("accumarray: dimension mismatch");
  if (nin > 4 && !oc_isempty(in[4]) && in[4]->cls != OC_CELL) { fill = lb_scal(in[4], "accumarray"); isfill = fill != 0; }
  cls = vals->cls == OC_SINGLE || (how && oc_isint_cls(vals->cls)) ? vals->cls : OC_DOUBLE;
  if (how < 3 && vals->cls == OC_CHAR) oc_error("accumarray: wrong type argument 'string'");
  if (how == 3) {
    /* group the values by cell, keeping their order, and let cellfun apply the function and join the results */
    oc_idx *start, *next, *list, used = 0, c;
    OV *groups, *res = NULL, *cin[2];
    o = oc_alloc_nd(OC_DOUBLE, nd, dims);      /* also checks the size */
    cells = oc_numel(o);
    start = (oc_idx *)oc_calloc((size_t)cells + 2, sizeof(oc_idx));
    for (k = 0; k < ns; k++) start[at[k] + 1]++;
    for (c = 0; c < cells; c++) { used += start[c + 1] > 0; start[c + 1] += start[c]; }
    next = (oc_idx *)oc_malloc(((size_t)cells + 1) * sizeof(oc_idx));
    memcpy(next, start, ((size_t)cells + 1) * sizeof(oc_idx));
    list = (oc_idx *)oc_malloc((size_t)(ns > 0 ? ns : 1) * sizeof(oc_idx));
    for (k = 0; k < ns; k++) list[next[at[k]]++] = nv == 1 ? 0 : k;
    groups = oc_cell_new(used, 1);
    for (c = 0, used = 0; c < cells; c++) {
      oc_idx cnt = start[c + 1] - start[c];
      OV *g;
      if (!cnt) continue;
      g = vals->im ? oc_alloc_cplx((oc_class)vals->cls, cnt, 1) : oc_alloc((oc_class)vals->cls, cnt, 1);
      for (k = 0; k < cnt; k++) {
        g->re[k] = vals->re[list[start[c] + k]];
        if (g->im) g->im[k] = vals->im[list[start[c] + k]];
      }
      oc_set(&groups->cell[used++], g);
    }
    free(next);
    free(list);
    free(at);
    if (used > 0) {
      cin[0] = fn;
      cin[1] = groups;
      oc_bi_cellfun(NULL, 2, cin, 1, &res);
      if (res->cls == OC_CELL) {
        oc_unref(o);
        o = oc_cell_new(cells, 1);
        for (c = 0, k = 0; c < cells; c++) if (start[c + 1] > start[c]) oc_set(&o->cell[c], oc_ref(res->cell[k++]));
        oc_set_dims(o, nd, dims);
      } else {
        oc_unref(o);
        o = lb_accum_out(res->cls, res->im != NULL, nd, dims);
        for (c = 0, k = 0; c < cells; c++) {
          if (start[c + 1] == start[c]) { if (isfill) o->re[c] = oc_saturate(o->cls, fill); continue; }
          o->re[c] = res->re[k];
          if (o->im) o->im[c] = res->im[k];
          k++;
        }
      }
      oc_unref(res);
    } else if (isfill) for (c = 0; c < cells; c++) o->re[c] = fill;
    free(start);
    oc_unref(groups);
  } else {
    const double *v = vals->re;
    const int step = nv != 1;
    o = lb_accum_out(cls, vals->im != NULL, nd, dims);
    cells = oc_numel(o);
    if (how == 0) {
      if (cls == OC_DOUBLE) for (k = 0; k < ns; k++) o->re[at[k]] += v[step ? k : 0];
      else for (k = 0; k < ns; k++) o->re[at[k]] = oc_saturate(cls, o->re[at[k]] + v[step ? k : 0]);
      if (o->im) for (k = 0; k < ns; k++) o->im[at[k]] = oc_saturate(cls, o->im[at[k]] + vals->im[step ? k : 0]);
    }
    if (how || isfill) {
      touched = (char *)oc_calloc((size_t)(cells > 0 ? cells : 1), 1);
      for (k = 0; k < ns; k++) {
        const oc_idx c = at[k];
        if (how) {
          const double x = v[step ? k : 0], y = o->re[c];
          if (!touched[c] || isnan(y) || (how == 1 ? x > y : x < y)) o->re[c] = x;
        }
        touched[c] = 1;
      }
      /* with @max and @min Octave marks the cells of a matrix without values with NaN, whatever FILLVAL says */
      if (how && ns > 0 && nd == 2 && !oc_isint_cls(cls)) fill = NAN;
      for (k = 0; k < cells; k++) if (!touched[k]) o->re[k] = oc_saturate(cls, fill);
      free(touched);
    }
    free(at);
    if (o->im) oc_narrow(o);
  }
  if (nin > 5 && !oc_isempty(in[5]) && oc_to_double(in[5], "accumarray") != 0 && nd == 2 && dims[0] > 0 && dims[1] > 0) {
    OV *sp = oc_sp_from_dense(o);
    oc_unref(o);
    o = sp;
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
  if (nin > 2) {
    dim = lb_getdim(in[2], "diff");
    if (dim > oc_ndims(x)) oc_error("diff: DIM must be a valid dimension");
  }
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
  if (nin <= 2) dim = lb_defdim(x);
  cur = oc_ref(x);
  if (cur->cls == OC_LOGICAL || cur->cls == OC_CHAR) { OV *t2 = oc_convert(cur, OC_DOUBLE); oc_unref(cur); cur = t2; }
  for (t = 0; t < k; t++) {
    OV *nx;
    if (dim > 2) oc_error("diff: DIM must be a valid dimension");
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
    if (!a->im && !b->im) { /* the kernel of the matrix product, so that a * b' gives the same digits */
      if (oc_isint_cls(a->cls) || oc_isint_cls(b->cls)) { /* the products are clipped to the integer class, the sum is not */
        const int cls = oc_isint_cls(a->cls) ? a->cls : b->cls;
        for (k = 0; k < n; k++) s += oc_saturate(cls, a->re[k] * b->re[k]);
      } else if (n) s = oc_ddot(n, a->re, b->re);
      out[0] = oc_scalar(s);
      if (a->cls == OC_SINGLE || b->cls == OC_SINGLE) { o = oc_convert(out[0], OC_SINGLE); oc_unref(out[0]); out[0] = o; }
      return;
    }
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
    if (dim == 1 && !a->im && !b->im && a->cls == OC_DOUBLE && b->cls == OC_DOUBLE && a->r > 0 && oc_ndims(a) == 2 && oc_ndims(b) == 2) {
      oc_idx c;
      out[0] = oc_alloc(OC_DOUBLE, 1, a->c);
      for (c = 0; c < a->c; c++) out[0]->re[c] = oc_ddot(a->r, a->re + c * a->r, b->re + c * a->r);
      return;
    }
    ca = oc_unary(OC_OP_CTRANSPOSE, a);
    {
      OV *cc = oc_unary(OC_OP_TRANSPOSE, ca); /* conj(a) */
      oc_unref(ca);
      ca = cc;
    }
    p = oc_binary(OC_OP_EMUL, ca, b);
    oc_unref(ca);
    o = lb_reduce("dot", p, LB_SUM, dim, 1, 1, 0);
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
static oc_idx lb_getrf(double *A, oc_idx m, oc_idx n, oc_idx *piv);
/* solve A X = B in place for nb right-hand sides using LU factors (square n) */
static void lb_getrs(const double *LU, oc_idx n, const oc_idx *piv, double *B, oc_idx nb);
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

/* ------------------------------------------------------------------ */
/* LU factorisation and solve with the rounding of Octave's LAPACK: the  */
/* reference recursive DGETRF2 / DGETRS over OpenBLAS's DGEMM, DTRSM,    */
/* DSCAL and IDAMAX kernels (FMA accumulation; TRSM in blocks of the     */
/* DGEMM M-unroll: 16 with AVX-512, else 4). Exact to the bit against    */
/* Octave on an AVX-512 machine for n <= 31, verified case by case.      */
/* ------------------------------------------------------------------ */
static oc_idx lb_trsm_um(void) { return oc_cpu_level() == 2 ? 16 : 4; }
/* Above this order the factorisation takes its fused arithmetic from oc_dgemm; at or below it, a CPU without
   fused multiply-add still gets Octave's rounding, through the C library's fma. */
#define LB_LU_EXACT 31
static int lb_lu_fast(oc_idx n) { return n > LB_LU_EXACT || oc_gemm_fused(); }
/* C (m x n) -= A (m x k) * B (k x n) */
static void lb_lu_gemm(int fast, oc_idx m, oc_idx n, oc_idx k, const double *A, oc_idx lda, const double *B, oc_idx ldb,
                       double *C, oc_idx ldc) {
  oc_idx i, j, l;
  if (fast) {
    oc_dgemm(m, n, k, -1.0, A, lda, B, ldb, C, ldc);
    return;
  }
  for (j = 0; j < n; j++)
    for (i = 0; i < m; i++) {
      double acc = 0;
      for (l = 0; l < k; l++) acc = fma(A[i + l * lda], B[l + j * ldb], acc);
      C[i + j * ldc] = C[i + j * ldc] - acc;
    }
}
/* y -= x * a */
static void lb_lu_axpy(int fast, oc_idx n, double a, const double *x, double *y) {
  oc_idx i;
  if (fast) oc_daxpy(n, -a, x, y);
  else
    for (i = 0; i < n; i++) y[i] = fma(-a, x[i], y[i]);
}
/* X := L^-1 X for nb columns, L unit lower (leading dimensions ld, ldx): blocks top-down, each updated by the
   GEMM of the rows already solved, then solved forward */
static void lb_lu_trsm_l_block(int fast, const double *L, oc_idx ld, double *X, oc_idx ldx, oc_idx nb, oc_idx r0, oc_idx sz) {
  oc_idx i, c;
  if (r0 > 0) lb_lu_gemm(fast, sz, nb, r0, L + r0, ld, X, ldx, X + r0, ldx);
  for (c = 0; c < nb; c++) {
    double *x = X + c * ldx;
    for (i = r0; i + 1 < r0 + sz; i++) lb_lu_axpy(fast, r0 + sz - i - 1, x[i], L + i + 1 + i * ld, x + i + 1);
  }
}
/* where to halve a large triangle, so that most of the work is one big product; a multiple of 64 keeps the blocks aligned */
#define LB_TRSM_HALF(m) (((m) / 2 + 63) & ~(oc_idx)63)
static void lb_lu_trsm_l(int fast, const double *L, oc_idx ld, oc_idx m, double *X, oc_idx ldx, oc_idx nb) {
  oc_idx um = lb_trsm_um(), r0 = 0, sz, q;
  if (m > 64) {
    oc_idx h = LB_TRSM_HALF(m);
    lb_lu_trsm_l(fast, L, ld, h, X, ldx, nb);
    lb_lu_gemm(fast, m - h, nb, h, L + h, ld, X, ldx, X + h, ldx);
    lb_lu_trsm_l(fast, L + h + h * ld, ld, m - h, X + h, ldx, nb);
    return;
  }
  for (q = 0; q < m / um; q++, r0 += um) lb_lu_trsm_l_block(fast, L, ld, X, ldx, nb, r0, um);
  for (sz = um >> 1; sz > 0; sz >>= 1)
    if (m & sz) {
      lb_lu_trsm_l_block(fast, L, ld, X, ldx, nb, r0, sz);
      r0 += sz;
    }
}
/* X := U^-1 X, U upper (diagonal multiplied by its reciprocal, as OpenBLAS packs it): blocks bottom-up */
static void lb_lu_trsm_u_block(int fast, const double *U, oc_idx ld, oc_idx m, double *X, oc_idx ldx, oc_idx nb, oc_idx r0,
                               oc_idx sz) {
  oc_idx i, c, r1 = r0 + sz;
  if (r1 < m) lb_lu_gemm(fast, sz, nb, m - r1, U + r0 + r1 * ld, ld, X + r1, ldx, X + r0, ldx);
  for (c = 0; c < nb; c++) {
    double *x = X + c * ldx;
    for (i = r1; i-- > r0;) {
      x[i] = x[i] * (1.0 / U[i + i * ld]);
      lb_lu_axpy(fast, i - r0, x[i], U + r0 + i * ld, x + r0);
    }
  }
}
static void lb_lu_trsm_u(int fast, const double *U, oc_idx ld, oc_idx m, double *X, oc_idx ldx, oc_idx nb) {
  oc_idx um = lb_trsm_um(), sz, q, top = m & ~(um - 1);
  if (m > 64) {
    oc_idx h = LB_TRSM_HALF(m);
    lb_lu_trsm_u(fast, U + h + h * ld, ld, m - h, X + h, ldx, nb);
    lb_lu_gemm(fast, h, nb, m - h, U + h * ld, ld, X + h, ldx, X, ldx);
    lb_lu_trsm_u(fast, U, ld, h, X, ldx, nb);
    return;
  }
  for (sz = 1; sz < um; sz <<= 1)
    if (m & sz) lb_lu_trsm_u_block(fast, U, ld, m, X, ldx, nb, (m & ~(sz - 1)) - sz, sz);
  for (q = 1; q <= m / um; q++) lb_lu_trsm_u_block(fast, U, ld, m, X, ldx, nb, top - um * q, um);
}
static void lb_lu_swaprows(double *a, oc_idx ld, oc_idx c0, oc_idx c1, oc_idx r, oc_idx p) {
  oc_idx j;
  for (j = c0; j < c1; j++) {
    double t = a[r + j * ld];
    a[r + j * ld] = a[p + j * ld];
    a[p + j * ld] = t;
  }
}
/* DGETRF2 on the m x n matrix at a; piv[k] (0-based, relative) is the row swapped with row k.
   Returns INFO (0, or the 1-based index of the first zero pivot). */
static oc_idx lb_lu_getrf2(int fast, double *a, oc_idx ld, oc_idx m, oc_idx n, oc_idx *piv) {
  oc_idx i, k, n1, n2, mn, info, iinfo;
  if (m == 0 || n == 0) return 0;
  if (m == 1) {
    piv[0] = 0;
    return a[0] == 0 ? 1 : 0;
  }
  if (n == 1) {
    oc_idx p = 0;
    double mx = fabs(a[0]);
    for (i = 1; i < m; i++)
      if (fabs(a[i]) > mx) { mx = fabs(a[i]); p = i; }
    piv[0] = p;
    if (a[p] == 0) return 1;
    if (p != 0) { double t = a[0]; a[0] = a[p]; a[p] = t; }
    if (fabs(a[0]) >= DBL_MIN) {
      double r = 1.0 / a[0];
      for (i = 1; i < m; i++) a[i] = a[i] * r;
    } else
      for (i = 1; i < m; i++) a[i] = a[i] / a[0];
    return 0;
  }
  mn = m < n ? m : n;
  n1 = mn / 2;
  n2 = n - n1;
  info = lb_lu_getrf2(fast, a, ld, m, n1, piv);
  for (k = 0; k < n1; k++)
    if (piv[k] != k) lb_lu_swaprows(a, ld, n1, n, k, piv[k]);
  lb_lu_trsm_l(fast, a, ld, n1, a + n1 * ld, ld, n2);
  lb_lu_gemm(fast, m - n1, n2, n1, a + n1, ld, a + n1 * ld, ld, a + n1 + n1 * ld, ld);
  iinfo = lb_lu_getrf2(fast, a + n1 + n1 * ld, ld, m - n1, n2, piv + n1);
  if (info == 0 && iinfo > 0) info = iinfo + n1;
  for (k = n1; k < mn; k++) {
    piv[k] += n1;
    if (piv[k] != k) lb_lu_swaprows(a, ld, 0, n1, k, piv[k]);
  }
  return info;
}
static oc_idx lb_getrf(double *A, oc_idx m, oc_idx n, oc_idx *piv) {
  return lb_lu_getrf2(lb_lu_fast(m > n ? m : n), A, m, m, n, piv);
}
static void lb_getrs(const double *LU, oc_idx n, const oc_idx *piv, double *B, oc_idx nb) {
  oc_idx i, c;
  int fast = lb_lu_fast(n);
  for (c = 0; c < nb; c++) {
    double *b = B + c * n;
    for (i = 0; i < n; i++)
      if (piv[i] != i) { double t = b[i]; b[i] = b[piv[i]]; b[piv[i]] = t; }
  }
  lb_lu_trsm_l(fast, LU, n, n, B, n, nb);
  lb_lu_trsm_u(fast, LU, n, n, B, n, nb);
}
oc_idx oc_lu_getrf(double *a, oc_idx n, oc_idx *piv) { return lb_getrf(a, n, n, piv); }
void oc_lu_getrs(const double *lu, oc_idx n, const oc_idx *piv, double *b) { lb_getrs(lu, n, piv, b, 1); }

/* Triangular solve in reference-BLAS dtrsv operation order (column storage, leading dim n). */
static void lb_trsv(const double *T, oc_idx n, int upper, int trans, int unit, double *x) {
  oc_idx i, j;
  if (!trans) {
    if (upper) {
      for (j = n - 1; j >= 0; j--)
        if (x[j] != 0) {
          double t;
          if (!unit) x[j] /= LB_A(T, n, j, j);
          t = x[j];
          for (i = j - 1; i >= 0; i--) x[i] -= t * LB_A(T, n, i, j);
        }
    } else {
      for (j = 0; j < n; j++)
        if (x[j] != 0) {
          double t;
          if (!unit) x[j] /= LB_A(T, n, j, j);
          t = x[j];
          for (i = j + 1; i < n; i++) x[i] -= t * LB_A(T, n, i, j);
        }
    }
  } else {
    if (upper) {
      for (j = 0; j < n; j++) {
        double t = x[j];
        for (i = 0; i < j; i++) t -= LB_A(T, n, i, j) * x[i];
        if (!unit) t /= LB_A(T, n, j, j);
        x[j] = t;
      }
    } else {
      for (j = n - 1; j >= 0; j--) {
        double t = x[j];
        for (i = n - 1; i > j; i--) t -= LB_A(T, n, i, j) * x[i];
        if (!unit) t /= LB_A(T, n, j, j);
        x[j] = t;
      }
    }
  }
}

/* LAPACK dlacn2: estimate the 1-norm of inv(M), where solve(ctx, x, 0) overwrites x with
 * inv(M) x and solve(ctx, x, 1) with inv(M)' x. Same iteration and tie rules as dlacn2. */
typedef void (*lb_solve_fn)(const void *ctx, oc_idx n, double *x, int trans);
static double lb_asum(const double *v, oc_idx n) {
  double s = 0;
  oc_idx i;
  for (i = 0; i < n; i++) s += fabs(v[i]);
  return s;
}
static oc_idx lb_iamax(const double *v, oc_idx n) {
  oc_idx i, k = 0;
  double m = fabs(v[0]);
  for (i = 1; i < n; i++) if (fabs(v[i]) > m) { m = fabs(v[i]); k = i; }
  return k;
}
static double lb_lacn2(oc_idx n, lb_solve_fn solve, const void *ctx) {
  double *x = (double *)oc_malloc((size_t)n * sizeof(double)), est, estold, altsgn = 1, temp;
  int *isgn = (int *)oc_malloc((size_t)n * sizeof(int));
  oc_idx i, j = 0, jlast, iter;
#define LB_ASUM(v) lb_asum(v, n)
#define LB_IAMAX(v) lb_iamax(v, n)
  for (i = 0; i < n; i++) x[i] = 1.0 / (double)n;
  solve(ctx, n, x, 0);
  if (n == 1) { est = fabs(x[0]); goto done; }
  est = LB_ASUM(x);
  for (i = 0; i < n; i++) { x[i] = x[i] >= 0 ? 1.0 : -1.0; isgn[i] = (int)x[i]; }
  solve(ctx, n, x, 1);
  j = LB_IAMAX(x);
  iter = 2;
  for (;;) {
    int same = 1;
    for (i = 0; i < n; i++) x[i] = 0;
    x[j] = 1;
    solve(ctx, n, x, 0);
    estold = est;
    est = LB_ASUM(x);
    for (i = 0; i < n; i++) if ((x[i] >= 0 ? 1 : -1) != isgn[i]) { same = 0; break; }
    if (same || est <= estold) break;
    for (i = 0; i < n; i++) { x[i] = x[i] >= 0 ? 1.0 : -1.0; isgn[i] = (int)x[i]; }
    solve(ctx, n, x, 1);
    jlast = j;
    j = LB_IAMAX(x);
    if (x[jlast] != fabs(x[j]) && iter < 5) { iter++; continue; }
    break;
  }
  for (i = 0; i < n; i++) { x[i] = altsgn * (1.0 + (double)i / (double)(n - 1)); altsgn = -altsgn; }
  solve(ctx, n, x, 0);
  temp = 2.0 * (LB_ASUM(x) / (double)(3 * n));
  if (temp > est) est = temp;
#undef LB_ASUM
#undef LB_IAMAX
done:
  free(x);
  free(isgn);
  return est;
}

/* dgecon: M = L U from dgetrf (pivots do not change the 1-norm, so they are not applied) */
static void lb_solve_lu_np(const void *ctx, oc_idx n, double *x, int trans) {
  const double *LU = (const double *)ctx;
  if (!trans) { lb_trsv(LU, n, 0, 0, 1, x); lb_trsv(LU, n, 1, 0, 0, x); }
  else { lb_trsv(LU, n, 1, 1, 0, x); lb_trsv(LU, n, 0, 1, 1, x); }
}
/* dpocon, lower: M = L L' */
static void lb_solve_llt(const void *ctx, oc_idx n, double *x, int trans) {
  const double *L = (const double *)ctx;
  (void)trans;
  lb_trsv(L, n, 0, 0, 0, x);
  lb_trsv(L, n, 0, 1, 0, x);
}
typedef struct { const double *T; int upper; } lb_tri_ctx;
static void lb_solve_tri(const void *ctx, oc_idx n, double *x, int trans) {
  const lb_tri_ctx *c = (const lb_tri_ctx *)ctx;
  lb_trsv(c->T, n, c->upper, trans, 0, x);
}

/* rcond of A = P L U (LAPACK dgecon); piv is unused (see lb_solve_lu_np) */
static double lb_rcond_lu(const double *LU, oc_idx n, const oc_idx *piv, double anorm) {
  double ainv;
  oc_idx i;
  (void)piv;
  if (n == 0) return 1;
  if (anorm == 0) return 0;
  if (isnan(anorm)) return anorm;
  if (anorm > DBL_MAX) return 0;
  for (i = 0; i < n; i++) if (LB_A(LU, n, i, i) == 0) return 0;
  ainv = lb_lacn2(n, lb_solve_lu_np, LU);
  if (ainv == 0) return 0;
  return (1.0 / ainv) / anorm;
}
/* rcond of A = L L' (LAPACK dpocon with uplo 'L') */
static double lb_rcond_chol(const double *L, oc_idx n, double anorm) {
  double ainv;
  if (n == 0) return 1;
  if (anorm == 0) return 0;
  if (isnan(anorm)) return anorm;
  ainv = lb_lacn2(n, lb_solve_llt, L);
  if (ainv == 0) return 0;
  return (1.0 / ainv) / anorm;
}
/* rcond of a triangular matrix (LAPACK dtrcon, 1-norm, non-unit) */
static double lb_rcond_tri(const double *T, oc_idx n, int upper) {
  lb_tri_ctx c;
  double anorm = 0, ainv;
  oc_idx i, j;
  if (n == 0) return 1;
  for (j = 0; j < n; j++) {
    double s = 0;
    for (i = upper ? 0 : j; i <= (upper ? j : n - 1); i++) s += fabs(LB_A(T, n, i, j));
    if (anorm < s || isnan(s)) anorm = s;
  }
  if (!(anorm > 0)) return 0;
  c.T = T;
  c.upper = upper;
  ainv = lb_lacn2(n, lb_solve_tri, &c);
  if (ainv == 0) return 0;
  return (1.0 / anorm) / ainv;
}

static void lb_warn_singular(double rc) {
  if (rc == 0 || isnan(rc)) oc_warning_id("Octave:singular-matrix", "matrix singular to machine precision");
  else oc_warning_id("Octave:nearly-singular-matrix", "matrix singular to machine precision, rcond = %g", rc);
}

/* SVD for any shape: U (m x uc), s (min(m,n)), V (n x vc); see oc_dgesvd */
static void lb_svd_full(const double *A, oc_idx m, oc_idx n, oc_idx uc, oc_idx vc, double **U, double **s, double **V) {
  oc_idx k = m < n ? m : n;
  *s = (double *)oc_malloc((size_t)(k > 0 ? k : 1) * sizeof(double));
  *U = (double *)oc_malloc((size_t)(m * uc > 0 ? m * uc : 1) * sizeof(double));
  *V = (double *)oc_malloc((size_t)(n * vc > 0 ? n * vc : 1) * sizeof(double));
  oc_dgesvd(A, m, n, *s, *U, uc, *V, vc);
}
static void lb_svd_thin(const double *A, oc_idx m, oc_idx n, double **U, double **s, double **V) {
  oc_idx k = m < n ? m : n;
  lb_svd_full(A, m, n, k, k, U, s, V);
}
/* the singular values alone */
static double *lb_svd_vals(const double *A, oc_idx m, oc_idx n) {
  oc_idx k = m < n ? m : n;
  double *s = (double *)oc_malloc((size_t)(k > 0 ? k : 1) * sizeof(double));
  oc_dgesvd(A, m, n, s, NULL, 0, NULL, 0);
  return s;
}
/* X (n x nb) += V(:,1:r) * diag(1 ./ s(1:r)) * U(:,1:r)' * B; B == NULL stands for the identity (nb = m) */
static void lb_svd_apply(const double *U, oc_idx m, const double *s, const double *V, oc_idx n, oc_idx r, const double *B, oc_idx nb,
                         double *X) {
  double *T = (double *)oc_calloc((size_t)(r * nb) + 1, sizeof(double));
  oc_idx i, c;
  if (B) for (c = 0; c < nb; c++) oc_dgemv_t(m, r, 1.0, U, m, B + c * m, T + c * r);
  else for (c = 0; c < nb; c++) for (i = 0; i < r; i++) T[i + c * r] = U[c + i * m];
  for (c = 0; c < nb; c++) for (i = 0; i < r; i++) T[i + c * r] /= s[i];
  oc_dgemm(n, nb, r, 1.0, V, n, T, r, X, n);
  free(T);
}

/* minimum-norm least squares solution X = pinv(A) * B with tolerance tol (<0: eps*s1) */
static double *lb_lstsq(const double *A, oc_idx m, oc_idx n, const double *B, oc_idx nb, double tol, oc_idx *rank) {
  double *U, *s, *V, *X;
  oc_idx k = m < n ? m : n, i, r = 0;
  X = (double *)oc_calloc((size_t)(n * nb > 0 ? n * nb : 1), sizeof(double));
  if (k == 0) { if (rank) *rank = 0; return X; }
  lb_svd_thin(A, m, n, &U, &s, &V);
  if (tol < 0) tol = DBL_EPSILON * s[0];
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  lb_svd_apply(U, m, s, V, n, r, B, nb, X);
  if (rank) *rank = r;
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
    lb_getrs(LU, n, piv, X, nb);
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

static int lb_allfinite(const OV *x) {
  oc_idx i, n = oc_numel(x);
  for (i = 0; i < n; i++)
    if (!isfinite(x->re[i]) || (x->im && !isfinite(x->im[i]))) return 0;
  return 1;
}

/* a' * b (or a.' * b); two vectors need no transposed copy. x' * x adds in a single running sum per block, as the
   symmetric product of BLAS does. */
OV *oc_tmul(int op, OV *a, OV *b) {
  OV *t, *r;
  if (a->cls == OC_DOUBLE && b->cls == OC_DOUBLE && !a->im && !b->im && !a->sp && !b->sp && a->c == 1 && b->c == 1 && a->r == b->r &&
      a->r > 1) {
    oc_idx n = a->r, p, k;
    double s = 0;
    if (a != b) return oc_scalar(oc_ddot(n, a->re, b->re));
    for (p = 0; p < n; p += k) {
      k = n - p;
      k = k >= 768 ? 384 : k > 384 ? (k + 1) / 2 : k;
      s += oc_dsumsq(k, a->re + p);
    }
    return oc_scalar(s);
  }
  t = oc_unary(op, a);
  r = oc_binary(OC_OP_MUL, t, b);
  oc_unref(t);
  return r;
}
OV *oc_matmul(const OV *a, const OV *b) {
  oc_idx m, n, k;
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
  if (!cplx) oc_dgemm(m, n, k, 1.0, a->re, m, b->re, k, o->re, m);
  else {
    /* (ar + i ai)(br + i bi) as four real products. A missing imaginary part counts as zeros: they only
       matter against Inf or NaN, where 0 * x is NaN. */
    double *za = NULL, *zb = NULL;
    const double *ai = a->im, *bi = b->im;
    if (!ai && !lb_allfinite(b)) ai = za = (double *)oc_calloc((size_t)(m * k) + 1, sizeof(double));
    if (!bi && !lb_allfinite(a)) bi = zb = (double *)oc_calloc((size_t)(k * n) + 1, sizeof(double));
    oc_dgemm(m, n, k, 1.0, a->re, m, b->re, k, o->re, m);
    if (ai && bi) oc_dgemm(m, n, k, -1.0, ai, m, bi, k, o->re, m);
    if (bi) oc_dgemm(m, n, k, 1.0, a->re, m, bi, k, o->im, m);
    if (ai) oc_dgemm(m, n, k, 1.0, ai, m, b->re, k, o->im, m);
    free(za);
    free(zb);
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
  }
  lb_getrs(LU, n, piv, X, n);
  if (warn && rc < DBL_EPSILON) lb_warn_singular(rc);
  free(LU);
  free(piv);
  return lb_wrap(X, n, n, cls);
}

OV *oc_mpower(const OV *a, const OV *b) {
  double p;
  OV *base, *acc;
  oc_idx n, i, j;
  if (oc_numel(a) == 1 && oc_numel(b) == 1) return oc_binary(OC_OP_EPOW, (OV *)a, (OV *)b);
  if (oc_numel(b) != 1) oc_error("operator ^: exponent must be a scalar for matrix power (scalar ^ matrix is not implemented)");
  lb_req_num(a, "operator ^");
  if (a->r != a->c) oc_error("for x^y, only square matrix arguments are permitted and one argument must be scalar.  Use .^ for elementwise power.");
  p = b->re[0];
  if (p != floor(p) || lb_im(b, 0) != 0) {
    /* Fractional (or complex) powers are defined by Octave in general; this
     * runtime implements them for diagonal matrices, where the power acts
     * elementwise on the diagonal (principal branch). */
    int diag = 1, cplx = a->im != NULL;
    lb_cx pc = lb_c(b->re[0], lb_im(b, 0));
    OV *o;
    n = a->r;
    for (i = 0; i < n; i++)
      for (j = 0; j < n; j++)
        if (i != j && (a->re[i + j * n] != 0 || lb_im(a, i + j * n) != 0)) diag = 0;
    if (!diag) oc_error("operator ^: non-integer matrix power is not implemented for non-diagonal matrices");
    if (pc.im != 0) cplx = 1; /* complex exponent: result is complex even for a positive diagonal */
    if (!cplx)
      for (i = 0; i < n; i++) if (a->re[i + i * n] < 0) cplx = 1;
    o = cplx ? oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, n)
             : oc_alloc((oc_class)lb_lacls(a, NULL), n, n);
    for (i = 0; i < n; i++) {
      lb_cx z = lb_c(a->re[i + i * n], lb_im(a, i + i * n));
      lb_cx w;
      if (z.re == 0 && z.im == 0) {
        /* 0^p: Octave gives 0 for Re(p) > 0, Inf for real p < 0, and
         * NaN for complex p with Re(p) <= 0. exp(p*log(0)) would
         * produce NaN from 0 * -Inf in the imaginary part. */
        if (pc.re > 0) w = lb_c(0, 0);
        else if (pc.im == 0) w = lb_c(INFINITY, 0);
        else w = lb_c(NAN, NAN);
      } else {
        w = lb_cexp(lb_cmul(pc, lb_clog(z)));
      }
      o->re[i + i * n] = w.re;
      if (cplx) o->im[i + i * n] = w.im;
    }
    lb_fixcls(o);
    if (cplx) oc_narrow(o);
    return o;
  }
  n = a->r;
  if (p < 0) { base = oc_inv(a, 1); p = -p; }
  else base = oc_ref((OV *)a);
  acc = oc_alloc((oc_class)lb_lacls(a, NULL), n, n);
  for (i = 0; i < n; i++) acc->re[i + i * n] = 1;
  while (p > 0) {
    if (fmod(p, 2) == 1) {
      OV *t = oc_matmul(base, acc); /* this order gives the last digits of Octave */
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
  OV *a, *b = NULL;
  oc_idx n, i, j;
  double *wr, *wi, *V;
  int sym, anyc = 0, skip_norm = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("eig", nin, 1, 3);
  a = in[0];
  lb_req_num(a, "eig");
  if (nin > 1 && in[1]->cls != OC_CHAR) {
    b = in[1];
    lb_req_num(b, "eig");
  }
  if (a->r != a->c) oc_error("eig: argument must be a square matrix");
  if (b && (b->r != b->c || b->r != a->r))
    oc_error("eig: A and B must be square matrices of the same size");
  n = a->r;
  if (b) {
    int symA = 1, symB = 1, spd = 0;
    if (a->im || b->im) oc_error("eig: complex generalized eigenvalue problem is not supported");
    for (i = 0; i < n * n; i++)
      if (!isfinite(a->re[i]) || !isfinite(b->re[i]))
        oc_error("eig: input matrix must not contain Inf or NaN values");
    wr = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
    wi = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
    V = (double *)oc_calloc((size_t)(n * n > 0 ? n * n : 1), sizeof(double));
    if (n > 0) {
      for (j = 0; j < n && (symA || symB); j++) {
        for (i = j + 1; i < n; i++) {
          if (a->re[i + j * n] != a->re[j + i * n]) symA = 0;
          if (b->re[i + j * n] != b->re[j + i * n]) symB = 0;
        }
      }
      if (symA && symB) {
        double *L = (double *)oc_calloc((size_t)(n * n), sizeof(double));
        spd = 1;
        for (j = 0; j < n && spd; j++) {
          double s = b->re[j + j * n];
          oc_idx k;
          for (k = 0; k < j; k++) s -= L[j + k * n] * L[j + k * n];
          if (s <= 0.0 || !isfinite(s)) { spd = 0; break; }
          L[j + j * n] = sqrt(s);
          for (i = j + 1; i < n; i++) {
            double t = b->re[i + j * n];
            for (k = 0; k < j; k++) t -= L[i + k * n] * L[j + k * n];
            L[i + j * n] = t / L[j + j * n];
          }
        }
        if (spd) {
          /* Standard reduction: B = L*L', C = L\A/L' (symmetric), V = L'\U => V'*B*V = I */
          double *Y = (double *)oc_malloc(sizeof(double) * (size_t)(n * n));
          double *YT = (double *)oc_malloc(sizeof(double) * (size_t)(n * n));
          double *C = (double *)oc_malloc(sizeof(double) * (size_t)(n * n));
          memcpy(Y, a->re, sizeof(double) * (size_t)(n * n));
          for (j = 0; j < n; j++) lb_trsv(L, n, 0, 0, 0, Y + j * n);
          for (j = 0; j < n; j++)
            for (i = 0; i < n; i++) YT[i + j * n] = Y[j + i * n];
          for (j = 0; j < n; j++) lb_trsv(L, n, 0, 0, 0, YT + j * n);
          for (j = 0; j < n; j++)
            for (i = 0; i < n; i++) C[i + j * n] = 0.5 * (YT[j + i * n] + YT[i + j * n]);
          if (!lb_eig_real(C, n, wr, wi, V, &sym)) {
            free(C); free(YT); free(Y); free(L); free(wr); free(wi); free(V);
            oc_error("eig: QR iteration failed to converge");
          }
          for (j = 0; j < n; j++) lb_trsv(L, n, 0, 1, 0, V + j * n);
          skip_norm = 1;
          free(C);
          free(YT);
          free(Y);
        }
        free(L);
      }
      if (!spd) {
        /* General nonsingular B: solve M = B\A and compute standard eig(M). */
        double *LU = (double *)oc_malloc(sizeof(double) * (size_t)(n * n));
        double *M = (double *)oc_malloc(sizeof(double) * (size_t)(n * n));
        oc_idx *piv = (oc_idx *)oc_calloc((size_t)n, sizeof(oc_idx));
        oc_idx info;
        memcpy(LU, b->re, sizeof(double) * (size_t)(n * n));
        info = oc_lu_getrf(LU, n, piv);
        if (info != 0) {
          free(piv); free(M); free(LU); free(wr); free(wi); free(V);
          oc_error("eig: singular B matrix in generalized eigenvalue problem is not supported");
        }
        memcpy(M, a->re, sizeof(double) * (size_t)(n * n));
        for (j = 0; j < n; j++) oc_lu_getrs(LU, n, piv, M + j * n);
        if (!lb_eig_real(M, n, wr, wi, V, &sym)) {
          free(piv); free(M); free(LU); free(wr); free(wi); free(V);
          oc_error("eig: QR iteration failed to converge");
        }
        free(piv);
        free(M);
        free(LU);
      }
    }
    goto eig_pack_real;
  }
  if (a->im) {
    /* Complex matrices: analytic eigenvalues/vectors for 1x1 and 2x2 only;
     * larger complex matrices still need a complex eigensolver. */
    lb_cx lam[2];
    if (n > 2) oc_error("eig: complex matrices larger than 2x2 are not supported");
    if (n == 0) {
      if (nout <= 1) out[0] = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), 0, 1);
      else {
        out[0] = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), 0, 0);
        out[1] = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), 0, 0);
      }
      return;
    }
    if (n == 1) lam[0] = lb_c(a->re[0], a->im[0]);
    else {
      lb_cx A00 = lb_c(a->re[0], a->im[0]), A10 = lb_c(a->re[1], a->im[1]);
      lb_cx A01 = lb_c(a->re[n], a->im[n]), A11 = lb_c(a->re[n + 1], a->im[n + 1]);
      lb_cx tr = lb_cadd(A00, A11);
      lb_cx det = lb_csub(lb_cmul(A00, A11), lb_cmul(A01, A10));
      lb_cx disc = lb_csqrt(lb_csub(lb_cmul(tr, tr), lb_cmul(lb_c(4, 0), det)));
      lam[0] = lb_cdiv(lb_cadd(tr, disc), lb_c(2, 0));
      lam[1] = lb_cdiv(lb_csub(tr, disc), lb_c(2, 0));
    }
    if (nout <= 1) {
      OV *o = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, 1);
      for (i = 0; i < n; i++) { o->re[i] = lam[i].re; o->im[i] = lam[i].im; }
      lb_fixcls(o);
      out[0] = o;
    } else {
      OV *Vo = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, n);
      OV *D = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, n);
      for (j = 0; j < n; j++) {
        D->re[j + j * n] = lam[j].re;
        D->im[j + j * n] = lam[j].im;
        if (n == 1) { Vo->re[0] = 1; }
        else {
          lb_cx A00 = lb_c(a->re[0], a->im[0]), A10 = lb_c(a->re[1], a->im[1]);
          lb_cx A01 = lb_c(a->re[n], a->im[n]), A11 = lb_c(a->re[n + 1], a->im[n + 1]);
          /* null vector of A - lam*I: try (-b, a-lam) then (d-lam, -c) */
          lb_cx v1 = lb_c(-A01.re, -A01.im), v2 = lb_csub(A00, lam[j]);
          lb_cx w1 = lb_csub(A11, lam[j]), w2 = lb_c(-A10.re, -A10.im);
          double n1 = lb_cabs(v1) + lb_cabs(v2), n2 = lb_cabs(w1) + lb_cabs(w2);
          lb_cx vx, vy;
          double nr;
          if (n1 >= n2) { vx = v1; vy = v2; }
          else { vx = w1; vy = w2; }
          if (lb_cabs(vx) == 0 && lb_cabs(vy) == 0) {
            /* A == lam*I: every vector is an eigenvector; use e_j so
             * repeated eigenvalues still give a nonsingular V
             * (eig([1i,0;0,1i]) must not return two copies of e_1). */
            vx = lb_c(j == 0 ? 1 : 0, 0); vy = lb_c(j == 1 ? 1 : 0, 0);
          }
          nr = sqrt(lb_cabs(vx) * lb_cabs(vx) + lb_cabs(vy) * lb_cabs(vy));
          Vo->re[0 + j * n] = vx.re / nr; Vo->im[0 + j * n] = vx.im / nr;
          Vo->re[1 + j * n] = vy.re / nr; Vo->im[1 + j * n] = vy.im / nr;
        }
      }
      lb_fixcls(Vo);
      lb_fixcls(D);
      out[0] = Vo;
      out[1] = D;
    }
    return;
  }
  for (i = 0; i < n * n; i++)
    if (!isfinite(a->re[i])) oc_error("eig: input matrix must not contain Inf or NaN values");
  wr = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
  wi = (double *)oc_calloc((size_t)(n > 0 ? n : 1), sizeof(double));
  V = (double *)oc_calloc((size_t)(n * n > 0 ? n * n : 1), sizeof(double));
  if (n > 0 && !lb_eig_real(a->re, n, wr, wi, V, &sym)) oc_error("eig: QR iteration failed to converge");
eig_pack_real:
  for (i = 0; i < n; i++) if (wi[i] != 0) anyc = 1;
  if (nout <= 1) {
    OV *o = anyc ? oc_alloc_cplx((oc_class)lb_lacls(a, b), n, 1) : oc_alloc((oc_class)lb_lacls(a, b), n, 1);
    for (i = 0; i < n; i++) { o->re[i] = wr[i]; if (anyc) o->im[i] = wi[i]; }
    lb_fixcls(o);
    out[0] = o;
  } else {
    OV *Vo = anyc ? oc_alloc_cplx((oc_class)lb_lacls(a, b), n, n) : oc_alloc((oc_class)lb_lacls(a, b), n, n);
    OV *D = anyc ? oc_alloc_cplx((oc_class)lb_lacls(a, b), n, n) : oc_alloc((oc_class)lb_lacls(a, b), n, n);
    for (j = 0; j < n; j++) {
      D->re[j + j * n] = wr[j];
      if (anyc) D->im[j + j * n] = wi[j];
      if (wi[j] == 0) {
        double nr = 1.0;
        if (!skip_norm) {
          nr = 0;
          for (i = 0; i < n; i++) nr += V[i + j * n] * V[i + j * n];
          nr = sqrt(nr);
          if (nr == 0) nr = 1;
        }
        for (i = 0; i < n; i++) Vo->re[i + j * n] = V[i + j * n] / nr;
      } else if (wi[j] > 0 && j + 1 < n) {
        /* pair: hqr2 leaves (Re, Im) of the eigenvector of wr + i*wi in columns
         * j, j+1; so wr + i*wi (wi > 0) has v = V(:,j) + i V(:,j+1). */
        double nr = 0, best = -1, br = 1, bi = 0, mag;
        oc_idx bk = 0;
        for (i = 0; i < n; i++) {
          double vr = V[i + j * n], vi = V[i + (j + 1) * n], m2 = vr * vr + vi * vi;
          nr += m2;
          if (m2 > best) { best = m2; bk = i; }
        }
        nr = sqrt(nr);
        br = V[bk + j * n];
        bi = V[bk + (j + 1) * n];
        mag = hypot(br, bi);
        if (mag == 0) mag = 1;
        /* scale by conj(phase)/nr so the largest component is real */
        for (i = 0; i < n; i++) {
          double vr = V[i + j * n], vi = V[i + (j + 1) * n];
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
  oc_idx m, n, k, i;
  double *s;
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
  if (nout <= 1) {
    OV *o = oc_alloc((oc_class)cls, k, 1);
    s = lb_svd_vals(a->re, m, n);
    for (i = 0; i < k; i++) o->re[i] = s[i];
    lb_fixcls(o);
    out[0] = o;
  } else {
    oc_idx uc = econ ? k : m, vc = econ ? k : n;
    OV *Uo = oc_alloc((oc_class)cls, m, uc), *So = oc_alloc((oc_class)cls, uc, vc), *Vo = oc_alloc((oc_class)cls, n, vc);
    s = (double *)oc_malloc((size_t)k * sizeof(double));
    oc_dgesvd(a->re, m, n, s, Uo->re, uc, Vo->re, vc);
    for (i = 0; i < k; i++) So->re[i + i * uc] = s[i];
    lb_fixcls(Uo);
    lb_fixcls(So);
    lb_fixcls(Vo);
    out[0] = Uo;
    out[1] = So;
    if (nout > 2) out[2] = Vo; else oc_unref(Vo);
  }
  free(s);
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
  oc_idx m = a->r, n = a->c, k = m < n ? m : n, i, r = 0;
  double *U, *s, *V;
  OV *o = oc_alloc((oc_class)lb_lacls(a, NULL), n, m);
  if (k == 0) return o;
  lb_svd_thin(a->re, m, n, &U, &s, &V);
  if (tol < 0) tol = (double)(m > n ? m : n) * s[0] * DBL_EPSILON;
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  lb_svd_apply(U, m, s, V, n, r, NULL, m, o->re);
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

OCBC(trace, OC_C_SINGLE1) {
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
  double *s, tol;
  OC_BI_PROLOGUE;
  oc_nargchk("rank", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "rank");
  m = a->r;
  n = a->c;
  k = m < n ? m : n;
  if (k == 0) { out[0] = oc_scalar(0); return; }
  s = lb_svd_vals(a->re, m, n);
  tol = nin > 1 ? lb_scal(in[1], "rank") : (double)(m > n ? m : n) * s[0] * DBL_EPSILON;
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  free(s);
  out[0] = oc_scalar((double)r);
}

static double lb_absat(const OV *a, oc_idx k) { return a->im ? hypot(a->re[k], a->im[k]) : fabs(a->re[k]); }
/* Euclidean length of N numbers with imaginary parts Y (or NULL), rounded once: the squares are summed with their rounding errors. *OK is 0 when
 * the squares would overflow or lose digits, or something is not finite. */
static double lb_norm2_exact(const double *x, const double *y, oc_idx n, int *ok) {
  enum { L = 8 };
  double s[L] = {0}, c[L] = {0}, hi = 0, lo = 0, r, q, h, l, e;
  oc_idx k;
  int j;
#define LB_SQ_ADD(S, C, X) do { \
    const double x_ = (X), p_ = x_ * x_, t_ = 134217729.0 * x_, h_ = t_ - (t_ - x_), l_ = x_ - h_; \
    const double e_ = ((h_ * h_ - p_) + 2 * h_ * l_) + l_ * l_, u_ = (S) + p_, b_ = u_ - (S); \
    (C) += (((S) - (u_ - b_)) + (p_ - b_)) + e_; \
    (S) = u_; \
  } while (0)
  for (; x; x = y, y = NULL) {
    for (k = 0; k + L <= n; k += L) {      /* one operation at a time over L numbers, which compilers turn into SIMD */
      double v[L], p[L], h1[L], u[L], b[L], e1[L];
      for (j = 0; j < L; j++) v[j] = x[k + j];
      for (j = 0; j < L; j++) p[j] = v[j] * v[j];
      for (j = 0; j < L; j++) h1[j] = 134217729.0 * v[j];
      for (j = 0; j < L; j++) h1[j] = h1[j] - (h1[j] - v[j]);
      for (j = 0; j < L; j++) e1[j] = ((h1[j] * h1[j] - p[j]) + 2 * h1[j] * (v[j] - h1[j])) + (v[j] - h1[j]) * (v[j] - h1[j]);
      for (j = 0; j < L; j++) u[j] = s[j] + p[j];
      for (j = 0; j < L; j++) b[j] = u[j] - s[j];
      for (j = 0; j < L; j++) c[j] += ((s[j] - (u[j] - b[j])) + (p[j] - b[j])) + e1[j];
      for (j = 0; j < L; j++) s[j] = u[j];
    }
    for (j = 0; k < n; k++, j++) LB_SQ_ADD(s[j], c[j], x[k]);
  }
#undef LB_SQ_ADD
  for (j = 0; j < L; j++) {
    const double u = hi + s[j], b = u - hi;
    lo += ((hi - (u - b)) + (s[j] - b)) + c[j];
    hi = u;
  }
  *ok = hi > 1e-250 && hi < 1e290;
  if (!*ok) return 0;
  r = sqrt(hi);
  q = r * r;
  h = 134217729.0 * r;
  h = h - (h - r);
  l = r - h;
  e = ((h * h - q) + 2 * h * l) + l * l;
  return r + (((hi - q) - e) + lo) / (2 * r);
}
/* The same, scaled by the largest so far: no overflow or underflow on the way */
static void lb_norm2_add(double v, double *sc, double *s) {
  v = fabs(v);
  if (v == *sc) { if (v != 0) *s += 1; }
  else if (*sc < v) { double q = *sc / v; *s = *s * (q * q) + 1; *sc = v; }
  else if (v != 0) { double q = v / *sc; *s += q * q; }
}
static double lb_norm2(const OV *a, int fro) {
  oc_idx k, n = oc_numel(a);
  double sc = 0, s = 1;
  if (!fro) {
    int ok;
    const double r = lb_norm2_exact(a->re, a->im, n, &ok);
    if (ok) return r;
  } else {      /* column by column, as LAPACK does */
    oc_idx i, j;
    double t = 0;
    for (j = 0; j < a->c; j++) {
      const double *x = a->re + j * a->r, *y = a->im ? a->im + j * a->r : NULL;
      double u = 0;
      if (y) for (i = 0; i < a->r; i++) { u += x[i] * x[i]; u += y[i] * y[i]; }
      else for (i = 0; i < a->r; i++) u += x[i] * x[i];
      t = u + t;
    }
    if (t > 1e-250 && t < 1e290) return sqrt(t);
  }
  for (k = 0; k < n; k++) {
    lb_norm2_add(a->re[k], &sc, &s);
    if (a->im) lb_norm2_add(a->im[k], &sc, &s);
  }
  return sc * sqrt(s);
}

static double lb_matnorm(const OV *a, double p, int fro) {
  oc_idx m = a->r, n = a->c, i, j;
  if (oc_numel(a) == 0) return 0;
  if (fro) return lb_norm2(a, 1);
  if (a->r == 1 || a->c == 1) {
    oc_idx N = m * n;
    double s = 0, mx = 0, mn = INFINITY;
    if (isinf(p)) {
      for (i = 0; i < N; i++) {
        double v = lb_absat(a, i);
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
    if (p == 2) return lb_norm2(a, 0);
    if (p == 1) {
      for (i = 0; i < N; i++) s += lb_absat(a, i);
      return s;
    }
    if (p > 0) {
      double sc = 0;
      s = 1;
      for (i = 0; i < N; i++) {
        double v = lb_absat(a, i);
        if (sc == v) { if (v != 0) s += 1; }
        else if (sc < v) { s = s * pow(sc / v, p) + 1; sc = v; }
        else if (v != 0) s += pow(v / sc, p);
      }
      return sc * pow(s, 1 / p);
    }
    for (i = 0; i < N; i++) s += pow(lb_absat(a, i), p);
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
    double *s, r;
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
      s = lb_svd_vals(A2, 2 * m, 2 * n);
      free(A2);
    } else {
      s = lb_svd_vals(a->re, m, n);
    }
    r = s[0];
    free(s);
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
    /* single output is the packed L\U (Octave): U on/above the diagonal,
     * unit-L multipliers below it, same size as A */
    OV *Y = oc_alloc((oc_class)cls, m, n);
    for (j = 0; j < n; j++)
      for (i = 0; i < m; i++) Y->re[i + j * m] = W[i + j * m];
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
  lb_req_num(a, "chol");
  if (nin > 1) {
    if (lb_isopt(in[1], "lower")) lower = 1;
    else if (!lb_isopt(in[1], "upper")) oc_error("chol: optional argument must be one of \"vector\", \"lower\", or \"upper\"");
  }
  if (a->r != a->c) oc_error("chol: A must be a square matrix");
  n = a->r;
  if (a->im) {
    /* complex Hermitian: R'R = A from the upper triangle (zpotrf 'U'; the diagonal's real part) */
    double *Ar = lb_data(a), *Ai = lb_dup(a->im, n * n);
    oc_idx k;
    R = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), n, n);
    if (lower)
      for (j = 0; j < n; j++)
        for (i = 0; i < j; i++) { Ar[i + j * n] = Ar[j + i * n]; Ai[i + j * n] = -Ai[j + i * n]; }
    p = 0;
    for (j = 0; j < n && !p; j++) {
      double s = Ar[j + j * n], d;
      for (k = 0; k < j; k++) s -= R->re[k + j * n] * R->re[k + j * n] + R->im[k + j * n] * R->im[k + j * n];
      if (!(s > 0)) { p = j + 1; break; }
      d = sqrt(s);
      R->re[j + j * n] = d;
      for (i = j + 1; i < n; i++) {
        double tr = Ar[j + i * n], ti = Ai[j + i * n];
        for (k = 0; k < j; k++) { /* conj(R(k,j)) * R(k,i) */
          double xr = R->re[k + j * n], xi = -R->im[k + j * n], yr = R->re[k + i * n], yi = R->im[k + i * n];
          tr -= xr * yr - xi * yi;
          ti -= xr * yi + xi * yr;
        }
        R->re[j + i * n] = tr / d;
        R->im[j + i * n] = ti / d;
      }
    }
    free(Ar);
    free(Ai);
    if (p) {
      if (nout < 2) {
        oc_unref(R);
        oc_error("chol: input matrix must be positive definite");
      }
      {
        OV *Rp = oc_alloc_cplx((oc_class)lb_lacls(a, NULL), p - 1, p - 1);
        for (j = 0; j < p - 1; j++)
          for (i = 0; i <= j; i++) { Rp->re[i + j * (p - 1)] = R->re[i + j * n]; Rp->im[i + j * (p - 1)] = R->im[i + j * n]; }
        oc_unref(R);
        R = Rp;
      }
    }
    if (lower) { /* zpotrf 'L' computes the factor directly: its zeros are +0, not conjugated -0 */
      OV *t = oc_transpose(R, 1);
      oc_idx q, nn = oc_numel(t);
      oc_unref(R);
      R = t;
      for (q = 0; q < nn; q++) {
        if (R->re[q] == 0) R->re[q] = 0;
        if (R->im[q] == 0) R->im[q] = 0;
      }
    }
    oc_narrow(R);
    out[0] = R;
    if (nout > 1) out[1] = oc_scalar((double)p);
    return;
  }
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
    if (nout < 2) {
      oc_unref(R);
      oc_error("chol: input matrix must be positive definite");
    }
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

OCBC(expm, OC_C_SINGLE1) {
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
  if (n == 1) {
    OV *o = oc_scalar(exp(a->re[0]));
    if (a->cls == OC_SINGLE) { OV *t = oc_convert(o, OC_SINGLE); oc_unref(o); o = t; }
    out[0] = o;
    return;
  }
  A = lb_data(a);
  {
    /* diagonal input: expm acts elementwise on the diagonal, which also
     * propagates Inf/NaN diagonal entries as Octave does */
    int diag = 1;
    for (j = 0; j < n && diag; j++)
      for (i = 0; i < n; i++)
        if (i != j && A[i + j * n] != 0) diag = 0;
    if (diag) {
      o = lb_dmat(n, n);
      for (i = 0; i < n; i++) o->re[i + i * n] = exp(A[i + i * n]);
      free(A);
      out[0] = o;
      return;
    }
  }
  nrm = 0;
  for (i = 0; i < n; i++) {
    double rs = 0;
    for (j = 0; j < n; j++) rs += fabs(A[i + j * n]);
    if (rs > nrm) nrm = rs;
  }
  if (!isfinite(nrm)) {
    /* infinite/NaN norm: scaling count would be an out-of-range cast (UB);
     * Octave's Pade evaluation cannot proceed either, so return NaNs */
    o = lb_dmat(n, n);
    for (i = 0; i < n * n; i++) o->re[i] = NAN;
    free(A);
    out[0] = o;
    return;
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
  lb_svd_full(a->re, m, n, k, isnull ? n : k, &U, &s, &V);
  tol = nin > 1 ? lb_scal(in[1], fn) : (double)(m > n ? m : n) * s[0] * DBL_EPSILON;
  for (i = 0; i < k; i++) if (s[i] > tol) r++;
  if (isnull) {
    o = lb_dmat(n, n - r);
    for (j = r; j < n; j++)
      for (i = 0; i < n; i++) {
        double v = V[i + j * n];
        o->re[i + (j - r) * n] = fabs(v) < DBL_EPSILON ? 0 : v;
      }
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
OCBC(null, OC_C_SINGLE1) { OC_BI_PROLOGUE; lb_nullorth(1, nin, in, out); }
OCBC(orth, OC_C_SINGLE1) {
  oc_idx i;
  OC_BI_PROLOGUE;
  lb_nullorth(0, nin, in, out);
  for (i = 0; i < oc_numel(out[0]); i++) out[0]->re[i] = -out[0]->re[i]; /* Octave's orth returns -U */
}

/* Cholesky A = L L' from the lower triangle (column order of LAPACK dpotf2 'L'); 0 or failing column */
static oc_idx lb_potrf_lower(const double *A, oc_idx n, double *L) {
  oc_idx i, j, k;
  memset(L, 0, (size_t)(n * n) * sizeof(double));
  for (j = 0; j < n; j++) {
    double s = LB_A(A, n, j, j);
    for (k = 0; k < j; k++) s -= LB_A(L, n, j, k) * LB_A(L, n, j, k);
    if (!(s > 0)) return j + 1;
    s = sqrt(s);
    LB_A(L, n, j, j) = s;
    for (i = j + 1; i < n; i++) {
      double t = LB_A(A, n, i, j);
      for (k = 0; k < j; k++) t -= LB_A(L, n, i, k) * LB_A(L, n, j, k);
      LB_A(L, n, i, j) = t / s;
    }
  }
  return 0;
}

/* Octave's MatrixType probe for a full real square matrix: 1 upper, 2 lower, 3 hermitian
 * (symmetric, positive diagonal, |a_ij|^2 < a_ii a_jj), 0 full. Triangular needs a zero-free diagonal. */
static int lb_mattype(const double *A, oc_idx n) {
  int upper = 1, lower = 1, herm = 1;
  oc_idx i, j;
  for (j = 0; j < n; j++) {
    double d = LB_A(A, n, j, j);
    if (d == 0) upper = lower = 0;
    if (!(d > 0)) herm = 0;
  }
  for (j = 0; j < n && (upper || lower || herm); j++)
    for (i = 0; i < j; i++) {
      double aij = LB_A(A, n, i, j), aji = LB_A(A, n, j, i);
      if (aij != 0) lower = 0;
      if (aji != 0) upper = 0;
      if (herm && !(aij == aji && aij * aij < LB_A(A, n, i, i) * LB_A(A, n, j, j))) herm = 0;
    }
  return upper ? 1 : lower ? 2 : herm ? 3 : 0;
}

/* rcond (A): LAPACK 1-norm reciprocal condition estimate, by matrix type as Octave does
 * (dtrcon for triangular, dpocon for a Cholesky-factorable symmetric matrix, else dgecon). */
OCS(rcond) {
  OV *a;
  oc_idx n, i;
  double rc, *A;
  OC_UNUSED(caps);
  oc_nargchk("rcond", nin, 1, 1);
  a = in[0];
  if (a->sp) oc_error("rcond: for sparse matrices use 'rcond (full (a))' or 'condest (a)' instead");
  if (!oc_hasdata_cls(a->cls) || a->cls == OC_CHAR)
    oc_error("octave_base_value::matrix_value(): wrong type argument '%s'",
             a->cls == OC_CELL ? "cell" : oc_class_name(a->cls));
  if (a->r != a->c || oc_ndims(a) > 2) oc_error("matrix must be square");
  n = a->r;
  if (n == 0) { out[0] = oc_scalar(INFINITY); return; }
  A = lb_data(a);
  if (a->im) { /* complex: estimate on the real 2n x 2n embedding is not LAPACK's zgecon; use exact 1-norms */
    free(A);
    {
      OV *ai = oc_inv(a, 0);
      double na = 0, ni = 0;
      oc_idx j;
      for (j = 0; j < n; j++) {
        double sa = 0, si = 0;
        for (i = 0; i < n; i++) {
          sa += hypot(a->re[i + j * n], a->im[i + j * n]);
          si += hypot(ai->re[i + j * n], ai->im ? ai->im[i + j * n] : 0);
        }
        if (sa > na) na = sa;
        if (si > ni || isnan(si)) ni = si;
      }
      oc_unref(ai);
      rc = (na == 0 || !isfinite(ni)) ? 0 : (1.0 / ni) / na;
    }
  } else {
    int finite = 1;
    for (i = 0; i < n * n; i++) if (!isfinite(A[i])) { finite = 0; break; }
    if (!finite) rc = 0;
    else {
      int t = lb_mattype(A, n);
      double anorm = lb_norm1(A, n, n);
      rc = -1;
      if (t == 1 || t == 2) rc = lb_rcond_tri(A, n, t == 1);
      else if (t == 3) {
        double *L = (double *)oc_malloc((size_t)(n * n) * sizeof(double));
        if (lb_potrf_lower(A, n, L) == 0) rc = lb_rcond_chol(L, n, anorm);
        free(L);
      }
      if (rc < 0) {
        oc_idx *piv = (oc_idx *)oc_malloc((size_t)n * sizeof(oc_idx));
        rc = lb_getrf(A, n, n, piv) ? 0 : lb_rcond_lu(A, n, piv, anorm);
        free(piv);
      }
    }
    free(A);
  }
  out[0] = a->cls == OC_SINGLE ? oc_typed_scalar(OC_SINGLE, (double)(float)rc) : oc_scalar(rc);
}

OCBC(cond, OC_C_SINGLE1) {
  OV *a;
  OC_BI_PROLOGUE;
  oc_nargchk("cond", nin, 1, 2);
  a = in[0];
  lb_req_real(a, "cond");
  if (nin == 1 || (in[1]->cls != OC_CHAR && lb_scal(in[1], "cond") == 2)) {
    oc_idx m = a->r, n = a->c, k = m < n ? m : n, i;
    double *s, c;
    if (k == 0) { out[0] = oc_scalar(0); return; }
    for (i = 0; i < m * n; i++) if (!isfinite(a->re[i])) oc_error("cond: A must not contain Inf or NaN values");
    s = lb_svd_vals(a->re, m, n);
    c = s[k - 1] == 0 ? INFINITY : s[0] / s[k - 1];
    free(s);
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
OCBC(polyval, OC_C_SINGLE) {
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

static void oc_bic_polyfit(OV *const *caps, int nin, OV **in, int nout, OV **out);
OCB(polyfit) {
  oc_bic_polyfit(caps, nin, in, nout, out);
  oc_class_results(OC_C_SINGLE, 2, in, nout, out);
}
static void oc_bic_polyfit(OV *const *caps, int nin, OV **in, int nout, OV **out) {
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
  lb_req_num(v, "roots");
  n = oc_numel(v);
  if (n > 0 && v->r != 1 && v->c != 1) oc_error("roots: input must be a vector");
  for (k = 0; k < n; k++)
    if (!isfinite(v->re[k]) || (v->im && !isfinite(v->im[k]))) oc_error("roots: inputs must not contain Inf or NaN");
  while (lead < n && v->re[lead] == 0 && (!v->im || v->im[lead] == 0)) lead++;
  while (tail < n - lead && v->re[n - 1 - tail] == 0 && (!v->im || v->im[n - 1 - tail] == 0)) tail++;
  N = n - lead - tail; /* number of coefficients of the reduced polynomial */
  if (N <= 1) {
    o = lb_dmat(tail > 0 && N >= 1 ? tail : 0, tail > 0 && N >= 1 ? 1 : 0);
    out[0] = o;
    return;
  }
  if (v->im) {
    /* Complex coefficients: closed forms for degree 1 and 2 only; higher
     * degrees need a complex eigensolver (see eig, C47). */
    oc_idx d = N - 1;
    if (d > 2) oc_error("roots: complex coefficients are only supported for polynomials of degree at most 2");
    o = oc_alloc_cplx(OC_DOUBLE, d + tail, 1);
    if (d == 1) {
      lb_cx r = lb_cdiv(lb_c(-v->re[lead + 1], -lb_im(v, lead + 1)), lb_c(v->re[lead], lb_im(v, lead)));
      o->re[0] = r.re; o->im[0] = r.im;
    } else {
      lb_cx a = lb_c(v->re[lead], lb_im(v, lead));
      lb_cx b = lb_c(v->re[lead + 1], lb_im(v, lead + 1));
      lb_cx c = lb_c(v->re[lead + 2], lb_im(v, lead + 2));
      lb_cx disc = lb_csqrt(lb_csub(lb_cmul(b, b), lb_cmul(lb_c(4, 0), lb_cmul(a, c))));
      lb_cx r1 = lb_cdiv(lb_cadd(lb_c(-b.re, -b.im), disc), lb_cmul(lb_c(2, 0), a));
      lb_cx r2 = lb_cdiv(lb_csub(lb_c(-b.re, -b.im), disc), lb_cmul(lb_c(2, 0), a));
      o->re[0] = r1.re; o->im[0] = r1.im;
      o->re[1] = r2.re; o->im[1] = r2.im;
    }
    oc_narrow(o);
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
  {
    /* Octave conv returns double for integer inputs (single only if an
     * input is single) */
    int cls = (a->cls == OC_SINGLE || b->cls == OC_SINGLE) ? OC_SINGLE : OC_DOUBLE;
    o = cplx ? oc_alloc_cplx((oc_class)cls, row ? 1 : ly, row ? ly : 1)
             : oc_alloc((oc_class)cls, row ? 1 : ly, row ? ly : 1);
  }
  for (i = 0; i < la; i++) {
    double ar = a->re[i], ai = lb_im(a, i);
    for (j = 0; j < lb; j++) {
      double br = b->re[j], bi = lb_im(b, j);
      o->re[i + j] += ar * br - ai * bi;
      if (cplx) o->im[i + j] += ar * bi + ai * br;
    }
  }
  lb_fixcls(o);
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
      s = y->im ? oc_alloc_cplx((oc_class)y->cls, y->r == 1 ? 1 : la, y->r == 1 ? la : 1) : oc_alloc((oc_class)y->cls, y->r == 1 ? 1 : la, y->r == 1 ? la : 1);
      for (k = 0; k < la; k++) {
        s->re[k] = y->re[start + k];
        if (y->im) s->im[k] = y->im[start + k];
      }
      oc_unref(y);
      y = s;
    } else if (lb_isopt(in[2], "valid")) {
      oc_idx la = oc_numel(a), lb = oc_numel(b), lv = la >= lb ? la - lb + 1 : 0, k;
      OV *s = y->im ? oc_alloc_cplx((oc_class)y->cls, y->r == 1 ? 1 : lv, y->r == 1 ? lv : 1)
                    : oc_alloc((oc_class)y->cls, y->r == 1 ? 1 : lv, y->r == 1 ? lv : 1);
      for (k = 0; k < lv; k++) {
        s->re[k] = y->re[lb - 1 + k];
        if (y->im) s->im[k] = y->im[lb - 1 + k];
      }
      oc_unref(y);
      y = s;
    } else if (!lb_isopt(in[2], "full")) oc_error("conv: SHAPE argument must be \"full\", \"same\", or \"valid\"");
  }
  out[0] = y;
}

OCBC(deconv, OC_C_SINGLE) {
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

OCBC(filter, OC_C_SINGLE) {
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
  if (zi && oc_numel(zi) != nz && oc_numel(zi) != nz * ncol)
    oc_error("filter: ZI must have length %d or %d", (int)nz, (int)(nz * ncol));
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

OCBC(interp1, OC_C_ANY) {
  OV *xv, *yv, *xi, *o;
  oc_idx n, ni, k, col, ncols;
  int method = 0, extrap = 0, k2, rev = 0, cont = 0; /* 1=left, 2=right continuity */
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
        else if (lb_isopt(in[k2], "left")) cont = 1;
        else if (lb_isopt(in[k2], "right")) cont = 2;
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
  for (k = 1; k < n; k++) {
    if (rev ? x[k] > x[k - 1] : x[k] < x[k - 1])
      oc_error("interp1: X must be monotonic");
    if (x[k] == x[k - 1] && method >= 2)
      oc_error("interp1: discontinuities not supported for this METHOD");
  }
  ni = oc_numel(xi);
  if (ncols == 1) o = lb_dmat(xi->r, xi->c);
  else o = lb_dmat((xi->r == 1 || xi->c == 1) ? ni : xi->r, ncols);
  {
    double *xs = lb_dup(x, n), *ys = (double *)oc_malloc((size_t)n * sizeof(double));
    oc_idx *at = (oc_idx *)oc_malloc((size_t)(ni > 0 ? ni : 1) * sizeof(oc_idx)); /* the last knot <= each point */
    if (rev) for (k = 0; k < n; k++) xs[k] = x[n - 1 - k];
    if (method >= 4) s = (double *)oc_malloc((size_t)n * sizeof(double));
    for (k = 0; k < ni; k++) {
      oc_idx lo = 0, hi = n - 1;
      double q = xi->re[k];
      while (hi - lo > 1) { oc_idx mid = (lo + hi) / 2; if (xs[mid] <= q) lo = mid; else hi = mid; }
      at[k] = lo;
    }
    for (col = 0; col < ncols; col++) {
      for (k = 0; k < n; k++) ys[k] = yv->re[(rev ? n - 1 - k : k) + col * n];
      if (method == 4) lb_spline_slopes(xs, ys, n, s);
      else if (method == 5) lb_pchip_slopes(xs, ys, n, s);
      for (k = 0; k < ni; k++) {
        double q = xi->re[k], v;
        oc_idx lo = at[k], seg;
        int outside = !(q >= xs[0] && q <= xs[n - 1]); /* NaN, too */
        if (outside && extrap != 1) { o->re[k + col * ni] = extrap == 2 ? extval : lb_na(); continue; }
        if (isnan(q)) { o->re[k + col * ni] = method == 1 ? ys[n - 1] : NAN; continue; }
        seg = q < xs[0] ? 0 : q >= xs[n - 1] ? n - 2 : lo;
        if (method <= 1 && q >= xs[0] && q <= xs[n - 1]) {
          /* exact hit (possibly a discontinuity): pick the side value.
           * Default continuity is from the right for increasing X and
           * from the left for decreasing X (last occurrence in input). */
          oc_idx last = xs[n - 1] == q ? n - 1 : lo, first = last;
          if (xs[last] == q) {
            while (first > 0 && xs[first - 1] == q) first--;
            int side = cont ? cont : (rev ? 1 : 2);
            o->re[k + col * ni] = ys[side == 1 ? first : last];
            continue;
          }
        }
        switch (method) {
          case 0: v = ys[seg] + (ys[seg + 1] - ys[seg]) * (q - xs[seg]) / (xs[seg + 1] - xs[seg]); break;
          case 1: { /* halfway: up, or down when continuous from the left */
            double dl = q - xs[seg], dr = xs[seg + 1] - q;
            v = dl < dr || (dl == dr && (cont ? cont == 1 : rev)) ? ys[seg] : ys[seg + 1];
            break;
          }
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
    free(at);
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

/* fn("defaults"): the option struct optimset(fn) returns (field order as in Octave 11.3) */
static int lb_opt_defaults(int nin, OV **in, OV **out, const char *const *spec) {
  OV *st;
  int k;
  if (nin != 1 || in[0]->cls != OC_CHAR) return 0;
  {
    char *s = oc_to_cstr(in[0]);
    int is = strcmp(s, "defaults") == 0;
    free(s);
    if (!is) return 0;
  }
  st = oc_struct_new(1, 1);
  for (k = 0; spec[k]; k += 2) {
    const char *v = spec[k + 1];
    OV *val = v[0] == 's' ? oc_str(v + 2) : v[0] == 'e' ? oc_empty() : oc_scalar(strtod(v + 2, NULL));
    oc_struct_set(st, 0, spec[k], val);
  }
  out[0] = st;
  return 1;
}

OCB(fzero) {
  OV *fh, *x0, *opts = NULL;
  double a, b, fa, fb, c, fc, d, e, tol, tolx;
  int iter = 0, nfev = 0, maxit;
  OC_BI_PROLOGUE;
  {
    static const char *const dflt[] = {"Display", "s:notify", "FunValCheck", "s:off", "MaxFunEvals", "n:Inf", "MaxIter", "n:Inf", "OutputFcn", "e", "TolX", "n:2.2204460492503131e-16", NULL};
    if (lb_opt_defaults(nin, in, out, dflt)) return;
  }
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
  {
    static const char *const dflt[] = {"Display", "s:notify", "FunValCheck", "s:off", "MaxFunEvals", "n:500", "MaxIter", "n:500", "OutputFcn", "e", "TolX", "n:1e-4", NULL};
    if (lb_opt_defaults(nin, in, out, dflt)) return;
  }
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
  {
    static const char *const dflt[] = {"Display", "s:notify", "FunValCheck", "s:off", "MaxFunEvals", "e", "MaxIter", "e", "OutputFcn", "e", "TolFun", "n:1e-4", "TolX", "n:1e-4", NULL};
    if (lb_opt_defaults(nin, in, out, dflt)) return;
  }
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
  oc_idx N, len, m, s, k, stride, nb;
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
  if (oc_numel(x) == 0) {
    /* apply N along the transform dimension; for an empty input the
     * default dimension is 1 in Octave (fft([], 2) is 2x0) */
    int d = nin > 2 ? dim : 1;
    if (d == 1) { out[0] = lb_dmat(N, x->c); return; }
    out[0] = lb_dmat(x->r, N);
    return;
  }
  if (dim == 1) { o = oc_alloc_cplx((oc_class)lb_fcls(x->cls), N, x->c); m = x->c; stride = 1; }
  else { o = oc_alloc_cplx((oc_class)lb_fcls(x->cls), x->r, N); m = x->r; stride = x->r; }
  /* rows are copied out and back several at a time, or every element would cost a cache miss */
  nb = dim == 1 ? 1 : m < 16 ? m : 16;
  br = (double *)oc_calloc((size_t)N * (size_t)nb, sizeof(double));
  bi = (double *)oc_calloc((size_t)N * (size_t)nb, sizeof(double));
  for (s = 0; s < m; s += nb) {
    oc_idx ib = dim == 1 ? s * x->r : s, ob = dim == 1 ? s * N : s, q;
    if (nb > m - s) nb = m - s;
    for (k = 0; k < N; k++)
      for (q = 0; q < nb; q++) {
        br[q * N + k] = k < len ? x->re[ib + q + k * stride] : 0;
        bi[q * N + k] = k < len ? lb_im(x, ib + q + k * stride) : 0;
      }
    for (q = 0; q < nb; q++) {
      double *ur = br + q * N, *ui = bi + q * N;
      int herm = inv;
      if (inv) {
        for (k = 1; k < N && herm; k++)
          if (ur[k] != ur[N - k] || ui[k] != -ui[N - k]) herm = 0;
        if (ui[0] != 0) herm = 0;
      }
      lb_fft_any(ur, ui, N, inv);
      if (!inv && !x->im) {
        /* real input: make the spectrum exactly conjugate-symmetric (as r2c FFTs do) */
        ui[0] = 0;
        for (k = 1; k < N - k; k++) { ur[N - k] = ur[k]; ui[N - k] = -ui[k]; }
        if (N % 2 == 0) ui[N / 2] = 0;
      }
      if (inv)
        for (k = 0; k < N; k++) { ur[k] /= (double)N; ui[k] = herm ? 0 : ui[k] / (double)N; }
    }
    for (k = 0; k < N; k++)
      for (q = 0; q < nb; q++) {
        o->re[ob + q + k * stride] = br[q * N + k];
        o->im[ob + q + k * stride] = bi[q * N + k];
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
