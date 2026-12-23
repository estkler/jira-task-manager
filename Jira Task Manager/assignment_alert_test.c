/* Real refresh, encrypted restart cache, tray sink, widget and history.
   No network, stored account, browser or desktop notifications. */
#define main comment_alert_regression_main
#include "comment_alert_test.c"
#undef main

static int revision,checks;
static BOOL mine=TRUE,reported,offline,fail_index;
static const char *owner="null";
static BOOL assignment_fixture(JiraConnection *c,const wchar_t *method,const wchar_t *path,const char *body,char **data,size_t *size)
{
    assert(!wcscmp(method,L"GET")&&!body);
    char page[2048],fields[1200];BOOL visible=TRUE;
    if(wcsstr(path,L"/myself"))strcpy_s(page,sizeof(page),"{\"displayName\":\"Tester\",\"key\":\"me\"}");
    else{
        if(wcsstr(path,L"fields=updated,assignee,reporter")){
            if(fail_index)return FALSE;
            visible=mine||reported;
            snprintf(fields,sizeof(fields),"\"assignee\":%s,\"reporter\":%s",
                mine?"{\"key\":\"me\"}":owner,reported?"{\"key\":\"me\"}":"null");
        }else if(wcsstr(path,L"fields=assignee,summary,updated")){
            checks++;assert(wcsstr(path,L"id%20in%20(42)"));
            if(offline)return FALSE;
            visible=owner!=NULL;
            snprintf(fields,sizeof(fields),"\"summary\":\"Example\",\"assignee\":%s",owner?owner:"null");
        }else{
            assert(wcsstr(path,L"fields=summary,status,updated,comment"));
            strcpy_s(fields,sizeof(fields),"\"summary\":\"Example\",\"status\":{\"id\":\"1\",\"name\":\"To Do\",\"statusCategory\":{\"key\":\"new\"}}");
        }
        if(!visible)strcpy_s(page,sizeof(page),"{\"startAt\":0,\"total\":0,\"issues\":[]}");
        else snprintf(page,sizeof(page),"{\"startAt\":0,\"total\":1,\"issues\":[{\"id\":\"42\",\"key\":\"TEST-42\",\"fields\":{\"updated\":\"r%d\",%s}}]}",revision,fields);
    }
    *size=strlen(page);*data=_strdup(page);return TRUE;
}

static void refresh(BOOL restart)
{
    if(restart){FreeTaskItems();JiraFreeSnapshot(&g_snapshot);}
    JiraConnection c={.port=443,.credential_stamp=23,.send=assignment_fixture,.track_assignments=g_notifications.tasks};
    wcscpy_s(c.host,256,L"fixture.invalid");assert(JiraConfigureSnapshotCache(&c,g_settings_path));
    JiraSnapshot next={0};
    BOOL ok=JiraRefreshWithReporter(&c,&g_snapshot,&next);
    if(fail_index){assert(!ok&&!next.items);return;}
    assert(ok&&InstallSnapshot(&next));
    ProjectWidgetActivity();
}
int main(void)
{
    g_instance=GetModuleHandleW(NULL);g_dpi=96;g_russian=TRUE;g_tab=1;
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};assert(InitCommonControlsEx(&common));
    g_window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,30000,30000,740,550,NULL,NULL,g_instance,NULL);assert(g_window);CreateControls();
    wchar_t temporary[MAX_PATH];assert(GetTempPathW(MAX_PATH,temporary));assert(GetTempFileNameW(temporary,L"asg",0,g_settings_path));
    refresh(FALSE);refresh(FALSE);assert(!notices&&!checks&&!g_activity_feed.count);
    fail_index=TRUE;mine=FALSE;revision++;refresh(FALSE);assert(!checks&&!notices);
    fail_index=FALSE;offline=TRUE;refresh(TRUE);assert(checks==1&&!notices&&!g_snapshot.count);
    offline=FALSE;refresh(TRUE);assert(checks==2&&notices==1&&g_widget_activity_count==1);
    assert(g_activity_feed.entries[0].kind==ACTIVITY_UNASSIGNED&&wcsstr(last_notice.szInfoTitle,L"С вас снята"));
    assert(wcsstr(last_notice.szInfo,L"TEST-42")&&wcsstr(last_notice.szInfo,L"Example"));
    refresh(FALSE);assert(checks==2&&notices==1);
    mine=TRUE;revision++;refresh(TRUE);assert(notices==2&&g_activity_feed.entries[0].kind==ACTIVITY_RETURNED);
    assert(g_activity_feed.count==2&&!g_tasks[0].is_new);
    reported=TRUE;mine=FALSE;revision++;owner="{\"key\":\"other\",\"displayName\":\"Alex\"}";
    g_russian=FALSE;refresh(FALSE);assert(notices==3&&checks==3&&g_snapshot.count==1&&g_snapshot.items[0].reported_by_me);
    assert(g_activity_feed.entries[0].kind==ACTIVITY_TRANSFERRED&&wcsstr(last_notice.szInfo,L"Alex")&&wcsstr(last_notice.szInfoTitle,L"reassigned"));
    refresh(FALSE);assert(notices==3&&checks==3);
    reported=FALSE;refresh(FALSE);assert(notices==3&&checks==3);
    mine=TRUE;revision++;refresh(FALSE);assert(notices==4&&g_widget_activity_count==4);
    ActivityFeed history={0};assert(ActivityLoad(&history,g_activity_path)&&history.count==4);
    assert(history.entries[0].kind==ACTIVITY_RETURNED&&wcsstr(history.entries[1].detail,L"Alex"));ActivityFree(&history);
    mine=FALSE;owner=NULL;revision++;refresh(FALSE); /* Not visible in the verification query. */
    mine=TRUE;revision++;refresh(FALSE);assert(notices==4&&checks==4);
    mine=FALSE;owner="{\"displayName\":\"No identity\"}";revision++;refresh(FALSE);
    owner="{\"key\":\"me\"}";refresh(FALSE);mine=TRUE;refresh(FALSE);assert(notices==4&&checks==6);
    mine=FALSE;owner="null";g_notifications.tasks=FALSE;refresh(FALSE);
    g_notifications.tasks=TRUE;refresh(FALSE);assert(notices==4&&checks==6);
    assert(JiraSnapshotCacheRemove(g_settings_path));DeleteFileW(g_activity_path);DeleteFileW(g_settings_path);
    FreeTaskItems();JiraFreeSnapshot(&g_snapshot);ActivityFree(&g_activity_feed);
    puts("Assignment alerts: removal, transfer, return, restart, retry, privacy, preferences and history passed");
    return 0;
}
