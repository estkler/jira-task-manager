#include <windows.h>
#include <assert.h>
BOOL FixtureNoAccount(void){return FALSE;}
BOOL FixtureNoUrl(wchar_t *url,size_t count){(void)count;url[0]=0;return FALSE;}
#define JiraHasAccount FixtureNoAccount
#define JiraGetUrl FixtureNoUrl
#include "native.c"
int main(void)
{
    g_instance=GetModuleHandleW(NULL);g_dpi=96;g_russian=TRUE;
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};assert(InitCommonControlsEx(&common));
    wchar_t temporary[MAX_PATH];assert(GetTempPathW(MAX_PATH,temporary));assert(GetTempFileNameW(temporary,L"avp",0,g_settings_path));
    g_window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,740,550,NULL,NULL,g_instance,NULL);assert(g_window);CreateControls();
    WNDCLASSW wc={0};wc.lpfnWndProc=SettingsProcedure;wc.hInstance=g_instance;wc.lpszClassName=L"AvatarSettingsFixture";assert(RegisterClassW(&wc));
    HWND settings=CreateWindowExW(0,wc.lpszClassName,L"",WS_POPUP,0,0,S(SETTINGS_WIDTH_DIP),S(SETTINGS_HEIGHT_DIP),g_window,NULL,g_instance,NULL);assert(settings);SettingsTab(3);
    assert(!SettingsItem(257)&&!SettingsItem(259));
    assert(NativeAvatarCacheSaveDays(g_settings_path,42));
    assert(!UpdateSettingsDirty()&&SaveNativePreferences());
    assert(NativeAvatarCacheDays(g_settings_path)==42);
    ResetSettingsDraft();assert(SaveNativePreferences()&&NativeAvatarCacheDays(g_settings_path)==42);
    DestroyWindow(settings);DestroyWindow(g_window);assert(DeleteFileW(g_settings_path));
    puts("Saving or resetting General settings preserves the existing avatar cache lifetime");
    return 0;
}
