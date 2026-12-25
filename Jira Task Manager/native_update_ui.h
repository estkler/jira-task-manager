/* Main-thread controller. Only results and cancellation cross thread boundaries. */
#define WM_UPDATE_RESULT (WM_APP+41)
#define WM_UPDATE_READY (WM_APP+42)
typedef enum UpdateUiState {UPDATE_UI_IDLE,UPDATE_UI_CHECKING,UPDATE_UI_CURRENT,UPDATE_UI_AVAILABLE,UPDATE_UI_DOWNLOADING,UPDATE_UI_READY,UPDATE_UI_APPLYING,UPDATE_UI_ERROR} UpdateUiState;
typedef struct UpdateWork {
    volatile LONG references;UpdateCancel cancel;UINT generation;int action;
    BOOL background;
    UpdateUiState previous_state;
    UpdateStatus status;UpdateVersion current;UpdateRelease release;UpdateStage stage;
    wchar_t notes[UPDATE_NOTES_CAP];volatile LONG received,verifying;
    HWND owner;HANDLE thread,ready,helper;
    const wchar_t *step;
    DWORD windows_error,helper_exit;
} UpdateWork;
static UpdateUiState u_state;
static UINT u_generation;
static UpdateWork *u_work;
static HWND u_settings;
static UpdateRelease u_release;
static wchar_t u_notes[UPDATE_NOTES_CAP];
static HWND u_details;
static int u_failed_action;
static void UpdateDetailsClose(void);
static void UpdateDetailsOpen(HWND settings);
static void UpdateDetailsRender(void);
static UpdateStage u_stage;
static UpdateStatus u_error;
static BOOL u_no_release,u_lock_initialized;
static BOOL u_local_newer;
static ULONGLONG u_auto_startup_due,u_last_check_finished;
static const wchar_t *u_auto_block_reason;
static wchar_t u_notified_memory[64];
#define u_handoff g_update_handoff
static volatile LONG u_shutdown;
static HANDLE u_helper;
static wchar_t u_reason[256];
static CRITICAL_SECTION u_post_lock;
static BOOL UpdateSettingsDirty(void);
static BOOL UpdateSettingsAccountBusy(void);
static void UpdateUiRender(HWND settings);
static void LayoutSettings(void);
static BOOL UpdateInstallAllowed(wchar_t *reason,size_t capacity);
static void LogUpdateFailure(const wchar_t *step,UpdateStatus status,DWORD windows_error,DWORD helper_exit,
    UpdateVersion version)
{
    wchar_t details[240];
    swprintf(details,_countof(details),L"step=%ls | status=%u | win32=%lu | helper_exit=%lu | target_version=%lu.%lu.%lu",
        step,(unsigned)status,windows_error,helper_exit,version.major,version.minor,version.patch);
    NativeLifecycleEvent(&g_lifecycle,L"update_failed",details);
}
static void LogUpdateCheckFinished(BOOL background,const wchar_t *result,const UpdateRelease *release)
{
    wchar_t latest[64]=L"unknown",details[200];
    if(release&&release->asset_id)
        swprintf(latest,_countof(latest),L"%lu.%lu.%lu",release->version.major,release->version.minor,release->version.patch);
    swprintf(details,_countof(details),L"source=%ls | result=%ls | latest_version=%ls",
        background?L"background":L"manual",result,latest);
    NativeLifecycleEvent(&g_lifecycle,L"update_check_finished",details);
    u_last_check_finished=GetTickCount64();
}
static void LogUpdateNotification(const wchar_t *version,const wchar_t *result)
{
    wchar_t details[120];
    swprintf(details,_countof(details),L"result=%ls | version=%ls",result,version);
    NativeLifecycleEvent(&g_lifecycle,L"update_notification",details);
}
static BOOL UpdateCanRetryInstall(void){
    return u_state==UPDATE_UI_ERROR&&u_failed_action==2&&u_stage.executable[0];
}
static BOOL UpdateHasAction(void){
    return u_state==UPDATE_UI_AVAILABLE||u_state==UPDATE_UI_READY||UpdateCanRetryInstall()||
        (u_state==UPDATE_UI_ERROR&&u_failed_action==1&&u_release.asset_id);
}
static const wchar_t *UpdateActionLabel(BOOL available){
    if(available)return g_russian?L"Обновить":L"Update";
    return g_russian?L"Проверить":L"Check";
}
static void UpdateInstallPreparationError(HWND settings,const wchar_t *step,UpdateStatus status,DWORD windows_error){
    LogUpdateFailure(step,status,windows_error,0,u_release.version);
    u_failed_action=2;u_state=UPDATE_UI_ERROR;u_error=status;
    wcscpy_s(u_reason,_countof(u_reason),g_russian?
        L"Не удалось подготовить установку. Подробности в «Диагностике».":
        L"Could not prepare installation. See Diagnostics for details.");
    UpdateUiRender(settings);
}
static BOOL UpdatePopoverDirty(TaskPopover *p){return p&&p->window&&(p->sending||p->note_save_failed||(p->kind==1&&p->input&&GetWindowTextLengthW(p->input)>0));}
static BOOL UpdateInstallAllowed(wchar_t *reason,size_t capacity){
    const wchar_t *message=NULL;
    if(g_jira_busy||UpdateSettingsAccountBusy())message=g_russian?L"Дождитесь завершения запроса Jira.":L"Wait for the Jira request to finish.";
    else if(g_completion_active_count)message=g_russian?L"Закройте окно завершения задачи.":L"Close the task completion dialog.";
    else if(g_workday_edit||g_widget_edit||g_editing_note||g_bookmarks.editing)message=g_russian?L"Сохраните или отмените текущее редактирование.":L"Save or cancel the current edit.";
    else if(UpdateSettingsDirty())message=g_russian?L"Сохраните или отмените изменения настроек.":L"Save or cancel your settings changes.";
    else{
        BOOL dirty=UpdatePopoverDirty(&g_attached_popover);for(TaskPopover *p=g_detached_popovers;p;p=p->next)dirty|=UpdatePopoverDirty(p);
        if(dirty)message=g_russian?L"Сохраните заметки и отправьте или очистите черновики.":L"Save notes and send or clear comment drafts.";
    }
    if(reason&&capacity)wcsncpy_s(reason,capacity,message?message:L"",_TRUNCATE);return !message;
}
static BOOL UpdateUiBusy(void){return (u_state==UPDATE_UI_CHECKING&&(!u_work||!u_work->background))||u_state==UPDATE_UI_DOWNLOADING||u_state==UPDATE_UI_APPLYING;}
static void UpdateWorkRelease(UpdateWork *work){
    if(!work||InterlockedDecrement(&work->references))return;
    if(work->thread)CloseHandle(work->thread);if(work->ready)CloseHandle(work->ready);if(work->helper)CloseHandle(work->helper);
    UpdateStageCleanup(&work->stage);free(work);
}
static void UpdateFreeze(BOOL freeze){
    EnableWindow(g_window,!freeze);if(u_settings&&IsWindow(u_settings))EnableWindow(u_settings,!freeze);
    if(u_details)EnableWindow(u_details,!freeze);
    if(g_attached_popover.window)EnableWindow(g_attached_popover.window,!freeze);
    for(TaskPopover *p=g_detached_popovers;p;p=p->next)if(p->window)EnableWindow(p->window,!freeze);
}
static void UpdateStopHelper(HANDLE helper){
    /* This is exclusively the child handle returned by CreateProcess, never a
       PID lookup. Parent is still alive, so the helper cannot have begun apply. */
    if(helper&&WaitForSingleObject(helper,0)==WAIT_TIMEOUT&&TerminateProcess(helper,UPDATE_CANCELLED))WaitForSingleObject(helper,200);
}
static void UpdateUiCancel(void){
    UpdateDetailsClose();
    if(!u_shutdown&&!u_handoff&&u_work&&u_work->background){u_settings=NULL;return;}
    if(!u_shutdown&&!u_handoff&&!u_work){
        ++u_generation; /* Detach invalidates queued manual results, not cached discovery. */
        if(u_state==UPDATE_UI_READY||UpdateCanRetryInstall()){
            UpdateStageCleanup(&u_stage);u_state=u_release.asset_id?UPDATE_UI_AVAILABLE:UPDATE_UI_IDLE;
        }
        u_settings=NULL;u_reason[0]=0;return;
    }
    if(u_work&&u_work->action==0)LogUpdateCheckFinished(u_work->background,L"cancelled",NULL);
    ++u_generation;
    if(u_work){InterlockedExchange(&u_work->cancel.cancelled,1);UpdateStopHelper(u_work->helper);UpdateWorkRelease(u_work);u_work=NULL;}
    if(!u_handoff){UpdateStageCleanup(&u_stage);u_state=UPDATE_UI_IDLE;u_reason[0]=0;}
    u_settings=NULL;
}
static void UpdateUiAttach(HWND settings){u_settings=settings;UpdateUiRender(settings);}
static void UpdateUiAbortHandoff(const wchar_t *step,DWORD helper_exit){
    if(!u_handoff)return;UpdateStopHelper(u_helper);if(u_helper)CloseHandle(u_helper);u_helper=NULL;
    u_handoff=FALSE;g_allow_close=FALSE;g_shutdown_reason=L"normal";UpdateFreeze(FALSE);
    if(g_lifecycle.started&&g_lifecycle.update_path[0])DeleteFileW(g_lifecycle.update_path);
    LogUpdateFailure(step,UPDATE_BUSY,0,helper_exit,u_release.version);
    u_failed_action=2;u_state=UPDATE_UI_ERROR;u_error=UPDATE_BUSY;UpdateUiRender(u_settings);
}
static void UpdateUiProgress(DWORD received,DWORD total,void *context){(void)total;UpdateWork *work=context;InterlockedExchange(&work->received,(LONG)received);}
static DWORD WINAPI UpdateUiWorker(void *arg){
    UpdateWork *work=arg;
    if(work->action==0){
        work->step=L"check_release";
        work->status=UpdateCheckWithNotes(work->current,&work->cancel,&work->release,work->notes,UPDATE_NOTES_CAP);
    }
    else if(work->action==1){
        work->step=L"create_staging_directory";
        work->status=UpdateStageCreate(&work->stage);
        if(work->status!=UPDATE_OK)work->windows_error=GetLastError();
        if(work->status==UPDATE_OK){
            work->step=L"create_staged_exe";
            HANDLE file=CreateFileW(work->stage.executable,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
            if(file==INVALID_HANDLE_VALUE){work->windows_error=GetLastError();work->status=UPDATE_IO;}
            else{
                work->step=L"download_exe";
                work->status=UpdateDownloadWithProgress(&work->release,file,&work->cancel,UpdateUiProgress,work);
                if(work->status==UPDATE_IO)work->windows_error=GetLastError();
                if(work->status==UPDATE_OK){
                    work->step=L"verify_download";
                    InterlockedExchange(&work->verifying,1);work->status=UpdateVerifyFile(file,&work->release);
                }
                CloseHandle(file);
            }
        }
    }else{
        work->step=L"wait_for_installer";
        HANDLE handles[]={work->ready,work->helper};DWORD wait=WaitForMultipleObjects(2,handles,FALSE,15000);
        work->status=UPDATE_IO;
        if(wait==WAIT_TIMEOUT)work->windows_error=ERROR_TIMEOUT;
        else if(wait==WAIT_FAILED)work->windows_error=GetLastError();
        else if(wait==WAIT_OBJECT_0&&WaitForSingleObject(work->helper,0)==WAIT_TIMEOUT)work->status=UPDATE_OK;
        else if(GetExitCodeProcess(work->helper,&work->helper_exit)){
            work->step=L"installer_exited_before_handoff";
            if(work->helper_exit==UPDATE_INVALID||work->helper_exit==UPDATE_BUSY)work->status=(UpdateStatus)work->helper_exit;
        }else work->windows_error=GetLastError();
    }
    if(work->cancel.cancelled)work->status=UPDATE_CANCELLED;
    EnterCriticalSection(&u_post_lock);
    BOOL posted=!u_shutdown&&PostMessageW(work->owner,work->action==2?WM_UPDATE_READY:WM_UPDATE_RESULT,0,(LPARAM)work);
    LeaveCriticalSection(&u_post_lock);
    if(!posted)UpdateWorkRelease(work);return 0;
}
static BOOL UpdateUiStart(UpdateWork *work,HWND settings){
    if(!u_lock_initialized){InitializeCriticalSection(&u_post_lock);u_lock_initialized=TRUE;}
    work->references=2;work->generation=++u_generation;work->owner=g_window;u_settings=settings;u_work=work;
    work->thread=CreateThread(NULL,0,UpdateUiWorker,work,0,NULL);
    if(!work->thread){
        DWORD error=GetLastError();int action=work->action;UpdateVersion version=work->release.version;
        UpdateStopHelper(work->helper);
        if(action==2){u_stage=work->stage;memset(&work->stage,0,sizeof(work->stage));}
        UpdateWorkRelease(work);UpdateWorkRelease(work);u_work=NULL;
        if(action==2)UpdateInstallPreparationError(settings,L"start_update_worker",UPDATE_IO,error);
        else{
            LogUpdateFailure(L"start_update_worker",UPDATE_IO,error,0,version);
            u_failed_action=action;u_state=UPDATE_UI_ERROR;u_error=UPDATE_IO;UpdateUiRender(settings);
        }
        return FALSE;
    }
    UpdateUiRender(settings);return TRUE;
}
static void UpdateUiBeginCheckMode(HWND settings,BOOL background){
    if(UpdateUiBusy()||u_work||u_handoff||u_shutdown)return;
    if(UpdateSettingsAccountBusy()){if(!background){u_state=UPDATE_UI_ERROR;u_error=UPDATE_BUSY;UpdateUiRender(settings);}return;}
    u_auto_block_reason=NULL;
    NativeLifecycleEvent(&g_lifecycle,L"update_check_started",background?
        L"source=background | current_version=" APP_VERSION:L"source=manual | current_version=" APP_VERSION);
    UpdateWork *work=calloc(1,sizeof(*work));
    if(!work){LogUpdateCheckFinished(background,L"out_of_memory",NULL);return;}
    UpdateStageCleanup(&u_stage);work->action=0;work->background=background;UpdateParseVersion(APP_VERSION,&work->current);u_reason[0]=0;
    UpdateUiState previous=u_state;work->previous_state=previous;u_state=UPDATE_UI_CHECKING;
    if(!UpdateUiStart(work,settings)){
        LogUpdateCheckFinished(background,L"worker_start_failed",NULL);
        if(background){u_state=previous;UpdateUiRender(u_settings);}
    }
}
static void UpdateUiBeginCheck(HWND settings){UpdateUiBeginCheckMode(settings,FALSE);}
static void UpdateUiAutoInit(void){
    u_auto_startup_due=GetTickCount64()+30000;
    u_last_check_finished=0;u_auto_block_reason=NULL;u_notified_memory[0]=0;
}
static void UpdateUiAutoTick(void){
    if(u_shutdown||u_handoff||!u_auto_startup_due)return;
    ULONGLONG due=u_last_check_finished?u_last_check_finished+(ULONGLONG)g_refresh_minutes*60000:u_auto_startup_due;
    if(GetTickCount64()<due){u_auto_block_reason=NULL;return;}
    if(u_work&&u_work->action==0)return;
    const wchar_t *reason=NULL;
    if(g_refresh_presence.locked)reason=L"windows_locked";
    else if(g_refresh_presence.suspended)reason=L"windows_sleep";
    else if(g_jira_busy)reason=L"jira_busy";
    else if(UpdateSettingsAccountBusy())reason=L"jira_account_busy";
    else if(u_work||u_state==UPDATE_UI_READY||u_state==UPDATE_UI_DOWNLOADING||u_state==UPDATE_UI_APPLYING||UpdateCanRetryInstall())reason=L"updater_busy";
    if(reason){
        if(!u_auto_block_reason||wcscmp(reason,u_auto_block_reason)){
            wchar_t details[80];swprintf(details,_countof(details),L"reason=%ls",reason);
            NativeLifecycleEvent(&g_lifecycle,L"update_check_deferred",details);
            u_auto_block_reason=reason;
        }
        return;
    }
    UpdateUiBeginCheckMode(u_settings,TRUE);
}
static void UpdateUiNotifyAvailable(void){
    if(g_notifications_muted)return;
    wchar_t version[64],previous[64];swprintf(version,64,L"%lu.%lu.%lu",u_release.version.major,u_release.version.minor,u_release.version.patch);
    GetPrivateProfileStringW(L"Updates",L"NotifiedVersion",L"",previous,64,g_settings_path);
    if(!wcscmp(version,previous)){
        wcscpy_s(u_notified_memory,64,version);LogUpdateNotification(version,L"already_notified");return;
    }
    if(!wcscmp(version,u_notified_memory)){
        WritePrivateProfileStringW(L"Updates",L"NotifiedVersion",version,g_settings_path);LogUpdateNotification(version,L"already_notified");return;
    }
    NOTIFYICONDATAW notice=g_tray;notice.uFlags=NIF_INFO;notice.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    wcscpy_s(notice.szInfoTitle,_countof(notice.szInfoTitle),g_russian?APP_TITLE L": доступно обновление":APP_TITLE L": update available");
    swprintf(notice.szInfo,_countof(notice.szInfo),g_russian?L"Версия %ls. Нажмите, чтобы открыть обновление приложения.":L"Version %ls. Click to open application updates.",version);
    BOOL accepted=Shell_NotifyIconW(NIM_MODIFY,&notice);
    LogUpdateNotification(version,accepted?L"accepted_by_windows":L"not_accepted_by_windows");
    if(accepted){g_update_notice=TRUE;wcscpy_s(u_notified_memory,64,version);WritePrivateProfileStringW(L"Updates",L"NotifiedVersion",version,g_settings_path);}
}
static void UpdateUiBeginDownload(HWND settings){
    if(u_state!=UPDATE_UI_AVAILABLE||u_work||UpdateSettingsAccountBusy()||u_handoff||u_shutdown)return;
    UpdateWork *work=calloc(1,sizeof(*work));if(!work)return;work->action=1;work->release=u_release;u_state=UPDATE_UI_DOWNLOADING;UpdateUiStart(work,settings);
}
static void UpdateUiBeginInstall(HWND settings){
    if(u_state!=UPDATE_UI_READY||u_work||u_handoff)return;
    if(!UpdateInstallAllowed(u_reason,_countof(u_reason))){UpdateUiRender(settings);return;}
    wchar_t text[256];swprintf(text,_countof(text),g_russian?L"Обновить " APP_TITLE L" %ls до %lu.%lu.%lu и перезапустить?":L"Update " APP_TITLE L" %ls to %lu.%lu.%lu and restart?",APP_VERSION,u_release.version.major,u_release.version.minor,u_release.version.patch);
    if(MessageBoxW(u_details?u_details:settings,text,APP_TITLE,MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
    if(!UpdateInstallAllowed(u_reason,_countof(u_reason))){UpdateUiRender(settings);return;}
    UpdateApplyRequest request={0};request.parent_pid=GetCurrentProcessId();request.release=u_release;FILETIME c,e,k,t;
    if(!GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&t)){
        UpdateInstallPreparationError(settings,L"read_running_app",UPDATE_IO,GetLastError());return;
    }
    request.parent_created=((ULONGLONG)c.dwHighDateTime<<32)|c.dwLowDateTime;
    wchar_t module[MAX_PATH],canonical[MAX_PATH+8];DWORD length=GetModuleFileNameW(NULL,module,MAX_PATH);
    HANDLE f=length&&length<MAX_PATH?CreateFileW(module,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL):INVALID_HANDLE_VALUE;
    DWORD n=f!=INVALID_HANDLE_VALUE?GetFinalPathNameByHandleW(f,canonical,_countof(canonical),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS):0;
    DWORD error=n?ERROR_INVALID_DATA:GetLastError();
    if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);
    if(!n||n>=_countof(canonical)||wcsncmp(canonical,L"\\\\?\\",4)||wcslen(canonical+4)>=MAX_PATH){
        UpdateInstallPreparationError(settings,L"resolve_installed_exe",UPDATE_INVALID,error);return;
    }
    wcscpy_s(request.target,MAX_PATH,canonical+4);
    UpdateWork *work=calloc(1,sizeof(*work));if(!work)return;work->action=2;work->release=u_release;
    UpdateStatus status=UpdateLaunchHelperTracked(&u_stage,&request,&work->ready,&work->helper);
    if(status!=UPDATE_OK){
        error=GetLastError();free(work);
        if(status==UPDATE_INVALID)UpdateStageCleanup(&u_stage);
        UpdateInstallPreparationError(settings,L"launch_installer",status,error);
        if(status==UPDATE_INVALID)u_failed_action=1;
        return;
    }
    work->stage=u_stage;memset(&u_stage,0,sizeof(u_stage));u_state=UPDATE_UI_APPLYING;u_reason[0]=0;
    UpdateUiStart(work,settings);
}
static void UpdateUiRetry(HWND settings){
    if(u_work)return;
    if(UpdateCanRetryInstall()){
        u_state=UPDATE_UI_READY;u_reason[0]=0;UpdateUiRender(settings);UpdateUiBeginInstall(settings);
    }else if(u_failed_action==1&&u_release.asset_id){
        u_state=UPDATE_UI_AVAILABLE;UpdateUiBeginDownload(settings);
    }else UpdateUiBeginCheck(settings);
}
static BOOL UpdateUiHandleMessage(UINT message,WPARAM wp,LPARAM lp){
    (void)wp;if(message!=WM_UPDATE_RESULT&&message!=WM_UPDATE_READY)return FALSE;UpdateWork *work=(UpdateWork*)lp;if(!work)return TRUE;
    BOOL current=work->generation==u_generation&&!u_shutdown&&(work->background||(u_settings&&IsWindow(u_settings)));
    if(work==u_work){u_work=NULL;UpdateWorkRelease(work);}
    if(current){
        u_error=work->status;u_reason[0]=0;
        if(work->status!=UPDATE_OK&&work->status!=UPDATE_NONE){
            u_failed_action=work->action;
            u_state=work->background?work->previous_state:UPDATE_UI_ERROR;UpdateStopHelper(work->helper);
            if(work->action==0){
                const wchar_t *result=L"failed";
                if(work->status==UPDATE_NETWORK)result=L"network_error";
                else if(work->status==UPDATE_INVALID)result=L"invalid_release";
                else if(work->status==UPDATE_CANCELLED)result=L"cancelled";
                LogUpdateCheckFinished(work->background,result,NULL);
            }
            if(work->status!=UPDATE_CANCELLED)LogUpdateFailure(work->step?work->step:L"update_worker",
                work->status,work->windows_error,work->helper_exit,work->release.version);
            if(work->action==1&&work->status!=UPDATE_CANCELLED){
                wcscpy_s(u_reason,_countof(u_reason),work->status==UPDATE_INVALID?
                    (g_russian?L"Файл не прошёл проверку. Подробности в «Диагностике».":L"The file did not pass verification. See Diagnostics."):
                    (g_russian?L"Не удалось скачать обновление. Подробности в «Диагностике».":L"Could not download the update. See Diagnostics."));
            }else if(work->action==2){
                u_stage=work->stage;memset(&work->stage,0,sizeof(work->stage));
                wcscpy_s(u_reason,_countof(u_reason),work->windows_error==ERROR_TIMEOUT?
                    (g_russian?L"Установщик не ответил. Подробности в «Диагностике».":L"The installer timed out. See Diagnostics."):
                    (g_russian?L"Установщик отклонил обновление. Подробности в «Диагностике».":L"The installer rejected the update. See Diagnostics."));
            }
        }
        else if(work->action==0){u_release=work->release;wcscpy_s(u_notes,UPDATE_NOTES_CAP,work->notes);u_no_release=work->status==UPDATE_NONE&&!work->release.asset_id;
            u_local_newer=work->status==UPDATE_NONE&&work->release.asset_id&&UpdateCompareVersion(work->current,work->release.version)>0;
            u_state=work->status==UPDATE_OK?UPDATE_UI_AVAILABLE:UPDATE_UI_CURRENT;
            LogUpdateCheckFinished(work->background,work->status==UPDATE_OK?L"update_available":u_no_release?L"no_release":L"no_update",&work->release);
            g_update_available=work->status==UPDATE_OK;
            g_activity_update_checked=TRUE;
            g_activity_latest_update=g_update_available?work->release.version:(UpdateVersion){0};
            if(g_update_available)RecordAvailableAppVersion(work->release.version);
            else RefreshDesktopWidgetFeed();
            if(g_settings){
                SetWindowTextW(g_settings,g_update_available?(g_russian?L"Доступно обновление":L"Update available"):(g_russian?L"Настройки":L"Settings"));
                InvalidateRect(g_settings,NULL,FALSE);
            }
            if(work->background&&u_state==UPDATE_UI_AVAILABLE)UpdateUiNotifyAvailable();
        }
        else if(work->action==1){UpdateStageCleanup(&u_stage);u_stage=work->stage;memset(&work->stage,0,sizeof(work->stage));u_state=UPDATE_UI_READY;}
        else if(!UpdateInstallAllowed(u_reason,_countof(u_reason))){
            UpdateStopHelper(work->helper);
            u_stage=work->stage;memset(&work->stage,0,sizeof(work->stage));
            u_failed_action=2;u_state=UPDATE_UI_ERROR;u_error=UPDATE_BUSY;
        }
        else{
            u_helper=work->helper;work->helper=NULL;u_stage=work->stage;memset(&work->stage,0,sizeof(work->stage));u_handoff=TRUE;g_allow_close=TRUE;g_shutdown_reason=L"update";UpdateFreeze(TRUE);
            if(!SaveSettings()){
                wcscpy_s(u_reason,256,g_russian?L"Не удалось сохранить состояние. Обновление отменено.":L"Could not save state. Update cancelled.");
                UpdateUiAbortHandoff(L"save_before_update",0);
            }
            else if(WaitForSingleObject(u_helper,0)!=WAIT_TIMEOUT){
                DWORD exit_code=0;GetExitCodeProcess(u_helper,&exit_code);
                wcscpy_s(u_reason,256,g_russian?L"Установщик завершился до перезапуска. См. «Диагностику».":L"The installer exited before restart. See Diagnostics.");
                UpdateUiAbortHandoff(L"installer_exited_before_close",exit_code);
            }
            else{
                if(g_lifecycle.started&&g_lifecycle.update_path[0]){HANDLE marker=CreateFileW(g_lifecycle.update_path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_HIDDEN,NULL);if(marker!=INVALID_HANDLE_VALUE){FlushFileBuffers(marker);CloseHandle(marker);}}
                NativeLifecycleEvent(&g_lifecycle,L"update_handoff",L"reason=verified_helper_ready");SendMessageW(g_window,WM_CLOSE,0,0);
                if(IsWindow(g_window))UpdateUiAbortHandoff(L"app_did_not_close",0);
            }
        }
        if(!u_shutdown)UpdateUiRender(u_settings);
    }
    UpdateWorkRelease(work);return TRUE;
}
static void UpdateUiShutdown(void){
    if(u_lock_initialized){EnterCriticalSection(&u_post_lock);InterlockedExchange(&u_shutdown,1);LeaveCriticalSection(&u_post_lock);}else InterlockedExchange(&u_shutdown,1);
    UpdateUiCancel();MSG msg;while(PeekMessageW(&msg,g_window,WM_UPDATE_RESULT,WM_UPDATE_READY,PM_REMOVE))UpdateWorkRelease((UpdateWork*)msg.lParam);
    if(u_helper){CloseHandle(u_helper);u_helper=NULL;} /* committed child waits for normal process exit */
}
#include "native_update_details.h"
static void UpdateUiRender(HWND settings){
    if(!settings||!IsWindow(settings))return;wchar_t status[256];
    switch(u_state){
    case UPDATE_UI_CHECKING:wcscpy_s(status,256,g_russian?L"Проверка обновлений…":L"Checking for updates…");break;
    case UPDATE_UI_CURRENT:wcscpy_s(status,256,u_no_release?(g_russian?L"Пока нет опубликованных версий":L"No published releases yet"):u_local_newer?(g_russian?L"Установлена версия новее опубликованной":L"Installed version is newer than the published release"):(g_russian?L"Установлена актуальная версия":L"You have the latest version"));break;
    case UPDATE_UI_AVAILABLE:swprintf(status,256,g_russian?L"Доступна версия %lu.%lu.%lu":L"Version %lu.%lu.%lu is available",u_release.version.major,u_release.version.minor,u_release.version.patch);break;
    case UPDATE_UI_DOWNLOADING:wcscpy_s(status,256,g_russian?L"Скачивание и проверка файла…":L"Downloading and verifying…");break;
    case UPDATE_UI_READY:wcscpy_s(status,256,u_reason[0]?u_reason:(g_russian?L"Файл проверен. Нажмите «Обновить» для установки и перезапуска.":L"Verified. Click Update to install and restart."));break;
    case UPDATE_UI_APPLYING:wcscpy_s(status,256,g_russian?L"Подготовка безопасного перезапуска…":L"Preparing a safe restart…");break;
    case UPDATE_UI_ERROR:wcscpy_s(status,256,u_reason[0]?u_reason:u_error==UPDATE_BUSY?(g_russian?L"Дождитесь завершения текущей операции.":L"Wait for the current operation."):u_error==UPDATE_INVALID?(g_russian?L"Файл или данные версии не прошли проверку.":L"Release or file verification failed."):u_error==UPDATE_NETWORK?(g_russian?L"Не удалось проверить обновления. Повторите позже.":L"Update request failed. Try again later."):(g_russian?L"Не удалось подготовить обновление.":L"Could not prepare the update."));break;
    default:wcscpy_s(status,256,g_russian?L"Проверка при запуске и по интервалу во вкладке Jira.":L"Checks run on startup and at the interval set in Jira settings.");break;
    }
    HWND action=GetDlgItem(settings,242);
    SetWindowTextW(GetDlgItem(settings,235),status);
    SetWindowTextW(action,UpdateActionLabel(UpdateHasAction()||u_state==UPDATE_UI_DOWNLOADING||u_state==UPDATE_UI_APPLYING));
    EnableWindow(action,!u_work&&!UpdateUiBusy()&&!UpdateSettingsAccountBusy());
    LayoutSettings();
    UpdateDetailsRender();
}
