// Both desktop ports use the same C ABI, timestamps and selection model as Win32.
#include <stdatomic.h>
#include <stdint.h>
#include "../readbar.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#ifdef __linux__
#include <sys/sysmacros.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <limits.h>

typedef uint16_t U;
static char *utf8(const U *s); // malloc-owned
static int output(const char *s,U *out,size_t n);
// Same type/length/path records as Win32. Only probe capacity on the local root.
static size_t add_mount(U *out,size_t cap,size_t pos,const char *path){
    if(!path || path[0]!='/' || pos+3>cap) return pos;
    int n=output(path,out+pos+2,cap-pos-2);
    if(n<=0 || n>UINT16_MAX) return pos;
    out[pos]=!strcmp(path,"/") ? 3 : 0;
    out[pos+1]=(U)n;
    return pos+2+n;
}
static void step(void);
static void title(uint64_t files,uint64_t bytes);

#ifdef __APPLE__
#define MT st_mtimespec
#define AT st_atimespec
#else
#define MT st_mtim
#define AT st_atim
#endif

static uint64_t stamp(struct timespec t){
    if(t.tv_sec < -11644473600LL || t.tv_sec > 253402300799LL) return 0;
    return ((uint64_t)(t.tv_sec+11644473600LL))*10000000+t.tv_nsec/100;
}
uint64_t tw_now(void){
    struct timespec t;
    clock_gettime(CLOCK_REALTIME,&t);
    return stamp(t);
}
int tw_time(uint64_t ticks,U *out,size_t cap){
    if(!ticks || ticks>=2650467744000000000ULL) return 0;
    time_t t=(time_t)(ticks/10000000)-11644473600LL;
    struct tm tm;
    char buf[40];
    if(!localtime_r(&t,&tm) || !strftime(buf,sizeof buf,"%Y-%m-%d %H:%M:%S",&tm)) return 0;
    return output(buf,out,cap);
}
uint64_t tw_date(const U *text,int end){
    char *s=utf8(text);
    int y,m,d,h=0,min=0,sec=0;
    int n=sscanf(s,"%d-%d-%d %d:%d:%d",&y,&m,&d,&h,&min,&sec);
    free(s);
    if(n<3 || y<1601 || y>9999 || m<1 || m>12 || d<1 || d>31) return 0;
    struct tm tm={.tm_year=y-1900,.tm_mon=m-1,.tm_mday=d,.tm_isdst=-1,
        .tm_hour=end?23:h,.tm_min=end?59:min,.tm_sec=end?59:sec};
    time_t t=mktime(&tm);
    if(tm.tm_mday!=d || tm.tm_mon!=m-1) return 0;
    return stamp((struct timespec){t,end?999999900:0});
}

typedef struct {DIR *dir; dev_t device;} Cursor;
uintptr_t tw_start(const char *path,size_t len){
    if(!len || len>=PATH_MAX || memchr(path,0,len)) return 0;
    char name[PATH_MAX];
    memcpy(name,path,len);
    name[len]=0;
    int fd=open(name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0) return 0;
    struct stat st;
    Cursor *c=calloc(1,sizeof *c);
    if(!c || fstat(fd,&st) || !(c->dir=fdopendir(fd))){
        close(fd); free(c); return 0;
    }
    c->device=st.st_dev;
    return (uintptr_t)c;
}
int tw_next(uintptr_t h,char *name,size_t cap,uint64_t *size,int *kind,uint64_t *dates,size_t count){
    Cursor *c=(Cursor*)h;
    struct dirent *e;
    do {
        errno=0;
        e=readdir(c->dir);
        if(!e) return errno?-1:0;
    } while(!strcmp(e->d_name,".") || !strcmp(e->d_name,".."));
    struct stat st;
    size_t len=strlen(e->d_name);
    if(len<=cap)memcpy(name,e->d_name,len);
#ifdef STATX_BTIME
    // A single metadata request gets all timestamps on filesystems with birth time.
    struct statx sx;
    if(len<=cap && count>=3 && !statx(dirfd(c->dir),e->d_name,AT_SYMLINK_NOFOLLOW,STATX_BASIC_STATS|STATX_BTIME,&sx)){
        if((!S_ISREG(sx.stx_mode) && !S_ISDIR(sx.stx_mode)) ||
           makedev(sx.stx_dev_major,sx.stx_dev_minor)!=c->device){*kind=1024;return (int)len;}
        *kind=(S_ISDIR(sx.stx_mode)?16:0)|(name[0]=='.'?2:0);
        *size=S_ISDIR(sx.stx_mode)?0:sx.stx_size;
        dates[0]=sx.stx_mask&STATX_BTIME?stamp((struct timespec){sx.stx_btime.tv_sec,sx.stx_btime.tv_nsec}):0;
        dates[1]=stamp((struct timespec){sx.stx_mtime.tv_sec,sx.stx_mtime.tv_nsec});
        dates[2]=stamp((struct timespec){sx.stx_atime.tv_sec,sx.stx_atime.tv_nsec});
        return (int)len;
    }
#endif
    if(len>cap || count<3){errno=ENAMETOOLONG;return -1;}
    if(fstatat(dirfd(c->dir),e->d_name,&st,AT_SYMLINK_NOFOLLOW)){
        *kind=-errno;
        return (int)len;
    }
    if((!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) || st.st_dev!=c->device){
        *kind=1024;
        return (int)len;
    }
    *kind=(S_ISDIR(st.st_mode)?16:0)|(name[0]=='.'?2:0);
    *size=S_ISDIR(st.st_mode)?0:(uint64_t)st.st_size;
#ifdef __APPLE__
    dates[0]=stamp(st.st_birthtimespec);
#else
    // ctime records metadata changes, not file creation.
    dates[0]=0;
#endif
    dates[1]=stamp(st.MT);dates[2]=stamp(st.AT);
    return (int)len;
}
void tw_close(uintptr_t h){
    Cursor *c=(Cursor*)h;
    closedir(c->dir);
    free(c);
}
uint64_t tw_capacity(const U *path,uint64_t *available){
    char *s=utf8(path);
    struct statvfs fs;
    int rc=statvfs(s,&fs);
    free(s);
    if(rc) return 0;
    *available=fs.f_bavail*fs.f_frsize;
    return fs.f_blocks*fs.f_frsize;
}

static int opened(const U *path,uint64_t size,uint64_t modified,struct stat *st){
    char *s=utf8(path);
    int fd=open(s,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    free(s);
    if(fd<0) return -1;
    if(fstat(fd,st) || !S_ISREG(st->st_mode) || (uint64_t)st->st_size!=size || stamp(st->MT)!=modified){
        close(fd); return -1;
    }
    return fd;
}
int tw_meta(const U *path,uint64_t size,uint64_t modified,uint64_t *out,size_t n){
    struct stat st;
    if(n<5) return 0;
    int fd=opened(path,size,modified,&st);
    if(fd<0) return 0;
    close(fd);
    out[0]=st.st_blocks*512ULL;
    out[1]=st.st_dev;out[2]=st.st_ino;out[3]=0;out[4]=st.st_nlink;
    return 1;
}
int tw_sample(const U *path,uint64_t size,uint64_t modified,uint64_t *result){
    struct stat st;
    int fd=opened(path,size,modified,&st);
    if(fd<0) return 0;
    unsigned char buf[4096];
    uint64_t hash=14695981039346656037ULL;
    size_t len=size<sizeof buf?size:sizeof buf;
    for(int k=0;k<(size>len?2:1);k++){
        if(pread(fd,buf,len,k?size-len:0)!=(ssize_t)len){close(fd);return 0;}
        for(size_t j=0;j<len;j++) hash=(hash^buf[j])*1099511628211ULL;
    }
    close(fd); *result=hash; return 1;
}
static atomic_int cancelled;
int tw_cancelled(void){return cancelled;}
int tw_error(void){return errno;}
int tw_readers(const U *path){
#ifdef __linux__
    char *s=utf8(path);
    struct stat st;
    int readers=0;
    if(stat(s,&st)==0){
        char file[128];
        for(int i=0;i<2;i++){
            snprintf(file,sizeof file,"/sys/dev/block/%u:%u/%squeue/rotational",
                major(st.st_dev),minor(st.st_dev),i?"../":"");
            FILE *f=fopen(file,"r");
            if(f){readers=fgetc(f)=='1'?1:0;fclose(f);break;}
        }
    }
    free(s);
    return readers;
#else
    return 0;
#endif
}
// POSIX uses the existing lstat-based accounting path.
uintptr_t tw_metadata(const U *path){return 0;}
int tw_meta_next(uintptr_t cursor,char *name,size_t cap,uint64_t *out,size_t count){return 0;}
void tw_meta_end(uintptr_t cursor){}
int tw_equal(const U *a,const U *b,uint64_t size,uint64_t ma,uint64_t mb){
    struct stat sa,sb;
    int x=opened(a,size,ma,&sa);
    if(x<0) return -1;
    int y=opened(b,size,mb,&sb);
    if(y<0){close(x);return -1;}
    size_t block=131072;
    unsigned char *buf=malloc(block*2);
    int result=buf?1:-1;
    for(uint64_t pos=0;result==1 && pos<size;pos+=block){
        size_t n=size-pos<block?size-pos:block;
        if(cancelled || pread(x,buf,n,pos)!=(ssize_t)n || pread(y,buf+block,n,pos)!=(ssize_t)n) result=-1;
        else if(memcmp(buf,buf+block,n)) result=0;
    }
    if(fstat(x,&sa)||fstat(y,&sb)||stamp(sa.MT)!=ma||stamp(sb.MT)!=mb) result=-1;
    free(buf);close(x);close(y);
    return result;
}

typedef struct { int id,x,y,w,h; } Hit;
static Hit hits[512],tile_outline,ancestors[128];
static int nhits,npath,mark,hover,focus,splitter,dragging,status_inset;
static int width=1180,height=760,closed,busy,event,mx,my,ctrl,light;
static char *status,*dropped;
static unsigned dir_color=0xffd676,file_color=0xffffff;
static pthread_t owner;
static atomic_uint_fast64_t processed,amount,progress_total;
void tw_total(uint64_t total){progress_total=total;}
static uint64_t last_title;
static void record_event(int e){
    if(e==0){closed=1;cancelled=1;}
    else if(busy==1)preview_action(e,mx,my);
    else if(!busy && (!event || event==4 || event==73 || event>=10000)) event=e;
}
static Hit hit_at(int x,int y){
    for(int i=0;i<nhits;i++){
        Hit h=hits[i];
        if(x>=h.x && x<h.x+h.w && y>=h.y && y<h.y+h.h) return h;
    }
    return (Hit){0};
}
static void pointer(int x,int y,int kind,int control){
    if(busy){
        if(busy==1 && kind==2){ Hit h=hit_at(x,y);preview_action(h.id?h.id:2,x,y); }
        return;
    }
    mx=x;my=y;ctrl=control;
    if(kind==0){ if(dragging){dragging=0;record_event(74);} return; }
    if(kind==2 && splitter<width-14 && abs(mx-splitter)<=6 && my>=136 && my<height-98){dragging=1;return;}
    if(dragging) return;
    Hit h=hit_at(x,y);
    if(kind==4){
        if(hover!=h.id){hover=h.id;record_event(h.id?10000+h.id:73);}
        else if(!h.id) record_event(4);
    } else if(!h.id) record_event(kind);
    else record_event((kind==11?20000:kind==3?30000:0)+h.id);
}
void tw_hit(int id,int x,int y,int w,int h,const U *name){
    if((id==122 || id==123) && width-x>status_inset)status_inset=width-x;
    if(nhits<512) hits[nhits++]=(Hit){id,x,y,w,h};
}
void tw_mark(int id){ mark=id; }
int tw_ctrl(void){return ctrl;}
void tw_dimensions(int *w,int *h){*w=width;*h=height;}
int tw_drop(U *out,size_t n){
    if(!dropped) return 0;
    int k=output(dropped,out,n);
    free(dropped);dropped=NULL;
    return k;
}
void tw_path(int x,int y,int w,int h,unsigned dc,unsigned fc){
    dir_color=dc;file_color=fc;
    if(w>0 && h>0 && npath<128) ancestors[npath++]=(Hit){0,x,y,w,h};
}
static unsigned surface(unsigned c){
    if(c&0x1000000) return c&0xffffff;
    if(!light) return c;
    switch(c){
        case 0x0e1521:return 0xf0f4f8;
        case 0x151f2f:case 0x0b1220:return 0xffffff;
        case 0x26354a:case 0x202d40:return 0xe3ebf3;
        case 0xffb477:return 0xad400d;
        case 0x63e1c4:case 0x8be9d4:return 0x006858;
        case 0x0b2528:return 0xffffff;
        case 0xb6c9e0:case 0x99b1ce:case 0xb2c7dd:return 0x435974;
        case 0xe4edf9:case 0xe2ebfb:case 0xf1f6ff:case 0xf5f8ff:case 0xf3f7ff:
        case 0xf2f6ff:case 0xe9f5ff:case 0xeaf3ff:case 0xbed1e6:return 0x182941;
    }
    return c;
}
static int shortcut(int letter){
    switch(letter){
        case 'l':return 13;case 'p':return 14;case 's':return 15;case 'o':return 9;
        case 'c':return 76;case 't':return 78;case 'w':return 77;
    }
    return 0;
}
static void progress_title(void){
    uint64_t now=tw_now();
    if(now>last_title+800000){last_title=now;title(processed,amount);}
}
int tw_progress(uint64_t files,uint64_t bytes){
    processed=files;amount=bytes;
    if(busy && pthread_equal(owner,pthread_self()) && tw_now()>last_title+800000){step();progress_title();}
    return cancelled;
}
void tw_pump(void){
    if(busy){step();progress_title();}
    usleep(500);
}
void tw_wake(void){}
void tw_busy(int value){
    busy=value;preview_id=0;progress_total=0;cancelled=closed;processed=amount=0;last_title=0;
    title(0,0);
}
static void start_frame(int *w,int *h){
    nhits=npath=status_inset=0;
    tile_outline=(Hit){0};
    free(status);status=NULL;
    *w=width;*h=height;
}
static int selected(int id){return id && (id==hover || id==mark || id==focus);}
