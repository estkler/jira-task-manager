/* Real refresh, encrypted restart cache, tray sink, widget and history.
   No network, stored account, browser or desktop notifications. */
#define main comment_alert_regression_main
#include "comment_alert_test.c"
#undef main

static int revision,checks;
static BOOL mine=TRUE,reported,offline,fail_index;
static const char *owner="null";
static int timeline,expanded,details;
static BOOL deny_history;
static int status_stage;
static UINT change_mask;
static const char *changes=
    "{\"id\":\"105\",\"created\":\"2026-12-24T10:20:00.000+0300\",\"items\":[{\"field\":\"assignee\",\"from\":\"other\",\"to\":\"me\"}]},"
    "{\"id\":\"104\",\"created\":\"2026-12-24T07:10:00Z\",\"items\":[{\"fieldId\":\"assignee\",\"from\":\"me\",\"to\":\"other\",\"toString\":\"Alex\"}]},"
    "{\"id\":\"103\",\"created\":\"2026-12-24T07:00:00Z\",\"items\":[{\"field\":\"assignee\",\"from\":\"me\",\"to\":null}]}";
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
            const char *names[]={"To Do","In Review","Upload project","In Progress"};
            snprintf(fields,sizeof(fields),"\"summary\":\"Example\",\"status\":{\"id\":\"%d\",\"name\":\"%s\",\"statusCategory\":{\"key\":\"new\"}}",
                status_stage+1,names[status_stage]);
        }
        if(timeline){
            BOOL expand=wcsstr(path,L"expand=changelog")!=NULL;
            if(wcsstr(path,L"fields=summary,status"))details++;
            if(expand){expanded++;if(deny_history)return JiraCheckHttpStatus(c,403);}
            snprintf(page,sizeof(page),"{\"startAt\":0,\"total\":1,\"issues\":[{\"id\":\"42\",\"key\":\"TEST-42\","
                "\"changelog\":{\"histories\":[%s]},\"fields\":{\"updated\":\"2026-12-24T07:%02d:00Z\",%s}}]}",
                expand?changes:"",timeline-1,fields);
        }else if(!visible)strcpy_s(page,sizeof(page),"{\"startAt\":0,\"total\":0,\"issues\":[]}");
        else snprintf(page,sizeof(page),"{\"startAt\":0,\"total\":1,\"issues\":[{\"id\":\"42\",\"key\":\"TEST-42\",\"fields\":{\"updated\":\"r%d\",%s}}]}",revision,fields);
    }
    *size=strlen(page);*data=_strdup(page);return TRUE;
}

static void refresh(BOOL restart)
{
    if(restart){FreeTaskItems();JiraFreeSnapshot(&g_snapshot);}
    JiraConnection c={.port=443,.credential_stamp=23,.send=assignment_fixture,.track_assignments=g_notifications.tasks,.change_mask=change_mask};
    wcscpy_s(c.host,256,L"fixture.invalid");assert(JiraConfigureSnapshotCache(&c,g_settings_path));
    JiraSnapshot next={0},baseline={0};
    BOOL ok=restart?JiraRefreshAfterRestart(&c,&baseline,&next):JiraRefreshWithReporter(&c,&g_snapshot,&next);
    if(fail_index){assert(!ok&&!next.items);return;}
    assert(ok&&InstallSnapshotWithBaseline(&next,&baseline));
    JiraFreeSnapshot(&baseline);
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
    mine=TRUE;timeline=1;refresh(FALSE);assert(!expanded&&details==1&&notices==4);
    timeline=31;refresh(TRUE);
    assert(expanded==1&&details==2&&notices==5&&g_activity_feed.count==6);
    BOOL away=FALSE,back=FALSE;
    for(UINT i=0;i<g_activity_feed.count;i++){
        ActivityEntry *event=g_activity_feed.entries+i;
        if(!wcscmp(event->reference,L"history-104"))away=event->kind==ACTIVITY_TRANSFERRED&&
            wcsstr(event->detail,L"Alex")&&event->occurred==NativeCommentUtcTime(L"2026-12-24T07:10:00Z");
        if(!wcscmp(event->reference,L"history-105"))back=event->kind==ACTIVITY_RETURNED&&
            event->occurred==NativeCommentUtcTime(L"2026-12-24T07:20:00Z");
    }
    assert(away&&back&&wcsstr(last_notice.szInfoTitle,WidgetEventTitle(ACTIVITY_RETURNED)));
    refresh(TRUE);assert(expanded==1&&details==2&&notices==5);
    JiraInvalidateDetail(&g_snapshot,0);refresh(FALSE);assert(details==3&&expanded==1);
    timeline=35;refresh(FALSE);assert(notices==5&&expanded==2&&details==4);
    deny_history=TRUE;timeline=40;refresh(FALSE);assert(expanded==3&&details==6&&notices==5);
    g_notifications.tasks=FALSE;timeline=46;refresh(FALSE);assert(expanded==3&&details==7&&notices==5);
    status_stage=1;timeline=47;refresh(FALSE);
    int before=notices;UINT count=g_activity_feed.count;
    status_stage=2;timeline=48;fail_index=TRUE;refresh(TRUE);fail_index=FALSE;
    refresh(TRUE);
    assert(notices==before+1&&g_activity_feed.count==count+1);
    assert(g_activity_feed.entries[0].kind==ACTIVITY_STATUS&&g_activity_feed.entries[0].unread&&
        wcsstr(g_activity_feed.entries[0].detail,L"In Review → Upload project"));
    assert(NativeStatusMarksFind(&g_status_marks,L"TEST-42"));
    refresh(TRUE);refresh(FALSE);assert(notices==before+1&&g_activity_feed.count==count+1);
    JiraConnection cache={.excluded_emails=g_snapshot.comment_filter};assert(JiraConfigureSnapshotCache(&cache,g_settings_path));
    JiraItem local={.key=L"TEST-42",.status_id=L"4",.status_name=L"In Progress",.category=L"indeterminate"};
    JiraSnapshot patch=g_snapshot;patch.items=&local;patch.count=1;
    JiraSnapshotCachePatchStatuses(&cache,&patch);
    status_stage=3;timeline=49;refresh(TRUE);assert(notices==before+1&&g_activity_feed.count==count+1);
    g_notifications.statuses=FALSE;status_stage=2;timeline=50;refresh(TRUE);
    assert(notices==before+1&&g_activity_feed.count==count+1);
    deny_history=FALSE;change_mask=ALERT_FIELDS;g_notifications.rules=DefaultAlertRules();
    changes="{\"id\":\"201\",\"created\":\"2026-12-24T07:50:00.250Z\",\"author\":{\"key\":\"other\",\"displayName\":\"Alex\"},"
        "\"items\":[{\"field\":\"Component\",\"fromString\":\"Texas Poker\",\"toString\":\"Craps\"}]}";
    count=g_activity_feed.count;before=notices;
    timeline=51;refresh(TRUE);
    assert(g_activity_feed.count==count+1&&notices==before&&TaskHasFieldAlert(L"TEST-42"));
    BOOL found=FALSE;
    for(UINT i=0;i<g_activity_feed.count;i++){
        ActivityEntry *e=g_activity_feed.entries+i;
        if(e->kind!=ACTIVITY_FIELD)continue;
        assert(e->unread&&wcsstr(e->detail,L"Texas Poker → Craps · Alex"));
        assert(e->occurred==NativeCommentUtcTime(L"2026-12-24T07:50:00.250Z"));found=TRUE;
    }
    assert(found);refresh(FALSE);assert(g_activity_feed.count==count+1);
    g_notifications.rules.disabled|=ALERT_BIT(ALERT_REPORTER);
    changes="{\"id\":\"202\",\"created\":\"2026-12-24T07:50:30Z\",\"items\":["
        "{\"fieldId\":\"summary\",\"fromString\":\"Before\",\"toString\":\"After\"},{\"field\":\"reporter\"}]}";
    timeline=52;refresh(FALSE);
    assert(notices==before+1&&!g_sound_pending_until&&g_activity_feed.count==count+2);
    assert(wcsstr(last_notice.szInfo,L"Before → After"));
    changes="{\"id\":\"203\",\"created\":\"2026-12-24T07:51:30Z\",\"author\":{\"key\":\"me\"},"
        "\"items\":[{\"fieldId\":\"description\",\"toString\":\"private text\"}]}";
    timeline=53;refresh(FALSE);assert(notices==before+1&&g_activity_feed.count==count+3);
    changes="{\"id\":\"204\",\"created\":\"2026-12-24T07:52:30Z\",\"items\":[{\"field\":\"duedate\"},"
        "{\"field\":\"attachment\"},{\"field\":\"priority\"},{\"field\":\"labels\"},{\"field\":\"Target start\"}]}";
    timeline=54;refresh(FALSE);assert(notices==before+2&&g_sound_pending_until&&g_activity_feed.count==count+8);
    assert(ActivityLoad(&history,g_activity_path));found=FALSE;
    for(UINT i=0;i<history.count;i++)if(!wcscmp(history.entries[i].reference,L"edit-203-0")){
        assert(!history.entries[i].unread&&!wcsstr(history.entries[i].detail,L"private text"));found=TRUE;
    }
    assert(found);ActivityFree(&history);
    assert(JiraSnapshotCacheRemove(g_settings_path));DeleteFileW(g_activity_path);DeleteFileW(g_settings_path);
    FreeTaskItems();JiraFreeSnapshot(&g_snapshot);ActivityFree(&g_activity_feed);
    puts("Assignment alerts: removal, transfer, return, restart, retry, privacy, preferences and history passed");
    return 0;
}
