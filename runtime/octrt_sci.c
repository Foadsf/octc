/*
 * octrt_sci.c - Scilab language support, compiled only into Scilab programs.
 * See octrt_sci.h for the value mapping. SPDX-License-Identifier: MIT
 */
#include "octrt.h"
#ifdef OCTC_SCILAB
#define OCTC_RT_VERSION "2026"
#include "sci_core.c"
#include "sci_disp.c"
#include "sci_poly.c"
#include "sci_str.c"
#include "sci_lib.c"
#if defined(OCTC_GUI) && OCTC_GUI
#include "gui/gui_scilab.c"
#endif
#endif
