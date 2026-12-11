/* Local task marks use the same account-scoped store as the original bookmarks. */
typedef struct {
    BookmarkKeySet keys;
    ULONGLONG identity,dimming;
} TaskMarkTarget;

static TaskMarkTarget TaskMarkCapture(int row)
{
    TaskMarkTarget target={.identity=g_bookmark_identity_generation,.dimming=g_dimmed_generation};
    BOOL all=row<0;
    BOOL group=!all&&(ListView_GetItemState(g_list,row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
    int capacity=all?ListView_GetItemCount(g_list):group?(int)ListView_GetSelectedCount(g_list):1;
    if(capacity<=0)return target;
    target.keys.keys=calloc((size_t)capacity,sizeof(*target.keys.keys));
    if(!target.keys.keys)return target;
    if(!all&&!group){
        int index=TaskIndexAtRow(row);
        if(index>=0&&!wcscpy_s(target.keys.keys[0],BOOKMARK_KEY_CHARS,g_tasks[index].key))target.keys.count=1;
        return target;
    }
    for(int i=all?0:ListView_GetNextItem(g_list,-1,LVNI_SELECTED);i>=0&&target.keys.count<capacity;
        i=all?i+1:ListView_GetNextItem(g_list,i,LVNI_SELECTED)){
        if(all&&i>=capacity)break;
        int index=TaskIndexAtRow(i);
        if(index>=0&&!wcscpy_s(target.keys.keys[target.keys.count],BOOKMARK_KEY_CHARS,g_tasks[index].key))target.keys.count++;
    }
    return target;
}

static NativeBookmarks *TaskMarkModel(NativeTaskMarkStore store)
{
    if(store==TASK_MARK_BOOKMARKS)return g_bookmark_ready?&g_bookmarks:NULL;
    if(store==TASK_MARK_DIMMED)return g_dimmed_ready?&g_dimmed:NULL;
    return g_pin_ready?&g_pinned:NULL;
}

static BOOL TaskMarkEligible(NativeTaskMarkStore store,const wchar_t *key)
{
    if(store!=TASK_MARK_DIMMED)return TRUE;
    int index=TaskByKey(key);
    return index>=0&&!g_tasks[index].active;
}

static int TaskMarkCounts(NativeTaskMarkStore store,const TaskMarkTarget *target,int *eligible)
{
    *eligible=0;
    NativeBookmarks *model=TaskMarkModel(store);
    if(!model)return 0;
    int marked=0;
    for(int i=0;i<target->keys.count;i++){
        const wchar_t *key=target->keys.keys[i];
        if(!TaskMarkEligible(store,key))continue;
        (*eligible)++;
        if(NativeBookmarksContains(model,key))marked++;
    }
    return marked;
}

static const wchar_t *TaskMarkLabel(NativeTaskMarkStore store,BOOL remove)
{
    if(store==TASK_MARK_PINNED)return remove?(g_russian?L"Открепить":L"Unpin"):(g_russian?L"Закрепить":L"Pin");
    if(store==TASK_MARK_DIMMED)return remove?(g_russian?L"Обычный вид":L"Normal appearance"):(g_russian?L"Приглушить":L"Dim");
    return remove?(g_russian?L"Убрать из избранного":L"Remove from favorites"):(g_russian?L"В избранное":L"Add to favorites");
}

static BOOL TaskMarkApply(NativeTaskMarkStore store,const TaskMarkTarget *target,BOOL value)
{
    NativeBookmarks *model=TaskMarkModel(store);
    if(!model||model->editing)return FALSE;
    BOOL showing=model->showing,started=FALSE;
    for(int i=0;i<target->keys.count;i++){
        const wchar_t *key=target->keys.keys[i];
        if(!TaskMarkEligible(store,key)||NativeBookmarksContains(model,key)==value)continue;
        if(!started&&!NativeBookmarksBegin(model))return FALSE;
        started=TRUE;
        if(!NativeBookmarksSet(model,key,value)){NativeBookmarksCancel(model);return FALSE;}
    }
    if(!started)return TRUE;
    if(!NativeTaskMarksCommit(model,g_settings_path,g_bookmark_server,g_bookmark_account,store)){
        NativeBookmarksCancel(model);return FALSE;
    }
    model->showing=store==TASK_MARK_BOOKMARKS&&showing&&model->saved.count>0;
    return TRUE;
}

static BOOL TaskMarkTargetCurrent(const TaskMarkTarget *target)
{
    return target->identity==g_bookmark_identity_generation&&target->dimming==g_dimmed_generation;
}

static void TaskMarksRefresh(void)
{
    BOOL preserve=g_preserve_popover_refresh;
    g_preserve_popover_refresh=TRUE;RefreshTaskList();g_preserve_popover_refresh=preserve;
    RepositionTaskPopover();UpdateLastUpdated();
}

static void TaskMarkError(void)
{
    MessageBoxW(g_window,g_russian?L"Не удалось сохранить все изменения отметок. Проверьте доступ к папке данных.":
        L"Could not save all changes to task marks. Check access to the data folder.",APP_TITLE,MB_OK|MB_ICONWARNING);
}

static void TaskMarkToggle(NativeTaskMarkStore store,const TaskMarkTarget *target)
{
    int eligible=0,marked=TaskMarkCounts(store,target,&eligible);
    if(!eligible||!TaskMarkTargetCurrent(target))return;
    if(!TaskMarkApply(store,target,marked!=eligible)){TaskMarkError();return;}
    if(store==TASK_MARK_DIMMED){
        RowLiftClear(FALSE);SortTaskList();
        g_hover_row=-1;g_hover_status=g_hover_key=g_hover_title=g_hover_note=g_hover_comment=FALSE;
        g_pressed_indicator_task=-1;g_pressed_indicator_kind=0;
        RepositionTaskPopover();InvalidateRect(g_list,NULL,FALSE);
    }else TaskMarksRefresh();
}

static void ToggleQuickTaskMark(int row,NativeTaskMarkStore store)
{
    TaskMarkTarget target=TaskMarkCapture(row);
    TaskMarkToggle(store,&target);
    free(target.keys.keys);
}

static void ApplyTaskMarkDrag(NativeTaskMarkStore store,int first,int last,BOOL value)
{
    TaskMarkTarget target={.identity=g_bookmark_identity_generation,.dimming=g_dimmed_generation};
    target.keys.keys=calloc((size_t)(last-first+1),sizeof(*target.keys.keys));
    if(!target.keys.keys){TaskMarkError();return;}
    for(int row=first;row<=last;row++){
        int index=TaskIndexAtRow(row);
        if(index>=0&&index<g_task_count&&!wcscpy_s(target.keys.keys[target.keys.count],BOOKMARK_KEY_CHARS,g_tasks[index].key))
            target.keys.count++;
    }
    BOOL applied=TaskMarkApply(store,&target,value);
    free(target.keys.keys);
    if(applied)TaskMarksRefresh();else TaskMarkError();
}

static void ShowTaskListBackgroundMenu(POINT point)
{
    if(g_bookmarks.editing)return;
    TaskMarkTarget target=TaskMarkCapture(-1);
    const UINT commands[]={IDM_MARK_RESET_FAVORITES,IDM_MARK_RESET_DIMMED,IDM_MARK_RESET_PINNED};
    unsigned available=0;HMENU menu=CreateNativeMenu();
    BOOL show_create=g_reported_scope;
    if(show_create)AddNativeMenuItem(menu,MF_STRING,IDM_CREATE_ISSUE,g_russian?L"Создать задачу":L"Create issue");
    for(int i=0;i<_countof(commands);i++){
        int eligible,marked=TaskMarkCounts((NativeTaskMarkStore)i,&target,&eligible);
        if(!marked)continue;
        if(!available&&show_create)AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
        available|=1u<<i;
        const wchar_t *title=i==TASK_MARK_DIMMED?(g_russian?L"Снять приглушение":L"Clear dimming"):
            i==TASK_MARK_PINNED?(g_russian?L"Снять закрепление":L"Clear pins"):TaskMarkLabel(TASK_MARK_BOOKMARKS,TRUE);
        wchar_t label[96];swprintf(label,_countof(label),L"%ls (%d)",title,marked);
        AddNativeMenuItem(menu,MF_STRING,commands[i],label);
    }
    if(!available&&!show_create){DestroyNativeMenu(menu);free(target.keys.keys);return;}
    if(available&(available-1)){
        AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
        AddNativeMenuItem(menu,MF_STRING,IDM_MARK_RESET_ALL,g_russian?L"Сбросить все отметки…":L"Clear all marks…");
    }
    MarkNativeMenuPlain(menu);
    UINT command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,g_window,NULL);
    DestroyNativeMenu(menu);
    if(command==IDM_CREATE_ISSUE&&show_create){
        free(target.keys.keys);
        OpenJiraCreateIssue();
        return;
    }
    unsigned requested=0;
    for(int i=0;i<_countof(commands);i++)if(command==commands[i])requested=1u<<i;
    if(command==IDM_MARK_RESET_ALL&&TaskMarkTargetCurrent(&target)&&
        MessageBoxW(g_window,g_russian?L"Сбросить закрепление, приглушение и избранное у видимых задач?":
            L"Clear pins, dimming and favorites for the visible tasks?",APP_TITLE,MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES)
        requested=available;
    if((requested&available)&&TaskMarkTargetCurrent(&target)){
        BOOL saved=TRUE;
        for(int i=0;i<_countof(commands);i++)if((requested&available&(1u<<i))&&!TaskMarkApply((NativeTaskMarkStore)i,&target,FALSE))saved=FALSE;
        TaskMarksRefresh();
        if(!saved)TaskMarkError();
    }
    free(target.keys.keys);
}
