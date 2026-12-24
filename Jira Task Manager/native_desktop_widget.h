/* Compact, non-activating companion to the main window. Included by native.c. */
#include "native_widget_dock.h"
static HWND g_desktop_widget,g_widget_tooltip;
static wchar_t g_widget_folder_warning[128];
static HWINEVENTHOOK g_widget_desktop_hook;
static BOOL g_widget_feed_open,g_widget_dismissed;
static BOOL g_widget_system_corners;
static COLORREF g_widget_frame_color=CLR_INVALID;
static WidgetEdge g_widget_edge;
static UINT g_desktop_widget_dpi = 96;
static HFONT g_desktop_widget_font,g_desktop_widget_task_font,g_desktop_widget_status_font;
static BOOL g_widget_position_saved,g_widget_moved;
static POINT g_widget_position,g_widget_press,g_widget_offset;
static HWND g_widget_drag_source;
static ULONGLONG g_widget_fade_started,g_widget_layer_retry,g_widget_winter_started;
static struct {
    RECT raw,work,frame,target,release_from;
    SIZE size;
    HMONITOR monitor;
    WidgetEdge preview,outline;
    ULONGLONG release_started;
    BOOL animate,timer,settling,magnetic;
} g_widget_motion;
static struct {
    RECT from;
    ULONGLONG started;
    BYTE winter_from,winter_opacity;
    BOOL active,open;
} g_widget_feed_motion;
static int g_widget_feed_height; /* Height of the notification list in DIPs, or zero for automatic sizing. */
static struct {
    RECT from,work;
    int pointer_y;
    WidgetEdge edge;
} g_widget_resize;

enum { WIDGET_MENU = 2, WIDGET_TIMER, WIDGET_EDIT, WIDGET_BELL=6,WIDGET_FEED,WIDGET_FOLDER_WARNING=9,WIDGET_READ_ALL,
    WIDGET_TASK=30,WIDGET_TASK_SLOTS=5,WIDGET_TASK_SCROLL=WIDGET_TASK+WIDGET_TASK_SLOTS,
    WIDGET_TOP_HEIGHT = 42, WIDGET_TASK_HEIGHT = 30,
    WIDGET_FEED_WIDTH = 342, WIDGET_FEED_HEADER = 35, WIDGET_FEED_ROW = 44, WIDGET_BELL_SPACE=36,
    WIDGET_FOLDER_WARNING_HEIGHT = WIDGET_FEED_ROW,
    WIDGET_FEED_GRIP = 9, WIDGET_MAX_FEED_HEIGHT = 16384,
    WIDGET_CORNER_DIAMETER = 24, WIDGET_SYSTEM_CORNER_RADIUS = 4,
    WIDGET_FADE_TIMER = 1, WIDGET_FADE_MS = 150, WIDGET_MAGNET_TIMER = 2,
    WIDGET_DESKTOP_TIMER = 3, WIDGET_RECOVERY_TIMER = 4, WIDGET_RECOVERY_DELAY_MS = 120,
    WIDGET_FEED_TIMER = 5, WIDGET_FEED_ANIMATION_MS = 280,
    WIDGET_WINTER_TIMER = 6, WIDGET_WINTER_FRAME_MS = 32,
    WIDGET_MENU_SPACE = 30, WIDGET_TIMER_PADDING = 7 };
enum { WIDGET_IN_PROGRESS, WIDGET_UPLOAD, WIDGET_REVIEW, WIDGET_GROUP_COUNT };
static const wchar_t widget_task_status[WIDGET_GROUP_COUNT][16]={L"In Progress",L"Upload project",L"In Review"};
/* Retain copies for painting while the Jira snapshot is being replaced. */
static struct {
    int total,visible,offset,pinned,wheel,uploads;
    struct {
        wchar_t key[80],summary[1024];
        int group;
    } row[WIDGET_TASK_SLOTS];
} g_widget_tasks;
static void CompleteWidgetMotion(HWND widget);
static void CompleteWidgetFeedMotion(HWND widget);
static void SyncWidgetWinterAnimation(HWND widget);
static void LayoutWidgetFeed(HWND feed);
static void StopWidgetFeedScroll(HWND feed);
static void ToggleDesktopWidgetFeed(HWND widget);
static void PopulateWidgetFeed(void);

static BOOL RaiseDesktopWidget(HWND widget)
{
    return SetWindowPos(widget,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
}

static BOOL DesktopWidgetShouldShow(void)
{
    return g_desktop_widget_enabled&&!g_widget_dismissed&&!g_update_handoff&&!g_allow_close;
}

static BOOL IsShellDesktopWindow(HWND window)
{
    HWND desktop=GetShellWindow();
    return desktop&&window&&(window==desktop||GetAncestor(window,GA_ROOT)==desktop);
}

static void CALLBACK DesktopWidgetForegroundChanged(HWINEVENTHOOK hook,DWORD event,HWND window,
    LONG object_id,LONG child_id,DWORD thread,DWORD timestamp)
{
    if(g_desktop_widget&&DesktopWidgetShouldShow()&&IsShellDesktopWindow(window))
        SetTimer(g_desktop_widget,WIDGET_DESKTOP_TIMER,WIDGET_RECOVERY_DELAY_MS,NULL);
}

static void RestoreDesktopWidgetWindow(HWND widget,BOOL show_desktop)
{
    if(!DesktopWidgetShouldShow()||(show_desktop&&!IsShellDesktopWindow(GetForegroundWindow())))return;
    BOOL minimized=IsIconic(widget),hidden=!IsWindowVisible(widget);
    if(!minimized&&!hidden&&!show_desktop)return;
    if(minimized||hidden)ShowWindow(widget,SW_SHOWNOACTIVATE);
    RaiseDesktopWidget(widget);
    if(minimized||hidden){
        RefreshDesktopWidgetFeed();
        SyncWidgetWinterAnimation(widget);
        wchar_t detail[120];
        swprintf(detail,_countof(detail),L"source=%ls; previous=%ls; visible=%d",
            show_desktop?L"show_desktop":L"window_visibility",minimized?L"minimized":L"hidden",
            IsWindowVisible(widget)&&!IsIconic(widget));
        NativeLifecycleEvent(&g_lifecycle,L"widget_recovery",detail);
    }
}

static void RestoreOccludedDesktopWidget(HWND widget)
{
    if(!DesktopWidgetShouldShow()||IsIconic(widget)||g_widget_drag_source||g_widget_resize.edge||g_widget_motion.settling||g_widget_feed_motion.active||
       g_widget_fade_started||g_refresh_presence.locked||g_refresh_presence.suspended)return;
    ULONGLONG now=GetTickCount64();
    if(now<g_widget_layer_retry)return;
    RECT bounds;
    if(!GetWindowRect(widget,&bounds)||IsRectEmpty(&bounds))return;
    POINT center={bounds.left+(bounds.right-bounds.left)/2,bounds.top+(bounds.bottom-bounds.top)/2};
    HWND cover=GetAncestor(WindowFromPoint(center),GA_ROOT);
    if(!cover||cover==widget||GetWindow(cover,GW_OWNER)||
       !(GetWindowLongPtrW(cover,GWL_STYLE)&WS_SYSMENU)||
       (GetWindowLongPtrW(cover,GWL_EXSTYLE)&(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE)))return;
    /* A regular window can cover the widget while the widget still reports WS_VISIBLE. */
    g_widget_layer_retry=now+10000;
    BOOL raised=RaiseDesktopWidget(widget);
    SetLayeredWindowAttributes(widget,0,255,LWA_ALPHA);
    RedrawWindow(widget,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN|RDW_UPDATENOW);
    BOOL reachable=GetAncestor(WindowFromPoint(center),GA_ROOT)==widget;
    NativeLifecycleEvent(&g_lifecycle,L"widget_recovery",reachable?L"source=window_order; on_top=1":
        raised?L"source=window_order; on_top=0":L"source=window_order; raise_failed=1");
}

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

static TaskItem *DesktopWidgetActiveTask(void)
{
    for(int i=0;i<g_task_count;i++){
        if(g_tasks[i].assigned_to_me&&TaskHasActiveAccent(&g_tasks[i]))return &g_tasks[i];
    }
    return NULL;
}

static BOOL WidgetTaskControl(int id){return id>=WIDGET_TASK&&id<WIDGET_TASK_SCROLL;}
static int WidgetTaskRows(void){return g_widget_hide_task?0:g_widget_tasks.visible;}
static const wchar_t *WidgetTaskStatus(int slot)
{
    return widget_task_status[g_widget_tasks.row[slot].group];
}
static const wchar_t *DesktopWidgetTaskLabel(int slot)
{
    static wchar_t label[_countof(((JiraItem*)0)->key)+_countof(((JiraItem*)0)->summary)+
        _countof(widget_task_status[0])+4];
    if(slot>=0&&slot<WidgetTaskRows())swprintf(label,_countof(label),L"%ls · %ls · %ls",
        g_widget_tasks.row[slot].key,g_widget_tasks.row[slot].summary,WidgetTaskStatus(slot));
    else label[0]=0;
    return label;
}

static int WidgetTaskGroup(const TaskItem *task)
{
    if(!task->assigned_to_me)return -1;
    if(TaskHasActiveAccent(task))return WIDGET_IN_PROGRESS;
    const wchar_t *name=StatusName(task->status);
    if(!_wcsicmp(name,widget_task_status[WIDGET_UPLOAD]))return WIDGET_UPLOAD;
    return !_wcsicmp(name,widget_task_status[WIDGET_REVIEW])||!_wcsicmp(name,L"Review")?WIDGET_REVIEW:-1;
}
static void SyncWidgetTasks(HWND widget,int offset)
{
    int total=0,pinned=0,uploads=0;
    for(int i=0;!g_widget_hide_task&&i<g_task_count;i++){
        int group=WidgetTaskGroup(g_tasks+i);
        if(group>=0)total++;
        if(group==WIDGET_IN_PROGRESS)pinned=1;
        if(group==WIDGET_UPLOAD)uploads++;
    }
    if(total!=g_widget_tasks.total||pinned!=g_widget_tasks.pinned||uploads!=g_widget_tasks.uploads){
        offset=0;g_widget_tasks.wheel=0;
    }
    g_widget_tasks.total=total;
    g_widget_tasks.uploads=uploads;
    g_widget_tasks.pinned=pinned;
    g_widget_tasks.visible=min(total,WIDGET_TASK_SLOTS);
    g_widget_tasks.offset=max(0,min(offset,total-WIDGET_TASK_SLOTS));
    int slot=0,skip=g_widget_tasks.offset;
    for(int group=0;group<WIDGET_GROUP_COUNT;group++){
        for(int i=0;i<g_task_count&&slot<g_widget_tasks.visible;i++){
            const TaskItem *t=g_tasks+i;
            if(WidgetTaskGroup(t)!=group)continue;
            if(slot>=pinned&&skip){skip--;continue;}
            wcscpy_s(g_widget_tasks.row[slot].key,80,t->key);
            wcsncpy_s(g_widget_tasks.row[slot].summary,1024,t->summary?t->summary:L"",_TRUNCATE);
            g_widget_tasks.row[slot].group=group;
            slot++;
        }
    }
    for(int i=0;i<WIDGET_TASK_SLOTS;i++){
        HWND button=GetDlgItem(widget,WIDGET_TASK+i);
        SetWindowTextW(button,DesktopWidgetTaskLabel(i));
        InvalidateRect(button,NULL,FALSE);
    }
    HWND bar=GetDlgItem(widget,WIDGET_TASK_SCROLL);
    if(total>WIDGET_TASK_SLOTS){
        SCROLLINFO info={.cbSize=sizeof(info),.fMask=SIF_PAGE|SIF_RANGE|SIF_POS,
            .nMax=total-pinned-1,.nPage=WIDGET_TASK_SLOTS-pinned,.nPos=g_widget_tasks.offset};
        SetScrollInfo(bar,SB_CTL,&info,TRUE);
    }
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
    return width+2*WidgetScale(WIDGET_TIMER_PADDING);
}

static RECT DesktopWidgetTimerRect(HWND window)
{
    RECT bounds;
    GetClientRect(window,&bounds);
    int header=(g_widget_edge&WIDGET_BOTTOM)?bounds.bottom-WidgetScale(WIDGET_TOP_HEIGHT):0;
    bounds.right-=WidgetScale(WIDGET_MENU_SPACE)+WidgetScale(WIDGET_BELL_SPACE);
    bounds.left=WidgetScale(3);
    bounds.top=header+WidgetScale(3);
    bounds.bottom=header+WidgetScale(WIDGET_TOP_HEIGHT-3);
    return bounds;
}

static RECT DesktopWidgetFeedBody(RECT client)
{
    int grip=g_widget_feed_open&&g_widget_activity_count?WidgetScale(WIDGET_FEED_GRIP):0;
    if(g_widget_edge&WIDGET_BOTTOM){
        client.top=grip;
        client.bottom-=WidgetScale(WIDGET_TOP_HEIGHT);
    }else{
        client.top=WidgetScale(WIDGET_TOP_HEIGHT);
        client.bottom-=grip;
    }
    return client;
}

static void LayoutDesktopWidget(HWND window)
{
    RECT client,timer=DesktopWidgetTimerRect(window);
    GetClientRect(window,&client);
    RECT body=DesktopWidgetFeedBody(client);
    int inset=WidgetScale(3),height=timer.bottom-timer.top;
    int rows=WidgetTaskRows(),task_height=WidgetScale(WIDGET_TASK_HEIGHT*rows);
    BOOL overflow=rows&&g_widget_tasks.total>rows;
    int bar_width=overflow?WidgetScale(13):0;
    BOOL bottom=(g_widget_edge&WIDGET_BOTTOM)!=0;
    int task_y=bottom?body.bottom-task_height:WidgetScale(WIDGET_TOP_HEIGHT);
    int caption=body.top+(bottom?0:task_height);
    if(bottom)body.bottom-=task_height;
    int read_y=caption+WidgetScale(4),read_height=WidgetScale(WIDGET_FEED_HEADER-8);
    int feed_top=caption+WidgetScale(WIDGET_FEED_HEADER);
    int warning_top=feed_top;
    if(g_widget_folder_warning[0])feed_top=caption+WidgetScale(WIDGET_FEED_HEADER+WIDGET_FOLDER_WARNING_HEIGHT);
    UINT hidden=SWP_HIDEWINDOW|SWP_NOMOVE|SWP_NOSIZE;
    BOOL show_feed=g_widget_feed_open&&g_widget_activity_count&&feed_top<body.bottom;
    HWND feed=GetDlgItem(window,WIDGET_FEED);
    typedef struct {HWND window;int x,y,width,height;UINT flags;} WidgetChild;
    enum { fixed=8 };
    int pinned_height=WidgetScale(g_widget_tasks.pinned*WIDGET_TASK_HEIGHT);
    WidgetChild children[fixed+WIDGET_TASK_SLOTS]={
        {GetDlgItem(window,WIDGET_TIMER),timer.left,timer.top,timer.right-timer.left,height,0},
        {GetDlgItem(window,WIDGET_EDIT),timer.left+inset,timer.top+WidgetScale(4),timer.right-timer.left-2*inset,WidgetScale(24),0},
        {GetDlgItem(window,WIDGET_BELL),timer.right,timer.top,WidgetScale(WIDGET_BELL_SPACE),height,0},
        {GetDlgItem(window,WIDGET_MENU),client.right-WidgetScale(WIDGET_MENU_SPACE),timer.top,WidgetScale(WIDGET_MENU_SPACE-3),height,0},
        {GetDlgItem(window,WIDGET_TASK_SCROLL),client.right-bar_width-1,task_y+pinned_height,bar_width,task_height-pinned_height,
            overflow&&task_y>=0&&task_y+task_height<=client.bottom?SWP_SHOWWINDOW:hidden},
        {GetDlgItem(window,WIDGET_READ_ALL),client.right-WidgetScale(118),read_y,
            WidgetScale(112),read_height,
            g_widget_feed_open&&g_widget_activity_count&&read_y+read_height<=body.bottom?SWP_SHOWWINDOW:hidden},
        {GetDlgItem(window,WIDGET_FOLDER_WARNING),1,warning_top,client.right-2,feed_top-warning_top,
            g_widget_feed_open&&g_widget_folder_warning[0]&&feed_top<=body.bottom?SWP_SHOWWINDOW:hidden},
        {feed,1,feed_top,client.right-2,body.bottom-feed_top,show_feed?SWP_SHOWWINDOW:hidden},
    };
    for(int i=0;i<WIDGET_TASK_SLOTS;i++){
        int y=task_y+WidgetScale(i*WIDGET_TASK_HEIGHT),end=task_y+WidgetScale((i+1)*WIDGET_TASK_HEIGHT);
        children[fixed+i]=(WidgetChild){GetDlgItem(window,WIDGET_TASK+i),1,y,
            client.right-2-(i<g_widget_tasks.pinned?0:bar_width),end-y,
            i<rows&&y>=0&&end<=client.bottom?SWP_SHOWWINDOW:hidden};
    }
    UINT flags=SWP_NOACTIVATE|SWP_NOZORDER|((g_widget_feed_motion.active||g_widget_resize.edge)?SWP_NOREDRAW:0);
    HDWP batch=BeginDeferWindowPos(_countof(children));
    for(int i=0;batch&&i<_countof(children);i++)
        batch=DeferWindowPos(batch,children[i].window,NULL,children[i].x,children[i].y,
            children[i].width,children[i].height,flags|children[i].flags);
    if(!batch||!EndDeferWindowPos(batch)){
        for(int i=0;i<_countof(children);i++)
            SetWindowPos(children[i].window,NULL,children[i].x,children[i].y,
                children[i].width,children[i].height,flags|children[i].flags);
    }
    if(show_feed)LayoutWidgetFeed(feed);
}

static void DesktopWidgetClockText(wchar_t *text,size_t capacity)
{
    if(g_bar_time)swprintf(text,capacity,L"%d%%",TimerProgressAmount()/10);
    else FormatWorkdayTime(text,capacity,DisplayedWorkdaySeconds());
}

static const wchar_t *DesktopWidgetTimerTooltip(void)
{
    static wchar_t tooltip[200];
    wchar_t time[32];DesktopWidgetClockText(time,_countof(time));
    swprintf(tooltip,_countof(tooltip),
        g_russian?L"%ls · %ls\nЛКМ — прошедшее / оставшееся время\nПКМ — меню таймера":
            L"%ls · %ls\nLeft-click — elapsed / remaining time\nRight-click — timer menu",
        g_timer_countdown?(g_russian?L"Осталось":L"Remaining"):(g_russian?L"Рабочий день":L"Workday"),time);
    return tooltip;
}

static void UpdateDesktopWidgetTime(void)
{
    HWND widget=g_desktop_widget;
    if(!widget||!IsWindowVisible(widget))return;
    RestoreOccludedDesktopWidget(widget);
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

static void RepaintDesktopWidgetTimer(void)
{
    if(DesktopWidgetVisible())UpdateWindow(GetDlgItem(g_desktop_widget,WIDGET_TIMER));
}

static void StopWidgetWinterAnimation(HWND widget)
{
    if(!g_widget_winter_started)return;
    g_widget_winter_started=0;KillTimer(widget,WIDGET_WINTER_TIMER);
    InvalidateRect(GetDlgItem(widget,WIDGET_TIMER),NULL,FALSE);
}

static void SyncWidgetWinterAnimation(HWND widget)
{
    if(!g_widget_feed_open||!DesktopWidgetShouldShow()||
       !DesktopWidgetVisible()||!CommentAnimationEnabled()){
        StopWidgetWinterAnimation(widget);return;
    }
    if(!g_widget_winter_started&&SetTimer(widget,WIDGET_WINTER_TIMER,WIDGET_WINTER_FRAME_MS,NULL))
        g_widget_winter_started=GetTickCount64();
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
    KillTimer(g_desktop_widget,WIDGET_DESKTOP_TIMER);
    KillTimer(g_desktop_widget,WIDGET_RECOVERY_TIMER);
    g_widget_fade_started=0;
    if(g_widget_tooltip)SendMessageW(g_widget_tooltip,TTM_POP,0,0);
    if(g_widget_drag_source&&GetCapture()==g_widget_drag_source)ReleaseCapture();
    if(g_widget_resize.edge&&GetCapture()==g_desktop_widget)ReleaseCapture();
    CompleteWidgetFeedMotion(g_desktop_widget);
    StopWidgetFeedScroll(GetDlgItem(g_desktop_widget,WIDGET_FEED));
    StopWidgetWinterAnimation(g_desktop_widget);
    CompleteWidgetMotion(g_desktop_widget);
    ShowWindow(g_desktop_widget,SW_HIDE);
}

static void HideDesktopWidget(void)
{
    HideDesktopWidgetSurface();
}

static void DismissDesktopWidget(void)
{
    g_widget_dismissed=TRUE;
    NativeLifecycleEvent(&g_lifecycle,L"widget_hidden",L"reason=user_dismissed");
    HideDesktopWidget();
}

static void OpenMainFromDesktopWidget(void)
{
    if(g_update_handoff||g_allow_close)return;
    if(IsIconic(g_window)||!IsWindowVisible(g_window))ShowWindow(g_window,SW_RESTORE);
    SetForegroundWindow(g_window);
}

static int DesktopWidgetExpandedChrome(int rows)
{
    return WIDGET_TOP_HEIGHT+WIDGET_FEED_HEADER+(g_widget_activity_count?WIDGET_FEED_GRIP:0)+rows*WIDGET_TASK_HEIGHT+
        (g_widget_folder_warning[0]?WIDGET_FOLDER_WARNING_HEIGHT:0);
}

static int DesktopWidgetHeight(int rows,BOOL expanded)
{
    if(!expanded)return WidgetScale(WIDGET_TOP_HEIGHT)+WidgetScale(rows*WIDGET_TASK_HEIGHT);
    if(!g_widget_activity_count)return WidgetScale(DesktopWidgetExpandedChrome(rows));
    int automatic=WIDGET_FEED_ROW*max(1,min(4,(int)g_widget_row_count));
    int height=g_widget_feed_height?g_widget_feed_height:automatic;
    if(g_widget_fit_batch)height=max(height,automatic);
    return WidgetScale(DesktopWidgetExpandedChrome(rows)+height);
}

static int DesktopWidgetCompactWidth(HWND window)
{
    int buttons=WidgetScale(WIDGET_MENU_SPACE)+WidgetScale(WIDGET_BELL_SPACE);
    return max(WidgetScale(WIDGET_FEED_WIDTH),buttons+DesktopWidgetTimerWidth(window));
}

static RECT DesktopWidgetPlacement(HWND window,RECT work,const POINT *origin,BOOL expanded)
{
    int compact=DesktopWidgetCompactWidth(window),inset=WidgetScale(10);
    int width=min(work.right-work.left,compact);
    int height=min(work.bottom-work.top,DesktopWidgetHeight(WidgetTaskRows(),expanded));
    POINT anchor=origin?*origin:(POINT){work.right-inset-compact,work.top+inset};
    if(g_widget_edge==WIDGET_TOP||g_widget_edge==WIDGET_BOTTOM)anchor.x-=(width-compact)/2;
    return WidgetPlacement(work,anchor,width,height,g_widget_edge);
}

static WidgetEdge WidgetOutlineEdge(void)
{
    BOOL follows=g_widget_drag_source&&g_widget_moved;
    if(!follows&&!g_widget_motion.settling)return g_widget_edge;
    WidgetEdge edge=follows?g_widget_motion.preview:g_widget_edge;
    return WidgetEdgesWithin(g_widget_motion.work,g_widget_motion.frame,edge,1);
}

static HRGN WidgetRegion(int width,int height,int corner)
{
    HRGN round=CreateRoundRectRgn(0,0,width+1,height+1,corner,corner);
    WidgetEdge visible=WidgetOutlineEdge();
    const RECT strips[]={{0,0,corner,height},{width-corner,0,width,height},
        {0,0,width,corner},{0,height-corner,width,height}};
    if(round)for(int i=0;i<_countof(strips);i++){
        if(!(visible&(WIDGET_LEFT<<i)))continue;
        HRGN edge=CreateRectRgnIndirect(&strips[i]);
        if(edge){CombineRgn(round,round,edge,RGN_OR);DeleteObject(edge);}
    }
    return round;
}

static void UpdateWidgetRegion(HWND window,int width,int height)
{
    if(g_widget_system_corners)return;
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
    RECT target=DesktopWidgetPlacement(window,info.rcWork,origin,g_widget_feed_open);
    SetWindowPos(window,HWND_TOPMOST,target.left,target.top,target.right-target.left,target.bottom-target.top,SWP_NOACTIVATE);
    RECT client;
    GetClientRect(window,&client);
    SendMessageW(GetDlgItem(window,WIDGET_EDIT),WM_SETFONT,(WPARAM)g_desktop_widget_font,TRUE);
    LayoutDesktopWidget(window);
    UpdateWidgetRegion(window,client.right,client.bottom);
}

static void RefreshDesktopWidgetLayout(HWND window)
{
    if(g_widget_drag_source||g_widget_resize.edge||g_widget_motion.settling||g_widget_feed_motion.active)return;
    HMONITOR monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info={sizeof(info)};
    RECT bounds;
    int width=DesktopWidgetCompactWidth(window);
    if(GetMonitorInfoW(monitor,&info)&&GetClientRect(window,&bounds)&&
       (bounds.right!=min(width,info.rcWork.right-info.rcWork.left)||
        bounds.bottom!=min(info.rcWork.bottom-info.rcWork.top,DesktopWidgetHeight(WidgetTaskRows(),g_widget_feed_open)))){
        PositionDesktopWidget(window,monitor,GetDpiForWindow(window),g_widget_position_saved?&g_widget_position:NULL);
        InvalidateRect(window,NULL,TRUE);
    }else LayoutDesktopWidget(window);
}

static void CompleteWidgetFeedMotion(HWND widget)
{
    if(!g_widget_feed_motion.active)return;
    KillTimer(widget,WIDGET_FEED_TIMER);
    g_widget_feed_motion.active=FALSE;
    g_widget_feed_open=g_widget_feed_motion.open;
    RefreshDesktopWidgetLayout(widget);
    SyncWidgetWinterAnimation(widget);
    RedrawWindow(widget,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

static void AdvanceWidgetFeedMotion(HWND widget,ULONGLONG now)
{
    if(!g_widget_feed_motion.active||g_widget_drag_source)return;
    ULONGLONG elapsed=now-g_widget_feed_motion.started;
    MONITORINFO info={sizeof(info)};
    if(elapsed>=WIDGET_FEED_ANIMATION_MS||!GetMonitorInfoW(MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST),&info)){
        CompleteWidgetFeedMotion(widget);return;
    }
    RECT target=DesktopWidgetPlacement(widget,info.rcWork,g_widget_position_saved?&g_widget_position:NULL,g_widget_feed_motion.open);
    RECT from=g_widget_feed_motion.from;
    int time=MulDiv((int)elapsed,1000,WIDGET_FEED_ANIMATION_MS);
    int ease=MulDiv(time*time,3000-2*time,1000000);
    BYTE previous_opacity=g_widget_feed_motion.winter_opacity;
    int winter_target=g_widget_feed_motion.open?255:0;
    g_widget_feed_motion.winter_opacity=(BYTE)(g_widget_feed_motion.winter_from+
        MulDiv(winter_target-g_widget_feed_motion.winter_from,ease,1000));
    RECT frame={from.left+MulDiv(target.left-from.left,ease,1000),from.top+MulDiv(target.top-from.top,ease,1000),
        from.right+MulDiv(target.right-from.right,ease,1000),from.bottom+MulDiv(target.bottom-from.bottom,ease,1000)};
    RECT previous;
    if(GetWindowRect(widget,&previous)&&EqualRect(&frame,&previous)){
        if(previous_opacity!=g_widget_feed_motion.winter_opacity)InvalidateRect(GetDlgItem(widget,WIDGET_TIMER),NULL,FALSE);
        return;
    }
    SetWindowPos(widget,NULL,frame.left,frame.top,frame.right-frame.left,frame.bottom-frame.top,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    LayoutDesktopWidget(widget);
    UpdateWidgetRegion(widget,frame.right-frame.left,frame.bottom-frame.top);
    RedrawWindow(widget,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

static void ToggleDesktopWidgetFeed(HWND widget)
{
    CompleteWidgetMotion(widget);
    BOOL open=g_widget_feed_motion.active?!g_widget_feed_motion.open:!g_widget_feed_open;
    if(open&&(g_notifications_muted||(!g_widget_activity_count&&!g_widget_folder_warning[0])))return;
    g_widget_feed_motion.winter_from=g_widget_feed_motion.active?g_widget_feed_motion.winter_opacity:
        g_widget_feed_open?255:0;
    g_widget_feed_motion.winter_opacity=g_widget_feed_motion.winter_from;
    g_widget_feed_motion.open=open;
    g_widget_feed_motion.active=TRUE;
    MONITORINFO info={sizeof(info)};
    BOOL animate=CommentAnimationEnabled()&&GetWindowRect(widget,&g_widget_feed_motion.from)&&
        GetMonitorInfoW(MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST),&info);
    g_widget_feed_motion.started=GetTickCount64();
    if(open&&!g_widget_feed_open){
        g_widget_feed_open=TRUE;
        PopulateWidgetFeed();
    }
    if(!animate||!SetTimer(widget,WIDGET_FEED_TIMER,15,NULL))CompleteWidgetFeedMotion(widget);
    else SyncWidgetWinterAnimation(widget);
    InvalidateRect(widget,NULL,FALSE);
    InvalidateRect(GetDlgItem(widget,WIDGET_TIMER),NULL,FALSE);
}

static void RefreshDesktopWidgetTask(void)
{
    if(!g_desktop_widget||!IsWindowVisible(g_desktop_widget))return;
    SyncWidgetTasks(g_desktop_widget,g_widget_tasks.offset);
    SetWindowTextW(GetDlgItem(g_desktop_widget,WIDGET_MENU),g_russian?L"Меню виджета":L"Widget menu");
    SetWindowTextW(GetDlgItem(g_desktop_widget,WIDGET_READ_ALL),g_russian?L"Прочитать все":L"Mark all read");
    RefreshDesktopWidgetFolderWarning();
    InvalidateRect(GetDlgItem(g_desktop_widget,WIDGET_TIMER),NULL,FALSE);
}

static void PaintWidgetTask(HDC dc,RECT bounds,int slot)
{
    if(slot>=WidgetTaskRows())return;
    const wchar_t *label=WidgetTaskStatus(slot);
    HBRUSH divider=CreateSolidBrush(WidgetBorder());
    RECT line={bounds.left,bounds.top,bounds.right,bounds.top+1};
    FillRect(dc,&line,divider);DeleteObject(divider);
    bounds.left+=WidgetScale(10);
    bounds.right-=WidgetScale(10);
    const UINT text_flags=DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX;
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_status_font?g_desktop_widget_status_font:g_small_font);
    SIZE status={0};
    GetTextExtentPoint32W(dc,label,(int)wcslen(label),&status);
    int height=WidgetScale(17),top=(bounds.top+bounds.bottom-height)/2;
    RECT pill={max(bounds.left,bounds.right-status.cx-WidgetScale(12)),top,bounds.right,top+height};
    if(pill.left<pill.right){
        HBRUSH fill=CreateSolidBrush(g_dark?RGB(80,64,39):RGB(255,235,191));
        HGDIOBJ brush=SelectObject(dc,fill),pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,pill.left,pill.top,pill.right,pill.bottom,height,height);
        SelectObject(dc,pen);SelectObject(dc,brush);DeleteObject(fill);
        SetTextColor(dc,g_dark?RGB(243,203,129):RGB(133,91,16));
        DrawTextW(dc,label,-1,&pill,DT_CENTER|text_flags);
    }
    SelectObject(dc,font);
    bounds.right=pill.left-WidgetScale(7);
    SetTextColor(dc,TextColor());
    if(bounds.left<bounds.right)DrawTextW(dc,g_widget_tasks.row[slot].summary,-1,&bounds,DT_END_ELLIPSIS|text_flags);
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
    if(WidgetTaskControl(draw->CtlID))
        background=highlighted?WidgetHoverColor():g_dark?RGB(45,51,61):RGB(237,242,248);
    HBRUSH base=CreateSolidBrush(background);
    FillRect(dc,&bounds,base);DeleteObject(base);
    if(highlighted&&!WidgetTaskControl(draw->CtlID)){
        HBRUSH fill=CreateSolidBrush(WidgetHoverColor());
        HGDIOBJ old_brush=SelectObject(dc,fill),old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,0,0,bounds.right,bounds.bottom,WidgetScale(12),WidgetScale(12));
        SelectObject(dc,old_pen);SelectObject(dc,old_brush);DeleteObject(fill);
    }
    if(WidgetTaskControl(draw->CtlID)){
        SetBkMode(dc,TRANSPARENT);
        HGDIOBJ font=SelectObject(dc,g_desktop_widget_task_font?g_desktop_widget_task_font:g_font);
        PaintWidgetTask(dc,bounds,draw->CtlID-WIDGET_TASK);
        SelectObject(dc,font);
    }else if(draw->CtlID==WIDGET_TIMER){
        PaintWidgetTime(dc,bounds);
    }else if(draw->CtlID==WIDGET_BELL){
        PaintWidgetBell(dc,bounds);
    }else if(draw->CtlID==WIDGET_READ_ALL){
        wchar_t label[32];GetWindowTextW(draw->hwndItem,label,_countof(label));
        HGDIOBJ font=SelectObject(dc,g_desktop_widget_status_font);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,AccentColor());
        DrawTextW(dc,label,-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(dc,font);
    }else{
        int cx=bounds.right/2,cy=bounds.bottom/2,size=max(2,WidgetScale(2));
        HGDIOBJ brush=SelectObject(dc,GetStockObject(DC_BRUSH)),pen=SelectObject(dc,GetStockObject(NULL_PEN));
        SetDCBrushColor(dc,MutedColor());
        for(int i=-1;i<=1;i++){
            int x=cx+i*WidgetScale(5)-size/2,y=cy-size/2;
            Ellipse(dc,x,y,x+size+1,y+size+1);
        }
        SelectObject(dc,brush);SelectObject(dc,pen);
    }
    if(bitmap){
        BitBlt(draw->hDC,0,0,bounds.right,bounds.bottom,buffer,0,0,SRCCOPY);
        SelectObject(buffer,old_bitmap);DeleteObject(bitmap);
    }
    if(buffer)DeleteDC(buffer);
}

#include "native_widget_winter.h"

static void PaintWidgetTime(HDC dc,RECT bounds)
{
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_font?g_desktop_widget_font:g_font);
    wchar_t text[32];DesktopWidgetClockText(text,_countof(text));
    SetBkMode(dc,TRANSPARENT);
    BOOL overrun=TimerShowsOverrun();
    BYTE winter=g_widget_feed_motion.active?g_widget_feed_motion.winter_opacity:g_widget_feed_open?255:0;
    RECT artwork=bounds;artwork.bottom-=WidgetScale(5);
    if(winter&&!PaintWidgetWinterTrack(dc,artwork,DesktopWidgetTimerTextWidth(dc,L"88:88:88"),winter))winter=0;
    COLORREF normal=overrun?(g_dark?RGB(255,111,116):RGB(190,30,40)):TextColor();
    SetTextColor(dc,g_dark?normal:ProgressBlend(normal,overrun?RGB(190,30,40):RGB(32,44,53),winter/255.0));
    bounds.left+=WidgetScale(WIDGET_TIMER_PADDING);
    bounds.right-=WidgetScale(WIDGET_TIMER_PADDING+3);
    RECT bar={bounds.left,bounds.bottom-WidgetScale(5),bounds.right,bounds.bottom-WidgetScale(2)};
    WidgetFill(dc,bar,g_dark?RGB(64,79,98):RGB(218,228,241));
    bar.right=bar.left+MulDiv(bar.right-bar.left,max(0,min(1000,TimerProgressAmount())),1000);
    WidgetFill(dc,bar,overrun?normal:AccentColor());
    bounds.bottom=artwork.bottom;
    int width=DesktopWidgetTimerTextWidth(dc,text);
    int start=bounds.left+MulDiv((bounds.right-bounds.left-width)/2,winter,255);
    RECT label=bounds;label.left=start;
    DrawTextW(dc,text,-1,&label,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
    if(winter<255){
        unsigned minutes=WorkdayDurationMinutes();
        wchar_t goal[48];
        if(g_timer_countdown)wcscpy_s(goal,_countof(goal),g_russian?L"осталось":L"remaining");
        else if(minutes%60)swprintf(goal,_countof(goal),g_russian?L"из %u:%02u":L"of %u:%02u",minutes/60,minutes%60);
        else swprintf(goal,_countof(goal),g_russian?L"из %u ч":L"of %u h",minutes/60);
        SelectObject(dc,g_desktop_widget_status_font);
        SetTextColor(dc,ProgressBlend(MutedColor(),WidgetBackground(),winter/255.0));
        bounds.left=start+width+WidgetScale(6);
        DrawTextW(dc,goal,-1,&bounds,DT_RIGHT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    }
    WidgetFill(dc,(RECT){artwork.right-1,WidgetScale(7),artwork.right,artwork.bottom-WidgetScale(3)},WidgetBorder());
    SelectObject(dc,font);
}

static void PaintWidgetResizeGrip(HDC dc,RECT bounds)
{
    if(!g_widget_feed_open||!g_widget_activity_count||bounds.bottom<WidgetScale(WIDGET_TOP_HEIGHT+WIDGET_FEED_GRIP))return;
    int center=bounds.right/2,half=WidgetScale(13),thickness=max(1,WidgetScale(2));
    int y=WidgetScale(WIDGET_FEED_GRIP)/2;
    if(!(g_widget_edge&WIDGET_BOTTOM))y=bounds.bottom-1-y;
    COLORREF color=g_widget_resize.edge?AccentColor():ProgressBlend(WidgetBackground(),MutedColor(),0.55);
    WidgetFill(dc,(RECT){center-half,y,center+half,y+thickness},color);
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
    swprintf(position,_countof(position),L"%ld,%ld,%d",g_widget_position.x,g_widget_position.y,WidgetSavedEdge(g_widget_edge));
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
    if(elapsed>=WIDGET_SETTLE_MS){
        CompleteWidgetMotion(widget);
        return;
    }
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

static WidgetEdge DesktopWidgetResizeEdge(HWND widget,POINT screen)
{
    if(!g_widget_feed_open||!g_widget_activity_count||g_widget_feed_motion.active||g_widget_motion.settling)return WIDGET_FLOATING;
    RECT client;GetClientRect(widget,&client);ScreenToClient(widget,&screen);
    if(!PtInRect(&client,screen))return WIDGET_FLOATING;
    if(!(g_widget_edge&WIDGET_BOTTOM)&&screen.y>=client.bottom-WidgetScale(WIDGET_FEED_GRIP))return WIDGET_BOTTOM;
    if(!(g_widget_edge&WIDGET_TOP)&&screen.y<WidgetScale((g_widget_edge&WIDGET_BOTTOM)?WIDGET_FEED_GRIP:3))return WIDGET_TOP;
    return WIDGET_FLOATING;
}

static void ResizeWidgetWithPointer(HWND widget,int y)
{
    if(!g_widget_activity_count)return;
    BOOL top=g_widget_resize.edge==WIDGET_TOP;
    RECT from=g_widget_resize.from,frame=from,work=g_widget_resize.work,previous;
    int available=top?from.bottom-work.top:work.bottom-from.top;
    int minimum=min(available,WidgetScale(DesktopWidgetExpandedChrome(WidgetTaskRows())+WIDGET_FEED_ROW));
    int delta=y-g_widget_resize.pointer_y;
    int height=max(minimum,min(available,from.bottom-from.top+(top?-delta:delta)));
    if(top)frame.top=from.bottom-height;else frame.bottom=from.top+height;
    if(GetWindowRect(widget,&previous)&&EqualRect(&frame,&previous))return;
    SetWindowPos(widget,NULL,frame.left,frame.top,frame.right-frame.left,height,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    LayoutDesktopWidget(widget);
    UpdateWidgetRegion(widget,frame.right-frame.left,height);
    RedrawWindow(widget,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

static void FinishWidgetResize(HWND widget)
{
    g_widget_resize.edge=WIDGET_FLOATING;
    RECT bounds;
    if(g_widget_activity_count&&GetWindowRect(widget,&bounds)&&!EqualRect(&bounds,&g_widget_resize.from)){
        int content=MulDiv(bounds.bottom-bounds.top,96,g_desktop_widget_dpi)-
            DesktopWidgetExpandedChrome(WidgetTaskRows());
        g_widget_fit_batch=FALSE;
        g_widget_feed_height=max(WIDGET_FEED_ROW,min(WIDGET_MAX_FEED_HEIGHT,content));
        wchar_t value[24];swprintf(value,_countof(value),L"%d",g_widget_feed_height);
        WritePrivateProfileStringW(L"DesktopWidget",L"FeedHeight",value,g_settings_path);
        if(bounds.top!=g_widget_resize.from.top&&!(g_widget_edge&(WIDGET_TOP|WIDGET_BOTTOM))){
            if(!g_widget_position_saved)g_widget_position.x=bounds.left;
            g_widget_position.y=bounds.top;g_widget_position_saved=TRUE;
            SaveWidgetPosition();
        }
    }
    RefreshDesktopWidgetLayout(widget);
    InvalidateRect(widget,NULL,FALSE);
}

static BOOL HandleWidgetResize(HWND widget,UINT message,LPARAM lp)
{
    if(message==WM_LBUTTONDOWN&&!g_widget_drag_source){
        POINT pointer=WidgetPointer(widget,lp);
        WidgetEdge edge=DesktopWidgetResizeEdge(widget,pointer);
        if(!edge)return FALSE;
        MONITORINFO info={sizeof(info)};
        if(!GetMonitorInfoW(MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST),&info)||
           !GetWindowRect(widget,&g_widget_resize.from))return FALSE;
        g_widget_resize.work=info.rcWork;g_widget_resize.pointer_y=pointer.y;g_widget_resize.edge=edge;
        SetForegroundWindow(widget);SetCapture(widget);
        SetCursor(LoadCursorW(NULL,IDC_SIZENS));InvalidateRect(widget,NULL,FALSE);
        return TRUE;
    }
    if(!g_widget_resize.edge)return FALSE;
    if(message==WM_MOUSEMOVE||message==WM_LBUTTONUP){
        ResizeWidgetWithPointer(widget,WidgetPointer(widget,lp).y);
        if(message==WM_LBUTTONUP){FinishWidgetResize(widget);if(GetCapture()==widget)ReleaseCapture();}
        return TRUE;
    }
    if(message==WM_CANCELMODE&&GetCapture()==widget)ReleaseCapture();
    if(message==WM_CAPTURECHANGED)FinishWidgetResize(widget);
    return FALSE;
}

static void MoveWidgetWithPointer(HWND source,LPARAM lp)
{
    POINT point=WidgetPointer(source,lp);
    if(!g_widget_moved&&abs(point.x-g_widget_press.x)<WidgetScale(4)&&abs(point.y-g_widget_press.y)<WidgetScale(4))return;
    if(g_widget_feed_motion.active){
        /* A click on the bell can reverse the transition. A drag uses its final layout. */
        g_widget_drag_source=NULL;
        CompleteWidgetFeedMotion(g_desktop_widget);
        g_widget_drag_source=source;
        RECT bounds;GetWindowRect(g_desktop_widget,&bounds);
        g_widget_motion.raw=g_widget_motion.frame=bounds;
        g_widget_motion.size=(SIZE){bounds.right-bounds.left,bounds.bottom-bounds.top};
        g_widget_offset=(POINT){max(0,min(g_widget_motion.size.cx-1,g_widget_press.x-bounds.left)),
            max(0,min(g_widget_motion.size.cy-1,g_widget_press.y-bounds.top))};
    }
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
    BOOL magnetic=WidgetEdgesWithin(g_widget_motion.work,frame,edge,WidgetScale(14))!=WIDGET_FLOATING;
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
        if(source==widget||GetDlgCtrlID(source)!=WIDGET_BELL)CompleteWidgetFeedMotion(widget);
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
                    SendMessageW(widget,WM_COMMAND,MAKEWPARAM(control,BN_CLICKED),(LPARAM)source);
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
        monitor.rcWork.bottom-bounds.bottom>=WidgetScale(130);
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
    else if(command==IDC_WEEK)ShowWeek();
}

enum { WIDGET_MENU_HIDE=3001,WIDGET_MENU_TASK,WIDGET_MENU_THEME,WIDGET_MENU_HISTORY,WIDGET_MENU_TIMER,WIDGET_MENU_OPEN };

static void ToggleNotificationMute(void)
{
    if(!WritePrivateProfileStringW(L"Notifications",L"Muted",g_notifications_muted?L"0":L"1",g_settings_path))return;
    g_notifications_muted=!g_notifications_muted;
    g_widget_collapsed_at=0;
    RefreshDesktopWidgetFeed();
}

static void ShowWidgetActions(HWND widget)
{
    if(g_update_handoff||g_allow_close)return;
    RECT anchor;GetWindowRect(GetDlgItem(widget,WIDGET_MENU),&anchor);
    if(g_widget_tooltip)SendMessageW(g_widget_tooltip,TTM_POP,0,0);
    HMENU menu=CreateNativeMenu();
    if(!menu)return;
    AddNativeMenuItem(menu,MF_STRING,WIDGET_MENU_OPEN,g_russian?L"Открыть Tasklet":L"Open Tasklet");
    AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
    AddNativeMenuItem(menu,MF_STRING,IDM_TRAY_MUTE,NotificationMuteAction());
    AddNativeMenuItem(menu,MF_STRING,WIDGET_MENU_HISTORY,g_russian?L"История уведомлений":L"Notification history");
    AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
    AddNativeMenuItem(menu,MF_STRING,WIDGET_MENU_TIMER,g_russian?L"Таймер…":L"Timer…");
    AddNativeMenuItem(menu,MF_STRING,WIDGET_MENU_TASK,g_widget_hide_task?
        (g_russian?L"Показать задачи в виджете":L"Show tasks in widget"):
        (g_russian?L"Скрыть задачи в виджете":L"Hide tasks in widget"));
    AddNativeMenuItem(menu,MF_STRING,WIDGET_MENU_THEME,g_dark?(g_russian?L"Светлая тема":L"Light theme"):
        (g_russian?L"Тёмная тема":L"Dark theme"));
    AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
    AddNativeMenuItem(menu,MF_STRING,WIDGET_MENU_HIDE,g_russian?L"Скрыть виджет":L"Hide widget");
    MarkNativeMenuPlain(menu);
    SetForegroundWindow(widget);
    BOOL bottom=(g_widget_edge&WIDGET_BOTTOM)!=0;
    int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_RIGHTALIGN|(bottom?TPM_BOTTOMALIGN:TPM_TOPALIGN),
        anchor.right,bottom?anchor.top:anchor.bottom,0,widget,NULL);
    DestroyNativeMenu(menu);
    if(!IsWindow(widget)||g_allow_close||g_update_handoff)return;
    PostMessageW(widget,WM_NULL,0,0);
    switch(cmd){
    case WIDGET_MENU_OPEN:OpenMainFromDesktopWidget();break;
    case IDM_TRAY_MUTE:ToggleNotificationMute();break;
    case WIDGET_MENU_HISTORY:OpenWidgetDetails(widget,FALSE);break;
    case WIDGET_MENU_TIMER:ShowWidgetTimerMenu(widget);break;
    case WIDGET_MENU_TASK:
        if(WritePrivateProfileStringW(L"DesktopWidget",L"HideTask",g_widget_hide_task?L"0":L"1",g_settings_path)){
            g_widget_hide_task=!g_widget_hide_task;
            RefreshDesktopWidgetTask();
        }
        break;
    case WIDGET_MENU_THEME:PostMessageW(g_window,WM_COMMAND,IDC_THEME,0);break;
    case WIDGET_MENU_HIDE:DismissDesktopWidget();break;
    }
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
    if(message==WM_MOUSEWHEEL&&WidgetTaskControl(control)&&g_widget_tasks.total>WIDGET_TASK_SLOTS){
        int delta=g_widget_tasks.wheel-GET_WHEEL_DELTA_WPARAM(wp);
        g_widget_tasks.wheel=delta%WHEEL_DELTA;
        if(delta/WHEEL_DELTA)SyncWidgetTasks(GetParent(window),g_widget_tasks.offset+delta/WHEEL_DELTA);
        return 0;
    }
    BOOL draggable=control==WIDGET_TIMER||WidgetTaskControl(control)||control==WIDGET_BELL;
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
    if(HandleWidgetResize(window,message,lp))return 0;
    if(HandleWidgetDrag(window,message,wp,lp))return 0;
    switch(message){
    case WM_CREATE:{
        HWND more=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_MENU,g_instance,NULL);
        HWND clock=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_TIMER,g_instance,NULL);
        for(int i=0;i<WIDGET_TASK_SLOTS;i++){
            HWND task=CreateWindowW(L"BUTTON",L"",WS_CHILD|BS_OWNERDRAW,
                0,0,0,0,window,(HMENU)(INT_PTR)(WIDGET_TASK+i),g_instance,NULL);
            if(!task)return -1;
            SetWindowSubclass(task,DesktopWidgetButtonProcedure,1,0);
        }
        HWND task_scroll=CreateWindowW(L"SCROLLBAR",L"",WS_CHILD|SBS_VERT,
            0,0,0,0,window,(HMENU)WIDGET_TASK_SCROLL,g_instance,NULL);
        HWND bell=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_BELL,g_instance,NULL);
        HWND feed=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN,
            0,0,0,0,window,(HMENU)WIDGET_FEED,g_instance,NULL);
        HWND feed_list=feed?CreateWindowW(L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,
            0,0,0,0,feed,(HMENU)WIDGET_FEED,g_instance,NULL):NULL;
        HWND feed_scrollbar=feed?CreateWindowW(L"SCROLLBAR",L"",WS_CHILD|SBS_VERT,
            0,0,0,0,feed,(HMENU)WIDGET_SCROLLBAR,g_instance,NULL):NULL;
        HWND read_all=CreateWindowW(L"BUTTON",L"",WS_CHILD|BS_OWNERDRAW|WS_TABSTOP,
            0,0,0,0,window,(HMENU)WIDGET_READ_ALL,g_instance,NULL);
        HWND warning=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_FOLDER_WARNING,g_instance,NULL);
        HWND edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_BORDER|ES_CENTER|ES_AUTOHSCROLL,
            0,0,0,0,window,(HMENU)WIDGET_EDIT,g_instance,NULL);
        if(!more||!read_all||!clock||!task_scroll||!bell||!feed_list||!feed_scrollbar||!warning||!edit)return -1;
        SetWindowSubclass(more,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(read_all,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(clock,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(bell,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(warning,DesktopWidgetButtonProcedure,1,0);
        SetWindowSubclass(feed,WidgetFeedViewportProcedure,1,0);
        SetWindowSubclass(feed_list,WidgetFeedProcedure,1,0);
        SetWindowSubclass(feed_scrollbar,WidgetFeedScrollbarProcedure,1,0);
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
            for(int i=0;i<WIDGET_TASK_SLOTS;i++){
                tool.uId=(UINT_PTR)GetDlgItem(window,WIDGET_TASK+i);SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            }
            tool.uId=(UINT_PTR)bell;SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
            tool.uId=(UINT_PTR)more;SendMessageW(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
        }
        return 0;
    }
    case WM_VSCROLL:{
        if((HWND)lp!=GetDlgItem(window,WIDGET_TASK_SCROLL))break;
        SCROLLINFO info={.cbSize=sizeof(info),.fMask=SIF_PAGE|SIF_TRACKPOS};
        if(!GetScrollInfo((HWND)lp,SB_CTL,&info))return 0;
        int target=g_widget_tasks.offset;
        switch(LOWORD(wp)){
        case SB_LINEUP:target--;break;
        case SB_LINEDOWN:target++;break;
        case SB_PAGEUP:target-=(int)info.nPage;break;
        case SB_PAGEDOWN:target+=(int)info.nPage;break;
        case SB_TOP:target=0;break;
        case SB_BOTTOM:target=g_widget_tasks.total;break;
        case SB_THUMBTRACK:target=info.nTrackPos;break;
        case SB_THUMBPOSITION:target=HIWORD(wp);break;
        default:return 0;
        }
        g_widget_tasks.wheel=0;
        SyncWidgetTasks(window,target);
        return 0;
    }
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_SETCURSOR:{
        POINT point;
        if(g_widget_resize.edge||(GetCursorPos(&point)&&DesktopWidgetResizeEdge(window,point))){
            SetCursor(LoadCursorW(NULL,IDC_SIZENS));return TRUE;
        }
        break;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PRINTCLIENT:
    case WM_PAINT:{
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(window,&paint):(HDC)wp;
        RECT bounds;
        GetClientRect(window,&bounds);
        BOOL near_edge=g_widget_drag_source&&g_widget_moved&&g_widget_motion.magnetic;
        COLORREF border=near_edge?ProgressBlend(WidgetBorder(),AccentColor(),0.55):WidgetBorder();
        if(g_widget_system_corners){
            WidgetFill(dc,bounds,WidgetBackground());
            if(message==WM_PAINT&&border!=g_widget_frame_color){
                DwmSetWindowAttribute(window,DWMWA_BORDER_COLOR,&border,sizeof(border));
                g_widget_frame_color=border;
            }
        }else{
            HRGN region=WidgetRegion(bounds.right,bounds.bottom,WidgetScale(WIDGET_CORNER_DIAMETER));
            if(region){
                HBRUSH fill=CreateSolidBrush(WidgetBackground()),outline=CreateSolidBrush(border);
                FillRgn(dc,region,fill);FrameRgn(dc,region,outline,1,1);
                DeleteObject(fill);DeleteObject(outline);DeleteObject(region);
            }
        }
        PaintWidgetFeedHeader(dc,bounds);
        PaintWidgetResizeGrip(dc,bounds);
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 0;
    }
    case WM_TIMER:
        if(wp==WIDGET_DESKTOP_TIMER||wp==WIDGET_RECOVERY_TIMER){
            KillTimer(window,wp);
            RestoreDesktopWidgetWindow(window,wp==WIDGET_DESKTOP_TIMER);
            return 0;
        }
        if(wp==WIDGET_MAGNET_TIMER){AdvanceWidgetMotion(window,GetTickCount64());return 0;}
        if(wp==WIDGET_FEED_TIMER){AdvanceWidgetFeedMotion(window,GetTickCount64());return 0;}
        if(wp==WIDGET_WINTER_TIMER){
            if(!g_widget_feed_open||!DesktopWidgetVisible())StopWidgetWinterAnimation(window);
            else if(!g_widget_feed_motion.active)InvalidateRect(GetDlgItem(window,WIDGET_TIMER),NULL,FALSE);
            return 0;
        }
        if(wp==WIDGET_FADE_TIMER&&g_widget_fade_started){
            ULONGLONG elapsed=min(GetTickCount64()-g_widget_fade_started,(ULONGLONG)WIDGET_FADE_MS);
            SetLayeredWindowAttributes(window,0,(BYTE)(35+220*elapsed/WIDGET_FADE_MS),LWA_ALPHA);
            if(elapsed==WIDGET_FADE_MS){KillTimer(window,WIDGET_FADE_TIMER);g_widget_fade_started=0;}
        }
        return 0;
    case WM_WINDOWPOSCHANGED:
        if(window==g_desktop_widget&&DesktopWidgetShouldShow()&&
           ((((const WINDOWPOS*)lp)->flags&SWP_HIDEWINDOW)||IsIconic(window)))
            SetTimer(window,WIDGET_RECOVERY_TIMER,WIDGET_RECOVERY_DELAY_MS,NULL);
        break;
    case WM_DRAWITEM:{
        const DRAWITEMSTRUCT *draw=(const DRAWITEMSTRUCT*)lp;
        if(draw->CtlType==ODT_MENU)DrawNativeMenuItem(draw);
        else if(draw->CtlID==WIDGET_FEED)PaintWidgetFeedRow(draw);
        else if(draw->CtlID==WIDGET_FOLDER_WARNING)PaintWidgetFolderWarning(draw);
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
            static wchar_t bell_tip[300];
            if(control==WIDGET_BELL){
                GetWindowTextW((HWND)tip->hdr.idFrom,bell_tip,_countof(bell_tip));
                if(!g_notifications_muted&&(g_widget_activity_count||g_widget_folder_warning[0]))
                    wcscat_s(bell_tip,_countof(bell_tip),g_widget_feed_open?
                        (g_russian?L"\nСвернуть уведомления":L"\nCollapse notifications"):
                        (g_russian?L"\nПоказать уведомления":L"\nShow notifications"));
                wchar_t time[32];WidgetFormatTime(g_activity_checked,time,_countof(time),FALSE);
                if(time[0]){
                    wcscat_s(bell_tip,_countof(bell_tip),g_russian?L"\nJira проверена в ":L"\nJira checked at ");
                    wcscat_s(bell_tip,_countof(bell_tip),time);
                }
            }
            const wchar_t *text=control==WIDGET_BELL?bell_tip:control==WIDGET_MENU?(g_russian?L"Меню виджета":L"Widget menu"):
                WidgetTaskControl(control)?DesktopWidgetTaskLabel(control-WIDGET_TASK):DesktopWidgetTimerTooltip();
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
            if(LOWORD(wp)==WIDGET_MENU)ShowWidgetActions(window);
            if(LOWORD(wp)==WIDGET_READ_ALL)MarkWidgetRead(NULL);
            if(LOWORD(wp)==WIDGET_BELL&&!g_update_handoff){
                if(g_notifications_muted)ToggleNotificationMute();
                else if(!g_widget_activity_count&&!g_widget_folder_warning[0])OpenWidgetDetails(window,FALSE);
                else {
                    BOOL closing=g_widget_feed_motion.active?g_widget_feed_motion.open:g_widget_feed_open;
                    g_widget_collapsed_at=closing?g_activity_feed.count:0;
                    ToggleDesktopWidgetFeed(window);
                }
            }
            if(LOWORD(wp)==WIDGET_TIMER)ToggleWorkdayCountdown();
            if(LOWORD(wp)==WIDGET_FOLDER_WARNING&&g_widget_folder_warning[0])OpenWidgetDetails(window,TRUE);
            if(WidgetTaskControl(LOWORD(wp)))OpenMainFromDesktopWidget();
        }
        return 0;
    case WM_CLOSE:DismissDesktopWidget();return 0;
    case WM_DPICHANGED:{
        if(g_widget_resize.edge||(g_widget_drag_source&&g_widget_moved)||g_widget_motion.settling)return 0;
        RECT *suggested=(RECT*)lp;
        POINT origin={suggested->left,suggested->top};
        PositionDesktopWidget(window,MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST),HIWORD(wp),
            g_widget_position_saved?&g_widget_position:&origin);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        if(g_widget_resize.edge&&GetCapture()==window)ReleaseCapture();
        StopWidgetWinterAnimation(window);
        CompleteWidgetFeedMotion(window);
        CompleteWidgetMotion(window);
        if(IsWindowVisible(window)&&!g_widget_drag_source)
            PositionDesktopWidget(window,MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),GetDpiForWindow(window),
                g_widget_position_saved?&g_widget_position:NULL);
        SyncWidgetWinterAnimation(window);
        return 0;
    case WM_DESTROY:
        ZeroMemory(&g_widget_tasks,sizeof(g_widget_tasks));
        g_widget_resize.edge=WIDGET_FLOATING;
        KillTimer(window,WIDGET_FEED_TIMER);g_widget_feed_motion.active=FALSE;
        KillTimer(window,WIDGET_WINTER_TIMER);g_widget_winter_started=0;
        FreeWidgetWinterAtlas();
        if(g_widget_desktop_hook)UnhookWinEvent(g_widget_desktop_hook);
        g_widget_desktop_hook=NULL;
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
        g_widget_layer_retry=0;
        g_widget_system_corners=FALSE;g_widget_frame_color=CLR_INVALID;
        g_desktop_widget=NULL;
        return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static void ShowDesktopWidget(void)
{
    if(!DesktopWidgetShouldShow()||DesktopWidgetVisible())return;
    if(!g_desktop_widget){
        WNDCLASSW cls={.style=CS_DROPSHADOW,.lpfnWndProc=DesktopWidgetProcedure,.hInstance=g_instance,
            .hCursor=LoadCursorW(NULL,IDC_ARROW),.lpszClassName=L"Tasklet.DesktopWidget"};
        RegisterClassW(&cls);
        g_desktop_widget=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_LAYERED,
            cls.lpszClassName,APP_TITLE L" · Widget",WS_POPUP|WS_CLIPCHILDREN,
            0,0,0,0,NULL,NULL,g_instance,NULL);
        if(!g_desktop_widget)return;
        g_widget_desktop_hook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,NULL,
            DesktopWidgetForegroundChanged,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
        /* Small DWM corners keep the smooth edge without the wide shadow of standard rounding. */
        DWM_WINDOW_CORNER_PREFERENCE rounding=DWMWCP_ROUNDSMALL;
        g_widget_system_corners=SUCCEEDED(DwmSetWindowAttribute(g_desktop_widget,DWMWA_WINDOW_CORNER_PREFERENCE,&rounding,sizeof(rounding)));
        wchar_t position[64],extra;int edge;
        GetPrivateProfileStringW(L"DesktopWidget",L"Position",L"",position,_countof(position),g_settings_path);
        g_widget_position_saved=swscanf(position,L"%ld,%ld,%d%lc",&g_widget_position.x,&g_widget_position.y,&edge,&extra)==3;
        g_widget_edge=g_widget_position_saved?WidgetRestoreEdge(edge):WIDGET_FLOATING;
        if(!g_widget_position_saved){
            g_widget_position_saved=swscanf(position,L"%ld,%ld%lc",&g_widget_position.x,&g_widget_position.y,&extra)==2;
            if(!g_widget_position_saved)g_widget_edge=WIDGET_TOP;
        }
        UINT height=GetPrivateProfileIntW(L"DesktopWidget",L"FeedHeight",0,g_settings_path);
        g_widget_feed_height=height>=WIDGET_FEED_ROW&&height<=WIDGET_MAX_FEED_HEIGHT?(int)height:0;
    }
    HMONITOR monitor=g_widget_position_saved?MonitorFromPoint(g_widget_position,MONITOR_DEFAULTTONEAREST):
        MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST);
    UINT dpi=MonitorFromWindow(g_desktop_widget,MONITOR_DEFAULTTONEAREST)==monitor?
        GetDpiForWindow(g_desktop_widget):g_dpi;
    SyncWidgetTasks(g_desktop_widget,0);
    ProjectWidgetActivity();
    if(WidgetShouldExpandFeed())g_widget_feed_open=TRUE;
    PositionDesktopWidget(g_desktop_widget,monitor,dpi,g_widget_position_saved?&g_widget_position:NULL);
    KillTimer(g_desktop_widget,WIDGET_FADE_TIMER);
    g_widget_fade_started=0;
    BOOL animate=CommentAnimationEnabled();
    SetLayeredWindowAttributes(g_desktop_widget,0,animate?35:255,LWA_ALPHA);
    ShowWindow(g_desktop_widget,SW_SHOWNOACTIVATE);
    RefreshDesktopWidgetTask();
    RefreshDesktopWidgetFeed();
    SyncWidgetWinterAnimation(g_desktop_widget);
    UpdateTimer();
    InvalidateRect(g_desktop_widget,NULL,FALSE);
    BOOL fade=animate&&SetTimer(g_desktop_widget,WIDGET_FADE_TIMER,15,NULL);
    g_widget_fade_started=fade?GetTickCount64():0;
    SetLayeredWindowAttributes(g_desktop_widget,0,fade?35:255,LWA_ALPHA);
}

static BOOL DesktopWidgetVisible(void)
{
    return g_desktop_widget&&IsWindowVisible(g_desktop_widget)&&!IsIconic(g_desktop_widget);
}

static void ToggleDesktopWidgetVisibility(void)
{
    if(DesktopWidgetVisible())DismissDesktopWidget();
    else {g_widget_dismissed=FALSE;ShowDesktopWidget();}
}
