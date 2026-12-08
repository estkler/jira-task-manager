#ifndef NATIVE_ACTIVITY_FEED_H
#define NATIVE_ACTIVITY_FEED_H

/* Bounded local history. Jira refreshes supply the events; the feed never polls. */
enum { ACTIVITY_LIMIT=60 };
typedef enum ActivityKind { ACTIVITY_TASK=1, ACTIVITY_COMMENT, ACTIVITY_STATUS, ACTIVITY_UPDATE } ActivityKind;
typedef struct ActivityEntry {
    ULONGLONG occurred, detected;
    ActivityKind kind;
    BOOL unread;
    wchar_t key[80], detail[192], reference[80];
} ActivityEntry;
typedef struct ActivityFeed {
    UINT count;
    ActivityEntry entries[ACTIVITY_LIMIT];
} ActivityFeed;

static ULONGLONG ActivityTime(const ActivityEntry *entry)
{
    return entry->occurred?entry->occurred:entry->detected;
}

static BOOL ActivityInsert(ActivityFeed *feed,const ActivityEntry *entry)
{
    UINT position=0;
    for(UINT i=0;i<feed->count;i++){
        const ActivityEntry *old=&feed->entries[i];
        if(entry->reference[0]&&entry->kind==old->kind&&!wcscmp(entry->key,old->key)&&
            !wcscmp(entry->reference,old->reference))return FALSE;
        if(ActivityTime(old)>ActivityTime(entry))position=i+1;
    }
    if(position==ACTIVITY_LIMIT)return FALSE;
    feed->count=min(feed->count+1,(UINT)ACTIVITY_LIMIT);
    memmove(feed->entries+position+1,feed->entries+position,(feed->count-position-1)*sizeof(*entry));
    feed->entries[position]=*entry;
    return TRUE;
}

static UINT ActivityUnread(const ActivityFeed *feed)
{
    UINT unread=0;
    for(UINT i=0;i<feed->count;i++)unread+=feed->entries[i].unread!=FALSE;
    return unread;
}

static BOOL ActivityLoad(ActivityFeed *feed,const wchar_t *path)
{
    feed->count=0;
    FILE *file=_wfopen(path,L"rb");
    if(!file)return FALSE;
    DWORD version=0,count=0;
    BOOL valid=fread(&version,sizeof(version),1,file)==1&&version==1&&
        fread(&count,sizeof(count),1,file)==1&&count<=ACTIVITY_LIMIT&&
        fread(feed->entries,sizeof(*feed->entries),count,file)==count;
    fclose(file);
    if(!valid)return FALSE;
    for(DWORD i=0;i<count;i++){
        ActivityEntry *entry=&feed->entries[i];
        if(entry->kind<ACTIVITY_TASK||entry->kind>ACTIVITY_UPDATE)return FALSE;
        entry->key[_countof(entry->key)-1]=0;
        entry->detail[_countof(entry->detail)-1]=0;
        entry->reference[_countof(entry->reference)-1]=0;
    }
    feed->count=count;
    return TRUE;
}

static BOOL ActivitySave(const ActivityFeed *feed,const wchar_t *path)
{
    if(!path[0])return FALSE;
    wchar_t temp[MAX_PATH];
    int size=swprintf(temp,_countof(temp),L"%ls.tmp",path);
    if(size<0||size>=_countof(temp))return FALSE;
    FILE *file=_wfopen(temp,L"wb");
    if(!file)return FALSE;
    DWORD version=1,count=feed->count;
    BOOL written=fwrite(&version,sizeof(version),1,file)==1&&fwrite(&count,sizeof(count),1,file)==1&&
        fwrite(feed->entries,sizeof(*feed->entries),count,file)==count;
    BOOL closed=fclose(file)==0;
    if(written&&closed&&MoveFileExW(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return TRUE;
    DeleteFileW(temp);
    return FALSE;
}

#endif
