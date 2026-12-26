/*
 * io_file.c - stream I/O: fopen/fclose/fread/fwrite with all precisions, skip and
 * byte order, fseek/ftell/frewind/fskipl/ferror/freport, tmpfile/mkstemp.
 * Part of octrt_io.c (included, not compiled on its own).
 */

#define IO_MAXFID 256
static char io_fmode[IO_MAXFID][8];
static unsigned char io_farch[IO_MAXFID]; /* 0 = little endian, 1 = big endian */
static unsigned char io_fused[IO_MAXFID];

static int io_valid_fid(int fid) {
  if (fid >= 0 && fid <= 2) return 1;
  return fid >= 3 && oc_fid_name(fid)[0] != 0;
}

static int io_fid_arg(const char *fn, const OV *v) {
  double d;
  int fid;
  if (!oc_hasdata_cls(v->cls) || oc_numel(v) != 1) oc_error("%s: invalid stream specified", fn);
  d = v->re[0];
  fid = (int)d;
  if (d != (double)fid || !io_valid_fid(fid)) oc_error("%s: invalid stream number = %d", fn, fid);
  return fid;
}

static int io_arch_parse(const char *fn, const OV *v) {
  char *s;
  int r = 0;
  if (v->cls != OC_CHAR) oc_error("%s: ARCH architecture type must be a string", fn);
  s = oc_to_cstr(v);
  if (!strcmp(s, "native") || !strcmp(s, "n") || !strcmp(s, "ieee-le") || !strcmp(s, "l")) r = 0;
  else if (!strcmp(s, "ieee-be") || !strcmp(s, "b")) r = 1;
  else {
    char msg[200];
    snprintf(msg, sizeof msg, "%s: invalid architecture type specified", fn);
    free(s);
    oc_error("%s", msg);
  }
  free(s);
  return r;
}

OCB(fopen) {
  OC_BI_PROLOGUE;
  io_nargchk("fopen", nin, 1, 4);
  if (nin == 1 && oc_hasdata_cls(in[0]->cls) && in[0]->cls != OC_CHAR) {
    int fid = io_fid_arg("fopen", in[0]);
    out[0] = oc_str(oc_fid_name(fid));
    if (nout > 1) out[1] = oc_str(fid == 0 ? "r" : fid <= 2 ? "w" : io_fmode[fid][0] ? io_fmode[fid] : "rb");
    if (nout > 2) out[2] = oc_str("ieee-le");
    return;
  }
  if (in[0]->cls != OC_CHAR) oc_error("fopen: invalid stream specified");
  if (oc_str_eq(in[0], "all") && nin == 1) {
    int fid, n = 0;
    OV *r;
    for (fid = 3; fid < IO_MAXFID; fid++)
      if (io_valid_fid(fid)) n++;
    if (n == 0) {
      out[0] = oc_empty();
      return;
    }
    r = oc_alloc(OC_DOUBLE, n, 1);
    n = 0;
    for (fid = 3; fid < IO_MAXFID; fid++)
      if (io_valid_fid(fid)) r->re[n++] = fid;
    out[0] = r;
    return;
  }
  {
    char *name = oc_to_cstr(in[0]), *mode = nin >= 2 ? oc_to_cstr(in[1]) : oc_strdup("r");
    int arch = 0, plus = 0, text = 0, i;
    char kind = 0, cmode[8], norm[8];
    FILE *f;
    if (nin >= 2 && in[1]->cls != OC_CHAR) {
      free(name);
      free(mode);
      oc_error("fopen: file mode must be a string");
    }
    if (nin >= 3) {
      if (in[2]->cls != OC_CHAR) {
        free(name);
        free(mode);
        oc_error("fopen: ARCH architecture type must be a string");
      }
      arch = io_arch_parse("fopen", in[2]);
    }
    for (i = 0; mode[i]; i++) {
      char c = mode[i];
      if ((c == 'r' || c == 'w' || c == 'a') && !kind) kind = c;
      else if (c == '+') plus = 1;
      else if (c == 't') text = 1;
      else if (c == 'b') text = 0;
      else {
        free(name);
        free(mode);
        oc_error("invalid mode specified");
      }
    }
    if (!kind) {
      free(name);
      free(mode);
      oc_error("invalid mode specified");
    }
    snprintf(norm, sizeof norm, "%c%s%s", kind, plus ? "+" : "", text ? "" : "b");
    snprintf(cmode, sizeof cmode, "%c%sb", kind, plus ? "+" : "");
    errno = 0;
    f = fopen(name, cmode);
    if (!f) {
      out[0] = oc_scalar(-1);
      if (nout > 1) out[1] = oc_str(strerror(errno));
    } else {
      int fid = oc_fid_open(f, name, norm);
      out[0] = oc_scalar(fid);
      if (fid >= 0 && fid < IO_MAXFID) {
        strncpy(io_fmode[fid], norm, 7);
        io_fmode[fid][7] = 0;
        io_farch[fid] = (unsigned char)arch;
        io_fused[fid] = 1;
      }
      if (nout > 1) out[1] = oc_alloc(OC_CHAR, 0, 0);
    }
    free(name);
    free(mode);
  }
}

OCB(fclose) {
  OC_BI_PROLOGUE;
  io_nargchk("fclose", nin, 1, 1);
  if (in[0]->cls == OC_CHAR && oc_str_eq(in[0], "all")) {
    int fid;
    for (fid = 3; fid < IO_MAXFID; fid++)
      if (io_valid_fid(fid)) {
        oc_fid_close(fid);
        io_fmode[fid][0] = 0;
      }
    out[0] = oc_scalar(0);
    return;
  }
  {
    int fid = io_fid_arg("fclose", in[0]);
    if (fid <= 2) {
      out[0] = oc_scalar(0);
      return;
    }
    if (fid < IO_MAXFID) io_fmode[fid][0] = 0;
    out[0] = oc_scalar(oc_fid_close(fid));
  }
}

/* ---- precisions ---- */
typedef struct {
  int size;      /* bytes */
  int kind;      /* 0 signed int, 1 unsigned int, 2 float */
  oc_class cls;  /* natural output class */
} io_prec;

static int io_prec_lookup(const char *name, io_prec *p) {
  static const struct {
    const char *n;
    int size, kind;
    oc_class cls;
  } t[] = {{"int8", 1, 0, OC_INT8},       {"integer*1", 1, 0, OC_INT8},    {"schar", 1, 0, OC_INT8},       {"signed char", 1, 0, OC_INT8},
           {"uint8", 1, 1, OC_UINT8},     {"uchar", 1, 1, OC_UINT8},       {"unsigned char", 1, 1, OC_UINT8}, {"char*1", 1, 1, OC_CHAR},
           {"char", 1, 0, OC_CHAR},       {"int16", 2, 0, OC_INT16},       {"integer*2", 2, 0, OC_INT16},  {"short", 2, 0, OC_INT16},
           {"uint16", 2, 1, OC_UINT16},   {"ushort", 2, 1, OC_UINT16},     {"unsigned short", 2, 1, OC_UINT16}, {"int32", 4, 0, OC_INT32},
           {"integer*4", 4, 0, OC_INT32}, {"int", 4, 0, OC_INT32},         {"uint32", 4, 1, OC_UINT32},    {"uint", 4, 1, OC_UINT32},
           {"unsigned int", 4, 1, OC_UINT32}, {"int64", 8, 0, OC_INT64},   {"integer*8", 8, 0, OC_INT64},  {"uint64", 8, 1, OC_UINT64},
#ifdef _WIN32
           {"long", 4, 0, OC_INT32},      {"ulong", 4, 1, OC_UINT32},      {"unsigned long", 4, 1, OC_UINT32},
#else
           {"long", 8, 0, OC_INT64},      {"ulong", 8, 1, OC_UINT64},      {"unsigned long", 8, 1, OC_UINT64},
#endif
           {"float32", 4, 2, OC_SINGLE},  {"single", 4, 2, OC_SINGLE},     {"float", 4, 2, OC_SINGLE},     {"real*4", 4, 2, OC_SINGLE},
           {"float64", 8, 2, OC_DOUBLE},  {"double", 8, 2, OC_DOUBLE},     {"real*8", 8, 2, OC_DOUBLE},    {NULL, 0, 0, OC_DOUBLE}};
  int i;
  char key[64];
  size_t l = 0;
  while (*name == ' ') name++;
  for (; name[l] && l < sizeof key - 1; l++) key[l] = name[l];
  key[l] = 0;
  while (l > 0 && key[l - 1] == ' ') key[--l] = 0;
  for (i = 0; t[i].n; i++)
    if (!strcmp(key, t[i].n)) {
      p->size = t[i].size;
      p->kind = t[i].kind;
      p->cls = t[i].cls;
      return 1;
    }
  return 0;
}

/* Parse "[N*]in[=>out]" / "*in". block = N (default 1). */
static void io_prec_parse(const char *fn, const OV *v, io_prec *in_p, oc_class *out_cls, int *block, int *explicit_out) {
  char *s = oc_to_cstr(v), *p = s, *arrow;
  oc_class outc = OC_DOUBLE;
  int star = 0;
  *block = 1;
  *explicit_out = 0;
  while (*p == ' ') p++;
  if (*p == '*') {
    star = 1;
    p++;
  } else if (isdigit((unsigned char)*p)) {
    char *e;
    long b = strtol(p, &e, 10);
    while (*e == ' ') e++;
    if (*e == '*') {
      *block = (int)b;
      p = e + 1;
    }
  }
  arrow = strstr(p, "=>");
  if (arrow) {
    char left[64], right[64];
    size_t ll = (size_t)(arrow - p);
    io_prec q;
    if (ll >= sizeof left) ll = sizeof left - 1;
    memcpy(left, p, ll);
    left[ll] = 0;
    snprintf(right, sizeof right, "%s", arrow + 2);
    if (!io_prec_lookup(left, in_p) || !io_prec_lookup(right, &q)) {
      char msg[200];
      snprintf(msg, sizeof msg, "%s: invalid PRECISION specified", fn);
      free(s);
      oc_error("%s", msg);
    }
    outc = q.cls;
    *explicit_out = 1;
  } else {
    if (!io_prec_lookup(p, in_p)) {
      char msg[200];
      snprintf(msg, sizeof msg, "%s: invalid PRECISION specified", fn);
      free(s);
      oc_error("%s", msg);
    }
    if (star) {
      outc = in_p->cls;
      *explicit_out = 1;
    }
  }
  if (*block < 1) *block = 1;
  *out_cls = outc;
  free(s);
}

static double io_decode_elem(const unsigned char *b, const io_prec *p, int be) {
  unsigned char t[8];
  int i;
  for (i = 0; i < p->size; i++) t[i] = be ? b[p->size - 1 - i] : b[i];
  if (p->kind == 2) {
    if (p->size == 4) {
      float f;
      memcpy(&f, t, 4);
      return (double)f;
    } else {
      double d;
      memcpy(&d, t, 8);
      return d;
    }
  } else {
    uint64_t u = 0;
    for (i = p->size - 1; i >= 0; i--) u = (u << 8) | t[i];
    if (p->kind == 1) return (double)u;
    switch (p->size) {
      case 1: return (double)(int8_t)u;
      case 2: return (double)(int16_t)u;
      case 4: return (double)(int32_t)u;
      default: return (double)(int64_t)u;
    }
  }
}

static void io_encode_elem(unsigned char *b, const io_prec *p, double v, int be) {
  unsigned char t[8];
  int i;
  if (p->kind == 2) {
    if (p->size == 4) {
      float f = (float)v;
      memcpy(t, &f, 4);
    } else {
      memcpy(t, &v, 8);
    }
  } else {
    uint64_t u;
    if (isnan(v)) v = 0;
    v = floor(v + 0.5) == v ? v : (v < 0 ? -floor(-v + 0.5) : floor(v + 0.5));
    if (p->kind == 1) {
      double mx = p->size == 8 ? 18446744073709551615.0 : (double)((1ULL << (8 * p->size)) - 1);
      if (v < 0) v = 0;
      if (v > mx) v = mx;
      u = v >= 18446744073709551615.0 ? ~0ULL : (uint64_t)v;
    } else {
      double mx = p->size == 8 ? 9223372036854775807.0 : (double)((1LL << (8 * p->size - 1)) - 1);
      double mn = p->size == 8 ? -9223372036854775808.0 : -(double)(1LL << (8 * p->size - 1));
      if (v < mn) v = mn;
      if (v > mx) v = mx;
      u = (uint64_t)(int64_t)(v >= 9223372036854775807.0 ? 9223372036854775807LL : (int64_t)v);
    }
    for (i = 0; i < p->size; i++) t[i] = (unsigned char)(u >> (8 * i));
  }
  for (i = 0; i < p->size; i++) b[i] = be ? t[p->size - 1 - i] : t[i];
}

OCB(fread) {
  int fid, block = 1, expl, be, skip = 0, i;
  FILE *f;
  io_prec p = {1, 1, OC_UINT8};
  oc_class outc = OC_DOUBLE;
  double nmax = INFINITY, rows = -1;
  int sizespec = 0; /* 0 scalar/inf, 1 [M,N] */
  oc_idx cols = -1;
  double *vals = NULL;
  size_t nv = 0, cap = 0;
  OV *r;
  OC_BI_PROLOGUE;
  io_nargchk("fread", nin, 1, 5);
  fid = io_fid_arg("fread", in[0]);
  f = oc_fid_file(fid);
  be = (fid > 2 && fid < IO_MAXFID) ? io_farch[fid] : 0;
  if (nin >= 2 && in[1]->cls != OC_CHAR) {
    const OV *s = in[1];
    if (!oc_hasdata_cls(s->cls) || (oc_numel(s) != 1 && oc_numel(s) != 2)) oc_error("fread: invalid SIZE specification");
    if (oc_numel(s) == 1) {
      nmax = s->re[0];
      if (nmax < 0) oc_error("fread: invalid SIZE specification");
    } else {
      rows = s->re[0];
      if (rows < 0 || rows != floor(rows)) oc_error("fread: invalid SIZE specification");
      sizespec = 1;
      if (isinf(s->re[1])) {
        nmax = INFINITY;
      } else {
        cols = (oc_idx)s->re[1];
        nmax = rows * s->re[1];
      }
    }
  }
  {
    int a = 2, have_prec = 0;
    if (nin >= 2 && in[1]->cls == OC_CHAR) a = 1;
    if (nin > a && in[a]->cls == OC_CHAR) {
      io_prec_parse("fread", in[a], &p, &outc, &block, &expl);
      have_prec = 1;
      a++;
    }
    if (!have_prec) {
      p.size = 1;
      p.kind = 1;
      p.cls = OC_UINT8;
      outc = OC_DOUBLE;
    }
    if (nin > a && in[a]->cls != OC_CHAR) {
      skip = (int)oc_to_double(in[a], "fread");
      a++;
    }
    if (nin > a) be = io_arch_parse("fread", in[a]);
  }
  /* read */
  {
    unsigned char buf[8], *chunk = NULL;
    size_t inblock = 0;
    int bulk = (skip == 0);
    if (bulk) {
      /* make room for the rest of the file at once where its size is known */
      long at = ftell(f), end = -1;
      chunk = (unsigned char *)oc_malloc(65536);
      if (at >= 0 && nmax > 4096 && fseek(f, 0, SEEK_END) == 0) {
        end = ftell(f);
        fseek(f, at, SEEK_SET);
      }
      if (end > at) {
        double room = (double)((end - at) / p.size) + 1;
        cap = (size_t)(room < nmax ? room : nmax);
        vals = (double *)oc_malloc((cap ? cap : 1) * sizeof(double));
      }
    }
    while ((double)nv < nmax) {
      if (bulk) {
        size_t want = 65536 / (size_t)p.size, got, k;
        if (nmax - (double)nv < (double)want) want = (size_t)(nmax - (double)nv);
        got = fread(chunk, (size_t)p.size, want, f);
        if (got == 0) break;
        if (nv + got > cap) {
          cap = (nv + got) * 2 + 16;
          vals = (double *)oc_realloc(vals, cap * sizeof(double));
        }
        if (p.size == 1 && p.kind == 1)
          for (k = 0; k < got; k++) vals[nv + k] = chunk[k];
        else
          for (k = 0; k < got; k++) vals[nv + k] = io_decode_elem(chunk + k * (size_t)p.size, &p, be);
        nv += got;
        if (got < want) break;
      } else {
        if (fread(buf, (size_t)p.size, 1, f) != 1) break;
        if (nv + 1 > cap) {
          cap = cap * 2 + 64;
          vals = (double *)oc_realloc(vals, cap * sizeof(double));
        }
        vals[nv++] = io_decode_elem(buf, &p, be);
        inblock++;
        if ((int)inblock >= block) {
          inblock = 0;
          if (skip > 0) fseek(f, skip, SEEK_CUR);
        }
      }
    }
    free(chunk);
  }
  (void)i;
  /* shape */
  if (sizespec) {
    oc_idx m = (oc_idx)rows, n;
    if (m == 0 || (nv == 0 && cols >= 0)) {
      r = oc_alloc(outc, 0, 0);
    } else {
      n = (oc_idx)((nv + (size_t)m - 1) / (size_t)m);
      if (cols >= 0 && n > cols) n = cols;
      r = oc_alloc(outc, m, n);
      if (nv && m * n) memcpy(r->re, vals, sizeof(double) * ((oc_idx)nv < m * n ? nv : (size_t)(m * n)));
      goto done;
    }
  } else {
    r = oc_alloc(outc, (oc_idx)nv, nv ? 1 : 0);
    if (nv == 0) { /* 0x1 when reading to the end of the file, 0x0 for a count */
      r->r = 0;
      r->c = isinf(nmax) ? 1 : 0;
    }
  }
  if (nv && oc_numel(r)) memcpy(r->re, vals, sizeof(double) * ((oc_idx)nv < oc_numel(r) ? nv : (size_t)oc_numel(r)));
done:
  if (outc != OC_DOUBLE && outc != OC_SINGLE && outc != OC_CHAR && outc != OC_LOGICAL) {
    oc_idx k;
    for (k = 0; k < oc_numel(r); k++) r->re[k] = oc_saturate(outc, r->re[k]);
  } else if (outc == OC_SINGLE) {
    oc_idx k;
    for (k = 0; k < oc_numel(r); k++) r->re[k] = (double)(float)r->re[k];
  }
  free(vals);
  out[0] = r;
  if (nout > 1) out[1] = oc_scalar((double)nv);
}

OCB(fwrite) {
  int fid, be, skip = 0, block = 1, expl;
  FILE *f;
  io_prec p = {1, 1, OC_UINT8};
  oc_class outc;
  oc_idx i, n, written = 0;
  OC_BI_PROLOGUE;
  io_nargchk("fwrite", nin, 2, 5);
  fid = io_fid_arg("fwrite", in[0]);
  f = oc_fid_file(fid);
  be = (fid > 2 && fid < IO_MAXFID) ? io_farch[fid] : 0;
  if (!oc_hasdata_cls(in[1]->cls)) oc_error("fwrite: wrong type argument '%s'", oc_class_name(in[1]->cls));
  if (nin >= 3) {
    if (in[2]->cls != OC_CHAR) oc_error("fwrite: PRECISION must be a string");
    io_prec_parse("fwrite", in[2], &p, &outc, &block, &expl);
  }
  if (nin >= 4) skip = (int)oc_to_double(in[3], "fwrite");
  if (nin >= 5) be = io_arch_parse("fwrite", in[4]);
  n = oc_numel(in[1]);
  {
    unsigned char *buf = (unsigned char *)oc_malloc((size_t)p.size * (size_t)(n > 0 ? n : 1));
    if (skip == 0) {
      for (i = 0; i < n; i++) io_encode_elem(buf + (size_t)i * (size_t)p.size, &p, in[1]->re[i], be);
      written = (oc_idx)fwrite(buf, (size_t)p.size, (size_t)n, f);
    } else {
      for (i = 0; i < n; i++) {
        if (i % block == 0 && skip > 0) {
          /* skip bytes before each block: extend the file with zeros when seeking past its end */
          long cur = ftell(f);
          if (fseek(f, skip, SEEK_CUR) != 0) {
            int z;
            fseek(f, cur, SEEK_SET);
            for (z = 0; z < skip; z++) fputc(0, f);
          }
        }
        io_encode_elem(buf, &p, in[1]->re[i], be);
        if (fwrite(buf, (size_t)p.size, 1, f) != 1) break;
        written++;
      }
    }
    free(buf);
  }
  if (nout > 0) out[0] = oc_scalar((double)written);
}

/* ---- positioning ---- */
OCB(fseek) {
  int fid, origin = SEEK_SET, rc;
  double off;
  FILE *f;
  OC_BI_PROLOGUE;
  io_nargchk("fseek", nin, 2, 3);
  fid = io_fid_arg("fseek", in[0]);
  f = oc_fid_file(fid);
  off = oc_to_double(in[1], "fseek");
  if (nin >= 3) {
    if (in[2]->cls == OC_CHAR) {
      if (oc_str_eq(in[2], "bof")) origin = SEEK_SET;
      else if (oc_str_eq(in[2], "cof")) origin = SEEK_CUR;
      else if (oc_str_eq(in[2], "eof")) origin = SEEK_END;
      else oc_error("fseek: invalid value for origin");
    } else {
      double o = oc_to_double(in[2], "fseek");
      if (o == -1) origin = SEEK_SET;
      else if (o == 0) origin = SEEK_CUR;
      else if (o == 1) origin = SEEK_END;
      else oc_error("fseek: invalid value for origin");
    }
  }
  {
    /* Octave refuses to position outside of the file */
    long cur = ftell(f), size, target;
    if (cur < 0) {
      out[0] = oc_scalar(-1);
      return;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    target = origin == SEEK_SET ? (long)off : origin == SEEK_CUR ? cur + (long)off : size + (long)off;
    if (target < 0 || target > size) {
      fseek(f, cur, SEEK_SET);
      rc = -1;
    } else {
      rc = fseek(f, target, SEEK_SET);
    }
  }
  clearerr(f);
  out[0] = oc_scalar(rc == 0 ? 0 : -1);
}

OCB(ftell) {
  int fid;
  OC_BI_PROLOGUE;
  io_nargchk("ftell", nin, 1, 1);
  fid = io_fid_arg("ftell", in[0]);
  out[0] = oc_scalar((double)ftell(oc_fid_file(fid)));
}

OCB(frewind) {
  int fid;
  FILE *f;
  OC_BI_PROLOGUE;
  io_nargchk("frewind", nin, 1, 1);
  fid = io_fid_arg("frewind", in[0]);
  f = oc_fid_file(fid);
  fseek(f, 0, SEEK_SET);
  clearerr(f);
  if (nout > 0) out[0] = oc_scalar(0);
}

OCB(fskipl) {
  int fid;
  FILE *f;
  double want = 1, got = 0;
  int ch, pending = 0;
  OC_BI_PROLOGUE;
  io_nargchk("fskipl", nin, 1, 2);
  fid = io_fid_arg("fskipl", in[0]);
  f = oc_fid_file(fid);
  if (nin >= 2) want = oc_to_double(in[1], "fskipl");
  while (got < want && (ch = fgetc(f)) != EOF) {
    pending = 1;
    if (ch == '\n') {
      got++;
      pending = 0;
    }
  }
  if (pending && got < want) got++;
  out[0] = oc_scalar(got);
}

OCB(ferror) {
  int fid;
  OC_BI_PROLOGUE;
  io_nargchk("ferror", nin, 1, 2);
  fid = io_fid_arg("ferror", in[0]);
  {
    FILE *f = oc_fid_file(fid);
    int e = ferror(f);
    if (nin >= 2 && in[1]->cls == OC_CHAR && oc_str_eq(in[1], "clear")) clearerr(f);
    out[0] = e ? oc_str("error") : oc_alloc(OC_CHAR, 0, 0);
    if (nout > 1) out[1] = oc_scalar(e ? 1 : 0);
  }
}

OCB(freport) {
  int fid;
  OC_BI_PROLOGUE;
  io_nargchk("freport", nin, 0, 0);
  printf("\n  number  mode  arch       name\n  ------  ----  ----       ----\n");
  for (fid = 0; fid < IO_MAXFID; fid++) {
    if (!io_valid_fid(fid)) continue;
    printf("  %4d     %-3s  %-9s  %s\n", fid, fid == 0 ? "r" : fid <= 2 ? "w" : (io_fmode[fid][0] ? io_fmode[fid] : "rb"),
           fid > 2 && fid < IO_MAXFID && io_farch[fid] ? "ieee-be" : "ieee-le", oc_fid_name(fid));
  }
  printf("\n");
  fflush(stdout);
}

OCB(tmpfile) {
  FILE *f;
  OC_BI_PROLOGUE;
  io_nargchk("tmpfile", nin, 0, 0);
  f = tmpfile();
  if (!f) {
    out[0] = oc_scalar(-1);
    if (nout > 1) out[1] = oc_str(strerror(errno));
    return;
  }
  {
    int fid = oc_fid_open(f, "", "w+b");
    if (fid < IO_MAXFID) {
      strcpy(io_fmode[fid], "w+b");
      io_farch[fid] = 0;
    }
    out[0] = oc_scalar(fid);
    if (nout > 1) out[1] = oc_alloc(OC_CHAR, 0, 0);
  }
}

OCB(mkstemp) {
  char *tmpl, *path;
  FILE *f = NULL;
  int tries;
  OC_BI_PROLOGUE;
  io_nargchk("mkstemp", nin, 1, 2);
  if (in[0]->cls != OC_CHAR) oc_error("mkstemp: TEMPLATE argument must be a string");
  tmpl = oc_to_cstr(in[0]);
  path = oc_strdup(tmpl);
  {
    size_t l = strlen(tmpl);
    if (l < 6 || strcmp(tmpl + l - 6, "XXXXXX") != 0) {
      free(tmpl);
      free(path);
      out[0] = oc_scalar(-1);
      if (nout > 1) out[1] = oc_str("");
      if (nout > 2) out[2] = oc_str("Invalid argument");
      return;
    }
    for (tries = 0; tries < 100 && !f; tries++) {
      static const char al[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
      int k;
      static unsigned seed = 0;
      if (!seed) seed = (unsigned)time(NULL) ^ (unsigned)(size_t)&seed;
      for (k = 0; k < 6; k++) {
        seed = seed * 1103515245u + 12345u;
        path[l - 6 + (size_t)k] = al[(seed >> 16) % 62];
      }
      if (!io_exists(path)) f = fopen(path, "w+b");
    }
  }
  if (!f) {
    out[0] = oc_scalar(-1);
    if (nout > 1) out[1] = oc_str("");
    if (nout > 2) out[2] = oc_str(strerror(errno));
  } else {
    int fid = oc_fid_open(f, path, "w+b");
    if (fid < IO_MAXFID) {
      strcpy(io_fmode[fid], "w+b");
      io_farch[fid] = 0;
    }
    out[0] = oc_scalar(fid);
    if (nout > 1) out[1] = oc_str(path);
    if (nout > 2) out[2] = oc_alloc(OC_CHAR, 0, 0);
  }
  free(tmpl);
  free(path);
}

OCB(SEEK_SET) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(-1);
}
OCB(SEEK_CUR) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(0);
}
OCB(SEEK_END) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(1);
}

OCB(feof) {
  int fid;
  OC_BI_PROLOGUE;
  io_nargchk("feof", nin, 1, 1);
  fid = io_fid_arg("feof", in[0]);
  out[0] = oc_logical(feof(oc_fid_file(fid)) != 0);
}
