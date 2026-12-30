/*
 * io_archive.c - file helpers, zip / gzip / tar readers and writers and the
 * unzip, zip, gunzip, gzip, untar, tar and unpack builtins.
 * Part of octrt_io.c (included, not compiled on its own).
 */

/* ---- string lists ---- */
typedef struct {
  char **v;
  int n, cap;
} io_slist;

static void io_sl_push(io_slist *l, const char *s) {
  if (l->n == l->cap) {
    l->cap = l->cap ? l->cap * 2 : 8;
    l->v = (char **)oc_realloc(l->v, sizeof(char *) * (size_t)l->cap);
  }
  l->v[l->n++] = oc_strdup(s);
}
static void io_sl_free(io_slist *l) {
  int i;
  for (i = 0; i < l->n; i++) free(l->v[i]);
  free(l->v);
  l->v = NULL;
  l->n = l->cap = 0;
}
static int io_cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* ---- files ---- */
static int io_read_file(const char *path, io_buf *b) {
  FILE *f = fopen(path, "rb");
  unsigned char tmp[65536];
  size_t got;
  if (!f) return -1;
  while ((got = fread(tmp, 1, sizeof tmp, f)) > 0) io_buf_put(b, tmp, got);
  fclose(f);
  io_buf_put(b, "", 1); /* a NUL behind the data, for the readers that search it as text */
  b->n--;
  return 0;
}
static int io_write_file(const char *path, const void *d, size_t n) {
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  if (n && fwrite(d, 1, n, f) != n) {
    fclose(f);
    return -1;
  }
  return fclose(f) == 0 ? 0 : -1;
}
static int io_isdir(const char *p) {
  int d = 0;
  return sy_stat(p, &d, NULL, NULL) && d;
}
static int io_exists(const char *p) { return sy_stat(p, NULL, NULL, NULL); }

static int io_mkdir1(const char *p) {
#ifdef _WIN32
  return _mkdir(p);
#else
  return mkdir(p, 0777);
#endif
}
/* mkdir -p */
static int io_mkdirs(const char *path) {
  char *s = oc_strdup(path), *p;
  int rc = 0;
  size_t n = strlen(s);
  while (n > 1 && sy_issep(s[n - 1])) s[--n] = 0;
  if (io_isdir(s)) {
    free(s);
    return 0;
  }
  for (p = s + 1; *p; p++)
    if (sy_issep(*p)) {
      char c = *p;
      *p = 0;
      if (!io_isdir(s)) io_mkdir1(s);
      *p = c;
    }
  rc = io_mkdir1(s);
  if (rc != 0 && io_isdir(s)) rc = 0;
  free(s);
  return rc;
}

static void io_listdir(const char *dir, io_slist *out) {
#ifdef _WIN32
  struct _finddata_t fd;
  char spec[4200];
  intptr_t h;
  snprintf(spec, sizeof spec, "%s\\*", dir);
  h = _findfirst(spec, &fd);
  if (h != -1) {
    do {
      if (strcmp(fd.name, ".") && strcmp(fd.name, "..")) io_sl_push(out, fd.name);
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
  }
#else
  DIR *d = opendir(dir);
  struct dirent *de;
  if (d) {
    while ((de = readdir(d)))
      if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) io_sl_push(out, de->d_name);
    closedir(d);
  }
#endif
  if (out->n > 1) qsort(out->v, (size_t)out->n, sizeof(char *), io_cmp_str);
}

static int io_has_wild(const char *s) { return strchr(s, '*') || strchr(s, '?') || strchr(s, '['); }

static int io_wmatch(const char *pat, const char *s) {
  if (!*pat) return !*s;
  if (*pat == '*') return io_wmatch(pat + 1, s) || (*s && io_wmatch(pat, s + 1));
  if (*pat == '[') {
    const char *q = pat + 1;
    int neg = 0, ok = 0;
    if (!*s) return 0;
    if (*q == '!' || *q == '^') {
      neg = 1;
      q++;
    }
    while (*q && (*q != ']' || q == pat + 1 + neg)) {
      if (q[1] == '-' && q[2] && q[2] != ']') {
        if ((unsigned char)*s >= (unsigned char)q[0] && (unsigned char)*s <= (unsigned char)q[2]) ok = 1;
        q += 3;
      } else {
        if (*s == *q) ok = 1;
        q++;
      }
    }
    if (*q != ']') return 0;
    return (ok != neg) && io_wmatch(q + 1, s + 1);
  }
  if (*s && (*pat == '?' || *pat == *s)) return io_wmatch(pat + 1, s + 1);
  return 0;
}

/* glob: wildcards in any path component; results sorted. A pattern without wildcards
 * matches itself when the file exists. */
static void io_glob1(const char *prefix, const char *rest, io_slist *out) {
  const char *sep = rest;
  char comp[1024], *next;
  size_t cl;
  while (*sep && !sy_issep(*sep)) sep++;
  cl = (size_t)(sep - rest);
  if (cl >= sizeof comp) return;
  memcpy(comp, rest, cl);
  comp[cl] = 0;
  while (*sep && sy_issep(*sep)) sep++;
  if (!io_has_wild(comp)) {
    next = (char *)oc_malloc(strlen(prefix) + cl + 3);
    if (*prefix) sprintf(next, "%s%s%s", prefix, (sy_issep(prefix[strlen(prefix) - 1]) ? "" : "/"), comp);
    else strcpy(next, comp);
    if (*sep) {
      if (io_isdir(next) || cl == 0) io_glob1(next, sep, out);
    } else if (io_exists(next)) {
      io_sl_push(out, next);
    }
    free(next);
  } else {
    io_slist names = {0, 0, 0};
    int i;
    io_listdir(*prefix ? prefix : ".", &names);
    for (i = 0; i < names.n; i++) {
      if (names.v[i][0] == '.' && comp[0] != '.') continue;
      if (!io_wmatch(comp, names.v[i])) continue;
      next = (char *)oc_malloc(strlen(prefix) + strlen(names.v[i]) + 3);
      if (*prefix) sprintf(next, "%s%s%s", prefix, (sy_issep(prefix[strlen(prefix) - 1]) ? "" : "/"), names.v[i]);
      else strcpy(next, names.v[i]);
      if (*sep) {
        if (io_isdir(next)) io_glob1(next, sep, out);
      } else {
        io_sl_push(out, next);
      }
      free(next);
    }
    io_sl_free(&names);
  }
}
static void io_glob(const char *pat, io_slist *out) {
  if (!io_has_wild(pat)) {
    if (io_exists(pat)) io_sl_push(out, pat);
    return;
  }
  {
    char prefix[8] = "";
    const char *rest = pat;
    if (sy_issep(pat[0])) {
      strcpy(prefix, "/");
      while (sy_issep(*rest)) rest++;
    } else if (pat[1] == ':' && pat[0] && !io_has_wild(pat + 0) ) {
      prefix[0] = pat[0];
      prefix[1] = ':';
      prefix[2] = '/';
      prefix[3] = 0;
      rest = pat + 2;
      while (sy_issep(*rest)) rest++;
    }
    io_glob1(prefix, rest, out);
  }
}

static char *io_abspath(const char *p) {
#ifdef _WIN32
  char buf[4200];
  DWORD n = GetFullPathNameA(p, (DWORD)sizeof buf, buf, NULL);
  if (n > 0 && n < sizeof buf) return oc_strdup(buf);
  return oc_strdup(p);
#else
  if (p[0] == '/') return oc_strdup(p);
  {
    char cwd[4096];
    char *r;
    if (!getcwd(cwd, sizeof cwd)) return oc_strdup(p);
    r = (char *)oc_malloc(strlen(cwd) + strlen(p) + 2);
    sprintf(r, "%s/%s", cwd, strcmp(p, ".") == 0 ? "" : p);
    return r;
  }
#endif
}

static int io_isabs(const char *p) {
  if (sy_issep(p[0])) return 1;
#ifdef _WIN32
  if (p[0] && p[1] == ':') return 1;
#endif
  return 0;
}

static char *io_join(const char *a, const char *b) {
  size_t la = strlen(a);
  char *r = (char *)oc_malloc(la + strlen(b) + 2);
  if (!la) strcpy(r, b);
  else sprintf(r, "%s%s%s", a, sy_issep(a[la - 1]) ? "" : "/", b);
  return r;
}

static const char *io_basename(const char *p) {
  const char *b = p, *q;
  for (q = p; *q; q++)
    if (sy_issep(*q)) b = q + 1;
  return b;
}

static void io_set_mtime(const char *path, double mtime) {
  struct tm *tmv;
  (void)tmv;
#ifdef _WIN32
  {
    struct _utimbuf ub;
    ub.actime = ub.modtime = (time_t)mtime;
    _utime(path, &ub);
  }
#else
  {
    struct utimbuf ub;
    ub.actime = ub.modtime = (time_t)mtime;
    utime(path, &ub);
  }
#endif
}

/* recursive removal (used by rmdir(d, 's')) */
static int io_rmtree(const char *path) {
  io_slist names = {0, 0, 0};
  int i, ok = 1;
  io_listdir(path, &names);
  for (i = 0; i < names.n; i++) {
    char *c = io_join(path, names.v[i]);
    if (io_isdir(c)) {
      if (!io_rmtree(c)) ok = 0;
    } else if (remove(c) != 0) {
      ok = 0;
    }
    free(c);
  }
  io_sl_free(&names);
#ifdef _WIN32
  if (_rmdir(path) != 0) ok = 0;
#else
  if (rmdir(path) != 0) ok = 0;
#endif
  return ok;
}

/* ---- DOS time ---- */
static void io_dostime(double mtime, uint16_t *dtime, uint16_t *ddate) {
  time_t t = (time_t)mtime;
  struct tm *tmv = localtime(&t);
  if (!tmv || tmv->tm_year < 80) {
    *dtime = 0;
    *ddate = (1 << 5) | 1 | (0 << 9);
    return;
  }
  *dtime = (uint16_t)((tmv->tm_hour << 11) | (tmv->tm_min << 5) | (tmv->tm_sec / 2));
  *ddate = (uint16_t)(((tmv->tm_year - 80) << 9) | ((tmv->tm_mon + 1) << 5) | tmv->tm_mday);
}
static double io_undostime(unsigned dtime, unsigned ddate) {
  struct tm t;
  memset(&t, 0, sizeof t);
  t.tm_year = (int)((ddate >> 9) & 127) + 80;
  t.tm_mon = (int)((ddate >> 5) & 15) - 1;
  t.tm_mday = (int)(ddate & 31);
  t.tm_hour = (int)(dtime >> 11);
  t.tm_min = (int)((dtime >> 5) & 63);
  t.tm_sec = (int)((dtime & 31) * 2);
  t.tm_isdst = -1;
  if (t.tm_mon < 0) t.tm_mon = 0;
  if (t.tm_mday < 1) t.tm_mday = 1;
  return (double)mktime(&t);
}

/* ---- zip reading ---- */
typedef struct {
  char *name;
  uint32_t crc;
  uint64_t csize, usize, lho;
  int method, flags;
  unsigned dtime, ddate;
  int isdir;
} io_zent;
typedef struct {
  io_zent *e;
  int n;
} io_zip;

static uint16_t io_u16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t io_u32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t io_u64(const unsigned char *p) { return (uint64_t)io_u32(p) | ((uint64_t)io_u32(p + 4) << 32); }

static void io_zip_free(io_zip *z) {
  int i;
  for (i = 0; i < z->n; i++) free(z->e[i].name);
  free(z->e);
  z->e = NULL;
  z->n = 0;
}

/* returns 0 on success */
static int io_zip_open(const unsigned char *d, size_t n, io_zip *z) {
  size_t i, eocd = (size_t)-1, cdoff, cdsize = 0;
  uint64_t count;
  int k;
  memset(z, 0, sizeof *z);
  if (n < 22) return -1;
  i = n - 22;
  for (;;) {
    if (d[i] == 'P' && d[i + 1] == 'K' && d[i + 2] == 5 && d[i + 3] == 6) {
      eocd = i;
      break;
    }
    if (i == 0 || n - i > 65557) break;
    i--;
  }
  if (eocd == (size_t)-1) return -1;
  count = io_u16(d + eocd + 10);
  cdsize = io_u32(d + eocd + 12);
  cdoff = io_u32(d + eocd + 16);
  if (eocd >= 20 && io_u32(d + eocd - 20) == 0x07064b50u) {
    uint64_t z64 = io_u64(d + eocd - 20 + 8);
    if (z64 + 56 <= n && io_u32(d + z64) == 0x06064b50u) {
      count = io_u64(d + z64 + 32);
      cdsize = (size_t)io_u64(d + z64 + 40);
      cdoff = (size_t)io_u64(d + z64 + 48);
    }
  }
  (void)cdsize;
  if (cdoff >= n) return -1;
  z->e = (io_zent *)oc_calloc((size_t)count + 1, sizeof(io_zent));
  for (k = 0; (uint64_t)k < count; k++) {
    io_zent *e = &z->e[z->n];
    size_t nl, xl, cl;
    const unsigned char *x;
    if (cdoff + 46 > n || io_u32(d + cdoff) != 0x02014b50u) break;
    e->flags = io_u16(d + cdoff + 8);
    e->method = io_u16(d + cdoff + 10);
    e->dtime = io_u16(d + cdoff + 12);
    e->ddate = io_u16(d + cdoff + 14);
    e->crc = io_u32(d + cdoff + 16);
    e->csize = io_u32(d + cdoff + 20);
    e->usize = io_u32(d + cdoff + 24);
    nl = io_u16(d + cdoff + 28);
    xl = io_u16(d + cdoff + 30);
    cl = io_u16(d + cdoff + 32);
    e->lho = io_u32(d + cdoff + 42);
    if (cdoff + 46 + nl + xl + cl > n) break;
    e->name = (char *)oc_malloc(nl + 1);
    memcpy(e->name, d + cdoff + 46, nl);
    e->name[nl] = 0;
    x = d + cdoff + 46 + nl;
    {
      size_t xp = 0;
      while (xp + 4 <= xl) {
        unsigned id = io_u16(x + xp), sz = io_u16(x + xp + 2);
        if (id == 1) {
          size_t q = xp + 4;
          if (e->usize == 0xffffffffu && q + 8 <= xp + 4 + sz) { e->usize = io_u64(x + q); q += 8; }
          if (e->csize == 0xffffffffu && q + 8 <= xp + 4 + sz) { e->csize = io_u64(x + q); q += 8; }
          if (e->lho == 0xffffffffu && q + 8 <= xp + 4 + sz) { e->lho = io_u64(x + q); q += 8; }
        }
        xp += 4 + sz;
      }
    }
    e->isdir = nl > 0 && (e->name[nl - 1] == '/' || e->name[nl - 1] == '\\');
    cdoff += 46 + nl + xl + cl;
    z->n++;
  }
  if (z->n == 0 && count > 0) {
    io_zip_free(z);
    return -1;
  }
  return 0;
}

/* Extract one entry into out. Returns 0 on success, else an error code. */
static int io_zip_extract(const unsigned char *d, size_t n, const io_zent *e, io_buf *out) {
  size_t off = (size_t)e->lho, nl, xl, start;
  if (e->flags & 1) return -50; /* encrypted */
  if (off + 30 > n || io_u32(d + off) != 0x04034b50u) return -51;
  nl = io_u16(d + off + 26);
  xl = io_u16(d + off + 28);
  start = off + 30 + nl + xl;
  if (start + e->csize > n) return -52;
  if (e->method == 0) {
    io_buf_put(out, d + start, (size_t)e->csize);
  } else if (e->method == 8) {
    size_t used;
    int err;
    io_buf_reserve(out, (size_t)e->usize + 1);
    err = io_inflate(d + start, (size_t)e->csize, out, &used);
    if (err) return err;
  } else {
    return -53;
  }
  if (out->n != e->usize) return -54;
  if (io_crc32(0, out->p, out->n) != e->crc) return -55;
  return 0;
}

/* sanitise an entry name for extraction under dir; returns NULL if it must be skipped */
static char *io_safe_entry(const char *name) {
  char *s = oc_strdup(name), *r, *w;
  size_t n;
  for (r = s; *r; r++)
    if (*r == '\\') *r = '/';
  r = s;
  while (*r == '/') r++;
  if (r[0] && r[1] == ':') r += 2;
  while (*r == '/') r++;
  w = oc_strdup(r);
  free(s);
  n = strlen(w);
  /* reject parent traversal */
  {
    const char *p = w;
    while (*p) {
      const char *q = p;
      while (*q && *q != '/') q++;
      if (q - p == 2 && p[0] == '.' && p[1] == '.') {
        free(w);
        return NULL;
      }
      p = *q ? q + 1 : q;
    }
  }
  if (n == 0) {
    free(w);
    return NULL;
  }
  return w;
}

static void io_mkparent(const char *path) {
  char *s = oc_strdup(path), *p, *last = NULL;
  for (p = s; *p; p++)
    if (sy_issep(*p)) last = p;
  if (last && last != s) {
    *last = 0;
    io_mkdirs(s);
  }
  free(s);
}

static void io_push_name(io_slist *l, const char *s) { io_sl_push(l, s); }

static const char *io_zip_errmsg(int err) {
  switch (err) {
    case -50: return "unsupported: encrypted entry";
    case -53: return "unsupported compression method";
    case -55: return "bad CRC";
    default: return "invalid compressed data";
  }
}

/* Extract all entries of a zip file into dir; never overwrites existing files (unzip -n).
 * Appends the created names to *names. */
static void io_unzip_file(const char *zipfile, const char *dir, io_slist *names) {
  io_buf data = {0, 0, 0};
  io_zip z;
  int i;
  if (io_read_file(zipfile, &data) != 0)
    oc_error("unpack: unarchiving program exited with status: 9\nunzip:  cannot find or open %s", zipfile);
  if (io_zip_open(data.p, data.n, &z) != 0) {
    io_buf_free(&data);
    oc_error("unpack: unarchiving program exited with status: 9\n[%s]\n  End-of-central-directory signature not found.  Either this file is not\n  a zipfile, or it constitutes one disk of a multi-part archive.", zipfile);
  }
  for (i = 0; i < z.n; i++) {
    io_zent *e = &z.e[i];
    char *safe = io_safe_entry(e->name), *full;
    if (!safe) continue;
    full = io_join(dir, safe);
    if (e->isdir) {
      size_t l = strlen(full);
      while (l > 0 && sy_issep(full[l - 1])) full[--l] = 0;
      if (!io_isdir(full)) {
        io_mkdirs(full);
        io_push_name(names, e->name);
      }
    } else if (!io_exists(full)) {
      io_buf out = {0, 0, 0};
      int err = io_zip_extract(data.p, data.n, e, &out);
      if (err) {
        char msg[600];
        snprintf(msg, sizeof msg, "unpack: unarchiving program exited with status: 2\n%s: %s", e->name, io_zip_errmsg(err));
        io_buf_free(&out);
        free(full);
        free(safe);
        io_zip_free(&z);
        io_buf_free(&data);
        oc_error("%s", msg);
      }
      io_mkparent(full);
      if (io_write_file(full, out.p, out.n) != 0) {
        char msg[600];
        snprintf(msg, sizeof msg, "unpack: unarchiving program exited with status: 1\ncannot create %s", full);
        io_buf_free(&out);
        free(full);
        free(safe);
        io_zip_free(&z);
        io_buf_free(&data);
        oc_error("%s", msg);
      }
      io_set_mtime(full, io_undostime(e->dtime, e->ddate));
      io_buf_free(&out);
      io_push_name(names, e->name);
    }
    free(full);
    free(safe);
  }
  io_zip_free(&z);
  io_buf_free(&data);
}

/* ---- zip writing ---- */
typedef struct {
  char *name;
  uint32_t crc, csize, usize, off;
  int method;
  uint16_t dtime, ddate;
  int isdir;
  uint32_t attr;
} io_zwent;
typedef struct {
  io_buf out;
  io_zwent *e;
  int n, cap;
} io_zw;

static void io_zw_add(io_zw *w, const char *name, const unsigned char *data, size_t n, double mtime, int isdir, int level) {
  io_zwent *e;
  io_buf comp = {0, 0, 0};
  size_t nl = strlen(name);
  int utf8 = 0;
  size_t i;
  if (n > 0xfffffffeu) oc_error("zip: file too large for this zip writer (> 4 GiB)");
  if (w->n == w->cap) {
    w->cap = w->cap ? w->cap * 2 : 16;
    w->e = (io_zwent *)oc_realloc(w->e, sizeof(io_zwent) * (size_t)w->cap);
  }
  e = &w->e[w->n++];
  memset(e, 0, sizeof *e);
  e->name = oc_strdup(name);
  e->isdir = isdir;
  io_dostime(mtime, &e->dtime, &e->ddate);
  e->usize = (uint32_t)n;
  e->crc = io_crc32(0, data, n);
  e->off = (uint32_t)w->out.n;
  e->method = 0;
  e->attr = isdir ? 0x10u : 0u;
  if (!isdir && n > 0 && level > 0) {
    io_deflate(data, n, &comp, level);
    if (comp.n < n) e->method = 8;
  }
  for (i = 0; i < nl; i++)
    if ((unsigned char)name[i] >= 128) utf8 = 1;
  io_buf_le32(&w->out, 0x04034b50u);
  io_buf_le16(&w->out, e->method == 8 ? 20 : 10);
  io_buf_le16(&w->out, utf8 ? 0x800 : 0);
  io_buf_le16(&w->out, (unsigned)e->method);
  io_buf_le16(&w->out, e->dtime);
  io_buf_le16(&w->out, e->ddate);
  io_buf_le32(&w->out, e->crc);
  if (e->method == 8) {
    e->csize = (uint32_t)comp.n;
    io_buf_le32(&w->out, e->csize);
    io_buf_le32(&w->out, e->usize);
    io_buf_le16(&w->out, (unsigned)nl);
    io_buf_le16(&w->out, 0);
    io_buf_put(&w->out, name, nl);
    io_buf_put(&w->out, comp.p, comp.n);
  } else {
    e->csize = (uint32_t)n;
    io_buf_le32(&w->out, e->csize);
    io_buf_le32(&w->out, e->usize);
    io_buf_le16(&w->out, (unsigned)nl);
    io_buf_le16(&w->out, 0);
    io_buf_put(&w->out, name, nl);
    io_buf_put(&w->out, data, n);
  }
  io_buf_free(&comp);
}

static void io_zw_finish(io_zw *w) {
  uint32_t cdstart = (uint32_t)w->out.n;
  int i;
  for (i = 0; i < w->n; i++) {
    io_zwent *e = &w->e[i];
    size_t nl = strlen(e->name), k;
    int utf8 = 0;
    for (k = 0; k < nl; k++)
      if ((unsigned char)e->name[k] >= 128) utf8 = 1;
    io_buf_le32(&w->out, 0x02014b50u);
    io_buf_le16(&w->out, 0x031e); /* made by Unix, 3.0 */
    io_buf_le16(&w->out, e->method == 8 ? 20 : 10);
    io_buf_le16(&w->out, utf8 ? 0x800 : 0);
    io_buf_le16(&w->out, (unsigned)e->method);
    io_buf_le16(&w->out, e->dtime);
    io_buf_le16(&w->out, e->ddate);
    io_buf_le32(&w->out, e->crc);
    io_buf_le32(&w->out, e->csize);
    io_buf_le32(&w->out, e->usize);
    io_buf_le16(&w->out, (unsigned)nl);
    io_buf_le16(&w->out, 0);
    io_buf_le16(&w->out, 0);
    io_buf_le16(&w->out, 0);
    io_buf_le16(&w->out, 0);
    io_buf_le32(&w->out, ((e->isdir ? 040755u : 0100644u) << 16) | e->attr);
    io_buf_le32(&w->out, e->off);
    io_buf_put(&w->out, e->name, nl);
  }
  {
    uint32_t cdsize = (uint32_t)w->out.n - cdstart;
    io_buf_le32(&w->out, 0x06054b50u);
    io_buf_le16(&w->out, 0);
    io_buf_le16(&w->out, 0);
    io_buf_le16(&w->out, (unsigned)w->n);
    io_buf_le16(&w->out, (unsigned)w->n);
    io_buf_le32(&w->out, cdsize);
    io_buf_le32(&w->out, cdstart);
    io_buf_le16(&w->out, 0);
  }
}

static void io_zw_free(io_zw *w) {
  int i;
  for (i = 0; i < w->n; i++) free(w->e[i].name);
  free(w->e);
  io_buf_free(&w->out);
}

/* store name: strip drive and leading separators, use '/' */
static char *io_store_name(const char *rel) {
  char *s = oc_strdup(rel), *r = s, *p;
  for (p = s; *p; p++)
    if (*p == '\\') *p = '/';
  if (r[0] && r[1] == ':') r += 2;
  while (*r == '/') r++;
  while (r[0] == '.' && r[1] == '/') r += 2;
  p = oc_strdup(r);
  free(s);
  return p;
}

/* Archive entry description shared by zip and tar writers. */
typedef struct {
  char *store; /* name inside the archive (dirs end in '/') */
  char *path;  /* file system path */
  int isdir;
  double mtime;
  double size;
} io_aent;
typedef struct {
  io_aent *v;
  int n, cap;
} io_alist;

static void io_alist_free(io_alist *l) {
  int i;
  for (i = 0; i < l->n; i++) {
    free(l->v[i].store);
    free(l->v[i].path);
  }
  free(l->v);
  l->v = NULL;
  l->n = l->cap = 0;
}

static void io_alist_collect(io_alist *l, const char *rootdir, const char *rel) {
  char *full = io_isabs(rel) || !rootdir || !*rootdir || strcmp(rootdir, ".") == 0 ? oc_strdup(rel) : io_join(rootdir, rel);
  int isd = 0;
  double size = 0, mtime = 0;
  io_aent *e;
  if (!sy_stat(full, &isd, &size, &mtime)) {
    free(full);
    return;
  }
  if (l->n == l->cap) {
    l->cap = l->cap ? l->cap * 2 : 16;
    l->v = (io_aent *)oc_realloc(l->v, sizeof(io_aent) * (size_t)l->cap);
  }
  e = &l->v[l->n++];
  {
    char *st = io_store_name(rel);
    size_t n = strlen(st);
    if (isd) {
      while (n > 0 && st[n - 1] == '/') st[--n] = 0;
      st = (char *)oc_realloc(st, n + 2);
      st[n] = '/';
      st[n + 1] = 0;
    }
    e->store = st;
  }
  e->path = full;
  e->isdir = isd;
  e->mtime = mtime;
  e->size = size;
  if (isd) {
    io_slist names = {0, 0, 0};
    int i;
    char *dirpath = oc_strdup(full);
    io_listdir(dirpath, &names);
    for (i = 0; i < names.n; i++) {
      char *child = io_join(rel, names.v[i]);
      io_alist_collect(l, rootdir, child);
      free(child);
    }
    io_sl_free(&names);
    free(dirpath);
  }
}

/* Expand a list of names/globs (relative to rootdir) into archive entries. */
static void io_alist_build(io_alist *l, const io_slist *pats, const char *rootdir) {
  int i, k;
  char *olddir = NULL;
  io_slist found = {0, 0, 0};
  (void)olddir;
  for (i = 0; i < pats->n; i++) {
    const char *p = pats->v[i];
    if (!*p) continue;
    if (io_has_wild(p)) {
      char *full = (!rootdir || !*rootdir || strcmp(rootdir, ".") == 0 || io_isabs(p)) ? oc_strdup(p) : io_join(rootdir, p);
      io_slist g = {0, 0, 0};
      size_t skip = (full != p && strlen(full) > strlen(p)) ? strlen(full) - strlen(p) : 0;
      io_glob(full, &g);
      for (k = 0; k < g.n; k++) io_sl_push(&found, g.v[k] + skip);
      io_sl_free(&g);
      free(full);
    } else {
      io_sl_push(&found, p);
    }
  }
  for (i = 0; i < found.n; i++) io_alist_collect(l, rootdir, found.v[i]);
  io_sl_free(&found);
}

static OV *io_names_cell(const io_slist *l, int column) {
  OV *c = column ? oc_cell_new(l->n, 1) : oc_cell_new(1, l->n);
  int i;
  for (i = 0; i < l->n; i++) {
    OV *s = oc_str(l->v[i]);
    if (l->v[i][0] == 0) {
      oc_unref(s);
      s = oc_alloc(OC_CHAR, 0, 0);
    }
    oc_unref(c->cell[i]);
    c->cell[i] = s;
  }
  return c;
}

/* ---- builtin argument helpers ---- */
static void io_cellstr_args(const char *fn, const char *what, OV *v, io_slist *out) {
  oc_idx i;
  if (v->cls == OC_CHAR) {
    if (v->r <= 1) {
      char *s = oc_to_cstr(v);
      io_sl_push(out, s);
      free(s);
    } else {
      for (i = 0; i < v->r; i++) {
        char *s = oc_row_cstr(v, i);
        io_sl_push(out, s);
        free(s);
      }
    }
  } else if (v->cls == OC_CELL) {
    for (i = 0; i < oc_numel(v); i++) {
      if (v->cell[i]->cls != OC_CHAR && !oc_isempty(v->cell[i])) oc_error("%s: %s must be a character array or cellstr", fn, what);
      {
        char *s = oc_to_cstr(v->cell[i]);
        io_sl_push(out, s);
        free(s);
      }
    }
  } else {
    oc_error("%s: %s must be a character array or cellstr", fn, what);
  }
}

static char *io_strarg(const char *fn, const char *what, OV *v) {
  if (v->cls != OC_CHAR && !oc_isempty(v)) oc_error("%s: %s must be a string", fn, what);
  return oc_to_cstr(v);
}

/* ---- unzip ---- */
OCB(unzip) {
  io_slist files = {0, 0, 0}, names = {0, 0, 0}, found = {0, 0, 0};
  char *dir = NULL;
  int i, k;
  OC_BI_PROLOGUE;
  io_nargchk("unzip", nin, 1, 2);
  if (in[0]->cls != OC_CHAR && in[0]->cls != OC_CELL) oc_error("unpack: FILE must be a string or cell array of strings");
  io_cellstr_args("unpack", "FILE", in[0], &files);
  if (nin >= 2) {
    if (in[1]->cls != OC_CHAR && !oc_isempty(in[1])) oc_error("unpack: mkdir failed to create : Invalid argument");
    dir = oc_to_cstr(in[1]);
  }
  for (i = 0; i < files.n; i++) {
    if (files.n == 1 && strstr(files.v[i], "://") == NULL) {
      io_glob(files.v[i], &found);
      if (found.n == 0) oc_error("unpack: FILE \"%s\" not found", files.v[i]);
    } else {
      io_sl_push(&found, files.v[i]);
    }
  }
  for (k = 0; k < found.n; k++) {
    char *d;
    if (dir && *dir) d = oc_strdup(dir);
    else if (found.n > 1) {
      const char *b = io_basename(found.v[k]);
      size_t l = (size_t)(b - found.v[k]);
      d = (char *)oc_malloc(l + 2);
      memcpy(d, found.v[k], l);
      d[l] = 0;
      if (!*d) strcpy(d, ".");
    } else d = oc_strdup(".");
    if (!io_isdir(d) && io_mkdirs(d) != 0) {
      char msg[600];
      snprintf(msg, sizeof msg, "unpack: mkdir failed to create %s: %s", d, strerror(errno));
      free(d);
      oc_error("%s", msg);
    }
    io_unzip_file(found.v[k], d, &names);
    free(d);
  }
  if (nout > 0) {
    if (names.n == 0) {
      OV *c = oc_cell_new(1, 1);
      oc_unref(c->cell[0]);
      c->cell[0] = oc_alloc(OC_CHAR, 0, 0);
      out[0] = c;
    } else {
      out[0] = io_names_cell(&names, 0);
    }
  }
  free(dir);
  io_sl_free(&files);
  io_sl_free(&found);
  io_sl_free(&names);
}

/* ---- zip ---- */
OCB(zip) {
  io_slist pats = {0, 0, 0};
  io_alist al = {0, 0, 0};
  io_zw w;
  char *zipfile, *rootdir, *target;
  int i;
  OC_BI_PROLOGUE;
  io_nargchk("zip", nin, 2, 3);
  if (in[0]->cls != OC_CHAR) oc_error("zip: ZIPFILE must be a string");
  if (in[1]->cls != OC_CHAR && in[1]->cls != OC_CELL) oc_error("zip: FILES must be a character array or cellstr");
  io_cellstr_args("zip", "FILES", in[1], &pats);
  zipfile = oc_to_cstr(in[0]);
  rootdir = nin >= 3 ? io_strarg("zip", "ROOTDIR", in[2]) : oc_strdup(".");
  /* info-zip appends .zip when the name has no extension */
  {
    const char *b = io_basename(zipfile);
    if (!strchr(b, '.')) {
      target = (char *)oc_malloc(strlen(zipfile) + 5);
      sprintf(target, "%s.zip", zipfile);
    } else {
      target = oc_strdup(zipfile);
    }
  }
  io_alist_build(&al, &pats, rootdir);
  if (al.n == 0) {
    io_sl_free(&pats);
    free(zipfile);
    free(rootdir);
    free(target);
    oc_error("zip: zip failed with exit status = 12");
  }
  memset(&w, 0, sizeof w);
  for (i = 0; i < al.n; i++) {
    io_aent *e = &al.v[i];
    if (e->isdir) {
      io_zw_add(&w, e->store, (const unsigned char *)"", 0, e->mtime, 1, 0);
    } else {
      io_buf data = {0, 0, 0};
      if (io_read_file(e->path, &data) != 0) {
        io_zw_free(&w);
        io_alist_free(&al);
        io_sl_free(&pats);
        free(zipfile);
        free(rootdir);
        free(target);
        oc_error("zip: zip failed with exit status = 18");
      }
      io_zw_add(&w, e->store, data.p, data.n, e->mtime, 0, 6);
      io_buf_free(&data);
    }
  }
  io_zw_finish(&w);
  if (io_write_file(target, w.out.p, w.out.n) != 0) {
    io_zw_free(&w);
    io_alist_free(&al);
    io_sl_free(&pats);
    free(zipfile);
    free(rootdir);
    free(target);
    oc_error("zip: zip failed with exit status = 15");
  }
  if (nout > 0) {
    io_slist names = {0, 0, 0};
    for (i = 0; i < al.n; i++) io_sl_push(&names, al.v[i].store);
    out[0] = io_names_cell(&names, 0);
    io_sl_free(&names);
  }
  io_zw_free(&w);
  io_alist_free(&al);
  io_sl_free(&pats);
  free(zipfile);
  free(rootdir);
  free(target);
}

/* ---- gzip / gunzip ---- */
static void io_gz_one(const char *src, const char *destdir, io_slist *made) {
  io_buf data = {0, 0, 0}, comp = {0, 0, 0};
  char *name, *dst, *base;
  int isd = 0;
  double size = 0, mtime = 0;
  if (!sy_stat(src, &isd, &size, &mtime)) return;
  if (isd) {
    io_slist names = {0, 0, 0};
    int i;
    io_listdir(src, &names);
    for (i = 0; i < names.n; i++) {
      char *c = io_join(src, names.v[i]);
      char *d = destdir && *destdir ? io_join(destdir, names.v[i]) : NULL;
      if (io_isdir(c)) {
        /* subdirectories keep their layout beside the sources */
        io_gz_one(c, d ? d : NULL, made);
      } else {
        io_gz_one(c, destdir && *destdir ? destdir : NULL, made);
      }
      free(c);
      free(d);
    }
    io_sl_free(&names);
    return;
  }
  if (io_read_file(src, &data) != 0) return;
  base = oc_strdup(io_basename(src));
  io_gzip_compress(data.p, data.n, &comp, base, (uint32_t)mtime);
  name = (char *)oc_malloc(strlen(base) + 4);
  sprintf(name, "%s.gz", base);
  if (destdir && *destdir) {
    io_mkdirs(destdir);
    dst = io_join(destdir, name);
  } else {
    size_t l = (size_t)(io_basename(src) - src);
    dst = (char *)oc_malloc(l + strlen(name) + 1);
    memcpy(dst, src, l);
    strcpy(dst + l, name);
  }
  if (io_write_file(dst, comp.p, comp.n) == 0) {
    /* Octave reports the output name with the platform file separator */
#ifdef _WIN32
    char *q;
    for (q = dst; *q; q++)
      if (*q == '/') *q = '\\';
#endif
    io_sl_push(made, dst);
  }
  free(dst);
  free(name);
  free(base);
  io_buf_free(&data);
  io_buf_free(&comp);
}

OCB(gzip) {
  io_slist pats = {0, 0, 0}, found = {0, 0, 0}, made = {0, 0, 0};
  char *dir = NULL;
  int i;
  OC_BI_PROLOGUE;
  io_nargchk("gzip", nin, 1, 2);
  if (in[0]->cls != OC_CHAR && in[0]->cls != OC_CELL) oc_error("gzip: FILES must be a character array or cellstr");
  io_cellstr_args("gzip", "FILES", in[0], &pats);
  if (nin >= 2) dir = io_strarg("gzip", "OUTPUT directory", in[1]);
  for (i = 0; i < pats.n; i++) io_glob(pats.v[i], &found);
  for (i = 0; i < found.n; i++) io_gz_one(found.v[i], dir, &made);
  if (nout > 0) {
    /* Octave lists the archives in reverse order, as a column */
    int a = 0, b = made.n - 1;
    while (a < b) {
      char *t = made.v[a];
      made.v[a++] = made.v[b];
      made.v[b--] = t;
    }
    out[0] = io_names_cell(&made, 1);
  }
  free(dir);
  io_sl_free(&pats);
  io_sl_free(&found);
  io_sl_free(&made);
}

static void io_gunzip_one(const char *src, const char *outdir, io_slist *made) {
  io_buf data = {0, 0, 0}, raw = {0, 0, 0};
  char *base, *dst, *abs;
  size_t bl;
  int err;
  if (io_read_file(src, &data) != 0) oc_error("unpack: FILE \"%s\" not found", src);
  err = io_gzip_decompress(data.p, data.n, &raw);
  if (err) {
    io_buf_free(&data);
    io_buf_free(&raw);
    oc_error("unpack: unarchiving program exited with status: 1\n%s: not in gzip format", src);
  }
  base = oc_strdup(io_basename(src));
  bl = strlen(base);
  if (bl > 3 && strcmp(base + bl - 3, ".gz") == 0) base[bl - 3] = 0;
  else if (bl > 2 && (strcmp(base + bl - 2, ".z") == 0 || strcmp(base + bl - 2, ".Z") == 0)) base[bl - 2] = 0;
  else if (bl > 4 && strcmp(base + bl - 4, ".tgz") == 0) strcpy(base + bl - 4, ".tar");
  if (outdir && *outdir) {
    io_mkdirs(outdir);
    dst = io_join(outdir, base);
  } else {
    size_t l = (size_t)(io_basename(src) - src);
    dst = (char *)oc_malloc(l + strlen(base) + 1);
    memcpy(dst, src, l);
    strcpy(dst + l, base);
  }
  if (io_write_file(dst, raw.p, raw.n) != 0) {
    char msg[600];
    snprintf(msg, sizeof msg, "unpack: unarchiving program exited with status: 1\ncannot create %s", dst);
    free(dst);
    free(base);
    io_buf_free(&data);
    io_buf_free(&raw);
    oc_error("%s", msg);
  }
  abs = io_abspath(dst);
  io_sl_push(made, abs);
  free(abs);
  free(dst);
  free(base);
  io_buf_free(&data);
  io_buf_free(&raw);
}

OCB(gunzip) {
  io_slist pats = {0, 0, 0}, found = {0, 0, 0}, made = {0, 0, 0};
  char *dir = NULL;
  int i;
  OC_BI_PROLOGUE;
  io_nargchk("gunzip", nin, 1, 2);
  if (in[0]->cls != OC_CHAR && in[0]->cls != OC_CELL) oc_error("unpack: FILE must be a string or cell array of strings");
  io_cellstr_args("unpack", "FILE", in[0], &pats);
  if (nin >= 2) dir = io_strarg("gunzip", "OUTDIR", in[1]);
  for (i = 0; i < pats.n; i++) {
    int before = found.n;
    io_glob(pats.v[i], &found);
    if (found.n == before) oc_error("unpack: FILE \"%s\" not found", pats.v[i]);
  }
  for (i = 0; i < found.n; i++) io_gunzip_one(found.v[i], dir, &made);
  if (nout > 0) out[0] = io_names_cell(&made, 1);
  free(dir);
  io_sl_free(&pats);
  io_sl_free(&found);
  io_sl_free(&made);
}

/* ---- tar ---- */
static void io_tar_octal(unsigned char *dst, size_t width, uint64_t v) {
  size_t i;
  for (i = width - 1; i-- > 0;) {
    dst[i] = (unsigned char)('0' + (v & 7));
    v >>= 3;
  }
  dst[width - 1] = 0;
}

static void io_tar_header(io_buf *o, const char *name, int isdir, uint64_t size, double mtime, char type) {
  unsigned char h[512];
  size_t nl = strlen(name), i;
  unsigned sum = 0;
  memset(h, 0, sizeof h);
  if (nl > 100) {
    /* try ustar prefix split */
    size_t k;
    int done = 0;
    for (k = nl > 156 ? nl - 100 : 0; k < nl; k++) {
      if (name[k] == '/' && k <= 155 && nl - k - 1 <= 100 && nl - k - 1 > 0) {
        memcpy(h + 345, name, k);
        memcpy(h, name + k + 1, nl - k - 1);
        done = 1;
        break;
      }
    }
    if (!done) {
      /* GNU long name record */
      unsigned char lh[512];
      memset(lh, 0, sizeof lh);
      memcpy(lh, "././@LongLink", 13);
      io_tar_octal(lh + 100, 8, 0644);
      io_tar_octal(lh + 108, 8, 0);
      io_tar_octal(lh + 116, 8, 0);
      io_tar_octal(lh + 124, 12, nl + 1);
      io_tar_octal(lh + 136, 12, 0);
      lh[156] = 'L';
      memcpy(lh + 257, "ustar  ", 8);
      memset(lh + 148, ' ', 8);
      for (i = 0, sum = 0; i < 512; i++) sum += lh[i];
      io_tar_octal(lh + 148, 7, sum);
      lh[155] = ' ';
      io_buf_put(o, lh, 512);
      io_buf_put(o, name, nl);
      io_buf_byte(o, 0);
      {
        size_t pad = (512 - (nl + 1) % 512) % 512;
        for (i = 0; i < pad; i++) io_buf_byte(o, 0);
      }
      memcpy(h, name, 100);
    }
  } else {
    memcpy(h, name, nl);
  }
  io_tar_octal(h + 100, 8, isdir ? 0755 : 0644);
  io_tar_octal(h + 108, 8, 0);
  io_tar_octal(h + 116, 8, 0);
  io_tar_octal(h + 124, 12, isdir ? 0 : size);
  io_tar_octal(h + 136, 12, mtime > 0 ? (uint64_t)mtime : 0);
  h[156] = (unsigned char)type;
  memcpy(h + 257, "ustar", 6);
  h[263] = '0';
  h[264] = '0';
  memset(h + 148, ' ', 8);
  for (i = 0, sum = 0; i < 512; i++) sum += h[i];
  io_tar_octal(h + 148, 7, sum);
  h[155] = ' ';
  io_buf_put(o, h, 512);
}

OCB(tar) {
  io_slist pats = {0, 0, 0};
  io_alist al = {0, 0, 0};
  io_buf o = {0, 0, 0};
  char *tarfile, *rootdir;
  int i;
  OC_BI_PROLOGUE;
  io_nargchk("tar", nin, 2, 3);
  if (in[0]->cls != OC_CHAR) oc_error("tar: TARFILE must be a string");
  if (in[1]->cls != OC_CHAR && in[1]->cls != OC_CELL) oc_error("tar: FILES must be a character array or cellstr");
  io_cellstr_args("tar", "FILES", in[1], &pats);
  tarfile = oc_to_cstr(in[0]);
  rootdir = nin >= 3 ? io_strarg("tar", "ROOTDIR", in[2]) : oc_strdup(".");
  io_alist_build(&al, &pats, rootdir);
  if (al.n == 0) {
    io_sl_free(&pats);
    free(tarfile);
    free(rootdir);
    oc_error("tar: tar exited with status = 2");
  }
  for (i = 0; i < al.n; i++) {
    io_aent *e = &al.v[i];
    if (e->isdir) {
      io_tar_header(&o, e->store, 1, 0, e->mtime, '5');
    } else {
      io_buf data = {0, 0, 0};
      size_t pad;
      if (io_read_file(e->path, &data) != 0) {
        io_buf_free(&o);
        io_alist_free(&al);
        io_sl_free(&pats);
        free(tarfile);
        free(rootdir);
        oc_error("tar: tar exited with status = 2");
      }
      io_tar_header(&o, e->store, 0, data.n, e->mtime, '0');
      io_buf_put(&o, data.p, data.n);
      pad = (512 - data.n % 512) % 512;
      while (pad--) io_buf_byte(&o, 0);
      io_buf_free(&data);
    }
  }
  {
    int z;
    for (z = 0; z < 1024; z++) io_buf_byte(&o, 0);
  }
  if (io_write_file(tarfile, o.p, o.n) != 0) {
    io_buf_free(&o);
    io_alist_free(&al);
    io_sl_free(&pats);
    free(tarfile);
    free(rootdir);
    oc_error("tar: tar exited with status = 2");
  }
  if (nout > 0) {
    io_slist names = {0, 0, 0};
    for (i = 0; i < al.n; i++) io_sl_push(&names, al.v[i].store);
    out[0] = io_names_cell(&names, 1);
    io_sl_free(&names);
  }
  io_buf_free(&o);
  io_alist_free(&al);
  io_sl_free(&pats);
  free(tarfile);
  free(rootdir);
}

static uint64_t io_tar_num(const unsigned char *p, size_t w) {
  uint64_t v = 0;
  size_t i;
  if (p[0] & 0x80) { /* base-256 */
    v = p[0] & 0x7f;
    for (i = 1; i < w; i++) v = (v << 8) | p[i];
    return v;
  }
  for (i = 0; i < w && (p[i] == ' ' || p[i] == 0); i++) {}
  for (; i < w && p[i] >= '0' && p[i] <= '7'; i++) v = (v << 3) | (uint64_t)(p[i] - '0');
  return v;
}

static void io_untar_file(const char *tarfile, const char *dir, io_slist *names) {
  io_buf data = {0, 0, 0}, raw = {0, 0, 0};
  const unsigned char *d;
  size_t n, pos = 0;
  char *longname = NULL;
  if (io_read_file(tarfile, &data) != 0) oc_error("unpack: FILE \"%s\" not found", tarfile);
  if (data.n > 2 && data.p[0] == 0x1f && data.p[1] == 0x8b) {
    if (io_gzip_decompress(data.p, data.n, &raw) != 0) {
      io_buf_free(&data);
      oc_error("unpack: unarchiving program exited with status: 2\ngzip: stdin: not in gzip format");
    }
    io_buf_free(&data);
    data = raw;
    raw.p = NULL;
    raw.n = raw.cap = 0;
  }
  d = data.p;
  n = data.n;
  while (pos + 512 <= n) {
    const unsigned char *h = d + pos;
    char name[512], *full, *safe;
    uint64_t size;
    char type;
    size_t i, nlen;
    int allzero = 1;
    for (i = 0; i < 512; i++)
      if (h[i]) {
        allzero = 0;
        break;
      }
    if (allzero) break;
    size = io_tar_num(h + 124, 12);
    type = (char)h[156];
    memset(name, 0, sizeof name);
    if (longname) {
      snprintf(name, sizeof name, "%s", longname);
      free(longname);
      longname = NULL;
    } else {
      char pre[160];
      memset(pre, 0, sizeof pre);
      if (memcmp(h + 257, "ustar", 5) == 0 && h[345]) memcpy(pre, h + 345, 155);
      if (pre[0]) snprintf(name, sizeof name, "%s/%.100s", pre, (const char *)h);
      else snprintf(name, sizeof name, "%.100s", (const char *)h);
    }
    pos += 512;
    if (type == '5') size = 0; /* a folder has no data, whatever its header says */
    if (size > n - pos) {
      io_buf_free(&data);
      oc_error("unpack: unarchiving program exited with status: 2\ntar: Unexpected EOF in archive");
    }
    if (type == 'L') {
      longname = (char *)oc_malloc((size_t)size + 1);
      memcpy(longname, d + pos, (size_t)size);
      longname[size] = 0;
      pos += (size_t)((size + 511) / 512 * 512);
      continue;
    }
    if (type == 'x' || type == 'g') {
      /* pax extended header: look for path= */
      size_t p = 0;
      const unsigned char *x = d + pos;
      while (p < size) {
        size_t len = 0, q = p;
        while (q < size && x[q] >= '0' && x[q] <= '9') len = len * 10 + (size_t)(x[q++] - '0');
        if (len == 0 || len > size - p) break;
        q++; /* space */
        if (type == 'x' && q + 5 < p + len && memcmp(x + q, "path=", 5) == 0) {
          size_t ln = p + len - 1 - (q + 5);
          free(longname);
          longname = (char *)oc_malloc(ln + 1);
          memcpy(longname, x + q + 5, ln);
          longname[ln] = 0;
        }
        p += len;
      }
      pos += (size_t)((size + 511) / 512 * 512);
      continue;
    }
    nlen = strlen(name);
    safe = io_safe_entry(name);
    if (safe && (type == '0' || type == 0 || type == '7' || type == '5' || (nlen && name[nlen - 1] == '/'))) {
      int isdir = type == '5' || (nlen && name[nlen - 1] == '/');
      full = io_join(dir, safe);
      if (isdir) {
        size_t l = strlen(full);
        while (l > 1 && sy_issep(full[l - 1])) full[--l] = 0;
        io_mkdirs(full);
        {
          char *nm = (char *)oc_malloc(nlen + 2);
          strcpy(nm, name);
          if (!nlen || nm[nlen - 1] != '/') strcat(nm, "/");
          io_sl_push(names, nm);
          free(nm);
        }
      } else {
        io_mkparent(full);
        if (io_write_file(full, d + pos, (size_t)size) != 0) {
          char msg[600];
          snprintf(msg, sizeof msg, "unpack: unarchiving program exited with status: 2\ntar: %s: Cannot open", full);
          free(full);
          free(safe);
          io_buf_free(&data);
          oc_error("%s", msg);
        }
        io_set_mtime(full, (double)io_tar_num(h + 136, 12));
        io_sl_push(names, name);
      }
      free(full);
    }
    free(safe);
    pos += (size_t)((size + 511) / 512 * 512);
  }
  free(longname);
  io_buf_free(&data);
}

static void io_dir_arg(const char *dirarg, const char *file, char **d) {
  (void)file;
  *d = (dirarg && *dirarg) ? oc_strdup(dirarg) : oc_strdup(".");
  if (!io_isdir(*d) && io_mkdirs(*d) != 0) {
    char msg[600];
    snprintf(msg, sizeof msg, "unpack: mkdir failed to create %s: %s", *d, strerror(errno));
    free(*d);
    oc_error("%s", msg);
  }
}

static void io_untar_args(const char *fn, int nin, OV **in, int nout, OV **out, int is_unpack) {
  io_slist pats = {0, 0, 0}, found = {0, 0, 0}, names = {0, 0, 0};
  char *dir = NULL, *d;
  int i;
  (void)fn;
  if (in[0]->cls != OC_CHAR && in[0]->cls != OC_CELL) oc_error("unpack: FILE must be a string or cell array of strings");
  io_cellstr_args("unpack", "FILE", in[0], &pats);
  if (nin >= 2 && !oc_isempty(in[1])) dir = io_strarg("unpack", "DIR", in[1]);
  for (i = 0; i < pats.n; i++) {
    int before = found.n;
    io_glob(pats.v[i], &found);
    if (found.n == before) oc_error("unpack: FILE \"%s\" not found", pats.v[i]);
  }
  for (i = 0; i < found.n; i++) {
    io_dir_arg(dir, found.v[i], &d);
    if (is_unpack) {
      const char *b = io_basename(found.v[i]);
      size_t bl = strlen(b);
      io_buf head = {0, 0, 0};
      int zip = bl > 4 && strcmp(b + bl - 4, ".zip") == 0;
      (void)head;
      if (zip) io_unzip_file(found.v[i], d, &names);
      else if ((bl > 4 && strcmp(b + bl - 4, ".tar") == 0) || (bl > 4 && strcmp(b + bl - 4, ".tgz") == 0) ||
               (bl > 7 && strcmp(b + bl - 7, ".tar.gz") == 0))
        io_untar_file(found.v[i], d, &names);
      else if ((bl > 3 && strcmp(b + bl - 3, ".gz") == 0) || (bl > 2 && strcmp(b + bl - 2, ".z") == 0)) {
        io_slist one = {0, 0, 0};
        io_gunzip_one(found.v[i], d, &one);
        for (int k = 0; k < one.n; k++) io_sl_push(&names, one.v[k]);
        io_sl_free(&one);
      } else {
        char ext[64];
        const char *dot = strrchr(b, '.');
        snprintf(ext, sizeof ext, "%s", dot ? dot + 1 : b);
        oc_warning("unpack: unrecognized FILETYPE <%s>", ext);
      }
    } else {
      io_untar_file(found.v[i], d, &names);
    }
    free(d);
  }
  if (nout > 0) out[0] = io_names_cell(&names, 1);
  free(dir);
  io_sl_free(&pats);
  io_sl_free(&found);
  io_sl_free(&names);
}

OCB(untar) {
  OC_BI_PROLOGUE;
  io_nargchk("untar", nin, 1, 2);
  io_untar_args("untar", nin, in, nout, out, 0);
}

OCB(unpack) {
  OC_BI_PROLOGUE;
  io_nargchk("unpack", nin, 1, 3);
  io_untar_args("unpack", nin, in, nout, out, 1);
}
