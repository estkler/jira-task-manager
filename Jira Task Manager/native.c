#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <wtsapi32.h>
#include <wincrypt.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <math.h>
#include "time_input.h"
#include "workday_clock.h"
#include "native_jira.h"
#include "native_jira_cache.h"
#include "native_notes.h"
#include "native_new_tasks.h"
#include "native_bookmarks.h"
#include "native_notifications.h"
#include "native_lifecycle.h"
#include "native_identity.h"
#include "native_update.h"
#include "native_refresh_interval.h"
#include "native_auto_refresh.h"

#define APP_VERSION L"0.10.20"
#define TASK_FOLDER_PATH_CAP 4096
#define APP_TITLE TASK_MANAGER_TITLE
#define WM_TRAYICON (WM_APP + 1)

#define IDC_SEARCH       1001
#define IDC_CLEAR_SEARCH 1015
#define IDC_FILTER       1002
#define IDC_TAB_ALL      1003
#define IDC_TAB_CURRENT  1004
#define IDC_TAB_DONE     1005
#define IDC_TAB_REPORTED 1018
#define IDC_TAB_ASSIGNED 1019
#define IDC_TASKS        1006
#define IDC_TIMER        1007
#define IDC_UPDATED      1008
#define IDC_REFRESH      1009
#define IDC_PLAN         1012
#define IDC_WEEK         1064
#define IDC_COMMENTS     1010
#define IDC_THEME        1011
#define IDC_SETTINGS     1013
#define IDC_START_EDIT   1016
#define IDC_NOTE_EDIT    1017
#define IDC_TRANSITION_RATING 1020
#define IDC_TRANSITION_COMMENT 1030
#define IDC_TRANSITION_REMEMBER 1031
#define IDC_TRANSITION_HELPER 1032
#define IDC_TRANSITION_HELPER_MAX 1033
#define IDC_TRANSITION_CLOSE 1034
#define IDC_POPOVER_TEXT 1040
#define IDC_POPOVER_INPUT 1041
#define IDC_POPOVER_SEND 1042
#define IDC_POPOVER_PIN 1043
#define IDC_POPOVER_CLOSE 1044
#define IDC_POPOVER_KEY 1045
#define IDC_BOOKMARKS 1046
#define IDC_BOOKMARK_CAPTION 1047
#define IDC_INITIAL_RETRY 1048
#define WM_INITIAL_LOAD (WM_APP+80)
#define COMMENTS_COLUMN  3
#define STATUS_COLUMN    4
#define DUE_COLUMN       5

#define IDM_STATUS_BASE  2000
#define IDM_FILTER_BASE  2100
#define IDM_TIMER_RESET  2202
#define IDM_TIMER_PORTAL 2203
#define IDM_TIMER_DURATION 2204
#define IDM_TRAY_OPEN    2301
#define IDM_TRAY_EXIT    2302
#define IDM_TRAY_WIDGET  2303
#define IDM_TRAY_MUTE    2304
#define IDM_TASK_NOTE    2350
#define IDM_TASK_COMMENTS 2351
#define IDM_TASK_BOOKMARK 2352
#define IDM_TASK_COPY_TITLE 2353
#define IDM_TASK_COPY_LINK 2354
#define IDM_TASK_DIM     2355
#define IDM_TASK_PIN     2356
#define IDM_TASK_FOLDER_OPEN 2357
#define IDM_TASK_FOLDER_PICK 2358
#define IDM_TASK_FOLDER_CLEAR 2359
#define IDM_MARK_RESET_FAVORITES 2370
#define IDM_MARK_RESET_DIMMED 2371
#define IDM_MARK_RESET_PINNED 2372
#define IDM_MARK_RESET_ALL 2373
#define IDM_CREATE_ISSUE 2374
#define IDM_BOOKMARK_EDIT 2360
#define IDM_BOOKMARK_CLEAR 2361

typedef enum TaskStatus {
    STATUS_TODO,
    STATUS_HOLD,
    STATUS_PROGRESS,
    STATUS_REVIEW,
    STATUS_DONE,
    STATUS_CANCELED,
    STATUS_COUNT
} TaskStatus;

typedef struct TaskItem {
    const wchar_t *key;
    const wchar_t *summary;
    TaskStatus status;
    BOOL active;
    const wchar_t *latest_comment;
    wchar_t *local_note;
    BOOL is_new;
    BOOL assigned_to_me,reported_by_me;
    const wchar_t *latest_comment_id;
    BOOL unread_comment;
    ULONGLONG comment_pulse_started;
    BOOL note_load_failed;
    const wchar_t *due_date;
    ULONGLONG created_utc;
    wchar_t *folder_path;
    BOOL folder_loaded;
    BOOL folder_automatic,folder_ambiguous;
    BOOL folder_unavailable;
    DWORD folder_error;
    BOOL folder_recheck;
    ULONG folder_revision;
    HANDLE folder_watch;
    ULONGLONG folder_checked_at;
    ULONGLONG folder_shake_started;
    JiraPlanPeriod plan;
    ULONGLONG resolved_utc;
    int snapshot_index; /* Follows the task through active-first reordering. */
} TaskItem;

static TaskItem *g_tasks;
static int g_task_count;
static JiraSnapshot g_snapshot;
static wchar_t g_status_names[64][128];
static wchar_t g_status_ids[64][80];
static int g_status_categories[64]; /* 0 new, 1 indeterminate, 2 done */
static int g_status_count;
static BOOL g_jira_busy, g_jira_stale=TRUE;
typedef enum { SYNC_FAILED, SYNC_OFFLINE, SYNC_AUTH, SYNC_FORBIDDEN, SYNC_LIMIT } SyncFailure;
static SyncFailure g_sync_failure;
static HANDLE g_jira_thread;
static SYSTEMTIME g_updated_time;
static wchar_t g_jira_message[256];
static volatile LONG g_jira_closing;
static volatile LONG g_comment_load_cancelled;
static UINT g_comment_load_generation,g_next_popover_generation;
static BOOL g_update_handoff;
static int g_completion_active_count;
static BOOL g_status_sync_warning;
#define WM_JIRA_RESULT (WM_APP+20)
#include "native_status_activity.h"
#include "native_activity_feed.h"
#include "native_status_marks.h"
static NativeStatusMarks g_status_marks;
static HWND g_status_mark_window;
static NativeStatusMark g_status_mark_shown;
typedef struct JiraJob {
    int action; /* 0 refresh, 1 transitions, 2 explicit transition, 3 switch, 4 read comments, 5 post comment, 6 targeted status read */
    wchar_t key[80], transition[80], transition_field[80], transition_option[80];
    wchar_t transition_comment[2048], error[256];
    POINT anchor;
    JiraSnapshot snapshot,baseline;JiraTransitions transitions;JiraComments comments;
    BOOL success, loaded;BOOL automatic,paused,track_assignments;
    UINT change_mask;
    SyncFailure failure;
    wchar_t excluded_emails[NATIVE_EXCLUDED_EMAILS_CAPACITY];
    wchar_t cache_settings_path[MAX_PATH],cache_account_identity[256];
    UINT popover_generation;
    NativeStatusWrites status_writes;
    BOOL switch_unavailable;wchar_t switch_status[128];
    UINT completion_generation;
    wchar_t (*status_keys)[80];int status_key_count;
    BOOL status_only,status_start;UINT status_generation;
    ULONGLONG status_deadline;
} JiraJob;
typedef struct TransitionInputDialog {
    const JiraTransitionItem *transition;
    HWND window;HFONT font,small_font,title_font;
    wchar_t key[80],option_id[80],comment[2048];
    wchar_t placeholder[1100];
    int selected_score,option_by_score[6];
    HWND hover;
    BOOL accepted,remember_comment;
    BOOL keyboard;
    UINT dpi;
    ULONGLONG clicked_at;int clicked_score;
} TransitionInputDialog;
static HINSTANCE g_instance;
static HWND g_window;
static HWND g_search;
static HWND g_clear_search;
static HWND g_search_count;
static HWND g_filter;
static HWND g_tab_all;
static HWND g_tab_current;
static HWND g_tab_done;
static HWND g_tab_reported;
static HWND g_tab_assigned;
static HWND g_list;
static HWND g_timer;
static HWND g_start_edit;
static HWND g_note_edit;
static wchar_t *g_note_original;
static BOOL g_editing_note;
static wchar_t g_note_key[80];
static wchar_t g_note_mode_anchor_key[80];
static int g_note_return_mode;
typedef enum { WORKDAY_EDIT_NONE, WORKDAY_EDIT_START, WORKDAY_EDIT_DURATION } WorkdayEdit;
static WorkdayEdit g_workday_edit,g_widget_edit;
static BOOL g_first_login_pending,g_task_click_pending;
static DWORD g_task_click_time;
enum { TASK_ACTIVATION_DOUBLE_CLICK_MS = 300 };
static HWND g_keyboard_button;
static HWND g_updated;
static HWND g_refresh;
static HWND g_plan_button,g_plan_window;
static HWND g_week_button,g_week_window;
static void ShowWeek(void);
static void RefreshWeek(void);
static void WeekScope(ULONGLONG hash);
static void WeekTick(BOOL flush);
static void RefreshPlan(void);
static void SyncPlanOrder(void);
static void ClearPlanRows(void);
static HWND g_comments;
static HWND g_theme;
static HWND g_settings;
static int g_density;
static int g_refresh_minutes=30;
static BOOL g_pause_when_locked=TRUE,g_dispatching_auto_refresh;
static NativeRefreshPresence g_refresh_presence;
static volatile LONG g_auto_load_cancelled;
static BOOL g_session_notifications_registered;
static ULONGLONG g_presence_next_check;
static ULONGLONG g_auto_refresh_due;static BOOL g_auto_was_allowed;
static NativeNotificationPreferences g_notifications={TRUE,TRUE,NATIVE_EXCLUDED_EMAILS_DEFAULT,TRUE,TRUE};
static int g_tray_task_count=20;
static HFONT g_font;
static HFONT g_small_font;
static HFONT g_scope_count_font;
static HFONT g_tab_alert_font;
static HFONT g_timer_font;
static HFONT g_bold_font;
static HFONT g_italic_font;
static HFONT g_symbol_font;
static HIMAGELIST g_row_height;
static UINT g_dpi = 96;
static HWND g_hover_button;
static int g_hover_row = -1;
static BOOL g_hover_status;
static BOOL g_hover_key;
static BOOL g_hover_title;
static BOOL g_hover_note;
static BOOL g_hover_comment;
static BOOL g_hover_folder;
typedef enum {
    TASK_ROW_ACTION_NONE,TASK_ROW_ACTION_COMMENT,TASK_ROW_ACTION_NOTE,TASK_ROW_ACTION_FOLDER,
    TASK_ROW_ACTION_STATUS_NOTICE,TASK_ROW_ACTION_STATUS_MENU,TASK_ROW_ACTION_JIRA_LINK
} TaskRowAction;
static int g_pressed_indicator_task = -1;
static TaskRowAction g_pressed_indicator_kind;
static int g_pressed_status_task = -1;
static int g_status_pulse_task=-1;
static ULONGLONG g_status_pulse_started;
static BOOL g_comment_attention_visible,g_comment_attention_animating;
static wchar_t g_pending_switch_key[80];
static ULONGLONG g_pending_switch_started;
static int g_sort_column = -1;
static BOOL g_sort_ascending = TRUE;
static BOOL g_list_keyboard_focus;
static int g_flash_task = -1;
static ULONGLONG g_flash_started, g_flash_released;
static double g_flash_release_opacity;
static int g_flash_button=VK_LBUTTON;
static int g_context_task=-1;
static wchar_t g_activity_jump_key[2][3][80];
static wchar_t g_activity_reveal_key[80],g_activity_pulse_key[80];
static ULONGLONG g_activity_pulse_started;
static BOOL g_activity_pulse_animated;
enum { TASK_ACTIVITY_PULSE_TIMER=11, TASK_ACTIVITY_PULSE_MS=1050 };

static double TaskActivityPulseOpacity(ULONGLONG elapsed)
{
    if(elapsed>=TASK_ACTIVITY_PULSE_MS)return 0;
    if(!g_activity_pulse_animated)return 0.26;
    double rise=min(1.0,elapsed/120.0);
    double fade=min(1.0,(TASK_ACTIVITY_PULSE_MS-elapsed)/750.0);
    return 0.32*rise*fade*fade;
}

static double FlashOpacity(ULONGLONG now)
{
    if(g_flash_task<0)return 0;
    double elapsed=(double)(now-g_flash_started);
    if(elapsed<90){double remaining=1.0-elapsed/90.0;return 0.34*(1-remaining*remaining*remaining);}
    if(g_flash_released){
        ULONGLONG fade_start=max(g_flash_released,g_flash_started+90);
        double remaining=1.0-(double)(now-fade_start)/360.0;
        return remaining>0?0.34*remaining*remaining*remaining:0;
    }
    if(elapsed<5000)return 0.34;
    double remaining=1.0-(elapsed-5000)/400.0;
    return remaining>0?0.34*remaining*remaining*remaining:0;
}
static void BeginPendingSwitchFeedback(const wchar_t *key)
{
    if(!key)return;wcsncpy_s(g_pending_switch_key,_countof(g_pending_switch_key),key,_TRUNCATE);
    g_pending_switch_started=GetTickCount64();g_flash_task=-1;
    if(g_list){KillTimer(g_list,2);SetTimer(g_list,5,60,NULL);InvalidateRect(g_list,NULL,FALSE);UpdateWindow(g_list);}
}
static void EndPendingSwitchFeedback(void)
{
    g_pending_switch_key[0]=0;if(g_list){KillTimer(g_list,5);InvalidateRect(g_list,NULL,FALSE);}
}
static HWND g_tooltips;
static wchar_t g_summary_tip[TASK_FOLDER_PATH_CAP+64];
typedef enum {
    TASK_TIP_NONE,TASK_TIP_KEY,TASK_TIP_TITLE,TASK_TIP_COMMENT,TASK_TIP_NOTE,
    TASK_TIP_DUE,TASK_TIP_STATUS,TASK_TIP_FAVORITE,TASK_TIP_PIN,TASK_TIP_FOLDER
} TaskListTipKind;
static struct { int row; TaskListTipKind kind; BOOL active; } g_task_list_tip;
enum { TASK_LIST_TIP_TIMER=10 };
static wchar_t g_scope_tip[2][256];
static RECT g_search_frame;
static BOOL g_filter_menu_open;
static DWORD g_filter_dismissed_tick;
static HBRUSH g_window_brush;
static HBRUSH g_panel_brush;
static HBRUSH g_popover_brush;
static BOOL g_dark;
static BOOL g_russian = TRUE;
static BOOL g_bar_time,g_timer_countdown;
static int g_comments_mode; /* 0 hidden, 1 Jira, 2 local */
static int g_comments_visual_mode,g_comments_reveal; /* visual transition, 0..1000 */
static int g_tab = 1;
static BOOL g_show_tab_task_counts = TRUE;
static BOOL g_show_all_tab = FALSE;
static BOOL g_show_done_tab = TRUE;
static BOOL g_desktop_widget_enabled;
static BOOL g_notifications_muted,g_widget_hide_task;
static void ToggleNotificationMute(void);
static const wchar_t *NotificationMuteAction(void)
{
    return g_notifications_muted?(g_russian?L"Включить уведомления":L"Enable notifications"):
        (g_russian?L"Выключить уведомления":L"Mute notifications");
}
static BOOL g_reported_scope;
static ULONGLONG g_filter_masks[6] = { ~0ull, ~0ull, ~0ull, ~0ull, ~0ull, ~0ull };
static ULONGLONG g_workday_started,g_workday_elapsed_seconds;
static unsigned g_workday_duration_date,g_workday_duration_minutes;
static unsigned g_workday_default_minutes=WORKDAY_DEFAULT_MINUTES;
static BOOL g_allow_close;
static NativeLifecycle g_lifecycle;
static const wchar_t *g_shutdown_reason=L"normal";
static NOTIFYICONDATAW g_tray;
static BOOL g_update_notice,g_update_available;
static wchar_t g_settings_path[MAX_PATH];
static NativeBookmarks g_bookmarks;
static NativeBookmarks g_pinned;
static BOOL g_pin_ready;
static struct {
    BOOL valid;
    int first,last,width,left;
    unsigned columns;
} g_task_mark_columns;
enum { TASK_DRAG_SELECT=-1,TASK_DRAG_SCROLL_TIMER=781 };
static struct {
    BOOL active,sweeping,mark_value;
    int mode,anchor,first,last;
    POINT mouse;
} g_task_drag;
static HWND g_bookmark_button,g_bookmark_caption;
static wchar_t g_bookmark_server[800],g_bookmark_account[256];
static BOOL g_bookmark_ready,g_bookmark_loading_failed;
static ULONGLONG g_bookmark_notice_until;
static ULONGLONG g_bookmark_identity_generation;
static int g_folder_drop_row=-1;
static BOOL g_footer_pinned,g_footer_animating,g_footer_hold_during_resize;
static int g_footer_right,g_footer_target_right,g_footer_deferred_width,g_window_expand_target,g_compact_width_dip;
enum { POPOVER_MOTION_TIMER=3,POPOVER_RETRACT_MS=120,POPOVER_SNAP_MS=150 };
typedef struct TaskPopover {
    HWND window,text,input,send,title_tip,key_button,pin_button,close_button;
    struct TaskPopover *next;
    int kind; /* 1 Jira comments, 2 local note */
    int body_left,body_right,pointer_y;
    int comment_scroll,comment_scroll_max;
    BOOL updating_scroll,scroll_to_latest;
    BOOL pointer_left,detached,retired,pinned;
    BOOL resizing,dragging;
    BOOL pointer_retiring,snapping;
    int pointer_extent;
    ULONGLONG pointer_started;
    int callback_depth;
    POINT resize_start;
    RECT resize_initial;
    POINT drag_start;
    RECT drag_initial;
    POINT snap_from,snap_to;
    wchar_t key[80],summary[1024],error[256];
    BOOL loading,sending,updating_note,note_save_failed;
    JiraComments comments;
    UINT generation;int hover_author;
} TaskPopover;
static TaskPopover g_attached_popover;
static TaskPopover *g_detached_popovers;
static TaskPopover *g_active_popover=&g_attached_popover;
#define g_popover (*g_active_popover)

static TaskPopover *FindDetachedPopover(int kind,const wchar_t *key)
{
    for(TaskPopover *item=g_detached_popovers;item;item=item->next)
        if(item->kind==kind&&!_wcsicmp(item->key,key))return item;
    return NULL;
}

static BOOL PopoverOpenForTask(int kind,const wchar_t *key)
{
    return (g_attached_popover.window&&g_attached_popover.kind==kind&&
        !_wcsicmp(g_attached_popover.key,key))||FindDetachedPopover(kind,key)!=NULL;
}
static BOOL g_preserve_popover_refresh;
static int g_popover_width_dip[3]={0,430,350};
static int g_popover_height_dip[3]={0,405,215};

static int D(int value) {
    static const int scales[] = {90, 100};
    int mode = g_density == 1 ? 1 : 0;
    return MulDiv(value, (int)g_dpi * scales[mode], 9600);
}
static void LayoutControls(int width, int height);
static void RowLiftClear(BOOL play_wave);
static void CloseStatusMark(void);
static void LayoutFooterControls(int width,int height);
static RECT UpdatedTextRect(RECT rect);
static void CreateBookmarkControls(void);
static void LayoutBookmarkControls(void);
static void BookmarkPresent(void);
static void BookmarkFooterOverride(void);
static BOOL BookmarkNoticeVisible(void);
static void BookmarkSyncIdentity(void);
static void BookmarkStopDrag(void);
static void BookmarkActivate(void);
static void BookmarkToggleTask(const wchar_t *key);
static void BookmarkDrawButton(const DRAWITEMSTRUCT *draw);
static void BookmarkGlyph(HDC dc,int cx,int cy,BOOL selected,COLORREF color);
static BOOL BookmarkListMessage(HWND window,UINT message,WPARAM wp,LPARAM lp,LRESULT *result);
static BOOL HandleBookmarkKeyMessage(MSG *message);
static COLORREF BookmarkHeaderColor(void);
static void LayoutStatusFilter(void);
static void UpdateFonts(void);
static void UpdateTooltips(void);
static void UpdateCommentAttention(ULONGLONG now);
static BOOL SaveSettings(void);
static void ReadSavedAppearance(BOOL *russian,int *density,BOOL *percent);
static ULONGLONG CurrentFileTime(void);
static void UpdateTimer(void);
static void RefreshDesktopWidgetTask(void);
static void UpdateDesktopWidgetTime(void);
static void RepaintDesktopWidgetTimer(void);
static void RefreshDesktopWidgetFeed(void);
static void RefreshDesktopWidgetFolderWarning(void);
static void RefreshWidgetFolderDetailsRows(void);
static void RequestFolderBindingRefresh(void);
static BOOL FolderBindingNeedsInitialCheck(const TaskItem *task);
static HWND FolderBindingList(void);
static int FolderBindingTask(HWND list,int row);
static BOOL FolderBindingUsesPreview(const TaskItem *task);
static void UpdateFolderBindingStatuses(const int *indices,int count,BOOL availability_changed);
static TaskItem *DesktopWidgetActiveTask(void);
static void RefreshDesktopWidgetActivityCaption(void);
static void ShowDesktopWidget(void);
static void HideDesktopWidget(void);
static BOOL DesktopWidgetVisible(void);
static void ToggleDesktopWidgetVisibility(void);
static BOOL OpenWidgetUpdateSettings(const wchar_t *version);
static void UpdateSettingsLanguage(void);
static void RefreshSettingsAccountInfo(void);
static void BeginWorkdayEdit(WorkdayEdit mode);
static void ShowTimerMenu(void);
static void ToggleWorkdayCountdown(void);
static BOOL StartJiraJob(int action,const wchar_t *key,const wchar_t *transition,POINT anchor);
static BOOL StartJiraJobWithInput(int action,const wchar_t *key,const wchar_t *transition,
    const wchar_t *field,const wchar_t *option,const wchar_t *comment,POINT anchor);
static void FinishJiraJob(JiraJob *job);
static HWND CreateTransitionInputWindow(TransitionInputDialog *dialog,const JiraTransitionItem *transition,const wchar_t *key,BOOL visible);
static BOOL OpenCompletionEditor(const JiraTransitionItem *transition,const wchar_t *key,BOOL visible);
static BOOL SubmitCompletionEditor(TransitionInputDialog *dialog);
static void CompletionCollectClosed(void);
static void CompletionRefreshEditors(void);
static int TaskByKey(const wchar_t *key);
static void ShowTaskListBackgroundMenu(POINT screen_point);
static void OpenJiraCreateIssue(void);
static void ToggleQuickTaskMark(int row,NativeTaskMarkStore store);
static void ApplyTaskMarkDrag(NativeTaskMarkStore store,int first,int last,BOOL value);
static void StopTaskListDrag(void);
static void CancelTaskListTip(void);
static void StopTaskFolderReveal(void);
static void CloseTaskFolderWatch(TaskItem *task);
static void CloseTaskFolderNotice(void);
static BOOL FindTaskFolderNoticeAnchor(int task,RECT *anchor);
static BOOL CommentAnimationEnabled(void);
static BOOL TaskIsAwaitingPause(const TaskItem *task);
static BOOL g_defer_task_paint;
static BOOL TaskDimmed(const TaskItem *task);
static void RefreshTaskList(void);
static BOOL CommitNoteEdit(BOOL save);
static void CloseTaskPopover(void);
static void OpenTaskPopover(int task_index,int kind,RECT icon_rect);
static void RefreshTaskPopover(void);
static void RepositionTaskPopover(void);
static void RepositionAnchoredTaskPopovers(void);
static int TaskIndexAtRow(int row);
static void ShowTaskContextMenu(POINT screen_point);
static NativeStatusWrites g_status_writes;
static const wchar_t *WidgetEventTitle(ActivityKind kind);
static ULONGLONG g_sound_pending_until,g_sound_quiet_until;
static void PlayTaskletNotice(void)
{
    PlaySoundW(MAKEINTRESOURCEW(507),g_instance,SND_RESOURCE|SND_ASYNC|SND_NODEFAULT|SND_NOSTOP|SND_SYSTEM);
}
static BOOL TaskHasFieldAlert(const wchar_t *key);
static void PlanPill(HDC dc,RECT r,COLORREF color,int radius);
static void SendActivityBalloon(NOTIFYICONDATAW *notice,BOOL sound)
{
    /* Keep NIIF_NOSOUND: never double the soft cue with the Windows chime. */
    if(Shell_NotifyIconW(NIM_MODIFY,notice)){
        g_update_notice=FALSE;
        g_sound_pending_until=sound&&g_notifications.sound?GetTickCount64()+15000:0;
    }
}
static BOOL TakeNoticeSound(ULONGLONG now,BOOL allowed)
{
    ULONGLONG pending=g_sound_pending_until;g_sound_pending_until=0;
    if(!pending||now>pending||now<g_sound_quiet_until||!allowed||g_update_notice||
       !g_notifications.sound||g_notifications_muted)return FALSE;
    g_sound_quiet_until=now+10000;return TRUE;
}
typedef struct FieldAlerts { int count;BOOL sound,unread;ActivityEntry first; } FieldAlerts;
static void ShowJiraActivityNotification(int task_count,const JiraItem *first_task,int comment_count,const JiraItem *first_comment,
    const NativeStatusActivity *statuses,const JiraItem *first_status,int assignment_count,const ActivityEntry *first_assignment,
    const FieldAlerts *fields);
static LRESULT CALLBACK StartEditProcedure(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
static LRESULT CALLBACK NoteEditProcedure(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
static LRESULT CALLBACK ButtonProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
static LRESULT CALLBACK ListProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);

static COLORREF WindowColor(void) { return g_dark ? RGB(32, 33, 36) : RGB(246, 246, 246); }
static COLORREF PanelColor(void) { return g_dark ? RGB(25, 26, 28) : RGB(255, 255, 255); }
static COLORREF PopoverColor(void) { return g_dark ? RGB(31, 35, 40) : RGB(248, 250, 253); }
static COLORREF PopoverHeaderColor(void) { return g_dark ? RGB(39, 51, 64) : RGB(236, 244, 252); }
static COLORREF PopoverBorderColor(void) { return g_dark ? RGB(78, 94, 110) : RGB(167, 190, 212); }
static COLORREF PopoverArrowColor(void) { return g_dark ? RGB(55, 77, 101) : RGB(222, 237, 251); }
static COLORREF TextColor(void) { return g_dark ? RGB(242, 242, 242) : RGB(24, 24, 24); }
static COLORREF MutedColor(void) { return g_dark ? RGB(174, 178, 184) : RGB(103, 103, 103); }
static COLORREF BorderColor(void) { return g_dark ? RGB(58, 62, 68) : RGB(222, 225, 229); }
static COLORREF AccentColor(void) { return g_dark ? RGB(76, 164, 245) : RGB(11, 116, 209); }
static COLORREF ActiveColor(void) { return g_dark ? RGB(55, 47, 31) : RGB(255, 244, 216); }
static COLORREF ActiveLineColor(void) { return g_dark ? RGB(227, 165, 36) : RGB(213, 138, 0); }

static const wchar_t *StatusName(TaskStatus status)
{
    return status >= 0 && status < g_status_count ? g_status_names[status] : L"";
}

static BOOL IsDoneStatus(TaskStatus status)
{
    return status>=0 && status<g_status_count && g_status_categories[status]==2;
}
#include "native_due_date_ui.h"
#include "native_completion_feedback.h"
#include "native_switch_feedback.h"

static BOOL TaskIsPendingSwitch(const TaskItem *task)
{
    return task&&g_pending_switch_key[0]&&!_wcsicmp(task->key,g_pending_switch_key);
}
static BOOL TaskHasActiveAccent(const TaskItem *task)
{
    return task&&task->active&&!TaskIsAwaitingPause(task);
}

static const wchar_t *TaskStatusDisplayText(const TaskItem *task)
{
    return task?StatusName(task->status):L"";
}
static NativeStatusMark *StatusMarkForTask(const TaskItem *task)
{
    if(!task||!g_notifications.statuses||!g_status_marks.ready||!NativeStatusSameScope(&g_status_marks.scope,&g_snapshot)||task->status<0||task->status>=g_status_count)return NULL;
    NativeStatusMark *mark=NativeStatusMarksFind(&g_status_marks,task->key);
    return mark&&!wcscmp(mark->id,g_status_ids[task->status])?mark:NULL;
}

static int HourglassFrame(ULONGLONG now,ULONGLONG started)
{
    return (int)(((now-started)/180ULL)&1ULL);
}

static BOOL StatusPulseActive(int task_index,ULONGLONG now)
{
    return task_index>=0&&task_index==g_status_pulse_task&&now-g_status_pulse_started<160ULL;
}

static ULONGLONG CurrentFileTime(void)
{
    FILETIME file_time;
    ULARGE_INTEGER value;
    GetSystemTimeAsFileTime(&file_time);
    value.LowPart = file_time.dwLowDateTime;
    value.HighPart = file_time.dwHighDateTime;
    return value.QuadPart;
}

static BOOL FileTimeToLocalSystem(ULONGLONG value,SYSTEMTIME *local_time)
{
    ULARGE_INTEGER integer;FILETIME utc,local;
    integer.QuadPart=value;utc.dwLowDateTime=integer.LowPart;utc.dwHighDateTime=integer.HighPart;
    return FileTimeToLocalFileTime(&utc,&local)&&FileTimeToSystemTime(&local,local_time);
}

static void StartWorkdayForInteractiveSession(void)
{
    SYSTEMTIME now;GetLocalTime(&now);
    if(g_workday_started||now.wHour<WORKDAY_ACTIVATION_HOUR)return;
    g_workday_started=CurrentFileTime();SaveSettings();UpdateTimer();
}

static void InitializeSettingsPath(void)
{
    wchar_t local_app_data[MAX_PATH] = L"";
    if(SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,local_app_data)))
        TaskManagerMigrateSettingsAtRoot(local_app_data,g_settings_path,MAX_PATH);
}

static BOOL FirstLaunchNeedsLogin(void)
{
    if(!g_settings_path[0])return FALSE;
    if(GetFileAttributesW(g_settings_path)==INVALID_FILE_ATTRIBUTES&&GetLastError()==ERROR_FILE_NOT_FOUND){
        WritePrivateProfileStringW(L"Jira",L"FirstLoginPending",L"1",g_settings_path);
        return TRUE;
    }
    return GetPrivateProfileIntW(L"Jira",L"FirstLoginPending",0,g_settings_path)==1;
}

static unsigned WorkdayDateKey(const SYSTEMTIME *date)
{
    return date->wYear*10000u+date->wMonth*100u+date->wDay;
}

static unsigned WorkdayDurationMinutes(void)
{
    SYSTEMTIME now;GetLocalTime(&now);
    return g_workday_duration_date==WorkdayDateKey(&now)?g_workday_duration_minutes:g_workday_default_minutes;
}

static unsigned ReadWorkdayDuration(HWND edit)
{
    wchar_t text[16];int hour,minute;
    GetWindowTextW(edit,text,_countof(text));
    if(!ParseStartTime(text,&hour,&minute))return 0;
    unsigned minutes=(unsigned)(60*hour+minute);
    return minutes<=WORKDAY_DEFAULT_MINUTES?minutes:0;
}

static BOOL SaveSettings(void)
{
    wchar_t value[64];
    BOOL saved=TRUE;
    BOOL russian,percent;
    int density;
    ReadSavedAppearance(&russian,&density,&percent);
    swprintf(value, 64, L"%d", density);
    saved=WritePrivateProfileStringW(L"Interface", L"InterfaceSize", value, g_settings_path)&&saved;
    saved=WritePrivateProfileStringW(L"Interface", L"Dark", g_dark ? L"1" : L"0", g_settings_path)&&saved;
    saved=WritePrivateProfileStringW(L"Interface", L"Russian", russian ? L"1" : L"0", g_settings_path)&&saved;
    saved=WritePrivateProfileStringW(L"Interface",L"DueDateBar",g_due_bar_mode?L"1":L"0",g_settings_path)&&saved;
    saved=WritePrivateProfileStringW(L"Timer",L"Format",percent?L"2":L"0",g_settings_path)&&saved;
    saved=WritePrivateProfileStringW(L"Timer",L"Countdown",g_timer_countdown?L"1":L"0",g_settings_path)&&saved;
    swprintf(value,64,L"%d",g_comments_mode);
    saved=WritePrivateProfileStringW(L"Interface",L"CommentsMode",value,g_settings_path)&&saved;
    swprintf(value, 64, L"%llu", (unsigned long long)g_workday_started);
    saved=WritePrivateProfileStringW(L"Timer", L"Started", value, g_settings_path)&&saved;
    return saved;
}

static void LoadSettings(void)
{
    NativeClearLegacyTokenLabels(g_settings_path);
    g_pause_when_locked=NativeAutoRefreshPauseLoad(g_settings_path);
    NativeNotificationsLoad(g_settings_path,&g_notifications);
    g_show_tab_task_counts=GetPrivateProfileIntW(L"Interface",L"ShowTabTaskCounts",1,g_settings_path)!=0;
    g_show_all_tab=GetPrivateProfileIntW(L"Interface",L"ShowAllTab",0,g_settings_path)!=0;
    g_show_done_tab=GetPrivateProfileIntW(L"Interface",L"ShowDoneTab",1,g_settings_path)!=0;
    g_desktop_widget_enabled=GetPrivateProfileIntW(L"Interface",L"DesktopWidget",0,g_settings_path)!=0;
    g_notifications_muted=GetPrivateProfileIntW(L"Notifications",L"Muted",0,g_settings_path)!=0;
    g_widget_hide_task=GetPrivateProfileIntW(L"DesktopWidget",L"HideTask",0,g_settings_path)!=0;
    if((!g_show_all_tab&&g_tab==0)||(!g_show_done_tab&&g_tab==2))g_tab=1;
    wchar_t value[64] = L"";
    g_refresh_minutes=NativeRefreshIntervalNormalize((int)GetPrivateProfileIntW(L"Jira",L"RefreshMinutes",30,g_settings_path));
    g_tray_task_count=GetPrivateProfileIntW(L"Jira",L"TrayTaskCount",20,g_settings_path);
    if(g_tray_task_count<1||g_tray_task_count>30)g_tray_task_count=20;
    int legacy = GetPrivateProfileIntW(L"Interface", L"Density", 0, g_settings_path);
    g_density = GetPrivateProfileIntW(L"Interface", L"InterfaceSize", legacy == 2 ? 1 : 0, g_settings_path);
    if (g_density < 0 || g_density > 1) g_density = 0;
    g_dark = GetPrivateProfileIntW(L"Interface", L"Dark", 0, g_settings_path) != 0;
    g_russian = GetPrivateProfileIntW(L"Interface", L"Russian", 1, g_settings_path) != 0;
    g_due_bar_mode=GetPrivateProfileIntW(L"Interface",L"DueDateBar",0,g_settings_path)!=0;
    g_bar_time=GetPrivateProfileIntW(L"Timer",L"Format",0,g_settings_path)==2;
    g_timer_countdown=GetPrivateProfileIntW(L"Timer",L"Countdown",0,g_settings_path)!=0;
    g_comments_mode=GetPrivateProfileIntW(L"Interface",L"CommentsMode",0,g_settings_path);
    if(g_comments_mode<0||g_comments_mode>2)g_comments_mode=0;
    GetPrivateProfileStringW(L"Timer", L"Started", L"0", value, 64, g_settings_path);
    g_workday_started = _wcstoui64(value, NULL, 10);
    SYSTEMTIME now_local,start_local;GetLocalTime(&now_local);
    g_workday_duration_date=g_workday_duration_minutes=0;
    g_workday_default_minutes=GetPrivateProfileIntW(L"Timer",L"WorkdayMinutes",WORKDAY_DEFAULT_MINUTES,g_settings_path);
    if(!g_workday_default_minutes||g_workday_default_minutes>WORKDAY_DEFAULT_MINUTES)g_workday_default_minutes=WORKDAY_DEFAULT_MINUTES;
    unsigned date,minutes;wchar_t extra;
    GetPrivateProfileStringW(L"Timer",L"DurationToday",L"",value,_countof(value),g_settings_path);
    if(swscanf(value,L"%u:%u%lc",&date,&minutes,&extra)==2&&date==WorkdayDateKey(&now_local)&&
       minutes>0&&minutes<=WORKDAY_DEFAULT_MINUTES){
        g_workday_duration_date=date;g_workday_duration_minutes=minutes;
    }
    BOOL valid=g_workday_started&&g_workday_started<=CurrentFileTime()&&FileTimeToLocalSystem(g_workday_started,&start_local)&&
        WorkdayNormalizeStart(&now_local,&start_local,TRUE);
    if (!valid) {
        g_workday_started = 0;
        SaveSettings();
    }
}

static void SetControlFont(HWND control)
{
    SendMessageW(control, WM_SETFONT, (WPARAM)g_font, TRUE);
}

static HWND CreateOwnerButton(HWND parent, int id, const wchar_t *text)
{
    HWND button = CreateWindowExW(0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, g_instance, NULL);
    SetControlFont(button);
    SetWindowSubclass(button, ButtonProcedure, 1, 0);
    return button;
}

static BOOL TaskInTab(const TaskItem *task,int tab)
{
    if(tab<0||tab>2)return FALSE;
    if(g_reported_scope?!task->reported_by_me:!task->assigned_to_me)return FALSE;
    BOOL done=IsDoneStatus(task->status);
    return tab==0||(tab==1&&!done)||(tab==2&&done);
}

enum { SCOPE_NEW_TASKS=1, SCOPE_UNREAD_COMMENTS=2 };

typedef struct ScopeCounts { int updates,new_tasks,unread_tasks; } ScopeCounts;
static BOOL TaskNewActivity(const TaskItem *task){return task&&g_notifications.tasks&&task->is_new;}
static BOOL TaskCommentActivity(const TaskItem *task){return task&&g_notifications.comments&&task->unread_comment;}
static ScopeCounts ScopeActivityCounts(BOOL reported)
{
    ScopeCounts counts={0};
    for(int i=0;i<g_task_count;i++){
        const TaskItem *task=&g_tasks[i];
        if(!(reported?task->reported_by_me:task->assigned_to_me))continue;
        if(TaskNewActivity(task))counts.new_tasks++;
        if(TaskCommentActivity(task))counts.unread_tasks++;
        if(TaskNewActivity(task)||TaskCommentActivity(task))counts.updates++;
    }
    return counts;
}

static unsigned ScopeActivity(BOOL reported)
{
    unsigned activity=0;
    for(int i=0;i<g_task_count;i++){
        const TaskItem *task=&g_tasks[i];
        if(reported?task->reported_by_me:task->assigned_to_me){
            if(TaskNewActivity(task))activity|=SCOPE_NEW_TASKS;
            if(TaskCommentActivity(task))activity|=SCOPE_UNREAD_COMMENTS;
        }
    }
    return activity;
}

static int ActiveFilterIndex(void)
{
    return g_tab+(g_reported_scope?3:0);
}

static int CountForTab(int tab)
{
    int count = 0;
    for (int i = 0; i < g_task_count; ++i)if(TaskInTab(&g_tasks[i],tab))++count;
    return count;
}

static int TabActivityCount(int tab)
{
    int count=0;
    for(int i=0;i<g_task_count;i++)if(TaskInTab(&g_tasks[i],tab)&&(TaskNewActivity(&g_tasks[i])||TaskCommentActivity(&g_tasks[i])))count++;
    return count;
}

static int ScopeButtonWidth(HDC dc,BOOL reported)
{
    ScopeCounts counts=ScopeActivityCounts(reported);if(!counts.updates)return D(36);
    wchar_t text[16];swprintf(text,16,L"%d",min(counts.updates,99));SIZE measured;
    HGDIOBJ old_font=SelectObject(dc,g_scope_count_font);
    GetTextExtentPoint32W(dc,text,(int)wcslen(text),&measured);SelectObject(dc,old_font);
    return max(D(36),D(14)+D(6)+measured.cx+D(16));
}

#include "native_startup.h"
static void UpdateTabLabels(void)
{
    HWND tabs[] = { g_tab_all, g_tab_current, g_tab_done };
    const wchar_t *names[] = { g_russian ? L"Все" : L"All", g_russian ? L"Текущие" : L"Current", g_russian ? L"Готово" : L"Done" };
    for (int tab = 0; tab < 3; ++tab) {
        int visible = 0, total = CountForTab(tab);
        for (int i = 0; i < g_task_count; ++i) {
            if(!TaskInTab(&g_tasks[i],tab))continue;
            if (g_tasks[i].active || (g_filter_masks[tab+(g_reported_scope?3:0)] & (1ull << g_tasks[i].status))) ++visible;
        }
        wchar_t label[80];
        if (!g_show_tab_task_counts||InitialCountsUnknown()) wcscpy_s(label,80,names[tab]);
        else if (visible == total) swprintf(label, 80, L"%ls %d", names[tab], total);
        else swprintf(label, 80, L"%ls %d/%d", names[tab], visible, total);
        SetWindowTextW(tabs[tab], label);
    }
    if(g_settings){RECT client;GetClientRect(g_window,&client);LayoutControls(client.right,client.bottom);}
}

static void UpdateColumnLabels(void)
{
    wchar_t task_label[64],name_label[64],status_label[64];
    swprintf(task_label,64,L"%ls%ls",g_russian?L"ЗАДАЧА":L"TASK",g_sort_column==1?(g_sort_ascending?L" ↑":L" ↓"):L"");
    swprintf(name_label,64,L"%ls%ls",g_russian?L"НАЗВАНИЕ":L"NAME",g_sort_column==2?(g_sort_ascending?L" ↑":L" ↓"):L"");
    swprintf(status_label,64,L"%ls%ls",g_russian?L"СТАТУС":L"STATUS",g_sort_column==STATUS_COLUMN?(g_sort_ascending?L" ↑":L" ↓"):L"");
    LVCOLUMNW column = { 0 };
    column.mask = LVCF_TEXT;
    column.pszText = g_bookmarks.editing?L"":L"#";
    ListView_SetColumn(g_list, 0, &column);
    column.pszText = task_label;
    ListView_SetColumn(g_list, 1, &column);
    column.pszText = name_label;
    ListView_SetColumn(g_list, 2, &column);
    column.pszText = g_comments_visual_mode==0?L"":g_comments_visual_mode==2?(g_russian?L"ЗАМЕТКИ":L"NOTES"):(g_russian?L"КОММЕНТАРИИ":L"COMMENTS");
    ListView_SetColumn(g_list, 3, &column);
    column.pszText = status_label;
    ListView_SetColumn(g_list, 4, &column);
    column.pszText = g_russian?L"СРОК":L"DUE";
    ListView_SetColumn(g_list,DUE_COLUMN,&column);
    LayoutStatusFilter();
}

static BOOL ContainsInsensitive(const wchar_t *text, const wchar_t *query)
{
    if (!query[0]) return TRUE;
    return StrStrIW(text, query) != NULL;
}

static int CALLBACK CompareTaskItems(LPARAM left_value,LPARAM right_value,LPARAM sort_value)
{
    int left=(int)left_value,right=(int)right_value,column=(int)sort_value;
    if(left<0||left>=g_task_count||right<0||right>=g_task_count)return 0;
    BOOL left_dimmed=TaskDimmed(&g_tasks[left]),right_dimmed=TaskDimmed(&g_tasks[right]);
    if(left_dimmed!=right_dimmed)return left_dimmed?1:-1;
    if(g_pin_ready&&g_pinned.saved.count&&!left_dimmed){
        if(g_tasks[left].active!=g_tasks[right].active)return g_tasks[left].active?-1:1;
        BOOL left_pin=NativeBookmarksContains(&g_pinned,g_tasks[left].key);
        BOOL right_pin=NativeBookmarksContains(&g_pinned,g_tasks[right].key);
        if(left_pin!=right_pin)return left_pin?-1:1;
    }
    if(column!=1&&column!=2&&column!=STATUS_COLUMN)return left<right?-1:left>right?1:0;
    const wchar_t *left_text=column==1?g_tasks[left].key:column==2?g_tasks[left].summary:StatusName(g_tasks[left].status);
    const wchar_t *right_text=column==1?g_tasks[right].key:column==2?g_tasks[right].summary:StatusName(g_tasks[right].status);
    int compared=column==1?StrCmpLogicalW(left_text,right_text):CompareStringOrdinal(left_text,-1,right_text,-1,TRUE)-CSTR_EQUAL;
    if(!compared)compared=StrCmpLogicalW(g_tasks[left].key,g_tasks[right].key);
    return g_sort_ascending?compared:-compared;
}

static void SortTaskList(void)
{
    StopTaskListDrag();
    ListView_SortItems(g_list,CompareTaskItems,(LPARAM)g_sort_column);
    if(g_plan_window)SyncPlanOrder();
}

static void ApplyTaskSort(int column)
{
    RowLiftClear(FALSE);
    if(column!=1&&column!=2&&column!=STATUS_COLUMN)return;
    if(g_sort_column==column)g_sort_ascending=!g_sort_ascending;
    else{g_sort_column=column;g_sort_ascending=TRUE;}
    SortTaskList();UpdateColumnLabels();InvalidateRect(g_list,NULL,FALSE);
}

static wchar_t *DuplicateWide(const wchar_t *text)
{
    size_t bytes=(wcslen(text)+1)*sizeof(wchar_t);wchar_t *copy=malloc(bytes);
    if(copy)memcpy(copy,text,bytes);return copy;
}

static wchar_t *ReadNoteEditText(HWND edit)
{
    int length=GetWindowTextLengthW(edit);if(length==INT_MAX)return NULL;
    wchar_t *text=calloc((size_t)length+1,sizeof(wchar_t));
    if(text&&GetWindowTextW(edit,text,length+1)!=length){free(text);return NULL;}
    return text;
}

static void FreeTaskItems(void)
{
    ClearPlanRows();
    for(int i=0;i<g_task_count;i++){
        free(g_tasks[i].local_note);
        free(g_tasks[i].folder_path);
        CloseTaskFolderWatch(&g_tasks[i]);
    }
    free(g_tasks);g_tasks=NULL;g_task_count=0;
}

#include "native_dimming_ui.h"

static BOOL TaskMatchesListView(const TaskItem *task,const wchar_t *query)
{
    BOOL tab_match=TaskInTab(task,g_tab);
    BOOL filter_match=task->active||((g_filter_masks[ActiveFilterIndex()]&(1ull<<task->status))!=0);
    CompletionFeedback *completion=CompletionFeedbackFor(task);
    if(g_tab==1&&completion&&completion->success&&(g_reported_scope?task->reported_by_me:task->assigned_to_me))
        tab_match=filter_match=TRUE;
    return tab_match&&filter_match&&(ContainsInsensitive(task->key,query)||ContainsInsensitive(task->summary,query))&&
        (!g_bookmarks.showing||g_bookmarks.editing||NativeBookmarksContains(&g_bookmarks,task->key));
}

static void RefreshTaskList(void)
{
    g_folder_drop_row=-1;
    StopTaskFolderReveal();
    CloseTaskFolderNotice();
    CancelTaskListTip();
    StopTaskListDrag();
    CloseStatusMark();
    RowLiftClear(FALSE);
    if((!g_show_all_tab&&g_tab==0)||(!g_show_done_tab&&g_tab==2))g_tab=1;
    BookmarkStopDrag();
    BookmarkSyncIdentity();
    TaskDimmingSyncIdentity();TaskDimmingClearActive();
    if(!g_preserve_popover_refresh)CloseTaskPopover();
    wchar_t query[256] = L"";
    GetWindowTextW(g_search, query, 256);
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_list);
    int shown = 0;

    for (int i = 0; i < g_task_count; ++i) {
        TaskItem *task = &g_tasks[i];
        BOOL revealed=g_activity_reveal_key[0]&&!_wcsicmp(g_activity_reveal_key,task->key);
        if(!revealed&&!TaskMatchesListView(task,query))continue;

        wchar_t number[64];
        swprintf(number, 64, L"%d", shown + 1);
        if(!g_bookmarks.editing&&!g_bookmarks.showing&&g_bookmark_ready&&NativeBookmarksContains(&g_bookmarks,task->key))
            wcscat_s(number,64,g_russian?L" · В избранном":L" · In favorites");
        LVITEMW item = { 0 };
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = shown;
        item.pszText = number;
        item.lParam = i;
        int row = ListView_InsertItem(g_list, &item);
        ListView_SetItemText(g_list, row, 1, (wchar_t *)task->key);
        ListView_SetItemText(g_list, row, 2, (wchar_t *)task->summary);
        const wchar_t *comment=g_comments_visual_mode==1?task->latest_comment:g_comments_visual_mode==2?(task->local_note?task->local_note:L""):L"";
        ListView_SetItemText(g_list, row, COMMENTS_COLUMN, (wchar_t*)comment);
        ListView_SetItemText(g_list, row, STATUS_COLUMN, (wchar_t *)StatusName(task->status));
        NativeDueText due;TaskDueDescribe(task,&due);ListView_SetItemText(g_list,row,DUE_COLUMN,due.label);
        ++shown;
    }

    SortTaskList();
    if(!g_defer_task_paint)SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    g_hover_row = -1;g_hover_status=g_hover_key=g_hover_title=g_hover_note=g_hover_comment=g_hover_folder=FALSE;
    g_pressed_indicator_task=-1;g_pressed_indicator_kind=TASK_ROW_ACTION_NONE;
    g_context_task=-1;
    UpdateTabLabels();
    InvalidateRect(g_filter, NULL, FALSE);
    RECT client;
    GetClientRect(g_window, &client);
    LayoutControls(client.right, client.bottom);
    InvalidateRect(g_list, NULL, FALSE);
    UpdateCommentAttention(GetTickCount64());
    BookmarkPresent();
    RepositionAnchoredTaskPopovers();
    RefreshDesktopWidgetTask();
}

static void UpdateScopeLabels(void)
{
    SetWindowTextW(g_tab_assigned,g_russian?L"Входящие задачи":L"Incoming tasks");
    SetWindowTextW(g_tab_reported,g_russian?L"Исходящие задачи":L"Outgoing tasks");
    wchar_t caption[160];
    swprintf(caption,_countof(caption),L"%ls — %ls",APP_TITLE,g_russian?
        (g_reported_scope?L"Исходящие":L"Входящие"):(g_reported_scope?L"Outgoing":L"Incoming"));
    SetWindowTextW(g_window,caption);
}

static void SelectTaskScope(BOOL reported)
{
    if(g_reported_scope==reported)return;
    g_activity_reveal_key[0]=0;
    g_reported_scope=reported;
    UpdateScopeLabels();
    RefreshTaskList();UpdateTooltips();
    InvalidateRect(g_tab_all,NULL,TRUE);
    InvalidateRect(g_tab_current,NULL,TRUE);
    InvalidateRect(g_tab_done,NULL,TRUE);
    InvalidateRect(g_tab_reported,NULL,TRUE);
    InvalidateRect(g_tab_assigned,NULL,TRUE);
}

static void FormatWorkdayTime(wchar_t *text,size_t capacity,ULONGLONG seconds)
{
    swprintf(text,capacity,L"%02llu:%02llu:%02llu",seconds/3600ULL,seconds/60ULL%60ULL,seconds%60ULL);
}

#include "native_timer_render.h"
static ULONGLONG DisplayedWorkdaySeconds(void)
{
    if(!g_timer_countdown)return g_workday_elapsed_seconds;
    ULONGLONG duration=WorkdayDurationMinutes()*60ULL;
    return duration-min(g_workday_elapsed_seconds,duration);
}

static const wchar_t *TimerTooltipText(void)
{
    static wchar_t text[256];
    wchar_t summary[96];
    unsigned minutes=WorkdayDurationMinutes();
    wchar_t duration[32];
    if(minutes==WORKDAY_DEFAULT_MINUTES)
        wcscpy_s(duration,_countof(duration),g_russian?L"9 часов":L"9 hours");
    else swprintf(duration,_countof(duration),g_russian?L"%02u:%02u ч":L"%02u:%02u h",minutes/60,minutes%60);
    if(g_bar_time&&g_timer_countdown)
        swprintf(summary,_countof(summary),g_russian?L"Осталось %d%% рабочего дня":L"%d%% of the workday remaining",TimerProgressAmount()/10);
    else if(g_timer_countdown)
        swprintf(summary,_countof(summary),g_russian?L"Осталось %ls":L"Remaining %ls",g_timer_numbers);
    else if(g_bar_time)
        swprintf(summary,_countof(summary),g_russian?L"%d%% рабочего дня":L"%d%% of the workday",g_timer_bar_amount/10);
    else
        swprintf(summary,_countof(summary),g_russian?L"Прошло %ls из %ls":L"Elapsed %ls of %ls",g_timer_numbers,duration);
    swprintf(text,_countof(text),
        g_russian?L"%ls\nЛКМ — прошедшее / оставшееся время\nПКМ — меню таймера":
            L"%ls\nLeft-click — elapsed / remaining time\nRight-click — timer menu",summary);
    return text;
}

static void RefreshVisibleTimerTooltip(void)
{
    if(!g_tooltips||!IsWindowVisible(g_tooltips))return;
    TOOLINFOW current={.cbSize=sizeof(current)-sizeof(void*)};
    if(SendMessageW(g_tooltips,TTM_GETCURRENTTOOLW,0,(LPARAM)&current)&&current.hwnd==g_window&&current.uId==(UINT_PTR)g_timer)
        SendMessageW(g_tooltips,TTM_UPDATE,0,0);
}

static void UpdateTimer(void)
{
    BOOL was_overrun=TimerShowsOverrun();
    ULONGLONG now = CurrentFileTime();
    if(g_workday_started){
        SYSTEMTIME now_local,start_local;GetLocalTime(&now_local);
        if(!FileTimeToLocalSystem(g_workday_started,&start_local)||!WorkdaySameLocalDate(&now_local,&start_local)){
            g_workday_started=0;SaveSettings();
        }
    }
    ULONGLONG elapsed_seconds = WorkdayElapsedSeconds(g_workday_started/10000000ULL,now/10000000ULL);
    ULONGLONG duration_seconds=WorkdayDurationMinutes()*60ULL;
    g_workday_elapsed_seconds=elapsed_seconds;
    g_timer_bar_amount=elapsed_seconds>=duration_seconds?1000:(int)(elapsed_seconds*1000/duration_seconds);
    FormatWorkdayTime(g_timer_numbers,_countof(g_timer_numbers),DisplayedWorkdaySeconds());
    g_timer_overrun=g_workday_started&&elapsed_seconds>=duration_seconds;
    wchar_t text[96];
    if(g_bar_time)swprintf(text,_countof(text),L"%d%%",TimerProgressAmount()/10);
    else wcscpy_s(text,_countof(text),g_timer_numbers);
    if(TimerShowsOverrun())
        wcscat_s(text,_countof(text),g_russian?L" · Пора домой \xD83E\xDD17":L" · Time to go home \xD83E\xDD17");
    SetWindowTextW(g_timer, text);
    UpdateDesktopWidgetTime();
    RefreshVisibleTimerTooltip();
    if(was_overrun!=TimerShowsOverrun()&&g_window&&g_settings){
        RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);
    }
}

static BOOL UpdatedUsesTimestamp(void)
{
    return !g_jira_busy&&!g_jira_stale&&!g_status_sync_warning&&g_completion_notice_until<=GetTickCount64()&&
        !g_bookmarks.showing&&!g_bookmarks.editing&&!BookmarkNoticeVisible();
}
static void UpdatedTimestamp(wchar_t *text,size_t count)
{
    swprintf(text,count,g_russian?L"Обновлено %02u:%02u:%02u":L"Updated %02u:%02u:%02u",g_updated_time.wHour,g_updated_time.wMinute,g_updated_time.wSecond);
}
static SyncFailure RefreshFailure(const JiraConnection *c)
{
    if(c->response_status==401)return SYNC_AUTH;
    if(c->response_status==403)return SYNC_FORBIDDEN;
    if(c->response_status==429)return SYNC_LIMIT;
    return c->connection_failed?SYNC_OFFLINE:SYNC_FAILED;
}
static void StaleCaption(wchar_t label[128],int available)
{
    const wchar_t *ru[]={L"Jira: ошибка обновления",L"Нет связи с Jira",L"Проверьте токен Jira",L"Jira: нет доступа",L"Jira: лимит запросов"};
    const wchar_t *en[]={L"Jira refresh failed",L"Jira offline",L"Check Jira token",L"Jira access denied",L"Jira rate limit"};
    const wchar_t *reason=g_russian?ru[g_sync_failure]:en[g_sync_failure];
    if(!g_updated_time.wYear){wcscpy_s(label,128,reason);return;}
    SYSTEMTIME now;GetLocalTime(&now);
    BOOL today=now.wYear==g_updated_time.wYear&&now.wMonth==g_updated_time.wMonth&&now.wDay==g_updated_time.wDay;
    wchar_t stamp[32];
    if(today)swprintf(stamp,32,L"%02u:%02u",g_updated_time.wHour,g_updated_time.wMinute);
    else swprintf(stamp,32,L"%02u.%02u %02u:%02u",g_updated_time.wDay,g_updated_time.wMonth,g_updated_time.wHour,g_updated_time.wMinute);
    swprintf(label,128,g_russian?L"%ls · данные на %ls":L"%ls · as of %ls",reason,stamp);
    if(available<=0)return;
    HDC dc=GetDC(g_updated);HGDIOBJ old=SelectObject(dc,g_small_font);SIZE size;
    GetTextExtentPoint32W(dc,label,(int)wcslen(label),&size);
    if(size.cx>available-D(3)){
        swprintf(label,128,L"%ls · %ls",reason,stamp);
        GetTextExtentPoint32W(dc,label,(int)wcslen(label),&size);
        if(size.cx>available-D(3))swprintf(label,128,L"! %ls",stamp);
    }
    SelectObject(dc,old);ReleaseDC(g_updated,dc);
}
static void SetUpdatedCaption(int available)
{
    if(!g_updated)return;
    if(g_bookmarks.showing||g_bookmarks.editing||BookmarkNoticeVisible()){BookmarkFooterOverride();return;}
    wchar_t label[128];
    if(g_jira_busy)wcscpy_s(label,128,g_russian?L"Jira: загрузка…":L"Jira: loading…");
    else if(g_initial_view==INITIAL_WAIT)wcscpy_s(label,128,g_russian?L"Jira: ожидание загрузки…":L"Jira: waiting to load…");
    else if(g_initial_view==INITIAL_SIGNED_OUT)wcscpy_s(label,128,g_russian?L"Jira: подключитесь в настройках":L"Jira: connect in settings");
    else if(g_jira_stale)StaleCaption(label,available);
    else if(g_status_sync_warning)wcscpy_s(label,128,g_russian?L"Jira: статусы не подтверждены · подробнее в ⋯":L"Jira: statuses not confirmed · details in ⋯");
    else if(g_completion_notice_until>GetTickCount64())wcsncpy_s(label,128,g_completion_notice,_TRUNCATE);
    else{
        UpdatedTimestamp(label,_countof(label));
        if(available>=0){
            HDC dc=GetDC(g_updated);HGDIOBJ old=SelectObject(dc,g_small_font);SIZE size;
            GetTextExtentPoint32W(dc,label,(int)wcslen(label),&size);SelectObject(dc,old);ReleaseDC(g_updated,dc);
            RECT text=UpdatedTextRect((RECT){0,0,available,D(28)});
            if(size.cx>text.right-text.left)swprintf(label,128,L"%02u:%02u:%02u",g_updated_time.wHour,g_updated_time.wMinute,g_updated_time.wSecond);
        }
    }
    wchar_t previous[128];GetWindowTextW(g_updated,previous,_countof(previous));
    if(wcscmp(previous,label))SetWindowTextW(g_updated,label);
}
static void UpdateLastUpdated(void)
{
    if(g_settings){RECT client;GetClientRect(g_window,&client);LayoutControls(client.right,client.bottom);}
    else SetUpdatedCaption(-1);
}

static void UpdateLanguage(void)
{
    SetWindowTextW(g_filter,g_russian?L"Фильтр статусов":L"Status filter");
    SetWindowTextW(g_refresh,g_russian?L"Обновить Jira":L"Refresh Jira");
    SetWindowTextW(g_plan_button,g_russian?L"Мой план":L"My plan");
    SetWindowTextW(g_week_button,g_russian?L"Статистика":L"Statistics");
    RefreshWeek();
    RefreshPlan();
    SetWindowTextW(g_comments,g_russian?L"Комментарии":L"Comments");
    SetWindowTextW(g_settings,g_update_available?(g_russian?L"Доступно обновление":L"Update available"):
        (g_russian?L"О приложении и подключении":L"About and connection"));
    SetWindowTextW(g_theme,g_russian?L"Переключить тему":L"Switch theme");
    UpdateScopeLabels();
    UpdateTabLabels();
    UpdateColumnLabels();
    UpdateLastUpdated();
    UpdateTimer();
    g_preserve_popover_refresh=TRUE;
    RefreshTaskList();
    g_preserve_popover_refresh=FALSE;
    RepositionTaskPopover();
    RefreshTaskPopover();
    if(g_popover.input)InvalidateRect(g_popover.input,NULL,TRUE);
    for(TaskPopover *item=g_detached_popovers;item;item=item->next){
        TaskPopover *previous=g_active_popover;g_active_popover=item;
        RefreshTaskPopover();
        RepositionTaskPopover();
        if(item->input)InvalidateRect(item->input,NULL,TRUE);
        g_active_popover=previous;
    }
    UpdateTooltips();
    UpdateSettingsLanguage();
    InvalidateRect(g_window, NULL, TRUE);
}

static BOOL BuildTaskUrl(const wchar_t *base_url,const wchar_t *key,wchar_t *url,size_t capacity)
{
    wchar_t base[768];
    if(!base_url||!*base_url||!key||!*key||!url||capacity<1)return FALSE;
    wcsncpy_s(base,_countof(base),base_url,_TRUNCATE);
    size_t length=wcslen(base);while(length&&base[length-1]==L'/')base[--length]=0;
    return swprintf(url,capacity,L"%ls/browse/%ls",base,key)>=0;
}

static BOOL CopyTextToClipboard(const wchar_t *text)
{
    if(!text)return FALSE;
    size_t bytes=(wcslen(text)+1)*sizeof(wchar_t);
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if(!memory)return FALSE;
    void *buffer=GlobalLock(memory);
    if(!buffer){GlobalFree(memory);return FALSE;}
    memcpy(buffer,text,bytes);GlobalUnlock(memory);
    if(!OpenClipboard(g_window)){GlobalFree(memory);return FALSE;}
    BOOL copied=EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,memory)!=NULL;
    CloseClipboard();
    if(!copied)GlobalFree(memory); /* Windows owns the allocation only on success. */
    return copied;
}

static BOOL OpenTaskInJiraFrom(HWND owner,const wchar_t *key)
{
    wchar_t base[768],url[1024];
    if(!JiraGetUrl(base,_countof(base))||!BuildTaskUrl(base,key,url,_countof(url)))return FALSE;
    return (INT_PTR)ShellExecuteW(owner,L"open",url,NULL,NULL,SW_SHOWNORMAL)>32;
}
static BOOL OpenTaskInJira(const wchar_t *key){return OpenTaskInJiraFrom(g_window,key);}

static void RecreateBrushes(void)
{
    if (g_window_brush) DeleteObject(g_window_brush);
    if (g_panel_brush) DeleteObject(g_panel_brush);
    if (g_popover_brush) DeleteObject(g_popover_brush);
    g_window_brush = CreateSolidBrush(WindowColor());
    g_panel_brush = CreateSolidBrush(PanelColor());
    g_popover_brush = CreateSolidBrush(PopoverColor());
}

static void ApplyWindowCaptionTheme(HWND window)
{
    if(!window)return;
    BOOL dark=g_dark;
    COLORREF caption=WindowColor(),text=TextColor();
    DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    /* DWMWA_CAPTION_COLOR and DWMWA_TEXT_COLOR (Windows 11). */
    DwmSetWindowAttribute(window,35,&caption,sizeof(caption));
    DwmSetWindowAttribute(window,36,&text,sizeof(text));
    RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_FRAME|RDW_UPDATENOW);
}

static void ApplyTheme(void)
{
    RowLiftClear(FALSE);
    RecreateBrushes();
    RefreshPlan();
    RefreshWeek();
    ApplyWindowCaptionTheme(g_window);
    SetWindowTheme(g_list, g_dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
    SetWindowTheme(ListView_GetHeader(g_list), g_dark ? L"DarkMode_ItemsView" : L"Explorer", NULL);
    SetWindowTheme(g_search, g_dark ? L"DarkMode_CFD" : L"Explorer", NULL);
    ListView_SetBkColor(g_list, PanelColor());
    ListView_SetTextBkColor(g_list, PanelColor());
    ListView_SetTextColor(g_list, TextColor());
    if(g_popover.window){
        if(g_popover.text)SetWindowTheme(g_popover.text,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        if(g_popover.input)SetWindowTheme(g_popover.input,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        RefreshTaskPopover();
        RedrawWindow(g_popover.window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    }
    for(TaskPopover *item=g_detached_popovers;item;item=item->next){
        if(item->text)SetWindowTheme(item->text,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        if(item->input)SetWindowTheme(item->input,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        TaskPopover *previous=g_active_popover;g_active_popover=item;
        RefreshTaskPopover();g_active_popover=previous;
        RedrawWindow(item->window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    }
    RedrawWindow(g_window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

static void LayoutFooterControls(int width,int height)
{
    const int margin=D(10),footer=D(36),footer_y=height-footer+D(4);
    MoveWindow(g_start_edit,margin,footer_y+D(3),D(65),D(22),TRUE);
    g_footer_target_right=width-margin;
    if(!g_footer_right)g_footer_right=g_footer_target_right;
    if(!g_footer_pinned&&!g_footer_animating)g_footer_right=g_footer_target_right;
    int right=g_footer_right;
    HWND buttons[]={g_settings,g_theme,g_refresh};
    for(int i=0;i<_countof(buttons);i++){
        int w=D(28);
        right-=w;MoveWindow(buttons[i],right,footer_y,w,D(28),TRUE);
        right-=D(3);
    }
    /* Reserve the largest timer mode for a stable timestamp, but position
       the link next to the content currently displayed. */
    HDC dc=GetDC(g_window);
    int timer_width=TimerReservedWidth(dc);
    int timer_slot=max(D(65),TimerBarWidth(dc)+D(4));
    timer_slot=max(timer_slot,timer_width);
    wchar_t plan[32],label[128];GetWindowTextW(g_plan_button,plan,_countof(plan));
    SIZE title={0},stats={0},stamp={0},minimum={0};
    HGDIOBJ saved=SelectObject(dc,g_font);
    GetTextExtentPoint32W(dc,plan,(int)wcslen(plan),&title);
    GetWindowTextW(g_week_button,plan,_countof(plan));
    GetTextExtentPoint32W(dc,plan,(int)wcslen(plan),&stats);
    SelectObject(dc,g_small_font);
    UpdatedTimestamp(label,_countof(label));
    GetTextExtentPoint32W(dc,label,(int)wcslen(label),&stamp);
    GetTextExtentPoint32W(dc,L"88:88:88",8,&minimum);
    SelectObject(dc,saved);ReleaseDC(g_window,dc);
    int room=max(0,right-margin-D(8)-D(10));
    int minimum_label=minimum.cx+D(4);
    int plan_width=title.cx+D(35);
    int week_width=stats.cx+D(35);
    int reserve=g_jira_stale&&!g_jira_busy?D(200):stamp.cx+D(3);
    if(timer_slot+plan_width+week_width+reserve>room)week_width=D(32);
    if(timer_slot+plan_width+week_width+minimum_label>room||
       (g_jira_stale&&!g_jira_busy&&timer_slot+plan_width+week_width+reserve>room))plan_width=D(32);
    timer_slot=min(timer_slot,max(0,room-plan_width-week_width-minimum_label));
    timer_width=min(timer_width,timer_slot);
    int available=max(0,room-timer_slot-plan_width-week_width);
    if(UpdatedUsesTimestamp())available=min(available,stamp.cx+D(3));
    int label_left=right-D(8)-available;
    MoveWindow(g_timer,margin,footer_y,timer_width,D(28),TRUE);
    int link_left=margin+(g_workday_edit?D(65):timer_width);
    SetWindowPos(g_plan_button,NULL,link_left,footer_y,plan_width,D(28),
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);
    InvalidateRect(g_plan_button,NULL,FALSE);
    SetWindowPos(g_week_button,NULL,link_left+plan_width,footer_y,week_width,D(28),
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);
    InvalidateRect(g_week_button,NULL,FALSE);
    /* An owner-drawn STATIC must repaint at its final geometry. Copying its old
       pixels on resize shifts right-aligned text and leaves duplicate digits. */
    SetWindowPos(g_updated,NULL,label_left,footer_y,available,D(28),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);
    SetUpdatedCaption(available);InvalidateRect(g_updated,NULL,FALSE);
}

static void StatusHeaderRects(HDC dc,RECT cell,const wchar_t *label,RECT *text,RECT *button)
{
    int height=cell.bottom-cell.top;
    int size=max(12,min(D(22),height-D(2))),gap=D(5);
    HGDIOBJ old=SelectObject(dc,g_small_font);SIZE measured={0};
    GetTextExtentPoint32W(dc,label,(int)wcslen(label),&measured);SelectObject(dc,old);
    int text_width=min(measured.cx,max(0,cell.right-cell.left-size-gap-D(6)));
    int left=cell.left+max(0,(cell.right-cell.left-text_width-gap-size)/2);
    *text=(RECT){left,cell.top,left+text_width,cell.bottom};
    *button=(RECT){text->right+gap,cell.top+(height-size)/2,text->right+gap+size,cell.top+(height-size)/2+size};
}

static void LayoutStatusFilter(void)
{
    if(!g_list||!g_filter||!g_small_font)return;
    HWND header=ListView_GetHeader(g_list);RECT cell,text,button;
    if(!Header_GetItemRect(header,STATUS_COLUMN,&cell))return;
    wchar_t label[80]={0};HDITEMW item={0};item.mask=HDI_TEXT;item.pszText=label;item.cchTextMax=80;
    Header_GetItem(header,STATUS_COLUMN,&item);
    HDC dc=GetDC(header);StatusHeaderRects(dc,cell,label,&text,&button);ReleaseDC(header,dc);
    SetWindowPos(g_filter,HWND_TOP,button.left,button.top,button.right-button.left,button.bottom-button.top,SWP_NOACTIVATE);
    InvalidateRect(header,NULL,FALSE);
}

static int TaskKeyColumnWidth(HDC dc)
{
    static const TaskItem *measured_tasks;
    static HFONT measured_font;
    static int measured_count=-1,measured_density=-1,measured_width;
    static UINT measured_dpi;
    if(measured_tasks==g_tasks&&measured_count==g_task_count&&measured_font==g_font&&measured_dpi==g_dpi&&measured_density==g_density)
        return measured_width;
    int width=D(70);
    for(int i=0;i<g_task_count;i++)if(g_tasks[i].key){
        SIZE size={0};GetTextExtentPoint32W(dc,g_tasks[i].key,(int)wcslen(g_tasks[i].key),&size);
        width=max(width,size.cx+D(18));
        if(width>=D(160)){width=D(160);break;}
    }
    /* Snapshots allocate replacement task storage before releasing the old one.
       Status sorting only reorders immutable keys, so it does not invalidate width. */
    measured_tasks=g_tasks;measured_count=g_task_count;measured_font=g_font;
    measured_dpi=g_dpi;measured_density=g_density;measured_width=width;return width;
}

static void LayoutControls(int width, int height)
{
    CancelTaskListTip();
    g_task_mark_columns.valid=FALSE;
    CloseStatusMark();
    RowLiftClear(FALSE);
    if (!g_settings || width <= 0 || height <= 0) return;
    const int margin = D(10), gap = D(5), toolbar = D(28), footer = D(36);
    HWND tabs[] = { g_tab_all, g_tab_current, g_tab_done };
    int tab_widths[3], tabs_width = 0;
    HDC dc = GetDC(g_window);
    HGDIOBJ old_font = SelectObject(dc, g_font);
    /* Reserve the same localized slots in both scopes. Counts never change anchors. */
    const wchar_t *tab_samples[3][2]={{L"All 999",L"Все 999"},{L"Current 999",L"Текущие 999"},{L"Done 999",L"Готово 999"}};
    for (int i = 0; i < 3; ++i) {
        tab_widths[i]=0;
        if((i==0&&!g_show_all_tab)||(i==2&&!g_show_done_tab))continue;
        for(int language=0;language<2;language++){
            SIZE size;GetTextExtentPoint32W(dc,tab_samples[i][language],(int)wcslen(tab_samples[i][language]),&size);
            tab_widths[i]=max(tab_widths[i],size.cx+D(14));
        }
        tabs_width += tab_widths[i];
    }
    /* Joined modes grow only for visible inline counts; spare width belongs to search. */
    const int assigned_width=ScopeButtonWidth(dc,FALSE),reported_width=ScopeButtonWidth(dc,TRUE);
    const int scopes_width=assigned_width+reported_width,scope_gap=D(8),toolbar_y=margin;
    int search_left=margin;
    int search_width=max(D(60),width-margin*2-tabs_width-gap-scopes_width-scope_gap);
    MoveWindow(g_tab_assigned,search_left+search_width+scope_gap,toolbar_y,assigned_width,toolbar,TRUE);
    MoveWindow(g_tab_reported,search_left+search_width+scope_gap+assigned_width,toolbar_y,reported_width,toolbar,TRUE);
    g_search_frame = (RECT){ search_left, toolbar_y, search_left + search_width, toolbar_y + toolbar };
    BOOL has_query = GetWindowTextLengthW(g_search) > 0;
    wchar_t found[64];
    swprintf(found,64,g_russian?L"Найдено: %d":L"Found: %d",ListView_GetItemCount(g_list));
    SetWindowTextW(g_search_count,found);
    HGDIOBJ count_font=SelectObject(dc,g_small_font);
    SIZE count_size;GetTextExtentPoint32W(dc,L"Найдено: 999",12,&count_size);
    SelectObject(dc,count_font);
    int count_width=has_query?count_size.cx+D(8):0;
    TEXTMETRICW metrics;GetTextMetricsW(dc,&metrics);
    /* Hide the secondary match count rather than cover the input at minimum width. */
    if(search_width-D(58)-count_width<D(24))count_width=0;
    MoveWindow(g_search, search_left + D(27), toolbar_y + (toolbar-metrics.tmHeight)/2, max(D(1),search_width - D(58)-count_width), metrics.tmHeight, TRUE);
    MoveWindow(g_search_count,search_left+search_width-D(28)-count_width,toolbar_y+D(2),count_width,toolbar-D(4),TRUE);
    ShowWindow(g_search_count,has_query?SW_SHOWNA:SW_HIDE);
    MoveWindow(g_clear_search, search_left + search_width - D(26), toolbar_y + D(2), D(24), toolbar - D(4), TRUE);
    ShowWindow(g_clear_search, SW_SHOWNA);
    int x = search_left + search_width + scope_gap + scopes_width + gap;
    for (int i = 0; i < 3; ++i) {
        if((i==0&&!g_show_all_tab)||(i==2&&!g_show_done_tab)){ShowWindow(tabs[i],SW_HIDE);continue;}
        ShowWindow(tabs[i],SW_SHOWNA);
        MoveWindow(tabs[i], x, toolbar_y, tab_widths[i], toolbar, TRUE);
        x += tab_widths[i];
    }
    int list_top = toolbar_y + toolbar + D(9);
    MoveWindow(g_list, margin, list_top, width - margin * 2, max(0, height - list_top - footer), TRUE);
    RECT list_client;
    GetClientRect(g_list, &list_client);
    /* Keep column geometry independent of whether the vertical scrollbar is showing. */
    int scrollbar=GetSystemMetricsForDpi(SM_CXVSCROLL,g_dpi);
    int list_width=max(0,list_client.right-((GetWindowLongPtrW(g_list,GWL_STYLE)&WS_VSCROLL)?0:scrollbar));
    /* Fit issue keys without changing the column width when filters change. */
    int key_width=TaskKeyColumnWidth(dc);
    ListView_SetColumnWidth(g_list, 0, D(28));
    ListView_SetColumnWidth(g_list, 1, key_width);
    int status_width=min(D(136),max(D(122),list_width-D(28)-key_width-D(60)-DueDateMinimumColumnWidth(dc)));
    int due_budget=max(0,list_width-D(28)-key_width-status_width-D(60));
    int due_width=min(DueDateColumnWidth(dc),due_budget);
    int fixed=D(28)+key_width+status_width+due_width,content=max(0,list_width-fixed);
    int comments_width=g_comments_visual_mode?max(D(170),content*45/100)*g_comments_reveal/1000:0;
    RECT outer;GetWindowRect(g_window,&outer);
    int narrow_client=MulDiv(510,(int)g_dpi,96)-((outer.right-outer.left)-width);
    comments_width=min(comments_width,max(0,width-narrow_client));
    if(comments_width>content)comments_width=content;
    if(due_width)comments_width=min(comments_width,max(0,content-D(60)));
    ListView_SetColumnWidth(g_list, COMMENTS_COLUMN, comments_width);
    ListView_SetColumnWidth(g_list, STATUS_COLUMN, status_width);
    ListView_SetColumnWidth(g_list,DUE_COLUMN,due_width);
    ListView_SetColumnWidth(g_list, 2, max(0,content-comments_width));
    LayoutStatusFilter();

    SelectObject(dc, old_font);
    ReleaseDC(g_window, dc);
    LayoutFooterControls(width,height);
    LayoutBookmarkControls();
    LayoutInitialView();
    InvalidateRect(g_window, NULL, FALSE);
}

static BOOL CursorInFooterGroup(void)
{
    if(!g_refresh||!g_settings)return FALSE;
    RECT left,right;POINT cursor;
    if(!GetWindowRect(g_refresh,&left)||!GetWindowRect(g_settings,&right)||!GetCursorPos(&cursor))return FALSE;
    RECT group={left.left-D(4),min(left.top,right.top)-D(5),right.right+D(4),max(left.bottom,right.bottom)+D(5)};
    return PtInRect(&group,cursor);
}

static int NextAnimatedWidth(int current,int target)
{
    int distance=abs(target-current),step=max(D(12),distance/4);
    return current<target?min(target,current+step):max(target,current-step);
}

static int NextCommentsReveal(int current,int target)
{
    int distance=abs(target-current),step=max(125,distance/4);
    return current<target?min(target,current+step):max(target,current-step);
}

static void LayoutAnimatedFrame(void)
{
    RECT client;GetClientRect(g_window,&client);
    SendMessageW(g_list,WM_SETREDRAW,FALSE,0);
    LayoutControls(client.right,client.bottom);
    SendMessageW(g_list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(g_list,NULL,FALSE);
}

static void AnimateFooterTick(void)
{
    int target_reveal=g_comments_mode?1000:0;
    BOOL reveal_changed=g_comments_reveal!=target_reveal;
    BOOL window_resized=FALSE;
    if(reveal_changed){
        g_comments_reveal=NextCommentsReveal(g_comments_reveal,target_reveal);
        if(!g_comments_reveal&&g_comments_visual_mode){
            g_comments_visual_mode=0;UpdateColumnLabels();RefreshTaskList();
        }
    }
    if(g_window_expand_target){
        RECT outer;GetWindowRect(g_window,&outer);
        int next=NextAnimatedWidth(outer.right-outer.left,g_window_expand_target);
        SetWindowPos(g_window,NULL,0,0,next,outer.bottom-outer.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
        window_resized=TRUE;
        if(next==g_window_expand_target)g_window_expand_target=0;
    }
    if(g_footer_pinned){
        if(CursorInFooterGroup()){
            if(reveal_changed&&!window_resized)LayoutAnimatedFrame();
            RedrawWindow(g_window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
            return;
        }
        g_footer_pinned=FALSE;g_footer_animating=TRUE;
    }
    if(g_footer_deferred_width){
        RECT outer;GetWindowRect(g_window,&outer);
        int current=outer.right-outer.left,target=g_footer_deferred_width;
        int next=NextAnimatedWidth(current,target);
        RECT client;GetClientRect(g_window,&client);
        if(!g_footer_hold_during_resize)g_footer_right=client.right+(next-current)-D(10);
        SetWindowPos(g_window,NULL,0,0,next,outer.bottom-outer.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
        window_resized=TRUE;
        if(next==target){g_footer_deferred_width=0;g_footer_hold_during_resize=FALSE;}
    }else if(g_footer_right!=g_footer_target_right){
        int distance=g_footer_target_right-g_footer_right;
        int step=max(D(4),abs(distance)/4);
        g_footer_right+=distance>0?min(step,distance):-min(step,-distance);
        RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);
    }
    if(reveal_changed&&!window_resized)LayoutAnimatedFrame();
    RedrawWindow(g_window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
    if(!g_window_expand_target&&!g_footer_deferred_width&&g_footer_right==g_footer_target_right&&g_comments_reveal==target_reveal){
        g_footer_animating=FALSE;KillTimer(g_window,6);
    }
}

static BOOL FooterShrinkNeedsDeferral(int desired_width,int current_width,int client_width,int footer_right)
{
    if(desired_width>=current_width)return FALSE;
    int narrow_footer_right=client_width-(current_width-desired_width)-D(10);
    return footer_right>narrow_footer_right+D(1);
}

static int CommentsWindowTargetWidth(int mode)
{
    return MulDiv(mode?830:(g_compact_width_dip?g_compact_width_dip:510),(int)g_dpi,96);
}

static void DrawControlIcon(HDC dc, int id, int cx, int cy, COLORREF color)
{
    HPEN pen = CreatePen(PS_SOLID, max(1, D(1)), color);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
    int r = D(6);
    if (id == IDC_FILTER) {
        POINT points[] = {{cx-r,cy-r},{cx+r,cy-r},{cx+D(2),cy},{cx+D(2),cy+r},{cx-D(2),cy+D(4)},{cx-D(2),cy},{cx-r,cy-r}};
        Polyline(dc, points, 7);
    } else if (id == IDC_COMMENTS) {
        if (g_comments_mode == 2) {
            // Local notes: a pencil, independent of the installed icon font.
            POINT pencil[]={{cx-D(6),cy+D(6)},{cx-D(4),cy+D(1)},
                {cx+D(3),cy-D(6)},{cx+D(6),cy-D(3)},
                {cx-D(1),cy+D(4)},{cx-D(6),cy+D(6)}};
            Polyline(dc,pencil,6);
            MoveToEx(dc,cx-D(4),cy+D(1),NULL);LineTo(dc,cx-D(1),cy+D(4));
        } else {
            POINT bubble[] = {{cx-r,cy-D(5)},{cx+r,cy-D(5)},{cx+r,cy+D(3)},
                {cx,cy+D(3)},{cx-D(4),cy+r},{cx-D(4),cy+D(3)},
                {cx-r,cy+D(3)},{cx-r,cy-D(5)}};
            Polyline(dc,bubble,8);
            if (g_comments_mode == 0) {
                // Hidden comments: the same bubble crossed out.
                MoveToEx(dc,cx-D(7),cy+D(7),NULL);
                LineTo(dc,cx+D(7),cy-D(7));
            }
        }
    } else if (id == IDC_WEEK) {
        SetDCBrushColor(dc,color);
        for(int i=0;i<3;i++){
            int x=cx+D(5*i-6);
            RECT bar={x,cy-D(i==0?0:i==1?7:4),x+D(3),cy+D(6)};
            FillRect(dc,&bar,GetStockObject(DC_BRUSH));
        }
    } else if (id == IDC_PLAN) {
        POINT axes[]={{cx-r,cy-r},{cx-r,cy+r},{cx+r,cy+r}};
        Polyline(dc,axes,3);
        MoveToEx(dc,cx-D(3),cy-D(4),NULL);LineTo(dc,cx+D(2),cy-D(4));
        MoveToEx(dc,cx-D(1),cy-D(1),NULL);LineTo(dc,cx+D(5),cy-D(1));
        MoveToEx(dc,cx+D(2),cy+D(2),NULL);LineTo(dc,cx+D(6),cy+D(2));
    } else if (id == IDC_REFRESH) {
        Arc(dc,cx-r,cy-r,cx+r,cy+r,cx+D(2),cy-r,cx+r,cy-D(3));
        POINT arrow[]={{cx+r,cy-r},{cx+r,cy-D(2)},{cx+D(2),cy-D(2)}};
        Polyline(dc,arrow,3);
    } else if (id == IDC_THEME && !g_dark) {
        // A single outline, no filled crescent or font-dependent glyph.
        POINT moon[]={{cx+D(1),cy-r},{cx-D(8),cy-D(5)},{cx-D(7),cy+D(6)},{cx+D(1),cy+r},
            {cx+D(4),cy+r},{cx+D(6),cy+D(4)},{cx+r,cy+D(1)},
            {cx-D(1),cy+D(4)},{cx-D(3),cy-D(3)},{cx+D(1),cy-r}};
        PolyBezier(dc,moon,10);
    } else if (id == IDC_THEME) {
        Ellipse(dc,cx-D(3),cy-D(3),cx+D(3)+1,cy+D(3)+1);
        int rays[][4]={{0,-7,0,-5},{0,5,0,7},{-7,0,-5,0},{5,0,7,0},{-5,-5,-4,-4},{4,4,5,5},{-5,5,-4,4},{4,-4,5,-5}};
        for(int i=0;i<8;i++){MoveToEx(dc,cx+D(rays[i][0]),cy+D(rays[i][1]),NULL);LineTo(dc,cx+D(rays[i][2]),cy+D(rays[i][3]));}
    } else if (id == IDC_SETTINGS) {
        HBRUSH fill=CreateSolidBrush(color); SelectObject(dc,fill);
        for(int i=-1;i<=1;i++) Ellipse(dc,cx+D(i*5)-1,cy-1,cx+D(i*5)+2,cy+2);
        SelectObject(dc,old_brush); DeleteObject(fill);
    } else if (id == IDC_CLEAR_SEARCH) {
        MoveToEx(dc,cx-D(3),cy-D(3),NULL);LineTo(dc,cx+D(4),cy+D(4));
        MoveToEx(dc,cx+D(3),cy-D(3),NULL);LineTo(dc,cx-D(4),cy+D(4));
    } else if (id == IDC_SEARCH) {
        Ellipse(dc,cx-D(5),cy-D(5),cx+D(3),cy+D(3));
        MoveToEx(dc,cx+D(2),cy+D(2),NULL);LineTo(dc,cx+D(6),cy+D(6));
    }
    SelectObject(dc,old_brush); SelectObject(dc,old_pen); DeleteObject(pen);
}

static void DrawScopeIcon(HDC dc,RECT rect,COLORREF color,BOOL reported,unsigned activity,COLORREF background)
{
    (void)activity;(void)background; /* Events are painted as a separate counter, never a corner dot. */
    int cx=(rect.left+rect.right)/2,cy=(rect.top+rect.bottom)/2;
    int size=D(14),left=cx-size/2,top=cy-size/2,right=left+size-1,bottom=top+size-1;
    HPEN pen=CreatePen(PS_SOLID,max(1,D(1)),color);
    HGDIOBJ old_pen=SelectObject(dc,pen),old_brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
    if(reported){
        POINT plane[]={{left,cy-D(4)},{right,top},{cx+D(3),bottom},{cx-D(1),cy+D(1)},{left,cy-D(4)}};
        Polyline(dc,plane,_countof(plane));
        MoveToEx(dc,cx-D(1),cy+D(1),NULL);LineTo(dc,right,top);
    }else{
        POINT tray[]={{left,cy},{cx-D(4),top},{cx+D(4),top},{right,cy},{right,bottom},{left,bottom},{left,cy}};
        Polyline(dc,tray,_countof(tray));
        POINT lip[]={{left,cy},{cx-D(4),cy},{cx-D(2),cy+D(2)},{cx+D(2),cy+D(2)},{cx+D(4),cy},{right,cy}};
        Polyline(dc,lip,_countof(lip));
    }
    SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(pen);
}
static void DrawScopeButton(const DRAWITEMSTRUCT *draw)
{
    HDC dc=draw->hDC;RECT rect=draw->rcItem;BOOL reported=draw->CtlID==IDC_TAB_REPORTED;
    BOOL selected=g_reported_scope==reported,hovered=g_hover_button==draw->hwndItem;
    HBRUSH background=CreateSolidBrush(WindowColor());FillRect(dc,&rect,background);
    int saved=SaveDC(dc);
    if(saved)IntersectClipRect(dc,rect.left,rect.top,rect.right,rect.bottom);
    HPEN border=CreatePen(PS_SOLID,1,BorderColor());
    HGDIOBJ old_brush=SelectObject(dc,background),old_pen=SelectObject(dc,border),old_font=SelectObject(dc,g_scope_count_font);
    int adjacent_width=ScopeButtonWidth(dc,!reported);
    RECT frame={rect.left-(reported?adjacent_width:0),rect.top+D(2),rect.right+(reported?0:adjacent_width),rect.bottom-D(2)};
    HBRUSH common=CreateSolidBrush(g_dark?RGB(35,39,46):RGB(235,238,242));SelectObject(dc,common);
    RoundRect(dc,frame.left,frame.top,frame.right,frame.bottom,D(5),D(5));
    SelectObject(dc,background);DeleteObject(common);
    RECT capsule={rect.left+D(2),rect.top+D(4),rect.right-D(2),rect.bottom-D(4)};
    if(selected||hovered){
        HBRUSH fill=CreateSolidBrush(selected?PanelColor():(g_dark?RGB(47,51,58):RGB(245,247,249)));
        SelectObject(dc,GetStockObject(NULL_PEN));
        SelectObject(dc,fill);RoundRect(dc,capsule.left,capsule.top,capsule.right,capsule.bottom,D(7),D(7));
        SelectObject(dc,background);SelectObject(dc,border);DeleteObject(fill);
    }
    if(reported){MoveToEx(dc,rect.left,rect.top+D(6),NULL);LineTo(dc,rect.left,rect.bottom-D(6));}
    ScopeCounts counts=ScopeActivityCounts(reported);wchar_t count[16]=L"";SIZE measured={0};
    if(counts.updates){swprintf(count,16,L"%d",min(counts.updates,99));GetTextExtentPoint32W(dc,count,(int)wcslen(count),&measured);}
    int content_width=D(14)+(counts.updates?D(6)+measured.cx:0);
    int left=(rect.left+rect.right-content_width)/2;
    RECT glyph={left,rect.top,left+D(14),rect.bottom};
    DrawScopeIcon(dc,glyph,selected?AccentColor():MutedColor(),reported,0,PanelColor());
    if(counts.updates){
        RECT text={left+D(14)+D(6),rect.top+D(4),left+content_width,rect.bottom-D(4)};
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,g_dark?RGB(194,224,255):RGB(10,72,134));
        DrawTextW(dc,count,-1,&text,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    if(g_keyboard_button==draw->hwndItem&&(draw->itemState&ODS_FOCUS)){
        HPEN focus=CreatePen(PS_SOLID,1,AccentColor());HGDIOBJ previous_pen=SelectObject(dc,focus);
        HGDIOBJ previous_brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));RECT inset=capsule;InflateRect(&inset,D(1),D(1));
        RoundRect(dc,inset.left,inset.top,inset.right,inset.bottom,D(7),D(7));
        SelectObject(dc,previous_brush);SelectObject(dc,previous_pen);DeleteObject(focus);
    }
    SelectObject(dc,old_font);SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(background);DeleteObject(border);
    if(saved)RestoreDC(dc,saved);
}

static void DrawTabCaption(HDC dc,RECT rect,const wchar_t *text,int tab)
{
    int updates=TabActivityCount(tab);
    if(!updates){
        DrawTextW(dc,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        return;
    }
    SIZE label_size,alert_size;GetTextExtentPoint32W(dc,text,(int)wcslen(text),&label_size);
    wchar_t count[16];swprintf(count,16,L"+%d",min(updates,99));
    HGDIOBJ body_font=SelectObject(dc,g_tab_alert_font);
    GetTextExtentPoint32W(dc,count,(int)wcslen(count),&alert_size);SelectObject(dc,body_font);
    int gap=D(2),width=rect.right-rect.left,total=label_size.cx+gap+alert_size.cx;
    int left=rect.left+max(0,(width-total)/2);
    RECT label={left,rect.top,min(left+label_size.cx,rect.right-gap-alert_size.cx),rect.bottom};
    DrawTextW(dc,text,-1,&label,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    RECT alert={label.right+gap,rect.top+D(2),label.right+gap+alert_size.cx,rect.top+D(14)};
    COLORREF previous_color=SetTextColor(dc,g_dark?RGB(154,207,255):RGB(10,98,178));
    SelectObject(dc,g_tab_alert_font);DrawTextW(dc,count,-1,&alert,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    SelectObject(dc,body_font);SetTextColor(dc,previous_color);
}

static void DrawOwnerButton(const DRAWITEMSTRUCT *draw)
{
    if(draw->CtlID==IDC_BOOKMARKS||draw->CtlID==IDC_BOOKMARK_CAPTION){BookmarkDrawButton(draw);return;}
    if(draw->CtlID==IDC_TAB_ASSIGNED||draw->CtlID==IDC_TAB_REPORTED){DrawScopeButton(draw);return;}
    RECT rect = draw->rcItem;
    int id = (int)draw->CtlID;
    BOOL tab = id == IDC_TAB_ALL || id == IDC_TAB_CURRENT || id == IDC_TAB_DONE;
    BOOL text_only = id == IDC_TIMER;
    BOOL selected_tab = (id == IDC_TAB_ALL && g_tab == 0) ||
                        (id == IDC_TAB_CURRENT && g_tab == 1) ||
                        (id == IDC_TAB_DONE && g_tab == 2);
    BOOL hovered = g_hover_button == draw->hwndItem;
    COLORREF background = id == IDC_CLEAR_SEARCH ? PanelColor() : WindowColor();
    if(id==IDC_FILTER&&g_bookmarks.editing)background=BookmarkHeaderColor();
    if (!text_only && hovered) background = g_dark ? RGB(47,51,58) : RGB(233,236,240);
    if (!text_only && (draw->itemState & ODS_SELECTED)) background = g_dark ? RGB(58,65,75) : RGB(219,226,234);
    RECT surface=rect;
    HBRUSH brush = CreateSolidBrush(background);
    FillRect(draw->hDC, &rect, brush);
    DeleteObject(brush);



    BOOL framed = id==IDC_REFRESH || id==IDC_COMMENTS ||
        id==IDC_THEME || id==IDC_SETTINGS || id==IDC_INITIAL_RETRY;
    if(framed){
        HPEN border=CreatePen(PS_SOLID,1,hovered?AccentColor():(g_dark?RGB(67,76,88):RGB(174,174,174)));
        HGDIOBJ previous_pen=SelectObject(draw->hDC,border);
        HGDIOBJ previous_brush=SelectObject(draw->hDC,GetStockObject(HOLLOW_BRUSH));
        Rectangle(draw->hDC,rect.left,rect.top,rect.right,rect.bottom);
        SelectObject(draw->hDC,previous_brush);SelectObject(draw->hDC,previous_pen);DeleteObject(border);
    }

    if (!text_only && g_keyboard_button==draw->hwndItem && (draw->itemState & ODS_FOCUS)) {
        COLORREF focus_color=AccentColor();
        HPEN pen = CreatePen(PS_SOLID, 1, focus_color);
        HGDIOBJ old_pen = SelectObject(draw->hDC, pen);
        HGDIOBJ old_brush = SelectObject(draw->hDC, GetStockObject(HOLLOW_BRUSH));
        RECT focus=surface;
        Rectangle(draw->hDC, focus.left, focus.top, focus.right, focus.bottom);
        SelectObject(draw->hDC, old_brush);
        SelectObject(draw->hDC, old_pen);
        DeleteObject(pen);
    }

    wchar_t text[128] = L"";
    GetWindowTextW(draw->hwndItem, text, 128);
    SetBkMode(draw->hDC, TRANSPARENT);
    COLORREF foreground = (tab && selected_tab) || id==IDC_TIMER ? TextColor() : MutedColor();
    if (hovered || (id == IDC_FILTER && g_filter_masks[ActiveFilterIndex()] != ~0ull) || (id==IDC_COMMENTS&&g_comments_mode)) foreground = AccentColor();
    SetTextColor(draw->hDC, foreground);
    HGDIOBJ old_font = SelectObject(draw->hDC, tab ? g_font : id==IDC_TIMER ? g_timer_font : g_small_font);
    if(id==IDC_FILTER){
        SelectObject(draw->hDC,g_symbol_font);
        DrawTextW(draw->hDC,L"\xE71C",1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if(g_filter_masks[ActiveFilterIndex()]!=~0ull){
            HBRUSH dot=CreateSolidBrush(AccentColor());
            HGDIOBJ previous=SelectObject(draw->hDC,dot),old_pen=SelectObject(draw->hDC,GetStockObject(NULL_PEN));
            Ellipse(draw->hDC,rect.right-D(6),rect.top+D(2),rect.right-D(2),rect.top+D(6));
            SelectObject(draw->hDC,old_pen);SelectObject(draw->hDC,previous);DeleteObject(dot);
        }
    } else if(id==IDC_PLAN||id==IDC_WEEK){
        int mid=(rect.top+rect.bottom)/2;
        RECT divider={rect.left+D(3),mid-D(8),rect.left+D(3)+1,mid+D(8)};
        SetDCBrushColor(draw->hDC,BorderColor());
        FillRect(draw->hDC,&divider,GetStockObject(DC_BRUSH));
        DrawControlIcon(draw->hDC,id,rect.left+D(18),mid,AccentColor());
        if(rect.right-rect.left>D(32)){
            rect.left+=D(29);
            SelectObject(draw->hDC,g_font);SetTextColor(draw->hDC,AccentColor());
            DrawTextW(draw->hDC,text,-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }
    } else if (id == IDC_COMMENTS || id == IDC_THEME || id == IDC_REFRESH || id == IDC_SETTINGS || id == IDC_CLEAR_SEARCH) {
        DrawControlIcon(draw->hDC,id,(rect.left+rect.right)/2,(rect.top+rect.bottom)/2,foreground);
        if(id==IDC_SETTINGS&&g_update_available){
            HBRUSH dot=CreateSolidBrush(AccentColor());
            HGDIOBJ old_brush=SelectObject(draw->hDC,dot),old_pen=SelectObject(draw->hDC,GetStockObject(NULL_PEN));
            Ellipse(draw->hDC,rect.right-D(11),rect.top+D(4),rect.right-D(4),rect.top+D(11));
            SelectObject(draw->hDC,old_pen);SelectObject(draw->hDC,old_brush);DeleteObject(dot);
        }
    } else if(id==IDC_TIMER){
        DrawTimerCaption(draw->hDC,rect,foreground);
    } else if(tab){
        DrawTabCaption(draw->hDC,rect,text,id-IDC_TAB_ALL);
    } else {
        UINT alignment = text_only ? DT_LEFT : DT_CENTER;
        DrawTextW(draw->hDC, text, -1, &rect, alignment | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    SelectObject(draw->hDC, old_font);

    if (selected_tab) {
        HBRUSH accent = CreateSolidBrush(AccentColor());
        RECT underline = { rect.left + D(7), rect.bottom - D(2), rect.right - D(7), rect.bottom };
        FillRect(draw->hDC, &underline, accent);
        DeleteObject(accent);
    }

}

static RECT UpdatedTextRect(RECT rect)
{
    rect.right=max(rect.left,rect.right-D(3));
    return rect;
}

static void DrawUpdatedLabel(const DRAWITEMSTRUCT *draw)
{
    RECT bounds=draw->rcItem,rect=UpdatedTextRect(bounds);
    FillRect(draw->hDC,&bounds,g_window_brush);
    SetBkMode(draw->hDC,TRANSPARENT);
    BOOL warning=g_jira_stale&&!g_jira_busy&&g_initial_view!=INITIAL_SIGNED_OUT&&g_initial_view!=INITIAL_WAIT&&
        !g_bookmarks.showing&&!g_bookmarks.editing&&!BookmarkNoticeVisible();
    SetTextColor(draw->hDC,warning?(g_dark?RGB(255,195,104):RGB(151,76,0)):MutedColor());
    HGDIOBJ old_font=SelectObject(draw->hDC,g_small_font);
    wchar_t text[128];GetWindowTextW(draw->hwndItem,text,128);
    DrawTextW(draw->hDC,text,-1,&rect,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(draw->hDC,old_font);
}

static LRESULT CALLBACK ButtonProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    (void)id; (void)data;
    if(GetDlgCtrlID(window)==IDC_TIMER&&(message==WM_RBUTTONUP||message==WM_CONTEXTMENU)){
        if(message==WM_RBUTTONUP||((DWORD)lp==MAXDWORD))ShowTimerMenu();
        return 0;
    }
    if(message==WM_LBUTTONDBLCLK){
        int control=GetDlgCtrlID(window);
        if(control>=IDC_TAB_ALL&&control<=IDC_TAB_DONE){
            SendMessageW(GetParent(window),WM_COMMAND,MAKEWPARAM(control,BN_DOUBLECLICKED),(LPARAM)window);
            return 0;
        }
    }
    if(message==WM_LBUTTONDOWN){g_keyboard_button=NULL;InvalidateRect(window,NULL,FALSE);}
    else if(message==WM_KEYDOWN || (message==WM_SETFOCUS && (GetKeyState(VK_TAB)&0x8000))){g_keyboard_button=window;InvalidateRect(window,NULL,FALSE);}
    else if(message==WM_KILLFOCUS){if(g_keyboard_button==window)g_keyboard_button=NULL;InvalidateRect(window,NULL,FALSE);}
    if(message==WM_MOUSEMOVE && g_hover_button!=window){
        HWND previous=g_hover_button; g_hover_button=window;
        if(previous) InvalidateRect(previous,NULL,FALSE);
        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,window,0}; TrackMouseEvent(&track);
        InvalidateRect(window,NULL,FALSE);
    } else if(message==WM_MOUSELEAVE){
        if(g_hover_button==window) g_hover_button=NULL;
        InvalidateRect(window,NULL,FALSE);
    } else if(message==WM_SETCURSOR){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
    return DefSubclassProc(window,message,wp,lp);
}

static void StatusColors(TaskStatus status, COLORREF *background, COLORREF *foreground)
{
    if (g_status_categories[status]==1) {
        *background = RGB(255, 240, 201);
        *foreground = RGB(118, 83, 0);
    } else if (IsDoneStatus(status)) {
        *background = g_dark ? RGB(31, 82, 56) : RGB(221, 242, 227);
        *foreground = g_dark ? RGB(212, 246, 221) : RGB(23, 102, 59);
    } else {
        *background = g_dark ? RGB(33, 74, 115) : RGB(207, 231, 255);
        *foreground = g_dark ? RGB(220, 238, 255) : RGB(22, 74, 120);
    }
}

static COLORREF StatusBackground(int status,BOOL hovered,BOOL pressed)
{
    COLORREF background,foreground;StatusColors((TaskStatus)status,&background,&foreground);
    (void)foreground;
    if(pressed){
        if(g_status_categories[status]==1)return g_dark?RGB(112,78,18):RGB(246,205,118);
        if(IsDoneStatus(status))return g_dark?RGB(48,118,80):RGB(177,222,190);
        return g_dark?RGB(46,103,155):RGB(151,202,253);
    }
    if(hovered){
        if(g_status_categories[status]==1)return RGB(255,228,167);
        if(IsDoneStatus(status))return g_dark?RGB(40,104,70):RGB(196,232,206);
        return g_dark?RGB(40,90,136):RGB(183,219,255);
    }
    return background;
}

static RECT StatusPressedPillRect(RECT pill,BOOL pressed)
{
    if(pressed)OffsetRect(&pill,0,D(1));
    return pill;
}

static void DrawHourglassGlyph(HDC dc,int cx,int cy,int frame,COLORREF color)
{
    int rx=D(4),ry=D(5);HPEN pen=CreatePen(PS_SOLID,max(1,D(1)),color);HGDIOBJ old_pen=SelectObject(dc,pen);
    MoveToEx(dc,cx-rx,cy-ry,NULL);LineTo(dc,cx+rx+1,cy-ry);
    MoveToEx(dc,cx-rx,cy+ry,NULL);LineTo(dc,cx+rx+1,cy+ry);
    MoveToEx(dc,cx-rx,cy-ry,NULL);LineTo(dc,cx,cy);LineTo(dc,cx+rx,cy+ry);
    MoveToEx(dc,cx+rx,cy-ry,NULL);LineTo(dc,cx,cy);LineTo(dc,cx-rx,cy+ry);
    HBRUSH sand=CreateSolidBrush(color);HGDIOBJ old_brush=SelectObject(dc,sand);
    POINT grains[3];
    if(frame==0){grains[0]=(POINT){cx-D(3),cy-ry+D(2)};grains[1]=(POINT){cx+D(3),cy-ry+D(2)};grains[2]=(POINT){cx,cy-D(1)};}
    else {grains[0]=(POINT){cx-D(3),cy+ry-D(2)};grains[1]=(POINT){cx+D(3),cy+ry-D(2)};grains[2]=(POINT){cx,cy+D(1)};}
    Polygon(dc,grains,3);SelectObject(dc,old_brush);DeleteObject(sand);SelectObject(dc,old_pen);DeleteObject(pen);
}

static BOOL StatusMarkRectForRow(int row,RECT *rect)
{
    int task=TaskIndexAtRow(row);if(task<0||task>=g_task_count||!StatusMarkForTask(&g_tasks[task]))return FALSE;
    RECT cell;if(!ListView_GetSubItemRect(g_list,row,STATUS_COLUMN,LVIR_BOUNDS,&cell))return FALSE;
    int center=(cell.top+cell.bottom)/2;*rect=(RECT){cell.left,center-D(12),cell.left+D(14),center+D(12)};return TRUE;
}
static int StatusMarkAtPoint(POINT point)
{
    LVHITTESTINFO hit={0};hit.pt=point;int row=ListView_SubItemHitTest(g_list,&hit);RECT rect;
    return row>=0&&StatusMarkRectForRow(row,&rect)&&PtInRect(&rect,point)?TaskIndexAtRow(row):-1;
}
static int StatusPillLeading(BOOL active){return D(active?22:11);}
static int StatusPillTrailing(void){return D(17);}

static BOOL StatusPillRectForRow(int row,RECT *pill)
{
    if(!pill||row<0)return FALSE;
    LVITEMW item={0};item.mask=LVIF_PARAM;item.iItem=row;
    if(!ListView_GetItem(g_list,&item)||item.lParam<0||item.lParam>=g_task_count)return FALSE;
    RECT cell;if(!ListView_GetSubItemRect(g_list,row,STATUS_COLUMN,LVIR_BOUNDS,&cell))return FALSE;
    TaskItem *task=&g_tasks[item.lParam];
    HDC dc=GetDC(g_list);if(!dc)return FALSE;
    BOOL active=TaskHasActiveAccent(task);
    HGDIOBJ old_font=SelectObject(dc,active?g_bold_font:g_font);
    const wchar_t *label=TaskStatusDisplayText(task);
    SIZE size={0};GetTextExtentPoint32W(dc,label,(int)wcslen(label),&size);
    SelectObject(dc,old_font);ReleaseDC(g_list,dc);
    int gutter=D(14),available=cell.right-cell.left-gutter;
    int width=min(size.cx+StatusPillLeading(active)+StatusPillTrailing(),available-D(4));
    *pill=cell;
    pill->left=cell.left+gutter+(available-width)/2;
    pill->right=pill->left+width;
    pill->top=cell.top+(cell.bottom-cell.top-D(24))/2;
    pill->bottom=pill->top+D(24);
    return TRUE;
}

static int StatusTaskAtPoint(POINT point)
{
    LVHITTESTINFO hit={0};hit.pt=point;
    int row=ListView_SubItemHitTest(g_list,&hit);
    if(row<0||hit.iSubItem!=STATUS_COLUMN)return -1;
    RECT pill;if(!StatusPillRectForRow(row,&pill)||!PtInRect(&pill,point))return -1;
    LVITEMW item={0};item.mask=LVIF_PARAM;item.iItem=row;
    return ListView_GetItem(g_list,&item)?(int)item.lParam:-1;
}

#include "native_task_folder.h"

static unsigned TaskQuickMarkVisibility(int row,const TaskItem *task)
{
    if(g_bookmarks.editing||(!g_bookmark_ready&&!g_pin_ready))return 0;
    BOOL selected=(ListView_GetItemState(g_list,row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
    unsigned preview=g_task_drag.active&&g_task_drag.sweeping&&row>=g_task_drag.first&&row<=g_task_drag.last?
        (g_task_drag.mode==TASK_MARK_BOOKMARKS?1u:g_task_drag.mode==TASK_MARK_PINNED?2u:0u):0u;
    return preview|(g_bookmark_ready&&(selected||NativeBookmarksContains(&g_bookmarks,task->key))?1u:0u)|
        (g_pin_ready&&(selected||NativeBookmarksContains(&g_pinned,task->key))?2u:0u);
}

static BOOL QuickMarkDrawValue(int row,NativeTaskMarkStore store,const NativeBookmarks *model,const wchar_t *key)
{
    if(g_task_drag.active&&g_task_drag.sweeping&&g_task_drag.mode==store&&row>=g_task_drag.first&&row<=g_task_drag.last)
        return g_task_drag.mark_value;
    return NativeBookmarksContains(model,key);
}

static void DrawTaskPin(HDC dc,RECT rect,BOOL pinned,COLORREF color)
{
    int x=(rect.left+rect.right)/2,y=(rect.top+rect.bottom)/2;
    HPEN pen=CreatePen(PS_SOLID,max(1,D(1)),color);
    HBRUSH fill=pinned?CreateSolidBrush(color):NULL;
    HGDIOBJ old_pen=SelectObject(dc,pen),old_fill=SelectObject(dc,fill?fill:GetStockObject(HOLLOW_BRUSH));
    POINT body[]={{x-D(4),y-D(6)},{x+D(4),y-D(6)},{x+D(2),y-D(4)},
        {x+D(2),y-D(1)},{x+D(5),y+D(2)},{x-D(5),y+D(2)},{x-D(2),y-D(1)},{x-D(2),y-D(4)}};
    Polygon(dc,body,_countof(body));MoveToEx(dc,x,y+D(2),NULL);LineTo(dc,x,y+D(7));
    SelectObject(dc,old_fill);SelectObject(dc,old_pen);if(fill)DeleteObject(fill);DeleteObject(pen);
}

typedef struct {
    RECT note,comment,folder,new_badge,favorite,pin;
    BOOL has_note,has_comment,has_folder,has_new;
    unsigned quick_marks;
    int text_right,title_end;
} NameIndicatorLayout;

enum { FOLDER_ACTION_WIDTH=23, FOLDER_ACTION_HEIGHT=18, FOLDER_CHOICE_WIDTH=24, FOLDER_CHOICE_HEIGHT=20 };

static BOOL MeasureNameIndicators(int row,unsigned columns,NameIndicatorLayout *layout)
{
    if(!layout)return FALSE;
    ZeroMemory(layout,sizeof(*layout));
    int task_index=TaskIndexAtRow(row);
    if(task_index<0||task_index>=g_task_count)return FALSE;
    RECT cell;if(!ListView_GetSubItemRect(g_list,row,2,LVIR_BOUNDS,&cell))return FALSE;
    TaskItem *task=&g_tasks[task_index];
    layout->has_note=task->local_note&&task->local_note[0]&&cell.right-cell.left>=D(55);
    layout->has_comment=task->latest_comment_id&&task->latest_comment_id[0]&&cell.right-cell.left>=D(55);
    BOOL linked=TaskFolderPath(task)!=NULL;
    layout->has_folder=linked||task->folder_ambiguous;
    layout->has_new=TaskNewActivity(task)&&cell.right-cell.left>=D(105);
    int note_width=layout->has_note?D(16):0,comment_width=layout->has_comment?D(16):0;
    int new_width=layout->has_new?D(g_russian?48:40):0;
    int folder_width=linked?D(16):task->folder_ambiguous?D(FOLDER_CHOICE_WIDTH):0;
    int count=layout->has_note+layout->has_comment+layout->has_folder+layout->has_new;
    int cluster_width=note_width+comment_width+folder_width+new_width+max(0,count-1)*D(5);
    int text_left=cell.left+D(7),usable=max(0,cell.right-D(5)-text_left);
    unsigned marks=TaskQuickMarkVisibility(row,task);
    if(!columns)columns=marks;
    int mark_width=D(20),marks_width=marks?(((columns&1)!=0)+((columns&2)!=0))*mark_width:0;
    /* All folder states precede comments, notes and marks. Reserve the hover
       action's slot when other controls need to stay put. */
    BOOL add_folder=!layout->has_folder&&TaskFolderCanLink(task->key)&&
        (row==g_hover_row||count||marks)&&usable-cluster_width-marks_width>=D(FOLDER_ACTION_WIDTH+36);
    if(add_folder){
        folder_width=D(FOLDER_ACTION_WIDTH);
        cluster_width+=folder_width+(count?D(5):0);
        count++;
        layout->has_folder=row==g_hover_row;
    }
    if(layout->has_new&&usable-cluster_width-marks_width-D(marks?11:6)<D(20)){
        layout->has_new=FALSE;new_width=0;count--;
        cluster_width=note_width+comment_width+folder_width+max(0,count-1)*D(5);
    }
    if(usable-cluster_width-marks_width-D(11)<D(18)){marks=0;marks_width=0;}
    if(layout->has_folder&&usable-cluster_width-D(6)<D(18)){
        layout->has_folder=FALSE;folder_width=0;count--;
        cluster_width=note_width+comment_width+new_width+max(0,count-1)*D(5);
    }
    layout->quick_marks=marks;
    int width=cluster_width+marks_width+(count&&marks?D(5):0);
    HDC dc=GetDC(g_list);if(!dc)return FALSE;
    HGDIOBJ old_font=SelectObject(dc,TaskTitleFont(task));
    SIZE title_size={0};GetTextExtentPoint32W(dc,task->summary,(int)wcslen(task->summary),&title_size);
    SelectObject(dc,old_font);ReleaseDC(g_list,dc);
    if(task->folder_ambiguous&&layout->has_folder){
        /* Reserve both hover marks so their appearance cannot replace the button. */
        int button=D(g_russian?112:102),extra=button-folder_width;
        if(title_size.cx+D(6)+cluster_width+extra+D(5)+2*mark_width<=usable){
            folder_width=button;width+=extra;cluster_width+=extra;
        }
    }
    int max_title=max(0,usable-(width?width+D(6):0));
    int shown_title=min(title_size.cx,max_title);
    layout->title_end=text_left+shown_title;
    int x=text_left+shown_title+(count?D(6):0);
    layout->text_right=width?layout->title_end+D(1):cell.right-D(5);
    int mark_x=layout->title_end+D(6)+cluster_width+(count?D(5):0);
    if(marks&1)layout->favorite=(RECT){mark_x,cell.top,mark_x+mark_width,cell.bottom-1};
    if(marks&2){
        if(columns&1)mark_x+=mark_width;
        layout->pin=(RECT){mark_x,cell.top,mark_x+mark_width,cell.bottom-1};
    }
    int icon_size=D(16),icon_top=cell.top+(cell.bottom-cell.top-icon_size)/2;
    int folder_height=linked?icon_size:D(task->folder_ambiguous&&folder_width==D(FOLDER_CHOICE_WIDTH)?
        FOLDER_CHOICE_HEIGHT:FOLDER_ACTION_HEIGHT);
    int folder_top=cell.top+(cell.bottom-cell.top-folder_height)/2;
    if(layout->has_new){
        layout->new_badge=(RECT){x,cell.top+D(8),x+new_width,cell.bottom-D(8)};
        x+=new_width+D(5);
    }
    if(folder_width){
        if(layout->has_folder)
            layout->folder=(RECT){x,folder_top,x+folder_width,folder_top+folder_height};
        else if(!layout->has_new){
            /* Let a long title use the empty slot until the action appears. */
            layout->title_end=text_left+min(title_size.cx,max_title+folder_width+D(5));
            layout->text_right=layout->title_end+D(1);
        }
        x+=folder_width+D(5);
    }
    if(layout->has_comment){
        layout->comment=(RECT){x,icon_top,x+icon_size,icon_top+icon_size};
        x+=icon_size+D(5);
    }
    if(layout->has_note)layout->note=(RECT){x,icon_top,x+icon_size,icon_top+icon_size};
    return TRUE;
}

static int TaskMarkColumnStart(const NameIndicatorLayout *layout,unsigned columns)
{
    return layout->quick_marks&1?layout->favorite.left:layout->pin.left-(columns&1?D(20):0);
}

static void MeasureTaskMarkColumns(void)
{
    int first=max(0,ListView_GetTopIndex(g_list));
    int last=min(ListView_GetItemCount(g_list),first+max(1,ListView_GetCountPerPage(g_list)+1));
    int width=ListView_GetColumnWidth(g_list,2);
    if(g_task_mark_columns.valid&&g_task_mark_columns.first==first&&g_task_mark_columns.last==last&&
        g_task_mark_columns.width==width)return;
    g_task_mark_columns.valid=TRUE;g_task_mark_columns.first=first;
    g_task_mark_columns.last=last;g_task_mark_columns.width=width;
    g_task_mark_columns.columns=0;g_task_mark_columns.left=0;
    for(int row=first;row<last;row++){
        int index=TaskIndexAtRow(row);
        if(index>=0&&index<g_task_count)g_task_mark_columns.columns|=TaskQuickMarkVisibility(row,&g_tasks[index]);
    }
    if(!g_task_mark_columns.columns)return;
    for(int row=first;row<last;row++){
        int index=TaskIndexAtRow(row);
        if(index<0||index>=g_task_count||!TaskQuickMarkVisibility(row,&g_tasks[index]))continue;
        NameIndicatorLayout layout;
        if(MeasureNameIndicators(row,g_task_mark_columns.columns,&layout)&&layout.quick_marks)
            g_task_mark_columns.left=max(g_task_mark_columns.left,TaskMarkColumnStart(&layout,g_task_mark_columns.columns));
    }
}

static BOOL NameIndicatorsForRow(int row,NameIndicatorLayout *layout)
{
    int index=TaskIndexAtRow(row);
    if(index<0||index>=g_task_count||!TaskQuickMarkVisibility(row,&g_tasks[index]))
        return MeasureNameIndicators(row,0,layout);
    MeasureTaskMarkColumns();
    unsigned columns=g_task_mark_columns.columns|TaskQuickMarkVisibility(row,&g_tasks[index]);
    if(!MeasureNameIndicators(row,columns,layout))return FALSE;
    if(layout->quick_marks&&row>=g_task_mark_columns.first&&row<g_task_mark_columns.last){
        int shift=max(0,g_task_mark_columns.left-TaskMarkColumnStart(layout,columns));
        if(layout->quick_marks&1)OffsetRect(&layout->favorite,shift,0);
        if(layout->quick_marks&2)OffsetRect(&layout->pin,shift,0);
    }
    return TRUE;
}

static int TaskQuickMarkAtPoint(POINT point,int *target_row)
{
    LVHITTESTINFO hit={.pt=point};int row=ListView_SubItemHitTest(g_list,&hit);
    NameIndicatorLayout layout;
    if(row<0||hit.iSubItem!=2||!NameIndicatorsForRow(row,&layout)||!layout.quick_marks)return -1;
    *target_row=row;
    if(PtInRect(&layout.favorite,point))return TASK_MARK_BOOKMARKS;
    if(PtInRect(&layout.pin,point))return TASK_MARK_PINNED;
    return -1;
}

static int TaskFolderAtPoint(POINT point)
{
    LVHITTESTINFO hit={.pt=point};int row=ListView_SubItemHitTest(g_list,&hit);
    if(row<0||hit.iSubItem!=2)return -1;
    int index=TaskIndexAtRow(row);
    if(index<0||index>=g_task_count)return -1;
    NameIndicatorLayout layout;
    return NameIndicatorsForRow(row,&layout)&&layout.has_folder&&PtInRect(&layout.folder,point)?index:-1;
}

static BOOL NoteIndicatorRectForRow(int row,RECT *indicator)
{
    NameIndicatorLayout layout;
    if(!indicator||!NameIndicatorsForRow(row,&layout)||!layout.has_note)return FALSE;
    *indicator=layout.note;return TRUE;
}

static BOOL CommentIndicatorRectForRow(int row,RECT *indicator)
{
    NameIndicatorLayout layout;
    if(!indicator||!NameIndicatorsForRow(row,&layout)||!layout.has_comment)return FALSE;
    *indicator=layout.comment;return TRUE;
}

static BOOL NewIndicatorRectForRow(int row,RECT *indicator)
{
    NameIndicatorLayout layout;
    if(!indicator||!NameIndicatorsForRow(row,&layout)||!layout.has_new)return FALSE;
    *indicator=layout.new_badge;return TRUE;
}

static BOOL PopoverFallbackAnchorForRow(int row,RECT *anchor)
{
    NameIndicatorLayout layout;RECT cell;
    if(!anchor||!NameIndicatorsForRow(row,&layout)||
       !ListView_GetSubItemRect(g_list,row,2,LVIR_BOUNDS,&cell))return FALSE;
    int size=D(16),x=min(layout.title_end+D(5),cell.right-size-D(4));
    x=max(cell.left+D(5),x);
    int y=cell.top+(cell.bottom-cell.top-size)/2;
    *anchor=(RECT){x,y,x+size,y+size};return TRUE;
}

static BOOL FindTaskFolderNoticeAnchor(int task,RECT *anchor)
{
    LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=task};
    int row=ListView_FindItem(g_list,-1,&find);
    NameIndicatorLayout layout;
    if(row<0||!NameIndicatorsForRow(row,&layout))return FALSE;
    if(layout.has_folder)*anchor=layout.folder;
    else if(!PopoverFallbackAnchorForRow(row,anchor))return FALSE;
    RECT visible,header;
    GetClientRect(g_list,&visible);
    if(GetWindowRect(ListView_GetHeader(g_list),&header)){
        MapWindowPoints(NULL,g_list,(POINT*)&header,2);
        visible.top=header.bottom;
    }
    RECT clipped;
    if(!IntersectRect(&clipped,anchor,&visible))return FALSE;
    *anchor=clipped;
    MapWindowPoints(g_list,g_window,(POINT*)anchor,2);
    return TRUE;
}

static BOOL TaskPopoverAnchorForRow(int row,int kind,RECT *anchor)
{
    if(kind==1)return CommentIndicatorRectForRow(row,anchor)||PopoverFallbackAnchorForRow(row,anchor);
    NameIndicatorLayout layout;
    if(!anchor||!NameIndicatorsForRow(row,&layout))return FALSE;
    if(layout.has_note){*anchor=layout.note;return TRUE;}
    RECT cell;
    if(!ListView_GetSubItemRect(g_list,row,2,LVIR_BOUNDS,&cell)||cell.right<=cell.left)return FALSE;
    int title_end=min(layout.title_end,cell.right-1);
    *anchor=(RECT){title_end,cell.top,min(title_end+D(4),cell.right),cell.bottom-1};
    return TRUE;
}

static void MarkTaskSeen(int task_index)
{
    if(task_index<0||task_index>=g_task_count||!g_tasks[task_index].is_new)return;
    if(!NativeNewTaskMarkSeen(g_settings_path,g_snapshot.account,g_tasks[task_index].key))return;
    g_tasks[task_index].is_new=FALSE;
    UpdateTabLabels();
    InvalidateRect(g_list,NULL,FALSE);InvalidateRect(g_tab_reported,NULL,FALSE);InvalidateRect(g_tab_assigned,NULL,FALSE);UpdateTooltips();
}

static void MarkCommentSeen(int task_index)
{
    if(task_index<0||task_index>=g_task_count||!g_tasks[task_index].unread_comment)return;
    if(!NativeCommentMarkSeen(g_settings_path,g_snapshot.account,g_tasks[task_index].key,g_tasks[task_index].latest_comment_id))return;
    g_tasks[task_index].unread_comment=FALSE;g_tasks[task_index].comment_pulse_started=0;
    UpdateTabLabels();
    InvalidateRect(g_list,NULL,FALSE);InvalidateRect(g_tab_reported,NULL,FALSE);InvalidateRect(g_tab_assigned,NULL,FALSE);UpdateTooltips();
}

static int NoteIndicatorTaskAtPoint(POINT point)
{
    LVHITTESTINFO hit={0};hit.pt=point;int row=ListView_SubItemHitTest(g_list,&hit);
    RECT indicator;if(row<0||hit.iSubItem!=2||!NoteIndicatorRectForRow(row,&indicator))return -1;
    InflateRect(&indicator,D(2),D(2));if(!PtInRect(&indicator,point))return -1;
    return TaskIndexAtRow(row);
}

static int CommentIndicatorTaskAtPoint(POINT point)
{
    LVHITTESTINFO hit={0};hit.pt=point;int row=ListView_SubItemHitTest(g_list,&hit);
    RECT indicator;if(row<0||hit.iSubItem!=2||!CommentIndicatorRectForRow(row,&indicator))return -1;
    InflateRect(&indicator,D(2),D(2));if(!PtInRect(&indicator,point))return -1;
    return TaskIndexAtRow(row);
}

static TaskRowAction TaskRowActionAtPoint(POINT point,int *task)
{
    LVHITTESTINFO hit={.pt=point};
    *task=TaskIndexAtRow(ListView_SubItemHitTest(g_list,&hit));
    if(*task<0||*task>=g_task_count)return TASK_ROW_ACTION_NONE;
    if(hit.iSubItem==1)return TASK_ROW_ACTION_JIRA_LINK;
    if(hit.iSubItem==2){
        if(TaskFolderAtPoint(point)>=0)return TASK_ROW_ACTION_FOLDER;
        if(CommentIndicatorTaskAtPoint(point)>=0)return TASK_ROW_ACTION_COMMENT;
        if(NoteIndicatorTaskAtPoint(point)>=0)return TASK_ROW_ACTION_NOTE;
    }
    if(hit.iSubItem==STATUS_COLUMN){
        if(StatusMarkAtPoint(point)>=0)return TASK_ROW_ACTION_STATUS_NOTICE;
        if(StatusTaskAtPoint(point)>=0)return TASK_ROW_ACTION_STATUS_MENU;
    }
    return TASK_ROW_ACTION_NONE;
}

static BOOL TaskNoteInfoTip(int row,wchar_t *text,size_t capacity)
{
    if(!text||capacity<1)return FALSE;text[0]=0;int task_index=TaskIndexAtRow(row);
    if(task_index<0||task_index>=g_task_count)return FALSE;TaskItem *task=&g_tasks[task_index];
    if(!task->local_note||!task->local_note[0]){
        wcscpy_s(text,capacity,g_russian?L"Добавить локальную заметку":L"Add local note");return TRUE;
    }
    wcscpy_s(text,capacity,g_russian?L"Заметка: ":L"Note: ");
    wcsncat_s(text,capacity,task->local_note,_TRUNCATE);return TRUE;
}

static COLORREF IndicatorFillColor(BOOL pressed)
{
    return pressed?(g_dark?RGB(39,125,204):RGB(4,91,172)):AccentColor();
}

static COLORREF IndicatorHoverFillColor(void)
{
    return g_dark?RGB(47,74,101):RGB(215,235,253);
}

static COLORREF IndicatorHoveredActiveColor(void)
{
    return g_dark?RGB(106,187,255):RGB(43,143,230);
}

static void PaperIndicatorColors(BOOL hovered,BOOL filled,BOOL pressed,COLORREF *ink,COLORREF *paper)
{
    *ink=filled?IndicatorFillColor(pressed):hovered?AccentColor():(g_dark?RGB(126,187,242):RGB(34,119,196));
    *paper=filled?*ink:hovered?IndicatorHoverFillColor():(g_dark?RGB(39,56,72):RGB(232,244,255));
}

static void DrawNoteIndicator(HDC dc,RECT rect,BOOL hovered,BOOL pressed,BOOL has_content,BOOL open)
{
    (void)has_content;
    BOOL filled=pressed||open;
    COLORREF ink,paper;PaperIndicatorColors(hovered,filled,pressed,&ink,&paper);
    HPEN pen=CreatePen(PS_SOLID,1,ink);HBRUSH fill=CreateSolidBrush(paper);
    HGDIOBJ old_pen=SelectObject(dc,pen),old_brush=SelectObject(dc,fill);
    POINT page[]={{rect.left+D(2),rect.top+D(1)},{rect.right-D(5),rect.top+D(1)},
        {rect.right-D(1),rect.top+D(5)},{rect.right-D(1),rect.bottom-D(2)},
        {rect.left+D(2),rect.bottom-D(2)}};
    Polygon(dc,page,5);
    HPEN detail=CreatePen(PS_SOLID,1,filled?RGB(255,255,255):ink);
    SelectObject(dc,detail);
    MoveToEx(dc,rect.right-D(5),rect.top+D(2),NULL);
    LineTo(dc,rect.right-D(5),rect.top+D(5));LineTo(dc,rect.right-D(2),rect.top+D(5));
    MoveToEx(dc,rect.left+D(5),rect.top+D(8),NULL);LineTo(dc,rect.right-D(4),rect.top+D(8));
    MoveToEx(dc,rect.left+D(5),rect.top+D(11),NULL);LineTo(dc,rect.right-D(4),rect.top+D(11));
    SelectObject(dc,old_brush);SelectObject(dc,old_pen);
    DeleteObject(detail);DeleteObject(fill);DeleteObject(pen);
}

static void DrawTaskFolderIcon(HDC dc,RECT rect,RECT row,BOOL hovered,BOOL pressed,BOOL unavailable,double phase)
{
    COLORREF ink,paper;PaperIndicatorColors(hovered,pressed,pressed,&ink,&paper);
    double opening=0.0,lift=0.0;
    if(unavailable){
        TaskFolderWarningColors(&ink,&paper);
        if(hovered||pressed)paper=ProgressBlend(paper,ink,pressed?0.24:0.12);
    }else if(phase<1.0){
        double travel=min(1.0,min(phase/0.24,(1.0-phase)/0.38));
        opening=travel*travel*(3.0-2.0*travel);
        double airtime=min(1.0,phase/0.84);
        lift=4.0*airtime*(1.0-airtime);
    }
    const int stretch=(int)(D(2)*lift+0.5);
    const int x=rect.left+D(1)-stretch,y=rect.top+D(3)-(int)(D(6)*lift+0.5);
    const int right=x+D(13)+stretch*2,bottom=y+D(10)+stretch;
    POINT outline[]={{x,y},{x+D(5),y},{x+D(7),y+D(2)},{right,y+D(2)},
        {right,bottom},{x,bottom}};
    HPEN pen=CreatePen(PS_SOLID,max(1,D(1)),ink);HBRUSH fill=CreateSolidBrush(paper);
    int saved=lift>0.0?SaveDC(dc):0;
    if(saved)IntersectClipRect(dc,row.left,row.top,row.right,row.bottom-1);
    HGDIOBJ old_pen=SelectObject(dc,pen),old_brush=SelectObject(dc,fill);
    int flap=(int)(D(4)*opening+0.5);
    if(flap){
        HBRUSH interior=CreateSolidBrush(ProgressBlend(paper,ink,0.28));
        SelectObject(dc,interior);
        Polygon(dc,outline,_countof(outline));
        SelectObject(dc,fill);DeleteObject(interior);
        POINT front[]={{x,bottom},{x+D(2),y+D(3)+flap},{right+D(2),y+D(3)+flap},{right,bottom}};
        Polygon(dc,front,_countof(front));
    }else{
        Polygon(dc,outline,_countof(outline));
    }
    if(saved)RestoreDC(dc,saved);
    else {SelectObject(dc,old_brush);SelectObject(dc,old_pen);}
    DeleteObject(fill);DeleteObject(pen);
}

static void DrawFolderChoice(HDC dc,RECT rect,BOOL hovered,BOOL pressed,BOOL multiple,COLORREF row_color)
{
    int saved=SaveDC(dc);
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SelectObject(dc,GetStockObject(NULL_PEN));
    SetBkMode(dc,TRANSPARENT);
    if(rect.right-rect.left>D(FOLDER_CHOICE_WIDTH)){
        COLORREF ink=g_dark?RGB(255,209,127):RGB(128,75,0);
        COLORREF fill=g_dark?RGB(79,58,27):RGB(255,231,173);
        if(hovered||pressed)fill=ProgressBlend(fill,ink,pressed?0.27:0.14);
        SetDCBrushColor(dc,fill);
        RoundRect(dc,rect.left,rect.top,rect.right,rect.bottom,D(18),D(18));
        SelectObject(dc,g_small_font);SetTextColor(dc,ink);
        DrawTextW(dc,g_russian?L"Выбрать папку":L"Choose folder",-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    }else{
        /* Use the linked folder silhouette and knock out a narrow gap around its badge. */
        RECT folder=rect;folder.top+=(rect.bottom-rect.top-D(16))/2;
        DrawTaskFolderIcon(dc,folder,rect,hovered,pressed,FALSE,1.0);
        int r=D(multiple?7:6),x=rect.right-r,y=rect.top+r,gap=max(1,D(1));
        COLORREF badge=multiple?(g_dark?RGB(255,197,92):RGB(166,93,0)):(g_dark?RGB(123,195,255):RGB(21,112,198));
        COLORREF ink=g_dark?RGB(24,30,36):RGB(255,255,255);
        if(hovered||pressed)badge=ProgressBlend(badge,g_dark?RGB(255,255,255):RGB(0,0,0),pressed?0.32:0.15);
        SetDCBrushColor(dc,row_color);
        Ellipse(dc,x-r-gap,y-r-gap,x+r+gap+1,y+r+gap+1);
        /* Blend just the two boundary pixels on each scanline, without reading the DC. */
        SetDCBrushColor(dc,badge);
        for(int i=-r;i<r;i++){
            double half=sqrt(r*r-(i+0.5)*(i+0.5));
            int span=(int)half;
            RECT strip={x-span,y+i,x+span,y+i+1};
            FillRect(dc,&strip,GetStockObject(DC_BRUSH));
            COLORREF edge=ProgressBlend(row_color,badge,half-span);
            SetPixelV(dc,strip.left-1,y+i,edge);
            SetPixelV(dc,strip.right,y+i,edge);
        }
        if(multiple){
            /* Centre the visible glyph, compensating for Segoe UI's baseline. */
            RECT label={x-r,y-r-D(1),x+r,y+r-D(1)};
            SelectObject(dc,g_bold_font);SetTextColor(dc,ink);
            DrawTextW(dc,L"?",1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_NOCLIP);
        }else{
            int arm=D(3),stroke=max(1,D(1));
            RECT horizontal={x-arm,y-stroke/2,x+arm+stroke%2,y-stroke/2+stroke};
            RECT vertical={x-stroke/2,y-arm,x-stroke/2+stroke,y+arm+stroke%2};
            SetDCBrushColor(dc,ink);
            FillRect(dc,&horizontal,GetStockObject(DC_BRUSH));
            FillRect(dc,&vertical,GetStockObject(DC_BRUSH));
        }
    }
    RestoreDC(dc,saved);
}

static BOOL CommentPulseActive(const TaskItem *task,ULONGLONG now)
{
    return TaskCommentActivity(task)&&task->comment_pulse_started&&now>=task->comment_pulse_started;
}

static BOOL CommentAnimationEnabled(void)
{
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    return enabled;
}

typedef struct CommentMotion { double angle,dx; } CommentMotion;
static CommentMotion GetCommentMotion(const TaskItem *task,ULONGLONG now)
{
    CommentMotion motion={0};
    if(!CommentPulseActive(task,now)||!CommentAnimationEnabled())return motion;
    unsigned phase=(unsigned)((now-task->comment_pulse_started)%6000ULL);
    if(phase>=960)return motion;
    double t=phase/960.0,wave=sin(t*4*3.141592653589793);
    motion.angle=wave*sin(t*3.141592653589793)*0.14;
    motion.dx=wave*D(1);
    return motion;
}

static void InvalidateCommentIndicator(RECT icon)
{
    InflateRect(&icon,D(4),D(4));
    InvalidateRect(g_list,&icon,FALSE);
}

static void UpdateCommentAttention(ULONGLONG now)
{
    BOOL visible=g_window&&g_list&&IsWindowVisible(g_window)&&!IsIconic(g_window)&&
        IsWindowVisible(g_list)&&CommentAnimationEnabled();
    if(!visible){
        if(g_comment_attention_animating){
            KillTimer(g_list,7);
            int first=max(0,ListView_GetTopIndex(g_list));
            int last=min(ListView_GetItemCount(g_list),first+ListView_GetCountPerPage(g_list)+1);
            for(int row=first;row<last;row++){
                RECT icon;if(CommentIndicatorRectForRow(row,&icon))InvalidateCommentIndicator(icon);
            }
        }
        g_comment_attention_visible=g_comment_attention_animating=FALSE;return;
    }
    BOOL resumed=!g_comment_attention_visible,active=FALSE;
    g_comment_attention_visible=TRUE;
    int first=max(0,ListView_GetTopIndex(g_list));
    int last=min(ListView_GetItemCount(g_list),first+ListView_GetCountPerPage(g_list)+1);
    RECT client;GetClientRect(g_list,&client);
    for(int row=first;row<last;row++){
        int index=TaskIndexAtRow(row);RECT icon,intersection;
        if(index<0||index>=g_task_count||!TaskCommentActivity(&g_tasks[index])||
           !CommentIndicatorRectForRow(row,&icon)||!IntersectRect(&intersection,&icon,&client)||
           PopoverOpenForTask(1,g_tasks[index].key))continue;
        TaskItem *task=&g_tasks[index];
        if(resumed||!task->comment_pulse_started||now<task->comment_pulse_started)task->comment_pulse_started=now;
        if(CommentPulseActive(task,now))active=TRUE;
    }
    /* Repaint only comment hit targets while visible and unread, and once on stopping. */
    if(active||g_comment_attention_animating)for(int row=first;row<last;row++){
        RECT icon;if(CommentIndicatorRectForRow(row,&icon))InvalidateCommentIndicator(icon);
    }
    if(active&&!g_comment_attention_animating)SetTimer(g_list,7,30,NULL);
    else if(!active&&g_comment_attention_animating)KillTimer(g_list,7);
    g_comment_attention_animating=active;
}

static void DrawCommentSilhouette(HDC dc,RECT rect)
{
    int bottom=rect.bottom-D(5);
    RoundRect(dc,rect.left,rect.top,rect.right,bottom,D(6),D(6));
    MoveToEx(dc,rect.left+D(4),bottom,NULL);
    LineTo(dc,rect.left+D(4),rect.bottom-D(1));
    LineTo(dc,rect.left+D(8),bottom);
}

static void DrawCommentIndicator(HDC dc,RECT rect,BOOL hovered,BOOL pressed,BOOL has_content,BOOL unread,BOOL open,
    const TaskItem *task,COLORREF row_background)
{
    (void)has_content;(void)row_background;
    BOOL filled=pressed||open;int motion_saved=0;
    CommentMotion motion=unread&&!filled?GetCommentMotion(task,GetTickCount64()):(CommentMotion){0};
    if(motion.angle!=0||motion.dx!=0){
        double cx=(rect.left+rect.right)/2.0,cy=(rect.top+rect.bottom)/2.0,c=cos(motion.angle),s=sin(motion.angle);
        XFORM transform={(FLOAT)c,(FLOAT)s,(FLOAT)-s,(FLOAT)c,
            (FLOAT)(cx-c*cx+s*cy+motion.dx),(FLOAT)(cy-s*cx-c*cy)};
        motion_saved=SaveDC(dc);
        if(motion_saved&&(!SetGraphicsMode(dc,GM_ADVANCED)||!ModifyWorldTransform(dc,&transform,MWT_LEFTMULTIPLY))){
            RestoreDC(dc,motion_saved);motion_saved=0;
        }
    }
    COLORREF ink=filled?IndicatorFillColor(pressed):unread||hovered?AccentColor():(g_dark?RGB(131,145,160):RGB(113,129,146));
    HBRUSH fill=filled?CreateSolidBrush(ink):hovered?CreateSolidBrush(IndicatorHoverFillColor()):
        unread?CreateSolidBrush(g_dark?RGB(32,58,82):RGB(229,241,255)):NULL;
    HPEN outline=CreatePen(PS_SOLID,unread&&!filled?max(1,D(1)):1,ink);
    HGDIOBJ old_fill=SelectObject(dc,fill?fill:GetStockObject(HOLLOW_BRUSH)),old_pen=SelectObject(dc,outline);
    DrawCommentSilhouette(dc,rect);
    if(fill){
        POINT foot[]={{rect.left+D(4),rect.bottom-D(5)},{rect.left+D(4),rect.bottom-D(1)},{rect.left+D(8),rect.bottom-D(5)}};
        Polygon(dc,foot,_countof(foot));
    }
    HPEN detail=CreatePen(PS_SOLID,1,filled?RGB(255,255,255):ink);SelectObject(dc,detail);
    MoveToEx(dc,rect.left+D(5),rect.top+D(5),NULL);LineTo(dc,rect.right-D(5),rect.top+D(5));
    MoveToEx(dc,rect.left+D(5),rect.top+D(8),NULL);LineTo(dc,rect.right-D(7),rect.top+D(8));
    SelectObject(dc,old_fill);SelectObject(dc,old_pen);
    if(fill)DeleteObject(fill);DeleteObject(outline);DeleteObject(detail);
    if(motion_saved)RestoreDC(dc,motion_saved);
}

#include "native_status_marks_ui.h"
static LRESULT DrawListCustom(NMLVCUSTOMDRAW *custom)
{
    if (custom->nmcd.dwDrawStage == CDDS_PREPAINT) {
        g_task_mark_columns.valid=FALSE;
        return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
    }
    if (custom->nmcd.dwDrawStage == CDDS_POSTPAINT) {
        /* The report theme paints column dividers even below the last item.
           Our custom table owns the empty background as well as the rows. */
        RECT empty, header;
        GetClientRect(g_list, &empty);
        GetWindowRect(ListView_GetHeader(g_list), &header);
        MapWindowPoints(NULL, g_list, (POINT *)&header, 2);
        empty.top = header.bottom;
        int count = ListView_GetItemCount(g_list);
        if (count) {
            RECT last;
            if (ListView_GetItemRect(g_list, count - 1, &last, LVIR_BOUNDS))
                empty.top = max(empty.top, last.bottom);
        }
        if (empty.top < empty.bottom) {
            HBRUSH background = CreateSolidBrush(PanelColor());
            FillRect(custom->nmcd.hdc, &empty, background);
            DeleteObject(background);
            if(!count){
                DrawInitialView(custom->nmcd.hdc,empty);
                if(g_reported_scope&&!InitialCountsUnknown()&&!CountForTab(g_tab)){
                    int middle=(empty.top+empty.bottom)/2;
                    RECT title={empty.left+D(10),middle-D(24),empty.right-D(10),middle};
                    const wchar_t *label=g_russian?
                        (g_tab==1?L"Текущих исходящих задач пока нет":g_tab==2?L"Завершённых исходящих задач пока нет":L"Исходящих задач пока нет"):
                        (g_tab==1?L"No current outgoing issues":g_tab==2?L"No completed outgoing issues":L"No outgoing issues yet");
                    int saved=SaveDC(custom->nmcd.hdc);
                    SetBkMode(custom->nmcd.hdc,TRANSPARENT);SetTextColor(custom->nmcd.hdc,MutedColor());
                    SelectObject(custom->nmcd.hdc,g_font);
                    DrawTextW(custom->nmcd.hdc,label,-1,&title,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
                    RECT hint={title.left,middle+D(2),title.right,middle+D(25)};
                    SelectObject(custom->nmcd.hdc,g_small_font);
                    DrawTextW(custom->nmcd.hdc,g_russian?L"ПКМ → Создать задачу":L"Right-click → Create issue",-1,&hint,
                        DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
                    RestoreDC(custom->nmcd.hdc,saved);
                }
            }
        }
        return CDRF_DODEFAULT;
    }
    if (custom->nmcd.dwDrawStage != CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;

    int row = (int)custom->nmcd.dwItemSpec;
    LVITEMW item = { 0 };
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(g_list, &item)) return CDRF_DODEFAULT;
    TaskItem *task = &g_tasks[item.lParam];
    CompletionFeedback *completion=CompletionFeedbackFor(task);BOOL completed=completion&&completion->success;
    BOOL switching=TaskIsPendingSwitch(task);
    BOOL awaiting_pause=TaskIsAwaitingPause(task),active=TaskHasActiveAccent(task);
    BOOL selected=(ListView_GetItemState(g_list,row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
    selected|=g_list_keyboard_focus&&GetFocus()==g_list&&
        (ListView_GetItemState(g_list,row,LVIS_FOCUSED)&LVIS_FOCUSED)!=0;
    COLORREF row_color = switching ? (g_dark?RGB(35,54,73):RGB(225,240,253)) : active ? ActiveColor() : selected ? (g_dark?RGB(42,49,60):RGB(235,241,247))
        : row==g_hover_row ? (g_dark?RGB(33,37,43):RGB(247,249,251)) : PanelColor();
    ULONGLONG progress_now=GetTickCount64();int progress_role=completed||switching?0:ProgressFeedbackRole(task,progress_now);
    double progress_phase=progress_role?ProgressFeedbackPhase(progress_now):0;
    if(progress_role>0)row_color=PanelColor();
    else if(progress_role<0)row_color=ProgressBlend(row_color,ActiveColor(),1-progress_phase);
    if(item.lParam==g_context_task){
        COLORREF tint=g_dark?RGB(64,101,145):RGB(153,197,239);double alpha=0.25;
        row_color=RGB((int)(GetRValue(row_color)*(1-alpha)+GetRValue(tint)*alpha),
            (int)(GetGValue(row_color)*(1-alpha)+GetGValue(tint)*alpha),
            (int)(GetBValue(row_color)*(1-alpha)+GetBValue(tint)*alpha));
    }
    if(item.lParam==g_flash_task){
        double alpha=FlashOpacity(GetTickCount64());
        COLORREF tint=g_dark?RGB(64,101,145):RGB(153,197,239);
        row_color=RGB((int)(GetRValue(row_color)*(1-alpha)+GetRValue(tint)*alpha),
            (int)(GetGValue(row_color)*(1-alpha)+GetGValue(tint)*alpha),
            (int)(GetBValue(row_color)*(1-alpha)+GetBValue(tint)*alpha));
    }
    HDC dc=custom->nmcd.hdc;
    RECT bounds; ListView_GetItemRect(g_list,row,&bounds,LVIR_BOUNDS);
    RECT viewport;GetClientRect(g_list,&viewport);
    bounds.right=max(bounds.right,viewport.right);
    if(completed)row_color=completion->was_active?ActiveColor():PanelColor();
    if(row==g_folder_drop_row)row_color=ProgressBlend(row_color,AccentColor(),0.20);
    if(g_activity_pulse_key[0]&&!_wcsicmp(g_activity_pulse_key,task->key))
        row_color=ProgressBlend(row_color,AccentColor(),TaskActivityPulseOpacity(progress_now-g_activity_pulse_started));
    HBRUSH row_brush = CreateSolidBrush(row_color);
    FillRect(dc, &bounds, row_brush);
    DeleteObject(row_brush);
    if(progress_role>0)ProgressFeedbackPaint(dc,bounds,progress_phase);
    ULONGLONG completion_elapsed=completed?GetTickCount64()-completion->started:0;
    if(completed){
        double progress=CommentAnimationEnabled()?min(1.0,(double)completion_elapsed/300.0):1.0;progress=1-(1-progress)*(1-progress);
        RECT sweep=bounds;sweep.right=sweep.left+(int)((bounds.right-bounds.left)*progress);sweep.bottom--;
        HBRUSH green=CreateSolidBrush(g_dark?RGB(29,65,46):RGB(225,246,234));FillRect(dc,&sweep,green);DeleteObject(green);
    }
    HBRUSH line=CreateSolidBrush(BorderColor());
    RECT separator={bounds.left,bounds.bottom-1,bounds.right,bounds.bottom}; FillRect(dc,&separator,line); DeleteObject(line);
    if((active||progress_role<0)&&!completed){
        line=CreateSolidBrush(progress_role<0?ProgressBlend(row_color,ActiveLineColor(),1-progress_phase):ActiveLineColor());
        RECT marker={bounds.left,bounds.top,bounds.left+D(3),bounds.bottom};FillRect(dc,&marker,line);DeleteObject(line);
    }
    SetBkMode(dc,TRANSPARENT);
    NameIndicatorLayout indicators={0};NameIndicatorsForRow(row,&indicators);
    int x=bounds.left;
    for(int col=0;col<3;col++){
        int column_width=ListView_GetColumnWidth(g_list,col);
        RECT text_rect={x+D(col==0?4:7),bounds.top,x+column_width-D(5),bounds.bottom-1};
        wchar_t number[16];swprintf(number,16,L"%d",row+1);
        const wchar_t *text=col==0?number:col==1?task->key:task->summary;
        if(col==1&&TaskHasFieldAlert(task->key)){
            int mid=(text_rect.top+text_rect.bottom)/2;
            PlanPill(dc,(RECT){x,mid-D(2),x+D(4),mid+D(2)},AccentColor(),D(4));
        }
        if(col==2&&indicators.text_right)text_rect.right=indicators.text_right;
        SetTextColor(dc,col==0?MutedColor():col==1?AccentColor():TextColor());
        HGDIOBJ font=SelectObject(dc,col==0?g_small_font:col==2?TaskTitleFont(task):g_font);
        BOOL bookmarked=g_bookmark_ready&&NativeBookmarksContains(&g_bookmarks,task->key);
        if(col==0&&g_bookmarks.editing)
            BookmarkGlyph(dc,(text_rect.left+text_rect.right)/2,(text_rect.top+text_rect.bottom)/2,bookmarked,AccentColor());
        else DrawTextW(dc,text,-1,&text_rect,(col==0?DT_CENTER:DT_LEFT)|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,font); x+=column_width;
    }
    if(indicators.quick_marks&1){
        BOOL saved=QuickMarkDrawValue(row,TASK_MARK_BOOKMARKS,&g_bookmarks,task->key);RECT favorite=indicators.favorite;
        BookmarkGlyph(dc,(favorite.left+favorite.right)/2,(favorite.top+favorite.bottom)/2,saved,saved?AccentColor():MutedColor());
    }
    if(indicators.quick_marks&2){
        BOOL pinned=QuickMarkDrawValue(row,TASK_MARK_PINNED,&g_pinned,task->key);
        DrawTaskPin(dc,indicators.pin,pinned,pinned?AccentColor():MutedColor());
    }
    BOOL note_open=PopoverOpenForTask(2,task->key);
    BOOL comment_open=PopoverOpenForTask(1,task->key);
    if(indicators.has_note)DrawNoteIndicator(dc,indicators.note,row==g_hover_row&&g_hover_note,
        item.lParam==g_pressed_indicator_task&&g_pressed_indicator_kind==TASK_ROW_ACTION_NOTE,
        task->local_note&&task->local_note[0],note_open);
    if(indicators.has_comment)DrawCommentIndicator(dc,indicators.comment,row==g_hover_row&&g_hover_comment,
        item.lParam==g_pressed_indicator_task&&g_pressed_indicator_kind==TASK_ROW_ACTION_COMMENT,
        task->latest_comment_id&&task->latest_comment_id[0],TaskCommentActivity(task),comment_open,task,row_color);
    if(indicators.has_folder){
        RECT folder=indicators.folder;
        OffsetRect(&folder,TaskFolderShakeOffset(task,progress_now),0);
        if(!task->folder_path)DrawFolderChoice(dc,folder,row==g_hover_row&&g_hover_folder,
            item.lParam==g_pressed_indicator_task&&g_pressed_indicator_kind==TASK_ROW_ACTION_FOLDER,task->folder_ambiguous,row_color);
        else DrawTaskFolderIcon(dc,folder,bounds,row==g_hover_row&&g_hover_folder,
            item.lParam==g_pressed_indicator_task&&g_pressed_indicator_kind==TASK_ROW_ACTION_FOLDER,task->folder_unavailable,
            TaskFolderRevealPhase((int)item.lParam,progress_now));
    }
    if(indicators.has_new){
        HBRUSH badge=CreateSolidBrush(g_dark?RGB(36,72,108):RGB(219,237,255));
        HPEN border=CreatePen(PS_SOLID,1,g_dark?RGB(73,139,199):RGB(143,195,244));
        HGDIOBJ old_badge=SelectObject(dc,badge),old_border=SelectObject(dc,border);
        RoundRect(dc,indicators.new_badge.left,indicators.new_badge.top,indicators.new_badge.right,indicators.new_badge.bottom,D(8),D(8));
        SelectObject(dc,old_badge);SelectObject(dc,old_border);DeleteObject(badge);DeleteObject(border);
        HGDIOBJ badge_font=SelectObject(dc,g_small_font);SetTextColor(dc,g_dark?RGB(216,237,255):RGB(14,94,160));
        DrawTextW(dc,g_russian?L"НОВАЯ":L"NEW",-1,&indicators.new_badge,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(dc,badge_font);
    }
    if(g_comments_mode){
        RECT comment_cell;ListView_GetSubItemRect(g_list,row,COMMENTS_COLUMN,LVIR_BOUNDS,&comment_cell);
        RECT comment_text={comment_cell.left+D(7),comment_cell.top,comment_cell.right-D(5),comment_cell.bottom-1};
        const wchar_t *comment=g_comments_mode==1?task->latest_comment:(task->local_note?task->local_note:L"");
        SetTextColor(dc,MutedColor());HGDIOBJ comment_font=SelectObject(dc,g_font);
        DrawTextW(dc,comment,-1,&comment_text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,comment_font);
    }
    DrawTaskDueDate(dc,row);
    if(completed){
        RECT cell;ListView_GetSubItemRect(g_list,row,STATUS_COLUMN,LVIR_BOUNDS,&cell);cell.right=min(cell.right,viewport.right);
        COLORREF ink=g_dark?RGB(162,236,187):RGB(30,112,67);SetTextColor(dc,ink);HGDIOBJ font=SelectObject(dc,g_font);
        const wchar_t *label=StatusName(task->status);SIZE size;GetTextExtentPoint32W(dc,label,(int)wcslen(label),&size);
        int width=D(18)+size.cx,left=cell.left+(cell.right-cell.left-width)/2,cy=(bounds.top+bounds.bottom)/2;
        HPEN check=CreatePen(PS_SOLID,max(1,D(2)),ink);HGDIOBJ old=SelectObject(dc,check);MoveToEx(dc,left,cy,NULL);LineTo(dc,left+D(3),cy+D(3));LineTo(dc,left+D(10),cy-D(4));SelectObject(dc,old);DeleteObject(check);
        RECT text={left+D(18),bounds.top,left+width,bounds.bottom-1};DrawTextW(dc,label,-1,&text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);SelectObject(dc,font);
        if(g_tab==1&&completion_elapsed>680&&CommentAnimationEnabled())CompletionFadeRow(dc,bounds,min(1.0,(double)(completion_elapsed-680)/170.0));
        return CDRF_SKIPDEFAULT;
    }
    COLORREF unused,status_foreground;StatusColors(task->status,&unused,&status_foreground);
    RECT status_mark;if(StatusMarkRectForRow(row,&status_mark)){
        HBRUSH dot=CreateSolidBrush(AccentColor());HGDIOBJ old_brush=SelectObject(dc,dot),old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        int x=(status_mark.left+status_mark.right)/2,y=(status_mark.top+status_mark.bottom)/2,r=max(2,D(3));Ellipse(dc,x-r,y-r,x+r,y+r);
        SelectObject(dc,old_pen);SelectObject(dc,old_brush);DeleteObject(dot);
    }
    BOOL status_pressed=item.lParam==g_pressed_status_task||StatusPulseActive((int)item.lParam,GetTickCount64());
    COLORREF status_background=StatusBackground(task->status,row==g_hover_row&&g_hover_status,status_pressed);
    if(switching){status_background=g_dark?RGB(40,105,158):RGB(176,219,255);status_foreground=g_dark?RGB(238,247,255):RGB(13,67,113);}
    if(awaiting_pause){status_background=g_dark?RGB(43,47,52):RGB(237,240,243);status_foreground=MutedColor();}
    HGDIOBJ old_font=SelectObject(dc,active?g_bold_font:g_font);
    RECT pill;StatusPillRectForRow(row,&pill);pill=StatusPressedPillRect(pill,status_pressed);
    HBRUSH pill_brush = CreateSolidBrush(status_background);
    HPEN pill_pen = CreatePen(PS_SOLID, 1, status_pressed?AccentColor():active?ActiveLineColor():status_background);
    HGDIOBJ old_brush = SelectObject(dc, pill_brush);
    HGDIOBJ old_pen = SelectObject(dc, pill_pen);
    RoundRect(dc, pill.left, pill.top, pill.right, pill.bottom, D(24), D(24));
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(pill_brush);
    DeleteObject(pill_pen);
    SetTextColor(dc,status_foreground);
    RECT text_rect=pill;text_rect.left+=StatusPillLeading(active);text_rect.right-=StatusPillTrailing();
    DrawTextW(dc,TaskStatusDisplayText(task),-1,&text_rect,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    HPEN glyph_pen=CreatePen(PS_SOLID,1,status_foreground);old_pen=SelectObject(dc,glyph_pen);
    int cy=(pill.top+pill.bottom)/2,cx=pill.right-D(8);
    if(switching||completion||awaiting_pause)DrawHourglassGlyph(dc,cx,cy,HourglassFrame(GetTickCount64(),completion?completion->started:g_pending_switch_started),status_foreground);
    else {POINT chevron[]={{cx-D(3),cy-D(1)},{cx,cy+D(2)},{cx+D(3),cy-D(1)}};Polyline(dc,chevron,3);}
    if(active){
        int left=pill.left+D(8),grow=progress_role>0?(int)(sin(progress_phase*3.141592653589793)*D(1)+0.5):0;
        POINT play[]={{left-grow,cy-D(3)-grow},{left+D(5)+grow,cy},{left-grow,cy+D(3)+grow},{left-grow,cy-D(3)-grow}};Polyline(dc,play,4);
    }
    SelectObject(dc,old_pen);DeleteObject(glyph_pen);SelectObject(dc,old_font);
    if(TaskDimmed(task)&&!switching)TaskDimmingPaint(dc,bounds,row_color);
    return CDRF_SKIPDEFAULT;
}

#include "native_row_lift.h"

static BOOL ShouldFlashRowCell(int subitem,BOOL over_status_pill)
{
    return !over_status_pill&&!(subitem==COMMENTS_COLUMN&&g_comments_mode==2);
}

static BOOL ShouldClearStatusPress(UINT message)
{
    return message==WM_LBUTTONUP||message==WM_RBUTTONUP||message==WM_CAPTURECHANGED||message==WM_CANCELMODE;
}

static TOOLINFOW TaskListTooltipTool(void)
{
    TOOLINFOW tool={.cbSize=sizeof(TOOLINFOW)-sizeof(void*),.uFlags=TTF_IDISHWND|TTF_TRACK|TTF_ABSOLUTE,
        .hwnd=g_window,.uId=(UINT_PTR)g_list,.lpszText=LPSTR_TEXTCALLBACKW};
    return tool;
}

static void CancelTaskListTip(void)
{
    if(g_task_list_tip.kind==TASK_TIP_NONE)return;
    g_task_list_tip.kind=TASK_TIP_NONE;
    KillTimer(g_list,TASK_LIST_TIP_TIMER);
    if(g_task_list_tip.active){
        g_task_list_tip.active=FALSE;
        TOOLINFOW tool=TaskListTooltipTool();
        SendMessageW(g_tooltips,TTM_TRACKACTIVATE,FALSE,(LPARAM)&tool);
    }
}

static TaskListTipKind TaskListTipAtPoint(POINT point,int *row)
{
    LVHITTESTINFO hit={.pt=point};
    *row=ListView_SubItemHitTest(g_list,&hit);
    if(*row<0)return TASK_TIP_NONE;
    if(hit.iSubItem==1)return TASK_TIP_KEY;
    if(hit.iSubItem==DUE_COLUMN)return TASK_TIP_DUE;
    if(hit.iSubItem==STATUS_COLUMN)return StatusMarkAtPoint(point)>=0?TASK_TIP_STATUS:TASK_TIP_NONE;
    if(hit.iSubItem!=2)return TASK_TIP_NONE;
    int mark=TaskQuickMarkAtPoint(point,row);
    if(mark>=0)return mark==TASK_MARK_BOOKMARKS?TASK_TIP_FAVORITE:TASK_TIP_PIN;
    if(CommentIndicatorTaskAtPoint(point)>=0)return TASK_TIP_COMMENT;
    if(NoteIndicatorTaskAtPoint(point)>=0)return TASK_TIP_NOTE;
    if(TaskFolderAtPoint(point)>=0)return TASK_TIP_FOLDER;
    return TASK_TIP_TITLE;
}

static void ScheduleTaskListTip(POINT point)
{
    if(g_folder_notice.window)return;
    int row;
    TaskListTipKind kind=TaskListTipAtPoint(point,&row);
    if(g_task_list_tip.kind==kind&&g_task_list_tip.row==row)return;
    CancelTaskListTip();
    if(kind==TASK_TIP_NONE)return;
    g_task_list_tip.row=row;g_task_list_tip.kind=kind;
    SetTimer(g_list,TASK_LIST_TIP_TIMER,400,NULL);
}

static void ShowTaskListTip(void)
{
    KillTimer(g_list,TASK_LIST_TIP_TIMER);
    if(g_task_list_tip.kind==TASK_TIP_NONE||!IsWindowVisible(g_list)||IsIconic(g_window))return;
    POINT screen;if(!GetCursorPos(&screen))return;
    POINT client=screen;ScreenToClient(g_list,&client);
    int row;
    if(TaskListTipAtPoint(client,&row)!=g_task_list_tip.kind||row!=g_task_list_tip.row){
        CancelTaskListTip();return;
    }
    TOOLINFOW tool=TaskListTooltipTool();
    SendMessageW(g_tooltips,TTM_TRACKPOSITION,0,MAKELPARAM(screen.x+D(12),screen.y+D(20)));
    g_task_list_tip.active=TRUE;SendMessageW(g_tooltips,TTM_TRACKACTIVATE,TRUE,(LPARAM)&tool);
}

static BOOL ClearTaskSelection(void)
{
    g_task_click_pending=FALSE;
    if(!g_list||!ListView_GetSelectedCount(g_list))return FALSE;
    ListView_SetItemState(g_list,-1,0,LVIS_SELECTED);
    ListView_SetSelectionMark(g_list,-1);
    g_task_mark_columns.valid=FALSE;
    InvalidateRect(g_list,NULL,FALSE);
    return TRUE;
}

static void StopTaskListDrag(void)
{
    if(!g_task_drag.active)return;
    g_task_drag.active=FALSE;
    KillTimer(g_list,TASK_DRAG_SCROLL_TIMER);
    if(GetCapture()==g_list)ReleaseCapture();
    g_task_mark_columns.valid=FALSE;InvalidateRect(g_list,NULL,FALSE);
}

static void BeginTaskListDrag(int row,int mode,POINT mouse)
{
    int index=TaskIndexAtRow(row);
    if(index<0||index>=g_task_count)return;
    StopTaskListDrag();
    g_task_drag.active=TRUE;g_task_drag.sweeping=FALSE;
    g_task_drag.mode=mode;g_task_drag.anchor=g_task_drag.first=g_task_drag.last=row;g_task_drag.mouse=mouse;
    g_task_click_pending=FALSE;g_list_keyboard_focus=FALSE;
    if(mode==TASK_DRAG_SELECT){
        SetFocus(g_list);
        ListView_SetItemState(g_list,-1,0,LVIS_SELECTED);
        ListView_SetItemState(g_list,row,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        ListView_SetSelectionMark(g_list,row);
    }else{
        const NativeBookmarks *model=mode==TASK_MARK_BOOKMARKS?&g_bookmarks:&g_pinned;
        g_task_drag.mark_value=!NativeBookmarksContains(model,g_tasks[index].key);
    }
    SetCapture(g_list);
}

static int TaskDragRowAtPoint(POINT mouse)
{
    RECT client,header,last;GetClientRect(g_list,&client);
    GetWindowRect(ListView_GetHeader(g_list),&header);MapWindowPoints(NULL,g_list,(POINT*)&header,2);
    int count=ListView_GetItemCount(g_list);
    if(!count||!ListView_GetItemRect(g_list,count-1,&last,LVIR_BOUNDS))return -1;
    int bottom=min(client.bottom,last.bottom);
    if(bottom<=header.bottom)return -1;
    LVHITTESTINFO hit={.pt={D(8),max(header.bottom,min(mouse.y,bottom-1))}};
    return ListView_SubItemHitTest(g_list,&hit);
}

static void MoveTaskListDrag(POINT mouse)
{
    int row=TaskDragRowAtPoint(mouse);
    if(row<0)return;
    int old_first=g_task_drag.first,old_last=g_task_drag.last;
    int first=min(row,g_task_drag.anchor),last=max(row,g_task_drag.anchor);
    if(g_task_drag.mode==TASK_DRAG_SELECT){
        if(row!=g_task_drag.anchor){g_task_drag.sweeping=TRUE;g_task_click_pending=FALSE;}
        for(int i=old_first;i<first;i++)ListView_SetItemState(g_list,i,0,LVIS_SELECTED);
        for(int i=last+1;i<=old_last;i++)ListView_SetItemState(g_list,i,0,LVIS_SELECTED);
        for(int i=first;i<old_first;i++)ListView_SetItemState(g_list,i,LVIS_SELECTED,LVIS_SELECTED);
        for(int i=old_last+1;i<=last;i++)ListView_SetItemState(g_list,i,LVIS_SELECTED,LVIS_SELECTED);
    }else{
        first=min(first,old_first);last=max(last,old_last);
        if(first!=last)g_task_drag.sweeping=TRUE;
    }
    if(first==old_first&&last==old_last)return;
    g_task_drag.first=first;g_task_drag.last=last;
    g_task_mark_columns.valid=FALSE;InvalidateRect(g_list,NULL,FALSE);
}

static void NotifyTaskListClick(HWND window,UINT code,POINT point)
{
    LVHITTESTINFO hit={.pt=point};
    int row=ListView_SubItemHitTest(window,&hit);
    if(row<0)return;
    NMITEMACTIVATE click={.hdr={window,IDC_TASKS,code},.iItem=row,.iSubItem=hit.iSubItem,.ptAction=point};
    SendMessageW(g_window,WM_NOTIFY,IDC_TASKS,(LPARAM)&click);
}

static BOOL TaskListDragMessage(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    if(!g_task_drag.active)return FALSE;
    if(message==WM_MOUSEMOVE){
        POINT mouse={(short)LOWORD(lp),(short)HIWORD(lp)};g_task_drag.mouse=mouse;
        MoveTaskListDrag(mouse);
        RECT client,header;GetClientRect(window,&client);
        GetWindowRect(ListView_GetHeader(window),&header);MapWindowPoints(NULL,window,(POINT*)&header,2);
        if(mouse.y<header.bottom+D(6)||mouse.y>=client.bottom-D(8))SetTimer(window,TASK_DRAG_SCROLL_TIMER,75,NULL);
        else KillTimer(window,TASK_DRAG_SCROLL_TIMER);
        return TRUE;
    }
    if(message==WM_TIMER&&wp==TASK_DRAG_SCROLL_TIMER){
        RECT client,row;GetClientRect(window,&client);
        int top=ListView_GetTopIndex(window);
        if(ListView_GetItemRect(window,top,&row,LVIR_BOUNDS)){
            int height=row.bottom-row.top;
            ListView_Scroll(window,0,g_task_drag.mouse.y>=client.bottom-D(8)?height:-height);
            MoveTaskListDrag(g_task_drag.mouse);
        }
        return TRUE;
    }
    if(message==WM_LBUTTONUP){
        POINT mouse={(short)LOWORD(lp),(short)HIWORD(lp)};
        MoveTaskListDrag(mouse);
        int mode=g_task_drag.mode,first=g_task_drag.first,last=g_task_drag.last,anchor=g_task_drag.anchor;
        BOOL sweeping=g_task_drag.sweeping,value=g_task_drag.mark_value;
        StopTaskListDrag();
        if(g_flash_task>=0&&!g_flash_released){
            ULONGLONG now=GetTickCount64();
            g_flash_release_opacity=FlashOpacity(now);g_flash_released=now;
        }
        if(mode==TASK_DRAG_SELECT){
            int task;
            if(!sweeping&&TaskRowActionAtPoint(mouse,&task)==TASK_ROW_ACTION_NONE)NotifyTaskListClick(window,NM_CLICK,mouse);
        }else{
            int row=-1;
            if(sweeping)ApplyTaskMarkDrag((NativeTaskMarkStore)mode,first,last,value);
            else if(TaskQuickMarkAtPoint(mouse,&row)==mode&&row==anchor)ToggleQuickTaskMark(row,(NativeTaskMarkStore)mode);
        }
        return TRUE;
    }
    if(message==WM_KEYDOWN&&wp==VK_ESCAPE){
        BOOL selecting=g_task_drag.mode==TASK_DRAG_SELECT;
        g_task_click_pending=FALSE;
        StopTaskListDrag();
        if(selecting)ClearTaskSelection();
        return TRUE;
    }
    if(message==WM_CAPTURECHANGED||message==WM_CANCELMODE||message==WM_RBUTTONDOWN){
        g_task_click_pending=FALSE;StopTaskListDrag();
    }
    return FALSE;
}

static BOOL HandleTaskSelectionKeyMessage(const MSG *message)
{
    if(message->message!=WM_KEYDOWN||message->wParam!=VK_ESCAPE||!g_list||
        !message->hwnd||(message->hwnd!=g_window&&!IsChild(g_window,message->hwnd))||
        message->hwnd==g_start_edit||message->hwnd==g_note_edit)return FALSE;
    if(!g_task_drag.active&&!ListView_GetSelectedCount(g_list))return FALSE;
    CancelTaskListTip();
    RowLiftClear(FALSE);
    if(TaskListDragMessage(g_list,message->message,message->wParam,message->lParam))return TRUE;
    return ClearTaskSelection();
}

static LRESULT CALLBACK ListProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    (void)id;(void)data;
    if(message==WM_TIMER&&wp==TASK_LIST_TIP_TIMER){ShowTaskListTip();return 0;}
    if(message==WM_TIMER&&wp==TASK_ACTIVITY_PULSE_TIMER){
        int index=TaskByKey(g_activity_pulse_key);
        ULONGLONG elapsed=GetTickCount64()-g_activity_pulse_started;
        if(elapsed>=TASK_ACTIVITY_PULSE_MS||index<0){g_activity_pulse_key[0]=0;KillTimer(window,TASK_ACTIVITY_PULSE_TIMER);}
        if(index>=0){
            LVFINDINFOW find={.flags=LVFI_PARAM,.lParam=index};
            int row=ListView_FindItem(window,-1,&find);
            if(row>=0)ListView_RedrawItems(window,row,row);
        }
        return 0;
    }
    if(message==WM_TIMER&&wp==TASK_FOLDER_REVEAL_TIMER){TickTaskFolderReveal();return 0;}
    if(message==WM_TIMER&&wp==TASK_FOLDER_SHAKE_TIMER){TickTaskFolderShake();return 0;}
    if(message==WM_MOUSEWHEEL||message==WM_VSCROLL||message==WM_HSCROLL||
        message==LVM_SCROLL||message==LVM_ENSUREVISIBLE)CloseTaskFolderNotice();
    if(message==WM_MOUSELEAVE||message==WM_LBUTTONDOWN||message==WM_RBUTTONDOWN||message==WM_LBUTTONDBLCLK||
        message==WM_MOUSEWHEEL||message==WM_VSCROLL||message==WM_HSCROLL||message==WM_CANCELMODE||
        message==WM_KEYDOWN||message==LVM_SCROLL||message==LVM_ENSUREVISIBLE)CancelTaskListTip();
    if(message==WM_COMMAND&&LOWORD(wp)==IDC_INITIAL_RETRY){PostMessageW(g_window,WM_COMMAND,IDC_REFRESH,0);return 0;}
    if(message==WM_DRAWITEM&&((DRAWITEMSTRUCT*)lp)->CtlID==IDC_INITIAL_RETRY){DrawOwnerButton((DRAWITEMSTRUCT*)lp);return TRUE;}
    if(message==WM_TIMER&&wp==9){
        if(!InitialLoading()||!IsWindowVisible(g_window)||IsIconic(g_window))KillTimer(window,9);
        else InvalidateRect(window,NULL,FALSE);
        return 0;
    }
    if(RowLiftInput(message,lp))return 0;
    if(DueDateListMessage(window,message,lp))return 0;
    if(message==WM_VSCROLL||message==WM_HSCROLL||message==WM_MOUSEWHEEL||message==WM_KEYDOWN||message==WM_CANCELMODE||
        message==LVM_ENSUREVISIBLE||message==LVM_SCROLL||message==LVM_SETCOLUMNWIDTH)RowLiftClear(FALSE);
    LRESULT bookmark_result;if(BookmarkListMessage(window,message,wp,lp,&bookmark_result))return bookmark_result;
    if(TaskListDragMessage(window,message,wp,lp))return 0;
    if(message==WM_COMMAND&&LOWORD(wp)==IDC_NOTE_EDIT&&HIWORD(wp)==EN_CHANGE&&g_editing_note){
        wchar_t *text=ReadNoteEditText(g_note_edit);
        if(text){NativeNoteSave(g_settings_path,g_snapshot.account,g_note_key,text);free(text);}
        return 0;
    }
    if(message==WM_CONTEXTMENU){
        POINT point={(short)LOWORD(lp),(short)HIWORD(lp)};
        ShowTaskContextMenu(point);
        return 0;
    }
    if(message==WM_RBUTTONUP){
        POINT point={(short)LOWORD(lp),(short)HIWORD(lp)};ClientToScreen(window,&point);
        g_flash_released=GetTickCount64();g_flash_release_opacity=1;
        ShowTaskContextMenu(point);return 0;
    }
    if(message==WM_KEYDOWN&&wp==VK_ESCAPE&&ClearTaskSelection())return 0;
    if(message==WM_LBUTTONUP&&g_pressed_indicator_kind!=TASK_ROW_ACTION_NONE){
        int pressed=g_pressed_indicator_task;
        TaskRowAction action=g_pressed_indicator_kind;
        g_pressed_indicator_task=-1;g_pressed_indicator_kind=TASK_ROW_ACTION_NONE;
        g_pressed_status_task=-1;
        InvalidateRect(window,NULL,FALSE);
        if(GetCapture()==window)ReleaseCapture();
        POINT point={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};int task;
        if(TaskRowActionAtPoint(point,&task)==action&&task==pressed){
            if(action==TASK_ROW_ACTION_FOLDER){
                if(TaskFolderPath(&g_tasks[pressed]))OpenTaskFolder(pressed);
                else{
                    CancelTaskListTip();ClientToScreen(window,&point);
                    PickTaskFolder(g_tasks[pressed].key,g_bookmark_identity_generation,point);
                }
            }
            else NotifyTaskListClick(window,NM_CLICK,point);
        }
        return 0;
    }
    if(message==WM_LBUTTONDOWN || message==WM_LBUTTONDBLCLK || message==WM_RBUTTONDOWN){
        LVHITTESTINFO hit={0};hit.pt.x=(short)LOWORD(lp);hit.pt.y=(short)HIWORD(lp);
        int row=ListView_SubItemHitTest(window,&hit);
        LVITEMW item={0};item.mask=LVIF_PARAM;item.iItem=row;
        if(message==WM_RBUTTONDOWN){
            g_task_click_pending=FALSE;g_list_keyboard_focus=FALSE;
            if(row>=0&&ListView_GetItem(window,&item)){
                SetFocus(window);
                ListView_SetItemState(window,row,LVIS_FOCUSED,LVIS_FOCUSED);
                g_flash_task=(int)item.lParam;g_flash_button=VK_RBUTTON;
                g_flash_started=GetTickCount64();g_flash_released=0;
                SetTimer(window,2,16,NULL);InvalidateRect(window,NULL,FALSE);UpdateWindow(window);
            }
            return 0;
        }
        int quick_row=-1,mark=TaskQuickMarkAtPoint(hit.pt,&quick_row);
        if(mark>=0){
            if(message==WM_LBUTTONDOWN)BeginTaskListDrag(quick_row,mark,hit.pt);
            g_task_click_pending=FALSE;return 0;
        }
        if(row<0&&message==WM_LBUTTONDOWN){
            ClearTaskSelection();CloseTaskPopover();return 0;
        }
        int action_task;
        TaskRowAction action=TaskRowActionAtPoint(hit.pt,&action_task);
        if(action!=TASK_ROW_ACTION_NONE){
            g_task_click_pending=FALSE;
            if(message==WM_LBUTTONDOWN){
                g_pressed_indicator_task=action_task;g_pressed_indicator_kind=action;
                if(action==TASK_ROW_ACTION_STATUS_MENU){
                    g_pressed_status_task=g_status_pulse_task=action_task;g_status_pulse_started=GetTickCount64();
                    SetTimer(window,4,16,NULL);
                }
                SetCapture(window);
                InvalidateRect(window,NULL,FALSE);
            }
            return 0;
        }
        if(row>=0&&ShouldFlashRowCell(hit.iSubItem,FALSE)&&ListView_GetItem(window,&item)){
            g_flash_task=(int)item.lParam;g_flash_button=VK_LBUTTON;
            g_flash_started=GetTickCount64();g_flash_released=0;
            SetTimer(window,2,16,NULL);
            if(!(wp&(MK_CONTROL|MK_SHIFT))){
                if(message==WM_LBUTTONDOWN){
                    BeginTaskListDrag(row,TASK_DRAG_SELECT,hit.pt);
                    g_task_click_time=(DWORD)GetMessageTime();g_task_click_pending=TRUE;
                }else NotifyTaskListClick(window,NM_DBLCLK,hit.pt);
                return 0;
            }
        }
    } else if(ShouldClearStatusPress(message)){
        if(g_pressed_status_task>=0){g_pressed_status_task=-1;InvalidateRect(window,NULL,FALSE);UpdateWindow(window);}
        if(g_pressed_indicator_task>=0){g_pressed_indicator_task=-1;g_pressed_indicator_kind=TASK_ROW_ACTION_NONE;InvalidateRect(window,NULL,FALSE);}
        if(g_flash_task>=0 && !g_flash_released){
            ULONGLONG now=GetTickCount64();g_flash_release_opacity=FlashOpacity(now);g_flash_released=now;
        }
    } else if(message==WM_TIMER && wp==4){
        if(!StatusPulseActive(g_status_pulse_task,GetTickCount64())){g_status_pulse_task=-1;KillTimer(window,4);}
        InvalidateRect(window,NULL,FALSE);return 0;
    } else if(message==WM_TIMER && wp==5){
        if(!g_pending_switch_key[0])KillTimer(window,5);
        InvalidateRect(window,NULL,FALSE);return 0;
    } else if(message==WM_TIMER && wp==7){
        UpdateCommentAttention(GetTickCount64());return 0;
    } else if(message==WM_TIMER && wp==2){
        ULONGLONG now=GetTickCount64();
        if(g_flash_task>=0 && !g_flash_released && !(GetAsyncKeyState(g_flash_button)&0x8000)){
            g_flash_release_opacity=FlashOpacity(now);g_flash_released=now;
        }
        if(FlashOpacity(now)<=0 && now>g_flash_started){g_flash_task=-1;KillTimer(window,2);}
        InvalidateRect(window,NULL,FALSE);
        return 0;
    }
    /* Keep the list's selection for navigation, but show it only for keyboard input.
       Clearing LVIS_SELECTED on mouse-up would interfere with double-clicks. */
    if(message==WM_LBUTTONDOWN){
        g_task_click_time=(DWORD)GetMessageTime();g_task_click_pending=TRUE;
    }else if(message==WM_RBUTTONDOWN||message==WM_KILLFOCUS||message==WM_CANCELMODE)g_task_click_pending=FALSE;
    if(message==WM_LBUTTONDOWN || message==WM_RBUTTONDOWN || message==WM_LBUTTONDBLCLK){
        g_list_keyboard_focus=FALSE;
        InvalidateRect(window,NULL,FALSE);
    } else if(message==WM_KEYDOWN){
        g_list_keyboard_focus=TRUE;
        InvalidateRect(window,NULL,FALSE);
    } else if(message==WM_SETFOCUS){
        g_list_keyboard_focus=(GetKeyState(VK_TAB)&0x8000)!=0;
        InvalidateRect(window,NULL,FALSE);
    } else if(message==WM_KILLFOCUS){
        InvalidateRect(window,NULL,FALSE);
    }
    if(message==WM_NOTIFY && ((NMHDR*)lp)->hwndFrom==ListView_GetHeader(window) &&
        (((NMHDR*)lp)->code==HDN_ITEMCHANGEDW||((NMHDR*)lp)->code==HDN_ITEMCHANGEDA)){RowLiftClear(FALSE);LayoutStatusFilter();}
    if(message==WM_NOTIFY && ((NMHDR*)lp)->code==NM_CUSTOMDRAW){
        NMCUSTOMDRAW *draw=(NMCUSTOMDRAW*)lp;
        if(draw->dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW|CDRF_NOTIFYPOSTPAINT;
        if(draw->dwDrawStage==CDDS_POSTPAINT){
            RECT gutter,last;HWND header=ListView_GetHeader(window);GetClientRect(header,&gutter);
            if(Header_GetItemRect(header,STATUS_COLUMN,&last))gutter.left=max(0,last.right);
            if(gutter.left<gutter.right){HBRUSH brush=CreateSolidBrush(g_bookmarks.editing?BookmarkHeaderColor():WindowColor());FillRect(draw->hdc,&gutter,brush);DeleteObject(brush);}
            return CDRF_DODEFAULT;
        }
        if(draw->dwDrawStage==CDDS_ITEMPREPAINT){
            RECT rect=draw->rc;
            /* A hidden column has no text rectangle. Drawing into inverted
               padding can leave the first letter over its neighbour. */
            if(rect.right<=rect.left||ListView_GetColumnWidth(window,(int)draw->dwItemSpec)==0)return CDRF_SKIPDEFAULT;
            HBRUSH brush=CreateSolidBrush(g_bookmarks.editing?BookmarkHeaderColor():WindowColor());FillRect(draw->hdc,&rect,brush);DeleteObject(brush);
            wchar_t text[80];HDITEMW header={0};header.mask=HDI_TEXT;header.pszText=text;header.cchTextMax=80;
            Header_GetItem(ListView_GetHeader(window),(int)draw->dwItemSpec,&header);
            HGDIOBJ font=SelectObject(draw->hdc,g_small_font);SetTextColor(draw->hdc,MutedColor());SetBkMode(draw->hdc,TRANSPARENT);
            if(draw->dwItemSpec==STATUS_COLUMN){RECT button;StatusHeaderRects(draw->hdc,rect,text,&rect,&button);}
            else{rect.left+=D(7);rect.right-=D(draw->dwItemSpec==DUE_COLUMN?7:5);}
            DrawTextW(draw->hdc,text,-1,&rect,(draw->dwItemSpec==0 || draw->dwItemSpec==STATUS_COLUMN || draw->dwItemSpec==DUE_COLUMN?DT_CENTER:DT_LEFT)|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            SelectObject(draw->hdc,font);return CDRF_SKIPDEFAULT;
        }
    }
    if(message==WM_MOUSEMOVE){
        LVHITTESTINFO hit={0};hit.pt.x=(short)LOWORD(lp);hit.pt.y=(short)HIWORD(lp);
        if(!(wp&(MK_LBUTTON|MK_RBUTTON|MK_MBUTTON)))ScheduleTaskListTip(hit.pt);
        RECT client;GetClientRect(window,&client);BOOL inside=PtInRect(&client,hit.pt);
        int row=inside?ListView_SubItemHitTest(window,&hit):-1;
        if(row<0&&inside){
            /* Report hit testing stops at the last column, although we paint
               each row to the client edge. Probe the same Y in the visible
               first column for row-only hover; action hit tests stay exact. */
            LVHITTESTINFO row_hit={0};row_hit.pt=(POINT){client.left+1,hit.pt.y};
            row=ListView_SubItemHitTest(window,&row_hit);hit.iSubItem=-1;
        }
        if(row>=0){RECT row_bounds;if(!ListView_GetItemRect(window,row,&row_bounds,LVIR_BOUNDS)||hit.pt.y<row_bounds.top||hit.pt.y>=row_bounds.bottom)row=-1;}
        BOOL status=inside&&(StatusTaskAtPoint(hit.pt)>=0||StatusMarkAtPoint(hit.pt)>=0),key=row>=0&&hit.iSubItem==1,title=row>=0&&hit.iSubItem==2,note=inside&&NoteIndicatorTaskAtPoint(hit.pt)>=0,comment=inside&&CommentIndicatorTaskAtPoint(hit.pt)>=0;
        BOOL folder=inside&&TaskFolderAtPoint(hit.pt)>=0;
        if(row!=g_hover_row||status!=g_hover_status||key!=g_hover_key||title!=g_hover_title||note!=g_hover_note||comment!=g_hover_comment||folder!=g_hover_folder){g_hover_row=row;g_hover_status=status;g_hover_key=key;g_hover_title=title;g_hover_note=note;g_hover_comment=comment;g_hover_folder=folder;InvalidateRect(window,NULL,FALSE);}
        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,window,0};TrackMouseEvent(&track);
    } else if(message==WM_MOUSELEAVE){g_hover_row=-1;g_hover_status=g_hover_key=g_hover_title=g_hover_note=g_hover_comment=g_hover_folder=FALSE;InvalidateRect(window,NULL,FALSE);}
    else if(message==WM_SETCURSOR){
        POINT cursor;int row=-1;GetCursorPos(&cursor);ScreenToClient(window,&cursor);
        if(g_hover_status||g_hover_key||g_hover_title||g_hover_note||g_hover_comment||g_hover_folder||TaskQuickMarkAtPoint(cursor,&row)>=0){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
    }
    return DefSubclassProc(window,message,wp,lp);
}

static LRESULT CALLBACK HeaderFilterProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    if(message==WM_DRAWITEM&&((DRAWITEMSTRUCT*)lp)->CtlID==IDC_FILTER)
        return SendMessageW(g_window,message,wp,lp);
    if(message==WM_COMMAND&&LOWORD(wp)==IDC_FILTER)
        return SendMessageW(g_window,message,wp,lp);
    return DefSubclassProc(window,message,wp,lp);
}

static int TaskIndexAtRow(int row)
{
    if (row < 0) return -1;
    LVITEMW item = { 0 };
    item.mask = LVIF_PARAM;
    item.iItem = row;
    return ListView_GetItem(g_list, &item) ? (int)item.lParam : -1;
}

static BOOL JumpToNextTaskActivity(void)
{
    int count=ListView_GetItemCount(g_list);g_flash_task=-1;
    if(count<=0)return FALSE;
    wchar_t *previous=g_activity_jump_key[g_reported_scope?1:0][g_tab];int start=0;
    for(int row=0;row<count;row++){
        int index=TaskIndexAtRow(row);
        if(index>=0&&!_wcsicmp(g_tasks[index].key,previous)){start=(row+1)%count;break;}
    }
    for(int offset=0;offset<count;offset++){
        int row=(start+offset)%count,index=TaskIndexAtRow(row);
        if(index<0||(!TaskNewActivity(&g_tasks[index])&&!TaskCommentActivity(&g_tasks[index])))continue;
        wcsncpy_s(previous,80,g_tasks[index].key,_TRUNCATE);
        ListView_EnsureVisible(g_list,row,FALSE);
        g_flash_task=index;g_flash_started=GetTickCount64();
        g_flash_released=g_flash_started;g_flash_release_opacity=0.34;
        SetTimer(g_list,2,16,NULL);InvalidateRect(g_list,NULL,FALSE);
        return TRUE;
    }
    InvalidateRect(g_list,NULL,FALSE);return FALSE;
}

static BOOL TaskSummaryInfoTip(int row,wchar_t *text,size_t capacity)
{
    if(!text||capacity<1)return FALSE;text[0]=0;
    int task_index=TaskIndexAtRow(row);if(task_index<0||task_index>=g_task_count)return FALSE;
    const wchar_t *summary=g_tasks[task_index].summary;
    if(!summary||!*summary)return FALSE;
    wcsncpy_s(text,capacity,summary,_TRUNCATE);return TRUE;
}

static void ActivateTask(int task_index)
{
    if (task_index < 0 || task_index >= g_task_count) return;
    if(!g_tasks[task_index].assigned_to_me){OpenTaskInJira(g_tasks[task_index].key);return;}
    StartJiraJob(3,g_tasks[task_index].key,NULL,(POINT){0});
}

typedef struct PopupItem { wchar_t text[256]; BOOL checked; BOOL disabled; BOOL separator; BOOL plain; } PopupItem;

static HMENU CreateNativeMenu(void)
{
    HMENU menu=CreatePopupMenu();
    MENUINFO info={0};info.cbSize=sizeof(info);info.fMask=MIM_BACKGROUND;info.hbrBack=g_panel_brush;SetMenuInfo(menu,&info);
    return menu;
}

static void AddNativeMenuItem(HMENU menu, UINT flags, UINT command, const wchar_t *text)
{
    PopupItem *item=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(*item));if(!item)return;
    if(text)wcsncpy_s(item->text,256,text,_TRUNCATE);
    item->checked=(flags&MF_CHECKED)!=0;item->disabled=(flags&(MF_DISABLED|MF_GRAYED))!=0;item->separator=(flags&MF_SEPARATOR)!=0;
    MENUITEMINFOW info={0};info.cbSize=sizeof(info);info.fMask=MIIM_FTYPE|MIIM_STATE|MIIM_ID|MIIM_DATA|MIIM_STRING;
    info.fType=MFT_OWNERDRAW;info.fState=item->disabled||item->separator?MFS_DISABLED:MFS_ENABLED;
    info.wID=command;info.dwItemData=(ULONG_PTR)item;info.dwTypeData=item->text;InsertMenuItemW(menu,GetMenuItemCount(menu),TRUE,&info);
}

static void DestroyNativeMenu(HMENU menu)
{
    for(int i=0;i<GetMenuItemCount(menu);i++){
        MENUITEMINFOW info={0};info.cbSize=sizeof(info);info.fMask=MIIM_DATA;
        if(GetMenuItemInfoW(menu,i,TRUE,&info)&&info.dwItemData)HeapFree(GetProcessHeap(),0,(void*)info.dwItemData);
    }
    DestroyMenu(menu);
}

static void MarkNativeMenuPlain(HMENU menu)
{
    for(int i=0;i<GetMenuItemCount(menu);i++){
        MENUITEMINFOW info={0};info.cbSize=sizeof(info);info.fMask=MIIM_DATA;
        if(GetMenuItemInfoW(menu,i,TRUE,&info)&&info.dwItemData)((PopupItem*)info.dwItemData)->plain=TRUE;
    }
}

static BOOL MeasureNativeMenuItem(HWND window,MEASUREITEMSTRUCT *measure)
{
    if(measure->CtlType!=ODT_MENU||!measure->itemData)return FALSE;
    PopupItem *item=(PopupItem*)measure->itemData;
    HDC dc=GetDC(window);HGDIOBJ font=SelectObject(dc,g_font);SIZE size={0};
    GetTextExtentPoint32W(dc,item->text,(int)wcslen(item->text),&size);
    SelectObject(dc,font);ReleaseDC(window,dc);
    measure->itemWidth=size.cx+D(item->plain?12:32);measure->itemHeight=D(item->separator?9:28);
    return TRUE;
}

static HMENU CreateStatusTransitionsMenu(const JiraTransitions *transitions)
{
    HMENU menu=CreateNativeMenu();
    if(transitions)for(int i=0;i<transitions->count;i++)AddNativeMenuItem(menu,MF_STRING,3000+i,transitions->items[i].status_name);
    if(!transitions||!transitions->count)AddNativeMenuItem(menu,MF_DISABLED,0,g_russian?L"Нет доступных переходов":L"No available transitions");
    MarkNativeMenuPlain(menu);return menu;
}

static UINT g_transition_dpi;
static int TransitionScale(int value){return MulDiv(value,(int)(g_transition_dpi?g_transition_dpi:g_dpi),96);}

static int RatingScoreForOption(const wchar_t *value,int fallback)
{
    int stars=0,filled=0;
    if(value)for(const wchar_t *at=value;*at;at++){
        if(*at==L'\x2b50'||*at==L'\x2605'){stars++;filled++;}
        else if(*at==L'\x2606')stars++;
    }
    if(stars)return min(5,filled);
    return max(0,min(5,fallback));
}

static void InvalidateTransitionRatings(TransitionInputDialog *dialog)
{
    for(int i=1;i<=5;i++){
        HWND star=GetDlgItem(dialog->window,IDC_TRANSITION_RATING+i);
        if(star)InvalidateRect(star,NULL,FALSE);
    }
}

static void TransitionRatingPointer(TransitionInputDialog *dialog,POINT point)
{
    if(dialog->keyboard){KillTimer(dialog->window,901);return;}
    RECT group={TransitionScale(66),TransitionScale(44),TransitionScale(210),TransitionScale(72)};HWND hover=NULL;
    if(PtInRect(&group,point)){int score=min(5,1+(point.x-group.left)/TransitionScale(29));HWND star=GetDlgItem(dialog->window,IDC_TRANSITION_RATING+score);if(IsWindowEnabled(star))hover=star;}
    if(dialog->hover!=hover){dialog->hover=hover;InvalidateTransitionRatings(dialog);}
}
static LRESULT TransitionButtonMessage(HWND button,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;HWND parent=GetParent(button);
    TransitionInputDialog *dialog=(TransitionInputDialog*)GetWindowLongPtrW(parent,GWLP_USERDATA);
    int control_id=GetDlgCtrlID(button);BOOL rating=control_id>IDC_TRANSITION_RATING&&control_id<IDC_TRANSITION_RATING+6;
    if(dialog&&!rating){
        if(message==WM_LBUTTONDOWN)dialog->keyboard=FALSE;
        if(message==WM_KEYDOWN||(message==WM_SETFOCUS&&(GetKeyState(VK_TAB)&0x8000)))dialog->keyboard=TRUE;
        if(message==WM_LBUTTONDOWN||message==WM_KEYDOWN)InvalidateRect(button,NULL,FALSE);
    }
    if(dialog&&rating){
        if(message==WM_KEYDOWN){dialog->keyboard=TRUE;dialog->hover=NULL;KillTimer(parent,901);InvalidateTransitionRatings(dialog);}
        if(message==WM_LBUTTONDOWN)dialog->keyboard=FALSE;
        if(message==WM_MOUSEMOVE){dialog->keyboard=FALSE;POINT point={(short)LOWORD(lp),(short)HIWORD(lp)};MapWindowPoints(button,parent,&point,1);TransitionRatingPointer(dialog,point);SetTimer(parent,901,25,NULL);return 0;}
        if(message==WM_MOUSELEAVE)return 0;
    }
    if(message==WM_MOUSEMOVE&&dialog&&dialog->hover!=button){
        if(dialog->hover)InvalidateRect(dialog->hover,NULL,FALSE);dialog->hover=button;
        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,button,0};TrackMouseEvent(&track);InvalidateRect(button,NULL,FALSE);InvalidateTransitionRatings(dialog);
    }
    if(message==WM_MOUSELEAVE&&dialog&&dialog->hover==button){dialog->hover=NULL;InvalidateRect(button,NULL,FALSE);InvalidateTransitionRatings(dialog);}
    if(message==WM_GETDLGCODE&&control_id>IDC_TRANSITION_RATING&&control_id<IDC_TRANSITION_RATING+6)
        return DefSubclassProc(button,message,wp,lp)|DLGC_WANTARROWS;
    if(message==WM_KEYDOWN&&dialog&&control_id>IDC_TRANSITION_RATING&&control_id<IDC_TRANSITION_RATING+6&&
        (wp==VK_LEFT||wp==VK_RIGHT||wp==VK_HOME||wp==VK_END)){
        int step=wp==VK_LEFT||wp==VK_END?-1:1;
        int score=wp==VK_HOME?0:wp==VK_END?6:control_id-IDC_TRANSITION_RATING;
        for(int i=0;i<5;i++){
            score=(score-1+step+5)%5+1;
            if(dialog->option_by_score[score]>=0){
                dialog->hover=NULL;SendMessageW(parent,WM_COMMAND,MAKEWPARAM(IDC_TRANSITION_RATING+score,BN_CLICKED),0);
                SetFocus(GetDlgItem(parent,IDC_TRANSITION_RATING+score));break;
            }
        }
        return 0;
    }
    if(message==WM_SETCURSOR){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}
    return DefSubclassProc(button,message,wp,lp);
}
static LRESULT CALLBACK TransitionButtonProcedure(HWND button,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    TransitionInputDialog *dialog=(TransitionInputDialog*)GetWindowLongPtrW(GetParent(button),GWLP_USERDATA);UINT previous=g_transition_dpi;
    if(dialog)g_transition_dpi=dialog->dpi;LRESULT result=TransitionButtonMessage(button,message,wp,lp,id,data);g_transition_dpi=previous;return result;
}

static void DrawTransitionButton(TransitionInputDialog *dialog,const DRAWITEMSTRUCT *draw)
{
    RECT rect=draw->rcItem;int id=(int)draw->CtlID;
    BOOL rating=id>IDC_TRANSITION_RATING&&id<IDC_TRANSITION_RATING+6;
    BOOL hovered=dialog->hover==draw->hwndItem;
    BOOL disabled=(draw->itemState&ODS_DISABLED)!=0;
    COLORREF base=id==IDC_TRANSITION_CLOSE?PopoverHeaderColor():PopoverColor();
    HBRUSH base_brush=CreateSolidBrush(base);FillRect(draw->hDC,&rect,base_brush);DeleteObject(base_brush);
    if(rating){
        int score=dialog->selected_score;
        int hover_id=dialog->hover?GetDlgCtrlID(dialog->hover):0;
        if(hover_id>IDC_TRANSITION_RATING&&hover_id<IDC_TRANSITION_RATING+6&&IsWindowEnabled(dialog->hover))score=hover_id-IDC_TRANSITION_RATING;
        /* Disabling input during submission must retain the selected rating. */
        BOOL filled=id-IDC_TRANSITION_RATING<=score;
        COLORREF gold=RGB(255,190,48);
        COLORREF color=filled?gold:MutedColor();
        int width=rect.right-rect.left,height=rect.bottom-rect.top,scale=3;
        HDC memory=CreateCompatibleDC(draw->hDC);HBITMAP bitmap=memory?CreateCompatibleBitmap(draw->hDC,width*scale,height*scale):NULL;
        HDC dc=bitmap?memory:draw->hDC;HGDIOBJ previous_bitmap=bitmap?SelectObject(memory,bitmap):NULL;
        if(!bitmap)scale=1;
        RECT canvas={0,0,width*scale,height*scale};HBRUSH back=CreateSolidBrush(base);FillRect(dc,&canvas,back);DeleteObject(back);
        const POINT shape[]={{0,-10},{3,-3},{10,-3},{5,2},{6,9},{0,5},{-6,9},{-5,2},{-10,-3},{-3,-3}};
        double size=1;if(draw->itemState&ODS_SELECTED)size=.82;
        else if(dialog->clicked_score==id-IDC_TRANSITION_RATING){double progress=min(1.0,(double)(GetTickCount64()-dialog->clicked_at)/170.0);size=.86+.14*(1-(1-progress)*(1-progress));}
        POINT star[10];int radius=(int)(min(width,height)*scale*39/100*size),cx=width*scale/2,cy=height*scale/2;
        for(int i=0;i<10;i++)star[i]=(POINT){cx+MulDiv(shape[i].x,radius,10),cy+MulDiv(shape[i].y,radius,10)};
        HPEN outline=CreatePen(PS_SOLID,max(1,TransitionScale(1)*scale),color);HBRUSH star_fill=filled?CreateSolidBrush(color):NULL;
        HGDIOBJ old_pen=SelectObject(dc,outline),old_fill=SelectObject(dc,filled?star_fill:GetStockObject(NULL_BRUSH));
        Polygon(dc,star,10);SelectObject(dc,old_pen);SelectObject(dc,old_fill);DeleteObject(outline);if(star_fill)DeleteObject(star_fill);
        if(bitmap){
            int old_mode=SetStretchBltMode(draw->hDC,HALFTONE);POINT origin;SetBrushOrgEx(draw->hDC,0,0,&origin);
            StretchBlt(draw->hDC,rect.left,rect.top,width,height,memory,0,0,width*scale,height*scale,SRCCOPY);
            SetBrushOrgEx(draw->hDC,origin.x,origin.y,NULL);SetStretchBltMode(draw->hDC,old_mode);
            SelectObject(memory,previous_bitmap);DeleteObject(bitmap);
        }
        if(memory)DeleteDC(memory);
        if(dialog->keyboard&&(draw->itemState&ODS_FOCUS)){InflateRect(&rect,-TransitionScale(2),-TransitionScale(2));DrawFocusRect(draw->hDC,&rect);}
        return;
    }
    COLORREF background=base,foreground=disabled?MutedColor():TextColor();
    if(id==IDOK&&!disabled){background=AccentColor();foreground=RGB(255,255,255);}
    else if(hovered)background=PopoverHeaderColor();
    if(draw->itemState&ODS_SELECTED)background=id==IDOK?(g_dark?RGB(34,111,187):RGB(0,96,179)):(g_dark?RGB(55,68,82):RGB(215,231,247));
    if(id==IDOK&&disabled)background=PopoverHeaderColor();
    COLORREF border=background;
    HBRUSH fill=CreateSolidBrush(background);HPEN pen=CreatePen(PS_SOLID,1,border);
    HGDIOBJ old_fill=SelectObject(draw->hDC,fill),old_pen=SelectObject(draw->hDC,pen);
    RoundRect(draw->hDC,rect.left,rect.top,rect.right,rect.bottom,TransitionScale(7),TransitionScale(7));
    SelectObject(draw->hDC,old_fill);SelectObject(draw->hDC,old_pen);DeleteObject(fill);DeleteObject(pen);
    SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,foreground);HGDIOBJ old_font=SelectObject(draw->hDC,rating?dialog->small_font:dialog->font);
    wchar_t text[64];GetWindowTextW(draw->hwndItem,text,_countof(text));
    DrawTextW(draw->hDC,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    if(dialog->keyboard&&(draw->itemState&ODS_FOCUS)){InflateRect(&rect,-TransitionScale(3),-TransitionScale(3));DrawFocusRect(draw->hDC,&rect);}
    SelectObject(draw->hDC,old_font);
}

static LRESULT CALLBACK TransitionEditProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;LRESULT result=DefSubclassProc(window,message,wp,lp);
    if(message==WM_PAINT&&GetWindowTextLengthW(window)==0){
        TransitionInputDialog *dialog=(TransitionInputDialog*)GetWindowLongPtrW(GetParent(window),GWLP_USERDATA);
        if(dialog){HDC dc=GetDC(window);RECT rect;SendMessageW(window,EM_GETRECT,0,(LPARAM)&rect);
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,MutedColor());HGDIOBJ font=SelectObject(dc,dialog->small_font);
            DrawTextW(dc,dialog->placeholder,-1,&rect,DT_LEFT|DT_TOP|DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
            SelectObject(dc,font);ReleaseDC(window,dc);
        }
    }
    return result;
}

static void LayoutTransitionInputDpi(TransitionInputDialog *dialog,UINT dpi,RECT suggested)
{
    UINT previous=g_transition_dpi;g_transition_dpi=dpi;
    HFONT font=CreateFontW(-TransitionScale(12),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    HFONT small=CreateFontW(-TransitionScale(10),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    HFONT title=CreateFontW(-TransitionScale(12),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    if(!font||!small||!title){if(font)DeleteObject(font);if(small)DeleteObject(small);if(title)DeleteObject(title);g_transition_dpi=previous;return;}
    dialog->dpi=dpi;HWND window=dialog->window;
    struct {int id,x,y,w,h;} controls[]={{IDC_TRANSITION_HELPER,14,48,48,20},{IDC_TRANSITION_COMMENT,21,87,388,50},{IDC_TRANSITION_REMEMBER,14,156,194,28},{IDCANCEL,220,156,74,28},{IDOK,304,156,112,28},{IDC_TRANSITION_CLOSE,398,4,24,26}};
    for(int i=0;i<_countof(controls);i++){HWND control=GetDlgItem(window,controls[i].id);MoveWindow(control,TransitionScale(controls[i].x),TransitionScale(controls[i].y),TransitionScale(controls[i].w),TransitionScale(controls[i].h),FALSE);SendMessageW(control,WM_SETFONT,(WPARAM)(controls[i].id==IDC_TRANSITION_REMEMBER?small:font),FALSE);}
    for(int score=1;score<=5;score++){HWND star=GetDlgItem(window,IDC_TRANSITION_RATING+score);MoveWindow(star,TransitionScale(66+(score-1)*29),TransitionScale(44),TransitionScale(28),TransitionScale(28),FALSE);SendMessageW(star,WM_SETFONT,(WPARAM)font,FALSE);}
    DeleteObject(dialog->font);DeleteObject(dialog->small_font);DeleteObject(dialog->title_font);dialog->font=font;dialog->small_font=small;dialog->title_font=title;dialog->hover=NULL;
    int width=TransitionScale(430),height=TransitionScale(194);SetWindowPos(window,NULL,suggested.left,suggested.top,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    HRGN region=CreateRoundRectRgn(0,0,width+1,height+1,TransitionScale(10),TransitionScale(10));if(region&&!SetWindowRgn(window,region,FALSE))DeleteObject(region);
    RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);g_transition_dpi=previous;
}
static LRESULT TransitionInputMessage(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    TransitionInputDialog *dialog=(TransitionInputDialog*)GetWindowLongPtrW(window,GWLP_USERDATA);
    if(message==WM_CREATE){
        dialog=(TransitionInputDialog*)((CREATESTRUCTW*)lp)->lpCreateParams;
        SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)dialog);dialog->window=window;
        ++g_completion_active_count;
        dialog->font=CreateFontW(-TransitionScale(12),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        dialog->small_font=CreateFontW(-TransitionScale(10),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        dialog->title_font=CreateFontW(-TransitionScale(12),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        HWND label=CreateWindowExW(0,L"STATIC",g_russian?L"Оценка":L"Rating",WS_CHILD|WS_VISIBLE,
            TransitionScale(14),TransitionScale(48),TransitionScale(48),TransitionScale(20),window,(HMENU)(INT_PTR)IDC_TRANSITION_HELPER,g_instance,NULL);
        HWND ratings[6];
        for(int score=1;score<=5;score++){
            wchar_t text[64];
            swprintf(text,_countof(text),g_russian?L"Оценка: %d из 5":L"Rating: %d of 5",score);
            ratings[score]=CreateWindowExW(0,L"BUTTON",text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                TransitionScale(66+(score-1)*29),TransitionScale(44),TransitionScale(28),TransitionScale(28),window,
                (HMENU)(INT_PTR)(IDC_TRANSITION_RATING+score),g_instance,NULL);
            SendMessageW(ratings[score],WM_SETFONT,(WPARAM)dialog->font,TRUE);
            SetWindowSubclass(ratings[score],TransitionButtonProcedure,1,0);
            EnableWindow(ratings[score],dialog->option_by_score[score]>=0);
        }
        HWND comment=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN,
            TransitionScale(21),TransitionScale(87),TransitionScale(388),TransitionScale(50),window,(HMENU)(INT_PTR)IDC_TRANSITION_COMMENT,g_instance,NULL);
        SetWindowSubclass(comment,TransitionEditProcedure,1,0);
        HWND remember=CreateWindowExW(0,L"BUTTON",g_russian?L"Запомнить комментарий":L"Remember comment",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
            TransitionScale(14),TransitionScale(156),TransitionScale(194),TransitionScale(28),window,(HMENU)(INT_PTR)IDC_TRANSITION_REMEMBER,g_instance,NULL);
        HWND cancel=CreateWindowExW(0,L"BUTTON",g_russian?L"Отмена":L"Cancel",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            TransitionScale(220),TransitionScale(156),TransitionScale(74),TransitionScale(28),window,(HMENU)(INT_PTR)IDCANCEL,g_instance,NULL);
        HWND done=CreateWindowExW(0,L"BUTTON",g_russian?L"Завершить":L"Complete",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            TransitionScale(304),TransitionScale(156),TransitionScale(112),TransitionScale(28),window,(HMENU)(INT_PTR)IDOK,g_instance,NULL);
        HWND close=CreateWindowExW(0,L"BUTTON",L"×",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            TransitionScale(398),TransitionScale(4),TransitionScale(24),TransitionScale(26),window,(HMENU)(INT_PTR)IDC_TRANSITION_CLOSE,g_instance,NULL);
        HWND controls[]={label,comment,cancel,done,close};
        for(int i=0;i<5;i++)SendMessageW(controls[i],WM_SETFONT,(WPARAM)dialog->font,TRUE);
        SendMessageW(remember,WM_SETFONT,(WPARAM)dialog->small_font,TRUE);
        SetWindowSubclass(cancel,TransitionButtonProcedure,1,0);SetWindowSubclass(done,TransitionButtonProcedure,1,0);
        SetWindowSubclass(close,TransitionButtonProcedure,1,0);
        SendMessageW(comment,EM_SETLIMITTEXT,2047,0);
        wchar_t saved[2048];if(NativeCompletionTemplateLoad(g_settings_path,g_snapshot.account,saved,_countof(saved))&&saved[0]){
            SetWindowTextW(comment,saved);SendMessageW(remember,BM_SETCHECK,BST_CHECKED,0);
        }
        EnableWindow(done,FALSE);SetWindowTheme(comment,g_dark?L"DarkMode_CFD":L"Explorer",NULL);
        SetWindowTheme(remember,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        BOOL dark=g_dark;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));return 0;
    }
    if(message==WM_COMMAND&&dialog){
        int id=LOWORD(wp),code=HIWORD(wp);
        if(id>IDC_TRANSITION_RATING&&id<IDC_TRANSITION_RATING+6&&code==BN_CLICKED){
            int score=id-IDC_TRANSITION_RATING;if(dialog->option_by_score[score]<0)return 0;
            dialog->selected_score=score;dialog->clicked_score=score;dialog->clicked_at=GetTickCount64();SetTimer(window,902,16,NULL);EnableWindow(GetDlgItem(window,IDOK),TRUE);
            InvalidateTransitionRatings(dialog);return 0;
        }
        if(id==IDOK){
            int score=dialog->selected_score,index=score>=1&&score<=5?dialog->option_by_score[score]:-1;
            if(index<0||index>=dialog->transition->rating_count){MessageBeep(MB_ICONINFORMATION);return 0;}
            wcscpy_s(dialog->option_id,_countof(dialog->option_id),dialog->transition->ratings[index].id);
            GetWindowTextW(GetDlgItem(window,IDC_TRANSITION_COMMENT),dialog->comment,_countof(dialog->comment));
            dialog->remember_comment=SendMessageW(GetDlgItem(window,IDC_TRANSITION_REMEMBER),BM_GETCHECK,0,0)==BST_CHECKED;
            if(SubmitCompletionEditor(dialog))return 0;
            NativeCompletionTemplateSave(g_settings_path,g_snapshot.account,dialog->remember_comment?dialog->comment:L"");
            dialog->accepted=TRUE;DestroyWindow(window);return 0;
        }
        if(id==IDCANCEL||id==IDC_TRANSITION_CLOSE){DestroyWindow(window);return 0;}
        if(id==IDC_TRANSITION_COMMENT&&code==EN_CHANGE)InvalidateRect(GetDlgItem(window,IDC_TRANSITION_COMMENT),NULL,FALSE);
    }
    if(message==WM_CLOSE){DestroyWindow(window);return 0;}
    if(message==WM_DPICHANGED&&dialog&&lp){LayoutTransitionInputDpi(dialog,HIWORD(wp),*(RECT*)lp);return 0;}
    if(message==WM_MOUSEMOVE&&dialog){dialog->keyboard=FALSE;TransitionRatingPointer(dialog,(POINT){(short)LOWORD(lp),(short)HIWORD(lp)});return 0;}
    if(message==WM_TIMER&&dialog){
        if(wp==901){POINT point;GetCursorPos(&point);ScreenToClient(window,&point);TransitionRatingPointer(dialog,point);if(!dialog->hover)KillTimer(window,901);return 0;}
        if(wp==902){InvalidateTransitionRatings(dialog);if(GetTickCount64()-dialog->clicked_at>=170){dialog->clicked_score=0;KillTimer(window,902);}return 0;}
    }
    if(message==WM_DRAWITEM&&dialog){DrawTransitionButton(dialog,(const DRAWITEMSTRUCT*)lp);return TRUE;}
    if(message==WM_DESTROY&&dialog){--g_completion_active_count;if(dialog->font)DeleteObject(dialog->font);if(dialog->small_font)DeleteObject(dialog->small_font);if(dialog->title_font)DeleteObject(dialog->title_font);dialog->font=dialog->small_font=dialog->title_font=NULL;dialog->window=NULL;return 0;}
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLOREDIT||message==WM_CTLCOLORBTN){
        HDC dc=(HDC)wp;BOOL edit=GetDlgCtrlID((HWND)lp)==IDC_TRANSITION_COMMENT;
        SetTextColor(dc,edit?TextColor():MutedColor());SetBkColor(dc,edit?PanelColor():PopoverColor());
        return (LRESULT)(edit?g_panel_brush:g_popover_brush);
    }
    if(message==WM_NCHITTEST){LRESULT hit=DefWindowProcW(window,message,wp,lp);if(hit==HTCLIENT){POINT point={(short)LOWORD(lp),(short)HIWORD(lp)};ScreenToClient(window,&point);if(point.y<TransitionScale(34)&&point.x<TransitionScale(398))return HTCAPTION;}return hit;}
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT&&dialog){
        PAINTSTRUCT paint;HDC dc=BeginPaint(window,&paint);RECT client;GetClientRect(window,&client);FillRect(dc,&client,g_popover_brush);
        RECT header={0,0,client.right,TransitionScale(34)};HBRUSH fill=CreateSolidBrush(PopoverHeaderColor());FillRect(dc,&header,fill);DeleteObject(fill);
        RECT stripe={TransitionScale(13),TransitionScale(10),TransitionScale(16),TransitionScale(24)};fill=CreateSolidBrush(AccentColor());FillRect(dc,&stripe,fill);DeleteObject(fill);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,TextColor());HGDIOBJ font=SelectObject(dc,dialog->title_font);
        RECT title={TransitionScale(24),0,TransitionScale(285),TransitionScale(34)};
        DrawTextW(dc,g_russian?L"Завершение задачи":L"Complete task",-1,&title,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,dialog->small_font);SetTextColor(dc,MutedColor());RECT key={TransitionScale(285),0,TransitionScale(387),TransitionScale(34)};
        DrawTextW(dc,dialog->key,-1,&key,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,font);
        HPEN border=CreatePen(PS_SOLID,1,PopoverBorderColor());HGDIOBJ pen=SelectObject(dc,border),brush=SelectObject(dc,GetStockObject(NULL_BRUSH));
        RoundRect(dc,0,0,client.right,client.bottom,TransitionScale(10),TransitionScale(10));
        SelectObject(dc,pen);DeleteObject(border);SelectObject(dc,g_panel_brush);border=CreatePen(PS_SOLID,1,BorderColor());SelectObject(dc,border);
        RoundRect(dc,TransitionScale(14),TransitionScale(80),TransitionScale(416),TransitionScale(144),TransitionScale(8),TransitionScale(8));
        SelectObject(dc,pen);SelectObject(dc,brush);DeleteObject(border);EndPaint(window,&paint);return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}
static LRESULT CALLBACK TransitionInputProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    TransitionInputDialog *dialog=message==WM_CREATE?(TransitionInputDialog*)((CREATESTRUCTW*)lp)->lpCreateParams:(TransitionInputDialog*)GetWindowLongPtrW(window,GWLP_USERDATA);
    UINT previous=g_transition_dpi;if(dialog)g_transition_dpi=dialog->dpi;
    LRESULT result=TransitionInputMessage(window,message,wp,lp);g_transition_dpi=previous;return result;
}

static HICON LoadAppIcon(BOOL small)
{
    int width=GetSystemMetrics(small?SM_CXSMICON:SM_CXICON);
    int height=GetSystemMetrics(small?SM_CYSMICON:SM_CYICON);
    HICON icon=(HICON)LoadImageW(g_instance,MAKEINTRESOURCEW(1),IMAGE_ICON,width,height,LR_SHARED);
    return icon?icon:LoadIconW(NULL,IDI_APPLICATION);
}

static HWND CreateTransitionInputWindow(TransitionInputDialog *dialog,const JiraTransitionItem *transition,const wchar_t *key,BOOL visible)
{
    if(!dialog||!transition||!transition->rating_field_id[0]||transition->rating_count<1)return NULL;
    memset(dialog,0,sizeof(*dialog));dialog->transition=transition;dialog->selected_score=-1;dialog->dpi=g_dpi;
    wcsncpy_s(dialog->key,_countof(dialog->key),key?key:L"",_TRUNCATE);
    const wchar_t *summary=NULL;
    for(int i=0;i<g_task_count;i++)if(!_wcsicmp(g_tasks[i].key,dialog->key)){summary=g_tasks[i].summary;break;}
    if(summary&&summary[0])swprintf(dialog->placeholder,_countof(dialog->placeholder),
        g_russian?L"Комментарий к задаче: %ls":L"Comment on task: %ls",summary);
    else wcscpy_s(dialog->placeholder,_countof(dialog->placeholder),g_russian?L"Комментарий к задаче…":L"Comment on task…");
    for(int i=0;i<6;i++)dialog->option_by_score[i]=-1;
    for(int i=0;i<transition->rating_count;i++){
        int score=RatingScoreForOption(transition->ratings[i].value,i);
        if(dialog->option_by_score[score]<0)dialog->option_by_score[score]=i;
    }
    WNDCLASSW wc={0};wc.style=CS_DROPSHADOW;wc.lpfnWndProc=TransitionInputProcedure;wc.hInstance=g_instance;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.hIcon=LoadAppIcon(FALSE);wc.lpszClassName=L"Task Manager.Transition Input";RegisterClassW(&wc);
    DWORD style=WS_POPUP|WS_CLIPCHILDREN,ex_style=WS_EX_TOOLWINDOW;
    RECT owner={0,0,TransitionScale(430),TransitionScale(194)};if(g_window&&IsWindow(g_window))GetWindowRect(g_window,&owner);
    RECT outer={0,0,TransitionScale(430),TransitionScale(194)};
    AdjustWindowRectExForDpi(&outer,style,FALSE,ex_style,g_dpi);
    int width=outer.right-outer.left,height=outer.bottom-outer.top,x=(owner.left+owner.right-width)/2,y=(owner.top+owner.bottom-height)/2;
    HMONITOR monitor=MonitorFromRect(&owner,MONITOR_DEFAULTTONEAREST);MONITORINFO info={sizeof(info)};
    if(GetMonitorInfoW(monitor,&info)){x=max(info.rcWork.left,min(x,info.rcWork.right-width));y=max(info.rcWork.top,min(y,info.rcWork.bottom-height));}
    HWND window=CreateWindowExW(ex_style,wc.lpszClassName,g_russian?APP_TITLE L" · Завершение задачи":APP_TITLE L" · Complete task",
        style,x,y,width,height,g_window,NULL,g_instance,dialog);
    if(window){HRGN region=CreateRoundRectRgn(0,0,width+1,height+1,TransitionScale(10),TransitionScale(10));if(region&&!SetWindowRgn(window,region,FALSE))DeleteObject(region);}
    if(window&&visible){ShowWindow(window,SW_SHOW);SetForegroundWindow(window);SetFocus(GetDlgItem(window,IDC_TRANSITION_COMMENT));}
    return window;
}

#include "native_completion_ui.h"

static void DrawNativeMenuItem(const DRAWITEMSTRUCT *draw)
{
    PopupItem *item=(PopupItem*)draw->itemData;if(!item)return;
    RECT rect=draw->rcItem;
    COLORREF background=(draw->itemState&ODS_SELECTED)?(g_dark?RGB(45,59,77):RGB(227,238,250)):PanelColor();
    HBRUSH brush=CreateSolidBrush(background);FillRect(draw->hDC,&rect,brush);DeleteObject(brush);
    if(item->separator){
        brush=CreateSolidBrush(BorderColor());RECT line={rect.left+D(8),(rect.top+rect.bottom)/2,rect.right-D(8),(rect.top+rect.bottom)/2+1};
        FillRect(draw->hDC,&line,brush);DeleteObject(brush);return;
    }
    COLORREF color=item->disabled?MutedColor():TextColor();
    HGDIOBJ font=SelectObject(draw->hDC,g_font);SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,color);
    if(item->checked){
        HPEN pen=CreatePen(PS_SOLID,max(1,D(1)),color);HGDIOBJ previous=SelectObject(draw->hDC,pen);
        int x=rect.left+D(9),y=(rect.top+rect.bottom)/2;POINT check[]={{x,y},{x+D(3),y+D(3)},{x+D(8),y-D(4)}};
        Polyline(draw->hDC,check,3);SelectObject(draw->hDC,previous);DeleteObject(pen);
    }
    rect.left+=D(item->plain?10:28);rect.right-=D(10);DrawTextW(draw->hDC,item->text,-1,&rect,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(draw->hDC,font);
}

static void ShowStatusMenu(int task_index, POINT screen_point)
{
    if (task_index < 0 || task_index >= g_task_count) return;
    StartJiraJob(1,g_tasks[task_index].key,NULL,screen_point);
}

static void ShowFilterMenu(void)
{
    if(g_filter_menu_open)return;
    HMENU menu = CreateNativeMenu();
    for (int i = 0; i < g_status_count; ++i) {
        int count=0;
        for(int j=0;j<g_task_count;j++){
            if(!TaskInTab(&g_tasks[j],g_tab))continue;
            if(g_tasks[j].status==i)count++;
        }
        if(!count)continue;
        wchar_t label[96];swprintf(label,96,L"%ls  ·  %d",StatusName((TaskStatus)i),count);
        UINT flags = MF_STRING | ((g_filter_masks[ActiveFilterIndex()] & (1ull << i)) ? MF_CHECKED : MF_UNCHECKED);
        AddNativeMenuItem(menu, flags, IDM_FILTER_BASE + i, label);
    }
    RECT button_rect;
    GetWindowRect(g_filter, &button_rect);
    g_filter_menu_open=TRUE;
    int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN,
        button_rect.right, button_rect.bottom, 0, g_window, NULL);
    g_filter_menu_open=FALSE;
    POINT cursor;GetCursorPos(&cursor);
    if(!command&&PtInRect(&button_rect,cursor))g_filter_dismissed_tick=GetTickCount();
    DestroyNativeMenu(menu);
    if (command >= IDM_FILTER_BASE && command < IDM_FILTER_BASE + g_status_count) {
        int status = command - IDM_FILTER_BASE;
        g_activity_reveal_key[0]=0;
        g_filter_masks[ActiveFilterIndex()] ^= 1ull << status;
        RefreshTaskList();
    }
}

static int TaskByKey(const wchar_t *key)
{
    for(int i=0;i<g_task_count;i++)if(!_wcsicmp(g_tasks[i].key,key))return i;return -1;
}

static BOOL EnsureTaskNoteReadable(TaskItem *task)
{
    if(!task->note_load_failed)return TRUE;
    wchar_t *text=NULL;
    if(NativeNoteLoadAllocated(g_settings_path,g_snapshot.account,task->key,&text)){
        free(task->local_note);task->local_note=text;task->note_load_failed=FALSE;return TRUE;
    }
    MessageBoxW(g_window,g_russian?L"Не удалось прочитать заметку на этом компьютере. Проверьте доступ к папке данных и попробуйте снова. Сохранённый текст не изменён.":
        L"Could not read the note on this computer. Check access to the data folder and try again. The saved text has not changed.",APP_TITLE,MB_OK|MB_ICONWARNING);
    return FALSE;
}

static BOOL CommitNoteEdit(BOOL save)
{
    if(!g_editing_note)return TRUE;
    wchar_t *text=ReadNoteEditText(g_note_edit);
    // Disarm focus notifications while the save or error dialog runs.
    g_editing_note=FALSE;
    BOOL stored=text&&NativeNoteSave(g_settings_path,g_snapshot.account,g_note_key,save?text:g_note_original);
    if(!stored){
        DWORD error=GetLastError();wchar_t details[80];
        swprintf(details,_countof(details),L"error=%lu",(unsigned long)error);
        NativeLifecycleEvent(&g_lifecycle,L"note_save_failed",details);
        MessageBoxW(g_window,g_russian?L"Не удалось сохранить заметку на этом компьютере. Текст остался в редакторе; проверьте доступ к папке данных и повторите сохранение.":L"Could not save the note on this computer. The text remains in the editor; check access to the data folder and try again.",APP_TITLE,MB_OK|MB_ICONWARNING);
        g_editing_note=TRUE;
        free(text);SetFocus(g_note_edit);return FALSE;
    }
    ShowWindow(g_note_edit,SW_HIDE);
    int index=TaskByKey(g_note_key);
    if(save&&index>=0&&stored){
        free(g_tasks[index].local_note);g_tasks[index].local_note=text;text=NULL;
    }
    free(text);free(g_note_original);g_note_original=NULL;
    g_note_key[0]=0;RefreshTaskList();return TRUE;
}

static void BeginNoteEdit(int row,int task_index)
{
    if(g_comments_mode!=2||row<0||task_index<0||task_index>=g_task_count)return;
    if(!CommitNoteEdit(TRUE))return;TaskItem *task=&g_tasks[task_index];
    if(!EnsureTaskNoteReadable(task))return;
    RECT cell;if(!ListView_GetSubItemRect(g_list,row,COMMENTS_COLUMN,LVIR_BOUNDS,&cell))return;
    free(g_note_original);g_note_original=DuplicateWide(task->local_note?task->local_note:L"");
    if(!g_note_original)return;
    wcscpy_s(g_note_key,_countof(g_note_key),task->key);SetWindowTextW(g_note_edit,task->local_note?task->local_note:L"");
    MoveWindow(g_note_edit,cell.left+D(2),cell.top+D(2),max(1,cell.right-cell.left-D(4)),max(1,cell.bottom-cell.top-D(4)),TRUE);
    g_editing_note=TRUE;ShowWindow(g_note_edit,SW_SHOW);SetFocus(g_note_edit);SendMessageW(g_note_edit,EM_SETSEL,0,-1);
}

static void ApplyCommentsMode(int mode)
{
    if(mode<0||mode>2||mode==g_comments_mode)return;
    if(!CommitNoteEdit(TRUE))return;
    RECT window;GetWindowRect(g_window,&window);
    if(!g_comments_mode&&mode&&!(g_footer_deferred_width||g_window_expand_target))
        g_compact_width_dip=MulDiv(window.right-window.left,96,(int)g_dpi);
    if(mode)g_comments_visual_mode=mode;
    g_comments_mode=mode;SaveSettings();
    int desired=CommentsWindowTargetWidth(mode);
    BOOL shrinking=desired<window.right-window.left;
    RECT client;GetClientRect(g_window,&client);
    BOOL footer_fits_compact=shrinking&&!FooterShrinkNeedsDeferral(desired,window.right-window.left,client.right,g_footer_right);
    g_window_expand_target=desired>window.right-window.left?desired:0;
    g_footer_hold_during_resize=footer_fits_compact;
    if(CursorInFooterGroup()&&!footer_fits_compact){
        g_footer_pinned=TRUE;g_footer_animating=FALSE;
        g_footer_deferred_width=shrinking?desired:0;
        SetTimer(g_window,6,20,NULL);
    }else{
        g_footer_pinned=FALSE;g_footer_animating=TRUE;
        g_footer_deferred_width=shrinking?desired:0;
    }
    SetTimer(g_window,6,20,NULL);
    UpdateColumnLabels();RefreshTaskList();UpdateTooltips();InvalidateRect(g_comments,NULL,TRUE);
}

static void ToggleLocalNotesForTask(int task_index)
{
    if(task_index<0||task_index>=g_task_count)return;TaskItem *task=&g_tasks[task_index];
    if(g_comments_mode==2){
        if(g_note_mode_anchor_key[0]&&!_wcsicmp(task->key,g_note_mode_anchor_key)){
            if(!CommitNoteEdit(TRUE))return;
            int target=g_note_return_mode==1?1:0;g_note_mode_anchor_key[0]=0;ApplyCommentsMode(target);return;
        }
        for(int row=0;row<ListView_GetItemCount(g_list);row++)if(TaskIndexAtRow(row)==task_index){
            BeginNoteEdit(row,task_index);break;
        }
        return;
    }
    if(!task->local_note||!task->local_note[0])return;
    g_note_return_mode=g_comments_mode;wcsncpy_s(g_note_mode_anchor_key,_countof(g_note_mode_anchor_key),task->key,_TRUNCATE);
    ApplyCommentsMode(2);
}

#include "native_task_marks_ui.h"

static void ShowTaskContextMenu(POINT screen_point)
{
    int row=-1;
    if(screen_point.x==-1&&screen_point.y==-1){
        row=ListView_GetNextItem(g_list,-1,LVNI_FOCUSED);
        if(row<0){
            if(g_reported_scope){
                RECT header;GetWindowRect(ListView_GetHeader(g_list),&header);
                ShowTaskListBackgroundMenu((POINT){header.left+D(12),header.bottom+D(6)});
            }
            return;
        }
        RECT item;if(!ListView_GetItemRect(g_list,row,&item,LVIR_BOUNDS))return;
        screen_point=(POINT){item.left+D(20),item.top+(item.bottom-item.top)/2};
        ClientToScreen(g_list,&screen_point);
    }else{
        POINT client=screen_point;ScreenToClient(g_list,&client);
        LVHITTESTINFO hit={0};hit.pt=client;
        row=ListView_SubItemHitTest(g_list,&hit);
        if(row<0){
            RECT content,head;GetClientRect(g_list,&content);
            GetWindowRect(ListView_GetHeader(g_list),&head);MapWindowPoints(NULL,g_list,(POINT*)&head,2);
            content.top=head.bottom;
            if(PtInRect(&content,client))ShowTaskListBackgroundMenu(screen_point);
            return;
        }
    }
    int task_index=TaskIndexAtRow(row);
    if(task_index<0)return;
    TaskDimmingSyncIdentity();
    TaskMarkTarget target=TaskMarkCapture(row);
    BOOL group=target.keys.count>1;
    g_context_task=task_index;InvalidateRect(g_list,NULL,FALSE);UpdateWindow(g_list);
    wchar_t key[80];wcscpy_s(key,_countof(key),g_tasks[task_index].key);
    /* The popup runs a nested message loop; refresh may replace task storage. */
    wchar_t *summary=DuplicateWide(g_tasks[task_index].summary?g_tasks[task_index].summary:L"");
    wchar_t base[768],url[1024];
    BOOL has_url=JiraGetUrl(base,_countof(base))&&BuildTaskUrl(base,key,url,_countof(url));
    BOOL has_note=g_tasks[task_index].local_note&&g_tasks[task_index].local_note[0];
    BOOL has_comments=g_tasks[task_index].latest_comment_id&&g_tasks[task_index].latest_comment_id[0];
    wchar_t folder_setting[17];
    BOOL folder_allowed=!group&&TaskFolderSettingKey(key,folder_setting);
    BOOL has_folder=folder_allowed&&TaskFolderPath(&g_tasks[task_index]);
    ULONGLONG bookmark_identity=g_bookmark_identity_generation;
    ULONGLONG dimming_identity=g_dimmed_generation;
    HMENU menu=CreateNativeMenu();
    MENUINFO layout={0};layout.cbSize=sizeof(layout);layout.fMask=MIM_STYLE;layout.dwStyle=MNS_NOCHECK;
    SetMenuInfo(menu,&layout);
    AddNativeMenuItem(menu,MF_STRING|(group?MF_GRAYED:0),IDM_TASK_NOTE,
        has_note?(g_russian?L"Изменить заметку":L"Edit note"):(g_russian?L"Добавить заметку":L"Add note"));
    AddNativeMenuItem(menu,MF_STRING|(group?MF_GRAYED:0),IDM_TASK_COMMENTS,
        has_comments?(g_russian?L"Комментарии Jira…":L"Jira comments…"):(g_russian?L"Написать Jira комментарий":L"Add comment"));
    if(folder_allowed){
        AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
        if(has_folder)AddNativeMenuItem(menu,MF_STRING,IDM_TASK_FOLDER_OPEN,g_russian?L"Открыть папку":L"Open folder");
        AddNativeMenuItem(menu,MF_STRING,IDM_TASK_FOLDER_PICK,has_folder?(g_russian?L"Заменить папку…":L"Replace folder…"):
            (g_russian?L"Привязать папку…":L"Link folder…"));
        if(has_folder&&!g_tasks[task_index].folder_automatic)AddNativeMenuItem(menu,MF_STRING,IDM_TASK_FOLDER_CLEAR,g_russian?L"Убрать ярлык папки":L"Remove folder shortcut");
    }
    AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
    const NativeTaskMarkStore stores[]={TASK_MARK_PINNED,TASK_MARK_DIMMED,TASK_MARK_BOOKMARKS};
    const UINT commands[]={IDM_TASK_PIN,IDM_TASK_DIM,IDM_TASK_BOOKMARK};
    for(int i=0;i<_countof(stores);i++){
        int eligible,marked=TaskMarkCounts(stores[i],&target,&eligible);
        AddNativeMenuItem(menu,MF_STRING|(eligible?0:MF_GRAYED),commands[i],TaskMarkLabel(stores[i],eligible&&marked==eligible));
    }
    AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
    AddNativeMenuItem(menu,MF_STRING|(summary&&!group?0:MF_GRAYED),IDM_TASK_COPY_TITLE,
        g_russian?L"Копировать название":L"Copy task title");
    AddNativeMenuItem(menu,MF_STRING|(has_url&&!group?0:MF_GRAYED),IDM_TASK_COPY_LINK,
        g_russian?L"Копировать ссылку":L"Copy task link");
    MarkNativeMenuPlain(menu);
    SetForegroundWindow(g_window);
    int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,
        screen_point.x,screen_point.y,0,g_window,NULL);
    DestroyNativeMenu(menu);
    g_context_task=-1;InvalidateRect(g_list,NULL,FALSE);
    for(int i=0;i<_countof(commands);i++)if(command==commands[i]){
        if(group||stores[i]==TASK_MARK_PINNED)TaskMarkToggle(stores[i],&target);
        else if(command==IDM_TASK_DIM){TaskDimmingSyncIdentity();if(dimming_identity==g_dimmed_generation)TaskDimmingToggle(key);}
        else if(bookmark_identity==g_bookmark_identity_generation)BookmarkToggleTask(key);
        free(target.keys.keys);free(summary);return;
    }
    free(target.keys.keys);
    if(group){free(summary);return;}
    if(command==IDM_TASK_COPY_TITLE||command==IDM_TASK_COPY_LINK){
        const wchar_t *text=command==IDM_TASK_COPY_TITLE?summary:(has_url?url:NULL);
        if(text&&!CopyTextToClipboard(text))MessageBoxW(g_window,
            g_russian?L"Не удалось скопировать в буфер обмена. Повторите попытку.":L"Could not copy to the clipboard. Please try again.",
            APP_TITLE,MB_OK|MB_ICONWARNING);
        free(summary);return;
    }
    free(summary);
    if(command==IDM_TASK_FOLDER_OPEN||command==IDM_TASK_FOLDER_PICK||command==IDM_TASK_FOLDER_CLEAR){
        if(!folder_allowed||bookmark_identity!=g_bookmark_identity_generation)return;
        if(command==IDM_TASK_FOLDER_OPEN)OpenTaskFolder(TaskByKey(key));
        if(command==IDM_TASK_FOLDER_PICK)PickTaskFolder(key,bookmark_identity,screen_point);
        if(command==IDM_TASK_FOLDER_CLEAR&&!SaveTaskFolder(key,NULL))TaskFolderSaveError();
        return;
    }
    if(command!=IDM_TASK_NOTE&&command!=IDM_TASK_COMMENTS)return;
    task_index=TaskByKey(key);if(task_index<0)return;
    MarkTaskSeen(task_index);
    for(int i=0;i<ListView_GetItemCount(g_list);i++)if(TaskIndexAtRow(i)==task_index){
        ListView_EnsureVisible(g_list,i,FALSE);
        int kind=command==IDM_TASK_NOTE?2:1;RECT anchor;
        if(TaskPopoverAnchorForRow(i,kind,&anchor))OpenTaskPopover(task_index,kind,anchor);
        break;
    }
}

static int NextCommentsMode(int mode)
{
    return mode==0?1:mode==1?2:0;
}

static void CycleCommentsMode(void)
{
    if(!CommitNoteEdit(TRUE))return;
    g_note_mode_anchor_key[0]=0;
    ApplyCommentsMode(NextCommentsMode(g_comments_mode));
}

static LRESULT CALLBACK NoteEditProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    if(message==WM_GETDLGCODE)return DLGC_WANTALLKEYS;
    if(message==WM_KEYDOWN&&wp==VK_RETURN){if(CommitNoteEdit(TRUE))SetFocus(g_list);return 0;}
    if(message==WM_KEYDOWN&&wp==VK_ESCAPE){if(CommitNoteEdit(FALSE))SetFocus(g_list);return 0;}
    if(message==WM_KILLFOCUS&&g_editing_note){CommitNoteEdit(TRUE);return 0;}
    return DefSubclassProc(window,message,wp,lp);
}

static TaskPopover *EnterPopoverContext(TaskPopover *popover)
{
    TaskPopover *previous=g_active_popover;
    g_active_popover=popover;
    popover->callback_depth++;
    return previous;
}

static void LeavePopoverContext(TaskPopover *popover,TaskPopover *previous)
{
    popover->callback_depth--;
    g_active_popover=previous==popover&&popover->retired?&g_attached_popover:previous;
    if(popover->retired&&popover->callback_depth==0&&popover!=&g_attached_popover)free(popover);
}

static TaskPopover *PopoverForChild(HWND window)
{
    HWND parent=GetParent(window);
    TaskPopover *popover=parent?(TaskPopover*)GetWindowLongPtrW(parent,GWLP_USERDATA):NULL;
    return popover?popover:&g_attached_popover;
}

static BOOL HandleTaskPopoverDialogMessage(MSG *message)
{
    if(!message||!message->hwnd)return FALSE;
    HWND attached=g_attached_popover.window;
    if(attached&&(message->hwnd==attached||IsChild(attached,message->hwnd)))
        return IsDialogMessageW(attached,message);
    for(TaskPopover *item=g_detached_popovers;item;item=item->next)
        if(item->window&&(message->hwnd==item->window||IsChild(item->window,message->hwnd)))
            return IsDialogMessageW(item->window,message);
    return FALSE;
}

static void UnlinkDetachedPopover(TaskPopover *popover)
{
    TaskPopover **link=&g_detached_popovers;
    while(*link&&*link!=popover)link=&(*link)->next;
    if(*link==popover)*link=popover->next;
    popover->next=NULL;
}

static void UpdateNoteScroll(void)
{
    if(g_popover.kind!=2||!g_popover.input||g_popover.updating_scroll)return;
    g_popover.updating_scroll=TRUE;
    int first=(int)SendMessageW(g_popover.input,EM_GETFIRSTVISIBLELINE,0,0);
    /* Measure the wrapped lines at full width, including when an old bar is
       visible. Otherwise that bar can itself cause the last line to overflow. */
    ShowScrollBar(g_popover.input,SB_VERT,FALSE);
    RECT format;SendMessageW(g_popover.input,EM_GETRECT,0,(LPARAM)&format);
    HDC dc=GetDC(g_popover.input);
    if(dc){
        HFONT font=(HFONT)SendMessageW(g_popover.input,WM_GETFONT,0,0);
        HGDIOBJ previous=font?SelectObject(dc,font):NULL;TEXTMETRICW metrics={0};GetTextMetricsW(dc,&metrics);
        if(previous)SelectObject(dc,previous);ReleaseDC(g_popover.input,dc);
        int lines=(int)SendMessageW(g_popover.input,EM_GETLINECOUNT,0,0);
        BOOL needs_scroll=lines>max(1,(format.bottom-format.top)/max(1,metrics.tmHeight));
        if(needs_scroll){
            ShowScrollBar(g_popover.input,SB_VERT,TRUE);
            int current=(int)SendMessageW(g_popover.input,EM_GETFIRSTVISIBLELINE,0,0);
            if(current!=first)SendMessageW(g_popover.input,EM_LINESCROLL,0,first-current);
        }
    }
    g_popover.updating_scroll=FALSE;
}

static LRESULT PopoverEditProcedureInner(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    if(message==WM_GETDLGCODE&&lp){
        const MSG *key=(const MSG*)lp;
        if(key->message==WM_KEYDOWN&&(key->wParam==VK_RETURN||key->wParam==VK_ESCAPE))
            return DefSubclassProc(window,message,wp,lp)|DLGC_WANTMESSAGE;
    }
    if(message==WM_KEYDOWN&&wp==VK_ESCAPE){PostMessageW(g_popover.window,WM_CLOSE,0,0);return 0;}
    if(message==WM_KEYDOWN&&wp==VK_RETURN&&(GetKeyState(VK_CONTROL)&0x8000)&&g_popover.kind==1){
        PostMessageW(g_popover.window,WM_COMMAND,IDC_POPOVER_SEND,0);return 0;
    }
    LRESULT result=DefSubclassProc(window,message,wp,lp);
    if(g_popover.kind==2&&window==g_popover.input&&
        (message==WM_SIZE||message==WM_SETFONT||message==WM_SETTEXT||message==EM_REPLACESEL||message==EM_UNDO||message==WM_UNDO))
        UpdateNoteScroll();
    if(message==WM_PAINT&&g_popover.kind==1&&window==g_popover.input&&GetWindowTextLengthW(window)==0){
        HDC dc=GetDC(window);if(dc){
            RECT rect;GetClientRect(window,&rect);rect.left+=D(8);rect.top+=D(4);
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,MutedColor());
            HGDIOBJ previous=SelectObject(dc,g_small_font);
            DrawTextW(dc,g_russian?L"Написать комментарий…":L"Write a comment…",-1,&rect,DT_LEFT|DT_TOP|DT_SINGLELINE);
            SelectObject(dc,previous);ReleaseDC(window,dc);
        }
    }
    return result;
}

static LRESULT CALLBACK PopoverEditProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    TaskPopover *popover=PopoverForChild(window),*previous=EnterPopoverContext(popover);
    LRESULT result=PopoverEditProcedureInner(window,message,wp,lp,id,data);
    LeavePopoverContext(popover,previous);return result;
}

static void CloseTaskPopover(void)
{
    if(!g_popover.window)return;
    if(g_popover.kind==2&&g_popover.note_save_failed)return;
    if(g_comment_load_generation&&g_comment_load_generation==g_popover.generation)InterlockedExchange(&g_comment_load_cancelled,1);
    TaskPopover *closing=g_active_popover;
    if(g_popover.title_tip){DestroyWindow(g_popover.title_tip);g_popover.title_tip=NULL;}
    HWND window=g_popover.window;g_popover.window=NULL;
    DestroyWindow(window);JiraFreeComments(&g_popover.comments);
    if(closing==&g_attached_popover){
        int depth=closing->callback_depth;
        ZeroMemory(closing,sizeof(*closing));closing->callback_depth=depth;
    }else{
        UnlinkDetachedPopover(closing);closing->retired=TRUE;
        if(closing->callback_depth==0){g_active_popover=&g_attached_popover;free(closing);}
    }
    if(g_window&&g_settings){RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);}
    if(g_list)InvalidateRect(g_list,NULL,FALSE);
}

static void FormatCommentDate(const wchar_t *created,wchar_t *date,size_t capacity)
{
    if(wcslen(created)>=16)
        swprintf(date,capacity,L"%.2ls.%.2ls.%.4ls  %.2ls:%.2ls",
            created+8,created+5,created,created+11,created+14);
    else wcsncpy_s(date,capacity,created,_TRUNCATE);
}
#include "native_image_viewer.h"

static int CommentTextHeight(HDC dc,const JiraComment *item,int list_width)
{
    if(!item->body[0]&&item->image_count)return 0;
    RECT measured={0,0,max(D(30),list_width-D(63)),0};HGDIOBJ old=SelectObject(dc,g_font);
    DrawTextW(dc,item->body[0]?item->body:L" ",-1,&measured,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);SelectObject(dc,old);return measured.bottom;
}
static SIZE CommentImagePixelSize(const JiraCommentImage *image,int width)
{
    int maximum=max(1,min(width-D(8),D(320)));
    if(!image->image||!image->image->thumbnail.width||!image->image->thumbnail.height)return (SIZE){maximum,D(15)};
    const NativeImageBitmap *bitmap=&image->image->thumbnail;
    /* Round the secondary bound upward. Rounding both down can make a 1-pixel
       portrait refit shorter and acquire a large centered gap in NativeImageDraw. */
    if((ULONGLONG)maximum*bitmap->height<=(ULONGLONG)D(160)*bitmap->width)
        return (SIZE){maximum,max(1,(int)(((ULONGLONG)bitmap->height*maximum+bitmap->width-1)/bitmap->width))};
    return (SIZE){max(1,(int)(((ULONGLONG)bitmap->width*D(160)+bitmap->height-1)/bitmap->height)),D(160)};
}
static int CommentImageHeight(const JiraCommentImage *image,int width){return CommentImagePixelSize(image,width).cy+D(25);}
static RECT CommentImageSlotRect(const JiraCommentImage *image,int left,int top,int width){
    SIZE pixels=CommentImagePixelSize(image,width);int card_width=min(width,max(D(96),pixels.cx+D(8)));
    return (RECT){left,top,left+card_width,top+pixels.cy+D(25)};
}
static int CommentImagesTop(HDC dc,const JiraComment *item,int width,int top){
    return top+D(31)+CommentTextHeight(dc,item,width)+D(item->body[0]?8:4);
}
static RECT CommentAuthorRect(HDC dc,const JiraComment *item,int width,int top)
{
    const wchar_t *name=item->author[0]?item->author:(g_russian?L"Пользователь Jira":L"Jira user");
    SIZE size={0};HGDIOBJ old=SelectObject(dc,g_bold_font);GetTextExtentPoint32W(dc,name,(int)wcslen(name),&size);SelectObject(dc,old);
    int own=JiraCommentIsOwn(item,&g_snapshot)?D(31):0;
    RECT rect={D(49),top+D(6),max(D(69),min(width-D(14)-D(105)-own-D(8),D(49)+size.cx+D(2))),top+D(28)};return rect;
}

static int CommentCardHeight(HDC dc,const JiraComment *item,int list_width)
{
    int height=item->image_count?CommentImagesTop(dc,item,list_width,0)+D(8):max(D(61),CommentTextHeight(dc,item,list_width)+D(42));
    for(int image=0;image<item->image_count;image++)height+=CommentImageHeight(&item->images[image],max(D(30),list_width-D(63)))+D(8);
    return height;
}

static int CommentContentHeight(HDC dc,int width)
{
    if(g_popover.loading||g_popover.comments.count==0)return 0;
    int height=D(8);
    if(g_popover.error[0])height+=D(54);
    for(int i=0;i<g_popover.comments.count;i++)
        height+=CommentCardHeight(dc,&g_popover.comments.items[i],width);
    return height+D(2);
}

static void UpdateCommentScroll(void)
{
    if(!g_popover.text||g_popover.kind!=1||g_popover.updating_scroll)return;
    g_popover.updating_scroll=TRUE;
    RECT client;GetClientRect(g_popover.text,&client);
    HDC dc=GetDC(g_popover.text);
    if(dc){
        int content=CommentContentHeight(dc,client.right);
        BOOL needs_scroll=content>client.bottom;
        BOOL visible=(GetWindowLongPtrW(g_popover.text,GWL_STYLE)&WS_VSCROLL)!=0;
        if(visible!=needs_scroll)ShowScrollBar(g_popover.text,SB_VERT,needs_scroll);
        GetClientRect(g_popover.text,&client);
        content=CommentContentHeight(dc,client.right);
        g_popover.comment_scroll_max=max(0,content-client.bottom);
        g_popover.comment_scroll=min(g_popover.comment_scroll,g_popover.comment_scroll_max);
        SCROLLINFO scroll={sizeof(scroll),SIF_RANGE|SIF_PAGE|SIF_POS,0,max(0,content-1),
            (UINT)max(1,client.bottom),g_popover.comment_scroll,0};
        SetScrollInfo(g_popover.text,SB_VERT,&scroll,!g_popover.resizing);
        ReleaseDC(g_popover.text,dc);
    }
    g_popover.updating_scroll=FALSE;
    InvalidateRect(g_popover.text,NULL,FALSE);
}

static void PaintCommentList(HWND window,HDC dc,RECT client)
{
    FillRect(dc,&client,g_popover_brush);
    SetBkMode(dc,TRANSPARENT);
    if(g_popover.loading||g_popover.comments.count==0){
        const wchar_t *message=g_popover.loading?(g_russian?L"Загрузка комментариев…":L"Loading comments…"):
            g_popover.error[0]?g_popover.error:(g_russian?L"Комментариев пока нет":L"No comments yet");
        SetTextColor(dc,g_popover.error[0]&&!g_popover.loading?
            (g_dark?RGB(255,177,146):RGB(157,64,38)):MutedColor());
        HGDIOBJ old=SelectObject(dc,g_font);
        RECT empty={D(18),D(18),client.right-D(18),client.bottom-D(18)};
        DrawTextW(dc,message,-1,&empty,DT_CENTER|DT_VCENTER|DT_WORDBREAK|DT_NOPREFIX);
        SelectObject(dc,old);return;
    }
    int y=D(8)-g_popover.comment_scroll;
    if(g_popover.error[0]){
        RECT warning={D(10),y,client.right-D(10),y+D(46)};
        HBRUSH brush=CreateSolidBrush(g_dark?RGB(65,43,38):RGB(255,240,235));
        FillRect(dc,&warning,brush);DeleteObject(brush);
        SetTextColor(dc,g_dark?RGB(255,177,146):RGB(157,64,38));
        HGDIOBJ font=SelectObject(dc,g_small_font);
        InflateRect(&warning,-D(9),-D(4));
        DrawTextW(dc,g_popover.error,-1,&warning,DT_LEFT|DT_VCENTER|DT_WORDBREAK|DT_NOPREFIX);
        SelectObject(dc,font);y+=D(54);
    }
    for(int i=0;i<g_popover.comments.count;i++){
        const JiraComment *item=&g_popover.comments.items[i];
        int height=CommentCardHeight(dc,item,client.right),top=y;y+=height;
        if(y<0||top>client.bottom)continue;
        BOOL own=JiraCommentIsOwn(item,&g_snapshot);
        /* Authorship is metadata, not unread activity: keep the feed neutral. */
        int avatar_x=D(10),avatar_y=top+D(8),text_x=D(49),text_right=client.right-D(14);
        COLORREF avatar_color=g_dark?RGB(48,53,60):RGB(232,236,242);
        COLORREF avatar_text=MutedColor();
        HBRUSH avatar_brush=CreateSolidBrush(avatar_color);HGDIOBJ old_brush=SelectObject(dc,avatar_brush);
        HGDIOBJ old_pen=SelectObject(dc,GetStockObject(NULL_PEN));
        Ellipse(dc,avatar_x,avatar_y,avatar_x+D(28),avatar_y+D(28));
        SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(avatar_brush);
        const wchar_t *name=item->author[0]?item->author:(g_russian?L"Пользователь Jira":L"Jira user");
        wchar_t initials[3]={name[0]?name[0]:L'J',0,0};
        SetTextColor(dc,avatar_text);HGDIOBJ old_font=SelectObject(dc,g_bold_font);
        RECT avatar={avatar_x,avatar_y,avatar_x+D(28),avatar_y+D(28)};
        if(item->avatar){int saved=SaveDC(dc);HRGN clip=CreateEllipticRgn(avatar.left,avatar.top,avatar.right,avatar.bottom);ExtSelectClipRgn(dc,clip,RGN_AND);NativeImageDraw(dc,&item->avatar->thumbnail,avatar);DeleteObject(clip);RestoreDC(dc,saved);}
        else DrawTextW(dc,initials,-1,&avatar,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        SetTextColor(dc,item->profile_url[0]?AccentColor():TextColor());
        int own_space=own?D(31):0;
        RECT author=CommentAuthorRect(dc,item,client.right,top);int author_right=author.right;
        DrawTextW(dc,name,-1,&author,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        if(g_popover.hover_author==i+1&&item->profile_url[0]){HPEN pen=CreatePen(PS_SOLID,1,AccentColor());HGDIOBJ previous=SelectObject(dc,pen);MoveToEx(dc,author.left,author.bottom-D(3),NULL);LineTo(dc,author.right,author.bottom-D(3));SelectObject(dc,previous);DeleteObject(pen);}
        SelectObject(dc,g_small_font);SetTextColor(dc,MutedColor());
        if(own){
            RECT badge={author_right+D(7),top+D(6),author_right+D(31),top+D(28)};
            DrawTextW(dc,g_russian?L"Вы":L"You",-1,&badge,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        }
        wchar_t date[48]=L"";FormatCommentDate(item->created,date,_countof(date));
        RECT date_rect={author_right+own_space+D(7),top+D(6),text_right,top+D(28)};
        DrawTextW(dc,date,-1,&date_rect,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        SelectObject(dc,g_font);SetTextColor(dc,TextColor());
        RECT body={text_x,top+D(31),text_right,top+D(31)+CommentTextHeight(dc,item,client.right)};
        DrawTextW(dc,item->body,-1,&body,DT_LEFT|DT_TOP|DT_WORDBREAK|DT_NOPREFIX);
        int image_top=CommentImagesTop(dc,item,client.right,top);
        for(int image_index=0;image_index<item->image_count;image_index++){
            const JiraCommentImage *image=&item->images[image_index];int slot_height=CommentImageHeight(image,text_right-text_x);
            RECT slot=CommentImageSlotRect(image,text_x,image_top,text_right-text_x);HBRUSH edge=CreateSolidBrush(BorderColor());FrameRect(dc,&slot,edge);DeleteObject(edge);
            SIZE pixel_size=CommentImagePixelSize(image,text_right-text_x);
            RECT pixels={slot.left+D(4),slot.top+D(4),slot.left+D(4)+pixel_size.cx,slot.top+D(4)+pixel_size.cy};
            if(image->image)NativeImageDraw(dc,&image->image->thumbnail,pixels);
            else{SetTextColor(dc,MutedColor());const wchar_t *message=image->error==2?(g_russian?L"Изображение слишком большое":L"Image too large"):
                image->error==3?(g_russian?L"Внешнее изображение не загружается":L"External image is not loaded"):
                image->error==5?(g_russian?L"Достигнут лимит изображений":L"Image limit reached"):
                (g_russian?L"Изображение недоступно":L"Image unavailable");DrawTextW(dc,message,-1,&pixels,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);}
            RECT caption={slot.left+D(5),slot.bottom-D(20),slot.right-D(5),slot.bottom-D(2)};SelectObject(dc,g_small_font);SetTextColor(dc,MutedColor());DrawTextW(dc,image->filename,-1,&caption,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,g_font);SetTextColor(dc,TextColor());
            image_top+=slot_height+D(8);
        }
        SelectObject(dc,old_font);
        if(i<g_popover.comments.count-1){HBRUSH line=CreateSolidBrush(BorderColor());RECT rule={text_x,y-1,text_right,y};FillRect(dc,&rule,line);DeleteObject(line);}
    }
    (void)window;
}
static int CommentMediaHit(HWND window,POINT point,JiraCommentImage **image)
{
    if(image)*image=NULL;if(g_popover.loading)return 0;RECT client;GetClientRect(window,&client);HDC dc=GetDC(window);if(!dc)return 0;
    int top=D(8)-g_popover.comment_scroll+(g_popover.error[0]?D(54):0),author_hit=0;
    for(int i=0;i<g_popover.comments.count;i++){
        JiraComment *item=&g_popover.comments.items[i];RECT author=CommentAuthorRect(dc,item,client.right,top);
        if(item->profile_url[0]&&PtInRect(&author,point)){author_hit=i+1;break;}
        int image_top=CommentImagesTop(dc,item,client.right,top);
        for(int j=0;j<item->image_count;j++){
            int height=CommentImageHeight(&item->images[j],max(D(30),client.right-D(63)));
            RECT slot=CommentImageSlotRect(&item->images[j],D(49),image_top,max(D(30),client.right-D(63)));
            if(item->images[j].image&&PtInRect(&slot,point)){if(image)*image=&item->images[j];ReleaseDC(window,dc);return 0;}image_top+=height+D(8);
        }
        top+=CommentCardHeight(dc,item,client.right);
    }
    ReleaseDC(window,dc);return author_hit;
}

static LRESULT CommentListProcedureInner(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_SIZE:UpdateCommentScroll();return 0;
    case WM_ERASEBKGND:return 1;
    case WM_MOUSEWHEEL: {
        int delta=GET_WHEEL_DELTA_WPARAM(wp);
        int next=g_popover.comment_scroll-MulDiv(delta,D(45),WHEEL_DELTA);
        g_popover.comment_scroll=max(0,min(next,g_popover.comment_scroll_max));
        SetScrollPos(window,SB_VERT,g_popover.comment_scroll,TRUE);
        InvalidateRect(window,NULL,FALSE);return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO info={sizeof(info),SIF_TRACKPOS};GetScrollInfo(window,SB_VERT,&info);
        int next=g_popover.comment_scroll;
        switch(LOWORD(wp)){
        case SB_LINEUP:next-=D(32);break;
        case SB_LINEDOWN:next+=D(32);break;
        case SB_PAGEUP:next-=D(130);break;
        case SB_PAGEDOWN:next+=D(130);break;
        case SB_THUMBTRACK:case SB_THUMBPOSITION:next=info.nTrackPos;break;
        case SB_TOP:next=0;break;
        case SB_BOTTOM:next=g_popover.comment_scroll_max;break;
        default:return 0;
        }
        g_popover.comment_scroll=max(0,min(next,g_popover.comment_scroll_max));
        SetScrollPos(window,SB_VERT,g_popover.comment_scroll,TRUE);
        InvalidateRect(window,NULL,FALSE);return 0;
    }
    case WM_MOUSEMOVE:{
        POINT point={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};JiraCommentImage *image;int author=CommentMediaHit(window,point,&image);
        if(author!=g_popover.hover_author){g_popover.hover_author=author;InvalidateRect(window,NULL,FALSE);}
        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,window,0};TrackMouseEvent(&track);SetCursor(LoadCursorW(NULL,author||image?IDC_HAND:IDC_ARROW));return 0;
    }
    case WM_MOUSELEAVE:g_popover.hover_author=0;InvalidateRect(window,NULL,FALSE);return 0;
    case WM_SETCURSOR:{POINT point;GetCursorPos(&point);ScreenToClient(window,&point);JiraCommentImage *image;int author=CommentMediaHit(window,point,&image);SetCursor(LoadCursorW(NULL,author||image?IDC_HAND:IDC_ARROW));return TRUE;}
    case WM_LBUTTONDOWN:{
        SetFocus(window);POINT point={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};JiraCommentImage *image;int author=CommentMediaHit(window,point,&image);
        if(author)ShellExecuteW(g_window,L"open",g_popover.comments.items[author-1].profile_url,NULL,NULL,SW_SHOWNORMAL);
        else if(image)OpenCommentImageViewer(image->image,image->filename);return 0;
    }
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE){SendMessageW(g_popover.window,WM_CLOSE,0,0);return 0;}
        if(wp==VK_UP||wp==VK_DOWN||wp==VK_PRIOR||wp==VK_NEXT||wp==VK_HOME||wp==VK_END){
            UINT command=wp==VK_UP?SB_LINEUP:wp==VK_DOWN?SB_LINEDOWN:wp==VK_PRIOR?SB_PAGEUP:
                wp==VK_NEXT?SB_PAGEDOWN:wp==VK_HOME?SB_TOP:SB_BOTTOM;
            SendMessageW(window,WM_VSCROLL,command,0);return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT paint;HDC dc=BeginPaint(window,&paint);RECT client;GetClientRect(window,&client);
        HDC memory=CreateCompatibleDC(dc);HBITMAP bitmap=memory?CreateCompatibleBitmap(dc,client.right,client.bottom):NULL;
        if(bitmap){HGDIOBJ old=SelectObject(memory,bitmap);PaintCommentList(window,memory,client);
            BitBlt(dc,0,0,client.right,client.bottom,memory,0,0,SRCCOPY);SelectObject(memory,old);DeleteObject(bitmap);}
        else PaintCommentList(window,dc,client);
        if(memory)DeleteDC(memory);
        EndPaint(window,&paint);return 0;
    }
    }
    return DefWindowProcW(window,message,wp,lp);
}

static LRESULT CALLBACK CommentListProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    TaskPopover *popover=PopoverForChild(window),*previous=EnterPopoverContext(popover);
    LRESULT result=CommentListProcedureInner(window,message,wp,lp);
    LeavePopoverContext(popover,previous);return result;
}

static const wchar_t *PopoverTitleText(void)
{
    if(g_popover.kind==2)return g_russian?L"Заметка":L"Note";
    return g_popover.summary[0]?g_popover.summary:g_popover.key;
}

static RECT PopoverTitleRect(void)
{
    return (RECT){g_popover.body_left+D(25),D(3),g_popover.body_right-D(170),D(33)};
}

static void UpdatePopoverTitleTooltip(void)
{
    if(!g_popover.window)return;
    BOOL created=FALSE;
    if(!g_popover.title_tip){
        g_popover.title_tip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,NULL,
            WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,0,0,0,0,g_popover.window,NULL,g_instance,NULL);
        created=TRUE;
    }
    if(!g_popover.title_tip)return;
    TOOLINFOW tool={0};tool.cbSize=sizeof(tool)-sizeof(void*);
    tool.hwnd=g_popover.window;tool.uId=1;tool.rect=PopoverTitleRect();
    tool.uFlags=TTF_SUBCLASS;tool.lpszText=LPSTR_TEXTCALLBACKW;
    if(g_popover.kind==1)SendMessageW(g_popover.title_tip,created?TTM_ADDTOOLW:TTM_NEWTOOLRECTW,0,(LPARAM)&tool);
    if(g_popover.key_button){
        TOOLINFOW key_tip={0};key_tip.cbSize=sizeof(key_tip)-sizeof(void*);key_tip.hwnd=g_popover.window;
        key_tip.uId=(UINT_PTR)g_popover.key_button;key_tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
        key_tip.lpszText=g_russian?L"Открыть задачу в Jira":L"Open task in Jira";
        SendMessageW(g_popover.title_tip,TTM_DELTOOLW,0,(LPARAM)&key_tip);SendMessageW(g_popover.title_tip,TTM_ADDTOOLW,0,(LPARAM)&key_tip);
    }
    SendMessageW(g_popover.title_tip,TTM_SETMAXTIPWIDTH,0,D(520));
    SendMessageW(g_popover.title_tip,WM_SETFONT,(WPARAM)g_small_font,FALSE);
}

static void RefreshPopoverTitle(void)
{
    if(g_popover.kind!=1)return;
    int index=TaskByKey(g_popover.key);
    /* Own the text: refresh can replace the task snapshot, or remove this task
       while its detached comment window and unsent draft remain open. */
    if(index>=0){
        const wchar_t *summary=g_tasks[index].summary?g_tasks[index].summary:L"";
        if(wcscmp(g_popover.summary,summary)){
            if(g_popover.title_tip)SendMessageW(g_popover.title_tip,TTM_POP,0,0);
            wcsncpy_s(g_popover.summary,_countof(g_popover.summary),summary,_TRUNCATE);
        }
    }
    wchar_t caption[1200];swprintf(caption,_countof(caption),L"%ls · %ls",PopoverTitleText(),g_popover.key);
    SetWindowTextW(g_popover.window,caption);
}

static void RefreshTaskPopover(void)
{
    if(!g_popover.window)return;
    RefreshPopoverTitle();
    if(g_popover.key_button)SetWindowTextW(g_popover.key_button,g_popover.key);
    UpdatePopoverTitleTooltip();
    if(g_popover.pin_button)SetWindowTextW(g_popover.pin_button,g_popover.pinned?
        (g_russian?L"Открепить":L"Unpin"):(g_russian?L"Закрепить поверх окон":L"Pin on top"));
    if(g_popover.close_button)SetWindowTextW(g_popover.close_button,g_russian?L"Закрыть":L"Close");
    if(g_popover.kind==1&&g_popover.text){
        UpdateCommentScroll();
        if(g_popover.scroll_to_latest&&!g_popover.loading&&!g_popover.error[0]){
            g_popover.comment_scroll=g_popover.comment_scroll_max;
            SetScrollPos(g_popover.text,SB_VERT,g_popover.comment_scroll,TRUE);
            InvalidateRect(g_popover.text,NULL,FALSE);
            g_popover.scroll_to_latest=FALSE;
        }
        EnableWindow(g_popover.input,!g_popover.sending);
        EnableWindow(g_popover.send,!g_popover.loading&&!g_popover.sending);
        SetWindowTextW(g_popover.send,g_popover.sending?(g_russian?L"Отправка…":L"Sending…"):
            (g_russian?L"Отправить":L"Send"));
    }
    InvalidateRect(g_popover.window,NULL,TRUE);
}

static BOOL PopoverResizeGripAt(int x,int y,RECT client)
{
    if(y<client.bottom-D(22)||y>=client.bottom)return FALSE;
    if(x<g_popover.body_left||x>=g_popover.body_right)return FALSE;
    return g_popover.detached||g_popover.pointer_left?x>=g_popover.body_right-D(22):x<g_popover.body_left+D(22);
}

static BOOL PopoverPointerShape(POINT shape[3])
{
    int extent=!g_popover.detached?D(16):g_popover.pointer_extent;
    if(extent<=0)return FALSE;
    int base=g_popover.pointer_left?g_popover.body_left:g_popover.body_right-1;
    int tip=base+(g_popover.pointer_left?-extent:extent);
    int half=max(1,MulDiv(D(9),extent,max(1,D(16))));
    shape[0]=(POINT){tip,g_popover.pointer_y};shape[1]=(POINT){base,g_popover.pointer_y-half};shape[2]=(POINT){base,g_popover.pointer_y+half};
    return TRUE;
}

static void UpdateTaskPopoverRegion(void)
{
    if(!g_popover.window)return;
    RECT client;GetClientRect(g_popover.window,&client);
    /* Regions omit their lower/right boundary; retain the painted one-pixel frame. */
    HRGN region=CreateRoundRectRgn(g_popover.body_left,0,g_popover.body_right+1,client.bottom+1,D(10),D(10));
    if(!region)return;
    POINT shape[3];if(PopoverPointerShape(shape)){
        HRGN arrow=CreatePolygonRgn(shape,3,WINDING);
        if(arrow){CombineRgn(region,region,arrow,RGN_OR);DeleteObject(arrow);}
    }
    if(!SetWindowRgn(g_popover.window,region,FALSE))DeleteObject(region);
}

static RECT PopoverComposerRect(void){
    RECT client;GetClientRect(g_popover.window,&client);
    return (RECT){g_popover.body_left+D(13),client.bottom-D(64),g_popover.body_right-D(13),client.bottom-D(12)};
}

static void LayoutTaskPopoverContents(void)
{
    if(!g_popover.window)return;
    RECT client;GetClientRect(g_popover.window,&client);
    int width=client.right,height=client.bottom;
    /* Keep both arrow gutters outside the visible region. The editor and
       buttons never move inside the window when the arrow changes sides. */
    g_popover.body_left=D(16);
    g_popover.body_right=width-D(16);
    int body_width=g_popover.body_right-g_popover.body_left;
    g_popover.pointer_y=max(D(20),min(g_popover.pointer_y,height-D(20)));
    UpdatePopoverTitleTooltip();
    UpdateTaskPopoverRegion();
    int content_left=g_popover.body_left+D(19),content_width=max(D(30),body_width-D(38));
    if(g_popover.key_button)SetWindowPos(g_popover.key_button,NULL,g_popover.body_right-D(167),D(3),D(94),D(30),SWP_NOZORDER|SWP_NOACTIVATE);
    if(g_popover.pin_button)SetWindowPos(g_popover.pin_button,NULL,g_popover.body_right-D(63),D(4),D(26),D(26),SWP_NOZORDER|SWP_NOACTIVATE);
    if(g_popover.close_button)SetWindowPos(g_popover.close_button,NULL,g_popover.body_right-D(34),D(4),D(26),D(26),SWP_NOZORDER|SWP_NOACTIVATE);
    HDWP batch=BeginDeferWindowPos(g_popover.kind==1?3:1);
    RECT composer=PopoverComposerRect();int send_left=composer.right-D(105),input_width=max(D(30),send_left-D(8)-content_left);
    if(g_popover.kind==1){
        if(batch&&g_popover.text)batch=DeferWindowPos(batch,g_popover.text,NULL,g_popover.body_left+D(13),D(35),
            max(D(30),body_width-D(26)),max(D(60),height-D(110)),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
        if(batch&&g_popover.input)batch=DeferWindowPos(batch,g_popover.input,NULL,content_left,composer.top+D(5),
            input_width,D(42),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
        if(batch&&g_popover.send)batch=DeferWindowPos(batch,g_popover.send,NULL,send_left,composer.top+D(11),
            D(99),D(29),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    }else if(batch&&g_popover.input){
        batch=DeferWindowPos(batch,g_popover.input,NULL,content_left,D(40),content_width,
            max(D(30),height-D(89)),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    }
    if(batch)EndDeferWindowPos(batch);
    else{
        if(g_popover.text)MoveWindow(g_popover.text,g_popover.body_left+D(13),D(35),
            max(D(30),body_width-D(26)),max(D(60),height-D(110)),FALSE);
        if(g_popover.input)MoveWindow(g_popover.input,content_left,g_popover.kind==1?composer.top+D(5):D(40),
            g_popover.kind==1?input_width:content_width,g_popover.kind==1?D(42):max(D(30),height-D(89)),FALSE);
        if(g_popover.send)MoveWindow(g_popover.send,send_left,composer.top+D(11),D(99),D(29),FALSE);
    }
    if(g_popover.kind==1)UpdateCommentScroll();else UpdateNoteScroll();
    RedrawWindow(g_popover.window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

static BOOL FindPopoverAnchorRect(const TaskPopover *popover,RECT *screen_icon)
{
    if(!popover||!g_list||!screen_icon)return FALSE;
    int task_index=TaskByKey(popover->key);
    for(int row=0;task_index>=0&&row<ListView_GetItemCount(g_list);row++){
        if(TaskIndexAtRow(row)!=task_index)continue;
        RECT icon;
        if(!TaskPopoverAnchorForRow(row,popover->kind,&icon))return FALSE;
        POINT points[2]={{icon.left,icon.top},{icon.right,icon.bottom}};
        MapWindowPoints(g_list,NULL,points,2);
        *screen_icon=(RECT){points[0].x,points[0].y,points[1].x,points[1].y};
        return TRUE;
    }
    return FALSE;
}

static POINT TaskPopoverDockOrigin(RECT icon,RECT work,int width,int height,BOOL pointer_left)
{
    int x=pointer_left?icon.right-D(2):icon.left+D(2)-width;
    x=max(work.left+D(8),min(x,work.right-D(8)-width));
    int y=max(work.top+D(8),min((icon.top+icon.bottom)/2-D(48),work.bottom-D(8)-height));
    RECT owner;GetWindowRect(g_window,&owner);
    if(x<owner.right&&x+width>owner.left){
        int above_footer=owner.bottom-D(48)-height;
        if(above_footer>=work.top+D(8))y=min(y,above_footer);
    }
    return (POINT){x,y};
}

static void StopTaskPopoverMotion(TaskPopover *panel)
{
    KillTimer(panel->window,POPOVER_MOTION_TIMER);
    panel->pointer_retiring=FALSE;
    panel->snapping=FALSE;
    panel->pointer_extent=0;
}

/* Retaining an independent panel and physically undocking it are separate actions. */
static TaskPopover *RetainTaskPopover(void)
{
    if(!g_popover.window)return NULL;
    if(g_active_popover!=&g_attached_popover)return g_active_popover;
    TaskPopover *detached=calloc(1,sizeof(*detached));if(!detached)return NULL;
    if(g_popover.title_tip)SendMessageW(g_popover.title_tip,TTM_POP,0,0);
    *detached=g_attached_popover;
    detached->callback_depth=0;
    detached->next=g_detached_popovers;g_detached_popovers=detached;
    SetWindowLongPtrW(detached->window,GWLP_USERDATA,(LONG_PTR)detached);
    int depth=g_attached_popover.callback_depth;
    ZeroMemory(&g_attached_popover,sizeof(g_attached_popover));
    g_attached_popover.callback_depth=depth;
    return detached;
}

static void FinishTaskPopoverDetachment(void)
{
    if(!g_popover.window)return;
    StopTaskPopoverMotion(g_active_popover);
    g_popover.detached=TRUE;
    UpdateTaskPopoverRegion();
    InvalidateRect(g_popover.window,NULL,FALSE);
}

static TaskPopover *DetachTaskPopover(void)
{
    TaskPopover *previous=g_active_popover,*detached=RetainTaskPopover();if(!detached)return NULL;
    g_active_popover=detached;
    if(!detached->detached||detached->pointer_retiring||detached->snapping)FinishTaskPopoverDetachment();
    g_active_popover=previous;
    InvalidateRect(g_list,NULL,FALSE);
    return detached;
}

static TaskPopover *BeginTaskPopoverDragDetach(void)
{
    TaskPopover *panel=RetainTaskPopover();if(!panel)return NULL;
    if(panel->detached)return panel;
    panel->detached=TRUE;panel->pointer_retiring=TRUE;panel->pointer_extent=D(16);panel->pointer_started=GetTickCount64();
    if(!CommentAnimationEnabled()||!SetTimer(panel->window,POPOVER_MOTION_TIMER,16,NULL)){
        TaskPopover *previous=g_active_popover;g_active_popover=panel;FinishTaskPopoverDetachment();g_active_popover=previous;
    }
    return panel;
}

static void AdvanceTaskPopoverDetachment(ULONGLONG now)
{
    if(!g_popover.pointer_retiring||!g_popover.window)return;
    ULONGLONG elapsed=now>=g_popover.pointer_started?now-g_popover.pointer_started:0;
    if(elapsed>=POPOVER_RETRACT_MS){FinishTaskPopoverDetachment();return;}
    int time=POPOVER_RETRACT_MS-(int)elapsed;
    int extent=MulDiv(D(16),time*time,POPOVER_RETRACT_MS*POPOVER_RETRACT_MS);
    if(extent==g_popover.pointer_extent)return;
    g_popover.pointer_extent=extent;
    UpdateTaskPopoverRegion();InvalidateRect(g_popover.window,NULL,FALSE);
}

static BOOL AttachTaskPopover(TaskPopover *detached,BOOL show_error)
{
    if(!detached||detached==&g_attached_popover||!detached->window)return FALSE;
    RECT icon;
    if(!FindPopoverAnchorRect(detached,&icon)){
        if(show_error)MessageBoxW(detached->window,
            g_russian?L"Чтобы закрепить окно, сначала покажите эту задачу в списке.":
                L"Show this task in the list before docking its window.",
            APP_TITLE,MB_OK|MB_ICONINFORMATION);
        return FALSE;
    }
    if(detached->pinned){
        /* A pinned panel keeps its independent lifetime and topmost state when docked. */
        TaskPopover *previous=g_active_popover;g_active_popover=detached;
        StopTaskPopoverMotion(detached);
        detached->detached=FALSE;
        SetWindowPos(detached->window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        RepositionTaskPopover();
        g_active_popover=previous;return TRUE;
    }
    TaskPopover *previous=g_active_popover;g_active_popover=&g_attached_popover;
    if(g_attached_popover.window)CloseTaskPopover();
    if(g_attached_popover.window){g_active_popover=previous;return FALSE;}
    StopTaskPopoverMotion(detached);
    if(detached->title_tip)SendMessageW(detached->title_tip,TTM_POP,0,0);
    UnlinkDetachedPopover(detached);
    g_attached_popover=*detached;
    g_attached_popover.detached=g_attached_popover.retired=FALSE;
    g_attached_popover.next=NULL;g_attached_popover.callback_depth=0;
    SetWindowLongPtrW(g_attached_popover.window,GWLP_HWNDPARENT,(LONG_PTR)g_window);
    SetWindowLongPtrW(g_attached_popover.window,GWLP_USERDATA,(LONG_PTR)&g_attached_popover);
    detached->retired=TRUE;
    RepositionTaskPopover();
    g_active_popover=previous==detached?&g_attached_popover:previous;
    if(detached->callback_depth==0)free(detached);
    InvalidateRect(g_list,NULL,FALSE);
    return TRUE;
}

typedef struct PopoverMagnet { POINT origin; int distance; BOOL pointer_left; } PopoverMagnet;

static BOOL TaskPopoverMagnet(const TaskPopover *popover,RECT bounds,PopoverMagnet *match)
{
    if(!popover||!popover->detached)return FALSE;
    if(!IsWindowVisible(g_window)||IsIconic(g_window))return FALSE;
    RECT icon;
    MONITORINFO monitor={sizeof(monitor)};
    if(!FindPopoverAnchorRect(popover,&icon)||
        !GetMonitorInfoW(MonitorFromRect(&icon,MONITOR_DEFAULTTONEAREST),&monitor))return FALSE;
    int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
    match->distance=D(42)+1;
    for(int left=0;left<=1;left++){
        POINT origin=TaskPopoverDockOrigin(icon,monitor.rcWork,width,height,left);
        int distance=max(abs(bounds.left-origin.x),abs(bounds.top-origin.y));
        if(distance<match->distance)*match=(PopoverMagnet){origin,distance,left};
    }
    return match->distance<=D(42);
}

static POINT PreviewTaskPopoverMagnet(const TaskPopover *panel,RECT raw)
{
    PopoverMagnet match;
    POINT origin={raw.left,raw.top};
    if(TaskPopoverMagnet(panel,raw,&match)){
        int reach=D(42);
        int phase=MulDiv(match.distance,1000,reach);
        int weight=MulDiv(phase*phase,3000-2*phase,1000000);
        origin.x=match.origin.x+MulDiv(raw.left-match.origin.x,weight,1000);
        origin.y=match.origin.y+MulDiv(raw.top-match.origin.y,weight,1000);
    }
    return origin;
}

static BOOL SnapDetachedPopover(TaskPopover *panel)
{
    PopoverMagnet match;RECT bounds;
    if(!panel||!GetWindowRect(panel->window,&bounds)||!TaskPopoverMagnet(panel,bounds,&match)||
        match.distance>D(28))return FALSE;
    StopTaskPopoverMotion(panel);
    panel->pointer_left=match.pointer_left;
    if(!CommentAnimationEnabled()||!SetTimer(panel->window,POPOVER_MOTION_TIMER,16,NULL))
        return AttachTaskPopover(panel,FALSE);
    panel->snap_from=(POINT){bounds.left,bounds.top};
    panel->snap_to=match.origin;
    panel->snapping=TRUE;
    panel->pointer_started=GetTickCount64();
    return TRUE;
}

static void AdvanceTaskPopoverSnap(ULONGLONG now)
{
    ULONGLONG elapsed=now>=g_popover.pointer_started?now-g_popover.pointer_started:0;
    if(elapsed>=POPOVER_SNAP_MS){
        if(IsWindowVisible(g_window)&&!IsIconic(g_window)&&AttachTaskPopover(g_active_popover,FALSE))return;
        FinishTaskPopoverDetachment();return;
    }
    int remaining=MulDiv((int)(POPOVER_SNAP_MS-elapsed),1000,POPOVER_SNAP_MS);
    int weight=1000-remaining*remaining*remaining/1000000;
    POINT from=g_popover.snap_from,to=g_popover.snap_to;
    SetWindowPos(g_popover.window,NULL,from.x+MulDiv(to.x-from.x,weight,1000),from.y+MulDiv(to.y-from.y,weight,1000),
        0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    int arrow_y=g_popover.pointer_y;
    RECT icon;
    if(FindPopoverAnchorRect(g_active_popover,&icon)){
        RECT bounds;GetWindowRect(g_popover.window,&bounds);
        arrow_y=max(D(20),min((icon.top+icon.bottom)/2-bounds.top,bounds.bottom-bounds.top-D(20)));
    }
    int extent=MulDiv(D(16),weight,1000);
    if(extent==g_popover.pointer_extent&&arrow_y==g_popover.pointer_y)return;
    g_popover.pointer_extent=extent;
    g_popover.pointer_y=arrow_y;
    UpdateTaskPopoverRegion();InvalidateRect(g_popover.window,NULL,FALSE);
}

static void ToggleTaskPopoverPin(void)
{
    TaskPopover *item=g_active_popover;
    if(!item->window)return;
    item->pinned=!item->pinned;
    if(item==&g_attached_popover){
        TaskPopover *attached=item;item=RetainTaskPopover();
        if(!item){attached->pinned=!attached->pinned;return;}
    }
    /* Pin changes topmost state without changing anchor, bounds or content. */
    SetWindowLongPtrW(item->window,GWLP_HWNDPARENT,0);
    SetWindowPos(item->window,item->pinned?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
        SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    SetWindowTextW(item->pin_button,item->pinned?(g_russian?L"Открепить":L"Unpin"):
        (g_russian?L"Закрепить поверх окон":L"Pin on top"));
    InvalidateRect(item->pin_button,NULL,FALSE);
}

static void DrawPopoverHeaderButton(const DRAWITEMSTRUCT *draw)
{
    BOOL pin=draw->CtlID==IDC_POPOVER_PIN,hover=g_hover_button==draw->hwndItem;
    BOOL pinned=pin&&g_popover.pinned;
    BOOL pressed=(draw->itemState&ODS_SELECTED)!=0;
    HBRUSH background=CreateSolidBrush(!pin&&(hover||pressed)?
        (g_dark?RGB(48,75,103):RGB(213,231,249)):PopoverHeaderColor());
    FillRect(draw->hDC,&draw->rcItem,background);DeleteObject(background);
    int cx=(draw->rcItem.left+draw->rcItem.right)/2,cy=(draw->rcItem.top+draw->rcItem.bottom)/2;
    COLORREF color=pinned?TextColor():MutedColor();
    HPEN pen=CreatePen(PS_SOLID,max(1,D(1)),color);HGDIOBJ old=SelectObject(draw->hDC,pen);
    if(pin){
        POINT head[]={{-4,-5},{4,-5},{2,-3},{2,-1},{4,1},{-4,1},{-2,-1},{-2,-3}};
        POINT stem[]={{0,1},{0,6}};
        for(int i=0;i<_countof(head)+_countof(stem);i++){
            POINT *point=i<_countof(head)?&head[i]:&stem[i-_countof(head)];
            int x=D(point->x),y=D(point->y);
            if(!pinned){int rotated=MulDiv(x-y,707,1000);y=MulDiv(x+y,707,1000);x=rotated;}
            *point=(POINT){cx+x,cy+y};
        }
        HGDIOBJ brush=SelectObject(draw->hDC,GetStockObject(NULL_BRUSH));Polygon(draw->hDC,head,_countof(head));SelectObject(draw->hDC,brush);
        MoveToEx(draw->hDC,stem[0].x,stem[0].y,NULL);LineTo(draw->hDC,stem[1].x,stem[1].y);
    }else{
        MoveToEx(draw->hDC,cx-D(4),cy-D(4),NULL);LineTo(draw->hDC,cx+D(5),cy+D(5));
        MoveToEx(draw->hDC,cx-D(4),cy+D(4),NULL);LineTo(draw->hDC,cx+D(5),cy-D(5));
    }
    SelectObject(draw->hDC,old);DeleteObject(pen);
    if(g_keyboard_button==draw->hwndItem&&(draw->itemState&ODS_FOCUS)){RECT focus=draw->rcItem;InflateRect(&focus,-D(2),-D(2));DrawFocusRect(draw->hDC,&focus);}
}

static LRESULT TaskPopoverProcedureInner(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    switch(message){
    case WM_ERASEBKGND:return 1;
    case WM_NOTIFY:
        if(((NMHDR*)lp)->hwndFrom==g_popover.title_tip&&((NMHDR*)lp)->code==TTN_GETDISPINFOW){
            ((NMTTDISPINFOW*)lp)->lpszText=(LPWSTR)PopoverTitleText();return 0;
        }
        break;
    case WM_SIZE:
        if(window==g_popover.window){
            LayoutTaskPopoverContents();
        }
        return 0;
    case WM_SETCURSOR: {
        POINT cursor;RECT client;
        if(!GetCursorPos(&cursor)||!ScreenToClient(window,&cursor)||!GetClientRect(window,&client))break;
        if(PopoverResizeGripAt(cursor.x,cursor.y,client)){
            SetCursor(LoadCursorW(NULL,g_popover.detached||g_popover.pointer_left?IDC_SIZENWSE:IDC_SIZENESW));return TRUE;
        }
        if(cursor.y<D(35)&&cursor.x>=g_popover.body_left&&cursor.x<g_popover.body_right){
            SetCursor(LoadCursorW(NULL,cursor.x>=g_popover.body_right-D(68)?IDC_HAND:IDC_SIZEALL));
            return TRUE;
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        if(g_popover.snapping)FinishTaskPopoverDetachment();
        RECT client;GetClientRect(window,&client);
        if(PopoverResizeGripAt((short)LOWORD(lp),(short)HIWORD(lp),client)){
            g_popover.resizing=TRUE;GetCursorPos(&g_popover.resize_start);
            GetWindowRect(window,&g_popover.resize_initial);
            SetCapture(window);return 0;
        }
        int x=(short)LOWORD(lp),y=(short)HIWORD(lp);
        if(y<D(35)&&x>=g_popover.body_left&&x<g_popover.body_right&&
            x<g_popover.body_right-D(68)){
            g_popover.dragging=TRUE;GetCursorPos(&g_popover.drag_start);
            GetWindowRect(window,&g_popover.drag_initial);SetCapture(window);return 0;
        }
        break;
    }
    case WM_MOUSEMOVE:
        if(g_popover.dragging){
            POINT cursor;GetCursorPos(&cursor);
            int dx=cursor.x-g_popover.drag_start.x,dy=cursor.y-g_popover.drag_start.y;
            if(!g_popover.detached&&abs(dx)+abs(dy)>=D(6)){
                if(!BeginTaskPopoverDragDetach())return 0;
            }
            TaskPopover *moving=(TaskPopover*)GetWindowLongPtrW(window,GWLP_USERDATA);
            if(moving&&moving->detached&&moving->dragging){
                RECT raw=moving->drag_initial,current;OffsetRect(&raw,dx,dy);
                POINT origin=PreviewTaskPopoverMagnet(moving,raw);
                GetWindowRect(window,&current);
                if(origin.x!=current.left||origin.y!=current.top)
                    SetWindowPos(window,NULL,origin.x,origin.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
            }
            return 0;
        }
        if(g_popover.resizing){
            POINT cursor;GetCursorPos(&cursor);
            RECT initial=g_popover.resize_initial;
            int dx=cursor.x-g_popover.resize_start.x,dy=cursor.y-g_popover.resize_start.y;
            int width=initial.right-initial.left+(g_popover.detached||g_popover.pointer_left?dx:-dx);
            int height=initial.bottom-initial.top+dy;
            MONITORINFO monitor={sizeof(monitor)};
            GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
            width=max(D(g_popover.kind==1?326:276),min(width,
                g_popover.detached||g_popover.pointer_left?monitor.rcWork.right-initial.left-D(8):initial.right-monitor.rcWork.left-D(8)));
            height=max(D(g_popover.kind==1?250:160),min(height,monitor.rcWork.bottom-initial.top-D(8)));
            int x=g_popover.detached||g_popover.pointer_left?initial.left:initial.right-width;
            RECT current;GetWindowRect(window,&current);
            if(x!=current.left||width!=current.right-current.left||height!=current.bottom-current.top){
                /* Suppress intermediate repainting, then finish every queued client paint now. */
                SetWindowPos(window,NULL,x,initial.top,width,height,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
                RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
            }
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        if(g_popover.resizing){g_popover.resizing=FALSE;UpdateTaskPopoverRegion();RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);}
        g_popover.dragging=FALSE;break;
    case WM_NEXTDLGCTL: {
        HWND next=lp?(HWND)wp:GetNextDlgTabItem(window,GetFocus(),wp!=0);
        if(next&&IsChild(window,next))SetFocus(next);
        return 0;
    }
    case WM_CLOSE:
        if(g_popover.kind==2&&g_popover.note_save_failed){
            MessageBoxW(window,g_russian?L"Заметка не сохранилась. Проверьте доступ к папке данных; окно оставлено открытым.":
                L"The note was not saved. Check access to the data folder; this window remains open.",APP_TITLE,MB_OK|MB_ICONWARNING);
            return 0;
        }
        CloseTaskPopover();return 0;
    case WM_COMMAND:
        if(LOWORD(wp)==IDC_POPOVER_KEY){OpenTaskInJiraFrom(window,g_popover.key);return 0;}
        if(LOWORD(wp)==IDC_POPOVER_PIN){ToggleTaskPopoverPin();return 0;}
        if(LOWORD(wp)==IDC_POPOVER_CLOSE){SendMessageW(window,WM_CLOSE,0,0);return 0;}
        if(LOWORD(wp)==IDCANCEL){SendMessageW(window,WM_CLOSE,0,0);return 0;}
        if(LOWORD(wp)==IDC_POPOVER_INPUT&&HIWORD(wp)==EN_CHANGE&&g_popover.kind==1){
            InvalidateRect(g_popover.input,NULL,TRUE);return 0;
        }
        if(LOWORD(wp)==IDC_POPOVER_INPUT&&HIWORD(wp)==EN_CHANGE&&g_popover.kind==2&&!g_popover.updating_note){
            UpdateNoteScroll();
            wchar_t *note=ReadNoteEditText(g_popover.input);
            BOOL saved=note&&NativeNoteSave(g_settings_path,g_snapshot.account,g_popover.key,note);
            g_popover.note_save_failed=!saved;
            if(saved){
                int index=TaskByKey(g_popover.key);
                if(index>=0){
                    wchar_t *previous=g_tasks[index].local_note;
                    BOOL had_note=previous&&previous[0];
                    free(previous);
                    g_tasks[index].local_note=note;note=NULL;
                    if(had_note!=(g_tasks[index].local_note[0]!=0))RepositionTaskPopover();
                }
                InvalidateRect(g_list,NULL,FALSE);
            }
            free(note);InvalidateRect(window,NULL,FALSE);return 0;
        }
        if(LOWORD(wp)==IDC_POPOVER_SEND&&g_popover.kind==1&&!g_popover.sending){
            wchar_t comment[2048];GetWindowTextW(g_popover.input,comment,_countof(comment));
            BOOL has_text=FALSE;for(const wchar_t *p=comment;*p;p++)if(*p!=L' '&&*p!=L'\t'&&*p!=L'\r'&&*p!=L'\n'){has_text=TRUE;break;}
            if(!has_text)return 0;
            if(StartJiraJobWithInput(5,g_popover.key,NULL,NULL,NULL,comment,(POINT){0})){
                g_popover.sending=TRUE;g_popover.error[0]=0;RefreshTaskPopover();
            }else if(g_jira_busy){
                wcscpy_s(g_popover.error,_countof(g_popover.error),g_russian?L"Дождитесь завершения запроса Jira.":L"Wait for the Jira request to finish.");
                RefreshTaskPopover();
            }
            return 0;
        }
        break;
    case WM_TIMER:
        if(wp==POPOVER_MOTION_TIMER){
            ULONGLONG now=GetTickCount64();
            if(g_popover.snapping)AdvanceTaskPopoverSnap(now);
            else AdvanceTaskPopoverDetachment(now);
            return 0;
        }
        if(wp==2&&g_popover.kind==1&&g_popover.loading&&!g_jira_busy){
            if(StartJiraJob(4,g_popover.key,NULL,(POINT){0}))KillTimer(window,2);
        }
        return 0;
    case WM_LBUTTONUP: {
        if(g_popover.dragging){
            TaskPopover *moving=(TaskPopover*)GetWindowLongPtrW(window,GWLP_USERDATA);
            if(moving)moving->dragging=FALSE;
            if(GetCapture()==window)ReleaseCapture();
            if(moving&&moving->detached)SnapDetachedPopover(moving);
            return 0;
        }
        if(g_popover.resizing){
            g_popover.resizing=FALSE;UpdateTaskPopoverRegion();
            if(GetCapture()==window)ReleaseCapture();
            if(g_popover.kind==1)UpdateCommentScroll();
            RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
            if(!g_popover.detached&&g_window&&g_settings){RECT owner;GetClientRect(g_window,&owner);LayoutFooterControls(owner.right,owner.bottom);}
            RECT size;GetWindowRect(window,&size);
            int scale=(int)g_dpi*(g_density==1?100:90);
            g_popover_width_dip[g_popover.kind]=MulDiv(size.right-size.left-2*D(16),9600,scale);
            g_popover_height_dip[g_popover.kind]=MulDiv(size.bottom-size.top,9600,scale);
            return 0;
        }
        int x=(short)LOWORD(lp),y=(short)HIWORD(lp);
        if(x>=g_popover.body_right-D(37)&&y<D(34)){SendMessageW(window,WM_CLOSE,0,0);return 0;}
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint;HDC target=BeginPaint(window,&paint);RECT client;GetClientRect(window,&client);
        HDC memory=CreateCompatibleDC(target);
        HBITMAP bitmap=memory?CreateCompatibleBitmap(target,max(1,client.right),max(1,client.bottom)):NULL;
        HGDIOBJ old_bitmap=bitmap?SelectObject(memory,bitmap):NULL;
        HDC dc=bitmap?memory:target;
        FillRect(dc,&client,g_popover_brush);
        RECT body={g_popover.body_left,0,g_popover.body_right,client.bottom};
        FillRect(dc,&body,g_popover_brush);
        HPEN border=CreatePen(PS_SOLID,1,PopoverBorderColor());HGDIOBJ old_pen=SelectObject(dc,border);
        HGDIOBJ old_brush=SelectObject(dc,GetStockObject(NULL_BRUSH));
        RECT header={body.left+1,1,body.right-1,D(35)};
        HBRUSH header_brush=CreateSolidBrush(PopoverHeaderColor());FillRect(dc,&header,header_brush);DeleteObject(header_brush);
        /* Match the window's region: RoundRect rasterizes the corner arc
           differently and can leave clipped gaps. Paint after the header. */
        HRGN frame=CreateRoundRectRgn(body.left,body.top,body.right+1,body.bottom+1,D(10),D(10));
        HBRUSH frame_brush=CreateSolidBrush(PopoverBorderColor());
        if(frame&&frame_brush)FrameRgn(dc,frame,frame_brush,1,1);
        if(frame_brush)DeleteObject(frame_brush);if(frame)DeleteObject(frame);
        HPEN divider=CreatePen(PS_SOLID,1,PopoverBorderColor());SelectObject(dc,divider);
        MoveToEx(dc,body.left+D(13),D(35),NULL);LineTo(dc,body.right-D(13),D(35));
        SelectObject(dc,border);DeleteObject(divider);
        POINT pointer[3];if(PopoverPointerShape(pointer)){
            HGDIOBJ pointer_pen=SelectObject(dc,GetStockObject(NULL_PEN));
            HBRUSH arrow_fill=CreateSolidBrush(PopoverArrowColor());
            HGDIOBJ pointer_brush=SelectObject(dc,arrow_fill);
            Polygon(dc,pointer,3);
            SelectObject(dc,pointer_brush);DeleteObject(arrow_fill);
            SelectObject(dc,pointer_pen);
            HPEN pointer_edge=CreatePen(PS_SOLID,1,g_dark?RGB(105,148,190):RGB(137,176,215));
            SelectObject(dc,pointer_edge);
            MoveToEx(dc,pointer[1].x,pointer[1].y,NULL);LineTo(dc,pointer[0].x,pointer[0].y);
            LineTo(dc,pointer[2].x,pointer[2].y);
            SelectObject(dc,old_pen);DeleteObject(pointer_edge);
        }
        SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(border);
        HPEN card_border=CreatePen(PS_SOLID,1,BorderColor());
        old_pen=SelectObject(dc,card_border);old_brush=SelectObject(dc,g_panel_brush);
        if(g_popover.kind==1){
            RECT composer=PopoverComposerRect();
            RoundRect(dc,composer.left,composer.top,composer.right,composer.bottom,D(8),D(8));
        }else{
            RECT note_area={body.left+D(13),D(33),body.right-D(13),client.bottom-D(42)};
            RoundRect(dc,note_area.left,note_area.top,note_area.right,note_area.bottom,D(8),D(8));
        }
        SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(card_border);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,TextColor());HGDIOBJ old_font=SelectObject(dc,g_bold_font);
        RECT title=PopoverTitleRect();
        DrawTextW(dc,PopoverTitleText(),-1,&title,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        HBRUSH accent=CreateSolidBrush(AccentColor());RECT bar={body.left+D(14),D(11),body.left+D(17),D(25)};
        FillRect(dc,&bar,accent);DeleteObject(accent);
        SelectObject(dc,g_small_font);SetTextColor(dc,MutedColor());
        if(g_popover.kind==2){
            RECT status={body.left+D(14),client.bottom-D(35),body.right-D(14),client.bottom-D(8)};
            status.right-=D(15);
            DrawTextW(dc,g_popover.note_save_failed?(g_russian?L"Не сохранено · проверьте доступ к данным":L"Not saved · check data access"):
                (g_russian?L"Сохраняется на этом компьютере":L"Saved on this computer"),-1,&status,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
        }
        HPEN grip_pen=CreatePen(PS_SOLID,1,g_dark?RGB(142,157,173):RGB(134,153,174));
        HGDIOBJ saved_grip=SelectObject(dc,grip_pen);
        int grip_x=g_popover.detached||g_popover.pointer_left?body.right-D(13):body.left+D(12),grip_y=client.bottom-D(12);
        int direction=g_popover.detached||g_popover.pointer_left?1:-1;
        MoveToEx(dc,grip_x-direction*D(5),grip_y+D(5),NULL);LineTo(dc,grip_x+D(5)*direction,grip_y-D(5));
        MoveToEx(dc,grip_x,grip_y+D(5),NULL);LineTo(dc,grip_x+D(5)*direction,grip_y);
        SelectObject(dc,saved_grip);DeleteObject(grip_pen);
        SelectObject(dc,old_font);
        if(bitmap){BitBlt(target,0,0,client.right,client.bottom,memory,0,0,SRCCOPY);
            SelectObject(memory,old_bitmap);DeleteObject(bitmap);}
        if(memory)DeleteDC(memory);
        EndPaint(window,&paint);return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp,PanelColor());SetTextColor((HDC)wp,TextColor());return (LRESULT)g_panel_brush;
    case WM_DRAWITEM:
        if(((DRAWITEMSTRUCT*)lp)->CtlID==IDC_POPOVER_KEY){
            DRAWITEMSTRUCT *draw=(DRAWITEMSTRUCT*)lp;
            HBRUSH fill=CreateSolidBrush(PopoverHeaderColor());FillRect(draw->hDC,&draw->rcItem,fill);DeleteObject(fill);
            SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,AccentColor());HGDIOBJ font=SelectObject(draw->hDC,g_small_font);
            RECT text=draw->rcItem;DrawTextW(draw->hDC,g_popover.key,-1,&text,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            if(g_hover_button==draw->hwndItem){SIZE size;GetTextExtentPoint32W(draw->hDC,g_popover.key,(int)wcslen(g_popover.key),&size);HPEN pen=CreatePen(PS_SOLID,1,AccentColor());HGDIOBJ previous=SelectObject(draw->hDC,pen);int y=(text.top+text.bottom+size.cy)/2;MoveToEx(draw->hDC,max(text.left,text.right-size.cx),y,NULL);LineTo(draw->hDC,text.right,y);SelectObject(draw->hDC,previous);DeleteObject(pen);}
            if(g_keyboard_button==draw->hwndItem&&(draw->itemState&ODS_FOCUS)){RECT focus=text;InflateRect(&focus,-D(2),-D(2));DrawFocusRect(draw->hDC,&focus);}SelectObject(draw->hDC,font);return TRUE;
        }
        if(((DRAWITEMSTRUCT*)lp)->CtlID==IDC_POPOVER_PIN||((DRAWITEMSTRUCT*)lp)->CtlID==IDC_POPOVER_CLOSE){
            DrawPopoverHeaderButton((const DRAWITEMSTRUCT*)lp);return TRUE;
        }
        if(((DRAWITEMSTRUCT*)lp)->CtlID==IDC_POPOVER_SEND){
            DRAWITEMSTRUCT *draw=(DRAWITEMSTRUCT*)lp;RECT rect=draw->rcItem;
            COLORREF background=draw->itemState&ODS_DISABLED?(g_dark?RGB(62,69,77):RGB(201,213,225)):
                draw->itemState&ODS_SELECTED?(g_dark?RGB(57,119,184):RGB(12,93,178)):AccentColor();
            HBRUSH fill=CreateSolidBrush(background);HGDIOBJ old_fill=SelectObject(draw->hDC,fill);
            HGDIOBJ old_pen=SelectObject(draw->hDC,GetStockObject(NULL_PEN));
            RoundRect(draw->hDC,rect.left,rect.top,rect.right,rect.bottom,D(8),D(8));
            SelectObject(draw->hDC,old_fill);SelectObject(draw->hDC,old_pen);DeleteObject(fill);
            SetBkMode(draw->hDC,TRANSPARENT);
            SetTextColor(draw->hDC,draw->itemState&ODS_DISABLED?(g_dark?RGB(191,199,207):RGB(82,96,111)):RGB(255,255,255));
            HGDIOBJ font=SelectObject(draw->hDC,g_font);
            wchar_t label[32];GetWindowTextW(draw->hwndItem,label,_countof(label));
            DrawTextW(draw->hDC,label,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SelectObject(draw->hDC,font);return TRUE;
        }
        break;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static LRESULT CALLBACK TaskPopoverProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    TaskPopover *popover=(TaskPopover*)GetWindowLongPtrW(window,GWLP_USERDATA);
    if(!popover)popover=&g_attached_popover;
    TaskPopover *previous=EnterPopoverContext(popover);
    LRESULT result=TaskPopoverProcedureInner(window,message,wp,lp);
    LeavePopoverContext(popover,previous);return result;
}

static void OpenTaskPopover(int task_index,int kind,RECT icon_rect)
{
    if(task_index<0||task_index>=g_task_count||kind<1||kind>2)return;
    wchar_t key[80];wcscpy_s(key,_countof(key),g_tasks[task_index].key);
    TaskPopover *existing=FindDetachedPopover(kind,key);
    if(existing){ShowWindow(existing->window,SW_SHOWNORMAL);SetForegroundWindow(existing->window);return;}
    if(g_popover.window&&g_popover.kind==kind&&!_wcsicmp(g_popover.key,key)){CloseTaskPopover();return;}
    if(kind==2&&!EnsureTaskNoteReadable(&g_tasks[task_index]))return;
    CloseTaskPopover();
    if(g_popover.window)return;
    POINT corners[2]={{icon_rect.left,icon_rect.top},{icon_rect.right,icon_rect.bottom}};
    MapWindowPoints(g_list,NULL,corners,2);
    RECT icon={corners[0].x,corners[0].y,corners[1].x,corners[1].y};
    MONITORINFO monitor={sizeof(monitor)};GetMonitorInfoW(MonitorFromRect(&icon,MONITOR_DEFAULTTONEAREST),&monitor);
    RECT work=monitor.rcWork;
    int pointer_width=D(16),body_width=min(D(g_popover_width_dip[kind]),work.right-work.left-D(48));
    int width=body_width+2*pointer_width,height=min(D(g_popover_height_dip[kind]),work.bottom-work.top-D(16));
    BOOL right=icon.right+D(2)+width<=work.right-D(8);
    POINT origin=TaskPopoverDockOrigin(icon,work,width,height,right);
    WNDCLASSW wc={0};wc.lpfnWndProc=TaskPopoverProcedure;wc.hInstance=g_instance;
    wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.hbrBackground=NULL;
    wc.style=CS_DROPSHADOW;wc.lpszClassName=L"Task Manager.TaskPopover";
    RegisterClassW(&wc);
    WNDCLASSW comment_class={0};comment_class.lpfnWndProc=CommentListProcedure;
    comment_class.hInstance=g_instance;comment_class.hCursor=LoadCursorW(NULL,IDC_ARROW);
    comment_class.hbrBackground=NULL;comment_class.lpszClassName=L"Task Manager.CommentList";
    RegisterClassW(&comment_class);
    g_popover.kind=kind;g_popover.generation=++g_next_popover_generation;wcscpy_s(g_popover.key,_countof(g_popover.key),key);
    wcsncpy_s(g_popover.summary,_countof(g_popover.summary),g_tasks[task_index].summary?g_tasks[task_index].summary:L"",_TRUNCATE);
    g_popover.pointer_left=right;
    g_popover.body_left=pointer_width;
    g_popover.body_right=g_popover.body_left+body_width;
    g_popover.pointer_y=(icon.top+icon.bottom)/2-origin.y;
    g_popover.pointer_y=max(D(20),min(g_popover.pointer_y,height-D(20)));
    g_popover.loading=kind==1;g_popover.sending=g_popover.note_save_failed=FALSE;
    g_popover.scroll_to_latest=kind==1;
    g_popover.error[0]=0;
    HWND panel=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,APP_TITLE,
        WS_POPUP|WS_CLIPCHILDREN,origin.x,origin.y,width,height,g_window,NULL,g_instance,NULL);
    if(!panel){g_popover.kind=0;g_popover.key[0]=0;return;}
    g_popover.window=panel;
    SetWindowLongPtrW(panel,GWLP_USERDATA,(LONG_PTR)&g_attached_popover);
    g_popover.key_button=CreateOwnerButton(panel,IDC_POPOVER_KEY,g_popover.key);
    g_popover.pin_button=CreateOwnerButton(panel,IDC_POPOVER_PIN,g_russian?L"Закрепить поверх окон":L"Pin on top");
    g_popover.close_button=CreateOwnerButton(panel,IDC_POPOVER_CLOSE,g_russian?L"Закрыть":L"Close");
    int content_left=g_popover.body_left+D(19),content_width=body_width-D(38);
    if(kind==1){
        g_popover.text=CreateWindowExW(0,comment_class.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL,
            g_popover.body_left+D(13),D(35),body_width-D(26),height-D(140),panel,(HMENU)(INT_PTR)IDC_POPOVER_TEXT,g_instance,NULL);
        g_popover.input=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_AUTOVSCROLL,
            content_left,height-D(90),content_width,D(42),panel,(HMENU)(INT_PTR)IDC_POPOVER_INPUT,g_instance,NULL);
        g_popover.send=CreateWindowExW(0,L"BUTTON",g_russian?L"Отправить":L"Send",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            g_popover.body_right-D(112),height-D(36),D(99),D(29),panel,(HMENU)(INT_PTR)IDC_POPOVER_SEND,g_instance,NULL);
        SendMessageW(g_popover.input,EM_SETLIMITTEXT,2047,0);
    }else{
        g_popover.input=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN,
            content_left,D(40),content_width,height-D(89),panel,(HMENU)(INT_PTR)IDC_POPOVER_INPUT,g_instance,NULL);
        SendMessageW(g_popover.input,EM_SETLIMITTEXT,0x7ffffffe,0);
        g_popover.updating_note=TRUE;
        SetWindowTextW(g_popover.input,g_tasks[task_index].local_note?g_tasks[task_index].local_note:L"");
        g_popover.updating_note=FALSE;
    }
    if(g_popover.text){
        SendMessageW(g_popover.text,WM_SETFONT,(WPARAM)g_font,TRUE);
        SetWindowTheme(g_popover.text,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    }
    if(g_popover.input){
        SendMessageW(g_popover.input,WM_SETFONT,(WPARAM)g_font,TRUE);
        SetWindowTheme(g_popover.input,g_dark?L"DarkMode_Explorer":L"Explorer",NULL);
        SetWindowSubclass(g_popover.input,PopoverEditProcedure,1,0);
    }
    if(g_popover.send)SendMessageW(g_popover.send,WM_SETFONT,(WPARAM)g_font,TRUE);
    LayoutTaskPopoverContents();
    RefreshTaskPopover();ShowWindow(panel,SW_SHOWNORMAL);UpdateWindow(panel);
    if(g_window&&g_settings){RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);}
    SetFocus(g_popover.input);InvalidateRect(g_list,NULL,FALSE);
    if(kind==1){SetTimer(panel,2,150,NULL);if(!g_jira_busy&&StartJiraJob(4,key,NULL,(POINT){0}))KillTimer(panel,2);}
}

static void RepositionTaskPopover(void)
{
    if(!g_popover.window||g_popover.detached)return;
    RECT screen_icon;
    if(!FindPopoverAnchorRect(g_active_popover,&screen_icon))return;
    RECT panel;GetWindowRect(g_popover.window,&panel);
    int width=panel.right-panel.left,height=panel.bottom-panel.top;
    MONITORINFO monitor={sizeof(monitor)};
    if(!GetMonitorInfoW(MonitorFromRect(&screen_icon,MONITOR_DEFAULTTONEAREST),&monitor))return;
    POINT origin=TaskPopoverDockOrigin(screen_icon,monitor.rcWork,width,height,g_popover.pointer_left);
    g_popover.pointer_y=max(D(20),min((screen_icon.top+screen_icon.bottom)/2-origin.y,height-D(20)));
    UpdateTaskPopoverRegion();
    if(origin.x!=panel.left||origin.y!=panel.top)
        SetWindowPos(g_popover.window,NULL,origin.x,origin.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    if(g_window&&g_settings){RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);}
    InvalidateRect(g_popover.window,NULL,FALSE);
}

static void RepositionAnchoredTaskPopovers(void)
{
    if(!g_window||!IsWindowVisible(g_window)||IsIconic(g_window))return;
    TaskPopover *previous=g_active_popover;
    for(TaskPopover *panel=g_detached_popovers;panel;panel=panel->next){
        if(panel->detached||panel->dragging)continue;
        g_active_popover=panel;RepositionTaskPopover();
    }
    g_active_popover=previous;
}

#include "native_switch_sync.h"

static DWORD WINAPI JiraWorker(void *parameter)
{
    JiraJob *job=parameter;JiraConnection client;
    BOOL restarting=job->action==0&&!job->baseline.refresh_cache&&!job->baseline.count;
    if(JiraConnect(&client)){
        JiraSeedAccount(&client,&job->status_writes.scope);
        client.excluded_emails=job->excluded_emails;
        client.track_assignments=job->track_assignments;
        client.change_mask=job->change_mask;
        client.load_plan=TRUE;
        client.before_status_write=NativeStatusRemember;client.status_write_context=&job->status_writes;
        client.after_status_write=NativeStatusWriteOutcome;
        JiraConfigureAvatarCache(&client,job->cache_settings_path,job->cache_account_identity);
        JiraConfigureSnapshotCache(&client,job->cache_settings_path);
        if(job->action==4)client.cancelled=&g_comment_load_cancelled;
        if(job->automatic)client.cancelled=&g_auto_load_cancelled;
        if(job->action==0){
            job->success=job->loaded=restarting?
                JiraRefreshAfterRestart(&client,&job->baseline,&job->snapshot):
                JiraRefreshWithReporter(&client,&job->baseline,&job->snapshot);
        }
        else if(job->action==6){
            client.cancelled=&g_jira_closing;
            ULONGLONG now=GetTickCount64();
            if(now<job->status_deadline)job->success=job->loaded=JiraReadIssueStatusesWithin(&client,job->status_keys,
                job->status_key_count,&job->snapshot,(DWORD)min(15000,job->status_deadline-now));
            else wcscpy_s(client.error,256,L"Jira status synchronization timed out.");
        }
        else if(job->action==1)job->success=JiraReadTransitions(&client,job->key,&job->transitions);
        else if(job->action==4){job->success=job->loaded=JiraReadComments(&client,job->key,&job->comments);
            if(job->loaded){JiraLoadCommentImages(&client,job->key,&job->comments);JiraLoadCommentAuthorMedia(&client,&job->comments);}}
        else if(job->action==5){
            job->success=JiraPostComment(&client,job->key,job->transition_comment);
            if(!job->success)wcscpy_s(job->error,256,client.error);
            job->loaded=JiraReadComments(&client,job->key,&job->comments);
            if(job->loaded){JiraLoadCommentImages(&client,job->key,&job->comments);JiraLoadCommentAuthorMedia(&client,&job->comments);}
            if(job->success&&!job->loaded)job->success=FALSE;
            if(!job->success&&client.write_attempted){
                wchar_t detail[128];wcsncpy_s(detail,_countof(detail),job->error[0]?job->error:client.error,_TRUNCATE);
                swprintf(job->error,_countof(job->error),L"Comment may have been posted. %ls\n%ls",
                    job->loaded?L"Jira comments were reloaded.":L"Reload failed; check Jira before resending.",detail);
            }
        }
        else {
            if(job->action==3){
                job->success=JiraSwitch(&client,job->key);job->switch_unavailable=client.switch_unavailable;
                wcscpy_s(job->switch_status,128,client.switch_status);
            }
            else {
                /* Revalidate the chosen transition against this issue immediately before POST. */
                job->success=JiraReadTransitions(&client,job->key,&job->transitions);
                const JiraTransitionItem *available=NULL;
                if(job->success)for(int i=0;i<job->transitions.count;i++)if(!wcscmp(job->transition,job->transitions.items[i].id))available=&job->transitions.items[i];
                if(job->success&&!available){job->success=FALSE;wcscpy_s(client.error,256,L"Transition no longer available. No change made.");}
                if(available&&job->status_key_count&&(!_wcsicmp(available->status_name,L"In Progress")||!_wcsicmp(available->status_name,L"On Hold")))job->status_only=TRUE;
                if(job->success)job->success=JiraPostKnownTransitionWithInput(&client,job->key,available,
                    job->transition_field[0]?job->transition_field:NULL,
                    job->transition_option[0]?job->transition_option:NULL,
                    job->transition_comment[0]?job->transition_comment:NULL);
            }
            if(!job->success)wcscpy_s(job->error,256,client.error);
            for(int i=0;i<job->status_writes.count;i++)if(!wcscmp(job->status_writes.items[i].key,job->key)&&
                !_wcsicmp(job->status_writes.items[i].status_name,L"In Progress"))job->status_start=TRUE;
            /* Always reread after a possible write, including an ambiguous response. Never repeat POST. */
            job->loaded=job->status_only?JiraReadIssueStatuses(&client,job->status_keys,job->status_key_count,&job->snapshot):
                JiraRefreshWithReporter(&client,&job->baseline,&job->snapshot);
            if(job->switch_unavailable&&!job->loaded){job->switch_unavailable=FALSE;wcscpy_s(job->error,256,client.error);}
            if(!job->loaded&&job->success)job->success=FALSE;
            if(!job->success&&client.write_attempted){
                wchar_t detail[128];wcsncpy_s(detail,128,job->error[0]?job->error:client.error,_TRUNCATE);
                swprintf(job->error,256,L"Some changes may have succeeded. %ls\n%ls",
                    job->loaded?L"Actual Jira state was reloaded.":L"Reload failed; displayed tasks are stale. Refresh before further changes.",detail);
            }
        }
    }
    if(!job->loaded)job->failure=RefreshFailure(&client);
    if(job->loaded&&(job->status_only||job->action==6)&&NativeStatusSameScope(&job->status_writes.scope,&job->snapshot))
        JiraSnapshotCachePatchStatuses(&client,&job->snapshot);
    if(!job->success&&!job->error[0])wcscpy_s(job->error,256,client.error);
    if(job->automatic&&!job->loaded&&InterlockedCompareExchange(&g_auto_load_cancelled,0,0))job->paused=TRUE;
    JiraDisconnect(&client);
    if(!restarting||!job->loaded)JiraFreeSnapshot(&job->baseline);
    if(InterlockedCompareExchange(&g_jira_closing,0,0)||!PostMessageW(g_window,WM_JIRA_RESULT,0,(LPARAM)job)){
        JiraFreeSnapshot(&job->baseline);
        JiraFreeSnapshot(&job->snapshot);JiraFreeComments(&job->comments);free(job->status_writes.items);free(job->status_keys);free(job);
    }
    return 0;
}

static BOOL StartJiraJobWithInput(int action,const wchar_t *key,const wchar_t *transition,
    const wchar_t *field,const wchar_t *option,const wchar_t *comment,POINT anchor)
{
    if(g_jira_busy||g_update_handoff)return FALSE;
    if(action!=6&&!CommitNoteEdit(TRUE))return FALSE;
    if(action!=0&&action!=4&&action!=6 && (g_jira_stale||!g_updated_time.wYear)){
        MessageBoxW(g_window,g_russian?L"Сначала обновите задачи Jira кнопкой обновления.":L"Refresh Jira successfully before changing tasks.",APP_TITLE,MB_OK|MB_ICONINFORMATION);return FALSE;
    }
    JiraJob *job=calloc(1,sizeof(*job));if(!job)return FALSE;
    job->action=action;job->anchor=anchor;
    job->track_assignments=AlertEnabled(&g_notifications,ALERT_ASSIGN);
    job->change_mask=ALERT_FIELDS&~g_notifications.rules.disabled;
    job->automatic=action==0&&g_dispatching_auto_refresh;
    job->status_writes.scope=g_snapshot;job->status_writes.scope.items=NULL;job->status_writes.scope.count=0;
    job->status_writes.scope.periods=NULL;job->status_writes.scope.resolved=NULL;job->status_writes.scope.reporters=NULL;
    job->status_writes.scope.components=NULL;
    job->status_writes.scope.departures=NULL;job->status_writes.scope.departure_count=0;
    if(action==4||action==5){
        TaskPopover *panel=g_active_popover->window&&!_wcsicmp(g_active_popover->key,key)?g_active_popover:
            g_attached_popover.window&&!_wcsicmp(g_attached_popover.key,key)?&g_attached_popover:FindDetachedPopover(1,key);
        if(panel)job->popover_generation=panel->generation;
        if(action==4){g_comment_load_generation=job->popover_generation;InterlockedExchange(&g_comment_load_cancelled,0);}
    }
    wcscpy_s(job->excluded_emails,_countof(job->excluded_emails),g_notifications.excluded);
    wcscpy_s(job->cache_settings_path,_countof(job->cache_settings_path),g_settings_path);
    const wchar_t *cache_identity=g_snapshot.identity.account_id[0]?g_snapshot.identity.account_id:
        g_snapshot.identity.key[0]?g_snapshot.identity.key:g_snapshot.identity.name;
    wcsncpy_s(job->cache_account_identity,_countof(job->cache_account_identity),cache_identity,_TRUNCATE);
    if(key)wcsncpy_s(job->key,80,key,_TRUNCATE);
    if(transition)wcsncpy_s(job->transition,80,transition,_TRUNCATE);
    if(field)wcsncpy_s(job->transition_field,80,field,_TRUNCATE);
    if(option)wcsncpy_s(job->transition_option,80,option,_TRUNCATE);
    if(comment)wcsncpy_s(job->transition_comment,2048,comment,_TRUNCATE);
    if(!SwitchSyncCapture(job)){free(job->status_keys);free(job);return FALSE;}
    if(action==0||action==2||action==3){
        job->baseline=g_snapshot;job->baseline.items=NULL;job->baseline.periods=NULL;job->baseline.resolved=NULL;job->baseline.reporters=NULL;
        job->baseline.components=NULL;
        job->baseline.departures=NULL;
        if(g_snapshot.departure_count){
            size_t bytes=(size_t)g_snapshot.departure_count*sizeof(JiraDeparture);
            job->baseline.departures=malloc(bytes);
            if(!job->baseline.departures){free(job->status_keys);free(job);return FALSE;}
            memcpy(job->baseline.departures,g_snapshot.departures,bytes);
        }
        if(g_snapshot.count){
            job->baseline.items=malloc((size_t)g_snapshot.count*sizeof(*job->baseline.items));
            if(!job->baseline.items){JiraFreeSnapshot(&job->baseline);free(job->status_keys);free(job);return FALSE;}
            memcpy(job->baseline.items,g_snapshot.items,(size_t)g_snapshot.count*sizeof(*job->baseline.items));
            if(action!=0)for(int i=0;i<job->baseline.count;i++)if(key&&!_wcsicmp(key,job->baseline.items[i].key))JiraInvalidateDetail(&job->baseline,i);
        }
    }
    if(action==2||action==3)g_status_sync_warning=FALSE;
    if(action==2)job->completion_generation=CompletionSubmittingGeneration(key);
    if(job->automatic)InterlockedExchange(&g_auto_load_cancelled,0);
    g_jira_busy=TRUE;EnableWindow(g_refresh,FALSE);UpdateLastUpdated();
    if(action==0&&!g_updated_time.wYear)SetInitialView(INITIAL_LOADING);
    if(action==3&&key)BeginPendingSwitchFeedback(key);
    g_jira_thread=CreateThread(NULL,0,JiraWorker,job,0,NULL);
    if(!g_jira_thread){JiraFreeSnapshot(&job->baseline);free(job->status_keys);free(job);g_jira_busy=FALSE;g_jira_stale=TRUE;EndPendingSwitchFeedback();wcscpy_s(g_jira_message,256,L"Could not start background worker.");if(!g_updated_time.wYear)SetInitialView(INITIAL_FAILED);EnableWindow(g_refresh,TRUE);UpdateLastUpdated();return FALSE;}
    return TRUE;
}

static BOOL StartJiraJob(int action,const wchar_t *key,const wchar_t *transition,POINT anchor)
{return StartJiraJobWithInput(action,key,transition,NULL,NULL,NULL,anchor);}

static void ResetAutomaticRefresh(BOOL soon)
{
    ULONGLONG jitter=(GetTickCount64()^(ULONGLONG)GetCurrentProcessId()*2654435761u)%30001;
    g_auto_refresh_due=GetTickCount64()+(soon?5000:(ULONGLONG)g_refresh_minutes*60000)+jitter;
    if(g_window)SetTimer(g_window,3,5000,NULL);
}
static void RefreshWindowsPresence(void);
static BOOL TryInitialRefresh(void)
{
    if(g_initial_view!=INITIAL_WAIT||g_jira_busy||!IsWindowVisible(g_window)||IsIconic(g_window))return FALSE;
    RefreshWindowsPresence();
    if(!NativeAutoRefreshAllowed(g_pause_when_locked,&g_refresh_presence))return FALSE;
    if(!JiraHasAccount()){SetInitialView(INITIAL_SIGNED_OUT);return FALSE;}
    g_dispatching_auto_refresh=TRUE;BOOL started=StartJiraJob(0,NULL,NULL,(POINT){0});g_dispatching_auto_refresh=FALSE;
    if(started){g_auto_was_allowed=TRUE;ResetAutomaticRefresh(FALSE);}return started;
}
static void AutomaticRefreshTick(void)
{
    if(g_initial_view==INITIAL_SIGNED_OUT)return;
    if(TryInitialRefresh())return;
    RefreshWindowsPresence();
    BOOL allowed=NativeAutoRefreshAllowed(g_pause_when_locked,&g_refresh_presence);
    if(!allowed){g_auto_was_allowed=FALSE;return;}
    if(!g_auto_was_allowed){g_auto_was_allowed=TRUE;ResetAutomaticRefresh(TRUE);return;}
    if(GetTickCount64()>=g_auto_refresh_due){
        g_dispatching_auto_refresh=TRUE;BOOL started=StartJiraJob(0,NULL,NULL,(POINT){0});g_dispatching_auto_refresh=FALSE;
        if(started)ResetAutomaticRefresh(FALSE);
    }
}
static BOOL CurrentWindowsSessionLocked(BOOL *known)
{
    LPWSTR buffer=NULL;DWORD bytes=0;BOOL locked=TRUE;*known=FALSE;
    if(WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE,WTS_CURRENT_SESSION,WTSSessionInfoEx,&buffer,&bytes)&&
        bytes>=sizeof(WTSINFOEXW)&&((WTSINFOEXW*)buffer)->Level==1){
        LONG flags=((WTSINFOEXW*)buffer)->Data.WTSInfoExLevel1.SessionFlags;
        if(flags==WTS_SESSIONSTATE_UNLOCK){locked=FALSE;*known=TRUE;}
        else if(flags==WTS_SESSIONSTATE_LOCK)*known=TRUE;
    }
    if(buffer)WTSFreeMemory(buffer);return locked;
}
static void RefreshPresenceChanged(void)
{
    WeekTick(TRUE);RefreshWeek();
    g_auto_was_allowed=FALSE;
    if(!NativeAutoRefreshAllowed(g_pause_when_locked,&g_refresh_presence))InterlockedExchange(&g_auto_load_cancelled,1);
}
static void RefreshWindowsPresence(void)
{
    ULONGLONG now=GetTickCount64();if(g_refresh_presence.suspended||now<g_presence_next_check)return;
    /* Early logon may precede Terminal Services readiness. Never block the UI waiting for it. */
    if(!g_session_notifications_registered){
        HANDLE ready=OpenEventW(SYNCHRONIZE,FALSE,L"Global\\TermSrvReadyEvent");
        BOOL services_ready=!ready||WaitForSingleObject(ready,0)==WAIT_OBJECT_0;
        if(ready)CloseHandle(ready);
        if(services_ready)g_session_notifications_registered=WTSRegisterSessionNotification(g_window,NOTIFY_FOR_THIS_SESSION);
    }
    BOOL known=FALSE,locked=CurrentWindowsSessionLocked(&known);
    g_presence_next_check=now+(known&&g_session_notifications_registered?60000:5000);
    if(g_refresh_presence.locked!=locked){g_refresh_presence.locked=locked;RefreshPresenceChanged();}
}

#include "native_activity_history.h"

static BOOL InstallSnapshotWithBaseline(JiraSnapshot *snapshot,const JiraSnapshot *restored)
{
    const JiraSnapshot *before=&g_snapshot;
    if(!g_snapshot.count&&!g_snapshot.refresh_cache&&restored&&restored->refresh_cache&&
       restored->credential_stamp&&restored->credential_stamp==snapshot->credential_stamp&&
       NativeStatusSameScope(restored,snapshot))before=restored;
    NativeStatusActivity statuses;
    JiraActivityBatch activity={.detected=CurrentFileTime()};
    if(!NativeStatusCollectWithVisitor(before,snapshot,&g_status_writes,&statuses,
        g_notifications.statuses?StageStatusActivity:NULL,&activity))return FALSE;
    TaskItem *items=calloc((size_t)(snapshot->count+1),sizeof(*items));
    if(!items){ActivityFree(&activity.feed);return FALSE;}
    const wchar_t **keys=calloc((size_t)(snapshot->count+1),sizeof(*keys));
    BOOL *new_flags=calloc((size_t)(snapshot->count+1),sizeof(*new_flags));
    BOOL *reporter_only=calloc((size_t)(snapshot->count+1),sizeof(*reporter_only));
    BOOL *new_arrivals=calloc((size_t)(snapshot->count+1),sizeof(*new_arrivals));
    if(!keys||!new_flags||!reporter_only||!new_arrivals){
        free(items);free(keys);free(new_flags);free(reporter_only);free(new_arrivals);
        ActivityFree(&activity.feed);return FALSE;
    }
    for(int i=0;i<snapshot->count;i++){
        keys[i]=snapshot->items[i].key;
        reporter_only[i]=snapshot->items[i].reported_by_me&&!snapshot->items[i].assigned_to_me;
    }
    int newly_arrived=0,first_arrival=-1,comment_arrivals=0,first_comment=-1;
    BOOL new_state_loaded=NativeNewTasksSeedReporter(g_settings_path,snapshot->account,keys,reporter_only,snapshot->count)&&
        NativeNewTasksObserveWithArrivals(g_settings_path,snapshot->account,keys,snapshot->count,new_flags,&newly_arrived,&first_arrival,new_arrivals);
    if(!new_state_loaded)newly_arrived=0;
    /* A Jira project move may change the key while the stable issue ID
       stays the same. A confirmed return supersedes a new-key alert. */
    if(newly_arrived)for(int j=0;j<snapshot->assignment_count;j++){
        const JiraAssignmentEvent *change=&snapshot->assignments[j];
        if(change->kind!=JIRA_RETURNED)continue;
        for(int i=0;i<snapshot->count;i++)if(new_arrivals[i]&&!wcscmp(change->key,keys[i])){
            new_arrivals[i]=new_flags[i]=FALSE;newly_arrived--;
            NativeNewTaskMarkSeen(g_settings_path,snapshot->account,keys[i]);
            break;
        }
    }
    if(first_arrival>=0&&!new_arrivals[first_arrival]){
        first_arrival=-1;
        for(int i=0;i<snapshot->count;i++)if(new_arrivals[i]){first_arrival=i;break;}
    }
    free(keys);free(reporter_only);
    int status_count=g_status_count;
    BOOL same_scope=NativeStatusSameScope(&g_snapshot,snapshot);
    wchar_t status_ids[64][80],status_names[64][128];int categories[64];
    memcpy(status_ids,g_status_ids,sizeof(status_ids));memcpy(status_names,g_status_names,sizeof(status_names));
    memcpy(categories,g_status_categories,sizeof(categories));
    for(int i=0;i<snapshot->count;i++){
        JiraItem *source=&snapshot->items[i];int status=-1;
        for(int j=0;j<status_count;j++)if(!wcscmp(source->status_id,status_ids[j])){status=j;break;}
        if(status<0){
            if(status_count==64){free(items);free(new_flags);free(new_arrivals);ActivityFree(&activity.feed);return FALSE;}
            status=status_count++;
            wcscpy_s(status_ids[status],80,source->status_id);
        }
        wcscpy_s(status_names[status],128,source->status_name);
        categories[status]=!wcscmp(source->category,L"done")?2:!wcscmp(source->category,L"indeterminate")?1:0;
        items[i]=(TaskItem){source->key,source->summary,(TaskStatus)status,
            source->assigned_to_me&&!_wcsicmp(source->status_name,L"In Progress"),source->latest_comment,NULL};
        items[i].snapshot_index=i;
        items[i].is_new=new_state_loaded&&new_flags[i];
        if(g_notifications.tasks&&new_state_loaded&&new_arrivals[i])
            StageJiraActivity(&activity.feed,ACTIVITY_TASK,source,NULL,activity.detected);
        items[i].assigned_to_me=source->assigned_to_me;
        items[i].reported_by_me=source->reported_by_me;
        items[i].latest_comment_id=source->latest_comment_id;
        items[i].due_date=source->due_date;
        if(snapshot->periods)items[i].plan=snapshot->periods[i];
        items[i].created_utc=source->created_utc;
        if(snapshot->resolved)items[i].resolved_utc=snapshot->resolved[i];
        int old_index=TaskByKey(source->key);
        if(old_index>=0&&same_scope){
            items[i].folder_unavailable=g_tasks[old_index].folder_unavailable;
            items[i].folder_error=g_tasks[old_index].folder_error;
            items[i].folder_recheck=g_tasks[old_index].folder_recheck||g_tasks[old_index].folder_watch;
            items[i].folder_revision=g_tasks[old_index].folder_revision;
            items[i].folder_checked_at=g_tasks[old_index].folder_checked_at;
            items[i].folder_shake_started=g_tasks[old_index].folder_shake_started;
        }
        /* Only previously excluded authors' historical comments are a baseline. */
        if(NativeCommentIsRevealedHistory(g_settings_path,source->latest_comment_email,source->latest_comment_created))
            NativeCommentMarkSeen(g_settings_path,snapshot->account,source->key,source->latest_comment_id);
        BOOL own_comment=JiraLatestCommentIsOwn(source,snapshot),comment_arrived=FALSE;
        if(!NativeCommentObserveArrival(g_settings_path,snapshot->account,source->key,source->latest_comment_id,own_comment,&items[i].unread_comment,&comment_arrived))
            items[i].unread_comment=FALSE;
        if(comment_arrived){
            if(first_comment<0)first_comment=i;
            comment_arrivals++;
            if(g_notifications.comments)
                StageJiraActivity(&activity.feed,ACTIVITY_COMMENT,source,NULL,activity.detected);
        }
        if(old_index>=0){
            if(items[i].unread_comment&&g_tasks[old_index].latest_comment_id&&
               !wcscmp(g_tasks[old_index].latest_comment_id,items[i].latest_comment_id))
                items[i].comment_pulse_started=g_tasks[old_index].comment_pulse_started;
        }
        if(!NativeNoteLoadAllocated(g_settings_path,snapshot->account,source->key,&items[i].local_note)){
            items[i].note_load_failed=TRUE;
            if(old_index>=0&&!_wcsicmp(snapshot->account,g_snapshot.account)&&g_tasks[old_index].local_note)
                items[i].local_note=DuplicateWide(g_tasks[old_index].local_note);
        }
    }
    int assignment_count=0;ActivityEntry first_assignment={0};
    if(AlertEnabled(&g_notifications,ALERT_ASSIGN))for(int i=0;i<snapshot->assignment_count;i++){
        const JiraAssignmentEvent *change=&snapshot->assignments[i];
        ActivityEntry entry={.detected=activity.detected,.occurred=change->occurred,.unread=TRUE};
        entry.kind=change->kind==JIRA_RETURNED?ACTIVITY_RETURNED:
            change->kind==JIRA_TRANSFERRED?ACTIVITY_TRANSFERRED:ACTIVITY_UNASSIGNED;
        wcscpy_s(entry.key,_countof(entry.key),change->key);
        wcscpy_s(entry.reference,_countof(entry.reference),change->revision);
        if(change->owner[0])_snwprintf_s(entry.detail,_countof(entry.detail),_TRUNCATE,L"→ %ls · %ls",change->owner,change->summary);
        else wcscpy_s(entry.detail,_countof(entry.detail),change->summary);
        if(ActivityInsert(&activity.feed,&entry)){
            if(!assignment_count)first_assignment=entry;
            assignment_count++;
        }
    }
    free(snapshot->assignments);snapshot->assignments=NULL;snapshot->assignment_count=0;
    free(new_flags);
    free(new_arrivals);
    g_status_count=status_count;
    memcpy(g_status_ids,status_ids,sizeof(status_ids));memcpy(g_status_names,status_names,sizeof(status_names));
    memcpy(g_status_categories,categories,sizeof(categories));
    /* Stable active-first display, independent from the server's update order. */
    for(int i=1;i<snapshot->count;i++)if(items[i].active){
        TaskItem value=items[i];int j=i;while(j>0&&!items[j-1].active){items[j]=items[j-1];j--;}items[j]=value;
    }
    NativeStatusMarksObserve(&g_status_marks,g_settings_path,before,snapshot,&g_status_writes,g_notifications.statuses,TRUE);
    FreeTaskItems();JiraFreeSnapshot(&g_snapshot);
    g_snapshot=*snapshot;memset(snapshot,0,sizeof(*snapshot));g_tasks=items;g_task_count=g_snapshot.count;
    if(!same_scope)g_activity_reveal_key[0]=g_activity_pulse_key[0]=0;
    free(g_status_writes.items);g_status_writes=(NativeStatusWrites){0};
    g_flash_task=-1;KillTimer(g_list,2);g_status_pulse_task=-1;KillTimer(g_list,4);KillTimer(g_list,7);
    g_comment_attention_animating=FALSE;
    g_pressed_indicator_task=-1;g_pressed_indicator_kind=TASK_ROW_ACTION_NONE;g_context_task=-1;
    g_hover_row=-1;g_hover_status=g_hover_key=g_hover_title=g_hover_note=g_hover_comment=g_hover_folder=FALSE;
    GetLocalTime(&g_updated_time);RefreshTaskList();RefreshWidgetFolderDetailsRows();CheckVisibleTaskFolders();UpdateTooltips();
    SetActivityScope(&g_snapshot);
    g_activity_checked=activity.detected;
    BOOL activity_changed=FALSE;
    for(UINT i=activity.feed.count;i>0;i--)
        activity_changed|=ActivityInsert(&g_activity_feed,&activity.feed.entries[i-1]);
    ActivityFree(&activity.feed);
    FieldAlerts fields={0};
    BOOL collapsed=g_widget_collapsed_at==g_activity_feed.count;
    for(int i=0;i<g_snapshot.change_count;i++)
        activity_changed|=RecordFieldChange(g_snapshot.changes+i,activity.detected,&fields);
    free(g_snapshot.changes);g_snapshot.changes=NULL;g_snapshot.change_count=g_snapshot.change_capacity=0;
    /* Local edits go to history without reopening a manually hidden feed. */
    if(collapsed&&!fields.unread)
        g_widget_collapsed_at=g_activity_feed.count;
    g_activity_dirty|=activity_changed;
    SaveActivityHistory();
    if(activity_changed)RefreshDesktopWidgetFeed();
    else RefreshDesktopWidgetActivityCaption();
    for(TaskPopover *popover=g_detached_popovers;popover;popover=popover->next){
        if(popover->kind!=1)continue;
        TaskPopover *previous=g_active_popover;g_active_popover=popover;
        RefreshPopoverTitle();
        RECT header={popover->body_left,0,popover->body_right,D(35)};
        InvalidateRect(popover->window,&header,FALSE);g_active_popover=previous;
    }
    InvalidateRect(g_tab_reported,NULL,FALSE);InvalidateRect(g_tab_assigned,NULL,FALSE);
    ShowJiraActivityNotification(g_notifications.tasks?newly_arrived:0,first_arrival>=0?&g_snapshot.items[first_arrival]:NULL,
        g_notifications.comments?comment_arrivals:0,first_comment>=0?&g_snapshot.items[first_comment]:NULL,
        g_notifications.statuses?&statuses:NULL,statuses.first>=0?&g_snapshot.items[statuses.first]:NULL,assignment_count,&first_assignment,&fields);
    return TRUE;
}

static BOOL InstallSnapshot(JiraSnapshot *snapshot)
{return InstallSnapshotWithBaseline(snapshot,NULL);}

static void ShowJiraJobError(const JiraJob *job)
{
    if(job->action==3&&job->switch_unavailable&&job->loaded){
        BOOL managed=!_wcsicmp(job->switch_status,L"In Review")||!_wcsicmp(job->switch_status,L"Review")||
            !_wcsicmp(job->switch_status,L"Upload project")||!_wcsicmp(job->switch_status,L"Done");
        BOOL pause=!_wcsicmp(job->switch_status,L"In Progress");
        wchar_t text[512];
        swprintf(text,_countof(text),g_russian?L"%ls сейчас в статусе «%ls».\n\n%ls":L"%ls is currently in “%ls”.\n\n%ls",job->key,job->switch_status,
            managed?(g_russian?L"Возврат задачи в «In Progress» выполняет менеджер.":L"A manager handles returning the task to “In Progress”."):
                pause?(g_russian?L"Переход в «On Hold» недоступен для вашего аккаунта.":L"The transition to “On Hold” is unavailable for your account."):
                    (g_russian?L"Переход в «In Progress» недоступен для вашего аккаунта.":L"The transition to “In Progress” is unavailable for your account."));
        MessageBoxW(g_window,text,managed?(g_russian?L"Невозможно вернуть задачу в работу":L"Unable to return the task to work"):
            pause?(g_russian?L"Невозможно приостановить работу над задачей":L"Unable to pause work on the task"):
                (g_russian?L"Невозможно начать работу над задачей":L"Unable to start work on the task"),MB_OK|MB_ICONINFORMATION);
    }else MessageBoxW(g_window,job->error,APP_TITLE,MB_OK|MB_ICONWARNING);
}
static void UpdateTaskCommentSummary(const JiraJob *job,BOOL seen)
{
    if(!job->loaded||!job->comments.count||!NativeStatusSameScope(&job->status_writes.scope,&g_snapshot))return;
    int index=TaskByKey(job->key);
    if(index<0)return;
    const JiraComment *latest=&job->comments.items[job->comments.count-1];
    for(int i=0;i<g_snapshot.count;i++){
        JiraItem *item=&g_snapshot.items[i];
        if(_wcsicmp(item->key,job->key))continue;
        wcscpy_s(item->latest_comment,_countof(item->latest_comment),latest->body);
        wcscpy_s(item->latest_comment_id,_countof(item->latest_comment_id),latest->id);
        wcscpy_s(item->latest_comment_author,_countof(item->latest_comment_author),latest->author);
        wcscpy_s(item->latest_comment_email,_countof(item->latest_comment_email),latest->email);
        wcscpy_s(item->latest_comment_created,_countof(item->latest_comment_created),latest->created);
        item->latest_comment_identity=latest->identity;JiraInvalidateDetail(&g_snapshot,i);
        g_tasks[index].latest_comment=item->latest_comment;g_tasks[index].latest_comment_id=item->latest_comment_id;
        if(seen)MarkCommentSeen(index);
        InvalidateRect(g_list,NULL,FALSE);break;
    }
}

static void FinishJiraJob(JiraJob *job)
{
    g_comment_load_generation=0;
    if(g_jira_thread){CloseHandle(g_jira_thread);g_jira_thread=NULL;}
    g_jira_busy=FALSE;EnableWindow(g_refresh,TRUE);
    if(job->automatic&&job->paused){
        if(!g_updated_time.wYear)SetInitialView(INITIAL_WAIT);
        JiraFreeSnapshot(&job->snapshot);JiraFreeComments(&job->comments);free(job->status_keys);free(job->status_writes.items);free(job);UpdateLastUpdated();return;
    }
    if(job->action==6){
        SwitchSyncFinished(job);JiraFreeSnapshot(&job->snapshot);free(job->status_keys);free(job);
        UpdateLastUpdated();WeekTick(TRUE);RefreshWeek();RefreshPlan();return;
    }
    if(job->action==4||job->action==5){
        TaskPopover *previous=g_active_popover;
        TaskPopover *recipient=g_attached_popover.window&&g_attached_popover.kind==1&&
            !_wcsicmp(g_attached_popover.key,job->key)?&g_attached_popover:FindDetachedPopover(1,job->key);
        if(recipient&&job->popover_generation&&recipient->generation!=job->popover_generation)recipient=NULL;
        if(recipient||job->action==5)UpdateTaskCommentSummary(job,recipient!=NULL);
        if(recipient)g_active_popover=recipient;
        if(recipient){
            g_popover.loading=g_popover.sending=FALSE;
            if(job->loaded){
                JiraFreeComments(&g_popover.comments);g_popover.comments=job->comments;
                memset(&job->comments,0,sizeof(job->comments));
            }
            wcscpy_s(g_popover.error,_countof(g_popover.error),job->success?L"":job->error);
            if(job->action==5&&job->success)SetWindowTextW(g_popover.input,L"");
            RefreshTaskPopover();InvalidateRect(g_list,NULL,FALSE);
        }
        g_active_popover=previous;
        UpdateLastUpdated();
        JiraFreeComments(&job->comments);free(job);return;
    }
    if(job->action==3)EndPendingSwitchFeedback();
    ProgressFeedback progress_feedback=ProgressFeedbackPrepare(job);
    RowLiftPending row_lift=RowLiftPrepare(progress_feedback.key);
    if(job->status_writes.count){
        free(g_status_writes.items);g_status_writes=job->status_writes;job->status_writes=(NativeStatusWrites){0};
    }
    CompletionFeedbackPrepare(job);
    g_defer_task_paint=progress_feedback.key[0]!=0;
    if(job->loaded&&!(job->status_only?InstallIssueStatuses(&job->snapshot,job->key):
        job->baseline.refresh_cache?InstallSnapshotWithBaseline(&job->snapshot,&job->baseline):InstallSnapshot(&job->snapshot))){
        job->success=FALSE;wcscpy_s(job->error,256,L"Cannot display Jira list: memory or status limit exceeded.");job->loaded=FALSE;
    }
    JiraFreeSnapshot(&job->baseline);
    if(job->loaded&&!job->status_only)RefreshSettingsAccountInfo();
    ProgressFeedbackCommit(&progress_feedback,job->success&&job->loaded);
    if(job->status_only){SwitchSyncArm(job);SwitchSyncResolve();}
    else if(job->loaded){g_status_sync_warning=FALSE;SwitchSyncResolve();}
    if(g_defer_task_paint){g_defer_task_paint=FALSE;SendMessageW(g_list,WM_SETREDRAW,TRUE,0);}
    if(job->action!=1){
        g_jira_stale=!job->loaded;
        g_sync_failure=job->loaded?SYNC_FAILED:job->failure;
    }
    if(job->success&&!g_status_sync_warning)g_jira_message[0]=0;
    else if(!job->success)wcscpy_s(g_jira_message,256,job->error);
    if(job->action==0&&g_initial_view!=INITIAL_NONE&&g_initial_view!=INITIAL_READY)
        SetInitialView(job->loaded?INITIAL_READY:INITIAL_FAILED);
    UpdateLastUpdated();
    RefreshPlan();
    WeekTick(TRUE);RefreshWeek();
    CompletionJobFinished(job);
    if(!job->success && job->action)ShowJiraJobError(job);
    if(job->success&&job->action==1){
        HMENU menu=CreateStatusTransitionsMenu(&job->transitions);
        /* Prevent periodic refresh from changing the target while its menu is open. */
        g_jira_busy=TRUE;
        int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,job->anchor.x,job->anchor.y,0,g_window,NULL);
        g_jira_busy=FALSE;DestroyNativeMenu(menu);
        if(command>=3000&&command<3000+job->transitions.count){
            JiraTransitionItem *transition=&job->transitions.items[command-3000];
            if(transition->rating_count>0&&transition->field_count==1){
                OpenCompletionEditor(transition,job->key,TRUE);
            }else if(transition->field_count>0){
                MessageBoxW(g_window,g_russian?L"Этот переход содержит поля, которые " APP_TITLE L" пока не поддерживает. Выполните его в Jira.":L"This transition contains fields that " APP_TITLE L" does not support yet. Complete it in Jira.",APP_TITLE,MB_OK|MB_ICONINFORMATION);
            }else StartJiraJob(2,job->key,transition->id,(POINT){0});
        }
    }
    RowLiftBegin(&row_lift);
    JiraFreeSnapshot(&job->snapshot);JiraFreeComments(&job->comments);free(job->status_writes.items);free(job->status_keys);free(job);
}

static void OpenPortal(void)
{
    ShellExecuteW(g_window, L"open", L"https://portal.kama.gs/company/building_access.php", NULL, NULL, SW_SHOWNORMAL);
}

static void ApplyInterfaceDensity(int density)
{
    if(g_density==density)return;
    g_density=density;
    UpdateFonts();
    RefreshPlan();
    RefreshWeek();
    UpdateTooltips();
    RECT client;
    GetClientRect(g_window, &client);
    LayoutControls(client.right, client.bottom);
    LayoutTaskPopoverContents();
    RepositionTaskPopover();RefreshTaskPopover();
    for(TaskPopover *item=g_detached_popovers;item;item=item->next){
        TaskPopover *previous=g_active_popover;g_active_popover=item;
        LayoutTaskPopoverContents();RepositionTaskPopover();RefreshTaskPopover();g_active_popover=previous;
    }
    RedrawWindow(g_window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

static POINT TimerMenuAnchor(RECT timer_rect,RECT visible_frame)
{
    POINT anchor={visible_frame.left,timer_rect.bottom};return anchor;
}

static void ToggleWorkdayCountdown(void)
{
    if(g_update_handoff||g_allow_close)return;
    BOOL was_overrun=TimerShowsOverrun();
    g_timer_countdown=!g_timer_countdown;
    UpdateTimer();
    if(was_overrun!=TimerShowsOverrun()){
        RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);
    }
    RedrawWindow(g_timer,NULL,NULL,RDW_INVALIDATE|RDW_UPDATENOW);
    RepaintDesktopWidgetTimer();
    WritePrivateProfileStringW(L"Timer",L"Countdown",g_timer_countdown?L"1":L"0",g_settings_path);
}

static int TrackWorkdayMenu(HWND owner,POINT anchor,UINT alignment)
{
    HMENU menu = CreateNativeMenu();
    AddNativeMenuItem(menu, MF_STRING, IDM_TIMER_RESET,
        g_russian ? L"Изменить начало дня…" : L"Change start time…");
    unsigned minutes=WorkdayDurationMinutes();wchar_t duration[80];
    swprintf(duration,_countof(duration),g_russian?L"Длительность рабочего дня (%02u:%02u)…":
        L"Workday length (%02u:%02u)…",minutes/60,minutes%60);
    AddNativeMenuItem(menu,MF_STRING,IDM_TIMER_DURATION,duration);
    AddNativeMenuItem(menu,MF_STRING,IDC_WEEK,g_russian?L"Статистика…":L"Statistics…");
    AddNativeMenuItem(menu, MF_STRING, IDM_TIMER_PORTAL,
        g_russian ? L"Анализ рабочего времени ↗" : L"Work time analysis ↗");
    MarkNativeMenuPlain(menu);
    int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_LEFTALIGN|alignment,anchor.x,anchor.y,0,owner,NULL);
    DestroyNativeMenu(menu);
    return command;
}

static void ShowTimerMenu(void)
{
    if(g_update_handoff)return;
    RECT timer_rect;
    GetWindowRect(g_timer,&timer_rect);
    RECT visible_frame;
    if(FAILED(DwmGetWindowAttribute(g_window,DWMWA_EXTENDED_FRAME_BOUNDS,&visible_frame,sizeof(visible_frame))))
        GetWindowRect(g_window,&visible_frame);
    POINT anchor=TimerMenuAnchor(timer_rect,visible_frame);
    int command=TrackWorkdayMenu(g_window,anchor,TPM_TOPALIGN);
    if (command == IDM_TIMER_RESET || command == IDM_TIMER_DURATION) {
        BeginWorkdayEdit(command==IDM_TIMER_RESET?WORKDAY_EDIT_START:WORKDAY_EDIT_DURATION);
    } else if (command == IDC_WEEK) {
        ShowWeek();
    } else if (command == IDM_TIMER_PORTAL) {
        OpenPortal();
    }
    RECT client;GetClientRect(g_window,&client);LayoutControls(client.right,client.bottom);
}

static void AddTrayIcon(void)
{
    ZeroMemory(&g_tray, sizeof(g_tray));
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_window;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAYICON;
    g_tray.hIcon = LoadAppIcon(TRUE);
    wcscpy_s(g_tray.szTip, _countof(g_tray.szTip), APP_TITLE);
    Shell_NotifyIconW(NIM_ADD, &g_tray);
}

static void ShowJiraActivityNotification(int task_count,const JiraItem *first_task,int comment_count,const JiraItem *first_comment,
    const NativeStatusActivity *statuses,const JiraItem *first_status,int assignment_count,const ActivityEntry *first_assignment,
    const FieldAlerts *fields)
{
    if(g_notifications_muted)return;
    AlertRules rules=g_notifications.rules;
    if(!AlertMode(rules,ALERT_TASK))task_count=0;
    if(!AlertMode(rules,ALERT_COMMENT))comment_count=0;
    if(!AlertMode(rules,ALERT_ASSIGN))assignment_count=0;
    if(!AlertMode(rules,ALERT_STATUS))statuses=NULL;
    int status_count=statuses?statuses->count:0;
    BOOL sound=(task_count&&AlertMode(rules,ALERT_TASK)==2)||(comment_count&&AlertMode(rules,ALERT_COMMENT)==2)||
        (status_count&&AlertMode(rules,ALERT_STATUS)==2)||(assignment_count&&AlertMode(rules,ALERT_ASSIGN)==2);
    if(fields&&fields->count){
        if(!assignment_count)first_assignment=&fields->first;
        assignment_count+=fields->count;
        sound|=fields->sound;
    }
    if(task_count<1&&comment_count<1&&status_count<1&&assignment_count<1)return;
    NOTIFYICONDATAW notice=g_tray;
    notice.uFlags=NIF_INFO;
    notice.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    BOOL combined=task_count>0&&comment_count>0;
    if(assignment_count>0){
        int more=assignment_count-1+task_count+comment_count+status_count;
        wcscpy_s(notice.szInfoTitle,_countof(notice.szInfoTitle),WidgetEventTitle(first_assignment->kind));
        swprintf(notice.szInfo,_countof(notice.szInfo),L"%.60ls · %.155ls",first_assignment->key,first_assignment->detail);
        if(more){
            size_t used=wcslen(notice.szInfo);
            swprintf(notice.szInfo+used,_countof(notice.szInfo)-used,g_russian?L" · ещё %d":L" · %d more",more);
        }
        SendActivityBalloon(&notice,sound);return;
    }
    if(status_count>0){
        BOOL mixed=task_count>0||comment_count>0;
        wcscpy_s(notice.szInfoTitle,_countof(notice.szInfoTitle),mixed?(g_russian?L"Обновления Jira":L"Jira updates"):
            (g_russian?L"Изменение статуса Jira":L"Jira status change"));
        if(mixed)swprintf(notice.szInfo,_countof(notice.szInfo),g_russian?L"Новых задач: %d · С комментариями: %d · Смен статуса: %d\n":L"New tasks: %d · With comments: %d · Status changes: %d\n",task_count,comment_count,status_count);
        size_t used=wcslen(notice.szInfo);if(!mixed){used=0;notice.szInfo[0]=0;}
        if(first_status)_snwprintf_s(notice.szInfo+used,_countof(notice.szInfo)-used,_TRUNCATE,L"%.40ls: %.54ls → %.54ls",first_status->key,statuses->previous,first_status->status_name);
        if(status_count>1){used=wcslen(notice.szInfo);swprintf(notice.szInfo+used,_countof(notice.szInfo)-used,g_russian?L" · ещё %d":L" · %d more",status_count-1);}
        SendActivityBalloon(&notice,sound);return;
    }
    const JiraItem *first=comment_count?first_comment:first_task;int count=comment_count?comment_count:task_count;
    wcscpy_s(notice.szInfoTitle,_countof(notice.szInfoTitle),combined?(g_russian?L"Новые задачи и комментарии Jira":L"New Jira tasks and comments"):
        comment_count?(g_russian?L"Новые комментарии Jira":L"New Jira comments"):(g_russian?L"Новые задачи Jira":L"New Jira tasks"));
    if(combined)swprintf(notice.szInfo,_countof(notice.szInfo),g_russian?L"Новых задач: %d · Задач с комментариями: %d":L"New tasks: %d · Tasks with comments: %d",task_count,comment_count);
    else if(count==1&&first)
        swprintf(notice.szInfo,_countof(notice.szInfo),L"%ls — %.180ls",first->key,first->summary);
    else swprintf(notice.szInfo,_countof(notice.szInfo),comment_count?(g_russian?L"Задач с новыми комментариями: %d":L"Tasks with new comments: %d"):
        (g_russian?L"Добавлено задач: %d":L"New tasks: %d"),count);
    SendActivityBalloon(&notice,sound);
}

static void EndWorkdayEdit(void)
{
    g_workday_edit=WORKDAY_EDIT_NONE;
    ShowWindow(g_start_edit,SW_HIDE);ShowWindow(g_timer,SW_SHOWNA);
    UpdateTimer();
    RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);
}

static void PrefillWorkdayEdit(HWND edit,WorkdayEdit mode)
{
    unsigned hour,minute;
    if(mode==WORKDAY_EDIT_DURATION){
        unsigned minutes=WorkdayDurationMinutes();hour=minutes/60;minute=minutes%60;
    }else{
        SYSTEMTIME time;
        if(!g_workday_started||!FileTimeToLocalSystem(g_workday_started,&time))GetLocalTime(&time);
        hour=time.wHour;minute=time.wMinute;
    }
    wchar_t text[16];swprintf(text,16,L"%02u:%02u",hour,minute);
    SetWindowTextW(edit,text);
}

static void BeginWorkdayEdit(WorkdayEdit mode)
{
    PrefillWorkdayEdit(g_start_edit,mode);g_workday_edit=mode;
    RECT client;GetClientRect(g_window,&client);LayoutFooterControls(client.right,client.bottom);
    ShowWindow(g_timer,SW_HIDE);ShowWindow(g_start_edit,SW_SHOWNA);
    SetFocus(g_start_edit);SendMessageW(g_start_edit,EM_SETSEL,0,-1);
}

static BOOL SaveWorkdayEdit(HWND edit,WorkdayEdit mode)
{
    if(g_update_handoff||mode==WORKDAY_EDIT_NONE)return FALSE;
    wchar_t text[16];int hour,minute;
    GetWindowTextW(edit,text,_countof(text));
    SYSTEMTIME local,utc;FILETIME file;ULARGE_INTEGER value;
    GetLocalTime(&local);
    BOOL valid=ParseStartTime(text,&hour,&minute);
    if(valid&&mode==WORKDAY_EDIT_DURATION){
        unsigned minutes=ReadWorkdayDuration(edit),date=WorkdayDateKey(&local);
        if(minutes){
            wchar_t duration[32];swprintf(duration,_countof(duration),L"%u:%u",date,minutes);
            if(WritePrivateProfileStringW(L"Timer",L"DurationToday",duration,g_settings_path)){
                g_workday_duration_date=date;g_workday_duration_minutes=minutes;return TRUE;
            }
        }
    }else if(valid){
        local.wHour=(WORD)hour;local.wMinute=(WORD)minute;local.wSecond=local.wMilliseconds=0;
        if(TzSpecificLocalTimeToSystemTime(NULL,&local,&utc)&&SystemTimeToFileTime(&utc,&file)){
            value.LowPart=file.dwLowDateTime;value.HighPart=file.dwHighDateTime;
            if(value.QuadPart<=CurrentFileTime()){
                wchar_t started[32];
                swprintf(started,_countof(started),L"%llu",value.QuadPart);
                if(WritePrivateProfileStringW(L"Timer",L"Started",started,g_settings_path)){
                    g_workday_started=value.QuadPart;
                    return TRUE;
                }
            }
        }
    }
    MessageBeep(MB_ICONWARNING);SendMessageW(edit,EM_SETSEL,0,-1);
    return FALSE;
}

static LRESULT CALLBACK StartEditProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    if(message==WM_GETDLGCODE)return DLGC_WANTALLKEYS;
    if(message==WM_KILLFOCUS && g_workday_edit)EndWorkdayEdit();
    if(message==WM_KEYDOWN && wp==VK_ESCAPE){EndWorkdayEdit();SetFocus(g_timer);return 0;}
    if(message==WM_KEYDOWN && wp==VK_RETURN){
        if(SaveWorkdayEdit(window,g_workday_edit)){EndWorkdayEdit();SetFocus(g_timer);}
        return 0;
    }
    if(message==WM_CHAR&&(wp==VK_RETURN||wp==VK_ESCAPE))return 0;
    return DefSubclassProc(window,message,wp,lp);
}

static int SelectTrayTasks(int *indices,int limit)
{
    int count=0;limit=min(30,max(1,limit));
    for(int i=0;i<g_task_count&&count<limit;i++)if(g_tasks[i].assigned_to_me&&!IsDoneStatus(g_tasks[i].status))indices[count++]=i;
    return count;
}
static void ShowTrayMenu(void)
{
    HMENU menu = CreateNativeMenu();
    const wchar_t *active_label = g_russian ? L"Нет активной задачи" : L"No active task";
    wchar_t active_text[128];
    for (int i = 0; i < g_task_count; ++i) {
        if (g_tasks[i].active) {
            swprintf(active_text, 128, L"%ls · %ls", g_tasks[i].key, g_tasks[i].summary);
            active_label = active_text;
            break;
        }
    }
    AddNativeMenuItem(menu, MF_STRING | MF_DISABLED, 0, active_label);
    AddNativeMenuItem(menu, MF_SEPARATOR, 0, NULL);
    int indices[30];wchar_t keys[30][80];int count=SelectTrayTasks(indices,g_tray_task_count);
    for(int i=0;i<count;i++){
        TaskItem *task=&g_tasks[indices[i]];wcscpy_s(keys[i],80,task->key);
        wchar_t label[160];swprintf(label,160,L"%ls  %.60ls",task->key,task->summary);
        AddNativeMenuItem(menu,MF_STRING|(task->active?MF_CHECKED:0)|((g_jira_busy||g_jira_stale)?MF_DISABLED:0),2400+i,label);
    }
    if(count)AddNativeMenuItem(menu,MF_SEPARATOR,0,NULL);
    AddNativeMenuItem(menu, MF_STRING, IDM_TRAY_OPEN, g_russian ? L"Открыть " APP_TITLE : L"Open " APP_TITLE);
    if(g_desktop_widget_enabled){
        const wchar_t *label=DesktopWidgetVisible()?(g_russian?L"Скрыть виджет":L"Hide widget"):
            (g_russian?L"Показать виджет":L"Show widget");
        AddNativeMenuItem(menu,MF_STRING,IDM_TRAY_WIDGET,label);
    }
    AddNativeMenuItem(menu,MF_STRING,IDM_TRAY_MUTE,NotificationMuteAction());
    AddNativeMenuItem(menu, MF_STRING, IDM_TRAY_EXIT, g_russian ? L"Выйти" : L"Exit");
    POINT cursor;
    GetCursorPos(&cursor);
    SetForegroundWindow(g_window);
    int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_BOTTOMALIGN,
        cursor.x, cursor.y, 0, g_window, NULL);
    DestroyNativeMenu(menu);
    if(command>=2400&&command<2400+count)StartJiraJob(3,keys[command-2400],NULL,(POINT){0});
    if (command == IDM_TRAY_OPEN) {
        ShowWindow(g_window, SW_RESTORE);
        SetForegroundWindow(g_window);
    } else if (command == IDM_TRAY_WIDGET) {
        ToggleDesktopWidgetVisibility();
    } else if (command == IDM_TRAY_MUTE) {
        ToggleNotificationMute();
    } else if (command == IDM_TRAY_EXIT) {
        g_shutdown_reason = L"user_tray_exit";
        g_allow_close = TRUE;
        SendMessageW(g_window,WM_CLOSE,0,0);
    }
    PostMessageW(g_window, WM_NULL, 0, 0);
}

static void CreateTaskList(void)
{
    g_list = CreateWindowExW(0, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_SHOWSELALWAYS,
        0, 0, 0, 0, g_window, (HMENU)(INT_PTR)IDC_TASKS, g_instance, NULL);
    ListView_SetExtendedListViewStyle(g_list,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SetControlFont(g_list);
    SetWindowSubclass(g_list,ListProcedure,1,0);
    const wchar_t *headers[] = { L"#", L"ЗАДАЧА", L"НАЗВАНИЕ", L"КОММЕНТАРИИ", L"СТАТУС", L"СРОК" };
    int widths[] = { 42, 126, 420, 0, 160, 0 };
    for (int i = 0; i < 6; ++i) {
        LVCOLUMNW column = { 0 };
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        column.pszText = (wchar_t *)headers[i];
        column.cx = widths[i];
        column.fmt = i == 0 ? LVCFMT_RIGHT : i==DUE_COLUMN?LVCFMT_CENTER:LVCFMT_LEFT;
        ListView_InsertColumn(g_list, i, &column);
    }
    int order[]={0,1,2,3,DUE_COLUMN,STATUS_COLUMN};ListView_SetColumnOrderArray(g_list,6,order);
}

static void CreateControls(void)
{
    g_dpi=GetDpiForWindow(g_window);
    UpdateFonts();

    g_tab_assigned = CreateOwnerButton(g_window, IDC_TAB_ASSIGNED, L"");
    g_tab_reported = CreateOwnerButton(g_window, IDC_TAB_REPORTED, L"");
    SetWindowLongPtrW(g_tab_assigned,GWL_STYLE,GetWindowLongPtrW(g_tab_assigned,GWL_STYLE)|WS_CLIPSIBLINGS);
    SetWindowLongPtrW(g_tab_reported,GWL_STYLE,GetWindowLongPtrW(g_tab_reported,GWL_STYLE)|WS_CLIPSIBLINGS);
    g_search = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 0, 0, g_window, (HMENU)(INT_PTR)IDC_SEARCH, g_instance, NULL);
    SetControlFont(g_search);
    g_clear_search = CreateOwnerButton(g_window, IDC_CLEAR_SEARCH, L"Clear search");
    g_search_count=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|SS_RIGHT|SS_CENTERIMAGE,
        0,0,0,0,g_window,NULL,g_instance,NULL);
    g_filter = CreateOwnerButton(g_window, IDC_FILTER, L"");
    g_tab_all = CreateOwnerButton(g_window, IDC_TAB_ALL, L"");
    g_tab_current = CreateOwnerButton(g_window, IDC_TAB_CURRENT, L"");
    g_tab_done = CreateOwnerButton(g_window, IDC_TAB_DONE, L"");
    CreateTaskList();
    g_initial_retry=CreateOwnerButton(g_list,IDC_INITIAL_RETRY,L"");ShowWindow(g_initial_retry,SW_HIDE);
    HWND header=ListView_GetHeader(g_list);
    SetWindowLongPtrW(header,GWL_STYLE,GetWindowLongPtrW(header,GWL_STYLE)|WS_CLIPCHILDREN);
    SetWindowSubclass(header,HeaderFilterProcedure,1,0);
    SetParent(g_filter,header);
    g_note_edit=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,
        0,0,0,0,g_list,(HMENU)(INT_PTR)IDC_NOTE_EDIT,g_instance,NULL);
    SendMessageW(g_note_edit,EM_SETLIMITTEXT,0x7ffffffe,0);SetWindowSubclass(g_note_edit,NoteEditProcedure,1,0);
    g_timer = CreateOwnerButton(g_window, IDC_TIMER, L"00:00:00");
    g_start_edit=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,
        0,0,0,0,g_window,(HMENU)(INT_PTR)IDC_START_EDIT,g_instance,NULL);
    SendMessageW(g_start_edit,EM_SETLIMITTEXT,5,0);
    SetWindowSubclass(g_start_edit,StartEditProcedure,1,0);
    g_updated = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
        0, 0, 0, 0, g_window, (HMENU)(INT_PTR)IDC_UPDATED, g_instance, NULL);
    SetControlFont(g_updated);
    g_plan_button=CreateOwnerButton(g_window,IDC_PLAN,g_russian?L"Мой план":L"My plan");
    g_week_button=CreateOwnerButton(g_window,IDC_WEEK,g_russian?L"Статистика":L"Statistics");
    g_refresh = CreateOwnerButton(g_window, IDC_REFRESH, L"↻");
    g_comments = CreateOwnerButton(g_window, IDC_COMMENTS, L"");
    ShowWindow(g_comments,SW_HIDE);
    g_theme = CreateOwnerButton(g_window, IDC_THEME, g_dark ? L"☀" : L"☾");
    g_settings = CreateOwnerButton(g_window, IDC_SETTINGS, L"···");
    UpdateFonts();
    g_tooltips=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,NULL,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,g_window,NULL,g_instance,NULL);
    UpdateLanguage();
    ApplyTheme();
    CreateBookmarkControls();
}

static void UpdateFonts(void)
{
    HFONT previous=g_font,previous_small=g_small_font,previous_bold=g_bold_font,previous_count=g_scope_count_font,previous_alert=g_tab_alert_font;
    HFONT previous_italic=g_italic_font;
    HFONT previous_symbol=g_symbol_font;
    HFONT previous_timer=g_timer_font,previous_timer_bold=g_timer_bold_font;
    g_timer_font=CreateFontW(-D(11),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI Semibold");
    g_timer_bold_font=CreateFontW(-D(11),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    g_symbol_font=CreateFontW(-D(15),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe MDL2 Assets");
    g_font=CreateFontW(-D(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    g_small_font=CreateFontW(-D(11),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    g_scope_count_font=CreateFontW(-D(11),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    g_tab_alert_font=CreateFontW(-D(9),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    g_bold_font=CreateFontW(-D(13),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI Semibold");
    g_italic_font=CreateFontW(-D(13),0,0,0,FW_NORMAL,TRUE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    if(g_search_count)SendMessageW(g_search_count,WM_SETFONT,(WPARAM)g_small_font,TRUE);
    if(g_start_edit)SendMessageW(g_start_edit,WM_SETFONT,(WPARAM)g_font,TRUE);
    HWND controls[]={g_search,g_filter,g_tab_all,g_tab_current,g_tab_done,g_tab_reported,g_tab_assigned,g_list,g_note_edit,g_timer,g_updated,g_refresh,g_plan_button,g_week_button,g_comments,g_theme,g_settings};
    for(int i=0;i<_countof(controls);i++)if(controls[i])SendMessageW(controls[i],WM_SETFONT,(WPARAM)(controls[i]==g_timer?g_timer_font:controls[i]==g_updated?g_small_font:g_font),TRUE);
    if(g_popover.input)SendMessageW(g_popover.input,WM_SETFONT,(WPARAM)g_font,TRUE);
    if(g_popover.send)SendMessageW(g_popover.send,WM_SETFONT,(WPARAM)g_font,TRUE);
    if(g_popover.text)SendMessageW(g_popover.text,WM_SETFONT,(WPARAM)g_font,TRUE);
    if(g_attached_popover.title_tip)SendMessageW(g_attached_popover.title_tip,WM_SETFONT,(WPARAM)g_small_font,FALSE);
    for(TaskPopover *item=g_detached_popovers;item;item=item->next){
        if(item->title_tip)SendMessageW(item->title_tip,WM_SETFONT,(WPARAM)g_small_font,FALSE);
        if(item->input)SendMessageW(item->input,WM_SETFONT,(WPARAM)g_font,TRUE);
        if(item->send)SendMessageW(item->send,WM_SETFONT,(WPARAM)g_font,TRUE);
        if(item->text)SendMessageW(item->text,WM_SETFONT,(WPARAM)g_font,TRUE);
    }
    if(g_list){
        HIMAGELIST previous_height=g_row_height;
        g_row_height=ImageList_Create(1,D(28),ILC_COLOR32,1,1);
        ListView_SetImageList(g_list,g_row_height,LVSIL_SMALL);
        if(previous_height)ImageList_Destroy(previous_height);
    }
    if(previous)DeleteObject(previous);
    if(previous_small)DeleteObject(previous_small);
    if(previous_count)DeleteObject(previous_count);
    if(previous_alert)DeleteObject(previous_alert);
    if(previous_bold)DeleteObject(previous_bold);
    if(previous_italic)DeleteObject(previous_italic);
    if(previous_symbol)DeleteObject(previous_symbol);
    if(previous_timer)DeleteObject(previous_timer);
    if(previous_timer_bold)DeleteObject(previous_timer_bold);
}

static void UpdateTooltips(void)
{
    if(!g_tooltips)return;
    SetWindowTextW(g_clear_search,g_russian?L"Очистить поиск":L"Clear search");
    TOOLINFOW clear_tip={0};clear_tip.cbSize=sizeof(clear_tip)-sizeof(void*);
    clear_tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;clear_tip.hwnd=g_window;
    clear_tip.uId=(UINT_PTR)g_clear_search;
    clear_tip.lpszText=g_russian?L"Очистить поиск":L"Clear search";
    SendMessageW(g_tooltips,TTM_DELTOOLW,0,(LPARAM)&clear_tip);
    SendMessageW(g_tooltips,TTM_ADDTOOLW,0,(LPARAM)&clear_tip);
    CancelTaskListTip();
    TOOLINFOW list_tip=TaskListTooltipTool();
    SendMessageW(g_tooltips,TTM_DELTOOLW,0,(LPARAM)&list_tip);
    SendMessageW(g_tooltips,TTM_ADDTOOLW,0,(LPARAM)&list_tip);
    SendMessageW(g_tooltips,TTM_SETMAXTIPWIDTH,0,D(520));
    HWND buttons[]={g_filter,g_refresh,g_comments,g_theme,g_settings,g_timer,g_tab_assigned,g_tab_reported,g_plan_button,g_week_button};
    for(int reported=0;reported<2;reported++){
        const wchar_t *name=g_russian?(reported?L"Исходящие задачи":L"Входящие задачи"):(reported?L"Outgoing tasks":L"Incoming tasks");
        ScopeCounts counts=ScopeActivityCounts(reported);
        swprintf(g_scope_tip[reported],_countof(g_scope_tip[reported]),g_russian?
            L"%ls\nЗадач с обновлениями: %d\nНовых задач: %d\nЗадач с непрочитанными комментариями: %d":
            L"%ls\nTasks with updates: %d\nNew tasks: %d\nTasks with unread comments: %d",
            name,counts.updates,counts.new_tasks,counts.unread_tasks);
    }
    const wchar_t *ru[]={L"Фильтр статусов этой вкладки",L"Обновить задачи Jira",g_comments_mode==0?L"Без комментариев → комментарии Jira":g_comments_mode==1?L"Комментарии Jira → локальные заметки":L"Локальные заметки → без комментариев",L"Переключить светлую / тёмную тему",L"Настройки и обновления",NULL,g_scope_tip[0],g_scope_tip[1],L"Мой план · сроки задач",L"Статистика · сводка за период и время по задачам"};
    const wchar_t *en[]={L"Status filter for this tab",L"Refresh Jira tasks",g_comments_mode==0?L"No comments → Jira comments":g_comments_mode==1?L"Jira comments → local notes":L"Local notes → no comments",L"Switch light / dark theme",L"Settings and updates",NULL,g_scope_tip[0],g_scope_tip[1],L"My plan · task dates",L"Statistics · summary and time by task"};
    for(int i=0;i<_countof(buttons);i++){
        TOOLINFOW tip={0};tip.cbSize=sizeof(tip)-sizeof(void*);tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;tip.hwnd=g_window;tip.uId=(UINT_PTR)buttons[i];tip.lpszText=buttons[i]==g_timer?LPSTR_TEXTCALLBACKW:(wchar_t*)(g_russian?ru[i]:en[i]);
        SendMessageW(g_tooltips,TTM_DELTOOLW,0,(LPARAM)&tip);
        SendMessageW(g_tooltips,TTM_ADDTOOLW,0,(LPARAM)&tip);
    }
}

#include "native_update_ui.h"
#include "native_plan.h"
#include "native_week.h"
#include "native_desktop_widget.h"
#include "native_settings.h"

#include "native_bookmark_ui.h"

static void OpenJiraCreateIssue(void)
{
    wchar_t base[768],url[1024];
    JiraConnection parsed={0};
    if(!JiraGetUrl(base,_countof(base))||!JiraParseUrl(&parsed,base)){
        OpenSettingsWindow();
        if(s_window){SettingsTab(0);SetFocus(s_url);}
        return;
    }
    size_t length=wcslen(base);
    while(length&&base[length-1]==L'/')base[--length]=0;
    if(swprintf(url,_countof(url),L"%ls/secure/CreateIssue!default.jspa",base)<0)return;
    if((INT_PTR)ShellExecuteW(g_window,L"open",url,NULL,NULL,SW_SHOWNORMAL)<=32){
        MessageBoxW(g_window,g_russian?L"Не удалось открыть форму создания задачи в браузере.":
            L"Could not open the Jira issue creation page in your browser.",APP_TITLE,MB_OK|MB_ICONWARNING);
    }
}

static BOOL OpenWidgetUpdateSettings(const wchar_t *version)
{
    OpenSettingsWindow();
    if(!s_window)return FALSE;
    SettingsTab(1);
    UpdateVersion requested;
    BOOL matches=!version||(UpdateParseVersion(version,&requested)&&!UpdateCompareVersion(requested,u_release.version));
    if(matches&&u_release.asset_id&&(UpdateHasAction()||u_state==UPDATE_UI_DOWNLOADING)){
        UpdateDetailsOpen(s_window);
        if(u_details){HighlightUpdateDetailsAction();return TRUE;}
    }
    if(version&&*version&&!UpdateHasAction()&&!UpdateUiBusy()&&!u_work){
        BOOL installed=!wcscmp(version,APP_VERSION);
        wchar_t context[160];
        swprintf(context,_countof(context),installed?(g_russian?L"Установлена версия %ls":L"Version %ls installed"):
            (g_russian?L"Уведомление о версии %ls. Нажмите «Проверить», чтобы узнать, есть ли обновление.":
                L"Notification for version %ls. Click Check to see if an update is available."),version);
        SetWindowTextW(GetDlgItem(s_window,235),context);
        LayoutSettings();
    }
    SetFocus(GetDlgItem(s_window,201));
    return TRUE;
}

static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if(UpdateUiHandleMessage(message,w_param,l_param))return 0;
    switch (message) {
    case WM_CREATE:
        g_window = window;
        g_initial_view=JiraHasAccount()?INITIAL_WAIT:INITIAL_SIGNED_OUT;
        g_refresh_presence=(NativeRefreshPresence){TRUE,FALSE};g_presence_next_check=0;
        CreateControls();
        SetTimer(window, 1, 1000, NULL);
        g_auto_was_allowed=FALSE;ResetAutomaticRefresh(TRUE);
        AddTrayIcon();
        UpdateUiAutoInit();
        UpdateLastUpdated();
        RefreshWindowsPresence();
        StartWorkdayForInteractiveSession();
        return 0;

    case WM_POWERBROADCAST:
        if(w_param==PBT_APMSUSPEND){g_refresh_presence.suspended=TRUE;RefreshPresenceChanged();}
        if(w_param==PBT_APMRESUMEAUTOMATIC||w_param==PBT_APMRESUMESUSPEND){
            g_refresh_presence.suspended=FALSE;g_presence_next_check=0;RefreshWindowsPresence();RefreshPresenceChanged();ResetAutomaticRefresh(TRUE);
        }return TRUE;
    case WM_WTSSESSION_CHANGE:
        if(w_param==WTS_SESSION_LOCK||w_param==WTS_CONSOLE_DISCONNECT||w_param==WTS_REMOTE_DISCONNECT||w_param==WTS_SESSION_LOGOFF){g_refresh_presence.locked=TRUE;RefreshPresenceChanged();}
        else if(w_param==WTS_SESSION_UNLOCK){g_refresh_presence.locked=FALSE;RefreshPresenceChanged();}
        else if(w_param==WTS_SESSION_LOGON||w_param==WTS_CONSOLE_CONNECT||w_param==WTS_REMOTE_CONNECT){g_presence_next_check=0;RefreshWindowsPresence();RefreshPresenceChanged();}
        if(w_param==WTS_SESSION_LOGON||w_param==WTS_SESSION_UNLOCK)StartWorkdayForInteractiveSession();
        return 0;

    case WM_SIZE:{
        CloseTaskFolderNotice();
        if(g_popover.window)SendMessageW(g_popover.window,WM_CLOSE,0,0);
        if(g_list)SendMessageW(g_list,WM_SETREDRAW,FALSE,0);
        LayoutControls(LOWORD(l_param), HIWORD(l_param));
        if(g_list){SendMessageW(g_list,WM_SETREDRAW,TRUE,0);InvalidateRect(g_list,NULL,FALSE);}
        RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
        UpdateCommentAttention(GetTickCount64());
        RepositionAnchoredTaskPopovers();
        return 0;
    }

    case WM_SHOWWINDOW:
        if(w_param){
            ShowDesktopWidget();
            PostMessageW(window,WM_INITIAL_LOAD,0,0);LayoutInitialView();
        }
        if(!w_param){
            CloseTaskFolderNotice();
            KillTimer(g_list,9);
            StopTaskFolderReveal();
            StopTaskFolderShake();
            RowLiftClear(FALSE);
            KillTimer(g_list,7);g_comment_attention_visible=g_comment_attention_animating=FALSE;
        }
        break;
    case WM_ACTIVATE:
        if(LOWORD(w_param)==WA_INACTIVE)CloseTaskFolderNotice();
        break;
    case WM_INITIAL_LOAD:
        QueueFolderDiscovery();TryInitialRefresh();LayoutInitialView();
        if(g_first_login_pending&&IsWindowVisible(window)&&!IsIconic(window)){
            if(g_initial_view==INITIAL_SIGNED_OUT){
                OpenSettingsWindow();
                if(s_window)
                    SetWindowTextW(s_window,g_russian?APP_TITLE L" · Подключение к Jira":APP_TITLE L" · Connect to Jira");
            }
            if(g_initial_view!=INITIAL_SIGNED_OUT||s_window){
                g_first_login_pending=FALSE;
                if(GetPrivateProfileIntW(L"Jira",L"FirstLoginPending",0,g_settings_path)==1)
                    WritePrivateProfileStringW(L"Jira",L"FirstLoginPending",NULL,g_settings_path);
            }
        }
        return 0;

    case WM_MOVE:
        CloseStatusMark();
        if(g_popover.window)SendMessageW(g_popover.window,WM_CLOSE,0,0);
        RepositionAnchoredTaskPopovers();
        return 0;

    case WM_EXITSIZEMOVE:
        RedrawWindow(window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = (MINMAXINFO *)l_param;
        info->ptMinTrackSize.x = MulDiv(510, (int)g_dpi, 96);
        info->ptMinTrackSize.y = MulDiv(310, (int)g_dpi, 96);
        return 0;
    }

    case WM_DPICHANGED: {
        g_dpi=HIWORD(w_param);UpdateFonts();
        RECT *suggested=(RECT*)l_param;
        SetWindowPos(window,NULL,suggested->left,suggested->top,suggested->right-suggested->left,suggested->bottom-suggested->top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }

    case WM_NCLBUTTONDOWN:
        /* Preserve the native title bar's drag handling. */
        if(w_param==HTCAPTION)ClearTaskSelection();
        break;
    case WM_LBUTTONDOWN:
        ClearTaskSelection();
        break;

    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc;
        RECT bounds;
        if(message==WM_PAINT){dc=BeginPaint(window,&paint);bounds=paint.rcPaint;}
        else {dc=(HDC)w_param;GetClientRect(window,&bounds);}
        FillRect(dc,&bounds,g_window_brush);
        HPEN pen=CreatePen(PS_SOLID,1,g_bookmarks.editing?AccentColor():BorderColor());HGDIOBJ previous=SelectObject(dc,pen),brush=SelectObject(dc,g_panel_brush);
        RoundRect(dc,g_search_frame.left,g_search_frame.top,g_search_frame.right,g_search_frame.bottom,D(5),D(5));
        SelectObject(dc,brush);SelectObject(dc,previous);DeleteObject(pen);
        DrawControlIcon(dc,IDC_SEARCH,g_search_frame.left+D(13),(g_search_frame.top+g_search_frame.bottom)/2,MutedColor());
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 0;
    }

    case WM_TIMER:
        if(w_param==TASK_FOLDER_WATCH_TIMER)TickTaskFolderWatches();
        else if(w_param==944){CompletionFeedbackTick(GetTickCount64());UpdateLastUpdated();}
        else if(w_param==945)ProgressFeedbackTick(GetTickCount64());
        else if(w_param==946)RowLiftTick(GetTickCount64());
        else if(w_param==947)SwitchSyncTick(GetTickCount64());
        else if(w_param==785){g_bookmark_notice_until=0;KillTimer(window,785);BookmarkPresent();UpdateLastUpdated();}
        else if(w_param==6)AnimateFooterTick();
        else if(w_param==3){AutomaticRefreshTick();UpdateUiAutoTick();}
        else {UpdateTimer();if(w_param==1){WeekTick(FALSE);UpdateCommentAttention(GetTickCount64());UpdateDueDateDay();CheckVisibleTaskFolders();QueueFolderDiscovery();}}
        return 0;

    case WM_IMAGE_READY:ImageViewerFinish((ImageViewerState*)l_param);return 0;
    case WM_TASK_FOLDER_PROBED:
        FinishTaskFolderProbe((TaskFolderProbe*)l_param);CheckVisibleTaskFolders();return 0;
    case WM_FOLDER_DISCOVERY:
        FinishFolderDiscovery((FolderDiscovery*)l_param);return 0;
    case WM_WEEK_HISTORY:WeekReceive((WeekRequest*)l_param);return 0;
    case WM_JIRA_RESULT:
        FinishJiraJob((JiraJob*)l_param);return 0;
    case WM_COMPLETION_CLOSED:CompletionCollectClosed();return 0;

    case WM_COMMAND: {
        int id = LOWORD(w_param);
        int code = HIWORD(w_param);
        if(id==IDC_BOOKMARKS)BookmarkActivate();
        else if(id==IDC_BOOKMARK_CAPTION&&g_bookmarks.editing)BookmarkSave();
        else if (id == IDC_SEARCH && code == EN_CHANGE) {g_activity_reveal_key[0]=0;RefreshTaskList();}
        else if (id == IDC_CLEAR_SEARCH) {
            SetWindowTextW(g_search,L"");
            SetFocus(g_search);
        }
        else if (id == IDC_FILTER) {
            if(g_filter_menu_open){EndMenu();g_filter_dismissed_tick=GetTickCount();}
            else if(g_filter_dismissed_tick&&GetTickCount()-g_filter_dismissed_tick<200)g_filter_dismissed_tick=0;
            else {g_filter_dismissed_tick=0;ShowFilterMenu();}
        }
        else if (id == IDC_TAB_REPORTED || id == IDC_TAB_ASSIGNED) {
            SelectTaskScope(id==IDC_TAB_REPORTED);
        } else if (id == IDC_TAB_ALL || id == IDC_TAB_CURRENT || id == IDC_TAB_DONE) {
            if(id==IDC_TAB_ALL&&!g_show_all_tab)return 0;
            if(id==IDC_TAB_DONE&&!g_show_done_tab)return 0;
            g_activity_reveal_key[0]=0;
            g_tab = id == IDC_TAB_ALL ? 0 : (id == IDC_TAB_CURRENT ? 1 : 2);
            RefreshTaskList();
            InvalidateRect(g_tab_all, NULL, TRUE);
            InvalidateRect(g_tab_current, NULL, TRUE);
            InvalidateRect(g_tab_done, NULL, TRUE);
            InvalidateRect(g_tab_reported, NULL, TRUE);
            if(code==BN_DOUBLECLICKED)JumpToNextTaskActivity();
        } else if (id == IDC_TIMER&&code==BN_CLICKED) ToggleWorkdayCountdown();
        else if (id == IDC_REFRESH){if(StartJiraJob(0,NULL,NULL,(POINT){0})){
            g_auto_was_allowed=NativeAutoRefreshAllowed(g_pause_when_locked,&g_refresh_presence);ResetAutomaticRefresh(FALSE);
        }}
        else if (id == IDC_PLAN) ShowPlan();
        else if (id == IDC_WEEK) ShowWeek();
        else if (id == IDC_COMMENTS) CycleCommentsMode();
        else if (id == IDC_THEME) {
            g_dark = !g_dark;
            SetWindowTextW(g_theme,g_russian?L"Переключить тему":L"Switch theme");
            ApplyTheme();
            if(g_desktop_widget)RedrawWindow(g_desktop_widget,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
            ApplyWidgetHistoryAppearance();
            CompletionRefreshEditors();
            if(s_window&&IsWindow(s_window)){
                ApplyWindowCaptionTheme(s_window);
                UpdateSettingsCheckboxThemes();
                RedrawWindow(s_window,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
            }
            SaveSettings();
        } else if (id == IDC_SETTINGS) {
            BOOL show_updates=g_update_available&&!s_window;
            OpenSettingsWindow();
            if(show_updates&&s_window)SettingsTab(1);
        }
        return 0;
    }

    case WM_NOTIFY: {
        NMHDR *header = (NMHDR *)l_param;
        if(header->hwndFrom==g_tooltips&&header->code==TTN_GETDISPINFOW&&header->idFrom==(UINT_PTR)g_timer){
            ((NMTTDISPINFOW*)l_param)->lpszText=(wchar_t*)TimerTooltipText();return 0;
        }
        if(header->hwndFrom==g_tooltips&&header->code==TTN_GETDISPINFOW&&header->idFrom==(UINT_PTR)g_list){
            NMTTDISPINFOW *tip=(NMTTDISPINFOW*)l_param;g_summary_tip[0]=0;POINT cursor;
            if(GetCursorPos(&cursor)){
                ScreenToClient(g_list,&cursor);int row;
                TaskListTipKind kind=TaskListTipAtPoint(cursor,&row);
                if(kind==TASK_TIP_FAVORITE||kind==TASK_TIP_PIN){
                    NativeTaskMarkStore store=kind==TASK_TIP_FAVORITE?TASK_MARK_BOOKMARKS:TASK_MARK_PINNED;
                    TaskMarkTarget target=TaskMarkCapture(row);int eligible=0;
                    int marked=TaskMarkCounts(store,&target,&eligible);
                    const wchar_t *label=TaskMarkLabel(store,eligible&&marked==eligible);
                    if(eligible>1)swprintf(g_summary_tip,_countof(g_summary_tip),L"%ls (%d)",label,eligible);
                    else wcscpy_s(g_summary_tip,_countof(g_summary_tip),label);
                    free(target.keys.keys);
                }
                else if(kind==TASK_TIP_STATUS){
                    int index=TaskIndexAtRow(row);
                    NativeStatusMark *mark=index>=0&&index<g_task_count?StatusMarkForTask(&g_tasks[index]):NULL;
                    if(mark)_snwprintf_s(g_summary_tip,_countof(g_summary_tip),_TRUNCATE,L"%ls → %ls",mark->previous,mark->current);
                }
                else if(kind==TASK_TIP_COMMENT)
                    wcscpy_s(g_summary_tip,_countof(g_summary_tip),g_russian?L"Открыть комментарии Jira":L"Open Jira comments");
                else if(kind==TASK_TIP_NOTE)TaskNoteInfoTip(row,g_summary_tip,_countof(g_summary_tip));
                else if(kind==TASK_TIP_FOLDER)TaskFolderInfoTip(row,g_summary_tip,_countof(g_summary_tip));
                else if(kind==TASK_TIP_DUE)TaskDueDateInfoTip(row,g_summary_tip,_countof(g_summary_tip));
                else if(kind==TASK_TIP_KEY)wcscpy_s(g_summary_tip,_countof(g_summary_tip),g_russian?L"Открыть в Jira":L"Open in Jira");
                else if(kind==TASK_TIP_TITLE)TaskSummaryInfoTip(row,g_summary_tip,_countof(g_summary_tip));
            }
            tip->lpszText=g_summary_tip;return 0;
        }
        if(header->idFrom==IDC_TASKS&&header->code==LVN_COLUMNCLICK){
            ApplyTaskSort(((NMLISTVIEW*)l_param)->iSubItem);return 0;
        }
        if (header->idFrom == IDC_TASKS && header->code == NM_CUSTOMDRAW)
            return DrawListCustom((NMLVCUSTOMDRAW *)l_param);
        if(header->idFrom==IDC_TASKS&&header->code==LVN_ITEMCHANGED){
            NMLISTVIEW *change=(NMLISTVIEW*)l_param;
            if((change->uChanged&LVIF_STATE)&&((change->uOldState^change->uNewState)&LVIS_SELECTED)){
                g_task_mark_columns.valid=FALSE;InvalidateRect(g_list,NULL,FALSE);
            }
        }
        if(header->idFrom==IDC_TASKS&&header->code==LVN_ENDSCROLL&&
            (g_bookmarks.saved.count||g_pinned.saved.count||ListView_GetSelectedCount(g_list))){
            g_task_mark_columns.valid=FALSE;InvalidateRect(g_list,NULL,FALSE);
        }
        if (header->idFrom == IDC_TASKS && header->code == NM_DBLCLK) {
            BOOL quick=g_task_click_pending&&(DWORD)GetMessageTime()-g_task_click_time<=TASK_ACTIVATION_DOUBLE_CLICK_MS;
            g_task_click_pending=FALSE;
            if(!quick||g_bookmarks.editing)return 0;
            NMITEMACTIVATE *activate = (NMITEMACTIVATE *)l_param;
            int task;
            /* The status gutter stays read-only after opening removes its dot. */
            if(activate->iSubItem!=1&&activate->iSubItem!=STATUS_COLUMN&&activate->iSubItem!=COMMENTS_COLUMN&&
                TaskRowActionAtPoint(activate->ptAction,&task)==TASK_ROW_ACTION_NONE)
                ActivateTask(TaskIndexAtRow(activate->iItem));
            return 0;
        }
        if (header->idFrom == IDC_TASKS && header->code == NM_CLICK) {
            if(g_bookmarks.editing)return 0;
            NMITEMACTIVATE *activate = (NMITEMACTIVATE *)l_param;
            if(TaskFolderAtPoint(activate->ptAction)>=0)return 0;
            if(StatusMarkAtPoint(activate->ptAction)>=0){OpenStatusMark(activate->iItem);return 0;}
            int note_task=NoteIndicatorTaskAtPoint(activate->ptAction);
            int comment_task=CommentIndicatorTaskAtPoint(activate->ptAction);
            /* Hit-test before marking the row seen: removing NEW can move its icons. */
            if(activate->iItem>=0)MarkTaskSeen(TaskIndexAtRow(activate->iItem));
            if(comment_task>=0){
                RECT icon;if(CommentIndicatorRectForRow(activate->iItem,&icon))OpenTaskPopover(comment_task,1,icon);
            } else if(note_task>=0){
                RECT anchor;if(TaskPopoverAnchorForRow(activate->iItem,2,&anchor))OpenTaskPopover(note_task,2,anchor);
            } else if (activate->iItem >= 0 && activate->iSubItem == STATUS_COLUMN) {
                CloseTaskPopover();
                int task_index=StatusTaskAtPoint(activate->ptAction);
                if(task_index>=0){
                    RECT pill;StatusPillRectForRow(activate->iItem,&pill);
                    POINT point={pill.left,pill.bottom};ClientToScreen(g_list,&point);
                    ShowStatusMenu(task_index,point);
                }
            } else if(activate->iItem>=0&&activate->iSubItem==1){
                CloseTaskPopover();
                int index=TaskIndexAtRow(activate->iItem);if(index>=0)OpenTaskInJira(g_tasks[index].key);
            }else CloseTaskPopover();
            return 0;
        }
        break;
    }

    case WM_DRAWITEM:
        if(((DRAWITEMSTRUCT*)l_param)->CtlType==ODT_MENU){DrawNativeMenuItem((const DRAWITEMSTRUCT*)l_param);return TRUE;}
        if(((DRAWITEMSTRUCT*)l_param)->CtlID==IDC_UPDATED){DrawUpdatedLabel((const DRAWITEMSTRUCT*)l_param);return TRUE;}
        DrawOwnerButton((const DRAWITEMSTRUCT *)l_param);
        return TRUE;

    case WM_MEASUREITEM:
        if(MeasureNativeMenuItem(window,(MEASUREITEMSTRUCT*)l_param))return TRUE;
        break;

    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)w_param;
        SetTextColor(dc, TextColor());
        SetBkColor(dc, PanelColor());
        return (LRESULT)g_panel_brush;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)w_param;
        SetTextColor(dc, MutedColor());
        if((HWND)l_param==g_search_count){SetBkColor(dc,PanelColor());return (LRESULT)g_panel_brush;}
        SetBkColor(dc, WindowColor());
        return (LRESULT)g_window_brush;
    }

    case WM_ERASEBKGND: {
        RECT client;
        GetClientRect(window, &client);
        FillRect((HDC)w_param, &client, g_window_brush);
        return TRUE;
    }

    case WM_TRAYICON:
        if(l_param==NIN_BALLOONSHOW&&g_sound_pending_until){
            QUERY_USER_NOTIFICATION_STATE state;
            BOOL allowed=SUCCEEDED(SHQueryUserNotificationState(&state))&&state==QUNS_ACCEPTS_NOTIFICATIONS;
            if(TakeNoticeSound(GetTickCount64(),allowed))PlayTaskletNotice();
            return 0;
        }
        if (l_param == WM_LBUTTONUP || l_param == WM_LBUTTONDBLCLK || l_param == NIN_BALLOONUSERCLICK) {
            ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
            if(l_param==NIN_BALLOONUSERCLICK&&g_update_notice){g_update_notice=FALSE;OpenWidgetUpdateSettings(NULL);}
        } else if (l_param == WM_RBUTTONUP || l_param == WM_CONTEXTMENU) {
            ShowTrayMenu();
        }
        return 0;

    case WM_QUERYENDSESSION:
        g_shutdown_reason = (l_param & ENDSESSION_LOGOFF) ? L"windows_logoff" : L"windows_shutdown";
        return TRUE;

    case WM_ENDSESSION:
        if(w_param)WeekTick(TRUE);
        if (w_param) NativeLifecycleStop(&g_lifecycle, g_shutdown_reason);
        return 0;

    case WM_CLOSE:
        if(g_allow_close&&g_jira_busy){
            g_allow_close=FALSE;
            MessageBoxW(window,g_russian?L"Дождитесь завершения запроса Jira перед выходом.":L"Wait for the Jira request to finish before exiting.",APP_TITLE,MB_OK|MB_ICONINFORMATION);
            return 0;
        }
        if(g_popover.window)SendMessageW(g_popover.window,WM_CLOSE,0,0);
        if(g_popover.window)return 0;
        if(g_allow_close){
            if(g_completion_active_count&&MessageBoxW(window,g_russian?L"Закрыть незавершённые формы завершения задач?":L"Close unfinished task completion forms?",APP_TITLE,MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return 0;
            while(g_detached_popovers){
                TaskPopover *item=g_detached_popovers;
                SendMessageW(item->window,WM_CLOSE,0,0);
                if(g_detached_popovers==item)return 0;
            }
        }
        if (!g_allow_close) {
            NativeLifecycleEvent(&g_lifecycle,L"window_hidden",L"reason=close_button; application_remains_in_tray");
            ShowWindow(window, SW_HIDE);
            return 0;
        }
        break;

    case WM_DESTROY:
        if(g_week_window)DestroyWindow(g_week_window);
        WeekClearHistory();WeekScope(0);
        CloseTaskFolderNotice();
        StopTaskFolderReveal();
        StopTaskFolderShake();
        if(g_folder_drop_registered){RevokeDragDrop(g_list);g_folder_drop_registered=FALSE;}
        SaveActivityHistory();
        if(g_desktop_widget)DestroyWindow(g_desktop_widget);
        ActivityFree(&g_activity_feed);
        FreeFolderDiscovery(g_folder_discovery);g_folder_discovery=NULL;
        ClearFolderDiscoveryPreview();
        CloseStatusMark();
        if(g_status_marks.ready&&g_status_marks.dirty)StatusMarksSave(&g_status_marks,g_settings_path);
        NativeStatusMarksFree(&g_status_marks);
        WTSUnRegisterSessionNotification(window);
        CompletionCloseEditors();
        RowLiftClear(FALSE);ProgressFeedbackClear();
        SwitchSyncClear();
        InterlockedExchange(&g_jira_closing,1);
        InterlockedExchange(&g_comment_load_cancelled,1);
        if(g_image_viewer&&IsWindow(g_image_viewer))DestroyWindow(g_image_viewer);
        MSG image_message;while(PeekMessageW(&image_message,window,WM_IMAGE_READY,WM_IMAGE_READY,PM_REMOVE))ImageViewerRelease((ImageViewerState*)image_message.lParam);
        UpdateUiShutdown();
        if(s_window)DestroyWindow(s_window);
        free(g_note_original);g_note_original=NULL;
        if(g_plan_window)DestroyWindow(g_plan_window);
        FreeTaskItems();JiraFreeSnapshot(&g_snapshot);free(g_status_writes.items);g_status_writes=(NativeStatusWrites){0};
        NativeBookmarksFree(&g_bookmarks);
        NativeBookmarksFree(&g_dimmed);
        NativeBookmarksFree(&g_pinned);
        SaveSettings();
        Shell_NotifyIconW(NIM_DELETE, &g_tray);
        if (g_font) DeleteObject(g_font);
        if (g_small_font) DeleteObject(g_small_font);
        if (g_scope_count_font) DeleteObject(g_scope_count_font);
        if (g_tab_alert_font) DeleteObject(g_tab_alert_font);
        if (g_timer_font) DeleteObject(g_timer_font);
        if (g_timer_bold_font) DeleteObject(g_timer_bold_font);
        TimerEmojiFree();
        if (g_symbol_font) DeleteObject(g_symbol_font);
        if (g_bold_font) DeleteObject(g_bold_font);
        if (g_italic_font) DeleteObject(g_italic_font);
        if (g_row_height) ImageList_Destroy(g_row_height);
        if (g_window_brush) DeleteObject(g_window_brush);
        if (g_panel_brush) DeleteObject(g_panel_brush);
        if (g_popover_brush) DeleteObject(g_popover_brush);
        NativeLifecycleStop(&g_lifecycle,g_shutdown_reason);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

static LONG WINAPI NativeCrashFilter(EXCEPTION_POINTERS *exception)
{
    DWORD code = exception && exception->ExceptionRecord ? exception->ExceptionRecord->ExceptionCode : 0;
    NativeLifecycleCrash(&g_lifecycle,code);
    return EXCEPTION_EXECUTE_HANDLER;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show_command)
{
    (void)previous;
    int update_argc=0;
    wchar_t **update_argv=CommandLineToArgvW(GetCommandLineW(),&update_argc);
    if(update_argv&&update_argc>1&&!wcscmp(update_argv[1],L"--apply-update")){
        int update_result=UpdateRunHelper(update_argc,update_argv);
        LocalFree(update_argv);
        return update_result;
    }
    if(update_argv)LocalFree(update_argv);
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Task Manager.Singleton");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"Task Manager.Window", NULL);
        if (existing) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    wchar_t executable_path[MAX_PATH];
    DWORD executable_length=GetModuleFileNameW(NULL,executable_path,MAX_PATH);
    if(executable_length>0&&executable_length<MAX_PATH)
        NativeLifecycleStart(&g_lifecycle,executable_path,APP_VERSION,wcsstr(command_line,L"--startup")!=NULL);
    SetUnhandledExceptionFilter(NativeCrashFilter);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_dpi=GetDpiForSystem();
    g_instance = instance;
    InitializeSettingsPath();
    g_first_login_pending=FirstLaunchNeedsLogin();
    if(!TaskManagerMigrateShellLinks())NativeLifecycleEvent(&g_lifecycle,L"migration_warning",L"reason=shell_display_name_migration_failed");
    if(!TaskManagerMigrateCredential())NativeLifecycleEvent(&g_lifecycle,L"migration_warning",L"reason=credential_migration_failed");
    LoadSettings();
    LoadFolderDiscoveryRoot();
    g_comments_mode=g_comments_visual_mode=g_comments_reveal=0;
    RecreateBrushes();

    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&controls);

    WNDCLASSEXW window_class = { 0 };
    window_class.cbSize = sizeof(window_class);
    window_class.style = 0;
    window_class.lpfnWndProc = WindowProcedure;
    window_class.hInstance = instance;
    window_class.hIcon = LoadAppIcon(FALSE);
    window_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    /* WM_ERASEBKGND paints with the current theme brush; a class brush would
       keep a handle to the deleted brush after a theme switch. */
    window_class.hbrBackground = NULL;
    window_class.lpszClassName = L"Task Manager.Window";
    window_class.hIconSm = LoadAppIcon(TRUE);
    if (!RegisterClassExW(&window_class)) {
        NativeLifecycleStop(&g_lifecycle,L"startup_failure_register_window");
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    g_window = CreateWindowExW(0, window_class.lpszClassName, APP_TITLE,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(510, (int)g_dpi, 96), MulDiv(420, (int)g_dpi, 96),
        NULL, NULL, instance, NULL);
    if (!g_window) {
        NativeLifecycleStop(&g_lifecycle,L"startup_failure_create_window");
        if (mutex) CloseHandle(mutex);
        return 2;
    }

    BOOL ole_ready=SUCCEEDED(OleInitialize(NULL));
    if(ole_ready)g_folder_drop_registered=SUCCEEDED(RegisterDragDrop(g_list,&g_folder_drop_target.target));
    RestoreActivityScope();
    ShowWindow(g_window, wcsstr(command_line,L"--startup")?SW_HIDE:SW_SHOWNORMAL);
    ShowDesktopWidget();
    UpdateWindow(g_window);

    MSG message;
    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        if(HandleTaskFolderNoticeMessage(&message))continue;
        if(HandleCompletionDialogMessage(&message))continue;
        if(g_week_window&&(message.hwnd==g_week_window||IsChild(g_week_window,message.hwnd))){
            if(message.message==WM_KEYDOWN&&message.wParam==VK_ESCAPE){WeekCancel();continue;}
            if(message.message==WM_KEYDOWN&&message.wParam=='F'&&(GetKeyState(VK_CONTROL)&0x8000)){
                if(g_week.overview)SendDlgItemMessageW(g_week_window,WEEK_ISSUES,BM_CLICK,0,0);
                SetFocus(g_week.search);SendMessageW(g_week.search,EM_SETSEL,0,-1);continue;
            }
            if(message.message==WM_KEYDOWN&&message.wParam==VK_RETURN&&message.hwnd==g_week.list){WeekOpenIssue();continue;}
            if(message.message==WM_KEYDOWN&&message.wParam==VK_RETURN&&
               (message.hwnd==g_week.panels[PANEL_APPS].list||message.hwnd==g_week.panels[PANEL_REPORTERS].list)){
                DispatchMessageW(&message);continue;
            }
            if(IsDialogMessageW(g_week_window,&message))continue;
        }
        if(g_plan_window&&(message.hwnd==g_plan_window||IsChild(g_plan_window,message.hwnd))){
            if(message.message==WM_KEYDOWN&&message.wParam==VK_ESCAPE){DestroyWindow(g_plan_window);continue;}
            if(message.message==WM_KEYDOWN&&message.wParam==VK_RETURN&&message.hwnd==g_plan.list){OpenPlanIssue();continue;}
            if(IsDialogMessageW(g_plan_window,&message))continue;
        }
        if(u_details&&(message.hwnd==u_details||IsChild(u_details,message.hwnd))&&IsDialogMessageW(u_details,&message))continue;
        if(g_widget_folder_details&&(message.hwnd==g_widget_folder_details||IsChild(g_widget_folder_details,message.hwnd))&&
            IsDialogMessageW(g_widget_folder_details,&message))continue;
        if(s_window&&(message.hwnd==s_window||IsChild(s_window,message.hwnd))&&IsDialogMessageW(s_window,&message))continue;
        if(HandleTaskPopoverDialogMessage(&message))continue;
        if(HandleBookmarkKeyMessage(&message))continue;
        if(HandleTaskSelectionKeyMessage(&message))continue;
        if (!IsDialogMessageW(g_window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    if(ole_ready)OleUninitialize();
    NativeLifecycleStop(&g_lifecycle,L"message_loop_exit");
    if (mutex) CloseHandle(mutex);
    return (int)message.wParam;
}
