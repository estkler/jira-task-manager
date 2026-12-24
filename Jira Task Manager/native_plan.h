/* A read-only view over assigned issues. Dates use whole calendar days, with
   no conversion of Jira's date-only values through the local time zone. */
enum { PLAN_BACK=7100,PLAN_TODAY,PLAN_FORWARD,PLAN_TWO,PLAN_FOUR,PLAN_ROWS,PLAN_ALL };
typedef struct PlanRow { int task,start,end; } PlanRow;
typedef struct PlanSpan { int first,last; } PlanSpan;
typedef struct PlanView {
    HWND list;
    HFONT font,small,strong;
    int dpi,density,days,first,today,count,unavailable;
    int title_width,period_width;
    BOOL overview;
    PlanSpan spans[8];
    int span_count,shown_days;
    PlanRow *rows;
    wchar_t selected[80];
} PlanView;
static PlanView g_plan;

static int PlanScale(int n){return MulDiv(n,g_plan.dpi*(g_density?100:90),9600);}
static int PlanNoticeHeight(void){return g_plan.unavailable?PlanScale(30):0;}
static BOOL PlanDatesUnavailable(const PlanRow *row)
{return !g_snapshot.periods||g_tasks[row->task].plan.unavailable;}
static int PlanDay(SYSTEMTIME dt)
{
    FILETIME ft;dt.wHour=dt.wMinute=dt.wSecond=dt.wMilliseconds=0;
    if(!SystemTimeToFileTime(&dt,&ft))return 0;
    ULARGE_INTEGER v={.LowPart=ft.dwLowDateTime,.HighPart=ft.dwHighDateTime};
    return (int)(v.QuadPart/864000000000ULL);
}
static int PlanIso(const wchar_t *date)
{
    SYSTEMTIME dt;
    return NativeDueParse(date,&dt)?PlanDay(dt):0;
}
static SYSTEMTIME PlanDate(int day)
{
    ULARGE_INTEGER v={.QuadPart=(ULONGLONG)day*864000000000ULL};
    FILETIME ft={v.LowPart,v.HighPart};SYSTEMTIME dt={0};FileTimeToSystemTime(&ft,&dt);return dt;
}
static int PlanMonday(int day){return day-day%7;} /* 1601-01-01 was a Monday. */
static void PlanStamp(int day,wchar_t out[16])
{
    if(!day){wcscpy_s(out,16,L"—");return;}
    SYSTEMTIME d=PlanDate(day);
    swprintf(out,16,L"%02u.%02u.%04u",d.wDay,d.wMonth,d.wYear);
}
static int PlanListOrder(const void *left,const void *right)
{
    const PlanRow *a=left,*b=right;
    return CompareTaskItems(a->task,b->task,g_sort_column);
}
static void SyncPlanOrder(void)
{
    /* A search or a tab change also sorts the main list. Avoid rebuilding
       the plan unless the relative order actually changed. */
    for(int i=1;i<g_plan.count;i++){
        if(PlanListOrder(&g_plan.rows[i-1],&g_plan.rows[i])>0){RefreshPlan();return;}
    }
}
static int PlanDateOrder(const void *left,const void *right)
{
    const PlanRow *a=left,*b=right;
    int x=a->start?a->start:a->end,y=b->start?b->start:b->end;
    if(x!=y)return !x?1:!y?-1:x-y;
    return _wcsicmp(g_tasks[a->task].key,g_tasks[b->task].key);
}
static void PlanFill(HDC dc,RECT r,COLORREF color)
{
    SetDCBrushColor(dc,color);FillRect(dc,&r,GetStockObject(DC_BRUSH));
}
static void PlanPill(HDC dc,RECT r,COLORREF color,int radius)
{
    HGDIOBJ pen=SelectObject(dc,GetStockObject(NULL_PEN)),brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,color);RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);
    SelectObject(dc,brush);SelectObject(dc,pen);
}
static void PlanText(HDC dc,RECT r,const wchar_t *s,HFONT font,COLORREF color,UINT align)
{
    if(!s||IsRectEmpty(&r))return;
    HGDIOBJ old=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,color);
    DrawTextW(dc,s,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|align);
    SelectObject(dc,old);
}
static PlanRow *PlanSelection(void)
{
    int i=(int)SendMessageW(g_plan.list,LB_GETCURSEL,0,0);
    return i>=0&&i<g_plan.count&&g_plan.rows[i].task<g_task_count?&g_plan.rows[i]:NULL;
}
static void OpenPlanIssue(void)
{
    PlanRow *row=PlanSelection();
    if(row&&row->task<g_task_count)OpenTaskInJiraFrom(g_plan_window,g_tasks[row->task].key);
}
static void PlanChoose(void)
{
    PlanRow *row=PlanSelection();
    if(!row)return;
    wcscpy_s(g_plan.selected,_countof(g_plan.selected),g_tasks[row->task].key);
    InvalidateRect(g_plan_window,NULL,FALSE);InvalidateRect(g_plan.list,NULL,FALSE);
}
static BOOL PlanDated(const PlanRow *row){return row->start>0&&row->end>=row->start;}
static BOOL PlanOutside(const PlanRow *row)
{
    return PlanDated(row)&&(row->end<g_plan.first||row->start>=g_plan.first+g_plan.days);
}
static void PlanFit(void)
{
    int first=0,last=0;
    g_plan.span_count=g_plan.shown_days=0;
    for(int i=0;i<g_plan.count;i++){
        PlanRow *row=&g_plan.rows[i];
        if(!PlanDated(row))continue;
        if(!first||row->start<first)first=row->start;
        last=max(last,row->end);
    }
    g_plan.first=PlanMonday(first?first:g_plan.today);
    g_plan.days=max(14,PlanMonday(last)+7-g_plan.first);
    if(g_plan.days<=28)return;
    /* Sort temporarily for the interval union. RefreshPlan restores the
       main list order before creating any UI rows. */
    qsort(g_plan.rows,g_plan.count,sizeof(PlanRow),PlanDateOrder);
    for(int i=0;i<g_plan.count;i++){
        PlanRow *row=&g_plan.rows[i];
        if(!PlanDated(row))continue;
        int k=g_plan.span_count;
        if(k&&row->start-g_plan.spans[k-1].last<=7){
            g_plan.spans[k-1].last=max(g_plan.spans[k-1].last,row->end);
        }else{
            if(k>=_countof(g_plan.spans)){g_plan.span_count=0;return;}
            g_plan.spans[g_plan.span_count++]=(PlanSpan){row->start,row->end};
        }
    }
    for(int i=0;i<g_plan.span_count;i++){
        PlanSpan *s=&g_plan.spans[i];
        if(s->first>g_plan.first)s->first--;
        if(s->last<g_plan.first+g_plan.days-1)s->last++;
        g_plan.shown_days+=s->last-s->first+1;
    }
}
static int PlanGap(void){return PlanScale(21);}
static BOOL PlanFolded(int width)
{
    if(!g_plan.overview||g_plan.span_count<2)return FALSE;
    int space=width-(g_plan.span_count-1)*PlanGap();
    return space>=g_plan.shown_days*PlanScale(9)&&
        (LONGLONG)space*g_plan.days>(LONGLONG)width*g_plan.shown_days;
}
/* Inclusive dates map to adjacent pixel boundaries. Never widen a task
   independently of the day columns or compress through a spanning task. */
static int PlanSpanX(int width,int index,int day)
{
    int offset=day-g_plan.spans[index].first;
    for(int i=0;i<index;i++)offset+=g_plan.spans[i].last-g_plan.spans[i].first+1;
    return index*PlanGap()+MulDiv(width-(g_plan.span_count-1)*PlanGap(),offset,g_plan.shown_days);
}
static const wchar_t *PlanMonth(int month)
{
    const wchar_t *ru[]={L"Янв",L"Фев",L"Мар",L"Апр",L"Май",L"Июн",L"Июл",L"Авг",L"Сен",L"Окт",L"Ноя",L"Дек"};
    const wchar_t *en[]={L"Jan",L"Feb",L"Mar",L"Apr",L"May",L"Jun",L"Jul",L"Aug",L"Sep",L"Oct",L"Nov",L"Dec"};
    return (g_russian?ru:en)[month-1];
}
static void PlanFoldedGrid(HDC dc,RECT r,BOOL header,BOOL selected,int *today_x)
{
    int width=r.right-r.left,mid=(r.top+r.bottom)/2;
    for(int i=0;i<g_plan.span_count;i++){
        PlanSpan span=g_plan.spans[i];
        int x=r.left+PlanSpanX(width,i,span.first);
        if(i){
            RECT gap={x-PlanGap(),r.top,x,r.bottom};
            PlanFill(dc,gap,g_dark?RGB(46,49,54):RGB(236,240,246));
            if(header)PlanText(dc,gap,L"//",g_plan.font,MutedColor(),DT_CENTER);
        }
        for(int day=span.first;day<=span.last;day++){
            SYSTEMTIME d=PlanDate(day);
            int end=r.left+PlanSpanX(width,i,day+1);
            BOOL today=day==g_plan.today;
            RECT cell={x,header?mid:r.top,end,r.bottom};
            if(!selected&&(d.wDayOfWeek==0||d.wDayOfWeek==6))
                PlanFill(dc,cell,g_dark?RGB(38,40,44):RGB(245,247,250));
            if(today){
                *today_x=(x+end)/2;
                PlanFill(dc,cell,g_dark?RGB(32,56,81):RGB(227,240,255));
            }
            if(day==span.first||d.wDay==1||end-x>=PlanScale(20))
                PlanFill(dc,(RECT){x,cell.top,x+1,r.bottom},BorderColor());
            if(header){
                if(day==span.first||d.wDay==1){
                    SYSTEMTIME next=d;next.wDay=1;
                    if(++next.wMonth>12){next.wMonth=1;next.wYear++;}
                    int stop=min(span.last+1,PlanDay(next));
                    int edge=r.left+PlanSpanX(width,i,stop);
                    wchar_t label[32];const wchar_t *month=PlanMonth(d.wMonth);
                    if(edge-x>=PlanScale(64))swprintf(label,32,L"%ls %u",month,d.wYear);
                    else wcscpy_s(label,32,month);
                    if(edge-x>=PlanScale(23))PlanText(dc,(RECT){x,r.top,edge,mid},label,g_plan.small,TextColor(),DT_CENTER);
                    PlanFill(dc,(RECT){x,r.top,x+1,r.bottom},BorderColor());
                }
                BOOL compact=end-x<PlanScale(16);
                if(!compact||today||((day-span.first)%2==0&&abs(day-g_plan.today)>1)){
                    wchar_t label[8];swprintf(label,8,L"%u",d.wDay);
                    if(compact){cell.left=(x+end)/2-PlanScale(9);cell.right=cell.left+PlanScale(18);}
                    PlanText(dc,cell,label,g_plan.small,today?AccentColor():MutedColor(),DT_CENTER);
                }
            }
            x=end;
        }
    }
}
/* Keep the overview readable even with years between the earliest and
   latest dates. Tick count is limited by the actual width of the window. */
static void PlanOverviewGrid(HDC dc,RECT r,BOOL header)
{
    int width=r.right-r.left,mid=(r.top+r.bottom)/2,days=g_plan.days;
    int slots=max(1,width/PlanScale(43)),step=7*((days+7*slots-1)/(7*slots));
    int month_slots=max(1,width/PlanScale(48));
    SYSTEMTIME base=PlanDate(g_plan.first);
    int stride=max(1,(days+30*month_slots-1)/(30*month_slots));
    for(int i=0;i<=month_slots+1;i++){
        int month=base.wMonth-1+i*stride;
        SYSTEMTIME a={.wYear=base.wYear+month/12,.wMonth=month%12+1,.wDay=1};
        SYSTEMTIME b={.wYear=base.wYear+(month+stride)/12,.wMonth=(month+stride)%12+1,.wDay=1};
        int offset=PlanDay(a)-g_plan.first;
        if(offset>=days)break;
        int x=r.left+MulDiv(width,max(0,offset),days);
        int end=r.left+MulDiv(width,min(days,PlanDay(b)-g_plan.first),days);
        PlanFill(dc,(RECT){x,r.top,x+1,r.bottom},BorderColor());
        if(header&&end-x>=PlanScale(26)){
            wchar_t name[32];const wchar_t *m=PlanMonth(a.wMonth);
            if(stride>=12)swprintf(name,32,L"%u",a.wYear);
            else if(end-x>=PlanScale(64))swprintf(name,32,L"%ls %u",m,a.wYear);
            else wcscpy_s(name,32,m);
            PlanText(dc,(RECT){x,r.top,end,mid},name,g_plan.small,TextColor(),DT_CENTER);
        }
    }
    if(!header)return;
    for(int i=0;i<days;i+=step){
        int x=r.left+MulDiv(width,i,days);
        SYSTEMTIME dt=PlanDate(g_plan.first+i);
        wchar_t label[24];swprintf(label,24,L"%02u.%02u",dt.wDay,dt.wMonth);
        int end=r.left+MulDiv(width,min(days,i+step),days);
        if(end-x>=PlanScale(36)){
            PlanFill(dc,(RECT){x,r.bottom-PlanScale(5),x+1,r.bottom},MutedColor());
            PlanText(dc,(RECT){x+PlanScale(3),mid,end,r.bottom},label,g_plan.small,MutedColor(),DT_LEFT);
        }
    }
}
static RECT PlanJumpRect(RECT r,const PlanRow *row)
{
    int w=min(r.right-r.left,PlanScale(168));
    if(row->end<g_plan.first)r.right=r.left+w;
    else r.left=r.right-w;
    return r;
}
static void PlanTimeline(HDC dc,RECT r,const PlanRow *row,BOOL selected)
{
    int width=r.right-r.left,n=g_plan.days,left=g_plan.first,right=left+n;
    if(width<=0||!n)return;
    int today_x=-1,mid=(r.top+r.bottom)/2;
    BOOL folded=PlanFolded(width);
    if(folded){
        PlanFoldedGrid(dc,r,!row,selected,&today_x);
        if(!row)return;
    }else if(n>28){
        PlanOverviewGrid(dc,r,!row);
        if(left<=g_plan.today&&g_plan.today<right){
            today_x=r.left+MulDiv(width,2*(g_plan.today-left)+1,2*n);
            if(!row)PlanFill(dc,(RECT){today_x,r.bottom-PlanScale(3),today_x+PlanScale(2),r.bottom},ActiveLineColor());
        }
        if(!row)return;
    }else for(int i=0;i<n;i++){
        RECT cell={r.left+MulDiv(width,i,n),r.top,r.left+MulDiv(width,i+1,n),r.bottom};
        BOOL today=left+i==g_plan.today;
        if(today)today_x=(cell.left+cell.right)/2;
        if(i%7>=5&&!selected)PlanFill(dc,cell,g_dark?RGB(38,40,44):RGB(245,247,250));
        if(today)PlanFill(dc,cell,g_dark?RGB(32,56,81):RGB(227,240,255));
        if(i%7==0)PlanFill(dc,(RECT){cell.left,r.top,cell.left+1,r.bottom},BorderColor());
        if(!row){
            SYSTEMTIME d=PlanDate(left+i);
            wchar_t label[16];swprintf(label,16,L"%u",d.wDay);
            cell.top=mid;
            BOOL compact=width<PlanScale(16)*n;
            if(!compact||today||(!(i%2)&&abs(left+i-g_plan.today)!=1)){
                if(compact){
                    int center=(cell.left+cell.right)/2;
                    cell.left=max(r.left,center-PlanScale(10));
                    cell.right=min(r.right,cell.left+PlanScale(20));
                }
                PlanText(dc,cell,label,g_plan.small,today?AccentColor():MutedColor(),DT_CENTER);
            }
        }
    }
    if(!row){
        for(int i=0;i<n;i+=7){
            SYSTEMTIME a=PlanDate(left+i),b=PlanDate(left+i+6);
            wchar_t label[32];swprintf(label,32,L"%02u.%02u – %02u.%02u",a.wDay,a.wMonth,b.wDay,b.wMonth);
            PlanText(dc,(RECT){r.left+MulDiv(width,i,n),r.top,r.left+MulDiv(width,i+7,n),mid},
                label,g_plan.small,TextColor(),DT_CENTER);
        }
        return;
    }
    int start=row->start,end=row->end;
    BOOL active=TaskHasActiveAccent(&g_tasks[row->task]);
    COLORREF ink=active?AccentColor():(g_dark?RGB(151,177,209):RGB(65,88,121));
    if(today_x>=0)PlanFill(dc,(RECT){today_x,r.top,today_x+max(1,PlanScale(1)),r.bottom},ActiveLineColor());
    if(!start||!end||end<start){
        const wchar_t *label=PlanDatesUnavailable(row)?(g_russian?L"Даты недоступны":L"Dates unavailable"):
            !start&&!end?(g_russian?L"Без дат":L"No dates"):
            !start?(g_russian?L"Нет даты начала":L"No start date"):!end?(g_russian?L"Нет даты окончания":L"No end date"):
            (g_russian?L"Проверьте даты":L"Check dates");
        PlanText(dc,r,label,g_plan.small,MutedColor(),DT_CENTER);
    }else if(end<left||start>=right){
        wchar_t label[64],a[16],b[16];PlanStamp(start,a);PlanStamp(end,b);
        if(start==end)swprintf(label,64,g_russian?L"Показать %ls":L"Show %ls",a);
        else swprintf(label,64,g_russian?L"Показать %.5ls – %.5ls":L"Show %.5ls – %.5ls",a,b);
        RECT marker=PlanJumpRect(r,row);InflateRect(&marker,-PlanScale(5),-PlanScale(6));
        PlanPill(dc,marker,g_dark?RGB(31,53,76):RGB(230,241,253),PlanScale(7));
        PlanText(dc,marker,label,g_plan.small,AccentColor(),DT_CENTER);
    }else{
        int x=r.left+MulDiv(width,max(0,start-left),n),y=r.left+MulDiv(width,min(n,end-left+1),n);
        if(folded)for(int i=0;i<g_plan.span_count;i++){
            if(start>g_plan.spans[i].last)continue;
            x=r.left+PlanSpanX(width,i,start);
            y=r.left+PlanSpanX(width,i,end+1);
            break;
        }
        int h=PlanScale(n>28?10:7);
        int minimum=min(width,PlanScale(6));
        if(y-x<minimum+2){
            x=max(r.left,min(r.right-minimum,(x+y-minimum)/2));y=x+minimum;
        }else{x++;y--;}
        PlanPill(dc,(RECT){x,mid-h,y,mid+h},ink,PlanScale(6));
        if(n>28){
            SYSTEMTIME a=PlanDate(start),b=PlanDate(end);
            wchar_t label[32];
            if(start==end)swprintf(label,32,L"%02u.%02u",a.wDay,a.wMonth);
            else if(folded&&a.wMonth==b.wMonth)swprintf(label,32,L"%u–%u",a.wDay,b.wDay);
            else swprintf(label,32,L"%02u.%02u – %02u.%02u",a.wDay,a.wMonth,b.wDay,b.wMonth);
            SIZE size={0};HGDIOBJ old=SelectObject(dc,g_plan.small);
            GetTextExtentPoint32W(dc,label,(int)wcslen(label),&size);SelectObject(dc,old);
            int pad=PlanScale(5);
            if(y-x>=size.cx+2*pad)
                PlanText(dc,(RECT){x,r.top,y,r.bottom},label,g_plan.small,g_dark?RGB(15,26,41):RGB(255,255,255),DT_CENTER);
            else if(!folded){
                RECT text=r;
                if(r.right-y>=size.cx+pad)text.left=y+pad;else text.right=x-pad;
                if(text.right-text.left>=size.cx)
                    PlanText(dc,text,label,g_plan.small,TextColor(),text.left==r.left?DT_RIGHT:DT_LEFT);
            }
        }
    }
}
static int PlanDateWidth(int w){return g_plan.days<=28&&w>=PlanScale(960)?PlanScale(79):0;}
static int PlanNameWidth(int w)
{
    int content=g_plan.title_width;
    if(!PlanDateWidth(w))content=max(content,g_plan.period_width);
    int limit=min(PlanScale(330),max(PlanScale(114),w*26/100));
    return min(limit,content+PlanScale(10));
}
static int PlanTextWidth(HDC dc,HFONT font,const wchar_t *text)
{
    if(!dc||!text)return 0;
    SIZE size={0};
    HGDIOBJ old=SelectObject(dc,font);
    GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);
    SelectObject(dc,old);
    return size.cx;
}
static const wchar_t *PlanNameLabel(void){return g_russian?L"НАЗВАНИЕ":L"NAME";}
static HFONT PlanNameFont(const TaskItem *task){return TaskHasActiveAccent(task)?g_plan.strong:g_plan.font;}
static int PlanTableWidth(int w){return PlanScale(96)+PlanNameWidth(w)+PlanScale(116)+2*PlanDateWidth(w);}
static void DrawPlanRow(HDC dc,RECT r,const PlanRow *row,BOOL selected)
{
    const TaskItem *task=row?&g_tasks[row->task]:NULL;
    int w=r.right-r.left,pad=PlanScale(8),key=PlanScale(96),status=PlanScale(116);
    int date=PlanDateWidth(w),name=PlanNameWidth(w);
    int x=r.left+key,s=x+name,d=s+status,t=d+2*date;
    COLORREF bg=selected?PopoverHeaderColor():row?PanelColor():WindowColor();
    PlanFill(dc,r,bg);
    if(selected)PlanFill(dc,(RECT){r.left,r.top,r.left+PlanScale(3),r.bottom},AccentColor());
    RECT k={r.left+pad,r.top,x,r.bottom},title={x,r.top,s-pad,r.bottom},state={s,r.top,d,r.bottom};
    if(!row){
        PlanText(dc,k,g_russian?L"ЗАДАЧА":L"TASK",g_plan.small,MutedColor(),DT_LEFT);
        PlanText(dc,title,PlanNameLabel(),g_plan.small,MutedColor(),DT_LEFT);
        PlanText(dc,state,g_russian?L"СТАТУС":L"STATUS",g_plan.small,MutedColor(),DT_CENTER);
    }else{
        PlanText(dc,k,task->key,g_plan.font,AccentColor(),DT_LEFT);
        if(!date)title.bottom-=PlanScale(15);
        PlanText(dc,title,task->summary,PlanNameFont(task),TextColor(),DT_LEFT);
        if(!date){
            wchar_t a[16],b[16],period[40];PlanStamp(row->start,a);PlanStamp(row->end,b);
            swprintf(period,40,L"%ls – %ls",a,b);
            PlanText(dc,(RECT){x,title.bottom-PlanScale(3),s-pad,r.bottom},period,g_plan.small,MutedColor(),DT_LEFT);
        }
        COLORREF fill,ink;StatusColors(task->status,&fill,&ink);
        const wchar_t *text=StatusName(task->status);
        SIZE size={0};HGDIOBJ old=SelectObject(dc,g_plan.font);
        GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);SelectObject(dc,old);
        int half=min(status/2-PlanScale(4),size.cx/2+pad),mid=(r.top+r.bottom)/2;
        RECT chip={s+status/2-half,mid-PlanScale(11),s+status/2+half,mid+PlanScale(11)};
        PlanPill(dc,chip,fill,PlanScale(22));InflateRect(&chip,-PlanScale(4),0);
        PlanText(dc,chip,text,g_plan.font,ink,DT_CENTER);
    }
    if(date){
        wchar_t a[16],b[16];
        if(row){PlanStamp(row->start,a);PlanStamp(row->end,b);}
        PlanText(dc,(RECT){d,r.top,d+date,r.bottom},row?a:(g_russian?L"НАЧАЛО":L"START"),g_plan.small,MutedColor(),DT_CENTER);
        PlanText(dc,(RECT){d+date,r.top,t,r.bottom},row?b:(g_russian?L"КОНЕЦ":L"END"),g_plan.small,MutedColor(),DT_CENTER);
    }
    PlanTimeline(dc,(RECT){t,r.top,r.right,r.bottom},row,selected);
    PlanFill(dc,(RECT){r.left,r.bottom-1,r.right,r.bottom},BorderColor());
}

/* Windows normally copies the overlapping pixels of a moved control. They
   are invalid here: every day and bar depends on the new client width. */
static void PlacePlanControl(HWND control,int x,int y,int width,int height,BOOL visible)
{
    UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW|SWP_NOCOPYBITS;
    if(!!(GetWindowLongW(control,GWL_STYLE)&WS_VISIBLE)!=visible)
        flags|=visible?SWP_SHOWWINDOW:SWP_HIDEWINDOW;
    SetWindowPos(control,NULL,x,y,width,height,flags);
}
static void LayoutPlan(void)
{
    RECT r;GetClientRect(g_plan_window,&r);
    int pad=PlanScale(12),y=PlanScale(10),h=PlanScale(28),gap=PlanScale(4),w=PlanScale(82);
    int x=pad;
    for(int id=PLAN_BACK;id<=PLAN_FORWARD;id++){
        int width=PlanScale(id==PLAN_TODAY?126:64);
        PlacePlanControl(GetDlgItem(g_plan_window,id),x,y,width,h,!g_plan.overview);
        x+=width+gap;
    }
    EnableWindow(GetDlgItem(g_plan_window,PLAN_TODAY),g_plan.first!=PlanMonday(g_plan.today));
    PlacePlanControl(GetDlgItem(g_plan_window,PLAN_ALL),r.right-pad-3*w,y,w,h,TRUE);
    PlacePlanControl(GetDlgItem(g_plan_window,PLAN_TWO),r.right-pad-2*w,y,w,h,TRUE);
    PlacePlanControl(GetDlgItem(g_plan_window,PLAN_FOUR),r.right-pad-w,y,w,h,TRUE);
    int top=PlanScale(92)+PlanNoticeHeight();
    PlacePlanControl(g_plan.list,pad,top,max(1,r.right-pad*2),max(1,r.bottom-top-PlanScale(46)),g_plan.count>0);
    int item_height=PlanScale(PlanDateWidth(r.right-pad*2-GetSystemMetricsForDpi(SM_CXVSCROLL,g_plan.dpi))?36:46);
    if(SendMessageW(g_plan.list,LB_GETITEMHEIGHT,0,0)!=item_height)
        SendMessageW(g_plan.list,LB_SETITEMHEIGHT,0,item_height);
    /* Repaint the scrollbar, the empty part of the list and every control
       together after all siblings have reached their final positions. */
    RedrawWindow(g_plan.list,NULL,NULL,RDW_INVALIDATE|RDW_FRAME|RDW_ERASE);
    RedrawWindow(g_plan_window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
static void PlanFontsFree(void)
{
    DeleteObject(g_plan.font);DeleteObject(g_plan.small);DeleteObject(g_plan.strong);
}
static HFONT PlanFont(int height,int weight)
{
    return CreateFontW(-PlanScale(height),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
}
static void ClearPlanRows(void)
{
    g_plan.count=g_plan.unavailable=0;
    free(g_plan.rows);g_plan.rows=NULL;
}
static void RefreshPlan(void)
{
    if(!g_plan_window)return;
    HWND list=g_plan.list;
    ClearPlanRows();
    UINT dpi=GetDpiForWindow(g_plan_window);
    if(!g_plan.font||dpi!=g_plan.dpi||g_density!=g_plan.density){
        PlanFontsFree();g_plan.dpi=dpi;g_plan.density=g_density;
        g_plan.font=PlanFont(13,FW_NORMAL);g_plan.small=PlanFont(11,FW_NORMAL);g_plan.strong=PlanFont(13,FW_SEMIBOLD);
        SendMessageW(list,WM_SETFONT,(WPARAM)g_plan.font,FALSE);
        for(int id=PLAN_BACK;id<=PLAN_FOUR;id++)SendDlgItemMessageW(g_plan_window,id,WM_SETFONT,(WPARAM)g_plan.font,FALSE);
        SendDlgItemMessageW(g_plan_window,PLAN_ALL,WM_SETFONT,(WPARAM)g_plan.font,FALSE);
    }
    SetWindowTextW(g_plan_window,g_russian?L"Jira Tasklet · Мой план":L"Jira Tasklet · My plan");
    const wchar_t *ru[]={L"−7 дней",L"К текущей неделе",L"+7 дней",L"2 недели",L"4 недели"};
    const wchar_t *en[]={L"−7 days",L"This week",L"+7 days",L"2 weeks",L"4 weeks"};
    SetDlgItemTextW(g_plan_window,PLAN_ALL,g_russian?L"Весь план":L"Full plan");
    for(int i=0;i<5;i++)SetDlgItemTextW(g_plan_window,PLAN_BACK+i,g_russian?ru[i]:en[i]);
    SYSTEMTIME now;GetLocalTime(&now);g_plan.today=PlanDay(now);
    int scroll=(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
    SendMessageW(list,WM_SETREDRAW,FALSE,0);SendMessageW(list,LB_RESETCONTENT,0,0);
    if(g_task_count)g_plan.rows=calloc(g_task_count,sizeof(*g_plan.rows));
    if(g_plan.rows)for(int i=0;i<g_task_count;i++){
        const TaskItem *task=&g_tasks[i];
        if(!task->assigned_to_me||IsDoneStatus(task->status))continue;
        g_plan.rows[g_plan.count++]=(PlanRow){i,PlanIso(task->plan.start),PlanIso(task->plan.end)};
        if(PlanDatesUnavailable(&g_plan.rows[g_plan.count-1]))g_plan.unavailable++;
    }
    if(g_plan.overview)PlanFit();
    if(g_plan.count>1)qsort(g_plan.rows,g_plan.count,sizeof(PlanRow),PlanListOrder);
    int selected=-1,active=-1,upcoming=-1;
    /* Measure once per data/font refresh. Resizing uses the same cached
       extents for header, rows, calendar and hit testing. */
    HDC dc=GetDC(g_plan_window);
    g_plan.title_width=PlanTextWidth(dc,g_plan.small,PlanNameLabel());
    g_plan.period_width=0;
    for(int i=0;i<g_plan.count;i++){
        PlanRow *row=&g_plan.rows[i];const TaskItem *task=&g_tasks[row->task];
        if(!wcscmp(g_plan.selected,task->key))selected=i;
        if(TaskHasActiveAccent(task))active=i;
        if(upcoming<0&&row->end>=g_plan.today)upcoming=i;
        wchar_t label[1344],start[16],end[16];PlanStamp(row->start,start);PlanStamp(row->end,end);
        wchar_t period[40];swprintf(period,40,L"%ls – %ls",start,end);
        int title_width=PlanTextWidth(dc,PlanNameFont(task),task->summary);
        int period_width=PlanTextWidth(dc,g_plan.small,period);
        g_plan.title_width=max(g_plan.title_width,title_width);
        g_plan.period_width=max(g_plan.period_width,period_width);
        swprintf(label,_countof(label),L"%ls · %ls · %ls · %ls",task->key,task->summary?task->summary:L"",StatusName(task->status),period);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)label);
    }
    ReleaseDC(g_plan_window,dc);
    if(selected<0)selected=active>=0?active:upcoming>=0?upcoming:0;
    if(g_plan.count){
        SendMessageW(list,LB_SETCURSEL,selected,0);
        if(scroll>0&&scroll<=selected)SendMessageW(list,LB_SETTOPINDEX,scroll,0);
        PlanChoose();
    }else g_plan.selected[0]=0;
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    SetWindowTheme(list,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    ApplyWindowCaptionTheme(g_plan_window);
    LayoutPlan();
}
static void PlanPaint(HDC dc,RECT r)
{
    PlanFill(dc,r,WindowColor());
    int pad=PlanScale(12);
    RECT list;GetClientRect(g_plan.list,&list);
    BOOL folded=PlanFolded(list.right-PlanTableWidth(list.right));
    wchar_t a[16],b[16],range[64];PlanStamp(g_plan.first,a);PlanStamp(g_plan.first+g_plan.days-1,b);
    if(folded){
        PlanStamp(g_plan.spans[0].first,a);
        PlanStamp(g_plan.spans[g_plan.span_count-1].last,b);
    }
    swprintf(range,64,L"%ls – %ls",a,b);
    if(g_plan.overview){
        int visible=0;
        for(int i=0;i<g_plan.count;i++)if(PlanDated(&g_plan.rows[i]))visible++;
        wchar_t count[64];swprintf(count,64,g_russian?L"На шкале  %d из %d":L"On timeline  %d of %d",visible,g_plan.count);
        if(folded)swprintf(count,64,g_russian?L"На шкале %d из %d    //  Паузы сжаты":L"On timeline %d of %d    //  Gaps folded",visible,g_plan.count);
        PlanText(dc,(RECT){pad,PlanScale(10),PlanScale(275),PlanScale(38)},count,g_plan.font,MutedColor(),DT_LEFT);
    }
    PlanText(dc,(RECT){PlanScale(278),PlanScale(10),r.right-PlanScale(262),PlanScale(38)},
        range,r.right<PlanScale(760)?g_plan.small:g_plan.strong,TextColor(),DT_CENTER);
    int notice=PlanNoticeHeight();
    if(notice){
        RECT strip={pad,PlanScale(44),r.right-pad,PlanScale(44)+notice};
        PlanFill(dc,strip,g_dark?RGB(64,49,28):RGB(255,244,214));
        strip.left+=PlanScale(10);
        const wchar_t *msg=g_plan.unavailable==g_plan.count?
            (g_russian?L"Jira не передала плановые даты. Проверьте доступ к полям Target start и Target end.":
                L"Jira did not return plan dates. Check access to Target start and Target end."):
            (g_russian?L"Jira не передала плановые даты для части задач. Проверьте доступ к полям плана.":
                L"Jira did not return plan dates for some tasks. Check access to the plan fields.");
        PlanText(dc,strip,msg,g_plan.font,TextColor(),DT_LEFT);
    }
    DrawPlanRow(dc,(RECT){pad,PlanScale(48)+notice,pad+list.right,PlanScale(92)+notice},NULL,FALSE);
    if(!g_plan.count){
        const wchar_t *empty=InitialLoading()?(g_russian?L"Загружаем задачи…":L"Loading tasks…"):
            g_initial_view==INITIAL_SIGNED_OUT?(g_russian?L"Подключите Jira в настройках":L"Connect Jira in Settings"):
            g_jira_stale?(g_russian?L"Не удалось загрузить задачи Jira":L"Could not load Jira tasks"):
            (g_russian?L"Нет текущих задач на ваше имя":L"No current tasks assigned to you");
        RECT area={pad,PlanScale(92),r.right-pad,r.bottom-pad};
        PlanFill(dc,area,PanelColor());PlanText(dc,area,empty,g_plan.font,MutedColor(),DT_CENTER);
        return;
    }
    PlanRow *row=PlanSelection();if(!row)return;
    TaskItem *task=&g_tasks[row->task];
    RECT detail={pad,r.bottom-PlanScale(46),r.right-pad,r.bottom};
    PlanStamp(row->start,a);PlanStamp(row->end,b);swprintf(range,64,L"%ls – %ls",a,b);
    const wchar_t *info=g_jira_stale?(g_russian?L"Данные устарели":L"Out of date"):
        PlanDatesUnavailable(row)?L"":range;
    PlanText(dc,detail,info,g_plan.font,g_jira_stale?ActiveLineColor():MutedColor(),DT_RIGHT);
    detail.right=detail.left+PlanScale(96);PlanText(dc,detail,task->key,g_plan.font,AccentColor(),DT_LEFT);
    detail.left=detail.right;detail.right=r.right-PlanScale(230);PlanText(dc,detail,task->summary,g_plan.font,TextColor(),DT_LEFT);
}
static void PlanDrawButton(const DRAWITEMSTRUCT *draw)
{
    int id=draw->CtlID;RECT r=draw->rcItem;HDC dc=draw->hDC;
    BOOL selected=g_plan.overview?id==PLAN_ALL:((id==PLAN_TWO&&g_plan.days==14)||(id==PLAN_FOUR&&g_plan.days==28));
    BOOL disabled=draw->itemState&ODS_DISABLED;
    BOOL hot=!disabled&&(g_hover_button==draw->hwndItem||(draw->itemState&ODS_SELECTED));
    PlanFill(dc,r,WindowColor());
    PlanPill(dc,r,hot||selected?AccentColor():BorderColor(),PlanScale(7));
    InflateRect(&r,-1,-1);PlanPill(dc,r,hot||selected?PopoverHeaderColor():PanelColor(),PlanScale(6));
    wchar_t label[32];GetWindowTextW(draw->hwndItem,label,32);
    PlanText(dc,r,label,selected?g_plan.strong:g_plan.font,disabled?MutedColor():selected||hot?AccentColor():TextColor(),DT_CENTER);
    if((draw->itemState&ODS_FOCUS)&&g_keyboard_button==draw->hwndItem)DrawFocusRect(dc,&r);
}
static BOOL PlanJumpHit(HWND list,POINT p)
{
    LRESULT hit=SendMessageW(list,LB_ITEMFROMPOINT,0,MAKELPARAM(p.x,p.y));RECT r;
    if(HIWORD(hit)||LOWORD(hit)>=g_plan.count||SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&r)==LB_ERR)return FALSE;
    PlanRow *row=&g_plan.rows[LOWORD(hit)];
    if(!PlanOutside(row))return FALSE;
    int w=r.right-r.left;
    r.left+=PlanTableWidth(w);
    r=PlanJumpRect(r,row);InflateRect(&r,-PlanScale(5),-PlanScale(6));
    return PtInRect(&r,p);
}
static LRESULT CALLBACK PlanListProc(HWND list,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(message==WM_LBUTTONDOWN){
        LRESULT hit=SendMessageW(list,LB_ITEMFROMPOINT,0,lp);RECT r;
        if(!HIWORD(hit)&&SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&r)!=LB_ERR&&
           PtInRect(&r,(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})){
            SetFocus(list);SendMessageW(list,LB_SETCURSEL,LOWORD(hit),0);
            BOOL key=GET_X_LPARAM(lp)<PlanScale(96);
            PlanChoose();
            if(key)OpenPlanIssue();
            else if(PlanJumpHit(list,(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})){
                g_plan.first=PlanMonday(g_plan.rows[LOWORD(hit)].start);
                LayoutPlan();
            }
            return 0;
        }
    }
    if(message==WM_SETCURSOR){
        POINT p;GetCursorPos(&p);ScreenToClient(list,&p);
        if(PlanJumpHit(list,p)||(p.x>=0&&p.x<PlanScale(96)&&p.y>=0&&p.y<(g_plan.count-SendMessageW(list,LB_GETTOPINDEX,0,0))*SendMessageW(list,LB_GETITEMHEIGHT,0,0))){
            SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;
        }
    }
    return DefSubclassProc(list,message,wp,lp);
}

static LRESULT CALLBACK PlanProc(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_CREATE:
        g_plan_window=window;
        g_plan=(PlanView){.overview=TRUE,.days=14,.dpi=GetDpiForWindow(window)};
        for(int id=PLAN_BACK;id<=PLAN_FOUR;id++)if(!CreateOwnerButton(window,id,L""))return -1;
        if(!CreateOwnerButton(window,PLAN_ALL,L""))return -1;
        g_plan.list=CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD|WS_TABSTOP|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|
            LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL,0,0,0,0,window,(HMENU)PLAN_ROWS,g_instance,NULL);
        if(!g_plan.list)return -1;
        SetWindowSubclass(g_plan.list,PlanListProc,1,0);
        RefreshPlan();SetTimer(window,1,60000,NULL);return 0;
    case WM_MEASUREITEM:((MEASUREITEMSTRUCT*)lp)->itemHeight=PlanScale(36);return TRUE;
    case WM_GETMINMAXINFO:{
        MINMAXINFO *info=(MINMAXINFO*)lp;int dpi=GetDpiForWindow(window);
        info->ptMinTrackSize=(POINT){MulDiv(720,dpi,96),MulDiv(290,dpi,96)};return 0;
    }
    case WM_DPICHANGED:{
        RECT *r=(RECT*)lp;SetWindowPos(window,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS);
        RefreshPlan();return 0;
    }
    case WM_SIZE:
        if(g_plan.list&&wp!=SIZE_MINIMIZED&&g_plan.dpi==GetDpiForWindow(window)){
            LayoutPlan();
            RedrawWindow(window,NULL,NULL,RDW_UPDATENOW|RDW_ALLCHILDREN);
        }
        return 0;
    case WM_TIMER:{
        SYSTEMTIME now;GetLocalTime(&now);
        if(g_plan.today!=PlanDay(now))RefreshPlan();return 0;
    }
    case WM_CTLCOLORLISTBOX:
        SetBkColor((HDC)wp,PanelColor());SetDCBrushColor((HDC)wp,PanelColor());
        return (LRESULT)GetStockObject(DC_BRUSH);
    case WM_ERASEBKGND:return TRUE;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);RECT r;GetClientRect(window,&r);
        PlanPaint(dc,r);EndPaint(window,&ps);return 0;
    }
    case WM_DRAWITEM:{
        const DRAWITEMSTRUCT *draw=(const DRAWITEMSTRUCT*)lp;
        if(draw->CtlID==PLAN_ROWS){
            if(draw->itemID<(UINT)g_plan.count&&g_plan.rows[draw->itemID].task<g_task_count)
                DrawPlanRow(draw->hDC,draw->rcItem,&g_plan.rows[draw->itemID],(draw->itemState&ODS_SELECTED)!=0);
        }else PlanDrawButton(draw);
        return TRUE;
    }
    case WM_COMMAND:{
        int id=LOWORD(wp);
        if(id==IDCANCEL){DestroyWindow(window);return 0;}
        if(id==PLAN_ROWS){if(HIWORD(wp)==LBN_SELCHANGE)PlanChoose();return 0;}
        if(HIWORD(wp)!=BN_CLICKED)return 0;
        if(id==PLAN_ALL){
            g_plan.overview=TRUE;RefreshPlan();return 0;
        }else if(id==PLAN_TWO||id==PLAN_FOUR){
            if(g_plan.overview)g_plan.first=PlanMonday(g_plan.today);
            g_plan.overview=FALSE;g_plan.days=id==PLAN_TWO?14:28;
        }else if(g_plan.overview)return 0;
        else if(id==PLAN_BACK||id==PLAN_FORWARD)g_plan.first+=id==PLAN_BACK?-7:7;
        else if(id==PLAN_TODAY)g_plan.first=PlanMonday(g_plan.today);
        else return 0;
        if(!g_plan.overview)g_plan.first=max(0,min(g_plan.first,PlanMonday(PlanIso(L"9999-12-01"))));
        LayoutPlan();
        return 0;
    }
    case WM_DESTROY:
        KillTimer(window,1);free(g_plan.rows);PlanFontsFree();g_plan=(PlanView){0};g_plan_window=NULL;
        if(g_plan_button)InvalidateRect(g_plan_button,NULL,FALSE);return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static void ShowPlan(void)
{
    if(g_update_handoff||g_allow_close)return;
    if(g_plan_window){
        if(IsIconic(g_plan_window))ShowWindow(g_plan_window,SW_RESTORE);
        SetForegroundWindow(g_plan_window);return;
    }
    WNDCLASSW wc={.hInstance=g_instance,.lpfnWndProc=PlanProc,.hCursor=LoadCursorW(NULL,IDC_ARROW),
        .hIcon=LoadAppIcon(FALSE),.lpszClassName=L"Tasklet.PersonalPlan"};
    RegisterClassW(&wc);
    MONITORINFO info={sizeof(info)};
    if(!GetMonitorInfoW(MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST),&info))return;
    RECT work=info.rcWork;
    int width=work.right-work.left,height=work.bottom-work.top;
    int w=min(width,MulDiv(1150,g_dpi,96)),h=min(height,MulDiv(520,g_dpi,96));
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        work.left+(width-w)/2,work.top+(height-h)/2,w,h,NULL,NULL,g_instance,NULL);
    if(window){
        ShowWindow(window,SW_SHOWNORMAL);
        SetFocus(g_plan.count?g_plan.list:GetDlgItem(window,PLAN_ALL));
        InvalidateRect(g_plan_button,NULL,FALSE);
    }
}
