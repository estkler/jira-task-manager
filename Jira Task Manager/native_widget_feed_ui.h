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
        SelectObject(dc,g_desktop_widget_task_font);SetTextColor(dc,MutedColor());
        DrawTextW(dc,g_russian?L"Пока нет уведомлений":L"No notifications yet",-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
    }
    RestoreDC(dc,saved);
}

static void PaintWidgetFeedRow(const DRAWITEMSTRUCT *draw)
{
    if(draw->itemID>=ActivityRecentCount(&g_activity_feed))return;
    const ActivityEntry *entry=&g_activity_feed.entries[draw->itemID];
    HDC dc=draw->hDC;
    RECT row=draw->rcItem;
    COLORREF background=draw->itemState&ODS_SELECTED?WidgetHoverColor():PanelColor();
    WidgetFill(dc,row,background);
    WidgetFill(dc,(RECT){row.left,row.bottom-1,row.right,row.bottom},WidgetBorder());
    SetBkMode(dc,TRANSPARENT);
    HGDIOBJ font=SelectObject(dc,g_desktop_widget_status_font);
    RECT time={row.right-WidgetScale(89),row.top+WidgetScale(6),row.right-WidgetScale(13),row.bottom};
    wchar_t timestamp[32];
    WidgetFormatTime(ActivityTime(entry),timestamp,_countof(timestamp),FALSE);
    SetTextColor(dc,MutedColor());
    DrawTextW(dc,timestamp,-1,&time,DT_TOP|DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
    if(!entry->occurred){
        time.top+=WidgetScale(15);
        DrawTextW(dc,g_russian?L"обнаружено":L"detected",-1,&time,DT_TOP|DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
    }
    if(entry->unread){
        HBRUSH dot=CreateSolidBrush(AccentColor());
        HGDIOBJ old_brush=SelectObject(dc,dot),old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        int x=row.right-WidgetScale(9),y=row.top+WidgetScale(10),size=WidgetScale(5);
        Ellipse(dc,x,y,x+size,y+size);
        SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(dot);
    }
    RECT title={row.left+WidgetScale(10),row.top+WidgetScale(5),time.left-WidgetScale(3),row.bottom};
    SelectObject(dc,g_desktop_widget_task_font);SetTextColor(dc,TextColor());
    DrawTextW(dc,WidgetEventTitle(entry->kind),-1,&title,DT_TOP|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    RECT detail=title;detail.top+=WidgetScale(18);
    wchar_t description[290];
    if(entry->kind==ACTIVITY_UPDATE)
        swprintf(description,_countof(description),g_russian?L"Версия %ls":L"Version %ls",entry->reference);
    else swprintf(description,_countof(description),L"%ls · %ls",entry->key,entry->detail);
    SetTextColor(dc,MutedColor());SelectObject(dc,g_desktop_widget_status_font);
    DrawTextW(dc,description,-1,&detail,DT_TOP|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,font);
}

static void RefreshDesktopWidgetActivityCaption(void)
{
    if(g_desktop_widget&&g_widget_feed_open)InvalidateRect(g_desktop_widget,NULL,FALSE);
}

static void RefreshWidgetUnread(void)
{
    HWND bell=GetDlgItem(g_desktop_widget,WIDGET_BELL);
    wchar_t label[80];
    swprintf(label,_countof(label),g_russian?L"Уведомления · %u непрочитанных":L"Notifications · %u unread",
        ActivityUnread(&g_activity_feed));
    SetWindowTextW(bell,label);
    InvalidateRect(bell,NULL,FALSE);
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
