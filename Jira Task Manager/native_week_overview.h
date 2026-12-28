/* Yearly overview. The owner-drawn columns are real buttons for keyboard users. */
/* Keep the summary, chart controls and keyboard order in sync. */
static const int YearMetrics[WEEK_METRIC_ROWS]={WEEK_METRIC_BOTH,WEEK_METRIC_DONE,WEEK_METRIC_CANCELED};
static RECT YearSummary(RECT c)
{
    return (RECT){Wk(14),Wk(50),c.right-Wk(14),Wk(110)};
}
static RECT YearRateRect(RECT c)
{
    RECT r=YearSummary(c);r.top=r.bottom;r.bottom+=Wk(25);return r;
}
static RECT WeekMetricRect(RECT c,int row)
{
    RECT r=YearSummary(c);
    int start=r.left+max(Wk(170),(r.right-r.left)/4),span=r.right-start;
    for(int i=0;i<WEEK_METRIC_ROWS;i++)if(YearMetrics[i]==row)
        return (RECT){start+i*span/WEEK_METRIC_ROWS,r.top,start+(i+1)*span/WEEK_METRIC_ROWS,r.bottom};
    return (RECT){0};
}
static RECT YearChart(RECT c)
{
    /* A month changes the contents of the cards, never the chart's hit targets. */
    int available=c.bottom-Wk(WeekFooter());
    int top=YearRateRect(c).bottom+Wk(10);
    /* Leave seven rows in the lower panels and give the rest to the chart. */
    int bottom=available-min(Wk(g_density?192:210),max(Wk(132),(available-top)*53/100));
    return (RECT){Wk(14),top,c.right-Wk(14),max(top+Wk(130),bottom)};
}
static int YearSplit(RECT c){return c.right/2;}
static RECT YearPanelRect(RECT c,int p)
{
    int split=YearSplit(c);
    return (RECT){p==PANEL_APPS?Wk(14):split+Wk(5),YearChart(c).bottom+Wk(10),
        p==PANEL_APPS?split-Wk(5):c.right-Wk(14),c.bottom-Wk(WeekFooter())};
}
static BOOL YearAvailable(void){return g_clock.header.scope&&g_week.unknown>=0;}
static BOOL YearHasMonth(int m){return m>=g_week.annual.start_month&&m<=min(12,g_week.annual.full_months+1);}
static BOOL YearCanPick(void){return g_week.first_year<PlanDate(g_week.today).wYear||g_week.selected_year!=0;}
static RECT YearMethodRect(RECT c)
{
    RECT r=YearSummary(c);
    r.right=WeekMetricRect(c,WEEK_METRIC_BOTH).left;
    if(YearCanPick())r.top+=Wk(33);
    return r;
}
static BOOL YearPick(HWND w)
{
    if(!YearCanPick())return FALSE;
    HMENU menu=CreateNativeMenu();if(!menu)return FALSE;
    int current=PlanDate(g_week.today).wYear,first=min(g_week.first_year,g_week.annual.year);
    for(int year=current;year>=first;year--){
        wchar_t label[16];swprintf(label,16,L"%d",year);
        AddNativeMenuItem(menu,year==g_week.annual.year?MF_CHECKED:0,current-year+1,label);
    }
    RECT r;GetWindowRect(GetDlgItem(w,YEAR_PICK),&r);
    int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,r.left,r.bottom,0,w,NULL);
    DestroyNativeMenu(menu);
    if(w!=g_week_window||choice<=0||choice>current-first+1||current-choice+1==g_week.annual.year)return FALSE;
    g_week.selected_year=choice==1?0:current-choice+1;
    g_week.month=0;
    return TRUE;
}
static const wchar_t *YearMode(int i)
{
    return i==WEEK_METRIC_BOTH?(g_russian?L"Всего":L"Total"):WeekMetricNames[i];
}
/* Interpolate screen proportions only. Counts, tooltips and drill-down always
   refer to the selected metric, even on the first frame. */
enum { YEAR_MOTION_TIMER=3, YEAR_MOTION_MS=250, YEAR_VISIBLE_GROUPS=12 };
typedef struct YearColumn { double fraction; COLORREF color; } YearColumn;
typedef struct YearGroupStart { wchar_t id[258]; double fraction; } YearGroupStart;
typedef struct YearMotion {
    BOOL active;
    ULONGLONG started;
    double progress;
    YearColumn columns[12];
    int count[PANEL_COUNT];
    YearGroupStart groups[PANEL_COUNT][YEAR_VISIBLE_GROUPS];
} YearMotion;
static YearMotion year_motion;

static YearColumn YearColumnFrame(int m)
{
    int n=WeekMonthValue(m);
    BOOL full=YearHasMonth(m)&&m<=g_week.annual.full_months;
    BOOL peak=full&&n&&g_week.peak&&n==WeekMonthValue(g_week.peak);
    BOOL low=full&&!peak&&g_week.low&&n==WeekMonthValue(g_week.low);
    YearColumn column={(double)n/max(1,g_week.ceiling),
        m==g_week.month||peak?AccentColor():low?MutedColor():ProgressBlend(PanelColor(),AccentColor(),g_dark?0.58:0.39)};
    if(year_motion.active){
        YearColumn from=year_motion.columns[m-1];
        column.fraction=from.fraction+(column.fraction-from.fraction)*year_motion.progress;
        column.color=ProgressBlend(from.color,column.color,year_motion.progress);
    }
    return column;
}
static double YearGroupFrame(int p,const WeekBreakdown *row)
{
    int total=g_week.month?WeekMonthValue(g_week.month):WeekMetricValue(g_week.metric,g_week.annual.done,g_week.annual.canceled);
    double target=(double)row->count/max(1,total);
    if(!year_motion.active)return target;
    double from=0;
    for(int i=0;i<year_motion.count[p];i++){
        const YearGroupStart *old=&year_motion.groups[p][i];
        if(!(p==PANEL_APPS?_wcsicmp(old->id,row->id):wcscmp(old->id,row->id))){
            from=old->fraction;break;
        }
    }
    return from+(target-from)*year_motion.progress;
}
static void YearStopMotion(HWND w)
{
    if(!year_motion.active)return;
    KillTimer(w,YEAR_MOTION_TIMER);
    ZeroMemory(&year_motion,sizeof(year_motion));
}
static void YearBeginMotion(HWND w)
{
    /* Sample the last frame on a rapid reversal. Never retain row pointers
       across WeekCollect, which reallocates and reorders both groups. */
    YearMotion next={0};
    for(int m=1;m<=12;m++)next.columns[m-1]=YearColumnFrame(m);
    for(int p=0;p<PANEL_COUNT;p++){
        WeekPanel *panel=&g_week.panels[p];
        int first=max(0,(int)SendMessageW(panel->list,LB_GETTOPINDEX,0,0));
        for(int i=first;i<panel->count&&next.count[p]<YEAR_VISIBLE_GROUPS;i++){
            YearGroupStart *start=&next.groups[p][next.count[p]++];
            wcscpy_s(start->id,_countof(start->id),panel->rows[i].id);
            start->fraction=YearGroupFrame(p,panel->rows+i);
        }
    }
    YearStopMotion(w);
    if(SetTimer(w,YEAR_MOTION_TIMER,16,NULL)){
        next.active=TRUE;next.started=GetTickCount64();year_motion=next;
    }
}
static void YearMotionTick(HWND w,ULONGLONG now)
{
    if(!year_motion.active)return;
    double t=(double)(now-year_motion.started)/YEAR_MOTION_MS;
    if(t>=1||IsIconic(w)||!g_week.overview)YearStopMotion(w);
    else year_motion.progress=t*t*(3-2*t);
    for(int id=YEAR_JAN;id<=YEAR_DEC;id++)InvalidateRect(GetDlgItem(w,id),NULL,FALSE);
    for(int p=0;p<PANEL_COUNT;p++)InvalidateRect(g_week.panels[p].list,NULL,FALSE);
}
static void YearFillBreakdown(WeekPanel *panel)
{
    HWND list=panel->list;
    panel->wheel=0;panel->hot=-1;
    int top=(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    for(int i=0;i<panel->count;i++){
        const WeekBreakdown *row=panel->rows+i;
        wchar_t label[288];
        swprintf(label,_countof(label),L"%ls · %d",row->label,row->count);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)label);
    }
    if(top>0&&top<panel->count)SendMessageW(list,LB_SETTOPINDEX,top,0);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
}
static void YearDrawGroup(const DRAWITEMSTRUCT *d)
{
    WeekPanel *panel=&g_week.panels[d->CtlID-YEAR_APPS];
    if(d->itemID>=(UINT)panel->count)return;
    const WeekBreakdown *row=panel->rows+d->itemID;
    HDC dc=d->hDC;RECT r=d->rcItem;
    BOOL hot=panel->hot==(int)d->itemID,pressed=hot&&panel->pressed==panel->hot;
    BOOL focus=(d->itemState&ODS_FOCUS)!=0;
    PlanFill(dc,r,hot||focus?ProgressBlend(PanelColor(),AccentColor(),pressed?0.21:0.10):PanelColor());
    if(focus||pressed)PlanFill(dc,(RECT){r.left,r.top,r.left+Wk(2),r.bottom},AccentColor());
    InflateRect(&r,-Wk(4),0);
    int start=r.left+max(Wk(142),(r.right-r.left)*59/100),stop=r.right-Wk(36),mid=(r.top+r.bottom)/2;
    if(stop-start<Wk(28))start=stop;
    PlanText(dc,(RECT){r.left,r.top,start-Wk(8),r.bottom},row->label,g_week.font,AccentColor(),DT_LEFT);
    if(stop>start){
        RECT bar={start,mid-Wk(2),stop,mid+Wk(2)};
        PlanPill(dc,bar,ProgressBlend(PanelColor(),MutedColor(),0.13),Wk(4));
        double fraction=YearGroupFrame(d->CtlID-YEAR_APPS,row);
        bar.right=start+max(Wk(4),(int)((stop-start)*fraction+0.5));
        if(fraction>0)PlanPill(dc,bar,ProgressBlend(PanelColor(),AccentColor(),0.55),Wk(4));
    }
    wchar_t text[24];swprintf(text,24,L"%d",row->count);
    PlanText(dc,r,text,g_week.strong,TextColor(),DT_RIGHT);
}
static void YearLayout(HWND w,RECT c)
{
    RECT r=YearChart(c);
    BOOL show=g_week.overview&&YearAvailable();
    for(int p=0;p<PANEL_COUNT;p++){
        WeekPanel *panel=g_week.panels+p;RECT card=YearPanelRect(c,p);
        int top=card.top+Wk(32),space=card.bottom-Wk(5)-top;
        int height=max(Wk(20),min(Wk(23),space/7));
        int rows=max(1,space/height);
        SendMessageW(panel->list,LB_SETITEMHEIGHT,0,height);
        PlacePlanControl(panel->list,card.left+Wk(12),top,card.right-card.left-2*Wk(12),rows*height,show&&panel->count>0);
    }
    int edge=r.right-Wk(10),x=r.left+Wk(10),width=edge-x;
    RECT card=YearSummary(c);
    PlacePlanControl(GetDlgItem(w,YEAR_PICK),card.left+Wk(7),card.top+Wk(5),
        WeekMetricRect(c,WEEK_METRIC_BOTH).left-card.left-Wk(14),Wk(28),show&&YearCanPick());
    for(int i=0;i<WEEK_METRIC_ROWS;i++){
        int left=edge-Wk(74*(WEEK_METRIC_ROWS-i)),right=edge-Wk(74*(WEEK_METRIC_ROWS-i-1));
        PlacePlanControl(GetDlgItem(w,YEAR_BOTH+i),left,r.top+Wk(7),right-left,Wk(25),show);
    }
    PlacePlanControl(GetDlgItem(w,YEAR_RESET),edge-Wk(224),r.bottom-Wk(31),Wk(84),Wk(25),show&&g_week.month!=0);
    PlacePlanControl(GetDlgItem(w,YEAR_SHOW),edge-Wk(138),r.bottom-Wk(31),Wk(138),Wk(25),show);
    for(int i=0;i<12;i++){
        HWND b=GetDlgItem(w,YEAR_JAN+i);
        int start=x+i*width/12;
        PlacePlanControl(b,start,r.top+Wk(37),x+(i+1)*width/12-start,r.bottom-r.top-Wk(72),show);
        EnableWindow(b,show&&YearHasMonth(i+1));
    }
}
static BOOL YearMonthChange(int m,wchar_t out[96])
{
    WeekYear *a=&g_week.annual;
    out[0]=0;
    if(m>a->full_months||!YearHasMonth(m)||WeekMetricIncomplete(g_week.metric))return FALSE;
    if(m==1?g_week.first_year>=a->year:m<=a->start_month)return FALSE;
    int prior=m==1?WeekMetricValue(g_week.metric,a->prior_december[0],a->prior_december[1]):WeekMonthValue(m-1);
    int delta=WeekMonthValue(m)-prior;
    if(delta)swprintf(out,96,g_russian?L"%+d к прошлому месяцу":L"%+d vs. prior month",delta);
    else wcscpy_s(out,96,g_russian?L"как в прошлом месяце":L"same as last month");
    return TRUE;
}
static const wchar_t *YearMonthTip(int m)
{
    WeekView *v=&g_week;
    if(!YearHasMonth(m))return WeekMonthName(m);
    int *counts=v->annual.months[m-1];
    wchar_t change[96],line[128]=L"";
    if(YearMonthChange(m,change))swprintf(line,128,L"\n%ls · %ls",YearMode(v->metric),change);
    if(m>v->annual.full_months)wcscpy_s(line,128,g_russian?L"\nМесяц ещё идёт":L"\nMonth in progress");
    swprintf(v->metrics_text,_countof(v->metrics_text),L"%ls · %ls %d\nDone %d · Canceled %d%ls",
        WeekMonthName(m),YearMode(WEEK_METRIC_BOTH),counts[0]+counts[1],counts[0],counts[1],line);
    return v->metrics_text;
}
static void YearLabels(HWND w)
{
    SetWindowTextW(g_week.panels[PANEL_APPS].list,g_russian?L"Приложения":L"Applications");
    SetWindowTextW(g_week.panels[PANEL_REPORTERS].list,g_russian?L"Кто поставил задачи":L"Reported by");
    wchar_t year[48];swprintf(year,48,g_russian?L"Итоги за %d год":L"%d year summary",g_week.annual.year);
    SetDlgItemTextW(w,YEAR_PICK,year);
    for(int i=0;i<WEEK_METRIC_ROWS;i++)SetDlgItemTextW(w,YEAR_BOTH+i,YearMode(YearMetrics[i]));
    for(int m=1;m<=12;m++)SetDlgItemTextW(w,YEAR_JAN+m-1,YearMonthTip(m));
    SetDlgItemTextW(w,YEAR_RESET,g_russian?L"Весь год":L"Full year");
    SetDlgItemTextW(w,YEAR_SHOW,g_week.month?(g_russian?L"К задачам  ›":L"View tasks  ›"):
        (g_russian?L"Задачи за год  ›":L"Year’s tasks  ›"));
}
static void YearDrawControl(const DRAWITEMSTRUCT *d,BOOL hot)
{
    HDC dc=d->hDC;RECT r=d->rcItem;int id=d->CtlID;
    WeekView *v=&g_week;
    PlanFill(dc,r,PanelColor());
    if(id==YEAR_PICK){
        wchar_t year[48];GetWindowTextW(d->hwndItem,year,48);
        COLORREF ink=hot?AccentColor():TextColor();
        int x=min(r.right-Wk(8),PlanTextWidth(dc,v->strong,year)+Wk(16)),y=r.bottom/2;
        if(hot)PlanPill(dc,r,ProgressBlend(PanelColor(),AccentColor(),0.07),Wk(8));
        PlanText(dc,(RECT){Wk(5),0,x-Wk(6),r.bottom},year,v->strong,ink,DT_LEFT);
        POINT arrow[]={{x-Wk(3),y-Wk(1)},{x,y+Wk(2)},{x+Wk(3),y-Wk(1)}};
        HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ink);
        Polyline(dc,arrow,3);SelectObject(dc,old);
    }else if(id<YEAR_JAN){
        BOOL on=id<=YEAR_CANCELED&&YearMetrics[id-YEAR_BOTH]==v->metric;
        if(id<=YEAR_CANCELED)WeekSegment(dc,r,id==YEAR_BOTH,id==YEAR_CANCELED,on,hot,FALSE);
        else if(hot)PlanPill(dc,r,ProgressBlend(PanelColor(),AccentColor(),0.07),Wk(8));
        wchar_t label[64];GetWindowTextW(d->hwndItem,label,64);
        PlanText(dc,r,label,on?v->strong:v->font,on||hot||id>=YEAR_RESET?AccentColor():TextColor(),DT_CENTER);
    }else{
        int m=id-YEAR_JAN+1,mid=r.right/2,y=r.bottom-Wk(23);
        BOOL valid=YearHasMonth(m),selected=m==v->month,partial=m>v->annual.full_months;
        int n=WeekMonthValue(m);
        BOOL peak=valid&&!partial&&n&&v->peak&&n==WeekMonthValue(v->peak);
        if(hot||selected)PlanPill(dc,(RECT){1,0,r.right-1,r.bottom},ProgressBlend(PanelColor(),AccentColor(),selected?0.13:0.06),Wk(8));
        YearColumn frame=YearColumnFrame(m);
        int height=valid&&frame.fraction>0?max(2,(int)(frame.fraction*max(2,y-Wk(20))+0.5)):0;
        int half=max(2,min(Wk(20),r.right/4));
        if(height){
            RECT column={mid-half,y-height,mid+half,y};
            PlanFill(dc,column,frame.color);
            if(partial){
                int save=SaveDC(dc);
                IntersectClipRect(dc,column.left,column.top,column.right,column.bottom);
                SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,PanelColor());
                for(int i=-height;i<2*half;i+=max(3,Wk(5))){
                    MoveToEx(dc,column.left+i,y,NULL);LineTo(dc,column.left+i+height,y-height);
                }
                RestoreDC(dc,save);
            }
        }
        wchar_t number[24]=L"—";if(valid)swprintf(number,24,L"%d",n);
        PlanText(dc,(RECT){0,y-height-Wk(20),r.right,y-height},number,selected||peak?v->strong:v->font,
            !valid?MutedColor():selected||peak?AccentColor():TextColor(),DT_CENTER);
        PlanFill(dc,(RECT){0,y,r.right,y+1},BorderColor());
        PlanText(dc,(RECT){0,y+1,r.right,r.bottom},PlanMonth(m),selected?v->strong:v->small,
            selected?AccentColor():MutedColor(),DT_CENTER);
    }
    WeekFocus(d,AccentColor());
}
static BOOL YearCompare(void)
{
    return g_week.annual.has_prior&&!WeekMetricIncomplete(WEEK_METRIC_BOTH);
}
static wchar_t *YearRateTip(void)
{
    WeekYear *a=&g_week.annual;
    wchar_t rate[128],compare[180]=L"",months[224]=L"",sum[192]=L"",current[112]=L"";
    if(WeekMetricIncomplete(WEEK_METRIC_DONE))return WeekMetricsText(WEEK_METRIC_DONE);
    WeekRateFormula(a->monthly,TRUE,rate);
    /* The annual average always uses Done, independently of the chart filter. */
    int periods=a->monthly.periods;
    for(int i=0;i<periods;i++){
        int month=a->start_month+i,n=a->months[month-1][0];
        size_t used=wcslen(months);
        swprintf(months+used,_countof(months)-used,L"%ls%ls %d",
            i%3?L"  ·  ":L"\n",PlanMonth(month),n);
        if(periods>1){
            used=wcslen(sum);
            swprintf(sum+used,_countof(sum)-used,L"%ls%d",i?L" + ":L"\n\n",n);
        }
    }
    if(periods>1){
        size_t used=wcslen(sum);
        swprintf(sum+used,_countof(sum)-used,L" = %d",a->monthly.completed);
    }
    if(periods&&a->full_months<12){
        swprintf(current,_countof(current),g_russian?
            L"\n\n%ls ещё идёт и уже входит в расчёт.":
            L"\n\n%ls is still in progress and counts toward the average.",
            WeekMonthName(a->full_months+1));
    }
    if(YearCompare()){
        wchar_t first[16],last[16];PlanStamp(a->prior_first,first);PlanStamp(a->prior_last,last);
        int total=a->done+a->canceled;
        swprintf(compare,180,g_russian?L"\n\nГотово за %ls – %ls · %d\nИзменение за год · %d − %d = %+d":
            L"\n\nTotal closed in %ls – %ls · %d\nYearly change · %d − %d = %+d",
            first,last,a->prior_total,total,a->prior_total,total-a->prior_total);
    }
    swprintf(g_week.metrics_text,_countof(g_week.metrics_text),g_russian?
        L"Среднее за месяц · только Done%ls%ls\n%ls%ls\n\n"
        L"Считаем с месяца первого Done или Canceled,\nв следующие годы — с января. Месяцы без задач\nтоже учитываем.%ls":
        L"Monthly average · Done only%ls%ls\n%ls%ls\n\n"
        L"Start with the first month with a Done or Canceled task,\nthen January in later years. Months with zero tasks\nalso count.%ls",
        months,sum,rate,current,compare);
    return g_week.metrics_text;
}
static void YearPaintRate(HDC dc,RECT r)
{
    WeekYear *a=&g_week.annual;
    wchar_t text[160],value[32];HFONT font=g_week.small;
    InflateRect(&r,-Wk(12),0);
    PlanFill(dc,(RECT){r.left,r.top,r.right,r.top+1},BorderColor());
    if(YearCompare()){
        int delta=a->done+a->canceled-a->prior_total;
        swprintf(text,160,g_russian?L"Готово · к тому же периоду %d г.   %+d":L"Total vs. same period in %d   %+d",
            a->year-1,delta);
        PlanText(dc,r,text,font,MutedColor(),DT_RIGHT);
        r.right-=PlanTextWidth(dc,font,text)+Wk(10);
    }
    if(WeekMetricIncomplete(WEEK_METRIC_DONE))
        wcscpy_s(text,160,g_russian?L"Среднее Done за месяц · не хватает дат закрытия":L"Done per month · missing closing dates");
    else if(!a->monthly.periods)
        wcscpy_s(text,160,g_russian?L"Среднее Done за месяц · нет данных":L"Done per month · no data yet");
    else{
        WeekRateText(a->monthly,value);
        wchar_t start[16],last[16];PlanStamp(a->monthly.from,start);PlanStamp(a->monthly.until-1,last);
        swprintf(text,160,g_russian?L"В среднем %ls Done в месяц   ·   %ls – %ls":L"Average %ls Done per month   ·   %ls – %ls",value,start,last);
        if(PlanTextWidth(dc,font,text)>r.right-r.left)
            swprintf(text,160,g_russian?L"В среднем %ls Done в месяц · %.5ls–%.5ls":L"Average %ls Done per month · %.5ls–%.5ls",value,start,last);
        if(a->year==g_week.first_year){
            const wchar_t *why=g_russian?L"   ·   с месяца первого закрытия":L"   ·   from the first month with a closure";
            if(PlanTextWidth(dc,font,text)+PlanTextWidth(dc,font,why)<=r.right-r.left)wcscat_s(text,160,why);
        }
    }
    PlanText(dc,r,text,font,TextColor(),DT_LEFT);
}
static void YearPaintSummary(HDC dc,RECT c)
{
    WeekView *v=&g_week;WeekYear *a=&v->annual;
    RECT card=YearSummary(c);
    int pad=Wk(12),x=card.left+pad,end=WeekMetricRect(c,WEEK_METRIC_BOTH).left-pad;
    int all=a->done+a->canceled;
    wchar_t text[64],date[16];
    RECT rate=YearRateRect(c),panel=card;panel.bottom=rate.bottom;
    PlanPill(dc,panel,PanelColor(),Wk(10));
    YearPaintRate(dc,rate);
    if(!YearCanPick()){
        GetDlgItemTextW(g_week_window,YEAR_PICK,text,64);
        PlanText(dc,(RECT){x,card.top+Wk(5),end,card.top+Wk(33)},text,v->strong,TextColor(),DT_LEFT);
    }
    PlanStamp(a->until-1,date);
    swprintf(text,64,g_russian?L"На %ls":L"As of %ls",date);
    RECT stamp={x,card.top+Wk(30),end,card.bottom-Wk(9)};
    PlanText(dc,stamp,text,v->small,MutedColor(),DT_LEFT);
    int size=Wk(14),left=x+PlanTextWidth(dc,v->small,text)+Wk(6),top=(stamp.top+stamp.bottom-size)/2;
    RECT info={left,top,left+size,top+size};
    PlanPill(dc,info,ProgressBlend(PanelColor(),AccentColor(),0.12),size);
    PlanText(dc,info,L"i",v->small,AccentColor(),DT_CENTER);
    for(int i=0;i<WEEK_METRIC_ROWS;i++){
        int metric=YearMetrics[i],count=WeekMetricValue(metric,a->done,a->canceled);
        RECT r=WeekMetricRect(c,metric);
        PlanFill(dc,(RECT){r.left,r.top+pad,r.left+1,r.bottom-pad},BorderColor());
        r.left+=pad;r.right-=pad;
        const wchar_t *name=metric==WEEK_METRIC_BOTH?(g_russian?L"Готово":L"Total closed"):YearMode(metric);
        PlanText(dc,(RECT){r.left,r.top+Wk(6),r.right,r.top+Wk(25)},name,v->small,MutedColor(),DT_LEFT);
        swprintf(text,64,L"%d",count);
        RECT value={r.left,r.top+Wk(24),r.right,r.bottom-Wk(5)};
        PlanText(dc,value,text,v->number,TextColor(),DT_LEFT);
        if(all&&metric!=WEEK_METRIC_BOTH){
            value.left+=PlanTextWidth(dc,v->number,text)+Wk(7);
            WeekShare(count,all,text);
            value.top+=Wk(5);
            if(PlanTextWidth(dc,v->small,text)<=value.right-value.left)
                PlanText(dc,value,text,v->small,MutedColor(),DT_LEFT);
        }
    }
}
static void YearPaint(HDC dc,RECT c)
{
    WeekView *v=&g_week;WeekYear *a=&v->annual;
    int x=Wk(14),end=c.right-x,pad=Wk(12),now=a->full_months+1;
    wchar_t text[192];
    if(!YearAvailable()){
        PlanText(dc,(RECT){x,Wk(52),end,c.bottom-Wk(36)},g_russian?L"Нужна синхронизация с Jira":L"Sync with Jira to see statistics",
            v->font,MutedColor(),DT_CENTER);return;
    }
    YearPaintSummary(dc,c);
    int all=a->done+a->canceled;
    RECT chart=YearChart(c);
    PlanPill(dc,chart,PanelColor(),Wk(10));
    PlanText(dc,(RECT){x+pad,chart.top+Wk(5),end-Wk(240),chart.top+Wk(33)},
        g_russian?L"Готово по месяцам":L"Closed tasks by month",v->strong,TextColor(),DT_LEFT);
    if(v->month){
        int n=WeekMonthValue(v->month);
        swprintf(text,192,L"%ls · %ls %d",WeekMonthName(v->month),YearMode(v->metric),n);
        wchar_t change[96];
        if(YearMonthChange(v->month,change)){
            wcscat_s(text,192,L"    ");wcscat_s(text,192,change);
        }else if(v->month==now)wcscat_s(text,192,g_russian?L" · месяц ещё идёт":L" · month in progress");
    }else if(!all)wcscpy_s(text,192,g_russian?L"Нет закрытых задач с известной датой":L"No closed tasks with known dates");
    else if(now>12)wcscpy_s(text,192,g_russian?L"Выберите месяц для разбивки по приложениям и репо́ртерам":L"Select a month for its app and reporter breakdown");
    else swprintf(text,192,g_russian?L"%ls · текущий месяц ещё идёт":L"%ls · current month in progress",WeekMonthName(now));
    PlanText(dc,(RECT){x+pad,chart.bottom-Wk(31),end-Wk(238),chart.bottom-Wk(6)},text,v->small,MutedColor(),DT_LEFT);
    for(int p=0;p<PANEL_COUNT;p++){
        RECT card=YearPanelRect(c,p);
        PlanPill(dc,card,PanelColor(),Wk(10));
        RECT header={card.left+pad,card.top+Wk(4),card.right-pad,card.top+Wk(32)};
        const wchar_t *title=p==PANEL_APPS?(g_russian?L"Приложения":L"Applications"):
            (g_russian?L"Кто поставил задачи":L"Reported by");
        PlanText(dc,header,title,v->strong,TextColor(),DT_LEFT);
        header.left+=PlanTextWidth(dc,v->strong,title)+Wk(8);
        if(v->month)swprintf(text,192,L"%ls · %ls",YearMode(v->metric),PlanMonth(v->month));
        else swprintf(text,192,L"%ls · %d",YearMode(v->metric),a->year);
        if(header.right-header.left<PlanTextWidth(dc,v->small,text))wcscpy_s(text,192,YearMode(v->metric));
        if(header.right-header.left>=PlanTextWidth(dc,v->small,text))PlanText(dc,header,text,v->small,MutedColor(),DT_RIGHT);
        if(!v->panels[p].count){
            RECT empty={card.left+pad,header.bottom,card.right-pad,header.bottom+Wk(23)};
            PlanText(dc,empty,g_russian?L"Нет задач":L"No tasks",v->small,MutedColor(),DT_LEFT);
        }
    }
}
