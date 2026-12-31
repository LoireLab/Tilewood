// Match names and timestamps against the logical scan. These directory records
// are for accounting only. Content checks and shell operations reopen the file.
typedef struct {
    HANDLE dir;
    uint64_t volume;
    BYTE block[65536]; // FILE_ID_EXTD_DIR_INFO requires 8-byte alignment.
    DWORD offset;
} Metadata;

uintptr_t tw_metadata(const WCHAR *path) {
    HANDLE h=CreateFileW(path,FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE) return 0;
    FILE_ID_INFO id;
    Metadata *m=NULL;
    if(GetFileInformationByHandleEx(h,FileIdInfo,&id,sizeof id)) m=malloc(sizeof *m);
    if(!m){CloseHandle(h);return 0;}
    m->dir=h;
    m->volume=id.VolumeSerialNumber;
    m->offset=sizeof m->block;
    return (uintptr_t)m;
}
void tw_meta_end(uintptr_t cursor) {
    Metadata *m=(Metadata*)cursor;
    CloseHandle(m->dir);
    free(m);
}
int tw_meta_next(uintptr_t cursor,char *name,size_t cap,uint64_t *out,size_t count) {
    Metadata *m=(Metadata*)cursor;
    while(count>=7 && !cancel_scan){
        if(m->offset==sizeof m->block){
            if(!GetFileInformationByHandleEx(m->dir,FileIdExtdDirectoryInfo,m->block,sizeof m->block)) return 0;
            m->offset=0;
        }
        DWORD left=sizeof m->block-m->offset;
        if(left<offsetof(FILE_ID_EXTD_DIR_INFO,FileName))return 0;
        FILE_ID_EXTD_DIR_INFO *e=(void*)(m->block+m->offset);
        DWORD next=e->NextEntryOffset;
        if(next && (next>left || next%8 || next<offsetof(FILE_ID_EXTD_DIR_INFO,FileName))) return 0;
        if((e->FileNameLength&1) || e->FileNameLength>(next?next:left)-offsetof(FILE_ID_EXTD_DIR_INFO,FileName)) return 0;
        m->offset=next ? m->offset+next : sizeof m->block;
        if(e->FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_OFFLINE)) continue;
        // Same WIM exception as the logical scan, for directory metadata only.
        if((e->FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && e->ReparsePointTag!=0x80000008u) continue;
        if(e->AllocationSize.QuadPart<0 || e->EndOfFile.QuadPart<0) continue;
        out[0]=e->AllocationSize.QuadPart;
        out[1]=m->volume;
        memcpy(out+2,&e->FileId,16);
        if(!(out[2]|out[3]))continue;
        out[4]=e->EndOfFile.QuadPart;
        out[5]=e->LastWriteTime.QuadPart;
        out[6]=e->CreationTime.QuadPart;
        int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,e->FileName,e->FileNameLength/2,name,(int)cap,NULL,NULL);
        if(n>0)return n;
    }
    return 0;
}

// Expensive metadata and file reads are used only by explicitly requested analyses.
static uint64_t ticks(FILETIME t) {
    return ((uint64_t)t.dwHighDateTime<<32)|t.dwLowDateTime;
}

uint64_t tw_now(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return ticks(ft);
}

static HANDLE inspect_handle(const WCHAR *path,DWORD access,uint64_t size,uint64_t modified) {
    HANDLE f=CreateFileW(path,access,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if(f==INVALID_HANDLE_VALUE) return f;
    BY_HANDLE_FILE_INFORMATION i;
    if(!GetFileInformationByHandle(f,&i) || i.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE) ||
       (((uint64_t)i.nFileSizeHigh<<32)|i.nFileSizeLow)!=size || ticks(i.ftLastWriteTime)!=modified) {
        CloseHandle(f);
        return INVALID_HANDLE_VALUE;
    }
    return f;
}

int tw_meta(const WCHAR *path,uint64_t size,uint64_t modified,uint64_t *out,size_t length) {
    if(length<5) return 0;
    HANDLE f=inspect_handle(path,FILE_READ_ATTRIBUTES,size,modified);
    if(f==INVALID_HANDLE_VALUE) return 0;
    FILE_STANDARD_INFO st;
    FILE_ID_INFO id;
    int ok=GetFileInformationByHandleEx(f,FileStandardInfo,&st,sizeof st) &&
           GetFileInformationByHandleEx(f,FileIdInfo,&id,sizeof id);
    if(ok) {
        out[0]=st.AllocationSize.QuadPart;
        out[1]=id.VolumeSerialNumber;
        memcpy(&out[2],&id.FileId,16);
        out[4]=st.NumberOfLinks;
    }
    CloseHandle(f);
    return ok;
}

// Two small samples reject most same-length pairs. No sample ever confirms equality.
int tw_sample(const WCHAR *path,uint64_t size,uint64_t modified,uint64_t *out) {
    HANDLE f=inspect_handle(path,GENERIC_READ,size,modified);
    if(f==INVALID_HANDLE_VALUE) return 0;
    unsigned char buf[4096];
    uint64_t sum=14695981039346656037ULL;
    int ok=1;
    for(int i=0;i<(size>sizeof buf?2:1);i++) {
        LARGE_INTEGER pos;
        pos.QuadPart=i?size-sizeof buf:0;
        DWORD n=0,len=(DWORD)min(sizeof buf,size);
        if(!SetFilePointerEx(f,pos,NULL,FILE_BEGIN)||!ReadFile(f,buf,len,&n,NULL)||n!=len) { ok=0; break; }
        for(DWORD j=0;j<n;j++) sum=(sum^buf[j])*1099511628211ULL;
    }
    *out=sum;
    CloseHandle(f);
    return ok;
}

int tw_equal(const WCHAR *a,const WCHAR *b,uint64_t size,uint64_t ma,uint64_t mb) {
    HANDLE x=inspect_handle(a,GENERIC_READ,size,ma);
    if(x==INVALID_HANDLE_VALUE) return -1;
    HANDLE y=inspect_handle(b,GENERIC_READ,size,mb);
    if(y==INVALID_HANDLE_VALUE) { CloseHandle(x); return -1; }
    const DWORD block=262144;
    BYTE *buf=malloc(2*block);
    int result=buf?1:-1;
    for(uint64_t pos=0;result==1 && pos<size;pos+=block) {
        DWORD n=0,m=0,k=(DWORD)min(size-pos,block);
        if(cancel_scan || !ReadFile(x,buf,k,&n,NULL)||!ReadFile(y,buf+block,k,&m,NULL)||n!=k||m!=k)
            result=-1;
        else if(memcmp(buf,buf+block,k)) result=0;
    }
    free(buf); CloseHandle(y); CloseHandle(x);
    return result;
}
