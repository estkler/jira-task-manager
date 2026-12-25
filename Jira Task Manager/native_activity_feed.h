#ifndef NATIVE_ACTIVITY_FEED_H
#define NATIVE_ACTIVITY_FEED_H

#include <limits.h>

/* Jira refreshes supply events. The widget shows a recent slice of local history. */
enum { ACTIVITY_RECENT_LIMIT=60, ACTIVITY_HISTORY_VERSION=2 };
typedef enum ActivityKind { ACTIVITY_TASK=1, ACTIVITY_COMMENT, ACTIVITY_STATUS, ACTIVITY_UPDATE,
    ACTIVITY_UNASSIGNED, ACTIVITY_TRANSFERRED, ACTIVITY_RETURNED, ACTIVITY_FIELD } ActivityKind;
typedef struct ActivityEntry {
    ULONGLONG occurred, detected;
    ActivityKind kind;
    BOOL unread;
    wchar_t key[80], detail[192], reference[80];
} ActivityEntry;
typedef struct ActivityFeed {
    UINT count,capacity;
    ActivityEntry *entries;
} ActivityFeed;

static void ActivityFree(ActivityFeed *feed)
{
    free(feed->entries);
    *feed=(ActivityFeed){0};
}

static UINT ActivityRecentCount(const ActivityFeed *feed)
{
    return min(feed->count,(UINT)ACTIVITY_RECENT_LIMIT);
}

static ULONGLONG ActivityTime(const ActivityEntry *entry)
{
    return entry->occurred?entry->occurred:entry->detected;
}

static BOOL ActivityInsert(ActivityFeed *feed,const ActivityEntry *entry)
{
    if(entry->reference[0])for(UINT i=0;i<feed->count;i++){
        const ActivityEntry *old=&feed->entries[i];
        if(entry->kind==old->kind&&!wcscmp(entry->key,old->key)&&
            !wcscmp(entry->reference,old->reference))return FALSE;
    }
    if(feed->count==feed->capacity){
        if(feed->count==INT_MAX)return FALSE;
        UINT capacity=feed->capacity?min(feed->capacity*2U,(UINT)INT_MAX):16U;
        ActivityEntry *entries=realloc(feed->entries,(size_t)capacity*sizeof(*entry));
        if(!entries)return FALSE;
        feed->entries=entries;feed->capacity=capacity;
    }
    UINT position=0,end=feed->count;
    ULONGLONG time=ActivityTime(entry);
    while(position<end){
        UINT middle=position+(end-position)/2;
        if(ActivityTime(&feed->entries[middle])>time)position=middle+1;
        else end=middle;
    }
    memmove(feed->entries+position+1,feed->entries+position,(feed->count-position)*sizeof(*entry));
    feed->entries[position]=*entry;
    feed->count++;
    return TRUE;
}

static UINT ActivityUnread(const ActivityFeed *feed)
{
    UINT unread=0;
    for(UINT i=0;i<ActivityRecentCount(feed);i++)unread+=feed->entries[i].unread!=FALSE;
    return unread;
}

static BOOL ActivityLoad(ActivityFeed *feed,const wchar_t *path)
{
    ActivityFree(feed);
    FILE *file=_wfopen(path,L"rb");
    if(!file)return FALSE;
    DWORD version=0,count=0;
    BOOL valid=fread(&version,sizeof(version),1,file)==1&&fread(&count,sizeof(count),1,file)==1&&
        (version==ACTIVITY_HISTORY_VERSION||(version==1&&count<=ACTIVITY_RECENT_LIMIT))&&
        count<=INT_MAX&&_fseeki64(file,0,SEEK_END)==0&&
        _ftelli64(file)==(LONGLONG)(sizeof(version)+sizeof(count))+(LONGLONG)count*sizeof(*feed->entries)&&
        _fseeki64(file,sizeof(version)+sizeof(count),SEEK_SET)==0;
    if(valid&&count){
        feed->entries=malloc((size_t)count*sizeof(*feed->entries));
        valid=feed->entries&&fread(feed->entries,sizeof(*feed->entries),count,file)==count;
    }
    fclose(file);
    for(DWORD i=0;valid&&i<count;i++){
        ActivityEntry *entry=&feed->entries[i];
        valid=entry->kind>=ACTIVITY_TASK&&entry->kind<=ACTIVITY_FIELD&&
            (!i||ActivityTime(&feed->entries[i-1])>=ActivityTime(entry));
        entry->key[_countof(entry->key)-1]=0;
        entry->detail[_countof(entry->detail)-1]=0;
        entry->reference[_countof(entry->reference)-1]=0;
    }
    if(!valid){ActivityFree(feed);return FALSE;}
    feed->count=feed->capacity=count;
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
    DWORD version=ACTIVITY_HISTORY_VERSION,count=feed->count;
    BOOL written=fwrite(&version,sizeof(version),1,file)==1&&fwrite(&count,sizeof(count),1,file)==1&&
        (!count||fwrite(feed->entries,sizeof(*feed->entries),count,file)==count);
    BOOL closed=fclose(file)==0;
    if(written&&closed&&MoveFileExW(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return TRUE;
    DeleteFileW(temp);
    return FALSE;
}

#endif
