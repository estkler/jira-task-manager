/* Local estimates only. Query the Windows session's idle duration, never input
   contents. No worklog calls or backfill from Jira, sleep or process downtime. */
enum { WEEK_HISTORY=106, WEEK_MAX_ENTRIES=20000, WEEK_IDLE_MINUTES=5 };
typedef struct WeekEntry {
    int day;
    DWORD ms;
    wchar_t key[80],title[192];
} WeekEntry;
typedef struct WeekHeader {
    ULONGLONG scope;
    DWORD version,count,legacy_pause,started; /* Preserve the v1 file layout. */
} WeekHeader;
typedef struct WeekClock {
    WeekHeader header;
    WeekEntry *entries;
    wchar_t path[MAX_PATH];
    BOOL dirty,unreadable,save_error,ambiguous,idle;
    ULONGLONG last_tick,last_write;
    int slot;
} WeekClock;
static WeekClock g_clock={.slot=-1};

static BOOL WeekLoad(WeekClock *clock)
{
    HANDLE f=CreateFileW(clock->path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    DATA_BLOB input={0},plain={0};DWORD n=0;LARGE_INTEGER size;BOOL ok=FALSE;
    if(!GetFileSizeEx(f,&size)||size.QuadPart<=0||size.QuadPart>sizeof(WeekEntry)*WEEK_MAX_ENTRIES+65536)goto out;
    input.cbData=(DWORD)size.QuadPart;input.pbData=malloc(input.cbData);
    if(!input.pbData||!ReadFile(f,input.pbData,input.cbData,&n,NULL)||n!=input.cbData||
       !CryptUnprotectData(&input,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&plain)||plain.cbData<sizeof(WeekHeader))goto out;
    WeekHeader *h=(WeekHeader*)plain.pbData;
    if(h->scope!=clock->header.scope||h->version!=1||h->count>WEEK_MAX_ENTRIES||
       plain.cbData!=sizeof(*h)+h->count*sizeof(WeekEntry))goto out;
    WeekEntry *entries=(WeekEntry*)(h+1);
    for(DWORD i=0;i<h->count;i++)if(!entries[i].key[0]||entries[i].key[79]||entries[i].title[191]||
        entries[i].day<1||entries[i].ms>90000000)goto out;
    if(h->count){
        clock->entries=malloc(h->count*sizeof(*entries));if(!clock->entries)goto out;
        memcpy(clock->entries,entries,h->count*sizeof(*entries));
    }
    clock->header=*h;
    if(clock->header.legacy_pause){
        clock->header.legacy_pause=0;
        clock->dirty=TRUE;
    }
    ok=TRUE;
out:
    if(plain.pbData){SecureZeroMemory(plain.pbData,plain.cbData);LocalFree(plain.pbData);}
    free(input.pbData);CloseHandle(f);return ok;
}
static BOOL WeekSave(WeekClock *clock)
{
    if(clock->unreadable||!clock->path[0])return FALSE;
    DWORD bytes=clock->header.count*sizeof(WeekEntry);
    DATA_BLOB input={sizeof(WeekHeader)+bytes,NULL},sealed={0};
    input.pbData=malloc(input.cbData);if(!input.pbData)return FALSE;
    memcpy(input.pbData,&clock->header,sizeof(WeekHeader));
    if(bytes)memcpy(input.pbData+sizeof(WeekHeader),clock->entries,bytes);
    BOOL ok=CryptProtectData(&input,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&sealed);
    SecureZeroMemory(input.pbData,input.cbData);free(input.pbData);if(!ok)return FALSE;
    wchar_t tmp[MAX_PATH+32];swprintf(tmp,_countof(tmp),L"%ls.%lu.tmp",clock->path,GetCurrentProcessId());
    HANDLE f=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    ok=f!=INVALID_HANDLE_VALUE;
    if(ok){
        DWORD n;ok=WriteFile(f,sealed.pbData,sealed.cbData,&n,NULL)&&n==sealed.cbData&&FlushFileBuffers(f);
        CloseHandle(f);
        if(ok)ok=MoveFileExW(tmp,clock->path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if(!ok)DeleteFileW(tmp);
    }
    LocalFree(sealed.pbData);return ok;
}

static int WeekSlot(WeekClock *clock,int day,const TaskItem *active)
{
    for(int i=(int)clock->header.count-1;i>=0;i--)
        if(clock->entries[i].day==day&&!_wcsicmp(clock->entries[i].key,active->key))return i;
    DWORD count=clock->header.count;
    if(count>=WEEK_MAX_ENTRIES)return -1;
    WeekEntry *entries=realloc(clock->entries,(count+1)*sizeof(*entries));if(!entries)return -1;
    clock->entries=entries;entries[count]=(WeekEntry){.day=day};
    wcsncpy_s(entries[count].key,80,active->key,_TRUNCATE);
    wcsncpy_s(entries[count].title,192,active->summary?active->summary:L"",_TRUNCATE);
    clock->header.count++;return (int)count;
}
static void WeekPrune(WeekClock *clock,int today)
{
    int first=PlanMonday(today)-7*(WEEK_HISTORY-1);
    DWORD kept=0;
    for(DWORD i=0;i<clock->header.count;i++)if(clock->entries[i].day>=first){
        if(i!=kept)clock->entries[kept]=clock->entries[i];
        kept++;
    }
    if(kept!=clock->header.count){clock->header.count=kept;clock->dirty=TRUE;clock->slot=-1;}
}
static void WeekSample(WeekClock *clock,SYSTEMTIME now,ULONGLONG tick,const TaskItem *active)
{
    int day=PlanDay(now),slot=clock->slot;
    ULONGLONG delta=tick-clock->last_tick;clock->last_tick=tick;
    /* Require contiguous observations. A stalled UI, resume or restart
       cannot backfill a long gap. Split a normal tick at local midnight. */
    if(slot>=0&&delta>0&&delta<=5000){
        WeekEntry *entry=&clock->entries[slot];
        DWORD after=0;
        if(entry->day+1==day){
            DWORD since=((now.wHour*60+now.wMinute)*60+now.wSecond)*1000+now.wMilliseconds;
            after=min(since,(DWORD)delta);
        }else if(entry->day!=day)delta=0;
        entry->ms=min(90000000u,entry->ms+(DWORD)delta-after);
        if(after&&active&&!_wcsicmp(entry->key,active->key)){
            int next=WeekSlot(clock,day,active);
            if(next>=0)clock->entries[next].ms+=after;
        }
        if(delta)clock->dirty=TRUE;
    }
    if((slot>=0&&clock->entries[slot].day!=day)||(slot<0&&active))WeekPrune(clock,day);
    clock->slot=active?WeekSlot(clock,day,active):-1;
    if(active&&clock->slot<0)clock->save_error=TRUE;
}
static const TaskItem *WeekActive(void)
{
    g_clock.ambiguous=FALSE;
    if(g_jira_stale||g_status_sync_warning||g_switch_sync.count||
       g_refresh_presence.locked||g_refresh_presence.suspended)return NULL;
    const TaskItem *active=NULL;
    for(int i=0;i<g_task_count;i++)if(g_tasks[i].assigned_to_me&&g_tasks[i].active){
        if(active){g_clock.ambiguous=TRUE;return NULL;}
        active=&g_tasks[i];
    }
    return active;
}
static void WeekTick(BOOL flush)
{
    if(!g_clock.header.scope||g_clock.unreadable)return;
    SYSTEMTIME now;GetLocalTime(&now);
    ULONGLONG tick=GetTickCount64();int last=g_clock.slot;
    const TaskItem *active=WeekActive();
    BOOL was_idle=g_clock.idle;
    LASTINPUTINFO input={.cbSize=sizeof(input)};
    /* dwTime is a 32-bit uptime stamp. Subtract at that width across wrap. */
    g_clock.idle=active&&GetLastInputInfo(&input)&&
        (DWORD)(GetTickCount()-input.dwTime)>=WEEK_IDLE_MINUTES*60000u;
    WeekSample(&g_clock,now,tick,g_clock.idle?NULL:active);
    if(g_clock.dirty&&(flush||last!=g_clock.slot||tick-g_clock.last_write>=30000)){
        g_clock.last_write=tick;
        g_clock.save_error=!WeekSave(&g_clock);
        g_clock.dirty=g_clock.save_error;
    }
    if(was_idle!=g_clock.idle&&g_week_window)RefreshWeek();
}
static void WeekScope(ULONGLONG hash)
{
    if(g_clock.header.scope==hash)return;
    if(g_clock.dirty&&!g_clock.unreadable)WeekSave(&g_clock);
    free(g_clock.entries);g_clock=(WeekClock){.slot=-1};
    if(hash&&g_settings_path[0]){
        SYSTEMTIME now;GetLocalTime(&now);
        int day=PlanDay(now);
        g_clock.header=(WeekHeader){hash,1,0,0,(DWORD)day};
        int size=swprintf(g_clock.path,MAX_PATH,L"%ls.week-%016llx.bin",g_settings_path,hash);
        g_clock.unreadable=size<1||size>=MAX_PATH||!WeekLoad(&g_clock);
        if(!g_clock.unreadable){
            WeekPrune(&g_clock,day);
            g_clock.last_write=GetTickCount64();
        }
    }
    RefreshWeek();
}
