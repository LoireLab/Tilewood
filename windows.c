#define UNICODE
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <initguid.h>
#include <oleacc.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct {
    HANDLE search;
    WIN32_FIND_DATAW data;
    BOOL first;
} Cursor;

uintptr_t tw_start(const char *path,size_t length) {
    if (!length || length>131072) return 0;
    WCHAR localPath[512], *glob=localPath;
    size_t cap=length+12;
    if (cap>512 && !(glob=malloc(cap*sizeof *glob))) return 0;
    int off=0;
    if (length>=3 && path[1]==':' && path[2]=='\\') {
        memcpy(glob,L"\\\\?\\",8);
        off=4;
    } else if (length>=3 && path[0]=='\\' && path[1]=='\\' && path[2]!='?') {
        memcpy(glob,L"\\\\?\\UNC\\",16);
        path+=2; length-=2; off=8;
    }
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,(int)length,glob+off,(int)cap-off-3);
    if (!n) { if(glob!=localPath) free(glob); return 0; }
    n+=off;
    if (glob[n-1]!=L'\\') glob[n++]=L'\\';
    glob[n++]=L'*'; glob[n]=0;
    Cursor *c = calloc(1, sizeof *c);
    if (!c) { if(glob!=localPath) free(glob); return 0; }
    c->search = FindFirstFileExW(glob, FindExInfoBasic, &c->data, FindExSearchNameMatch, NULL, 0);
    if (glob!=localPath) free(glob);
    if (c->search == INVALID_HANDLE_VALUE) {
        free(c);
        return 0;
    }
    c->first = TRUE;
    return (uintptr_t)c;
}

int tw_next(uintptr_t handle, char *name, size_t cap, uint64_t *size, int *kind, uint64_t *dates, size_t count) {
    Cursor *c = (Cursor *)handle;
    WIN32_FIND_DATAW *d = &c->data;
    if (!c->first && !FindNextFileW(c->search, d))
        return GetLastError() == ERROR_NO_MORE_FILES ? 0 : -1;
    c->first = FALSE;
    size_t n = 0;
    while (n < cap && d->cFileName[n] && d->cFileName[n] < 128) {
        name[n]=(char)d->cFileName[n];
        n++;
    }
    if(n>=cap) return -1;
    if(d->cFileName[n]) {
        int len=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,d->cFileName,-1,name,(int)cap,NULL,NULL);
        if (!len) { *kind=FILE_ATTRIBUTE_REPARSE_POINT; return 1; }
        n=len-1;
    }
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
static int russian;
static HDC frame;
static HBITMAP bitmap;
static HFONT fonts[4];
static HBRUSH field;
static int width, height, event, mx, my, closed, busy;
static volatile LONG cancel_scan;
#include "portable.h"
static RECT outline, path_rects[128];
static int path_count;
static unsigned file_rgb = 0xffffff, dir_rgb = 0xffd676;
static WCHAR *status;
static RECT tip;
static int show_tip;

static COLORREF rgb(unsigned c) { return RGB(c >> 16, c >> 8, c); }

#include "surface.h"

void tw_box(int x, int y, int w, int h, unsigned color) {
    RECT r = {x, y, x+w, y+h};
    SetDCBrushColor(frame, surface(color));
    FillRect(frame, &r, GetStockObject(DC_BRUSH));
}

static void label(HDC dc, int x, int y, int w, int h, const WCHAR *s, unsigned color, int style) {
    RECT r = {x, y, x+w, y+h};
    SelectObject(dc, fonts[style & 3]);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, style&32 ? rgb(color) : surface(color));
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
        invalidate(tip);
        show_tip=0;
    }
    while (path_count) invalidate(path_rects[--path_count]);
    invalidate(outline);
    SetRect(&outline, x, y, x+w, y+h);
    invalidate(outline);
    free(status);
    status = _wcsdup(s);
    RECT bar = {0, height-39, width, height};
    invalidate(bar);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_DRAWITEM:paint_hot((DRAWITEMSTRUCT*)lp);return TRUE;
    case WM_DPICHANGED: {
        scale_dpi=LOWORD(wp);
        RECT *r=(RECT*)lp;
        SetWindowPos(hwnd,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER);
        size_search();event=1;return 0;
    }
    case WM_SETTINGCHANGE:case WM_THEMECHANGED:event=1;return 0;
    case WM_XBUTTONDOWN:event=GET_XBUTTON_WPARAM(wp)==XBUTTON1?101:102;return TRUE;
    case WM_DROPFILES:
        if(!busy && DragQueryFileW((HDROP)wp,0,dropped,32768)) event=70;
        DragFinish((HDROP)wp);
        return 0;
    case WM_LBUTTONUP:
        if(dragging){dragging=0;ReleaseCapture();mx=dip(GET_X_LPARAM(lp));event=74;}
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){px(820),px(560)};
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
        int saved=SaveDC(dc);
        SetMapMode(dc,MM_ANISOTROPIC);
        SetWindowExtEx(dc,96,96,NULL);
        SetViewportExtEx(dc,scale_dpi,scale_dpi,NULL);
        if (frame) StretchBlt(dc, 0, 0, width, height, frame, 0, 0,width,height, SRCCOPY);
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
        RestoreDC(dc,saved);
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp, surface(0x202d40));
        SetTextColor((HDC)wp, surface(0xf3f7ff));
        return (LRESULT)field;
    case WM_MOUSEHOVER:
        if (!IsRectEmpty(&outline) && status && *status) {
            int w=min(width-44, max(260, (int)wcslen(status)*8+32));
            int x=min(mx+12,width-22-w), y=my+55 < height-39 ? my+18 : my-42;
            SetRect(&tip,x,y,x+w,y+34);
            show_tip=1;
            invalidate(tip);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (show_tip) invalidate(tip);
        show_tip=0;
        return 0;
    case WM_LBUTTONDBLCLK:
        mx=dip(GET_X_LPARAM(lp));my=dip(GET_Y_LPARAM(lp));
        event = 11;
        return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
        mx = dip(GET_X_LPARAM(lp));
        my = dip(GET_Y_LPARAM(lp));
        if(dragging || (splitter && abs(mx-splitter)<=6 && my>=136 && my<height-94)){
            SetCursor(LoadCursorW(NULL,IDC_SIZEWE));
            if(msg==WM_LBUTTONDOWN){SetCapture(hwnd);dragging=1;}
            return 0;
        }
        if (msg != WM_MOUSEMOVE) SetFocus(hwnd);
        else {
            TRACKMOUSEEVENT t={sizeof t,TME_HOVER|TME_LEAVE,hwnd,450};
            TrackMouseEvent(&t);
        }
        event = msg == WM_MOUSEMOVE ? 4 : msg == WM_LBUTTONDOWN ? 2 : 3;
        return 0;
    case WM_MOUSEWHEEL: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&p);mx=dip(p.x);my=dip(p.y);
        event = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 5 : 6;
        return 0;
    }
    case WM_COMMAND:
        if(LOWORD(wp)>=1000 && LOWORD(wp)<1000+used && !HIWORD(wp) && !busy) {
            event=hot[LOWORD(wp)-1000].id;return 0;
        }
        if (HIWORD(wp) == EN_CHANGE && !busy) SetTimer(hwnd, 1, 280, NULL);
        return 0;
    case WM_TIMER:
        if(wp==42){ check_watch();return 0; }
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
    if(m->message==WM_SYSKEYDOWN && (m->wParam==VK_LEFT || m->wParam==VK_RIGHT)) {
        event=m->wParam==VK_LEFT?101:102;return;
    }
    if (m->message == WM_KEYDOWN) {
        if(m->wParam==VK_TAB){
            if(tw_ctrl()) event=75;
            else SetFocus(GetNextDlgTabItem(win,GetFocus()==win?NULL:GetFocus(),GetKeyState(VK_SHIFT)<0));
            return;
        }
        if(m->hwnd!=search && (m->wParam==VK_NEXT || m->wParam==VK_PRIOR)){
            event=m->wParam==VK_NEXT?6:5;return;
        }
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
            if(m->wParam=='C' && m->hwnd!=search){event=76;return;}
            if(m->wParam=='W'){event=77;return;}
            if(m->wParam=='T'){event=78;return;}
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

int tw_language(int mode) {
    russian = mode == 2 || (mode == 0 && PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN);
    IAccPropServices *acc=NULL;
    if(SUCCEEDED(CoCreateInstance(&CLSID_AccPropServices,NULL,CLSCTX_INPROC_SERVER,&IID_IAccPropServices,(void**)&acc))){
        IAccPropServices_SetHwndPropStr(acc,search,OBJID_CLIENT,CHILDID_SELF,PROPID_ACC_NAME,(russian ? L"Поиск файлов" : L"Search files"));
        IAccPropServices_Release(acc);
    }
    SendMessageW(search,EM_SETCUEBANNER,TRUE,(LPARAM)(russian ? L"Поиск   Ctrl+F" : L"Search   Ctrl+F"));
    return russian;
}

int tw_init(void) {
    ui_thread=GetCurrentThreadId();
    // Earlier Windows 10 builds don't export these newer DPI entry points.
    HMODULE user=GetModuleHandleW(L"user32.dll");
    BOOL (WINAPI *awareness)(DPI_AWARENESS_CONTEXT)=(void*)GetProcAddress(user,"SetProcessDpiAwarenessContext");
    UINT (WINAPI *system_dpi)(void)=(void*)GetProcAddress(user,"GetDpiForSystem");
    if(!awareness || !awareness(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) SetProcessDPIAware();
    if(system_dpi) scale_dpi=system_dpi();
    else {
        HDC display=GetDC(NULL);
        if(display){scale_dpi=GetDeviceCaps(display,LOGPIXELSX);ReleaseDC(NULL,display);}
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    WNDCLASSW wc = {0};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"TilewoodWindow";
    wc.hIcon=tile_icon();
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 0;
    win = CreateWindowW(wc.lpszClassName, L"Tilewood", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, px(1180), px(760), NULL, NULL, wc.hInstance, NULL);
    if (!win) return 0;
    field = CreateSolidBrush(rgb(0x202d40));
    int sizes[] = {15, 16, 23, 13};
    for (int i=0; i<4; i++)
        fonts[i] = CreateFontW(-sizes[i], 0, 0, 0, i == 0 ? 400 : 600, 0, 0, 0,
            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    search = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 180, 22, win, NULL, wc.hInstance, NULL);
    SendMessageW(search, WM_SETFONT, (WPARAM)fonts[0], FALSE);
    SendMessageW(search, EM_SETLIMITTEXT, 255, 0);
    DragAcceptFiles(win,TRUE);
    if(SUCCEEDED(CoCreateInstance(&CLSID_TaskbarList,NULL,CLSCTX_INPROC_SERVER,&IID_ITaskbarList3,(void**)&taskbar)))
        ITaskbarList3_HrInit(taskbar);
    ShowWindow(win, SW_SHOW);
    return 1;
}

int tw_poll(int *x, int *y) {
    event = 0;
    MSG m;
    while (!closed && !event && GetMessageW(&m, NULL, 0, 0) > 0) dispatch(&m);
    if(closed) stop_watch();
    *x = mx;
    *y = my;
    return closed ? 0 : event;
}

void tw_begin(int *w, int *h) {
    RECT r;
    GetClientRect(win, &r);
    used=0;
    *w = max(800, dip(r.right));
    *h = max(500, dip(r.bottom));
    if (width != *w || height != *h) {
        width = *w;
        height = *h;
        if (frame) { DeleteDC(frame); DeleteObject(bitmap); }
        HDC dc = GetDC(win);
        frame = CreateCompatibleDC(dc);
        bitmap = CreateCompatibleBitmap(dc, width, height);
        SelectObject(frame, bitmap);
        ReleaseDC(win, dc);
        size_search();
    }
    tw_hover(0, 0, 0, 0, L"");
    tw_box(0, 0, width, height, 0x0e1521);
}

void tw_present(void) {
    for(int k=used;k<512 && hot[k].hwnd;k++) ShowWindow(hot[k].hwnd,SW_HIDE);
    InvalidateRect(win, NULL, FALSE);
    UpdateWindow(win);
}

static void pump(void) {
    MSG m;
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)) dispatch(&m);
    ULONGLONG now=GetTickCount64();
    if(now-started<65) return;
    started=now;
    WCHAR title[160];
    swprintf(title,160,(russian ? L"Tilewood   |   Обработано %llu    %llu МиБ    [Esc]" : L"Tilewood   |   Files scanned: %llu    %llu MiB    [Esc]"),scanned_files,scanned_bytes>>20);
    SetWindowTextW(win,title);
}
void tw_wake(void) { if(win) PostMessageW(win,WM_NULL,0,0); }
void tw_pump(void) {
    MsgWaitForMultipleObjectsEx(0,NULL,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    pump();
}
int tw_progress(uint64_t count,uint64_t size) {
    if(!win) return 0;
    scanned_files=count;scanned_bytes=size;
    if(GetCurrentThreadId()==ui_thread && GetTickCount64()-started>50) pump();
    return cancel_scan;
}
void tw_busy(int value) {
    busy=value;
    cancel_scan=closed;
    scanned_files=scanned_bytes=0;
    started=GetTickCount64();
    EnableWindow(search,!busy);
    if(taskbar) ITaskbarList3_SetProgressState(taskbar,win,busy?TBPF_INDETERMINATE:TBPF_NOPROGRESS);
    if(!busy) SetWindowTextW(win,L"Tilewood");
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
#include "inspect.h"
