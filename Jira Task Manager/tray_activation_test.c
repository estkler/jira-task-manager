#include <windows.h>
#include <assert.h>
static HWND tray_test_window;
static int tray_test_restores,tray_test_foregrounds,tray_test_menus,tray_test_menu_result;
static BOOL tray_pointer_active;
static BOOL tray_ctrl_down;
static POINT tray_pointer;
static HWND tray_snap_frame;
static int tray_snap_frames,tray_snap_ink[3];
static BOOL WINAPI TrayUpdateLayer(HWND window,HDC dest,POINT *point,SIZE *size,HDC source,
    POINT *origin,COLORREF key,BLENDFUNCTION *blend,DWORD flags)
{
    tray_snap_frame=window;tray_snap_frames++;
    for(int segment=0;segment<3;segment++){
        tray_snap_ink[segment]=0;
        for(int y=3;y<size->cy-4;y++)for(int x=4+size->cx*segment/3;x<size->cx*(segment+1)/3-4;x++){
            COLORREF pixel=GetPixel(source,x,y);
            if(pixel!=CLR_INVALID&&GetRValue(pixel)<150&&GetGValue(pixel)<175)tray_snap_ink[segment]++;
        }
    }
    return UpdateLayeredWindow(window,dest,point,size,source,origin,key,blend,flags);
}
static BOOL WINAPI TrayCursorPos(POINT *point){
    if(!tray_pointer_active)return GetCursorPos(point);
    *point=tray_pointer;
    return TRUE;
}
static SHORT WINAPI TrayAsyncKeyState(int key){
    return key==VK_CONTROL?(tray_ctrl_down?(SHORT)0x8000:0):GetAsyncKeyState(key);
}
static BOOL WINAPI TrayShow(HWND window,int command){
    if(window==tray_test_window&&command==SW_RESTORE){tray_test_restores++;return ShowWindow(window,SW_SHOWNOACTIVATE);}
    if(window==tray_test_window&&command==SW_HIDE)return ShowWindow(window,command);
    if(GetWindowLongPtrW(window,GWL_STYLE)&WS_CHILD)return ShowWindow(window,command);
    wchar_t class_name[64];
    GetClassNameW(window,class_name,_countof(class_name));
    if(!wcscmp(class_name,L"Tasklet.DesktopWidget")){
        if(command==SW_SHOWNOACTIVATE)SetWindowPos(window,NULL,30000,30000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        return ShowWindow(window,command);
    }
    return FALSE;
}
static BOOL WINAPI TrayForeground(HWND window){if(window==tray_test_window)tray_test_foregrounds++;return TRUE;}
static BOOL WINAPI TrayMenu(HMENU menu,UINT flags,int x,int y,int reserved,HWND owner,const RECT *rect){tray_test_menus++;return tray_test_menu_result;}
static BOOL TrayNoAccount(void){return FALSE;}
#define ShowWindow TrayShow
#define SetForegroundWindow TrayForeground
#define TrackPopupMenu TrayMenu
#define GetCursorPos TrayCursorPos
#define GetAsyncKeyState TrayAsyncKeyState
#define JiraHasAccount TrayNoAccount
#define UpdateLayeredWindow TrayUpdateLayer
#include "native.c"
#undef ShowWindow
static LRESULT CALLBACK TrayTestMainSubclass(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR reference){
    if(message==WM_SIZE||message==WM_SHOWWINDOW)
        return WindowProcedure(window,message,wp,lp);
    return DefSubclassProc(window,message,wp,lp);
}
static void assert_badge_icon_painted(HWND button){
    RECT bounds;
    assert(GetClientRect(button,&bounds));
    HDC screen=GetDC(button),canvas=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    assert(canvas&&bitmap);
    HGDIOBJ previous=SelectObject(canvas,bitmap);
    DRAWITEMSTRUCT draw={.CtlID=WIDGET_OPEN,.hwndItem=button,.hDC=canvas,.rcItem=bounds};
    PaintWidgetButton(&draw);
    int x=(bounds.right-WidgetScale(18))/2,y=(bounds.bottom-WidgetScale(18))/2;
    COLORREF ink=RGB(82,97,116);
    assert(GetPixel(canvas,x+WidgetScale(6),y+WidgetScale(1))==ink&&"The lanyard starts above the pass");
    assert(GetPixel(canvas,x+WidgetScale(9),y+WidgetScale(5))==ink&&"The lanyard must join the badge");
    assert(GetPixel(canvas,x+WidgetScale(4),y+WidgetScale(10))==ink&&"The pass must have a visible outline");
    SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(button,screen);
}
static void assert_bell_centered(HWND button){
    UINT original_dpi=g_desktop_widget_dpi;
    UINT scales[]={96,120,144,192};
    COLORREF ink=MutedColor();
    assert(!ActivityUnread(&g_activity_feed));
    for(int i=0;i<_countof(scales);i++){
        g_desktop_widget_dpi=scales[i];
        RECT bounds={0,0,WidgetScale(WIDGET_BELL_SPACE),WidgetScale(WIDGET_TOP_HEIGHT-6)};
        HDC screen=GetDC(button),canvas=CreateCompatibleDC(screen);
        HBITMAP bitmap=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
        assert(canvas&&bitmap);
        HGDIOBJ previous=SelectObject(canvas,bitmap);
        WidgetFill(canvas,bounds,WidgetBackground());
        PaintWidgetBell(canvas,bounds);
        int left=bounds.right,right=-1;
        for(int x=0;x<bounds.right;x++)for(int y=0;y<bounds.bottom;y++)if(GetPixel(canvas,x,y)==ink){
            left=min(left,x);right=max(right,x);
        }
        assert(right>=left&&abs(left+right-(bounds.right-1))<=2&&
            "The bell without a badge must be centered at each DPI");
        SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(button,screen);
    }
    g_desktop_widget_dpi=original_dpi;
}
static void assert_active_status_painted(HWND button){
    RECT bounds;
    assert(GetClientRect(button,&bounds));
    HDC screen=GetDC(button),canvas=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    assert(canvas&&bitmap);
    HGDIOBJ previous=SelectObject(canvas,bitmap);
    DRAWITEMSTRUCT draw={.CtlID=WIDGET_TASK,.hwndItem=button,.hDC=canvas,.rcItem=bounds};
    BOOL was_dark=g_dark;
    for(int dark=0;dark<2;dark++){
        g_dark=dark;
        PaintWidgetButton(&draw);
        int right=bounds.right-WidgetScale(10);
        int y=(bounds.bottom-WidgetScale(17))/2+WidgetScale(3);
        COLORREF amber=dark?RGB(80,64,39):RGB(255,235,191);
        assert(GetPixel(canvas,right-WidgetScale(20),y)==amber&&"The status stays visible beside a long title");
        assert(GetPixel(canvas,WidgetScale(6),y)!=amber&&"The fill belongs to the status pill only");
    }
    g_dark=was_dark;
    SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(button,screen);
}
static void assert_thin_workday_progress(HWND button){
    RECT bounds;
    assert(GetClientRect(button,&bounds));
    HDC screen=GetDC(button),canvas=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    assert(canvas&&bitmap);
    HGDIOBJ previous=SelectObject(canvas,bitmap);
    int amount=g_timer_bar_amount;
    g_timer_bar_amount=500;
    DRAWITEMSTRUCT draw={.CtlID=WIDGET_TIMER,.hwndItem=button,.hDC=canvas,.rcItem=bounds};
    PaintWidgetButton(&draw);
    HGDIOBJ font=SelectObject(canvas,g_desktop_widget_font);
    wchar_t time[32];DesktopWidgetClockText(time,_countof(time));
    int start=DesktopWidgetTimerTextWidth(canvas,time)+WidgetScale(7)+WidgetScale(9);
    SelectObject(canvas,font);
    int width=bounds.right-WidgetScale(WIDGET_TIMER_PADDING)-start;
    assert(width>=WidgetScale(WIDGET_PROGRESS_MIN_WIDTH));
    int left=start+width/4,right=start+width*3/4,top=WidgetScale(2);
    int middle=(bounds.bottom-WidgetScale(3))/2+WidgetScale(3)/2;
    COLORREF fill=GetPixel(canvas,left,middle),track=GetPixel(canvas,right,middle);
    assert(fill!=track&&track==RGB(220,228,239)&&"The scale must follow the displayed time with a short gap");
    assert(GetPixel(canvas,left,top)==GetPixel(canvas,right,top)&&"Progress stays within the thin track");
    g_timer_bar_amount=amount;
    SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(button,screen);
}
static void send_widget_pointer(HWND widget,UINT message,POINT screen)
{
    tray_pointer_active=TRUE;
    tray_pointer=screen;
    assert(ScreenToClient(widget,&screen));
    /* A queued move may still refer to the control's previous location. */
    LPARAM coords=message==WM_MOUSEMOVE?MAKELPARAM(1,1):MAKELPARAM(screen.x,screen.y);
    WPARAM keys=(message==WM_LBUTTONDOWN?MK_LBUTTON:0)|(tray_ctrl_down?MK_CONTROL:0);
    SendMessageW(widget,message,keys,coords);
    tray_pointer_active=FALSE;
}

static void send_widget_client_pointer(HWND widget,UINT message,int x,int y)
{
    POINT point={x,y};
    assert(ClientToScreen(widget,&point));
    send_widget_pointer(widget,message,point);
}

static void assert_widget_magnet(HWND widget)
{
    HMONITOR monitor=MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info={sizeof(info)};
    assert(GetMonitorInfoW(monitor,&info));
    RECT work=info.rcWork;
    g_widget_edge=WIDGET_FLOATING;
    POINT origin={work.left+(work.right-work.left)/3,work.top+WidgetScale(110)};
    PositionDesktopWidget(widget,monitor,GetDpiForWindow(widget),&origin);
    RECT original;
    assert(GetWindowRect(widget,&original));
    int start_x=original.left+WidgetScale(16),offset_y=WidgetScale(12);
    send_widget_pointer(widget,WM_LBUTTONDOWN,(POINT){start_x,original.top+offset_y});
    g_widget_motion.animate=TRUE;
    const POINT near_edge={start_x,work.top+offset_y+WidgetScale(13)};
    send_widget_pointer(widget,WM_MOUSEMOVE,near_edge);
    RECT live;assert(GetWindowRect(widget,&live));
    assert(live.bottom-live.top==original.bottom-original.top&&
        live.right-live.left==original.right-original.left&&"Magnetic preview must keep the original window size");
    const POINT along_edge={start_x+WidgetScale(42),near_edge.y};
    send_widget_pointer(widget,WM_MOUSEMOVE,along_edge);
    assert(GetWindowRect(widget,&live)&&live.left==original.left+WidgetScale(42)&&
        "Tangential movement must follow the pointer before any animation timer ticks");
    send_widget_pointer(widget,WM_MOUSEMOVE,near_edge);
    assert(g_widget_motion.preview==WIDGET_TOP&&g_widget_motion.magnetic&&!g_widget_motion.timer);
    RECT partial;assert(GetWindowRect(widget,&partial));
    assert(partial.top<work.top+WidgetScale(13)&&partial.top>work.top);
    const POINT pinned={start_x,work.top+offset_y+WidgetScale(5)};
    send_widget_pointer(widget,WM_MOUSEMOVE,pinned);
    RECT attached;assert(GetWindowRect(widget,&attached));
    assert(attached.top==work.top&&attached.bottom-attached.top==original.bottom-original.top);

    send_widget_pointer(widget,WM_MOUSEMOVE,(POINT){start_x,work.top+offset_y+WidgetScale(53)});
    assert(g_widget_motion.preview==WIDGET_FLOATING);
    RECT released;assert(GetWindowRect(widget,&released));
    assert(released.top==work.top+WidgetScale(53)&&released.bottom-released.top==original.bottom-original.top);

    send_widget_pointer(widget,WM_MOUSEMOVE,near_edge);
    send_widget_pointer(widget,WM_LBUTTONUP,near_edge);
    assert(g_widget_motion.settling&&g_widget_edge==WIDGET_TOP);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS/2);
    RECT settling;assert(GetWindowRect(widget,&settling));
    assert(settling.top>=work.top&&settling.top<partial.top);
    int previous_frames=tray_snap_frames;
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS/2);
    assert(tray_snap_frames>previous_frames&&"Publish size and fully painted controls together as one snap frame");
    for(int i=0;i<3;i++){
        if(tray_snap_ink[i]<=5)fprintf(stderr,"Snap frame segment %d has %d painted foreground pixels\n",i,tray_snap_ink[i]);
        assert(tray_snap_ink[i]>5&&"The timer and both ends of the bar must be painted in the snap frame");
    }
    assert(IsWindowVisible(tray_snap_frame)&&GetWindowRect(tray_snap_frame,&settling)&&settling.top==work.top&&
        "The snapped edge must stay fixed during the bounce");
    int stretched_height=settling.bottom-settling.top;
    assert(stretched_height==original.bottom-original.top+WidgetScale(12)&&settling.left==original.left);
    WidgetAnimationBitmap *bitmap=&g_widget_animation.frame;
    assert((bitmap->pixels[0]>>24)==255&&bitmap->pixels[(stretched_height-1)*bitmap->width]==0);
    BYTE alpha;DWORD flags;
    assert(GetLayeredWindowAttributes(widget,NULL,&alpha,&flags)&&alpha==0&&(flags&LWA_ALPHA));
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS+WIDGET_SQUASH_MS/2);
    assert(GetWindowRect(tray_snap_frame,&settling)&&settling.top==work.top);
    int squashed_height=settling.bottom-settling.top;
    assert(squashed_height<original.bottom-original.top&&settling.left==original.left);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_SETTLE_MS);
    assert(!g_widget_motion.settling&&!g_widget_motion.timer&&!IsWindow(tray_snap_frame));
    assert(GetLayeredWindowAttributes(widget,NULL,&alpha,&flags)&&alpha==255);
    assert(GetWindowRect(widget,&released)&&released.top==work.top);
    assert(released.bottom-released.top==original.bottom-original.top);
    wchar_t saved[64];
    GetPrivateProfileStringW(L"DesktopWidget",L"Position",L"",saved,_countof(saved),g_settings_path);
    assert(wcsrchr(saved,L',')&&_wtoi(wcsrchr(saved,L',')+1)==WIDGET_TOP);

    send_widget_pointer(widget,WM_LBUTTONDOWN,(POINT){released.left+WidgetScale(16),released.top+offset_y});
    g_widget_motion.animate=FALSE;
    const POINT away={released.left+WidgetScale(16),work.top+offset_y+WidgetScale(70)};
    send_widget_pointer(widget,WM_MOUSEMOVE,away);
    assert(!g_widget_motion.timer&&g_widget_motion.preview==WIDGET_FLOATING);
    send_widget_pointer(widget,WM_LBUTTONUP,away);
    assert(!g_widget_motion.settling&&g_widget_edge==WIDGET_FLOATING);

    send_widget_pointer(widget,WM_LBUTTONDOWN,away);
    g_widget_motion.animate=FALSE;
    send_widget_pointer(widget,WM_MOUSEMOVE,near_edge);
    send_widget_pointer(widget,WM_LBUTTONUP,near_edge);
    assert(!g_widget_motion.settling&&!g_widget_motion.timer&&g_widget_edge==WIDGET_TOP);
    assert(GetWindowRect(widget,&settling)&&settling.top==work.top&&settling.bottom-settling.top==original.bottom-original.top);
}
static void assert_widget_side_snap(HWND widget,WidgetEdge edge)
{
    HMONITOR monitor=MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info={sizeof(info)};
    assert(GetMonitorInfoW(monitor,&info));
    RECT work=info.rcWork;
    g_widget_edge=WIDGET_FLOATING;
    POINT origin={(work.left+work.right)/2-WidgetScale(110),(work.top+work.bottom)/2};
    PositionDesktopWidget(widget,monitor,GetDpiForWindow(widget),&origin);
    RECT original;assert(GetWindowRect(widget,&original));
    int width=original.right-original.left,height=original.bottom-original.top;
    POINT start={original.left+width/2,original.top+height/2};
    POINT end={edge==WIDGET_LEFT?work.left+1:work.right-2,start.y};
    send_widget_pointer(widget,WM_LBUTTONDOWN,start);
    g_widget_motion.animate=TRUE;
    POINT near_side={edge==WIDGET_LEFT?work.left+width/2+WidgetScale(5):
        work.right-(width-width/2)-WidgetScale(5),start.y};
    send_widget_pointer(widget,WM_MOUSEMOVE,near_side);
    assert(g_widget_motion.preview==edge);
    send_widget_pointer(widget,WM_MOUSEMOVE,end);
    send_widget_pointer(widget,WM_LBUTTONUP,end);
    assert(g_widget_edge==edge&&g_widget_motion.settling&&
        "Dragging from the middle to the screen edge must not skip the side bounce");
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS/2);
    RECT stretched;assert(GetWindowRect(tray_snap_frame,&stretched));
    for(int i=0;i<3;i++)assert(tray_snap_ink[i]>5);
    assert(WidgetEdgeGap(work,stretched,edge)==0&&stretched.right-stretched.left>width);
    assert(stretched.top==original.top&&stretched.bottom==original.bottom);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS+WIDGET_SQUASH_MS/2);
    RECT squashed;assert(GetWindowRect(tray_snap_frame,&squashed));
    assert(WidgetEdgeGap(work,squashed,edge)==0&&squashed.right-squashed.left<width);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_SETTLE_MS);
    RECT settled;assert(GetWindowRect(widget,&settled));
    assert(WidgetEdgeGap(work,settled,edge)==0&&settled.right-settled.left==width);
}
static void desktop_widget_contract(void){
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!g_desktop_widget&&!IsWindowVisible(g_window));
    g_desktop_widget_enabled=TRUE;
    assert(WritePrivateProfileStringW(L"DesktopWidget",L"TimerFormat",L"1",g_settings_path));
    TaskItem tasks[]={
        {.key=L"DEMO-17",.summary=L"Reported to another person",.active=TRUE,.reported_by_me=TRUE},
        {.key=L"DEMO-104",.summary=L"Current task",.active=TRUE,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=_countof(tasks);
    assert(SetWindowSubclass(g_window,TrayTestMainSubclass,1,0));
    ShowWindow(g_window,SW_SHOWNOACTIVATE);
    assert(g_desktop_widget&&IsWindowVisible(g_desktop_widget)&&"An enabled widget is already visible with the main window open");
    ShowWindow(g_window,SW_SHOWMINNOACTIVE);
    HWND widget=g_desktop_widget;assert(widget&&IsWindowVisible(widget));
    assert(!GetWindow(widget,GW_OWNER)&&(GetWindowLongPtrW(widget,GWL_EXSTYLE)&WS_EX_NOACTIVATE));
    assert(IsIconic(g_window)&&GetForegroundWindow()!=widget);
    HWND bell=GetDlgItem(widget,WIDGET_BELL);
    assert_bell_centered(bell);
    assert(!g_widget_feed_open&&!IsWindowVisible(GetDlgItem(widget,WIDGET_TASK)));
    SendMessageW(bell,BM_CLICK,0,0);
    RECT active_client;
    assert(GetClientRect(widget,&active_client));
    assert(active_client.right>=WidgetScale(WIDGET_FEED_WIDTH)&&active_client.bottom==DesktopWidgetHeight(TRUE));
    assert(active_client.bottom>DesktopWidgetTimerRect(widget).bottom+WidgetScale(20)&&
        "Active tasks must have their own row below the workday timer");
    HWND open=GetDlgItem(widget,WIDGET_OPEN),task=GetDlgItem(widget,WIDGET_TASK),hide=GetDlgItem(widget,WIDGET_HIDE);
    assert(open&&task&&IsWindowVisible(task));
    wchar_t label[64];GetWindowTextW(task,label,_countof(label));assert(wcsstr(label,L"DEMO-104"));
    assert(wcsstr(label,L"In Progress")&&"The widget must identify the active task's status");
    wchar_t long_summary[_countof(((JiraItem*)0)->summary)];
    wmemset(long_summary,L'W',_countof(long_summary)-1);long_summary[_countof(long_summary)-1]=0;
    tasks[1].summary=long_summary;RefreshDesktopWidgetTask();
    assert(GetWindowTextLengthW(task)==wcslen(tasks[1].key)+wcslen(long_summary)+wcslen(L"In Progress")+6);
    assert_active_status_painted(task);
    NMTTDISPINFOW task_tip={.hdr={.hwndFrom=g_widget_tooltip,.idFrom=(UINT_PTR)task,.code=TTN_GETDISPINFOW}};
    SendMessageW(widget,WM_NOTIFY,0,(LPARAM)&task_tip);
    assert(task_tip.lpszText&&wcsstr(task_tip.lpszText,L"DEMO-104")&&wcsstr(task_tip.lpszText,long_summary));
    RECT task_bounds,timer=DesktopWidgetTimerRect(widget);
    GetWindowRect(task,&task_bounds);MapWindowPoints(NULL,widget,(POINT*)&task_bounds,2);
    assert(task_bounds.top>timer.bottom&&"Long titles must remain below the timer");
    ActivityEntry fixture={.kind=ACTIVITY_TASK,.detected=CurrentFileTime(),.unread=TRUE,.key=L"DEMO-205"};
    assert(ActivityInsert(&g_activity_feed,&fixture));
    RefreshDesktopWidgetFeed();
    HWND feed=GetDlgItem(widget,WIDGET_FEED);
    RECT feed_bounds;
    assert(IsWindowVisible(feed)&&GetWindowRect(feed,&feed_bounds));
    MapWindowPoints(NULL,widget,(POINT*)&feed_bounds,2);
    assert(task_bounds.bottom<=feed_bounds.top&&"In Progress must be above the notifications");
    g_activity_feed.count=0;
    RefreshDesktopWidgetFeed();
    HWND clock=GetDlgItem(widget,WIDGET_TIMER);
    assert(clock&&"The widget clock must be an interactive control");
    GetWindowTextW(clock,label,_countof(label));
    assert(wcschr(label,L':')&&!wcsstr(label,L"мин")&&"The widget defaults to digital time");
    g_workday_elapsed_seconds=4*3600+15*60+32;
    UpdateDesktopWidgetTime();GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,L"04:15:32"));
    assert_thin_workday_progress(clock);
    assert(wcsstr(DesktopWidgetTimerTooltip(),L"Рабочий день")&&!wcsstr(DesktopWidgetTimerTooltip(),L"из 9 часов"));
    if(CommentAnimationEnabled()){
        assert(g_widget_fade_started);
        g_widget_fade_started=GetTickCount64()-WIDGET_FADE_MS;
        SendMessageW(widget,WM_TIMER,WIDGET_FADE_TIMER,0);
        BYTE alpha;assert(!g_widget_fade_started&&GetLayeredWindowAttributes(widget,NULL,&alpha,NULL)&&alpha==255);
    }
    SendMessageW(clock,BM_CLICK,0,0);assert(g_widget_clock_format==WIDGET_CLOCK_BAR);
    RECT mode_timer=DesktopWidgetTimerRect(widget);
    assert(EqualRect(&timer,&mode_timer)&&"Timer modes must keep the same space above an active task");
    GetWindowTextW(clock,label,_countof(label));assert(wcschr(label,L'%'));
    RECT clock_screen;assert(GetWindowRect(clock,&clock_screen));
    tray_ctrl_down=TRUE;
    POINT clock_point={clock_screen.left+7,clock_screen.top+7};
    send_widget_pointer(clock,WM_MOUSEMOVE,clock_point);
    assert(!g_widget_countdown&&"Holding Ctrl over the widget must not switch modes");
    send_widget_pointer(clock,WM_LBUTTONDOWN,clock_point);
    send_widget_pointer(clock,WM_LBUTTONUP,clock_point);
    GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,L"04:44:28")&&g_widget_countdown&&g_widget_clock_format==WIDGET_CLOCK_BAR);
    assert(GetPrivateProfileIntW(L"DesktopWidget",L"TimerCountdown",0,g_settings_path)==1);
    tray_ctrl_down=FALSE;
    SendMessageW(clock,WM_MOUSELEAVE,0,0);
    assert(g_widget_countdown&&"Countdown must stay active after releasing Ctrl and leaving the widget");
    g_workday_elapsed_seconds=9*3600+5;
    UpdateDesktopWidgetTime();GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,L"00:00:00"));
    g_workday_elapsed_seconds=4*3600+15*60+32;
    tray_ctrl_down=TRUE;
    send_widget_pointer(clock,WM_LBUTTONDOWN,clock_point);
    send_widget_pointer(clock,WM_LBUTTONUP,clock_point);
    tray_ctrl_down=FALSE;
    GetWindowTextW(clock,label,_countof(label));assert(!g_widget_countdown&&wcschr(label,L'%'));
    assert(GetPrivateProfileIntW(L"DesktopWidget",L"TimerCountdown",1,g_settings_path)==0);
    SendMessageW(clock,BM_CLICK,0,0);assert(g_widget_clock_format==WIDGET_CLOCK_DIGITAL);
    GetWindowTextW(clock,label,_countof(label));assert(!wcscmp(label,L"04:15:32"));
    assert(!g_timer_countdown&&!g_bar_time&&"Widget preferences must not change the main footer");
    ULONGLONG old_start=g_workday_started;
    tray_test_menu_result=IDM_TIMER_RESET;
    SendMessageW(clock,WM_RBUTTONUP,0,0);
    HWND edit=GetDlgItem(widget,WIDGET_EDIT);
    assert(IsWindowVisible(edit)&&!IsWindowVisible(clock)&&IsIconic(g_window));
    SetWindowTextW(edit,L"00:00");SendMessageW(edit,WM_KEYDOWN,VK_ESCAPE,0);
    assert(g_workday_started==old_start&&IsWindowVisible(clock));
    SendMessageW(clock,WM_RBUTTONUP,0,0);
    SetWindowTextW(edit,L"00:00");SendMessageW(edit,WM_KEYDOWN,VK_RETURN,0);
    assert(g_workday_started!=old_start&&IsWindowVisible(clock));
    wchar_t saved_start[32];
    GetPrivateProfileStringW(L"Timer",L"Started",L"",saved_start,_countof(saved_start),g_settings_path);
    assert(_wcstoui64(saved_start,NULL,10)==g_workday_started);
    tray_test_menu_result=IDM_TIMER_DURATION;
    SendMessageW(clock,WM_RBUTTONUP,0,0);
    assert(IsWindowVisible(edit)&&g_widget_edit==WORKDAY_EDIT_DURATION);
    SetWindowTextW(edit,L"6:30");SendMessageW(edit,WM_KEYDOWN,VK_RETURN,0);
    assert(!g_widget_edit&&IsWindowVisible(clock)&&WorkdayDurationMinutes()==390);
    tray_test_menu_result=0;
    RECT before,after;GetWindowRect(widget,&before);
    int restore_count=tray_test_restores;
    send_widget_client_pointer(task,WM_LBUTTONDOWN,20,14);
    send_widget_client_pointer(task,WM_MOUSEMOVE,60,40);
    GetWindowRect(widget,&after);assert(!EqualRect(&before,&after));
    send_widget_client_pointer(task,WM_LBUTTONUP,20,14);
    assert(tray_test_restores==restore_count&&IsWindowVisible(widget));
    send_widget_client_pointer(task,WM_LBUTTONDOWN,20,14);
    send_widget_client_pointer(task,WM_LBUTTONUP,-30,-12);
    assert(tray_test_restores==restore_count&&IsWindowVisible(widget));
    wchar_t position[64];
    GetPrivateProfileStringW(L"DesktopWidget",L"Position",L"",position,_countof(position),g_settings_path);
    assert(wcschr(position,L',')&&g_widget_position_saved);
    g_workday_elapsed_seconds=3661;UpdateDesktopWidgetTime();
    GetWindowTextW(clock,label,_countof(label));assert(!wcscmp(label,L"01:01:01"));
    g_workday_elapsed_seconds=3662;UpdateDesktopWidgetTime();
    GetWindowTextW(clock,label,_countof(label));assert(!wcscmp(label,L"01:01:02"));
    RECT expanded,compact;
    GetClientRect(widget,&expanded);
    tasks[1].active=FALSE;
    if(g_widget_motion.settling)AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_SETTLE_MS);
    RefreshDesktopWidgetTask();GetWindowTextW(open,label,_countof(label));assert(!wcscmp(label,L"Открыть Jira Tasklet"));
    assert(!IsWindowVisible(task));
    SendMessageW(bell,BM_CLICK,0,0);
    GetClientRect(widget,&compact);
    assert(compact.bottom==WidgetScale(WIDGET_TOP_HEIGHT)&&compact.right<expanded.right);
    assert_badge_icon_painted(open);
    SendMessageW(clock,BM_CLICK,0,0);
    RECT mode_bounds;GetClientRect(widget,&mode_bounds);
    assert(g_widget_clock_format==WIDGET_CLOCK_BAR&&EqualRect(&mode_bounds,&compact));
    assert(GetPrivateProfileIntW(L"DesktopWidget",L"TimerFormat",99,g_settings_path)==WIDGET_CLOCK_BAR);
    int saved_progress=g_timer_bar_amount;
    g_timer_bar_amount=620;
    assert_widget_magnet(widget);
    assert_widget_side_snap(widget,WIDGET_LEFT);
    assert_widget_side_snap(widget,WIDGET_RIGHT);
    g_timer_bar_amount=saved_progress;

    const RECT work={-1280,-100,0,900};
    const RECT edge_samples[]={{-1275,100,-1085,138},{-193,100,-3,138},
        {-700,-97,-510,-59},{-700,705,-510,896}};
    for(int i=0;i<4;i++){
        WidgetEdge edge=(WidgetEdge)(WIDGET_LEFT+i);
        const RECT sample=edge_samples[i];
        assert(WidgetEdgeNear(work,sample,10)==edge);
        assert(WidgetMagnetEdge(work,sample,WIDGET_FLOATING,24,44)==edge);
        RECT snapped=WidgetMagnetPreview(work,sample,edge,24,10);
        assert(WidgetEdgeGap(work,snapped,edge)==0);
        BOOL lateral=edge==WIDGET_LEFT||edge==WIDGET_RIGHT;
        const unsigned moments[]={WIDGET_CONTACT_MS,WIDGET_CONTACT_MS+WIDGET_STRETCH_MS/2,
            WIDGET_CONTACT_MS+WIDGET_STRETCH_MS+WIDGET_SQUASH_MS/2,WIDGET_SETTLE_MS};
        const int deformation[]={0,12,-4,0};
        for(size_t frame=0;frame<_countof(moments);frame++){
            RECT bounce=WidgetReleaseFrame(work,sample,snapped,edge,moments[frame],12);
            assert(WidgetEdgeGap(work,bounce,edge)==0);
            assert(bounce.right-bounce.left==sample.right-sample.left+(lateral?deformation[frame]:0));
            assert(bounce.bottom-bounce.top==sample.bottom-sample.top+(lateral?0:deformation[frame]));
        }
        RECT small=WidgetPlacement(work,(POINT){sample.left,sample.top},190,38,edge);
        RECT large=WidgetPlacement(work,(POINT){sample.left,sample.top},342,220,edge);
        if(edge==WIDGET_LEFT)assert(small.left==large.left&&large.left==work.left);
        if(edge==WIDGET_RIGHT)assert(small.right==large.right&&large.right==work.right);
        if(edge==WIDGET_TOP)assert(small.top==large.top&&large.top==work.top);
        if(edge==WIDGET_BOTTOM)assert(small.bottom==large.bottom&&large.bottom==work.bottom);
        g_widget_edge=edge;
        HRGN region=WidgetRegion(220,120,24);assert(region);
        assert(PtInRegion(region,1,1)==(edge==WIDGET_LEFT||edge==WIDGET_TOP));
        assert(PtInRegion(region,218,118)==(edge==WIDGET_RIGHT||edge==WIDGET_BOTTOM));
        DeleteObject(region);
    }
    RECT above={-700,-66,-510,-28};
    assert(WidgetMagnetEdge(work,above,WIDGET_FLOATING,24,44)==WIDGET_FLOATING);
    assert(WidgetMagnetEdge(work,above,WIDGET_TOP,24,44)==WIDGET_TOP);
    OffsetRect(&above,0,20);
    assert(WidgetMagnetEdge(work,above,WIDGET_TOP,24,44)==WIDGET_FLOATING);
    assert(WidgetEdgeNear(work,(RECT){-700,220,-510,258},10)==WIDGET_FLOATING);
    g_widget_edge=WIDGET_BOTTOM;
    PositionDesktopWidget(widget,MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST),96,NULL);
    GetWindowRect(widget,&before);
    SendMessageW(bell,BM_CLICK,0,0);
    assert(g_widget_feed_open&&GetWindowRect(widget,&after)&&after.bottom==before.bottom&&after.top<before.top);
    RECT header=DesktopWidgetTimerRect(widget);
    assert(header.top>WidgetScale(WIDGET_FEED_HEADER));
    assert(ActivityInsert(&g_activity_feed,&fixture));
    RefreshDesktopWidgetFeed();
    HMONITOR bottom_monitor=MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST);
    MONITORINFO bottom_info={sizeof(bottom_info)};
    assert(GetMonitorInfoW(bottom_monitor,&bottom_info));
    POINT center_anchor={(bottom_info.rcWork.left+bottom_info.rcWork.right)/2,0};
    PositionDesktopWidget(widget,bottom_monitor,GetDpiForWindow(widget),&center_anchor);
    GetWindowRect(widget,&after);
    POINT workday={after.left+header.left+WidgetScale(12),after.bottom-WidgetScale(16)};
    send_widget_pointer(clock,WM_LBUTTONDOWN,workday);
    g_widget_motion.animate=TRUE;
    send_widget_pointer(clock,WM_MOUSEMOVE,(POINT){workday.x,workday.y-WidgetScale(60)});
    send_widget_pointer(clock,WM_MOUSEMOVE,workday);
    send_widget_pointer(clock,WM_LBUTTONUP,workday);
    assert(g_widget_edge==WIDGET_BOTTOM&&g_widget_motion.settling);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS/2);
    RECT bottom_frame;
    assert(IsWindowVisible(tray_snap_frame)&&GetWindowRect(tray_snap_frame,&bottom_frame)&&bottom_frame.bottom==after.bottom);
    GetWindowRect(feed,&feed_bounds);MapWindowPoints(NULL,widget,(POINT*)&feed_bounds,2);
    WidgetAnimationBitmap *layer=&g_widget_animation.frame;
    int size=bottom_frame.bottom-bottom_frame.top;
    int feed_y=MulDiv(feed_bounds.top,size,after.bottom-after.top);
    int feed_end=MulDiv(feed_bounds.bottom,size,after.bottom-after.top);
    int ink=0;
    for(int y=feed_y+2;y<feed_end-2;y++)for(int x=WidgetScale(10);x<WidgetScale(120);x++){
        COLORREF pixel=GetPixel(layer->dc,x,y);
        if(pixel!=CLR_INVALID&&GetRValue(pixel)<130&&GetGValue(pixel)<140)ink++;
    }
    assert(ink>12&&"Notifications remain painted in a stretched bottom frame");
    send_widget_pointer(tray_snap_frame,WM_LBUTTONDOWN,workday);
    assert(!g_widget_motion.settling&&!IsWindow(tray_snap_frame)&&GetCapture()==clock);
    send_widget_pointer(clock,WM_LBUTTONUP,workday);

    SendMessageW(open,BM_CLICK,0,0);
    assert(!IsIconic(g_window)&&IsWindowVisible(widget));
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!IsWindowVisible(g_window)&&IsWindowVisible(widget));
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    assert(IsWindowVisible(g_window)&&IsWindowVisible(widget));
    SendMessageW(hide,BM_CLICK,0,0);
    assert(!IsWindowVisible(widget)&&IsWindowVisible(g_window));
    ShowWindow(g_window,SW_SHOWMINNOACTIVE);
    assert(!IsWindowVisible(widget)&&IsIconic(g_window));
    tray_test_menu_result=IDM_TRAY_WIDGET;
    WindowProcedure(g_window,WM_TRAYICON,1,WM_RBUTTONUP);
    assert(IsWindowVisible(widget)&&IsIconic(g_window));
    tray_test_menu_result=0;
    g_desktop_widget_enabled=FALSE;
    HideDesktopWidget();
    assert(!IsWindowVisible(widget));
    DestroyWindow(widget);assert(!g_desktop_widget);
    g_tasks=NULL;g_task_count=0;
}
int main(void){
    g_instance=GetModuleHandleW(NULL);g_dpi=96;INITCOMMONCONTROLSEX common={sizeof(common),ICC_WIN95_CLASSES};InitCommonControlsEx(&common);
    g_window=tray_test_window=CreateWindowW(L"STATIC",L"",WS_OVERLAPPEDWINDOW,30000,30000,740,550,NULL,NULL,g_instance,NULL);assert(g_window);CreateControls();
    wchar_t temp[MAX_PATH];GetTempPathW(MAX_PATH,temp);GetTempFileNameW(temp,L"try",0,g_settings_path);
    assert(!IsWindowVisible(g_window));g_jira_busy=TRUE;g_update_notice=TRUE;
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONDOWN);assert(!IsWindowVisible(g_window));
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    assert(IsWindowVisible(g_window)&&tray_test_restores==1&&tray_test_foregrounds==1&&"One completed left click must restore the existing main window");
    assert(g_update_notice&&!s_window&&g_jira_busy&&"A plain tray click must not open update settings or start a Jira request");
    HWND original=g_window;WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONDBLCLK);WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    assert(g_window==original&&IsWindowVisible(g_window)&&tray_test_restores==3&&!s_window);
    int restores=tray_test_restores;ShowWindow(g_window,SW_HIDE);
    WindowProcedure(g_window,WM_TRAYICON,1,WM_RBUTTONUP);assert(tray_test_menus==1&&tray_test_restores==restores&&!IsWindowVisible(g_window));
    WindowProcedure(g_window,WM_TRAYICON,1,WM_CONTEXTMENU);assert(tray_test_menus==2&&tray_test_restores==restores);
    WindowProcedure(g_window,WM_TRAYICON,1,NIN_BALLOONUSERCLICK);assert(IsWindowVisible(g_window)&&s_window&&s_tab==1&&!g_update_notice);
    SendMessageW(s_window,WM_COMMAND,IDCANCEL,0);
    desktop_widget_contract();
    DestroyWindow(g_window);DeleteFileW(g_settings_path);
    puts("Tray and widget: independent visibility, edge-anchored stretch and squash, direct drag, two timer formats and Ctrl countdown passed");return 0;
}
