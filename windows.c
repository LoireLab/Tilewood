#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct {
    HANDLE search;
    WIN32_FIND_DATAW data;
    BOOL first;
} Cursor;

uintptr_t tw_start(const WCHAR *glob) {
    Cursor *c = calloc(1, sizeof *c);
    if (!c) return 0;
    c->search = FindFirstFileExW(glob, FindExInfoBasic, &c->data, FindExSearchNameMatch, NULL, 0);
    if (c->search == INVALID_HANDLE_VALUE) {
        free(c);
        return 0;
    }
    c->first = TRUE;
    return (uintptr_t)c;
}

int tw_next(uintptr_t handle, WCHAR *name, size_t cap, uint64_t *size, int *kind) {
    Cursor *c = (Cursor *)handle;
    WIN32_FIND_DATAW *d = &c->data;
    if (!c->first && !FindNextFileW(c->search, d))
        return GetLastError() == ERROR_NO_MORE_FILES ? 0 : -1;
    c->first = FALSE;
    size_t n = wcslen(d->cFileName);
    if (n > cap) return -1;
    memcpy(name, d->cFileName, n * sizeof(WCHAR));
    *size = ((uint64_t)d->nFileSizeHigh << 32) | d->nFileSizeLow;
    *kind = (d->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ? 3 :
            (d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
    return (int)n;
}

void tw_close(uintptr_t handle) {
    Cursor *c = (Cursor *)handle;
    FindClose(c->search);
    free(c);
}

static HWND win, search;
static HDC frame;
static HBITMAP bitmap;
static HFONT fonts[4];
static HBRUSH field;
static int width, height, event, mx, my, closed, busy, cancel_scan;
static RECT outline;
static WCHAR *status;

static COLORREF rgb(unsigned c) { return RGB(c >> 16, c >> 8, c); }

void tw_box(int x, int y, int w, int h, unsigned color) {
    RECT r = {x, y, x+w, y+h};
    SetDCBrushColor(frame, rgb(color));
    FillRect(frame, &r, GetStockObject(DC_BRUSH));
}

static void label(HDC dc, int x, int y, int w, int h, const WCHAR *s, unsigned color, int style) {
    RECT r = {x, y, x+w, y+h};
    SelectObject(dc, fonts[style & 3]);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, rgb(color));
    DrawTextW(dc, s, -1, &r, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
        ((style & 4) ? DT_RIGHT : 0) | ((style & 8) ? DT_CENTER : 0) |
        ((style & 16) ? DT_PATH_ELLIPSIS : DT_END_ELLIPSIS));
}

void tw_text(int x, int y, int w, int h, const WCHAR *s, unsigned color, int style) {
    label(frame, x, y, w, h, s, color, style);
}

void tw_image(const uint32_t *pixels, size_t n, int w, int h) {
    if (w <= 0 || h <= 0 || n != (size_t)w*h) return;
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(frame, 22, 136, w, h, 0, 0, 0, h, pixels, &info, DIB_RGB_COLORS);
}

void tw_hover(int x, int y, int w, int h, const WCHAR *s) {
    InvalidateRect(win, &outline, FALSE);
    SetRect(&outline, x, y, x+w, y+h);
    InvalidateRect(win, &outline, FALSE);
    free(status);
    status = _wcsdup(s);
    RECT bar = {0, height-39, width, height};
    InvalidateRect(win, &bar, FALSE);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){900,560};
        return 0;
    case WM_CLOSE:
        closed = cancel_scan = 1;
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) event = 1;
        return 0;
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = msg == WM_PAINT ? BeginPaint(hwnd, &ps) : (HDC)wp;
        if (frame) BitBlt(dc, 0, 0, width, height, frame, 0, 0, SRCCOPY);
        if (status && *status) {
            FrameRect(dc, &outline, GetStockObject(WHITE_BRUSH));
            label(dc, 22, height-39, width-44, 39, status, 0xe9f5ff, 16);
        }
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp, rgb(0x202d40));
        SetTextColor((HDC)wp, rgb(0xf3f7ff));
        return (LRESULT)field;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
        mx = GET_X_LPARAM(lp);
        my = GET_Y_LPARAM(lp);
        if (msg != WM_MOUSEMOVE) SetFocus(hwnd);
        event = msg == WM_MOUSEMOVE ? 4 : msg == WM_LBUTTONDOWN ? 2 : 3;
        return 0;
    case WM_MOUSEWHEEL:
        event = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 5 : 6;
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE && !busy) SetTimer(hwnd, 1, 280, NULL);
        return 0;
    case WM_TIMER:
        if (busy) return 0;
        KillTimer(hwnd, 1);
        event = 7;
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_BACK) event = 8;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void dispatch(MSG *m) {
    if (m->message == WM_KEYDOWN) {
        if (m->wParam == VK_F5) { event = 10; return; }
        if (m->wParam == VK_ESCAPE) {
            if (busy) cancel_scan = 1;
            else if (GetFocus() == search) { SetWindowTextW(search, L""); SetFocus(win); }
            else event = 8;
            return;
        }
        if (m->wParam == VK_RETURN && m->hwnd == search) {
            KillTimer(win, 1);
            SetFocus(win);
            event = 7;
            return;
        }
        if (GetKeyState(VK_CONTROL) < 0) {
            if (m->wParam == 'O') { event = 9; return; }
            if (m->wParam == 'F') { SetFocus(search); SendMessageW(search, EM_SETSEL, 0, -1); return; }
        }
    }
    TranslateMessage(m);
    DispatchMessageW(m);
}

int tw_init(void) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"TilewoodWindow";
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 0;
    win = CreateWindowW(wc.lpszClassName, L"Tilewood", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760, NULL, NULL, wc.hInstance, NULL);
    if (!win) return 0;
    field = CreateSolidBrush(rgb(0x202d40));
    int sizes[] = {15, 16, 23, 13};
    for (int i=0; i<4; i++)
        fonts[i] = CreateFontW(-sizes[i], 0, 0, 0, i == 0 ? 400 : 600, 0, 0, 0,
            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    search = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        0, 0, 180, 22, win, NULL, wc.hInstance, NULL);
    SendMessageW(search, WM_SETFONT, (WPARAM)fonts[0], FALSE);
    SendMessageW(search, EM_SETLIMITTEXT, 255, 0);
    ShowWindow(win, SW_SHOW);
    return 1;
}

int tw_poll(int *x, int *y) {
    event = 0;
    MSG m;
    while (!closed && !event && GetMessageW(&m, NULL, 0, 0) > 0) dispatch(&m);
    *x = mx;
    *y = my;
    return closed ? 0 : event;
}

void tw_begin(int *w, int *h) {
    RECT r;
    GetClientRect(win, &r);
    *w = max(880, r.right);
    *h = max(500, r.bottom);
    if (width != *w || height != *h) {
        width = *w;
        height = *h;
        if (frame) { DeleteDC(frame); DeleteObject(bitmap); }
        HDC dc = GetDC(win);
        frame = CreateCompatibleDC(dc);
        bitmap = CreateCompatibleBitmap(dc, width, height);
        SelectObject(frame, bitmap);
        ReleaseDC(win, dc);
        MoveWindow(search, width-232, 24, 198, 21, TRUE);
    }
    tw_hover(0, 0, 0, 0, L"");
    tw_box(0, 0, width, height, 0x0e1521);
}

void tw_present(void) {
    InvalidateRect(win, NULL, FALSE);
    UpdateWindow(win);
}

int tw_progress(uint64_t count, uint64_t size) {
    if (!win) return 0;
    WCHAR title[128];
    swprintf(title, 128, L"Tilewood   |   %llu files    %llu MiB    [Esc]", count, size >> 20);
    SetWindowTextW(win, title);
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) dispatch(&m);
    return cancel_scan;
}

void tw_busy(int value) {
    busy = value;
    cancel_scan = 0;
    EnableWindow(search, !busy);
    if (!busy) {
        SetWindowTextW(win, L"Tilewood");
    }
}

int tw_query(WCHAR *out, size_t cap) {
    return GetWindowTextW(search, out, (int)cap);
}

int tw_pick(WCHAR *out, size_t cap) {
    IFileOpenDialog *d = NULL;
    int n = 0;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
            &IID_IFileOpenDialog, (void **)&d))) return 0;
    IFileOpenDialog_SetOptions(d, FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    IShellItem *item = NULL;
    if (SUCCEEDED(IFileOpenDialog_Show(d, win)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &item))) {
        WCHAR *path = NULL;
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
            if (wcslen(path) < cap) {
                n = (int)wcslen(path);
                memcpy(out, path, n*sizeof(WCHAR));
            }
            CoTaskMemFree(path);
        }
        IShellItem_Release(item);
    }
    IFileOpenDialog_Release(d);
    return n;
}

int tw_reveal(const WCHAR *path) {
    PIDLIST_ABSOLUTE id = ILCreateFromPathW(path);
    if (!id) return 0;
    HRESULT hr = SHOpenFolderAndSelectItems(id, 0, NULL, 0);
    ILFree(id);
    return SUCCEEDED(hr);
}
