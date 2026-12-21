/*
 * sci_core.c - Scilab values, scoping, operators, indexing and assignment (part of octrt_sci.c).
 * Behaviour is checked against Scilab 2026.1; no Scilab source is used.
 * SPDX-License-Identifier: MIT
 */

/* ------------------------------------------------------------------ small helpers */
#define SCI_ISSTR(v) ((v)->sk == SK_STR)
#define SCI_ISPOLY(v) ((v)->sk == SK_POLY)
#define SCI_ISLIST(v) ((v)->sk >= SK_LIST && (v)->sk <= SK_MLIST)
#define SCI_ISTL(v) ((v)->sk == SK_TLIST || (v)->sk == SK_MLIST)
#define SCI_NUM(v) ((v)->cls <= OC_UINT64 && (v)->cls != OC_CHAR)
#define SCI_EMPTY0(v) ((v)->cls == OC_DOUBLE && oc_numel(v) == 0)
#define SCI_CPLX(v) ((v)->im != NULL)

/* set by the graphics layer (gui/gui_scilab.c) */
static OV *(*sci_hget_hook)(OV *h, const char *name);
static void (*sci_hset_hook)(OV *h, const char *name, OV *v);
static const char *(*sci_hname_hook)(const OV *h);
static void (*sci_hbody_hook)(const OV *h);
static OV *(*sci_gcbo_hook)(int fig);
const sci_cb_entry *oc_sci_cbs;
int oc_sci_ncbs;
int sci_aborting;
#define SCI_ISH(v) ((v)->sk == SK_HANDLE)

static OV *sci_mkstr(const char *s, size_t n) { /* 1x1 string matrix */
  OV *v = oc_cell_new(1, 1);
  oc_set(&v->cell[0], oc_strn(s, n));
  v->sk = SK_STR;
  return v;
}
static OV *sci_str(const char *s) { return sci_mkstr(s, strlen(s)); }
OV *sci_strn(const char *s, size_t n) { return sci_mkstr(s, n); }
static OV *sci_smat(oc_idx r, oc_idx c) { /* string matrix of "" */
  OV *v = oc_cell_new(r, c);
  oc_idx i, n = r * c;
  for (i = 0; i < n; i++) oc_set(&v->cell[i], oc_strn("", 0));
  v->sk = SK_STR;
  return v;
}
static void sci_sset(OV *v, oc_idx i, const char *s) { oc_set(&v->cell[i], oc_strn(s, strlen(s))); }
static char *sci_sget(const OV *v, oc_idx i) { return oc_to_cstr(v->cell[i]); }
static int sci_isstr1(const OV *v) { return SCI_ISSTR(v) && oc_numel(v) == 1; }

/* the string argument k (0-based) of builtin fn; malloc'd */
static char *sci_argstr(const char *fn, int nin, OV **in, int k) {
  if (k >= nin) oc_error("%s: Wrong number of input arguments.", fn);
  if (!sci_isstr1(in[k])) oc_error("%s: Wrong type for input argument #%d: string expected.", fn, k + 1);
  return sci_sget(in[k], 0);
}
static double sci_argnum(const char *fn, int nin, OV **in, int k) {
  if (k >= nin) oc_error("%s: Wrong number of input arguments.", fn);
  if (!SCI_NUM(in[k]) || oc_numel(in[k]) != 1)
    oc_error("%s: Wrong type for input argument #%d: a scalar expected.", fn, k + 1);
  if (in[k]->sp) {
    OV *f = oc_sp_full(in[k]);
    double x = f->re[0];
    oc_unref(f);
    return x;
  }
  return in[k]->re[0];
}
static void sci_nargs(const char *fn, int nin, int lo, int hi) {
  if (nin < lo || (hi >= 0 && nin > hi)) {
    if (lo == hi) oc_error("%s: Wrong number of input argument(s): %d expected.", fn, lo);
    oc_error("%s: Wrong number of input arguments: %d to %d expected.", fn, lo, hi);
  }
}
static OV *sci_list_new(oc_idx n) {
  OV *v = oc_cell_new(1, n);
  v->sk = SK_LIST;
  return v;
}
static OV *sci_void(void) {
  OV *v = oc_empty();
  v->sk = SK_VOID;
  return v;
}
OV *sci_named(const char *name, OV *v) {
  OV *w = oc_cell_new(1, 2);
  oc_set(&w->cell[0], oc_strn(name, strlen(name)));
  oc_set(&w->cell[1], oc_ref(v));
  w->sk = SK_NAMED;
  return w;
}
static OV *sci_mark(OV *r, const OV *like) { /* give a cell result the Scilab type of its source */
  if (r->cls == OC_CELL && like->cls == OC_CELL && r != like) {
    r->sk = like->sk;
    memcpy(r->pv, like->pv, sizeof r->pv);
  } else if (like->sk == SK_HANDLE && r->cls == OC_DOUBLE && r != like) {
    r = oc_unique(&r);
    r->sk = SK_HANDLE;
  }
  return r;
}
/* tlist helpers */
static const char *sci_tltype(const OV *v) { /* rotating buffer */
  static char buf[4][64];
  static int k;
  char *s, *o;
  if (!oc_numel(v) || !SCI_ISSTR(v->cell[0]) || !oc_numel(v->cell[0])) return "";
  s = sci_sget(v->cell[0], 0);
  o = buf[k = (k + 1) & 3];
  snprintf(o, 64, "%s", s);
  free(s);
  return o;
}
static oc_idx sci_tlfield(const OV *v, const char *name) { /* cell index of a field or -1 */
  OV *h = oc_numel(v) ? v->cell[0] : NULL;
  oc_idx i, n;
  if (!h || !SCI_ISSTR(h)) return -1;
  n = oc_numel(h);
  for (i = 1; i < n; i++)
    if (oc_str_eq(h->cell[i], name)) return i;
  return -1;
}
static int sci_israt(const OV *v) { return v->sk == SK_TLIST && oc_numel(v) >= 3 && !strcmp(sci_tltype(v), "r"); }

/* ------------------------------------------------------------------ errors */
int sci_errcode(void) {
  if (cr_err_id && !strncmp(cr_err_id, "sci:", 4)) return atoi(cr_err_id + 4);
  return 999;
}
OC_NORETURN void sci_abort_exit(void) { /* abort: the script ends, its windows stay in service */
  while (oc_tb_top && oc_tb_top->prev) oc_tb_top = oc_tb_top->prev;
  sci_script_end();
  oc_exit(0);
}
void sci_script_end(void) {
  if (oc_hook_main_end) oc_hook_main_end();
}
OC_NORETURN void sci_undefined(const char *name) { oc_error("Undefined variable: %s", name); }

void sci_error_report(const char *msg) {
  int i;
  for (i = 0; i < cr_err_ntb; i++) {
    int script = cr_err_tb[i].name[0] == '@'; /* the compiler marks scripts and executed files */
    fprintf(stderr, script ? "at line %5d of executed file %s\n" : "at line %5d of function %s\n",
            cr_err_tb[i].line, cr_err_tb[i].name + script);
  }
  fprintf(stderr, "\n%s\n", msg);
}

static const char *sci_letter(const OV *v) { /* type code used in overloading function names */
  if (v->sk == SK_STR) return "c";
  if (v->sk == SK_POLY) return "p";
  if (v->sk == SK_LIST) return "l";
  if (SCI_ISTL(v)) return sci_tltype(v);
  if (SCI_ISH(v)) return "h";
  if (v->sp) return v->cls == OC_LOGICAL ? "spb" : "sp";
  if (v->cls == OC_DOUBLE) return "s";
  if (v->cls == OC_LOGICAL) return "b";
  if (oc_isint_cls(v->cls)) return "i";
  if (v->cls == OC_STRUCT) return "st";
  if (v->cls == OC_CELL) return "ce";
  if (v->cls == OC_FUNC) return "mc";
  return "s";
}
/* operator codes of Scilab's overloading names, indexed by OC_OP_* */
static const char *const sci_opcode[] = {"a", "s", "m", "r", "l", "p", "x", "d", "q", "j", "1", "3", "2", "4", "o", "n", "h", "g"};
static const char *const sci_opsym[] = {"+", "-", "*", "/", "\\", "^", ".*", "./", ".\\", ".^", "<", "<=", ">", ">=", "==", "<>", "&", "|"};

/* user-defined %a_op_b, else Scilab's error; b may be NULL for unary operators */
static OV *sci_overload(const char *op, OV *a, OV *b) {
  char nm[200];
  oc_fn f;
  OV *in[2];
  if (b) snprintf(nm, sizeof nm, "%%%s_%s_%s", sci_letter(a), op, sci_letter(b));
  else snprintf(nm, sizeof nm, "%%%s_%s", sci_letter(a), op);
  f = oc_lookup_fn(nm);
  if (!f) oc_error("Undefined operation for the given operands.\ncheck or define function %s for overloading.", nm);
  in[0] = a;
  in[1] = b;
  return oc_call1(f, nm, b ? 2 : 1, in);
}
static int sci_has_overload(const char *op, const OV *a);
/* %type_name(a [, b]) when the program defines it, else NULL */
static OV *sci_try_overload(const char *op, OV *a, OV *b) {
  OV *in[2], *r;
  char nm[200];
  if (!sci_has_overload(op, a)) return NULL;
  snprintf(nm, sizeof nm, "%%%s_%s", sci_letter(a), op);
  in[0] = a;
  in[1] = b;
  r = oc_call1(oc_lookup_fn(nm), nm, b ? 2 : 1, in);
  return r;
}
static int sci_has_overload(const char *op, const OV *a) {
  char nm[200];
  snprintf(nm, sizeof nm, "%%%s_%s", sci_letter(a), op);
  return oc_lookup_fn(nm) != NULL;
}

/* ------------------------------------------------------------------ variables and scopes */
static OV **sci_find_from(oc_tbf *f, const char *name) {
  for (; f; f = f->prev) {
    int i;
    for (i = 0; i < f->ng; i++)
      if (!strcmp(f->gn[i], name)) return oc_global(name);
    if (!f->vl) continue;
    for (i = 0; i < f->nv; i++)
      if (f->vl[i] && !strcmp(f->vn[i], name)) return &f->vl[i];
  }
  return NULL;
}
static OV *sci_predef[16];
OV *sci_const(const char *name) {
  static const char *const nm[] = {"%pi", "%e", "%eps", "%i", "%inf", "%nan", "%t", "%f", "%s", "%z",
                                   "%T", "%F", "%io", "%tk", "%gui", "%fftw"};
  int k;
  if (!strcmp(name, "$")) { /* the size of whatever gets indexed, as a polynomial */
    static OV *d;
    if (!d) {
      d = oc_cell_new(1, 1);
      oc_set(&d->cell[0], oc_alloc(OC_DOUBLE, 1, 2));
      d->cell[0]->re[1] = 1;
      d->sk = SK_POLY;
      strcpy(d->pv, "$");
    }
    return oc_ref(d);
  }
  if (!strcmp(name, "gcbo")) return sci_gcbo_hook ? sci_gcbo_hook(0) : NULL;
  if (name[0] != '%') { /* directories known to every Scilab session */
    char b[1024];
    size_t l;
    const char *t;
    if (!strcmp(name, "SCI")) { /* there is no Scilab installation behind a compiled program */
      t = getenv("SCI");
      return sci_str(t ? t : "SCI");
    }
    if (strcmp(name, "TMPDIR") && strcmp(name, "home")) return NULL;
    t = name[0] == 'T' ? getenv("TMPDIR") : getenv("HOME");
    if (!t) t = name[0] == 'T' ? getenv("TEMP") : getenv("USERPROFILE");
    snprintf(b, sizeof b, "%s", t ? t : "/tmp");
    l = strlen(b);
    if (l > 1 && (b[l - 1] == '/' || b[l - 1] == '\\')) b[l - 1] = 0;
    return sci_str(b);
  }
  for (k = 0; k < 16; k++)
    if (!strcmp(name, nm[k])) break;
  if (k == 16) {
    if (!strcmp(name, "%Inf")) k = 4;
    else if (!strcmp(name, "%Nan") || !strcmp(name, "%NaN")) k = 5;
    else return NULL;
  }
  if (!sci_predef[k]) {
    OV *v;
    switch (k) {
      case 0: v = oc_scalar(3.14159265358979323846); break;
      case 1: v = oc_scalar(2.71828182845904523536); break;
      case 2: v = oc_scalar(2.2204460492503131e-16); break;
      case 3: v = oc_complex(0, 1); break;
      case 4: v = oc_scalar(INFINITY); break;
      case 5: v = oc_scalar(NAN); break;
      case 6: case 10: v = oc_logical(1); break;
      case 8: case 9: {
        v = oc_cell_new(1, 1);
        oc_set(&v->cell[0], oc_alloc(OC_DOUBLE, 1, 2));
        v->cell[0]->re[1] = 1;
        v->sk = SK_POLY;
        strcpy(v->pv, k == 8 ? "s" : "z");
        break;
      }
      case 12:
        v = oc_alloc(OC_DOUBLE, 1, 2);
        v->re[0] = 5;
        v->re[1] = 6;
        break;
      default: v = oc_logical(0); break;
    }
    sci_predef[k] = v;
  }
  return oc_ref(sci_predef[k]);
}
OV *sci_lookup(const char *name) {
  OV **s = sci_find_from(oc_tb_top, name), *c;
  oc_fn f;
  if (s && *s) return oc_ref(*s);
  if ((c = sci_const(name)) != NULL) return c;
  if ((f = oc_lookup_fn(name)) != NULL) return oc_fhandle(f, name);
  sci_undefined(name);
}
OV *sci_var_at(OV *v, const char *name, int line, int col) {
  (void)line;
  (void)col;
  if (v) {
    v->refc++;
    return v;
  }
  return sci_lookup(name);
}

void sci_fetch(OV **slot, const char *name) {
  if (!*slot) {
    OV **s = sci_find_from(oc_tb_top, name);
    if (s && *s) *slot = oc_ref(*s);
  }
}
void sci_range_check(OV *a, OV *b, OV *c, int *cls) {
  if (!SCI_NUM(a) || !SCI_NUM(c) || (b && !SCI_NUM(b))) oc_error("Undefined operation for the given operands.");
  if (oc_isint_cls(a->cls)) *cls = a->cls;
  else if (oc_isint_cls(c->cls)) *cls = c->cls;
}

/* bind call arguments, positional and name=value, to the parameter slots */
void sci_bind(const char *fname, int nin, OV **in, int np, const char *const *pn, const int *slot, OV **L, int vararg) {
  int i, k;
  if (nin > np && !vararg) oc_error("Wrong number of input arguments.");
  for (i = 0; i < nin; i++) {
    if (in[i]->sk == SK_NAMED) {
      for (k = 0; k < np; k++)
        if (oc_str_eq(in[i]->cell[0], pn[k])) break;
      if (k == np) {
        if (vararg) continue;
        oc_error("Wrong named argument for function '%s'.", fname);
      }
      oc_set(&L[slot[k]], oc_ref(in[i]->cell[1]));
    } else if (i < np && in[i]->sk != SK_VOID)
      oc_set(&L[slot[i]], oc_ref(in[i]));
  }
}
OV *sci_varargs(int nin, OV **in, int np) {
  int i, n = nin > np ? nin - np : 0;
  OV *l = sci_list_new(n);
  for (i = 0; i < n; i++) oc_set(&l->cell[i], oc_ref(in[np + i]->sk == SK_NAMED ? in[np + i]->cell[1] : in[np + i]));
  return l;
}
/* output variable `vname`: its own value, or like any name one from the calling contexts */
void sci_need_out(OV **out, int i, OV *v, const char *vname, const char *fname, int required) {
  if (!v) {
    OV **s = sci_find_from(oc_tb_top, vname);
    if (s && *s) v = *s;
  }
  if (v) out[i] = oc_ref(v);
  else if (required) oc_error("Undefined variable '%s' in function '%s'.", vname, fname);
}

/* ------------------------------------------------------------------ integers */
static double sci_wrap(int cls, double x) { /* conversion to an integer type: truncate, then wrap around */
  double m, lo;
  int bits, sgn;
  switch (cls) {
    case OC_INT8: bits = 8; sgn = 1; break;
    case OC_UINT8: bits = 8; sgn = 0; break;
    case OC_INT16: bits = 16; sgn = 1; break;
    case OC_UINT16: bits = 16; sgn = 0; break;
    case OC_INT32: bits = 32; sgn = 1; break;
    case OC_UINT32: bits = 32; sgn = 0; break;
    case OC_INT64: bits = 64; sgn = 1; break;
    case OC_UINT64: bits = 64; sgn = 0; break;
    default: return x;
  }
  if (x != x) return 0;
  if (x - x != 0) return x > 0 ? oc_intmax(cls) : oc_intmin(cls);
  x = x < 0 ? ceil(x) : floor(x);
  m = ldexp(1, bits);
  lo = sgn ? -ldexp(1, bits - 1) : 0;
  if (x >= lo && x < lo + m) return x + 0.0;
  x = fmod(x - lo, m);
  if (x < 0) x += m;
  return x + lo;
}
static OV *sci_toint(const OV *v, int cls) {
  OV *r;
  oc_idx i, n = oc_numel(v);
  if (!SCI_NUM(v)) oc_error("%s: Wrong type for input argument #1.", oc_class_name(cls));
  if (n == 0) return oc_empty();
  r = oc_alloc((oc_class)cls, v->r, v->c);
  if (v->sp) {
    OV *f = oc_sp_full(v);
    for (i = 0; i < n; i++) r->re[i] = sci_wrap(cls, f->re[i]);
    oc_unref(f);
  } else
    for (i = 0; i < n; i++) r->re[i] = sci_wrap(cls, v->re[i]);
  oc_copy_dims(r, v);
  return r;
}
static int sci_intrank(int c) { return (c - OC_INT8) / 2; } /* 0..3 for 8..64 bits */
static int sci_intres(int a, int b) { /* the wider type wins; at equal width the unsigned one */
  if (!oc_isint_cls(a)) return b;
  if (!oc_isint_cls(b)) return a;
  if (sci_intrank(a) != sci_intrank(b)) return sci_intrank(a) > sci_intrank(b) ? a : b;
  return a > b ? a : b;
}
static OV *sci_todouble(const OV *v) {
  OV *r;
  if (v->sp) return oc_sp_full(v);
  r = oc_copy(v);
  if (r->cls != OC_DOUBLE && SCI_NUM(r)) r->cls = OC_DOUBLE;
  return r;
}

static void sci_checkdims(int op, const OV *a, const OV *b) {
  char da[64];
  if (oc_numel(a) == 1 || oc_numel(b) == 1) return;
  if (a->r == b->r && a->c == b->c && oc_ndims(a) == oc_ndims(b)) return;
  snprintf(da, sizeof da, "%s", oc_dims_str(a));
  oc_error("Operator %s: Wrong dimensions for operation [%s] %s [%s], same dimensions expected.", sci_opsym[op], da,
           sci_opsym[op], oc_dims_str(b));
}

static OV *sci_int_binary(int op, OV *a, OV *b) {
  int cls = sci_intres(a->cls, b->cls);
  OV *x, *y, *r;
  oc_idx i, n;
  int sx, sy;
  if (op >= OC_OP_LT && op <= OC_OP_NE) {
    OV *da = sci_todouble(a), *db = sci_todouble(b);
    r = oc_binary(op, da, db);
    oc_unref(da);
    oc_unref(db);
    return r;
  }
  if (a->im || b->im) oc_error("Undefined operation for the given operands.\ncheck or define function %%%s_%s_%s for overloading.",
                               sci_letter(a), sci_opcode[op], sci_letter(b));
  x = sci_toint(a, cls);
  y = sci_toint(b, cls);
  sx = oc_numel(x) == 1;
  sy = oc_numel(y) == 1;
  if ((op == OC_OP_MUL && !sx && !sy) || (op == OC_OP_POW && !(sx && sy))) {
    OV *t;
    x->cls = y->cls = OC_DOUBLE;
    t = op == OC_OP_MUL ? sci_binary(op, x, y) : oc_binary(op, x, y);
    r = sci_toint(t, cls);
    oc_unref(t);
    oc_unref(x);
    oc_unref(y);
    return r;
  }
  sci_checkdims(op, x, y);
  r = oc_alloc((oc_class)cls, sx ? y->r : x->r, sx ? y->c : x->c);
  n = oc_numel(r);
  for (i = 0; i < n; i++) {
    double p = x->re[sx ? 0 : i], q = y->re[sy ? 0 : i], z = 0;
    switch (op) {
      case OC_OP_ADD: z = p + q; break;
      case OC_OP_SUB: z = p - q; break;
      case OC_OP_MUL: case OC_OP_EMUL: z = p * q; break;
      case OC_OP_DIV: case OC_OP_EDIV: z = q == 0 ? 0 : p / q; break;
      case OC_OP_LDIV: case OC_OP_ELDIV: z = p == 0 ? 0 : q / p; break;
      case OC_OP_POW: case OC_OP_EPOW: z = pow(p, q); break;
      case OC_OP_AND: z = (double)((int64_t)p & (int64_t)q); break;
      case OC_OP_OR: z = (double)((int64_t)p | (int64_t)q); break;
      default: break;
    }
    r->re[i] = sci_wrap(cls, z);
  }
  oc_copy_dims(r, sx ? y : x);
  oc_unref(x);
  oc_unref(y);
  return r;
}

/* ------------------------------------------------------------------ equality */
static OV *sci_boolfill(oc_idx r, oc_idx c, int b) {
  OV *v = oc_alloc(OC_LOGICAL, r, c);
  oc_idx i, n = r * c;
  for (i = 0; i < n; i++) v->re[i] = b;
  return v;
}
static OV *sci_poly_binary(int op, OV *a, OV *b);
static OV *sci_rat_binary(int op, OV *a, OV *b);
static OV *sci_topoly(const OV *v, const char *var);

static int sci_equal(const OV *a, const OV *b) { /* whole-value equality (isequal, struct ==) */
  oc_idx i, n = oc_numel(a);
  int f;
  if (a == b && a->cls != OC_DOUBLE) return 1;
  if (SCI_NUM(a) && SCI_NUM(b)) {
    if ((a->cls == OC_LOGICAL) != (b->cls == OC_LOGICAL)) return 0;
    if (n == 0 && oc_numel(b) == 0) return 1;
    return oc_isequal(a, b);
  }
  if (a->sk != b->sk || a->cls != b->cls) {
    if (SCI_ISPOLY(a) && b->cls == OC_DOUBLE) {
      OV *t = sci_topoly(b, a->pv);
      f = sci_equal(a, t);
      oc_unref(t);
      return f;
    }
    if (SCI_ISPOLY(b) && a->cls == OC_DOUBLE) return sci_equal(b, a);
    return 0;
  }
  if (a->r != b->r || a->c != b->c) return 0;
  if (a->cls == OC_CHAR) return oc_isequal(a, b);
  if (a->cls == OC_CELL) {
    for (i = 0; i < n; i++)
      if (!sci_equal(a->cell[i], b->cell[i])) return 0;
    return 1;
  }
  if (a->cls == OC_STRUCT) {
    if (a->nf != b->nf) return 0;
    for (f = 0; f < a->nf; f++) {
      int g = oc_struct_findfield(b, a->fn[f]);
      if (g < 0) return 0;
      for (i = 0; i < n; i++)
        if (!sci_equal(a->sv[f * n + i], b->sv[g * n + i])) return 0;
    }
    return 1;
  }
  if (a->cls == OC_FUNC) return a->f && b->f && a->f->fn == b->f->fn;
  return oc_isequal(a, b);
}

static OV *sci_eq(int op, OV *a, OV *b) {
  int ne = op == OC_OP_NE;
  oc_idx i, n;
  if (SCI_ISH(a) != SCI_ISH(b) && oc_numel(a) && oc_numel(b)) return oc_logical(ne);
  if (SCI_ISLIST(a) || SCI_ISLIST(b)) {
    if (SCI_ISTL(a) || SCI_ISTL(b)) {
      char nm[160];
      snprintf(nm, sizeof nm, "%%%s_%s_%s", sci_letter(a), sci_opcode[op], sci_letter(b));
      if (oc_lookup_fn(nm)) return sci_overload(sci_opcode[op], a, b);
      if (sci_israt(a) && sci_israt(b)) return oc_logical(sci_equal(a, b) != ne);
    }
    if (a->sk != b->sk || oc_numel(a) != oc_numel(b)) return oc_logical(ne);
    if ((n = oc_numel(a)) == 0) return oc_logical(!ne);
    {
      OV *r = sci_boolfill(1, n, 0);
      for (i = 0; i < n; i++) r->re[i] = sci_equal(a->cell[i], b->cell[i]) != ne;
      return r;
    }
  }
  if (a->cls == OC_CELL && b->cls == OC_CELL && a->sk == b->sk && a->sk != SK_POLY) {
    int sa = oc_numel(a) == 1, sb = oc_numel(b) == 1;
    const OV *g = sa ? b : a;
    OV *r;
    if (!sa && !sb && (a->r != b->r || a->c != b->c)) return oc_logical(ne);
    r = sci_boolfill(g->r, g->c, 0);
    n = oc_numel(g);
    for (i = 0; i < n; i++) r->re[i] = sci_equal(a->cell[sa ? 0 : i], b->cell[sb ? 0 : i]) != ne;
    return n ? r : (oc_unref(r), oc_logical(!ne));
  }
  if (a->sk == SK_POLY || b->sk == SK_POLY) {
    if ((a->sk == SK_POLY || a->cls == OC_DOUBLE) && (b->sk == SK_POLY || b->cls == OC_DOUBLE)) return sci_poly_binary(op, a, b);
    return oc_logical(ne);
  }
  if (!SCI_NUM(a) || !SCI_NUM(b) || (a->cls == OC_LOGICAL) != (b->cls == OC_LOGICAL)) {
    if (a->cls == b->cls && a->sk == b->sk) return oc_logical(sci_equal(a, b) != ne);
    return oc_logical(ne); /* different types are never equal */
  }
  if (oc_numel(a) == 0 && oc_numel(b) == 0) return oc_logical(!ne);
  if (oc_numel(a) == 0 || oc_numel(b) == 0) return oc_logical(ne);
  if (oc_numel(a) != 1 && oc_numel(b) != 1 && (a->r != b->r || a->c != b->c || oc_ndims(a) != oc_ndims(b))) return oc_logical(ne);
  if (oc_isint_cls(a->cls) || oc_isint_cls(b->cls)) return sci_int_binary(op, a, b);
  return oc_binary(op, a, b);
}

/* ------------------------------------------------------------------ operators */
static OV *sci_strcat2(OV *a, OV *b) { /* "x"+"y": elementwise, a row and a column broadcast */
  oc_idx r = a->r > b->r ? a->r : b->r, c = a->c > b->c ? a->c : b->c, i, j;
  OV *z;
  if ((a->r != r && a->r != 1) || (b->r != r && b->r != 1) || (a->c != c && a->c != 1) || (b->c != c && b->c != 1))
    sci_checkdims(OC_OP_ADD, a, b);
  z = sci_smat(r, c);
  for (j = 0; j < c; j++)
    for (i = 0; i < r; i++) {
      OV *p = a->cell[(a->c == 1 ? 0 : j) * a->r + (a->r == 1 ? 0 : i)];
      OV *q = b->cell[(b->c == 1 ? 0 : j) * b->r + (b->r == 1 ? 0 : i)];
      oc_idx np = oc_numel(p), nq = oc_numel(q);
      OV *t = np + nq ? oc_alloc(OC_CHAR, 1, np + nq) : oc_strn("", 0);
      if (np) memcpy(t->re, p->re, sizeof(double) * (size_t)np);
      if (nq) memcpy(t->re + np, q->re, sizeof(double) * (size_t)nq);
      oc_set(&z->cell[j * r + i], t);
    }
  return z;
}

/* A \ b for rank-deficient or non-square A: the basic solution from a QR factorization with column
 * pivoting, as Scilab gives; NULL when the ordinary solver applies */
static OV *sci_basic_solve(OV *a, OV *b) {
  OV *o[3] = {0}, *y, *x, *qt;
  oc_idx m = a->r, n = a->c, k = m < n ? m : n, r = 0, i, j, c;
  double tol;
  if (a->im || b->im || !k) return NULL;
  if (m == n) {
    OV *q[1] = {NULL};
    double rc;
    oc_bi_rcond(NULL, 1, &a, 1, q);
    rc = q[0]->re[0];
    oc_unref(q[0]);
    if (rc > 2.220446049250313e-16) return NULL;
  }
  oc_bi_qr(NULL, 1, &a, 3, o); /* a * P = Q * R */
  tol = (double)(m > n ? m : n) * 2.220446049250313e-16 * fabs(o[1]->re[0]);
  while (r < k && fabs(o[1]->re[r * m + r]) > tol) r++;
  if (m > n && r == n) { /* full column rank: plain least squares */
    for (i = 0; i < 3; i++) oc_unref(o[i]);
    return NULL;
  }
  qt = oc_transpose(o[0], 0);
  y = oc_binary(OC_OP_MUL, qt, b);
  x = oc_alloc(OC_DOUBLE, n, b->c);
  for (c = 0; c < b->c; c++) {
    for (i = r - 1; i >= 0; i--) {
      double s = y->re[c * y->r + i];
      for (j = i + 1; j < r; j++) s -= o[1]->re[j * m + i] * y->re[c * y->r + j];
      y->re[c * y->r + i] = s / o[1]->re[i * m + i];
    }
    for (j = 0; j < r; j++)
      for (i = 0; i < n; i++)
        if (o[2]->re[j * n + i] != 0) x->re[c * n + i] = y->re[c * y->r + j];
  }
  oc_unref(qt);
  oc_unref(y);
  for (i = 0; i < 3; i++) oc_unref(o[i]);
  return x;
}
/* arithmetic with a complex operand stays complex, even when the imaginary part is zero */
static OV *sci_num_binary(int op, OV *a, OV *b) {
  OV *r;
  if ((op == OC_OP_POW || op == OC_OP_EPOW) && a->im && !b->im && oc_numel(b) == 1 && (op == OC_OP_EPOW || oc_numel(a) == 1) &&
      b->re[0] == floor(b->re[0]) && fabs(b->re[0]) <= 1024) { /* integer powers by multiplication: %i^2 is exactly -1 */
    oc_idx i;
    r = oc_alloc_cplx(OC_DOUBLE, a->r, a->c);
    for (i = 0; i < oc_numel(a); i++) {
      double x = a->re[i], y = a->im[i], p = 1, q = 0, t;
      int k = (int)fabs(b->re[0]);
      for (; k; k >>= 1) {
        if (k & 1) {
          t = p * x - q * y;
          q = p * y + q * x;
          p = t;
        }
        t = x * x - y * y;
        y = 2 * x * y;
        x = t;
      }
      if (b->re[0] < 0) {
        t = p * p + q * q;
        p = p / t;
        q = -q / t;
      }
      r->re[i] = p;
      r->im[i] = q;
    }
    oc_copy_dims(r, a);
    return r;
  }
  if (op == OC_OP_LDIV && oc_numel(a) != 1 && !a->sp && !b->sp && (r = sci_basic_solve(a, b)) != NULL) return r;
  if (op == OC_OP_DIV && oc_numel(b) != 1 && !a->sp && !b->sp) {
    OV *at = oc_transpose(a, 1), *bt = oc_transpose(b, 1);
    r = sci_basic_solve(bt, at);
    oc_unref(at);
    oc_unref(bt);
    if (r) {
      oc_set(&r, oc_transpose(r, 1));
      return r;
    }
  }
  r = oc_binary(op, a, b);
  if ((a->im || b->im) && !r->im && r->cls == OC_DOUBLE && !r->sp && op <= OC_OP_EPOW && oc_numel(r)) {
    if (r->refc > 1) {
      OV *t = oc_copy(r);
      oc_unref(r);
      r = t;
    }
    oc_make_complex(r);
  }
  return r;
}

OV *sci_binary(int op, OV *a, OV *b) {
  if (a->cls == OC_DOUBLE && b->cls == OC_DOUBLE && !a->sk && !b->sk && !a->im && !b->im && a->re && b->re) {
    if (oc_numel(a) == 1 && oc_numel(b) == 1) { /* the common scalar case */
      double x = a->re[0], y = b->re[0];
      switch (op) {
        case OC_OP_ADD: return oc_scalar(x + y);
        case OC_OP_SUB: return oc_scalar(x - y);
        case OC_OP_MUL: case OC_OP_EMUL: return oc_scalar(x * y);
        case OC_OP_DIV: case OC_OP_EDIV: return oc_scalar(x / y);
        case OC_OP_LT: return oc_logical(x < y);
        case OC_OP_LE: return oc_logical(x <= y);
        case OC_OP_GT: return oc_logical(x > y);
        case OC_OP_GE: return oc_logical(x >= y);
        case OC_OP_EQ: return oc_logical(x == y);
        case OC_OP_NE: return oc_logical(x != y);
        default: break;
      }
    }
  }
  if (a->sk == SK_VOID || b->sk == SK_VOID) oc_error("Undefined operation for the given operands.");
  if (op == OC_OP_EQ || op == OC_OP_NE) return sci_eq(op, a, b);
  if (SCI_ISH(a) || SCI_ISH(b)) return sci_overload(sci_opcode[op], a, b);
  if (SCI_ISTL(a) || SCI_ISTL(b)) {
    char nm[160];
    snprintf(nm, sizeof nm, "%%%s_%s_%s", sci_letter(a), sci_opcode[op], sci_letter(b));
    if (!oc_lookup_fn(nm) && (sci_israt(a) || sci_israt(b))) return sci_rat_binary(op, a, b);
    return sci_overload(sci_opcode[op], a, b);
  }
  if (SCI_ISSTR(a) || SCI_ISSTR(b)) {
    if (op == OC_OP_ADD) {
      if (SCI_ISSTR(a) && SCI_ISSTR(b)) return sci_strcat2(a, b);
      if (SCI_EMPTY0(a)) return oc_ref(b);
      if (SCI_EMPTY0(b)) return oc_ref(a);
    }
    return sci_overload(sci_opcode[op], a, b);
  }
  if (a->sk == SK_POLY || b->sk == SK_POLY) {
    if ((a->sk == SK_POLY || a->cls == OC_DOUBLE) && (b->sk == SK_POLY || b->cls == OC_DOUBLE)) return sci_poly_binary(op, a, b);
    return sci_overload(sci_opcode[op], a, b);
  }
  if (!SCI_NUM(a) || !SCI_NUM(b)) return sci_overload(sci_opcode[op], a, b);
  if (a->sp || b->sp) return oc_binary(op, a, b);
  if (oc_isint_cls(a->cls) || oc_isint_cls(b->cls)) return sci_int_binary(op, a, b);
  if (op >= OC_OP_LT && op <= OC_OP_GE) {
    if ((a->cls == OC_LOGICAL) || (b->cls == OC_LOGICAL)) return sci_overload(sci_opcode[op], a, b);
    if (a->im || b->im)
      oc_error("Complex comparison not supported. Please define %%s_%s_s_custom() or check your code.", sci_opcode[op]);
  }
  if (oc_numel(a) == 0 || oc_numel(b) == 0) {
    if (op == OC_OP_ADD || op == OC_OP_SUB) {
      if (oc_numel(a) != oc_numel(b)) {
        fflush(stdout);
        printf("operation %s: Warning adding a matrix with the empty matrix will give an empty matrix result.\n", sci_opsym[op]);
      }
      return oc_empty();
    }
    if (op != OC_OP_MUL || oc_numel(a) == 1 || oc_numel(b) == 1 || a->c != b->r) return oc_empty();
  }
  switch (op) {
    case OC_OP_MUL:
      if (oc_numel(a) != 1 && oc_numel(b) != 1 && a->c != b->r) {
        char da[64];
        snprintf(da, sizeof da, "%s", oc_dims_str(a));
        oc_error("Operator *: Wrong dimensions for operation [%s] * [%s].", da, oc_dims_str(b));
      }
      break;
    case OC_OP_POW:
      if (oc_numel(a) == 1 && oc_numel(b) != 1 && b->r != b->c) op = OC_OP_EPOW; /* 2^[1 2] */
      else if (oc_numel(a) == 1 && oc_numel(b) != 1) { /* a^B = expm(log(a) * B) */
        OV *q[1] = {NULL}, *m;
        oc_bi_log(NULL, 1, &a, 1, q);
        m = oc_binary(OC_OP_MUL, q[0], b);
        oc_unref(q[0]);
        q[0] = NULL;
        oc_bi_expm(NULL, 1, &m, 1, q);
        oc_unref(m);
        return q[0];
      }
      else if (oc_numel(b) == 1 && oc_numel(a) != 1 && a->r != a->c)
        oc_error("%%s_pow: Wrong size for input argument #1: Square matrix expected.");
      else if (oc_numel(a) != 1 && oc_numel(b) != 1)
        oc_error("Not implemented in scilab...");
      break;
    case OC_OP_LDIV:
      if (oc_numel(a) != 1 && a->r != b->r) oc_error("Operator \\: Wrong dimensions for operation [%s] \\ [%s], same number of rows expected.", oc_dims_str(a), oc_dims_str(b));
      break;
    case OC_OP_DIV:
      if (oc_numel(b) != 1 && a->c != b->c) {
        oc_error("Operator /: Wrong dimensions for operation [%s] / [%s], same number of columns expected.", oc_dims_str(a), oc_dims_str(b));
      }
      break;
    default: sci_checkdims(op, a, b); break;
  }
  return sci_num_binary(op, a, b);
}

static OV *sci_poly_unary(int op, OV *a);
static OV *sci_rat_unary(int op, OV *a);
OV *sci_unary(int op, OV *a) {
  static const char *const code[] = {"s", "5", "a", "0", "t"};
  if (a->sk == SK_POLY) return sci_poly_unary(op, a);
  if (sci_israt(a)) return sci_rat_unary(op, a);
  if (SCI_ISLIST(a)) return sci_overload(code[op], a, NULL);
  if (op == OC_OP_TRANSPOSE || op == OC_OP_CTRANSPOSE) {
    if (a->sk == SK_STR || SCI_NUM(a)) {
      OV *r = sci_mark(oc_unary(op, a), a);
      if (a->im && !r->im && r->cls == OC_DOUBLE) oc_make_complex(oc_unique(&r));
      return r;
    }
    return a->cls == OC_FUNC ? sci_overload(code[op], a, NULL) : oc_unary(op, a);
  }
  if (!SCI_NUM(a) || SCI_ISH(a)) return sci_overload(code[op], a, NULL);
  if (oc_isint_cls(a->cls)) {
    OV *r = oc_copy(a);
    oc_idx i, n = oc_numel(a);
    if (op == OC_OP_NEG)
      for (i = 0; i < n; i++) r->re[i] = sci_wrap(a->cls, -r->re[i]);
    if (op == OC_OP_NOT)
      for (i = 0; i < n; i++) r->re[i] = sci_wrap(a->cls, (double)~(int64_t)r->re[i]);
    return r;
  }
  if (a->cls == OC_LOGICAL && op != OC_OP_NOT) {
    OV *d = sci_todouble(a), *r = oc_unary(op, d);
    oc_unref(d);
    return r;
  }
  {
    OV *r = oc_unary(op, a);
    if (a->im && !r->im && r->cls == OC_DOUBLE) oc_make_complex(oc_unique(&r));
    return r;
  }
}

OV *sci_range(OV *a, OV *b, OV *c) {
  OV *r;
  if (a->sk == SK_POLY || c->sk == SK_POLY || (b && b->sk == SK_POLY)) {
    r = oc_cell_new(1, 3);
    oc_set(&r->cell[0], oc_ref(a));
    oc_set(&r->cell[1], b ? oc_ref(b) : oc_scalar(1));
    oc_set(&r->cell[2], oc_ref(c));
    r->sk = SK_IMPL;
    return r;
  }
  if (!SCI_NUM(a) || !SCI_NUM(c) || (b && !SCI_NUM(b))) oc_error("Undefined operation for the given operands.");
  if (oc_numel(a) == 0 || oc_numel(c) == 0 || (b && oc_numel(b) == 0)) return oc_empty();
  if (oc_isint_cls(a->cls) || oc_isint_cls(c->cls)) {
    OV *x = sci_todouble(a), *y = b ? sci_todouble(b) : NULL, *z = sci_todouble(c), *t = oc_range(x, y, z);
    r = sci_toint(t, sci_intres(a->cls, c->cls));
    oc_unref(x);
    oc_unref(y);
    oc_unref(z);
    oc_unref(t);
    return r;
  }
  r = oc_range(a, b, c);
  if (oc_numel(r) == 0) oc_set(&r, oc_empty());
  return r;
}

/* ------------------------------------------------------------------ [a, b; c] */
static OV *sci_rat_cat(int dim, int n, OV **v);
static OV *sci_cat(int dim, int n, OV **v0) {
  OV **v, *r;
  int i, m = 0, str = 0, poly = 0, rat = 0, cell = 0, ints = 0, dbl = 0, other = 0, clist = 0, lgl = 0, hnd = 0;
  const char *pv = NULL;
  const char *op = dim == 2 ? "c" : "f";
  if (n == 1) return oc_ref(v0[0]);
  v = (OV **)oc_malloc(sizeof(OV *) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) {
    OV *x = v0[i];
    if (x->sk == SK_VOID || (SCI_EMPTY0(x) && !x->sp)) continue; /* [] vanishes */
    v[m++] = x;
    if (SCI_ISSTR(x)) str++;
    else if (SCI_ISPOLY(x)) { poly++; pv = x->pv; }
    else if (sci_israt(x)) rat++;
    else if (SCI_ISLIST(x)) clist++;
    else if (SCI_ISH(x)) hnd++;
    else if (x->cls == OC_CELL) cell++;
    else if (oc_isint_cls(x->cls)) ints++;
    else if (SCI_NUM(x)) {
      dbl++;
      lgl += x->cls == OC_LOGICAL;
    } else other++;
  }
  if (m == 0) {
    free(v);
    return oc_empty();
  }
  if (m == 1) {
    r = oc_ref(v[0]);
    free(v);
    return r;
  }
  if (rat && rat + poly + dbl == m) {
    r = sci_rat_cat(dim, m, v);
    free(v);
    return r;
  }
  if (clist || (hnd && hnd != m && !cell) || (str && str != m) || (poly && (poly + dbl != m || lgl)) || (other && other != m && !cell)) {
    r = v[0];
    for (i = 1; i < m; i++) { /* pairwise, through user-defined overloads */
      OV *t = sci_overload(op, r, v[i]);
      if (i > 1) oc_unref(r);
      r = t;
    }
    free(v);
    return r;
  }
  if (ints && !dbl)
    for (i = 1; i < m; i++)
      if (v[i]->cls != v[0]->cls) sci_overload(op, v[0], v[i]);
  if (poly)
    for (i = 0; i < m; i++) {
      if (!SCI_ISPOLY(v[i])) v[i] = sci_topoly(v[i], pv); /* released with the program part's temporaries */
      else if (strcmp(v[i]->pv, pv)) sci_overload(op, v[0], v[i]);
    }
  if (ints && dbl) /* mixing integers with doubles gives doubles */
    for (i = 0; i < m; i++)
      if (oc_isint_cls(v[i]->cls)) v[i] = sci_todouble(v[i]);
  if (!cell)
    for (i = 1; i < m; i++)
      if (dim == 2 ? v[i]->r != v[0]->r : v[i]->c != v[0]->c) {
        free(v);
        oc_error("inconsistent row/column dimensions");
      }
  r = dim == 2 ? oc_horzcat(m, v) : oc_vertcat(m, v);
  if (str) r->sk = SK_STR;
  if (hnd && !cell) r->sk = SK_HANDLE;
  if (poly) {
    r->sk = SK_POLY;
    strcpy(r->pv, pv);
  }
  free(v);
  return r;
}
OV *sci_horzcat(int n, OV **v) { return sci_cat(2, n, v); }
OV *sci_vertcat(int n, OV **v) { return sci_cat(1, n, v); }

/* ------------------------------------------------------------------ extraction */
static OV *sci_fix_index(OV *ix) { /* new reference: a real index vector, or the value itself when usable */
  oc_idx i, n;
  if (ix->magic == 1) return oc_ref(ix);
  if (ix->cls == OC_LOGICAL) return ix->sp ? oc_sp_full(ix) : oc_ref(ix);
  if (!SCI_NUM(ix)) oc_error("Invalid index.");
  if (ix->sp) return oc_sp_full(ix);
  n = oc_numel(ix);
  for (i = 0; i < n; i++)
    if (ix->re[i] != floor(ix->re[i]) || ix->cls != OC_DOUBLE) {
      OV *t = oc_copy(ix);
      t->cls = OC_DOUBLE;
      for (i = 0; i < n; i++) t->re[i] = t->re[i] < 0 ? ceil(t->re[i]) : floor(t->re[i]);
      return t;
    }
  return oc_ref(ix);
}
/* index values that contain $: insert the size of dimension k; returns idx itself when there are none */
static double sci_at_end(const OV *v, double e) {
  const OV *c;
  double y = 0;
  oc_idx i;
  if (v->sk != SK_POLY) return v->re[0];
  c = v->cell[0];
  for (i = oc_numel(c) - 1; i >= 0; i--) y = y * e + c->re[i];
  return y;
}
static OV **sci_resolve(OV *x, int n, OV **idx) {
  OV **r = idx;
  int k;
  for (k = 0; k < n; k++)
    if (idx[k]->sk == SK_POLY || idx[k]->sk == SK_IMPL) {
      OV *e = x ? sci_end(x, k, n) : oc_scalar(0), *v = idx[k];
      if (r == idx) {
        r = (OV **)oc_malloc(sizeof(OV *) * (size_t)n); /* lives as long as the program: rare */
        memcpy(r, idx, sizeof(OV *) * (size_t)n);
      }
      if (v->sk == SK_IMPL)
        r[k] = oc_range(oc_scalar(sci_at_end(v->cell[0], e->re[0])), oc_scalar(sci_at_end(v->cell[1], e->re[0])),
                        oc_scalar(sci_at_end(v->cell[2], e->re[0])));
      else {
        oc_idx i;
        r[k] = oc_alloc(OC_DOUBLE, v->r, v->c);
        for (i = 0; i < oc_numel(v); i++) {
          OV one = *v;
          one.cell = v->cell + i;
          r[k]->re[i] = sci_at_end(&one, e->re[0]);
        }
      }
      oc_unref(e);
    }
  return r;
}
static double sci_index_max(const OV *ix) { /* largest index used, or -1 when an index is below 1 */
  oc_idx i, n = oc_numel(ix);
  double m = 0;
  if (ix->magic == 1) return 0;
  if (ix->cls == OC_LOGICAL) {
    for (i = 0; i < n; i++)
      if (ix->re[i]) m = (double)(i + 1);
    return m;
  }
  for (i = 0; i < n; i++) {
    if (!(ix->re[i] >= 1)) return -1;
    if (ix->re[i] > m) m = ix->re[i];
  }
  return m;
}
static OV *sci_get_field(OV *x, const char *name);

static OV *sci_rat_make(OV *num, OV *den, OV *dt); /* consumes num, den; dt borrowed or NULL */

OV *sci_index(OV *x, int n, OV **idx) {
  OV *r, *fx[8];
  int k;
  if (x->cls != OC_FUNC) idx = sci_resolve(x, n, idx);
  if (n == 1 && x->re && !x->nd && idx[0]->cls == OC_DOUBLE && oc_numel(idx[0]) == 1 && x->cls == OC_DOUBLE && !x->im && !x->sk) {
    double d = idx[0]->re[0];
    if (d >= 1 && d < (double)oc_numel(x) + 1) return oc_scalar(x->re[(oc_idx)d - 1]);
    oc_error("Invalid index.");
  }
  if (x->cls == OC_FUNC) {
    OV *out[1] = {NULL};
    oc_call(x, n, idx, 1, out);
    if (!out[0]) oc_error("Undefined variable: the function returned no value.");
    return out[0];
  }
  if (x->sk == SK_VOID) oc_error("Undefined operation for the given operands.");
  if (n == 0) return oc_ref(x);
  for (k = 0; k < n; k++)
    if (idx[k]->sk == SK_NAMED) oc_error("Invalid index.");
  if (SCI_ISSTR(idx[0]) && (x->cls == OC_STRUCT || SCI_ISTL(x))) {
    char *f = sci_sget(idx[0], 0);
    r = sci_get_field(x, f);
    free(f);
    if (n > 1) {
      OV *q = sci_index(r, n - 1, idx + 1);
      oc_unref(r);
      return q;
    }
    return r;
  }
  if (x->sk == SK_MLIST || (SCI_ISTL(x) && n > 1 && !sci_israt(x))) {
    char nm[128];
    oc_fn f;
    snprintf(nm, sizeof nm, "%%%s_e", sci_tltype(x));
    if ((f = oc_lookup_fn(nm)) != NULL) { /* %type_e(i, ..., x) */
      OV *a[9];
      for (k = 0; k < n && k < 8; k++) a[k] = idx[k];
      a[k] = x;
      return oc_call1(f, nm, k + 1, a);
    }
  }
  if (n > 8) oc_error("Invalid index.");
  if (sci_israt(x) && !(n == 1 && oc_numel(x->cell[1]) == 1 && oc_numel(idx[0]) == 1 && idx[0]->magic != 1 && idx[0]->re[0] > 1))
    return sci_rat_make(sci_index(x->cell[1], n, idx), sci_index(x->cell[2], n, idx), oc_numel(x) > 3 ? x->cell[3] : NULL);
  for (k = 0; k < n; k++) fx[k] = sci_fix_index(idx[k]);
  if (SCI_ISLIST(x)) {
    double d;
    oc_idx len = oc_numel(x);
    if (fx[0]->magic == 1 && len == 0) return oc_empty();
    d = fx[0]->magic == 1 ? 1 : (oc_numel(fx[0]) ? (fx[0]->cls == OC_LOGICAL ? sci_index_max(fx[0]) : fx[0]->re[0]) : 0);
    if (n != 1 || !(d >= 1 && d <= (double)len)) oc_error("Invalid index.");
    r = oc_ref(x->cell[(oc_idx)d - 1]);
  } else {
    int nd = oc_ndims(x);
    for (k = 0; k < n; k++) {
      double m = sci_index_max(fx[k]);
      oc_idx lim = n == 1 ? oc_numel(x) : oc_dim(x, k);
      if (n > 1 && k == n - 1)
        for (; nd > k + 1; nd--) lim *= oc_dim(x, nd - 1);
      if (m < 0 || m > (double)lim) oc_error("Invalid index.");
    }
    r = sci_mark(oc_index(x, n, fx), x);
    if (n == 1 && fx[0]->cls == OC_LOGICAL && fx[0]->r == 1 && fx[0]->c > 1 && x->r > 1 && x->c > 1 && r->c == 1 && r->r > 1)
      oc_set(&r, sci_mark(oc_reshape(r, 1, r->r), x)); /* a row of booleans selects a row */
    if (r->im) oc_narrow(r = oc_unique(&r)); /* extraction drops a zero imaginary part */
    if (oc_numel(r) == 0 && r->cls != OC_STRUCT && !(r->cls == OC_CELL && !r->sk)) oc_set(&r, oc_empty());
  }
  for (k = 0; k < n; k++) oc_unref(fx[k]);
  return r;
}
OV *sci_index_named(OV *x, int n, OV **idx, const char *name) {
  (void)name;
  return sci_index(x, n, idx);
}
/* x(idx) as arguments: a list gives one value per selected element, everything else one value */
int sci_index_list(OV *x, int n, OV **idx, OV ***out) {
  OV **o;
  if (x->cls != OC_FUNC) idx = sci_resolve(x, n, idx);
  if (SCI_ISLIST(x) && n == 1 && !SCI_ISSTR(idx[0]) && !sci_israt(x)) {
    OV *fx = sci_fix_index(idx[0]);
    oc_idx len = oc_numel(x), i, m = 0, k = fx->magic == 1 ? len : oc_numel(fx);
    o = (OV **)oc_malloc(sizeof(OV *) * (size_t)(k ? k : 1));
    for (i = 0; i < k; i++) {
      double d = fx->magic == 1 ? (double)(i + 1) : fx->re[i];
      if (fx->cls == OC_LOGICAL && fx->magic != 1) {
        if (!d) continue;
        d = (double)(i + 1);
      }
      if (!(d >= 1 && d <= (double)len)) oc_error("Invalid index.");
      o[m++] = oc_ref(x->cell[(oc_idx)d - 1]);
    }
    oc_unref(fx);
    *out = o;
    return (int)m;
  }
  o = (OV **)oc_malloc(sizeof(OV *));
  o[0] = sci_index(x, n, idx);
  *out = o;
  return 1;
}
int sci_brace_list(OV *x, int n, OV **idx, OV ***out) {
  OV *fx[8];
  int k, m;
  if (x->cls != OC_CELL || x->sk) oc_error("Cell contents reference from a non-cell array object.");
  if (n > 8) oc_error("Invalid index.");
  idx = sci_resolve(x, n, idx);
  for (k = 0; k < n; k++) {
    double mx;
    fx[k] = sci_fix_index(idx[k]);
    mx = sci_index_max(fx[k]);
    if (mx < 0 || mx > (double)(n == 1 ? oc_numel(x) : oc_dim(x, k))) oc_error("Invalid index.");
  }
  m = oc_brace_list(x, n, fx, out);
  for (k = 0; k < n; k++) oc_unref(fx[k]);
  return m;
}
OV *sci_brace(OV *x, int n, OV **idx) {
  OV **v, *r;
  int i, m = sci_brace_list(x, n, idx, &v);
  if (m == 1) r = v[0];
  else {
    r = sci_list_new(m);
    for (i = 0; i < m; i++) oc_set(&r->cell[i], v[i]);
  }
  free(v);
  return r;
}
/* [a, b] = x(idx): elements of a list, or the outputs of a function value */
void sci_index_multi(OV *x, int n, OV **idx, int nout, OV **out) {
  OV **v;
  int i, m = sci_index_list(x, n, idx, &v);
  if (m < nout) oc_error("extract: Wrong number of output argument(s): %d expected.", m);
  for (i = 0; i < m; i++)
    if (i < nout) out[i] = v[i];
    else oc_unref(v[i]);
  free(v);
}

static OV *sci_get_field(OV *x, const char *name) {
  if (SCI_ISH(x) && sci_hget_hook) return sci_hget_hook(x, name);
  if (x->cls == OC_STRUCT) {
    oc_idx i, n = oc_numel(x);
    int f = oc_struct_findfield(x, name);
    OV *r;
    if (f < 0) oc_error("Unknown field : %s.", name);
    if (n == 1) return oc_ref(x->sv[f]);
    r = sci_list_new(n);
    for (i = 0; i < n; i++) oc_set(&r->cell[i], oc_ref(x->sv[f * n + i]));
    return r;
  }
  if (SCI_ISTL(x)) {
    oc_idx k = sci_tlfield(x, name);
    if (k < 0 && x->sk == SK_MLIST && sci_has_overload("e", x)) {
      OV *a[2], *s = sci_str(name), *r;
      char nm[128];
      snprintf(nm, sizeof nm, "%%%s_e", sci_tltype(x));
      a[0] = s;
      a[1] = x;
      r = oc_call1(oc_lookup_fn(nm), nm, 2, a);
      oc_unref(s);
      return r;
    }
    if (k < 0 || k >= oc_numel(x)) oc_error("Unknown field : %s.", name);
    return oc_ref(x->cell[k]);
  }
  oc_error("Attempt to reference field of non-structure array.");
}
OV *sci_field(OV *x, const char *name) { return sci_get_field(x, name); }

OV *sci_end(OV *x, int k, int n) {
  if (x->cls == OC_FUNC) oc_error("'$' cannot be used in the arguments of a function.");
  if (sci_israt(x)) return oc_end(x->cell[1], k, n);
  return oc_end(x, k, n);
}
static oc_idx sci_u8len(const OV *c) { /* characters of a UTF-8 char row */
  oc_idx i, m = 0, n = oc_numel(c);
  for (i = 0; i < n; i++)
    if (((int)c->re[i] & 0xC0) != 0x80) m++;
  return m;
}
OV *sci_part_base(OV *s) { /* part(s, $): the length of the (longest) string */
  oc_idx i, m = 0;
  if (SCI_ISSTR(s))
    for (i = 0; i < oc_numel(s); i++) {
      oc_idx l = sci_u8len(s->cell[i]);
      if (l > m) m = l;
    }
  return oc_alloc(OC_DOUBLE, 1, m);
}

/* ------------------------------------------------------------------ insertion */
static int sci_null_rhs(const OV *v) { return v->sk == SK_NULL || (SCI_EMPTY0(v) && v->sk != SK_VOID && !v->sp); }

static void sci_list_put(OV **slot, double d, OV *rhs) {
  OV *x = oc_unique(slot), *w;
  oc_idx len = oc_numel(x), k = (oc_idx)d, i;
  int sk = x->sk;
  if (rhs->sk == SK_NULL) {
    if (k < 1 || k > len) return;
    w = sci_list_new(len - 1);
    for (i = 0; i < len - 1; i++) oc_set(&w->cell[i], oc_ref(x->cell[i < k - 1 ? i : i + 1]));
  } else if (k == 0) {
    w = sci_list_new(len + 1);
    for (i = 0; i < len; i++) oc_set(&w->cell[i + 1], oc_ref(x->cell[i]));
    oc_set(&w->cell[0], oc_ref(rhs));
  } else if (k < 0)
    oc_error("Invalid index.");
  else if (k <= len) {
    oc_set(&x->cell[k - 1], oc_ref(rhs));
    return;
  } else {
    w = sci_list_new(k);
    for (i = 0; i < len; i++) oc_set(&w->cell[i], oc_ref(x->cell[i]));
    for (i = len; i < k - 1; i++) oc_set(&w->cell[i], sci_void());
    oc_set(&w->cell[k - 1], oc_ref(rhs));
  }
  w->sk = (uint8_t)sk;
  oc_set(slot, w);
}

static void sci_fill_holes(OV *x) { /* cells created by growth */
  oc_idx i, n = oc_numel(x);
  if (x->sk == SK_STR) {
    for (i = 0; i < n; i++)
      if (x->cell[i]->cls != OC_CHAR) oc_set(&x->cell[i], oc_strn("", 0));
  } else if (x->sk == SK_POLY) {
    for (i = 0; i < n; i++)
      if (oc_numel(x->cell[i]) == 0) oc_set(&x->cell[i], oc_scalar(0));
  }
}

static void sci_put_elems(OV **slot, int n, OV **idx, OV *rhs) { /* x(i, ...) = rhs on matrices */
  OV *x = *slot, *fx[8], *own = NULL;
  oc_sub s;
  int k, col = 0;
  int sk = SK_NONE;
  char pv[8] = "";
  if (n > 8 || n < 1) oc_error("Invalid index.");
  if (x && x->cls == OC_DOUBLE && !x->sk && !x->sp && !x->im && rhs->cls == OC_DOUBLE && !rhs->im && !rhs->sk && rhs->re &&
      oc_numel(rhs) == 1 && n <= 2 && !x->nd) { /* the common x(i) = d, x(i, j) = d */
    if (idx[0]->cls == OC_DOUBLE && oc_numel(idx[0]) == 1 && idx[0]->re &&
        (n == 1 || (idx[1]->cls == OC_DOUBLE && oc_numel(idx[1]) == 1 && idx[1]->re))) {
      double i = floor(idx[0]->re[0]), j = n == 2 ? floor(idx[1]->re[0]) : 1;
      if (i >= 1 && j >= 1 && (n == 1 ? i <= (double)oc_numel(x) : (i <= (double)x->r && j <= (double)x->c))) {
        double d = rhs->re[0];
        x = oc_unique(slot);
        x->re[(oc_idx)i - 1 + (n == 2 ? ((oc_idx)j - 1) * x->r : 0)] = d;
        return;
      }
    }
  }
  for (k = 0; k < n; k++) {
    fx[k] = sci_fix_index(idx[k]);
    if (sci_index_max(fx[k]) < 0) oc_error("Invalid index.");
  }
  if (!x || SCI_EMPTY0(x)) {
    if (sci_null_rhs(rhs) && !(rhs->cls == OC_CELL)) {
      if (!x) *slot = oc_empty();
      goto done;
    }
    sk = rhs->sk;
    memcpy(pv, rhs->pv, sizeof rhs->pv);
    if (rhs->cls == OC_CELL) oc_set(slot, oc_cell_new(0, 0));
    else if (rhs->cls == OC_STRUCT) oc_set(slot, NULL);
    else oc_set(slot, oc_alloc((oc_class)(rhs->cls <= OC_UINT64 ? rhs->cls : OC_DOUBLE), 0, 0));
    x = *slot;
  } else {
    sk = x->sk;
    memcpy(pv, x->pv, sizeof x->pv);
    if (sci_null_rhs(rhs)) { /* deletion */
      OV *r;
      for (k = 0; k < n; k++)
        if (fx[k]->magic != 1 && oc_numel(fx[k]) == 0) goto done;
      if (sci_israt(x)) oc_error("Invalid index.");
      if (n == 1 && fx[0]->magic == 1) r = oc_empty();
      else r = sci_mark(oc_delete_elements(x, n, fx), x);
      if (oc_numel(r) == 0 && r->cls != OC_STRUCT && !(r->cls == OC_CELL && !r->sk)) oc_set(&r, oc_empty());
      oc_set(slot, r);
      goto done;
    }
    if (sk == SK_STR && !SCI_ISSTR(rhs)) sci_overload("i", rhs, x);
    if (SCI_ISSTR(rhs) && sk != SK_STR && !(x->cls == OC_CELL && !sk)) {
      if (x->cls == OC_DOUBLE) oc_error("%%c_i_s: Affection of a string in a matrix of numbers is not implemented.");
      sci_overload("i", rhs, x);
    }
    if (sk == SK_POLY && !SCI_ISPOLY(rhs)) rhs = own = sci_topoly(rhs, x->pv);
    if (SCI_ISPOLY(rhs) && sk != SK_POLY) {
      if (x->cls != OC_DOUBLE) sci_overload("i", rhs, x);
      oc_set(slot, sci_topoly(x, rhs->pv));
      x = *slot;
      sk = SK_POLY;
      memcpy(pv, rhs->pv, sizeof rhs->pv);
    }
    if (oc_isint_cls(x->cls) && SCI_NUM(rhs) && rhs->cls != x->cls) rhs = own = sci_toint(rhs, x->cls);
    if (x->cls == OC_DOUBLE && SCI_NUM(rhs) && rhs->cls != OC_DOUBLE && !rhs->sp) rhs = own = sci_todouble(rhs);
    if (x->cls == OC_LOGICAL && rhs->cls == OC_DOUBLE && !x->sp) {
      oc_set(slot, sci_todouble(x));
      x = *slot;
    }
    if (x->cls == OC_CELL && !sk && (rhs->cls != OC_CELL || rhs->sk)) { /* c(i) = value */
      OV *w = oc_cell_new(1, 1);
      oc_set(&w->cell[0], oc_ref(rhs));
      oc_unref(own);
      rhs = own = w;
    }
  }
  /* growing a scalar, a column or [] through one index gives a column */
  if (n == 1 && fx[0]->magic != 1 && (x = *slot) != NULL && !(x->r == 1 && x->c > 1)) {
    double m = sci_index_max(fx[0]);
    if (m > (double)oc_numel(x)) {
      if (oc_numel(x) > 1 && x->c > 1) oc_error("Submatrix incorrectly defined.");
      if (!(oc_numel(x) == 0 && rhs->r == 1 && rhs->c > 1) && m > 1) col = 1;
    }
  }
  if (*slot && (*slot)->cls == OC_CELL) {
    oc_unique(slot);
    (*slot)->sk = SK_NONE; /* the core assigns plain cells */
  }
  {
    OV *two[2], *plain = NULL, *src = rhs;
    oc_idx cnt = 1, rn = oc_numel(rhs);
    int free_colon = 0;
    if (rhs->cls == OC_CELL && rhs->sk) {
      plain = oc_copy(rhs);
      plain->sk = SK_NONE;
      src = plain;
    }
    for (k = 0; k < n; k++) {
      if (fx[k]->magic == 1) {
        oc_idx dk = !*slot ? 0 : (n == 1 ? oc_numel(*slot) : oc_dim(*slot, k));
        if (dk == 0) free_colon = 1;
        cnt *= dk;
      } else if (fx[k]->cls == OC_LOGICAL) {
        oc_idx i, t = 0;
        for (i = 0; i < oc_numel(fx[k]); i++) t += fx[k]->re[i] != 0;
        cnt *= t;
      } else
        cnt *= oc_numel(fx[k]);
    }
    if (rn != 1 && !free_colon && rn != cnt) {
      if (*slot && (*slot)->cls == OC_CELL) (*slot)->sk = (uint8_t)sk;
      oc_error("Submatrix incorrectly defined.");
    }
    if (cnt == 0 && !free_colon) {
      if (*slot && (*slot)->cls == OC_CELL) {
        (*slot)->sk = (uint8_t)sk;
        memcpy((*slot)->pv, pv, sizeof (*slot)->pv);
      }
      oc_unref(plain);
      goto done;
    }
    two[0] = fx[0];
    two[1] = NULL;
    s.kind = OC_SUB_PAREN;
    s.n = n;
    s.idx = fx;
    s.name = NULL;
    if (col) {
      two[1] = oc_scalar(1);
      s.n = 2;
      s.idx = two;
      if (rn > 1 && src->r == 1) { /* the values fill the column whatever their orientation */
        OV *t = oc_transpose(src, 0);
        oc_unref(plain);
        plain = src = t;
      }
    } else if (n > 1 && rn > 1) { /* same count: the shape of the values does not matter */
      oc_idx want = fx[0]->magic == 1 ? (*slot ? (*slot)->r : 0) : 0, t = 0;
      if (fx[0]->magic != 1) {
        if (fx[0]->cls == OC_LOGICAL)
          for (k = 0; k < (int)oc_numel(fx[0]); k++) want += fx[0]->re[k] != 0;
        else
          want = oc_numel(fx[0]);
      }
      t = src->r;
      if (n == 2 && want && t != want && rn % want == 0 && !free_colon) {
        OV *q = oc_reshape(src, want, rn / want);
        oc_unref(plain);
        plain = src = q;
      }
    }
    oc_assign(slot, 1, &s, src);
    oc_unref(two[1]);
    oc_unref(plain);
  }
  x = *slot;
  if (x->cls == OC_CELL) {
    x = oc_unique(slot);
    x->sk = (uint8_t)sk;
    memcpy(x->pv, pv, sizeof x->pv);
    sci_fill_holes(x);
  } else if (x->cls == OC_DOUBLE && (sk == SK_HANDLE || x->sk == SK_HANDLE)) {
    x = oc_unique(slot);
    x->sk = (uint8_t)(sk == SK_HANDLE ? SK_HANDLE : SK_NONE);
  }
done:
  for (k = 0; k < n; k++) oc_unref(fx[k]);
  oc_unref(own);
}

static OV **sci_struct_slot(OV **slot, oc_idx e, const char *name) { /* field slot of element e, created on demand */
  OV *x = oc_unique(slot);
  int f = oc_struct_findfield(x, name);
  if (f < 0) f = oc_struct_addfield(x, name);
  return &x->sv[f * oc_numel(x) + e];
}

void sci_assign(OV **slot, int depth, const oc_sub *s, OV *rhs) {
  OV *x = *slot;
  char *fname = NULL;
  const char *fld = NULL;
  if (depth == 0) {
    oc_set(slot, oc_ref(rhs));
    return;
  }
  if (x && x->cls == OC_DOUBLE && oc_numel(x) == 0 && !x->sp && x->sk != SK_NONE) x = NULL; /* void */
  if (s->kind != OC_SUB_FIELD) {
    OV **r = sci_resolve(x, s->n, s->idx);
    if (r != s->idx) {
      oc_sub *c = (oc_sub *)oc_malloc(sizeof(oc_sub) * (size_t)depth);
      memcpy(c, s, sizeof(oc_sub) * (size_t)depth);
      c[0].idx = r;
      sci_assign(slot, depth, c, rhs);
      free(c);
      return;
    }
  }
  if (x && SCI_ISH(x) && sci_hset_hook && (s->kind == OC_SUB_FIELD || depth > 1)) { /* h.prop = v, h(i).prop... = v */
    OV *cur, *was;
    if (s->kind == OC_SUB_FIELD) {
      x = oc_ref(x); /* setting the property may run callbacks */
      if (depth == 1) sci_hset_hook(x, s->name, rhs);
      else {
        cur = was = sci_get_field(x, s->name);
        sci_assign(&cur, depth - 1, s + 1, rhs);
        if (cur != was || !SCI_ISH(cur)) sci_hset_hook(x, s->name, cur);
        oc_unref(cur);
      }
      oc_unref(x);
    } else {
      cur = sci_index(x, s->n, s->idx);
      sci_assign(&cur, depth - 1, s + 1, rhs);
      oc_unref(cur);
    }
    return;
  }
  if (s->kind == OC_SUB_FIELD) fld = s->name;
  else if (s->kind == OC_SUB_PAREN && s->n == 1 && SCI_ISSTR(s->idx[0]) && oc_numel(s->idx[0]) == 1 && (!x || x->cls == OC_STRUCT || SCI_ISTL(x) || SCI_EMPTY0(x)))
    fld = fname = sci_sget(s->idx[0], 0);
  if (fld) {
    if (x && SCI_ISTL(x)) {
      oc_idx k = sci_tlfield(x, fld);
      if (k < 0) {
        char nm[128];
        oc_fn f;
        snprintf(nm, sizeof nm, "%%%s_i_%s", sci_letter(rhs), sci_tltype(x));
        if (depth == 1 && (f = oc_lookup_fn(nm)) != NULL) {
          OV *a[3];
          a[0] = sci_str(fld);
          a[1] = rhs;
          a[2] = x;
          oc_set(slot, oc_call1(f, nm, 3, a));
          oc_unref(a[0]);
          free(fname);
          return;
        }
        oc_error("Unknown field : %s.", fld);
      }
      x = oc_unique(slot);
      while (oc_numel(x) <= k) {
        sci_list_put(slot, (double)oc_numel(x) + 1, sci_void());
        x = *slot;
      }
      sci_assign(&x->cell[k], depth - 1, s + 1, rhs);
    } else {
      if (!x || SCI_NUM(x) || SCI_ISSTR(x) || SCI_ISPOLY(x)) { /* a plain value is replaced */
        oc_set(slot, oc_struct_new(1, 1));
        x = *slot;
      }
      if (x->cls != OC_STRUCT) oc_error("Wrong insertion: A struct was expected.");
      if (oc_numel(x) == 0) { /* struct() gains its first element */
        OV *w = oc_struct_new(1, 1);
        int f;
        for (f = 0; f < x->nf; f++) oc_struct_set(w, 0, x->fn[f], oc_empty());
        oc_set(slot, w);
        x = w;
      }
      if (oc_numel(x) == 1) sci_assign(sci_struct_slot(slot, 0, fld), depth - 1, s + 1, rhs);
      else {
        oc_idx i;
        for (i = 0; i < oc_numel(x); i++) sci_assign(sci_struct_slot(slot, i, fld), depth - 1, s + 1, rhs);
      }
    }
    free(fname);
    return;
  }
  if (s->kind == OC_SUB_BRACE) {
    OV *w;
    if (!x || SCI_EMPTY0(x)) {
      oc_set(slot, oc_cell_new(0, 0));
      x = *slot;
    }
    if (x->cls != OC_CELL || x->sk) oc_error("Cell contents assignment to a non-cell array object.");
    if (depth == 1) {
      w = oc_cell_new(1, 1);
      oc_set(&w->cell[0], oc_ref(rhs));
      sci_put_elems(slot, s->n, s->idx, w);
      oc_unref(w);
    } else {
      OV **v = NULL, *cur = NULL;
      int m = 0;
      oc_idx i, e = 0, mul = 1, need = 0;
      for (i = 0; i < s->n; i++) {
        oc_idx d = oc_to_index(s->idx[i], "index");
        if (d > (s->n == 1 ? oc_numel(x) : oc_dim(x, (int)i))) need = 1;
        e += (d - 1) * mul;
        mul *= oc_dim(x, (int)i);
      }
      (void)e;
      if (!need) {
        m = sci_brace_list(x, s->n, s->idx, &v);
        cur = m ? v[0] : NULL;
        free(v);
      }
      sci_assign(&cur, depth - 1, s + 1, rhs);
      w = oc_cell_new(1, 1);
      oc_set(&w->cell[0], cur);
      sci_put_elems(slot, s->n, s->idx, w);
      oc_unref(w);
    }
    return;
  }
  /* parentheses */
  if (x && SCI_ISLIST(x) && !(sci_israt(x) && s->n > 1)) {
    double d;
    if (x->sk == SK_MLIST || (SCI_ISTL(x) && s->n > 1)) {
      char nm[128];
      oc_fn f;
      snprintf(nm, sizeof nm, "%%%s_i_%s", sci_letter(rhs), sci_tltype(x));
      if (depth == 1 && (f = oc_lookup_fn(nm)) != NULL && s->n <= 6) { /* %v_i_type(i, ..., value, x) */
        OV *a[8];
        int k;
        for (k = 0; k < s->n; k++) a[k] = s->idx[k];
        a[k++] = rhs;
        a[k++] = x;
        oc_set(slot, oc_call1(f, nm, k, a));
        return;
      }
    }
    if (s->n != 1 || !SCI_NUM(s->idx[0]) || oc_numel(s->idx[0]) != 1) oc_error("Invalid index.");
    d = s->idx[0]->re[0];
    if (depth == 1) {
      sci_list_put(slot, d, rhs);
      return;
    }
    if (d < 1) oc_error("Invalid index.");
    if (d > (double)oc_numel(x)) {
      OV *t = sci_void();
      sci_list_put(slot, d, t);
      oc_unref(t);
    }
    x = oc_unique(slot);
    sci_assign(&x->cell[(oc_idx)d - 1], depth - 1, s + 1, rhs);
    return;
  }
  if (depth == 1 && x && x->cls == OC_FUNC && s->n == 1) x = NULL;
  if (depth > 1 && x && x->cls == OC_CELL && !x->sk && s[1].kind != OC_SUB_FIELD) { /* c(i)(j) = v */
    OV *cur = sci_index(x, s->n, s->idx);
    sci_assign(&cur, depth - 1, s + 1, rhs);
    sci_put_elems(slot, s->n, s->idx, cur);
    oc_unref(cur);
    return;
  }
  if (depth > 1) { /* s(i).f... = v on a struct array */
    double d[8];
    int k;
    oc_idx r, c, e;
    if (!x || SCI_EMPTY0(x)) {
      oc_set(slot, oc_struct_new(0, 0));
      x = *slot;
    }
    if (x->cls != OC_STRUCT || s->n > 2) oc_error("Submatrix incorrectly defined.");
    for (k = 0; k < s->n; k++) {
      if (!SCI_NUM(s->idx[k]) || oc_numel(s->idx[k]) != 1) oc_error("Invalid index.");
      d[k] = s->idx[k]->re[0];
      if (d[k] < 1) oc_error("Invalid index.");
    }
    if (s->n == 1) {
      if (d[0] <= (double)oc_numel(x)) { r = x->r; c = x->c; }
      else if (x->r == 1 && x->c > 1) { r = 1; c = (oc_idx)d[0]; }
      else { r = (oc_idx)d[0]; c = 1; }
      e = (oc_idx)d[0] - 1;
    } else {
      r = x->r > (oc_idx)d[0] ? x->r : (oc_idx)d[0];
      c = x->c > (oc_idx)d[1] ? x->c : (oc_idx)d[1];
      e = ((oc_idx)d[1] - 1) * r + (oc_idx)d[0] - 1;
    }
    if (r != x->r || c != x->c) {
      OV *w = oc_struct_new(r, c);
      int f;
      oc_idx i, j;
      for (f = 0; f < x->nf; f++) {
        oc_struct_addfield(w, x->fn[f]);
        for (j = 0; j < x->c; j++)
          for (i = 0; i < x->r; i++) oc_struct_set(w, j * r + i, x->fn[f], oc_ref(x->sv[f * oc_numel(x) + j * x->r + i]));
      }
      oc_set(slot, w);
      x = w;
    }
    if (s[1].kind == OC_SUB_FIELD) sci_assign(sci_struct_slot(slot, e, s[1].name), depth - 2, s + 2, rhs);
    else oc_error("Submatrix incorrectly defined.");
    return;
  }
  if (x && sci_israt(x)) { /* r(i, j) = v */
    OV *nm = oc_ref(x->cell[1]), *dn = oc_ref(x->cell[2]), *one = NULL, *q = sci_israt(rhs) ? rhs->cell[1] : rhs, *p;
    if (sci_israt(rhs)) p = rhs->cell[2];
    else p = one = sci_boolfill(1, 1, 1);
    if (one) one->cls = OC_DOUBLE;
    sci_put_elems(&nm, s->n, s->idx, q);
    sci_put_elems(&dn, s->n, s->idx, p);
    oc_set(slot, sci_rat_make(nm, dn, x->cell[3]));
    oc_unref(one);
    return;
  }
  if (x && x->cls == OC_STRUCT && !sci_null_rhs(rhs) && rhs->cls != OC_STRUCT) oc_error("Wrong insertion: A struct was expected.");
  if (rhs->cls == OC_FUNC || (SCI_ISLIST(rhs) && !(x && x->cls == OC_CELL))) {
    if (sci_israt(rhs)) {
      OV *nm = oc_empty(), *dn = oc_empty();
      if (x && !SCI_EMPTY0(x)) { /* a rational entry turns a numeric matrix into a rational one */
        oc_set(&nm, oc_ref(x));
        oc_set(&dn, sci_boolfill(x->r, x->c, 1));
        dn->cls = OC_DOUBLE;
      }
      sci_put_elems(&nm, s->n, s->idx, rhs->cell[1]);
      sci_put_elems(&dn, s->n, s->idx, rhs->cell[2]);
      oc_set(slot, sci_rat_make(nm, dn, NULL));
      return;
    }
    if (s->n == 1 && oc_numel(s->idx[0]) == 1) { /* x(1) = list(...) on an undefined x */
      oc_set(slot, oc_ref(rhs));
      return;
    }
    oc_error("Submatrix incorrectly defined.");
  }
  sci_put_elems(slot, s->n, s->idx, rhs);
}

OV *sci_peek(OV *x, int depth, const oc_sub *s) { /* the value `$` refers to on the left-hand side */
  OV *v = x ? oc_ref(x) : oc_empty();
  int k;
  for (k = 0; k < depth; k++) {
    OV *w = NULL;
    if (s[k].kind == OC_SUB_FIELD) {
      if (v->cls == OC_STRUCT && oc_struct_findfield(v, s[k].name) >= 0 && oc_numel(v)) w = sci_get_field(v, s[k].name);
      else if ((SCI_ISTL(v) && sci_tlfield(v, s[k].name) >= 0) || (SCI_ISH(v) && oc_numel(v))) w = sci_get_field(v, s[k].name);
    } else if (s[k].kind == OC_SUB_PAREN) {
      int i, ok = v->cls != OC_FUNC;
      for (i = 0; i < s[k].n; i++) {
        OV *ix = s[k].idx[i];
        if (SCI_ISSTR(ix)) ok = ok && v->cls == OC_STRUCT;
        else if (ix->magic != 1 && (!SCI_NUM(ix) || sci_index_max(ix) < 1 || sci_index_max(ix) > (double)(s[k].n == 1 ? oc_numel(v) : oc_dim(v, i)))) ok = 0;
      }
      if (ok) w = sci_index(v, s[k].n, s[k].idx);
    } else if (v->cls == OC_CELL && !v->sk)
      w = sci_brace(v, s[k].n, s[k].idx);
    oc_unref(v);
    v = w ? w : oc_empty();
  }
  return v;
}

/* ------------------------------------------------------------------ control flow */
int sci_istrue(const OV *v) {
  oc_idx i, n = oc_numel(v);
  if (!SCI_NUM(v)) return 0;
  if (v->sp) return oc_sp_istrue(v);
  if (!n) return 0;
  for (i = 0; i < n; i++)
    if (v->re[i] == 0 && !(v->im && v->im[i] != 0)) return 0;
  return 1;
}
int sci_switch_match(OV *v, OV *c) {
  if (c->cls == OC_CELL && !c->sk && !(v->cls == OC_CELL && !v->sk)) {
    oc_idx i;
    for (i = 0; i < oc_numel(c); i++)
      if (sci_equal(v, c->cell[i])) return 1;
    return 0;
  }
  return sci_equal(v, c);
}
oc_idx sci_iter_count(const OV *x) {
  if (SCI_ISLIST(x)) return sci_israt(x) ? 1 : oc_numel(x);
  if (x->cls == OC_FUNC) return 1;
  return oc_numel(x) == 0 ? 0 : x->c;
}
OV *sci_index_cols(const OV *x, oc_idx k) {
  if (SCI_ISLIST(x)) return oc_ref(sci_israt(x) ? (OV *)x : x->cell[k]);
  return sci_mark(oc_index_cols(x, k), x);
}

/* ------------------------------------------------------------------ calls */
OV *sci_call1(oc_fn f, const char *name, int nin, OV **in) {
  OV *out[1] = {NULL};
  f(NULL, nin, in, 1, out);
  if (!out[0]) oc_error("%s: Wrong number of output argument(s): %d expected.", name, 0);
  return out[0];
}
OV *sci_call_named(const char *name, int nin, OV **in) {
  OV *v = sci_lookup(name), *r = sci_index(v, nin, in);
  oc_unref(v);
  return r;
}
void sci_calln(oc_fn f, const char *name, int nin, OV **in, int nout, OV **out) {
  int i;
  f(NULL, nin, in, nout, out);
  for (i = 0; i < nout; i++)
    if (!out[i]) oc_error("%s: Wrong number of output argument(s): %d expected.", name, i);
}
void sci_store_ans(OV **ans, OV *v, int print) { /* consumes v */
  if (!v) return;
  if (v->sk == SK_VOID || v->sk == SK_NULL) {
    if (print && v->sk == SK_VOID) sci_display(v, "ans");
    oc_unref(v);
    return;
  }
  oc_set(ans, v);
  if (print) sci_display(v, "ans");
}
/* a name alone on a line: display the variable, or call the function without arguments */
void sci_stmt_id(const char *name, OV **ans, int print) {
  OV **s = sci_find_from(oc_tb_top, name), *v;
  if (!s && (v = sci_const(name)) != NULL) {
    int bl = !strcmp(name, "%t") || !strcmp(name, "%f") || !strcmp(name, "%T") || !strcmp(name, "%F");
    if (bl) {
      sci_store_ans(ans, v, print);
      return;
    }
    if (print) sci_display(v, name);
    oc_unref(v);
    return;
  }
  v = sci_lookup(name);
  if (v->cls == OC_FUNC) {
    OV *out[1] = {NULL};
    oc_call(v, 0, NULL, 0, out);
    oc_unref(v);
    sci_store_ans(ans, out[0], print);
    return;
  }
  if (print) sci_display(v, name);
  oc_unref(v);
}
