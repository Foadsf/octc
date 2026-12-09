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

#endif
