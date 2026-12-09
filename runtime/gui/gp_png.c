/*
 * gp_png.c - PNG encoder for the octc GUI runtime (print/saveas/getframe).
 *
 * 8-bit RGB / RGBA, per-row adaptive filter (min sum of absolute values), own deflate:
 * LZ77 with hash chains + lazy matching, dynamic Huffman blocks (length limited to 15),
 * zlib wrapper (Adler-32), CRC-32 chunks. No external libraries.
 * Prefixes: gp_ (public, octgui.h)  gpi_ (private).
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ checksums */

static uint32_t gpi_crc_tab[256];
static int gpi_crc_ready;

static void gpi_crc_init(void) {
  uint32_t n, k, c;
  if (gpi_crc_ready) return;
  for (n = 0; n < 256; n++) {
    c = n;
    for (k = 0; k < 8; k++) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    gpi_crc_tab[n] = c;
  }
  gpi_crc_ready = 1;
}

static uint32_t gpi_crc_update(uint32_t crc, const uint8_t *p, size_t n) {
  size_t i;
  crc = ~crc;
  for (i = 0; i < n; i++) crc = gpi_crc_tab[(crc ^ p[i]) & 255u] ^ (crc >> 8);
  return ~crc;
}

static uint32_t gpi_adler32(const uint8_t *p, size_t n) {
  uint32_t a = 1, b = 0;
  while (n) {
    size_t k = n < 5552 ? n : 5552, i;
    for (i = 0; i < k; i++) { a += p[i]; b += a; }
    a %= 65521u;
    b %= 65521u;
    p += k;
    n -= k;
  }
  return (b << 16) | a;
}

/* ------------------------------------------------------------------ growable byte buffer + bit writer */

typedef struct {
  uint8_t *d;
  size_t n, cap;
  int fail;
  uint32_t bits;
  int nbits;
} gpi_buf;

static void gpi_reserve(gpi_buf *b, size_t extra) {
  if (b->fail) return;
  if (b->n + extra > b->cap) {
    size_t nc = b->cap ? b->cap : 4096;
    uint8_t *nd;
    while (nc < b->n + extra) nc *= 2;
    nd = (uint8_t *)realloc(b->d, nc);
    if (!nd) { b->fail = 1; return; }
    b->d = nd;
    b->cap = nc;
  }
}

static void gpi_put_bits(gpi_buf *b, uint32_t v, int n) {
  b->bits |= v << b->nbits;
  b->nbits += n;
  while (b->nbits >= 8) {
    gpi_reserve(b, 1);
    if (b->fail) return;
    b->d[b->n++] = (uint8_t)(b->bits & 255u);
    b->bits >>= 8;
    b->nbits -= 8;
  }
}

static void gpi_flush_bits(gpi_buf *b) {
  if (b->nbits > 0) gpi_put_bits(b, 0, 8 - b->nbits);
}

/* ------------------------------------------------------------------ Huffman */

typedef struct {
  uint32_t f;
  int sym;
} gpi_leaf;

static int gpi_leaf_cmp(const void *a, const void *b) {
  const gpi_leaf *x = (const gpi_leaf *)a, *y = (const gpi_leaf *)b;
  if (x->f != y->f) return x->f < y->f ? -1 : 1;
  return x->sym - y->sym;
}

/* Fill len[0..n) with Huffman code lengths (<= maxbits) for the given frequencies. Always yields at
   least two used symbols so that the code is complete. */
static void gpi_lengths(const uint32_t *freq, int n, int maxbits, uint8_t *len) {
  gpi_leaf lv[320];
  uint32_t fr[320];
  int nl = 0, i, tries;
  memset(len, 0, (size_t)n);
  for (i = 0; i < n; i++) fr[i] = freq[i];
  {
    int used = 0;
    for (i = 0; i < n; i++) used += fr[i] != 0;
    for (i = 0; i < n && used < 2; i++)
      if (!fr[i]) { fr[i] = 1; used++; }
  }
  for (tries = 0; tries < 40; tries++) {
    uint32_t nf[640];
    int par[640], qa, qb, nn, maxd = 0, depth[640];
    int leafidx[320];
    nl = 0;
    for (i = 0; i < n; i++)
      if (fr[i]) { lv[nl].f = fr[i]; lv[nl].sym = i; nl++; }
    qsort(lv, (size_t)nl, sizeof lv[0], gpi_leaf_cmp);
    for (i = 0; i < nl; i++) { nf[i] = lv[i].f; leafidx[i] = lv[i].sym; }
    /* two-queue Huffman construction: leaves [0,nl) sorted, internal nodes appended */
    qa = 0;
    qb = nl;
    nn = nl;
    while (nn < 2 * nl - 1) {
      int pick[2], k;
      for (k = 0; k < 2; k++) {
        if (qa < nl && (qb >= nn || nf[qa] <= nf[qb])) pick[k] = qa++;
        else pick[k] = qb++;
      }
      nf[nn] = nf[pick[0]] + nf[pick[1]];
      par[pick[0]] = nn;
      par[pick[1]] = nn;
      nn++;
    }
    depth[nn - 1] = 0;
    for (i = nn - 2; i >= 0; i--) depth[i] = depth[par[i]] + 1;
    for (i = 0; i < nl; i++)
      if (depth[i] > maxd) maxd = depth[i];
    if (maxd <= maxbits) {
      for (i = 0; i < nl; i++) len[leafidx[i]] = (uint8_t)depth[i];
      return;
    }
    for (i = 0; i < n; i++)
      if (fr[i]) fr[i] = (fr[i] + 1) >> 1;
  }
  /* unreachable in practice: fall back to flat lengths */
  for (i = 0; i < nl; i++) len[lv[i].sym] = (uint8_t)maxbits;
}

static void gpi_codes(const uint8_t *len, int n, uint16_t *code) {
  int cnt[16], next[16], i, c = 0, b;
  memset(cnt, 0, sizeof cnt);
  for (i = 0; i < n; i++) cnt[len[i]]++;
  cnt[0] = 0;
  for (b = 1; b < 16; b++) {
    c = (c + cnt[b - 1]) << 1;
    next[b] = c;
  }
  for (i = 0; i < n; i++) {
    int l = len[i];
    if (l) {
      int cd = next[l]++, r = 0, k;
      for (k = 0; k < l; k++) { r = (r << 1) | (cd & 1); cd >>= 1; }
      code[i] = (uint16_t)r; /* already bit-reversed for LSB-first output */
    } else {
      code[i] = 0;
    }
  }
}

/* ------------------------------------------------------------------ deflate */

static const uint16_t gpi_lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                       35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t gpi_lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t gpi_dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                       1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t gpi_dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
static uint8_t gpi_lcode[259]; /* match length -> length symbol index 0..28 */
static int gpi_lcode_ready;

static int gpi_dcode(unsigned dist) { /* dist 1..32768 -> 0..29 */
  int lo = 0, hi = 29;
  while (lo < hi) {
    int mid = (lo + hi + 1) / 2;
    if (gpi_dbase[mid] <= dist) lo = mid; else hi = mid - 1;
  }
  return lo;
}

#define GPI_BLOCK_TOKENS 65536

typedef struct {
  uint16_t *tl; /* literal (0..255) or match length (3..258) */
  uint16_t *td; /* 0 = literal, else distance */
  int n;
} gpi_tok;

static void gpi_write_block(gpi_buf *o, const gpi_tok *t, int final) {
  uint32_t lf[288], df[32], cf[19];
  uint8_t ll[288], dl[32], cl[19], rl[320];
  uint16_t lc[288], dc[32], cc[19];
  int i, hlit, hdist, hclen, nrl = 0, k;
  uint8_t rle_sym[320], rle_ext[320];
  int nrle = 0;
  static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  memset(lf, 0, sizeof lf);
  memset(df, 0, sizeof df);
  memset(cf, 0, sizeof cf);
  for (i = 0; i < t->n; i++) {
    if (!t->td[i]) lf[t->tl[i]]++;
    else {
      lf[257 + gpi_lcode[t->tl[i]]]++;
      df[gpi_dcode(t->td[i])]++;
    }
  }
  lf[256] = 1;
  gpi_lengths(lf, 286, 15, ll);
  gpi_lengths(df, 30, 15, dl);
  memset(ll + 286, 0, 2);
  memset(dl + 30, 0, 2);
  gpi_codes(ll, 288, lc);
  gpi_codes(dl, 32, dc);
  hlit = 286;
  while (hlit > 257 && ll[hlit - 1] == 0) hlit--;
  hdist = 30;
  while (hdist > 1 && dl[hdist - 1] == 0) hdist--;
  for (i = 0; i < hlit; i++) rl[nrl++] = ll[i];
  for (i = 0; i < hdist; i++) rl[nrl++] = dl[i];
  for (i = 0; i < nrl;) {
    int v = rl[i], run = 1;
    while (i + run < nrl && rl[i + run] == v) run++;
    if (v == 0 && run >= 3) {
      int r = run > 138 ? 138 : run;
      if (r >= 11) { rle_sym[nrle] = 18; rle_ext[nrle++] = (uint8_t)(r - 11); }
      else { rle_sym[nrle] = 17; rle_ext[nrle++] = (uint8_t)(r - 3); }
      cf[rle_sym[nrle - 1]]++;
      i += r;
    } else if (v != 0 && run >= 4) {
      rle_sym[nrle] = (uint8_t)v; rle_ext[nrle++] = 255; cf[v]++;
      i++;
      run--;
      while (run >= 3) {
        int r = run > 6 ? 6 : run;
        rle_sym[nrle] = 16; rle_ext[nrle++] = (uint8_t)(r - 3); cf[16]++;
        i += r;
        run -= r;
      }
    } else {
      rle_sym[nrle] = (uint8_t)v; rle_ext[nrle++] = 255; cf[v]++;
      i++;
    }
  }
  gpi_lengths(cf, 19, 7, cl);
  gpi_codes(cl, 19, cc);
  hclen = 19;
  while (hclen > 4 && cl[order[hclen - 1]] == 0) hclen--;
  gpi_put_bits(o, (uint32_t)(final ? 1 : 0), 1);
  gpi_put_bits(o, 2, 2);
  gpi_put_bits(o, (uint32_t)(hlit - 257), 5);
  gpi_put_bits(o, (uint32_t)(hdist - 1), 5);
  gpi_put_bits(o, (uint32_t)(hclen - 4), 4);
  for (i = 0; i < hclen; i++) gpi_put_bits(o, cl[order[i]], 3);
  for (k = 0; k < nrle; k++) {
    int s = rle_sym[k];
    gpi_put_bits(o, cc[s], cl[s]);
    if (s == 16) gpi_put_bits(o, rle_ext[k], 2);
    else if (s == 17) gpi_put_bits(o, rle_ext[k], 3);
    else if (s == 18) gpi_put_bits(o, rle_ext[k], 7);
  }
  for (i = 0; i < t->n; i++) {
    if (!t->td[i]) {
      int s = t->tl[i];
      gpi_put_bits(o, lc[s], ll[s]);
    } else {
      int lcd = gpi_lcode[t->tl[i]], s = 257 + lcd, dcd = gpi_dcode(t->td[i]);
      gpi_put_bits(o, lc[s], ll[s]);
      if (gpi_lext[lcd]) gpi_put_bits(o, (uint32_t)(t->tl[i] - gpi_lbase[lcd]), gpi_lext[lcd]);
      gpi_put_bits(o, dc[dcd], dl[dcd]);
      if (gpi_dext[dcd]) gpi_put_bits(o, (uint32_t)(t->td[i] - gpi_dbase[dcd]), gpi_dext[dcd]);
    }
  }
  gpi_put_bits(o, lc[256], ll[256]);
}

#define GPI_HBITS 15
#define GPI_HSIZE (1 << GPI_HBITS)
#define GPI_WSIZE 32768

static uint32_t gpi_hash3(const uint8_t *p) {
  return (((uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]) * 2654435761u) >> (32 - GPI_HBITS);
}

static void gpi_insert(const uint8_t *d, size_t pos, size_t n, int32_t *head, int32_t *prev) {
  uint32_t h;
  if (pos + 3 > n) return;
  h = gpi_hash3(d + pos);
  prev[pos & (GPI_WSIZE - 1)] = head[h];
  head[h] = (int32_t)pos;
}
/* Returns best match length (>= 3) and sets *dist, or 0. */
static int gpi_longest(const uint8_t *d, size_t pos, size_t n, const int32_t *head, const int32_t *prev, int chain,
                       int nice, int *dist) {
  int best = 0, maxlen = (int)(n - pos < 258 ? n - pos : 258);
  int32_t cand;
  if (maxlen < 3) return 0;
  cand = head[gpi_hash3(d + pos)];
  while (cand >= 0 && chain-- > 0) {
    size_t c = (size_t)cand;
    int l;
    if (pos - c > GPI_WSIZE) break;
    if (d[c + (size_t)best] == d[pos + (size_t)best] || best == 0) {
      l = 0;
      while (l < maxlen && d[c + (size_t)l] == d[pos + (size_t)l]) l++;
      if (l > best) {
        best = l;
        *dist = (int)(pos - c);
        if (l >= nice || l == maxlen) break;
      }
    }
    cand = prev[c & (GPI_WSIZE - 1)];
    if (cand >= 0 && (size_t)cand >= c) break;
  }
  return best >= 3 ? best : 0;
}

/* zlib stream (header + deflate + adler32) of d[0..n) appended to o */
static int gpi_zlib(gpi_buf *o, const uint8_t *d, size_t n) {
  int32_t *head, *prev;
  gpi_tok t;
  size_t pos = 0;
  uint32_t ad;
  int i;
  if (!gpi_lcode_ready) {
    int c;
    for (c = 0; c < 29; c++) {
      int l;
      int hi = (c == 28) ? 258 : gpi_lbase[c + 1] - 1;
      for (l = gpi_lbase[c]; l <= hi; l++) gpi_lcode[l] = (uint8_t)c;
    }
    gpi_lcode[258] = 28;
    gpi_lcode_ready = 1;
  }
  head = (int32_t *)malloc(sizeof(int32_t) * GPI_HSIZE);
  prev = (int32_t *)malloc(sizeof(int32_t) * GPI_WSIZE);
  t.tl = (uint16_t *)malloc(sizeof(uint16_t) * GPI_BLOCK_TOKENS);
  t.td = (uint16_t *)malloc(sizeof(uint16_t) * GPI_BLOCK_TOKENS);
  t.n = 0;
  if (!head || !prev || !t.tl || !t.td) { free(head); free(prev); free(t.tl); free(t.td); return 0; }
  memset(head, 0xFF, sizeof(int32_t) * GPI_HSIZE);
  memset(prev, 0xFF, sizeof(int32_t) * GPI_WSIZE);
  gpi_put_bits(o, 0x78, 8);
  gpi_put_bits(o, 0x9C, 8);
  while (pos < n) {
    int dist = 0, len = 0, hashed = 0;
    if (pos + 3 <= n) len = gpi_longest(d, pos, n, head, prev, 32, 128, &dist);
    if (len >= 3 && len < 40 && pos + 4 <= n) { /* lazy evaluation */
      int dist2 = 0, len2;
      gpi_insert(d, pos, n, head, prev);
      len2 = gpi_longest(d, pos + 1, n, head, prev, 16, 128, &dist2);
      if (len2 > len + 1) {
        t.tl[t.n] = d[pos];
        t.td[t.n++] = 0;
        if (t.n == GPI_BLOCK_TOKENS) { gpi_write_block(o, &t, 0); t.n = 0; }
        pos++;
        len = len2;
        dist = dist2;
      } else {
        hashed = 1;
      }
    }
    if (len >= 3) {
      t.tl[t.n] = (uint16_t)len;
      t.td[t.n++] = (uint16_t)dist;
      if (t.n == GPI_BLOCK_TOKENS) { gpi_write_block(o, &t, 0); t.n = 0; }
      if (!hashed) gpi_insert(d, pos, n, head, prev);
      if (len > 64) { /* long match (runs): sparse insertion for speed, always index the tail */
        for (i = 1; i < len; i += (i < 8 ? 1 : 4)) gpi_insert(d, pos + (size_t)i, n, head, prev);
        for (i = len - 3; i < len; i++) gpi_insert(d, pos + (size_t)i, n, head, prev);
      } else {
        for (i = 1; i < len; i++) gpi_insert(d, pos + (size_t)i, n, head, prev);
      }
      pos += (size_t)len;
    } else {
      if (!hashed) gpi_insert(d, pos, n, head, prev);
      t.tl[t.n] = d[pos];
      t.td[t.n++] = 0;
      if (t.n == GPI_BLOCK_TOKENS) { gpi_write_block(o, &t, 0); t.n = 0; }
      pos++;
    }
  }  gpi_write_block(o, &t, 1);
  gpi_flush_bits(o);
  ad = gpi_adler32(d, n);
  gpi_put_bits(o, ad >> 24, 8);
  gpi_put_bits(o, (ad >> 16) & 255u, 8);
  gpi_put_bits(o, (ad >> 8) & 255u, 8);
  gpi_put_bits(o, ad & 255u, 8);
  free(head);
  free(prev);
  free(t.tl);
  free(t.td);
  return !o->fail;
}

/* ------------------------------------------------------------------ PNG */

static int gpi_paeth(int a, int b, int c) {
  int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
}

static void gpi_put32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
}

static int gpi_chunk(FILE *fp, const char *type, const uint8_t *data, size_t n) {
  uint8_t hdr[8], tail[4];
  uint32_t crc;
  gpi_put32(hdr, (uint32_t)n);
  memcpy(hdr + 4, type, 4);
  crc = gpi_crc_update(0, (const uint8_t *)type, 4);
  if (n) crc = gpi_crc_update(crc, data, n);
  gpi_put32(tail, crc);
  if (fwrite(hdr, 1, 8, fp) != 8) return 0;
  if (n && fwrite(data, 1, n, fp) != n) return 0;
  return fwrite(tail, 1, 4, fp) == 4;
}

static int gp_write_png(const char *path, const uint32_t *argb, int w, int h, int alpha) {
  int bpp = alpha ? 4 : 3, y, x, rc = -1;
  size_t rowb, rawn;
  uint8_t *raw = NULL, *cur[5] = {0, 0, 0, 0, 0}, *prior = NULL;
  gpi_buf z;
  FILE *fp = NULL;
  uint8_t ihdr[13];
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (!path || !argb || w <= 0 || h <= 0 || (double)w * (double)h * 4.0 > 2.0e9) return -1;
  gpi_crc_init();
  rowb = (size_t)w * (size_t)bpp;
  rawn = (rowb + 1) * (size_t)h;
  memset(&z, 0, sizeof z);
  raw = (uint8_t *)malloc(rawn);
  prior = (uint8_t *)calloc(rowb, 1);
  for (y = 0; y < 5; y++) cur[y] = (uint8_t *)malloc(rowb + 1);
  if (!raw || !prior || !cur[0] || !cur[1] || !cur[2] || !cur[3] || !cur[4]) goto done;
  {
    uint8_t *pix = (uint8_t *)malloc(rowb);
    uint8_t *prev_pix = prior;
    if (!pix) goto done;
    for (y = 0; y < h; y++) {
      const uint32_t *src = argb + (size_t)y * (size_t)w;
      uint8_t *out = raw + (size_t)y * (rowb + 1);
      size_t i;
      long best = -1;
      int bf = 0, f;
      for (x = 0; x < w; x++) {
        uint32_t v = src[x];
        pix[(size_t)x * (size_t)bpp] = (uint8_t)(v >> 16);
        pix[(size_t)x * (size_t)bpp + 1] = (uint8_t)(v >> 8);
        pix[(size_t)x * (size_t)bpp + 2] = (uint8_t)v;
        if (alpha) pix[(size_t)x * 4 + 3] = (uint8_t)(v >> 24);
      }
      for (f = 0; f < 5; f++) {
        uint8_t *c = cur[f] + 1;
        long sum = 0;
        size_t bp = (size_t)bpp;
        switch (f) {
        case 0:
          for (i = 0; i < rowb; i++) { int v = pix[i]; c[i] = (uint8_t)v; sum += v < 128 ? v : 256 - v; }
          break;
        case 1:
          for (i = 0; i < rowb; i++) {
            int v = (uint8_t)(pix[i] - (i >= bp ? pix[i - bp] : 0));
            c[i] = (uint8_t)v; sum += v < 128 ? v : 256 - v;
          }
          break;
        case 2:
          for (i = 0; i < rowb; i++) { int v = (uint8_t)(pix[i] - prev_pix[i]); c[i] = (uint8_t)v; sum += v < 128 ? v : 256 - v; }
          break;
        case 3:
          for (i = 0; i < rowb; i++) {
            int a = i >= bp ? pix[i - bp] : 0, v = (uint8_t)(pix[i] - ((a + prev_pix[i]) >> 1));
            c[i] = (uint8_t)v; sum += v < 128 ? v : 256 - v;
          }
          break;
        default:
          for (i = 0; i < rowb; i++) {
            int a = i >= bp ? pix[i - bp] : 0, cc = i >= bp ? prev_pix[i - bp] : 0;
            int v = (uint8_t)(pix[i] - gpi_paeth(a, prev_pix[i], cc));
            c[i] = (uint8_t)v; sum += v < 128 ? v : 256 - v;
          }
          break;
        }
        if (best < 0 || sum < best) { best = sum; bf = f; }
      }      out[0] = (uint8_t)bf;
      memcpy(out + 1, cur[bf] + 1, rowb);
      memcpy(prior, pix, rowb);
      prev_pix = prior;
    }
    free(pix);
  }
  if (!gpi_zlib(&z, raw, rawn)) goto done;
  fp = fopen(path, "wb");
  if (!fp) goto done;
  gpi_put32(ihdr, (uint32_t)w);
  gpi_put32(ihdr + 4, (uint32_t)h);
  ihdr[8] = 8;
  ihdr[9] = (uint8_t)(alpha ? 6 : 2);
  ihdr[10] = ihdr[11] = ihdr[12] = 0;
  if (fwrite(sig, 1, 8, fp) != 8) goto done;
  if (!gpi_chunk(fp, "IHDR", ihdr, 13)) goto done;
  {
    size_t off = 0;
    while (off < z.n) {
      size_t k = z.n - off > 1048576u ? 1048576u : z.n - off;
      if (!gpi_chunk(fp, "IDAT", z.d + off, k)) goto done;
      off += k;
    }
  }
  if (!gpi_chunk(fp, "IEND", NULL, 0)) goto done;
  rc = 0;
done:
  if (fp && fclose(fp) != 0) rc = -1;
  if (rc != 0 && fp) remove(path);
  for (y = 0; y < 5; y++) free(cur[y]);
  free(raw);
  free(prior);
  free(z.d);
  return rc;
}

#undef GPI_BLOCK_TOKENS
#undef GPI_HBITS
#undef GPI_HSIZE
#undef GPI_WSIZE
