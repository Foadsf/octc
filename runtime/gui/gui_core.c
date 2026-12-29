/*
 * gui_core.c - the Handle Graphics object system: handles, properties (defaults,
 * normalisation, units), callbacks, input handling, the event loop, and the core
 * graphics builtins (figure, uipanel, uicontrol, uimenu, axes, set, get, ...).
 */

#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif

static double gui_time(void) { return oc_now(); }

/* ================================================================== handles */

static gui_obj **gui_all;
static int gui_nall, gui_call;
static gui_obj *gui_rootobj;
static gui_obj *gui_lastfind;
static int gui_next_id = 1;
static gui_obj *gui_cbo_stack[64]; /* gcbo */
static int gui_ncbo;
static int gui_display = -1;       /* -1 unknown, 0 headless, 1 display */
static int gui_inited;
static double gui_autoclose_at;    /* OCTC_GUI_AUTOCLOSE support */

static void gui_defaults(gui_obj *o);
static void gui_init(void);
static void gui_paint_now(gui_obj *fig);
static int gui_toolbar_wanted(gui_obj *fig); /* gui_tools.c */
static int gui_toolbar_h(gui_obj *fig);
static void gui_paint_toolbar(gui_obj *fig);
static void gui_tool_band(gui_obj *fig);
static int gui_tool_event(gui_obj *fig, const gb_event *e);

/* set by the Scilab layer (gui_scilab.c): string callbacks */
static void (*gui_cb_hook)(gui_obj *src, OV *cb, const char *prop);

static gui_obj *gui_root(void) {
  if (!gui_rootobj) {
    gui_rootobj = (gui_obj *)oc_calloc(1, sizeof(gui_obj));
    gui_rootobj->type = GT_ROOT;
    gui_rootobj->alive = 1;
    gui_rootobj->h = 0;
    gui_defaults(gui_rootobj);
  }
  return gui_rootobj;
}

static gui_obj *gui_from_handle(double h) {
  int i;
  if (h == 0) return gui_root();
  if (gui_lastfind && gui_lastfind->alive && gui_lastfind->h == h) return gui_lastfind;
  for (i = 0; i < gui_nall; i++)
    if (gui_all[i]->h == h && gui_all[i]->alive) return gui_lastfind = gui_all[i];
  return NULL;
}

static gui_obj *gui_from_ov(OV *v, const char *fname, int argi) {
  gui_obj *o;
  if (!v || !oc_hasdata_cls(v->cls) || oc_numel(v) != 1) oc_error("%s: invalid graphics handle%s", fname, argi ? "" : "");
  o = gui_from_handle(v->re[0]);
  if (!o) oc_error("%s: invalid graphics object (= %g)", fname, v->re[0]);
  return o;
}

static int gui_is_handle_ov(OV *v) {
  return v && oc_hasdata_cls(v->cls) && oc_numel(v) == 1 && v->cls != OC_CHAR && gui_from_handle(v->re[0]) != NULL;
}

static gui_obj *gui_figure_of(gui_obj *o) {
  while (o && o->type != GT_FIGURE) o = o->parent;
  return o;
}

static void gui_dirty(gui_obj *o) {
  gui_obj *f = gui_figure_of(o);
  if (f) f->dirty = 1;
}

static void gui_kid_add(gui_obj *p, gui_obj *o) {
  if (p->nkids == p->ckids) {
    p->ckids = p->ckids ? p->ckids * 2 : 8;
    p->kids = (gui_obj **)oc_realloc(p->kids, sizeof(gui_obj *) * (size_t)p->ckids);
  }
  p->kids[p->nkids++] = o;
}

static void gui_kid_remove(gui_obj *p, gui_obj *o) {
  int i;
  if (!p) return;
  for (i = 0; i < p->nkids; i++)
    if (p->kids[i] == o) {
      memmove(p->kids + i, p->kids + i + 1, sizeof(gui_obj *) * (size_t)(p->nkids - i - 1));
      p->nkids--;
      return;
    }
}

static double gui_new_figure_number(void) {
  int n = 1, i, used;
  for (;; n++) {
    used = 0;
    for (i = 0; i < gui_nall; i++)
      if (gui_all[i]->alive && gui_all[i]->type == GT_FIGURE && gui_all[i]->h == n) used = 1;
    if (!used) return n;
  }
}

static const char *gui_type_name(int t);
static int gui_find(gui_obj *o, const char *name);

/* set(0|fig|panel, 'Default<Type><Property>', value) applies to objects created below that ancestor */
static void gui_apply_user_defaults(gui_obj *o) {
  gui_obj *chain[16];
  int n = 0, k, i;
  const char *tn;
  size_t tl;
  gui_obj *a;
  if (o->type == GT_ROOT) return;
  for (a = o->parent; a && n < 16; a = a->parent) chain[n++] = a;
  tn = gui_type_name(o->type);
  tl = strlen(tn);
  for (k = n - 1; k >= 0; k--) /* root first, nearest ancestor last */
    for (i = 0; i < chain[k]->npr; i++) {
      const char *nm = chain[k]->pr[i].name;
      OV *v = chain[k]->pr[i].v;
      char *s;
      int idx;
      if (strncmp(nm, "Default", 7) != 0 || strlen(nm) <= 7 + tl) continue;
      {
        size_t q;
        int ok = 1;
        for (q = 0; q < tl; q++)
          if (tolower((unsigned char)nm[7 + q]) != tn[q]) ok = 0;
        if (!ok) continue;
      }
      s = (char *)nm + 7 + tl;
      if (v->cls == OC_CHAR && v->r == 1) {
        char *t = oc_to_cstr(v);
        int rm = gui_ieq(t, "remove") || gui_ieq(t, "factory");
        free(t);
        if (rm) continue;
      }
      idx = gui_find(o, s);
      if (idx >= 0) gui_put(o, o->pr[idx].name, oc_ref(v));
    }
}

static gui_obj *gui_new(int type, gui_obj *parent) {
  gui_obj *o = (gui_obj *)oc_calloc(1, sizeof(gui_obj));
  o->type = type;
  o->alive = 1;
  o->menu_open = -1;
  o->scale = 1;
  o->popup_hot = -1;
  o->color_index = 0;
  if (type == GT_FIGURE) o->h = gui_new_figure_number();
  else o->h = -(double)(gui_next_id++) - 0.5;
  if (gui_nall == gui_call) {
    gui_call = gui_call ? gui_call * 2 : 64;
    gui_all = (gui_obj **)oc_realloc(gui_all, sizeof(gui_obj *) * (size_t)gui_call);
  }
  gui_all[gui_nall++] = o;
  o->parent = parent;
  if (parent) gui_kid_add(parent, o);
  gui_defaults(o);
  gui_apply_user_defaults(o);
  gui_dirty(o);
  return o;
}

static void gui_fire(gui_obj *o, const char *prop, OV *evt);
static void gui_set_current_figure(gui_obj *f);

static void gui_forget(gui_obj *o) {
  int i;
  for (i = 0; i < gui_nall; i++) {
    gui_obj *f = gui_all[i];
    if (f->type != GT_FIGURE) continue;
    if (f->focus == o) f->focus = NULL;
    if (f->hover == o) f->hover = NULL;
    if (f->press == o) f->press = NULL;
    if (f->capture == o) f->capture = NULL;
    if (f->popup == o) f->popup = NULL;
    if (f->tip == o) f->tip = NULL;
  }
  if (gui_lastfind == o) gui_lastfind = NULL;
}

static void gui_delete(gui_obj *o) {
  int i;
  gui_obj *p;
  if (!o || !o->alive || o->type == GT_ROOT) return;
  if (gui_is(o, "BeingDeleted", "on")) return;
  gui_put(o, "BeingDeleted", oc_str("on"));
  gui_fire(o, "DeleteFcn", NULL);
  while (o->nkids > 0) {
    gui_obj *k = o->kids[o->nkids - 1];
    gui_delete(k);
    if (o->nkids > 0 && o->kids[o->nkids - 1] == k) o->nkids--; /* defensive */
  }
  p = o->parent;
  if (p) gui_dirty(p);
  gui_kid_remove(p, o);
  o->alive = 0;
  gui_forget(o);
  if (o->type == GT_FIGURE) {
    if (o->win) gb_destroy(o->win);
    o->win = NULL;
    free(o->td_base);
    o->td_base = NULL;
    free(o->fb);
    o->fb = NULL;
    /* new current figure: most recently created remaining one */
    {
      gui_obj *r = gui_root(), *best = NULL;
      for (i = 0; i < r->nkids; i++)
        if (r->kids[i]->alive && r->kids[i]->type == GT_FIGURE) best = r->kids[i];
      gui_put(r, "CurrentFigure", best ? oc_scalar(best->h) : oc_empty());
    }
  } else if (p && p->type == GT_FIGURE) {
    OV *ca = gui_get(p, "CurrentAxes");
    if (ca && oc_numel(ca) == 1 && ca->re[0] == o->h) {
      gui_obj *best = NULL;
      for (i = 0; i < p->nkids; i++)
        if (p->kids[i]->alive && p->kids[i]->type == GT_AXES) best = p->kids[i];
      gui_put(p, "CurrentAxes", best ? oc_scalar(best->h) : oc_empty());
    }
  }
  for (i = 0; i < o->npr; i++) {
    free(o->pr[i].name);
    oc_unref(o->pr[i].v);
  }
  free(o->pr);
  o->pr = NULL;
  o->npr = 0;
  free(o->kids);
  o->kids = NULL;
  free(o->ebuf);
  o->ebuf = NULL;
  for (i = 0; i < gui_nall; i++)
    if (gui_all[i] == o) {
      gui_all[i] = gui_all[--gui_nall];
      break;
    }
  /* objects are not freed: stale pointers held by C frames stay harmless (alive == 0) */
}

/* ================================================================== properties */

static int gui_ieq(const char *a, const char *b) {
  for (; *a && *b; a++, b++)
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
  return *a == *b;
}

static int gui_find(gui_obj *o, const char *name) {
  int i, hit = -1, nhit = 0;
  size_t n = strlen(name);
  for (i = 0; i < o->npr; i++)
    if (!((o->pr[i].name[0] ^ name[0]) & 0xDF) && gui_ieq(o->pr[i].name, name)) return i;
  /* unique case-insensitive prefix (Octave accepts abbreviated property names) */
  if (n >= 3)
    for (i = 0; i < o->npr; i++) {
      size_t k;
      for (k = 0; k < n; k++)
        if (tolower((unsigned char)o->pr[i].name[k]) != tolower((unsigned char)name[k])) break;
      if (k == n && o->pr[i].name[0] != '_') {
        hit = i;
        nhit++;
      }
    }
  return nhit == 1 ? hit : -1;
}

static OV *gui_get(gui_obj *o, const char *name) {
  int i = gui_find(o, name);
  return i >= 0 ? o->pr[i].v : NULL;
}

static void gui_put(gui_obj *o, const char *name, OV *v) {
  int i = gui_find(o, name);
  if (i >= 0 && gui_ieq(o->pr[i].name, name)) {
    oc_unref(o->pr[i].v);
    o->pr[i].v = v;
    return;
  }
  if (i >= 0 && strlen(name) < strlen(o->pr[i].name)) { /* abbreviation of an existing property */
    oc_unref(o->pr[i].v);
    o->pr[i].v = v;
    return;
  }
  if (o->npr == o->cpr) {
    o->cpr = o->cpr ? o->cpr * 2 : 32;
    o->pr = (gui_prop *)oc_realloc(o->pr, sizeof(gui_prop) * (size_t)o->cpr);
  }
  o->pr[o->npr].name = oc_strdup(name);
  o->pr[o->npr].v = v;
  o->npr++;
}

static OV *gui_vecv(int n, const double *v) {
  OV *r = oc_alloc(OC_DOUBLE, 1, n);
  int k;
  for (k = 0; k < n; k++) r->re[k] = v[k];
  return r;
}

static OV *gui_rgbv(double r, double g, double b) {
  double v[3];
  v[0] = r;
  v[1] = g;
  v[2] = b;
  return gui_vecv(3, v);
}

static int gui_is(gui_obj *o, const char *name, const char *val) {
  OV *v = gui_get(o, name);
  char buf[64];
  size_t n;
  if (!v || v->cls != OC_CHAR) return 0;
  n = (size_t)oc_numel(v);
  if (n >= sizeof buf) return 0;
  {
    size_t k;
    for (k = 0; k < n; k++) buf[k] = (char)v->re[k];
    buf[n] = 0;
  }
  return gui_ieq(buf, val);
}

static int gui_on(gui_obj *o, const char *name) { return gui_is(o, name, "on"); }

static double gui_num(gui_obj *o, const char *name, double def) {
  OV *v = gui_get(o, name);
  if (!v || !oc_hasdata_cls(v->cls) || v->cls == OC_CHAR || oc_numel(v) < 1) return def;
  return v->re[0];
}

static int gui_vec(gui_obj *o, const char *name, double *out, int n) {
  OV *v = gui_get(o, name);
  int k, m;
  if (!v || !oc_hasdata_cls(v->cls) || v->cls == OC_CHAR) return 0;
  m = (int)oc_numel(v);
  if (m > n) m = n;
  for (k = 0; k < m; k++) out[k] = v->re[k];
  return m;
}

static int gui_color(gui_obj *o, const char *name, double *rgb) {
  OV *v = gui_get(o, name);
  if (!v || !oc_hasdata_cls(v->cls) || v->cls == OC_CHAR || oc_numel(v) != 3) return 0;
  rgb[0] = v->re[0];
  rgb[1] = v->re[1];
  rgb[2] = v->re[2];
  return 1;
}

static const char *gui_strp(gui_obj *o, const char *name, char *buf, size_t n) {
  OV *v = gui_get(o, name);
  size_t k, m;
  buf[0] = 0;
  if (!v || v->cls != OC_CHAR) return buf;
  m = (size_t)oc_numel(v);
  if (m >= n) m = n - 1;
  for (k = 0; k < m; k++) buf[k] = (char)v->re[k];
  buf[m] = 0;
  return buf;
}

/* UTF-8 encode the code points of a char array row (chars hold Latin-1 / Unicode values) */
static void gui_utf8_put(char **b, size_t *n, size_t *cap, unsigned cp) {
  char tmp[4];
  int k, l;
  if (cp < 0x80) { tmp[0] = (char)cp; l = 1; }
  else if (cp < 0x800) { tmp[0] = (char)(0xC0 | (cp >> 6)); tmp[1] = (char)(0x80 | (cp & 63)); l = 2; }
  else if (cp < 0x10000) { tmp[0] = (char)(0xE0 | (cp >> 12)); tmp[1] = (char)(0x80 | ((cp >> 6) & 63)); tmp[2] = (char)(0x80 | (cp & 63)); l = 3; }
  else { tmp[0] = (char)(0xF0 | (cp >> 18)); tmp[1] = (char)(0x80 | ((cp >> 12) & 63)); tmp[2] = (char)(0x80 | ((cp >> 6) & 63)); tmp[3] = (char)(0x80 | (cp & 63)); l = 4; }
  if (*n + 5 >= *cap) {
    *cap = *cap * 2 + 16;
    *b = (char *)oc_realloc(*b, *cap);
  }
  for (k = 0; k < l; k++) (*b)[(*n)++] = tmp[k];
  (*b)[*n] = 0;
}

/* Octave char arrays hold bytes of UTF-8 text; pass valid UTF-8 through, map stray bytes as Latin-1 */
static char *gui_ov_text_row(OV *v, oc_idx row) {
  size_t n = 0, cap = 64;
  char *b = (char *)oc_malloc(cap);
  oc_idx c;
  b[0] = 0;
  if (!v) return b;
  if (v->cls != OC_CHAR) {
    if (oc_hasdata_cls(v->cls) && oc_numel(v) > 0) {
      char num[64];
      snprintf(num, sizeof num, "%g", v->re[0]);
      free(b);
      return oc_strdup(num);
    }
    return b;
  }
  for (c = 0; c < v->c; c++) {
    unsigned ch = (unsigned)v->re[c * v->r + row];
    if (ch >= 0xC0 && ch < 0xF8 && c + 1 < v->c && ((unsigned)v->re[(c + 1) * v->r + row] & 0xC0) == 0x80) {
      /* already UTF-8: copy the sequence */
      int len = ch >= 0xF0 ? 4 : ch >= 0xE0 ? 3 : 2, k;
      if (n + 6 >= cap) {
        cap = cap * 2 + 16;
        b = (char *)oc_realloc(b, cap);
      }
      for (k = 0; k < len && c < v->c; k++, c++) b[n++] = (char)(unsigned)v->re[c * v->r + row];
      c--;
      b[n] = 0;
    } else
      gui_utf8_put(&b, &n, &cap, ch);
  }
  /* trailing blanks of padded char matrix rows */
  while (n > 0 && v->r > 1 && b[n - 1] == ' ') b[--n] = 0;
  return b;
}

static int gui_nstrings(gui_obj *o) {
  OV *v = gui_get(o, "String");
  if (!v) return 0;
  if (v->cls == OC_CELL) return (int)oc_numel(v);
  if (v->cls == OC_CHAR) {
    if (v->r == 1) {
      /* "a|b|c" lists for popupmenu/listbox */
      int st = gui_style(o), n = 1;
      oc_idx k;
      if (oc_numel(v) == 0) return 0;
      if (o->type == GT_UICONTROL && (st == US_POPUP || st == US_LIST))
        for (k = 0; k < v->c; k++)
          if ((char)v->re[k] == '|') n++;
      return n;
    }
    return (int)v->r;
  }
  if (oc_hasdata_cls(v->cls)) return (int)oc_numel(v);
  return 0;
}

static char *gui_string_at(gui_obj *o, int k) {
  OV *v = gui_get(o, "String");
  if (!v) return oc_strdup("");
  if (v->cls == OC_CELL) return k < oc_numel(v) ? gui_ov_text_row(v->cell[k], 0) : oc_strdup("");
  if (v->cls == OC_CHAR) {
    if (v->r == 1) {
      char *all = gui_ov_text_row(v, 0), *p = all, *q, *res;
      int i;
      if (o->type == GT_UICONTROL && (gui_style(o) == US_POPUP || gui_style(o) == US_LIST)) {
        for (i = 0; i < k && p; i++) {
          p = strchr(p, '|');
          if (p) p++;
        }
        if (!p) {
          free(all);
          return oc_strdup("");
        }
        q = strchr(p, '|');
        if (q) *q = 0;
        res = oc_strdup(p);
        free(all);
        return res;
      }
      return all;
    }
    return k < v->r ? gui_ov_text_row(v, k) : oc_strdup("");
  }
  if (oc_hasdata_cls(v->cls) && k < oc_numel(v)) {
    char num[64];
    snprintf(num, sizeof num, "%g", v->re[k]);
    return oc_strdup(num);
  }
  return oc_strdup("");
}

static char *gui_string_all(gui_obj *o) {
  OV *v = gui_get(o, "String");
  int n, k;
  size_t len = 0;
  char *r;
  if (!v) return oc_strdup("");
  if (v->cls == OC_CHAR && v->r <= 1) {
    char *s = gui_ov_text_row(v, 0), *p;
    /* "\n" escapes are not interpreted by Octave in single-quoted strings; real newlines are */
    for (p = s; *p; p++)
      if (*p == '\r') *p = ' ';
    return s;
  }
  n = gui_nstrings(o);
  r = (char *)oc_malloc(1);
  r[0] = 0;
  for (k = 0; k < n; k++) {
    char *s = gui_string_at(o, k);
    size_t l = strlen(s);
    r = (char *)oc_realloc(r, len + l + 2);
    if (k) r[len++] = '\n';
    memcpy(r + len, s, l + 1);
    len += l;
    free(s);
  }
  return r;
}

static int gui_style(gui_obj *o) {
  static const struct {
    const char *n;
    int s;
  } t[] = {{"pushbutton", US_PUSH}, {"togglebutton", US_TOGGLE}, {"checkbox", US_CHECK}, {"radiobutton", US_RADIO},
           {"edit", US_EDIT},       {"text", US_TEXT},           {"slider", US_SLIDER},  {"popupmenu", US_POPUP},
           {"listbox", US_LIST},    {"frame", US_FRAME},         {NULL, 0}};
  char b[32];
  int k;
  if (o->type != GT_UICONTROL) return -1;
  gui_strp(o, "Style", b, sizeof b);
  for (k = 0; t[k].n; k++)
    if (gui_ieq(t[k].n, b)) return t[k].s;
  return US_PUSH;
}

/* ---- colour parsing ---- */

static int gui_parse_color(OV *v, double *rgb) {
  static const struct {
    const char *n;
    double r, g, b;
  } names[] = {{"r", 1, 0, 0},     {"red", 1, 0, 0},     {"g", 0, 1, 0},       {"green", 0, 1, 0},  {"b", 0, 0, 1},
               {"blue", 0, 0, 1},  {"c", 0, 1, 1},       {"cyan", 0, 1, 1},    {"m", 1, 0, 1},      {"magenta", 1, 0, 1},
               {"y", 1, 1, 0},     {"yellow", 1, 1, 0},  {"k", 0, 0, 0},       {"black", 0, 0, 0},  {"w", 1, 1, 1},
               {"white", 1, 1, 1}, {NULL, 0, 0, 0}};
  if (v->cls == OC_CHAR) {
    char b[32];
    size_t n = (size_t)oc_numel(v), k;
    if (n >= sizeof b) return 0;
    for (k = 0; k < n; k++) b[k] = (char)tolower((int)v->re[k]);
    b[n] = 0;
    for (k = 0; names[k].n; k++)
      if (!strcmp(names[k].n, b)) {
        rgb[0] = names[k].r;
        rgb[1] = names[k].g;
        rgb[2] = names[k].b;
        return 1;
      }
    if (b[0] == '#' && (n == 7 || n == 4)) {
      unsigned x = (unsigned)strtoul(b + 1, NULL, 16);
      if (n == 4) {
        rgb[0] = ((x >> 8) & 15) / 15.0;
        rgb[1] = ((x >> 4) & 15) / 15.0;
        rgb[2] = (x & 15) / 15.0;
      } else {
        rgb[0] = ((x >> 16) & 255) / 255.0;
        rgb[1] = ((x >> 8) & 255) / 255.0;
        rgb[2] = (x & 255) / 255.0;
      }
      return 1;
    }
    return 0;
  }
  if (oc_hasdata_cls(v->cls) && oc_numel(v) == 3) {
    int k;
    double sc = v->cls == OC_UINT8 ? 255.0 : 1.0;
    for (k = 0; k < 3; k++) rgb[k] = v->re[k] / sc;
    return 1;
  }
  return 0;
}

static int gui_ends_with(const char *s, const char *suf) {
  size_t a = strlen(s), b = strlen(suf);
  return a >= b && gui_ieq(s + a - b, suf);
}

static int gui_is_onoff(const char *n) {
  static const char *names[] = {"Visible", "Box", "XGrid", "YGrid", "ZGrid", "XMinorGrid", "YMinorGrid", "Resize",
                                "NumberTitle", "Clipping", "HitTest", "Interruptible", "Selected", "Checked",
                                "Separator", "SelectionHighlight", "BeingDeleted", "XMinorTick", "YMinorTick", "ZMinorGrid", "ZMinorTick",
                                "InvertHardcopy", "IntegerHandle", "DockControls", "AutoUpdate", NULL};
  int k;
  for (k = 0; names[k]; k++)
    if (gui_ieq(names[k], n)) return 1;
  return 0;
}

/* ---- units ---- */

static void gui_parent_px(gui_obj *o, double *w, double *h) {
  gui_obj *p = o->parent;
  double x, y;
  if (!p || p->type == GT_ROOT) {
    int sw = 1920, sh = 1080;
    if (gui_display == 1) gb_screen_size(&sw, &sh);
    *w = sw;
    *h = sh;
    return;
  }
  if (p->type == GT_FIGURE) {
    gui_fig_size(p, w, h);
    return;
  }
  gui_client_rect(p, &x, &y, w, h);
}

static double gui_unit_factor(const char *u, double ref, int *normalized) {
  *normalized = 0;
  if (gui_ieq(u, "normalized")) {
    *normalized = 1;
    return ref;
  }
  if (gui_ieq(u, "points")) return 96.0 / 72.0;
  if (gui_ieq(u, "inches")) return 96.0;
  if (gui_ieq(u, "centimeters")) return 96.0 / 2.54;
  if (gui_ieq(u, "characters")) return 7.0; /* approx. average char width (height uses 14) */
  return 1.0;                               /* pixels */
}

/* position vector in the object's Units -> pixels relative to the parent's client area */
static void gui_pos_to_px(gui_obj *o, const double *p, double *px) {
  char u[32];
  double pw, ph;
  int nrm;
  gui_strp(o, "Units", u, sizeof u);
  gui_parent_px(o, &pw, &ph);
  if (gui_ieq(u, "normalized")) {
    px[0] = p[0] * pw;
    px[1] = p[1] * ph;
    px[2] = p[2] * pw;
    px[3] = p[3] * ph;
  } else if (gui_ieq(u, "characters")) {
    px[0] = p[0] * 7;
    px[1] = p[1] * 14;
    px[2] = p[2] * 7;
    px[3] = p[3] * 14;
  } else {
    double f = gui_unit_factor(u, 1, &nrm);
    int k;
    for (k = 0; k < 4; k++) px[k] = p[k] * f;
  }
}

static void gui_px_to_pos(gui_obj *o, const char *u, const double *px, double *p) {
  double pw, ph;
  int nrm;
  gui_parent_px(o, &pw, &ph);
  if (gui_ieq(u, "normalized")) {
    p[0] = pw > 0 ? px[0] / pw : 0;
    p[1] = ph > 0 ? px[1] / ph : 0;
    p[2] = pw > 0 ? px[2] / pw : 0;
    p[3] = ph > 0 ? px[3] / ph : 0;
  } else if (gui_ieq(u, "characters")) {
    p[0] = px[0] / 7;
    p[1] = px[1] / 14;
    p[2] = px[2] / 7;
    p[3] = px[3] / 14;
  } else {
    double f = gui_unit_factor(u, 1, &nrm);
    int k;
    for (k = 0; k < 4; k++) p[k] = px[k] / f;
  }
}

static void gui_fig_size(gui_obj *fig, double *w, double *h) {
  double p[4] = {0, 0, 560, 420}, px[4];
  gui_vec(fig, "Position", p, 4);
  gui_pos_to_px(fig, p, px);
  *w = px[2] > 1 ? px[2] : 1;
  *h = px[3] > 1 ? px[3] : 1;
  if (fig->type == GT_FIGURE) {
    int k;
    for (k = 0; k < fig->nkids; k++)
      if (fig->kids[k]->alive && fig->kids[k]->type == GT_UIMENU && !gui_is(fig->kids[k], "Visible", "off")) {
        /* the menu bar takes space from the client area */
        break;
      }
  }
}

static int gui_has_menubar(gui_obj *fig) {
  int k;
  if (!fig || fig->type != GT_FIGURE) return 0;
  for (k = 0; k < fig->nkids; k++)
    if (fig->kids[k]->alive && fig->kids[k]->type == GT_UIMENU && !gui_is(fig->kids[k], "Visible", "off")) return 1;
  return 0;
}
#define GUI_MENUBAR_H 24

/* rect of o in logical px relative to the figure's top-left corner */
static void gui_rect(gui_obj *o, double *x, double *y, double *w, double *h) {
  double p[4] = {0, 0, 1, 1}, px[4], cx, cy, cw, ch;
  if (!o->parent || o->type == GT_FIGURE || o->type == GT_ROOT) {
    double fw, fh;
    if (o->type == GT_FIGURE) gui_fig_size(o, &fw, &fh);
    else fw = 1920, fh = 1080;
    *x = 0;
    *y = 0;
    *w = fw;
    *h = fh;
    return;
  }
  gui_vec(o, "Position", p, 4);
  gui_pos_to_px(o, p, px);
  gui_client_rect(o->parent, &cx, &cy, &cw, &ch);
  *x = cx + px[0];
  *w = px[2] > 0 ? px[2] : 0;
  *h = px[3] > 0 ? px[3] : 0;
  *y = cy + ch - px[1] - *h;
}

static void gui_client_rect(gui_obj *o, double *x, double *y, double *w, double *h) {
  if (o->type == GT_FIGURE) {
    double fw, fh;
    gui_fig_size(o, &fw, &fh);
    *x = 0;
    *y = 0;
    *w = fw;
    *h = fh;
    if (gui_has_menubar(o)) {
      *y = GUI_MENUBAR_H;
      *h = fh - GUI_MENUBAR_H;
    }
    return;
  }
  gui_rect(o, x, y, w, h);
  if (o->type == GT_UIPANEL || o->type == GT_UIBUTTONGROUP) {
    double bw = gui_is(o, "BorderType", "none") ? 0 : gui_num(o, "BorderWidth", 1);
    char t[8];
    if (gui_is(o, "BorderType", "etchedin") || gui_is(o, "BorderType", "etchedout")) bw = 2;
    *x += bw;
    *w -= 2 * bw;
    *h -= 2 * bw;
    *y += bw;
    if (gui_strp(o, "Title", t, sizeof t)[0]) {
      double fpx;
      gf_face *f = gui_font(o, &fpx);
      double th = gf_ascent(f, fpx) + gf_descent(f, fpx);
      *y += th - bw;
      *h -= th - bw;
    }
    if (*w < 0) *w = 0;
    if (*h < 0) *h = 0;
  }
}

static gf_face *gui_font(gui_obj *o, double *px_logical) {
  char fn[128];
  double sz = gui_num(o, "FontSize", 10);
  char u[16];
  gui_strp(o, "FontName", fn, sizeof fn);
  gui_strp(o, "FontUnits", u, sizeof u);
  if (gui_ieq(u, "pixels")) *px_logical = sz;
  else *px_logical = sz * 96.0 / 72.0;
  if (*px_logical < 4) *px_logical = 4;
  return gf_get(fn[0] ? fn : "*", gui_is(o, "FontWeight", "bold") || gui_is(o, "FontWeight", "demi"));
}

/* ---- defaults ---- */

static void gui_defs(gui_obj *o, const char *const *spec) {
  int k;
  for (k = 0; spec[k]; k += 2) {
    const char *n = spec[k], *d = spec[k + 1];
    OV *v;
    if (d[0] == 's') v = oc_str(d + 2);
    else if (d[0] == 'e') v = oc_empty();
    else if (d[0] == 'c') v = oc_cell_new(0, 0);
    else { /* v: numbers */
      double num[16];
      int m = 0;
      const char *p = d + 2;
      char *end;
      while (*p && m < 16) {
        num[m] = strtod(p, &end);
        if (end == p) break;
        m++;
        p = end;
      }
      v = gui_vecv(m, num);
    }
    {
      /* define by exact name: a default must never land on a longer property it abbreviates
         (PaperPosition vs PaperPositionMode, ColorOrder vs ColorOrderIndex) */
      int i;
      for (i = 0; i < o->npr; i++)
        if (gui_ieq(o->pr[i].name, n)) break;
      if (i < o->npr) {
        oc_unref(o->pr[i].v);
        o->pr[i].v = v;
      } else {
        if (o->npr == o->cpr) {
          o->cpr = o->cpr ? o->cpr * 2 : 32;
          o->pr = (gui_prop *)oc_realloc(o->pr, sizeof(gui_prop) * (size_t)o->cpr);
        }
        o->pr[o->npr].name = oc_strdup(n);
        o->pr[o->npr].v = v;
        o->npr++;
      }
    }
  }
}

static const char *const gui_def_common[] = {
    "Tag", "s:", "UserData", "e:", "Visible", "s:on", "HandleVisibility", "s:on", "BusyAction", "s:queue",
    "Interruptible", "s:on", "HitTest", "s:on", "DeleteFcn", "e:", "CreateFcn", "e:", "ButtonDownFcn", "e:",
    "UIContextMenu", "e:", "BeingDeleted", "s:off", "Selected", "s:off", "SelectionHighlight", "s:on", "Clipping",
    "s:on", "PickableParts", "s:visible", NULL};

static const char *const gui_def_root[] = {
    "Units", "s:pixels", "ScreenPixelsPerInch", "v:96", "CurrentFigure", "e:", "ShowHiddenHandles", "s:off",
    "CallbackObject", "e:", "FixedWidthFontName", "s:Courier", "Format", "s:short", "FormatSpacing", "s:loose", NULL};

static const char *const gui_def_figure[] = {
    "Name", "s:", "NumberTitle", "s:on", "Color", "v:0.94 0.94 0.94", "Units", "s:pixels", "Position",
    "v:300 200 560 420", "Resize", "s:on", "MenuBar", "s:figure", "ToolBar", "s:auto", "__mouse_mode__", "s:none", "WindowStyle", "s:normal",
    "CloseRequestFcn", "s:closereq", "SizeChangedFcn", "e:", "ResizeFcn", "e:", "KeyPressFcn", "e:", "KeyReleaseFcn",
    "e:", "WindowButtonDownFcn", "e:", "WindowButtonUpFcn", "e:", "WindowButtonMotionFcn", "e:",
    "WindowScrollWheelFcn", "e:", "WindowKeyPressFcn", "e:", "WindowKeyReleaseFcn", "e:", "CurrentAxes", "e:",
    "CurrentObject", "e:", "CurrentPoint", "v:0 0", "CurrentCharacter", "s:", "SelectionType", "s:normal", "Pointer",
    "s:arrow", "IntegerHandle", "s:on", "NextPlot", "s:add", "FileName", "s:", "PaperPosition", "v:0.25 2.5 8 6",
    "PaperPositionMode", "s:auto", "PaperSize", "v:8.5 11", "PaperType", "s:usletter", "PaperOrientation",
    "s:portrait", "PaperUnits", "s:inches", "InvertHardcopy", "s:on", "Renderer", "s:opengl", "RendererMode", "s:auto",
    "DockControls", "s:on", "GraphicsSmoothing", "s:on", "DefaultUicontrolBackgroundColor", "v:0.94 0.94 0.94", NULL};

static const char *const gui_def_panel[] = {
    "Title", "s:", "TitlePosition", "s:lefttop", "BackgroundColor", "v:0.94 0.94 0.94", "ForegroundColor", "v:0 0 0",
    "HighlightColor", "v:1 1 1", "ShadowColor", "v:0.7 0.7 0.7", "BorderType", "s:etchedin", "BorderWidth", "v:1",
    "Units", "s:normalized", "Position", "v:0 0 1 1", "FontName", "s:*", "FontSize", "v:10", "FontWeight", "s:normal",
    "FontAngle", "s:normal", "FontUnits", "s:points", "ResizeFcn", "e:", "SizeChangedFcn", "e:", NULL};

static const char *const gui_def_uicontrol[] = {
    "Style", "s:pushbutton", "String", "s:", "Value", "v:0", "Min", "v:0", "Max", "v:1", "SliderStep", "v:0.01 0.1",
    "Callback", "e:", "Enable", "s:on", "Units", "s:pixels", "Position", "v:20 20 60 20", "BackgroundColor",
    "v:0.94 0.94 0.94", "ForegroundColor", "v:0 0 0", "FontName", "s:*", "FontSize", "v:10", "FontWeight",
    "s:normal", "FontAngle", "s:normal", "FontUnits", "s:points", "HorizontalAlignment", "s:center", "TooltipString",
    "s:", "ListboxTop", "v:1", "KeyPressFcn", "e:", "KeyReleaseFcn", "e:", NULL};

static const char *const gui_def_uimenu[] = {"Label", "s:", "Text", "s:", "Callback", "e:", "MenuSelectedFcn", "e:",
                                             "Accelerator", "s:", "Separator", "s:off", "Checked", "s:off", "Enable",
                                             "s:on", "ForegroundColor", "v:0 0 0", NULL};

static const char *const gui_def_axes[] = {
    "Units", "s:normalized", "Position", "v:0.13 0.11 0.775 0.815", "OuterPosition", "v:0 0 1 1", "Color", "v:1 1 1",
    "Box", "s:off", "XGrid", "s:off", "YGrid", "s:off", "ZGrid", "s:off", "XMinorGrid", "s:off", "YMinorGrid",
    "s:off", "GridColor", "v:0.15 0.15 0.15", "GridAlpha", "v:0.15", "GridLineStyle", "s:-", "MinorGridAlpha",
    "v:0.25", "XColor", "v:0.15 0.15 0.15", "YColor", "v:0.15 0.15 0.15", "ZColor", "v:0.15 0.15 0.15", "FontName",
    "s:*", "FontSize", "v:10", "FontWeight", "s:normal", "FontAngle", "s:normal", "FontUnits", "s:points",
    "LineWidth", "v:0.5", "XLim", "v:0 1", "YLim", "v:0 1", "ZLim", "v:-1 1", "XLimMode", "s:auto", "YLimMode",
    "s:auto", "ZLimMode", "s:auto", "XScale", "s:linear", "YScale", "s:linear", "ZScale", "s:linear", "XDir",
    "s:normal", "YDir", "s:normal", "XTick", "e:", "YTick", "e:", "XTickMode", "s:auto", "YTickMode", "s:auto",
    "XTickLabel", "c:", "YTickLabel", "c:", "XTickLabelMode", "s:auto", "YTickLabelMode", "s:auto", "TickDir", "s:in",
    "TickLength", "v:0.01 0.025", "XAxisLocation", "s:bottom", "YAxisLocation", "s:left", "NextPlot", "s:replace",
    "ColorOrder", "e:", "ColorOrderIndex", "v:1", "LineStyleOrder", "s:-", "CLim", "v:0 1", "CLimMode", "s:auto", "DataAspectRatio",
    "v:1 1 1", "DataAspectRatioMode", "s:auto", "CurrentPoint", "v:0 0 0 0 0 0", "View", "v:0 90",
    "LabelFontSizeMultiplier", "v:1.1", "TitleFontSizeMultiplier", "v:1.1", "TitleFontWeight", "s:bold", "Layer",
    "s:bottom", "PlotBoxAspectRatio", "v:1 1 1", "XMinorTick", "s:off", "YMinorTick", "s:off", "Title", "e:", "XLabel",
    "e:", "YLabel", "e:", "ZLabel", "e:", "ZTick", "e:", "ZTickMode", "s:auto", "ZTickLabel", "c:", "ZTickLabelMode",
    "s:auto", "ZDir", "s:normal", "ZMinorGrid", "s:off", "ZMinorTick", "s:off", "ZAxisLocation", "s:left",
    "Projection", "s:orthographic", "PlotBoxAspectRatioMode", "s:auto", "AmbientLightColor", "v:1 1 1", "BoxStyle",
    "s:back", "SortMethod", "s:depth", "ALim", "v:0 1", "ALimMode", "s:auto", "ClippingStyle", "s:3dbox",
    "CameraPositionMode", "s:auto", "CameraTargetMode", "s:auto", "CameraUpVectorMode", "s:auto", "CameraViewAngleMode",
    "s:auto", "TickLabelInterpreter", "s:tex", "TightInset", "v:0.04 0.045 0 0.024", "XLimitMethod", "s:tickaligned",
    "YLimitMethod", "s:tickaligned", "ZLimitMethod", "s:tickaligned", NULL};

static const char *const gui_def_line[] = {
    "XData", "e:", "YData", "e:", "ZData", "e:", "Color", "v:0 0.447 0.741", "LineStyle", "s:-", "LineWidth", "v:0.5",
    "Marker", "s:none", "MarkerSize", "v:6", "MarkerEdgeColor", "s:auto", "MarkerFaceColor", "s:none", "DisplayName",
    "s:", NULL};

static const char *const gui_def_text[] = {
    "String", "s:", "Position", "v:0 0 0", "Units", "s:data", "Color", "v:0 0 0", "FontName", "s:*", "FontSize", "v:10",
    "FontWeight", "s:normal", "FontAngle", "s:normal", "FontUnits", "s:points", "HorizontalAlignment", "s:left",
    "VerticalAlignment", "s:middle", "Rotation", "v:0", "Interpreter", "s:tex", "BackgroundColor", "s:none",
    "EdgeColor", "s:none", "Margin", "v:3", NULL};

static const char *const gui_def_patch[] = {
    "XData", "e:", "YData", "e:", "ZData", "e:", "Faces", "e:", "Vertices", "e:", "FaceColor", "v:0 0 0", "EdgeColor",
    "v:0 0 0", "FaceAlpha", "v:1", "EdgeAlpha", "v:1", "LineWidth", "v:0.5", "LineStyle", "s:-", "CData", "e:",
    "DisplayName", "s:", "Marker", "s:none", NULL};

static const char *const gui_def_image[] = {"CData", "e:", "XData", "e:", "YData", "e:", "CDataMapping", "s:direct",
                                            "AlphaData", "v:1", "DisplayName", "s:", NULL};

static const char *const gui_def_legend[] = {
    "String", "c:", "Location", "s:northeast", "Orientation", "s:vertical", "Box", "s:on", "Color", "v:1 1 1",
    "EdgeColor", "v:0.15 0.15 0.15", "TextColor", "v:0 0 0", "FontName", "s:*", "FontSize", "v:9", "FontWeight",
    "s:normal", "FontUnits", "s:points", "AutoUpdate", "s:on", "__handles__", "e:", NULL};

static const char *const gui_def_surface[] = {
    "XData", "e:", "YData", "e:", "ZData", "e:", "CData", "e:", "AlphaData", "v:1", "AlphaDataMapping", "s:scaled",
    "AmbientStrength", "v:0.3", "BackFaceLighting", "s:reverselit", "CDataMapping", "s:scaled", "DiffuseStrength",
    "v:0.6", "DisplayName", "s:", "EdgeAlpha", "v:1", "EdgeColor", "v:0 0 0", "EdgeLighting", "s:none", "FaceAlpha",
    "v:1", "FaceColor", "s:flat", "FaceLighting", "s:flat", "LineStyle", "s:-", "LineWidth", "v:0.5", "Marker",
    "s:none", "MarkerEdgeColor", "s:auto", "MarkerFaceColor", "s:none", "MarkerSize", "v:6", "MeshStyle", "s:both",
    "SpecularColorReflectance", "v:1", "SpecularExponent", "v:10", "SpecularStrength", "v:0.9", "VertexNormals", "e:",
    "VertexNormalsMode", "s:auto", "FaceNormals", "e:", "FaceNormalsMode", "s:auto", NULL};

static const char *const gui_def_light[] = {"Color", "v:1 1 1", "Position", "v:1 0 1", "Style", "s:infinite", NULL};

static const char *const gui_def_hggroup[] = {"DisplayName", "s:", NULL};

static const char *const gui_def_uitable[] = {
    "BackgroundColor", "v:1 1 1 0.94 0.94 0.94", "CellEditCallback", "e:", "CellSelectionCallback", "e:",
    "ColumnEditable", "e:", "ColumnFormat", "c:", "ColumnName", "s:numbered", "ColumnWidth", "s:auto", "Data", "e:",
    "Enable", "s:on", "Extent", "v:0 0 0 0", "FontAngle", "s:normal", "FontName", "s:*", "FontSize", "v:10",
    "FontUnits", "s:points", "FontWeight", "s:normal", "ForegroundColor", "v:0 0 0", "KeyPressFcn", "e:",
    "KeyReleaseFcn", "e:", "Position", "v:20 20 300 300", "RearrangeableColumns", "s:off", "RowName", "s:numbered",
    "RowStriping", "s:on", "TooltipString", "s:", "Units", "s:pixels", NULL};
static OV *gui_viridis(int n);

static void gui_defaults(gui_obj *o) {
  if (o->type != GT_ROOT) gui_defs(o, gui_def_common);
  switch (o->type) {
  case GT_ROOT:
    gui_defs(o, gui_def_root);
    break;
  case GT_FIGURE:
    gui_defs(o, gui_def_figure);
    gui_put(o, "Colormap", gui_viridis(256));
    break;
  case GT_UIPANEL:
  case GT_UIBUTTONGROUP:
    gui_defs(o, gui_def_panel);
    if (o->type == GT_UIBUTTONGROUP) {
      gui_put(o, "SelectedObject", oc_empty());
      gui_put(o, "SelectionChangedFcn", oc_empty());
      gui_put(o, "SelectionChangeFcn", oc_empty());
    }
    break;
  case GT_UICONTROL:
    gui_defs(o, gui_def_uicontrol);
    break;
  case GT_UIMENU:
    gui_defs(o, gui_def_uimenu);
    break;
  case GT_AXES: {
    static const double co[21] = {0,     0.447, 0.741, 0.850, 0.325, 0.098, 0.929, 0.694, 0.125, 0.494, 0.184,
                                  0.556, 0.466, 0.674, 0.188, 0.301, 0.745, 0.933, 0.635, 0.078, 0.184};
    OV *m = oc_alloc(OC_DOUBLE, 7, 3);
    int r, c;
    gui_defs(o, gui_def_axes);
    for (r = 0; r < 7; r++)
      for (c = 0; c < 3; c++) m->re[c * 7 + r] = co[r * 3 + c];
    gui_put(o, "ColorOrder", m);
    break;
  }
  case GT_LINE:
    gui_defs(o, gui_def_line);
    break;
  case GT_TEXT:
    gui_defs(o, gui_def_text);
    gui_put(o, "Clipping", oc_str("off"));
    break;
  case GT_PATCH:
    gui_defs(o, gui_def_patch);
    break;
  case GT_IMAGE:
    gui_defs(o, gui_def_image);
    break;
  case GT_LEGEND:
    gui_defs(o, gui_def_legend);
    break;
  case GT_UITABLE:
    gui_defs(o, gui_def_uitable);
    {
      OV *bg = oc_alloc(OC_DOUBLE, 2, 3);
      static const double bgv[6] = {1, 0.94, 1, 0.94, 1, 0.94};
      memcpy(bg->re, bgv, sizeof bgv);
      gui_put(o, "BackgroundColor", bg);
    }
    gui_table_init(o);
    break;
  case GT_SURFACE:
    gui_defs(o, gui_def_surface);
    break;
  case GT_LIGHT:
    gui_defs(o, gui_def_light);
    break;
  case GT_HGGROUP:
    gui_defs(o, gui_def_hggroup);
    break;
  default:
    break;
  }
}

static const char *gui_type_name(int t) {
  static const char *n[] = {"root", "figure", "uipanel", "uibuttongroup", "uicontrol", "uimenu",
                            "axes", "line",   "text",    "patch",         "image",     "legend",
                            "uitable", "surface", "light", "hggroup"};
  return t >= 0 && t < GT_NTYPES ? n[t] : "unknown";
}

/* ---- figure window management ---- */

static void gui_fig_title(gui_obj *fig, char *buf, size_t n) {
  char nm[400];
  gui_strp(fig, "Name", nm, sizeof nm);
  if (gui_on(fig, "NumberTitle")) {
    if (nm[0]) snprintf(buf, n, "Figure %g: %s", fig->h, nm);
    else snprintf(buf, n, "Figure %g", fig->h);
  } else
    snprintf(buf, n, "%s", nm);
  {
    /* Name may hold UTF-8 bytes already; gui_strp copied bytes verbatim */
  }
}

static void gui_fig_sync_window(gui_obj *fig) {
  double p[4], px[4];
  char t[512];
  if (!fig->win) return;
  gui_vec(fig, "Position", p, 4);
  gui_pos_to_px(fig, p, px);
  gb_set_geometry(fig->win, (int)lround(px[0]), (int)lround(px[1]), (int)lround(px[2]),
                  (int)lround(px[3]) + gui_toolbar_h(fig));
  gui_fig_title(fig, t, sizeof t);
  gb_set_title(fig->win, t);
  gb_set_resizable(fig->win, gui_on(fig, "Resize"), 120, 80);
}

static void gui_fig_ensure_window(gui_obj *fig) {
  double p[4] = {300, 200, 560, 420}, px[4];
  char t[512];
  gui_init();
  if (gui_display != 1 || fig->win || gui_is(fig, "Visible", "off")) return;
  gui_vec(fig, "Position", p, 4);
  gui_pos_to_px(fig, p, px);
  gui_fig_title(fig, t, sizeof t);
  fig->win = gb_create(fig, t, (int)lround(px[0]), (int)lround(px[1]), (int)lround(px[2]),
                       (int)lround(px[3]) + gui_toolbar_wanted(fig), gui_on(fig, "Resize"), 120, 80);
  if (getenv("OCTC_GUI_DEBUG"))
    fprintf(stderr, "[octc-gui] native window for figure %g: %s\n", fig->h, fig->win ? "created" : "FAILED");
  if (fig->win) {
    fig->scale = gb_scale(fig->win);
    fig->dirty = 1;
    gui_paint_now(fig);
    gb_show(fig->win, 1);
    fig->shown = 1;
  }
}

static void gui_set_current_figure(gui_obj *f) { gui_put(gui_root(), "CurrentFigure", oc_scalar(f->h)); }

/* ---- user-level set with normalisation and side effects ---- */

static void gui_reparent(gui_obj *o, gui_obj *np) {
  gui_obj *old = o->parent;
  if (np == old || !np) return;
  gui_dirty(o);
  gui_kid_remove(old, o);
  o->parent = np;
  gui_kid_add(np, o);
  gui_dirty(o);
}

/* Screen resolution in octc pixels (logical px) per physical inch, x/y averaged as
   Octave does; 96 without a display or when the screen size is unknown. */
/* ScreenPixelsPerInch as Octave's Qt toolkit reports it (the toolkit of octave/octave-gui and the one
 * that prints without a display): device pixels per physical inch, x/y averaged. With display scaling
 * (125 % on Windows) that is the logical density times the scale; octave-cli's fltk reports the
 * logical one, but print sizes (PaperPosition x resolution) of real Octave sessions follow Qt's. */
static double gui_sppi(void) {
  int w = 1920, h = 1080;
  double mw = 0, mh = 0, s = 1;
  gui_init();
  if (gui_display == 1) {
    gb_screen_size(&w, &h);
    gb_screen_mm(&mw, &mh);
    s = gb_screen_scale();
  }
  if (mw > 0 && mh > 0 && w > 0 && h > 0) return (w * s / mw + h * s / mh) / 2 * 25.4;
  return 96;
}

static double gui_paper_per_inch(gui_obj *fig) {
  if (gui_is(fig, "PaperUnits", "centimeters")) return 2.54;
  if (gui_is(fig, "PaperUnits", "points")) return 72;
  return 1;
}

/* PaperPositionMode "auto": the figure's on-screen size, centred on the paper */
static void gui_paper_auto(gui_obj *fig, double *pp) {
  double x, y, w, h, ps[2], k = gui_paper_per_inch(fig), sppi = gui_sppi();
  int norm = gui_is(fig, "PaperUnits", "normalized");
  gui_rect(fig, &x, &y, &w, &h);
  if (norm || gui_vec(fig, "PaperSize", ps, 2) < 2) {
    ps[0] = 8.5 * k;
    ps[1] = 11 * k;
  }
  pp[2] = w / sppi * k;
  pp[3] = h / sppi * k;
  pp[0] = (ps[0] - pp[2]) / 2;
  pp[1] = (ps[1] - pp[3]) / 2;
  if (norm) {
    pp[0] /= ps[0]; pp[2] /= ps[0];
    pp[1] /= ps[1]; pp[3] /= ps[1];
  }
}

static void gui_set(gui_obj *o, const char *name, OV *v) {
  double rgb[3], old_px[4] = {0, 0, 0, 0};
  OV *nv = NULL;
  const char *canon = name;
  int idx = gui_find(o, name);
  if (idx >= 0) canon = o->pr[idx].name;
  if (gui_ieq(canon, "Type") || gui_ieq(canon, "Children") || gui_ieq(canon, "BeingDeleted") ||
      gui_ieq(canon, "Extent") || gui_ieq(canon, "Number")) {
    if (gui_ieq(canon, "Children")) return; /* reordering is accepted and ignored */
    oc_error("set: \"%s\" is a read-only property", canon);
  }
  if (gui_ieq(canon, "Parent")) {
    gui_obj *np = gui_from_ov(v, "set", 0);
    gui_reparent(o, np);
    return;
  }
  if (o->type == GT_FIGURE && gui_ieq(canon, "PaperPosition")) gui_put(o, "PaperPositionMode", oc_str("manual"));
  /* normalise */
  if (gui_ends_with(canon, "Color") && v->cls != OC_CHAR && oc_hasdata_cls(v->cls) && oc_numel(v) == 3) {
    gui_parse_color(v, rgb);
    nv = gui_rgbv(rgb[0], rgb[1], rgb[2]);
  } else if (gui_ends_with(canon, "Color") && v->cls == OC_CHAR && gui_parse_color(v, rgb)) {
    nv = gui_rgbv(rgb[0], rgb[1], rgb[2]);
  } else if (gui_is_onoff(canon) && v->cls != OC_CHAR && oc_hasdata_cls(v->cls) && oc_numel(v) == 1) {
    nv = oc_str(v->re[0] != 0 ? "on" : "off");
  } else if (v->cls == OC_CHAR && v->r == 1 && (gui_is_onoff(canon) || gui_ieq(canon, "Units") ||
                                                gui_ieq(canon, "Style") || gui_ieq(canon, "Enable"))) {
    char *s = oc_to_cstr(v), *p;
    for (p = s; *p; p++) *p = (char)tolower((unsigned char)*p);
    nv = oc_str(s);
    free(s);
  } else if (gui_ends_with(canon, "TickLabel") && v->cls == OC_CELL && v->r == 1 && v->c > 1) {
    nv = oc_copy(v); /* Octave stores tick labels as a column cellstr */
    nv->r = v->c;
    nv->c = 1;
  } else
    nv = oc_ref(v);

  if (gui_ieq(canon, "Units") && o->type != GT_ROOT && gui_get(o, "Position")) {
    /* changing Units converts Position (and keeps the geometry) */
    double p[4] = {0, 0, 0, 0}, px[4], np[4];
    char nu[32];
    if (gui_vec(o, "Position", p, 4) == 4) {
      gui_pos_to_px(o, p, px);
      gui_strp((gui_obj *)&(gui_obj){0}, "x", nu, 1);
      {
        char *s = oc_to_cstr(nv);
        snprintf(nu, sizeof nu, "%s", s);
        free(s);
      }
      if (o->type != GT_TEXT) {
        gui_px_to_pos(o, nu, px, np);
        gui_put(o, "Position", gui_vecv(4, np));
      }
    }
    gui_put(o, canon, nv);
    gui_dirty(o);
    return;
  }

  if (o->type == GT_FIGURE && o->win && gui_ends_with(canon, "Position")) {
    double p[4];
    gui_vec(o, "Position", p, 4);
    gui_pos_to_px(o, p, old_px);
  }
  gui_put(o, canon, nv);
  gui_dirty(o);

  switch (o->type) {
  case GT_FIGURE:
    if (gui_ieq(canon, "Visible")) {
      if (gui_on(o, "Visible")) {
        gui_fig_ensure_window(o);
        if (o->win) gb_show(o->win, 1);
      } else if (o->win)
        gb_show(o->win, 0);
    } else if (gui_ieq(canon, "Position") || gui_ieq(canon, "Name") || gui_ieq(canon, "NumberTitle") ||
               gui_ieq(canon, "Resize") || gui_ieq(canon, "OuterPosition") || gui_ieq(canon, "InnerPosition")) {
      if (gui_ieq(canon, "OuterPosition") || gui_ieq(canon, "InnerPosition")) gui_put(o, "Position", oc_ref(nv));
      if (o->win && gui_ends_with(canon, "Position")) {
        double p[4], px[4];
        gui_vec(o, "Position", p, 4);
        gui_pos_to_px(o, p, px);
        if (lround(px[2]) != lround(old_px[2]) || lround(px[3]) != lround(old_px[3])) o->size_pending = 1;
      }
      gui_fig_sync_window(o);
    } else if (gui_ieq(canon, "ToolBar") || gui_ieq(canon, "MenuBar")) {
      gui_fig_sync_window(o);
    } else if (gui_ieq(canon, "Pointer") && o->win) {
      gb_set_cursor(o->win, gui_is(o, "Pointer", "watch") ? GB_CURSOR_WAIT
                            : gui_is(o, "Pointer", "hand") ? GB_CURSOR_HAND
                            : gui_is(o, "Pointer", "ibeam") ? GB_CURSOR_IBEAM : GB_CURSOR_ARROW);
    } else if (gui_ieq(canon, "CurrentAxes")) {
      gui_obj *a = gui_is_handle_ov(nv) ? gui_from_handle(nv->re[0]) : NULL;
      if (a && a->type != GT_AXES) oc_error("set: CurrentAxes must be an axes handle");
    }
    break;
  case GT_AXES:
    if (gui_ieq(canon, "XLim")) gui_put(o, "XLimMode", oc_str("manual"));
    else if (gui_ieq(canon, "YLim")) gui_put(o, "YLimMode", oc_str("manual"));
    else if (gui_ieq(canon, "ZLim")) gui_put(o, "ZLimMode", oc_str("manual"));
    else if (gui_ieq(canon, "XTick")) gui_put(o, "XTickMode", oc_str("manual"));
    else if (gui_ieq(canon, "YTick")) gui_put(o, "YTickMode", oc_str("manual"));
    else if (gui_ieq(canon, "ZTick")) gui_put(o, "ZTickMode", oc_str("manual"));
    else if (gui_ieq(canon, "ZTickLabel")) gui_put(o, "ZTickLabelMode", oc_str("manual"));
    else if (gui_ieq(canon, "XTickLabel")) gui_put(o, "XTickLabelMode", oc_str("manual"));
    else if (gui_ieq(canon, "YTickLabel")) gui_put(o, "YTickLabelMode", oc_str("manual"));
    else if (gui_ieq(canon, "CLim")) gui_put(o, "CLimMode", oc_str("manual"));
    else if (gui_ieq(canon, "OuterPosition") && !gui_is(o, "__posset__", "on")) {
      /* derive an inner Position with Octave's default margins */
      double p[4];
      if (gui_vec(o, "OuterPosition", p, 4) == 4) {
        double ip[4];
        ip[0] = p[0] + p[2] * 0.13;
        ip[1] = p[1] + p[3] * 0.11;
        ip[2] = p[2] * 0.775;
        ip[3] = p[3] * 0.815;
        gui_put(o, "Position", gui_vecv(4, ip));
      }
    } else if (gui_ieq(canon, "Position") || gui_ieq(canon, "InnerPosition")) {
      gui_put(o, "__posset__", oc_str("on"));
      if (gui_ieq(canon, "InnerPosition")) gui_put(o, "Position", oc_ref(nv));
    }
    break;
  case GT_TEXT:
    if (gui_ieq(canon, "FontSize")) gui_put(o, "__fontsizeset__", oc_str("on"));
    break;
  case GT_UICONTROL:
    if (gui_ieq(canon, "String") && o->ebuf) {
      gui_obj *f = gui_figure_of(o);
      free(o->ebuf);
      o->ebuf = gui_string_all(o);
      o->ecaret = o->eanchor = (int)strlen(o->ebuf);
      o->edirty = 0;
      (void)f;
    }
    if (gui_ieq(canon, "Value") && o->parent && o->parent->type == GT_UIBUTTONGROUP && gui_is_checked(o)) {
      int k;
      gui_obj *g = o->parent;
      for (k = 0; k < g->nkids; k++) {
        gui_obj *c = g->kids[k];
        if (c != o && c->alive && c->type == GT_UICONTROL && (gui_style(c) == US_RADIO || gui_style(c) == US_TOGGLE))
          gui_put(c, "Value", oc_scalar(gui_num(c, "Min", 0)));
      }
      gui_put(g, "SelectedObject", oc_scalar(o->h));
    }
    break;
  case GT_UIMENU:
    if (gui_ieq(canon, "Label")) gui_put(o, "Text", oc_ref(nv));
    else if (gui_ieq(canon, "Text")) gui_put(o, "Label", oc_ref(nv));
    else if (gui_ieq(canon, "Callback")) gui_put(o, "MenuSelectedFcn", oc_ref(nv));
    else if (gui_ieq(canon, "MenuSelectedFcn")) gui_put(o, "Callback", oc_ref(nv));
    break;
  case GT_UIBUTTONGROUP:
    if (gui_ieq(canon, "SelectedObject") && gui_is_handle_ov(nv)) {
      gui_obj *c = gui_from_handle(nv->re[0]);
      if (c && c->type == GT_UICONTROL) gui_set(c, "Value", gui_get(c, "Max"));
    }
    break;
  case GT_HGGROUP:
    if (gui_get(o, "LevelStep")) gui_contour_changed(o, canon);
    else if (gui_get(o, "__constline__")) gui_constline_sync(o);
    break;
  case GT_UITABLE:
    gui_table_changed(o, canon);
    break;
  case GT_ROOT:
    if (gui_ieq(canon, "CurrentFigure") && gui_is_handle_ov(nv)) {
      gui_obj *f = gui_from_handle(nv->re[0]);
      if (!f || f->type != GT_FIGURE) oc_error("set: CurrentFigure must be a figure handle");
    }
    break;
  default:
    break;
  }
}

static char *gui_arg_name(OV *v, const char *fname) {
  if (!v || v->cls != OC_CHAR) oc_error("%s: property name must be a string", fname);
  return oc_to_cstr(v);
}

static void gui_set_pairs(gui_obj *o, int n, OV **in, const char *fname) {
  int k;
  for (k = 0; k < n;) {
    if (in[k]->cls == OC_STRUCT) {
      int f;
      for (f = 0; f < in[k]->nf; f++) gui_set(o, in[k]->fn[f], in[k]->sv[f * oc_numel(in[k])]);
      k++;
      continue;
    }
    if (k + 1 >= n) oc_error("%s: property/value arguments must occur in pairs", fname);
    {
      char *nm = gui_arg_name(in[k], fname);
      gui_set(o, nm, in[k + 1]);
      free(nm);
    }
    k += 2;
  }
}

/* computed / dynamic properties for get */
static OV *gui_get_value(gui_obj *o, const char *name) {
  if (gui_ieq(name, "Type")) return oc_str(gui_type_name(o->type));
  if (gui_ieq(name, "Parent")) return o->parent ? oc_scalar(o->parent->h) : oc_empty();
  if (gui_ieq(name, "Children")) {
    int k, n = 0, show = gui_on(gui_root(), "ShowHiddenHandles");
    OV *r;
    for (k = 0; k < o->nkids; k++)
      if (o->kids[k]->alive && (show || !gui_is(o->kids[k], "HandleVisibility", "off"))) n++;
    r = oc_alloc(OC_DOUBLE, n, n ? 1 : 0);
    n = 0;
    for (k = o->nkids - 1; k >= 0; k--)
      if (o->kids[k]->alive && (show || !gui_is(o->kids[k], "HandleVisibility", "off"))) r->re[n++] = o->kids[k]->h;
    return r;
  }
  if (o->type == GT_FIGURE && gui_ieq(name, "Number")) return oc_scalar(o->h);
  if (o->type == GT_ROOT && gui_ieq(name, "ScreenPixelsPerInch")) return oc_scalar(gui_sppi());
  if (o->type == GT_FIGURE && gui_ieq(name, "PaperPosition") && !gui_is(o, "PaperPositionMode", "manual")) {
    double pp[4];
    gui_paper_auto(o, pp);
    return gui_vecv(4, pp);
  }
  if (o->type == GT_ROOT && gui_ieq(name, "ScreenSize")) {
    int w = 1920, h = 1080;
    double v[4];
    gui_init();
    if (gui_display == 1) gb_screen_size(&w, &h);
    v[0] = 1;
    v[1] = 1;
    v[2] = w;
    v[3] = h;
    return gui_vecv(4, v);
  }
  if (o->type == GT_ROOT && gui_ieq(name, "MonitorPositions")) {
    int w = 1920, h = 1080;
    double v[4];
    gui_init();
    if (gui_display == 1) gb_screen_size(&w, &h);
    v[0] = 1;
    v[1] = 1;
    v[2] = w;
    v[3] = h;
    return gui_vecv(4, v);
  }
  if (o->type == GT_ROOT && gui_ieq(name, "PointerLocation")) {
    double v[2] = {0, 0};
    return gui_vecv(2, v);
  }
  if (o->type == GT_AXES && (gui_ieq(name, "XLim") || gui_ieq(name, "YLim") || gui_ieq(name, "ZLim"))) {
    double l[2];
    gui_axis_lim(o, gui_ieq(name, "ZLim") ? 2 : gui_ieq(name, "YLim"), l);
    return gui_vecv(2, l);
  }
  if (o->type == GT_UITABLE && gui_ieq(name, "Extent")) {
    double ex[4];
    gui_table_extent(o, ex);
    return gui_vecv(4, ex);
  }
  if (o->type == GT_AXES && (gui_ieq(name, "XTick") || gui_ieq(name, "YTick") || gui_ieq(name, "ZTick"))) {
    int k = gui_ieq(name, "ZTick") ? 2 : gui_ieq(name, "YTick");
    if (!gui_is(o, k == 2 ? "ZTickMode" : k ? "YTickMode" : "XTickMode", "manual")) {
      double l[2], t[64], st;
      int n;
      gui_axis_lim(o, k, l);
      if (gui_is(o, k == 2 ? "ZScale" : k ? "YScale" : "XScale", "log") && l[0] > 0) { /* the decades */
        double e;
        for (n = 0, e = ceil(log10(l[0]) - 1e-9); e <= log10(l[1]) + 1e-9 && n < 64; e++) t[n++] = pow(10, e);
      } else
        gui_nice_ticks(l[0], l[1], 5, t, &n, &st);
      return gui_vecv(n, t);
    }
  }
  if (o->type == GT_AXES && (gui_ieq(name, "CameraPosition") || gui_ieq(name, "CameraTarget") ||
                             gui_ieq(name, "CameraUpVector") || gui_ieq(name, "CameraViewAngle"))) {
    double az, el, r[3], u[3], d[3], lim[3][2], c[3], v[3];
    int k, is3 = gui_axes_is3d(o);
    gui_view_get(o, &az, &el);
    g3_basis(az, el, r, u, d);
    for (k = 0; k < 3; k++) {
      gui_axis_lim(o, k, lim[k]);
      c[k] = (lim[k][0] + lim[k][1]) / 2;
    }
    if (gui_ieq(name, "CameraViewAngle")) return oc_scalar(is3 ? 10.34 : 6.6086);
    if (gui_ieq(name, "CameraTarget")) return gui_vecv(3, c);
    if (gui_ieq(name, "CameraUpVector")) {
      v[0] = is3 ? 0 : 0;
      v[1] = is3 ? 0 : 1;
      v[2] = is3 ? 1 : 0;
      return gui_vecv(3, v);
    }
    for (k = 0; k < 3; k++) v[k] = c[k] + d[k] * 10 * 0.8660254037844386 * (lim[k][1] - lim[k][0]);
    return gui_vecv(3, v);
  }
  if (o->type == GT_AXES && gui_ieq(name, "DataAspectRatio") && !gui_is(o, "DataAspectRatioMode", "manual")) {
    double lim[3][2], rg[3], m = INFINITY, v[3];
    int k;
    for (k = 0; k < 3; k++) {
      gui_axis_lim(o, k, lim[k]);
      rg[k] = lim[k][1] - lim[k][0];
      if (rg[k] > 0 && rg[k] < m) m = rg[k];
    }
    for (k = 0; k < 3; k++) v[k] = gui_axes_is3d(o) && isfinite(m) && rg[k] > 0 ? rg[k] / m : 1;
    return gui_vecv(3, v);
  }  if (o->type == GT_UICONTROL && gui_ieq(name, "Extent")) {
    double fpx, v[4];
    gf_face *f = gui_font(o, &fpx);
    char *s = gui_string_all(o);
    int lines = 1;
    char *p;
    double wmax = 0;
    char *line = s;
    for (p = s;; p++) {
      if (*p == '\n' || !*p) {
        char save = *p;
        double w;
        *p = 0;
        w = gf_text_width(f, fpx, line, -1);
        if (w > wmax) wmax = w;
        *p = save;
        if (!save) break;
        lines++;
        line = p + 1;
      }
    }
    free(s);
    v[0] = 0;
    v[1] = 0;
    v[2] = ceil(wmax) + 4;
    v[3] = ceil((gf_ascent(f, fpx) + gf_descent(f, fpx)) * 1.15 * lines) + 2;
    return gui_vecv(4, v);
  }
  if (o->type == GT_UIPANEL && gui_ieq(name, "InnerPosition")) {
    double x, y, w, h, v[4];
    gui_client_rect(o, &x, &y, &w, &h);
    v[0] = 1;
    v[1] = 1;
    v[2] = w;
    v[3] = h;
    return gui_vecv(4, v);
  }
  {
    OV *v = gui_get(o, name);
    if (v) return oc_ref(v);
  }
  if (gui_ieq(name, "Value") || gui_ieq(name, "String")) return oc_empty();
  oc_error("get: unknown %s property %s", gui_type_name(o->type), name);
  return NULL;
}

static OV *gui_get_all(gui_obj *o) {
  OV *s = oc_struct_new(1, 1);
  int k;
  oc_struct_set(s, 0, "Type", oc_str(gui_type_name(o->type)));
  oc_struct_set(s, 0, "Parent", o->parent ? oc_scalar(o->parent->h) : oc_empty());
  oc_struct_set(s, 0, "Children", gui_get_value(o, "Children"));
  for (k = 0; k < o->npr; k++)
    if (o->pr[k].name[0] != '_') oc_struct_set(s, 0, o->pr[k].name, gui_get_value(o, o->pr[k].name));
  return s;
}

/* ================================================================== callbacks */

static int gui_cb_empty(OV *cb) {
  return !cb || (oc_numel(cb) == 0 && cb->cls != OC_FUNC) || (cb->cls == OC_CHAR && oc_numel(cb) == 0);
}

static void gui_report_error(const char *where) {
  OV *e = oc_lasterror();
  OV *m = oc_struct_get(e, 0, "message");
  char *msg = m ? oc_to_cstr(m) : oc_strdup("unknown error");
  fflush(oc_fid_file(1));
  fprintf(stderr, "error: %s\n", msg);
  if (where && getenv("OCTC_GUI_DEBUG")) fprintf(stderr, "error: called from %s\n", where);
  fflush(stderr);
  free(msg);
  oc_unref(e);
}

static void gui_closereq(gui_obj *fig) { gui_delete(fig); }

/* Run a callback value: function handle, {fh, args...}, or a string naming a function. */
static void gui_invoke(gui_obj *src, OV *cb, OV *evt, const char *prop) {
  OV *args[18];
  int n = 0, k;
  OV *fh = NULL;
  oc_try t;
  if (gui_cb_empty(cb)) return;
  if (gui_cb_hook && cb->cls == OC_CHAR) {
    gui_cb_hook(src, cb, prop);
    return;
  }
  if (gui_ncbo < 64) gui_cbo_stack[gui_ncbo] = src;
  gui_ncbo++;
  gui_put(gui_root(), "CallbackObject", oc_scalar(src->h));
  oc_try_push(&t);
  if (setjmp(t.jb) == 0) {
    if (cb->cls == OC_CHAR) {
      char *name = oc_to_cstr(cb), *p = name;
      int ident = isalpha((unsigned char)*p) != 0;
      while (*p) {
        if (!(isalnum((unsigned char)*p) || *p == '_')) ident = 0;
        p++;
      }
      if (!strcmp(name, "closereq")) {
        gui_obj *f = gui_figure_of(src);
        if (f) gui_closereq(f);
      } else if (ident && oc_lookup_fn(name)) {
        oc_fn fn = oc_lookup_fn(name);
        fn(NULL, 0, NULL, 0, NULL);
      } else {
        static int warned;
        if (!warned) {
          warned = 1;
          fflush(oc_fid_file(1));
          fprintf(stderr,
                  "warning: octc: string callback \"%s\" needs eval, which compiled programs do not have; use a "
                  "function handle\n",
                  name);
        }
      }
      free(name);
    } else {
      if (cb->cls == OC_CELL) {
        if (oc_numel(cb) < 1 || cb->cell[0]->cls != OC_FUNC) oc_error("%s: invalid callback", prop);
        fh = cb->cell[0];
      } else if (cb->cls == OC_FUNC)
        fh = cb;
      else
        oc_error("%s: invalid callback value", prop);
      args[n++] = oc_scalar(src->h);
      args[n++] = evt ? oc_ref(evt) : oc_empty();
      if (cb->cls == OC_CELL)
        for (k = 1; k < oc_numel(cb) && n < 18; k++) args[n++] = oc_ref(cb->cell[k]);
      oc_call(fh, n, args, 0, NULL);
      for (k = 0; k < n; k++) oc_unref(args[k]);
      n = 0;
    }
    oc_try_pop();
  } else {
    oc_try_caught(&t);
    for (k = 0; k < n; k++) oc_unref(args[k]);
    gui_report_error(prop);
  }
  gui_ncbo--;
  gui_put(gui_root(), "CallbackObject", gui_ncbo > 0 && gui_ncbo <= 64 && gui_cbo_stack[gui_ncbo - 1]->alive
                                            ? oc_scalar(gui_cbo_stack[gui_ncbo - 1]->h)
                                            : oc_empty());
}

static void gui_fire(gui_obj *o, const char *prop, OV *evt) {
  OV *cb = gui_get(o, prop);
  if (cb && !gui_cb_empty(cb)) {
    cb = oc_ref(cb); /* the callback may replace the property */
    gui_invoke(o, cb, evt, prop);
    oc_unref(cb);
  }
  oc_unref(evt);
}

static void gui_queue_callback(gui_obj *o, const char *prop, OV *evt) { gui_fire(o, prop, evt); }
static void gui_run_queue(void) {}

/* ================================================================== rendering */

static void gui_paint_now(gui_obj *fig) {
  double w, h, s;
  int pw, ph, top;
  gcv cv;
  if (!fig->win) return;
  s = gb_scale(fig->win);
  if (s < 1) s = 1;
  fig->scale = s;
  gui_fig_size(fig, &w, &h);
  pw = (int)lround(w * s);
  top = (int)lround(gui_toolbar_h(fig) * s);
  ph = (int)lround((h + gui_toolbar_h(fig)) * s);
  if (pw < 1) pw = 1;
  if (ph <= top) ph = top + 1;
  if (pw != fig->fbw || ph != fig->fbh || !fig->fb) {
    free(fig->fb);
    fig->fb = (uint32_t *)oc_malloc(sizeof(uint32_t) * (size_t)pw * (size_t)ph);
    fig->fbw = pw;
    fig->fbh = ph;
  }
  cv.p = fig->fb + (size_t)top * (size_t)pw;
  cv.w = pw;
  cv.h = ph - top;
  cv.cx0 = 0;
  cv.cy0 = 0;
  cv.cx1 = pw;
  cv.cy1 = ph - top;
  cv.s = s;
  gui_render_figure(fig, &cv);
  gui_paint_toolbar(fig);
  free(fig->td_base); /* a zoom rectangle goes over the new frame */
  fig->td_base = NULL;
  if (fig->td_band) gui_tool_band(fig);
  else gb_present(fig->win, fig->fb, pw, ph);
  fig->dirty = 0;
}

/* repaint every visible dirty figure */
static void gui_flush(int unused) {
  int i;
  (void)unused;
  for (i = 0; i < gui_nall; i++) {
    gui_obj *f = gui_all[i];
    if (f->type != GT_FIGURE || !f->alive) continue;
    if (!f->win && gui_on(f, "Visible")) gui_fig_ensure_window(f);
    if (f->win && f->dirty) gui_paint_now(f);
  }
}

/* ================================================================== input */

static gui_obj *gui_hit(gui_obj *parent, double x, double y) {
  int i;
  for (i = parent->nkids - 1; i >= 0; i--) {
    gui_obj *c = parent->kids[i];
    if (!c->alive || gui_is(c, "Visible", "off") || c->type == GT_UIMENU || c->type == GT_LEGEND) continue;
    if (c->type != GT_UICONTROL && c->type != GT_UIPANEL && c->type != GT_UIBUTTONGROUP && c->type != GT_AXES &&
        c->type != GT_UITABLE)
      continue;
    gui_rect(c, &c->lx, &c->ly, &c->lw, &c->lh);
    if (x >= c->lx && x < c->lx + c->lw && y >= c->ly && y < c->ly + c->lh) {
      if (c->type == GT_UIPANEL || c->type == GT_UIBUTTONGROUP) {
        gui_obj *in = gui_hit(c, x, y);
        return in ? in : c;
      }
      return c;
    }
  }
  return NULL;
}

static int gui_focusable(gui_obj *c) {
  int st;
  if (c && c->alive && c->type == GT_UITABLE) return !gui_is(c, "Enable", "off");
  if (!c || !c->alive || c->type != GT_UICONTROL || !gui_enabled(c) || gui_is(c, "Enable", "inactive")) return 0;
  st = gui_style(c);
  return st != US_TEXT && st != US_FRAME;
}

static void gui_edit_commit(gui_obj *fig, gui_obj *o, int fire) {
  if (!o || !o->ebuf) return;
  if (o->edirty) {
    int multi = gui_num(o, "Max", 1) - gui_num(o, "Min", 0) > 1;
    OV *nv;
    if (multi && strchr(o->ebuf, '\n')) {
      /* multi-line edit: String becomes a cellstr column */
      int n = 1, k = 0;
      char *p, *q;
      for (p = o->ebuf; *p; p++)
        if (*p == '\n') n++;
      nv = oc_cell_new(n, 1);
      p = o->ebuf;
      while (k < n) {
        q = strchr(p, '\n');
        oc_unref(nv->cell[k]);
        nv->cell[k++] = q ? oc_strn(p, (size_t)(q - p)) : oc_str(p);
        p = q ? q + 1 : p + strlen(p);
      }
    } else
      nv = oc_str(o->ebuf);
    gui_put(o, "String", nv);
    o->edirty = 0;
    if (fire) gui_fire(o, "Callback", NULL);
  }
  (void)fig;
}

static void gui_set_focus(gui_obj *fig, gui_obj *o) {
  gui_obj *old = fig->focus;
  if (old == o) return;
  fig->focus = o;
  fig->dirty = 1;
  if (old && old->alive && old->type == GT_UITABLE) gui_table_blur(fig, old);
  if (old && old->alive && old->type == GT_UICONTROL && gui_style(old) == US_EDIT) {
    gui_edit_commit(fig, old, 1);
    if (old->alive) {
      free(old->ebuf);
      old->ebuf = NULL;
    }
  }
  if (o && o->alive && o->type == GT_UICONTROL && gui_style(o) == US_EDIT) {
    free(o->ebuf);
    o->ebuf = gui_string_all(o);
    o->eanchor = 0;
    o->ecaret = (int)strlen(o->ebuf);
    o->escroll = 0;
    o->edirty = 0;
    fig->blink0 = gui_time();
  }
  if (fig->win) gb_set_cursor(fig->win, GB_CURSOR_ARROW);
}

static void gui_slider_set_from_px(gui_obj *o, double s, int x, int y) {
  double t0, t1, cr, r, f, mn = gui_num(o, "Min", 0), mx = gui_num(o, "Max", 1);
  int horiz = gui_slider_geom(o, s, &t0, &t1, &cr, &r);
  double p = (horiz ? x : y) * s;
  f = (t1 != t0) ? (p - t0) / (t1 - t0) : 0;
  if (f < 0) f = 0;
  if (f > 1) f = 1;
  gui_put(o, "Value", oc_scalar(mn + f * (mx - mn)));
  gui_dirty(o);
}

static void gui_slider_step(gui_obj *o, int dir, int big) {
  double st[2] = {0.01, 0.1}, mn = gui_num(o, "Min", 0), mx = gui_num(o, "Max", 1), v = gui_num(o, "Value", mn);
  gui_vec(o, "SliderStep", st, 2);
  v += dir * st[big ? 1 : 0] * (mx - mn);
  if (v < mn) v = mn;
  if (v > mx) v = mx;
  gui_put(o, "Value", oc_scalar(v));
  gui_dirty(o);
}

static OV *gui_key_evt(gui_obj *src, const gb_event *e, const char *ename) {
  OV *s = oc_struct_new(1, 1), *mods;
  int n = 0;
  const char *names[4];
  if (e->mods & GB_MOD_SHIFT) names[n++] = "shift";
  if (e->mods & GB_MOD_CTRL) names[n++] = "control";
  if (e->mods & GB_MOD_ALT) names[n++] = "alt";
  if (e->mods & GB_MOD_META) names[n++] = "command";
  mods = oc_cell_new(1, n);
  {
    int k;
    for (k = 0; k < n; k++) {
      oc_unref(mods->cell[k]);
      mods->cell[k] = oc_str(names[k]);
    }
  }
  oc_struct_set(s, 0, "Character", oc_str(e->text));
  oc_struct_set(s, 0, "Modifier", mods);
  oc_struct_set(s, 0, "Key", oc_str(e->key));
  oc_struct_set(s, 0, "Source", oc_scalar(src->h));
  oc_struct_set(s, 0, "EventName", oc_str(ename));
  return s;
}

static void gui_update_current_point(gui_obj *fig, int mx, int my) {
  double w, h, v[2];
  int i;
  gui_fig_size(fig, &w, &h);
  v[0] = mx;
  v[1] = h - my;
  gui_put(fig, "CurrentPoint", gui_vecv(2, v));
  for (i = 0; i < gui_nall; i++) {
    gui_obj *a = gui_all[i];
    if (a->alive && a->type == GT_AXES && gui_figure_of(a) == fig && a->prw > 0) {
      double x, y, cp[6];
      gui_px_to_data(a, mx, my, &x, &y);
      cp[0] = x; cp[1] = x; cp[2] = y; cp[3] = y; cp[4] = 1; cp[5] = -1;
      {
        OV *m = oc_alloc(OC_DOUBLE, 2, 3);
        m->re[0] = x; m->re[1] = x; m->re[2] = y; m->re[3] = y; m->re[4] = 1; m->re[5] = -1;
        gui_put(a, "CurrentPoint", m);
      }
      (void)cp;
    }
  }
}

static void gui_edit_insert(gui_obj *o, const char *txt) {
  int a = o->eanchor < o->ecaret ? o->eanchor : o->ecaret, b = o->eanchor < o->ecaret ? o->ecaret : o->eanchor;
  size_t len = strlen(o->ebuf), tl = strlen(txt);
  char *nb = (char *)oc_malloc(len - (size_t)(b - a) + tl + 1);
  memcpy(nb, o->ebuf, (size_t)a);
  memcpy(nb + a, txt, tl);
  memcpy(nb + a + tl, o->ebuf + b, len - (size_t)b + 1);
  free(o->ebuf);
  o->ebuf = nb;
  o->ecaret = o->eanchor = a + (int)tl;
  o->edirty = 1;
}

static int gui_utf8_prev(const char *s, int i) {
  if (i <= 0) return 0;
  i--;
  while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
  return i;
}
static int gui_utf8_next(const char *s, int i) {
  int n = (int)strlen(s);
  if (i >= n) return n;
  i++;
  while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
  return i;
}

static int gui_edit_hit(gui_obj *o, double s, int mx) {
  double fpx, pad = 5, x0 = o->lx, x1 = o->lx + o->lw, wtot, xs, avail;
  gf_face *f = gui_font(o, &fpx);
  int i = 0, best = 0, n;
  double bestd = 1e30;
  int ha = gui_halign(o, 1);
  (void)s;
  if (!o->ebuf) return 0;
  n = (int)strlen(o->ebuf);
  wtot = gf_text_width(f, fpx, o->ebuf, -1);
  avail = x1 - x0 - 2 * pad;
  if (wtot <= avail) xs = ha == 0 ? x0 + pad : ha == 1 ? (x0 + x1) / 2 - wtot / 2 : x1 - pad - wtot;
  else xs = x0 + pad - o->escroll;
  for (;;) {
    double d = fabs(xs + gf_text_width(f, fpx, o->ebuf, i) - mx);
    if (d < bestd) {
      bestd = d;
      best = i;
    }
    if (i >= n) break;
    i = gui_utf8_next(o->ebuf, i);
  }
  return best;
}

/* ---- menus ---- */

static int gui_menu_items(gui_obj *parent, gui_obj **out, int max) {
  int k, n = 0;
  for (k = 0; k < parent->nkids && n < max; k++)
    if (parent->kids[k]->alive && parent->kids[k]->type == GT_UIMENU && !gui_is(parent->kids[k], "Visible", "off"))
      out[n++] = parent->kids[k];
  return n;
}

static void gui_menu_label(gui_obj *m, char *buf, size_t n) {
  char t[256], *p, *q;
  gui_strp(m, "Text", t, sizeof t);
  if (!t[0]) gui_strp(m, "Label", t, sizeof t);
  /* drop '&' mnemonics */
  for (p = t, q = buf; *p && (size_t)(q - buf) < n - 1; p++) {
    if (*p == '&' && p[1] != '&') continue;
    *q++ = *p;
  }
  *q = 0;
}

static void gui_menubar_geom(gui_obj *fig, gui_obj **items, int n, double *xs) {
  gf_face *f = gf_get("*", 0);
  double x = 4, fpx = 13.0;
  int k;
  char lb[256];
  for (k = 0; k < n; k++) {
    xs[k] = x;
    gui_menu_label(items[k], lb, sizeof lb);
    x += gf_text_width(f, fpx, lb, -1) + 18;
  }
  xs[n] = x;
  (void)fig;
}

static void gui_paint_menubar(gui_obj *fig, gcv *cv) {
  gui_obj *items[64], *sub[64];
  double xs[65], s = cv->s, fw, fh, fpx = 13.0 * s;
  int n, k;
  gf_face *f = gf_get("*", 0);
  char lb[256];
  uint32_t bar = 0xFFF7F7F8u, line = 0xFFDADCE0u, txt = 0xFF1A1A1Au, hot = gr_rgb(gui_accent, 1);
  if (!gui_has_menubar(fig)) return;
  n = gui_menu_items(fig, items, 64);
  gui_fig_size(fig, &fw, &fh);
  gr_fill_rect(cv, 0, 0, fw * s, GUI_MENUBAR_H * s, bar);
  gr_hline(cv, 0, fw * s, GUI_MENUBAR_H * s - 0.5 * s, s, line);
  gui_menubar_geom(fig, items, n, xs);
  for (k = 0; k < n; k++) {
    int open = fig->menu_open == k;
    gui_menu_label(items[k], lb, sizeof lb);
    if (open) gr_round_rect(cv, xs[k] * s, 2 * s, (xs[k + 1] - 4) * s, (GUI_MENUBAR_H - 2) * s, 3 * s, hot, 0, 0);
    gr_text(cv, f, fpx, lb, (xs[k] + 7) * s, GUI_MENUBAR_H * s / 2, 0, 1,
            open ? 0xFFFFFFFFu : (gui_enabled(items[k]) ? txt : 0xFF9A9A9Au), 0);
  }
  if (fig->menu_open >= 0 && fig->menu_open < n) {
    gui_obj *m = items[fig->menu_open];
    int ns = gui_menu_items(m, sub, 64), j;
    double w = 160, ih = 24, x = xs[fig->menu_open], y = GUI_MENUBAR_H, h = 6;
    for (j = 0; j < ns; j++) {
      char acc[16];
      double tw;
      gui_menu_label(sub[j], lb, sizeof lb);
      tw = gf_text_width(f, 13.0, lb, -1) + 60;
      if (gui_strp(sub[j], "Accelerator", acc, sizeof acc)[0]) tw += 50;
      if (tw > w) w = tw;
      h += ih + (gui_on(sub[j], "Separator") && j > 0 ? 7 : 0);
    }
    gr_round_rect(cv, (x + 1) * s, (y + 2) * s, (x + w + 2) * s, (y + h + 3) * s, 6 * s, 0x26000000u, 0, 0);
    gr_round_rect(cv, x * s, y * s, (x + w) * s, (y + h) * s, 5 * s, 0xFFFFFFFFu, line, s);
    y += 3;
    for (j = 0; j < ns; j++) {
      char acc[16];
      int en = gui_enabled(sub[j]);
      if (gui_on(sub[j], "Separator") && j > 0) {
        gr_hline(cv, (x + 8) * s, (x + w - 8) * s, (y + 3) * s, s, line);
        y += 7;
      }
      if (j == fig->menu_hot && en) gr_round_rect(cv, (x + 3) * s, y * s, (x + w - 3) * s, (y + ih) * s, 3 * s, hot, 0, 0);
      gui_menu_label(sub[j], lb, sizeof lb);
      if (gui_on(sub[j], "Checked"))
        gr_text(cv, f, fpx, "\xE2\x9C\x93", (x + 8) * s, (y + ih / 2) * s, 0, 1, j == fig->menu_hot ? 0xFFFFFFFFu : txt, 0);
      gr_text(cv, f, fpx, lb, (x + 26) * s, (y + ih / 2) * s, 0, 1,
              !en ? 0xFF9A9A9Au : j == fig->menu_hot ? 0xFFFFFFFFu : txt, 0);
      if (gui_strp(sub[j], "Accelerator", acc, sizeof acc)[0]) {
        char a2[32];
#ifdef __APPLE__
        snprintf(a2, sizeof a2, "\xE2\x8C\x98%c", toupper((unsigned char)acc[0]));
#else
        snprintf(a2, sizeof a2, "Ctrl+%c", toupper((unsigned char)acc[0]));
#endif
        gr_text(cv, f, fpx * 0.92, a2, (x + w - 10) * s, (y + ih / 2) * s, 2, 1,
                j == fig->menu_hot ? 0xFFFFFFFFu : 0xFF7A7A7Au, 0);
      }
      y += ih;
    }
  }
}

/* returns 1 if the event was consumed by the menu system */
static int gui_menu_mouse(gui_obj *fig, const gb_event *e) {
  gui_obj *items[64], *sub[64];
  double xs[65];
  int n, k;
  if (!gui_has_menubar(fig)) return 0;
  n = gui_menu_items(fig, items, 64);
  gui_menubar_geom(fig, items, n, xs);
  if (fig->menu_open >= 0 && fig->menu_open < n) {
    gui_obj *m = items[fig->menu_open];
    int ns = gui_menu_items(m, sub, 64), j, hit = -1;
    double w = 160, ih = 24, x = xs[fig->menu_open], y = GUI_MENUBAR_H + 3;
    gf_face *f = gf_get("*", 0);
    char lb[256];
    for (j = 0; j < ns; j++) {
      char acc[16];
      double tw;
      gui_menu_label(sub[j], lb, sizeof lb);
      tw = gf_text_width(f, 13.0, lb, -1) + 60;
      if (gui_strp(sub[j], "Accelerator", acc, sizeof acc)[0]) tw += 50;
      if (tw > w) w = tw;
    }
    for (j = 0; j < ns; j++) {
      if (gui_on(sub[j], "Separator") && j > 0) y += 7;
      if (e->x >= x && e->x < x + w && e->y >= y && e->y < y + ih) hit = j;
      y += ih;
    }
    if (e->type == GB_EV_MOUSE_MOVE) {
      if (hit != fig->menu_hot) {
        fig->menu_hot = hit;
        fig->dirty = 1;
      }
      if (e->y < GUI_MENUBAR_H) {
        for (k = 0; k < n; k++)
          if (e->x >= xs[k] && e->x < xs[k + 1] && k != fig->menu_open) {
            fig->menu_open = k;
            fig->menu_hot = -1;
            fig->dirty = 1;
            gui_fire(items[k], "MenuSelectedFcn", NULL);
          }
      }
      return 1;
    }
    if (e->type == GB_EV_MOUSE_UP) return 1;
    if (e->type == GB_EV_MOUSE_DOWN) {
      fig->menu_open = -1;
      fig->dirty = 1;
      if (hit >= 0 && gui_enabled(sub[hit])) {
        gui_fire(sub[hit], "MenuSelectedFcn", NULL);
        return 1;
      }
      if (e->y < GUI_MENUBAR_H) return 1;
      return 1;
    }
    return 0;
  }
  if (e->type == GB_EV_MOUSE_DOWN && e->y < GUI_MENUBAR_H) {
    for (k = 0; k < n; k++)
      if (e->x >= xs[k] && e->x < xs[k + 1] && gui_enabled(items[k])) {
        gui_obj *tmp[1];
        if (gui_menu_items(items[k], tmp, 1) == 0) {
          gui_fire(items[k], "MenuSelectedFcn", NULL); /* a top-level item without children acts directly */
        } else {
          fig->menu_open = k;
          fig->menu_hot = -1;
          fig->dirty = 1;
          gui_fire(items[k], "MenuSelectedFcn", NULL);
        }
        return 1;
      }
    return 1;
  }
  return e->y < GUI_MENUBAR_H && (e->type == GB_EV_MOUSE_UP || e->type == GB_EV_MOUSE_MOVE) ? 0 : 0;
}

static int gui_menu_accel(gui_obj *fig, const gb_event *e) {
  int i;
  if (!(e->mods & (GB_MOD_CTRL | GB_MOD_META)) || !e->key[0] || e->key[1]) return 0;
  for (i = 0; i < gui_nall; i++) {
    gui_obj *m = gui_all[i];
    char acc[8];
    if (!m->alive || m->type != GT_UIMENU || gui_figure_of(m) != fig || !gui_enabled(m)) continue;
    if (gui_strp(m, "Accelerator", acc, sizeof acc)[0] && tolower((unsigned char)acc[0]) == e->key[0]) {
      gui_fire(m, "MenuSelectedFcn", NULL);
      return 1;
    }
  }
  return 0;
}

/* ---- the event handler called by the backend ---- */

static void gui_fig_close_request(gui_obj *fig) {
  OV *cb = gui_get(fig, "CloseRequestFcn");
  if (fig->closing) return;
  fig->closing = 1;
  if (gui_cb_empty(cb)) gui_delete(fig);
  else {
    gui_fire(fig, "CloseRequestFcn", NULL);
  }
  if (fig->alive) fig->closing = 0;
}

static void gui_fire_resize(gui_obj *fig) {
  int k;
  fig->size_pending = 0;
  gui_fire(fig, "SizeChangedFcn", NULL);
  if (fig->alive) gui_fire(fig, "ResizeFcn", NULL);
  /* panels with SizeChangedFcn */
  for (k = 0; k < gui_nall && fig->alive; k++) {
    gui_obj *p = gui_all[k];
    if (p->alive && (p->type == GT_UIPANEL || p->type == GT_UIBUTTONGROUP) && gui_figure_of(p) == fig &&
        gui_is(p, "Units", "normalized")) {
      gui_fire(p, "SizeChangedFcn", NULL);
      if (p->alive) gui_fire(p, "ResizeFcn", NULL);
    }
  }
}

static void gui_activate(gui_obj *fig, gui_obj *o) {
  /* keyboard/mouse activation of a control */
  int st = gui_style(o);
  if (st == US_CHECK || st == US_TOGGLE) {
    double mn = gui_num(o, "Min", 0), mx = gui_num(o, "Max", 1);
    gui_set(o, "Value", gui_is_checked(o) ? (OV *)oc_scalar(mn) : (OV *)oc_scalar(mx));
    { OV *v = gui_get(o, "Value"); (void)v; }
  } else if (st == US_RADIO) {
    double mx = gui_num(o, "Max", 1);
    OV *nv = oc_scalar(mx);
    gui_set(o, "Value", nv);
    oc_unref(nv);
  }
  gui_dirty(o);
  if (o->parent && o->parent->type == GT_UIBUTTONGROUP && (st == US_RADIO || st == US_TOGGLE)) {
    gui_obj *g = o->parent;
    OV *ev = oc_struct_new(1, 1);
    oc_struct_set(ev, 0, "NewValue", oc_scalar(o->h));
    oc_struct_set(ev, 0, "Source", oc_scalar(g->h));
    oc_struct_set(ev, 0, "EventName", oc_str("SelectionChanged"));
    gui_fire(o, "Callback", NULL);
    if (g->alive) {
      gui_fire(g, "SelectionChangedFcn", oc_ref(ev));
      if (g->alive) gui_fire(g, "SelectionChangeFcn", oc_ref(ev));
    }
    oc_unref(ev);
    return;
  }
  gui_fire(o, "Callback", NULL);
  (void)fig;
}

static void gui_list_click(gui_obj *o, const gb_event *e) {
  double fpx, lh;
  gf_face *f = gui_font(o, &fpx);
  int n = gui_nstrings(o), row, multi = gui_num(o, "Max", 1) - gui_num(o, "Min", 0) > 1;
  lh = (gf_ascent(f, fpx) + gf_descent(f, fpx)) * 1.35;
  row = o->ltop + (int)((e->y - o->ly - 1) / lh);
  if (row < 0 || row >= n) return;
  if (multi && (e->mods & GB_MOD_CTRL)) {
    OV *v = gui_get(o, "Value");
    int k, found = -1, m = v && oc_hasdata_cls(v->cls) ? (int)oc_numel(v) : 0;
    OV *nv;
    for (k = 0; k < m; k++)
      if ((int)v->re[k] == row + 1) found = k;
    nv = oc_alloc(OC_DOUBLE, 1, found >= 0 ? m - 1 : m + 1);
    {
      int j = 0;
      for (k = 0; k < m; k++)
        if (k != found) nv->re[j++] = v->re[k];
      if (found < 0) nv->re[j] = row + 1;
    }
    gui_put(o, "Value", nv);
  } else if (multi && (e->mods & GB_MOD_SHIFT)) {
    int a = o->lanchor < row ? o->lanchor : row, b = o->lanchor < row ? row : o->lanchor, k;
    OV *nv = oc_alloc(OC_DOUBLE, 1, b - a + 1);
    for (k = a; k <= b; k++) nv->re[k - a] = k + 1;
    gui_put(o, "Value", nv);
  } else {
    gui_put(o, "Value", oc_scalar(row + 1));
    o->lanchor = row;
  }
  gui_dirty(o);
}

static void gui_on_event(void *user, const gb_event *e0) {
  gui_obj *fig = (gui_obj *)user;
  gb_event ev = *e0, *e = &ev;
  if (!fig || !fig->alive) return;
  /* the core works in figure coordinates; the toolbar is above them */
  if (e->type == GB_EV_RESIZE) e->h -= gui_toolbar_h(fig);
  else if (e->type == GB_EV_MOUSE_DOWN || e->type == GB_EV_MOUSE_UP || e->type == GB_EV_MOUSE_MOVE || e->type == GB_EV_WHEEL)
    e->y -= gui_toolbar_h(fig);
  if (gui_tool_event(fig, e)) return;
  switch (e->type) {
  case GB_EV_EXPOSE:
    if (fig->fb && !fig->dirty) gb_present(fig->win, fig->fb, fig->fbw, fig->fbh);
    else gui_paint_now(fig);
    break;
  case GB_EV_RESIZE: {
    double p[4] = {0, 0, 0, 0}, px[4], np[4];
    char u[32];
    gui_vec(fig, "Position", p, 4);
    gui_pos_to_px(fig, p, px);
    if ((int)lround(px[2]) == e->w && (int)lround(px[3]) == e->h) {
      if (fig->win) fig->scale = gb_scale(fig->win);
      fig->dirty = 1;
      gui_paint_now(fig);
      break;
    }
    px[2] = e->w;
    px[3] = e->h;
    gui_strp(fig, "Units", u, sizeof u);
    gui_px_to_pos(fig, u, px, np);
    gui_put(fig, "Position", gui_vecv(4, np));
    fig->popup = NULL;
    fig->menu_open = -1;
    fig->dirty = 1;
    gui_fire_resize(fig);
    if (fig->alive) gui_paint_now(fig);
    break;
  }
  case GB_EV_MOVE: {
    double p[4] = {0, 0, 0, 0}, px[4], np[4];
    char u[32];
    gui_vec(fig, "Position", p, 4);
    gui_pos_to_px(fig, p, px);
    px[0] = e->x;
    px[1] = e->y;
    gui_strp(fig, "Units", u, sizeof u);
    gui_px_to_pos(fig, u, px, np);
    gui_put(fig, "Position", gui_vecv(4, np));
    break;
  }
  case GB_EV_CLOSE:
    gui_fig_close_request(fig);
    break;
  case GB_EV_FOCUS_OUT:
    if (fig->press) {
      fig->press = NULL;
      fig->capture = NULL;
      fig->dirty = 1;
    }
    break;
  case GB_EV_FOCUS_IN:
    break;
  case GB_EV_LEAVE:
    if (fig->hover) {
      fig->hover = NULL;
      fig->tip = NULL;
      fig->dirty = 1;
    }
    break;
  case GB_EV_WHEEL: {
    gui_obj *o = gui_hit(fig, e->x, e->y);
    if (fig->popup) {
      fig->popup_top -= (int)e->wheel * 2;
      fig->dirty = 1;
      break;
    }
    if (o && o->type == GT_UITABLE && gui_table_event(fig, o, e)) {
      /* scrolled the table */
    } else if (o && o->type == GT_UICONTROL && gui_style(o) == US_LIST) {
      o->ltop -= (int)lround(e->wheel * 3);
      if (o->ltop < 0) o->ltop = 0;
      gui_dirty(o);
    } else if (o && o->type == GT_UICONTROL && gui_style(o) == US_SLIDER && fig->focus == o) {
      gui_slider_step(o, e->wheel > 0 ? 1 : -1, 0);
      gui_fire(o, "Callback", NULL);
    } else {
      OV *ev = oc_struct_new(1, 1);
      oc_struct_set(ev, 0, "VerticalScrollCount", oc_scalar(-e->wheel));
      oc_struct_set(ev, 0, "VerticalScrollAmount", oc_scalar(3));
      oc_struct_set(ev, 0, "EventName", oc_str("WindowScrollWheel"));
      oc_struct_set(ev, 0, "Source", oc_scalar(fig->h));
      gui_fire(fig, "WindowScrollWheelFcn", ev);
    }
    break;
  }
  case GB_EV_MOUSE_MOVE: {
    gui_obj *o;
    fig->mx = e->x;
    fig->my = e->y;
    if (gui_menu_mouse(fig, e)) break;
    if (fig->popup) {
      double x, y, w, h, lh;
      int vis, hot = -1;
      gui_popup_geom(fig, fig->popup, &x, &y, &w, &h, &lh, &vis);
      if (e->x >= x && e->x < x + w && e->y >= y + 2 && e->y < y + h - 2) hot = fig->popup_top + (int)((e->y - y - 2) / lh);
      if (hot >= gui_nstrings(fig->popup)) hot = -1;
      if (hot != fig->popup_hot) {
        fig->popup_hot = hot;
        fig->dirty = 1;
      }
      break;
    }
    if (!fig->capture && fig->focus && fig->focus->alive && fig->focus->type == GT_UITABLE && fig->focus->t_pop_r >= 0)
      gui_table_event(fig, fig->focus, e);
    if (fig->capture) {
      o = fig->capture;
      if (o->type == GT_UITABLE) {
        gui_table_event(fig, o, e);
      } else if (o->type == GT_UICONTROL && gui_style(o) == US_SLIDER) {
        gui_slider_set_from_px(o, 1.0, e->x, e->y);
      } else if (o->type == GT_UICONTROL && gui_style(o) == US_EDIT && o->ebuf) {
        o->ecaret = gui_edit_hit(o, 1.0, e->x);
        gui_dirty(o);
      } else {
        int inside = e->x >= o->lx && e->x < o->lx + o->lw && e->y >= o->ly && e->y < o->ly + o->lh;
        gui_obj *nh = inside ? o : NULL;
        if (nh != fig->hover) {
          fig->hover = nh;
          fig->dirty = 1;
        }
      }
    } else {
      o = gui_hit(fig, e->x, e->y);
      if (o && o->type != GT_UICONTROL) o = NULL;
      if (o != fig->hover) {
        fig->hover = o;
        fig->dirty = 1;
        if (fig->win)
          gb_set_cursor(fig->win, o && gui_style(o) == US_EDIT && gui_enabled(o) ? GB_CURSOR_IBEAM : GB_CURSOR_ARROW);
      }
      if (o != fig->tip || (fig->tip && gui_time() - fig->tip_at < 0.7)) {
        if (o != fig->tip) fig->dirty = 1;
        fig->tip = o;
        fig->tip_at = gui_time();
      }
    }
    gui_update_current_point(fig, e->x, e->y);
    if (!gui_cb_empty(gui_get(fig, "WindowButtonMotionFcn"))) gui_fire(fig, "WindowButtonMotionFcn", NULL);
    break;
  }
  case GB_EV_MOUSE_DOWN: {
    gui_obj *o;
    fig->mx = e->x;
    fig->my = e->y;
    fig->tip = NULL;
    if (gui_menu_mouse(fig, e)) break;
    if (fig->popup) {
      gui_obj *p = fig->popup;
      int hot = fig->popup_hot;
      fig->popup = NULL;
      fig->dirty = 1;
      if (hot >= 0 && p->alive) {
        gui_put(p, "Value", oc_scalar(hot + 1));
        gui_fire(p, "Callback", NULL);
      }
      break;
    }
    if (fig->focus && fig->focus->alive && fig->focus->type == GT_UITABLE && fig->focus->t_pop_r >= 0 &&
        gui_table_event(fig, fig->focus, e))
      break;
    o = gui_hit(fig, e->x, e->y);
    gui_update_current_point(fig, e->x, e->y);
    gui_put(fig, "SelectionType", oc_str(e->button == 3 || (e->mods & GB_MOD_CTRL) ? "alt"
                                         : e->mods & GB_MOD_SHIFT                  ? "extend"
                                         : e->clicks >= 2                          ? "open"
                                                                                   : "normal"));
    gui_put(fig, "CurrentObject", o ? oc_scalar(o->h) : oc_empty());
    if (o && o->type == GT_AXES) gui_put(fig, "CurrentAxes", oc_scalar(o->h));
    if (o && o->type == GT_UITABLE) {
      if (!gui_is(o, "Enable", "off")) {
        if (fig->focus != o) gui_set_focus(fig, o);
        if (o->alive && fig->alive) {
          fig->capture = o;
          fig->focus_visible = 0;
          if (!gui_table_event(fig, o, e)) fig->capture = NULL;
        }
      }
      if (fig->alive) gui_fire(fig, "WindowButtonDownFcn", NULL);
      if (fig->alive && o->alive) gui_fire(o, "ButtonDownFcn", NULL);
      break;
    }
    if (!o || o->type != GT_UICONTROL) {
      gui_set_focus(fig, NULL);
      if (!fig->alive) break;
      gui_fire(fig, "WindowButtonDownFcn", NULL);
      if (o && o->alive) {
        OV *ev = oc_struct_new(1, 1);
        double ip[3] = {0, 0, 0};
        if (o->type == GT_AXES) gui_px_to_data(o, e->x, e->y, &ip[0], &ip[1]);
        oc_struct_set(ev, 0, "Button", oc_scalar(e->button));
        oc_struct_set(ev, 0, "IntersectionPoint", gui_vecv(3, ip));
        oc_struct_set(ev, 0, "Source", oc_scalar(o->h));
        oc_struct_set(ev, 0, "EventName", oc_str("Hit"));
        if (o->type == GT_AXES) { /* hit test lines and other children first */
          int i;
          gui_obj *hitc = NULL;
          for (i = o->nkids - 1; i >= 0 && !hitc; i--) {
            gui_obj *c = o->kids[i];
            OV *X, *Y;
            oc_idx k;
            if (!c->alive || c->type != GT_LINE || gui_cb_empty(gui_get(c, "ButtonDownFcn"))) continue;
            X = gui_get(c, "XData");
            Y = gui_get(c, "YData");
            if (!X || !Y || !oc_hasdata_cls(X->cls) || !oc_hasdata_cls(Y->cls)) continue;
            for (k = 0; k + 1 < oc_numel(X) && k + 1 < oc_numel(Y); k++) {
              double ax, ay, bx, by, dx, dy, t, d;
              gui_data_to_px(o, X->re[k], Y->re[k], &ax, &ay);
              gui_data_to_px(o, X->re[k + 1], Y->re[k + 1], &bx, &by);
              dx = bx - ax;
              dy = by - ay;
              t = (dx * dx + dy * dy) > 0 ? ((e->x - ax) * dx + (e->y - ay) * dy) / (dx * dx + dy * dy) : 0;
              t = t < 0 ? 0 : t > 1 ? 1 : t;
              d = hypot(ax + t * dx - e->x, ay + t * dy - e->y);
              if (d < 5) {
                hitc = c;
                break;
              }
            }
          }
          if (hitc) {
            gui_put(fig, "CurrentObject", oc_scalar(hitc->h));
            gui_fire(hitc, "ButtonDownFcn", ev);
            break;
          }
        }
        gui_fire(o, "ButtonDownFcn", ev);
      }
      break;
    }
    /* uicontrol */
    if (!gui_enabled(o) || gui_is(o, "Enable", "inactive")) {
      gui_fire(o, "ButtonDownFcn", NULL);
      break;
    }
    if (e->button == 3) {
      gui_fire(o, "ButtonDownFcn", NULL);
      break;
    }
    if (gui_focusable(o)) gui_set_focus(fig, o);
    if (!o->alive || !fig->alive) break;
    fig->focus_visible = 0;
    fig->press = o;
    fig->capture = o;
    fig->hover = o;
    fig->dirty = 1;
    switch (gui_style(o)) {
    case US_SLIDER: {
      double t0, t1, cr, r, pos, fr = gui_slider_frac(o);
      int horiz = gui_slider_geom(o, 1.0, &t0, &t1, &cr, &r);
      double p = horiz ? e->x : e->y;
      pos = t0 + (t1 - t0) * fr;
      if (fabs(p - pos) <= r + 2) {
        fig->press_part = 1; /* dragging the thumb */
      } else {
        /* click on the track: move one page towards the pointer (like Qt) */
        int dir = ((p > pos) == (t1 > t0)) ? 1 : -1;
        fig->press_part = 2;
        gui_slider_step(o, dir, 1);
      }
      break;
    }
    case US_EDIT:
      if (o->ebuf) {
        if (e->clicks >= 2) {
          o->eanchor = 0;
          o->ecaret = (int)strlen(o->ebuf);
        } else {
          o->ecaret = gui_edit_hit(o, 1.0, e->x);
          if (!(e->mods & GB_MOD_SHIFT)) o->eanchor = o->ecaret;
        }
        fig->blink0 = gui_time();
      }
      break;
    case US_POPUP:
      fig->popup = o;
      fig->popup_hot = (int)gui_num(o, "Value", 1) - 1;
      fig->popup_top = 0;
      {
        double x, y, w, h, lh;
        int vis;
        gui_popup_geom(fig, o, &x, &y, &w, &h, &lh, &vis);
        if (fig->popup_hot >= vis) fig->popup_top = fig->popup_hot - vis + 1;
      }
      fig->press = NULL;
      fig->capture = NULL;
      break;
    case US_LIST:
      gui_list_click(o, e);
      gui_put(fig, "SelectionType", oc_str(e->clicks >= 2 ? "open" : "normal"));
      gui_fire(o, "Callback", NULL);
      break;
    default:
      break;
    }
    break;
  }
  case GB_EV_MOUSE_UP: {
    gui_obj *o = fig->capture;
    fig->mx = e->x;
    fig->my = e->y;
    if (gui_menu_mouse(fig, e)) break;
    fig->capture = NULL;
    fig->press = NULL;
    fig->dirty = 1;
    gui_update_current_point(fig, e->x, e->y);
    if (o && o->alive && o->type == GT_UITABLE) gui_table_event(fig, o, e);
    if (o && o->alive && o->type == GT_UICONTROL) {
      int inside = e->x >= o->lx && e->x < o->lx + o->lw && e->y >= o->ly && e->y < o->ly + o->lh;
      int st = gui_style(o);
      if (st == US_SLIDER) {
        if (fig->press_part == 1) gui_slider_set_from_px(o, 1.0, e->x, e->y);
        gui_fire(o, "Callback", NULL);
      } else if (inside && (st == US_PUSH || st == US_TOGGLE || st == US_CHECK || st == US_RADIO)) {
        gui_activate(fig, o);
      }
    }
    if (fig->alive) gui_fire(fig, "WindowButtonUpFcn", NULL);
    break;
  }
  case GB_EV_KEY_DOWN: {
    gui_obj *o = fig->focus;
    int consumed = 0, ctrl = (e->mods & (GB_MOD_CTRL | GB_MOD_META)) != 0;
    if (fig->menu_open >= 0 && !strcmp(e->key, "escape")) {
      fig->menu_open = -1;
      fig->dirty = 1;
      break;
    }
    if (fig->popup) {
      gui_obj *p = fig->popup;
      int n = gui_nstrings(p);
      if (!strcmp(e->key, "escape")) fig->popup = NULL;
      else if (!strcmp(e->key, "downarrow") && fig->popup_hot < n - 1) fig->popup_hot++;
      else if (!strcmp(e->key, "uparrow") && fig->popup_hot > 0) fig->popup_hot--;
      else if (!strcmp(e->key, "return") || !strcmp(e->key, "space")) {
        fig->popup = NULL;
        if (fig->popup_hot >= 0) {
          gui_put(p, "Value", oc_scalar(fig->popup_hot + 1));
          gui_fire(p, "Callback", NULL);
        }
      }
      if (fig->alive) fig->dirty = 1;
      break;
    }
    if (gui_menu_accel(fig, e)) break;
    gui_put(fig, "CurrentCharacter", oc_str(e->text));
    if (o && o->alive && o->type == GT_UITABLE) {
      if (!gui_cb_empty(gui_get(o, "KeyPressFcn"))) gui_fire(o, "KeyPressFcn", gui_key_evt(o, e, "KeyPress"));
      if (o->alive && fig->alive && gui_table_event(fig, o, e)) break;
      if (!fig->alive) break;
    }
    if (o && o->alive && o->type == GT_UICONTROL && !gui_cb_empty(gui_get(o, "KeyPressFcn"))) {
      gui_fire(o, "KeyPressFcn", gui_key_evt(o, e, "KeyPress"));
      break;
    }
    if (o && o->alive && o->type == GT_UICONTROL && gui_style(o) == US_EDIT && o->ebuf) {
      int multi = gui_num(o, "Max", 1) - gui_num(o, "Min", 0) > 1, shift = (e->mods & GB_MOD_SHIFT) != 0;
      int n = (int)strlen(o->ebuf);
      consumed = 1;
      fig->blink0 = gui_time();
      if (!strcmp(e->key, "return") && !multi) {
        gui_edit_commit(fig, o, 1);
        if (o->alive) {
          o->eanchor = 0;
          o->ecaret = o->ebuf ? (int)strlen(o->ebuf) : 0;
        }
      } else if (!strcmp(e->key, "escape")) {
        free(o->ebuf);
        o->ebuf = gui_string_all(o);
        o->ecaret = o->eanchor = (int)strlen(o->ebuf);
        o->edirty = 0;
      } else if (!strcmp(e->key, "leftarrow")) {
        o->ecaret = gui_utf8_prev(o->ebuf, o->ecaret);
        if (!shift) o->eanchor = o->ecaret;
      } else if (!strcmp(e->key, "rightarrow")) {
        o->ecaret = gui_utf8_next(o->ebuf, o->ecaret);
        if (!shift) o->eanchor = o->ecaret;
      } else if (!strcmp(e->key, "home")) {
        o->ecaret = 0;
        if (!shift) o->eanchor = 0;
      } else if (!strcmp(e->key, "end")) {
        o->ecaret = n;
        if (!shift) o->eanchor = n;
      } else if (!strcmp(e->key, "backspace")) {
        if (o->eanchor == o->ecaret) o->eanchor = gui_utf8_prev(o->ebuf, o->ecaret);
        gui_edit_insert(o, "");
      } else if (!strcmp(e->key, "delete")) {
        if (o->eanchor == o->ecaret) o->eanchor = gui_utf8_next(o->ebuf, o->ecaret);
        gui_edit_insert(o, "");
      } else if (ctrl && !strcmp(e->key, "a")) {
        o->eanchor = 0;
        o->ecaret = n;
      } else if (!strcmp(e->key, "tab")) {
        consumed = 0;
      } else if (!strcmp(e->key, "return") && multi) {
        gui_edit_insert(o, "\n");
      } else if (!ctrl && e->text[0] && (unsigned char)e->text[0] >= 32 && e->text[0] != 127) {
        gui_edit_insert(o, e->text);
      } else if (ctrl) {
        consumed = 0; /* let figure shortcuts work while editing */
      }
      gui_dirty(o);
      if (consumed) break;
    }
    if (!strcmp(e->key, "tab") && !ctrl) {
      /* focus traversal in creation order */
      gui_obj *list[512];
      int n = 0, i, cur = -1;
      for (i = 0; i < gui_nall && n < 512; i++)
        if (gui_focusable(gui_all[i]) && gui_figure_of(gui_all[i]) == fig && !gui_is(gui_all[i], "Visible", "off"))
          list[n++] = gui_all[i];
      /* gui_all is unordered after deletions; order by handle id (creation order) */
      for (i = 1; i < n; i++) {
        gui_obj *t = list[i];
        int j = i - 1;
        while (j >= 0 && list[j]->h < t->h) {
          list[j + 1] = list[j];
          j--;
        }
        list[j + 1] = t;
      }
      for (i = 0; i < n; i++)
        if (list[i] == fig->focus) cur = i;
      if (n) {
        int nx = (e->mods & GB_MOD_SHIFT) ? (cur <= 0 ? n - 1 : cur - 1) : (cur + 1) % n;
        gui_set_focus(fig, list[nx]);
        fig->focus_visible = 1;
        fig->dirty = 1;
      }
      break;
    }
    if (o && o->alive && o->type == GT_UICONTROL && !ctrl) {
      int st = gui_style(o);
      if ((st == US_PUSH || st == US_TOGGLE || st == US_CHECK || st == US_RADIO) &&
          (!strcmp(e->key, "space") || !strcmp(e->key, "return"))) {
        fig->focus_visible = 1;
        gui_activate(fig, o);
        break;
      }
      if (st == US_SLIDER && (!strcmp(e->key, "leftarrow") || !strcmp(e->key, "rightarrow") ||
                              !strcmp(e->key, "uparrow") || !strcmp(e->key, "downarrow") ||
                              !strcmp(e->key, "pageup") || !strcmp(e->key, "pagedown"))) {
        int dir = (!strcmp(e->key, "rightarrow") || !strcmp(e->key, "uparrow") || !strcmp(e->key, "pageup")) ? 1 : -1;
        fig->focus_visible = 1;
        gui_slider_step(o, dir, !strcmp(e->key, "pageup") || !strcmp(e->key, "pagedown"));
        gui_fire(o, "Callback", NULL);
        break;
      }
      if ((st == US_POPUP || st == US_LIST) && (!strcmp(e->key, "downarrow") || !strcmp(e->key, "uparrow"))) {
        int v = (int)gui_num(o, "Value", 1), n = gui_nstrings(o);
        v += !strcmp(e->key, "downarrow") ? 1 : -1;
        if (v >= 1 && v <= n) {
          gui_put(o, "Value", oc_scalar(v));
          gui_dirty(o);
          gui_fire(o, "Callback", NULL);
        }
        break;
      }
      if (st == US_POPUP && (!strcmp(e->key, "space") || !strcmp(e->key, "return"))) {
        fig->popup = o;
        fig->popup_hot = (int)gui_num(o, "Value", 1) - 1;
        fig->dirty = 1;
        break;
      }
    }
    if (fig->alive) gui_fire(fig, "WindowKeyPressFcn", gui_key_evt(fig, e, "WindowKeyPress"));
    if (fig->alive) gui_fire(fig, "KeyPressFcn", gui_key_evt(fig, e, "KeyPress"));
    break;
  }
  case GB_EV_KEY_UP: {
    gui_obj *o = fig->focus;
    if (o && o->alive && (o->type == GT_UICONTROL || o->type == GT_UITABLE) &&
        !gui_cb_empty(gui_get(o, "KeyReleaseFcn"))) {
      gui_fire(o, "KeyReleaseFcn", gui_key_evt(o, e, "KeyRelease"));
      break;
    }
    if (fig->alive) gui_fire(fig, "WindowKeyReleaseFcn", gui_key_evt(fig, e, "WindowKeyRelease"));
    if (fig->alive) gui_fire(fig, "KeyReleaseFcn", gui_key_evt(fig, e, "KeyRelease"));
    break;
  }
  default:
    break;
  }
  /* repaint immediately so interaction feels instant even inside OS modal loops (live resize) */
  if (fig->alive && fig->dirty && e->type != GB_EV_EXPOSE) gui_flush(0);
}

/* ================================================================== event loop */

static int gui_any_visible(void) {
  int i;
  for (i = 0; i < gui_nall; i++)
    if (gui_all[i]->alive && gui_all[i]->type == GT_FIGURE && gui_all[i]->win && gui_on(gui_all[i], "Visible"))
      return 1;
  return 0;
}

static double gui_next_timer(void) {
  int i;
  double t = 0.5;
  for (i = 0; i < gui_nall; i++) {
    gui_obj *f = gui_all[i];
    if (!f->alive || f->type != GT_FIGURE || !f->win) continue;
    if (f->tip && gui_time() - f->tip_at < 0.7) t = fmin(t, 0.7 - (gui_time() - f->tip_at) + 0.01);
  }
  return t;
}

static void gui_timers(void) {
  int i;
  double now = gui_time();
  for (i = 0; i < gui_nall; i++) {
    gui_obj *f = gui_all[i];
    if (!f->alive || f->type != GT_FIGURE || !f->win) continue;
    if (f->focus && f->focus->alive && gui_style(f->focus) == US_EDIT) f->dirty = 1; /* caret blink */
    if (f->tip && now - f->tip_at >= 0.7 && now - f->tip_at < 1.3) f->dirty = 1;
  }
  for (i = 0; i < gui_nall; i++) {
    gui_obj *f = gui_all[i];
    if (f->alive && f->type == GT_FIGURE && f->win && f->size_pending) {
      gui_fire_resize(f);
      if (f->alive) f->dirty = 1;
    }
  }
  if (gui_autoclose_at > 0 && now >= gui_autoclose_at) {
    gui_autoclose_at = -1;
    for (i = gui_nall - 1; i >= 0; i--)
      if (i < gui_nall && gui_all[i]->alive && gui_all[i]->type == GT_FIGURE) gui_fig_close_request(gui_all[i]);
  }
}

/* process events for up to `secs` seconds (0 = just pending ones) */
static void gui_pump(double secs) {
  double end = gui_time() + secs;
  gui_init();
  gui_flush(0);
  if (gui_display != 1) return;
  do {
    double left = end - gui_time(), wait = fmin(left, gui_next_timer());
    if (wait < 0) wait = 0;
    gb_poll(wait);
    gui_timers();
    gui_flush(0);
  } while (gui_time() < end);
}

static void gui_init(void) {
  const char *ac;
  if (gui_inited) return;
  gui_inited = 1;
  gui_display = gb_init() ? 1 : 0;
  if (getenv("OCTC_GUI_DEBUG"))
    fprintf(stderr, "[octc-gui] backend %s: %s\n",
#if defined(_WIN32)
            "win32",
#elif defined(__APPLE__)
            "cocoa",
#else
            "x11",
#endif
            gui_display ? "display available" : "headless");
  ac = getenv("OCTC_GUI_AUTOCLOSE");
  if (ac && atof(ac) > 0) gui_autoclose_at = gui_time() + atof(ac);
}

/* end of the main program: keep serving visible figures until they are all closed */
static void gui_main_end(void) {
  if (!gui_inited || gui_display != 1) return;
  gui_flush(0);
  while (gui_any_visible()) {
    gb_poll(gui_next_timer());
    gui_timers();
    gui_flush(0);
  }
}

static void gui_pause_hook(double s) {
  fflush(oc_fid_file(1));
  if (s < 0) return;
  if (!gui_inited) gui_init();
  if (gui_display == 1) gui_pump(s);
  else if (s > 0) {
#ifdef _WIN32
    Sleep((DWORD)(s * 1000));
#else
    struct timespec ts;
    ts.tv_sec = (time_t)floor(s);
    ts.tv_nsec = (long)((s - floor(s)) * 1e9);
    nanosleep(&ts, NULL);
#endif
  }
}

static void gui_delete_hook(OV *v);
static void gui_hooks_install(void) {
#ifndef OCTC_SCILAB /* gui_scilab.c installs its own */
  oc_hook_main_end = gui_main_end;
  oc_hook_pause = gui_pause_hook;
#endif
  oc_hook_delete_handles = gui_delete_hook;
#ifdef _WIN32
  oc_hook_serve = gb_serve;
#endif
}

/* ================================================================== helpers for builtins */

static gui_obj *gui_current_figure(int create) {
  OV *cf = gui_get(gui_root(), "CurrentFigure");
  gui_obj *f = cf && oc_numel(cf) == 1 ? gui_from_handle(cf->re[0]) : NULL;
  gui_hooks_install();
  if (f && f->type == GT_FIGURE) return f;
  if (!create) return NULL;
  f = gui_new(GT_FIGURE, gui_root());
  gui_set_current_figure(f);
  gui_fig_ensure_window(f);
  return f;
}

static gui_obj *gui_new_axes(gui_obj *parent);

static gui_obj *gui_current_axes(int create) {
  gui_obj *f = gui_current_figure(create), *a;
  OV *ca;
  if (!f) return NULL;
  ca = gui_get(f, "CurrentAxes");
  a = ca && oc_numel(ca) == 1 ? gui_from_handle(ca->re[0]) : NULL;
  if (a && a->type == GT_AXES) return a;
  if (!create) return NULL;
  a = gui_new_axes(f);
  return a;
}

static gui_obj *gui_label_new(gui_obj *ax, const char *prop) {
  gui_obj *t = gui_new(GT_TEXT, ax);
  gui_put(t, "HandleVisibility", oc_str("off"));
  gui_put(t, "__axlabel__", oc_str("on"));
  gui_put(t, "Units", oc_str("normalized"));
  gui_put(t, "HorizontalAlignment", oc_str("center"));
  gui_put(ax, prop, oc_scalar(t->h));
  return t;
}

static gui_obj *gui_new_axes(gui_obj *parent) {
  gui_obj *a = gui_new(GT_AXES, parent), *f = gui_figure_of(parent);
  gui_label_new(a, "Title");
  gui_label_new(a, "XLabel");
  gui_label_new(a, "YLabel");
  gui_label_new(a, "ZLabel");
  if (f) gui_put(f, "CurrentAxes", oc_scalar(a->h));
  return a;
}

/* parse a leading parent handle argument: returns it and advances *k */
static gui_obj *gui_lead_parent(int nin, OV **in, int *k) {
  if (*k < nin && gui_is_handle_ov(in[*k]) && in[*k]->cls != OC_CHAR) {
    gui_obj *p = gui_from_handle(in[*k]->re[0]);
    (*k)++;
    return p;
  }
  return NULL;
}

/* look for 'Parent' in name/value pairs; returns handle object or NULL */
static gui_obj *gui_pairs_parent(int nin, OV **in, int k) {
  for (; k + 1 < nin; k += 2)
    if (in[k]->cls == OC_CHAR) {
      char *n = oc_to_cstr(in[k]);
      int is = gui_ieq(n, "Parent");
      free(n);
      if (is) return gui_from_ov(in[k + 1], "Parent", 0);
    }
  return NULL;
}

static void gui_set_pairs_no_parent(gui_obj *o, int n, OV **in, const char *fname) {
  int k;
  for (k = 0; k < n;) {
    if (in[k]->cls == OC_STRUCT) {
      gui_set_pairs(o, 1, in + k, fname);
      k++;
      continue;
    }
    if (k + 1 >= n) oc_error("%s: property/value arguments must occur in pairs", fname);
    {
      char *nm = gui_arg_name(in[k], fname);
      if (!gui_ieq(nm, "Parent")) gui_set(o, nm, in[k + 1]);
      free(nm);
    }
    k += 2;
  }
}

static void gui_created(gui_obj *o) {
  gui_fire(o, "CreateFcn", NULL);
}

/* ================================================================== builtins: objects */

OCB(figure) {
  gui_obj *f = NULL;
  int k = 0;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  if (nin >= 1 && in[0]->cls != OC_CHAR && oc_hasdata_cls(in[0]->cls) && oc_numel(in[0]) == 1) {
    f = gui_from_handle(in[0]->re[0]);
    if (f && f->type != GT_FIGURE) oc_error("figure: H must be a figure handle");
    if (!f) {
      double n = in[0]->re[0];
      if (n != floor(n) || n < 1) oc_error("figure: N must be a positive integer");
      f = gui_new(GT_FIGURE, gui_root());
      f->h = n;
    }
    k = 1;
  } else {
    f = gui_new(GT_FIGURE, gui_root());
  }
  gui_set_pairs(f, nin - k, in + k, "figure");
  gui_set_current_figure(f);
  if (gui_on(f, "Visible")) {
    gui_fig_ensure_window(f);
    if (f->win) gb_raise(f->win);
  }
  if (k == 0) gui_created(f);
  if (nout > 0) out[0] = oc_scalar(f->h);
}

static gui_obj *gui_make_child(int type, const char *fname, int nin, OV **in, int *kout) {
  int k = 0;
  gui_obj *p = gui_lead_parent(nin, in, &k), *o;
  if (!p) p = gui_pairs_parent(nin, in, k);
  if (!p) p = gui_current_figure(1);
  if (type == GT_UICONTROL || type == GT_UIPANEL || type == GT_UIBUTTONGROUP || type == GT_UITABLE) {
    if (p->type != GT_FIGURE && p->type != GT_UIPANEL && p->type != GT_UIBUTTONGROUP)
      oc_error("%s: parent must be a figure, uipanel or uibuttongroup", fname);
  }
  if (type == GT_UIMENU && p->type != GT_FIGURE && p->type != GT_UIMENU)
    oc_error("uimenu: parent must be a figure or uimenu");
  o = gui_new(type, p);
  if (type == GT_UICONTROL || type == GT_UIPANEL || type == GT_UIBUTTONGROUP) {
    /* children inherit the parent's background colour like Octave's defaults */
    gui_obj *f = gui_figure_of(p);
    double c[3];
    if (f && type == GT_UICONTROL && gui_color(f, "DefaultUicontrolBackgroundColor", c))
      gui_put(o, "BackgroundColor", gui_rgbv(c[0], c[1], c[2]));
  }
  *kout = k;
  return o;
}

OCB(uicontrol) {
  int k;
  gui_obj *o;
  OC_BI_PROLOGUE;
  if (nin == 1 && gui_is_handle_ov(in[0])) { /* uicontrol(h): give focus */
    gui_obj *c = gui_from_handle(in[0]->re[0]);
    gui_obj *f = gui_figure_of(c);
    if (f && gui_focusable(c)) gui_set_focus(f, c);
    if (nout > 0) out[0] = oc_scalar(c->h);
    return;
  }
  o = gui_make_child(GT_UICONTROL, "uicontrol", nin, in, &k);
  gui_set_pairs_no_parent(o, nin - k, in + k, "uicontrol");
  if (gui_style(o) == US_POPUP || gui_style(o) == US_LIST) {
    OV *v = gui_get(o, "Value");
    if (v && oc_numel(v) == 1 && v->re[0] == 0) gui_put(o, "Value", oc_scalar(1));
  }
  if (o->parent && o->parent->type == GT_UIBUTTONGROUP && gui_style(o) == US_RADIO) {
    /* the first radio button in a group is selected */
    int i, any = 0;
    for (i = 0; i < o->parent->nkids; i++)
      if (o->parent->kids[i] != o && o->parent->kids[i]->type == GT_UICONTROL && gui_is_checked(o->parent->kids[i])) any = 1;
    if (!any) {
      OV *mx = oc_scalar(gui_num(o, "Max", 1));
      gui_set(o, "Value", mx);
      oc_unref(mx);
    }
  }
  gui_created(o);
  if (nout > 0) out[0] = oc_scalar(o->h);
}

OCB(uipanel) {
  int k;
  gui_obj *o;
  OC_BI_PROLOGUE;
  o = gui_make_child(GT_UIPANEL, "uipanel", nin, in, &k);
  {
    gui_obj *f = gui_figure_of(o);
    double c[3];
    if (o->parent && o->parent->type != GT_FIGURE && gui_color(o->parent, "BackgroundColor", c))
      gui_put(o, "BackgroundColor", gui_rgbv(c[0], c[1], c[2]));
    else if (f && gui_color(f, "Color", c))
      gui_put(o, "BackgroundColor", gui_rgbv(c[0], c[1], c[2]));
  }
  gui_set_pairs_no_parent(o, nin - k, in + k, "uipanel");
  gui_created(o);
  if (nout > 0) out[0] = oc_scalar(o->h);
}

OCB(uibuttongroup) {
  int k;
  gui_obj *o;
  OC_BI_PROLOGUE;
  o = gui_make_child(GT_UIBUTTONGROUP, "uibuttongroup", nin, in, &k);
  gui_set_pairs_no_parent(o, nin - k, in + k, "uibuttongroup");
  gui_created(o);
  if (nout > 0) out[0] = oc_scalar(o->h);
}

OCB(uimenu) {
  int k;
  gui_obj *o;
  OC_BI_PROLOGUE;
  o = gui_make_child(GT_UIMENU, "uimenu", nin, in, &k);
  gui_set_pairs_no_parent(o, nin - k, in + k, "uimenu");
  gui_created(o);
  if (nout > 0) out[0] = oc_scalar(o->h);
}

OCB(axes) {
  int k = 0;
  gui_obj *p, *a;
  OC_BI_PROLOGUE;
  if (nin == 1 && gui_is_handle_ov(in[0]) && gui_from_handle(in[0]->re[0]) &&
      gui_from_handle(in[0]->re[0])->type == GT_AXES) { /* axes(h): make current */
    gui_obj *ax = gui_from_handle(in[0]->re[0]);
    gui_obj *f = gui_figure_of(ax);
    if (f) {
      gui_put(f, "CurrentAxes", oc_scalar(ax->h));
      gui_set_current_figure(f);
    }
    if (nout > 0) out[0] = oc_scalar(ax->h);
    return;
  }
  p = gui_lead_parent(nin, in, &k);
  if (!p) p = gui_pairs_parent(nin, in, k);
  if (!p) p = gui_current_figure(1);
  a = gui_new_axes(p);
  gui_set_pairs_no_parent(a, nin - k, in + k, "axes");
  gui_created(a);
  if (nout > 0) out[0] = oc_scalar(a->h);
}

/* ================================================================== builtins: set/get & co */

static int gui_handles(OV *v, gui_obj ***out, const char *fname) {
  int n, k, m = 0;
  if (!v || !oc_hasdata_cls(v->cls) || v->cls == OC_CHAR) oc_error("%s: H must be a graphics handle", fname);
  n = (int)oc_numel(v);
  *out = (gui_obj **)oc_malloc(sizeof(gui_obj *) * (size_t)(n ? n : 1));
  for (k = 0; k < n; k++) {
    gui_obj *o = gui_from_handle(v->re[k]);
    if (!o) {
      free(*out);
      oc_error("%s: invalid graphics handle (= %g)", fname, v->re[k]);
    }
    (*out)[m++] = o;
  }
  return m;
}

OCB(set) {
  gui_obj **hs;
  int n, k;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to set");
  n = gui_handles(in[0], &hs, "set");
  if (nin == 3 && in[1]->cls == OC_CELL) { /* set(h, {props}, {values}) */
    OV *names = in[1], *vals = in[2];
    int j;
    if (vals->cls != OC_CELL) oc_error("set: VALUES must be a cell array");
    for (k = 0; k < n; k++)
      for (j = 0; j < oc_numel(names); j++) {
        char *nm = oc_to_cstr(names->cell[j]);
        oc_idx vi = vals->r == n && n > 1 ? k + (oc_idx)j * vals->r : j;
        if (vi < oc_numel(vals)) gui_set(hs[k], nm, vals->cell[vi]);
        free(nm);
      }
    free(hs);
    return;
  }
  if (nin == 2 && in[1]->cls == OC_CHAR) {
    /* set(h, 'Prop'): list possible values (minimal) */
    free(hs);
    if (nout > 0) out[0] = oc_cell_new(0, 1);
    return;
  }
  for (k = 0; k < n; k++) gui_set_pairs(hs[k], nin - 1, in + 1, "set");
  free(hs);
}

OCB(get) {
  gui_obj **hs;
  int n, k;
  OC_BI_PROLOGUE;
  if (nin < 1 || nin > 2) oc_error("Invalid call to get");
  n = gui_handles(in[0], &hs, "get");
  if (nin == 1) {
    if (n == 1) out[0] = gui_get_all(hs[0]);
    else {
      OV *c = oc_cell_new(n, 1);
      for (k = 0; k < n; k++) {
        oc_unref(c->cell[k]);
        c->cell[k] = gui_get_all(hs[k]);
      }
      out[0] = c;
    }
    free(hs);
    return;
  }
  if (in[1]->cls == OC_CELL) {
    OV *c = oc_cell_new(n, oc_numel(in[1]));
    int j;
    for (k = 0; k < n; k++)
      for (j = 0; j < oc_numel(in[1]); j++) {
        char *nm = oc_to_cstr(in[1]->cell[j]);
        oc_unref(c->cell[k + (oc_idx)j * n]);
        c->cell[k + (oc_idx)j * n] = gui_get_value(hs[k], nm);
        free(nm);
      }
    out[0] = c;
    free(hs);
    return;
  }
  {
    char *nm = gui_arg_name(in[1], "get");
    if (n == 1) out[0] = gui_get_value(hs[0], nm);
    else {
      OV *c = oc_cell_new(n, 1);
      for (k = 0; k < n; k++) {
        oc_unref(c->cell[k]);
        c->cell[k] = gui_get_value(hs[k], nm);
      }
      out[0] = c;
    }
    free(nm);
  }
  free(hs);
}

OCB(gcf) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(gui_current_figure(1)->h);
}
OCB(gca) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(gui_current_axes(1)->h);
}
OCB(gco) {
  gui_obj *f = gui_current_figure(0);
  OC_BI_PROLOGUE;
  out[0] = f && gui_get(f, "CurrentObject") ? oc_ref(gui_get(f, "CurrentObject")) : oc_empty();
}
OCB(gcbo) {
  OC_BI_PROLOGUE;
  out[0] = gui_ncbo > 0 && gui_ncbo <= 64 && gui_cbo_stack[gui_ncbo - 1]->alive ? oc_scalar(gui_cbo_stack[gui_ncbo - 1]->h)
                                                                                : oc_empty();
  if (nout > 1) {
    gui_obj *f = gui_ncbo > 0 && gui_ncbo <= 64 ? gui_figure_of(gui_cbo_stack[gui_ncbo - 1]) : NULL;
    out[1] = f ? oc_scalar(f->h) : oc_empty();
  }
}
OCB(gcbf) {
  gui_obj *f = gui_ncbo > 0 && gui_ncbo <= 64 ? gui_figure_of(gui_cbo_stack[gui_ncbo - 1]) : NULL;
  OC_BI_PROLOGUE;
  out[0] = f && f->alive ? oc_scalar(f->h) : oc_empty();
}
OCB(groot) {
  OC_BI_PROLOGUE;
  out[0] = oc_scalar(0);
}

static OV *gui_handle_test(OV *v, int type) {
  OV *r = oc_alloc(OC_LOGICAL, v->r, v->c);
  oc_idx k;
  if (!oc_hasdata_cls(v->cls) || v->cls == OC_CHAR) {
    oc_free(r);
    return oc_logical(0);
  }
  for (k = 0; k < oc_numel(v); k++) {
    gui_obj *o = gui_from_handle(v->re[k]);
    r->re[k] = o && (type < 0 || o->type == type) ? 1 : 0;
  }
  return r;
}

OCB(ishandle) {
  OC_BI_PROLOGUE;
  oc_nargchk("ishandle", nin, 1, 1);
  out[0] = gui_handle_test(in[0], -1);
}
OCB(ishghandle) {
  OC_BI_PROLOGUE;
  oc_nargchk("ishghandle", nin, 1, 1);
  out[0] = gui_handle_test(in[0], -1);
}
OCB(isgraphics) {
  OC_BI_PROLOGUE;
  oc_nargchk("isgraphics", nin, 1, 2);
  if (nin == 2) {
    char *t = oc_to_cstr(in[1]);
    int ty = -2, k;
    for (k = 0; k < GT_NTYPES; k++)
      if (gui_ieq(gui_type_name(k), t)) ty = k;
    free(t);
    if (ty == -2) {
      out[0] = oc_logical(0);
      return;
    }
    out[0] = gui_handle_test(in[0], ty);
    return;
  }
  out[0] = gui_handle_test(in[0], -1);
}
OCB(isfigure) {
  OC_BI_PROLOGUE;
  oc_nargchk("isfigure", nin, 1, 1);
  out[0] = gui_handle_test(in[0], GT_FIGURE);
}
OCB(isaxes) {
  OC_BI_PROLOGUE;
  oc_nargchk("isaxes", nin, 1, 1);
  out[0] = gui_handle_test(in[0], GT_AXES);
}

static int gui_match_value(OV *have, OV *want) {
  if (!have) return 0;
  if (want->cls == OC_CHAR && have->cls == OC_CHAR) {
    char *a = oc_to_cstr(have), *b = oc_to_cstr(want);
    int r = gui_ieq(a, b);
    free(a);
    free(b);
    return r;
  }
  return oc_isequal(have, want);
}

static void gui_collect(gui_obj *o, int depth, int maxdepth, int all, oc_list *res, int npairs, OV **pairs) {
  int k, ok = 1;
  if (!o->alive) return;
  if (!all && o->type != GT_ROOT && gui_is(o, "HandleVisibility", "off") && !gui_on(gui_root(), "ShowHiddenHandles"))
    return;
  for (k = 0; k + 1 < npairs * 2 && ok; k += 2) {
    char *nm = oc_to_cstr(pairs[k]);
    OV *have;
    if (gui_ieq(nm, "Type")) have = oc_str(gui_type_name(o->type));
    else if (gui_ieq(nm, "Parent")) have = o->parent ? oc_scalar(o->parent->h) : oc_empty();
    else have = gui_get(o, nm) ? oc_ref(gui_get(o, nm)) : NULL;
    if (!gui_match_value(have, pairs[k + 1])) ok = 0;
    oc_unref(have);
    free(nm);
  }
  if (ok) oc_list_push(res, oc_scalar(o->h));
  if (maxdepth >= 0 && depth >= maxdepth) return;
  for (k = o->nkids - 1; k >= 0; k--) gui_collect(o->kids[k], depth + 1, maxdepth, all, res, npairs, pairs);
}

static void gui_findobj(int all, int nin, OV **in, int nout, OV **out) {
  oc_list res;
  OV *r;
  int k = 0, maxdepth = -1, n;
  gui_obj **roots = NULL;
  int nroots = 0, i;
  memset(&res, 0, sizeof res);
  (void)nout;
  if (nin >= 1 && in[0]->cls != OC_CHAR && oc_hasdata_cls(in[0]->cls)) {
    nroots = gui_handles(in[0], &roots, all ? "findall" : "findobj");
    k = 1;
  } else {
    roots = (gui_obj **)oc_malloc(sizeof(gui_obj *));
    roots[0] = gui_root();
    nroots = 1;
  }
  if (k < nin && in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    if (gui_ieq(s, "flat")) {
      maxdepth = 0;
      k++;
    } else if (gui_ieq(s, "-depth") && k + 1 < nin) {
      maxdepth = (int)oc_to_double(in[k + 1], "findobj");
      k += 2;
    }
    free(s);
  }
  n = (nin - k) / 2;
  for (i = 0; i < nroots; i++) gui_collect(roots[i], 0, maxdepth, all, &res, n, in + k);
  free(roots);
  r = oc_alloc(OC_DOUBLE, res.n, res.n ? 1 : 0);
  for (i = 0; i < res.n; i++) r->re[i] = res.v[i]->re[0];
  oc_list_free(&res);
  out[0] = r;
}

OCB(findobj) {
  OC_BI_PROLOGUE;
  gui_findobj(0, nin, in, nout, out);
}
OCB(findall) {
  OC_BI_PROLOGUE;
  gui_findobj(1, nin, in, nout, out);
}

OCB(allchild) {
  gui_obj *o;
  int k, n = 0;
  OV *r;
  OC_BI_PROLOGUE;
  oc_nargchk("allchild", nin, 1, 1);
  o = gui_from_ov(in[0], "allchild", 0);
  for (k = 0; k < o->nkids; k++)
    if (o->kids[k]->alive) n++;
  r = oc_alloc(OC_DOUBLE, n, n ? 1 : 0);
  n = 0;
  for (k = o->nkids - 1; k >= 0; k--)
    if (o->kids[k]->alive) r->re[n++] = o->kids[k]->h;
  out[0] = r;
}

OCB(ancestor) {
  gui_obj *o;
  OC_BI_PROLOGUE;
  oc_nargchk("ancestor", nin, 2, 3);
  if (!gui_is_handle_ov(in[0])) {
    out[0] = oc_empty();
    return;
  }
  o = gui_from_handle(in[0]->re[0]);
  {
    char *t = oc_to_cstr(in[1]);
    int top = nin == 3;
    gui_obj *hit = NULL;
    if (nin == 3) {
      char *m = oc_to_cstr(in[2]);
      top = gui_ieq(m, "toplevel");
      free(m);
    }
    for (; o; o = o->parent)
      if (gui_ieq(gui_type_name(o->type), t)) {
        hit = o;
        if (!top) break;
      }
    free(t);
    out[0] = hit ? oc_scalar(hit->h) : oc_empty();
  }
}

static void gui_delete_handles(OV *v) {
  gui_obj **hs;
  int n = gui_handles(v, &hs, "delete"), k;
  double *hv = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
  for (k = 0; k < n; k++) hv[k] = hs[k]->h;
  free(hs);
  for (k = 0; k < n; k++) {
    gui_obj *o = gui_from_handle(hv[k]);
    if (o) gui_delete(o);
  }
  free(hv);
}

OCB(close) {
  OC_BI_PROLOGUE;
  gui_hooks_install();
  if (nin == 0) {
    gui_obj *f = gui_current_figure(0);
    if (f) gui_fig_close_request(f);
  } else if (in[0]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[0]);
    int all = gui_ieq(s, "all"), force = nin > 1;
    free(s);
    if (all) {
      int i;
      for (i = gui_nall - 1; i >= 0; i--)
        if (i < gui_nall && gui_all[i]->alive && gui_all[i]->type == GT_FIGURE &&
            (force || !gui_is(gui_all[i], "HandleVisibility", "off"))) {
          if (force) gui_delete(gui_all[i]);
          else gui_fig_close_request(gui_all[i]);
        }
    } else {
      /* close by name */
      int i;
      char *nm = oc_to_cstr(in[0]);
      for (i = gui_nall - 1; i >= 0; i--)
        if (i < gui_nall && gui_all[i]->alive && gui_all[i]->type == GT_FIGURE) {
          char b[256];
          if (!strcmp(gui_strp(gui_all[i], "Name", b, sizeof b), nm)) gui_fig_close_request(gui_all[i]);
        }
      free(nm);
    }
  } else {
    gui_obj **hs;
    int n = gui_handles(in[0], &hs, "close"), k;
    double *hv = (double *)oc_malloc(sizeof(double) * (size_t)(n ? n : 1));
    for (k = 0; k < n; k++) hv[k] = hs[k]->h;
    free(hs);
    for (k = 0; k < n; k++) {
      gui_obj *f = gui_from_handle(hv[k]);
      if (f && f->type == GT_FIGURE) gui_fig_close_request(f);
    }
    free(hv);
  }
  if (nout > 0) out[0] = oc_logical(1);
}

OCB(closereq) {
  gui_obj *f = gui_ncbo > 0 && gui_ncbo <= 64 ? gui_figure_of(gui_cbo_stack[gui_ncbo - 1]) : gui_current_figure(0);
  OC_BI_PROLOGUE;
  if (f) gui_delete(f);
}

OCB(clf) {
  gui_obj *f;
  OC_BI_PROLOGUE;
  f = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_figure(1);
  while (f->nkids > 0) gui_delete(f->kids[f->nkids - 1]);
  gui_put(f, "CurrentAxes", oc_empty());
  f->dirty = 1;
  if (nout > 0) out[0] = oc_scalar(f->h);
}

static void gui_cla(gui_obj *a, int reset) {
  int k;
  for (k = a->nkids - 1; k >= 0; k--) {
    gui_obj *c = a->kids[k];
    if (c->alive && !gui_is(c, "__axlabel__", "on")) gui_delete(c);
  }
  a->color_index = 0;
  gui_put(a, "ColorOrderIndex", oc_scalar(1));
  if (reset) {
    gui_put(a, "XLimMode", oc_str("auto"));
    gui_put(a, "YLimMode", oc_str("auto"));
    gui_put(a, "XTickMode", oc_str("auto"));
    gui_put(a, "YTickMode", oc_str("auto"));
    gui_put(a, "XTickLabelMode", oc_str("auto"));
    gui_put(a, "YTickLabelMode", oc_str("auto"));
    gui_put(a, "CLimMode", oc_str("auto"));
    gui_put(a, "ZLimMode", oc_str("auto"));
    gui_put(a, "ZTickMode", oc_str("auto"));
    gui_put(a, "ZTickLabelMode", oc_str("auto"));
  }
  gui_dirty(a);
}

OCB(cla) {
  gui_obj *a;
  OC_BI_PROLOGUE;
  a = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_axes(1);
  if (a->type != GT_AXES) oc_error("cla: H must be an axes handle");
  gui_cla(a, 1);
}

OCB(drawnow) {
  OC_BI_PROLOGUE;
  gui_hooks_install();
  fflush(oc_fid_file(1));
  gui_pump(0);
}
OCB(refresh) {
  int i;
  OC_BI_PROLOGUE;
  for (i = 0; i < gui_nall; i++)
    if (gui_all[i]->type == GT_FIGURE) gui_all[i]->dirty = 1;
  gui_pump(0);
}

/* uiwait(fig [, timeout]) */
OCB(uiwait) {
  gui_obj *f;
  double timeout = -1, t0;
  double h;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  f = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_figure(1);
  f = gui_figure_of(f);
  if (!f) return;
  if (nin >= 2) timeout = oc_to_double(in[1], "uiwait");
  gui_init();
  fflush(oc_fid_file(1));
  gui_flush(0);
  if (gui_display != 1 || !f->win) {
    if (gui_display != 1) {
      static int warned;
      if (!warned) {
        warned = 1;
        fprintf(stderr, "warning: uiwait: no display available; continuing without waiting\n");
      }
    }
    return;
  }
  h = f->h;
  f->resumed = 0;
  f->waiting++;
  t0 = gui_time();
  for (;;) {
    gui_obj *g = gui_from_handle(h);
    double wait;
    if (!g || g != f || !f->alive || f->resumed) break;
    if (timeout >= 0 && gui_time() - t0 >= timeout) break;
    wait = gui_next_timer();
    if (timeout >= 0) wait = fmin(wait, timeout - (gui_time() - t0));
    if (wait < 0) wait = 0;
    gb_poll(wait);
    gui_timers();
    gui_flush(0);
  }
  if (f->alive) {
    f->waiting--;
    f->resumed = 0;
  }
}

OCB(uiresume) {
  gui_obj *f;
  OC_BI_PROLOGUE;
  f = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_figure(0);
  f = gui_figure_of(f);
  if (f) f->resumed = 1;
}

/* waitfor(h [, prop [, value]]) */
OCB(waitfor) {
  double h;
  char *prop = NULL;
  OV *val = NULL, *start = NULL;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  if (nin < 1 || !gui_is_handle_ov(in[0])) return;
  h = in[0]->re[0];
  if (nin >= 2) prop = oc_to_cstr(in[1]);
  if (nin >= 3) val = in[2];
  gui_init();
  fflush(oc_fid_file(1));
  if (prop && gui_from_handle(h)) start = gui_get(gui_from_handle(h), prop) ? oc_ref(gui_get(gui_from_handle(h), prop)) : NULL;
  gui_flush(0);
  if (gui_display != 1) {
    free(prop);
    oc_unref(start);
    return;
  }
  for (;;) {
    gui_obj *o = gui_from_handle(h);
    if (!o) break;
    if (prop) {
      OV *cur = gui_get(o, prop);
      if (val && cur && gui_match_value(cur, val)) break;
      if (!val && cur && start && !oc_isequal(cur, start)) break;
    }
    if (!gui_any_visible()) break;
    gb_poll(gui_next_timer());
    gui_timers();
    gui_flush(0);
  }
  free(prop);
  oc_unref(start);
}

OCB(guidata) {
  gui_obj *o, *f;
  OC_BI_PROLOGUE;
  oc_nargchk("guidata", nin, 1, 2);
  o = gui_from_ov(in[0], "guidata", 0);
  f = gui_figure_of(o);
  if (!f) f = o;
  if (nin == 2) gui_put(f, "__guidata__", oc_ref(in[1]));
  else out[0] = gui_get(f, "__guidata__") ? oc_ref(gui_get(f, "__guidata__")) : oc_empty();
}

static OV **gui_appdata_slot(gui_obj *o) {
  int i = gui_find(o, "__appdata__");
  if (i < 0) {
    gui_put(o, "__appdata__", oc_struct_new(1, 1));
    i = gui_find(o, "__appdata__");
  }
  return &o->pr[i].v;
}

OCB(setappdata) {
  gui_obj *o;
  OV **slot;
  int k;
  OC_BI_PROLOGUE;
  if (nin < 3 || (nin - 1) % 2) oc_error("Invalid call to setappdata");
  o = gui_from_ov(in[0], "setappdata", 0);
  slot = gui_appdata_slot(o);
  oc_unique(slot);
  for (k = 1; k + 1 < nin; k += 2) {
    char *nm = oc_to_cstr(in[k]);
    oc_struct_set(*slot, 0, nm, oc_ref(in[k + 1]));
    free(nm);
  }
}

OCB(getappdata) {
  gui_obj *o;
  OV **slot;
  OC_BI_PROLOGUE;
  oc_nargchk("getappdata", nin, 1, 2);
  o = gui_from_ov(in[0], "getappdata", 0);
  slot = gui_appdata_slot(o);
  if (nin == 1) {
    out[0] = oc_ref(*slot);
    return;
  }
  {
    char *nm = oc_to_cstr(in[1]);
    OV *v = oc_struct_get(*slot, 0, nm);
    free(nm);
    out[0] = v ? oc_ref(v) : oc_empty();
  }
}

OCB(isappdata) {
  gui_obj *o;
  OC_BI_PROLOGUE;
  oc_nargchk("isappdata", nin, 2, 2);
  o = gui_from_ov(in[0], "isappdata", 0);
  {
    char *nm = oc_to_cstr(in[1]);
    out[0] = oc_logical(oc_struct_findfield(*gui_appdata_slot(o), nm) >= 0);
    free(nm);
  }
}

OCB(rmappdata) {
  gui_obj *o;
  OV **slot, *ns;
  int k, f;
  OC_BI_PROLOGUE;
  if (nin < 2) oc_error("Invalid call to rmappdata");
  o = gui_from_ov(in[0], "rmappdata", 0);
  slot = gui_appdata_slot(o);
  ns = oc_struct_new(1, 1);
  for (f = 0; f < (*slot)->nf; f++) {
    int drop = 0;
    for (k = 1; k < nin; k++) {
      char *nm = oc_to_cstr(in[k]);
      if (!strcmp(nm, (*slot)->fn[f])) drop = 1;
      free(nm);
    }
    if (!drop) oc_struct_set(ns, 0, (*slot)->fn[f], oc_ref((*slot)->sv[f]));
  }
  oc_set(slot, ns);
}

/* The native toolkit implements the same Handle Graphics contract as Octave's "qt" toolkit\n   (uicontrols, uipanels, menus, dialogs), so it answers to that name: programs that select\n   or require "qt" run unchanged. Selecting another toolkit is accepted and ignored. */
OCB(graphics_toolkit) {
  OC_BI_PROLOGUE;
  if (nout > 0 || nin == 0) out[0] = oc_str("qt");
}
OCB(available_graphics_toolkits) {
  OV *c = oc_cell_new(1, 1);
  OC_BI_PROLOGUE;
  oc_unref(c->cell[0]);
  c->cell[0] = oc_str("qt");
  out[0] = c;
}

OCB(movegui) {
  gui_obj *f;
  int sw = 1920, sh = 1080;
  double p[4], px[4], np[4];
  char where[32] = "center", u[32];
  OC_BI_PROLOGUE;
  f = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_figure(1);
  f = gui_figure_of(f);
  if (!f) return;
  if (nin >= 1 && in[nin - 1]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[nin - 1]);
    snprintf(where, sizeof where, "%s", s);
    free(s);
  }
  gui_init();
  if (gui_display == 1) gb_screen_size(&sw, &sh);
  gui_vec(f, "Position", p, 4);
  gui_pos_to_px(f, p, px);
  if (gui_ieq(where, "center")) {
    px[0] = (sw - px[2]) / 2;
    px[1] = (sh - px[3]) / 2;
  } else {
    if (strstr(where, "west")) px[0] = 20;
    if (strstr(where, "east")) px[0] = sw - px[2] - 20;
    if (strstr(where, "north")) px[1] = sh - px[3] - 60;
    if (strstr(where, "south")) px[1] = 60;
    if (gui_ieq(where, "onscreen")) {
      if (px[0] < 0) px[0] = 0;
      if (px[1] < 0) px[1] = 0;
    }
  }
  gui_strp(f, "Units", u, sizeof u);
  gui_px_to_pos(f, u, px, np);
  {
    OV *v = gui_vecv(4, np);
    gui_set(f, "Position", v);
    oc_unref(v);
  }
}

/* ================================================================== print / saveas */

static void gui_render_offscreen(gui_obj *fig, double scale, uint32_t **pix, int *w, int *h) {
  double fw, fh;
  gcv cv;
  gui_obj *saved_hover = fig->hover, *saved_tip = fig->tip, *saved_popup = fig->popup;
  int saved_menu = fig->menu_open;
  gui_fig_size(fig, &fw, &fh);
  *w = (int)floor(fw * scale + 1e-6); /* print rounds down, as in Octave */
  *h = (int)floor(fh * scale + 1e-6);
  if (*w < 1) *w = 1;
  if (*h < 1) *h = 1;
  *pix = (uint32_t *)oc_malloc(sizeof(uint32_t) * (size_t)*w * (size_t)*h);
  cv.p = *pix;
  cv.w = *w;
  cv.h = *h;
  cv.cx0 = 0;
  cv.cy0 = 0;
  cv.cx1 = *w;
  cv.cy1 = *h;
  cv.s = scale;
  fig->hover = NULL;
  fig->tip = NULL;
  fig->popup = NULL;
  fig->menu_open = -1;
  gui_render_figure(fig, &cv);
  fig->hover = saved_hover;
  fig->tip = saved_tip;
  fig->popup = saved_popup;
  fig->menu_open = saved_menu;
}

/* canvas[0..1] > 0: -S<w>,<h>, the size in pixels the figure is laid out at; Octave's Qt print then
 * renders it at the device pixel ratio of the screen. */
static void gui_print_fig(gui_obj *fig, const char *file, const char *fmt, double dpi, const double *canvas) {
  uint32_t *pix;
  int w, h, rc;
  double scale = dpi > 0 ? dpi / 96.0 : 1.0, sppi = gui_sppi();
  OV *saved_pos = NULL;
  if (fmt && fmt[0] && !gui_ieq(fmt, "png")) {
    oc_error("print: format '%s' is not supported in compiled programs (use -dpng)", fmt);
  }
  {
    /* Output size is PaperPosition (inches) x resolution, as Octave's print. In manual mode the
       figure is laid out at the paper size: give a pixel-unit figure that size while rendering. */
    double pp[4], k = gui_paper_per_inch(fig);
    if (dpi > 0) scale = dpi / sppi;
    if (canvas && canvas[0] > 0 && canvas[1] > 0) {
      double x, y, fw, fh, pos[4];
      OV *p = gui_get(fig, "Position");
      gui_rect(fig, &x, &y, &fw, &fh);
      saved_pos = p ? oc_ref(p) : NULL;
      pos[0] = x;
      pos[1] = y;
      pos[2] = canvas[0];
      pos[3] = canvas[1];
      if (gui_is(fig, "Units", "pixels")) gui_put(fig, "Position", gui_vecv(4, pos));
      scale = gui_display == 1 ? gb_screen_scale() : 1.0;
    } else if (gui_is(fig, "PaperPositionMode", "manual") && !gui_is(fig, "PaperUnits", "normalized") &&
        gui_vec(fig, "PaperPosition", pp, 4) == 4 && pp[2] > 0 && pp[3] > 0) {
      double pos[4];
      if (gui_is(fig, "Units", "pixels") && gui_vec(fig, "Position", pos, 4) == 4) {
        OV *p = gui_get(fig, "Position");
        saved_pos = p ? oc_ref(p) : NULL;
        pos[2] = pp[2] / k * sppi;
        pos[3] = pp[3] / k * sppi;
        gui_put(fig, "Position", gui_vecv(4, pos));
      } else {
        double x, y, fw, fh;
        gui_rect(fig, &x, &y, &fw, &fh);
        if (fw > 0) scale = pp[2] / k * dpi / fw;
      }
    }
  }
  if (scale > 8) scale = 8;
  {
    /* InvertHardcopy "on" (print.m): white figure and top-level axes backgrounds while printing */
    int inv = !gui_is(fig, "InvertHardcopy", "off"), k, nsaved = 0;
    gui_obj *sobj[65];
    OV *scol[65];
    if (inv) {
      OV *c = gui_get(fig, "Color");
      sobj[nsaved] = fig;
      scol[nsaved++] = c ? oc_ref(c) : NULL;
      gui_put(fig, "Color", gui_rgbv(1, 1, 1));
      for (k = 0; k < fig->nkids && nsaved < 65; k++) {
        gui_obj *a = fig->kids[k];
        if (!a->alive || a->type != GT_AXES || gui_is(a, "Tag", "legend") || gui_is(a, "Color", "none")) continue;
        c = gui_get(a, "Color");
        sobj[nsaved] = a;
        scol[nsaved++] = c ? oc_ref(c) : NULL;
        gui_put(a, "Color", gui_rgbv(1, 1, 1));
      }
    }
    gui_render_offscreen(fig, scale, &pix, &w, &h);
    for (k = 0; k < nsaved; k++)
      if (scol[k]) gui_put(sobj[k], "Color", scol[k]);
  }
  if (saved_pos) gui_put(fig, "Position", saved_pos);
  rc = gp_write_png(file, pix, w, h, 0);
  free(pix);
  if (rc != 0) oc_error("print: could not write '%s'", file);
}

static int gui_has_ext(const char *f) {
  const char *dot = strrchr(f, '.'), *sl1 = strrchr(f, '/'), *sl2 = strrchr(f, '\\');
  return dot && (!sl1 || dot > sl1) && (!sl2 || dot > sl2);
}

OCB(print) {
  gui_obj *fig = NULL;
  char *file = NULL;
  char fmt[32] = "";
  double dpi = 150, canvas[2] = {0, 0};
  int k;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  for (k = 0; k < nin; k++) {
    if (in[k]->cls != OC_CHAR) {
      fig = gui_figure_of(gui_from_ov(in[k], "print", 0));
      continue;
    }
    {
      char *s = oc_to_cstr(in[k]);
      if (s[0] == '-' && s[1] == 'd') snprintf(fmt, sizeof fmt, "%s", s + 2);
      else if (s[0] == '-' && s[1] == 'r') dpi = atof(s + 2);
      else if (s[0] == '-' && s[1] == 'S') {
        if (sscanf(s + 2, "%lf,%lf", &canvas[0], &canvas[1]) != 2) canvas[0] = canvas[1] = 0;
      } else if (s[0] == '-') {
        /* -color, -painters, ... : accepted */
      } else {
        free(file);
        file = s;
        continue;
      }
      free(s);
    }
  }
  if (!fig) fig = gui_current_figure(1);
  if (!file) oc_error("print: no output file name given (printing to a printer is not supported)");
  if (dpi <= 0) dpi = gui_sppi(); /* -r0: screen resolution */
  if (!fmt[0]) {
    const char *dot = strrchr(file, '.');
    snprintf(fmt, sizeof fmt, "%s", dot && gui_has_ext(file) ? dot + 1 : "png");
  }
  for (k = 0; fmt[k]; k++) fmt[k] = (char)tolower((unsigned char)fmt[k]);
  if (!strcmp(fmt, "pngalpha")) strcpy(fmt, "png");
  if (!gui_has_ext(file) && !strcmp(fmt, "png")) {
    size_t l = strlen(file);
    file = (char *)oc_realloc(file, l + 5);
    strcpy(file + l, ".png");
  }
  gui_print_fig(fig, file, fmt, dpi, canvas);
  free(file);
}

OCB(saveas) {
  gui_obj *o;
  char *file, fmt[32] = "";
  OC_BI_PROLOGUE;
  oc_nargchk("saveas", nin, 2, 3);
  o = gui_figure_of(gui_from_ov(in[0], "saveas", 0));
  if (!o) oc_error("saveas: H must be a figure handle");
  file = oc_to_cstr(in[1]);
  if (nin == 3) {
    char *f = oc_to_cstr(in[2]);
    snprintf(fmt, sizeof fmt, "%s", f);
    free(f);
  } else {
    const char *dot = strrchr(file, '.');
    snprintf(fmt, sizeof fmt, "%s", dot && gui_has_ext(file) ? dot + 1 : "png");
  }
  gui_print_fig(o, file, fmt, 150, NULL);
  free(file);
}

/* getframe(h): struct with cdata (rows x cols*3 is not 2-D; we return a gray image? no: N-D unsupported) */

/* delete(h) for graphics handles is routed from the core delete builtin */
static void gui_delete_hook(OV *v) { gui_delete_handles(v); }
