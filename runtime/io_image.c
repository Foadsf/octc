/*
 * io_image.c - PNG and BMP codecs, shared image container, imread/imwrite/imfinfo and
 * the small colour helpers (ind2rgb, ind2gray, gray2ind, rgb2gray).
 * Part of octrt_io.c (included, not compiled on its own).
 */

typedef struct {
  int w, h;
  int nch;      /* colour channels: 1 or 3 */
  int depth;    /* 1 (bilevel), 8 or 16: sample depth of px (and alpha) */
  int indexed;  /* px holds palette indices */
  uint16_t *px; /* h*w*nch, row-major, interleaved */
  uint16_t *alpha;
  unsigned char pal[256 * 3];
  int npal;
  /* imfinfo data */
  const char *format;
  int file_depth;
  const char *colortype;
  const char *resunit;
  double xres, yres;
  int has_alpha_info;
} io_img;

static void io_img_free(io_img *im) {
  free(im->px);
  free(im->alpha);
  im->px = im->alpha = NULL;
}

/* GraphicsMagick reports (and Octave returns) truecolor JPEG/BMP images whose pixels are all gray as plain grayscale */
static int io_img_all_gray(const io_img *im) {
  size_t i, n = (size_t)im->w * (size_t)im->h;
  if (im->nch != 3 || im->indexed) return 0;
  for (i = 0; i < n; i++)
    if (im->px[i * 3] != im->px[i * 3 + 1] || im->px[i * 3] != im->px[i * 3 + 2]) return 0;
  return 1;
}
static void io_img_collapse_gray(io_img *im) {
  size_t i, n = (size_t)im->w * (size_t)im->h;
  for (i = 0; i < n; i++) im->px[i] = im->px[i * 3];
  im->nch = 1;
  im->px = (uint16_t *)oc_realloc(im->px, n * sizeof(uint16_t));
}

static int io_paeth(int a, int b, int c) {
  int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
  if (pa <= pb && pa <= pc) return a;
  if (pb <= pc) return b;
  return c;
}

/* ---- PNG decode ---- */
static void io_png_unfilter(unsigned char *row, const unsigned char *prev, size_t n, int bpp, int ft) {
  size_t i;
  switch (ft) {
    case 0: break;
    case 1:
      for (i = (size_t)bpp; i < n; i++) row[i] = (unsigned char)(row[i] + row[i - (size_t)bpp]);
      break;
    case 2:
      if (prev)
        for (i = 0; i < n; i++) row[i] = (unsigned char)(row[i] + prev[i]);
      break;
    case 3:
      for (i = 0; i < n; i++) {
        int a = i >= (size_t)bpp ? row[i - (size_t)bpp] : 0, b = prev ? prev[i] : 0;
        row[i] = (unsigned char)(row[i] + ((a + b) >> 1));
      }
      break;
    case 4:
      for (i = 0; i < n; i++) {
        int a = i >= (size_t)bpp ? row[i - (size_t)bpp] : 0, b = prev ? prev[i] : 0,
            c = (prev && i >= (size_t)bpp) ? prev[i - (size_t)bpp] : 0;
        row[i] = (unsigned char)(row[i] + io_paeth(a, b, c));
      }
      break;
  }
}

static unsigned io_get_sample(const unsigned char *row, size_t idx, int depth) {
  if (depth == 8) return row[idx];
  if (depth == 16) return (unsigned)((row[idx * 2] << 8) | row[idx * 2 + 1]);
  {
    size_t bit = idx * (size_t)depth;
    int shift = 8 - depth - (int)(bit & 7);
    return (unsigned)((row[bit >> 3] >> shift) & ((1 << depth) - 1));
  }
}

/* A size that the file cannot fill: even a PNG of one colour has fewer than 10000 pixels per byte. */
static int io_img_absurd(double w, double h, size_t n) { return w * h > 1e6 && w * h / 20000 > (double)n; }
static int io_png_decode(const unsigned char *d, size_t n, io_img *im, const char **err) {
  static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  size_t pos = 8;
  int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0, have_ihdr = 0, trns_len = 0;
  unsigned char pal[768], trns[768];
  int npal = 0;
  io_buf idat = {0, 0, 0}, raw = {0, 0, 0};
  int nsamp, bitsperpix, bpp, pass, np;
  uint16_t *px = NULL, *al = NULL;
  uint32_t xppm = 0, yppm = 0;
  int have_phys = 0, phys_unit = 0;
  memset(im, 0, sizeof *im);
  if (n < 8 || memcmp(d, sig, 8) != 0) {
    *err = "not a PNG file";
    return -1;
  }
  while (pos + 12 <= n) {
    uint32_t len = ((uint32_t)d[pos] << 24) | ((uint32_t)d[pos + 1] << 16) | ((uint32_t)d[pos + 2] << 8) | d[pos + 3];
    const unsigned char *t = d + pos + 4, *c = d + pos + 8;
    if (pos + 12 + (size_t)len > n) {
      *err = "truncated PNG file";
      io_buf_free(&idat);
      return -1;
    }
    if (!memcmp(t, "IHDR", 4) && len >= 13) {
      w = (int)(((uint32_t)c[0] << 24) | (c[1] << 16) | (c[2] << 8) | c[3]);
      h = (int)(((uint32_t)c[4] << 24) | (c[5] << 16) | (c[6] << 8) | c[7]);
      depth = c[8];
      ctype = c[9];
      interlace = c[12];
      have_ihdr = 1;
    } else if (!memcmp(t, "PLTE", 4)) {
      npal = (int)(len / 3);
      if (npal > 256) npal = 256;
      memcpy(pal, c, (size_t)npal * 3);
    } else if (!memcmp(t, "tRNS", 4)) {
      trns_len = (int)(len > 768 ? 768 : len);
      memcpy(trns, c, (size_t)trns_len);
    } else if (!memcmp(t, "pHYs", 4) && len >= 9) {
      xppm = ((uint32_t)c[0] << 24) | (c[1] << 16) | (c[2] << 8) | c[3];
      yppm = ((uint32_t)c[4] << 24) | (c[5] << 16) | (c[6] << 8) | c[7];
      phys_unit = c[8];
      have_phys = 1;
    } else if (!memcmp(t, "IDAT", 4)) {
      io_buf_put(&idat, c, len);
    } else if (!memcmp(t, "IEND", 4)) {
      break;
    }
    pos += 12 + (size_t)len;
  }
  if (!have_ihdr || w <= 0 || h <= 0 || (double)w * h > 4e9 || io_img_absurd(w, h, n)) {
    *err = "invalid PNG header";
    io_buf_free(&idat);
    return -1;
  }
  switch (ctype) {
    case 0: nsamp = 1; break;
    case 2: nsamp = 3; break;
    case 3: nsamp = 1; break;
    case 4: nsamp = 2; break;
    case 6: nsamp = 4; break;
    default: *err = "invalid PNG colour type"; io_buf_free(&idat); return -1;
  }
  if (!(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) {
    *err = "invalid PNG bit depth";
    io_buf_free(&idat);
    return -1;
  }
  if (ctype == 3 && npal == 0) {
    *err = "PNG palette missing";
    io_buf_free(&idat);
    return -1;
  }
  if (io_zlib_decompress(idat.p, idat.n, &raw) != 0) {
    /* tolerate a truncated stream: keep whatever was decoded */
    if (raw.n == 0) {
      *err = "corrupt PNG image data";
      io_buf_free(&idat);
      io_buf_free(&raw);
      return -1;
    }
  }
  io_buf_free(&idat);
  bitsperpix = nsamp * depth;
  bpp = (bitsperpix + 7) / 8;
  {
    int outch = (ctype == 2 || ctype == 6) ? 3 : 1;
    int hasa = (ctype == 4 || ctype == 6);
    int pal_alpha = 0;
    px = (uint16_t *)oc_calloc((size_t)w * (size_t)h * (size_t)outch, sizeof(uint16_t));
    if (ctype == 3 && trns_len > 0) pal_alpha = 1;
    if (hasa || (ctype == 0 && trns_len >= 2) || (ctype == 2 && trns_len >= 6) || pal_alpha)
      al = (uint16_t *)oc_calloc((size_t)w * (size_t)h, sizeof(uint16_t));
    {
      size_t off = 0;
      int passes = interlace ? 7 : 1;
      static const int px0[7] = {0, 4, 0, 2, 0, 1, 0}, py0[7] = {0, 0, 4, 0, 2, 0, 1};
      static const int pdx[7] = {8, 8, 4, 4, 2, 2, 1}, pdy[7] = {8, 8, 8, 4, 4, 2, 2};
      unsigned maxv = (1u << (depth > 8 ? 8 : depth)) - 1;
      (void)maxv;
      for (pass = 0; pass < passes; pass++) {
        int x0 = interlace ? px0[pass] : 0, y0 = interlace ? py0[pass] : 0;
        int dx = interlace ? pdx[pass] : 1, dy = interlace ? pdy[pass] : 1;
        int pw = (w - x0 + dx - 1) / dx, ph = (h - y0 + dy - 1) / dy;
        size_t stride;
        unsigned char *prev = NULL;
        int y;
        if (pw <= 0 || ph <= 0) continue;
        stride = ((size_t)pw * (size_t)bitsperpix + 7) / 8;
        for (y = 0; y < ph; y++) {
          unsigned char *row;
          int ft, x;
          if (off + 1 + stride > raw.n) goto done_rows;
          ft = raw.p[off];
          row = raw.p + off + 1;
          io_png_unfilter(row, prev, stride, bpp, ft);
          for (x = 0; x < pw; x++) {
            size_t o = ((size_t)(y0 + y * dy) * (size_t)w + (size_t)(x0 + x * dx));
            unsigned s0, s1, s2, s3;
            switch (ctype) {
              case 0:
                s0 = io_get_sample(row, (size_t)x, depth);
                if (depth < 8 && depth > 1) px[o] = (uint16_t)(s0 * 255 / ((1u << depth) - 1));
                else px[o] = (uint16_t)s0;
                if (al) {
                  unsigned key = (unsigned)((trns[0] << 8) | trns[1]);
                  al[o] = (s0 == key) ? 0 : (depth == 16 ? 65535 : 255);
                }
                break;
              case 3:
                s0 = io_get_sample(row, (size_t)x, depth);
                px[o] = (uint16_t)s0;
                if (al) al[o] = (int)s0 < trns_len ? trns[s0] : 255;
                break;
              case 2:
                s0 = io_get_sample(row, (size_t)x * 3, depth);
                s1 = io_get_sample(row, (size_t)x * 3 + 1, depth);
                s2 = io_get_sample(row, (size_t)x * 3 + 2, depth);
                px[o * 3] = (uint16_t)s0;
                px[o * 3 + 1] = (uint16_t)s1;
                px[o * 3 + 2] = (uint16_t)s2;
                if (al) {
                  unsigned k0 = (unsigned)((trns[0] << 8) | trns[1]), k1 = (unsigned)((trns[2] << 8) | trns[3]),
                           k2 = (unsigned)((trns[4] << 8) | trns[5]);
                  al[o] = (s0 == k0 && s1 == k1 && s2 == k2) ? 0 : (depth == 16 ? 65535 : 255);
                }
                break;
              case 4:
                s0 = io_get_sample(row, (size_t)x * 2, depth);
                s1 = io_get_sample(row, (size_t)x * 2 + 1, depth);
                px[o] = (uint16_t)s0;
                al[o] = (uint16_t)s1;
                break;
              default:
                s0 = io_get_sample(row, (size_t)x * 4, depth);
                s1 = io_get_sample(row, (size_t)x * 4 + 1, depth);
                s2 = io_get_sample(row, (size_t)x * 4 + 2, depth);
                s3 = io_get_sample(row, (size_t)x * 4 + 3, depth);
                px[o * 3] = (uint16_t)s0;
                px[o * 3 + 1] = (uint16_t)s1;
                px[o * 3 + 2] = (uint16_t)s2;
                al[o] = (uint16_t)s3;
                break;
            }
          }
          prev = row;
          off += 1 + stride;
        }
      }
    done_rows:;
    }
    im->w = w;
    im->h = h;
    im->px = px;
    im->alpha = al;
    im->nch = outch;
    im->format = "PNG";
    im->file_depth = depth > 8 ? 16 : (depth == 1 && ctype == 0 ? 1 : 8);
    if (ctype == 3 && depth == 1) im->file_depth = 8;
    im->depth = depth > 8 ? 16 : 8;
    if (ctype == 0 && depth == 1) im->depth = 1;
    im->colortype = (ctype == 3) ? "indexed" : (ctype == 2 || ctype == 6) ? "truecolor" : "grayscale";
    if (ctype == 3) {
      if (pal_alpha) {
        /* a palette with transparency is expanded to RGB plus alpha */
        uint16_t *rgb = (uint16_t *)oc_malloc((size_t)w * (size_t)h * 3 * sizeof(uint16_t));
        size_t i;
        for (i = 0; i < (size_t)w * (size_t)h; i++) {
          int k = px[i];
          if (k >= npal) k = npal - 1;
          rgb[i * 3] = pal[k * 3];
          rgb[i * 3 + 1] = pal[k * 3 + 1];
          rgb[i * 3 + 2] = pal[k * 3 + 2];
        }
        free(px);
        im->px = rgb;
        im->nch = 3;
        im->colortype = "truecolor";
      } else {
        im->indexed = 1;
        im->npal = npal;
        memcpy(im->pal, pal, (size_t)npal * 3);
      }
    }
    if (have_phys && phys_unit == 1) {
      im->resunit = "Centimeter";
      im->xres = (double)xppm / 100.0;
      im->yres = (double)yppm / 100.0;
    }
  }
  io_buf_free(&raw);
  return 0;
}

/* ---- PNG encode ---- */
static void io_png_chunk(io_buf *o, const char *type, const unsigned char *data, size_t len) {
  uint32_t crc;
  io_buf_be32(o, (uint32_t)len);
  io_buf_put(o, type, 4);
  io_buf_put(o, data, len);
  crc = io_crc32(0, (const unsigned char *)type, 4);
  crc = io_crc32(crc, data, len);
  io_buf_be32(o, crc);
}

/* px: h*w*nch row-major values at `depth` bits (1, 8, 16); alpha: h*w at 8 or 16 bits or NULL.
 * pal != NULL: indexed (nch == 1). Returns serialized PNG in out. */
static void io_png_encode(io_buf *out, int w, int h, int nch, int depth, const uint16_t *px, const uint16_t *alpha,
                          const unsigned char *pal, int npal) {
  static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  unsigned char ihdr[13];
  int ctype, nsamp, bits, bpp;
  size_t stride, y;
  io_buf raw = {0, 0, 0}, z = {0, 0, 0};
  unsigned char *cur, *prev, *best, *tmp[5];
  int f;
  if (pal) ctype = 3;
  else if (nch == 3) ctype = alpha ? 6 : 2;
  else ctype = alpha ? 4 : 0;
  nsamp = pal ? 1 : nch + (alpha ? 1 : 0);
  bits = (pal ? 8 : depth);
  bpp = (nsamp * bits + 7) / 8;
  stride = ((size_t)w * (size_t)nsamp * (size_t)bits + 7) / 8;
  io_buf_put(out, sig, 8);
  ihdr[0] = (unsigned char)(w >> 24);
  ihdr[1] = (unsigned char)(w >> 16);
  ihdr[2] = (unsigned char)(w >> 8);
  ihdr[3] = (unsigned char)w;
  ihdr[4] = (unsigned char)(h >> 24);
  ihdr[5] = (unsigned char)(h >> 16);
  ihdr[6] = (unsigned char)(h >> 8);
  ihdr[7] = (unsigned char)h;
  ihdr[8] = (unsigned char)bits;
  ihdr[9] = (unsigned char)ctype;
  ihdr[10] = ihdr[11] = ihdr[12] = 0;
  io_png_chunk(out, "IHDR", ihdr, 13);
  if (pal) {
    io_png_chunk(out, "PLTE", pal, (size_t)npal * 3);
  }
  cur = (unsigned char *)oc_calloc(stride + 8, 1);
  prev = (unsigned char *)oc_calloc(stride + 8, 1);
  for (f = 0; f < 5; f++) tmp[f] = (unsigned char *)oc_calloc(stride + 8, 1);
  best = tmp[0];
  (void)best;
  for (y = 0; y < (size_t)h; y++) {
    size_t x;
    int bestf = 0;
    unsigned long bestscore = (unsigned long)-1;
    memset(cur, 0, stride);
    for (x = 0; x < (size_t)w; x++) {
      size_t o = y * (size_t)w + x;
      int k;
      for (k = 0; k < nsamp; k++) {
        unsigned v;
        if (pal) v = px[o];
        else if (k < nch) v = px[o * (size_t)nch + (size_t)k];
        else v = alpha[o];
        if (bits == 16) {
          cur[(x * (size_t)nsamp + (size_t)k) * 2] = (unsigned char)(v >> 8);
          cur[(x * (size_t)nsamp + (size_t)k) * 2 + 1] = (unsigned char)v;
        } else if (bits == 8) {
          cur[x * (size_t)nsamp + (size_t)k] = (unsigned char)v;
        } else {
          size_t bit = (x * (size_t)nsamp + (size_t)k) * (size_t)bits;
          cur[bit >> 3] = (unsigned char)(cur[bit >> 3] | ((v & ((1u << bits) - 1)) << (8 - bits - (int)(bit & 7))));
        }
      }
    }
    for (f = 0; f < 5; f++) {
      size_t i;
      unsigned long score = 0;
      for (i = 0; i < stride; i++) {
        int a = i >= (size_t)bpp ? cur[i - (size_t)bpp] : 0, b = prev[i], c = i >= (size_t)bpp ? prev[i - (size_t)bpp] : 0, pr;
        switch (f) {
          case 0: pr = 0; break;
          case 1: pr = a; break;
          case 2: pr = b; break;
          case 3: pr = (a + b) >> 1; break;
          default: pr = io_paeth(a, b, c); break;
        }
        tmp[f][i] = (unsigned char)(cur[i] - pr);
        {
          int sv = (signed char)tmp[f][i];
          score += (unsigned long)(sv < 0 ? -sv : sv);
        }
      }
      if (score < bestscore) {
        bestscore = score;
        bestf = f;
      }
    }
    io_buf_byte(&raw, bestf);
    io_buf_put(&raw, tmp[bestf], stride);
    {
      unsigned char *t = prev;
      prev = cur;
      cur = t;
    }
  }
  io_zlib_compress(raw.p, raw.n, &z, 6);
  io_png_chunk(out, "IDAT", z.p, z.n);
  io_png_chunk(out, "IEND", (const unsigned char *)"", 0);
  free(cur);
  free(prev);
  for (f = 0; f < 5; f++) free(tmp[f]);
  io_buf_free(&raw);
  io_buf_free(&z);
}

/* ---- BMP ---- */
static int io_bmp_decode(const unsigned char *d, size_t n, io_img *im, const char **err) {
  uint32_t off, hsz, comp = 0, clrused = 0;
  int w, h, planes, bpp, topdown = 0, i, x, y;
  size_t rowbytes;
  uint32_t masks[4] = {0, 0, 0, 0};
  int npal = 0;
  unsigned char pal[256 * 4];
  uint16_t *px;
  uint16_t *al = NULL;
  int hasalpha = 0;
  memset(im, 0, sizeof *im);
  if (n < 26 || d[0] != 'B' || d[1] != 'M') {
    *err = "not a BMP file";
    return -1;
  }
  off = io_u32(d + 10);
  hsz = io_u32(d + 14);
  if ((hsz != 12 && n < 54) || hsz > n - 14 || off > n) {
    *err = "truncated BMP file";
    return -1;
  }
  if (hsz == 12) {
    w = io_u16(d + 18);
    h = io_u16(d + 20);
    planes = io_u16(d + 22);
    bpp = io_u16(d + 24);
  } else if (hsz >= 40) {
    w = (int)io_u32(d + 18);
    h = (int)io_u32(d + 22);
    planes = io_u16(d + 26);
    bpp = io_u16(d + 28);
    comp = io_u32(d + 30);
    clrused = io_u32(d + 46);
    if (h < 0 && h != INT_MIN) {
      topdown = 1;
      h = -h;
    }
    if (hsz >= 56 || comp == 3 || comp == 6) {
      if (hsz >= 52) {
        masks[0] = io_u32(d + 54);
        masks[1] = io_u32(d + 58);
        masks[2] = io_u32(d + 62);
        if (hsz >= 56) masks[3] = io_u32(d + 66); /* hsz <= n - 14 */
      } else if (comp == 3 && n >= 14 + 40 + 12) {
        masks[0] = io_u32(d + 54);
        masks[1] = io_u32(d + 58);
        masks[2] = io_u32(d + 62);
      }
    }
  } else {
    *err = "unsupported BMP header";
    return -1;
  }
  (void)planes;
  if (w <= 0 || h <= 0 || (double)w * h > 4e9 || io_img_absurd(w, h, n)) {
    *err = "invalid BMP dimensions";
    return -1;
  }
  if (comp != 0 && comp != 3 && comp != 6 && comp != 1 && comp != 2) {
    *err = "unsupported BMP compression";
    return -1;
  }
  if (bpp <= 8) {
    size_t pstart = 14 + hsz;
    int entry = hsz == 12 ? 3 : 4;
    npal = clrused ? (int)clrused : (1 << bpp);
    if (npal > 256) npal = 256;
    if (pstart + (size_t)npal * (size_t)entry > n) {
      *err = "truncated BMP palette";
      return -1;
    }
    for (i = 0; i < npal; i++) {
      pal[i * 4 + 0] = d[pstart + (size_t)i * (size_t)entry + 2];
      pal[i * 4 + 1] = d[pstart + (size_t)i * (size_t)entry + 1];
      pal[i * 4 + 2] = d[pstart + (size_t)i * (size_t)entry];
    }
  }
  if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) {
    *err = "unsupported BMP bit depth";
    return -1;
  }
  rowbytes = (size_t)(((uint64_t)w * (uint64_t)bpp + 31) / 32 * 4);
  if (comp != 1 && comp != 2 && (n - off) / rowbytes < (size_t)h) { /* before asking for the memory */
    *err = "truncated BMP data";
    return -1;
  }
  px = (uint16_t *)oc_calloc((size_t)w * (size_t)h * (bpp <= 8 ? 1 : 3), sizeof(uint16_t));
  if (comp == 1 || comp == 2) {
    /* RLE8 / RLE4 */
    size_t p = off;
    int cx = 0, cy = 0;
    if (bpp != 8 && bpp != 4) {
      free(px);
      *err = "unsupported BMP RLE depth";
      return -1;
    }
    while (p + 1 < n && cy < h) {
      int cnt = d[p], val = d[p + 1], k;
      p += 2;
      if (cnt > 0) {
        for (k = 0; k < cnt; k++) {
          int v = bpp == 8 ? val : ((k & 1) ? (val & 15) : (val >> 4));
          if (cx < w) px[(size_t)(h - 1 - cy) * (size_t)w + (size_t)cx] = (uint16_t)v;
          cx++;
        }
      } else if (val == 0) {
        cx = 0;
        cy++;
      } else if (val == 1) {
        break;
      } else if (val == 2) {
        if (p + 1 >= n) break;
        cx += d[p];
        cy += d[p + 1];
        p += 2;
      } else {
        int abs_n = val;
        for (k = 0; k < abs_n; k++) {
          int v;
          if (p + (size_t)(bpp == 8 ? k : k / 2) >= n) break;
          if (bpp == 8) v = d[p + (size_t)k];
          else v = (k & 1) ? (d[p + (size_t)(k / 2)] & 15) : (d[p + (size_t)(k / 2)] >> 4);
          if (cx < w && cy < h) px[(size_t)(h - 1 - cy) * (size_t)w + (size_t)cx] = (uint16_t)v;
          cx++;
        }
        {
          size_t nb = bpp == 8 ? (size_t)abs_n : ((size_t)abs_n + 1) / 2;
          p += nb + (nb & 1);
        }
      }
    }
  } else {
    if (bpp == 32 || bpp == 16) {
      al = NULL;
    }
    for (y = 0; y < h; y++) {
      const unsigned char *row = d + off + rowbytes * (size_t)(topdown ? y : h - 1 - y);
      for (x = 0; x < w; x++) {
        size_t o = (size_t)y * (size_t)w + (size_t)x;
        switch (bpp) {
          case 1: px[o] = (uint16_t)((row[x >> 3] >> (7 - (x & 7))) & 1); break;
          case 4: px[o] = (uint16_t)((x & 1) ? (row[x >> 1] & 15) : (row[x >> 1] >> 4)); break;
          case 8: px[o] = row[x]; break;
          case 24:
            px[o * 3] = row[x * 3 + 2];
            px[o * 3 + 1] = row[x * 3 + 1];
            px[o * 3 + 2] = row[x * 3];
            break;
          case 32: {
            uint32_t v = io_u32(row + x * 4);
            if (comp == 3 || comp == 6) {
              int c3;
              for (c3 = 0; c3 < 3; c3++) {
                uint32_t m = masks[c3];
                int sh = 0, bits = 0;
                if (!m) continue;
                while (!((m >> sh) & 1)) sh++;
                while (sh + bits < 32 && ((m >> (sh + bits)) & 1)) bits++;
                px[o * 3 + (size_t)c3] = (uint16_t)((uint64_t)((v & m) >> sh) * 255 / (((uint64_t)1 << bits) - 1));
              }
              if (masks[3]) {
                uint32_t m = masks[3];
                int sh = 0, bits = 0;
                while (!((m >> sh) & 1)) sh++;
                while (sh + bits < 32 && ((m >> (sh + bits)) & 1)) bits++;
                if (!al) al = (uint16_t *)oc_calloc((size_t)w * (size_t)h, sizeof(uint16_t));
                al[o] = (uint16_t)((uint64_t)((v & m) >> sh) * 255 / (((uint64_t)1 << bits) - 1));
                hasalpha = 1;
              }
            } else {
              px[o * 3] = (uint16_t)((v >> 16) & 255);
              px[o * 3 + 1] = (uint16_t)((v >> 8) & 255);
              px[o * 3 + 2] = (uint16_t)(v & 255);
              if (!al) al = (uint16_t *)oc_calloc((size_t)w * (size_t)h, sizeof(uint16_t));
              al[o] = (uint16_t)(v >> 24);
              if ((v >> 24) != 0) hasalpha = 1;
            }
            break;
          }
          case 16: {
            unsigned v = io_u16(row + x * 2);
            if (comp == 3 && masks[0]) {
              int c3;
              for (c3 = 0; c3 < 3; c3++) {
                uint32_t m = masks[c3];
                int sh = 0, bits = 0;
                while (m && !((m >> sh) & 1)) sh++;
                while (sh + bits < 32 && ((m >> (sh + bits)) & 1)) bits++;
                px[o * 3 + (size_t)c3] = bits ? (uint16_t)((uint64_t)((v & m) >> sh) * 255 / (((uint64_t)1 << bits) - 1)) : 0;
              }
            } else {
              px[o * 3] = (uint16_t)(((v >> 10) & 31) * 255 / 31);
              px[o * 3 + 1] = (uint16_t)(((v >> 5) & 31) * 255 / 31);
              px[o * 3 + 2] = (uint16_t)((v & 31) * 255 / 31);
            }
            break;
          }
          default:
            free(px);
            *err = "unsupported BMP bit depth";
            return -1;
        }
      }
    }
  }
  if (al && !hasalpha) {
    free(al);
    al = NULL;
  }
  im->w = w;
  im->h = h;
  im->px = px;
  im->alpha = al;
  im->format = "BMP";
  im->depth = 8;
  im->file_depth = 8;
  if (bpp <= 8) {
    im->nch = 1;
    im->indexed = 1;
    im->npal = npal;
    for (i = 0; i < npal; i++) {
      im->pal[i * 3] = pal[i * 4];
      im->pal[i * 3 + 1] = pal[i * 4 + 1];
      im->pal[i * 3 + 2] = pal[i * 4 + 2];
    }
    im->colortype = "indexed";
    if (bpp == 1) {
      im->file_depth = 1;
      im->depth = 1;
    }
  } else {
    im->nch = 3;
    im->colortype = "truecolor";
  }
  if (n >= 46 && hsz >= 40) {
    uint32_t xp = io_u32(d + 38), yp = io_u32(d + 42);
    if (xp || yp) {
      im->resunit = "Centimeter";
      im->xres = (double)xp / 100.0;
      im->yres = (double)yp / 100.0;
    }
  }
  return 0;
}

static void io_bmp_encode(io_buf *out, int w, int h, int nch, const uint16_t *px, const unsigned char *pal, int npal) {
  size_t rowbytes;
  int bpp = pal || nch == 1 ? 8 : 24, x, y;
  size_t pal_bytes = (pal || nch == 1) ? 256 * 4 : 0;
  uint32_t offbits, size;
  if (npal == 2 && pal) bpp = 1;
  if (bpp == 1) pal_bytes = 2 * 4;
  rowbytes = (((size_t)w * (size_t)bpp + 31) / 32) * 4;
  offbits = (uint32_t)(54 + pal_bytes);
  size = (uint32_t)(offbits + rowbytes * (size_t)h);
  io_buf_byte(out, 'B');
  io_buf_byte(out, 'M');
  io_buf_le32(out, size);
  io_buf_le32(out, 0);
  io_buf_le32(out, offbits);
  io_buf_le32(out, 40);
  io_buf_le32(out, (uint32_t)w);
  io_buf_le32(out, (uint32_t)h);
  io_buf_le16(out, 1);
  io_buf_le16(out, (unsigned)bpp);
  io_buf_le32(out, 0);
  io_buf_le32(out, (uint32_t)(rowbytes * (size_t)h));
  io_buf_le32(out, 2835);
  io_buf_le32(out, 2835);
  io_buf_le32(out, bpp == 1 ? 2 : (bpp == 8 ? 256 : 0));
  io_buf_le32(out, 0);
  if (bpp == 1) {
    int i;
    for (i = 0; i < 2; i++) {
      io_buf_byte(out, pal[i * 3 + 2]);
      io_buf_byte(out, pal[i * 3 + 1]);
      io_buf_byte(out, pal[i * 3]);
      io_buf_byte(out, 0);
    }
  } else if (bpp == 8) {
    int i;
    for (i = 0; i < 256; i++) {
      if (pal) {
        int k = i < npal ? i : 0;
        io_buf_byte(out, pal[k * 3 + 2]);
        io_buf_byte(out, pal[k * 3 + 1]);
        io_buf_byte(out, pal[k * 3]);
      } else {
        io_buf_byte(out, i);
        io_buf_byte(out, i);
        io_buf_byte(out, i);
      }
      io_buf_byte(out, 0);
    }
  }
  for (y = h - 1; y >= 0; y--) {
    size_t start = out->n;
    for (x = 0; x < w; x++) {
      size_t o = (size_t)y * (size_t)w + (size_t)x;
      if (bpp == 24) {
        io_buf_byte(out, px[o * 3 + 2]);
        io_buf_byte(out, px[o * 3 + 1]);
        io_buf_byte(out, px[o * 3]);
      } else if (bpp == 8) {
        io_buf_byte(out, px[o]);
      } else {
        if ((x & 7) == 0) io_buf_byte(out, 0);
        if (px[o]) out->p[out->n - 1] = (unsigned char)(out->p[out->n - 1] | (0x80 >> (x & 7)));
      }
    }
    while ((out->n - start) % 4) io_buf_byte(out, 0);
  }
}
