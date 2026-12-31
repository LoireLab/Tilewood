// Native dialogs, drawing overlays and shell actions owned by the main window.
#include <commdlg.h>
#include <shlwapi.h>
#include <oleauto.h>

void tw_path(int x,int y,int w,int h,unsigned dir,unsigned file) {
    dir_rgb = dir;
    file_rgb = file;
    if (w > 0 && h > 0 && path_count < 128) {
        RECT r = {x,y,x+w,y+h};
        path_rects[path_count++] = r;
        invalidate(r);
    }
}

int tw_menu(const WCHAR *lines, int x, int y) {
    WCHAR *copy = _wcsdup(lines), *ctx;
    HMENU menu = CreatePopupMenu();
    if (!copy || !menu) { free(copy); if(menu) DestroyMenu(menu); return 0; }
    int n=0;
    for (WCHAR *p=wcstok_s(copy,L"\n",&ctx);p;p=wcstok_s(NULL,L"\n",&ctx)) {
        if (!wcscmp(p,L"-")) { AppendMenuW(menu,MF_SEPARATOR,0,NULL); continue; }
        UINT flags = *p=='+' ? MF_CHECKED : *p=='!' ? MF_GRAYED : 0;
        AppendMenuW(menu,flags,++n,p+(flags!=0));
    }
    POINT pt={px(x),px(y)};
    if(x<0) GetCursorPos(&pt); else ClientToScreen(win,&pt);
    int result=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,win,NULL);
    DestroyMenu(menu);
    free(copy);
    return result;
}

static int answer;
static LRESULT CALLBACK form_proc(HWND wnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_ERASEBKGND){
        RECT r;GetClientRect(wnd,&r);
        SetDCBrushColor((HDC)wp,surface(0x151f2f));
        FillRect((HDC)wp,&r,GetStockObject(DC_BRUSH));return 1;
    }
    if (msg==WM_CLOSE) { answer=IDCANCEL; return 0; }
    if (msg==WM_COMMAND && (LOWORD(wp)==IDOK || LOWORD(wp)==IDCANCEL)) {
        answer=LOWORD(wp);
        return 0;
    }
    if (msg==WM_CTLCOLORSTATIC || msg==WM_CTLCOLOREDIT) {
        COLORREF bg=surface(msg==WM_CTLCOLORSTATIC ? 0x151f2f : 0x26354a);
        SetDCBrushColor((HDC)wp,bg);
        SetBkColor((HDC)wp,bg);
        SetTextColor((HDC)wp,surface(0xe4edf9));
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    return DefWindowProcW(wnd,msg,wp,lp);
}

static HWND control(HWND parent,LPCWSTR cls,LPCWSTR text,DWORD flags,int x,int y,int w,int h,int id) {
    HWND c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|flags,px(x),px(y),px(w),px(h),parent,(HMENU)(INT_PTR)id,NULL,NULL);
    SendMessageW(c,WM_SETFONT,(WPARAM)SendMessageW(search,WM_GETFONT,0,0),TRUE);
    return c;
}

// Each row has a caption, an optional list of choices and a tab before its value.
// Mode 3 reuses the .col editor as a read-only viewer.
int tw_form(const WCHAR *title,const WCHAR *spec,int mode,WCHAR *out,size_t cap) {
    int viewer=mode==3;
    if(viewer) mode=1;
    WCHAR *copy=_wcsdup(spec);
    if (!copy || !cap) { free(copy); return -1; }
    static HBRUSH bg;
    if (!bg) {
        bg=CreateSolidBrush(rgb(0x151f2f));
        WNDCLASSW c={0};
        c.lpfnWndProc=form_proc;
        c.hInstance=GetModuleHandleW(NULL);
        c.lpszClassName=L"TilewoodForm";
        c.hCursor=LoadCursorW(NULL,IDC_ARROW);
        c.hbrBackground=bg;
        RegisterClassW(&c);
    }
    int count=1;
    if (!mode) for(const WCHAR *p=spec;*p;p++) count+=*p=='\n';
    int w=viewer ? 720 : 580;
    int h=mode==1 ? 414 : 108+count*37;
    RECT r;
    GetWindowRect(win,&r);
    HWND dlg=CreateWindowExW(WS_EX_DLGMODALFRAME,L"TilewoodForm",title,
        WS_CAPTION|WS_SYSMENU|WS_POPUP,(r.left+r.right-px(w))/2,(r.top+r.bottom-px(h))/2,px(w),px(h),win,NULL,GetModuleHandleW(NULL),NULL);
    if (!dlg) { free(copy); return -1; }
    HWND inputs[14]={0};
    int choices[14]={0}, n=0;
    WCHAR *state=NULL;
    for(WCHAR *p=mode ? copy : wcstok_s(copy,L"\n",&state);p && n<14;p=mode ? NULL : wcstok_s(NULL,L"\n",&state)) {
        WCHAR *val=wcschr(p,'\t');
        if (!val) break;
        *val++=0;
        WCHAR *choices_text=wcschr(p,'|');
        if(choices_text) *choices_text++=0;
        int y=17+n*37;
        control(dlg,L"STATIC",p,0,18,y+3,mode==1?w-55:207,24,0);
        if (choices_text || mode==2) {
            choices[n]=mode!=2;
            inputs[n]=control(dlg,L"COMBOBOX",L"",WS_TABSTOP|WS_VSCROLL|(mode==2 ? CBS_DROPDOWN|CBS_AUTOHSCROLL : CBS_DROPDOWNLIST),225,y,318,320,100+n);
            WCHAR *cs=NULL;
            for(WCHAR *q=wcstok_s(choices_text,L"|",&cs);q;q=wcstok_s(NULL,L"|",&cs))
                SendMessageW(inputs[n],CB_ADDSTRING,0,(LPARAM)q);
            if (mode==2) {
                DWORD disks=GetLogicalDrives();
                for(int i=0;i<26;i++) if(disks & (1u<<i)) {
                    WCHAR drive[]={L'A'+i,L':',L'\\',0};
                    SendMessageW(inputs[n],CB_ADDSTRING,0,(LPARAM)drive);
                }
                SetWindowTextW(inputs[n],val);
                COMBOBOXINFO info={.cbSize=sizeof info};
                if(GetComboBoxInfo(inputs[n],&info)) SHAutoComplete(info.hwndItem,SHACF_FILESYS_DIRS);
            } else SendMessageW(inputs[n],CB_SETCURSEL,_wtoi(val),0);
        } else {
            inputs[n]=control(dlg,L"EDIT",val,WS_TABSTOP|WS_BORDER|(viewer ? ES_READONLY : 0)|(mode==1 ? ES_MULTILINE|ES_WANTRETURN|WS_VSCROLL|ES_AUTOVSCROLL : ES_AUTOHSCROLL),
                mode==1?18:225,mode==1?47:y,mode==1?w-55:318,mode==1?256:25,100+n);
            if(!viewer) SendMessageW(inputs[n],EM_SETLIMITTEXT,mode==1?30000:1024,0);
        }
        n++;
    }
    if(viewer) control(dlg,L"BUTTON",russian ? L"Закрыть" : L"Close",WS_TABSTOP|BS_DEFPUSHBUTTON,w-152,h-87,115,32,IDCANCEL);
    else {
        control(dlg,L"BUTTON",(russian ? L"Применить" : L"Apply"),WS_TABSTOP|BS_DEFPUSHBUTTON,302,h-87,116,32,IDOK);
        control(dlg,L"BUTTON",(russian ? L"Отмена" : L"Cancel"),WS_TABSTOP,428,h-87,115,32,IDCANCEL);
    }
    answer=0;
    EnableWindow(win,FALSE);
    ShowWindow(dlg,SW_SHOW);
    SetFocus(inputs[0]);
    MSG m;
    while (!answer && !closed && GetMessageW(&m,NULL,0,0)>0) {
        if(m.message==WM_KEYDOWN && m.wParam==VK_ESCAPE) { answer=IDCANCEL; break; }
        if(m.message==WM_KEYDOWN && m.wParam==VK_RETURN && mode!=1) { answer=IDOK; break; }
        if(!IsDialogMessageW(dlg,&m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    int len=0;
    if(!viewer && answer==IDOK && n==count) {
        for(int i=0;i<n;i++) {
            if ((size_t)len+GetWindowTextLengthW(inputs[i])+16>=cap) {len=-1; break;}
            if (i) out[len++]=L'\n';
            if (choices[i]) len+=swprintf(out+len,cap-len,L"%d",(int)SendMessageW(inputs[i],CB_GETCURSEL,0,0));
            else len+=GetWindowTextW(inputs[i],out+len,(int)cap-len);
        }
    } else len=-1;
    EnableWindow(win,TRUE);
    DestroyWindow(dlg);
    SetActiveWindow(win);
    free(copy);
    return len;
}

int tw_file(int save,const WCHAR *ext,WCHAR *out,size_t cap) {
    WCHAR mask[120]={0};
    swprintf(mask,50,L"*.%ls",ext);
    wcscpy_s(mask+wcslen(mask)+1,60,mask);
    OPENFILENAMEW f={.lStructSize=sizeof f,.hwndOwner=win,.lpstrFilter=mask,.lpstrFile=out,
        .nMaxFile=(DWORD)cap,.lpstrDefExt=ext,.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|
            (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST)};
    return (save ? GetSaveFileNameW(&f) : GetOpenFileNameW(&f)) ? (int)wcslen(out) : 0;
}

void tw_info(const WCHAR *text) { MessageBoxW(win,text,L"Tilewood",MB_OK|MB_ICONINFORMATION); }

int tw_color(unsigned initial) {
    static COLORREF samples[16];
    CHOOSECOLORW c={.lStructSize=sizeof c,.hwndOwner=win,.rgbResult=rgb(initial),
        .lpCustColors=samples,.Flags=CC_RGBINIT|CC_FULLOPEN};
    return ChooseColorW(&c) ? (int)rgb(c.rgbResult) : -1;
}

// Each record is a drive type, a UTF-16 length and the exact root path.
int tw_drives(WCHAR *out,size_t cap) {
    DWORD mask=GetLogicalDrives();
    size_t n=0;
    WCHAR path[]=L"A:\\";
    for(;mask && n+5<=cap;mask>>=1,path[0]++) {
        if(!(mask&1)) continue;
        out[n++]=(WCHAR)GetDriveTypeW(path);
        out[n++]=3;
        memcpy(out+n,path,3*sizeof(WCHAR));
        n+=3;
    }
    return (int)n;
}

uint64_t tw_capacity(const WCHAR *path,uint64_t *avail) {
    ULARGE_INTEGER full={0},free_bytes={0};
    if(!GetDiskFreeSpaceExW(path,&free_bytes,&full,NULL)) return 0;
    *avail=free_bytes.QuadPart;
    return full.QuadPart;
}

uint64_t tw_date(const WCHAR *s,int end) {
    SYSTEMTIME st={0};
    int y,m,d,h=0,min=0,sec=0;
    if(swscanf(s,L"%d-%d-%d %d:%d:%d",&y,&m,&d,&h,&min,&sec)>=3 && y>=1601 && y<=9999) {
        st.wYear=y; st.wMonth=m; st.wDay=d; st.wHour=h; st.wMinute=min; st.wSecond=sec;
    } else {
        DATE date;
        if(FAILED(VarDateFromStr((WCHAR *)s,LOCALE_USER_DEFAULT,0,&date)) || !VariantTimeToSystemTime(date,&st)) return 0;
    }
    if(end) { st.wHour=23; st.wMinute=59; st.wSecond=59; st.wMilliseconds=999; }
    SYSTEMTIME utc;
    FILETIME ft;
    uint64_t tick=0;
    if(!TzSpecificLocalTimeToSystemTime(NULL,&st,&utc) || !SystemTimeToFileTime(&utc,&ft)) return 0;
    memcpy(&tick,&ft,8);
    return tick+(end?9999:0);
}

int tw_time(uint64_t tick,WCHAR *out,size_t cap) {
    FILETIME ft;
    SYSTEMTIME st,utc;
    memcpy(&ft,&tick,8);
    if(!tick || !FileTimeToSystemTime(&ft,&utc) || !SystemTimeToTzSpecificLocalTime(NULL,&utc,&st)) return 0;
    return swprintf(out,cap,L"%04u-%02u-%02u %02u:%02u:%02u",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
}

int tw_print(void) {
    PRINTDLGW p={.lStructSize=sizeof p,.hwndOwner=win,.Flags=PD_RETURNDC|PD_NOSELECTION|PD_NOPAGENUMS};
    if(!PrintDlgW(&p)) return 0;
    DOCINFOW doc={.cbSize=sizeof doc,.lpszDocName=L"Tilewood"};
    int ok=StartDocW(p.hDC,&doc)>0;
    if(ok) {
        double scale=min((double)GetDeviceCaps(p.hDC,HORZRES)/(splitter-30),(double)GetDeviceCaps(p.hDC,VERTRES)/(height-234));
        ok=StartPage(p.hDC)>0 && StretchBlt(p.hDC,0,0,(int)((splitter-30)*scale),(int)((height-234)*scale),
            frame,22,136,splitter-30,height-234,SRCCOPY) && EndPage(p.hDC)>0;
        if(ok) ok=EndDoc(p.hDC)>0; else AbortDoc(p.hDC);
    }
    DeleteDC(p.hDC);
    if(p.hDevMode) GlobalFree(p.hDevMode);
    if(p.hDevNames) GlobalFree(p.hDevNames);
    return ok ? 1 : -1;
}

int tw_action(int action,const WCHAR *path,uint64_t modified,uint64_t bytes) {
    WCHAR full[32768];
    DWORD n=GetFullPathNameW(path,32768,full,NULL);
    if(!n || n>=32768) return -1;
    WIN32_FILE_ATTRIBUTE_DATA data;
    if(!GetFileAttributesExW(full,GetFileExInfoStandard,&data)) return -1;
    if(action==1 || action==2) {
        SHELLEXECUTEINFOW op={.cbSize=sizeof op,.hwnd=win,.fMask=SEE_MASK_INVOKEIDLIST|SEE_MASK_FLAG_NO_UI,
            .lpVerb=action==1 ? L"open" : L"properties",.lpFile=full,.nShow=SW_SHOWNORMAL};
        return ShellExecuteExW(&op) ? 1 : -1;
    }
    if(action!=3 || n>=MAX_PATH || full[1]!=L':' || GetDriveTypeW((WCHAR[]){full[0],L':',L'\\',0})!=DRIVE_FIXED)
        return -1;
    if(MessageBoxW(win,full,(russian ? L"Переместить файл в корзину?" : L"Move this file to the Recycle Bin?"),MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES) return 0;
    if(!GetFileAttributesExW(full,GetFileExInfoStandard,&data) ||
        (data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
        memcmp(&modified,&data.ftLastWriteTime,8) ||
        bytes!=(((uint64_t)data.nFileSizeHigh<<32)|data.nFileSizeLow)) return -1;
    IShellItem *item=NULL;
    IFileOperation *op=NULL;
    BOOL aborted=TRUE;
    HRESULT hr=SHCreateItemFromParsingName(full,NULL,&IID_IShellItem,(void**)&item);
    if(SUCCEEDED(hr)) hr=CoCreateInstance(&CLSID_FileOperation,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOperation,(void**)&op);
    if(SUCCEEDED(hr)) hr=IFileOperation_SetOwnerWindow(op,win);
    if(SUCCEEDED(hr)) hr=IFileOperation_SetOperationFlags(op,FOFX_RECYCLEONDELETE|FOF_ALLOWUNDO|FOF_WANTNUKEWARNING|FOF_FILESONLY);
    if(SUCCEEDED(hr)) hr=IFileOperation_DeleteItem(op,item,NULL);
    if(SUCCEEDED(hr)) hr=IFileOperation_PerformOperations(op);
    if(SUCCEEDED(hr)) hr=IFileOperation_GetAnyOperationsAborted(op,&aborted);
    if(item) IShellItem_Release(item);
    if(op) IFileOperation_Release(op);
    return FAILED(hr) ? -1 : !aborted;
}
