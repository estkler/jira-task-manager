/* Called on the refresh worker only after the entire membership index and all
   detail pages have succeeded. Never infer an assignee from a missing row. */
static int AssignmentIdOrder(const void *left,const void *right)
{
    const JiraItem *const *a=left,*const *b=right;
    return wcscmp((*a)->id,(*b)->id);
}
static int AssignmentFindId(const void *id,const void *row)
{
    return wcscmp((const wchar_t *)id,(*(const JiraItem *const *)row)->id);
}
static JiraAssignmentEvent *AssignmentAppend(JiraSnapshot *out,JiraAssignmentKind kind,
    const wchar_t *key,const wchar_t *summary,const wchar_t *revision)
{
    JiraAssignmentEvent *events=realloc(out->assignments,(size_t)(out->assignment_count+1)*sizeof(*events));
    if(!events)return NULL;
    out->assignments=events;
    JiraAssignmentEvent *event=&events[out->assignment_count++];
    *event=(JiraAssignmentEvent){.kind=kind};
    wcscpy_s(event->key,80,key);wcsncpy_s(event->summary,192,summary,_TRUNCATE);
    wcscpy_s(event->revision,80,revision);
    return event;
}

/* Only recover complete trips away and back between two verified revisions
   with the same owner. Display names alone are not proof of identity. */
typedef struct AssignmentStep {
    ULONGLONG time;
    int item;
    wchar_t id[21];
} AssignmentStep;
static int AssignmentTimeOrder(const void *left,const void *right)
{
    const AssignmentStep *a=left,*b=right;
    if(a->time!=b->time)return a->time<b->time?-1:1;
    int digits=(int)wcslen(a->id)-(int)wcslen(b->id);
    return digits?digits:wcscmp(a->id,b->id);
}
static BOOL AssignmentIsMe(const JiraUserIdentity *me,const wchar_t *id)
{
    return *id&&(!wcscmp(me->key,id)||!wcscmp(me->account_id,id)||!wcscmp(me->name,id));
}
#include "native_jira_changes.h"
static void AssignmentReadHistory(AssignmentBatch *batch,const NJDoc *doc,int issue,const JiraItem *item)
{
    ULONGLONG since=0;BOOL assigned=FALSE;
    for(int i=0;i<batch->count;i++)if(!wcscmp(batch->prior[i]->id,item->id)){
        since=NativeCommentUtcTime(batch->prior[i]->updated);assigned=batch->assigned[i];break;
    }
    ULONGLONG until=NativeCommentUtcTime(item->updated);
    if(!since||until<=since)return;
    int log=nj_get(doc,issue,"changelog"),array=nj_get(doc,log,"histories");
    if(array<0||doc->tokens[array].kind!=NJ_ARRAY)return;
    if(batch->change_mask)JiraReadChanges(batch,doc,array,item,since,until);
    if(!assigned||!batch->track_assignments||doc->tokens[array].count<2)return;
    AssignmentStep *steps=calloc(doc->tokens[array].count,sizeof(*steps));
    if(!steps)return;
    JiraSnapshot *out=batch->result;
    int count=0,base=out->assignment_count;
    for(int h=array+1;h<doc->tokens[array].next;h=doc->tokens[h].next){
        wchar_t stamp[80];int items=nj_get(doc,h,"items");
        if(items<0||doc->tokens[items].kind!=NJ_ARRAY||!field(doc,h,"created",stamp,80))continue;
        ULONGLONG time=NativeCommentUtcTime(stamp);
        if(time<=since||time>until)continue;
        for(int k=items+1;k<doc->tokens[items].next;k=doc->tokens[k].next){
            wchar_t key[64];
            if(!field(doc,k,"fieldId",key,64)&&!field(doc,k,"field",key,64))continue;
            if(_wcsicmp(key,L"assignee"))continue;
            if(!field(doc,h,"id",steps[count].id,21)||!RefreshIssueId(steps[count].id))goto discard;
            steps[count].time=time;steps[count++].item=k;break;
        }
    }
    qsort(steps,count,sizeof(*steps),AssignmentTimeOrder);
    BOOL mine=TRUE;
    for(int i=0;i<count;i++){
        int k=steps[i].item,from=nj_get(doc,k,"from"),to=nj_get(doc,k,"to");
        wchar_t a[256]=L"",b[256]=L"",ref[80];
        if(from<0||to<0||
           (doc->tokens[from].kind!=NJ_NULL&&(!nj_string(doc,from,a,256)||!*a))||
           (doc->tokens[to].kind!=NJ_NULL&&(!nj_string(doc,to,b,256)||!*b)))goto discard;
        BOOL was=AssignmentIsMe(&out->identity,a),now=AssignmentIsMe(&out->identity,b);
        if(was!=mine)goto discard;
        if(was==now)continue;
        mine=now;
        swprintf(ref,80,L"history-%ls",steps[i].id);
        JiraAssignmentKind kind=now?JIRA_RETURNED:(*b?JIRA_TRANSFERRED:JIRA_UNASSIGNED);
        JiraAssignmentEvent *event=AssignmentAppend(out,kind,item->key,item->summary,ref);
        if(!event)goto discard;
        event->occurred=steps[i].time;
        if(kind==JIRA_TRANSFERRED&&!field(doc,k,"toString",event->owner,_countof(event->owner)))event->owner[0]=0;
    }
    if(mine){
        /* Lead with the latest return in the single Windows notification. */
        for(int i=base,j=out->assignment_count-1;i<j;i++,j--){
            JiraAssignmentEvent tmp=out->assignments[i];out->assignments[i]=out->assignments[j];out->assignments[j]=tmp;
        }
        free(steps);return;
    }
discard:
    out->assignment_count=base;free(steps);
}

static BOOL AssignmentCheckBatch(JiraConnection *c,JiraSnapshot *out,JiraDeparture **batch,int count)
{
    wchar_t ids[640]=L"",path[1024];
    for(int i=0;i<count;i++){
        if(i)wcscat_s(ids,_countof(ids),L",%20");
        wcscat_s(ids,_countof(ids),batch[i]->id);
    }
    swprintf(path,_countof(path),L"/rest/api/2/search?jql=id%%20in%%20(%ls)%%20ORDER%%20BY%%20id%%20ASC&startAt=0&maxResults=25&fields=assignee,summary,updated",ids);
    char *data=NULL;size_t length=0;NJDoc doc={0};BOOL ok=FALSE;
    if(!request(c,L"GET",path,NULL,&data,&length)||!nj_parse(&doc,data,length))goto done;
    int array=nj_get(&doc,0,"issues"),total=nj_int(&doc,nj_get(&doc,0,"total"),-1);
    if(array<0||doc.tokens[array].kind!=NJ_ARRAY||nj_int(&doc,nj_get(&doc,0,"startAt"),-1)!=0||
       total<0||total>count||doc.tokens[array].count>total)goto done;
    /* Check every ID before emitting anything. A filtered result (permissions,
       deletion) is not a departure. Capped pages are retried in smaller batches. */
    int positions[25];for(int i=0;i<count;i++)positions[i]=-1;
    int at=array+1;
    for(int i=0;i<doc.tokens[array].count;i++,at=doc.tokens[at].next){
        wchar_t id[80];if(!field(&doc,at,"id",id,80))goto done;
        int n=0;while(n<count&&wcscmp(id,batch[n]->id))n++;
        if(n==count||positions[n]>=0)goto done;
        positions[n]=at;
    }
    for(int n=0;n<count;n++){
        int issue=positions[n];
        if(issue<0){
            if(doc.tokens[array].count==total)batch[n]->id[0]=0;
            continue;
        }
        int fields=nj_get(&doc,issue,"fields"),owner=nj_get(&doc,fields,"assignee");
        wchar_t key[80],summary[1024],revision[80],name[256]=L"";
        if(owner<0||!field(&doc,issue,"key",key,80)||!key[0]||
           !field(&doc,fields,"summary",summary,1024)||!summary[0]||
           !field(&doc,fields,"updated",revision,80)||!revision[0])continue;
        JiraAssignmentKind kind=JIRA_UNASSIGNED;
        if(doc.tokens[owner].kind==NJ_OBJECT){
            JiraUserIdentity user;user_identity(&doc,owner,&user);
            const JiraUserIdentity *me=&out->identity;
            if(!(user.account_id[0]&&me->account_id[0])&&!(user.key[0]&&me->key[0])&&!(user.name[0]&&me->name[0]))continue;
            if(SameJiraUser(&user,me))continue; /* Replica lag or a quick return. */
            kind=JIRA_TRANSFERRED;
            if(!field(&doc,owner,"displayName",name,256))name[0]=0;
        }else if(doc.tokens[owner].kind!=NJ_NULL)continue;
        JiraAssignmentEvent *event=AssignmentAppend(out,kind,key,summary,revision);
        if(!event)continue;
        wcsncpy_s(event->owner,_countof(event->owner),name,_TRUNCATE);
        batch[n]->pending=0;
    }
    ok=TRUE;
done:
    nj_free(&doc);free(data);return ok;
}

static void AssignmentChanges(JiraConnection *c,const JiraSnapshot *before,JiraSnapshot *out)
{
    if(!before||(!before->count&&!before->departure_count))return;
    const JiraItem **mine=malloc((size_t)(out->count+1)*sizeof(*mine));
    JiraDeparture *marks=calloc((size_t)before->count+before->departure_count,sizeof(*marks));
    if(!mine||!marks){free(mine);free(marks);return;}
    int assigned=0,count=0;
    for(int i=0;i<out->count;i++)if(out->items[i].assigned_to_me)mine[assigned++]=&out->items[i];
    qsort(mine,assigned,sizeof(*mine),AssignmentIdOrder);
    for(int i=0;i<before->departure_count;i++){
        JiraDeparture mark=before->departures[i];
        if(!RefreshIssueId(mark.id))continue;
        const JiraItem **found=bsearch(mark.id,mine,assigned,sizeof(*mine),AssignmentFindId);
        if(!found)marks[count++]=mark;
        else if(!mark.pending)AssignmentAppend(out,JIRA_RETURNED,(*found)->key,(*found)->summary,(*found)->updated);
    }
    for(int i=0;i<before->count;i++){
        const JiraItem *item=&before->items[i];
        if(!item->assigned_to_me||!RefreshIssueId(item->id)||bsearch(item->id,mine,assigned,sizeof(*mine),AssignmentFindId))continue;
        wcscpy_s(marks[count].id,21,item->id);marks[count++].pending=1;
    }
    free(mine);
    /* Bound extra work and retain unprocessed checks for the next refresh.
       An optional check must never turn a successful list refresh into an error. */
    wchar_t saved[256];wcscpy_s(saved,256,c->error);
    ULONGLONG previous=c->read_deadline,deadline=GetTickCount64()+5000;
    c->read_deadline=previous?min(previous,deadline):deadline;
    for(int next=0,requests=0;next<count&&requests<4;){
        JiraDeparture *batch[25];int size=0;
        for(;next<count&&size<25;next++)if(marks[next].pending){
            if(marks[next].pending>3){marks[next].id[0]=0;continue;}
            marks[next].pending++;batch[size++]=&marks[next];
        }
        if(!size)break;
        requests++;
        if(!AssignmentCheckBatch(c,out,batch,size))break;
    }
    c->read_deadline=previous;wcscpy_s(c->error,256,saved);
    int kept=0;
    for(int i=0;i<count;i++)if(marks[i].id[0])marks[kept++]=marks[i];
    if(!kept){free(marks);return;}
    if(kept>JIRA_MAX_TASKS){memmove(marks,marks+kept-JIRA_MAX_TASKS,JIRA_MAX_TASKS*sizeof(*marks));kept=JIRA_MAX_TASKS;}
    out->departures=marks;out->departure_count=kept;
}
