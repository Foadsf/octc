/*
 * io_clip.c - clipboard('copy'|'paste'|'clear'): Win32 clipboard API through a dynamically
 * loaded user32, pbcopy/pbpaste on macOS, wl-clipboard / xclip / xsel on other Unix systems.
 * Part of octrt_io.c (included, not compiled on its own).
 */

#ifdef _WIN32
typedef BOOL(WINAPI *io_fn_OpenClipboard)(HWND);
typedef BOOL(WINAPI *io_fn_CloseClipboard)(void);
typedef BOOL(WINAPI *io_fn_EmptyClipboard)(void);
typedef HANDLE(WINAPI *io_fn_SetClipboardData)(UINT, HANDLE);
typedef HANDLE(WINAPI *io_fn_GetClipboardData)(UINT);
typedef BOOL(WINAPI *io_fn_IsClipboardFormatAvailable)(UINT);

typedef struct {
  HMODULE dll;
  io_fn_OpenClipboard open;
  io_fn_CloseClipboard close;
  io_fn_EmptyClipboard empty;
  io_fn_SetClipboardData set;
  io_fn_GetClipboardData get;
  io_fn_IsClipboardFormatAvailable avail;
} io_clipapi;

static int io_clip_api(io_clipapi *a) {
  memset(a, 0, sizeof *a);
  a->dll = LoadLibraryA("user32.dll");
  if (!a->dll) return 0;
  a->open = (io_fn_OpenClipboard)(void *)GetProcAddress(a->dll, "OpenClipboard");
  a->close = (io_fn_CloseClipboard)(void *)GetProcAddress(a->dll, "CloseClipboard");
  a->empty = (io_fn_EmptyClipboard)(void *)GetProcAddress(a->dll, "EmptyClipboard");
  a->set = (io_fn_SetClipboardData)(void *)GetProcAddress(a->dll, "SetClipboardData");
  a->get = (io_fn_GetClipboardData)(void *)GetProcAddress(a->dll, "GetClipboardData");
  a->avail = (io_fn_IsClipboardFormatAvailable)(void *)GetProcAddress(a->dll, "IsClipboardFormatAvailable");
  return a->open && a->close && a->empty && a->set && a->get && a->avail;
}

static int io_clip_open(io_clipapi *a) {
  int tries;
  for (tries = 0; tries < 10; tries++) {
    if (a->open(NULL)) return 1;
    Sleep(10);
  }
  return 0;
}

static int io_clip_copy(const char *text) {
  io_clipapi a;
  int ok = 0, n;
  size_t len = strlen(text), i, extra = 0;
  char *crlf;
  wchar_t *w;
  HGLOBAL h;
  if (!io_clip_api(&a)) return 0;
  /* \n -> \r\n, as Windows applications expect */
  for (i = 0; i < len; i++)
    if (text[i] == '\n' && (i == 0 || text[i - 1] != '\r')) extra++;
  crlf = (char *)oc_malloc(len + extra + 1);
  {
    size_t k = 0;
    for (i = 0; i < len; i++) {
      if (text[i] == '\n' && (i == 0 || text[i - 1] != '\r')) crlf[k++] = '\r';
      crlf[k++] = text[i];
    }
    crlf[k] = 0;
  }
  n = MultiByteToWideChar(CP_UTF8, 0, crlf, -1, NULL, 0);
  if (n <= 0) n = MultiByteToWideChar(CP_ACP, 0, crlf, -1, NULL, 0);
  w = (wchar_t *)oc_malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
  if (!MultiByteToWideChar(CP_UTF8, 0, crlf, -1, w, n)) MultiByteToWideChar(CP_ACP, 0, crlf, -1, w, n);
  h = GlobalAlloc(GMEM_MOVEABLE, sizeof(wchar_t) * (size_t)n);
  if (h) {
    void *p = GlobalLock(h);
    if (p) {
      memcpy(p, w, sizeof(wchar_t) * (size_t)n);
      GlobalUnlock(h);
      if (io_clip_open(&a)) {
        a.empty();
        if (a.set(13 /* CF_UNICODETEXT */, h)) ok = 1;
        a.close();
      }
    }
    if (!ok) GlobalFree(h);
  }
  free(crlf);
  free(w);
  FreeLibrary(a.dll);
  return ok;
}

static int io_clip_paste(char **out) {
  io_clipapi a;
  int ok = 0;
  if (!io_clip_api(&a)) return 0;
  if (io_clip_open(&a)) {
    if (a.avail(13)) {
      HANDLE h = a.get(13);
      if (h) {
        const wchar_t *w = (const wchar_t *)GlobalLock(h);
        if (w) {
          int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
          char *s = (char *)oc_malloc((size_t)(n > 0 ? n : 1));
          size_t i, k = 0;
          if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
          else s[0] = 0;
          /* \r\n -> \n */
          for (i = 0; s[i]; i++)
            if (!(s[i] == '\r' && s[i + 1] == '\n')) s[k++] = s[i];
          s[k] = 0;
          *out = s;
          ok = 1;
          GlobalUnlock(h);
        }
      }
    } else {
      *out = oc_strdup(""); /* nothing textual on the clipboard */
      ok = 1;
    }
    a.close();
  }
  FreeLibrary(a.dll);
  return ok;
}
static int io_clip_clear(void) {
  io_clipapi a;
  int ok = 0;
  if (!io_clip_api(&a)) return 0;
  if (io_clip_open(&a)) {
    ok = a.empty() != 0;
    a.close();
  }
  FreeLibrary(a.dll);
  return ok;
}
#else
static int io_have_cmd(const char *name) {
  const char *path = getenv("PATH");
  char buf[4096];
  const char *p = path;
  if (!path) return 0;
  while (*p) {
    const char *e = strchr(p, ':');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l && l + strlen(name) + 2 < sizeof buf) {
      memcpy(buf, p, l);
      buf[l] = '/';
      strcpy(buf + l + 1, name);
      if (access(buf, X_OK) == 0) return 1;
    }
    if (!e) break;
    p = e + 1;
  }
  return 0;
}

/* picks the first available tool: returns copy/paste command lines */
static int io_clip_tools(const char **copy_cmd, const char **paste_cmd) {
#ifdef __APPLE__
  if (io_have_cmd("pbcopy") && io_have_cmd("pbpaste")) {
    *copy_cmd = "pbcopy";
    *paste_cmd = "pbpaste";
    return 1;
  }
  return 0;
#else
  if (getenv("WAYLAND_DISPLAY") && io_have_cmd("wl-copy") && io_have_cmd("wl-paste")) {
    *copy_cmd = "wl-copy";
    *paste_cmd = "wl-paste -n";
    return 1;
  }
  if (io_have_cmd("xclip")) {
    *copy_cmd = "xclip -selection clipboard -in";
    *paste_cmd = "xclip -selection clipboard -out";
    return 1;
  }
  if (io_have_cmd("xsel")) {
    *copy_cmd = "xsel --clipboard --input";
    *paste_cmd = "xsel --clipboard --output";
    return 1;
  }
  if (io_have_cmd("wl-copy") && io_have_cmd("wl-paste")) {
    *copy_cmd = "wl-copy";
    *paste_cmd = "wl-paste -n";
    return 1;
  }
  return 0;
#endif
}

static int io_clip_copy(const char *text) {
  const char *cc, *pc;
  FILE *f;
  size_t len = strlen(text);
  if (!io_clip_tools(&cc, &pc)) return 0;
  f = popen(cc, "w");
  if (!f) return 0;
  if (len && fwrite(text, 1, len, f) != len) {
    pclose(f);
    return 0;
  }
  return pclose(f) == 0;
}
static int io_clip_paste(char **out) {
  const char *cc, *pc;
  FILE *f;
  io_buf b = {0, 0, 0};
  unsigned char tmp[4096];
  size_t got;
  if (!io_clip_tools(&cc, &pc)) return 0;
  f = popen(pc, "r");
  if (!f) return 0;
  while ((got = fread(tmp, 1, sizeof tmp, f)) > 0) io_buf_put(&b, tmp, got);
  pclose(f);
  io_buf_byte(&b, 0);
  *out = (char *)b.p;
  return 1;
}
static int io_clip_clear(void) { return io_clip_copy(""); }
#endif

OCB(clipboard) {
  char *action;
  OC_BI_PROLOGUE;
  io_nargchk("clipboard", nin, 1, 2);
  if (in[0]->cls != OC_CHAR) oc_error("clipboard: ACTION must be a string");
  action = oc_to_cstr(in[0]);
  if (!strcmp(action, "copy")) {
    char *text;
    int ok;
    if (nin != 2) {
      free(action);
      oc_error("clipboard: 'copy' requires the data to copy");
    }
    if (in[1]->cls == OC_CHAR) {
      text = oc_to_cstr(in[1]);
    } else {
      OV *s = oc_call_named("num2str", 1, (OV **)&in[1]);
      text = oc_to_cstr(s);
      oc_unref(s);
    }
    ok = io_clip_copy(text);
    free(text);
    free(action);
    if (!ok) oc_error("clipboard: the clipboard is not available on this system");
    return;
  }
  if (!strcmp(action, "paste")) {
    char *text = NULL;
    free(action);
    if (nin != 1) io_usage_error("clipboard");
    if (!io_clip_paste(&text)) oc_error("clipboard: the clipboard is not available on this system");
    out[0] = *text ? oc_str(text) : oc_alloc(OC_CHAR, 0, 0);
    free(text);
    return;
  }
  if (!strcmp(action, "clear")) {
    int ok = io_clip_clear();
    free(action);
    if (!ok) oc_error("clipboard: the clipboard is not available on this system");
    return;
  }
  free(action);
  oc_error("clipboard: ACTION must be 'copy', 'paste' or 'clear'");
}
