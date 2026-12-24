/* Yearly overview. The owner-drawn columns are real buttons for keyboard users. */
static RECT WeekMetricRect(RECT c,int row)
{
    int col=(row+1)%3,span=c.right-2*Wk(14);
    return (RECT){Wk(14)+col*span/4,Wk(68),Wk(14)+(col+1)*span/4,Wk(115)};
}
static RECT YearChart(RECT c)
{
    int bottom=c.bottom-Wk(WeekFooter()+128);
    return (RECT){Wk(14),Wk(121),c.right-Wk(14),max(Wk(256),bottom)};
}
static BOOL YearAvailable(void){return g_clock.header.scope&&g_week.unknown>=0;}
static BOOL YearHasMonth(int m){return m>=g_week.annual.start_month&&m<=PlanDate(g_week.today).wMonth;}
static const wchar_t *YearMode(int i)
{
    return i==WEEK_METRIC_BOTH?(g_russian?L"Всего":L"Total"):WeekMetricNames[i];
}
static void YearLayout(HWND w,RECT c)
{
    RECT r=YearChart(c);
    BOOL show=g_week.overview&&YearAvailable();
    int edge=r.right-Wk(10),x=r.left+Wk(10),width=edge-x;
    for(int i=0;i<3;i++)
        PlacePlanControl(GetDlgItem(w,YEAR_DONE+i),edge-Wk(222-74*i),r.top+Wk(7),Wk(72),Wk(25),show);
    PlacePlanControl(GetDlgItem(w,YEAR_RESET),edge-Wk(224),r.bottom-Wk(31),Wk(84),Wk(25),show&&g_week.month!=0);
    PlacePlanControl(GetDlgItem(w,YEAR_SHOW),edge-Wk(138),r.bottom-Wk(31),Wk(138),Wk(25),show);
    for(int i=0;i<12;i++){
        HWND b=GetDlgItem(w,YEAR_JAN+i);
        int start=x+i*width/12;
        PlacePlanControl(b,start,r.top+Wk(37),x+(i+1)*width/12-start,r.bottom-r.top-Wk(72),show);
        EnableWindow(b,show&&YearHasMonth(i+1));
    }
}
static const wchar_t *YearMonthTip(int m)
{
    WeekView *v=&g_week;
    if(!YearHasMonth(m))return WeekMonthName(m);
    swprintf(v->metrics_text,_countof(v->metrics_text),L"%ls · Done %d · Canceled %d%ls",
        WeekMonthName(m),v->annual.months[m-1][0],v->annual.months[m-1][1],
        m==PlanDate(v->today).wMonth?(g_russian?L" · месяц ещё идёт":L" · month in progress"):L"");
    return v->metrics_text;
}
static void YearLabels(HWND w)
{
    for(int i=0;i<3;i++)SetDlgItemTextW(w,YEAR_DONE+i,YearMode(i));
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
    if(id<YEAR_JAN){
        BOOL on=id==YEAR_DONE+v->metric;
        if(on||hot)PlanPill(dc,r,ProgressBlend(PanelColor(),AccentColor(),on?0.14:0.07),Wk(8));
        wchar_t label[64];GetWindowTextW(d->hwndItem,label,64);
        PlanText(dc,r,label,on?v->strong:v->font,on||hot||id>=YEAR_RESET?AccentColor():TextColor(),DT_CENTER);
    }else{
        int m=id-YEAR_JAN+1,mid=r.right/2,y=r.bottom-Wk(23);
        BOOL valid=YearHasMonth(m),selected=m==v->month,partial=m==PlanDate(v->today).wMonth;
        int n=WeekMonthValue(m);
        BOOL peak=valid&&!partial&&n&&v->peak&&n==WeekMonthValue(v->peak);
        BOOL low=valid&&!partial&&!peak&&v->low&&n==WeekMonthValue(v->low);
        if(hot||selected)PlanPill(dc,(RECT){1,0,r.right-1,r.bottom},ProgressBlend(PanelColor(),AccentColor(),selected?0.13:0.06),Wk(8));
        int height=valid&&n?max(2,MulDiv(n,max(2,y-Wk(20)),max(v->ceiling,1))):0;
        int half=max(2,min(Wk(20),r.right/4));
        COLORREF bar=selected||peak?AccentColor():low?MutedColor():ProgressBlend(PanelColor(),AccentColor(),g_dark?0.58:0.39);
        if(height){
            RECT column={mid-half,y-height,mid+half,y};
            PlanFill(dc,column,bar);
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
    if((d->itemState&ODS_FOCUS)&&g_keyboard_button==d->hwndItem){InflateRect(&r,-2,-2);DrawFocusRect(dc,&r);}
}
static void YearExtremeText(int which,wchar_t out[128])
{
    if(!which){wcscpy_s(out,128,L"—");return;}
    int n=WeekMonthValue(which),ties=0,second=0;
    for(int m=g_week.annual.start_month;m<PlanDate(g_week.today).wMonth;m++)
        if(WeekMonthValue(m)==n){ties++;second=m;}
    if(ties>2)swprintf(out,128,L"%d %ls · %d",ties,g_russian?WeekNumberForm(ties,L"месяц",L"месяца",L"месяцев"):L"months",n);
    else if(ties==2)swprintf(out,128,L"%ls, %ls · %d",PlanMonth(which),PlanMonth(second),n);
    else swprintf(out,128,L"%ls · %d",WeekMonthName(which),n);
}
static void YearPaint(HDC dc,RECT c)
{
    WeekView *v=&g_week;WeekYear *a=&v->annual;
    int x=Wk(14),end=c.right-x,pad=Wk(12),now=PlanDate(v->today).wMonth;
    wchar_t text[192],date[16];
    if(!YearAvailable()){
        PlanText(dc,(RECT){x,Wk(52),end,c.bottom-Wk(36)},g_russian?L"Нужна синхронизация с Jira":L"Sync with Jira to see statistics",
            v->font,MutedColor(),DT_CENTER);return;
    }
    swprintf(text,192,g_russian?L"Итоги за %d год":L"%d year summary",a->year);
    PlanText(dc,(RECT){x,Wk(45),end,Wk(66)},text,v->strong,TextColor(),DT_LEFT);
    PlanStamp(v->today,date);
    swprintf(text,192,g_russian?L"На %ls":L"As of %ls",date);
    PlanText(dc,(RECT){x,Wk(45),end,Wk(66)},text,v->small,MutedColor(),DT_RIGHT);
    const wchar_t *names[]={g_russian?L"Закрыто":L"Closed",L"Done",L"Canceled",g_russian?L"Доля отмен":L"Canceled share"};
    int all=a->done+a->canceled;
    for(int i=0;i<4;i++){
        int left=x+i*(end-x)/4,right=x+(i+1)*(end-x)/4;
        if(i){PlanFill(dc,(RECT){left,Wk(73),left+1,Wk(110)},BorderColor());left+=pad;}
        PlanText(dc,(RECT){left,Wk(67),right,Wk(86)},names[i],v->small,MutedColor(),DT_LEFT);
        if(i<3)swprintf(text,192,L"%d",i==0?all:i==1?a->done:a->canceled);
        else if(all)WeekShare(a->canceled,all,text);
        else wcscpy_s(text,192,L"—");
        PlanText(dc,(RECT){left,Wk(85),right,Wk(114)},text,v->number,TextColor(),DT_LEFT);
    }
    RECT chart=YearChart(c);
    PlanPill(dc,chart,PanelColor(),Wk(10));
    swprintf(text,192,g_russian?L"Закрытые задачи · %d":L"Closed tasks · %d",a->year);
    PlanText(dc,(RECT){x+pad,chart.top+Wk(5),end-Wk(240),chart.top+Wk(33)},text,v->strong,TextColor(),DT_LEFT);
    if(v->month){
        int n=WeekMonthValue(v->month);
        swprintf(text,192,L"%ls · %ls %d",WeekMonthName(v->month),YearMode(v->metric),n);
        if(v->month>a->start_month&&v->month<now){
            int diff=n-WeekMonthValue(v->month-1);
            size_t len=wcslen(text);
            swprintf(text+len,192-len,g_russian?L"    %+d к прошлому месяцу":L"    %+d vs. prior month",diff);
        }else if(v->month==now)wcscat_s(text,192,g_russian?L" · месяц ещё идёт":L" · month in progress");
    }else if(!all)wcscpy_s(text,192,g_russian?L"Нет закрытых задач с известной датой":L"No closed tasks with known dates");
    else swprintf(text,192,g_russian?L"%ls · текущий месяц ещё идёт":L"%ls · current month in progress",WeekMonthName(now));
    PlanText(dc,(RECT){x+pad,chart.bottom-Wk(31),end-Wk(238),chart.bottom-Wk(6)},text,v->small,MutedColor(),DT_LEFT);
    int top=chart.bottom+Wk(10),bottom=c.bottom-Wk(WeekFooter()),split=x+(end-x)*46/100;
    RECT left={x,top,split-Wk(5),bottom},right={split+Wk(5),top,end,bottom};
    PlanPill(dc,left,PanelColor(),Wk(10));PlanPill(dc,right,PanelColor(),Wk(10));
    int lh=(bottom-top-Wk(12))/4;
    for(int i=0;i<4;i++){
        int y=top+Wk(6)+i*lh;
        RECT l={left.left+pad,y,left.right-pad,y+lh},r={right.left+pad,y,right.right-pad,y+lh};
        if(!i){
            PlanText(dc,l,g_russian?L"По месяцам":L"By month",v->strong,TextColor(),DT_LEFT);
            PlanText(dc,l,YearMode(v->metric),v->small,MutedColor(),DT_RIGHT);
            PlanText(dc,r,g_russian?L"Топ репортёров":L"Top reporters",v->strong,TextColor(),DT_LEFT);
            if(v->month)swprintf(text,192,L"%ls · %ls",YearMode(v->metric),PlanMonth(v->month));
            else swprintf(text,192,L"%ls · %d",YearMode(v->metric),a->year);
            PlanText(dc,r,text,v->small,MutedColor(),DT_RIGHT);
            continue;
        }
        if(i<=2){
            PlanFill(dc,(RECT){l.left,y,l.right,y+1},BorderColor());
            PlanText(dc,l,i==1?(g_russian?L"Больше всего":L"Most"):(g_russian?L"Меньше всего":L"Fewest"),v->font,TextColor(),DT_LEFT);
            YearExtremeText(i==1?v->peak:v->low,text);
            l.left+=Wk(100);PlanText(dc,l,text,v->strong,TextColor(),DT_RIGHT);
        }else{
            if(!v->peak)wcscpy_s(text,192,g_russian?L"Пока нет полных месяцев":L"No complete months yet");
            else if(now==a->start_month+1)swprintf(text,192,g_russian?L"Полный месяц · %ls":L"Full month · %ls",WeekMonthName(a->start_month));
            else swprintf(text,192,g_russian?L"Полные месяцы · %ls — %ls":L"Full months · %ls — %ls",PlanMonth(a->start_month),PlanMonth(now-1));
            PlanText(dc,l,text,v->small,MutedColor(),DT_LEFT);
        }
        WeekLeader *leader=v->leaders+i-1;
        if(!leader->count){
            if(i==1)PlanText(dc,r,g_russian?L"Нет задач с репортёром":L"No tasks with a reporter",v->small,MutedColor(),DT_LEFT);
            continue;
        }
        int start=r.left+(r.right-r.left)*54/100,stop=r.right-Wk(41),mid=y+lh/2;
        PlanText(dc,(RECT){r.left,y,start-Wk(8),y+lh},leader->person.display,v->font,TextColor(),DT_LEFT);
        RECT bar={start,mid-Wk(2),stop,mid+Wk(2)};
        PlanPill(dc,bar,ProgressBlend(PanelColor(),MutedColor(),0.13),Wk(4));
        bar.right=start+max(2,MulDiv(stop-start,leader->count,v->leaders[0].count));
        PlanPill(dc,bar,v->metric==WEEK_METRIC_CANCELED?WeekCanceledBar():WeekDoneBar(),Wk(4));
        swprintf(text,192,L"%d",leader->count);PlanText(dc,r,text,v->strong,TextColor(),DT_RIGHT);
    }
}
