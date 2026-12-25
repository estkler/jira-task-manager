#include <windows.h>
#include <assert.h>
#include <stddef.h>
#include <shellapi.h>
static NOTIFYICONDATAW general_tray_notice;
static BOOL WINAPI GeneralCaptureTray(DWORD message,PNOTIFYICONDATAW notice){
    if(message==NIM_ADD)general_tray_notice=*notice;return TRUE;
}
static BOOL GeneralNoAccount(void){return FALSE;}
static BOOL GeneralNoUrl(wchar_t *url,size_t count){if(count)url[0]=0;return FALSE;}
static BOOL GeneralHiddenShow(HWND window,int command){
    return (GetWindowLongPtrW(window,GWL_STYLE)&WS_CHILD)?ShowWindow(window,command):FALSE;
}
#define JiraHasAccount GeneralNoAccount
#define JiraGetUrl GeneralNoUrl
#define ShowWindow GeneralHiddenShow
#define Shell_NotifyIconW GeneralCaptureTray
#include "native.c"
static BOOL visible(HWND window){return (GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE)!=0;}
static RECT relative(HWND window,HWND parent){RECT r;assert(GetWindowRect(window,&r));MapWindowPoints(NULL,parent,(POINT*)&r,2);return r;}
static void named(HWND window,const wchar_t *expected){wchar_t caption[256];GetWindowTextW(window,caption,256);assert(!wcscmp(caption,expected)&&"Visible app name must stay Jira Tasklet on every surface and language switch");}
static void select_appearance(int id,int selection){
    HWND combo=SettingsItem(id);
    assert(SendMessageW(combo,CB_SETCURSEL,selection,0)==selection);
    SendMessageW(GetParent(combo),WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),(LPARAM)combo);
}
static void readable(HWND window){
    assert(window);wchar_t text[128];GetWindowTextW(window,text,128);RECT client;GetClientRect(window,&client);
    HDC dc=GetDC(window);HGDIOBJ old=SelectObject(dc,(HFONT)SendMessageW(window,WM_GETFONT,0,0));SIZE size;
    assert(GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size)&&size.cx<=client.right&&size.cy<=client.bottom);
    SelectObject(dc,old);ReleaseDC(window,dc);
}
static void layout_contract(HWND settings){
    SettingsTab(3);
    HWND percent=SettingsItem(IDC_SETTINGS_WORKDAY_PERCENT);
    assert(percent&&visible(percent));
    wchar_t percent_caption[128];
    GetWindowTextW(percent,percent_caption,_countof(percent_caption));
    assert(!wcscmp(percent_caption,g_russian?L"Показывать таймер в процентах":L"Show the timer as a percentage")&&
        "The percentage checkbox needs its caption when settings first open");
    readable(percent);
    /* This hidden fixture creates a blank-caption window directly, bypassing OpenSettingsWindow. */
    UpdateSettingsLanguage();
    named(settings,g_russian?L"Jira Tasklet · Настройки":L"Jira Tasklet · Settings");
    named(SettingsItem(230),L"Jira Tasklet");named(SettingsItem(268),g_russian?L"Версия " APP_VERSION:L"Version " APP_VERSION);assert(!SettingsItem(241));
    g_reported_scope=FALSE;UpdateScopeLabels();named(g_window,g_russian?L"Jira Tasklet — Входящие":L"Jira Tasklet — Incoming");
    g_reported_scope=TRUE;UpdateScopeLabels();named(g_window,g_russian?L"Jira Tasklet — Исходящие":L"Jira Tasklet — Outgoing");g_reported_scope=FALSE;
    const int tabs[]={200,203,202,201};RECT previous={0};
    for(int i=0;i<4;i++){
        HWND tab=GetDlgItem(settings,tabs[i]);assert(tab&&"General needs its own real native tab");readable(tab);
        RECT bounds=relative(tab,settings);
        if(bounds.left<previous.right||bounds.right>S(SETTINGS_WIDTH_DIP)-S(14))fprintf(stderr,"Tab bounds id=%d dpi=%u ru=%d: %ld..%ld previous=%ld limit=%d\n",tabs[i],g_dpi,g_russian,bounds.left,bounds.right,previous.right,S(SETTINGS_WIDTH_DIP)-S(14));
        assert(bounds.left>=previous.right&&bounds.right<=S(SETTINGS_WIDTH_DIP)-S(14));previous=bounds;
    }
    SettingsTab(0);assert(visible(s_interval)&&!visible(s_general)&&!visible(SettingsItem(214))&&!visible(SettingsItem(213)));
    for(int connected=0;connected<2;connected++){
        s_connected=connected;LayoutSettings();
        RECT refresh=relative(s_interval,settings),value=relative(SettingsItem(226),settings),label=relative(SettingsItem(221),settings);
        assert(label.right<=value.left&&value.bottom<=refresh.top&&refresh.left==S(26)&&refresh.right==S(SETTINGS_WIDTH_DIP-26));
    }
    SettingsTab(3);assert(!visible(s_interval)&&visible(s_general)&&visible(SettingsItem(214))&&visible(SettingsItem(213))&&!visible(s_notifications));
    assert(visible(SettingsItem(277))&&"The General page must expose the regular workday length");
    HWND auto_folder=SettingsItem(IDC_SETTINGS_FOLDER_AUTO);
    assert(!FolderAutoChecked()&&!IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_ROOT))&&!IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_BROWSE)));
    assert(GetNextDlgTabItem(settings,auto_folder,FALSE)==SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS));
    SendMessageW(auto_folder,BM_CLICK,0,0);
    assert(FolderAutoChecked()&&UpdateSettingsDirty()&&IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_ROOT)));
    SendMessageW(s_general,WM_VSCROLL,SB_TOP,0); /* Clicking the checkbox scrolls it into view. */
    const int tab_sequence[]={201,IDC_SETTINGS_LANGUAGE,IDC_SETTINGS_FONT_SIZE,277,280,224,225,246,214,275,213,IDC_SETTINGS_FOLDER_AUTO,IDC_SETTINGS_FOLDER_ROOT,IDC_SETTINGS_FOLDER_BROWSE,IDC_SETTINGS_FOLDER_BINDINGS,267,IDCANCEL,IDOK};
    for(int i=1;i<_countof(tab_sequence);i++){
        HWND next=GetNextDlgTabItem(settings,SettingsItem(tab_sequence[i-1]),FALSE);
        if(next!=SettingsItem(tab_sequence[i]))fprintf(stderr,"Keyboard order from %d: got %d, expected %d\n",tab_sequence[i-1],GetDlgCtrlID(next),tab_sequence[i]);
        assert(next==SettingsItem(tab_sequence[i])&&"General keyboard navigation must follow its visible top-to-bottom order");
    }
    int ids[]={IDC_SETTINGS_APPEARANCE,IDC_SETTINGS_LANGUAGE_LABEL,IDC_SETTINGS_LANGUAGE,278,277,279,248,224,225,247,214,275,222,213,264,IDC_SETTINGS_FOLDER_TITLE,IDC_SETTINGS_FOLDER_AUTO,IDC_SETTINGS_FOLDER_ROOT,IDC_SETTINGS_FOLDER_HINT,IDC_SETTINGS_FOLDER_BINDINGS};RECT prior={0};
    for(int i=0;i<_countof(ids);i++){
        HWND item=SettingsItem(ids[i]);assert(item&&visible(item));RECT bounds=relative(item,settings);
        int left_limit=S(ids[i]==264?14:26),right_limit=S(SETTINGS_WIDTH_DIP-26);
        if(bounds.left<left_limit||bounds.right>right_limit||bounds.top<prior.bottom)
            fprintf(stderr,"General control %d, DPI %u: x=%ld..%ld in %d..%d, y=%ld after %ld\n",ids[i],g_dpi,bounds.left,bounds.right,left_limit,right_limit,bounds.top,prior.bottom);
        assert(bounds.left>=left_limit&&bounds.right<=right_limit&&bounds.top>=prior.bottom);prior=bounds;
    }
    RECT save=relative(SettingsItem(IDOK),settings),unobstructed=relative(s_general,settings);
    assert(!visible(s_note)&&save.top-unobstructed.bottom<=S(13));
    RECT workday_label=relative(SettingsItem(276),settings),workday=relative(SettingsItem(277),settings);
    RECT box=WorkdaySettingFrame();MapWindowPoints(s_general,settings,(POINT*)&box,2);
    assert(workday_label.right<=box.left&&workday_label.top==box.top&&workday_label.bottom==box.bottom);
    assert(abs(workday.top+workday.bottom-box.top-box.bottom)<=1&&workday.left+workday.right==box.left+box.right);
    HWND duration=SettingsItem(IDC_SETTINGS_WORKDAY);
    assert((GetWindowLongPtrW(duration,GWL_STYLE)&ES_CENTER)&&SendMessageW(duration,WM_GETFONT,0,0)==(LRESULT)s_font);
    assert(!SendMessageW(duration,EM_GETMARGINS,0,0));
    RECT all=relative(SettingsItem(225),settings),done=relative(SettingsItem(246),settings);
    assert(all.right<=done.left&&all.top==done.top&&all.bottom==done.bottom);
    RECT language=relative(SettingsItem(IDC_SETTINGS_LANGUAGE),settings),font_size=relative(SettingsItem(IDC_SETTINGS_FONT_SIZE),settings);
    assert(language.top==font_size.top&&language.bottom==font_size.bottom&&language.right<font_size.left);
    named(SettingsItem(278),g_russian?L"Рабочий день":L"Workday");
    named(SettingsItem(280),g_russian?L"Показывать таймер в процентах":L"Show the timer as a percentage");
    named(SettingsItem(275),g_russian?L"Показывать виджет с уведомлениями":L"Show desktop notification widget");
    assert(!SettingsItem(257)&&!SettingsItem(259));
    named(SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS),g_russian?L"Управлять привязками…":L"Manage folder links…");
    assert(!(GetWindowLongPtrW(settings,GWL_STYLE)&(WS_VSCROLL|WS_HSCROLL)));
    const wchar_t *error=g_russian?
        L"Не удалось проверить аккаунт Jira. Проверьте подключение к сети и адрес сервера, затем повторите сохранение настроек.":
        L"Could not verify the Jira account. Check your network connection and the server address, then try saving the settings again.";
    SetWindowTextW(s_note,error);
    RECT note=relative(s_note,settings);
    assert(visible(s_note)&&relative(s_general,settings).bottom<=note.top&&note.bottom<save.top);
    HDC dc=GetDC(s_note);HGDIOBJ font=SelectObject(dc,(HFONT)SendMessageW(s_note,WM_GETFONT,0,0));
    RECT message={0,0,note.right-note.left,0};
    DrawTextW(dc,error,-1,&message,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    assert(message.bottom<=note.bottom-note.top&&"Shared validation messages must remain readable on every page");
    SelectObject(dc,font);ReleaseDC(s_note,dc);
    SetWindowTextW(s_note,L"");
    RECT recovered=relative(s_general,settings);
    assert(EqualRect(&recovered,&unobstructed)&&!visible(s_note));
    const int captions[]={247,248,222,263,264,265,266,276,278,279,IDC_SETTINGS_FOLDER_TITLE,IDC_SETTINGS_FOLDER_BINDINGS};
    for(int i=0;i<_countof(captions);i++)readable(SettingsItem(captions[i]));
    RECT viewport;GetClientRect(s_general,&viewport);
    SendMessageW(s_general,WM_VSCROLL,SB_BOTTOM,0);
    RECT bindings=relative(SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS),s_general);
    RECT root=relative(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),s_general);
    RECT browse=relative(SettingsItem(IDC_SETTINGS_FOLDER_BROWSE),s_general);
    RECT hint=relative(SettingsItem(IDC_SETTINGS_FOLDER_HINT),s_general);
    HWND hint_control=SettingsItem(IDC_SETTINGS_FOLDER_HINT);
    HDC hint_dc=GetDC(hint_control);
    HGDIOBJ hint_font=SelectObject(hint_dc,(HFONT)SendMessageW(hint_control,WM_GETFONT,0,0));
    RECT measured={0,0,hint.right-hint.left,0};
    DrawTextW(hint_dc,FolderDiscoveryHint(),-1,&measured,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    assert(measured.bottom<=hint.bottom-hint.top);
    SendMessageW(auto_folder,BM_CLICK,0,0);
    assert(!FolderAutoChecked()&&!IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_ROOT)));
    measured=(RECT){0,0,hint.right-hint.left,0};
    DrawTextW(hint_dc,FolderDiscoveryHint(),-1,&measured,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    assert(measured.bottom<=hint.bottom-hint.top);
    SelectObject(hint_dc,hint_font);ReleaseDC(hint_control,hint_dc);
    assert(s_general_scroll>0&&bindings.top>=0&&bindings.bottom<=viewport.bottom);
    assert(root.right<browse.left&&root.top==browse.top&&root.bottom==browse.bottom);
    assert(bindings.left==root.left&&bindings.left==hint.left&&bindings.top>=hint.bottom);
    assert(viewport.bottom-bindings.bottom>=S(8)&&viewport.bottom-bindings.bottom<=S(12));
    SendMessageW(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),0);
    assert(s_general_scroll>0);
    SendMessageW(s_general,WM_VSCROLL,SB_TOP,0);assert(!s_general_scroll);
    SettingsTab(2);assert(visible(s_notifications)&&visible(SettingsItem(250))&&!visible(s_general)&&!visible(SettingsItem(214)));
    assert(GetWindowLongPtrW(s_notifications,GWL_STYLE)&WS_VSCROLL);
    assert(!visible(s_note));
    RECT full_page=relative(s_notifications,settings);
    SetWindowTextW(s_note,L"Check your settings");
    RECT notification_bounds=relative(s_notifications,settings);
    note=relative(s_note,settings);
    assert(visible(s_note)&&notification_bounds.bottom<full_page.bottom);
    assert(notification_bounds.bottom<=note.top&&"Notification page must not cover the shared validation message");
    SetWindowTextW(s_note,L"");
    assert(!visible(s_note)&&relative(s_notifications,settings).bottom==full_page.bottom);
    SettingsTab(1);assert(visible(SettingsItem(230))&&visible(SettingsItem(242))&&!visible(s_general));
    /* Existing updater navigation depends on About retaining internal index 1. */
    SettingsTab(3);RECT before,after;GetWindowRect(settings,&before);
    assert(GetAncestor(SettingsItem(IDC_SETTINGS_FOLDER_ROOT),GA_ROOT)==settings);
    g_russian=!g_russian;UpdateSettingsLanguage();
    named(settings,g_russian?L"Jira Tasklet · Настройки":L"Jira Tasklet · Settings");
    g_russian=!g_russian;UpdateSettingsLanguage();
    GetWindowRect(settings,&after);assert(EqualRect(&before,&after));
}
static void check_timer_format(BOOL percent){
    wchar_t footer[96],widget[32];
    GetWindowTextW(g_timer,footer,_countof(footer));
    DesktopWidgetClockText(widget,_countof(widget));
    assert(g_bar_time==percent&&wcschr(footer,percent?L'%':L':')&&!wcscmp(footer,widget));
}
static void check_preview_toggle(int id,const BOOL *value){
    BOOL before=*value;
    SendMessageW(SettingsItem(id),BM_CLICK,0,0);
    assert(*value==!before&&UpdateSettingsDirty());
    SendMessageW(SettingsItem(id),BM_CLICK,0,0);
    assert(*value==before);
}
static void tray_contract(HWND settings){
    SettingsTab(3);
    HWND widget=SettingsItem(275);
    HWND percent=SettingsItem(280);
    assert(percent&&SendMessageW(percent,BM_GETCHECK,0,0)==BST_UNCHECKED&&!g_bar_time);
    SendMessageW(percent,BM_CLICK,0,0);
    check_timer_format(TRUE);
    assert(UpdateSettingsDirty()&&SaveSettings()&&GetPrivateProfileIntW(L"Timer",L"Format",9,g_settings_path)==0);
    SendMessageW(percent,BM_CLICK,0,0);check_timer_format(FALSE);
    check_preview_toggle(224,&g_show_tab_task_counts);
    check_preview_toggle(225,&g_show_all_tab);
    check_preview_toggle(246,&g_show_done_tab);
    SettingsTab(2);
    check_preview_toggle(250,&g_notifications.tasks);
    check_preview_toggle(251,&g_notifications.comments);
    check_preview_toggle(261,&g_notifications.statuses);
    SettingsTab(3);
    assert(widget&&SendMessageW(widget,BM_GETCHECK,0,0)==BST_UNCHECKED);
    SendMessageW(widget,BM_CLICK,0,0);
    assert(g_desktop_widget_enabled&&DesktopWidgetShouldShow()&&UpdateSettingsDirty()&&GetPrivateProfileIntW(L"Interface",L"DesktopWidget",0,g_settings_path)==0);
    SendMessageW(percent,BM_CLICK,0,0);
    ResetSettingsDraft();
    assert(!g_desktop_widget_enabled);check_timer_format(FALSE);
    assert(SendMessageW(percent,BM_GETCHECK,0,0)==BST_UNCHECKED);
    assert(SendMessageW(widget,BM_GETCHECK,0,0)==BST_UNCHECKED);
    HWND slider=SettingsItem(213);wchar_t class_name[80];GetClassNameW(slider,class_name,80);
    assert(!wcscmp(class_name,TRACKBAR_CLASSW)&&"Tray count must be bounded by a native slider, not free text");
    assert(SendMessageW(slider,TBM_GETRANGEMIN,0,0)==1&&SendMessageW(slider,TBM_GETRANGEMAX,0,0)==30&&SendMessageW(slider,TBM_GETPOS,0,0)==20);
    SendMessageW(slider,WM_KEYDOWN,VK_HOME,0);
    for(int value=1;value<=30;value++){
        if(value>1)SendMessageW(slider,WM_KEYDOWN,VK_RIGHT,0);
        wchar_t text[32],expected[32];swprintf(expected,32,L"%d",value);GetWindowTextW(SettingsItem(263),text,32);
        assert(SendMessageW(slider,TBM_GETPOS,0,0)==value&&!wcscmp(text,expected));
        assert(g_tray_task_count==20&&GetPrivateProfileIntW(L"Jira",L"TrayTaskCount",0,g_settings_path)==20);
        assert(UpdateSettingsDirty()==(value!=20));
    }
    SendMessageW(slider,WM_KEYDOWN,VK_RIGHT,0);assert(SendMessageW(slider,TBM_GETPOS,0,0)==30);
    SendMessageW(slider,WM_KEYDOWN,VK_HOME,0);SendMessageW(slider,WM_KEYDOWN,VK_LEFT,0);assert(SendMessageW(slider,TBM_GETPOS,0,0)==1);
    SendMessageW(slider,TBM_SETPOS,TRUE,99);assert(SendMessageW(slider,TBM_GETPOS,0,0)==30);
    SendMessageW(slider,TBM_SETPOS,TRUE,-5);assert(SendMessageW(slider,TBM_GETPOS,0,0)==1);
    FreezeSettings(TRUE);assert(!IsWindowEnabled(slider)&&!IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS))&&!IsWindowEnabled(SettingsItem(224))&&!IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_ROOT)));
    FreezeSettings(FALSE);assert(IsWindowEnabled(slider)&&IsWindowEnabled(SettingsItem(IDC_SETTINGS_FOLDER_BINDINGS))&&IsWindowEnabled(SettingsItem(224)));
    SendMessageW(slider,TBM_SETPOS,TRUE,17);SendMessageW(settings,WM_HSCROLL,TB_THUMBTRACK,(LPARAM)slider);
    SettingsTab(2);SettingsTab(0);SettingsTab(3);assert(SendMessageW(slider,TBM_GETPOS,0,0)==17&&UpdateSettingsDirty());
    SendMessageW(widget,BM_CLICK,0,0);
    SendMessageW(percent,BM_CLICK,0,0);
    check_timer_format(TRUE);
    SetWindowTextW(SettingsItem(277),L"6:30");assert(ReadWorkdayDuration(SettingsItem(277))==390&&UpdateSettingsDirty());
    assert(SaveNativePreferences()&&g_tray_task_count==17&&GetPrivateProfileIntW(L"Jira",L"TrayTaskCount",0,g_settings_path)==17);
    assert(GetPrivateProfileIntW(L"Interface",L"DesktopWidget",0,g_settings_path)==1);
    assert(GetPrivateProfileIntW(L"Timer",L"WorkdayMinutes",0,g_settings_path)==390);
    SendMessageW(percent,BM_CLICK,0,0);check_timer_format(FALSE);
    SendMessageW(widget,BM_CLICK,0,0);assert(!g_desktop_widget_enabled&&UpdateSettingsDirty());
    assert(SaveSettings()&&GetPrivateProfileIntW(L"Timer",L"Format",9,g_settings_path)==2);
    SendMessageW(slider,TBM_SETPOS,TRUE,23);HWND general=s_general;DestroyWindow(settings);assert(!IsWindow(general));
    check_timer_format(TRUE);assert(g_desktop_widget_enabled);
    LoadSettings();assert(g_tray_task_count==17&&WorkdayDurationMinutes()==390&&g_bar_time);
}
int main(int argc,char **argv){
    g_instance=GetModuleHandleW(NULL);g_jira_busy=TRUE;g_dpi=96;g_russian=TRUE;
    INITCOMMONCONTROLSEX controls={sizeof(controls),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};assert(InitCommonControlsEx(&controls));
    wchar_t temp[MAX_PATH];assert(GetTempPathW(MAX_PATH,temp));assert(GetTempFileNameW(temp,L"gsp",0,g_settings_path));
    g_window=CreateWindowW(L"STATIC",L"",WS_POPUP,30000,30000,740,550,NULL,NULL,g_instance,NULL);assert(g_window);CreateControls();
    AddTrayIcon();assert(!wcscmp(general_tray_notice.szTip,L"Jira Tasklet")&&general_tray_notice.hWnd==g_window);
    WNDCLASSW cls={.lpfnWndProc=SettingsProcedure,.hInstance=g_instance,.lpszClassName=L"GeneralSettingsFixture"};assert(RegisterClassW(&cls));
    for(int dpi=96;dpi<=192;dpi+=48)for(int language=0;language<2;language++)for(int dark=0;dark<2;dark++)for(int density=0;density<2;density++){
        g_dpi=dpi;g_russian=language;g_dark=dark;g_density=density;RecreateBrushes();
        assert(WritePrivateProfileStringW(L"Jira",L"TrayTaskCount",L"20",g_settings_path));
        assert(WritePrivateProfileStringW(L"Timer",L"WorkdayMinutes",NULL,g_settings_path));
        assert(WritePrivateProfileStringW(L"Timer",L"Format",NULL,g_settings_path));
        assert(WritePrivateProfileStringW(L"Interface",L"Russian",language?L"1":L"0",g_settings_path));
        assert(WritePrivateProfileStringW(L"Interface",L"InterfaceSize",density?L"1":L"0",g_settings_path));
        assert(WritePrivateProfileStringW(L"Interface",L"Dark",dark?L"1":L"0",g_settings_path));
        assert(WritePrivateProfileStringW(L"Interface",L"DesktopWidget",NULL,g_settings_path));LoadSettings();
        HWND settings=CreateWindowW(cls.lpszClassName,L"",WS_POPUP,30000,30000,S(SETTINGS_WIDTH_DIP),S(SETTINGS_HEIGHT_DIP),g_window,NULL,g_instance,NULL);assert(settings);
        if(argc>1&&!strcmp(argv[1],"slider"))tray_contract(settings);
        else {layout_contract(settings);tray_contract(settings);}
        settings=CreateWindowW(cls.lpszClassName,L"",WS_POPUP,30000,30000,S(SETTINGS_WIDTH_DIP),S(SETTINGS_HEIGHT_DIP),g_window,NULL,g_instance,NULL);assert(settings);
        assert(SendMessageW(SettingsItem(213),TBM_GETPOS,0,0)==17);
        assert(SendMessageW(SettingsItem(275),BM_GETCHECK,0,0)==BST_CHECKED);
        assert(SendMessageW(SettingsItem(280),BM_GETCHECK,0,0)==BST_CHECKED);
        SendMessageW(SettingsItem(275),BM_CLICK,0,0);
        assert(!g_desktop_widget_enabled);
        assert(SettingsComboSelection(IDC_SETTINGS_LANGUAGE,-1)==language&&SettingsComboSelection(IDC_SETTINGS_FONT_SIZE,-1)==density);
        SettingsTab(3);UpdateFonts();
        LOGFONTW before,after;
        assert(GetObjectW(g_font,sizeof(before),&before));
        select_appearance(IDC_SETTINGS_LANGUAGE,!language);
        assert(UpdateSettingsDirty()&&g_russian==!language&&g_density==density);
        named(settings,g_russian?L"Jira Tasklet · Настройки":L"Jira Tasklet · Settings");
        named(g_window,g_russian?L"Jira Tasklet — Входящие":L"Jira Tasklet — Incoming");
        SendMessageW(SettingsItem(IDC_SETTINGS_FONT_SIZE),WM_KEYDOWN,density?VK_UP:VK_DOWN,0);
        assert(UpdateSettingsDirty()&&g_density==!density);
        assert(GetObjectW(g_font,sizeof(after),&after)&&before.lfHeight!=after.lfHeight);
        assert(SaveSettings()&&"An unrelated timer or theme save must leave appearance as a preview");
        assert(GetPrivateProfileIntW(L"Interface",L"Russian",2,g_settings_path)==(UINT)language);
        assert(GetPrivateProfileIntW(L"Interface",L"InterfaceSize",2,g_settings_path)==(UINT)density);
        assert(SaveNativePreferences()&&GetPrivateProfileIntW(L"Interface",L"DesktopWidget",1,g_settings_path)==0);
        assert(g_russian==!language&&g_density==!density&&!UpdateSettingsDirty());
        named(settings,g_russian?L"Jira Tasklet · Настройки":L"Jira Tasklet · Settings");
        assert(GetPrivateProfileIntW(L"Interface",L"Russian",2,g_settings_path)==(UINT)!language);
        assert(GetPrivateProfileIntW(L"Interface",L"InterfaceSize",2,g_settings_path)==(UINT)!density);
        select_appearance(IDC_SETTINGS_LANGUAGE,language);
        select_appearance(IDC_SETTINGS_FONT_SIZE,density);
        assert(g_russian==language&&g_density==density&&UpdateSettingsDirty());
        SendMessageW(SettingsItem(280),BM_CLICK,0,0);check_timer_format(FALSE);
        SendMessageW(SettingsItem(275),BM_CLICK,0,0);assert(g_desktop_widget_enabled);
        SendMessageW(settings,WM_COMMAND,IDCANCEL,0);
        assert(!IsWindow(settings));
        check_timer_format(TRUE);assert(!g_desktop_widget_enabled);
        assert(g_russian==!language&&g_density==!density);
        named(g_window,g_russian?L"Jira Tasklet — Входящие":L"Jira Tasklet — Incoming");
        assert(GetObjectW(g_font,sizeof(before),&before)&&before.lfHeight==after.lfHeight);
    }
    DestroyWindow(g_window);assert(DeleteFileW(g_settings_path));
    puts("General settings: scrolling, aligned fields, tray slider, drafts, persistence, busy guards and RU/EN/DPI/themes passed");return 0;
}
