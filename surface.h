// Native owner-drawn buttons retain standard keyboard and accessibility providers.
typedef struct { HWND hwnd; int id,x,y,w,h; } Hot;
static Hot hot[512];
static int marked,used,splitter,dragging,light,hc,hovered;
static int px(int n){ return MulDiv(n,scale_dpi,96); }
static int dip(int n){ return MulDiv(n,96,scale_dpi); }
static void invalidate(RECT r) {
    RECT p={px(r.left),px(r.top),px(r.right)+1,px(r.bottom)+1};
    InvalidateRect(win,&p,FALSE);
}
static COLORREF surface(unsigned c) {
    if(hc) {
        if(c==0x151f2f || c==0x202d40 || c==0x0e1521 || c==0x26354a || c==0x0b1220) return GetSysColor(COLOR_WINDOW);
        if(c==0x63e1c4) return GetSysColor(COLOR_HIGHLIGHT);
        if(c==0x0b2528) return GetSysColor(COLOR_HIGHLIGHTTEXT);
        return GetSysColor(COLOR_WINDOWTEXT);
    }
    if(light) switch(c) {
        case 0x0e1521:return rgb(0xf0f4f8);
        case 0x151f2f:case 0x0b1220:return rgb(0xffffff);
        case 0x26354a:case 0x202d40:return rgb(0xe3ebf3);
        case 0x63e1c4:return rgb(0x006858);
        case 0x0b2528:return rgb(0xffffff);
        case 0x8be9d4:return rgb(0x006858);
        case 0xb6c9e0: case 0x99b1ce: case 0xb2c7dd:return rgb(0x435974);
        case 0xe4edf9:case 0xe2ebfb:case 0xf1f6ff:case 0xf5f8ff:case 0xf3f7ff:
        case 0xf2f6ff:case 0xe9f5ff:case 0xeaf3ff:case 0xbed1e6:return rgb(0x182941);
    }
    return rgb(c);
}
void tw_theme(int mode,int split){
    DWORD system=1,n=sizeof system;
    HIGHCONTRASTW contrast={sizeof contrast};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof contrast,&contrast,0);
    hc=(contrast.dwFlags&HCF_HIGHCONTRASTON)!=0;
    if(!mode) RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,NULL,&system,&n);
    int next=mode==2 || (!mode && system);
    if(next!=light || theme_mode!=mode || hc || GetObjectType(field)==0){
        light=next;theme_mode=mode;
        if(field) DeleteObject(field);
        field=CreateSolidBrush(surface(0x202d40));
        InvalidateRect(search,NULL,TRUE);
    }
    splitter=split;
}
int tw_ctrl(void){return GetKeyState(VK_CONTROL)<0;}
static LRESULT CALLBACK hotproc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR k,DWORD_PTR ref) {
    Hot *b=&hot[k];
    if(!busy) {
        if(m==WM_MOUSEMOVE && hovered!=b->id) {
            TRACKMOUSEEVENT t={sizeof t,TME_LEAVE,h,0};
            TrackMouseEvent(&t);
            hovered=b->id;event=10000+b->id;
            InvalidateRect(h,NULL,FALSE);
        }
        if(m==WM_MOUSELEAVE) {
            if(hovered==b->id){hovered=0;event=73;}
            InvalidateRect(h,NULL,FALSE);
        }
        if(m==WM_LBUTTONDBLCLK){event=20000+b->id;return 0;}
        if(m==WM_CONTEXTMENU){event=30000+b->id;return 0;}
        if(m==WM_KEYDOWN && w==VK_RETURN){event=20000+b->id;return 0;}
    }
    return DefSubclassProc(h,m,w,l);
}
void tw_hit(int id,int x,int y,int w,int h,const WCHAR *title) {
    if(used>=512 || w<=0 || h<=0) return;
    Hot *b=&hot[used];
    if(!b->hwnd) {
        b->hwnd=CreateWindowW(L"BUTTON",NULL,WS_CHILD|WS_TABSTOP|BS_OWNERDRAW|BS_NOTIFY,
            0,0,0,0,win,(HMENU)(INT_PTR)(1000+used),GetModuleHandleW(NULL),NULL);
        SetWindowSubclass(b->hwnd,hotproc,used,0);
    }
    used++;
    b->id=id;b->x=x;b->y=y;b->w=w;b->h=h;
    switch(id){
        case 101:title=(russian ? L"Назад" : L"Back");break;
        case 102:title=(russian ? L"Вперёд" : L"Forward");break;
        case 103:title=(russian ? L"Вверх" : L"Up");break;
        case 107:title=(russian ? L"Язык, оформление, история и наблюдение" : L"Language, appearance, history and monitoring");break;
        case 108:title=(russian ? L"Обновить" : L"Refresh");break;
        case 109:title=(russian ? L"Избранное" : L"Favorites");break;
        case 110:title=(russian ? L"Ввести путь" : L"Enter path");break;
        case 116:title=(russian ? L"Новая вкладка" : L"New tab");break;
        case 117:title=(russian ? L"Закрыть вкладку" : L"Close tab");break;
    }
    if(id>=300 && id<400) title=(russian ? L"Подпапки" : L"Subfolders");
    WCHAR old[512];
    GetWindowTextW(b->hwnd,old,512);
    if(wcscmp(old,title)) SetWindowTextW(b->hwnd,title);
    SetWindowPos(b->hwnd,NULL,px(x),px(y),px(x+w)-px(x),px(y+h)-px(y),SWP_NOZORDER|SWP_SHOWWINDOW|SWP_NOACTIVATE);
    InvalidateRect(b->hwnd,NULL,FALSE);
}
static void paint_hot(DRAWITEMSTRUCT *di){
    if(di->CtlID<1000 || di->CtlID>=1512 || !frame) return;
    Hot *b=&hot[di->CtlID-1000];
    StretchBlt(di->hDC,0,0,di->rcItem.right,di->rcItem.bottom,frame,b->x,b->y,b->w,b->h,SRCCOPY);
    if(di->itemState&(ODS_FOCUS|ODS_SELECTED) || b->id==hovered || b->id==marked){
        SetDCBrushColor(di->hDC,surface(0x8be9d4));
        FrameRect(di->hDC,&di->rcItem,GetStockObject(DC_BRUSH));
    }
}
void tw_outline(int x,int y,int w,int h,unsigned c) {
    RECT r={x,y,x+w,y+h};
    SetDCBrushColor(frame,rgb(c));
    FrameRect(frame,&r,GetStockObject(DC_BRUSH));
    if(w>5 && h>5){InflateRect(&r,-1,-1);FrameRect(frame,&r,GetStockObject(DC_BRUSH));}
}
static void size_search(void){
    static HFONT font;
    HFONT old=font;
    font=CreateFontW(-px(15),0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    SendMessageW(search,WM_SETFONT,(WPARAM)font,FALSE);
    if(old) DeleteObject(old);
    MoveWindow(search,px(width-211),px(17),px(178),px(22),TRUE);
}
void tw_mark(int id) {
    if(id==marked) return;
    for(int i=0;i<used;i++) if(hot[i].id==marked || hot[i].id==id) InvalidateRect(hot[i].hwnd,NULL,FALSE);
    marked=id;
}
static HICON tile_icon(void) {
    BITMAPINFO info={0};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=32;info.bmiHeader.biHeight=-32;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    DWORD *pixels=NULL;
    HBITMAP color=CreateDIBSection(NULL,&info,DIB_RGB_COLORS,(void**)&pixels,NULL,0);
    BYTE maskbits[128]={0};
    HBITMAP mask=CreateBitmap(32,32,1,1,maskbits);
    HICON icon=NULL;
    if(color && mask){
        for(int y=0;y<32;y++) for(int x=0;x<32;x++){
            DWORD c=0xff151f2f;
            if(x>=3 && x<29 && y>=3 && y<29){
                if(x<15) c=0xff63e1c4;
                if(x>=17 && y<14) c=0xff958aff;
                if(x>=17 && y>=16) c=0xff599fff;
            }
            pixels[y*32+x]=c;
        }
        ICONINFO ii={.fIcon=TRUE,.hbmMask=mask,.hbmColor=color};
        icon=CreateIconIndirect(&ii);
    }
    DeleteObject(color);DeleteObject(mask);
    return icon;
}
void tw_size(int w,int h) {
    if(w>=820 && w<=8192 && h>=560 && h<=8192)
        SetWindowPos(win,NULL,0,0,px(w),px(h),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
}
void tw_dimensions(int *w,int *h) {
    WINDOWPLACEMENT p={.length=sizeof p};
    if(GetWindowPlacement(win,&p)){
        *w=dip(p.rcNormalPosition.right-p.rcNormalPosition.left);
        *h=dip(p.rcNormalPosition.bottom-p.rcNormalPosition.top);
    }
}
