#include "native_week_time.h"
#include "native_week_history.h"

enum { WEEK_SUM=7200,WEEK_TIME,WEEK_COPY,WEEK_DATES,WEEK_STATUS,
    WEEK_ALL=7207,WEEK_MON,WEEK_SUN=WEEK_MON+6,WEEK_ROWS,
    SUMMARY_WEEK,SUMMARY_MONTH,SUMMARY_SIX,SUMMARY_CUSTOM,SUMMARY_YEAR,WEEK_FROM,WEEK_TO,WEEK_SEARCH,
    WEEK_TASKS,WEEK_REPORTERS,WEEK_ISSUES,YEAR_DONE,YEAR_CANCELED,YEAR_BOTH,YEAR_RESET,YEAR_SHOW,
    YEAR_JAN,YEAR_DEC=YEAR_JAN+11 };
static int HistoryScale(HWND window,int pixels);
static void PaintTaskletSearchFrame(HWND window,HDC dc,RECT frame,HWND edit);
typedef struct WeekRate {
    int from,until,periods,completed,canceled;
} WeekRate;
typedef struct WeekYear {
    int year,first,done,canceled,other_closed;
    int start_month,months[12][2];
    BOOL missing_done,missing_canceled;
    WeekRate weekly,monthly;
} WeekYear;
typedef struct WeekRow {
    wchar_t key[80],title[1024],status[128];
    JiraReporter reporter;
    int completed,canceled,other;
    int day,created;
    ULONGLONG ms;
    COLORREF fill,ink;
} WeekRow;
typedef struct WeekLeader { JiraReporter person; int count; } WeekLeader;
typedef struct WeekView {
    BOOL overview,opening;
    int metric,month,peak,low,ceiling;
    WeekLeader leaders[3];
    HFONT number;
    HWND list,search,metrics_tip;
    wchar_t metrics_text[512];
    wchar_t row_tip[1450];
    int tip_row,other_mode;
    RECT search_frame;
    wchar_t query[256];
    int wheel_remainder;
    WeekYear annual;
    int title_width;
    HFONT font,small,strong;
    int dpi,density,first,today,filter,count,done,unknown;
    int last,period,summary_back,time_back,custom_from,custom_to,mode;
    BOOL setting_dates;
    BOOL time;
    BOOL by_reporter,drilled,drill_click;
    ULONGLONG reporter_scope;
    JiraReporter person;
    int task_count,completed,canceled,other;
    ULONGLONG total;
    WeekRow *rows;
} WeekView;
static WeekView g_week;
static int Wk(int n){return MulDiv(n,g_week.dpi*(g_density?100:90),9600);}
enum { WEEK_ROW_HEIGHT=28, WEEK_LIST_TOP=134 };
enum { WEEK_METRIC_DONE, WEEK_METRIC_CANCELED, WEEK_METRIC_BOTH, WEEK_METRIC_ROWS };
static const wchar_t *const WeekMetricNames[WEEK_METRIC_ROWS]={L"Done",L"Canceled",L"Done + Canceled"};
static int WeekSavedPeriod(void)
{
    UINT index=g_settings_path[0]?GetPrivateProfileIntW(L"Interface",L"SummaryPeriod",0,g_settings_path):0;
    return index<=SUMMARY_YEAR-SUMMARY_WEEK?SUMMARY_WEEK+(int)index:SUMMARY_WEEK;
}
static void WeekSavePeriod(int period)
{
    if(!g_settings_path[0])return;
    wchar_t value[12];swprintf(value,_countof(value),L"%d",period-SUMMARY_WEEK);
    WritePrivateProfileStringW(L"Interface",L"SummaryPeriod",value,g_settings_path);
}
static void WeekDuration(ULONGLONG ms,wchar_t out[32])
{
    ULONGLONG seconds=ms/1000;
    swprintf(out,32,L"%02llu:%02llu:%02llu",seconds/3600,seconds/60%60,seconds%60);
}
static int WeekDate(ULONGLONG utc)
{
    ULARGE_INTEGER stamp={.QuadPart=utc};FILETIME ft={stamp.LowPart,stamp.HighPart};
    SYSTEMTIME time,local;
    return utc&&FileTimeToSystemTime(&ft,&time)&&SystemTimeToTzSpecificLocalTime(NULL,&time,&local)?PlanDay(local):0;
}
/* Anchor every boundary to the original date. Clamping February must not
   move later boundaries, or adjacent pages would double-count a day. */
static int SummaryShift(SYSTEMTIME dt,int months)
{
    int ordinal=dt.wYear*12+dt.wMonth-1+months;
    dt.wYear=(WORD)(ordinal/12);dt.wMonth=(WORD)(ordinal%12+1);
    int day=PlanDay(dt);
    while(!day&&dt.wDay>28){dt.wDay--;day=PlanDay(dt);}
    return day;
}
static void SummaryDates(WeekView *v,SYSTEMTIME now)
{
    v->today=PlanDay(now);
    int back=v->time?v->time_back:v->summary_back;
    int period=v->period;
    if(period==SUMMARY_CUSTOM){v->first=v->custom_from;v->last=v->custom_to;return;}
    if(period==SUMMARY_WEEK){
        v->first=PlanMonday(v->today)-7*back;v->last=v->first+6;
    }else if(period==SUMMARY_MONTH||period==SUMMARY_YEAR){
        int step=period==SUMMARY_YEAR?12:1;
        now.wDay=1;if(period==SUMMARY_YEAR)now.wMonth=1;
        v->first=SummaryShift(now,-step*back);
        v->last=SummaryShift(now,step*(1-back))-1;
    }else{
        int step=6;
        v->first=SummaryShift(now,-step*(back+1))+1;
        v->last=SummaryShift(now,-step*back);
    }
}
static const wchar_t *SummaryLabel(int id)
{
    static const wchar_t *ru[]={L"Неделя",L"Месяц",L"6 месяцев",L"Свой период",L"Рабочий год"};
    static const wchar_t *en[]={L"Week",L"Month",L"6 months",L"Custom range",L"Calendar year"};
    return (g_russian?ru:en)[id-SUMMARY_WEEK];
}
static void WeekRange(const WeekView *v,wchar_t out[48])
{
    wchar_t a[16],b[16];PlanStamp(v->first,a);PlanStamp(v->last,b);
    swprintf(out,48,L"%ls – %ls",a,b);
}
enum { STAT_ALL,STAT_NO_CANCEL,STAT_CLOSED,STAT_DONE,STAT_CANCELED,STAT_PAIR,STAT_MODES };
static const wchar_t *WeekModeLabel(int mode)
{
    static const wchar_t *ru[]={L"Все статусы",L"Без Canceled",L"Все закрытые",L"Только Done",L"Только Canceled",L"Done + Canceled"};
    static const wchar_t *en[]={L"All statuses",L"Exclude Canceled",L"All closed",L"Done only",L"Canceled only",L"Done + Canceled"};
    return (g_russian?ru:en)[mode];
}
static BOOL WeekCanceled(const TaskItem *t)
{
    const wchar_t *name=StatusName(t->status);
    return !_wcsicmp(name,L"Canceled")||!_wcsicmp(name,L"Cancelled");
}
static BOOL WeekAccept(int i)
{
    if(i<0)return g_week.mode==STAT_ALL||g_week.mode==STAT_NO_CANCEL;
    TaskItem *t=g_tasks+i;
    switch(g_week.mode){
        case STAT_NO_CANCEL:return !WeekCanceled(t);
        case STAT_CLOSED:return IsDoneStatus(t->status);
        case STAT_DONE:return !_wcsicmp(StatusName(t->status),L"Done");
        case STAT_CANCELED:return WeekCanceled(t);
        case STAT_PAIR:return WeekCanceled(t)||!_wcsicmp(StatusName(t->status),L"Done");
        default:return TRUE;
    }
}
static int WeekResolved(int i)
{
    const TaskItem *t=g_tasks+i;
    if(!t->assigned_to_me||!IsDoneStatus(t->status))return -1;
    const JiraWorkHistory *h=WeekHistory(i);
    return WeekDate(t->resolved_utc?t->resolved_utc:h?h->entered:0);
}
static BOOL WeekCurrent(const WeekView *v){return v->first<=v->today&&v->today<=v->last;}
static BOOL WeekDays(void){return g_week.time&&g_week.period==SUMMARY_WEEK;}
static int WeekExtra(void){return WeekDays()?34:0;}
static BOOL WeekSummaryWarning(void){return g_week.unknown||!g_clock.header.scope||g_jira_stale;}
static int WeekFooter(void){return g_week.time?66:WeekSummaryWarning()?34:14;}
static BOOL WeekGroups(void){return !g_week.overview&&!g_week.time&&g_week.by_reporter;}
static const wchar_t *WeekReporterName(const JiraReporter *who)
{
    return who->display[0]?who->display:(g_russian?L"Без репортёра":L"No reporter");
}
static const JiraReporter *WeekReporter(const TaskItem *task)
{
    static const JiraReporter empty={0};
    int i=task->snapshot_index;
    if(i<0||i>=g_snapshot.count||!g_snapshot.reporters||!g_snapshot.items||
       _wcsicmp(task->key,g_snapshot.items[i].key))return &empty;
    return g_snapshot.reporters+i;
}
static BOOL WeekMatchesText(const wchar_t *key,const wchar_t *title)
{
    return ContainsInsensitive(key,g_week.query)||ContainsInsensitive(title?title:L"",g_week.query);
}
static const wchar_t *WeekEntryTitle(const WeekEntry *e,int task)
{
    return task>=0&&g_tasks[task].summary?g_tasks[task].summary:e->title;
}
/* Count only whole calendar periods, including quiet ones. Today is unfinished. */
static void WeekRateBounds(WeekView *v)
{
    SYSTEMTIME month=PlanDate(v->today);month.wDay=1;
    SYSTEMTIME jan=month;jan.wMonth=1;
    int start=PlanDay(jan),first=PlanMonday(start+6),until=PlanMonday(v->today);
    v->annual=(WeekYear){.year=jan.wYear,.first=start,.start_month=13,
        .weekly={first,until,max(0,(until-first)/7)},
        .monthly={start,PlanDay(month),month.wMonth-1}};
}
static void WeekRateAdd(WeekRate *rate,int day,BOOL canceled)
{
    if(day<rate->from||day>=rate->until)return;
    if(canceled)rate->canceled++;else rate->completed++;
}
static int WeekMetricValue(int row,int done,int canceled)
{
    return row==WEEK_METRIC_DONE?done:row==WEEK_METRIC_CANCELED?canceled:done+canceled;
}
static BOOL WeekMetricIncomplete(int row)
{
    WeekYear *a=&g_week.annual;
    return WeekMetricValue(row,a->missing_done,a->missing_canceled)!=0;
}
static WeekRate WeekMetricRate(WeekRate rate,int row)
{
    rate.completed=WeekMetricValue(row,rate.completed,rate.canceled);
    if(WeekMetricIncomplete(row))rate.periods=0;
    return rate;
}
static void WeekRateText(WeekRate rate,wchar_t out[32])
{
    if(!rate.periods){wcscpy_s(out,32,L"—");return;}
    int value=(int)(((LONGLONG)rate.completed*10+rate.periods/2)/rate.periods);
    if(!value&&rate.completed)wcscpy_s(out,32,g_russian?L"<0,1":L"<0.1");
    else if(value%10)swprintf(out,32,g_russian?L"%d,%d":L"%d.%d",value/10,value%10);
    else swprintf(out,32,L"%d",value/10);
}
static const wchar_t *WeekNumberForm(int n,const wchar_t *one,const wchar_t *few,const wchar_t *many)
{
    if(n%100>=11&&n%100<=14)return many;
    return n%10==1?one:n%10>=2&&n%10<=4?few:many;
}
static void WeekRateLine(WeekRate rate,BOOL monthly,wchar_t out[128])
{
    if(!rate.periods){
        wcscpy_s(out,128,monthly?(g_russian?L"Ещё нет полных месяцев.":L"No full months yet."):
            (g_russian?L"Ещё нет полных недель.":L"No full weeks yet."));
        return;
    }
    int n=rate.completed,p=rate.periods;
    const wchar_t *tasks=g_russian?WeekNumberForm(n,L"задача",L"задачи",L"задач"):(n==1?L"task":L"tasks");
    const wchar_t *period=monthly?
        (g_russian?WeekNumberForm(p,L"месяц",L"месяца",L"месяцев"):(p==1?L"month":L"months")):
        (g_russian?WeekNumberForm(p,L"неделя",L"недели",L"недель"):(p==1?L"week":L"weeks"));
    wchar_t value[32];WeekRateText(rate,value);
    const wchar_t *sign=value[0]==L'<'?L"":(LONGLONG)n*10%p?L"≈ ":L"= ";
    SYSTEMTIME first=PlanDate(rate.from),last=PlanDate(rate.until-1);
    const wchar_t *label=monthly?(g_russian?L"Полные месяцы":L"Full months"):
        (g_russian?L"Полные недели":L"Full weeks");
    swprintf(out,128,L"%ls · %02d.%02d–%02d.%02d\n%d %ls ÷ %d %ls %ls%ls",
        label,first.wDay,first.wMonth,last.wDay,last.wMonth,n,tasks,p,period,sign,value);
}
static wchar_t *WeekMetricsText(int row)
{
    WeekView *v=&g_week;
    if(WeekMetricIncomplete(row)){
        swprintf(v->metrics_text,_countof(v->metrics_text),g_russian?
            L"%ls · В итоге учтены только задачи с датой закрытия.\nДля расчёта средних не хватает дат в Jira.":
            L"%ls · Only issues with a closing date are counted.\nMissing Jira dates prevent calculating averages.",WeekMetricNames[row]);
    }else{
        wchar_t weekly[128],monthly[128];
        WeekRateLine(WeekMetricRate(v->annual.weekly,row),FALSE,weekly);
        WeekRateLine(WeekMetricRate(v->annual.monthly,row),TRUE,monthly);
        swprintf(v->metrics_text,_countof(v->metrics_text),g_russian?
            L"%ls за %d год — %d\n\n%ls\n\n%ls\n\nВ годовой итог задача входит сразу после закрытия.\nВ средних она учитывается, когда закончится\nсоответствующая неделя или месяц.":
            L"%ls in %d — %d\n\n%ls\n\n%ls\n\nThe yearly total includes tasks as soon as they close.\nEach average counts only full weeks or months\nthat have ended within the year.",
            WeekMetricNames[row],v->annual.year,WeekMetricValue(row,v->annual.done,v->annual.canceled),weekly,monthly);
    }
    return v->metrics_text;
}
static void WeekStoreDates(void)
{
    if(!g_settings_path[0])return;
    wchar_t text[64];swprintf(text,64,L"%d,%d",g_week.custom_from,g_week.custom_to);
    WritePrivateProfileStringW(L"Interface",L"StatisticsRange",text,g_settings_path);
}
static void WeekLoadDates(void)
{
    SYSTEMTIME now;GetLocalTime(&now);int today=PlanDay(now),a=0,b=0;
    wchar_t text[64]=L"";
    if(g_settings_path[0])GetPrivateProfileStringW(L"Interface",L"StatisticsRange",L"",text,64,g_settings_path);
    if(swscanf(text,L"%d,%d",&a,&b)!=2||a<PlanIso(L"1900-01-01")||b<a||b>today){a=today-29;b=today;}
    g_week.custom_from=a;g_week.custom_to=b;
}
/* Invert SummaryDates for the date picker, including clamped rolling boundaries. */
static int WeekOffset(int period,SYSTEMTIME now,int day)
{
    if(period==SUMMARY_WEEK)return (PlanMonday(PlanDay(now))-PlanMonday(day))/7;
    SYSTEMTIME d=PlanDate(day);
    if(period==SUMMARY_YEAR)return now.wYear-d.wYear;
    int months=(now.wYear-d.wYear)*12+now.wMonth-d.wMonth;
    if(period==SUMMARY_MONTH)return months;
    int step=6,back=months/step;
    return back-(day>SummaryShift(now,-step*back));
}
static int WeekOffsetOrder(const void *p,const void *q){return *(const int*)p-*(const int*)q;}
static HMENU WeekDateMenu(void)
{
    WeekView view=g_week;
    int n=view.time?0:g_task_count;
    int *offsets=malloc((n+WEEK_HISTORY+2)*sizeof(int));if(!offsets)return NULL;
    int selected=view.time?view.time_back:view.summary_back;
    SYSTEMTIME now=PlanDate(view.today);
    offsets[0]=0;offsets[1]=selected;int count=2;
    if(view.time){
        int first=view.today;
        for(DWORD i=0;i<g_clock.header.count;i++)if(g_clock.entries[i].ms)first=min(first,g_clock.entries[i].day);
        int oldest=min(WEEK_HISTORY,WeekOffset(view.period,now,first));
        for(int i=1;i<=oldest;i++)offsets[count++]=i;
    }else for(int i=0;i<n;i++){
        int day=WeekResolved(i);
        if(day<=0||day>view.today)continue;
        int back=WeekOffset(view.period,now,day);
        if(back>0)offsets[count++]=back;
    }
    qsort(offsets,count,sizeof(int),WeekOffsetOrder);
    HMENU menu=CreateNativeMenu();
    for(int i=0;menu&&i<count;i++){
        int back=offsets[i];if(i&&back==offsets[i-1])continue;
        view.summary_back=view.time_back=back;SummaryDates(&view,now);
        wchar_t range[48];WeekRange(&view,range);
        AddNativeMenuItem(menu,back==selected?MF_CHECKED:0,back+1,range);
    }
    free(offsets);return menu;
}
static int WeekPickDates(HWND w)
{
    HMENU menu=WeekDateMenu();if(!menu)return -1;
    RECT r;GetWindowRect(GetDlgItem(w,WEEK_DATES),&r);
    int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN|TPM_TOPALIGN,r.right,r.bottom,0,w,NULL);
    DestroyNativeMenu(menu);return command-1;
}
static int WeekOrder(const void *p,const void *q)
{
    const WeekRow *a=p,*b=q;
    if(a->day!=b->day)return b->day-a->day;
    if(a->ms!=b->ms)return a->ms>b->ms?-1:1;
    return _wcsicmp(a->key,b->key);
}
static int WeekReporterOrder(const void *p,const void *q)
{
    const WeekRow *a=p,*b=q;
    int id=wcscmp(a->reporter.id,b->reporter.id);
    return id?id:WeekOrder(p,q);
}
static int WeekReporterRank(const void *p,const void *q)
{
    const WeekRow *a=p,*b=q;
    if((a->reporter.id[0]==0)!=(b->reporter.id[0]==0))return a->reporter.id[0]?-1:1;
    if(a->completed!=b->completed)return b->completed-a->completed;
    if(!g_week.completed&&a->canceled!=b->canceled)return b->canceled-a->canceled;
    if(!g_week.completed&&!g_week.canceled&&a->other!=b->other)return b->other-a->other;
    int name=_wcsicmp(a->reporter.display,b->reporter.display);
    return name?name:wcscmp(a->reporter.id,b->reporter.id);
}
static void WeekGroupReporters(WeekView *v)
{
    /* Reduce the already filtered list. The annual figures stay independent. */
    if(!v->count)return;
    qsort(v->rows,v->count,sizeof(*v->rows),WeekReporterOrder);
    int groups=0;
    for(int i=0;i<v->count;i++){
        WeekRow *r=v->rows+i;
        if(!groups||wcscmp(v->rows[groups-1].reporter.id,r->reporter.id)){
            WeekRow group={.reporter=r->reporter,.completed=r->completed,.canceled=r->canceled,.other=r->other};
            v->rows[groups++]=group;
        }else{
            WeekRow *group=v->rows+groups-1;
            group->completed+=r->completed;group->canceled+=r->canceled;group->other+=r->other;
        }
    }
    v->count=groups;
    qsort(v->rows,v->count,sizeof(*v->rows),WeekReporterRank);
}
/* A calendar year, independent of the task list's filters and the local clock. */
static int WeekMonthValue(int month)
{
    WeekYear *a=&g_week.annual;
    return WeekMetricValue(g_week.metric,a->months[month-1][0],a->months[month-1][1]);
}
static const wchar_t *WeekMonthName(int month)
{
    static const wchar_t *ru[]={L"Январь",L"Февраль",L"Март",L"Апрель",L"Май",L"Июнь",
        L"Июль",L"Август",L"Сентябрь",L"Октябрь",L"Ноябрь",L"Декабрь"};
    static const wchar_t *en[]={L"January",L"February",L"March",L"April",L"May",L"June",
        L"July",L"August",L"September",L"October",L"November",L"December"};
    return (g_russian?ru:en)[month-1];
}
static int WeekPersonCompare(const void *p,const void *q)
{
    const JiraReporter *a=*(const JiraReporter *const*)p,*b=*(const JiraReporter *const*)q;
    return wcscmp(a->id,b->id);
}
static void WeekRankPeople(const JiraReporter **people,int n)
{
    WeekView *v=&g_week;
    if(n>1)qsort(people,n,sizeof(*people),WeekPersonCompare);
    for(int i=0,j;i<n;i=j){
        j=i+1;
        while(j<n&&!wcscmp(people[i]->id,people[j]->id))j++;
        for(int k=0;k<3;k++){
            WeekLeader *slot=v->leaders+k;
            if(j-i<slot->count||(j-i==slot->count&&_wcsicmp(people[i]->display,slot->person.display)>=0))continue;
            for(int t=2;t>k;t--)v->leaders[t]=v->leaders[t-1];
            *slot=(WeekLeader){.person=*people[i],.count=j-i};break;
        }
    }
}
static void WeekMonthExtremes(void)
{
    WeekView *v=&g_week;
    int now=PlanDate(v->today).wMonth;
    v->peak=v->low=v->ceiling=0;
    for(int m=v->annual.start_month;m<=now;m++){
        int n=WeekMonthValue(m);
        if(n>v->ceiling)v->ceiling=n;
        if(m==now)continue;
        if(!v->peak||n>WeekMonthValue(v->peak))v->peak=m;
        if(!v->low||n<WeekMonthValue(v->low))v->low=m;
    }
    if(v->month&&(v->month<v->annual.start_month||v->month>now))v->month=0;
}
static void WeekCollect(void)
{
    WeekView *v=&g_week;
    free(v->rows);v->rows=NULL;v->count=v->done=v->unknown=0;v->total=0;
    v->task_count=v->completed=v->canceled=v->other=0;
    const JiraReporter **people=NULL;int people_count=0;
    memset(v->leaders,0,sizeof(v->leaders));
    v->peak=v->low=v->ceiling=0;
    if(v->reporter_scope!=g_clock.header.scope||v->annual.year!=PlanDate(v->today).wYear)v->month=0;
    if(v->reporter_scope!=g_clock.header.scope){
        v->drilled=FALSE;v->person=(JiraReporter){0};v->reporter_scope=g_clock.header.scope;
    }
    WeekRateBounds(v);
    if(!g_clock.header.scope)return;
    if(v->time){
        int low=v->filter<0?v->first:v->first+v->filter;
        int high=v->filter<0?v->last+1:low+1;
        int cap=0;
        for(DWORD i=0;i<g_clock.header.count;i++){
            const WeekEntry *e=&g_clock.entries[i];
            if(!e->ms||e->day<low||e->day>=high)continue;
            int k=0;while(k<v->count&&_wcsicmp(v->rows[k].key,e->key))k++;
            if(k==v->count){
                int task=TaskByKey(e->key);
                if(!WeekAccept(task)||!WeekMatchesText(e->key,WeekEntryTitle(e,task)))continue;
                if(k==cap){
                    cap=cap?cap*2:16;WeekRow *rows=realloc(v->rows,cap*sizeof(*rows));if(!rows)goto failed;
                    v->rows=rows;
                }
                v->rows[k]=(WeekRow){0};v->count++;
                wcscpy_s(v->rows[k].key,80,e->key);
                wcsncpy_s(v->rows[k].title,1024,WeekEntryTitle(e,task),_TRUNCATE);
            }
            v->rows[k].ms+=e->ms;v->total+=e->ms;
        }
    }else{
        /* Only current ownership is known. Never infer a resolution date
           from "updated" or report a current status as historical. */
        int capacity=0;
        if(v->overview&&g_task_count){
            people=calloc(g_task_count,sizeof(*people));if(!people)goto failed;
        }
        for(int i=0;i<g_task_count;i++){
            TaskItem *t=&g_tasks[i];if(!t->assigned_to_me)continue;
            const wchar_t *name=StatusName(t->status);int day=0;
            if(IsDoneStatus(t->status)){
                day=WeekResolved(i);if(day<0)continue;
                /* Year totals always cover all assigned tasks, even when the list is filtered. */
                WeekYear *a=&v->annual;
                BOOL canceled=WeekCanceled(t),done=!_wcsicmp(name,L"Done");
                if(!day){
                    v->unknown++;
                    if(canceled)a->missing_canceled=TRUE;
                    if(done)a->missing_done=TRUE;
                    continue;
                }
                if(day<a->first&&(done||canceled))a->start_month=1;
                if(day>=a->first&&day<=v->today){
                    if(canceled||done){
                        int month=PlanDate(day).wMonth;
                        a->start_month=min(a->start_month,month);
                        a->months[month-1][canceled?1:0]++;
                        if(canceled)a->canceled++;else a->done++;
                        if(v->overview&&(!v->month||month==v->month)&&WeekMetricValue(v->metric,done,canceled)){
                            const JiraReporter *who=WeekReporter(t);
                            if(who->id[0]&&who->display[0])people[people_count++]=who;
                        }
                        WeekRateAdd(&a->weekly,day,canceled);WeekRateAdd(&a->monthly,day,canceled);
                    }else a->other_closed++;
                }
                if(v->overview||day<v->first||day>v->last||day>v->today)continue;
            }else if(!WeekCurrent(v)||(!t->active&&_wcsicmp(name,L"In Review")&&_wcsicmp(name,L"Review")))continue;
            if(v->overview||!WeekAccept(i))continue;
            const JiraReporter *reporter=WeekReporter(t);
            if(!WeekMatchesText(t->key,t->summary)&&!ContainsInsensitive(WeekReporterName(reporter),v->query))continue;
            v->task_count++;
            if(v->drilled&&wcscmp(v->person.id,reporter->id))continue;
            if(day)v->done++;
            if(v->count==capacity){
                capacity=min(g_task_count,capacity?capacity*2:16);
                WeekRow *rows=realloc(v->rows,capacity*sizeof(*rows));if(!rows)goto failed;
                v->rows=rows;
            }
            WeekRow *row=&v->rows[v->count++];*row=(WeekRow){.day=day,.created=WeekDate(t->created_utc)};
            wcscpy_s(row->key,80,t->key);wcscpy_s(row->status,128,name);
            row->reporter=*reporter;
            if(day&&!_wcsicmp(name,L"Done")){row->completed=1;v->completed++;}
            else if(day&&WeekCanceled(t)){row->canceled=1;v->canceled++;}
            else{row->other=1;v->other++;}
            wcsncpy_s(row->title,1024,t->summary?t->summary:L"",_TRUNCATE);
            StatusColors(t->status,&row->fill,&row->ink);
        }
    }
    if(v->overview){
        int selected=v->month;
        WeekMonthExtremes();
        /* A corrected history can remove the selected month. Rebuild once for the year. */
        if(selected!=v->month){free(people);WeekCollect();return;}
        WeekRankPeople(people,people_count);free(people);
    }else if(WeekGroups())WeekGroupReporters(v);
    else if(v->count>1)qsort(v->rows,v->count,sizeof(*v->rows),WeekOrder);
    return;
failed:
    free(people);free(v->rows);v->rows=NULL;v->count=v->done=0;v->total=0;v->unknown=-1;
}
/* Both the report and the chart use the visible, filtered total. */
static void WeekShare(ULONGLONG ms,ULONGLONG total,wchar_t out[32])
{
    unsigned tenths=total?(unsigned)((ms*1000+total/2)/total):0;
    if(ms&&tenths==0)wcscpy_s(out,32,g_russian?L"<0,1%":L"<0.1%");
    else if(ms<total&&tenths==1000)wcscpy_s(out,32,g_russian?L">99,9%":L">99.9%");
    else if(tenths%10)swprintf(out,32,g_russian?L"%u,%u%%":L"%u.%u%%",tenths/10,tenths%10);
    else swprintf(out,32,L"%u%%",tenths/10);
}
static void WeekLocalNote(wchar_t out[256])
{
    wchar_t since[16];PlanStamp(max((int)g_clock.header.started,PlanMonday(g_week.today)-7*(WEEK_HISTORY-1)),since);
    swprintf(out,256,g_russian?L"Учёт с %ls. Время не отправляется в Jira. Автопауза через %d мин бездействия.":
        L"Tracking since %ls. Time is never sent to Jira. Auto-pause after %d idle minutes.",since,WEEK_IDLE_MINUTES);
}
static void WeekCounts(wchar_t label[256])
{
    WeekView *v=&g_week;
    wchar_t duration[32];WeekDuration(v->total,duration);
    swprintf(label,256,g_russian?L"Учтено на этом ПК    %ls":L"Tracked on this PC    %ls",duration);
}
static const wchar_t *WeekShareTitle(void)
{
    if(g_week.completed)return g_russian?L"Доля Done":L"Share of Done";
    if(g_week.canceled)return g_russian?L"Доля Canceled":L"Share of Canceled";
    return g_russian?L"Доля задач":L"Share of tasks";
}
static void WeekGroupShare(const WeekRow *r,int *part,int *base,wchar_t value[32])
{
    *part=g_week.completed?r->completed:g_week.canceled?r->canceled:r->other;
    *base=g_week.completed?g_week.completed:g_week.canceled?g_week.canceled:g_week.other;
    WeekShare(*part,*base,value);
}
static void WeekGroupLabel(const WeekRow *r,int number,wchar_t *out,size_t capacity)
{
    wchar_t extra[48]=L"",value[32];int part,base;WeekGroupShare(r,&part,&base,value);
    if(g_week.other)swprintf(extra,48,g_russian?L" · Другие %d":L" · Other %d",r->other);
    swprintf(out,capacity,g_russian?L"%d. %ls · Done %d · Canceled %d%ls · Всего %d · %ls %ls (%d из %d)":
        L"%d. %ls · Done %d · Canceled %d%ls · Total %d · %ls %ls (%d of %d)",number,WeekReporterName(&r->reporter),
        r->completed,r->canceled,extra,r->completed+r->canceled+r->other,WeekShareTitle(),value,part,base);
}
static wchar_t *WeekReport(void)
{
    if(!g_week.count)return NULL;
    size_t capacity=1536+(size_t)g_week.count*1650;
    wchar_t period[48],totals[256],*s=calloc(capacity,sizeof(*s));if(!s)return NULL;
    if(g_week.time&&g_week.filter>=0)PlanStamp(g_week.first+g_week.filter,period);
    else WeekRange(&g_week,period);
    if(g_week.time)WeekCounts(totals);
    int n=0;
    if(!g_week.time){
        WeekYear *a=&g_week.annual;
        n=swprintf(s,capacity,g_russian?L"Итоги за %d год\r\n":L"%d year summary\r\n",a->year);
        for(int row=0;row<WEEK_METRIC_ROWS;row++){
            wchar_t weekly[32],monthly[32];
            WeekRateText(WeekMetricRate(a->weekly,row),weekly);WeekRateText(WeekMetricRate(a->monthly,row),monthly);
            n+=swprintf(s+n,capacity-n,g_russian?L"%ls %d · в среднем за неделю %ls · за месяц %ls\r\n":
                L"%ls %d · weekly average %ls · monthly average %ls\r\n",
                WeekMetricNames[row],WeekMetricValue(row,a->done,a->canceled),weekly,monthly);
        }
        if(a->other_closed)n+=swprintf(s+n,capacity-n,g_russian?L"Другие закрытые %d\r\n":L"Other closed %d\r\n",a->other_closed);
        n+=swprintf(s+n,capacity-n,g_russian?L"Полных недель %d · полных месяцев %d\r\n":L"Full weeks %d · full months %d\r\n",
            a->weekly.periods,a->monthly.periods);
        if(g_week.unknown)n+=swprintf(s+n,capacity-n,g_russian?L"Без даты закрытия пропущено задач — %d\r\n":L"Skipped tasks without a closing date — %d\r\n",g_week.unknown);
        n+=swprintf(s+n,capacity-n,g_russian?L"\r\nЗадачи · %ls · %ls · %ls\r\n":L"\r\nTasks · %ls · %ls · %ls\r\n",
            SummaryLabel(g_week.period),period,WeekModeLabel(g_week.mode));
    }else n=swprintf(s,capacity,L"%ls · %ls · %ls\r\n%ls\r\n",g_russian?L"Учёт в Tasklet":L"Tasklet tracking",period,WeekModeLabel(g_week.mode),totals);
    if(g_week.query[0])n+=swprintf(s+n,capacity-n,g_russian?L"Поиск «%ls»\r\n":L"Search “%ls”\r\n",g_week.query);
    if(g_jira_stale)n+=swprintf(s+n,capacity-n,g_russian?L"Данные Jira могут быть устаревшими.\r\n":L"Jira data may be out of date.\r\n");
    if(g_week.time){
        wchar_t note[256];WeekLocalNote(note);
        n+=swprintf(s+n,capacity-n,L"%ls\r\n",note);
    }
    if(WeekGroups())n+=swprintf(s+n,capacity-n,g_russian?L"\r\nПо репортёрам · задач %d\r\n":L"\r\nBy reporter · %d tasks\r\n",g_week.task_count);
    for(int i=0;i<g_week.count;i++){
        WeekRow *row=&g_week.rows[i];wchar_t date[16];PlanStamp(row->day,date);
        if(WeekGroups()){
            wchar_t group[512];WeekGroupLabel(row,i+1,group,512);
            n+=swprintf(s+n,capacity-n,L"%ls\r\n",group);
        }else if(g_week.time){
            wchar_t share[32],tracked[32];WeekShare(row->ms,g_week.total,share);WeekDuration(row->ms,tracked);
            n+=swprintf(s+n,capacity-n,L"%d. %ls — %ls · %ls · %ls\r\n",i+1,row->key,row->title,tracked,share);
        }else{
            if(i==0||i==g_week.done)n+=swprintf(s+n,capacity-n,L"\r\n%ls\r\n",row->day?(g_russian?L"Готово":L"Closed"):
                (g_russian?L"Сейчас в работе и на проверке":L"Currently in progress and review"));
            n+=swprintf(s+n,capacity-n,L"%d. %ls — %ls · %ls%ls%ls · %ls %ls\r\n",i+1,row->key,row->title,
                row->status,row->day?L" · ":L"",row->day?date:L"",g_russian?L"Репортёр":L"Reporter",
                row->reporter.display[0]?row->reporter.display:L"—");
        }
    }
    return s;
}
static void WeekOpenIssue(void)
{
    int i=(int)SendMessageW(g_week.list,LB_GETCURSEL,0,0);
    if(i<0||i>=g_week.count)return;
    if(WeekGroups()){
        g_week.person=g_week.rows[i].reporter;g_week.drilled=TRUE;g_week.by_reporter=FALSE;
        SendMessageW(g_week.list,LB_SETCURSEL,-1,0);SendMessageW(g_week.list,LB_SETTOPINDEX,0,0);
        RefreshWeek();
    }else OpenTaskInJiraFrom(g_week_window,g_week.rows[i].key);
}
/* Keep column headers, row content and the Jira link hit area on the same grid. */
typedef struct WeekGrid { int number,key,title,reporter,created,status,value,end; } WeekGrid;
static WeekGrid WeekColumns(RECT r)
{
    WeekGrid c={0};
    c.number=r.left+Wk(g_week.count>999?38:26);
    c.key=c.number+Wk(10);c.title=c.key+Wk(90);
    c.end=r.right-Wk(10);
    if(WeekGroups()){
        int share=max(Wk(135),min(Wk(350),(r.right-r.left)*30/100));
        c.value=c.end-share;
        c.status=c.value-Wk(64);
        c.created=c.status-(g_week.other?Wk(66):0);
        c.reporter=c.created-Wk(82);
        c.title=c.reporter-Wk(58);
    }else if(g_week.time){
        c.value=c.end-Wk(58);
        int room=c.value-c.title-Wk(108);
        int title=max(Wk(100),min(max(Wk(132),g_week.title_width+Wk(8)),room-Wk(110)));
        c.created=c.title+title;
        c.status=c.created+Wk(108);
    }else{
        int width=r.right-r.left;
        c.title=c.key+Wk(82);
        c.value=c.end-Wk(87);
        c.status=c.value-Wk(102);
        c.created=c.status-(width>=Wk(675)?Wk(92):0);
        c.reporter=c.created-max(Wk(108),min(Wk(182),width/6));
    }
    return c;
}
static void WeekWheel(int delta,UINT lines)
{
    HWND list=g_week.list;
    if(!list||!g_week.count||!lines||!delta)return;
    RECT r;GetClientRect(list,&r);
    int page=max(1,r.bottom/Wk(WEEK_ROW_HEIGHT));
    int limit=max(0,g_week.count-page);
    if(!limit)return;
    /* A standard three-line detent covers five compact rows. Preserve
       partial wheel deltas and move directly to the new top row once. */
    int step=lines==WHEEL_PAGESCROLL?page:min(page,MulDiv(min(lines,100u),5,3));
    int top=(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    int distance=g_week.wheel_remainder-delta*step;
    g_week.wheel_remainder=distance%WHEEL_DELTA;
    int target=max(0,min(limit,top+distance/WHEEL_DELTA));
    if((!target&&distance<0)||(target==limit&&distance>0))g_week.wheel_remainder=0;
    if(top!=target)SendMessageW(list,LB_SETTOPINDEX,target,0);
}
static void WeekScroll(WPARAM wp)
{
    UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    WeekWheel(GET_WHEEL_DELTA_WPARAM(wp),lines);
}
static void WeekTipRow(int index)
{
    if(index==g_week.tip_row)return;
    g_week.tip_row=index;
    if(g_week.metrics_tip)SendMessageW(g_week.metrics_tip,TTM_POP,0,0);
}
static wchar_t *WeekRowTip(void)
{
    WeekView *v=&g_week;
    v->row_tip[0]=0;
    if(!v->time&&v->tip_row>=0&&v->tip_row<v->count){
        WeekRow *row=v->rows+v->tip_row;
        if(WeekGroups()){
            WeekGroupLabel(row,v->tip_row+1,v->row_tip,1450);
            wcscat_s(v->row_tip,1450,g_russian?L"\nНажмите на имя, чтобы открыть задачи":L"\nClick the name to see issues");
            return v->row_tip;
        }
        wchar_t created[32];PlanStamp(row->created,created);
        swprintf(v->row_tip,_countof(v->row_tip),g_russian?
            L"%ls · %ls\nРепортёр · %ls\nСоздана · %ls":L"%ls · %ls\nReporter · %ls\nCreated · %ls",
            row->key,row->title,row->reporter.display[0]?row->reporter.display:L"—",created);
    }
    return v->row_tip;
}
static LRESULT CALLBACK WeekListProc(HWND list,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    /* A second click on a reporter must not launch the issue that replaced it. */
    if(msg==WM_LBUTTONDOWN)g_week.drill_click=FALSE;
    if(msg==WM_LBUTTONDBLCLK&&g_week.drill_click){g_week.drill_click=FALSE;return 0;}
    if(msg==WM_MOUSEMOVE&&!g_week.time){
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        LRESULT hit=SendMessageW(list,LB_ITEMFROMPOINT,0,lp);RECT r;
        WeekTipRow(!HIWORD(hit)&&LOWORD(hit)<g_week.count&&
            SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&r)!=LB_ERR&&PtInRect(&r,p)?(int)LOWORD(hit):-1);
    }
    if(msg==WM_MOUSEWHEEL||msg==WM_VSCROLL||msg==WM_KEYDOWN||msg==LB_RESETCONTENT||msg==LB_SETTOPINDEX)WeekTipRow(-1);
    if(msg==WM_MOUSEWHEEL){WeekScroll(wp);return 0;}
    if(msg==WM_VSCROLL||msg==WM_KEYDOWN)g_week.wheel_remainder=0;
    if(msg==WM_SETCURSOR||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK){
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(msg==WM_SETCURSOR){GetCursorPos(&p);ScreenToClient(list,&p);}
        LRESULT hit=SendMessageW(list,LB_ITEMFROMPOINT,0,MAKELPARAM(p.x,p.y));RECT r;
        RECT client;GetClientRect(list,&client);WeekGrid c=WeekColumns(client);
        if(!HIWORD(hit)&&LOWORD(hit)<g_week.count&&p.x>=c.key&&p.x<c.title-Wk(5)&&
           SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&r)!=LB_ERR&&PtInRect(&r,p)){
            if(msg==WM_SETCURSOR){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
            if(msg==WM_LBUTTONDOWN){
                g_week.drill_click=WeekGroups();
                SetFocus(list);SendMessageW(list,LB_SETCURSEL,LOWORD(hit),0);WeekOpenIssue();
            }
            return 0;
        }
    }
    return DefSubclassProc(list,msg,wp,lp);
}
static COLORREF WeekDoneBar(void){return g_dark?RGB(76,197,158):RGB(20,131,94);}
static COLORREF WeekCanceledBar(void){return g_dark?RGB(154,224,172):RGB(90,180,123);}
#include "native_week_overview.h"

static void WeekLayout(void)
{
    HWND w=g_week_window;RECT c;GetClientRect(w,&c);
    if(g_week.metrics_tip){
        SendMessageW(g_week.metrics_tip,TTM_POP,0,0);
        for(int row=0;row<WEEK_METRIC_ROWS;row++){
            TOOLINFOW tool={.cbSize=sizeof(tool)-sizeof(void*),.hwnd=w,.uId=row+1};
            if(g_week.overview&&YearAvailable())tool.rect=WeekMetricRect(c,row);
            SendMessageW(g_week.metrics_tip,TTM_NEWTOOLRECTW,0,(LPARAM)&tool);
        }
        SendMessageW(g_week.metrics_tip,TTM_SETMAXTIPWIDTH,0,Wk(470));
    }
    int x=Wk(14),end=c.right-x,h=Wk(28);
    BOOL compact=c.right<Wk(720),list=!g_week.overview;
    int copy=Wk(compact?104:148),status=end-copy-Wk(compact?132:146);
    int issues=x+Wk(compact?62:80),clock=issues+Wk(compact?67:82),clockWidth=Wk(compact?102:126);
    PlacePlanControl(GetDlgItem(w,WEEK_SUM),x,Wk(12),issues-x-Wk(2),h,TRUE);
    PlacePlanControl(GetDlgItem(w,WEEK_ISSUES),issues,Wk(12),clock-issues-Wk(2),h,TRUE);
    PlacePlanControl(GetDlgItem(w,WEEK_TIME),clock,Wk(12),clockWidth,h,TRUE);
    YearLayout(w,c);
    PlacePlanControl(GetDlgItem(w,WEEK_COPY),end-copy,Wk(12),copy,h,list);
    PlacePlanControl(GetDlgItem(w,WEEK_STATUS),status,Wk(12),end-copy-status-Wk(6),h,list);
    RECT frame={clock+clockWidth+Wk(6),Wk(12),status-Wk(7),Wk(12)+h};
    g_week.search_frame=frame;
    BOOL typed=GetWindowTextLengthW(g_week.search)>0;
    int left=frame.left+HistoryScale(w,25),right=frame.right-Wk(typed?26:6);
    PlacePlanControl(g_week.search,left,frame.top+Wk(5),max(1,right-left),h-2*Wk(5),list);
    PlacePlanControl(GetDlgItem(w,IDC_CLEAR_SEARCH),frame.right-Wk(25),frame.top+Wk(3),Wk(22),h-2*Wk(3),list&&typed);
    const wchar_t *cue=g_week.time?(g_russian?L"Ключ или название":L"Task key or name"):
        (g_russian?L"Задача или репортёр":L"Issue or reporter");
    SendMessageW(g_week.search,EM_SETCUEBANNER,FALSE,(LPARAM)(right-left<Wk(144)?
        (g_russian?L"Поиск":L"Search"):cue));
    BOOL custom=g_week.period==SUMMARY_CUSTOM;
    int y=Wk(82+WeekExtra());
    int tasks=g_week.drilled?min(Wk(270),end-x-Wk(custom?378:326)):Wk(106);
    PlacePlanControl(GetDlgItem(w,WEEK_TASKS),x,y,tasks,h,list&&!g_week.time);
    PlacePlanControl(GetDlgItem(w,WEEK_REPORTERS),x+tasks+Wk(4),y,Wk(126),h,list&&!g_week.time);
    PlacePlanControl(GetDlgItem(w,WEEK_DATES),end-Wk(190),y,Wk(190),h,list&&!custom);
    int field=Wk(106),gap=Wk(22);
    PlacePlanControl(GetDlgItem(w,WEEK_FROM),end-2*field-gap,y,field,h,list&&custom);
    PlacePlanControl(GetDlgItem(w,WEEK_TO),end-field,y,field,h,list&&custom);
    for(int i=0;i<8;i++){
        int a=x+(end-x)*i/8,b=x+(end-x)*(i+1)/8;
        PlacePlanControl(GetDlgItem(w,WEEK_ALL+i),a,Wk(83),b-a-(i==7?0:Wk(3)),h,WeekDays());
    }
    for(int i=0;i<5;i++){
        int a=x+(end-x)*i/5,b=x+(end-x)*(i+1)/5;
        PlacePlanControl(GetDlgItem(w,SUMMARY_WEEK+i),a,Wk(49),b-a-(i==4?0:Wk(3)),h,list);
    }
    int top=Wk(WEEK_LIST_TOP+WeekExtra());
    PlacePlanControl(g_week.list,x,top,end-x,max(1,c.bottom-top-Wk(WeekFooter())),list&&g_week.count>0);
    RedrawWindow(w,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
static void WeekFontsFree(void)
{
    DeleteObject(g_week.font);DeleteObject(g_week.small);DeleteObject(g_week.strong);DeleteObject(g_week.number);
}
static HFONT WeekFont(int size,int weight)
{
    return CreateFontW(-Wk(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
}
static void WeekCopyCaption(void)
{
    SetDlgItemTextW(g_week_window,WEEK_COPY,g_russian?L"Скопировать отчёт":L"Copy report");
}
static void WeekRebuild(BOOL reset);
static void RefreshWeek(void)
{
    HWND w=g_week_window;if(!w||!g_week.list)return;
    WeekView *v=&g_week;HWND list=v->list;
    SYSTEMTIME now;GetLocalTime(&now);
    SummaryDates(v,now);
    if(!v->time)WeekEnsureHistory();
    if(!v->font||v->dpi!=GetDpiForWindow(w)||v->density!=g_density){
        WeekFontsFree();v->dpi=GetDpiForWindow(w);v->density=g_density;
        v->number=WeekFont(22,FW_SEMIBOLD);v->font=WeekFont(13,FW_NORMAL);v->strong=WeekFont(13,FW_SEMIBOLD);v->small=WeekFont(12,FW_NORMAL);
        for(int id=WEEK_SUM;id<=YEAR_DEC;id++)SendDlgItemMessageW(w,id,WM_SETFONT,(WPARAM)v->font,FALSE);
        SendMessageW(list,LB_SETITEMHEIGHT,0,Wk(WEEK_ROW_HEIGHT));
    }
    ApplyWindowCaptionTheme(w);SetWindowTheme(list,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTextW(w,g_russian?L"Jira Tasklet · Статистика":L"Jira Tasklet · Statistics");
    SetDlgItemTextW(w,WEEK_SUM,g_russian?L"Сводка":L"Summary");
    SetDlgItemTextW(w,WEEK_ISSUES,g_russian?L"Задачи":L"Tasks");
    SetDlgItemTextW(w,WEEK_TIME,g_russian?L"Учёт в Tasklet":L"Tasklet tracking");
    SetWindowTheme(v->search,g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    SetDlgItemTextW(w,IDC_CLEAR_SEARCH,g_russian?L"Очистить поиск":L"Clear search");
    WeekCopyCaption();
    SetDlgItemTextW(w,WEEK_STATUS,WeekModeLabel(v->mode));
    if(v->period==SUMMARY_CUSTOM){
        v->setting_dates=TRUE;
        SYSTEMTIME limits[]={PlanDate(PlanIso(L"1900-01-01")),PlanDate(v->today)};
        for(int id=WEEK_FROM;id<=WEEK_TO;id++){
            SYSTEMTIME date=PlanDate(id==WEEK_FROM?v->custom_from:v->custom_to);
            SYSTEMTIME current;
            SendDlgItemMessageW(w,id,DTM_SETRANGE,GDTR_MIN|GDTR_MAX,(LPARAM)limits);
            if(SendDlgItemMessageW(w,id,DTM_GETSYSTEMTIME,0,(LPARAM)&current)!=GDT_VALID||PlanDay(current)!=PlanDay(date))
                SendDlgItemMessageW(w,id,DTM_SETSYSTEMTIME,GDT_VALID,(LPARAM)&date);
            SetWindowTheme(GetDlgItem(w,id),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        }
        v->setting_dates=FALSE;
    }
    for(int id=SUMMARY_WEEK;id<=SUMMARY_YEAR;id++)SetDlgItemTextW(w,id,SummaryLabel(id));
    wchar_t range[48];WeekRange(v,range);SetDlgItemTextW(w,WEEK_DATES,range);
    SetDlgItemTextW(w,WEEK_ALL,g_russian?L"Все дни":L"All days");
    const wchar_t *ru[]={L"Пн",L"Вт",L"Ср",L"Чт",L"Пт",L"Сб",L"Вс"};
    const wchar_t *en[]={L"Mon",L"Tue",L"Wed",L"Thu",L"Fri",L"Sat",L"Sun"};
    for(int i=0;i<7;i++){
        wchar_t label[32];SYSTEMTIME d=PlanDate(v->first+i);
        swprintf(label,32,L"%ls %02u",g_russian?ru[i]:en[i],d.wDay);
        SetDlgItemTextW(w,WEEK_MON+i,label);
        EnableWindow(GetDlgItem(w,WEEK_MON+i),v->first+i<=v->today);
    }
    WeekRebuild(FALSE);
}
static void WeekRebuild(BOOL reset)
{
    WeekView *v=&g_week;HWND list=v->list,w=g_week_window;
    int selected=reset?-1:(int)SendMessageW(list,LB_GETCURSEL,0,0),top=reset?0:(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    v->wheel_remainder=0;
    wchar_t key[80]=L"";
    if(selected>=0&&selected<v->count)wcscpy_s(key,80,v->rows[selected].key);
    SendMessageW(list,WM_SETREDRAW,FALSE,0);SendMessageW(list,LB_RESETCONTENT,0,0);
    WeekCollect();
    if(v->overview)YearLabels(w);
    if(!v->time){
        wchar_t tasks[300];
        if(v->drilled)swprintf(tasks,300,L"%ls · %d",WeekReporterName(&v->person),v->count);
        else swprintf(tasks,300,g_russian?L"Задачи  %d":L"Tasks  %d",v->task_count);
        SetDlgItemTextW(w,WEEK_TASKS,tasks);
        SetDlgItemTextW(w,WEEK_REPORTERS,g_russian?L"По репортёрам":L"By reporter");
    }
    SendMessageW(list,LB_INITSTORAGE,v->count,256*v->count);
    HDC measure=v->time?GetDC(list):NULL;v->title_width=0;
    for(int i=0;i<v->count;i++){
        wchar_t label[1550],duration[32];WeekRow *row=&v->rows[i];WeekDuration(row->ms,duration);
        if(measure){int width=PlanTextWidth(measure,v->font,row->title);v->title_width=max(v->title_width,width);}
        if(WeekGroups())WeekGroupLabel(row,i+1,label,_countof(label));
        else swprintf(label,_countof(label),L"%d. %ls · %ls · %ls%ls%ls",i+1,row->key,row->title,v->time?duration:row->status,
            row->reporter.display[0]?L" · ":L"",row->reporter.display);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)label);
        if(key[0]&&!wcscmp(row->key,key))SendMessageW(list,LB_SETCURSEL,i,0);
    }
    if(measure)ReleaseDC(list,measure);
    SendMessageW(list,LB_SETTOPINDEX,max(0,min(top,v->count-1)),0);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    EnableWindow(GetDlgItem(w,WEEK_COPY),v->count>0&&(v->time||!g_history_request||!v->unknown));WeekLayout();
}
static void WeekClearSearch(void)
{
    SetWindowTextW(g_week.search,L"");SetFocus(g_week.search);
}
static void WeekCancel(void)
{
    if(g_week.overview){DestroyWindow(g_week_window);return;}
    if(GetWindowTextLengthW(g_week.search))WeekClearSearch();
    else if(!g_week.time&&g_week.drilled)SendDlgItemMessageW(g_week_window,WEEK_REPORTERS,BM_CLICK,0,0);
    else DestroyWindow(g_week_window);
}

static void WeekHeadings(HDC dc,int x,int top)
{
    RECT client;GetClientRect(g_week.list,&client);OffsetRect(&client,x,0);
    WeekGrid c=WeekColumns(client);int y=Wk(110+WeekExtra());
    HFONT font=g_week.small;COLORREF ink=MutedColor();
    PlanText(dc,(RECT){x,y,c.number,top},L"#",font,ink,DT_RIGHT);
    if(WeekGroups()){
        PlanText(dc,(RECT){c.key,y,c.title,top},g_russian?L"РЕПОРТЁР":L"REPORTER",font,ink,DT_LEFT);
        PlanText(dc,(RECT){c.title,y,c.reporter,top},L"Done",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.reporter,y,c.created,top},L"Canceled",font,ink,DT_CENTER);
        if(g_week.other)PlanText(dc,(RECT){c.created,y,c.status,top},g_russian?L"Другие":L"Other",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.status,y,c.value,top},g_russian?L"Всего":L"Total",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.value+Wk(8),y,c.end,top},WeekShareTitle(),font,ink,DT_LEFT);
        return;
    }
    PlanText(dc,(RECT){c.key,y,c.title,top},g_russian?L"ЗАДАЧА":L"TASK",font,ink,DT_LEFT);
    PlanText(dc,(RECT){c.title,y,g_week.time?c.created:c.reporter,top},g_russian?L"НАЗВАНИЕ":L"NAME",font,ink,DT_LEFT);
    if(g_week.time){
        PlanText(dc,(RECT){c.created,y,c.status-Wk(18),top},g_russian?L"УЧТЕНО":L"TRACKED",font,ink,DT_RIGHT);
        PlanText(dc,(RECT){c.status,y,c.end,top},g_russian?L"ДОЛЯ ВРЕМЕНИ":L"SHARE OF TIME",font,ink,DT_LEFT);
    }else{
        PlanText(dc,(RECT){c.reporter,y,c.created,top},g_russian?L"РЕПОРТЁР":L"REPORTER",font,ink,DT_LEFT);
        if(c.created<c.status)PlanText(dc,(RECT){c.created,y,c.status,top},g_russian?L"СОЗДАНА":L"CREATED",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.status,y,c.value,top},g_russian?L"СТАТУС":L"STATUS",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.value,y,c.end,top},g_russian?L"ЗАВЕРШЕНА":L"COMPLETED",font,ink,DT_RIGHT);
    }
}
static void WeekPaint(HDC dc,RECT c)
{
    WeekView *v=&g_week;
    int x=Wk(14),end=c.right-x,top=Wk(WEEK_LIST_TOP+WeekExtra());
    wchar_t label[256];
    PlanFill(dc,c,WindowColor());
    if(v->overview){YearPaint(dc,c);goto footer;}
    PaintTaskletSearchFrame(g_week_window,dc,v->search_frame,v->search);
    if(v->time)WeekCounts(label);
    if(!g_clock.header.scope)label[0]=0;
    int y=Wk(82+WeekExtra()),bottom=Wk(110+WeekExtra());
    BOOL custom=v->period==SUMMARY_CUSTOM;
    if(custom){
        int mid=end-Wk(106)-Wk(22)/2,cy=y+Wk(28)/2;
        PlanFill(dc,(RECT){mid-Wk(4),cy,mid+Wk(4),cy+1},MutedColor());
    }
    int limit=end-Wk(custom?244:192);
    if(v->time)PlanText(dc,(RECT){x,y,limit,bottom},label,v->strong,TextColor(),DT_LEFT);
    if(v->count)WeekHeadings(dc,x,top);
    if(!v->count){
        RECT empty={x,top,end,c.bottom-Wk(WeekFooter())};PlanFill(dc,empty,PanelColor());
        const wchar_t *msg=!g_clock.header.scope?(g_russian?L"Нужна успешная синхронизация с Jira":L"Sync with Jira to see statistics"):
            !v->time&&g_history_request?(g_russian?L"Загружаем историю Jira…":L"Loading Jira history…"):
            v->query[0]?(g_russian?L"Нет совпадений за выбранный период":L"No matches in this period"):
            v->time?(g_russian?L"За этот период время не записано":L"No time tracked for this period"):
            (g_russian?L"За этот период нет задач для сводки":L"No tasks to report for this period");
        PlanText(dc,empty,msg,v->font,MutedColor(),DT_CENTER);
    }
footer:
    if(!v->time&&!WeekSummaryWarning())return;
    const wchar_t *state;
    if(v->unknown<0)state=g_russian?L"Не удалось собрать сводку":L"Could not build the report";
    else if(!g_clock.header.scope)state=g_russian?L"Нет данных аккаунта Jira":L"No Jira account data";
    else if(g_clock.unreadable)state=g_russian?L"Не удалось прочитать файл времени. Учёт остановлен.":L"Cannot read time data. Tracking stopped.";
    else if(g_clock.save_error)state=g_russian?L"Не удалось сохранить время. Повторим автоматически.":L"Could not save time. Will retry.";
    else if(g_jira_stale)state=g_russian?L"Данные Jira устарели. Учёт приостановлен.":L"Jira data is out of date. Tracking paused.";
    else if(g_status_sync_warning||g_switch_sync.count)state=g_russian?L"Учёт на паузе до подтверждения статуса в Jira":L"Tracking paused until Jira confirms the status";
    else if(g_clock.ambiguous)state=g_russian?L"Учёт на паузе. Несколько задач In Progress.":L"Paused. More than one task is In Progress.";
    else if(g_clock.idle)state=g_russian?L"Автопауза из-за бездействия":L"Tracking paused due to inactivity";
    else if(g_clock.slot>=0){
        swprintf(label,256,g_russian?L"Сейчас учитывается время · %ls":L"Tracking now · %ls",g_clock.entries[g_clock.slot].key);state=label;
    }else state=g_russian?L"Учёт начнётся, когда одна задача будет In Progress":L"Tracking starts with one task In Progress";
    const wchar_t *hint=state;
    if(v->time){
        PlanText(dc,(RECT){x,c.bottom-Wk(60),end,c.bottom-Wk(33)},state,v->font,TextColor(),DT_LEFT);
        hint=L"";
        if(g_clock.header.scope){WeekLocalNote(label);hint=label;}
    }
    if(v->unknown>0){
        swprintf(label,256,g_russian?L"Нет даты завершения в Jira у задач: %d.":L"No completion date in Jira for %d tasks.",v->unknown);
        hint=g_history_request?(g_russian?L"Загружаем историю Jira…":L"Loading Jira history…"):label;
    }
    PlanText(dc,(RECT){x,c.bottom-Wk(34),end,c.bottom-Wk(7)},hint,v->small,MutedColor(),DT_LEFT);
}
static void WeekDraw(const DRAWITEMSTRUCT *d)
{
    HDC dc=d->hDC;RECT r=d->rcItem;int id=d->CtlID;
    if(id==WEEK_ROWS){
        if(d->itemID>=(UINT)g_week.count)return;
        WeekRow *row=&g_week.rows[d->itemID];int mid=(r.top+r.bottom)/2;
        PlanFill(dc,r,(d->itemState&ODS_SELECTED)?PopoverHeaderColor():PanelColor());
        PlanFill(dc,(RECT){r.left,r.bottom-1,r.right,r.bottom},BorderColor());
        WeekGrid c=WeekColumns(r);wchar_t value[32];
        swprintf(value,32,L"%u",d->itemID+1);
        PlanText(dc,(RECT){r.left,r.top,c.number,r.bottom},value,g_week.small,MutedColor(),DT_RIGHT);
        if(WeekGroups()){
            PlanText(dc,(RECT){c.key,r.top,c.title-Wk(5),r.bottom},WeekReporterName(&row->reporter),g_week.font,AccentColor(),DT_LEFT);
            int total=row->completed+row->canceled+row->other;
            int counts[]={row->completed,row->canceled,row->other,total};
            int edges[]={c.title,c.reporter,c.created,c.status,c.value};
            for(int i=0;i<4;i++){
                if(edges[i]==edges[i+1])continue;
                swprintf(value,32,L"%d",counts[i]);
                PlanText(dc,(RECT){edges[i],r.top,edges[i+1],r.bottom},value,i==0?g_week.strong:g_week.font,
                    i==1||i==2?MutedColor():TextColor(),DT_CENTER);
            }
            int part,base;WeekGroupShare(row,&part,&base,value);
            RECT track={c.value+Wk(8),mid-Wk(3),c.end-Wk(60),mid+Wk(3)};
            PlanPill(dc,track,ProgressBlend(PanelColor(),MutedColor(),0.13),Wk(6));
            if(part&&base){
                track.right=track.left+max(2,MulDiv(track.right-track.left,part,base));
                PlanPill(dc,track,g_week.completed?WeekDoneBar():g_week.canceled?WeekCanceledBar():MutedColor(),Wk(6));
            }
            PlanText(dc,(RECT){track.right,r.top,c.end,r.bottom},value,g_week.font,TextColor(),DT_RIGHT);
            return;
        }
        PlanText(dc,(RECT){c.key,r.top,c.title-Wk(5),r.bottom},row->key,g_week.font,AccentColor(),DT_LEFT);
        PlanText(dc,(RECT){c.title,r.top,(g_week.time?c.created:c.reporter)-Wk(8),r.bottom},row->title,g_week.font,TextColor(),DT_LEFT);
        if(g_week.time){
            WeekDuration(row->ms,value);
            PlanText(dc,(RECT){c.created,r.top,c.status-Wk(18),r.bottom},value,g_week.font,TextColor(),DT_RIGHT);
            RECT bar={c.status,mid-Wk(3),c.value,mid+Wk(3)};
            int width=bar.right-bar.left;
            if(width>0&&g_week.total){
                PlanPill(dc,bar,g_dark?RGB(64,68,76):RGB(225,232,241),Wk(6));
                bar.right=bar.left+max(2,(int)((row->ms*width+g_week.total/2)/g_week.total));
                PlanPill(dc,bar,AccentColor(),Wk(6));
            }
            WeekShare(row->ms,g_week.total,value);
        }else{
            PlanText(dc,(RECT){c.reporter,r.top,c.created-Wk(6),r.bottom},row->reporter.display[0]?row->reporter.display:L"—",g_week.font,MutedColor(),DT_LEFT);
            if(c.created<c.status){
                PlanStamp(row->created,value);
                PlanText(dc,(RECT){c.created,r.top,c.status,r.bottom},value,g_week.font,MutedColor(),DT_CENTER);
            }
            int width=min(c.value-c.status-Wk(6),PlanTextWidth(dc,g_week.font,row->status)+Wk(16));
            int left=(c.status+c.value-width)/2;
            RECT pill={left,mid-Wk(10),left+width,mid+Wk(10)};
            PlanPill(dc,pill,row->fill,Wk(20));InflateRect(&pill,-Wk(5),0);
            PlanText(dc,pill,row->status,g_week.font,row->ink,DT_CENTER);
            PlanStamp(row->day,value);
        }
        PlanText(dc,(RECT){c.value,r.top,c.end,r.bottom},value,g_week.font,g_week.time?TextColor():MutedColor(),DT_RIGHT);
    }else{
        BOOL disabled=(d->itemState&ODS_DISABLED)!=0,hot=!disabled&&(g_hover_button==d->hwndItem||(d->itemState&ODS_SELECTED));
        if(id>=YEAR_DONE&&id<=YEAR_DEC){YearDrawControl(d,hot);return;}
        BOOL on=id==(g_week.overview?WEEK_SUM:g_week.time?WEEK_TIME:WEEK_ISSUES)||id==g_week.period||(WeekDays()&&id==WEEK_MON+g_week.filter)||
            (id==WEEK_STATUS&&g_week.mode!=(g_week.time?STAT_ALL:STAT_CLOSED))||
            id==(g_week.by_reporter?WEEK_REPORTERS:WEEK_TASKS);
        PlanFill(dc,r,WindowColor());
        if(id==WEEK_DATES||id==WEEK_STATUS){
            if(id==WEEK_STATUS){
                PlanPill(dc,r,on||hot?AccentColor():BorderColor(),Wk(7));InflateRect(&r,-1,-1);
                PlanPill(dc,r,on||hot?PopoverHeaderColor():PanelColor(),Wk(6));
            }
            int x=r.right-Wk(7),y=(r.top+r.bottom)/2;
            COLORREF ink=hot||on?AccentColor():id==WEEK_STATUS?TextColor():MutedColor();
            wchar_t range[48];GetWindowTextW(d->hwndItem,range,48);
            PlanText(dc,(RECT){r.left,r.top,r.right-Wk(18),r.bottom},range,g_week.font,ink,id==WEEK_STATUS?DT_CENTER:DT_RIGHT);
            POINT arrow[]={{x-Wk(3),y-Wk(1)},{x,y+Wk(2)},{x+Wk(3),y-Wk(1)}};
            HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ink);
            Polyline(dc,arrow,3);SelectObject(dc,old);
        }else if(id==WEEK_TASKS||id==WEEK_REPORTERS){
            if(on)PlanFill(dc,(RECT){r.left,r.bottom-Wk(2),r.right,r.bottom},AccentColor());
            if(id==WEEK_TASKS&&g_week.drilled){
                PlanText(dc,(RECT){r.right-Wk(19),r.top,r.right,r.bottom},L"×",g_week.font,AccentColor(),DT_CENTER);
                r.right-=Wk(19);
            }
        }else if(id==WEEK_SUM||id==WEEK_ISSUES||id==WEEK_TIME){
            if(on)PlanFill(dc,(RECT){r.left,r.bottom-Wk(2),r.right,r.bottom},AccentColor());
        }else if(id>=SUMMARY_WEEK&&id<=SUMMARY_YEAR){
            if(on||hot)PlanPill(dc,r,ProgressBlend(WindowColor(),AccentColor(),on?0.13:0.06),Wk(8));
        }else{
            PlanPill(dc,r,hot||on?AccentColor():BorderColor(),Wk(7));
            InflateRect(&r,-1,-1);PlanPill(dc,r,hot||on?PopoverHeaderColor():PanelColor(),Wk(6));
        }
        if(id!=WEEK_DATES&&id!=WEEK_STATUS){
            wchar_t label[300];GetWindowTextW(d->hwndItem,label,_countof(label));
            if(id==WEEK_COPY&&r.right-r.left<Wk(125)&&!wcscmp(label,L"Скопировать отчёт"))wcscpy_s(label,64,L"Копировать");
            PlanText(dc,r,label,on?g_week.strong:g_week.font,disabled?MutedColor():on||hot||id==WEEK_COPY?AccentColor():TextColor(),DT_CENTER);
        }
        if((d->itemState&ODS_FOCUS)&&g_keyboard_button==d->hwndItem){
            InflateRect(&r,-Wk(2),-Wk(2));DrawFocusRect(dc,&r);
        }
    }
}
/* Update numbers in place, keeping selection, focus and scroll position. */
static void WeekUpdateTime(void)
{
    SYSTEMTIME now;GetLocalTime(&now);
    if(g_week.today!=PlanDay(now)){RefreshWeek();return;}
    if(!g_week.time||!WeekCurrent(&g_week)||(g_week.filter>=0&&g_week.first+g_week.filter!=g_week.today))return;
    WeekEntry *e=g_clock.slot>=0?&g_clock.entries[g_clock.slot]:NULL;
    BOOL found=FALSE,changed=FALSE;
    for(int i=0;i<g_week.count;i++){
        WeekRow *row=g_week.rows+i;
        if(e&&!_wcsicmp(row->key,e->key)){
            ULONGLONG ms=0;
            for(DWORD j=0;j<g_clock.header.count;j++){
                WeekEntry *other=g_clock.entries+j;
                if(other->day>=g_week.first&&other->day<=g_week.last&&(g_week.filter<0||other->day==e->day)&&!_wcsicmp(e->key,other->key))ms+=other->ms;
            }
            g_week.total=g_week.total-row->ms+ms;row->ms=ms;found=changed=TRUE;
            if(i>0&&WeekOrder(row-1,row)>0){RefreshWeek();return;}
            break;
        }
    }
    if(e&&!found&&e->ms){
        int task=TaskByKey(e->key);
        if(WeekAccept(task)&&WeekMatchesText(e->key,WeekEntryTitle(e,task))){WeekRebuild(FALSE);return;}
    }
    if(changed){InvalidateRect(g_week.list,NULL,FALSE);InvalidateRect(g_week_window,NULL,FALSE);}
}
static void WeekChangeDate(int id,int day)
{
    if(day<=0||day>g_week.today)return;
    if(id==WEEK_FROM){
        g_week.custom_from=day;g_week.custom_to=max(day,g_week.custom_to);
    }else{
        g_week.custom_to=day;g_week.custom_from=min(day,g_week.custom_from);
    }
    WeekStoreDates();RefreshWeek();
}
static LRESULT CALLBACK WeekProc(HWND w,UINT msg,WPARAM wp,LPARAM lp)
{
    switch(msg){
    case WM_CREATE:
        g_week_window=w;g_week=(WeekView){.dpi=GetDpiForWindow(w),.filter=-1,.period=WeekSavedPeriod(),
            .mode=STAT_CLOSED,.other_mode=STAT_ALL,.tip_row=-1,.overview=TRUE};
        WeekLoadDates();
        for(int i=0;i<g_work_size;i++)if(!g_work_cache[i].complete)g_work_cache[i].id[0]=0;
        INITCOMMONCONTROLSEX init={sizeof(init),ICC_DATE_CLASSES};InitCommonControlsEx(&init);
        for(int i=WEEK_FROM;i<=WEEK_TO;i++){
            HWND picker=CreateWindowExW(0,DATETIMEPICK_CLASSW,L"",WS_CHILD|WS_TABSTOP|DTS_SHORTDATEFORMAT,
                0,0,0,0,w,(HMENU)(INT_PTR)i,g_instance,NULL);
            if(!picker)return -1;
            SendMessageW(picker,DTM_SETFORMATW,0,(LPARAM)L"'   'dd.MM.yyyy");
        }
        for(int i=WEEK_SUM;i<=WEEK_STATUS;i++)if(!CreateOwnerButton(w,i,L""))return -1;
        for(int i=WEEK_TASKS;i<=YEAR_DEC;i++)if(!CreateOwnerButton(w,i,L""))return -1;
        g_week.search=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,w,(HMENU)WEEK_SEARCH,g_instance,NULL);
        if(!g_week.search||!CreateOwnerButton(w,IDC_CLEAR_SEARCH,L""))return -1;
        SendMessageW(g_week.search,EM_SETLIMITTEXT,255,0);
        for(int i=WEEK_ALL;i<WEEK_ROWS;i++)if(!CreateOwnerButton(w,i,L""))return -1;
        for(int i=SUMMARY_WEEK;i<=SUMMARY_YEAR;i++)if(!CreateOwnerButton(w,i,L""))return -1;
        g_week.list=CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD|WS_TABSTOP|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|
            LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL,0,0,0,0,w,(HMENU)WEEK_ROWS,g_instance,NULL);
        if(!g_week.list)return -1;
        SetWindowSubclass(g_week.list,WeekListProc,1,0);
        g_week.metrics_tip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,NULL,
            WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,0,0,0,0,w,NULL,g_instance,NULL);
        if(g_week.metrics_tip){
            TOOLINFOW tool={.cbSize=sizeof(tool)-sizeof(void*),.hwnd=w,.uId=1,.uFlags=TTF_SUBCLASS,.lpszText=LPSTR_TEXTCALLBACKW};
            for(tool.uId=1;tool.uId<=WEEK_METRIC_ROWS;tool.uId++)
                SendMessageW(g_week.metrics_tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            for(int i=YEAR_JAN;i<=YEAR_DEC;i++){
                tool.uId=(UINT_PTR)GetDlgItem(w,i);tool.uFlags=TTF_SUBCLASS|TTF_IDISHWND;
                SendMessageW(g_week.metrics_tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            }
            tool.uId=(UINT_PTR)g_week.list;tool.uFlags=TTF_SUBCLASS|TTF_IDISHWND;
            SendMessageW(g_week.metrics_tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            SendMessageW(g_week.metrics_tip,TTM_SETDELAYTIME,TTDT_AUTOPOP,15000);
        }
        RefreshWeek();SetTimer(w,1,1000,NULL);return 0;
    case WM_GETMINMAXINFO:{
        MINMAXINFO *m=(MINMAXINFO*)lp;int dpi=GetDpiForWindow(w);
        m->ptMinTrackSize=(POINT){MulDiv(640,dpi,96),MulDiv(448,dpi,96)};return 0;
    }
    case WM_SIZE:if(g_week.list&&wp!=SIZE_MINIMIZED)WeekLayout();return 0;
    case WM_DPICHANGED:{
        RECT *r=(RECT*)lp;SetWindowPos(w,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS);
        RefreshWeek();return 0;
    }
    case WM_NOTIFY:{
        NMHDR *note=(NMHDR*)lp;
        if(note->hwndFrom==g_week.metrics_tip&&note->code==TTN_GETDISPINFOW&&(note->idFrom>WEEK_METRIC_ROWS)){
            int id=GetDlgCtrlID((HWND)note->idFrom);
            if(id>=YEAR_JAN&&id<=YEAR_DEC){
                ((NMTTDISPINFOW*)lp)->lpszText=(LPWSTR)YearMonthTip(id-YEAR_JAN+1);return 0;
            }
        }
        if(note->hwndFrom==g_week.metrics_tip&&note->code==TTN_GETDISPINFOW&&note->idFrom==(UINT_PTR)g_week.list){
            ((NMTTDISPINFOW*)lp)->lpszText=WeekRowTip();
            return 0;
        }
        if(note->hwndFrom==g_week.metrics_tip&&note->code==TTN_GETDISPINFOW&&note->idFrom>=1&&note->idFrom<=WEEK_METRIC_ROWS){
            ((NMTTDISPINFOW*)lp)->lpszText=WeekMetricsText((int)note->idFrom-1);
            return 0;
        }
        if(!g_week.setting_dates&&g_week.period==SUMMARY_CUSTOM&&(note->idFrom==WEEK_FROM||note->idFrom==WEEK_TO)
           &&note->code==DTN_DATETIMECHANGE){
            NMDATETIMECHANGE *change=(NMDATETIMECHANGE*)lp;
            if(change->dwFlags==GDT_VALID)WeekChangeDate((int)note->idFrom,PlanDay(change->st));
        }
        return 0;
    }
    case WM_MOUSEWHEEL:if(!g_week.overview)WeekScroll(wp);return 0;
    case WM_TIMER:
        if(wp==2){KillTimer(w,2);WeekCopyCaption();}
        else if(!IsIconic(w))WeekUpdateTime();
        return 0;
    case WM_MEASUREITEM:
        if(MeasureNativeMenuItem(w,(MEASUREITEMSTRUCT*)lp))return TRUE;
        ((MEASUREITEMSTRUCT*)lp)->itemHeight=Wk(WEEK_ROW_HEIGHT);return TRUE;
    case WM_DRAWITEM:
        if(((DRAWITEMSTRUCT*)lp)->CtlType==ODT_MENU)DrawNativeMenuItem((DRAWITEMSTRUCT*)lp);
        else if(wp==IDC_CLEAR_SEARCH)DrawOwnerButton((DRAWITEMSTRUCT*)lp);
        else WeekDraw((DRAWITEMSTRUCT*)lp);
        return TRUE;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp,TextColor());SetBkColor((HDC)wp,PanelColor());return (LRESULT)g_panel_brush;
    case WM_CTLCOLORLISTBOX:
        SetBkColor((HDC)wp,PanelColor());SetDCBrushColor((HDC)wp,PanelColor());return (LRESULT)GetStockObject(DC_BRUSH);
    case WM_ERASEBKGND:return TRUE;
    case WM_PRINTCLIENT:{RECT c;GetClientRect(w,&c);WeekPaint((HDC)wp,c);return 0;}
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT c;GetClientRect(w,&c);
        WeekPaint(dc,c);EndPaint(w,&ps);return 0;
    }
    case WM_COMMAND:{
        int id=LOWORD(wp);
        if(id==IDCANCEL){WeekCancel();return 0;}
        if(id==WEEK_SEARCH){
            if(HIWORD(wp)==EN_CHANGE&&g_week.list&&!g_week.opening){
                GetWindowTextW(g_week.search,g_week.query,256);
                StrTrimW(g_week.query,L" \t\r\n");
                WeekRebuild(TRUE);
            }
            if(HIWORD(wp)==EN_SETFOCUS||HIWORD(wp)==EN_KILLFOCUS)InvalidateRect(w,&g_week.search_frame,FALSE);
            return 0;
        }
        if(id==IDC_CLEAR_SEARCH&&HIWORD(wp)==BN_CLICKED){WeekClearSearch();return 0;}
        if(id==WEEK_ROWS){if(HIWORD(wp)==LBN_DBLCLK)WeekOpenIssue();return 0;}
        if(HIWORD(wp)!=BN_CLICKED)return 0;
        if(id==WEEK_COPY){
            if(!IsWindowEnabled(GetDlgItem(w,id)))return 0;
            wchar_t *report=WeekReport();BOOL ok=report&&CopyTextToClipboard(report);free(report);
            SetDlgItemTextW(w,id,ok?(g_russian?L"Скопировано":L"Copied"):(g_russian?L"Ошибка копирования":L"Copy failed"));
            SetTimer(w,2,2000,NULL);return 0;
        }
        if(id>=YEAR_DONE&&id<=YEAR_BOTH)g_week.metric=id-YEAR_DONE;
        else if(id>=YEAR_JAN&&id<=YEAR_DEC){
            int m=id-YEAR_JAN+1;if(!YearHasMonth(m))return 0;
            g_week.month=g_week.month==m?0:m;
        }else if(id==YEAR_RESET)g_week.month=0;
        else if(id==YEAR_SHOW){
            g_week.overview=g_week.by_reporter=g_week.drilled=FALSE;
            g_week.period=g_week.month?SUMMARY_MONTH:SUMMARY_YEAR;
            g_week.summary_back=g_week.month?PlanDate(g_week.today).wMonth-g_week.month:0;
            g_week.time_back=0;g_week.filter=-1;
            g_week.mode=g_week.metric==WEEK_METRIC_DONE?STAT_DONE:g_week.metric==WEEK_METRIC_CANCELED?STAT_CANCELED:STAT_PAIR;
            g_week.opening=TRUE;SetWindowTextW(g_week.search,L"");g_week.query[0]=0;g_week.opening=FALSE;
            SetFocus(GetDlgItem(w,WEEK_ISSUES));
        }else if(id==WEEK_TASKS||id==WEEK_REPORTERS){
            g_week.by_reporter=id==WEEK_REPORTERS;
            g_week.drilled=FALSE;g_week.person=(JiraReporter){0};
        }else if(id==WEEK_STATUS){
            HMENU menu=CreateNativeMenu();if(!menu)return 0;
            for(int i=0;i<STAT_MODES;i++)AddNativeMenuItem(menu,i==g_week.mode?MF_CHECKED:0,i+1,WeekModeLabel(i));
            RECT r;GetWindowRect(GetDlgItem(w,id),&r);
            int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,r.left,r.bottom,0,w,NULL);
            DestroyNativeMenu(menu);
            if(choice<1||choice>STAT_MODES||w!=g_week_window)return 0;
            g_week.mode=choice-1;
        }else if(id==WEEK_TIME||id==WEEK_SUM||id==WEEK_ISSUES){
            g_week.overview=id==WEEK_SUM;
            if(g_week.time!=(id==WEEK_TIME)){
                int previous=g_week.mode;g_week.mode=g_week.other_mode;g_week.other_mode=previous;
                g_week.time=id==WEEK_TIME;
            }
        }
        else if(id>=SUMMARY_WEEK&&id<=SUMMARY_YEAR){
            g_week.period=id;g_week.summary_back=g_week.time_back=0;g_week.filter=-1;
            WeekSavePeriod(id);
        }
        else if(id>=WEEK_ALL&&id<=WEEK_SUN&&WeekDays())g_week.filter=id-WEEK_MON;
        else if(id==WEEK_DATES&&g_week.period!=SUMMARY_CUSTOM){
            int selected=WeekPickDates(w);
            if(selected<0||w!=g_week_window)return 0;
            int *back=g_week.time?&g_week.time_back:&g_week.summary_back;
            *back=selected;
            if(g_week.time)g_week.filter=-1;
        }else return 0;
        SendMessageW(g_week.list,LB_SETCURSEL,-1,0);
        SendMessageW(g_week.list,LB_SETTOPINDEX,0,0);
        RefreshWeek();return 0;
    }
    case WM_DESTROY:
        WeekTick(TRUE);free(g_week.rows);WeekFontsFree();g_week=(WeekView){0};g_week_window=NULL;return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static void ShowWeek(void)
{
    if(g_update_handoff||g_allow_close)return;
    if(g_week_window){
        if(IsIconic(g_week_window))ShowWindow(g_week_window,SW_RESTORE);
        SetForegroundWindow(g_week_window);return;
    }
    WNDCLASSW wc={.hInstance=g_instance,.lpfnWndProc=WeekProc,.hCursor=LoadCursorW(NULL,IDC_ARROW),
        .hIcon=LoadAppIcon(FALSE),.lpszClassName=L"Tasklet.Week"};
    RegisterClassW(&wc);
    MONITORINFO info={sizeof(info)};
    if(!GetMonitorInfoW(MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST),&info))return;
    RECT work=info.rcWork;int width=work.right-work.left,height=work.bottom-work.top;
    int w=min(width,MulDiv(820,g_dpi,96)),h=min(height,MulDiv(540,g_dpi,96));
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        work.left+(width-w)/2,work.top+(height-h)/2,w,h,NULL,NULL,g_instance,NULL);
    if(window){ShowWindow(window,SW_SHOWNORMAL);SetFocus(GetDlgItem(window,WEEK_SUM));}
}
