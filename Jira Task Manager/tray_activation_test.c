#include <windows.h>
#include <assert.h>
static HWND tray_test_window;
static HWND tray_history_shown;
static HWND tray_shell_window,tray_foreground_window;
static HWND tray_window_at_point;
static int tray_test_restores,tray_test_foregrounds,tray_test_menus,tray_test_menu_result;
static BOOL tray_pointer_active;
static BOOL tray_ctrl_down;
static POINT tray_pointer;
static HWND tray_snap_frame;
static RECT tray_widget_at_show;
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
    if(!wcscmp(class_name,L"Tasklet.NotificationHistory")&&command==SW_SHOW)tray_history_shown=window;
    if(!wcscmp(class_name,L"Tasklet.DesktopWidget")){
        if(command==SW_SHOWNOACTIVATE&&!tray_shell_window){
            GetWindowRect(window,&tray_widget_at_show);
            SetWindowPos(window,NULL,30000,30000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
        return ShowWindow(window,command);
    }
    return FALSE;
}
static BOOL WINAPI TrayForeground(HWND window){if(window==tray_test_window)tray_test_foregrounds++;return TRUE;}
static HWND WINAPI TrayWindowFromPoint(POINT point){return tray_window_at_point?tray_window_at_point:WindowFromPoint(point);}
static HWND WINAPI TrayGetShellWindow(void){return tray_shell_window?tray_shell_window:GetShellWindow();}
static HWND WINAPI TrayGetForegroundWindow(void){return tray_shell_window?tray_foreground_window:GetForegroundWindow();}
static BOOL WINAPI TrayMenu(HMENU menu,UINT flags,int x,int y,int reserved,HWND owner,const RECT *rect);
static BOOL TrayNoAccount(void){return FALSE;}
#define ShowWindow TrayShow
#define SetForegroundWindow TrayForeground
#define GetShellWindow TrayGetShellWindow
#define GetForegroundWindow TrayGetForegroundWindow
#define WindowFromPoint TrayWindowFromPoint
#define TrackPopupMenu TrayMenu
#define GetCursorPos TrayCursorPos
#define GetAsyncKeyState TrayAsyncKeyState
#define JiraHasAccount TrayNoAccount
#define UpdateLayeredWindow TrayUpdateLayer
#include "native.c"
#undef ShowWindow
static BOOL WINAPI TrayMenu(HMENU menu,UINT flags,int x,int y,int reserved,HWND owner,const RECT *rect){
    tray_test_menus++;
    if(tray_test_menu_result==WIDGET_MENU_OPEN){
        const UINT actions[]={WIDGET_MENU_OPEN,0,IDM_TRAY_MUTE,WIDGET_MENU_HISTORY,0,
                              WIDGET_MENU_TASK,WIDGET_MENU_THEME,0,WIDGET_MENU_HIDE};
        assert(GetMenuItemCount(menu)==(int)_countof(actions));
        for(int i=0;i<(int)_countof(actions);i++)assert(GetMenuItemID(menu,i)==actions[i]);
        MENUITEMINFOW info={.cbSize=sizeof(info),.fMask=MIIM_DATA|MIIM_ID};
        assert(GetMenuItemInfoW(menu,0,TRUE,&info)&&info.wID==WIDGET_MENU_OPEN);
        PopupItem *item=(PopupItem*)info.dwItemData;
        assert(item&&item->plain&&!wcscmp(item->text,g_russian?L"Открыть Tasklet":L"Open Tasklet"));
    }
    return tray_test_menu_result;
}
static LRESULT CALLBACK TrayTestMainSubclass(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR reference){
    if(message==WM_SIZE||message==WM_SHOWWINDOW||message==WM_TASK_FOLDER_PROBED)
        return WindowProcedure(window,message,wp,lp);
    return DefSubclassProc(window,message,wp,lp);
}
static void assert_bell_position(HWND widget)
{
    RECT bell,menu;
    assert(!GetDlgItem(widget,8)&&IsWindowVisible(GetDlgItem(widget,WIDGET_BELL)));
    assert(GetWindowRect(GetDlgItem(widget,WIDGET_BELL),&bell)&&GetWindowRect(GetDlgItem(widget,WIDGET_MENU),&menu));
    assert(bell.right==menu.left&&menu.top==bell.top&&menu.bottom==bell.bottom);
}
static void open_history_from_menu(HWND widget)
{
    tray_test_menu_result=WIDGET_MENU_HISTORY;
    SendMessageW(GetDlgItem(widget,WIDGET_MENU),BM_CLICK,0,0);
    tray_test_menu_result=0;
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
static void assert_plain_workday_clock(HWND button){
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
    GdiFlush();
    int y=bounds.bottom-WidgetScale(4);
    assert(GetPixel(canvas,bounds.right/4,y)==AccentColor());
    assert(GetPixel(canvas,3*bounds.right/4,y)==(g_dark?RGB(64,79,98):RGB(218,228,241)));
    g_timer_bar_amount=amount;
    SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(button,screen);
}
static void assert_widget_winter_animation(HWND widget,HWND clock){
    if(!CommentAnimationEnabled()){assert(!g_widget_winter_started);return;}
    assert(g_widget_feed_open&&g_widget_winter_started);
    RECT bounds;assert(GetClientRect(clock,&bounds));
    HDC screen=GetDC(clock),canvas=CreateCompatibleDC(screen),plain=CreateCompatibleDC(screen);
    HBITMAP image=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom),baseline=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    assert(canvas&&plain&&image&&baseline);
    HGDIOBJ old_canvas=SelectObject(canvas,image),old_plain=SelectObject(plain,baseline);
    DRAWITEMSTRUCT draw={.CtlID=WIDGET_TIMER,.hwndItem=clock,.hDC=canvas,.rcItem=bounds};
    g_widget_winter_started=GetTickCount64()-360;
    PaintWidgetButton(&draw);
    g_widget_winter_started=0;draw.hDC=plain;
    PaintWidgetButton(&draw);GdiFlush();
    int motion_left=0,motion_right=0,mandarins=0,evergreen=0;
    SelectObject(canvas,g_desktop_widget_font);
    wchar_t time[32];DesktopWidgetClockText(time,_countof(time));
    int half_width=DesktopWidgetTimerTextWidth(canvas,time)/2;
    for(int y=0;y<bounds.bottom;y++)for(int x=0;x<bounds.right;x++){
        COLORREF resting=GetPixel(plain,x,y);
        if(x<bounds.right/2-half_width&&GetRValue(resting)>170&&
           GetRValue(resting)>GetGValue(resting)+40&&GetGValue(resting)>GetBValue(resting)+25)mandarins++;
        if(x>bounds.right/2+half_width&&GetGValue(resting)>GetRValue(resting)+7&&
           GetGValue(resting)>GetBValue(resting)+20&&GetGValue(resting)<172)evergreen++;
        if(GetPixel(canvas,x,y)==resting)continue;
        assert(abs(x-bounds.right/2)>half_width&&"Animated artwork must stay outside the digits");
        assert(x>=WidgetScale(4)&&x<bounds.right-WidgetScale(4)&&
               y>=WidgetScale(3)&&y<bounds.bottom-WidgetScale(3)&&"Animated artwork must stay inside the winter banner");
        if(x<bounds.right/2)motion_left++;
        else motion_right++;
    }
    assert(motion_left>=10&&motion_right>=10&&"Both sides of the banner must still animate");
    assert(mandarins>=25&&evergreen>=25&&"The banner must show mandarins on the left and fir on the right");
    ULONGLONG cycle_start=GetTickCount64()-6200;
    g_widget_winter_started=cycle_start;
    SendMessageW(widget,WM_TIMER,WIDGET_WINTER_TIMER,0);
    assert(g_widget_winter_started==cycle_start&&"Artwork must continue moving as long as the notifications stay open");
    SelectObject(canvas,old_canvas);SelectObject(plain,old_plain);
    DeleteObject(image);DeleteObject(baseline);DeleteDC(canvas);DeleteDC(plain);ReleaseDC(clock,screen);
}

static void assert_dark_widget_winter_banner(HWND clock){
    BOOL dark=g_dark;g_dark=TRUE;
    ULONGLONG started=g_widget_winter_started;
    g_widget_winter_started=0;
    RECT bounds;assert(GetClientRect(clock,&bounds));
    HDC screen=GetDC(clock),canvas=CreateCompatibleDC(screen);
    HBITMAP image=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    HGDIOBJ previous=SelectObject(canvas,image);
    DRAWITEMSTRUCT draw={.CtlID=WIDGET_TIMER,.hwndItem=clock,.hDC=canvas,.rcItem=bounds};
    PaintWidgetButton(&draw);
    COLORREF background=GetPixel(canvas,bounds.right/2,WidgetScale(5));
    assert(GetRValue(background)<65&&GetGValue(background)<75&&GetBValue(background)<95&&"The time must sit on a dark backdrop");
    int ice=0,party=0,snow=0,clock_ink=0;
    int drink_left=bounds.right,drink_right=0;
    for(int y=WidgetScale(5);y<bounds.bottom-WidgetScale(5);y++)for(int x=0;x<bounds.right;x++){
        COLORREF pixel=GetPixel(canvas,x,y);
        int r=GetRValue(pixel),g=GetGValue(pixel),b=GetBValue(pixel);
        if(x<bounds.right/4&&b>r+45&&g>r+24)ice++;
        if(x<bounds.right/4&&y>(bounds.bottom-WidgetScale(5))*3/4&&r>147&&g>160&&b>180)snow++;
        if(x>bounds.right*3/4&&b>g+40&&r>g+25)party++;
        if(x>bounds.right/2+WidgetScale(38)&&r>g+55&&r>b+15){drink_left=min(drink_left,x);drink_right=max(drink_right,x);}
        if(x>bounds.right/3&&x<bounds.right*2/3&&r>160&&g>160&&b>160)clock_ink++;
    }
    assert(drink_right-drink_left<WidgetScale(20)&&"The right wing shows ribbons without the cocktail artwork");
    assert(ice>=20&&party>=15&&snow>=12&&clock_ink>=20&&"The dark banner has a snowy fir, neon and readable clock digits");
    HDC animated=CreateCompatibleDC(screen);
    HBITMAP frame=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    HGDIOBJ frame_previous=SelectObject(animated,frame);
    g_widget_winter_started=GetTickCount64()-2400;
    draw.hDC=animated;PaintWidgetButton(&draw);
    int falling_snow=0,ribbon_glint=0;
    for(int y=0;y<bounds.bottom;y++)for(int x=0;x<bounds.right;x++){
        if(GetPixel(canvas,x,y)==GetPixel(animated,x,y))continue;
        assert(abs(x-bounds.right/2)>WidgetScale(35)&&"Dark artwork moves away from the clock");
        assert(x>=WidgetScale(4)&&x<bounds.right-WidgetScale(4)&&y>=WidgetScale(3)&&y<bounds.bottom-WidgetScale(3)&&
            "Snow and glints stay within the banner");
        if(x<bounds.right/2)falling_snow++;else ribbon_glint++;
    }
    assert(falling_snow>=16&&ribbon_glint>=16&&"Both the falling snow and the sweep of light are visible");
    SelectObject(animated,frame_previous);DeleteObject(frame);DeleteDC(animated);
    SelectObject(canvas,previous);DeleteObject(image);DeleteDC(canvas);ReleaseDC(clock,screen);
    g_dark=dark;g_widget_winter_started=started;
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
    BYTE corner_alpha[6][6];
    if(g_widget_system_corners){
        assert(bitmap->pixels[0]==0&&bitmap->pixels[(stretched_height-1)*bitmap->width]==0);
        assert((bitmap->pixels[WidgetScale(4)]>>24)==255&&"Use the same small radius as the live widget");
        BOOL smooth=FALSE;
        for(int y=0;y<6;y++)for(int x=0;x<6;x++){
            BYTE top=(BYTE)(bitmap->pixels[(size_t)y*bitmap->width+x]>>24);
            BYTE bottom=(BYTE)(bitmap->pixels[(size_t)(stretched_height-1-y)*bitmap->width+x]>>24);
            assert(top==bottom&&"The layered frame must round all four corners like the live widget");
            if(bottom>0&&bottom<255)smooth=TRUE;
            corner_alpha[y][x]=bottom;
        }
        assert(smooth&&"Rounding must retain partially covered pixels");
    }else assert((bitmap->pixels[0]>>24)==255&&bitmap->pixels[(stretched_height-1)*bitmap->width]==0);
    BYTE alpha;DWORD flags;
    assert(GetLayeredWindowAttributes(widget,NULL,&alpha,&flags)&&alpha==0&&(flags&LWA_ALPHA));
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS+WIDGET_SQUASH_MS/2);
    assert(GetWindowRect(tray_snap_frame,&settling)&&settling.top==work.top);
    int squashed_height=settling.bottom-settling.top;
    assert(squashed_height<original.bottom-original.top&&settling.left==original.left);
    if(g_widget_system_corners)for(int y=0;y<6;y++)for(int x=0;x<6;x++)
        assert(corner_alpha[y][x]==(BYTE)(bitmap->pixels[(size_t)(squashed_height-1-y)*bitmap->width+x]>>24)&&
            "Changing the frame height must not stretch the corner radius");
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_SETTLE_MS);
    assert(!FindWindowW(L"Tasklet.WidgetSnapSnow",NULL)&&"Snap must end without a particle window");
    assert(!g_widget_motion.settling&&!g_widget_motion.timer&&!IsWindow(tray_snap_frame));
    assert(GetLayeredWindowAttributes(widget,NULL,&alpha,&flags)&&alpha==255);
    assert(GetWindowRect(widget,&released)&&released.top==work.top);
    assert(released.bottom-released.top==original.bottom-original.top);
    wchar_t saved[64];
    GetPrivateProfileStringW(L"DesktopWidget",L"Position",L"",saved,_countof(saved),g_settings_path);
    assert(wcsrchr(saved,L',')&&_wtoi(wcsrchr(saved,L',')+1)==3&&WidgetRestoreEdge(3)==WIDGET_TOP);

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
static void click_widget_bell(HWND widget){
    SendMessageW(GetDlgItem(widget,WIDGET_BELL),BM_CLICK,0,0);
    AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS);
}

static void assert_widget_corner_snap(HWND widget)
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
    int half_width=(original.right-original.left)/2,offset_y=WidgetScale(12);
    POINT start={original.left+half_width,original.top+offset_y};
    send_widget_pointer(widget,WM_LBUTTONDOWN,start);
    g_widget_motion.animate=TRUE;
    POINT near_corner={original.left+half_width,work.top+offset_y+WidgetScale(5)};
    send_widget_pointer(widget,WM_MOUSEMOVE,near_corner);
    assert(g_widget_motion.preview==WIDGET_TOP);
    near_corner.x=work.right-(original.right-start.x)-WidgetScale(5);
    send_widget_pointer(widget,WM_MOUSEMOVE,near_corner);
    RECT frame;
    assert(GetWindowRect(widget,&frame)&&frame.right==work.right&&frame.top==work.top);
    assert(g_widget_motion.preview==(WIDGET_RIGHT|WIDGET_TOP));

    POINT corner={work.right-2,work.top+1};
    send_widget_pointer(widget,WM_MOUSEMOVE,corner);
    send_widget_pointer(widget,WM_LBUTTONUP,corner);
    assert(g_widget_edge==(WIDGET_RIGHT|WIDGET_TOP)&&g_widget_motion.settling);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_CONTACT_MS+WIDGET_STRETCH_MS/2);
    assert(GetWindowRect(tray_snap_frame,&frame)&&frame.right==work.right&&frame.top==work.top);
    AdvanceWidgetMotion(widget,g_widget_motion.release_started+WIDGET_SETTLE_MS);
    assert(GetWindowRect(widget,&frame)&&frame.right==work.right&&frame.top==work.top);
    click_widget_bell(widget);
    assert(g_widget_feed_open&&GetWindowRect(widget,&frame)&&frame.right==work.right&&frame.top==work.top);
    click_widget_bell(widget);
    assert(!g_widget_feed_open&&GetWindowRect(widget,&frame)&&frame.right==work.right&&frame.top==work.top);
}

static void drain_widget_folder_probe(void)
{
    ULONGLONG until=GetTickCount64()+4000;
    while(g_task_folder_probe_pending&&GetTickCount64()<until){
        MSG message;
        if(PeekMessageW(&message,g_window,WM_TASK_FOLDER_PROBED,WM_TASK_FOLDER_PROBED,PM_REMOVE))DispatchMessageW(&message);
        else Sleep(5);
    }
    assert(!g_task_folder_probe_pending);
}

static void check_widget_reviews(HWND widget){
    TaskItem *saved=g_tasks;int count=g_task_count,old_status_count=g_status_count;
    int review=old_status_count;assert(review+2<_countof(g_status_names));
    wcscpy_s(g_status_names[review],128,L"In Review");wcscpy_s(g_status_names[review+1],128,L"Review");
    int upload=review+2;
    wcscpy_s(g_status_names[upload],128,L"Upload project");
    g_status_count=upload+1;
    TaskItem items[]={
        {.key=L"A-1",.summary=L"First review",.assigned_to_me=TRUE,.status=review},
        {.key=L"A-2",.summary=L"Outgoing review",.reported_by_me=TRUE,.status=review},
        {.key=L"A-3",.summary=L"Current",.assigned_to_me=TRUE,.active=TRUE},
        {.key=L"A-4",.summary=L"Second review",.assigned_to_me=TRUE,.status=review+1},
        {.key=L"A-5",.summary=L"Third",.assigned_to_me=TRUE,.status=review},
        {.key=L"A-6",.summary=L"Fourth",.assigned_to_me=TRUE,.status=review},
        {.key=L"A-7",.summary=L"Fifth",.assigned_to_me=TRUE,.status=review},
        {.key=L"A-8",.summary=L"Sixth",.assigned_to_me=TRUE,.status=review}
    };
    g_tasks=items;g_task_count=4;RefreshDesktopWidgetTask();
    assert(WidgetTaskRows()==3&&DesktopWidgetActiveTask()==items+2);
    HWND first=GetDlgItem(widget,WIDGET_TASK),second=GetDlgItem(widget,WIDGET_TASK+1);
    HWND third=GetDlgItem(widget,WIDGET_TASK+2),bar=GetDlgItem(widget,WIDGET_TASK_SCROLL);
    wchar_t text[150];
    GetWindowTextW(first,text,150);assert(wcsstr(text,L"A-3")&&wcsstr(text,L"In Progress"));
    GetWindowTextW(second,text,150);assert(wcsstr(text,L"A-1")&&wcsstr(text,L"In Review"));
    GetWindowTextW(third,text,150);assert(wcsstr(text,L"A-4")&&wcsstr(text,L"In Review"));
    RECT a,b,c,area;
    GetClientRect(widget,&area);assert(area.bottom==DesktopWidgetHeight(3,g_widget_feed_open));
    GetWindowRect(first,&a);GetWindowRect(second,&b);GetWindowRect(third,&c);
    assert(a.bottom==b.top&&b.bottom==c.top&&!IsWindowVisible(bar));
    if(g_widget_feed_open){
        RECT feed;GetWindowRect(GetDlgItem(widget,WIDGET_FEED),&feed);
        if(g_widget_edge&WIDGET_BOTTOM)assert(feed.bottom<=a.top);else assert(c.bottom<=feed.top);
        WidgetEdge original=g_widget_edge;g_widget_edge=WIDGET_BOTTOM;LayoutDesktopWidget(widget);
        GetWindowRect(first,&a);GetWindowRect(second,&b);GetWindowRect(third,&c);
        GetWindowRect(GetDlgItem(widget,WIDGET_FEED),&feed);
        RECT timer;GetWindowRect(GetDlgItem(widget,WIDGET_TIMER),&timer);
        assert(feed.bottom<=a.top&&a.bottom==b.top&&b.bottom==c.top&&c.bottom<=timer.top);
        g_widget_edge=original;LayoutDesktopWidget(widget);
    }
    NMTTDISPINFOW tip={.hdr={.hwndFrom=g_widget_tooltip,.idFrom=(UINT_PTR)third,.code=TTN_GETDISPINFOW}};
    SendMessageW(widget,WM_NOTIFY,0,(LPARAM)&tip);assert(wcsstr(tip.lpszText,L"Second review"));
    g_task_count=_countof(items);RefreshDesktopWidgetTask();
    assert(WidgetTaskRows()==5&&IsWindowVisible(bar));
    SendMessageW(second,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    assert(g_widget_tasks.offset==1&&wcsstr(DesktopWidgetTaskLabel(0),L"A-3")&&wcsstr(DesktopWidgetTaskLabel(1),L"A-4"));
    SendMessageW(widget,WM_VSCROLL,SB_BOTTOM,(LPARAM)bar);
    assert(wcsstr(DesktopWidgetTaskLabel(4),L"A-8")&&wcsstr(DesktopWidgetTaskLabel(0),L"A-3"));
    items[7].status=items[1].status=upload;
    RefreshDesktopWidgetTask();
    assert(!g_widget_tasks.offset&&g_widget_tasks.uploads==1&&g_widget_tasks.total==7);
    assert(wcsstr(DesktopWidgetTaskLabel(0),L"In Progress"));
    GetWindowTextW(second,text,150);assert(wcsstr(text,L"A-8")&&wcsstr(text,L"Upload project"));
    assert(wcsstr(DesktopWidgetTaskLabel(2),L"In Review"));
    items[3].status=upload;RefreshDesktopWidgetTask();
    assert(g_widget_tasks.uploads==2&&wcsstr(DesktopWidgetTaskLabel(1),L"A-4")&&wcsstr(DesktopWidgetTaskLabel(2),L"A-8"));
    items[2].assigned_to_me=FALSE;g_task_count=4;RefreshDesktopWidgetTask();
    assert(!DesktopWidgetActiveTask()&&wcsstr(DesktopWidgetTaskLabel(0),L"Upload project"));
    assert(wcsstr(DesktopWidgetTaskLabel(1),L"In Review"));
    items[3].status=review+1;RefreshDesktopWidgetTask();
    assert(WidgetTaskRows()==2&&!DesktopWidgetActiveTask()&&!IsWindowVisible(third)&&!IsWindowVisible(bar));
    assert(wcsstr(DesktopWidgetTaskLabel(0),L"A-1")&&wcsstr(DesktopWidgetTaskLabel(1),L"A-4"));
    g_widget_hide_task=TRUE;RefreshDesktopWidgetTask();assert(!IsWindowVisible(first)&&!IsWindowVisible(second));
    g_widget_hide_task=FALSE;g_tasks=saved;g_task_count=count;g_status_count=old_status_count;
    RefreshDesktopWidgetTask();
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
    assert_bell_position(widget);
    RefreshDesktopWidgetTask();
    assert(!g_widget_feed_open&&IsWindowVisible(GetDlgItem(widget,WIDGET_TASK)));
    check_widget_reviews(widget);
    int elapsed_before_hide=g_workday_elapsed_seconds;
    tray_test_menu_result=WIDGET_MENU_TASK;
    SendMessageW(GetDlgItem(widget,WIDGET_MENU),BM_CLICK,0,0);
    assert(!IsWindowVisible(GetDlgItem(widget,WIDGET_TASK))&&DesktopWidgetActiveTask()==&tasks[1]);
    tray_test_menu_result=WIDGET_MENU_OPEN;
    SendMessageW(GetDlgItem(widget,WIDGET_MENU),BM_CLICK,0,0);
    assert(!IsIconic(g_window)&&IsWindowVisible(g_window)&&IsWindowVisible(widget));
    ShowWindow(g_window,SW_SHOWMINNOACTIVE);
    tray_test_menu_result=WIDGET_MENU_TASK;
    SendMessageW(GetDlgItem(widget,WIDGET_MENU),BM_CLICK,0,0);
    assert(IsWindowVisible(GetDlgItem(widget,WIDGET_TASK))&&elapsed_before_hide==g_workday_elapsed_seconds);
    tray_test_menu_result=0;
    SendMessageW(GetDlgItem(widget,WIDGET_TASK),BM_CLICK,0,0);
    assert(!IsIconic(g_window)&&IsWindowVisible(g_window)&&IsWindowVisible(widget));
    ShowWindow(g_window,SW_SHOWMINNOACTIVE);
    ActivityEntry seed={.kind=ACTIVITY_TASK,.detected=CurrentFileTime(),.unread=TRUE,.key=L"DEMO-104"};
    assert(ActivityInsert(&g_activity_feed,&seed));
    RECT collapsed;assert(GetWindowRect(widget,&collapsed));
    RefreshDesktopWidgetFeed();
    assert(g_widget_feed_open&&"The first unread event opens the feed without a bell click");
    if(CommentAnimationEnabled()){
        RECT first;assert(GetWindowRect(widget,&first)&&EqualRect(&collapsed,&first)&&"Opening the feed must animate from the compact frame");
        ULONGLONG winter_phase=g_widget_winter_started;
        assert(winter_phase&&g_widget_feed_motion.winter_opacity==0);
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS/2);
        RECT intermediate;assert(GetWindowRect(widget,&intermediate));
        assert(intermediate.bottom-intermediate.top>collapsed.bottom-collapsed.top&&
            intermediate.bottom-intermediate.top<DesktopWidgetHeight(TRUE,TRUE));
        assert(g_widget_feed_motion.winter_opacity>0&&g_widget_feed_motion.winter_opacity<255&&g_widget_winter_started==winter_phase);
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS);
        assert(g_widget_winter_started==winter_phase&&"Finishing the expansion must not restart the decorations");
        SendMessageW(bell,BM_CLICK,0,0);
        assert(g_widget_feed_motion.winter_opacity==255&&g_widget_winter_started==winter_phase);
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS/2);
        BYTE fading=g_widget_feed_motion.winter_opacity;
        assert(fading>0&&fading<255&&g_widget_winter_started==winter_phase);
        SendMessageW(bell,BM_CLICK,0,0);
        assert(g_widget_feed_motion.winter_opacity==fading&&g_widget_winter_started==winter_phase&&
            "Reversing the transition must start at the last displayed opacity");
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS/2);
        assert(g_widget_feed_motion.winter_opacity>fading&&g_widget_winter_started==winter_phase);
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS);
        click_widget_bell(widget);
        assert(!g_widget_feed_open&&!g_widget_winter_started);
        click_widget_bell(widget);
    }
    RECT active_client;
    assert(GetClientRect(widget,&active_client));
    assert(active_client.right>=WidgetScale(WIDGET_FEED_WIDTH)&&active_client.bottom==DesktopWidgetHeight(TRUE,TRUE));
    assert(active_client.bottom>DesktopWidgetTimerRect(widget).bottom+WidgetScale(20)&&
        "Active tasks must have their own row below the workday timer");
    HWND task=GetDlgItem(widget,WIDGET_TASK),more=GetDlgItem(widget,WIDGET_MENU);
    RECT buttons[3];
    assert(!GetDlgItem(widget,1)&&"The former badge control must be removed");
    assert(GetWindowRect(GetDlgItem(widget,WIDGET_TIMER),buttons)&&
        GetWindowRect(bell,buttons+1)&&GetWindowRect(more,buttons+2));
    for(int i=1;i<_countof(buttons);i++)assert(buttons[i-1].right==buttons[i].left);
    assert(task&&IsWindowVisible(task));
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
    g_activity_feed.entries[0]=fixture;
    RefreshDesktopWidgetFeed();
    HWND feed=GetDlgItem(widget,WIDGET_FEED);
    RECT feed_bounds;
    assert(IsWindowVisible(feed)&&GetWindowRect(feed,&feed_bounds));
    MapWindowPoints(NULL,widget,(POINT*)&feed_bounds,2);
    assert(task_bounds.bottom<=feed_bounds.top&&"In Progress must be above the notifications");
    check_widget_reviews(widget);
    HWND folder_warning=GetDlgItem(widget,WIDGET_FOLDER_WARNING);
    assert(folder_warning&&"The widget needs a distinct summary for unavailable folders");
    assert(!IsWindowVisible(folder_warning));
    wchar_t temporary[MAX_PATH],folder[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,temporary)&&GetTempFileNameW(temporary,L"wfd",0,folder));
    assert(DeleteFileW(folder)&&CreateDirectoryW(folder,NULL));
    tasks[1].folder_loaded=TRUE;tasks[1].folder_path=DuplicateWide(folder);assert(tasks[1].folder_path);
    assert(!TaskFolderListVisible());
    CheckVisibleTaskFolders();assert(g_task_folder_probe_pending);drain_widget_folder_probe();
    assert(tasks[1].folder_watch&&!tasks[1].folder_unavailable);
    assert(RemoveDirectoryW(folder)&&WaitForSingleObject(tasks[1].folder_watch,2000)==WAIT_OBJECT_0);
    TickTaskFolderWatches();assert(g_task_folder_probe_pending);drain_widget_folder_probe();
    assert(tasks[1].folder_unavailable&&IsWindowVisible(folder_warning));
    GetWindowTextW(folder_warning,label,_countof(label));assert(wcsstr(label,L"DEMO-104"));
    RECT warning_bounds;
    GetWindowRect(folder_warning,&warning_bounds);GetWindowRect(feed,&feed_bounds);
    assert(warning_bounds.bottom<=feed_bounds.top);
    wchar_t other_folder[TASK_FOLDER_PATH_CAP];
    assert(!wcscpy_s(other_folder,_countof(other_folder),folder));
    for(int segment=0;segment<10;segment++)
        assert(!wcscat_s(other_folder,_countof(other_folder),L"\\another-project-folder-with-a-long-name"));
    assert(wcslen(other_folder)>MAX_PATH);
    tasks[0].folder_path=DuplicateWide(other_folder);assert(tasks[0].folder_path);
    tasks[0].folder_checked_at=GetTickCount64();
    assert(SetTaskFolderAccess(&tasks[0],ERROR_PATH_NOT_FOUND));RefreshDesktopWidgetFolderWarning();
    GetWindowTextW(folder_warning,label,_countof(label));assert(wcsstr(label,L" · 2"));
    assert(g_activity_feed.count==1&&ActivityUnread(&g_activity_feed)==1&&SendMessageW(WidgetFeedList(feed),LB_GETCOUNT,0,0)==1);
    SendMessageW(folder_warning,BM_CLICK,0,0);
    HWND details=FindWindowW(widget_folder_details_class,APP_TITLE L" · Привязки папок");
    assert(details&&"The folder summary should open a list of the unavailable shortcuts");
    HWND folders=FindWindowExW(details,NULL,WC_LISTVIEWW,NULL),full_path=GetDlgItem(details,WIDGET_DETAILS_PATH);
    assert(folders&&full_path&&ListView_GetItemCount(folders)==2);
    assert(GetWindowLongPtrW(full_path,GWL_STYLE)&ES_READONLY);
    LayoutWidgetFolderDetails(details);
    HWND folder_header=ListView_GetHeader(folders);
    assert(SetWindowPos(folder_header,NULL,0,0,500,24,SWP_NOZORDER|SWP_NOACTIVATE));
    RECT header_bounds;assert(GetClientRect(folder_header,&header_bounds)&&!IsRectEmpty(&header_bounds));
    HDC header_screen=GetDC(folder_header),header_canvas=CreateCompatibleDC(header_screen);
    HBITMAP header_bitmap=CreateCompatibleBitmap(header_screen,header_bounds.right,header_bounds.bottom);
    assert(header_screen&&header_canvas&&header_bitmap);
    HGDIOBJ header_previous=SelectObject(header_canvas,header_bitmap);
    SendMessageW(folder_header,WM_PRINTCLIENT,(WPARAM)header_canvas,PRF_CLIENT);
    BOOL header_text=FALSE;
    COLORREF header_background=WindowColor();
    for(int y=1;y<header_bounds.bottom-1&&!header_text;y++)for(int x=1;x<min(80,header_bounds.right-1);x++){
        COLORREF sample=GetPixel(header_canvas,x,y);
        if(abs((int)GetRValue(sample)-GetRValue(header_background))>70){header_text=TRUE;break;}
    }
    SelectObject(header_canvas,header_previous);DeleteObject(header_bitmap);DeleteDC(header_canvas);ReleaseDC(folder_header,header_screen);
    assert(header_text&&"The folder list column headings must be visibly painted");
    wchar_t text[TASK_FOLDER_PATH_CAP];
    ListView_GetItemText(folders,0,FOLDER_ISSUE,text,_countof(text));assert(!wcscmp(text,L"DEMO-17"));
    ListView_GetItemText(folders,0,FOLDER_SUMMARY,text,_countof(text));assert(!wcscmp(text,tasks[0].summary));
    GetWindowTextW(full_path,text,_countof(text));assert(!wcscmp(text,other_folder));
    HWND explanation=GetDlgItem(details,WIDGET_DETAILS_HELP);
    GetWindowTextW(explanation,text,_countof(text));assert(wcsstr(text,L"Папка не найдена"));
    assert(GetWindowLongPtrW(explanation,GWL_STYLE)&WS_VISIBLE);
    RECT path_bounds,help_bounds;GetWindowRect(full_path,&path_bounds);GetWindowRect(explanation,&help_bounds);
    assert(path_bounds.bottom<=help_bounds.top);
    int first_index=0;
    assert(!SetTaskFolderAccess(&tasks[0],ERROR_ACCESS_DENIED));
    UpdateFolderBindingStatuses(&first_index,1,FALSE);
    GetWindowTextW(explanation,text,_countof(text));assert(wcsstr(text,L"Windows отказала в доступе"));
    ListView_SetItemState(folders,1,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    GetWindowTextW(full_path,text,_countof(text));assert(!wcscmp(text,folder));
    free(tasks[0].folder_path);tasks[0].folder_path=NULL;assert(SetTaskFolderAccess(&tasks[0],ERROR_SUCCESS));
    RequestFolderBindingRefresh();
    RefreshDesktopWidgetFolderWarning();
    assert(ListView_GetItemCount(folders)==1);
    GetWindowTextW(full_path,text,_countof(text));assert(!wcscmp(text,folder));
    assert(CreateDirectoryW(folder,NULL)&&WaitForSingleObject(tasks[1].folder_watch,2000)==WAIT_OBJECT_0);
    TickTaskFolderWatches();assert(g_task_folder_probe_pending);drain_widget_folder_probe();
    assert(!tasks[1].folder_unavailable&&!IsWindowVisible(folder_warning));
    assert(ListView_GetItemCount(folders)==0&&GetWindowTextLengthW(full_path)==0);
    DestroyWindow(details);
    CloseTaskFolderWatch(&tasks[1]);free(tasks[1].folder_path);tasks[1].folder_path=NULL;
    assert(RemoveDirectoryW(folder));
    g_activity_feed.entries[0]=seed;
    RefreshDesktopWidgetFeed();
    HWND clock=GetDlgItem(widget,WIDGET_TIMER);
    assert(clock&&"The widget clock must be an interactive control");
    GetWindowTextW(clock,label,_countof(label));
    assert(wcschr(label,L':')&&!wcsstr(label,L"мин")&&"The widget defaults to digital time");
    g_workday_elapsed_seconds=4*3600+15*60+32;
    UpdateDesktopWidgetTime();GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,L"04:15:32"));
    assert_plain_workday_clock(clock);
    assert_widget_winter_animation(widget,clock);
    assert_dark_widget_winter_banner(clock);
    assert(wcsstr(DesktopWidgetTimerTooltip(),L"Рабочий день")&&!wcsstr(DesktopWidgetTimerTooltip(),L"Ctrl"));
    if(g_widget_system_corners){
        HRGN clip=CreateRectRgn(0,0,0,0);assert(clip&&GetWindowRgn(widget,clip)==ERROR);
        DeleteObject(clip);
    }
    if(CommentAnimationEnabled()){
        assert(g_widget_fade_started);
        g_widget_fade_started=GetTickCount64()-WIDGET_FADE_MS;
        SendMessageW(widget,WM_TIMER,WIDGET_FADE_TIMER,0);
        BYTE alpha;assert(!g_widget_fade_started&&GetLayeredWindowAttributes(widget,NULL,&alpha,NULL)&&alpha==255);
    }
    g_workday_started=CurrentFileTime()-g_workday_elapsed_seconds*10000000ULL;
    RECT mode_timer=DesktopWidgetTimerRect(widget);
    assert(EqualRect(&timer,&mode_timer)&&"Timer modes must keep the same space above an active task");
    RECT clock_screen;assert(GetWindowRect(clock,&clock_screen));
    POINT clock_point={clock_screen.left+7,clock_screen.top+7};
    send_widget_pointer(clock,WM_MOUSEMOVE,clock_point);
    assert(!g_timer_countdown);
    send_widget_pointer(clock,WM_LBUTTONDOWN,clock_point);
    send_widget_pointer(clock,WM_LBUTTONUP,clock_point);
    GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,g_timer_numbers)&&g_timer_countdown&&!g_bar_time);
    assert(GetPrivateProfileIntW(L"Timer",L"Countdown",0,g_settings_path)==1);
    SendMessageW(clock,WM_MOUSELEAVE,0,0);
    assert(g_timer_countdown&&"Countdown must stay active when the cursor leaves");
    g_workday_elapsed_seconds=9*3600+5;
    UpdateDesktopWidgetTime();GetWindowTextW(clock,label,_countof(label));
    assert(!wcscmp(label,L"00:00:00"));
    WindowProcedure(g_window,WM_COMMAND,MAKEWPARAM(IDC_TIMER,BN_CLICKED),(LPARAM)g_timer);
    GetWindowTextW(clock,label,_countof(label));assert(!g_timer_countdown&&!wcscmp(label,g_timer_numbers));
    assert(GetPrivateProfileIntW(L"Timer",L"Countdown",1,g_settings_path)==0);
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
    RefreshDesktopWidgetTask();
    assert(!IsWindowVisible(task));
    click_widget_bell(widget);
    GetClientRect(widget,&compact);
    assert(!g_widget_winter_started);
    assert(compact.bottom==WidgetScale(WIDGET_TOP_HEIGHT)&&compact.right==expanded.right);
    g_bar_time=TRUE;
    UpdateDesktopWidgetTime();
    RECT mode_bounds;GetClientRect(widget,&mode_bounds);
    GetWindowTextW(clock,label,_countof(label));assert(wcschr(label,L'%')&&EqualRect(&mode_bounds,&compact));
    g_bar_time=FALSE;
    int saved_progress=g_timer_bar_amount;
    g_timer_bar_amount=620;
    assert_widget_magnet(widget);
    assert_widget_side_snap(widget,WIDGET_LEFT);
    assert_widget_side_snap(widget,WIDGET_RIGHT);
    assert_widget_corner_snap(widget);
    g_timer_bar_amount=saved_progress;

    const RECT work={-1280,-100,0,900};
    const RECT edge_samples[]={{-1275,100,-1085,138},{-193,100,-3,138},
        {-700,-97,-510,-59},{-700,705,-510,896}};
    for(int i=0;i<_countof(edge_samples);i++){
        WidgetEdge edge=(WidgetEdge)(WIDGET_LEFT<<i);
        const RECT sample=edge_samples[i];
        assert(WidgetMagnetEdge(work,sample,WIDGET_FLOATING,10,10)==edge);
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
    assert(WidgetMagnetEdge(work,(RECT){-700,220,-510,258},WIDGET_FLOATING,10,10)==WIDGET_FLOATING);
    assert(WidgetRestoreEdge(1)==WIDGET_LEFT&&WidgetRestoreEdge(2)==WIDGET_RIGHT&&WidgetRestoreEdge(4)==WIDGET_BOTTOM);
    for(WidgetEdge horizontal=WIDGET_LEFT;horizontal<=WIDGET_RIGHT;horizontal<<=1)
        for(WidgetEdge vertical=WIDGET_TOP;vertical<=WIDGET_BOTTOM;vertical<<=1){
            WidgetEdge corner=horizontal|vertical;
            RECT pinned=WidgetPlacement(work,(POINT){-700,220},190,38,corner);
            assert(WidgetEdgesWithin(work,pinned,corner,0)==corner);
            assert(WidgetRestoreEdge(WidgetSavedEdge(corner))==corner);
            RECT near_corner=pinned;
            OffsetRect(&near_corner,horizontal==WIDGET_LEFT?5:-5,vertical==WIDGET_TOP?5:-5);
            assert(WidgetMagnetEdge(work,near_corner,horizontal,24,36)==corner);
            RECT preview=WidgetMagnetPreview(work,near_corner,corner,24,10);
            assert(EqualRect(&pinned,&preview));
            OffsetRect(&near_corner,horizontal==WIDGET_LEFT?40:-40,0);
            assert(WidgetMagnetEdge(work,near_corner,corner,24,36)==vertical);
        }
    g_widget_edge=WIDGET_BOTTOM;
    PositionDesktopWidget(widget,MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST),96,NULL);
    GetWindowRect(widget,&before);
    SendMessageW(bell,BM_CLICK,0,0);
    if(CommentAnimationEnabled()){
        const UINT controls[]={WIDGET_TASK,WIDGET_FEED,WIDGET_READ_ALL};
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+9);
        assert_bell_position(widget);
        RECT clock_frame;
        assert(GetWindowRect(clock,&clock_frame));
        for(int i=0;i<_countof(controls);i++){
            HWND control=GetDlgItem(widget,controls[i]);
            RECT content;
            if(IsWindowVisible(control)&&GetWindowRect(control,&content))
                assert(content.bottom<=clock_frame.top&&"During expansion the feed must not cover the bottom timer bar");
        }
        AdvanceWidgetFeedMotion(widget,g_widget_feed_motion.started+WIDGET_FEED_ANIMATION_MS);
    }
    assert(g_widget_feed_open&&GetWindowRect(widget,&after)&&after.bottom==before.bottom&&after.top<before.top);
    RECT header=DesktopWidgetTimerRect(widget);
    assert(header.top>WidgetScale(WIDGET_FEED_HEADER));
    click_widget_bell(widget);
    RefreshDesktopWidgetFeed();
    assert(!g_widget_feed_open&&g_widget_activity_count==1);
    assert(ActivityInsert(&g_activity_feed,&fixture));
    RefreshDesktopWidgetFeed();
    CompleteWidgetFeedMotion(widget);
    assert(g_widget_feed_open&&g_widget_activity_count==2&&IsWindowVisible(feed));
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

    tray_test_menu_result=WIDGET_MENU_OPEN;
    SendMessageW(more,BM_CLICK,0,0);
    assert(!IsIconic(g_window)&&IsWindowVisible(widget));
    WindowProcedure(g_window,WM_CLOSE,0,0);
    assert(!IsWindowVisible(g_window)&&IsWindowVisible(widget));
    WindowProcedure(g_window,WM_TRAYICON,1,WM_LBUTTONUP);
    assert(IsWindowVisible(g_window)&&IsWindowVisible(widget));
    tray_test_menu_result=IDM_TRAY_MUTE;SendMessageW(more,BM_CLICK,0,0);
    CompleteWidgetFeedMotion(widget);
    assert(g_notifications_muted&&!g_widget_feed_open&&GetPrivateProfileIntW(L"Notifications",L"Muted",0,g_settings_path));
    RefreshDesktopWidgetFeed();
    assert(!g_widget_feed_open&&!IsWindowVisible(feed));
    click_widget_bell(widget);
    assert(!g_notifications_muted&&g_widget_feed_open&&ActivityUnread(&g_activity_feed)==2);
    tray_test_menu_result=WIDGET_MENU_HIDE;SendMessageW(more,BM_CLICK,0,0);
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
static void desktop_widget_show_desktop_contract(void){
    g_desktop_widget_enabled=TRUE;
    ShowDesktopWidget();
    HWND widget=g_desktop_widget;
    assert(widget&&g_widget_desktop_hook);
    tray_shell_window=CreateWindowW(L"STATIC",L"",WS_POPUP,30000,30000,100,100,NULL,NULL,g_instance,NULL);
    assert(tray_shell_window);
    tray_foreground_window=tray_shell_window;
    RECT before,after;
    assert(GetWindowRect(widget,&before));

    ShowWindow(widget,SW_SHOWMINNOACTIVE);
    assert(IsIconic(widget));
    DesktopWidgetForegroundChanged(g_widget_desktop_hook,EVENT_SYSTEM_FOREGROUND,tray_shell_window,OBJID_WINDOW,0,0,0);
    ULONGLONG deadline=GetTickCount64()+1000;
    while(IsIconic(widget)&&GetTickCount64()<deadline){
        MSG message;
        while(PeekMessageW(&message,widget,WM_TIMER,WM_TIMER,PM_REMOVE))DispatchMessageW(&message);
        Sleep(10);
    }
    assert(!IsIconic(widget)&&IsWindowVisible(widget)&&"Show Desktop must restore the widget");
    assert(GetWindowRect(widget,&after)&&EqualRect(&before,&after)&&"Restore must keep the widget in place");

    SetWindowPos(widget,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    ShowWindow(widget,SW_HIDE);
    tray_foreground_window=g_window;
    SendMessageW(widget,WM_TIMER,WIDGET_DESKTOP_TIMER,0);
    assert(!IsWindowVisible(widget)&&"Keep focus changes to regular windows out of desktop recovery");
    tray_foreground_window=tray_shell_window;
    SendMessageW(widget,WM_TIMER,WIDGET_DESKTOP_TIMER,0);
    assert(IsWindowVisible(widget)&&(GetWindowLongPtrW(widget,GWL_EXSTYLE)&WS_EX_TOPMOST));

    SendMessageW(widget,WM_CLOSE,0,0);
    SendMessageW(widget,WM_TIMER,WIDGET_DESKTOP_TIMER,0);
    assert(!IsWindowVisible(widget)&&"Show Desktop must respect manual dismissal");
    DestroyWindow(widget);
    DestroyWindow(tray_shell_window);
    tray_shell_window=tray_foreground_window=NULL;
}
static void wait_for_widget_recovery(HWND widget){
    ULONGLONG deadline=GetTickCount64()+1000;
    while((!IsWindowVisible(widget)||IsIconic(widget))&&GetTickCount64()<deadline){
        MSG message;
        while(PeekMessageW(&message,widget,WM_TIMER,WM_TIMER,PM_REMOVE))DispatchMessageW(&message);
        Sleep(10);
    }
}
static void desktop_widget_visibility_contract(void){
    wchar_t temporary[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,temporary)&&GetTempFileNameW(temporary,L"wlg",0,g_lifecycle.log_path));
    g_lifecycle.started=TRUE;
    g_widget_dismissed=FALSE;g_desktop_widget_enabled=TRUE;
    ShowDesktopWidget();
    HWND widget=g_desktop_widget;
    assert(widget&&IsWindowVisible(widget));
    tray_shell_window=CreateWindowW(L"STATIC",L"",WS_POPUP,30000,30000,100,100,NULL,NULL,g_instance,NULL);
    assert(tray_shell_window);
    tray_foreground_window=g_window;
    RECT before,after;
    int main_foregrounds=tray_test_foregrounds;
    assert(GetWindowRect(widget,&before));
    ShowWindow(widget,SW_HIDE);
    wait_for_widget_recovery(widget);
    assert(IsWindowVisible(widget)&&"An enabled widget must recover after being hidden without a desktop focus event");
    ShowWindow(widget,SW_SHOWMINNOACTIVE);
    wait_for_widget_recovery(widget);
    assert(!IsIconic(widget)&&GetWindowRect(widget,&after)&&EqualRect(&before,&after));
    assert(tray_test_foregrounds==main_foregrounds&&"Recovery must leave the main window alone");

    ShowWindow(widget,SW_HIDE);
    SendMessageW(widget,WM_CLOSE,0,0);
    wait_for_widget_recovery(widget);
    assert(!IsWindowVisible(widget)&&"Dismissal must cancel pending recovery");
    DestroyWindow(widget);
    DestroyWindow(tray_shell_window);
    tray_shell_window=tray_foreground_window=NULL;

    FILE *log=_wfopen(g_lifecycle.log_path,L"rb");assert(log);
    char line[512];
    int recoveries=0,dismissals=0;
    while(fgets(line,sizeof(line),log)){
        if(strstr(line,"event=widget_recovery")&&strstr(line,"visible=1"))recoveries++;
        if(strstr(line,"event=widget_hidden")&&strstr(line,"reason=user_dismissed"))dismissals++;
    }
    fclose(log);
    assert(recoveries==2&&dismissals==1);
    DeleteFileW(g_lifecycle.log_path);
    g_lifecycle=(NativeLifecycle){0};
}
static void assert_history_background(HWND list)
{
    RECT bounds,row;
    GetClientRect(list,&bounds);
    HDC screen=GetDC(list),dc=CreateCompatibleDC(screen);
    HBITMAP image=CreateCompatibleBitmap(screen,bounds.right,bounds.bottom);
    assert(dc&&image);
    HGDIOBJ previous=SelectObject(dc,image);
    WidgetFill(dc,bounds,BorderColor());
    SendMessageW(list,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND);
    int y=bounds.bottom-3;
    if(ListView_GetItemCount(list)==1){
        assert(ListView_GetItemRect(list,0,&row,LVIR_BOUNDS)&&row.bottom<y);
        assert(GetPixel(dc,5,row.bottom-1)==PanelColor());
    }
    for(int x=0;x<bounds.right;x++)assert(GetPixel(dc,x,y)==PanelColor());
    SelectObject(dc,previous);DeleteObject(image);DeleteDC(dc);ReleaseDC(list,screen);
}
static void desktop_widget_history_contract(void){
    wchar_t legacy_path[MAX_PATH];
    swprintf(legacy_path,_countof(legacy_path),L"%ls.activity-%016llx.bin",g_settings_path,0ULL);
    FILE *old=_wfopen(legacy_path,L"wb");assert(old);
    DWORD header[]={1,1};
    ActivityEntry original={.detected=CurrentFileTime(),.kind=ACTIVITY_TASK,.key=L"HISTORY-1",.reference=L"HISTORY-1"};
    assert(fwrite(header,sizeof(header),1,old)==1&&fwrite(&original,sizeof(original),1,old)==1&&fclose(old)==0);
    SetActivityScope(NULL);
    assert(g_activity_feed.count==1&&!wcscmp(g_activity_feed.entries[0].key,original.key));

    ActivityEntry event={.kind=ACTIVITY_STATUS,.unread=TRUE,.key=L"HISTORY-2",.detail=L"To Do → In Progress"};
    for(UINT i=0;i<70;i++){
        event.detected=original.detected+i+1;
        assert(ActivityInsert(&g_activity_feed,&event));
    }
    assert(g_activity_feed.count==71&&"The history must retain events beyond the widget's 60 rows");
    g_activity_dirty=TRUE;SaveActivityHistory();assert(!g_activity_dirty);
    SetActivityScope(&(JiraSnapshot){.server=L"https://jira.example.test",.account=L"Other"});
    assert(!g_activity_feed.count);
    SetActivityScope(NULL);
    assert(g_activity_feed.count==71&&!wcscmp(g_activity_feed.entries[70].key,original.key));
    assert(!ActivityInsert(&g_activity_feed,&original)&&"An archived event must not be added twice");

    g_widget_dismissed=FALSE;g_widget_feed_open=FALSE;
    ShowDesktopWidget();
    HWND widget=g_desktop_widget;assert(widget);
    assert_bell_position(widget);
    open_history_from_menu(widget);
    assert(IsWindow(g_widget_history));
    assert(tray_history_shown==g_widget_history);tray_history_shown=NULL;
    assert(g_widget_feed_open&&IsWindowVisible(GetDlgItem(widget,WIDGET_FEED)));
    assert(ActivityUnread(&g_activity_feed)==60);
    DestroyWindow(g_widget_history);
    click_widget_bell(widget);
    RefreshDesktopWidgetFeed();
    assert(!g_widget_feed_open&&"An ordinary refresh must preserve a manual collapse");
    click_widget_bell(widget);
    assert_bell_position(widget);
    HWND viewport=GetDlgItem(widget,WIDGET_FEED),feed=WidgetFeedList(viewport);
    assert(SendMessageW(feed,LB_GETCOUNT,0,0)==62&&g_widget_rows[1].child);
    OpenWidgetActivity(0);
    assert(SendMessageW(feed,LB_GETCOUNT,0,0)==1&&ActivityUnread(&g_activity_feed)==60);
    OpenWidgetActivity(0);
    assert(SendMessageW(feed,LB_GETCOUNT,0,0)==62&&ActivityUnread(&g_activity_feed)==60);
    SendMessageW(feed,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    if(CommentAnimationEnabled()){
        assert(SendMessageW(feed,LB_GETTOPINDEX,0,0)==0&&"Wheel input must not jump instantly by several rows");
        AdvanceWidgetFeedScroll(viewport,g_widget_scroll.started+11);
        RECT row;assert(SendMessageW(feed,LB_GETITEMRECT,0,(LPARAM)&row)!=LB_ERR);
        MapWindowPoints(feed,viewport,(POINT*)&row,2);
        assert(row.top<0&&row.top>-(int)SendMessageW(feed,LB_GETITEMHEIGHT,0,0)&&"Rows scroll by pixels");
        AdvanceWidgetFeedScroll(viewport,g_widget_scroll.started+WIDGET_SCROLL_MS);
    }
    HWND scrollbar=FindWindowExW(viewport,NULL,L"ScrollBar",NULL);
    assert(scrollbar&&IsWindowVisible(scrollbar)&&"The feed has a theme-aware scrollbar when rows overflow");
    assert(GetScrollPos(scrollbar,SB_CTL)>0&&"The scrollbar follows the rendered position");
    BOOL dark=g_dark;g_dark=TRUE;
    RECT track;GetClientRect(scrollbar,&track);
    HDC screen=GetDC(scrollbar),canvas=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,track.right,track.bottom);
    HGDIOBJ previous=SelectObject(canvas,bitmap);
    SendMessageW(scrollbar,WM_PRINTCLIENT,(WPARAM)canvas,PRF_CLIENT);
    COLORREF background=GetPixel(canvas,0,track.bottom/2);
    assert(background!=CLR_INVALID&&GetRValue(background)<75&&GetGValue(background)<75&&GetBValue(background)<90&&
        "Dark feed scroll track must use the widget palette");
    int handle=0;
    for(int y=0;y<track.bottom;y++){
        COLORREF pixel=GetPixel(canvas,track.right/2,y);
        if(GetBValue(pixel)>GetBValue(background)+35)handle++;
    }
    assert(handle>=3&&"A visible, higher-contrast scrollbar thumb is painted");
    SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(scrollbar,screen);g_dark=dark;
    RECT thumb=WidgetFeedScrollThumb(track);
    SendMessageW(scrollbar,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(track.right/2,(thumb.top+thumb.bottom)/2));
    SendMessageW(scrollbar,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(track.right/2,track.bottom+20));
    SendMessageW(scrollbar,WM_LBUTTONUP,0,MAKELPARAM(track.right/2,track.bottom+20));
    RECT last,viewport_bounds;
    assert(SendMessageW(feed,LB_GETITEMRECT,61,(LPARAM)&last)!=LB_ERR);
    MapWindowPoints(feed,viewport,(POINT*)&last,2);GetClientRect(viewport,&viewport_bounds);
    assert(last.top>=0&&last.bottom==viewport_bounds.bottom&&"The last notification is fully visible at the scroll limit");
    open_history_from_menu(widget);
    HWND history=FindWindowExW(NULL,NULL,L"Tasklet.NotificationHistory",NULL);assert(history);
    LayoutNotificationHistory(history); /* TrayShow keeps test dialogs off screen. */
    HWND list=FindWindowExW(history,NULL,WC_LISTVIEWW,NULL);assert(list&&ListView_GetItemCount(list)==71);
    HWND search=FindWindowExW(history,NULL,L"EDIT",NULL);
    assert(search&&Header_GetItemCount(ListView_GetHeader(list))==HISTORY_COLUMN_COUNT&&
        "Notification history uses the same compact table structure as the task list");
    wchar_t detail[256];
    BOOL original_language=g_russian;
    for(int ru=0;ru<=1;ru++){
        g_russian=ru;ApplyNotificationHistoryAppearance(history);
        LVCOLUMNW heading={.mask=LVCF_TEXT,.pszText=detail,.cchTextMax=_countof(detail)};
        assert(ListView_GetColumn(list,0,&heading)&&!wcscmp(detail,ru?L"Дата и время":L"Date and time"));
        assert(ListView_GetColumn(list,1,&heading)&&!wcscmp(detail,ru?L"Событие":L"Event"));
        assert(ListView_GetColumn(list,2,&heading)&&!wcscmp(detail,ru?L"Задача или описание":L"Issue or details"));
        const ActivityEntry *entry=&g_activity_feed.entries[NotificationHistoryIndex(70)];
        wchar_t expected[32];WidgetFormatTime(ActivityTime(entry),expected,_countof(expected),TRUE);
        ListView_GetItemText(list,70,0,detail,_countof(detail));assert(*expected&&!wcscmp(detail,expected));
        ListView_GetItemText(list,70,1,detail,_countof(detail));assert(!wcscmp(detail,WidgetEventTitle(entry->kind)));
        int width=ListView_GetColumnWidth(list,HISTORY_EVENT);
        int longest=ListView_GetStringWidth(list,WidgetEventTitle(ACTIVITY_STATUS));
        assert(width>=longest+2*HistoryScale(list,7)&&width<=longest+HistoryScale(list,20));
    }
    g_russian=original_language;ApplyNotificationHistoryAppearance(history);
    ListView_GetItemText(list,70,2,detail,_countof(detail));
    assert(wcsstr(detail,L"HISTORY-1"));
    int event_width=ListView_GetColumnWidth(list,HISTORY_EVENT);
    SetWindowTextW(search,L"history-1");
    assert(ListView_GetColumnWidth(list,HISTORY_EVENT)<event_width);
    assert(ListView_GetItemCount(list)==1&&"Search includes older events and ignores capitalization");
    assert_history_background(list);
    ListView_GetItemText(list,0,HISTORY_DETAIL,detail,_countof(detail));
    assert(wcsstr(detail,L"HISTORY-1"));
    SetWindowTextW(search,L"To Do");
    assert(ListView_GetItemCount(list)==70&&"Search matches event details");
    SetWindowTextW(search,L"No matching event");
    assert(ListView_GetItemCount(list)==0);
    assert_history_background(list);
    SendMessageW(search,WM_KEYDOWN,VK_ESCAPE,0);
    assert(ListView_GetItemCount(list)==71&&IsWindow(history));
    SetActivityScope(&(JiraSnapshot){.server=L"https://jira.example.test",.account=L"Other"});
    assert(ListView_GetItemCount(list)==0&&"An open history must follow the selected account");
    SetActivityScope(NULL);
    assert(ListView_GetItemCount(list)==71);
    TaskItem task={.key=L"HISTORY-1",.summary=L"Archived notification",.assigned_to_me=TRUE};
    g_tasks=&task;g_task_count=1;g_reported_scope=FALSE;g_tab=1;
    RefreshTaskList();
    RECT first_row;
    assert(ListView_GetItemRect(list,0,&first_row,LVIR_BOUNDS)&&
        first_row.bottom-first_row.top>=HistoryScale(list,25)&&first_row.bottom-first_row.top<HistoryScale(list,40)&&
        "A notification uses one compact row");
    SetWindowTextW(search,L"HISTORY-1");
    NMITEMACTIVATE click={.hdr={.hwndFrom=list,.idFrom=WIDGET_DETAILS_LIST,.code=NM_CLICK},.iItem=0};
    SendMessageW(history,WM_NOTIFY,WIDGET_DETAILS_LIST,(LPARAM)&click);
    assert(!wcscmp(g_activity_pulse_key,L"HISTORY-1")&&
        "A filtered history row opens the correct task even past the widget's visible history limit");
    SendMessageW(list,WM_KEYDOWN,VK_ESCAPE,0);
    assert(IsWindow(history)&&ListView_GetItemCount(list)==71);
    g_tasks=NULL;g_task_count=0;g_activity_pulse_key[0]=0;
    RefreshTaskList();
    DestroyWindow(widget);assert(!IsWindow(history));
    DeleteFileW(g_activity_path);DeleteFileW(legacy_path);
    ActivityFree(&g_activity_feed);
}
static void desktop_widget_occlusion_contract(void){
    g_widget_dismissed=FALSE;g_desktop_widget_enabled=TRUE;g_widget_feed_open=FALSE;
    ShowDesktopWidget();
    HWND widget=g_desktop_widget;assert(widget);
    if(g_widget_fade_started){g_widget_fade_started=GetTickCount64()-WIDGET_FADE_MS;SendMessageW(widget,WM_TIMER,WIDGET_FADE_TIMER,0);}
    RECT before,after;assert(GetWindowRect(widget,&before));
    assert(SetWindowPos(widget,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE));
    HWND cover=CreateWindowW(L"STATIC",L"",WS_OVERLAPPEDWINDOW|WS_VISIBLE,29950,29950,400,200,NULL,NULL,g_instance,NULL);
    assert(cover);tray_window_at_point=cover;
    UpdateDesktopWidgetTime();
    assert(GetWindowLongPtrW(widget,GWL_EXSTYLE)&WS_EX_TOPMOST);
    assert(GetWindowRect(widget,&after)&&EqualRect(&before,&after));
    tray_window_at_point=NULL;
    DestroyWindow(cover);DestroyWindow(widget);
}
static COLORREF widget_activity_row_edge(HWND feed,UINT row){
    HDC screen=GetDC(feed),canvas=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,WidgetScale(320),WidgetScale(WIDGET_FEED_ROW));
    assert(screen&&canvas&&bitmap);
    HGDIOBJ previous=SelectObject(canvas,bitmap);
    DRAWITEMSTRUCT draw={.hwndItem=feed,.itemID=row,.itemState=ODS_SELECTED,.hDC=canvas,
        .rcItem={0,0,WidgetScale(320),WidgetScale(WIDGET_FEED_ROW)}};
    PaintWidgetFeedRow(&draw);
    COLORREF edge=GetPixel(canvas,0,WidgetScale(8));
    SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(feed,screen);
    return edge;
}

static void widget_activity_navigation_contract(void){
    wchar_t search[32];
    TaskItem tasks[]={
        {.key=L"JUMP-1",.summary=L"Incoming",.assigned_to_me=TRUE,.status=STATUS_DONE},
        {.key=L"JUMP-2",.summary=L"Outgoing",.reported_by_me=TRUE},
    };
    g_tasks=tasks;g_task_count=_countof(tasks);g_reported_scope=FALSE;g_tab=1;
    SetWindowTextW(g_search,L"Unrelated search");
    RefreshTaskList();
    g_widget_dismissed=FALSE;g_widget_feed_open=FALSE;
    ActivityEntry entry={.kind=ACTIVITY_TASK,.detected=CurrentFileTime(),.unread=TRUE,.key=L"JUMP-2"};
    assert(ActivityInsert(&g_activity_feed,&entry));
    ShowDesktopWidget();
    HWND widget=g_desktop_widget;assert(widget);
    assert(g_widget_feed_open);
    HWND viewport=GetDlgItem(widget,WIDGET_FEED),feed=WidgetFeedList(viewport);
    COLORREF idle_edge=widget_activity_row_edge(feed,0);
    assert(idle_edge==WidgetHoverColor());
    ShowWindow(g_window,SW_HIDE);
    assert(PostMessageW(feed,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(4,4)));
    assert(PostMessageW(feed,WM_LBUTTONUP,0,MAKELPARAM(4,4)));
    MSG mouse;
    while(PeekMessageW(&mouse,feed,WM_MOUSEFIRST,WM_MOUSELAST,PM_REMOVE))DispatchMessageW(&mouse);
    assert(IsWindowVisible(g_window)&&"A task notification restores the main window");
    assert(g_reported_scope&&TaskIndexAtRow(0)==1&&"The notified issue appears in its scope even through filters");
    assert(!wcscmp(g_activity_pulse_key,L"JUMP-2")&&TaskActivityPulseOpacity(120)>0.20);
    assert(!SendMessageW(feed,LB_GETCOUNT,0,0)&&g_activity_feed.count==1&&
        "A successful click removes the item from the widget but leaves it in history");
    g_activity_pulse_started=GetTickCount64()-TASK_ACTIVITY_PULSE_MS;
    SendMessageW(g_list,WM_TIMER,TASK_ACTIVITY_PULSE_TIMER,0);
    assert(!g_activity_pulse_key[0]&&TaskIndexAtRow(0)==1&&"The pulse ends while the issue remains visible");
    GetWindowTextW(g_search,search,_countof(search));assert(!wcscmp(search,L"Unrelated search"));
    assert(!g_activity_feed.entries[0].unread);
    int old_category=g_status_categories[STATUS_DONE],old_count=g_status_count;
    g_status_categories[STATUS_DONE]=2;g_status_count=max(g_status_count,STATUS_DONE+1);
    entry=(ActivityEntry){.kind=ACTIVITY_STATUS,.detected=entry.detected+1,.unread=TRUE,.key=L"JUMP-1"};
    assert(ActivityInsert(&g_activity_feed,&entry));
    RefreshDesktopWidgetFeed();
    CompleteWidgetFeedMotion(widget);
    assert(g_widget_feed_open&&IsWindowVisible(viewport));
    assert(!g_widget_feed_click.started&&widget_activity_row_edge(feed,0)==WidgetHoverColor()&&
        "A feed refresh must not highlight a new entry at the old index");
    SendMessageW(feed,LB_SETCURSEL,0,0);
    SendMessageW(feed,WM_KEYDOWN,VK_RETURN,0);
    assert(!g_reported_scope&&g_tab==2&&TaskIndexAtRow(0)==0&&"Status notifications can reveal completed incoming tasks");
    assert(!SendMessageW(feed,LB_GETCOUNT,0,0)&&g_activity_feed.count==2);
    ActivityFeed reopened={0};
    assert(ActivityLoad(&reopened,g_activity_path)&&reopened.count==2&&
        !reopened.entries[0].unread&&!reopened.entries[1].unread&&"Read history survives a restart");
    ActivityFree(&reopened);
    g_status_categories[STATUS_DONE]=old_category;g_status_count=old_count;g_tab=1;
    DestroyWindow(widget);ActivityFree(&g_activity_feed);DeleteFileW(g_activity_path);
    g_tasks=NULL;g_task_count=0;g_reported_scope=FALSE;g_activity_reveal_key[0]=0;
    SetWindowTextW(g_search,L"");RefreshTaskList();
}
static void desktop_widget_resize_contract(void){
    HMONITOR monitor=MonitorFromWindow(g_window,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info={.cbSize=sizeof(info)};assert(GetMonitorInfoW(monitor,&info));
    RECT work=info.rcWork;
    g_widget_dismissed=FALSE;g_desktop_widget_enabled=TRUE;g_widget_feed_open=FALSE;
    ActivityEntry entry={.kind=ACTIVITY_TASK,.detected=CurrentFileTime(),.key=L"RESIZE-1",.unread=TRUE};
    for(int i=0;i<12;i++){
        swprintf(entry.key,_countof(entry.key),L"RESIZE-%d",i+1);
        entry.detected++;assert(ActivityInsert(&g_activity_feed,&entry));
    }
    ShowDesktopWidget();HWND widget=g_desktop_widget;assert(widget);
    assert(g_widget_feed_open);
    click_widget_bell(widget);
    for(int i=0;i<4;i++){
        BOOL bottom=i%2;
        WidgetEdge edges=(bottom?WIDGET_BOTTOM:WIDGET_TOP)|(i>=2?WIDGET_RIGHT:WIDGET_FLOATING);
        g_widget_edge=edges;
        g_widget_feed_height=4*WIDGET_FEED_ROW;
        g_widget_position=(POINT){work.left+(work.right-work.left)/2,bottom?work.bottom-WidgetScale(WIDGET_TOP_HEIGHT):work.top};
        g_widget_position_saved=TRUE;SaveWidgetPosition();
        PositionDesktopWidget(widget,monitor,GetDpiForWindow(widget),&g_widget_position);
        click_widget_bell(widget);
        RECT before,after;assert(GetWindowRect(widget,&before));
        HWND viewport=GetDlgItem(widget,WIDGET_FEED);
        RECT feed_before,feed_after;assert(GetClientRect(viewport,&feed_before));
        POINT grip={(before.left+before.right)/2,bottom?before.top+WidgetScale(4):before.bottom-WidgetScale(4)};
        POINT pulled={grip.x,grip.y+(bottom?-1:1)*WidgetScale(64)};
        send_widget_pointer(widget,WM_LBUTTONDOWN,grip);
        send_widget_pointer(widget,WM_MOUSEMOVE,pulled);
        send_widget_pointer(widget,WM_LBUTTONUP,pulled);
        assert(GetWindowRect(widget,&after));
        assert(after.left==before.left&&after.right==before.right&&"The grip changes height only");
        assert(WidgetEdgesWithin(work,after,edges,0)==edges);
        int height=after.bottom-after.top;
        assert(height>before.bottom-before.top+WidgetScale(50)&&"Dragging the free edge resizes the open feed");
        assert(GetClientRect(viewport,&feed_after)&&feed_after.bottom>feed_before.bottom+WidgetScale(WIDGET_FEED_ROW)&&
            "Resizing must make room for more rows");
        click_widget_bell(widget);assert(GetWindowRect(widget,&after)&&after.bottom-after.top==WidgetScale(WIDGET_TOP_HEIGHT));
        click_widget_bell(widget);assert(GetWindowRect(widget,&after)&&after.bottom-after.top==height);
        DestroyWindow(widget);g_widget_feed_open=FALSE;
        ShowDesktopWidget();widget=g_desktop_widget;assert(widget);
        assert(g_widget_edge==edges);
        assert(g_widget_feed_open&&GetWindowRect(widget,&after)&&after.bottom-after.top==height&&"The expanded height survives recreating the widget");
        /* TrayShow moves the test surface off screen immediately after placement. */
        assert(WidgetEdgesWithin(work,tray_widget_at_show,edges,0)==edges);
        click_widget_bell(widget);
    }
    g_widget_edge=WIDGET_RIGHT;g_widget_position=(POINT){work.right-WidgetScale(250),work.bottom-WidgetScale(WIDGET_TOP_HEIGHT)};
    PositionDesktopWidget(widget,monitor,GetDpiForWindow(widget),&g_widget_position);
    click_widget_bell(widget);
    RECT before,after;assert(GetWindowRect(widget,&before)&&before.bottom==work.bottom);
    POINT upper={(before.left+before.right)/2,before.top+1};
    POINT higher={upper.x,upper.y-WidgetScale(35)};
    send_widget_pointer(widget,WM_LBUTTONDOWN,upper);
    send_widget_pointer(widget,WM_MOUSEMOVE,higher);
    send_widget_pointer(widget,WM_LBUTTONUP,higher);
    assert(GetWindowRect(widget,&after)&&after.top<before.top&&after.bottom==before.bottom&&after.right==work.right&&
        "A side-docked feed touching the bottom can expand from its upper edge");
    int saved_height=g_widget_feed_height,expanded_height=after.bottom-after.top;
    for(UINT i=0;i<g_activity_feed.count;i++)g_activity_feed.entries[i].unread=FALSE;
    RefreshDesktopWidgetFeed();
    CompleteWidgetFeedMotion(widget);
    assert(GetWindowRect(widget,&after)&&!IsWindowVisible(GetDlgItem(widget,WIDGET_FEED))&&
        !g_widget_feed_open&&g_widget_feed_height==saved_height);
    assert_bell_position(widget);
    assert(after.bottom-after.top==WidgetScale(WIDGET_TOP_HEIGHT)&&after.bottom-after.top<expanded_height);
    click_widget_bell(widget);
    HWND history=FindWindowExW(NULL,NULL,L"Tasklet.NotificationHistory",NULL);
    assert(history&&history==tray_history_shown&&!g_widget_feed_open);DestroyWindow(history);
    g_activity_feed.entries[0].unread=TRUE;RefreshDesktopWidgetFeed();
    CompleteWidgetFeedMotion(widget);
    assert(GetWindowRect(widget,&after)&&after.bottom-after.top==expanded_height&&g_widget_feed_height==saved_height);
    SendMessageW(GetDlgItem(widget,WIDGET_READ_ALL),BM_CLICK,0,0);
    CompleteWidgetFeedMotion(widget);
    assert(!g_widget_feed_open&&!ActivityUnread(&g_activity_feed)&&g_activity_feed.count==12);
    entry=(ActivityEntry){.kind=ACTIVITY_TASK,.detected=CurrentFileTime()+100,.key=L"OTHER-2",.unread=TRUE};
    assert(ActivityInsert(&g_activity_feed,&entry));
    entry=(ActivityEntry){.kind=ACTIVITY_COMMENT,.detected=entry.detected+1,.key=L"GROUP-1",.unread=TRUE};
    assert(ActivityInsert(&g_activity_feed,&entry));
    entry=(ActivityEntry){.kind=ACTIVITY_STATUS,.detected=entry.detected+1,.key=L"group-1",.unread=TRUE};
    assert(ActivityInsert(&g_activity_feed,&entry));
    RefreshDesktopWidgetFeed();CompleteWidgetFeedMotion(widget);
    assert(g_widget_feed_open&&IsWindowVisible(GetDlgItem(widget,WIDGET_FEED)));
    assert(g_widget_row_count==5&&g_widget_rows[0].count==2&&g_widget_rows[1].child&&
        g_widget_rows[2].child&&g_widget_rows[3].mark&&"New groups show both events immediately");
    OpenWidgetActivity(0);
    RefreshDesktopWidgetFeed();
    assert(g_widget_row_count==2&&g_widget_rows[0].folded);
    OpenWidgetActivity(0);
    assert(g_widget_row_count==5&&!g_widget_rows[0].folded);
    OpenWidgetActivity(0);
    click_widget_bell(widget);
    g_widget_feed_height=WIDGET_FEED_ROW;
    entry.detected++;assert(ActivityInsert(&g_activity_feed,&entry));
    RefreshDesktopWidgetFeed();CompleteWidgetFeedMotion(widget);
    RECT visible;
    assert(g_widget_feed_open&&g_widget_row_count==6&&g_widget_rows[3].child&&
        GetClientRect(GetDlgItem(widget,WIDGET_FEED),&visible)&&visible.bottom>=WidgetScale(4*WIDGET_FEED_ROW)-2);
    g_widget_feed_height=saved_height;
    OpenWidgetActivity(4);
    assert(g_widget_row_count==1&&ActivityUnread(&g_activity_feed)==1&&g_widget_feed_open);
    assert(!wcscmp(g_activity_feed.entries[g_widget_rows[0].index].key,L"OTHER-2"));
    MarkWidgetRead(NULL);CompleteWidgetFeedMotion(widget);
    for(int i=0;i<ACTIVITY_RECENT_LIMIT;i++){
        swprintf(entry.key,_countof(entry.key),L"GROUP-%d",i/2);
        entry.detected++;assert(ActivityInsert(&g_activity_feed,&entry));
    }
    RefreshDesktopWidgetFeed();CompleteWidgetFeedMotion(widget);
    assert(g_widget_row_count==2*ACTIVITY_RECENT_LIMIT&&g_widget_rows[g_widget_row_count-1].mark);
    OpenWidgetActivity(4);OpenWidgetActivity(0);RefreshDesktopWidgetFeed();
    assert(g_widget_rows[0].folded&&g_widget_rows[1].folded&&g_widget_rows[3].child);
    MoveWidgetFeedScroll(GetDlgItem(widget,WIDGET_FEED),g_widget_scroll.limit,FALSE);
    assert(g_widget_scroll.position>0);
    entry.detected++;assert(ActivityInsert(&g_activity_feed,&entry));
    RefreshDesktopWidgetFeed();
    assert(g_widget_scroll.position==0&&g_widget_rows[1].child&&g_widget_rows[0].count==3);
    DestroyWindow(widget);ActivityFree(&g_activity_feed);DeleteFileW(g_activity_path);
}

static void complete_folder_discovery(void){
    ULONGLONG until=GetTickCount64()+3000;
    MSG result;
    while(!PeekMessageW(&result,g_window,WM_FOLDER_DISCOVERY,WM_FOLDER_DISCOVERY,PM_REMOVE)){
        assert(GetTickCount64()<until);Sleep(10);
    }
    FinishFolderDiscovery((FolderDiscovery*)result.lParam);
}

static void nested_folder_contract(const wchar_t *temp){
    wchar_t root[MAX_PATH],paths[20][MAX_PATH],found[TASK_FOLDER_PATH_CAP];
    assert(GetTempFileNameW(temp,L"sub",0,root)&&DeleteFileW(root)&&CreateDirectoryW(root,NULL));
    const wchar_t *folders[]={L"2025",L"2026",L"2026\\December",L"2026\\December\\Client",
        L"2026\\December\\Client\\DEMO-42 Video",L"2026\\December\\Client\\Other",
        L"2026\\December\\Client\\Other\\DEMO-99",L"2026\\BlueCloud",L"2025\\DEMO-7",L"2026\\DEMO-7",
        L"2026\\Assets",L"2026\\Assets\\DEMO-42",L"2026\\DEMO-7\\DEMO-42",L"2026\\202612_SkyMx0001_iterations",
        L"DEMO-51",L"2026\\DEMO-51",L"2026\\December\\BlueCloud",L"2026\\December\\DEMO-7"};
    for(int i=0;i<_countof(folders);i++){
        assert(JoinDiscoveredFolder(root,folders[i],paths[i],MAX_PATH)&&CreateDirectoryW(paths[i],NULL));
    }
    FolderDiscovery *scan=calloc(1,sizeof(*scan));assert(scan);
    wcscpy_s(scan->root,_countof(scan->root),root);ScanDiscoveredFolders(scan);
    assert(scan->complete&&!scan->partial);
    TaskItem exact={.key=L"DEMO-42",.summary=L"Creative"},title={.key=L"DEMO-43",.summary=L"BlueCloud"};
    TaskItem direct={.key=L"DEMO-51",.summary=L"BlueCloud"},nearer={.key=L"DEMO-42",.summary=L"BlueCloud"};
    TaskItem duplicate={.key=L"DEMO-7"},deep={.key=L"DEMO-99"};
    TaskItem suggestion={.key=L"DEMO-13",.summary=L"Sky - Video - SkyMx0001 итерации"};
    BOOL prompt=FALSE;
    assert(DiscoveredTaskFolder(scan,&exact,found,_countof(found),&prompt)&&!prompt&&!wcscmp(found,paths[4]));
    assert(DiscoveredTaskFolder(scan,&direct,found,_countof(found),&prompt)&&!prompt&&!wcscmp(found,paths[14]));
    assert(DiscoveredTaskFolder(scan,&nearer,found,_countof(found),&prompt)&&!prompt&&!wcscmp(found,paths[7]));
    assert(DiscoveredTaskFolder(scan,&title,found,_countof(found),&prompt)&&!prompt&&!wcscmp(found,paths[7]));
    assert(!DiscoveredTaskFolder(scan,&deep,found,_countof(found),&prompt)&&!prompt);
    assert(!DiscoveredTaskFolder(scan,&duplicate,found,_countof(found),&prompt)&&prompt);
    FolderDiscoveryMatches choices=FindTaskFolderMatches(scan,&duplicate);
    assert(choices.count==2&&!wcscmp(FolderRelativeName(choices.items[0]),folders[8])&&!wcscmp(FolderRelativeName(choices.items[1]),folders[9]));
    tray_test_menu_result=2;
    assert(PickDiscoveredFolder(g_window,scan,&duplicate,found,(POINT){0})==1&&!wcscmp(found,paths[9]));
    assert(!DiscoveredTaskFolder(scan,&suggestion,found,_countof(found),&prompt)&&prompt);
    tray_test_menu_result=1;
    assert(PickDiscoveredFolder(g_window,scan,&suggestion,found,(POINT){0})==1&&!wcscmp(found,paths[13]));
    tray_test_menu_result=0;
    scan->partial=3;
    assert(DiscoveredTaskFolder(scan,&direct,found,_countof(found),&prompt)&&!prompt&&!wcscmp(found,paths[14]));
    assert(!DiscoveredTaskFolder(scan,&exact,found,_countof(found),&prompt)&&prompt);
    assert(RemoveDirectoryW(paths[8]));
    if(scan->watch)assert(WaitForSingleObject(scan->watch,2000)==WAIT_OBJECT_0);
    FreeFolderDiscovery(scan);
    for(int i=_countof(folders)-1;i>=0;i--)if(i!=8)assert(RemoveDirectoryW(paths[i]));
    assert(RemoveDirectoryW(root));
}

static void folder_discovery_contract(const wchar_t *temp){
    nested_folder_contract(temp);
    wchar_t root[MAX_PATH],paths[20][MAX_PATH];
    assert(GetTempFileNameW(temp,L"fod",0,root)&&DeleteFileW(root)&&CreateDirectoryW(root,NULL));
    const wchar_t *names[]={L"demo-1234_Ролик",L"DEMO-12345 Campaign",L"AB-4001 - Animation",
        L"ab-4001 Duplicate",L"DEMO-1234A",L"202612_smm_StoryWeek",L"202612_FX_Scene01",L"New_Scene01",L"BlueCloud02",
        L"2026_Sky_SkyMx0001",L"202606_Sky - Video - SkyMx0002",L"2026_Sky_SkyMx00010",L"202606_Sky_SkyMx0001 Backup",
        L"202610_Ocean_Reef",L"202610_Ocean_ReefSE",L"202611_Ocean_ReefPanorama RU",L"202610_Ocean_Reef EN",
        L"202606_DEMO-2006 FX - Video - Sea01, Sea02, Sea03",L"202610_Sky_SampleSceneOne=Loc",
        L"DEMO-8888 File"};
    for(int i=0;i<_countof(names)-1;i++){
        assert(JoinDiscoveredFolder(root,names[i],paths[i],_countof(paths[i])));
        assert(CreateDirectoryW(paths[i],NULL));
    }
    int file_index=_countof(names)-1;
    assert(JoinDiscoveredFolder(root,names[file_index],paths[file_index],_countof(paths[file_index])));
    HANDLE file=CreateFileW(paths[file_index],GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    assert(file!=INVALID_HANDLE_VALUE);CloseHandle(file);
    TaskItem tasks[]={{.key=L"DEMO-1234",.assigned_to_me=TRUE},{.key=L"DEMO-12345",.reported_by_me=TRUE},
        {.key=L"AB-4001",.assigned_to_me=TRUE,.reported_by_me=TRUE},{.key=L"DEMO-8888"},
        {.key=L"DEMO-1",.summary=L"Story week (Sample theme)"},
        {.key=L"DEMO-2",.summary=L"FX - Video - Scene01"},
        {.key=L"DEMO-3",.summary=L"Sky - Video - BlueCloud"},
        {.key=L"DEMO-2001",.summary=L"Sky - Video - SkyMx0001 итерации"},
        {.key=L"DEMO-2002",.summary=L"Sky - Video - SkyMx0002 итерации"},
        {.key=L"DEMO-2003",.summary=L"Ocean - Video - Reef RU"},
        {.key=L"DEMO-2004",.summary=L"Ocean - Video - ReefSE RU"},
        {.key=L"DEMO-2005",.summary=L"Ocean - Video - ReefPanorama RU"},
        {.key=L"DEMO-2006",.summary=L"Renamed issue"},
        {.key=L"DEMO-2007",.summary=L"Sky - ASO Video - SampleSceneOne - английский для FR, IT, DE"},
        {.key=L"DEMO-42",.summary=L"Ocean - Video - Reef EN"}};
    assert(RemoveDirectoryW(paths[12]));
    g_tasks=tasks;g_task_count=_countof(tasks);
    wcscpy_s(g_snapshot.server,_countof(g_snapshot.server),L"https://folder.example.test");
    wcscpy_s(g_snapshot.identity.account_id,_countof(g_snapshot.identity.account_id),L"folder-fixture");
    assert(!TaskFolderPath(&tasks[0])&&SaveTaskFolder(L"DEMO-12345",paths[4]));
    OpenFolderBindings(g_window,root);
    assert(g_folder_preview.active&&g_folder_preview.pending&&FolderBindingList());
    assert(g_folder_binding_loading&&!IsWindowEnabled(FolderBindingList())&&"Initial matching covers the incomplete folder list");
    complete_folder_discovery();
    assert(g_folder_preview.result&&!g_folder_discovery&&!TaskFolderPath(&tasks[0]));
    assert(!g_folder_binding_loading&&IsWindowEnabled(FolderBindingList()));
    wchar_t displayed[TASK_FOLDER_PATH_CAP];
    ListView_GetItemText(FolderBindingList(),0,FOLDER_PATH,displayed,_countof(displayed));
    assert(!wcscmp(displayed,paths[0]));
    ListView_GetItemText(FolderBindingList(),1,FOLDER_PATH,displayed,_countof(displayed));
    assert(!wcscmp(displayed,paths[4]));
    assert(!GetPrivateProfileStringW(L"FolderDiscovery",L"Root",L"",displayed,_countof(displayed),g_settings_path));
    CloseFolderBindingsPreview(g_window);
    assert(!g_folder_preview.active&&!g_folder_preview.result&&!TaskFolderPath(&tasks[0]));
    OpenFolderBindings(g_window,root);
    complete_folder_discovery();
    FolderDiscovery *preview=g_folder_preview.result;
    assert(preview&&SaveFolderDiscoveryRoot(root,TRUE)&&g_folder_discovery==preview&&!g_folder_preview.active);
    assert(g_folder_discovery&&g_folder_discovery->complete&&g_folder_discovery->count==file_index-1);
    assert(tasks[0].folder_automatic&&!wcscmp(TaskFolderPath(&tasks[0]),paths[0]));
    assert(!tasks[1].folder_automatic&&!wcscmp(TaskFolderPath(&tasks[1]),paths[4]));
    assert(!TaskFolderPath(&tasks[2])&&tasks[2].folder_ambiguous);
    assert(!TaskFolderPath(&tasks[3])&&"A matching file is never treated as a folder");
    assert(TaskFolderPath(&tasks[4])&&!wcscmp(TaskFolderPath(&tasks[4]),paths[5])&&tasks[4].folder_automatic);
    assert(TaskFolderPath(&tasks[5])&&!wcscmp(TaskFolderPath(&tasks[5]),paths[6])&&!tasks[5].folder_ambiguous);
    assert(!TaskFolderPath(&tasks[6])&&!tasks[6].folder_ambiguous&&"A shorter title cannot match inside a different project name");
    assert(TaskFolderPath(&tasks[7])&&!wcscmp(TaskFolderPath(&tasks[7]),paths[9]));
    assert(TaskFolderPath(&tasks[8])&&!wcscmp(TaskFolderPath(&tasks[8]),paths[10]));
    for(int i=9;i<=11;i++)assert(TaskFolderPath(&tasks[i])&&!wcscmp(TaskFolderPath(&tasks[i]),paths[i+4]));
    assert(TaskFolderPath(&tasks[12])&&!wcscmp(TaskFolderPath(&tasks[12]),paths[17]));
    assert(TaskFolderPath(&tasks[13])&&!wcscmp(TaskFolderPath(&tasks[13]),paths[18]));
    assert(TaskFolderPath(&tasks[14])&&!wcscmp(TaskFolderPath(&tasks[14]),paths[16]));
    assert(g_folder_binding_loading&&!tasks[13].folder_checked_at);
    SetWindowPos(g_widget_folder_details,NULL,30000,30000,820,310,SWP_NOZORDER|SWP_NOACTIVATE);
    ShowWindow(g_widget_folder_details,SW_SHOWNOACTIVATE);
    CheckVisibleTaskFolders();assert(g_task_folder_probe_pending);
    drain_widget_folder_probe();
    assert(!g_folder_binding_loading&&tasks[13].folder_checked_at&&"The initial check includes rows below the fold");
    ShowWindow(g_widget_folder_details,SW_HIDE);
    FolderDiscovery *catalogue=g_folder_discovery;
    g_folder_discovery_due=0;QueueFolderDiscovery();complete_folder_discovery();
    assert(g_folder_discovery==catalogue&&"An unchanged scan must keep the existing folder catalogue");
    assert(CreateDirectoryW(paths[12],NULL));
    g_folder_discovery_due=0;QueueFolderDiscovery();complete_folder_discovery();
    assert(!TaskFolderPath(&tasks[7])&&tasks[7].folder_ambiguous&&TaskFolderPath(&tasks[8]));
    HWND matches_list=FolderBindingList();
    int ambiguous_row=FindFolderBindingRow(matches_list,tasks[7].key);
    assert(ambiguous_row>=0);
    ListView_SetItemState(matches_list,ambiguous_row,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    assert(g_folder_selection_warning&&GetWindowTextLengthW(GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_HELP)));
    FolderDiscoveryMatches choices=FindTaskFolderMatches(g_folder_discovery,&tasks[7]);
    assert(choices.count==2&&!wcscmp(choices.items[0]->name,names[12])&&!wcscmp(choices.items[1]->name,names[9]));
    tray_test_menu_result=1;
    EditFolderBinding(g_widget_folder_details,ambiguous_row);
    tray_test_menu_result=0;
    assert(TaskFolderPath(&tasks[7])&&!wcscmp(TaskFolderPath(&tasks[7]),paths[12])&&!tasks[7].folder_automatic);
    assert(SaveTaskFolder(tasks[7].key,NULL)&&tasks[7].folder_ambiguous);
    UpdateOpenFolderBindings(g_window,L"");
    ListView_GetItemText(FolderBindingList(),0,FOLDER_PATH,displayed,_countof(displayed));
    assert(!displayed[0]&&!wcscmp(TaskFolderPath(&tasks[0]),paths[0]));
    UpdateOpenFolderBindings(g_window,root);
    ListView_GetItemText(FolderBindingList(),0,FOLDER_PATH,displayed,_countof(displayed));
    assert(!wcscmp(displayed,paths[0]));
    assert(SaveTaskFolder(L"DEMO-12345",NULL)&&tasks[1].folder_automatic&&!wcscmp(TaskFolderPath(&tasks[1]),paths[1]));
    g_folder_discovery_root[0]=0;LoadFolderDiscoveryRoot();assert(!wcscmp(g_folder_discovery_root,root));
    assert(SaveFolderDiscoveryRoot(root,FALSE)&&!TaskFolderPath(&tasks[0])&&!TaskFolderPath(&tasks[1]));
    assert(!g_folder_discovery&&!g_folder_discovery_root[0]&&!g_folder_saved_enabled);
    LoadFolderDiscoveryRoot();QueueFolderDiscovery();
    assert(!wcscmp(g_folder_saved_root,root)&&!g_folder_discovery_pending&&!g_folder_discovery_root[0]);
    assert(WritePrivateProfileStringW(L"FolderDiscovery",L"Enabled",NULL,g_settings_path));
    LoadFolderDiscoveryRoot();assert(!g_folder_saved_enabled&&!g_folder_discovery_root[0]&&!wcscmp(root,g_folder_saved_root));
    assert(SaveFolderDiscoveryRoot(L"",FALSE));
    OpenFolderBindings(g_window,L"");
    assert(g_widget_folder_details&&FolderBindingList()&&ListView_GetItemCount(FolderBindingList())==_countof(tasks));
    HWND list=FolderBindingList();
    SetWindowPos(g_widget_folder_details,NULL,0,0,820,310,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    ListView_SetItemState(list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    SetFolderBindingTop(list,2);
    int top=ListView_GetTopIndex(list);
    assert(top>0&&ListView_GetNextItem(list,-1,LVNI_SELECTED)==0);
    RefreshWidgetFolderDetailsRows();
    assert(ListView_GetTopIndex(list)==top&&ListView_GetNextItem(list,-1,LVNI_SELECTED)==0&&
        "Refreshing folder availability must not scroll back to the selected task");
    SendMessageW(list,WM_VSCROLL,SB_LINEUP,0);
    int scrolled=ListView_GetTopIndex(list);
    assert(scrolled<top);
    RequestFolderBindingRefresh();
    assert(g_folder_refresh_pending&&ListView_GetTopIndex(list)==scrolled);
    g_folder_scrolled_at=0;SendMessageW(list,WM_TIMER,FOLDER_REFRESH_TIMER,0);
    assert(!g_folder_refresh_pending&&ListView_GetTopIndex(list)==scrolled);
    NMLISTVIEW sort={.hdr={.hwndFrom=list,.idFrom=WIDGET_DETAILS_LIST,.code=LVN_COLUMNCLICK},.iSubItem=FOLDER_ISSUE};
    SendMessageW(g_widget_folder_details,WM_NOTIFY,WIDGET_DETAILS_LIST,(LPARAM)&sort);
    assert(g_folder_sort_ascending&&FolderBindingTask(list,0)==2);
    SendMessageW(g_widget_folder_details,WM_NOTIFY,WIDGET_DETAILS_LIST,(LPARAM)&sort);
    assert(!g_folder_sort_ascending&&FolderBindingTask(list,0)==1);
    assert(FolderBindingTask(list,ListView_GetNextItem(list,-1,LVNI_SELECTED))==0);
    ListView_GetItemText(list,0,FOLDER_ROW_NUMBER,displayed,_countof(displayed));
    assert(!wcscmp(displayed,L"1"));
    HWND incoming=GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_INCOMING);
    HWND outgoing=GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_OUTGOING);
    SendMessageW(outgoing,BM_CLICK,0,0);
    assert(ListView_GetItemCount(list)==2&&FolderBindingTask(list,0)==0&&FolderBindingTask(list,1)==2);
    SendMessageW(incoming,BM_CLICK,0,0);
    assert(ListView_GetItemCount(list)==0);
    SendMessageW(outgoing,BM_CLICK,0,0);
    assert(ListView_GetItemCount(list)==2&&FolderBindingTask(list,0)==1&&FolderBindingTask(list,1)==2);
    SendMessageW(incoming,BM_CLICK,0,0);
    assert(ListView_GetItemCount(list)==_countof(tasks)&&FolderBindingTask(list,0)==1);
    SetWindowTextW(GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_SEARCH),L"story week");
    assert(ListView_GetItemCount(FolderBindingList())==1&&FolderBindingTask(FolderBindingList(),0)==4);
    assert(SaveTaskFolder(L"DEMO-1",paths[5]));
    int story=4;
    tasks[4].folder_recheck=FALSE;tasks[4].folder_checked_at=GetTickCount64();UpdateFolderBindingStatuses(&story,1,FALSE);
    wchar_t status[64];ListView_GetItemText(FolderBindingList(),0,FOLDER_STATUS,status,_countof(status));assert(status[0]==L'✓');
    tasks[4].folder_unavailable=TRUE;UpdateFolderBindingStatuses(&story,1,TRUE);
    ListView_GetItemText(FolderBindingList(),0,FOLDER_STATUS,status,_countof(status));assert(status[0]==L'×');
    assert(SaveTaskFolder(L"DEMO-1",NULL));DestroyWindow(g_widget_folder_details);
    g_tasks=NULL;g_task_count=0;g_snapshot=(JiraSnapshot){0};
    assert(DeleteFileW(paths[file_index]));
    for(int i=0;i<file_index;i++)assert(RemoveDirectoryW(paths[i]));
    assert(RemoveDirectoryW(root));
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
    desktop_widget_show_desktop_contract();
    desktop_widget_visibility_contract();
    desktop_widget_history_contract();
    desktop_widget_occlusion_contract();
    widget_activity_navigation_contract();
    desktop_widget_resize_contract();
    folder_discovery_contract(temp);
    DestroyWindow(g_window);DeleteFileW(g_settings_path);
    puts("Tray and widget: visibility, Show Desktop, docking, timer and notification history passed");return 0;
}
