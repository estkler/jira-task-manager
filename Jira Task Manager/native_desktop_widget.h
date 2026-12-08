/* Compact, non-activating companion to the main window. Included by native.c. */
#include "native_widget_dock.h"
static HWND g_desktop_widget,g_widget_tooltip;
static BOOL g_widget_feed_open,g_widget_dismissed;
static BOOL g_widget_countdown;
static WidgetEdge g_widget_edge;
static UINT g_desktop_widget_dpi = 96;
static HFONT g_desktop_widget_font,g_desktop_widget_task_font,g_desktop_widget_status_font;
static BOOL g_widget_position_saved,g_widget_moved;
static POINT g_widget_position,g_widget_press,g_widget_offset;
static HWND g_widget_drag_source;
static ULONGLONG g_widget_fade_started;
static struct {
    RECT raw,work,frame,target,release_from;
    SIZE size;
    HMONITOR monitor;
    WidgetEdge preview,outline;
    ULONGLONG release_started;
    BOOL animate,timer,settling,magnetic;
} g_widget_motion;

enum { WIDGET_OPEN = 1, WIDGET_HIDE, WIDGET_TIMER, WIDGET_EDIT, WIDGET_TASK,WIDGET_BELL,WIDGET_FEED,
    WIDGET_TOP_HEIGHT = 38, WIDGET_TASK_HEIGHT = 30,
    WIDGET_FEED_WIDTH = 342, WIDGET_FEED_HEADER = 35, WIDGET_FEED_ROW = 44, WIDGET_BELL_SPACE=36,
    WIDGET_CORNER_DIAMETER = 24,
    WIDGET_FADE_TIMER = 1, WIDGET_FADE_MS = 150, WIDGET_MAGNET_TIMER = 2,
    WIDGET_CLOSE_SPACE = 30, WIDGET_OPEN_SPACE = 32, WIDGET_TIMER_PADDING = 7,
    WIDGET_PROGRESS_MIN_WIDTH = 34, WIDGET_PROGRESS_GAP = 9 };
/* Value 1 was the format with words in older settings files. */
enum { WIDGET_CLOCK_DIGITAL=0,WIDGET_CLOCK_BAR=2 };
static int g_widget_clock_format=WIDGET_CLOCK_DIGITAL;
static const wchar_t widget_active_status[]=L"In Progress";
static void CompleteWidgetMotion(HWND widget);

static int WidgetScale(int value)
{
    return MulDiv(value,g_desktop_widget_dpi,96);
}

static COLORREF WidgetBackground(void)
{
    return g_dark?RGB(38,42,49):RGB(246,248,252);
}

static COLORREF WidgetBorder(void)
{
    return g_dark?RGB(70,80,97):RGB(203,212,225);
}

static const TaskItem *DesktopWidgetActiveTask(void)
{
    for(int i=0;i<g_task_count;i++){
        if(g_tasks[i].assigned_to_me&&TaskHasActiveAccent(&g_tasks[i]))return &g_tasks[i];
    }
    return NULL;
}

static const wchar_t *DesktopWidgetTaskLabel(void)
{
    static wchar_t label[_countof(((JiraItem*)0)->key)+_countof(((JiraItem*)0)->summary)+
        _countof(widget_active_status)+4];
    const TaskItem *task=DesktopWidgetActiveTask();
    if(task)swprintf(label,_countof(label),L"%ls · %ls · %ls",task->key,task->summary,widget_active_status);
    else label[0]=0;
    return label;
}

static int DesktopWidgetTimerTextWidth(HDC dc,const wchar_t *label)
{
    SIZE text={0};
    GetTextExtentPoint32W(dc,label,(int)wcslen(label),&text);
    return text.cx;
}

static int DesktopWidgetTimerWidth(HWND window)
{
    HDC dc=GetDC(window);
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_font?g_desktop_widget_font:g_font);
    int width=DesktopWidgetTimerTextWidth(dc,L"88:88:88");
    SelectObject(dc,font);ReleaseDC(window,dc);
    return width+2*WidgetScale(WIDGET_TIMER_PADDING)+WidgetScale(WIDGET_PROGRESS_MIN_WIDTH)+WidgetScale(WIDGET_PROGRESS_GAP);
}

static RECT DesktopWidgetTimerRect(HWND window)
{
    RECT bounds;
    GetClientRect(window,&bounds);
    int header=g_widget_edge==WIDGET_BOTTOM?bounds.bottom-WidgetScale(WIDGET_TOP_HEIGHT):0;
    bounds.right-=WidgetScale(WIDGET_CLOSE_SPACE+WIDGET_BELL_SPACE);
    bounds.left=WidgetScale(WIDGET_OPEN_SPACE);
    bounds.top=header+WidgetScale(3);
    bounds.bottom=header+WidgetScale(WIDGET_TOP_HEIGHT-3);
    return bounds;
}

static void LayoutDesktopWidget(HWND window)
{
    RECT client,timer=DesktopWidgetTimerRect(window);
    GetClientRect(window,&client);
    int inset=WidgetScale(3),height=timer.bottom-timer.top;
    const UINT flags=SWP_NOACTIVATE|SWP_NOZORDER;
    SetWindowPos(GetDlgItem(window,WIDGET_OPEN),NULL,inset,timer.top,max(1,timer.left-inset),height,flags);
    SetWindowPos(GetDlgItem(window,WIDGET_TIMER),NULL,timer.left,timer.top,timer.right-timer.left,height,flags);
    SetWindowPos(GetDlgItem(window,WIDGET_EDIT),NULL,timer.left+WidgetScale(3),timer.top+WidgetScale(4),
        timer.right-timer.left-WidgetScale(6),WidgetScale(24),flags);
    SetWindowPos(GetDlgItem(window,WIDGET_BELL),NULL,timer.right,timer.top,WidgetScale(WIDGET_BELL_SPACE),height,flags);
    SetWindowPos(GetDlgItem(window,WIDGET_HIDE),NULL,client.right-WidgetScale(WIDGET_CLOSE_SPACE),timer.top,WidgetScale(23),height,flags);
    int body_top=g_widget_edge==WIDGET_BOTTOM?1:WidgetScale(WIDGET_TOP_HEIGHT);
    int body_bottom=g_widget_edge==WIDGET_BOTTOM?timer.top-inset:client.bottom-1;
    HWND task=GetDlgItem(window,WIDGET_TASK);
    HWND feed=GetDlgItem(window,WIDGET_FEED);
    BOOL show_task=g_widget_feed_open&&DesktopWidgetActiveTask()!=NULL;
    if(show_task){
        SetWindowPos(task,NULL,1,body_top,client.right-2,WidgetScale(WIDGET_TASK_HEIGHT),flags|SWP_SHOWWINDOW);
        body_top+=WidgetScale(WIDGET_TASK_HEIGHT);
    }else ShowWindow(task,SW_HIDE);
    int feed_top=body_top+WidgetScale(WIDGET_FEED_HEADER);
    if(g_widget_feed_open&&g_activity_feed.count&&feed_top<body_bottom){
        int row_height=WidgetScale(WIDGET_FEED_ROW);
        if(SendMessageW(feed,LB_GETITEMHEIGHT,0,0)!=row_height)SendMessageW(feed,LB_SETITEMHEIGHT,0,row_height);
        SetWindowPos(feed,NULL,1,feed_top,client.right-2,body_bottom-feed_top,flags|SWP_SHOWWINDOW);
    }else ShowWindow(feed,SW_HIDE);
}

static void DesktopWidgetClockText(wchar_t *text,size_t capacity)
{
    if(g_widget_clock_format==WIDGET_CLOCK_BAR&&!g_widget_countdown){
        swprintf(text,capacity,L"%d%%",g_timer_bar_amount/10);
        return;
    }
    ULONGLONG seconds=g_workday_elapsed_seconds;
    if(g_widget_countdown){
        ULONGLONG limit=WorkdayDurationMinutes()*60ULL;
        seconds=limit-min(seconds,limit);
    }
    FormatWorkdayTime(text,capacity,seconds);
}

static const wchar_t *DesktopWidgetTimerTooltip(void)
{
    static wchar_t tooltip[200];
    wchar_t time[32];DesktopWidgetClockText(time,_countof(time));
    swprintf(tooltip,_countof(tooltip),
        g_russian?L"%ls · %ls\nЛКМ — цифры / проценты\nCtrl + ЛКМ — обратный отсчёт\nПКМ — меню таймера":
            L"%ls · %ls\nLeft-click — time / percent\nCtrl + left-click — countdown\nRight-click — timer menu",
        g_widget_countdown?(g_russian?L"Осталось":L"Remaining"):(g_russian?L"Рабочий день":L"Workday"),time);
    return tooltip;
}

static void UpdateDesktopWidgetTime(void)
{
    HWND widget=g_desktop_widget;
    if(!widget||!IsWindowVisible(widget))return;
    HWND clock=GetDlgItem(widget,WIDGET_TIMER);
    wchar_t time[32],previous[32];
    DesktopWidgetClockText(time,_countof(time));
    GetWindowTextW(clock,previous,_countof(previous));
    if(wcscmp(previous,time))SetWindowTextW(clock,time);
    InvalidateRect(clock,NULL,FALSE);
    if(g_widget_tooltip&&IsWindowVisible(g_widget_tooltip)){
        TOOLINFOW tool={.cbSize=sizeof(tool)-sizeof(void*)};
        if(SendMessageW(g_widget_tooltip,TTM_GETCURRENTTOOLW,0,(LPARAM)&tool)&&tool.uId==(UINT_PTR)clock)
            SendMessageW(g_widget_tooltip,TTM_UPDATE,0,0);
    }
}

static void SwitchWidgetTimer(BOOL modified)
{
    if(g_update_handoff||g_allow_close)return;
    BOOL was_countdown=g_widget_countdown;
    if(modified)g_widget_countdown=!g_widget_countdown;
    else{
        g_widget_clock_format=g_widget_countdown||g_widget_clock_format==WIDGET_CLOCK_DIGITAL?
            WIDGET_CLOCK_BAR:WIDGET_CLOCK_DIGITAL;
        g_widget_countdown=FALSE;
        WritePrivateProfileStringW(L"DesktopWidget",L"TimerFormat",g_widget_clock_format==WIDGET_CLOCK_BAR?
            L"2":L"0",g_settings_path);
    }
    if(was_countdown!=g_widget_countdown)
        WritePrivateProfileStringW(L"DesktopWidget",L"TimerCountdown",g_widget_countdown?L"1":L"0",g_settings_path);
    UpdateDesktopWidgetTime();
}

static void EndWidgetStartEdit(void)
{
    if(!g_widget_edit)return;
    g_widget_edit=WORKDAY_EDIT_NONE;
    ShowWindow(GetDlgItem(g_desktop_widget,WIDGET_EDIT),SW_HIDE);
    ShowWindow(GetDlgItem(g_desktop_widget,WIDGET_TIMER),SW_SHOWNA);
    UpdateDesktopWidgetTime();
}

static void HideDesktopWidgetSurface(void)
{
    if(!g_desktop_widget)return;
    EndWidgetStartEdit();
    KillTimer(g_desktop_widget,WIDGET_FADE_TIMER);
    g_widget_fade_started=0;
    if(g_widget_tooltip)SendMessageW(g_widget_tooltip,TTM_POP,0,0);
    if(g_widget_drag_source&&GetCapture()==g_widget_drag_source)ReleaseCapture();
    CompleteWidgetMotion(g_desktop_widget);
    ShowWindow(g_desktop_widget,SW_HIDE);
}

static void HideDesktopWidget(void)
{
    HideDesktopWidgetSurface();
}

static void OpenMainFromDesktopWidget(void)
{
    if(g_update_handoff||g_allow_close)return;
    if(IsIconic(g_window)||!IsWindowVisible(g_window))ShowWindow(g_window,SW_RESTORE);
    SetForegroundWindow(g_window);
}

static int DesktopWidgetHeight(BOOL has_task)
{
    int body=g_widget_feed_open?WIDGET_FEED_HEADER+(has_task?WIDGET_TASK_HEIGHT:0)+
        WIDGET_FEED_ROW*max(1,min(4,(int)g_activity_feed.count)):0;
    return WidgetScale(WIDGET_TOP_HEIGHT+body);
}

static int DesktopWidgetCompactWidth(HWND window)
{
    return WidgetScale(WIDGET_OPEN_SPACE+WIDGET_CLOSE_SPACE+WIDGET_BELL_SPACE)+DesktopWidgetTimerWidth(window);
}

static int DesktopWidgetWidth(HWND window,int work_width)
{
    int compact=DesktopWidgetCompactWidth(window);
    return min(work_width,g_widget_feed_open?max(compact,WidgetScale(WIDGET_FEED_WIDTH)):compact);
}

static WidgetEdge WidgetOutlineEdge(void)
{
    BOOL follows=g_widget_drag_source&&g_widget_moved;
    if(!follows&&!g_widget_motion.settling)return g_widget_edge;
    WidgetEdge edge=follows?g_widget_motion.preview:g_widget_edge;
    if(abs(WidgetEdgeGap(g_widget_motion.work,g_widget_motion.frame,edge))>1)return WIDGET_FLOATING;
    return edge;
}

static HRGN WidgetRegion(int width,int height,int corner)
{
    HRGN round=CreateRoundRectRgn(0,0,width+1,height+1,corner,corner);
    HRGN edge=NULL;
    WidgetEdge visible=WidgetOutlineEdge();
    if(visible==WIDGET_LEFT)edge=CreateRectRgn(0,0,corner,height);
    if(visible==WIDGET_RIGHT)edge=CreateRectRgn(width-corner,0,width,height);
    if(visible==WIDGET_TOP)edge=CreateRectRgn(0,0,width,corner);
    if(visible==WIDGET_BOTTOM)edge=CreateRectRgn(0,height-corner,width,height);
    if(edge){if(round)CombineRgn(round,round,edge,RGN_OR);DeleteObject(edge);}
    return round;
}

static void UpdateWidgetRegion(HWND window,int width,int height)
{
    int corner=WidgetScale(WIDGET_CORNER_DIAMETER);
    HRGN corners=WidgetRegion(width,height,corner);
    if(corners&&!SetWindowRgn(window,corners,TRUE))DeleteObject(corners);
}

static void PositionDesktopWidget(HWND window,HMONITOR monitor,UINT dpi,const POINT *origin)
{
    MONITORINFO info={sizeof(info)};
    if(!GetMonitorInfoW(monitor,&info))return;
    int work_width=info.rcWork.right-info.rcWork.left;
    /* Keep enough room for the task even on narrow, highly scaled displays. */
    dpi=min(dpi,(UINT)max(1,MulDiv(work_width,96,300)));
    BOOL dpi_changed=dpi!=g_desktop_widget_dpi;
    g_desktop_widget_dpi=dpi;
    if(dpi_changed||!g_desktop_widget_font){
        if(g_desktop_widget_font)DeleteObject(g_desktop_widget_font);
        if(g_desktop_widget_task_font)DeleteObject(g_desktop_widget_task_font);
        if(g_desktop_widget_status_font)DeleteObject(g_desktop_widget_status_font);
        g_desktop_widget_font=CreateFontW(-WidgetScale(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        g_desktop_widget_task_font=CreateFontW(-WidgetScale(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        g_desktop_widget_status_font=CreateFontW(-WidgetScale(11),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    }
    BOOL has_task=DesktopWidgetActiveTask()!=NULL;
    int inset=WidgetScale(10),height=min(info.rcWork.bottom-info.rcWork.top,DesktopWidgetHeight(has_task));
    int width=DesktopWidgetWidth(window,work_width);
    POINT anchor=origin?*origin:(POINT){info.rcWork.right-inset-DesktopWidgetCompactWidth(window),info.rcWork.top+inset};
    if(g_widget_edge==WIDGET_TOP||g_widget_edge==WIDGET_BOTTOM)
        anchor.x-=(width-DesktopWidgetCompactWidth(window))/2;
    RECT target=WidgetPlacement(info.rcWork,anchor,width,height,g_widget_edge);
    SetWindowPos(window,HWND_TOPMOST,target.left,target.top,width,height,SWP_NOACTIVATE);
    RECT client;
    GetClientRect(window,&client);
    width=client.right;height=client.bottom; /* A nested WM_DPICHANGED may have resized it again. */
    SendMessageW(GetDlgItem(window,WIDGET_EDIT),WM_SETFONT,(WPARAM)g_desktop_widget_font,TRUE);
    LayoutDesktopWidget(window);
    UpdateWidgetRegion(window,width,height);
}

static void RefreshDesktopWidgetLayout(HWND window)
{
    if(g_widget_drag_source||g_widget_motion.settling)return;
    HMONITOR monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info={sizeof(info)};
    RECT bounds;
    BOOL has_task=DesktopWidgetActiveTask()!=NULL;
    if(GetMonitorInfoW(monitor,&info)&&GetClientRect(window,&bounds)&&
       (bounds.right!=DesktopWidgetWidth(window,info.rcWork.right-info.rcWork.left)||
        bounds.bottom!=min(info.rcWork.bottom-info.rcWork.top,DesktopWidgetHeight(has_task)))){
        PositionDesktopWidget(window,monitor,GetDpiForWindow(window),g_widget_position_saved?&g_widget_position:NULL);
        InvalidateRect(window,NULL,TRUE);
    }else LayoutDesktopWidget(window);
}

static void RefreshDesktopWidgetTask(void)
{
    if(!g_desktop_widget||!IsWindowVisible(g_desktop_widget))return;
    HWND button=GetDlgItem(g_desktop_widget,WIDGET_TASK);
    SetWindowTextW(button,DesktopWidgetTaskLabel());
    SetWindowTextW(GetDlgItem(g_desktop_widget,WIDGET_OPEN),g_russian?L"Открыть Jira Tasklet":L"Open Jira Tasklet");
    RefreshDesktopWidgetLayout(g_desktop_widget);
    InvalidateRect(button,NULL,FALSE);
    InvalidateRect(GetDlgItem(g_desktop_widget,WIDGET_TIMER),NULL,FALSE);
}

static void PaintWidgetOpen(HDC dc,RECT bounds)
{
    int size=WidgetScale(18);
    int x=(bounds.left+bounds.right-size)/2,y=(bounds.top+bounds.bottom-size)/2;
    COLORREF ink=g_dark?RGB(174,185,202):RGB(82,97,116);
    HPEN pen=CreatePen(PS_SOLID,max(1,WidgetScale(1)),ink);
    HGDIOBJ old_pen=SelectObject(dc,pen),old_brush=SelectObject(dc,GetStockObject(NULL_BRUSH));
    POINT lanyard[]={
        {x+WidgetScale(6),y+WidgetScale(1)}, {x+WidgetScale(9),y+WidgetScale(5)},
        {x+WidgetScale(12),y+WidgetScale(1)}
    };
    Polyline(dc,lanyard,_countof(lanyard));
    RoundRect(dc,x+WidgetScale(4),y+WidgetScale(5),x+WidgetScale(15),y+WidgetScale(18),
        WidgetScale(3),WidgetScale(3));
    Ellipse(dc,x+WidgetScale(8),y+WidgetScale(8),x+WidgetScale(11),y+WidgetScale(11));
    POINT shoulders[]={
        {x+WidgetScale(6),y+WidgetScale(15)}, {x+WidgetScale(7),y+WidgetScale(13)},
        {x+WidgetScale(11),y+WidgetScale(13)}, {x+WidgetScale(12),y+WidgetScale(15)}
    };
    Polyline(dc,shoulders,_countof(shoulders));
    SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(pen);
}

static void PaintWidgetTask(HDC dc,RECT bounds)
{
    const TaskItem *task=DesktopWidgetActiveTask();
    if(!task)return;
    HBRUSH divider=CreateSolidBrush(WidgetBorder());
    RECT line={bounds.left,bounds.top,bounds.right,bounds.top+1};
    FillRect(dc,&line,divider);DeleteObject(divider);
    bounds.left+=WidgetScale(10);
    bounds.right-=WidgetScale(10);
    const UINT text_flags=DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX;
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_status_font?g_desktop_widget_status_font:g_small_font);
    SIZE status={0};
    GetTextExtentPoint32W(dc,widget_active_status,_countof(widget_active_status)-1,&status);
    int height=WidgetScale(17),top=(bounds.top+bounds.bottom-height)/2;
    RECT pill={max(bounds.left,bounds.right-status.cx-WidgetScale(12)),top,bounds.right,top+height};
    if(pill.left<pill.right){
        HBRUSH fill=CreateSolidBrush(g_dark?RGB(80,64,39):RGB(255,235,191));
        HGDIOBJ brush=SelectObject(dc,fill),pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,pill.left,pill.top,pill.right,pill.bottom,height,height);
        SelectObject(dc,pen);SelectObject(dc,brush);DeleteObject(fill);
        SetTextColor(dc,g_dark?RGB(243,203,129):RGB(133,91,16));
        DrawTextW(dc,widget_active_status,-1,&pill,DT_CENTER|text_flags);
    }
    SelectObject(dc,font);
    bounds.right=pill.left-WidgetScale(7);
    SetTextColor(dc,TextColor());
    if(bounds.left<bounds.right)DrawTextW(dc,task->summary,-1,&bounds,DT_END_ELLIPSIS|text_flags);
}

static COLORREF WidgetHoverColor(void)
{
    return g_dark?RGB(52,59,68):RGB(232,237,243);
}

#include "native_widget_feed_ui.h"

static void PaintWidgetTime(HDC dc,RECT bounds);

static void PaintWidgetButton(const DRAWITEMSTRUCT *draw)
{
    HDC dc=draw->hDC;
    RECT bounds=draw->rcItem;
    HDC buffer=NULL;HBITMAP bitmap=NULL;HGDIOBJ old_bitmap=NULL;
    if(draw->CtlID==WIDGET_TIMER&&bounds.right>0&&bounds.bottom>0){
        buffer=CreateCompatibleDC(dc);
        if(buffer)bitmap=CreateCompatibleBitmap(dc,bounds.right,bounds.bottom);
        if(bitmap){old_bitmap=SelectObject(buffer,bitmap);dc=buffer;}
    }
    POINT cursor;
    BOOL hover=GetCursorPos(&cursor)&&ScreenToClient(draw->hwndItem,&cursor)&&PtInRect(&bounds,cursor);
    BOOL highlighted=hover||(draw->itemState&ODS_SELECTED);
    COLORREF background=WidgetBackground();
    if(draw->CtlID==WIDGET_TASK)
        background=highlighted?WidgetHoverColor():g_dark?RGB(45,51,61):RGB(237,242,248);
    HBRUSH base=CreateSolidBrush(background);
    FillRect(dc,&bounds,base);DeleteObject(base);
    if(highlighted&&draw->CtlID!=WIDGET_TASK){
        HBRUSH fill=CreateSolidBrush(WidgetHoverColor());
        HGDIOBJ old_brush=SelectObject(dc,fill),old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,0,0,bounds.right,bounds.bottom,WidgetScale(12),WidgetScale(12));
        SelectObject(dc,old_pen);SelectObject(dc,old_brush);DeleteObject(fill);
    }
    if(draw->CtlID==WIDGET_OPEN||draw->CtlID==WIDGET_TASK){
        SetBkMode(dc,TRANSPARENT);
        if(draw->CtlID==WIDGET_OPEN)PaintWidgetOpen(dc,bounds);
        else{
            HGDIOBJ font=SelectObject(dc,g_desktop_widget_task_font?g_desktop_widget_task_font:g_font);
            PaintWidgetTask(dc,bounds);
            SelectObject(dc,font);
        }
    }else if(draw->CtlID==WIDGET_TIMER){
        PaintWidgetTime(dc,bounds);
    }else if(draw->CtlID==WIDGET_BELL){
        PaintWidgetBell(dc,bounds);
    }else{
        int cx=bounds.right/2,cy=bounds.bottom/2,arm=WidgetScale(4);
        HPEN pen=CreatePen(PS_SOLID,max(1,WidgetScale(1)),MutedColor());
        HGDIOBJ old=SelectObject(dc,pen);
        MoveToEx(dc,cx-arm,cy-arm,NULL);LineTo(dc,cx+arm+1,cy+arm+1);
        MoveToEx(dc,cx+arm,cy-arm,NULL);LineTo(dc,cx-arm-1,cy+arm+1);
        SelectObject(dc,old);DeleteObject(pen);
    }
    if(bitmap){
        BitBlt(draw->hDC,0,0,bounds.right,bounds.bottom,buffer,0,0,SRCCOPY);
        SelectObject(buffer,old_bitmap);DeleteObject(bitmap);
    }
    if(buffer)DeleteDC(buffer);
}

static void PaintWidgetTime(HDC dc,RECT bounds)
{
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_font?g_desktop_widget_font:g_font);
    wchar_t text[32];DesktopWidgetClockText(text,_countof(text));
    SetBkMode(dc,TRANSPARENT);
    BOOL overrun=g_timer_overrun&&!g_widget_countdown;
    SetTextColor(dc,overrun?(g_dark?RGB(255,111,116):RGB(190,30,40)):TextColor());
    bounds.left+=WidgetScale(WIDGET_TIMER_PADDING);
    bounds.right-=WidgetScale(WIDGET_TIMER_PADDING);
    RECT text_bounds=bounds;
    text_bounds.right=min(bounds.right,bounds.left+DesktopWidgetTimerTextWidth(dc,text));
    DrawTextW(dc,text,-1,&text_bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
    SelectObject(dc,font);

    int track_left=text_bounds.right+WidgetScale(WIDGET_PROGRESS_GAP);
    if(track_left>=bounds.right)return;
    int track_height=max(1,WidgetScale(3));
    int track_top=(bounds.top+bounds.bottom-track_height)/2;
    RECT track={track_left,track_top,bounds.right,track_top+track_height};
    HRGN shape=CreateRoundRectRgn(track.left,track.top,track.right,track.bottom,track_height,track_height);
    if(!shape)return;
    HBRUSH background=CreateSolidBrush(g_dark?RGB(65,75,88):RGB(220,228,239));
    FillRgn(dc,shape,background);DeleteObject(background);
    COLORREF fill_color=overrun?(g_dark?RGB(228,120,125):RGB(211,103,112)):
        (g_dark?RGB(112,171,223):RGB(38,128,214));
    int amount=g_widget_countdown?1000-g_timer_bar_amount:g_timer_bar_amount;
    if(amount>0){
        int saved=SaveDC(dc);
        if(saved){
            int fill_right=track.left+MulDiv(track.right-track.left,amount,1000);
            IntersectClipRect(dc,track.left,track.top,fill_right,track.bottom);
            HBRUSH fill=CreateSolidBrush(fill_color);
            FillRgn(dc,shape,fill);DeleteObject(fill);
            RestoreDC(dc,saved);
        }
    }
    DeleteObject(shape);
}

#include "native_widget_animation.h"

static void StopWidgetMotionTimer(HWND widget)
{
    if(g_widget_motion.timer)KillTimer(widget,WIDGET_MAGNET_TIMER);
    g_widget_motion.timer=FALSE;
}

static void SaveWidgetPosition(void)
{
    wchar_t position[64];
    swprintf(position,_countof(position),L"%ld,%ld,%d",g_widget_position.x,g_widget_position.y,g_widget_edge);
    WritePrivateProfileStringW(L"DesktopWidget",L"Position",position,g_settings_path);
}

static void CompleteWidgetMotion(HWND widget)
{
    StopWidgetMotionTimer(widget);
    if(!g_widget_motion.settling)return;
    g_widget_motion.settling=FALSE;
    PositionDesktopWidget(widget,g_widget_motion.monitor,GetDpiForWindow(widget),&g_widget_position);
    if(g_widget_animation.window){
        RedrawWindow(widget,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        SetLayeredWindowAttributes(widget,0,255,LWA_ALPHA);
    }
    EndWidgetAnimation();
    SaveWidgetPosition();
}

static void ApplyWidgetMotionFrame(HWND widget,RECT frame)
{
    RECT previous=g_widget_motion.frame;
    g_widget_motion.frame=frame;
    int width=frame.right-frame.left,height=frame.bottom-frame.top;
    WidgetEdge outline=WidgetOutlineEdge();
    BOOL reshaped=outline!=g_widget_motion.outline;
    g_widget_motion.outline=outline;
    if(!EqualRect(&frame,&previous))
        SetWindowPos(widget,NULL,frame.left,frame.top,0,0,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSIZE);
    if(reshaped){
        UpdateWidgetRegion(widget,width,height);
        InvalidateRect(widget,NULL,FALSE);
    }
}

static void AdvanceWidgetMotion(HWND widget,ULONGLONG now)
{
    if(!g_widget_motion.settling){StopWidgetMotionTimer(widget);return;}
    unsigned elapsed=(unsigned)min(now-g_widget_motion.release_started,(ULONGLONG)WIDGET_SETTLE_MS);
    if(elapsed>=WIDGET_SETTLE_MS){CompleteWidgetMotion(widget);return;}
    int stretch=WidgetScale(12);
    RECT frame=WidgetReleaseFrame(g_widget_motion.work,g_widget_motion.release_from,g_widget_motion.target,
        g_widget_edge,elapsed,stretch);
    if(elapsed<WIDGET_CONTACT_MS){
        /* Translation keeps the live widget at its original size. */
        frame.right=frame.left+g_widget_motion.size.cx;
        frame.bottom=frame.top+g_widget_motion.size.cy;
        ApplyWidgetMotionFrame(widget,frame);
        return;
    }
    if(g_widget_animation.window&&EqualRect(&frame,&g_widget_motion.frame))return;
    g_widget_motion.frame=frame;
    if(!PresentWidgetAnimationFrame(widget,frame,stretch))CompleteWidgetMotion(widget);
}

static void FinishWidgetDrag(HWND widget)
{
    if(!g_widget_motion.monitor){StopWidgetMotionTimer(widget);return;}
    RECT work=g_widget_motion.work,raw=g_widget_motion.raw;
    int width=min(g_widget_motion.size.cx,work.right-work.left);
    int height=min(g_widget_motion.size.cy,work.bottom-work.top);
    POINT origin={raw.left,raw.top};
    /* A wide widget can cross the edge while the pointer is still on this monitor. */
    RECT visible=WidgetPlacement(work,origin,width,height,WIDGET_FLOATING);
    g_widget_edge=WidgetMagnetEdge(work,visible,g_widget_motion.preview,WidgetScale(24),WidgetScale(24));
    int compact=min(DesktopWidgetCompactWidth(widget),work.right-work.left);
    RECT target=WidgetPlacement(work,origin,width,height,g_widget_edge);
    if(g_widget_edge==WIDGET_TOP||g_widget_edge==WIDGET_BOTTOM)
        origin.x=target.left+(width-compact)/2;
    RECT anchor=WidgetPlacement(work,origin,compact,WidgetScale(WIDGET_TOP_HEIGHT),g_widget_edge);
    g_widget_position=(POINT){anchor.left,anchor.top};g_widget_position_saved=TRUE;
    g_widget_motion.target=target;
    g_widget_motion.release_from=g_widget_motion.frame;
    g_widget_motion.release_started=GetTickCount64();
    g_widget_motion.settling=TRUE;
    if(!g_widget_motion.animate||g_widget_edge==WIDGET_FLOATING){
        CompleteWidgetMotion(widget);
        return;
    }
    if(EqualRect(&g_widget_motion.frame,&g_widget_motion.target))g_widget_motion.release_started-=WIDGET_CONTACT_MS;
    g_widget_motion.timer=SetTimer(widget,WIDGET_MAGNET_TIMER,15,NULL)!=0;
    if(!g_widget_motion.timer)CompleteWidgetMotion(widget);
}

static POINT WidgetPointer(HWND source,LPARAM lp)
{
    POINT point;
    if(GetCursorPos(&point))return point;
    point=(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    ClientToScreen(source,&point);
    return point;
}

static void MoveWidgetWithPointer(HWND source,LPARAM lp)
{
    POINT point=WidgetPointer(source,lp);
    if(!g_widget_moved&&abs(point.x-g_widget_press.x)<WidgetScale(4)&&abs(point.y-g_widget_press.y)<WidgetScale(4))return;
    if(!g_widget_moved)SetCursor(LoadCursorW(NULL,IDC_SIZEALL));
    g_widget_moved=TRUE;
    RECT raw={point.x-g_widget_offset.x,point.y-g_widget_offset.y,
        point.x-g_widget_offset.x+g_widget_motion.size.cx,point.y-g_widget_offset.y+g_widget_motion.size.cy};
    HMONITOR monitor=MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST);
    WidgetEdge previous=g_widget_motion.monitor==monitor?g_widget_motion.preview:WIDGET_FLOATING;
    if(monitor!=g_widget_motion.monitor){
        MONITORINFO info={sizeof(info)};
        if(!GetMonitorInfoW(monitor,&info))return;
        g_widget_motion.monitor=monitor;
        g_widget_motion.work=info.rcWork;
    }
    int engage=WidgetScale(24);
    WidgetEdge edge=WidgetMagnetEdge(g_widget_motion.work,raw,previous,engage,WidgetScale(36));
    g_widget_motion.preview=edge;
    g_widget_motion.raw=raw;
    RECT frame=WidgetMagnetPreview(g_widget_motion.work,raw,edge,engage,WidgetScale(10));
    BOOL magnetic=WidgetEdgeGap(g_widget_motion.work,frame,edge)<=WidgetScale(14)&&edge!=WIDGET_FLOATING;
    BOOL was_magnetic=g_widget_motion.magnetic;
    g_widget_motion.magnetic=magnetic;
    ApplyWidgetMotionFrame(g_desktop_widget,frame);
    if(was_magnetic!=magnetic)InvalidateRect(g_desktop_widget,NULL,FALSE);
}

static BOOL HandleWidgetDrag(HWND source,UINT message,WPARAM wp,LPARAM lp)
{
    HWND widget=g_desktop_widget;
    switch(message){
    case WM_LBUTTONDOWN:{
        CompleteWidgetMotion(widget);
        RECT bounds;GetWindowRect(widget,&bounds);
        POINT point=WidgetPointer(source,lp);
        g_widget_drag_source=source;g_widget_press=point;g_widget_moved=FALSE;
        g_widget_motion.frame=bounds;
        g_widget_motion.raw=bounds;
        g_widget_motion.size=(SIZE){bounds.right-bounds.left,bounds.bottom-bounds.top};
        g_widget_motion.preview=g_widget_edge;g_widget_motion.outline=g_widget_edge;
        g_widget_motion.magnetic=FALSE;
        g_widget_motion.monitor=MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST);
        MONITORINFO info={sizeof(info)};
        if(GetMonitorInfoW(g_widget_motion.monitor,&info))g_widget_motion.work=info.rcWork;
        else g_widget_motion.monitor=NULL;
        g_widget_motion.animate=CommentAnimationEnabled();
        g_widget_offset=(POINT){point.x-bounds.left,point.y-bounds.top};
        SetForegroundWindow(widget);SetCapture(source);
        return TRUE;
    }
    case WM_MOUSEMOVE:
        if(g_widget_drag_source==source&&GetCapture()==source){
            MoveWidgetWithPointer(source,lp);
            return TRUE;
        }
        break;
    case WM_LBUTTONUP:
        if(g_widget_drag_source==source){
            MoveWidgetWithPointer(source,lp);
            BOOL moved=g_widget_moved;
            g_widget_drag_source=NULL;g_widget_moved=FALSE;
            if(GetCapture()==source)ReleaseCapture();
            if(moved)FinishWidgetDrag(widget);
            else if(source!=widget){
                RECT client;GetClientRect(source,&client);
                if(PtInRect(&client,(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})){
                    int control=GetDlgCtrlID(source);
                    if(control==WIDGET_TIMER)SwitchWidgetTimer((wp&MK_CONTROL)!=0);
                    else SendMessageW(widget,WM_COMMAND,MAKEWPARAM(control,BN_CLICKED),(LPARAM)source);
                }
            }
            return TRUE;
        }
        break;
    case WM_CANCELMODE:
        if(g_widget_drag_source==source&&GetCapture()==source)ReleaseCapture();
        break;
    case WM_CAPTURECHANGED:
        if(g_widget_drag_source==source){
            BOOL moved=g_widget_moved;
            g_widget_drag_source=NULL;g_widget_moved=FALSE;
            if(moved)FinishWidgetDrag(widget);
        }
        break;
    }
    return FALSE;
}

static void ShowWidgetTimerMenu(HWND widget)
{
    if(g_update_handoff)return;
    if(g_widget_tooltip)SendMessageW(g_widget_tooltip,TTM_POP,0,0);
    RECT bounds;GetWindowRect(GetDlgItem(widget,WIDGET_TIMER),&bounds);
    MONITORINFO monitor={sizeof(monitor)};
    BOOL below=GetMonitorInfoW(MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST),&monitor)&&
        monitor.rcWork.bottom-bounds.bottom>=WidgetScale(90);
    SetForegroundWindow(widget);
    int command=TrackWorkdayMenu(widget,(POINT){bounds.left,below?bounds.bottom:bounds.top},below?TPM_TOPALIGN:TPM_BOTTOMALIGN);
    PostMessageW(widget,WM_NULL,0,0);
    if((command==IDM_TIMER_RESET||command==IDM_TIMER_DURATION)&&IsWindowVisible(widget)){
        HWND edit=GetDlgItem(widget,WIDGET_EDIT);
        g_widget_edit=command==IDM_TIMER_RESET?WORKDAY_EDIT_START:WORKDAY_EDIT_DURATION;
        PrefillWorkdayEdit(edit,g_widget_edit);
        ShowWindow(GetDlgItem(widget,WIDGET_TIMER),SW_HIDE);
        ShowWindow(edit,SW_SHOWNA);
        SetFocus(edit);
        if(GetFocus()==edit)SendMessageW(edit,EM_SETSEL,0,-1);
        else EndWidgetStartEdit();
    }else if(command==IDM_TIMER_PORTAL)OpenPortal();
}

static LRESULT CALLBACK WidgetStartEditProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    if(message==WM_GETDLGCODE)return DLGC_WANTALLKEYS;
    if(message==WM_KILLFOCUS)EndWidgetStartEdit();
    if(message==WM_KEYDOWN&&wp==VK_ESCAPE){EndWidgetStartEdit();return 0;}
    if(message==WM_KEYDOWN&&wp==VK_RETURN){
        if(SaveWorkdayEdit(window,g_widget_edit))EndWidgetStartEdit();
        return 0;
    }
    if(message==WM_CHAR&&(wp==VK_RETURN||wp==VK_ESCAPE))return 0;
    return DefSubclassProc(window,message,wp,lp);
}

static LRESULT CALLBACK DesktopWidgetButtonProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    int control=GetDlgCtrlID(window);
    BOOL draggable=control==WIDGET_OPEN||control==WIDGET_TIMER||control==WIDGET_TASK||control==WIDGET_BELL;
    if(draggable&&HandleWidgetDrag(window,message,wp,lp))return 0;
    if(draggable&&message==BM_CLICK){
        SendMessageW(GetParent(window),WM_COMMAND,MAKEWPARAM(control,BN_CLICKED),(LPARAM)window);
        return 0;
    }
    if(draggable&&control!=WIDGET_BELL&&(message==WM_RBUTTONUP||message==WM_CONTEXTMENU)){
        if(message==WM_RBUTTONUP||((DWORD)lp==MAXDWORD))ShowWidgetTimerMenu(GetParent(window));
        return 0;
    }
    switch(message){
    case WM_SETCURSOR:SetCursor(LoadCursorW(NULL,g_widget_moved?IDC_SIZEALL:IDC_HAND));return TRUE;
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT tracking={sizeof(tracking),TME_QUERY,window,0};
        if(!TrackMouseEvent(&tracking)||!(tracking.dwFlags&TME_LEAVE)){
            tracking.dwFlags=TME_LEAVE;tracking.hwndTrack=window;
            TrackMouseEvent(&tracking);InvalidateRect(window,NULL,FALSE);
        }
        break;
    }
    case WM_MOUSELEAVE:InvalidateRect(window,NULL,FALSE);break;
    }
    return DefSubclassProc(window,message,wp,lp);
}

static LRESULT CALLBACK DesktopWidgetProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    if(HandleWidgetDrag(window,message,wp,lp))return 0;
    switch(message){
    case WM_CREATE:{
        HWND open=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_OPEN,g_instance,NULL);
        HWND hide=CreateWindowW(L"BUTTON",g_russian?L"Скрыть виджет":L"Hide widget",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_HIDE,g_instance,NULL);
        HWND clock=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_TIMER,g_instance,NULL);
        HWND task=CreateWindowW(L"BUTTON",L"",WS_CHILD|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_TASK,g_instance,NULL);
        HWND bell=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_BELL,g_instance,NULL);
        HWND feed=CreateWindowW(L"LISTBOX",L"",WS_CHILD|WS_VSCROLL|WS_TABSTOP|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,
            0,0,0,0,window,(HMENU)WIDGET_FEED,g_instance,NULL);
        HWND edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_BORDER|ES_CENTER|ES_AUTOHSCROLL,
            0,0,0,0,window,(HMENU)WIDGET_EDIT,g_instance,NULL);
        if(!open||!hide||!clock||!task||!bell||!feed||!edit)return -1;
        SetWindowSubclass(open,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(hide,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(clock,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(task,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(bell,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(feed,WidgetFeedProcedure,1,0);
        SetWindowSubclass(edit,WidgetStartEditProcedure,1,0);
        SendMessageW(edit,EM_SETLIMITTEXT,8,0);
        HWND tip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,NULL,WS_POPUP|TTS_NOPREFIX,
            0,0,0,0,window,NULL,g_instance,NULL);
        if(tip){
            g_widget_tooltip=tip;
            TOOLINFOW tool={.cbSize=sizeof(tool)-sizeof(void*),.uFlags=TTF_IDISHWND|TTF_SUBCLASS,
                .hwnd=window,.uId=(UINT_PTR)clock,.lpszText=LPSTR_TEXTCALLBACKW};
            SendMessageW(tip,TTM_SETMAXTIPWIDTH,0,WidgetScale(320));
            SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            tool.uId=(UINT_PTR)task;SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            tool.uId=(UINT_PTR)open;SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            tool.uId=(UINT_PTR)bell;SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
        }
        return 0;
    }
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_ERASEBKGND:return 1;
    case WM_PRINTCLIENT:
    case WM_PAINT:{
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(window,&paint):(HDC)wp;
        RECT bounds;
        GetClientRect(window,&bounds);
        HRGN region=WidgetRegion(bounds.right,bounds.bottom,WidgetScale(WIDGET_CORNER_DIAMETER));
        if(region){
            BOOL near_edge=g_widget_drag_source&&g_widget_moved&&g_widget_motion.magnetic;
            HBRUSH fill=CreateSolidBrush(WidgetBackground()),outline=CreateSolidBrush(near_edge?
                ProgressBlend(WidgetBorder(),AccentColor(),0.55):WidgetBorder());
            FillRgn(dc,region,fill);FrameRgn(dc,region,outline,1,1);
            DeleteObject(fill);DeleteObject(outline);DeleteObject(region);
        }
        PaintWidgetFeedHeader(dc,bounds);
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 0;
    }
    case WM_TIMER:
        if(wp==WIDGET_MAGNET_TIMER){AdvanceWidgetMotion(window,GetTickCount64());return 0;}
        if(wp==WIDGET_FADE_TIMER&&g_widget_fade_started){
            ULONGLONG elapsed=min(GetTickCount64()-g_widget_fade_started,(ULONGLONG)WIDGET_FADE_MS);
            SetLayeredWindowAttributes(window,0,(BYTE)(35+220*elapsed/WIDGET_FADE_MS),LWA_ALPHA);
            if(elapsed==WIDGET_FADE_MS){KillTimer(window,WIDGET_FADE_TIMER);g_widget_fade_started=0;}
        }
        return 0;
    case WM_DRAWITEM:{
        const DRAWITEMSTRUCT *draw=(const DRAWITEMSTRUCT*)lp;
        if(draw->CtlType==ODT_MENU)DrawNativeMenuItem(draw);
        else if(draw->CtlID==WIDGET_FEED)PaintWidgetFeedRow(draw);
        else PaintWidgetButton(draw);
        return TRUE;
    }
    case WM_MEASUREITEM:
        if(MeasureNativeMenuItem(window,(MEASUREITEMSTRUCT*)lp))return TRUE;
        break;
    case WM_NOTIFY:{
        NMTTDISPINFOW *tip=(NMTTDISPINFOW*)lp;
        if(tip->hdr.hwndFrom==g_widget_tooltip&&tip->hdr.code==TTN_GETDISPINFOW){
            int control=GetDlgCtrlID((HWND)tip->hdr.idFrom);
            const wchar_t *text=control==WIDGET_BELL?(g_russian?L"Лента уведомлений":L"Notification feed"):
                control==WIDGET_TASK?DesktopWidgetTaskLabel():control==WIDGET_OPEN?
                (g_russian?L"Открыть Jira Tasklet":L"Open Jira Tasklet"):DesktopWidgetTimerTooltip();
            tip->lpszText=(wchar_t*)text;
            return 0;
        }
        break;
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp,TextColor());SetBkColor((HDC)wp,PanelColor());
        return (LRESULT)g_panel_brush;
    case WM_COMMAND:
        if(HIWORD(wp)==BN_CLICKED){
            if(LOWORD(wp)==WIDGET_HIDE){g_widget_dismissed=TRUE;HideDesktopWidget();}
            if(LOWORD(wp)==WIDGET_BELL&&!g_update_handoff){
                CompleteWidgetMotion(window);
                g_widget_feed_open=!g_widget_feed_open;
                RefreshDesktopWidgetFeed();
                if(!g_widget_feed_open)RefreshDesktopWidgetLayout(window);
                InvalidateRect(window,NULL,FALSE);
            }
            if(LOWORD(wp)==WIDGET_TIMER)SwitchWidgetTimer(FALSE);
            if(LOWORD(wp)==WIDGET_OPEN||LOWORD(wp)==WIDGET_TASK)OpenMainFromDesktopWidget();
        }
        return 0;
    case WM_CLOSE:g_widget_dismissed=TRUE;HideDesktopWidget();return 0;
    case WM_DPICHANGED:{
        if((g_widget_drag_source&&g_widget_moved)||g_widget_motion.settling)return 0;
        RECT *suggested=(RECT*)lp;
        POINT origin={suggested->left,suggested->top};
        PositionDesktopWidget(window,MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST),HIWORD(wp),
            g_widget_position_saved?&g_widget_position:&origin);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        CompleteWidgetMotion(window);
        if(IsWindowVisible(window)&&!g_widget_drag_source)
            PositionDesktopWidget(window,MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),GetDpiForWindow(window),
                g_widget_position_saved?&g_widget_position:NULL);
        return 0;
    case WM_DESTROY:
        if(g_widget_motion.settling)SaveWidgetPosition();
        StopWidgetMotionTimer(window);g_widget_motion.settling=FALSE;
        EndWidgetAnimation();
        if(g_desktop_widget_font)DeleteObject(g_desktop_widget_font);
        if(g_desktop_widget_task_font)DeleteObject(g_desktop_widget_task_font);
        if(g_desktop_widget_status_font)DeleteObject(g_desktop_widget_status_font);
        g_desktop_widget_font=NULL;
        g_desktop_widget_task_font=NULL;
        g_desktop_widget_status_font=NULL;
        g_widget_tooltip=NULL;
        g_desktop_widget=NULL;
        return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static void ShowDesktopWidget(void)
{
    if(!g_desktop_widget_enabled||g_widget_dismissed||g_update_handoff||g_allow_close||
        (g_desktop_widget&&IsWindowVisible(g_desktop_widget)))return;
    if(!g_desktop_widget){
        WNDCLASSW cls={.style=CS_DROPSHADOW,.lpfnWndProc=DesktopWidgetProcedure,.hInstance=g_instance,
            .hCursor=LoadCursorW(NULL,IDC_ARROW),.lpszClassName=L"Tasklet.DesktopWidget"};
        RegisterClassW(&cls);
        g_desktop_widget=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_LAYERED,
            cls.lpszClassName,APP_TITLE L" · Widget",WS_POPUP|WS_CLIPCHILDREN,
            0,0,0,0,NULL,NULL,g_instance,NULL);
        if(!g_desktop_widget)return;
        UINT format=GetPrivateProfileIntW(L"DesktopWidget",L"TimerFormat",WIDGET_CLOCK_DIGITAL,g_settings_path);
        g_widget_clock_format=format==WIDGET_CLOCK_BAR?WIDGET_CLOCK_BAR:WIDGET_CLOCK_DIGITAL;
        g_widget_countdown=GetPrivateProfileIntW(L"DesktopWidget",L"TimerCountdown",0,g_settings_path)!=0;
        wchar_t position[64],extra;int edge;
        GetPrivateProfileStringW(L"DesktopWidget",L"Position",L"",position,_countof(position),g_settings_path);
        g_widget_position_saved=swscanf(position,L"%ld,%ld,%d%lc",&g_widget_position.x,&g_widget_position.y,&edge,&extra)==3;
        g_widget_edge=g_widget_position_saved&&edge>=WIDGET_LEFT&&edge<=WIDGET_BOTTOM?(WidgetEdge)edge:WIDGET_FLOATING;
        if(!g_widget_position_saved){
            g_widget_position_saved=swscanf(position,L"%ld,%ld%lc",&g_widget_position.x,&g_widget_position.y,&extra)==2;
            if(!g_widget_position_saved)g_widget_edge=WIDGET_TOP;
        }
    }
    HMONITOR monitor=g_widget_position_saved?MonitorFromPoint(g_widget_position,MONITOR_DEFAULTTONEAREST):
        MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST);
    UINT dpi=MonitorFromWindow(g_desktop_widget,MONITOR_DEFAULTTONEAREST)==monitor?
        GetDpiForWindow(g_desktop_widget):g_dpi;
    PositionDesktopWidget(g_desktop_widget,monitor,dpi,g_widget_position_saved?&g_widget_position:NULL);
    SetWindowTextW(GetDlgItem(g_desktop_widget,WIDGET_HIDE),g_russian?L"Скрыть виджет":L"Hide widget");
    KillTimer(g_desktop_widget,WIDGET_FADE_TIMER);
    g_widget_fade_started=0;
    BOOL animate=CommentAnimationEnabled();
    SetLayeredWindowAttributes(g_desktop_widget,0,animate?35:255,LWA_ALPHA);
    ShowWindow(g_desktop_widget,SW_SHOWNOACTIVATE);
    RefreshDesktopWidgetTask();
    RefreshDesktopWidgetFeed();
    UpdateTimer();
    InvalidateRect(g_desktop_widget,NULL,FALSE);
    BOOL fade=animate&&SetTimer(g_desktop_widget,WIDGET_FADE_TIMER,15,NULL);
    g_widget_fade_started=fade?GetTickCount64():0;
    SetLayeredWindowAttributes(g_desktop_widget,0,fade?35:255,LWA_ALPHA);
}

static BOOL DesktopWidgetVisible(void)
{
    return g_desktop_widget&&IsWindowVisible(g_desktop_widget);
}

static void ToggleDesktopWidgetVisibility(void)
{
    g_widget_dismissed=DesktopWidgetVisible();
    if(g_widget_dismissed)HideDesktopWidget();
    else ShowDesktopWidget();
}
