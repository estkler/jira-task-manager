#include "native_notification_history_ui.h"

static HWND g_widget_folder_details;
static HWND g_folder_preview_owner;
static HFONT g_widget_folder_details_font;
static HFONT g_folder_secondary_font;
static HIMAGELIST g_folder_row_height;
static RECT g_folder_search_frame,g_folder_footer;
static BOOL g_folder_selection_warning;
static BOOL g_refreshing_widget_folder_details;
static int g_folder_sort_column;
static BOOL g_folder_sort_ascending=TRUE;
static BOOL g_folder_show_incoming=TRUE,g_folder_show_outgoing=TRUE;
static ULONGLONG g_folder_scrolled_at;
static BOOL g_folder_refresh_pending;
static BOOL g_folder_binding_loading;
static const wchar_t widget_folder_details_class[]=L"Tasklet.FolderDetails";
enum { WIDGET_DETAILS_PATH_LABEL=10,WIDGET_DETAILS_PATH,WIDGET_DETAILS_SEARCH,WIDGET_DETAILS_PROBLEMS,
    WIDGET_DETAILS_PICK,WIDGET_DETAILS_PREVIEW,WIDGET_DETAILS_INCOMING,WIDGET_DETAILS_OUTGOING,WIDGET_DETAILS_HELP,WIDGET_DETAILS_LOADING };
enum { FOLDER_ROW_NUMBER,FOLDER_ISSUE,FOLDER_SUMMARY,FOLDER_PATH,FOLDER_STATUS,FOLDER_COLUMN_COUNT };
static RECT g_folder_header_cells[FOLDER_COLUMN_COUNT];
enum { FOLDER_REFRESH_TIMER=1,FOLDER_LOADING_TIMER=2,FOLDER_SCROLL_QUIET_MS=160 };
static void LayoutWidgetFolderDetails(HWND window);
static void ShowSelectedWidgetFolderPath(HWND window);

static BOOL FolderBindingUsesPreview(const TaskItem *task)
{
    return g_folder_preview.active&&(!task->folder_path||task->folder_automatic);
}

static BOOL FolderBindingIncludesTask(const TaskItem *task)
{
    return (g_folder_show_incoming&&g_folder_show_outgoing)||
        (g_folder_show_incoming&&task->assigned_to_me)||(g_folder_show_outgoing&&task->reported_by_me);
}

static BOOL FolderBindingNeedsInitialCheck(const TaskItem *task)
{
    return !task->folder_checked_at&&task->folder_path&&FolderBindingIncludesTask(task)&&!FolderBindingUsesPreview(task);
}

static void UpdateFolderBindingPreviewCaption(HWND window)
{
    HWND label=GetDlgItem(window,WIDGET_DETAILS_PREVIEW);
    BOOL visible=(GetWindowLongPtrW(label,GWL_STYLE)&WS_VISIBLE)!=0;
    BOOL failed=!g_folder_preview.active&&g_folder_discovery_root[0]&&g_folder_discovery_attempted&&!g_folder_discovery;
    const FolderDiscovery *scan=g_folder_preview.active?g_folder_preview.result:g_folder_discovery;
    BOOL partial=scan&&scan->partial;
    if(partial){
        SetWindowTextW(label,g_russian?L"Проверены не все папки. Уточните путь или выберите папку вручную.":
            L"Some folders could not be checked. Narrow the search or choose a folder manually.");
    }else if(g_folder_preview.active){
        const wchar_t *caption=!g_folder_preview.root[0]?
            (g_russian?L"Предпросмотр · автопоиск отключён":L"Preview · automatic matching off"):
            !g_folder_preview.finished?(g_russian?L"Предпросмотр":L"Preview"):
            g_folder_preview.result?(g_russian?L"Предпросмотр · путь ещё не сохранён":L"Preview · folder path not saved yet"):
            (g_russian?L"Не удалось проверить эту папку":L"Could not scan this folder");
        SetWindowTextW(label,caption);
    }else if(failed)SetWindowTextW(label,g_russian?L"Корневая папка недоступна":L"The root folder is unavailable");
    if(visible!=(g_folder_preview.active||failed||partial)){
        ShowWindow(label,(g_folder_preview.active||failed||partial)?SW_SHOWNA:SW_HIDE);
        LayoutWidgetFolderDetails(window);
    }
}

static HWND FolderBindingList(void)
{
    return g_widget_folder_details?GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_LIST):NULL;
}

static void UpdateFolderBindingLoading(void)
{
    HWND window=g_widget_folder_details;
    if(!window)return;
    BOOL any_scope=g_folder_show_incoming||g_folder_show_outgoing;
    BOOL finding=g_folder_preview.active?g_folder_preview.root[0]&&!g_folder_preview.finished:
        g_folder_discovery_root[0]&&!g_folder_discovery_attempted;
    BOOL loading=any_scope&&(InitialLoading()||(g_task_count&&finding));
    if(any_scope&&!loading)for(int i=0;i<g_task_count;i++){
        if(FolderBindingNeedsInitialCheck(&g_tasks[i])){loading=TRUE;break;}
    }
    HWND cover=GetDlgItem(window,WIDGET_DETAILS_LOADING),list=FolderBindingList();
    if(loading){
        const wchar_t *caption=InitialLoading()?(g_russian?L"Загружаем задачи из Jira…":L"Loading tasks from Jira…"):
            (g_russian?L"Проверяем папки задач…":L"Checking issue folders…");
        wchar_t current[80];GetWindowTextW(cover,current,_countof(current));
        if(wcscmp(current,caption))SetWindowTextW(cover,caption);
    }
    if(loading==g_folder_binding_loading)return;
    g_folder_binding_loading=loading;
    EnableWindow(list,!loading);
    ShowWindow(cover,loading?SW_SHOWNA:SW_HIDE);
    if(loading&&CommentAnimationEnabled())SetTimer(window,FOLDER_LOADING_TIMER,80,NULL);
    else KillTimer(window,FOLDER_LOADING_TIMER);
    ShowSelectedWidgetFolderPath(window);
}

static BOOL FolderBindingsShowProblems(HWND window)
{
    return SendDlgItemMessageW(window,WIDGET_DETAILS_PROBLEMS,BM_GETCHECK,0,0)==BST_CHECKED;
}

static int FolderBindingTask(HWND list,int row)
{
    LVITEMW item={.mask=LVIF_PARAM,.iItem=row};
    if(row<0||!ListView_GetItem(list,&item)||item.lParam<0||item.lParam>=g_task_count)return -1;
    return (int)item.lParam;
}

static int FindFolderBindingRow(HWND list,const wchar_t *key)
{
    int index=*key?TaskByKey(key):-1;
    if(index<0)return -1;
    LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=index};
    return ListView_FindItem(list,-1,&find);
}

static void SetFolderBindingTop(HWND list,int row)
{
    RECT bounds;
    if(ListView_GetItemRect(list,0,&bounds,LVIR_BOUNDS))
        ListView_Scroll(list,0,(row-ListView_GetTopIndex(list))*(bounds.bottom-bounds.top));
}

static int CALLBACK CompareFolderBindings(LPARAM left,LPARAM right,LPARAM data)
{
    int result=(left>right)-(left<right);
    if(g_folder_sort_column!=FOLDER_ROW_NUMBER){
        const wchar_t *a=g_tasks[left].key,*b=g_tasks[right].key;
        if(g_folder_sort_column==FOLDER_SUMMARY){
            a=g_tasks[left].summary;b=g_tasks[right].summary;
        }else if(g_folder_sort_column==FOLDER_PATH||g_folder_sort_column==FOLDER_STATUS){
            const wchar_t *const *values=(const wchar_t *const *)data;
            a=values[left];b=values[right];
            BOOL left_empty=!a||!*a,right_empty=!b||!*b;
            if(g_folder_sort_column==FOLDER_PATH&&left_empty!=right_empty)return left_empty?1:-1;
        }
        result=StrCmpLogicalW(a?a:L"",b?b:L"");
        if(!result)result=StrCmpLogicalW(g_tasks[left].key,g_tasks[right].key);
    }
    return g_folder_sort_ascending?result:-result;
}

static void SortFolderBindings(HWND list)
{
    int count=ListView_GetItemCount(list);
    if(!count)return;
    wchar_t **values=NULL;
    if(g_folder_sort_column==FOLDER_PATH||g_folder_sort_column==FOLDER_STATUS){
        values=calloc(g_task_count,sizeof(*values));
        if(!values)return;
        for(int row=0;row<count;row++){
            int index=FolderBindingTask(list,row);
            if(index<0)continue;
            wchar_t cell[TASK_FOLDER_PATH_CAP];
            ListView_GetItemText(list,row,g_folder_sort_column,cell,_countof(cell));
            const wchar_t *value=cell;
            if(g_folder_sort_column==FOLDER_STATUS&&cell[0]&&cell[1]==L' ')value+=2;
            values[index]=_wcsdup(value);
        }
    }
    ListView_SortItems(list,CompareFolderBindings,(LPARAM)values);
    if(values){
        for(int i=0;i<g_task_count;i++)free(values[i]);
        free(values);
    }
    for(int row=0;row<count;row++){
        wchar_t number[16];
        swprintf(number,_countof(number),L"%d",row+1);
        ListView_SetItemText(list,row,FOLDER_ROW_NUMBER,number);
    }
}

static LRESULT CALLBACK FolderBindingListProcedure(HWND list,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(message==WM_MOUSEWHEEL||message==WM_VSCROLL||message==WM_HSCROLL||
        (message==WM_KEYDOWN&&(wp==VK_UP||wp==VK_DOWN||wp==VK_PRIOR||wp==VK_NEXT||wp==VK_HOME||wp==VK_END)))
        g_folder_scrolled_at=GetTickCount64();
    if(message==WM_TIMER&&wp==FOLDER_REFRESH_TIMER){
        KillTimer(list,FOLDER_REFRESH_TIMER);
        if(g_folder_refresh_pending)RequestFolderBindingRefresh();
        return 0;
    }
    if(message==WM_NCDESTROY){
        KillTimer(list,FOLDER_REFRESH_TIMER);
        g_folder_refresh_pending=FALSE;g_folder_scrolled_at=0;
        RemoveWindowSubclass(list,FolderBindingListProcedure,id);
    }
    return DefSubclassProc(list,message,wp,lp);
}

static const wchar_t *FolderBindingStatus(const TaskItem *task)
{
    if(task->folder_ambiguous)return g_russian?L"! Выберите папку":L"! Choose a folder";
    if(!task->folder_path)return g_russian?L"— Без папки":L"— No folder";
    if(task->folder_unavailable)return g_russian?L"× Недоступна":L"× Unavailable";
    if(!task->folder_checked_at||task->folder_recheck)return g_russian?L"… Проверка":L"… Checking";
    return g_russian?L"✓ Привязана":L"✓ Linked";
}

static void UpdateFolderBindingStatuses(const int *indices,int count,BOOL availability_changed)
{
    HWND list=FolderBindingList();
    if(!list)return;
    if(availability_changed&&FolderBindingsShowProblems(GetParent(list))){
        RequestFolderBindingRefresh();
        return;
    }
    for(int i=0;i<count;i++){
        int index=indices[i];
        if(FolderBindingUsesPreview(&g_tasks[index]))continue;
        LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=index};
        int row=ListView_FindItem(list,-1,&find);
        if(row<0)continue;
        const wchar_t *status=FolderBindingStatus(&g_tasks[index]);
        wchar_t old[40];ListView_GetItemText(list,row,FOLDER_STATUS,old,_countof(old));
        if(wcscmp(old,status)){
            if(g_folder_sort_column==FOLDER_STATUS){RequestFolderBindingRefresh();return;}
            ListView_SetItemText(list,row,FOLDER_STATUS,(wchar_t*)status);
        }
        if(ListView_GetItemState(list,row,LVIS_SELECTED))ShowSelectedWidgetFolderPath(GetParent(list));
    }
}

static void ShowSelectedWidgetFolderPath(HWND window)
{
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    HWND path=GetDlgItem(window,WIDGET_DETAILS_PATH);
    HWND help=GetDlgItem(window,WIDGET_DETAILS_HELP),pick=GetDlgItem(window,WIDGET_DETAILS_PICK);
    int row=ListView_GetNextItem(list,-1,LVNI_SELECTED);
    int index=FolderBindingTask(list,row);
    wchar_t current[TASK_FOLDER_PATH_CAP]=L"",status[3]=L"",title[128];
    if(index>=0){
        ListView_GetItemText(list,row,FOLDER_PATH,current,_countof(current));
        ListView_GetItemText(list,row,FOLDER_STATUS,status,_countof(status));
    }
    BOOL ambiguous=status[0]==L'!',unavailable=status[0]==L'×';
    const wchar_t *label=g_russian?L"Папка задачи":L"Issue folder",*message=L"";
    if(g_folder_binding_loading){
        current[0]=0;
        message=g_russian?L"Папки появятся после проверки.":L"Folders will appear after the check.";
    }else if(ambiguous){
        label=g_russian?L"Нужно выбрать папку":L"Choose a folder";
        message=g_russian?L"Проверьте предложенные пути и выберите папку задачи.":L"Review the suggested paths and choose the issue folder.";
    }else if(unavailable&&index>=0){
        label=g_russian?L"Папка недоступна":L"Folder unavailable";
        message=TaskFolderAccessHelp(g_tasks[index].folder_error);
    }
    else if(!*current)message=index>=0?
        (status[0]==L'…'?(g_russian?L"Ищем подходящую папку…":L"Looking for a matching folder…"):
            (g_russian?L"Выберите папку здесь или перетащите её на задачу в главном окне.":L"Choose a folder here or drop it onto the issue in the main window.")):
        (g_russian?L"Выберите задачу в списке.":L"Select an issue from the list.");
    if(index>=0)swprintf(title,_countof(title),L"%ls · %ls",g_tasks[index].key,label);
    else wcscpy_s(title,_countof(title),label);
    SetWindowTextW(GetDlgItem(window,WIDGET_DETAILS_PATH_LABEL),title);
    SetWindowTextW(help,message);
    SetWindowTextW(pick,*current?(g_russian?L"Изменить папку…":L"Change folder…"):(g_russian?L"Выбрать папку…":L"Choose folder…"));
    EnableWindow(pick,index>=0&&!g_folder_binding_loading);
    wchar_t previous[TASK_FOLDER_PATH_CAP]=L"";
    GetWindowTextW(path,previous,_countof(previous));
    if(wcscmp(previous,current))SetWindowTextW(path,current);
    BOOL was_expanded=(GetWindowLongPtrW(path,GWL_STYLE)&WS_VISIBLE)&&(GetWindowLongPtrW(help,GWL_STYLE)&WS_VISIBLE);
    BOOL expanded=*current&&*message;
    ShowWindow(path,*current?SW_SHOW:SW_HIDE);
    ShowWindow(help,*message?SW_SHOW:SW_HIDE);
    g_folder_selection_warning=!g_folder_binding_loading&&(ambiguous||unavailable);
    if(expanded!=was_expanded)LayoutWidgetFolderDetails(window);
    else InvalidateRect(window,&g_folder_footer,FALSE);
}

static int PickDiscoveredFolder(HWND window,const FolderDiscovery *scan,const TaskItem *task,wchar_t *chosen,POINT anchor)
{
    FolderDiscoveryMatches matches=FindTaskFolderMatches(scan,task);
    if(!matches.confirm)return -1;
    HMENU menu=CreatePopupMenu();
    if(!menu)return -1;
    wchar_t paths[_countof(matches.items)][TASK_FOLDER_PATH_CAP];
    UINT count=0;
    for(size_t i=0;i<min(matches.count,_countof(matches.items));i++){
        const wchar_t *name=FolderRelativeName(matches.items[i]);
        if(!JoinDiscoveredFolder(scan->root,name,paths[count],_countof(paths[count])))continue;
        wchar_t label[2*TASK_FOLDER_PATH_CAP];size_t length=0;
        for(;*name;name++){
            if(*name==L'&')label[length++]=L'&';
            label[length++]=*name;
        }
        label[length]=0;
        if(AppendMenuW(menu,MF_STRING,count+1,label))count++;
    }
    if(count)AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING,count+1,g_russian?L"Указать другую папку…":L"Browse for another folder…");
    UINT selected=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN|TPM_RIGHTBUTTON,anchor.x,anchor.y,0,window,NULL);
    DestroyMenu(menu);
    if(!selected)return 0;
    if(selected>count)return -1;
    wcscpy_s(chosen,TASK_FOLDER_PATH_CAP,paths[selected-1]);
    return 1;
}

static void ChooseFolderBinding(HWND window,int index,const FolderDiscovery *matches,const wchar_t *initial,POINT anchor)
{
    if(index<0||index>=g_task_count||g_update_handoff||g_allow_close)return;
    ULONGLONG scope=g_bookmark_identity_generation;
    wchar_t key[80],chosen[TASK_FOLDER_PATH_CAP];
    wcscpy_s(key,_countof(key),g_tasks[index].key);
    int choice=matches?PickDiscoveredFolder(window,matches,&g_tasks[index],chosen,anchor):-1;
    if(!choice||scope!=g_bookmark_identity_generation||!IsWindow(window))return;
    PWSTR picked=choice<0?ChooseTaskFolderFrom(window,initial):NULL;
    const wchar_t *path=choice>0?chosen:picked;
    if(path&&scope==g_bookmark_identity_generation&&TaskByKey(key)>=0&&IsWindow(window)){
        if(!TaskFolderExists(path)||!SaveTaskFolder(key,path))TaskFolderSaveError();
        else CheckVisibleTaskFolders();
    }
    CoTaskMemFree(picked);
}

static void PickTaskFolder(const wchar_t *key,ULONGLONG scope,POINT anchor)
{
    int index=TaskByKey(key);
    if(scope!=g_bookmark_identity_generation||index<0)return;
    TaskItem *task=&g_tasks[index];
    const wchar_t *path=TaskFolderPath(task);
    wchar_t initial[TASK_FOLDER_PATH_CAP];
    wcscpy_s(initial,_countof(initial),path&&!task->folder_unavailable?path:g_folder_discovery_root);
    ChooseFolderBinding(g_window,index,task->folder_ambiguous?g_folder_discovery:NULL,initial,anchor);
}

static void EditFolderBinding(HWND window,int row)
{
    int index=FolderBindingTask(GetDlgItem(window,WIDGET_DETAILS_LIST),row);
    if(index<0||g_update_handoff||g_allow_close)return;
    wchar_t initial[TASK_FOLDER_PATH_CAP];
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    ListView_GetItemText(list,row,FOLDER_PATH,initial,_countof(initial));
    BOOL preview=FolderBindingUsesPreview(&g_tasks[index]);
    if(!*initial)wcscpy_s(initial,_countof(initial),preview?g_folder_preview.root:g_folder_discovery_root);
    if(*initial&&!preview&&g_tasks[index].folder_unavailable){
        wchar_t *separator=wcsrchr(initial,L'\\');
        if(separator&&separator>initial+2)*separator=0;
        else wcscpy_s(initial,_countof(initial),g_folder_discovery_root);
    }
    wchar_t status[3]=L"";
    ListView_GetItemText(list,row,FOLDER_STATUS,status,_countof(status));
    RECT anchor;GetWindowRect(GetDlgItem(window,WIDGET_DETAILS_PICK),&anchor);
    const FolderDiscovery *scan=preview?g_folder_preview.result:g_folder_discovery;
    ChooseFolderBinding(window,index,status[0]==L'!'?scan:NULL,initial,(POINT){anchor.right,anchor.bottom});
}

static LRESULT CALLBACK FolderBindingHeaderProcedure(HWND header,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT||message==WM_PRINTCLIENT){
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(header,&paint):(HDC)wp;
        PaintTaskletTableHeader(header,dc,g_folder_secondary_font,g_folder_sort_column,g_folder_sort_ascending);
        if(message==WM_PAINT)EndPaint(header,&paint);
        return 0;
    }
    return DefSubclassProc(header,message,wp,lp);
}

static void PaintFolderBindingRow(HWND list,const NMLVCUSTOMDRAW *draw)
{
    HDC dc=draw->nmcd.hdc;
    int row=(int)draw->nmcd.dwItemSpec;
    RECT bounds;
    if(!ListView_GetItemRect(list,row,&bounds,LVIR_BOUNDS))return;
    RECT client;GetClientRect(list,&client);bounds.right=client.right;
    UINT state=ListView_GetItemState(list,row,LVIS_SELECTED|LVIS_FOCUSED);
    BOOL selected=(state&LVIS_SELECTED)!=0;
    COLORREF surface=selected?(g_dark?RGB(42,49,60):RGB(235,241,247)):PanelColor();
    WidgetFill(dc,bounds,surface);
    WidgetFill(dc,(RECT){bounds.left,bounds.bottom-1,bounds.right,bounds.bottom},BorderColor());
    int pad=HistoryScale(list,7);
    if(selected&&bounds.left>=0)WidgetFill(dc,(RECT){bounds.left,bounds.top,bounds.left+HistoryScale(list,2),bounds.bottom},AccentColor());
    int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);
    for(int col=0;col<FOLDER_COLUMN_COUNT;col++){
        wchar_t value[TASK_FOLDER_PATH_CAP];
        ListView_GetItemText(list,row,col,value,_countof(value));
        if(!value[0])continue;
        RECT cell={g_folder_header_cells[col].left+pad,bounds.top,g_folder_header_cells[col].right-pad,bounds.bottom-1};
        if(cell.right<=cell.left||cell.right<0||cell.left>=bounds.right)continue;
        COLORREF ink=col==FOLDER_ISSUE?AccentColor():(col==FOLDER_PATH||col==FOLDER_ROW_NUMBER)?MutedColor():TextColor();
        const wchar_t *text=value;
        if(col==FOLDER_STATUS){
            ink=MutedColor();
            wchar_t marker=value[0];
            if(marker==L'✓'||marker==L'×'||marker==L'!'){
                text=value+2;
                COLORREF fill=ActiveColor();
                ink=g_dark?RGB(248,203,121):RGB(119,76,0);
                if(marker==L'✓'){
                    fill=g_dark?RGB(33,63,52):RGB(220,241,229);
                    ink=g_dark?RGB(146,219,179):RGB(24,104,69);
                }else if(marker==L'×'){
                    fill=g_dark?RGB(77,42,45):RGB(251,231,233);
                    ink=g_dark?RGB(255,171,168):RGB(153,45,43);
                }
                SIZE size;GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);
                int gap=HistoryScale(list,6),height=HistoryScale(list,18);
                int y=(bounds.top+bounds.bottom-height)/2;
                RECT pill={cell.left,y,min(cell.right,cell.left+size.cx+2*gap),y+height};
                HGDIOBJ brush=SelectObject(dc,GetStockObject(DC_BRUSH)),pen=SelectObject(dc,GetStockObject(NULL_PEN));
                SetDCBrushColor(dc,fill);
                RoundRect(dc,pill.left,pill.top,pill.right,pill.bottom,height,height);
                SelectObject(dc,pen);SelectObject(dc,brush);
                cell.left+=gap;cell.right=pill.right-gap;
            }
        }
        SetTextColor(dc,ink);
        DrawTextW(dc,text,-1,&cell,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|(col==FOLDER_PATH?DT_PATH_ELLIPSIS:DT_END_ELLIPSIS));
    }
    if((state&LVIS_FOCUSED)&&GetFocus()==list&&!(SendMessageW(list,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)){
        InflateRect(&bounds,-1,-1);DrawFocusRect(dc,&bounds);
    }
    RestoreDC(dc,saved);
}

static void RefreshWidgetFolderDetailsRows(void)
{
    if(!g_widget_folder_details)return;
    UpdateFolderBindingPreviewCaption(g_widget_folder_details);
    HWND list=GetDlgItem(g_widget_folder_details,WIDGET_DETAILS_LIST);
    g_folder_refresh_pending=FALSE;
    KillTimer(list,FOLDER_REFRESH_TIMER);
    BOOL problems=FolderBindingsShowProblems(g_widget_folder_details);
    wchar_t selected_key[80]=L"",top_key[80]=L"",query[256];
    GetDlgItemTextW(g_widget_folder_details,WIDGET_DETAILS_SEARCH,query,_countof(query));
    StrTrimW(query,L" \t");
    int selected=ListView_GetNextItem(list,-1,LVNI_SELECTED);
    int previous_top=ListView_GetTopIndex(list),previous_count=ListView_GetItemCount(list);
    if(selected>=0)ListView_GetItemText(list,selected,FOLDER_ISSUE,selected_key,_countof(selected_key));
    if(previous_count)ListView_GetItemText(list,previous_top,FOLDER_ISSUE,top_key,_countof(top_key));

    g_refreshing_widget_folder_details=TRUE;
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    ListView_DeleteAllItems(list);
    int row=0;
    for(int i=0;i<g_task_count;i++){
        TaskItem *task=&g_tasks[i];
        if(!FolderBindingIncludesTask(task))continue;
        const wchar_t *path=TaskFolderPath(task),*status=FolderBindingStatus(task);
        BOOL issue=task->folder_unavailable||task->folder_ambiguous;
        wchar_t candidate[TASK_FOLDER_PATH_CAP];
        if(FolderBindingUsesPreview(task)){
            BOOL ambiguous;
            BOOL matched=DiscoveredTaskFolder(g_folder_preview.result,task,candidate,_countof(candidate),&ambiguous);
            path=matched?candidate:NULL;
            issue=ambiguous;
            status=matched?(g_russian?L"✓ Найдена":L"✓ Match found"):
                ambiguous?(g_russian?L"! Выберите папку":L"! Choose a folder"):
                g_folder_preview.root[0]&&!g_folder_preview.finished?(g_russian?L"… Поиск":L"… Searching"):
                g_folder_preview.root[0]&&!g_folder_preview.result?(g_russian?L"— Не проверена":L"— Not checked"):
                (g_russian?L"— Без папки":L"— No folder");
        }else if(!path&&!issue&&g_folder_discovery_root[0]&&g_folder_discovery_attempted&&!g_folder_discovery){
            status=g_russian?L"— Не проверена":L"— Not checked";
        }
        if(problems&&!issue)continue;
        if(!ContainsInsensitive(task->key,query)&&!ContainsInsensitive(task->summary?task->summary:L"",query)&&
            !ContainsInsensitive(path?path:L"",query))continue;
        LVITEMW item={.mask=LVIF_TEXT|LVIF_PARAM,.iItem=row,.pszText=L"",.lParam=i};
        int added=ListView_InsertItem(list,&item);
        if(added<0)break;
        ListView_SetItemText(list,added,FOLDER_ISSUE,(wchar_t*)task->key);
        ListView_SetItemText(list,added,FOLDER_SUMMARY,(wchar_t*)(task->summary?task->summary:L""));
        ListView_SetItemText(list,added,FOLDER_PATH,(wchar_t*)(path?path:L""));
        ListView_SetItemText(list,added,FOLDER_STATUS,(wchar_t*)status);
        row++;
    }
    if(row){
        SortFolderBindings(list);
        int restore=max(0,FindFolderBindingRow(list,selected_key));
        ListView_SetItemState(list,restore,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        int top=FindFolderBindingRow(list,top_key);
        SetFolderBindingTop(list,top>=0?top:0);
    }
    g_refreshing_widget_folder_details=FALSE;
    UpdateFolderBindingLoading();
    ShowSelectedWidgetFolderPath(g_widget_folder_details);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(list,NULL,TRUE);
}

static void RequestFolderBindingRefresh(void)
{
    HWND list=FolderBindingList();
    if(!list)return;
    ULONGLONG elapsed=GetTickCount64()-g_folder_scrolled_at;
    if(g_folder_scrolled_at&&elapsed<FOLDER_SCROLL_QUIET_MS&&SetTimer(list,FOLDER_REFRESH_TIMER,
        (UINT)(FOLDER_SCROLL_QUIET_MS-elapsed),NULL)){
        g_folder_refresh_pending=TRUE;
        return;
    }
    RefreshWidgetFolderDetailsRows();
}

static void ApplyWidgetFolderDetailsAppearance(HWND window)
{
    if(!window)return;
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    SetWindowTextW(window,g_russian?APP_TITLE L" · Привязки папок":APP_TITLE L" · Folder links");
    const wchar_t *names[]={L"#",
        g_russian?L"Задача":L"Issue",g_russian?L"Название":L"Summary",g_russian?L"Путь":L"Path",g_russian?L"Состояние":L"Status"};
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
    SetWindowTextW(GetDlgItem(window,WIDGET_DETAILS_PROBLEMS),g_russian?L"Только с проблемами":L"Problems only");
    SetWindowTextW(GetDlgItem(window,WIDGET_DETAILS_INCOMING),g_russian?L"Входящие":L"Incoming");
    SetWindowTextW(GetDlgItem(window,WIDGET_DETAILS_OUTGOING),g_russian?L"Исходящие":L"Outgoing");
    SendDlgItemMessageW(window,WIDGET_DETAILS_SEARCH,EM_SETCUEBANNER,FALSE,
        (LPARAM)(g_russian?L"Найти задачу или папку":L"Search issues or folders"));
    SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_PATH),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_SEARCH),g_dark?L"DarkMode_CFD":L"Explorer",NULL);
    SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_PROBLEMS),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_INCOMING),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_OUTGOING),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SetWindowTheme(GetDlgItem(window,WIDGET_DETAILS_PICK),g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    InvalidateRect(list,NULL,TRUE);
    InvalidateRect(window,NULL,TRUE);
}

static void ApplyWidgetHistoryAppearance(void)
{
    ApplyNotificationHistoryAppearance(g_widget_history);
    ApplyWidgetFolderDetailsAppearance(g_widget_folder_details);
    RefreshWidgetFolderDetailsRows();
}

static void LayoutWidgetFolderDetails(HWND window)
{
    HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
    RECT bounds;
    GetClientRect(window,&bounds);
    UINT dpi=GetDpiForWindow(window);
    int scale=HistoryScale(window,1);
    HWND path=GetDlgItem(window,WIDGET_DETAILS_PATH),help=GetDlgItem(window,WIDGET_DETAILS_HELP);
    BOOL expanded=(GetWindowLongPtrW(path,GWL_STYLE)&WS_VISIBLE)&&(GetWindowLongPtrW(help,GWL_STYLE)&WS_VISIBLE);
    int bottom=max(0,bounds.bottom-MulDiv(expanded?121:94,dpi,96));
    int inset=MulDiv(12,dpi,96),width=max(0,bounds.right-2*inset);
    int action=MulDiv(142,dpi,96),filter=MulDiv(159,dpi,96),field=MulDiv(28,dpi,96),scope=MulDiv(104,dpi,96);
    BOOL wide=width>=MulDiv(720,dpi,96);
    int top=MulDiv(wide?51:78,dpi,96);
    int filters_top=wide?inset:MulDiv(43,dpi,96);
    int scope_left=wide?bounds.right-inset-filter-2*scope-MulDiv(8,dpi,96):inset;
    int search_right=wide?scope_left-MulDiv(10,dpi,96):bounds.right-inset;
    g_folder_search_frame=(RECT){inset,inset,search_right,inset+field};
    int search_left=inset+MulDiv(27,dpi,96),edit_pad=MulDiv(5,dpi,96);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_SEARCH),search_left,inset+edit_pad,max(0,search_right-search_left-edit_pad),field-2*edit_pad,TRUE);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_INCOMING),scope_left,filters_top,scope,field,TRUE);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_OUTGOING),scope_left+scope,filters_top,scope,field,TRUE);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_PROBLEMS),bounds.right-inset-filter,filters_top,filter,field,TRUE);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_PREVIEW),inset,top,width,MulDiv(22,dpi,96),TRUE);
    if(GetWindowLongPtrW(GetDlgItem(window,WIDGET_DETAILS_PREVIEW),GWL_STYLE)&WS_VISIBLE)top+=MulDiv(26,dpi,96);
    MoveWindow(list,inset,top,width,max(0,bottom-top),TRUE);
    SetWindowPos(GetDlgItem(window,WIDGET_DETAILS_LOADING),HWND_TOP,inset,top,width,max(0,bottom-top),SWP_NOACTIVATE);
    g_folder_footer=(RECT){inset,bottom+MulDiv(8,dpi,96),bounds.right-inset,bounds.bottom-inset};
    int footer_inset=inset+MulDiv(10,dpi,96),action_left=bounds.right-footer_inset-action;
    int detail_width=max(0,action_left-footer_inset-MulDiv(12,dpi,96)),detail_top=bottom+MulDiv(37,dpi,96);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_PATH_LABEL),footer_inset,bottom+MulDiv(17,dpi,96),detail_width,MulDiv(19,dpi,96),TRUE);
    MoveWindow(path,footer_inset,detail_top,detail_width,MulDiv(22,dpi,96),TRUE);
    MoveWindow(help,footer_inset,detail_top+MulDiv(expanded?22:0,dpi,96),detail_width,MulDiv(expanded?47:38,dpi,96),TRUE);
    MoveWindow(GetDlgItem(window,WIDGET_DETAILS_PICK),action_left,bottom+MulDiv(26,dpi,96),action,MulDiv(32,dpi,96),TRUE);
    int number=MulDiv(38,dpi,96),issue=MulDiv(97,dpi,96),status=MulDiv(145,dpi,96);
    int remaining=width-number-issue-status-GetSystemMetricsForDpi(SM_CXVSCROLL,dpi);
    int summary=min(width/3,remaining-MulDiv(75,dpi,96));
    ListView_SetColumnWidth(list,FOLDER_ROW_NUMBER,number);
    ListView_SetColumnWidth(list,FOLDER_ISSUE,issue);
    ListView_SetColumnWidth(list,FOLDER_SUMMARY,max(scale,summary));
    ListView_SetColumnWidth(list,FOLDER_PATH,max(scale,remaining-summary));
    ListView_SetColumnWidth(list,FOLDER_STATUS,status);
    InvalidateRect(window,NULL,FALSE);
}

static void SetWidgetFolderDetailsFont(HWND window,UINT dpi)
{
    HFONT font=CreateFontW(-MulDiv(13,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    if(!font)return;
    for(HWND control=GetWindow(window,GW_CHILD);control;control=GetWindow(control,GW_HWNDNEXT))
        SendMessageW(control,WM_SETFONT,(WPARAM)font,TRUE);
    if(g_widget_folder_details_font)DeleteObject(g_widget_folder_details_font);
    g_widget_folder_details_font=font;
    HFONT secondary=CreateFontW(-MulDiv(11,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    if(secondary){
        SendDlgItemMessageW(window,WIDGET_DETAILS_PREVIEW,WM_SETFONT,(WPARAM)secondary,TRUE);
        if(g_folder_secondary_font)DeleteObject(g_folder_secondary_font);
        g_folder_secondary_font=secondary;
    }
    HIMAGELIST height=ImageList_Create(1,MulDiv(24,dpi,96),ILC_COLOR32,1,1);
    if(height){
        ListView_SetImageList(GetDlgItem(window,WIDGET_DETAILS_LIST),height,LVSIL_SMALL);
        if(g_folder_row_height)ImageList_Destroy(g_folder_row_height);
        g_folder_row_height=height;
    }
}

static LRESULT CALLBACK WidgetFolderDetailsProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_CREATE:{
        HWND search=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_SEARCH,g_instance,NULL);
        HWND incoming=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_INCOMING,g_instance,NULL);
        HWND outgoing=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_OUTGOING,g_instance,NULL);
        HWND problems=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_PROBLEMS,g_instance,NULL);
        HWND preview=CreateWindowW(L"STATIC",L"",WS_CHILD|SS_CENTERIMAGE,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_PREVIEW,g_instance,NULL);
        if(!search||!incoming||!outgoing||!problems||!preview)return -1;
        SendMessageW(incoming,BM_SETCHECK,g_folder_show_incoming?BST_CHECKED:BST_UNCHECKED,0);
        SendMessageW(outgoing,BM_SETCHECK,g_folder_show_outgoing?BST_CHECKED:BST_UNCHECKED,0);
        SendMessageW(search,EM_SETLIMITTEXT,255,0);
        DWORD style=WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS;
        HWND list=CreateWindowW(WC_LISTVIEWW,L"",style,0,0,0,0,window,(HMENU)WIDGET_DETAILS_LIST,g_instance,NULL);
        if(!list)return -1;
        HWND loading=CreateWindowW(L"STATIC",L"",WS_CHILD|SS_OWNERDRAW,0,0,0,0,window,(HMENU)WIDGET_DETAILS_LOADING,g_instance,NULL);
        HWND label=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,0,0,window,(HMENU)WIDGET_DETAILS_PATH_LABEL,g_instance,NULL);
        HWND path=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL|ES_READONLY,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_PATH,g_instance,NULL);
        HWND help=CreateWindowW(L"STATIC",L"",WS_CHILD|SS_LEFT|SS_NOPREFIX,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_HELP,g_instance,NULL);
        HWND pick=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            0,0,0,0,window,(HMENU)WIDGET_DETAILS_PICK,g_instance,NULL);
        if(!loading||!label||!path||!help||!pick)return -1;
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        for(int i=0;i<FOLDER_COLUMN_COUNT;i++){
            LVCOLUMNW column={.mask=LVCF_WIDTH|LVCF_FMT,.cx=0,.fmt=LVCFMT_LEFT};
            if(ListView_InsertColumn(list,i,&column)<0)return -1;
        }
        SetWindowSubclass(list,FolderBindingListProcedure,1,0);
        SetWindowSubclass(ListView_GetHeader(list),FolderBindingHeaderProcedure,1,0);
        SetWidgetFolderDetailsFont(window,GetDpiForWindow(window));
        return 0;
    }
    case WM_SIZE:LayoutWidgetFolderDetails(window);return 0;
    case WM_GETMINMAXINFO:{
        MINMAXINFO *info=(MINMAXINFO*)lp;
        UINT dpi=GetDpiForWindow(window);
        if(!dpi)dpi=96;
        info->ptMinTrackSize=(POINT){MulDiv(555,dpi,96),MulDiv(310,dpi,96)};
        return 0;
    }
    case WM_DPICHANGED:{
        const RECT *rect=(const RECT*)lp;
        SetWidgetFolderDetailsFont(window,HIWORD(wp));
        SetWindowPos(window,NULL,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOZORDER|SWP_NOACTIVATE);
        LayoutWidgetFolderDetails(window);
        return 0;
    }
    case WM_TIMER:
        if(wp==FOLDER_LOADING_TIMER){InvalidateRect(GetDlgItem(window,WIDGET_DETAILS_LOADING),NULL,FALSE);return 0;}
        break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:case WM_PRINTCLIENT:{
        PAINTSTRUCT paint;
        HDC dc=message==WM_PAINT?BeginPaint(window,&paint):(HDC)wp;
        RECT bounds;GetClientRect(window,&bounds);FillRect(dc,&bounds,g_window_brush);
        PaintTaskletSearchFrame(window,dc,g_folder_search_frame,GetDlgItem(window,WIDGET_DETAILS_SEARCH));
        PaintTaskletRoundedSurface(dc,g_folder_footer,g_folder_selection_warning?ActiveColor():PanelColor(),BorderColor(),HistoryScale(window,8));
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 1;
    }
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:{
        int id=GetDlgCtrlID((HWND)lp);
        BOOL ink_muted=id==WIDGET_DETAILS_HELP||id==WIDGET_DETAILS_PREVIEW||id==WIDGET_DETAILS_PATH;
        SetTextColor((HDC)wp,ink_muted?MutedColor():TextColor());
        if(id==WIDGET_DETAILS_SEARCH){SetBkColor((HDC)wp,PanelColor());return (LRESULT)g_panel_brush;}
        COLORREF surface=id==WIDGET_DETAILS_PATH||id==WIDGET_DETAILS_PATH_LABEL||id==WIDGET_DETAILS_HELP?
            (g_folder_selection_warning?ActiveColor():PanelColor()):WindowColor();
        SetBkColor((HDC)wp,surface);
        SetDCBrushColor((HDC)wp,surface);
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    case WM_DRAWITEM:{
        const DRAWITEMSTRUCT *draw=(const DRAWITEMSTRUCT*)lp;
        if(draw->CtlID==WIDGET_DETAILS_LOADING){
            RECT area=draw->rcItem;
            WidgetFill(draw->hDC,area,PanelColor());
            int middle=(area.top+area.bottom)/2,offset=HistoryScale(window,18);
            DrawLoadingSpinner(draw->hDC,(area.left+area.right)/2,middle-offset,
                HistoryScale(window,11),HistoryScale(window,2),CommentAnimationEnabled());
            area.top=middle+HistoryScale(window,2);
            wchar_t caption[80];GetWindowTextW(draw->hwndItem,caption,_countof(caption));
            HGDIOBJ font=SelectObject(draw->hDC,g_widget_folder_details_font);
            SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,TextColor());
            DrawTextW(draw->hDC,caption,-1,&area,DT_CENTER|DT_TOP|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            SelectObject(draw->hDC,font);
            return TRUE;
        }
        if(draw->CtlID!=WIDGET_DETAILS_PICK)break;
        BOOL disabled=(draw->itemState&ODS_DISABLED)!=0,pressed=(draw->itemState&ODS_SELECTED)!=0;
        COLORREF fill=disabled?WindowColor():pressed?PopoverArrowColor():PopoverHeaderColor();
        WidgetFill(draw->hDC,draw->rcItem,g_folder_selection_warning?ActiveColor():PanelColor());
        PaintTaskletRoundedSurface(draw->hDC,draw->rcItem,fill,disabled?BorderColor():AccentColor(),HistoryScale(window,6));
        wchar_t label[64];GetWindowTextW(draw->hwndItem,label,_countof(label));
        RECT text=draw->rcItem;
        SetTextColor(draw->hDC,disabled?MutedColor():AccentColor());SetBkMode(draw->hDC,TRANSPARENT);
        DrawTextW(draw->hDC,label,-1,&text,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        if((draw->itemState&ODS_FOCUS)&&!(draw->itemState&ODS_NOFOCUSRECT)){InflateRect(&text,-3,-3);DrawFocusRect(draw->hDC,&text);}
        return TRUE;
    }
    case WM_COMMAND:
        if(LOWORD(wp)==IDCANCEL){DestroyWindow(window);return 0;}
        if(LOWORD(wp)==WIDGET_DETAILS_SEARCH){
            if(HIWORD(wp)==EN_CHANGE){RefreshWidgetFolderDetailsRows();CheckVisibleTaskFolders();return 0;}
            if(HIWORD(wp)==EN_SETFOCUS||HIWORD(wp)==EN_KILLFOCUS)InvalidateRect(window,&g_folder_search_frame,FALSE);
        }
        if(LOWORD(wp)==WIDGET_DETAILS_PROBLEMS&&HIWORD(wp)==BN_CLICKED){
            RefreshWidgetFolderDetailsRows();CheckVisibleTaskFolders();return 0;
        }
        if((LOWORD(wp)==WIDGET_DETAILS_INCOMING||LOWORD(wp)==WIDGET_DETAILS_OUTGOING)&&HIWORD(wp)==BN_CLICKED){
            g_folder_show_incoming=SendDlgItemMessageW(window,WIDGET_DETAILS_INCOMING,BM_GETCHECK,0,0)==BST_CHECKED;
            g_folder_show_outgoing=SendDlgItemMessageW(window,WIDGET_DETAILS_OUTGOING,BM_GETCHECK,0,0)==BST_CHECKED;
            RefreshWidgetFolderDetailsRows();CheckVisibleTaskFolders();return 0;
        }
        if(LOWORD(wp)==WIDGET_DETAILS_PICK){
            HWND list=GetDlgItem(window,WIDGET_DETAILS_LIST);
            EditFolderBinding(window,ListView_GetNextItem(list,-1,LVNI_SELECTED));return 0;
        }
        break;
    case WM_NOTIFY:{
        const NMHDR *header=(const NMHDR*)lp;
        if(header->idFrom!=WIDGET_DETAILS_LIST)break;
        if(header->code==LVN_COLUMNCLICK){
            int column=((const NMLISTVIEW*)lp)->iSubItem;
            if(column<0||column>=FOLDER_COLUMN_COUNT)return 0;
            HWND list=header->hwndFrom;
            g_folder_sort_ascending=g_folder_sort_column!=column||!g_folder_sort_ascending;
            g_folder_sort_column=column;
            SendMessageW(list,WM_SETREDRAW,FALSE,0);
            SortFolderBindings(list);
            SetFolderBindingTop(list,0);
            SendMessageW(list,WM_SETREDRAW,TRUE,0);
            InvalidateRect(list,NULL,TRUE);
            InvalidateRect(ListView_GetHeader(list),NULL,FALSE);
            return 0;
        }
        if(header->code==NM_CUSTOMDRAW){
            NMLVCUSTOMDRAW *draw=(NMLVCUSTOMDRAW*)lp;
            if(draw->nmcd.dwDrawStage==CDDS_PREPAINT){
                GetTaskletTableCells(header->hwndFrom,g_folder_header_cells,FOLDER_COLUMN_COUNT);
                return CDRF_NOTIFYITEMDRAW;
            }
            if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){PaintFolderBindingRow(header->hwndFrom,draw);return CDRF_SKIPDEFAULT;}
            return CDRF_DODEFAULT;
        }
        if(header->code==LVN_ITEMCHANGED){
            const NMLISTVIEW *change=(const NMLISTVIEW*)lp;
            if(!g_refreshing_widget_folder_details&&(change->uChanged&LVIF_STATE)&&
                ((change->uNewState^change->uOldState)&LVIS_SELECTED))ShowSelectedWidgetFolderPath(window);
            return 0;
        }
        if(header->code==LVN_GETEMPTYMARKUP){
            NMLVEMPTYMARKUP *empty=(NMLVEMPTYMARKUP*)lp;
            empty->dwFlags=EMF_CENTERED;
            const wchar_t *hint=!g_folder_show_incoming&&!g_folder_show_outgoing?
                (g_russian?L"Включите входящие или исходящие задачи":L"Show incoming or outgoing issues"):
                GetWindowTextLengthW(GetDlgItem(window,WIDGET_DETAILS_SEARCH))?(g_russian?L"Ничего не найдено":L"No matches"):
                FolderBindingsShowProblems(window)?(g_russian?L"Проблем с папками нет":L"No folder problems"):(g_russian?L"Список задач пуст":L"No issues");
            wcscpy_s(empty->szMarkup,_countof(empty->szMarkup),hint);
            return TRUE;
        }
        if(header->code==NM_DBLCLK){EditFolderBinding(window,((const NMITEMACTIVATE*)lp)->iItem);return 0;}
        if(header->code==NM_RETURN){
            EditFolderBinding(window,ListView_GetNextItem(header->hwndFrom,-1,LVNI_SELECTED));return 0;
        }
        if(header->code==LVN_KEYDOWN&&((const NMLVKEYDOWN*)lp)->wVKey==VK_ESCAPE){DestroyWindow(window);return 0;}
        break;
    }
    case WM_DESTROY:{
        KillTimer(window,FOLDER_LOADING_TIMER);g_folder_binding_loading=FALSE;
        g_folder_preview_owner=NULL;ClearFolderDiscoveryPreview();
        if(g_widget_folder_details_font)DeleteObject(g_widget_folder_details_font);
        if(g_folder_secondary_font)DeleteObject(g_folder_secondary_font);
        if(g_folder_row_height)ImageList_Destroy(g_folder_row_height);
        g_widget_folder_details_font=NULL;
        g_folder_secondary_font=NULL;g_folder_row_height=NULL;g_folder_selection_warning=FALSE;
        g_widget_folder_details=NULL;
        return 0;
    }
    }
    return DefWindowProcW(window,message,wp,lp);
}

static void OpenWidgetDetailWindow(HWND widget,BOOL folders,BOOL problems)
{
    if(g_update_handoff||g_allow_close)return;
    HWND *details=folders?&g_widget_folder_details:&g_widget_history;
    if(!*details){
        WNDCLASSW cls={.lpfnWndProc=folders?WidgetFolderDetailsProcedure:NotificationHistoryProcedure,
            .hInstance=g_instance,.hCursor=LoadCursorW(NULL,IDC_ARROW),.hIcon=LoadAppIcon(FALSE),
            .lpszClassName=folders?widget_folder_details_class:widget_history_class};
        RegisterClassW(&cls);
        RECT parent;
        MONITORINFO monitor={.cbSize=sizeof(monitor)};
        GetWindowRect(widget,&parent);
        if(!GetMonitorInfoW(MonitorFromWindow(widget,MONITOR_DEFAULTTONEAREST),&monitor))return;
        RECT work=monitor.rcWork;
        int width=min(WidgetScale(folders?820:550),work.right-work.left),height=min(WidgetScale(folders?465:420),work.bottom-work.top);
        int x=max(work.left,min((parent.left+parent.right-width)/2,work.right-width));
        int y=max(work.top,min(parent.bottom+WidgetScale(8),work.bottom-height));
        *details=CreateWindowExW(0,cls.lpszClassName,APP_TITLE,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
            x,y,width,height,widget,NULL,g_instance,NULL);
        if(!*details)return;
        if(!folders)ApplyNotificationHistoryAppearance(*details);
    }
    if(folders){
        SendDlgItemMessageW(*details,WIDGET_DETAILS_PROBLEMS,BM_SETCHECK,problems?BST_CHECKED:BST_UNCHECKED,0);
        ApplyWidgetFolderDetailsAppearance(*details);RefreshWidgetFolderDetailsRows();
    }
    ShowWindow(*details,IsIconic(*details)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(*details);
    SetFocus(GetDlgItem(*details,folders&&g_folder_binding_loading?WIDGET_DETAILS_SEARCH:WIDGET_DETAILS_LIST));
    if(folders){QueueFolderDiscovery();CheckVisibleTaskFolders();}
}

static void OpenWidgetDetails(HWND widget,BOOL folders)
{
    if(folders){g_folder_preview_owner=NULL;ClearFolderDiscoveryPreview();}
    OpenWidgetDetailWindow(widget,folders,folders);
}

static void OpenFolderBindings(HWND owner,const wchar_t *root)
{
    if(g_update_handoff||g_allow_close)return;
    g_folder_preview_owner=owner;
    SetFolderDiscoveryPreview(root);
    OpenWidgetDetailWindow(owner,TRUE,FALSE);
    if(!g_widget_folder_details){g_folder_preview_owner=NULL;ClearFolderDiscoveryPreview();}
}

static void UpdateOpenFolderBindings(HWND owner,const wchar_t *root)
{
    if(g_widget_folder_details&&owner==g_folder_preview_owner){
        SetFolderDiscoveryPreview(root);
        RefreshWidgetFolderDetailsRows();
    }
}

static void CloseFolderBindingsPreview(HWND owner)
{
    if(owner!=g_folder_preview_owner)return;
    g_folder_preview_owner=NULL;
    ClearFolderDiscoveryPreview();
    RefreshWidgetFolderDetailsRows();
}
