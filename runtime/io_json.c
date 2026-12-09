/*
 * io_json.c - jsonencode / jsondecode with GNU Octave 11 semantics (RapidJSON style output,
 * MATLAB-compatible value mapping, makeValidName handling of object keys).
 * Part of octrt_io.c (included, not compiled on its own).
 */

/* ================================================================ writer */

typedef struct {
  io_buf *b;
  int pretty;
  int convert_nan;
  int depth, cap;
  int *count;       /* elements written so far per nesting level */
  int after_key;
} io_jw;

static void io_jw_str(io_jw *w, const char *s) { io_buf_put(w->b, s, strlen(s)); }

static void io_jw_indent(io_jw *w, int d) {
  int i;
  for (i = 0; i < d * 2; i++) io_buf_byte(w->b, ' ');
}

static void io_jw_prefix(io_jw *w) {
  if (w->after_key) {
    w->after_key = 0;
    return;
  }
  if (w->depth > 0) {
    if (w->count[w->depth - 1] > 0) io_buf_byte(w->b, ',');
    if (w->pretty) {
      io_buf_byte(w->b, '\n');
      io_jw_indent(w, w->depth);
    }
    w->count[w->depth - 1]++;
  }
}

static void io_jw_begin(io_jw *w, char open) {
  io_jw_prefix(w);
  io_buf_byte(w->b, open);
  if (w->depth == w->cap) {
    w->cap = w->cap ? w->cap * 2 : 16;
    w->count = (int *)oc_realloc(w->count, sizeof(int) * (size_t)w->cap);
  }
  w->count[w->depth++] = 0;
}

static void io_jw_end(io_jw *w, char close) {
  int had;
  w->depth--;
  had = w->count[w->depth];
  if (had && w->pretty) {
    io_buf_byte(w->b, '\n');
    io_jw_indent(w, w->depth);
  }
  io_buf_byte(w->b, close);
}

static void io_jw_string(io_jw *w, const char *s, size_t n) {
  size_t i;
  io_buf_byte(w->b, '"');
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    switch (c) {
    case '"': io_jw_str(w, "\\\""); break;
    case '\\': io_jw_str(w, "\\\\"); break;
    case '\b': io_jw_str(w, "\\b"); break;
    case '\f': io_jw_str(w, "\\f"); break;
    case '\n': io_jw_str(w, "\\n"); break;
    case '\r': io_jw_str(w, "\\r"); break;
    case '\t': io_jw_str(w, "\\t"); break;
    default:
      if (c < 0x20) {
        char t[8];
        snprintf(t, sizeof t, "\\u%04X", c);
        io_jw_str(w, t);
      } else
        io_buf_byte(w->b, c);
    }
  }
  io_buf_byte(w->b, '"');
}

static void io_jw_key(io_jw *w, const char *k) {
  io_jw_prefix(w);
  io_jw_string(w, k, strlen(k));
  io_buf_byte(w->b, ':');
  if (w->pretty) io_buf_byte(w->b, ' ');
  w->after_key = 1;
}

/* shortest round-trip digits, RapidJSON Prettify layout */
static void io_jw_double(io_jw *w, double v) {
  char e[40], out[80];
  int prec, k, len, kk, i;
  char digits[24];
  int neg = v < 0;
  double a = neg ? -v : v;
  for (prec = 0; prec < 17; prec++) {
    snprintf(e, sizeof e, "%.*e", prec, a);
    if (strtod(e, NULL) == a) break;
  }
  /* e = d.ddde[+-]XX */
  {
    char *ep = strchr(e, 'e');
    int ex = atoi(ep + 1);
    int nd = 0;
    char *q;
    for (q = e; q < ep; q++)
      if (isdigit((unsigned char)*q)) digits[nd++] = *q;
    while (nd > 1 && digits[nd - 1] == '0') nd--;
    len = nd;
    k = ex - (len - 1); /* value = digits * 10^k */
  }
  kk = len + k;
  i = 0;
  if (neg) out[i++] = '-';
  if (k >= 0 && kk <= 21) {
    int j;
    for (j = 0; j < len; j++) out[i++] = digits[j];
    for (j = 0; j < k; j++) out[i++] = '0';
    out[i++] = '.';
    out[i++] = '0';
  } else if (0 < kk && kk <= 21) {
    int j;
    for (j = 0; j < kk; j++) out[i++] = digits[j];
    out[i++] = '.';
    for (j = kk; j < len; j++) out[i++] = digits[j];
  } else if (-6 < kk && kk <= 0) {
    int j;
    out[i++] = '0';
    out[i++] = '.';
    for (j = 0; j < -kk; j++) out[i++] = '0';
    for (j = 0; j < len; j++) out[i++] = digits[j];
  } else {
    int K = kk - 1, j;
    out[i++] = digits[0];
    if (len > 1) {
      out[i++] = '.';
      for (j = 1; j < len; j++) out[i++] = digits[j];
    }
    out[i++] = 'e';
    if (K < 0) {
      out[i++] = '-';
      K = -K;
    }
    if (K >= 100) {
      out[i++] = (char)('0' + K / 100);
      K %= 100;
      out[i++] = (char)('0' + K / 10);
      out[i++] = (char)('0' + K % 10);
    } else if (K >= 10) {
      out[i++] = (char)('0' + K / 10);
      out[i++] = (char)('0' + K % 10);
    } else
      out[i++] = (char)('0' + K);
  }
  out[i] = 0;
  io_jw_str(w, out);
}

static void io_jw_number(io_jw *w, double v, int cls) {
  char t[64];
  io_jw_prefix(w);
  if (cls == OC_LOGICAL) {
    io_jw_str(w, v != 0 ? "true" : "false");
    return;
  }
  if (isnan(v) || isinf(v)) {
    if (w->convert_nan) io_jw_str(w, "null");
    else io_jw_str(w, isnan(v) ? "NaN" : (v > 0 ? "Infinity" : "-Infinity"));
    return;
  }
  if (cls == OC_UINT64) {
    if (v >= 18446744073709551615.0) snprintf(t, sizeof t, "18446744073709551615");
    else snprintf(t, sizeof t, "%llu", (unsigned long long)v);
    io_jw_str(w, t);
    return;
  }
  if (cls == OC_INT64) {
    if (v >= 9223372036854775807.0) snprintf(t, sizeof t, "9223372036854775807");
    else if (v <= -9223372036854775808.0) snprintf(t, sizeof t, "-9223372036854775808");
    else snprintf(t, sizeof t, "%lld", (long long)v);
    io_jw_str(w, t);
    return;
  }
  if (v == floor(v)) {
    /* integral values are written as 64-bit integers; out-of-range wraps like a C cast on x86 */
    if (v >= 9223372036854775808.0 || v < -9223372036854775808.0) snprintf(t, sizeof t, "-9223372036854775808");
    else snprintf(t, sizeof t, "%lld", (long long)v);
    io_jw_str(w, t);
    return;
  }
  io_jw_double(w, v);
}

static void io_json_enc(io_jw *w, const OV *v);

static void io_json_enc_nd(io_jw *w, const OV *v, int nd, const oc_idx *dims, int level, oc_idx off, const oc_idx *stride) {
  oc_idx i;
  if (level == nd) {
    io_jw_number(w, v->re[off], v->cls);
    return;
  }
  io_jw_begin(w, '[');
  for (i = 0; i < dims[level]; i++) io_json_enc_nd(w, v, nd, dims, level + 1, off + i * stride[level], stride);
  io_jw_end(w, ']');
}

static void io_json_enc(io_jw *w, const OV *v) {
  oc_idx n = oc_numel(v), i;
  if (v->cls == OC_FUNC) oc_error("jsonencode: unsupported type");
  if (v->cls == OC_CELL) {
    io_jw_begin(w, '[');
    for (i = 0; i < n; i++) io_json_enc(w, v->cell[i]);
    io_jw_end(w, ']');
    return;
  }
  if (v->cls == OC_STRUCT) {
    if (n == 1) {
      int f;
      io_jw_begin(w, '{');
      for (f = 0; f < v->nf; f++) {
        io_jw_key(w, v->fn[f]);
        io_json_enc(w, v->sv[f]);
      }
      io_jw_end(w, '}');
    } else {
      io_jw_begin(w, '[');
      for (i = 0; i < n; i++) {
        int f;
        io_jw_begin(w, '{');
        for (f = 0; f < v->nf; f++) {
          io_jw_key(w, v->fn[f]);
          io_json_enc(w, v->sv[(oc_idx)f * n + i]);
        }
        io_jw_end(w, '}');
      }
      io_jw_end(w, ']');
    }
    return;
  }
  if (v->cls == OC_CHAR) {
    if (v->r <= 1 || n == 0) {
      char *s = oc_to_cstr(v);
      io_jw_prefix(w);
      io_jw_string(w, s, strlen(s));
      free(s);
    } else {
      io_jw_begin(w, '[');
      for (i = 0; i < v->r; i++) {
        char *s = oc_row_cstr(v, i);
        io_jw_prefix(w);
        io_jw_string(w, s, strlen(s));
        free(s);
      }
      io_jw_end(w, ']');
    }
    return;
  }
  /* numeric / logical */
  if (n == 0) {
    io_jw_begin(w, '[');
    io_jw_end(w, ']');
    return;
  }
  if (n == 1) {
    io_jw_number(w, v->re[0], v->cls);
    return;
  }
  {
    oc_idx dims[OC_MAXDIMS], stride[OC_MAXDIMS];
    int nd = oc_get_dims(v, dims), d, big = 0;
    for (d = 0; d < nd; d++)
      if (dims[d] > 1) big++;
    if (big == 1) {
      io_jw_begin(w, '[');
      for (i = 0; i < n; i++) io_jw_number(w, v->re[i], v->cls);
      io_jw_end(w, ']');
      return;
    }
    stride[0] = 1;
    for (d = 1; d < nd; d++) stride[d] = stride[d - 1] * dims[d - 1];
    io_json_enc_nd(w, v, nd, dims, 0, 0, stride);
  }
}

OCB(jsonencode) {
  io_jw w;
  io_buf b = {0, 0, 0};
  int i;
  OV *r;
  OC_BI_PROLOGUE;
  if (nin < 1 || (nin % 2) == 0) io_usage_error("jsonencode");
  memset(&w, 0, sizeof w);
  w.b = &b;
  w.convert_nan = 1;
  for (i = 1; i < nin; i += 2) {
    int val;
    if (in[i]->cls != OC_CHAR) oc_error("jsonencode: option must be a string");
    if (in[i + 1]->cls != OC_LOGICAL || oc_numel(in[i + 1]) != 1) oc_error("jsonencode: option value must be a logical scalar");
    val = in[i + 1]->re[0] != 0;
    if (oc_str_ieq(in[i], "ConvertInfAndNaN")) w.convert_nan = val;
    else if (oc_str_ieq(in[i], "PrettyPrint")) w.pretty = val;
    else oc_error("jsonencode: Valid options are \"ConvertInfAndNaN\" and \"PrettyPrint\"");
  }
  io_json_enc(&w, in[0]);
  free(w.count);
  io_buf_byte(&b, 0);
  r = b.n > 1 ? oc_strn((const char *)b.p, b.n - 1) : oc_alloc(OC_CHAR, 0, 0);
  free(b.p);
  out[0] = r;
}

/* ================================================================ parser */

enum { IO_J_NULL, IO_J_FALSE, IO_J_TRUE, IO_J_NUM, IO_J_STR, IO_J_ARR, IO_J_OBJ };

typedef struct io_jn {
  int type;
  double num;
  char *str;
  size_t slen;
  struct io_jn **kids; /* array elements, or object values */
  char **keys;         /* object keys */
  int n, cap;
} io_jn;

typedef struct {
  const char *s;
  size_t n, p;
  char err[200];
} io_jp;

static void io_jn_free(io_jn *j) {
  int i;
  if (!j) return;
  for (i = 0; i < j->n; i++) {
    io_jn_free(j->kids[i]);
    if (j->keys) free(j->keys[i]);
  }
  free(j->kids);
  free(j->keys);
  free(j->str);
  free(j);
}

static void io_jp_fail(io_jp *p, size_t off, const char *msg) {
  if (!p->err[0]) snprintf(p->err, sizeof p->err, "parse error at offset %lu: %s", (unsigned long)(off + 1), msg);
}

static void io_jn_push(io_jn *j, io_jn *k, char *key) {
  if (j->n == j->cap) {
    j->cap = j->cap ? j->cap * 2 : 4;
    j->kids = (io_jn **)oc_realloc(j->kids, sizeof(io_jn *) * (size_t)j->cap);
    if (j->type == IO_J_OBJ) j->keys = (char **)oc_realloc(j->keys, sizeof(char *) * (size_t)j->cap);
  }
  j->kids[j->n] = k;
  if (j->type == IO_J_OBJ) j->keys[j->n] = key;
  j->n++;
}

static void io_jp_ws(io_jp *p) {
  while (p->p < p->n && (p->s[p->p] == ' ' || p->s[p->p] == '\t' || p->s[p->p] == '\n' || p->s[p->p] == '\r')) p->p++;
}

static void io_utf8_put(io_buf *b, unsigned cp) {
  if (cp < 0x80) io_buf_byte(b, (int)cp);
  else if (cp < 0x800) {
    io_buf_byte(b, 0xC0 | (int)(cp >> 6));
    io_buf_byte(b, 0x80 | (int)(cp & 63));
  } else if (cp < 0x10000) {
    io_buf_byte(b, 0xE0 | (int)(cp >> 12));
    io_buf_byte(b, 0x80 | (int)((cp >> 6) & 63));
    io_buf_byte(b, 0x80 | (int)(cp & 63));
  } else {
    io_buf_byte(b, 0xF0 | (int)(cp >> 18));
    io_buf_byte(b, 0x80 | (int)((cp >> 12) & 63));
    io_buf_byte(b, 0x80 | (int)((cp >> 6) & 63));
    io_buf_byte(b, 0x80 | (int)(cp & 63));
  }
}

static int io_hex4(io_jp *p, size_t at, unsigned *v) {
  unsigned r = 0;
  int i;
  if (at + 4 > p->n) return 0;
  for (i = 0; i < 4; i++) {
    int c = (unsigned char)p->s[at + (size_t)i], d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
    else return 0;
    r = r * 16 + (unsigned)d;
  }
  *v = r;
  return 1;
}

/* parses a string at p->p (pointing at the opening quote); returns malloc'd bytes */
static char *io_jp_string(io_jp *p, size_t *len) {
  io_buf b = {0, 0, 0};
  size_t start = p->p;
  p->p++;
  for (;;) {
    unsigned char c;
    if (p->p >= p->n) {
      io_jp_fail(p, p->p, "Missing a closing quotation mark in string.");
      free(b.p);
      return NULL;
    }
    c = (unsigned char)p->s[p->p];
    if (c == '"') {
      p->p++;
      break;
    }
    if (c == '\\') {
      size_t esc = p->p;
      int e;
      p->p++;
      e = p->p < p->n ? p->s[p->p] : 0;
      p->p++;
      switch (e) {
      case '"': io_buf_byte(&b, '"'); break;
      case '\\': io_buf_byte(&b, '\\'); break;
      case '/': io_buf_byte(&b, '/'); break;
      case 'b': io_buf_byte(&b, '\b'); break;
      case 'f': io_buf_byte(&b, '\f'); break;
      case 'n': io_buf_byte(&b, '\n'); break;
      case 'r': io_buf_byte(&b, '\r'); break;
      case 't': io_buf_byte(&b, '\t'); break;
      case 'u': {
        unsigned cp;
        if (!io_hex4(p, p->p, &cp)) {
          io_jp_fail(p, p->p, "Incorrect hex digit after \\u escape in string.");
          free(b.p);
          return NULL;
        }
        p->p += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          unsigned lo;
          if (p->p + 1 < p->n && p->s[p->p] == '\\' && p->s[p->p + 1] == 'u' && io_hex4(p, p->p + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
            p->p += 6;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          } else {
            io_jp_fail(p, p->p - 1, "The surrogate pair in string is invalid.");
            free(b.p);
            return NULL;
          }
        }
        io_utf8_put(&b, cp);
        break;
      }
      default:
        io_jp_fail(p, esc, "Invalid escape character in string.");
        free(b.p);
        return NULL;
      }
      continue;
    }
    if (c < 0x20) {
      io_jp_fail(p, p->p, "Invalid encoding in string.");
      free(b.p);
      return NULL;
    }
    io_buf_byte(&b, c);
    p->p++;
  }
  (void)start;
  *len = b.n;
  io_buf_byte(&b, 0);
  return (char *)b.p;
}

static io_jn *io_jn_new(int type) {
  io_jn *j = (io_jn *)oc_calloc(1, sizeof *j);
  j->type = type;
  return j;
}

static int io_jp_lit(io_jp *p, const char *lit) {
  size_t i, L = strlen(lit);
  for (i = 0; i < L; i++) {
    if (p->p + i >= p->n || p->s[p->p + i] != lit[i]) {
      io_jp_fail(p, p->p + i, "Invalid value.");
      return 0;
    }
  }
  p->p += L;
  return 1;
}

static io_jn *io_jp_value(io_jp *p, int depth);

static io_jn *io_jp_number(io_jp *p) {
  size_t st = p->p, q = p->p;
  char *tmp;
  double v;
  io_jn *j;
  if (q < p->n && p->s[q] == '-') {
    q++;
    if (q + 7 < p->n + 0 && !strncmp(p->s + q, "Infinity", 8)) {
      p->p = q + 8;
      j = io_jn_new(IO_J_NUM);
      j->num = -INFINITY;
      return j;
    }
  }
  if (q < p->n && p->s[q] == '0') q++;
  else if (q < p->n && p->s[q] >= '1' && p->s[q] <= '9') {
    while (q < p->n && isdigit((unsigned char)p->s[q])) q++;
  } else {
    io_jp_fail(p, q, "Invalid value.");
    return NULL;
  }
  if (q < p->n && p->s[q] == '.') {
    q++;
    if (!(q < p->n && isdigit((unsigned char)p->s[q]))) {
      io_jp_fail(p, q, "Miss fraction part in number.");
      return NULL;
    }
    while (q < p->n && isdigit((unsigned char)p->s[q])) q++;
  }
  if (q < p->n && (p->s[q] == 'e' || p->s[q] == 'E')) {
    q++;
    if (q < p->n && (p->s[q] == '+' || p->s[q] == '-')) q++;
    if (!(q < p->n && isdigit((unsigned char)p->s[q]))) {
      io_jp_fail(p, q, "Miss exponent in number.");
      return NULL;
    }
    while (q < p->n && isdigit((unsigned char)p->s[q])) q++;
  }
  tmp = (char *)oc_malloc(q - st + 1);
  memcpy(tmp, p->s + st, q - st);
  tmp[q - st] = 0;
  v = strtod(tmp, NULL);
  free(tmp);
  if (isinf(v)) {
    io_jp_fail(p, st, "Number too big to be stored in double.");
    return NULL;
  }
  p->p = q;
  j = io_jn_new(IO_J_NUM);
  j->num = v;
  return j;
}

static io_jn *io_jp_value(io_jp *p, int depth) {
  int c;
  io_jn *j;
  io_jp_ws(p);
  if (p->p >= p->n) {
    io_jp_fail(p, p->p, "Invalid value.");
    return NULL;
  }
  c = (unsigned char)p->s[p->p];
  if (depth > 2000) {
    io_jp_fail(p, p->p, "Terminate parsing due to Handler error.");
    return NULL;
  }
  switch (c) {
  case 'n':
    if (!io_jp_lit(p, "null")) return NULL;
    return io_jn_new(IO_J_NULL);
  case 't':
    if (!io_jp_lit(p, "true")) return NULL;
    return io_jn_new(IO_J_TRUE);
  case 'f':
    if (!io_jp_lit(p, "false")) return NULL;
    return io_jn_new(IO_J_FALSE);
  case 'N':
    if (!io_jp_lit(p, "NaN")) return NULL;
    j = io_jn_new(IO_J_NUM);
    j->num = NAN;
    return j;
  case 'I':
    if (!io_jp_lit(p, "Infinity")) return NULL;
    j = io_jn_new(IO_J_NUM);
    j->num = INFINITY;
    return j;
  case '"': {
    size_t L;
    char *s = io_jp_string(p, &L);
    if (!s) return NULL;
    j = io_jn_new(IO_J_STR);
    j->str = s;
    j->slen = L;
    return j;
  }
  case '[': {
    p->p++;
    j = io_jn_new(IO_J_ARR);
    io_jp_ws(p);
    if (p->p < p->n && p->s[p->p] == ']') {
      p->p++;
      return j;
    }
    for (;;) {
      io_jn *k = io_jp_value(p, depth + 1);
      if (!k) {
        io_jn_free(j);
        return NULL;
      }
      io_jn_push(j, k, NULL);
      io_jp_ws(p);
      if (p->p < p->n && p->s[p->p] == ',') {
        p->p++;
        continue;
      }
      if (p->p < p->n && p->s[p->p] == ']') {
        p->p++;
        return j;
      }
      io_jp_fail(p, p->p, "Missing a comma or ']' after an array element.");
      io_jn_free(j);
      return NULL;
    }
  }
  case '{': {
    p->p++;
    j = io_jn_new(IO_J_OBJ);
    io_jp_ws(p);
    if (p->p < p->n && p->s[p->p] == '}') {
      p->p++;
      return j;
    }
    for (;;) {
      char *key;
      size_t L;
      io_jn *k;
      io_jp_ws(p);
      if (!(p->p < p->n && p->s[p->p] == '"')) {
        io_jp_fail(p, p->p, "Missing a name for object member.");
        io_jn_free(j);
        return NULL;
      }
      key = io_jp_string(p, &L);
      if (!key) {
        io_jn_free(j);
        return NULL;
      }
      io_jp_ws(p);
      if (!(p->p < p->n && p->s[p->p] == ':')) {
        io_jp_fail(p, p->p, "Missing a colon after a name of object member.");
        free(key);
        io_jn_free(j);
        return NULL;
      }
      p->p++;
      k = io_jp_value(p, depth + 1);
      if (!k) {
        free(key);
        io_jn_free(j);
        return NULL;
      }
      io_jn_push(j, k, key);
      io_jp_ws(p);
      if (p->p < p->n && p->s[p->p] == ',') {
        p->p++;
        continue;
      }
      if (p->p < p->n && p->s[p->p] == '}') {
        p->p++;
        return j;
      }
      io_jp_fail(p, p->p, "Missing a comma or '}' after an object member.");
      io_jn_free(j);
      return NULL;
    }
  }
  default:
    return io_jp_number(p);
  }
}

/* ================================================================ makeValidName */

static const char *io_keywords[] = {"__FILE__", "__LINE__", "break", "case", "catch", "classdef", "continue", "do", "else", "elseif", "end",
  "end_try_catch", "end_unwind_protect", "endclassdef", "endenumeration", "endevents", "endfor", "endfunction", "endif", "endmethods",
  "endparfor", "endproperties", "endswitch", "endwhile", "enumeration", "events", "for", "function", "global", "if", "methods",
  "otherwise", "parfor", "persistent", "properties", "return", "switch", "try", "until", "unwind_protect", "unwind_protect_cleanup",
  "while", NULL};

static int io_is_keyword(const char *s) {
  int i;
  for (i = 0; io_keywords[i]; i++)
    if (!strcmp(io_keywords[i], s)) return 1;
  return 0;
}

static int io_valid_ident(const char *s) {
  if (!(isalpha((unsigned char)s[0]) || s[0] == '_')) return 0;
  for (s++; *s; s++)
    if (!(isalnum((unsigned char)*s) || *s == '_')) return 0;
  return 1;
}

typedef struct {
  int make_valid;
  int style; /* 0 underscore, 1 delete, 2 hex */
  char *prefix;
} io_mvn;

static char *io_make_valid_name(const char *name, const io_mvn *o) {
  size_t n = strlen(name), i, k = 0;
  char *s, *r;
  int previous = 0, any_non_space = 0;
  if (io_valid_ident(name) && !io_is_keyword(name)) return oc_strdup(name);
  s = (char *)oc_malloc(n * 4 + strlen(o->prefix) * 2 + 16);
  memcpy(s, name, n + 1);
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (any_non_space && previous && isalpha(c)) s[i] = (char)toupper(c);
    previous = isspace((unsigned char)s[i]);
    if (!previous) any_non_space = 1;
  }
  for (i = 0; i < n; i++)
    if (!isspace((unsigned char)s[i])) s[k++] = s[i];
  s[k] = 0;
  if (!s[0]) strcpy(s, o->prefix);
  if (io_is_keyword(s)) {
    char *t = (char *)oc_malloc(strlen(s) + strlen(o->prefix) + 2);
    s[0] = (char)toupper((unsigned char)s[0]);
    sprintf(t, "%s%s", o->prefix, s);
    free(s);
    s = t;
  }
  if (!(isalpha((unsigned char)s[0]) || s[0] == '_')) {
    char *t = (char *)oc_malloc(strlen(s) + strlen(o->prefix) + 2);
    sprintf(t, "%s%s", o->prefix, s);
    free(s);
    s = t;
  }
  n = strlen(s);
  r = (char *)oc_malloc(n * 4 + 8);
  k = 0;
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    int ok = (c < 128 && isalnum(c)) || c == '_';
    if (ok) r[k++] = (char)c;
    else if (o->style == 0) r[k++] = '_';
    else if (o->style == 2) k += (size_t)sprintf(r + k, "0x%02X", (unsigned)(signed char)c & 0xFFFFFFFFu);
  }
  r[k] = 0;
  free(s);
  return r;
}

/* ================================================================ converter */

static OV *io_jd_value(const io_jn *j, const io_mvn *mo);

static OV *io_jd_object(const io_jn *j, const io_mvn *mo) {
  OV *s = oc_struct_new(1, 1);
  int i;
  for (i = 0; i < j->n; i++) {
    char *nm = mo->make_valid ? io_make_valid_name(j->keys[i], mo) : oc_strdup(j->keys[i]);
    oc_struct_set(s, 0, nm, io_jd_value(j->kids[i], mo));
    free(nm);
  }
  return s;
}

static OV *io_jd_cell_col(const io_jn *j, const io_mvn *mo) {
  OV *c = oc_cell_new(j->n, 1);
  int i;
  for (i = 0; i < j->n; i++) {
    oc_unref(c->cell[i]);
    c->cell[i] = io_jd_value(j->kids[i], mo);
  }
  return c;
}

static OV *io_jd_array(const io_jn *j, const io_mvn *mo) {
  int i, allnum = 1, anynum = 0, allbool = 1, allstr = 1, allobj = 1, allarr = 1;
  if (j->n == 0) return oc_alloc(OC_DOUBLE, 0, 0);
  for (i = 0; i < j->n; i++) {
    int t = j->kids[i]->type;
    if (t != IO_J_NUM && t != IO_J_NULL) allnum = 0;
    if (t == IO_J_NUM) anynum = 1;
    if (t != IO_J_TRUE && t != IO_J_FALSE) allbool = 0;
    if (t != IO_J_STR) allstr = 0;
    if (t != IO_J_OBJ) allobj = 0;
    if (t != IO_J_ARR) allarr = 0;
  }
  (void)anynum;
  if (allnum) {
    OV *r = oc_alloc(OC_DOUBLE, j->n, 1);
    for (i = 0; i < j->n; i++) r->re[i] = j->kids[i]->type == IO_J_NUM ? j->kids[i]->num : NAN;
    return r;
  }
  if (allbool) {
    OV *r = oc_alloc(OC_LOGICAL, j->n, 1);
    for (i = 0; i < j->n; i++) r->re[i] = j->kids[i]->type == IO_J_TRUE;
    return r;
  }
  if (allstr) return io_jd_cell_col(j, mo);
  if (allobj) {
    int same = 1, f;
    for (i = 1; i < j->n && same; i++) {
      if (j->kids[i]->n != j->kids[0]->n) same = 0;
      else
        for (f = 0; f < j->kids[0]->n; f++)
          if (strcmp(j->kids[i]->keys[f], j->kids[0]->keys[f])) same = 0;
    }
    if (same) {
      OV *sa = oc_struct_new(j->n, 1);
      oc_idx e;
      /* decode each object to learn the (valid) field names, then place them */
      for (e = 0; e < j->n; e++) {
        OV *o = io_jd_object(j->kids[e], mo);
        int q;
        for (q = 0; q < o->nf; q++) {
          if (oc_struct_findfield(sa, o->fn[q]) < 0) oc_struct_addfield(sa, o->fn[q]);
          oc_struct_set(sa, e, o->fn[q], oc_ref(o->sv[q]));
        }
        oc_unref(o);
      }
      return sa;
    }
    return io_jd_cell_col(j, mo);
  }
  if (allarr) {
    OV **sub = (OV **)oc_malloc(sizeof(OV *) * (size_t)j->n);
    int ok = 1, nsd = 0;
    oc_idx sd[OC_MAXDIMS], ndims0 = 0;
    for (i = 0; i < j->n; i++) sub[i] = io_jd_value(j->kids[i], mo);
    for (i = 0; i < j->n && ok; i++) {
      oc_idx d[OC_MAXDIMS];
      int nd;
      if (!(sub[i]->cls == OC_DOUBLE || sub[i]->cls == OC_LOGICAL) || oc_numel(sub[i]) == 0) {
        ok = 0;
        break;
      }
      if (sub[i]->cls != sub[0]->cls) {
        ok = 0;
        break;
      }
      nd = oc_get_dims(sub[i], d);
      while (nd > 2 && d[nd - 1] == 1) nd--;
      if (i == 0) {
        int q;
        for (q = 0; q < nd; q++) sd[q] = d[q];
        ndims0 = nd;
      } else {
        int q;
        if (nd != ndims0) ok = 0;
        else
          for (q = 0; q < nd; q++)
            if (d[q] != sd[q]) ok = 0;
      }
    }
    if (ok) {
      /* strip trailing singleton dim of each sub-array */
      oc_idx dims[OC_MAXDIMS];
      int nd, q;
      oc_idx m = oc_numel(sub[0]), e, t;
      OV *r;
      nsd = (int)ndims0;
      if (nsd == 2 && sd[1] == 1) nsd = 1;
      dims[0] = j->n;
      for (q = 0; q < nsd; q++) dims[q + 1] = sd[q];
      nd = nsd + 1;
      if (nd < 2) {
        dims[1] = 1;
        nd = 2;
      }
      r = oc_alloc_nd(sub[0]->cls, nd, dims);
      for (e = 0; e < j->n; e++)
        for (t = 0; t < m; t++) r->re[e + (oc_idx)j->n * t] = sub[e]->re[t];
      for (i = 0; i < j->n; i++) oc_unref(sub[i]);
      free(sub);
      return r;
    }
    {
      OV *c = oc_cell_new(j->n, 1);
      for (i = 0; i < j->n; i++) {
        oc_unref(c->cell[i]);
        c->cell[i] = sub[i];
      }
      free(sub);
      return c;
    }
  }
  return io_jd_cell_col(j, mo);
}

static OV *io_jd_value(const io_jn *j, const io_mvn *mo) {
  switch (j->type) {
  case IO_J_NULL: return oc_alloc(OC_DOUBLE, 0, 0);
  case IO_J_TRUE: return oc_logical(1);
  case IO_J_FALSE: return oc_logical(0);
  case IO_J_NUM: return oc_scalar(j->num);
  case IO_J_STR: return j->slen ? oc_strn(j->str, j->slen) : oc_alloc(OC_CHAR, 0, 0);
  case IO_J_OBJ: return io_jd_object(j, mo);
  default: return io_jd_array(j, mo);
  }
}

OCB(jsondecode) {
  char *txt;
  io_jp p;
  io_jn *root;
  io_mvn mo;
  int i;
  OV *r;
  OC_BI_PROLOGUE;
  if (nin < 1 || (nin % 2) == 0) io_usage_error("jsondecode");
  if (in[0]->cls != OC_CHAR) oc_error("jsondecode: JSON_TXT must be a character string");
  mo.make_valid = 1;
  mo.style = 0;
  mo.prefix = oc_strdup("x");
  for (i = 1; i < nin; i += 2) {
    char *key = in[i]->cls == OC_CHAR ? oc_to_cstr(in[i]) : oc_strdup("");
    OV *val = in[i + 1];
    if (!io_stricmp(key, "makeValidName")) {
      if (val->cls == OC_CHAR || oc_numel(val) != 1) {
        free(key);
        oc_error("jsondecode: 'makeValidName' value must be a bool");
      }
      mo.make_valid = val->re[0] != 0;
    } else if (!io_stricmp(key, "ReplacementStyle")) {
      char *vs = val->cls == OC_CHAR ? oc_to_cstr(val) : oc_strdup("");
      if (!io_stricmp(vs, "underscore")) mo.style = 0;
      else if (!io_stricmp(vs, "delete")) mo.style = 1;
      else if (!io_stricmp(vs, "hex")) mo.style = 2;
      else {
        free(key);
        oc_error("makeValidName: invalid 'ReplacementStyle' value '%s'", vs);
      }
      free(vs);
    } else if (!io_stricmp(key, "Prefix")) {
      char *vs = val->cls == OC_CHAR ? oc_to_cstr(val) : oc_strdup("");
      if (!io_valid_ident(vs) || io_is_keyword(vs)) {
        free(key);
        oc_error("makeValidName: invalid 'Prefix' value '%s'", vs);
      }
      free(mo.prefix);
      mo.prefix = vs;
    } else {
      char m[300];
      snprintf(m, sizeof m, "makeValidName: unknown property '%s'", key);
      free(key);
      oc_error("%s", m);
    }
    free(key);
  }
  txt = oc_to_cstr(in[0]);
  memset(&p, 0, sizeof p);
  p.s = txt;
  p.n = strlen(txt);
  io_jp_ws(&p);
  if (p.p >= p.n) {
    io_jp_fail(&p, p.p, "The document is empty.");
    root = NULL;
  } else {
    root = io_jp_value(&p, 0);
    if (root) {
      io_jp_ws(&p);
      if (p.p < p.n) {
        io_jp_fail(&p, p.p, "The document root must not be followed by other values.");
        io_jn_free(root);
        root = NULL;
      }
    }
  }
  if (!root) {
    char m[300];
    snprintf(m, sizeof m, "%s", p.err);
    free(txt);
    free(mo.prefix);
    oc_error("jsondecode: %s", m);
  }
  r = io_jd_value(root, &mo);
  io_jn_free(root);
  free(txt);
  free(mo.prefix);
  out[0] = r;
}
