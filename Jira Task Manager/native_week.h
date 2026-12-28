#include "native_week_time.h"
#include "native_week_history.h"

enum { WEEK_SUM=7200,WEEK_ISSUES,WEEK_TIME,WEEK_COPY,WEEK_STATUS,
    WEEK_TASKS=7207,WEEK_REPORTERS,WEEK_APPS,WEEK_DAY,WEEK_PERIOD,WEEK_DATES,WEEK_ROWS,
    SUMMARY_WEEK,SUMMARY_MONTH,SUMMARY_SIX,SUMMARY_CUSTOM,SUMMARY_YEAR,WEEK_FROM,WEEK_TO,WEEK_SEARCH,
    YEAR_PICK,YEAR_BOTH,YEAR_DONE,YEAR_CANCELED,YEAR_RESET,YEAR_SHOW,
    YEAR_JAN,YEAR_DEC=YEAR_JAN+11,YEAR_APPS,YEAR_REPORTERS,YEAR_OPEN_APP,YEAR_OPEN_REPORTER };
static int HistoryScale(HWND window,int pixels);
static void PaintTaskletSearchFrame(HWND window,HDC dc,RECT frame,HWND edit);
typedef struct WeekRate {
    int from,until,periods,completed,canceled;
} WeekRate;
typedef struct WeekYear {
    int year,first,until,done,canceled,other_closed;
    int start_month,full_months,months[12][2];
    int prior_first,prior_last,prior_total,prior_december[2];
    BOOL has_prior;
    BOOL missing_done,missing_canceled;
    WeekRate weekly,monthly;
} WeekYear;
typedef struct WeekRow {
    wchar_t key[80],title[1024],status[128],games[512];
    union {
        JiraReporter reporter;
        JiraReporter group; /* Same ID and label limits for reporter and application headers. */
    };
    int completed,canceled,other;
    int rank,first_task; /* Only group headers have a one-based rank. */
    int day,created;
    ULONGLONG ms;
    int task_index;
    COLORREF fill,ink;
} WeekRow;
typedef struct WeekBreakdown { wchar_t id[258],label[256]; int count; } WeekBreakdown;
enum { PANEL_APPS, PANEL_REPORTERS, PANEL_COUNT };
typedef struct WeekPanel { WeekBreakdown *rows; int count,wheel,hot,pressed; HWND list; } WeekPanel;
typedef struct WeekView {
    BOOL overview,opening;
    int selected_year,first_year; /* Zero selection follows the current calendar year. */
    int metric,month,peak,low,ceiling;
    WeekPanel panels[PANEL_COUNT];
    HFONT number;
    HWND list,search,metrics_tip;
    wchar_t metrics_text[1024];
    wchar_t row_tip[2304];
    int tip_row,other_mode;
    RECT search_frame;
    wchar_t query[256];
    BOOL jump_group;
    wchar_t group_id[258]; /* Stable key from the summary, including unnamed groups. */
    int wheel_remainder;
    WeekYear annual;
    int title_width;
    HFONT font,small,strong;
    int dpi,density,first,today,filter,count,done,unknown;
    int last,period,summary_back,time_back,custom_from,custom_to,mode;
    BOOL setting_dates;
    BOOL time;
    int grouping; /* WEEK_TASKS, WEEK_REPORTERS or WEEK_APPS */
    int sort_column;
    BOOL ascending;
    BOOL group_click;
    int *members; /* References to the sorted issues, one per distinct group and issue. */
    ULONGLONG reporter_scope;
    int expanded; /* One-based group rank, zero when collapsed. */
    WeekRow *issues;
    int task_count,completed,canceled,other;
    ULONGLONG total;
    WeekRow *rows;
} WeekView;
static WeekView g_week;
static int Wk(int n){return MulDiv(n,g_week.dpi*(g_density?100:90),9600);}
enum { WEEK_ROW_HEIGHT=28, WEEK_FILTER_Y=50, WEEK_LIST_TOP=106 };
enum { WEEK_METRIC_DONE, WEEK_METRIC_CANCELED, WEEK_METRIC_BOTH, WEEK_METRIC_ROWS };
enum { WEEK_METHOD_TIP=WEEK_METRIC_ROWS+1,WEEK_RATE_TIP };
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
enum { STAT_PAIR,STAT_DONE,STAT_CANCELED,STAT_ALL,STAT_MODES };
static const wchar_t *WeekModeLabel(int mode)
{
    if(mode==STAT_DONE)return L"Done";
    if(mode==STAT_CANCELED)return L"Canceled";
    if(mode==STAT_PAIR)return L"Done + Canceled";
    return g_russian?L"Все статусы":L"All statuses";
}
static BOOL WeekCanceled(const TaskItem *t)
{
    const wchar_t *name=StatusName(t->status);
    return !_wcsicmp(name,L"Canceled")||!_wcsicmp(name,L"Cancelled");
}
static BOOL WeekAccept(int i)
{
    if(i<0)return g_week.mode==STAT_ALL;
    TaskItem *t=g_tasks+i;
    switch(g_week.mode){
        case STAT_DONE:return !_wcsicmp(StatusName(t->status),L"Done");
        case STAT_CANCELED:return WeekCanceled(t);
        case STAT_PAIR:return WeekCanceled(t)||!_wcsicmp(StatusName(t->status),L"Done");
        default:return TRUE;
    }
}
static ULONGLONG WeekResolvedUtc(int i)
{
    const TaskItem *t=g_tasks+i;
    if(!t->assigned_to_me||!IsDoneStatus(t->status))return 0;
    if(t->resolved_utc)return t->resolved_utc;
    const JiraWorkHistory *h=WeekHistory(i);
    return h?h->entered:0;
}
static BOOL WeekCurrent(const WeekView *v){return v->first<=v->today&&v->today<=v->last;}
static BOOL WeekDays(void){return g_week.time&&g_week.period==SUMMARY_WEEK;}
static void WeekDayLabel(int day,wchar_t label[32])
{
    static const wchar_t *ru[]={L"Пн",L"Вт",L"Ср",L"Чт",L"Пт",L"Сб",L"Вс"};
    static const wchar_t *en[]={L"Mon",L"Tue",L"Wed",L"Thu",L"Fri",L"Sat",L"Sun"};
    if(day<0)wcscpy_s(label,32,g_russian?L"Все дни":L"All days");
    else swprintf(label,32,L"%ls %02u",(g_russian?ru:en)[day],PlanDate(g_week.first+day).wDay);
}
static int WeekPickFilter(HWND w,int id)
{
    HMENU menu=CreateNativeMenu();if(!menu)return -1;
    BOOL days=id==WEEK_DAY;
    int count=days?8:SUMMARY_YEAR-SUMMARY_WEEK+1;
    int selected=days?g_week.filter+1:g_week.period-SUMMARY_WEEK;
    for(int i=0;i<count;i++){
        wchar_t label[32];
        if(days)WeekDayLabel(i-1,label);
        UINT flags=i==selected?MF_CHECKED:0;
        if(days&&i&&g_week.first+i-1>g_week.today)flags|=MF_GRAYED;
        AddNativeMenuItem(menu,flags,i+1,days?label:SummaryLabel(SUMMARY_WEEK+i));
    }
    RECT r;GetWindowRect(GetDlgItem(w,id),&r);
    int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,r.left,r.bottom,0,w,NULL);
    DestroyNativeMenu(menu);
    return w==g_week_window&&command>=1&&command<=count?command-1:-1;
}
static BOOL WeekSummaryWarning(void){return g_week.unknown||!g_clock.header.scope||g_jira_stale;}
static int WeekFooter(void){return g_week.time?66:WeekSummaryWarning()?34:14;}
static BOOL WeekGroups(void){return !g_week.overview&&!g_week.time&&(g_week.grouping==WEEK_REPORTERS||g_week.grouping==WEEK_APPS);}
static const wchar_t *WeekReporterName(const JiraReporter *who)
{
    return who->display[0]?who->display:(g_russian?L"Без репо́ртера":L"No reporter");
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
/* Monthly averages run through today. Only the weekly rate requires full weeks. */
static void WeekRateBounds(WeekView *v)
{
    SYSTEMTIME current=PlanDate(v->today);
    BOOL past=v->selected_year>0&&v->selected_year<current.wYear;
    SYSTEMTIME jan={.wYear=past?v->selected_year:current.wYear,.wMonth=1,.wDay=1};
    int start=PlanDay(jan),next=SummaryShift(jan,12);
    int last=past?next-1:v->today;
    v->annual=(WeekYear){.year=jan.wYear,.first=start,.until=last+1,.start_month=13,
        .prior_first=SummaryShift(jan,-12),.prior_last=SummaryShift(PlanDate(last),-12),
        .full_months=past?12:current.wMonth-1,.weekly.until=PlanMonday(past?next:v->today)};
}
/* Resolve the first month after collection, independently of Jira's issue order.
   The first partial week may contain closures that count only in the monthly rate. */
static void WeekRatesFromHistory(WeekYear *a,const int daily[366][2])
{
    SYSTEMTIME jan=PlanDate(a->first);
    int start=SummaryShift(jan,a->start_month-1),monday=PlanMonday(start+6);
    int end=a->weekly.until;
    a->weekly=(WeekRate){monday,end,max(0,(end-monday)/7)};
    int last_month=PlanDate(a->until-1).wMonth;
    a->monthly=(WeekRate){start,a->until,max(0,last_month+1-a->start_month)};
    for(int day=start;day<a->until;day++){
        const int *counts=daily[day-a->first];
        if(day>=monday&&day<end){
            a->weekly.completed+=counts[0];a->weekly.canceled+=counts[1];
        }
        a->monthly.completed+=counts[0];a->monthly.canceled+=counts[1];
    }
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
static void WeekRateFormula(WeekRate rate,BOOL monthly,wchar_t out[128])
{
    if(!rate.periods){
        wcscpy_s(out,128,monthly?(g_russian?L"Нет месяцев для расчёта.":L"No months to average yet."):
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
    swprintf(out,128,L"%d %ls ÷ %d %ls %ls%ls",n,tasks,p,period,sign,value);
}
static void WeekRateLine(WeekRate rate,BOOL monthly,wchar_t out[128])
{
    if(!rate.periods){WeekRateFormula(rate,monthly,out);return;}
    wchar_t formula[128];WeekRateFormula(rate,monthly,formula);
    SYSTEMTIME first=PlanDate(rate.from),last=PlanDate(rate.until-1);
    const wchar_t *label=monthly?(g_russian?L"По месяцам":L"Monthly average"):
        (g_russian?L"Полные недели":L"Full weeks");
    swprintf(out,128,L"%ls · %02d.%02d–%02d.%02d\n%ls",
        label,first.wDay,first.wMonth,last.wDay,last.wMonth,formula);
}
static void WeekShare(ULONGLONG ms,ULONGLONG total,wchar_t out[32]);
static wchar_t *WeekMethodText(void)
{
    WeekYear *a=&g_week.annual;
    wchar_t first[16],last[16],start[16];
    if(a->start_month>12){
        wcscpy_s(g_week.metrics_text,512,g_russian?
            L"Пока нет задач Done или Canceled с известной датой\nзакрытия в Jira. Среднее за месяц появится после\nпервого закрытия.":
            L"No Done or Canceled issues with a known closing date in Jira.\nThe monthly average starts with the first closure.");
        return g_week.metrics_text;
    }
    PlanStamp(a->monthly.from,start);
    PlanStamp(a->first,first);PlanStamp(a->until-1,last);
    swprintf(g_week.metrics_text,_countof(g_week.metrics_text),g_russian?
        L"Как считаем итоги · %ls – %ls\n"
        L"Берём назначенные на вас задачи по дате закрытия в Jira.\n"
        L"Готово = Done (%d) + Canceled (%d) = %d.\n\n"
        L"Средние с %ls. Начинаем с месяца первого\n"
        L"закрытия, в следующие годы — с января. Текущий месяц\n"
        L"учитываем как один месяц. Для недельного среднего берём\n"
        L"только полные недели с понедельника по воскресенье.\n"
        L"Периоды без задач тоже входят в расчёт.\n\n"
        L"Наведите на число, чтобы увидеть расчёт.":
        L"How totals work · %ls – %ls\n"
        L"We count tasks assigned to you by their closing date in Jira.\n"
        L"Total closed = Done (%d) + Canceled (%d) = %d.\n\n"
        L"Averages from %ls. Start with the first month with a\n"
        L"closure, then January in later years. The current month\n"
        L"counts as one month. Weekly averages use only complete\n"
        L"weeks from Monday through Sunday.\n"
        L"Periods with no tasks count too.\n\n"
        L"Hover over a number to see its calculation.",
        first,last,a->done,a->canceled,a->done+a->canceled,start);
    return g_week.metrics_text;
}
static wchar_t *WeekMetricsText(int row)
{
    WeekView *v=&g_week;
    WeekYear *a=&v->annual;
    int total=a->done+a->canceled,count=WeekMetricValue(row,a->done,a->canceled);
    wchar_t detail[96],share[32];
    if(row==WEEK_METRIC_BOTH)
        swprintf(detail,_countof(detail),L"Done (%d) + Canceled (%d) = %d",a->done,a->canceled,total);
    else if(total){
        WeekShare(count,total,share);
        swprintf(detail,_countof(detail),g_russian?L"Доля от «Готово» · %d из %d (%ls)":L"Share of total closed · %d of %d (%ls)",count,total,share);
    }else wcscpy_s(detail,_countof(detail),g_russian?L"Нет задач с известной датой закрытия.":L"No tasks with a known closing date.");
    int used=swprintf(v->metrics_text,_countof(v->metrics_text),g_russian?
        L"%ls за %d год — %d\n%ls\n\n":L"%ls in %d — %d\n%ls\n\n",WeekMetricNames[row],a->year,count,detail);
    if(WeekMetricIncomplete(row)){
        wcscat_s(v->metrics_text,_countof(v->metrics_text),g_russian?
            L"В итоге учтены только задачи с датой закрытия.\nДля расчёта средних не хватает дат в Jira.":
            L"Only issues with a closing date are counted.\nMissing Jira dates prevent calculating averages.");
    }else{
        wchar_t weekly[128],monthly[128];
        WeekRateLine(WeekMetricRate(v->annual.weekly,row),FALSE,weekly);
        WeekRateLine(WeekMetricRate(v->annual.monthly,row),TRUE,monthly);
        swprintf(v->metrics_text+used,_countof(v->metrics_text)-used,g_russian?
            L"%ls\n\n%ls\n\nУчитываем все месяцы и только полные недели,\nвключая периоды без задач.":
            L"%ls\n\n%ls\n\nWe count all months and only complete weeks,\nincluding periods with no tasks.",weekly,monthly);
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
        int day=WeekDate(WeekResolvedUtc(i));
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
enum { WSORT_KEY,WSORT_TITLE,WSORT_APP,WSORT_REPORTER,WSORT_CREATED,WSORT_FINISHED,WSORT_STATUS,WSORT_COUNT };
static int WeekOrder(const void *p,const void *q)
{
    const WeekRow *a=p,*b=q;
    if(!g_week.time&&!WeekGroups()){
        int diff=0,column=g_week.sort_column;
        if(column==WSORT_CREATED||column==WSORT_FINISHED){
            int x=column==WSORT_CREATED?a->created:a->day,y=column==WSORT_CREATED?b->created:b->day;
            if((x==0)!=(y==0))return x?-1:1;
            diff=x-y;
        }else{
            const wchar_t *left[]={a->key,a->title,a->games,a->reporter.display,NULL,NULL,a->status};
            const wchar_t *right[]={b->key,b->title,b->games,b->reporter.display,NULL,NULL,b->status};
            const wchar_t *x=left[column],*y=right[column];
            if((*x==0)!=(*y==0))return *x?-1:1;
            diff=StrCmpLogicalW(x,y);
        }
        if(diff)return g_week.ascending?diff:-diff;
    }
    if(a->day!=b->day)return b->day-a->day;
    if(a->ms!=b->ms)return a->ms>b->ms?-1:1;
    return StrCmpLogicalW(a->key,b->key);
}
static int WeekGroupRank(const void *p,const void *q)
{
    const WeekRow *a=p,*b=q;
    if(g_week.grouping==WEEK_APPS){
        int total=(b->completed+b->canceled+b->other)-(a->completed+a->canceled+a->other);
        if(total)return total;
    }
    if((a->group.id[0]==0)!=(b->group.id[0]==0))return a->group.id[0]?-1:1;
    if(a->completed!=b->completed)return b->completed-a->completed;
    if(!g_week.completed&&a->canceled!=b->canceled)return b->canceled-a->canceled;
    if(!g_week.completed&&!g_week.canceled&&a->other!=b->other)return b->other-a->other;
    int name=_wcsicmp(a->group.display,b->group.display);
    return name?name:wcscmp(a->group.id,b->group.id);
}
static int WeekGroupSize(const WeekRow *row)
{
    return row->completed+row->canceled+row->other;
}
static int WeekVisibleCount(void)
{
    return g_week.count+(g_week.expanded?1+WeekGroupSize(&g_week.rows[g_week.expanded-1]):0);
}
static WeekRow *WeekVisibleRow(int index)
{
    WeekView *v=&g_week;
    if(index<0)return NULL;
    if(v->expanded&&index>=v->expanded){
        WeekRow *header=&v->rows[v->expanded-1];
        /* A separate column heading belongs to the projection, never to the data. */
        if(index==v->expanded)return NULL;
        int offset=index-v->expanded-1,n=WeekGroupSize(header);
        if(offset<n)return &v->issues[v->members[header->first_task+offset]];
        index-=n+1;
    }
    return index<v->count?&v->rows[index]:NULL;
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
/* Component names are borrowed only during collection. */
typedef struct WeekPart { const wchar_t *id,*label; int task; } WeekPart;
typedef struct WeekParts { WeekPart *items; int count,capacity; } WeekParts;
static BOOL WeekAddPart(WeekParts *parts,int task,const wchar_t *id,const wchar_t *label)
{
    if(parts->count==parts->capacity){
        int capacity=parts->capacity?parts->capacity*2:32;
        WeekPart *items=realloc(parts->items,(size_t)capacity*sizeof(*items));
        if(!items)return FALSE;
        parts->items=items;parts->capacity=capacity;
    }
    parts->items[parts->count++]=(WeekPart){id,label,task};
    return TRUE;
}
static const wchar_t *WeekGameNames(int task)
{
    int i=WeekSnapshotIndex(task);
    return i>=0&&g_snapshot.components?g_snapshot.components[i]:NULL;
}
static BOOL WeekGameMatches(const wchar_t *names)
{
    if(!names)return FALSE;
    for(const wchar_t *n=names;*n;n+=wcslen(n)+1)
        if(ContainsInsensitive(n,g_week.query))return TRUE;
    return FALSE;
}
static void WeekGameText(const wchar_t *names,wchar_t out[512])
{
    if(!names||!*names){wcscpy_s(out,512,L"—");return;}
    size_t used=0;
    for(const wchar_t *n=names;*n;n+=wcslen(n)+1){
        const wchar_t *p=names;
        while(p<n&&_wcsicmp(p,n))p+=wcslen(p)+1;
        if(p<n)continue;
        size_t length=wcslen(n);
        if(used+length+2>=511){wcscat_s(out,512,L"…");break;}
        if(used){out[used++]=L',';out[used++]=L' ';}
        wcscpy_s(out+used,512-used,n);used+=length;
    }
}
static BOOL WeekAddTaskParts(WeekParts *parts,int task,int index,BOOL apps)
{
    if(!apps){
        const JiraReporter *who=WeekReporter(g_tasks+task);
        return WeekAddPart(parts,index,who->id,WeekReporterName(who));
    }
    const wchar_t *names=WeekGameNames(task);
    if(!names)return WeekAddPart(parts,index,L" ",g_russian?L"Нет данных Components":L"Components unavailable");
    if(!*names)return WeekAddPart(parts,index,L"",g_russian?L"Без приложения":L"No application");
    for(const wchar_t *name=names;*name;name+=wcslen(name)+1)
        if(!WeekAddPart(parts,index,name,name))return FALSE;
    return TRUE;
}
static int WeekPartCompare(const WeekPart *a,const WeekPart *b,BOOL apps)
{
    int id=apps?_wcsicmp(a->id,b->id):wcscmp(a->id,b->id);
    if(id)return id;
    if(a->task!=b->task)return a->task-b->task;
    return wcscmp(a->label,b->label);
}
static int WeekAppOrder(const void *p,const void *q){return WeekPartCompare(p,q,TRUE);}
static int WeekReporterOrder(const void *p,const void *q){return WeekPartCompare(p,q,FALSE);}
static BOOL WeekSamePart(const WeekPart *a,const WeekPart *b,BOOL apps)
{
    return !(apps?_wcsicmp(a->id,b->id):wcscmp(a->id,b->id));
}
/* The summary and the expandable list share identity and deduplication rules. */
static int WeekSortParts(WeekParts *parts,BOOL apps)
{
    WeekPart *items=parts->items;
    if(!parts->count)return 0;
    qsort(items,parts->count,sizeof(*items),apps?WeekAppOrder:WeekReporterOrder);
    int groups=1,out=1;
    for(int i=1;i<parts->count;i++){
        if(!WeekSamePart(items+out-1,items+i,apps))groups++;
        else if(items[out-1].task==items[i].task)continue;
        items[out++]=items[i];
    }
    parts->count=out;
    return groups;
}
static BOOL WeekGroupIssues(WeekView *v,WeekParts *parts,const wchar_t *expanded)
{
    BOOL apps=v->grouping==WEEK_APPS;
    for(int i=0;i<v->count;i++)
        if(!WeekAddTaskParts(parts,v->rows[i].task_index,i,apps))return FALSE;
    int groups=WeekSortParts(parts,apps);
    if(!groups)return TRUE;
    WeekRow *headers=calloc(groups,sizeof(*headers));if(!headers)return FALSE;
    v->members=malloc((size_t)parts->count*sizeof(*v->members));
    if(!v->members){free(headers);return FALSE;}
    v->issues=v->rows;v->rows=headers;v->count=groups;
    WeekRow *group=NULL;
    for(int i=0,k=0;i<parts->count;i++){
        WeekPart *part=parts->items+i;
        if(!i||!WeekSamePart(part-1,part,apps)){
            group=headers+k++;group->first_task=i;
            wcscpy_s(group->group.id,_countof(group->group.id),part->id);
            wcscpy_s(group->group.display,_countof(group->group.display),part->label);
        }
        v->members[i]=part->task;
        WeekRow *r=v->issues+part->task;
        group->completed+=r->completed;group->canceled+=r->canceled;group->other+=r->other;
    }
    qsort(headers,groups,sizeof(*headers),WeekGroupRank);
    for(int i=0;i<groups;i++){
        headers[i].rank=i+1;
        if(expanded&&!(apps?_wcsicmp(expanded,headers[i].group.id):wcscmp(expanded,headers[i].group.id)))v->expanded=i+1;
    }
    return TRUE;
}
static int WeekBreakdownOrder(const void *p,const void *q)
{
    const WeekBreakdown *a=p,*b=q;
    if(a->count!=b->count)return b->count-a->count;
    int name=_wcsicmp(a->label,b->label);
    return name?name:wcscmp(a->id,b->id);
}
static BOOL WeekCountParts(WeekPanel *panel,WeekParts *parts,BOOL apps)
{
    int n=WeekSortParts(parts,apps);
    if(!n)return TRUE;
    panel->rows=calloc(n,sizeof(*panel->rows));
    if(!panel->rows)return FALSE;
    WeekBreakdown *group=NULL;
    for(int i=0;i<parts->count;i++){
        const WeekPart *item=parts->items+i;
        if(!i||!WeekSamePart(item-1,item,apps)){
            group=panel->rows+panel->count++;
            wcscpy_s(group->id,_countof(group->id),item->id);
            wcscpy_s(group->label,_countof(group->label),item->label);
        }
        group->count++;
    }
    qsort(panel->rows,panel->count,sizeof(*panel->rows),WeekBreakdownOrder);
    return TRUE;
}
static void WeekClearPanels(WeekView *v)
{
    for(int i=0;i<PANEL_COUNT;i++){
        free(v->panels[i].rows);v->panels[i].rows=NULL;v->panels[i].count=0;
    }
}
static void WeekMonthExtremes(void)
{
    WeekView *v=&g_week;
    int complete=v->annual.full_months;
    v->peak=v->low=v->ceiling=0;
    for(int m=v->annual.start_month;m<=min(12,complete+1);m++){
        int n=WeekMonthValue(m);
        if(n>v->ceiling)v->ceiling=n;
        if(m>complete)continue;
        if(!v->peak||n>WeekMonthValue(v->peak))v->peak=m;
        if(!v->low||n<WeekMonthValue(v->low))v->low=m;
    }
    if(v->month&&(v->month<v->annual.start_month||v->month>complete+1))v->month=0;
}
static void WeekCollect(void)
{
    WeekView *v=&g_week;
    BOOL keep=v->expanded&&WeekGroups()&&v->reporter_scope==g_clock.header.scope;
    wchar_t expanded[258];
    if(keep)wcscpy_s(expanded,_countof(expanded),v->rows[v->expanded-1].group.id);
    free(v->members);v->members=NULL;
    free(v->issues);v->issues=NULL;v->expanded=0;
    free(v->rows);v->rows=NULL;v->count=v->done=v->unknown=0;v->total=0;
    v->task_count=v->completed=v->canceled=v->other=0;
    WeekParts parts[PANEL_COUNT]={0};
    WeekClearPanels(v);
    v->peak=v->low=v->ceiling=0;
    if(v->reporter_scope!=g_clock.header.scope){
        v->selected_year=0;v->month=0;
        v->reporter_scope=g_clock.header.scope;
    }
    int previous_year=v->annual.year;
    v->first_year=PlanDate(v->today).wYear;
    WeekRateBounds(v);
    if(previous_year!=v->annual.year)v->month=0;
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
        int daily[366][2]={0};
        int capacity=0;
        for(int i=0;i<g_task_count;i++){
            TaskItem *t=&g_tasks[i];if(!t->assigned_to_me)continue;
            const wchar_t *name=StatusName(t->status);int day=0;
            if(IsDoneStatus(t->status)){
                day=WeekDate(WeekResolvedUtc(i));
                /* Year totals always cover all assigned tasks, even when the list is filtered. */
                WeekYear *a=&v->annual;
                BOOL canceled=WeekCanceled(t),done=!_wcsicmp(name,L"Done");
                if(!day){
                    v->unknown++;
                    if(canceled)a->missing_canceled=TRUE;
                    if(done)a->missing_done=TRUE;
                    continue;
                }
                if((done||canceled)&&day<=v->today){
                    int year=PlanDate(day).wYear;
                    if(year<v->first_year)v->first_year=year;
                    if(day<a->first)a->start_month=1;
                    if(day<=a->prior_last){
                        a->has_prior=TRUE;
                        if(day>=a->prior_first)a->prior_total++;
                    }
                    if(day>=a->first-31&&day<a->first)a->prior_december[canceled?1:0]++;
                }
                if(day>=a->first&&day<a->until){
                    if(canceled||done){
                        int month=PlanDate(day).wMonth;
                        a->start_month=min(a->start_month,month);
                        a->months[month-1][canceled?1:0]++;
                        if(canceled)a->canceled++;else a->done++;
                        if(v->overview&&(!v->month||month==v->month)&&WeekMetricValue(v->metric,done,canceled)){
                            for(int p=0;p<PANEL_COUNT;p++)
                                if(!WeekAddTaskParts(parts+p,i,i,p==PANEL_APPS))goto failed;
                        }
                        daily[day-a->first][canceled?1:0]++;
                    }else a->other_closed++;
                }
                if(!v->overview&&(day<v->first||day>v->last||day>v->today))continue;
            }else if(!WeekCurrent(v)||(!t->active&&_wcsicmp(name,L"In Review")&&_wcsicmp(name,L"Review")))continue;
            if(v->overview||!WeekAccept(i))continue;
            const JiraReporter *reporter=WeekReporter(t);
            const wchar_t *games=WeekGameNames(i);
            if(!WeekMatchesText(t->key,t->summary)&&!ContainsInsensitive(WeekReporterName(reporter),v->query)&&
               !WeekGameMatches(games))continue;
            v->task_count++;
            if(day)v->done++;
            if(v->count==capacity){
                capacity=min(g_task_count,capacity?capacity*2:16);
                WeekRow *rows=realloc(v->rows,capacity*sizeof(*rows));if(!rows)goto failed;
                v->rows=rows;
            }
            WeekRow *row=&v->rows[v->count++];*row=(WeekRow){.day=day,.created=WeekDate(t->created_utc),.task_index=i};
            wcscpy_s(row->key,80,t->key);wcscpy_s(row->status,128,name);
            row->reporter=*reporter;
            WeekGameText(games,row->games);
            if(day&&!_wcsicmp(name,L"Done")){row->completed=1;v->completed++;}
            else if(day&&WeekCanceled(t)){row->canceled=1;v->canceled++;}
            else{row->other=1;v->other++;}
            wcsncpy_s(row->title,1024,t->summary?t->summary:L"",_TRUNCATE);
            StatusColors(t->status,&row->fill,&row->ink);
        }
        WeekRatesFromHistory(&v->annual,daily);
    }
    if(v->overview){
        if(v->selected_year&&v->selected_year<v->first_year&&!v->unknown){
            v->selected_year=0;goto recalculate;
        }
        int selected=v->month;
        WeekMonthExtremes();
        /* A corrected history can remove the selected month. Rebuild once for the year. */
        if(selected!=v->month){goto recalculate;}
        for(int p=0;p<PANEL_COUNT;p++)
            if(!WeekCountParts(v->panels+p,parts+p,p==PANEL_APPS))goto failed;
    }else{
        if(v->count>1)qsort(v->rows,v->count,sizeof(*v->rows),WeekOrder);
        if(WeekGroups()&&!WeekGroupIssues(v,parts,v->jump_group?v->group_id:keep?expanded:NULL))goto failed;
    }
    for(int p=0;p<PANEL_COUNT;p++)free(parts[p].items);
    return;
recalculate:
    for(int p=0;p<PANEL_COUNT;p++)free(parts[p].items);
    WeekCollect();return;
failed:
    for(int p=0;p<PANEL_COUNT;p++)free(parts[p].items);
    WeekClearPanels(v);free(v->rows);v->rows=NULL;v->count=v->done=0;v->total=0;v->unknown=-1;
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
    if(g_week.grouping==WEEK_APPS)return g_russian?L"Доля задач":L"Share of tasks";
    if(g_week.completed)return g_russian?L"Доля Done":L"Share of Done";
    if(g_week.canceled)return g_russian?L"Доля Canceled":L"Share of Canceled";
    return g_russian?L"Доля задач":L"Share of tasks";
}
static void WeekGroupShare(const WeekRow *r,int *part,int *base,wchar_t value[32])
{
    if(g_week.grouping==WEEK_APPS){
        *part=WeekGroupSize(r);*base=g_week.task_count;WeekShare(*part,*base,value);return;
    }
    *part=g_week.completed?r->completed:g_week.canceled?r->canceled:r->other;
    *base=g_week.completed?g_week.completed:g_week.canceled?g_week.canceled:g_week.other;
    WeekShare(*part,*base,value);
}
static void WeekGroupLabel(const WeekRow *r,int number,wchar_t *out,size_t capacity)
{
    wchar_t extra[48]=L"",value[32];int part,base;WeekGroupShare(r,&part,&base,value);
    if(g_week.other)swprintf(extra,48,g_russian?L" · Другие %d":L" · Other %d",r->other);
    swprintf(out,capacity,g_russian?L"%d. %ls · Done %d · Canceled %d%ls · Всего %d · %ls %ls (%d из %d)":
        L"%d. %ls · Done %d · Canceled %d%ls · Total %d · %ls %ls (%d of %d)",number,r->group.display,
        r->completed,r->canceled,extra,r->completed+r->canceled+r->other,WeekShareTitle(),value,part,base);
}
static wchar_t *WeekReport(void)
{
    if(!g_week.count)return NULL;
    size_t capacity=1536+(size_t)g_week.count*2200;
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
        if(a->start_month<=12){
            wchar_t start[16];PlanStamp(a->monthly.from,start);
            n+=swprintf(s+n,capacity-n,g_russian?L"Средние с %ls · ":L"Averages from %ls · ",start);
        }
        const wchar_t *ongoing=a->monthly.periods&&a->full_months<12?
            (g_russian?L" (включая текущий)":L" (including the current month)"):L"";
        n+=swprintf(s+n,capacity-n,g_russian?L"Полных недель %d · месяцев %d%ls\r\n":L"Full weeks %d · months %d%ls\r\n",
            a->weekly.periods,a->monthly.periods,ongoing);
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
    if(WeekGroups())n+=swprintf(s+n,capacity-n,g_week.grouping==WEEK_APPS?
        (g_russian?L"\r\nПо приложениям · задач %d\r\n":L"\r\nBy application · %d tasks\r\n"):
        (g_russian?L"\r\nПо репо́ртерам · задач %d\r\n":L"\r\nBy reporter · %d tasks\r\n"),g_week.task_count);
    for(int i=0;i<g_week.count;i++){
        WeekRow *row=&g_week.rows[i];wchar_t date[16];PlanStamp(row->day,date);
        if(WeekGroups()){
            wchar_t group[512];WeekGroupLabel(row,i+1,group,512);
            n+=swprintf(s+n,capacity-n,L"%ls\r\n",group);
        }else if(g_week.time){
            wchar_t share[32],tracked[32];WeekShare(row->ms,g_week.total,share);WeekDuration(row->ms,tracked);
            n+=swprintf(s+n,capacity-n,L"%d. %ls — %ls · %ls · %ls\r\n",i+1,row->key,row->title,tracked,share);
        }else{
            if(g_week.sort_column==WSORT_FINISHED&&(i==0||i==g_week.done))n+=swprintf(s+n,capacity-n,L"\r\n%ls\r\n",row->day?(g_russian?L"Готово":L"Closed"):
                (g_russian?L"Сейчас в работе и на проверке":L"Currently in progress and review"));
            n+=swprintf(s+n,capacity-n,L"%d. %ls — %ls · %ls%ls%ls · %ls %ls · %ls %ls\r\n",i+1,row->key,row->title,
                row->status,row->day?L" · ":L"",row->day?date:L"",g_russian?L"Приложение":L"Application",row->games,g_russian?L"Репо́ртер":L"Reporter",
                row->reporter.display[0]?row->reporter.display:L"—");
        }
    }
    return s;
}
static void WeekToggleGroup(int rank);
static void WeekOpenIssue(void)
{
    int i=(int)SendMessageW(g_week.list,LB_GETCURSEL,0,0);
    WeekRow *row=WeekVisibleRow(i);if(!row)return;
    if(row->rank)WeekToggleGroup(row->rank);
    else OpenTaskInJiraFrom(g_week_window,row->key);
}
/* Keep column headers, row content and the Jira link hit area on the same grid. */
typedef struct WeekGrid { int number,key,title,game,reporter,created,status,value,end; } WeekGrid;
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
        c.status=c.end-Wk(width<Wk(760)?90:100);
        c.value=c.status-Wk(87);
        c.created=c.value-(width>=Wk(760)?Wk(86):0);
        c.reporter=c.created-max(Wk(104),min(Wk(166),width/6));
        c.game=c.reporter-max(Wk(92),min(Wk(112),width/9));
    }
    return c;
}
static WeekGrid WeekIssueColumns(RECT r)
{
    WeekGrid c=WeekColumns(r);
    if(WeekGroups()){
        c.key+=Wk(18);c.title=c.key+Wk(82);
        c.status=c.end-Wk(104);c.value=c.status-Wk(87);
        /* In a group, show the complementary field without repeating the header. */
        int width=r.right-r.left;
        int context=min(Wk(166),max(Wk(96),width/6));
        c.created=c.value-Wk(86);
        c.game=c.created-context;
        c.reporter=g_week.grouping==WEEK_APPS?c.game:c.created;
    }
    return c;
}
static void WeekListWheel(HWND list,int count,int *remainder,int delta,UINT lines)
{
    if(!list||!count||!lines||!delta)return;
    RECT r;GetClientRect(list,&r);
    int height=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
    int page=max(1,r.bottom/max(1,height));
    int limit=max(0,count-page);
    if(!limit)return;
    /* A standard three-line detent covers five compact rows. Preserve
       partial wheel deltas and move directly to the new top row once. */
    int step=lines==WHEEL_PAGESCROLL?page:min(page,MulDiv(min(lines,100u),5,3));
    int top=(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    int distance=*remainder-delta*step;
    *remainder=distance%WHEEL_DELTA;
    int target=max(0,min(limit,top+distance/WHEEL_DELTA));
    if((!target&&distance<0)||(target==limit&&distance>0))*remainder=0;
    if(top!=target)SendMessageW(list,LB_SETTOPINDEX,target,0);
}
static void WeekWheel(int delta,UINT lines)
{
    WeekListWheel(g_week.list,WeekVisibleCount(),&g_week.wheel_remainder,delta,lines);
}
static void WeekScroll(WPARAM wp)
{
    UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    WeekWheel(GET_WHEEL_DELTA_WPARAM(wp),lines);
}
static int WeekHitRow(HWND list,int count,POINT point)
{
    LRESULT hit=SendMessageW(list,LB_ITEMFROMPOINT,0,MAKELPARAM(point.x,point.y));
    RECT r;
    return !HIWORD(hit)&&LOWORD(hit)<count&&SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&r)!=LB_ERR&&
        PtInRect(&r,point)?(int)LOWORD(hit):-1;
}
static void WeekTrackLeave(HWND list)
{
    TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,list,0};
    TrackMouseEvent(&track);
}
static void WeekRedrawItem(HWND list,int index)
{
    RECT r;
    if(index>=0&&SendMessageW(list,LB_GETITEMRECT,index,(LPARAM)&r)!=LB_ERR)InvalidateRect(list,&r,FALSE);
}
static void WeekPanelHover(WeekPanel *panel,int index)
{
    if(panel->hot==index)return;
    WeekRedrawItem(panel->list,panel->hot);
    panel->hot=index;
    WeekRedrawItem(panel->list,index);
}
static LRESULT CALLBACK WeekGroupProc(HWND list,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    WeekPanel *panel=&g_week.panels[data];
    int command=data==PANEL_APPS?YEAR_OPEN_APP:YEAR_OPEN_REPORTER;
    if(msg==WM_MOUSELEAVE||msg==WM_MOUSEWHEEL||msg==WM_VSCROLL||msg==LB_SETTOPINDEX||msg==WM_KEYDOWN)
        WeekPanelHover(panel,-1);
    if(msg==WM_CAPTURECHANGED||msg==LB_RESETCONTENT||msg==WM_CANCELMODE){
        int pressed=panel->pressed;panel->pressed=-1;
        if(GetCapture()==list)ReleaseCapture();
        WeekRedrawItem(list,pressed);
    }
    if(g_week.overview&&panel->count){
        if(msg==WM_KEYDOWN&&(wp==VK_RETURN||wp==VK_SPACE)){
            int i=(int)SendMessageW(list,LB_GETCARETINDEX,0,0);
            if(i>=0&&i<panel->count)SendMessageW(g_week_window,WM_COMMAND,command,i);
            return 0;
        }
        if(msg==WM_SETCURSOR||msg==WM_MOUSEMOVE||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP){
            POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(msg==WM_SETCURSOR){GetCursorPos(&p);ScreenToClient(list,&p);}
            int i=WeekHitRow(list,panel->count,p);
            if(msg==WM_MOUSEMOVE){
                if(panel->hot<0&&i>=0)WeekTrackLeave(list);
                WeekPanelHover(panel,i);
            }else if(msg==WM_LBUTTONUP&&panel->pressed>=0){
                BOOL open=i==panel->pressed;
                ReleaseCapture();
                if(open)SendMessageW(g_week_window,WM_COMMAND,command,i);
                return 0;
            }else if(i>=0){
                if(msg==WM_SETCURSOR){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
                if(msg==WM_LBUTTONDOWN){
                    SetCapture(list);WeekTrackLeave(list);
                    panel->pressed=i;WeekPanelHover(panel,i);WeekRedrawItem(list,i);
                    return 0;
                }
            }
        }
    }
    if(msg==WM_MOUSEWHEEL){
        UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
        WeekListWheel(list,panel->count,&panel->wheel,GET_WHEEL_DELTA_WPARAM(wp),lines);
        return 0;
    }
    return DefSubclassProc(list,msg,wp,lp);
}
static void WeekTipRow(int index)
{
    if(index==g_week.tip_row)return;
    if(WeekGroups()){
        WeekRedrawItem(g_week.list,g_week.tip_row);
        WeekRedrawItem(g_week.list,index);
    }
    g_week.tip_row=index;
    if(g_week.metrics_tip)SendMessageW(g_week.metrics_tip,TTM_POP,0,0);
}
static wchar_t *WeekRowTip(void)
{
    WeekView *v=&g_week;
    v->row_tip[0]=0;
    WeekRow *row=WeekVisibleRow(v->tip_row);
    if(!v->time&&row){
        if(row->rank){
            WeekGroupLabel(row,row->rank,v->row_tip,1450);
            wcscat_s(v->row_tip,1450,row->rank==v->expanded?
                (g_russian?L"\nНажмите, чтобы свернуть задачи":L"\nClick to collapse issues"):
                (g_russian?L"\nНажмите, чтобы развернуть задачи":L"\nClick to expand issues"));
            return v->row_tip;
        }
        wchar_t created[32];PlanStamp(row->created,created);
        swprintf(v->row_tip,_countof(v->row_tip),g_russian?
            L"%ls · %ls\nПриложение · %ls\nРепо́ртер · %ls\nСоздана · %ls":L"%ls · %ls\nApplication · %ls\nReporter · %ls\nCreated · %ls",
            row->key,row->title,row->games,row->reporter.display[0]?row->reporter.display:L"—",created);
        if(row->day){
            wchar_t closed[32];PlanStamp(row->day,closed);
            wcscat_s(v->row_tip,_countof(v->row_tip),g_russian?L"\nЗавершена · ":L"\nResolved · ");
            wcscat_s(v->row_tip,_countof(v->row_tip),closed);
            /* The earliest retained local sample is not a Jira start date. */
            int first=0;
            for(DWORD i=0;i<g_clock.header.count;i++){
                const WeekEntry *e=g_clock.entries+i;
                if(e->ms&&e->day<=row->day&&(!first||e->day<first)&&!_wcsicmp(e->key,row->key))first=e->day;
            }
            if(first){
                wchar_t date[32];PlanStamp(first,date);
                wcscat_s(v->row_tip,_countof(v->row_tip),g_russian?L"\nПервая запись на этом ПК · ":L"\nFirst time entry on this PC · ");
                wcscat_s(v->row_tip,_countof(v->row_tip),date);
            }
        }
    }
    return v->row_tip;
}
static LRESULT CALLBACK WeekListProc(HWND list,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(msg==WM_LBUTTONDOWN)g_week.group_click=FALSE;
    if(msg==WM_LBUTTONDBLCLK&&g_week.group_click){g_week.group_click=FALSE;return 0;}
    if(msg==WM_KEYDOWN&&g_week.expanded&&(wp==VK_UP||wp==VK_DOWN||wp==VK_PRIOR||wp==VK_NEXT)){
        LRESULT result=DefSubclassProc(list,msg,wp,lp);
        if(SendMessageW(list,LB_GETCURSEL,0,0)==g_week.expanded)
            SendMessageW(list,LB_SETCURSEL,g_week.expanded+((wp==VK_UP||wp==VK_PRIOR)?-1:1),0);
        return result;
    }
    if(msg==WM_KEYDOWN&&WeekGroups()&&(wp==VK_LEFT||wp==VK_RIGHT||wp==VK_SPACE)){
        WeekRow *row=WeekVisibleRow((int)SendMessageW(list,LB_GETCURSEL,0,0));
        if(row&&row->rank){
            if((wp==VK_SPACE&&!(lp&(1L<<30)))||(wp==VK_RIGHT&&row->rank!=g_week.expanded)||
               (wp==VK_LEFT&&row->rank==g_week.expanded))WeekToggleGroup(row->rank);
            return 0;
        }
        if(row&&wp==VK_LEFT&&g_week.expanded){WeekToggleGroup(g_week.expanded);return 0;}
    }
    if(msg==WM_MOUSEMOVE&&!g_week.time){
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        int i=WeekHitRow(list,WeekVisibleCount(),p);
        if(g_week.tip_row<0&&i>=0)WeekTrackLeave(list);
        WeekTipRow(i);
    }
    if(msg==WM_MOUSELEAVE||msg==WM_MOUSEWHEEL||msg==WM_VSCROLL||msg==WM_KEYDOWN||msg==LB_RESETCONTENT||msg==LB_SETTOPINDEX)WeekTipRow(-1);
    if(msg==WM_MOUSEWHEEL){WeekScroll(wp);return 0;}
    if(msg==WM_VSCROLL||msg==WM_KEYDOWN)g_week.wheel_remainder=0;
    if(msg==WM_SETCURSOR||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK){
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(msg==WM_SETCURSOR){GetCursorPos(&p);ScreenToClient(list,&p);}
        LRESULT hit=SendMessageW(list,LB_ITEMFROMPOINT,0,MAKELPARAM(p.x,p.y));RECT r;
        RECT client;GetClientRect(list,&client);WeekGrid c=WeekIssueColumns(client);
        if(!HIWORD(hit)&&g_week.expanded&&LOWORD(hit)==g_week.expanded&&msg!=WM_SETCURSOR)return 0;
        WeekRow *row=WeekVisibleRow(LOWORD(hit));
        if(!HIWORD(hit)&&row&&(row->rank||(p.x>=c.key&&p.x<c.title-Wk(5)))&&
           SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&r)!=LB_ERR&&PtInRect(&r,p)){
            if(msg==WM_SETCURSOR){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
            if(msg==WM_LBUTTONDOWN){
                g_week.group_click=row->rank!=0;
                SetFocus(list);SendMessageW(list,LB_SETCURSEL,LOWORD(hit),0);WeekOpenIssue();
            }
            return 0;
        }
    }
    return DefSubclassProc(list,msg,wp,lp);
}
static COLORREF WeekDoneBar(void){return g_dark?RGB(76,197,158):RGB(20,131,94);}
static COLORREF WeekCanceledBar(void){return g_dark?RGB(154,224,172):RGB(90,180,123);}
static void WeekSegment(HDC dc,RECT r,BOOL first,BOOL last,BOOL selected,BOOL hot,BOOL primary)
{
    int saved=SaveDC(dc);
    IntersectClipRect(dc,r.left,r.top,r.right,r.bottom);
    if(!first)r.left-=Wk(8);
    if(!last)r.right+=Wk(8);
    COLORREF border=selected&&primary?AccentColor():BorderColor();
    COLORREF fill=selected&&primary?AccentColor():selected||hot?
        ProgressBlend(PanelColor(),AccentColor(),selected?0.16:0.08):PanelColor();
    PlanPill(dc,r,border,Wk(8));
    InflateRect(&r,-1,-1);PlanPill(dc,r,fill,Wk(7));
    if(!last)PlanFill(dc,(RECT){r.right-Wk(8),r.top,r.right-Wk(8)+1,r.bottom},border);
    RestoreDC(dc,saved);
}
static void WeekFocus(const DRAWITEMSTRUCT *d,COLORREF color)
{
    if((d->itemState&ODS_FOCUS)&&g_keyboard_button==d->hwndItem){
        RECT r=d->rcItem;
        PlanFill(d->hDC,(RECT){Wk(6),r.bottom-Wk(4),r.right-Wk(6),r.bottom-Wk(2)},color);
    }
}
#include "native_week_overview.h"

static void WeekLayout(void)
{
    HWND w=g_week_window;RECT c;GetClientRect(w,&c);
    if(g_week.metrics_tip){
        SendMessageW(g_week.metrics_tip,TTM_POP,0,0);
        for(int id=1;id<=WEEK_RATE_TIP;id++){
            TOOLINFOW tool={.cbSize=sizeof(tool)-sizeof(void*),.hwnd=w,.uId=id};
            if(g_week.overview&&YearAvailable())
                tool.rect=id==WEEK_RATE_TIP?YearRateRect(c):id==WEEK_METHOD_TIP?YearMethodRect(c):WeekMetricRect(c,id-1);
            SendMessageW(g_week.metrics_tip,TTM_NEWTOOLRECTW,0,(LPARAM)&tool);
        }
        SendMessageW(g_week.metrics_tip,TTM_SETMAXTIPWIDTH,0,Wk(470));
    }
    int x=Wk(14),end=c.right-x,h=Wk(28);
    BOOL compact=c.right<Wk(720),list=!g_week.overview;
    int copy=Wk(compact?104:148),status=end-copy-Wk(compact?132:146);
    int issues=x+Wk(compact?(g_russian?62:72):80);
    int clock=issues+Wk(compact?(g_russian?67:54):82);
    int clockWidth=Wk(compact?(g_russian?102:106):126);
    PlacePlanControl(GetDlgItem(w,WEEK_SUM),x,Wk(12),issues-x,h,TRUE);
    PlacePlanControl(GetDlgItem(w,WEEK_ISSUES),issues,Wk(12),clock-issues,h,TRUE);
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
        (g_russian?L"Задача, приложение или репо́ртер":L"Issue, app or reporter");
    SendMessageW(g_week.search,EM_SETCUEBANNER,FALSE,(LPARAM)(right-left<Wk(g_week.time?144:230)?
        (g_russian?L"Поиск":L"Search"):cue));
    BOOL custom=g_week.period==SUMMARY_CUSTOM;
    int y=Wk(WEEK_FILTER_Y),field=Wk(106),gap=Wk(compact?16:22);
    int dates=end-(custom?2*field+gap:Wk(190)),period=dates-Wk(126);
    int room=period-x-Wk(8);
    BOOL narrow=room<Wk(370);
    int reporters=Wk(narrow?84:126),apps=Wk(narrow?96:136);
    int tasks=min(Wk(106),room-reporters-apps);
    wchar_t caption[48];
    if(tasks<Wk(89))wcscpy_s(caption,48,g_russian?L"Список":L"List");
    else swprintf(caption,48,g_russian?L"Список  %d":L"List  %d",g_week.task_count);
    SetDlgItemTextW(w,WEEK_TASKS,caption);
    SetDlgItemTextW(w,WEEK_REPORTERS,narrow?(g_russian?L"Репо́ртеры":L"Reporters"):(g_russian?L"По репо́ртерам":L"By reporter"));
    SetDlgItemTextW(w,WEEK_APPS,narrow?(g_russian?L"Приложения":L"Apps"):(g_russian?L"По приложениям":L"By application"));
    PlacePlanControl(GetDlgItem(w,WEEK_TASKS),x,y,tasks,h,list&&!g_week.time);
    PlacePlanControl(GetDlgItem(w,WEEK_REPORTERS),x+tasks,y,reporters,h,list&&!g_week.time);
    PlacePlanControl(GetDlgItem(w,WEEK_APPS),x+tasks+reporters,y,apps,h,list&&!g_week.time);
    PlacePlanControl(GetDlgItem(w,WEEK_DAY),period-Wk(90),y,Wk(84),h,list&&WeekDays());
    PlacePlanControl(GetDlgItem(w,WEEK_PERIOD),period,y,Wk(120),h,list);
    PlacePlanControl(GetDlgItem(w,WEEK_DATES),dates,y,Wk(190),h,list&&!custom);
    PlacePlanControl(GetDlgItem(w,WEEK_FROM),end-2*field-gap,y,field,h,list&&custom);
    PlacePlanControl(GetDlgItem(w,WEEK_TO),end-field,y,field,h,list&&custom);
    int top=Wk(WEEK_LIST_TOP);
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
    YearStopMotion(w);
    WeekView *v=&g_week;HWND list=v->list;
    SYSTEMTIME now;GetLocalTime(&now);
    SummaryDates(v,now);
    if(!v->time)WeekEnsureHistory();
    if(!v->font||v->dpi!=GetDpiForWindow(w)||v->density!=g_density){
        WeekFontsFree();v->dpi=GetDpiForWindow(w);v->density=g_density;
        v->number=WeekFont(20,FW_SEMIBOLD);v->font=WeekFont(13,FW_NORMAL);v->strong=WeekFont(13,FW_SEMIBOLD);v->small=WeekFont(12,FW_NORMAL);
        for(int id=WEEK_SUM;id<=YEAR_REPORTERS;id++)SendDlgItemMessageW(w,id,WM_SETFONT,(WPARAM)v->font,FALSE);
        SendMessageW(list,LB_SETITEMHEIGHT,0,Wk(WEEK_ROW_HEIGHT));
    }
    ApplyWindowCaptionTheme(w);SetWindowTheme(list,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    for(int p=0;p<PANEL_COUNT;p++)SetWindowTheme(v->panels[p].list,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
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
    SetDlgItemTextW(w,WEEK_PERIOD,SummaryLabel(v->period));
    wchar_t range[48];WeekRange(v,range);SetDlgItemTextW(w,WEEK_DATES,range);
    wchar_t day[32];WeekDayLabel(v->filter,day);SetDlgItemTextW(w,WEEK_DAY,day);
    WeekRebuild(FALSE);
}
static void WeekFillList(int selected,int top,const wchar_t *key)
{
    WeekView *v=&g_week;HWND list=v->list,w=g_week_window;
    v->wheel_remainder=0;
    SendMessageW(list,WM_SETREDRAW,FALSE,0);SendMessageW(list,LB_RESETCONTENT,0,0);
    if(v->overview)YearLabels(w);
    int visible=WeekVisibleCount();
    SendMessageW(list,LB_INITSTORAGE,visible,256*visible);
    HDC measure=v->time?GetDC(list):NULL;v->title_width=0;
    for(int i=0;i<visible;i++){
        if(v->expanded&&i==v->expanded){
            const wchar_t *names=v->grouping==WEEK_APPS?
                (g_russian?L"Задача, название, репо́ртер, создана, завершена, статус":L"Task, name, reporter, created, completed, status"):
                (g_russian?L"Задача, название, приложение, создана, завершена, статус":L"Task, name, application, created, completed, status");
            SendMessageW(list,LB_ADDSTRING,0,(LPARAM)names);
            continue;
        }
        wchar_t label[2200],duration[32];WeekRow *row=WeekVisibleRow(i);WeekDuration(row->ms,duration);
        if(measure){int width=PlanTextWidth(measure,v->font,row->title);v->title_width=max(v->title_width,width);}
        if(row->rank){
            WeekGroupLabel(row,row->rank,label,_countof(label));
            wcscat_s(label,_countof(label),row->rank==v->expanded?
                (g_russian?L" · Развернуто":L" · Expanded"):(g_russian?L" · Свернуто":L" · Collapsed"));
        }
        else swprintf(label,_countof(label),L"%d. %ls · %ls · %ls%ls%ls%ls%ls",i+1,row->key,row->title,v->time?duration:row->status,
            row->games[0]?L" · ":L"",row->games,
            row->reporter.display[0]?L" · ":L"",row->reporter.display);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)label);
        if(key&&key[0]&&!wcscmp(row->key,key))selected=i;
    }
    if(measure)ReleaseDC(list,measure);
    if(selected>=0)SendMessageW(list,LB_SETCURSEL,selected,0);
    SendMessageW(list,LB_SETTOPINDEX,max(0,min(top,visible-1)),0);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    EnableWindow(GetDlgItem(w,WEEK_COPY),v->count>0&&(v->time||!g_history_request||!v->unknown));WeekLayout();
}
static void WeekRebuild(BOOL reset)
{
    HWND list=g_week.list;
    int selected=reset?-1:(int)SendMessageW(list,LB_GETCURSEL,0,0);
    int top=reset?0:(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    WeekRow *row=WeekVisibleRow(selected);
    wchar_t key[80]=L"";
    if(row)wcscpy_s(key,80,row->key);
    BOOL header=row&&row->rank&&row->rank==g_week.expanded;
    WeekCollect();
    for(int p=0;p<PANEL_COUNT;p++)YearFillBreakdown(g_week.panels+p);
    if(g_week.jump_group){
        g_week.jump_group=FALSE;
        header=g_week.expanded>0;
        top=max(0,g_week.expanded-2);
        key[0]=0;
    }
    WeekFillList(header?g_week.expanded-1:-1,top,key);
}
static void WeekToggleGroup(int rank)
{
    WeekView *v=&g_week;
    if(!WeekGroups()||rank<1||rank>v->count)return;
    int index=rank-1;
    if(v->expanded&&rank>v->expanded)index+=1+WeekGroupSize(&v->rows[v->expanded-1]);
    int offset=index-(int)SendMessageW(v->list,LB_GETTOPINDEX,0,0);
    v->expanded=v->expanded==rank?0:rank;
    /* Keep the clicked header in place, leaving room for the headings and one issue. */
    RECT client;GetClientRect(v->list,&client);
    int page=max(1,client.bottom/Wk(WEEK_ROW_HEIGHT));
    int top=rank-1-max(0,min(offset,page-(v->expanded?3:1)));
    WeekFillList(rank-1,top,NULL);
}
static void WeekClearSearch(void)
{
    SetWindowTextW(g_week.search,L"");SetFocus(g_week.search);
}
static void WeekCancel(void)
{
    if(g_week.overview){
        if(g_week.month){SetFocus(GetDlgItem(g_week_window,YEAR_JAN+g_week.month-1));SendDlgItemMessageW(g_week_window,YEAR_RESET,BM_CLICK,0,0);}
        else DestroyWindow(g_week_window);
        return;
    }
    if(GetWindowTextLengthW(g_week.search))WeekClearSearch();
    else if(g_week.expanded)WeekToggleGroup(g_week.expanded);
    else DestroyWindow(g_week_window);
}

static RECT WeekSortRect(WeekGrid c,int column,int y,int bottom)
{
    int edges[]={c.key,c.title,c.game,c.reporter,c.created,c.value,c.status,c.end};
    return (RECT){edges[column],y,edges[column+1],bottom};
}
static int WeekSortHit(POINT point)
{
    if(g_week.overview||g_week.time||WeekGroups()||!g_week.count)return -1;
    RECT client;GetClientRect(g_week.list,&client);OffsetRect(&client,Wk(14),0);
    WeekGrid c=WeekColumns(client);
    for(int col=0;col<WSORT_COUNT;col++){
        RECT r=WeekSortRect(c,col,Wk(WEEK_LIST_TOP-24),Wk(WEEK_LIST_TOP));
        if(PtInRect(&r,point))return col;
    }
    return -1;
}
static void WeekIssueHeadings(HDC dc,WeekGrid c,int y,int top)
{
    static const wchar_t *ru[]={L"ЗАДАЧА",L"НАЗВАНИЕ",L"ПРИЛОЖЕНИЕ",L"РЕПО́РТЕР",L"СОЗДАНА",L"ЗАВЕРШЕНА",L"СТАТУС"};
    static const wchar_t *en[]={L"TASK",L"NAME",L"APP",L"REPORTER",L"CREATED",L"COMPLETED",L"STATUS"};
    HFONT font=g_week.small;COLORREF ink=MutedColor();
    const wchar_t **names=g_russian?ru:en;
    if(g_week.time){
        PlanText(dc,(RECT){c.key,y,c.title,top},names[0],font,ink,DT_LEFT);
        PlanText(dc,(RECT){c.title,y,c.created,top},names[1],font,ink,DT_LEFT);
        PlanText(dc,(RECT){c.created,y,c.status-Wk(18),top},g_russian?L"УЧТЕНО":L"TRACKED",font,ink,DT_RIGHT);
        PlanText(dc,(RECT){c.status,y,c.end,top},g_russian?L"ДОЛЯ ВРЕМЕНИ":L"SHARE OF TIME",font,ink,DT_LEFT);
        return;
    }
    for(int col=0;col<WSORT_COUNT;col++){
        RECT r=WeekSortRect(c,col,y,top);
        if(r.right<=r.left)continue;
        BOOL active=!WeekGroups()&&g_week.sort_column==col;
        wchar_t label[48];
        swprintf(label,48,L"%ls%ls",names[col],active?(g_week.ascending?L" ↑":L" ↓"):L"");
        if(active&&col==WSORT_APP&&PlanTextWidth(dc,font,label)>r.right-r.left)
            swprintf(label,48,L"%ls %ls",g_russian?L"ПРИЛ.":L"APP",g_week.ascending?L"↑":L"↓");
        PlanText(dc,r,label,font,active?AccentColor():ink,col>=WSORT_CREATED?DT_CENTER:DT_LEFT);
    }
}
static void WeekHeadings(HDC dc,int x,int top)
{
    RECT client;GetClientRect(g_week.list,&client);OffsetRect(&client,x,0);
    WeekGrid c=WeekColumns(client);int y=Wk(WEEK_LIST_TOP-24);
    HFONT font=g_week.small;COLORREF ink=MutedColor();
    PlanText(dc,(RECT){x,y,c.number,top},L"#",font,ink,DT_RIGHT);
    if(WeekGroups()){
        PlanText(dc,(RECT){c.key+Wk(18),y,c.title,top},g_week.grouping==WEEK_APPS?
            (g_russian?L"ПРИЛОЖЕНИЕ":L"APPLICATION"):(g_russian?L"РЕПО́РТЕР":L"REPORTER"),font,ink,DT_LEFT);
        PlanText(dc,(RECT){c.title,y,c.reporter,top},L"Done",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.reporter,y,c.created,top},L"Canceled",font,ink,DT_CENTER);
        if(g_week.other)PlanText(dc,(RECT){c.created,y,c.status,top},g_russian?L"Другие":L"Other",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.status,y,c.value,top},g_russian?L"Всего":L"Total",font,ink,DT_CENTER);
        PlanText(dc,(RECT){c.value+Wk(8),y,c.end,top},WeekShareTitle(),font,ink,DT_LEFT);
        return;
    }
    WeekIssueHeadings(dc,c,y,top);
}
static void WeekPaint(HDC dc,RECT c)
{
    WeekView *v=&g_week;
    int x=Wk(14),end=c.right-x,top=Wk(WEEK_LIST_TOP);
    wchar_t label[256];
    PlanFill(dc,c,WindowColor());
    if(v->overview){YearPaint(dc,c);goto footer;}
    PaintTaskletSearchFrame(g_week_window,dc,v->search_frame,v->search);
    if(v->time)WeekCounts(label);
    if(!g_clock.header.scope)label[0]=0;
    int y=Wk(WEEK_FILTER_Y),bottom=y+Wk(28);
    BOOL custom=v->period==SUMMARY_CUSTOM;
    if(custom){
        int mid=end-Wk(106)-Wk(22)/2,cy=y+Wk(28)/2;
        PlanFill(dc,(RECT){mid-Wk(4),cy,mid+Wk(4),cy+1},MutedColor());
    }
    int limit=end-Wk((custom?360:316)+(WeekDays()?90:0)+8);
    if(v->time&&g_clock.header.scope&&PlanTextWidth(dc,v->strong,label)>limit-x){
        wchar_t duration[32];WeekDuration(v->total,duration);
        swprintf(label,256,g_russian?L"На этом ПК   %ls":L"On this PC   %ls",duration);
    }
    if(v->time)PlanText(dc,(RECT){x,y,limit,bottom},label,v->strong,TextColor(),DT_LEFT);
    if(v->count)WeekHeadings(dc,x,top);
    if(!v->count){
        RECT empty={x,top,end,c.bottom-Wk(WeekFooter())};PlanFill(dc,empty,PanelColor());
        const wchar_t *msg=!g_clock.header.scope?(g_russian?L"Нужна успешная синхронизация с Jira":L"Sync with Jira to see statistics"):
            !v->time&&g_history_request?(g_russian?L"Загружаем историю Jira…":L"Loading Jira history…"):
            v->query[0]?(g_russian?L"Нет совпадений за выбранный период":L"No matches in this period"):
            v->time?(g_russian?L"За этот период время не записано":L"No time tracked for this period"):
            (g_russian?L"За этот период нет задач":L"No tasks for this period");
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
        if(g_week.expanded&&d->itemID==(UINT)g_week.expanded){
            WeekGrid cols=WeekIssueColumns(r);
            PlanFill(dc,r,ProgressBlend(PanelColor(),AccentColor(),0.045));
            PlanFill(dc,(RECT){r.left,r.bottom-1,r.right,r.bottom},BorderColor());
            PlanFill(dc,(RECT){cols.key-Wk(13),r.top,cols.key-Wk(13)+1,r.bottom},BorderColor());
            WeekIssueHeadings(dc,cols,r.top,r.bottom);
            return;
        }
        WeekRow *row=WeekVisibleRow((int)d->itemID);if(!row)return;
        int mid=(r.top+r.bottom)/2;
        BOOL nested=WeekGroups()&&!row->rank,expanded=row->rank&&row->rank==g_week.expanded;
        BOOL hover=row->rank&&g_week.tip_row==(int)d->itemID;
        COLORREF background=hover?ProgressBlend(PanelColor(),AccentColor(),expanded?0.18:0.10):
            expanded||d->itemState&ODS_SELECTED?PopoverHeaderColor():
            nested?ProgressBlend(PanelColor(),AccentColor(),0.045):PanelColor();
        PlanFill(dc,r,background);
        PlanFill(dc,(RECT){r.left,r.bottom-1,r.right,r.bottom},BorderColor());
        WeekGrid c=row->rank?WeekColumns(r):WeekIssueColumns(r);wchar_t value[32];
        if(!nested){
            swprintf(value,32,L"%d",row->rank?row->rank:(int)d->itemID+1);
            PlanText(dc,(RECT){r.left,r.top,c.number,r.bottom},value,g_week.small,MutedColor(),DT_RIGHT);
        }
        if(row->rank){
            if(expanded)PlanFill(dc,(RECT){r.left,r.top,r.left+Wk(3),r.bottom-1},AccentColor());
            int x=c.key+Wk(5),a=Wk(3);
            POINT right[]={{x-1,mid-a},{x+a-1,mid},{x-1,mid+a}};
            POINT down[]={{x-a,mid-1},{x,mid+a-1},{x+a,mid-1}};
            HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,AccentColor());
            Polyline(dc,expanded?down:right,3);SelectObject(dc,old);
            PlanText(dc,(RECT){c.key+Wk(18),r.top,c.title-Wk(5),r.bottom},row->group.display,expanded?g_week.strong:g_week.font,AccentColor(),DT_LEFT);
            int total=WeekGroupSize(row);
            int counts[]={row->completed,row->canceled,row->other,total};
            int edges[]={c.title,c.reporter,c.created,c.status,c.value};
            for(int i=0;i<4;i++){
                if(edges[i]==edges[i+1])continue;
                swprintf(value,32,L"%d",counts[i]);
                PlanText(dc,(RECT){edges[i],r.top,edges[i+1],r.bottom},value,i==(g_week.grouping==WEEK_APPS?3:0)?g_week.strong:g_week.font,
                    i==1||i==2?MutedColor():TextColor(),DT_CENTER);
            }
            int part,base;WeekGroupShare(row,&part,&base,value);
            RECT track={c.value+Wk(8),mid-Wk(3),c.end-Wk(60),mid+Wk(3)};
            PlanPill(dc,track,ProgressBlend(PanelColor(),MutedColor(),0.13),Wk(6));
            if(part&&base){
                track.right=track.left+max(2,MulDiv(track.right-track.left,part,base));
                PlanPill(dc,track,g_week.grouping==WEEK_APPS?AccentColor():g_week.completed?WeekDoneBar():g_week.canceled?WeekCanceledBar():MutedColor(),Wk(6));
            }
            PlanText(dc,(RECT){track.right,r.top,c.end,r.bottom},value,g_week.font,TextColor(),DT_RIGHT);
            return;
        }
        if(nested)PlanFill(dc,(RECT){c.key-Wk(13),r.top,c.key-Wk(13)+1,r.bottom},BorderColor());
        PlanText(dc,(RECT){c.key,r.top,c.title-Wk(5),r.bottom},row->key,g_week.font,AccentColor(),DT_LEFT);
        PlanText(dc,(RECT){c.title,r.top,(g_week.time?c.created:c.game)-Wk(8),r.bottom},row->title,g_week.font,TextColor(),DT_LEFT);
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
            if(c.game<c.reporter)PlanText(dc,(RECT){c.game,r.top,c.reporter-Wk(8),r.bottom},row->games,g_week.font,MutedColor(),DT_LEFT);
            if(c.reporter<c.created)PlanText(dc,(RECT){c.reporter,r.top,c.created-Wk(6),r.bottom},row->reporter.display[0]?row->reporter.display:L"—",g_week.font,MutedColor(),DT_LEFT);
            if(c.created<c.value){
                PlanStamp(row->created,value);
                PlanText(dc,(RECT){c.created,r.top,c.value,r.bottom},value,g_week.font,MutedColor(),DT_CENTER);
            }
            int width=min(c.end-c.status-Wk(6),PlanTextWidth(dc,g_week.font,row->status)+Wk(16));
            int left=(c.status+c.end-width)/2;
            RECT pill={left,mid-Wk(10),left+width,mid+Wk(10)};
            PlanPill(dc,pill,row->fill,Wk(20));InflateRect(&pill,-Wk(5),0);
            PlanText(dc,pill,row->status,g_week.font,row->ink,DT_CENTER);
            PlanStamp(row->day,value);
        }
        PlanText(dc,(RECT){c.value,r.top,g_week.time?c.end:c.status,r.bottom},value,g_week.font,
            g_week.time?TextColor():MutedColor(),g_week.time?DT_RIGHT:DT_CENTER);
    }else{
        BOOL disabled=(d->itemState&ODS_DISABLED)!=0,hot=!disabled&&(g_hover_button==d->hwndItem||(d->itemState&ODS_SELECTED));
        if(id>=YEAR_PICK&&id<=YEAR_REPORTERS){YearDrawControl(d,hot);return;}
        BOOL primary=id>=WEEK_SUM&&id<=WEEK_TIME;
        BOOL dropdown=id==WEEK_STATUS||id==WEEK_PERIOD||id==WEEK_DATES||id==WEEK_DAY;
        BOOL on=id==(g_week.overview?WEEK_SUM:g_week.time?WEEK_TIME:WEEK_ISSUES)||(id==WEEK_DAY&&g_week.filter>=0)||
            (id==WEEK_STATUS&&g_week.mode!=(g_week.time?STAT_ALL:STAT_PAIR))||
            id==g_week.grouping;
        PlanFill(dc,r,WindowColor());
        if(dropdown){
            PlanPill(dc,r,on||hot?AccentColor():BorderColor(),Wk(7));InflateRect(&r,-1,-1);
            PlanPill(dc,r,on||hot?PopoverHeaderColor():PanelColor(),Wk(6));
            int x=r.right-Wk(10),y=(r.top+r.bottom)/2;
            COLORREF ink=hot||on?AccentColor():TextColor();
            wchar_t range[48];GetWindowTextW(d->hwndItem,range,48);
            PlanText(dc,(RECT){r.left+Wk(3),r.top,r.right-Wk(18),r.bottom},range,g_week.font,ink,DT_CENTER);
            POINT arrow[]={{x-Wk(3),y-Wk(1)},{x,y+Wk(2)},{x+Wk(3),y-Wk(1)}};
            HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ink);
            Polyline(dc,arrow,3);SelectObject(dc,old);
        }else if(id>=WEEK_TASKS&&id<=WEEK_APPS){
            WeekSegment(dc,r,id==WEEK_TASKS,id==WEEK_APPS,on,hot,FALSE);
        }else if(primary){
            WeekSegment(dc,r,id==WEEK_SUM,id==WEEK_TIME,on,hot,TRUE);
        }else{
            PlanPill(dc,r,hot||on?AccentColor():BorderColor(),Wk(7));
            InflateRect(&r,-1,-1);PlanPill(dc,r,hot||on?PopoverHeaderColor():PanelColor(),Wk(6));
        }
        COLORREF active_ink=g_dark?RGB(14,26,38):RGB(255,255,255);
        if(!dropdown){
            wchar_t label[300];GetWindowTextW(d->hwndItem,label,_countof(label));
            if(id==WEEK_COPY&&r.right-r.left<Wk(125)&&!wcscmp(label,L"Скопировать отчёт"))wcscpy_s(label,64,L"Копировать");
            PlanText(dc,r,label,on?g_week.strong:g_week.font,disabled?MutedColor():on&&primary?active_ink:on||hot||id==WEEK_COPY?AccentColor():TextColor(),DT_CENTER);
        }
        WeekFocus(d,on&&primary?active_ink:AccentColor());
    }
}
/* Paint each moving cell in one blit so its background never flashes between frames. */
static void WeekPaintChartItem(const DRAWITEMSTRUCT *item)
{
    BOOL group=item->CtlID==YEAR_APPS||item->CtlID==YEAR_REPORTERS;
    if(group&&item->itemID>=(UINT)g_week.panels[item->CtlID-YEAR_APPS].count)return;
    RECT r=item->rcItem;
    if(IsRectEmpty(&r))return;
    int width=r.right-r.left,height=r.bottom-r.top;
    HDC buffer=CreateCompatibleDC(item->hDC);
    HBITMAP image=buffer?CreateCompatibleBitmap(item->hDC,width,height):NULL;
    HGDIOBJ old=image?SelectObject(buffer,image):NULL;
    DRAWITEMSTRUCT draw=*item;
    if(old){
        draw.hDC=buffer;
        SetViewportOrgEx(buffer,-r.left,-r.top,NULL);
    }
    if(group)YearDrawGroup(&draw);else WeekDraw(&draw);
    if(old){
        BitBlt(item->hDC,r.left,r.top,width,height,buffer,r.left,r.top,SRCCOPY);
        SelectObject(buffer,old);
    }
    if(image)DeleteObject(image);
    if(buffer)DeleteDC(buffer);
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
            .grouping=WEEK_TASKS,.sort_column=WSORT_FINISHED,.mode=STAT_PAIR,.other_mode=STAT_ALL,.tip_row=-1,.overview=TRUE,.metric=WEEK_METRIC_BOTH};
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
        for(int i=WEEK_TASKS;i<=WEEK_DATES;i++)if(!CreateOwnerButton(w,i,L""))return -1;
        for(int i=YEAR_PICK;i<=YEAR_DEC;i++)if(!CreateOwnerButton(w,i,L""))return -1;
        g_week.search=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,w,(HMENU)WEEK_SEARCH,g_instance,NULL);
        if(!g_week.search||!CreateOwnerButton(w,IDC_CLEAR_SEARCH,L""))return -1;
        SendMessageW(g_week.search,EM_SETLIMITTEXT,255,0);
        g_week.list=CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD|WS_TABSTOP|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|
            LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL,0,0,0,0,w,(HMENU)WEEK_ROWS,g_instance,NULL);
        if(!g_week.list)return -1;
        SetWindowSubclass(g_week.list,WeekListProc,1,0);
        for(int p=0;p<PANEL_COUNT;p++){
            HWND list=CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD|WS_TABSTOP|LBS_OWNERDRAWFIXED|
                LBS_HASSTRINGS|LBS_NOSEL|LBS_NOINTEGRALHEIGHT|WS_VSCROLL,0,0,0,0,w,(HMENU)(INT_PTR)(YEAR_APPS+p),g_instance,NULL);
            if(!list)return -1;
            g_week.panels[p]=(WeekPanel){.list=list,.hot=-1,.pressed=-1};
            SetWindowSubclass(list,WeekGroupProc,1,p);
        }
        g_week.metrics_tip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,NULL,
            WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,0,0,0,0,w,NULL,g_instance,NULL);
        if(g_week.metrics_tip){
            TOOLINFOW tool={.cbSize=sizeof(tool)-sizeof(void*),.hwnd=w,.uId=1,.uFlags=TTF_SUBCLASS,.lpszText=LPSTR_TEXTCALLBACKW};
            for(tool.uId=1;tool.uId<=WEEK_RATE_TIP;tool.uId++)
                SendMessageW(g_week.metrics_tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            for(int i=YEAR_JAN;i<=YEAR_REPORTERS;i++){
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
        m->ptMinTrackSize=(POINT){MulDiv(640,dpi,96),MulDiv(448,dpi,96)};
        MONITORINFO info={sizeof(info)};
        if(GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&info)){
            m->ptMinTrackSize.x=min(m->ptMinTrackSize.x,info.rcWork.right-info.rcWork.left);
            m->ptMinTrackSize.y=min(m->ptMinTrackSize.y,info.rcWork.bottom-info.rcWork.top);
        }
        return 0;
    }
    case WM_SIZE:if(g_week.list&&wp!=SIZE_MINIMIZED)WeekLayout();return 0;
    case WM_DPICHANGED:{
        RECT *r=(RECT*)lp;SetWindowPos(w,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS);
        RefreshWeek();return 0;
    }
    case WM_NOTIFY:{
        NMHDR *note=(NMHDR*)lp;
        if(note->hwndFrom==g_week.metrics_tip&&note->code==TTN_GETDISPINFOW&&note->idFrom==WEEK_METHOD_TIP){
            ((NMTTDISPINFOW*)lp)->lpszText=WeekMethodText();return 0;
        }
        if(note->hwndFrom==g_week.metrics_tip&&note->code==TTN_GETDISPINFOW&&note->idFrom==WEEK_RATE_TIP){
            ((NMTTDISPINFOW*)lp)->lpszText=YearRateTip();return 0;
        }
        if(note->hwndFrom==g_week.metrics_tip&&note->code==TTN_GETDISPINFOW&&(note->idFrom>WEEK_RATE_TIP)){
            int id=GetDlgCtrlID((HWND)note->idFrom);
            if(id==YEAR_APPS||id==YEAR_REPORTERS){
                ((NMTTDISPINFOW*)lp)->lpszText=(LPWSTR)(id==YEAR_APPS?
                    (g_russian?L"Нажмите на приложение, чтобы увидеть задачи. Каждая задача учитывается один раз в каждом приложении из Components.":
                    L"Click an app to see tasks. Each task counts once per distinct Jira component."):
                    (g_russian?L"Нажмите на имя, чтобы раскрыть задачи репо́ртера.":L"Click a name to expand the reporter’s tasks."));
                return 0;
            }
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
    case WM_SETCURSOR:
        if((HWND)wp==w&&LOWORD(lp)==HTCLIENT){
            POINT p;GetCursorPos(&p);ScreenToClient(w,&p);
            if(WeekSortHit(p)>=0){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
        }
        break;
    case WM_LBUTTONDOWN:{
        int col=WeekSortHit((POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
        if(col<0)break;
        g_week.ascending=col==g_week.sort_column?!g_week.ascending:col!=WSORT_CREATED&&col!=WSORT_FINISHED;
        g_week.sort_column=col;
        qsort(g_week.rows,g_week.count,sizeof(*g_week.rows),WeekOrder);
        g_week.tip_row=-1;
        WeekFillList(-1,0,NULL);return 0;
    }
    case WM_MOUSEWHEEL:
        if(g_week.overview){
            for(int p=0;p<PANEL_COUNT;p++){
                HWND list=g_week.panels[p].list;RECT r;GetWindowRect(list,&r);
                if(IsWindowVisible(list)&&PtInRect(&r,(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}))
                    return SendMessageW(list,msg,wp,lp);
            }
        }else WeekScroll(wp);
        return 0;
    case WM_TIMER:
        if(wp==YEAR_MOTION_TIMER)YearMotionTick(w,GetTickCount64());
        else if(wp==2){KillTimer(w,2);WeekCopyCaption();}
        else if(!IsIconic(w))WeekUpdateTime();
        return 0;
    case WM_MEASUREITEM:
        if(MeasureNativeMenuItem(w,(MEASUREITEMSTRUCT*)lp))return TRUE;
        ((MEASUREITEMSTRUCT*)lp)->itemHeight=Wk(WEEK_ROW_HEIGHT);return TRUE;
    case WM_DRAWITEM:
        if(((DRAWITEMSTRUCT*)lp)->CtlType==ODT_MENU)DrawNativeMenuItem((DRAWITEMSTRUCT*)lp);
        else if(wp>=YEAR_JAN&&wp<=YEAR_REPORTERS)WeekPaintChartItem((DRAWITEMSTRUCT*)lp);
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
        if(id==YEAR_PICK){
            if(!YearPick(w))return 0;
        }else if(id>=YEAR_BOTH&&id<=YEAR_CANCELED){
            int metric=YearMetrics[id-YEAR_BOTH];
            if(!g_week.overview||metric==g_week.metric)return 0;
            if(YearAvailable()&&CommentAnimationEnabled())YearBeginMotion(w);
            else YearStopMotion(w);
            g_week.metric=metric;
            for(int p=0;p<PANEL_COUNT;p++)SendMessageW(g_week.panels[p].list,LB_SETTOPINDEX,0,0);
            WeekRebuild(TRUE);
            return 0;
        }
        else if(id>=YEAR_JAN&&id<=YEAR_DEC){
            int m=id-YEAR_JAN+1;if(!YearHasMonth(m))return 0;
            g_week.month=g_week.month==m?0:m;
        }else if(id==YEAR_RESET)g_week.month=0;
        else if(id==YEAR_SHOW||id==YEAR_OPEN_APP||id==YEAR_OPEN_REPORTER){
            if(!g_week.overview)return 0;
            g_week.grouping=WEEK_TASKS;
            if(id!=YEAR_SHOW){
                BOOL apps=id==YEAR_OPEN_APP;
                WeekPanel *panel=&g_week.panels[apps?PANEL_APPS:PANEL_REPORTERS];
                if(lp<0||lp>=panel->count)return 0;
                /* Ranks and display names can differ across views. Select by identity. */
                wcscpy_s(g_week.group_id,_countof(g_week.group_id),panel->rows[lp].id);
                g_week.jump_group=TRUE;
                g_week.grouping=apps?WEEK_APPS:WEEK_REPORTERS;
            }
            g_week.query[0]=0;g_week.overview=FALSE;
            g_week.period=g_week.month?SUMMARY_MONTH:SUMMARY_YEAR;
            SYSTEMTIME current=PlanDate(g_week.today);
            int years=current.wYear-g_week.annual.year;
            g_week.summary_back=g_week.month?12*years+current.wMonth-g_week.month:years;
            g_week.time_back=0;g_week.filter=-1;
            g_week.mode=g_week.metric==WEEK_METRIC_DONE?STAT_DONE:g_week.metric==WEEK_METRIC_CANCELED?STAT_CANCELED:STAT_PAIR;
            g_week.opening=TRUE;SetWindowTextW(g_week.search,g_week.query);g_week.opening=FALSE;
            SetFocus(GetDlgItem(w,WEEK_ISSUES));
        }else if(id>=WEEK_TASKS&&id<=WEEK_APPS){
            if(g_week.grouping!=id)g_week.expanded=0;
            g_week.grouping=id;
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
        else if(id==WEEK_PERIOD){
            int choice=WeekPickFilter(w,id);if(choice<0)return 0;
            g_week.period=SUMMARY_WEEK+choice;g_week.summary_back=g_week.time_back=0;g_week.filter=-1;
            WeekSavePeriod(g_week.period);
        }else if(id==WEEK_DAY&&WeekDays()){
            int choice=WeekPickFilter(w,id);if(choice<0)return 0;
            g_week.filter=choice-1;
        }
        else if(id==WEEK_DATES&&g_week.period!=SUMMARY_CUSTOM){
            int selected=WeekPickDates(w);
            if(selected<0||w!=g_week_window)return 0;
            int *back=g_week.time?&g_week.time_back:&g_week.summary_back;
            *back=selected;
            if(g_week.time)g_week.filter=-1;
        }else return 0;
        SendMessageW(g_week.list,LB_SETCURSEL,-1,0);
        SendMessageW(g_week.list,LB_SETTOPINDEX,0,0);
        for(int p=0;p<PANEL_COUNT;p++)SendMessageW(g_week.panels[p].list,LB_SETTOPINDEX,0,0);
        RefreshWeek();
        if((id==YEAR_OPEN_APP||id==YEAR_OPEN_REPORTER)&&g_week.expanded)SetFocus(g_week.list);
        return 0;
    }
    case WM_DESTROY:
        YearStopMotion(w);
        WeekTick(TRUE);free(g_week.rows);free(g_week.issues);free(g_week.members);WeekClearPanels(&g_week);
        WeekFontsFree();g_week=(WeekView){0};g_week_window=NULL;return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static RECT WeekInitialBounds(RECT work,UINT dpi)
{
    int width=work.right-work.left,height=work.bottom-work.top;
    int w=min(width,MulDiv(852,dpi,96)),h=min(height,MulDiv(634,dpi,96));
    int left=work.left+(width-w)/2,top=work.top+(height-h)/2;
    return (RECT){left,top,left+w,top+h};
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
    RECT bounds=WeekInitialBounds(info.rcWork,g_dpi);
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,NULL,NULL,g_instance,NULL);
    if(window){ShowWindow(window,SW_SHOWNORMAL);SetFocus(GetDlgItem(window,WEEK_SUM));}
}
