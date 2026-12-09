/*
 * octrt_io.c - archives (zip/gzip/tar, native inflate/deflate), image files, preferences,
 * clipboard, binary file I/O and data file formats. The pieces live in io_*.c files that
 * are included below (the runtime is amalgamated into one translation unit).
 */
#include "octrt.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <sys/utime.h>
#include <windows.h>
#else
#include <dirent.h>
#include <unistd.h>
#include <utime.h>
#endif

#include "io_usage.c"
#include "io_zlib.c"
#include "io_archive.c"
#include "io_image.c"
#include "io_jpeg.c"
#include "io_imgfn.c"
#include "io_file.c"
#include "io_scan.c"
#include "io_save.c"
#include "io_mat.c"
#include "io_bin.c"
#include "io_clip.c"
#include "io_text.c"
#include "io_json.c"
#include "io_textscan.c"
