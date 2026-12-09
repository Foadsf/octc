/*
 * io_bin.c - Octave binary save format ("Octave-1-L" / "Octave-1-B"), save -binary / load.
 * Part of octrt_io.c (included, not compiled on its own).
 */

static int io_bin_is(const unsigned char *d, size_t n) { return n >= 11 && !memcmp(d, "Octave-1-", 9) && (d[9] == 'L' || d[9] == 'B'); }

typedef struct {
  const unsigned char *d;
  size_t n, p;
  int swap;
  int bad;
} io_br;

static const unsigned char *io_br_take(io_br *r, size_t k) {
  const unsigned char *q;
  if (r->p + k > r->n) {
    r->bad = 1;
    return NULL;
  }
  q = r->d + r->p;
  r->p += k;
  return q;
}
static int32_t io_br_i32(io_br *r) {
  const unsigned char *q = io_br_take(r, 4);
  uint32_t v;
  if (!q) return 0;
  v = io_u32(q);
  if (r->swap) v = ((v & 0xff) << 24) | ((v & 0xff00) << 8) | ((v >> 8) & 0xff00) | (v >> 24);
  return (int32_t)v;
}
static double io_br_elem(io_br *r, int t) {
  /* t: 0 u_char 1 u_short 2 u_int 3 char 4 short 5 int 6 float 7 double */
  static const int sz[8] = {1, 2, 4, 1, 2, 4, 4, 8};
  const unsigned char *q = io_br_take(r, (size_t)sz[t & 7]);
  unsigned char b[8];
  int i, s = sz[t & 7];
  if (!q) return 0;
  for (i = 0; i < s; i++) b[i] = r->swap ? q[s - 1 - i] : q[i];
  switch (t) {
    case 0: return b[0];
    case 1: return io_u16(b);
    case 2: return io_u32(b);
    case 3: return (int8_t)b[0];
    case 4: return (int16_t)io_u16(b);
    case 5: return (int32_t)io_u32(b);
    case 6: {
      float f;
      memcpy(&f, b, 4);
      return f;
    }
    default: {
      double dd;
      memcpy(&dd, b, 8);
      return dd;
    }
  }
}
/* raw integer element of a given class */
static double io_br_int(io_br *r, oc_class cls) {
  switch (cls) {
    case OC_INT8: return io_br_elem(r, 3) ;
    case OC_UINT8: return io_br_elem(r, 0);
    case OC_INT16: return io_br_elem(r, 4);
    case OC_UINT16: return io_br_elem(r, 1);
    case OC_INT32: return io_br_elem(r, 5);
    case OC_UINT32: return io_br_elem(r, 2);
    default: {
      const unsigned char *q = io_br_take(r, 8);
      unsigned char b[8];
      int i;
      if (!q) return 0;
      for (i = 0; i < 8; i++) b[i] = r->swap ? q[7 - i] : q[i];
      return cls == OC_INT64 ? (double)(int64_t)io_u64(b) : (double)io_u64(b);
    }
  }
}

static OV *io_bin_item(io_br *r, char *name, size_t ncap);

static int io_br_dims(io_br *r, oc_idx *dims, int *nd) {
  int32_t first = io_br_i32(r);
  int k;
  if (first < 0) {
    *nd = -first;
    if (*nd < 2 || *nd > OC_MAXDIMS) return 0;
    for (k = 0; k < *nd; k++) dims[k] = io_br_i32(r);
  } else {
    /* legacy: rows then columns */
    *nd = 2;
    dims[0] = first;
    dims[1] = io_br_i32(r);
  }
  return !r->bad;
}

static OV *io_bin_value(io_br *r, const char *type) {
  oc_class cls = OC_DOUBLE;
  int is_float = 0, is_cplx = 0, is_bool = 0, is_char = 0, is_int = 0, scalar = 0, k;
  static const struct {
    const char *n;
    oc_class c;
  } it[] = {{"int8", OC_INT8},   {"uint8", OC_UINT8},   {"int16", OC_INT16}, {"uint16", OC_UINT16},
            {"int32", OC_INT32}, {"uint32", OC_UINT32}, {"int64", OC_INT64}, {"uint64", OC_UINT64}};
  if (!strcmp(type, "cell")) {
    oc_idx dims[OC_MAXDIMS], n, i;
    int nd;
    OV *c;
    if (!io_br_dims(r, dims, &nd)) return NULL;
    c = oc_alloc_nd(OC_CELL, nd, dims);
    n = oc_numel(c);
    for (i = 0; i < n; i++) {
      char nm[256];
      OV *e = io_bin_item(r, nm, sizeof nm);
      if (!e) {
        oc_unref(c);
        return NULL;
      }
      oc_unref(c->cell[i]);
      c->cell[i] = e;
    }
    return c;
  }
  if (!strcmp(type, "scalar struct") || !strcmp(type, "struct")) {
    int is_scalar = type[0] == 's' && type[1] == 'c';
    oc_idx dims[OC_MAXDIMS], n, e;
    int nd = 2, nf, f;
    OV *s;
    if (!is_scalar) {
      if (!io_br_dims(r, dims, &nd)) return NULL;
    } else {
      dims[0] = dims[1] = 1;
    }
    nf = io_br_i32(r);
    if (r->bad || nf < 0) return NULL;
    s = oc_struct_new(dims[0], 1);
    {
      oc_idx c = 1;
      for (k = 1; k < nd; k++) c *= dims[k];
      s->c = c;
      if (nd > 2) oc_set_dims(s, nd, dims);
    }
    n = oc_numel(s);
    for (f = 0; f < nf; f++) {
      char fname[256];
      OV *fv = io_bin_item(r, fname, sizeof fname);
      if (!fv) {
        oc_unref(s);
        return NULL;
      }
      oc_struct_addfield(s, fname);
      if (is_scalar) {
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
    return s;
  }
  if (!strcmp(type, "double_range") || !strcmp(type, "range")) {
    double base, limit, inc;
    oc_idx n, i;
    OV *res;
    int t = (unsigned char)*io_br_take(r, 1);
    base = io_br_elem(r, t == 7 || t == 6 ? t : 7);
    limit = io_br_elem(r, t == 7 || t == 6 ? t : 7);
    inc = io_br_elem(r, t == 7 || t == 6 ? t : 7);
    if (r->bad) return NULL;
    n = oc_range_count(base, inc, limit);
    res = oc_alloc(OC_DOUBLE, 1, n);
    for (i = 0; i < n; i++) res->re[i] = base + inc * (double)i;
    return res;
  }
  if (!strncmp(type, "float ", 6)) {
    is_float = 1;
    type += 6;
  }
  if (!strncmp(type, "complex ", 8)) {
    is_cplx = 1;
    type += 8;
  }
  if (!strcmp(type, "string") || !strcmp(type, "sq_string")) {
    oc_idx dims[OC_MAXDIMS], n, i;
    int nd;
    OV *c;
    const unsigned char *q;
    if (!io_br_dims(r, dims, &nd)) return NULL;
    c = oc_alloc_nd(OC_CHAR, nd, dims);
    n = oc_numel(c);
    q = io_br_take(r, (size_t)n);
    if (!q && n) {
      oc_unref(c);
      return NULL;
    }
    for (i = 0; i < n; i++) c->re[i] = q[i];
    c->dq = type[0] == 's' && type[1] == 't';
    return c;
  }
  if (!strncmp(type, "bool", 4)) {
    is_bool = 1;
    scalar = strcmp(type, "bool") == 0;
  } else {
    for (k = 0; k < 8; k++) {
      size_t l = strlen(it[k].n);
      if (!strncmp(type, it[k].n, l) && type[l] == ' ') {
        cls = it[k].c;
        is_int = 1;
        scalar = !strcmp(type + l + 1, "scalar");
      }
    }
    if (!is_int) {
      if (!strcmp(type, "scalar")) scalar = 1;
      else if (strcmp(type, "matrix")) return NULL;
    }
  }
  (void)is_char;
  if (is_float) cls = OC_SINGLE;
  if (is_bool) cls = OC_LOGICAL;
  {
    oc_idx dims[OC_MAXDIMS], n, i;
    int nd = 2, dtype = 7;
    OV *res;
    if (scalar) {
      dims[0] = dims[1] = 1;
    } else if (!io_br_dims(r, dims, &nd)) {
      return NULL;
    }
    res = oc_alloc_nd(cls, nd, dims);
    if (is_cplx) oc_make_complex(res);
    n = oc_numel(res);
    if (is_bool) {
      for (i = 0; i < n; i++) res->re[i] = io_br_elem(r, 0) != 0;
    } else if (is_int) {
      for (i = 0; i < n; i++) res->re[i] = io_br_int(r, cls);
    } else {
      const unsigned char *tb = io_br_take(r, 1);
      if (!tb) {
        oc_unref(res);
        return NULL;
      }
      dtype = tb[0];
      if (dtype > 7) {
        oc_unref(res);
        return NULL;
      }
      for (i = 0; i < n; i++) {
        res->re[i] = io_br_elem(r, dtype);
        if (is_cplx) res->im[i] = io_br_elem(r, dtype);
      }
    }
    if (r->bad) {
      oc_unref(res);
      return NULL;
    }
    if (is_cplx) oc_narrow(res);
    return res;
  }
}

static OV *io_bin_item(io_br *r, char *name, size_t ncap) {
  int32_t nl = io_br_i32(r), dl;
  const unsigned char *q;
  int tm;
  char type[128];
  if (r->bad || nl < 0 || nl > 100000) return NULL;
  q = io_br_take(r, (size_t)nl);
  if (!q && nl) return NULL;
  {
    size_t k = (size_t)nl < ncap - 1 ? (size_t)nl : ncap - 1;
    memcpy(name, q, k);
    name[k] = 0;
  }
  dl = io_br_i32(r);
  if (r->bad || dl < 0) return NULL;
  if (dl && !io_br_take(r, (size_t)dl)) return NULL;
  if (!io_br_take(r, 1)) return NULL; /* global flag */
  q = io_br_take(r, 1);
  if (!q) return NULL;
  tm = q[0];
  if (tm == 255) {
    int32_t tl = io_br_i32(r);
    if (r->bad || tl < 0 || tl >= (int32_t)sizeof type) return NULL;
    q = io_br_take(r, (size_t)tl);
    if (!q && tl) return NULL;
    memcpy(type, q, (size_t)tl);
    type[tl] = 0;
  } else {
    return NULL; /* legacy numeric type ids are not supported */
  }
  return io_bin_value(r, type);
}

static void io_bin_load_all(const unsigned char *d, size_t n, io_vars *out) {
  io_br r;
  r.d = d;
  r.n = n;
  r.p = 11;
  r.bad = 0;
  r.swap = d[9] == 'B';
  while (r.p < r.n) {
    char name[256];
    OV *v = io_bin_item(&r, name, sizeof name);
    if (!v) oc_error("load: failed to load data from file");
    io_vars_add(out, name, v);
  }
}

/* ---- writer ---- */
static void io_bw_i32(io_buf *o, int32_t v) { io_buf_le32(o, (uint32_t)v); }
static void io_bw_dims(io_buf *o, const OV *v) {
  oc_idx d[OC_MAXDIMS];
  int nd = oc_get_dims(v, d), k;
  io_bw_i32(o, -nd);
  for (k = 0; k < nd; k++) io_bw_i32(o, (int32_t)d[k]);
}
static void io_bw_f64(io_buf *o, double x) {
  unsigned char b[8];
  memcpy(b, &x, 8);
  io_buf_put(o, b, 8);
}
static void io_bw_f32(io_buf *o, double x) {
  float f = (float)x;
  unsigned char b[4];
  memcpy(b, &f, 4);
  io_buf_put(o, b, 4);
}
static void io_bw_intel(io_buf *o, double x, oc_class cls) {
  switch (cls) {
    case OC_INT8: case OC_UINT8: io_buf_byte(o, (int)(int64_t)x & 255); break;
    case OC_INT16: case OC_UINT16: io_buf_le16(o, (unsigned)((int64_t)x & 0xffff)); break;
    case OC_INT32: case OC_UINT32: io_buf_le32(o, (uint32_t)(int64_t)x); break;
    default: {
      uint64_t u = cls == OC_INT64 ? (uint64_t)(int64_t)x : (uint64_t)x;
      io_buf_le32(o, (uint32_t)u);
      io_buf_le32(o, (uint32_t)(u >> 32));
    }
  }
}

static void io_bin_write(io_buf *o, const char *name, const OV *v) {
  oc_idx n = oc_numel(v), i;
  const char *type = NULL;
  char tbuf[64];
  int nd = oc_ndims(v);
  switch (v->cls) {
    case OC_DOUBLE: type = n == 1 && nd == 2 ? (v->im ? "complex scalar" : "scalar") : (v->im ? "complex matrix" : "matrix"); break;
    case OC_SINGLE: type = n == 1 && nd == 2 ? (v->im ? "float complex scalar" : "float scalar") : (v->im ? "float complex matrix" : "float matrix"); break;
    case OC_LOGICAL: type = n == 1 && nd == 2 ? "bool" : "bool matrix"; break;
    case OC_CHAR: type = v->dq ? "string" : "sq_string"; break;
    case OC_CELL: type = "cell"; break;
    case OC_STRUCT: type = n == 1 && nd == 2 ? "scalar struct" : "struct"; break;
    case OC_FUNC: oc_error("save: wrong type argument 'function handle'");
    default:
      snprintf(tbuf, sizeof tbuf, "%s %s", io_int_tname(v->cls), n == 1 && nd == 2 ? "scalar" : "matrix");
      type = tbuf;
  }
  io_bw_i32(o, (int32_t)strlen(name));
  io_buf_put(o, name, strlen(name));
  io_bw_i32(o, 0);
  io_buf_byte(o, 0);
  io_buf_byte(o, 255);
  io_bw_i32(o, (int32_t)strlen(type));
  io_buf_put(o, type, strlen(type));
  switch (v->cls) {
    case OC_DOUBLE: case OC_SINGLE: {
      int sg = v->cls == OC_SINGLE;
      if (!(n == 1 && nd == 2)) io_bw_dims(o, v);
      io_buf_byte(o, sg ? 6 : 7);
      for (i = 0; i < n; i++) {
        if (sg) io_bw_f32(o, v->re[i]);
        else io_bw_f64(o, v->re[i]);
        if (v->im) {
          if (sg) io_bw_f32(o, v->im[i]);
          else io_bw_f64(o, v->im[i]);
        }
      }
      break;
    }
    case OC_LOGICAL:
      if (!(n == 1 && nd == 2)) io_bw_dims(o, v);
      for (i = 0; i < n; i++) io_buf_byte(o, v->re[i] != 0);
      break;
    case OC_CHAR:
      io_bw_dims(o, v);
      for (i = 0; i < n; i++) io_buf_byte(o, (int)v->re[i] & 255);
      break;
    case OC_CELL:
      io_bw_dims(o, v);
      for (i = 0; i < n; i++) io_bin_write(o, "<cell-element>", v->cell[i]);
      break;
    case OC_STRUCT: {
      int f;
      if (!(n == 1 && nd == 2)) io_bw_dims(o, v);
      io_bw_i32(o, v->nf);
      for (f = 0; f < v->nf; f++) {
        if (n == 1 && nd == 2) {
          io_bin_write(o, v->fn[f], v->sv[f]);
        } else {
          OV *c = oc_cell_new(v->r, v->c);
          oc_idx e;
          for (e = 0; e < n; e++) {
            oc_unref(c->cell[e]);
            c->cell[e] = oc_ref(v->sv[(oc_idx)f * n + e]);
          }
          oc_copy_dims(c, v);
          io_bin_write(o, v->fn[f], c);
          oc_unref(c);
        }
      }
      break;
    }
    default:
      if (!(n == 1 && nd == 2)) io_bw_dims(o, v);
      for (i = 0; i < n; i++) io_bw_intel(o, v->re[i], (oc_class)v->cls);
  }
}

static void io_bin_save(io_buf *o, const io_vars *vars) {
  int i;
  io_buf_put(o, "Octave-1-L", 10);
  io_buf_byte(o, 0);
  for (i = 0; i < vars->n; i++) io_bin_write(o, vars->names[i], vars->vals[i]);
}
