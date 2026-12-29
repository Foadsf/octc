/*
 * gb_win32.c - Windows backend of the octc GUI runtime (see octgui.h).
 * Plain Win32: one window class, a DIB blit of the core's framebuffer, input
 * translation, per-monitor DPI awareness, and the common file dialogs (loaded at
 * run time so only user32 and gdi32 are linked).
 */
#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>

#if defined(_MSC_VER) || defined(__clang__)
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif

struct gb_win {
  HWND hwnd;
  void *user;
  uint32_t *buf;
  int bw, bh;
  double scale;
  int resizable, minw, minh;
  int cursor;
  int tracking;
  int dead;
};

static int gbw_state = -1; /* -1 uninit, 0 headless, 1 ok */
static int gbw_nevents;
static double gbw_sys_scale = 1.0;
static double gbw_mm_w = 0, gbw_mm_h = 0; /* physical screen size, from GetDeviceCaps */
static const wchar_t gbw_class[] = L"OctcGuiWindow";
static UINT(WINAPI *gbw_GetDpiForWindow)(HWND);
static BOOL(WINAPI *gbw_AdjustWindowRectExForDpi)(LPRECT, DWORD, BOOL, DWORD, UINT);

static void gbw_emit(gb_win *w, gb_event *e) {
  if (!w || w->dead) return;
  gbw_nevents++;
  gui_on_event(w->user, e);
}

static int gbw_mods(void) {
  int m = 0;
  if (GetKeyState(VK_SHIFT) < 0) m |= GB_MOD_SHIFT;
  if (GetKeyState(VK_CONTROL) < 0) m |= GB_MOD_CTRL;
  if (GetKeyState(VK_MENU) < 0) m |= GB_MOD_ALT;
  if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) m |= GB_MOD_META;
  return m;
}

static double gbw_window_scale(HWND h) {
  if (gbw_GetDpiForWindow && h) {
    UINT d = gbw_GetDpiForWindow(h);
    if (d) return d / 96.0;
  }
  return gbw_sys_scale;
}

static void gbw_utf8_to_w(const char *s, wchar_t *out, int n) {
  if (!MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, out, n)) out[0] = 0;
}

static void gbw_w_to_utf8(const wchar_t *s, char *out, int n) {
  if (!WideCharToMultiByte(CP_UTF8, 0, s, -1, out, n, NULL, NULL)) out[0] = 0;
}

static void gbw_keyname(WPARAM vk, LPARAM lp, char *out, size_t n) {
  const char *s = NULL;
  out[0] = 0;
  switch (vk) {
  case VK_RETURN: s = "return"; break;
  case VK_ESCAPE: s = "escape"; break;
  case VK_BACK: s = "backspace"; break;
  case VK_DELETE: s = "delete"; break;
  case VK_TAB: s = "tab"; break;
  case VK_SPACE: s = "space"; break;
  case VK_LEFT: s = "leftarrow"; break;
  case VK_RIGHT: s = "rightarrow"; break;
  case VK_UP: s = "uparrow"; break;
  case VK_DOWN: s = "downarrow"; break;
  case VK_HOME: s = "home"; break;
  case VK_END: s = "end"; break;
  case VK_PRIOR: s = "pageup"; break;
  case VK_NEXT: s = "pagedown"; break;
  case VK_INSERT: s = "insert"; break;
  case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: s = "shift"; break;
  case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: s = "control"; break;
  case VK_MENU: case VK_LMENU: case VK_RMENU: s = "alt"; break;
  case VK_LWIN: case VK_RWIN: s = "meta"; break;
  default: break;
  }
  if (s) {
    snprintf(out, n, "%s", s);
    return;
  }
  if (vk >= VK_F1 && vk <= VK_F12) {
    snprintf(out, n, "f%d", (int)(vk - VK_F1 + 1));
    return;
  }
  if (vk >= 'A' && vk <= 'Z') {
    snprintf(out, n, "%c", (int)(vk - 'A' + 'a'));
    return;
  }
  if (vk >= '0' && vk <= '9') {
    snprintf(out, n, "%c", (int)vk);
    return;
  }
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
    snprintf(out, n, "%c", (int)(vk - VK_NUMPAD0 + '0'));
    return;
  }
  {
    UINT ch = MapVirtualKeyW((UINT)vk, 2 /* MAPVK_VK_TO_CHAR */) & 0x7FFF;
    if (ch >= 32 && ch < 127) {
      snprintf(out, n, "%c", (int)tolower((int)ch));
      return;
    }
  }
  (void)lp;
}

static void gbw_to_octave(gb_win *w, int *x, int *y) {
  /* client top-left (screen, physical) -> Octave left/bottom in logical px */
  POINT p = {0, 0};
  RECT rc;
  int sh = GetSystemMetrics(SM_CYSCREEN);
  double s = w->scale;
  ClientToScreen(w->hwnd, &p);
  GetClientRect(w->hwnd, &rc);
  *x = (int)lround(p.x / s);
  *y = (int)lround((sh - p.y - (rc.bottom - rc.top)) / s);
}

static void gbw_mouse(gb_win *w, int type, LPARAM lp, int button, int clicks) {
  gb_event e;
  memset(&e, 0, sizeof e);
  e.type = type;
  e.x = (int)floor((short)LOWORD(lp) / w->scale);
  e.y = (int)floor((short)HIWORD(lp) / w->scale);
  e.button = button;
  e.clicks = clicks;
  e.mods = gbw_mods();
  gbw_emit(w, &e);
}

static LRESULT CALLBACK gbw_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  gb_win *w = (gb_win *)GetWindowLongPtrW(h, GWLP_USERDATA);
  gb_event e;
  if (!w) return DefWindowProcW(h, msg, wp, lp);
  memset(&e, 0, sizeof e);
  switch (msg) {
  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    if (w->buf) {
      BITMAPINFO bi;
      RECT rc;
      memset(&bi, 0, sizeof bi);
      bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bi.bmiHeader.biWidth = w->bw;
      bi.bmiHeader.biHeight = -w->bh;
      bi.bmiHeader.biPlanes = 1;
      bi.bmiHeader.biBitCount = 32;
      bi.bmiHeader.biCompression = BI_RGB;
      SetDIBitsToDevice(dc, 0, 0, (DWORD)w->bw, (DWORD)w->bh, 0, 0, 0, (UINT)w->bh, w->buf, &bi, DIB_RGB_COLORS);
      GetClientRect(h, &rc);
      if (rc.right > w->bw || rc.bottom > w->bh) {
        /* pad with the last colour while a resize is in flight */
        HBRUSH br = CreateSolidBrush(RGB((w->buf[0] >> 16) & 255, (w->buf[0] >> 8) & 255, w->buf[0] & 255));
        RECT r1 = rc, r2 = rc;
        r1.left = w->bw;
        r2.top = w->bh;
        r2.right = w->bw;
        if (r1.left < r1.right) FillRect(dc, &r1, br);
        if (r2.top < r2.bottom) FillRect(dc, &r2, br);
        DeleteObject(br);
      }
    }
    EndPaint(h, &ps);
    return 0;
  }
  case WM_ERASEBKGND:
    return 1;
  case WM_SIZE:
    if (wp != SIZE_MINIMIZED) {
      e.type = GB_EV_RESIZE;
      e.w = (int)lround(LOWORD(lp) / w->scale);
      e.h = (int)lround(HIWORD(lp) / w->scale);
      gbw_emit(w, &e);
    }
    return 0;
  case WM_MOVE:
    e.type = GB_EV_MOVE;
    gbw_to_octave(w, &e.x, &e.y);
    gbw_emit(w, &e);
    return 0;
  case WM_GETMINMAXINFO: {
    MINMAXINFO *mm = (MINMAXINFO *)lp;
    RECT r;
    DWORD st = (DWORD)GetWindowLongW(h, GWL_STYLE);
    r.left = 0;
    r.top = 0;
    r.right = (LONG)lround(w->minw * w->scale);
    r.bottom = (LONG)lround(w->minh * w->scale);
    AdjustWindowRectEx(&r, st, FALSE, 0);
    mm->ptMinTrackSize.x = r.right - r.left;
    mm->ptMinTrackSize.y = r.bottom - r.top;
    return 0;
  }
  case WM_DPICHANGED: {
    RECT *r = (RECT *)lp;
    w->scale = HIWORD(wp) / 96.0;
    SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
    e.type = GB_EV_EXPOSE;
    gbw_emit(w, &e);
    return 0;
  }
  case WM_CLOSE:
    e.type = GB_EV_CLOSE;
    gbw_emit(w, &e);
    return 0;
  case WM_SETFOCUS:
    e.type = GB_EV_FOCUS_IN;
    gbw_emit(w, &e);
    return 0;
  case WM_KILLFOCUS:
    e.type = GB_EV_FOCUS_OUT;
    gbw_emit(w, &e);
    return 0;
  case WM_SETCURSOR:
    if (LOWORD(lp) == HTCLIENT) {
      LPCWSTR id = w->cursor == GB_CURSOR_IBEAM ? (LPCWSTR)IDC_IBEAM
                   : w->cursor == GB_CURSOR_HAND ? (LPCWSTR)IDC_HAND
                   : w->cursor == GB_CURSOR_WAIT ? (LPCWSTR)IDC_WAIT
                                                 : (LPCWSTR)IDC_ARROW;
      SetCursor(LoadCursorW(NULL, id));
      return TRUE;
    }
    break;
  case WM_LBUTTONDOWN:
  case WM_RBUTTONDOWN:
  case WM_MBUTTONDOWN:
  case WM_LBUTTONDBLCLK:
  case WM_RBUTTONDBLCLK:
  case WM_MBUTTONDBLCLK: {
    int b = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) ? 1 : (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK) ? 2 : 3;
    int dbl = msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK || msg == WM_MBUTTONDBLCLK;
    SetCapture(h);
    SetFocus(h);
    gbw_mouse(w, GB_EV_MOUSE_DOWN, lp, b, dbl ? 2 : 1);
    return 0;
  }
  case WM_LBUTTONUP:
  case WM_RBUTTONUP:
  case WM_MBUTTONUP: {
    int b = msg == WM_LBUTTONUP ? 1 : msg == WM_MBUTTONUP ? 2 : 3;
    if (!(GetKeyState(VK_LBUTTON) < 0 || GetKeyState(VK_RBUTTON) < 0 || GetKeyState(VK_MBUTTON) < 0)) ReleaseCapture();
    gbw_mouse(w, GB_EV_MOUSE_UP, lp, b, 1);
    return 0;
  }
  case WM_MOUSEMOVE:
    if (!w->tracking) {
      TRACKMOUSEEVENT t;
      t.cbSize = sizeof t;
      t.dwFlags = TME_LEAVE;
      t.hwndTrack = h;
      t.dwHoverTime = 0;
      TrackMouseEvent(&t);
      w->tracking = 1;
    }
    {
      /* coalesce queued motion */
      MSG m;
      while (PeekMessageW(&m, h, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE)) lp = m.lParam;
    }
    gbw_mouse(w, GB_EV_MOUSE_MOVE, lp, 0, 0);
    return 0;
  case WM_MOUSELEAVE:
    w->tracking = 0;
    e.type = GB_EV_LEAVE;
    gbw_emit(w, &e);
    return 0;
  case WM_MOUSEWHEEL: {
    POINT p;
    p.x = (short)LOWORD(lp);
    p.y = (short)HIWORD(lp);
    ScreenToClient(h, &p);
    e.type = GB_EV_WHEEL;
    e.x = (int)floor(p.x / w->scale);
    e.y = (int)floor(p.y / w->scale);
    e.wheel = (short)HIWORD(wp) / 120.0;
    e.mods = gbw_mods();
    gbw_emit(w, &e);
    return 0;
  }
  case WM_KEYDOWN:
  case WM_SYSKEYDOWN: {
    MSG m;
    int mods = gbw_mods();
    if (msg == WM_SYSKEYDOWN && wp == VK_F4) break; /* Alt+F4 -> WM_CLOSE */
    e.type = GB_EV_KEY_DOWN;
    e.mods = mods;
    gbw_keyname(wp, lp, e.key, sizeof e.key);
    if (PeekMessageW(&m, h, WM_CHAR, WM_CHAR, PM_REMOVE) || PeekMessageW(&m, h, WM_SYSCHAR, WM_SYSCHAR, PM_REMOVE)) {
      wchar_t wc[3];
      wc[0] = (wchar_t)m.wParam;
      wc[1] = 0;
      if (wc[0] >= 0xD800 && wc[0] < 0xDC00) {
        MSG m2;
        if (PeekMessageW(&m2, h, WM_CHAR, WM_CHAR, PM_REMOVE)) {
          wc[1] = (wchar_t)m2.wParam;
          wc[2] = 0;
        }
      }
      if (!(mods & (GB_MOD_CTRL | GB_MOD_META)) || (mods & GB_MOD_ALT)) /* AltGr = Ctrl+Alt produces text */
        if (wc[0] >= 32 || wc[0] == '\r' || wc[0] == '\b' || wc[0] == '\t' || wc[0] == 27)
          gbw_w_to_utf8(wc, e.text, sizeof e.text);
    }
    gbw_emit(w, &e);
    return 0;
  }
  case WM_KEYUP:
  case WM_SYSKEYUP:
    e.type = GB_EV_KEY_UP;
    e.mods = gbw_mods();
    gbw_keyname(wp, lp, e.key, sizeof e.key);
    gbw_emit(w, &e);
    return 0;
  case WM_CHAR:
  case WM_SYSCHAR:
    return 0; /* consumed together with WM_KEYDOWN */
  default:
    break;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

static int gb_init(void) {
  const char *e = getenv("OCTC_GUI");
  HMODULE u32;
  WNDCLASSEXW wc;
  if (gbw_state >= 0) return gbw_state;
  if (e && !strcmp(e, "headless")) return gbw_state = 0;
  u32 = GetModuleHandleW(L"user32.dll");
  if (u32) {
    typedef BOOL(WINAPI * ctxfn)(HANDLE);
    typedef BOOL(WINAPI * awarefn)(void);
    ctxfn setctx = (ctxfn)(void (*)(void))GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    gbw_GetDpiForWindow = (UINT(WINAPI *)(HWND))(void (*)(void))GetProcAddress(u32, "GetDpiForWindow");
    gbw_AdjustWindowRectExForDpi = (BOOL(WINAPI *)(LPRECT, DWORD, BOOL, DWORD, UINT))(void (*)(void))GetProcAddress(
        u32, "AdjustWindowRectExForDpi");
    if (!setctx || !setctx((HANDLE)-4 /* PER_MONITOR_AWARE_V2 */)) {
      awarefn aw = (awarefn)(void (*)(void))GetProcAddress(u32, "SetProcessDPIAware");
      if (aw) aw();
    }
  }
  {
    HDC dc = GetDC(NULL);
    if (dc) {
      gbw_sys_scale = GetDeviceCaps(dc, LOGPIXELSX) / 96.0;
      gbw_mm_w = GetDeviceCaps(dc, HORZSIZE);
      gbw_mm_h = GetDeviceCaps(dc, VERTSIZE);
      ReleaseDC(NULL, dc);
    }
    if (gbw_sys_scale < 1) gbw_sys_scale = 1;
  }
  memset(&wc, 0, sizeof wc);
  wc.cbSize = sizeof wc;
  wc.style = CS_DBLCLKS | CS_OWNDC;
  wc.lpfnWndProc = gbw_proc;
  wc.hInstance = GetModuleHandleW(NULL);
  wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
  /* the program's own icon (octc --icon), else the standard one */
  wc.hIcon = LoadIconW(wc.hInstance, (LPCWSTR)(ULONG_PTR)1);
  if (wc.hIcon)
    wc.hIconSm = (HICON)LoadImageW(wc.hInstance, (LPCWSTR)(ULONG_PTR)1, IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_SHARED);
  else wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
  wc.lpszClassName = gbw_class;
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return gbw_state = 0;
  if (!GetDesktopWindow()) return gbw_state = 0;
  return gbw_state = 1;
}

static void gb_screen_size(int *w, int *h) {
  if (gbw_state != 1) {
    *w = 1920;
    *h = 1080;
    return;
  }
  *w = (int)lround(GetSystemMetrics(SM_CXSCREEN) / gbw_sys_scale);
  *h = (int)lround(GetSystemMetrics(SM_CYSCREEN) / gbw_sys_scale);
}

static double gb_screen_scale(void) { return gbw_state == 1 ? gbw_sys_scale : 1.0; }

static void gb_screen_mm(double *w, double *h) {
  *w = gbw_state == 1 ? gbw_mm_w : 0;
  *h = gbw_state == 1 ? gbw_mm_h : 0;
}

static DWORD gbw_style(int resizable) {
  return resizable ? WS_OVERLAPPEDWINDOW : (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
}

static void gbw_outer_rect(gb_win *w, int x, int y, int cw, int ch, RECT *r) {
  int sh = GetSystemMetrics(SM_CYSCREEN);
  double s = w->scale;
  DWORD st = gbw_style(w->resizable);
  r->left = (LONG)lround(x * s);
  r->right = r->left + (LONG)lround(cw * s);
  r->bottom = (LONG)lround(sh - y * s);
  r->top = r->bottom - (LONG)lround(ch * s);
  if (gbw_AdjustWindowRectExForDpi) gbw_AdjustWindowRectExForDpi(r, st, FALSE, 0, (UINT)lround(s * 96));
  else AdjustWindowRectEx(r, st, FALSE, 0);
}

static gb_win *gb_create(void *user, const char *title_utf8, int x, int y, int cw, int ch, int resizable, int min_w,
                         int min_h) {
  gb_win *w;
  wchar_t title[512];
  RECT r;
  if (gb_init() != 1) return NULL;
  w = (gb_win *)calloc(1, sizeof(gb_win));
  if (!w) return NULL;
  w->user = user;
  w->scale = gbw_sys_scale;
  w->resizable = resizable;
  w->minw = min_w;
  w->minh = min_h;
  gbw_utf8_to_w(title_utf8, title, 512);
  gbw_outer_rect(w, x, y, cw, ch, &r);
  w->hwnd = CreateWindowExW(0, gbw_class, title, gbw_style(resizable), r.left, r.top, r.right - r.left,
                            r.bottom - r.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
  if (!w->hwnd) {
    free(w);
    return NULL;
  }
  SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, (LONG_PTR)w);
  {
    double s2 = gbw_window_scale(w->hwnd);
    if (fabs(s2 - w->scale) > 0.01) { /* the window landed on a monitor with another DPI */
      w->scale = s2;
      gbw_outer_rect(w, x, y, cw, ch, &r);
      SetWindowPos(w->hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
  return w;
}

static void gb_destroy(gb_win *w) {
  if (!w) return;
  w->dead = 1;
  SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, 0);
  DestroyWindow(w->hwnd);
  free(w->buf);
  free(w);
}

static void gb_show(gb_win *w, int visible) {
  if (!w) return;
  ShowWindow(w->hwnd, visible ? SW_SHOW : SW_HIDE);
  if (visible) {
    SetForegroundWindow(w->hwnd);
    UpdateWindow(w->hwnd);
  }
}

static void gb_set_title(gb_win *w, const char *title_utf8) {
  wchar_t t[512];
  if (!w) return;
  gbw_utf8_to_w(title_utf8, t, 512);
  SetWindowTextW(w->hwnd, t);
}

static void gb_set_geometry(gb_win *w, int x, int y, int cw, int ch) {
  RECT r, cur, cl;
  if (!w) return;
  /* skip no-op changes (avoids feedback loops with WM_MOVE/WM_SIZE) */
  GetClientRect(w->hwnd, &cl);
  {
    int ox, oy;
    gbw_to_octave(w, &ox, &oy);
    if (ox == x && oy == y && (int)lround(cl.right / w->scale) == cw && (int)lround(cl.bottom / w->scale) == ch) return;
  }
  gbw_outer_rect(w, x, y, cw, ch, &r);
  GetWindowRect(w->hwnd, &cur);
  SetWindowPos(w->hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void gb_set_resizable(gb_win *w, int resizable, int min_w, int min_h) {
  if (!w) return;
  w->minw = min_w;
  w->minh = min_h;
  if (w->resizable != resizable) {
    RECT cl;
    POINT p = {0, 0};
    w->resizable = resizable;
    GetClientRect(w->hwnd, &cl);
    ClientToScreen(w->hwnd, &p);
    SetWindowLongW(w->hwnd, GWL_STYLE, (LONG)(gbw_style(resizable) | (IsWindowVisible(w->hwnd) ? WS_VISIBLE : 0)));
    {
      RECT r;
      r.left = p.x;
      r.top = p.y;
      r.right = p.x + cl.right;
      r.bottom = p.y + cl.bottom;
      AdjustWindowRectEx(&r, gbw_style(resizable), FALSE, 0);
      SetWindowPos(w->hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
  }
}

static double gb_scale(gb_win *w) { return w ? w->scale : 1.0; }

static void gb_present(gb_win *w, const uint32_t *argb, int pw, int ph) {
  size_t n;
  if (!w || pw <= 0 || ph <= 0) return;
  n = (size_t)pw * (size_t)ph;
  if (pw != w->bw || ph != w->bh || !w->buf) {
    free(w->buf);
    w->buf = (uint32_t *)malloc(n * sizeof(uint32_t));
    if (!w->buf) return;
    w->bw = pw;
    w->bh = ph;
  }
  memcpy(w->buf, argb, n * sizeof(uint32_t));
  InvalidateRect(w->hwnd, NULL, FALSE);
  UpdateWindow(w->hwnd);
}

static void gb_set_cursor(gb_win *w, int cursor) {
  if (!w || w->cursor == cursor) return;
  w->cursor = cursor;
  {
    POINT p;
    RECT r;
    GetCursorPos(&p);
    ScreenToClient(w->hwnd, &p);
    GetClientRect(w->hwnd, &r);
    if (PtInRect(&r, p)) SendMessageW(w->hwnd, WM_SETCURSOR, (WPARAM)w->hwnd, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
  }
}

static void gb_raise(gb_win *w) {
  if (!w) return;
  SetForegroundWindow(w->hwnd);
  BringWindowToTop(w->hwnd);
}

static int gb_poll(double timeout_s) {
  MSG m;
  int before = gbw_nevents;
  DWORD ms;
  if (gbw_state != 1) {
    if (timeout_s > 0) Sleep((DWORD)(fmin(timeout_s, 0.05) * 1000));
    return 0;
  }
  ms = timeout_s < 0 ? INFINITE : (DWORD)(timeout_s * 1000 + 0.5);
  if (!PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE)) MsgWaitForMultipleObjectsEx(0, NULL, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
  while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
    if (m.message == WM_QUIT) break;
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  return gbw_nevents - before;
}

/* oc_hook_serve: the program is busy (it waits for a command it started). Without this its windows stay
   blank when uncovered, and a program that sends them a message, a screen capture for one, waits too. */
static void gb_serve(int ms) {
  MSG m;
  if (gbw_state != 1) {
    Sleep((DWORD)ms);
    return;
  }
  MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)ms, QS_SENDMESSAGE | QS_PAINT, 0);
  while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE | PM_QS_SENDMESSAGE | PM_QS_PAINT)) DispatchMessageW(&m);
}

static int gb_file_dialog(int save, const char *title, const char *filters, const char *initial, int multi, char *out,
                          int outlen, int *index) {
  typedef BOOL(WINAPI * ofnfn)(OPENFILENAMEW *);
  static HMODULE dll;
  ofnfn fn;
  OPENFILENAMEW ofn;
  static wchar_t file[32768], filter[8192]; /* many names fit with multi */
  wchar_t wtitle[256], dir[1024];
  int k = 0;
  if (gbw_state != 1) return -1;
  if (!dll) dll = LoadLibraryW(L"comdlg32.dll");
  if (!dll) return -1;
  fn = (ofnfn)(void (*)(void))GetProcAddress(dll, save ? "GetSaveFileNameW" : "GetOpenFileNameW");
  if (!fn) return -1;
  memset(&ofn, 0, sizeof ofn);
  file[0] = 0;
  dir[0] = 0;
  if (initial && initial[0]) {
    wchar_t tmp[1024], *slash;
    gbw_utf8_to_w(initial, tmp, 1024);
    slash = wcsrchr(tmp, L'\\');
    if (!slash) slash = wcsrchr(tmp, L'/');
    if (slash) {
      *slash = 0;
      wcsncpy(dir, tmp, 1023);
      dir[1023] = 0;
      wcscpy(file, slash + 1);
    } else
      wcscpy(file, tmp);
  }
  gbw_utf8_to_w(title ? title : "", wtitle, 256);
  /* "*.csv<TAB>Tables" -> "Tables\0*.csv\0All files (*.*)\0*.*\0\0" */
  ofn.lpstrDefExt = NULL;
  while (filters && *filters) {
    size_t n = strcspn(filters, "\n"), t = strcspn(filters, "\t\n");
    char row[1024];
    wchar_t wr[1024];
    snprintf(row, sizeof row, "%.*s", (int)n, filters);
    if (t < sizeof row) row[t] = 0;
    if (k + 2100 < (int)(sizeof filter / sizeof *filter)) {
      gbw_utf8_to_w(t + 1 < n && t + 1 < sizeof row ? row + t + 1 : row, wr, 1024);
      wcscpy(filter + k, wr);
      k += (int)wcslen(wr) + 1;
      gbw_utf8_to_w(row, wr, 1024);
      wcscpy(filter + k, wr);
      k += (int)wcslen(wr) + 1;
      if (save && !ofn.lpstrDefExt && row[0] == '*' && row[1] == '.') {
        static wchar_t ext[32];
        row[strcspn(row, ";")] = 0;
        if (!strchr(row + 2, '*')) {
          gbw_utf8_to_w(row + 2, ext, 32);
          ofn.lpstrDefExt = ext;
        }
      }
    }
    filters += n + (filters[n] == '\n');
  }
  {
    static const wchar_t all[] = L"All files (*.*)";
    static const wchar_t allp[] = L"*.*";
    memcpy(filter + k, all, sizeof all);
    k += (int)(sizeof all / sizeof(wchar_t));
    memcpy(filter + k, allp, sizeof allp);
    k += (int)(sizeof allp / sizeof(wchar_t));
    filter[k] = 0;
  }
  ofn.lStructSize = sizeof ofn;
  ofn.hwndOwner = GetActiveWindow();
  ofn.lpstrFilter = filter;
  ofn.nFilterIndex = 1;
  ofn.lpstrFile = file;
  ofn.nMaxFile = (DWORD)(sizeof file / sizeof *file);
  ofn.lpstrInitialDir = dir[0] ? dir : NULL;
  ofn.lpstrTitle = wtitle[0] ? wtitle : NULL;
  ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  if (multi && !save) ofn.Flags |= OFN_ALLOWMULTISELECT;
  if (!fn(&ofn)) {
    typedef DWORD(WINAPI * errfn)(void);
    errfn err = (errfn)(void (*)(void))GetProcAddress(dll, "CommDlgExtendedError");
    DWORD e = err ? err() : 0;
    if (e && getenv("OCTC_GUI_DEBUG")) fprintf(stderr, "[octc-gui] file dialog: error 0x%lx\n", (unsigned long)e);
    return e ? -1 : 0; /* an error is not the user's "Cancel" */
  }
  if (index) *index = (int)ofn.nFilterIndex;
  if (multi && !save && ofn.nFileOffset > 0 && file[ofn.nFileOffset - 1] == 0) { /* folder, then the names */
    const wchar_t *p = file + ofn.nFileOffset;
    size_t dl = wcslen(file);
    out[0] = 0;
    for (; *p; p += wcslen(p) + 1) {
      wchar_t full[2048];
      char u[4096];
      size_t used = strlen(out);
      if (dl + wcslen(p) + 2 > 2048) continue;
      swprintf(full, 2048, L"%ls%ls%ls", file, dl && file[dl - 1] == L'\\' ? L"" : L"\\", p);
      gbw_w_to_utf8(full, u, sizeof u);
      if (used + strlen(u) + 2 > (size_t)outlen) break;
      sprintf(out + used, "%s%s", used ? "\n" : "", u);
    }
    return 1;
  }
  gbw_w_to_utf8(file, out, outlen);
  return 1;
}

static void gb_beep(void) { MessageBeep(MB_OK); }

#endif /* _WIN32 */
