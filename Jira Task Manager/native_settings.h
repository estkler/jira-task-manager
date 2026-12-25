/* Owned Win32 settings window. Included after the main UI helpers. */
#include "native_refresh_interval.h"
#define WM_ACCOUNT_CHECKED (WM_APP+40)
#define SETTINGS_WIDTH_DIP 430
#define IDC_SETTINGS_DESKTOP_WIDGET 275
#define IDC_SETTINGS_WORKDAY_LABEL 276
#define IDC_SETTINGS_WORKDAY 277
#define IDC_SETTINGS_WORKDAY_SECTION 278
#define IDC_SETTINGS_WORKDAY_HINT 279
#define IDC_SETTINGS_WORKDAY_PERCENT 280
#define IDC_SETTINGS_FOLDER_ROOT 281
#define IDC_SETTINGS_FOLDER_BROWSE 282
#define IDC_SETTINGS_FOLDER_TITLE 283
#define IDC_SETTINGS_FOLDER_HINT 284
#define IDC_SETTINGS_FOLDER_BINDINGS 285
#define IDC_SETTINGS_APPEARANCE 286
#define IDC_SETTINGS_LANGUAGE_LABEL 287
#define IDC_SETTINGS_LANGUAGE 288
#define IDC_SETTINGS_FONT_SIZE_LABEL 289
#define IDC_SETTINGS_FONT_SIZE 290
#define IDC_SETTINGS_SOUND 291
#define IDC_SETTINGS_LISTEN 292
#define IDC_SETTINGS_FOLDER_AUTO 293
enum { GENERAL_APPEARANCE_HEIGHT=86 };
#define SETTINGS_FOLDER_PREVIEW_TIMER 7
#define SETTINGS_HEIGHT_DIP 468 /* Client height, excluding the native caption/frame. */
typedef struct AccountCheck {
    HWND window; wchar_t url[768],token[1201],account[256],error[256]; BOOL ok,replace;
} AccountCheck;
static HWND s_window,s_url,s_token,s_interval,s_note;
static HWND s_general,s_notifications;
static int s_general_scroll,s_notification_scroll;
static HWND SettingsItem(int id)
{
    HWND control=GetDlgItem(s_window,id);
    if(!control&&s_general)control=GetDlgItem(s_general,id);
    if(!control&&s_notifications)control=GetDlgItem(s_notifications,id);
    return control;
}
static BOOL s_replacing_token;
static void UpdateSettingsConnectionCaption(void);
static const wchar_t *SettingsRefreshGuidance(void){return g_russian?
    L"Интервал для обновления задач Jira и проверки версии Tasklet. По умолчанию — 30 минут.":
    L"Interval for refreshing Jira tasks and checking the Tasklet version. Default: 30 minutes.";}
static int SettingsTrayCount(void){return (int)SendMessageW(SettingsItem(213),TBM_GETPOS,0,0);}
static const wchar_t *SettingsTrayLabel(void){return g_russian?L"Задач в меню значка рядом с часами":L"Tasks in the notification area menu";}
static const wchar_t *SettingsWorkdayHint(void){return g_russian?
    L"На сегодня длительность можно изменить в меню таймера.":L"For today only, use the timer menu.";}
static const wchar_t *SettingsWorkdayPercentLabel(void){return g_russian?
    L"Показывать таймер в процентах":L"Show the timer as a percentage";}
static void UpdateSettingsTrayReadout(void)
{
    wchar_t value[16];swprintf(value,_countof(value),L"%d",SettingsTrayCount());
    SetWindowTextW(SettingsItem(263),value);
    SetWindowTextW(SettingsItem(213),SettingsTrayLabel());
}
static int SettingsRefreshMinutes(void){return NativeRefreshIntervalNormalize((int)SendMessageW(s_interval,TBM_GETPOS,0,0));}
static void UpdateSettingsRefreshReadout(void)
{
    wchar_t value[32];swprintf(value,_countof(value),g_russian?L"%d мин":L"%d min",SettingsRefreshMinutes());
    SetWindowTextW(GetDlgItem(s_window,226),value);
    /* Native MSAA exposes this name while retaining the trackbar's keyboard/value provider. */
    SetWindowTextW(s_interval,g_russian?L"Интервал обновления, мин":L"Update interval, min");
}
static HWND s_pages[4][16+5*ALERT_COUNT];static int s_counts[4],s_tab;
enum { ALERT_CHECK_ID=310, ALERT_POPUP_ID=330, ALERT_HEADING=350, ALERT_HINT_ID=360,
    ALERT_SOUND_ID=380, ALERT_LABEL_ID=400, ALERT_GRID_TOP=108 };
static int s_alert_mode[ALERT_COUNT];
static int AlertCheckId(int i){return i==ALERT_TASK?250:i==ALERT_COMMENT?251:i==ALERT_STATUS?261:ALERT_CHECK_ID+i;}
static int AlertCellId(int row,int column){
    return column==0?AlertCheckId(row):(column==1?ALERT_POPUP_ID:ALERT_SOUND_ID)+row;
}

static BOOL FolderAutoChecked(void)
{
    return SendMessageW(SettingsItem(IDC_SETTINGS_FOLDER_AUTO),BM_GETCHECK,0,0)==BST_CHECKED;
}

static const wchar_t *FolderDiscoveryHint(void)
{
    if(!FolderAutoChecked())return g_russian?
        L"Для ручной привязки перетащите папку\nиз Проводника на задачу.":
        L"To link a folder manually, drag it from\nFile Explorer onto the issue.";
    return g_russian?L"Ищем по ключу или названию сначала здесь,\nзатем во вложенных папках.":
        L"We look for the issue key or title here first,\nthen in subfolders.";
}

static void SetFolderDiscoveryCue(void)
{
    SendMessageW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),EM_SETCUEBANNER,FALSE,
        (LPARAM)(g_russian?L"Папка с проектами":L"Projects folder"));
}
static void SetFolderSettingsEnabled(BOOL freeze)
{
    BOOL edit=!freeze&&FolderAutoChecked();
    EnableWindow(SettingsItem(IDC_SETTINGS_FOLDER_AUTO),!freeze);
    EnableWindow(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),edit);
    EnableWindow(SettingsItem(IDC_SETTINGS_FOLDER_BROWSE),edit);
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_HINT),FolderDiscoveryHint());
}
static void UpdateSettingsCheckboxThemes(void)
{
    for(int i=0;i<ALERT_COUNT;i++){
        for(int col=0;col<3;col++)SetWindowTheme(SettingsItem(AlertCellId(i,col)),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    }
    const int ids[]={214,224,225,246,270,IDC_SETTINGS_SOUND,IDC_SETTINGS_DESKTOP_WIDGET,IDC_SETTINGS_WORKDAY_PERCENT,IDC_SETTINGS_FOLDER_AUTO};
    for(int i=0;i<_countof(ids);i++)SetWindowTheme(SettingsItem(ids[i]),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(s_general,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    SetWindowTheme(SettingsItem(IDC_SETTINGS_WORKDAY),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    SetWindowTheme(SettingsItem(IDC_SETTINGS_LANGUAGE),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    SetWindowTheme(SettingsItem(IDC_SETTINGS_FONT_SIZE),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
}
static void LayoutNotificationPage(void);
static void LayoutGeneralPage(void);

static int SettingsComboSelection(int id,int fallback)
{
    LRESULT selection=SendMessageW(SettingsItem(id),CB_GETCURSEL,0,0);
    return selection==0||selection==1?(int)selection:fallback;
}

static void SetSettingsFontSizeOptions(int selection)
{
    HWND font_size=SettingsItem(IDC_SETTINGS_FONT_SIZE);
    SendMessageW(font_size,CB_RESETCONTENT,0,0);
    SendMessageW(font_size,CB_ADDSTRING,0,(LPARAM)(g_russian?L"Обычный":L"Regular"));
    SendMessageW(font_size,CB_ADDSTRING,0,(LPARAM)(g_russian?L"Крупный":L"Large"));
    SendMessageW(font_size,CB_SETCURSEL,selection,0);
}
static void UpdateExclusionScrollBar(void);
static BOOL s_busy,s_connected;
static BOOL s_reload_tasks;
static const wchar_t *SettingsTokenGuidance(void)
{
    if(s_replacing_token)return g_russian?
        L"Введите новый токен. Он заменит текущий после проверки.\r\nСоздать в Jira: Профиль → Personal Access Tokens":
        L"Enter a new token. It replaces the current one after verification.\r\nCreate in Jira: Profile → Personal Access Tokens";
    return g_russian?L"Создать в Jira: Профиль → Personal Access Tokens\r\nСохраняется после проверки · Хранилище Windows":
        L"Create in Jira: Profile → Personal Access Tokens\r\nSaved after verification · Windows Credential Manager";
}
static void UpdateSettingsConnectionCaption(void)
{
    SetWindowTextW(GetDlgItem(s_window,271),g_russian?L"Подключено":L"Connected");
    SetWindowTextW(GetDlgItem(s_window,274),s_replacing_token?(g_russian?L"Отменить замену":L"Cancel replacement"):(g_russian?L"Заменить токен":L"Replace token"));
    SetWindowTextW(GetDlgItem(s_window,218),s_replacing_token?(g_russian?L"Новый токен":L"New token"):L"Personal access token");
    SetWindowTextW(GetDlgItem(s_window,219),SettingsTokenGuidance());
}
static BOOL s_initializing,s_has_account;
static wchar_t s_original_url[768];
static BOOL s_original_startup;
static BOOL s_original_task_alerts,s_original_comment_alerts,s_original_status_alerts,s_original_tab_counts,s_preferences_saved;
static BOOL s_original_sound;
static BOOL s_original_all_tab,s_original_done_tab;
static BOOL s_defaults_staged;
static BOOL s_original_russian;
static BOOL s_original_percent,s_original_widget,s_widget_preview,s_was_dismissed;
static int s_original_density;
static int s_hidden_tab_fallback=-1;

static void ReadSavedAppearance(BOOL *russian,int *density,BOOL *percent)
{
    *russian=s_window?s_original_russian:g_russian;
    *density=s_window?s_original_density:g_density;
    *percent=s_window?s_original_percent:g_bar_time;
}

static void ApplyWorkdayDisplay(unsigned minutes,BOOL percent)
{
    if(g_workday_default_minutes==minutes&&g_bar_time==percent)return;
    g_workday_default_minutes=minutes;
    g_bar_time=percent;
    UpdateTimer();
    RECT client;GetClientRect(g_window,&client);
    LayoutFooterControls(client.right,client.bottom);
    InvalidateRect(g_timer,NULL,FALSE);
}

static void ApplyWidgetPreference(BOOL enabled,BOOL dismissed)
{
    g_desktop_widget_enabled=enabled;
    g_widget_dismissed=dismissed;
    if(enabled&&!dismissed)ShowDesktopWidget();
    else HideDesktopWidget();
}

static void RestoreDisplayPreview(void)
{
    ApplyWorkdayDisplay(g_workday_default_minutes,s_original_percent);
    if(s_widget_preview)ApplyWidgetPreference(s_original_widget,s_was_dismissed);
    s_widget_preview=FALSE;
}

static void ApplySettingsAppearance(BOOL russian,int density)
{
    BOOL language_changed=g_russian!=russian;
    g_russian=russian;
    ApplyInterfaceDensity(density);
    if(!language_changed)return;
    UpdateLanguage();
    ApplyWidgetHistoryAppearance();
    CompletionRefreshEditors();
    RECT client;GetClientRect(g_window,&client);LayoutControls(client.right,client.bottom);
}

static BOOL SaveSettingsAppearance(BOOL russian,int density)
{
    if(russian!=s_original_russian&&
       !WritePrivateProfileStringW(L"Interface",L"Russian",russian?L"1":L"0",g_settings_path))return FALSE;
    if(density!=s_original_density&&
       !WritePrivateProfileStringW(L"Interface",L"InterfaceSize",density?L"1":L"0",g_settings_path)){
        if(russian!=s_original_russian)
            WritePrivateProfileStringW(L"Interface",L"Russian",s_original_russian?L"1":L"0",g_settings_path);
        return FALSE;
    }
    s_original_russian=russian;
    s_original_density=density;
    return TRUE;
}
static void RefreshSettingsPreview(void){
    int previous_tab=g_tab;
    if((!g_show_all_tab&&g_tab==0)||(!g_show_done_tab&&g_tab==2))g_tab=1;
    if(previous_tab!=g_tab)RefreshTaskList();
    UpdateTabLabels();
    HWND controls[]={g_tab_all,g_tab_current,g_tab_done,g_tab_assigned,g_tab_reported,g_list};
    for(int i=0;i<_countof(controls);i++)InvalidateRect(controls[i],NULL,FALSE);
    UpdateTooltips();
    UpdateCommentAttention(GetTickCount64());
}
static void ApplySettingsCheckboxPreview(void){
    if(s_defaults_staged){s_preferences_saved=FALSE;return;}
    g_show_tab_task_counts=SendMessageW(SettingsItem(224),BM_GETCHECK,0,0)==BST_CHECKED;
    g_show_all_tab=SendMessageW(SettingsItem(225),BM_GETCHECK,0,0)==BST_CHECKED;
    g_show_done_tab=SendMessageW(SettingsItem(246),BM_GETCHECK,0,0)==BST_CHECKED;
    if((!g_show_all_tab&&g_tab==0)||(!g_show_done_tab&&g_tab==2))s_hidden_tab_fallback=g_tab;
    g_notifications.tasks=SendMessageW(SettingsItem(250),BM_GETCHECK,0,0)==BST_CHECKED;
    g_notifications.comments=SendMessageW(SettingsItem(251),BM_GETCHECK,0,0)==BST_CHECKED;
    g_notifications.statuses=SendMessageW(SettingsItem(261),BM_GETCHECK,0,0)==BST_CHECKED;
    g_notifications.sound=SendMessageW(SettingsItem(IDC_SETTINGS_SOUND),BM_GETCHECK,0,0)==BST_CHECKED;
    s_preferences_saved=FALSE;RefreshSettingsPreview();
}
static AlertRules ReadAlertRules(void)
{
    AlertRules rules={0};
    for(int i=0;i<ALERT_COUNT;i++){
        if(i>=ALERT_ASSIGN&&SendMessageW(SettingsItem(AlertCheckId(i)),BM_GETCHECK,0,0)!=BST_CHECKED)
            rules.disabled|=ALERT_BIT(i);
        int mode=s_alert_mode[i];
        if(mode==0)rules.feed_only|=ALERT_BIT(i);
        if(mode==1)rules.quiet|=ALERT_BIT(i);
    }
    return rules;
}
static BOOL UpdateSettingsAccountBusy(void){return s_busy;}
static BOOL UpdateSettingsDirty(void){
    if(!s_window||!IsWindow(s_window))return FALSE;wchar_t url[768];
    AlertRules rules=ReadAlertRules();
    if(memcmp(&rules,&g_notifications.rules,sizeof(rules)))return TRUE;
    GetWindowTextW(s_url,url,768);
    wchar_t exclusions[NATIVE_EXCLUDED_EMAILS_CAPACITY],root[TASK_FOLDER_PATH_CAP];
    GetWindowTextW(SettingsItem(252),exclusions,_countof(exclusions));
    GetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),root,_countof(root));
    return (SendMessageW(SettingsItem(270),BM_GETCHECK,0,0)==BST_CHECKED)!=g_pause_when_locked||
        SettingsComboSelection(IDC_SETTINGS_LANGUAGE,g_russian)!=s_original_russian||
        SettingsComboSelection(IDC_SETTINGS_FONT_SIZE,g_density)!=s_original_density||
        ReadWorkdayDuration(SettingsItem(IDC_SETTINGS_WORKDAY))!=g_workday_default_minutes||
        (SendMessageW(SettingsItem(IDC_SETTINGS_WORKDAY_PERCENT),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_percent||
        (SendMessageW(SettingsItem(IDC_SETTINGS_DESKTOP_WIDGET),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_widget||
        wcscmp(exclusions,g_notifications.excluded)||wcscmp(root,g_folder_saved_root)||FolderAutoChecked()!=g_folder_saved_enabled||
        (SendMessageW(SettingsItem(250),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_task_alerts||
        (SendMessageW(SettingsItem(251),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_comment_alerts||
        (SendMessageW(SettingsItem(261),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_status_alerts||
        (SendMessageW(SettingsItem(IDC_SETTINGS_SOUND),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_sound||
        (SendMessageW(SettingsItem(224),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_tab_counts||
        (SendMessageW(SettingsItem(225),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_all_tab||
        (SendMessageW(SettingsItem(246),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_done_tab||
        wcscmp(url,s_original_url)||GetWindowTextLengthW(s_token)>0||SettingsRefreshMinutes()!=g_refresh_minutes||SettingsTrayCount()!=g_tray_task_count||
        (SendMessageW(SettingsItem(214),BM_GETCHECK,0,0)==BST_CHECKED)!=s_original_startup;
}
static HFONT s_font,s_small,s_bold,s_title,s_link_underline;
static int s_about_update_divider_y,s_about_support_divider_y;
static HWND s_hover;
static HANDLE s_thread;
static int S(int value){return MulDiv(value,g_dpi,96);}
#include "native_settings_slider.h"
static RECT SettingsOuterRect(void)
{
    RECT bounds={0,0,S(SETTINGS_WIDTH_DIP),S(SETTINGS_HEIGHT_DIP)};
    if(!AdjustWindowRectExForDpi(&bounds,WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,FALSE,WS_EX_DLGMODALFRAME,g_dpi))
        AdjustWindowRectEx(&bounds,WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,FALSE,WS_EX_DLGMODALFRAME);
    return bounds;
}
static int ClampSettingCoordinate(int value,int minimum,int maximum)
{
    if(maximum<minimum)return minimum;
    return value<minimum?minimum:value>maximum?maximum:value;
}
static POINT SettingsWindowOrigin(RECT owner,RECT work_area,SIZE settings_size)
{
    int gap=S(2),max_x=work_area.right-settings_size.cx,max_y=work_area.bottom-settings_size.cy;
    POINT origin={0};
    origin.y=ClampSettingCoordinate(owner.top,work_area.top,max_y);
    if(owner.right+gap+settings_size.cx<=work_area.right){origin.x=owner.right+gap;return origin;}
    if(owner.left-gap-settings_size.cx>=work_area.left){origin.x=owner.left-gap-settings_size.cx;return origin;}
    origin.x=ClampSettingCoordinate(owner.left,work_area.left,max_x);
    if(owner.bottom+gap+settings_size.cy<=work_area.bottom){origin.y=owner.bottom+gap;return origin;}
    if(owner.top-gap-settings_size.cy>=work_area.top){origin.y=owner.top-gap-settings_size.cy;return origin;}
    origin.x=ClampSettingCoordinate(owner.right+gap,work_area.left,max_x);
    return origin;
}
static BOOL VisibleWindowFrame(HWND window,RECT *frame)
{
    if(SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,frame,sizeof(*frame))))return TRUE;
    return GetWindowRect(window,frame);
}
static RECT SettingsWorkAreaFor(HWND owner)
{
    MONITORINFO monitor_info={sizeof(monitor_info)};
    if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor_info))
        SystemParametersInfoW(SPI_GETWORKAREA,0,&monitor_info.rcWork,0);
    return monitor_info.rcWork;
}
static RECT CurrentSettingsWorkArea(void){return SettingsWorkAreaFor(g_window);}
static POINT AlignedSettingsOuterOrigin(RECT settings_outer,RECT settings_frame,POINT desired_frame)
{
    POINT outer={settings_outer.left+desired_frame.x-settings_frame.left,
        settings_outer.top+desired_frame.y-settings_frame.top};
    return outer;
}
static POINT PreliminarySettingsOrigin(void)
{
    RECT owner;if(!VisibleWindowFrame(g_window,&owner))SetRectEmpty(&owner);
    RECT bounds=SettingsOuterRect();SIZE size={bounds.right-bounds.left,bounds.bottom-bounds.top};
    return SettingsWindowOrigin(owner,CurrentSettingsWorkArea(),size);
}
static void PositionOwnedSettingsWindow(HWND settings,HWND owner)
{
    RECT owner_frame,settings_frame,settings_outer;
    if(!VisibleWindowFrame(owner,&owner_frame)||!VisibleWindowFrame(settings,&settings_frame)||!GetWindowRect(settings,&settings_outer))return;
    SIZE frame_size={settings_frame.right-settings_frame.left,settings_frame.bottom-settings_frame.top};
    POINT desired_frame=SettingsWindowOrigin(owner_frame,SettingsWorkAreaFor(owner),frame_size);
    POINT outer=AlignedSettingsOuterOrigin(settings_outer,settings_frame,desired_frame);
    SetWindowPos(settings,NULL,outer.x,outer.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
}
static void PositionSettingsWindow(HWND settings){PositionOwnedSettingsWindow(settings,g_window);}
static HWND SettingsControl(const wchar_t *class_name,const wchar_t *text,DWORD style,int x,int y,int w,int h,int id,int page)
{
    BOOL fixed_alert=id==IDC_SETTINGS_SOUND||id==IDC_SETTINGS_LISTEN||(id>=ALERT_HEADING&&id<ALERT_HEADING+4);
    HWND control=CreateWindowExW(0,class_name,text,
        WS_CHILD|WS_VISIBLE|style,S(x),S(y),S(w),S(h),page==2&&!fixed_alert?s_notifications:page==3?s_general:s_window,(HMENU)(INT_PTR)id,g_instance,NULL);
    SendMessageW(control,WM_SETFONT,(WPARAM)s_font,TRUE);
    if(!wcscmp(class_name,L"EDIT"))SetWindowTheme(control,g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    if(page>=0)s_pages[page][s_counts[page]++]=control;
    return control;
}
static BOOL NativeStartupEnabled(void)
{
    return TaskManagerStartupEnabled();
}
static BOOL SetNativeStartup(BOOL enabled)
{
    return TaskManagerSetStartup(enabled);
}
static LRESULT CALLBACK SettingsEditProcedure(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    if(m==WM_MOUSEWHEEL&&GetParent(w)==s_notifications&&!(GetWindowLongPtrW(w,GWL_STYLE)&WS_VSCROLL))return SendMessageW(s_notifications,m,wp,lp);
    if((m==WM_SIZE||m==WM_SETTEXT)&&GetDlgCtrlID(w)==252){LRESULT result=DefSubclassProc(w,m,wp,lp);UpdateExclusionScrollBar();return result;}
    if(m==WM_SETFOCUS||m==WM_KILLFOCUS){
        LRESULT result=DefSubclassProc(w,m,wp,lp);
        InvalidateRect(GetParent(w),NULL,FALSE);return result;
    }
    return DefSubclassProc(w,m,wp,lp);
}
/* Measure wrapped edit lines at full width before deciding whether a bar is needed.
   Guard reentrant WM_SIZE/EN_UPDATE caused by changing the nonclient scrollbar. */
static void UpdateExclusionScrollBar(void)
{
    static BOOL updating;HWND edit=SettingsItem(252);if(updating||!edit)return;updating=TRUE;
    ShowScrollBar(edit,SB_VERT,FALSE);
    RECT text;SendMessageW(edit,EM_GETRECT,0,(LPARAM)&text);
    HDC dc=GetDC(edit);HGDIOBJ old=SelectObject(dc,(HFONT)SendMessageW(edit,WM_GETFONT,0,0));TEXTMETRICW metrics;
    GetTextMetricsW(dc,&metrics);SelectObject(dc,old);ReleaseDC(edit,dc);
    int visible=max(1,(text.bottom-text.top)/max(1,metrics.tmHeight));
    if(SendMessageW(edit,EM_GETLINECOUNT,0,0)>visible)ShowScrollBar(edit,SB_VERT,TRUE);
    updating=FALSE;
}
static BOOL IsSettingsLink(int id){return id==234||id==238||id==274||id==IDC_SETTINGS_FOLDER_BINDINGS;}
static LRESULT CALLBACK SettingsButtonProcedure(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    if(m==WM_MOUSEWHEEL&&GetParent(w)==s_notifications)return SendMessageW(s_notifications,m,wp,lp);
    if(m==WM_MOUSEMOVE&&s_hover!=w){HWND previous=s_hover;s_hover=w;TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,w,0};TrackMouseEvent(&track);if(previous)InvalidateRect(previous,NULL,FALSE);InvalidateRect(w,NULL,FALSE);}
    if(m==WM_MOUSELEAVE){if(s_hover==w)s_hover=NULL;InvalidateRect(w,NULL,FALSE);}
    BOOL link=IsSettingsLink(GetDlgCtrlID(w));
    if(link&&m==WM_LBUTTONDOWN){SetPropW(w,L"Tasklet.Settings.MouseFocus",(HANDLE)1);SendMessageW(GetParent(w),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);}
    if(link&&m==WM_KEYDOWN){RemovePropW(w,L"Tasklet.Settings.MouseFocus");SendMessageW(GetParent(w),WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);}
    if(link&&(m==WM_KILLFOCUS||m==WM_NCDESTROY))RemovePropW(w,L"Tasklet.Settings.MouseFocus");
    if(m==WM_SETCURSOR){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
    return DefSubclassProc(w,m,wp,lp);
}
static void PlaceSettings(int id,int x,int y,int w,int h)
{
    HWND control=SettingsItem(id);if(control)SetWindowPos(control,NULL,S(x),S(y),S(w),S(h),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
}
static void EnableAlertModes(BOOL freeze)
{
    BOOL sound=SendMessageW(SettingsItem(IDC_SETTINGS_SOUND),BM_GETCHECK,0,0)==BST_CHECKED;
    for(int i=0;i<ALERT_COUNT;i++){
        HWND check=SettingsItem(AlertCheckId(i));
        HWND popup=SettingsItem(ALERT_POPUP_ID+i),tone=SettingsItem(ALERT_SOUND_ID+i);
        BOOL feed=SendMessageW(check,BM_GETCHECK,0,0)==BST_CHECKED;
        BOOL window=feed&&s_alert_mode[i]>=1;
        EnableWindow(check,!freeze);
        EnableWindow(popup,!freeze&&feed);
        EnableWindow(tone,!freeze&&window&&sound);
        SendMessageW(popup,BM_SETCHECK,window?BST_CHECKED:BST_UNCHECKED,0);
        SendMessageW(tone,BM_SETCHECK,window&&s_alert_mode[i]==2?BST_CHECKED:BST_UNCHECKED,0);
    }
}
/* Settings describe events. History uses short field names next to old/new values. */
static const struct { const wchar_t *ru,*en,*hint_ru,*hint_en; } alert_events[ALERT_COUNT]={
    [ALERT_TASK]={L"Появилась новая задача",L"New issue received"},
    [ALERT_COMMENT]={L"Добавлен комментарий",L"Comment added"},
    [ALERT_STATUS]={L"Изменён статус",L"Status changed"},
    [ALERT_ASSIGN]={L"Сменился исполнитель",L"Assignee changed"},
    [ALERT_DUE]={L"Изменён срок сдачи",L"Due date changed",
        L"Крайний срок сдачи задачи в Jira (Due date).",L"The deadline set in the Jira Due date field."},
    [ALERT_DESCRIPTION]={L"Обновлено описание",L"Description edited"},
    [ALERT_ATTACHMENT]={L"Файл добавлен или удалён",L"File added or removed"},
    [ALERT_TITLE]={L"Задача переименована",L"Issue renamed"},
    [ALERT_PLAN]={L"Изменены плановые даты",L"Planned dates changed",
        L"Дата начала или окончания работы в «Моём плане».",L"The start or end date shown in My plan."},
    [ALERT_PRIORITY]={L"Изменён приоритет",L"Priority changed"},
    [ALERT_COMPONENT]={L"Изменён компонент",L"Component changed",
        L"В поле Components указывают приложение, например Texas Poker.",L"The Components field identifies the app, such as Texas Poker."},
    [ALERT_REPORTER]={L"Сменился репо́ртер",L"Reporter changed",
        L"Репо́ртер (Reporter) — тот, кто поставил задачу.",L"The reporter is the person who raised the issue."},
    [ALERT_LABELS]={L"Изменены метки",L"Labels changed",
        L"Метки (Labels) — теги для поиска задач, например video или promo.",L"Labels are tags for finding issues, such as video or promo."}
};
static void SetAlertRows(const NativeNotificationPreferences *prefs)
{
    const wchar_t *headers[]={g_russian?L"Событие Jira":L"Jira event",g_russian?L"Лента":L"Feed",
        g_russian?L"Окно":L"Pop-up",g_russian?L"Звук":L"Sound"};
    for(int col=0;col<4;col++)SetWindowTextW(SettingsItem(ALERT_HEADING+col),headers[col]);
    for(int i=0;i<ALERT_COUNT;i++){
        const wchar_t *label=g_russian?alert_events[i].ru:alert_events[i].en;
        SetWindowTextW(SettingsItem(ALERT_LABEL_ID+i),label);
        if(prefs){
            s_alert_mode[i]=AlertMode(prefs->rules,i);
            SendMessageW(SettingsItem(AlertCheckId(i)),BM_SETCHECK,AlertEnabled(prefs,i)?BST_CHECKED:BST_UNCHECKED,0);
        }
        for(int col=0;col<3;col++){
            wchar_t name[100];swprintf(name,100,L"%ls · %ls",label,headers[col+1]);
            SetWindowTextW(SettingsItem(AlertCellId(i,col)),name);
        }
        if(alert_events[i].hint_ru)SetWindowTextW(SettingsItem(ALERT_HINT_ID+i),
            g_russian?alert_events[i].hint_ru:alert_events[i].hint_en);
    }
    EnableAlertModes(s_busy);
}
static LRESULT CALLBACK AlertInput(HWND control,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(msg==WM_MOUSEWHEEL)
        return SendMessageW(s_notifications,msg,wp,lp);
    if(msg==WM_SETFOCUS){
        RECT area,bounds;GetClientRect(s_notifications,&area);GetWindowRect(control,&bounds);
        MapWindowPoints(NULL,s_notifications,(POINT*)&bounds,2);
        int delta=bounds.top<0?bounds.top-S(6):max(0,bounds.bottom-area.bottom+S(6));
        if(delta){s_notification_scroll+=delta;LayoutNotificationPage();}
    }
    return DefSubclassProc(control,msg,wp,lp);
}
static int SettingsWrappedHeightDip(int id,HFONT font,int width);
static void LayoutNotificationPage(void)
{
    if(!s_notifications)return;RECT client;GetClientRect(s_notifications,&client);
    int width=MulDiv(client.right,96,g_dpi)-24,step=27;
    int hints[ALERT_COUNT]={0},bottom=8+ALERT_COUNT*step;
    for(int i=0;i<ALERT_COUNT;i++)if(alert_events[i].hint_ru){
        hints[i]=SettingsWrappedHeightDip(ALERT_HINT_ID+i,s_small,width)+4;
        bottom+=hints[i];
    }
    int email_hint=SettingsWrappedHeightDip(255,s_small,width)+2;
    int content=S(bottom+58+email_hint+6),maximum=max(0,content-client.bottom);s_notification_scroll=max(0,min(maximum,s_notification_scroll));
    SCROLLINFO info={sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,content-1,(UINT)client.bottom,s_notification_scroll,0};SetScrollInfo(s_notifications,SB_VERT,&info,TRUE);
    GetClientRect(s_notifications,&client);
    int offset=MulDiv(s_notification_scroll,96,g_dpi);
    width=MulDiv(client.right,96,g_dpi)-24;
    PlaceSettings(IDC_SETTINGS_SOUND,32,55,width-112,26);
    PlaceSettings(IDC_SETTINGS_LISTEN,32+width-104,55,104,26);
    int col_width=52,split=width-3*col_width;
    PlaceSettings(ALERT_HEADING,32,87,split,20);
    for(int col=0;col<3;col++)PlaceSettings(ALERT_HEADING+1+col,32+split+col*col_width,87,col_width,20);
    int y=-offset;
    for(int i=0;i<ALERT_COUNT;i++){
        PlaceSettings(ALERT_LABEL_ID+i,12,y,split,22);
        for(int col=0;col<3;col++)
            PlaceSettings(AlertCellId(i,col),12+split+col*col_width+col_width/2-7,y,16,22);
        if(hints[i])PlaceSettings(ALERT_HINT_ID+i,12,y+21,width,hints[i]);
        y+=step+hints[i];
    }
    PlaceSettings(256,12,bottom-offset,width,18);PlaceSettings(252,12,bottom+20-offset,width,32);
    PlaceSettings(255,12,bottom+58-offset,width,email_hint);
    UpdateExclusionScrollBar();
    RedrawWindow(s_notifications,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}

static int SettingsTextWidthDip(int id,HFONT font);

static RECT WorkdaySettingFrame(void)
{
    RECT r;GetWindowRect(SettingsItem(IDC_SETTINGS_WORKDAY_LABEL),&r);
    MapWindowPoints(NULL,s_general,(POINT*)&r,2);
    RECT page;GetClientRect(s_general,&page);
    r.right=page.right-S(12);r.left=r.right-S(60);
    return r;
}
static void LayoutGeneralPage(void)
{
    static BOOL laying_out;
    if(!s_general||laying_out)return;
    laying_out=TRUE;
    RECT client;
    GetClientRect(s_general,&client);
    int content=S(GENERAL_APPEARANCE_HEIGHT+491),limit=max(0,content-client.bottom);
    s_general_scroll=max(0,min(s_general_scroll,limit));
    SCROLLINFO info={sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,content-1,(UINT)client.bottom,s_general_scroll,0};
    SetScrollInfo(s_general,SB_VERT,&info,TRUE);
    GetClientRect(s_general,&client);
    int offset=MulDiv(s_general_scroll,96,g_dpi),width=MulDiv(client.right,96,g_dpi)-24;
    int x=12,half=(width-12)/2,bindings_width=SettingsTextWidthDip(IDC_SETTINGS_FOLDER_BINDINGS,s_font)+4;
    PlaceSettings(IDC_SETTINGS_APPEARANCE,x,8-offset,width,18);
    PlaceSettings(IDC_SETTINGS_LANGUAGE_LABEL,x,32-offset,half,17);
    PlaceSettings(IDC_SETTINGS_FONT_SIZE_LABEL,x+half+12,32-offset,width-half-12,17);
    PlaceSettings(IDC_SETTINGS_LANGUAGE,x,51-offset,half,100);
    PlaceSettings(IDC_SETTINGS_FONT_SIZE,x+half+12,51-offset,width-half-12,100);
    offset-=GENERAL_APPEARANCE_HEIGHT;
    const struct {int id,x,y,w,h;} fields[]={
        {IDC_SETTINGS_WORKDAY_SECTION,x,8,width,18},
        {IDC_SETTINGS_WORKDAY_LABEL,x,32,width-76,24},
        {IDC_SETTINGS_WORKDAY_HINT,x,62,width,17},{IDC_SETTINGS_WORKDAY_PERCENT,x,81,width,22},
        {248,x,119,width,18},{224,x,140,width,22},{225,x,164,half,22},{246,x+half+12,164,width-half-12,22},
        {247,x,203,width,18},{214,x,225,width,22},{IDC_SETTINGS_DESKTOP_WIDGET,x,249,width,22},
        {222,x,277,width-56,20},{263,x+width-48,277,48,20},{213,x,299,width,24},
        {IDC_SETTINGS_FOLDER_TITLE,x,346,width,18},
        {IDC_SETTINGS_FOLDER_AUTO,x,368,width,22},
        {IDC_SETTINGS_FOLDER_ROOT,x,398,width-92,24},{IDC_SETTINGS_FOLDER_BROWSE,x+width-84,398,84,24},
        {IDC_SETTINGS_FOLDER_HINT,x,427,width,30},
        {IDC_SETTINGS_FOLDER_BINDINGS,x,459,bindings_width,22}
    };
    for(int i=0;i<_countof(fields);i++)PlaceSettings(fields[i].id,fields[i].x,fields[i].y-offset,fields[i].w,fields[i].h);
    /* A single-line EDIT aligns to its top edge. Centre the actual font line inside the frame. */
    HWND duration=SettingsItem(IDC_SETTINGS_WORKDAY);
    if(duration){
        RECT frame=WorkdaySettingFrame();
        HDC dc=GetDC(duration);HGDIOBJ old=SelectObject(dc,s_font);TEXTMETRICW tm;
        GetTextMetricsW(dc,&tm);SelectObject(dc,old);ReleaseDC(duration,dc);
        SetWindowPos(duration,NULL,frame.left+S(3),frame.top+(frame.bottom-frame.top-tm.tmHeight)/2,
            frame.right-frame.left-2*S(3),tm.tmHeight,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    }
    RECT channel={0};
    SendMessageW(SettingsItem(213),TBM_GETCHANNELRECT,0,(LPARAM)&channel);
    const int positions[]={1,15,30};
    for(int i=0;i<_countof(positions);i++){
        int center=S(x)+channel.left+MulDiv(channel.right-channel.left,positions[i]-1,29);
        SetWindowPos(SettingsItem(264+i),NULL,center-S(14),S(324-offset),S(28),S(14),SWP_NOZORDER|SWP_NOACTIVATE);
    }
    RedrawWindow(s_general,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    laying_out=FALSE;
}

static LRESULT CALLBACK GeneralSettingsInput(HWND control,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(message==WM_MOUSEWHEEL)return SendMessageW(s_general,message,wp,lp);
    if(message==WM_SETFOCUS){
        RECT area,bounds;
        GetClientRect(s_general,&area);GetWindowRect(control,&bounds);
        MapWindowPoints(NULL,s_general,(POINT*)&bounds,2);
        int delta=bounds.top<0?bounds.top-S(6):max(0,bounds.bottom-area.bottom+S(6));
        if(delta){s_general_scroll+=delta;LayoutGeneralPage();}
    }
    return DefSubclassProc(control,message,wp,lp);
}

static LRESULT CALLBACK SettingsPageProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    BOOL general=window==s_general;
    int *scroll=general?&s_general_scroll:&s_notification_scroll;
    void (*layout)(void)=general?LayoutGeneralPage:LayoutNotificationPage;
    if(message==WM_VSCROLL){
        SCROLLINFO info={sizeof(info),SIF_ALL};GetScrollInfo(window,SB_VERT,&info);
        int position=*scroll;
        switch(LOWORD(wp)){
        case SB_LINEUP:position-=S(24);break;case SB_LINEDOWN:position+=S(24);break;
        case SB_PAGEUP:position-=(int)info.nPage;break;case SB_PAGEDOWN:position+=(int)info.nPage;break;
        case SB_THUMBTRACK:case SB_THUMBPOSITION:position=info.nTrackPos;break;
        case SB_TOP:position=0;break;case SB_BOTTOM:position=info.nMax;break;
        }
        *scroll=position;layout();return 0;
    }
    if(message==WM_MOUSEWHEEL){*scroll-=MulDiv(GET_WHEEL_DELTA_WPARAM(wp),S(48),WHEEL_DELTA);layout();return 0;}
    if(message==WM_SIZE){if(window==s_general||window==s_notifications)layout();return 0;}
    if(message==WM_COMMAND||message==WM_HSCROLL||message==WM_CTLCOLORSTATIC||message==WM_CTLCOLOREDIT||message==WM_CTLCOLORLISTBOX||message==WM_DRAWITEM)
        return SendMessageW(s_window,message,wp,lp);
    if(message==WM_ERASEBKGND){RECT client;GetClientRect(window,&client);FillRect((HDC)wp,&client,g_window_brush);return 1;}
    if(general&&message==WM_LBUTTONDOWN){
        RECT frame=WorkdaySettingFrame();
        POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        HWND edit=SettingsItem(IDC_SETTINGS_WORKDAY);
        if(PtInRect(&frame,pt)&&IsWindowEnabled(edit)){SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);return 0;}
    }
    if(general&&message==WM_PAINT){
        PAINTSTRUCT paint;
        HDC dc=BeginPaint(window,&paint);
        RECT area;GetClientRect(window,&area);
        RECT frame=WorkdaySettingFrame();
        FillRect(dc,&frame,g_panel_brush);
        HBRUSH edge=CreateSolidBrush(GetFocus()==SettingsItem(IDC_SETTINGS_WORKDAY)?AccentColor():BorderColor());
        FrameRect(dc,&frame,edge);DeleteObject(edge);
        int dividers[]={GENERAL_APPEARANCE_HEIGHT,GENERAL_APPEARANCE_HEIGHT+110,GENERAL_APPEARANCE_HEIGHT+194,GENERAL_APPEARANCE_HEIGHT+339};
        for(int i=0;i<_countof(dividers);i++){
            int y=S(dividers[i])-s_general_scroll;
            WidgetFill(dc,(RECT){S(12),y,area.right-S(12),y+1},BorderColor());
        }
        EndPaint(window,&paint);return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}
static void LayoutSettingsTabs(void)
{
    if(!s_window||!s_font)return;
    HDC dc=GetDC(s_window);HGDIOBJ old=SelectObject(dc,s_font);int x=S(14);
    const int tabs[]={200,203,202,201};for(int i=0;i<4;i++){int id=tabs[i];
        wchar_t text[80];SIZE size;GetWindowTextW(GetDlgItem(s_window,id),text,80);
        GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);
        int width=size.cx+S(24);SetWindowPos(GetDlgItem(s_window,id),NULL,x,S(14),width,S(30),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);x+=width;
    }
    SelectObject(dc,old);ReleaseDC(s_window,dc);
}
static int SettingsMeasureTextDip(const wchar_t *text,HFONT font)
{
    HDC dc=GetDC(s_window);HGDIOBJ old=SelectObject(dc,font);SIZE size={0};
    GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);SelectObject(dc,old);ReleaseDC(s_window,dc);
    return (size.cx*96+g_dpi-1)/g_dpi;
}
static int SettingsTextWidthDip(int id,HFONT font)
{
    wchar_t text[256]=L"";GetWindowTextW(SettingsItem(id),text,_countof(text));
    return SettingsMeasureTextDip(text,font);
}
static int SettingsWrappedHeightDip(int id,HFONT font,int width)
{
    wchar_t text[512]=L"";GetWindowTextW(SettingsItem(id),text,_countof(text));
    HDC dc=GetDC(s_window);HGDIOBJ old=SelectObject(dc,font);
    RECT measured={0,0,S(max(1,width)),0};
    DrawTextW(dc,text,-1,&measured,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    SelectObject(dc,old);ReleaseDC(s_window,dc);
    return (measured.bottom*96+(int)g_dpi-1)/(int)g_dpi;
}
static void SetAboutCaptions(void)
{
    SetWindowTextW(SettingsItem(268),g_russian?L"Версия " APP_VERSION:L"Version " APP_VERSION);
    SetWindowTextW(SettingsItem(231),g_russian?
        L"Настольное приложение для работы с задачами Jira. В нём можно просматривать задачи, менять их статус и открывать привязанные рабочие папки. "
        L"Виджет сообщает о новых задачах, смене исполнителя, комментариях и смене статусов. "
        L"Таймер показывает, сколько времени прошло с начала рабочего дня.":
        L"A desktop app for working with Jira issues. You can view issues, change their status, and open linked work folders. "
        L"The widget reports new issues, assignment changes, comments, and status changes. "
        L"The timer shows how much time has passed since the start of the workday.");
    SetWindowTextW(SettingsItem(232),g_russian?L"Обновления":L"Updates");
    SetWindowTextW(SettingsItem(236),g_russian?L"Поддержка":L"Support");
    SetWindowTextW(SettingsItem(238),g_russian?L"Сообщить о проблеме ↗":L"Report a problem ↗");
    SetWindowTextW(SettingsItem(234),g_russian?L"Открыть папку диагностики ↗":L"Open diagnostics folder ↗");
}
static void LayoutAboutSettings(int width)
{
    int field_width=width-52,title_width=SettingsTextWidthDip(230,s_title);
    int description_y=87,description_height=SettingsWrappedHeightDip(231,s_small,field_width);
    int check_width=SettingsMeasureTextDip(UpdateActionLabel(FALSE),s_font);
    int update_width=SettingsMeasureTextDip(UpdateActionLabel(TRUE),s_font);
    int action_width=max(check_width,update_width)+20;
    int status_width=field_width-action_width-14;
    int status_height=SettingsWrappedHeightDip(235,s_font,status_width);
    s_about_update_divider_y=description_y+description_height+12;
    int row_y=s_about_update_divider_y+33,row_height=max(32,status_height);
    PlaceSettings(230,26,58,title_width,28);PlaceSettings(268,26+title_width+8,63,field_width-title_width-8,20);
    PlaceSettings(231,26,description_y,field_width,description_height);
    PlaceSettings(232,26,s_about_update_divider_y+11,field_width,17);
    PlaceSettings(235,26,row_y+(row_height-status_height)/2,status_width,status_height);
    PlaceSettings(242,width-26-action_width,row_y+(row_height-28)/2,action_width,28);
    s_about_support_divider_y=row_y+row_height+12;
    PlaceSettings(236,26,s_about_support_divider_y+10,field_width,17);
    int contact_width=SettingsTextWidthDip(238,s_font)+4,diagnostics_width=SettingsTextWidthDip(234,s_font)+4;
    PlaceSettings(238,26,s_about_support_divider_y+30,contact_width,24);
    PlaceSettings(234,26+contact_width+18,s_about_support_divider_y+30,diagnostics_width,24);
}
static void LayoutSettings(void)
{
    RECT rc;
    if(!GetClientRect(s_window,&rc))return;
    int width=MulDiv(rc.right,96,g_dpi),height=MulDiv(rc.bottom,96,g_dpi);
    int field_width=width-52,preferences=s_connected?190:188;
    PlaceSettings(210,32,81,field_width-12,18);
    int action_width=SettingsTextWidthDip(274,s_font)+4;
    PlaceSettings(218,26,110,field_width-action_width-12,18);PlaceSettings(211,32,134,field_width-12,18);
    PlaceSettings(271,34,158,field_width-action_width-24,20);
    PlaceSettings(274,width-34-action_width,s_replacing_token?110:154,action_width,s_replacing_token?18:26);
    PlaceSettings(219,26,156,field_width,30);
    PlaceSettings(216,34,121,field_width-90,15);PlaceSettings(217,34,137,field_width-90,18);
    PlaceSettings(215,width-26-62,121,54,28);
    PlaceSettings(221,26,preferences,field_width-65,20);PlaceSettings(226,width-86,preferences,60,20);
    PlaceSettings(212,26,preferences+24,field_width,24);
    RECT channel={0};SendMessageW(s_interval,TBM_GETCHANNELRECT,0,(LPARAM)&channel);
    for(int i=0;i<3;i++){
        int center=S(26)+channel.left+MulDiv(channel.right-channel.left,i,2);
        SetWindowPos(GetDlgItem(s_window,227+i),NULL,center-S(14),S(preferences+49),S(28),S(14),SWP_NOZORDER|SWP_NOACTIVATE);
    }
    HDC hint_dc=GetDC(s_window);HGDIOBJ hint_font=SelectObject(hint_dc,s_small);
    RECT hint={0,0,S(field_width),0};
    DrawTextW(hint_dc,SettingsRefreshGuidance(),-1,&hint,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    SelectObject(hint_dc,hint_font);ReleaseDC(s_window,hint_dc);
    PlaceSettings(269,26,preferences+72,field_width,MulDiv(hint.bottom,96,g_dpi)+2);
    PlaceSettings(270,26,preferences+84+MulDiv(hint.bottom,96,g_dpi),field_width,26);
    int page_bottom=height-54;
    int note_height=32,note_y=height-86;
    BOOL note_present=s_note&&GetWindowTextLengthW(s_note)>0;
    BOOL scroll_page=s_tab==2||s_tab==3;
    if(scroll_page&&note_present){
        note_height=SettingsWrappedHeightDip(223,s_small,field_width)+2;
        note_y=page_bottom-note_height;
        page_bottom=note_y-6;
    }
    if(s_general)SetWindowPos(s_general,NULL,S(15),S(46),S(width-30),S(max(40,page_bottom-46)),SWP_NOZORDER|SWP_NOACTIVATE);
    LayoutGeneralPage();
    PlaceSettings(223,26,note_y,field_width,note_height);
    if(s_note)ShowWindow(s_note,scroll_page&&!note_present?SW_HIDE:SW_SHOWNA);
    PlaceSettings(267,14,height-42,118,28);PlaceSettings(IDCANCEL,width-162,height-42,66,28);PlaceSettings(IDOK,width-90,height-42,76,28);
    if(s_notifications)SetWindowPos(s_notifications,NULL,S(20),S(ALERT_GRID_TOP),S(width-40),S(max(40,page_bottom-6-ALERT_GRID_TOP)),SWP_NOZORDER|SWP_NOACTIVATE);
    LayoutNotificationPage();
    LayoutAboutSettings(width);
    ShowWindow(SettingsItem(267),s_tab==1?SW_HIDE:SW_SHOW);
    BOOL account=s_tab==0&&s_connected&&!s_replacing_token;
    ShowWindow(SettingsItem(271),account?SW_SHOW:SW_HIDE);
    ShowWindow(SettingsItem(274),s_tab==0&&s_connected?SW_SHOW:SW_HIDE);
    int connected_ids[]={215,216,217};for(int i=0;i<3;i++)ShowWindow(GetDlgItem(s_window,connected_ids[i]),account?SW_SHOW:SW_HIDE);
    int token_ids[]={211,218,219};for(int i=0;i<3;i++)ShowWindow(GetDlgItem(s_window,token_ids[i]),s_tab==0&&(!s_connected||s_replacing_token)?SW_SHOW:SW_HIDE);
    LayoutSettingsTabs();
    RedrawWindow(s_window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}
static LRESULT CALLBACK SettingsNoteProcedure(HWND control,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    LRESULT result=DefSubclassProc(control,message,wp,lp);
    if(message==WM_SETTEXT&&result&&(s_tab==2||s_tab==3)&&!s_initializing)LayoutSettings();
    return result;
}
static void RefreshSettingsAccountInfo(void)
{
    if(!s_window||!IsWindow(s_window)||s_busy||!s_connected)return;
    if(g_snapshot.account[0])SetWindowTextW(SettingsItem(217),g_snapshot.account);
    UpdateSettingsConnectionCaption();LayoutSettings();
}
static void UpdateSettingsLanguage(void)
{
    if(!s_window||!IsWindow(s_window))return;
    SetWindowTextW(s_window,g_russian?APP_TITLE L" · Настройки":APP_TITLE L" · Settings");
    SetWindowTextW(GetDlgItem(s_window,200),L"Jira");
    SetWindowTextW(GetDlgItem(s_window,201),g_russian?L"О приложении":L"About");
    SetWindowTextW(GetDlgItem(s_window,202),g_russian?L"Уведомления":L"Notifications");
    SetWindowTextW(GetDlgItem(s_window,203),g_russian?L"Общие":L"General");
    SetAlertRows(NULL);
    SetWindowTextW(SettingsItem(IDC_SETTINGS_SOUND),g_russian?L"Звук уведомлений Jira":L"Jira notification sound");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_LISTEN),g_russian?L"Прослушать":L"Preview sound");
    SetWindowTextW(SettingsItem(256),g_russian?L"Скрывать комментарии от":L"Hide comments from");
    SetWindowTextW(SettingsItem(255),g_russian?L"Почты через запятую. Комментарии скрыты, без уведомлений. Работает, если Jira передаёт почту автора.":L"Comma-separated emails. Comments are hidden, without alerts. Requires author email from Jira.");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_TITLE),g_russian?L"Папки задач":L"Issue folders");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_AUTO),g_russian?L"Автоматически находить папки задач":L"Find issue folders automatically");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_BROWSE),g_russian?L"Выбрать…":L"Browse…");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_HINT),FolderDiscoveryHint());
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS),g_russian?L"Управлять привязками…":L"Manage folder links…");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_APPEARANCE),g_russian?L"Интерфейс":L"Appearance");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_LANGUAGE_LABEL),g_russian?L"Язык":L"Language");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FONT_SIZE_LABEL),g_russian?L"Размер шрифта":L"Font size");
    SetSettingsFontSizeOptions(SettingsComboSelection(IDC_SETTINGS_FONT_SIZE,g_density));
    SetFolderDiscoveryCue();
    SetWindowTextW(GetDlgItem(s_window,216),g_russian?L"Аккаунт Jira":L"Jira account");
    if(!g_snapshot.account[0])SetWindowTextW(GetDlgItem(s_window,217),g_russian?L"Подключён":L"Connected");
    SetWindowTextW(GetDlgItem(s_window,215),g_russian?L"Выйти":L"Sign out");
    SetWindowTextW(GetDlgItem(s_window,219),g_russian?L"Создать в Jira: Профиль → Personal Access Tokens\r\nСохраняется после проверки · Хранилище Windows":L"Create in Jira: Profile → Personal Access Tokens\r\nSaved after verification · Windows Credential Manager");
    SetWindowTextW(GetDlgItem(s_window,221),g_russian?L"Интервал обновления, мин":L"Update interval, min");
    SetWindowTextW(GetDlgItem(s_window,269),SettingsRefreshGuidance());
    UpdateSettingsConnectionCaption();
    SetWindowTextW(GetDlgItem(s_window,270),g_russian?L"Приостанавливать обновления при блокировке компьютера":L"Pause updates when the computer is locked");
    UpdateSettingsRefreshReadout();
    SetWindowTextW(SettingsItem(222),SettingsTrayLabel());
    UpdateSettingsTrayReadout();
    SetWindowTextW(SettingsItem(247),g_russian?L"Запуск и трей":L"Startup and tray");
    SetWindowTextW(SettingsItem(248),g_russian?L"Список задач":L"Task list");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_DESKTOP_WIDGET),g_russian?L"Показывать виджет с уведомлениями":L"Show desktop notification widget");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_WORKDAY_SECTION),g_russian?L"Рабочий день":L"Workday");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_WORKDAY_LABEL),g_russian?L"Длительность по умолчанию":L"Default workday length");
    SetWindowTextW(SettingsItem(IDC_SETTINGS_WORKDAY_HINT),SettingsWorkdayHint());
    SetWindowTextW(SettingsItem(IDC_SETTINGS_WORKDAY_PERCENT),SettingsWorkdayPercentLabel());
    SetWindowTextW(SettingsItem(214),g_russian?L"Запускать вместе с Windows":L"Start with Windows");
    SetWindowTextW(SettingsItem(224),g_russian?L"Показывать количество задач во вкладках":L"Show task totals in tabs");
    SetWindowTextW(SettingsItem(225),g_russian?L"Показывать вкладку «Все»":L"Show the All tab");
    SetWindowTextW(SettingsItem(246),g_russian?L"Показывать вкладку «Готово»":L"Show the Done tab");
    SetAboutCaptions();
    UpdateUiRender(s_window);
    SetWindowTextW(SettingsItem(267),g_russian?L"По умолчанию":L"Defaults");
    SetWindowTextW(GetDlgItem(s_window,IDCANCEL),g_russian?L"Отмена":L"Cancel");
    SetWindowTextW(GetDlgItem(s_window,IDOK),g_russian?L"Сохранить":L"Save");
    LayoutSettings();
}
static void SettingsTab(int page)
{
    if(page<0||page>=4)return;
    s_tab=page;for(int p=0;p<4;p++)for(int i=0;i<s_counts[p];i++)ShowWindow(s_pages[p][i],p==page?SW_SHOW:SW_HIDE);
    ShowWindow(s_notifications,page==2?SW_SHOW:SW_HIDE);
    ShowWindow(s_general,page==3?SW_SHOW:SW_HIDE);
    for(int id=200;id<204;id++)InvalidateRect(GetDlgItem(s_window,id),NULL,TRUE);
    LayoutSettings();
}
static void ResetSettingsDraft(void)
{
    SendMessageW(SettingsItem(270),BM_SETCHECK,BST_CHECKED,0);
    BOOL initializing=s_initializing;s_initializing=TRUE;
    SendMessageW(s_interval,TBM_SETPOS,TRUE,30);SendMessageW(SettingsItem(213),TBM_SETPOS,TRUE,20);
    UpdateSettingsRefreshReadout();UpdateSettingsTrayReadout();
    const int enabled[]={224,246,250,251,261,IDC_SETTINGS_SOUND},disabled[]={214,225,IDC_SETTINGS_DESKTOP_WIDGET,IDC_SETTINGS_WORKDAY_PERCENT};
    for(int i=0;i<_countof(enabled);i++)SendMessageW(SettingsItem(enabled[i]),BM_SETCHECK,BST_CHECKED,0);
    for(int i=0;i<_countof(disabled);i++)SendMessageW(SettingsItem(disabled[i]),BM_SETCHECK,BST_UNCHECKED,0);
    NativeNotificationPreferences alerts={.tasks=TRUE,.comments=TRUE,.statuses=TRUE,.rules=DefaultAlertRules()};
    SetAlertRows(&alerts);
    SetWindowTextW(SettingsItem(252),NATIVE_EXCLUDED_EMAILS_DEFAULT);
    SetWindowTextW(SettingsItem(IDC_SETTINGS_WORKDAY),L"09:00");
    SendMessageW(SettingsItem(IDC_SETTINGS_FOLDER_AUTO),BM_SETCHECK,BST_UNCHECKED,0);
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),L"");
    SetFolderSettingsEnabled(FALSE);
    ApplyFolderDiscoveryRoot(L"");
    UpdateOpenFolderBindings(s_window,L"");
    SendMessageW(SettingsItem(IDC_SETTINGS_LANGUAGE),CB_SETCURSEL,s_original_russian,0);
    SendMessageW(SettingsItem(IDC_SETTINGS_FONT_SIZE),CB_SETCURSEL,s_original_density,0);
    RestoreDisplayPreview();
    ApplySettingsAppearance(s_original_russian,s_original_density);
    s_initializing=initializing;s_preferences_saved=FALSE;s_defaults_staged=TRUE;
    UpdateExclusionScrollBar();UpdateSettingsLanguage();
    SetWindowTextW(s_note,g_russian?L"Значения по умолчанию. Нажмите «Сохранить» или «Отмена».":L"Default values staged. Choose Save to apply or Cancel to discard.");
    InvalidateRect(s_window,NULL,FALSE);InvalidateRect(s_notifications,NULL,FALSE);
}
static BOOL SaveNativePreferences(void)
{
    wchar_t root[TASK_FOLDER_PATH_CAP];
    GetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),root,_countof(root));
    StrTrimW(root,L" \t");
    BOOL auto_folders=FolderAutoChecked();
    if(!auto_folders&&*root&&!TaskFolderPathSyntax(root))wcscpy_s(root,_countof(root),g_folder_saved_root);
    if(auto_folders&&(!*root||!TaskFolderPathSyntax(root))){
        SettingsTab(3);
        SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_HINT),g_russian?L"Укажите полный путь к корневой папке.":L"Enter the full path to the root folder.");
        SetFocus(SettingsItem(IDC_SETTINGS_FOLDER_ROOT));return FALSE;
    }
    wchar_t interval[16],tray[16],workday[16];
    unsigned workday_minutes=ReadWorkdayDuration(SettingsItem(IDC_SETTINGS_WORKDAY));
    if(!workday_minutes){
        SettingsTab(3);SetWindowTextW(s_note,g_russian?L"Введите длительность от 00:01 до 09:00.":L"Enter a workday length from 00:01 to 09:00.");
        HWND edit=SettingsItem(IDC_SETTINGS_WORKDAY);SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);return FALSE;
    }
    swprintf(workday,_countof(workday),L"%u",workday_minutes);
    int minutes=SettingsRefreshMinutes(),count=SettingsTrayCount();swprintf(interval,_countof(interval),L"%d",minutes);swprintf(tray,_countof(tray),L"%d",count);
    NativeNotificationPreferences preferences={0};wchar_t exclusions[NATIVE_EXCLUDED_EMAILS_CAPACITY];
    GetWindowTextW(SettingsItem(252),exclusions,_countof(exclusions));
    if(!NativeNormalizeExcludedEmails(exclusions,preferences.excluded,_countof(preferences.excluded))){
        SettingsTab(2);SetWindowTextW(SettingsItem(255),g_russian?L"Проверьте адреса почты. Разделяйте их запятыми.":L"Check email addresses. Separate them with commas.");SetFocus(SettingsItem(252));return FALSE;
    }
    preferences.tasks=SendMessageW(SettingsItem(250),BM_GETCHECK,0,0)==BST_CHECKED;
    preferences.comments=SendMessageW(SettingsItem(251),BM_GETCHECK,0,0)==BST_CHECKED;
    preferences.statuses=SendMessageW(SettingsItem(261),BM_GETCHECK,0,0)==BST_CHECKED;
    preferences.sound=SendMessageW(SettingsItem(IDC_SETTINGS_SOUND),BM_GETCHECK,0,0)==BST_CHECKED;
    preferences.rules=ReadAlertRules();
    if(count<1||count>30){SettingsTab(3);SetWindowTextW(s_note,g_russian?L"Задач в трее: 1–30.":L"Tray tasks: 1–30.");SetFocus(SettingsItem(213));return FALSE;}
    BOOL startup=SendMessageW(SettingsItem(214),BM_GETCHECK,0,0)==BST_CHECKED;
    BOOL desktop_widget=SendMessageW(SettingsItem(IDC_SETTINGS_DESKTOP_WIDGET),BM_GETCHECK,0,0)==BST_CHECKED;
    BOOL workday_percent=SendMessageW(SettingsItem(IDC_SETTINGS_WORKDAY_PERCENT),BM_GETCHECK,0,0)==BST_CHECKED;
    BOOL russian=SettingsComboSelection(IDC_SETTINGS_LANGUAGE,g_russian);
    int density=SettingsComboSelection(IDC_SETTINGS_FONT_SIZE,g_density);
    if(startup!=NativeStartupEnabled()&&!SetNativeStartup(startup)){SettingsTab(3);SetWindowTextW(s_note,g_russian?L"Не удалось сохранить автозапуск Native.":L"Could not save Native startup preference.");return FALSE;}
    if(!WritePrivateProfileStringW(L"Jira",L"RefreshMinutes",interval,g_settings_path)||!WritePrivateProfileStringW(L"Jira",L"TrayTaskCount",tray,g_settings_path)||
        !NativeRememberRemovedExclusions(g_settings_path,g_notifications.excluded,preferences.excluded)||!NativeNotificationsSave(g_settings_path,&preferences)||
        !NativeAutoRefreshPauseSave(g_settings_path,SendMessageW(SettingsItem(270),BM_GETCHECK,0,0)==BST_CHECKED)||
        !NativeClearLegacyTokenLabels(g_settings_path)||
        !WritePrivateProfileStringW(L"Interface",L"ShowTabTaskCounts",SendMessageW(SettingsItem(224),BM_GETCHECK,0,0)==BST_CHECKED?L"1":L"0",g_settings_path)||
        !WritePrivateProfileStringW(L"Interface",L"ShowAllTab",SendMessageW(SettingsItem(225),BM_GETCHECK,0,0)==BST_CHECKED?L"1":L"0",g_settings_path)||
        !WritePrivateProfileStringW(L"Interface",L"ShowDoneTab",SendMessageW(SettingsItem(246),BM_GETCHECK,0,0)==BST_CHECKED?L"1":L"0",g_settings_path)||
        !WritePrivateProfileStringW(L"Interface",L"DesktopWidget",desktop_widget?L"1":L"0",g_settings_path)||
        !WritePrivateProfileStringW(L"Timer",L"Format",workday_percent?L"2":L"0",g_settings_path)||
        !WritePrivateProfileStringW(L"Timer",L"WorkdayMinutes",workday,g_settings_path)||!SaveFolderDiscoveryRoot(root,auto_folders)||
        !SaveSettingsAppearance(russian,density)){
        SettingsTab(0);SetWindowTextW(s_note,g_russian?L"Не удалось сохранить настройки. Проверьте доступ к папке.":L"Could not save settings. Check folder access.");return FALSE;
    }
    if(wcscmp(g_notifications.excluded,preferences.excluded)&&g_image_viewer&&IsWindow(g_image_viewer))DestroyWindow(g_image_viewer);
    if(wcscmp(g_notifications.excluded,preferences.excluded)){g_snapshot.refresh_cache=FALSE;s_reload_tasks=TRUE;}
    g_notifications=preferences;
    g_show_tab_task_counts=SendMessageW(SettingsItem(224),BM_GETCHECK,0,0)==BST_CHECKED;
    g_show_all_tab=SendMessageW(SettingsItem(225),BM_GETCHECK,0,0)==BST_CHECKED;
    g_show_done_tab=SendMessageW(SettingsItem(246),BM_GETCHECK,0,0)==BST_CHECKED;
    s_original_percent=workday_percent;s_original_widget=desktop_widget;s_widget_preview=FALSE;
    ApplyWorkdayDisplay(workday_minutes,workday_percent);
    if(g_desktop_widget_enabled!=desktop_widget)ApplyWidgetPreference(desktop_widget,FALSE);
    s_original_all_tab=g_show_all_tab;s_original_done_tab=g_show_done_tab;s_hidden_tab_fallback=-1;
    s_original_task_alerts=g_notifications.tasks;s_original_comment_alerts=g_notifications.comments;s_original_status_alerts=g_notifications.statuses;s_original_tab_counts=g_show_tab_task_counts;s_preferences_saved=TRUE;
    s_original_sound=g_notifications.sound;
    s_original_startup=startup;s_defaults_staged=FALSE;
    SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),root);
    UpdateOpenFolderBindings(s_window,g_folder_discovery_root);
    if(wcscmp(exclusions,preferences.excluded))SetWindowTextW(SettingsItem(252),preferences.excluded);
    for(int i=0;i<g_snapshot.count;i++)if(NativeEmailExcluded(preferences.excluded,g_snapshot.items[i].latest_comment_email)){
        JiraItem *source=&g_snapshot.items[i];int index=TaskByKey(source->key);
        source->latest_comment[0]=source->latest_comment_id[0]=0;
        if(index>=0){g_tasks[index].unread_comment=FALSE;g_tasks[index].comment_pulse_started=0;}
    }
    TaskPopover *previous=g_active_popover;
    if(g_popover.window){JiraFilterComments(&g_popover.comments,preferences.excluded);UpdateCommentScroll();InvalidateRect(g_popover.text,NULL,TRUE);}
    for(TaskPopover *panel=g_detached_popovers;panel;panel=panel->next)if(panel->kind==1){g_active_popover=panel;JiraFilterComments(&panel->comments,preferences.excluded);UpdateCommentScroll();InvalidateRect(panel->text,NULL,TRUE);}
    g_active_popover=previous;
    BOOL pause=SendMessageW(SettingsItem(270),BM_GETCHECK,0,0)==BST_CHECKED;
    BOOL schedule_changed=g_pause_when_locked!=pause||g_refresh_minutes!=minutes;
    g_pause_when_locked=pause;g_refresh_minutes=minutes;g_tray_task_count=count;
    if(schedule_changed){RefreshPresenceChanged();g_auto_was_allowed=NativeAutoRefreshAllowed(g_pause_when_locked,&g_refresh_presence);ResetAutomaticRefresh(FALSE);}
    ApplySettingsAppearance(russian,density);
    RefreshTaskList();UpdateTooltips();return TRUE;
}
static void QueueSettingsTaskRefresh(void)
{
    if(!s_reload_tasks||InterlockedCompareExchange(&g_jira_closing,0,0))return;
    g_jira_stale=TRUE;
    if(PostMessageW(g_window,WM_COMMAND,IDC_REFRESH,0))s_reload_tasks=FALSE;
}
static void SettingsSaveComplete(void)
{
    SetWindowTextW(s_note,g_russian?L"Настройки сохранены":L"Settings saved");
    QueueSettingsTaskRefresh();
}
static void FreezeSettings(BOOL freeze)
{
    int ids[]={IDOK,210,211,212,213,214,215,224,225,246,267,270,274,IDC_SETTINGS_DESKTOP_WIDGET,IDC_SETTINGS_WORKDAY,IDC_SETTINGS_WORKDAY_PERCENT,IDC_SETTINGS_LANGUAGE,IDC_SETTINGS_FONT_SIZE};for(int i=0;i<_countof(ids);i++)EnableWindow(SettingsItem(ids[i]),!freeze);
    EnableWindow(SettingsItem(252),!freeze);
    EnableAlertModes(freeze);
    EnableWindow(SettingsItem(IDC_SETTINGS_SOUND),!freeze);EnableWindow(SettingsItem(IDC_SETTINGS_LISTEN),!freeze);
    EnableWindow(SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS),!freeze);
    SetFolderSettingsEnabled(freeze);
    UpdateSettingsConnectionCaption();
}
static DWORD WINAPI CheckAccountWorker(void *arg)
{
    AccountCheck *check=arg;JiraConnection client={0};
    BOOL connected=check->replace?JiraConnectWithToken(&client,check->url,check->token):JiraConnect(&client);
    check->ok=connected&&JiraVerifyAccount(&client,check->account,256);
    if(!check->ok)wcscpy_s(check->error,256,client.error);
    JiraDisconnect(&client);PostMessageW(check->window,WM_ACCOUNT_CHECKED,0,(LPARAM)check);return 0;
}
static void BeginAccountCheck(void)
{
    if(UpdateUiBusy()||g_update_handoff){SetWindowTextW(s_note,g_russian?L"Дождитесь завершения операции обновления приложения.":L"Wait for the application update operation.");return;}
    if(g_jira_busy){SetWindowTextW(s_note,g_russian?L"Дождитесь завершения текущего запроса Jira и нажмите «Сохранить» снова.":L"Wait for the current Jira request, then click Save again.");return;}
    wchar_t previous[768];
    int count=SettingsTrayCount();
    if(count<1||count>30){SetWindowTextW(s_note,g_russian?L"Число задач в трее: от 1 до 30.":L"Tray task count must be 1–30.");return;}
    AccountCheck *check=calloc(1,sizeof(*check));if(!check)return;
    check->window=s_window;GetWindowTextW(s_url,check->url,768);GetWindowTextW(s_token,check->token,1201);
    check->replace=check->token[0]!=0;
    JiraConnection parsed={0};BOOL valid=JiraParseUrl(&parsed,check->url);
    if(!valid||(!check->replace&&(!JiraGetUrl(previous,768)||wcscmp(previous,check->url)))){
        SetWindowTextW(s_note,g_russian?L"Укажите HTTPS URL. Для нового адреса нужен токен.":L"Use an HTTPS URL. A new address requires a token.");
        SecureZeroMemory(check,sizeof(*check));free(check);return;
    }
    s_busy=TRUE;g_jira_busy=TRUE;
    FreezeSettings(TRUE);
    SetWindowTextW(s_note,g_russian?L"Проверка аккаунта Jira…":L"Checking Jira account…");
    s_thread=CreateThread(NULL,0,CheckAccountWorker,check,0,NULL);
    if(!s_thread){s_busy=g_jira_busy=FALSE;FreezeSettings(FALSE);SetWindowTextW(s_note,L"Could not start connection check.");SecureZeroMemory(check,sizeof(*check));free(check);}
}
static void ApplySignedOutSettingsUi(const wchar_t *previous_url)
{
    s_replacing_token=FALSE;UpdateSettingsConnectionCaption();
    JiraConnection parsed={0};BOOL valid_url=previous_url&&JiraParseUrl(&parsed,previous_url);
    s_initializing=TRUE;s_has_account=s_connected=FALSE;
    if(valid_url){wcscpy_s(s_original_url,768,previous_url);SetWindowTextW(s_url,previous_url);}
    else{s_original_url[0]=0;SetWindowTextW(s_url,L"");}
    SetWindowTextW(s_token,L"");
    SetWindowTextW(s_note,g_russian?L"Вы вышли. Введите токен для подключения.":L"Signed out. Enter a token to connect.");
    s_initializing=FALSE;LayoutSettings();
    RedrawWindow(s_window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    SetFocus(s_token);
}
static LRESULT CALLBACK SettingsProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_CREATE:{
        s_window=window;s_url=NULL;s_initializing=TRUE;memset(s_counts,0,sizeof(s_counts));s_busy=s_replacing_token=s_reload_tasks=FALSE;s_hover=NULL;s_has_account=s_connected=JiraHasAccount();
        s_original_task_alerts=g_notifications.tasks;s_original_comment_alerts=g_notifications.comments;s_original_status_alerts=g_notifications.statuses;s_original_tab_counts=g_show_tab_task_counts;s_preferences_saved=FALSE;
        s_original_sound=g_notifications.sound;
        s_original_all_tab=g_show_all_tab;s_original_done_tab=g_show_done_tab;s_hidden_tab_fallback=-1;s_defaults_staged=FALSE;
        s_original_russian=g_russian;s_original_density=g_density;
        s_original_percent=g_bar_time;s_original_widget=g_desktop_widget_enabled;s_widget_preview=FALSE;
        s_font=CreateFontW(-S(12),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        s_small=CreateFontW(-S(10),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        s_bold=CreateFontW(-S(12),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI Semibold");
        s_title=CreateFontW(-S(18),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        LOGFONTW link_font={0};GetObjectW(s_font,sizeof(link_font),&link_font);link_font.lfUnderline=TRUE;s_link_underline=CreateFontIndirectW(&link_font);
        HDC measure=GetDC(window);HGDIOBJ old=SelectObject(measure,s_font);int x=14;
        const wchar_t *tabs[]={L"Jira",g_russian?L"О приложении":L"About",g_russian?L"Уведомления":L"Notifications",g_russian?L"Общие":L"General"};
        const int tab_order[]={0,3,2,1};for(int p=0;p<4;p++){int i=tab_order[p];SIZE size;GetTextExtentPoint32W(measure,tabs[i],(int)wcslen(tabs[i]),&size);int width=MulDiv(size.cx,96,g_dpi)+24;SettingsControl(L"BUTTON",tabs[i],WS_TABSTOP|BS_OWNERDRAW,x,14,width,30,200+i,-1);x+=width;}
        SelectObject(measure,old);ReleaseDC(window,measure);
        WNDCLASSW page_class={0};page_class.lpfnWndProc=SettingsPageProcedure;page_class.hInstance=g_instance;page_class.hCursor=LoadCursorW(NULL,IDC_ARROW);page_class.lpszClassName=L"Task Manager.SettingsPage";RegisterClassW(&page_class);
        s_notification_scroll=s_general_scroll=0;
        s_general=CreateWindowExW(WS_EX_CONTROLPARENT,page_class.lpszClassName,L"",WS_CHILD|WS_CLIPCHILDREN|WS_VSCROLL,0,0,0,0,window,NULL,g_instance,NULL);
        s_notifications=CreateWindowExW(WS_EX_CONTROLPARENT,page_class.lpszClassName,L"",WS_CHILD|WS_CLIPCHILDREN|WS_VSCROLL,S(20),S(52),S(390),S(248),window,NULL,g_instance,NULL);
        if(!s_general||!s_notifications)return -1;
        HWND sound=SettingsControl(L"BUTTON",g_russian?L"Звук уведомлений Jira":L"Jira notification sound",WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,IDC_SETTINGS_SOUND,2);
        HWND listen=SettingsControl(L"BUTTON",g_russian?L"Прослушать":L"Preview sound",WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,IDC_SETTINGS_LISTEN,2);
        SetWindowSubclass(sound,SettingsButtonProcedure,1,0);SetWindowSubclass(listen,SettingsButtonProcedure,1,0);
        SendMessageW(sound,BM_SETCHECK,g_notifications.sound?BST_CHECKED:BST_UNCHECKED,0);
        for(int i=0;i<4;i++){
            HWND heading=SettingsControl(L"STATIC",L"",SS_CENTERIMAGE|(i?SS_CENTER:SS_LEFT),0,0,0,0,ALERT_HEADING+i,2);
            SendMessageW(heading,WM_SETFONT,(WPARAM)s_bold,TRUE);
        }
        for(int i=0;i<ALERT_COUNT;i++){
            SettingsControl(L"STATIC",L"",SS_CENTERIMAGE|SS_NOPREFIX,0,0,0,0,ALERT_LABEL_ID+i,2);
            for(int col=0;col<3;col++){
                /* BS_ICON keeps the accessible caption out of the checkbox cell. */
                HWND check=SettingsControl(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX|BS_ICON,0,0,0,0,AlertCellId(i,col),2);
                SetWindowSubclass(check,SettingsButtonProcedure,1,0);
            }
            if(alert_events[i].hint_ru){
                HWND hint=SettingsControl(L"STATIC",L"",SS_NOPREFIX,0,0,0,0,ALERT_HINT_ID+i,2);
                SendMessageW(hint,WM_SETFONT,(WPARAM)s_small,TRUE);
            }
        }
        SetAlertRows(&g_notifications);
        SettingsControl(L"STATIC",g_russian?L"Скрывать комментарии от":L"Hide comments from",0,12,172,340,22,256,2);
        SettingsControl(L"EDIT",g_notifications.excluded,WS_TABSTOP|WS_BORDER|ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL,12,202,340,70,252,2);
        SendMessageW(SettingsItem(252),EM_SETLIMITTEXT,NATIVE_EXCLUDED_EMAILS_CAPACITY-1,0);
        SettingsControl(L"STATIC",g_russian?L"Почты через запятую. Комментарии скрыты, без уведомлений. Работает, если Jira передаёт почту автора.":L"Comma-separated emails. Comments are hidden, without alerts. Requires author email from Jira.",0,12,286,340,56,255,2);
        SendMessageW(SettingsItem(255),WM_SETFONT,(WPARAM)s_small,TRUE);
        SetWindowSubclass(SettingsItem(252),SettingsEditProcedure,1,0);
        for(int i=0;i<s_counts[2];i++){
            HWND child=s_pages[2][i];
            if(GetParent(child)==s_notifications&&(GetWindowLongPtrW(child,GWL_STYLE)&WS_TABSTOP))
                SetWindowSubclass(child,AlertInput,2,0);
        }
        SettingsControl(L"STATIC",L"URL",0,26,60,360,18,209,0);
        s_url=SettingsControl(L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,30,91,390,26,210,0);
        SendMessageW(s_url,EM_SETLIMITTEXT,512,0);s_original_url[0]=0;if(JiraGetUrl(s_original_url,768))SetWindowTextW(s_url,s_original_url);
        SettingsControl(L"STATIC",L"Personal access token",0,26,114,360,18,218,0);
        s_token=SettingsControl(L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL|ES_PASSWORD,30,154,390,26,211,0);
        SendMessageW(s_token,EM_SETLIMITTEXT,1200,0);
        SettingsControl(L"STATIC",g_russian?L"Создать в Jira: Профиль → Personal Access Tokens\r\nСохраняется после проверки · Хранилище Windows":L"Create in Jira: Profile → Personal Access Tokens\r\nSaved after verification · Windows Credential Manager",0,26,166,360,48,219,0);
        SettingsControl(L"STATIC",g_russian?L"Аккаунт Jira":L"Jira account",0,34,121,220,15,216,0);
        SettingsControl(L"STATIC",g_snapshot.account[0]?g_snapshot.account:(g_russian?L"Подключён":L"Connected"),0,34,137,220,18,217,0);
        SettingsControl(L"BUTTON",g_russian?L"Выйти":L"Sign out",WS_TABSTOP|BS_OWNERDRAW,326,121,54,28,215,0);
        SettingsControl(L"STATIC",g_russian?L"Интервал обновления, мин":L"Update interval, min",SS_CENTERIMAGE,26,170,155,25,221,0);
        INITCOMMONCONTROLSEX trackbar={sizeof(trackbar),ICC_BAR_CLASSES};InitCommonControlsEx(&trackbar);
        s_interval=SettingsControl(TRACKBAR_CLASSW,L"",WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,26,190,224,24,212,0);
        SendMessageW(s_interval,TBM_SETRANGE,TRUE,MAKELPARAM(15,45));SendMessageW(s_interval,TBM_SETLINESIZE,0,5);SendMessageW(s_interval,TBM_SETPAGESIZE,0,5);
        SendMessageW(s_interval,TBM_SETPOS,TRUE,NativeRefreshIntervalNormalize(g_refresh_minutes));
        SetWindowSubclass(s_interval,SettingsSliderProcedure,1,0);
        SettingsControl(L"STATIC",L"",SS_CENTERIMAGE|SS_RIGHT,258,190,65,24,226,0);
        SettingsControl(L"STATIC",L"15",SS_CENTER,26,213,28,14,227,0);
        SettingsControl(L"STATIC",L"30",SS_CENTER,124,213,28,14,228,0);
        SettingsControl(L"STATIC",L"45",SS_CENTER,222,213,28,14,229,0);
        SettingsControl(L"STATIC",SettingsRefreshGuidance(),0,26,242,378,40,269,0);
        SettingsControl(L"STATIC",L"",0,34,158,100,20,271,0);
        SettingsControl(L"BUTTON",L"",WS_TABSTOP|BS_OWNERDRAW,270,154,130,26,274,0);UpdateSettingsConnectionCaption();
        SettingsControl(L"BUTTON",g_russian?L"Приостанавливать обновления при блокировке компьютера":L"Pause updates when the computer is locked",WS_TABSTOP|BS_AUTOCHECKBOX,26,300,378,26,270,0);
        SendMessageW(SettingsItem(270),BM_SETCHECK,g_pause_when_locked?BST_CHECKED:BST_UNCHECKED,0);
        UpdateSettingsRefreshReadout();
        /* LayoutSettings positions these controls. Creation order sets keyboard order. */
        SettingsControl(L"STATIC",g_russian?L"Интерфейс":L"Appearance",SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_APPEARANCE,3);
        SettingsControl(L"STATIC",g_russian?L"Язык":L"Language",SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_LANGUAGE_LABEL,3);
        HWND language=SettingsControl(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST,0,0,0,0,IDC_SETTINGS_LANGUAGE,3);
        SendMessageW(language,CB_ADDSTRING,0,(LPARAM)L"English");
        SendMessageW(language,CB_ADDSTRING,0,(LPARAM)L"Русский");
        SendMessageW(language,CB_SETCURSEL,g_russian,0);
        SettingsControl(L"STATIC",g_russian?L"Размер шрифта":L"Font size",SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_FONT_SIZE_LABEL,3);
        SettingsControl(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST,0,0,0,0,IDC_SETTINGS_FONT_SIZE,3);
        SetSettingsFontSizeOptions(g_density);
        SettingsControl(L"STATIC",g_russian?L"Рабочий день":L"Workday",SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_WORKDAY_SECTION,3);
        SettingsControl(L"STATIC",g_russian?L"Длительность по умолчанию":L"Default workday length",SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_WORKDAY_LABEL,3);
        wchar_t workday_text[16];swprintf(workday_text,_countof(workday_text),L"%02u:%02u",g_workday_default_minutes/60,g_workday_default_minutes%60);
        HWND workday_edit=SettingsControl(L"EDIT",workday_text,WS_TABSTOP|ES_CENTER|ES_AUTOHSCROLL,0,0,0,0,IDC_SETTINGS_WORKDAY,3);
        SendMessageW(workday_edit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
        SendMessageW(workday_edit,EM_SETLIMITTEXT,5,0);
        SettingsControl(L"STATIC",SettingsWorkdayHint(),SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_WORKDAY_HINT,3);
        HWND percent=SettingsControl(L"BUTTON",SettingsWorkdayPercentLabel(),WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,IDC_SETTINGS_WORKDAY_PERCENT,3);
        SendMessageW(percent,BM_SETCHECK,g_bar_time?BST_CHECKED:BST_UNCHECKED,0);
        SettingsControl(L"STATIC",g_russian?L"Список задач":L"Task list",SS_CENTERIMAGE,0,0,0,0,248,3);
        SettingsControl(L"BUTTON",g_russian?L"Показывать количество задач во вкладках":L"Show task totals in tabs",WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,224,3);
        SendMessageW(SettingsItem(224),BM_SETCHECK,g_show_tab_task_counts?BST_CHECKED:BST_UNCHECKED,0);
        SettingsControl(L"BUTTON",g_russian?L"Показывать вкладку «Все»":L"Show the All tab",WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,225,3);
        SendMessageW(SettingsItem(225),BM_SETCHECK,g_show_all_tab?BST_CHECKED:BST_UNCHECKED,0);
        SettingsControl(L"BUTTON",g_russian?L"Показывать вкладку «Готово»":L"Show the Done tab",WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,246,3);
        SendMessageW(SettingsItem(246),BM_SETCHECK,g_show_done_tab?BST_CHECKED:BST_UNCHECKED,0);
        SettingsControl(L"STATIC",g_russian?L"Запуск и трей":L"Startup and tray",SS_CENTERIMAGE,0,0,0,0,247,3);
        SettingsControl(L"BUTTON",g_russian?L"Запускать вместе с Windows":L"Start with Windows",WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,214,3);
        s_original_startup=NativeStartupEnabled();SendMessageW(SettingsItem(214),BM_SETCHECK,s_original_startup?BST_CHECKED:BST_UNCHECKED,0);
        SettingsControl(L"BUTTON",g_russian?L"Показывать виджет с уведомлениями":L"Show desktop notification widget",
            WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,IDC_SETTINGS_DESKTOP_WIDGET,3);
        SendMessageW(SettingsItem(IDC_SETTINGS_DESKTOP_WIDGET),BM_SETCHECK,g_desktop_widget_enabled?BST_CHECKED:BST_UNCHECKED,0);
        SettingsControl(L"STATIC",SettingsTrayLabel(),SS_CENTERIMAGE,0,0,0,0,222,3);
        HWND tray_slider=SettingsControl(TRACKBAR_CLASSW,L"",WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,0,0,0,0,213,3);
        SendMessageW(tray_slider,TBM_SETRANGE,TRUE,MAKELPARAM(1,30));SendMessageW(tray_slider,TBM_SETLINESIZE,0,1);SendMessageW(tray_slider,TBM_SETPAGESIZE,0,5);
        SendMessageW(tray_slider,TBM_SETPOS,TRUE,max(1,min(30,g_tray_task_count)));
        SetWindowSubclass(tray_slider,SettingsSliderProcedure,1,0);
        SettingsControl(L"STATIC",L"",SS_CENTERIMAGE|SS_RIGHT,0,0,0,0,263,3);
        SettingsControl(L"STATIC",L"1",SS_CENTER,0,0,0,0,264,3);
        SettingsControl(L"STATIC",L"15",SS_CENTER,0,0,0,0,265,3);
        SettingsControl(L"STATIC",L"30",SS_CENTER,0,0,0,0,266,3);UpdateSettingsTrayReadout();
        SettingsControl(L"STATIC",g_russian?L"Папки задач":L"Issue folders",SS_CENTERIMAGE,0,0,0,0,IDC_SETTINGS_FOLDER_TITLE,3);
        HWND auto_folder=SettingsControl(L"BUTTON",g_russian?L"Автоматически находить папки задач":L"Find issue folders automatically",
            WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,IDC_SETTINGS_FOLDER_AUTO,3);
        SendMessageW(auto_folder,BM_SETCHECK,g_folder_saved_enabled?BST_CHECKED:BST_UNCHECKED,0);
        HWND folder_root=SettingsControl(L"EDIT",g_folder_saved_root,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,IDC_SETTINGS_FOLDER_ROOT,3);
        SendMessageW(folder_root,EM_SETLIMITTEXT,TASK_FOLDER_PATH_CAP-2,0);SetFolderDiscoveryCue();
        SettingsControl(L"BUTTON",g_russian?L"Выбрать…":L"Browse…",WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,IDC_SETTINGS_FOLDER_BROWSE,3);
        SettingsControl(L"STATIC",FolderDiscoveryHint(),0,0,0,0,0,IDC_SETTINGS_FOLDER_HINT,3);
        SetFolderSettingsEnabled(FALSE);
        SettingsControl(L"BUTTON",g_russian?L"Управлять привязками…":L"Manage folder links…",WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,IDC_SETTINGS_FOLDER_BINDINGS,3);
        s_note=SettingsControl(L"STATIC",L"",0,26,343,378,20,223,-1);
        SetWindowSubclass(s_note,SettingsNoteProcedure,1,0);
        SettingsControl(L"STATIC",APP_TITLE,0,0,0,0,0,230,1);
        SettingsControl(L"STATIC",L"",SS_CENTERIMAGE,0,0,0,0,268,1);
        SettingsControl(L"STATIC",L"",SS_NOPREFIX,0,0,0,0,231,1);
        SettingsControl(L"STATIC",L"",SS_CENTERIMAGE,0,0,0,0,232,1);
        SettingsControl(L"STATIC",L"",0,0,0,0,0,235,1);
        SettingsControl(L"BUTTON",L"",WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,242,1);
        SettingsControl(L"STATIC",L"",SS_CENTERIMAGE,0,0,0,0,236,1);
        SettingsControl(L"BUTTON",L"",WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,238,1);
        SettingsControl(L"BUTTON",L"",WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,234,1);
        SetAboutCaptions();
        SettingsControl(L"BUTTON",g_russian?L"По умолчанию":L"Defaults",WS_TABSTOP|BS_OWNERDRAW,14,392,118,28,267,-1);
        SettingsControl(L"BUTTON",g_russian?L"Отмена":L"Cancel",WS_TABSTOP|BS_OWNERDRAW,265,392,76,28,IDCANCEL,-1);
        SettingsControl(L"BUTTON",g_russian?L"Сохранить":L"Save",WS_TABSTOP|BS_OWNERDRAW,349,392,85,28,IDOK,-1);
        int small_ids[]={216,219,223,227,228,229,231,264,265,266,268,269,271,IDC_SETTINGS_WORKDAY_HINT,IDC_SETTINGS_FOLDER_HINT};for(int i=0;i<_countof(small_ids);i++)SendMessageW(SettingsItem(small_ids[i]),WM_SETFONT,(WPARAM)s_small,TRUE);
        SendMessageW(GetDlgItem(window,230),WM_SETFONT,(WPARAM)s_title,TRUE);
        int section_ids[]={232,236,IDC_SETTINGS_APPEARANCE,IDC_SETTINGS_WORKDAY_SECTION,248,247,IDC_SETTINGS_FOLDER_TITLE};
        for(int i=0;i<_countof(section_ids);i++)SendMessageW(SettingsItem(section_ids[i]),WM_SETFONT,(WPARAM)s_bold,TRUE);
        for(HWND child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){
            wchar_t name[32];GetClassNameW(child,name,32);
            if(!wcscmp(name,L"EDIT"))SetWindowSubclass(child,SettingsEditProcedure,1,0);
            if(!wcsicmp(name,L"BUTTON"))SetWindowSubclass(child,SettingsButtonProcedure,1,0);
        }
        for(int i=0;i<s_counts[3];i++){
            HWND child=s_pages[3][i];
            wchar_t name[32];GetClassNameW(child,name,32);
            if(!wcscmp(name,L"BUTTON"))SetWindowSubclass(child,SettingsButtonProcedure,1,0);
            if(GetWindowLongPtrW(child,GWL_STYLE)&WS_TABSTOP)SetWindowSubclass(child,GeneralSettingsInput,2,0);
        }
        ApplyWindowCaptionTheme(window);UpdateSettingsCheckboxThemes();s_initializing=FALSE;UpdateUiAttach(window);SettingsTab(0);return 0;
    }
    case WM_HSCROLL:
        if((HWND)lp==s_interval){SendMessageW(s_interval,TBM_SETPOS,TRUE,SettingsRefreshMinutes());UpdateSettingsRefreshReadout();return 0;}
        if((HWND)lp==SettingsItem(213)){UpdateSettingsTrayReadout();return 0;}break;
    case WM_COMMAND:
        if(HIWORD(wp)==BN_CLICKED&&!s_initializing&&!s_busy){
            int command=LOWORD(wp);
            if(command==IDC_SETTINGS_SOUND)EnableAlertModes(FALSE);
            for(int i=0;i<ALERT_COUNT;i++){
                if(command==ALERT_POPUP_ID+i)
                    s_alert_mode[i]=SendMessageW(SettingsItem(command),BM_GETCHECK,0,0)==BST_CHECKED?1:0;
                else if(command==ALERT_SOUND_ID+i)
                    s_alert_mode[i]=SendMessageW(SettingsItem(command),BM_GETCHECK,0,0)==BST_CHECKED?2:1;
                else if(command!=AlertCheckId(i))continue;
                EnableAlertModes(FALSE);break;
            }
        }
        if((LOWORD(wp)==IDC_SETTINGS_WORKDAY_PERCENT||LOWORD(wp)==IDC_SETTINGS_DESKTOP_WIDGET)&&
            HIWORD(wp)==BN_CLICKED&&!s_initializing&&!s_busy){
            HWND control=SettingsItem(LOWORD(wp));
            if(!IsWindowEnabled(control))return 0;
            BOOL checked=SendMessageW(control,BM_GETCHECK,0,0)==BST_CHECKED;
            if(LOWORD(wp)==IDC_SETTINGS_WORKDAY_PERCENT)ApplyWorkdayDisplay(g_workday_default_minutes,checked);
            else{
                if(!s_widget_preview)s_was_dismissed=g_widget_dismissed;
                s_widget_preview=TRUE;
                ApplyWidgetPreference(checked,FALSE);
            }
            return 0;
        }
        if(LOWORD(wp)==IDC_SETTINGS_LANGUAGE||LOWORD(wp)==IDC_SETTINGS_FONT_SIZE){
            HWND combo=SettingsItem(LOWORD(wp));
            if(!s_initializing&&!s_busy&&IsWindowEnabled(combo)&&
               (HIWORD(wp)==CBN_CLOSEUP||(HIWORD(wp)==CBN_SELCHANGE&&!SendMessageW(combo,CB_GETDROPPEDSTATE,0,0))))
                ApplySettingsAppearance(SettingsComboSelection(IDC_SETTINGS_LANGUAGE,g_russian),
                    SettingsComboSelection(IDC_SETTINGS_FONT_SIZE,g_density));
            return 0;
        }
        if(LOWORD(wp)==267){
            if(s_busy||g_jira_busy||UpdateUiBusy()||g_update_handoff||!IsWindowEnabled(SettingsItem(267))){
                SetWindowTextW(s_note,g_russian?L"Дождитесь завершения текущей операции.":L"Wait for the current operation to finish.");return 0;
            }
            ResetSettingsDraft();return 0;
        }
        if(LOWORD(wp)==252&&(HIWORD(wp)==EN_CHANGE||HIWORD(wp)==EN_UPDATE)){UpdateExclusionScrollBar();return 0;}
        if(LOWORD(wp)==IDC_SETTINGS_LISTEN&&HIWORD(wp)==BN_CLICKED&&!s_busy){PlayTaskletNotice();return 0;}
        if((LOWORD(wp)==224||LOWORD(wp)==225||LOWORD(wp)==246||LOWORD(wp)==250||LOWORD(wp)==251||LOWORD(wp)==261||LOWORD(wp)==IDC_SETTINGS_SOUND)&&HIWORD(wp)==BN_CLICKED&&!s_initializing&&!s_busy){ApplySettingsCheckboxPreview();return 0;}
        if(LOWORD(wp)==IDC_SETTINGS_FOLDER_AUTO&&HIWORD(wp)==BN_CLICKED&&!s_initializing&&!s_busy){
            SetFolderSettingsEnabled(FALSE);
            wchar_t root[TASK_FOLDER_PATH_CAP]=L"";
            if(FolderAutoChecked())GetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),root,_countof(root));
            StrTrimW(root,L" \t");
            ApplyFolderDiscoveryRoot(TaskFolderPathSyntax(root)?root:L"");
            UpdateOpenFolderBindings(window,root);
            return 0;
        }
        if(LOWORD(wp)==IDC_SETTINGS_FOLDER_ROOT&&HIWORD(wp)==EN_CHANGE){
            SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_HINT),FolderDiscoveryHint());
            if(g_folder_preview_owner==window)SetTimer(window,SETTINGS_FOLDER_PREVIEW_TIMER,450,NULL);
            return 0;
        }
        if(LOWORD(wp)==IDC_SETTINGS_FOLDER_BROWSE&&!s_busy&&FolderAutoChecked()){
            wchar_t current[TASK_FOLDER_PATH_CAP];
            GetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),current,_countof(current));
            PWSTR path=ChooseTaskFolderFrom(window,TaskFolderPathSyntax(current)?current:NULL);
            if(path){
                if(TaskFolderPathSyntax(path))SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),path);
                else SetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_HINT),g_russian?L"Этот путь не поддерживается.":L"This path is unsupported.");
            }
            CoTaskMemFree(path);return 0;
        }
        if(LOWORD(wp)==IDC_SETTINGS_FOLDER_BINDINGS&&!s_busy){
            wchar_t root[TASK_FOLDER_PATH_CAP];
            GetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),root,_countof(root));StrTrimW(root,L" \t");
            OpenFolderBindings(window,FolderAutoChecked()?root:L"");return 0;
        }
        if(LOWORD(wp)==242){
            if(UpdateHasAction())UpdateDetailsOpen(window);
            else UpdateUiBeginCheck(window);
            return 0;
        }
        if(LOWORD(wp)==210&&HIWORD(wp)==EN_CHANGE&&!s_initializing&&!s_busy){
            wchar_t entered[768];GetWindowTextW(s_url,entered,768);BOOL connected=s_has_account&&!wcscmp(entered,s_original_url);
            if(connected&&GetWindowTextLengthW(s_token))s_replacing_token=TRUE;
            s_connected=connected;RefreshSettingsAccountInfo();UpdateSettingsConnectionCaption();LayoutSettings();return 0;
        }
        if(LOWORD(wp)==274&&!s_busy&&s_connected){
            s_replacing_token=!s_replacing_token;
            if(!s_replacing_token)SetWindowTextW(s_token,L"");
            SetWindowTextW(s_note,L"");
            UpdateSettingsConnectionCaption();LayoutSettings();SetFocus(s_replacing_token?s_token:SettingsItem(274));return 0;
        }
        if(LOWORD(wp)>=200&&LOWORD(wp)<=203){SettingsTab(LOWORD(wp)-200);return 0;}
        if(LOWORD(wp)==IDOK&&!s_busy){
            if(s_replacing_token&&!GetWindowTextLengthW(s_token)){
                SettingsTab(0);SetWindowTextW(s_note,g_russian?L"Введите новый токен или отмените замену.":L"Enter a new token or cancel replacement.");SetFocus(s_token);return 0;
            }
            if(UpdateUiBusy()||g_update_handoff){SettingsTab(0);SetWindowTextW(s_note,g_russian?L"Дождитесь завершения обновления приложения.":L"Wait for the application update operation.");return 0;}
            wchar_t url[768];GetWindowTextW(s_url,url,_countof(url));
            if(!GetWindowTextLengthW(s_token)&&!wcscmp(url,s_original_url)){
                if(g_jira_busy){SettingsTab(0);SetWindowTextW(s_note,g_russian?L"Дождитесь текущего запроса Jira.":L"Wait for the current Jira request.");return 0;}
                if(SaveNativePreferences())SettingsSaveComplete();
                return 0;
            }
            BeginAccountCheck();return 0;
        }
        if(LOWORD(wp)==215&&!s_busy){
            if(UpdateUiBusy()||g_update_handoff)return 0;
            if(g_jira_busy){SetWindowTextW(s_note,g_russian?L"Дождитесь завершения текущего запроса Jira перед выходом.":L"Wait for the current Jira request before signing out.");return 0;}
            wchar_t signed_out_url[768];GetWindowTextW(s_url,signed_out_url,768);
            s_busy=g_jira_busy=TRUE;
            int answer=MessageBoxW(window,g_russian?L"Выйти из Jira в " APP_TITLE L"?":L"Sign out of Jira in " APP_TITLE L"?",APP_TITLE,MB_YESNO|MB_ICONQUESTION);
            s_busy=g_jira_busy=FALSE;if(answer!=IDYES)return 0;
            if(!JiraSnapshotCacheRemove(g_settings_path)){
                SetWindowTextW(s_note,g_russian?L"Не удалось удалить локальный кэш задач. Закройте использующие его программы и повторите выход.":L"Could not remove the local task cache. Close programs using it and retry signing out.");return 0;
            }
            if(!JiraSignOut()){SetWindowTextW(s_note,g_russian?L"Не удалось полностью удалить учётные данные Native. Повторите выход.":L"Could not fully remove Native credentials. Try signing out again.");return 0;}
            s_has_account=s_connected=FALSE;s_reload_tasks=FALSE;g_jira_stale=TRUE;g_updated_time=(SYSTEMTIME){0};
            FreeTaskItems();g_status_count=0;JiraFreeSnapshot(&g_snapshot);
            for(int i=0;i<3;i++)g_filter_masks[i]=~0ull;
            wcscpy_s(g_jira_message,256,g_russian?L"Вы вышли из Jira. Подключитесь в настройках.":L"Signed out of Jira. Connect in settings.");RefreshTaskList();RefreshWidgetFolderDetailsRows();UpdateLastUpdated();
            SetInitialView(INITIAL_SIGNED_OUT);
            RefreshPlan();
            SetActivityScope(NULL);
            ApplySignedOutSettingsUi(signed_out_url);return 0;
        }
        if(LOWORD(wp)==234){
            wchar_t folder[MAX_PATH],parameters[MAX_PATH+3],explorer[MAX_PATH];
            DWORD executable_length=GetModuleFileNameW(NULL,folder,MAX_PATH);
            BOOL valid=executable_length>0&&executable_length<MAX_PATH&&TaskManagerDiagnosticsDirectory(folder,folder,MAX_PATH);
            int result=valid?SHCreateDirectoryExW(window,folder,NULL):ERROR_BAD_PATHNAME;
            DWORD attributes=valid?GetFileAttributesW(folder):INVALID_FILE_ATTRIBUTES;
            if((result!=ERROR_SUCCESS&&result!=ERROR_ALREADY_EXISTS&&result!=ERROR_FILE_EXISTS)||attributes==INVALID_FILE_ATTRIBUTES||!(attributes&FILE_ATTRIBUTE_DIRECTORY)){
                MessageBoxW(window,g_russian?L"Не удалось создать папку diagnostics приложения.":L"Could not create the application diagnostics folder.",APP_TITLE,MB_OK|MB_ICONERROR);return 0;
            }
            UINT length=GetWindowsDirectoryW(explorer,MAX_PATH);
            if(!length||length>=MAX_PATH||!PathAppendW(explorer,L"explorer.exe"))return 0;
            swprintf(parameters,MAX_PATH+3,L"\"%ls\"",folder);
            if((INT_PTR)ShellExecuteW(window,L"open",explorer,parameters,NULL,SW_SHOWNORMAL)<=32)
                MessageBoxW(window,g_russian?L"Не удалось открыть Проводник Windows.":L"Could not open Windows Explorer.",APP_TITLE,MB_OK|MB_ICONERROR);
            return 0;
        }
        if(LOWORD(wp)==238){ShellExecuteW(window,L"open",L"https://t.me/gooroman",NULL,NULL,SW_SHOWNORMAL);return 0;}
        if(LOWORD(wp)==IDCANCEL){SendMessageW(window,WM_CLOSE,0,0);return 0;}break;
    case WM_ACCOUNT_CHECKED:{
        AccountCheck *check=(AccountCheck*)lp;CloseHandle(s_thread);s_thread=NULL;s_busy=g_jira_busy=FALSE;
        /* Validate and persist preferences before committing the new credential. */
        if(check->ok&&!SaveNativePreferences()){check->ok=FALSE;GetWindowTextW(s_note,check->error,256);}
        if(check->ok&&check->replace){
            if(!JiraSaveAccount(check->url,check->token)){check->ok=FALSE;wcscpy_s(check->error,256,L"Could not save account in Windows Credential Manager.");}
            else{s_reload_tasks=TRUE;SetActivityScope(NULL);}
        }
        if(check->ok){
            s_has_account=s_connected=TRUE;s_replacing_token=FALSE;
            wcscpy_s(s_original_url,_countof(s_original_url),check->url);
            SetWindowTextW(s_token,L"");
            SetWindowTextW(SettingsItem(217),check->account);
            FreezeSettings(FALSE);LayoutSettings();
            SettingsSaveComplete();
        }else{
            SetWindowTextW(s_note,check->error);SettingsTab(0);FreezeSettings(FALSE);
            QueueSettingsTaskRefresh();
        }
        SecureZeroMemory(check,sizeof(*check));free(check);return 0;
    }
    case WM_CLOSE:if(s_busy){MessageBeep(MB_ICONINFORMATION);return 0;}DestroyWindow(window);return 0;
    case WM_SIZE:if(s_url)LayoutSettings();return 0;
    case WM_DESTROY:
        UpdateUiCancel();
        CloseFolderBindingsPreview(window);
        if(!InterlockedCompareExchange(&g_jira_closing,0,0))
            ApplyFolderDiscoveryRoot(g_folder_saved_enabled?g_folder_saved_root:L"");
        if(!s_preferences_saved){
            g_notifications.tasks=s_original_task_alerts;g_notifications.comments=s_original_comment_alerts;g_notifications.statuses=s_original_status_alerts;
            g_notifications.sound=s_original_sound;
            g_show_tab_task_counts=s_original_tab_counts;g_show_all_tab=s_original_all_tab;g_show_done_tab=s_original_done_tab;
            if(g_tab==1&&((s_hidden_tab_fallback==0&&s_original_all_tab)||(s_hidden_tab_fallback==2&&s_original_done_tab))){g_tab=s_hidden_tab_fallback;RefreshTaskList();}
            RefreshSettingsPreview();
        }
        SetWindowTextW(s_token,L"");s_window=NULL;s_general=NULL;s_notifications=NULL;DeleteObject(s_font);DeleteObject(s_small);DeleteObject(s_bold);DeleteObject(s_title);DeleteObject(s_link_underline);s_link_underline=NULL;
        if(InterlockedCompareExchange(&g_jira_closing,0,0)){
            g_russian=s_original_russian;
            g_density=s_original_density;
            g_bar_time=s_original_percent;
            g_desktop_widget_enabled=s_original_widget;
        }else{
            RestoreDisplayPreview();
            ApplySettingsAppearance(s_original_russian,s_original_density);
        }
        QueueSettingsTaskRefresh();
        return 0;
    case WM_TIMER:
        if(wp==SETTINGS_FOLDER_PREVIEW_TIMER){
            KillTimer(window,SETTINGS_FOLDER_PREVIEW_TIMER);
            wchar_t root[TASK_FOLDER_PATH_CAP];
            GetWindowTextW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),root,_countof(root));StrTrimW(root,L" \t");
            UpdateOpenFolderBindings(window,FolderAutoChecked()?root:L"");return 0;
        }
        break;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{
        HDC dc=(HDC)wp;int id=GetDlgCtrlID((HWND)lp);BOOL muted=id==209||id==216||id==219||id==223||(id>=227&&id<=229)||id==231||id==239||id==241||id==255||(id>=264&&id<=266)||id==268||id==269||id==271||id==IDC_SETTINGS_WORKDAY_HINT||id==IDC_SETTINGS_FOLDER_HINT;
        if(id>=ALERT_HINT_ID&&id<ALERT_HINT_ID+ALERT_COUNT)muted=TRUE;
        BOOL input=message!=WM_CTLCOLORSTATIC;SetTextColor(dc,muted?MutedColor():TextColor());SetBkColor(dc,input?PanelColor():WindowColor());return (LRESULT)(input?g_panel_brush:g_window_brush);
    }
    case WM_ERASEBKGND:{RECT r;GetClientRect(window,&r);FillRect((HDC)wp,&r,g_window_brush);return 1;}
    case WM_PRINTCLIENT:return SendMessageW(window,WM_PAINT,wp,lp);
    case WM_PAINT:{PAINTSTRUCT paint={0};HDC dc=wp?(HDC)wp:BeginPaint(window,&paint);RECT client;GetClientRect(window,&client);RECT r={S(14),S(44),client.right-S(14),client.bottom-S(52)};HBRUSH b=CreateSolidBrush(g_dark?RGB(65,65,68):RGB(210,210,210));FrameRect(dc,&r,b);
        if(s_tab==0){
            if(s_connected&&!s_replacing_token){RECT account={S(26),S(114),client.right-S(26),S(184)};FrameRect(dc,&account,b);}
            int edits[]={210,211};for(int i=0;i<_countof(edits);i++){
                HWND edit=GetDlgItem(window,edits[i]);if(!(GetWindowLongPtrW(edit,GWL_STYLE)&WS_VISIBLE))continue;
                RECT box;GetWindowRect(edit,&box);MapWindowPoints(NULL,window,(POINT*)&box,2);InflateRect(&box,S(6),S(3));
                FillRect(dc,&box,g_panel_brush);HBRUSH edge=CreateSolidBrush(GetFocus()==edit?AccentColor():(g_dark?RGB(85,85,90):RGB(175,175,175)));FrameRect(dc,&box,edge);DeleteObject(edge);
            }
        }else if(s_tab==1){
            const int dividers[]={s_about_update_divider_y,s_about_support_divider_y};
            for(int i=0;i<_countof(dividers);i++){
                int y=S(dividers[i]);RECT divider={S(26),y,client.right-S(26),y+1};FillRect(dc,&divider,b);
            }
        }
        DeleteObject(b);if(!wp)EndPaint(window,&paint);return 0;}
    case WM_DRAWITEM:{
        DRAWITEMSTRUCT *draw=(DRAWITEMSTRUCT*)lp;RECT r=draw->rcItem;BOOL tab=draw->CtlID>=200&&draw->CtlID<=203,link=IsSettingsLink(draw->CtlID);
        BOOL update_action=draw->CtlID==242&&!(draw->itemState&ODS_DISABLED)&&UpdateHasAction();
        COLORREF background=!tab&&!link&&(s_hover==draw->hwndItem||(draw->itemState&ODS_SELECTED))?(g_dark?RGB(52,57,64):RGB(231,235,240)):WindowColor();HBRUSH fill=CreateSolidBrush(background);FillRect(draw->hDC,&r,fill);DeleteObject(fill);
        BOOL link_emphasis=link&&!(draw->itemState&ODS_DISABLED)&&(s_hover==draw->hwndItem||((draw->itemState&ODS_FOCUS)&&!(draw->itemState&ODS_NOFOCUSRECT)&&!GetPropW(draw->hwndItem,L"Tasklet.Settings.MouseFocus")));
        COLORREF color=draw->itemState&ODS_DISABLED?MutedColor():link?((draw->itemState&ODS_SELECTED)?(g_dark?RGB(150,220,255):RGB(0,85,150)):AccentColor()):TextColor();
        SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,color);HGDIOBJ previous_font=SelectObject(draw->hDC,link_emphasis&&s_link_underline?s_link_underline:s_font);
        wchar_t text[64];GetWindowTextW(draw->hwndItem,text,64);DrawTextW(draw->hDC,text,-1,&r,(link?DT_LEFT:DT_CENTER)|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(draw->hDC,previous_font);
        if(!tab&&!link){
            BOOL focus=(draw->itemState&ODS_FOCUS)&&(draw->CtlID!=242||!(draw->itemState&ODS_NOFOCUSRECT));
            BOOL accent=draw->CtlID==IDOK||update_action||s_hover==draw->hwndItem||focus;
            HBRUSH border=CreateSolidBrush(accent?AccentColor():(g_dark?RGB(85,85,90):RGB(175,175,175)));
            FrameRect(draw->hDC,&r,border);DeleteObject(border);
        }
        if((int)draw->CtlID-200==s_tab){r.top=r.bottom-S(2);HBRUSH b=CreateSolidBrush(AccentColor());FillRect(draw->hDC,&r,b);DeleteObject(b);}return TRUE;
    }
    }return DefWindowProcW(window,message,wp,lp);
}
static void OpenSettingsWindow(void)
{
    if(s_window&&IsWindow(s_window)){
        ShowWindow(s_window,SW_RESTORE);PositionSettingsWindow(s_window);SetForegroundWindow(s_window);return;
    }
    WNDCLASSW wc={0};wc.lpfnWndProc=SettingsProcedure;wc.hInstance=g_instance;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.lpszClassName=L"Task Manager.Settings";
    wc.hIcon=LoadIconW(g_instance,MAKEINTRESOURCEW(1));RegisterClassW(&wc);
    POINT origin=PreliminarySettingsOrigin();
    RECT bounds=SettingsOuterRect();
    HWND window=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,g_russian?APP_TITLE L" · Настройки":APP_TITLE L" · Settings",WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,
        origin.x,origin.y,bounds.right-bounds.left,bounds.bottom-bounds.top,g_window,NULL,g_instance,NULL);
    if(!window)return;PositionSettingsWindow(window);ShowWindow(window,SW_SHOW);SetFocus(s_url);
}
