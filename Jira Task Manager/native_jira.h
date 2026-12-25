#ifndef FTASKS_NATIVE_JIRA_H
#define FTASKS_NATIVE_JIRA_H
#include <windows.h>
#include "native_images.h"
#include "native_avatar_cache.h"
#include "native_token_info.h"
#include "native_due_date.h"
#define JIRA_MAX_TASKS 10000
#define JIRA_MAX_TRANSITIONS 128
#define JIRA_MAX_RATINGS 16
#define JIRA_MAX_COMMENTS 1000
typedef struct JiraUserIdentity { wchar_t account_id[256],key[256],name[256]; } JiraUserIdentity;
typedef struct JiraReporter { wchar_t display[256],id[258]; } JiraReporter;
typedef struct JiraItem {
    wchar_t key[80], summary[1024], status_id[80], status_name[128], category[32];
    wchar_t id[80],updated[80]; /* Stable ID and server revision for detail reuse. */
    wchar_t latest_comment[2048];
    wchar_t latest_comment_id[80],latest_comment_author[256];
    JiraUserIdentity latest_comment_identity;
    wchar_t latest_comment_email[256],latest_comment_created[64];
    BOOL assigned_to_me,reported_by_me;
    wchar_t due_date[11];
    ULONGLONG created_utc;
} JiraItem;
/* Only confirmed departures (pending=0) can generate a return. Keep failed
   checks separately from the visible list, including across restarts. */
typedef struct JiraDeparture { wchar_t id[21]; WORD pending; } JiraDeparture;
typedef enum JiraAssignmentKind { JIRA_UNASSIGNED=1,JIRA_TRANSFERRED,JIRA_RETURNED } JiraAssignmentKind;
typedef struct JiraAssignmentEvent {
    JiraAssignmentKind kind;
    wchar_t key[80],summary[192],owner[128],revision[80];
    ULONGLONG occurred;
} JiraAssignmentEvent;
typedef struct JiraFieldChange {
    int category,edge; /* Plan start/end use one preference. */
    BOOL own;
    ULONGLONG occurred;
    wchar_t key[80],revision[64],author[64],before[64],after[64];
} JiraFieldChange;
typedef struct JiraPlanFields { char start[36],end[36];BOOL checked; } JiraPlanFields;
typedef struct JiraPlanPeriod { wchar_t start[11],end[11]; BOOL unavailable; } JiraPlanPeriod;
typedef struct JiraSnapshot { JiraItem *items; int count; wchar_t account[256]; JiraUserIdentity identity; wchar_t server[800];
    wchar_t comment_filter[2048];BOOL refresh_cache;ULONGLONG credential_stamp;
    JiraDeparture *departures;int departure_count;
    JiraAssignmentEvent *assignments;int assignment_count; /* Transient, never cached. */
    JiraFieldChange *changes;int change_count,change_capacity;
    JiraPlanFields plan_fields;
    JiraPlanPeriod *periods; /* Same order as the live membership index, never read from the detail cache. */
    ULONGLONG *resolved; /* Live resolutiondate values, independent of the detail cache layout. */
    JiraReporter *reporters; /* Live grouping keys and display names, never persisted. */
    wchar_t **components; /* Live per-issue lists of NUL-terminated names. NULL means unavailable. */
    /* A partial read invalidates detail reuse, not the last full revision.
       Keep the latter for assignment history. Never serialized. */
    BYTE dirty[(JIRA_MAX_TASKS+7)/8];
} JiraSnapshot;
static inline void JiraInvalidateDetail(JiraSnapshot *s,int i)
{if((unsigned)i<JIRA_MAX_TASKS)s->dirty[i/8]|=(BYTE)(1u<<(i%8));}
typedef struct JiraRatingOption { wchar_t id[80], value[64]; } JiraRatingOption;
typedef struct JiraTransitionItem {
    wchar_t id[80], name[128], status_name[128], category[32], rating_field_id[80];
    JiraRatingOption ratings[JIRA_MAX_RATINGS];int rating_count,field_count;
    wchar_t status_id[80];
} JiraTransitionItem;
typedef struct JiraTransitions { JiraTransitionItem items[JIRA_MAX_TRANSITIONS]; int count; } JiraTransitions;
#define JIRA_COMMENT_MAX_IMAGES 4
#define JIRA_FEED_MAX_IMAGES 16
typedef struct JiraCommentImage {
    wchar_t reference[512],filename[256],attachment_id[80];
    int kind,error; /* reference: 1 filename, 2 URL, 3 attachment/media ID; error: 1 unavailable, 2 size, 3 unsafe, 4 decode, 5 limit */
    NativeImage *image;
} JiraCommentImage;
typedef struct JiraComment {
    wchar_t id[80], author[256], created[64], body[2048];
    JiraUserIdentity identity;
    wchar_t email[256];
    JiraCommentImage *images;int image_count;
    wchar_t avatar_url[512],profile_url[1024];NativeImage *avatar;
} JiraComment;
typedef struct JiraComments { JiraComment *items; int count; } JiraComments;
typedef struct JiraConnection {
    wchar_t host[256], prefix[512], error[256];
    wchar_t *token; unsigned short port;
    size_t token_chars;
    BOOL write_attempted;
    const wchar_t *excluded_emails; /* Borrowed for the connection lifetime; NULL uses the default. */
    const volatile LONG *cancelled;
    size_t *image_bytes_remaining; /* Borrowed transfer budget, charged even on partial failures. */
    NativeAvatarCache avatar_cache; /* Server/account-scoped encoded media only; never credentials. */
    void *session, *connection;
    BOOL (*send)(struct JiraConnection *,const wchar_t *,const wchar_t *,const char *,char **,size_t *);
    /* Optional local notification journal. Failure prevents an untracked POST. */
    BOOL (*before_status_write)(void *,const wchar_t *,const wchar_t *,const wchar_t *);
    void (*after_status_write)(void *,BOOL);
    void *status_write_context;
    BOOL request_sent;DWORD response_status; /* Last request, not cumulative write_attempted. */
    BOOL connection_failed;
    BOOL switch_unavailable;wchar_t switch_status[128]; /* Successful preflight, but no start/pause transition. */
    ULONGLONG read_deadline; /* Temporary GET-only budget; never retries or constrains a POST. */
    ULONGLONG credential_stamp; /* Credential Manager LastWritten; never token material. */
    DWORD retry_after_seconds;
    JiraSnapshot account_cache;BOOL account_cache_verified; /* Metadata only, no item ownership. */
    wchar_t snapshot_cache_path[MAX_PATH]; /* Optional encrypted restart baseline. */
    BOOL track_assignments;
    UINT change_mask;
    BOOL load_plan;
} JiraConnection;
BOOL JiraConnect(JiraConnection *client);
BOOL JiraParseUrl(JiraConnection *client,const wchar_t *url);
int JiraParseInterval(const wchar_t *text);
BOOL JiraGetUrl(wchar_t *url,size_t capacity);
BOOL JiraConnectWithToken(JiraConnection *client,const wchar_t *url,const wchar_t *token);
BOOL JiraSaveAccount(const wchar_t *url,const wchar_t *token);
BOOL JiraHasAccount(void);
ULONGLONG JiraSavedCredentialStamp(void);
BOOL JiraSignOut(void);
BOOL JiraVerifyAccount(JiraConnection *client,wchar_t *account,size_t capacity);
BOOL JiraSeedAccount(JiraConnection *client,const JiraSnapshot *verified);
BOOL JiraConfigureSnapshotCache(JiraConnection *client,const wchar_t *settings_path);
BOOL JiraSnapshotCacheRemove(const wchar_t *settings_path);
void JiraDisconnect(JiraConnection *client);
BOOL JiraLoad(JiraConnection *client,JiraSnapshot *snapshot);
BOOL JiraLoadWithComments(JiraConnection *client,JiraSnapshot *snapshot,BOOL include_comments);
BOOL JiraLoadWithReporter(JiraConnection *client,JiraSnapshot *snapshot,BOOL include_comments);
BOOL JiraRefreshWithReporter(JiraConnection *client,const JiraSnapshot *previous,JiraSnapshot *snapshot);
/* On cold start, transfer the verified disk baseline to the caller for status comparison. */
BOOL JiraRefreshAfterRestart(JiraConnection *client,JiraSnapshot *baseline,JiraSnapshot *snapshot);
typedef struct JiraWorkHistory {
    wchar_t id[80],updated[80],status[80];
    int index;
    ULONGLONG entered;
    BOOL complete;
} JiraWorkHistory;
BOOL JiraReadWorkHistory(JiraConnection *c,JiraWorkHistory *rows,int count);
/* Sparse status/ownership response for explicit issue keys; never a task feed. */
BOOL JiraReadIssueStatuses(JiraConnection *client,const wchar_t (*keys)[80],int count,JiraSnapshot *snapshot);
BOOL JiraReadIssueStatusesWithin(JiraConnection *client,const wchar_t (*keys)[80],int count,JiraSnapshot *snapshot,DWORD milliseconds);
BOOL JiraMergeReported(JiraSnapshot *assigned,const JiraSnapshot *reported);
BOOL JiraReadTransitions(JiraConnection *client,const wchar_t *key,JiraTransitions *transitions);
BOOL JiraReadComments(JiraConnection *client,const wchar_t *key,JiraComments *comments);
void JiraLoadCommentImages(JiraConnection *client,const wchar_t *key,JiraComments *comments);
void JiraLoadCommentAuthorMedia(JiraConnection *client,JiraComments *comments);
BOOL JiraConfigureAvatarCache(JiraConnection *client,const wchar_t *settings_path,const wchar_t *account_identity);
BOOL JiraCommentIsOwn(const JiraComment *comment,const JiraSnapshot *snapshot);
BOOL JiraLatestCommentIsOwn(const JiraItem *item,const JiraSnapshot *snapshot);
void JiraFilterComments(JiraComments *comments,const wchar_t *excluded_emails);
BOOL JiraPostComment(JiraConnection *client,const wchar_t *key,const wchar_t *comment);
void JiraFreeComments(JiraComments *comments);
BOOL JiraPostTransition(JiraConnection *client,const wchar_t *key,const wchar_t *transition_id);
BOOL JiraPostTransitionWithInput(JiraConnection *client,const wchar_t *key,const wchar_t *transition_id,
    const wchar_t *field_id,const wchar_t *option_id,const wchar_t *comment);
BOOL JiraPostKnownTransitionWithInput(JiraConnection *client,const wchar_t *key,const JiraTransitionItem *transition,
    const wchar_t *field_id,const wchar_t *option_id,const wchar_t *comment);
BOOL JiraBuildTransitionBody(const wchar_t *transition_id,const wchar_t *field_id,const wchar_t *option_id,
    const wchar_t *comment,char **body,size_t *length);
BOOL JiraSwitch(JiraConnection *client,const wchar_t *key);
void JiraFreeSnapshot(JiraSnapshot *snapshot);
/* Parse complete responses independently of transport, also used by fixture tests. */
BOOL JiraParsePage(const char *json,size_t length,JiraSnapshot *snapshot,int *total,int *start);
BOOL JiraParsePageFiltered(const char *json,size_t length,JiraSnapshot *snapshot,int *total,int *start,const wchar_t *excluded_emails);
BOOL JiraParseTransitions(const char *json,size_t length,JiraTransitions *transitions);
void JiraNormalizeStatusName(wchar_t name[128],const wchar_t *id);
BOOL JiraParseComments(const char *json,size_t length,JiraComments *comments,int *total,int *start);
BOOL JiraCheckHttpStatus(JiraConnection *client,DWORD status);
#endif
