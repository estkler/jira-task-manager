/* Main-thread notification history, isolated by the Jira server and account. */
static ActivityFeed g_activity_feed;
static ULONGLONG g_activity_checked,g_activity_saved_stamp;
static wchar_t g_activity_path[MAX_PATH];
static BOOL g_activity_dirty,g_activity_load_failed;
static BOOL g_activity_update_checked;
static UpdateVersion g_activity_latest_update;

static UINT g_widget_activity_rows[ACTIVITY_RECENT_LIMIT],g_widget_activity_count;
/* History only grows within an account. A bell click hides this batch, not future events. */
static UINT g_widget_collapsed_at;
/* Each pair of events can add a heading and a mark-read action. */
typedef struct WidgetFeedRow { UINT index,count; BOOL child,mark,folded; } WidgetFeedRow;
static WidgetFeedRow g_widget_rows[2*ACTIVITY_RECENT_LIMIT];
static UINT g_widget_row_count,g_widget_projected_count;
static BOOL g_widget_reveal_batch,g_widget_fit_batch;

static BOOL TaskHasFieldAlert(const wchar_t *key)
{
    for(UINT i=0;i<g_widget_activity_count;i++){
        UINT at=g_widget_activity_rows[i];
        if(at>=g_activity_feed.count)continue;
        const ActivityEntry *e=g_activity_feed.entries+at;
        if(e->kind==ACTIVITY_FIELD&&e->unread&&!_wcsicmp(e->key,key))return TRUE;
    }
    return FALSE;
}

static BOOL RecordFieldChange(const JiraFieldChange *change,ULONGLONG detected,FieldAlerts *alerts)
{
    int category=change->category;
    if(category<ALERT_DUE||category>=ALERT_COUNT||!AlertEnabled(&g_notifications,category))return FALSE;
    ActivityEntry e={.detected=detected,.occurred=change->occurred,.kind=ACTIVITY_FIELD,.unread=!change->own};
    wcscpy_s(e.key,80,change->key);wcscpy_s(e.reference,80,change->revision);
    const wchar_t *label=AlertName(category,g_russian);
    if(category==ALERT_PLAN)label=change->edge==1?(g_russian?L"Начало по плану":L"Planned start"):
        (g_russian?L"Конец по плану":L"Planned end");
    const wchar_t *from=change->before,*to=change->after;
    if(*from||*to)
        swprintf(e.detail,192,L"%ls · %ls → %ls",label,*from?from:L"—",*to?to:L"—");
    else swprintf(e.detail,192,g_russian?L"Изменено поле «%ls»":L"Edited field “%ls”",label);
    if(*change->author){
        wcscat_s(e.detail,192,L" · ");wcsncat_s(e.detail,192,change->author,_TRUNCATE);
    }
    if(!ActivityInsert(&g_activity_feed,&e))return FALSE;
    if(e.unread){
        alerts->unread=TRUE;
        int mode=AlertMode(g_notifications.rules,category);
        if(mode){
            if(!alerts->count||(mode==2&&!alerts->sound))alerts->first=e;
            alerts->count++;alerts->sound|=mode==2;
        }
    }
    return TRUE;
}

static void GroupWidgetActivity(void)
{
    BOOL used[ACTIVITY_RECENT_LIMIT]={0};
    UINT folded[ACTIVITY_RECENT_LIMIT/2],folded_count=0;
    /* History indices stay stable across redraws and reads, but not insertions. */
    if(g_widget_projected_count==g_activity_feed.count){
        for(UINT i=0;i<g_widget_row_count;i++)
            if(g_widget_rows[i].folded)folded[folded_count++]=g_widget_rows[i].index;
    }else{
        g_widget_projected_count=g_activity_feed.count;
        g_widget_reveal_batch=g_widget_fit_batch=g_widget_activity_count>0;
    }
    g_widget_row_count=0;
    for(UINT i=0;i<g_widget_activity_count;i++){
        if(used[i])continue;
        UINT index=g_widget_activity_rows[i];
        const ActivityEntry *head=&g_activity_feed.entries[index];
        WidgetFeedRow *row=&g_widget_rows[g_widget_row_count++];
        *row=(WidgetFeedRow){.index=index,.count=1};
        if(!head->key[0]||head->kind==ACTIVITY_UPDATE)continue;
        UINT members[ACTIVITY_RECENT_LIMIT]={index};
        for(UINT j=i+1;j<g_widget_activity_count;j++){
            UINT next=g_widget_activity_rows[j];
            const ActivityEntry *item=&g_activity_feed.entries[next];
            if(item->kind!=ACTIVITY_UPDATE&&!_wcsicmp(head->key,item->key)){
                members[row->count++]=next;used[j]=TRUE;
            }
        }
        if(row->count<2)continue;
        for(UINT j=0;j<folded_count;j++)if(folded[j]==index)row->folded=TRUE;
        if(row->folded)continue;
        for(UINT j=0;j<row->count;j++)
            g_widget_rows[g_widget_row_count++]=(WidgetFeedRow){.index=members[j],.child=TRUE};
        g_widget_rows[g_widget_row_count++]=(WidgetFeedRow){.index=index,.mark=TRUE};
    }
}

static void ProjectWidgetActivity(void)
{
    UpdateVersion current={0},latest={0};
    UpdateParseVersion(APP_VERSION,&current);
    if(g_activity_update_checked)latest=g_activity_latest_update;
    else for(UINT i=0;i<g_activity_feed.count;i++){
        const ActivityEntry *entry=&g_activity_feed.entries[i];
        UpdateVersion version;
        if(entry->kind==ACTIVITY_UPDATE&&UpdateParseVersion(entry->reference,&version)&&
            UpdateCompareVersion(version,latest)>0)latest=version;
    }
    BOOL has_update=UpdateCompareVersion(latest,current)>0;
    g_widget_activity_count=0;
    for(UINT i=0;i<g_activity_feed.count&&g_widget_activity_count<ACTIVITY_RECENT_LIMIT;i++){
        const ActivityEntry *entry=&g_activity_feed.entries[i];
        if(!entry->unread)continue;
        if(entry->kind==ACTIVITY_UPDATE){
            UpdateVersion version;
            if(!has_update||!UpdateParseVersion(entry->reference,&version)||UpdateCompareVersion(version,latest))continue;
            has_update=FALSE;
        }
        g_widget_activity_rows[g_widget_activity_count++]=i;
    }
    GroupWidgetActivity();
}

static void SaveActivityHistory(void)
{
    if(g_activity_dirty&&!g_activity_load_failed&&ActivitySave(&g_activity_feed,g_activity_path))g_activity_dirty=FALSE;
}

static ULONGLONG ActivityScopeHash(ULONGLONG hash,const wchar_t *text)
{
    for(;*text;text++){hash^=(WORD)*text;hash*=1099511628211ULL;}
    return (hash^0xff)*1099511628211ULL;
}

static void SelectActivityHistory(ULONGLONG hash)
{
    if(!g_settings_path[0])return;
    wchar_t path[MAX_PATH],legacy[MAX_PATH];
    int size=swprintf(path,_countof(path),L"%ls.history-%016llx.bin",g_settings_path,hash);
    if(size<0||size>=_countof(path)||!wcscmp(path,g_activity_path))return;
    g_activity_reveal_key[0]=g_activity_pulse_key[0]=0;
    g_widget_collapsed_at=0;
    g_widget_projected_count=g_widget_row_count=0;
    g_widget_reveal_batch=g_widget_fit_batch=FALSE;
    SaveActivityHistory();
    wcscpy_s(g_activity_path,_countof(g_activity_path),path);
    ActivityFree(&g_activity_feed);
    g_activity_checked=0;g_activity_dirty=FALSE;g_activity_load_failed=FALSE;
    DWORD attributes=GetFileAttributesW(path);
    DWORD error=attributes==INVALID_FILE_ATTRIBUTES?GetLastError():ERROR_SUCCESS;
    if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND){
        /* Leave the previous version's file available if the executable is rolled back. */
        swprintf(legacy,_countof(legacy),L"%ls.activity-%016llx.bin",g_settings_path,hash);
        attributes=GetFileAttributesW(legacy);
        error=attributes==INVALID_FILE_ATTRIBUTES?GetLastError():ERROR_SUCCESS;
        if(error!=ERROR_FILE_NOT_FOUND&&error!=ERROR_PATH_NOT_FOUND){
            g_activity_load_failed=!ActivityLoad(&g_activity_feed,legacy);
            g_activity_dirty=!g_activity_load_failed;
            SaveActivityHistory();
        }
    }else g_activity_load_failed=!ActivityLoad(&g_activity_feed,path);
    for(UINT i=0;i<g_activity_feed.count;i++){
        ActivityEntry *entry=&g_activity_feed.entries[i];
        if(entry->kind!=ACTIVITY_STATUS)continue;
        wchar_t *arrow=wcsstr(entry->detail,L" → ");
        if(!arrow)continue;
        wchar_t previous[128],current[128];
        size_t length=min((size_t)(arrow-entry->detail),_countof(previous)-1);
        wmemcpy(previous,entry->detail,length);previous[length]=0;
        wcsncpy_s(current,_countof(current),arrow+3,_TRUNCATE);
        JiraNormalizeStatusName(previous,NULL);
        JiraNormalizeStatusName(current,NULL);
        swprintf(entry->detail,_countof(entry->detail),L"%.88ls → %.88ls",previous,current);
    }
    RefreshDesktopWidgetFeed();
}

static void SetActivityScope(const JiraSnapshot *snapshot)
{
    if(!snapshot){WeekScope(0);g_activity_saved_stamp=0;SelectActivityHistory(0);return;}
    const JiraUserIdentity *identity=&snapshot->identity;
    const wchar_t *account=identity->account_id[0]?identity->account_id:
        identity->key[0]?identity->key:identity->name[0]?identity->name:snapshot->account;
    ULONGLONG hash=ActivityScopeHash(ActivityScopeHash(1469598103934665603ULL,snapshot->server),account);
    SelectActivityHistory(hash);
    if(snapshot==&g_snapshot&&snapshot->server[0]&&account[0])WeekScope(hash);
    if(snapshot->credential_stamp&&snapshot->credential_stamp!=g_activity_saved_stamp){
        wchar_t value[40];
        swprintf(value,_countof(value),L"%016llx,%016llx",snapshot->credential_stamp,hash);
        if(WritePrivateProfileStringW(L"DesktopWidget",L"ActivityScope",value,g_settings_path))
            g_activity_saved_stamp=snapshot->credential_stamp;
    }
}

static void RestoreActivityScope(void)
{
    ULONGLONG credential_stamp=JiraSavedCredentialStamp(),stamp=0,hash=0;
    wchar_t value[40],extra;
    GetPrivateProfileStringW(L"DesktopWidget",L"ActivityScope",L"",value,_countof(value),g_settings_path);
    if(credential_stamp&&swscanf(value,L"%16llx,%16llx%lc",&stamp,&hash,&extra)==2&&stamp==credential_stamp&&hash){
        g_activity_saved_stamp=stamp;SelectActivityHistory(hash);
    }else SetActivityScope(NULL);
}

static void StageJiraActivity(ActivityFeed *batch,ActivityKind kind,const JiraItem *item,
    const wchar_t *previous,ULONGLONG detected)
{
    ActivityEntry entry={.kind=kind,.unread=TRUE,.detected=detected};
    wcscpy_s(entry.key,_countof(entry.key),item->key);
    if(kind==ACTIVITY_STATUS)
        swprintf(entry.detail,_countof(entry.detail),L"%.88ls → %.88ls",previous,item->status_name);
    else wcsncpy_s(entry.detail,_countof(entry.detail),item->summary,_TRUNCATE);
    if(kind==ACTIVITY_COMMENT){
        wcscpy_s(entry.reference,_countof(entry.reference),item->latest_comment_id);
        entry.occurred=NativeCommentUtcTime(item->latest_comment_created);
    }
    if(kind==ACTIVITY_TASK)wcscpy_s(entry.reference,_countof(entry.reference),item->key);
    ActivityInsert(batch,&entry);
}

typedef struct JiraActivityBatch {
    ActivityFeed feed;
    ULONGLONG detected;
} JiraActivityBatch;

static void StageStatusActivity(void *context,const JiraItem *item,const wchar_t *previous)
{
    JiraActivityBatch *batch=context;
    StageJiraActivity(&batch->feed,ACTIVITY_STATUS,item,previous,batch->detected);
}

static void RecordAvailableAppVersion(UpdateVersion version)
{
    if(!g_activity_path[0])SetActivityScope(NULL);
    ActivityEntry entry={.kind=ACTIVITY_UPDATE,.unread=TRUE,.occurred=CurrentFileTime()};
    swprintf(entry.reference,_countof(entry.reference),L"%lu.%lu.%lu",version.major,version.minor,version.patch);
    if(ActivityInsert(&g_activity_feed,&entry)){
        g_activity_dirty=TRUE;
        SaveActivityHistory();
    }
    RefreshDesktopWidgetFeed();
}
