/*
 * io_jpeg.c - JPEG decoder (baseline, extended sequential and progressive Huffman,
 * 8-bit) following libjpeg's integer arithmetic (islow IDCT, fancy upsampling,
 * fixed-point YCbCr conversion), plus a baseline encoder.
 * Part of octrt_io.c (included, not compiled on its own).
 */

static const unsigned char io_zigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                            41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                            30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

typedef struct {
  int present;
  unsigned char bits[17];
  unsigned char vals[256];
  int maxcode[18], valptr[17], mincode[17];
  short lut[512]; /* 9-bit lookahead: (len << 8) | sym, 0 = slow path */
} io_jhuff;

typedef struct {
  int id, h, v, tq;
  int bw, bh;     /* padded size in blocks (MCU aligned) */
  int cw, ch;     /* real size in samples: downsampled_width/height */
  int wblocks, hblocks; /* real size in blocks (non-interleaved scans) */
  int16_t *coef;  /* bw*bh*64, natural order */
  unsigned char *plane;
  int pw, ph;     /* plane size */
  int dcpred;
  int dc_tbl, ac_tbl;
} io_jcomp;

typedef struct {
  const unsigned char *d;
  size_t n, pos;
  uint32_t bitbuf;
  int bitcnt;
  int marker; /* pending marker hit while reading entropy data, 0 if none */
  int eobrun;
  int w, h, ncomp, prog, hmax, vmax;
  int mcux, mcuy;
  int restart;
  uint16_t qt[4][64];
  io_jhuff dc[4], ac[4];
  io_jcomp comp[4];
  int saw_jfif, saw_adobe, adobe_transform;
  int jfif_unit, jfif_x, jfif_y;
  const char *err;
} io_jdec;

static void io_jhuff_build(io_jhuff *t) {
  int i, k = 0, code = 0, l;
  memset(t->lut, 0, sizeof t->lut);
  for (l = 1; l <= 16; l++) {
    t->valptr[l] = k;
    t->mincode[l] = code;
    for (i = 0; i < t->bits[l]; i++) {
      if (l <= 9) {
        int sh = 9 - l, c0 = code << sh, c1 = (code + 1) << sh, q;
        for (q = c0; q < c1 && q < 512; q++) t->lut[q] = (short)((l << 8) | t->vals[k]);
      }
      code++;
      k++;
    }
    t->maxcode[l] = t->bits[l] ? code - 1 : -1;
    code <<= 1;
  }
  t->maxcode[17] = 0x7fffffff;
}

static void io_jfill(io_jdec *s) {
  while (s->bitcnt <= 24) {
    int c = 0;
    if (s->marker || s->pos >= s->n) {
      c = 0;
    } else {
      c = s->d[s->pos++];
      if (c == 0xFF) {
        int c2 = s->pos < s->n ? s->d[s->pos] : 0xD9;
        if (c2 == 0) {
          s->pos++;
        } else if (c2 == 0xFF) {
          /* fill byte: skip */
          continue;
        } else {
          s->marker = c2;
          s->pos--; /* leave the 0xFF for the marker scanner */
          c = 0;
        }
      }
    }
    s->bitbuf |= (uint32_t)c << (24 - s->bitcnt);
    s->bitcnt += 8;
  }
}
static int io_jgetbits(io_jdec *s, int n) {
  int v;
  if (n == 0) return 0;
  if (s->bitcnt < n) io_jfill(s);
  v = (int)(s->bitbuf >> (32 - n));
  s->bitbuf <<= n;
  s->bitcnt -= n;
  return v;
}
static int io_jdecode(io_jdec *s, const io_jhuff *t) {
  int l, code, v;
  if (s->bitcnt < 16) io_jfill(s);
  v = t->lut[s->bitbuf >> 23];
  if (v) {
    int len = v >> 8;
    s->bitbuf <<= len;
    s->bitcnt -= len;
    return v & 255;
  }
  code = (int)(s->bitbuf >> 23);
  s->bitbuf <<= 9;
  s->bitcnt -= 9;
  for (l = 10; l <= 16; l++) {
    code = (code << 1) | (int)(s->bitbuf >> 31);
    s->bitbuf <<= 1;
    s->bitcnt--;
    if (t->maxcode[l] >= 0 && code <= t->maxcode[l] && code >= t->mincode[l]) return t->vals[t->valptr[l] + code - t->mincode[l]];
  }
  return 0;
}
static int io_jextend(int v, int n) { return v < (1 << (n - 1)) ? v - (1 << n) + 1 : v; }

static void io_jreset_bits(io_jdec *s) {
  s->bitbuf = 0;
  s->bitcnt = 0;
}

/* After a restart interval: realign and consume the RSTn marker. */
static void io_jrestart(io_jdec *s) {
  int i;
  io_jreset_bits(s);
  /* search forward for the next marker */
  if (!s->marker) {
    while (s->pos + 1 < s->n) {
      if (s->d[s->pos] == 0xFF && s->d[s->pos + 1] != 0 && s->d[s->pos + 1] != 0xFF) {
        s->marker = s->d[s->pos + 1];
        break;
      }
      s->pos++;
    }
  }
  if (s->marker >= 0xD0 && s->marker <= 0xD7) {
    s->pos += 2;
    s->marker = 0;
  }
  for (i = 0; i < s->ncomp; i++) s->comp[i].dcpred = 0;
  s->eobrun = 0;
}

static void io_jdecode_block_base(io_jdec *s, io_jcomp *c, int16_t *blk) {
  int t = io_jdecode(s, &s->dc[c->dc_tbl]), k;
  int diff = t ? io_jextend(io_jgetbits(s, t), t) : 0;
  c->dcpred = (int16_t)(c->dcpred + diff); /* 16 bits hold every valid value */
  blk[0] = (int16_t)c->dcpred;
  for (k = 1; k < 64;) {
    int rs = io_jdecode(s, &s->ac[c->ac_tbl]), r = rs >> 4, sz = rs & 15;
    if (sz) {
      k += r;
      if (k > 63) break;
      blk[io_zigzag[k++]] = (int16_t)io_jextend(io_jgetbits(s, sz), sz);
    } else {
      if (r != 15) break;
      k += 16;
    }
  }
}

static void io_jdecode_block_prog(io_jdec *s, io_jcomp *c, int16_t *blk, int ss, int se, int ah, int al) {
  int k;
  if (ss == 0) {
    if (ah == 0) {
      int t = io_jdecode(s, &s->dc[c->dc_tbl]);
      int diff = t ? io_jextend(io_jgetbits(s, t), t) : 0;
      c->dcpred = (int16_t)(c->dcpred + diff);
      blk[0] = (int16_t)(c->dcpred * (1 << al));
    } else if (io_jgetbits(s, 1)) {
      blk[0] = (int16_t)(blk[0] | (1 << al));
    }
    return;
  }
  if (ah == 0) {
    if (s->eobrun > 0) {
      s->eobrun--;
      return;
    }
    for (k = ss; k <= se; k++) {
      int rs = io_jdecode(s, &s->ac[c->ac_tbl]), r = rs >> 4, sz = rs & 15;
      if (sz) {
        k += r;
        if (k > 63) break;
        blk[io_zigzag[k]] = (int16_t)(io_jextend(io_jgetbits(s, sz), sz) * (1 << al));
      } else {
        if (r == 15) {
          k += 15;
        } else {
          s->eobrun = 1 << r;
          if (r) s->eobrun += io_jgetbits(s, r);
          s->eobrun--;
          break;
        }
      }
    }
  } else {
    int p1 = 1 << al, m1 = -1 * (1 << al);
    k = ss;
    if (s->eobrun == 0) {
      for (; k <= se; k++) {
        int rs = io_jdecode(s, &s->ac[c->ac_tbl]), r = rs >> 4, sz = rs & 15, val = 0;
        if (sz) {
          val = io_jgetbits(s, 1) ? p1 : m1;
        } else if (r != 15) {
          s->eobrun = 1 << r;
          if (r) s->eobrun += io_jgetbits(s, r);
          break;
        }
        do {
          int16_t *tc = blk + io_zigzag[k];
          if (*tc != 0) {
            if (io_jgetbits(s, 1)) {
              if ((*tc & p1) == 0) *tc = (int16_t)(*tc + (*tc >= 0 ? p1 : m1));
            }
          } else {
            if (--r < 0) break;
          }
          k++;
        } while (k <= se);
        if (val && k <= 63) blk[io_zigzag[k]] = (int16_t)val;
      }
    }
    if (s->eobrun > 0) {
      for (; k <= se; k++) {
        int16_t *tc = blk + io_zigzag[k];
        if (*tc != 0) {
          if (io_jgetbits(s, 1)) {
            if ((*tc & p1) == 0) *tc = (int16_t)(*tc + (*tc >= 0 ? p1 : m1));
          }
        }
      }
      s->eobrun--;
    }
  }
}

static void io_jscan(io_jdec *s, int *sc, int nsc, int ss, int se, int ah, int al) {
  int i, mx, my, mcu_count = 0, total;
  int interleaved = nsc > 1;
  io_jreset_bits(s);
  s->marker = 0;
  s->eobrun = 0;
  for (i = 0; i < s->ncomp; i++) s->comp[i].dcpred = 0;
  if (interleaved) {
    total = s->mcux * s->mcuy;
  } else {
    io_jcomp *c = &s->comp[sc[0]];
    total = c->wblocks * c->hblocks;
  }
  for (mcu_count = 0; mcu_count < total; mcu_count++) {
    if (s->restart && mcu_count > 0 && mcu_count % s->restart == 0) io_jrestart(s);
    if (interleaved) {
      mx = mcu_count % s->mcux;
      my = mcu_count / s->mcux;
      for (i = 0; i < nsc; i++) {
        io_jcomp *c = &s->comp[sc[i]];
        int bx, by;
        for (by = 0; by < c->v; by++)
          for (bx = 0; bx < c->h; bx++) {
            int16_t *blk = c->coef + ((size_t)(my * c->v + by) * (size_t)c->bw + (size_t)(mx * c->h + bx)) * 64;
            if (s->prog) io_jdecode_block_prog(s, c, blk, ss, se, ah, al);
            else io_jdecode_block_base(s, c, blk);
          }
      }
    } else {
      io_jcomp *c = &s->comp[sc[0]];
      int bx = mcu_count % c->wblocks, by = mcu_count / c->wblocks;
      int16_t *blk = c->coef + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64;
      if (s->prog) io_jdecode_block_prog(s, c, blk, ss, se, ah, al);
      else io_jdecode_block_base(s, c, blk);
    }
    if (s->marker && s->bitcnt <= 0 && s->marker != 0) {
      /* ran into a marker (truncated scan): stop decoding this scan unless it is a restart */
      if (!(s->marker >= 0xD0 && s->marker <= 0xD7)) break;
    }
  }
}

/* libjpeg jidctint.c (slow-but-accurate integer inverse DCT) */
#define IO_CB 13
#define IO_P1 2
#define IO_DESC(x, n) (((x) + ((int32_t)1 << ((n)-1))) >> (n))
static void io_jidct(const int16_t *in, const uint16_t *q, unsigned char *out, int stride) {
  int32_t ws[64];
  int c;
  for (c = 0; c < 8; c++) {
    const int16_t *ip = in + c;
    const uint16_t *qp = q + c;
    int32_t *wp = ws + c;
    int32_t z1, z2, z3, z4, z5, t0, t1, t2, t3, t10, t11, t12, t13;
    if (ip[8] == 0 && ip[16] == 0 && ip[24] == 0 && ip[32] == 0 && ip[40] == 0 && ip[48] == 0 && ip[56] == 0) {
      int32_t dc = (int32_t)((int32_t)ip[0] * qp[0]) * (1 << IO_P1);
      wp[0] = wp[8] = wp[16] = wp[24] = wp[32] = wp[40] = wp[48] = wp[56] = dc;
      continue;
    }
    z2 = (int32_t)ip[16] * qp[16];
    z3 = (int32_t)ip[48] * qp[48];
    z1 = (z2 + z3) * 4433;
    t2 = z1 + z3 * (-15137);
    t3 = z1 + z2 * 6270;
    z2 = (int32_t)ip[0] * qp[0];
    z3 = (int32_t)ip[32] * qp[32];
    t0 = (z2 + z3) * (1 << IO_CB);
    t1 = (z2 - z3) * (1 << IO_CB);
    t10 = t0 + t3;
    t13 = t0 - t3;
    t11 = t1 + t2;
    t12 = t1 - t2;
    t0 = (int32_t)ip[56] * qp[56];
    t1 = (int32_t)ip[40] * qp[40];
    t2 = (int32_t)ip[24] * qp[24];
    t3 = (int32_t)ip[8] * qp[8];
    z1 = t0 + t3;
    z2 = t1 + t2;
    z3 = t0 + t2;
    z4 = t1 + t3;
    z5 = (z3 + z4) * 9633;
    t0 *= 2446;
    t1 *= 16819;
    t2 *= 25172;
    t3 *= 12299;
    z1 *= -7373;
    z2 *= -20995;
    z3 *= -16069;
    z4 *= -3196;
    z3 += z5;
    z4 += z5;
    t0 += z1 + z3;
    t1 += z2 + z4;
    t2 += z2 + z3;
    t3 += z1 + z4;
    wp[0] = IO_DESC(t10 + t3, IO_CB - IO_P1);
    wp[56] = IO_DESC(t10 - t3, IO_CB - IO_P1);
    wp[8] = IO_DESC(t11 + t2, IO_CB - IO_P1);
    wp[48] = IO_DESC(t11 - t2, IO_CB - IO_P1);
    wp[16] = IO_DESC(t12 + t1, IO_CB - IO_P1);
    wp[40] = IO_DESC(t12 - t1, IO_CB - IO_P1);
    wp[24] = IO_DESC(t13 + t0, IO_CB - IO_P1);
    wp[32] = IO_DESC(t13 - t0, IO_CB - IO_P1);
  }
  for (c = 0; c < 8; c++) {
    const int32_t *wp = ws + c * 8;
    unsigned char *op = out + (size_t)c * (size_t)stride;
    int32_t z1, z2, z3, z4, z5, t0, t1, t2, t3, t10, t11, t12, t13;
    int k;
    int32_t r[8];
    z2 = wp[2];
    z3 = wp[6];
    z1 = (z2 + z3) * 4433;
    t2 = z1 + z3 * (-15137);
    t3 = z1 + z2 * 6270;
    t0 = (wp[0] + wp[4]) * (1 << IO_CB);
    t1 = (wp[0] - wp[4]) * (1 << IO_CB);
    t10 = t0 + t3;
    t13 = t0 - t3;
    t11 = t1 + t2;
    t12 = t1 - t2;
    t0 = wp[7];
    t1 = wp[5];
    t2 = wp[3];
    t3 = wp[1];
    z1 = t0 + t3;
    z2 = t1 + t2;
    z3 = t0 + t2;
    z4 = t1 + t3;
    z5 = (z3 + z4) * 9633;
    t0 *= 2446;
    t1 *= 16819;
    t2 *= 25172;
    t3 *= 12299;
    z1 *= -7373;
    z2 *= -20995;
    z3 *= -16069;
    z4 *= -3196;
    z3 += z5;
    z4 += z5;
    t0 += z1 + z3;
    t1 += z2 + z4;
    t2 += z2 + z3;
    t3 += z1 + z4;
    r[0] = IO_DESC(t10 + t3, IO_CB + IO_P1 + 3);
    r[7] = IO_DESC(t10 - t3, IO_CB + IO_P1 + 3);
    r[1] = IO_DESC(t11 + t2, IO_CB + IO_P1 + 3);
    r[6] = IO_DESC(t11 - t2, IO_CB + IO_P1 + 3);
    r[2] = IO_DESC(t12 + t1, IO_CB + IO_P1 + 3);
    r[5] = IO_DESC(t12 - t1, IO_CB + IO_P1 + 3);
    r[3] = IO_DESC(t13 + t0, IO_CB + IO_P1 + 3);
    r[4] = IO_DESC(t13 - t0, IO_CB + IO_P1 + 3);
    for (k = 0; k < 8; k++) {
      int v = (int)r[k] + 128;
      op[k] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
  }
}

/* libjpeg "fancy" triangle-filter upsampling to full resolution (stride = output width). */
static unsigned char *io_jupsample(const io_jdec *s, const io_jcomp *c) {
  int exact = s->hmax % c->h == 0 && s->vmax % c->v == 0; /* otherwise (3 to 2, 4 to 3) take the nearest sample */
  int hx = exact ? s->hmax / c->h : 0, vx = exact ? s->vmax / c->v : 0;
  int ow = s->w, oh = s->h, x, y;
  unsigned char *o = (unsigned char *)oc_malloc((size_t)ow * (size_t)oh);
  const unsigned char *p = c->plane;
  int pw = c->pw, cw = c->cw, ch = c->ch;
  if (hx == 1 && vx == 1) {
    for (y = 0; y < oh; y++) memcpy(o + (size_t)y * (size_t)ow, p + (size_t)y * (size_t)pw, (size_t)ow);
    return o;
  }
  if (hx == 2 && vx == 1 && cw > 2) {
    for (y = 0; y < oh; y++) {
      const unsigned char *in = p + (size_t)y * (size_t)pw;
      unsigned char *op = o + (size_t)y * (size_t)ow;
      int i;
      for (i = 0; i < cw; i++) {
        int v = in[i], left, right, e0, e1;
        if (i == 0) {
          e0 = v;
          e1 = (v * 3 + in[1] + 2) >> 2;
        } else if (i == cw - 1) {
          e0 = (v * 3 + in[i - 1] + 1) >> 2;
          e1 = v;
        } else {
          left = in[i - 1];
          right = in[i + 1];
          e0 = (v * 3 + left + 1) >> 2;
          e1 = (v * 3 + right + 2) >> 2;
        }
        if (2 * i < ow) op[2 * i] = (unsigned char)e0;
        if (2 * i + 1 < ow) op[2 * i + 1] = (unsigned char)e1;
      }
    }
    return o;
  }
  if (hx == 2 && vx == 2 && cw > 2) {
    for (y = 0; y < oh; y++) {
      int iy = y >> 1, ny = (y & 1) ? iy + 1 : iy - 1, i;
      const unsigned char *cur, *nr;
      unsigned char *op = o + (size_t)y * (size_t)ow;
      if (ny < 0) ny = 0;
      if (ny > ch - 1) ny = ch - 1;
      if (iy > ch - 1) iy = ch - 1;
      cur = p + (size_t)iy * (size_t)pw;
      nr = p + (size_t)ny * (size_t)pw;
      for (i = 0; i < cw; i++) {
        int this_ = cur[i] * 3 + nr[i], e0, e1;
        if (i == 0) {
          int next = cur[1] * 3 + nr[1];
          e0 = (this_ * 4 + 8) >> 4;
          e1 = (this_ * 3 + next + 7) >> 4;
        } else if (i == cw - 1) {
          int last = cur[i - 1] * 3 + nr[i - 1];
          e0 = (this_ * 3 + last + 8) >> 4;
          e1 = (this_ * 4 + 7) >> 4;
        } else {
          int last = cur[i - 1] * 3 + nr[i - 1], next = cur[i + 1] * 3 + nr[i + 1];
          e0 = (this_ * 3 + last + 8) >> 4;
          e1 = (this_ * 3 + next + 7) >> 4;
        }
        if (2 * i < ow) op[2 * i] = (unsigned char)e0;
        if (2 * i + 1 < ow) op[2 * i + 1] = (unsigned char)e1;
      }
    }
    return o;
  }
  if (hx == 1 && vx == 2) {
    for (y = 0; y < oh; y++) {
      int iy = y >> 1, ny = (y & 1) ? iy + 1 : iy - 1, bias = (y & 1) ? 2 : 1;
      const unsigned char *cur, *nr;
      if (ny < 0) ny = 0;
      if (ny > ch - 1) ny = ch - 1;
      if (iy > ch - 1) iy = ch - 1;
      cur = p + (size_t)iy * (size_t)pw;
      nr = p + (size_t)ny * (size_t)pw;
      for (x = 0; x < ow; x++) o[(size_t)y * (size_t)ow + (size_t)x] = (unsigned char)((cur[x] * 3 + nr[x] + bias) >> 2);
    }
    return o;
  }
  /* replicate */
  for (y = 0; y < oh; y++) {
    int iy = y * c->v / s->vmax;
    if (iy > c->ph - 1) iy = c->ph - 1;
    for (x = 0; x < ow; x++) {
      int ix = x * c->h / s->hmax;
      if (ix > pw - 1) ix = pw - 1;
      o[(size_t)y * (size_t)ow + (size_t)x] = p[(size_t)iy * (size_t)pw + (size_t)ix];
    }
  }
  return o;
}

static int io_jpeg_decode(const unsigned char *d, size_t n, io_img *im, const char **err) {
  io_jdec *s;
  size_t pos = 2;
  int i, rc = -1;
  int have_sof = 0, nscans = 0;
  memset(im, 0, sizeof *im);
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) {
    *err = "not a JPEG file";
    return -1;
  }
  s = (io_jdec *)oc_calloc(1, sizeof *s);
  s->d = d;
  s->n = n;
  s->err = NULL;
  while (pos + 4 <= n) {
    int marker, len;
    if (d[pos] != 0xFF) {
      pos++;
      continue;
    }
    marker = d[pos + 1];
    if (marker == 0xFF) {
      pos++;
      continue;
    }
    if (marker == 0 || (marker >= 0xD0 && marker <= 0xD7) || marker == 0x01) {
      pos += 2;
      continue;
    }
    if (marker == 0xD9) break;
    len = (d[pos + 2] << 8) | d[pos + 3];
    if (len < 2 || pos + 2 + (size_t)len > n) {
      if (nscans) break;
      s->err = "truncated JPEG file";
      goto fail;
    }
    {
      const unsigned char *seg = d + pos + 4;
      int slen = len - 2;
      if (marker == 0xE0 && slen >= 14 && memcmp(seg, "JFIF", 5) == 0) {
        s->saw_jfif = 1;
        s->jfif_unit = seg[7];
        s->jfif_x = (seg[8] << 8) | seg[9];
        s->jfif_y = (seg[10] << 8) | seg[11];
      } else if (marker == 0xEE && slen >= 12 && memcmp(seg, "Adobe", 5) == 0) {
        s->saw_adobe = 1;
        s->adobe_transform = seg[11];
      } else if (marker == 0xDB) {
        int p = 0;
        while (p < slen) {
          int pq = seg[p] >> 4, tq = seg[p] & 15, k;
          p++;
          if (tq > 3) goto badseg;
          for (k = 0; k < 64; k++) {
            if (pq) {
              if (p + 1 >= slen) goto badseg;
              s->qt[tq][io_zigzag[k]] = (uint16_t)((seg[p] << 8) | seg[p + 1]);
              p += 2;
            } else {
              if (p >= slen) goto badseg;
              s->qt[tq][io_zigzag[k]] = seg[p++];
            }
          }
        }
      } else if (marker == 0xC4) {
        int p = 0;
        while (p + 17 <= slen) {
          int tc = seg[p] >> 4, th = seg[p] & 15, total = 0, k;
          io_jhuff *t;
          if (th > 3) goto badseg;
          t = tc ? &s->ac[th] : &s->dc[th];
          t->bits[0] = 0;
          for (k = 1; k <= 16; k++) {
            t->bits[k] = seg[p + k];
            total += seg[p + k];
          }
          if (total > 256 || p + 17 + total > slen) goto badseg;
          memcpy(t->vals, seg + p + 17, (size_t)total);
          for (k = 0; k < total && !tc; k++)
            if (t->vals[k] > 15) goto badseg; /* number of bits of a DC difference */
          t->present = 1;
          io_jhuff_build(t);
          p += 17 + total;
        }
      } else if (marker == 0xDD && slen >= 2) {
        s->restart = (seg[0] << 8) | seg[1];
      } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
        if (have_sof) {
          s->err = "multiple frames are not supported";
          goto fail;
        }
        if (slen < 6 || seg[0] != 8) {
          s->err = "only 8-bit JPEG images are supported";
          goto fail;
        }
        s->prog = marker == 0xC2;
        s->h = (seg[1] << 8) | seg[2];
        s->w = (seg[3] << 8) | seg[4];
        s->ncomp = seg[5];
        if (s->w <= 0 || s->h <= 0 || s->ncomp < 1 || s->ncomp > 4 || slen < 6 + 3 * s->ncomp) goto badseg;
        if (io_img_absurd(s->w, s->h, n)) {
          s->err = "the file is too short for its image size";
          goto fail;
        }
        s->hmax = s->vmax = 1;
        for (i = 0; i < s->ncomp; i++) {
          io_jcomp *c = &s->comp[i];
          c->id = seg[6 + i * 3];
          c->h = seg[7 + i * 3] >> 4;
          c->v = seg[7 + i * 3] & 15;
          c->tq = seg[8 + i * 3] & 3;
          if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4) goto badseg;
          if (c->h > s->hmax) s->hmax = c->h;
          if (c->v > s->vmax) s->vmax = c->v;
        }
        s->mcux = (s->w + 8 * s->hmax - 1) / (8 * s->hmax);
        s->mcuy = (s->h + 8 * s->vmax - 1) / (8 * s->vmax);
        for (i = 0; i < s->ncomp; i++) {
          io_jcomp *c = &s->comp[i];
          c->bw = s->mcux * c->h;
          c->bh = s->mcuy * c->v;
          c->cw = (s->w * c->h + s->hmax - 1) / s->hmax;
          c->ch = (s->h * c->v + s->vmax - 1) / s->vmax;
          c->wblocks = (c->cw + 7) / 8;
          c->hblocks = (c->ch + 7) / 8;
          c->coef = (int16_t *)oc_calloc((size_t)c->bw * (size_t)c->bh * 64, sizeof(int16_t));
        }
        have_sof = 1;
      } else if (marker == 0xC3 || (marker >= 0xC5 && marker <= 0xCF && marker != 0xC8 && marker != 0xCC)) {
        s->err = marker >= 0xC9 ? "arithmetic-coded JPEG images are not supported" : "lossless/hierarchical JPEG images are not supported";
        goto fail;
      } else if (marker == 0xDA) {
        int ns, sc[4], ss, se, ah, al, k;
        if (!have_sof || slen < 1) goto badseg;
        ns = seg[0];
        if (ns < 1 || ns > 4 || slen < 4 + 2 * ns) goto badseg;
        for (k = 0; k < ns; k++) {
          int cid = seg[1 + 2 * k], ci;
          for (ci = 0; ci < s->ncomp; ci++)
            if (s->comp[ci].id == cid) break;
          if (ci == s->ncomp) goto badseg;
          sc[k] = ci;
          s->comp[ci].dc_tbl = seg[2 + 2 * k] >> 4;
          s->comp[ci].ac_tbl = seg[2 + 2 * k] & 15;
          if (s->comp[ci].dc_tbl > 3 || s->comp[ci].ac_tbl > 3) goto badseg;
        }
        ss = seg[1 + 2 * ns];
        se = seg[2 + 2 * ns];
        ah = seg[3 + 2 * ns] >> 4;
        al = seg[3 + 2 * ns] & 15;
        if (!s->prog) {
          ss = 0;
          se = 63;
          ah = al = 0;
        } else if (al > 13 || se > 63 || (ss == 0 ? se != 0 : (ss > se || ns != 1))) {
          goto badseg;
        }
        s->pos = pos + 2 + (size_t)len;
        io_jscan(s, sc, ns, ss, se, ah, al);
        nscans++;
        /* continue scanning for the next marker after the entropy-coded data */
        pos = s->pos;
        while (pos + 1 < n && !(d[pos] == 0xFF && d[pos + 1] != 0 && !(d[pos + 1] >= 0xD0 && d[pos + 1] <= 0xD7) && d[pos + 1] != 0xFF)) pos++;
        continue;
      }
      pos += 2 + (size_t)len;
      continue;
    badseg:
      s->err = "corrupt JPEG file";
      goto fail;
    }
  }
  if (!have_sof || !nscans) {
    s->err = "corrupt JPEG file";
    goto fail;
  }
  if (s->ncomp == 2 || s->ncomp == 4) {
    s->err = "JPEG images with this number of colour components are not supported";
    goto fail;
  }
  /* IDCT every component into its plane */
  for (i = 0; i < s->ncomp; i++) {
    io_jcomp *c = &s->comp[i];
    int bx, by;
    c->pw = c->bw * 8;
    c->ph = c->bh * 8;
    c->plane = (unsigned char *)oc_malloc((size_t)c->pw * (size_t)c->ph);
    for (by = 0; by < c->bh; by++)
      for (bx = 0; bx < c->bw; bx++)
        io_jidct(c->coef + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64, s->qt[c->tq],
                 c->plane + (size_t)by * 8 * (size_t)c->pw + (size_t)bx * 8, c->pw);
  }
  {
    unsigned char *pl[3] = {NULL, NULL, NULL};
    uint16_t *px;
    size_t total = (size_t)s->w * (size_t)s->h, k;
    int ycc = 1;
    for (i = 0; i < s->ncomp; i++) pl[i] = io_jupsample(s, &s->comp[i]);
    px = (uint16_t *)oc_malloc(total * (size_t)s->ncomp * sizeof(uint16_t));
    if (s->ncomp == 1) {
      for (k = 0; k < total; k++) px[k] = pl[0][k];
    } else {
      if (s->saw_jfif) ycc = 1;
      else if (s->saw_adobe) ycc = s->adobe_transform != 0;
      else ycc = !(s->comp[0].id == 'R' && s->comp[1].id == 'G' && s->comp[2].id == 'B');
      if (!ycc) {
        for (k = 0; k < total; k++) {
          px[k * 3] = pl[0][k];
          px[k * 3 + 1] = pl[1][k];
          px[k * 3 + 2] = pl[2][k];
        }
      } else {
        static int crr[256], cbb[256];
        static int32_t crg[256], cbg[256];
        static int ready = 0;
        if (!ready) {
          int q;
          for (q = 0; q < 256; q++) {
            int x = q - 128;
            crr[q] = (int)((91881 * x + 32768) >> 16);
            cbb[q] = (int)((116130 * x + 32768) >> 16);
            crg[q] = -46802 * x;
            cbg[q] = -22554 * x + 32768;
          }
          ready = 1;
        }
        for (k = 0; k < total; k++) {
          int y = pl[0][k], cb = pl[1][k], cr = pl[2][k], r, g, b;
          r = y + crr[cr];
          g = y + (int)((cbg[cb] + crg[cr]) >> 16);
          b = y + cbb[cb];
          px[k * 3] = (uint16_t)(r < 0 ? 0 : r > 255 ? 255 : r);
          px[k * 3 + 1] = (uint16_t)(g < 0 ? 0 : g > 255 ? 255 : g);
          px[k * 3 + 2] = (uint16_t)(b < 0 ? 0 : b > 255 ? 255 : b);
        }
      }
    }
    for (i = 0; i < s->ncomp; i++) free(pl[i]);
    im->px = px;
  }
  im->w = s->w;
  im->h = s->h;
  im->nch = s->ncomp == 1 ? 1 : 3;
  im->depth = 8;
  im->file_depth = 8;
  im->format = "JPEG";
  im->colortype = s->ncomp == 1 ? "grayscale" : "truecolor";
  if (s->saw_jfif && s->jfif_unit == 1) {
    im->resunit = "Inch";
    im->xres = s->jfif_x;
    im->yres = s->jfif_y;
  } else if (s->saw_jfif && s->jfif_unit == 2) {
    im->resunit = "Centimeter";
    im->xres = s->jfif_x;
    im->yres = s->jfif_y;
  }
  rc = 0;
  goto cleanup;
fail:
  *err = s->err ? s->err : "corrupt JPEG file";
cleanup:
  for (i = 0; i < 4; i++) {
    free(s->comp[i].coef);
    free(s->comp[i].plane);
  }
  free(s);
  return rc;
}

/* ---- baseline encoder ---- */
static const unsigned char io_jq_luma[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                                             14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                                             18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                                             49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
static const unsigned char io_jq_chroma[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
                                               99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                                               99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
static const unsigned char io_jdc_l_bits[17] = {0, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
static const unsigned char io_jdc_l_vals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const unsigned char io_jdc_c_bits[17] = {0, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
static const unsigned char io_jac_l_bits[17] = {0, 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
static const unsigned char io_jac_l_vals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91,
    0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a,
    0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53,
    0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
    0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9,
    0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2,
    0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
static const unsigned char io_jac_c_bits[17] = {0, 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
static const unsigned char io_jac_c_vals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14,
    0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17,
    0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a,
    0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
    0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
    0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7,
    0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2,
    0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};

typedef struct {
  uint16_t code[256];
  unsigned char len[256];
} io_jenc;

static void io_jenc_build(io_jenc *e, const unsigned char *bits, const unsigned char *vals) {
  int l, i, k = 0, code = 0;
  memset(e, 0, sizeof *e);
  for (l = 1; l <= 16; l++) {
    for (i = 0; i < bits[l]; i++) {
      e->code[vals[k]] = (uint16_t)code;
      e->len[vals[k]] = (unsigned char)l;
      code++;
      k++;
    }
    code <<= 1;
  }
}

typedef struct {
  io_buf *o;
  uint32_t acc;
  int n;
} io_jbw;
static void io_jput(io_jbw *w, unsigned v, int n) {
  if (!n) return;
  w->acc = (w->acc << n) | (v & ((1u << n) - 1));
  w->n += n;
  while (w->n >= 8) {
    int b = (int)((w->acc >> (w->n - 8)) & 255);
    io_buf_byte(w->o, b);
    if (b == 0xFF) io_buf_byte(w->o, 0);
    w->n -= 8;
  }
}

static void io_jfdct(const int *in, int *out) {
  /* libjpeg jfdctint.c (integer, accurate) on level-shifted samples */
  int32_t d[64];
  int i;
  for (i = 0; i < 8; i++) {
    const int *ip = in + i * 8;
    int32_t *dp = d + i * 8;
    int32_t t0 = ip[0] + ip[7], t7 = ip[0] - ip[7], t1 = ip[1] + ip[6], t6 = ip[1] - ip[6], t2 = ip[2] + ip[5], t5 = ip[2] - ip[5],
            t3 = ip[3] + ip[4], t4 = ip[3] - ip[4];
    int32_t t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2, z1, z2, z3, z4, z5;
    dp[0] = (t10 + t11) * 4;
    dp[4] = (t10 - t11) * 4;
    z1 = (t12 + t13) * 4433;
    dp[2] = IO_DESC(z1 + t13 * 6270, IO_CB - IO_P1);
    dp[6] = IO_DESC(z1 + t12 * (-15137), IO_CB - IO_P1);
    z1 = t4 + t7;
    z2 = t5 + t6;
    z3 = t4 + t6;
    z4 = t5 + t7;
    z5 = (z3 + z4) * 9633;
    t4 *= 2446;
    t5 *= 16819;
    t6 *= 25172;
    t7 *= 12299;
    z1 *= -7373;
    z2 *= -20995;
    z3 *= -16069;
    z4 *= -3196;
    z3 += z5;
    z4 += z5;
    dp[7] = IO_DESC(t4 + z1 + z3, IO_CB - IO_P1);
    dp[5] = IO_DESC(t5 + z2 + z4, IO_CB - IO_P1);
    dp[3] = IO_DESC(t6 + z2 + z3, IO_CB - IO_P1);
    dp[1] = IO_DESC(t7 + z1 + z4, IO_CB - IO_P1);
  }
  for (i = 0; i < 8; i++) {
    const int32_t *dp = d + i;
    int32_t t0 = dp[0] + dp[56], t7 = dp[0] - dp[56], t1 = dp[8] + dp[48], t6 = dp[8] - dp[48], t2 = dp[16] + dp[40],
            t5 = dp[16] - dp[40], t3 = dp[24] + dp[32], t4 = dp[24] - dp[32];
    int32_t t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2, z1, z2, z3, z4, z5;
    out[i] = (int)IO_DESC(t10 + t11, IO_P1 + 3);
    out[32 + i] = (int)IO_DESC(t10 - t11, IO_P1 + 3);
    z1 = (t12 + t13) * 4433;
    out[16 + i] = (int)IO_DESC(z1 + t13 * 6270, IO_CB + IO_P1 + 3);
    out[48 + i] = (int)IO_DESC(z1 + t12 * (-15137), IO_CB + IO_P1 + 3);
    z1 = t4 + t7;
    z2 = t5 + t6;
    z3 = t4 + t6;
    z4 = t5 + t7;
    z5 = (z3 + z4) * 9633;
    t4 *= 2446;
    t5 *= 16819;
    t6 *= 25172;
    t7 *= 12299;
    z1 *= -7373;
    z2 *= -20995;
    z3 *= -16069;
    z4 *= -3196;
    z3 += z5;
    z4 += z5;
    out[56 + i] = (int)IO_DESC(t4 + z1 + z3, IO_CB + IO_P1 + 3);
    out[40 + i] = (int)IO_DESC(t5 + z2 + z4, IO_CB + IO_P1 + 3);
    out[24 + i] = (int)IO_DESC(t6 + z2 + z3, IO_CB + IO_P1 + 3);
    out[8 + i] = (int)IO_DESC(t7 + z1 + z4, IO_CB + IO_P1 + 3);
  }
}

static int io_jbits_of(int v) {
  int n = 0;
  if (v < 0) v = -v;
  while (v) {
    n++;
    v >>= 1;
  }
  return n;
}

/* px8: h*w*nch interleaved 8-bit. quality 1..100. */
static void io_jpeg_encode(io_buf *out, int w, int h, int nch, const unsigned char *px8, int quality) {
  unsigned char qt[2][64];
  int scale, i, ncomp = nch == 3 ? 3 : 1, sub = (nch == 3 && quality < 90);
  int hs = sub ? 2 : 1;
  int mcuw = 8 * hs, mcuh = 8 * hs;
  int nmx = (w + mcuw - 1) / mcuw, nmy = (h + mcuh - 1) / mcuh;
  io_jenc dcl, dcc, acl, acc;
  io_jbw bw;
  int dcpred[3] = {0, 0, 0};
  int mx, my;
  unsigned char *planes[3];
  int pw = nmx * mcuw, ph = nmy * mcuh;
  int cpw = pw / hs;
  if (quality < 1) quality = 1;
  if (quality > 100) quality = 100;
  scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
  for (i = 0; i < 64; i++) {
    int a = (io_jq_luma[i] * scale + 50) / 100, b = (io_jq_chroma[i] * scale + 50) / 100;
    qt[0][i] = (unsigned char)(a < 1 ? 1 : a > 255 ? 255 : a);
    qt[1][i] = (unsigned char)(b < 1 ? 1 : b > 255 ? 255 : b);
  }
  /* planes: Y at full res padded; Cb/Cr box-averaged when subsampled */
  planes[0] = (unsigned char *)oc_malloc((size_t)pw * (size_t)ph);
  planes[1] = planes[2] = NULL;
  if (ncomp == 3) {
    int cph = ph / hs;
    unsigned char *cbf = (unsigned char *)oc_malloc((size_t)pw * (size_t)ph), *crf = (unsigned char *)oc_malloc((size_t)pw * (size_t)ph);
    int x, y;
    planes[1] = (unsigned char *)oc_malloc((size_t)cpw * (size_t)cph);
    planes[2] = (unsigned char *)oc_malloc((size_t)cpw * (size_t)cph);
    for (y = 0; y < ph; y++)
      for (x = 0; x < pw; x++) {
        int sx = x < w ? x : w - 1, sy = y < h ? y : h - 1;
        const unsigned char *p = px8 + ((size_t)sy * (size_t)w + (size_t)sx) * 3;
        int r = p[0], g = p[1], b = p[2];
        double yy = 0.299 * r + 0.587 * g + 0.114 * b;
        double cb = -0.168736 * r - 0.331264 * g + 0.5 * b + 128.0;
        double cr = 0.5 * r - 0.418688 * g - 0.081312 * b + 128.0;
        planes[0][(size_t)y * (size_t)pw + (size_t)x] = (unsigned char)(yy + 0.5 > 255 ? 255 : yy + 0.5);
        cbf[(size_t)y * (size_t)pw + (size_t)x] = (unsigned char)(cb + 0.5 > 255 ? 255 : cb + 0.5 < 0 ? 0 : cb + 0.5);
        crf[(size_t)y * (size_t)pw + (size_t)x] = (unsigned char)(cr + 0.5 > 255 ? 255 : cr + 0.5 < 0 ? 0 : cr + 0.5);
      }
    for (y = 0; y < cph; y++)
      for (x = 0; x < cpw; x++) {
        if (hs == 2) {
          size_t o = (size_t)(2 * y) * (size_t)pw + (size_t)(2 * x);
          planes[1][(size_t)y * (size_t)cpw + (size_t)x] = (unsigned char)((cbf[o] + cbf[o + 1] + cbf[o + pw] + cbf[o + pw + 1] + 2) >> 2);
          planes[2][(size_t)y * (size_t)cpw + (size_t)x] = (unsigned char)((crf[o] + crf[o + 1] + crf[o + pw] + crf[o + pw + 1] + 2) >> 2);
        } else {
          planes[1][(size_t)y * (size_t)cpw + (size_t)x] = cbf[(size_t)y * (size_t)pw + (size_t)x];
          planes[2][(size_t)y * (size_t)cpw + (size_t)x] = crf[(size_t)y * (size_t)pw + (size_t)x];
        }
      }
    free(cbf);
    free(crf);
  } else {
    int x, y;
    for (y = 0; y < ph; y++)
      for (x = 0; x < pw; x++) planes[0][(size_t)y * (size_t)pw + (size_t)x] = px8[(size_t)(y < h ? y : h - 1) * (size_t)w + (size_t)(x < w ? x : w - 1)];
  }
  /* headers */
  io_buf_byte(out, 0xFF);
  io_buf_byte(out, 0xD8);
  {
    static const unsigned char jfif[] = {0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 1, 0, 72, 0, 72, 0, 0};
    io_buf_put(out, jfif, sizeof jfif);
  }
  for (i = 0; i < (ncomp == 3 ? 2 : 1); i++) {
    int k;
    io_buf_byte(out, 0xFF);
    io_buf_byte(out, 0xDB);
    io_buf_byte(out, 0);
    io_buf_byte(out, 67);
    io_buf_byte(out, i);
    for (k = 0; k < 64; k++) io_buf_byte(out, qt[i][io_zigzag[k]]);
  }
  io_buf_byte(out, 0xFF);
  io_buf_byte(out, 0xC0);
  io_buf_byte(out, 0);
  io_buf_byte(out, 8 + 3 * ncomp);
  io_buf_byte(out, 8);
  io_buf_byte(out, h >> 8);
  io_buf_byte(out, h & 255);
  io_buf_byte(out, w >> 8);
  io_buf_byte(out, w & 255);
  io_buf_byte(out, ncomp);
  for (i = 0; i < ncomp; i++) {
    io_buf_byte(out, i + 1);
    io_buf_byte(out, i == 0 ? (hs << 4) | hs : 0x11);
    io_buf_byte(out, i == 0 ? 0 : 1);
  }
  {
    int tcs[4][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}};
    int t;
    const unsigned char *bits[4] = {io_jdc_l_bits, io_jac_l_bits, io_jdc_c_bits, io_jac_c_bits};
    const unsigned char *vals[4] = {io_jdc_l_vals, io_jac_l_vals, io_jdc_l_vals, io_jac_c_vals};
    int nv[4] = {12, 162, 12, 162};
    (void)tcs;
    for (t = 0; t < (ncomp == 3 ? 4 : 2); t++) {
      int cls = t & 1, id = t >> 1, k;
      /* order: DC0, AC0, DC1, AC1 */
      io_buf_byte(out, 0xFF);
      io_buf_byte(out, 0xC4);
      io_buf_byte(out, 0);
      io_buf_byte(out, 19 + nv[t]);
      io_buf_byte(out, (cls << 4) | id);
      for (k = 1; k <= 16; k++) io_buf_byte(out, bits[t][k]);
      io_buf_put(out, vals[t], (size_t)nv[t]);
    }
  }
  io_buf_byte(out, 0xFF);
  io_buf_byte(out, 0xDA);
  io_buf_byte(out, 0);
  io_buf_byte(out, 6 + 2 * ncomp);
  io_buf_byte(out, ncomp);
  for (i = 0; i < ncomp; i++) {
    io_buf_byte(out, i + 1);
    io_buf_byte(out, i == 0 ? 0x00 : 0x11);
  }
  io_buf_byte(out, 0);
  io_buf_byte(out, 63);
  io_buf_byte(out, 0);
  io_jenc_build(&dcl, io_jdc_l_bits, io_jdc_l_vals);
  io_jenc_build(&dcc, io_jdc_c_bits, io_jdc_l_vals);
  io_jenc_build(&acl, io_jac_l_bits, io_jac_l_vals);
  io_jenc_build(&acc, io_jac_c_bits, io_jac_c_vals);
  bw.o = out;
  bw.acc = 0;
  bw.n = 0;
  for (my = 0; my < nmy; my++)
    for (mx = 0; mx < nmx; mx++) {
      int ci;
      for (ci = 0; ci < ncomp; ci++) {
        int nbx = ci == 0 ? hs : 1, nby = ci == 0 ? hs : 1, bx, by;
        const io_jenc *dce = ci == 0 ? &dcl : &dcc, *ace = ci == 0 ? &acl : &acc;
        const unsigned char *q = ci == 0 ? qt[0] : qt[1];
        int stride = ci == 0 ? pw : cpw;
        for (by = 0; by < nby; by++)
          for (bx = 0; bx < nbx; bx++) {
            int blk[64], co[64], x, y, k, run = 0, diff, nb;
            int x0 = (mx * nbx + bx) * 8, y0 = (my * nby + by) * 8;
            for (y = 0; y < 8; y++)
              for (x = 0; x < 8; x++) blk[y * 8 + x] = planes[ci][(size_t)(y0 + y) * (size_t)stride + (size_t)(x0 + x)] - 128;
            io_jfdct(blk, co);
            for (k = 0; k < 64; k++) {
              int v = co[k], qq = q[k];
              co[k] = v < 0 ? -((-v + qq / 2) / qq) : (v + qq / 2) / qq;
            }
            diff = co[0] - dcpred[ci];
            dcpred[ci] = co[0];
            nb = io_jbits_of(diff);
            io_jput(&bw, dce->code[nb], dce->len[nb]);
            if (nb) io_jput(&bw, (unsigned)(diff < 0 ? diff - 1 : diff), nb);
            for (k = 1; k < 64; k++) {
              int v = co[io_zigzag[k]];
              if (v == 0) {
                run++;
              } else {
                while (run > 15) {
                  io_jput(&bw, ace->code[0xF0], ace->len[0xF0]);
                  run -= 16;
                }
                nb = io_jbits_of(v);
                io_jput(&bw, ace->code[(run << 4) | nb], ace->len[(run << 4) | nb]);
                io_jput(&bw, (unsigned)(v < 0 ? v - 1 : v), nb);
                run = 0;
              }
            }
            if (run > 0) io_jput(&bw, ace->code[0], ace->len[0]);
          }
      }
    }
  if (bw.n > 0) io_jput(&bw, 0x7F, 8 - bw.n);
  io_buf_byte(out, 0xFF);
  io_buf_byte(out, 0xD9);
  for (i = 0; i < 3; i++) free(planes[i]);
}
