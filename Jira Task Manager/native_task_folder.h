/* Local folder shortcuts scoped to the current Jira server, account and task. */
#define TASK_FOLDER_VALUE_CAP (((TASK_FOLDER_PATH_CAP*sizeof(wchar_t)+2)/3)*4+1)

enum { TASK_FOLDER_REVEAL_TIMER=786,TASK_FOLDER_REVEAL_MS=520 };
enum { TASK_FOLDER_SHAKE_TIMER=788,TASK_FOLDER_SHAKE_MS=340 };
static struct {
    ULONGLONG started;
    int task,row;
} g_folder_reveal;
static BOOL g_folder_shake_active;
static struct {
    HWND window;
    RECT body;
    int task;
} g_folder_notice;

static void TaskFolderWarningColors(COLORREF *outline,COLORREF *fill)
{
    *outline=g_dark?RGB(229,166,161):RGB(146,72,70);
    *fill=g_dark?RGB(68,45,46):RGB(247,230,229);
}

static void CloseTaskFolderNotice(void)
{
    HWND window=g_folder_notice.window;
    g_folder_notice.window=NULL;
    if(window)DestroyWindow(window);
}

static BOOL HandleTaskFolderNoticeMessage(const MSG *message)
{
    HWND notice=g_folder_notice.window;
    if(!notice)return FALSE;
    if(message->message==WM_KEYDOWN&&message->wParam==VK_ESCAPE){CloseTaskFolderNotice();return TRUE;}
    if(message->hwnd!=notice&&!IsChild(notice,message->hwnd)&&
       (message->message==WM_LBUTTONDOWN||message->message==WM_RBUTTONDOWN||
        message->message==WM_NCLBUTTONDOWN||message->message==WM_NCRBUTTONDOWN))CloseTaskFolderNotice();
    return FALSE;
}

static LRESULT CALLBACK TaskFolderNoticeProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLOREDIT){
        COLORREF outline,fill;TaskFolderWarningColors(&outline,&fill);
        SetBkColor((HDC)wp,fill);SetTextColor((HDC)wp,MutedColor());SetDCBrushColor((HDC)wp,fill);
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    if(message==WM_PAINT){
        PAINTSTRUCT paint;HDC dc=BeginPaint(window,&paint);
        COLORREF outline,fill;TaskFolderWarningColors(&outline,&fill);
        HBRUSH brush=GetStockObject(DC_BRUSH);
        SetDCBrushColor(dc,fill);FillRect(dc,&paint.rcPaint,brush);
        HRGN region=CreateRectRgn(0,0,0,0);
        if(region){
            if(GetWindowRgn(window,region)!=ERROR){
                SetDCBrushColor(dc,outline);FrameRgn(dc,region,brush,1,1);
            }
            DeleteObject(region);
        }
        HGDIOBJ font=SelectObject(dc,g_bold_font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,TextColor());
        RECT title=g_folder_notice.body;title.left+=D(12);title.right-=D(12);title.top+=D(8);title.bottom=title.top+D(21);
        wchar_t label[96];GetWindowTextW(window,label,_countof(label));
        DrawTextW(dc,label,-1,&title,DT_NOPREFIX|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        SelectObject(dc,font);EndPaint(window,&paint);return 0;
    }
    if(message==WM_NCDESTROY&&g_folder_notice.window==window)g_folder_notice.window=NULL;
    return DefWindowProcW(window,message,wp,lp);
}

static void ShowTaskFolderNotice(int task,const wchar_t *title,const wchar_t *path)
{
    CloseTaskFolderNotice();
    RECT anchor,client;
    if(!IsWindowVisible(g_list)||IsIconic(g_window)||!FindTaskFolderNoticeAnchor(task,&anchor)||!GetClientRect(g_window,&client))return;
    int margin=D(8),pointer=D(8),header=D(34),padding=D(12);
    int width=min(D(376),client.right-2*margin),center=(anchor.left+anchor.right)/2;
    int above=anchor.top-margin,below=client.bottom-margin-anchor.bottom;
    int path_max=min(D(112),max(above,below)-pointer-header-padding);
    if(width<D(140)||path_max<D(16))return;
    HDC dc=GetDC(g_list);
    if(dc){
        SIZE title_size={0},path_size={0};
        HGDIOBJ font=SelectObject(dc,g_bold_font);
        GetTextExtentPoint32W(dc,title,(int)wcslen(title),&title_size);
        SelectObject(dc,g_small_font);GetTextExtentPoint32W(dc,path,(int)wcslen(path),&path_size);
        SelectObject(dc,font);ReleaseDC(g_list,dc);
        width=min(width,max(D(180),max(title_size.cx,path_size.cx)+2*padding+D(6)));
    }
    CancelTaskListTip();
    WNDCLASSW cls={.lpfnWndProc=TaskFolderNoticeProcedure,.hInstance=g_instance,.hCursor=LoadCursorW(NULL,IDC_ARROW),
        .lpszClassName=L"Tasklet.FolderLinkNotice"};
    RegisterClassW(&cls);
    HWND window=CreateWindowW(cls.lpszClassName,title,WS_CHILD|WS_CLIPCHILDREN,0,0,width,0,g_window,NULL,g_instance,NULL);
    if(!window)return;
    g_folder_notice.window=window;g_folder_notice.task=task;
    HWND text=CreateWindowW(L"EDIT",path,WS_CHILD|WS_VISIBLE|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,
        padding,0,width-2*padding,path_max,window,NULL,g_instance,NULL);
    if(!text){CloseTaskFolderNotice();return;}
    SendMessageW(text,WM_SETFONT,(WPARAM)g_small_font,FALSE);
    SendMessageW(text,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
    int text_height=max(D(18),(int)SendMessageW(text,EM_GETLINECOUNT,0,0)*D(17));
    if(text_height>path_max){
        SetWindowLongPtrW(text,GWL_STYLE,GetWindowLongPtrW(text,GWL_STYLE)|WS_VSCROLL);
        text_height=path_max;
    }
    int height=pointer+header+text_height+padding;
    BOOL opens_down=below>=height||below>=above;
    int x=max(margin,min(center-width/2,client.right-margin-width));
    int y=opens_down?anchor.bottom:anchor.top-height;
    RECT body={0,opens_down?pointer:0,width,opens_down?height:height-pointer};
    g_folder_notice.body=body;
    SetWindowPos(window,HWND_TOP,x,y,width,height,SWP_NOACTIVATE);
    int tip=center-x,base=max(D(14),min(tip,width-D(14)));
    int edge=opens_down?body.top+1:body.bottom-1;
    POINT triangle[]={{tip,opens_down?0:height-1},{base-D(7),edge},{base+D(7),edge}};
    HRGN region=CreateRoundRectRgn(0,body.top,width,body.bottom,D(10),D(10));
    HRGN arrow=CreatePolygonRgn(triangle,_countof(triangle),WINDING);
    if(!region||!arrow||CombineRgn(region,region,arrow,RGN_OR)==ERROR||!SetWindowRgn(window,region,FALSE)){
        if(region)DeleteObject(region);
        if(arrow)DeleteObject(arrow);
        CloseTaskFolderNotice();return;
    }
    DeleteObject(arrow);
    SetWindowPos(text,NULL,padding,body.top+header,width-2*padding,text_height,SWP_NOACTIVATE|SWP_NOZORDER|SWP_FRAMECHANGED);
    ShowWindow(window,SW_SHOWNOACTIVATE);
    RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
}

static void StopTaskFolderReveal(void)
{
    if(!g_folder_reveal.started)return;
    g_folder_reveal.started=0;
    KillTimer(g_list,TASK_FOLDER_REVEAL_TIMER);
}

static void StartTaskFolderReveal(int task)
{
    StopTaskFolderReveal();
    if(!IsWindowVisible(g_list)||IsIconic(g_window)||!CommentAnimationEnabled())return;
    LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=task};
    int row=ListView_FindItem(g_list,-1,&find);
    if(row<0||!SetTimer(g_list,TASK_FOLDER_REVEAL_TIMER,16,NULL))return;
    g_folder_reveal.task=task;
    g_folder_reveal.row=row;
    g_folder_reveal.started=GetTickCount64();
}

static double TaskFolderRevealPhase(int task,ULONGLONG now)
{
    if(!g_folder_reveal.started||task!=g_folder_reveal.task)return 1.0;
    return now>g_folder_reveal.started?min(1.0,(double)(now-g_folder_reveal.started)/TASK_FOLDER_REVEAL_MS):0.0;
}

static void TickTaskFolderReveal(void)
{
    if(!g_folder_reveal.started)return;
    int row=g_folder_reveal.row;
    if(!IsWindowVisible(g_list)||IsIconic(g_window)||TaskIndexAtRow(row)!=g_folder_reveal.task){
        StopTaskFolderReveal();return;
    }
    if(TaskFolderRevealPhase(g_folder_reveal.task,GetTickCount64())>=1.0)StopTaskFolderReveal();
    ListView_RedrawItems(g_list,row,row);
}

static void StopTaskFolderShake(void)
{
    if(!g_folder_shake_active)return;
    for(int i=0;i<g_task_count;i++)g_tasks[i].folder_shake_started=0;
    KillTimer(g_list,TASK_FOLDER_SHAKE_TIMER);
    g_folder_shake_active=FALSE;
}

static BOOL SetTaskFolderAccess(TaskItem *task,DWORD error)
{
    BOOL unavailable=error!=ERROR_SUCCESS;
    task->folder_error=error;
    if(task->folder_unavailable==unavailable)return FALSE;
    task->folder_unavailable=unavailable;
    task->folder_shake_started=0;
    if(unavailable&&task->folder_checked_at&&IsWindowVisible(g_list)&&!IsIconic(g_window)&&
       !g_refresh_presence.locked&&!g_refresh_presence.suspended&&CommentAnimationEnabled()&&
       (g_folder_shake_active||SetTimer(g_list,TASK_FOLDER_SHAKE_TIMER,16,NULL))){
        task->folder_shake_started=GetTickCount64();
        g_folder_shake_active=TRUE;
    }
    return TRUE;
}

static int TaskFolderShakeOffset(const TaskItem *task,ULONGLONG now)
{
    if(!task->folder_shake_started||now<task->folder_shake_started)return 0;
    double phase=(double)(now-task->folder_shake_started)/TASK_FOLDER_SHAKE_MS;
    if(phase>=1.0)return 0;
    double sway=sin(phase*5.0*3.141592653589793);
    return (int)lround(D(3)*(1.0-phase)*sway);
}

static void TickTaskFolderShake(void)
{
    if(!IsWindowVisible(g_list)||IsIconic(g_window)||!CommentAnimationEnabled()){
        StopTaskFolderShake();InvalidateRect(g_list,NULL,FALSE);return;
    }
    ULONGLONG now=GetTickCount64();
    int top=ListView_GetTopIndex(g_list),end=min(ListView_GetItemCount(g_list),top+ListView_GetCountPerPage(g_list)+1);
    BOOL active=FALSE;
    for(int row=top;row<end;row++){
        int index=TaskIndexAtRow(row);
        if(index<0||index>=g_task_count||!g_tasks[index].folder_shake_started)continue;
        ULONGLONG *started=&g_tasks[index].folder_shake_started;
        if(now-*started>=TASK_FOLDER_SHAKE_MS)*started=0;
        else active=TRUE;
        ListView_RedrawItems(g_list,row,row);
    }
    if(!active)StopTaskFolderShake();
}

static BOOL TaskFolderCanLink(const wchar_t *issue)
{
    return issue&&*issue&&g_snapshot.server[0]&&
        (g_snapshot.identity.account_id[0]||g_snapshot.identity.key[0]||g_snapshot.identity.name[0]);
}

static BOOL TaskFolderSettingKey(const wchar_t *issue,wchar_t key[17])
{
    const wchar_t *identity=g_snapshot.identity.account_id[0]?g_snapshot.identity.account_id:
        g_snapshot.identity.key[0]?g_snapshot.identity.key:g_snapshot.identity.name;
    if(!TaskFolderCanLink(issue))return FALSE;
    const wchar_t *parts[]={g_snapshot.server,L"\n",identity,L"\n",issue};
    ULONGLONG hash=1469598103934665603ULL;
    for(int i=0;i<_countof(parts);i++)for(const wchar_t *ch=parts[i];*ch;ch++){
        hash^=(unsigned short)*ch;
        hash*=1099511628211ULL;
    }
    return swprintf(key,17,L"%016llx",(unsigned long long)hash)==16;
}

static BOOL TaskFolderPathSyntax(const wchar_t *path)
{
    if(!path)return FALSE;
    size_t length=wcslen(path);
    if(length<3||length>=TASK_FOLDER_PATH_CAP-1||wcspbrk(path,L"\r\n\""))return FALSE;
    if(((path[0]>=L'A'&&path[0]<=L'Z')||(path[0]>=L'a'&&path[0]<=L'z'))&&path[1]==L':'&&path[2]==L'\\')return TRUE;
    if(path[0]!=L'\\'||path[1]!=L'\\'||path[2]==L'.'||path[2]==L'?'||path[2]==L'\\')return FALSE;
    const wchar_t *share=wcschr(path+2,L'\\');
    return share&&share[1]&&share[1]!=L'\\';
}

static DWORD TaskFolderAccessError(const wchar_t *path)
{
    if(!TaskFolderPathSyntax(path))return ERROR_INVALID_NAME;
    DWORD attrs=GetFileAttributesW(path);
    if(attrs!=INVALID_FILE_ATTRIBUTES)return attrs&FILE_ATTRIBUTE_DIRECTORY?ERROR_SUCCESS:ERROR_DIRECTORY;
    DWORD error=GetLastError();
    if((error==ERROR_PATH_NOT_FOUND||error==ERROR_FILE_NOT_FOUND)&&path[1]==L':'){
        wchar_t root[]={path[0],L':',L'\\',0};
        if(GetDriveTypeW(root)==DRIVE_NO_ROOT_DIR)return ERROR_INVALID_DRIVE;
    }
    return error?error:ERROR_GEN_FAILURE;
}

static BOOL TaskFolderExists(const wchar_t *path)
{
    return TaskFolderAccessError(path)==ERROR_SUCCESS;
}

static const wchar_t *TaskFolderAccessHelp(DWORD error)
{
    switch(error){
    case ERROR_FILE_NOT_FOUND:case ERROR_PATH_NOT_FOUND:
        return g_russian?L"Папка не найдена. Если её перенесли или переименовали, выберите новый путь.":
            L"Folder not found. If it was moved or renamed, choose its new location.";
    case ERROR_ACCESS_DENIED:case ERROR_NETWORK_ACCESS_DENIED:case ERROR_LOGON_FAILURE:
        return g_russian?L"Windows отказала в доступе к папке. Проверьте права доступа.":
            L"Windows denied access to the folder. Check your permissions.";
    case ERROR_INVALID_DRIVE:case ERROR_NOT_READY:case ERROR_DEVICE_NOT_CONNECTED:
    case ERROR_BAD_NETPATH:case ERROR_BAD_NET_NAME:case ERROR_NETNAME_DELETED:
    case ERROR_NETWORK_UNREACHABLE:case ERROR_CONNECTION_UNAVAIL:case ERROR_NOT_CONNECTED:
        return g_russian?L"Диск или сетевая папка недоступны. Проверьте подключение.":
            L"The drive or network share is unavailable. Check your connection.";
    case ERROR_DIRECTORY:case ERROR_INVALID_NAME:
        return g_russian?L"Путь не указывает на папку. Выберите папку заново.":
            L"The path does not point to a folder. Choose a folder again.";
    default:
        return g_russian?L"Проверьте, открывается ли путь в Проводнике, или выберите другую папку.":
            L"Check the path in File Explorer, or choose another folder.";
    }
}

static wchar_t *FindDiscoveredTaskFolder(TaskItem *task);

static const wchar_t *TaskFolderPath(TaskItem *task)
{
    if(!task->folder_loaded){
        wchar_t key[17],value[TASK_FOLDER_VALUE_CAP],path[TASK_FOLDER_PATH_CAP];
        DWORD bytes=sizeof(path);
        if(TaskFolderSettingKey(task->key,key)&&
            GetPrivateProfileStringW(L"TaskFolders",key,L"",value,_countof(value),g_settings_path)&&
            CryptStringToBinaryW(value,0,CRYPT_STRING_BASE64,(BYTE*)path,&bytes,NULL,NULL)&&
            bytes>=sizeof(wchar_t)&&bytes%sizeof(wchar_t)==0&&!path[bytes/sizeof(wchar_t)-1]&&TaskFolderPathSyntax(path))
            task->folder_path=DuplicateWide(path);
        task->folder_loaded=TRUE;
        if(!task->folder_path){
            task->folder_path=FindDiscoveredTaskFolder(task);
            task->folder_automatic=task->folder_path!=NULL;
        }
    }
    return task->folder_path;
}

#define WM_TASK_FOLDER_PROBED (WM_APP+86)
enum { TASK_FOLDER_PROBE_INTERVAL_MS=5000,TASK_FOLDER_PROBE_CAP=64,TASK_FOLDER_WATCH_TIMER=787,TASK_FOLDER_WATCH_INTERVAL_MS=150 };
typedef struct {
    wchar_t key[80];
    wchar_t *path;
    BOOL urgent,needs_watch;
    DWORD error;
    ULONG revision;
    HANDLE watch;
} TaskFolderProbeItem;
typedef struct {
    HWND owner;
    ULONGLONG scope;
    int count;
    TaskFolderProbeItem items[TASK_FOLDER_PROBE_CAP];
} TaskFolderProbe;
static BOOL g_task_folder_probe_pending;
static int g_task_folder_watch_count;

static void CloseTaskFolderWatch(TaskItem *task)
{
    if(!task->folder_watch)return;
    FindCloseChangeNotification(task->folder_watch);
    task->folder_watch=NULL;
    if(!--g_task_folder_watch_count)KillTimer(g_window,TASK_FOLDER_WATCH_TIMER);
}

static HANDLE WatchTaskFolderParent(const wchar_t *path)
{
    if(path[1]!=L':')return NULL;
    wchar_t root[]={path[0],L':',L'\\',0};
    if(GetDriveTypeW(root)!=DRIVE_FIXED)return NULL;
    wchar_t parent[TASK_FOLDER_PATH_CAP];
    wcscpy_s(parent,_countof(parent),path);
    size_t length=wcslen(parent);
    while(length>3&&parent[length-1]==L'\\')parent[--length]=0;
    if(length<=3)return NULL;
    wchar_t *separator=wcsrchr(parent,L'\\');
    if(!separator)return NULL;
    if(separator==parent+2)separator++;
    *separator=0;
    HANDLE watch=FindFirstChangeNotificationW(parent,FALSE,FILE_NOTIFY_CHANGE_DIR_NAME);
    return watch==INVALID_HANDLE_VALUE?NULL:watch;
}

static void FreeTaskFolderProbe(TaskFolderProbe *probe)
{
    for(int i=0;i<probe->count;i++){
        if(probe->items[i].watch)FindCloseChangeNotification(probe->items[i].watch);
        free(probe->items[i].path);
    }
    free(probe);
}

static DWORD WINAPI RunTaskFolderProbe(void *parameter)
{
    TaskFolderProbe *probe=parameter;
    for(int i=0;i<probe->count;i++){
        TaskFolderProbeItem *item=&probe->items[i];
        if(item->needs_watch)item->watch=WatchTaskFolderParent(item->path);
        item->error=TaskFolderAccessError(item->path);
    }
    if(!PostMessageW(probe->owner,WM_TASK_FOLDER_PROBED,0,(LPARAM)probe))FreeTaskFolderProbe(probe);
    return 0;
}

static BOOL TaskFolderListVisible(void)
{
    return IsWindowVisible(g_list)&&!IsIconic(g_window);
}

static void AddTaskFolderProbe(TaskFolderProbe **batch,TaskItem *task,ULONGLONG now,BOOL watch)
{
    const wchar_t *path=TaskFolderPath(task);
    if(!path||(!task->folder_recheck&&task->folder_checked_at&&now-task->folder_checked_at<TASK_FOLDER_PROBE_INTERVAL_MS))return;
    if(!*batch)*batch=calloc(1,sizeof(**batch));
    if(!*batch)return;
    for(int i=0;i<(*batch)->count;i++)if(!_wcsicmp((*batch)->items[i].key,task->key)){
        if(watch&&!task->folder_watch)(*batch)->items[i].needs_watch=TRUE;
        return;
    }
    if((*batch)->count>=TASK_FOLDER_PROBE_CAP)return;
    TaskFolderProbeItem *item=&(*batch)->items[(*batch)->count];
    item->path=DuplicateWide(path);
    if(!item->path)return;
    wcscpy_s(item->key,_countof(item->key),task->key);
    item->urgent=task->folder_recheck;
    item->revision=task->folder_revision;
    item->needs_watch=watch&&!task->folder_watch;
    task->folder_recheck=FALSE;
    (*batch)->count++;
}

static void CheckVisibleTaskFolders(void)
{
    if(g_task_folder_probe_pending||g_refresh_presence.locked||g_refresh_presence.suspended)return;
    BOOL list_visible=TaskFolderListVisible();
    TaskItem *active=DesktopWidgetVisible()?DesktopWidgetActiveTask():NULL;
    HWND bindings=FolderBindingList();
    BOOL bindings_visible=bindings&&IsWindowVisible(bindings)&&!IsIconic(GetParent(bindings));
    if(!list_visible&&!active&&!bindings_visible)return;
    ULONGLONG now=GetTickCount64();
    TaskFolderProbe *probe=NULL;
    if(active)AddTaskFolderProbe(&probe,active,now,TRUE);
    if(bindings_visible)for(int index=0;index<g_task_count;index++){
        if(probe&&probe->count==TASK_FOLDER_PROBE_CAP)break;
        if(FolderBindingNeedsInitialCheck(&g_tasks[index]))AddTaskFolderProbe(&probe,&g_tasks[index],now,FALSE);
    }
    if(bindings_visible){
        int top=ListView_GetTopIndex(bindings),end=min(ListView_GetItemCount(bindings),top+ListView_GetCountPerPage(bindings)+1);
        for(int row=top;row<end;row++){
            int index=FolderBindingTask(bindings,row);
            if(index>=0&&!FolderBindingUsesPreview(&g_tasks[index]))AddTaskFolderProbe(&probe,&g_tasks[index],now,FALSE);
        }
    }
    if(list_visible){
        int top=ListView_GetTopIndex(g_list),end=min(ListView_GetItemCount(g_list),top+ListView_GetCountPerPage(g_list)+1);
        for(int row=top;row<end;row++){
            int index=TaskIndexAtRow(row);
            if(index<0||index>=g_task_count||&g_tasks[index]==active)continue;
            AddTaskFolderProbe(&probe,&g_tasks[index],now,TRUE);
        }
    }
    if(!probe)return;
    probe->owner=g_window;probe->scope=g_bookmark_identity_generation;
    g_task_folder_probe_pending=probe->count&&QueueUserWorkItem(RunTaskFolderProbe,probe,WT_EXECUTELONGFUNCTION);
    if(!g_task_folder_probe_pending){
        for(int i=0;i<probe->count;i++)if(probe->items[i].urgent){
            int index=TaskByKey(probe->items[i].key);
            if(index>=0)g_tasks[index].folder_recheck=TRUE;
        }
        FreeTaskFolderProbe(probe);
    }
}

static void FinishTaskFolderProbe(TaskFolderProbe *probe)
{
    g_task_folder_probe_pending=FALSE;
    BOOL changed=FALSE;
    int status_indices[TASK_FOLDER_PROBE_CAP],status_count=0;
    if(probe->scope==g_bookmark_identity_generation)for(int i=0;i<probe->count;i++){
        TaskFolderProbeItem *item=&probe->items[i];
        int index=TaskByKey(item->key);
        if(index<0)continue;
        TaskItem *task=&g_tasks[index];
        const wchar_t *path=TaskFolderPath(task);
        if(!path||wcscmp(path,item->path)||task->folder_recheck||task->folder_revision!=item->revision)continue;
        if(item->watch&&!task->folder_watch&&g_task_folder_watch_count<TASK_FOLDER_PROBE_CAP&&
           (g_task_folder_watch_count||SetTimer(g_window,TASK_FOLDER_WATCH_TIMER,TASK_FOLDER_WATCH_INTERVAL_MS,NULL))){
            task->folder_watch=item->watch;item->watch=NULL;g_task_folder_watch_count++;
        }
        BOOL reason_changed=task->folder_error!=item->error;
        BOOL availability_changed=SetTaskFolderAccess(task,item->error);
        changed|=availability_changed;
        if(reason_changed||availability_changed||!task->folder_checked_at||item->urgent)status_indices[status_count++]=index;
        if(availability_changed&&!item->error&&g_folder_notice.window&&g_folder_notice.task==index)CloseTaskFolderNotice();
        task->folder_checked_at=GetTickCount64();
    }
    FreeTaskFolderProbe(probe);
    if(changed){CancelTaskListTip();InvalidateRect(g_list,NULL,FALSE);RefreshDesktopWidgetFolderWarning();}
    if(status_count)UpdateFolderBindingStatuses(status_indices,status_count,changed);
    UpdateFolderBindingLoading();
}

static BOOL PollTaskFolderWatch(TaskItem *task)
{
    if(!task->folder_watch||WaitForSingleObject(task->folder_watch,0)==WAIT_TIMEOUT)return FALSE;
    CloseTaskFolderWatch(task);
    task->folder_recheck=TRUE;
    return TRUE;
}

static void TickTaskFolderWatches(void)
{
    if(g_refresh_presence.locked||g_refresh_presence.suspended)return;
    TaskItem *active=DesktopWidgetVisible()?DesktopWidgetActiveTask():NULL;
    BOOL recheck=active&&PollTaskFolderWatch(active);
    if(TaskFolderListVisible()){
        int top=ListView_GetTopIndex(g_list),end=min(ListView_GetItemCount(g_list),top+ListView_GetCountPerPage(g_list)+1);
        for(int row=top;row<end;row++){
            int index=TaskIndexAtRow(row);
            if(index<0||index>=g_task_count||&g_tasks[index]==active)continue;
            recheck|=PollTaskFolderWatch(&g_tasks[index]);
        }
    }
    if(recheck)CheckVisibleTaskFolders();
}

static BOOL TaskFolderInfoTip(int row,wchar_t *text,size_t capacity)
{
    int index=TaskIndexAtRow(row);
    if(index<0||index>=g_task_count)return FALSE;
    TaskItem *task=&g_tasks[index];const wchar_t *path=TaskFolderPath(task);
    if(!path){
        wcsncpy_s(text,capacity,task->folder_ambiguous?
            (g_russian?L"Выбрать папку из предложенных…":L"Choose a suggested folder…"):
            (g_russian?L"Выберите папку или перетащите её на задачу из Проводника.":L"Choose a folder or drop it onto the issue from File Explorer."),_TRUNCATE);
        return TRUE;
    }
    const wchar_t *name=PathFindFileNameW(path),*action=task->folder_unavailable?
        (g_russian?L"Папка недоступна":L"Folder unavailable"):(g_russian?L"Открыть папку":L"Open folder");
    wcsncpy_s(text,capacity,action,_TRUNCATE);
    wcsncat_s(text,capacity,task->folder_unavailable?L"\n":L" · ",_TRUNCATE);
    wcsncat_s(text,capacity,task->folder_unavailable||!*name?path:name,_TRUNCATE);
    return TRUE;
}

#include "native_folder_discovery.h"

static BOOL SaveTaskFolder(const wchar_t *issue,const wchar_t *path)
{
    wchar_t key[17],value[TASK_FOLDER_VALUE_CAP];int index=TaskByKey(issue);
    if(index<0||!TaskFolderSettingKey(issue,key)||(path&&!TaskFolderPathSyntax(path)))return FALSE;
    TaskItem *task=&g_tasks[index];
    /* Encode UTF-16 to preserve folder names even with an older ANSI INI. */
    DWORD chars=_countof(value);
    if(path&&!CryptBinaryToStringW((const BYTE*)path,(DWORD)((wcslen(path)+1)*sizeof(wchar_t)),
        CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,value,&chars))return FALSE;
    wchar_t *copy=path?DuplicateWide(path):NULL;
    if(path&&!copy)return FALSE;
    if(!WritePrivateProfileStringW(L"TaskFolders",key,path?value:NULL,g_settings_path)){
        free(copy);return FALSE;
    }
    free(task->folder_path);
    if(g_folder_notice.window&&g_folder_notice.task==index)CloseTaskFolderNotice();
    CloseTaskFolderWatch(task);
    task->folder_ambiguous=FALSE;
    task->folder_automatic=FALSE;
    if(!path){copy=FindDiscoveredTaskFolder(task);task->folder_automatic=copy!=NULL;}
    task->folder_path=copy;
    task->folder_loaded=TRUE;
    BOOL was_unavailable=task->folder_unavailable;
    task->folder_unavailable=FALSE;
    task->folder_error=ERROR_SUCCESS;
    task->folder_shake_started=0;
    task->folder_recheck=copy!=NULL;
    task->folder_revision++;
    task->folder_checked_at=copy?GetTickCount64():0;
    g_task_mark_columns.valid=FALSE;
    CancelTaskListTip();
    if(path)StartTaskFolderReveal(index);
    else if(index==g_folder_reveal.task)StopTaskFolderReveal();
    InvalidateRect(g_list,NULL,FALSE);
    RequestFolderBindingRefresh();
    if(was_unavailable)RefreshDesktopWidgetFolderWarning();
    return TRUE;
}

static void TaskFolderSaveError(void)
{
    MessageBoxW(g_window,g_russian?L"Не удалось сохранить ярлык папки.":L"Could not save the folder shortcut.",APP_TITLE,MB_OK|MB_ICONWARNING);
}

static void OpenTaskFolder(int index)
{
    if(index<0||index>=g_task_count)return;
    TaskItem *task=&g_tasks[index];const wchar_t *path=TaskFolderPath(task);
    if(!path)return;
    DWORD error=TaskFolderAccessError(path);
    BOOL reason_changed=task->folder_error!=error;
    BOOL availability_changed=SetTaskFolderAccess(task,error);
    BOOL first_check=!task->folder_checked_at||task->folder_recheck;
    task->folder_checked_at=GetTickCount64();
    task->folder_revision++;
    if(availability_changed)RefreshDesktopWidgetFolderWarning();
    if(reason_changed||availability_changed||first_check)UpdateFolderBindingStatuses(&index,1,availability_changed);
    CancelTaskListTip();InvalidateRect(g_list,NULL,FALSE);
    if(!error&&(INT_PTR)ShellExecuteW(g_window,L"open",path,NULL,NULL,SW_SHOWNORMAL)>32)return;
    const wchar_t *message=error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?
        (g_russian?L"Папка не найдена":L"Folder not found"):
        (g_russian?L"Не удалось открыть папку":L"Could not open the folder");
    ShowTaskFolderNotice(index,message,path);
}

static PWSTR ChooseTaskFolderFrom(HWND owner,const wchar_t *initial_path)
{
    IFileOpenDialog *dialog=NULL;
    if(FAILED(CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void**)&dialog))){
        MessageBoxW(owner,g_russian?L"Не удалось открыть выбор папки.":L"Could not open the folder picker.",APP_TITLE,MB_OK|MB_ICONWARNING);
        return NULL;
    }
    DWORD options=0;
    HRESULT result=dialog->lpVtbl->GetOptions(dialog,&options);
    if(SUCCEEDED(result))result=dialog->lpVtbl->SetOptions(dialog,options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    if(SUCCEEDED(result)&&g_russian){
        dialog->lpVtbl->SetTitle(dialog,L"Выбор папки");
        dialog->lpVtbl->SetOkButtonLabel(dialog,L"Выбрать папку");
    }
    if(SUCCEEDED(result)&&initial_path&&*initial_path){
        IShellItem *initial=NULL;
        if(SUCCEEDED(SHCreateItemFromParsingName(initial_path,NULL,&IID_IShellItem,(void**)&initial))){
            dialog->lpVtbl->SetFolder(dialog,initial);initial->lpVtbl->Release(initial);
        }
    }
    if(SUCCEEDED(result))result=dialog->lpVtbl->Show(dialog,owner);
    IShellItem *item=NULL;
    if(SUCCEEDED(result))result=dialog->lpVtbl->GetResult(dialog,&item);
    PWSTR path=NULL;
    if(SUCCEEDED(result))result=item->lpVtbl->GetDisplayName(item,SIGDN_FILESYSPATH,&path);
    if(item)item->lpVtbl->Release(item);
    dialog->lpVtbl->Release(dialog);
    if(FAILED(result)){CoTaskMemFree(path);return NULL;}
    return path;
}

static PWSTR ChooseTaskFolder(HWND owner){return ChooseTaskFolderFrom(owner,NULL);}

static void PickTaskFolder(const wchar_t *key,ULONGLONG scope,POINT anchor);

typedef struct {
    IDropTarget target;
    ULONG refs;
    ULONGLONG scope;
    BOOL valid_folder;
} TaskFolderDropTarget;

static BOOL g_folder_drop_registered;

static HRESULT STDMETHODCALLTYPE FolderDropQuery(IDropTarget *target,REFIID iid,void **result)
{
    if(!result)return E_POINTER;
    *result=NULL;
    if(!IsEqualIID(iid,&IID_IUnknown)&&!IsEqualIID(iid,&IID_IDropTarget))return E_NOINTERFACE;
    *result=target;
    target->lpVtbl->AddRef(target);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE FolderDropAddRef(IDropTarget *target){return ++((TaskFolderDropTarget*)target)->refs;}
static ULONG STDMETHODCALLTYPE FolderDropRelease(IDropTarget *target){return --((TaskFolderDropTarget*)target)->refs;}

static BOOL FolderDropPath(IDataObject *data,wchar_t path[TASK_FOLDER_PATH_CAP])
{
    FORMATETC format={CF_HDROP,NULL,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    STGMEDIUM medium={0};
    if(!data||FAILED(data->lpVtbl->GetData(data,&format,&medium)))return FALSE;
    HDROP drop=medium.tymed==TYMED_HGLOBAL?(HDROP)medium.hGlobal:NULL;
    UINT length=0;
    if(drop&&DragQueryFileW(drop,0xffffffff,NULL,0)==1)length=DragQueryFileW(drop,0,NULL,0);
    BOOL valid=length>0&&length<TASK_FOLDER_PATH_CAP-1&&DragQueryFileW(drop,0,path,TASK_FOLDER_PATH_CAP)==length;
    ReleaseStgMedium(&medium);
    return valid&&TaskFolderExists(path);
}

static void FolderDropHighlight(int row)
{
    int previous=g_folder_drop_row;
    if(row==previous)return;
    g_folder_drop_row=row;
    if(previous>=0)ListView_RedrawItems(g_list,previous,previous);
    if(row>=0)ListView_RedrawItems(g_list,row,row);
}

static int FolderDropRow(POINTL screen)
{
    POINT client={screen.x,screen.y};ScreenToClient(g_list,&client);
    RECT body,header;
    if(!GetClientRect(g_list,&body)||!GetWindowRect(ListView_GetHeader(g_list),&header))return -1;
    MapWindowPoints(NULL,g_list,(POINT*)&header,2);
    body.top=header.bottom;
    if(!PtInRect(&body,client))return -1;
    /* A drop can land anywhere in the row, including its trailing gutter. */
    LVHITTESTINFO hit={.pt={body.left+1,client.y}};
    int row=ListView_SubItemHitTest(g_list,&hit),index=row>=0?TaskIndexAtRow(row):-1;
    wchar_t key[17];
    return index>=0&&index<g_task_count&&TaskFolderSettingKey(g_tasks[index].key,key)?row:-1;
}

static DWORD FolderDropEffect(DWORD allowed)
{
    if(allowed&DROPEFFECT_LINK)return DROPEFFECT_LINK;
    return allowed&DROPEFFECT_COPY;
}

static HRESULT STDMETHODCALLTYPE FolderDropOver(IDropTarget *target,DWORD keys,POINTL point,DWORD *effect)
{
    (void)keys;
    TaskFolderDropTarget *state=(TaskFolderDropTarget*)target;
    if(!effect)return E_POINTER;
    DWORD allowed=FolderDropEffect(*effect);
    int row=allowed&&state->valid_folder&&state->scope==g_bookmark_identity_generation?FolderDropRow(point):-1;
    FolderDropHighlight(row);
    *effect=row>=0?allowed:DROPEFFECT_NONE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FolderDropEnter(IDropTarget *target,IDataObject *data,DWORD keys,POINTL point,DWORD *effect)
{
    TaskFolderDropTarget *state=(TaskFolderDropTarget*)target;
    wchar_t path[TASK_FOLDER_PATH_CAP];
    state->scope=g_bookmark_identity_generation;
    state->valid_folder=FolderDropPath(data,path);
    return FolderDropOver(target,keys,point,effect);
}

static HRESULT STDMETHODCALLTYPE FolderDropLeave(IDropTarget *target)
{
    ((TaskFolderDropTarget*)target)->valid_folder=FALSE;
    FolderDropHighlight(-1);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FolderDropCommit(IDropTarget *target,IDataObject *data,DWORD keys,POINTL point,DWORD *effect)
{
    (void)keys;
    if(!effect)return E_POINTER;
    TaskFolderDropTarget *state=(TaskFolderDropTarget*)target;
    DWORD allowed=FolderDropEffect(*effect);
    wchar_t path[TASK_FOLDER_PATH_CAP];
    BOOL valid=allowed&&state->valid_folder&&FolderDropPath(data,path)&&state->scope==g_bookmark_identity_generation;
    FolderDropLeave(target);
    *effect=DROPEFFECT_NONE;
    int row=valid?FolderDropRow(point):-1;
    if(row<0)return S_OK;
    int index=TaskIndexAtRow(row);
    if(SaveTaskFolder(g_tasks[index].key,path))*effect=allowed;
    else TaskFolderSaveError();
    return S_OK;
}

static IDropTargetVtbl g_folder_drop_vtable={FolderDropQuery,FolderDropAddRef,FolderDropRelease,
    FolderDropEnter,FolderDropOver,FolderDropLeave,FolderDropCommit};
static TaskFolderDropTarget g_folder_drop_target={.target={&g_folder_drop_vtable},.refs=1};
