/*
 * io_text.c - small string / file / environment builtins: startsWith, endsWith, regexptranslate,
 * confirm_recursive_rmdir, putenv, unsetenv, path helpers, base64_encode/decode, dlmwrite, csvwrite.
 * Part of octrt_io.c (included, not compiled on its own).
 */

static int io_confirm_rmdir = 1;

static int io_stricmp(const char *a, const char *b) {
  while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

OCB(confirm_recursive_rmdir) {
  OC_BI_PROLOGUE;
  io_nargchk("confirm_recursive_rmdir", nin, 0, 2);
  if (nin >= 1) {
    if (in[0]->cls != OC_LOGICAL && !(in[0]->cls <= OC_UINT64 && in[0]->cls != OC_CHAR) )
      oc_error("confirm_recursive_rmdir: argument must be a logical value");
    if (oc_numel(in[0]) != 1) oc_error("confirm_recursive_rmdir: argument must be a logical value");
  }
  if (nout > 0 || nin == 0) out[0] = oc_logical(io_confirm_rmdir);
  if (nin >= 1) {
    double v = in[0]->re[0];
    if (in[0]->cls != OC_LOGICAL && v != 0 && v != 1)
      oc_warning("value not equal to 1 or 0 converted to logical 1");
    io_confirm_rmdir = v != 0;
  }
}

/* removes a directory tree for rmdir(dir, "s"); called from rmdir in octrt_sys.c */
static int io_rmtree(const char *path);
int io_rmdir_recursive(const char *path) { return io_rmtree(path); }

/* ---------------------------------------------------------------- startsWith / endsWith */

static int io_sw_one(const char *s, size_t sl, const char *p, size_t pl, int ends, int icase) {
  size_t i;
  if (pl > sl) return 0;
  s += ends ? sl - pl : 0;
  for (i = 0; i < pl; i++) {
    int a = (unsigned char)s[i], b = (unsigned char)p[i];
    if (icase) {
      a = tolower(a);
      b = tolower(b);
    }
    if (a != b) return 0;
  }
  return 1;
}

static void io_startsends(const char *fname, int ends, int nin, OV **in, OV **out) {
  int icase = 0;
  oc_idx i, j, np, ns;
  OV *res;
  char **pats;
  size_t *plen;
  if (nin != 2 && nin != 4) io_usage_error(fname);
  if (nin == 4) {
    OV *o = in[2], *tf = in[3];
    if (!(o->cls == OC_CHAR && oc_str_ieq(o, "IgnoreCase"))) oc_error("%s: third input must be \"IgnoreCase\"", fname);
    if (tf->cls == OC_CHAR || tf->cls == OC_CELL || tf->cls == OC_STRUCT || oc_numel(tf) != 1)
      oc_error("logical: wrong type argument '%s'", tf->cls == OC_CHAR ? "string" : "cell array");
    icase = tf->re[0] != 0;
  }
  if (!(in[0]->cls == OC_CHAR || io_is_cellstr(in[0]))) oc_error("%s: STR must be a string or cell array of strings", fname);
  if (!(in[1]->cls == OC_CHAR || io_is_cellstr(in[1]))) oc_error("%s: PATTERN must be a string or cell array of strings", fname);
  if (in[1]->cls == OC_CHAR) {
    np = 1;
    pats = (char **)oc_malloc(sizeof(char *));
    pats[0] = oc_to_cstr(in[1]);
  } else {
    np = oc_numel(in[1]);
    pats = (char **)oc_malloc(sizeof(char *) * (size_t)(np ? np : 1));
    for (i = 0; i < np; i++) pats[i] = oc_to_cstr(in[1]->cell[i]);
  }
  plen = (size_t *)oc_malloc(sizeof(size_t) * (size_t)(np ? np : 1));
  for (i = 0; i < np; i++) plen[i] = strlen(pats[i]);
  if (in[0]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[0]);
    int r = 0;
    for (j = 0; j < np && !r; j++) r = io_sw_one(s, strlen(s), pats[j], plen[j], ends, icase);
    free(s);
    res = oc_logical(r);
  } else {
    res = oc_alloc(OC_LOGICAL, in[0]->r, in[0]->c);
    oc_copy_dims(res, in[0]);
    ns = oc_numel(in[0]);
    for (i = 0; i < ns; i++) {
      char *s = oc_to_cstr(in[0]->cell[i]);
      int r = 0;
      for (j = 0; j < np && !r; j++) r = io_sw_one(s, strlen(s), pats[j], plen[j], ends, icase);
      free(s);
      res->re[i] = r;
    }
  }
  for (i = 0; i < np; i++) free(pats[i]);
  free(pats);
  free(plen);
  out[0] = res;
}

OCB(startsWith) {
  OC_BI_PROLOGUE;
  io_startsends("startsWith", 0, nin, in, out);
}
OCB(endsWith) {
  OC_BI_PROLOGUE;
  io_startsends("endsWith", 1, nin, in, out);
}

/* ---------------------------------------------------------------- regexptranslate */

static OV *io_rxt_one(int escape, const OV *s) {
  char *src = oc_to_cstr(s);
  size_t n = strlen(src), k = 0, i;
  char *dst = (char *)oc_malloc(n * 2 + 2);
  OV *r;
  for (i = 0; i < n; i++) {
    char c = src[i];
    if (escape) {
      if (strchr("][(){}.*+?^$|\\", c) && c) dst[k++] = '\\';
      dst[k++] = c;
    } else {
      if (c == '.') {
        dst[k++] = '\\';
        dst[k++] = '.';
      } else if (c == '*') {
        dst[k++] = '.';
        dst[k++] = '*';
      } else if (c == '?') dst[k++] = '.';
      else dst[k++] = c;
    }
  }
  dst[k] = 0;
  r = k ? oc_strn(dst, k) : oc_alloc(OC_CHAR, 0, 0);
  free(src);
  free(dst);
  return r;
}

OCB(regexptranslate) {
  char *op;
  int esc;
  OC_BI_PROLOGUE;
  if (nin != 2) io_usage_error("regexptranslate");
  if (in[0]->cls != OC_CHAR) oc_error("regexptranslate: operation OP must be a string");
  op = oc_to_cstr(in[0]);
  if (!oc_str_ieq(in[0], "wildcard") && !oc_str_ieq(in[0], "escape")) {
    free(op);
    oc_error("regexptranslate: invalid operation OP");
  }
  esc = oc_str_ieq(in[0], "escape");
  free(op);
  if (in[1]->cls == OC_CELL) {
    OV *r = oc_cell_new(in[1]->r, in[1]->c);
    oc_idx i;
    oc_copy_dims(r, in[1]);
    for (i = 0; i < oc_numel(in[1]); i++) {
      oc_unref(r->cell[i]);
      r->cell[i] = io_rxt_one(esc, in[1]->cell[i]);
    }
    out[0] = r;
    return;
  }
  if (in[1]->cls != OC_CHAR) {
    oc_warning("implicit conversion from scalar to sq_string");
    out[0] = oc_alloc(OC_CHAR, 0, 0);
    return;
  }
  out[0] = io_rxt_one(esc, in[1]);
}

/* ---------------------------------------------------------------- environment */

OCB(putenv) {
  OC_BI_PROLOGUE;
  if (nout > 0) oc_error("value on right hand side of assignment is undefined");
  oc_bi_setenv(caps, nin, in, 0, out);
}

OCB(unsetenv) {
  char *nm;
  OC_BI_PROLOGUE;
  io_nargchk("unsetenv", nin, 1, 1);
  if (in[0]->cls != OC_CHAR) {
    out[0] = oc_scalar(0);
    return;
  }
  nm = oc_to_cstr(in[0]);
#ifdef _WIN32
  _putenv_s(nm, "");
#else
  unsetenv(nm);
#endif
  free(nm);
  out[0] = oc_scalar(0);
}

/* ---------------------------------------------------------------- path helpers */

static int io_is_abs(const char *s) {
  if (sy_issep(s[0])) return 1;
#ifdef _WIN32
  if (isalpha((unsigned char)s[0]) && s[1] == ':' && sy_issep(s[2])) return 1;
#endif
  return 0;
}

OCB(is_absolute_filename) {
  OC_BI_PROLOGUE;
  io_nargchk("is_absolute_filename", nin, 1, 1);
  if (in[0]->cls == OC_CHAR && in[0]->r <= 1) {
    char *s = oc_to_cstr(in[0]);
    out[0] = oc_logical(io_is_abs(s));
    free(s);
  } else
    out[0] = oc_logical(0);
}

OCB(is_rooted_relative_filename) {
  OC_BI_PROLOGUE;
  io_nargchk("is_rooted_relative_filename", nin, 1, 1);
  if (in[0]->cls == OC_CHAR && in[0]->r <= 1) {
    char *s = oc_to_cstr(in[0]);
    int r = 0;
    if (s[0] == '.' && (!s[1] || sy_issep(s[1]) || (s[1] == '.' && (!s[2] || sy_issep(s[2]))))) r = 1;
    out[0] = oc_logical(r);
    free(s);
  } else
    out[0] = oc_logical(0);
}

OCB(make_absolute_filename) {
  char *s, *a;
  OC_BI_PROLOGUE;
  io_nargchk("make_absolute_filename", nin, 1, 1);
  if (in[0]->cls != OC_CHAR) oc_error("make_absolute_filename: FILE argument must be a filename");
  s = oc_to_cstr(in[0]);
  if (!s[0] || io_is_abs(s)) {
    out[0] = oc_str(s);
    free(s);
    return;
  }
  a = io_abspath(s);
  out[0] = oc_str(a);
  free(a);
  free(s);
}

OCB(canonicalize_file_name) {
  char *s, *a = NULL;
  int ok = 0;
  OC_BI_PROLOGUE;
  io_nargchk("canonicalize_file_name", nin, 1, 1);
  if (in[0]->cls != OC_CHAR) oc_error("canonicalize_file_name: NAME must be a string");
  s = oc_to_cstr(in[0]);
  if (s[0] && io_exists(s)) {
    a = io_abspath(s);
    ok = 1;
  }
  if (ok) {
    out[0] = oc_str(a);
    if (nout > 1) out[1] = oc_scalar(0);
    if (nout > 2) out[2] = oc_str("");
  } else {
    out[0] = oc_alloc(OC_CHAR, 0, 0);
    if (nout > 1) out[1] = oc_scalar(-1);
    if (nout > 2) {
#ifdef _WIN32
      char m[4300];
      snprintf(m, sizeof m, "Unable to open file \"%s\"", s);
      out[2] = oc_str(m);
#else
      out[2] = oc_str(strerror(ENOENT));
#endif
    }
  }
  free(a);
  free(s);
}

/* ---------------------------------------------------------------- base64 */

static const char io_b64tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t io_cls_size(int cls) {
  switch (cls) {
  case OC_SINGLE: return 4;
  case OC_INT8: case OC_UINT8: return 1;
  case OC_INT16: case OC_UINT16: return 2;
  case OC_INT32: case OC_UINT32: return 4;
  default: return 8;
  }
}

static void io_put_native(unsigned char *p, int cls, double v) {
  switch (cls) {
  case OC_DOUBLE: memcpy(p, &v, 8); break;
  case OC_SINGLE: { float f = (float)v; memcpy(p, &f, 4); break; }
  case OC_INT8: *(int8_t *)p = (int8_t)v; break;
  case OC_UINT8: *p = (uint8_t)v; break;
  case OC_INT16: { int16_t x = (int16_t)v; memcpy(p, &x, 2); break; }
  case OC_UINT16: { uint16_t x = (uint16_t)v; memcpy(p, &x, 2); break; }
  case OC_INT32: { int32_t x = (int32_t)v; memcpy(p, &x, 4); break; }
  case OC_UINT32: { uint32_t x = (uint32_t)v; memcpy(p, &x, 4); break; }
  case OC_INT64: { int64_t x = v >= 9223372036854775807.0 ? INT64_MAX : (int64_t)v; memcpy(p, &x, 8); break; }
  default: { uint64_t x = v >= 18446744073709551615.0 ? UINT64_MAX : (uint64_t)v; memcpy(p, &x, 8); break; }
  }
}

OCB(base64_encode) {
  oc_idx n, i;
  size_t esz, nb, k = 0, j;
  unsigned char *bytes;
  char *s;
  OC_BI_PROLOGUE;
  io_nargchk("base64_encode", nin, 1, 1);
  if (in[0]->cls == OC_CHAR || in[0]->cls == OC_LOGICAL || in[0]->cls == OC_CELL || in[0]->cls == OC_STRUCT || in[0]->cls == OC_FUNC)
    oc_error("base64_encode: encoding is supported only for numeric arrays");
  if (in[0]->cplx) oc_error("base64_encode: encoding complex or sparse data is not supported");
  n = oc_numel(in[0]);
  esz = io_cls_size(in[0]->cls);
  nb = (size_t)n * esz;
  bytes = (unsigned char *)oc_malloc(nb + 1);
  for (i = 0; i < n; i++) io_put_native(bytes + (size_t)i * esz, in[0]->cls, in[0]->re[i]);
  s = (char *)oc_malloc((nb + 2) / 3 * 4 + 1);
  for (j = 0; j + 2 < nb; j += 3) {
    unsigned v = ((unsigned)bytes[j] << 16) | ((unsigned)bytes[j + 1] << 8) | bytes[j + 2];
    s[k++] = io_b64tab[v >> 18];
    s[k++] = io_b64tab[(v >> 12) & 63];
    s[k++] = io_b64tab[(v >> 6) & 63];
    s[k++] = io_b64tab[v & 63];
  }
  if (nb - j == 1) {
    unsigned v = (unsigned)bytes[j] << 16;
    s[k++] = io_b64tab[v >> 18];
    s[k++] = io_b64tab[(v >> 12) & 63];
    s[k++] = '=';
    s[k++] = '=';
  } else if (nb - j == 2) {
    unsigned v = ((unsigned)bytes[j] << 16) | ((unsigned)bytes[j + 1] << 8);
    s[k++] = io_b64tab[v >> 18];
    s[k++] = io_b64tab[(v >> 12) & 63];
    s[k++] = io_b64tab[(v >> 6) & 63];
    s[k++] = '=';
  }
  s[k] = 0;
  out[0] = k ? oc_strn(s, k) : oc_alloc(OC_CHAR, 0, 0);
  free(s);
  free(bytes);
}

static int io_b64val(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

/* decodes base64 text; returns malloc'd bytes, *n set, or NULL when invalid */
static unsigned char *io_b64_decode(const char *s, size_t *n) {
  size_t L = strlen(s), i, k = 0;
  unsigned char *b;
  if (L % 4) return NULL;
  b = (unsigned char *)oc_malloc(L / 4 * 3 + 3);
  for (i = 0; i < L; i += 4) {
    int v[4], pad = 0, q;
    for (q = 0; q < 4; q++) {
      if (s[i + q] == '=' && i + 4 == L && q >= 2) {
        v[q] = 0;
        pad++;
      } else if (pad) {
        free(b);
        return NULL;
      } else {
        v[q] = io_b64val((unsigned char)s[i + q]);
        if (v[q] < 0) {
          free(b);
          return NULL;
        }
      }
    }
    b[k++] = (unsigned char)((v[0] << 2) | (v[1] >> 4));
    if (pad < 2) b[k++] = (unsigned char)((v[1] << 4) | (v[2] >> 2));
    if (pad < 1) b[k++] = (unsigned char)((v[2] << 6) | v[3]);
  }
  *n = k;
  return b;
}

OCB(base64_decode) {
  char *s;
  unsigned char *b;
  size_t nb, i;
  OV *r;
  OC_BI_PROLOGUE;
  io_nargchk("base64_decode", nin, 1, 2);
  if (in[0]->cls != OC_CHAR) oc_error("base64_decode: first argument must be a character array");
  s = oc_to_cstr(in[0]);
  if (strlen(s) % 4) {
    free(s);
    oc_error("base64_decode: input was not valid base64");
  }
  b = io_b64_decode(s, &nb);
  free(s);
  if (!b) oc_error("base64_decode: input was not valid base64");
  if (nb % 8) {
    free(b);
    oc_error("base64_decode: incorrect input size");
  }
  r = oc_alloc(OC_DOUBLE, nb ? 1 : 1, (oc_idx)(nb / 8));
  for (i = 0; i < nb / 8; i++) memcpy(&r->re[i], b + i * 8, 8);
  free(b);
  if (nin == 2) {
    oc_idx dims[OC_MAXDIMS], prod = 1;
    int nd = (int)oc_numel(in[1]), d;
    if (nd < 2 || nd > OC_MAXDIMS) {
      oc_unref(r);
      oc_error("base64_decode: DIMS must be a vector of at least 2 elements");
    }
    for (d = 0; d < nd; d++) {
      dims[d] = (oc_idx)in[1]->re[d];
      prod *= dims[d];
    }
    if (prod != oc_numel(r)) {
      char m[200];
      int p = 0;
      oc_idx c = oc_numel(r);
      p += snprintf(m + p, sizeof m - (size_t)p, "reshape: can't reshape 1x%lld array to ", (long long)c);
      for (d = 0; d < nd; d++) p += snprintf(m + p, sizeof m - (size_t)p, "%s%lld", d ? "x" : "", (long long)dims[d]);
      snprintf(m + p, sizeof m - (size_t)p, " array");
      oc_unref(r);
      oc_error("%s", m);
    }
    {
      OV *rr = oc_alloc_nd(OC_DOUBLE, nd, dims);
      memcpy(rr->re, r->re, sizeof(double) * (size_t)oc_numel(r));
      oc_unref(r);
      r = rr;
    }
  }
  out[0] = r;
}

/* ---------------------------------------------------------------- dlmwrite / csvwrite */

static OV *io_str_arg_default(const char *s) { return oc_str(s); }

static void io_dlmwrite_impl(const char *fname, int nin, OV **in, int csv) {
  char *file = NULL, *delim, *nl, *prec;
  int r = 0, c = 0, append = 0, i, fid_given = 0, fid = 0;
  OV *M;
  FILE *f;
  char *tmpl, *p;
  size_t tl, cols;
  OV *fmt, **args;
  char *txt;
  size_t txtlen;
  int is_char, cplx;
  if (nin < 2) io_usage_error(fname);
  (void)io_str_arg_default;
  M = in[1];
  is_char = M->cls == OC_CHAR;
  cplx = M->cplx;
  delim = oc_strdup(csv ? "," : ",");
  nl = oc_strdup("\n");
  prec = oc_strdup(is_char ? "%c" : "%.16g");
  {
    int start = 2;
    int ii = 0; /* count of positional-style index (1-based like the .m) */
    int nv = nin - start;
    i = 0;
    while (i < nv) {
      OV *a = in[start + i];
      char *key = a->cls == OC_CHAR ? oc_to_cstr(a) : NULL;
      i++;
      ii++;
#define IO_NEXT() (i < nv ? in[start + (i++)] : (OV *)NULL)
      if (key && !io_stricmp(key, "delimiter")) {
        OV *v = IO_NEXT();
        if (v) { free(delim); delim = oc_to_cstr(v); }
      } else if (key && !io_stricmp(key, "newline")) {
        OV *v = IO_NEXT();
        if (v) {
          free(nl);
          nl = oc_to_cstr(v);
          if (!io_stricmp(nl, "unix")) { free(nl); nl = oc_strdup("\n"); }
          else if (!io_stricmp(nl, "pc")) { free(nl); nl = oc_strdup("\r\n"); }
          else if (!io_stricmp(nl, "mac")) { free(nl); nl = oc_strdup("\r"); }
        }
      } else if (key && !io_stricmp(key, "roffset")) {
        OV *v = IO_NEXT();
        if (v) r = (int)oc_to_double(v, fname);
      } else if (key && !io_stricmp(key, "coffset")) {
        OV *v = IO_NEXT();
        if (v) c = (int)oc_to_double(v, fname);
      } else if (key && !io_stricmp(key, "precision")) {
        OV *v = IO_NEXT();
        if (v) {
          free(prec);
          if (v->cls == OC_CHAR) prec = oc_to_cstr(v);
          else {
            char b[64];
            snprintf(b, sizeof b, "%%.%gg", oc_to_double(v, fname));
            prec = oc_strdup(b);
          }
        }
      } else if (key && !io_stricmp(key, "-append")) {
        append = 1;
      } else if (key && !io_stricmp(key, "append")) {
        OV *v = IO_NEXT();
        char *vs = v && v->cls == OC_CHAR ? oc_to_cstr(v) : NULL;
        if (vs && !io_stricmp(vs, "on")) append = 1;
        else if (vs && !io_stricmp(vs, "off")) append = 0;
        else {
          free(vs);
          free(key);
          oc_error("dlmwrite: append must be \"on\" or \"off\"");
        }
        free(vs);
      } else {
        if (ii == 1) {
          free(delim);
          delim = key ? oc_strdup(key) : oc_to_cstr(a);
        } else if (ii == 2) r = (int)oc_to_double(a, fname);
        else if (ii == 3) c = (int)oc_to_double(a, fname);
        else io_usage_error(fname);
      }
#undef IO_NEXT
      free(key);
    }
  }
  if (!strcmp(delim, "\\t")) { free(delim); delim = oc_strdup("\t"); }
  if (in[0]->cls == OC_CHAR) {
    file = oc_to_cstr(in[0]);
    f = fopen(file, append ? "a" : "w");
    if (!f) {
      char m[4400];
      snprintf(m, sizeof m, "dlmwrite: %s", strerror(errno));
      free(file);
      oc_error("%s", m);
    }
  } else if (in[0]->cls <= OC_UINT64 && in[0]->cls != OC_CHAR && oc_numel(in[0]) == 1) {
    fid = (int)in[0]->re[0];
    fid_given = 1;
    f = oc_fid_file(fid);
    if (!f) oc_error("dlmwrite: invalid file number");
  } else
    oc_error("dlmwrite: FILE must be a filename string or numeric FID");
  cols = (size_t)(M->c > 0 ? M->c : 0);
  if (M->nd) {
    cols = (size_t)(M->c);
  }
  /* roffset: r rows of delimiters */
  if (r > 0) {
    int k;
    size_t nd = cols + (size_t)c;
    for (k = 0; k < r; k++) {
      size_t q;
      for (q = 0; q + 1 < nd; q++) fputs(delim, f);
      fputs(nl, f);
    }
  }
  /* template */
  {
    size_t per = strlen(prec) * (cplx ? 2 : 1) + strlen(delim) + (cplx ? 1 : 0) + 4;
    tl = (per * (cols ? cols : 1) + strlen(nl) + (size_t)c * strlen(delim) + 16) * 2;
  }
  tmpl = (char *)oc_malloc(tl + 64);
  p = tmpl;
  {
    size_t q;
    int k;
    char cprec[256];
    cprec[0] = 0;
    if (cplx) {
      /* '^%([-\d.])' -> '%+$1' */
      if (prec[0] == '%' && (prec[1] == '-' || prec[1] == '.' || isdigit((unsigned char)prec[1])))
        snprintf(cprec, sizeof cprec, "%%+%s", prec + 1);
      else snprintf(cprec, sizeof cprec, "%s", prec);
    }
    for (k = 0; k < c; k++) p += sprintf(p, "%s", delim);
    for (q = 0; q < (cols ? cols : 1); q++) {
      if (q) p += sprintf(p, "%s", delim);
      if (cplx) p += sprintf(p, "%s%si", prec, cprec);
      else p += sprintf(p, "%s", prec);
    }
    p += sprintf(p, "%s", nl);
  }
  fmt = oc_str_dq(tmpl, strlen(tmpl));
  if (M->r == 0 || M->c == 0) {
    /* empty data: the printf engine stops after the second (empty) conversion */
    txt = (char *)oc_malloc(strlen(tmpl) + 1);
    {
      int k2;
      char *q = txt;
      for (k2 = 0; k2 < c; k2++) q += sprintf(q, "%s", delim);
      if (cols > 1) q += sprintf(q, "%s", delim);
      else q += sprintf(q, "%s", nl);
      *q = 0;
      txtlen = strlen(txt);
    }
  } else {
    OV *Mt = oc_transpose(M, 0);
    if (cplx) {
      oc_idx n = oc_numel(Mt), q;
      OV *b = oc_alloc(OC_DOUBLE, 2 * Mt->r, Mt->c);
      for (q = 0; q < Mt->c; q++) {
        oc_idx w;
        for (w = 0; w < Mt->r; w++) {
          b->re[q * 2 * Mt->r + 2 * w] = Mt->re[q * Mt->r + w];
          b->re[q * 2 * Mt->r + 2 * w + 1] = Mt->im ? Mt->im[q * Mt->r + w] : 0;
        }
      }
      (void)n;
      oc_unref(Mt);
      Mt = b;
    }
    args = (OV **)oc_malloc(sizeof(OV *));
    args[0] = Mt;
    txt = oc_format(fmt, 1, args, &txtlen);
    free(args);
    oc_unref(Mt);
  }
  if (txt) {
    fwrite(txt, 1, txtlen, f);
    free(txt);
  }
  oc_unref(fmt);
  free(tmpl);
  if (!fid_given) fclose(f);
  free(file);
  free(delim);
  free(nl);
  free(prec);
}

OCB(dlmwrite) {
  OC_BI_PROLOGUE;
  io_dlmwrite_impl("dlmwrite", nin, in, 0);
}

OCB(csvwrite) {
  OV **a;
  int i;
  OC_BI_PROLOGUE;
  if (nin < 2) io_usage_error("csvwrite");
  a = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nin + 2));
  a[0] = in[0];
  a[1] = in[1];
  a[2] = oc_str("delimiter");
  a[3] = oc_str(",");
  for (i = 2; i < nin; i++) a[i + 2] = in[i];
  io_dlmwrite_impl("csvwrite", nin + 2, a, 1);
  oc_unref(a[2]);
  oc_unref(a[3]);
  free(a);
}
