/* Transactional membership index + changed detail batches. Included by native_jira.c. */
static BOOL RefreshIssueId(const wchar_t *id)
{
    size_t length=wcslen(id);if(!length||length>20)return FALSE;
    for(size_t i=0;i<length;i++)if(id[i]<L'0'||id[i]>L'9')return FALSE;return TRUE;
}
#include "native_jira_assignments.h"

/* Numeric custom field IDs are specific to a Jira installation. Resolve the
   two Advanced Roadmaps schema types once per verified account/session. */
static void LoadPlanFields(JiraConnection *c,JiraPlanFields *fields)
{
    if(fields->checked)return;
    char *data=NULL;size_t length=0;NJDoc doc={0};
    ULONGLONG deadline=c->read_deadline;
    if(!deadline)c->read_deadline=GetTickCount64()+6000;
    BOOL ok=request(c,L"GET",L"/rest/api/2/field",NULL,&data,&length);
    c->read_deadline=deadline;
    if(ok&&nj_parse(&doc,data,length)&&doc.tokens[0].kind==NJ_ARRAY){
        fields->checked=TRUE;
        for(int i=1;i<doc.tokens[0].next;i=doc.tokens[i].next){
            wchar_t type[128],id[36];
            if(!field(&doc,nj_get(&doc,i,"schema"),"custom",type,_countof(type))||
               !field(&doc,i,"id",id,_countof(id))||wcsncmp(id,L"customfield_",12)||!RefreshIssueId(id+12))continue;
            char *dest=!wcscmp(type,L"com.atlassian.jpo:jpo-custom-field-baseline-start")?fields->start:
                !wcscmp(type,L"com.atlassian.jpo:jpo-custom-field-baseline-end")?fields->end:NULL;
            if(dest)wcstombs(dest,id,sizeof(fields->start));
        }
    }else if(c->response_status==403||c->response_status==404)fields->checked=TRUE;
    nj_free(&doc);free(data);
    if(!ok)c->error[0]=0;
}

static void ReadPlanDate(const NJDoc *doc,int fields,const char *id,wchar_t date[11])
{
    wchar_t iso[64];
    if(field(doc,fields,id,iso,_countof(iso))&&NativeDueParse(iso,NULL))wcscpy_s(date,11,iso);
}
static BOOL RefreshIndexPage(JiraConnection *c,JiraSnapshot *result,const char *json,size_t length,int offset,int *total)
{
    NJDoc d={0};if(!nj_parse(&d,json,length))return fail(c,L"Invalid Jira index response.");
    int array=nj_get(&d,0,"issues"),start=nj_int(&d,nj_get(&d,0,"startAt"),-1);
    *total=nj_int(&d,nj_get(&d,0,"total"),-1);BOOL ok=FALSE;
    if(array<0||d.tokens[array].kind!=NJ_ARRAY||start!=offset||*total<0||*total>JIRA_MAX_TASKS)goto done;
    int count=d.tokens[array].count;
    if(count<0||count>JIRA_MAX_TASKS-result->count||result->count+count>*total||(!count&&offset<*total))goto done;
    JiraItem *expanded=realloc(result->items,(size_t)(result->count+count+1)*sizeof(*expanded));if(!expanded)goto done;
    result->items=expanded;int at=array+1;
    if(count){
        ULONGLONG *dates=realloc(result->resolved,(size_t)(result->count+count)*sizeof(*dates));
        if(!dates)goto done;
        result->resolved=dates;
        JiraReporter *names=realloc(result->reporters,(size_t)(result->count+count)*sizeof(*names));
        if(!names)goto done;
        result->reporters=names;
        wchar_t **components=realloc(result->components,(size_t)(result->count+count)*sizeof(*components));
        if(!components)goto done;
        result->components=components;
    }
    if(count&&result->plan_fields.start[0]&&result->plan_fields.end[0]){
        JiraPlanPeriod *periods=realloc(result->periods,(size_t)(result->count+count)*sizeof(*periods));
        if(!periods)goto done;
        result->periods=periods;
        memset(periods+result->count,0,(size_t)count*sizeof(*periods));
    }
    for(int i=0;i<count;i++){
        JiraItem *item=&result->items[result->count];memset(item,0,sizeof(*item));int fields=nj_get(&d,at,"fields");
        if(!field(&d,at,"id",item->id,80)||!RefreshIssueId(item->id)||
           !field(&d,at,"key",item->key,80)||!item->key[0]||
           !field(&d,fields,"updated",item->updated,80)||!item->updated[0]||
           nj_get(&d,fields,"assignee")<0||nj_get(&d,fields,"reporter")<0)goto done;
        for(int j=0;j<result->count;j++)if(!wcscmp(result->items[j].id,item->id)||!_wcsicmp(result->items[j].key,item->key))goto done;
        JiraUserIdentity owner,reporter;user_identity(&d,nj_get(&d,fields,"assignee"),&owner);user_identity(&d,nj_get(&d,fields,"reporter"),&reporter);
        item->assigned_to_me=SameJiraUser(&owner,&result->identity);item->reported_by_me=SameJiraUser(&reporter,&result->identity);
        ReadReporter(&d,nj_get(&d,fields,"reporter"),&reporter,result->reporters+result->count);
        if(!item->assigned_to_me&&!item->reported_by_me)goto done;
        wchar_t stamp[80];
        result->resolved[result->count]=field(&d,fields,"resolutiondate",stamp,80)?NativeCommentUtcTime(stamp):0;
        if(result->periods&&item->assigned_to_me){
            JiraPlanPeriod *period=&result->periods[result->count];
            period->unavailable=nj_get(&d,fields,result->plan_fields.start)<0||
                nj_get(&d,fields,result->plan_fields.end)<0;
            ReadPlanDate(&d,fields,result->plan_fields.start,period->start);
            ReadPlanDate(&d,fields,result->plan_fields.end,period->end);
        }
        result->components[result->count]=ReadComponents(&d,fields);
        result->count++;at=d.tokens[at].next;
    }
    ok=TRUE;
done:nj_free(&d);return ok?TRUE:fail(c,L"Incomplete Jira index. Previous tasks retained.");
}
static BOOL RefreshReporterSnapshot(JiraConnection *c,const JiraSnapshot *previous,JiraSnapshot *snapshot,JiraSnapshot *restored)
{
    if(!c||!snapshot||snapshot==previous)return FALSE;
    JiraSnapshot result={0},disk={0};
    if(previous&&previous->refresh_cache)JiraSeedAccount(c,previous);
    if(!JiraLoadAccount(c,&result))return FALSE;
    const wchar_t *filter=c->excluded_emails?c->excluded_emails:NATIVE_EXCLUDED_EMAILS_DEFAULT;
    if(wcslen(filter)>=_countof(result.comment_filter))return fail(c,L"Invalid comment filter.");
    BOOL reuse=previous&&previous->refresh_cache&&!wcscmp(result.server,previous->server)&&SameJiraUser(&result.identity,&previous->identity)&&
        previous->credential_stamp==c->credential_stamp&&!wcscmp(filter,previous->comment_filter);
    if(!reuse&&JiraSnapshotCacheLoad(c,&result,filter,&disk)){
        previous=&disk;reuse=TRUE;
    }
    if(c->load_plan)LoadPlanFields(c,&result.plan_fields);
    else result.plan_fields=(JiraPlanFields){0};
    int offset=0,total=0,index_total=-1;
    const JiraItem **history=NULL;BOOL allow_history=TRUE;
    do{
        wchar_t path[512];swprintf(path,512,L"/rest/api/2/search?jql=(assignee%%3DcurrentUser()%%20OR%%20reporter%%3DcurrentUser())%%20ORDER%%20BY%%20id%%20ASC&startAt=%d&maxResults=100&fields=updated,assignee,reporter,resolutiondate,components",offset);
        size_t base=wcslen(path);
        if(result.plan_fields.start[0]&&result.plan_fields.end[0])
            swprintf(path+base,_countof(path)-base,L",%hs,%hs",result.plan_fields.start,result.plan_fields.end);
        char *data=NULL;size_t length=0;
        if(!request(c,L"GET",path,NULL,&data,&length)){
            if(offset||!path[base]||c->response_status!=400)goto failed;
            path[base]=0;result.plan_fields=(JiraPlanFields){0};c->error[0]=0;
            if(!request(c,L"GET",path,NULL,&data,&length))goto failed;
        }
        BOOL ok=RefreshIndexPage(c,&result,data,length,offset,&total);free(data);if(!ok)goto failed;
        if(index_total>=0&&total!=index_total){fail(c,L"Jira membership changed during loading. Refresh again.");goto failed;}
        index_total=total;offset=result.count;
    }while(offset<total);
    /* Empty summary marks rows requiring details; membership always comes from this index. */
    if(reuse&&(c->track_assignments||c->change_mask)&&result.count)history=calloc(result.count,sizeof(*history));
    if(reuse)for(int i=0;i<result.count;i++)for(int j=0;j<previous->count;j++){
        JiraItem *item=&result.items[i];const JiraItem *cached=&previous->items[j];
        if(wcscmp(item->id,cached->id))continue;
        if(!wcscmp(item->key,cached->key)&&cached->updated[0]&&!wcscmp(item->updated,cached->updated)&&
           !(previous->dirty[j/8]&(1u<<(j%8)))){
            BOOL assigned=item->assigned_to_me,reported=item->reported_by_me;*item=*cached;item->assigned_to_me=assigned;item->reported_by_me=reported;
        }else if(history&&wcscmp(item->updated,cached->updated)&&
            ((item->assigned_to_me&&cached->assigned_to_me)||
            (c->change_mask&&item->reported_by_me&&cached->reported_by_me)))
            history[i]=cached;
        break;
    }
    for(int next=0;next<result.count;){
        AssignmentBatch batch={.result=&result,.track_assignments=c->track_assignments,.change_mask=c->change_mask};
        int indices[25],count=0;wchar_t ids[600]=L"";
        for(;next<result.count&&count<25;next++)if(!result.items[next].summary[0]){
            if(allow_history&&history&&history[next]){
                batch.assigned[batch.count]=history[next]->assigned_to_me&&result.items[next].assigned_to_me;
                batch.prior[batch.count++]=history[next];
            }
            if(count)wcscat_s(ids,600,L", ");wcscat_s(ids,600,result.items[next].id);indices[count++]=next;
        }
        if(!count)continue;
        /* IDs are validated decimal strings; a batch fits safely in the transport URL limit. */
        wchar_t encoded[1800]=L"";size_t used=0;
        for(const wchar_t *p=ids;*p;p++)if(*p==L' '){wcscpy_s(encoded+used,1800-used,L"%20");used+=3;}else encoded[used++]=*p;
        encoded[used]=0;JiraSnapshot details={0};offset=total=0;
        do{
            wchar_t path[2048];swprintf(path,2048,L"/rest/api/2/search?jql=id%%20in%%20(%ls)%%20ORDER%%20BY%%20id%%20ASC&startAt=%d&maxResults=100&fields=summary,status,updated,comment,duedate,created",encoded,offset);
            size_t base=wcslen(path);
            if(batch.count)wcscat_s(path,_countof(path),L"&expand=changelog");
            char *data=NULL;size_t length=0;
            if(!request(c,L"GET",path,NULL,&data,&length)){
                /* Fall back to the normal detail read if expansion is
                   unsupported, forbidden or the response exceeds our limit. */
                DWORD status=c->response_status;
                if(!batch.count||(status!=400&&status!=403&&status!=413&&status!=200)){
                    JiraFreeSnapshot(&details);goto failed;
                }
                path[base]=0;batch.count=0;allow_history=FALSE;c->error[0]=0;
                if(!request(c,L"GET",path,NULL,&data,&length)){JiraFreeSnapshot(&details);goto failed;}
            }
            int start=-1,before=details.count;
            BOOL ok=ParseDetailPage(data,length,&details,&total,&start,c->excluded_emails,batch.count?&batch:NULL);free(data);
            if(!ok||start!=offset||total!=count||details.count>count||(details.count==before&&offset<total)){
                JiraFreeSnapshot(&details);fail(c,L"Jira tasks changed during detail loading. Previous tasks retained.");goto failed;
            }
            offset=details.count;
        }while(offset<total);
        for(int i=0;i<count;i++){
            JiraItem *item=&result.items[indices[i]];int match=-1;
            for(int j=0;j<details.count;j++)if(!wcscmp(item->id,details.items[j].id)){if(match>=0){match=-1;break;}match=j;}
            if(match<0||wcscmp(item->key,details.items[match].key)||!details.items[match].updated[0]||wcscmp(item->updated,details.items[match].updated)){
                JiraFreeSnapshot(&details);fail(c,L"Jira details no longer match the index. Refresh again.");goto failed;
            }
            BOOL assigned=item->assigned_to_me,reported=item->reported_by_me;*item=details.items[match];item->assigned_to_me=assigned;item->reported_by_me=reported;
        }
        JiraFreeSnapshot(&details);
    }
    wcscpy_s(result.comment_filter,2048,filter);result.refresh_cache=TRUE;result.credential_stamp=c->credential_stamp;
    if(c->track_assignments&&previous&&previous->refresh_cache&&!wcscmp(previous->server,result.server)&&
       previous->credential_stamp==result.credential_stamp&&SameJiraUser(&previous->identity,&result.identity))
        AssignmentChanges(c,previous,&result);
    /* Persistence is optional: a failed cache write must not fail a verified refresh. */
    free(history);JiraSnapshotCacheSave(c,&result);
    if(restored)*restored=disk;
    else JiraFreeSnapshot(&disk);
    *snapshot=result;return TRUE;
failed:free(history);JiraFreeSnapshot(&disk);JiraFreeSnapshot(&result);return FALSE;
}
BOOL JiraRefreshWithReporter(JiraConnection *c,const JiraSnapshot *previous,JiraSnapshot *snapshot)
{return RefreshReporterSnapshot(c,previous,snapshot,NULL);}

BOOL JiraRefreshAfterRestart(JiraConnection *c,JiraSnapshot *baseline,JiraSnapshot *snapshot)
{
    if(!baseline||baseline==snapshot||baseline->items||baseline->departures||baseline->assignments||
       baseline->periods||baseline->resolved||baseline->reporters||baseline->components||baseline->count||baseline->refresh_cache)return FALSE;
    return RefreshReporterSnapshot(c,NULL,snapshot,baseline);
}
