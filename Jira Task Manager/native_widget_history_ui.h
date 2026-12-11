static HWND g_widget_history,g_widget_folder_details;
static HFONT g_widget_history_font,g_widget_folder_details_font;
static BOOL g_refreshing_widget_folder_details;
static const wchar_t widget_history_class[]=L"Tasklet.NotificationHistory";
enum { WIDGET_DETAILS_LIST=1,WIDGET_DETAILS_PATH_LABEL=10,WIDGET_DETAILS_PATH };

static BOOL WidgetShowsFolderDetails(HWND window)
{
    return GetWindowLongPtrW(window,GWLP_USERDATA)!=0;
}

static void RefreshWidgetHistoryRows(void)
{
    if(!g_widget_history)return;
    HWND list=GetDlgItem(g_widget_history,WIDGET_DETAILS_LIST);
    ListView_SetItemCountEx(list,g_activity_feed.count,LVSICF_NOSCROLL);
    InvalidateRect(list,NULL,FALSE);
}

static void ShowSelectedWidgetFolderPath(HWND window)
{
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    HWND path=GetDlgItem(window,WIDGET_DETAILS_PATH);
    int row=ListView_GetNextItem(list,-1,LVNI_SELECTED);
    wchar_t key[80]=L"";
    if(row>=0)ListView_GetItemText(list,row,0,key,_countof(key));
    int index=key[0]?TaskByKey(key):-1;
    const wchar_t *current=index>=0&&WidgetFolderUnavailable(&g_tasks[index])?g_tasks[index].folder_path:L"";
    wchar_t previous[TASK_FOLDER_PATH_CAP]=L"";
    GetWindowTextW(path,previous,_countof(previous));
    if(wcscmp(previous,current))SetWindowTextW(path,current);
}

static void RefreshWidgetFolderDetailsRows(void)
{
    if(!g_widget_folder_details)return;
    HWND list=GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_LIST);
    wchar_t selected_key[80]=L"";
    int selected=ListView_GetNextItem(list,-1,LVNI_SELECTED);
    if(selected>=0)ListView_GetItemText(list,selected,0,selected_key,_countof(selected_key));

    g_refreshing_widget_folder_details=TRUE;
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    ListView_DeleteAllItems(list);
    int row=0,restore=-1;
    for(int i=0;i<g_task_count;i++){
        const TaskItem *task=&g_tasks[i];
        if(!WidgetFolderUnavailable(task))continue;
        LVITEMW item={.mask=LVIF_TEXT,.iItem=row,.pszText=(wchar_t*)task->key};
        int added=ListView_InsertItem(list,&item);
        if(added<0)break;
        ListView_SetItemText(list,added,1,(wchar_t*)task->summary);
        ListView_SetItemText(list,added,2,task->folder_path);
        if(!wcscmp(task->key,selected_key))restore=added;
        row++;
    }
    if(row){
        restore=max(0,restore);
        ListView_SetItemState(list,restore,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        ListView_EnsureVisible(list,restore,FALSE);
    }
    g_refreshing_widget_folder_details=FALSE;
    ShowSelectedWidgetFolderPath(g_widget_folder_details);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(list,NULL,TRUE);
}

static void ApplyWidgetDetailsAppearance(HWND window)
{
    if(!window)return;
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    BOOL folders=WidgetShowsFolderDetails(window);
    SetWindowTextW(window,folders?(g_russian?APP_TITLE L" · Недоступные папки":APP_TITLE L" · Unavailable Folders"):
        (g_russian?APP_TITLE L" · История уведомлений":APP_TITLE L" · Notification History"));
    const wchar_t *names[]={
        folders?(g_russian?L"Задача":L"Issue"):(g_russian?L"Время":L"Time"),
        folders?(g_russian?L"Название":L"Summary"):(g_russian?L"Событие":L"Event"),
        folders?(g_russian?L"Путь":L"Path"):(g_russian?L"Подробности":L"Details")};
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
    if(folders){
        SetWindowTextW(GetDlgItem(window,WIDGET_DETAILS_PATH_LABEL),g_russian?L"Полный путь":L"Full path");
        SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_PATH),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    }
    InvalidateRect(list,NULL,TRUE);
    InvalidateRect(window,NULL,TRUE);
}

static void ApplyWidgetHistoryAppearance(void)
{
    if(g_desktop_widget){
        HWND button=GetDlgItem(g_desktop_widget,WIDGET_HISTORY);
        SetWindowTextW(button,g_russian?L"История":L"History");
        InvalidateRect(button,NULL,FALSE);
    }
    ApplyWidgetDetailsAppearance(g_widget_history);
    ApplyWidgetDetailsAppearance(g_widget_folder_details);
}

static void LayoutWidgetHistory(HWND window)
{
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    RECT bounds;
    GetClientRect(window,&bounds);
    UINT dpi=GetDpiForWindow(window);
    BOOL folders=WidgetShowsFolderDetails(window);
    int bottom=folders?max(0,bounds.bottom-MulDiv(90,dpi,96)):bounds.bottom;
    MoveWindow(list,0,0,bounds.right,bottom,TRUE);
    if(folders){
        int inset=MulDiv(10,dpi,96),width=max(0,bounds.right-2*inset);
        MoveWindow(GetDlgItem(window,WIDGET_DETAILS_PATH_LABEL),inset,bottom+MulDiv(6,dpi,96),width,MulDiv(18,dpi,96),TRUE);
        MoveWindow(GetDlgItem(window,WIDGET_DETAILS_PATH),inset,bottom+MulDiv(26,dpi,96),width,MulDiv(54,dpi,96),TRUE);
    }
    int first=MulDiv(folders?95:126,dpi,96),second=MulDiv(folders?185:181,dpi,96);
    ListView_SetColumnWidth(list,0,first);
    ListView_SetColumnWidth(list,1,second);
    ListView_SetColumnWidth(list,2,max(MulDiv(160,dpi,96),bounds.right-first-second-GetSystemMetricsForDpi(SM_CXVSCROLL,dpi)));
}

static void SetWidgetHistoryFont(HWND window,UINT dpi)
{
    HFONT font=CreateFontW(-MulDiv(13,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    if(!font)return;
    HFONT *owned=WidgetShowsFolderDetails(window)?&g_widget_folder_details_font:&g_widget_history_font;
    SendMessageW(GetDlgItem(window,WIDGET_DETAILS_LIST),WM_SETFONT,(WPARAM)font,TRUE);
    if(WidgetShowsFolderDetails(window)){
        SendMessageW(GetDlgItem(window,WIDGET_DETAILS_PATH_LABEL),WM_SETFONT,(WPARAM)font,TRUE);
        SendMessageW(GetDlgItem(window,WIDGET_DETAILS_PATH),WM_SETFONT,(WPARAM)font,TRUE);
    }
    if(*owned)DeleteObject(*owned);
    *owned=font;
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
        BOOL folders=((CREATESTRUCTW*)lp)->lpCreateParams!=NULL;
        SetWindowLongPtrW(window,GWLP_USERDATA,folders);
        DWORD style=WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_NOSORTHEADER;
        style|=folders?LVS_SHOWSELALWAYS:LVS_OWNERDATA;
        HWND list=CreateWindowW(WC_LISTVIEWW,L"",style,0,0,0,0,window,(HMENU)WIDGET_DETAILS_LIST,g_instance,NULL);
        if(!list)return -1;
        if(folders){
            HWND label=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,0,0,window,(HMENU)WIDGET_DETAILS_PATH_LABEL,g_instance,NULL);
            HWND path=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_READONLY|WS_VSCROLL,
                0,0,0,0,window,(HMENU)WIDGET_DETAILS_PATH,g_instance,NULL);
            if(!label||!path)return -1;
        }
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
    case WM_ERASEBKGND:{
        if(WidgetShowsFolderDetails(window)){
            RECT bounds;GetClientRect(window,&bounds);FillRect((HDC)wp,&bounds,g_panel_brush);
        }
        return 1;
    }
    case WM_CTLCOLORSTATIC:
        if(WidgetShowsFolderDetails(window)){
            SetTextColor((HDC)wp,TextColor());SetBkColor((HDC)wp,PanelColor());
            return (LRESULT)g_panel_brush;
        }
        break;
    case WM_COMMAND:
        if(LOWORD(wp)==IDCANCEL){DestroyWindow(window);return 0;}
        break;
    case WM_NOTIFY:{
        const NMHDR *header=(const NMHDR*)lp;
        if(header->idFrom!=WIDGET_DETAILS_LIST)break;
        BOOL folders=WidgetShowsFolderDetails(window);
        if(folders&&header->code==LVN_ITEMCHANGED){
            const NMLISTVIEW *change=(const NMLISTVIEW*)lp;
            if(!g_refreshing_widget_folder_details&&(change->uChanged&LVIF_STATE)&&
                ((change->uNewState^change->uOldState)&LVIS_SELECTED))ShowSelectedWidgetFolderPath(window);
            return 0;
        }
        if(header->code==LVN_GETDISPINFOW){WidgetHistoryRow(&((NMLVDISPINFOW*)lp)->item);return 0;}
        if(header->code==LVN_GETEMPTYMARKUP){
            NMLVEMPTYMARKUP *empty=(NMLVEMPTYMARKUP*)lp;
            empty->dwFlags=EMF_CENTERED;
            wcscpy_s(empty->szMarkup,_countof(empty->szMarkup),folders?(g_russian?L"Недоступных папок нет":L"No unavailable folders"):
                g_activity_load_failed?
                (g_russian?L"Не удалось загрузить историю":L"Could not load notification history"):
                (g_russian?L"Пока нет уведомлений":L"No notifications yet"));
            return TRUE;
        }
        if(header->code==LVN_KEYDOWN&&((const NMLVKEYDOWN*)lp)->wVKey==VK_ESCAPE){DestroyWindow(window);return 0;}
        break;
    }
    case WM_DESTROY:{
        BOOL folders=WidgetShowsFolderDetails(window);
        HFONT *font=folders?&g_widget_folder_details_font:&g_widget_history_font;
        if(*font)DeleteObject(*font);
        *font=NULL;
        if(folders)g_widget_folder_details=NULL;else g_widget_history=NULL;
        return 0;
    }
    }
    return DefWindowProcW(window,message,wp,lp);
}

static void OpenWidgetDetails(HWND widget,BOOL folders)
{
    if(g_update_handoff||g_allow_close)return;
    HWND *details=folders?&g_widget_folder_details:&g_widget_history;
    if(!*details){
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
        *details=CreateWindowExW(0,cls.lpszClassName,APP_TITLE,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
            x,y,width,height,widget,NULL,g_instance,folders?(void*)1:NULL);
        if(!*details)return;
        ApplyWidgetDetailsAppearance(*details);
        if(folders)RefreshWidgetFolderDetailsRows();else RefreshWidgetHistoryRows();
    }
    ShowWindow(*details,IsIconic(*details)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(*details);
    SetFocus(GetDlgItem(*details,WIDGET_DETAILS_LIST));
}
