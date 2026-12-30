/*
 * io_textscan.c - textscan, strread, textread (the commonly used subset of the GNU Octave semantics:
 * %f %n %d %u %s %q %c %[..] with * and width, literals, Delimiter, Whitespace, HeaderLines,
 * CommentStyle, EndOfLine, CollectOutput, EmptyValue, TreatAsEmpty, MultipleDelimsAsOne,
 * ReturnOnError, repeat count).
 * Part of octrt_io.c (included, not compiled on its own).
 */

enum { IO_TS_NUM, IO_TS_STR, IO_TS_QSTR, IO_TS_CHARS, IO_TS_LIT, IO_TS_SET };

typedef struct {
  int kind;
  int cls;    /* numeric class for IO_TS_NUM */
  int skip;
  int width;  /* 0 = none */
  char *lit;  /* literal text / character set */
  int neg;    /* negated set */
} io_tsi;

typedef struct {
  double *v;
  char **sv;
  size_t n, cap;
} io_tscol;

typedef struct {
  io_tsi *it;
  int nit;
  const char *s;
  size_t n, p;
  char **delims;
  int ndelim;
  char *ws;
  char **tae;
  int ntae;
  double emptyval;
  int multi, explicit_delim, ret_on_err, collect;
  char **cmt;      /* comment: open, optional close */
  int ncmt;
  int strread;     /* strread defaults: eol is whitespace */
} io_ts;

static void io_ts_free(io_ts *t) {
  int i;
  for (i = 0; i < t->nit; i++) free(t->it[i].lit);
  free(t->it);
  for (i = 0; i < t->ndelim; i++) free(t->delims[i]);
  free(t->delims);
  for (i = 0; i < t->ntae; i++) free(t->tae[i]);
  free(t->tae);
  for (i = 0; i < t->ncmt; i++) free(t->cmt[i]);
  free(t->cmt);
  free(t->ws);
}

static void io_ts_additem(io_ts *t, io_tsi it) {
  t->it = (io_tsi *)oc_realloc(t->it, sizeof(io_tsi) * (size_t)(t->nit + 1));
  t->it[t->nit++] = it;
}

/* parse a format string into items; returns number of non-skipped conversions */
static int io_ts_parse_format(io_ts *t, const char *f, const char *fname) {
  int nconv = 0, any = 0;
  while (*f) {
    io_tsi it;
    memset(&it, 0, sizeof it);
    if (isspace((unsigned char)*f)) {
      f++;
      continue;
    }
    if (*f != '%') {
      /* literal up to whitespace or '%' */
      const char *q = f;
      size_t L;
      while (*q && *q != '%' && !isspace((unsigned char)*q)) q++;
      L = (size_t)(q - f);
      it.kind = IO_TS_LIT;
      it.lit = (char *)oc_malloc(L + 1);
      memcpy(it.lit, f, L);
      it.lit[L] = 0;
      io_ts_additem(t, it);
      f = q;
      continue;
    }
    f++;
    if (*f == '*') {
      it.skip = 1;
      f++;
    }
    while (isdigit((unsigned char)*f)) it.width = it.width * 10 + (*f++ - '0');
    if (*f == '.') {
      f++;
      while (isdigit((unsigned char)*f)) f++;
    }
    switch (*f) {
    case 'f':
    case 'n': {
      it.kind = IO_TS_NUM;
      it.cls = OC_DOUBLE;
      f++;
      if (f[0] == '3' && f[1] == '2') {
        it.cls = OC_SINGLE;
        f += 2;
      } else if (f[0] == '6' && f[1] == '4') f += 2;
      break;
    }
    case 'd':
    case 'u': {
      int uns = *f == 'u';
      f++;
      it.kind = IO_TS_NUM;
      it.cls = uns ? OC_UINT32 : OC_INT32;
      if (f[0] == '8') {
        it.cls = uns ? OC_UINT8 : OC_INT8;
        f++;
      } else if (f[0] == '1' && f[1] == '6') {
        it.cls = uns ? OC_UINT16 : OC_INT16;
        f += 2;
      } else if (f[0] == '3' && f[1] == '2') f += 2;
      else if (f[0] == '6' && f[1] == '4') {
        it.cls = uns ? OC_UINT64 : OC_INT64;
        f += 2;
      }
      break;
    }
    case 's': it.kind = IO_TS_STR; f++; break;
    case 'q': it.kind = IO_TS_QSTR; f++; break;
    case 'c': it.kind = IO_TS_CHARS; f++; break;
    case '[': {
      const char *q = f + 1;
      size_t L;
      it.kind = IO_TS_SET;
      if (*q == '^') {
        it.neg = 1;
        q++;
      }
      f = q;
      if (*q == ']') q++;
      while (*q && *q != ']') q++;
      if (!*q) oc_error("%s: unterminated [ in format string", fname);
      L = (size_t)(q - f);
      it.lit = (char *)oc_malloc(L + 1);
      memcpy(it.lit, f, L);
      it.lit[L] = 0;
      f = q + 1;
      break;
    }
    default:
      oc_error("%s: invalid format specifier", fname);
    }
    if (!it.skip) nconv++;
    any |= it.kind != IO_TS_LIT;
    io_ts_additem(t, it);
  }
  if (!any) oc_error("%s: no valid format conversion specifiers%s", fname, strcmp(fname, "textscan") ? " found" : "");
  return nconv;
}

static size_t io_ts_eol(const io_ts *t, size_t p) {
  if (p >= t->n) return 0;
  if (t->s[p] == '\r') return (p + 1 < t->n && t->s[p + 1] == '\n') ? 2 : 1;
  if (t->s[p] == '\n') return 1;
  return 0;
}

static size_t io_ts_delim(const io_ts *t, size_t p) {
  int i;
  size_t best = 0;
  for (i = 0; i < t->ndelim; i++) {
    size_t L = strlen(t->delims[i]);
    if (L && p + L <= t->n && !memcmp(t->s + p, t->delims[i], L) && L > best) best = L;
  }
  return best;
}

/* skip whitespace, comments and (optionally) line ends */
static void io_ts_skipws(io_ts *t, int eol) {
  for (;;) {
    size_t e;
    int i, hit = 0;
    if (t->p >= t->n) return;
    if (t->explicit_delim && io_ts_delim(t, t->p) && !strchr(t->ws, t->s[t->p])) return;
    if (strchr(t->ws, t->s[t->p]) && t->s[t->p]) {
      t->p++;
      continue;
    }
    if ((e = io_ts_eol(t, t->p)) != 0 && eol) {
      t->p += e;
      continue;
    }
    for (i = 0; i < t->ncmt; i += 2) {
      size_t L = strlen(t->cmt[i]);
      if (L && t->p + L <= t->n && !memcmp(t->s + t->p, t->cmt[i], L)) {
        if (i + 1 < t->ncmt && t->cmt[i + 1] && t->cmt[i + 1][0]) {
          size_t C = strlen(t->cmt[i + 1]);
          t->p += L;
          while (t->p < t->n && !(t->p + C <= t->n && !memcmp(t->s + t->p, t->cmt[i + 1], C))) t->p++;
          if (t->p < t->n) t->p += C;
        } else {
          t->p += L;
          while (t->p < t->n && !io_ts_eol(t, t->p)) t->p++;
        }
        hit = 1;
        break;
      }
    }
    if (hit) continue;
    return;
  }
}

static int io_ts_at_sep(const io_ts *t) {
  if (t->p >= t->n) return 1;
  if (io_ts_eol(t, t->p)) return 1;
  if (t->explicit_delim && io_ts_delim(t, t->p)) return 1;
  return 0;
}

static void io_ts_after(io_ts *t) {
  io_ts_skipws(t, 0);
  if (t->explicit_delim) {
    size_t d = io_ts_delim(t, t->p);
    if (d) {
      t->p += d;
      if (t->multi)
        for (;;) {
          io_ts_skipws(t, 0);
          d = io_ts_delim(t, t->p);
          if (!d) break;
          t->p += d;
        }
    } else {
      size_t e = io_ts_eol(t, t->p);
      if (e) t->p += e;
    }
  }
}

static void io_ts_col_push(io_tscol *c, double v, char *s) {
  if (c->n == c->cap) {
    c->cap = c->cap ? c->cap * 2 : 16;
    if (s) c->sv = (char **)oc_realloc(c->sv, sizeof(char *) * c->cap);
    else c->v = (double *)oc_realloc(c->v, sizeof(double) * c->cap);
  }
  if (s) c->sv[c->n++] = s;
  else c->v[c->n++] = v;
}

/* reads the next field's text boundary for strings; returns malloc'd string */
static char *io_ts_read_str(io_ts *t, int width, int quoted) {
  size_t st = t->p, q;
  io_buf b = {0, 0, 0};
  if (quoted && t->p < t->n && t->s[t->p] == '"') {
    t->p++;
    while (t->p < t->n) {
      if (t->s[t->p] == '"') {
        if (t->p + 1 < t->n && t->s[t->p + 1] == '"') {
          io_buf_byte(&b, '"');
          t->p += 2;
          continue;
        }
        t->p++;
        break;
      }
      io_buf_byte(&b, (unsigned char)t->s[t->p++]);
    }
    io_buf_byte(&b, 0);
    return (char *)b.p;
  }
  q = st;
  while (q < t->n) {
    unsigned char c = (unsigned char)t->s[q];
    if (width && (int)(q - st) >= width) break;
    if (io_ts_eol(t, q)) break;
    if (t->explicit_delim) {
      if (io_ts_delim(t, q)) break;
    } else if (strchr(t->ws, c) && c) break;
    q++;
  }
  /* trim trailing whitespace inside a delimited field */
  {
    size_t e = q;
    while (e > st && strchr(t->ws, t->s[e - 1]) && t->s[e - 1]) e--;
    io_buf_put(&b, t->s + st, e - st);
  }
  t->p = q;
  io_buf_byte(&b, 0);
  return (char *)b.p;
}

static int io_ts_is_tae(const io_ts *t, const char *tok, size_t L) {
  int i;
  for (i = 0; i < t->ntae; i++)
    if (strlen(t->tae[i]) == L && !strncmp(t->tae[i], tok, L)) return 1;
  return 0;
}

/* returns 1 when a numeric value was read into *v */
static int io_ts_read_num(io_ts *t, int width, double *v) {
  const char *st = t->s + t->p;
  size_t avail = t->n - t->p, L = 0;
  char *tmp, *end;
  if (io_ts_at_sep(t)) {
    if (t->p >= t->n) return 0;
    *v = t->emptyval; /* empty field */
    return 1;
  }
  /* token candidates for TreatAsEmpty */
  {
    size_t q = 0;
    while (q < avail && !io_ts_eol(t, t->p + q) && !(t->explicit_delim ? io_ts_delim(t, t->p + q) != 0 : (strchr(t->ws, st[q]) != NULL && st[q]))) q++;
    if (t->ntae && io_ts_is_tae(t, st, q)) {
      t->p += q;
      *v = t->emptyval;
      return 1;
    }
  }
  if (width && (size_t)width < avail) avail = (size_t)width;
  tmp = (char *)oc_malloc(avail + 1);
  memcpy(tmp, st, avail);
  tmp[avail] = 0;
  if ((tmp[0] == '0' && (tmp[1] == 'x' || tmp[1] == 'X'))) {
    free(tmp);
    return -1;
  }
  *v = strtod(tmp, &end);
  L = (size_t)(end - tmp);
  /* strtod accepts "infinity"/"nan(...)"; fine. Reject plain hex floats handled above. */
  if (L == 0) {
    /* NA / NaN spellings */
    free(tmp);
    return -1;
  }
  t->p += L;
  free(tmp);
  return 1;
}

static void io_ts_cols_free(io_tscol *cols, int nc) {
  int i;
  for (i = 0; i < nc; i++) {
    size_t k;
    free(cols[i].v);
    if (cols[i].sv) {
      for (k = 0; k < cols[i].n; k++) free(cols[i].sv[k]);
      free(cols[i].sv);
    }
  }
  free(cols);
}

/* runs the scan; returns the number of output columns, columns in *colsp */
static int io_ts_run(io_ts *t, double repeat, io_tscol **colsp, int *colitem, const char *fname) {
  int nc = 0, i, k;
  io_tscol *cols;
  double cycles = 0;
  for (i = 0; i < t->nit; i++)
    if (!t->it[i].skip && t->it[i].kind != IO_TS_LIT) nc++;
  cols = (io_tscol *)oc_calloc((size_t)(nc ? nc : 1), sizeof(io_tscol));
  for (i = 0, k = 0; i < t->nit; i++)
    if (!t->it[i].skip && t->it[i].kind != IO_TS_LIT) colitem[k++] = i;
  for (;;) {
    int ci = 0;
    size_t start;
    if (cycles >= repeat) break;
    io_ts_skipws(t, 1);
    if (t->p >= t->n) break;
    start = t->p;
    for (i = 0; i < t->nit; i++) {
      io_tsi *it = &t->it[i];
      int ok = 1;
      if (i > 0 || 1) io_ts_skipws(t, !t->explicit_delim || i == 0);
      if (t->p >= t->n && it->kind != IO_TS_LIT) {
        if (!(t->explicit_delim && i > 0 && 0)) goto done;
      }
      if (it->kind == IO_TS_LIT) {
        size_t L = strlen(it->lit);
        if (t->p + L <= t->n && !memcmp(t->s + t->p, it->lit, L)) t->p += L;
        else goto done;
        continue;
      }
      if (it->kind == IO_TS_NUM) {
        double v = 0;
        int r = io_ts_read_num(t, it->width, &v);
        if (r <= 0) {
          if (r < 0 && !t->ret_on_err)
            oc_error("%s: Read error in field %d of row %d", fname, i + 1, (int)cycles + 1);
          goto done;
        }
        if (!it->skip) io_ts_col_push(&cols[ci++], v, NULL);
      } else if (it->kind == IO_TS_CHARS) {
        size_t w = it->width ? (size_t)it->width : 1;
        char *s;
        if (t->p + w > t->n) w = t->n - t->p;
        s = (char *)oc_malloc(w + 1);
        memcpy(s, t->s + t->p, w);
        s[w] = 0;
        t->p += w;
        if (!it->skip) io_ts_col_push(&cols[ci++], 0, s);
        else free(s);
        continue;
      } else if (it->kind == IO_TS_SET) {
        size_t st = t->p;
        io_buf b = {0, 0, 0};
        while (t->p < t->n) {
          int in = 0;
          const char *q;
          for (q = it->lit; *q; q++) {
            if (q[1] == '-' && q[2] && q[2] != ']') {
              if ((unsigned char)t->s[t->p] >= (unsigned char)q[0] && (unsigned char)t->s[t->p] <= (unsigned char)q[2]) in = 1;
              q += 2;
            } else if (*q == t->s[t->p]) in = 1;
          }
          if (in == it->neg) break;
          if (it->width && (int)(t->p - st) >= it->width) break;
          io_buf_byte(&b, (unsigned char)t->s[t->p++]);
        }
        io_buf_byte(&b, 0);
        if (!it->skip) io_ts_col_push(&cols[ci++], 0, (char *)b.p);
        else free(b.p);
        continue;
      } else {
        char *s = io_ts_read_str(t, it->width, it->kind == IO_TS_QSTR);
        if (!it->skip) io_ts_col_push(&cols[ci++], 0, s);
        else free(s);
      }
      (void)ok;
      io_ts_after(t);
    }
    cycles++;
    if (t->p == start) break; /* nothing fits: it would go on for ever */
  }
done:
  *colsp = cols;
  return nc;
}

static OV *io_ts_col_value(io_ts *t, const io_tscol *c, int item) {
  if (t->it[item].kind == OC_DOUBLE && 0) return NULL;
  if (t->it[item].kind == IO_TS_NUM) {
    OV *v = oc_alloc(OC_DOUBLE, (oc_idx)c->n, c->n ? 1 : 1);
    size_t k;
    if (c->n == 0) {
      v = oc_alloc(OC_DOUBLE, 0, 1);
    } else
      for (k = 0; k < c->n; k++) v->re[k] = c->v[k];
    if (t->it[item].cls != OC_DOUBLE) {
      OV *cv = oc_convert(v, t->it[item].cls);
      oc_unref(v);
      v = cv;
    }
    return v;
  } else {
    OV *cell = oc_cell_new((oc_idx)c->n, 1);
    size_t k;
    for (k = 0; k < c->n; k++) {
      oc_unref(cell->cell[k]);
      cell->cell[k] = *c->sv[k] ? oc_str(c->sv[k]) : oc_alloc(OC_CHAR, 0, 0);
    }
    return cell;
  }
}

/* shared option parsing for textscan / strread; i is the index of the first option name */
static void io_ts_options(io_ts *t, int nin, OV **in, int i, const char *fname, int *headerlines, char **eolopt) {
  for (; i + 1 < nin; i += 2) {
    char *key;
    OV *val = in[i + 1];
    if (in[i]->cls != OC_CHAR) oc_error("%s: PARAM must be a string", fname);
    key = oc_to_cstr(in[i]);
    if (!io_stricmp(key, "delimiter")) {
      int k;
      for (k = 0; k < t->ndelim; k++) free(t->delims[k]);
      free(t->delims);
      t->delims = NULL;
      t->ndelim = 0;
      if (val->cls == OC_CELL) {
        for (k = 0; k < (int)oc_numel(val); k++) {
          char *s = oc_to_cstr(val->cell[k]);
          size_t L;
          char *e = oc_do_escapes(s, strlen(s), &L);
          free(s);
          t->delims = (char **)oc_realloc(t->delims, sizeof(char *) * (size_t)(t->ndelim + 1));
          t->delims[t->ndelim++] = e;
        }
      } else {
        char *s = oc_to_cstr(val);
        size_t L;
        char *e = oc_do_escapes(s, strlen(s), &L);
        /* a char vector holds one delimiter per character */
        size_t q;
        free(s);
        for (q = 0; q < L; q++) {
          char *one = (char *)oc_malloc(2);
          one[0] = e[q];
          one[1] = 0;
          t->delims = (char **)oc_realloc(t->delims, sizeof(char *) * (size_t)(t->ndelim + 1));
          t->delims[t->ndelim++] = one;
        }
        free(e);
      }
      t->explicit_delim = t->ndelim > 0;
    } else if (!io_stricmp(key, "whitespace")) {
      char *s = oc_to_cstr(val);
      size_t L;
      free(t->ws);
      t->ws = oc_do_escapes(s, strlen(s), &L);
      free(s);
    } else if (!io_stricmp(key, "headerlines")) {
      *headerlines = (int)oc_to_double(val, fname);
    } else if (!io_stricmp(key, "commentstyle")) {
      int k;
      for (k = 0; k < t->ncmt; k++) free(t->cmt[k]);
      free(t->cmt);
      t->cmt = NULL;
      t->ncmt = 0;
      if (val->cls == OC_CELL) {
        for (k = 0; k < (int)oc_numel(val); k++) {
          t->cmt = (char **)oc_realloc(t->cmt, sizeof(char *) * (size_t)(t->ncmt + 1));
          t->cmt[t->ncmt++] = oc_to_cstr(val->cell[k]);
        }
        if (t->ncmt == 1) {
          t->cmt = (char **)oc_realloc(t->cmt, sizeof(char *) * 2);
          t->cmt[t->ncmt++] = oc_strdup("");
        }
      } else {
        t->cmt = (char **)oc_malloc(sizeof(char *) * 2);
        t->cmt[0] = oc_to_cstr(val);
        t->cmt[1] = oc_strdup("");
        t->ncmt = 2;
      }
    } else if (!io_stricmp(key, "collectoutput")) {
      t->collect = oc_istrue(val);
    } else if (!io_stricmp(key, "emptyvalue")) {
      t->emptyval = oc_to_double(val, fname);
    } else if (!io_stricmp(key, "treatasempty")) {
      int k;
      if (val->cls == OC_CELL) {
        for (k = 0; k < (int)oc_numel(val); k++) {
          t->tae = (char **)oc_realloc(t->tae, sizeof(char *) * (size_t)(t->ntae + 1));
          t->tae[t->ntae++] = oc_to_cstr(val->cell[k]);
        }
      } else {
        t->tae = (char **)oc_realloc(t->tae, sizeof(char *) * (size_t)(t->ntae + 1));
        t->tae[t->ntae++] = oc_to_cstr(val);
      }
    } else if (!io_stricmp(key, "multipledelimsasone")) {
      t->multi = oc_istrue(val);
    } else if (!io_stricmp(key, "returnonerror")) {
      t->ret_on_err = oc_istrue(val);
    } else if (!io_stricmp(key, "endofline") || !io_stricmp(key, "bufsize") || !io_stricmp(key, "expchars") || !io_stricmp(key, "texttype")) {
      (void)eolopt;
    } else {
      char m[300];
      snprintf(m, sizeof m, "%s: unrecognized option '%s'", fname, key);
      free(key);
      oc_error("%s", m);
    }
    free(key);
  }
}

static void io_ts_init(io_ts *t) {
  memset(t, 0, sizeof *t);
  t->ws = oc_strdup(" \b\t");
  t->emptyval = NAN;
  t->ret_on_err = 1;
}

static void io_ts_skip_header(io_ts *t, int lines) {
  while (lines-- > 0 && t->p < t->n) {
    while (t->p < t->n && !io_ts_eol(t, t->p)) t->p++;
    t->p += io_ts_eol(t, t->p);
  }
}

static char *io_ts_default_format(const io_ts *t, const char *text) {
  /* number of numeric columns on the first non-empty line */
  io_ts tmp = *t;
  size_t i = 0;
  int cols = 0, k;
  char *f;
  tmp.s = text;
  tmp.n = strlen(text);
  tmp.p = 0;
  io_ts_skipws(&tmp, 1);
  while (tmp.p < tmp.n && !io_ts_eol(&tmp, tmp.p)) {
    double v;
    if (io_ts_read_num(&tmp, 0, &v) <= 0) break;
    cols++;
    io_ts_after(&tmp);
    io_ts_skipws(&tmp, 0);
  }
  (void)i;
  if (cols < 1) cols = 1;
  f = (char *)oc_malloc((size_t)cols * 3 + 1);
  f[0] = 0;
  for (k = 0; k < cols; k++) strcat(f, "%f");
  return f;
}

OCB(textscan) {
  io_ts t;
  char *text = NULL, *fmt = NULL;
  int headerlines = 0, optstart = 2, i, nc, *colitem, nconv;
  double repeat = INFINITY;
  io_tscol *cols;
  OV *res;
  FILE *fp = NULL;
  long fstart = 0;
  OC_BI_PROLOGUE;
  io_nargchk("textscan", nin, 1, -1);
  io_ts_init(&t);
  if (in[0]->cls == OC_CHAR) {
    text = oc_to_cstr(in[0]);
  } else if (in[0]->cls != OC_CELL && in[0]->cls != OC_STRUCT && in[0]->cls != OC_FUNC && oc_numel(in[0]) == 1) {
    io_buf b = {0, 0, 0};
    unsigned char tmp[4096];
    size_t got;
    if ((int)in[0]->re[0] >= 3) {
      fp = oc_fid_file((int)in[0]->re[0]);
      if (!fp) oc_error("textscan: invalid stream number = %d", (int)in[0]->re[0]);
      fstart = ftell(fp);
      while ((got = fread(tmp, 1, sizeof tmp, fp)) > 0) io_buf_put(&b, tmp, got);
    }
    io_buf_byte(&b, 0);
    text = (char *)b.p;
  } else
    oc_error("textscan: first argument must be a file id or a string");
  if (nin >= 2 && in[1]->cls == OC_CHAR) fmt = oc_to_cstr(in[1]);
  else if (nin >= 2 && oc_numel(in[1]) == 0) fmt = oc_strdup("");
  else if (nin >= 2) oc_error("textscan: FORMAT must be a string");
  else {
    fmt = oc_strdup("");
    optstart = 1;
  }
  if (nin > optstart && in[optstart]->cls != OC_CHAR) {
    repeat = oc_to_double(in[optstart], "textscan");
    if (repeat < 0) repeat = INFINITY;
    optstart++;
  }
  io_ts_options(&t, nin, in, optstart, "textscan", &headerlines, NULL);
  t.s = text;
  t.n = strlen(text);
  t.p = 0;
  io_ts_skip_header(&t, headerlines);
  if (!fmt[0]) {
    free(fmt);
    fmt = io_ts_default_format(&t, text + t.p);
  }
  nconv = io_ts_parse_format(&t, fmt, "textscan");
  colitem = (int *)oc_malloc(sizeof(int) * (size_t)(nconv + 1));
  nc = io_ts_run(&t, repeat, &cols, colitem, "textscan");
  {
    OV **vals = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nc ? nc : 1));
    int ncv = 0;
    for (i = 0; i < nc; i++) vals[i] = io_ts_col_value(&t, &cols[i], colitem[i]);
    ncv = nc;
    if (t.collect) {
      /* merge adjacent columns of the same numeric class with equal length */
      OV **merged = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nc ? nc : 1));
      int nm = 0;
      i = 0;
      while (i < ncv) {
        int j = i + 1;
        OV *a = vals[i];
        if (a->cls != OC_CELL) {
          while (j < ncv && vals[j]->cls == a->cls && vals[j]->r == a->r) j++;
        } else {
          while (j < ncv && vals[j]->cls == OC_CELL && vals[j]->r == a->r) j++;
        }
        if (j - i > 1) {
          OV *m = a->cls == OC_CELL ? oc_cell_new(a->r, j - i) : oc_alloc((oc_class)a->cls, a->r, j - i);
          int q;
          oc_idx e;
          for (q = i; q < j; q++)
            for (e = 0; e < a->r; e++) {
              if (a->cls == OC_CELL) {
                oc_unref(m->cell[(q - i) * a->r + e]);
                m->cell[(q - i) * a->r + e] = oc_ref(vals[q]->cell[e]);
              } else m->re[(q - i) * a->r + e] = vals[q]->re[e];
            }
          for (q = i; q < j; q++) oc_unref(vals[q]);
          merged[nm++] = m;
        } else
          merged[nm++] = a;
        i = j;
      }
      free(vals);
      vals = merged;
      ncv = nm;
    }
    res = oc_cell_new(1, ncv);
    for (i = 0; i < ncv; i++) {
      oc_unref(res->cell[i]);
      res->cell[i] = vals[i];
    }
    free(vals);
  }
  out[0] = res;
  if (nout > 1) out[1] = oc_scalar((double)t.p);
  if (nout > 2) out[2] = oc_alloc(OC_CHAR, 0, 0);
  if (fp) fseek(fp, fstart + (long)t.p, SEEK_SET);
  io_ts_cols_free(cols, nc);
  free(colitem);
  io_ts_free(&t);
  free(fmt);
  free(text);
}

static int io_strread_warned;

/* strread / textread share the same engine; outputs are the converted columns */
static void io_strread_common(const char *fname, char *text, int nin, OV **in, int first_opt, int nout, OV **out) {
  io_ts t;
  char *fmt = NULL;
  int headerlines = 0, optstart = first_opt, i, nc, *colitem, nconv;
  double repeat = INFINITY;
  io_tscol *cols;
  io_ts_init(&t);
  free(t.ws);
  t.ws = oc_strdup(" \b\r\n\t");
  t.strread = 1;
  if (nin > first_opt && in[first_opt]->cls == OC_CHAR) {
    fmt = oc_to_cstr(in[first_opt]);
    optstart = first_opt + 1;
  } else if (nin > first_opt && oc_numel(in[first_opt]) == 0) {
    fmt = oc_strdup("");
    optstart = first_opt + 1;
  } else
    fmt = oc_strdup("%f");
  if (!fmt[0]) {
    free(fmt);
    fmt = oc_strdup("%f");
  }
  if (nin > optstart && in[optstart]->cls != OC_CHAR) {
    repeat = oc_to_double(in[optstart], fname);
    if (repeat < 0) repeat = INFINITY;
    optstart++;
  }
  io_ts_options(&t, nin, in, optstart, fname, &headerlines, NULL);
  t.s = text;
  t.n = strlen(text);
  t.p = 0;
  io_ts_skip_header(&t, headerlines);
  nconv = io_ts_parse_format(&t, fmt, fname);
  colitem = (int *)oc_malloc(sizeof(int) * (size_t)(nconv + 1));
  nc = io_ts_run(&t, repeat, &cols, colitem, fname);
  for (i = 0; i < nc && i < (nout > 1 ? nout : 1); i++) {
    OV *v = io_ts_col_value(&t, &cols[i], colitem[i]);
    if (v->cls == OC_DOUBLE && v->r == 0) {
      oc_unref(v);
      v = oc_alloc(OC_DOUBLE, 0, 1);
    }
    out[i] = v;
  }
  for (; i < nout; i++) out[i] = oc_alloc(OC_DOUBLE, 0, 1);
  io_ts_cols_free(cols, nc);
  free(colitem);
  io_ts_free(&t);
  free(fmt);
}

OCB(strread) {
  char *text;
  OC_BI_PROLOGUE;
  io_nargchk("strread", nin, 1, -1);
  if (in[0]->cls != OC_CHAR) oc_error("strread: STR must be a string");
  if (!io_strread_warned) {
    io_strread_warned = 1;
    oc_warning_id("Octave:legacy-function", "strread is obsolete; use textscan instead");
  }
  text = oc_to_cstr(in[0]);
  io_strread_common("strread", text, nin, in, 1, nout, out);
  free(text);
}

OCB(textread) {
  char *file, *text;
  io_buf b = {0, 0, 0};
  OC_BI_PROLOGUE;
  io_nargchk("textread", nin, 1, -1);
  oc_warning_id("Octave:legacy-function", "textread is obsolete; use textscan instead");
  if (in[0]->cls != OC_CHAR) oc_error("textread: FILENAME must be a string");
  file = oc_to_cstr(in[0]);
  if (io_read_file(file, &b) != 0) {
    char m[4400];
    snprintf(m, sizeof m, "textread: could not open '%s' for reading", file);
    free(file);
    oc_error("%s", m);
  }
  io_buf_byte(&b, 0);
  text = (char *)b.p;
  free(file);
  io_strread_common("textread", text, nin, in, 1, nout, out);
  free(text);
}
