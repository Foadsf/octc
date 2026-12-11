/*
 * octrt_lang.c - runtime support for language features (see octrt_lang.h).
 * SPDX-License-Identifier: MIT
 */
#include "octrt.h"

/* ================================================================== */
/* Nested functions                                                    */
/* ================================================================== */
void oc_box_init(OV *b, OV **frame) {
  memset(b, 0, sizeof(OV));
  b->refc = 1 << 30;
  b->cls = OC_DOUBLE;
  b->r = b->c = 1;
  b->re = b->sbuf;
  b->cap = 1;
  b->cell = frame;
}

OV *oc_nest_handle(oc_fn f, const char *name, int ncap, OV *const *boxes) {
  OV *v = oc_fhandle(f, name);
  int i;
  v->f->caps = (OV **)oc_malloc(sizeof(OV *) * (size_t)(ncap ? ncap : 1));
  v->f->ncap = ncap;
  for (i = 0; i < ncap; i++) {
    OV *b = oc_scalar(0);
    b->cell = boxes[i]->cell;
    oc_frame_pin(b->cell);
    v->f->caps[i] = b;
  }
  return v;
}

OV *oc_call1c(oc_fn f, OV *const *caps, const char *name, int nin, OV **in) {
  OV *out[1] = {NULL};
  f(caps, nin, in, 1, out);
  if (!out[0]) oc_error("value on right hand side of assignment undefined: %s did not return a value", name);
  return out[0];
}

void oc_callnc(oc_fn f, OV *const *caps, const char *name, int nin, OV **in, int nout, OV **out) {
  int i;
  f(caps, nin, in, nout, out);
  for (i = 0; i < nout; i++)
    if (!out[i]) oc_error("%s: element number %d undefined in return list", name, i + 1);
}

/* ================================================================== */
/* [c{1:n}] = f(...)                                                   */
/* ================================================================== */
oc_idx oc_cs_count(OV *idx, OV *base) {
  if (idx->magic == 1) return base ? oc_numel(base) : 0;
  return oc_numel(idx);
}

void oc_cs_assign(OV **slot, OV *idx, oc_idx q, OV *val) {
  oc_sub s;
  OV *a[1];
  a[0] = oc_scalar(idx->magic == 1 ? (double)(q + 1) : idx->re[q]);
  s.kind = OC_SUB_BRACE;
  s.n = 1;
  s.idx = a;
  s.name = NULL;
  oc_assign(slot, 1, &s, val);
  oc_unref(a[0]);
}

/* ================================================================== */
/* classdef                                                            */
/* ================================================================== */
#define OBJ_CLASS(v) ((OClass *)(void *)(v)->f)

typedef struct OProp {
  char *name;
  oc_fn init;
  int flags;
  OV *cval; /* cached constant value */
  int cvalset;
} OProp;

typedef struct OMeth {
  char *name;
  oc_fn fn;
  int flags;
  OClass *owner;
} OMeth;

struct OClass {
  char *name;
  int is_abstract, handle;
  int nsup;
  OClass **sup;
  int nprop, cprop;
  OProp *props;
  int nmeth, cmeth;
  OMeth *meths;
  oc_fn ctor;
  OV *proto;
  int collecting; /* set while ol_collect populates the prototype (re-entrancy guard) */
  OClass *next;
};

static OClass *ol_classes = NULL;
static OClass *ol_handle_cls = NULL;

static OClass *ol_find_class(const char *name) {
  OClass *c;
  for (c = ol_classes; c; c = c->next)
    if (strcmp(c->name, name) == 0) return c;
  return NULL;
}

static OClass *ol_new_class(const char *name) {
  OClass *c = (OClass *)oc_calloc(1, sizeof(OClass));
  c->name = oc_strdup(name);
  c->next = ol_classes;
  ol_classes = c;
  return c;
}

static OClass *ol_handle(void) {
  if (!ol_handle_cls) {
    ol_handle_cls = ol_new_class("handle");
    ol_handle_cls->handle = 1;
  }
  return ol_handle_cls;
}

OClass *oc_class_register(const char *name, int is_abstract, const char *supers, oc_fn ctor) {
  OClass *c = ol_new_class(name);
  c->is_abstract = is_abstract;
  c->ctor = ctor;
  if (supers) {
    char *s = oc_strdup(supers), *p = s, *q;
    while (p && *p) {
      OClass *sc;
      q = strchr(p, ';');
      if (q) *q = 0;
      if (!strcmp(p, "handle") || !strcmp(p, "matlab.mixin.Copyable") || !strcmp(p, "matlab.mixin.SetGet") ||
          !strcmp(p, "dynamicprops"))
        sc = ol_handle();
      else
        sc = ol_find_class(p);
      if (!sc) oc_error("class '%s': superclass '%s' is not defined", name, p);
      c->sup = (OClass **)oc_realloc(c->sup, sizeof(OClass *) * (size_t)(c->nsup + 1));
      c->sup[c->nsup++] = sc;
      if (sc->handle) c->handle = 1;
      p = q ? q + 1 : NULL;
    }
    free(s);
  }
  return c;
}

void oc_class_prop(OClass *c, const char *name, oc_fn init, int flags) {
  OProp *p;
  if (c->nprop == c->cprop) {
    c->cprop = c->cprop ? c->cprop * 2 : 8;
    c->props = (OProp *)oc_realloc(c->props, sizeof(OProp) * (size_t)c->cprop);
  }
  p = &c->props[c->nprop++];
  memset(p, 0, sizeof *p);
  p->name = oc_strdup(name);
  p->init = init;
  p->flags = flags;
}

void oc_class_method(OClass *c, const char *name, oc_fn fn, int flags) {
  OMeth *m;
  if (c->nmeth == c->cmeth) {
    c->cmeth = c->cmeth ? c->cmeth * 2 : 8;
    c->meths = (OMeth *)oc_realloc(c->meths, sizeof(OMeth) * (size_t)c->cmeth);
  }
  m = &c->meths[c->nmeth++];
  m->name = oc_strdup(name);
  m->fn = fn;
  m->flags = flags;
  m->owner = c;
}

OClass *oc_class_get(const char *name) {
  OClass *c = ol_find_class(name);
  if (!c) {
    if (!strcmp(name, "handle")) return ol_handle();
    oc_error("class '%s' is not defined", name);
  }
  return c;
}

static OProp *ol_find_prop(OClass *c, const char *name, OClass **owner) {
  int i;
  for (i = 0; i < c->nprop; i++)
    if (strcmp(c->props[i].name, name) == 0) {
      if (owner) *owner = c;
      return &c->props[i];
    }
  for (i = 0; i < c->nsup; i++) {
    OProp *p = ol_find_prop(c->sup[i], name, owner);
    if (p) return p;
  }
  return NULL;
}

static OMeth *ol_find_meth(OClass *c, const char *name) {
  int i;
  for (i = 0; i < c->nmeth; i++)
    if (strcmp(c->meths[i].name, name) == 0) return &c->meths[i];
  for (i = 0; i < c->nsup; i++) {
    OMeth *m = ol_find_meth(c->sup[i], name);
    if (m) return m;
  }
  return NULL;
}

static int ol_isa(OClass *c, const char *name) {
  int i;
  if (strcmp(c->name, name) == 0) return 1;
  for (i = 0; i < c->nsup; i++)
    if (ol_isa(c->sup[i], name)) return 1;
  return 0;
}

/* ---- objects ---------------------------------------------------------- */
static OV *ol_call_init(oc_fn init) {
  OV *o[1] = {NULL};
  if (!init) return oc_empty();
  init(NULL, 0, NULL, 1, o);
  return o[0] ? o[0] : oc_empty();
}

static void ol_collect(OClass *c, OV *obj) {
  int i;
  for (i = 0; i < c->nprop; i++) {
    OProp *p = &c->props[i];
    if (p->flags & OC_PROP_CONSTANT) continue;
    if (oc_struct_findfield(obj, p->name) >= 0) continue;
    oc_struct_set(obj, 0, p->name, ol_call_init(p->init));
  }
  for (i = 0; i < c->nsup; i++) ol_collect(c->sup[i], obj);
}

static OV *ol_proto(OClass *c) {
  if (!c->proto) {
    OV *o;
    if (c->collecting)
      oc_error("cannot instantiate class '%s' while its default property values are being initialised", c->name);
    o = oc_struct_new(1, 1);
    o->cls = OC_OBJECT;
    o->f = (OFunc *)(void *)c;
    /* Collect first, then install: a property initializer that instantiates
     * the same class must not see a partially-initialised prototype. The
     * guard above turns that recursion into a clean error instead. */
    c->collecting = 1;
    {
      oc_try t;
      oc_try_push(&t);
      if (setjmp(t.jb) == 0) {
        ol_collect(c, o);
        oc_try_pop();
      } else {
        oc_try_caught(&t);
        c->collecting = 0;
        oc_unref(o);
        oc_rethrow_last();
      }
    }
    c->collecting = 0;
    c->proto = o;
  }
  return c->proto;
}

OV *oc_obj_copy(const OV *v) {
  OV *w = oc_struct_new(1, 1);
  oc_idx i;
  w->cls = OC_OBJECT;
  w->f = v->f;
  w->dq = v->dq; /* the deleted marker: a copy of a deleted handle is deleted */
  w->nf = v->nf;
  w->fcap = v->nf;
  if (v->nf) {
    w->fn = (char **)oc_malloc(sizeof(char *) * (size_t)v->nf);
    w->sv = (OV **)oc_malloc(sizeof(OV *) * (size_t)v->nf);
    for (i = 0; i < v->nf; i++) {
      w->fn[i] = oc_strdup(v->fn[i]);
      w->sv[i] = oc_ref(v->sv[i]);
    }
  }
  return w;
}

OV *oc_obj_new(OClass *c) {
  if (c->is_abstract) oc_error("cannot instantiate object for abstract class '%s'", c->name);
  return oc_obj_copy(ol_proto(c));
}

const char *oc_obj_classname(const OV *v) { return OBJ_CLASS(v)->name; }
int oc_obj_isa(const OV *v, const char *cls) { return ol_isa(OBJ_CLASS(v), cls); }

/* ---- accessor recursion guard ---------------------------------------- */
static struct {
  OV *obj;
  const char *name;
  int kind, depth;
} ol_acc[32];
static int ol_nacc = 0;

static int ol_in_acc(OV *obj, const char *name, int kind) {
  int i;
  while (ol_nacc > 0 && ol_acc[ol_nacc - 1].depth >= cr_nframes) ol_nacc--; /* left over from an unwound error */
  for (i = 0; i < ol_nacc; i++)
    if (ol_acc[i].obj == obj && ol_acc[i].kind == kind && strcmp(ol_acc[i].name, name) == 0) return 1;
  return 0;
}

static void ol_acc_push(OV *obj, const char *name, int kind) {
  if (ol_nacc < 32) {
    ol_acc[ol_nacc].obj = obj;
    ol_acc[ol_nacc].name = name;
    ol_acc[ol_nacc].kind = kind;
    ol_acc[ol_nacc].depth = cr_nframes;
    ol_nacc++;
  }
}

static OMeth *ol_accessor(OClass *c, const char *kind, const char *name) {
  char buf[256];
  snprintf(buf, sizeof buf, "%s.%s", kind, name);
  return ol_find_meth(c, buf);
}

/* ---- properties --------------------------------------------------------- */
static OV *ol_const_value(OProp *p) {
  if (!p->cvalset) {
    p->cval = ol_call_init(p->init);
    p->cval->refc = 1 << 30; /* class-owned */
    p->cvalset = 1;
  }
  return oc_ref(p->cval);
}

static void ol_call_method(OMeth *m, OV *obj, int nin, OV **in, int nout, OV **out) {
  if (m->flags & OC_METH_STATIC) {
    m->fn(NULL, nin, in, nout, out);
  } else {
    OV *stack[8];
    OV **a = nin + 1 <= 8 ? stack : (OV **)oc_malloc(sizeof(OV *) * (size_t)(nin + 1));
    int i;
    a[0] = obj;
    for (i = 0; i < nin; i++) a[i + 1] = in[i];
    m->fn(NULL, nin + 1, a, nout, out);
    if (a != stack) free(a);
  }
}

OV *oc_obj_get(OV *obj, const char *name) {
  OClass *c = OBJ_CLASS(obj), *owner = NULL;
  OProp *p = ol_find_prop(c, name, &owner);
  if (p) {
    if (p->flags & OC_PROP_CONSTANT) return ol_const_value(p);
    {
      OMeth *g = ol_accessor(c, "get", name);
      if (g && !ol_in_acc(obj, name, 0)) {
        OV *o[1] = {NULL};
        ol_acc_push(obj, name, 0);
        ol_call_method(g, obj, 0, NULL, 1, o);
        ol_nacc--;
        if (!o[0]) oc_error("get.%s: no value returned", name);
        return o[0];
      }
    }
    {
      int f = oc_struct_findfield(obj, name);
      if (f < 0) return oc_empty();
      return oc_ref(obj->sv[f]);
    }
  }
  {
    OMeth *m = ol_find_meth(c, name);
    if (m) {
      OV *o[1] = {NULL};
      ol_call_method(m, obj, 0, NULL, 1, o);
      if (!o[0]) oc_error("value on right hand side of assignment undefined");
      return o[0];
    }
  }
  {
    OMeth *sr = ol_find_meth(c, "subsref");
    if (sr && strcmp(name, "subsref") != 0) {
      OV *S = oc_struct_new(1, 1), *in2[2], *o[1] = {NULL};
      oc_struct_set(S, 0, "type", oc_str("."));
      oc_struct_set(S, 0, "subs", oc_str(name));
      in2[0] = obj;
      in2[1] = S;
      sr->fn(NULL, 2, in2, 1, o);
      oc_unref(S);
      if (!o[0]) oc_error("value on right hand side of assignment undefined");
      return o[0];
    }
  }
  oc_error("subsref: unknown method or property: %s", name);
}

void oc_obj_assign(OV **slot, int depth, const oc_sub *s, OV *rhs) {
  OV *obj = *slot;
  OClass *c = OBJ_CLASS(obj);
  OProp *p;
  OV *newv;
  OMeth *setter;
  int f;
  if (s[0].kind != OC_SUB_FIELD) {
    if (depth == 1 && s[0].kind == OC_SUB_PAREN && s[0].n == 1 && oc_numel(s[0].idx[0]) == 1 &&
        s[0].idx[0]->cls == OC_DOUBLE && s[0].idx[0]->re[0] == 1) {
      oc_set(slot, oc_ref(rhs)); /* obj(1) = value */
      return;
    }
    oc_error("invalid use of a N_-D array in indexed assignment");
  }
  p = ol_find_prop(c, s[0].name, NULL);
  if (!p) oc_error("subsasgn: unknown property: %s", s[0].name);
  if (p->flags & OC_PROP_CONSTANT) oc_error("subsasgn: cannot assign constant property: %s", s[0].name);
  if (depth == 1) {
    newv = oc_ref(rhs);
  } else {
    f = oc_struct_findfield(obj, s[0].name);
    newv = (f >= 0) ? oc_ref(obj->sv[f]) : oc_empty();
    oc_assign(&newv, depth - 1, s + 1, rhs);
  }
  setter = ol_accessor(c, "set", s[0].name);
  if (setter && !ol_in_acc(obj, s[0].name, 1)) {
    OV *in[2], *o[1] = {NULL};
    in[0] = obj;
    in[1] = newv;
    ol_acc_push(obj, s[0].name, 1);
    setter->fn(NULL, 2, in, c->handle ? 0 : 1, o);
    ol_nacc--;
    if (!c->handle) {
      if (!o[0]) oc_error("set.%s: no value returned", s[0].name);
      oc_set(slot, o[0]);
    } else {
      oc_unref(o[0]);
    }
    oc_unref(newv);
    return;
  }
  if (!c->handle) obj = oc_unique(slot);
  f = oc_struct_addfield(obj, s[0].name);
  oc_set(&obj->sv[f], newv);
}

/* ---- method calls -------------------------------------------------------- */
int oc_is_method_call(OV *x, const char *name) {
  OClass *c;
  if (x->cls != OC_OBJECT) return 0;
  c = OBJ_CLASS(x);
  return ol_find_meth(c, name) != NULL && ol_find_prop(c, name, NULL) == NULL;
}

void oc_obj_call(OV *obj, const char *name, int nin, OV **in, int nout, OV **out) {
  OMeth *m = ol_find_meth(OBJ_CLASS(obj), name);
  if (!m) oc_error("subsref: unknown method or property: %s", name);
  ol_call_method(m, obj, nin, in, nout, out);
}

OV *oc_obj_call1(OV *obj, const char *name, int nin, OV **in) {
  OV *o[1] = {NULL};
  oc_obj_call(obj, name, nin, in, 1, o);
  if (!o[0]) oc_error("value on right hand side of assignment undefined: %s did not return a value", name);
  return o[0];
}

void oc_obj_calln(OV *obj, const char *name, int nin, OV **in, int nout, OV **out) {
  int i;
  oc_obj_call(obj, name, nin, in, nout, out);
  for (i = 0; i < nout; i++)
    if (!out[i]) oc_error("%s: element number %d undefined in return list", name, i + 1);
}

void oc_dispatch(const char *name, oc_fn fallback, int nin, OV **in, int nout, OV **out) {
  int i;
  for (i = 0; i < nin; i++)
    if (in[i]->cls == OC_OBJECT) {
      OMeth *m = ol_find_meth(OBJ_CLASS(in[i]), name);
      if (m && !(m->flags & OC_METH_STATIC)) {
        m->fn(NULL, nin, in, nout, out);
        return;
      }
    }
  if (fallback) {
    fallback(NULL, nin, in, nout, out);
    return;
  }
  oc_error_id("Octave:undefined-function", "'%s' undefined", name);
}

void oc_super_calln(const char *cls, const char *method, int nin, OV **in, int nout, OV **out) {
  OClass *c = oc_class_get(cls);
  OMeth *m = ol_find_meth(c, method);
  if (!m) {
    if (c->handle && !strcmp(method, "delete")) return;
    oc_error("no method '%s' in superclass '%s'", method, cls);
  }
  m->fn(NULL, nin, in, nout, out);
}

OV *oc_super_call1(const char *cls, const char *method, int nin, OV **in) {
  OV *o[1] = {NULL};
  oc_super_calln(cls, method, nin, in, 1, o);
  if (!o[0]) oc_error("value on right hand side of assignment undefined: %s did not return a value", method);
  return o[0];
}

/* ---- operators ------------------------------------------------------------ */
static const char *ol_binop_name(int op) {
  static const char *n[] = {"plus", "minus", "mtimes", "mrdivide", "mldivide", "mpower", "times", "rdivide",
                            "ldivide", "power", "lt", "le", "gt", "ge", "eq", "ne", "and", "or"};
  return (op >= 0 && op < 18) ? n[op] : "binary operator";
}

OV *oc_obj_binary(int op, OV *a, OV *b) {
  const char *nm = ol_binop_name(op);
  OV *first = a->cls == OC_OBJECT ? a : b, *in[2], *o[1] = {NULL};
  OMeth *m = ol_find_meth(OBJ_CLASS(first), nm);
  if (!m && a->cls == OC_OBJECT && b->cls == OC_OBJECT) m = ol_find_meth(OBJ_CLASS(b), nm);
  if (!m && first == a && b->cls == OC_OBJECT) m = ol_find_meth(OBJ_CLASS(b), nm);
  if (!m && first == b && a->cls == OC_OBJECT) m = ol_find_meth(OBJ_CLASS(a), nm);
  if (!m) oc_error("%s method not defined for %s class", nm, OBJ_CLASS(first)->name);
  in[0] = a;
  in[1] = b;
  m->fn(NULL, 2, in, 1, o);
  if (!o[0]) oc_error("value on right hand side of assignment undefined");
  return o[0];
}

OV *oc_obj_unary(int op, OV *a) {
  static const char *n[] = {"uminus", "not", "uplus", "transpose", "ctranspose"};
  const char *nm = (op >= 0 && op < 5) ? n[op] : "unary operator";
  OV *in[1], *o[1] = {NULL};
  OMeth *m = ol_find_meth(OBJ_CLASS(a), nm);
  if (!m) {
    if ((op == OC_OP_TRANSPOSE || op == OC_OP_CTRANSPOSE)) return oc_ref(a); /* scalar object */
    oc_error("%s method not defined for %s class", nm, OBJ_CLASS(a)->name);
  }
  in[0] = a;
  m->fn(NULL, 1, in, 1, o);
  if (!o[0]) oc_error("value on right hand side of assignment undefined");
  return o[0];
}

int oc_obj_has_method(const OV *v, const char *name) {
  if (!v || v->cls != OC_OBJECT) return 0;
  return ol_find_meth(OBJ_CLASS(v), name) != NULL;
}

static OV *ol_call_subsref_idx(OV *x, const char *type, int n, OV **idx) {
  OMeth *sr = ol_find_meth(OBJ_CLASS(x), "subsref");
  OV *S, *subs, *in2[2], *o[1] = {NULL};
  int i;
  if (!sr) return NULL;
  subs = oc_cell_new(1, n);
  for (i = 0; i < n; i++) {
    OV *el = (idx[i]->magic == 1) ? oc_str(":") : oc_ref(idx[i]);
    oc_set(&subs->cell[i], el);
  }
  S = oc_struct_new(1, 1);
  oc_struct_set(S, 0, "type", oc_str(type));
  oc_struct_set(S, 0, "subs", subs);
  in2[0] = x;
  in2[1] = S;
  sr->fn(NULL, 2, in2, 1, o);
  oc_unref(S);
  if (!o[0]) oc_error("value on right hand side of assignment undefined");
  return o[0];
}

OV *oc_obj_index(OV *x, int n, OV **idx) {
  int i;
  OV *sr_res = ol_call_subsref_idx(x, "()", n, idx);
  if (sr_res) return sr_res;
  for (i = 0; i < n; i++) {
    double d;
    if (idx[i]->magic == 1) continue;
    /* a scalar object only has element 1; anything else is out of bounds.
     * Non-numeric subscripts (cell, struct, char) must error, not crash
     * dereferencing a NULL data array. */
    if (idx[i]->cls == OC_LOGICAL && oc_numel(idx[i]) == 1 && idx[i]->re && idx[i]->re[0] == 1) continue;
    if (idx[i]->cls > OC_UINT64 || idx[i]->sp || !idx[i]->re || oc_numel(idx[i]) != 1)
      oc_error("subscripts must be either integers 1 to (2^63)-1 or logicals");
    d = idx[i]->re[0];
    if (d == 1 && d == floor(d)) continue;
    {
      long long v = d > 9.2e18 ? (long long)9.2e18 : (d < -9.2e18 ? (long long)-9.2e18 : (long long)d);
      if (op_ixname) oc_error("%s(%lld): out of bound 1 (dimensions are 1x1)", op_ixname, v);
      oc_error("index (%lld): out of bound; value %lld out of bound 1", v, v);
    }
  }
  return oc_ref(x);
}

OV *oc_obj_brace(OV *x, int n, OV **idx) {
  OV *sr_res = ol_call_subsref_idx(x, "{}", n, idx);
  if (sr_res) return sr_res;
  oc_error("%s cannot be indexed with {", OBJ_CLASS(x)->name);
}

OV *oc_obj_cat(const char *opname, int n, OV **v) {
  int i;
  for (i = 0; i < n; i++) {
    if (v[i]->cls == OC_OBJECT) {
      OMeth *m = ol_find_meth(OBJ_CLASS(v[i]), opname);
      if (m) {
        OV *o[1] = {NULL};
        m->fn(NULL, n, v, 1, o);
        if (!o[0]) oc_error("value on right hand side of assignment undefined");
        return o[0];
      }
    }
  }
  oc_error("%s method not defined for object class", opname);
}

OV *oc_obj_end(OV *x, int k, int n) {
  OClass *c = OBJ_CLASS(x);
  OMeth *em = ol_find_meth(c, "end");
  if (em) {
    OV *in3[3], *o[1] = {NULL};
    in3[0] = x;
    in3[1] = oc_scalar((double)(k + 1));
    in3[2] = oc_scalar((double)n);
    em->fn(NULL, 3, in3, 1, o);
    oc_unref(in3[1]);
    oc_unref(in3[2]);
    if (!o[0]) oc_error("end: no value returned");
    return o[0];
  }
  {
    OMeth *sm = ol_find_meth(c, "size");
    if (sm) {
      OV *in1[1], *o[1] = {NULL};
      in1[0] = x;
      sm->fn(NULL, 1, in1, 1, o);
      if (o[0] && o[0]->cls <= OC_UINT64 && o[0]->re) {
        oc_idx ns = oc_numel(o[0]);
        double val = 1.0;
        if (n == 1) {
          oc_idx j;
          for (j = 0; j < ns; j++) val *= o[0]->re[j];
        } else if (k < ns) {
          val = o[0]->re[k];
        }
        oc_unref(o[0]);
        return oc_scalar(val);
      }
      oc_unref(o[0]);
    }
  }
  return oc_scalar(1.0);
}

/* ---- display ------------------------------------------------------------ */
typedef struct {
  char *s;
  size_t n, cap;
} olbuf;

static void ol_put(olbuf *b, const char *t) {
  size_t l = strlen(t);
  if (b->n + l + 1 > b->cap) {
    b->cap = (b->n + l + 1) * 2;
    b->s = (char *)oc_realloc(b->s, b->cap);
  }
  memcpy(b->s + b->n, t, l + 1);
  b->n += l;
}

/* Octave prints a numeric element of an object's property list like a short-format scalar,
 * except that integer-valued doubles with 8 or more digits switch to exponent notation. */
static void ol_num_elem(olbuf *b, const OV *v, oc_idx i) {
  char buf[160];
  OV *t = v->im ? oc_complex(v->re[i], v->im[i]) : oc_scalar(v->re[i]);
  t->cls = v->cls;
  if (!v->im && (v->cls == OC_DOUBLE || v->cls == OC_SINGLE) && v->re[i] == floor(v->re[i]) && fabs(v->re[i]) >= 1e7 &&
      fabs(v->re[i]) < INFINITY) {
    snprintf(buf, sizeof buf, "%.4e", v->re[i]);
    cr_fix_exp(buf);
  } else {
    cr_scalar_str(buf, sizeof buf, t);
  }
  oc_unref(t);
  ol_put(b, buf);
}

static int ol_is2d(const OV *v) {
  char d[64];
  const char *x;
  snprintf(d, sizeof d, "%s", oc_dims_str(v));
  x = strchr(d, 'x');
  return x && !strchr(x + 1, 'x');
}

static void ol_fmt_value(olbuf *b, OV *v) {
  char buf[96];
  oc_idx n = oc_numel(v), i, j;
  if (v->cls == OC_OBJECT) {
    snprintf(buf, sizeof buf, "[%s %s]", oc_dims_str(v), OBJ_CLASS(v)->name);
    ol_put(b, buf);
    return;
  }
  if (v->cls == OC_CELL || v->cls == OC_STRUCT || v->cls == OC_FUNC) {
    snprintf(buf, sizeof buf, "[%s %s]", oc_dims_str(v), oc_class_name(v->cls));
    ol_put(b, buf);
    return;
  }
  if (v->cls == OC_CHAR) {
    if (n == 0) return;
    {
      char *s = oc_row_cstr(v, 0);
      ol_put(b, v->dq ? "\"" : "'");
      ol_put(b, s);
      ol_put(b, v->dq ? "\"" : "'");
      free(s);
    }
    return;
  }
  if (n == 0) {
    ol_put(b, "[]");
    return;
  }
  if (n == 1) {
    ol_num_elem(b, v, 0);
    return;
  }
  if (v->r > 0 && v->c > 0 && n == v->r * v->c && ol_is2d(v)) {
    ol_put(b, "[");
    for (i = 0; i < v->r; i++) {
      if (i) ol_put(b, "; ");
      for (j = 0; j < v->c; j++) {
        if (j) ol_put(b, ", ");
        ol_num_elem(b, v, i + j * v->r);
      }
    }
    ol_put(b, "]");
    return;
  }
  snprintf(buf, sizeof buf, "[%s %s]", oc_dims_str(v), oc_class_name(v->cls));
  ol_put(b, buf);
}

/* visible (public, not hidden) property names in display order */
static void ol_visible(OClass *c, char ***names, int *n) {
  int i, k;
  for (i = 0; i < c->nprop; i++) {
    OProp *p = &c->props[i];
    int dup = 0;
    if ((p->flags & (OC_PROP_HIDDEN | OC_PROP_GET_PRIVATE | OC_PROP_GET_PROTECTED)) != 0) continue;
    for (k = 0; k < *n; k++)
      if (!strcmp((*names)[k], p->name)) dup = 1;
    if (dup) continue;
    *names = (char **)oc_realloc(*names, sizeof(char *) * (size_t)(*n + 1));
    (*names)[(*n)++] = p->name;
  }
  for (i = 0; i < c->nsup; i++) ol_visible(c->sup[i], names, n);
}

static void ol_print_body(OV *v, int ind) {
  OClass *c = OBJ_CLASS(v);
  char **names = NULL;
  int n = 0, i, w = 0;
  ol_visible(c, &names, &n);
  for (i = 0; i < n; i++)
    if ((int)strlen(names[i]) > w) w = (int)strlen(names[i]);
  cr_pad(ind + 2);
  printf("%dx%d %s object with properties:\n\n", (int)v->r, (int)v->c, c->name);
  for (i = 0; i < n; i++) {
    olbuf b = {NULL, 0, 0};
    OV *val = oc_obj_get(v, names[i]);
    cr_pad(ind + 4);
    printf("%*s: ", w + 2, names[i]);
    ol_fmt_value(&b, val);
    if (b.s) fputs(b.s, stdout);
    putchar('\n');
    free(b.s);
    oc_unref(val);
  }
  free(names);
}

void oc_obj_print(OV *v, const char *name, int ind) {
  OClass *c = OBJ_CLASS(v);
  OMeth *m = ol_find_meth(c, "display");
  if (m && !(m->flags & OC_METH_STATIC)) {
    OV *in[1], *o[1] = {NULL};
    in[0] = v;
    m->fn(NULL, 1, in, 0, o);
    oc_unref(o[0]);
    return;
  }
  cr_pad(ind);
  printf("%s =\n\n", name);
  m = ol_find_meth(c, "disp");
  if (m && !(m->flags & OC_METH_STATIC)) {
    OV *in[1], *o[1] = {NULL};
    in[0] = v;
    m->fn(NULL, 1, in, 0, o);
    oc_unref(o[0]);
  } else {
    ol_print_body(v, ind);
  }
  putchar('\n');
}

void oc_obj_disp(OV *v) {
  OMeth *m = ol_find_meth(OBJ_CLASS(v), "disp");
  if (m && !(m->flags & OC_METH_STATIC)) {
    OV *in[1], *o[1] = {NULL};
    in[0] = v;
    m->fn(NULL, 1, in, 0, o);
    oc_unref(o[0]);
    return;
  }
  ol_print_body(v, 0);
}

/* ---- builtins ----------------------------------------------------------- */
static OClass *ol_arg_class(OV *x, const char *fn) {
  if (x->cls == OC_OBJECT) return OBJ_CLASS(x);
  if (x->cls == OC_CHAR) {
    char *s = oc_to_cstr(x);
    OClass *c = ol_find_class(s);
    if (!c && !strcmp(s, "handle")) c = ol_handle();
    free(s);
    return c;
  }
  (void)fn;
  return NULL;
}

OCB(isobject) {
  OC_BI_PROLOGUE;
  oc_nargchk("isobject", nin, 1, 1);
  out[0] = oc_logical(in[0]->cls == OC_OBJECT);
}

OCB(isvalid) {
  OC_BI_PROLOGUE;
  oc_nargchk("isvalid", nin, 1, 1);
  if (in[0]->cls != OC_OBJECT) oc_error("isvalid: argument must be a handle object");
  out[0] = oc_logical(!in[0]->dq);
}

OCB(ismethod) {
  OClass *c;
  char *s;
  OC_BI_PROLOGUE;
  oc_nargchk("ismethod", nin, 2, 2);
  c = ol_arg_class(in[0], "ismethod");
  if (!c || in[1]->cls != OC_CHAR) {
    out[0] = oc_logical(0);
    return;
  }
  s = oc_to_cstr(in[1]);
  out[0] = oc_logical(ol_find_meth(c, s) != NULL || (c->handle && !strcmp(s, "delete")));
  free(s);
}

OCB(isprop) {
  OClass *c;
  char *s;
  OC_BI_PROLOGUE;
  oc_nargchk("isprop", nin, 2, 2);
  c = in[0]->cls == OC_OBJECT ? OBJ_CLASS(in[0]) : NULL;
  if (!c || in[1]->cls != OC_CHAR) {
    out[0] = oc_logical(0);
    return;
  }
  s = oc_to_cstr(in[1]);
  out[0] = oc_logical(ol_find_prop(c, s, NULL) != NULL);
  free(s);
}

static int ol_cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void ol_all_methods(OClass *c, char ***names, int *n, int top) {
  int i, k;
  for (i = 0; i < c->nmeth; i++) {
    OMeth *m = &c->meths[i];
    int dup = 0;
    if ((m->flags & (OC_METH_HIDDEN | OC_METH_PRIVATE | OC_METH_PROTECTED)) || strchr(m->name, '.')) continue;
    for (k = 0; k < *n; k++)
      if (!strcmp((*names)[k], m->name)) dup = 1;
    if (dup) continue;
    *names = (char **)oc_realloc(*names, sizeof(char *) * (size_t)(*n + 1));
    (*names)[(*n)++] = m->name;
  }
  (void)top;
  for (i = 0; i < c->nsup; i++) ol_all_methods(c->sup[i], names, n, 0);
}

static OV *ol_names_cell(char **names, int n) {
  OV *r = oc_cell_new(n, 1);
  int i;
  for (i = 0; i < n; i++) oc_set(&r->cell[i], oc_str(names[i]));
  return r;
}

OCB(methods) {
  OClass *c;
  char **names = NULL;
  int n = 0, i;
  OC_BI_PROLOGUE;
  oc_nargchk("methods", nin, 1, 2);
  c = ol_arg_class(in[0], "methods");
  if (!c) oc_error("methods: invalid input argument");
  /* constructor name first (as a method), then the rest */
  {
    const char *nm = strrchr(c->name, '.');
    nm = nm ? nm + 1 : c->name;
    names = (char **)oc_realloc(names, sizeof(char *));
    names[n++] = (char *)nm;
  }
  ol_all_methods(c, &names, &n, 1);
  if (c->handle) {
    names = (char **)oc_realloc(names, sizeof(char *) * (size_t)(n + 1));
    names[n++] = (char *)"delete";
  }
  qsort(names, (size_t)n, sizeof(char *), ol_cmp_str);
  for (i = 1; i < n; i++)
    if (!strcmp(names[i], names[i - 1])) {
      memmove(&names[i], &names[i + 1], sizeof(char *) * (size_t)(n - i - 1));
      n--;
      i--;
    }
  if (nout > 0) {
    out[0] = ol_names_cell(names, n);
  } else {
    int w = 0, cols, rows, r, k;
    for (i = 0; i < n; i++)
      if ((int)strlen(names[i]) > w) w = (int)strlen(names[i]);
    w += 2;
    cols = 80 / w;
    if (cols < 1) cols = 1;
    rows = (n + cols - 1) / cols;
    printf("Methods for class %s:\n", c->name);
    for (r = 0; r < rows; r++) {
      for (k = r; k < n; k += rows) {
        if (k + rows < n) printf("%-*s", w, names[k]);
        else printf("%s", names[k]);
      }
      putchar('\n');
    }
    putchar('\n');
  }
  free(names);
}

OCB(properties) {
  OClass *c;
  char **names = NULL;
  int n = 0, i;
  OC_BI_PROLOGUE;
  oc_nargchk("properties", nin, 1, 1);
  c = ol_arg_class(in[0], "properties");
  if (!c) oc_error("properties: invalid input argument");
  ol_visible(c, &names, &n);
  if (nout > 0) {
    out[0] = ol_names_cell(names, n);
  } else {
    printf("properties for class %s:\n\n", c->name);
    for (i = 0; i < n; i++) printf("  %s\n", names[i]);
    putchar('\n');
  }
  free(names);
}

/* object-aware versions of builtins that live in other runtime files */
void oc_obj_bi_class(OV **out, OV *x) { out[0] = oc_str(OBJ_CLASS(x)->name); }
int oc_obj_bi_isa(OV *x, const char *cls) { return ol_isa(OBJ_CLASS(x), cls) || (!strcmp(cls, "handle") && OBJ_CLASS(x)->handle); }
void oc_obj_bi_delete(OV *x) { x->dq = 1; }
OV *oc_obj_bi_fieldnames(OV *x) {
  char **names = NULL;
  int n = 0;
  OV *r;
  ol_visible(OBJ_CLASS(x), &names, &n);
  r = ol_names_cell(names, n);
  free(names);
  return r;
}
