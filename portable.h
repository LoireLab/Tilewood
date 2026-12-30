// Optional local state. No installer, registry profile or background service.
#include <winioctl.h>
#include <wincodec.h>
#include <commctrl.h>
static WCHAR data_dir[32768];
static DWORD ui_thread;
static ITaskbarList3 *taskbar;
static volatile LONG64 scanned_files,scanned_bytes;
static ULONGLONG started;
static int resize_width,resize_height,theme_mode,scale_dpi=96;
static WCHAR dropped[32768];

int tw_data(WCHAR *out,size_t cap) {
    if(GetEnvironmentVariableW(L"TILEWOOD_EPHEMERAL",NULL,0)) return 0;
    DWORD n=GetModuleFileNameW(NULL,data_dir,32768);
    if(!n || n>=32740) return 0;
    WCHAR *slash=wcsrchr(data_dir,L'\\');
    if(!slash) return 0;
    wcscpy_s(slash,32768-(slash-data_dir),L"\\Tilewood.data");
    DWORD attrs=GetFileAttributesW(data_dir);
    if(attrs!=INVALID_FILE_ATTRIBUTES && ((attrs&FILE_ATTRIBUTE_REPARSE_POINT) || !(attrs&FILE_ATTRIBUTE_DIRECTORY))) return 0;
    if(wcslen(data_dir)>=cap) return 0;
    wcscpy_s(out,cap,data_dir);
    return (int)wcslen(out);
}

int tw_copy(const WCHAR *text) {
    SIZE_T size=(wcslen(text)+1)*sizeof(WCHAR);
    HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE,size);
    if(!h) return 0;
    void *ptr=GlobalLock(h);
    if(!ptr){GlobalFree(h);return 0;}
    memcpy(ptr,text,size);
    GlobalUnlock(h);
    if(!OpenClipboard(win)){GlobalFree(h);return 0;}
    int ok=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,h)!=NULL;
    CloseClipboard();
    if(!ok) GlobalFree(h);
    return ok;
}

int tw_drop(WCHAR *out,size_t cap) {
    if(!*dropped || wcslen(dropped)>=cap) return 0;
    wcscpy_s(out,cap,dropped);
    dropped[0]=0;
    return (int)wcslen(out);
}

int tw_png(const WCHAR *path,const uint32_t *pixels,size_t n,int w,int h) {
    if(w<=0 || h<=0 || n!=(size_t)w*h || n>UINT_MAX/4) return 0;
    WCHAR tmp[32768];
    if(wcslen(path)>32600) return 0;
    swprintf(tmp,32768,L"%ls.%lu.tmp",path,GetCurrentProcessId());
    HANDLE file=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE) return 0;
    CloseHandle(file);
    IWICImagingFactory *factory=NULL;
    IWICBitmapEncoder *encoder=NULL;
    IWICBitmapFrameEncode *dest=NULL;
    IWICStream *stream=NULL;
    WICPixelFormatGUID fmt=GUID_WICPixelFormat32bppBGR;
    HRESULT hr=CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,&IID_IWICImagingFactory,(void**)&factory);
    if(SUCCEEDED(hr)) hr=IWICImagingFactory_CreateStream(factory,&stream);
    if(SUCCEEDED(hr)) hr=IWICStream_InitializeFromFilename(stream,tmp,GENERIC_WRITE);
    if(SUCCEEDED(hr)) hr=IWICImagingFactory_CreateEncoder(factory,&GUID_ContainerFormatPng,NULL,&encoder);
    if(SUCCEEDED(hr)) hr=IWICBitmapEncoder_Initialize(encoder,(IStream*)stream,WICBitmapEncoderNoCache);
    if(SUCCEEDED(hr)) hr=IWICBitmapEncoder_CreateNewFrame(encoder,&dest,NULL);
    if(SUCCEEDED(hr)) hr=IWICBitmapFrameEncode_Initialize(dest,NULL);
    if(SUCCEEDED(hr)) hr=IWICBitmapFrameEncode_SetSize(dest,w,h);
    if(SUCCEEDED(hr)) hr=IWICBitmapFrameEncode_SetPixelFormat(dest,&fmt);
    if(SUCCEEDED(hr) && IsEqualGUID(&fmt,&GUID_WICPixelFormat32bppBGR))
        hr=IWICBitmapFrameEncode_WritePixels(dest,h,w*4,(UINT)n*4,(BYTE*)pixels);
    else if(SUCCEEDED(hr) && IsEqualGUID(&fmt,&GUID_WICPixelFormat24bppBGR)) {
        BYTE *line=malloc((size_t)w*3);
        if(!line) hr=E_OUTOFMEMORY;
        for(int y=0;SUCCEEDED(hr) && y<h;y++){
            for(int x=0;x<w;x++) memcpy(line+3*x,pixels+(size_t)y*w+x,3);
            hr=IWICBitmapFrameEncode_WritePixels(dest,1,w*3,w*3,line);
        }
        free(line);
    } else hr=E_FAIL;
    if(SUCCEEDED(hr)) hr=IWICBitmapFrameEncode_Commit(dest);
    if(SUCCEEDED(hr)) hr=IWICBitmapEncoder_Commit(encoder);
    if(dest) IWICBitmapFrameEncode_Release(dest);
    if(encoder) IWICBitmapEncoder_Release(encoder);
    if(stream) IWICStream_Release(stream);
    if(factory) IWICImagingFactory_Release(factory);
    if(SUCCEEDED(hr) && MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return 1;
    DeleteFileW(tmp);
    return 0;
}

// A single outstanding request watches the active tab. Re-arm before processing.
static HANDLE watched=INVALID_HANDLE_VALUE;
static OVERLAPPED notify;
static DWORD notify_buffer[16384];
static WCHAR dirty[32768];
static int overflow,pending;
static ULONGLONG change_at;
static HANDLE volume=INVALID_HANDLE_VALUE;
static USN_JOURNAL_DATA_V0 journal;

static int arm(void) {
    ResetEvent(notify.hEvent);
    return ReadDirectoryChangesW(watched,notify_buffer,sizeof notify_buffer,TRUE,
        FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_LAST_WRITE,
        NULL,&notify,NULL);
}

static void stop_watch(void) {
    KillTimer(win,42);
    if(watched!=INVALID_HANDLE_VALUE) {
        CancelIoEx(watched,&notify);
        DWORD bytes;
        if(notify.hEvent) GetOverlappedResult(watched,&notify,&bytes,TRUE);
        CloseHandle(watched);
        watched=INVALID_HANDLE_VALUE;
    }
    if(notify.hEvent) CloseHandle(notify.hEvent);
    ZeroMemory(&notify,sizeof notify);
    if(volume!=INVALID_HANDLE_VALUE) CloseHandle(volume);
    volume=INVALID_HANDLE_VALUE;
    pending=overflow=0; change_at=0;
}

int tw_watch(const WCHAR *path) {
    stop_watch();
    if(!*path) return 0;
    watched=CreateFileW(path,FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                        NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,NULL);
    if(watched==INVALID_HANDLE_VALUE) return -1;
    notify.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!notify.hEvent || !arm()){stop_watch();return -1;}
    SetTimer(win,42,350,NULL);
    if(wcslen(path)==3 && path[1]==L':' && path[2]==L'\\' && !path[3]) {
        WCHAR dev[]=L"\\\\.\\C:";
        dev[4]=path[0];
        volume=CreateFileW(dev,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
        if(volume!=INVALID_HANDLE_VALUE) {
            DWORD n;
            if(DeviceIoControl(volume,FSCTL_QUERY_USN_JOURNAL,NULL,0,&journal,sizeof journal,&n,NULL)) return 2;
            CloseHandle(volume);
            volume=INVALID_HANDLE_VALUE;
        }
    }
    return 1;
}

static void changed_path(const WCHAR *name,size_t n) {
    if(n>=32768){ overflow=1;return; }
    while(n && name[n-1]!=L'\\') n--;
    if(n) n--;
    if(!pending) {
        memcpy(dirty,name,n*sizeof *name);
        dirty[n]=0;
        pending=1;
    } else if(wcslen(dirty)!=n || _wcsnicmp(dirty,name,n)) overflow=1;
}

// Recover a missed single-directory file update using a bounded, read-only NTFS journal read.
// A gap, unsupported record or topology change always falls back to a full scan.
static int journal_parent(USN until) {
    READ_USN_JOURNAL_DATA_V0 req={0};
    req.StartUsn=journal.NextUsn;
    req.UsnJournalID=journal.UsnJournalID;
    req.ReasonMask=USN_REASON_DATA_EXTEND|USN_REASON_DATA_TRUNCATION|USN_REASON_DATA_OVERWRITE|
        USN_REASON_FILE_CREATE|USN_REASON_FILE_DELETE|USN_REASON_RENAME_NEW_NAME|USN_REASON_RENAME_OLD_NAME|
        USN_REASON_BASIC_INFO_CHANGE|USN_REASON_HARD_LINK_CHANGE;
    DWORD n=0;
    static ULONGLONG records[8192];
    if(!DeviceIoControl(volume,FSCTL_READ_USN_JOURNAL,&req,sizeof req,records,sizeof records,&n,NULL) ||
       n<sizeof(USN) || (USN)records[0]<until) return 0;
    ULONGLONG parent=0;
    for(DWORD pos=sizeof(USN);pos<n;){
        USN_RECORD_V2 *r=(USN_RECORD_V2*)((BYTE*)records+pos);
        if(n-pos<offsetof(USN_RECORD_V2,FileName) || r->MajorVersion!=2 ||
           r->RecordLength<offsetof(USN_RECORD_V2,FileName) || r->RecordLength>n-pos ||
           r->FileAttributes&FILE_ATTRIBUTE_DIRECTORY || r->Reason&USN_REASON_HARD_LINK_CHANGE ||
           (parent && parent!=r->ParentFileReferenceNumber)) return 0;
        parent=r->ParentFileReferenceNumber;
        pos+=r->RecordLength;
    }
    if(!parent) return 1;
    FILE_ID_DESCRIPTOR id={.dwSize=sizeof id,.Type=FileIdType};
    id.FileId.QuadPart=parent;
    HANDLE dir=OpenFileById(volume,&id,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            NULL,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT);
    if(dir==INVALID_HANDLE_VALUE) return 0;
    WCHAR path[32768];
    n=GetFinalPathNameByHandleW(dir,path,32768,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    CloseHandle(dir);
    if(n<7 || n>=32768 || wcsncmp(path,L"\\\\?\\",4) || path[5]!=L':' || path[6]!=L'\\') return 0;
    if(pending && _wcsicmp(dirty,path+7)) return 0;
    wcscpy_s(dirty,32768,path+7);
    pending=1;
    return 1;
}

static void check_watch(void) {
    if(watched==INVALID_HANDLE_VALUE) return;
    ULONGLONG now=GetTickCount64();
    if(WaitForSingleObject(notify.hEvent,0)==WAIT_OBJECT_0) {
        DWORD n;
        if(!GetOverlappedResult(watched,&notify,&n,FALSE)||!n) overflow=1;
        else {
            DWORD offset=0;
            do {
                FILE_NOTIFY_INFORMATION *p=(FILE_NOTIFY_INFORMATION*)((BYTE*)notify_buffer+offset);
                changed_path(p->FileName,p->FileNameLength/2);
                if(!p->NextEntryOffset) break;
                offset+=p->NextEntryOffset;
            } while(offset<n);
        }
        if(!arm()){stop_watch();event=72;return;}
        if(!change_at) change_at=now;
    }
    if(volume!=INVALID_HANDLE_VALUE) {
        USN_JOURNAL_DATA_V0 updated;
        DWORD n;
        if(DeviceIoControl(volume,FSCTL_QUERY_USN_JOURNAL,NULL,0,&updated,sizeof updated,&n,NULL)) {
            if(updated.UsnJournalID!=journal.UsnJournalID || updated.FirstUsn>journal.NextUsn ||
               updated.NextUsn<journal.NextUsn) overflow=1;
            else if(updated.NextUsn!=journal.NextUsn && !overflow && !journal_parent(updated.NextUsn)) overflow=1;
            if((overflow||pending) && !change_at) change_at=now;
            journal=updated;
        } else { CloseHandle(volume); volume=INVALID_HANDLE_VALUE;overflow=1;change_at=now; }
    }
    if((pending||overflow) && now-change_at>=900 && !busy) event=71;
}

int tw_change(WCHAR *dest,size_t cap) {
    int n=overflow || !pending || wcslen(dirty)>=cap ? -1 : (int)wcslen(dirty);
    if(n>0) memcpy(dest,dirty,n*sizeof *dirty);
    overflow=pending=0;
    change_at=0;
    return n;
}
