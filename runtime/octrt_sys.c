/*
 * octrt_sys.c - file system and path builtins: fileparts, fullfile, filesep, pathsep,
 * pwd, cd, tempdir, tempname, dir, isfile, isfolder, isdir, mkdir, rmdir, delete,
 * unlink, copyfile, movefile, getpid, addpath/rmpath/genpath/path (compile-time
 * resolved; no-ops at run time), merge, and the run-time side of mfilename.
 */
#include "octrt.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <windows.h>
#define SY_SEP '\\'
#define SY_PATHSEP ";"
#else
#include <dirent.h>
#include <stdint.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#define SY_SEP '/'
#define SY_PATHSEP ":"
#endif

void (*oc_hook_main_end)(void);
void (*oc_hook_pause)(double);
void (*oc_hook_delete_handles)(OV *);
#ifdef _WIN32
void (*oc_hook_serve)(int ms);
#endif

static char *sy_str(OV *v, const char *fname) {
  if (!v || (v->cls != OC_CHAR && !oc_isempty(v))) oc_error("%s: argument must be a string", fname);
  return oc_to_cstr(v);
}

static int sy_issep(char c) {
#ifdef _WIN32
  return c == '/' || c == '\\';
#else
  return c == '/';
#endif
}

/* ---- files compiled into the executable (--add-file) ---- */
typedef struct {
  char *key;
  const unsigned char *data;
  size_t n;
} sy_added;
static sy_added *sy_files;
static int sy_nfiles;

/* PATH made absolute, without "." and ".." parts, with '/' as separator (and in lower case on Windows,
   where names differing only in case are the same file) */
static char *sy_key(const char *path) {
  char cwd[4096] = "", *s, *r, *w;
  int abs_path = sy_issep(path[0]);
#ifdef _WIN32
  abs_path = abs_path || (path[0] && path[1] == ':');
  if (!abs_path && !_getcwd(cwd, sizeof cwd)) cwd[0] = 0;
#else
  if (!abs_path && !getcwd(cwd, sizeof cwd)) cwd[0] = 0;
#endif
  s = (char *)oc_malloc(strlen(cwd) + strlen(path) + 2);
  sprintf(s, "%s%s%s", cwd, abs_path ? "" : "/", path);
  r = w = (char *)oc_malloc(strlen(s) + 2);
  {
    const char *p = s;
    while (*p) {
      size_t k = 0;
      while (p[k] && !sy_issep(p[k])) k++;
      if (k == 2 && p[0] == '.' && p[1] == '.') {
        while (w > r && *--w != '/') {
        }
      } else if (k && !(k == 1 && p[0] == '.')) {
        size_t i;
        if (w > r || sy_issep(s[0])) *w++ = '/';
        for (i = 0; i < k; i++) {
          char c = p[i];
#ifdef _WIN32
          if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
#endif
          *w++ = c;
        }
      }
      p += k;
      while (*p && sy_issep(*p)) p++;
    }
  }
  *w = 0;
  free(s);
  return r;
}

void oc_add_file(const char *name, const unsigned char *data, size_t n) {
  OV *v = oc_mfilename_full(name, 0);
  char *full = oc_to_cstr(v);
  sy_files = (sy_added *)oc_realloc(sy_files, (size_t)(sy_nfiles + 1) * sizeof *sy_files);
  sy_files[sy_nfiles].key = sy_key(full);
  sy_files[sy_nfiles].data = data;
  sy_files[sy_nfiles++].n = n;
  free(full);
  oc_unref(v);
}

int oc_added_file(const char *path, const unsigned char **data, size_t *n) {
  char *k;
  int i, r = 0;
  if (!sy_nfiles || !path || !*path) return 0;
  k = sy_key(path);
  for (i = 0; i < sy_nfiles && !r; i++)
    if (!strcmp(sy_files[i].key, k)) {
      if (data) *data = sy_files[i].data;
      if (n) *n = sy_files[i].n;
      r = 1;
    }
  free(k);
  return r;
}

/* An unnamed temporary file, gone when it is closed */
static FILE *sy_scratch(void) {
#ifdef _WIN32
  char dir[MAX_PATH + 2], name[MAX_PATH + 2];
  HANDLE h;
  int fd;
  if (!GetTempPathA((DWORD)sizeof dir, dir) || !GetTempFileNameA(dir, "oct", 0, name)) return NULL;
  h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                  FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
  if (h == INVALID_HANDLE_VALUE) return NULL;
  fd = _open_osfhandle((intptr_t)h, _O_RDWR | _O_BINARY);
  if (fd < 0) {
    CloseHandle(h);
    return NULL;
  }
  return _fdopen(fd, "w+b");
#else
  return tmpfile();
#endif
}

FILE *oc_fopen(const char *path, const char *mode) {
  FILE *f = (fopen)(path, mode);
  const unsigned char *data;
  size_t n;
  int e = errno;
  if (f || mode[0] != 'r' || strchr(mode, '+') || !oc_added_file(path, &data, &n)) return f;
  f = sy_scratch();
  if (!f) {
    errno = e;
    return NULL;
  }
  if (fwrite(data, 1, n, f) != n) {
    fclose(f);
    errno = e;
    return NULL;
  }
  rewind(f);
  return f;
}

static int sy_added_stat(const char *p, int *isdir, double *size, double *mtime) {
  size_t n;
  if (!oc_added_file(p, NULL, &n)) return 0;
  if (isdir) *isdir = 0;
  if (size) *size = (double)n;
  if (mtime) *mtime = 0;
  return 1;
}

static int sy_stat(const char *p, int *isdir, double *size, double *mtime) {
#ifdef _WIN32
  struct _stat64 st;
  if (_stat64(p, &st) != 0) return sy_added_stat(p, isdir, size, mtime);
  if (isdir) *isdir = (st.st_mode & _S_IFDIR) != 0;
#else
  struct stat st;
  if (stat(p, &st) != 0) return sy_added_stat(p, isdir, size, mtime);
  if (isdir) *isdir = S_ISDIR(st.st_mode);
#endif
  if (size) *size = (double)st.st_size;
  if (mtime) *mtime = (double)st.st_mtime;
  return 1;
}

/* [dir, name, ext] = fileparts(filename) */
OCB(fileparts) {
  char *s, *slash = NULL, *dot, *p;
  OC_BI_PROLOGUE;
  oc_nargchk("fileparts", nin, 1, 1);
  if (in[0]->cls != OC_CHAR && !oc_isempty(in[0])) oc_error("fileparts: FILENAME must be a single string");
  if (in[0]->r > 1) oc_error("fileparts: FILENAME must be a single string");
  s = oc_to_cstr(in[0]);
  for (p = s; *p; p++)
    if (sy_issep(*p)) slash = p;
  {
    char *base = slash ? slash + 1 : s;
    dot = strrchr(base, '.');
    if (slash) out[0] = oc_strn(s, (size_t)(slash == s ? 1 : slash - s));
    else out[0] = oc_str("");
    if (nout > 1) out[1] = dot ? oc_strn(base, (size_t)(dot - base)) : oc_str(base);
    if (nout > 2) out[2] = dot ? oc_str(dot) : oc_str("");
  }
  free(s);
}

/* one file name for fullfile: the parts joined with one separator between them */
static OV *sy_join(OV **part, int n, oc_idx which) {
  size_t len = 0, cap = 64, i, o = 0;
  char *r = (char *)oc_malloc(cap);
  int k, unc = 0;
  OV *v;
  r[0] = 0;
  for (k = 0; k < n; k++) {
    OV *x = part[k];
    char *s;
    size_t l;
    if (x->cls == OC_CELL) x = x->cell[oc_numel(x) == 1 ? 0 : which];
    s = oc_to_cstr(x);
    l = strlen(s);
    if (len + l + 2 >= cap) {
      cap = (len + l) * 2 + 16;
      r = (char *)oc_realloc(r, cap);
    }
    if (k > 0) r[len++] = SY_SEP;
    memcpy(r + len, s, l + 1);
    len += l;
    free(s);
#ifdef _WIN32
    if (k == 0) { /* "/C:/x" is "C:\x"; two separators in front are a network path */
      size_t lead = 0;
      while (sy_issep(r[lead])) lead++;
      if (lead && isalpha((unsigned char)r[lead]) && r[lead + 1] == ':') {
        memmove(r, r + lead, len - lead + 1);
        len -= lead;
      } else
        unc = lead >= 2;
    }
#endif
  }
  if (unc) o = 1; /* keeps the first of the two */
  for (i = o; i < len; i++) {
    if (sy_issep(r[i])) {
      if (o > (size_t)unc && r[o - 1] == SY_SEP) continue;
      r[o++] = SY_SEP;
    } else
      r[o++] = r[i];
  }
  if (unc) r[0] = SY_SEP;
  v = oc_strn(r, o);
  free(r);
  return v;
}

OCB(fullfile) {
  OV **part = (OV **)oc_malloc(sizeof(OV *) * (size_t)(nin + 1)), *size = NULL;
  int k, n = 0, cells = 0;
  oc_idx i;
  OC_BI_PROLOGUE;
  for (k = 0; k < nin; k++) {
    OV *x = in[k];
    if (x->cls == OC_CELL) {
      for (i = 0; i < oc_numel(x); i++)
        if (x->cell[i]->cls != OC_CHAR) break;
      if (i < oc_numel(x)) {
        free(part);
        oc_error("fullfile: input must either be strings or cell strings");
      }
      cells = 1;
      if (oc_numel(x) != 1) {
        if (size && !(size->r == x->r && size->c == x->c && oc_numel(size) == oc_numel(x))) {
          free(part);
          oc_error("fullfile: cell string input must be scalar or of the same size");
        }
        size = x;
      }
    } else if (oc_isempty(x))
      continue;
    else if (x->cls != OC_CHAR) {
      free(part);
      oc_error("fullfile: input must either be strings or cell strings");
    }
    part[n++] = x;
  }
  if (!cells) out[0] = n ? sy_join(part, n, 0) : oc_str("");
  else {
    out[0] = oc_alloc(OC_CELL, size ? size->r : 1, size ? size->c : 1);
    for (i = 0; i < oc_numel(out[0]); i++) {
      oc_unref(out[0]->cell[i]);
      out[0]->cell[i] = sy_join(part, n, i);
    }
  }
  free(part);
}

OCB(filesep) {
  char s[2] = {SY_SEP, 0};
  OC_BI_PROLOGUE;
  out[0] = oc_str(s);
}

OCB(pathsep) {
  OC_BI_PROLOGUE;
  out[0] = oc_str(SY_PATHSEP);
}

OCB(pwd) {
  char buf[4096];
  OC_BI_PROLOGUE;
#ifdef _WIN32
  if (!_getcwd(buf, sizeof buf)) buf[0] = 0;
#else
  if (!getcwd(buf, sizeof buf)) buf[0] = 0;
#endif
  out[0] = oc_str(buf);
}

OCB(cd) {
  char *s;
  OC_BI_PROLOGUE;
  if (nin == 0) {
    const char *h = getenv("HOME");
#ifdef _WIN32
    if (!h) h = getenv("USERPROFILE");
#endif
    /* S7: with no home directory, report the current directory instead
     * of returning with out[0] unset. */
    if (!h) {
      if (nout > 0) oc_bi_pwd(caps, 0, NULL, 1, out);
      return;
    }
    s = oc_strdup(h);
  } else
    s = sy_str(in[0], "cd");
#ifdef _WIN32
  if (_chdir(s) != 0)
#else
  if (chdir(s) != 0)
#endif
  {
    char msg[512];
    snprintf(msg, sizeof msg, "cd: %s: No such file or directory", s);
    free(s);
    oc_error("%s", msg);
  }
  free(s);
  if (nout > 0) oc_bi_pwd(caps, 0, NULL, 1, out);
}

static void sy_tempdir(char *buf, size_t n) {
  const char *t = getenv("TMPDIR");
#ifdef _WIN32
  if (!t || !*t) t = getenv("TEMP");
  if (!t || !*t) t = getenv("TMP");
  if (!t || !*t) t = "C:\\Windows\\Temp";
#else
  if (!t || !*t) t = "/tmp";
#endif
  snprintf(buf, n, "%s", t);
  {
    size_t l = strlen(buf);
    while (l > 1 && sy_issep(buf[l - 1])) buf[--l] = 0;
  }
}

OCB(tempdir) {
  char b[2048];
  OC_BI_PROLOGUE;
  sy_tempdir(b, sizeof b);
  out[0] = oc_str(b);
}

OCB(tempname) {
  char b[2048], d[2048], pre[256] = "oct-";
  static unsigned counter;
  OC_BI_PROLOGUE;
  if (nin >= 1 && !oc_isempty(in[0])) {
    char *s = oc_to_cstr(in[0]);
    snprintf(d, sizeof d, "%s", s);
    free(s);
  } else
    sy_tempdir(d, sizeof d);
  if (nin >= 2) {
    char *s = oc_to_cstr(in[1]);
    snprintf(pre, sizeof pre, "%s", s);
    free(s);
  }
  {
    unsigned x = (unsigned)time(NULL) ^ (unsigned)(++counter * 2654435761u) ^ (unsigned)clock();
    static const char al[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    char r[7];
    int k;
    for (k = 0; k < 6; k++) {
      x = x * 1103515245u + 12345u;
      r[k] = al[(x >> 16) % 62];
    }
    r[6] = 0;
    snprintf(b, sizeof b, "%s%c%s%s", d, SY_SEP, pre, r);
  }
  out[0] = oc_str(b);
}

OCB(isfile) {
  int isd = 0;
  char *s;
  OC_BI_PROLOGUE;
  oc_nargchk("isfile", nin, 1, 1);
  if (in[0]->cls != OC_CHAR) {
    out[0] = oc_logical(0);
    return;
  }
  s = oc_to_cstr(in[0]);
  out[0] = oc_logical(sy_stat(s, &isd, NULL, NULL) && !isd);
  free(s);
}

OCB(isfolder) {
  int isd = 0;
  char *s;
  OC_BI_PROLOGUE;
  oc_nargchk("isfolder", nin, 1, 1);
  if (in[0]->cls != OC_CHAR) {
    out[0] = oc_logical(0);
    return;
  }
  s = oc_to_cstr(in[0]);
  out[0] = oc_logical(sy_stat(s, &isd, NULL, NULL) && isd);
  free(s);
}

OCB(isdir) { oc_bi_isfolder(caps, nin, in, nout, out); }

OCB(mkdir) {
  char *s, *full;
  int rc, isd = 0;
  OC_BI_PROLOGUE;
  oc_nargchk("mkdir", nin, 1, 2);
  s = sy_str(in[0], "mkdir");
  if (nin == 2) {
    char *b = sy_str(in[1], "mkdir");
    full = (char *)oc_malloc(strlen(s) + strlen(b) + 2);
    sprintf(full, "%s%c%s", s, SY_SEP, b);
    free(b);
    free(s);
  } else
    full = s;
  if (sy_stat(full, &isd, NULL, NULL) && isd) rc = 0;
  else {
    /* create parents as needed */
    char *p;
    for (p = full + 1; *p; p++)
      if (sy_issep(*p)) {
        char c = *p;
        *p = 0;
#ifdef _WIN32
        _mkdir(full);
#else
        mkdir(full, 0777);
#endif
        *p = c;
      }
#ifdef _WIN32
    rc = _mkdir(full);
#else
    rc = mkdir(full, 0777);
#endif
  }
  if (nout > 0) out[0] = oc_logical(rc == 0);
  if (nout > 1) out[1] = oc_str(rc == 0 ? "" : strerror(errno));
  if (nout > 2) out[2] = oc_str(rc == 0 ? "" : "mkdir");
  if (rc != 0 && nout == 0) {
    char msg[600];
    snprintf(msg, sizeof msg, "mkdir: %s: %s", full, strerror(errno));
    free(full);
    oc_error("%s", msg);
  }
  free(full);
}

int io_rmdir_recursive(const char *path); /* octrt_io.c */

OCB(rmdir) {
  char *s;
  int rc;
  OC_BI_PROLOGUE;
  oc_nargchk("rmdir", nin, 1, 2);
  if (in[0]->cls != OC_CHAR) oc_error("rmdir: DIR must be a string");
  s = sy_str(in[0], "rmdir");
  if (nin == 2) {
    char *o = sy_str(in[1], "rmdir");
    int is_s = !strcmp(o, "s");
    free(o);
    if (!is_s) {
      free(s);
      oc_error("rmdir: second argument must be \"s\" for recursive removal");
    }
    {
      int isd = 0;
      if (!sy_stat(s, &isd, NULL, NULL) || !isd) {
        if (nout > 0) out[0] = oc_logical(0);
        if (nout > 1) {
#ifdef _WIN32
          out[1] = oc_str("The system cannot find the path specified.\n");
#else
          out[1] = oc_str("No such file or directory");
#endif
        }
        if (nout > 2) out[2] = oc_str("rmdir");
        if (nout == 0) {
          free(s);
#ifdef _WIN32
          oc_error("rmdir: operation failed: The system cannot find the path specified.\n");
#else
          oc_error("rmdir: operation failed: No such file or directory");
#endif
        }
        free(s);
        return;
      }
    }
    rc = io_rmdir_recursive(s) ? 0 : -1;
  } else
#ifdef _WIN32
    rc = _rmdir(s);
#else
    rc = rmdir(s);
#endif
  if (nout > 0) out[0] = oc_logical(rc == 0);
  if (nout > 1) out[1] = oc_str(rc == 0 ? "" : strerror(errno));
  if (nout > 2) out[2] = oc_str(rc == 0 ? "" : "rmdir");
  if (rc != 0 && nout == 0) {
    char msg[600];
    snprintf(msg, sizeof msg, "rmdir: operation failed: %s", strerror(errno));
    free(s);
    oc_error("%s", msg);
  }
  free(s);
}

/* simple glob matching for '*' and '?'; iterative star-backtracking so
 * adversarial patterns cannot take exponential time (S4: the old
 * recursion hung on e.g. dir('*a*a*a*...*b') over a long all-'a' name). */
static int sy_match(const char *pat, const char *s) {
  const char *star = NULL, *ss = s;
  while (*s) {
    if (*pat == '?' || *pat == *s) { pat++; s++; }
    else if (*pat == '*') { star = pat++; ss = s; }
    else if (star) { pat = star + 1; s = ++ss; }
    else return 0;
  }
  while (*pat == '*') pat++;
  return !*pat;
}

static void sy_delete_file(const char *pat) {
  /* supports wildcards in the file part */
  if (strchr(pat, '*') || strchr(pat, '?')) {
    char dir[2048], *slash = NULL;
    const char *p, *fp;
    for (p = pat; *p; p++)
      if (sy_issep(*p)) slash = (char *)p;
    if (slash) {
      snprintf(dir, sizeof dir, "%.*s", (int)(slash - pat), pat);
      fp = slash + 1;
    } else {
      strcpy(dir, ".");
      fp = pat;
    }
#ifdef _WIN32
    {
      struct _finddata_t fd;
      char spec[2100];
      intptr_t h;
      snprintf(spec, sizeof spec, "%s\\*", dir);
      h = _findfirst(spec, &fd);
      if (h != -1) {
        do {
          if (!(fd.attrib & _A_SUBDIR) && sy_match(fp, fd.name)) {
            char full[2400];
            snprintf(full, sizeof full, "%s\\%s", dir, fd.name);
            remove(full);
          }
        } while (_findnext(h, &fd) == 0);
        _findclose(h);
      }
    }
#else
    {
      DIR *d = opendir(dir);
      struct dirent *de;
      if (d) {
        while ((de = readdir(d))) {
          char full[2400];
          int isd = 0;
          snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
          if (sy_match(fp, de->d_name) && sy_stat(full, &isd, NULL, NULL) && !isd) remove(full);
        }
        closedir(d);
      }
    }
#endif
    return;
  }
  if (remove(pat) != 0) oc_warning("delete: %s: %s", pat, strerror(errno));
}

OCB(delete) {
  int k;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to delete");
  if (in[0]->cls == OC_OBJECT) {
    oc_obj_bi_delete(in[0]);
    return;
  }
  if (in[0]->cls == OC_CHAR) {
    for (k = 0; k < nin; k++) {
      char *s = sy_str(in[k], "delete");
      sy_delete_file(s);
      free(s);
    }
    return;
  }
  if (oc_hasdata_cls(in[0]->cls)) {
    if (oc_isempty(in[0])) return;
    if (!oc_hook_delete_handles) oc_error("delete: invalid graphics handle");
    oc_hook_delete_handles(in[0]);
    return;
  }
  oc_error("delete: first argument must be a filename or graphics handle");
}

OCB(unlink) {
  char *s;
  int rc;
  OC_BI_PROLOGUE;
  oc_nargchk("unlink", nin, 1, 1);
  s = sy_str(in[0], "unlink");
  rc = remove(s);
  free(s);
  if (nout > 0) out[0] = oc_scalar(rc == 0 ? 0 : -1);
  if (nout > 1) out[1] = oc_str(rc == 0 ? "" : strerror(errno));
}

static int sy_copy(const char *a, const char *b) {
  FILE *in = fopen(a, "rb"), *o;
  char buf[65536];
  size_t n;
  int isd = 0;
  char target[4096];
  if (!in) return 0;
  if (sy_stat(b, &isd, NULL, NULL) && isd) {
    const char *base = a, *p;
    for (p = a; *p; p++)
      if (sy_issep(*p)) base = p + 1;
    snprintf(target, sizeof target, "%s%c%s", b, SY_SEP, base);
    b = target;
  }
  o = fopen(b, "wb");
  if (!o) {
    fclose(in);
    return 0;
  }
  while ((n = fread(buf, 1, sizeof buf, in)) > 0)
    if (fwrite(buf, 1, n, o) != n) {
      fclose(in);
      fclose(o);
      return 0;
    }
  fclose(in);
  return fclose(o) == 0;
}

OCB(copyfile) {
  char *a, *b;
  int ok;
  OC_BI_PROLOGUE;
  oc_nargchk("copyfile", nin, 2, 3);
  a = sy_str(in[0], "copyfile");
  b = sy_str(in[1], "copyfile");
  ok = sy_copy(a, b);
  free(a);
  free(b);
  if (nout > 0) out[0] = oc_logical(ok);
  if (nout > 1) out[1] = oc_str(ok ? "" : "copyfile: operation failed");
  if (!ok && nout == 0) oc_error("copyfile: operation failed");
}

OCB(movefile) {
  char *a, *b;
  int ok;
  OC_BI_PROLOGUE;
  oc_nargchk("movefile", nin, 2, 3);
  a = sy_str(in[0], "movefile");
  b = sy_str(in[1], "movefile");
  ok = rename(a, b) == 0;
  if (!ok && sy_copy(a, b)) ok = remove(a) == 0;
  free(a);
  free(b);
  if (nout > 0) out[0] = oc_logical(ok);
  if (nout > 1) out[1] = oc_str(ok ? "" : "movefile: operation failed");
  if (!ok && nout == 0) oc_error("movefile: operation failed");
}

OCB(getpid) {
  OC_BI_PROLOGUE;
#ifdef _WIN32
  out[0] = oc_scalar((double)_getpid());
#else
  out[0] = oc_scalar((double)getpid());
#endif
}

/* dir(path): struct array name, folder, date, bytes, isdir, datenum, statinfo */
static void sy_dir_add(oc_list *names, oc_list *folders, oc_list *bytes, oc_list *isdirs, oc_list *dates,
                       const char *folder, const char *name) {
  char full[4096];
  int isd = 0;
  double size = 0, mt = 0;
  snprintf(full, sizeof full, "%s%c%s", folder, SY_SEP, name);
  sy_stat(full, &isd, &size, &mt);
  oc_list_push(names, oc_str(name));
  oc_list_push(folders, oc_str(folder));
  oc_list_push(bytes, oc_scalar(isd ? 0 : size));
  oc_list_push(isdirs, oc_logical(isd));
  oc_list_push(dates, oc_scalar(mt));
}

OCB(dir) {
  char *arg = nin >= 1 ? sy_str(in[0], "dir") : oc_strdup(".");
  char folder[4096], pat[1024] = "*";
  int isd = 0, k;
  oc_list names, folders, bytes, isdirs, dates;
  OV *s;
  OC_BI_PROLOGUE;
  memset(&names, 0, sizeof names);
  memset(&folders, 0, sizeof folders);
  memset(&bytes, 0, sizeof bytes);
  memset(&isdirs, 0, sizeof isdirs);
  memset(&dates, 0, sizeof dates);
  if (sy_stat(arg, &isd, NULL, NULL) && isd) {
    snprintf(folder, sizeof folder, "%s", arg);
  } else {
    char *slash = NULL, *p;
    for (p = arg; *p; p++)
      if (sy_issep(*p)) slash = p;
    if (slash) {
      snprintf(folder, sizeof folder, "%.*s", (int)(slash - arg), arg);
      if (!folder[0]) strcpy(folder, "/");
      snprintf(pat, sizeof pat, "%s", slash + 1);
    } else {
      strcpy(folder, ".");
      snprintf(pat, sizeof pat, "%s", arg);
    }
  }
  /* make folder absolute like Octave */
  {
    char cwd[4096];
    int abs_path = sy_issep(folder[0]);
#ifdef _WIN32
    if (folder[0] && folder[1] == ':') abs_path = 1;
    if (!abs_path && _getcwd(cwd, sizeof cwd))
#else
    if (!abs_path && getcwd(cwd, sizeof cwd))
#endif
    {
      char tmp[8200];
      if (!strcmp(folder, ".")) snprintf(tmp, sizeof tmp, "%s", cwd);
      else snprintf(tmp, sizeof tmp, "%s%c%s", cwd, SY_SEP, folder);
      snprintf(folder, sizeof folder, "%s", tmp);
    }
  }
#ifdef _WIN32
  {
    struct _finddata_t fd;
    char spec[4200];
    intptr_t h;
    snprintf(spec, sizeof spec, "%s\\*", folder);
    h = _findfirst(spec, &fd);
    if (h != -1) {
      do
        if (sy_match(pat, fd.name)) sy_dir_add(&names, &folders, &bytes, &isdirs, &dates, folder, fd.name);
      while (_findnext(h, &fd) == 0);
      _findclose(h);
    }
  }
#else
  {
    DIR *d = opendir(folder);
    struct dirent *de;
    if (d) {
      while ((de = readdir(d)))
        if (sy_match(pat, de->d_name)) sy_dir_add(&names, &folders, &bytes, &isdirs, &dates, folder, de->d_name);
      closedir(d);
    }
  }
#endif
  s = oc_struct_new(names.n, 1);
  oc_struct_addfield(s, "name");
  oc_struct_addfield(s, "folder");
  oc_struct_addfield(s, "date");
  oc_struct_addfield(s, "bytes");
  oc_struct_addfield(s, "isdir");
  oc_struct_addfield(s, "datenum");
  oc_struct_addfield(s, "statinfo");
  for (k = 0; k < names.n; k++) {
    double mt = dates.v[k]->re[0];
    time_t tt = (time_t)mt;
    struct tm *tmv = localtime(&tt);
    char db[64] = "";
    static const char *mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (tmv)
      snprintf(db, sizeof db, "%02d-%s-%04d %02d:%02d:%02d", tmv->tm_mday, mon[tmv->tm_mon], tmv->tm_year + 1900,
               tmv->tm_hour, tmv->tm_min, tmv->tm_sec);
    oc_struct_set(s, k, "name", oc_ref(names.v[k]));
    oc_struct_set(s, k, "folder", oc_ref(folders.v[k]));
    oc_struct_set(s, k, "date", oc_str(db));
    oc_struct_set(s, k, "bytes", oc_ref(bytes.v[k]));
    oc_struct_set(s, k, "isdir", oc_ref(isdirs.v[k]));
    oc_struct_set(s, k, "datenum", oc_scalar(mt / 86400.0 + 719529.0));
    oc_struct_set(s, k, "statinfo", oc_struct_new(1, 1));
  }
  oc_list_free(&names);
  oc_list_free(&folders);
  oc_list_free(&bytes);
  oc_list_free(&isdirs);
  oc_list_free(&dates);
  free(arg);
  if (nout == 0 && 0) return;
  out[0] = s;
}

/* Search-path functions: octc resolves functions at compile time (addpath calls with
   constant arguments are honoured by the compiler), so at run time these only keep
   the path string that path() reports. */
static char *sy_path;

OCB(path) {
  OC_BI_PROLOGUE;
  out[0] = oc_str(sy_path ? sy_path : ".");
}

/* Is directory d in the path string? Returns its position, or NULL. */
static char *sy_path_find(const char *d) {
  size_t ld = strlen(d);
  char *p = sy_path;
  while (p && *p) {
    size_t n = strcspn(p, SY_PATHSEP);
    if (n == ld && strncmp(p, d, n) == 0) return p;
    p += n;
    if (*p) p++;
  }
  return NULL;
}
static int sy_path_remove(const char *d) {
  char *p = sy_path_find(d);
  size_t n = strlen(d);
  if (!p) return 0;
  if (p[n]) memmove(p, p + n + 1, strlen(p + n + 1) + 1); /* with the separator behind it */
  else if (p > sy_path) p[-1] = 0;                        /* the last one: with the separator before it */
  else *p = 0;
  return 1;
}
/* Cuts the first directory off *s, a list as genpath returns it; without a separator at its end. */
static char *sy_path_next(char **s) {
  char *d = *s, *e;
  size_t n;
  if (!d) return NULL;
  e = strstr(d, SY_PATHSEP);
  if (e) *e = 0;
  *s = e ? e + 1 : NULL;
  for (n = strlen(d); n > 1 && sy_issep(d[n - 1]) && d[n - 2] != ':'; n--) d[n - 1] = 0;
  return d;
}

/* Directories that were on the search path when the program was compiled. Their functions are part of
   the executable, so nothing is missing when the folder itself is not there at run time. */
static char **sy_compiled;
static int sy_ncompiled;
void oc_compiled_dir(const char *d) {
  sy_compiled = (char **)oc_realloc(sy_compiled, (size_t)(sy_ncompiled + 1) * sizeof *sy_compiled);
  sy_compiled[sy_ncompiled++] = oc_strdup(d);
}
static int sy_compiled_in(const char *d) {
  OV *v = oc_mfilename_full("x", 0); /* a folder next to the program: from mfilename ("fullpath") */
  char *me = oc_to_cstr(v);
  size_t n = strlen(me) - 1;
  int k, r = n > 1 && strncmp(d, me, n) == 0;
  for (k = 0; k < sy_ncompiled && !r; k++) r = strcmp(d, sy_compiled[k]) == 0;
  free(me);
  oc_unref(v);
  return r;
}

/* addpath (DIR1, ..., OPTION): each DIR may be a list as genpath returns it. Directories that do
   not exist give a warning, as in Octave, which handles them from the last to the first when it
   prepends. */
OCB(addpath) {
  int k, i, n = 0, cap = 0, atend = 0;
  char **dirs = NULL;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to addpath");
  if (nout > 0) out[0] = oc_str(sy_path ? sy_path : ".");
  if (!sy_path) sy_path = oc_strdup(".");
  if (oc_isnumeric_cls(in[nin - 1]->cls) || in[nin - 1]->cls == OC_LOGICAL) {
    double v = oc_numel(in[nin - 1]) == 1 ? in[nin - 1]->re[0] : -1;
    if (v != 0 && v != 1) oc_error("addpath: OPTION must be '-begin'/0 or '-end'/1");
    atend = v == 1;
    nin--;
  } else if (in[nin - 1]->cls == OC_CHAR && (oc_str_eq(in[nin - 1], "-end") || oc_str_eq(in[nin - 1], "-END"))) {
    atend = 1;
    nin--;
  } else if (in[nin - 1]->cls == OC_CHAR && (oc_str_eq(in[nin - 1], "-begin") || oc_str_eq(in[nin - 1], "-BEGIN")))
    nin--;
  for (k = 0; k < nin; k++) {
    char *s, *rest, *d;
    if (in[k]->cls != OC_CHAR) oc_error("addpath: all arguments must be strings");
    rest = s = oc_to_cstr(in[k]);
    while ((d = sy_path_next(&rest)) != NULL) {
      if (!*d) continue;
      if (n == cap) {
        cap = cap ? 2 * cap : 8;
        dirs = (char **)oc_realloc(dirs, (size_t)cap * sizeof *dirs);
      }
      dirs[n++] = oc_strdup(d);
    }
    free(s);
  }
  for (i = 0; i < n; i++) {
    char *d = dirs[atend ? i : n - 1 - i], *np;
    int isdir = 0;
    if (!sy_stat(d, &isdir, NULL, NULL)) {
      if (!sy_compiled_in(d)) {
#ifdef _WIN32
        /* a folder on the way to it is missing, or only the last part */
        SetLastError(0);
        GetFileAttributesA(d);
        oc_warning("addpath: %s: The system cannot find the %s specified.\n", d,
                   GetLastError() == ERROR_PATH_NOT_FOUND ? "path" : "file");
#else
        oc_warning("addpath: %s: %s", d, strerror(errno));
#endif
      }
    } else if (!isdir) {
      /* Octave ignores a file silently */
    } else {
      sy_path_remove(d);
      np = (char *)oc_malloc(strlen(sy_path) + strlen(d) + 2);
      if (!*sy_path) strcpy(np, d);
      else if (!atend && sy_path[0] == '.' && (!sy_path[1] || sy_path[1] == SY_PATHSEP[0])) /* "." stays first */
        sprintf(np, ".%s%s%s", SY_PATHSEP, d, sy_path + 1);
      else if (atend) sprintf(np, "%s%s%s", sy_path, SY_PATHSEP, d);
      else sprintf(np, "%s%s%s", d, SY_PATHSEP, sy_path);
      free(sy_path);
      sy_path = np;
    }
    free(d);
  }
  free(dirs);
}

OCB(rmpath) {
  int k;
  OC_BI_PROLOGUE;
  if (nin < 1) oc_error("Invalid call to rmpath");
  if (nout > 0) out[0] = oc_str(sy_path ? sy_path : ".");
  for (k = 0; k < nin; k++) {
    char *s, *rest, *d;
    if (in[k]->cls != OC_CHAR) oc_error("rmpath: all arguments must be strings");
    rest = s = oc_to_cstr(in[k]);
    while ((d = sy_path_next(&rest)) != NULL)
      if (*d && !sy_path_remove(d) && !sy_compiled_in(d)) oc_warning("rmpath: %s: not found", d);
    free(s);
  }
}

OCB(genpath) {
  OC_BI_PROLOGUE;
  oc_nargchk("genpath", nin, 1, 3);
  out[0] = oc_ref(in[0]);
}

/* merge(mask, tval, fval) - also known as ifelse */
OCB(merge) {
  OC_BI_PROLOGUE;
  oc_nargchk("merge", nin, 3, 3);
  if (oc_numel(in[0]) == 1) {
    out[0] = oc_ref(oc_istrue(in[0]) ? in[1] : in[2]);
    return;
  }
  {
    OV *m = in[0], *r;
    oc_idx k, n = oc_numel(m);
    oc_class cls;
    if (!oc_hasdata_cls(in[1]->cls) || !oc_hasdata_cls(in[2]->cls)) oc_error("merge: TVAL and FVAL must be arrays");
    /* S3: keep the common class of TVAL/FVAL (e.g. char) instead of
     * always returning double. */
    cls = in[1]->cls == in[2]->cls ? (oc_class)in[1]->cls : OC_DOUBLE;
    r = oc_alloc(cls, m->r, m->c); oc_copy_dims(r, m);
    for (k = 0; k < n; k++) {
      OV *src = m->re[k] != 0 ? in[1] : in[2];
      r->re[k] = oc_numel(src) == 1 ? src->re[0] : src->re[k];
    }
    out[0] = r;
  }
}
OCB(ifelse) { oc_bi_merge(caps, nin, in, nout, out); }

/* run-time mfilename('fullpath'): <directory of the executable>/<name> */
OV *oc_mfilename_full(const char *base, int with_ext) {
  char exe[4096] = "", *slash = NULL, *p;
#ifdef _WIN32
  {
    DWORD n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);
    if (n == 0 || n >= sizeof exe) exe[0] = 0;
  }
#elif defined(__linux__)
  {
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[n > 0 ? n : 0] = 0;
  }
#elif defined(__APPLE__)
  {
    char raw[4096];
    uint32_t n = (uint32_t)sizeof raw;
    char *rp;
    if (_NSGetExecutablePath(raw, &n) != 0) raw[0] = 0;
    rp = raw[0] ? realpath(raw, NULL) : NULL;
    snprintf(exe, sizeof exe, "%s", rp ? rp : raw);
    free(rp);
  }
#else
  if (oc_argc() > 0 && oc_argv()[0]) {
    char *rp = realpath(oc_argv()[0], NULL);
    if (rp) {
      snprintf(exe, sizeof exe, "%s", rp);
      free(rp);
    } else
      snprintf(exe, sizeof exe, "%s", oc_argv()[0]);
  }
#endif
  for (p = exe; *p; p++)
    if (sy_issep(*p)) slash = p;
  if (slash) *slash = 0;
  else strcpy(exe, ".");
  {
    char r[4400];
    snprintf(r, sizeof r, "%s%c%s%s", exe, SY_SEP, base, with_ext ? ".m" : "");
    return oc_str(r);
  }
}

OCB(mfilename) {
  OC_BI_PROLOGUE;
  out[0] = oc_str("");
}

/* ------------------------------------------------------------------ evalc output capture
 * evalc compiles its literal code inline; at run time the process-level stdout and
 * stderr descriptors are pointed at a temporary file while that code runs, so every
 * kind of output (printf, disp, display, warnings) is captured exactly as printed.
 * The file of each nesting level stays open for the next capture, as creating one takes a
 * thousand times longer than writing to it; it is deleted when the program ends, however it ends.
 * It is written, emptied and read through its descriptor only: a FILE on top has a position and a
 * buffer of its own, and with glibc a reused file then began with zeros or gave the previous text. */
#ifdef _WIN32
#define sy_dup _dup
#define sy_dup2 _dup2
#define sy_close _close
#define sy_seek(fd, whence) _lseek(fd, 0, whence)
#define sy_read(fd, p, n) _read(fd, p, (unsigned)(n))
#define sy_truncate(fd) _chsize(fd, 0)
#else
#define sy_dup dup
#define sy_dup2 dup2
#define sy_close close
#define sy_seek(fd, whence) lseek(fd, 0, whence)
#define sy_read(fd, p, n) read(fd, p, n)
#define sy_truncate(fd) ftruncate(fd, 0)
#endif

typedef struct {
  int fd1, fd2;
  int tf, open; /* the file, kept for the next capture of this level; whether there is one */
} sy_capture;
static sy_capture sy_caps[32];
static int sy_ncap;

int oc_capture_begin(void) {
  sy_capture *c;
  char dir[2048], path[2300] = "";
  if (sy_ncap >= 32) oc_error("evalc: nested too deeply");
  c = &sy_caps[sy_ncap];
  fflush(stdout);
  fflush(stderr);
  if (c->open && (sy_seek(c->tf, SEEK_SET) != 0 || sy_truncate(c->tf) != 0)) {
    sy_close(c->tf);
    c->open = 0;
  }
  if (!c->open) {
    sy_tempdir(dir, sizeof dir);
    /* S6: create the capture file atomically (mkstemp) instead of a
     * predictable name + fopen, which another process could pre-create
     * (same TOCTOU class as the mkstemp issue in io_file.c). */
#ifdef _WIN32
    {
      /* Windows has no mkstemp: a per-process sequence number keeps
       * nested evalc captures in distinct files (dropping it made every
       * nesting level open the same literal "...-XXXXXX" path), and
       * _O_CREAT|_O_EXCL keeps creation atomic against pre-created files. */
      static unsigned seq;
      int fd = -1, tries;
      for (tries = 0; tries < 100 && fd < 0; tries++) {
        snprintf(path, sizeof path, "%s%coctc-evalc-%d-%u-%u.tmp", dir, SY_SEP,
                 (int)_getpid(), (unsigned)time(NULL), ++seq);
        fd = _open(path, _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY | _O_TEMPORARY, _S_IREAD | _S_IWRITE);
      }
      c->tf = fd;
    }
#else
    snprintf(path, sizeof path, "%s%coctc-evalc-%d-%u-XXXXXX", dir, SY_SEP,
             (int)getpid(), (unsigned)time(NULL));
    {
      int fd = mkstemp(path);
      if (fd >= 0) unlink(path); /* the open file lives on */
      c->tf = fd;
    }
#endif
    if (c->tf < 0) oc_error("evalc: cannot create temporary file '%s'", path);
    c->open = 1;
  }
  c->fd1 = sy_dup(1);
  c->fd2 = sy_dup(2);
  sy_dup2(c->tf, 1);
  sy_dup2(c->tf, 2);
  return sy_ncap++;
}

static void sy_capture_restore(int tok) {
  sy_capture *c;
  if (tok < 0 || tok >= sy_ncap) return;
  /* unwind anything nested deeper that an error skipped */
  while (sy_ncap - 1 > tok) sy_capture_restore(sy_ncap - 1);
  c = &sy_caps[tok];
  fflush(stdout);
  fflush(stderr);
  if (c->fd1 >= 0) {
    sy_dup2(c->fd1, 1);
    sy_close(c->fd1);
  }
  if (c->fd2 >= 0) {
    sy_dup2(c->fd2, 2);
    sy_close(c->fd2);
  }
  sy_ncap = tok;
}

OV *oc_capture_end(int tok) {
  sy_capture *c = &sy_caps[tok];
  OV *r;
  char *buf;
  long n;
  size_t got = 0, i, j;
  sy_capture_restore(tok);
  n = (long)sy_seek(c->tf, SEEK_END);
  if (n < 0) n = 0;
  sy_seek(c->tf, SEEK_SET);
  buf = (char *)malloc((size_t)n + 1);
  if (!buf) return oc_str("");
  while (got < (size_t)n) { /* a read may return less than asked for */
    size_t want = (size_t)n - got;
    long k = (long)sy_read(c->tf, buf + got, want > (1u << 30) ? (1u << 30) : want);
    if (k <= 0) break;
    got += (size_t)k;
  }
  /* text-mode streams write CRLF on Windows; Octave strings use LF */
  for (i = j = 0; i < got; i++)
    if (!(buf[i] == '\r' && i + 1 < got && buf[i + 1] == '\n')) buf[j++] = buf[i];
  r = oc_strn(buf, j);
  free(buf);
  return r;
}

void oc_capture_abort(int tok) {
  if (tok < 0 || tok >= sy_ncap) return;
  sy_capture_restore(tok);
}

/* ------------------------------------------------------------------ dlmread / csvread */
/* Octave picks the first of ",:; \t" on the first data line; a space or tab means
 * runs of whitespace separate fields. */
static int sy_dlm_auto(const char *line) {
  const char *p = line;
  while (*p == ' ' || *p == '\t') p++;
  for (; *p; p++) {
    if (*p == ',' || *p == ':' || *p == ';') return *p;
    if (*p == ' ' || *p == '\t') return ' ';
  }
  return ' ';
}
/* Parse a spreadsheet-style column ("A", "AB") or a cell ("B3"); returns chars consumed. */
static int sy_cellref(const char *s, long *row, long *col) {
  int k = 0;
  long c = 0, r = 0;
  while (s[k] && ((s[k] >= 'A' && s[k] <= 'Z') || (s[k] >= 'a' && s[k] <= 'z'))) {
    c = c * 26 + ((s[k] | 32) - 'a' + 1);
    k++;
  }
  if (!k) return 0;
  while (s[k] >= '0' && s[k] <= '9') r = r * 10 + (s[k++] - '0');
  *col = c - 1;
  *row = r - 1;
  return k;
}

static void sy_dlmread(const char *fname, int nin, OV **in, OV **out, int is_csv) {
  char *path, *data = NULL;
  int sep = is_csv ? ',' : 0, argi = 1;
  long r0 = 0, c0 = 0, r1 = -1, c1 = -1;
  double emptyval = 0;
  FILE *f;
  long fsz;
  oc_nargchk(fname, nin, 1, 7);
  path = sy_str(in[0], fname);
  if (!is_csv && nin > argi && in[argi]->cls == OC_CHAR && !oc_str_eq(in[argi], "emptyvalue")) {
    char *s = oc_to_cstr(in[argi]);
    if (!s[0]) sep = 0;
    else if (s[0] == '\\' && s[1] == 't') sep = '\t';
    else sep = (unsigned char)s[0];
    free(s);
    argi++;
  } else if (!is_csv && nin > argi && oc_isempty(in[argi])) {
    argi++;
  }
  if (nin > argi && !(in[argi]->cls == OC_CHAR && oc_str_eq(in[argi], "emptyvalue"))) {
    OV *a = in[argi];
    if (a->cls == OC_CHAR) {
      /* "A2..C10" or "A2:C10" */
      char *s = oc_to_cstr(a);
      const char *p = s;
      int k = sy_cellref(p, &r0, &c0);
      if (!k) oc_error("%s: error parsing RANGE", fname);
      p += k;
      while (*p == '.' || *p == ':') p++;
      if (*p && !sy_cellref(p, &r1, &c1)) oc_error("%s: error parsing RANGE", fname);
      free(s);
      argi++;
    } else if (oc_numel(a) == 4) {
      r0 = (long)a->re[0];
      c0 = (long)a->re[1];
      r1 = (long)a->re[2];
      c1 = (long)a->re[3];
      argi++;
    } else {
      r0 = (long)oc_to_double(a, fname);
      argi++;
      if (nin > argi && !(in[argi]->cls == OC_CHAR)) c0 = (long)oc_to_double(in[argi++], fname);
    }
  }
  while (nin > argi + 1 && in[argi]->cls == OC_CHAR && oc_str_eq(in[argi], "emptyvalue")) {
    emptyval = oc_to_double(in[argi + 1], fname);
    argi += 2;
  }
  f = fopen(path, "rb");
  if (!f) oc_error("%s: unable to open file '%s'", fname, path);
  free(path);
  fseek(f, 0, SEEK_END);
  fsz = ftell(f);
  fseek(f, 0, SEEK_SET);
  data = (char *)malloc((size_t)(fsz > 0 ? fsz : 0) + 2);
  if (!data) oc_error("%s: out of memory", fname);
  fsz = (long)fread(data, 1, (size_t)(fsz > 0 ? fsz : 0), f);
  fclose(f);
  data[fsz] = 0;
  {
    /* pass 1: split into lines and fields, recording values */
    long nrows = 0, ncols = 0, cap = 256, nvals = 0, vcap = 1024;
    long *rowstart = (long *)malloc(sizeof(long) * (size_t)cap);
    long *rowlen = (long *)malloc(sizeof(long) * (size_t)cap);
    double *vals = (double *)malloc(sizeof(double) * (size_t)vcap);
    char *lp = data;
    long row = 0;
    OV *m;
    long R, C, i, j;
    while (*lp) {
      char *le = lp;
      long nf = 0;
      int lsep;
      while (*le && *le != '\n') le++;
      if (*le) *le++ = 0;
      {
        size_t L = strlen(lp);
        if (L && lp[L - 1] == '\r') lp[L - 1] = 0;
      }
      if (row >= r0 && (r1 < 0 || row <= r1)) {
        char *p = lp;
        if (!sep) sep = sy_dlm_auto(lp);
        lsep = sep;
        if (nrows == cap) {
          cap *= 2;
          rowstart = (long *)realloc(rowstart, sizeof(long) * (size_t)cap);
          rowlen = (long *)realloc(rowlen, sizeof(long) * (size_t)cap);
        }
        rowstart[nrows] = nvals;
        if (lsep == ' ')
          while (*p == ' ' || *p == '\t') p++;
        while (*p || (nf > 0 && lsep != ' ' && p[-1] == (char)lsep)) {
          char *fe = p, *endp;
          double v;
          if (lsep == ' ') {
            while (*fe && *fe != ' ' && *fe != '\t') fe++;
          } else {
            while (*fe && *fe != (char)lsep) fe++;
          }
          {
            char save = *fe;
            *fe = 0;
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) v = emptyval;
            else {
              v = strtod(p, &endp);
              if (endp == p) {
                if (!strncmp(p, "Inf", 3) || !strncmp(p, "inf", 3)) v = INFINITY;
                else if (!strncmp(p, "-Inf", 4) || !strncmp(p, "-inf", 4)) v = -INFINITY;
                else if (!strncmp(p, "NaN", 3) || !strncmp(p, "nan", 3)) v = NAN;
                else v = emptyval;
              }
            }
            *fe = save;
          }
          if (nvals == vcap) {
            vcap *= 2;
            vals = (double *)realloc(vals, sizeof(double) * (size_t)vcap);
          }
          vals[nvals++] = v;
          nf++;
          if (!*fe) break;
          p = fe + 1;
          if (lsep == ' ') {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
          } else if (!*p) {
            /* trailing separator: one more empty field */
            if (nvals == vcap) {
              vcap *= 2;
              vals = (double *)realloc(vals, sizeof(double) * (size_t)vcap);
            }
            vals[nvals++] = emptyval;
            nf++;
            break;
          }
        }
        rowlen[nrows] = nf;
        if (nf > ncols) ncols = nf;
        nrows++;
      }
      row++;
      lp = le;
    }
    /* drop trailing blank lines */
    while (nrows > 0 && rowlen[nrows - 1] == 0) nrows--;
    C = ncols - c0;
    if (c1 >= 0 && c1 - c0 + 1 < C) C = c1 - c0 + 1;
    if (C < 0) C = 0;
    R = nrows;
    m = oc_alloc(OC_DOUBLE, R, C);
    for (i = 0; i < R; i++)
      for (j = 0; j < C; j++) {
        long k = c0 + j;
        m->re[i + j * R] = k < rowlen[i] ? vals[rowstart[i] + k] : emptyval;
      }
    free(rowstart);
    free(rowlen);
    free(vals);
    free(data);
    out[0] = m;
  }
}

OCB(dlmread) {
  OC_BI_PROLOGUE;
  sy_dlmread("dlmread", nin, in, out, 0);
}

OCB(csvread) {
  OC_BI_PROLOGUE;
  sy_dlmread("csvread", nin, in, out, 1);
}
