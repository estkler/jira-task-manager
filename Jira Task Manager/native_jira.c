#define WIN32_LEAN_AND_MEAN
#include "native_jira.h"
#include "native_jira_cache.h"
#include "native_json.h"
#include "native_identity.h"
#include "native_notifications.h"
#include <winhttp.h>
#include <wincred.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static BOOL fail(JiraConnection *c,const wchar_t *message){wcsncpy_s(c->error,256,message,_TRUNCATE);return FALSE;}
static BOOL field(const NJDoc *d,int obj,const char *key,wchar_t *out,size_t cap){return nj_string(d,nj_get(d,obj,key),out,cap);}

static BOOL EnglishStatusName(wchar_t name[128])
{
    static const struct {const wchar_t *translated,*english;} aliases[]={
        {L"В работе",L"In Progress"},{L"В процессе",L"In Progress"},{L"Выполняется",L"In Progress"},
        {L"К выполнению",L"To Do"},{L"Сделать",L"To Do"},{L"Новый",L"New"},{L"Новая",L"New"},{L"Новое",L"New"},
        {L"Приостановлено",L"On Hold"},{L"Приостановлен",L"On Hold"},{L"На паузе",L"On Hold"},
        {L"Готово",L"Done"},{L"Выполнено",L"Done"},{L"Выполнен",L"Done"},{L"Сделано",L"Done"},
        {L"На проверке",L"In Review"},{L"Загрузка проекта",L"Upload project"},
        {L"Открыто",L"Open"},{L"Открыт",L"Open"},{L"Открыта",L"Open"},
        {L"Закрыто",L"Closed"},{L"Закрыт",L"Closed"},{L"Закрыта",L"Closed"},
        {L"Переоткрыто",L"Reopened"},{L"Переоткрыт",L"Reopened"},{L"Переоткрыта",L"Reopened"},
        {L"Решено",L"Resolved"},{L"Решён",L"Resolved"},{L"Решен",L"Resolved"},{L"Решена",L"Resolved"},
        {L"Отменено",L"Canceled"},{L"Отменён",L"Canceled"},{L"Отменен",L"Canceled"},{L"Отменена",L"Canceled"},
    };
    StrTrimW(name,L" \t\r\n");
    for(size_t i=0;i<_countof(aliases);i++)if(CompareStringOrdinal(name,-1,aliases[i].translated,-1,TRUE)==CSTR_EQUAL){
        wcscpy_s(name,128,aliases[i].english);
        return TRUE;
    }
    BOOL has_english_letter=FALSE;
    for(const wchar_t *at=name;*at;at++){
        if((*at>=L'A'&&*at<=L'Z')||(*at>=L'a'&&*at<=L'z'))has_english_letter=TRUE;
        else if(*at>127){
            WORD kind=0;
            if(GetStringTypeW(CT_CTYPE1,at,1,&kind)&&(kind&C1_ALPHA))return FALSE;
        }
    }
    return has_english_letter;
}

void JiraNormalizeStatusName(wchar_t name[128],const wchar_t *id)
{
    if(!name[0]||EnglishStatusName(name))return;
    if(id&&*id&&id[wcsspn(id,L"0123456789")]==0)swprintf(name,128,L"Custom status #%ls",id);
    else wcscpy_s(name,128,L"Custom status");
}

static BOOL ReadStatusName(const NJDoc *doc,int status,wchar_t name[128])
{
    wchar_t alternate[128]=L"",id[80]=L"";
    if(field(doc,status,"untranslatedName",alternate,128)&&EnglishStatusName(alternate)){
        wcscpy_s(name,128,alternate);
        return TRUE;
    }
    if(!field(doc,status,"name",name,128)||!name[0])wcscpy_s(name,128,alternate);
    if(!name[0])return FALSE;
    field(doc,status,"id",id,_countof(id));
    JiraNormalizeStatusName(name,id);
    return TRUE;
}

static void user_identity(const NJDoc *doc,int user,JiraUserIdentity *identity)
{
    memset(identity,0,sizeof(*identity));
    field(doc,user,"accountId",identity->account_id,_countof(identity->account_id));
    field(doc,user,"key",identity->key,_countof(identity->key));
    field(doc,user,"name",identity->name,_countof(identity->name));
}
static void ReadReporter(const NJDoc *doc,int user,const JiraUserIdentity *identity,JiraReporter *out)
{
    *out=(JiraReporter){0};
    if(!field(doc,user,"displayName",out->display,256)||!out->display[0]){
        out->display[0]=0;
        return;
    }
    /* A display-only response supports a name breakdown, never account matching. */
    const wchar_t *value=identity->account_id[0]?identity->account_id:identity->key[0]?identity->key:
        identity->name[0]?identity->name:out->display;
    wchar_t kind=identity->account_id[0]?L'a':identity->key[0]?L'k':identity->name[0]?L'n':L'd';
    swprintf(out->id,_countof(out->id),L"%lc:%ls",kind,value);
}
static wchar_t *ReadComponents(const NJDoc *doc,int fields)
{
    int array=nj_get(doc,fields,"components");
    if(array<0||doc->tokens[array].kind!=NJ_ARRAY)return NULL;
    /* Encoded JSON bytes bound the decoded UTF-16 units including separators. */
    size_t capacity=(size_t)(doc->tokens[array].end-doc->tokens[array].start)+2;
    wchar_t *names=calloc(capacity,sizeof(*names));
    if(!names)return NULL;
    size_t used=0;
    for(int i=array+1;i<doc->tokens[array].next;i=doc->tokens[i].next){
        wchar_t name[256];
        if(!field(doc,i,"name",name,_countof(name)))continue;
        StrTrimW(name,L" \t\r\n");
        size_t length=wcslen(name);
        if(!length||used+length+1>=capacity)continue;
        memcpy(names+used,name,length*sizeof(*name));used+=length+1;
    }
    if(!used&&doc->tokens[array].count){free(names);return NULL;}
    return names;
}
void JiraFreeSnapshot(JiraSnapshot *s)
{
    if(s->components)for(int i=0;i<s->count;i++)free(s->components[i]);
    free(s->components);free(s->items);free(s->periods);free(s->resolved);free(s->reporters);
    free(s->departures);free(s->assignments);free(s->changes);memset(s,0,sizeof(*s));
}

static void append_comment_text(const NJDoc *doc,int token,wchar_t *out,size_t capacity,size_t *used)
{
    if(token<0||token>=doc->count||*used+1>=capacity)return;
    const NJToken *value=&doc->tokens[token];
    if(value->kind==NJ_STRING){
        wchar_t part[2048];if(!nj_string(doc,token,part,_countof(part))||!part[0])return;
        if(*used&&*used+1<capacity)out[(*used)++]=L' ';
        for(size_t i=0;part[i]&&*used+1<capacity;i++)out[(*used)++]=part[i];out[*used]=0;return;
    }
    if(value->kind==NJ_ARRAY){
        int child=token+1;for(int i=0;i<value->count&&child<doc->count;i++){append_comment_text(doc,child,out,capacity,used);child=doc->tokens[child].next;}return;
    }
    if(value->kind!=NJ_OBJECT)return;
    int text=nj_get(doc,token,"text");if(text>=0){append_comment_text(doc,text,out,capacity,used);return;}
    int content=nj_get(doc,token,"content");if(content>=0)append_comment_text(doc,content,out,capacity,used);
}

static void collapse_comment_space(wchar_t *text)
{
    size_t read=0,write=0;BOOL pending=FALSE;
    while(text[read]){
        wchar_t ch=text[read++];BOOL space=ch==L' '||ch==L'\t'||ch==L'\r'||ch==L'\n';
        if(space){pending=write>0;continue;}
        if(pending)text[write++]=L' ';pending=FALSE;text[write++]=ch;
    }
    text[write]=0;
}

static void latest_comment(const NJDoc *doc,int fields,JiraItem *item,const wchar_t *excluded_emails)
{
    item->latest_comment[0]=item->latest_comment_id[0]=item->latest_comment_author[0]=0;
    int page=nj_get(doc,fields,"comment"),array=nj_get(doc,page,"comments");
    if(array<0||doc->tokens[array].kind!=NJ_ARRAY)return;
    wchar_t newest[128]=L"";int selected=-1,at=array+1;
    for(int i=0;i<doc->tokens[array].count&&at<doc->count;i++){
        wchar_t email[256]=L"";field(doc,nj_get(doc,at,"author"),"emailAddress",email,_countof(email));
        if(NativeEmailExcluded(excluded_emails,email)){at=doc->tokens[at].next;continue;}
        wchar_t created[128]=L"";field(doc,at,"created",created,_countof(created));
        if(selected<0||wcscmp(created,newest)>0){selected=at;wcscpy_s(newest,_countof(newest),created);}
        at=doc->tokens[at].next;
    }
    if(selected>=0){
        size_t used=0;
        append_comment_text(doc,nj_get(doc,selected,"body"),item->latest_comment,_countof(item->latest_comment),&used);
        collapse_comment_space(item->latest_comment);
        field(doc,selected,"id",item->latest_comment_id,_countof(item->latest_comment_id));
        field(doc,nj_get(doc,selected,"author"),"displayName",item->latest_comment_author,_countof(item->latest_comment_author));
        user_identity(doc,nj_get(doc,selected,"author"),&item->latest_comment_identity);
        field(doc,nj_get(doc,selected,"author"),"emailAddress",item->latest_comment_email,_countof(item->latest_comment_email));
        field(doc,selected,"created",item->latest_comment_created,_countof(item->latest_comment_created));
    }
}

static BOOL SameJiraUser(const JiraUserIdentity *author,const JiraUserIdentity *self)
{
    if(author->account_id[0]&&self->account_id[0])return !wcscmp(author->account_id,self->account_id);
    if(author->key[0]&&self->key[0])return !wcscmp(author->key,self->key);
    return author->name[0]&&self->name[0]&&!wcscmp(author->name,self->name);
}
BOOL JiraLatestCommentIsOwn(const JiraItem *item,const JiraSnapshot *snapshot)
{return item&&snapshot&&SameJiraUser(&item->latest_comment_identity,&snapshot->identity);}
void JiraFilterComments(JiraComments *comments,const wchar_t *excluded_emails)
{
    if(!comments)return;int visible=0;
    for(int i=0;i<comments->count;i++){
        JiraComment *item=&comments->items[i];
        if(NativeEmailExcluded(excluded_emails,item->email)){
            for(int image=0;image<item->image_count;image++)NativeImageRelease(item->images[image].image);
            free(item->images);item->images=NULL;item->image_count=0;
            NativeImageRelease(item->avatar);item->avatar=NULL;
        }else{
            if(visible!=i){comments->items[visible]=*item;item->images=NULL;item->image_count=0;item->avatar=NULL;}visible++;
        }
    }
    comments->count=visible;
}

void JiraFreeComments(JiraComments *comments)
{
    if(!comments)return;
    for(int i=0;i<comments->count;i++){
        for(int image=0;image<comments->items[i].image_count;image++)NativeImageRelease(comments->items[i].images[image].image);
        free(comments->items[i].images);
        NativeImageRelease(comments->items[i].avatar);
    }
    free(comments->items);memset(comments,0,sizeof(*comments));
}

BOOL JiraCommentIsOwn(const JiraComment *comment,const JiraSnapshot *snapshot)
{
    if(!comment||!snapshot)return FALSE;
    /* Never use displayName: different users may share it, and it may change. */
    return SameJiraUser(&comment->identity,&snapshot->identity);
}

static int CompareCommentChronology(const void *left,const void *right)
{
    const JiraComment *a=left,*b=right;
    int by_date=wcscmp(a->created,b->created);
    return by_date?by_date:wcscmp(a->id,b->id);
}
static BOOL AddCommentImage(JiraComment *comment,const wchar_t *reference,int kind,const wchar_t *filename)
{
    if(!reference||!*reference||wcslen(reference)>=512||comment->image_count>=JIRA_COMMENT_MAX_IMAGES)return FALSE;
    for(int i=0;i<comment->image_count;i++)if(comment->images[i].kind==kind&&!wcscmp(comment->images[i].reference,reference))return TRUE;
    JiraCommentImage *images=realloc(comment->images,(size_t)(comment->image_count+1)*sizeof(*images));if(!images)return FALSE;
    comment->images=images;JiraCommentImage *image=&images[comment->image_count++];memset(image,0,sizeof(*image));
    wcscpy_s(image->reference,_countof(image->reference),reference);image->kind=kind;
    wcsncpy_s(image->filename,_countof(image->filename),filename&&*filename?filename:reference,_TRUNCATE);return TRUE;
}
static BOOL IsImageReference(const wchar_t *reference)
{
    if(!_wcsnicmp(reference,L"https://",8)||!_wcsnicmp(reference,L"http://",7)||reference[0]==L'/')return TRUE;
    const wchar_t *extension=wcsrchr(reference,L'.');if(!extension)return FALSE;
    const wchar_t *extensions[]={L".png",L".jpg",L".jpeg",L".gif",L".bmp",L".tif",L".tiff",L".webp"};
    for(int i=0;i<8;i++)if(!_wcsicmp(extension,extensions[i]))return TRUE;return FALSE;
}
static void ParseCommentImages(const NJDoc *doc,int body,JiraComment *item)
{
    if(body<0)return;
    if(doc->tokens[body].kind==NJ_STRING){
        wchar_t output[2048];size_t used=0;BOOL trailing_image=FALSE;
        for(const wchar_t *at=item->body;*at;){
            if(*at==L'!'){
                const wchar_t *end=wcschr(at+1,L'!');
                if(end&&end-at<512){
                    const wchar_t *separator=wcschr(at+1,L'|');if(!separator||separator>end)separator=end;
                    wchar_t reference[512];size_t count=(size_t)(separator-at-1);wmemcpy(reference,at+1,count);reference[count]=0;
                    if(IsImageReference(reference)&&AddCommentImage(item,reference,wcsstr(reference,L"://")||reference[0]==L'/'?2:1,NULL)){
                        at=end+1;trailing_image=TRUE;
                        /* Separate adjacent words, without adding spaces to existing line breaks. */
                        if(used&&*at&&!wcschr(L" \t\r\n",output[used-1])&&!wcschr(L" \t\r\n",*at)&&used+1<_countof(output))output[used++]=L' ';
                        continue;
                    }
                }
            }
            if(!wcschr(L" \t\r\n",*at))trailing_image=FALSE;
            if(used+1<_countof(output))output[used++]=*at;at++;
        }
        /* A final extracted media block owns its empty boundary rows. Keep internal text spacing. */
        if(trailing_image)while(used&&wcschr(L" \t\r\n",output[used-1]))used--;
        output[used]=0;wcscpy_s(item->body,_countof(item->body),output);return;
    }
    int end=doc->tokens[body].next;
    for(int at=body;at<end;at++)if(doc->tokens[at].kind==NJ_OBJECT){
        wchar_t type[32]=L"";field(doc,at,"type",type,_countof(type));if(wcscmp(type,L"media"))continue;
        int attributes=nj_get(doc,at,"attrs");wchar_t reference[512]=L"",filename[256]=L"",media_type[32]=L"";
        field(doc,attributes,"type",media_type,_countof(media_type));field(doc,attributes,"alt",filename,_countof(filename));
        BOOL external=!wcscmp(media_type,L"external");field(doc,attributes,external?"url":"id",reference,_countof(reference));
        AddCommentImage(item,reference,external?2:3,filename);
    }
}

BOOL JiraParseComments(const char *json,size_t length,JiraComments *comments,int *total,int *start)
{
    if(!comments||!total||!start)return FALSE;
    NJDoc doc={0};if(!nj_parse(&doc,json,length))return FALSE;
    int array=nj_get(&doc,0,"comments"),parsed=0,base=comments->count;BOOL ok=FALSE;
    *total=nj_int(&doc,nj_get(&doc,0,"total"),-1);
    *start=nj_int(&doc,nj_get(&doc,0,"startAt"),-1);
    if(array<0||doc.tokens[array].kind!=NJ_ARRAY||*total<0||*start<0||
        *total>JIRA_MAX_COMMENTS||doc.tokens[array].count<0||
        comments->count>JIRA_MAX_COMMENTS-doc.tokens[array].count)goto end;
    int count=doc.tokens[array].count,at=array+1;
    JiraComment *expanded=realloc(comments->items,(size_t)(comments->count+count+1)*sizeof(*expanded));
    if(!expanded)goto end;
    comments->items=expanded;
    for(int i=0;i<count;i++){
        JiraComment *item=&comments->items[comments->count+i];memset(item,0,sizeof(*item));
        size_t used=0;
        if(!field(&doc,at,"id",item->id,_countof(item->id))||!item->id[0]||
            !field(&doc,at,"created",item->created,_countof(item->created)))goto end;
        field(&doc,nj_get(&doc,at,"author"),"displayName",item->author,_countof(item->author));
        user_identity(&doc,nj_get(&doc,at,"author"),&item->identity);
        field(&doc,nj_get(&doc,at,"author"),"emailAddress",item->email,_countof(item->email));
        int avatar_urls=nj_get(&doc,nj_get(&doc,at,"author"),"avatarUrls");
        if(!field(&doc,avatar_urls,"48x48",item->avatar_url,_countof(item->avatar_url)))field(&doc,avatar_urls,"32x32",item->avatar_url,_countof(item->avatar_url));
        append_comment_text(&doc,nj_get(&doc,at,"body"),item->body,_countof(item->body),&used);
        ParseCommentImages(&doc,nj_get(&doc,at,"body"),item);parsed++;
        at=doc.tokens[at].next;
    }
    comments->count+=count;
    /* Jira may return a page in a different order; keep the feed oldest first. */
    qsort(comments->items,(size_t)comments->count,sizeof(*comments->items),CompareCommentChronology);
    ok=TRUE;
end:
    if(!ok&&array>=0&&doc.tokens[array].kind==NJ_ARRAY&&comments->items){
        /* Only fully parsed new rows own image-reference allocations. */
        for(int i=0;i<parsed;i++){JiraComment *item=&comments->items[base+i];free(item->images);item->images=NULL;item->image_count=0;}
    }
    nj_free(&doc);return ok;
}

typedef struct AssignmentBatch {
    JiraSnapshot *result;
    const JiraItem *prior[25];
    BOOL assigned[25];
    int count;
    UINT change_mask;
    BOOL track_assignments;
} AssignmentBatch;
static void AssignmentReadHistory(AssignmentBatch *batch,const NJDoc *doc,int issue,const JiraItem *item);
static BOOL ParseDetailPage(const char *json,size_t length,JiraSnapshot *s,int *total,int *start,const wchar_t *excluded_emails,AssignmentBatch *batch)
{
    NJDoc d={0};if(!nj_parse(&d,json,length))return FALSE;
    int array=nj_get(&d,0,"issues");BOOL ok=FALSE;
    *total=nj_int(&d,nj_get(&d,0,"total"),-1);*start=nj_int(&d,nj_get(&d,0,"startAt"),-1);
    if(array<0||d.tokens[array].kind!=NJ_ARRAY||*total<0||*start<0||*total>JIRA_MAX_TASKS)goto end;
    int count=d.tokens[array].count;
    if(count<0||s->count>JIRA_MAX_TASKS-count)goto end;
    JiraItem *items=calloc((size_t)(count?count:1),sizeof(*items));if(!items)goto end;
    int t=array+1;
    for(int i=0;i<count;i++){
        int fields=nj_get(&d,t,"fields"),status=nj_get(&d,fields,"status"),category=nj_get(&d,status,"statusCategory");
        if(!field(&d,t,"key",items[i].key,80)||!field(&d,fields,"summary",items[i].summary,1024)||
           !field(&d,status,"id",items[i].status_id,80)||!ReadStatusName(&d,status,items[i].status_name)||
           !field(&d,category,"key",items[i].category,32)||!items[i].key[0]){free(items);goto end;}
        latest_comment(&d,fields,&items[i],excluded_emails);
        field(&d,t,"id",items[i].id,_countof(items[i].id));
        field(&d,fields,"updated",items[i].updated,_countof(items[i].updated));
        wchar_t due[64];if(field(&d,fields,"duedate",due,64)&&NativeDueParse(due,NULL))wcscpy_s(items[i].due_date,11,due);
        wchar_t created[80];if(field(&d,fields,"created",created,80))items[i].created_utc=NativeCommentUtcTime(created);
        if(batch)AssignmentReadHistory(batch,&d,t,&items[i]);
        t=d.tokens[t].next;
    }
    JiraItem *expanded=realloc(s->items,(size_t)(s->count+count+1)*sizeof(*expanded));
    if(!expanded){free(items);goto end;}
    s->items=expanded;memcpy(s->items+s->count,items,(size_t)count*sizeof(*items));s->count+=count;free(items);ok=TRUE;
end:nj_free(&d);return ok;
}
BOOL JiraParsePageFiltered(const char *json,size_t length,JiraSnapshot *s,int *total,int *start,const wchar_t *excluded_emails)
{return ParseDetailPage(json,length,s,total,start,excluded_emails,NULL);}
BOOL JiraParsePage(const char *json,size_t length,JiraSnapshot *s,int *total,int *start)
{return JiraParsePageFiltered(json,length,s,total,start,NULL);}

BOOL JiraParseTransitions(const char *json,size_t length,JiraTransitions *out)
{
    memset(out,0,sizeof(*out));NJDoc d={0};if(!nj_parse(&d,json,length))return FALSE;
    int array=nj_get(&d,0,"transitions");BOOL ok=FALSE;
    if(array<0||d.tokens[array].kind!=NJ_ARRAY||d.tokens[array].count>JIRA_MAX_TRANSITIONS)goto end;
    int t=array+1;
    for(int i=0;i<d.tokens[array].count;i++){
        int to=nj_get(&d,t,"to"),cat=nj_get(&d,to,"statusCategory");JiraTransitionItem *item=&out->items[i];
        if(!field(&d,t,"id",item->id,80)||!field(&d,t,"name",item->name,128)||
           !ReadStatusName(&d,to,item->status_name)||!item->id[0])goto end;
        if(!field(&d,cat,"key",item->category,32))wcscpy_s(item->category,32,L"new");
        field(&d,to,"id",item->status_id,80);
        int fields=nj_get(&d,t,"fields");
        if(fields>=0&&d.tokens[fields].kind==NJ_OBJECT){
            item->field_count=d.tokens[fields].count;
            int at=fields+1;
            for(int pair=0;pair<d.tokens[fields].count;pair++){
                int value=at+1;wchar_t field_key[80]=L"",field_name[128]=L"";
                if(at>=d.count||value>=d.count||!nj_string(&d,at,field_key,_countof(field_key)))goto end;
                field(&d,value,"name",field_name,_countof(field_name));
                if(!_wcsicmp(field_name,L"Оценка")||!_wcsicmp(field_name,L"Rating")){
                    int allowed=nj_get(&d,value,"allowedValues");
                    wcscpy_s(item->rating_field_id,_countof(item->rating_field_id),field_key);
                    if(allowed>=0&&d.tokens[allowed].kind==NJ_ARRAY){
                        int option=allowed+1,count=d.tokens[allowed].count;
                        if(count>JIRA_MAX_RATINGS)goto end;
                        for(int j=0;j<count;j++){
                            if(!field(&d,option,"id",item->ratings[j].id,_countof(item->ratings[j].id))||
                               !field(&d,option,"value",item->ratings[j].value,_countof(item->ratings[j].value)))goto end;
                            item->rating_count++;option=d.tokens[option].next;
                        }
                    }
                }
                at=d.tokens[value].next;
            }
        }
        out->count++;t=d.tokens[t].next;
    }
    ok=TRUE;
end:nj_free(&d);if(!ok)out->count=0;return ok;
}

int JiraParseInterval(const wchar_t *text)
{
    if(!text||!*text)return 0;int value=0;
    for(;*text;text++){if(*text<L'0'||*text>L'9')return 0;value=value*10+(*text-L'0');if(value>1440)return 0;}
    return value;
}

BOOL JiraGetUrl(wchar_t *url,size_t capacity)
{
    url[0]=0;PCREDENTIALW credential=NULL;
    if(CredReadW(TASK_MANAGER_CREDENTIAL,CRED_TYPE_GENERIC,0,&credential)){
        BOOL ok=credential->UserName&&wcslen(credential->UserName)<capacity;
        if(ok)wcscpy_s(url,capacity,credential->UserName);
        if(credential->CredentialBlob)SecureZeroMemory(credential->CredentialBlob,credential->CredentialBlobSize);
        CredFree(credential);return ok;
    }
    return FALSE;
}

static BOOL account_settings_path(wchar_t *path)
{
    wchar_t local[MAX_PATH];if(FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,local)))return FALSE;
    return TaskManagerMigrateSettingsAtRoot(local,path,MAX_PATH);
}
static BOOL account_signed_out(void)
{
    wchar_t path[MAX_PATH];return !account_settings_path(path)||GetPrivateProfileIntW(L"Jira",L"SignedOut",0,path)!=0;
}
BOOL JiraHasAccount(void)
{
    if(account_signed_out())return FALSE;
    PCREDENTIALW c=NULL;
    BOOL found=CredReadW(TASK_MANAGER_CREDENTIAL,CRED_TYPE_GENERIC,0,&c);
    if(c){if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);CredFree(c);}return found;
}
ULONGLONG JiraSavedCredentialStamp(void)
{
    if(account_signed_out())return 0;
    PCREDENTIALW credential=NULL;
    if(!CredReadW(TASK_MANAGER_CREDENTIAL,CRED_TYPE_GENERIC,0,&credential))return 0;
    ULONGLONG stamp=((ULONGLONG)credential->LastWritten.dwHighDateTime<<32)|credential->LastWritten.dwLowDateTime;
    if(credential->CredentialBlob)SecureZeroMemory(credential->CredentialBlob,credential->CredentialBlobSize);
    CredFree(credential);
    return stamp;
}
BOOL JiraSignOut(void)
{
    wchar_t path[MAX_PATH];if(!account_settings_path(path)||!WritePrivateProfileStringW(L"Jira",L"SignedOut",L"1",path))return FALSE;
    return CredDeleteW(TASK_MANAGER_CREDENTIAL,CRED_TYPE_GENERIC,0)||GetLastError()==ERROR_NOT_FOUND;
}

BOOL JiraParseUrl(JiraConnection *c,const wchar_t *url)
{
    if(!url||!*url||wcslen(url)>512)return fail(c,L"Invalid Jira URL.");
    for(const wchar_t *p=url;*p;p++)if(*p<=32||*p==L'\\')return fail(c,L"Invalid Jira URL.");
    c->host[0]=c->prefix[0]=0;
    URL_COMPONENTS parts={0};parts.dwStructSize=sizeof(parts);parts.lpszHostName=c->host;parts.dwHostNameLength=256;
    parts.lpszUrlPath=c->prefix;parts.dwUrlPathLength=512;parts.dwUserNameLength=(DWORD)-1;parts.dwPasswordLength=(DWORD)-1;parts.dwExtraInfoLength=(DWORD)-1;
    if(!WinHttpCrackUrl(url,0,0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS||parts.dwUserNameLength||parts.dwPasswordLength||parts.dwExtraInfoLength)
        return fail(c,L"Jira URL must be HTTPS without credentials or query parameters.");
    c->port=parts.nPort;size_t n=wcslen(c->prefix);while(n&&c->prefix[n-1]==L'/')c->prefix[--n]=0;
    return c->host[0]!=0;
}

BOOL JiraConnectWithToken(JiraConnection *c,const wchar_t *url,const wchar_t *token)
{
    memset(c,0,sizeof(*c));if(!JiraParseUrl(c,url))return FALSE;
    size_t chars=token?wcslen(token):0;
    if(!chars||chars>1200)return fail(c,L"Invalid Jira token length.");
    for(size_t i=0;i<chars;i++)if(token[i]<33||token[i]>126)return fail(c,L"Invalid Jira token format.");
    c->token=calloc(chars+1,sizeof(wchar_t));if(!c->token)return fail(c,L"Not enough memory.");
    memcpy(c->token,token,(chars+1)*sizeof(wchar_t));c->token_chars=chars;
    c->session=WinHttpOpen(L"Task-Manager/0.9.20",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(c->session)WinHttpSetTimeouts(c->session,10000,10000,15000,15000);
    if(c->session)c->connection=WinHttpConnect(c->session,c->host,c->port,0);
    if(!c->connection){JiraDisconnect(c);return fail(c,L"Cannot initialize connection to Jira.");}
    return TRUE;
}

BOOL JiraSaveAccount(const wchar_t *url,const wchar_t *token)
{
    JiraConnection parsed={0};if(!JiraParseUrl(&parsed,url))return FALSE;
    size_t chars=wcslen(token);if(!chars||chars>1200)return FALSE;
    CREDENTIALW c={0};c.Type=CRED_TYPE_GENERIC;c.TargetName=TASK_MANAGER_CREDENTIAL;
    c.UserName=(wchar_t*)url;c.Persist=CRED_PERSIST_LOCAL_MACHINE;
    c.CredentialBlob=(LPBYTE)token;c.CredentialBlobSize=(DWORD)(chars*sizeof(wchar_t));
    if(!CredWriteW(&c,0))return FALSE;
    wchar_t path[MAX_PATH];return account_settings_path(path)&&WritePrivateProfileStringW(L"Jira",L"SignedOut",L"0",path);
}

BOOL JiraConnect(JiraConnection *c)
{
    memset(c,0,sizeof(*c));wchar_t url[768];
    if(account_signed_out())return fail(c,L"Signed out of Jira. Open " TASK_MANAGER_TITLE L" settings to connect.");
    if(!JiraGetUrl(url,768))return fail(c,L"Configure Jira in " TASK_MANAGER_TITLE L" settings.");
    PCREDENTIALW credential=NULL;
    if(!CredReadW(TASK_MANAGER_CREDENTIAL,CRED_TYPE_GENERIC,0,&credential))return fail(c,L"Jira token missing. Open " TASK_MANAGER_TITLE L" settings.");
    size_t chars=credential->CredentialBlobSize/sizeof(wchar_t);
    BOOL valid=chars>0&&chars<8192&&credential->CredentialBlobSize%sizeof(wchar_t)==0;
    if(valid){
        c->token=calloc(chars+1,sizeof(wchar_t));
        if(c->token){memcpy(c->token,credential->CredentialBlob,credential->CredentialBlobSize);c->token_chars=chars;}
        else valid=FALSE;
    }
    if(credential->CredentialBlob&&credential->CredentialBlobSize)SecureZeroMemory(credential->CredentialBlob,credential->CredentialBlobSize);
    ULONGLONG credential_stamp=((ULONGLONG)credential->LastWritten.dwHighDateTime<<32)|credential->LastWritten.dwLowDateTime;
    CredFree(credential);
    if(!valid)return fail(c,L"Invalid Jira token in Windows Credential Manager.");
    for(size_t i=0;i<chars;i++)if(c->token[i]<33||c->token[i]>126){JiraDisconnect(c);return fail(c,L"Invalid Jira token format.");}
    wchar_t *token=c->token;c->token=NULL;
    BOOL ok=JiraConnectWithToken(c,url,token);
    if(ok)c->credential_stamp=credential_stamp;
    SecureZeroMemory(token,(chars+1)*sizeof(wchar_t));free(token);return ok;
}

void JiraDisconnect(JiraConnection *c)
{
    if(c->connection)WinHttpCloseHandle(c->connection);
    if(c->session)WinHttpCloseHandle(c->session);
    c->connection=c->session=NULL;
    if(c->token){SecureZeroMemory(c->token,(c->token_chars+1)*sizeof(wchar_t));free(c->token);c->token=NULL;c->token_chars=0;}
    c->account_cache_verified=FALSE;memset(&c->account_cache,0,sizeof(c->account_cache));
}

BOOL JiraCheckHttpStatus(JiraConnection *c,DWORD status)
{
    c->response_status=status;
    if(status>=200&&status<300)return TRUE;
    if(status==401)return fail(c,L"Jira rejected the token. Check the " TASK_MANAGER_TITLE L" account settings.");
    if(status==403)return fail(c,L"Jira denied this operation (403).");
    swprintf(c->error,256,L"Jira returned HTTP %lu. No automatic retry was made.",status);return FALSE;
}

static BOOL read_budget(JiraConnection *c,HINTERNET request)
{
    if(!c->read_deadline)return TRUE;
    ULONGLONG now=GetTickCount64();if(now>=c->read_deadline)return fail(c,L"Jira status synchronization timed out.");
    /* Resolve/connect/send/receive share the remaining budget, rather than
       inheriting the much longer interactive-operation network timeouts. */
    int phase=(int)max(1,min(2000,(c->read_deadline-now)/4));
    return !request||WinHttpSetTimeouts(request,phase,phase,phase,phase);
}
static BOOL request_bounded_core(JiraConnection *c,const wchar_t *method,const wchar_t *relative,const char *body,char **out,size_t *length,size_t maximum,BOOL image)
{
    c->request_sent=FALSE;c->response_status=0;c->connection_failed=FALSE;
    *out=NULL;*length=0;wchar_t path[2048];
    if(!read_budget(c,NULL))return FALSE;
    if(image&&c->image_bytes_remaining){maximum=min(maximum,*c->image_bytes_remaining);if(!maximum)return fail(c,L"Image transfer limit reached.");}
    if(c->cancelled&&InterlockedCompareExchange((volatile LONG*)c->cancelled,0,0))return fail(c,L"Request cancelled.");
    if(c->send){
        c->request_sent=TRUE;
        BOOL ok=c->send(c,method,relative,body,out,length);
        if(image&&c->image_bytes_remaining)*c->image_bytes_remaining-=min(*length,*c->image_bytes_remaining);
        if(!ok||*length>maximum||!read_budget(c,NULL)){free(*out);*out=NULL;*length=0;return FALSE;}return TRUE;
    }
    if(swprintf(path,2048,L"%ls%ls",c->prefix,relative)<0)return fail(c,L"Jira request path too long.");
    HINTERNET req=WinHttpOpenRequest(c->connection,method,path,NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
    if(!req)return fail(c,L"Cannot create Jira request.");
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    BOOL ok=WinHttpSetOption(req,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy))&&read_budget(c,req);
    if(image)ok=ok&&WinHttpSetTimeouts(req,5000,5000,10000,10000);
    const wchar_t *language=!image&&!wcscmp(method,L"GET")?
        L"Accept-Language: en-US\r\nX-Force-Accept-Language: true\r\n":L"";
    size_t header_count=wcslen(c->token)+wcslen(language)+128;wchar_t *headers=calloc(header_count,sizeof(wchar_t));
    if(!headers){WinHttpCloseHandle(req);return fail(c,L"Not enough memory.");}
    swprintf(headers,header_count,L"Authorization: Bearer %ls\r\nAccept: %ls\r\nContent-Type: application/json\r\n%ls",
        c->token,image?L"image/*":L"application/json",language);
    DWORD body_len=body?(DWORD)strlen(body):0;
    if(ok){c->request_sent=TRUE;ok=WinHttpSendRequest(req,headers,(DWORD)-1,(void*)body,body_len,body_len,0);}
    SecureZeroMemory(headers,header_count*sizeof(wchar_t));free(headers);
    if(ok)ok=read_budget(c,req)&&WinHttpReceiveResponse(req,NULL);
    if(!ok){c->connection_failed=c->request_sent;WinHttpCloseHandle(req);return fail(c,L"Jira unavailable or request timed out. Check network/VPN. Do not repeat a status change before refreshing.");}
    DWORD status=0,size=sizeof(status);ok=WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&size,NULL);
    if(ok&&status==429){
        wchar_t retry[128]=L"";DWORD retry_size=sizeof(retry);
        if(WinHttpQueryHeaders(req,WINHTTP_QUERY_CUSTOM,L"Retry-After",retry,&retry_size,NULL)){
            wchar_t *end=NULL;unsigned long seconds=wcstoul(retry,&end,10);
            if(end!=retry&&!*end)c->retry_after_seconds=(DWORD)seconds;
            else{
                SYSTEMTIME date;FILETIME target,current;
                if(WinHttpTimeToSystemTime(retry,&date)&&SystemTimeToFileTime(&date,&target)){
                    GetSystemTimeAsFileTime(&current);ULARGE_INTEGER a={.LowPart=target.dwLowDateTime,.HighPart=target.dwHighDateTime},b={.LowPart=current.dwLowDateTime,.HighPart=current.dwHighDateTime};
                    c->retry_after_seconds=a.QuadPart>b.QuadPart?(DWORD)min(0xffffffffull,(a.QuadPart-b.QuadPart+9999999)/10000000):1;
                }
            }
        }
    }
    if(!ok||!JiraCheckHttpStatus(c,status)){
        WinHttpCloseHandle(req);
        if(!ok)fail(c,L"Cannot read Jira response status.");return FALSE;
    }
    char *data=malloc(1);size_t used=0,cap=1;if(!data){WinHttpCloseHandle(req);return fail(c,L"Not enough memory.");}
    ULONGLONG began=GetTickCount64();
    for(;;){
        DWORD available=0,got=0;
        if(c->cancelled&&InterlockedCompareExchange((volatile LONG*)c->cancelled,0,0)){ok=FALSE;break;}
        if(!read_budget(c,req)||!WinHttpQueryDataAvailable(req,&available)){ok=FALSE;break;}
        if(!available)break;
        if(available>maximum-used||GetTickCount64()-began>(image?15000u:30000u)){ok=FALSE;break;}
        if(used+available+1>cap){cap=used+available+1;char *next=realloc(data,cap);if(!next){ok=FALSE;break;}data=next;}
        if(!read_budget(c,req)||!WinHttpReadData(req,data+used,available,&got)||!got){ok=FALSE;break;}
        used+=got;
        if(image&&c->image_bytes_remaining)*c->image_bytes_remaining-=min((size_t)got,*c->image_bytes_remaining);
    }
    WinHttpCloseHandle(req);
    if(!ok||!read_budget(c,NULL)){free(data);return fail(c,L"Incomplete or oversized Jira response. Previous tasks retained.");}
    data[used]=0;*out=data;*length=used;return TRUE;
}
static SRWLOCK jira_transport_lock=SRWLOCK_INIT;
static ULONGLONG jira_cooldown_until;
static BOOL request_bounded(JiraConnection *c,const wchar_t *method,const wchar_t *relative,const char *body,char **out,size_t *length,size_t maximum,BOOL image)
{
    *out=NULL;*length=0;c->request_sent=FALSE;
    while(!TryAcquireSRWLockExclusive(&jira_transport_lock)){
        if(c->cancelled&&InterlockedCompareExchange((volatile LONG*)c->cancelled,0,0))return fail(c,L"Request cancelled.");
        if(!read_budget(c,NULL))return FALSE;Sleep(10);
    }
    ULONGLONG now=GetTickCount64();BOOL ok;
    c->retry_after_seconds=0;
    if(now<jira_cooldown_until){
        *out=NULL;*length=0;c->request_sent=FALSE;c->response_status=429;
        swprintf(c->error,256,L"Jira rate limit: wait %llu seconds before trying again.",(jira_cooldown_until-now+999)/1000);ok=FALSE;
    }else{
        ok=request_bounded_core(c,method,relative,body,out,length,maximum,image);
        if(c->response_status==429){
            DWORD seconds=c->retry_after_seconds?c->retry_after_seconds:60;
            jira_cooldown_until=GetTickCount64()+(ULONGLONG)seconds*1000;
            swprintf(c->error,256,L"Jira rate limit: wait %lu seconds before trying again.",seconds);
        }
    }
    ReleaseSRWLockExclusive(&jira_transport_lock);return ok;
}
static BOOL request(JiraConnection *c,const wchar_t *method,const wchar_t *relative,const char *body,char **out,size_t *length)
{return request_bounded(c,method,relative,body,out,length,16u*1024u*1024u,FALSE);}

BOOL JiraVerifyAccount(JiraConnection *c,wchar_t *account,size_t capacity)
{
    char *data=NULL;size_t length=0;NJDoc d={0};
    if(!request(c,L"GET",L"/rest/api/2/myself",NULL,&data,&length))return FALSE;
    BOOL ok=nj_parse(&d,data,length)&&field(&d,0,"displayName",account,capacity);
    nj_free(&d);free(data);return ok?TRUE:fail(c,L"Unexpected Jira account response.");
}

static BOOL JiraLoadScope(JiraConnection *c,JiraSnapshot *result,BOOL include_comments,BOOL reporter)
{
    int offset=0,total=0;
    do{
        wchar_t path[512];swprintf(path,512,L"/rest/api/2/search?jql=%ls%%20%%3D%%20currentUser()%%20ORDER%%20BY%%20updated%%20DESC&startAt=%d&maxResults=100&fields=summary,status,updated,duedate,created%ls",
            reporter?L"reporter":L"assignee",offset,include_comments?L",comment":L"");
        char *data=NULL;size_t length=0;
        if(!request(c,L"GET",path,NULL,&data,&length))return FALSE;
        int start=-1,before=result->count;
        BOOL ok=JiraParsePageFiltered(data,length,result,&total,&start,c->excluded_emails);free(data);
        if(!ok||start!=offset||(result->count==before&&offset<total)){
            return fail(c,L"Incomplete Jira task list. Previous tasks retained.");
        }
        for(int i=before;i<result->count;i++){
            result->items[i].assigned_to_me=!reporter;
            result->items[i].reported_by_me=reporter;
        }
        offset=result->count;
    }while(offset<total);
    /* updated sorting can move tasks between pages. Reject duplicates instead of publishing a corrupt list. */
    for(int i=0;i<result->count;i++)for(int j=0;j<i;j++)if(!_wcsicmp(result->items[i].key,result->items[j].key)){
        return fail(c,L"Jira list changed during loading. Refresh again.");
    }
    return TRUE;
}

BOOL JiraMergeReported(JiraSnapshot *assigned,const JiraSnapshot *reported)
{
    if(!assigned||!reported||assigned->count<0||reported->count<0)return FALSE;
    int unique=0;
    for(int i=0;i<reported->count;i++){
        BOOL found=FALSE;
        for(int j=0;j<assigned->count;j++)if(!_wcsicmp(assigned->items[j].key,reported->items[i].key)){found=TRUE;break;}
        if(!found&&++unique>JIRA_MAX_TASKS-assigned->count)return FALSE;
    }
    JiraItem *expanded=realloc(assigned->items,(size_t)(assigned->count+unique+1)*sizeof(*expanded));
    if(!expanded)return FALSE;assigned->items=expanded;
    for(int i=0;i<reported->count;i++){
        int match=-1;
        for(int j=0;j<assigned->count;j++)if(!_wcsicmp(assigned->items[j].key,reported->items[i].key)){match=j;break;}
        if(match>=0)assigned->items[match].reported_by_me=TRUE;
        else{
            assigned->items[assigned->count]=reported->items[i];
            assigned->items[assigned->count].assigned_to_me=FALSE;
            assigned->items[assigned->count].reported_by_me=TRUE;
            assigned->count++;
        }
    }
    return TRUE;
}

static void JiraServerKey(const JiraConnection *c,wchar_t server[800])
{
    wchar_t host[256];wcscpy_s(host,256,c->host);CharLowerBuffW(host,(DWORD)wcslen(host));
    swprintf(server,800,L"%ls:%u%ls",host,c->port,c->prefix);
}
static void JiraCopyAccount(JiraSnapshot *to,const JiraSnapshot *from)
{
    wcscpy_s(to->account,256,from->account);to->identity=from->identity;
    wcscpy_s(to->server,800,from->server);to->credential_stamp=from->credential_stamp;
    to->plan_fields=from->plan_fields;
}
BOOL JiraSeedAccount(JiraConnection *c,const JiraSnapshot *verified)
{
    if(!c||!verified||!c->credential_stamp||c->credential_stamp!=verified->credential_stamp||
       !verified->account[0]||!SameJiraUser(&verified->identity,&verified->identity))return FALSE;
    wchar_t server[800];JiraServerKey(c,server);if(wcscmp(server,verified->server))return FALSE;
    JiraCopyAccount(&c->account_cache,verified);c->account_cache_verified=TRUE;return TRUE;
}
static BOOL JiraLoadAccount(JiraConnection *c,JiraSnapshot *result)
{
    wchar_t server[800];JiraServerKey(c,server);
    if(c->account_cache_verified&&c->account_cache.credential_stamp==c->credential_stamp&&!wcscmp(c->account_cache.server,server)){
        JiraCopyAccount(result,&c->account_cache);return TRUE;
    }
    c->account_cache_verified=FALSE;
    char *data=NULL;size_t length=0;NJDoc d={0};
    if(!request(c,L"GET",L"/rest/api/2/myself",NULL,&data,&length))return FALSE;
    BOOL ok=nj_parse(&d,data,length)&&field(&d,0,"displayName",result->account,256);
    if(ok){
        user_identity(&d,0,&result->identity);
        if(c->host[0])wcscpy_s(result->server,800,server);
        result->credential_stamp=c->credential_stamp;
        if(SameJiraUser(&result->identity,&result->identity)){
            JiraCopyAccount(&c->account_cache,result);c->account_cache_verified=TRUE;
        }
    }
    nj_free(&d);free(data);return ok?TRUE:fail(c,L"Unexpected Jira account response.");
}

BOOL JiraLoadWithComments(JiraConnection *c,JiraSnapshot *snapshot,BOOL include_comments)
{
    JiraSnapshot result={0};
    if(!JiraLoadAccount(c,&result)||!JiraLoadScope(c,&result,include_comments,FALSE)){
        JiraFreeSnapshot(&result);return FALSE;
    }
    *snapshot=result;return TRUE;
}

BOOL JiraLoadWithReporter(JiraConnection *c,JiraSnapshot *snapshot,BOOL include_comments)
{
    JiraSnapshot assigned={0},reported={0};
    if(!JiraLoadAccount(c,&assigned)||!JiraLoadScope(c,&assigned,include_comments,FALSE)||
       !JiraLoadScope(c,&reported,include_comments,TRUE)){
        JiraFreeSnapshot(&assigned);JiraFreeSnapshot(&reported);return FALSE;
    }
    BOOL merged=JiraMergeReported(&assigned,&reported);JiraFreeSnapshot(&reported);
    if(!merged){JiraFreeSnapshot(&assigned);return fail(c,L"Too many Jira tasks or not enough memory.");}
    *snapshot=assigned;return TRUE;
}

BOOL JiraLoad(JiraConnection *c,JiraSnapshot *snapshot){return JiraLoadWithComments(c,snapshot,FALSE);}

#include "native_jira_refresh.h"
#include "native_jira_work_history.h"

static BOOL safe_segment(const wchar_t *text)
{
    if(!text||!text[0])return FALSE;
    for(;*text;text++)if(!((*text>=L'0'&&*text<=L'9')||(*text>=L'A'&&*text<=L'Z')||(*text>=L'a'&&*text<=L'z')||*text==L'-'||*text==L'_'))return FALSE;
    return TRUE;
}

static BOOL read_issue_statuses(JiraConnection *c,const wchar_t (*keys)[80],int count,JiraSnapshot *snapshot)
{
    if(!snapshot||!keys||count<1||count>JIRA_MAX_TASKS)return fail(c,L"Invalid Jira status request.");
    for(int i=0;i<count;i++)if(wcsnlen_s(keys[i],80)>=80||!safe_segment(keys[i]))return fail(c,L"Invalid Jira issue key.");
    JiraSnapshot result={0};if(!JiraLoadAccount(c,&result))return FALSE;
    result.items=calloc((size_t)count,sizeof(*result.items));if(!result.items)return fail(c,L"Not enough memory.");
    result.resolved=calloc((size_t)count,sizeof(*result.resolved));
    result.reporters=calloc((size_t)count,sizeof(*result.reporters));
    result.components=calloc((size_t)count,sizeof(*result.components));
    if(!result.resolved||!result.reporters||!result.components){JiraFreeSnapshot(&result);return fail(c,L"Not enough memory.");}
    for(int i=0;i<count;i++){
        wchar_t path[256];swprintf(path,_countof(path),L"/rest/api/2/issue/%ls?fields=status,assignee,reporter,resolutiondate,components",keys[i]);
        char *data=NULL;size_t length=0;
        if(!request(c,L"GET",path,NULL,&data,&length)){JiraFreeSnapshot(&result);return FALSE;}
        NJDoc doc={0};BOOL ok=nj_parse(&doc,data,length);JiraItem *item=&result.items[i];
        int fields=ok?nj_get(&doc,0,"fields"):-1,status=ok?nj_get(&doc,fields,"status"):-1;
        ok=ok&&field(&doc,0,"key",item->key,80)&&!_wcsicmp(item->key,keys[i])&&
            field(&doc,status,"id",item->status_id,80)&&item->status_id[0]&&
            ReadStatusName(&doc,status,item->status_name)&&
            field(&doc,nj_get(&doc,status,"statusCategory"),"key",item->category,32)&&item->category[0];
        if(ok){
            wchar_t stamp[80];
            if(field(&doc,fields,"resolutiondate",stamp,80))result.resolved[i]=NativeCommentUtcTime(stamp);
            JiraUserIdentity assignee,reporter;
            user_identity(&doc,nj_get(&doc,fields,"assignee"),&assignee);
            user_identity(&doc,nj_get(&doc,fields,"reporter"),&reporter);
            ReadReporter(&doc,nj_get(&doc,fields,"reporter"),&reporter,result.reporters+i);
            result.components[i]=ReadComponents(&doc,fields);
            item->assigned_to_me=SameJiraUser(&assignee,&result.identity);
            item->reported_by_me=SameJiraUser(&reporter,&result.identity);
        }
        nj_free(&doc);free(data);
        if(!ok){JiraFreeSnapshot(&result);return fail(c,L"Unexpected Jira issue status response.");}
        result.count++;
    }
    *snapshot=result;return TRUE;
}
BOOL JiraReadIssueStatusesWithin(JiraConnection *c,const wchar_t (*keys)[80],int count,JiraSnapshot *snapshot,DWORD milliseconds)
{
    ULONGLONG previous=c->read_deadline;
    if(milliseconds){ULONGLONG deadline=GetTickCount64()+milliseconds;c->read_deadline=previous?min(previous,deadline):deadline;}
    BOOL ok=read_issue_statuses(c,keys,count,snapshot);c->read_deadline=previous;return ok;
}
BOOL JiraReadIssueStatuses(JiraConnection *c,const wchar_t (*keys)[80],int count,JiraSnapshot *snapshot)
{return JiraReadIssueStatusesWithin(c,keys,count,snapshot,0);}

BOOL JiraReadComments(JiraConnection *c,const wchar_t *key,JiraComments *comments)
{
    if(!comments||!safe_segment(key))return fail(c,L"Invalid Jira issue key.");
    JiraComments result={0};int offset=0,total=0;
    do{
        wchar_t path[320];swprintf(path,_countof(path),
            L"/rest/api/2/issue/%ls/comment?startAt=%d&maxResults=100",key,offset);
        char *data=NULL;size_t length=0;
        if(!request(c,L"GET",path,NULL,&data,&length)){JiraFreeComments(&result);return FALSE;}
        int start=-1,before=result.count;
        BOOL ok=JiraParseComments(data,length,&result,&total,&start);free(data);
        if(!ok||start!=offset||(result.count==before&&offset<total)){
            JiraFreeComments(&result);return fail(c,L"Incomplete Jira comments. Please reopen this task.");
        }
        offset=result.count;
    }while(offset<total);
    /* Filter only after pagination: excluded rows still consume server offsets. */
    JiraFilterComments(&result,c->excluded_emails);*comments=result;return TRUE;
}
#include "native_jira_images.h"

BOOL JiraReadTransitions(JiraConnection *c,const wchar_t *key,JiraTransitions *transitions)
{
    if(!safe_segment(key))return fail(c,L"Invalid Jira issue key.");
    wchar_t path[320];swprintf(path,320,L"/rest/api/2/issue/%ls/transitions?expand=transitions.fields",key);
    char *data;size_t length;if(!request(c,L"GET",path,NULL,&data,&length))return FALSE;
    BOOL ok=JiraParseTransitions(data,length,transitions);free(data);
    return ok?TRUE:fail(c,L"Unexpected Jira transitions response.");
}

static BOOL json_escape_wide(const wchar_t *text,char **escaped,size_t *length)
{
    *escaped=NULL;*length=0;if(!text)text=L"";
    int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,NULL,0,NULL,NULL);if(bytes<=0)return FALSE;
    char *utf8=malloc((size_t)bytes);if(!utf8)return FALSE;
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,utf8,bytes,NULL,NULL)){free(utf8);return FALSE;}
    size_t capacity=(size_t)bytes*6+1,used=0;char *out=malloc(capacity);if(!out){free(utf8);return FALSE;}
    for(int i=0;i<bytes-1;i++){
        unsigned char ch=(unsigned char)utf8[i];
        if(ch==L'"'||ch==L'\\'){out[used++]='\\';out[used++]=(char)ch;}
        else if(ch==L'\b'){out[used++]='\\';out[used++]='b';}
        else if(ch==L'\f'){out[used++]='\\';out[used++]='f';}
        else if(ch==L'\n'){out[used++]='\\';out[used++]='n';}
        else if(ch==L'\r'){out[used++]='\\';out[used++]='r';}
        else if(ch==L'\t'){out[used++]='\\';out[used++]='t';}
        else if(ch<0x20){used+=(size_t)snprintf(out+used,capacity-used,"\\u%04x",ch);}
        else out[used++]=(char)ch;
    }
    out[used]=0;free(utf8);*escaped=out;*length=used;return TRUE;
}

BOOL JiraPostComment(JiraConnection *c,const wchar_t *key,const wchar_t *comment)
{
    if(!safe_segment(key)||!comment||!comment[0]||wcslen(comment)>2047)
        return fail(c,L"Invalid Jira comment.");
    char *escaped=NULL;size_t escaped_length=0;
    if(!json_escape_wide(comment,&escaped,&escaped_length))return fail(c,L"Invalid Jira comment text.");
    size_t capacity=escaped_length+32;char *body=malloc(capacity);
    if(!body){free(escaped);return fail(c,L"Not enough memory.");}
    int written=snprintf(body,capacity,"{\"body\":\"%s\"}",escaped);free(escaped);
    if(written<0||(size_t)written>=capacity){free(body);return fail(c,L"Invalid Jira comment text.");}
    wchar_t path[256];swprintf(path,_countof(path),L"/rest/api/2/issue/%ls/comment",key);
    c->write_attempted=TRUE;
    char *data=NULL;size_t length=0;BOOL ok=request(c,L"POST",path,body,&data,&length);
    free(body);free(data);return ok;
}

BOOL JiraBuildTransitionBody(const wchar_t *id,const wchar_t *field_id,const wchar_t *option_id,
    const wchar_t *comment,char **body,size_t *length)
{
    if(!body||!length){return FALSE;}*body=NULL;*length=0;
    BOOL has_field=field_id&&field_id[0],has_option=option_id&&option_id[0];
    if(!safe_segment(id)||has_field!=has_option||(has_field&&(!safe_segment(field_id)||!safe_segment(option_id))))return FALSE;
    char transition[80],field[80],option[80];
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,id,-1,transition,80,NULL,NULL))return FALSE;
    if(has_field&&(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,field_id,-1,field,80,NULL,NULL)||
       !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,option_id,-1,option,80,NULL,NULL)))return FALSE;
    char *escaped=NULL;size_t escaped_length=0;BOOL has_comment=comment&&comment[0];
    if(has_comment&&!json_escape_wide(comment,&escaped,&escaped_length))return FALSE;
    size_t capacity=512+escaped_length;char *result=malloc(capacity);if(!result){free(escaped);return FALSE;}
    int written;
    if(has_field&&has_comment)written=snprintf(result,capacity,"{\"transition\":{\"id\":\"%s\"},\"fields\":{\"%s\":{\"id\":\"%s\"}},\"update\":{\"comment\":[{\"add\":{\"body\":\"%s\"}}]}}",transition,field,option,escaped);
    else if(has_field)written=snprintf(result,capacity,"{\"transition\":{\"id\":\"%s\"},\"fields\":{\"%s\":{\"id\":\"%s\"}}}",transition,field,option);
    else if(has_comment)written=snprintf(result,capacity,"{\"transition\":{\"id\":\"%s\"},\"update\":{\"comment\":[{\"add\":{\"body\":\"%s\"}}]}}",transition,escaped);
    else written=snprintf(result,capacity,"{\"transition\":{\"id\":\"%s\"}}",transition);
    free(escaped);if(written<0||(size_t)written>=capacity){free(result);return FALSE;}
    *body=result;*length=(size_t)written;return TRUE;
}

static BOOL post_transition(JiraConnection *c,const wchar_t *key,const wchar_t *id,
    const wchar_t *field_id,const wchar_t *option_id,const wchar_t *comment,const wchar_t *status_id,const wchar_t *status_name)
{
    if(!safe_segment(key))return fail(c,L"Invalid Jira issue key.");
    wchar_t path[256];swprintf(path,256,L"/rest/api/2/issue/%ls/transitions",key);
    char *body=NULL;size_t body_length=0;
    if(!JiraBuildTransitionBody(id,field_id,option_id,comment,&body,&body_length))return fail(c,L"Invalid Jira transition input.");
    if(status_id&&c->before_status_write&&!c->before_status_write(c->status_write_context,key,status_id,status_name)){
        free(body);return fail(c,L"Not enough memory to track the status change. Nothing changed.");
    }
    c->write_attempted=TRUE;
    char *data;size_t length;BOOL ok=request(c,L"POST",path,body,&data,&length);free(body);if(ok)free(data);
    BOOL rejected=c->response_status>=400&&c->response_status<500&&c->response_status!=408;
    if(status_id&&c->before_status_write&&c->after_status_write)
        c->after_status_write(c->status_write_context,c->request_sent&&(ok||!rejected));
    return ok;
}
BOOL JiraPostTransitionWithInput(JiraConnection *c,const wchar_t *key,const wchar_t *id,
    const wchar_t *field_id,const wchar_t *option_id,const wchar_t *comment)
{return post_transition(c,key,id,field_id,option_id,comment,NULL,NULL);}

BOOL JiraPostTransition(JiraConnection *c,const wchar_t *key,const wchar_t *id)
{return JiraPostTransitionWithInput(c,key,id,NULL,NULL,NULL);}

BOOL JiraPostKnownTransitionWithInput(JiraConnection *c,const wchar_t *key,const JiraTransitionItem *transition,
    const wchar_t *field_id,const wchar_t *option_id,const wchar_t *comment)
{
    return post_transition(c,key,transition->id,field_id,option_id,comment,transition->status_id,transition->status_name);
}
static const JiraTransitionItem *destination(const JiraTransitions *ts,const wchar_t *name)
{for(int i=0;i<ts->count;i++)if(!_wcsicmp(ts->items[i].status_name,name))return &ts->items[i];return NULL;}

BOOL JiraSwitch(JiraConnection *c,const wchar_t *key)
{
    c->switch_unavailable=FALSE;c->switch_status[0]=0;
    if(!safe_segment(key)||wcslen(key)>=80)return fail(c,L"Invalid Jira issue key.");
    wchar_t keys[1][80];wcscpy_s(keys[0],80,key);
    JiraSnapshot current={0};if(!JiraReadIssueStatuses(c,keys,1,&current))return FALSE;
    JiraItem *selected=NULL;for(int i=0;i<current.count;i++)if(!_wcsicmp(current.items[i].key,key))selected=&current.items[i];
    if(!selected||!selected->assigned_to_me){JiraFreeSnapshot(&current);return fail(c,L"Task no longer assigned to this account. Refresh the list.");}
    JiraTransitions transitions;BOOL ok=JiraReadTransitions(c,key,&transitions);
    const JiraTransitionItem *target=ok?destination(&transitions,!_wcsicmp(selected->status_name,L"In Progress")?L"On Hold":L"In Progress"):NULL;
    if(!target){
        if(ok){c->switch_unavailable=TRUE;wcscpy_s(c->switch_status,128,selected->status_name);}
        JiraFreeSnapshot(&current);return ok?fail(c,L"Required Jira transition unavailable."):FALSE;
    }
    /* Change only the selected issue. Jira owns automatic pauses of other
       active issues; explicit pause of this selected issue still uses On Hold. */
    ok=post_transition(c,key,target->id,NULL,NULL,NULL,target->status_id,target->status_name);
    JiraFreeSnapshot(&current);return ok;
}
