#define UNICODE
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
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

int tw_next(uintptr_t handle, WCHAR *name, size_t cap, uint64_t *size, int *kind, uint64_t *dates, size_t count) {
    Cursor *c = (Cursor *)handle;
    WIN32_FIND_DATAW *d = &c->data;
    if (!c->first && !FindNextFileW(c->search, d))
        return GetLastError() == ERROR_NO_MORE_FILES ? 0 : -1;
    c->first = FALSE;
    size_t n = wcslen(d->cFileName);
    if (n > cap) return -1;
    memcpy(name, d->cFileName, n * sizeof(WCHAR));
    *size = ((uint64_t)d->nFileSizeHigh << 32) | d->nFileSizeLow;
    if (count < 3) return -1;
    *kind = (int)d->dwFileAttributes;
    memcpy(&dates[0], &d->ftCreationTime, 8);
    memcpy(&dates[1], &d->ftLastWriteTime, 8);
    memcpy(&dates[2], &d->ftLastAccessTime, 8);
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
static RECT outline, path_rects[128];
static int path_count;
static unsigned file_rgb = 0xffffff, dir_rgb = 0xffd676;
static WCHAR *status;
static RECT tip;
static int show_tip;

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
    if(show_tip) {
        InvalidateRect(win,&tip,FALSE);
        show_tip=0;
    }
    while (path_count) InvalidateRect(win, &path_rects[--path_count], FALSE);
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
            for (int i=0; i<path_count; i++) {
                int t = i * 256 / path_count;
                unsigned c = 0;
                for (int shift=0; shift<=16; shift+=8)
                    c |= (((dir_rgb >> shift & 255)*(256-t)+(file_rgb >> shift & 255)*t)>>8)<<shift;
                SetDCBrushColor(dc, rgb(c));
                FrameRect(dc, &path_rects[i], GetStockObject(DC_BRUSH));
            }
            SetDCBrushColor(dc, rgb(file_rgb));
            FrameRect(dc, &outline, GetStockObject(DC_BRUSH));
            label(dc, 22, height-39, width-44, 39, status, 0xe9f5ff, 16);
            if(show_tip) {
                SetDCBrushColor(dc,rgb(0x0b1220));
                FillRect(dc,&tip,GetStockObject(DC_BRUSH));
                label(dc,tip.left+10,tip.top,tip.right-tip.left-20,34,status,0xf2f6ff,16);
            }
        }
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp, rgb(0x202d40));
        SetTextColor((HDC)wp, rgb(0xf3f7ff));
        return (LRESULT)field;
    case WM_MOUSEHOVER:
        if (!IsRectEmpty(&outline) && status && *status) {
            int w=min(width-44, max(260, (int)wcslen(status)*8+32));
            int x=min(mx+12,width-22-w), y=my+55 < height-39 ? my+18 : my-42;
            SetRect(&tip,x,y,x+w,y+34);
            show_tip=1;
            InvalidateRect(hwnd,&tip,FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (show_tip) InvalidateRect(hwnd,&tip,FALSE);
        show_tip=0;
        return 0;
    case WM_LBUTTONDBLCLK:
        event = 11;
        return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
        mx = GET_X_LPARAM(lp);
        my = GET_Y_LPARAM(lp);
        if (msg != WM_MOUSEMOVE) SetFocus(hwnd);
        else {
            TRACKMOUSEEVENT t={sizeof t,TME_HOVER|TME_LEAVE,hwnd,450};
            TrackMouseEvent(&t);
        }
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
        if (wp == VK_RETURN) event = 11;
        if (wp == VK_HOME) event = 12;
        if (wp >= VK_LEFT && wp <= VK_DOWN) {
            POINT p;
            GetCursorPos(&p);
            SetCursorPos(p.x + (wp==VK_RIGHT) - (wp==VK_LEFT), p.y + (wp==VK_DOWN) - (wp==VK_UP));
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void dispatch(MSG *m) {
    if (m->message == WM_KEYDOWN) {
        if (m->wParam == VK_F3) { event = 16; return; }
        if (m->wParam == VK_F4) { event = 17; return; }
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
            if (m->wParam == 'L') { event = 13; return; }
            if (m->wParam == 'P') { event = 14; return; }
            if (m->wParam == 'S') { event = 15; return; }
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
    wc.style = CS_DBLCLKS;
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
    DWORD rect[2], len = sizeof rect;
    if (!GetEnvironmentVariableW(L"TILEWOOD_PORTABLE", NULL, 0) &&
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Tilewood", L"Size", RRF_RT_REG_BINARY, NULL, rect, &len)==ERROR_SUCCESS &&
        len == sizeof rect && rect[0]>=900 && rect[0]<=8192 && rect[1]>=560 && rect[1]<=8192)
        SetWindowPos(win,NULL,0,0,rect[0],rect[1],SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(win, SW_SHOW);
    return 1;
}

int tw_poll(int *x, int *y) {
    event = 0;
    MSG m;
    while (!closed && !event && GetMessageW(&m, NULL, 0, 0) > 0) dispatch(&m);
    if (closed && !GetEnvironmentVariableW(L"TILEWOOD_PORTABLE", NULL, 0)) {
        WINDOWPLACEMENT p = { .length = sizeof p };
        if (GetWindowPlacement(win, &p)) {
            RECT r = p.rcNormalPosition;
            DWORD dims[] = {r.right-r.left, r.bottom-r.top};
            RegSetKeyValueW(HKEY_CURRENT_USER,L"Software\\Tilewood",L"Size",REG_BINARY,dims,sizeof dims);
        }
    }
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
        MoveWindow(search, width-211, 24, 178, 21, TRUE);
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
    swprintf(title, 128, L"Tilewood   |   Файлов %llu    %llu МиБ    [Esc]", count, size >> 20);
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

#include "controls.h"

void tw_clear(void) { SetWindowTextW(search,L""); KillTimer(win,1); }
