static HWND g_widget_history;
static HFONT g_widget_history_font;
static const wchar_t widget_history_class[]=L"Tasklet.NotificationHistory";

static void RefreshWidgetHistoryRows(void)
{
    if(!g_widget_history)return;
    HWND list=GetDlgItem(g_widget_history,1);
    ListView_SetItemCountEx(list,g_activity_feed.count,LVSICF_NOSCROLL);
    InvalidateRect(list,NULL,FALSE);
}

static void ApplyWidgetHistoryAppearance(void)
{
    if(g_desktop_widget){
        HWND button=GetDlgItem(g_desktop_widget,WIDGET_HISTORY);
        SetWindowTextW(button,g_russian?L"История":L"History");
        InvalidateRect(button,NULL,FALSE);
    }
    if(!g_widget_history)return;
    HWND window=g_widget_history,list=GetDlgItem(window,1);
    SetWindowTextW(window,g_russian?APP_TITLE L" · История уведомлений":APP_TITLE L" · Notification History");
    const wchar_t *names[]={g_russian?L"Время":L"Time",g_russian?L"Событие":L"Event",g_russian?L"Подробности":L"Details"};
    for(int i=0;i<_countof(names);i++){
        LVCOLUMNW column={.mask=LVCF_TEXT,.pszText=(wchar_t*)names[i]};
        ListView_SetColumn(list,i,&column);
    }
    ApplyWindowCaptionTheme(window);
    SetWindowTheme(list,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(ListView_GetHeader(list),g_dark?L"DarkMode_ItemsView":L"Explorer",NULL);
    ListView_SetBkColor(list,PanelColor());
    ListView_SetTextBkColor(list,PanelColor());
    ListView_SetTextColor(list,TextColor());
    InvalidateRect(list,NULL,TRUE);
}

static void LayoutWidgetHistory(HWND window)
{
    HWND list=GetDlgItem(window,1);
    RECT bounds;
    GetClientRect(window,&bounds);
    MoveWindow(list,0,0,bounds.right,bounds.bottom,TRUE);
    UINT dpi=GetDpiForWindow(window);
    int time=MulDiv(126,dpi,96),event=MulDiv(181,dpi,96);
    ListView_SetColumnWidth(list,0,time);
    ListView_SetColumnWidth(list,1,event);
    ListView_SetColumnWidth(list,2,max(MulDiv(160,dpi,96),bounds.right-time-event-GetSystemMetricsForDpi(SM_CXVSCROLL,dpi)));
}

static void SetWidgetHistoryFont(HWND window,UINT dpi)
{
    HFONT font=CreateFontW(-MulDiv(13,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    if(!font)return;
    SendMessageW(GetDlgItem(window,1),WM_SETFONT,(WPARAM)font,TRUE);
    if(g_widget_history_font)DeleteObject(g_widget_history_font);
    g_widget_history_font=font;
}

static void WidgetHistoryRow(LVITEMW *item)
{
    if(!(item->mask&LVIF_TEXT)||!item->pszText||item->cchTextMax<1||item->iItem<0||
        (UINT)item->iItem>=g_activity_feed.count)return;
    const ActivityEntry *entry=&g_activity_feed.entries[item->iItem];
    wchar_t text[292]=L"";
    if(item->iSubItem==0)WidgetFormatTime(ActivityTime(entry),text,_countof(text),TRUE);
    else if(item->iSubItem==1)wcscpy_s(text,_countof(text),WidgetEventTitle(entry->kind));
    else if(entry->kind==ACTIVITY_UPDATE)
        swprintf(text,_countof(text),g_russian?L"Версия %ls":L"Version %ls",entry->reference);
    else swprintf(text,_countof(text),L"%ls%ls%ls",entry->key,entry->detail[0]?L" · ":L"",entry->detail);
    wcsncpy_s(item->pszText,item->cchTextMax,text,_TRUNCATE);
}

static LRESULT CALLBACK WidgetHistoryProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_CREATE:{
        HWND list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_NOSORTHEADER,
            0,0,0,0,window,(HMENU)1,g_instance,NULL);
        if(!list)return -1;
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        for(int i=0;i<3;i++){
            LVCOLUMNW column={.mask=LVCF_WIDTH,.cx=0};
            if(ListView_InsertColumn(list,i,&column)<0)return -1;
        }
        SetWidgetHistoryFont(window,GetDpiForWindow(window));
        return 0;
    }
    case WM_SIZE:LayoutWidgetHistory(window);return 0;
    case WM_GETMINMAXINFO:{
        MINMAXINFO *info=(MINMAXINFO*)lp;
        UINT dpi=GetDpiForWindow(window);
        if(!dpi)dpi=96;
        info->ptMinTrackSize=(POINT){MulDiv(490,dpi,96),MulDiv(220,dpi,96)};
        return 0;
    }
    case WM_DPICHANGED:{
        const RECT *rect=(const RECT*)lp;
        SetWidgetHistoryFont(window,HIWORD(wp));
        SetWindowPos(window,NULL,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOZORDER|SWP_NOACTIVATE);
        LayoutWidgetHistory(window);
        return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_NOTIFY:{
        const NMHDR *header=(const NMHDR*)lp;
        if(header->idFrom!=1)break;
        if(header->code==LVN_GETDISPINFOW){WidgetHistoryRow(&((NMLVDISPINFOW*)lp)->item);return 0;}
        if(header->code==LVN_GETEMPTYMARKUP){
            NMLVEMPTYMARKUP *empty=(NMLVEMPTYMARKUP*)lp;
            empty->dwFlags=EMF_CENTERED;
            wcscpy_s(empty->szMarkup,_countof(empty->szMarkup),g_activity_load_failed?
                (g_russian?L"Не удалось загрузить историю":L"Could not load notification history"):
                (g_russian?L"Пока нет уведомлений":L"No notifications yet"));
            return TRUE;
        }
        if(header->code==LVN_KEYDOWN&&((const NMLVKEYDOWN*)lp)->wVKey==VK_ESCAPE){DestroyWindow(window);return 0;}
        break;
    }
    case WM_DESTROY:
        if(g_widget_history_font)DeleteObject(g_widget_history_font);
        g_widget_history_font=NULL;
        g_widget_history=NULL;
        return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static void OpenWidgetHistory(HWND widget)
{
    if(g_update_handoff||g_allow_close)return;
    if(!g_widget_history){
        WNDCLASSW cls={.lpfnWndProc=WidgetHistoryProcedure,.hInstance=g_instance,.hCursor=LoadCursorW(NULL,IDC_ARROW),
            .hIcon=LoadAppIcon(FALSE),.lpszClassName=widget_history_class};
        RegisterClassW(&cls);
        RECT parent;
        MONITORINFO monitor={.cbSize=sizeof(monitor)};
        GetWindowRect(widget,&parent);
        if(!GetMonitorInfoW(MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST),&monitor))return;
        RECT work=monitor.rcWork;
        int width=min(WidgetScale(645),work.right-work.left),height=min(WidgetScale(420),work.bottom-work.top);
        int x=max(work.left,min((parent.left+parent.right-width)/2,work.right-width));
        int y=max(work.top,min(parent.bottom+WidgetScale(8),work.bottom-height));
        g_widget_history=CreateWindowExW(0,cls.lpszClassName,APP_TITLE,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
            x,y,width,height,widget,NULL,g_instance,NULL);
        if(!g_widget_history)return;
        ApplyWidgetHistoryAppearance();
        RefreshWidgetHistoryRows();
    }
    ShowWindow(g_widget_history,IsIconic(g_widget_history)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(g_widget_history);
    SetFocus(GetDlgItem(g_widget_history,1));
}
