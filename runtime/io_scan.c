/*
 * io_scan.c - scanf engine behind sscanf and fscanf.
 * Part of octrt_io.c (included, not compiled on its own).
 */

static int io_ncasecmp(const char *a, const char *b, size_t n) {
  size_t i;
  for (i = 0; i < n; i++) {
    int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
    if (x != y) return x - y;
  }
  return 0;
}

typedef struct {
  int type;   /* 0 literal char, 1 whitespace, 2 conversion */
  char conv;  /* d i u x o f s c [ */
  char lit;
  int skip;   /* %* */
  int width;  /* 0 = none */
  unsigned char set[256];
  int allchar; /* conversion yields characters */
} io_sf;

typedef struct {
  io_sf *e;
  int n, nconv;
  int allchar; /* every assigning conversion is character valued */
} io_sfmt;

static void io_sfmt_free(io_sfmt *f) {
  free(f->e);
  f->e = NULL;
  f->n = 0;
}

static int io_sfmt_parse(const char *fn, const char *s, io_sfmt *f) {
  size_t cap = strlen(s) + 2;
  const char *p = s;
  f->e = (io_sf *)oc_calloc(cap, sizeof(io_sf));
  f->n = 0;
  f->nconv = 0;
  f->allchar = 1;
  while (*p) {
    io_sf *e = &f->e[f->n];
    if (isspace((unsigned char)*p)) {
      while (isspace((unsigned char)*p)) p++;
      e->type = 1;
      f->n++;
    } else if (*p == '%') {
      p++;
      if (*p == '%') {
        e->type = 0;
        e->lit = '%';
        p++;
        f->n++;
        continue;
      }
      e->type = 2;
      if (*p == '*') {
        e->skip = 1;
        p++;
      }
      while (isdigit((unsigned char)*p)) e->width = e->width * 10 + (*p++ - '0');
      while (*p == 'l' || *p == 'h' || *p == 'L') p++;
      switch (*p) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'f': case 'e': case 'g': case 'E': case 'G': case 'n':
          e->conv = *p == 'X' ? 'x' : (*p == 'e' || *p == 'g' || *p == 'E' || *p == 'G') ? 'f' : *p;
          p++;
          break;
        case 's': case 'c':
          e->conv = *p;
          e->allchar = 1;
          p++;
          break;
        case '[': {
          int neg = 0, first = 1, k;
          p++;
          if (*p == '^') {
            neg = 1;
            p++;
          }
          memset(e->set, 0, sizeof e->set);
          while (*p && (*p != ']' || first)) {
            if (p[1] == '-' && p[2] && p[2] != ']') {
              for (k = (unsigned char)p[0]; k <= (unsigned char)p[2]; k++) e->set[k] = 1;
              p += 3;
            } else {
              e->set[(unsigned char)*p] = 1;
              p++;
            }
            first = 0;
          }
          if (*p != ']') {
            free(f->e);
            f->e = NULL;
            oc_error("%s: invalid format specified", fn);
          }
          p++;
          if (neg)
            for (k = 0; k < 256; k++) e->set[k] = !e->set[k];
          e->conv = '[';
          e->allchar = 1;
          break;
        }
        default:
          free(f->e);
          f->e = NULL;
          oc_error("%s: invalid format specified", fn);
      }
      if (!e->skip) {
        f->nconv++;
        if (!e->allchar) f->allchar = 0;
      }
      f->n++;
    } else {
      e->type = 0;
      e->lit = *p++;
      f->n++;
    }
  }
  return 0;
}

static int io_sc_float(const char *s, size_t p, size_t end, double *val, size_t *np) {
  size_t q = p;
  int neg = 0, nd = 0;
  double v = 0;
  if (q < end && (s[q] == '+' || s[q] == '-')) {
    neg = s[q] == '-';
    q++;
  }
  if (q + 3 <= end && (s[q] == 'I' || s[q] == 'i') && (s[q + 1] == 'n' || s[q + 1] == 'N') && (s[q + 2] == 'f' || s[q + 2] == 'F')) {
    q += 3;
    if (q + 5 <= end && !io_ncasecmp(s + q, "inity", 5)) q += 5;
    *val = neg ? -INFINITY : INFINITY;
    *np = q;
    return 1;
  }
  if (q + 3 <= end && (s[q] == 'N' || s[q] == 'n') && (s[q + 1] == 'a' || s[q + 1] == 'A') && (s[q + 2] == 'N' || s[q + 2] == 'n')) {
    *val = NAN;
    *np = q + 3;
    return 1;
  }
  if (q + 2 <= end && s[q] == 'N' && s[q + 1] == 'A') {
    *val = NAN;
    *np = q + 2;
    return 1;
  }
  {
    size_t st = q;
    while (q < end && isdigit((unsigned char)s[q])) {
      q++;
      nd++;
    }
    if (q < end && s[q] == '.') {
      q++;
      while (q < end && isdigit((unsigned char)s[q])) {
        q++;
        nd++;
      }
    }
    if (nd == 0) return 0;
    if (q < end && (s[q] == 'e' || s[q] == 'E' || s[q] == 'd' || s[q] == 'D')) {
      size_t r = q + 1;
      int ed = 0;
      if (r < end && (s[r] == '+' || s[r] == '-')) r++;
      while (r < end && isdigit((unsigned char)s[r])) {
        r++;
        ed++;
      }
      if (ed == 0) return 0;
      q = r;
    }
    {
      char tmp[128], *buf = tmp, *e2;
      size_t l = q - st;
      if (l >= sizeof tmp) buf = (char *)oc_malloc(l + 1);
      memcpy(buf, s + st, l);
      buf[l] = 0;
      for (e2 = buf; *e2; e2++)
        if (*e2 == 'd' || *e2 == 'D') *e2 = 'e';
      v = strtod(buf, NULL);
      if (buf != tmp) free(buf);
    }
    *val = neg ? -v : v;
    *np = q;
    return 1;
  }
}

static int io_sc_int(const char *s, size_t p, size_t end, char conv, double *val, size_t *np) {
  size_t q = p;
  int neg = 0, base = 10, nd = 0;
  double v = 0;
  if (q < end && (s[q] == '+' || s[q] == '-')) {
    neg = s[q] == '-';
    q++;
  }
  if (conv == 'x') base = 16;
  else if (conv == 'o') base = 8;
  else if (conv == 'i') {
    if (q + 1 < end && s[q] == '0' && (s[q + 1] == 'x' || s[q + 1] == 'X')) {
      base = 16;
      q += 2;
    } else if (q < end && s[q] == '0') {
      base = 8;
    }
  }
  if (base == 16 && conv == 'x' && q + 1 < end && s[q] == '0' && (s[q + 1] == 'x' || s[q + 1] == 'X')) q += 2;
  while (q < end) {
    int c = (unsigned char)s[q], d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
    else break;
    if (d >= base) break;
    v = v * base + d;
    q++;
    nd++;
  }
  if (nd == 0) return 0;
  *val = neg ? -v : v;
  *np = q;
  return 1;
}

typedef struct {
  double *v;
  size_t n, cap;
} io_dvec;
static void io_dvec_push(io_dvec *d, double x) {
  if (d->n == d->cap) {
    d->cap = d->cap ? d->cap * 2 : 64;
    d->v = (double *)oc_realloc(d->v, d->cap * sizeof(double));
  }
  d->v[d->n++] = x;
}

/* Runs the format over s[0..len). Collected values go to vals; per-conversion results
 * (for the "C" form) to conv_out when non-NULL. */
static void io_scanf_run(const char *s, size_t len, const io_sfmt *f, double maxcount, io_dvec *vals, size_t *pos, int *nconv_done, int *failed,
                         OV **conv_out, int one_pass) {
  size_t p = 0;
  int i, done = 0, fail = 0, eof = 0, convidx = 0;
  double count = 0;
  *nconv_done = 0;
  if (f->nconv == 0) {
    /* literals only */
    for (i = 0; i < f->n; i++) {
      io_sf *e = &f->e[i];
      if (e->type == 1) {
        while (p < len && isspace((unsigned char)s[p])) p++;
      } else if (e->type == 0) {
        if (p >= len || s[p] != e->lit) {
          fail = 1;
          break;
        }
        p++;
      }
    }
    *pos = p;
    *failed = fail;
    return;
  }
  for (;;) {
    size_t before = p;
    int progress = 0;
    for (i = 0; i < f->n; i++) {
      io_sf *e = &f->e[i];
      if (count >= maxcount) {
        done = 1;
        break;
      }
      if (e->type == 1) {
        while (p < len && isspace((unsigned char)s[p])) p++;
      } else if (e->type == 0) {
        if (p >= len) {
          eof = 1;
          break;
        }
        if (s[p] != e->lit) {
          fail = 1;
          break;
        }
        p++;
      } else {
        size_t end = len, np = p;
        double val = 0;
        if (e->conv != 'c' && e->conv != '[') {
          while (p < len && isspace((unsigned char)s[p])) p++;
        }
        if (p >= len) {
          eof = 1;
          break;
        }
        if (e->width && p + (size_t)e->width < end) end = p + (size_t)e->width;
        switch (e->conv) {
          case 'd': case 'i': case 'u': case 'x': case 'o':
            if (!io_sc_int(s, p, end, e->conv, &val, &np)) {
              fail = 1;
            } else {
              p = np;
              if (!e->skip) {
                io_dvec_push(vals, val);
                count++;
                if (conv_out) conv_out[convidx] = oc_scalar(val);
              }
            }
            break;
          case 'f':
            if (!io_sc_float(s, p, end, &val, &np)) {
              fail = 1;
            } else {
              p = np;
              if (!e->skip) {
                io_dvec_push(vals, val);
                count++;
                if (conv_out) conv_out[convidx] = oc_scalar(val);
              }
            }
            break;
          case 'n':
            if (!e->skip) {
              io_dvec_push(vals, (double)p);
              count++;
              if (conv_out) conv_out[convidx] = oc_scalar((double)p);
            }
            break;
          case 's': {
            size_t st = p;
            while (p < end && !isspace((unsigned char)s[p])) p++;
            if (p == st) {
              fail = 1;
              break;
            }
            if (!e->skip) {
              size_t k;
              for (k = st; k < p; k++) io_dvec_push(vals, (double)(unsigned char)s[k]);
              count += (double)(p - st);
              if (conv_out) conv_out[convidx] = oc_strn(s + st, p - st);
            }
            break;
          }
          case 'c': {
            size_t w = e->width ? (size_t)e->width : 1, st = p;
            if (st + w > len) w = len - st;
            p += w;
            if (!e->skip) {
              size_t k;
              for (k = 0; k < w; k++) io_dvec_push(vals, (double)(unsigned char)s[st + k]);
              count += (double)w;
              if (conv_out) conv_out[convidx] = oc_strn(s + st, w);
            }
            break;
          }
          case '[': {
            size_t st = p;
            while (p < end && e->set[(unsigned char)s[p]]) p++;
            if (p == st) {
              fail = 1;
              break;
            }
            if (!e->skip) {
              size_t k;
              for (k = st; k < p; k++) io_dvec_push(vals, (double)(unsigned char)s[k]);
              count += (double)(p - st);
              if (conv_out) conv_out[convidx] = oc_strn(s + st, p - st);
            }
            break;
          }
        }
        if (fail) break;
        if (!e->skip) {
          (*nconv_done)++;
          convidx++;
        }
        progress = 1;
      }
    }
    if (fail || eof || done) break;
    if (one_pass) break;
    if (p >= len) break;
    if (!progress && p == before) break;
    if (count >= maxcount) break;
  }
  *pos = p;
  *failed = fail;
}

static OV *io_scan_result(const io_sfmt *f, const io_dvec *vals, const OV *sizearg, double maxcount, int isinf_size, double rows) {
  OV *r;
  size_t n = vals->n, i;
  (void)maxcount;
  (void)isinf_size;
  if (rows > 0) {
    oc_idx m = (oc_idx)rows, cols = (oc_idx)((n + (size_t)m - 1) / (size_t)m);
    if (n == 0) cols = 0;
    r = oc_alloc(f->allchar ? OC_CHAR : OC_DOUBLE, m, cols);
    for (i = 0; i < n; i++) r->re[i] = vals->v[i];
    return r;
  }
  (void)sizearg;
  if (f->allchar) {
    if (n == 0) return oc_alloc(OC_CHAR, 0, 0);
    r = oc_alloc(OC_CHAR, 1, (oc_idx)n);
  } else {
    if (n == 0) return oc_alloc(OC_DOUBLE, 0, 1);
    r = oc_alloc(OC_DOUBLE, (oc_idx)n, 1);
  }
  for (i = 0; i < n; i++) r->re[i] = vals->v[i];
  return r;
}

/* Common driver: args are (fmt [, size | "C"]). */
static void io_scanf_driver(const char *fn, const char *data, size_t len, OV *fmtv, OV *sizev, int nout, OV **out, size_t *consumed_out) {
  io_sfmt f;
  io_dvec vals = {0, 0, 0};
  double maxcount = INFINITY, rows = -1;
  size_t pos = 0;
  int nconv_done = 0, failed = 0, cmode = 0;
  char *fmt;
  if (fmtv->cls != OC_CHAR) oc_error("%s: format TEMPLATE must be a string", fn);
  fmt = oc_to_cstr(fmtv);
  io_sfmt_parse(fn, fmt, &f);
  free(fmt);
  if (sizev) {
    if (sizev->cls == OC_CHAR) {
      if (oc_str_eq(sizev, "C")) cmode = 1;
      else {
        io_sfmt_free(&f);
        oc_error("%s: invalid SIZE specification", fn);
      }
    } else if (oc_hasdata_cls(sizev->cls) && (oc_numel(sizev) == 1 || oc_numel(sizev) == 2)) {
      if (oc_numel(sizev) == 1) {
        maxcount = sizev->re[0];
      } else {
        rows = sizev->re[0];
        maxcount = isinf(sizev->re[1]) ? INFINITY : sizev->re[0] * sizev->re[1];
      }
      if (maxcount < 0 || (rows == 0 && !isinf(maxcount) && maxcount != 0)) {
        io_sfmt_free(&f);
        oc_error("%s: invalid SIZE specification", fn);
      }
    } else {
      io_sfmt_free(&f);
      oc_error("%s: invalid SIZE specification", fn);
    }
  }
  if (cmode) {
    int k, nc = f.nconv;
    OV **cres = (OV **)oc_calloc((size_t)(nc ? nc : 1), sizeof(OV *));
    io_scanf_run(data, len, &f, INFINITY, &vals, &pos, &nconv_done, &failed, cres, 1);
    for (k = 0; k < nc; k++) {
      if (k < nout) out[k] = cres[k] ? cres[k] : oc_empty();
      else if (cres[k]) oc_unref(cres[k]);
    }
    if (nc < nout) out[nc] = oc_scalar(nconv_done);
    if (nc + 1 < nout) out[nc + 1] = oc_str(failed ? "format failed to match" : "");
    if (nc + 1 < nout && !failed) {
      oc_unref(out[nc + 1]);
      out[nc + 1] = oc_alloc(OC_CHAR, 0, 0);
    }
    free(cres);
  } else {
    if (maxcount == 0) {
      out[0] = oc_alloc(OC_DOUBLE, 0, 0);
    } else {
      io_scanf_run(data, len, &f, maxcount, &vals, &pos, &nconv_done, &failed, NULL, 0);
      out[0] = io_scan_result(&f, &vals, sizev, maxcount, isinf(maxcount), rows);
    }
    if (nout > 1) out[1] = oc_scalar(nconv_done);
    if (nout > 2) {
      char msg[80];
      if (failed) {
        snprintf(msg, sizeof msg, "%s: format failed to match", fn);
        out[2] = oc_str(msg);
      } else {
        out[2] = oc_alloc(OC_CHAR, 0, 0);
      }
    }
    if (nout > 3) out[3] = oc_scalar((double)pos + 1);
  }
  if (consumed_out) *consumed_out = pos;
  free(vals.v);
  io_sfmt_free(&f);
}

OCB(sscanf) {
  char *s;
  OC_BI_PROLOGUE;
  oc_nargchk("sscanf", nin, 2, 3);
  if (in[0]->cls != OC_CHAR && !(oc_isempty(in[0]))) oc_error("sscanf: argument STRING must be a string");
  s = oc_to_cstr(in[0]);
  io_scanf_driver("sscanf", s, strlen(s), in[1], nin >= 3 ? in[2] : NULL, nout, out, NULL);
  free(s);
}

OCB(fscanf) {
  int fid;
  FILE *f;
  long start;
  io_buf b = {0, 0, 0};
  size_t used = 0;
  unsigned char tmp[8192];
  size_t got;
  OC_BI_PROLOGUE;
  oc_nargchk("fscanf", nin, 2, 3);
  fid = io_fid_arg("fscanf", in[0]);
  f = oc_fid_file(fid);
  start = ftell(f);
  while ((got = fread(tmp, 1, sizeof tmp, f)) > 0) io_buf_put(&b, tmp, got);
  io_buf_byte(&b, 0);
  b.n--;
  io_scanf_driver("fscanf", (const char *)b.p, b.n, in[1], nin >= 3 ? in[2] : NULL, nout, out, &used);
  if (start >= 0) {
    fseek(f, start + (long)used, SEEK_SET);
    clearerr(f);
    if (used >= b.n) {
      /* leave the stream at end of file so that feof reports it */
      fseek(f, 0, SEEK_END);
      (void)fgetc(f); /* attempt a read so that feof reports the end */
    }
  }
  io_buf_free(&b);
}
