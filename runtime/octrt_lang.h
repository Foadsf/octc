/*
 * octrt_lang.h - runtime support for language features: nested functions,
 * package/class dispatch and classdef objects.
 * SPDX-License-Identifier: MIT
 */
#ifndef OCTRT_LANG_H
#define OCTRT_LANG_H

/* Nested functions: `caps` of a nested function is an array of boxes, one per enclosing
 * function (innermost first); a box is a scalar OV whose `cell` field points at that
 * function's variable frame. */
void oc_box_init(OV *b, OV **frame);                       /* stack box (never freed) */
void oc_frame_pin(OV **frame);                             /* keep a frame alive past its function */
OV *oc_nest_handle(oc_fn f, const char *name, int ncap, OV *const *boxes);
OV *oc_call1c(oc_fn f, OV *const *caps, const char *name, int nin, OV **in);
void oc_callnc(oc_fn f, OV *const *caps, const char *name, int nin, OV **in, int nout, OV **out);

/* [c{1:n}] = f(...): number of targets selected by an index, and element-wise assignment */
oc_idx oc_cs_count(OV *idx, OV *base);
void oc_cs_assign(OV **slot, OV *idx, oc_idx q, OV *val);

/* ------------------------------------------------------------------ */
/* classdef                                                            */
/* A classdef object is an OV of class OC_OBJECT: 1x1, its properties are stored like the  */
/* fields of a scalar struct (nf / fn / sv) and the class descriptor lives in the `f` slot. */
/* ------------------------------------------------------------------ */
typedef struct OClass OClass;

#define OC_PROP_CONSTANT 1
#define OC_PROP_DEPENDENT 2
#define OC_PROP_HIDDEN 4
#define OC_PROP_TRANSIENT 8
#define OC_PROP_GET_PRIVATE 16
#define OC_PROP_GET_PROTECTED 32
#define OC_PROP_SET_PRIVATE 64
#define OC_PROP_SET_PROTECTED 128
#define OC_METH_STATIC 1
#define OC_METH_ABSTRACT 2
#define OC_METH_HIDDEN 4
#define OC_METH_PRIVATE 8
#define OC_METH_PROTECTED 16
#define OC_ACC_PRIVATE 0
#define OC_ACC_PROTECTED 0
#define OC_ACC_HIDDEN 0

OClass *oc_class_register(const char *name, int is_abstract, const char *supers, oc_fn ctor);
void oc_class_prop(OClass *c, const char *name, oc_fn init, int flags);
void oc_class_method(OClass *c, const char *name, oc_fn fn, int flags);
OClass *oc_class_get(const char *name);                    /* errors when unknown */
OV *oc_obj_new(OClass *c);

void oc_dispatch(const char *name, oc_fn fallback, int nin, OV **in, int nout, OV **out);
int oc_is_method_call(OV *x, const char *name);
OV *oc_obj_call1(OV *obj, const char *name, int nin, OV **in);
void oc_obj_call(OV *obj, const char *name, int nin, OV **in, int nout, OV **out);
void oc_obj_calln(OV *obj, const char *name, int nin, OV **in, int nout, OV **out);
OV *oc_super_call1(const char *cls, const char *method, int nin, OV **in);
void oc_super_calln(const char *cls, const char *method, int nin, OV **in, int nout, OV **out);

/* hooks used by the core operators */
OV *oc_obj_get(OV *obj, const char *name);                 /* obj.name (property or method call) */
void oc_obj_assign(OV **slot, int depth, const oc_sub *subs, OV *rhs);
OV *oc_obj_binary(int op, OV *a, OV *b);
OV *oc_obj_unary(int op, OV *a);
OV *oc_obj_index(OV *x, int n, OV **idx);
OV *oc_obj_brace(OV *x, int n, OV **idx);
OV *oc_obj_cat(const char *opname, int n, OV **v);
OV *oc_obj_end(OV *x, int k, int n);
int oc_obj_has_method(const OV *v, const char *name);
OV *oc_obj_copy(const OV *v);
void oc_obj_print(OV *v, const char *name, int indent);
void oc_obj_disp(OV *v);
const char *oc_obj_classname(const OV *v);
int oc_obj_isa(const OV *v, const char *cls);

void oc_obj_bi_class(OV **out, OV *x);
int oc_obj_bi_isa(OV *x, const char *cls);
void oc_obj_bi_delete(OV *x);
OV *oc_obj_bi_fieldnames(OV *x);

#endif

