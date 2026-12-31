// Queried only after a sustained hover. Never open the memory files themselves.
#include <pdh.h>
#include <psapi.h>
#include <powrprof.h>

enum { PAGE_FILE=1, HIBER_FILE, SWAP_FILE };
enum { USAGE_READY=WM_APP+81, USAGE_TIMER=43 };
typedef struct {
    ULONGLONG sampled, allocated, current, peak, commit_peak;
    int pending, has_disk, has_usage, hiber_type;
} FileUsage;

static FileUsage usage_cache[26][3];
static SRWLOCK usage_lock=SRWLOCK_INIT;
static int tip_kind,tip_drive,windows_drive=-1;

static int drive_index(WCHAR letter){
    if(letter>=L'a' && letter<=L'z')letter-=L'a'-L'A';
    return letter>=L'A' && letter<=L'Z'?letter-L'A':-1;
}

static void page_usage(FileUsage *u,WCHAR letter){
    PDH_HQUERY query=NULL;
    PDH_HCOUNTER current=NULL,peak=NULL;
    PDH_RAW_COUNTER a,b;
    WCHAR counter[96];
    if(PdhOpenQueryW(NULL,0,&query)!=ERROR_SUCCESS)return;
    // Use the NT instance name for this file, never the machine-wide _Total.
    swprintf(counter,96,L"\\Paging File(\\??\\%lc:\\pagefile.sys)\\%% Usage",letter);
    PDH_STATUS result=PdhAddEnglishCounterW(query,counter,0,&current);
    wcscat_s(counter,96,L" Peak");
    if(result==ERROR_SUCCESS && PdhAddEnglishCounterW(query,counter,0,&peak)==ERROR_SUCCESS &&
       PdhCollectQueryData(query)==ERROR_SUCCESS &&
       PdhGetRawCounterValue(current,NULL,&a)==ERROR_SUCCESS && a.CStatus<=1 &&
       PdhGetRawCounterValue(peak,NULL,&b)==ERROR_SUCCESS && b.CStatus<=1 &&
       a.SecondValue>0 && a.SecondValue==b.SecondValue && a.FirstValue>=0 && b.FirstValue>=a.FirstValue){
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        u->current=(ULONGLONG)a.FirstValue*info.dwPageSize;
        u->peak=(ULONGLONG)b.FirstValue*info.dwPageSize;
        u->has_usage=1;
    }
    PdhCloseQuery(query);
    PERFORMANCE_INFORMATION mem={0};
    if(GetPerformanceInfo(&mem,sizeof mem))u->commit_peak=mem.CommitPeak*mem.PageSize;
}

static DWORD WINAPI measure_usage(void *arg){
    int key=(int)(INT_PTR)arg,drive=key/3,index=key%3;
    const char *names[]={"pagefile.sys","hiberfil.sys","swapfile.sys"};
    WCHAR root[]=L"A:\\";
    root[0]+=drive;
    FileUsage u={0};
    if(GetDriveTypeW(root)==DRIVE_FIXED){
        // Directory metadata also works when the kernel holds an exclusive handle.
        uintptr_t dir=tw_metadata(root);
        if(dir){
            char name[1024];
            uint64_t fields[7];
            int n;
            while((n=tw_meta_next(dir,name,sizeof name,fields,7))>0){
                if(n==(int)strlen(names[index]) && !_strnicmp(name,names[index],n)){
                    u.allocated=fields[0];
                    u.has_disk=1;
                    break;
                }
            }
            tw_meta_end(dir);
        }
        if(index+1==PAGE_FILE)page_usage(&u,root[0]);
        if(index+1==HIBER_FILE){
            SYSTEM_POWER_CAPABILITIES power={0};
            if(GetPwrCapabilities(&power) && power.HiberFilePresent)u.hiber_type=power.HiberFileType;
        }
    }
    u.sampled=GetTickCount64();
    AcquireSRWLockExclusive(&usage_lock);
    usage_cache[drive][index]=u;
    ReleaseSRWLockExclusive(&usage_lock);
    PostMessageW(win,USAGE_READY,key,0);
    return 0;
}

static void request_usage(void){
    if(!show_tip || !tip_kind || busy)return;
    int key=tip_drive*3+tip_kind-1;
    FileUsage *u=&usage_cache[tip_drive][tip_kind-1];
    AcquireSRWLockExclusive(&usage_lock);
    if(!u->pending && (!u->sampled || GetTickCount64()-u->sampled>=4000)){
        u->pending=1;
        if(!QueueUserWorkItem(measure_usage,(void*)(INT_PTR)key,WT_EXECUTEDEFAULT)){
            *u=(FileUsage){.sampled=GetTickCount64()};
        }
    }
    ReleaseSRWLockExclusive(&usage_lock);
}

static void usage_size(WCHAR out[40],ULONGLONG bytes){
    if(bytes>0 && bytes<(1ULL<<20)){
        wcscpy_s(out,40,russian?L"<1 МиБ":L"<1 MiB");
    }else if(bytes<(1ULL<<30)){
        swprintf(out,40,russian?L"%llu МиБ":L"%llu MiB",bytes>>20);
    }else{
        ULONGLONG n=((bytes>>10)*100+(1ULL<<19))>>20;
        swprintf(out,40,russian?L"%llu,%02llu ГиБ":L"%llu.%02llu GiB",n/100,n%100);
    }
}

static void draw_usage(HDC dc,int x,int y,int w,unsigned ink,unsigned accent,unsigned muted){
    AcquireSRWLockShared(&usage_lock);
    FileUsage u=usage_cache[tip_drive][tip_kind-1];
    ReleaseSRWLockShared(&usage_lock);
    WCHAR disk[40],current[40],peak[40],stats[128],extra[128],amount[100];
    usage_size(disk,u.allocated);
    swprintf(amount,100,u.has_disk?(russian?L"На диске  %ls":L"On disk  %ls"):
        (russian?L"Размер на карте  %ls":L"Scanned  %ls"),u.has_disk?disk:tip_detail);
    label(dc,x,y,122,22,tip_name,ink,33);
    label(dc,x+122,y,w-122,22,amount,accent,39);
    const WCHAR *role,*advice;
    const WCHAR *line=russian?L"Нет данных об использовании":L"Usage unavailable";
    const WCHAR *note=NULL;
    if(tip_kind==PAGE_FILE){
        role=russian?L"Файл подкачки Windows":L"Windows paging file";
        if(u.has_usage){
            usage_size(current,u.current);
            usage_size(peak,u.peak);
            swprintf(stats,128,russian?L"Сейчас  %ls      Пик  %ls":L"In use  %ls      Peak  %ls",current,peak);
            line=stats;
        }
        if(u.commit_peak){
            usage_size(peak,u.commit_peak);
            swprintf(extra,128,russian?L"Пик выделенной памяти  %ls":L"Peak system commit  %ls",peak);
            note=extra;
        }
        advice=russian?L"Пусть Windows выбирает размер. Не удаляйте файл. Для очистки проверьте «Память» → «Временные файлы».":
            L"Let Windows manage the size. Do not delete this file. Review temporary files in Storage settings instead.";
    }else if(tip_kind==HIBER_FILE){
        role=russian?L"Гибернация и быстрый запуск":L"Hibernation and Fast Startup";
        if(u.hiber_type==HIBERFILE_TYPE_FULL){
            line=russian?L"Полный файл гибернации":L"Full hibernation file";
            advice=russian?L"Команда от администратора уменьшит файл. Быстрый запуск сохранится, но гибернация и гибридный сон отключатся.":
                L"If you only need Fast Startup, run this as administrator. It disables hibernation and hybrid sleep.";
            note=L"powercfg /h /type reduced";
        }else{
            if(u.hiber_type==HIBERFILE_TYPE_REDUCED)line=russian?L"Файл уже уменьшен для быстрого запуска":L"Already reduced to Fast Startup only";
            else line=russian?L"Режим файла неизвестен":L"File mode unavailable";
            advice=russian?L"Не удаляйте файл вручную. Режим можно проверить командой powercfg /a. Для очистки проверьте временные файлы.":
                L"Do not delete this file. Check the mode with powercfg /a. Review temporary files in Storage settings.";
        }
    }else{
        role=russian?L"Подкачка данных приложений":L"Windows app swapping";
        advice=russian?L"Не удаляйте файл и не отключайте подкачку. Проверьте временные файлы в разделе «Система» → «Память».":
            L"Do not delete this file or disable paging. In Settings → System → Storage, review temporary files.";
    }
    label(dc,x,y+23,w,20,role,muted,32);
    label(dc,x,y+47,w,21,u.sampled?line:(russian?L"Проверка…":L"Checking…"),accent,32);
    if(note)label(dc,x,y+69,w,20,note,ink,tip_kind==PAGE_FILE?35:33);
    RECT r={x,y+(note?95:76),x+w,tip.bottom-6};
    SelectObject(dc,fonts[0]);
    SetTextColor(dc,rgb(muted));
    DrawTextW(dc,advice,-1,&r,DT_WORDBREAK|DT_NOPREFIX);
}
