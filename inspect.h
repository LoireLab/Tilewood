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
