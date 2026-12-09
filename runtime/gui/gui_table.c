/* gui_table.c - uitable (stub) */
static void gui_table_init(gui_obj *t) { (void)t; }
static void gui_paint_uitable(gui_obj *t, gcv *cv, gui_obj *fig) { (void)t; (void)cv; (void)fig; }
static void gui_table_event(gui_obj *fig, gui_obj *t, const gb_event *e) { (void)fig; (void)t; (void)e; }
OCB(uitable) { OC_BI_PROLOGUE; (void)in; (void)nin; if (nout > 0) out[0] = oc_empty(); }
