/*
 * io_imgfn.c - imread, imwrite, imfinfo, ind2rgb, ind2gray, gray2ind, rgb2gray.
 * Part of octrt_io.c (included, not compiled on its own).
 */

static int io_is_imgfmt(const char *s) {
  static const char *f[] = {"png", "bmp", "jpg", "jpeg", "gif", "tif", "tiff", "pbm", "pgm", "ppm", "pnm", "ico", "tga", "pcx", "xpm", NULL};
  int i;
  for (i = 0; f[i]; i++) {
    const char *a = f[i], *b = s;
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
      a++;
      b++;
    }
    if (!*a && !*b) return 1;
  }
  return 0;
}

static int io_img_decode_any(const unsigned char *d, size_t n, io_img *im, const char **err) {
  if (n >= 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') return io_png_decode(d, n, im, err);
  if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) return io_jpeg_decode(d, n, im, err);
  if (n >= 2 && d[0] == 'B' && d[1] == 'M') {
    int rc = io_bmp_decode(d, n, im, err);
    return rc;
  }
  *err = "unsupported image format (octc reads PNG, JPEG and BMP)";
  return -1;
}

/* range spec: [lo hi] or [lo inc hi]; returns number of indices, fills idx (0-based) */
static int io_region(const OV *v, int limit, int **idx, const char *what) {
  double lo, inc = 1, hi;
  int n = 0, k;
  if (!oc_hasdata_cls(v->cls) || (oc_numel(v) != 2 && oc_numel(v) != 3))
    oc_error("imread: PixelRegion: %s must be a vector with 2 or 3 elements", what);
  lo = v->re[0];
  if (oc_numel(v) == 3) {
    inc = v->re[1];
    hi = v->re[2];
  } else {
    hi = v->re[1];
  }
  if (inc < 1 || lo < 1 || hi > limit || lo > hi) oc_error("imread: PixelRegion: %s out of range", what);
  *idx = (int *)oc_malloc(sizeof(int) * (size_t)limit);
  for (k = (int)lo; k <= (int)hi; k += (int)inc) (*idx)[n++] = k - 1;
  return n;
}

OCB(imread) {
  char *fn, *fmt = NULL, *path = NULL;
  int i, index_ok = 1, nrows = 0, ncols = 0;
  int *ri = NULL, *ci = NULL;
  io_buf data = {0, 0, 0};
  io_img im;
  const char *err = NULL;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to imread");
  if (in[0]->cls != OC_CHAR) oc_error("imread: FILENAME must be a string");
  fn = oc_to_cstr(in[0]);
  i = 1;
  if (nin > 1 && in[1]->cls == OC_CHAR) {
    char *cand = oc_to_cstr(in[1]);
    if (io_is_imgfmt(cand)) {
      fmt = cand;
      i = 2;
    } else {
      free(cand);
    }
  }
  if (io_exists(fn) && !io_isdir(fn)) path = oc_strdup(fn);
  else if (fmt) {
    char *t = (char *)oc_malloc(strlen(fn) + strlen(fmt) + 2);
    sprintf(t, "%s.%s", fn, fmt);
    if (io_exists(t) && !io_isdir(t)) path = t;
    else free(t);
  }
  if (!path) {
    char msg[2200];
    snprintf(msg, sizeof msg, "imread: unable to find file '%s'", fn);
    free(fn);
    free(fmt);
    oc_error("%s", msg);
  }
  /* options */
  {
    OV *region = NULL;
    if (i < nin && oc_hasdata_cls(in[i]->cls) && oc_numel(in[i]) >= 1) {
      /* shorthand: imread (file, idx) */
      if (in[i]->re[0] != 1) index_ok = 0;
      i++;
    }
    while (i < nin) {
      char *name;
      if (in[i]->cls != OC_CHAR || i + 1 >= nin) {
        free(fn);
        free(fmt);
        free(path);
        oc_error("imread: invalid options");
      }
      name = oc_to_cstr(in[i]);
      if (oc_str_ieq(in[i], "Index") || oc_str_ieq(in[i], "Frames")) {
        const OV *v = in[i + 1];
        if (v->cls == OC_CHAR) {
          if (!oc_str_ieq(v, "all")) index_ok = 0;
        } else if (oc_hasdata_cls(v->cls)) {
          oc_idx k;
          for (k = 0; k < oc_numel(v); k++)
            if (v->re[k] != 1) index_ok = 0;
        }
      } else if (oc_str_ieq(in[i], "PixelRegion")) {
        region = in[i + 1];
      }
      free(name);
      i += 2;
    }
    if (!index_ok) {
      free(fn);
      free(fmt);
      free(path);
      oc_error("imread: index/frames specified are outside the number of images");
    }
    if (io_read_file(path, &data) != 0) {
      char msg[2200];
      snprintf(msg, sizeof msg, "imread: unable to open file '%s'", path);
      free(fn);
      free(fmt);
      free(path);
      oc_error("%s", msg);
    }
    if (io_img_decode_any(data.p, data.n, &im, &err) != 0) {
      char msg[2300];
      snprintf(msg, sizeof msg, "imread: %s (%s)", err ? err : "cannot decode image", fn);
      io_buf_free(&data);
      free(fn);
      free(fmt);
      free(path);
      oc_error("%s", msg);
    }
    io_buf_free(&data);
    if (im.format[0] != 'P' && io_img_all_gray(&im)) io_img_collapse_gray(&im);
    if (region) {
      if (region->cls != OC_CELL || oc_numel(region) != 2) {
        io_img_free(&im);
        free(fn);
        free(fmt);
        free(path);
        oc_error("imread: PixelRegion must be a cell array with two vectors");
      }
      nrows = io_region(region->cell[0], im.h, &ri, "ROWS");
      ncols = io_region(region->cell[1], im.w, &ci, "COLS");
    }
  }
  {
    int H = im.h, W = im.w, nch = im.nch, x, y, k;
    oc_class cls = im.indexed || im.depth == 8 ? OC_UINT8 : im.depth == 16 ? OC_UINT16 : OC_LOGICAL;
    OV *r;
    int oh = ri ? nrows : H, ow = ci ? ncols : W;
    if (im.indexed && im.depth == 1) cls = OC_LOGICAL;
    if (nch == 3) {
      oc_idx dims[3];
      dims[0] = oh;
      dims[1] = ow;
      dims[2] = 3;
      r = oc_alloc_nd(cls, 3, dims);
    } else {
      r = oc_alloc(cls, oh, ow);
    }
    for (x = 0; x < ow; x++)
      for (y = 0; y < oh; y++) {
        int sy = ri ? ri[y] : y, sx = ci ? ci[x] : x;
        for (k = 0; k < nch; k++) r->re[(size_t)y + (size_t)oh * (size_t)x + (size_t)oh * (size_t)ow * (size_t)k] = im.px[((size_t)sy * (size_t)W + (size_t)sx) * (size_t)nch + (size_t)k];
      }
    out[0] = r;
    if (nout > 1) {
      if (im.indexed) {
        OV *m = oc_alloc(OC_DOUBLE, im.npal, 3);
        int p;
        for (p = 0; p < im.npal; p++)
          for (k = 0; k < 3; k++) m->re[p + im.npal * k] = im.pal[p * 3 + k] / 255.0;
        out[1] = m;
      } else {
        out[1] = oc_alloc(OC_DOUBLE, 0, 0);
      }
    }
    if (nout > 2) {
      if (im.alpha) {
        OV *a = oc_alloc(im.depth == 16 ? OC_UINT16 : OC_UINT8, oh, ow);
        for (x = 0; x < ow; x++)
          for (y = 0; y < oh; y++) {
            int sy = ri ? ri[y] : y, sx = ci ? ci[x] : x;
            a->re[(size_t)y + (size_t)oh * (size_t)x] = im.alpha[(size_t)sy * (size_t)W + (size_t)sx];
          }
        out[2] = a;
      } else {
        out[2] = oc_alloc(OC_DOUBLE, 0, 0);
      }
    }
  }
  io_img_free(&im);
  free(ri);
  free(ci);
  free(fn);
  free(fmt);
  free(path);
}

/* ---- imfinfo ---- */
static void io_set_str(OV *s, const char *name, const char *v) {
  OV *x = oc_str(v);
  if (!*v) {
    oc_unref(x);
    x = oc_alloc(OC_CHAR, 0, 0);
  }
  oc_struct_set(s, 0, name, x);
}

OCB(imfinfo) {
  char *fn, *path = NULL, *fmt = NULL;
  io_buf data = {0, 0, 0};
  io_img im;
  const char *err = NULL;
  double size = 0, mtime = 0;
  OV *s;
  OC_BI_PROLOGUE;
  oc_nargchk("imfinfo", nin, 1, 2);
  if (in[0]->cls != OC_CHAR) oc_error("imfinfo: FILENAME must be a string");
  if (nin > 1 && in[1]->cls != OC_CHAR) oc_error("imfinfo: EXT must be a string");
  fn = oc_to_cstr(in[0]);
  if (nin > 1) fmt = oc_to_cstr(in[1]);
  if (io_exists(fn) && !io_isdir(fn)) path = oc_strdup(fn);
  else if (fmt) {
    char *t = (char *)oc_malloc(strlen(fn) + strlen(fmt) + 2);
    sprintf(t, "%s.%s", fn, fmt);
    if (io_exists(t)) path = t;
    else free(t);
  }
  if (!path) {
    char msg[2200];
    snprintf(msg, sizeof msg, "imfinfo: unable to find file '%s'", fn);
    free(fn);
    free(fmt);
    oc_error("%s", msg);
  }
  if (io_read_file(path, &data) != 0 || io_img_decode_any(data.p, data.n, &im, &err) != 0) {
    char msg[2300];
    snprintf(msg, sizeof msg, "imfinfo: %s (%s)", err ? err : "cannot read file", fn);
    io_buf_free(&data);
    free(fn);
    free(fmt);
    free(path);
    oc_error("%s", msg);
  }
  sy_stat(path, NULL, &size, &mtime);
  if (io_img_all_gray(&im)) im.colortype = "grayscale";
  s = oc_struct_new(1, 1);
  {
    static const char *names[] = {"Filename", "FileModDate", "FileSize", "Format", "FormatVersion", "Width", "Height", "BitDepth",
                                  "ColorType", "DelayTime", "DisposalMethod", "LoopCount", "ByteOrder", "Gamma", "Chromaticities",
                                  "Comment", "Quality", "Compression", "Colormap", "Orientation", "ResolutionUnit", "XResolution",
                                  "YResolution", "Software", "Make", "Model", "DateTime", "ImageDescription", "Artist", "Copyright",
                                  "DigitalCamera", "GPSInfo", NULL};
    int k;
    for (k = 0; names[k]; k++) oc_struct_addfield(s, names[k]);
  }
  {
    char *abs = io_abspath(path), date[64];
    static const char *mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t t = (time_t)mtime;
    struct tm *tmv = localtime(&t);
    if (tmv) snprintf(date, sizeof date, "%2d-%s-%04d %02d:%02d:%02d", tmv->tm_mday, mon[tmv->tm_mon], tmv->tm_year + 1900, tmv->tm_hour, tmv->tm_min, tmv->tm_sec);
    else date[0] = 0;
    io_set_str(s, "Filename", abs);
    io_set_str(s, "FileModDate", date);
    free(abs);
  }
  oc_struct_set(s, 0, "FileSize", oc_scalar(size));
  io_set_str(s, "Format", im.format);
  io_set_str(s, "FormatVersion", "");
  oc_struct_set(s, 0, "Width", oc_scalar(im.w));
  oc_struct_set(s, 0, "Height", oc_scalar(im.h));
  oc_struct_set(s, 0, "BitDepth", oc_scalar(im.file_depth));
  io_set_str(s, "ColorType", im.colortype);
  oc_struct_set(s, 0, "DelayTime", oc_scalar(0));
  io_set_str(s, "DisposalMethod", "");
  oc_struct_set(s, 0, "LoopCount", oc_scalar(0));
  io_set_str(s, "ByteOrder", "undefined");
  oc_struct_set(s, 0, "Gamma", oc_scalar(0));
  oc_struct_set(s, 0, "Chromaticities", oc_alloc(OC_DOUBLE, 1, 0));
  io_set_str(s, "Comment", "");
  oc_struct_set(s, 0, "Quality", oc_scalar(75));
  io_set_str(s, "Compression", "undefined");
  if (im.indexed) {
    OV *m = oc_alloc(OC_DOUBLE, im.npal, 3);
    int p, k;
    for (p = 0; p < im.npal; p++)
      for (k = 0; k < 3; k++) m->re[p + im.npal * k] = im.pal[p * 3 + k] / 255.0;
    oc_struct_set(s, 0, "Colormap", m);
  } else {
    oc_struct_set(s, 0, "Colormap", oc_alloc(OC_DOUBLE, 0, 0));
  }
  oc_struct_set(s, 0, "Orientation", oc_scalar(1));
  io_set_str(s, "ResolutionUnit", im.resunit ? im.resunit : "undefined");
  oc_struct_set(s, 0, "XResolution", oc_scalar(im.xres));
  oc_struct_set(s, 0, "YResolution", oc_scalar(im.yres));
  io_set_str(s, "Software", "");
  io_set_str(s, "Make", "");
  io_set_str(s, "Model", "");
  io_set_str(s, "DateTime", "");
  io_set_str(s, "ImageDescription", "");
  io_set_str(s, "Artist", "");
  io_set_str(s, "Copyright", "");
  oc_struct_set(s, 0, "DigitalCamera", oc_struct_new(1, 1));
  oc_struct_set(s, 0, "GPSInfo", oc_struct_new(1, 1));
  out[0] = s;
  io_img_free(&im);
  io_buf_free(&data);
  free(fn);
  free(fmt);
  free(path);
}

/* ---- imwrite ---- */
static uint16_t io_q16(double v) {
  if (!(v > 0)) return 0;
  if (v >= 1) return 65535;
  return (uint16_t)(v * 65535.0 + 0.5);
}

OCB(imwrite) {
  const OV *img = NULL, *map = NULL, *alpha = NULL;
  int fi = 1, oi, i;
  char *fn, *ext = NULL;
  const char *pext;
  int quality = 75;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to imwrite");
  img = in[0];
  if (in[1]->cls == OC_CHAR) {
    fi = 1;
  } else if (nin >= 3 && in[2]->cls == OC_CHAR && oc_hasdata_cls(in[1]->cls) && in[1]->c == 3) {
    map = in[1];
    fi = 2;
  } else {
    oc_error("imwrite: no FILENAME specified");
  }
  fn = oc_to_cstr(in[fi]);
  oi = fi + 1;
  if (nin > oi && (nin - fi) % 2 == 0 && in[oi]->cls == OC_CHAR) {
    ext = oc_to_cstr(in[oi]);
    oi++;
  } else {
    const char *dot = strrchr(io_basename(fn), '.');
    ext = oc_strdup(dot ? dot + 1 : "");
  }
  if ((nin - oi) % 2 != 0) {
    free(fn);
    free(ext);
    oc_error("imwrite: invalid options");
  }
  for (i = oi; i + 1 < nin; i += 2) {
    if (in[i]->cls != OC_CHAR) {
      free(fn);
      free(ext);
      oc_error("imwrite: invalid options");
    }
    if (oc_str_ieq(in[i], "Alpha")) alpha = in[i + 1];
    else if (oc_str_ieq(in[i], "Quality")) quality = (int)oc_to_double(in[i + 1], "imwrite");
  }
  pext = ext;
  if (!*pext) {
    char msg[2200];
    snprintf(msg, sizeof msg, "imwrite: no extension found for %s to identify the image format", fn);
    free(fn);
    free(ext);
    oc_error("%s", msg);
  }
  {
    int is_png = !strcmp(pext, "png") || !strcmp(pext, "PNG");
    int is_bmp = !strcmp(pext, "bmp") || !strcmp(pext, "BMP");
    int is_jpg = !strcmp(pext, "jpg") || !strcmp(pext, "jpeg") || !strcmp(pext, "JPG") || !strcmp(pext, "JPEG");
    int H, W, nch, nd, k, indexed = 0, depth, x, y;
    uint16_t *px, *al = NULL;
    unsigned char pal[768];
    int npal = 0;
    oc_idx dims[OC_MAXDIMS];
    io_buf o = {0, 0, 0};
    if (!is_png && !is_bmp && !is_jpg) {
      char msg[600];
      snprintf(msg, sizeof msg, "imwrite: image format '%s' is not supported (octc writes PNG, BMP and JPEG)", pext);
      free(fn);
      free(ext);
      oc_error("%s", msg);
    }
    if (!(oc_hasdata_cls(img->cls)) || img->cls == OC_INT8 || img->cls == OC_INT16 || img->cls == OC_INT32 || img->cls == OC_INT64 || img->cls == OC_UINT32 || img->cls == OC_UINT64) {
      free(fn);
      free(ext);
      oc_error("__magick_write__: image type not supported");
    }
    nd = oc_get_dims(img, dims);
    H = (int)dims[0];
    W = (int)dims[1];
    if (nd > 3 || (nd == 3 && dims[2] != 3 && dims[2] != 1)) {
      free(fn);
      free(ext);
      oc_error("__magick_write__: image type not supported");
    }
    nch = nd == 3 && dims[2] == 3 ? 3 : 1;
    if (H < 1 || W < 1) {
      free(fn);
      free(ext);
      oc_error("imwrite: invalid empty image");
    }
    if (map) {
      oc_idx p;
      indexed = 1;
      if (nch != 1) {
        free(fn);
        free(ext);
        oc_error("imwrite: indexed images must be 2-D");
      }
      npal = (int)map->r;
      if (npal > 256 || npal < 1) {
        free(fn);
        free(ext);
        oc_error("imwrite: colormap must have between 1 and 256 entries");
      }
      for (p = 0; p < npal; p++)
        for (k = 0; k < 3; k++) {
          double v = map->re[p + map->r * k];
          pal[p * 3 + k] = (unsigned char)(v <= 0 ? 0 : v >= 1 ? 255 : (int)(v * 255.0 + 0.5));
        }
    }
    px = (uint16_t *)oc_malloc((size_t)H * (size_t)W * (size_t)nch * sizeof(uint16_t));
    if (img->cls == OC_LOGICAL) depth = 1;
    else if (img->cls == OC_UINT8) depth = 8;
    else if (img->cls == OC_UINT16) depth = 16;
    else depth = 16; /* double / single images are written with 16 bits */
    if (indexed) depth = 8;
    for (x = 0; x < W; x++)
      for (y = 0; y < H; y++)
        for (k = 0; k < nch; k++) {
          double v = img->re[(size_t)y + (size_t)H * (size_t)x + (size_t)H * (size_t)W * (size_t)k];
          uint16_t q;
          if (indexed) {
            double idx = (img->cls == OC_DOUBLE || img->cls == OC_SINGLE) ? v - 1 : v;
            if (idx < 0 || idx != floor(idx) || idx >= npal) {
              free(px);
              free(fn);
              free(ext);
              oc_error("imwrite: index values must be integers within the colormap range");
            }
            q = (uint16_t)idx;
          } else if (img->cls == OC_DOUBLE || img->cls == OC_SINGLE) {
            q = io_q16(v);
          } else {
            q = (uint16_t)v;
          }
          px[((size_t)y * (size_t)W + (size_t)x) * (size_t)nch + (size_t)k] = q;
        }
    if (alpha) {
      oc_idx n = (oc_idx)H * W;
      if (!oc_hasdata_cls(alpha->cls) || oc_numel(alpha) != n) {
        free(px);
        free(fn);
        free(ext);
        oc_error("imwrite: ALPHA must be a matrix of the same size as the image");
      }
      if (depth == 1) depth = 8;
      al = (uint16_t *)oc_malloc((size_t)n * sizeof(uint16_t));
      for (x = 0; x < W; x++)
        for (y = 0; y < H; y++) {
          double v = alpha->re[(size_t)y + (size_t)H * (size_t)x];
          uint16_t q;
          if (alpha->cls == OC_DOUBLE || alpha->cls == OC_SINGLE) q = depth == 16 ? io_q16(v) : (uint16_t)(v <= 0 ? 0 : v >= 1 ? 255 : (int)(v * 255.0 + 0.5));
          else if (alpha->cls == OC_LOGICAL) q = v ? (depth == 16 ? 65535 : 255) : 0;
          else if (alpha->cls == OC_UINT16) q = depth == 16 ? (uint16_t)v : (uint16_t)((unsigned)v / 257);
          else q = depth == 16 ? (uint16_t)((unsigned)v * 257) : (uint16_t)v;
          al[(size_t)y * (size_t)W + (size_t)x] = q;
        }
    }
    if (is_png) {
      io_png_encode(&o, W, H, nch, depth, px, al, indexed ? pal : NULL, npal);
    } else if (is_bmp) {
      if (depth == 16 && !indexed) {
        size_t i2;
        for (i2 = 0; i2 < (size_t)H * (size_t)W * (size_t)nch; i2++) px[i2] = (uint16_t)(px[i2] / 257);
      }
      if (depth == 1 && !indexed) {
        unsigned char bw[6] = {0, 0, 0, 255, 255, 255};
        io_bmp_encode(&o, W, H, 1, px, bw, 2);
      } else if (nch == 1 && !indexed) {
        /* gray images are stored as 24-bit RGB, like GraphicsMagick */
        uint16_t *rgb = (uint16_t *)oc_malloc((size_t)H * (size_t)W * 3 * sizeof(uint16_t));
        size_t i3;
        for (i3 = 0; i3 < (size_t)H * (size_t)W; i3++) rgb[i3 * 3] = rgb[i3 * 3 + 1] = rgb[i3 * 3 + 2] = px[i3];
        io_bmp_encode(&o, W, H, 3, rgb, NULL, 0);
        free(rgb);
      } else {
        io_bmp_encode(&o, W, H, nch, px, indexed ? pal : NULL, npal);
      }
    } else {
      unsigned char *p8 = (unsigned char *)oc_malloc((size_t)H * (size_t)W * (size_t)nch);
      size_t i2;
      for (i2 = 0; i2 < (size_t)H * (size_t)W * (size_t)nch; i2++) {
        unsigned v = px[i2];
        if (indexed) v = pal[v * 3];
        else if (depth == 16) v = v / 257;
        else if (depth == 1) v = v ? 255 : 0;
        p8[i2] = (unsigned char)v;
      }
      if (indexed) {
        /* expand a colormap to RGB */
        unsigned char *rgb = (unsigned char *)oc_malloc((size_t)H * (size_t)W * 3);
        for (i2 = 0; i2 < (size_t)H * (size_t)W; i2++) {
          int idx = px[i2];
          rgb[i2 * 3] = pal[idx * 3];
          rgb[i2 * 3 + 1] = pal[idx * 3 + 1];
          rgb[i2 * 3 + 2] = pal[idx * 3 + 2];
        }
        free(p8);
        p8 = rgb;
        nch = 3;
      }
      io_jpeg_encode(&o, W, H, nch, p8, quality);
      free(p8);
    }
    if (io_write_file(fn, o.p, o.n) != 0) {
      char msg[2300];
      snprintf(msg, sizeof msg, "imwrite: unable to write file '%s'", fn);
      io_buf_free(&o);
      free(px);
      free(al);
      free(fn);
      free(ext);
      oc_error("%s", msg);
    }
    io_buf_free(&o);
    free(px);
    free(al);
  }
  free(fn);
  free(ext);
}

/* ---- colour helpers ---- */
static int io_is_colormap(const OV *v) {
  oc_idx i, n;
  if (!oc_hasdata_cls(v->cls) || v->cls == OC_LOGICAL || v->cls == OC_CHAR || !oc_isfloat_cls(v->cls)) return 0;
  if (oc_ndims(v) != 2 || v->c != 3 || v->r < 1 || v->im) return 0;
  n = oc_numel(v);
  for (i = 0; i < n; i++)
    if (!(v->re[i] >= 0 && v->re[i] <= 1)) return 0;
  return 1;
}

OCB(rgb2gray) {
  const OV *x;
  int is_im = 1;
  oc_idx i, np, tot;
  double w0 = 0.298936, w1 = 0.587043, w2 = 0.114021, den = 1, off = 0;
  OV *r;
  oc_class cls;
  OC_BI_PROLOGUE;
  if (nin != 1) oc_error("Invalid call to rgb2gray");
  x = in[0];
  cls = (oc_class)x->cls;
  if (io_is_colormap(x)) {
    is_im = 0;
  } else {
    if (!(cls == OC_UINT8 || cls == OC_INT8 || cls == OC_INT16 || cls == OC_UINT16 || cls == OC_SINGLE || cls == OC_DOUBLE))
      oc_error("rgb2gray: RGB of invalid data type '%s'", oc_class_name(cls));
    if (oc_dim(x, 2) != 3) oc_error("rgb2gray: RGB must be a colormap or RGB image");
    if (x->im) oc_error("rgb2gray: RGB must be numeric and real");
    if (oc_ndims(x) > 4) oc_error("rgb2gray: invalid RGB with more than 4 dimensions");
  }
  if (oc_isint_cls(cls)) {
    off = oc_intmin(cls);
    den = oc_intmax(cls) - off;
  }
  tot = oc_numel(x);
  np = tot / 3;
  if (is_im) {
    oc_idx dims[OC_MAXDIMS];
    int nd = oc_get_dims(x, dims);
    dims[2] = 1;
    if (nd == 4) {
      dims[2] = dims[3];
      nd = 3;
    } else {
      nd = 2;
    }
    r = oc_alloc_nd(oc_isint_cls(cls) ? cls : cls, nd, dims);
    if (nd == 2) { r->r = dims[0]; r->c = dims[1]; }
  } else {
    r = oc_alloc(cls, x->r, 1);
  }
  for (i = 0; i < np; i++) {
    double a, b, c, g;
    if (is_im && oc_ndims(x) == 4) {
      oc_idx H = oc_dim(x, 0), W = oc_dim(x, 1), P = oc_dim(x, 3), pg = i / (H * W), q = i % (H * W);
      a = x->re[q + H * W * 0 + H * W * 3 * pg];
      b = x->re[q + H * W * 1 + H * W * 3 * pg];
      c = x->re[q + H * W * 2 + H * W * 3 * pg];
      (void)P;
    } else {
      a = x->re[i];
      b = x->re[i + np];
      c = x->re[i + 2 * np];
    }
    if (oc_isint_cls(cls)) {
      a = (a - off) / den;
      b = (b - off) / den;
      c = (c - off) / den;
    }
    g = a * w0 + b * w1 + c * w2;
    if (oc_isint_cls(cls)) {
      g = g * den + off;
      if (cls == OC_UINT8 || cls == OC_INT8 || cls == OC_UINT16 || cls == OC_INT16) {
        g = oc_saturate(cls, g);
      }
    } else if (cls == OC_SINGLE) {
      g = oc_saturate(OC_SINGLE, g);
    }
    r->re[i] = g;
  }
  out[0] = r;
}

OCB(gray2ind) {
  const OV *I;
  double n = 64, low = 0, scale = 1;
  OV *idx, *map;
  oc_idx i, cnt;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to gray2ind");
  I = in[0];
  if (!oc_hasdata_cls(I->cls) || I->im || oc_ndims(I) > 2) oc_error("gray2ind: I must be a grayscale or binary image");
  if (nin == 2) {
    n = oc_to_double(in[1], "gray2ind");
    if (n < 1 || n > 65536) oc_error("gray2ind: N must be a positive integer in the range [1, 65536]");
  } else if (I->cls == OC_LOGICAL) {
    n = 2;
  }
  if (!(I->cls == OC_LOGICAL || I->cls == OC_UINT8 || I->cls == OC_UINT16 || I->cls == OC_INT16 || I->cls == OC_SINGLE || I->cls == OC_DOUBLE))
    oc_error("gray2ind: invalid data type '%s'", oc_class_name(I->cls));
  cnt = oc_numel(I);
  if (oc_isfloat_cls(I->cls)) {
    for (i = 0; i < cnt; i++)
      if (I->re[i] < 0 || I->re[i] > 1) oc_error("gray2ind: floating point images may only contain values between 0 and 1");
  }
  if (oc_isint_cls(I->cls)) {
    low = oc_intmin(I->cls);
    scale = oc_intmax(I->cls) - low;
  }
  idx = oc_alloc(n <= 256 ? OC_UINT8 : OC_UINT16, I->r, I->c);
  for (i = 0; i < cnt; i++) {
    double v = (I->re[i] - low) * ((n - 1) / scale);
    idx->re[i] = oc_saturate(n <= 256 ? OC_UINT8 : OC_UINT16, v);
  }
  out[0] = idx;
  if (nout > 1) {
    int k, nn = (int)n;
    map = oc_alloc(OC_DOUBLE, nn, 3);
    for (k = 0; k < nn; k++) {
      double g = nn > 1 ? (double)k / (nn - 1) : 0;
      map->re[k] = map->re[k + nn] = map->re[k + 2 * nn] = g;
    }
    out[1] = map;
  }
}

/* validate an indexed image + colormap; returns the 1-based index of element i via idx1 */
static void io_ind_check(const char *caller, const OV *x, const OV *map, int *is_int) {
  oc_idx i, n = oc_numel(x);
  if (!oc_hasdata_cls(x->cls) || x->im || oc_ndims(x) != 2 || x->cls == OC_LOGICAL || x->cls == OC_CHAR) oc_error("%s: X must be an indexed image", caller);
  if (oc_isfloat_cls(x->cls)) {
    for (i = 0; i < n; i++)
      if (!isnan(x->re[i]) && x->re[i] != floor(x->re[i])) oc_error("%s: X must be an indexed image", caller);
    *is_int = 0;
  } else {
    if (oc_intmin(x->cls) != 0) oc_error("%s: X must be an indexed image", caller);
    *is_int = 1;
  }
  if (!io_is_colormap(map)) oc_error("%s: MAP must be a valid colormap", caller);
}

static double io_ind_row(const OV *x, oc_idx i, int is_int, oc_idx ncol, int *warn) {
  double v = x->re[i];
  if (isnan(v)) {
    *warn = 1;
    return (double)ncol;
  }
  if (!is_int && v < 1) {
    *warn = 1;
    return 1;
  }
  if (is_int) v += 1;
  if (v > (double)ncol) {
    *warn = 1;
    return (double)ncol;
  }
  return v;
}

OCB(ind2rgb) {
  const OV *x, *map;
  int is_int, warn = 0;
  oc_idx i, n, H, W;
  OV *R, *G, *B;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to ind2rgb");
  x = in[0];
  map = in[1];
  io_ind_check("ind2rgb", x, map, &is_int);
  n = oc_numel(x);
  H = x->r;
  W = x->c;
  if (nout <= 1) {
    oc_idx dims[3];
    dims[0] = H;
    dims[1] = W;
    dims[2] = 3;
    R = oc_alloc_nd(OC_DOUBLE, 3, dims);
    for (i = 0; i < n; i++) {
      oc_idx r = (oc_idx)io_ind_row(x, i, is_int, map->r, &warn) - 1;
      R->re[i] = map->re[r];
      R->re[i + n] = map->re[r + map->r];
      R->re[i + 2 * n] = map->re[r + 2 * map->r];
    }
    out[0] = R;
  } else {
    R = oc_alloc(OC_DOUBLE, H, W);
    G = oc_alloc(OC_DOUBLE, H, W);
    B = oc_alloc(OC_DOUBLE, H, W);
    for (i = 0; i < n; i++) {
      oc_idx r = (oc_idx)io_ind_row(x, i, is_int, map->r, &warn) - 1;
      R->re[i] = map->re[r];
      G->re[i] = map->re[r + map->r];
      B->re[i] = map->re[r + 2 * map->r];
    }
    out[0] = R;
    out[1] = G;
    if (nout > 2) out[2] = B;
    else oc_unref(B);
  }
  if (warn) oc_warning_id("Octave:ind2rgb:invalid-idx-img", "ind2rgb: indexed image contains colors outside of colormap");
}

OCB(ind2gray) {
  const OV *x, *map;
  int is_int, warn = 0;
  oc_idx i, n;
  OV *r;
  OC_BI_PROLOGUE;
  if (nin != 2) oc_error("Invalid call to ind2gray");
  x = in[0];
  map = in[1];
  io_ind_check("ind2gray", x, map, &is_int);
  n = oc_numel(x);
  r = oc_alloc((oc_class)x->cls, x->r, x->c);
  for (i = 0; i < n; i++) {
    oc_idx k = (oc_idx)io_ind_row(x, i, is_int, map->r, &warn) - 1;
    double g = map->re[k] * 0.29894 + map->re[k + map->r] * 0.58704 + map->re[k + 2 * map->r] * 0.11402;
    if (is_int) {
      /* map *= intmax (class): the product is an integer-class value */
      g = g * oc_intmax(x->cls);
      g = oc_saturate((oc_class)x->cls, g);
    } else if (x->cls == OC_SINGLE) {
      g = oc_saturate(OC_SINGLE, g);
    }
    r->re[i] = g;
  }
  out[0] = r;
  if (warn) oc_warning_id("Octave:ind2gray:invalid-idx-img", "ind2gray: indexed image contains colors outside of colormap");
}
