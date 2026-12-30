/*
 * sci_str.c - Scilab strings, printf family, files, errors and session functions (part of octrt_sci.c).
 * SPDX-License-Identifier: MIT
 */

#ifdef _WIN32
#define SCI_SEP '\\'
#else
#define SCI_SEP '/'
#endif
/* ------------------------------------------------------------------ printf family */
typedef struct {
  char kind;     /* conversion letter */
  char spec[32]; /* flags, width, precision */
} sci_spec;

static void sci_fmt_field(cr_buf *b, const sci_spec *sp, const OV *v, oc_idx i, const char *fn) {
  char f[48], t[512];
  double x;
  if (v->sk == SK_STR) {
    char *s = sci_sget(v, i), *o;
    size_t l;
    if (sp->kind != 's' && sp->kind != 'c') oc_error("%s: Wrong number of input arguments: data doesn't fit with format.", fn);
    snprintf(f, sizeof f, "%%%ss", sp->spec);
    l = strlen(s) + 256;
    o = (char *)oc_malloc(l);
    snprintf(o, l, f, s);
    cr_bputs(b, o);
    free(o);
    free(s);
    return;
  }
  if (!SCI_NUM(v)) oc_error("%s: Wrong number of input arguments: data doesn't fit with format.", fn);
  x = v->re[i];
  if (sp->kind == 's' || sp->kind == 'c') {
    if (v->cls != OC_LOGICAL) oc_error("%s: Wrong number of input arguments: data doesn't fit with format.", fn);
    snprintf(f, sizeof f, "%%%ss", sp->spec);
    snprintf(t, sizeof t, f, x ? "T" : "F");
  } else if (x != x || x - x != 0) {
    char w[32];
    int k = 0;
    const char *p = sp->spec;
    for (; *p && *p != '.' && k < 30; p++)
      if (*p != '0' || k) w[k++] = *p;
    w[k] = 0;
    snprintf(f, sizeof f, "%%%ss", w);
    snprintf(t, sizeof t, f, x != x ? "Nan" : (x > 0 ? "Inf" : "-Inf"));
  } else if (strchr("di", sp->kind)) {
    snprintf(f, sizeof f, "%%%slld", sp->spec);
    snprintf(t, sizeof t, f, (long long)x);
  } else if (strchr("uxXo", sp->kind)) {
    snprintf(f, sizeof f, "%%%sll%c", sp->spec, sp->kind);
    snprintf(t, sizeof t, f, (unsigned long long)(long long)x);
  } else {
    snprintf(f, sizeof f, "%%%s%c", sp->spec, sp->kind);
    snprintf(t, sizeof t, f, x);
  }
  cr_bputs(b, t);
}

/* format in[0] with the rows of in[1..]: every row of the arguments produces one copy of the format */
static char *sci_format(const char *fn, int nin, OV **in, size_t *len) {
  cr_buf b = {0};
  char *fmt, *p;
  int nspec = 0, k;
  oc_idx rows = 1, row, avail = 0;
  if (nin < 1 || !SCI_ISSTR(in[0]) || oc_numel(in[0]) < 1) oc_error("%s: Wrong type for input argument #%d: string expected.", fn, 1);
  fmt = sci_sget(in[0], 0);
  for (p = fmt; *p; p++)
    if (*p == '%') {
      if (p[1] == '%') p++;
      else nspec++;
    }
  if (nspec) {
    rows = -1;
    for (k = 1; k < nin; k++) {
      if (in[k]->cls > OC_UINT64 && in[k]->sk != SK_STR) oc_error("%s: Wrong type for input argument #%d.", fn, k + 1);
      if (in[k]->sp) in[k] = oc_sp_full(in[k]);
      if (rows < 0 || in[k]->r < rows) rows = in[k]->r;
      avail += in[k]->c;
    }
    if (rows <= 0 || avail < nspec) oc_error("%s: Wrong number of input arguments: data doesn't fit with format.", fn);
  }
  cr_bputs(&b, "");
  for (row = 0; row < rows; row++) {
    int a = 1;
    oc_idx col = 0;
    for (p = fmt; *p; p++) {
      if (*p == '\\' && p[1]) {
        p++;
        switch (*p) {
          case 'n': cr_bputc(&b, '\n'); break;
          case 't': cr_bputc(&b, '\t'); break;
          case 'r': cr_bputc(&b, '\r'); break;
          case 'a': cr_bputc(&b, '\a'); break;
          case 'b': cr_bputc(&b, '\b'); break;
          case 'f': cr_bputc(&b, '\f'); break;
          case 'v': cr_bputc(&b, '\v'); break;
          case '\\': case '"': case '\'': cr_bputc(&b, *p); break;
          default: cr_bputc(&b, '\\'); cr_bputc(&b, *p); break;
        }
        continue;
      }
      if (*p != '%') {
        cr_bputc(&b, *p);
        continue;
      }
      if (p[1] == '%') {
        cr_bputc(&b, '%');
        p++;
        continue;
      }
      {
        sci_spec sp;
        int q = 0;
        p++;
        while (*p && strchr("+- #0123456789.", *p) && q < 30) sp.spec[q++] = *p++;
        sp.spec[q] = 0;
        while (*p == 'l' || *p == 'h') p++;
        sp.kind = *p;
        if (!*p || !strchr("diuxXofeEgGsc", *p)) oc_error("%s: Wrong format string.", fn);
        while (a < nin && col >= in[a]->c) {
          a++;
          col = 0;
        }
        sci_fmt_field(&b, &sp, in[a], col * in[a]->r + row, fn);
        col++;
      }
    }
  }
  free(fmt);
  if (len) *len = b.n;
  return b.s;
}
static OV *sci_lines_of(const char *s, size_t n) { /* column of lines; one trailing newline is dropped */
  OV *r;
  oc_idx cnt = 1, k = 0;
  size_t i, st = 0;
  if (n && s[n - 1] == '\n') n--;
  for (i = 0; i < n; i++) cnt += s[i] == '\n';
  r = sci_smat(cnt, 1);
  for (i = 0; i <= n; i++)
    if (i == n || s[i] == '\n') {
      oc_set(&r->cell[k++], oc_strn(s + st, i - st));
      st = i + 1;
    }
  return r;
}
SCB(mprintf) {
  size_t n;
  char *s;
  SCI_PRO;
  s = sci_format("mprintf", nin, in, &n);
  fwrite(s, 1, n, stdout);
  free(s);
}
SCB(msprintf) {
  size_t n;
  char *s;
  SCI_PRO;
  s = sci_format("msprintf", nin, in, &n);
  out[0] = sci_lines_of(s, n);
  free(s);
}
static FILE *sci_file(const char *fn, OV *fd) {
  double d;
  FILE *f;
  if (!SCI_NUM(fd) || oc_numel(fd) != 1) oc_error("%s: Wrong type for input argument #1: a file descriptor expected.", fn);
  d = fd->re[0];
  if (d == 6) return stdout;
  if (d == 0) return stderr;
  if (d == 5) return stdin;
  f = d > 0 && d < 100 ? NULL : oc_fid_file((int)d + 100);
  if (!f) oc_error("%s: No input file associated to logical unit %d.", fn, (int)d);
  return f;
}
/* files opened by mopen keep Scilab's numbering (1, 2, 3, ...) in front of the runtime's own descriptors */
static FILE *sci_files[256];
static char *sci_fnames[256];
static FILE *sci_getf(const char *fn, OV *fd) {
  if (SCI_NUM(fd) && oc_numel(fd) == 1) {
    int d = (int)fd->re[0];
    if (d >= 1 && d < 256 && sci_files[d]) return sci_files[d];
  }
  return sci_file(fn, fd);
}
SCB(mfprintf) {
  size_t n;
  char *s;
  FILE *f;
  SCI_PRO;
  if (nin < 2) oc_error("mfprintf: Wrong number of input arguments.");
  f = sci_getf("mfprintf", in[0]);
  s = sci_format("mfprintf", nin - 1, in + 1, &n);
  fwrite(s, 1, n, f);
  free(s);
}
static int sci_iovar(OV *v) { /* %io(2) or a file unit in print(unit, x) */
  return SCI_NUM(v) && oc_numel(v) == 1 && (v->re[0] == 6);
}
SCB(print) {
  int k;
  SCI_PRO;
  if (nin < 2 || !sci_iovar(in[0])) oc_error("print: only the console unit %%io(2) is supported by octc.");
  for (k = 1; k < nin; k++) {
    printf("\n");
    sci_body(in[k], "x");
    printf("\n");
  }
}
SCB(disp) {
  int k;
  SCI_PRO;
  if (nin < 1) oc_error("disp: Wrong number of input arguments.");
  for (k = 0; k < nin; k++) sci_disp1(in[k]);
}

/* ------------------------------------------------------------------ errors, session */
static OV *sci_join_nl(OV *v) { /* a string matrix as one text */
  cr_buf b = {0};
  oc_idx i;
  OV *r;
  cr_bputs(&b, "");
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i);
    if (i) cr_bputc(&b, '\n');
    cr_bputs(&b, s);
    free(s);
  }
  r = oc_strn(b.s, b.n);
  free(b.s);
  return r;
}
SCB(error) {
  int code = 10000;
  OV *m = NULL, *t;
  char id[32], *s;
  SCI_PRO;
  if (nin < 1) oc_error("error: Wrong number of input arguments.");
  if (nin >= 2 && SCI_NUM(in[0]) && SCI_ISSTR(in[1])) {
    code = (int)in[0]->re[0];
    m = in[1];
  } else if (nin >= 2 && SCI_ISSTR(in[0]) && SCI_NUM(in[1])) {
    m = in[0];
    code = (int)in[1]->re[0];
  } else if (SCI_ISSTR(in[0]) && nin == 1)
    m = in[0];
  else if (!SCI_ISSTR(in[0]))
    oc_error("error: Wrong type for input argument #1: string expected.");
  else
    oc_error("error: Wrong type for input argument #2.");
  if (code <= 0) oc_error("error: Wrong value for input argument #1: Value greater than 0 expected.");
  snprintf(id, sizeof id, "sci:%d", code);
  t = sci_join_nl(m);
  s = oc_to_cstr(t);
  oc_unref(t);
  oc_error_id(id, "%s", s);
}
SCB(lasterror) { /* [message, number] = lasterror([clear]) */
  int clr = nin < 1 || sci_istrue(in[0]);
  SCI_PRO;
  if (!cr_err_msg) {
    out[0] = oc_empty();
    if (nout > 1) out[1] = oc_scalar(0);
    return;
  }
  out[0] = sci_lines_of(cr_err_msg, strlen(cr_err_msg));
  if (nout > 1) out[1] = oc_scalar(sci_errcode());
  if (clr) {
    free(cr_err_msg);
    cr_err_msg = NULL;
  }
}
SCB(warning) {
  oc_idx i;
  static int off = 0;
  SCI_PRO;
  sci_nargs("warning", nin, 1, 1);
  if (!SCI_ISSTR(in[0])) return;
  for (i = 0; i < oc_numel(in[0]); i++) {
    char *s = sci_sget(in[0], i);
    if (!strcmp(s, "off")) off = 1;
    else if (!strcmp(s, "on")) off = 0;
    else if (!off) printf("%s%s\n", i ? "" : "WARNING: ", s);
    free(s);
  }
}
static oc_tbf *sci_user_frame(void) { return oc_tb_top; }
SCB(argn) { /* [lhs, rhs] = argn(); argn(1) = lhs, argn(2) = rhs */
  oc_tbf *f = sci_user_frame();
  double l = f ? f->nout : 0, r = f ? f->nin : 0;
  SCI_PRO;
  if (nin == 0 && f && f->name[0] == '@' && nout < 2) { /* not in a function */
    out[0] = oc_empty();
    return;
  }
  if (nin == 1 && oc_numel(in[0]) == 1 && in[0]->re[0] == 1) out[0] = oc_scalar(l);
  else if (nin == 1 && oc_numel(in[0]) == 1 && in[0]->re[0] == 2) out[0] = oc_scalar(r);
  else {
    out[0] = oc_scalar(l);
    if (nout > 1) out[1] = oc_scalar(r);
  }
}
SCB(nargin) { SCI_PRO; out[0] = oc_scalar(oc_tb_top ? oc_tb_top->nin : 0); }
SCB(nargout) { SCI_PRO; out[0] = oc_scalar(oc_tb_top ? oc_tb_top->nout : 0); }
static int sci_defined(const char *name, int local) {
  oc_tbf *f = sci_user_frame();
  if (local) {
    int i;
    if (!f) return 0;
    for (i = 0; i < f->nv; i++)
      if (f->vl && f->vl[i] && !strcmp(f->vn[i], name)) return 1;
    for (i = 0; i < f->ng; i++)
      if (!strcmp(f->gn[i], name)) return 1;
    return 0;
  }
  if (sci_find_from(f, name)) return 1;
  {
    OV *c = sci_const(name);
    if (c) {
      oc_unref(c);
      return 1;
    }
  }
  return oc_lookup_fn(name) != NULL;
}
static void sci_isdef_impl(const char *fn, int nin, OV **in, OV **out, int cls) {
  OV *r;
  oc_idx i;
  int local = 0;
  sci_nargs(fn, nin, 1, 2);
  if (!SCI_ISSTR(in[0])) oc_error("%s: Wrong type for input argument #1: string expected.", fn);
  if (nin > 1) {
    char *s = sci_argstr(fn, nin, in, 1);
    local = s[0] == 'l' || s[0] == 'L';
    free(s);
  }
  r = oc_alloc((oc_class)cls, in[0]->r, in[0]->c);
  for (i = 0; i < oc_numel(r); i++) {
    char *s = sci_sget(in[0], i);
    r->re[i] = sci_defined(s, local);
    free(s);
  }
  out[0] = r;
}
SCB(isdef) { SCI_PRO; sci_isdef_impl("isdef", nin, in, out, OC_LOGICAL); }
SCB(exists) { SCI_PRO; sci_isdef_impl("exists", nin, in, out, OC_DOUBLE); }
static void sci_clear_name(oc_tbf *f, const char *s) {
  int i;
  for (i = 0; i < f->nv; i++)
    if (!strcmp(f->vn[i], s) && f->vl) oc_set(&f->vl[i], NULL);
}
SCB(clear) {
  oc_tbf *f = sci_user_frame();
  int k;
  oc_idx i;
  SCI_PRO;
  if (!f) return;
  if (nin == 0)
    for (k = 0; k < f->nv; k++) oc_set(&f->vl[k], NULL);
  for (k = 0; k < nin; k++)
    if (SCI_ISSTR(in[k]))
      for (i = 0; i < oc_numel(in[k]); i++) {
        char *s = sci_sget(in[k], i);
        sci_clear_name(f, s);
        free(s);
      }
}
SCB(clearglobal) {
  int k;
  SCI_PRO;
  for (k = 0; k < nin; k++) {
    char *s = sci_argstr("clearglobal", nin, in, k);
    oc_set(oc_global(s), oc_empty());
    free(s);
  }
  if (nin == 0) {
    cr_global *g;
    for (g = cr_globals; g; g = g->next) oc_set(&g->val, oc_empty());
  }
}
SCB(isglobal) {
  char *s = sci_argstr("isglobal", nin, in, 0);
  oc_tbf *f = sci_user_frame();
  int i, r = 0;
  SCI_PRO;
  for (i = 0; f && i < f->ng; i++) r |= !strcmp(f->gn[i], s);
  free(s);
  out[0] = oc_logical(r);
}
SCB(mode) { /* the display mode of the running script or function */
  SCI_PRO;
  if (!oc_tb_top) return;
  if (nin == 0) out[0] = oc_scalar(oc_tb_top->mode);
  else oc_tb_top->mode = (int)sci_argnum("mode", nin, in, 0);
}
SCB(sci_exec_mode) { /* around the commands of an executed file: set its display mode, then restore */
  static int stack[64], sp = 0;
  SCI_PRO;
  if (!oc_tb_top) return;
  if (nin) {
    if (sp < 64) stack[sp++] = oc_tb_top->mode;
    oc_tb_top->mode = (int)sci_argnum("exec", nin, in, 0);
  } else if (sp > 0)
    oc_tb_top->mode = stack[--sp];
}
static void sci_outer_set(const char *s, OV *v) {
  oc_tbf *f = oc_tb_top ? oc_tb_top->prev : NULL;
  int i;
  for (i = 0; f && i < f->nv; i++)
    if (!strcmp(f->vn[i], s)) {
      oc_set(&f->vl[i], oc_ref(v));
      break;
    }
}
SCB(sci_resume) { /* name = resume(value): assign in the calling context */
  char *s = sci_argstr("resume", nin, in, 0);
  SCI_PRO;
  sci_outer_set(s, in[1]);
  free(s);
}
void sci_cb_store(const char *name, OV *v) {
  if (v) sci_outer_set(name, v);
}
SCB(abort) {
  SCI_PRO;
  sci_aborting = 1;
  oc_error("abort");
}
SCB(sci_void) { SCI_PRO; out[0] = sci_void(); }
SCB(noop) { SCI_PRO; }
SCB(exit) {
  SCI_PRO;
  oc_exit(nin > 0 && SCI_NUM(in[0]) && oc_numel(in[0]) ? (int)in[0]->re[0] : 0);
}
SCB(lines) {
  SCI_PRO;
  if (nin == 0) {
    out[0] = oc_alloc(OC_DOUBLE, 1, 2);
    out[0]->re[0] = SCI_PAGE;
  }
}
SCB(format) { /* format(width), format("v"|"e" [, width]) */
  int k;
  SCI_PRO;
  if (nin == 0) {
    out[0] = oc_alloc(OC_DOUBLE, 1, 2);
    out[0]->re[0] = sci_efmt ? 0 : 1;
    out[0]->re[1] = sci_prec;
    return;
  }
  for (k = 0; k < nin; k++) {
    if (SCI_ISSTR(in[k])) {
      char *s = sci_sget(in[k], 0);
      sci_efmt = s[0] == 'e';
      if (!strcmp(s, "long")) sci_prec = 25;
      if (!strcmp(s, "short")) sci_prec = 10;
      free(s);
    } else {
      double d = sci_argnum("format", nin, in, k);
      if (d < 2 || d > 25) oc_error("format: Wrong value for input argument #%d: Must be in the interval [%d, %d].", k + 1, 2, 25);
      sci_prec = (int)d;
    }
  }
}
SCB(input) { /* input(prompt [, "string"]) */
  char buf[4096], *p;
  int str = 0;
  SCI_PRO;
  if (nin > 0) {
    p = sci_argstr("input", nin, in, 0);
    fputs(p, stdout);
    fflush(stdout);
    free(p);
  }
  if (nin > 1) {
    p = sci_argstr("input", nin, in, 1);
    str = p[0] == 's';
    free(p);
  }
  if (!fgets(buf, sizeof buf, stdin)) buf[0] = 0;
  buf[strcspn(buf, "\r\n")] = 0;
  if (str) out[0] = sci_str(buf);
  else {
    OV *s = sci_str(buf);
    sci_bi_evstr(NULL, 1, &s, 1, out);
    oc_unref(s);
  }
}

/* ------------------------------------------------------------------ evstr: evaluate an expression text */
typedef struct {
  const char *p;
  int mat;
} sci_ev;
static OV *sci_ev_expr(sci_ev *e, int lvl);
static void sci_ev_ws(sci_ev *e) {
  while (*e->p == ' ' || *e->p == '\t') e->p++;
}
static OV *sci_ev_prim(sci_ev *e) {
  OV *v = NULL;
  sci_ev_ws(e);
  if (isdigit((unsigned char)*e->p) || (*e->p == '.' && isdigit((unsigned char)e->p[1]))) {
    char t[64];
    int n = 0;
    const char *q = e->p;
    while (n < 62 && (isdigit((unsigned char)*q) || *q == '.' ||
                      (strchr("eEdD", *q) && *q && (isdigit((unsigned char)q[1]) || ((q[1] == '+' || q[1] == '-') && isdigit((unsigned char)q[2])))) ||
                      ((*q == '+' || *q == '-') && n && strchr("eE", t[n - 1])))) {
      if (*q == '.' && strchr("*/^\\'", q[1]) && q[1]) break;
      t[n++] = *q == 'd' || *q == 'D' ? 'e' : *q;
      q++;
    }
    t[n] = 0;
    e->p = q;
    v = oc_scalar(strtod(t, NULL));
  } else if (*e->p == '"' || *e->p == '\'') {
    char q = *e->p++;
    cr_buf b = {0};
    cr_bputs(&b, "");
    while (*e->p && !(*e->p == q && e->p[1] != q)) {
      if (*e->p == q) e->p++;
      cr_bputc(&b, *e->p++);
    }
    if (*e->p) e->p++;
    v = sci_mkstr(b.s, b.n);
    free(b.s);
  } else if (*e->p == '(') {
    int m = e->mat;
    e->p++;
    e->mat = 0;
    v = sci_ev_expr(e, 0);
    sci_ev_ws(e);
    if (*e->p != ')') oc_error("evstr: syntax error in '%s'.", e->p);
    e->p++;
    e->mat = m;
  } else if (*e->p == '[') {
    OV *rows = NULL, *row = NULL;
    int m = e->mat;
    e->p++;
    e->mat = 1;
    for (;;) {
      sci_ev_ws(e);
      if (*e->p == ',') { e->p++; continue; }
      if (*e->p == ';' || *e->p == ']' || !*e->p) {
        if (row) {
          OV *pr[2];
          if (rows) {
            pr[0] = rows;
            pr[1] = row;
            rows = sci_vertcat(2, pr);
            oc_unref(pr[0]);
            oc_unref(pr[1]);
          } else
            rows = row;
          row = NULL;
        }
        if (*e->p++ == ';') continue;
        break;
      }
      {
        OV *x = sci_ev_expr(e, 0), *pr[2];
        if (row) {
          pr[0] = row;
          pr[1] = x;
          row = sci_horzcat(2, pr);
          oc_unref(pr[0]);
          oc_unref(pr[1]);
        } else
          row = x;
      }
    }
    e->mat = m;
    v = rows ? rows : oc_empty();
  } else if (isalpha((unsigned char)*e->p) || *e->p == '%' || *e->p == '_') {
    char nm[128];
    int n = 0;
    while (n < 126 && (isalnum((unsigned char)*e->p) || *e->p == '_' || (*e->p == '%' && !n))) nm[n++] = *e->p++;
    nm[n] = 0;
    v = sci_lookup(nm);
  } else
    oc_error("evstr: syntax error in '%s'.", e->p);
  for (;;) {
    if (*e->p == '(') {
      OV *a[16], *r;
      int n = 0, m = e->mat;
      e->p++;
      e->mat = 0;
      sci_ev_ws(e);
      while (*e->p && *e->p != ')') {
        if (*e->p == ':' ) { e->p++; a[n++] = oc_magic_colon(); }
        else a[n++] = sci_ev_expr(e, 0);
        sci_ev_ws(e);
        if (*e->p == ',') e->p++;
        sci_ev_ws(e);
        if (n == 16) oc_error("evstr: too many arguments.");
      }
      if (*e->p) e->p++;
      e->mat = m;
      r = sci_index(v, n, a);
      oc_unref(v);
      v = r;
    } else if (*e->p == '\'') {
      e->p++;
      oc_set(&v, sci_unary(OC_OP_CTRANSPOSE, v));
    } else if (*e->p == '.' && isalpha((unsigned char)e->p[1])) {
      char nm[128];
      int n = 0;
      e->p++;
      while (n < 126 && (isalnum((unsigned char)*e->p) || *e->p == '_')) nm[n++] = *e->p++;
      nm[n] = 0;
      oc_set(&v, sci_field(v, nm));
    } else
      return v;
  }
}
static OV *sci_ev_pow(sci_ev *e) {
  OV *a = sci_ev_prim(e), *b;
  int op;
  sci_ev_ws(e);
  if (*e->p == '^') { op = OC_OP_POW; e->p++; }
  else if (e->p[0] == '.' && e->p[1] == '^') { op = OC_OP_EPOW; e->p += 2; }
  else return a;
  sci_ev_ws(e);
  if (*e->p == '-') {
    e->p++;
    b = sci_ev_pow(e);
    oc_set(&b, sci_unary(OC_OP_NEG, b));
  } else
    b = sci_ev_pow(e);
  return sci_binary(op, a, b);
}
static OV *sci_ev_expr(sci_ev *e, int lvl) { /* 0 | 1 & 2 comparison 3 range 4 + - 5 * / 6 unary */
  static const struct { int lvl; const char *s; int op; } ops[] = {
      {0, "||", OC_OP_OR}, {0, "|", OC_OP_OR}, {1, "&&", OC_OP_AND}, {1, "&", OC_OP_AND}, {2, "==", OC_OP_EQ}, {2, "<>", OC_OP_NE},
      {2, "~=", OC_OP_NE}, {2, "<=", OC_OP_LE}, {2, ">=", OC_OP_GE}, {2, "<", OC_OP_LT}, {2, ">", OC_OP_GT}, {4, "+", OC_OP_ADD},
      {4, "-", OC_OP_SUB}, {5, ".*", OC_OP_EMUL}, {5, "./", OC_OP_EDIV}, {5, ".\\", OC_OP_ELDIV}, {5, "*", OC_OP_MUL},
      {5, "/", OC_OP_DIV}, {5, "\\", OC_OP_LDIV}};
  OV *a;
  if (lvl == 6) {
    sci_ev_ws(e);
    if (*e->p == '-' || *e->p == '+' || *e->p == '~') {
      char c = *e->p++;
      a = sci_ev_expr(e, 6);
      if (c != '+') oc_set(&a, sci_unary(c == '-' ? OC_OP_NEG : OC_OP_NOT, a));
      return a;
    }
    return sci_ev_pow(e);
  }
  a = sci_ev_expr(e, lvl + 1);
  if (lvl == 3) {
    sci_ev_ws(e);
    if (*e->p == ':') {
      OV *b, *c = NULL;
      e->p++;
      b = sci_ev_expr(e, 4);
      sci_ev_ws(e);
      if (*e->p == ':') {
        e->p++;
        c = sci_ev_expr(e, 4);
      }
      return c ? sci_range(a, b, c) : sci_range(a, NULL, b);
    }
    return a;
  }
  for (;;) {
    size_t k;
    int hit = 0;
    const char *st = e->p;
    sci_ev_ws(e);
    for (k = 0; k < sizeof ops / sizeof ops[0]; k++)
      if (ops[k].lvl == lvl && !strncmp(e->p, ops[k].s, strlen(ops[k].s))) {
        OV *b;
        if (e->mat && lvl == 4 && e->p > st && e->p[1] != ' ') return a; /* [1 -2] */
        e->p += strlen(ops[k].s);
        b = sci_ev_expr(e, lvl + 1);
        oc_set(&a, sci_binary(ops[k].op, a, b));
        oc_unref(b);
        hit = 1;
        break;
      }
    if (!hit) return a;
  }
}
static OV *sci_eval_text(const char *s) {
  sci_ev e;
  OV *r;
  e.p = s;
  e.mat = 0;
  sci_ev_ws(&e);
  if (!*e.p) return oc_empty();
  r = sci_ev_expr(&e, 0);
  sci_ev_ws(&e);
  if (*e.p && *e.p != ';' && *e.p != ',') oc_error("evstr: Wrong value for input argument #1: syntax error in '%s'.", s);
  return r;
}
SCB(evstr) {
  OV *v;
  oc_idx i;
  SCI_PRO;
  sci_nargs("evstr", nin, 1, 1);
  v = in[0];
  if (!SCI_ISSTR(v)) {
    out[0] = oc_ref(v);
    return;
  }
  if (oc_numel(v) == 1) {
    char *s = sci_sget(v, 0);
    out[0] = sci_eval_text(s);
    free(s);
    return;
  }
  {
    cr_buf b = {0};
    cr_bputs(&b, "[");
    for (i = 0; i < v->r; i++) {
      oc_idx j;
      if (i) cr_bputs(&b, ";");
      for (j = 0; j < v->c; j++) {
        char *s = sci_sget(v, j * v->r + i);
        cr_bprintf(&b, "%s(%s)", j ? "," : "", s);
        free(s);
      }
    }
    cr_bputs(&b, "]");
    out[0] = sci_eval_text(b.s);
    free(b.s);
  }
}
static void sci_exec_text(OV *txt) { /* texts only known at run time: assignments `name = expression` and expressions */
  oc_idx i;
  for (i = 0; i < oc_numel(txt); i++) {
    char *s = sci_sget(txt, i), *p = s;
    while (*p) {
      char nm[128], *q;
      int n = 0, k;
      oc_tbf *f = sci_user_frame();
      sci_ev e;
      OV *v;
      while (*p == ' ' || *p == ';' || *p == ',' || *p == '\n') p++;
      if (!*p) break;
      q = p;
      while (n < 126 && (isalnum((unsigned char)*q) || *q == '_' || *q == '%')) nm[n++] = *q++;
      nm[n] = 0;
      while (*q == ' ') q++;
      e.mat = 0;
      if (!n || *q != '=' || q[1] == '=') { /* an expression */
        e.p = p;
        v = sci_ev_expr(&e, 0);
        oc_unref(v);
        sci_ev_ws(&e);
        p = (char *)e.p;
        if (*p && *p != ';' && *p != ',' && *p != '\n')
          oc_error("execstr: octc has no interpreter: only assignments and expressions can be executed from text built at run time ('%s').", s);
        continue;
      }
      e.p = q + 1;
      v = sci_ev_expr(&e, 0);
      for (k = 0; f && k < f->nv; k++)
        if (!strcmp(f->vn[k], nm)) break;
      if (!f || k == f->nv) oc_error("execstr: variable '%s' does not appear in the compiled source.", nm);
      oc_set(&f->vl[k], v);
      sci_ev_ws(&e);
      p = (char *)e.p;
      if (*p && *p != ';' && *p != ',' && *p != '\n') oc_error("execstr: syntax error in '%s'.", s);
    }
    free(s);
  }
}
SCB(execstr) { /* execstr(text [, "errcatch"]) */
  int code = 0;
  SCI_PRO;
  if (nin < 1 || !SCI_ISSTR(in[0])) oc_error("execstr: Wrong type for input argument #1: string expected.");
  if (nin > 1 && SCI_ISSTR(in[1]) && oc_str_eq(in[1]->cell[0], "errcatch")) {
    oc_try t;
    oc_try_push(&t);
    if (setjmp(t.jb) == 0) {
      sci_exec_text(in[0]);
      oc_try_pop();
    } else {
      oc_try_caught(&t);
      code = sci_errcode();
    }
    out[0] = oc_scalar(code);
    return;
  }
  sci_exec_text(in[0]);
  if (nout > 0) out[0] = oc_scalar(0);
}
SCB(deff) { SCI_PRO; oc_error("deff: the header and body must be known at compile time in a compiled program."); }
SCB(exec) { SCI_PRO; oc_error("exec: the file name must be known at compile time in a compiled program."); }

/* ------------------------------------------------------------------ strings */
static OV *sci_need_str(const char *fn, int nin, OV **in, int k) {
  if (k >= nin) oc_error("%s: Wrong number of input arguments.", fn);
  if (!SCI_ISSTR(in[k])) oc_error("%s: Wrong type for input argument #%d: string expected.", fn, k + 1);
  return in[k];
}
/* apply a char* -> malloc'd char* function to every element */
static OV *sci_smap(OV *v, char *(*f)(char *)) {
  OV *r = sci_smat(v->r, v->c);
  oc_idx i;
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i), *t = f(s);
    sci_sset(r, i, t);
    if (t != s) free(t);
    free(s);
  }
  oc_copy_dims(r, v);
  return r;
}
SCB(string) {
  OV *v, *r;
  oc_idx i, n;
  SCI_PRO;
  sci_nargs("string", nin, 1, 1);
  v = in[0];
  n = oc_numel(v);
  if (SCI_ISH(v)) {
    out[0] = sci_overload("string", v, NULL);
    return;
  }
  if (SCI_ISSTR(v)) {
    out[0] = oc_ref(v);
    return;
  }
  if (v->sk == SK_LIST || (v->cls == OC_FUNC)) {
    if (v->cls == OC_FUNC) oc_error("string: Wrong type for input argument #1.");
    r = sci_smat(n, 1);
    for (i = 0; i < n; i++) {
      char *e = sci_expr(v->cell[i], 0, 0);
      cr_buf b = {0};
      cr_bprintf(&b, "(%lld) = %s", (long long)i + 1, e ? e : "");
      sci_sset(r, i, b.s);
      free(b.s);
      free(e);
    }
    out[0] = r;
    return;
  }
  if (n == 0 && !SCI_ISPOLY(v)) {
    out[0] = oc_empty();
    return;
  }
  if (v->sp) v = oc_sp_full(v);
  r = sci_smat(v->r, v->c);
  for (i = 0; i < n; i++) {
    cr_buf b = {0};
    cr_bputs(&b, "");
    if (SCI_ISPOLY(v)) sci_poly_text(&b, v->cell[i], v->pv, 0);
    else if (v->cls == OC_LOGICAL) cr_bputs(&b, v->re[i] ? "T" : "F");
    else if (oc_isint_cls(v->cls)) cr_bprintf(&b, "%.0f", v->re[i]);
    else if (v->cls == OC_DOUBLE) {
      if (v->re[i] - v->re[i] != 0) cr_bputs(&b, v->re[i] != v->re[i] ? "Nan" : (v->re[i] > 0 ? "Inf" : "-Inf"));
      else sci_expr_num(&b, v->re[i], v->im ? &v->im[i] : NULL);
    } else
      oc_error("string: Wrong type for input argument #1.");
    sci_sset(r, i, b.s);
    free(b.s);
  }
  oc_copy_dims(r, v);
  out[0] = r;
}
SCB(sci2exp) {
  char *e, *nm = NULL;
  SCI_PRO;
  sci_nargs("sci2exp", nin, 1, 3);
  if (!(e = sci_expr(in[0], 1, 0))) oc_error("sci2exp: Wrong type for input argument #1.");
  if (nin > 1 && SCI_ISSTR(in[1])) {
    cr_buf b = {0};
    nm = sci_sget(in[1], 0);
    cr_bprintf(&b, "%s = %s", nm, e);
    free(e);
    free(nm);
    e = b.s;
  }
  out[0] = sci_str(e);
  free(e);
}
SCB(length) {
  OV *r;
  oc_idx i;
  SCI_PRO;
  sci_nargs("length", nin, 1, 1);
  if (!SCI_ISSTR(in[0])) {
    out[0] = oc_scalar((double)oc_numel(in[0]));
    return;
  }
  r = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
  for (i = 0; i < oc_numel(r); i++) r->re[i] = (double)sci_u8len(in[0]->cell[i]);
  out[0] = r;
}
static void sci_append(cr_buf *b, OV *c) {
  oc_idx i;
  for (i = 0; i < oc_numel(c); i++) cr_bputc(b, (char)(int)c->re[i]);
}
SCB(strcat) {
  OV *v = NULL, *r;
  char *sep = NULL, *flag = NULL;
  oc_idx i, j, nr, nc;
  int k;
  SCI_PRO;
  if (nin < 1) oc_error("strcat: Wrong number of input arguments.");
  if (SCI_EMPTY0(in[0])) {
    out[0] = sci_str("");
    return;
  }
  v = sci_need_str("strcat", nin, in, 0);
  if (nin > 3 || (nin == 3 && SCI_ISSTR(in[2]) && oc_numel(in[0]) == 1)) { /* strcat("a", "b", "c", ...) */
    cr_buf b = {0};
    cr_bputs(&b, "");
    for (k = 0; k < nin; k++)
      for (i = 0; i < oc_numel(in[k]); i++) sci_append(&b, sci_need_str("strcat", nin, in, k)->cell[i]);
    out[0] = sci_mkstr(b.s, b.n);
    free(b.s);
    return;
  }
  if (nin > 1) sep = sci_argstr("strcat", nin, in, 1);
  if (nin > 2) flag = sci_argstr("strcat", nin, in, 2);
  nr = !flag ? 1 : (flag[0] == 'c' ? v->r : 1);
  nc = !flag ? 1 : (flag[0] == 'c' ? 1 : v->c);
  r = sci_smat(nr, nc);
  for (i = 0; i < nr * nc; i++) {
    cr_buf b = {0};
    oc_idx n = !flag ? oc_numel(v) : (flag[0] == 'c' ? v->c : v->r);
    cr_bputs(&b, "");
    for (j = 0; j < n; j++) {
      if (j && sep) cr_bputs(&b, sep);
      sci_append(&b, v->cell[!flag ? j : (flag[0] == 'c' ? j * v->r + i : i * v->r + j)]);
    }
    oc_set(&r->cell[i], oc_strn(b.s, b.n));
    free(b.s);
  }
  free(sep);
  free(flag);
  out[0] = r;
}
/* UTF-8: byte offsets of the characters of s; returns the character count, off has count+1 entries */
static oc_idx sci_u8off(const char *s, size_t **off) {
  size_t n = strlen(s), i;
  oc_idx m = 0;
  size_t *o = (size_t *)oc_malloc(sizeof(size_t) * (n + 1));
  for (i = 0; i < n; i++)
    if (((unsigned char)s[i] & 0xC0) != 0x80) o[m++] = i;
  o[m] = n;
  *off = o;
  return m;
}
SCB(part) {
  OV *v, *ix, *r;
  oc_idx i, k;
  SCI_PRO;
  sci_nargs("part", nin, 2, 2);
  if (SCI_EMPTY0(in[0])) {
    out[0] = oc_empty();
    return;
  }
  v = sci_need_str("part", nin, in, 0);
  ix = in[1];
  if (ix->magic != 1 && !SCI_NUM(ix)) oc_error("part: Wrong type for input argument #2: a real vector expected.");
  r = sci_smat(v->r, v->c);
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i);
    size_t *off;
    oc_idx m = sci_u8off(s, &off), cnt = ix->magic == 1 ? m : oc_numel(ix);
    cr_buf b = {0};
    cr_bputs(&b, "");
    for (k = 0; k < cnt; k++) {
      double d = ix->magic == 1 ? (double)k + 1 : ix->re[k];
      if (d < 1) oc_error("part: Wrong values for input argument #2: Must be >= 1.");
      if (d > (double)m) cr_bputc(&b, ' ');
      else cr_bput(&b, s + off[(oc_idx)d - 1], off[(oc_idx)d] - off[(oc_idx)d - 1]);
    }
    oc_set(&r->cell[i], oc_strn(b.s, b.n));
    free(b.s);
    free(off);
    free(s);
  }
  out[0] = r;
}
static char *sci_f_up(char *s) { char *p; for (p = s; *p; p++) *p = (char)toupper((unsigned char)*p); return s; }
static char *sci_f_low(char *s) { char *p; for (p = s; *p; p++) if ((unsigned char)*p < 128) *p = (char)tolower((unsigned char)*p); return s; }
static char *sci_f_rev(char *s) {
  size_t *off, k = 0;
  oc_idx m = sci_u8off(s, &off), i;
  char *t = (char *)oc_malloc(strlen(s) + 1);
  for (i = m - 1; i >= 0; i--) {
    memcpy(t + k, s + off[i], off[i + 1] - off[i]);
    k += off[i + 1] - off[i];
  }
  t[k] = 0;
  free(off);
  return t;
}
static int sci_blankflag;
static char *sci_f_strip(char *s) {
  char *p = s, *t;
  size_t n;
  if (sci_blankflag <= 0) while (*p == ' ' || *p == '\t') p++;
  t = oc_strdup(p);
  n = strlen(t);
  if (sci_blankflag >= 0) while (n && (t[n - 1] == ' ' || t[n - 1] == '\t')) t[--n] = 0;
  return t;
}
SCB(convstr) {
  char *f = NULL;
  SCI_PRO;
  sci_nargs("convstr", nin, 1, 2);
  if (nin > 1) f = sci_argstr("convstr", nin, in, 1);
  out[0] = SCI_EMPTY0(in[0]) ? oc_empty() : sci_smap(sci_need_str("convstr", nin, in, 0), f && (f[0] == 'u' || f[0] == 'U') ? sci_f_up : sci_f_low);
  free(f);
}
SCB(strrev) { SCI_PRO; out[0] = sci_smap(sci_need_str("strrev", nin, in, 0), sci_f_rev); }
SCB(stripblanks) {
  SCI_PRO;
  sci_nargs("stripblanks", nin, 1, 3);
  sci_blankflag = nin > 2 ? (int)sci_argnum("stripblanks", nin, in, 2) : 0;
  out[0] = SCI_EMPTY0(in[0]) ? oc_empty() : sci_smap(sci_need_str("stripblanks", nin, in, 0), sci_f_strip);
}
static OV *sci_strvec(cr_buf *b, oc_idx *st, oc_idx n) { /* column of the pieces st[k]..st[k+1] */
  OV *r = sci_smat(n, 1);
  oc_idx k;
  for (k = 0; k < n; k++) oc_set(&r->cell[k], oc_strn(b->s + st[k], (size_t)(st[k + 1] - st[k])));
  return r;
}
SCB(strsplit) { /* [parts, matched] = strsplit(s, positions | separators [, limit]) */
  char *s, *p;
  oc_idx cap = 0, n = 0, i, *st;
  cr_buf b = {0};
  OV *mt = NULL;
  SCI_PRO;
  sci_nargs("strsplit", nin, 1, 3);
  s = sci_argstr("strsplit", nin, in, 0);
  cap = (oc_idx)strlen(s) + 2;
  st = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(cap + 1));
  st[0] = 0;
  cr_bputs(&b, "");
  if (nin == 1 || SCI_NUM(in[1])) {
    size_t *off;
    oc_idx m = sci_u8off(s, &off);
    cr_bputs(&b, s);
    n = 1;
    if (nin == 1) {
      for (i = 1; i < m; i++) st[n++] = (oc_idx)off[i];
    } else
      for (i = 0; i < oc_numel(in[1]); i++) {
        double d = in[1]->re[i];
        if (d < 1 || d >= (double)m) oc_error("strsplit: Wrong value for input argument #2.");
        st[n++] = (oc_idx)off[(oc_idx)d];
      }
    st[n] = (oc_idx)strlen(s);
    free(off);
  } else {
    OV *sep = sci_need_str("strsplit", nin, in, 1);
    double lim = nin > 2 ? sci_argnum("strsplit", nin, in, 2) : -1;
    oc_idx ns = oc_numel(sep), k;
    char *s0 = sci_sget(sep, 0);
    mt = sci_smat(cap, 1);
    n = 1;
    if (ns == 1 && strlen(s0) > 2 && s0[0] == '/' && s0[strlen(s0) - 1] == '/') { /* a regular expression */
      OV *a[2], *o[4] = {0}, *pt = oc_strn(s0 + 1, strlen(s0) - 2), *sv = oc_strn(s, strlen(s));
      oc_idx prev = 0;
      a[0] = sv;
      a[1] = pt;
      oc_rx_all = 1;
      oc_bi_regexp(NULL, 2, a, 2, o);
      for (k = 0; k < oc_numel(o[0]) && (lim < 0 || k < lim); k++) {
        oc_idx a0 = (oc_idx)o[0]->re[k] - 1, a1 = (oc_idx)o[1]->re[k];
        cr_bput(&b, s + prev, (size_t)(a0 - prev));
        st[n++] = (oc_idx)b.n;
        oc_set(&mt->cell[n - 2], oc_strn(s + a0, (size_t)(a1 - a0)));
        prev = a1;
      }
      cr_bputs(&b, s + prev);
      oc_unref(pt); oc_unref(sv); oc_unref(o[0]); oc_unref(o[1]);
    } else {
      char **q = (char **)oc_malloc(sizeof(char *) * (size_t)ns);
      for (k = 0; k < ns; k++) q[k] = sci_sget(sep, k);
      for (p = s; *p;) {
        for (k = 0; k < ns; k++)
          if (*q[k] && !strncmp(p, q[k], strlen(q[k])) && (lim < 0 || n <= lim)) break;
        if (k < ns) {
          st[n++] = (oc_idx)b.n;
          sci_sset(mt, n - 2, q[k]);
          p += strlen(q[k]);
        } else
          cr_bputc(&b, *p++);
      }
      for (k = 0; k < ns; k++) free(q[k]);
      free(q);
    }
    st[n] = (oc_idx)b.n;
    free(s0);
  }
  out[0] = sci_strvec(&b, st, n);
  if (nout > 1) {
    OV *m2 = n > 1 && mt ? sci_smat(n - 1, 1) : oc_empty();
    if (n > 1 && mt)
      for (i = 0; i < n - 1; i++) oc_set(&m2->cell[i], oc_ref(mt->cell[i]));
    out[1] = m2;
  }
  oc_unref(mt);
  free(b.s);
  free(st);
  free(s);
}
SCB(tokens) {
  char *s, *seps, *p;
  oc_idx n = 0, *st;
  cr_buf b = {0};
  SCI_PRO;
  sci_nargs("tokens", nin, 1, 2);
  s = sci_argstr("tokens", nin, in, 0);
  if (nin > 1) {
    oc_idx i;
    cr_buf q = {0};
    cr_bputs(&q, "");
    for (i = 0; i < oc_numel(sci_need_str("tokens", nin, in, 1)); i++) sci_append(&q, in[1]->cell[i]);
    seps = q.s;
  } else
    seps = oc_strdup(" \t");
  st = (oc_idx *)oc_malloc(sizeof(oc_idx) * (strlen(s) + 2));
  cr_bputs(&b, "");
  for (p = s; *p;) {
    size_t l;
    p += strspn(p, seps);
    if (!*p) break;
    l = strcspn(p, seps);
    st[n++] = (oc_idx)b.n;
    cr_bput(&b, p, l);
    p += l;
  }
  st[n] = (oc_idx)b.n;
  out[0] = n ? sci_strvec(&b, st, n) : oc_empty();
  free(b.s);
  free(st);
  free(s);
  free(seps);
}
static char *sci_replace(const char *s, const char *a, const char *b) {
  cr_buf o = {0};
  size_t la = strlen(a);
  cr_bputs(&o, "");
  while (*s) {
    if (la && !strncmp(s, a, la)) {
      cr_bputs(&o, b);
      s += la;
    } else
      cr_bputc(&o, *s++);
  }
  return o.s;
}
/* "/pattern/flags" -> pattern text (malloc'd); sets *icase */
static char *sci_regex_body(const char *p, int *icase) {
  size_t n = strlen(p), e;
  char *r;
  *icase = 0;
  if (n < 2 || p[0] != '/') return oc_strdup(p);
  for (e = n - 1; e > 0 && p[e] != '/'; e--)
    if (p[e] == 'i') *icase = 1;
  r = (char *)oc_malloc(n + 8);
  snprintf(r, n + 8, "%s%.*s", *icase ? "(?i)" : "", (int)(e - 1), p + 1);
  return r;
}
SCB(strsubst) {
  OV *v, *r;
  char *a, *b, *fl = NULL;
  oc_idx i;
  SCI_PRO;
  sci_nargs("strsubst", nin, 3, 4);
  v = sci_need_str("strsubst", nin, in, 0);
  a = sci_argstr("strsubst", nin, in, 1);
  b = sci_argstr("strsubst", nin, in, 2);
  if (nin > 3) fl = sci_argstr("strsubst", nin, in, 3);
  r = sci_smat(v->r, v->c);
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i);
    if (fl && fl[0] == 'r') { /* the first match only, unless the pattern has the g flag (Scilab replaces one) */
      int ic;
      char *pt = sci_regex_body(a, &ic);
      OV *q[4], *o[1] = {NULL};
      q[0] = oc_strn(s, strlen(s));
      q[1] = oc_strn(pt, strlen(pt));
      q[2] = oc_strn(b, strlen(b));
      oc_rx_all = 1;
      oc_bi_regexprep(NULL, 3, q, 1, o);
      oc_set(&r->cell[i], o[0]);
      oc_unref(q[0]); oc_unref(q[1]); oc_unref(q[2]);
      free(pt);
    } else {
      char *t = sci_replace(s, a, b);
      sci_sset(r, i, t);
      free(t);
    }
    free(s);
  }
  free(a);
  free(b);
  free(fl);
  out[0] = r;
}
static int sci_dcmp(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}
SCB(strindex) {
  char *s, **q;
  OV *pt, *r, *w;
  oc_idx i, k, n = 0, m, *off_n;
  size_t *off;
  SCI_PRO;
  sci_nargs("strindex", nin, 2, 3);
  s = sci_argstr("strindex", nin, in, 0);
  pt = sci_need_str("strindex", nin, in, 1);
  m = sci_u8off(s, &off);
  off_n = NULL;
  q = (char **)oc_malloc(sizeof(char *) * (size_t)oc_numel(pt));
  for (k = 0; k < oc_numel(pt); k++) q[k] = sci_sget(pt, k);
  r = oc_alloc(OC_DOUBLE, 1, m * oc_numel(pt));
  w = oc_alloc(OC_DOUBLE, 1, m * oc_numel(pt));
  if (nin > 2) { /* regular expression */
    int ic;
    char *b = sci_regex_body(q[0], &ic);
    OV *a[2], *o[2] = {0};
    a[0] = oc_strn(s, strlen(s));
    a[1] = oc_strn(b, strlen(b));
    oc_rx_all = 1;
    oc_bi_regexp(NULL, 2, a, 1, o);
    for (i = 0; i < oc_numel(o[0]) && i < m; i++) {
      r->re[n] = o[0]->re[i];
      w->re[n++] = 1;
    }
    free(b);
  } else
    for (i = 0; i < m; i++)
      for (k = 0; k < oc_numel(pt); k++)
        if (*q[k] && !strncmp(s + off[i], q[k], strlen(q[k]))) {
          r->re[n] = (double)i + 1;
          w->re[n++] = (double)k + 1;
        }
  for (k = 0; k < oc_numel(pt); k++) free(q[k]);
  free(q);
  free(off);
  free(off_n);
  free(s);
  if (!n) {
    out[0] = oc_empty();
    if (nout > 1) out[1] = oc_empty();
    return;
  }
  out[0] = oc_alloc(OC_DOUBLE, 1, n);
  memcpy(out[0]->re, r->re, sizeof(double) * (size_t)n);
  if (nout > 1) {
    out[1] = oc_alloc(OC_DOUBLE, 1, n);
    memcpy(out[1]->re, w->re, sizeof(double) * (size_t)n);
  }
}
SCB(ascii) { /* codes <-> text */
  oc_idx i, k = 0, n = 0;
  OV *r;
  SCI_PRO;
  sci_nargs("ascii", nin, 1, 1);
  if (SCI_ISSTR(in[0])) {
    for (i = 0; i < oc_numel(in[0]); i++) n += oc_numel(in[0]->cell[i]);
    if (!n) {
      out[0] = oc_empty();
      return;
    }
    r = oc_alloc(OC_DOUBLE, 1, n);
    for (i = 0; i < oc_numel(in[0]); i++) {
      OV *c = in[0]->cell[i];
      oc_idx j;
      for (j = 0; j < oc_numel(c); j++) r->re[k++] = (double)((int)c->re[j] & 255);
    }
    out[0] = r;
  } else {
    cr_buf b = {0};
    cr_bputs(&b, "");
    for (i = 0; i < oc_numel(in[0]); i++) cr_bputc(&b, (char)(int)in[0]->re[i]);
    out[0] = sci_mkstr(b.s, b.n);
    free(b.s);
  }
}
static OV *sci_strcmp_impl(const char *fn, int nin, OV **in, int icase) {
  OV *a, *b, *r;
  oc_idx i;
  int sb;
  sci_nargs(fn, nin, 2, 3);
  a = sci_need_str(fn, nin, in, 0);
  b = sci_need_str(fn, nin, in, 1);
  if (nin > 2) icase = 1;
  sb = oc_numel(b) == 1;
  if (!sb && oc_numel(a) != oc_numel(b)) oc_error("%s: Wrong size for input arguments: Same size expected.", fn);
  r = oc_alloc(OC_DOUBLE, a->r, a->c);
  for (i = 0; i < oc_numel(a); i++) {
    char *x = sci_sget(a, i), *y = sci_sget(b, sb ? 0 : i);
    int c;
    if (icase) {
      sci_f_low(x);
      sci_f_low(y);
    }
    c = strcmp(x, y);
    r->re[i] = c < 0 ? -1 : c > 0;
    free(x);
    free(y);
  }
  return r;
}
SCB(strcmp) { SCI_PRO; out[0] = sci_strcmp_impl("strcmp", nin, in, 0); }
SCB(strcmpi) { SCI_PRO; out[0] = sci_strcmp_impl("strcmpi", nin, in, 1); }
SCB(grep) {
  OV *v, *p, *r;
  oc_idx i, k, n = 0;
  int re = 0;
  SCI_PRO;
  sci_nargs("grep", nin, 2, 3);
  if (SCI_EMPTY0(in[0])) {
    out[0] = oc_empty();
    return;
  }
  v = sci_need_str("grep", nin, in, 0);
  p = sci_need_str("grep", nin, in, 1);
  if (nin > 2) re = oc_str_eq(sci_need_str("grep", nin, in, 2)->cell[0], "r");
  r = oc_alloc(OC_DOUBLE, 1, oc_numel(v));
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i);
    int hit = 0;
    for (k = 0; k < oc_numel(p) && !hit; k++) {
      char *q = sci_sget(p, k);
      if (re) {
        int ic;
        char *b = sci_regex_body(q, &ic);
        OV *a[2], *o[1] = {NULL};
        a[0] = oc_strn(s, strlen(s));
        a[1] = oc_strn(b, strlen(b));
        oc_rx_all = 1;
        oc_bi_regexp(NULL, 2, a, 1, o);
        hit = oc_numel(o[0]) > 0;
        oc_unref(a[0]); oc_unref(a[1]); oc_unref(o[0]);
        free(b);
      } else
        hit = strstr(s, q) != NULL;
      free(q);
    }
    if (hit) r->re[n++] = (double)i + 1;
    free(s);
  }
  if (!n) {
    oc_unref(r);
    out[0] = oc_empty();
    return;
  }
  out[0] = oc_alloc(OC_DOUBLE, 1, n);
  memcpy(out[0]->re, r->re, sizeof(double) * (size_t)n);
  oc_unref(r);
}
SCB(regexp) { /* [start, end, match, captured] = regexp(s, "/pattern/flags" [, "o"]) */
  char *s, *p, *b;
  int ic, once = 0;
  OV *a[2], *o[5] = {0};
  oc_idx i, n;
  SCI_PRO;
  sci_nargs("regexp", nin, 2, 3);
  s = sci_argstr("regexp", nin, in, 0);
  p = sci_argstr("regexp", nin, in, 1);
  if (nin > 2) once = 1;
  b = sci_regex_body(p, &ic);
  a[0] = oc_strn(s, strlen(s));
  a[1] = oc_strn(b, strlen(b));
  oc_rx_all = 1;
  oc_bi_regexp(NULL, 2, a, 5, o); /* tok start, end, extents, match, tokens */
  n = o[0] ? oc_numel(o[0]) : 0;
  if (once && n > 1) n = 1;
  if (!n) {
    out[0] = oc_empty();
    if (nout > 1) out[1] = oc_empty();
    if (nout > 2) out[2] = sci_str("");
    if (nout > 3) out[3] = sci_str("");
  } else {
    out[0] = oc_alloc(OC_DOUBLE, 1, n);
    memcpy(out[0]->re, o[0]->re, sizeof(double) * (size_t)n);
    if (nout > 1) {
      out[1] = oc_alloc(OC_DOUBLE, 1, n);
      memcpy(out[1]->re, o[1]->re, sizeof(double) * (size_t)n);
    }
    if (nout > 2) {
      out[2] = sci_smat(n, 1);
      for (i = 0; i < n; i++) oc_set(&out[2]->cell[i], oc_ref(o[3]->cell[i]));
    }
    if (nout > 3) {
      oc_idx m = 0, j;
      int grp = strchr(b, '(') != NULL;
      for (i = 0; i < n && grp; i++)
        if (oc_numel(o[4]->cell[i]) > m) m = oc_numel(o[4]->cell[i]);
      out[3] = m ? sci_smat(n, m) : sci_smat(n, 1);
      for (i = 0; i < n && m; i++)
        for (j = 0; j < oc_numel(o[4]->cell[i]); j++) oc_set(&out[3]->cell[j * n + i], oc_ref(o[4]->cell[i]->cell[j]));
    }
  }
  for (i = 0; i < 5; i++) oc_unref(o[i]);
  oc_unref(a[0]);
  oc_unref(a[1]);
  free(s);
  free(p);
  free(b);
}
SCB(strtod) {
  OV *v, *r, *t;
  oc_idx i;
  SCI_PRO;
  sci_nargs("strtod", nin, 1, 2);
  if (SCI_EMPTY0(in[0])) {
    out[0] = oc_empty();
    return;
  }
  v = sci_need_str("strtod", nin, in, 0);
  r = oc_alloc(OC_DOUBLE, v->r, v->c);
  t = sci_smat(v->r, v->c);
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i), *e, *p;
    for (p = s; *p; p++)
      if ((*p == 'd' || *p == 'D') && p > s && isdigit((unsigned char)p[-1])) *p = 'e';
    r->re[i] = strtod(s, &e);
    if (e == s) r->re[i] = NAN;
    sci_sset(t, i, e);
    free(s);
  }
  out[0] = r;
  if (nout > 1) out[1] = t; else oc_unref(t);
}
SCB(strtok) {
  static char *rest;
  char *sep, *s;
  size_t l;
  SCI_PRO;
  sci_nargs("strtok", nin, 1, 2);
  sep = sci_argstr("strtok", nin, in, nin - 1);
  if (nin == 2) {
    free(rest);
    rest = sci_argstr("strtok", nin, in, 0);
  }
  if (!rest) rest = oc_strdup("");
  s = rest + strspn(rest, sep);
  l = strcspn(s, sep);
  out[0] = sci_mkstr(s, l);
  s = oc_strdup(s + l + (s[l] ? 1 : 0));
  free(rest);
  rest = s;
  free(sep);
}
SCB(justify) {
  OV *v, *r;
  char *f;
  oc_idx i, j, w;
  SCI_PRO;
  sci_nargs("justify", nin, 2, 2);
  v = sci_need_str("justify", nin, in, 0);
  f = sci_argstr("justify", nin, in, 1);
  r = sci_smat(v->r, v->c);
  sci_blankflag = 0;
  for (j = 0; j < v->c; j++) {
    w = 0;
    for (i = 0; i < v->r; i++)
      if (sci_u8len(v->cell[j * v->r + i]) > w) w = sci_u8len(v->cell[j * v->r + i]);
    for (i = 0; i < v->r; i++) {
      char *s0 = sci_sget(v, j * v->r + i), *s = sci_f_strip(s0);
      cr_buf b = {0};
      oc_idx pad = w - sci_width(s), a = f[0] == 'r' ? pad : (f[0] == 'c' ? pad / 2 : 0), k;
      cr_bputs(&b, "");
      for (k = 0; k < a; k++) cr_bputc(&b, ' ');
      cr_bputs(&b, s);
      for (k = a; k < pad; k++) cr_bputc(&b, ' ');
      sci_sset(r, j * v->r + i, b.s);
      free(b.s);
      free(s);
      free(s0);
    }
  }
  free(f);
  out[0] = r;
}
static OV *sci_ctype(const char *fn, int nin, OV **in, int (*f)(int)) {
  char *s = sci_argstr(fn, nin, in, 0);
  size_t n = strlen(s), i;
  OV *r = n ? oc_alloc(OC_LOGICAL, 1, (oc_idx)n) : oc_empty();
  for (i = 0; i < n; i++) r->re[i] = f((unsigned char)s[i]) != 0;
  free(s);
  return r;
}
SCB(isalphanum) { SCI_PRO; out[0] = sci_ctype("isalphanum", nin, in, isalnum); }
SCB(isdigit) { SCI_PRO; out[0] = sci_ctype("isdigit", nin, in, isdigit); }
SCB(isletter) { SCI_PRO; out[0] = sci_ctype("isletter", nin, in, isalpha); }
SCB(isnum) {
  OV *v = sci_need_str("isnum", nin, in, 0), *r;
  oc_idx i;
  SCI_PRO;
  r = oc_alloc(OC_LOGICAL, v->r, v->c);
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i), *e, *p;
    for (p = s; *p; p++)
      if (*p == 'd' || *p == 'D') *p = 'e';
    strtod(s, &e);
    r->re[i] = e != s && !*e;
    free(s);
  }
  out[0] = r;
}
SCB(emptystr) {
  SCI_PRO;
  if (nin == 0) out[0] = sci_str("");
  else if (nin == 1) out[0] = oc_numel(in[0]) ? sci_smat(in[0]->r, in[0]->c) : oc_empty();
  else out[0] = sci_smat((oc_idx)sci_argnum("emptystr", nin, in, 0), (oc_idx)sci_argnum("emptystr", nin, in, 1));
}
SCB(blanks) {
  double n = sci_argnum("blanks", nin, in, 0);
  OV *c;
  oc_idx i;
  SCI_PRO;
  c = n > 0 ? oc_alloc(OC_CHAR, 1, (oc_idx)n) : oc_strn("", 0);
  for (i = 0; i < oc_numel(c); i++) c->re[i] = ' ';
  out[0] = oc_cell_new(1, 1);
  oc_set(&out[0]->cell[0], c);
  out[0]->sk = SK_STR;
}
SCB(strncpy) {
  OV *v = sci_need_str("strncpy", nin, in, 0), *r = sci_smat(v->r, v->c);
  double n = sci_argnum("strncpy", nin, in, 1);
  oc_idx i;
  SCI_PRO;
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i);
    size_t *off;
    oc_idx m = sci_u8off(s, &off);
    if (n < (double)m) s[off[(oc_idx)n]] = 0;
    sci_sset(r, i, s);
    free(off);
    free(s);
  }
  out[0] = r;
}
static void sci_strfindish(const char *fn, int nin, OV **in, OV **out, int kind) {
  char *s = sci_argstr(fn, nin, in, 0), *q = sci_argstr(fn, nin, in, 1), *p = NULL;
  if (kind == 0) p = strstr(s, q);
  if (kind == 1) p = strchr(s, q[0]);
  if (kind == 2) p = strrchr(s, q[0]);
  if (kind < 3) out[0] = sci_str(p ? p : "");
  else out[0] = oc_scalar((double)(kind == 3 ? strcspn(s, q) : strspn(s, q)));
  free(s);
  free(q);
}
SCB(strstr) { SCI_PRO; sci_strfindish("strstr", nin, in, out, 0); }
SCB(strchr) { SCI_PRO; sci_strfindish("strchr", nin, in, out, 1); }
SCB(strrchr) { SCI_PRO; sci_strfindish("strrchr", nin, in, out, 2); }
SCB(strcspn) { SCI_PRO; sci_strfindish("strcspn", nin, in, out, 3); }
SCB(strspn) { SCI_PRO; sci_strfindish("strspn", nin, in, out, 4); }
static OV *sci_tobase(const OV *v, int base, double minlen) {
  OV *r;
  oc_idx i;
  size_t w = (size_t)minlen;
  char **t;
  if (!SCI_NUM(v)) oc_error("dec2base: Wrong type for input argument #1.");
  r = sci_smat(v->r, v->c);
  t = (char **)oc_malloc(sizeof(char *) * (size_t)(oc_numel(v) + 1));
  for (i = 0; i < oc_numel(v); i++) {
    char b[1100];
    int k = 1099;
    double x = floor(v->re[i]);
    if (x < 0) oc_error("dec2base: Wrong value for input argument #1: Must be positive.");
    b[k] = 0;
    do {
      int d = (int)fmod(x, base);
      b[--k] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
      x = floor(x / base);
    } while (x > 0 && k > 0);
    t[i] = oc_strdup(b + k);
    if (strlen(t[i]) > w) w = strlen(t[i]);
  }
  for (i = 0; i < oc_numel(v); i++) {
    cr_buf b = {0};
    size_t k;
    cr_bputs(&b, "");
    for (k = strlen(t[i]); k < w; k++) cr_bputc(&b, '0');
    cr_bputs(&b, t[i]);
    sci_sset(r, i, b.s);
    free(b.s);
    free(t[i]);
  }
  free(t);
  return r;
}
static OV *sci_frombase(OV *v, int base) {
  OV *r;
  oc_idx i;
  if (!SCI_ISSTR(v)) oc_error("base2dec: Wrong type for input argument #1: string expected.");
  r = oc_alloc(OC_DOUBLE, v->r, v->c);
  for (i = 0; i < oc_numel(v); i++) {
    char *s = sci_sget(v, i), *p;
    double x = 0;
    for (p = s; *p; p++) {
      int c = toupper((unsigned char)*p), d = c >= '0' && c <= '9' ? c - '0' : (c >= 'A' && c <= 'Z' ? c - 'A' + 10 : 99);
      if (*p == ' ') continue;
      if (d >= base) oc_error("base2dec: Wrong value for input argument #1.");
      x = x * base + d;
    }
    r->re[i] = x;
    free(s);
  }
  return r;
}
#define SCI_OPTN(k) (nin > (k) ? sci_argnum("dec2base", nin, in, k) : 0)
SCB(dec2bin) { SCI_PRO; sci_nargs("dec2bin", nin, 1, 2); out[0] = sci_tobase(in[0], 2, SCI_OPTN(1)); }
SCB(dec2hex) { SCI_PRO; sci_nargs("dec2hex", nin, 1, 2); out[0] = sci_tobase(in[0], 16, SCI_OPTN(1)); }
SCB(dec2oct) { SCI_PRO; sci_nargs("dec2oct", nin, 1, 2); out[0] = sci_tobase(in[0], 8, SCI_OPTN(1)); }
SCB(dec2base) { SCI_PRO; sci_nargs("dec2base", nin, 2, 3); out[0] = sci_tobase(in[0], (int)SCI_OPTN(1), SCI_OPTN(2)); }
SCB(bin2dec) { SCI_PRO; sci_nargs("bin2dec", nin, 1, 1); out[0] = sci_frombase(in[0], 2); }
SCB(hex2dec) { SCI_PRO; sci_nargs("hex2dec", nin, 1, 1); out[0] = sci_frombase(in[0], 16); }
SCB(oct2dec) { SCI_PRO; sci_nargs("oct2dec", nin, 1, 1); out[0] = sci_frombase(in[0], 8); }
SCB(base2dec) { SCI_PRO; sci_nargs("base2dec", nin, 2, 2); out[0] = sci_frombase(in[0], (int)SCI_OPTN(1)); }

/* ------------------------------------------------------------------ files and system */
SCB(mopen) { /* [fd, err] = mopen(file [, mode]) */
  char *f, *m;
  int d;
  FILE *h;
  SCI_PRO;
  sci_nargs("mopen", nin, 1, 3);
  f = sci_argstr("mopen", nin, in, 0);
  m = nin > 1 ? sci_argstr("mopen", nin, in, 1) : oc_strdup("rb");
  if (nin == 1) strcpy(m, "rb");
  for (d = 1; d < 256 && (sci_files[d] || d == 5 || d == 6); d++) {}
  h = d < 256 ? fopen(f, m) : NULL;
  if (!h) {
    if (nout < 2) oc_error("mopen: Cannot open file %s.", f);
    out[0] = oc_scalar(-1);
    out[1] = oc_scalar(-2);
  } else {
    sci_files[d] = h;
    free(sci_fnames[d]);
    sci_fnames[d] = oc_strdup(f);
    out[0] = oc_scalar(d);
    if (nout > 1) out[1] = oc_scalar(0);
  }
  free(f);
  free(m);
}
SCB(mclose) {
  int d, r = 0;
  SCI_PRO;
  if (nin == 0 || SCI_ISSTR(in[0])) {
    for (d = 1; d < 256; d++)
      if (sci_files[d]) {
        fclose(sci_files[d]);
        sci_files[d] = NULL;
      }
  } else {
    d = (int)sci_argnum("mclose", nin, in, 0);
    if (d < 1 || d >= 256 || !sci_files[d]) oc_error("mclose: No input file associated to logical unit %d.", d);
    r = fclose(sci_files[d]) ? -1 : 0;
    sci_files[d] = NULL;
  }
  if (nout > 0) out[0] = oc_scalar(r);
}
/* binary files: mget(n, type, fd) and friends; the type is [u](c|s|i|l|f|d)[l|b], b = big-endian */
typedef struct { int size, uns, flt, swap; } sci_btype;
static FILE *sci_optf(const char *fn, int nin, OV **in, int k) { /* unit argument k, by default the file opened last */
  int d;
  if (nin > k && !(oc_numel(in[k]) == 1 && SCI_NUM(in[k]) && in[k]->re[0] == -1)) return sci_getf(fn, in[k]);
  for (d = 255; d > 0; d--)
    if (sci_files[d]) return sci_files[d];
  oc_error("%s: No input file associated to logical unit %d.", fn, -1);
}
static sci_btype sci_btypeof(const char *fn, int nin, OV **in, int k, const char *def) {
  char *s = nin > k ? sci_argstr(fn, nin, in, k) : oc_strdup(def), *p = s;
  static const short one = 1;
  int big = 0, ok;
  sci_btype t = {0, 0, 0, 0};
  if (*p == 'u') t.uns = 1, p++;
  ok = *p && strchr("csilfd", *p) != NULL;
  if (ok) {
    t.size = *p == 'c' ? 1 : *p == 's' ? 2 : *p == 'i' || *p == 'f' ? 4 : 8;
    t.flt = *p == 'f' || *p == 'd';
    p++;
    if (*p == 'l' || *p == 'b') big = *p++ == 'b';
    ok = !*p;
  }
  free(s);
  if (!ok) oc_error("%s: Wrong value for input argument #%d: Format not recognized.", fn, k + 1);
  t.swap = big == *(const char *)&one;
  return t;
}
static void sci_bswap(unsigned char *b, const sci_btype *t) {
  int i;
  for (i = 0; t->swap && i < t->size / 2; i++) {
    unsigned char c = b[i];
    b[i] = b[t->size - 1 - i];
    b[t->size - 1 - i] = c;
  }
}
SCB(mget) {
  sci_btype t;
  FILE *f;
  oc_idx n, i;
  OV *r;
  SCI_PRO;
  sci_nargs("mget", nin, 1, 3);
  n = (oc_idx)sci_argnum("mget", nin, in, 0);
  t = sci_btypeof("mget", nin, in, 1, "l");
  f = sci_optf("mget", nin, in, 2);
  r = oc_alloc(OC_DOUBLE, 1, n > 0 ? n : 0);
  for (i = 0; i < n; i++) {
    unsigned char b[8];
    double d = 0;
    if (fread(b, 1, (size_t)t.size, f) != (size_t)t.size) break;
    sci_bswap(b, &t);
#define SCI_RD(ty) { ty x_; memcpy(&x_, b, sizeof x_); d = (double)x_; }
    if (t.flt) { if (t.size == 4) SCI_RD(float) else SCI_RD(double) }
    else if (t.size == 1) { if (t.uns) d = b[0]; else SCI_RD(signed char) }
    else if (t.size == 2) { if (t.uns) SCI_RD(uint16_t) else SCI_RD(int16_t) }
    else if (t.size == 4) { if (t.uns) SCI_RD(uint32_t) else SCI_RD(int32_t) }
    else { if (t.uns) SCI_RD(uint64_t) else SCI_RD(int64_t) }
#undef SCI_RD
    r->re[i] = d;
  }
  r->c = i;
  if (!i) {
    oc_unref(r);
    r = oc_empty();
  }
  out[0] = r;
}
SCB(mput) {
  sci_btype t;
  FILE *f;
  OV *v;
  oc_idx i;
  SCI_PRO;
  sci_nargs("mput", nin, 1, 3);
  if (!SCI_NUM(in[0])) oc_error("mput: Wrong type for input argument #%d: a real row vector expected.", 1);
  t = sci_btypeof("mput", nin, in, 1, "l");
  f = sci_optf("mput", nin, in, 2);
  v = sci_todouble(in[0]);
  for (i = 0; i < oc_numel(v); i++) {
    unsigned char b[8];
    double d = v->re[i];
    if (t.flt) {
      float x = (float)d;
      if (t.size == 4) memcpy(b, &x, 4);
      else memcpy(b, &d, 8);
    } else { /* the low bytes of the integer; an unsigned 64-bit value may exceed the signed range */
      uint64_t x = d >= 9223372036854775808.0 ? (uint64_t)d : (uint64_t)(int64_t)d;
      int k;
      for (k = 0; k < t.size; k++) b[t.swap == 0 && *(const char *)&(const short){1} == 0 ? t.size - 1 - k : k] = (unsigned char)(x >> (8 * k));
    }
    sci_bswap(b, &t);
    if (fwrite(b, 1, (size_t)t.size, f) != (size_t)t.size) oc_error("mput: Error while writing the file.");
  }
  oc_unref(v);
}
SCB(mgetstr) {
  FILE *f;
  size_t n;
  char *b;
  SCI_PRO;
  sci_nargs("mgetstr", nin, 1, 2);
  n = (size_t)fmax(sci_argnum("mgetstr", nin, in, 0), 0);
  f = sci_optf("mgetstr", nin, in, 1);
  b = (char *)oc_malloc(n + 1);
  n = fread(b, 1, n, f);
  b[n] = 0;
  out[0] = n ? sci_str(b) : oc_empty();
  free(b);
}
SCB(mputstr) {
  char *t;
  SCI_PRO;
  sci_nargs("mputstr", nin, 1, 2);
  t = sci_argstr("mputstr", nin, in, 0);
  fwrite(t, 1, strlen(t), sci_optf("mputstr", nin, in, 1));
  free(t);
}
SCB(mseek) { /* mseek(n [, fd [, "set" | "cur" | "end"]]) */
  int w = SEEK_SET;
  SCI_PRO;
  sci_nargs("mseek", nin, 1, 3);
  if (nin > 2) {
    char *t = sci_argstr("mseek", nin, in, 2);
    w = !strcmp(t, "cur") ? SEEK_CUR : !strcmp(t, "end") ? SEEK_END : SEEK_SET;
    free(t);
  }
  if (fseek(sci_optf("mseek", nin, in, 1), (long)sci_argnum("mseek", nin, in, 0), w)) oc_error("mseek: Error while opening, reading or writing.");
}
SCB(mtell) { SCI_PRO; sci_nargs("mtell", nin, 0, 1); out[0] = oc_scalar((double)ftell(sci_optf("mtell", nin, in, 0))); }
SCB(fileinfo) { /* [x, err] = fileinfo(file): 1 x 13 - size, mode, ids, times (4..8), device type, block size, blocks */
  struct stat st;
  char *n;
  int k, r;
  SCI_PRO;
  sci_nargs("fileinfo", nin, 1, 1);
  n = sci_argstr("fileinfo", nin, in, 0);
  r = stat(n, &st);
  free(n);
  if (r) out[0] = oc_empty();
  else {
    double d[13] = {0};
    d[0] = (double)st.st_size;
    d[1] = (double)st.st_mode;
    d[2] = (double)st.st_uid;
    d[3] = (double)st.st_gid;
    d[4] = (double)st.st_dev;
    d[5] = (double)st.st_mtime;
    d[6] = (double)st.st_ctime;
    d[7] = (double)st.st_atime;
    d[8] = (double)st.st_rdev;
#ifndef _WIN32
    d[9] = (double)st.st_blksize;
    d[10] = (double)st.st_blocks;
#endif
    out[0] = oc_alloc(OC_DOUBLE, 1, 13);
    for (k = 0; k < 13; k++) out[0]->re[k] = d[k];
  }
  if (nout > 1) out[1] = oc_scalar(r ? -1 : 0);
}
/* one record of a scanf format: the values become the columns of row `row` of the result */
static int sci_scan_line(const char *fn, const char *p, const char *fmt, OV **v, int maxv, const char **rest) {
  int n = 0, used;
  for (; *fmt; fmt++) {
    char sp[32];
    int k = 0, skip = 0;
    if (isspace((unsigned char)*fmt)) {
      while (isspace((unsigned char)*p)) p++;
      continue;
    }
    if (*fmt == '\\' && (fmt[1] == 'n' || fmt[1] == 't')) {
      fmt++;
      while (isspace((unsigned char)*p)) p++;
      continue;
    }
    if (*fmt != '%' || fmt[1] == '%') {
      if (*fmt == '%') fmt++;
      if (*p != *fmt) break;
      p++;
      continue;
    }
    sp[k++] = '%';
    fmt++;
    if (*fmt == '*') {
      skip = 1;
      fmt++;
    }
    while (isdigit((unsigned char)*fmt) && k < 10) sp[k++] = *fmt++;
    while (*fmt == 'l' || *fmt == 'h') fmt++;
    if (!*fmt) oc_error("%s: Wrong format string.", fn);
    if (strchr("diuxo", *fmt)) {
      long long x;
      snprintf(sp + k, sizeof sp - (size_t)k, "ll%c%%n", *fmt);
      used = 0;
      if (sscanf(p, sp, &x, &used) < 1) break;
      p += used;
      if (!skip && n < maxv) v[n++] = oc_scalar((double)x);
    } else if (strchr("feEgG", *fmt)) {
      double x;
      snprintf(sp + k, sizeof sp - (size_t)k, "lf%%n");
      used = 0;
      if (sscanf(p, sp, &x, &used) < 1) break;
      p += used;
      if (!skip && n < maxv) v[n++] = oc_scalar(x);
    } else if (*fmt == 's' || *fmt == 'c' || *fmt == '[') {
      char *b = (char *)oc_malloc(strlen(p) + 2), set[128];
      used = 0;
      if (*fmt == 's') snprintf(sp + k, sizeof sp - (size_t)k, "s%%n");
      else if (*fmt == 'c') snprintf(sp + k, sizeof sp - (size_t)k, "c%%n");
      else {
        size_t q = 1;
        while (fmt[q] && (fmt[q] != ']' || q == 1) && q < 100) q++;
        snprintf(set, sizeof set, "%.*s%.*s]%%n", k, sp, (int)q, fmt);
        fmt += q;
      }
      b[0] = b[1] = 0;
      if (sscanf(p, *fmt == ']' ? set : sp, b, &used) < 1) {
        free(b);
        break;
      }
      if (*fmt == 'c') b[used] = 0;
      p += used;
      if (!skip && n < maxv) v[n++] = sci_str(b);
      free(b);
    } else
      oc_error("%s: Wrong format string.", fn);
  }
  if (rest) *rest = p;
  return n;
}
/* [n, v1, v2, ...] or one row of values; -1 when the input is at its end */
static void sci_scan_out(int n, OV **v, int eof, int nout, OV **out) {
  int i;
  if (nout > 1) {
    out[0] = oc_scalar(n == 0 && eof ? -1 : n);
    for (i = 1; i < nout; i++) out[i] = i <= n ? v[i - 1] : oc_empty();
    return;
  }
  if (n == 0) {
    out[0] = oc_empty();
    return;
  }
  for (i = 1; i < n; i++)
    if (SCI_ISSTR(v[i]) != SCI_ISSTR(v[0])) { /* mixed types: a list of the columns */
      out[0] = sci_list_new(n);
      for (i = 0; i < n; i++) oc_set(&out[0]->cell[i], v[i]);
      return;
    }
  out[0] = sci_horzcat(n, v);
}
SCB(msscanf) {
  OV *v[64];
  int k = nin > 2 && SCI_NUM(in[0]) ? 1 : 0, n;
  char *s = sci_argstr("msscanf", nin, in, k), *f = sci_argstr("msscanf", nin, in, k + 1);
  SCI_PRO;
  n = sci_scan_line("msscanf", s, f, v, 64, NULL);
  sci_scan_out(n, v, !*s, nout, out);
  free(s);
  free(f);
}
static void sci_scan_file(const char *fn, FILE *h, OV *fmt, int nout, OV **out) {
  OV *v[64];
  char *f = sci_sget(fmt, 0);
  cr_buf b = {0};
  int c, n, eof = 1;
  cr_bputs(&b, "");
  while ((c = fgetc(h)) != EOF) {
    eof = 0;
    if (c == '\n') break;
    cr_bputc(&b, (char)c);
  }
  n = sci_scan_line(fn, b.s, f, v, 64, NULL);
  sci_scan_out(n, v, eof, nout, out);
  free(b.s);
  free(f);
}
SCB(mfscanf) { int k = nin > 2 ? 1 : 0; SCI_PRO; sci_nargs("mfscanf", nin, 2, 3); sci_scan_file("mfscanf", sci_getf("mfscanf", in[k]), sci_need_str("mfscanf", nin, in, k + 1), nout, out); }
SCB(mscanf) { SCI_PRO; fflush(stdout); sci_scan_file("mscanf", stdin, sci_need_str("mscanf", nin, in, nin - 1), nout, out); }
SCB(gettext) { SCI_PRO; sci_nargs("gettext", nin, 1, 2); out[0] = oc_ref(in[nin - 1]); }
SCB(filesep) { char t[2] = {SCI_SEP, 0}; SCI_PRO; out[0] = sci_str(t); }
SCB(mputl) { /* mputl(text, file name | unit) */
  FILE *f;
  oc_idx i;
  int own = 0;
  SCI_PRO;
  sci_nargs("mputl", nin, 2, 2);
  if (SCI_ISSTR(in[1])) {
    char *n = sci_sget(in[1], 0);
    f = fopen(n, "wt");
    if (!f) oc_error("mputl: Cannot open file %s.", n);
    free(n);
    own = 1;
  } else
    f = sci_getf("mputl", in[1]);
  if (!SCI_EMPTY0(in[0]))
    for (i = 0; i < oc_numel(sci_need_str("mputl", nin, in, 0)); i++) {
      char *s = sci_sget(in[0], i);
      fprintf(f, "%s\n", s);
      free(s);
    }
  if (own) fclose(f);
  if (nout > 0) out[0] = oc_logical(1);
}
SCB(mgetl) { /* mgetl(file name | unit [, count]) */
  FILE *f;
  cr_buf b = {0};
  int own = 0, c, any = 0;
  double lim = nin > 1 ? sci_argnum("mgetl", nin, in, 1) : -1, got = 0;
  SCI_PRO;
  sci_nargs("mgetl", nin, 1, 2);
  if (SCI_ISSTR(in[0])) {
    char *n = sci_sget(in[0], 0);
    f = fopen(n, "rb");
    if (!f) oc_error("mgetl: Cannot open file %s.", n);
    free(n);
    own = 1;
  } else
    f = sci_getf("mgetl", in[0]);
  cr_bputs(&b, "");
  while ((lim < 0 || got < lim) && (c = fgetc(f)) != EOF) {
    any = 1;
    if (c == '\r') continue;
    cr_bputc(&b, (char)c);
    if (c == '\n') got++;
  }
  if (own) fclose(f);
  if (any && b.n >= 3 && !memcmp(b.s, "\xEF\xBB\xBF", 3)) memmove(b.s, b.s + 3, b.n -= 3);
  out[0] = any ? sci_lines_of(b.s, b.n) : oc_empty();
  free(b.s);
}
SCB(meof) { FILE *f = sci_getf("meof", in[0]); SCI_PRO; out[0] = oc_scalar(feof(f) != 0); }
SCB(mdelete) {
  char *s = sci_argstr("mdelete", nin, in, 0);
  int r = remove(s);
  SCI_PRO;
  if (r && nout < 1) oc_warning("mdelete: cannot delete %s", s);
  if (nout > 0) out[0] = oc_logical(r == 0);
  free(s);
}
SCB(isfile) {
  OV *v = sci_need_str("isfile", nin, in, 0), *r = oc_alloc(OC_LOGICAL, v->r, v->c);
  oc_idx i;
  SCI_PRO;
  for (i = 0; i < oc_numel(v); i++) {
    OV *o[1] = {NULL};
    oc_bi_isfile(NULL, 1, &v->cell[i], 1, o);
    r->re[i] = o[0]->re[0];
    oc_unref(o[0]);
  }
  out[0] = r;
}
SCB(isdir) {
  OV *o[1] = {NULL};
  SCI_PRO;
  oc_bi_isfolder(NULL, 1, &sci_need_str("isdir", nin, in, 0)->cell[0], 1, o);
  out[0] = o[0];
}
static char *sci_native(char *s) { /* separators of this system, in place */
  char *p;
  for (p = s; *p; p++)
    if (*p == '/' || (*p == '\\' && SCI_SEP == '\\')) *p = SCI_SEP;
  return s;
}
SCB(fileparts) { /* [path, name, extension] = fileparts(f [, what]) */
  char *s = sci_native(sci_argstr("fileparts", nin, in, 0)), *b, *e, *w = NULL;
  OV *r[3];
  int k = -1;
  SCI_PRO;
  b = strrchr(s, SCI_SEP);
  b = b ? b + 1 : s;
  e = strrchr(b, '.');
  if (!e) e = b + strlen(b);
  r[0] = sci_mkstr(s, (size_t)(b - s));
  r[1] = sci_mkstr(b, (size_t)(e - b));
  r[2] = sci_str(e);
  if (nin > 1) {
    w = sci_argstr("fileparts", nin, in, 1);
    k = w[0] == 'p' ? 0 : (w[0] == 'f' ? 1 : 2);
    free(w);
  }
  if (k >= 0) out[0] = r[k];
  else
    for (k = 0; k < 3 && k < (nout ? nout : 1); k++) out[k] = r[k];
  free(s);
}
SCB(basename) {
  OV *o[3] = {0};
  SCI_PRO;
  sci_bi_fileparts(NULL, 1, in, 3, o);
  out[0] = o[1];
}
SCB(fullfile) {
  cr_buf b = {0};
  int k;
  SCI_PRO;
  cr_bputs(&b, "");
  for (k = 0; k < nin; k++) {
    char *s = sci_argstr("fullfile", nin, in, k);
    if (b.n && b.s[b.n - 1] != '/' && b.s[b.n - 1] != '\\') cr_bputc(&b, SCI_SEP);
    cr_bputs(&b, s);
    free(s);
  }
  sci_native(b.s);
  out[0] = sci_str(b.s);
  free(b.s);
}
SCB(pathconvert) {
  char *s = sci_native(sci_argstr("pathconvert", nin, in, 0));
  cr_buf b = {0};
  SCI_PRO;
  cr_bputs(&b, s);
  if ((nin < 2 || sci_istrue(in[1])) && b.n && b.s[b.n - 1] != SCI_SEP) cr_bputc(&b, SCI_SEP);
  out[0] = sci_str(b.s);
  free(b.s);
  free(s);
}
SCB(get_absolute_file_path) { /* folder of the running program */
  OV *v = oc_mfilename_full("x", 0);
  char *s = oc_to_cstr(v), *p;
  SCI_PRO;
  sci_native(s);
  p = strrchr(s, SCI_SEP);
  if (p) p[1] = 0;
  out[0] = sci_str(s);
  free(s);
  oc_unref(v);
}
SCB(getenv) {
  char *s = sci_argstr("getenv", nin, in, 0);
  const char *v = getenv(s);
  SCI_PRO;
  if (!v) {
    if (nin < 2) oc_error("getenv: Undefined environment variable %s.", s);
    out[0] = oc_ref(in[1]);
  } else
    out[0] = sci_str(v);
  free(s);
}
SCB(getos) {
  SCI_PRO;
#if defined(_WIN32)
  out[0] = sci_str("Windows");
#elif defined(__APPLE__)
  out[0] = sci_str("Darwin");
#else
  out[0] = sci_str("Linux");
#endif
  if (nout > 1) out[1] = sci_str("");
}
static double sci_ticv = 0;
SCB(tic) { SCI_PRO; sci_ticv = oc_now(); }
SCB(toc) { SCI_PRO; out[0] = oc_scalar(oc_now() - sci_ticv); }
SCB(timer) {
  static double last = 0;
  double t = oc_now();
  SCI_PRO;
  out[0] = oc_scalar(last ? t - last : 0);
  last = t;
}
SCB(getdate) { /* [year month week yday wday day hour min sec ms]; getdate("s") = seconds since the epoch */
  time_t t = time(NULL);
  struct tm *g;
  double w = oc_wall();
  SCI_PRO;
  if (nin > 0 && SCI_ISSTR(in[0])) {
    out[0] = oc_scalar(floor(w));
    return;
  }
  if (nin > 0) t = (time_t)sci_argnum("getdate", nin, in, 0);
  g = localtime(&t);
  out[0] = oc_alloc(OC_DOUBLE, 1, 10);
  out[0]->re[0] = g->tm_year + 1900;
  out[0]->re[1] = g->tm_mon + 1;
  out[0]->re[2] = (g->tm_yday + 7 - (g->tm_wday + 6) % 7 + 2) / 7;
  out[0]->re[3] = g->tm_yday + 1;
  out[0]->re[4] = g->tm_wday + 1;
  out[0]->re[5] = g->tm_mday;
  out[0]->re[6] = g->tm_hour;
  out[0]->re[7] = g->tm_min;
  out[0]->re[8] = g->tm_sec;
  out[0]->re[9] = nin ? 0 : floor((w - floor(w)) * 1000);
}
SCB(sleep) {
  OV *s = oc_scalar(sci_argnum("sleep", nin, in, 0) / 1000), *o[1] = {NULL};
  SCI_PRO;
  fflush(stdout);
  oc_bi_pause(NULL, 1, &s, 0, o);
  oc_unref(s);
}
SCB(getversion) { SCI_PRO; out[0] = sci_str("octc-" OCTC_RT_VERSION); }

/* ------------------------------------------------------------------ assertions */
static OC_NORETURN void sci_assert_fail(const char *msg) { oc_error_id("sci:10000", "%s", msg); }
SCB(assert_checkequal) {
  SCI_PRO;
  sci_nargs("assert_checkequal", nin, 2, 2);
  if (!sci_equal(in[0], in[1]) && !(SCI_NUM(in[0]) && SCI_NUM(in[1]) && in[0]->r == in[1]->r && in[0]->c == in[1]->c && in[0]->cls == in[1]->cls)) {
    char m[512], *a = sci_expr(in[0], 0, 100), *b = sci_expr(in[1], 0, 100);
    snprintf(m, sizeof m, "assert_checkequal: Assertion failed: expected = %s while computed = %s", b ? b : "", a ? a : "");
    sci_assert_fail(m);
  }
  if (!sci_equal(in[0], in[1])) {
    oc_idx i, d = 0, n = oc_numel(in[0]);
    char m[512], *a, *b;
    OV *x = in[0]->sp ? oc_sp_full(in[0]) : in[0], *y = in[1]->sp ? oc_sp_full(in[1]) : in[1];
    for (i = 0; i < n; i++) /* %nan matches %nan */
      if (!(x->re[i] == y->re[i] || (x->re[i] != x->re[i] && y->re[i] != y->re[i])) ||
          (x->im ? x->im[i] : 0) != (y->im ? y->im[i] : 0)) d++;
    if (d) {
      a = sci_expr(x, 0, 100);
      b = sci_expr(y, 0, 100);
      snprintf(m, sizeof m, "assert_checkequal: Assertion failed: expected = %s  while computed = %s (%lld values are different)",
               b ? b : "", a ? a : "", (long long)d);
      sci_assert_fail(m);
    }
  }
  if (nout > 0) out[0] = oc_logical(1);
}
SCB(assert_checktrue) {
  oc_idx i;
  SCI_PRO;
  sci_nargs("assert_checktrue", nin, 1, 1);
  if (in[0]->cls != OC_LOGICAL) oc_error("assert_checktrue: Wrong type for input argument #1: Boolean matrix expected.");
  for (i = 0; i < oc_numel(in[0]); i++)
    if (!in[0]->re[i]) {
      char m[128];
      snprintf(m, sizeof m, "assert_checktrue: Assertion failed: Entry %%F found in condition(%lld).", (long long)i + 1);
      sci_assert_fail(m);
    }
  if (nout > 0 || 1) out[0] = oc_logical(1);
}
SCB(assert_checkfalse) {
  oc_idx i;
  SCI_PRO;
  for (i = 0; i < oc_numel(in[0]); i++)
    if (in[0]->re[i]) sci_assert_fail("assert_checkfalse: Assertion failed: found true entry in condition.");
  out[0] = oc_logical(1);
}
SCB(assert_checkalmostequal) { /* (computed, expected [, reltol [, abstol]]) */
  double rt = nin > 2 && oc_numel(in[2]) ? sci_argnum("assert_checkalmostequal", nin, in, 2) : sqrt(2.220446049250313e-16),
         at = nin > 3 ? sci_argnum("assert_checkalmostequal", nin, in, 3) : 0;
  oc_idx i;
  SCI_PRO;
  sci_nargs("assert_checkalmostequal", nin, 2, 5);
  if (!SCI_NUM(in[0]) || !SCI_NUM(in[1]) || in[0]->r != in[1]->r || in[0]->c != in[1]->c)
    sci_assert_fail("assert_checkalmostequal: Incompatible input arguments #1 and #2: Same sizes expected");
  for (i = 0; i < oc_numel(in[0]); i++) {
    double a = in[0]->re[i], b = in[1]->re[i], ai = in[0]->im ? in[0]->im[i] : 0, bi = in[1]->im ? in[1]->im[i] : 0;
    if ((a != a && b != b) || (a == b && ai == bi)) continue;
    if (!(hypot(a - b, ai - bi) <= rt * hypot(b, bi) + at)) {
      char m[256];
      snprintf(m, sizeof m, "assert_checkalmostequal: Assertion failed: expected = %.10g while computed = %.10g", b, a);
      sci_assert_fail(m);
    }
  }
  out[0] = oc_logical(1);
}
