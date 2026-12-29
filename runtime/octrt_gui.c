/*
 * octrt_gui.c - entry point of the native Handle Graphics runtime.
 *
 * The compiler defines OCTC_GUI when the program references any graphics function
 * (see gui/gui_builtins.def); then the full GUI is compiled in: a software renderer,
 * fonts, PNG output and exactly one platform backend (Win32, X11 wire protocol, or
 * Cocoa through the Objective-C runtime). Otherwise every graphics builtin is a tiny
 * stub and programs stay small and dependency-free.
 */
#include "octrt.h"

#if defined(OCTC_GUI) && OCTC_GUI

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include "gui/octgui.h"
#include "gui/gf_font.c"
#include "gui/gp_png.c"
#include "gui/gb_win32.c"
#include "gui/gb_x11.c"
#include "gui/gb_cocoa.c"
#include "gui/gui.h"
#include "gui/gui_draw.c"
#include "gui/gui_core.c"
#include "gui/gui_plot.c"
#include "gui/gui_3d.c"
#include "gui/gui_3dapi.c"
#include "gui/gui_tools.c"
#include "gui/gui_contour.c"
#include "gui/gui_table.c"
#include "gui/gui_dialogs.c"

#else

#define OC_BUILTIN(name)                                                                                               \
  OCB(name) {                                                                                                          \
    OC_BI_PROLOGUE;                                                                                                    \
    oc_error("octc: '%s' needs the graphics runtime, which this program was built without (call it directly in "     \
             "the program, or build with --gui)",                                                                      \
             #name);                                                                                                   \
  }
#include "gui/gui_builtins.def"
#undef OC_BUILTIN

#endif
