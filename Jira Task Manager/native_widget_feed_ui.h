static const wchar_t *WidgetEventTitle(ActivityKind kind)
{
    switch(kind){
    case ACTIVITY_TASK:return g_russian?L"Новая задача":L"New task";
    case ACTIVITY_COMMENT:return g_russian?L"Новый комментарий":L"New comment";
    case ACTIVITY_STATUS:return g_russian?L"Статус изменён":L"Status changed";
    case ACTIVITY_FIELD:return g_russian?L"Задача изменена":L"Task edited";
    case ACTIVITY_UNASSIGNED:return g_russian?L"С вас снята задача":L"Task unassigned from you";
    case ACTIVITY_TRANSFERRED:return g_russian?L"Задача переназначена":L"Task reassigned";
    case ACTIVITY_RETURNED:return g_russian?L"Вам снова назначена задача":L"Assigned to you again";
    default:return g_russian?L"Приложение":L"Application";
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

static void WidgetActivityDetail(const ActivityEntry *entry,wchar_t *text,size_t capacity,BOOL history)
{
    if(entry->kind!=ACTIVITY_UPDATE){
        swprintf(text,capacity,L"%ls%ls%ls",entry->key,entry->detail[0]?L" · ":L"",entry->detail);
        return;
    }
    BOOL installed=history&&!wcscmp(entry->reference,APP_VERSION);
    const wchar_t *format=installed?(g_russian?L"Установлена версия %ls":L"Version %ls installed"):
        history?(g_russian?L"Была доступна версия %ls":L"Version %ls was available"):
        (g_russian?L"Доступно обновление до %ls":L"Update available · %ls");
    swprintf(text,capacity,format,entry->reference);
}

static BOOL ActivateWidgetActivity(HWND owner,UINT index);
static void WidgetFill(HDC dc,RECT bounds,COLORREF color);
#include "native_widget_history_ui.h"

enum { WIDGET_SCROLL_TIMER=1,WIDGET_SCROLL_MS=180,WIDGET_SCROLLBAR=20 };
enum { WIDGET_FEED_CLICK_TIMER=2,WIDGET_FEED_CLICK_MS=850 };
static struct {
    int position,from,target,limit,row_height,wheel_remainder,thumb_grab;
    ULONGLONG started;
    BOOL running;
} g_widget_scroll;
static struct {
    UINT row;
    ULONGLONG started;
    BOOL animated;
} g_widget_feed_click;

static HWND WidgetFeedList(HWND viewport){return GetDlgItem(viewport,WIDGET_FEED);}
static void MoveWidgetFeedScroll(HWND viewport,int target,BOOL animated);

static void RedrawWidgetFeedClick(HWND viewport)
{
    HWND list=WidgetFeedList(viewport);
    RECT row;
    if(list&&SendMessageW(list,LB_GETITEMRECT,g_widget_feed_click.row,(LPARAM)&row)!=LB_ERR)
        InvalidateRect(list,&row,FALSE);
}

static void ClearWidgetFeedClick(HWND viewport)
{
    if(!g_widget_feed_click.started)return;
    g_widget_feed_click.started=0;
    KillTimer(viewport,WIDGET_FEED_CLICK_TIMER);
    RedrawWidgetFeedClick(viewport);
}

static void PlayWidgetFeedClick(HWND viewport,UINT row)
{
    ClearWidgetFeedClick(viewport);
    g_widget_feed_click.row=row;
    g_widget_feed_click.started=GetTickCount64();
    g_widget_feed_click.animated=CommentAnimationEnabled();
    SetTimer(viewport,WIDGET_FEED_CLICK_TIMER,g_widget_feed_click.animated?16:WIDGET_FEED_CLICK_MS,NULL);
    RedrawWidgetFeedClick(viewport);
    UpdateWindow(WidgetFeedList(viewport));
}

static RECT WidgetFeedScrollThumb(RECT bounds)
{
    int padding=WidgetScale(4);
    int track=max(0,bounds.bottom-2*padding),total=bounds.bottom+g_widget_scroll.limit;
    if(!track||!g_widget_scroll.limit)return (RECT){0};
    int height=min(track,max(WidgetScale(18),MulDiv(bounds.bottom,track,total)));
    int y=padding+MulDiv(g_widget_scroll.position,track-height,g_widget_scroll.limit);
    return (RECT){0,y,bounds.right,y+height};
}

static LRESULT CALLBACK WidgetFeedScrollbarProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    if(message==WM_MOUSEWHEEL)return SendMessageW(GetParent(window),message,wp,lp);
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_MOUSEMOVE&&GetCapture()==window){
        RECT bounds;GetClientRect(window,&bounds);
        RECT thumb=WidgetFeedScrollThumb(bounds);
        int padding=WidgetScale(4),track=bounds.bottom-2*padding-(thumb.bottom-thumb.top);
        if(track>0)MoveWidgetFeedScroll(GetParent(window),MulDiv(GET_Y_LPARAM(lp)-g_widget_scroll.thumb_grab-padding,
            g_widget_scroll.limit,track),FALSE);
        return 0;
    }
    if(message==WM_LBUTTONDOWN||message==WM_LBUTTONDBLCLK){
        RECT bounds;GetClientRect(window,&bounds);
        RECT thumb=WidgetFeedScrollThumb(bounds);
        int y=GET_Y_LPARAM(lp);
        if(y>=thumb.top&&y<thumb.bottom){
            g_widget_scroll.thumb_grab=y-thumb.top;
            SetCapture(window);InvalidateRect(window,NULL,FALSE);
        }else SendMessageW(GetParent(window),WM_VSCROLL,y<thumb.top?SB_PAGEUP:SB_PAGEDOWN,(LPARAM)window);
        return 0;
    }
    if(message==WM_LBUTTONUP||message==WM_CANCELMODE){
        if(GetCapture()==window)ReleaseCapture();
        return 0;
    }
    if(message==WM_CAPTURECHANGED)InvalidateRect(window,NULL,FALSE);
    if(message==WM_PAINT||message==WM_PRINT||message==WM_PRINTCLIENT){
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(window,&paint):(HDC)wp;
        RECT bounds;GetClientRect(window,&bounds);
        COLORREF track=WidgetBackground();
        HGDIOBJ brush=SelectObject(dc,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,track);
        FillRect(dc,&bounds,GetStockObject(DC_BRUSH));
        RECT thumb_rect=WidgetFeedScrollThumb(bounds);
        if(!IsRectEmpty(&thumb_rect)){
            int width=max(3,WidgetScale(4)),x=(bounds.right-width)/2;
            COLORREF thumb=ProgressBlend(track,MutedColor(),GetCapture()==window?0.9:0.65);
            HGDIOBJ pen=SelectObject(dc,GetStockObject(NULL_PEN));
            SetDCBrushColor(dc,thumb);
            RoundRect(dc,x,thumb_rect.top,x+width,thumb_rect.bottom,width,width);
            SelectObject(dc,pen);
        }
        SelectObject(dc,brush);
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 0;
    }
    return DefSubclassProc(window,message,wp,lp);
}

static void StopWidgetFeedScroll(HWND viewport)
{
    if(g_widget_scroll.running)KillTimer(viewport,WIDGET_SCROLL_TIMER);
    g_widget_scroll.running=FALSE;
    g_widget_scroll.target=g_widget_scroll.position;
}

static void PlaceWidgetFeedRows(HWND viewport,int position)
{
    HWND list=WidgetFeedList(viewport);
    RECT bounds;
    if(!GetClientRect(viewport,&bounds)||!g_widget_scroll.row_height||bounds.bottom<=0)return;
    int row=g_widget_scroll.row_height;
    g_widget_scroll.position=min(g_widget_scroll.limit,max(0,position));
    HWND scrollbar=GetDlgItem(viewport,WIDGET_SCROLLBAR);
    SetScrollPos(scrollbar,SB_CTL,g_widget_scroll.position,FALSE);
    InvalidateRect(scrollbar,NULL,FALSE);
    /* A clipped extra row lets the native list keep its keyboard and accessibility support. */
    int height=((bounds.bottom+row-1)/row+1)*row-1;
    int width=max(0,bounds.right-(g_widget_scroll.limit?WidgetScale(17):0));
    SetWindowPos(list,NULL,0,-(g_widget_scroll.position%row),width,height,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    int top=g_widget_scroll.position/row;
    if(SendMessageW(list,LB_GETTOPINDEX,0,0)!=top)SendMessageW(list,LB_SETTOPINDEX,top,0);
    InvalidateRect(list,NULL,FALSE);
}

static void LayoutWidgetFeed(HWND viewport)
{
    HWND list=WidgetFeedList(viewport);
    if(!list)return;
    RECT bounds;GetClientRect(viewport,&bounds);
    int row=max(1,WidgetScale(WIDGET_FEED_ROW));
    if(row!=g_widget_scroll.row_height){
        StopWidgetFeedScroll(viewport);
        if(g_widget_scroll.row_height)g_widget_scroll.position=MulDiv(g_widget_scroll.position,row,g_widget_scroll.row_height);
        g_widget_scroll.row_height=row;
        SendMessageW(list,LB_SETITEMHEIGHT,0,row);
    }
    int total=max(0,(int)SendMessageW(list,LB_GETCOUNT,0,0))*row;
    int limit=max(0,total-bounds.bottom);
    if(g_widget_scroll.limit!=limit){StopWidgetFeedScroll(viewport);g_widget_scroll.limit=limit;}
    SCROLLINFO info={.cbSize=sizeof(info),.fMask=SIF_PAGE|SIF_RANGE|SIF_POS,
        .nMax=max(0,total-1),.nPage=bounds.bottom,.nPos=g_widget_scroll.position};
    HWND scrollbar=GetDlgItem(viewport,WIDGET_SCROLLBAR);
    int width=WidgetScale(17);
    SetWindowPos(scrollbar,NULL,max(0,bounds.right-width),0,width,bounds.bottom,
        SWP_NOACTIVATE|SWP_NOZORDER|(limit?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    SetScrollInfo(scrollbar,SB_CTL,&info,FALSE);
    PlaceWidgetFeedRows(viewport,g_widget_scroll.position);
}

static void MoveWidgetFeedScroll(HWND viewport,int target,BOOL animated)
{
    target=max(0,min(g_widget_scroll.limit,target));
    if(animated&&target!=g_widget_scroll.position&&SetTimer(viewport,WIDGET_SCROLL_TIMER,15,NULL)){
        g_widget_scroll.running=TRUE;
        g_widget_scroll.started=GetTickCount64();
        g_widget_scroll.from=g_widget_scroll.position;
        g_widget_scroll.target=target;
    }else{
        PlaceWidgetFeedRows(viewport,target);
        StopWidgetFeedScroll(viewport);
    }
}

static void AdvanceWidgetFeedScroll(HWND viewport,ULONGLONG now)
{
    if(!g_widget_scroll.running)return;
    int elapsed=(int)min(WIDGET_SCROLL_MS,now-g_widget_scroll.started);
    double rest=1.0-(double)elapsed/WIDGET_SCROLL_MS;
    int position=g_widget_scroll.target+(int)lround((g_widget_scroll.from-g_widget_scroll.target)*rest*rest*rest);
    if(position!=g_widget_scroll.position)PlaceWidgetFeedRows(viewport,position);
    if(elapsed==WIDGET_SCROLL_MS)StopWidgetFeedScroll(viewport);
}

static LRESULT CALLBACK WidgetFeedViewportProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    switch(message){
    case WM_TIMER:
        if(wp==WIDGET_SCROLL_TIMER){AdvanceWidgetFeedScroll(window,GetTickCount64());return 0;}
        if(wp==WIDGET_FEED_CLICK_TIMER){
            if(g_widget_feed_click.started){
                if(GetTickCount64()-g_widget_feed_click.started>=WIDGET_FEED_CLICK_MS)ClearWidgetFeedClick(window);
                else RedrawWidgetFeedClick(window);
            }
            return 0;
        }
        break;
    case WM_MOUSEWHEEL:{
        UINT lines=3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
        RECT bounds;GetClientRect(window,&bounds);
        int step=lines==WHEEL_PAGESCROLL?bounds.bottom:(int)min(100,lines)*g_widget_scroll.row_height;
        int distance=g_widget_scroll.wheel_remainder-GET_WHEEL_DELTA_WPARAM(wp)*step;
        g_widget_scroll.wheel_remainder=distance%WHEEL_DELTA;
        if(distance/WHEEL_DELTA)MoveWidgetFeedScroll(window,(g_widget_scroll.running?g_widget_scroll.target:g_widget_scroll.position)+
            distance/WHEEL_DELTA,CommentAnimationEnabled());
        return 0;
    }
    case WM_VSCROLL:{
        HWND scrollbar=GetDlgItem(window,WIDGET_SCROLLBAR);
        SCROLLINFO info={.cbSize=sizeof(info),.fMask=SIF_PAGE|SIF_TRACKPOS};
        GetScrollInfo(scrollbar,SB_CTL,&info);
        int target=g_widget_scroll.running?g_widget_scroll.target:g_widget_scroll.position;
        switch(LOWORD(wp)){
        case SB_LINEUP:target-=g_widget_scroll.row_height;break;
        case SB_LINEDOWN:target+=g_widget_scroll.row_height;break;
        case SB_PAGEUP:target-=(int)info.nPage;break;
        case SB_PAGEDOWN:target+=(int)info.nPage;break;
        case SB_TOP:target=0;break;
        case SB_BOTTOM:target=g_widget_scroll.limit;break;
        case SB_THUMBTRACK:MoveWidgetFeedScroll(window,info.nTrackPos,FALSE);return 0;
        case SB_THUMBPOSITION:MoveWidgetFeedScroll(window,HIWORD(wp),FALSE);return 0;
        default:return 0;
        }
        MoveWidgetFeedScroll(window,target,CommentAnimationEnabled());
        return 0;
    }
    case WM_DRAWITEM:case WM_CTLCOLORLISTBOX:return SendMessageW(GetParent(window),message,wp,lp);
    case WM_SHOWWINDOW:if(!wp){StopWidgetFeedScroll(window);ClearWidgetFeedClick(window);}break;
    case WM_NCDESTROY:
        StopWidgetFeedScroll(window);
        ClearWidgetFeedClick(window);
        memset(&g_widget_scroll,0,sizeof(g_widget_scroll));
        RemoveWindowSubclass(window,WidgetFeedViewportProcedure,subclass);
        break;
    }
    return DefSubclassProc(window,message,wp,lp);
}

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
    if(!(g_widget_edge&WIDGET_BOTTOM))top+=WidgetScale(WidgetTaskRows()*WIDGET_TASK_HEIGHT);
    RECT bounds={WidgetScale(10),top,client.right-WidgetScale(10),top+WidgetScale(WIDGET_FEED_HEADER)};
    SetBkMode(dc,TRANSPARENT);
    SelectObject(dc,g_desktop_widget_task_font);
    if(!g_widget_activity_count){
        SetTextColor(dc,MutedColor());
        const wchar_t *label=g_widget_folder_warning[0]?(g_russian?L"Папки задач":L"Task folders"):
            g_activity_load_failed?(g_russian?L"История недоступна":L"History unavailable"):L"";
        DrawTextW(dc,label,-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        RestoreDC(dc,saved);
        return;
    }
    SetTextColor(dc,TextColor());
    wchar_t label[64];
    swprintf(label,_countof(label),g_russian?L"Новые · %u":L"New · %u",g_widget_activity_count);
    bounds.right-=WidgetScale(118);
    DrawTextW(dc,label,-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    RestoreDC(dc,saved);
}

static void PaintWidgetNotificationRow(HDC dc,RECT row,BOOL highlighted,const wchar_t *title,
    const wchar_t *description,const wchar_t *timestamp,BOOL unread,double feedback)
{
    COLORREF background=highlighted?WidgetHoverColor():PanelColor();
    WidgetFill(dc,row,ProgressBlend(background,AccentColor(),feedback*0.24));
    if(feedback>0){
        RECT edge={row.left,row.top,row.left+WidgetScale(3),row.bottom-1};
        WidgetFill(dc,edge,ProgressBlend(background,AccentColor(),feedback));
    }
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
        g_widget_folder_warning,g_russian?L"Показать задачи и пути":L"Show issues and paths",NULL,FALSE,0);
}

static void WidgetRowLabels(const WidgetFeedRow *row,wchar_t title[256],wchar_t description[320])
{
    const ActivityEntry *entry=&g_activity_feed.entries[row->index];
    const wchar_t *event=WidgetEventTitle(entry->kind);
    title[0]=description[0]=0;
    if(row->mark){
        wcscpy_s(title,256,g_russian?L"Прочитать все по задаче":L"Mark task notifications read");
        wcscpy_s(description,320,entry->key);return;
    }
    if(row->child||entry->kind==ACTIVITY_UPDATE){
        wcscpy_s(title,256,event);
        if(row->child)wcscpy_s(description,320,entry->detail);
        else WidgetActivityDetail(entry,description,320,FALSE);
        return;
    }
    int index=TaskByKey(entry->key);
    const wchar_t *summary=index>=0?g_tasks[index].summary:
        entry->kind==ACTIVITY_STATUS||entry->kind==ACTIVITY_FIELD||entry->kind==ACTIVITY_TRANSFERRED?NULL:entry->detail;
    swprintf(title,256,L"%ls%ls%.160ls",entry->key,summary&&*summary?L" · ":L"",summary?summary:L"");
    const wchar_t *detail=(entry->kind==ACTIVITY_STATUS||entry->kind==ACTIVITY_FIELD)&&entry->detail[0]?entry->detail:event;
    if(row->count>1&&!row->folded)
        swprintf(description,320,g_russian?L"Уведомления · %u":L"Notifications · %u",row->count);
    else if(row->count>1)
        swprintf(description,320,g_russian?L"Ещё %u · %ls":L"%u more · %ls",row->count-1,detail);
    else if(entry->kind==ACTIVITY_TRANSFERRED)swprintf(description,320,L"%ls %ls",event,entry->detail);
    else wcscpy_s(description,320,detail);
}

static void PaintWidgetFeedRow(const DRAWITEMSTRUCT *draw)
{
    if(draw->itemID>=g_widget_row_count)return;
    const WidgetFeedRow *row=&g_widget_rows[draw->itemID];
    const ActivityEntry *entry=&g_activity_feed.entries[row->index];
    wchar_t timestamp[32];
    WidgetFormatTime(ActivityTime(entry),timestamp,_countof(timestamp),FALSE);
    wchar_t title[256],description[320];
    WidgetRowLabels(row,title,description);
    double feedback=0;
    if(g_widget_feed_click.started&&draw->itemID==g_widget_feed_click.row){
        ULONGLONG elapsed=GetTickCount64()-g_widget_feed_click.started;
        if(elapsed<WIDGET_FEED_CLICK_MS){
            double fade=min(1.0,(WIDGET_FEED_CLICK_MS-elapsed)/650.0);
            feedback=g_widget_feed_click.animated?fade*fade:1;
        }
    }
    RECT rect=draw->rcItem;
    if(row->child||row->mark){
        RECT edge=rect;edge.right=rect.left+WidgetScale(14);
        WidgetFill(draw->hDC,edge,WidgetBackground());
        edge.left=edge.right-WidgetScale(2);WidgetFill(draw->hDC,edge,AccentColor());
        rect.left=edge.right;
    }
    PaintWidgetNotificationRow(draw->hDC,rect,(draw->itemState&ODS_SELECTED)!=0,
        title,description,row->mark?NULL:timestamp,!row->mark&&row->count<2,feedback);
    if(row->count>1){
        int x=rect.right-WidgetScale(12),y=rect.top+WidgetScale(30),w=WidgetScale(4);
        int d=row->folded?1:-1;
        POINT arrow[]={{x-w,y-d*2},{x,y+d*2},{x+w,y-d*2}};
        HGDIOBJ pen=SelectObject(draw->hDC,GetStockObject(DC_PEN));
        SetDCPenColor(draw->hDC,AccentColor());Polyline(draw->hDC,arrow,3);SelectObject(draw->hDC,pen);
    }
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
        g_widget_activity_count);
    if(g_notifications_muted)wcscpy_s(label,_countof(label),NotificationMuteAction());
    else if(!g_widget_activity_count&&!g_widget_folder_warning[0])
        wcscpy_s(label,_countof(label),g_russian?L"Нет новых · Открыть историю":L"No new notifications · Open history");
    if(!g_notifications_muted&&g_widget_folder_warning[0]){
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
    RefreshWidgetUnread();
    if(g_widget_feed_open&&!count&&!g_widget_activity_count&&
       (!g_widget_feed_motion.active||g_widget_feed_motion.open)){
        ToggleDesktopWidgetFeed(g_desktop_widget);
        return;
    }
    RefreshDesktopWidgetLayout(g_desktop_widget);
    RefreshDesktopWidgetActivityCaption();
}

static BOOL WidgetShouldExpandFeed(void)
{
    return !g_notifications_muted&&g_widget_activity_count&&g_widget_collapsed_at!=g_activity_feed.count;
}

static void RefreshDesktopWidgetFeed(void)
{
    ProjectWidgetActivity();
    if(g_list)InvalidateRect(g_list,NULL,FALSE);
    RefreshWidgetHistoryRows();
    if(!g_desktop_widget)return;
    RefreshWidgetUnread();
    if(!g_widget_activity_count)g_widget_collapsed_at=0;
    if(WidgetShouldExpandFeed()&&DesktopWidgetVisible()){
        if(!g_widget_feed_open){
            ToggleDesktopWidgetFeed(g_desktop_widget);
            return;
        }
        /* An arrival can interrupt the animation that hid the previous batch. */
        if(g_widget_feed_motion.active&&!g_widget_feed_motion.open)ToggleDesktopWidgetFeed(g_desktop_widget);
    }
    if(g_widget_feed_open)PopulateWidgetFeed();
}

static void PopulateWidgetFeed(void)
{
    HWND viewport=GetDlgItem(g_desktop_widget,WIDGET_FEED),list=WidgetFeedList(viewport);
    BOOL visible=IsWindowVisible(list);
    StopWidgetFeedScroll(viewport);
    if(!visible||g_widget_reveal_batch)g_widget_scroll.position=0;
    g_widget_reveal_batch=FALSE;
    ClearWidgetFeedClick(viewport);
    if(visible)SendMessageW(list,WM_SETREDRAW,FALSE,0);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    for(UINT i=0;i<g_widget_row_count;i++){
        wchar_t item[600],title[256],detail[320];
        WidgetRowLabels(&g_widget_rows[i],title,detail);
        swprintf(item,_countof(item),L"%ls · %ls",title,detail);
        SendMessageW(list,LB_ADDSTRING,0,(LPARAM)item);
    }
    if(visible)SendMessageW(list,WM_SETREDRAW,TRUE,0);
    if((g_notifications_muted||(!g_widget_activity_count&&!g_widget_folder_warning[0]))&&
       (!g_widget_feed_motion.active||g_widget_feed_motion.open)){
        ToggleDesktopWidgetFeed(g_desktop_widget);
        return;
    }
    RefreshDesktopWidgetLayout(g_desktop_widget);
    InvalidateRect(list,NULL,FALSE);
    RefreshDesktopWidgetActivityCaption();
}

static BOOL RevealWidgetIssue(const wchar_t *key)
{
    int index=TaskByKey(key);
    if(index<0)return FALSE;
    const TaskItem *task=&g_tasks[index];
    if(!task->assigned_to_me&&!task->reported_by_me)return FALSE;
    OpenMainFromDesktopWidget();
    LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=index};
    int row=ListView_FindItem(g_list,-1,&find);
    if(row<0||(g_activity_reveal_key[0]&&_wcsicmp(g_activity_reveal_key,key))){
        g_activity_reveal_key[0]=0;
        if(g_reported_scope?!task->reported_by_me:!task->assigned_to_me)
            g_reported_scope=task->reported_by_me;
        if(!TaskInTab(task,g_tab))
            g_tab=!IsDoneStatus(task->status)?1:g_show_done_tab?2:g_show_all_tab?0:1;
        wchar_t query[256]=L"";
        GetWindowTextW(g_search,query,_countof(query));
        if(!TaskMatchesListView(task,query))
            wcsncpy_s(g_activity_reveal_key,_countof(g_activity_reveal_key),key,_TRUNCATE);
        UpdateScopeLabels();
        BOOL preserve=g_preserve_popover_refresh;
        g_preserve_popover_refresh=TRUE;
        RefreshTaskList();
        row=ListView_FindItem(g_list,-1,&find);
        g_preserve_popover_refresh=preserve;
        UpdateTooltips();
        InvalidateRect(g_tab_assigned,NULL,FALSE);InvalidateRect(g_tab_reported,NULL,FALSE);
    }
    if(row<0)return FALSE;
    ListView_EnsureVisible(g_list,row,FALSE);
    wcsncpy_s(g_activity_pulse_key,_countof(g_activity_pulse_key),key,_TRUNCATE);
    g_activity_pulse_started=GetTickCount64();
    g_activity_pulse_animated=CommentAnimationEnabled();
    SetTimer(g_list,TASK_ACTIVITY_PULSE_TIMER,g_activity_pulse_animated?16:TASK_ACTIVITY_PULSE_MS,NULL);
    InvalidateRect(g_list,NULL,FALSE);
    return TRUE;
}

static BOOL ActivateWidgetActivity(HWND owner,UINT index)
{
    if(index>=g_activity_feed.count||g_update_handoff||g_allow_close)return FALSE;
    ActivityEntry *entry=&g_activity_feed.entries[index];
    BOOL opened=FALSE;
    if(entry->kind==ACTIVITY_UPDATE){
        OpenMainFromDesktopWidget();opened=OpenWidgetUpdateSettings(entry->reference);
    }else if(RevealWidgetIssue(entry->key)){
        opened=TRUE;
        int task=TaskByKey(entry->key);
        if(entry->kind==ACTIVITY_TASK||entry->kind==ACTIVITY_RETURNED)MarkTaskSeen(task);
        if(entry->kind==ACTIVITY_COMMENT&&task>=0&&
            !(g_popover.window&&g_popover.kind==1&&!_wcsicmp(g_popover.key,entry->key))){
            LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=task};
            int row=ListView_FindItem(g_list,-1,&find);
            RECT anchor;
            if(row>=0&&TaskPopoverAnchorForRow(row,1,&anchor))OpenTaskPopover(task,1,anchor);
        }
    }
    else if(entry->kind==ACTIVITY_COMMENT&&entry->reference[0]&&
        wcsspn(entry->reference,L"0123456789")==wcslen(entry->reference)){
        wchar_t base[768],url[1024],link[1280];
        if(JiraGetUrl(base,_countof(base))&&BuildTaskUrl(base,entry->key,url,_countof(url))){
            int length=swprintf(link,_countof(link),L"%ls?focusedCommentId=%ls#comment-%ls",url,entry->reference,entry->reference);
            if(length>0&&length<_countof(link))
                opened=(INT_PTR)ShellExecuteW(owner,L"open",link,NULL,NULL,SW_SHOWNORMAL)>32;
        }
    }else opened=OpenTaskInJiraFrom(owner,entry->key);
    if(opened&&entry->unread){
        entry->unread=FALSE;g_activity_dirty=TRUE;SaveActivityHistory();
        RefreshDesktopWidgetFeed();
    }
    return opened;
}

static void MarkWidgetRead(const wchar_t *key)
{
    for(UINT i=0;i<g_activity_feed.count;i++){
        ActivityEntry *entry=&g_activity_feed.entries[i];
        if(!entry->unread||(key&&_wcsicmp(key,entry->key)))continue;
        entry->unread=FALSE;g_activity_dirty=TRUE;
    }
    SaveActivityHistory();RefreshDesktopWidgetFeed();
}

static void OpenWidgetActivity(UINT index)
{
    if(index>=g_widget_row_count||g_update_handoff||g_allow_close||g_notifications_muted)return;
    WidgetFeedRow row=g_widget_rows[index];
    const wchar_t *key=g_activity_feed.entries[row.index].key;
    if(row.mark){MarkWidgetRead(key);return;}
    if(row.count>1){
        g_widget_rows[index].folded=!row.folded;
        RefreshDesktopWidgetFeed();
        HWND viewport=GetDlgItem(g_desktop_widget,WIDGET_FEED);
        for(UINT i=0;i<g_widget_row_count;i++)if(g_widget_rows[i].index==row.index){
            SendMessageW(WidgetFeedList(viewport),LB_SETCURSEL,i,0);
            PlaceWidgetFeedRows(viewport,i*g_widget_scroll.row_height);
            break;
        }
        return;
    }
    PlayWidgetFeedClick(GetDlgItem(g_desktop_widget,WIDGET_FEED),index);
    ActivateWidgetActivity(g_desktop_widget,row.index);
}

static LRESULT CALLBACK WidgetFeedProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    HWND viewport=GetParent(window);
    if(message==WM_MOUSEWHEEL)return SendMessageW(viewport,message,wp,lp);
    if(message==WM_LBUTTONDOWN)StopWidgetFeedScroll(viewport);
    if(message==WM_LBUTTONUP){
        POINT point={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        LRESULT hit=SendMessageW(window,LB_ITEMFROMPOINT,0,lp);
        RECT row,bounds;
        BOOL on_row=!HIWORD(hit)&&SendMessageW(window,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&row)!=LB_ERR&&PtInRect(&row,point);
        MapWindowPoints(window,viewport,&point,1);
        GetClientRect(viewport,&bounds);
        LRESULT result=DefSubclassProc(window,message,wp,lp);
        if(on_row&&PtInRect(&bounds,point))OpenWidgetActivity(LOWORD(hit));
        return result;
    }else if(message==WM_KEYDOWN&&wp==VK_RETURN){
        LRESULT selected=SendMessageW(window,LB_GETCURSEL,0,0);
        if(selected!=LB_ERR)OpenWidgetActivity((UINT)selected);
        return 0;
    }else if(message==WM_KEYDOWN){
        StopWidgetFeedScroll(viewport);
        LRESULT result=DefSubclassProc(window,message,wp,lp);
        int selected=(int)SendMessageW(window,LB_GETCURSEL,0,0);
        if(selected!=LB_ERR){
            RECT bounds;GetClientRect(viewport,&bounds);
            int row=g_widget_scroll.row_height,position=g_widget_scroll.position;
            position=max((selected+1)*row-bounds.bottom,min(selected*row,position));
            PlaceWidgetFeedRows(viewport,position);
        }
        return result;
    }
    return DefSubclassProc(window,message,wp,lp);
}

static void PaintWidgetBell(HDC dc,RECT bounds)
{
    UINT unread=g_notifications_muted?0:g_widget_activity_count;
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
    if(g_notifications_muted){
        MoveToEx(dc,x-WidgetScale(1),y,NULL);
        LineTo(dc,x+WidgetScale(16),y+WidgetScale(16));
    }
    SelectObject(dc,old_pen);DeleteObject(pen);
    if(!g_notifications_muted&&g_widget_folder_warning[0]){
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
