/*
 * sci_disp.c - Scilab output: number formatting, `x = ...` display, disp, string(), sci2exp (part of octrt_sci.c).
 * The layout reproduces what Scilab 2026.1 prints in mode(0); every rule here was derived from its output.
 * SPDX-License-Identifier: MIT
 */
#define SCI_PAGE 75 /* columns of a redirected console, lines()(1) */

static int sci_prec = 10, sci_efmt = 0; /* format(10) "v" */
static int sci_blank = 0;               /* blank lines between values (modes 2 and up) */

/* |x| in the current format. trim: drop trailing zeros even if the printed value is not exact. */
static void sci_fmt_abs(char *buf, size_t bs, double x, int trim) {
  int maxd = sci_prec - 2, nint, dec;
  char *p;
  x = fabs(x);
  if (x != x) { snprintf(buf, bs, "Nan"); return; }
  if (x - x != 0) { snprintf(buf, bs, "Inf"); return; }
  if (x == 0 && !sci_efmt) { snprintf(buf, bs, "0."); return; }
  if (sci_efmt || floor(x) > pow(10, maxd) || x < pow(10, 1 - maxd) * (1 - 1e-15)) {
    int m = sci_prec - 7, e;
    char tmp[96];
    if (m < 0) m = 0;
    if (m > 60) m = 60;
    snprintf(tmp, sizeof tmp, "%.*e", m, x);
    p = strchr(tmp, 'e');
    e = p ? atoi(p + 1) : 0;
    if ((e > 99 || e < -99) && m > 0) {
      snprintf(tmp, sizeof tmp, "%.*e", m - 1, x);
      p = strchr(tmp, 'e');
      e = p ? atoi(p + 1) : 0;
    }
    if (p) *p = 0;
    snprintf(buf, bs, "%s%sD%c%02d", tmp, strchr(tmp, '.') ? "" : ".", e < 0 ? '-' : '+', abs(e));
    return;
  }
  nint = x < 1 ? 1 : (int)floor(log10(floor(x)) + 1e-12) + 1;
  dec = maxd - nint;
  if (dec < 0) dec = 0;
  snprintf(buf, bs, "%.*f", dec, x);
  p = strchr(buf, '.');
  if (p && (int)(p - buf) > nint && dec > 0) { /* rounding added a digit: 99999.99999 -> 100000.00 */
    snprintf(buf, bs, "%.*f", dec - 1, x);
    p = strchr(buf, '.');
  }
  if (!p) {
    strncat(buf, ".", bs - strlen(buf) - 1);
    return;
  }
  {
    size_t l = strlen(buf);
    char keep[128];
    snprintf(keep, sizeof keep, "%s", buf);
    if (dec > 15) { /* wide formats: a value with a short decimal form is exact */
      char sh[64];
      snprintf(sh, sizeof sh, "%.15g", x);
      if (!strchr(sh, 'e') && strchr(sh, '.') && strtod(sh, NULL) == x) {
        snprintf(buf, bs, "%s", sh);
        return;
      }
    }
    while (l > 0 && buf[l - 1] == '0') buf[--l] = 0;
    if (!trim && strtod(buf, NULL) != x) snprintf(buf, bs, "%s", keep);
  }
}
/* the same number without the trailing point: string(), polynomials, list items */
static void sci_fmt_short(char *buf, size_t bs, double x, int sign) {
  char t[128];
  size_t l;
  sci_fmt_abs(t, sizeof t, x, 1);
  l = strlen(t);
  if (l && t[l - 1] == '.') t[l - 1] = 0;
  snprintf(buf, bs, "%s%s", sign && x < 0 ? "-" : "", t);
}

/* ------------------------------------------------------------------ one-line expressions */
static int sci_expr_raw(cr_buf *b, const OV *v, int full); /* 0 = no such expression */
static void sci_expr_num(cr_buf *b, double re, const double *im) {
  char t[128];
  int z = 1;
  if (!im || re != 0 || *im == 0) {
    if (re != re) cr_bputs(b, "%nan");
    else if (re - re != 0) cr_bputs(b, re > 0 ? "%inf" : "-%inf");
    else {
      sci_fmt_short(t, sizeof t, re, 1);
      cr_bputs(b, t);
    }
    z = 0;
  }
  if (im && *im != 0) {
    cr_bputs(b, *im < 0 ? "-%i" : (z ? "%i" : "+%i"));
    if (fabs(*im) != 1) {
      sci_fmt_short(t, sizeof t, *im, 0);
      cr_bprintf(b, "*%s", t);
    }
  }
}
static void sci_poly_text(cr_buf *b, const OV *coef, const char *var, int expr) {
  oc_idx i, n = oc_numel(coef), any = 0;
  char t[128];
  for (i = 0; i < n; i++) {
    double re = coef->re[i], im = coef->im ? coef->im[i] : 0;
    if (re == 0 && im == 0) continue;
    if (im != 0) { /* (1+2i)s */
      char u[128];
      sci_fmt_short(t, sizeof t, re, 1);
      sci_fmt_short(u, sizeof u, im, 0);
      if (any) cr_bputs(b, expr ? "+" : " +");
      if (expr) cr_bprintf(b, "(%s%c%%i*%s)", t, im < 0 ? '-' : '+', u);
      else cr_bprintf(b, "(%s%c%si)", t, im < 0 ? '-' : '+', fabs(im) == 1 ? "" : u);
      if (i && expr) cr_bputs(b, "*");
    } else {
      if (any) cr_bputs(b, expr ? "" : " ");
      if (re < 0) cr_bputs(b, "-");
      else if (any) cr_bputs(b, "+");
      sci_fmt_short(t, sizeof t, re, 0);
      if (i == 0 || fabs(re) != 1) {
        cr_bputs(b, t);
        if (i && expr) cr_bputs(b, "*");
      }
    }
    if (i) cr_bprintf(b, "%s%s", expr ? "%" : "", var);
    if (i > 1) cr_bprintf(b, "^%d", (int)i);
    any = 1;
  }
  if (!any) cr_bputs(b, "0");
}
static void sci_expr_elem(cr_buf *b, const OV *v, oc_idx i) {
  if (v->sk == SK_STR) {
    char *s = sci_sget(v, i);
    cr_bprintf(b, "\"%s\"", s);
    free(s);
  } else if (v->sk == SK_POLY)
    sci_poly_text(b, v->cell[i], v->pv, 1);
  else if (v->cls == OC_LOGICAL)
    cr_bputs(b, v->re[i] ? "%t" : "%f");
  else if (oc_isint_cls(v->cls))
    cr_bprintf(b, "%.0f", v->re[i]);
  else
    sci_expr_num(b, v->re[i], v->im ? &v->im[i] : NULL);
}
static int sci_expr_raw(cr_buf *b, const OV *v, int full) {
  oc_idx i, j, n = oc_numel(v);
  if (v->sk == SK_VOID || v->sk == SK_HANDLE || v->cls == OC_FUNC) return 0;
  if (SCI_ISTL(v)) {
    if (sci_israt(v)) {
      if (!full || oc_numel(v->cell[1]) != 1) return 0;
      sci_expr_raw(b, v->cell[1], 1);
      cr_bputs(b, "/(");
      sci_expr_raw(b, v->cell[2], 1);
      cr_bputs(b, ")");
      return 1;
    }
    if (!full) return 0;
    cr_bputs(b, v->sk == SK_TLIST ? "tlist(" : "mlist(");
    for (i = 0; i < n; i++) {
      if (i) cr_bputs(b, ",");
      if (!sci_expr_raw(b, v->cell[i], full)) return 0;
    }
    cr_bputs(b, ")");
    return 1;
  }
  if (v->sk == SK_LIST) {
    cr_bputs(b, "list(");
    for (i = 0; i < n; i++) {
      if (i) cr_bputs(b, ",");
      if (!sci_expr_raw(b, v->cell[i], full)) return 0;
    }
    cr_bputs(b, ")");
    return 1;
  }
  if (v->cls == OC_STRUCT) {
    if (!full || n != 1) return 0;
    cr_bputs(b, "struct(");
    for (i = 0; i < v->nf; i++) {
      cr_bprintf(b, "%s\"%s\",", i ? "," : "", v->fn[i]);
      if (!sci_expr_raw(b, v->sv[i], full)) return 0;
    }
    cr_bputs(b, ")");
    return 1;
  }
  if (v->sp) {
    OV *f = oc_sp_full(v);
    int first = 1;
    cr_bputs(b, "sparse([");
    for (i = 0; i < v->r; i++)
      for (j = 0; j < v->c; j++)
        if (f->re[j * v->r + i] != 0) {
          cr_bprintf(b, "%s%d,%d", first ? "" : ";", (int)i + 1, (int)j + 1);
          first = 0;
        }
    cr_bputs(b, "],[");
    first = 1;
    for (i = 0; i < v->r; i++)
      for (j = 0; j < v->c; j++)
        if (f->re[j * v->r + i] != 0) {
          if (!first) cr_bputs(b, ";");
          if (v->cls == OC_LOGICAL) cr_bputs(b, "%t");
          else sci_expr_num(b, f->re[j * v->r + i], NULL);
          first = 0;
        }
    cr_bprintf(b, "],[%d,%d])", (int)v->r, (int)v->c);
    oc_unref(f);
    return 1;
  }
  if (oc_ndims(v) > 2) return 0;
  if (v->cls == OC_CELL && !v->sk) {
    cr_bputs(b, "{");
    for (i = 0; i < v->r; i++) {
      if (i) cr_bputs(b, ";");
      for (j = 0; j < v->c; j++) {
        if (j) cr_bputs(b, ",");
        if (!sci_expr_raw(b, v->cell[j * v->r + i], full)) return 0;
      }
    }
    cr_bputs(b, "}");
    return 1;
  }
  if (n == 0) {
    cr_bputs(b, "[]");
    return 1;
  }
  if (oc_isint_cls(v->cls)) cr_bprintf(b, "%s(", oc_class_name(v->cls));
  if (n > 1) cr_bputs(b, "[");
  for (i = 0; i < v->r; i++) {
    if (i) cr_bputs(b, ";");
    for (j = 0; j < v->c; j++) {
      if (j) cr_bputs(b, ",");
      sci_expr_elem(b, v, j * v->r + i);
    }
  }
  if (n > 1) cr_bputs(b, "]");
  if (oc_isint_cls(v->cls)) cr_bputs(b, ")");
  return 1;
}
/* malloc'd expression text, or NULL when there is none or it is longer than max */
static char *sci_expr(const OV *v, int full, size_t max) {
  cr_buf b = {0};
  cr_bputs(&b, "");
  if (!sci_expr_raw(&b, v, full) || (max && b.n > max)) {
    free(b.s);
    return NULL;
  }
  return b.s;
}

static const char *sci_dims(const OV *v) { /* "2x3" with all dimensions (rotating buffers) */
  static char bufs[4][96];
  static int k;
  char *o = bufs[k = (k + 1) & 3];
  int i, nd = oc_ndims(v), l = 0;
  for (i = 0; i < nd; i++) l += snprintf(o + l, 96 - (size_t)l, "%s%lld", i ? "x" : "", (long long)oc_dim(v, i));
  return o;
}
static const char *sci_tyname(const OV *v) {
  if (v->sk == SK_STR) return "string";
  if (v->sk == SK_POLY) return "polynomial";
  if (v->sk == SK_HANDLE) return "handle";
  if (sci_israt(v)) return "rational";
  if (v->sp) return v->cls == OC_LOGICAL ? "boolean sparse" : "sparse";
  if (v->cls == OC_LOGICAL) return "boolean";
  if (v->cls == OC_CELL) return "cell";
  if (v->cls == OC_STRUCT) return "struct";
  if (oc_isint_cls(v->cls)) return oc_class_name(v->cls);
  return "double";
}

/* ------------------------------------------------------------------ matrices */
static int sci_width(const char *s) { /* characters of a UTF-8 string */
  int n = 0;
  for (; *s; s++)
    if (((unsigned char)*s & 0xC0) != 0x80) n++;
  return n;
}
static void sci_pad(int n) {
  for (; n > 0; n--) putchar(' ');
}
static void sci_colhead(oc_idx a, oc_idx b, oc_idx n) { /* the header of one block of a wide matrix */
  if (a == 0 && b == n) return;
  if (sci_blank && a > 0) printf("\n");
  if (b - a == 1) printf("         column %lld\n", (long long)b);
  else printf("         column %lld to %lld\n", (long long)a + 1, (long long)b);
  if (sci_blank) printf("\n");
}

static void sci_print_num(const double *re, const double *im, oc_idx r, oc_idx c) {
  int *w = (int *)oc_malloc(sizeof(int) * (size_t)(c ? c : 1)), *wi = (int *)oc_malloc(sizeof(int) * (size_t)(c ? c : 1));
  int trim = c != 1, l;
  oc_idx i, j, a, b;
  char t[128];
  for (j = 0; j < c; j++) {
    w[j] = wi[j] = 0;
    for (i = 0; i < r; i++) {
      sci_fmt_abs(t, sizeof t, re[j * r + i], trim);
      if ((l = (int)strlen(t)) > w[j]) w[j] = l;
      if (im) {
        sci_fmt_abs(t, sizeof t, im[j * r + i], trim);
        if ((l = (int)strlen(t)) > wi[j]) wi[j] = l;
      }
    }
  }
  for (a = 0; a < c; a = b) {
    int tot = 0;
    for (b = a; b < c; b++) {
      l = 3 + w[b] + (im ? 4 + wi[b] : 0);
      if (b > a && tot + l > SCI_PAGE) break;
      tot += l;
    }
    sci_colhead(a, b, c);
    for (i = 0; i < r; i++) {
      for (j = a; j < b; j++) {
        double x = re[j * r + i];
        sci_fmt_abs(t, sizeof t, x, trim);
        printf("  %c%s", x < 0 ? '-' : ' ', t);
        sci_pad(w[j] - (int)strlen(t));
        if (im) {
          double y = im[j * r + i];
          sci_fmt_abs(t, sizeof t, y, trim);
          if (!strcmp(t, "1.")) t[0] = 0;
          printf(" %c %si", y < 0 ? '-' : '+', t);
          sci_pad(wi[j] - (int)strlen(t));
        }
      }
      printf("\n");
    }
  }
  free(w);
  free(wi);
}
static void sci_print_bool(const double *re, oc_idx r, oc_idx c) {
  oc_idx a, b, i, j, per = (SCI_PAGE - 1) / 2;
  for (a = 0; a < c; a = b) {
    b = a + per < c ? a + per : c;
    if (a > 0 || b < c) printf("\n       column %lld to %lld\n\n", (long long)a + 1, (long long)b);
    for (i = 0; i < r; i++) {
      printf(" ");
      for (j = a; j < b; j++) printf(" %c", re[j * r + i] ? 'T' : 'F');
      printf("\n");
    }
  }
}
static void sci_print_int(const double *re, oc_idx r, oc_idx c) {
  int *w = (int *)oc_malloc(sizeof(int) * (size_t)(c ? c : 1));
  oc_idx a, b, i, j;
  char t[64];
  for (j = 0; j < c; j++) {
    w[j] = 0;
    for (i = 0; i < r; i++) {
      int l = snprintf(t, sizeof t, "%.0f", fabs(re[j * r + i]));
      if (l > w[j]) w[j] = l;
    }
  }
  for (a = 0; a < c; a = b) {
    int tot = 0;
    for (b = a; b < c; b++) {
      if (b > a && tot + 2 + w[b] > SCI_PAGE + (a > 0)) break; /* later blocks take one column more */
      tot += 2 + w[b];
    }
    sci_colhead(a, b, c);
    for (i = 0; i < r; i++) {
      for (j = a; j < b; j++) printf(" %*.0f", w[j] + 1, re[j * r + i] + 0.0);
      printf("\n");
    }
  }
  free(w);
}
/* left-aligned text columns; `look`: cells decide on a break one column ahead, as Scilab does */
static void sci_print_text(char **s, oc_idx r, oc_idx c, int sep, int lead, int look, int gap) {
  int *w = (int *)oc_malloc(sizeof(int) * (size_t)(c ? c : 1));
  oc_idx a, b, i, j;
  for (j = 0; j < c; j++) {
    w[j] = 0;
    for (i = 0; i < r; i++) {
      int l = sci_width(s[j * r + i]);
      if (l > w[j]) w[j] = l;
    }
  }
  for (a = 0; a < c; a = b) {
    int tot = 0;
    for (b = a; b < c; b++) {
      int next = tot + w[b] + sep + (look && b + 1 < c ? w[b + 1] + sep : 0);
      if (b > a && next > SCI_PAGE && !(look && b + 1 == c)) break;
      tot += w[b] + sep;
    }
    if (!look) sci_colhead(a, b, c);
    else if (a > 0 || b < c) { /* cells: blank lines around every block in all modes */
      if (b - a == 1) printf("\n         column %lld\n\n", (long long)b);
      else printf("         column %lld to %lld\n\n", (long long)a + 1, (long long)b);
    }
    for (i = 0; i < r; i++) {
      if (gap && i) printf("\n");
      sci_pad(lead);
      for (j = a; j < b; j++) {
        if (j > a) sci_pad(sep);
        fputs(s[j * r + i], stdout);
        sci_pad(w[j] - sci_width(s[j * r + i]));
      }
      printf("\n");
    }
    if (look && (a > 0 || b < c)) printf("\n");
  }
  free(w);
}
static void sci_print_strs(OV *const *cell, oc_idx r, oc_idx c) {
  oc_idx i, n = r * c;
  char **s = (char **)oc_malloc(sizeof(char *) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) {
    char *t = oc_to_cstr(cell[i]);
    size_t l = strlen(t) + 3;
    s[i] = (char *)oc_malloc(l);
    snprintf(s[i], l, "\"%s\"", t);
    free(t);
  }
  sci_print_text(s, r, c, 2, 2, 0, 0);
  for (i = 0; i < n; i++) free(s[i]);
  free(s);
}
static char *sci_cell_text(const OV *v) { /* an element inside a displayed cell */
  char t[128], *e;
  if (v->sk == SK_LIST) {
    if (oc_numel(v) == 0) return oc_strdup("(empty list)");
    snprintf(t, sizeof t, oc_numel(v) == 1 ? "(1-element list)" : "(%lld-elements list)", (long long)oc_numel(v));
    return oc_strdup(t);
  }
  if (sci_israt(v)) return oc_strdup("[rational]");
  if (SCI_ISTL(v)) return oc_strdup(sci_tltype(v));
  if (v->sk == SK_VOID) return oc_strdup("void");
  if (v->cls == OC_FUNC) return oc_strdup("function");
  if (v->cls == OC_STRUCT) {
    if (oc_numel(v) == 1) return oc_strdup("[struct]");
    snprintf(t, sizeof t, "[%s struct]", sci_dims(v));
    return oc_strdup(t);
  }
  if (v->cls == OC_CELL && !v->sk) {
    snprintf(t, sizeof t, "{%s cell}", sci_dims(v));
    return oc_strdup(t);
  }
  if (!v->sp && (v->r == 1 || oc_numel(v) == 0) && (e = sci_expr(v, 0, sci_isstr1(v) ? 0 : 40)) != NULL) return e;
  snprintf(t, sizeof t, "[%s %s]", sci_dims(v), sci_tyname(v));
  return oc_strdup(t);
}
static void sci_print_cells(OV *const *cell, oc_idx r, oc_idx c) {
  oc_idx i, n = r * c;
  char **s = (char **)oc_malloc(sizeof(char *) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) s[i] = sci_cell_text(cell[i]);
  sci_print_text(s, r, c, 4, 2, 1, 0);
  for (i = 0; i < n; i++) free(s[i]);
  free(s);
}
static void sci_print_polys(OV *const *cell, const char *var, oc_idx r, oc_idx c) {
  oc_idx i, n = r * c;
  char **s = (char **)oc_malloc(sizeof(char *) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) {
    cr_buf b = {0};
    sci_poly_text(&b, cell[i], var, 0);
    s[i] = b.s;
  }
  if (n == 1 && strlen(s[0]) + 2 > SCI_PAGE) { /* one long polynomial continues on indented lines */
    const char *p = s[0];
    int col = 2;
    printf("  ");
    while (*p) {
      const char *q = strchr(p + 1, ' ');
      int l = q ? (int)(q - p) : (int)strlen(p);
      if (col + l > SCI_PAGE && col > 3) {
        printf(" \n  ");
        col = 2;
      }
      printf("%.*s", l, p);
      col += l;
      p += l;
    }
    printf("\n");
  } else
    sci_print_text(s, r, c, 2, 2, 0, sci_blank);
  for (i = 0; i < n; i++) free(s[i]);
  free(s);
}
static void sci_center(const char *t, int w) {
  int l = (int)strlen(t), a = (w - l) / 2;
  sci_pad(a);
  fputs(t, stdout);
  sci_pad(w - l - a);
}
static void sci_print_rat(const OV *v) {
  OV *nm = v->cell[1], *dn = v->cell[2], *tn = NULL, *td = NULL;
  oc_idx r, c, i, j, a, b;
  char ***s;
  int *w, k;
  if (!SCI_ISPOLY(nm)) nm = tn = sci_topoly(nm, SCI_ISPOLY(dn) ? dn->pv : "s");
  if (!SCI_ISPOLY(dn)) dn = td = sci_topoly(dn, nm->pv);
  r = nm->r;
  c = nm->c;
  s = (char ***)oc_malloc(sizeof(char **) * 2);
  w = (int *)oc_calloc((size_t)(c ? c : 1), sizeof(int));
  for (k = 0; k < 2; k++) {
    s[k] = (char **)oc_malloc(sizeof(char *) * (size_t)(r * c ? r * c : 1));
    for (i = 0; i < r * c; i++) {
      cr_buf t = {0};
      sci_poly_text(&t, (k ? dn : nm)->cell[i], (k ? dn : nm)->pv, 0);
      s[k][i] = t.s;
      if ((int)strlen(t.s) > w[i / r]) w[i / r] = (int)strlen(t.s);
    }
  }
  for (a = 0; a < c; a = b) {
    int tot = 3;
    for (b = a; b < c; b++) {
      if (b > a && tot + w[b] + 2 > SCI_PAGE) break;
      tot += w[b] + 2;
    }
    sci_colhead(a, b, c);
    for (i = 0; i < r; i++)
      for (k = 0; k < 3; k++) {
        printf("   ");
        for (j = a; j < b; j++) {
          const char *p = s[0][j * r + i], *q = s[1][j * r + i];
          if (k == 1) {
            int l = (int)strlen(p) > (int)strlen(q) ? (int)strlen(p) : (int)strlen(q), x = (w[j] - l) / 2, m;
            sci_pad(x);
            for (m = 0; m < l; m++) putchar('-');
            sci_pad(w[j] - l - x);
          } else
            sci_center(k ? q : p, w[j]);
          printf("  ");
        }
        printf("\n");
      }
  }
  for (k = 0; k < 2; k++) {
    for (i = 0; i < r * c; i++) free(s[k][i]);
    free(s[k]);
  }
  free(s);
  free(w);
  oc_unref(tn);
  oc_unref(td);
}
static int sci_digits(oc_idx n) {
  int d = 1;
  while (n >= 10) {
    n /= 10;
    d++;
  }
  return d;
}
static void sci_print_sparse(const OV *v) {
  OV *f = oc_sp_full(v);
  oc_idx i, j;
  int wr = sci_digits(v->r) + 2, wc = sci_digits(v->c) + 2;
  char t[128];
  for (i = 0; i < v->r; i++)
    for (j = 0; j < v->c; j++) {
      double x = f->re[j * v->r + i];
      if (x == 0) continue;
      printf("(%*lld,%*lld)\t", wr, (long long)i + 1, wc, (long long)j + 1);
      if (v->cls == OC_LOGICAL) printf("T\n");
      else {
        sci_fmt_abs(t, sizeof t, x, 0);
        printf(" %c%s\n", x < 0 ? '-' : ' ', t);
      }
    }
  oc_unref(f);
}

static void sci_items(const OV *v, int ind);
/* one element of a list or struct: `label = expression` or `label: description` and its own elements */
static void sci_item(const OV *v, const char *label, int ind) {
  char *e;
  sci_pad(ind);
  fputs(label, stdout);
  if (v->sk == SK_VOID) printf(": void\n");
  else if (SCI_ISH(v) && oc_numel(v) == 1 && sci_hname_hook) printf(": [%s]\n", sci_hname_hook(v));
  else if (v->cls == OC_FUNC) printf(": function\n");
  else if (v->sk == SK_LIST) {
    if (oc_numel(v) == 0) printf(": (empty list)\n");
    else {
      printf(oc_numel(v) == 1 ? ": (1-element list)\n" : ": (%lld-elements list)\n", (long long)oc_numel(v));
      if (ind < 10) sci_items(v, ind + 4);
    }
  } else if (SCI_ISTL(v) && !sci_israt(v)) {
    printf(": (%s %s) with fields:\n", sci_tltype(v), v->sk == SK_TLIST ? "tlist" : "mlist");
    if (ind < 10) sci_items(v, ind + 4);
  } else if (v->cls == OC_STRUCT) {
    if (oc_numel(v) == 0 && v->nf == 0) printf(": [0x0 struct] with no field\n");
    else {
      if (oc_numel(v) == 1) printf(": [struct] with fields:\n");
      else printf(": [%s struct] with fields:\n", sci_dims(v));
      if (ind < 10) sci_items(v, ind + 4);
    }
  } else if (!sci_israt(v) && (e = sci_expr(v, 0, 40)) != NULL) {
    printf(" = %s\n", e);
    free(e);
  } else if (v->cls == OC_CELL && !v->sk)
    printf(": {%s cell}\n", sci_dims(v));
  else if ((v->sk == SK_POLY || sci_israt(v)) && oc_numel(sci_israt(v) ? v->cell[1] : v) == 1)
    printf(": [%s]\n", sci_tyname(v));
  else
    printf(": [%s %s]\n", sci_dims(sci_israt(v) ? v->cell[1] : v), sci_tyname(v));
}
static void sci_items(const OV *v, int ind) {
  oc_idx i, n = oc_numel(v);
  char lab[160];
  if (v->cls == OC_STRUCT) {
    for (i = 0; i < v->nf; i++) {
      if (n == 1) sci_item(v->sv[i], v->fn[i], ind);
      else {
        sci_pad(ind);
        printf("%s\n", v->fn[i]);
      }
    }
    return;
  }
  if (SCI_ISTL(v)) {
    OV *h = v->cell[0];
    static const char *const lss[] = {"A (matrix)", "B (matrix)", "C (matrix)", "D (matrix)", "X0 (initial state)", "dt (time domain)"};
    int ss = !strcmp(sci_tltype(v), "lss");
    for (i = 1; i < oc_numel(h); i++) {
      char *nm = sci_sget(h, i);
      if (i < n) sci_item(v->cell[i], ss && i <= 6 ? lss[i - 1] : nm, ind);
      free(nm);
    }
    return;
  }
  for (i = 0; i < n; i++) {
    snprintf(lab, sizeof lab, "(%lld)", (long long)i + 1);
    sci_item(v->cell[i], lab, ind);
  }
}

static void sci_func_head(const OV *v, const char *name);

/* the value itself, without `name = ` */
static void sci_impl_text(cr_buf *b, const OV *v) {
  int k;
  if (v->magic == 1) {
    cr_bputs(b, ":");
    return;
  }
  for (k = 0; k < 3; k++) {
    const OV *e = v->cell[k];
    if (k) cr_bputc(b, ':');
    if (e->sk == SK_POLY) sci_poly_text(b, e->cell[0], e->pv, 0);
    else sci_expr_num(b, e->re[0], NULL);
  }
}
static void sci_body(const OV *v, const char *name) {
  if (v->sk == SK_IMPL || v->magic == 1) {
    cr_buf b = {0};
    cr_bputs(&b, "");
    sci_impl_text(&b, v);
    printf(" %s\n", b.s);
    free(b.s);
    return;
  }
  if (SCI_ISH(v) && oc_numel(v) && sci_hbody_hook) {
    sci_hbody_hook(v);
    return;
  }
  if (v->cls == OC_FUNC) {
    sci_func_head(v, name);
    return;
  }
  if (sci_israt(v)) {
    sci_print_rat(v);
    return;
  }
  if (SCI_ISLIST(v) || v->cls == OC_STRUCT) {
    sci_items(v, 2);
    return;
  }
  if (v->sp) {
    sci_print_sparse(v);
    return;
  }
  if (oc_numel(v) == 0) {
    printf(v->cls == OC_CELL && !v->sk ? "  {}\n" : "    []\n");
    return;
  }
  {
    int nd = oc_ndims(v), k;
    oc_idx r = v->r, c = nd > 2 ? oc_dim(v, 1) : v->c, page, np = v->c / (c ? c : 1), off;
    for (page = 0; page < np; page++) {
      if (nd > 2) {
        oc_idx q = page;
        printf("(:,:");
        for (k = 2; k < nd; k++) {
          printf(",%lld", (long long)(q % oc_dim(v, k)) + 1);
          q /= oc_dim(v, k);
        }
        printf(")\n\n");
      }
      off = page * r * c;
      if (v->sk == SK_STR) sci_print_strs(v->cell + off, r, c);
      else if (v->sk == SK_POLY) sci_print_polys(v->cell + off, v->pv, r, c);
      else if (v->cls == OC_CELL) sci_print_cells(v->cell + off, r, c);
      else if (v->cls == OC_LOGICAL) sci_print_bool(v->re + off, r, c);
      else if (oc_isint_cls(v->cls)) sci_print_int(v->re + off, r, c);
      else sci_print_num(v->re + off, v->im ? v->im + off : NULL, r, c);
      if (sci_blank && page + 1 < np) printf("\n");
    }
  }
}

/* user-defined display of a tlist type: %type_p(x) */
static int sci_user_print(OV *v) {
  char nm[128];
  oc_fn f;
  OV *out[1] = {NULL};
  if (!SCI_ISTL(v) || sci_israt(v)) return 0;
  snprintf(nm, sizeof nm, "%%%s_p", sci_tltype(v));
  if ((f = oc_lookup_fn(nm)) == NULL) return 0;
  f(NULL, 1, &v, 0, out);
  oc_unref(out[0]);
  return 1;
}

static void sci_header(const OV *v, const char *name) {
  if (v->cls == OC_FUNC) printf(" %s = function\n", name);
  else if (SCI_ISH(v) && oc_numel(v) == 1 && sci_hname_hook) printf(" %s = [%s] with properties:\n", name, sci_hname_hook(v));
  else if (v->sk == SK_IMPL || v->magic == 1) printf(" %s = \n", name);
  else if (v->sk == SK_VOID) printf(" %s = void\n", name);
  else if (v->sk == SK_LIST) {
    if (oc_numel(v) == 0) printf(" %s = (empty list)\n", name);
    else printf(oc_numel(v) == 1 ? " %s = (1-element list)\n" : " %s = (%lld-elements list)\n", name, (long long)oc_numel(v));
  } else if (sci_israt(v)) {
    const char *pv = SCI_ISPOLY(v->cell[2]) ? v->cell[2]->pv : (SCI_ISPOLY(v->cell[1]) ? v->cell[1]->pv : "s");
    if (oc_numel(v->cell[1]) == 1) printf(" %s = [rational] of %s\n", name, pv);
    else printf(" %s = [%s rational] of %s\n", name, sci_dims(v->cell[1]), pv);
  } else if (SCI_ISTL(v)) {
    if (!strcmp(sci_tltype(v), "lss")) printf(" %s = [state-space]\n", name);
    else printf(" %s = (%s %s) with fields:\n", name, sci_tltype(v), v->sk == SK_TLIST ? "tlist" : "mlist");
  } else if (v->cls == OC_STRUCT) {
    if (v->nf == 0 && oc_numel(v) == 0) printf(" %s = [0x0 struct] with no field\n", name);
    else if (oc_numel(v) == 1) printf(" %s = [struct] with fields:\n", name);
    else printf(" %s = [%s struct] with fields:\n", name, sci_dims(v));
  } else if (v->cls == OC_CELL && !v->sk)
    printf(" %s = {%s cell}\n", name, sci_dims(v));
  else if (v->sp) {
    OV *f = oc_sp_full(v);
    oc_idx i, nz = 0;
    for (i = 0; i < oc_numel(f); i++) nz += f->re[i] != 0;
    printf(nz ? " %s = [%s %s]\n" : " %s = [%s zero %s]\n", name, sci_dims(v), sci_tyname(v));
    oc_unref(f);
  } else if (oc_numel(v) == 0)
    printf(" %s = \n", name);
  else if (v->sk == SK_POLY) {
    if (oc_numel(v) == 1) printf(" %s = [polynomial] of %s\n", name, v->pv);
    else printf(" %s = [%s polynomial] of %s\n", name, sci_dims(v), v->pv);
  } else if (oc_numel(v) == 1) {
    if (oc_isint_cls(v->cls)) printf(" %s = [%s]\n", name, oc_class_name(v->cls));
    else printf(" %s = \n", name);
  } else
    printf(" %s = [%s %s]\n", name, sci_dims(v), sci_tyname(v));
}

static int sci_curmode(void) { return oc_tb_top ? oc_tb_top->mode : -1; }

void sci_display(OV *v, const char *name) {
  if (v && v->sk == SK_NULL) return;
  int m = sci_curmode();
  if (m < 0 || !v) return;
  sci_blank = m >= 2; /* modes 0 and 1 are compact */
  if (sci_blank) printf("\n");
  sci_header(v, name);
  if (sci_user_print(v)) return;
  if (sci_blank) printf("\n");
  if (v->sk == SK_VOID) printf("\n");
  if (!(v->sk == SK_VOID || (v->sk == SK_LIST && oc_numel(v) == 0) || (v->cls == OC_STRUCT && v->nf == 0 && oc_numel(v) == 0))) {
    sci_body(v, name);
  }
}
static void sci_disp1(OV *v) {
  int m = sci_curmode();
  sci_blank = m >= 2;
  if (sci_user_print(v)) return;
  if (sci_blank) printf("\n");
  if (SCI_ISH(v) && oc_numel(v) == 1 && sci_hname_hook) printf("  [%s] with properties:\n", sci_hname_hook(v));
  if (v->cls == OC_STRUCT) {
    if (v->nf == 0 && oc_numel(v) == 0) printf("  [0x0 struct] with no field\n");
    else if (oc_numel(v) == 1) printf("  [struct] with fields:\n");
    else printf("  [%s struct] with fields:\n", sci_dims(v));
    if (sci_blank) printf("\n");
  } else if (v->sp)
    printf(sci_blank ? "  [%s %s]\n\n" : "  [%s %s]\n", sci_dims(v), sci_tyname(v));
  sci_body(v, NULL);
}
