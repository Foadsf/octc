/*
 * io_save.c - Octave text format serialisation (save / load), ASCII matrices and
 * the preference functions built on top of it.
 * Part of octrt_io.c (included, not compiled on its own).
 */

/* ---- writer ---- */
static void io_ob_printf(io_buf *o, const char *fmt, ...) {
  char tmp[512];
  va_list ap;
  int n;
  va_start(ap, fmt);
  n = vsnprintf(tmp, sizeof tmp, fmt, ap);
  va_end(ap);
  if (n < (int)sizeof tmp) {
    io_buf_put(o, tmp, (size_t)(n > 0 ? n : 0));
  } else {
    char *big = (char *)oc_malloc((size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    io_buf_put(o, big, (size_t)n);
    free(big);
  }
}

static void io_put_num(io_buf *o, double x) {
  if (isnan(x)) io_buf_put(o, oc_nan_name(x), oc_isna(x) ? 2 : 3);
  else if (isinf(x)) io_buf_put(o, x < 0 ? "-Inf" : "Inf", x < 0 ? 4 : 3);
  else io_ob_printf(o, "%.17g", x);
}
static void io_put_cplx(io_buf *o, double re, double im) {
  io_buf_byte(o, '(');
  io_put_num(o, re);
  io_buf_byte(o, ',');
  io_put_num(o, im);
  io_buf_byte(o, ')');
}

static void io_txt_item(io_buf *o, const char *name, const OV *v);

static void io_txt_dims_line(io_buf *o, const OV *v) {
  oc_idx d[OC_MAXDIMS];
  int nd = oc_get_dims(v, d), k;
  io_ob_printf(o, "# ndims: %d\n", nd);
  for (k = 0; k < nd; k++) io_ob_printf(o, " %lld", (long long)d[k]);
  io_buf_byte(o, '\n');
}

static void io_txt_cell_body(io_buf *o, OV *const *el, const OV *shape) {
  oc_idx r = shape->r, c = shape->c, i, j;
  if (oc_ndims(shape) > 2) {
    oc_idx n = oc_numel(shape);
    io_txt_dims_line(o, shape);
    for (i = 0; i < n; i++) io_txt_item(o, "<cell-element>", el[i]);
    return;
  }
  io_ob_printf(o, "# rows: %lld\n# columns: %lld\n", (long long)r, (long long)c);
  for (j = 0; j < c; j++) {
    for (i = 0; i < r; i++) io_txt_item(o, "<cell-element>", el[i + r * j]);
    io_buf_byte(o, '\n');
  }
}

static const char *io_int_tname(int cls) {
  switch (cls) {
    case OC_INT8: return "int8";
    case OC_UINT8: return "uint8";
    case OC_INT16: return "int16";
    case OC_UINT16: return "uint16";
    case OC_INT32: return "int32";
    case OC_UINT32: return "uint32";
    case OC_INT64: return "int64";
    default: return "uint64";
  }
}

static void io_txt_item(io_buf *o, const char *name, const OV *v) {
  oc_idx n = oc_numel(v), i, j;
  int nd = oc_ndims(v);
  io_ob_printf(o, "# name: %s\n", name);
  switch (v->cls) {
    case OC_DOUBLE:
    case OC_SINGLE: {
      int sg = v->cls == OC_SINGLE;
      if (n == 1 && nd == 2) {
        if (v->im) {
          io_ob_printf(o, "# type: %scomplex scalar\n", sg ? "float " : "");
          io_put_cplx(o, v->re[0], v->im[0]);
        } else {
          io_ob_printf(o, "# type: %s\n", sg ? "float scalar" : "scalar");
          io_put_num(o, v->re[0]);
        }
        io_buf_byte(o, '\n');
      } else {
        io_ob_printf(o, "# type: %s%s\n", sg ? "float " : "", v->im ? "complex matrix" : "matrix");
        if (nd > 2) {
          io_txt_dims_line(o, v);
          for (i = 0; i < n; i++) {
            io_buf_byte(o, ' ');
            if (v->im) io_put_cplx(o, v->re[i], v->im[i]);
            else io_put_num(o, v->re[i]);
            io_buf_byte(o, '\n');
          }
        } else {
          io_ob_printf(o, "# rows: %lld\n# columns: %lld\n", (long long)v->r, (long long)v->c);
          for (i = 0; i < v->r; i++) {
            for (j = 0; j < v->c; j++) {
              io_buf_byte(o, ' ');
              if (v->im) io_put_cplx(o, v->re[i + v->r * j], v->im[i + v->r * j]);
              else io_put_num(o, v->re[i + v->r * j]);
            }
            io_buf_byte(o, '\n');
          }
        }
      }
      break;
    }
    case OC_LOGICAL:
      if (n == 1 && nd == 2) {
        io_ob_printf(o, "# type: bool\n%d\n", v->re[0] != 0);
      } else {
        io_buf_put(o, "# type: bool matrix\n", 20);
        if (nd > 2) {
          io_txt_dims_line(o, v);
          for (i = 0; i < n; i++) io_ob_printf(o, " %d\n", v->re[i] != 0);
        } else {
          io_ob_printf(o, "# rows: %lld\n# columns: %lld\n", (long long)v->r, (long long)v->c);
          for (i = 0; i < v->r; i++) {
            for (j = 0; j < v->c; j++) io_ob_printf(o, " %d", v->re[i + v->r * j] != 0);
            io_buf_byte(o, '\n');
          }
        }
      }
      break;
    case OC_CHAR: {
      const char *tn = v->dq ? "string" : "sq_string";
      io_ob_printf(o, "# type: %s\n", tn);
      if (nd > 2) {
        io_txt_dims_line(o, v);
        for (i = 0; i < n; i++) io_buf_byte(o, (int)v->re[i]);
        io_buf_byte(o, '\n');
      } else {
        io_ob_printf(o, "# elements: %lld\n", (long long)(v->r == 0 || v->c == 0 ? 0 : v->r));
        if (v->r > 0 && v->c > 0) {
          for (i = 0; i < v->r; i++) {
            io_ob_printf(o, "# length: %lld\n", (long long)v->c);
            for (j = 0; j < v->c; j++) io_buf_byte(o, (int)v->re[i + v->r * j]);
            io_buf_byte(o, '\n');
          }
        }
      }
      break;
    }
    case OC_INT8: case OC_UINT8: case OC_INT16: case OC_UINT16: case OC_INT32: case OC_UINT32: case OC_INT64: case OC_UINT64: {
      const char *tn = io_int_tname(v->cls);
      if (n == 1 && nd == 2) {
        io_ob_printf(o, "# type: %s scalar\n%.0f\n", tn, v->re[0]);
      } else {
        oc_idx d[OC_MAXDIMS];
        int k, ndd = oc_get_dims(v, d);
        io_ob_printf(o, "# type: %s matrix\n# ndims: %d\n", tn, ndd);
        for (k = 0; k < ndd; k++) io_ob_printf(o, " %lld", (long long)d[k]);
        io_buf_byte(o, '\n');
        for (i = 0; i < n; i++) io_ob_printf(o, " %.0f\n", v->re[i]);
      }
      break;
    }
    case OC_CELL:
      io_buf_put(o, "# type: cell\n", 13);
      io_txt_cell_body(o, v->cell, v);
      break;
    case OC_STRUCT: {
      int f;
      if (n == 1 && nd == 2) {
        io_buf_put(o, "# type: scalar struct\n", 22);
        io_txt_dims_line(o, v);
        io_ob_printf(o, "# length: %d\n", v->nf);
        for (f = 0; f < v->nf; f++) io_txt_item(o, v->fn[f], v->sv[f]);
      } else {
        io_buf_put(o, "# type: struct\n", 15);
        io_txt_dims_line(o, v);
        io_ob_printf(o, "# length: %d\n", v->nf);
        for (f = 0; f < v->nf; f++) {
          OV *c = oc_cell_new(v->r, v->c);
          oc_idx e;
          for (e = 0; e < n; e++) {
            oc_unref(c->cell[e]);
            c->cell[e] = oc_ref(v->sv[(oc_idx)f * n + e]);
          }
          oc_copy_dims(c, v);
          io_ob_printf(o, "# name: %s\n# type: cell\n", v->fn[f]);
          io_txt_cell_body(o, c->cell, c);
          io_buf_put(o, "\n\n", 2);
          oc_unref(c);
        }
      }
      break;
    }
    default:
      oc_error("save: wrong type argument '%s'", v->cls == OC_FUNC ? "function handle" : "value");
  }
  io_buf_put(o, "\n\n", 2);
}

/* ---- reader ---- */
typedef struct {
  const char *s;
  size_t n, p;
  const char *err;
  int depth;
} io_tr;

static void io_tr_skipws(io_tr *t) {
  while (t->p < t->n && isspace((unsigned char)t->s[t->p])) t->p++;
}
static int io_tr_line(io_tr *t, char *buf, size_t cap) {
  size_t k = 0;
  if (t->p >= t->n) return 0;
  while (t->p < t->n && t->s[t->p] != '\n') {
    if (k + 1 < cap && t->s[t->p] != '\r') buf[k++] = t->s[t->p];
    t->p++;
  }
  if (t->p < t->n) t->p++;
  buf[k] = 0;
  return 1;
}
/* read a "# key: value" header line; skips blank lines and plain comments. */
static int io_tr_header(io_tr *t, const char *key, char *val, size_t cap) {
  char line[4096];
  size_t save;
  for (;;) {
    size_t kl = strlen(key);
    save = t->p;
    if (!io_tr_line(t, line, sizeof line)) return 0;
    {
      char *q = line;
      while (*q == ' ' || *q == '\t') q++;
      if (!*q) continue;
      if (*q == '#' || *q == '%') {
        q++;
        while (*q == ' ') q++;
        if (!strncmp(q, key, kl) && q[kl] == ':') {
          q += kl + 1;
          while (*q == ' ') q++;
          snprintf(val, cap, "%s", q);
          return 1;
        }
        if (!strcmp(key, "name") || !strcmp(key, "type")) continue; /* skip other comments between items */
      }
      t->p = save;
      return 0;
    }
  }
}
/* A count from a header. Everything counted takes at least one byte of what is left of the file. */
static int io_tr_count(const io_tr *t, const char *val, oc_idx *n) {
  long long v = strtoll(val, NULL, 10);
  if (v < 0 || (unsigned long long)v > t->n - t->p) return 0;
  *n = (oc_idx)v;
  return 1;
}
static int io_tr_fits(const io_tr *t, const oc_idx *dims, int nd) {
  oc_idx n = 1;
  int k;
  for (k = 0; k < nd; k++)
    if (dims[k] == 0) return 1;
  for (k = 0; k < nd; k++) {
    if (dims[k] < 0 || (uint64_t)dims[k] > (t->n - t->p) / (uint64_t)n) return 0;
    n *= dims[k];
  }
  return 1;
}
/* "# rows: " and "# columns: " */
static int io_tr_rc(io_tr *t, oc_idx *dims) {
  char val[256];
  if (!io_tr_header(t, "rows", val, sizeof val)) return 0;
  dims[0] = (oc_idx)strtoll(val, NULL, 10);
  if (!io_tr_header(t, "columns", val, sizeof val)) return 0;
  dims[1] = (oc_idx)strtoll(val, NULL, 10);
  return dims[0] >= 0 && dims[1] >= 0;
}
static int io_tr_num(io_tr *t, double *d) {
  size_t p;
  char tmp[64];
  size_t k = 0;
  io_tr_skipws(t);
  if (t->p >= t->n) return 0;
  p = t->p;
  while (p < t->n && !isspace((unsigned char)t->s[p]) && t->s[p] != ')' && t->s[p] != ',' && k < sizeof tmp - 1) tmp[k++] = t->s[p++];
  tmp[k] = 0;
  if (!k) return 0;
  if (!strcmp(tmp, "NaN") || !strcmp(tmp, "nan")) *d = NAN;
  else if (!strcmp(tmp, "NA")) *d = oc_na();
  else if (!strcmp(tmp, "Inf") || !strcmp(tmp, "inf")) *d = INFINITY;
  else if (!strcmp(tmp, "-Inf") || !strcmp(tmp, "-inf")) *d = -INFINITY;
  else {
    char *e;
    *d = strtod(tmp, &e);
    if (e == tmp) return 0;
  }
  t->p = p;
  return 1;
}
static int io_tr_cnum(io_tr *t, double *re, double *im) {
  io_tr_skipws(t);
  if (t->p >= t->n || t->s[t->p] != '(') return 0;
  t->p++;
  if (!io_tr_num(t, re)) return 0;
  if (t->p < t->n && t->s[t->p] == ',') t->p++;
  if (!io_tr_num(t, im)) return 0;
  if (t->p < t->n && t->s[t->p] == ')') t->p++;
  return 1;
}

static OV *io_tr_item(io_tr *t, char *name, size_t ncap);

static int io_tr_dims(io_tr *t, oc_idx *dims, int *nd) {
  char val[256];
  int k;
  if (!io_tr_header(t, "ndims", val, sizeof val)) return 0;
  *nd = atoi(val);
  if (*nd < 2 || *nd > OC_MAXDIMS) return 0;
  for (k = 0; k < *nd; k++) {
    double d;
    if (!io_tr_num(t, &d) || !(d >= 0 && d < 9e18)) return 0;
    dims[k] = (oc_idx)d;
  }
  return 1;
}

static OV *io_tr_numeric(io_tr *t, const char *type) {
  /* type: [float ][complex ](scalar|matrix) , bool, bool matrix, intN scalar|matrix */
  int is_float = !strncmp(type, "float", 5), is_cplx = strstr(type, "complex") != NULL, is_bool = !strncmp(type, "bool", 4);
  oc_class cls = OC_DOUBLE;
  int is_matrix = strstr(type, "matrix") != NULL;
  int is_int = 0;
  static const struct {
    const char *n;
    oc_class c;
  } it[] = {{"int8", OC_INT8},   {"uint8", OC_UINT8},   {"int16", OC_INT16}, {"uint16", OC_UINT16},
            {"int32", OC_INT32}, {"uint32", OC_UINT32}, {"int64", OC_INT64}, {"uint64", OC_UINT64}};
  int k;
  for (k = 0; k < 8; k++) {
    size_t l = strlen(it[k].n);
    if (!strncmp(type, it[k].n, l) && type[l] == ' ') {
      cls = it[k].c;
      is_int = 1;
    }
  }
  if (is_float) cls = OC_SINGLE;
  if (is_bool) cls = OC_LOGICAL;
  if (!is_matrix) {
    OV *r;
    if (is_cplx) {
      double a, b;
      if (!io_tr_cnum(t, &a, &b)) return NULL;
      r = oc_alloc_cplx(cls, 1, 1);
      r->re[0] = a;
      r->im[0] = b;
      return r;
    } else {
      double a;
      if (!io_tr_num(t, &a)) return NULL;
      r = oc_alloc(cls, 1, 1);
      r->re[0] = a;
      return r;
    }
  } else {
    char val[256];
    oc_idx dims[OC_MAXDIMS];
    int nd = 2;
    oc_idx n, i;
    OV *r;
    size_t save = t->p;
    int have_nd = 0;
    if (io_tr_dims(t, dims, &nd)) have_nd = 1;
    else t->p = save;
    if (!have_nd) {
      if (!io_tr_rc(t, dims)) return NULL;
      nd = 2;
    }
    if (!io_tr_fits(t, dims, nd)) return NULL;
    r = is_cplx ? oc_alloc_nd(cls, nd, dims) : oc_alloc_nd(cls, nd, dims);
    if (is_cplx) oc_make_complex(r);
    n = oc_numel(r);
    if (have_nd || is_int || nd > 2) {
      for (i = 0; i < n; i++) {
        if (is_cplx) {
          if (!io_tr_cnum(t, &r->re[i], &r->im[i])) {
            oc_unref(r);
            return NULL;
          }
        } else if (!io_tr_num(t, &r->re[i])) {
          oc_unref(r);
          return NULL;
        }
      }
    } else {
      oc_idx rr = n ? dims[0] : 0, cc = dims[1], ii, jj;
      for (ii = 0; ii < rr; ii++)
        for (jj = 0; jj < cc; jj++) {
          if (is_cplx) {
            if (!io_tr_cnum(t, &r->re[ii + rr * jj], &r->im[ii + rr * jj])) {
              oc_unref(r);
              return NULL;
            }
          } else if (!io_tr_num(t, &r->re[ii + rr * jj])) {
            oc_unref(r);
            return NULL;
          }
        }
    }
    if (is_cplx) oc_narrow(r);
    return r;
  }
}

static OV *io_tr_cell(io_tr *t) {
  char nm[256];
  oc_idx dims[OC_MAXDIMS];
  int nd = 2;
  size_t save = t->p;
  OV *c;
  oc_idx i, n;
  if (!io_tr_dims(t, dims, &nd)) {
    t->p = save;
    if (!io_tr_rc(t, dims)) return NULL;
    nd = 2;
  }
  if (!io_tr_fits(t, dims, nd)) return NULL;
  c = oc_alloc_nd(OC_CELL, nd, dims);
  n = oc_numel(c);
  for (i = 0; i < n; i++) {
    OV *e = io_tr_item(t, nm, sizeof nm);
    if (!e) {
      oc_unref(c);
      return NULL;
    }
    oc_unref(c->cell[i]);
    c->cell[i] = e;
  }
  return c;
}

static OV *io_tr_item1(io_tr *t, char *name, size_t ncap);
static OV *io_tr_item(io_tr *t, char *name, size_t ncap) {
  OV *v;
  if (t->depth >= 200) return NULL; /* cells in cells in cells ... */
  t->depth++;
  v = io_tr_item1(t, name, ncap);
  t->depth--;
  return v;
}
static OV *io_tr_item1(io_tr *t, char *name, size_t ncap) {
  char type[256], val[256];
  OV *r = NULL;
  if (!io_tr_header(t, "name", name, ncap)) return NULL;
  if (!io_tr_header(t, "type", type, sizeof type)) return NULL;
  if (!strncmp(type, "global ", 7)) memmove(type, type + 7, strlen(type + 7) + 1);
  if (!strcmp(type, "string") || !strcmp(type, "sq_string")) {
    int dq = !strcmp(type, "string");
    size_t save = t->p;
    oc_idx dims[OC_MAXDIMS];
    int nd;
    if (io_tr_dims(t, dims, &nd)) {
      oc_idx n, i;
      if (!io_tr_fits(t, dims, nd)) return NULL;
      r = oc_alloc_nd(OC_CHAR, nd, dims);
      n = oc_numel(r);
      if (t->p < t->n && t->s[t->p] == '\n') t->p++;
      for (i = 0; i < n && t->p < t->n; i++) r->re[i] = (unsigned char)t->s[t->p++];
    } else {
      oc_idx ne, k, maxlen = 0;
      size_t save2;
      char **rows;
      oc_idx *lens;
      t->p = save;
      if (!io_tr_header(t, "elements", val, sizeof val)) return NULL;
      if (!io_tr_count(t, val, &ne)) return NULL;
      if (ne == 0) {
        r = oc_alloc(OC_CHAR, 0, 0);
      } else {
        rows = (char **)oc_calloc((size_t)ne, sizeof(char *));
        lens = (oc_idx *)oc_calloc((size_t)ne, sizeof(oc_idx));
        for (k = 0; k < ne; k++) {
          oc_idx len;
          if (!io_tr_header(t, "length", val, sizeof val) || !io_tr_count(t, val, &len)) {
            oc_idx z;
            for (z = 0; z < k; z++) free(rows[z]);
            free(rows);
            free(lens);
            return NULL;
          }
          rows[k] = (char *)oc_malloc((size_t)len + 1);
          memcpy(rows[k], t->s + t->p, (size_t)len);
          t->p += (size_t)len;
          if (t->p < t->n && t->s[t->p] == '\n') t->p++;
          lens[k] = len;
          if (len > maxlen) maxlen = len;
        }
        save2 = 0;
        (void)save2;
        r = oc_alloc(OC_CHAR, ne, maxlen);
        for (k = 0; k < ne; k++) {
          oc_idx j;
          for (j = 0; j < lens[k]; j++) r->re[k + ne * j] = (unsigned char)rows[k][j];
          for (; j < maxlen; j++) r->re[k + ne * j] = ' ';
          free(rows[k]);
        }
        free(rows);
        free(lens);
      }
    }
    if (r) r->dq = (uint8_t)dq;
  } else if (!strcmp(type, "cell")) {
    r = io_tr_cell(t);
  } else if (!strcmp(type, "scalar struct") || !strcmp(type, "struct")) {
    oc_idx dims[OC_MAXDIMS];
    int nd, nf, f;
    oc_idx n, e;
    OV *s;
    if (!io_tr_dims(t, dims, &nd) || !io_tr_fits(t, dims, nd)) return NULL;
    if (!strcmp(type, "scalar struct"))
      for (f = 0; f < nd; f++)
        if (dims[f] != 1) return NULL;
    if (!io_tr_header(t, "length", val, sizeof val)) return NULL;
    nf = atoi(val);
    s = oc_struct_new(dims[0], 1);
    {
      oc_idx c = 1;
      int k;
      for (k = 1; k < nd; k++) c *= dims[k];
      s->c = c;
      if (nd > 2) oc_set_dims(s, nd, dims);
    }
    n = oc_numel(s);
    for (f = 0; f < nf; f++) {
      char fname[256];
      OV *fv = io_tr_item(t, fname, sizeof fname);
      if (!fv) {
        oc_unref(s);
        return NULL;
      }
      oc_struct_addfield(s, fname);
      if (!strcmp(type, "scalar struct")) {
        oc_struct_set(s, 0, fname, fv);
      } else {
        if (fv->cls != OC_CELL || oc_numel(fv) != n) {
          oc_unref(fv);
          oc_unref(s);
          return NULL;
        }
        for (e = 0; e < n; e++) oc_struct_set(s, e, fname, oc_ref(fv->cell[e]));
        oc_unref(fv);
      }
    }
    r = s;
  } else if (!strcmp(type, "range") || !strcmp(type, "double_range")) {
    double base, limit, inc;
    size_t save = t->p;
    char line[256];
    oc_idx n, i;
    if (io_tr_line(t, line, sizeof line) && line[0] == '#') {
      /* header comment "# base, limit, increment" */
    } else {
      t->p = save;
    }
    if (!io_tr_num(t, &base) || !io_tr_num(t, &limit) || !io_tr_num(t, &inc)) return NULL;
    n = oc_range_count(base, inc, limit);
    r = oc_alloc(OC_DOUBLE, 1, n);
    for (i = 0; i < n; i++) r->re[i] = base + inc * (double)i;
  } else if (!strcmp(type, "null_matrix") || !strcmp(type, "null_string") || !strcmp(type, "null_sq_string")) {
    r = !strcmp(type, "null_matrix") ? oc_alloc(OC_DOUBLE, 0, 0) : oc_alloc(OC_CHAR, 0, 0);
  } else {
    r = io_tr_numeric(t, type);
  }
  return r;
}

/* ---- file level helpers shared by the formats ---- */
typedef struct {
  char **names;
  OV **vals;
  int n, cap;
} io_vars;

static void io_vars_add(io_vars *l, const char *name, OV *v) { /* consumes v */
  int i;
  for (i = 0; i < l->n; i++)
    if (!strcmp(l->names[i], name)) {
      oc_unref(l->vals[i]);
      l->vals[i] = v;
      return;
    }
  if (l->n == l->cap) {
    l->cap = l->cap ? l->cap * 2 : 8;
    l->names = (char **)oc_realloc(l->names, sizeof(char *) * (size_t)l->cap);
    l->vals = (OV **)oc_realloc(l->vals, sizeof(OV *) * (size_t)l->cap);
  }
  l->names[l->n] = oc_strdup(name);
  l->vals[l->n++] = v;
}
static void io_vars_free(io_vars *l) {
  int i;
  for (i = 0; i < l->n; i++) {
    free(l->names[i]);
    oc_unref(l->vals[i]);
  }
  free(l->names);
  free(l->vals);
  l->names = NULL;
  l->vals = NULL;
  l->n = l->cap = 0;
}

static int io_is_text_data(const unsigned char *d, size_t n) {
  size_t i;
  for (i = 0; i < n && i < 4096; i++)
    if (d[i] == 0) return 0;
  return 1;
}

static void io_text_load_all(const char *buf, size_t n, io_vars *out) {
  io_tr t;
  t.s = buf;
  t.n = n;
  t.p = 0;
  t.err = NULL;
  t.depth = 0;
  for (;;) {
    char name[256];
    OV *v;
    size_t save = t.p;
    v = io_tr_item(&t, name, sizeof name);
    if (!v) {
      /* distinguish end of data from corruption */
      io_tr_skipws(&t);
      if (t.p < t.n && save != t.p) {
        /* trailing garbage after the last item */
        char line[4096];
        size_t sv = t.p;
        while (io_tr_line(&t, line, sizeof line)) {
          char *q = line;
          while (*q == ' ') q++;
          if (*q && *q != '#') {
            (void)sv;
            oc_error("load: failed to load data from file");
          }
        }
      }
      break;
    }
    io_vars_add(out, name, v);
  }
}

/* plain numeric text (load -ascii / unrecognised files) */
static OV *io_ascii_matrix(const char *buf, size_t n, int *ok) {
  size_t p = 0;
  oc_idx rows = 0, cols = 0;
  double *vals = NULL;
  size_t nv = 0, cap = 0;
  OV *r;
  oc_idx i, j;
  *ok = 1;
  while (p < n) {
    size_t ls = p, le;
    oc_idx cnt = 0;
    char *line;
    char *q, *e;
    while (p < n && buf[p] != '\n') p++;
    le = p;
    if (p < n) p++;
    line = (char *)oc_malloc(le - ls + 1);
    memcpy(line, buf + ls, le - ls);
    line[le - ls] = 0;
    /* strip comments */
    for (q = line; *q; q++)
      if (*q == '#' || *q == '%') {
        *q = 0;
        break;
      }
    q = line;
    for (;;) {
      double d;
      while (*q == ' ' || *q == '\t' || *q == ',' || *q == ';' || *q == '\r') q++;
      if (!*q) break;
      if (!strncmp(q, "NaN", 3) || !strncmp(q, "nan", 3)) {
        d = NAN;
        e = q + 3;
      } else if (!strncmp(q, "Inf", 3) || !strncmp(q, "inf", 3)) {
        d = INFINITY;
        e = q + 3;
      } else if (!strncmp(q, "-Inf", 4) || !strncmp(q, "-inf", 4)) {
        d = -INFINITY;
        e = q + 4;
      } else {
        d = strtod(q, &e);
        if (e == q) {
          *ok = 0;
          free(line);
          free(vals);
          return NULL;
        }
      }
      q = e;
      if (nv == cap) {
        cap = cap ? cap * 2 : 256;
        vals = (double *)oc_realloc(vals, cap * sizeof(double));
      }
      vals[nv++] = d;
      cnt++;
    }
    free(line);
    if (cnt == 0) continue;
    if (rows == 0) cols = cnt;
    else if (cnt != cols) {
      *ok = 0;
      free(vals);
      return NULL;
    }
    rows++;
  }
  r = oc_alloc(OC_DOUBLE, rows, cols);
  for (i = 0; i < rows; i++)
    for (j = 0; j < cols; j++) r->re[i + rows * j] = vals[(size_t)i * (size_t)cols + (size_t)j];
  free(vals);
  return r;
}

static void io_varname_from_file(const char *fname, char *out, size_t cap) {
  const char *b = io_basename(fname);
  size_t k = 0;
  const char *dot = strrchr(b, '.');
  size_t l = dot && dot != b ? (size_t)(dot - b) : strlen(b);
  size_t i;
  for (i = 0; i < l && k + 1 < cap; i++) {
    char c = b[i];
    out[k++] = (isalnum((unsigned char)c) || c == '_') ? c : '_';
  }
  out[k] = 0;
  if (!k || isdigit((unsigned char)out[0])) {
    memmove(out + 1, out, k + 1);
    out[0] = 'X';
  }
}

static int io_name_match(const char *pat, const char *name) { return io_wmatch(pat, name); }

/* ---- MAT file hooks (io_mat.c) ---- */
static int io_mat_is(const unsigned char *d, size_t n);
static void io_mat_load_all(const unsigned char *d, size_t n, io_vars *out);
static void io_mat_save(io_buf *o, const io_vars *vars, int compress);

static int io_bin_is(const unsigned char *d, size_t n);
static void io_bin_load_all(const unsigned char *d, size_t n, io_vars *out);
static void io_bin_save(io_buf *o, const io_vars *vars);

enum { IO_FMT_TEXT = 0, IO_FMT_MAT7, IO_FMT_MAT6, IO_FMT_ASCII, IO_FMT_BIN };

/* load(file [, patterns...]) core: returns all variables matching */
static void io_load_file(const char *fn, const char *file, int force_ascii, int force_mat, io_slist *pats, io_vars *out, int *ascii_matrix) {
  io_buf data = {0, 0, 0};
  char *path = oc_strdup(file);
  io_vars all = {0, 0, 0, 0};
  int i;
  *ascii_matrix = 0;
  if (!io_exists(path)) {
    /* Octave also tries appending .mat */
    char *p2 = (char *)oc_malloc(strlen(file) + 5);
    sprintf(p2, "%s.mat", file);
    if (io_exists(p2)) {
      free(path);
      path = p2;
    } else {
      free(p2);
    }
  }
  if (io_read_file(path, &data) != 0) {
    char msg[2200];
    snprintf(msg, sizeof msg, "%s: unable to find file %s", fn, file);
    free(path);
    oc_error("%s", msg);
  }
  if (!force_ascii && io_bin_is(data.p, data.n)) {
    io_bin_load_all(data.p, data.n, &all);
  } else if (!force_ascii && (force_mat || io_mat_is(data.p, data.n))) {
    if (!io_mat_is(data.p, data.n)) {
      free(path);
      io_buf_free(&data);
      oc_error("%s: unable to determine file format of '%s'", fn, file);
    }
    io_mat_load_all(data.p, data.n, &all);
  } else if (!force_ascii && io_is_text_data(data.p, data.n) && data.n >= 1 &&
             (strstr((const char *)data.p, "# name:") != NULL || !strncmp((const char *)data.p, "# Created by Octave", 19))) {
    io_buf_byte(&data, 0);
    data.n--;
    io_text_load_all((const char *)data.p, data.n, &all);
  } else if (io_is_text_data(data.p, data.n)) {
    int ok;
    OV *m;
    char nm[256];
    io_buf_byte(&data, 0);
    data.n--;
    m = io_ascii_matrix((const char *)data.p, data.n, &ok);
    if (!ok || !m) {
      char msg[2200];
      snprintf(msg, sizeof msg, "%s: unable to determine file format of '%s'", fn, file);
      free(path);
      io_buf_free(&data);
      oc_error("%s", msg);
    }
    io_varname_from_file(file, nm, sizeof nm);
    io_vars_add(&all, nm, m);
    *ascii_matrix = 1;
  } else {
    char msg[2200];
    snprintf(msg, sizeof msg, "%s: unable to determine file format of '%s'", fn, file);
    free(path);
    io_buf_free(&data);
    oc_error("%s", msg);
  }
  for (i = 0; i < all.n; i++) {
    int keep = pats->n == 0, k;
    for (k = 0; k < pats->n && !keep; k++)
      if (io_name_match(pats->v[k], all.names[i])) keep = 1;
    if (keep) {
      io_vars_add(out, all.names[i], oc_ref(all.vals[i]));
    }
  }
  io_vars_free(&all);
  free(path);
  io_buf_free(&data);
}

OCB(load) {
  io_slist pats = {0, 0, 0};
  char *file = NULL;
  int ascii = 0, mat = 0, i;
  io_vars vars = {0, 0, 0, 0};
  int am = 0;
  OC_BI_PROLOGUE;
  if (nin < 1) io_usage_error("load");
  for (i = 0; i < nin; i++) {
    char *s;
    if (in[i]->cls != OC_CHAR) {
      free(file);
      io_sl_free(&pats);
      oc_error("load: all arguments must be strings");
    }
    s = oc_to_cstr(in[i]);
    if (s[0] == '-' && s[1]) {
      if (!strcmp(s, "-ascii")) ascii = 1;
      else if (!strcmp(s, "-mat") || !strcmp(s, "-mat4-binary") || !strcmp(s, "-mat-binary") || !strcmp(s, "-v6") || !strcmp(s, "-v7") ||
               !strcmp(s, "-6") || !strcmp(s, "-7") || !strcmp(s, "-4") || !strcmp(s, "-v4") || !strcmp(s, "-mat7-binary") ||
               !strcmp(s, "-V6") || !strcmp(s, "-V7")) mat = 1;
      else if (!strcmp(s, "-text") || !strcmp(s, "-force") || !strcmp(s, "-import") || !strcmp(s, "-binary")) {}
      else {
        char msg[300];
        snprintf(msg, sizeof msg, "load: unrecognized option '%s'", s);
        free(s);
        free(file);
        io_sl_free(&pats);
        oc_error("%s", msg);
      }
      free(s);
    } else if (!file) {
      file = s;
    } else {
      io_sl_push(&pats, s);
      free(s);
    }
  }
  if (!file) {
    io_sl_free(&pats);
    io_usage_error("load");
  }
  io_load_file("load", file, ascii, mat, &pats, &vars, &am);
  if (nout >= 1 || 1) {
    if (am && vars.n == 1 && (nout >= 1)) {
      out[0] = oc_ref(vars.vals[0]);
    } else {
      OV *s = oc_struct_new(1, 1);
      for (i = 0; i < vars.n; i++) {
        oc_struct_addfield(s, vars.names[i]);
        oc_struct_set(s, 0, vars.names[i], oc_ref(vars.vals[i]));
      }
      out[0] = s;
    }
  }
  io_vars_free(&vars);
  io_sl_free(&pats);
  free(file);
}

/* field of a loaded struct (used by the compiler hook for `load file`): new ref or NULL */
OV *oc_load_field(const OV *s, const char *name) {
  int f;
  if (!s || s->cls != OC_STRUCT) return NULL;
  f = oc_struct_findfield(s, name);
  if (f < 0 || oc_numel(s) < 1) return NULL;
  return oc_ref(s->sv[f]);
}

/* save: names/values are the variables visible to the caller. Args: strings (options, file, patterns). */
static void io_save_do(int nargs, OV **args, int nvars, char *const *vnames, OV *const *vvals, const char *fn) {
  char *file = NULL;
  io_slist pats = {0, 0, 0};
  int fmt = IO_FMT_TEXT, append = 0, structmode = 0, i, k;
  io_vars sel = {0, 0, 0, 0};
  io_buf o = {0, 0, 0};
  for (i = 0; i < nargs; i++) {
    char *s;
    if (args[i]->cls != OC_CHAR) {
      free(file);
      io_sl_free(&pats);
      oc_error("%s: all arguments must be strings", fn);
    }
    s = oc_to_cstr(args[i]);
    if (s[0] == '-' && s[1]) {
      if (!strcmp(s, "-text") || !strcmp(s, "-t")) fmt = IO_FMT_TEXT;
      else if (!strcmp(s, "-ascii")) fmt = IO_FMT_ASCII;
      else if (!strcmp(s, "-binary") || !strcmp(s, "-b") || !strcmp(s, "-float-binary") || !strcmp(s, "-f")) fmt = IO_FMT_BIN;
      else if (!strcmp(s, "-append")) append = 1;
      else if (!strcmp(s, "-struct")) structmode = 1;
      else if (!strcmp(s, "-mat") || !strcmp(s, "-m") || !strcmp(s, "-v7") || !strcmp(s, "-7") || !strcmp(s, "-V7") || !strcmp(s, "-mat7-binary") ||
               !strcmp(s, "-mat-binary")) fmt = IO_FMT_MAT7;
      else if (!strcmp(s, "-v6") || !strcmp(s, "-6") || !strcmp(s, "-V6")) fmt = IO_FMT_MAT6;
      else if (!strcmp(s, "-zip") || !strcmp(s, "-z") || !strcmp(s, "-force") || !strcmp(s, "-double") || !strcmp(s, "-tabs")) {}
      else {
        char msg[300];
        snprintf(msg, sizeof msg, "%s: unrecognized option '%s'", fn, s);
        free(s);
        free(file);
        io_sl_free(&pats);
        oc_error("%s", msg);
      }
      free(s);
    } else if (!file) {
      file = s;
    } else {
      io_sl_push(&pats, s);
      free(s);
    }
  }
  if (!file) {
    io_sl_free(&pats);
    io_usage_error("save");
  }
  if (structmode) {
    /* save -struct file S [fields...]: fields of the struct S become variables */
    OV *sv = NULL;
    if (pats.n < 1) {
      free(file);
      io_sl_free(&pats);
      oc_error("save: missing struct name");
    }
    for (k = 0; k < nvars; k++)
      if (!strcmp(vnames[k], pats.v[0])) sv = vvals[k];
    if (!sv || sv->cls != OC_STRUCT || oc_numel(sv) != 1) {
      char msg[300];
      snprintf(msg, sizeof msg, "save: '%s' is not a scalar structure", pats.v[0]);
      free(file);
      io_sl_free(&pats);
      oc_error("%s", msg);
    }
    for (k = 0; k < sv->nf; k++) {
      int want = pats.n == 1, q;
      for (q = 1; q < pats.n && !want; q++)
        if (io_name_match(pats.v[q], sv->fn[k])) want = 1;
      if (want) io_vars_add(&sel, sv->fn[k], oc_ref(sv->sv[k]));
    }
  } else {
    if (pats.n == 0) {
      for (k = 0; k < nvars; k++) io_vars_add(&sel, vnames[k], oc_ref(vvals[k]));
    } else {
      /* Octave saves in the order of the patterns; each glob is expanded alphabetically */
      int q;
      for (q = 0; q < pats.n; q++)
        for (k = 0; k < nvars; k++) {
          int dup = 0, z;
          if (!io_name_match(pats.v[q], vnames[k])) continue;
          for (z = 0; z < sel.n; z++)
            if (!strcmp(sel.names[z], vnames[k])) dup = 1;
          if (!dup) io_vars_add(&sel, vnames[k], oc_ref(vvals[k]));
        }
    }
    for (k = 0; k < pats.n; k++) {
      int found = 0, q;
      if (io_has_wild(pats.v[k])) continue;
      for (q = 0; q < sel.n; q++)
        if (!strcmp(sel.names[q], pats.v[k])) found = 1;
      if (!found) {
        char msg[300];
        snprintf(msg, sizeof msg, "save: no such variable '%s'", pats.v[k]);
        free(file);
        io_sl_free(&pats);
        io_vars_free(&sel);
        oc_error("%s", msg);
      }
    }
  }
  if (fmt == IO_FMT_TEXT) {
    time_t now = time(NULL);
    char ts[64];
    struct tm *tmv = gmtime(&now);
    if (tmv) strftime(ts, sizeof ts, "%a %b %d %H:%M:%S %Y UTC", tmv);
    else ts[0] = 0;
    if (!append || !io_exists(file)) io_ob_printf(&o, "# Created by Octave 11.3.0, %s\n", ts);
    for (i = 0; i < sel.n; i++) io_txt_item(&o, sel.names[i], sel.vals[i]);
  } else if (fmt == IO_FMT_ASCII) {
    for (i = 0; i < sel.n; i++) {
      const OV *v = sel.vals[i];
      oc_idx r, c;
      if (!oc_hasdata_cls(v->cls)) oc_error("save: wrong type argument for -ascii");
      for (r = 0; r < v->r; r++) {
        for (c = 0; c < v->c; c++) io_ob_printf(&o, " %.8e", v->re[r + v->r * c]);
        io_buf_byte(&o, '\n');
      }
    }
  } else if (fmt == IO_FMT_BIN) {
    io_bin_save(&o, &sel);
  } else {
    io_mat_save(&o, &sel, fmt == IO_FMT_MAT7);
  }
  if (append && io_exists(file) && (fmt == IO_FMT_TEXT || fmt == IO_FMT_BIN)) {
    FILE *f = fopen(file, "ab");
    if (!f || fwrite(o.p, 1, o.n, f) != o.n) {
      if (f) fclose(f);
      free(file);
      io_sl_free(&pats);
      io_vars_free(&sel);
      io_buf_free(&o);
      oc_error("%s: unable to open output file '%s'", fn, file);
    }
    fclose(f);
  } else if (io_write_file(file, o.p, o.n) != 0) {
    char msg[2300];
    snprintf(msg, sizeof msg, "%s: unable to open output file '%s'", fn, file);
    free(file);
    io_sl_free(&pats);
    io_vars_free(&sel);
    io_buf_free(&o);
    oc_error("%s", msg);
  }
  io_buf_free(&o);
  io_vars_free(&sel);
  io_sl_free(&pats);
  free(file);
}

/* __save__(args_cell, names_cell, values_cell) is what the compiler emits for save(...). */
OCB(__save__) {
  int i;
  char **names;
  OC_BI_PROLOGUE;
  if (nin != 3 || in[0]->cls != OC_CELL || in[1]->cls != OC_CELL || in[2]->cls != OC_CELL) io_usage_error("save");
  names = (char **)oc_calloc((size_t)(oc_numel(in[1]) + 1), sizeof(char *));
  for (i = 0; i < (int)oc_numel(in[1]); i++) names[i] = oc_to_cstr(in[1]->cell[i]);
  io_save_do((int)oc_numel(in[0]), in[0]->cell, (int)oc_numel(in[1]), names, in[2]->cell, "save");
  for (i = 0; i < (int)oc_numel(in[1]); i++) free(names[i]);
  free(names);
}

/* Called through feval or a handle, where no workspace is visible: only -struct style use works. */
OCB(save) {
  OC_BI_PROLOGUE;
  (void)nin;
  oc_error("save: octc can only save variables when `save` is called directly with its arguments; use `save('-struct', file, 'S')` or a direct call");
}

/* ===== preferences ===== */
static char *io_home_dir(void) {
  const char *h = getenv("HOME");
#ifdef _WIN32
  if (!h || !*h) h = getenv("USERPROFILE");
  if (!h || !*h) {
    const char *hd = getenv("HOMEDRIVE"), *hp = getenv("HOMEPATH");
    if (hd && hp) {
      char *r = (char *)oc_malloc(strlen(hd) + strlen(hp) + 1);
      sprintf(r, "%s%s", hd, hp);
      return r;
    }
  }
#endif
  if (!h || !*h) h = "/";
  return oc_strdup(h);
}

OCB(prefdir) {
  char *h;
  OC_BI_PROLOGUE;
  io_nargchk("prefdir", nin, 0, 1);
  h = io_home_dir();
  if (nin > 0 && !io_isdir(h)) io_mkdirs(h);
  out[0] = oc_str(h);
  free(h);
}

static char *io_prefs_path(void) {
  char *h = io_home_dir(), *p;
  size_t l = strlen(h);
  p = (char *)oc_malloc(l + 20);
#ifdef _WIN32
  sprintf(p, "%s\\.octave_prefs", h);
#else
  sprintf(p, "%s/.octave_prefs", h);
#endif
  free(h);
  return p;
}

/* returns the prefs struct (owned) or NULL when there is none */
static OV *io_prefs_load(void) {
  char *path = io_prefs_path();
  io_buf data = {0, 0, 0};
  io_vars vars = {0, 0, 0, 0};
  OV *r = NULL;
  int i;
  if (!io_exists(path) || io_isdir(path) || io_read_file(path, &data) != 0) {
    free(path);
    return NULL;
  }
  io_buf_byte(&data, 0);
  data.n--;
  io_text_load_all((const char *)data.p, data.n, &vars);
  for (i = 0; i < vars.n; i++)
    if (!strcmp(vars.names[i], "prefs")) r = oc_ref(vars.vals[i]);
  io_vars_free(&vars);
  io_buf_free(&data);
  free(path);
  if (r && r->cls != OC_STRUCT) {
    oc_unref(r);
    r = NULL;
  }
  return r;
}

static void io_prefs_save(OV *prefs) {
  char *path = io_prefs_path();
  io_buf o = {0, 0, 0};
  time_t now = time(NULL);
  char ts[64];
  struct tm *tmv = gmtime(&now);
  if (tmv) strftime(ts, sizeof ts, "%a %b %d %H:%M:%S %Y UTC", tmv);
  else ts[0] = 0;
  io_ob_printf(&o, "# Created by Octave 11.3.0, %s\n", ts);
  io_txt_item(&o, "prefs", prefs);
  if (io_write_file(path, o.p, o.n) != 0) {
    char msg[2300];
    snprintf(msg, sizeof msg, "save: unable to open output file '%s'", path);
    free(path);
    io_buf_free(&o);
    oc_error("%s", msg);
  }
  io_buf_free(&o);
  free(path);
}

static int io_is_cellstr(const OV *v) {
  oc_idx i;
  if (v->cls != OC_CELL) return 0;
  for (i = 0; i < oc_numel(v); i++)
    if (v->cell[i]->cls != OC_CHAR) return 0;
  return 1;
}
static int io_size_equal(const OV *a, const OV *b) {
  oc_idx da[OC_MAXDIMS], db[OC_MAXDIMS];
  int na = oc_get_dims(a, da), nb = oc_get_dims(b, db), k;
  if (na != nb) return 0;
  for (k = 0; k < na; k++)
    if (da[k] != db[k]) return 0;
  return 1;
}

/* prefs.(group) as a struct borrowed from prefs, or NULL */
static OV *io_prefs_group(OV *prefs, const char *group) {
  int f;
  if (!prefs) return NULL;
  f = oc_struct_findfield(prefs, group);
  if (f < 0) return NULL;
  return prefs->sv[f];
}

static void io_pref_set(OV **prefs, const char *group, const char *pref, OV *val) { /* val borrowed */
  OV *g;
  int f;
  if (!*prefs) *prefs = oc_struct_new(1, 1);
  oc_unique(prefs);
  f = oc_struct_findfield(*prefs, group);
  if (f < 0) {
    OV *ng = oc_struct_new(1, 1);
    oc_struct_addfield(*prefs, group);
    oc_struct_set(*prefs, 0, group, ng);
    f = oc_struct_findfield(*prefs, group);
  }
  g = (*prefs)->sv[f];
  if (g->cls != OC_STRUCT || oc_numel(g) != 1) {
    OV *ng = oc_struct_new(1, 1);
    oc_struct_set(*prefs, 0, group, ng);
    g = ng;
  }
  if (g->refc > 1) {
    OV *c = oc_copy(g);
    oc_struct_set(*prefs, 0, group, c);
    g = c;
  }
  if (oc_struct_findfield(g, pref) < 0) oc_struct_addfield(g, pref);
  oc_struct_set(g, 0, pref, oc_ref(val));
}

static OV *io_pref_get(OV *prefs, const char *group, const char *pref) { /* borrowed or NULL */
  OV *g = io_prefs_group(prefs, group);
  int f;
  if (!g || g->cls != OC_STRUCT || oc_numel(g) != 1) return NULL;
  f = oc_struct_findfield(g, pref);
  return f < 0 ? NULL : g->sv[f];
}

OCB(ispref) {
  OV *prefs;
  char *group;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) io_usage_error("ispref");
  if (in[0]->cls != OC_CHAR) oc_error("ispref: GROUP must be a string");
  if (nin == 2 && in[1]->cls != OC_CHAR && !io_is_cellstr(in[1])) oc_error("ispref: PREF must be a string or cellstr");
  group = oc_to_cstr(in[0]);
  prefs = io_prefs_load();
  if (nin == 1) {
    out[0] = oc_logical(prefs && oc_struct_findfield(prefs, group) >= 0);
  } else if (in[1]->cls == OC_CHAR) {
    char *p = oc_to_cstr(in[1]);
    out[0] = oc_logical(io_pref_get(prefs, group, p) != NULL);
    free(p);
  } else {
    OV *r = oc_alloc(OC_LOGICAL, in[1]->r, in[1]->c);
    oc_idx i;
    oc_copy_dims(r, in[1]);
    for (i = 0; i < oc_numel(in[1]); i++) {
      char *p = oc_to_cstr(in[1]->cell[i]);
      r->re[i] = io_pref_get(prefs, group, p) != NULL;
      free(p);
    }
    out[0] = r;
  }
  oc_unref(prefs);
  free(group);
}

OCB(addpref) {
  OV *prefs;
  char *group;
  OC_BI_PROLOGUE;
  if (nin != 3) io_usage_error("addpref");
  if (in[0]->cls != OC_CHAR) oc_error("addpref: GROUP must be a string");
  if (in[1]->cls != OC_CHAR && !io_is_cellstr(in[1])) oc_error("addpref: PREF must be a string or cellstr");
  group = oc_to_cstr(in[0]);
  prefs = io_prefs_load();
  if (in[1]->cls == OC_CHAR) {
    char *p = oc_to_cstr(in[1]);
    if (io_pref_get(prefs, group, p)) {
      char msg[400];
      snprintf(msg, sizeof msg, "addpref: preference %s already exists in GROUP %s", p, group);
      free(p);
      free(group);
      oc_unref(prefs);
      oc_error("%s", msg);
    }
    io_pref_set(&prefs, group, p, in[2]);
    free(p);
  } else {
    oc_idx i;
    if (in[2]->cls != OC_CELL || !io_size_equal(in[1], in[2])) {
      free(group);
      oc_unref(prefs);
      oc_error("addpref: size mismatch for PREF and VAL");
    }
    for (i = 0; i < oc_numel(in[1]); i++) {
      char *p = oc_to_cstr(in[1]->cell[i]);
      if (io_pref_get(prefs, group, p)) {
        char msg[400];
        snprintf(msg, sizeof msg, "addpref: preference %s already exists in GROUP %s", p, group);
        free(p);
        free(group);
        oc_unref(prefs);
        oc_error("%s", msg);
      }
      io_pref_set(&prefs, group, p, in[2]->cell[i]);
      free(p);
    }
  }
  io_prefs_save(prefs);
  oc_unref(prefs);
  free(group);
}

OCB(setpref) {
  OV *prefs;
  char *group;
  OC_BI_PROLOGUE;
  if (nin != 3) io_usage_error("setpref");
  if (in[0]->cls != OC_CHAR) oc_error("setpref: GROUP must be a string");
  if (in[1]->cls != OC_CHAR && !io_is_cellstr(in[1])) oc_error("setpref: PREF must be a string or cellstr");
  group = oc_to_cstr(in[0]);
  prefs = io_prefs_load();
  if (in[1]->cls == OC_CHAR) {
    char *p = oc_to_cstr(in[1]);
    io_pref_set(&prefs, group, p, in[2]);
    free(p);
  } else {
    oc_idx i;
    if (in[2]->cls != OC_CELL || !io_size_equal(in[1], in[2])) {
      free(group);
      oc_unref(prefs);
      oc_error("setpref: size mismatch for PREF and VAL");
    }
    for (i = 0; i < oc_numel(in[1]); i++) {
      char *p = oc_to_cstr(in[1]->cell[i]);
      io_pref_set(&prefs, group, p, in[2]->cell[i]);
      free(p);
    }
  }
  io_prefs_save(prefs);
  oc_unref(prefs);
  free(group);
}

OCB(getpref) {
  OV *prefs;
  char *group;
  OC_BI_PROLOGUE;
  if (nin > 3) io_usage_error("getpref");
  if (nin == 0) {
    prefs = io_prefs_load();
    out[0] = prefs ? prefs : oc_empty();
    return;
  }
  if (in[0]->cls != OC_CHAR) oc_error("getpref: GROUP must be a string");
  group = oc_to_cstr(in[0]);
  if (nin == 1) {
    OV *g;
    prefs = io_prefs_load();
    g = io_prefs_group(prefs, group);
    out[0] = g ? oc_ref(g) : oc_empty();
    oc_unref(prefs);
    free(group);
    return;
  }
  if (in[1]->cls != OC_CHAR && !io_is_cellstr(in[1])) {
    free(group);
    oc_error("getpref: PREF must be a string or cellstr");
  }
  prefs = io_prefs_load();
  if (in[1]->cls == OC_CHAR) {
    char *p = oc_to_cstr(in[1]);
    OV *v = io_pref_get(prefs, group, p);
    if (v) {
      out[0] = oc_ref(v);
    } else if (nin == 3) {
      io_pref_set(&prefs, group, p, in[2]);
      io_prefs_save(prefs);
      out[0] = oc_ref(in[2]);
    } else {
      char msg[400];
      snprintf(msg, sizeof msg, "getpref: preference %s does not exist in GROUP %s", p, group);
      free(p);
      free(group);
      oc_unref(prefs);
      oc_error("%s", msg);
    }
    free(p);
  } else {
    oc_idx i, n = oc_numel(in[1]);
    OV *r = oc_cell_new(1, n);
    int changed = 0;
    if (nin == 3 && (in[2]->cls != OC_CELL || !io_size_equal(in[1], in[2]))) {
      oc_unref(r);
      free(group);
      oc_unref(prefs);
      oc_error("getpref: size mismatch for PREF and DEFAULT");
    }
    for (i = 0; i < n; i++) {
      char *p = oc_to_cstr(in[1]->cell[i]);
      OV *v = io_pref_get(prefs, group, p);
      if (v) {
        oc_unref(r->cell[i]);
        r->cell[i] = oc_ref(v);
      } else if (nin == 3) {
        io_pref_set(&prefs, group, p, in[2]->cell[i]);
        changed = 1;
        oc_unref(r->cell[i]);
        r->cell[i] = oc_ref(in[2]->cell[i]);
      } else {
        char msg[400];
        snprintf(msg, sizeof msg, "getpref: preference %s does not exist in GROUP %s", p, group);
        free(p);
        free(group);
        oc_unref(prefs);
        oc_unref(r);
        oc_error("%s", msg);
      }
      free(p);
    }
    if (changed) io_prefs_save(prefs);
    out[0] = r;
  }
  oc_unref(prefs);
  free(group);
}

OCB(rmpref) {
  OV *prefs;
  char *group;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) io_usage_error("rmpref");
  if (in[0]->cls != OC_CHAR) oc_error("rmpref: GROUP must be a string");
  if (nin == 2 && in[1]->cls != OC_CHAR && !io_is_cellstr(in[1])) oc_error("rmpref: PREF must be a string or cell array of strings");
  group = oc_to_cstr(in[0]);
  prefs = io_prefs_load();
  if (nin == 1) {
    int f;
    if (!prefs || (f = oc_struct_findfield(prefs, group)) < 0) {
      char msg[400];
      snprintf(msg, sizeof msg, "rmpref: GROUP %s does not exist", group);
      free(group);
      oc_unref(prefs);
      oc_error("%s", msg);
    }
    /* rebuild the struct without the group */
    {
      OV *np = oc_struct_new(1, 1);
      int k;
      for (k = 0; k < prefs->nf; k++)
        if (k != f) {
          oc_struct_addfield(np, prefs->fn[k]);
          oc_struct_set(np, 0, prefs->fn[k], oc_ref(prefs->sv[k]));
        }
      oc_unref(prefs);
      prefs = np;
    }
  } else {
    oc_idx i, n = in[1]->cls == OC_CHAR ? 1 : oc_numel(in[1]);
    OV *g = io_prefs_group(prefs, group);
    OV *ng;
    int k;
    for (i = 0; i < n; i++) {
      char *p = in[1]->cls == OC_CHAR ? oc_to_cstr(in[1]) : oc_to_cstr(in[1]->cell[i]);
      if (!io_pref_get(prefs, group, p)) {
        char msg[400];
        if (!g) snprintf(msg, sizeof msg, "rmpref: GROUP %s does not exist", group);
        else snprintf(msg, sizeof msg, "rmpref: preference %s does not exist", p);
        free(p);
        free(group);
        oc_unref(prefs);
        oc_error("%s", msg);
      }
      free(p);
    }
    ng = oc_struct_new(1, 1);
    for (k = 0; k < g->nf; k++) {
      int drop = 0;
      for (i = 0; i < n; i++) {
        char *p = in[1]->cls == OC_CHAR ? oc_to_cstr(in[1]) : oc_to_cstr(in[1]->cell[i]);
        if (!strcmp(p, g->fn[k])) drop = 1;
        free(p);
      }
      if (!drop) {
        oc_struct_addfield(ng, g->fn[k]);
        oc_struct_set(ng, 0, g->fn[k], oc_ref(g->sv[k]));
      }
    }
    oc_unique(&prefs);
    oc_struct_set(prefs, 0, group, ng);
  }
  io_prefs_save(prefs);
  oc_unref(prefs);
  free(group);
}

/* compiler hook for `save`: names/vals are the defined variables of the calling function */
void oc_save_hook(int nargs, OV **args, int nv, OV **names, OV **vals) {
  int i;
  char **cn = (char **)oc_calloc((size_t)(nv + 1), sizeof(char *));
  for (i = 0; i < nv; i++) cn[i] = oc_to_cstr(names[i]);
  io_save_do(nargs, args, nv, cn, vals, "save");
  for (i = 0; i < nv; i++) free(cn[i]);
  free(cn);
}
