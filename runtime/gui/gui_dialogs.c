/*
 * gui_dialogs.c - file choosers and standard dialogs (msgbox, errordlg, warndlg,
 * helpdlg, questdlg, inputdlg, listdlg), copyobj and isguirunning.
 * Dialogs are ordinary figures built from uicontrols, so they look the same on
 * every platform; file choosers use the native dialog when the backend has one.
 */

static void gui_dlg_button_cb(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  gui_obj *b, *f;
  (void)caps;
  (void)nout;
  (void)out;
  if (nin < 1 || !gui_is_handle_ov(in[0])) return;
  b = gui_from_handle(in[0]->re[0]);
  f = gui_figure_of(b);
  if (!f) return;
  gui_put(f, "__dlg_result__", oc_ref(gui_get(b, "UserData")));
  f->resumed = 1;
}

static void gui_dlg_close_cb(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  gui_obj *f;
  (void)caps;
  (void)nout;
  (void)out;
  if (nin < 1 || !gui_is_handle_ov(in[0])) return;
  f = gui_figure_of(gui_from_handle(in[0]->re[0]));
  if (f) f->resumed = 1;
}

static void gui_dlg_ok_delete_cb(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  gui_obj *f;
  (void)caps;
  (void)nout;
  (void)out;
  if (nin < 1 || !gui_is_handle_ov(in[0])) return;
  f = gui_figure_of(gui_from_handle(in[0]->re[0]));
  if (f) gui_delete(f);
}

static void gui_dlg_key_cb(OV *const *caps, int nin, OV **in, int nout, OV **out) {
  gui_obj *f;
  OV *key;
  char *k;
  (void)caps;
  (void)nout;
  (void)out;
  if (nin < 2 || !gui_is_handle_ov(in[0]) || in[1]->cls != OC_STRUCT) return;
  f = gui_figure_of(gui_from_handle(in[0]->re[0]));
  key = oc_struct_get(in[1], 0, "Key");
  if (!f || !key) return;
  k = oc_to_cstr(key);
  if (!strcmp(k, "escape")) f->resumed = 1;
  else if (!strcmp(k, "return")) {
    OV *def = gui_get(f, "__dlg_default__");
    if (def) gui_put(f, "__dlg_result__", oc_ref(def));
    f->resumed = 1;
  }
  free(k);
}

static gui_obj *gui_dlg_ctl(gui_obj *parent, const char *style, const char *str, double x, double y, double w, double h) {
  gui_obj *c = gui_new(GT_UICONTROL, parent);
  double bg[3];
  gui_put(c, "Style", oc_str(style));
  gui_put(c, "String", oc_str(str));
  gui_put(c, "Position", gui_vecv(4, (double[4]){x, y, w, h}));
  gui_put(c, "FontSize", oc_scalar(10));
  if (gui_color(gui_figure_of(parent), "Color", bg) && (!strcmp(style, "text"))) gui_put(c, "BackgroundColor", gui_rgbv(bg[0], bg[1], bg[2]));
  if (!strcmp(style, "edit") || !strcmp(style, "listbox")) {
    gui_put(c, "BackgroundColor", gui_rgbv(1, 1, 1));
    gui_put(c, "HorizontalAlignment", oc_str("left"));
  }
  if (!strcmp(style, "text")) gui_put(c, "HorizontalAlignment", oc_str("left"));
  return c;
}

/* wrap text to a width; returns malloc'd string with '\n' line breaks and the line count */
static char *gui_wrap(gf_face *f, double px, const char *s, double maxw, int *nlines, double *wmax) {
  size_t n = strlen(s), cap = n * 2 + 16, o = 0;
  char *out = (char *)oc_malloc(cap), line[2048];
  size_t ll = 0;
  const char *p = s;
  *nlines = 1;
  *wmax = 0;
  out[0] = 0;
  while (*p) {
    const char *wend = p;
    char word[512];
    size_t wl;
    if (*p == '\n') {
      double w = gf_text_width(f, px, line, (int)ll);
      if (w > *wmax) *wmax = w;
      memcpy(out + o, line, ll);
      o += ll;
      out[o++] = '\n';
      ll = 0;
      (*nlines)++;
      p++;
      continue;
    }
    while (*wend && *wend != ' ' && *wend != '\n') wend++;
    wl = (size_t)(wend - p);
    if (wl > sizeof word - 1) wl = sizeof word - 1;
    memcpy(word, p, wl);
    word[wl] = 0;
    {
      char tmp[2600];
      size_t tl = 0;
      double w;
      if (ll) {
        memcpy(tmp, line, ll);
        tl = ll;
        tmp[tl++] = ' ';
      }
      memcpy(tmp + tl, word, wl);
      tl += wl;
      tmp[tl] = 0;
      w = gf_text_width(f, px, tmp, (int)tl);
      if (w > maxw && ll) {
        double w0 = gf_text_width(f, px, line, (int)ll);
        if (w0 > *wmax) *wmax = w0;
        if (o + ll + 2 >= cap) {
          cap = cap * 2 + ll + 16;
          out = (char *)oc_realloc(out, cap);
        }
        memcpy(out + o, line, ll);
        o += ll;
        out[o++] = '\n';
        (*nlines)++;
        memcpy(line, word, wl);
        ll = wl;
      } else if (tl < sizeof line) {
        memcpy(line, tmp, tl);
        ll = tl;
      }
    }
    p = wend;
    while (*p == ' ') p++;
  }
  {
    double w = gf_text_width(f, px, line, (int)ll);
    if (w > *wmax) *wmax = w;
  }
  if (o + ll + 1 >= cap) out = (char *)oc_realloc(out, o + ll + 2);
  memcpy(out + o, line, ll);
  o += ll;
  out[o] = 0;
  return out;
}

static char *gui_ov_text_lines(OV *v) {
  /* char row / char matrix / cellstr -> '\n'-joined UTF-8 */
  if (!v) return oc_strdup("");
  if (v->cls == OC_CELL) {
    size_t len = 0;
    char *r = oc_strdup("");
    oc_idx k;
    for (k = 0; k < oc_numel(v); k++) {
      char *s = gui_ov_text_row(v->cell[k], 0);
      size_t l = strlen(s);
      r = (char *)oc_realloc(r, len + l + 2);
      if (k) r[len++] = '\n';
      memcpy(r + len, s, l + 1);
      len += l;
      free(s);
    }
    return r;
  }
  if (v->cls == OC_CHAR && v->r > 1) {
    size_t len = 0;
    char *r = oc_strdup("");
    oc_idx k;
    for (k = 0; k < v->r; k++) {
      char *s = gui_ov_text_row(v, k);
      size_t l = strlen(s);
      r = (char *)oc_realloc(r, len + l + 2);
      if (k) r[len++] = '\n';
      memcpy(r + len, s, l + 1);
      len += l;
      free(s);
    }
    return r;
  }
  return gui_ov_text_row(v, 0);
}

/* Build a dialog figure: message, optional edit fields / list, buttons.
   Returns the figure; buttons carry UserData = index (1-based). */
static gui_obj *gui_dlg_build(const char *title, const char *msg, int nbtn, const char **btns, int defbtn,
                              int nedit, const char **prompts, const char **defs, int nlist, const char **items,
                              int multi, gui_obj **edits, gui_obj **list, int modal) {
  gui_obj *f;
  gf_face *face = gf_get("*", 0);
  double px = 10 * 96.0 / 72.0, lh = (gf_ascent(face, px) + gf_descent(face, px)) * 1.15, wmax = 0, W, H, y;
  int nl = 0, k;
  char *wrapped = msg && msg[0] ? gui_wrap(face, px, msg, 420, &nl, &wmax) : NULL;
  double bw = 88, bh = 28, gap = 8, pad = 16;
  int sw = 1920, sh = 1080;
  OV *cb = oc_fhandle(gui_dlg_button_cb, "__dlg_button__");
  W = fmax(wmax + 2 * pad, nbtn * (bw + gap) - gap + 2 * pad);
  if (nedit > 0) {
    for (k = 0; k < nedit; k++) {
      double tw = gf_text_width(face, px, prompts[k], -1) + 2 * pad;
      if (tw > W) W = tw;
    }
    if (W < 320) W = 320;
  }
  if (nlist > 0) {
    for (k = 0; k < nlist; k++) {
      double tw = gf_text_width(face, px, items[k], -1) + 2 * pad + 30;
      if (tw > W) W = tw;
    }
    if (W < 260) W = 260;
  }
  if (W < 240) W = 240;
  if (W > 640) W = 640;
  H = pad + (wrapped ? nl * lh + 12 : 0) + nedit * (lh + 34) + (nlist > 0 ? fmin(nlist, 12) * lh * 1.35 + 16 : 0) + bh +
      pad;
  gui_init();
  if (gui_display == 1) gb_screen_size(&sw, &sh);
  f = gui_new(GT_FIGURE, gui_root());
  gui_put(f, "Name", oc_str(title));
  gui_put(f, "NumberTitle", oc_str("off"));
  gui_put(f, "MenuBar", oc_str("none"));
  gui_put(f, "Resize", oc_str("off"));
  gui_put(f, "WindowStyle", oc_str(modal ? "modal" : "normal"));
  gui_put(f, "Color", gui_rgbv(0.97, 0.97, 0.975));
  gui_put(f, "HandleVisibility", oc_str("callback"));
  gui_put(f, "Visible", oc_str("off"));
  gui_put(f, "Position", gui_vecv(4, (double[4]){floor((sw - W) / 2), floor((sh - H) / 2), W, H}));
  gui_put(f, "CloseRequestFcn", oc_fhandle(gui_dlg_close_cb, "__dlg_close__"));
  gui_put(f, "KeyPressFcn", oc_fhandle(gui_dlg_key_cb, "__dlg_key__"));
  if (defbtn >= 1) gui_put(f, "__dlg_default__", oc_scalar(defbtn));
  y = H - pad;
  if (wrapped) {
    gui_obj *t;
    y -= nl * lh + 4;
    t = gui_dlg_ctl(f, "text", wrapped, pad, y, W - 2 * pad, nl * lh + 4);
    (void)t;
    y -= 8;
  }
  for (k = 0; k < nedit; k++) {
    y -= lh + 2;
    gui_dlg_ctl(f, "text", prompts[k], pad, y, W - 2 * pad, lh + 2);
    y -= 28;
    edits[k] = gui_dlg_ctl(f, "edit", defs ? defs[k] : "", pad, y, W - 2 * pad, 26);
    y -= 4;
  }
  if (nlist > 0) {
    double lhh = fmin(nlist, 12) * lh * 1.35 + 6;
    OV *c = oc_cell_new(nlist, 1);
    y -= lhh + 4;
    *list = gui_dlg_ctl(f, "listbox", "", pad, y, W - 2 * pad, lhh);
    for (k = 0; k < nlist; k++) {
      oc_unref(c->cell[k]);
      c->cell[k] = oc_str(items[k]);
    }
    gui_put(*list, "String", c);
    gui_put(*list, "Value", oc_scalar(1));
    if (multi) gui_put(*list, "Max", oc_scalar(2));
  }
  for (k = 0; k < nbtn; k++) {
    double x = W - pad - (nbtn - k) * (bw + gap) + gap;
    gui_obj *b = gui_dlg_ctl(f, "pushbutton", btns[k], x, pad, bw, bh);
    gui_put(b, "UserData", oc_scalar(k + 1));
    gui_put(b, "Callback", oc_ref(cb));
    if (k + 1 == defbtn) {
      gui_put(b, "BackgroundColor", gui_rgbv(gui_accent[0], gui_accent[1], gui_accent[2]));
      gui_put(b, "ForegroundColor", gui_rgbv(1, 1, 1));
    }
  }
  oc_unref(cb);
  free(wrapped);
  gui_put(f, "Visible", oc_str("on"));
  gui_fig_ensure_window(f);
  if (f->win) gb_raise(f->win);
  if (nedit > 0) gui_set_focus(f, edits[0]);
  return f;
}

/* run a modal dialog; returns pressed button index (0 = closed) */
static int gui_dlg_run(gui_obj *f) {
  double h = f->h;
  int r = 0;
  OV *res;
  f->resumed = 0;
  gui_flush(0);
  while (gui_display == 1) {
    gui_obj *g = gui_from_handle(h);
    if (!g || g != f || !f->alive || f->resumed) break;
    gb_poll(gui_next_timer());
    gui_timers();
    gui_flush(0);
  }
  if (f->alive) {
    res = gui_get(f, "__dlg_result__");
    if (res && oc_hasdata_cls(res->cls) && oc_numel(res) == 1) r = (int)res->re[0];
  }
  return r;
}

static char *gui_str_arg(int nin, OV **in, int k, const char *def) {
  if (k < nin && in[k]->cls == OC_CHAR) return gui_ov_text_lines(in[k]);
  if (k < nin && in[k]->cls == OC_CELL) return gui_ov_text_lines(in[k]);
  return oc_strdup(def);
}

static void gui_msgbox_impl(int nin, OV **in, int nout, OV **out, const char *deftitle, const char *prefix) {
  char *msg = gui_str_arg(nin, in, 0, ""), *title = gui_str_arg(nin, in, 1, deftitle);
  const char *btn[1] = {"OK"};
  gui_obj *f;
  int modal = 0, k;
  gui_hooks_install();
  for (k = 2; k < nin; k++)
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "modal")) modal = 1;
      free(s);
    }
  gui_init();
  if (gui_display != 1) {
    fflush(oc_fid_file(1));
    fprintf(stderr, "%s%s\n", prefix, msg);
    free(msg);
    free(title);
    if (nout > 0) out[0] = oc_empty();
    return;
  }
  f = gui_dlg_build(title, msg, 1, btn, 1, 0, NULL, NULL, 0, NULL, 0, NULL, NULL, modal);
  {
    int i;
    for (i = 0; i < f->nkids; i++)
      if (f->kids[i]->type == GT_UICONTROL && gui_style(f->kids[i]) == US_PUSH)
        gui_put(f->kids[i], "Callback", oc_fhandle(gui_dlg_ok_delete_cb, "__dlg_ok__"));
    gui_put(f, "CloseRequestFcn", oc_str("closereq"));
  }
  if (modal) {
    double h = f->h;
    while (gui_from_handle(h)) {
      gb_poll(gui_next_timer());
      gui_timers();
      gui_flush(0);
    }
  }
  free(msg);
  free(title);
  if (nout > 0) out[0] = gui_from_handle(f->h) ? oc_scalar(f->h) : oc_empty();
}

OCB(msgbox) { OC_BI_PROLOGUE; gui_msgbox_impl(nin, in, nout, out, "", ""); }
OCB(errordlg) { OC_BI_PROLOGUE; gui_msgbox_impl(nin, in, nout, out, "Error Dialog", "error: "); }
OCB(warndlg) { OC_BI_PROLOGUE; gui_msgbox_impl(nin, in, nout, out, "Warning Dialog", "warning: "); }
OCB(helpdlg) { OC_BI_PROLOGUE; gui_msgbox_impl(nin, in, nout, out, "Help Dialog", ""); }

/* questdlg(question, title, btn1, btn2, btn3, default) */
OCB(questdlg) {
  char *q, *title, *b[3], *def = NULL;
  const char *btns[3];
  int nb = 0, k, defi = 1, r;
  gui_obj *f;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  q = gui_str_arg(nin, in, 0, "");
  title = gui_str_arg(nin, in, 1, "Question Dialog");
  if (nin <= 2) {
    b[0] = oc_strdup("Yes");
    b[1] = oc_strdup("No");
    b[2] = oc_strdup("Cancel");
    nb = 3;
    def = oc_strdup("Yes");
  } else {
    for (k = 2; k < nin - 1 && nb < 3; k++) b[nb++] = oc_to_cstr(in[k]);
    def = oc_to_cstr(in[nin - 1]);
    if (nin == 3) b[nb++] = oc_strdup(def);
  }
  for (k = 0; k < nb; k++) {
    btns[k] = b[k];
    if (!strcmp(b[k], def)) defi = k + 1;
  }
  gui_init();
  if (gui_display != 1) {
    out[0] = oc_str(def);
  } else {
    f = gui_dlg_build(title, q, nb, btns, defi, 0, NULL, NULL, 0, NULL, 0, NULL, NULL, 1);
    r = gui_dlg_run(f);
    out[0] = r >= 1 && r <= nb ? oc_str(b[r - 1]) : oc_str("");
    if (f->alive) gui_delete(f);
  }
  for (k = 0; k < nb; k++) free(b[k]);
  free(def);
  free(q);
  free(title);
}

/* inputdlg(prompt, title, rows, defaults) -> cellstr, {} on cancel */
OCB(inputdlg) {
  int n = 1, k, r;
  char **prompts, **defs;
  char *title;
  gui_obj *f, *edits[32];
  OV *res;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  if (nin >= 1 && in[0]->cls == OC_CELL) n = (int)oc_numel(in[0]);
  if (n > 32) n = 32;
  if (n < 1) n = 1;
  prompts = (char **)oc_malloc(sizeof(char *) * (size_t)n);
  defs = (char **)oc_malloc(sizeof(char *) * (size_t)n);
  for (k = 0; k < n; k++) {
    if (nin >= 1 && in[0]->cls == OC_CELL) prompts[k] = gui_ov_text_row(in[0]->cell[k], 0);
    else if (nin >= 1) prompts[k] = gui_ov_text_lines(in[0]);
    else prompts[k] = oc_strdup("Input:");
    if (nin >= 4 && in[3]->cls == OC_CELL && k < oc_numel(in[3])) defs[k] = gui_ov_text_row(in[3]->cell[k], 0);
    else defs[k] = oc_strdup("");
  }
  title = gui_str_arg(nin, in, 1, "Input Dialog");
  gui_init();
  if (gui_display != 1) {
    res = oc_cell_new(n, 1);
    for (k = 0; k < n; k++) {
      oc_unref(res->cell[k]);
      res->cell[k] = oc_str(defs[k]);
    }
  } else {
    const char *btns[2] = {"OK", "Cancel"};
    f = gui_dlg_build(title, NULL, 2, btns, 1, n, (const char **)prompts, (const char **)defs, 0, NULL, 0, edits, NULL,
                      1);
    r = gui_dlg_run(f);
    if (r == 1 && f->alive) {
      res = oc_cell_new(n, 1);
      for (k = 0; k < n; k++) {
        gui_edit_commit(f, edits[k], 0);
        oc_unref(res->cell[k]);
        res->cell[k] = edits[k]->ebuf ? oc_str(edits[k]->ebuf) : gui_get_value(edits[k], "String");
      }
    } else
      res = oc_cell_new(0, 0);
    if (f->alive) gui_delete(f);
  }
  for (k = 0; k < n; k++) {
    free(prompts[k]);
    free(defs[k]);
  }
  free(prompts);
  free(defs);
  free(title);
  out[0] = res;
}

/* listdlg('ListString', c, 'SelectionMode', m, 'Name', t, 'PromptString', p, 'InitialValue', v) */
OCB(listdlg) {
  OV *items = NULL, *initv = NULL;
  char *name = oc_strdup("Select Item"), *prompt = oc_strdup("");
  int multi = 1, k, n, r;
  char **its;
  gui_obj *f, *lst = NULL;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  for (k = 0; k + 1 < nin; k += 2) {
    char *p = oc_to_cstr(in[k]);
    if (gui_ieq(p, "ListString")) items = in[k + 1];
    else if (gui_ieq(p, "SelectionMode")) {
      char *m = oc_to_cstr(in[k + 1]);
      multi = !gui_ieq(m, "single");
      free(m);
    } else if (gui_ieq(p, "Name")) {
      free(name);
      name = oc_to_cstr(in[k + 1]);
    } else if (gui_ieq(p, "PromptString")) {
      free(prompt);
      prompt = gui_ov_text_lines(in[k + 1]);
    } else if (gui_ieq(p, "InitialValue"))
      initv = in[k + 1];
    free(p);
  }
  if (!items) oc_error("listdlg: missing ListString");
  n = items->cls == OC_CELL ? (int)oc_numel(items) : (int)items->r;
  its = (char **)oc_malloc(sizeof(char *) * (size_t)(n ? n : 1));
  for (k = 0; k < n; k++) its[k] = items->cls == OC_CELL ? gui_ov_text_row(items->cell[k], 0) : gui_ov_text_row(items, k);
  gui_init();
  if (gui_display != 1) {
    out[0] = initv ? oc_ref(initv) : oc_scalar(1);
    if (nout > 1) out[1] = oc_scalar(1);
  } else {
    const char *btns[2] = {"OK", "Cancel"};
    f = gui_dlg_build(name, prompt, 2, btns, 1, 0, NULL, NULL, n, (const char **)its, multi, NULL, &lst, 1);
    if (initv && lst) gui_put(lst, "Value", oc_ref(initv));
    r = gui_dlg_run(f);
    if (r == 1 && f->alive && lst) {
      out[0] = oc_ref(gui_get(lst, "Value"));
      if (nout > 1) out[1] = oc_scalar(1);
    } else {
      out[0] = oc_empty();
      if (nout > 1) out[1] = oc_scalar(0);
    }
    if (f->alive) gui_delete(f);
  }
  for (k = 0; k < n; k++) free(its[k]);
  free(its);
  free(name);
  free(prompt);
}

/* ------------------------------------------------------------------ file choosers */

static void gui_split_path(const char *full, OV **fname, OV **fpath) {
  const char *s1 = strrchr(full, '/'), *s2 = strrchr(full, '\\'), *s = s1 > s2 ? s1 : s2;
  if (!s) {
    *fname = oc_str(full);
    *fpath = oc_str("");
    return;
  }
  *fname = oc_str(s + 1);
  *fpath = oc_strn(full, (size_t)(s - full + 1));
}

/* one line of the filter list for gb_file_dialog: PATTERN and an optional description */
static void gui_add_filter(char *list, size_t cap, OV *pat, OV *desc) {
  char *p = oc_to_cstr(pat), *d = desc && desc->cls == OC_CHAR && !oc_isempty(desc) ? oc_to_cstr(desc) : NULL;
  size_t n = strlen(list), i;
  for (i = 0; p[i]; i++) if (p[i] == '\t' || p[i] == '\n') p[i] = ' ';
  for (i = 0; d && d[i]; i++) if (d[i] == '\t' || d[i] == '\n') d[i] = ' ';
  if (p[0] && n + strlen(p) + (d ? strlen(d) : 0) + 3 < cap)
    sprintf(list + n, "%s%s%s%s", n ? "\n" : "", p, d ? "\t" : "", d ? d : "");
  free(p);
  free(d);
}

/* [FNAME, FPATH, FLTIDX] = uigetfile (FLT, DIALOG_NAME, DEFAULT_FILE, "MultiSelect", MODE) and uiputfile */
static void gui_file_impl(int save, int nin, OV **in, int nout, OV **out) {
  static char chosen[65536];
  char filters[4096] = "", title[256], initial[1024] = "";
  const char *pattern = filters;
  int r, k, multi = 0, index = 1, npos = 0;
  gui_hooks_install();
  /* the properties follow the positional arguments */
  for (npos = 0; npos < nin && npos < 3; npos++)
    if (in[npos]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[npos]);
      int prop = gui_ieq(s, "MultiSelect") || gui_ieq(s, "Position");
      free(s);
      if (prop) break;
    }
  for (k = npos; k + 1 < nin; k += 2) {
    char *p, *v;
    if (in[k]->cls != OC_CHAR) oc_error("%s: PROPERTY arguments must be strings", save ? "uiputfile" : "uigetfile");
    p = oc_to_cstr(in[k]);
    if (gui_ieq(p, "MultiSelect") && in[k + 1]->cls == OC_CHAR) {
      v = oc_to_cstr(in[k + 1]);
      multi = !save && gui_ieq(v, "on");
      free(v);
    }
    free(p);
  }
  if (npos >= 1) {
    if (in[0]->cls == OC_CHAR && !oc_isempty(in[0])) gui_add_filter(filters, sizeof filters, in[0], NULL);
    else if (in[0]->cls == OC_CELL) { /* {'*.csv;*.txt', 'Data files'; ...} */
      for (k = 0; k < in[0]->r; k++)
        if (in[0]->cell[k]->cls == OC_CHAR)
          gui_add_filter(filters, sizeof filters, in[0]->cell[k], in[0]->c > 1 ? in[0]->cell[k + in[0]->r] : NULL);
    }
  }
  snprintf(title, sizeof title, "%s", save ? "Save File" : "Open File");
  if (npos >= 2) {
    char *s = oc_to_cstr(in[1]);
    if (s[0]) snprintf(title, sizeof title, "%s", s);
    free(s);
  }
  if (npos >= 3) {
    char *s = oc_to_cstr(in[2]);
    snprintf(initial, sizeof initial, "%s", s);
    free(s);
  }
  /* a pattern that is really a file name: "data.csv" */
  if (filters[0] && !strpbrk(filters, "*\n\t") && !initial[0]) {
    const char *dot;
    snprintf(initial, sizeof initial, "%s", filters);
    dot = strrchr(initial, '.');
    if (dot) snprintf(filters, sizeof filters, "*%s", dot);
    else filters[0] = 0;
  }
  gui_init();
  r = gui_display == 1 ? gb_file_dialog(save, title, filters, initial, multi, chosen, (int)sizeof chosen, &index) : -1;
  if (r == -1 && gui_display == 1) {
    /* no native chooser: ask for a path in a small dialog */
    const char *btns[2] = {"OK", "Cancel"};
    const char *prompts[1] = {"File name:"};
    const char *defs[1];
    gui_obj *edit[1], *f;
    char ext[64] = "";
    if (save && pattern[0] == '*' && pattern[1] == '.') snprintf(ext, sizeof ext, "%.*s", (int)strcspn(pattern + 1, ";\t\n"), pattern + 1);
    defs[0] = initial[0] ? initial : ext;
    f = gui_dlg_build(title, NULL, 2, btns, 1, 1, prompts, defs, 0, NULL, 0, edit, NULL, 1);
    k = gui_dlg_run(f);
    r = 0;
    if (k == 1 && f->alive && edit[0]->ebuf && edit[0]->ebuf[0]) {
      snprintf(chosen, sizeof chosen, "%s", edit[0]->ebuf);
      r = 1;
    }
    if (f->alive) gui_delete(f);
  } else if (r == -1) {
    static int warned;
    if (!warned) {
      warned = 1;
      fprintf(stderr, "warning: %s: no display available; returning cancel\n", save ? "uiputfile" : "uigetfile");
    }
    r = 0;
  }
  if (r == 1 && strchr(chosen, '\n')) { /* several files of one folder */
    int n = 1;
    char *p, *e;
    OV *names, *fp = NULL;
    for (p = chosen; *p; p++) n += *p == '\n';
    names = oc_alloc(OC_CELL, 1, n);
    for (p = chosen, k = 0; k < n; k++, p = e + 1) {
      OV *fn, *dir;
      e = p + strcspn(p, "\n");
      *e = 0;
      gui_split_path(p, &fn, &dir);
      oc_unref(names->cell[k]);
      names->cell[k] = fn;
      if (!fp) fp = dir;
      else oc_unref(dir);
    }
    out[0] = names;
    if (nout > 1) out[1] = fp;
    else oc_unref(fp);
    if (nout > 2) out[2] = oc_scalar(index);
  } else if (r == 1) {
    OV *fn, *fp;
    if (!strchr(chosen, '/') && !strchr(chosen, '\\')) {
      /* relative name: resolve against the current directory */
      char cwd[1024];
#ifdef _WIN32
      if (_getcwd(cwd, sizeof cwd)) {
        char full[2048];
        snprintf(full, sizeof full, "%s\\%s", cwd, chosen);
        snprintf(chosen, sizeof chosen, "%s", full);
      }
#else
      if (getcwd(cwd, sizeof cwd)) {
        char full[2048];
        snprintf(full, sizeof full, "%s/%s", cwd, chosen);
        snprintf(chosen, sizeof chosen, "%s", full);
      }
#endif
    }
    gui_split_path(chosen, &fn, &fp);
    out[0] = fn;
    if (nout > 1) out[1] = fp;
    else oc_unref(fp);
    if (nout > 2) out[2] = oc_scalar(index);
  } else {
    out[0] = oc_scalar(0);
    if (nout > 1) out[1] = oc_scalar(0);
    if (nout > 2) out[2] = oc_scalar(0);
  }
}

OCB(uiputfile) { OC_BI_PROLOGUE; gui_file_impl(1, nin, in, nout, out); }
OCB(uigetfile) { OC_BI_PROLOGUE; gui_file_impl(0, nin, in, nout, out); }

OCB(uigetdir) {
  const char *btns[2] = {"OK", "Cancel"};
  const char *prompts[1] = {"Folder:"};
  const char *defs[1];
  char *init = nin >= 1 ? oc_to_cstr(in[0]) : oc_strdup(".");
  char *title = nin >= 2 ? oc_to_cstr(in[1]) : oc_strdup("Select Folder");
  gui_obj *edit[1], *f;
  int k;
  OC_BI_PROLOGUE;
  gui_hooks_install();
  gui_init();
  defs[0] = init;
  out[0] = oc_scalar(0);
  if (gui_display == 1) {
    f = gui_dlg_build(title, NULL, 2, btns, 1, 1, prompts, defs, 0, NULL, 0, edit, NULL, 1);
    k = gui_dlg_run(f);
    if (k == 1 && f->alive && edit[0]->ebuf && edit[0]->ebuf[0]) {
      oc_unref(out[0]);
      out[0] = oc_str(edit[0]->ebuf);
    }
    if (f->alive) gui_delete(f);
  }
  free(init);
  free(title);
}

/* ------------------------------------------------------------------ copyobj, isguirunning */

typedef struct {
  double from, to;
} gui_hmap;

static gui_obj *gui_copy_tree(gui_obj *src, gui_obj *parent, gui_hmap *map, int *nmap, int cap) {
  gui_obj *dst = gui_new(src->type, parent);
  int k;
  for (k = 0; k < src->npr; k++) gui_put(dst, src->pr[k].name, oc_ref(src->pr[k].v));
  dst->color_index = src->color_index;
  if (*nmap < cap) {
    map[*nmap].from = src->h;
    map[*nmap].to = dst->h;
    (*nmap)++;
  }
  for (k = 0; k < src->nkids; k++)
    if (src->kids[k]->alive) gui_copy_tree(src->kids[k], dst, map, nmap, cap);
  return dst;
}

static void gui_remap(gui_obj *o, gui_hmap *map, int nmap) {
  static const char *props[] = {"Title", "XLabel", "YLabel", "ZLabel", "__handles__", "CurrentAxes", NULL};
  int k, j;
  for (k = 0; props[k]; k++) {
    OV *v = gui_get(o, props[k]);
    if (v && oc_hasdata_cls(v->cls) && v->cls != OC_CHAR && oc_numel(v) > 0) {
      OV *nv = oc_convert(v, OC_DOUBLE);
      oc_idx i;
      oc_unique(&nv);
      for (i = 0; i < oc_numel(nv); i++)
        for (j = 0; j < nmap; j++)
          if (nv->re[i] == map[j].from) nv->re[i] = map[j].to;
      gui_put(o, props[k], nv);
    }
  }
  for (k = 0; k < o->nkids; k++) gui_remap(o->kids[k], map, nmap);
}

OCB(copyobj) {
  gui_obj **hs, *parent;
  int n, k;
  OV *r;
  OC_BI_PROLOGUE;
  oc_nargchk("copyobj", nin, 1, 2);
  n = gui_handles(in[0], &hs, "copyobj");
  parent = nin == 2 ? gui_from_ov(in[1], "copyobj", 0) : NULL;
  r = oc_alloc(OC_DOUBLE, in[0]->r, in[0]->c);
  for (k = 0; k < n; k++) {
    gui_hmap map[4096];
    int nmap = 0;
    gui_obj *p = parent ? parent : hs[k]->parent, *c;
    if (hs[k]->type == GT_FIGURE) p = gui_root();
    c = gui_copy_tree(hs[k], p, map, &nmap, 4096);
    gui_remap(c, map, nmap);
    if (c->type == GT_FIGURE) {
      c->h = gui_new_figure_number();
      gui_put(c, "__guidata__", gui_get(hs[k], "__guidata__") ? oc_ref(gui_get(hs[k], "__guidata__")) : oc_empty());
      if (gui_on(c, "Visible")) gui_fig_ensure_window(c);
    }
    r->re[k] = c->h;
  }
  free(hs);
  out[0] = r;
}

OCB(isguirunning) {
  OC_BI_PROLOGUE;
  out[0] = oc_logical(0);
}
