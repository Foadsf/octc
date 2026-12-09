/*
 * io_zlib.c - self-contained deflate/inflate, zlib and gzip containers, CRC-32.
 * Part of octrt_io.c (included, not compiled on its own). All names are io_ prefixed.
 */

typedef struct {
  unsigned char *p;
  size_t n, cap;
} io_buf;

static void io_buf_reserve(io_buf *b, size_t extra) {
  if (b->n + extra > b->cap) {
    size_t nc = b->cap ? b->cap : 256;
    while (nc < b->n + extra) nc *= 2;
    b->p = (unsigned char *)oc_realloc(b->p, nc);
    b->cap = nc;
  }
}
static void io_buf_put(io_buf *b, const void *d, size_t n) {
  if (!n) return;
  io_buf_reserve(b, n);
  memcpy(b->p + b->n, d, n);
  b->n += n;
}
static void io_buf_byte(io_buf *b, int c) {
  io_buf_reserve(b, 1);
  b->p[b->n++] = (unsigned char)c;
}
static void io_buf_le16(io_buf *b, unsigned v) {
  io_buf_byte(b, (int)(v & 255));
  io_buf_byte(b, (int)((v >> 8) & 255));
}
static void io_buf_le32(io_buf *b, uint32_t v) {
  io_buf_le16(b, v & 0xffff);
  io_buf_le16(b, v >> 16);
}
static void io_buf_be32(io_buf *b, uint32_t v) {
  io_buf_byte(b, (int)(v >> 24));
  io_buf_byte(b, (int)((v >> 16) & 255));
  io_buf_byte(b, (int)((v >> 8) & 255));
  io_buf_byte(b, (int)(v & 255));
}
static void io_buf_free(io_buf *b) {
  free(b->p);
  b->p = NULL;
  b->n = b->cap = 0;
}

/* ---- checksums ---- */
static uint32_t io_crc_tab[256];
static int io_crc_ready = 0;
static uint32_t io_crc32(uint32_t crc, const unsigned char *p, size_t n) {
  size_t i;
  if (!io_crc_ready) {
    uint32_t c;
    int k;
    unsigned j;
    for (j = 0; j < 256; j++) {
      c = j;
      for (k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      io_crc_tab[j] = c;
    }
    io_crc_ready = 1;
  }
  crc = ~crc;
  for (i = 0; i < n; i++) crc = io_crc_tab[(crc ^ p[i]) & 255] ^ (crc >> 8);
  return ~crc;
}
static uint32_t io_adler32(uint32_t a, const unsigned char *p, size_t n) {
  uint32_t s1 = a & 0xffff, s2 = a >> 16;
  size_t i;
  for (i = 0; i < n; i++) {
    s1 = (s1 + p[i]) % 65521u;
    s2 = (s2 + s1) % 65521u;
  }
  return (s2 << 16) | s1;
}

/* ---- inflate ---- */
typedef struct {
  const unsigned char *in;
  size_t len, pos;
  uint32_t bitbuf;
  int bitcnt;
  io_buf *out;
} io_infl;

typedef struct {
  short count[16];
  short symbol[288];
} io_huff;

static int io_bits(io_infl *s, int need) {
  long val = s->bitbuf;
  while (s->bitcnt < need) {
    if (s->pos >= s->len) return -1;
    val |= (long)s->in[s->pos++] << s->bitcnt;
    s->bitcnt += 8;
  }
  s->bitbuf = (uint32_t)(val >> need);
  s->bitcnt -= need;
  return (int)(val & ((1L << need) - 1));
}

static int io_decode(io_infl *s, const io_huff *h) {
  int len, code = 0, first = 0, count, index = 0;
  for (len = 1; len <= 15; len++) {
    int b = io_bits(s, 1);
    if (b < 0) return -1;
    code |= b;
    count = h->count[len];
    if (code - count < first) return h->symbol[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }
  return -2;
}

static int io_construct(io_huff *h, const short *length, int n) {
  int symbol, len, left;
  short offs[16];
  for (len = 0; len <= 15; len++) h->count[len] = 0;
  for (symbol = 0; symbol < n; symbol++) h->count[length[symbol]]++;
  if (h->count[0] == n) return 0;
  left = 1;
  for (len = 1; len <= 15; len++) {
    left <<= 1;
    left -= h->count[len];
    if (left < 0) return left;
  }
  offs[1] = 0;
  for (len = 1; len < 15; len++) offs[len + 1] = (short)(offs[len] + h->count[len]);
  for (symbol = 0; symbol < n; symbol++)
    if (length[symbol] != 0) h->symbol[offs[length[symbol]]++] = (short)symbol;
  return left;
}

static const short io_lbase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const short io_lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const short io_dbase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                   193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const short io_dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static int io_codes(io_infl *s, const io_huff *lencode, const io_huff *distcode) {
  int symbol, len, dist;
  for (;;) {
    symbol = io_decode(s, lencode);
    if (symbol < 0) return symbol;
    if (symbol < 256) {
      io_buf_byte(s->out, symbol);
    } else if (symbol == 256) {
      return 0;
    } else {
      int e;
      symbol -= 257;
      if (symbol >= 29) return -10;
      e = io_bits(s, io_lext[symbol]);
      if (e < 0) return -1;
      len = io_lbase[symbol] + e;
      symbol = io_decode(s, distcode);
      if (symbol < 0) return symbol;
      if (symbol >= 30) return -10;
      e = io_bits(s, io_dext[symbol]);
      if (e < 0) return -1;
      dist = io_dbase[symbol] + e;
      if ((size_t)dist > s->out->n) return -11;
      io_buf_reserve(s->out, (size_t)len);
      {
        unsigned char *d = s->out->p + s->out->n;
        const unsigned char *src = d - dist;
        while (len--) *d++ = *src++;
        s->out->n = (size_t)(d - s->out->p);
      }
    }
  }
}

/* Inflate a raw deflate stream. Returns 0 on success; *used = bytes consumed. */
static int io_inflate(const unsigned char *src, size_t srclen, io_buf *out, size_t *used) {
  io_infl s;
  int last, type, err = 0;
  s.in = src;
  s.len = srclen;
  s.pos = 0;
  s.bitbuf = 0;
  s.bitcnt = 0;
  s.out = out;
  do {
    last = io_bits(&s, 1);
    type = io_bits(&s, 2);
    if (last < 0 || type < 0) {
      err = -1;
      break;
    }
    if (type == 0) {
      unsigned len, nlen;
      s.bitbuf = 0;
      s.bitcnt = 0;
      if (s.pos + 4 > s.len) {
        err = -1;
        break;
      }
      len = s.in[s.pos] | (unsigned)(s.in[s.pos + 1] << 8);
      nlen = s.in[s.pos + 2] | (unsigned)(s.in[s.pos + 3] << 8);
      s.pos += 4;
      if (len != (~nlen & 0xffff)) {
        err = -12;
        break;
      }
      if (s.pos + len > s.len) {
        err = -1;
        break;
      }
      io_buf_put(out, s.in + s.pos, len);
      s.pos += len;
    } else if (type == 1) {
      static io_huff lc, dc;
      static int ready = 0;
      if (!ready) {
        short lengths[288];
        int sym;
        for (sym = 0; sym < 144; sym++) lengths[sym] = 8;
        for (; sym < 256; sym++) lengths[sym] = 9;
        for (; sym < 280; sym++) lengths[sym] = 7;
        for (; sym < 288; sym++) lengths[sym] = 8;
        io_construct(&lc, lengths, 288);
        for (sym = 0; sym < 30; sym++) lengths[sym] = 5;
        io_construct(&dc, lengths, 30);
        ready = 1;
      }
      err = io_codes(&s, &lc, &dc);
    } else if (type == 2) {
      static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
      short lengths[320];
      io_huff lc, dc, cc;
      int nlen, ndist, ncode, index, i;
      nlen = io_bits(&s, 5);
      ndist = io_bits(&s, 5);
      ncode = io_bits(&s, 4);
      if (nlen < 0 || ndist < 0 || ncode < 0) {
        err = -1;
        break;
      }
      nlen += 257;
      ndist += 1;
      ncode += 4;
      if (nlen > 286 || ndist > 30) {
        err = -13;
        break;
      }
      for (index = 0; index < ncode; index++) {
        i = io_bits(&s, 3);
        if (i < 0) {
          err = -1;
          break;
        }
        lengths[order[index]] = (short)i;
      }
      if (err) break;
      for (; index < 19; index++) lengths[order[index]] = 0;
      if (io_construct(&cc, lengths, 19) != 0) {
        err = -14;
        break;
      }
      index = 0;
      while (index < nlen + ndist) {
        int symbol = io_decode(&s, &cc);
        if (symbol < 0) {
          err = symbol;
          break;
        }
        if (symbol < 16) {
          lengths[index++] = (short)symbol;
        } else {
          int len = 0, rep;
          if (symbol == 16) {
            if (index == 0) {
              err = -15;
              break;
            }
            len = lengths[index - 1];
            rep = io_bits(&s, 2);
            if (rep >= 0) rep += 3;
          } else if (symbol == 17) {
            rep = io_bits(&s, 3);
            if (rep >= 0) rep += 3;
          } else {
            rep = io_bits(&s, 7);
            if (rep >= 0) rep += 11;
          }
          if (rep < 0) {
            err = -1;
            break;
          }
          if (index + rep > nlen + ndist) {
            err = -16;
            break;
          }
          while (rep--) lengths[index++] = (short)len;
        }
      }
      if (err) break;
      if (lengths[256] == 0) {
        err = -17;
        break;
      }
      {
        int e1 = io_construct(&lc, lengths, nlen);
        int e2;
        if (e1 < 0 || (e1 > 0 && nlen - lc.count[0] != 1)) {
          err = -18;
          break;
        }
        e2 = io_construct(&dc, lengths + nlen, ndist);
        if (e2 < 0 || (e2 > 0 && ndist - dc.count[0] != 1)) {
          err = -19;
          break;
        }
      }
      err = io_codes(&s, &lc, &dc);
    } else {
      err = -20;
    }
    if (err) break;
  } while (!last);
  if (used) *used = s.pos;
  return err;
}

/* ---- deflate ---- */
#define IO_WSIZE 32768
#define IO_HBITS 15
#define IO_HSIZE (1 << IO_HBITS)

typedef struct {
  uint16_t lit;   /* literal byte, or match length-3 when dist != 0 */
  uint16_t dist;  /* 0 for literal */
} io_tok;

typedef struct {
  io_buf *o;
  uint32_t acc;
  int nacc;
} io_bw;

static void io_bw_put(io_bw *w, uint32_t v, int n) {
  w->acc |= v << w->nacc;
  w->nacc += n;
  while (w->nacc >= 8) {
    io_buf_byte(w->o, (int)(w->acc & 255));
    w->acc >>= 8;
    w->nacc -= 8;
  }
}
static void io_bw_flush(io_bw *w) {
  if (w->nacc > 0) io_buf_byte(w->o, (int)(w->acc & 255));
  w->acc = 0;
  w->nacc = 0;
}

static int io_len_sym(int len, int *ebits, int *eval) {
  int i;
  for (i = 28; i >= 0; i--)
    if (len >= io_lbase[i]) {
      *ebits = io_lext[i];
      *eval = len - io_lbase[i];
      return 257 + i;
    }
  *ebits = 0;
  *eval = 0;
  return 257;
}
static int io_dist_sym(int d, int *ebits, int *eval) {
  int i;
  for (i = 29; i >= 0; i--)
    if (d >= io_dbase[i]) {
      *ebits = io_dext[i];
      *eval = d - io_dbase[i];
      return i;
    }
  *ebits = 0;
  *eval = 0;
  return 0;
}

/* Build length-limited Huffman code lengths for freq[0..n-1]. */
static void io_huff_lengths(const uint32_t *freq0, int n, int limit, unsigned char *lens) {
  uint32_t freq[320];
  int i;
  for (i = 0; i < n; i++) freq[i] = freq0[i];
  for (;;) {
    int heap[640], hn = 0, nnodes = n, maxlen = 0;
    uint32_t w[640];
    int parent[640];
    int used = 0;
    for (i = 0; i < n; i++) {
      w[i] = freq[i];
      parent[i] = -1;
      lens[i] = 0;
      if (freq[i]) used++;
    }
    if (used == 0) return;
    if (used == 1) {
      for (i = 0; i < n; i++)
        if (freq[i]) lens[i] = 1;
      return;
    }
/* min-heap by weight */
#define IO_SIFT_UP(k)                                              \
  do {                                                             \
    int c_ = (k);                                                  \
    while (c_ > 0) {                                               \
      int p_ = (c_ - 1) / 2;                                       \
      if (w[heap[p_]] <= w[heap[c_]]) break;                       \
      { int t_ = heap[p_]; heap[p_] = heap[c_]; heap[c_] = t_; }   \
      c_ = p_;                                                     \
    }                                                              \
  } while (0)
    for (i = 0; i < n; i++)
      if (freq[i]) {
        heap[hn] = i;
        IO_SIFT_UP(hn);
        hn++;
      }
    while (hn > 1) {
      int a, b, k;
      a = heap[0];
      heap[0] = heap[--hn];
      k = 0;
      for (;;) {
        int l = 2 * k + 1, r = l + 1, m = k;
        if (l < hn && w[heap[l]] < w[heap[m]]) m = l;
        if (r < hn && w[heap[r]] < w[heap[m]]) m = r;
        if (m == k) break;
        { int t = heap[m]; heap[m] = heap[k]; heap[k] = t; }
        k = m;
      }
      b = heap[0];
      w[nnodes] = w[a] + w[b];
      parent[nnodes] = -1;
      parent[a] = nnodes;
      parent[b] = nnodes;
      heap[0] = nnodes++;
      k = 0;
      for (;;) {
        int l = 2 * k + 1, r = l + 1, m = k;
        if (l < hn && w[heap[l]] < w[heap[m]]) m = l;
        if (r < hn && w[heap[r]] < w[heap[m]]) m = r;
        if (m == k) break;
        { int t = heap[m]; heap[m] = heap[k]; heap[k] = t; }
        k = m;
      }
    }
    for (i = 0; i < n; i++)
      if (freq[i]) {
        int d = 0, p = i;
        while (parent[p] >= 0) {
          p = parent[p];
          d++;
        }
        lens[i] = (unsigned char)d;
        if (d > maxlen) maxlen = d;
      }
    if (maxlen <= limit) return;
    for (i = 0; i < n; i++)
      if (freq[i]) freq[i] = (freq[i] + 1) / 2;
  }
}

static void io_canon_codes(const unsigned char *lens, int n, uint16_t *codes) {
  int bl_count[16], next[16], i, code = 0;
  memset(bl_count, 0, sizeof bl_count);
  for (i = 0; i < n; i++) bl_count[lens[i]]++;
  bl_count[0] = 0;
  for (i = 1; i <= 15; i++) {
    code = (code + bl_count[i - 1]) << 1;
    next[i] = code;
  }
  for (i = 0; i < n; i++) {
    int l = lens[i];
    if (l) {
      int c = next[l]++, r = 0, k;
      for (k = 0; k < l; k++) {
        r = (r << 1) | (c & 1);
        c >>= 1;
      }
      codes[i] = (uint16_t)r; /* bit-reversed for LSB-first output */
    } else {
      codes[i] = 0;
    }
  }
}

static void io_emit_block(io_bw *w, const io_tok *t, size_t nt, int last, const unsigned char *raw, size_t rawlen) {
  uint32_t lf[286], df[30], cf[19];
  unsigned char ll[286], dl[30], cl[19], seq[286 + 30];
  uint16_t lc[286], dc[30], cc[19];
  size_t i;
  int nlen, ndist, ncl, k, e, ev, nseq;
  size_t dyn_bits, fix_bits;
  static const int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  struct {
    unsigned char sym, extra, ebits;
  } rl[286 + 30];
  int nrl = 0;

  memset(lf, 0, sizeof lf);
  memset(df, 0, sizeof df);
  lf[256] = 1;
  for (i = 0; i < nt; i++) {
    if (t[i].dist == 0) {
      lf[t[i].lit]++;
    } else {
      int s = io_len_sym(t[i].lit + 3, &e, &ev);
      lf[s]++;
      s = io_dist_sym(t[i].dist, &e, &ev);
      df[s]++;
    }
  }
  io_huff_lengths(lf, 286, 15, ll);
  io_huff_lengths(df, 30, 15, dl);
  /* a lone distance code must still be a complete code: give it a sibling */
  {
    int nd = 0;
    for (k = 0; k < 30; k++)
      if (dl[k]) nd++;
    if (nd == 0) dl[0] = 1;
    if (nd == 1) {
      for (k = 0; k < 30; k++)
        if (dl[k]) break;
      dl[k == 0 ? 1 : 0] = 1;
    }
  }
  nlen = 286;
  while (nlen > 257 && ll[nlen - 1] == 0) nlen--;
  ndist = 30;
  while (ndist > 1 && dl[ndist - 1] == 0) ndist--;
  nseq = 0;
  for (k = 0; k < nlen; k++) seq[nseq++] = ll[k];
  for (k = 0; k < ndist; k++) seq[nseq++] = dl[k];
  /* run-length encode code lengths */
  for (k = 0; k < nseq;) {
    int run = 1;
    while (k + run < nseq && seq[k + run] == seq[k]) run++;
    if (seq[k] == 0 && run >= 3) {
      int r = run > 138 ? 138 : run;
      if (r >= 11) {
        rl[nrl].sym = 18;
        rl[nrl].extra = (unsigned char)(r - 11);
        rl[nrl].ebits = 7;
      } else {
        rl[nrl].sym = 17;
        rl[nrl].extra = (unsigned char)(r - 3);
        rl[nrl].ebits = 3;
      }
      nrl++;
      k += r;
    } else if (seq[k] != 0 && run >= 4) {
      int r;
      rl[nrl].sym = seq[k];
      rl[nrl].ebits = 0;
      nrl++;
      k++;
      run--;
      while (run >= 3) {
        r = run > 6 ? 6 : run;
        rl[nrl].sym = 16;
        rl[nrl].extra = (unsigned char)(r - 3);
        rl[nrl].ebits = 2;
        nrl++;
        k += r;
        run -= r;
      }
    } else {
      rl[nrl].sym = seq[k];
      rl[nrl].ebits = 0;
      nrl++;
      k++;
    }
  }
  memset(cf, 0, sizeof cf);
  for (k = 0; k < nrl; k++) cf[rl[k].sym]++;
  io_huff_lengths(cf, 19, 7, cl);
  {
    int nc = 0;
    for (k = 0; k < 19; k++)
      if (cl[k]) nc++;
    if (nc == 1) {
      for (k = 0; k < 19; k++)
        if (cl[k]) break;
      cl[k == 0 ? 1 : 0] = 1;
    }
  }
  ncl = 19;
  while (ncl > 4 && cl[order[ncl - 1]] == 0) ncl--;
  io_canon_codes(ll, 286, lc);
  io_canon_codes(dl, 30, dc);
  io_canon_codes(cl, 19, cc);

  /* size estimates */
  dyn_bits = 3 + 14 + (size_t)ncl * 3;
  for (k = 0; k < nrl; k++) dyn_bits += cl[rl[k].sym] + rl[k].ebits;
  fix_bits = 3;
  for (i = 0; i < nt; i++) {
    if (t[i].dist == 0) {
      dyn_bits += ll[t[i].lit];
      fix_bits += t[i].lit < 144 ? 8 : 9;
    } else {
      int s = io_len_sym(t[i].lit + 3, &e, &ev);
      dyn_bits += ll[s] + (size_t)e;
      fix_bits += (s < 280 ? 7 : 8) + (size_t)e;
      s = io_dist_sym(t[i].dist, &e, &ev);
      dyn_bits += dl[s] + (size_t)e;
      fix_bits += 5 + (size_t)e;
    }
  }
  dyn_bits += ll[256];
  fix_bits += 7;
  if (rawlen + 5 <= dyn_bits / 8 && rawlen + 5 <= fix_bits / 8 && rawlen <= 65535) {
    /* stored block */
    io_bw_put(w, (uint32_t)last, 1);
    io_bw_put(w, 0, 2);
    io_bw_flush(w);
    io_buf_le16(w->o, (unsigned)rawlen);
    io_buf_le16(w->o, (unsigned)(~rawlen & 0xffff));
    io_buf_put(w->o, raw, rawlen);
    return;
  }
  if (fix_bits <= dyn_bits) {
    /* fixed Huffman */
    static unsigned char fl[288], fd[30];
    static uint16_t fc[288], fdc[30];
    static int fready = 0;
    if (!fready) {
      int s;
      for (s = 0; s < 144; s++) fl[s] = 8;
      for (; s < 256; s++) fl[s] = 9;
      for (; s < 280; s++) fl[s] = 7;
      for (; s < 288; s++) fl[s] = 8;
      for (s = 0; s < 30; s++) fd[s] = 5;
      io_canon_codes(fl, 288, fc);
      io_canon_codes(fd, 30, fdc);
      fready = 1;
    }
    io_bw_put(w, (uint32_t)last, 1);
    io_bw_put(w, 1, 2);
    for (i = 0; i < nt; i++) {
      if (t[i].dist == 0) {
        io_bw_put(w, fc[t[i].lit], fl[t[i].lit]);
      } else {
        int s = io_len_sym(t[i].lit + 3, &e, &ev);
        io_bw_put(w, fc[s], fl[s]);
        if (e) io_bw_put(w, (uint32_t)ev, e);
        s = io_dist_sym(t[i].dist, &e, &ev);
        io_bw_put(w, fdc[s], fd[s]);
        if (e) io_bw_put(w, (uint32_t)ev, e);
      }
    }
    io_bw_put(w, fc[256], fl[256]);
    return;
  }
  io_bw_put(w, (uint32_t)last, 1);
  io_bw_put(w, 2, 2);
  io_bw_put(w, (uint32_t)(nlen - 257), 5);
  io_bw_put(w, (uint32_t)(ndist - 1), 5);
  io_bw_put(w, (uint32_t)(ncl - 4), 4);
  for (k = 0; k < ncl; k++) io_bw_put(w, cl[order[k]], 3);
  for (k = 0; k < nrl; k++) {
    io_bw_put(w, cc[rl[k].sym], cl[rl[k].sym]);
    if (rl[k].ebits) io_bw_put(w, rl[k].extra, rl[k].ebits);
  }
  for (i = 0; i < nt; i++) {
    if (t[i].dist == 0) {
      io_bw_put(w, lc[t[i].lit], ll[t[i].lit]);
    } else {
      int s = io_len_sym(t[i].lit + 3, &e, &ev);
      io_bw_put(w, lc[s], ll[s]);
      if (e) io_bw_put(w, (uint32_t)ev, e);
      s = io_dist_sym(t[i].dist, &e, &ev);
      io_bw_put(w, dc[s], dl[s]);
      if (e) io_bw_put(w, (uint32_t)ev, e);
    }
  }
  io_bw_put(w, lc[256], ll[256]);
}

/* Raw deflate of src[0..n). level 0 = stored, 1..9 = effort. */
static void io_deflate(const unsigned char *src, size_t n, io_buf *out, int level) {
  io_bw w;
  w.o = out;
  w.acc = 0;
  w.nacc = 0;
  if (level <= 0 || n == 0) {
    size_t pos = 0;
    if (n == 0) {
      io_bw_put(&w, 1, 1);
      io_bw_put(&w, 1, 2);
      io_bw_put(&w, 0, 7); /* empty fixed block: end-of-block code 0000000 */
      io_bw_flush(&w);
      return;
    }
    while (pos < n) {
      size_t chunk = n - pos > 65535 ? 65535 : n - pos;
      io_bw_put(&w, pos + chunk >= n, 1);
      io_bw_put(&w, 0, 2);
      io_bw_flush(&w);
      io_buf_le16(out, (unsigned)chunk);
      io_buf_le16(out, (unsigned)(~chunk & 0xffff));
      io_buf_put(out, src + pos, chunk);
      pos += chunk;
    }
    return;
  }
  {
    int *head = (int *)oc_malloc(sizeof(int) * IO_HSIZE);
    int *prev = (int *)oc_malloc(sizeof(int) * IO_WSIZE);
    io_tok *toks = (io_tok *)oc_malloc(sizeof(io_tok) * 32768);
    size_t nt = 0, blockstart = 0, i = 0;
    int maxchain = level >= 9 ? 256 : level >= 6 ? 64 : level >= 3 ? 16 : 4;
    size_t j;
    for (j = 0; j < IO_HSIZE; j++) head[j] = -1;
#define IO_HASH(p) ((((p)[0] << 10) ^ ((p)[1] << 5) ^ (p)[2]) & (IO_HSIZE - 1))
#define IO_INSERT(pos)                                    \
  do {                                                    \
    if ((pos) + 2 < n) {                                  \
      unsigned h_ = (unsigned)IO_HASH(src + (pos));       \
      prev[(pos) & (IO_WSIZE - 1)] = head[h_];            \
      head[h_] = (int)(pos);                              \
    }                                                     \
  } while (0)
    while (i < n) {
      int bestlen = 0, bestdist = 0;
      if (i + 2 < n) {
        int cand = head[IO_HASH(src + i)];
        int chain = maxchain;
        size_t maxl = n - i > 258 ? 258 : n - i;
        while (cand >= 0 && chain-- > 0 && (size_t)cand + IO_WSIZE > i) {
          size_t l = 0;
          const unsigned char *a = src + cand, *b = src + i;
          if (a[bestlen] == b[bestlen] || bestlen == 0) {
            while (l < maxl && a[l] == b[l]) l++;
            if ((int)l > bestlen) {
              bestlen = (int)l;
              bestdist = (int)(i - (size_t)cand);
              if (l == maxl) break;
            }
          }
          {
            int nx = prev[cand & (IO_WSIZE - 1)];
            if (nx >= cand) break;
            cand = nx;
          }
        }
      }
      if (bestlen >= 3 && !(bestlen == 3 && bestdist > 4096)) {
        /* one-step lazy matching */
        if (bestlen < 32 && i + 3 < n && level >= 4) {
          int cand = head[IO_HASH(src + i + 1)];
          int chain = maxchain / 2 + 1, l2 = 0;
          size_t maxl = n - (i + 1) > 258 ? 258 : n - (i + 1);
          IO_INSERT(i);
          while (cand >= 0 && chain-- > 0 && (size_t)cand + IO_WSIZE > i + 1) {
            size_t l = 0;
            while (l < maxl && src[cand + l] == src[i + 1 + l]) l++;
            if ((int)l > l2) l2 = (int)l;
            {
              int nx = prev[cand & (IO_WSIZE - 1)];
              if (nx >= cand) break;
              cand = nx;
            }
          }
          if (l2 > bestlen + 1) {
            toks[nt].lit = src[i];
            toks[nt].dist = 0;
            nt++;
            i++;
            goto flush_check;
          }
          toks[nt].lit = (uint16_t)(bestlen - 3);
          toks[nt].dist = (uint16_t)bestdist;
          nt++;
          for (j = 1; j < (size_t)bestlen; j++) IO_INSERT(i + j);
          i += (size_t)bestlen;
        } else {
          toks[nt].lit = (uint16_t)(bestlen - 3);
          toks[nt].dist = (uint16_t)bestdist;
          nt++;
          for (j = 0; j < (size_t)bestlen; j++) IO_INSERT(i + j);
          i += (size_t)bestlen;
        }
      } else {
        toks[nt].lit = src[i];
        toks[nt].dist = 0;
        nt++;
        IO_INSERT(i);
        i++;
      }
    flush_check:
      if (nt >= 32768 || i >= n) {
        io_emit_block(&w, toks, nt, i >= n, src + blockstart, i - blockstart);
        blockstart = i;
        nt = 0;
      }
    }
    io_bw_flush(&w);
    free(head);
    free(prev);
    free(toks);
  }
}

/* ---- zlib / gzip containers ---- */
static void io_zlib_compress(const unsigned char *src, size_t n, io_buf *out, int level) {
  io_buf_byte(out, 0x78);
  io_buf_byte(out, level <= 0 ? 0x01 : 0x9C);
  io_deflate(src, n, out, level);
  io_buf_be32(out, io_adler32(1, src, n));
}
/* returns 0 ok */
static int io_zlib_decompress(const unsigned char *src, size_t n, io_buf *out) {
  size_t used;
  if (n < 6 || (src[0] & 15) != 8 || ((src[0] << 8) | src[1]) % 31 != 0) return -30;
  if (src[1] & 0x20) return -31;
  return io_inflate(src + 2, n - 2, out, &used);
}
static void io_gzip_compress(const unsigned char *src, size_t n, io_buf *out, const char *name, uint32_t mtime) {
  static const unsigned char hdr[4] = {0x1f, 0x8b, 8, 0};
  io_buf_put(out, hdr, 3);
  io_buf_byte(out, name ? 8 : 0);
  io_buf_le32(out, mtime);
  io_buf_byte(out, 0);
  io_buf_byte(out, 3);
  if (name) {
    io_buf_put(out, name, strlen(name));
    io_buf_byte(out, 0);
  }
  io_deflate(src, n, out, 6);
  io_buf_le32(out, io_crc32(0, src, n));
  io_buf_le32(out, (uint32_t)n);
}
/* Decompress one gzip member (or several concatenated). Returns 0 ok. */
static int io_gzip_decompress(const unsigned char *src, size_t n, io_buf *out) {
  size_t pos = 0;
  int members = 0;
  while (pos + 18 <= n && src[pos] == 0x1f && src[pos + 1] == 0x8b) {
    int flg = src[pos + 3];
    size_t p = pos + 10, used, start = out->n;
    int err;
    if (src[pos + 2] != 8) return -40;
    if (flg & 4) {
      size_t xl;
      if (p + 2 > n) return -1;
      xl = src[p] | (size_t)(src[p + 1] << 8);
      p += 2 + xl;
    }
    if (flg & 8) {
      while (p < n && src[p]) p++;
      p++;
    }
    if (flg & 16) {
      while (p < n && src[p]) p++;
      p++;
    }
    if (flg & 2) p += 2;
    if (p >= n) return -1;
    err = io_inflate(src + p, n - p, out, &used);
    if (err) return err;
    p += used;
    if (p + 8 > n) return -1;
    {
      uint32_t crc = src[p] | ((uint32_t)src[p + 1] << 8) | ((uint32_t)src[p + 2] << 16) | ((uint32_t)src[p + 3] << 24);
      if (crc != io_crc32(0, out->p + start, out->n - start)) return -41;
    }
    pos = p + 8;
    members++;
  }
  return members ? 0 : -42;
}
