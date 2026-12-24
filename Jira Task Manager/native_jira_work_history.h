/* Summary fallback only. Keep the date of the last verified status change
   when Jira omits resolutiondate. Never estimate work time from history. */
static void WorkReadIssue(const NJDoc *d,int issue,JiraWorkHistory *row)
{
    int fields=nj_get(d,issue,"fields"),status=nj_get(d,fields,"status");
    int log=nj_get(d,issue,"changelog"),array=nj_get(d,log,"histories");
    wchar_t current[80],stamp[80];
    if(array<0||d->tokens[array].kind!=NJ_ARRAY||nj_int(d,nj_get(d,log,"startAt"),0)!=0||
       nj_int(d,nj_get(d,log,"total"),-1)!=d->tokens[array].count||
       !field(d,fields,"updated",stamp,80)||wcscmp(row->updated,stamp)||
       !field(d,status,"id",current,80)||wcscmp(row->status,current)||
       !field(d,fields,"created",stamp,80))return;
    ULONGLONG created=NativeCommentUtcTime(stamp),updated=NativeCommentUtcTime(row->updated);
    if(!created||updated<created)return;
    int n=d->tokens[array].count,used=0;
    AssignmentStep *steps=calloc(n+1,sizeof(*steps));if(!steps)return;
    for(int h=array+1;h<d->tokens[array].next;h=d->tokens[h].next){
        int items=nj_get(d,h,"items");
        if(items<0||d->tokens[items].kind!=NJ_ARRAY)goto done;
        for(int k=items+1;k<d->tokens[items].next;k=d->tokens[k].next){
            wchar_t key[128];
            if(!field(d,k,"fieldId",key,128)&&!field(d,k,"field",key,128))goto done;
            if(_wcsicmp(key,L"status"))continue;
            if(!field(d,h,"created",stamp,80)||!field(d,h,"id",steps[used].id,21))goto done;
            ULONGLONG when=NativeCommentUtcTime(stamp);
            /* Search indexes can truncate "updated" to whole seconds. Keep
               changelog precision for the transition date and compare at index precision. */
            if(when<created||when/10000000ULL>updated/10000000ULL)goto done;
            steps[used].time=when;steps[used++].item=k;break;
        }
    }
    qsort(steps,used,sizeof(*steps),AssignmentTimeOrder);
    wchar_t previous[80]=L"";
    ULONGLONG entered=0;
    for(int i=0;i<used;i++){
        wchar_t a[80],b[80];
        if(!field(d,steps[i].item,"from",a,80)||!*a||
           !field(d,steps[i].item,"to",b,80)||!*b||
           (i&&wcscmp(a,previous)))goto done;
        if(wcscmp(a,b))entered=steps[i].time;
        wcscpy_s(previous,80,b);
    }
    if(used&&wcscmp(previous,current))goto done;
    row->entered=entered;row->complete=TRUE;
done:
    free(steps);
}
BOOL JiraReadWorkHistory(JiraConnection *c,JiraWorkHistory *rows,int count)
{
    if(count<1||count>25)return FALSE;
    wchar_t ids[768]=L"",path[1200];
    for(int i=0;i<count;i++){
        if(!RefreshIssueId(rows[i].id)||rows[i].complete)return FALSE;
        if(i)wcscat_s(ids,_countof(ids),L"%2C");
        wcscat_s(ids,_countof(ids),rows[i].id);
    }
    swprintf(path,_countof(path),L"/rest/api/2/search?jql=id%%20in%%20(%ls)%%20AND%%20assignee%%3DcurrentUser()&startAt=0&maxResults=25&fields=created,updated,status&expand=changelog",ids);
    char *data=NULL;size_t length=0;NJDoc doc={0};BOOL ok=FALSE;
    if(!request(c,L"GET",path,NULL,&data,&length)||!nj_parse(&doc,data,length))goto done;
    int list=nj_get(&doc,0,"issues");
    if(list<0||doc.tokens[list].kind!=NJ_ARRAY||doc.tokens[list].count>count)goto done;
    for(int t=list+1;t<doc.tokens[list].next;t=doc.tokens[t].next){
        wchar_t id[80];if(!field(&doc,t,"id",id,80))continue;
        for(int i=0;i<count;i++)if(!rows[i].complete&&!wcscmp(id,rows[i].id)){
            WorkReadIssue(&doc,t,&rows[i]);break;
        }
    }
    ok=TRUE;
done:
    nj_free(&doc);free(data);return ok;
}
