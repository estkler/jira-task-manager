#include <windows.h>
#include <assert.h>
#include <stdio.h>
static ULONGLONG input_now;
static SYSTEMTIME input_local={.wYear=2026,.wMonth=10,.wDay=29,.wHour=18};
static void WINAPI InputClock(LPFILETIME value){ULARGE_INTEGER n;n.QuadPart=input_now;value->dwLowDateTime=n.LowPart;value->dwHighDateTime=n.HighPart;}
static void WINAPI InputLocal(LPSYSTEMTIME value){*value=input_local;}
static BOOL InputNoAccount(void){return FALSE;}
static BOOL InputNoUrl(wchar_t *url,size_t count){if(count)url[0]=0;return FALSE;}
static BOOL WINAPI InputMenu(HMENU,UINT,int,int,int,HWND,const RECT*);
static int menu_count,menu_result;
static int stamp_moves,stamp_texts;static BOOL stamp_copies;
static BOOL stamp_probe;
static HWND stamp_window;static BOOL stamp_invalidated;
static HWND countdown_probe;
static unsigned countdown_writes;
static wchar_t countdown_at_write[96];
static BOOL WINAPI InputWriteProfile(LPCWSTR section,LPCWSTR key,LPCWSTR value,LPCWSTR path){
    if(countdown_probe&&countdown_writes++==0)
        GetWindowTextW(countdown_probe,countdown_at_write,_countof(countdown_at_write));
    return WritePrivateProfileStringW(section,key,value,path);
}
static BOOL WINAPI InputInvalidate(HWND window,const RECT *rect,BOOL erase){
    if(stamp_probe&&window==stamp_window&&!rect)stamp_invalidated=TRUE;
    return InvalidateRect(window,rect,erase);
}
#define GetSystemTimeAsFileTime InputClock
#define GetLocalTime InputLocal
#define JiraHasAccount InputNoAccount
#define JiraGetUrl InputNoUrl
#define TrackPopupMenu InputMenu
#define InvalidateRect InputInvalidate
#define WritePrivateProfileStringW InputWriteProfile
#include "native.c"
static BOOL WINAPI InputMenu(HMENU menu,UINT flags,int x,int y,int reserved,HWND owner,const RECT *rect){
    if(owner&&owner==g_week_window){
        assert(GetMenuItemID(menu,0)==1);
        for(int i=0;i<GetMenuItemCount(menu);i++)if(GetMenuItemID(menu,i)==menu_result)return menu_result;
        assert(!menu_result);return 0;
    }
    (void)x;(void)y;(void)reserved;(void)rect;assert(owner==g_window&&(flags&TPM_RETURNCMD));menu_count++;
    assert(GetMenuItemCount(menu)==4);
    const UINT ids[]={IDM_TIMER_RESET,IDM_TIMER_DURATION,IDC_WEEK,IDM_TIMER_PORTAL};
    for(int i=0;i<4;i++){
        MENUITEMINFOW item={.cbSize=sizeof(item),.fMask=MIIM_DATA};assert(GetMenuItemID(menu,i)==ids[i]&&GetMenuItemInfoW(menu,i,TRUE,&item));
        PopupItem *data=(PopupItem*)item.dwItemData;assert(data&&data->plain);
        const wchar_t *label=i==3?(g_russian?L"Анализ рабочего времени ↗":L"Work time analysis ↗"):
            i==2?(g_russian?L"Статистика…":L"Statistics…"):
            i==1?(g_russian?L"Длительность рабочего дня":L"Workday length"):
            (g_russian?L"Изменить начало дня…":L"Change start time…");
        if(i==1){
            wchar_t expected[80];unsigned minutes=WorkdayDurationMinutes();
            swprintf(expected,_countof(expected),L"%ls (%02u:%02u)…",label,minutes/60,minutes%60);
            assert(!wcscmp(data->text,expected));
        }else assert(!wcscmp(data->text,label));
    }return menu_result;
}
static LRESULT CALLBACK InputProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp){
    if(message==WM_CREATE){g_window=window;CreateControls();return 0;}
    if(message==WM_DESTROY)return 0;
    return WindowProcedure(window,message,wp,lp);
}
static LRESULT CALLBACK StampProbe(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    if(stamp_probe&&message==WM_WINDOWPOSCHANGING){WINDOWPOS *position=(WINDOWPOS*)lp;stamp_moves++;if(!(position->flags&SWP_NOCOPYBITS))stamp_copies=TRUE;}
    if(stamp_probe&&message==WM_SETTEXT)stamp_texts++;
    return DefSubclassProc(window,message,wp,lp);
}
static ULONGLONG StampPixels(void){
    RECT rect;GetClientRect(g_updated,&rect);HDC dc=CreateCompatibleDC(NULL);void *pixels;BITMAPINFO info={0};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=rect.right;info.bmiHeader.biHeight=-rect.bottom;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,NULL,0);assert(bitmap);
    HGDIOBJ old=SelectObject(dc,bitmap);size_t bytes=(size_t)rect.right*rect.bottom*4;memset(pixels,0x7f,bytes);
    DRAWITEMSTRUCT draw={.CtlID=IDC_UPDATED,.hwndItem=g_updated,.hDC=dc,.rcItem=rect};DrawUpdatedLabel(&draw);GdiFlush();
    ULONGLONG hash=1469598103934665603ULL;for(size_t i=0;i<bytes;i++)hash=(hash^((BYTE*)pixels)[i])*1099511628211ULL;
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);return hash;
}
static void footer_stability(void){
    g_jira_busy=g_jira_stale=g_status_sync_warning=FALSE;g_updated_time=(SYSTEMTIME){.wYear=2026,.wMonth=11,.wDay=5,.wHour=15,.wMinute=48,.wSecond=18};
    SYSTEMTIME updated=g_updated_time;g_workday_started=input_now-3723ULL*10000000;ULONGLONG start=g_workday_started;
    SetWindowSubclass(g_updated,StampProbe,99,0);
    stamp_window=g_updated;
    WNDCLASSW settings_class={.lpfnWndProc=SettingsProcedure,.hInstance=g_instance,.lpszClassName=L"FooterSettingsFixture"};RegisterClassW(&settings_class);
    for(int dpi=96;dpi<=192;dpi+=48)for(int density=0;density<2;density++)for(int ru=0;ru<2;ru++)for(int dark=0;dark<2;dark++){
        g_dpi=dpi;g_density=density;g_russian=ru;g_dark=dark;UpdateFonts();RecreateBrushes();
        SetWindowPos(g_window,NULL,0,0,D(510),D(550),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);g_footer_right=0;
        g_timer_countdown=g_bar_time=FALSE;UpdateTimer();LayoutFooterControls(D(510),D(550));RECT baseline;GetWindowRect(g_updated,&baseline);
        RECT link;GetWindowRect(g_plan_button,&link);assert(link.right-link.left>D(32)&&link.right<baseline.left);
        wchar_t caption[128],actual[128];GetWindowTextW(g_updated,caption,128);
        ULONGLONG pixels=StampPixels();
        for(int mode=0;mode<6;mode++){
            g_bar_time=mode%3==1;g_timer_countdown=mode%3==2;UpdateTimer();stamp_moves=stamp_texts=0;stamp_copies=stamp_invalidated=FALSE;stamp_probe=TRUE;
            LayoutFooterControls(D(510),D(550));stamp_probe=FALSE;
            RECT after;GetWindowRect(g_updated,&after);GetWindowTextW(g_updated,actual,128);
            RECT plan,timer;GetWindowRect(g_plan_button,&plan);GetWindowRect(g_timer,&timer);
            assert(timer.right==plan.left&&plan.right<after.left&&plan.right-plan.left==link.right-link.left);
            assert(EqualRect(&baseline,&after)&&"Timer display mode must not move or resize the last-updated region");
            assert(!wcscmp(caption,actual)&&"Timer display mode must not change the last-updated caption");
            assert(StampPixels()==pixels&&"Timestamp rendering must remain pixel-identical across timer formats");
            assert(stamp_moves>0&&!stamp_copies&&"Owner-drawn footer moves must discard copied pixels");
            assert(stamp_invalidated&&"The entire timestamp must be invalidated after layout, even when its offscreen parent is hidden");
            stamp_texts=0;stamp_probe=TRUE;UpdateLastUpdated();stamp_probe=FALSE;
            assert(stamp_texts<=1&&"A refresh-label update must publish only its final fitted caption");
        }
        GetWindowRect(g_plan_button,&link);
        BeginWorkdayEdit(WORKDAY_EDIT_DURATION);
        RECT editor,editing_link;GetWindowRect(g_start_edit,&editor);GetWindowRect(g_plan_button,&editing_link);
        assert(editor.right==editing_link.left&&editing_link.right<baseline.left);
        EndWorkdayEdit();GetWindowRect(g_plan_button,&editing_link);
        if(!EqualRect(&link,&editing_link))fprintf(stderr,"dpi %d density %d original %ld,%ld..%ld,%ld after %ld,%ld..%ld,%ld\n",dpi,density,link.left,link.top,link.right,link.bottom,editing_link.left,editing_link.top,editing_link.right,editing_link.bottom);
        assert(EqualRect(&link,&editing_link));
        RECT outer=SettingsOuterRect();HWND settings=CreateWindowW(settings_class.lpszClassName,L"",WS_CAPTION|WS_SYSMENU,30000,30000,outer.right-outer.left,outer.bottom-outer.top,g_window,NULL,g_instance,NULL);assert(settings);
        SendMessageW(settings,WM_COMMAND,IDCANCEL,0);assert(!IsWindow(settings));
        RECT after;GetWindowRect(g_updated,&after);GetWindowTextW(g_updated,actual,128);
        assert(EqualRect(&baseline,&after)&&!wcscmp(caption,actual)&&"Closing unchanged Settings must not alter the timestamp");
        assert(StampPixels()==pixels&&"Settings Cancel must not change timestamp pixels");
        assert(g_workday_started==start&&!memcmp(&updated,&g_updated_time,sizeof(updated)));
    }
    g_russian=TRUE;g_status_sync_warning=TRUE;UpdateLastUpdated();wchar_t state[128];GetWindowTextW(g_updated,state,128);assert(wcsstr(state,L"статусы не подтверждены"));
    g_status_sync_warning=FALSE;g_completion_notice_until=GetTickCount64()+10000;wcscpy_s(g_completion_notice,128,L"Fixture completion notice");UpdateLastUpdated();GetWindowTextW(g_updated,state,128);assert(!wcscmp(state,L"Fixture completion notice"));
    g_completion_notice_until=0;g_jira_stale=TRUE;UpdateLastUpdated();GetWindowTextW(g_updated,state,128);assert(wcsstr(state,L"15:48"));
    JiraConnection failure={.connection_failed=TRUE};
    g_sync_failure=RefreshFailure(&failure);StaleCaption(state,1000);assert(wcsstr(state,L"Нет связи")&&wcsstr(state,L"15:48"));
    failure.response_status=401;g_sync_failure=RefreshFailure(&failure);StaleCaption(state,1000);assert(wcsstr(state,L"токен"));
    failure.response_status=403;g_sync_failure=RefreshFailure(&failure);StaleCaption(state,1000);assert(wcsstr(state,L"нет доступа"));
    failure.response_status=429;g_sync_failure=RefreshFailure(&failure);g_russian=FALSE;
    StaleCaption(state,1000);assert(wcsstr(state,L"rate limit")&&wcsstr(state,L"15:48"));
    g_russian=TRUE;g_sync_failure=SYNC_FAILED;
    g_jira_stale=FALSE;RemoveWindowSubclass(g_updated,StampProbe,99);g_jira_busy=TRUE;UpdateLastUpdated();GetWindowTextW(g_updated,state,128);assert(wcsstr(state,L"загрузка"));
    puts("Last-updated geometry, caption and pixels stay independent of timer modes and Settings Cancel; Jira state priority preserved");
}
static void timer_input(void){
    for(int language=0;language<2;language++){
        g_russian=language;g_timer_countdown=g_bar_time=FALSE;g_workday_started=input_now-(ULONGLONG)3723*10000000;ULONGLONG start=g_workday_started;UpdateTimer();
        assert(SaveSettings());
        wchar_t text[128];GetWindowTextW(g_timer,text,128);assert(!wcscmp(text,L"01:02:03"));
        int menus=menu_count;SendMessageW(g_timer,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(3,3));SendMessageW(g_timer,WM_RBUTTONUP,0,MAKELPARAM(3,3));
        assert(!g_timer_countdown&&!g_bar_time&&menu_count==menus+1);
        SendMessageW(g_timer,WM_CONTEXTMENU,(WPARAM)g_timer,MAKELPARAM(3,3));assert(menu_count==menus+1);
        SendMessageW(g_timer,WM_CONTEXTMENU,(WPARAM)g_timer,MAKELPARAM(-1,-1));assert(menu_count==menus+2);
        menus=menu_count;
        SendMessageW(g_window,WM_COMMAND,MAKEWPARAM(IDC_TIMER,BN_CLICKED),(LPARAM)g_timer);
        assert(!g_bar_time&&g_timer_countdown&&"Left click must start the clock countdown directly");
        assert(menu_count==menus&&g_workday_started==start&&GetPrivateProfileIntW(L"Timer",L"Format",2,g_settings_path)==0);
        GetWindowTextW(g_timer,text,128);assert(!wcscmp(text,L"07:57:57"));
        g_timer_countdown=FALSE;LoadSettings();assert(!g_bar_time&&g_timer_countdown&&g_workday_started==start);
        SendMessageW(g_window,WM_COMMAND,MAKEWPARAM(IDC_TIMER,BN_CLICKED),(LPARAM)g_timer);
        assert(!g_bar_time&&!g_timer_countdown&&g_workday_started==start&&GetPrivateProfileIntW(L"Timer",L"Format",2,g_settings_path)==0);
        GetWindowTextW(g_timer,text,128);assert(!wcscmp(text,L"01:02:03"));
        SendMessageW(g_window,WM_COMMAND,MAKEWPARAM(IDC_TIMER,BN_CLICKED),(LPARAM)g_timer);assert(g_timer_countdown);
        SendMessageW(g_theme,WM_RBUTTONUP,0,MAKELPARAM(3,3));assert(g_timer_countdown&&!g_bar_time);
        menus=menu_count;SendMessageW(g_timer,WM_RBUTTONUP,0,MAKELPARAM(3,3));
        assert(menu_count==menus+1&&g_timer_countdown&&!g_bar_time&&g_workday_started==start);
        g_workday_started=0;SendMessageW(g_timer,WM_RBUTTONUP,0,MAKELPARAM(3,3));assert(!g_workday_started);
    }
}
static void click_timer(WPARAM keys){
    SendMessageW(g_timer,WM_LBUTTONDOWN,keys|MK_LBUTTON,MAKELPARAM(3,3));
    SendMessageW(g_timer,WM_LBUTTONUP,keys,MAKELPARAM(3,3));
}
static void footer_countdown(void){
    g_russian=TRUE;
    g_workday_started=input_now-6ULL*3600*10000000;
    SaveSettings();
    UpdateTimer();
    LayoutControls(740,550);
    wchar_t text[96];GetWindowTextW(g_timer,text,_countof(text));assert(!wcscmp(text,L"06:00:00"));
    SendMessageW(g_timer,WM_MOUSEMOVE,MK_CONTROL,MAKELPARAM(3,3));
    GetWindowTextW(g_timer,text,_countof(text));assert(!wcscmp(text,L"06:00:00"));
    countdown_probe=g_timer;countdown_writes=0;
    click_timer(0);
    countdown_probe=NULL;
    assert(!wcscmp(countdown_at_write,L"03:00:00")&&"The countdown must be displayed before any profile write");
    assert(countdown_writes==1&&"Changing direction only writes the countdown preference");
    GetWindowTextW(g_timer,text,_countof(text));
    assert(!wcscmp(text,L"03:00:00")&&"A plain left click on the main timer switches to countdown");
    SendMessageW(g_timer,WM_MOUSELEAVE,0,0);
    input_now+=10000000;
    LoadSettings();UpdateTimer();
    GetWindowTextW(g_timer,text,_countof(text));assert(!wcscmp(text,L"02:59:59"));
    assert(wcsstr(TimerTooltipText(),L"Осталось 02:59:59"));
    click_timer(0);
    GetWindowTextW(g_timer,text,_countof(text));assert(!wcscmp(text,L"06:00:01"));
    g_bar_time=TRUE;
    click_timer(0);assert(TimerShowsProgress()&&g_timer_countdown);
    GetWindowTextW(g_timer,text,_countof(text));assert(!wcscmp(text,L"33%"));
    click_timer(0);assert(TimerShowsProgress()&&!g_timer_countdown);
    g_bar_time=FALSE;click_timer(0);
    ULONGLONG start=g_workday_started;
    g_workday_duration_date=WorkdayDateKey(&input_local);g_workday_duration_minutes=360;
    UpdateTimer();GetWindowTextW(g_timer,text,_countof(text));assert(!wcscmp(text,L"00:00:00")&&!TimerShowsOverrun());
    g_workday_duration_date=0;
    click_timer(0);assert(!TimerShowsProgress()&&!g_timer_countdown&&g_workday_started==start);
    input_now-=10000000;
}
static void timer_duration(void){
    g_russian=TRUE;g_timer_countdown=g_bar_time=FALSE;
    g_workday_started=input_now-6ULL*60*60*10000000;
    ULONGLONG start=g_workday_started;
    SaveSettings();
    UpdateTimer();assert(WorkdayDurationMinutes()==540&&g_timer_bar_amount==666&&!g_timer_overrun);
    menu_result=IDM_TIMER_DURATION;
    SendMessageW(g_timer,WM_RBUTTONUP,0,MAKELPARAM(3,3));
    wchar_t text[16];GetWindowTextW(g_start_edit,text,_countof(text));
    assert(g_workday_edit==WORKDAY_EDIT_DURATION&&!wcscmp(text,L"09:00"));
    SetWindowTextW(g_start_edit,L"9:01");SendMessageW(g_start_edit,WM_KEYDOWN,VK_RETURN,0);
    assert(g_workday_edit==WORKDAY_EDIT_DURATION&&WorkdayDurationMinutes()==540);
    SetWindowTextW(g_start_edit,L"6:30");SendMessageW(g_start_edit,WM_KEYDOWN,VK_RETURN,0);
    assert(!g_workday_edit&&WorkdayDurationMinutes()==390&&g_workday_started==start&&g_timer_bar_amount==923);
    assert(wcsstr(TimerTooltipText(),L"06:30"));
    LoadSettings();assert(WorkdayDurationMinutes()==390&&g_workday_started==start);
    SendMessageW(g_timer,WM_RBUTTONUP,0,MAKELPARAM(3,3));
    SetWindowTextW(g_start_edit,L"05:00");SendMessageW(g_start_edit,WM_KEYDOWN,VK_RETURN,0);
    assert(g_timer_overrun&&g_timer_bar_amount==1000&&g_workday_started==start);
    SendMessageW(g_timer,WM_RBUTTONUP,0,MAKELPARAM(3,3));
    SetWindowTextW(g_start_edit,L"04:00");SendMessageW(g_start_edit,WM_KEYDOWN,VK_ESCAPE,0);
    assert(WorkdayDurationMinutes()==300);
    input_local.wDay++;input_now+=24ULL*60*60*10000000;
    UpdateTimer();assert(!g_workday_started&&WorkdayDurationMinutes()==540&&!g_timer_overrun);
    LoadSettings();assert(WorkdayDurationMinutes()==540);
    input_local.wDay--;input_now-=24ULL*60*60*10000000;
    g_workday_duration_date=0;menu_result=0;
}
static void footer_timestamp_fit(void)
{
    g_jira_busy=g_jira_stale=FALSE;g_updated_time=(SYSTEMTIME){.wYear=2026,.wMonth=11,.wDay=5,.wHour=15,.wMinute=48,.wSecond=18};
    SYSTEMTIME before=g_updated_time;
    for(int dpi=96;dpi<=192;dpi+=48)for(int density=0;density<2;density++)for(int ru=0;ru<2;ru++){
        g_dpi=dpi;g_density=density;g_russian=ru;UpdateFonts();
        for(int width=300;width<=650;width++){
            SetWindowPos(g_window,NULL,0,0,D(width),D(550),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            g_workday_started=input_now-3723ULL*10000000;g_bar_time=FALSE;UpdateTimer();
            for(int mode=0;mode<2;mode++){
                /* Input persistence is covered above; sweep geometry without thousands of INI writes. */
                g_timer_countdown=mode;UpdateTimer();g_footer_right=0;LayoutFooterControls(D(width),D(550));
                RECT control;GetClientRect(g_updated,&control);RECT actual=UpdatedTextRect(control);
                RECT plan,timer,updated;GetWindowRect(g_plan_button,&plan);GetWindowRect(g_timer,&timer);GetWindowRect(g_updated,&updated);
                assert(timer.right<=plan.left&&plan.right<updated.left&&plan.right-plan.left>=D(32));
                HDC dc=GetDC(g_window);HGDIOBJ old=SelectObject(dc,g_small_font);SIZE size,minimum;
                wchar_t text[128];GetWindowTextW(g_updated,text,128);GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);
                GetTextExtentPoint32W(dc,L"15:48:18",8,&minimum);SelectObject(dc,old);ReleaseDC(g_window,dc);
                if(actual.right-actual.left>=minimum.cx){
                    if(size.cx>actual.right-actual.left)fprintf(stderr,"Timestamp clipped: dpi=%d density=%d ru=%d width=%d text=%ls measured=%ld actual=%ld\n",dpi,density,ru,width,text,size.cx,actual.right-actual.left);
                    assert(size.cx<=actual.right-actual.left&&"Format switching must keep all timestamp digits inside the actual padded draw rectangle");
                    assert(wcsstr(text,L"15:48:18"));
                }
                assert(!memcmp(&before,&g_updated_time,sizeof(before))&&"Changing timer format must not change the last refresh time");
            }
        }
    }
    g_jira_busy=TRUE;puts("Timer format preserves full timestamp at all footer width boundaries");
}
static void move_at(int x,int y){SendMessageW(g_list,WM_MOUSEMOVE,0,MAKELPARAM(x,y));}
static void row_input(void){
    TaskItem tasks[]={
        {.key=L"HOVER-1",.summary=L"First",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"HOVER-2",.summary=L"Second",.status=STATUS_HOLD,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=2;g_tab=1;g_sort_column=-1;
    for(int dpi=96;dpi<=192;dpi+=48)for(int density=0;density<2;density++)for(int dark=0;dark<2;dark++){
        g_dpi=dpi;g_density=density;g_dark=dark;UpdateFonts();RecreateBrushes();SetWindowPos(g_window,NULL,30000,30000,D(740),D(550),SWP_NOZORDER|SWP_NOACTIVATE);
        LayoutControls(D(740),D(550));RefreshTaskList();
        int widths[]={26,100,160,20,120};for(int col=0;col<5;col++)ListView_SetColumnWidth(g_list,col,D(widths[col]));
        RECT client;GetClientRect(g_list,&client);RECT last={0};
        for(int row=0;row<2;row++){
            RECT bounds;assert(ListView_GetItemRect(g_list,row,&bounds,LVIR_BOUNDS));assert(bounds.right<client.right-D(30));int y=(bounds.top+bounds.bottom)/2;
            move_at(client.right-1,y);assert(g_hover_row==row&&"Free space beyond the last column must hover the same full row");
            assert(!g_hover_status&&!g_hover_key&&!g_hover_note&&!g_hover_comment);
            HDC dc=CreateCompatibleDC(NULL);BITMAPINFO info={0};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=client.right;info.bmiHeader.biHeight=-client.bottom;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void *pixels;
            HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,NULL,0);assert(bitmap);HGDIOBJ old=SelectObject(dc,bitmap);
            NMLVCUSTOMDRAW draw={0};draw.nmcd.dwDrawStage=CDDS_ITEMPREPAINT;draw.nmcd.dwItemSpec=row;draw.nmcd.hdc=dc;assert(DrawListCustom(&draw)==CDRF_SKIPDEFAULT);
            assert(GetPixel(dc,client.right-1,y)==(dark?RGB(33,37,43):RGB(247,249,251))&&"Hover background must actually reach the right edge");
            SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
            RECT pill;assert(StatusPillRectForRow(row,&pill));move_at((pill.left+pill.right)/2,y);assert(g_hover_row==row&&g_hover_status);
            RECT title;assert(ListView_GetSubItemRect(g_list,row,2,LVIR_BOUNDS,&title));
            move_at(title.left+D(15),y);SetCursor(LoadCursorW(NULL,IDC_ARROW));
            SendMessageW(g_list,WM_SETCURSOR,(WPARAM)g_list,MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
            assert(GetCursor()==LoadCursorW(NULL,IDC_HAND)&&"Task title must advertise its click action with a hand cursor");
            SendMessageW(g_list,WM_MOUSELEAVE,0,0);SetCursor(LoadCursorW(NULL,IDC_ARROW));
            SendMessageW(g_list,WM_SETCURSOR,(WPARAM)g_list,MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
            assert(GetCursor()!=LoadCursorW(NULL,IDC_HAND)&&"Leaving the title must clear the link cursor");
            move_at(client.right-1,y);assert(g_hover_row==row&&!g_hover_status);
            move_at(client.right,y);assert(g_hover_row==-1);move_at(-1,y);assert(g_hover_row==-1);last=bounds;
        }
        move_at(client.right-1,last.bottom+D(4));assert(g_hover_row==-1);
        RECT first;assert(ListView_GetItemRect(g_list,0,&first,LVIR_BOUNDS));
        move_at(client.right-1,first.top>0?first.top-1:-1);assert(g_hover_row==-1);
        move_at(client.right-1,(last.top+last.bottom)/2);SendMessageW(g_list,WM_MOUSELEAVE,0,0);assert(g_hover_row==-1);
    }g_tasks=NULL;g_task_count=0;
}
int main(int argc,char **argv){
    FILETIME local,utc;assert(SystemTimeToFileTime(&input_local,&local)&&LocalFileTimeToFileTime(&local,&utc));ULARGE_INTEGER value={.LowPart=utc.dwLowDateTime,.HighPart=utc.dwHighDateTime};input_now=value.QuadPart;
    g_instance=GetModuleHandleW(NULL);g_dpi=96;g_jira_busy=TRUE;
    INITCOMMONCONTROLSEX controls={sizeof(controls),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};assert(InitCommonControlsEx(&controls));
    wchar_t temp[MAX_PATH];assert(GetTempPathW(MAX_PATH,temp)&&GetTempFileNameW(temp,L"tri",0,g_settings_path));
    WNDCLASSW cls={.lpfnWndProc=InputProcedure,.hInstance=g_instance,.lpszClassName=L"TimerRowInputFixture"};assert(RegisterClassW(&cls));
    HWND window=CreateWindowW(cls.lpszClassName,L"",WS_POPUP,30000,30000,740,550,NULL,NULL,g_instance,NULL);assert(window);
    if(argc<2||!strcmp(argv[1],"timer")){footer_countdown();timer_input();timer_duration();footer_stability();footer_timestamp_fit();}
    if(argc<2||!strcmp(argv[1],"row"))row_input();
    DestroyWindow(window);assert(DeleteFileW(g_settings_path));puts("Timer clicks, daily duration and full-width row hover passed");return 0;
}
