#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include "native_update.h"
#include "native_update_apply.h"
static BOOL fixture_set_file_information(HANDLE file,FILE_INFO_BY_HANDLE_CLASS kind,void *buffer,DWORD size){
    if(kind==FileRenameInfo){
        const FILE_RENAME_INFO *rename=buffer;
        if(size<sizeof(*rename)+rename->FileNameLength||
           rename->FileNameLength%sizeof(wchar_t)||rename->FileName[rename->FileNameLength/sizeof(wchar_t)]!=L'\0'){
            SetLastError(ERROR_INVALID_NAME);
            return FALSE;
        }
        static int calls;
        wchar_t flag[8];
        ++calls;
        if((GetEnvironmentVariableW(L"JTM_FIXTURE_FAIL_RENAME",flag,_countof(flag))&&calls==2)||
           (GetEnvironmentVariableW(L"JTM_FIXTURE_FAIL_ROLLBACK",flag,_countof(flag))&&calls>=2)){
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
    }
    return SetFileInformationByHandle(file,kind,buffer,size);
}
#define SetFileInformationByHandle fixture_set_file_information
#include "native_update_apply.c"
#undef SetFileInformationByHandle

static BOOL fixture_nonce(wchar_t out[33]){wcscpy_s(out,33,L"00000000000000000000000000000000");return TRUE;}
static BOOL fixture_start_failed(const wchar_t *target,const wchar_t *directory){(void)target;(void)directory;SetLastError(ERROR_ACCESS_DENIED);return FALSE;}
static BOOL fixture_copy_failed(HANDLE source,HANDLE target){(void)source;(void)target;SetLastError(ERROR_ACCESS_DENIED);return FALSE;}
static void marker(const wchar_t *name){
    wchar_t path[MAX_PATH];GetModuleFileNameW(NULL,path,MAX_PATH);wchar_t *last=wcsrchr(path,L'\\');if(!last)return;
    last[1]=0;wcscat_s(path,MAX_PATH,name);HANDLE f=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);
}
static void fixture_report(const UpdateApplyFailure *failure){
    wchar_t path[MAX_PATH],text[2048];wcscpy_s(path,MAX_PATH,failure->target);wchar_t *last=wcsrchr(path,L'\\');last[1]=0;wcscat_s(path,MAX_PATH,L"failure-report.txt");
    if(!UpdateFormatApplyFailure(failure,FALSE,text,_countof(text)))return;
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);if(f==INVALID_HANDLE_VALUE)return;DWORD written;
    WriteFile(f,failure,sizeof(*failure),&written,NULL);WriteFile(f,text,(DWORD)((wcslen(text)+1)*sizeof(wchar_t)),&written,NULL);FlushFileBuffers(f);CloseHandle(f);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR command,int show){
    (void)instance;(void)previous;(void)command;(void)show;int argc;wchar_t **argv=CommandLineToArgvW(GetCommandLineW(),&argc);int result=0;
    if(argc>1&&!wcscmp(argv[1],L"--apply-update")){
        wchar_t report_start[8];
        if(GetEnvironmentVariableW(L"JTM_FIXTURE_REPORT_START",report_start,8))marker(L"helper-started");
        wchar_t flag[8];UpdateApplyOps ops={NULL,GetEnvironmentVariableW(L"JTM_FIXTURE_FAIL_START",flag,8)?fixture_start_failed:NULL,GetEnvironmentVariableW(L"JTM_FIXTURE_SHORT_WAIT",flag,8)?125:60000,GetEnvironmentVariableW(L"JTM_FIXTURE_FIXED_NONCE",flag,8)?fixture_nonce:NULL,GetEnvironmentVariableW(L"JTM_FIXTURE_FAIL_COPY",flag,8)?fixture_copy_failed:NULL,fixture_report};
        result=UpdateRunHelperUsing(argc,argv,&ops);
    }else if(argc==4&&!wcscmp(argv[1],L"--fixture-parent")){
        UpdateStage stage={0};wcscpy_s(stage.executable,MAX_PATH,argv[2]);wcscpy_s(stage.directory,MAX_PATH,argv[2]);*wcsrchr(stage.directory,L'\\')=0;
        stage.directory_lock=CreateFileW(stage.directory,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
        UpdateApplyRequest request={0};request.parent_pid=GetCurrentProcessId();FILETIME created,exit,kernel,user;GetProcessTimes(GetCurrentProcess(),&created,&exit,&kernel,&user);
        request.parent_created=((ULONGLONG)created.dwHighDateTime<<32)|created.dwLowDateTime;GetModuleFileNameW(NULL,request.target,MAX_PATH);
        HANDLE f=CreateFileW(stage.executable,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);result=UpdateInspectFile(f,&request.release);if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);
        HANDLE ready=NULL;if(result==UPDATE_OK)result=UpdateLaunchHelper(&stage,&request,&ready);
        if(result==UPDATE_OK&&WaitForSingleObject(ready,5000)==WAIT_OBJECT_0){marker(L"parent-ready");Sleep(wcstoul(argv[3],NULL,10));}
        else result=20;
        if(ready)CloseHandle(ready);if(stage.directory_lock!=INVALID_HANDLE_VALUE)CloseHandle(stage.directory_lock);
    }else marker(L"started-30");
    LocalFree(argv);return result;
}
