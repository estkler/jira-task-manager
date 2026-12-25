/* Read only the interval between two verified Jira revisions. Never copy a
   description or an attachment body into the local activity history. */
static int JiraChangeKind(const wchar_t *key,const JiraPlanFields *plan,int *edge)
{
    static const struct { const wchar_t *key;int category; } names[]={
        {L"duedate",ALERT_DUE},{L"due date",ALERT_DUE},{L"description",ALERT_DESCRIPTION},
        {L"attachment",ALERT_ATTACHMENT},{L"summary",ALERT_TITLE},{L"priority",ALERT_PRIORITY},
        {L"component",ALERT_COMPONENT},{L"components",ALERT_COMPONENT},
        {L"reporter",ALERT_REPORTER},{L"labels",ALERT_LABELS}
    };
    for(int i=0;i<_countof(names);i++)if(!_wcsicmp(key,names[i].key))return names[i].category;
    for(int i=0;i<2;i++){
        const char *id=i?plan->end:plan->start;
        wchar_t field_id[40];swprintf(field_id,40,L"%hs",id);
        if((*id&&!wcscmp(key,field_id))||!_wcsicmp(key,i?L"Target end":L"Target start")){
            *edge=i+1;return ALERT_PLAN;
        }
    }
    return -1;
}
static void JiraChangeText(const NJDoc *doc,int item,const char *name,wchar_t dest[64])
{
    int token=nj_get(doc,item,name);
    if(token<0||doc->tokens[token].kind!=NJ_STRING)return;
    wchar_t text[1024];
    if(!nj_string(doc,token,text,_countof(text))){wcscpy_s(dest,64,L"…");return;}
    for(wchar_t *p=text;*p;p++)if(*p<32)*p=L' ';
    wcsncpy_s(dest,64,text,_TRUNCATE);
    if(wcslen(text)>=64){
        int end=62;if(IS_HIGH_SURROGATE(dest[end-1]))end--;
        dest[end]=L'…';dest[end+1]=0;
    }
}
static void JiraReadChanges(AssignmentBatch *batch,const NJDoc *doc,int array,const JiraItem *item,
    ULONGLONG since,ULONGLONG until)
{
    JiraSnapshot *out=batch->result;
    for(int h=array+1;h<doc->tokens[array].next;h=doc->tokens[h].next){
        wchar_t stamp[80],id[21];
        int items=nj_get(doc,h,"items"),author=nj_get(doc,h,"author");
        if(items<0||doc->tokens[items].kind!=NJ_ARRAY||!field(doc,h,"created",stamp,80)||
           !field(doc,h,"id",id,21)||!RefreshIssueId(id))continue;
        ULONGLONG time=NativeCommentUtcTime(stamp);
        /* A search index can round updated down to a whole second. Apply
           the same precision on both sides so a revision is not replayed. */
        const ULONGLONG second=10000000ULL;
        if((since%second?time<=since:time/second<=since/second)||
           (until%second?time>until:time/second>until/second))continue;
        JiraUserIdentity who;user_identity(doc,author,&who);
        int index=0;
        for(int k=items+1;k<doc->tokens[items].next;k=doc->tokens[k].next,index++){
            wchar_t key[128];int edge=0,kind=-1;
            if(field(doc,k,"fieldId",key,128))kind=JiraChangeKind(key,&out->plan_fields,&edge);
            if(kind<0&&field(doc,k,"field",key,128))kind=JiraChangeKind(key,&out->plan_fields,&edge);
            if(kind<0||!(batch->change_mask&ALERT_BIT(kind)))continue;
            if(out->change_count==out->change_capacity){
                int cap=out->change_capacity?out->change_capacity*2:16;
                if(cap>65536)return;
                JiraFieldChange *p=realloc(out->changes,(size_t)cap*sizeof(*p));
                if(!p)return;
                out->changes=p;out->change_capacity=cap;
            }
            JiraFieldChange *edit=&out->changes[out->change_count++];
            *edit=(JiraFieldChange){.category=kind,.occurred=time,.own=SameJiraUser(&who,&out->identity),.edge=edge};
            wcscpy_s(edit->key,80,item->key);
            swprintf(edit->revision,64,L"edit-%ls-%d",id,index);
            JiraChangeText(doc,author,"displayName",edit->author);
            if(kind!=ALERT_DESCRIPTION){
                JiraChangeText(doc,k,"fromString",edit->before);
                JiraChangeText(doc,k,"toString",edit->after);
                if(kind==ALERT_DUE||kind==ALERT_PLAN){
                    if(!*edit->before)JiraChangeText(doc,k,"from",edit->before);
                    if(!*edit->after)JiraChangeText(doc,k,"to",edit->after);
                }
            }
        }
    }
}
