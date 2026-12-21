/*
 * octrt_sci.h - Scilab semantics on top of the octrt value model.
 *
 * Compiled in only when the program is a Scilab program (OCTC_SCILAB), so Octave programs carry
 * none of it. Scilab types map onto OV like this (OV.sk tells them apart):
 *
 *   double, boolean, intN     OC_DOUBLE / OC_LOGICAL / OC_INTn          sk 0
 *   string matrix             OC_CELL whose elements are OC_CHAR rows   SK_STR
 *   polynomial matrix         OC_CELL of ascending coefficient rows     SK_POLY, variable in OV.pv
 *   list / tlist / mlist      1xn OC_CELL                               SK_LIST / SK_TLIST / SK_MLIST
 *   rational, state space     tlist "r" and "lss", as in Scilab
 *   struct, cell, function    OC_STRUCT, OC_CELL, OC_FUNC               sk 0
 *   graphic handles           OC_DOUBLE                                 SK_HANDLE
 *
 * The compiler keeps emitting oc_* operations; octc_sci_begin.h-style macros at the top of the
 * program part (see Gen::run) route them to the sci_* functions below.
 * SPDX-License-Identifier: MIT
 */
#ifndef OCTRT_SCI_H
#define OCTRT_SCI_H

enum { SK_NONE = 0, SK_STR, SK_POLY, SK_LIST, SK_TLIST, SK_MLIST, SK_NAMED, SK_VOID, SK_NULL,
       SK_IMPL /* a:b:c with a bound that contains $, as a cell {a, b, c} */,
       SK_HANDLE /* graphic handles: OC_DOUBLE holding the handle numbers of the GUI runtime */ };

/* variables: a name without a value here is looked up in the calling contexts, then among functions */
OV *sci_var_at(OV *v, const char *name, int line, int col);
OV *sci_lookup(const char *name);
OV *sci_const(const char *name);               /* %pi, %e, %s, ... or NULL */
void sci_fetch(OV **slot, const char *name);   /* before x(i) = v: start from the caller's x */
void sci_range_check(OV *a, OV *b, OV *c, int *cls); /* bounds of a for loop over a:b:c */
OV *sci_named(const char *name, OV *v);        /* f(name=value) argument */
void sci_bind(const char *fname, int nin, OV **in, int np, const char *const *pn, const int *slot, OV **L, int vararg);
OV *sci_varargs(int nin, OV **in, int np);
void sci_need_out(OV **out, int i, OV *v, const char *vname, const char *fname, int required);
void sci_stmt_id(const char *name, OV **ans, int print);
void sci_store_ans(OV **ans, OV *v, int print);

OV *sci_strn(const char *s, size_t n);
OV *sci_binary(int op, OV *a, OV *b);
OV *sci_unary(int op, OV *a);
OV *sci_range(OV *a, OV *b, OV *c);
OV *sci_horzcat(int n, OV **v);
OV *sci_vertcat(int n, OV **v);
OV *sci_index(OV *x, int n, OV **idx);
OV *sci_index_named(OV *x, int n, OV **idx, const char *name);
OV *sci_brace(OV *x, int n, OV **idx);
int sci_index_list(OV *x, int n, OV **idx, OV ***out);
int sci_brace_list(OV *x, int n, OV **idx, OV ***out);
void sci_index_multi(OV *x, int n, OV **idx, int nout, OV **out);
OV *sci_field(OV *x, const char *name);
OV *sci_end(OV *x, int k, int n);
OV *sci_part_base(OV *s);
void sci_assign(OV **slot, int depth, const oc_sub *subs, OV *rhs);
OV *sci_peek(OV *x, int depth, const oc_sub *subs);
void sci_display(OV *v, const char *name);
int sci_istrue(const OV *v);
int sci_switch_match(OV *v, OV *c);
OV *sci_index_cols(const OV *x, oc_idx k);
oc_idx sci_iter_count(const OV *x);
OV *sci_call1(oc_fn f, const char *name, int nin, OV **in);
OV *sci_call_named(const char *name, int nin, OV **in);
void sci_calln(oc_fn f, const char *name, int nin, OV **in, int nout, OV **out);
OC_NORETURN void sci_undefined(const char *name);
void sci_error_report(const char *msg);        /* uncaught error: Scilab's traceback on stderr */
int sci_errcode(void);

/* declaration lines of the compiled functions, "[r]=\001(x)"; set by the program */
typedef struct { const char *name, *sig; } sci_sig;
extern const sci_sig *oc_sci_sigs;
extern int oc_sci_nsigs;
oc_fn sci_lookup_builtin(const char *name);

/* callbacks: Scilab instructions given as text, compiled into functions by octc */
typedef struct { const char *text; oc_fn fn; } sci_cb_entry;
extern const sci_cb_entry *oc_sci_cbs;
extern int oc_sci_ncbs;
void sci_cb_store(const char *name, OV *v);    /* a variable assigned by a callback goes to the running context */
extern int sci_aborting;                       /* abort was executed: unwind to the top level */
OC_NORETURN void sci_abort_exit(void);
void sci_script_end(void);                     /* the script is done: serve its windows while its variables live */
#if defined(OCTC_GUI) && OCTC_GUI
void sci_poll(void);
#define SCI_POLL() sci_poll()
#else
#define SCI_POLL() ((void)0)
#endif

#define SCI_FN(name, sym) void sci_bi_##sym(OV *const *caps, int nin, OV **in, int nout, OV **out);
#define SCI_OCT(name, fn) void sci_oa_##name(OV *const *caps, int nin, OV **in, int nout, OV **out);
#include "sci_builtins.def"
#undef SCI_FN
#undef SCI_OCT
#define SCI_GUI(name) void sci_gui_##name(OV *const *caps, int nin, OV **in, int nout, OV **out);
#define SCI_HGA(name, sym)
#define SCI_HG(name, sym) void sci_hg_##sym(OV *const *caps, int nin, OV **in, int nout, OV **out);
#include "sci_gui.def"
#undef SCI_GUI
#undef SCI_HG
#undef SCI_HGA
#endif
