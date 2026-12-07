#include <windows.h>
#include <assert.h>
static HWND tray_test_window;
static HWND tray_test_foreground_window;
static int tray_test_restores,tray_test_foregrounds,tray_test_menus,tray_test_menu_result;
static int tray_test_printed_clients;
static BOOL tray_test_reduce_motion;
static BOOL WINAPI TraySystemParameters(UINT action,UINT parameter,PVOID result,UINT flags){
    if(action==SPI_GETCLIENTAREAANIMATION&&tray_test_reduce_motion){*(BOOL*)result=FALSE;return TRUE;}
    return SystemParametersInfoW(action,parameter,result,flags);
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
static HWND WINAPI TrayForegroundWindow(void){return tray_test_foreground_window?tray_test_foreground_window:GetForegroundWindow();}
static BOOL WINAPI TrayMenu(HMENU menu,UINT flags,int x,int y,int reserved,HWND owner,const RECT *rect){tray_test_menus++;return tray_test_menu_result;}
static BOOL TrayNoAccount(void){return FALSE;}
#define ShowWindow TrayShow
#define SetForegroundWindow TrayForeground
#define GetForegroundWindow TrayForegroundWindow
#define TrackPopupMenu TrayMenu
#define JiraHasAccount TrayNoAccount
#define SystemParametersInfoW TraySystemParameters
#include "native.c"
#undef ShowWindow
static LRESULT CALLBACK TrayTestMainSubclass(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR reference){
    if(message==WM_PRINTCLIENT){
        ++tray_test_printed_clients;
        return WindowProcedure(window,message,wp,lp);
    }
    if(message==WM_SIZE||message==WM_SHOWWINDOW||message==WM_SYSCOMMAND||message==WM_PRINT)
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
static void desktop_widget_contract(void){
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!g_desktop_widget&&!IsWindowVisible(g_window));
    g_desktop_widget_enabled=TRUE;
    TaskItem tasks[]={
        {.key=L"DEMO-17",.summary=L"Reported to another person",.active=TRUE,.reported_by_me=TRUE},
        {.key=L"DEMO-104",.summary=L"Current task",.active=TRUE,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=_countof(tasks);
    assert(SetWindowSubclass(g_window,TrayTestMainSubclass,1,0));
    ShowWindow(g_window,SW_SHOWNOACTIVATE);
    ShowWindow(g_window,SW_SHOWMINNOACTIVE);
    HWND widget=g_desktop_widget;assert(widget&&IsWindowVisible(widget));
    assert(!GetWindow(widget,GW_OWNER)&&(GetWindowLongPtrW(widget,GWL_EXSTYLE)&WS_EX_NOACTIVATE));
    assert(IsIconic(g_window)&&GetForegroundWindow()!=widget);
    RECT active_client;
    assert(GetClientRect(widget,&active_client));
    assert(active_client.right==WidgetScale(246)&&active_client.bottom==WidgetScale(68));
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
    HWND clock=GetDlgItem(widget,WIDGET_TIMER);
    assert(clock&&"The widget clock must be an interactive control");
    GetWindowTextW(clock,label,_countof(label));
    assert(wcsstr(label,L"ч ")&&wcsstr(label,L"мин")&&!wcschr(label,L':')&&
        "A widget with no format preference must use the compact workday label from the mockup");
    g_workday_elapsed_seconds=4*3600+15*60+32;
    UpdateDesktopWidgetTime();GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,L"4ч 15мин"));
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
    SendMessageW(clock,BM_CLICK,0,0);assert(g_widget_clock_format==WIDGET_CLOCK_DIGITAL);
    GetWindowTextW(clock,label,_countof(label));assert(!wcscmp(label,L"04:15:32"));
    assert(!g_text_time&&!g_bar_time&&"Widget preferences must not change the main footer");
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
    SendMessageW(task,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(20,14));
    SendMessageW(task,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(60,40));
    GetWindowRect(widget,&after);assert(before.left!=after.left&&before.top!=after.top);
    SendMessageW(task,WM_LBUTTONUP,0,MAKELPARAM(20,14));
    assert(tray_test_restores==restore_count&&IsWindowVisible(widget));
    SendMessageW(task,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(20,14));
    SendMessageW(task,WM_LBUTTONUP,0,MAKELPARAM(-30,-12));
    assert(tray_test_restores==restore_count&&IsWindowVisible(widget));
    wchar_t position[64];
    GetPrivateProfileStringW(L"DesktopWidget",L"Position",L"",position,_countof(position),g_settings_path);
    assert(wcschr(position,L',')&&g_widget_position_saved);
    g_workday_elapsed_seconds=3661;UpdateDesktopWidgetTime();
    GetWindowTextW(clock,label,_countof(label));assert(!wcscmp(label,L"01:01:01"));
    g_workday_elapsed_seconds=3662;UpdateDesktopWidgetTime();
    GetWindowTextW(clock,label,_countof(label));assert(!wcscmp(label,L"01:01:02"));
    RECT expanded,compact,words;
    GetWindowRect(widget,&expanded);
    tasks[1].active=FALSE;
    RefreshDesktopWidgetTask();GetWindowTextW(open,label,_countof(label));assert(!wcscmp(label,L"Открыть Jira Tasklet"));
    assert(!IsWindowVisible(task));
    GetWindowRect(widget,&compact);
    assert(compact.left==expanded.left&&compact.top==expanded.top&&"Keep the saved widget position");
    assert(compact.bottom<expanded.bottom&&compact.right<expanded.right);
    GetWindowRect(open,&task_bounds);assert(task_bounds.right-task_bounds.left>=WidgetScale(24)&&"Leave a visible target to open Tasklet");
    assert_badge_icon_painted(open);
    SendMessageW(clock,BM_CLICK,0,0);
    GetWindowRect(widget,&words);
    assert(g_widget_clock_format==WIDGET_CLOCK_WORDS&&EqualRect(&words,&compact)&&"Words must not resize or move the compact widget");
    assert(GetPrivateProfileIntW(L"DesktopWidget",L"TimerFormat",99,g_settings_path)==WIDGET_CLOCK_WORDS);
    SendMessageW(clock,BM_CLICK,0,0);
    assert(g_widget_clock_format==WIDGET_CLOCK_BAR);
    GetWindowRect(widget,&after);assert(EqualRect(&after,&compact));
    assert_thin_workday_progress(clock);
    SendMessageW(clock,BM_CLICK,0,0);
    assert(g_widget_clock_format==WIDGET_CLOCK_DIGITAL);
    GetWindowRect(widget,&after);assert(EqualRect(&after,&compact));
    tasks[1].active=TRUE;
    RefreshDesktopWidgetTask();
    GetWindowRect(widget,&after);assert(EqualRect(&after,&expanded));
    tasks[1].active=FALSE;
    RefreshDesktopWidgetTask();
    int menus=tray_test_menus;
    GetWindowRect(widget,&before);
    SendMessageW(clock,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(14,14));
    SendMessageW(clock,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(43,32));
    GetWindowRect(widget,&after);
    assert(before.left!=after.left&&before.top!=after.top&&"The timer itself must drag the widget");
    SendMessageW(clock,WM_LBUTTONUP,0,MAKELPARAM(14,14));
    assert(tray_test_menus==menus&&tray_test_restores==restore_count&&IsWindowVisible(widget));
    SendMessageW(clock,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(14,14));
    SendMessageW(clock,WM_LBUTTONUP,0,MAKELPARAM(14,14));
    assert(g_widget_clock_format==WIDGET_CLOCK_WORDS&&tray_test_menus==menus&&tray_test_restores==restore_count&&IsWindowVisible(widget));
    SendMessageW(open,WM_RBUTTONUP,0,0);
    assert(g_widget_clock_format==WIDGET_CLOCK_WORDS&&tray_test_menus==menus+1&&tray_test_restores==restore_count);
    SendMessageW(clock,BM_CLICK,0,0);
    SendMessageW(clock,BM_CLICK,0,0);
    assert(g_widget_clock_format==WIDGET_CLOCK_DIGITAL&&!g_text_time&&!g_bar_time);
    SendMessageW(hide,BM_CLICK,0,0);
    assert(!IsWindowVisible(widget)&&IsIconic(g_window));
    WindowProcedure(g_window,WM_SIZE,SIZE_MINIMIZED,0);
    assert(!IsWindowVisible(widget));
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!IsWindowVisible(widget)&&!IsWindowVisible(g_window));
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    RECT main_outer;
    assert(GetWindowRect(g_window,&main_outer));
    RECT main_frame=DesktopWindowFrame(g_window,main_outer);
    SendMessageW(g_window,WM_SYSCOMMAND,SC_MINIMIZE,0);
    assert(IsWindowVisible(widget)&&IsIconic(g_window));
    GetWindowRect(widget,&after);assert(after.right-after.left==compact.right-compact.left);
    SetWindowPos(widget,NULL,after.left+38,after.top+24,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOZORDER);
    assert(GetWindowRect(widget,&after));
    SendMessageW(open,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(14,14));
    SendMessageW(open,WM_LBUTTONUP,0,MAKELPARAM(14,14));
    if(CommentAnimationEnabled()){
        HWND transition=g_widget_transition.window;
        RECT first,middle;
        assert(transition&&g_widget_transition.opening&&IsIconic(g_window)&&IsWindowVisible(transition)&&"Opening must start at the widget");
        assert(GetWindowRect(transition,&first)&&EqualRect(&first,&after));
        assert(EqualRect(&g_widget_transition.to,&main_frame)&&"Expand toward the window's previous visible frame");
        RECT icon;
        assert(GetWindowRect(open,&icon));
        OffsetRect(&icon,-after.left,-after.top);
        int x=(icon.left+icon.right-WidgetScale(18))/2,y=(icon.top+icon.bottom-WidgetScale(18))/2;
        COLORREF badge=g_dark?RGB(174,185,202):RGB(82,97,116);
        assert(GetPixel(g_widget_transition.image_dc,x+WidgetScale(9),y+WidgetScale(5))==badge&&"The initial frame contains the widget controls");
        DesktopWidgetTransitionTick(g_widget_transition.started+WIDGET_TRANSITION_MS/2);
        assert(IsIconic(g_window)&&GetWindowRect(transition,&middle)&&middle.right-middle.left>first.right-first.left);
        DesktopWidgetTransitionTick(g_widget_transition.started+WIDGET_TRANSITION_MS);
        assert(!IsWindow(transition)&&!IsIconic(g_window));
        RECT restored;
        assert(GetWindowRect(g_window,&restored)&&EqualRect(&restored,&main_outer));
    }
    assert(!IsWindowVisible(widget)&&IsWindowVisible(g_window)&&tray_test_menus==menus+1);
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!IsWindowVisible(widget)&&!IsWindowVisible(g_window));
    SendMessageW(hide,BM_CLICK,0,0);
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!IsWindowVisible(widget));
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    assert(!IsWindowVisible(widget)&&IsWindowVisible(g_window));
    tray_test_foreground_window=g_window;
    SendMessageW(g_window,WM_SYSCOMMAND,SC_MINIMIZE,0);
    if(CommentAnimationEnabled()){
        HWND transition=g_widget_transition.window;
        assert(transition&&IsWindowVisible(transition)&&"Minimizing must animate the window shrinking");
        assert(tray_test_printed_clients>0&&"The snapshot must include the real main client paint path");
        assert(GetWindowLongPtrW(transition,GWL_EXSTYLE)&WS_EX_TRANSPARENT);
        BYTE alpha;
        assert(GetLayeredWindowAttributes(widget,NULL,&alpha,NULL)&&alpha==0);
        RECT target;
        assert(GetWindowRect(widget,&target)&&EqualRect(&target,&g_widget_transition.to));
        RECT midway=DesktopWidgetTransitionBounds(g_widget_transition.from,target,90,FALSE),actual;
        assert(midway.bottom-midway.top<g_widget_transition.from.bottom-g_widget_transition.from.top);
        DesktopWidgetTransitionTick(g_widget_transition.started+90);
        assert(GetWindowRect(transition,&actual)&&EqualRect(&actual,&midway));
        WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
        assert(!IsWindow(transition)&&!IsWindowVisible(widget)&&IsWindowVisible(g_window));
        SendMessageW(g_window,WM_SYSCOMMAND,SC_MINIMIZE,0);
        transition=g_widget_transition.window;
        assert(IsIconic(g_window)&&transition&&IsWindowVisible(transition));
        DesktopWidgetTransitionTick(g_widget_transition.started+WIDGET_TRANSITION_MS);
        assert(!IsWindow(transition)&&!g_widget_transition.image&&IsWindowVisible(widget));
        assert(GetLayeredWindowAttributes(widget,NULL,&alpha,NULL)&&alpha==255);
        WindowProcedure(g_window,WM_CLOSE,0,0);
        assert(!IsWindowVisible(g_window)&&!IsWindowVisible(widget)&&!g_widget_transition.window);
        WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    }
    tray_test_reduce_motion=TRUE;
    SendMessageW(g_window,WM_SYSCOMMAND,SC_MINIMIZE,0);
    BYTE instant_alpha;
    assert(!g_widget_transition.window&&!g_widget_fade_started&&IsWindowVisible(widget));
    assert(GetLayeredWindowAttributes(widget,NULL,&instant_alpha,NULL)&&instant_alpha==255);
    SendMessageW(open,BM_CLICK,0,0);
    assert(!g_widget_transition.window&&!IsWindowVisible(widget)&&!IsIconic(g_window));
    tray_test_reduce_motion=FALSE;
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    tray_test_foreground_window=CreateWindowW(L"STATIC",L"",WS_POPUP,30000,30000,200,100,NULL,NULL,g_instance,NULL);
    assert(tray_test_foreground_window);
    SendMessageW(g_window,WM_SYSCOMMAND,SC_MINIMIZE,0);
    assert(!g_widget_transition.window&&IsWindowVisible(widget)&&"Keep background task contents behind other apps");
    DestroyWindow(tray_test_foreground_window);tray_test_foreground_window=NULL;
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    g_desktop_widget_enabled=FALSE;
    WindowProcedure(g_window,WM_CLOSE,0,0);assert(!IsWindowVisible(widget));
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
    puts("Tray and widget: activation, update balloon, opt-in, task and clock, dismiss, restore");return 0;
}
