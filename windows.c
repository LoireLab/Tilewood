#define UNICODE
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbt.h>
#include <windowsx.h>
#include <winioctl.h>
#include <stddef.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <initguid.h>
#include <oleacc.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>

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
    DWORD error=GetLastError();
    if (glob!=localPath) free(glob);
    if (c->search == INVALID_HANDLE_VALUE) {
        free(c);
        SetLastError(error);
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
        if (!len) { *kind=FILE_ATTRIBUTE_REPARSE_POINT; name[0]=0;return 1; }
        n=len-1;
    }
    *size = ((uint64_t)d->nFileSizeHigh << 32) | d->nFileSizeLow;
    if (count < 3) return -1;
    *kind = (int)d->dwFileAttributes;
    if (count>=4 && (*kind & FILE_ATTRIBUTE_REPARSE_POINT)) dates[3]=d->dwReserved0;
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
static int frame_dpi;
static HFONT fonts[5];
static HBRUSH field;
static int width, height, event, mx, my, closed, busy;
static volatile LONG cancel_scan;
int tw_cancelled(void){return cancel_scan;}
int tw_error(void){return (int)GetLastError();}
int tw_readers(const WCHAR *path){
    if(path[0]==L'\\' && path[1]==L'\\')return 2;
    if(!path[0] || path[1]!=L':')return 0;
    WCHAR root[]=L"C:\\",volume[]=L"\\\\.\\C:";
    root[0]=volume[4]=path[0];
    UINT kind=GetDriveTypeW(root);
    if(kind==DRIVE_REMOTE)return 2;
    if(kind==DRIVE_CDROM)return 1;
    int limit=kind==DRIVE_REMOVABLE ? 4 : 0;
    HANDLE h=CreateFileW(volume,0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    if(h==INVALID_HANDLE_VALUE)return limit;
    STORAGE_PROPERTY_QUERY q={0};
    DWORD got=0;
    DEVICE_SEEK_PENALTY_DESCRIPTOR seek={0};
    q.PropertyId=StorageDeviceSeekPenaltyProperty;
    if(DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,&seek,sizeof seek,&got,NULL)
       && got>=sizeof seek && seek.IncursSeekPenalty)limit=1;
    if(!limit){
        q.PropertyId=StorageDeviceProperty;
        STORAGE_DEVICE_DESCRIPTOR desc={0};
        if(DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,&desc,sizeof desc,&got,NULL)
           && got>=offsetof(STORAGE_DEVICE_DESCRIPTOR,RawDeviceProperties) && desc.BusType==BusTypeUsb)limit=4;
    }
    CloseHandle(h);
    return limit;
}
#include "portable.h"
static RECT outline, path_rects[128];
static int path_count;
static unsigned file_rgb = 0xffffff, dir_rgb = 0xffd676;
static WCHAR *status;
static RECT tip;
static int show_tip;
static WCHAR *tip_name,*tip_detail,*tip_path;

static COLORREF rgb(unsigned c) { return RGB(c >> 16, c >> 8, c); }

#include "readbar.h"
static volatile LONG64 progress_total;
static int status_inset;
static void place_tip(int row_y);
#include "surface.h"

void tw_box(int x, int y, int w, int h, unsigned color) {
    RECT r = {x, y, x+w, y+h};
    SetDCBrushColor(frame, surface(color));
    FillRect(frame, &r, GetStockObject(DC_BRUSH));
}

static void rounded(HDC dc,RECT r,int radius,COLORREF fill,COLORREF border) {
    HGDIOBJ brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    HGDIOBJ pen=SelectObject(dc,GetStockObject(DC_PEN));
    SetDCBrushColor(dc,fill);
    SetDCPenColor(dc,border);
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius*2,radius*2);
    SelectObject(dc,pen);
    SelectObject(dc,brush);
}
void tw_panel(int x,int y,int w,int h,int radius,unsigned color){
    rounded(frame,(RECT){x,y,x+w,y+h},radius,surface(color),surface(color));
}

static void label(HDC dc, int x, int y, int w, int h, const WCHAR *s, unsigned color, int style) {
    RECT r = {x, y, x+w, y+h};
    SelectObject(dc, fonts[style&64 ? 4 : style&3]);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, style&32 ? rgb(color) : surface(color));
    // DT_PATH_ELLIPSIS drops the extension for a single long filename.
    WCHAR short_name[512];
    if((style&16) && w>0 && !wcschr(s,L'\\') && !wcschr(s,L'/')){
        int len=(int)wcslen(s),fit=0;
        SIZE size;
        if(GetTextExtentExPointW(dc,s,len,w,&fit,NULL,&size) && fit<len && fit>=4){
            int keep=min(fit-1,510);
            for(;keep>=3;keep--){
                int head=keep*2/5,tail=len-(keep-head);
                if(IS_HIGH_SURROGATE(s[head-1]))head--;
                if(IS_LOW_SURROGATE(s[tail]))tail++;
                wmemcpy(short_name,s,head);
                short_name[head]=0x2026;
                wmemcpy(short_name+head+1,s+tail,len-tail+1);
                if(GetTextExtentPoint32W(dc,short_name,head+1+len-tail,&size) && size.cx<=w){
                    s=short_name;
                    break;
                }
            }
        }
    }
    DrawTextW(dc, s, -1, &r, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
        ((style & 4) ? DT_RIGHT : 0) | ((style & 8) ? DT_CENTER : 0) |
        DT_END_ELLIPSIS | ((style & 16) ? DT_PATH_ELLIPSIS : 0));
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
    StretchDIBits(frame,22,136,w,h,0,0,w,h,pixels,&info,DIB_RGB_COLORS,SRCCOPY);
}

#include "inspect.h"
#include "file_usage.h"

void tw_tip(const WCHAR *name,const WCHAR *detail,const WCHAR *path,int kind){
    free(tip_name);free(tip_detail);free(tip_path);
    tip_name=_wcsdup(name);tip_detail=_wcsdup(detail);tip_path=_wcsdup(path);
    tip_drive=drive_index(path[0]);
    tip_kind=tip_drive>=0 && (kind==PAGE_FILE || (tip_drive==windows_drive && (kind==HIBER_FILE || kind==SWAP_FILE)))?kind:0;
}

static void hide_tip(void){
    if(show_tip){
        if(tip_kind)KillTimer(win,USAGE_TIMER);
        show_tip=0;
        invalidate(tip);
    }
}

static int text_width(const WCHAR *s,int font){
    SIZE size={0};
    SelectObject(frame,fonts[font]);
    GetTextExtentPoint32W(frame,s,(int)wcslen(s),&size);
    return size.cx;
}

int tw_measure(const WCHAR *s,int style){return text_width(s,style&64 ? 4 : style&3);}

static WCHAR prompt[512];
void tw_scope(const WCHAR *s){
    if(wcscmp(s,prompt)){
        lstrcpynW(prompt,s,512);
        InvalidateRect(search,NULL,TRUE);
    }
}
static LRESULT CALLBACK search_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref){
    LRESULT result=DefSubclassProc(h,msg,wp,lp);
    if(msg==WM_SETFOCUS || msg==WM_KILLFOCUS)InvalidateRect(h,NULL,TRUE);
    if((msg==WM_PAINT || msg==WM_PRINTCLIENT) && GetFocus()!=h && !GetWindowTextLengthW(h)){
        HDC dc=msg==WM_PAINT?GetDC(h):(HDC)wp;
        RECT r;GetClientRect(h,&r);
        int save=SaveDC(dc);
        SelectObject(dc,(HFONT)SendMessageW(h,WM_GETFONT,0,0));
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,surface(0xb6c9e0));
        DrawTextW(dc,prompt,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        RestoreDC(dc,save);
        if(msg==WM_PAINT)ReleaseDC(h,dc);
    }
    return result;
}
void tw_stroke(int x,int y,const int *points,size_t n,unsigned color){
    HPEN pen=CreatePen(PS_SOLID,1,surface(color));
    HGDIOBJ old=SelectObject(frame,pen);
    int move=1;
    for(size_t i=0;i+1<n;i+=2){
        if(points[i]<0){move=1;continue;}
        int a=x+points[i],b=y+points[i+1];
        if(move)MoveToEx(frame,a,b,NULL);
        else LineTo(frame,a,b);
        move=0;
    }
    SelectObject(frame,old);
    DeleteObject(pen);
}

static void place_tip(int row_y){
    if(busy || !tip_name || !*tip_name || !tip_detail || !tip_path)return;
    if(row_y ? !tip_kind : !PtInRect(&outline,(POINT){mx,my}))return;
    // Keep the card inside the map, clear of the native list buttons.
    int right=splitter-14, bottom=height-104;
    if(right<240 || bottom<340)return;
    if(tip_kind){
        int w=min(396,right-28),h=tip_kind==SWAP_FILE?164:184;
        int x=row_y?right-w:(mx+16+w<=right?mx+16:max(28,mx-14-w));
        int y=row_y?row_y-h/2:(my+22+h<=bottom?my+22:my-h-12);
        y=max(142,min(y,bottom-h));
        SetRect(&tip,x,y,x+w,y+h);
        show_tip=1;
        request_usage();
        if(tip_kind==PAGE_FILE)SetTimer(win,USAGE_TIMER,5000,NULL);
        invalidate(tip);
        return;
    }
    int name=text_width(tip_name,1),detail=text_width(tip_detail,0),path=text_width(tip_path,0);
    int cap=min(412,max(212,(right-28)*3/5));
    int compact=path+28>cap || name+28>cap;
    int h=compact?66:90;
    int w=min(cap,max(216,28+max(max(name,detail),compact?0:path)));
    int x=mx+16+w<=right?mx+16:max(28,mx-w-14);
    int y=my+22+h<=bottom?my+22:my-h-12;
    SetRect(&tip,x,y,x+w,y+h);
    show_tip=1;
    invalidate(tip);
}

static void draw_tip(HDC dc){
    int x=tip.left+14,y=tip.top+9,w=tip.right-tip.left-28;
    rounded(dc,tip,8,hc?GetSysColor(COLOR_INFOBK):rgb(0x142133),
        hc?GetSysColor(COLOR_INFOTEXT):rgb(0x54677c));
    // These colors belong to the popup, independently of the main window theme.
    int ink=hc?GetSysColor(COLOR_INFOTEXT):0;
    const WCHAR *line[]={tip_name,tip_detail,tip_path};
    int style[]={17,0,16};
    unsigned colors[]={0xf7fafc,0x78ead1,0xc5d3e3};
    if(hc)for(int i=0;i<3;i++)colors[i]=(GetRValue(ink)<<16)|(GetGValue(ink)<<8)|GetBValue(ink);
    if(tip_kind){
        draw_usage(dc,x,y,w,colors[0],colors[1],colors[2]);
        return;
    }
    int lines=tip.bottom-tip.top==90?3:2;
    for(int i=0;i<lines;i++){
        label(dc,x,y+24*i,w,24,line[i],colors[i],32|style[i]);
    }
}

void tw_hover(int x, int y, int w, int h, const WCHAR *s) {
    hide_tip();
    tip_kind=0;
    if(tip_name)tip_name[0]=0;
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
        set_window_icons(hwnd);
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
        if(busy || (status && *status)){
            RECT strip={0,height-39,width-(busy?0:status_inset),height};
            SetDCBrushColor(dc,surface(0x151f2f));FillRect(dc,&strip,GetStockObject(DC_BRUSH));
        }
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
            label(dc,22,height-38,width-44-(busy?210:status_inset),38,status,0xe9f5ff,16);
            if(show_tip) draw_tip(dc);
        }
        if(busy) {
            int len=width-44;
            ReadBar r=read_bar(len,GetTickCount64(),scanned_files,progress_total);
            RECT track={22,height-39,width-22,height-34};
            SetDCBrushColor(dc,surface(0x26354a));FillRect(dc,&track,GetStockObject(DC_BRUSH));
            track.left+=r.x;track.right=track.left+r.span;
            SetDCBrushColor(dc,surface(0x63e1c4));FillRect(dc,&track,GetStockObject(DC_BRUSH));
            WCHAR text[80];
            if(r.percent>=0) swprintf(text,80,L"%d%%",r.percent);
            else if(busy!=1) text[0]=0;
            else swprintf(text,80,russian?L"Файлов  %llu":L"Files  %llu",(uint64_t)scanned_files);
            label(dc,width-232,height-36,210,34,text,0x8be9d4,5);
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
        place_tip(0);
        return 0;
    case WM_MOUSELEAVE:
        hide_tip();
        if(!busy && !hovered) event=73;
        return 0;
    case WM_LBUTTONDBLCLK:
        mx=dip(GET_X_LPARAM(lp));my=dip(GET_Y_LPARAM(lp));
        event = 11;
        return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
        mx = dip(GET_X_LPARAM(lp));
        my = dip(GET_Y_LPARAM(lp));
        hide_tip();
        if(dragging || (splitter<width-14 && abs(mx-splitter)<=6 && my>=136 && my<height-94)){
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
    case WM_DEVICECHANGE:
        // A synchronous device broadcast alone does not wake the GetMessage loop.
        if(wp==DBT_DEVICEARRIVAL || wp==DBT_DEVICEREMOVECOMPLETE)
            PostMessageW(hwnd,WM_APP+79,0,0);
        return TRUE;
    case WM_APP+79:
        if(!busy) event=79;
        return 0;
    case WM_MOUSEWHEEL: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&p);mx=dip(p.x);my=dip(p.y);
        event = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 5 : 6;
        return 0;
    }
    case WM_COMMAND:
        if(LOWORD(wp)>=1000 && LOWORD(wp)<1000+used && !HIWORD(wp) && busy<=1) {
            event=hot[LOWORD(wp)-1000].id;return 0;
        }
        if (HIWORD(wp) == EN_CHANGE && !busy) SetTimer(hwnd, 1, 280, NULL);
        return 0;
    case USAGE_READY:
        if(show_tip && tip_kind && wp==(WPARAM)(tip_drive*3+tip_kind-1))invalidate(tip);
        return 0;
    case WM_TIMER:
        if(wp==USAGE_TIMER){request_usage();return 0;}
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
        if (m->wParam == VK_F11) { event = 130; return; }
        if (m->wParam == VK_ESCAPE) {
            if (busy) cancel_scan = 1;
            else if(fullscreen) event=130;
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
    return russian;
}

int tw_init(void) {
    ui_thread=GetCurrentThreadId();
    WCHAR osdir[MAX_PATH];
    UINT len=GetSystemWindowsDirectoryW(osdir,MAX_PATH);
    if(len>=3 && len<MAX_PATH && osdir[1]==L':')windows_drive=drive_index(osdir[0]);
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
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 0;
    win = CreateWindowW(wc.lpszClassName, L"Tilewood", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, px(1180), px(760), NULL, NULL, wc.hInstance, NULL);
    if (!win) return 0;
    set_window_icons(win);
    field = CreateSolidBrush(rgb(0x202d40));
    int sizes[] = {15, 16, 23, 13, 12};
    for (int i=0; i<5; i++)
        fonts[i] = CreateFontW(-sizes[i], 0, 0, 0, i == 0 || i == 4 ? 400 : 600, 0, 0, 0,
            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    search = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 180, 22, win, NULL, wc.hInstance, NULL);
    SendMessageW(search, WM_SETFONT, (WPARAM)fonts[0], FALSE);
    SendMessageW(search, EM_SETLIMITTEXT, 255, 0);
    SetWindowSubclass(search,search_proc,1,0);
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
    used=0;status_inset=0;
    *w = max(800, dip(r.right));
    *h = max(500, dip(r.bottom));
    if (width != *w || height != *h || frame_dpi!=scale_dpi) {
        width = *w;
        height = *h;
        if (frame) { DeleteDC(frame); DeleteObject(bitmap); }
        HDC dc = GetDC(win);
        frame = CreateCompatibleDC(dc);
        // Match the paint DC so GDI rasterizes text at the monitor's native DPI.
        frame_dpi=scale_dpi;
        bitmap = CreateCompatibleBitmap(dc,px(width),px(height));
        SelectObject(frame, bitmap);
        SetMapMode(frame,MM_ANISOTROPIC);
        SetWindowExtEx(frame,96,96,NULL);
        SetViewportExtEx(frame,frame_dpi,frame_dpi,NULL);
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
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){
        event=0;dispatch(&m);
        if(busy==1)preview_action(event,mx,my);
    }
    ULONGLONG now=GetTickCount64();
    if(now-started<65) return;
    started=now;
    RECT bar={0,height-39,width,height};
    invalidate(bar);
    if(taskbar && progress_total){
        ITaskbarList3_SetProgressState(taskbar,win,TBPF_NORMAL);
        ITaskbarList3_SetProgressValue(taskbar,win,scanned_files,progress_total);
    }
    WCHAR title[160];
    swprintf(title,160,(russian ? L"Tilewood   |   Обработано %llu    %llu МиБ    [Esc]" : L"Tilewood   |   Files scanned: %llu    %llu MiB    [Esc]"),scanned_files,scanned_bytes>>20);
    if(busy!=1 && !progress_total)wcscpy(title,L"Tilewood");
    if(progress_total)swprintf(title,160,L"Tilewood      %d%%      Esc",read_bar(1,0,scanned_files,progress_total).percent);
    SetWindowTextW(win,title);
}
void tw_wake(void) { if(win) PostMessageW(win,WM_NULL,0,0); }
void tw_pump(void) {
    if(!win){SwitchToThread();return;}
    MsgWaitForMultipleObjectsEx(0,NULL,3,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    pump();
}
void tw_total(uint64_t total){ InterlockedExchange64(&progress_total,total); }
int tw_progress(uint64_t count,uint64_t size) {
    if(!win) return 0;
    scanned_files=count;scanned_bytes=size;
    if(GetCurrentThreadId()==ui_thread && GetTickCount64()-started>50) pump();
    return cancel_scan;
}
void tw_busy(int value) {
    hide_tip();
    busy=value;
    preview_id=0;
    tw_total(0);
    cancel_scan=closed;
    scanned_files=scanned_bytes=0;
    started=GetTickCount64();
    EnableWindow(search,!busy);
    if(busy) for(int k=0;k<used;k++) if(hot[k].id==122 || hot[k].id==123) ShowWindow(hot[k].hwnd,SW_HIDE);
    RECT bar={0,height-39,width,height};
    invalidate(bar);
    UpdateWindow(win);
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
