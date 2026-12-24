static HWND g_widget_history;
static const wchar_t widget_history_class[]=L"Tasklet.NotificationHistory";
enum { WIDGET_DETAILS_LIST=1, NOTIFICATION_HISTORY_SEARCH=2 };
enum { HISTORY_TIME,HISTORY_EVENT,HISTORY_DETAIL,HISTORY_COLUMN_COUNT };

static struct {
    UINT *matches,capacity,count;
    BOOL filtered,search_failed;
    BOOL event_kinds[ACTIVITY_RETURNED+1];
    HFONT text_font,header_font;
    HIMAGELIST row_height;
    RECT search_frame,cells[HISTORY_COLUMN_COUNT];
} g_notification_history;

static int HistoryScale(HWND window,int pixels)
{
    UINT dpi=GetDpiForWindow(window);
    return MulDiv(pixels,dpi?dpi:96,96);
}

static void PaintTaskletRoundedSurface(HDC dc,RECT rect,COLORREF fill,COLORREF edge,int radius)
{
    HGDIOBJ pen=SelectObject(dc,GetStockObject(DC_PEN)),brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCPenColor(dc,edge);SetDCBrushColor(dc,fill);
    RoundRect(dc,rect.left,rect.top,rect.right,rect.bottom,radius,radius);
    SelectObject(dc,brush);SelectObject(dc,pen);
}

static void PaintTaskletSearchFrame(HWND window,HDC dc,RECT frame,HWND edit)
{
    PaintTaskletRoundedSurface(dc,frame,PanelColor(),GetFocus()==edit?AccentColor():BorderColor(),HistoryScale(window,6));
    DrawControlIcon(dc,IDC_SEARCH,frame.left+HistoryScale(window,13),(frame.top+frame.bottom)/2,MutedColor());
}

static void PaintTaskletTableHeader(HWND header,HDC dc,HFONT font,int sorted,BOOL ascending)
{
    RECT area;GetClientRect(header,&area);
    WidgetFill(dc,area,WindowColor());
    int saved=SaveDC(dc);
    if(font)SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT);
    int count=Header_GetItemCount(header),inset=HistoryScale(header,7);
    for(int col=0;col<count;col++){
        wchar_t caption[80];
        HDITEMW item={.mask=HDI_TEXT,.pszText=caption,.cchTextMax=_countof(caption)};
        RECT cell;
        if(!Header_GetItem(header,col,&item)||!Header_GetItemRect(header,col,&cell))continue;
        SetTextColor(dc,col==sorted?AccentColor():MutedColor());
        cell.left+=inset;cell.right-=inset;
        if(col==sorted){
            int size=HistoryScale(header,4),x=cell.right-size,y=(cell.top+cell.bottom)/2;
            int tip=ascending?-size:size;
            HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));
            SetDCPenColor(dc,AccentColor());
            MoveToEx(dc,x-size,y-tip/2,NULL);LineTo(dc,x,y+tip/2);LineTo(dc,x+size,y-tip/2);
            SelectObject(dc,old);
            cell.right-=2*size+inset;
        }
        CharUpperBuffW(caption,(DWORD)wcslen(caption));
        DrawTextW(dc,caption,-1,&cell,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
    WidgetFill(dc,(RECT){area.left,area.bottom-1,area.right,area.bottom},BorderColor());
    RestoreDC(dc,saved);
}

static void GetTaskletTableCells(HWND list,RECT *cells,int count)
{
    HWND header=ListView_GetHeader(list);
    for(int i=0;i<count;i++){
        Header_GetItemRect(header,i,&cells[i]);
        MapWindowPoints(header,list,(POINT*)&cells[i],2);
    }
}

static LRESULT CALLBACK NotificationHistoryHeader(HWND header,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT||message==WM_PRINTCLIENT){
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(header,&paint):(HDC)wp;
        PaintTaskletTableHeader(header,dc,g_notification_history.header_font,-1,TRUE);
        if(message==WM_PAINT)EndPaint(header,&paint);
        return 0;
    }
    return DefSubclassProc(header,message,wp,lp);
}

static int NotificationHistoryIndex(int row)
{
    if(row<0||(UINT)row>=g_notification_history.count)return -1;
    UINT index=g_notification_history.filtered?g_notification_history.matches[row]:(UINT)row;
    return index<g_activity_feed.count?(int)index:-1;
}

static void FitNotificationHistoryColumns(HWND list)
{
    RECT bounds;
    GetClientRect(list,&bounds);
    int time=HistoryScale(list,119),event=HistoryScale(list,76);
    int padding=2*HistoryScale(list,7)+HistoryScale(list,2);
    for(int k=0;k<_countof(g_notification_history.event_kinds);k++){
        if(!g_notification_history.event_kinds[k])continue;
        int width=ListView_GetStringWidth(list,WidgetEventTitle((ActivityKind)k));
        event=max(event,width+padding);
    }
    event=min(event,max(HistoryScale(list,90),(bounds.right-time)/2));
    if(bounds.right>0){
        ListView_SetColumnWidth(list,HISTORY_EVENT,event);
        ListView_SetColumnWidth(list,HISTORY_DETAIL,max(1,bounds.right-event-time));
        ListView_SetColumnWidth(list,HISTORY_TIME,time);
    }
}

static void RebuildNotificationHistory(HWND window,BOOL restart)
{
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    wchar_t query[256];
    GetDlgItemTextW(window,NOTIFICATION_HISTORY_SEARCH,query,_countof(query));
    StrTrimW(query,L" \t");
    UINT total=g_activity_feed.count;
    g_notification_history.filtered=query[0]!=0;
    g_notification_history.search_failed=FALSE;
    if(g_notification_history.filtered&&total>g_notification_history.capacity){
        UINT *matches=realloc(g_notification_history.matches,(size_t)total*sizeof(*matches));
        if(matches){g_notification_history.matches=matches;g_notification_history.capacity=total;}
        else g_notification_history.search_failed=TRUE;
    }
    UINT count=g_notification_history.filtered?0:total;
    if(g_notification_history.filtered&&!g_notification_history.search_failed){
        for(UINT i=0;i<total;i++){
            const ActivityEntry *entry=&g_activity_feed.entries[i];
            wchar_t detail[292];
            WidgetActivityDetail(entry,detail,_countof(detail),TRUE);
            if(ContainsInsensitive(detail,query)||ContainsInsensitive(WidgetEventTitle(entry->kind),query))
                g_notification_history.matches[count++]=i;
        }
    }
    g_notification_history.count=count;
    /* Measure each distinct label once, regardless of how many rows use it. */
    ZeroMemory(g_notification_history.event_kinds,sizeof(g_notification_history.event_kinds));
    for(UINT row=0;row<count;row++){
        int index=NotificationHistoryIndex(row);
        if(index<0)continue;
        UINT kind=g_activity_feed.entries[index].kind;
        g_notification_history.event_kinds[kind<_countof(g_notification_history.event_kinds)?kind:0]=TRUE;
    }
    ListView_SetItemState(list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_SetItemCountEx(list,count,restart?0:LVSICF_NOSCROLL);
    if(restart&&count)ListView_EnsureVisible(list,0,FALSE);
    FitNotificationHistoryColumns(list);
    InvalidateRect(list,NULL,TRUE);
}

static void RefreshWidgetHistoryRows(void)
{
    if(g_widget_history)RebuildNotificationHistory(g_widget_history,FALSE);
}

static void ApplyNotificationHistoryAppearance(HWND window)
{
    if(!window)return;
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST),search=GetDlgItem(window,NOTIFICATION_HISTORY_SEARCH);
    SetWindowTextW(window,g_russian?APP_TITLE L" · История уведомлений":APP_TITLE L" · Notification History");
    SendMessageW(search,EM_SETCUEBANNER,FALSE,(LPARAM)(g_russian?L"Поиск по задаче или событию":L"Search issues or events"));
    ApplyWindowCaptionTheme(window);
    SetWindowTheme(list,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(ListView_GetHeader(list),g_dark?L"DarkMode_ItemsView":L"Explorer",NULL);
    SetWindowTheme(search,g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    const wchar_t *names[HISTORY_COLUMN_COUNT]={
        [HISTORY_TIME]=g_russian?L"Дата и время":L"Date and time",
        [HISTORY_EVENT]=g_russian?L"Событие":L"Event",
        [HISTORY_DETAIL]=g_russian?L"Задача или описание":L"Issue or details"};
    for(int i=0;i<_countof(names);i++){
        LVCOLUMNW col={.mask=LVCF_TEXT,.pszText=(wchar_t*)names[i]};
        ListView_SetColumn(list,i,&col);
    }
    ListView_SetBkColor(list,PanelColor());
    ListView_SetTextBkColor(list,PanelColor());
    ListView_SetTextColor(list,TextColor());
    RebuildNotificationHistory(window,FALSE);
    RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}

static void SetNotificationHistoryMetrics(HWND window,UINT dpi)
{
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST),search=GetDlgItem(window,NOTIFICATION_HISTORY_SEARCH);
    HFONT text=CreateFontW(-MulDiv(13,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    HFONT title=CreateFontW(-MulDiv(11,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    HIMAGELIST height=ImageList_Create(1,MulDiv(25,dpi,96),ILC_COLOR32,1,1);
    if(text){
        SendMessageW(search,WM_SETFONT,(WPARAM)text,TRUE);
        SendMessageW(list,WM_SETFONT,(WPARAM)text,TRUE);
        if(g_notification_history.text_font)DeleteObject(g_notification_history.text_font);
        g_notification_history.text_font=text;
    }
    if(title){
        if(g_notification_history.header_font)DeleteObject(g_notification_history.header_font);
        g_notification_history.header_font=title;
    }
    if(height){
        ListView_SetImageList(list,height,LVSIL_SMALL);
        if(g_notification_history.row_height)ImageList_Destroy(g_notification_history.row_height);
        g_notification_history.row_height=height;
    }
}

static void LayoutNotificationHistory(HWND window)
{
    RECT bounds;
    GetClientRect(window,&bounds);
    int margin=HistoryScale(window,12),top=HistoryScale(window,48),height=HistoryScale(window,28);
    int width=max(0,bounds.right-2*margin);
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    int text_x=HistoryScale(window,27),text_y=HistoryScale(window,5);
    g_notification_history.search_frame=(RECT){margin,margin,margin+width,margin+height};
    MoveWindow(GetDlgItem(window,NOTIFICATION_HISTORY_SEARCH),margin+text_x,margin+text_y,
        max(0,width-text_x-text_y),height-2*text_y,TRUE);
    MoveWindow(list,margin,top,width,max(0,bounds.bottom-top-margin),TRUE);
    FitNotificationHistoryColumns(list);
    InvalidateRect(window,NULL,FALSE);
}

static LRESULT PaintNotificationHistory(NMLVCUSTOMDRAW *custom)
{
    HWND list=custom->nmcd.hdr.hwndFrom;
    HDC dc=custom->nmcd.hdc;
    switch(custom->nmcd.dwDrawStage){
    case CDDS_PREPAINT:
        GetTaskletTableCells(list,g_notification_history.cells,HISTORY_COLUMN_COUNT);
        return CDRF_NOTIFYITEMDRAW|CDRF_NOTIFYPOSTPAINT;
    case CDDS_POSTPAINT:{
        /* Explorer extends its column separators into the unused list area. */
        RECT area,last;
        GetClientRect(list,&area);
        area.top=g_notification_history.cells[HISTORY_TIME].bottom;
        if(g_notification_history.count){
            if(!ListView_GetItemRect(list,g_notification_history.count-1,&last,LVIR_BOUNDS))return CDRF_DODEFAULT;
            area.top=max(area.top,last.bottom);
        }
        if(area.top>=area.bottom)return CDRF_DODEFAULT;
        WidgetFill(dc,area,PanelColor());
        if(g_notification_history.count)return CDRF_DODEFAULT;
        area.top+=HistoryScale(list,14);
        const wchar_t *message=g_activity_load_failed||g_notification_history.search_failed?
            (g_russian?L"Не удалось загрузить историю":L"Could not load notification history"):
            g_notification_history.filtered?(g_russian?L"Ничего не найдено":L"No matching notifications"):
            (g_russian?L"Пока нет уведомлений":L"No notifications yet");
        HGDIOBJ font=SelectObject(dc,g_notification_history.text_font);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,MutedColor());
        DrawTextW(dc,message,-1,&area,DT_CENTER|DT_TOP|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(dc,font);
        return CDRF_DODEFAULT;
    }
    case CDDS_ITEMPREPAINT:break;
    default:return CDRF_DODEFAULT;
    }
    int row=(int)custom->nmcd.dwItemSpec,index=NotificationHistoryIndex(row);
    RECT rect,client;
    if(index<0||!ListView_GetItemRect(list,row,&rect,LVIR_BOUNDS))return CDRF_DODEFAULT;
    GetClientRect(list,&client);rect.right=client.right;
    const ActivityEntry *event=&g_activity_feed.entries[index];
    UINT state=ListView_GetItemState(list,row,LVIS_SELECTED|LVIS_FOCUSED);
    BOOL selected=(state&LVIS_SELECTED)!=0;
    COLORREF background=selected?(g_dark?RGB(42,49,60):RGB(235,241,247)):PanelColor();
    WidgetFill(dc,rect,background);
    if((UINT)row+1<g_notification_history.count)
        WidgetFill(dc,(RECT){rect.left,rect.bottom-1,rect.right,rect.bottom},BorderColor());
    if(selected||event->unread)
        WidgetFill(dc,(RECT){rect.left,rect.top,rect.left+HistoryScale(list,2),rect.bottom-1},AccentColor());

    int inset=HistoryScale(list,7);
    RECT cells[HISTORY_COLUMN_COUNT];
    for(int i=0;i<HISTORY_COLUMN_COUNT;i++)cells[i]=(RECT){
        g_notification_history.cells[i].left+inset,rect.top,g_notification_history.cells[i].right-inset,rect.bottom-1};
    wchar_t date[32],detail[292];
    WidgetFormatTime(ActivityTime(event),date,_countof(date),TRUE);
    WidgetActivityDetail(event,detail,_countof(detail),TRUE);
    HGDIOBJ font=SelectObject(dc,g_notification_history.text_font);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,MutedColor());
    UINT flags=DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS;
    DrawTextW(dc,date,-1,&cells[HISTORY_TIME],flags);
    SetTextColor(dc,TextColor());
    DrawTextW(dc,WidgetEventTitle(event->kind),-1,&cells[HISTORY_EVENT],flags);
    if(event->key[0]){
        RECT key=cells[HISTORY_DETAIL];
        SIZE width;
        GetTextExtentPoint32W(dc,event->key,(int)wcslen(event->key),&width);
        SetTextColor(dc,AccentColor());
        DrawTextW(dc,event->key,-1,&key,flags);
        cells[HISTORY_DETAIL].left+=width.cx+HistoryScale(list,6);
        wcsncpy_s(detail,_countof(detail),event->detail,_TRUNCATE);
    }
    SetTextColor(dc,TextColor());
    if(cells[HISTORY_DETAIL].left<cells[HISTORY_DETAIL].right)DrawTextW(dc,detail,-1,&cells[HISTORY_DETAIL],flags);
    if((state&LVIS_FOCUSED)&&GetFocus()==list&&!(SendMessageW(list,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)){
        InflateRect(&rect,-1,-1);DrawFocusRect(dc,&rect);
    }
    SelectObject(dc,font);
    return CDRF_SKIPDEFAULT;
}

static void OpenNotificationHistoryRow(HWND window,int row)
{
    int index=NotificationHistoryIndex(row);
    if(index>=0&&ActivateWidgetActivity(window,(UINT)index))ShowWindow(window,SW_HIDE);
}

static LRESULT CALLBACK NotificationHistoryInput(HWND control,UINT message,WPARAM wp,LPARAM lp,
    UINT_PTR subclass,DWORD_PTR reference)
{
    HWND window=GetParent(control),list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    HWND search=GetDlgItem(window,NOTIFICATION_HISTORY_SEARCH);
    if(message==WM_CHAR&&(wp==VK_ESCAPE||wp==VK_RETURN||wp==VK_TAB))return 0;
    if(message==WM_KEYDOWN){
        if(wp==VK_ESCAPE){
            if(GetWindowTextLengthW(search))SetWindowTextW(search,L"");else DestroyWindow(window);
            return 0;
        }
        if(wp=='F'&&(GetKeyState(VK_CONTROL)&0x8000)){
            SetFocus(search);SendMessageW(search,EM_SETSEL,0,-1);return 0;
        }
        if(wp==VK_TAB){SetFocus(control==search?list:search);return 0;}
        if(wp==VK_RETURN){
            int row=control==search?0:ListView_GetNextItem(list,-1,LVNI_FOCUSED);
            OpenNotificationHistoryRow(window,row);return 0;
        }
        if(control==search&&wp==VK_DOWN&&g_notification_history.count){
            SetFocus(list);ListView_SetItemState(list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
            ListView_EnsureVisible(list,0,FALSE);return 0;
        }
    }
    if(message==WM_SETCURSOR&&control==list&&LOWORD(lp)==HTCLIENT){
        LVHITTESTINFO hit={0};
        GetCursorPos(&hit.pt);ScreenToClient(list,&hit.pt);
        if(ListView_HitTest(list,&hit)>=0){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
    }
    return DefSubclassProc(control,message,wp,lp);
}

static LRESULT CALLBACK NotificationHistoryProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_CREATE:{
        HWND search=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,window,(HMENU)NOTIFICATION_HISTORY_SEARCH,g_instance,NULL);
        HWND list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_OWNERDATA|
            LVS_SINGLESEL|LVS_NOSORTHEADER|LVS_SHAREIMAGELISTS|LVS_SHOWSELALWAYS,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_LIST,g_instance,NULL);
        if(!search||!list)return -1;
        SendMessageW(search,EM_SETLIMITTEXT,255,0);
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_INFOTIP);
        LVCOLUMNW column={.mask=LVCF_WIDTH,.cx=0};
        for(int i=0;i<HISTORY_COLUMN_COUNT;i++)if(ListView_InsertColumn(list,i,&column)<0)return -1;
        SetWindowSubclass(ListView_GetHeader(list),NotificationHistoryHeader,1,0);
        SetWindowSubclass(search,NotificationHistoryInput,1,0);
        SetWindowSubclass(list,NotificationHistoryInput,1,0);
        SetNotificationHistoryMetrics(window,GetDpiForWindow(window));
        return 0;
    }
    case WM_SIZE:if(wp!=SIZE_MINIMIZED)LayoutNotificationHistory(window);return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO*)lp)->ptMinTrackSize=(POINT){HistoryScale(window,390),HistoryScale(window,230)};
        return 0;
    case WM_DPICHANGED:{
        const RECT *rect=(const RECT*)lp;
        SetNotificationHistoryMetrics(window,HIWORD(wp));
        SetWindowPos(window,NULL,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOZORDER|SWP_NOACTIVATE);
        LayoutNotificationHistory(window);return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:case WM_PRINTCLIENT:{
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(window,&paint):(HDC)wp;
        RECT bounds;
        GetClientRect(window,&bounds);WidgetFill(dc,bounds,WindowColor());
        PaintTaskletSearchFrame(window,dc,g_notification_history.search_frame,GetDlgItem(window,NOTIFICATION_HISTORY_SEARCH));
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp,TextColor());SetBkColor((HDC)wp,PanelColor());return (LRESULT)g_panel_brush;
    case WM_COMMAND:
        if(LOWORD(wp)==NOTIFICATION_HISTORY_SEARCH){
            if(HIWORD(wp)==EN_CHANGE)RebuildNotificationHistory(window,TRUE);
            if(HIWORD(wp)==EN_SETFOCUS||HIWORD(wp)==EN_KILLFOCUS)InvalidateRect(window,&g_notification_history.search_frame,FALSE);
        }
        return 0;
    case WM_NOTIFY:{
        const NMHDR *header=(const NMHDR*)lp;
        if(header->idFrom!=WIDGET_DETAILS_LIST)break;
        if(header->code==NM_CUSTOMDRAW)return PaintNotificationHistory((NMLVCUSTOMDRAW*)lp);
        if(header->code==NM_CLICK){OpenNotificationHistoryRow(window,((const NMITEMACTIVATE*)lp)->iItem);return 0;}
        if(header->code==LVN_GETDISPINFOW){
            LVITEMW *item=&((NMLVDISPINFOW*)lp)->item;
            int index=NotificationHistoryIndex(item->iItem);
            if(index>=0&&(item->mask&LVIF_TEXT)&&item->pszText&&item->cchTextMax>0){
                const ActivityEntry *entry=&g_activity_feed.entries[index];
                wchar_t label[292];
                if(item->iSubItem==HISTORY_EVENT)wcsncpy_s(label,_countof(label),WidgetEventTitle(entry->kind),_TRUNCATE);
                else if(item->iSubItem==HISTORY_TIME)WidgetFormatTime(ActivityTime(entry),label,_countof(label),TRUE);
                else WidgetActivityDetail(entry,label,_countof(label),TRUE);
                wcsncpy_s(item->pszText,item->cchTextMax,label,_TRUNCATE);
            }
            return 0;
        }
        if(header->code==LVN_GETINFOTIPW){
            NMLVGETINFOTIPW *tip=(NMLVGETINFOTIPW*)lp;
            int index=NotificationHistoryIndex(tip->iItem);
            if(index>=0&&tip->pszText&&tip->cchTextMax>0){
                const ActivityEntry *entry=&g_activity_feed.entries[index];
                wchar_t detail[292],label[352];
                WidgetActivityDetail(entry,detail,_countof(detail),TRUE);
                swprintf(label,_countof(label),L"%ls · %ls",WidgetEventTitle(entry->kind),detail);
                wcsncpy_s(tip->pszText,tip->cchTextMax,label,_TRUNCATE);
            }
            return 0;
        }
        break;
    }
    case WM_DESTROY:
        if(g_notification_history.row_height){
            ListView_SetImageList(GetDlgItem(window,WIDGET_DETAILS_LIST),NULL,LVSIL_SMALL);
            ImageList_Destroy(g_notification_history.row_height);
        }
        if(g_notification_history.text_font)DeleteObject(g_notification_history.text_font);
        if(g_notification_history.header_font)DeleteObject(g_notification_history.header_font);
        free(g_notification_history.matches);
        memset(&g_notification_history,0,sizeof(g_notification_history));
        g_widget_history=NULL;
        return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}
