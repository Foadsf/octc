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

/* obj(...) = v, obj{...} = v and obj.unknown = v through the subsasgn method of the class; 0 when it has none */
static int ol_call_subsasgn(OV **slot, int depth, const oc_sub *s, OV *rhs) {
  static const char *const type[] = {"()", "{}", "."};
  OMeth *m = ol_find_meth(OBJ_CLASS(*slot), "subsasgn");
  OV *S, *in[3], *o[1] = {NULL};
  int i, k;
  if (!m) return 0;
  S = oc_struct_new(1, depth);
  for (k = 0; k < depth; k++) {
    OV *subs;
    if (s[k].kind == OC_SUB_FIELD) subs = oc_str(s[k].name);
    else {
      subs = oc_cell_new(1, s[k].n);
      for (i = 0; i < s[k].n; i++) oc_set(&subs->cell[i], s[k].idx[i]->magic == 1 ? oc_str(":") : oc_ref(s[k].idx[i]));
    }
    oc_struct_set(S, k, "type", oc_str(type[s[k].kind]));
    oc_struct_set(S, k, "subs", subs);
  }
  in[0] = *slot;
  in[1] = S;
  in[2] = oc_ref(rhs);
  if (rhs->magic == OC_NULL_MAGIC) { /* here a literal [] is a value like any other */
    oc_set(&in[2], oc_copy(rhs));
    in[2]->magic = 0;
  }
  m->fn(NULL, 3, in, 1, o);
  oc_unref(S);
  oc_unref(in[2]);
  if (!o[0]) oc_error("subsasgn: no value returned");
  oc_set(slot, o[0]);
  return 1;
}

void oc_obj_assign(OV **slot, int depth, const oc_sub *s, OV *rhs) {
  OV *obj = *slot;
  OClass *c = OBJ_CLASS(obj);
  OProp *p;
  OV *newv;
  OMeth *setter;
  int f;
  if (s[0].kind != OC_SUB_FIELD) {
    if (ol_call_subsasgn(slot, depth, s, rhs)) return;
    if (depth == 1 && s[0].kind == OC_SUB_PAREN && s[0].n == 1 && oc_numel(s[0].idx[0]) == 1 &&
        s[0].idx[0]->cls == OC_DOUBLE && s[0].idx[0]->re[0] == 1) {
      oc_set(slot, oc_ref(rhs)); /* obj(1) = value */
      return;
    }
    oc_error("invalid use of a N_-D array in indexed assignment");
  }
  p = ol_find_prop(c, s[0].name, NULL);
  if (!p && ol_call_subsasgn(slot, depth, s, rhs)) return;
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
  if (ind > 0) { /* inside a struct or cell Octave shows the properties, whatever display and disp do */
    cr_pad(ind);
    printf("%s =\n\n", name);
    ol_print_body(v, ind);
    putchar('\n');
    return;
  }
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

/* ---- containers.Map -------------------------------------------------------
 * The class itself is stdlib/+containers/Map.m; these functions keep its entries. The property `map` is a struct
 * with `keys`, sorted, and `vals`, a cell row. The keys are a cell row of char rows or a row of numbers of the class
 * KeyType. Entries are found by binary search and changed in place, for a map is a handle. */
static OV *ol_map_part(OV *obj, const char *part, int write) {
  int f = obj->cls == OC_OBJECT ? oc_struct_findfield(obj, "map") : -1, g;
  OV *m;
  if (f < 0) oc_error("containers.Map: invalid object");
  if (write) oc_unique(&obj->sv[f]);
  m = obj->sv[f];
  g = m->cls == OC_STRUCT && oc_numel(m) == 1 ? oc_struct_findfield(m, part) : -1;
  if (g < 0) oc_error("containers.Map: invalid object");
  if (write) oc_unique(&m->sv[g]);
  return m->sv[g];
}
/* numbers ascending, then NaN; 0 and -0 are different keys, as in Octave */
static int ol_map_cmp_num(double a, double b) {
  if (a != a || b != b) return (a != a) - (b != b);
  if (a != b) return a < b ? -1 : 1;
  return (signbit(a) != 0) - (signbit(b) != 0);
}
static int ol_map_cmp_str(const OV *a, const OV *b) {
  oc_idx i, na = oc_numel(a), nb = oc_numel(b);
  for (i = 0; i < na && i < nb; i++)
    if (a->re[i] != b->re[i]) return a->re[i] < b->re[i] ? -1 : 1;
  return (na > nb) - (na < nb);
}
/* the place of key X (numbers) or S (text) among the keys: its index, or -1 - (index to insert it at) */
static oc_idx ol_map_find(const OV *keys, double x, const OV *s) {
  oc_idx lo = 0, hi = oc_numel(keys) - 1;
  while (lo <= hi) {
    oc_idx mid = lo + (hi - lo) / 2;
    int c = s ? ol_map_cmp_str(keys->cell[mid], s) : ol_map_cmp_num(keys->re[mid], x);
    if (c == 0) return mid;
    if (c < 0) lo = mid + 1;
    else hi = mid - 1;
  }
  return -1 - lo;
}
static int ol_map_is_num(const OV *v) { return (oc_isnumeric_cls(v->cls) || v->cls == OC_LOGICAL) && !v->sp && !v->im; }
/* look up a value that may be of the wrong type; -1 when there is no such key */
static oc_idx ol_map_lookup(const OV *keys, const OV *key) {
  oc_idx k;
  if (keys->cls == OC_CELL) k = key->cls == OC_CHAR ? ol_map_find(keys, 0, key) : -1;
  else k = ol_map_is_num(key) && oc_numel(key) == 1 ? ol_map_find(keys, oc_saturate(keys->cls, key->re[0]), NULL) : -1;
  return k < 0 ? -1 : k;
}
/* a key as it is stored: a '...' row */
static OV *ol_map_text(const OV *key) {
  oc_idx n = oc_numel(key);
  OV *t = oc_alloc(OC_CHAR, n ? 1 : 0, n);
  if (n) memcpy(t->re, key->re, sizeof(double) * (size_t)n);
  return t;
}

static OV *const *ol_map_sortkeys;
static int ol_map_sortcmp(const void *a, const void *b) {
  oc_idx i = *(const oc_idx *)a, j = *(const oc_idx *)b;
  const OV *x = ol_map_sortkeys[i], *y = ol_map_sortkeys[j];
  int c = x->cls == OC_CHAR ? ol_map_cmp_str(x, y) : ol_map_cmp_num(x->re[0], y->re[0]);
  return c ? c : (i > j) - (i < j);
}
/* __map_init__ (OBJ, KEYTYPE, VALUETYPE, KEYS, VALS): fill a new map from two cells; of equal keys the last one stays */
OCB(__map_init__) {
  OV *obj, *kc, *keys, *vals, *m;
  oc_idx i, n, k = 0, *ix;
  int text, cls = OC_CELL;
  OC_BI_PROLOGUE;
  oc_nargchk("__map_init__", nin, 5, 5);
  obj = in[0];
  text = oc_str_eq(in[1], "char");
  if (!text) {
    char *s = oc_to_cstr(in[1]);
    cls = oc_class_from_name(s);
    free(s);
  }
  n = oc_numel(in[3]);
  if (obj->cls != OC_OBJECT || in[3]->cls != OC_CELL || in[4]->cls != OC_CELL || oc_numel(in[4]) != n || cls < 0)
    oc_error("containers.Map: invalid object");
  kc = oc_cell_new(1, n);
  for (i = 0; i < n; i++) {
    const OV *key = in[3]->cell[i];
    if (text ? key->cls != OC_CHAR : !(ol_map_is_num(key) && oc_numel(key) == 1)) oc_error("containers.Map: invalid key");
    oc_set(&kc->cell[i], text ? ol_map_text(key) : oc_typed_scalar((oc_class)cls, key->re[0]));
  }
  ix = (oc_idx *)oc_malloc(sizeof(oc_idx) * (size_t)(n ? n : 1));
  for (i = 0; i < n; i++) ix[i] = i;
  ol_map_sortkeys = kc->cell;
  qsort(ix, (size_t)n, sizeof(oc_idx), ol_map_sortcmp);
  for (i = 0; i < n; i++) {
    const OV *a = kc->cell[ix[i]], *b = i + 1 < n ? kc->cell[ix[i + 1]] : NULL;
    if (b && (text ? ol_map_cmp_str(a, b) : ol_map_cmp_num(a->re[0], b->re[0])) == 0) continue;
    ix[k++] = ix[i];
  }
  keys = oc_alloc((oc_class)cls, 1, k);
  vals = oc_cell_new(1, k);
  for (i = 0; i < k; i++) {
    if (text) oc_set(&keys->cell[i], oc_ref(kc->cell[ix[i]]));
    else keys->re[i] = kc->cell[ix[i]]->re[0];
    oc_set(&vals->cell[i], oc_ref(in[4]->cell[ix[i]]));
  }
  free(ix);
  oc_unref(kc);
  m = oc_struct_new(1, 1);
  oc_struct_set(m, 0, "keys", keys);
  oc_struct_set(m, 0, "vals", vals);
  oc_struct_set(obj, 0, "KeyType", oc_ref(in[1]));
  oc_struct_set(obj, 0, "ValueType", oc_ref(in[2]));
  oc_struct_set(obj, 0, "map", m);
  oc_struct_set(obj, 0, "numeric_keys", oc_logical(!text));
}
/* __map_find__ (OBJ, KEYS): positions of the key, or of each key in a cell or a numeric array; 0 for a missing one */
OCB(__map_find__) {
  OV *keys, *q, *r;
  oc_idx i, n, dims[OC_MAXDIMS];
  int nd, each;
  OC_BI_PROLOGUE;
  oc_nargchk("__map_find__", nin, 2, 2);
  keys = ol_map_part(in[0], "keys", 0);
  q = in[1];
  each = q->cls == OC_CELL || (keys->cls != OC_CELL && ol_map_is_num(q));
  if (!each) {
    out[0] = oc_scalar((double)(ol_map_lookup(keys, q) + 1));
    return;
  }
  nd = oc_get_dims(q, dims);
  r = oc_alloc_nd(OC_DOUBLE, nd, dims);
  n = oc_numel(q);
  for (i = 0; i < n; i++) {
    if (q->cls == OC_CELL) r->re[i] = (double)(ol_map_lookup(keys, q->cell[i]) + 1);
    else {
      oc_idx k = ol_map_find(keys, oc_saturate(keys->cls, q->re[i]), NULL);
      r->re[i] = k < 0 ? 0 : (double)(k + 1);
    }
  }
  out[0] = r;
}
/* __map_set__ (OBJ, KEY, VALUE): change or add an entry; the key has the type of the map */
OCB(__map_set__) {
  OV *keys, *vals, *text = NULL;
  oc_idx k, n;
  double x = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("__map_set__", nin, 3, 3);
  keys = ol_map_part(in[0], "keys", 1);
  vals = ol_map_part(in[0], "vals", 1);
  if (keys->cls == OC_CELL ? in[1]->cls != OC_CHAR : !(ol_map_is_num(in[1]) && oc_numel(in[1]) == 1))
    oc_error("containers.Map: specified key type does not match the type of this container");
  if (keys->cls == OC_CELL) text = ol_map_text(in[1]);
  else x = oc_saturate(keys->cls, in[1]->re[0]);
  k = ol_map_find(keys, x, text);
  if (k >= 0) {
    oc_unref(text);
    oc_set(&vals->cell[k], oc_ref(in[2]));
    return;
  }
  k = -1 - k;
  n = oc_numel(keys);
  oc_ensure_cap(keys, n + 1);
  oc_ensure_cap(vals, n + 1);
  if (text) {
    memmove(keys->cell + k + 1, keys->cell + k, sizeof(OV *) * (size_t)(n - k));
    keys->cell[k] = text;
  } else {
    memmove(keys->re + k + 1, keys->re + k, sizeof(double) * (size_t)(n - k));
    keys->re[k] = x;
  }
  memmove(vals->cell + k + 1, vals->cell + k, sizeof(OV *) * (size_t)(n - k));
  vals->cell[k] = oc_ref(in[2]);
  keys->c = vals->c = n + 1;
}
/* __map_remove__ (OBJ, KEYS): drop the key, or each key in a cell or a numeric array; a missing one does not matter */
OCB(__map_remove__) {
  OV *keys, *vals, *q;
  oc_idx i, n, k, m;
  OC_BI_PROLOGUE;
  oc_nargchk("__map_remove__", nin, 2, 2);
  keys = ol_map_part(in[0], "keys", 1);
  vals = ol_map_part(in[0], "vals", 1);
  q = in[1];
  n = q->cls == OC_CELL || (keys->cls != OC_CELL && ol_map_is_num(q)) ? oc_numel(q) : 1;
  for (i = 0; i < n; i++) {
    if (q->cls == OC_CELL) k = ol_map_lookup(keys, q->cell[i]);
    else if (keys->cls != OC_CELL && ol_map_is_num(q)) k = ol_map_find(keys, oc_saturate(keys->cls, q->re[i]), NULL);
    else k = ol_map_lookup(keys, q);
    if (k < 0) continue;
    m = oc_numel(keys) - k - 1;
    if (keys->cls == OC_CELL) {
      oc_unref(keys->cell[k]);
      memmove(keys->cell + k, keys->cell + k + 1, sizeof(OV *) * (size_t)m);
    } else {
      memmove(keys->re + k, keys->re + k + 1, sizeof(double) * (size_t)m);
    }
    oc_unref(vals->cell[k]);
    memmove(vals->cell + k, vals->cell + k + 1, sizeof(OV *) * (size_t)m);
    keys->c--;
    vals->c--;
  }
}
