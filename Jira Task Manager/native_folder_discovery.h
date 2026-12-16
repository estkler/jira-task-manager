/* One scan of the selected directory supplies all current issue rows. */
#define WM_FOLDER_DISCOVERY (WM_APP+87)
enum { FOLDER_DISCOVERY_INTERVAL_MS=30000 };

typedef struct {
    wchar_t key[80],name[MAX_PATH],words[MAX_PATH];
} FolderDiscoveryItem;

typedef struct {
    const FolderDiscoveryItem *items[12];
    size_t count;
} FolderDiscoveryMatches;

typedef struct {
    HWND owner;
    ULONG generation;
    wchar_t root[TASK_FOLDER_PATH_CAP];
    FolderDiscoveryItem *items;
    size_t count,capacity;
    BOOL complete,preview;
} FolderDiscovery;

static wchar_t g_folder_discovery_root[TASK_FOLDER_PATH_CAP];
static FolderDiscovery *g_folder_discovery;
static ULONG g_folder_discovery_generation;
static BOOL g_folder_discovery_pending;
static BOOL g_folder_discovery_attempted;
static ULONGLONG g_folder_discovery_due;
static struct {
    wchar_t root[TASK_FOLDER_PATH_CAP];
    FolderDiscovery *result;
    ULONG generation;
    BOOL active,pending,finished;
} g_folder_preview;

static BOOL FolderNameKey(const wchar_t *name,wchar_t key[80])
{
    const wchar_t *p=name;
    if(!((*p>=L'A'&&*p<=L'Z')||(*p>=L'a'&&*p<=L'z')))return FALSE;
    while((*p>=L'A'&&*p<=L'Z')||(*p>=L'a'&&*p<=L'z')||(*p>=L'0'&&*p<=L'9')||*p==L'_')p++;
    if(*p!=L'-')return FALSE;
    const wchar_t *digits=++p;
    while(*p>=L'0'&&*p<=L'9')p++;
    if(p==digits||p-name>=80||(*p&&!wcschr(L" _-.(\t",*p)))return FALSE;
    wmemcpy(key,name,p-name);
    key[p-name]=0;
    return TRUE;
}

static int CompareDiscoveredFolders(const void *left,const void *right)
{
    const FolderDiscoveryItem *a=left,*b=right;
    return _wcsicmp(a->key,b->key);
}

static int CompareFolderCatalogueItems(const void *left,const void *right)
{
    int key=CompareDiscoveredFolders(left,right);
    if(key)return key;
    const FolderDiscoveryItem *a=left,*b=right;
    return wcscmp(a->name,b->name);
}

static BOOL SameFolderCatalogue(const FolderDiscovery *left,const FolderDiscovery *right)
{
    if(!left||left->count!=right->count||wcscmp(left->root,right->root))return FALSE;
    for(size_t i=0;i<left->count;i++)if(wcscmp(left->items[i].name,right->items[i].name))return FALSE;
    return TRUE;
}

static void NormalizeFolderWords(const wchar_t *text,wchar_t *words,size_t capacity)
{
    size_t count=0;
    BOOL separate=FALSE;
    for(;*text&&count+2<capacity;text++){
        if(!IsCharAlphaNumericW(*text)){separate=count!=0;continue;}
        if(separate){words[count++]=L' ';separate=FALSE;}
        words[count++]=*text;
    }
    words[count]=0;
    if(count)CharLowerBuffW(words,(DWORD)count);
}

static const wchar_t *FolderNameAfterDate(const wchar_t *name)
{
    size_t digits=wcsspn(name,L"0123456789");
    if((digits!=4&&digits!=6&&digits!=8)||wcsncmp(name,L"20",2)||!name[digits]||!wcschr(L" _-",name[digits]))return name;
    const wchar_t *project=name+digits;
    while(*project&&wcschr(L" _-",*project))project++;
    return project;
}

/* Match whole words while treating spaces and joined words such as CashWheel alike. */
static BOOL MatchFolderPhrase(const wchar_t *folder,const wchar_t *phrase,BOOL entire)
{
    do{
        const wchar_t *a=folder,*b=phrase;
        while(*b){
            if(*b==L' '){b++;continue;}
            if(*a==L' '){a++;continue;}
            if(*a!=*b)break;
            a++;b++;
        }
        if(!*b&&(!*a||(!entire&&*a==L' ')))return TRUE;
        if(entire)break;
        folder=wcschr(folder,L' ');
    }while(folder&&*++folder);
    return FALSE;
}

static void FolderProjectCode(const wchar_t *topic,wchar_t *code,size_t capacity)
{
    code[0]=0;
    size_t letters=wcsspn(topic,L"abcdefghijklmnopqrstuvwxyz");
    size_t digits=wcsspn(topic+letters,L"0123456789");
    size_t length=letters+digits;
    const wchar_t *suffix=topic+length;
    if(letters<3||digits<2||length>=capacity||*suffix!=L' '||!IsCharAlphaW(suffix[1]))return;
    wmemcpy(code,topic,length);
    code[length]=0;
}

static BOOL FolderTitleFormat(const wchar_t *format)
{
    const wchar_t *formats[]={L"video",L"aso video",L"видео"};
    for(size_t i=0;i<_countof(formats);i++)if(!wcscmp(format,formats[i]))return TRUE;
    return FALSE;
}

static void StripFolderTitleLocale(wchar_t *topic)
{
    const wchar_t *locales[]={L"ru",L"en",L"es",L"fr",L"de",L"it",L"pt",L"ar",L"tr"};
    wchar_t *last=wcsrchr(topic,L' ');
    if(last)for(size_t i=0;i<_countof(locales);i++)if(!wcscmp(last+1,locales[i])){*last=0;return;}
}

static void AddFolderDiscoveryMatch(FolderDiscoveryMatches *matches,const FolderDiscoveryItem *item)
{
    if(matches->count<_countof(matches->items))matches->items[matches->count]=item;
    matches->count++;
}

static void FindFoldersByTitle(const FolderDiscovery *scan,const TaskItem *task,FolderDiscoveryMatches *matches)
{
    if(!task->summary||!*task->summary)return;
    wchar_t title[MAX_PATH],full[MAX_PATH],keywords[MAX_PATH],project_code[MAX_PATH];
    wcsncpy_s(title,_countof(title),task->summary,_TRUNCATE);
    wchar_t *qualifier=wcsrchr(title,L'(');
    size_t length=wcslen(title);
    if(qualifier&&title[length-1]==L')')*qualifier=0;
    NormalizeFolderWords(title,full,_countof(full));
    if(wcslen(full)<4)return;
    const wchar_t *topic=title,*first=wcsstr(title,L" - ");
    const wchar_t *second=first?wcsstr(first+3,L" - "):NULL;
    wchar_t scoped[MAX_PATH]=L"",scoped_without_locale[MAX_PATH]=L"",subject[MAX_PATH];
    if(second){
        wchar_t format[MAX_PATH];
        wcsncpy_s(format,_countof(format),first+3,second-(first+3));
        NormalizeFolderWords(format,keywords,_countof(keywords));
        if(FolderTitleFormat(keywords)){
            topic=second+3;
            const wchar_t *details=wcsstr(topic,L" - ");
            wcsncpy_s(subject,_countof(subject),topic,details?(size_t)(details-topic):_TRUNCATE);
            topic=subject;
            wchar_t group[MAX_PATH],group_words[MAX_PATH],topic_words[MAX_PATH];
            wcsncpy_s(group,_countof(group),title,first-title);
            NormalizeFolderWords(group,group_words,_countof(group_words));
            NormalizeFolderWords(topic,topic_words,_countof(topic_words));
            if(*group_words&&*topic_words&&wcslen(group_words)+wcslen(topic_words)+1<_countof(scoped)){
                swprintf(scoped,_countof(scoped),L"%ls %ls",group_words,topic_words);
                if(wcschr(topic_words,L' ')){
                    wcscpy_s(scoped_without_locale,_countof(scoped_without_locale),scoped);
                    StripFolderTitleLocale(scoped_without_locale);
                    if(!wcscmp(scoped,scoped_without_locale))scoped_without_locale[0]=0;
                }
            }
        }
    }
    if(topic==title){
        const wchar_t *separator=title;
        while((separator=wcsstr(separator,L" - "))!=NULL){separator+=3;topic=separator;}
    }
    NormalizeFolderWords(topic,keywords,_countof(keywords));
    FolderProjectCode(keywords,project_code,_countof(project_code));
    size_t keyword_length=wcslen(keywords);
    BOOL distinctive=(keyword_length>=6&&wcschr(keywords,L' '))||
        (keyword_length>=5&&wcspbrk(keywords,L"0123456789")&&wcsspn(keywords,L"0123456789")<keyword_length);
    for(const wchar_t *p=topic+(*topic!=0);!distinctive&&*p;p++)
        distinctive=keyword_length>=6&&IsCharLowerW(p[-1])&&IsCharUpperW(*p);

    int rank=0;
    for(size_t i=0;i<scan->count;i++){
        const FolderDiscoveryItem *item=&scan->items[i];
        if(item->key[0])break; /* The sort puts directories without issue keys first. */
        if(!item->words[0])continue;
        const wchar_t *words=item->words;
        int score=0;
        if(MatchFolderPhrase(words,full,TRUE))score=5;
        else if(scoped[0]&&MatchFolderPhrase(words,scoped,TRUE))score=4;
        else if(distinctive&&MatchFolderPhrase(words,keywords,FALSE))score=3;
        else if(scoped_without_locale[0]&&MatchFolderPhrase(words,scoped_without_locale,TRUE))score=2;
        else if(project_code[0]&&MatchFolderPhrase(words,project_code,FALSE))score=1;
        if(!score||score<rank)continue;
        if(score>rank){rank=score;matches->count=0;}
        AddFolderDiscoveryMatch(matches,item);
    }
}

static void FreeFolderDiscovery(FolderDiscovery *job)
{
    if(job){free(job->items);free(job);}
}

static BOOL JoinDiscoveredFolder(const wchar_t *root,const wchar_t *name,wchar_t *path,size_t capacity)
{
    size_t length=wcslen(root);
    int written=swprintf(path,capacity,L"%ls%ls%ls",root,length&&root[length-1]==L'\\'?L"":L"\\",name);
    return written>=0&&(size_t)written<capacity;
}

static void ScanDiscoveredFolders(FolderDiscovery *job)
{
    wchar_t pattern[TASK_FOLDER_PATH_CAP];
    if(!JoinDiscoveredFolder(job->root,L"*",pattern,_countof(pattern)))return;
    WIN32_FIND_DATAW data;
    HANDLE find=FindFirstFileW(pattern,&data);
    if(find==INVALID_HANDLE_VALUE){job->complete=GetLastError()==ERROR_FILE_NOT_FOUND;return;}
    for(;;){
        if((data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)&&wcscmp(data.cFileName,L".")&&wcscmp(data.cFileName,L"..")){
            if(job->count==job->capacity){
                if(job->capacity>SIZE_MAX/2/sizeof(*job->items))break;
                size_t capacity=job->capacity?job->capacity*2:64;
                FolderDiscoveryItem *items=realloc(job->items,capacity*sizeof(*items));
                if(!items)break;
                job->items=items;job->capacity=capacity;
            }
            FolderDiscoveryItem *item=&job->items[job->count++];
            item->key[0]=0;
            const wchar_t *project=FolderNameAfterDate(data.cFileName);
            FolderNameKey(project,item->key);
            wcscpy_s(item->name,_countof(item->name),data.cFileName);
            if(!item->key[0])NormalizeFolderWords(project,item->words,_countof(item->words));
        }
        if(FindNextFileW(find,&data))continue;
        job->complete=GetLastError()==ERROR_NO_MORE_FILES;
        break;
    }
    FindClose(find);
    if(job->complete&&job->count>1)qsort(job->items,job->count,sizeof(*job->items),CompareFolderCatalogueItems);
}

static FolderDiscoveryMatches FindTaskFolderMatches(const FolderDiscovery *scan,const TaskItem *task)
{
    FolderDiscoveryMatches matches={0};
    if(!scan||!scan->count)return matches;
    FolderDiscoveryItem term={0};
    wcscpy_s(term.key,_countof(term.key),task->key);
    const FolderDiscoveryItem *items=scan->items;
    const FolderDiscoveryItem *match=bsearch(&term,items,scan->count,sizeof(*items),CompareDiscoveredFolders);
    if(match){
        size_t index=match-items;
        while(index&&!_wcsicmp(items[index-1].key,term.key))index--;
        for(;index<scan->count&&!_wcsicmp(items[index].key,term.key);index++)AddFolderDiscoveryMatch(&matches,&items[index]);
    }else FindFoldersByTitle(scan,task,&matches);
    return matches;
}

static BOOL DiscoveredTaskFolder(const FolderDiscovery *scan,const TaskItem *task,wchar_t *path,size_t capacity,BOOL *ambiguous)
{
    FolderDiscoveryMatches matches=FindTaskFolderMatches(scan,task);
    *ambiguous=matches.count>1;
    return matches.count==1&&JoinDiscoveredFolder(scan->root,matches.items[0]->name,path,capacity)&&TaskFolderPathSyntax(path);
}

static wchar_t *FindDiscoveredTaskFolder(TaskItem *task)
{
    wchar_t path[TASK_FOLDER_PATH_CAP];
    return DiscoveredTaskFolder(g_folder_discovery,task,path,_countof(path),&task->folder_ambiguous)?DuplicateWide(path):NULL;
}

static BOOL RefreshDiscoveredTaskFolders(void)
{
    BOOL changed=FALSE;
    for(int i=0;i<g_task_count;i++){
        TaskItem *task=&g_tasks[i];
        if(!task->folder_loaded||(task->folder_path&&!task->folder_automatic))continue;
        BOOL ambiguous=task->folder_ambiguous;
        wchar_t *path=FindDiscoveredTaskFolder(task);
        changed|=ambiguous!=task->folder_ambiguous;
        if((!path&&!task->folder_path)||(path&&task->folder_path&&!wcscmp(path,task->folder_path))){free(path);continue;}
        if(g_folder_notice.window&&g_folder_notice.task==i)CloseTaskFolderNotice();
        CloseTaskFolderWatch(task);
        free(task->folder_path);
        task->folder_path=path;
        task->folder_automatic=path!=NULL;
        task->folder_unavailable=FALSE;
        task->folder_error=ERROR_SUCCESS;
        task->folder_recheck=path!=NULL;
        task->folder_checked_at=task->folder_shake_started=0;
        task->folder_revision++;
        changed=TRUE;
    }
    if(changed){
        if(g_list){
            g_task_mark_columns.valid=FALSE;
            CancelTaskListTip();
            InvalidateRect(g_list,NULL,FALSE);
        }
        RefreshDesktopWidgetFolderWarning();
    }
    return changed;
}

static DWORD WINAPI RunFolderDiscovery(void *parameter)
{
    FolderDiscovery *job=parameter;
    ScanDiscoveredFolders(job);
    if(!PostMessageW(job->owner,WM_FOLDER_DISCOVERY,0,(LPARAM)job))FreeFolderDiscovery(job);
    return 0;
}

static BOOL StartFolderDiscovery(const wchar_t *root,ULONG generation,BOOL preview)
{
    FolderDiscovery *job=calloc(1,sizeof(*job));
    if(!job)return FALSE;
    job->owner=g_window;job->generation=generation;job->preview=preview;
    wcscpy_s(job->root,_countof(job->root),root);
    if(QueueUserWorkItem(RunFolderDiscovery,job,WT_EXECUTELONGFUNCTION))return TRUE;
    FreeFolderDiscovery(job);
    return FALSE;
}

static void QueueFolderDiscoveryPreview(void)
{
    if(!g_folder_preview.active||!g_folder_preview.root[0]||g_folder_preview.pending||g_folder_preview.finished)return;
    g_folder_preview.pending=StartFolderDiscovery(g_folder_preview.root,g_folder_preview.generation,TRUE);
    g_folder_preview.finished=!g_folder_preview.pending;
}

static void ClearFolderDiscoveryPreview(void)
{
    ++g_folder_preview.generation;
    g_folder_preview.root[0]=0;
    g_folder_preview.active=g_folder_preview.finished=FALSE;
    FreeFolderDiscovery(g_folder_preview.result);g_folder_preview.result=NULL;
}

static void SetFolderDiscoveryPreview(const wchar_t *root)
{
    if(!_wcsicmp(root,g_folder_discovery_root)){
        if(g_folder_preview.active)ClearFolderDiscoveryPreview();
        return;
    }
    if(g_folder_preview.active&&!wcscmp(g_folder_preview.root,root))return;
    ClearFolderDiscoveryPreview();
    g_folder_preview.active=TRUE;
    wcscpy_s(g_folder_preview.root,_countof(g_folder_preview.root),root);
    g_folder_preview.finished=*root&&!TaskFolderPathSyntax(root);
    QueueFolderDiscoveryPreview();
}

static void QueueFolderDiscovery(void)
{
    ULONGLONG now=GetTickCount64();
    if(!g_folder_discovery_root[0]||(!g_task_count&&g_folder_discovery_attempted)||g_folder_discovery_pending||now<g_folder_discovery_due)return;
    g_folder_discovery_due=now+FOLDER_DISCOVERY_INTERVAL_MS;
    g_folder_discovery_pending=StartFolderDiscovery(g_folder_discovery_root,g_folder_discovery_generation,FALSE);
    if(!g_folder_discovery_pending&&!g_folder_discovery_attempted){
        g_folder_discovery_attempted=TRUE;
        RequestFolderBindingRefresh();
    }
}

static void FinishFolderDiscovery(FolderDiscovery *job)
{
    if(job->preview){
        g_folder_preview.pending=FALSE;
        if(g_folder_preview.active&&job->generation==g_folder_preview.generation){
            g_folder_preview.finished=TRUE;
            if(job->complete)g_folder_preview.result=job;
            else FreeFolderDiscovery(job);
            RequestFolderBindingRefresh();
        }else{
            FreeFolderDiscovery(job);
            QueueFolderDiscoveryPreview();
            RequestFolderBindingRefresh();
        }
        return;
    }
    g_folder_discovery_pending=FALSE;
    BOOL refresh=job->generation==g_folder_discovery_generation&&!g_folder_discovery_attempted;
    if(job->generation==g_folder_discovery_generation){
        g_folder_discovery_attempted=TRUE;
        g_folder_discovery_due=GetTickCount64()+FOLDER_DISCOVERY_INTERVAL_MS;
    }
    if(job->complete&&job->generation==g_folder_discovery_generation&&!SameFolderCatalogue(g_folder_discovery,job)){
        BOOL arrived=!g_folder_discovery;
        FreeFolderDiscovery(g_folder_discovery);
        g_folder_discovery=job;
        if(RefreshDiscoveredTaskFolders()||arrived)refresh=TRUE;
    }else FreeFolderDiscovery(job);
    if(refresh)RequestFolderBindingRefresh();
    CheckVisibleTaskFolders();
    QueueFolderDiscovery();
}

static void LoadFolderDiscoveryRoot(void)
{
    wchar_t value[TASK_FOLDER_VALUE_CAP],path[TASK_FOLDER_PATH_CAP];
    DWORD bytes=sizeof(path);
    if(GetPrivateProfileStringW(L"FolderDiscovery",L"Root",L"",value,_countof(value),g_settings_path)&&
        CryptStringToBinaryW(value,0,CRYPT_STRING_BASE64,(BYTE*)path,&bytes,NULL,NULL)&&bytes>=sizeof(wchar_t)&&
        bytes%sizeof(wchar_t)==0&&!path[bytes/sizeof(wchar_t)-1]&&TaskFolderPathSyntax(path))
        wcscpy_s(g_folder_discovery_root,_countof(g_folder_discovery_root),path);
}

static BOOL SaveFolderDiscoveryRoot(const wchar_t *root)
{
    if(!wcscmp(root,g_folder_discovery_root))return TRUE;
    wchar_t value[TASK_FOLDER_VALUE_CAP];
    DWORD capacity=_countof(value);
    if(*root&&(!TaskFolderPathSyntax(root)||!CryptBinaryToStringW((const BYTE*)root,(DWORD)((wcslen(root)+1)*sizeof(wchar_t)),
        CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,value,&capacity)))return FALSE;
    if(!WritePrivateProfileStringW(L"FolderDiscovery",L"Root",*root?value:NULL,g_settings_path))return FALSE;
    wcscpy_s(g_folder_discovery_root,_countof(g_folder_discovery_root),root);
    ++g_folder_discovery_generation;g_folder_discovery_due=0;
    g_folder_discovery_attempted=FALSE;
    FreeFolderDiscovery(g_folder_discovery);g_folder_discovery=NULL;
    if(g_folder_preview.result&&!_wcsicmp(g_folder_preview.result->root,root)){
        g_folder_discovery=g_folder_preview.result;g_folder_preview.result=NULL;
        g_folder_discovery->preview=FALSE;g_folder_discovery->generation=g_folder_discovery_generation;
        g_folder_discovery_attempted=TRUE;
        g_folder_discovery_due=GetTickCount64()+FOLDER_DISCOVERY_INTERVAL_MS;
    }
    ClearFolderDiscoveryPreview();
    RefreshDiscoveredTaskFolders();
    RefreshWidgetFolderDetailsRows();
    QueueFolderDiscovery();
    return TRUE;
}
