static const wchar_t *WidgetEventTitle(ActivityKind kind)
{
    switch(kind){
    case ACTIVITY_TASK:return g_russian?L"Новая задача":L"New task";
    case ACTIVITY_COMMENT:return g_russian?L"Новый комментарий":L"New comment";
    case ACTIVITY_STATUS:return g_russian?L"Статус изменён":L"Status changed";
    default:return g_russian?L"Доступно обновление Tasklet":L"Tasklet update available";
    }
}

static void WidgetFormatTime(ULONGLONG ticks,wchar_t *text,size_t capacity,BOOL full_date)
{
    ULARGE_INTEGER value={.QuadPart=ticks};
    FILETIME file={value.LowPart,value.HighPart};
    SYSTEMTIME utc,local,now;
    text[0]=0;
    if(!ticks||!FileTimeToSystemTime(&file,&utc)||!SystemTimeToTzSpecificLocalTime(NULL,&utc,&local))return;
    if(full_date){
        swprintf(text,capacity,L"%02u.%02u.%04u %02u:%02u",local.wDay,local.wMonth,local.wYear,local.wHour,local.wMinute);
        return;
    }
    GetLocalTime(&now);
    if(local.wDay==now.wDay&&local.wMonth==now.wMonth&&local.wYear==now.wYear)
        swprintf(text,capacity,L"%02u:%02u",local.wHour,local.wMinute);
    else swprintf(text,capacity,L"%02u.%02u %02u:%02u",local.wDay,local.wMonth,local.wHour,local.wMinute);
}

static BOOL WidgetFolderUnavailable(const TaskItem *task)
{
    return task->folder_unavailable&&task->folder_path&&!IsDoneStatus(task->status);
}

#include "native_widget_history_ui.h"

static void WidgetFill(HDC dc,RECT bounds,COLORREF color)
{
    HBRUSH brush=CreateSolidBrush(color);
    FillRect(dc,&bounds,brush);
    DeleteObject(brush);
}

static void PaintWidgetFeedHeader(HDC dc,RECT client)
{
    if(!g_widget_feed_open)return;
    RECT body=DesktopWidgetFeedBody(client);
    if(IsRectEmpty(&body))return;
    int saved=SaveDC(dc);
    if(!saved)return;
    IntersectClipRect(dc,body.left,body.top,body.right,body.bottom);
    int top=body.top;
    if(DesktopWidgetActiveTask())top+=WidgetScale(WIDGET_TASK_HEIGHT);
    RECT bounds={WidgetScale(10),top,client.right-WidgetScale(10),top+WidgetScale(WIDGET_FEED_HEADER)};
    SetBkMode(dc,TRANSPARENT);
    SelectObject(dc,g_desktop_widget_task_font);
    SetTextColor(dc,TextColor());
    DrawTextW(dc,g_russian?L"Уведомления":L"Notifications",-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
    wchar_t time[32],label[80];
    WidgetFormatTime(g_activity_checked,time,_countof(time),FALSE);
    if(time[0]){
        swprintf(label,_countof(label),g_russian?L"Jira проверена в %ls":L"Jira checked at %ls",time);
        SelectObject(dc,g_desktop_widget_status_font);SetTextColor(dc,MutedColor());
        RECT checked=bounds;
        checked.left+=WidgetScale(98);checked.right-=WidgetScale(WIDGET_HISTORY_WIDTH+4);
        if(checked.left<checked.right)
            DrawTextW(dc,label,-1,&checked,DT_RIGHT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    }
    if(!g_activity_feed.count){
        OffsetRect(&bounds,0,WidgetScale(WIDGET_FEED_HEADER));
        if(g_widget_folder_warning[0])OffsetRect(&bounds,0,
            WidgetScale(WIDGET_FEED_HEADER+WIDGET_FOLDER_WARNING_HEIGHT)-WidgetScale(WIDGET_FEED_HEADER));
        SelectObject(dc,g_desktop_widget_task_font);SetTextColor(dc,MutedColor());
        const wchar_t *empty=g_widget_folder_warning[0]?
            (g_russian?L"Пока нет уведомлений Jira":L"No Jira notifications yet"):
            (g_russian?L"Пока нет уведомлений":L"No notifications yet");
        DrawTextW(dc,empty,-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
    }
    RestoreDC(dc,saved);
}

static void PaintWidgetNotificationRow(HDC dc,RECT row,BOOL highlighted,const wchar_t *title,
    const wchar_t *description,const wchar_t *timestamp,BOOL unread)
{
    WidgetFill(dc,row,highlighted?WidgetHoverColor():PanelColor());
    WidgetFill(dc,(RECT){row.left,row.bottom-1,row.right,row.bottom},WidgetBorder());
    SetBkMode(dc,TRANSPARENT);
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_status_font);
    int right=row.right-WidgetScale(30);
    if(timestamp){
        RECT time={row.right-WidgetScale(89),row.top+WidgetScale(6),row.right-WidgetScale(13),row.bottom};
        SetTextColor(dc,MutedColor());
        DrawTextW(dc,timestamp,-1,&time,DT_TOP|DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
        right=time.left-WidgetScale(3);
    }else{
        int x=row.right-WidgetScale(15),y=(row.top+row.bottom)/2,arm=WidgetScale(4);
        POINT arrow[]={{x-arm,y-arm},{x,y},{x-arm,y+arm}};
        HPEN pen=CreatePen(PS_SOLID,max(1,WidgetScale(1)),MutedColor());
        HGDIOBJ previous=SelectObject(dc,pen);
        Polyline(dc,arrow,_countof(arrow));
        SelectObject(dc,previous);DeleteObject(pen);
    }
    if(unread){
        HBRUSH dot=CreateSolidBrush(AccentColor());
        HGDIOBJ old_brush=SelectObject(dc,dot),old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        int x=row.right-WidgetScale(9),y=row.top+WidgetScale(10),size=WidgetScale(5);
        Ellipse(dc,x,y,x+size,y+size);
        SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(dot);
    }
    RECT text={row.left+WidgetScale(10),row.top+WidgetScale(5),right,row.bottom};
    SelectObject(dc,g_desktop_widget_task_font);SetTextColor(dc,TextColor());
    DrawTextW(dc,title,-1,&text,DT_TOP|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    text.top+=WidgetScale(18);
    SetTextColor(dc,MutedColor());SelectObject(dc,g_desktop_widget_status_font);
    DrawTextW(dc,description,-1,&text,DT_TOP|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,font);
}

static void PaintWidgetFolderWarning(const DRAWITEMSTRUCT *draw)
{
    POINT cursor;
    BOOL hover=GetCursorPos(&cursor)&&ScreenToClient(draw->hwndItem,&cursor)&&PtInRect(&draw->rcItem,cursor);
    PaintWidgetNotificationRow(draw->hDC,draw->rcItem,hover||(draw->itemState&(ODS_SELECTED|ODS_FOCUS)),
        g_widget_folder_warning,g_russian?L"Показать задачи и пути":L"Show issues and paths",NULL,FALSE);
}

static void PaintWidgetFeedRow(const DRAWITEMSTRUCT *draw)
{
    if(draw->itemID>=ActivityRecentCount(&g_activity_feed))return;
    const ActivityEntry *entry=&g_activity_feed.entries[draw->itemID];
    wchar_t timestamp[32];
    WidgetFormatTime(ActivityTime(entry),timestamp,_countof(timestamp),FALSE);
    wchar_t description[290];
    if(entry->kind==ACTIVITY_UPDATE)
        swprintf(description,_countof(description),g_russian?L"Версия %ls":L"Version %ls",entry->reference);
    else swprintf(description,_countof(description),L"%ls · %ls",entry->key,entry->detail);
    PaintWidgetNotificationRow(draw->hDC,draw->rcItem,(draw->itemState&ODS_SELECTED)!=0,
        WidgetEventTitle(entry->kind),description,timestamp,entry->unread);
}

static void RefreshDesktopWidgetActivityCaption(void)
{
    if(g_desktop_widget&&g_widget_feed_open)InvalidateRect(g_desktop_widget,NULL,FALSE);
}

static void RefreshWidgetUnread(void)
{
    HWND bell=GetDlgItem(g_desktop_widget,WIDGET_BELL);
    wchar_t label[200];
    swprintf(label,_countof(label),g_russian?L"Уведомления · %u непрочитанных":L"Notifications · %u unread",
        ActivityUnread(&g_activity_feed));
    if(g_widget_folder_warning[0]){
        wcscat_s(label,_countof(label),L" · ");
        wcscat_s(label,_countof(label),g_widget_folder_warning);
    }
    SetWindowTextW(bell,label);
    InvalidateRect(bell,NULL,FALSE);
}

static void RefreshDesktopWidgetFolderWarning(void)
{
    if(!g_desktop_widget)return;
    const wchar_t *key=NULL;
    int count=0;
    for(int i=0;i<g_task_count;i++){
        const TaskItem *task=&g_tasks[i];
        if(WidgetFolderUnavailable(task)){
            key=task->key;count++;
        }
    }
    g_widget_folder_warning[0]=0;
    if(count==1)swprintf(g_widget_folder_warning,_countof(g_widget_folder_warning),
        g_russian?L"Папка недоступна · %ls":L"Folder unavailable · %ls",key);
    else if(count>1)swprintf(g_widget_folder_warning,_countof(g_widget_folder_warning),
        g_russian?L"Недоступные папки · %d":L"Unavailable folders · %d",count);
    HWND warning=GetDlgItem(g_desktop_widget,WIDGET_FOLDER_WARNING);
    SetWindowTextW(warning,g_widget_folder_warning);
    InvalidateRect(warning,NULL,FALSE);
    RefreshWidgetFolderDetailsRows();
    RefreshWidgetUnread();
    RefreshDesktopWidgetLayout(g_desktop_widget);
    RefreshDesktopWidgetActivityCaption();
}

static void RefreshDesktopWidgetFeed(void)
{
    RefreshWidgetHistoryRows();
    if(!g_desktop_widget)return;
    RefreshWidgetUnread();
    if(!g_widget_feed_open)return;
    HWND list=GetDlgItem(g_desktop_widget,WIDGET_FEED);
    BOOL visible=(GetWindowLongPtrW(list,GWL_STYLE)&WS_VISIBLE)!=0;
    if(visible)SendMessageW(list,WM_SETREDRAW,FALSE,0);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    for(UINT i=0;i<ActivityRecentCount(&g_activity_feed);i++){
        const ActivityEntry *entry=&g_activity_feed.entries[i];
        wchar_t item[360];
        swprintf(item,_countof(item),L"%ls · %ls · %ls",WidgetEventTitle(entry->kind),
            entry->kind==ACTIVITY_UPDATE?entry->reference:entry->key,entry->detail);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)item);
    }
    if(visible)SendMessageW(list,WM_SETREDRAW,TRUE,0);
    RefreshDesktopWidgetLayout(g_desktop_widget);
    InvalidateRect(list,NULL,FALSE);
    RefreshDesktopWidgetActivityCaption();
}

static void OpenWidgetActivity(UINT index)
{
    if(index>=ActivityRecentCount(&g_activity_feed)||g_update_handoff||g_allow_close)return;
    ActivityEntry *entry=&g_activity_feed.entries[index];
    BOOL opened=FALSE;
    if(entry->kind==ACTIVITY_UPDATE){
        OpenMainFromDesktopWidget();OpenWidgetUpdateSettings();opened=TRUE;
    }else if(entry->kind==ACTIVITY_COMMENT&&entry->reference[0]&&
        wcsspn(entry->reference,L"0123456789")==wcslen(entry->reference)){
        wchar_t base[768],url[1024],link[1280];
        if(JiraGetUrl(base,_countof(base))&&BuildTaskUrl(base,entry->key,url,_countof(url))){
            int length=swprintf(link,_countof(link),L"%ls?focusedCommentId=%ls#comment-%ls",url,entry->reference,entry->reference);
            if(length>0&&length<_countof(link))
                opened=(INT_PTR)ShellExecuteW(g_desktop_widget,L"open",link,NULL,NULL,SW_SHOWNORMAL)>32;
        }
    }else opened=OpenTaskInJiraFrom(g_desktop_widget,entry->key);
    if(!opened||!entry->unread)return;
    entry->unread=FALSE;g_activity_dirty=TRUE;SaveActivityHistory();
    InvalidateRect(GetDlgItem(g_desktop_widget,WIDGET_FEED),NULL,FALSE);
    RefreshWidgetUnread();
}

static LRESULT CALLBACK WidgetFeedProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    if(message==WM_LBUTTONUP){
        LRESULT hit=SendMessageW(window,LB_ITEMFROMPOINT,0,lp);
        if(!HIWORD(hit))OpenWidgetActivity(LOWORD(hit));
    }else if(message==WM_KEYDOWN&&wp==VK_RETURN){
        LRESULT selected=SendMessageW(window,LB_GETCURSEL,0,0);
        if(selected!=LB_ERR)OpenWidgetActivity((UINT)selected);
        return 0;
    }
    return DefSubclassProc(window,message,wp,lp);
}

static void PaintWidgetBell(HDC dc,RECT bounds)
{
    UINT unread=ActivityUnread(&g_activity_feed);
    int bell_width=WidgetScale(14),gap=WidgetScale(3),badge_width=WidgetScale(16);
    int content_width=bell_width+(unread?gap+badge_width:0);
    int x=bounds.left+(bounds.right-bounds.left-content_width)/2;
    int y=(bounds.top+bounds.bottom)/2-WidgetScale(8);
    POINT outline[]={{x,y+WidgetScale(11)},{x+WidgetScale(2),y+WidgetScale(8)},
        {x+WidgetScale(2),y+WidgetScale(4)},{x+WidgetScale(5),y+WidgetScale(1)},
        {x+WidgetScale(9),y+WidgetScale(1)},{x+WidgetScale(12),y+WidgetScale(4)},
        {x+WidgetScale(12),y+WidgetScale(8)},{x+WidgetScale(14),y+WidgetScale(11)},
        {x,y+WidgetScale(11)}};
    HPEN pen=CreatePen(PS_SOLID,max(1,WidgetScale(1)),g_widget_feed_open?AccentColor():MutedColor());
    HGDIOBJ old_pen=SelectObject(dc,pen);
    Polyline(dc,outline,_countof(outline));
    MoveToEx(dc,x+WidgetScale(5),y+WidgetScale(14),NULL);
    LineTo(dc,x+WidgetScale(9),y+WidgetScale(14));
    SelectObject(dc,old_pen);DeleteObject(pen);
    if(g_widget_folder_warning[0]){
        COLORREF ink,fill;TaskFolderWarningColors(&ink,&fill);
        int dot=x+WidgetScale(12),size=WidgetScale(4);
        HGDIOBJ brush=SelectObject(dc,GetStockObject(DC_BRUSH));
        old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        SetDCBrushColor(dc,ink);Ellipse(dc,dot,y,dot+size,y+size);
        SelectObject(dc,old_pen);SelectObject(dc,brush);
    }
    if(!unread)return;
    int badge_left=x+bell_width+gap;
    RECT badge={badge_left,y,badge_left+badge_width,y+WidgetScale(16)};
    HBRUSH brush=CreateSolidBrush(g_dark?RGB(139,198,255):RGB(18,102,190));
    HGDIOBJ old_brush=SelectObject(dc,brush);old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
    RoundRect(dc,badge.left,badge.top,badge.right,badge.bottom,WidgetScale(9),WidgetScale(9));
    SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(brush);
    wchar_t label[4];swprintf(label,_countof(label),L"%u",unread);
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_status_font);
    SetTextColor(dc,g_dark?RGB(19,35,54):RGB(255,255,255));SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,label,-1,&badge,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(dc,font);
}
