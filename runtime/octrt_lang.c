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
