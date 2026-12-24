/* A read-only batch gets its own connection and an immutable list of revisions.
   Only the UI thread owns the cache. Neither tokens nor raw histories are saved. */
#define WM_WEEK_HISTORY (WM_APP+94)
typedef struct WeekRequest {
    HWND owner;
    ULONGLONG scope;
    JiraSnapshot account;
    int count;
    volatile LONG cancel;
    JiraWorkHistory items[];
} WeekRequest;
static WeekRequest *g_history_request;
static JiraWorkHistory *g_work_cache;
static int g_work_size;
static ULONGLONG g_work_scope;
static ULONGLONG g_work_retry;
static DWORD WINAPI WeekWorker(void *data)
{
    WeekRequest *r=data;JiraConnection c;
    if(JiraConnect(&c)){
        if(JiraSeedAccount(&c,&r->account)){
            c.cancelled=&r->cancel;c.read_deadline=GetTickCount64()+30000;
            for(int i=0;i<r->count&&!InterlockedCompareExchange(&r->cancel,0,0);i+=20){
                if(!JiraReadWorkHistory(&c,r->items+i,min(20,r->count-i)))break;
            }
        }
        JiraDisconnect(&c);
    }
    if(InterlockedCompareExchange(&g_jira_closing,0,0)||!PostMessageW(r->owner,WM_WEEK_HISTORY,0,(LPARAM)r))
        free(r);
    return 0;
}
static void WeekClearHistory(void)
{
    if(g_history_request){InterlockedExchange(&g_history_request->cancel,1);g_history_request=NULL;}
    free(g_work_cache);g_work_cache=NULL;g_work_size=0;g_work_scope=0;g_work_retry=0;
}
static BOOL WeekMatches(const JiraWorkHistory *h,int i)
{
    if(i<0||i>=g_snapshot.count||!g_snapshot.items)return FALSE;
    const JiraItem *t=g_snapshot.items+i;
    return t->assigned_to_me&&h->id[0]&&!wcscmp(t->id,h->id)&&!wcscmp(t->updated,h->updated)&&!wcscmp(t->status_id,h->status);
}
static int WeekSnapshotIndex(int task)
{
    if(task<0||task>=g_task_count||!g_snapshot.items)return -1;
    int i=g_tasks[task].snapshot_index;
    return i>=0&&i<g_snapshot.count&&!_wcsicmp(g_tasks[task].key,g_snapshot.items[i].key)?i:-1;
}
static const JiraWorkHistory *WeekHistory(int task)
{
    int i=WeekSnapshotIndex(task);
    if(i<0||i>=g_work_size||g_work_scope!=g_clock.header.scope)return NULL;
    const JiraWorkHistory *h=g_work_cache+i;
    return h->complete&&WeekMatches(h,i)?h:NULL;
}
static void WeekReceive(WeekRequest *r)
{
    if(g_history_request==r){
        g_history_request=NULL;
        g_work_retry=GetTickCount64()+60000;
        if(r->scope==g_clock.header.scope&&g_work_scope==r->scope){
            for(int j=0;j<r->count;j++){
                JiraWorkHistory *h=r->items+j;int i=h->index;
                if(i>=g_work_size||!WeekMatches(h,i))continue;
                g_work_cache[i]=*h;
            }
        }
        RefreshWeek();
    }
    free(r);
}
static void WeekEnsureHistory(void)
{
    ULONGLONG scope=g_clock.header.scope;
    if(scope!=g_work_scope||g_work_size!=g_snapshot.count)WeekClearHistory();
    if(!scope||!g_snapshot.credential_stamp||!g_snapshot.items||g_snapshot.count!=g_task_count||
       !g_task_count||g_history_request||g_jira_stale||g_allow_close||g_update_handoff)return;
    if(!g_work_cache){
        g_work_cache=calloc(g_task_count,sizeof(*g_work_cache));if(!g_work_cache)return;
        g_work_size=g_task_count;g_work_scope=scope;
    }
    WeekRequest *r=NULL;
    for(int task=0;task<g_task_count;task++){
        int i=WeekSnapshotIndex(task);if(i<0||!g_tasks[task].assigned_to_me)continue;
        const JiraItem *t=g_snapshot.items+i;
        if(!t->assigned_to_me||!t->id[0])continue;
        if(WeekMatches(g_work_cache+i,i)&&(g_work_cache[i].complete||GetTickCount64()<g_work_retry))continue;
        if(!IsDoneStatus(g_tasks[task].status)||g_tasks[task].resolved_utc)continue;
        if(!r){
            r=calloc(1,sizeof(*r)+g_task_count*sizeof(*r->items));if(!r)return;
            r->owner=g_window;r->scope=scope;
            r->account.credential_stamp=g_snapshot.credential_stamp;r->account.identity=g_snapshot.identity;
            wcscpy_s(r->account.account,256,g_snapshot.account);wcscpy_s(r->account.server,800,g_snapshot.server);
        }
        JiraWorkHistory *h=&r->items[r->count++];h->index=i;
        wcscpy_s(h->id,80,t->id);wcscpy_s(h->status,80,t->status_id);wcscpy_s(h->updated,80,t->updated);
    }
    if(!r)return;
    HANDLE thread=CreateThread(NULL,0,WeekWorker,r,0,NULL);
    if(!thread){free(r);return;}
    g_history_request=r;CloseHandle(thread);
}
