#include <windows.h>
#include <assert.h>
#include <stdio.h>
static UINT command=2355;static BOOL dimmed_expected;static int warnings;
static BOOL expect_reset_menu;
static BOOL expect_folder_menu;
static int expected_choice=-1;
static void (*during_menu)(void);
static wchar_t capture_directory[MAX_PATH];
static BOOL check_title_font;
static int WINAPI TitleDrawFixture(HDC dc,LPCWSTR text,int count,LPRECT rect,UINT format){
    if(check_title_font&&text&&!wcscmp(text,L"Long-running task")){
        LOGFONTW font;assert(GetObjectW(GetCurrentObject(dc,OBJ_FONT),sizeof(font),&font)==sizeof(font));
        assert(font.lfItalic&&"Dimmed task title must render in italic");
    }
    return DrawTextW(dc,text,count,rect,format);
}
static BOOL count_key_measures;static int key_measures;
static BOOL WINAPI KeyMeasureFixture(HDC dc,LPCWSTR text,int count,LPSIZE size){
    if(count_key_measures&&count>2&&text[0]==L'Q'&&text[1]==L'-')key_measures++;
    return GetTextExtentPoint32W(dc,text,count,size);
}
static BOOL WINAPI MenuFixture(HMENU,UINT,int,int,int,HWND,const RECT*);
static int WINAPI ErrorFixture(HWND w,LPCWSTR t,LPCWSTR c,UINT f){warnings++;return IDOK;}
static UINT nonclient_clicks;
static ULONGLONG folder_fixture_time;
static BOOL folder_fixture_reduce_motion;
static ULONGLONG WINAPI FolderFixtureClock(void)
{
    return folder_fixture_time?folder_fixture_time:GetTickCount64();
}
static BOOL WINAPI FolderFixtureParameters(UINT action,UINT parameter,PVOID value,UINT flags)
{
    if(folder_fixture_time&&action==SPI_GETCLIENTAREAANIMATION){*(BOOL*)value=!folder_fixture_reduce_motion;return TRUE;}
    return SystemParametersInfoW(action,parameter,value,flags);
}
static int folder_opens;
static wchar_t opened_folder[4096];
static HINSTANCE WINAPI OpenFolderFixture(HWND owner,LPCWSTR verb,LPCWSTR path,LPCWSTR parameters,LPCWSTR directory,INT show)
{
    ++folder_opens;wcscpy_s(opened_folder,_countof(opened_folder),path);
    return (HINSTANCE)(INT_PTR)33;
}
static LRESULT WINAPI DefaultWindowFixture(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    if(message==WM_NCLBUTTONDOWN){++nonclient_clicks;return 0;}
    return DefWindowProcW(window,message,wp,lp);
}
#define TrackPopupMenu MenuFixture
#define MessageBoxW ErrorFixture
#define DrawTextW TitleDrawFixture
#define GetTextExtentPoint32W KeyMeasureFixture
#define DefWindowProcW DefaultWindowFixture
#define ShellExecuteW OpenFolderFixture
#define GetTickCount64 FolderFixtureClock
#define SystemParametersInfoW FolderFixtureParameters
#include "native.c"
#undef MessageBoxW
#undef DefWindowProcW
#undef ShellExecuteW
#undef GetTickCount64
#undef SystemParametersInfoW

static BOOL WINAPI MenuFixture(HMENU menu,UINT flags,int x,int y,int reserved,HWND owner,const RECT *rect){
    if(expected_choice>=0){
        assert(owner==g_window&&GetMenuItemCount(menu)==4&&GetMenuItemID(menu,0)==1&&GetMenuItemID(menu,1)==2);
        int result=expected_choice;expected_choice=-1;return result;
    }
    MENUITEMINFOW info={.cbSize=sizeof(info),.fMask=MIIM_DATA};
    if(expect_reset_menu){assert(GetMenuItemInfoW(menu,IDM_MARK_RESET_PINNED,FALSE,&info));return command;}
    if(expect_folder_menu){
        assert(GetMenuItemInfoW(menu,IDM_TASK_FOLDER_PICK,FALSE,&info)&&"A task must offer a folder picker from its menu");
        for(int i=0;i<GetMenuItemCount(menu);i++){
            assert(GetMenuItemInfoW(menu,i,TRUE,&info));
            PopupItem *item=(PopupItem*)info.dwItemData;
            assert(item&&!wcsstr(item->text,L"Анимация")&&!wcsstr(item->text,L"Animation"));
        }
        if(command==IDM_TASK_FOLDER_CLEAR){
            assert(GetMenuItemInfoW(menu,IDM_TASK_FOLDER_OPEN,FALSE,&info));
            assert(GetMenuItemInfoW(menu,IDM_TASK_FOLDER_CLEAR,FALSE,&info));
            return command;
        }
        return 0;
    }
    assert(GetMenuItemInfoW(menu,2355,FALSE,&info)&&"Context menu must expose dimming");
    PopupItem *item=(PopupItem*)info.dwItemData;assert(item&&!item->disabled);
    const wchar_t *expected=dimmed_expected?(g_russian?L"Обычный вид":L"Normal appearance"):(g_russian?L"Приглушить":L"Dim");
    assert(!wcscmp(item->text,expected));if(during_menu)during_menu();return command;
}
static POINT PointFor(int row){RECT r;assert(ListView_GetItemRect(g_list,row,&r,LVIR_BOUNDS));POINT p={D(65),(r.top+r.bottom)/2};ClientToScreen(g_list,&p);return p;}

typedef struct { IDataObject object;const wchar_t *first,*second; } FolderFixtureData;
static HRESULT STDMETHODCALLTYPE FolderFixtureGetData(IDataObject *self,FORMATETC *format,STGMEDIUM *medium)
{
    if(format->cfFormat!=CF_HDROP||!(format->tymed&TYMED_HGLOBAL))return DV_E_FORMATETC;
    FolderFixtureData *fixture=(FolderFixtureData*)self;
    size_t first=wcslen(fixture->first)+1,second=fixture->second?wcslen(fixture->second)+1:0;
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+(first+second+1)*sizeof(wchar_t));
    if(!memory)return E_OUTOFMEMORY;
    DROPFILES *drop=GlobalLock(memory);
    if(!drop){GlobalFree(memory);return E_OUTOFMEMORY;}
    drop->pFiles=sizeof(*drop);drop->fWide=TRUE;
    wchar_t *paths=(wchar_t*)(drop+1);
    wmemcpy(paths,fixture->first,first);
    if(second)wmemcpy(paths+first,fixture->second,second);
    GlobalUnlock(memory);
    *medium=(STGMEDIUM){.tymed=TYMED_HGLOBAL,.hGlobal=memory};
    return S_OK;
}
static DWORD FolderIconPixels(int row,RECT area)
{
    RECT client;assert(GetClientRect(g_list,&client));
    HDC screen=GetDC(g_list),memory=CreateCompatibleDC(screen);
    HBITMAP image=CreateCompatibleBitmap(screen,client.right,client.bottom);
    assert(memory&&image);
    HGDIOBJ old=SelectObject(memory,image);
    NMLVCUSTOMDRAW draw={.nmcd={.dwDrawStage=CDDS_ITEMPREPAINT,.hdc=memory,.dwItemSpec=(DWORD_PTR)row}};
    assert(DrawListCustom(&draw)==CDRF_SKIPDEFAULT);
    DWORD pixels=0;
    for(int y=area.top;y<area.bottom;y++)for(int x=area.left;x<area.right;x++){
        COLORREF pixel=GetPixel(memory,x,y);assert(pixel!=CLR_INVALID);
        pixels=(pixels*16777619)^pixel;
    }
    SelectObject(memory,old);DeleteObject(image);DeleteDC(memory);ReleaseDC(g_list,screen);
    return pixels;
}
static COLORREF FolderIconPixel(int row,POINT point)
{
    return FolderIconPixels(row,(RECT){point.x,point.y,point.x+1,point.y+1});
}
static TaskFolderProbe *WaitForFolderProbe(void)
{
    MSG result;
    for(int attempt=0;attempt<200;attempt++){
        if(PeekMessageW(&result,g_window,WM_TASK_FOLDER_PROBED,WM_TASK_FOLDER_PROBED,PM_REMOVE))
            return (TaskFolderProbe*)result.lParam;
        Sleep(10);
    }
    assert(!"Folder availability result never reached the UI thread");
    return NULL;
}
static void WaitForFolderNotification(void)
{
    for(int attempt=0;attempt<100;attempt++){
        WindowProcedure(g_window,WM_TIMER,TASK_FOLDER_WATCH_TIMER,0);
        if(g_task_folder_probe_pending)return;
        Sleep(10);
    }
    assert(!"Windows did not signal the watched directory after a rename");
}
static void TestTaskFolder(const wchar_t *directory)
{
    wchar_t path[MAX_PATH];swprintf(path,_countof(path),L"%ls\\Материалы 日本語",directory);
    assert(CreateDirectoryW(path,NULL));
    assert(SUCCEEDED(OleInitialize(NULL)));
    assert(SUCCEEDED(RegisterDragDrop(g_list,&g_folder_drop_target.target)));
    IDataObjectVtbl data_vtable={.GetData=FolderFixtureGetData};
    FolderFixtureData source={.object={&data_vtable},.first=path,.second=directory};
    IDropTarget *drop=&g_folder_drop_target.target;
    POINT target=PointFor(0);POINTL point={target.x,target.y};
    assert(FolderDropRow(point)==0);
    DWORD effect=DROPEFFECT_LINK|DROPEFFECT_MOVE;
    assert(SUCCEEDED(FolderDropEnter(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_NONE);
    source.second=NULL;source.first=g_settings_path;effect=DROPEFFECT_LINK;
    assert(SUCCEEDED(FolderDropEnter(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_NONE);
    source.first=path;
    effect=DROPEFFECT_MOVE;
    assert(SUCCEEDED(FolderDropEnter(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_NONE);
    effect=DROPEFFECT_LINK;
    assert(SUCCEEDED(FolderDropEnter(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_LINK&&g_folder_drop_row==0);
    POINT blank={5,3};ClientToScreen(g_list,&blank);effect=DROPEFFECT_LINK;
    assert(SUCCEEDED(FolderDropOver(drop,0,(POINTL){blank.x,blank.y},&effect))&&effect==DROPEFFECT_NONE&&g_folder_drop_row==-1);
    ListView_SetItemState(g_list,-1,LVIS_SELECTED,LVIS_SELECTED);
    effect=DROPEFFECT_LINK;
    assert(SUCCEEDED(FolderDropCommit(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_LINK&&g_folder_drop_row==-1);
    int index=TaskIndexAtRow(0);
    assert(!wcscmp(TaskFolderPath(&g_tasks[index]),path)&&!TaskFolderPath(&g_tasks[TaskIndexAtRow(1)]));
    assert(ListView_GetSelectedCount(g_list)==2);
    TaskItem reloaded={.key=g_tasks[index].key};
    assert(!wcscmp(TaskFolderPath(&reloaded),path));free(reloaded.folder_path);
    wchar_t old_identity[256];wcscpy_s(old_identity,_countof(old_identity),g_snapshot.identity.account_id);
    wcscpy_s(g_snapshot.identity.account_id,256,L"other-folder-fixture");
    reloaded=(TaskItem){.key=g_tasks[index].key};assert(!TaskFolderPath(&reloaded));
    wcscpy_s(g_snapshot.identity.account_id,256,old_identity);
    ClearTaskSelection();
    NameIndicatorLayout layout;
    g_tasks[index].latest_comment_id=L"folder-fixture-comment";
    g_tasks[index].local_note=DuplicateWide(L"folder-fixture-note");
    assert(NameIndicatorsForRow(0,&layout)&&layout.has_folder&&layout.has_note&&layout.has_comment);
    assert(layout.folder.right<=layout.comment.left&&layout.comment.right<=layout.note.left);
    POINT icon={(layout.folder.left+layout.folder.right)/2,(layout.folder.top+layout.folder.bottom)/2};
    int row=-1;assert(TaskListTipAtPoint(icon,&row)==TASK_TIP_FOLDER&&row==0);
    LPARAM click=MAKELPARAM(icon.x,icon.y);
    BOOL original_theme=g_dark;
    for(int dark=0;dark<2;dark++){
        g_dark=dark;RecreateBrushes();
        SendMessageW(g_list,WM_MOUSEMOVE,0,MAKELPARAM(layout.note.left+D(4),icon.y));
        COLORREF resting=FolderIconPixel(0,icon);
        assert(resting!=FolderIconPixel(0,(POINT){layout.folder.left,icon.y})&&"The folder needs a fill at rest");
        SendMessageW(g_list,WM_MOUSEMOVE,0,click);
        assert(FolderIconPixel(0,icon)!=resting&&"Moving within the same row must highlight the folder");
        SendMessageW(g_list,WM_MOUSEMOVE,0,MAKELPARAM(layout.note.left+D(4),icon.y));
        assert(FolderIconPixel(0,icon)==resting);
    }
    g_dark=original_theme;RecreateBrushes();
    SendMessageW(g_list,WM_MOUSEMOVE,0,click);
    COLORREF hovered=FolderIconPixel(0,icon);
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,click);assert(!folder_opens);
    assert(FolderIconPixel(0,icon)!=hovered&&"The folder should also respond to a press");
    SendMessageW(g_list,WM_LBUTTONUP,0,click);
    assert(FolderIconPixel(0,icon)==hovered);
    SendMessageW(g_list,WM_MOUSELEAVE,0,0);
    assert(folder_opens==1&&!wcscmp(opened_folder,path)&&!ListView_GetSelectedCount(g_list));
    ShowWindow(g_window,SW_SHOWNOACTIVATE);
    RECT icon_area=layout.folder;
    InflateRect(&icon_area,D(1),0);
    DWORD normal=FolderIconPixels(0,icon_area);
    CheckVisibleTaskFolders();assert(g_task_folder_probe_pending);
    FinishTaskFolderProbe(WaitForFolderProbe());
    assert(g_tasks[index].folder_watch);
    wchar_t moved[MAX_PATH];swprintf(moved,_countof(moved),L"%ls\\Moved materials",directory);
    folder_fixture_time=g_tasks[index].folder_checked_at;
    assert(MoveFileW(path,moved));
    WaitForFolderNotification();
    FinishTaskFolderProbe(WaitForFolderProbe());
    assert(g_tasks[index].folder_unavailable&&FolderIconPixels(0,icon_area)!=normal);
    ULONGLONG shake_started=g_tasks[index].folder_shake_started;
    assert(shake_started==folder_fixture_time&&g_folder_shake_active);
    DWORD warning_resting=FolderIconPixels(0,icon_area);
    folder_fixture_time=shake_started+TASK_FOLDER_SHAKE_MS/10;
    assert(TaskFolderShakeOffset(&g_tasks[index],folder_fixture_time)>0);
    DWORD moving_right=FolderIconPixels(0,icon_area);
    folder_fixture_time=shake_started+3*TASK_FOLDER_SHAKE_MS/10;
    assert(TaskFolderShakeOffset(&g_tasks[index],folder_fixture_time)<0);
    DWORD moving_left=FolderIconPixels(0,icon_area);
    assert(moving_right!=warning_resting&&moving_left!=warning_resting&&moving_right!=moving_left);
    folder_fixture_time=shake_started+TASK_FOLDER_SHAKE_MS;
    SendMessageW(g_list,WM_TIMER,TASK_FOLDER_SHAKE_TIMER,0);
    assert(!g_folder_shake_active&&!g_tasks[index].folder_shake_started&&FolderIconPixels(0,icon_area)==warning_resting);
    folder_fixture_time+=TASK_FOLDER_PROBE_INTERVAL_MS;
    CheckVisibleTaskFolders();assert(g_task_folder_probe_pending);
    FinishTaskFolderProbe(WaitForFolderProbe());
    assert(g_tasks[index].folder_unavailable&&!g_folder_shake_active&&"An unchanged broken link must not shake again");
    BOOL warning_theme=g_dark;
    for(int dark=0;dark<2;dark++){
        g_dark=dark;RecreateBrushes();
        POINT center={layout.folder.left+D(8),layout.folder.top+D(9)};
        COLORREF fill=FolderIconPixel(0,(POINT){layout.folder.left+D(3),center.y});
        assert(FolderIconPixel(0,center)==fill&&"The unavailable folder has a clear interior");
        assert(GetRValue(fill)-GetGValue(fill)<40&&"The warning should use a soft tint");
        int right=layout.folder.left+D(1)+D(13);
        POINT edge={right,layout.folder.top+D(7)},lower_edge={right,layout.folder.top+D(10)};
        COLORREF outline=FolderIconPixel(0,edge);
        assert(outline!=fill&&FolderIconPixel(0,lower_edge)==outline&&"The warning keeps a continuous outline");
    }
    g_dark=warning_theme;RecreateBrushes();
    COLORREF folder_tint=FolderIconPixel(0,(POINT){layout.folder.left+D(3),layout.folder.top+D(9)});
    wchar_t tip[MAX_PATH+64];BOOL old_language=g_russian;g_russian=TRUE;
    assert(TaskFolderInfoTip(0,tip,_countof(tip))&&wcsstr(tip,L"Папка недоступна\n")&&wcsstr(tip,path));
    int previous_warnings=warnings;
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,click);SendMessageW(g_list,WM_LBUTTONUP,0,click);
    HWND notice=g_folder_notice.window;
    assert(warnings==previous_warnings&&folder_opens==1&&notice&&IsWindowVisible(notice)&&GetParent(notice)==g_window);
    assert((GetWindowLongPtrW(g_list,GWL_STYLE)&WS_CLIPSIBLINGS)&&"Repainting the task list must leave the overlapping notice visible");
    wchar_t warning_title[96],shown_path[MAX_PATH];
    GetWindowTextW(notice,warning_title,_countof(warning_title));
    GetWindowTextW(GetWindow(notice,GW_CHILD),shown_path,_countof(shown_path));
    assert(!wcscmp(warning_title,L"Папка не найдена")&&!wcscmp(shown_path,path));
    HDC notice_dc=GetDC(notice);
    assert(notice_dc);
    SendMessageW(notice,WM_CTLCOLORSTATIC,(WPARAM)notice_dc,(LPARAM)GetWindow(notice,GW_CHILD));
    assert(GetBkColor(notice_dc)==folder_tint&&"The warning path background must match the folder tint");
    ReleaseDC(notice,notice_dc);
    RECT anchor,notice_bounds,window_client;
    assert(FindTaskFolderNoticeAnchor(index,&anchor)&&GetWindowRect(notice,&notice_bounds));
    MapWindowPoints(NULL,g_window,(POINT*)&notice_bounds,2);GetClientRect(g_window,&window_client);
    assert(notice_bounds.top==anchor.bottom&&notice_bounds.left>=0&&notice_bounds.right<=window_client.right);
    HRGN outline_region=CreateRectRgn(0,0,0,0);
    assert(outline_region&&GetWindowRgn(notice,outline_region)!=ERROR);
    int tip_x=(anchor.left+anchor.right)/2-notice_bounds.left;
    assert(PtInRegion(outline_region,tip_x,D(2))&&!PtInRegion(outline_region,tip_x+D(16),D(2)));
    DeleteObject(outline_region);
    MSG escape={.hwnd=g_list,.message=WM_KEYDOWN,.wParam=VK_ESCAPE};
    assert(HandleTaskFolderNoticeMessage(&escape)&&!g_folder_notice.window);
    OpenTaskFolder(index);assert(g_folder_notice.window);
    assert(MoveFileW(moved,path));
    WaitForFolderNotification();
    FinishTaskFolderProbe(WaitForFolderProbe());
    assert(!g_folder_notice.window&&!g_tasks[index].folder_unavailable&&FolderIconPixels(0,icon_area)==normal);
    assert(TaskFolderInfoTip(0,tip,_countof(tip))&&!wcscmp(tip,L"Открыть папку · Материалы 日本語"));
    folder_fixture_reduce_motion=TRUE;
    assert(RemoveDirectoryW(path));
    WaitForFolderNotification();
    FinishTaskFolderProbe(WaitForFolderProbe());
    assert(g_tasks[index].folder_unavailable&&!g_folder_shake_active);
    folder_fixture_reduce_motion=FALSE;
    folder_fixture_time+=TASK_FOLDER_PROBE_INTERVAL_MS;
    CheckVisibleTaskFolders();assert(g_task_folder_probe_pending);
    TaskFolderProbe *stale=WaitForFolderProbe();
    assert(SaveTaskFolder(g_tasks[index].key,directory)&&!wcscmp(TaskFolderPath(&g_tasks[index]),directory));
    FinishTaskFolderProbe(stale);
    assert(!g_tasks[index].folder_unavailable);
    g_russian=old_language;
    expect_folder_menu=TRUE;UINT previous_command=command;command=IDM_TASK_FOLDER_CLEAR;ShowTaskContextMenu(target);
    command=previous_command;expect_folder_menu=FALSE;
    assert(!TaskFolderPath(&g_tasks[index]));
    reloaded=(TaskItem){.key=g_tasks[index].key};assert(!TaskFolderPath(&reloaded));
    folder_fixture_time=5000;
    assert(SaveTaskFolder(g_tasks[index].key,directory));
    assert(!FindWindowExW(NULL,NULL,L"Tasklet.FolderLinkNotice",NULL));
    assert(NameIndicatorsForRow(0,&layout)&&layout.has_folder);
    icon_area=layout.folder;InflateRect(&icon_area,D(2),D(1));
    DWORD initial=FolderIconPixels(0,icon_area);
    POINT interior={layout.folder.left+D(8),layout.folder.top+D(1)};
    COLORREF before_lift=FolderIconPixel(0,interior),ink,paper;
    PaperIndicatorColors(FALSE,FALSE,FALSE,&ink,&paper);
    folder_fixture_time+=180;
    DWORD combined=FolderIconPixels(0,icon_area);
    assert(before_lift!=FolderIconPixel(0,interior));
    assert(FolderIconPixel(0,interior)==ProgressBlend(paper,ink,0.28)&&"The open folder reveals its interior while lifted");
    folder_fixture_time=5000+TASK_FOLDER_REVEAL_MS;
    DWORD shown=FolderIconPixels(0,icon_area);
    assert(initial==shown&&combined!=shown&&"The folder returns to its resting shape");
    SendMessageW(g_list,WM_TIMER,TASK_FOLDER_REVEAL_TIMER,0);
    assert(!g_folder_reveal.started);
    NameIndicatorLayout settled;assert(NameIndicatorsForRow(0,&settled));
    assert(EqualRect(&layout.folder,&settled.folder)&&EqualRect(&layout.note,&settled.note)&&layout.title_end==settled.title_end);
    source.first=directory;effect=DROPEFFECT_LINK;
    assert(SUCCEEDED(FolderDropEnter(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_LINK);
    assert(SUCCEEDED(FolderDropCommit(drop,&source.object,0,point,&effect))&&effect==DROPEFFECT_LINK);
    assert(g_folder_reveal.started==folder_fixture_time);
    folder_fixture_time+=180;
    assert(FolderIconPixels(0,icon_area)==combined);
    folder_fixture_time+=TASK_FOLDER_REVEAL_MS;
    SendMessageW(g_list,WM_TIMER,TASK_FOLDER_REVEAL_TIMER,0);
    assert(!g_folder_reveal.started&&FolderIconPixels(0,icon_area)==shown);
    assert(SaveTaskFolder(g_tasks[index].key,NULL));
    folder_fixture_reduce_motion=TRUE;
    assert(SaveTaskFolder(g_tasks[index].key,directory)&&!g_folder_reveal.started&&FolderIconPixels(0,icon_area)==shown);
    folder_fixture_reduce_motion=FALSE;
    folder_fixture_time=0;
    ShowWindow(g_window,SW_HIDE);
    assert(SaveTaskFolder(g_tasks[index].key,NULL));
    assert(SUCCEEDED(RevokeDragDrop(g_list)));OleUninitialize();
    free(g_tasks[index].local_note);g_tasks[index].local_note=NULL;g_tasks[index].latest_comment_id=NULL;
}
static void TestCompactFolderActions(void)
{
    int dpi=g_dpi,density=g_density;BOOL dark=g_dark;
    HDC screen=GetDC(g_list),dc=CreateCompatibleDC(screen);
    HBITMAP image=CreateCompatibleBitmap(screen,80,48);HGDIOBJ old=SelectObject(dc,image);
    for(int scale=96;scale<=192;scale+=24)for(int mode=0;mode<2;mode++)for(int theme=0;theme<2;theme++){
        g_dpi=scale;g_density=mode;g_dark=theme;
        UpdateFonts();
        for(int multiple=0;multiple<=1;multiple++){
            RECT rect={0,0,D(multiple?FOLDER_CHOICE_WIDTH:FOLDER_ACTION_WIDTH),
                D(multiple?FOLDER_CHOICE_HEIGHT:FOLDER_ACTION_HEIGHT)};
            COLORREF background=theme?RGB(31,35,39):RGB(246,248,250);
            SetDCBrushColor(dc,background);
            FillRect(dc,&rect,GetStockObject(DC_BRUSH));
            DrawFolderChoice(dc,rect,FALSE,FALSE,multiple,background);
            int r=D(multiple?7:6),x=rect.right-r,y=rect.top+r;
            assert(GetPixel(dc,D(5),D(2))==background&&"No surrounding pill");
            assert(GetPixel(dc,D(4),rect.bottom/2)!=background&&"Folder remains visible");
            assert(GetPixel(dc,x-r-1,y)==background&&"Separate the badge from the outline");
            int pixels=0,sections=0;
            BOOL previous_ink=FALSE;
            for(int j=1;j<2*r-1;j++){
                int before=pixels;
                for(int i=x-r/2;i<x+r/2;i++){
                    /* Exclude the antialiased rim, where the row shows through. */
                    double dx=i+0.5-x,dy=j+0.5-y;
                    if(dx*dx+dy*dy>(r-1)*(r-1))continue;
                    int green=GetGValue(GetPixel(dc,i,j));
                    pixels+=theme?green<150:green>150;
                }
                if(pixels>before&&!previous_ink)sections++;
                previous_ink=pixels>before;
            }
            assert(pixels>=r);
            if(multiple)assert(sections==2&&"The dot must remain distinct from the question mark hook");
            else{
                COLORREF ink=theme?RGB(24,30,36):RGB(255,255,255);
                int arm=D(3)-1;
                assert(GetPixel(dc,x,y-arm)==ink&&GetPixel(dc,x,y+arm)==ink);
                assert(GetPixel(dc,x-arm,y)==ink&&GetPixel(dc,x+arm,y)==ink);
            }
        }
    }
    g_dpi=dpi;g_density=density;g_dark=dark;UpdateFonts();
    SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);ReleaseDC(g_list,screen);
}
static void TestInlineFolderChoice(const wchar_t *root)
{
    TaskItem *task=&g_tasks[TaskIndexAtRow(0)];
    NameIndicatorLayout layout;
    SendMessageW(g_list,WM_MOUSELEAVE,0,0);
    assert(NameIndicatorsForRow(0,&layout)&&!layout.has_folder);
    RECT row;ListView_GetItemRect(g_list,0,&row,LVIR_BOUNDS);
    SendMessageW(g_list,WM_MOUSEMOVE,0,MAKELPARAM(12,(row.top+row.bottom)/2));
    assert(NameIndicatorsForRow(0,&layout)&&layout.has_folder);
    assert(layout.folder.right-layout.folder.left==D(FOLDER_ACTION_WIDTH));
    assert(TaskFolderAtPoint((POINT){layout.folder.left+3,layout.folder.top+3})==TaskIndexAtRow(0));
    assert(TaskFolderAtPoint((POINT){layout.folder.right-D(7),layout.folder.top+D(8)})==TaskIndexAtRow(0));
    SendMessageW(g_list,WM_MOUSELEAVE,0,0);
    FolderDiscoveryItem candidates[2]={{0}};
    for(int i=0;i<2;i++)wcscpy_s(candidates[i].key,80,task->key);
    wcscpy_s(candidates[0].name,MAX_PATH,L"First");wcscpy_s(candidates[1].name,MAX_PATH,L"Second");
    FolderDiscovery scan={.count=2,.level_end={2},.items=candidates,.complete=TRUE};wcscpy_s(scan.root,_countof(scan.root),root);
    wchar_t path[MAX_PATH];assert(JoinDiscoveredFolder(root,L"Second",path,MAX_PATH)&&CreateDirectoryW(path,NULL));
    g_folder_discovery=&scan;task->folder_loaded=FALSE;
    task->latest_comment_id=L"123";task->local_note=DuplicateWide(L"note");
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    assert(NameIndicatorsForRow(0,&layout)&&task->folder_ambiguous&&layout.has_folder);
    assert(layout.folder.right-layout.folder.left>D(20)&&layout.folder.right<layout.comment.left&&layout.comment.right<layout.note.left);
    assert(layout.quick_marks==3&&layout.note.right<layout.favorite.left&&layout.favorite.right==layout.pin.left);
    int original_width=ListView_GetColumnWidth(g_list,2);
    const wchar_t *title_before=task->summary;
    task->summary=L"Video - Catch05Many01, Catch05Many02 - Hit01, Hit04, Hit05, Hit06 - 60 seconds";
    ListView_SetColumnWidth(g_list,2,D(410));
    assert(NameIndicatorsForRow(0,&layout)&&layout.folder.right-layout.folder.left==D(FOLDER_CHOICE_WIDTH));
    task->summary=L"Catch05";
    assert(NameIndicatorsForRow(0,&layout)&&layout.folder.right-layout.folder.left>D(FOLDER_CHOICE_WIDTH));
    task->summary=title_before;
    ListView_SetColumnWidth(g_list,2,D(180));
    assert(NameIndicatorsForRow(0,&layout)&&layout.has_folder&&layout.folder.right-layout.folder.left==D(FOLDER_CHOICE_WIDTH));
    assert(layout.folder.right<layout.comment.left&&layout.comment.right<layout.note.left);
    LPARAM click=MAKELPARAM(layout.folder.right-D(7),layout.folder.top+D(8));
    for(int choice=0;choice<=2;choice+=2){
        expected_choice=choice;
        SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,click);SendMessageW(g_list,WM_LBUTTONUP,0,click);
        assert(expected_choice==-1);
        if(!choice)assert(!task->folder_path&&task->folder_ambiguous);
    }
    assert(!task->folder_ambiguous&&task->folder_path&&!wcscmp(task->folder_path,path));
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    assert(NameIndicatorsForRow(0,&layout)&&layout.has_folder&&layout.quick_marks==3);
    assert(layout.folder.right<layout.comment.left&&layout.comment.right<layout.note.left&&layout.note.right<layout.favorite.left);
    ListView_SetColumnWidth(g_list,2,original_width);
    if(g_task_folder_probe_pending)FinishTaskFolderProbe(WaitForFolderProbe());
    g_folder_discovery=NULL;
    assert(SaveTaskFolder(task->key,NULL));assert(RemoveDirectoryW(path));
    SendMessageW(g_list,WM_MOUSELEAVE,0,0);
    NameIndicatorLayout idle;
    assert(NameIndicatorsForRow(0,&idle)&&!idle.has_folder&&idle.quick_marks==3);
    assert(idle.comment.left==idle.title_end+D(6)&&idle.note.left==idle.comment.right+D(5));
    SendMessageW(g_list,WM_MOUSEMOVE,0,MAKELPARAM(12,(row.top+row.bottom)/2));
    assert(NameIndicatorsForRow(0,&layout)&&layout.has_folder&&layout.folder.left==layout.note.right+D(5));
    assert(layout.folder.right<layout.favorite.left);
    assert(TaskFolderAtPoint((POINT){layout.folder.left+3,layout.folder.top+3})==TaskIndexAtRow(0));
    assert(EqualRect(&idle.comment,&layout.comment)&&EqualRect(&idle.note,&layout.note));
    assert(EqualRect(&idle.favorite,&layout.favorite)&&EqualRect(&idle.pin,&layout.pin));
    SendMessageW(g_list,WM_MOUSELEAVE,0,0);
    ListView_SetItemState(g_list,0,0,LVIS_SELECTED);
    free(task->local_note);task->local_note=NULL;task->latest_comment_id=NULL;
}
static void SwitchAccount(void){wcscpy_s(g_snapshot.identity.account_id,256,L"another-account");RefreshTaskList();}
static void PaintRows(void){
    check_title_font=TRUE;
    RECT client;GetClientRect(g_list,&client);HDC screen=GetDC(g_list),memory=CreateCompatibleDC(screen);
    HGDIOBJ measure_font=SelectObject(screen,g_font);SIZE key_size;
    assert(GetTextExtentPoint32W(screen,L"TEST-2",6,&key_size));SelectObject(screen,measure_font);
    /* Short keys still leave room for the column caption and sort arrow. */
    assert(ListView_GetColumnWidth(g_list,1)==max(D(70),key_size.cx+D(18))&&"The key and its caption must fit without the old bookmark gap");
    HBITMAP bitmap=CreateCompatibleBitmap(screen,client.right,client.bottom);HGDIOBJ old=SelectObject(memory,bitmap);
    for(int row=0;row<2;row++){
        NMLVCUSTOMDRAW draw={0};draw.nmcd.dwDrawStage=CDDS_ITEMPREPAINT;draw.nmcd.dwItemSpec=row;draw.nmcd.hdc=memory;
        assert(DrawListCustom(&draw)==CDRF_SKIPDEFAULT);GdiFlush();
        RECT r;ListView_GetItemRect(g_list,row,&r,LVIR_BOUNDS);int colored=0,ink=0;
        for(int y=max(0,r.top);y<min(client.bottom,r.bottom-1);y++)for(int x=0;x<client.right;x++){
            COLORREF p=GetPixel(memory,x,y);assert(p!=CLR_INVALID);
            if(GetRValue(p)!=GetGValue(p)||GetGValue(p)!=GetBValue(p))colored++;
            if(p!=PanelColor())ink++;
        }
        assert(ink>20);if(row==1)assert(colored==0);else assert(colored>20);
    }
    if(capture_directory[0]&&g_dpi==96&&g_density==1){
        RECT first,last;ListView_GetItemRect(g_list,0,&first,LVIR_BOUNDS);ListView_GetItemRect(g_list,1,&last,LVIR_BOUNDS);
        int height=last.bottom-first.top;BITMAPINFO info={0};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=client.right;info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        DWORD *pixels=NULL;HBITMAP crop=CreateDIBSection(screen,&info,DIB_RGB_COLORS,(void**)&pixels,NULL,0);assert(crop);
        HDC target=CreateCompatibleDC(screen);HGDIOBJ prior=SelectObject(target,crop);assert(BitBlt(target,0,0,client.right,height,memory,0,first.top,SRCCOPY));GdiFlush();
        DWORD bytes=client.right*height*4;BITMAPFILEHEADER header={.bfType=0x4d42,.bfSize=sizeof(header)+sizeof(info.bmiHeader)+bytes,.bfOffBits=sizeof(header)+sizeof(info.bmiHeader)};
        wchar_t path[MAX_PATH];swprintf(path,MAX_PATH,L"%ls\\native-task-dimming-%ls.bmp",capture_directory,g_dark?L"dark":L"light");
        HANDLE file=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL);assert(file!=INVALID_HANDLE_VALUE);DWORD written;
        assert(WriteFile(file,&header,sizeof(header),&written,NULL)&&WriteFile(file,&info.bmiHeader,sizeof(info.bmiHeader),&written,NULL)&&WriteFile(file,pixels,bytes,&written,NULL));CloseHandle(file);
        SelectObject(target,prior);DeleteDC(target);DeleteObject(crop);
    }
    SelectObject(memory,old);DeleteObject(bitmap);DeleteDC(memory);ReleaseDC(g_list,screen);
    check_title_font=FALSE;
}
static void TestDimmedOrder(void){
    TaskItem *original=g_tasks;int original_count=g_task_count;
    TaskItem tasks[]={
        {.key=L"TEST-1",.summary=L"Bravo",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"TEST-2",.summary=L"Alpha",.status=STATUS_HOLD,.assigned_to_me=TRUE},
        {.key=L"TEST-3",.summary=L"Charlie",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"TEST-4",.summary=L"Delta",.status=STATUS_HOLD,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=4;g_sort_column=-1;RefreshTaskList();TaskDimmingToggle(L"TEST-4");
    assert(TaskIndexAtRow(0)==0&&TaskIndexAtRow(1)==2&&TaskIndexAtRow(2)==1&&TaskIndexAtRow(3)==3&&"Dimmed tasks must move below all normal tasks");
    const int columns[]={1,2,STATUS_COLUMN};
    for(int c=0;c<_countof(columns);c++)for(int ascending=0;ascending<2;ascending++){
        g_sort_column=columns[c];g_sort_ascending=ascending;SortTaskList();
        assert(!TaskDimmed(&tasks[TaskIndexAtRow(0)])&&!TaskDimmed(&tasks[TaskIndexAtRow(1)]));
        assert(TaskDimmed(&tasks[TaskIndexAtRow(2)])&&TaskDimmed(&tasks[TaskIndexAtRow(3)]));
        const int expected_ascending[]={0,2,1,3},expected_descending[]={2,0,3,1};
        for(int i=0;i<4;i++)assert(TaskIndexAtRow(i)==(ascending?expected_ascending[i]:expected_descending[i]));
    }
    g_sort_column=-1;SortTaskList();
    TaskDimmingToggle(L"TEST-2");assert(TaskIndexAtRow(0)==0&&TaskIndexAtRow(1)==1&&TaskIndexAtRow(2)==2&&TaskIndexAtRow(3)==3);
    TaskDimmingToggle(L"TEST-4");TaskDimmingToggle(L"TEST-2");
    g_tasks=original;g_task_count=original_count;RefreshTaskList();
}
static void TestKeyLayoutCache(void){
    TaskItem *original=g_tasks;int original_count=g_task_count;
    int count=5000;TaskItem *many=calloc(count,sizeof(*many));wchar_t (*keys)[16]=calloc(count,sizeof(*keys));assert(many&&keys);
    for(int i=0;i<count;i++){swprintf(keys[i],16,L"Q-%04d",i);many[i].key=keys[i];many[i].summary=L"Layout fixture";}
    g_tasks=many;g_task_count=count;count_key_measures=TRUE;key_measures=0;
    for(int i=0;i<8;i++)LayoutControls(D(900),D(600));
    assert(key_measures==count&&"Unchanged task keys must be measured once, not for every layout frame");
    count_key_measures=FALSE;g_tasks=original;g_task_count=original_count;LayoutControls(D(900),D(600));free(keys);free(many);
}
static void TestTaskMarkSelection(void)
{
    TaskItem *original=g_tasks;int count=g_task_count;
    TaskItem tasks[]={
        {.key=L"GROUP-1",.summary=L"In progress",.active=TRUE,.status=STATUS_PROGRESS,.assigned_to_me=TRUE},
        {.key=L"GROUP-2",.summary=L"Regular task",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"GROUP-3",.summary=L"First selected task",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"GROUP-4",.summary=L"Second selected task",.status=STATUS_TODO,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=_countof(tasks);g_sort_column=-1;RefreshTaskList();
    POINT context_point=PointFor(1);ScreenToClient(g_list,&context_point);
    LPARAM context=MAKELPARAM(context_point.x,context_point.y);
    dimmed_expected=FALSE;command=0;
    SendMessageW(g_list,WM_RBUTTONDOWN,MK_RBUTTON,context);SendMessageW(g_list,WM_RBUTTONUP,0,context);
    assert(!ListView_GetSelectedCount(g_list)&&!TaskQuickMarkVisibility(1,&tasks[1]));
    ListView_SetItemState(g_list,2,LVIS_SELECTED,LVIS_SELECTED);
    ListView_SetItemState(g_list,3,LVIS_SELECTED,LVIS_SELECTED);
    SendMessageW(g_list,WM_RBUTTONDOWN,MK_RBUTTON,context);SendMessageW(g_list,WM_RBUTTONUP,0,context);
    assert(!TaskQuickMarkVisibility(1,&tasks[1])&&TaskQuickMarkVisibility(3,&tasks[3])==3);
    assert(ListView_GetSelectedCount(g_list)==2&&TaskQuickMarkVisibility(2,&tasks[2])==3);
    NameIndicatorLayout marks;assert(NameIndicatorsForRow(2,&marks)&&marks.quick_marks==3);
    RECT pin=marks.pin;
    LPARAM point=MAKELPARAM((pin.left+pin.right)/2,(pin.top+pin.bottom)/2);
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,point);SendMessageW(g_list,WM_LBUTTONUP,0,point);
    assert(!ListView_GetSelectedCount(g_list)&&TaskIndexAtRow(0)==0&&TaskIndexAtRow(1)==2&&TaskIndexAtRow(2)==3);
    assert(NativeBookmarksContains(&g_pinned,L"GROUP-3")&&NativeBookmarksContains(&g_pinned,L"GROUP-4"));
    ListView_SetItemState(g_list,1,LVIS_SELECTED,LVIS_SELECTED);
    ListView_SetItemState(g_list,2,LVIS_SELECTED,LVIS_SELECTED);
    ToggleQuickTaskMark(1,TASK_MARK_BOOKMARKS);
    assert(!ListView_GetSelectedCount(g_list)&&NativeBookmarksContains(&g_bookmarks,L"GROUP-3")&&NativeBookmarksContains(&g_bookmarks,L"GROUP-4"));
    ListView_SetItemState(g_list,1,LVIS_SELECTED,LVIS_SELECTED);
    ListView_SetItemState(g_list,2,LVIS_SELECTED,LVIS_SELECTED);
    dimmed_expected=FALSE;command=IDM_TASK_DIM;ShowTaskContextMenu(PointFor(1));
    assert(TaskDimmed(&tasks[2])&&TaskDimmed(&tasks[3])&&TaskIndexAtRow(1)==1);
    RECT area;GetClientRect(g_list,&area);
    LPARAM blank=MAKELPARAM(D(15),area.bottom-D(12));
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,blank);SendMessageW(g_list,WM_LBUTTONUP,0,blank);
    assert(!ListView_GetSelectedCount(g_list));
    SetWindowTextW(g_search,L"GROUP-3");RefreshTaskList();assert(ListView_GetItemCount(g_list)==1);
    expect_reset_menu=TRUE;command=IDM_MARK_RESET_PINNED;
    SendMessageW(g_list,WM_RBUTTONUP,0,blank);expect_reset_menu=FALSE;
    assert(!NativeBookmarksContains(&g_pinned,L"GROUP-3")&&NativeBookmarksContains(&g_pinned,L"GROUP-4"));
    assert(TaskDimmed(&tasks[2])&&NativeBookmarksContains(&g_bookmarks,L"GROUP-3"));
    SetWindowTextW(g_search,L"");g_tasks=original;g_task_count=count;RefreshTaskList();
}
static LPARAM ListDragPoint(int row,int x)
{
    RECT rect;assert(ListView_GetItemRect(g_list,row,&rect,LVIR_BOUNDS));
    return MAKELPARAM(x,(rect.top+rect.bottom)/2);
}
static void TestQuickMarkDrag(void)
{
    TaskItem *original=g_tasks;int count=g_task_count;
    TaskItem tasks[]={
        {.key=L"DRAG-1",.summary=L"First task",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"DRAG-2",.summary=L"Second task",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"DRAG-3",.summary=L"Third task",.status=STATUS_TODO,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=_countof(tasks);g_sort_column=-1;RefreshTaskList();
    RECT title;assert(ListView_GetSubItemRect(g_list,2,2,LVIR_BOUNDS,&title));
    int title_x=title.left+D(12);
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,ListDragPoint(2,title_x));
    SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,ListDragPoint(0,title_x));
    assert(ListView_GetSelectedCount(g_list)==3);
    SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,ListDragPoint(1,title_x));
    SendMessageW(g_list,WM_LBUTTONUP,0,ListDragPoint(1,title_x));
    assert(ListView_GetSelectedCount(g_list)==2&&!(ListView_GetItemState(g_list,0,LVIS_SELECTED)&LVIS_SELECTED));
    assert(!g_task_drag.active&&!g_task_click_pending&&GetCapture()!=g_list);
    ListView_SetItemState(g_list,-1,0,LVIS_SELECTED);
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    for(int pass=0;pass<2;pass++){
        NameIndicatorLayout layout;assert(NameIndicatorsForRow(0,&layout)&&layout.quick_marks&1);
        int x=(layout.favorite.left+layout.favorite.right)/2;
        SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,ListDragPoint(0,x));
        SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,ListDragPoint(2,x));
        assert(NativeBookmarksContains(&g_bookmarks,L"DRAG-2")==(pass!=0)&&"The marks are written only after release");
        assert(QuickMarkDrawValue(1,TASK_MARK_BOOKMARKS,&g_bookmarks,L"DRAG-2")==(pass==0));
        SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,ListDragPoint(1,x));
        SendMessageW(g_list,WM_LBUTTONUP,0,ListDragPoint(1,x));
        for(int i=0;i<3;i++)assert(NativeBookmarksContains(&g_bookmarks,tasks[i].key)==(pass==0));
    }
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    NameIndicatorLayout pin;assert(NameIndicatorsForRow(0,&pin)&&pin.quick_marks&2);
    int x=(pin.pin.left+pin.pin.right)/2;
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,ListDragPoint(0,x));
    SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,ListDragPoint(2,x));
    SendMessageW(g_list,WM_KEYDOWN,VK_ESCAPE,0);
    assert(!g_task_drag.active&&!NativeBookmarksContains(&g_pinned,L"DRAG-2"));
    for(int pass=0;pass<2;pass++){
        assert(NameIndicatorsForRow(0,&pin)&&pin.quick_marks&2);
        x=(pin.pin.left+pin.pin.right)/2;
        SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,ListDragPoint(0,x));
        SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,ListDragPoint(2,x));
        SendMessageW(g_list,WM_LBUTTONUP,0,ListDragPoint(2,x));
        for(int i=0;i<3;i++)assert(NativeBookmarksContains(&g_pinned,tasks[i].key)==(pass==0));
    }
    g_tasks=original;g_task_count=count;RefreshTaskList();
}
static void TestTaskDragAutoScroll(void)
{
    TaskItem *original=g_tasks;int count=g_task_count;
    TaskItem tasks[40]={0};wchar_t keys[_countof(tasks)][16];
    for(int i=0;i<_countof(tasks);i++){
        swprintf(keys[i],16,L"SWEEP-%d",i);
        tasks[i]=(TaskItem){.key=keys[i],.summary=L"Scrollable task",.status=STATUS_TODO,.assigned_to_me=TRUE};
    }
    g_tasks=tasks;g_task_count=_countof(tasks);RefreshTaskList();LayoutControls(D(600),D(230));
    RECT title,area;assert(ListView_GetSubItemRect(g_list,0,2,LVIR_BOUNDS,&title));GetClientRect(g_list,&area);
    int x=title.left+D(10);
    SendMessageW(g_list,WM_LBUTTONDOWN,MK_LBUTTON,ListDragPoint(0,x));
    SendMessageW(g_list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,area.bottom+3));
    UINT before=ListView_GetSelectedCount(g_list);
    for(int i=0;i<5;i++)SendMessageW(g_list,WM_TIMER,TASK_DRAG_SCROLL_TIMER,0);
    assert(ListView_GetTopIndex(g_list)>0&&ListView_GetSelectedCount(g_list)>before);
    SendMessageW(g_list,WM_LBUTTONUP,0,MAKELPARAM(x,area.bottom+3));
    assert(!g_task_drag.active);
    RECT list;GetWindowRect(g_list,&list);MapWindowPoints(NULL,g_window,(POINT*)&list,2);
    WindowProcedure(g_window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(D(110),list.bottom+D(12)));
    assert(!ListView_GetSelectedCount(g_list)&&"A footer click must clear selection even when the list is full");
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    WindowProcedure(g_window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(D(8),D(4)));
    assert(!ListView_GetSelectedCount(g_list)&&"A click above the list must clear selection");
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    WindowProcedure(g_window,WM_NCLBUTTONDOWN,HTCAPTION,0);
    assert(!ListView_GetSelectedCount(g_list)&&nonclient_clicks==1&&"A caption click clears selection and still reaches Windows");
    for(int i=0;i<2;i++){
        HWND target=i?g_timer:g_search;
        ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
        ListView_SetItemState(g_list,1,LVIS_SELECTED,LVIS_SELECTED);
        ListView_SetSelectionMark(g_list,1);
        g_task_click_pending=TRUE;
        MSG escape={.hwnd=target,.message=WM_KEYDOWN,.wParam=VK_ESCAPE};
        assert(HandleTaskSelectionKeyMessage(&escape)&&!ListView_GetSelectedCount(g_list));
        assert(!g_task_click_pending&&ListView_GetSelectionMark(g_list)==-1);
        assert(!HandleTaskSelectionKeyMessage(&escape));
    }
    ListView_SetItemState(g_list,0,LVIS_SELECTED,LVIS_SELECTED);
    MSG edit_escape={.hwnd=g_start_edit,.message=WM_KEYDOWN,.wParam=VK_ESCAPE};
    assert(!HandleTaskSelectionKeyMessage(&edit_escape)&&ListView_GetSelectedCount(g_list)==1);
    g_tasks=original;g_task_count=count;RefreshTaskList();
}
int main(int argc,char **argv){
    BOOL font_only=argc==2&&!strcmp(argv[1],"--font-only");
    if(argc==2&&!font_only)assert(MultiByteToWideChar(CP_UTF8,0,argv[1],-1,capture_directory,MAX_PATH));
    g_instance=GetModuleHandleW(NULL);g_dpi=96;g_density=1;g_jira_busy=TRUE;g_tab=1;
    INITCOMMONCONTROLSEX cc={sizeof(cc),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};assert(InitCommonControlsEx(&cc));
    wchar_t temp[MAX_PATH],folder[MAX_PATH];GetTempPathW(MAX_PATH,temp);GetTempFileNameW(temp,L"dim",0,folder);DeleteFileW(folder);assert(CreateDirectoryW(folder,NULL));
    swprintf(g_settings_path,_countof(g_settings_path),L"%ls\\settings.ini",folder);
    wcscpy_s(g_snapshot.server,_countof(g_snapshot.server),L"https://jira.example.test");
    wcscpy_s(g_snapshot.identity.account_id,256,L"dimming-fixture");
    g_window=CreateWindowW(L"STATIC",L"Dimming fixture",WS_OVERLAPPEDWINDOW,30000,30000,900,600,NULL,NULL,g_instance,NULL);assert(g_window);
    RecreateBrushes();UpdateFonts();CreateControls();LayoutControls(900,600);
    TaskItem tasks[]={
        {.key=L"TEST-1",.summary=L"First task",.status=STATUS_TODO,.assigned_to_me=TRUE},
        {.key=L"TEST-2",.summary=L"Long-running task",.status=STATUS_HOLD,.assigned_to_me=TRUE}
    };
    g_tasks=tasks;g_task_count=2;g_status_count=STATUS_COUNT;g_sort_column=-1;RefreshTaskList();
    expect_folder_menu=TRUE;ShowTaskContextMenu(PointFor(0));expect_folder_menu=FALSE;
    TestTaskFolder(folder);
    TestCompactFolderActions();
    TestInlineFolderChoice(folder);
    assert(!(GetWindowLongPtrW(g_list,GWL_STYLE)&LVS_SINGLESEL)&&"Task rows must support native Ctrl and Shift selection");
    wcscpy_s(g_status_names[STATUS_TODO],128,L"To Do");wcscpy_s(g_status_names[STATUS_HOLD],128,L"On Hold");
    assert(TaskStatusDisplayText(&tasks[1])[0]);
    ListView_SetItemState(g_list,0,LVIS_FOCUSED|LVIS_SELECTED,LVIS_FOCUSED|LVIS_SELECTED);
    ShowTaskContextMenu(PointFor(1));
    assert(TaskIndexAtRow(0)==0&&TaskIndexAtRow(1)==1);
    assert(TaskDimmed(&tasks[1])&&!TaskDimmed(&tasks[0])&&!tasks[1].active&&tasks[1].status==STATUS_HOLD);
    if(!font_only)TestDimmedOrder();
    TestKeyLayoutCache();
    NativeBookmarks reloaded={0};assert(NativeTaskMarksLoad(&reloaded,g_settings_path,g_snapshot.server,g_snapshot.identity.account_id,TASK_MARK_DIMMED));
    assert(NativeBookmarksCount(&reloaded)==1&&NativeBookmarksContains(&reloaded,L"TEST-2"));NativeBookmarksFree(&reloaded);
    assert(NativeBookmarksBegin(&g_bookmarks)&&NativeBookmarksSet(&g_bookmarks,L"TEST-1",TRUE)&&NativeBookmarksCommit(&g_bookmarks,g_settings_path,g_snapshot.server,g_snapshot.identity.account_id));
    g_bookmarks.showing=FALSE;assert(!NativeBookmarksContains(&g_bookmarks,L"TEST-2")&&TaskDimmed(&tasks[1]));
    dimmed_expected=TRUE;command=0;g_russian=TRUE;ShowTaskContextMenu(PointFor(1));g_russian=FALSE;ShowTaskContextMenu(PointFor(1));
    SetWindowTextW(g_search,L"Long");RefreshTaskList();assert(ListView_GetItemCount(g_list)==1&&TaskIndexAtRow(0)==1&&TaskDimmed(&tasks[1]));
    SetWindowTextW(g_search,L"");RefreshTaskList();
    wchar_t pattern[MAX_PATH],file[MAX_PATH];WIN32_FIND_DATAW found;swprintf(pattern,MAX_PATH,L"%ls\\dimmed-*.dat",folder);
    HANDLE search=FindFirstFileW(pattern,&found);assert(search!=INVALID_HANDLE_VALUE);FindClose(search);swprintf(file,MAX_PATH,L"%ls\\%ls",folder,found.cFileName);
    HANDLE locked=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);assert(locked!=INVALID_HANDLE_VALUE);
    command=2355;ShowTaskContextMenu(PointFor(1));assert(warnings==1&&TaskDimmed(&tasks[1]));CloseHandle(locked);
    command=0;during_menu=SwitchAccount;ShowTaskContextMenu(PointFor(1));assert(!TaskDimmed(&tasks[1]));during_menu=NULL;
    wcscpy_s(g_snapshot.identity.account_id,256,L"dimming-fixture");RefreshTaskList();assert(TaskDimmed(&tasks[1]));
    /* A nested identity change must not toggle the new account after menu exit. */
    command=2355;during_menu=SwitchAccount;ShowTaskContextMenu(PointFor(1));during_menu=NULL;assert(!TaskDimmed(&tasks[1]));
    wcscpy_s(g_snapshot.identity.account_id,256,L"dimming-fixture");RefreshTaskList();assert(TaskDimmed(&tasks[1]));
    for(int dpi=96;dpi<=192;dpi+=48)for(int dark=0;dark<2;dark++)for(int density=0;density<2;density++){
        g_dpi=dpi;g_dark=dark;g_density=density;RecreateBrushes();UpdateFonts();LayoutControls(D(900),D(600));RefreshTaskList();PaintRows();
    }
    TestTaskMarkSelection();
    TestQuickMarkDrag();
    TestTaskDragAutoScroll();
    dimmed_expected=TRUE;command=2355;ShowTaskContextMenu(PointFor(1));assert(!TaskDimmed(&tasks[1]));
    dimmed_expected=FALSE;ShowTaskContextMenu(PointFor(1));assert(TaskDimmed(&tasks[1]));
    tasks[1].active=TRUE;tasks[1].status=STATUS_PROGRESS;RefreshTaskList();assert(!TaskDimmed(&tasks[1]));
    tasks[1].active=FALSE;tasks[1].status=STATUS_HOLD;RefreshTaskList();assert(!TaskDimmed(&tasks[1]));
    assert(NativeTaskMarksLoad(&reloaded,g_settings_path,g_snapshot.server,g_snapshot.identity.account_id,TASK_MARK_DIMMED)&&!NativeBookmarksContains(&reloaded,L"TEST-2"));NativeBookmarksFree(&reloaded);
    dimmed_expected=FALSE;ShowTaskContextMenu(PointFor(1));assert(TaskDimmed(&tasks[1]));
    JiraItem item={.key=L"TEST-2",.status_id=L"active",.status_name=L"In Progress",.category=L"indeterminate",.assigned_to_me=TRUE};JiraSnapshot patch={0};
    patch=g_snapshot;patch.items=&item;patch.count=1;assert(InstallIssueStatuses(&patch,L"TEST-2"));assert(!TaskDimmed(&g_tasks[TaskByKey(L"TEST-2")]));
    assert(NativeBookmarksContains(&g_bookmarks,L"TEST-1"));NativeBookmarksFree(&g_dimmed);NativeBookmarksFree(&g_bookmarks);NativeBookmarksFree(&g_pinned);
    g_tasks=NULL;g_task_count=0;DestroyWindow(g_window);
    swprintf(pattern,MAX_PATH,L"%ls\\*",folder);search=FindFirstFileW(pattern,&found);
    if(search!=INVALID_HANDLE_VALUE){do{if(!(found.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)){swprintf(file,MAX_PATH,L"%ls\\%ls",folder,found.cFileName);assert(DeleteFileW(file));}}while(FindNextFileW(search,&found));FindClose(search);}assert(RemoveDirectoryW(folder));
    printf("Task dimming passed\n");return 0;
}
