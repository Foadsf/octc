/*
 * gui_scilab.c - Scilab graphics on top of the Handle Graphics core (part of octrt_sci.c).
 *
 * A Scilab handle is a double matrix with sk = SK_HANDLE whose values are the core's handle numbers.
 * Scilab's property names are mapped onto the core's properties here; properties without a counterpart
 * are stored as "__s_<name>". Callbacks are Scilab instructions: octc compiles the literal ones into
 * functions (octc_cbs), other texts go through the run-time execstr evaluator.
 * Property names and defaults were read off Scilab 2026.1. SPDX-License-Identifier: MIT
 */

static double sci_entity;          /* handle of the current entity (gce) */
static double sci_group;           /* compound that collects the lines of the running plot command */
static int sci_group_open;
static int sci_drawlater_on;
static gui_obj *sci_deffig;        /* gdf(): never shown */
static int sci_cbdepth;

typedef struct sci_pending {
  double h;
  char *text;
  struct sci_pending *next;
} sci_pending;
static sci_pending *sci_queue;

static void sci_layout_figure(gui_obj *fig);
static void sci_handle_body(const OV *v);
static OV *sci_gcbo(int fig);
static OV *sci_hget1(gui_obj *o, const char *name);
static void sci_hset1(gui_obj *o, const char *name, OV *v);

/* ------------------------------------------------------------------ handles */
static OV *sci_hnew(oc_idx r, oc_idx c) {
  OV *v = oc_alloc(OC_DOUBLE, r, c);
  v->sk = SK_HANDLE;
  return v;
}
static OV *sci_hov(gui_obj *o) {
  OV *v = sci_hnew(1, 1);
  v->re[0] = o->h;
  return v;
}
static gui_obj *sci_hobj(const OV *v, oc_idx i) {
  gui_obj *o = i < oc_numel(v) ? gui_from_handle(v->re[i]) : NULL;
  if (!o || !o->alive) oc_error("The handle is not or no more valid.");
  return o;
}
static void sci_lower(const char *s, char *b, size_t n) {
  size_t i;
  for (i = 0; s[i] && i + 1 < n; i++) b[i] = (char)tolower((unsigned char)s[i]);
  b[i] = 0;
}
static OV *sci_sget_priv(gui_obj *o, const char *name) { /* borrowed value of a Scilab-only property */
  char k[80];
  snprintf(k, sizeof k, "__s_%s", name);
  return gui_get(o, k);
}
static void sci_sput(gui_obj *o, const char *name, OV *v) { /* consumes v */
  char k[80];
  snprintf(k, sizeof k, "__s_%s", name);
  gui_put(o, k, v);
}
static int sci_ovstr_is(const OV *v, const char *s) { /* string value equals s, case-insensitively */
  char *t;
  int r;
  if (!v || !(v->cls == OC_CHAR || sci_isstr1(v))) return 0;
  t = v->cls == OC_CHAR ? oc_to_cstr((OV *)v) : sci_sget(v, 0);
  r = gui_ieq(t, s);
  free(t);
  return r;
}
static int sci_priv_is(gui_obj *o, const char *name, const char *s) { return sci_ovstr_is(sci_sget_priv(o, name), s); }
static int sci_onoff(const OV *v) { return SCI_NUM(v) ? oc_numel(v) && v->re[0] != 0 : !(sci_ovstr_is(v, "off") || sci_ovstr_is(v, "F")); }
static OV *sci_onstr(int on) { return sci_str(on ? "on" : "off"); }
static int sci_nums(const OV *v, double *d, int n) { /* numbers from a matrix or a "a|b|c" text; returns the count */
  int k = 0;
  if (SCI_NUM(v)) {
    OV *f = v->sp ? oc_sp_full((OV *)v) : NULL;
    const OV *u = f ? f : v;
    for (k = 0; k < n && k < oc_numel(u); k++) d[k] = u->re[k];
    oc_unref(f);
  } else if (SCI_ISSTR(v) && oc_numel(v)) {
    char *s = sci_sget(v, 0), *p = s, *e;
    while (k < n && *p) {
      d[k] = strtod(p, &e);
      if (e == p) break;
      k++;
      p = e;
      while (*p == '|' || *p == ' ') p++;
    }
    free(s);
  }
  return k;
}
static OV *sci_rowv(int n, const double *d) { return gui_vecv(n, d); }

static void gui_unput(gui_obj *o, const char *name) {
  int i = gui_find(o, name);
  if (i < 0) return;
  oc_unref(o->pr[i].v);
  free(o->pr[i].name);
  o->pr[i] = o->pr[--o->npr];
}
static int gui_is_title(gui_obj *o) {
  OV *t = o->parent ? gui_get(o->parent, "Title") : NULL;
  return t && SCI_NUM(t) && oc_numel(t) == 1 && t->re[0] == o->h;
}
static oc_idx sci_tlany(OV *v, const char *name) { /* field of a tlist, any case */
  OV *h = oc_numel(v) ? v->cell[0] : NULL;
  oc_idx i;
  for (i = 1; h && SCI_ISSTR(h) && i < oc_numel(h) && i < oc_numel(v); i++) {
    char *s = sci_sget(h, i);
    int ok = gui_ieq(s, name);
    free(s);
    if (ok) return i;
  }
  return -1;
}
static OV *sci_colv(int n, const double *d) {
  OV *v = oc_alloc(OC_DOUBLE, n, 1);
  memcpy(v->re, d, sizeof(double) * (size_t)n);
  return v;
}
static int sci_is_uic(gui_obj *o) { return o->type == GT_UICONTROL || o->type == GT_UIPANEL || o->type == GT_UITABLE; }
static int sci_is_group(gui_obj *o) { return o->type == GT_HGGROUP && gui_get(o, "__s_members") != NULL; }
static int sci_is_label(gui_obj *o) { return o->type == GT_TEXT && gui_is(o, "__axlabel__", "on"); }
static const char *sci_htype(gui_obj *o) {
  switch (o->type) {
  case GT_FIGURE: return "Figure";
  case GT_AXES: return "Axes";
  case GT_LINE: return "Polyline";
  case GT_TEXT: return sci_is_label(o) ? "Label" : "Text";
  case GT_PATCH: return gui_get(o, "__s_rect") ? "Rectangle" : "Polyline";
  case GT_SURFACE: return "Plot3d";
  case GT_HGGROUP: return "Compound";
  case GT_IMAGE: return "Matplot";
  case GT_LEGEND: return "Legend";
  case GT_UIMENU: return "uimenu";
  default: return "uicontrol";
  }
}
static const char *sci_hname(const OV *v) { /* the type shown for a handle value */
  gui_obj *o = oc_numel(v) == 1 ? gui_from_handle(v->re[0]) : NULL;
  return o ? sci_htype(o) : "handle";
}

/* figure numbers are independent of the handle values: figure_id may change while handles stay valid */
static double sci_figid(gui_obj *f) {
  OV *v = sci_sget_priv(f, "figure_id");
  return v && oc_numel(v) ? v->re[0] : f->h - 1;
}
static gui_obj *sci_byid(double id) {
  gui_obj *r = gui_root();
  int k;
  for (k = 0; k < r->nkids; k++)
    if (r->kids[k]->alive && r->kids[k]->type == GT_FIGURE && r->kids[k] != sci_deffig && sci_figid(r->kids[k]) == id) return r->kids[k];
  return NULL;
}

/* ------------------------------------------------------------------ colours */
static const unsigned char sci_cmap0[32][3] = { /* 0..255 */
    {0, 0, 0}, {0, 0, 255}, {0, 255, 0}, {0, 255, 255}, {255, 0, 0}, {255, 0, 255}, {255, 255, 0}, {255, 255, 255},
    {0, 0, 144}, {0, 0, 176}, {0, 0, 208}, {135, 206, 255}, {0, 144, 0}, {0, 176, 0}, {0, 208, 0}, {0, 144, 144},
    {0, 176, 176}, {0, 208, 208}, {144, 0, 0}, {176, 0, 0}, {208, 0, 0}, {144, 0, 144}, {176, 0, 176}, {208, 0, 208},
    {128, 48, 0}, {160, 64, 0}, {192, 96, 0}, {255, 128, 128}, {255, 160, 160}, {255, 192, 192}, {255, 224, 224}, {255, 215, 0}};
static OV *sci_cmap(gui_obj *fig) { /* borrowed n x 3 colour table of the figure */
  static OV *def;
  OV *m = fig ? sci_sget_priv(fig, "cmap") : NULL;
  if (m) return m;
  if (sci_deffig && fig != sci_deffig && (m = sci_sget_priv(sci_deffig, "cmap")) != NULL) return m;
  if (!def) {
    int i, j;
    def = oc_alloc(OC_DOUBLE, 32, 3);
    for (i = 0; i < 32; i++)
      for (j = 0; j < 3; j++) def->re[j * 32 + i] = sci_cmap0[i][j] / 255.0;
  }
  return def;
}
static void sci_cidx(gui_obj *o, double idx, double *rgb) { /* colour number -> RGB */
  OV *m = sci_cmap(gui_figure_of(o));
  oc_idx n = m->r, k = (oc_idx)idx;
  if (idx == -1 || idx == -2 || n == 0) {
    rgb[0] = rgb[1] = rgb[2] = idx == -1 ? 0 : 1;
    return;
  }
  if (k < 1) k = 1;
  if (k > n) k = n;
  rgb[0] = m->re[k - 1];
  rgb[1] = m->re[n + k - 1];
  rgb[2] = m->re[2 * n + k - 1];
}
static double sci_cfind(gui_obj *fig, const double *rgb, int add) { /* RGB -> colour number */
  OV *m = sci_cmap(fig), *w;
  oc_idx i, j, n = m->r;
  for (i = 0; i < n; i++)
    if (fabs(m->re[i] - rgb[0]) < 1e-3 && fabs(m->re[n + i] - rgb[1]) < 1e-3 && fabs(m->re[2 * n + i] - rgb[2]) < 1e-3)
      return (double)i + 1;
  if (!add || !fig) return -1;
  w = oc_alloc(OC_DOUBLE, n + 1, 3);
  for (j = 0; j < 3; j++) {
    for (i = 0; i < n; i++) w->re[j * (n + 1) + i] = m->re[j * n + i];
    w->re[j * (n + 1) + n] = rgb[j];
  }
  sci_sput(fig, "cmap", w);
  return (double)n + 1;
}
static void sci_putcolor(gui_obj *o, const char *prop, double idx) {
  double c[3];
  sci_cidx(o, idx, c);
  gui_put(o, prop, gui_rgbv(c[0], c[1], c[2]));
  gui_dirty(o);
}
/* X11 colour names, RRGGBB */
static const struct { const char *n; unsigned rgb; } sci_names[] = {
    {"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aquamarine", 0x7FFFD4}, {"azure", 0xF0FFFF}, {"beige", 0xF5F5DC},
    {"bisque", 0xFFE4C4}, {"black", 0}, {"blanchedalmond", 0xFFEBCD}, {"blue", 0x0000FF}, {"blueviolet", 0x8A2BE2},
    {"brown", 0xA52A2A}, {"burlywood", 0xDEB887}, {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00}, {"chocolate", 0xD2691E},
    {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED}, {"cornsilk", 0xFFF8DC}, {"crimson", 0xDC143C}, {"cyan", 0x00FFFF},
    {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B}, {"darkgoldenrod", 0xB8860B}, {"darkgray", 0xA9A9A9}, {"darkgreen", 0x006400},
    {"darkgrey", 0xA9A9A9}, {"darkkhaki", 0xBDB76B}, {"darkmagenta", 0x8B008B}, {"darkolivegreen", 0x556B2F}, {"darkorange", 0xFF8C00},
    {"darkorchid", 0x9932CC}, {"darkred", 0x8B0000}, {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F}, {"darkslateblue", 0x483D8B},
    {"darkslategray", 0x2F4F4F}, {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3}, {"deeppink", 0xFF1493}, {"deepskyblue", 0x00BFFF},
    {"dimgray", 0x696969}, {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222}, {"floralwhite", 0xFFFAF0}, {"forestgreen", 0x228B22},
    {"gainsboro", 0xDCDCDC}, {"ghostwhite", 0xF8F8FF}, {"gold", 0xFFD700}, {"goldenrod", 0xDAA520}, {"gray", 0xBEBEBE},
    {"green", 0x00FF00}, {"greenyellow", 0xADFF2F}, {"grey", 0xBEBEBE}, {"honeydew", 0xF0FFF0}, {"hotpink", 0xFF69B4},
    {"indianred", 0xCD5C5C}, {"indigo", 0x4B0082}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA},
    {"lavenderblush", 0xFFF0F5}, {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD}, {"lightblue", 0xADD8E6}, {"lightcoral", 0xF08080},
    {"lightcyan", 0xE0FFFF}, {"lightgoldenrod", 0xEEDD82}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90}, {"lightgrey", 0xD3D3D3},
    {"lightpink", 0xFFB6C1}, {"lightsalmon", 0xFFA07A}, {"lightseagreen", 0x20B2AA}, {"lightskyblue", 0x87CEFA}, {"lightslateblue", 0x8470FF},
    {"lightslategray", 0x778899}, {"lightsteelblue", 0xB0C4DE}, {"lightyellow", 0xFFFFE0}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6},
    {"magenta", 0xFF00FF}, {"maroon", 0xB03060}, {"mediumaquamarine", 0x66CDAA}, {"mediumblue", 0x0000CD}, {"mediumorchid", 0xBA55D3},
    {"mediumpurple", 0x9370DB}, {"mediumseagreen", 0x3CB371}, {"mediumslateblue", 0x7B68EE}, {"mediumspringgreen", 0x00FA9A},
    {"mediumturquoise", 0x48D1CC}, {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970}, {"mintcream", 0xF5FFFA}, {"mistyrose", 0xFFE4E1},
    {"moccasin", 0xFFE4B5}, {"navajowhite", 0xFFDEAD}, {"navy", 0x000080}, {"navyblue", 0x000080}, {"oldlace", 0xFDF5E6},
    {"olive", 0x808000}, {"olivedrab", 0x6B8E23}, {"orange", 0xFFA500}, {"orangered", 0xFF4500}, {"orchid", 0xDA70D6},
    {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98}, {"paleturquoise", 0xAFEEEE}, {"palevioletred", 0xDB7093}, {"papayawhip", 0xFFEFD5},
    {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F}, {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD}, {"powderblue", 0xB0E0E6},
    {"purple", 0xA020F0}, {"red", 0xFF0000}, {"rosybrown", 0xBC8F8F}, {"royalblue", 0x4169E1}, {"saddlebrown", 0x8B4513},
    {"salmon", 0xFA8072}, {"sandybrown", 0xF4A460}, {"scilabblue", 0x000090}, {"seagreen", 0x2E8B57}, {"seashell", 0xFFF5EE},
    {"sienna", 0xA0522D}, {"silver", 0xC0C0C0}, {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD}, {"slategray", 0x708090},
    {"snow", 0xFFFAFA}, {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4}, {"tan", 0xD2B48C}, {"teal", 0x008080},
    {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347}, {"turquoise", 0x40E0D0}, {"violet", 0xEE82EE}, {"violetred", 0xD02090},
    {"wheat", 0xF5DEB3}, {"white", 0xFFFFFF}, {"whitesmoke", 0xF5F5F5}, {"yellow", 0xFFFF00}, {"yellowgreen", 0x9ACD32}};
static int sci_name2rgb(const char *s, double *c) { /* 0..255 */
  char b[64];
  size_t i, j = 0;
  for (i = 0; s[i] && j < 63; i++)
    if (s[i] != ' ') b[j++] = (char)tolower((unsigned char)s[i]);
  b[j] = 0;
  if (b[0] == '#' && j == 7) {
    unsigned v = (unsigned)strtoul(b + 1, NULL, 16);
    c[0] = v >> 16; c[1] = (v >> 8) & 255; c[2] = v & 255;
    return 1;
  }
  for (i = 0; i < sizeof sci_names / sizeof sci_names[0]; i++)
    if (!strcmp(sci_names[i].n, b)) {
      unsigned v = sci_names[i].rgb;
      c[0] = v >> 16; c[1] = (v >> 8) & 255; c[2] = v & 255;
      return 1;
    }
  return 0;
}

/* ------------------------------------------------------------------ properties that are only stored */
typedef struct { const char *name, *def; } sci_pdef; /* s: string, v: numbers, b: boolean, e: empty */
static const sci_pdef sci_p_fig[] = {
    {"viewport", "v:0 0"}, {"info_message", "s:"}, {"pixel_drawing_mode", "s:copy"}, {"anti_aliasing", "s:8x"},
    {"immediate_drawing", "s:on"}, {"rotation_style", "s:unary"}, {"event_handler", "s:"}, {"event_handler_enable", "s:off"},
    {"toolbar", "s:figure"}, {"toolbar_visible", "s:on"}, {"menubar", "s:figure"}, {"menubar_visible", "s:on"},
    {"infobar_visible", "s:on"}, {"dockable", "s:on"}, {"layout", "s:none"}, {"layout_options", "T:OptNoLayout"}, {"default_axes", "s:on"},
    {"icon", "s:"}, {"auto_resize", "s:on"}, {"pixmap", "s:off"}, {"grid", "e:"}, {"resizefcn", "s:"}, {"closerequestfcn", "s:"}, {NULL, NULL}};
static const sci_pdef sci_p_uic[] = {
    {"callback", "s:"}, {"constraints", "T:NoLayoutConstraint"}, {"margins", "v:0 0 0 0"}, {"relief", "s:default"}, {"icon", "s:"}, {"groupname", "s:"},
    {"verticalalignment", "s:middle"}, {"scrollable", "b:0"}, {"snaptoticks", "s:off"}, {"title_position", "s:top"}, {"title_scroll", "b:0"},
    {"data", "e:"}, {"debug", "s:off"}, {"layout", "s:none"}, {"layout_options", "e:"}, {"border", "e:"}, {"fontname", "s:Tahoma"},
    {"fontunits", "s:points"}, {"units", "s:pixels"}, {"string", "s:"}, {"tooltipstring", "s:"}, {"listboxtop", "v:1"}, {"handle_visible", "s:on"},
    {"accelerator", "s:"}, {NULL, NULL}};
static const sci_pdef sci_p_axes[] = {
    {"grid_position", "s:background"}, {"grid_thickness", "v:1 1"}, {"grid_style", "v:7 7"}, {"ticks_format", "S:3"},
    {"ticks_st", "e:"}, {"filled", "s:off"}, {"sub_ticks", "v:1 1"}, {"font_style", "v:6"}, {"font_size", "v:1"}, {"font_color", "v:-1"},
    {"fractional_font", "s:on"}, {"isoview", "s:off"}, {"cube_scaling", "s:off"}, {"view", "s:2d"}, {"tight_limits", "O:3"},
    {"zoom_box", "e:"}, {"margins", "v:0.125 0.125 0.125 0.125"}, {"auto_margins", "s:on"}, {"axes_bounds", "v:0 0 1 1"},
    {"auto_clear", "s:off"}, {"auto_scale", "s:on"}, {"auto_stretch", "s:on"}, {"hidden_axis_color", "v:4"}, {"hiddencolor", "v:4"},
    {"line_mode", "s:on"}, {"line_style", "v:1"}, {"thickness", "v:1"}, {"mark_mode", "s:off"}, {"mark_style", "v:0"},
    {"mark_size_unit", "s:tabulated"}, {"mark_size", "v:0"}, {"mark_foreground", "v:-1"}, {"mark_background", "v:-2"},
    {"foreground", "v:-1"}, {"background", "v:-2"}, {"arc_drawing_method", "s:lines"}, {"clip_state", "s:off"}, {"clip_box", "e:"},
    {"auto_ticks", "A:3"}, {"axes_reverse", "O:3"}, {"grid", "v:-1 -1"}, {"x_location", "s:bottom"}, {"y_location", "s:left"}, {NULL, NULL}};
static const sci_pdef sci_p_ent[] = { /* polylines, texts, labels, surfaces, compounds */
    {"datatips", "e:"}, {"datatip_display_mode", "s:always"}, {"display_function", "s:"}, {"display_function_data", "e:"},
    {"closed", "s:off"}, {"line_mode", "s:on"}, {"fill_mode", "s:off"}, {"line_style", "v:1"}, {"thickness", "v:1"},
    {"arrow_size_factor", "v:1"}, {"polyline_style", "v:1"}, {"interp_color_vector", "e:"}, {"interp_color_mode", "s:off"}, {"colors", "e:"},
    {"mark_mode", "s:off"}, {"mark_style", "v:0"}, {"mark_size_unit", "s:point"}, {"mark_size", "v:0"}, {"mark_foreground", "v:-1"},
    {"mark_background", "v:-2"}, {"mark_offset", "v:0"}, {"mark_stride", "v:1"}, {"x_shift", "e:"}, {"y_shift", "e:"}, {"z_shift", "e:"},
    {"bar_width", "v:0"}, {"clip_state", "s:clipgrf"}, {"clip_box", "e:"}, {"interpreter", "s:auto"}, {"foreground", "v:-1"},
    {"background", "v:-2"}, {"font_foreground", "v:-1"}, {"font_style", "v:6"}, {"font_size", "v:1"}, {"fractional_font", "s:on"},
    {"font_angle", "v:0"}, {"auto_position", "s:on"}, {"auto_rotation", "s:on"}, {"text_box", "v:0 0"}, {"text_box_mode", "s:off"},
    {"box", "s:off"}, {"alignment", "s:left"}, {"surface_mode", "s:on"}, {"surface_color", "e:"}, {"color_mode", "v:2"},
    {"color_flag", "v:0"}, {"hiddencolor", "v:4"}, {"links", "e:"}, {"legend_location", "s:in_upper_right"}, {NULL, NULL}};

static OV *sci_pdefault(const char *d) {
  int i, n;
  OV *v;
  switch (d[0]) {
  case 's': return sci_str(d + 2);
  case 'e': return oc_empty();
  case 'b': return oc_logical(d[2] == '1');
  case 'T':
    v = sci_list_new(1);
    v->sk = SK_TLIST;
    oc_set(&v->cell[0], sci_str(d + 2));
    return v;
  case 'S': case 'O': case 'A': /* n strings: "", "off", "on" */
    n = atoi(d + 2);
    v = sci_smat(1, n);
    for (i = 0; i < n; i++) sci_sset(v, i, d[0] == 'S' ? "" : d[0] == 'O' ? "off" : "on");
    return v;
  default: {
    double x[8];
    char *e;
    const char *p = d + 2;
    for (n = 0; n < 8; n++, p = e) {
      x[n] = strtod(p, &e);
      if (e == p) break;
    }
    return sci_rowv(n, x);
  }
  }
}
static const sci_pdef *sci_ptable(gui_obj *o) {
  return o->type == GT_FIGURE ? sci_p_fig : o->type == GT_AXES ? sci_p_axes : sci_is_uic(o) || o->type == GT_UIMENU ? sci_p_uic : sci_p_ent;
}
static const sci_pdef *sci_pfind(gui_obj *o, const char *n) {
  const sci_pdef *p = sci_ptable(o);
  for (; p->name; p++)
    if (!strcmp(p->name, n)) return p;
  return NULL;
}

/* ------------------------------------------------------------------ helpers of the mapped properties */
static void sci_set_cb(gui_obj *o, const char *prop, OV *v) { /* a callback text: string matrices are several lines */
  cr_buf b = {0};
  oc_idx i;
  cr_bputs(&b, "");
  if (SCI_ISSTR(v))
    for (i = 0; i < oc_numel(v); i++) {
      char *s = sci_sget(v, i);
      if (i) cr_bputc(&b, '\n');
      cr_bputs(&b, s);
      free(s);
    }
  else if (!SCI_EMPTY0(v)) {
    free(b.s);
    oc_error("Wrong type for 'Callback' property: String matrix expected.");
  }
  gui_put(o, prop, oc_str(b.s ? b.s : ""));
  if (o->type == GT_UIMENU) gui_put(o, "MenuSelectedFcn", oc_str(b.s ? b.s : ""));
  free(b.s);
}
static OV *sci_listitems(OV *v) { /* list items: a string matrix, or one string with | between the items; a row of strings */
  oc_idx i, n;
  OV *r;
  if (oc_numel(v) == 1) {
    char *s = sci_sget(v, 0), *p, *q;
    for (n = 1, p = s; *p; p++) n += *p == '|';
    r = sci_smat(1, n);
    for (i = 0, p = s; i < n; i++, p = q + 1) {
      q = strchr(p, '|');
      if (q) *q = 0;
      sci_sset(r, i, p);
      if (!q) break;
    }
    free(s);
    return r;
  }
  if (v->c == 4 && v->r >= 1 && v->cell[0]->cls == OC_CHAR) { /* [icon, text, background, foreground] */
    char *s = sci_sget(v, 0);
    int col = s[0] == '#';
    free(s);
    if (col) {
      r = sci_smat(1, v->r);
      for (i = 0; i < v->r; i++) oc_set(&r->cell[i], oc_ref(v->cell[v->r + i]));
      return r;
    }
  }
  n = oc_numel(v);
  r = sci_smat(1, n);
  for (i = 0; i < n; i++) oc_set(&r->cell[i], oc_ref(v->cell[i]));
  return r;
}
/* "$...$": the common part of LaTeX is turned into the TeX subset the renderer knows; NULL if s is no formula */
static char *sci_latex(const char *s) {
  static const char *const drop[] = {"mathrm", "mathbf", "mathit", "text", "left", "right", "displaystyle", "limits", "operatorname", "quad", "big", "Big", NULL};
  static const char *const fun[] = {"cos", "sin", "tan", "exp", "log", "ln", "lim", "max", "min", "cosh", "sinh", "tanh", "arctan", "arcsin", "arccos", "det", NULL};
  size_t n = strlen(s);
  cr_buf b = {0};
  const char *e;
  int brace = 0, frac = 0, depth = 0;
  if (n < 3 || s[0] != '$' || s[n - 1] != '$') return NULL;
  e = s + n;
  while (*s == '$') s++;
  while (e > s && e[-1] == '$') e--;
  cr_bputs(&b, "");
  while (s < e) {
    if (*s == '\\') {
      char w[32];
      int k = 0, i;
      const char *q = s + 1;
      while (q < e && isalpha((unsigned char)*q) && k < 31) w[k++] = *q++;
      w[k] = 0;
      if (!k) { /* \, \; \! are spaces, \{ and the like are characters */
        if (q < e && strchr(",;: ", *q)) cr_bputc(&b, ' ');
        else if (q < e && *q != '!') { cr_bputc(&b, '\\'); cr_bputc(&b, *q); }
        s = q + 1;
        continue;
      }
      s = q;
      if (!strcmp(w, "frac") && s < e && *s == '{') { /* \frac{a}{b} -> (a)/(b) */
        cr_bputc(&b, '(');
        s++;
        frac = depth + 1;
        continue;
      }
      for (i = 0; drop[i] && strcmp(drop[i], w); i++) {}
      if (drop[i]) continue;
      for (i = 0; fun[i] && strcmp(fun[i], w); i++) {}
      if (fun[i]) cr_bprintf(&b, "%s ", w);
      else {
        cr_bprintf(&b, "\\%s%s", w, brace ? "}" : "");
        brace = 0;
        if (s < e && *s == ' ') s++;
        else if (s < e && isalpha((unsigned char)*s)) cr_bputc(&b, ' ');
      }
      continue;
    }
    if ((*s == '^' || *s == '_') && s + 1 < e && s[1] == '\\') {
      cr_bputc(&b, *s++);
      cr_bputc(&b, '{');
      brace = 1;
      continue;
    }
    if (*s == '{') depth++;
    if (*s == '}') {
      if (frac == depth + 1) { /* end of the numerator or the denominator */
        cr_bputc(&b, ')');
        s++;
        if (s < e && *s == '{') {
          cr_bputs(&b, "/(");
          s++;
        } else
          frac = 0;
        continue;
      }
      depth--;
    }
    cr_bputc(&b, *s++);
  }
  return b.s;
}
static char *sci_plain(const char *s) { /* HTML and LaTeX/MathML texts are shown without their markup */
  char *r = oc_strdup(s), *w = r;
  size_t n = strlen(s);
  const char *p = s;
  if (n > 2 && s[0] == '<' && s[n - 1] == '>') {
    while (*p) {
      if (*p == '<') {
        const char *q = strchr(p, '>');
        if (!strncmp(p, "<br", 3) || !strncmp(p, "</h", 3) || !strncmp(p, "</p", 3)) *w++ = '\n';
        if (!q) break;
        p = q + 1;
      } else
        *w++ = *p++;
    }
    while (w > r && (w[-1] == '\n' || w[-1] == ' ')) w--;
    *w = 0;
    if (!r[0]) strcpy(r, s);
  }
  return r;
}
static void sci_table_set(gui_obj *o, OV *v) { /* first row and column of the string matrix are the headers */
  oc_idx r = v->r, c = v->c, i, j;
  OV *d, *cn, *rn, *ed;
  if (!SCI_ISSTR(v) || r < 1 || c < 1) return;
  d = oc_cell_new(r - 1, c - 1);
  cn = oc_cell_new(1, c - 1);
  rn = oc_cell_new(r - 1, 1);
  ed = oc_alloc(OC_LOGICAL, 1, c - 1);
  for (j = 1; j < c; j++) {
    oc_set(&cn->cell[j - 1], oc_ref(v->cell[j * r]));
    ed->re[j - 1] = 1;
    for (i = 1; i < r; i++) oc_set(&d->cell[(j - 1) * (r - 1) + i - 1], oc_ref(v->cell[j * r + i]));
  }
  for (i = 1; i < r; i++) oc_set(&rn->cell[i - 1], oc_ref(v->cell[i]));
  gui_set(o, "Data", d);
  gui_set(o, "ColumnName", cn);
  gui_set(o, "RowName", rn);
  gui_set(o, "ColumnEditable", ed);
  oc_unref(d);
  oc_unref(cn);
  oc_unref(rn);
  oc_unref(ed);
  sci_sput(o, "string", oc_ref(v));
}
static OV *sci_table_get(gui_obj *o) { /* the headers as given, the cells as edited */
  OV *s = sci_sget_priv(o, "string"), *d = gui_get(o, "Data"), *r;
  oc_idx i, j;
  if (!s) return oc_empty();
  r = oc_copy(s);
  if (d && d->cls == OC_CELL && d->r == s->r - 1 && d->c == s->c - 1)
    for (j = 0; j < d->c; j++)
      for (i = 0; i < d->r; i++) {
        OV *x = d->cell[j * d->r + i];
        if (x->cls == OC_CHAR) oc_set(&r->cell[(j + 1) * s->r + i + 1], oc_ref(x));
        else {
          char *t = oc_numel(x) ? sci_expr(x, 0, 0) : NULL;
          sci_sset(r, (j + 1) * s->r + i + 1, t ? t : "");
          free(t);
        }
      }
  return r;
}
static int sci_creating; /* the properties of a new control are being set: limits are checked at the end */
static void sci_slider_step(gui_obj *o) {
  OV *st = sci_sget_priv(o, "sliderstep");
  double mn = gui_num(o, "Min", 0), mx = gui_num(o, "Max", 1), v = gui_num(o, "Value", 0), s[2] = {0.01, 0.1};
  if (gui_style(o) != US_SLIDER || sci_creating) return;
  if (st && mx > mn) {
    double d[2];
    int n = sci_nums(st, d, 2);
    if (n > 0) s[0] = d[0] / (mx - mn);
    s[1] = n > 1 ? d[1] / (mx - mn) : 0.1;
    if (s[0] > 1) s[0] = 1;
    if (s[1] > 1) s[1] = 1;
  }
  gui_put(o, "SliderStep", sci_rowv(2, s));
  if (v < mn) gui_put(o, "Value", oc_scalar(mn));
  if (v > mx) gui_put(o, "Value", oc_scalar(mx));
}
static void sci_bgcolor(gui_obj *o, OV *v, const char *prop) {
  double c[3];
  int n = 0;
  if (sci_isstr1(v)) {
    char *s = sci_sget(v, 0);
    if (sci_name2rgb(s, c)) {
      c[0] /= 255; c[1] /= 255; c[2] /= 255;
      n = 3;
    }
    free(s);
  }
  if (!n) n = sci_nums(v, c, 3);
  if (n != 3) oc_error("Wrong size for '%s' property: 1 x 3 real vector expected.", prop);
  if (c[0] < 0) { /* [-1 -1 -1]: the look and feel's colour */
    int st = o->type == GT_UICONTROL ? gui_style(o) : -1;
    sci_sput(o, prop, oc_ref(v));
    c[0] = c[1] = c[2] = !strcmp(prop, "ForegroundColor") ? 0 : st == US_EDIT || st == US_LIST || st == US_POPUP ? 1 : 0.94;
  } else
    sci_sput(o, prop, sci_rowv(3, c));
  if (o->type == GT_UITABLE && !strcmp(prop, "BackgroundColor")) {
    OV *bg = oc_alloc(OC_DOUBLE, 2, 3);
    int k;
    for (k = 0; k < 6; k++) bg->re[k] = c[k / 2];
    gui_put(o, prop, bg);
  } else
    gui_put(o, prop, gui_rgbv(c[0], c[1], c[2]));
  gui_dirty(o);
}
/* outer window decorations, as in Scilab on Windows */
static void sci_deco(gui_obj *f, double *w, double *h) {
  int menu = !(sci_priv_is(f, "menubar", "none") || sci_priv_is(f, "menubar_visible", "off")),
      tool = !(sci_priv_is(f, "toolbar", "none") || sci_priv_is(f, "toolbar_visible", "off")), info = !sci_priv_is(f, "infobar_visible", "off");
  *w = 16;
  *h = 39 + (menu ? 23 : 0) + (tool ? 43 : 0) + (info ? 23 : 0);
}
static double sci_menu_h(gui_obj *f) { return gui_has_menubar(f) ? GUI_MENUBAR_H : 0; }
static void sci_fig_geom(gui_obj *f, double *x, double *y, double *w, double *h) { /* corner from the top left, drawing area */
  double p[4] = {200, 200, 610, 460};
  int sw = 1920, sh = 1080;
  if (gui_display == 1) gb_screen_size(&sw, &sh);
  gui_vec(f, "Position", p, 4);
  *w = p[2];
  *h = p[3] - sci_menu_h(f);
  *x = p[0];
  *y = sh - p[1] - p[3] - 31;
}
static void sci_fig_setgeom(gui_obj *f, double x, double y, double w, double h) {
  double p[4];
  int sw = 1920, sh = 1080;
  OV *v;
  if (gui_display == 1) gb_screen_size(&sw, &sh);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  h += sci_menu_h(f);
  p[0] = x;
  p[1] = sh - y - h - 31;
  p[2] = w;
  p[3] = h;
  v = sci_rowv(4, p);
  gui_set(f, "Position", v);
  oc_unref(v);
}
static double sci_fontpx(double s) { /* Scilab font size number -> pixels */
  static const double t[] = {8, 10, 12, 14, 18, 24};
  int k = (int)floor(s);
  if (s < 0) return 8;
  if (k >= 5) return 24 + (s - 5) * 6;
  return t[k] + (s - k) * (t[k + 1] - t[k]);
}
static void sci_axes_place(gui_obj *a) { /* axes_bounds and margins -> Position */
  double b[4] = {0, 0, 1, 1}, m[4] = {.125, .125, .125, .125}, p[4];
  OV *v;
  if ((v = sci_sget_priv(a, "axes_bounds")) != NULL) sci_nums(v, b, 4);
  if ((v = sci_sget_priv(a, "margins")) != NULL) sci_nums(v, m, 4);
  p[0] = b[0] + m[0] * b[2];
  p[2] = b[2] * (1 - m[0] - m[1]);
  p[3] = b[3] * (1 - m[2] - m[3]);
  p[1] = 1 - b[1] - b[3] + m[3] * b[3];
  if (p[2] < .001) p[2] = .001;
  if (p[3] < .001) p[3] = .001;
  gui_put(a, "__posset__", oc_str("on"));
  gui_put(a, "Position", sci_rowv(4, p));
  gui_dirty(a);
}
static OV *sci_ticks_tl(OV *loc, OV *lab) { /* consumes both */
  OV *t = sci_list_new(4), *h = sci_smat(1, 4), *in;
  oc_idx i;
  sci_sset(h, 0, "ticks");
  sci_sset(h, 1, "locations");
  sci_sset(h, 2, "labels");
  sci_sset(h, 3, "interpreters");
  t->sk = SK_TLIST;
  in = oc_numel(lab) ? sci_smat(oc_numel(lab), 1) : oc_empty();
  if (oc_numel(lab))
    for (i = 0; i < oc_numel(lab); i++) sci_sset(in, i, "auto");
  oc_set(&t->cell[0], h);
  oc_set(&t->cell[1], loc);
  oc_set(&t->cell[2], lab);
  oc_set(&t->cell[3], in);
  return t;
}
static const char *const sci_lstyles[] = {"-", "-", "--", "-.", "-.", ":", "--", ":", ":", "-.", "--"};
static const char *const sci_marks[] = {".", "+", "x", "*", "d", "d", "^", "v", "+", "o", "*", "s", ">", "<", "p"};

static gui_obj *sci_axes_of(gui_obj *f) { /* the current axes of a figure, NULL if none */
  OV *ca = gui_get(f, "CurrentAxes");
  gui_obj *a = ca && oc_numel(ca) == 1 ? gui_from_handle(ca->re[0]) : NULL;
  return a && a->alive && a->type == GT_AXES ? a : NULL;
}
static gui_obj *sci_new_axes(gui_obj *f, int isdefault) {
  gui_obj *a = gui_new_axes(f);
  static const double co[7][3] = {{0, 0, 1}, {0, .5, 0}, {1, 0, 0}, {0, .75, .75}, {.75, 0, .75}, {.75, .75, 0}, {.25, .25, .25}};
  OV *m = oc_alloc(OC_DOUBLE, 7, 3);
  int i;
  for (i = 0; i < 21; i++) m->re[i] = co[i % 7][i / 7];
  gui_put(a, "ColorOrder", m);
  gui_put(a, "FontUnits", oc_str("pixels"));
  gui_put(a, "FontSize", oc_scalar(sci_fontpx(1.5)));
  gui_put(a, "TitleFontWeight", oc_str("normal"));
  gui_put(a, "__labels__", oc_str("on"));
  for (i = 0; i < 4; i++) {
    static const char *const lb[] = {"Title", "XLabel", "YLabel", "ZLabel"};
    gui_obj *l = sci_hobj(gui_get(a, lb[i]), 0);
    gui_put(l, "FontSize", oc_scalar(sci_fontpx(i ? 2 : 3) * .75));
    gui_put(l, "FontWeight", oc_str("normal"));
    gui_put(l, "Interpreter", oc_str("none"));
    gui_put(l, "__fontsizeset__", oc_str("on"));
  }
  gui_put(a, "NextPlot", oc_str("add"));
  if (isdefault) { /* the axes every figure starts with: invisible until something is drawn */
    gui_put(a, "__s_default", oc_scalar(1));
    gui_put(a, "Visible", oc_str("off"));
  } else
    sci_axes_place(a);
  sci_entity = a->h;
  return a;
}
static gui_obj *sci_cur_figure(void);
static gui_obj *sci_cur_axes(void) {
  gui_obj *f = sci_cur_figure(), *a = sci_axes_of(f);
  return a ? a : sci_new_axes(f, 1);
}
static gui_obj *sci_member(double h) { gui_obj *o = gui_from_handle(h); return o && o->alive ? o : NULL; }

/* handles of the children, newest first; the lines of one plot command appear as one compound */
static OV *sci_children(gui_obj *o) {
  int k, n = 0;
  OV *r;
  double *h = (double *)oc_malloc(sizeof(double) * (size_t)(o->nkids + 1));
  if (sci_is_group(o)) {
    OV *m = gui_get(o, "__s_members");
    free(h);
    h = (double *)oc_malloc(sizeof(double) * (size_t)(oc_numel(m) + 1));
    for (k = (int)oc_numel(m) - 1; k >= 0; k--)
      if (sci_member(m->re[k])) h[n++] = m->re[k];
  } else
    for (k = o->nkids - 1; k >= 0; k--) {
      gui_obj *c = o->kids[k];
      if (!c->alive || sci_is_label(c) || gui_get(c, "__s_group")) continue;
      if (c->type == GT_FIGURE && gui_is(c, "HandleVisibility", "off")) continue;
      h[n++] = c->h;
    }
  if (!n) r = oc_empty();
  else {
    r = sci_hnew(n, 1);
    memcpy(r->re, h, sizeof(double) * (size_t)n);
  }
  free(h);
  return r;
}
static OV *sci_line_data(gui_obj *o) {
  OV *x = gui_get(o, "XData"), *y = gui_get(o, "YData"), *z = gui_get(o, "ZData"), *r;
  oc_idx n = y ? oc_numel(y) : 0, i;
  int d = z && oc_numel(z) == n && n ? 3 : 2;
  if (!n) return oc_empty();
  r = oc_alloc(OC_DOUBLE, n, d);
  for (i = 0; i < n; i++) {
    r->re[i] = x && oc_numel(x) == n ? x->re[i] : (double)i + 1;
    r->re[n + i] = y->re[i];
    if (d == 3) r->re[2 * n + i] = z->re[i];
  }
  return r;
}

/* ------------------------------------------------------------------ get */
static OV *sci_gstr(gui_obj *o, const char *prop) {
  OV *v = gui_get(o, prop);
  return v ? sci_from_oct(oc_ref(v)) : sci_str("");
}
static OV *sci_hget1(gui_obj *o, const char *name) { /* new reference, NULL if there is no such property */
  char n[64];
  double p[4], x, y, w, h, dw, dh;
  OV *v;
  const sci_pdef *pd;
  int uic = sci_is_uic(o);
  sci_lower(name, n, sizeof n);
  if (!strcmp(n, "type")) return sci_str(sci_htype(o));
  if (!strcmp(n, "parent")) {
    OV *g = gui_get(o, "__s_group");
    if (g) return sci_hov(sci_hobj(g, 0));
    return o->parent && o->parent->type != GT_ROOT ? sci_hov(o->parent) : oc_empty();
  }
  if (!strcmp(n, "children")) {
    if (o->type == GT_FIGURE && !sci_axes_of(o) && !sci_priv_is(o, "default_axes", "off") && o != sci_deffig) sci_new_axes(o, 1);
    return sci_children(o);
  }
  if (!strcmp(n, "visible")) return sci_onstr(!gui_is(o, o->type == GT_AXES ? "__hidden__" : "Visible", o->type == GT_AXES ? "on" : "off"));
  if (!strcmp(n, "tag")) return sci_gstr(o, "Tag");
  if (!strcmp(n, "user_data") || !strcmp(n, "userdata")) return oc_ref(gui_get(o, "UserData"));
  if (o->type == GT_FIGURE) {
    sci_fig_geom(o, &x, &y, &w, &h);
    sci_deco(o, &dw, &dh);
    p[0] = x; p[1] = y; p[2] = w; p[3] = h;
    if (!strcmp(n, "figure_position")) return sci_rowv(2, p);
    if (!strcmp(n, "axes_size")) return sci_rowv(2, p + 2);
    if (!strcmp(n, "position")) return sci_rowv(4, p);
    if (!strcmp(n, "figure_size")) {
      p[0] = w + dw;
      p[1] = h + dh;
      return sci_rowv(2, p);
    }
    if (!strcmp(n, "figure_name")) return (v = sci_sget_priv(o, "figure_name")) ? oc_ref(v) : sci_str("Graphic window number %d");
    if (!strcmp(n, "figure_id")) return oc_scalar(sci_figid(o));
    if (!strcmp(n, "color_map")) return oc_ref(sci_cmap(o));
    if (!strcmp(n, "background")) return (v = sci_sget_priv(o, "background")) ? oc_ref(v) : oc_scalar(-2);
    if (!strcmp(n, "backgroundcolor")) return oc_ref(gui_get(o, "Color"));
    if (!strcmp(n, "resize")) return sci_gstr(o, "Resize");
  } else if (o->type == GT_AXES) {
    static const char *const lb[] = {"title", "Title", "x_label", "XLabel", "y_label", "YLabel", "z_label", "ZLabel"};
    int k;
    for (k = 0; k < 8; k += 2)
      if (!strcmp(n, lb[k])) return sci_hov(sci_hobj(gui_get(o, lb[k + 1]), 0));
    if (!strcmp(n, "data_bounds")) {
      double l[3][2];
      int d = gui_axes_is3d(o) ? 3 : 2;
      for (k = 0; k < d; k++) gui_axis_lim(o, k, l[k]);
      v = oc_alloc(OC_DOUBLE, 2, d);
      for (k = 0; k < d; k++) {
        v->re[2 * k] = l[k][0];
        v->re[2 * k + 1] = l[k][1];
      }
      return v;
    }
    if (!strcmp(n, "axes_visible")) {
      int on = !gui_is(o, "Visible", "off");
      if ((v = sci_sget_priv(o, "axes_visible")) != NULL) return oc_ref(v);
      return sci_pdefault(on ? "A:3" : "O:3");
    }
    if (!strcmp(n, "box")) return sci_gstr(o, "Box");
    if (!strcmp(n, "log_flags")) {
      char f[4];
      f[0] = gui_is(o, "XScale", "log") ? 'l' : 'n';
      f[1] = gui_is(o, "YScale", "log") ? 'l' : 'n';
      f[2] = gui_is(o, "ZScale", "log") ? 'l' : 'n';
      f[3] = 0;
      return sci_str(f);
    }
    if (!strcmp(n, "rotation_angles")) {
      double az, el;
      if (!gui_axes_is3d(o)) { p[0] = 0; p[1] = 270; return sci_rowv(2, p); }
      gui_view_get(o, &az, &el);
      p[0] = 90 - el;
      p[1] = az - 90;
      return sci_rowv(2, p);
    }
    if (!strcmp(n, "view")) return sci_str(gui_axes_is3d(o) ? "3d" : "2d");
    if (!strcmp(n, "color_map")) return oc_empty();
    if (n[1] == '_' && !strcmp(n + 1, "_ticks") && n[0] >= 'x' && n[0] <= 'z') {
      char tk[8], tl[16];
      OV *l, *c, *lab, *loc;
      oc_idx i;
      snprintf(tk, sizeof tk, "%cTick", n[0] - 32);
      snprintf(tl, sizeof tl, "%cTickLabel", n[0] - 32);
      l = gui_get_value(o, tk);
      c = gui_get(o, tl);
      if (!oc_numel(l)) return sci_ticks_tl(l, oc_empty());
      loc = oc_reshape(l, oc_numel(l), 1);
      oc_unref(l);
      lab = sci_smat(oc_numel(loc), 1);
      for (i = 0; i < oc_numel(loc); i++) {
        if (c && c->cls == OC_CELL && i < oc_numel(c) && c->cell[i]->cls == OC_CHAR) oc_set(&lab->cell[i], oc_ref(c->cell[i]));
        else {
          char t[40];
          snprintf(t, sizeof t, "%.6g", loc->re[i]);
          sci_sset(lab, i, t);
        }
      }
      return sci_ticks_tl(loc, lab);
    }
  } else if (uic) {
    if (!strcmp(n, "unit")) strcpy(n, "units");
    if (!strcmp(n, "background")) strcpy(n, "backgroundcolor");
    if (!strcmp(n, "foreground")) strcpy(n, "foregroundcolor");
    if (!strcmp(n, "style")) return sci_str(o->type == GT_UIPANEL ? "frame" : o->type == GT_UITABLE ? "table" : gui_get(o, "__s_spinner") ? "spinner" : (v = gui_get(o, "Style")) != NULL ? oc_to_cstr(v) : "");
    if (!strcmp(n, "string") && o->type == GT_UITABLE) return sci_table_get(o);
    if (!strcmp(n, "string") && o->type == GT_UICONTROL) {
      if (gui_style(o) == US_EDIT || !(v = sci_sget_priv(o, "string"))) {
        v = gui_get(o, "String");
        if (gui_get(o, "__s_spinner")) return oc_empty();
        if (v && v->cls == OC_CELL) return sci_from_oct(oc_ref(v));
        {
          char *t = gui_string_all(o);
          OV *r;
          if (strchr(t, '\n')) {
            int m = gui_nstrings(o), i;
            r = sci_smat(m, 1);
            for (i = 0; i < m; i++) {
              char *q = gui_string_at(o, i);
              sci_sset(r, i, q);
              free(q);
            }
          } else
            r = sci_str(t);
          free(t);
          return r;
        }
      }
      return oc_ref(v);
    }
    if (!strcmp(n, "value") && o->type == GT_UICONTROL) {
      if (gui_get(o, "__s_spinner")) {
        char *t = gui_string_all(o);
        double d = strtod(t, NULL);
        free(t);
        return oc_scalar(d);
      }
      return oc_ref(gui_get(o, "Value"));
    }
    if (!strcmp(n, "position")) {
      gui_obj *f = gui_figure_of(o);
      if (f) sci_layout_figure(f);
      return oc_ref(gui_get(o, "Position"));
    }
    if (!strcmp(n, "backgroundcolor")) {
      if ((v = sci_sget_priv(o, "BackgroundColor")) != NULL) return oc_ref(v);
      p[0] = p[1] = p[2] = -1;
      return sci_rowv(3, p);
    }
    if (!strcmp(n, "foregroundcolor")) {
      if ((v = sci_sget_priv(o, "ForegroundColor")) != NULL) return oc_ref(v);
      p[0] = p[1] = p[2] = -1;
      return sci_rowv(3, p);
    }
    if (!strcmp(n, "callback_type")) {
      if ((v = sci_sget_priv(o, "callback_type")) != NULL) return oc_ref(v);
      v = gui_get(o, "Callback");
      return oc_scalar(v && oc_numel(v) ? 0 : -1);
    }
    if (!strcmp(n, "min") || !strcmp(n, "max")) return (v = gui_get(o, n[1] == 'i' ? "Min" : "Max")) ? oc_ref(v) : oc_scalar(n[1] == 'a');
    if (!strcmp(n, "sliderstep")) return (v = sci_sget_priv(o, "sliderstep")) ? oc_ref(v) : sci_pdefault("v:0.01 0.1");
    if (!strcmp(n, "fontsize")) return oc_ref(gui_get(o, "FontSize"));
    if (!strcmp(n, "fontweight")) return sci_gstr(o, "FontWeight");
    if (!strcmp(n, "fontangle")) return sci_gstr(o, "FontAngle");
    if (!strcmp(n, "horizontalalignment")) return gui_get(o, "HorizontalAlignment") ? sci_gstr(o, "HorizontalAlignment") : sci_str("center");
    if (!strcmp(n, "enable")) return gui_get(o, "Enable") ? sci_gstr(o, "Enable") : sci_str("on");
  } else if (o->type == GT_UIMENU) {
    if (!strcmp(n, "label")) return sci_gstr(o, "Label");
    if (!strcmp(n, "checked")) return sci_gstr(o, "Checked");
    if (!strcmp(n, "enable")) return sci_gstr(o, "Enable");
    if (!strcmp(n, "foregroundcolor")) return oc_ref(gui_get(o, "ForegroundColor"));
    if (!strcmp(n, "callback_type")) return (v = sci_sget_priv(o, "callback_type")) ? oc_ref(v) : oc_scalar(0);
  } else {
    if (!strcmp(n, "data")) {
      if (o->type == GT_LINE || o->type == GT_PATCH) return (v = sci_sget_priv(o, "data")) ? oc_ref(v) : sci_line_data(o);
      if (o->type == GT_TEXT) {
        v = oc_ref(gui_get(o, "Position"));
        if (oc_numel(v) == 3) {
          p[0] = v->re[0]; p[1] = v->re[1];
          oc_unref(v);
          v = sci_rowv(2, p);
        }
        return v;
      }
      if (o->type == GT_SURFACE) { /* tlist(["3d", "x", "y", "z"], x, y, z) */
        OV *t = sci_list_new(4), *hd = sci_smat(1, 4);
        sci_sset(hd, 0, "3d"); sci_sset(hd, 1, "x"); sci_sset(hd, 2, "y"); sci_sset(hd, 3, "z");
        t->sk = SK_TLIST;
        oc_set(&t->cell[0], hd);
        oc_set(&t->cell[1], oc_ref(gui_get(o, "XData")));
        oc_set(&t->cell[2], oc_ref(gui_get(o, "YData")));
        oc_set(&t->cell[3], oc_transpose(gui_get(o, "ZData"), 0));
        return t;
      }
    }
    if (o->type == GT_TEXT && !strcmp(n, "text")) return (v = sci_sget_priv(o, "text")) ? oc_ref(v) : sci_gstr(o, "String");
    if (o->type == GT_TEXT && !strcmp(n, "position")) return (v = sci_sget_priv(o, "position")) ? oc_ref(v) : sci_rowv(2, gui_get(o, "Position")->re);
    if (sci_is_label(o) && !strcmp(n, "font_size") && !sci_sget_priv(o, n)) return oc_scalar(gui_is_title(o) ? 3 : 2);
    if ((o->type == GT_LINE) && !strcmp(n, "foreground") && !sci_sget_priv(o, n)) {
      double c[3];
      if (gui_color(o, "Color", c)) return oc_scalar(sci_cfind(gui_figure_of(o), c, 1));
    }
    if ((o->type == GT_LINE) && !strcmp(n, "mark_mode") && !sci_sget_priv(o, n)) return sci_onstr(!gui_is(o, "Marker", "none"));
    if ((o->type == GT_LINE) && !strcmp(n, "line_mode") && !sci_sget_priv(o, n)) return sci_onstr(!gui_is(o, "LineStyle", "none"));
    if ((o->type == GT_LINE) && !strcmp(n, "line_style") && !sci_sget_priv(o, n))
      return oc_scalar(gui_is(o, "LineStyle", "--") ? 2 : gui_is(o, "LineStyle", "-.") ? 4 : gui_is(o, "LineStyle", ":") ? 5 : 1);
  }
  if ((v = sci_sget_priv(o, n)) != NULL) return oc_ref(v);
  if ((pd = sci_pfind(o, n)) != NULL) return sci_pdefault(pd->def);
  return NULL;
}

/* ------------------------------------------------------------------ set */
static void sci_fig_title(gui_obj *f) { /* figure_name with its %d replaced by the figure's number */
  OV *v = sci_sget_priv(f, "figure_name");
  char *s = v ? sci_sget(v, 0) : oc_strdup("Graphic window number %d"), *p = strstr(s, "%d");
  cr_buf b = {0};
  if (p) {
    *p = 0;
    cr_bprintf(&b, "%s%g%s", s, sci_figid(f), p + 2);
  } else
    cr_bputs(&b, s);
  gui_put(f, "NumberTitle", oc_str("off"));
  v = oc_str(b.s ? b.s : "");
  gui_set(f, "Name", v);
  oc_unref(v);
  free(b.s);
  free(s);
}
static void sci_setstr(gui_obj *o, const char *prop, const char *s) {
  OV *v = oc_str(s);
  gui_set(o, prop, v);
  oc_unref(v);
}
static void sci_group_each(gui_obj *g, const char *name, OV *v) {
  OV *m = oc_ref(gui_get(g, "__s_members"));
  oc_idx i;
  for (i = 0; i < oc_numel(m); i++) {
    gui_obj *c = sci_member(m->re[i]);
    if (c) sci_hset1(c, name, v);
  }
  oc_unref(m);
}
static void sci_uic_string(gui_obj *o, OV *v) {
  int st;
  if (o->type == GT_UITABLE) {
    sci_table_set(o, v);
    return;
  }
  if (o->type == GT_UIPANEL) {
    sci_sput(o, "string", oc_ref(v));
    return;
  }
  st = gui_style(o);
  if (SCI_EMPTY0(v)) {
    sci_sput(o, "string", oc_empty());
    sci_setstr(o, "String", "");
    if (st == US_LIST || st == US_POPUP) gui_put(o, "Value", oc_empty());
    return;
  }
  if (!SCI_ISSTR(v)) oc_error("Wrong type for 'String' property: string expected.");
  if (st == US_LIST || st == US_POPUP) {
    OV *it = sci_listitems(v), *c = oc_copy(it), *val = gui_get(o, "Value");
    oc_idx i, n = oc_numel(it);
    sci_sput(o, "string", it);
    c->sk = 0;
    gui_set(o, "String", c);
    oc_unref(c);
    for (i = 0; val && i < oc_numel(val); i++)
      if (val->re[i] > (double)n) {
        gui_put(o, "Value", oc_empty());
        break;
      }
    return;
  }
  if (oc_numel(v) != 1 && (st == US_PUSH || st == US_CHECK || st == US_RADIO || st == US_TOGGLE))
    oc_error("Wrong size for 'String' property: string expected.");
  sci_sput(o, "string", oc_ref(v));
  if (oc_numel(v) == 1) {
    char *s = sci_sget(v, 0), *t = sci_latex(s);
    gui_put(o, "__tex__", oc_str(t ? "on" : "off"));
    if (!t) t = sci_plain(s);
    sci_setstr(o, "String", t);
    free(t);
    free(s);
  } else {
    OV *c = oc_cell_new(oc_numel(v), 1);
    oc_idx i;
    for (i = 0; i < oc_numel(v); i++) oc_set(&c->cell[i], oc_ref(v->cell[i]));
    gui_set(o, "String", c);
    oc_unref(c);
  }
}
static void sci_border(gui_obj *o) { /* relief and border of a frame */
  OV *b = sci_sget_priv(o, "border");
  const char *t = "none";
  char title[256] = "";
  if (sci_priv_is(o, "relief", "groove") || sci_priv_is(o, "relief", "ridge")) t = "etchedin";
  else if (sci_priv_is(o, "relief", "raised")) t = "beveledout";
  else if (sci_priv_is(o, "relief", "sunken")) t = "beveledin";
  else if (sci_priv_is(o, "relief", "solid")) t = "line";
  if (b && SCI_ISTL(b)) {
    const char *ty = sci_tltype(b);
    oc_idx k;
    if (!strcmp(ty, "TitledBorder")) {
      t = "etchedin";
      k = sci_tlany(b, "title");
      if (k > 0 && sci_isstr1(b->cell[k])) {
        char *s = sci_sget(b->cell[k], 0);
        snprintf(title, sizeof title, "%s", s);
        free(s);
      }
    } else if (!strcmp(ty, "LineBorder")) {
      t = "line";
      k = sci_tlany(b, "color");
      if (k > 0 && sci_isstr1(b->cell[k])) {
        double c[3];
        char *s = sci_sget(b->cell[k], 0);
        if (sci_name2rgb(s, c)) gui_put(o, "HighlightColor", gui_rgbv(c[0] / 255, c[1] / 255, c[2] / 255));
        free(s);
      }
      k = sci_tlany(b, "thickness");
      if (k > 0 && SCI_NUM(b->cell[k]) && oc_numel(b->cell[k])) gui_put(o, "BorderWidth", oc_scalar(b->cell[k]->re[0]));
    } else if (strstr(ty, "Raised")) t = "beveledout";
    else if (strstr(ty, "Lowered")) t = "beveledin";
    else if (strstr(ty, "Etched")) t = "etchedin";
  }
  gui_put(o, "BorderType", oc_str(t));
  gui_put(o, "Title", oc_str(title));
  gui_dirty(o);
}
static void sci_hset1(gui_obj *o, const char *name, OV *v) {
  char n[64];
  double d[8], x, y, w, h, dw, dh;
  int k, uic = sci_is_uic(o);
  gui_obj *fig = gui_figure_of(o);
  sci_lower(name, n, sizeof n);
  if (sci_is_group(o) && strcmp(n, "tag") && strcmp(n, "user_data")) {
    sci_group_each(o, name, v);
    return;
  }
  gui_dirty(o);
  if (!strcmp(n, "tag")) { gui_put(o, "Tag", sci_to_oct(v)); return; }
  if (!strcmp(n, "user_data") || !strcmp(n, "userdata")) { gui_put(o, "UserData", oc_ref(v)); return; }
  if (!strcmp(n, "visible")) {
    if (o->type == GT_AXES) gui_put(o, "__hidden__", oc_str(sci_onoff(v) ? "off" : "on"));
    else sci_setstr(o, "Visible", sci_onoff(v) ? "on" : "off");
    return;
  }
  if (!strcmp(n, "parent")) {
    if (v->sk != SK_HANDLE) oc_error("Wrong type for 'Parent' property: handle expected.");
    gui_reparent(o, sci_hobj(v, 0));
    return;
  }
  if (!strcmp(n, "type") || !strcmp(n, "children")) oc_error("This object has no %s property.", n);
  if (o->type == GT_FIGURE) {
    sci_fig_geom(o, &x, &y, &w, &h);
    if (!strcmp(n, "position")) {
      if (sci_nums(v, d, 4) == 4) sci_fig_setgeom(o, d[0], d[1], d[2], d[3]);
      return;
    }
    if (!strcmp(n, "figure_position")) {
      if (sci_nums(v, d, 2) == 2) sci_fig_setgeom(o, d[0], d[1], w, h);
      return;
    }
    if (!strcmp(n, "axes_size")) {
      if (sci_nums(v, d, 2) == 2) sci_fig_setgeom(o, x, y, d[0], d[1]);
      return;
    }
    if (!strcmp(n, "figure_size")) {
      sci_deco(o, &dw, &dh);
      if (sci_nums(v, d, 2) == 2) sci_fig_setgeom(o, x, y, d[0] - dw, d[1] - dh);
      return;
    }
    if (!strcmp(n, "figure_name")) {
      if (!sci_isstr1(v)) oc_error("Wrong type for 'figure_name' property: String expected.");
      sci_sput(o, n, oc_ref(v));
      sci_fig_title(o);
      return;
    }
    if (!strcmp(n, "figure_id")) {
      if (sci_nums(v, d, 1) == 1 && !sci_byid(d[0])) sci_sput(o, n, oc_scalar(d[0]));
      sci_fig_title(o);
      return;
    }
    if (!strcmp(n, "color_map")) {
      if (!SCI_NUM(v) || v->c != 3) oc_error("Wrong size for 'color_map' property: N x 3 matrix expected.");
      sci_sput(o, "cmap", oc_ref(v));
      gui_put(o, "Colormap", oc_ref(v));
      if (sci_sget_priv(o, "background") && sci_nums(sci_sget_priv(o, "background"), d, 1)) sci_putcolor(o, "Color", d[0]);
      return;
    }
    if (!strcmp(n, "background")) {
      k = sci_nums(v, d, 3);
      if (k == 1) {
        sci_sput(o, n, oc_ref(v));
        sci_putcolor(o, "Color", d[0]);
      } else if (k == 3)
        gui_put(o, "Color", gui_rgbv(d[0], d[1], d[2]));
      return;
    }
    if (!strcmp(n, "backgroundcolor")) {
      sci_bgcolor(o, v, "BackgroundColor");
      gui_put(o, "Color", oc_ref(gui_get(o, "BackgroundColor")));
      return;
    }
    if (!strcmp(n, "resize")) { sci_setstr(o, "Resize", sci_onoff(v) ? "on" : "off"); return; }
    if (!strcmp(n, "resizefcn")) { sci_sput(o, n, oc_ref(v)); sci_set_cb(o, "SizeChangedFcn", v); return; }
    if (!strcmp(n, "closerequestfcn")) {
      sci_sput(o, n, oc_ref(v));
      sci_set_cb(o, "CloseRequestFcn", v);
      return;
    }
    if (!strcmp(n, "unit") || !strcmp(n, "units")) return;
  } else if (o->type == GT_AXES) {
    if (!strcmp(n, "data_bounds")) {
      static const char *const lm[] = {"XLim", "YLim", "ZLim"};
      OV *u;
      gui_unput(o, "__s_frozen");
      if (!SCI_NUM(v)) oc_error("Wrong type for 'data_bounds' property: Real matrix expected.");
      if (oc_numel(v) == 0) {
        for (k = 0; k < 3; k++) {
          char m[16];
          snprintf(m, sizeof m, "%sMode", lm[k]);
          gui_put(o, m, oc_str("auto"));
        }
        return;
      }
      u = v->r == 2 ? oc_ref(v) : oc_reshape(v, 2, oc_numel(v) / 2);
      if (oc_numel(v) != 4 && oc_numel(v) != 6) oc_error("Wrong size for 'data_bounds' property: 2 x 2 or 2 x 3 matrix expected.");
      for (k = 0; k < u->c; k++) {
        double a = u->re[2 * k], b = u->re[2 * k + 1];
        OV *l;
        if (b <= a) b = a + 1;
        d[0] = a;
        d[1] = b;
        l = sci_rowv(2, d);
        gui_set(o, lm[k], l);
        oc_unref(l);
      }
      oc_unref(u);
      return;
    }
    if (!strcmp(n, "axes_visible")) {
      int on = 0;
      if (SCI_ISSTR(v)) {
        OV *s = sci_smat(1, 3);
        for (k = 0; k < 3; k++) {
          OV *e = v->cell[oc_numel(v) == 1 ? 0 : k < oc_numel(v) ? k : oc_numel(v) - 1];
          int one = sci_onoff(e);
          sci_sset(s, k, one ? "on" : "off");
          if (k < 2) on |= one;
        }
        sci_sput(o, n, s);
      }
      gui_unput(o, "__s_default");
      gui_put(o, "Visible", oc_str(on ? "on" : "off"));
      return;
    }
    if (!strcmp(n, "box")) { gui_put(o, "Box", oc_str(sci_onoff(v) ? "on" : "off")); return; }
    if (!strcmp(n, "axes_bounds") || !strcmp(n, "margins")) {
      sci_sput(o, n, oc_ref(v));
      sci_axes_place(o);
      return;
    }
    if (!strcmp(n, "grid")) {
      int m = sci_nums(v, d, 3);
      sci_sput(o, n, oc_ref(v));
      gui_put(o, "XGrid", oc_str(m > 0 && d[0] >= 0 ? "on" : "off"));
      gui_put(o, "YGrid", oc_str((m > 1 ? d[1] : m ? d[0] : -1) >= 0 ? "on" : "off"));
      gui_put(o, "ZGrid", oc_str((m > 2 ? d[2] : m ? d[0] : -1) >= 0 ? "on" : "off"));
      if (m > 0 && d[0] >= 0) sci_putcolor(o, "GridColor", d[0]);
      return;
    }
    if (!strcmp(n, "isoview")) {
      sci_sput(o, n, sci_onstr(sci_onoff(v)));
      gui_put(o, "DataAspectRatio", sci_pdefault("v:1 1 1"));
      gui_put(o, "DataAspectRatioMode", oc_str(sci_onoff(v) ? "manual" : "auto"));
      return;
    }
    if (!strcmp(n, "log_flags")) {
      char *f = sci_isstr1(v) ? sci_sget(v, 0) : oc_strdup("");
      size_t m = strlen(f);
      gui_put(o, "XScale", oc_str(m > 0 && f[0] == 'l' ? "log" : "linear"));
      gui_put(o, "YScale", oc_str(m > 1 && f[1] == 'l' ? "log" : "linear"));
      gui_put(o, "ZScale", oc_str(m > 2 && f[2] == 'l' ? "log" : "linear"));
      free(f);
      return;
    }
    if (!strcmp(n, "axes_reverse")) {
      static const char *const dr[] = {"XDir", "YDir", "ZDir"};
      sci_sput(o, n, oc_ref(v));
      if (SCI_ISSTR(v))
        for (k = 0; k < 3; k++) gui_put(o, dr[k], oc_str(sci_onoff(v->cell[oc_numel(v) == 1 ? 0 : k < oc_numel(v) ? k : oc_numel(v) - 1]) ? "reverse" : "normal"));
      return;
    }
    if (!strcmp(n, "x_location")) { sci_sput(o, n, oc_ref(v)); gui_put(o, "XAxisLocation", oc_str(sci_ovstr_is(v, "top") ? "top" : sci_ovstr_is(v, "bottom") ? "bottom" : "origin")); return; }
    if (!strcmp(n, "y_location")) { sci_sput(o, n, oc_ref(v)); gui_put(o, "YAxisLocation", oc_str(sci_ovstr_is(v, "right") ? "right" : sci_ovstr_is(v, "left") ? "left" : "origin")); return; }
    if (!strcmp(n, "rotation_angles")) {
      if (sci_nums(v, d, 2) == 2) {
        d[2] = d[1] + 90;
        d[3] = 90 - d[0];
        gui_put(o, "View", sci_rowv(2, d + 2));
      }
      return;
    }
    if (!strcmp(n, "view")) { if (sci_ovstr_is(v, "2d")) gui_put(o, "View", sci_pdefault("v:0 90")); return; }
    if (n[1] == '_' && !strcmp(n + 1, "_ticks") && n[0] >= 'x' && n[0] <= 'z') {
      char p[24];
      oc_idx a, b, i;
      if (!SCI_ISTL(v) || (a = sci_tlfield(v, "locations")) < 0 || (b = sci_tlfield(v, "labels")) < 0) oc_error("Wrong type for '%s' property: Typed list expected.", n);
      snprintf(p, sizeof p, "%cTick", n[0] - 32);
      gui_set(o, p, v->cell[a]);
      if (SCI_ISSTR(v->cell[b])) {
        OV *c = oc_cell_new(oc_numel(v->cell[b]), 1);
        for (i = 0; i < oc_numel(c); i++) oc_set(&c->cell[i], oc_ref(v->cell[b]->cell[i]));
        snprintf(p, sizeof p, "%cTickLabel", n[0] - 32);
        gui_set(o, p, c);
        oc_unref(c);
      }
      return;
    }
    if (!strcmp(n, "auto_ticks")) {
      static const char *const tm[] = {"XTickMode", "YTickMode", "ZTickMode", "XTickLabelMode", "YTickLabelMode", "ZTickLabelMode"};
      sci_sput(o, n, oc_ref(v));
      if (SCI_ISSTR(v))
        for (k = 0; k < 3; k++)
          if (sci_onoff(v->cell[oc_numel(v) == 1 ? 0 : k < oc_numel(v) ? k : oc_numel(v) - 1])) {
            gui_put(o, tm[k], oc_str("auto"));
            gui_put(o, tm[k + 3], oc_str("auto"));
          }
      return;
    }
    if (!strcmp(n, "background") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); sci_putcolor(o, "Color", d[0]); return; }
    if ((!strcmp(n, "foreground") || !strcmp(n, "font_color")) && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      sci_putcolor(o, "XColor", d[0]);
      sci_putcolor(o, "YColor", d[0]);
      sci_putcolor(o, "ZColor", d[0]);
      return;
    }
    if (!strcmp(n, "font_size") && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      gui_put(o, "FontUnits", oc_str("pixels"));
      gui_put(o, "FontSize", oc_scalar(sci_fontpx(d[0])));
      return;
    }
    if (!strcmp(n, "thickness") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); gui_put(o, "LineWidth", oc_scalar(d[0] * 0.75)); return; }
    if (!strcmp(n, "title") || !strcmp(n, "x_label") || !strcmp(n, "y_label") || !strcmp(n, "z_label")) {
      if (SCI_ISSTR(v)) {
        OV *l = sci_hget1(o, n);
        sci_hset1(sci_hobj(l, 0), "text", v);
        oc_unref(l);
      }
      return;
    }
  } else if (uic) {
    if (!strcmp(n, "unit")) strcpy(n, "units");
    if (!strcmp(n, "background")) strcpy(n, "backgroundcolor");
    if (!strcmp(n, "foreground")) strcpy(n, "foregroundcolor");
    if (!strcmp(n, "position")) {
      if (sci_nums(v, d, 4) != 4) oc_error("Wrong size for 'Position' property: 1 x 4 real vector expected.");
      gui_put(o, "Position", sci_rowv(4, d));
      return;
    }
    if (!strcmp(n, "units")) {
      sci_sput(o, n, oc_ref(v));
      gui_put(o, "Units", oc_str(sci_ovstr_is(v, "normalized") ? "normalized" : "pixels"));
      return;
    }
    if (!strcmp(n, "string")) { sci_uic_string(o, v); return; }
    if (!strcmp(n, "style")) {
      if (o->type == GT_UICONTROL && !sci_ovstr_is(v, "frame") && !sci_ovstr_is(v, "table")) sci_setstr(o, "Style", sci_ovstr_is(v, "spinner") ? "edit" : oc_to_cstr(v->cell[0]));
      return;
    }
    if (!strcmp(n, "backgroundcolor")) { sci_bgcolor(o, v, "BackgroundColor"); return; }
    if (!strcmp(n, "foregroundcolor")) { sci_bgcolor(o, v, "ForegroundColor"); return; }
    if (!strcmp(n, "callback")) {
      sci_sput(o, n, oc_ref(v));
      sci_set_cb(o, o->type == GT_UITABLE ? "CellEditCallback" : "Callback", v);
      return;
    }
    if (!strcmp(n, "callback_type")) { sci_sput(o, n, oc_ref(v)); return; }
    if (!strcmp(n, "value")) {
      if (gui_get(o, "__s_spinner") && sci_nums(v, d, 1)) {
        char t[40];
        d[1] = gui_num(o, "Min", 0);
        d[2] = gui_num(o, "Max", 1);
        if (d[2] > d[1]) d[0] = d[0] < d[1] ? d[1] : d[0] > d[2] ? d[2] : d[0];
        snprintf(t, sizeof t, "%g", d[0]);
        sci_setstr(o, "String", t);
        return;
      }
      if (o->type == GT_UICONTROL) {
        if (sci_isstr1(v)) { sci_nums(v, d, 1); gui_put(o, "Value", oc_scalar(d[0])); }
        else if (SCI_NUM(v)) {
          OV *f = v->cls == OC_DOUBLE ? oc_ref(v) : sci_todouble(v);
          gui_set(o, "Value", f);
          oc_unref(f);
        }
      } else
        sci_sput(o, n, oc_ref(v));
      return;
    }
    if (!strcmp(n, "min") || !strcmp(n, "max")) {
      if (sci_nums(v, d, 1) == 1) gui_put(o, n[1] == 'i' ? "Min" : "Max", oc_scalar(d[0]));
      if (o->type == GT_UICONTROL) sci_slider_step(o);
      return;
    }
    if (!strcmp(n, "sliderstep")) { sci_sput(o, n, oc_ref(v)); if (o->type == GT_UICONTROL) sci_slider_step(o); return; }
    if (!strcmp(n, "fontsize")) { if (sci_nums(v, d, 1)) gui_put(o, "FontSize", oc_scalar(d[0])); return; }
    if (!strcmp(n, "fontweight")) { if (sci_isstr1(v)) gui_put(o, "FontWeight", oc_ref(v->cell[0])); return; }
    if (!strcmp(n, "fontangle")) { if (sci_isstr1(v)) gui_put(o, "FontAngle", oc_ref(v->cell[0])); return; }
    if (!strcmp(n, "fontname")) { sci_sput(o, n, oc_ref(v)); if (sci_isstr1(v)) gui_put(o, "FontName", oc_ref(v->cell[0])); return; }
    if (!strcmp(n, "horizontalalignment")) { if (sci_isstr1(v)) gui_put(o, "HorizontalAlignment", oc_ref(v->cell[0])); return; }
    if (!strcmp(n, "enable")) { gui_put(o, "Enable", oc_str(sci_onoff(v) ? "on" : "off")); return; }
    if (!strcmp(n, "tooltipstring")) {
      sci_sput(o, n, oc_ref(v));
      if (SCI_ISSTR(v) && oc_numel(v)) gui_put(o, "TooltipString", oc_ref(v->cell[0]));
      return;
    }
    if (!strcmp(n, "verticalalignment")) { sci_sput(o, n, oc_ref(v)); gui_put(o, "__valign__", oc_str(sci_ovstr_is(v, "middle") ? "middle" : "top")); return; }
    if (!strcmp(n, "listboxtop")) { sci_sput(o, n, oc_ref(v)); if (sci_nums(v, d, 1) && d[0] >= 1) o->ltop = (int)d[0] - 1; return; }
    if (!strcmp(n, "relief") || !strcmp(n, "border")) {
      sci_sput(o, n, oc_ref(v));
      if (o->type == GT_UIPANEL) sci_border(o);
      return;
    }
  } else if (o->type == GT_UIMENU) {
    if (!strcmp(n, "label")) { OV *t = sci_to_oct(v); gui_set(o, "Label", t); oc_unref(t); return; }
    if (!strcmp(n, "checked")) { gui_put(o, "Checked", oc_str(sci_onoff(v) ? "on" : "off")); sci_sput(o, "checkable", oc_scalar(1)); return; }
    if (!strcmp(n, "enable")) { gui_put(o, "Enable", oc_str(sci_onoff(v) ? "on" : "off")); return; }
    if (!strcmp(n, "callback")) { sci_sput(o, n, oc_ref(v)); sci_set_cb(o, "Callback", v); return; }
    if (!strcmp(n, "callback_type")) { sci_sput(o, n, oc_ref(v)); return; }
    if (!strcmp(n, "foregroundcolor")) { if (sci_nums(v, d, 3) == 3 && d[0] >= 0) gui_put(o, "ForegroundColor", sci_rowv(3, d)); return; }
  } else {
    int line = o->type == GT_LINE;
    if (o->type == GT_PATCH && gui_get(o, "__s_rect") && !strcmp(n, "data")) { /* [x, y, width, height] from the upper-left corner */
      double q[4];
      if (sci_nums(v, d, 4) != 4) oc_error("Wrong size for 'data' property: 4 elements expected.");
      sci_sput(o, n, oc_ref(v));
      q[0] = q[3] = d[0]; q[1] = q[2] = d[0] + d[2];
      gui_put(o, "XData", sci_colv(4, q));
      q[0] = q[1] = d[1]; q[2] = q[3] = d[1] - d[3];
      gui_put(o, "YData", sci_colv(4, q));
      return;
    }
    if (o->type == GT_PATCH && (!strcmp(n, "fill_mode") || !strcmp(n, "background"))) {
      OV *b;
      sci_sput(o, n, !strcmp(n, "fill_mode") ? sci_onstr(sci_onoff(v)) : oc_ref(v));
      b = sci_sget_priv(o, "background");
      if (sci_priv_is(o, "fill_mode", "off")) gui_put(o, "FaceColor", oc_str("none"));
      else sci_putcolor(o, "FaceColor", b && sci_nums(b, d, 1) ? d[0] : -1);
      return;
    }
    if (!strcmp(n, "data") && (line || o->type == GT_PATCH) && SCI_NUM(v) && v->c >= 2) {
      oc_idx m = v->r;
      static const char *const xd[] = {"XData", "YData", "ZData"};
      for (k = 0; k < v->c && k < 3; k++) {
        gui_put(o, xd[k], line ? sci_rowv((int)m, v->re + k * m) : sci_colv((int)m, v->re + k * m));
      }
      return;
    }
    if (o->type == GT_TEXT) {
      if (!strcmp(n, "text")) {
        OV *t;
        sci_sput(o, n, oc_ref(v));
        if (sci_isstr1(v)) {
          char *s = sci_sget(v, 0), *q = sci_latex(s);
          if (q) {
            t = oc_str(q);
            free(q);
            gui_put(o, "Interpreter", oc_str("tex"));
          } else {
            t = oc_str(s);
            gui_put(o, "Interpreter", oc_str("none"));
          }
          free(s);
        } else if (SCI_ISSTR(v)) { /* rows are lines */
          oc_idx i, j;
          t = oc_cell_new(v->r, 1);
          for (i = 0; i < v->r; i++) {
            cr_buf b = {0};
            cr_bputs(&b, "");
            for (j = 0; j < v->c; j++) {
              char *s = sci_sget(v, j * v->r + i);
              cr_bprintf(&b, "%s%s", j ? "  " : "", s);
              free(s);
            }
            oc_set(&t->cell[i], oc_str(b.s));
            free(b.s);
          }
        } else
          t = oc_str("");
        gui_set(o, "String", t);
        oc_unref(t);
        return;
      }
      if (!strcmp(n, "font_size") && sci_nums(v, d, 1)) {
        sci_sput(o, n, oc_ref(v));
        gui_put(o, "FontUnits", oc_str("points"));
        gui_put(o, "FontSize", oc_scalar(sci_fontpx(d[0]) * .75));
        gui_put(o, "__fontsizeset__", oc_str("on"));
        return;
      }
      if ((!strcmp(n, "font_foreground") || !strcmp(n, "font_color")) && sci_nums(v, d, 1)) { sci_sput(o, "font_foreground", oc_ref(v)); sci_putcolor(o, "Color", d[0]); return; }
      if (!strcmp(n, "font_angle") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); if (!sci_is_label(o)) gui_put(o, "Rotation", oc_scalar(-d[0])); return; }
      if ((!strcmp(n, "data") || !strcmp(n, "position")) && sci_nums(v, d, 3) >= 2) {
        if (sci_is_label(o)) { sci_sput(o, n, oc_ref(v)); return; }
        if (oc_numel(v) < 3) d[2] = 0;
        gui_put(o, "Position", sci_rowv(3, d));
        return;
      }
      if (!strcmp(n, "box")) { sci_sput(o, n, oc_ref(v)); gui_put(o, "EdgeColor", sci_onoff(v) ? gui_rgbv(0, 0, 0) : oc_str("none")); return; }
    }
    if (!strcmp(n, "foreground") && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      sci_putcolor(o, line || o->type == GT_TEXT ? "Color" : "EdgeColor", d[0]);
      return;
    }
    if (!strcmp(n, "background") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); if (o->type == GT_PATCH) sci_putcolor(o, "FaceColor", d[0]); return; }
    if (!strcmp(n, "thickness") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); gui_put(o, "LineWidth", oc_scalar(d[0] * 0.75)); return; }
    if (!strcmp(n, "line_style") && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      gui_put(o, "LineStyle", oc_str(sci_lstyles[d[0] >= 1 && d[0] <= 10 ? (int)d[0] : 1]));
      return;
    }
    if (!strcmp(n, "line_mode")) {
      int st = 1;
      sci_sput(o, n, sci_onstr(sci_onoff(v)));
      if (sci_sget_priv(o, "line_style") && sci_nums(sci_sget_priv(o, "line_style"), d, 1)) st = (int)d[0];
      gui_put(o, "LineStyle", oc_str(!sci_onoff(v) ? "none" : sci_lstyles[st >= 1 && st <= 10 ? st : 1]));
      return;
    }
    if (line && (!strcmp(n, "mark_mode") || !strcmp(n, "mark_style"))) {
      double ms = 0;
      int on;
      if (!strcmp(n, "mark_style")) { sci_sput(o, n, oc_ref(v)); sci_sput(o, "mark_mode", sci_str("on")); on = 1; }
      else { on = sci_onoff(v); sci_sput(o, n, sci_onstr(on)); }
      if (sci_sget_priv(o, "mark_style")) sci_nums(sci_sget_priv(o, "mark_style"), &ms, 1);
      gui_put(o, "Marker", oc_str(!on ? "none" : sci_marks[ms >= 0 && ms <= 14 ? (int)ms : 0]));
      return;
    }
    if (line && !strcmp(n, "mark_size") && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      gui_put(o, "MarkerSize", oc_scalar(sci_priv_is(o, "mark_size_unit", "tabulated") ? sci_fontpx(d[0]) * .75 : d[0] > 0 ? d[0] : 4));
      return;
    }
    if (line && !strcmp(n, "mark_foreground") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); sci_putcolor(o, "MarkerEdgeColor", d[0]); return; }
    if (line && !strcmp(n, "mark_background") && sci_nums(v, d, 1)) { sci_sput(o, n, oc_ref(v)); if (d[0] > 0) sci_putcolor(o, "MarkerFaceColor", d[0]); return; }
    if (o->type == GT_SURFACE && !strcmp(n, "color_mode") && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      if (d[0] == 0) gui_put(o, "FaceColor", oc_str("none"));
      else sci_putcolor(o, "FaceColor", fabs(d[0]));
      if (d[0] < 0) gui_put(o, "EdgeColor", oc_str("none"));
      return;
    }
    if (o->type == GT_SURFACE && !strcmp(n, "color_flag") && sci_nums(v, d, 1)) {
      sci_sput(o, n, oc_ref(v));
      if (d[0] == 0) sci_putcolor(o, "FaceColor", 2);
      else gui_put(o, "FaceColor", oc_str(d[0] == 3 ? "interp" : "flat"));
      return;
    }
  }
  if (!sci_pfind(o, n)) oc_error("Unknown property: %s.", name);
  sci_sput(o, n, oc_ref(v));
  if (o->type == GT_FIGURE && !strcmp(n, "default_axes") && !sci_onoff(v)) {
    gui_obj *a = sci_axes_of(o);
    if (a && gui_get(a, "__s_default")) gui_delete(a);
    if (!sci_sget_priv(o, "background") && !sci_sget_priv(o, "BackgroundColor")) gui_put(o, "Color", gui_rgbv(.8, .8, .8)); /* no drawing area */
  }
  (void)fig;
}

/* f.name for a handle matrix, and f.name = value */
static OV *sci_handle_get(OV *h, const char *name) {
  oc_idx i, n = oc_numel(h);
  OV *r, *v;
  if (n == 0) oc_error("Wrong size for input argument.");
  r = sci_hget1(sci_hobj(h, 0), name);
  if (!r) oc_error("Unknown property: %s.", name);
  if (n == 1) return r;
  for (i = 1; i < n; i++) { /* one row per handle */
    OV *two[2];
    v = sci_hget1(sci_hobj(h, i), name);
    if (!v) oc_error("Unknown property: %s.", name);
    two[0] = r;
    two[1] = v;
    r = sci_vertcat(2, two);
    oc_unref(two[0]);
    oc_unref(v);
  }
  return r;
}
static void sci_handle_set(OV *h, const char *name, OV *v) {
  oc_idx i;
  if (oc_numel(h) == 0) oc_error("Wrong size for input argument.");
  for (i = 0; i < oc_numel(h); i++) sci_hset1(sci_hobj(h, i), name, v);
}

/* ------------------------------------------------------------------ layouts */
static int sci_tlnums(OV *t, const char *f, double *d, int n) {
  oc_idx k = t && SCI_ISTL(t) ? sci_tlany(t, f) : -1;
  return k > 0 ? sci_nums(t->cell[k], d, n) : 0;
}
static int sci_tlis(OV *t, const char *f, const char *s) {
  oc_idx k = t && SCI_ISTL(t) ? sci_tlany(t, f) : -1;
  return k > 0 && sci_ovstr_is(t->cell[k], s);
}
static void sci_pref(gui_obj *o, double *w, double *h);
static int sci_laid(gui_obj *p, gui_obj **it, int max) { /* children taking part in the layout, oldest first */
  int k, n = 0;
  for (k = 0; k < p->nkids && n < max; k++)
    if (p->kids[k]->alive && sci_is_uic(p->kids[k]) && !gui_is(p->kids[k], "Visible", "off")) it[n++] = p->kids[k];
  return n;
}
typedef struct { double min[64], wt[64]; int n; } sci_tracks;
static void sci_bag_tracks(gui_obj **it, int n, int ax, sci_tracks *t) { /* ax: 0 columns, 1 rows */
  int i, k, span;
  memset(t, 0, sizeof *t);
  for (span = 1; span <= 64; span++)
    for (i = 0; i < n; i++) {
      OV *c = sci_sget_priv(it[i], "constraints");
      double g[4] = {1, 1, 1, 1}, wt[2] = {1, 1}, pad[2] = {0, 0}, p[2], m[4] = {0, 0, 0, 0}, sum = 0, ws = 0;
      int a, s;
      sci_tlnums(c, "grid", g, 4);
      sci_tlnums(c, "weight", wt, 2);
      sci_tlnums(c, "padding", pad, 2);
      if (sci_sget_priv(it[i], "margins")) sci_nums(sci_sget_priv(it[i], "margins"), m, 4);
      a = (int)g[ax] - 1;
      s = (int)g[ax + 2];
      if (a < 0) a = 0;
      if (s < 1) s = 1;
      if (a + s > 64) continue;
      if (a + s > t->n) t->n = a + s;
      if (s != span) continue;
      sci_pref(it[i], &p[0], &p[1]);
      p[ax] += pad[ax] + (ax ? m[0] + m[2] : m[1] + m[3]);
      for (k = a; k < a + s; k++) {
        sum += t->min[k];
        ws += t->wt[k];
      }
      if (wt[ax] > ws) {
        if (ws > 0) for (k = a; k < a + s; k++) t->wt[k] *= wt[ax] / ws;
        else t->wt[a + s - 1] += wt[ax];
      }
      if (p[ax] > sum) {
        double e = p[ax] - sum, tw = 0;
        for (k = a; k < a + s; k++) tw += t->wt[k];
        for (k = a; k < a + s; k++) t->min[k] += tw > 0 ? e * t->wt[k] / tw : (k == a + s - 1 ? e : 0);
      }
    }
}
static double sci_bag_fit(sci_tracks *t, double size) { /* distributes the free space; returns the offset */
  double s = 0, w = 0;
  int k;
  for (k = 0; k < t->n; k++) {
    s += t->min[k];
    w += t->wt[k];
  }
  if (w <= 0) return (size - s) / 2;
  for (k = 0; k < t->n; k++) {
    t->min[k] += (size - s) * t->wt[k] / w;
    if (t->min[k] < 0) t->min[k] = 0;
  }
  return 0;
}
static void sci_pref(gui_obj *o, double *w, double *h) {
  OV *c = sci_sget_priv(o, "constraints");
  double p[2] = {-1, -1};
  *w = *h = 0;
  if (o->type == GT_UICONTROL) {
    int st = gui_style(o), k, n;
    OV *e = gui_get_value(o, "Extent");
    double fpx, lh;
    gf_face *f = gui_font(o, &fpx);
    lh = gf_ascent(f, fpx) + gf_descent(f, fpx);
    *w = e->re[2];
    *h = e->re[3];
    oc_unref(e);
    if (st == US_LIST || st == US_POPUP) {
      n = gui_nstrings(o);
      *w = 0;
      for (k = 0; k < n; k++) {
        char *s = gui_string_at(o, k);
        *w = fmax(*w, gf_text_width(f, fpx, s, -1));
        free(s);
      }
      *w += 30;
      *h = st == US_LIST ? fmin(n, 8) * lh * 1.35 + 4 : lh + 10;
    } else if (st == US_SLIDER) { *w = 200; *h = 22; }
    else if (st == US_PUSH || st == US_TOGGLE) { *w += 28; *h += 10; }
    else if (st == US_EDIT) { *w = fmax(*w + 12, 60); *h += 8; }
    else if (st == US_CHECK || st == US_RADIO) { *w += 24; *h += 4; }
    else { *w += 4; *h += 2; }
  } else if (o->type == GT_UITABLE) { *w = 200; *h = 100; }
  else {
    gui_obj *it[256];
    int n = sci_laid(o, it, 256), k;
    if (sci_priv_is(o, "layout", "gridbag") && n) {
      sci_tracks tx, ty;
      sci_bag_tracks(it, n, 0, &tx);
      sci_bag_tracks(it, n, 1, &ty);
      *w = *h = 0;
      for (k = 0; k < tx.n; k++) *w += tx.min[k];
      for (k = 0; k < ty.n; k++) *h += ty.min[k];
    } else if (n && !sci_priv_is(o, "layout", "grid") && !sci_priv_is(o, "layout", "border")) {
      for (k = 0; k < n; k++) {
        double q[4] = {0, 0, 0, 0};
        gui_vec(it[k], "Position", q, 4);
        *w = fmax(*w, q[0] + q[2]);
        *h = fmax(*h, q[1] + q[3]);
      }
    } else
      for (k = 0; k < n; k++) {
        double a, b;
        sci_pref(it[k], &a, &b);
        if (sci_priv_is(o, "layout", "grid")) *w = k ? fmax(*w, a) : a;
        else *w = fmax(*w, a);
        *h = k ? *h + b : b;
      }
  }
  if (o->type == GT_UIPANEL && (!gui_is(o, "BorderType", "none") || oc_numel(gui_get(o, "Title")))) { /* border and title */
    static const double big[4] = {0, 0, 1000, 1000};
    OV *q = oc_ref(gui_get(o, "Position")), *u = oc_ref(gui_get(o, "Units"));
    double x, y, cw, ch;
    gui_put(o, "Position", sci_rowv(4, big));
    gui_put(o, "Units", oc_str("pixels"));
    gui_client_rect(o, &x, &y, &cw, &ch);
    gui_put(o, "Position", q);
    gui_put(o, "Units", u);
    *w += 1000 - cw;
    *h += 1000 - ch;
  }
  if (sci_tlnums(c, "preferredsize", p, 2) == 2) {
    if (p[0] > 0) *w = p[0];
    if (p[1] > 0) *h = p[1];
  }
}
static void sci_place(gui_obj *o, double H, double x, double y, double w, double h) { /* y from the top of the container */
  double p[4], q[4] = {-1, -1, -1, -1};
  p[0] = floor(x);
  p[1] = floor(H - y - h);
  p[2] = floor(x + w) - floor(x);
  p[3] = floor(y + h) - floor(y);
  gui_vec(o, "Position", q, 4);
  if (gui_is(o, "Units", "pixels") && p[0] == q[0] && p[1] == q[1] && p[2] == q[2] && p[3] == q[3]) return;
  gui_put(o, "Units", oc_str("pixels"));
  gui_put(o, "Position", sci_rowv(4, p));
}
static void sci_layout_in(gui_obj *c) {
  gui_obj *it[256];
  int n = sci_laid(c, it, 256), k;
  double x, y, W, H, pad[2] = {0, 0};
  OV *lo = sci_sget_priv(c, "layout_options");
  if (c->type == GT_UIPANEL)
    for (k = 0; k < c->nkids; k++)
      if (c->kids[k]->alive && c->kids[k]->type == GT_AXES) { /* the drawing area covers its frame */
        gui_put(c, "BackgroundColor", oc_ref(gui_get(gui_figure_of(c), "Color")));
        break;
      }
  if (!n) return;
  gui_client_rect(c, &x, &y, &W, &H);
  sci_tlnums(lo, "padding", pad, 2);
  if (sci_priv_is(c, "layout", "gridbag")) {
    sci_tracks tx, ty;
    double ox, oy;
    sci_bag_tracks(it, n, 0, &tx);
    sci_bag_tracks(it, n, 1, &ty);
    ox = sci_bag_fit(&tx, W);
    oy = sci_bag_fit(&ty, H);
    for (k = 0; k < n; k++) {
      OV *cn = sci_sget_priv(it[k], "constraints");
      double g[4] = {1, 1, 1, 1}, ip[2] = {0, 0}, m[4] = {0, 0, 0, 0}, cx = ox, cy = oy, cw = 0, ch = 0, w, h, fx, fy;
      int i, both = sci_tlis(cn, "fill", "both");
      sci_tlnums(cn, "grid", g, 4);
      sci_tlnums(cn, "padding", ip, 2);
      if (sci_sget_priv(it[k], "margins")) sci_nums(sci_sget_priv(it[k], "margins"), m, 4);
      for (i = 0; i < g[0] - 1 && i < 64; i++) cx += tx.min[i];
      for (i = (int)g[0] - 1; i >= 0 && i < g[0] - 1 + g[2] && i < 64; i++) cw += tx.min[i];
      for (i = 0; i < g[1] - 1 && i < 64; i++) cy += ty.min[i];
      for (i = (int)g[1] - 1; i >= 0 && i < g[1] - 1 + g[3] && i < 64; i++) ch += ty.min[i];
      cx += m[1]; cw -= m[1] + m[3];
      cy += m[0]; ch -= m[0] + m[2];
      sci_pref(it[k], &w, &h);
      w += ip[0];
      h += ip[1];
      if (both || sci_tlis(cn, "fill", "horizontal") || w > cw) w = cw;
      if (both || sci_tlis(cn, "fill", "vertical") || h > ch) h = ch;
      fx = sci_tlis(cn, "anchor", "left") || sci_tlis(cn, "anchor", "upper_left") || sci_tlis(cn, "anchor", "lower_left") ? 0
           : sci_tlis(cn, "anchor", "right") || sci_tlis(cn, "anchor", "upper_right") || sci_tlis(cn, "anchor", "lower_right") ? 1 : .5;
      fy = sci_tlis(cn, "anchor", "upper") || sci_tlis(cn, "anchor", "upper_left") || sci_tlis(cn, "anchor", "upper_right") ? 0
           : sci_tlis(cn, "anchor", "lower") || sci_tlis(cn, "anchor", "lower_left") || sci_tlis(cn, "anchor", "lower_right") ? 1 : .5;
      sci_place(it[k], H, cx + (cw - w) * fx, cy + (ch - h) * fy, fmax(w, 0), fmax(h, 0));
    }
  } else if (sci_priv_is(c, "layout", "border")) {
    double t = 0, b = H, l = 0, r = W;
    int pass;
    for (pass = 0; pass < 3; pass++)
      for (k = 0; k < n; k++) {
        OV *cn = sci_sget_priv(it[k], "constraints");
        double w, h, m[4] = {0, 0, 0, 0}, rx, ry, rw, rh;
        int top = sci_tlis(cn, "position", "top"), bot = sci_tlis(cn, "position", "bottom"), lf = sci_tlis(cn, "position", "left"), rt = sci_tlis(cn, "position", "right");
        if (pass != (top || bot ? 0 : lf || rt ? 1 : 2)) continue;
        sci_pref(it[k], &w, &h);
        if (sci_sget_priv(it[k], "margins")) sci_nums(sci_sget_priv(it[k], "margins"), m, 4);
        rx = l; ry = t; rw = r - l; rh = b - t;
        if (top) { rh = h; t += h + pad[1]; }
        else if (bot) { ry = b - h; rh = h; b -= h + pad[1]; }
        else if (lf) { rw = w; l += w + pad[0]; }
        else if (rt) { rx = r - w; rw = w; r -= w + pad[0]; }
        sci_place(it[k], H, rx + m[1], ry + m[0], fmax(rw - m[1] - m[3], 0), fmax(rh - m[0] - m[2], 0));
      }
  } else if (sci_priv_is(c, "layout", "grid")) {
    double g[2] = {0, 0}, cw, ch;
    int nr, nc;
    sci_tlnums(lo, "grid", g, 2);
    nr = (int)g[0];
    nc = (int)g[1];
    if (nr > 0) nc = (n + nr - 1) / nr;
    else if (nc > 0) nr = (n + nc - 1) / nc;
    else { nr = 1; nc = n; }
    if (nc < 1) nc = 1;
    cw = (W - (nc - 1) * pad[0]) / nc;
    ch = (H - (nr - 1) * pad[1]) / nr;
    for (k = 0; k < n / 2; k++) { /* the newest control comes first */
      gui_obj *t = it[k];
      it[k] = it[n - 1 - k];
      it[n - 1 - k] = t;
    }
    for (k = 0; k < n; k++) {
      double m[4] = {0, 0, 0, 0};
      if (sci_sget_priv(it[k], "margins")) sci_nums(sci_sget_priv(it[k], "margins"), m, 4);
      sci_place(it[k], H, (k % nc) * (cw + pad[0]) + m[1], (k / nc) * (ch + pad[1]) + m[0], fmax(cw - m[1] - m[3], 0), fmax(ch - m[0] - m[2], 0));
    }
  }
  for (k = 0; k < n; k++)
    if (it[k]->type == GT_UIPANEL) sci_layout_in(it[k]);
}
static void sci_layout_figure(gui_obj *fig) {
  if (fig && fig->alive && fig->type == GT_FIGURE) sci_layout_in(fig);
}

/* ------------------------------------------------------------------ callbacks */
static void sci_cb_exec(gui_obj *src, const char *text) {
  int i;
  oc_try t;
  double h = src->h;
  sci_cbdepth++;
  if (gui_ncbo < 64) gui_cbo_stack[gui_ncbo] = src;
  gui_ncbo++;
  oc_try_push(&t);
  if (setjmp(t.jb) == 0) {
    for (i = 0; i < oc_sci_ncbs; i++)
      if (!strcmp(oc_sci_cbs[i].text, text)) break;
    if (i < oc_sci_ncbs) oc_sci_cbs[i].fn(NULL, 0, NULL, 0, NULL);
    else { /* a text built at run time: a function name, or what the run-time execstr accepts */
      oc_fn f = oc_lookup_fn(text);
      if (f) f(NULL, 0, NULL, 0, NULL);
      else {
        OV *s = sci_str(text);
        sci_exec_text(s);
        oc_unref(s);
      }
    }
    oc_try_pop();
  } else {
    oc_try_caught(&t);
    if (!sci_aborting) {
      OV *e = oc_lasterror(), *m = oc_struct_get(e, 0, "message");
      char *msg = m ? oc_to_cstr(m) : oc_strdup("");
      fflush(stdout);
      fprintf(stderr, "%s\n", msg);
      free(msg);
      oc_unref(e);
    }
  }
  fflush(stdout);
  gui_ncbo--;
  sci_cbdepth--;
  (void)h;
}
static void sci_cb_run(gui_obj *src, OV *cb, const char *prop) { /* called by the core for every string callback */
  char *text = oc_to_cstr(cb);
  double type = 0;
  OV *v = sci_sget_priv(src, "callback_type");
  sci_pending **q;
  if (v && oc_numel(v)) type = v->re[0];
  if (!strcmp(prop, "CloseRequestFcn") && !strcmp(text, "closereq")) {
    free(text);
    gui_delete(gui_figure_of(src));
    return;
  }
  if (src->type == GT_UIMENU && sci_sget_priv(src, "checkable"))
    gui_put(src, "Checked", oc_str(gui_is(src, "Checked", "on") ? "off" : "on"));
  if (src->type == GT_UICONTROL && gui_style(src) == US_RADIO && (v = sci_sget_priv(src, "groupname")) != NULL && src->parent) {
    int k;
    for (k = 0; k < src->parent->nkids; k++) { /* one radio button of a group is on */
      gui_obj *c = src->parent->kids[k];
      OV *g = c != src && c->alive ? sci_sget_priv(c, "groupname") : NULL;
      if (g && sci_equal(g, v)) gui_put(c, "Value", oc_scalar(gui_num(c, "Min", 0)));
    }
  }
  if (type < 0) {
    free(text);
    return;
  }
  if (sci_cbdepth > 0 && type != 10 && type != 12) { /* waits until the running callback has finished */
    sci_pending *p = (sci_pending *)oc_malloc(sizeof *p);
    p->h = src->h;
    p->text = text;
    p->next = NULL;
    for (q = &sci_queue; *q; q = &(*q)->next) {}
    *q = p;
    return;
  }
  sci_cb_exec(src, text);
  free(text);
  while (sci_cbdepth == 0 && sci_queue && !sci_aborting) {
    sci_pending *p = sci_queue;
    gui_obj *o = gui_from_handle(p->h);
    sci_queue = p->next;
    if (o && o->alive) sci_cb_exec(o, p->text);
    free(p->text);
    free(p);
  }
}
static void sci_check_abort(void) {
  if (sci_aborting) oc_error("abort");
}
/* emitted in every loop of programs with graphics: windows react while a script or a callback computes */
void sci_poll(void) {
  static double last;
  double now;
  if (!gui_inited || gui_display != 1) return;
  now = gui_time();
  if (now - last < 0.02) return;
  last = now;
  if (!gui_any_visible()) return;
  if (sci_drawlater_on) gb_poll(0);
  else gui_pump(0);
  sci_check_abort();
}
static void sci_main_end(void) {
  sci_aborting = 0;
  sci_drawlater_on = 0;
  if (!gui_inited || gui_display != 1) return;
  gui_flush(0);
  while (gui_any_visible()) {
    gb_poll(gui_next_timer());
    sci_aborting = 0;
    gui_timers();
    gui_flush(0);
  }
}
static void sci_pause_hook(double s) {
  gui_pause_hook(s);
  sci_check_abort();
}
static void sci_gfx_init(void) {
  static int done;
  gui_hooks_install();
  oc_hook_main_end = sci_main_end;
  oc_hook_pause = sci_pause_hook;
  if (done) return;
  done = 1;
  gui_cb_hook = sci_cb_run;
  gui_layout_hook = sci_layout_figure;
  sci_hget_hook = sci_handle_get;
  sci_hset_hook = sci_handle_set;
  sci_hname_hook = sci_hname;
  sci_hbody_hook = sci_handle_body;
  sci_gcbo_hook = sci_gcbo;
}

/* ------------------------------------------------------------------ creating figures and controls */
static double sci_free_id(void) { /* smallest unused figure number */
  double id = 0;
  while (sci_byid(id)) id++;
  return id;
}
static gui_obj *sci_new_figure(double id) {
  gui_obj *f = gui_new(GT_FIGURE, gui_root());
  double p[4] = {200, 200, 610, 460};
  int sw = 1920, sh = 1080;
  OV *v;
  sci_gfx_init();
  gui_init();
  sci_sput(f, "figure_id", oc_scalar(id));
  if (gui_display == 1) gb_screen_size(&sw, &sh);
  p[1] = sh - 200 - 460 - 31;
  gui_put(f, "Position", sci_rowv(4, p));
  gui_put(f, "Color", gui_rgbv(1, 1, 1));
  gui_put(f, "NumberTitle", oc_str("off"));
  gui_put(f, "InvertHardcopy", oc_str("off"));
  gui_put(f, "ToolBar", oc_str("none"));
  if (sci_deffig) { /* gdf() */
    static const char *const cp[] = {"__s_cmap", "__s_background", "__s_figure_name", "__s_layout", "Color", "Colormap", "Position", NULL};
    int k;
    for (k = 0; cp[k]; k++)
      if ((v = gui_get(sci_deffig, cp[k])) != NULL) gui_put(f, cp[k], oc_ref(v));
  }
  sci_fig_title(f);
  gui_set_current_figure(f);
  sci_entity = f->h;
  return f;
}
static gui_obj *sci_cur_figure(void) {
  OV *cf = gui_get(gui_root(), "CurrentFigure");
  gui_obj *f = cf && oc_numel(cf) == 1 ? gui_from_handle(cf->re[0]) : NULL;
  sci_gfx_init();
  if (f && f->alive && f->type == GT_FIGURE && f != sci_deffig) return f;
  f = sci_new_figure(sci_free_id());
  gui_fig_ensure_window(f);
  return f;
}
static void sci_pairs(gui_obj *o, int n, OV **in, const char *fn, const char *skip1, const char *skip2) {
  int k;
  for (k = 0; k < n;) {
    char *nm, lo[64];
    if (in[k]->sk == SK_NAMED) { /* name = value */
      nm = sci_sget(in[k]->cell[0], 0);
      sci_lower(nm, lo, sizeof lo);
      if (!(skip1 && !strcmp(lo, skip1)) && !(skip2 && !strcmp(lo, skip2))) sci_hset1(o, nm, in[k]->cell[1]);
      free(nm);
      k++;
      continue;
    }
    if (!sci_isstr1(in[k])) oc_error("%s: Wrong type for input argument #%d: string expected.", fn, k + 2);
    if (k + 1 >= n) oc_error("%s: Wrong number of input arguments.", fn);
    nm = sci_sget(in[k], 0);
    sci_lower(nm, lo, sizeof lo);
    if (!(skip1 && !strcmp(lo, skip1)) && !(skip2 && !strcmp(lo, skip2))) sci_hset1(o, nm, in[k + 1]);
    free(nm);
    k += 2;
  }
}
static OV *sci_pair(int n, OV **in, const char *name) { /* borrowed value of a name/value argument */
  int k;
  for (k = 0; k + 1 < n; k += 2)
    if (sci_ovstr_is(in[k], name)) return in[k + 1];
  return NULL;
}
#define SCH(name) void sci_hg_##name(OV *const *caps, int nin, OV **in, int nout, OV **out)

SCH(figure) { /* figure([number | handle] [, property, value ...]) */
  gui_obj *f = NULL;
  int k = 0;
  OV *v;
  SCI_PRO;
  sci_gfx_init();
  if (nin && in[0]->sk == SK_HANDLE) {
    f = sci_hobj(in[0], 0);
    k = 1;
  } else if (nin && SCI_NUM(in[0]) && oc_numel(in[0]) == 1) {
    f = sci_byid(in[0]->re[0]);
    if (!f) f = sci_new_figure(in[0]->re[0]);
    k = 1;
  }
  if (!f) f = sci_new_figure(sci_free_id());
  gui_set_current_figure(f);
  if ((v = sci_pair(nin - k, in + k, "visible")) != NULL && !sci_onoff(v)) gui_put(f, "Visible", oc_str("off"));
  sci_pairs(f, nin - k, in + k, "figure", NULL, NULL);
  if (!gui_is(f, "Visible", "off")) {
    gui_fig_ensure_window(f);
    if (f->win) gb_raise(f->win);
  }
  out[0] = sci_hov(f);
}
SCH(scf) {
  gui_obj *f = NULL;
  SCI_PRO;
  sci_gfx_init();
  if (nin && in[0]->sk == SK_HANDLE) f = sci_hobj(in[0], 0);
  else if (nin && SCI_NUM(in[0]) && oc_numel(in[0]) == 1) {
    f = sci_byid(in[0]->re[0]);
    if (!f) f = sci_new_figure(in[0]->re[0]);
  }
  if (!f) f = sci_new_figure(sci_free_id());
  gui_set_current_figure(f);
  gui_fig_ensure_window(f);
  out[0] = sci_hov(f);
}
SCH(gcf) { SCI_PRO; out[0] = sci_hov(sci_cur_figure()); }
SCH(gca) { SCI_PRO; out[0] = sci_hov(sci_cur_axes()); }
SCH(gce) {
  gui_obj *o = gui_from_handle(sci_entity);
  SCI_PRO;
  sci_gfx_init();
  out[0] = sci_hov(o && o->alive ? o : sci_cur_axes());
}
SCH(gdf) {
  SCI_PRO;
  sci_gfx_init();
  if (!sci_deffig) {
    OV *cf = oc_ref(gui_get(gui_root(), "CurrentFigure"));
    sci_deffig = sci_new_figure(-0.75);
    gui_put(sci_deffig, "Visible", oc_str("off"));
    gui_put(sci_deffig, "HandleVisibility", oc_str("off"));
    gui_put(gui_root(), "CurrentFigure", cf);
  }
  out[0] = sci_hov(sci_deffig);
}
SCH(newaxes) {
  gui_obj *f = nin && in[0]->sk == SK_HANDLE ? sci_hobj(in[0], 0) : sci_cur_figure(), *a;
  SCI_PRO;
  if (!sci_axes_of(f) && !sci_priv_is(f, "default_axes", "off")) sci_new_axes(f, 1);
  a = sci_new_axes(f, 1);
  sci_axes_place(a);
  out[0] = sci_hov(a);
}
SCH(sca) {
  gui_obj *a, *f;
  SCI_PRO;
  if (nin != 1 || in[0]->sk != SK_HANDLE) oc_error("sca: Wrong type for input argument #1: Axes handle expected.");
  a = sci_hobj(in[0], 0);
  if (a->type != GT_AXES) oc_error("sca: Wrong type for input argument #1: Axes handle expected.");
  f = gui_figure_of(a);
  gui_put(f, "CurrentAxes", oc_scalar(a->h));
  gui_set_current_figure(f);
  sci_entity = a->h;
  out[0] = sci_hov(a);
}
SCH(uicontrol) {
  int k = 0, type = GT_UICONTROL, st, spin = 0;
  gui_obj *p = NULL, *o;
  OV *v;
  char style[32] = "pushbutton";
  static const char *const ok[] = {"pushbutton", "radiobutton", "checkbox", "edit", "text", "slider", "listbox", "popupmenu", "frame", "table", "spinner", NULL};
  SCI_PRO;
  if (nin && SCI_ISTL(in[0])) { /* %type_uicontrol overloads */
    char nm[128];
    oc_fn f;
    snprintf(nm, sizeof nm, "%%%s_uicontrol", sci_tltype(in[0]));
    if ((f = oc_lookup_fn(nm)) == NULL) oc_error("Function not defined for given argument type(s),\n  check arguments or define function %s for overloading.", nm);
    f(NULL, nin, in, nout, out);
    return;
  }
  sci_gfx_init();
  if (nin && in[0]->sk == SK_HANDLE) {
    p = sci_hobj(in[0], 0);
    k = 1;
    if (nin == 1 && sci_is_uic(p)) { /* uicontrol(h): keyboard focus */
      gui_obj *f = gui_figure_of(p);
      if (f && p->type == GT_UICONTROL && gui_focusable(p)) gui_set_focus(f, p);
      out[0] = sci_hov(p);
      return;
    }
  }
  if ((v = sci_pair(nin - k, in + k, "parent")) != NULL && v->sk == SK_HANDLE) p = sci_hobj(v, 0);
  if (!p) p = sci_cur_figure();
  if (p->type != GT_FIGURE && p->type != GT_UIPANEL) oc_error("uicontrol: Wrong type for input argument #1: A 'Figure' or 'Frame uicontrol' handle expected.");
  if ((v = sci_pair(nin - k, in + k, "style")) != NULL && sci_isstr1(v)) {
    char *s = sci_sget(v, 0);
    sci_lower(s, style, sizeof style);
    free(s);
  }
  for (st = 0; ok[st] && strcmp(ok[st], style); st++) {}
  if (!ok[st]) {
    if (!strcmp(style, "image") || !strcmp(style, "tab") || !strcmp(style, "layer") || !strcmp(style, "browser")) oc_error("uicontrol: the style '%s' is not supported by octc.", style);
    oc_error("uicontrol: Could not create 'Uicontrol' handle.");
  }
  if (!strcmp(style, "frame")) type = GT_UIPANEL;
  if (!strcmp(style, "table")) type = GT_UITABLE;
  spin = !strcmp(style, "spinner");
  o = gui_new(type, p);
  gui_put(o, "Units", oc_str("pixels"));
  gui_put(o, "Position", sci_pdefault("v:20 40 40 20"));
  gui_put(o, "FontUnits", oc_str("pixels"));
  gui_put(o, "FontSize", oc_scalar(11));
  if (type == GT_UICONTROL) {
    gui_put(o, "Style", oc_str(spin ? "edit" : style));
    st = gui_style(o);
    if (spin) {
      gui_put(o, "__s_spinner", oc_scalar(1));
      gui_put(o, "String", oc_str("0"));
    }
    if (st == US_EDIT || st == US_LIST || st == US_POPUP) gui_put(o, "BackgroundColor", gui_rgbv(1, 1, 1));
    if (st == US_LIST || st == US_POPUP) gui_put(o, "Value", oc_empty());
    if (st == US_TEXT || st == US_EDIT || st == US_CHECK || st == US_RADIO || st == US_LIST || st == US_POPUP) gui_put(o, "HorizontalAlignment", oc_str("left"));
    if (st == US_TEXT || st == US_CHECK || st == US_RADIO) gui_put(o, "__valign__", oc_str("middle"));
  } else if (type == GT_UIPANEL)
    sci_border(o);
  sci_creating++;
  sci_pairs(o, nin - k, in + k, "uicontrol", "parent", "style");
  sci_creating--;
  if (type == GT_UICONTROL) sci_slider_step(o);
  gui_dirty(p);
  out[0] = sci_hov(o);
}
SCH(uimenu) {
  int k = 0, had;
  gui_obj *p = NULL, *o, *f;
  OV *v;
  SCI_PRO;
  sci_gfx_init();
  if (nin && in[0]->sk == SK_HANDLE) {
    p = sci_hobj(in[0], 0);
    k = 1;
  }
  if ((v = sci_pair(nin - k, in + k, "parent")) != NULL && v->sk == SK_HANDLE) p = sci_hobj(v, 0);
  if (!p) p = sci_cur_figure();
  if (p->type != GT_FIGURE && p->type != GT_UIMENU) oc_error("uimenu: Wrong type for input argument #1: A 'Figure' or 'uimenu' handle expected.");
  f = gui_figure_of(p);
  had = gui_has_menubar(f);
  o = gui_new(GT_UIMENU, p);
  sci_pairs(o, nin - k, in + k, "uimenu", "parent", NULL);
  if (!had && gui_has_menubar(f)) { /* the menu bar is added above the drawing area */
    double q[4] = {200, 200, 610, 460};
    OV *n;
    gui_vec(f, "Position", q, 4);
    q[1] -= GUI_MENUBAR_H;
    q[3] += GUI_MENUBAR_H;
    n = sci_rowv(4, q);
    gui_set(f, "Position", n);
    oc_unref(n);
  }
  out[0] = sci_hov(o);
}

/* ------------------------------------------------------------------ set, get, find, delete */
static void sci_find_all(gui_obj *o, const char *prop, OV *want, oc_list *res) {
  int k;
  if (!o->alive || o == sci_deffig) return;
  if (o->type != GT_ROOT) {
    OV *v = sci_hget1(o, prop);
    if (v) {
      int ok = sci_equal(v, want);
      oc_unref(v);
      if (ok) oc_list_push(res, oc_scalar(o->h));
    }
  }
  for (k = 0; k < o->nkids; k++) sci_find_all(o->kids[k], prop, want, res);
}
static OV *sci_find(gui_obj *root, const char *prop, OV *want) {
  oc_list l;
  OV *r;
  int i;
  memset(&l, 0, sizeof l);
  sci_find_all(root, prop, want, &l);
  r = l.n ? sci_hnew(l.n, 1) : oc_empty();
  for (i = 0; i < l.n; i++) r->re[i] = l.v[i]->re[0];
  oc_list_free(&l);
  return r;
}
static OV *sci_by_name(OV *name) { /* get("current_figure"), get("tag"), ... */
  OV *o[1] = {NULL}, *r;
  sci_gfx_init();
  if (sci_ovstr_is(name, "current_figure") || sci_ovstr_is(name, "old_style")) sci_hg_gcf(NULL, 0, NULL, 1, o);
  else if (sci_ovstr_is(name, "current_axes")) sci_hg_gca(NULL, 0, NULL, 1, o);
  else if (sci_ovstr_is(name, "current_entity") || sci_ovstr_is(name, "hdl")) sci_hg_gce(NULL, 0, NULL, 1, o);
  else if (sci_ovstr_is(name, "default_figure")) sci_hg_gdf(NULL, 0, NULL, 1, o);
  else if (sci_ovstr_is(name, "screensize_px")) {
    int w = 1920, h = 1080;
    double d[4] = {1, 1, 0, 0};
    gui_init();
    if (gui_display == 1) gb_screen_size(&w, &h);
    d[2] = w;
    d[3] = h;
    return sci_rowv(4, d);
  } else {
    r = sci_find(gui_root(), "tag", name);
    if (oc_numel(r) > 1) { /* the first object with this tag */
      OV *q = sci_hnew(1, 1);
      q->re[0] = r->re[0];
      oc_unref(r);
      r = q;
    }
    return r;
  }
  return o[0];
}
SCH(get) {
  OV *h;
  SCI_PRO;
  sci_nargs("get", nin, 1, 2);
  if (SCI_ISSTR(in[0])) h = sci_by_name(in[0]);
  else if (in[0]->sk == SK_HANDLE) h = oc_ref(in[0]);
  else if (SCI_NUM(in[0]) && oc_numel(in[0]) == 1 && in[0]->re[0] == 0 && nin == 2) h = sci_by_name(in[1]), nin = 1;
  else oc_error("get: Wrong type for input argument #%d: A handle or a string expected.", 1);
  if (nin == 1) {
    out[0] = h;
    return;
  }
  {
    char *n = sci_argstr("get", nin, in, 1);
    if (oc_numel(h) == 0) oc_error("get: Wrong value for input argument #%d: no object has this tag.", 1);
    out[0] = sci_handle_get(h, n);
    free(n);
  }
  oc_unref(h);
}
SCH(set) {
  OV *h;
  int k;
  oc_idx i;
  SCI_PRO;
  if (nin < 1) oc_error("set: Wrong number of input arguments: at least %d expected.", 1);
  if (SCI_ISSTR(in[0])) {
    if (nin == 2) { /* set("current_axes", h) and the obsolete set("figure_style", "new") */
      if (sci_ovstr_is(in[0], "current_axes")) sci_hg_sca(NULL, 1, in + 1, 1, out);
      else if (sci_ovstr_is(in[0], "current_figure")) sci_hg_scf(NULL, 1, in + 1, 1, out);
      else if (sci_ovstr_is(in[0], "current_entity") && in[1]->sk == SK_HANDLE) sci_entity = sci_hobj(in[1], 0)->h;
      if (out[0]) oc_set(&out[0], NULL);
      return;
    }
    h = sci_by_name(in[0]);
  } else if (in[0]->sk == SK_HANDLE) h = oc_ref(in[0]);
  else oc_error("set: Wrong type for input argument #%d: A handle or a string expected.", 1);
  if (oc_numel(h) == 0) oc_error("set: Wrong value for input argument #%d: no object has this tag.", 1);
  for (k = 1; k < nin; k++)
    if (in[k]->cls == OC_STRUCT) oc_error("set: Wrong type for input argument #%d: string expected.", k + 1);
  for (i = 0; i < oc_numel(h); i++) sci_pairs(sci_hobj(h, i), nin - 1, in + 1, "set", NULL, NULL);
  oc_unref(h);
}
SCH(findobj) {
  int k = 0;
  gui_obj *root = gui_root();
  char *p;
  SCI_PRO;
  sci_gfx_init();
  if (nin && in[0]->sk == SK_HANDLE) { root = sci_hobj(in[0], 0); k = 1; }
  if (nin - k < 2) oc_error("findobj: Wrong number of input arguments: %d expected.", 2);
  p = sci_argstr("findobj", nin, in, k);
  out[0] = sci_find(root, p, in[k + 1]);
  free(p);
}
static void sci_delete_obj(gui_obj *o) {
  if (sci_is_group(o)) {
    OV *m = oc_ref(gui_get(o, "__s_members"));
    oc_idx i;
    for (i = 0; i < oc_numel(m); i++) {
      gui_obj *c = sci_member(m->re[i]);
      if (c) gui_delete(c);
    }
    oc_unref(m);
  }
  gui_delete(o);
}
SCH(delete) {
  SCI_PRO;
  sci_gfx_init();
  if (nin == 0 || sci_ovstr_is(in[0], "all")) {
    gui_obj *f = sci_cur_figure();
    while (f->nkids > 0) sci_delete_obj(f->kids[f->nkids - 1]);
    return;
  }
  if (SCI_EMPTY0(in[0])) return;
  if (in[0]->sk != SK_HANDLE) oc_error("delete: Wrong type for input argument #%d: Graphic handle expected.", 1);
  {
    OV *h = oc_ref(in[0]);
    oc_idx i;
    for (i = 0; i < oc_numel(h); i++) sci_delete_obj(sci_hobj(h, i));
    oc_unref(h);
  }
}
SCH(close) { /* close([handles | numbers]) */
  oc_idx i;
  SCI_PRO;
  sci_gfx_init();
  if (nin == 0) {
    OV *cf = gui_get(gui_root(), "CurrentFigure");
    gui_obj *f = cf && oc_numel(cf) == 1 ? gui_from_handle(cf->re[0]) : NULL;
    if (f && f != sci_deffig) gui_delete(f);
    return;
  }
  {
    OV *h = oc_ref(in[0]);
    for (i = 0; SCI_NUM(h) && i < oc_numel(h); i++) {
      gui_obj *f = h->sk == SK_HANDLE ? gui_from_handle(h->re[i]) : sci_byid(h->re[i]);
      if (f && f->alive) gui_delete(f);
      else if (h->sk == SK_HANDLE) oc_error("The handle is not or no more valid.");
    }
    oc_unref(h);
  }
}
SCH(winsid) {
  gui_obj *r = gui_root();
  double id[256];
  int k, n = 0, i, j;
  SCI_PRO;
  for (k = 0; k < r->nkids && n < 256; k++)
    if (r->kids[k]->alive && r->kids[k]->type == GT_FIGURE && r->kids[k] != sci_deffig) id[n++] = sci_figid(r->kids[k]);
  for (i = 1; i < n; i++)
    for (j = i; j > 0 && id[j] < id[j - 1]; j--) {
      double t = id[j];
      id[j] = id[j - 1];
      id[j - 1] = t;
    }
  out[0] = n ? sci_rowv(n, id) : oc_empty();
}
SCH(clf) {
  gui_obj *f = NULL;
  SCI_PRO;
  if (nin && in[0]->sk == SK_HANDLE) f = sci_hobj(in[0], 0);
  else if (nin && SCI_NUM(in[0]) && oc_numel(in[0]) == 1) f = sci_byid(in[0]->re[0]);
  if (!f) f = sci_cur_figure();
  while (f->nkids > 0) gui_delete(f->kids[f->nkids - 1]);
  gui_put(f, "CurrentAxes", oc_empty());
  f->dirty = 1;
}
SCH(cla) {
  gui_obj *a = nin && in[0]->sk == SK_HANDLE ? sci_hobj(in[0], 0) : sci_cur_axes();
  SCI_PRO;
  gui_cla(a, 0);
}
SCH(is_handle_valid) {
  oc_idx i;
  OV *r;
  SCI_PRO;
  sci_nargs("is_handle_valid", nin, 1, 1);
  if (in[0]->sk != SK_HANDLE) oc_error("is_handle_valid: Wrong type for input argument #%d: A matrix of graphic handles expected.", 1);
  r = oc_alloc(OC_LOGICAL, in[0]->r, in[0]->c);
  for (i = 0; i < oc_numel(r); i++) r->re[i] = sci_member(in[0]->re[i]) != NULL;
  out[0] = r;
}
SCH(ishghandle) {
  oc_idx i;
  OV *r;
  SCI_PRO;
  sci_nargs("ishghandle", nin, 1, 1);
  r = oc_alloc(OC_LOGICAL, in[0]->r, in[0]->c);
  for (i = 0; i < oc_numel(r); i++) r->re[i] = in[0]->sk == SK_HANDLE && sci_member(in[0]->re[i]) != NULL;
  out[0] = r;
}
SCH(drawlater) { SCI_PRO; sci_drawlater_on = 1; }
SCH(drawnow) {
  SCI_PRO;
  sci_drawlater_on = 0;
  gui_pump(0);
  sci_check_abort();
}
SCH(show_window) { gui_obj *f = nin && in[0]->sk == SK_HANDLE ? sci_hobj(in[0], 0) : sci_cur_figure(); SCI_PRO; gui_fig_ensure_window(f); if (f->win) gb_raise(f->win); }
SCH(gfxnoop) { SCI_PRO; } /* toolbar, delmenu, ...: octc windows have no Scilab menus */

/* ------------------------------------------------------------------ dialogs */
static char *sci_msgtext(OV *v) { /* string matrix -> lines */
  cr_buf b = {0};
  oc_idx i;
  cr_bputs(&b, "");
  if (SCI_ISSTR(v))
    for (i = 0; i < oc_numel(v); i++) {
      char *s = sci_sget(v, i);
      if (i) cr_bputc(&b, '\n');
      cr_bputs(&b, s);
      free(s);
    }
  return b.s;
}
SCH(messagebox) { /* n = messagebox(msg [, title [, icon [, buttons [, "modal"]]]]) */
  char *msg, *title, *bt[8];
  const char *b[8];
  int nb = 0, k, modal = 0, r = 0;
  gui_obj *f;
  SCI_PRO;
  sci_nargs("messagebox", nin, 1, 5);
  sci_gfx_init();
  gui_init();
  msg = sci_msgtext(in[0]);
  title = nin > 1 && sci_isstr1(in[1]) ? sci_sget(in[1], 0) : oc_strdup("Scilab Message");
  if (nin > 1 && sci_ovstr_is(in[nin - 1], "modal")) {
    modal = 1;
    nin--;
  }
  if (nin > 3 && SCI_ISSTR(in[3])) {
    modal = 1; /* the answer is wanted */
    for (k = 0; k < oc_numel(in[3]) && nb < 8; k++) b[nb] = bt[nb] = sci_sget(in[3], k), nb++;
  }
  if (!nb) b[nb] = bt[nb] = oc_strdup("OK"), nb++;
  if (gui_display != 1) {
    fflush(stdout);
    fprintf(stderr, "%s\n", msg);
  } else {
    f = gui_dlg_build(title, msg, nb, b, 1, 0, NULL, NULL, 0, NULL, 0, NULL, NULL, modal);
    if (modal) {
      r = gui_dlg_run(f);
      if (f->alive) gui_delete(f);
    } else
      for (k = 0; k < f->nkids; k++)
        if (f->kids[k]->type == GT_UICONTROL && gui_style(f->kids[k]) == US_PUSH) gui_put(f->kids[k], "Callback", oc_fhandle(gui_dlg_ok_delete_cb, "__dlg_ok__"));
    if (!modal) gui_put(f, "CloseRequestFcn", oc_str("closereq"));
  }
  for (k = 0; k < nb; k++) free(bt[k]);
  free(msg);
  free(title);
  if (nout > 0 || modal) out[0] = oc_scalar(r);
}
static OV *sci_dlg_fields(OV *msg, OV *labels, OV *defs) { /* values typed in, or [] when cancelled */
  const char *btn[2] = {"OK", "Cancel"}, **pr, **df;
  int n = (int)oc_numel(defs), k, r;
  gui_obj **ed = (gui_obj **)oc_calloc((size_t)n + 1, sizeof *ed), *f;
  char *m = msg ? sci_msgtext(msg) : oc_strdup("");
  OV *res;
  gui_init();
  if (gui_display != 1) {
    free(ed);
    free(m);
    return oc_ref(defs);
  }
  pr = (const char **)oc_calloc((size_t)n + 1, sizeof *pr);
  df = (const char **)oc_calloc((size_t)n + 1, sizeof *df);
  for (k = 0; k < n; k++) {
    pr[k] = labels ? sci_sget(labels, k) : oc_strdup("");
    df[k] = sci_sget(defs, k);
  }
  f = gui_dlg_build("Scilab", m, 2, btn, 1, n, pr, df, 0, NULL, 0, ed, NULL, 1);
  r = gui_dlg_run(f);
  if (r == 1) {
    res = sci_smat(defs->r, defs->c);
    for (k = 0; k < n; k++) {
      char *t;
      gui_edit_commit(f, ed[k], 0);
      t = gui_string_all(ed[k]);
      sci_sset(res, k, t);
      free(t);
    }
  } else
    res = oc_empty();
  if (f->alive) gui_delete(f);
  for (k = 0; k < n; k++) {
    free((void *)pr[k]);
    free((void *)df[k]);
  }
  free(pr);
  free(df);
  free(ed);
  free(m);
  return res;
}
SCH(x_dialog) {
  OV *d;
  SCI_PRO;
  sci_nargs("x_dialog", nin, 1, 2);
  sci_gfx_init();
  d = nin > 1 && SCI_ISSTR(in[1]) ? oc_ref(in[1]) : sci_str("");
  out[0] = sci_dlg_fields(in[0], NULL, d);
  oc_unref(d);
}
SCH(x_mdialog) {
  SCI_PRO;
  sci_nargs("x_mdialog", nin, 3, 4);
  sci_gfx_init();
  if (nin == 4 || !SCI_ISSTR(in[1]) || !SCI_ISSTR(in[2]) || oc_numel(in[1]) != oc_numel(in[2])) oc_error("x_mdialog: octc supports x_mdialog(title, labels, defaults).");
  out[0] = sci_dlg_fields(in[0], in[1], in[2]);
}
SCH(x_choose) { /* index of the chosen item, 0 when cancelled */
  const char *btn[2] = {"OK", "Cancel"}, **it;
  int n, k, r = 0;
  char *m;
  gui_obj *f, *l = NULL;
  SCI_PRO;
  sci_nargs("x_choose", nin, 2, 3);
  sci_gfx_init();
  sci_need_str("x_choose", nin, in, 0);
  n = (int)oc_numel(in[0]);
  gui_init();
  if (gui_display == 1) {
    m = sci_msgtext(in[1]);
    it = (const char **)oc_calloc((size_t)n + 1, sizeof *it);
    for (k = 0; k < n; k++) it[k] = sci_sget(in[0], k);
    f = gui_dlg_build("Scilab Choose", m, 2, btn, 1, 0, NULL, NULL, n, it, 0, NULL, &l, 1);
    r = gui_dlg_run(f);
    if (r == 1 && l->alive) r = (int)gui_num(l, "Value", 0);
    else r = 0;
    if (f->alive) gui_delete(f);
    for (k = 0; k < n; k++) free((void *)it[k]);
    free(it);
    free(m);
  }
  out[0] = oc_scalar(r);
}
static OV *sci_mask(OV *v) { /* ["*.x" "text"; ...] -> {"*.x", "text"; ...} */
  OV *c = oc_copy(v);
  c->sk = 0;
  return c;
}
static void sci_filedlg(int save, int nin, OV **in, int nout, OV **out) { /* (mask, directory [, name], title) */
  OV *a[3], *o[2] = {NULL, NULL};
  int n = 0;
  char *nm = NULL, *dir = NULL;
  sci_gfx_init();
  a[n++] = nin > 0 && SCI_ISSTR(in[0]) ? (oc_numel(in[0]) == 1 ? sci_to_oct(in[0]) : sci_mask(in[0])) : oc_str("*");
  a[n++] = nin > 2 + save && sci_isstr1(in[2 + save]) ? sci_to_oct(in[2 + save]) : oc_str(save ? "Save" : "Open");
  a[n++] = save && nin > 2 && sci_isstr1(in[2]) ? sci_to_oct(in[2]) : nin > 1 && sci_isstr1(in[1]) ? sci_to_oct(in[1]) : oc_str("");
  (save ? oc_bi_uiputfile : oc_bi_uigetfile)(NULL, n, a, 2, o);
  if (o[0] && o[0]->cls == OC_CHAR) nm = oc_to_cstr(o[0]);
  if (o[1] && o[1]->cls == OC_CHAR) dir = oc_to_cstr(o[1]);
  if (nm && dir && strlen(dir) > 1 && (dir[strlen(dir) - 1] == '/' || dir[strlen(dir) - 1] == '\\')) dir[strlen(dir) - 1] = 0;
  if (nout < 2) {
    cr_buf b = {0};
    cr_bputs(&b, "");
    if (nm) cr_bprintf(&b, "%s%c%s", dir ? dir : ".", SCI_SEP, nm);
    out[0] = sci_str(b.s);
    free(b.s);
  } else {
    out[0] = sci_str(nm ? nm : "");
    out[1] = sci_str(nm && dir ? dir : "");
  }
  free(nm);
  free(dir);
  while (n) oc_unref(a[--n]);
  oc_unref(o[0]);
  oc_unref(o[1]);
}
SCH(uigetfile) { SCI_PRO; sci_filedlg(0, nin, in, nout, out); }
SCH(uiputfile) { SCI_PRO; sci_filedlg(1, nin, in, nout, out); }
SCH(uigetdir) {
  OV *a[2], *o[1] = {NULL};
  SCI_PRO;
  sci_gfx_init();
  a[0] = nin > 0 ? sci_to_oct(in[0]) : oc_str("");
  a[1] = nin > 1 ? sci_to_oct(in[1]) : oc_str("");
  oc_bi_uigetdir(NULL, 2, a, 1, o);
  out[0] = o[0] && o[0]->cls == OC_CHAR ? sci_from_oct(oc_ref(o[0])) : sci_str("");
  oc_unref(o[0]);
  oc_unref(a[0]);
  oc_unref(a[1]);
}

/* ------------------------------------------------------------------ colours, plotting support */
SCH(color) { /* color("name") or color(r, g, b): number of the colour in the figure's colour table */
  double c[3];
  SCI_PRO;
  if (nin == 1) {
    char *s = sci_argstr("color", nin, in, 0);
    if (!sci_name2rgb(s, c)) {
      free(s);
      oc_error("color: Wrong value for input argument #1: unknown colour name.");
    }
    free(s);
  } else {
    sci_nargs("color", nin, 3, 3);
    c[0] = sci_argnum("color", nin, in, 0);
    c[1] = sci_argnum("color", nin, in, 1);
    c[2] = sci_argnum("color", nin, in, 2);
  }
  c[0] /= 255;
  c[1] /= 255;
  c[2] /= 255;
  out[0] = oc_scalar(sci_cfind(sci_cur_figure(), c, 1));
}
SCH(uigetcolor) { /* rgb = uigetcolor([title,] [default]) or [r, g, b] = uigetcolor(...); 0..255, [] when cancelled */
  double d[3] = {0, 0, 0};
  int k, n = 0;
  OV *msg = NULL, *lab, *def, *r;
  SCI_PRO;
  sci_gfx_init();
  for (k = 0; k < nin; k++) {
    if (sci_isstr1(in[k])) msg = in[k];
    else if (SCI_NUM(in[k])) {
      if (oc_numel(in[k]) == 3) n = sci_nums(in[k], d, 3);
      else if (oc_numel(in[k]) == 1 && n < 3) d[n++] = in[k]->re[0];
    }
  }
  lab = sci_smat(3, 1);
  def = sci_smat(3, 1);
  for (k = 0; k < 3; k++) {
    char t[32];
    sci_sset(lab, k, k == 0 ? "Red (0-255)" : k == 1 ? "Green (0-255)" : "Blue (0-255)");
    snprintf(t, sizeof t, "%g", d[k]);
    sci_sset(def, k, t);
  }
  r = sci_dlg_fields(msg, lab, def);
  n = oc_numel(r) == 3;
  for (k = 0; n && k < 3; k++) {
    char *t = sci_sget(r, k);
    d[k] = strtod(t, NULL);
    d[k] = d[k] < 0 ? 0 : d[k] > 255 ? 255 : floor(d[k] + 0.5);
    free(t);
  }
  if (nout < 2) out[0] = n ? sci_rowv(3, d) : oc_empty();
  else
    for (k = 0; k < 3 && k < nout; k++) out[k] = n ? oc_scalar(d[k]) : oc_empty();
  oc_unref(r);
  oc_unref(lab);
  oc_unref(def);
}
SCH(name2rgb) {
  double c[3];
  char *s = sci_argstr("name2rgb", nin, in, 0);
  SCI_PRO;
  out[0] = sci_name2rgb(s, c) ? sci_rowv(3, c) : oc_empty();
  free(s);
}
/* %sci_grp(): start of a plotting command. The axes become visible, auto_clear is honoured, and what is
   drawn until the next command is collected in one compound. */
SCH(grp) {
  gui_obj *a = sci_cur_axes();
  int plain = nin && !sci_istrue(in[0]); /* xpoly, xstring ...: neither shown axes nor new bounds */
  SCI_PRO;
  if (plain && gui_get(a, "__s_default") && !gui_get(a, "__s_frozen") && gui_is(a, "XLimMode", "auto")) {
    static const char *const lm[] = {"XLim", "YLim"};
    int k;
    for (k = 0; k < 2; k++) {
      OV *l = sci_pdefault("v:0 1");
      gui_set(a, lm[k], l);
      oc_unref(l);
    }
    gui_put(a, "__s_frozen", oc_scalar(1));
  }
  if (!plain && gui_get(a, "__s_frozen")) {
    gui_unput(a, "__s_frozen");
    gui_put(a, "XLimMode", oc_str("auto"));
    gui_put(a, "YLimMode", oc_str("auto"));
  }
  if (!plain && gui_get(a, "__s_default")) {
    gui_unput(a, "__s_default");
    gui_put(a, "Visible", oc_str("on"));
    gui_put(a, "Box", oc_str("on"));
  }
  if (sci_priv_is(a, "auto_clear", "on")) gui_cla(a, 0);
  gui_put(a, "NextPlot", oc_str("add"));
  sci_group = 0;
  sci_group_open = 1;
}
static int sci_mark_id;
static void sci_draw_begin(void) {
  sci_cur_axes();
  sci_mark_id = gui_next_id;
}
static void sci_draw_end(void) { /* new objects of the current axes join the compound */
  gui_obj *a = sci_cur_axes(), *g;
  int k, from = sci_mark_id, n = 0;
  double last = 0;
  for (k = 0; k < a->nkids; k++) {
    gui_obj *c = a->kids[k];
    if (!c->alive || sci_is_label(c) || -c->h - 0.5 < from || gui_get(c, "__s_group")) continue;
    if (c->type == GT_LINE || c->type == GT_PATCH) {
      OV *m, *w;
      g = sci_group_open && sci_group ? sci_member(sci_group) : NULL;
      if (!g) {
        g = gui_new(GT_HGGROUP, a);
        gui_put(g, "__s_members", oc_empty());
        gui_put(g, "HandleVisibility", oc_str("off"));
        sci_group = g->h;
      }
      m = gui_get(g, "__s_members");
      w = oc_alloc(OC_DOUBLE, 1, oc_numel(m) + 1);
      memcpy(w->re, m->re, sizeof(double) * (size_t)oc_numel(m));
      w->re[oc_numel(m)] = c->h;
      gui_put(g, "__s_members", w);
      gui_put(c, "__s_group", oc_scalar(g->h));
      last = g->h;
    } else if (c->type != GT_HGGROUP || !last)
      last = c->h;
    n++;
  }
  if (last != 0) sci_entity = last;
}
/* %sci_ent(kind): the object drawn last stands alone (xpoly, xstring, xrect, plot3d ...) */
SCH(ent) {
  gui_obj *g = sci_member(sci_group), *o = NULL;
  SCI_PRO;
  if (g && sci_is_group(g)) {
    OV *m = oc_ref(gui_get(g, "__s_members"));
    oc_idx i;
    for (i = 0; i < oc_numel(m); i++) {
      gui_obj *c = sci_member(m->re[i]);
      if (!c) continue;
      gui_unput(c, "__s_group");
      o = c;
    }
    gui_put(g, "__s_members", oc_empty());
    gui_delete(g);
    oc_unref(m);
  }
  sci_group = 0;
  if (!o) o = sci_member(sci_entity);
  if (o) {
    if (nin && sci_ovstr_is(in[0], "rect")) gui_put(o, "__s_rect", oc_scalar(1));
    sci_entity = o->h;
    out[0] = sci_hov(o);
  } else
    out[0] = oc_empty();
}

/* ------------------------------------------------------------------ adapters: %gui_name calls the core's builtin */
static void sci_gui_call(oc_fn f, const char *name, int nin, OV **in, int nout, OV **out) {
  OV *a[64];
  int i;
  static const char *const plain[] = {"title", "xlabel", "ylabel", "zlabel", "legend", "grid", "axis", "xlim", "ylim", "colorbar", "colormap", "view", "print", "subplot", "hold", "text", NULL};
  sci_gfx_init();
  if (nin > 64) oc_error("%s: Wrong number of input arguments.", name);
  sci_draw_begin();
  for (i = 0; i < nin; i++) { /* handles are plain numbers for the core */
    if (in[i]->sk == SK_HANDLE) {
      a[i] = oc_copy(in[i]);
      a[i]->sk = 0;
    } else
      a[i] = oc_ref(in[i]);
  }
  sci_via(f, name, nin, a, nout, out);
  for (i = 0; i < nin; i++) oc_unref(a[i]);
  for (i = 0; plain[i] && strcmp(plain[i], name); i++) {}
  if (!plain[i] || !strcmp(name, "text")) sci_draw_end();
  if (!strcmp(name, "subplot")) {
    gui_obj *ax = sci_cur_axes();
    gui_put(ax, "NextPlot", oc_str("add"));
    sci_entity = ax->h;
  }
}
#define SCI_GUI(name) \
  void sci_gui_##name(OV *const *caps, int nin, OV **in, int nout, OV **out) { \
    (void)caps; \
    sci_gui_call(oc_bi_##name, #name, nin, in, nout, out); \
  }
#define SCI_HG(name, sym)
#define SCI_HGA(name, sym)
#include "../sci_gui.def"
#undef SCI_GUI
#undef SCI_HG
#undef SCI_HGA

/* gcbo, gcbf */
static OV *sci_gcbo(int fig) {
  gui_obj *o = gui_ncbo > 0 && gui_ncbo <= 64 ? gui_cbo_stack[gui_ncbo - 1] : NULL;
  if (o && fig) o = gui_figure_of(o);
  return o && o->alive ? sci_hov(o) : oc_empty();
}

/* ------------------------------------------------------------------ display */
static const char sci_d_fig[] = "children figure_position figure_size axes_size auto_resize viewport figure_name figure_id info_message color_map pixel_drawing_mode anti_aliasing immediate_drawing background visible rotation_style event_handler event_handler_enable user_data resizefcn closerequestfcn resize toolbar toolbar_visible menubar menubar_visible infobar_visible dockable layout layout_options default_axes icon tag";
static const char sci_d_axes[] = "parent children  visible axes_visible axes_reverse grid grid_position grid_thickness grid_style x_location y_location title x_label y_label z_label auto_ticks x_ticks y_ticks z_ticks ticks_format ticks_st box filled sub_ticks font_style font_size font_color fractional_font  isoview cube_scaling view rotation_angles log_flags tight_limits data_bounds zoom_box margins auto_margins axes_bounds  auto_clear auto_scale auto_stretch  color_map hidden_axis_color hiddencolor line_mode line_style thickness mark_mode mark_style mark_size_unit mark_size mark_foreground mark_background foreground background arc_drawing_method clip_state clip_box user_data tag";
static const char sci_d_line[] = "parent children datatips datatip_display_mode display_function display_function_data visible data closed line_mode fill_mode line_style thickness arrow_size_factor polyline_style foreground background interp_color_vector interp_color_mode colors mark_mode mark_style mark_size_unit mark_size mark_foreground mark_background mark_offset mark_stride x_shift y_shift z_shift bar_width clip_state clip_box user_data tag";
static const char sci_d_label[] = "parent visible text interpreter font_foreground foreground background fill_mode font_style font_size fractional_font font_angle auto_position position auto_rotation user_data tag";
static const char sci_d_text[] = "parent children visible text interpreter alignment data text_box text_box_mode foreground font_style font_size font_angle box line_mode fill_mode font_foreground background clip_state clip_box user_data tag";
static const char sci_d_group[] = "parent children visible user_data tag";
static const char sci_d_menu[] = "Parent Children Enable Foregroundcolor Label Handle_Visible Visible Callback Callback_Type Checked Icon TooltipString Userdata Tag";
static const char sci_d_uic[] = "Parent Children Style BackgroundColor Callback Callback_Type Constraints Enable FontAngle FontName FontSize FontUnits FontWeight ForegroundColor HorizontalAlignment Icon Margins Max Min Position Relief SliderStep String Tag TooltipString Units Userdata Value VerticalAlignment Visible";
static const char sci_d_surf[] = "parent children visible surface_mode foreground thickness mark_mode mark_style mark_size_unit mark_size mark_foreground mark_background data color_mode color_flag hiddencolor clip_state clip_box user_data tag";

static void sci_handle_body(const OV *v) {
  gui_obj *o;
  const char *l;
  if (oc_numel(v) != 1) {
    oc_idx i, j;
    for (i = 0; i < v->r; i++) {
      printf("  ");
      for (j = 0; j < v->c; j++) {
        o = sci_member(v->re[j * v->r + i]);
        printf("%s ", o ? sci_htype(o) : "deleted");
      }
      printf("\n");
    }
    return;
  }
  o = sci_member(v->re[0]);
  if (!o) return;
  l = o->type == GT_FIGURE ? sci_d_fig : o->type == GT_AXES ? sci_d_axes : o->type == GT_TEXT ? (sci_is_label(o) ? sci_d_label : sci_d_text)
      : o->type == GT_HGGROUP ? sci_d_group : o->type == GT_UIMENU ? sci_d_menu : o->type == GT_SURFACE ? sci_d_surf : sci_is_uic(o) ? sci_d_uic : sci_d_line;
  while (*l) {
    char n[40];
    size_t k = strcspn(l, " ");
    OV *p;
    if (!k) { /* a blank line of the listing */
      printf("  \n");
      l++;
      continue;
    }
    memcpy(n, l, k);
    n[k] = 0;
    l += k;
    if (*l) l++;
    if ((!strcmp(n, "Max") || !strcmp(n, "Min") || !strcmp(n, "SliderStep") || !strcmp(n, "Value")) &&
        !(o->type == GT_UICONTROL && gui_style(o) != US_PUSH && gui_style(o) != US_TEXT))
      continue;
    if ((p = sci_hget1(o, n)) == NULL) continue;
    if (p->sk == SK_HANDLE) {
      if (oc_numel(p) == 1) printf("  %s: [%s]\n", n, sci_hname(p));
      else printf("  %s: [%lldx%lld handle]\n", n, (long long)p->r, (long long)p->c);
    } else if (SCI_ISTL(p)) printf("  %s: (%s tlist)\n", n, sci_tltype(p));
    else {
      char *t = oc_numel(p) == 0 ? oc_strdup("[]") : sci_expr(p, 0, 40);
      if (t) printf("  %s = %s\n", n, t);
      else printf("  %s: [%s %s]\n", n, sci_dims(p), sci_tyname(p));
      free(t);
    }
    oc_unref(p);
  }
}

/* test hook: %gui_inject(fig, kind, ...) as the core's __gui_inject__, and "click", x, y */
SCH(inject) {
  OV *a[16];
  int i;
  SCI_PRO;
  for (i = 0; i < nin && i < 16; i++) {
    a[i] = in[i]->sk == SK_HANDLE ? oc_copy(in[i]) : sci_to_oct(in[i]);
    if (in[i]->sk == SK_HANDLE) a[i]->sk = 0;
  }
  sci_layout_figure(sci_hobj(in[0], 0));
  if (nin > 3 && sci_ovstr_is(in[1], "click")) {
    oc_set(&a[1], oc_str("mousedown"));
    oc_bi___gui_inject__(NULL, nin, a, 0, NULL);
    oc_set(&a[1], oc_str("mouseup"));
  }
  oc_bi___gui_inject__(NULL, nin, a, 0, NULL);
  for (i = 0; i < nin && i < 16; i++) oc_unref(a[i]);
}
