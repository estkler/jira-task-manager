#include <windows.h>
static DWORD fixture_idle_ms;
static BOOL WINAPI WeekInputFixture(PLASTINPUTINFO input)
{
    input->dwTime=GetTickCount()-fixture_idle_ms;return TRUE;
}
#define GetLastInputInfo WeekInputFixture
#define main LegacyTimerMain
#include "timer_row_input_test.c"
#undef main
static void week_click(int id){SendDlgItemMessageW(g_week_window,id,BM_CLICK,0,0);}
static void week_pick(int offset){menu_result=offset+1;week_click(WEEK_DATES);menu_result=0;}
static ULONGLONG local_noon(SYSTEMTIME dt)
{
    SYSTEMTIME utc;FILETIME ft;dt.wHour=12;
    assert(TzSpecificLocalTimeToSystemTime(NULL,&dt,&utc)&&SystemTimeToFileTime(&utc,&ft));
    return ((ULONGLONG)ft.dwHighDateTime<<32)|ft.dwLowDateTime;
}
static BOOL incomplete;
static BOOL history_response(JiraConnection *c,const wchar_t *method,const wchar_t *path,const char *body,char **out,size_t *len)
{
    assert(!wcscmp(method,L"GET")&&!body&&wcsstr(path,L"expand=changelog"));
    const char *json="{\"issues\":[{\"id\":\"777\",\"fields\":{\"created\":\"2026-10-25T10:00:00Z\",\"updated\":\"2026-10-29T12:00:00Z\","
        "\"status\":{\"id\":\"3\",\"name\":\"In Progress\"}},\"changelog\":{\"total\":3,\"histories\":["
        "{\"id\":\"15\",\"created\":\"2026-10-29T12:00:00.972Z\",\"items\":[{\"field\":\"status\",\"from\":\"4\",\"to\":\"3\",\"fromString\":\"On Hold\",\"toString\":\"In Progress\"}]},"
        "{\"id\":\"12\",\"created\":\"2026-10-27T11:00:00+0100\",\"items\":[{\"field\":\"status\",\"from\":\"1\",\"to\":\"3\",\"fromString\":\"To Do\",\"toString\":\"In Progress\"}]},"
        "{\"id\":\"13\",\"created\":\"2026-10-27T12:00:00Z\",\"items\":[{\"field\":\"status\",\"from\":\"3\",\"to\":\"4\",\"fromString\":\"In Progress\",\"toString\":\"On Hold\"}]}]}}]}";
    *out=_strdup(json);*len=strlen(json);if(incomplete)strstr(*out,"total\":3")[7]='4';return TRUE;
}
static void check_completion_date(void)
{
    JiraConnection c={.send=history_response};
    JiraWorkHistory h={.id=L"777",.status=L"3",.updated=L"2026-10-29T12:00:00Z"};
    incomplete=TRUE;assert(JiraReadWorkHistory(&c,&h,1)&&!h.complete&&!h.entered);
    incomplete=FALSE;assert(JiraReadWorkHistory(&c,&h,1)&&h.complete);
    ULONGLONG start=NativeCommentUtcTime(L"2026-10-27T10:00:00Z"),hour=36000000000ULL;
    assert(h.entered==start+50*hour+9720000);
    wchar_t duration[32];WeekDuration(5000000000ULL,duration);assert(!wcscmp(duration,L"1388:53:20"));
    g_russian=TRUE;
    WeekShare(1,10000,duration);assert(!wcscmp(duration,L"<0,1%"));
    WeekShare(1,2,duration);assert(!wcscmp(duration,L"50%"));
    WeekShare(0,0,duration);assert(!wcscmp(duration,L"0%"));
    WeekShare(9999,10000,duration);assert(!wcscmp(duration,L">99,9%"));
}
static void check_history_order(void)
{
    /* The In Progress task has moved from snapshot position 1 to display position 0. */
    JiraItem items[2]={{.key=L"ART-11",.id=L"100",.assigned_to_me=TRUE},
                       {.key=L"ART-10",.id=L"101",.assigned_to_me=TRUE}};
    g_snapshot.items=items;g_snapshot.count=2;
    g_tasks[0].snapshot_index=1;g_tasks[1].snapshot_index=0;
    g_work_cache=calloc(2,sizeof(*g_work_cache));g_work_size=2;g_work_scope=g_clock.header.scope;
    ULONGLONG noon=local_noon(input_local),hour=36000000000ULL;
    for(int i=0;i<2;i++){
        JiraWorkHistory *h=&g_work_cache[i];
        wcscpy(h->id,items[i].id);h->complete=TRUE;h->index=i;h->entered=noon+(i+1)*hour;
    }
    assert(WeekHistory(0)==g_work_cache+1&&WeekHistory(1)==g_work_cache);
    RefreshWeek();assert(g_week.count==2&&g_week.rows[0].ms==10800000&&!wcscmp(g_week.rows[0].key,L"ART-10"));
    assert(g_week.rows[1].ms==900000&&!wcscmp(g_week.rows[1].key,L"ART-20"));
    g_tasks[0].snapshot_index=0;assert(!WeekHistory(0));
    WeekClearHistory();g_snapshot.items=NULL;g_snapshot.count=0;RefreshWeek();
}
static void check_week_scroll(HWND w)
{
    TaskItem *saved=g_tasks;int count=g_task_count;
    g_task_count=300;g_tasks=calloc(g_task_count,sizeof(*g_tasks));assert(g_tasks);
    wchar_t keys[300][16];
    for(int i=0;i<g_task_count;i++){
        g_tasks[i]=saved[1];swprintf(keys[i],16,L"ART-%04d",i);g_tasks[i].key=keys[i];
    }
    RefreshWeek();assert(g_week.count==300);
    SetWindowPos(w,NULL,0,0,Wk(780),Wk(510),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    HWND list=g_week.list;ShowWindow(w,SW_SHOWNOACTIVATE);UpdateWindow(list);
    UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    LARGE_INTEGER start,end,freq;QueryPerformanceFrequency(&freq);QueryPerformanceCounter(&start);
    for(int i=0;i<12;i++){
        SendMessageW(list,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);UpdateWindow(list);
    }
    QueryPerformanceCounter(&end);
    int top=(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    printf("12 wheel ticks: %d rows, %.2f ms (Windows lines %u)\n",top,1000.0*(end.QuadPart-start.QuadPart)/freq.QuadPart,lines);
    fflush(stdout);if(lines==3)assert(top==60);
    SendMessageW(list,LB_SETTOPINDEX,0,0);
    g_week.wheel_remainder=0;
    for(int i=0;i<8;i++)WeekWheel(-15,3);
    assert(SendMessageW(list,LB_GETTOPINDEX,0,0)==5);
    WeekWheel(WHEEL_DELTA,3);assert(!SendMessageW(list,LB_GETTOPINDEX,0,0));
    WeekWheel(-WHEEL_DELTA,0);assert(!SendMessageW(list,LB_GETTOPINDEX,0,0));
    WeekWheel(-WHEEL_DELTA,WHEEL_PAGESCROLL);assert(SendMessageW(list,LB_GETTOPINDEX,0,0)>0);
    SetWindowTextW(g_week.search,L" art-0235 ");
    assert(g_week.count==1&&!wcscmp(g_week.rows[0].key,L"ART-0235")&&!SendMessageW(list,LB_GETTOPINDEX,0,0));
    SetWindowTextW(g_week.search,L"Not found");assert(!g_week.count&&!IsWindowEnabled(GetDlgItem(w,WEEK_COPY)));
    WeekCancel();assert(g_week.count==300&&g_week_window==w);
    ShowWindow(w,SW_HIDE);
    free(g_tasks);g_tasks=saved;g_task_count=count;RefreshWeek();
}
int main(void)
{
    check_completion_date();
    WeekView rates={.first=PlanIso(L"2024-01-03"),.last=PlanIso(L"2024-04-04"),.today=PlanIso(L"2024-04-02")};
    WeekRateBounds(&rates);
    assert(rates.annual.weekly.periods==13&&rates.annual.weekly.from==PlanIso(L"2024-01-01")&&rates.annual.weekly.until==PlanIso(L"2024-04-01"));
    assert(rates.annual.monthly.periods==3&&rates.annual.monthly.from==PlanIso(L"2024-01-01")&&rates.annual.monthly.until==PlanIso(L"2024-04-01"));
    WeekRateAdd(&rates.annual.monthly,PlanIso(L"2024-01-31"),FALSE);WeekRateAdd(&rates.annual.monthly,PlanIso(L"2024-02-29"),FALSE);
    WeekRateAdd(&rates.annual.monthly,PlanIso(L"2024-04-01"),FALSE);
    wchar_t avg[32];WeekRateText(rates.annual.monthly,avg);assert(!wcscmp(avg,L"0,7"));
    rates.today=PlanIso(L"2024-01-05");WeekRateBounds(&rates);assert(!rates.annual.weekly.periods&&!rates.annual.monthly.periods);
    WeekView test={.period=SUMMARY_MONTH};
    SummaryDates(&test,PlanDate(PlanIso(L"2028-02-29")));
    assert(test.first==PlanIso(L"2028-02-01")&&test.last==PlanIso(L"2028-02-29"));
    test.period=SUMMARY_SIX;
    SYSTEMTIME end=PlanDate(PlanIso(L"2028-08-31"));
    SummaryDates(&test,end);
    assert(test.first==PlanIso(L"2028-03-01")&&test.last==PlanIso(L"2028-08-31"));
    test.summary_back=1;SummaryDates(&test,end);
    assert(test.first==PlanIso(L"2027-09-01")&&test.last==PlanIso(L"2028-02-29"));
    for(int id=SUMMARY_WEEK;id<=SUMMARY_YEAR;id++){
        if(id==SUMMARY_CUSTOM)continue;
        int next=0;
        for(int page=0;page<16;page++){
            test.period=id;test.summary_back=page;SummaryDates(&test,end);
            assert(WeekOffset(id,end,test.first)==page);
            assert(WeekOffset(id,end,min(PlanDay(end),test.last))==page);
            assert(test.first<=test.last&&(!page||test.last+1==next));next=test.first;
        }
    }
    TaskItem tasks[]={
        {.key=L"ART-10",.summary=L"Winter campaign",.assigned_to_me=TRUE,.active=TRUE,.status=1},
        {.key=L"ART-11",.summary=L"Final renders",.assigned_to_me=TRUE,.status=2},
        {.key=L"ART-12",.summary=L"Outgoing",.reported_by_me=TRUE,.status=2},
        {.key=L"ART-13",.summary=L"Canceled artwork",.assigned_to_me=TRUE,.status=3},
        {.key=L"ART-14",.summary=L"Older artwork",.assigned_to_me=TRUE,.status=2},
        {.key=L"ART-15",.summary=L"Undated",.assigned_to_me=TRUE,.status=2},
        {.key=L"ART-16",.summary=L"Motion test",.assigned_to_me=TRUE,.status=4}
    };
    g_tasks=tasks;g_task_count=_countof(tasks);g_status_count=5;
    wcscpy(g_status_names[1],L"In Progress");wcscpy(g_status_names[2],L"Done");
    wcscpy(g_status_names[3],L"Canceled");wcscpy(g_status_names[4],L"In Review");
    g_status_categories[2]=g_status_categories[3]=2;g_status_categories[1]=g_status_categories[4]=1;
    g_jira_stale=FALSE;
    int today=PlanDay(input_local);
    for(int i=0;i<g_task_count;i++)tasks[i].created_utc=local_noon(PlanDate(today-14));
    for(int i=1;i<=3;i++)tasks[i].resolved_utc=local_noon(input_local);
    tasks[4].resolved_utc=local_noon(PlanDate(today-7));
    assert(WeekActive()==tasks);
    tasks[6].active=TRUE;assert(!WeekActive()&&g_clock.ambiguous);tasks[6].active=FALSE;
    g_refresh_presence.locked=TRUE;assert(!WeekActive());g_refresh_presence.locked=FALSE;
    g_refresh_presence.suspended=TRUE;assert(!WeekActive());g_refresh_presence.suspended=FALSE;
    g_jira_stale=TRUE;assert(!WeekActive());g_jira_stale=FALSE;
    /* Idle transition must not backfill the gap. */
    g_clock.header.scope=42;g_clock.last_write=GetTickCount64();
    fixture_idle_ms=2*60000;WeekTick(FALSE);assert(!g_clock.idle&&g_clock.slot==0);
    fixture_idle_ms=5*60000;WeekTick(FALSE);assert(g_clock.idle&&g_clock.slot<0);
    DWORD elapsed=g_clock.entries[0].ms;g_clock.last_tick-=1000;
    WeekTick(FALSE);assert(g_clock.entries[0].ms==elapsed);
    fixture_idle_ms=0;WeekTick(FALSE);assert(!g_clock.idle&&g_clock.slot==0&&g_clock.entries[0].ms==elapsed);
    free(g_clock.entries);g_clock=(WeekClock){.slot=-1};
    WeekClock clock={.slot=-1};
    WeekSample(&clock,input_local,100,tasks);WeekSample(&clock,input_local,1100,tasks+1);
    WeekSample(&clock,input_local,2100,NULL);WeekSample(&clock,input_local,8100,tasks);
    WeekSample(&clock,input_local,99999,tasks);
    assert(clock.entries[0].ms==1000&&clock.entries[1].ms==1000);
    SYSTEMTIME next=PlanDate(today+1);next.wMilliseconds=250;
    WeekSample(&clock,next,100999,tasks);
    assert(clock.entries[0].ms==1750&&clock.entries[2].ms==250);
    WeekPrune(&clock,today+370);assert(clock.header.count==3);
    WeekPrune(&clock,today+800);assert(!clock.header.count&&clock.slot==-1);free(clock.entries);

    g_instance=GetModuleHandleW(NULL);g_dpi=96;g_density=1;g_russian=TRUE;
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_WIN95_CLASSES};InitCommonControlsEx(&common);
    wchar_t dir[MAX_PATH],path[MAX_PATH];GetTempPathW(MAX_PATH,dir);GetTempFileNameW(dir,L"wkx",0,g_settings_path);
    WNDCLASSW cls={.lpfnWndProc=InputProcedure,.hInstance=g_instance,.lpszClassName=L"WeekMainFixture"};RegisterClassW(&cls);
    g_window=CreateWindowW(cls.lpszClassName,L"",WS_POPUP,30000,30000,740,550,NULL,NULL,g_instance,NULL);assert(g_window);
    WeekScope(42);wcscpy(path,g_clock.path);
    g_clock.entries=calloc(3,sizeof(WeekEntry));g_clock.header.count=3;
    g_clock.entries[0]=(WeekEntry){today,7200000,L"ART-10",L"Old title"};
    g_clock.entries[1]=(WeekEntry){today-1,3600000,L"ART-10",L"Old title"};
    g_clock.entries[2]=(WeekEntry){today-1,900000,L"ART-20",L"Removed"};
    g_clock.dirty=TRUE;WeekTick(TRUE);assert(!g_clock.save_error);
    cls.lpszClassName=L"Tasklet.Week";cls.lpfnWndProc=WeekProc;RegisterClassW(&cls);
    HWND w=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,30000,30000,750,460,NULL,NULL,g_instance,NULL);
    assert(w&&w==g_week_window&&g_week.overview&&g_week.annual.done==2&&g_week.annual.canceled==1);
    assert(g_week.annual.start_month==10&&!g_week.peak&&!g_week.low);
    assert(IsWindowEnabled(GetDlgItem(w,YEAR_JAN+9))&&!IsWindowEnabled(GetDlgItem(w,YEAR_JAN+8)));
    week_click(WEEK_ISSUES);
    assert(w&&w==g_week_window&&g_week.mode==STAT_CLOSED&&g_week.count==2&&g_week.done==2);
    JiraItem fixtureItems[4]={{.key=L"ART-11"},{.key=L"ART-10"},{.key=L"ART-13"},{.key=L"ART-14"}};
    JiraReporter reporters[]={{L"Alex Reporter",L"k:1"},{L"Other Name",L"k:2"},{L"Alex Reporter",L"k:3"},{L"Alex Reporter",L"k:1"}};
    g_snapshot.items=fixtureItems;g_snapshot.reporters=reporters;g_snapshot.count=4;
    tasks[1].snapshot_index=0;tasks[0].snapshot_index=1;tasks[3].snapshot_index=2;tasks[4].snapshot_index=3;
    week_click(WEEK_SUM);assert(g_week.leaders[0].count==2);
    week_click(YEAR_CANCELED);
    assert(g_week.leaders[0].count==1&&!wcscmp(g_week.leaders[0].person.id,L"k:3"));
    week_click(YEAR_BOTH);week_click(YEAR_JAN+9);
    assert(g_week.month==10&&WeekMonthValue(10)==3&&g_week.leaders[1].count==1);
    week_click(YEAR_SHOW);
    assert(!g_week.overview&&g_week.mode==STAT_PAIR&&g_week.period==SUMMARY_MONTH&&g_week.count==3);
    week_click(WEEK_SUM);week_click(YEAR_RESET);week_click(YEAR_DONE);week_click(WEEK_ISSUES);
    menu_result=STAT_CLOSED+1;week_click(WEEK_STATUS);menu_result=0;
    week_click(SUMMARY_WEEK);
    week_click(WEEK_REPORTERS);
    assert(WeekGroups()&&g_week.count==2&&g_week.completed==1&&g_week.canceled==1);
    assert(g_week.rows[0].completed==1&&g_week.rows[1].canceled==1);
    week_click(SUMMARY_YEAR);
    assert(g_week.count==2&&g_week.task_count==3&&g_week.rows[0].completed==2);
    wchar_t *grouped=WeekReport();assert(grouped&&wcsstr(grouped,L"Alex Reporter · Done 2 · Canceled 0")&&!wcsstr(grouped,L"ART-11"));free(grouped);
    SendMessageW(g_week.list,WM_MOUSEMOVE,0,MAKELPARAM(Wk(55),Wk(10)));
    assert(wcsstr(WeekRowTip(),L"Доля Done 100% (2 из 2)"));
    SendMessageW(g_week.list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(Wk(55),Wk(10)));
    assert(!WeekGroups()&&g_week.drilled&&g_week.count==2&&!wcscmp(g_week.rows[0].key,L"ART-11")&&!wcscmp(g_week.rows[1].key,L"ART-14"));
    WeekCancel();assert(WeekGroups()&&!g_week.drilled);
    menu_result=STAT_ALL+1;week_click(WEEK_STATUS);menu_result=0;
    assert(g_week.other==2&&g_week.count==4&&!g_week.rows[3].reporter.id[0]);
    menu_result=STAT_CANCELED+1;week_click(WEEK_STATUS);menu_result=0;
    assert(g_week.count==1&&g_week.canceled==1&&!g_week.completed&&g_week.annual.done==2);
    grouped=WeekReport();assert(grouped&&wcsstr(grouped,L"Доля Canceled 100% (1 из 1)"));free(grouped);
    menu_result=STAT_CLOSED+1;week_click(WEEK_STATUS);menu_result=0;
    reporters[2]=reporters[0];
    week_click(SUMMARY_WEEK);
    assert(g_week.count==1&&g_week.rows[0].completed==1&&g_week.rows[0].canceled==1);
    SetWindowTextW(g_week.search,L"final");
    assert(g_week.count==1&&!g_week.rows[0].canceled&&g_week.annual.canceled==1);
    week_click(WEEK_TIME);assert(!WeekGroups());
    week_click(WEEK_ISSUES);assert(WeekGroups());
    week_click(WEEK_TASKS);reporters[2]=(JiraReporter){0};
    SetWindowTextW(g_week.search,L"REPorter");
    assert(g_week.count==1&&!wcscmp(g_week.rows[0].key,L"ART-11")&&!wcscmp(g_week.rows[0].reporter.display,L"Alex Reporter"));
    wchar_t *by=WeekReport();assert(by&&wcsstr(by,L"Alex Reporter")&&!wcsstr(by,L"Other Name"));free(by);
    SendMessageW(g_week.list,WM_MOUSEMOVE,0,MAKELPARAM(12,10));
    assert(wcsstr(WeekRowTip(),L"Alex Reporter")&&wcsstr(WeekRowTip(),L"Final renders"));
    g_snapshot.items=NULL;g_snapshot.reporters=NULL;g_snapshot.count=0;
    week_click(IDC_CLEAR_SEARCH);
    week_click(WEEK_TIME);assert(g_week.mode==STAT_ALL&&g_week.count==2);
    week_click(WEEK_ISSUES);assert(g_week.mode==STAT_CLOSED&&g_week.count==2);
    menu_result=STAT_ALL+1;week_click(WEEK_STATUS);menu_result=0;
    assert(g_week.count==4&&g_week.done==2&&g_week.annual.canceled==1&&g_week.unknown==1);
    assert(WeekMetricIncomplete(WEEK_METRIC_DONE)&&!WeekMetricIncomplete(WEEK_METRIC_CANCELED)&&WeekMetricIncomplete(WEEK_METRIC_BOTH));
    assert(wcsstr(WeekMetricsText(WEEK_METRIC_DONE),L"не хватает дат")&&wcsstr(WeekMetricsText(WEEK_METRIC_CANCELED),L"Полные недели"));
    tasks[5].status=3;RefreshWeek();
    assert(!WeekMetricIncomplete(WEEK_METRIC_DONE)&&WeekMetricIncomplete(WEEK_METRIC_CANCELED)&&WeekMetricIncomplete(WEEK_METRIC_BOTH));
    wchar_t *partial=WeekReport();
    assert(partial&&wcsstr(partial,L"Done 2 · в среднем за неделю <0,1")&&wcsstr(partial,L"Canceled 1 · в среднем за неделю —"));
    free(partial);tasks[5].status=2;RefreshWeek();
    wchar_t *text=WeekReport();assert(text&&wcsstr(text,L"ART-11")&&wcsstr(text,L"In Review")&&!wcsstr(text,L"ART-12")&&wcsstr(text,L"ART-13"));free(text);
    assert(g_week.rows[0].created==today-14&&g_week.rows[0].day==today&&!g_week.rows[2].day);
    assert(SendMessageW(g_week.list,LB_GETITEMHEIGHT,0,0)==Wk(28));
    check_week_scroll(w);
    assert(WeekMetricValue(WEEK_METRIC_BOTH,g_week.annual.done,g_week.annual.canceled)==3);
    wcscpy(g_status_names[2],L"Closed");RefreshWeek();
    assert(!WeekMetricIncomplete(WEEK_METRIC_BOTH));
    text=WeekReport();assert(wcsstr(text,L"Done + Canceled 1 ·")&&wcsstr(text,L"Другие закрытые 2"));free(text);
    assert(!g_week.annual.weekly.completed&&!g_week.annual.monthly.completed);
    wcscpy(g_status_names[2],L"Done");RefreshWeek();
    WeekYear year=g_week.annual;
    assert(year.year==2026&&year.done==2&&year.canceled==1&&year.weekly.completed==1);
    SetWindowTextW(g_week.search,L"FINal");assert(g_week.count==1&&g_week.done==1&&g_week.annual.canceled==1);
    text=WeekReport();assert(wcsstr(text,L"ART-11")&&!wcsstr(text,L"ART-13")&&wcsstr(text,L"FINal")&&wcsstr(text,L"Итоги за 2026 год")&&wcsstr(text,L"Done + Canceled 3 ·"));free(text);
    week_click(IDC_CLEAR_SEARCH);assert(g_week.count==4&&!g_week.query[0]);
    assert(GetDlgItem(w,WEEK_STATUS)&&!GetDlgItem(w,7205)&&!GetDlgItem(w,7206));
    menu_result=STAT_CANCELED+1;week_click(WEEK_STATUS);assert(g_week.count==1&&g_week.annual.canceled==1);
    assert(!memcmp(&year,&g_week.annual,sizeof(year))&&WeekCanceled(tasks+3)&&!wcscmp(g_week.rows[0].key,L"ART-13"));
    menu_result=STAT_DONE+1;week_click(WEEK_STATUS);assert(g_week.count==1&&g_week.annual.canceled==1);
    menu_result=STAT_NO_CANCEL+1;week_click(WEEK_STATUS);assert(g_week.count==3&&g_week.annual.canceled==1);
    menu_result=STAT_CLOSED+1;week_click(WEEK_STATUS);assert(g_week.count==2&&g_week.annual.canceled==1);
    for(int theme=0;theme<2;theme++){
        g_dark=theme;RefreshWeek();
        COLORREF fill,ink;StatusColors(tasks[3].status,&fill,&ink);
        assert(g_week.count==2&&g_week.rows[0].completed&&g_week.rows[1].canceled);
        for(int i=0;i<2;i++)assert(g_week.rows[i].fill==fill&&g_week.rows[i].ink==ink);
        assert(WeekDoneBar()!=WeekCanceledBar()&&GetGValue(WeekCanceledBar())>GetBValue(WeekCanceledBar()));
    }
    g_dark=FALSE;
    menu_result=STAT_ALL+1;week_click(WEEK_STATUS);
    week_pick(1);assert(g_week.count==1&&!wcscmp(g_week.rows[0].key,L"ART-14"));
    week_pick(0);
    week_click(SUMMARY_MONTH);assert(g_week.done==3&&g_week.count==5);
    assert(WeekSavedPeriod()==SUMMARY_MONTH);
    assert(g_week.first==PlanIso(L"2026-10-01")&&g_week.last==PlanIso(L"2026-10-31"));
    week_click(SUMMARY_SIX);
    assert(g_week.first==PlanIso(L"2026-04-30")&&g_week.last==today);
    week_click(SUMMARY_CUSTOM);
    RECT from,to;
    GetWindowRect(GetDlgItem(w,WEEK_FROM),&from);GetWindowRect(GetDlgItem(w,WEEK_TO),&to);
    assert(from.top==to.top&&from.bottom==to.bottom&&from.right-from.left==to.right-to.left&&to.left-from.right==Wk(22));
    SYSTEMTIME pick=PlanDate(today);SendDlgItemMessageW(w,WEEK_FROM,DTM_SETSYSTEMTIME,GDT_VALID,(LPARAM)&pick);
    SYSTEMTIME actual={0};assert(SendDlgItemMessageW(w,WEEK_FROM,DTM_GETSYSTEMTIME,0,(LPARAM)&actual)==GDT_VALID&&PlanDay(actual)==today);
    NMDATETIMECHANGE change={.nmhdr={GetDlgItem(w,WEEK_FROM),WEEK_FROM,DTN_DATETIMECHANGE},.dwFlags=GDT_VALID,.st=actual};
    SendMessageW(w,WM_NOTIFY,WEEK_FROM,(LPARAM)&change);
    assert(g_week.first==today&&g_week.last==today&&g_week.done==2);
    WeekChangeDate(WEEK_TO,today-1);assert(g_week.first==today-1&&g_week.last==today-1&&!g_week.count);
    assert(!memcmp(&year,&g_week.annual,sizeof(year)));
    WeekChangeDate(WEEK_FROM,PlanIso(L"2025-10-30"));WeekChangeDate(WEEK_TO,today);
    assert(g_week.first==PlanIso(L"2025-10-30")&&g_week.last==today);
    tasks[4].resolved_utc=local_noon(PlanDate(g_week.first));RefreshWeek();
    assert(g_week.done==3);
    text=WeekReport();assert(text&&wcsstr(text,L"Свой период")&&wcsstr(text,L"30.10.2025 – 29.10.2026"));free(text);
    week_click(SUMMARY_YEAR);
    assert(g_week.annual.weekly.periods>0&&!g_week.annual.weekly.completed&&g_week.annual.monthly.periods==9&&!g_week.annual.monthly.completed);
    tasks[5].resolved_utc=tasks[3].resolved_utc=local_noon(PlanDate(PlanIso(L"2026-03-20")));
    RefreshWeek();assert(g_week.annual.monthly.completed==1&&g_week.annual.weekly.completed==1&&g_week.annual.canceled==1);
    assert(WeekFooter()==14&&IsWindow(g_week.metrics_tip));
    assert(g_week.annual.weekly.canceled==1&&g_week.annual.monthly.canceled==1);
    week_click(WEEK_SUM);
    assert(g_week.annual.start_month==1&&g_week.peak==3&&g_week.low==1);
    assert(WeekMonthValue(3)==1&&WeekMonthValue(10)==1&&WeekMonthValue(1)==0);
    wchar_t extreme[128];
    YearExtremeText(g_week.low,extreme);assert(wcsstr(extreme,L"8 месяцев · 0"));
    g_week.annual.months[4][0]=1;g_week.annual.months[9][0]=15;
    WeekMonthExtremes();YearExtremeText(g_week.peak,extreme);
    assert(!wcscmp(extreme,L"Мар, Май · 1")&&g_week.ceiling==15);
    week_click(YEAR_JAN+2);week_click(YEAR_BOTH);assert(WeekMonthValue(3)==2);
    week_click(YEAR_SHOW);
    assert(g_week.first==PlanIso(L"2026-03-01")&&g_week.last==PlanIso(L"2026-03-31"));
    assert(g_week.count==2&&g_week.canceled==1&&g_week.completed==1);
    week_click(SUMMARY_YEAR);menu_result=STAT_ALL+1;week_click(WEEK_STATUS);menu_result=0;
    week_click(WEEK_SUM);week_click(YEAR_DONE);week_click(YEAR_RESET);
    RECT client;GetClientRect(w,&client);
    RECT metric=WeekMetricRect(client,0);
    TTHITTESTINFOW hit={.hwnd=w,.pt={metric.left+3,metric.top+3}};
    hit.ti.cbSize=sizeof(hit.ti)-sizeof(void*);
    assert(SendMessageW(g_week.metrics_tip,TTM_HITTESTW,0,(LPARAM)&hit)&&hit.ti.uId==1);
    WeekYear actual_year=g_week.annual;
    int saved_today=g_week.today;
    g_week.today=PlanIso(L"2026-12-24");WeekRateBounds(&g_week);
    g_week.annual.done=36;g_week.annual.canceled=11;
    g_week.annual.weekly.completed=34;g_week.annual.monthly.completed=32;
    g_week.annual.weekly.canceled=g_week.annual.monthly.canceled=11;
    WeekRateText(WeekMetricRate((WeekRate){.periods=3,.completed=1,.canceled=1},WEEK_METRIC_BOTH),avg);
    assert(!wcscmp(avg,L"0,7"));
    WeekYear sample_year=g_week.annual;
    week_click(WEEK_ISSUES);g_week.annual=sample_year;
    text=WeekReport();assert(text&&wcsstr(text,L"Done + Canceled 47 · в среднем за неделю 0,9 · за месяц 3,9"));free(text);
    week_click(WEEK_SUM);g_week.annual=sample_year;g_week.today=PlanIso(L"2026-12-24");
    wchar_t tip[512]={0};
    hit.ti.lpszText=tip;
    SendMessageW(g_week.metrics_tip,TTM_GETTEXTW,_countof(tip),(LPARAM)&hit.ti);
    assert(wcsstr(tip,L"34 задачи ÷ 50 недель ≈ 0,7")&&wcsstr(tip,L"32 задачи ÷ 11 месяцев ≈ 2,9")&&wcsstr(tip,L"Done за 2026 год — 36"));
    assert(wcsstr(tip,L"Полные недели · 05.01–20.12")&&wcsstr(tip,L"Полные месяцы · 01.01–30.11"));
    for(int row=1;row<WEEK_METRIC_ROWS;row++){
        hit.pt.x=WeekMetricRect(client,row).left+3;
        assert(SendMessageW(g_week.metrics_tip,TTM_HITTESTW,0,(LPARAM)&hit)&&hit.ti.uId==row+1);
        hit.ti.lpszText=tip;SendMessageW(g_week.metrics_tip,TTM_GETTEXTW,_countof(tip),(LPARAM)&hit.ti);
        assert(wcsstr(tip,row==1?L"Canceled за 2026 год — 11":L"Done + Canceled за 2026 год — 47"));
        assert(wcsstr(tip,row==1?L"11 задач ÷ 50 недель ≈ 0,2":L"45 задач ÷ 50 недель = 0,9"));
    }
    g_russian=FALSE;assert(wcsstr(WeekMetricsText(WEEK_METRIC_DONE),L"34 tasks ÷ 50 weeks ≈ 0.7")&&wcsstr(WeekMetricsText(WEEK_METRIC_DONE),L"Full months · 01.01–30.11"));g_russian=TRUE;
    g_week.annual.monthly=(WeekRate){0};assert(wcsstr(WeekMetricsText(WEEK_METRIC_DONE),L"Ещё нет полных месяцев"));
    g_week.today=saved_today;g_week.annual=actual_year;
    week_click(WEEK_ISSUES);
    tasks[5].resolved_utc=0;tasks[3].resolved_utc=local_noon(input_local);RefreshWeek();
    assert(g_week.first==PlanIso(L"2026-01-01")&&g_week.last==PlanIso(L"2026-12-31")&&g_week.done==2);
    week_pick(1);assert(g_week.done==1&&g_week.count==1&&g_week.first==PlanIso(L"2025-01-01"));
    text=WeekReport();assert(text&&wcsstr(text,L"ART-14")&&!wcsstr(text,L"In Progress")&&wcsstr(text,L"31.12.2025")&&wcsstr(text,L"Итоги за 2026 год")&&wcsstr(text,L"Done + Canceled 2 ·"));free(text);
    week_click(WEEK_TIME);assert(g_week.count==2&&g_week.total==11700000);
    assert(WeekFooter()==66&&!SendMessageW(g_week.metrics_tip,TTM_HITTESTW,0,(LPARAM)&hit));
    check_history_order();
    WeekGrid compact=WeekColumns((RECT){0,0,Wk(780),0}),wide=WeekColumns((RECT){0,0,Wk(1100),0});
    assert(g_week.title_width>0&&compact.created==wide.created&&wide.value>compact.value);
    assert(compact.created-compact.title>=g_week.title_width+Wk(6)&&compact.created-compact.title<=Wk(170));
    int measured=g_week.title_width;g_week.title_width=Wk(1000);
    WeekGrid limited=WeekColumns((RECT){0,0,Wk(580),0});assert(limited.value-limited.status>=Wk(110));
    g_week.title_width=measured;
    week_click(WEEK_ISSUES);assert(g_week.period==SUMMARY_YEAR&&g_week.summary_back==1);
    week_pick(0);assert(g_week.done==2&&g_week.count==4);
    week_click(WEEK_TIME);
    text=WeekReport();assert(wcsstr(text,L"03:15:00")&&wcsstr(text,L"2. ART-20")&&!wcsstr(text,L"Old title"));free(text);
    SetWindowTextW(g_week.search,L"removed");WeekUpdateTime();
    assert(g_week.count==1&&g_week.total==900000&&IsWindowEnabled(GetDlgItem(w,WEEK_COPY)));
    text=WeekReport();assert(wcsstr(text,L"100%")&&!wcsstr(text,L"ART-10"));free(text);
    week_click(WEEK_ISSUES);assert(!g_week.count);week_click(WEEK_TIME);assert(g_week.count==1);WeekCancel();
    text=WeekReport();assert(wcsstr(text,L"Время не отправляется в Jira")&&wcsstr(text,L"Учтено на этом ПК")&&
        wcsstr(text,L"92,3%")&&wcsstr(text,L"7,7%")&&!wcsstr(text,L"In Progress")&&!wcsstr(text,L"ART-11"));free(text);
    g_russian=FALSE;text=WeekReport();assert(wcsstr(text,L"Tracked on this PC")&&wcsstr(text,L"92.3%"));free(text);g_russian=TRUE;
    menu_result=STAT_DONE+1;week_click(WEEK_STATUS);assert(!g_week.count&&!g_week.total&&!WeekReport());
    menu_result=STAT_ALL+1;week_click(WEEK_STATUS);
    g_clock.entries[0].ms+=3000;SendMessageW(w,WM_TIMER,1,0);
    assert(g_week.total==11703000&&g_week.rows[0].ms==10803000);
    g_clock.entries[0].ms-=3000;WeekUpdateTime();
    week_click(SUMMARY_WEEK);
    week_click(WEEK_MON+3);assert(g_week.count==1&&g_week.total==7200000);
    text=WeekReport();assert(wcsstr(text,L"100%")&&!wcsstr(text,L"ART-20"));free(text);
    week_click(WEEK_ALL);assert(!GetDlgItem(w,7206)&&g_clock.slot>=0);
    for(int i=0;i<4;i++){
        g_dark=i%2;g_russian=!g_dark;g_density=i/2;RefreshWeek();
        LayoutFooterControls(D(i%2?480:740),D(520));RECT plan,week,updated;
        GetWindowRect(g_plan_button,&plan);GetWindowRect(g_week_button,&week);GetWindowRect(g_updated,&updated);
        assert(plan.right==week.left&&week.right<updated.left);
        SetWindowPos(w,NULL,0,0,MulDiv(i%2?640:760,GetDpiForWindow(w),96),MulDiv(400,GetDpiForWindow(w),96),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        RECT a,b;GetWindowRect(GetDlgItem(w,WEEK_TIME),&a);GetWindowRect(GetDlgItem(w,WEEK_COPY),&b);
        assert(a.right<b.left);RECT mode;GetWindowRect(GetDlgItem(w,WEEK_STATUS),&mode);assert(a.right<mode.left&&mode.right<b.left);
        RECT edit;GetWindowRect(g_week.search,&edit);assert(edit.left>a.right&&edit.right<mode.left&&edit.right-edit.left>=Wk(72));
        GetWindowRect(GetDlgItem(w,WEEK_SUN),&a);GetWindowRect(g_week.list,&b);assert(a.bottom<b.top);
        assert(!GetDlgItem(w,7206));
        week_click(WEEK_ISSUES);
        for(int id=SUMMARY_WEEK;id<=SUMMARY_YEAR;id++){
            HWND button=GetDlgItem(w,id);GetWindowRect(button,&b);
            wchar_t caption[48];GetWindowTextW(button,caption,48);
            HDC dc=GetDC(button);assert(PlanTextWidth(dc,g_week.strong,caption)<b.right-b.left);ReleaseDC(button,dc);
            if(id!=SUMMARY_WEEK)assert(b.left>=a.right);
            a=b;
        }
        week_click(WEEK_SUM);
        assert(!(GetWindowLongW(g_week.list,GWL_STYLE)&WS_VISIBLE));
        RECT area;GetClientRect(w,&area);
        RECT graph=YearChart(area);
        assert(graph.bottom>graph.top+Wk(110));
        assert(GetWindowLongW(GetDlgItem(w,YEAR_JAN),GWL_STYLE)&WS_VISIBLE);
        HDC screen=GetDC(w),buf=CreateCompatibleDC(screen);
        HBITMAP image=CreateCompatibleBitmap(screen,area.right,area.bottom);
        HGDIOBJ prev=SelectObject(buf,image);WeekPaint(buf,area);
        for(int id=YEAR_DONE;id<=YEAR_DEC;id++){
            DRAWITEMSTRUCT d={.hwndItem=GetDlgItem(w,id),.hDC=buf,.CtlID=id};
            GetClientRect(d.hwndItem,&d.rcItem);WeekDraw(&d);
        }
        SelectObject(buf,prev);DeleteObject(image);DeleteDC(buf);ReleaseDC(w,screen);
        week_click(WEEK_TIME);
    }
    /* A paused v1 file should resume on the next sample without losing totals. */
    g_clock.header.legacy_pause=1;g_clock.dirty=TRUE;
    WeekScope(43);assert(!g_week.count&&!WeekReport());
    WeekScope(42);assert(!g_clock.header.legacy_pause&&g_week.count==2&&g_week.total==11700000);
    WeekTick(TRUE);assert(g_clock.slot>=0&&!g_clock.save_error&&g_clock.entries[0].ms==7200000);
    WeekScope(0);assert(!g_week.count);
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,0,NULL);assert(f!=INVALID_HANDLE_VALUE);CloseHandle(f);
    WeekScope(42);WeekTick(FALSE);assert(g_clock.unreadable&&g_clock.slot<0);
    WeekScope(0);week_click(WEEK_ISSUES);week_click(SUMMARY_MONTH);DestroyWindow(w);
    w=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,30000,30000,750,460,NULL,NULL,g_instance,NULL);
    assert(w&&g_week.period==SUMMARY_MONTH&&!g_week.summary_back&&g_week.first==PlanIso(L"2026-10-01"));
    week_click(WEEK_ISSUES);week_click(SUMMARY_CUSTOM);assert(g_week.first==PlanIso(L"2025-10-30")&&g_week.last==today);
    DestroyWindow(w);DestroyWindow(g_window);DeleteFileW(path);DeleteFileW(g_settings_path);
    puts("Weekly stats: assignment, dates, pause, offline, midnight, totals, report, DPI, account boundaries and protected storage passed");
}
