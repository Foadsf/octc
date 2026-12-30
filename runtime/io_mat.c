/*
 * io_mat.c - MATLAB level 5 MAT-files (v6 uncompressed, v7 zlib-compressed): reader and writer.
 * Part of octrt_io.c (included, not compiled on its own).
 */

enum {
  IO_miINT8 = 1, IO_miUINT8 = 2, IO_miINT16 = 3, IO_miUINT16 = 4, IO_miINT32 = 5, IO_miUINT32 = 6, IO_miSINGLE = 7,
  IO_miDOUBLE = 9, IO_miINT64 = 12, IO_miUINT64 = 13, IO_miMATRIX = 14, IO_miCOMPRESSED = 15, IO_miUTF8 = 16, IO_miUTF16 = 17,
  IO_miUTF32 = 18
};
enum {
  IO_mxCELL = 1, IO_mxSTRUCT = 2, IO_mxOBJECT = 3, IO_mxCHAR = 4, IO_mxSPARSE = 5, IO_mxDOUBLE = 6, IO_mxSINGLE = 7, IO_mxINT8 = 8,
  IO_mxUINT8 = 9, IO_mxINT16 = 10, IO_mxUINT16 = 11, IO_mxINT32 = 12, IO_mxUINT32 = 13, IO_mxINT64 = 14, IO_mxUINT64 = 15
};

static int io_mat_is(const unsigned char *d, size_t n) { return n >= 128 && !memcmp(d, "MATLAB 5.0 MAT-file", 19); }

typedef struct {
  const unsigned char *d;
  size_t n, p;
  int swap, depth;
} io_mr;

static uint32_t io_mr_u32(const io_mr *r, const unsigned char *p) {
  uint32_t v = io_u32(p);
  if (r->swap) v = ((v & 0xff) << 24) | ((v & 0xff00) << 8) | ((v >> 8) & 0xff00) | (v >> 24);
  return v;
}
static uint16_t io_mr_u16(const io_mr *r, const unsigned char *p) {
  uint16_t v = io_u16(p);
  if (r->swap) v = (uint16_t)((v >> 8) | (v << 8));
  return v;
}

/* read the next data element tag: returns type/len/data pointer; advances r->p */
static int io_mr_tag(io_mr *r, uint32_t *type, size_t *len, const unsigned char **data) {
  uint32_t t;
  if (r->n < 8 || r->p > r->n - 8) return 0;
  t = io_mr_u32(r, r->d + r->p);
  if ((t >> 16) != 0) {
    /* small data element */
    *type = t & 0xffff;
    *len = t >> 16;
    *data = r->d + r->p + 4;
    if (*len > r->n - r->p - 4) return 0;
    r->p += 8;
    return 1;
  }
  *type = t;
  *len = io_mr_u32(r, r->d + r->p + 4);
  *data = r->d + r->p + 8;
  if (*len > r->n - r->p - 8) {
    /* Octave can declare more bytes than it wrote for the last element */
    if (*type == IO_miMATRIX && r->p + 8 < r->n) *len = r->n - (r->p + 8);
    else return 0;
  }
  r->p += 8 + (*type == IO_miCOMPRESSED ? (size_t)*len : (size_t)((*len + 7) / 8 * 8));
  if (r->p > r->n) r->p = r->n;
  return 1;
}

static int io_mi_size(uint32_t t) {
  switch (t) {
    case IO_miINT8: case IO_miUINT8: case IO_miUTF8: return 1;
    case IO_miINT16: case IO_miUINT16: case IO_miUTF16: return 2;
    case IO_miINT32: case IO_miUINT32: case IO_miSINGLE: case IO_miUTF32: return 4;
    case IO_miDOUBLE: case IO_miINT64: case IO_miUINT64: return 8;
    default: return 0;
  }
}

static double io_mi_get(const io_mr *r, uint32_t t, const unsigned char *p) {
  unsigned char b[8];
  int sz = io_mi_size(t), i;
  for (i = 0; i < sz; i++) b[i] = r->swap ? p[sz - 1 - i] : p[i];
  switch (t) {
    case IO_miINT8: return (double)(int8_t)b[0];
    case IO_miUINT8: case IO_miUTF8: return (double)b[0];
    case IO_miINT16: return (double)(int16_t)io_u16(b);
    case IO_miUINT16: case IO_miUTF16: return (double)io_u16(b);
    case IO_miINT32: return (double)(int32_t)io_u32(b);
    case IO_miUINT32: case IO_miUTF32: return (double)io_u32(b);
    case IO_miINT64: return (double)(int64_t)io_u64(b);
    case IO_miUINT64: return (double)io_u64(b);
    case IO_miSINGLE: {
      float f;
      memcpy(&f, b, 4);
      return (double)f;
    }
    default: {
      double d;
      memcpy(&d, b, 8);
      return d;
    }
  }
}

/* Octave writes element lengths that can exceed the bytes actually used (small data elements);
 * resume after what was consumed when the declared length is within one word of it. */
static void io_mat_adv(io_mr *r, const unsigned char *data, size_t declared, size_t consumed) {
  size_t used = (consumed + 7) / 8 * 8, decl = (declared + 7) / 8 * 8;
  size_t adv = (declared > consumed && declared - consumed < 8) ? used : decl;
  r->p = (size_t)(data - r->d) + adv;
  if (r->p > r->n) r->p = r->n;
}

static OV *io_mat_read_matrix(io_mr *r, char *name, size_t ncap, const char **err);

static OV *io_mat_read_matrix(io_mr *r, char *name, size_t ncap, const char **err) {
  uint32_t type, ft;
  size_t len;
  const unsigned char *data;
  io_mr sub;
  uint32_t flags;
  int cls, cplx, logical;
  oc_idx dims[OC_MAXDIMS], n = 1, i;
  int nd = 0;
  OV *res = NULL;
  size_t fl;
  const unsigned char *fd;
  if (name) name[0] = 0;
  if (r->depth > 200) {
    *err = "arrays nested too deeply in MAT-file";
    return NULL;
  }
  if (!io_mr_tag(r, &type, &len, &data)) {
    *err = "truncated MAT-file";
    return NULL;
  }
  if (type == IO_miCOMPRESSED) {
    io_buf inf = {0, 0, 0};
    io_mr r2;
    OV *v;
    if (io_zlib_decompress(data, len, &inf) != 0) {
      io_buf_free(&inf);
      *err = "corrupt compressed data in MAT-file";
      return NULL;
    }
    r2.d = inf.p;
    r2.n = inf.n;
    r2.p = 0;
    r2.swap = r->swap;
    r2.depth = r->depth + 1;
    v = io_mat_read_matrix(&r2, name, ncap, err);
    io_buf_free(&inf);
    return v;
  }
  if (type != IO_miMATRIX) {
    *err = "unsupported data element in MAT-file";
    return NULL;
  }
  if (len == 0) return oc_alloc(OC_DOUBLE, 0, 0); /* how MATLAB writes an empty element */
  sub.d = data;
  sub.n = len;
  sub.p = 0;
  sub.swap = r->swap;
  sub.depth = r->depth + 1;
  /* array flags */
  if (!io_mr_tag(&sub, &ft, &fl, &fd) || fl < 8) {
    *err = "corrupt MAT-file";
    return NULL;
  }
  flags = io_mr_u32(&sub, fd);
  cls = (int)(flags & 0xff);
  cplx = (flags & 0x800) != 0;
  logical = (flags & 0x200) != 0;
  /* dimensions */
  if (!io_mr_tag(&sub, &ft, &fl, &fd)) {
    *err = "corrupt MAT-file";
    return NULL;
  }
  if (fl / 4 < 2 || fl / 4 > OC_MAXDIMS) {
    *err = "unsupported dimensions in MAT-file";
    return NULL;
  }
  nd = (int)(fl / 4);
  for (i = 0; i < nd; i++) {
    dims[i] = (oc_idx)(int32_t)io_mr_u32(&sub, fd + 4 * i);
    if (dims[i] < 0 || (dims[i] && n > INT64_MAX / 64 / dims[i])) {
      *err = "corrupt MAT-file";
      return NULL;
    }
    n *= dims[i];
  }
  /* name */
  if (!io_mr_tag(&sub, &ft, &fl, &fd)) {
    *err = "corrupt MAT-file";
    return NULL;
  }
  if (name) {
    size_t k = fl < ncap - 1 ? fl : ncap - 1;
    memcpy(name, fd, k);
    name[k] = 0;
  }
  /* every element of a cell or struct array takes at least a tag: ask for no memory the file cannot fill */
  if (cls == IO_mxCELL) {
    if ((uint64_t)n > (sub.n - sub.p) / 8) {
      *err = "corrupt MAT-file";
      return NULL;
    }
    res = oc_alloc_nd(OC_CELL, nd, dims);
    for (i = 0; i < n; i++) {
      OV *e = io_mat_read_matrix(&sub, NULL, 0, err);
      if (!e) {
        oc_unref(res);
        return NULL;
      }
      oc_unref(res->cell[i]);
      res->cell[i] = e;
    }
    io_mat_adv(r, data, len, sub.p);
    return res;
  }
  if (cls == IO_mxSTRUCT || cls == IO_mxOBJECT) {
    uint32_t nlt;
    size_t nll;
    const unsigned char *nld;
    uint32_t ftype;
    size_t fnl;
    const unsigned char *fnd;
    int namelen, nf, f;
    oc_idx e;
    OV *s;
    if (cls == IO_mxOBJECT) {
      /* class name element precedes the field names */
      if (!io_mr_tag(&sub, &ft, &fl, &fd)) {
        *err = "corrupt MAT-file";
        return NULL;
      }
    }
    if (!io_mr_tag(&sub, &nlt, &nll, &nld) || nll < 4 || !io_mr_tag(&sub, &ftype, &fnl, &fnd)) {
      *err = "corrupt MAT-file";
      return NULL;
    }
    namelen = (int)io_mr_u32(&sub, nld);
    if (namelen < 1) {
      *err = "corrupt MAT-file";
      return NULL;
    }
    nf = (int)(fnl / (size_t)namelen);
    if (nf && (uint64_t)n > (sub.n - sub.p) / 8 / (uint64_t)nf) {
      *err = "corrupt MAT-file";
      return NULL;
    }
    s = oc_struct_new(dims[0], 1);
    {
      oc_idx c = 1;
      int k;
      for (k = 1; k < nd; k++) c *= dims[k];
      s->c = c;
      if (nd > 2) oc_set_dims(s, nd, dims);
    }
    for (f = 0; f < nf; f++) {
      char fname[256];
      size_t k = (size_t)namelen < sizeof fname - 1 ? (size_t)namelen : sizeof fname - 1;
      memcpy(fname, fnd + (size_t)f * (size_t)namelen, k);
      fname[k] = 0;
      if (oc_struct_addfield(s, fname) != f) { /* the name occurs twice */
        oc_unref(s);
        *err = "corrupt MAT-file";
        return NULL;
      }
    }
    for (e = 0; e < n; e++)
      for (f = 0; f < nf; f++) {
        OV *v = io_mat_read_matrix(&sub, NULL, 0, err);
        if (!v) {
          oc_unref(s);
          return NULL;
        }
        oc_struct_set(s, e, s->fn[f], v);
      }
    io_mat_adv(r, data, len, sub.p);
    return s;
  }
  if (cls == IO_mxSPARSE) {
    *err = "sparse matrices in MAT-files are not supported";
    return NULL;
  }
  {
    oc_class oc;
    switch (cls) {
      case IO_mxCHAR: oc = OC_CHAR; break;
      case IO_mxDOUBLE: oc = OC_DOUBLE; break;
      case IO_mxSINGLE: oc = OC_SINGLE; break;
      case IO_mxINT8: oc = OC_INT8; break;
      case IO_mxUINT8: oc = logical ? OC_LOGICAL : OC_UINT8; break;
      case IO_mxINT16: oc = OC_INT16; break;
      case IO_mxUINT16: oc = OC_UINT16; break;
      case IO_mxINT32: oc = OC_INT32; break;
      case IO_mxUINT32: oc = OC_UINT32; break;
      case IO_mxINT64: oc = OC_INT64; break;
      case IO_mxUINT64: oc = OC_UINT64; break;
      default:
        *err = "unsupported array class in MAT-file";
        return NULL;
    }
    if (logical && oc != OC_LOGICAL) oc = OC_LOGICAL;
    if (!io_mr_tag(&sub, &ft, &fl, &fd)) {
      if (n == 0) return oc_alloc_nd(oc, nd, dims);
      *err = "corrupt MAT-file";
      return NULL;
    }
    {
      int sz = io_mi_size(ft);
      if (!sz || (oc_idx)(fl / (size_t)sz) < n) {
        *err = "corrupt MAT-file";
        return NULL;
      }
      res = oc_alloc_nd(oc, nd, dims);
      for (i = 0; i < n; i++) res->re[i] = io_mi_get(r, ft, fd + (size_t)i * (size_t)sz);
      if (oc == OC_CHAR && ft == IO_miUTF8) {
        /* multibyte sequences are kept as bytes, like Octave's char arrays */
      }
    }
    if (cplx) {
      if (!io_mr_tag(&sub, &ft, &fl, &fd)) {
        oc_unref(res);
        *err = "corrupt MAT-file";
        return NULL;
      }
      oc_make_complex(res);
      {
        int sz = io_mi_size(ft);
        if (!sz || (oc_idx)(fl / (size_t)sz) < n) {
          oc_unref(res);
          *err = "corrupt MAT-file";
          return NULL;
        }
        for (i = 0; i < n; i++) res->im[i] = io_mi_get(r, ft, fd + (size_t)i * (size_t)sz);
      }
    }
    if (oc == OC_LOGICAL)
      for (i = 0; i < n; i++) res->re[i] = res->re[i] != 0;
    io_mat_adv(r, data, len, sub.p);
    return res;
  }
}

static void io_mat_load_all(const unsigned char *d, size_t n, io_vars *out) {
  io_mr r;
  const char *err = NULL;
  r.d = d;
  r.n = n;
  r.p = 128;
  r.depth = 0;
  r.swap = io_u16(d + 126) != 0x4d49; /* 'IM' little endian */
  if (r.swap && io_u16(d + 126) != 0x494d) oc_error("load: unable to determine file format");
  while (r.p + 8 <= r.n) {
    char name[256];
    OV *v = io_mat_read_matrix(&r, name, sizeof name, &err);
    if (!v) oc_error("load: %s", err ? err : "failed to load data from file");
    io_vars_add(out, name, v);
  }
}

/* ---- writer ---- */
static void io_mw_tag(io_buf *o, uint32_t type, size_t len) {
  io_buf_le32(o, type);
  io_buf_le32(o, (uint32_t)len);
}
static void io_mw_pad(io_buf *o, size_t len) {
  size_t pad = (8 - len % 8) % 8;
  while (pad--) io_buf_byte(o, 0);
}
static void io_mw_bytes(io_buf *o, uint32_t type, const void *data, size_t len) {
  io_mw_tag(o, type, len);
  io_buf_put(o, data, len);
  io_mw_pad(o, len);
}

static void io_mw_matrix(io_buf *o, const char *name, const OV *v);

static void io_mw_header(io_buf *body, const char *name, int cls, int flags, const OV *shape) {
  uint32_t f[2];
  oc_idx d[OC_MAXDIMS];
  int nd = oc_get_dims(shape, d), k;
  int32_t dd[OC_MAXDIMS];
  f[0] = (uint32_t)(cls | (flags << 8));
  f[1] = 0;
  io_mw_tag(body, IO_miUINT32, 8);
  io_buf_le32(body, f[0]);
  io_buf_le32(body, f[1]);
  for (k = 0; k < nd; k++) dd[k] = (int32_t)d[k];
  {
    unsigned char tmp[OC_MAXDIMS * 4];
    for (k = 0; k < nd; k++) {
      tmp[k * 4] = (unsigned char)dd[k];
      tmp[k * 4 + 1] = (unsigned char)(dd[k] >> 8);
      tmp[k * 4 + 2] = (unsigned char)(dd[k] >> 16);
      tmp[k * 4 + 3] = (unsigned char)(dd[k] >> 24);
    }
    io_mw_bytes(body, IO_miINT32, tmp, (size_t)nd * 4);
  }
  io_mw_bytes(body, IO_miINT8, name, strlen(name));
}

static void io_mw_numdata(io_buf *o, const OV *v, const double *vals, int mitype) {
  oc_idx n = oc_numel(v), i;
  int sz = io_mi_size((uint32_t)mitype);
  io_buf tmp = {0, 0, 0};
  io_buf_reserve(&tmp, (size_t)n * (size_t)sz);
  for (i = 0; i < n; i++) {
    double x = vals[i];
    unsigned char b[8];
    switch (mitype) {
      case IO_miDOUBLE: memcpy(b, &x, 8); break;
      case IO_miSINGLE: {
        float f = (float)x;
        memcpy(b, &f, 4);
        break;
      }
      case IO_miINT8: b[0] = (unsigned char)(int8_t)x; break;
      case IO_miUINT8: b[0] = (unsigned char)x; break;
      case IO_miINT16: { int16_t q = (int16_t)x; memcpy(b, &q, 2); break; }
      case IO_miUINT16: { uint16_t q = (uint16_t)x; memcpy(b, &q, 2); break; }
      case IO_miINT32: { int32_t q = (int32_t)x; memcpy(b, &q, 4); break; }
      case IO_miUINT32: { uint32_t q = (uint32_t)x; memcpy(b, &q, 4); break; }
      case IO_miINT64: { int64_t q = (int64_t)x; memcpy(b, &q, 8); break; }
      default: { uint64_t q = (uint64_t)x; memcpy(b, &q, 8); break; }
    }
    io_buf_put(&tmp, b, (size_t)sz);
  }
  io_mw_bytes(o, (uint32_t)mitype, tmp.p, tmp.n);
  io_buf_free(&tmp);
}

static void io_mw_matrix(io_buf *o, const char *name, const OV *v) {
  io_buf body = {0, 0, 0};
  oc_idx n = oc_numel(v), i;
  switch (v->cls) {
    case OC_DOUBLE: case OC_SINGLE: case OC_LOGICAL: case OC_CHAR:
    case OC_INT8: case OC_UINT8: case OC_INT16: case OC_UINT16: case OC_INT32: case OC_UINT32: case OC_INT64: case OC_UINT64: {
      int mx, mi, flags = 0;
      switch (v->cls) {
        case OC_DOUBLE: mx = IO_mxDOUBLE; mi = IO_miDOUBLE; break;
        case OC_SINGLE: mx = IO_mxSINGLE; mi = IO_miSINGLE; break;
        case OC_LOGICAL: mx = IO_mxUINT8; mi = IO_miUINT8; flags |= 2; break;
        case OC_CHAR: mx = IO_mxCHAR; mi = IO_miUINT16; break;
        case OC_INT8: mx = IO_mxINT8; mi = IO_miINT8; break;
        case OC_UINT8: mx = IO_mxUINT8; mi = IO_miUINT8; break;
        case OC_INT16: mx = IO_mxINT16; mi = IO_miINT16; break;
        case OC_UINT16: mx = IO_mxUINT16; mi = IO_miUINT16; break;
        case OC_INT32: mx = IO_mxINT32; mi = IO_miINT32; break;
        case OC_UINT32: mx = IO_mxUINT32; mi = IO_miUINT32; break;
        case OC_INT64: mx = IO_mxINT64; mi = IO_miINT64; break;
        default: mx = IO_mxUINT64; mi = IO_miUINT64; break;
      }
      if (v->im) flags |= 8;
      io_mw_header(&body, name, mx, flags, v);
      io_mw_numdata(&body, v, v->re, mi);
      if (v->im) io_mw_numdata(&body, v, v->im, mi);
      break;
    }
    case OC_CELL:
      io_mw_header(&body, name, IO_mxCELL, 0, v);
      for (i = 0; i < n; i++) io_mw_matrix(&body, "", v->cell[i]);
      break;
    case OC_STRUCT: {
      int f, nl = 32;
      char *fnames;
      for (f = 0; f < v->nf; f++)
        if ((int)strlen(v->fn[f]) + 1 > nl) nl = (int)strlen(v->fn[f]) + 1;
      io_mw_header(&body, name, IO_mxSTRUCT, 0, v);
      /* the field name length is a small data element: tag and value share 8 bytes */
      io_buf_le32(&body, (uint32_t)IO_miINT32 | (4u << 16));
      io_buf_le32(&body, (uint32_t)nl);
      fnames = (char *)oc_calloc((size_t)(v->nf ? v->nf : 1) * (size_t)nl, 1);
      for (f = 0; f < v->nf; f++) memcpy(fnames + (size_t)f * (size_t)nl, v->fn[f], strlen(v->fn[f]));
      io_mw_bytes(&body, IO_miINT8, fnames, (size_t)v->nf * (size_t)nl);
      free(fnames);
      for (i = 0; i < n; i++)
        for (f = 0; f < v->nf; f++) io_mw_matrix(&body, "", v->sv[(oc_idx)f * n + i]);
      break;
    }
    default:
      io_buf_free(&body);
      oc_error("save: wrong type argument '%s'", v->cls == OC_FUNC ? "function handle" : "value");
  }
  io_mw_tag(o, IO_miMATRIX, body.n);
  io_buf_put(o, body.p, body.n);
  io_mw_pad(o, body.n);
  io_buf_free(&body);
}

static void io_mat_save(io_buf *o, const io_vars *vars, int compress) {
  char hdr[117];
  int i;
  time_t now = time(NULL);
  char ts[64];
  struct tm *tmv = gmtime(&now);
  if (tmv) strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S UTC", tmv);
  else ts[0] = 0;
  memset(hdr, ' ', 116);
  hdr[116] = 0;
  {
    char txt[200];
    int l = snprintf(txt, sizeof txt, "MATLAB 5.0 MAT-file, written by Octave 11.3.0, %s", ts);
    if (l > 116) l = 116;
    memcpy(hdr, txt, (size_t)l);
  }
  io_buf_put(o, hdr, 116);
  io_buf_le32(o, 0);
  io_buf_le32(o, 0);
  io_buf_le16(o, 0x0100);
  io_buf_le16(o, 0x4d49);
  for (i = 0; i < vars->n; i++) {
    io_buf one = {0, 0, 0};
    io_mw_matrix(&one, vars->names[i], vars->vals[i]);
    if (compress) {
      io_buf z = {0, 0, 0};
      io_zlib_compress(one.p, one.n, &z, 6);
      io_mw_tag(o, IO_miCOMPRESSED, z.n);
      io_buf_put(o, z.p, z.n);
      io_buf_free(&z);
    } else {
      io_buf_put(o, one.p, one.n);
    }
    io_buf_free(&one);
  }
}
