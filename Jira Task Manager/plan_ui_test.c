#define main LegacyPlanInputUnused
#include "timer_row_input_test.c"
#undef main

static void click_plan(int id){SendDlgItemMessageW(g_plan_window,id,BM_CLICK,0,0);}
static unsigned painted_controls;
static LRESULT CALLBACK observe_plan_paint(HWND window,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    if(msg==WM_PAINT){
        /* Offscreen controls can have an empty display DC. Inspect their
           pending update region before BeginPaint clips it to the monitor. */
        RECT client;GetClientRect(window,&client);
        HRGN pending=CreateRectRgn(0,0,0,0),missing=CreateRectRgnIndirect(&client);
        GetUpdateRgn(window,pending,FALSE);
        if(CombineRgn(missing,missing,pending,RGN_DIFF)==NULLREGION)painted_controls|=(unsigned)data;
        DeleteObject(missing);DeleteObject(pending);
    }
    return DefSubclassProc(window,msg,wp,lp);
}
static void check_plan_resize(HWND window)
{
    int widths[]={1148,1154,1348,740,745,1150};
    int dpi=GetDpiForWindow(window),selection=PlanSelection()->task;
    HWND controls[]={g_plan.list,GetDlgItem(window,PLAN_ALL),GetDlgItem(window,PLAN_TWO),GetDlgItem(window,PLAN_FOUR)};
    for(int k=0;k<_countof(controls);k++)assert(SetWindowSubclass(controls[k],observe_plan_paint,8,1u<<k));
    for(int i=0;i<_countof(widths);i++){
        painted_controls=0;
        SetWindowPos(window,NULL,0,0,MulDiv(widths[i],dpi,96),MulDiv(480,dpi,96),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        /* Flush only pending paint. Invalidating here would mask stale pixels. */
        RedrawWindow(window,NULL,NULL,RDW_UPDATENOW|RDW_ALLCHILDREN);
        assert(painted_controls==15&&"Repaint the entire list and all three scale buttons");
        assert(PlanSelection()->task==selection);
    }
    for(int k=0;k<_countof(controls);k++)RemoveWindowSubclass(controls[k],observe_plan_paint,8);
}
int main(void)
{
    g_instance=GetModuleHandleW(NULL);g_dpi=96;g_density=1;g_russian=TRUE;
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_WIN95_CLASSES};InitCommonControlsEx(&common);
    wchar_t dir[MAX_PATH];GetTempPathW(MAX_PATH,dir);GetTempFileNameW(dir,L"pln",0,g_settings_path);
    WNDCLASSW cls={.lpfnWndProc=InputProcedure,.hInstance=g_instance,.lpszClassName=L"PlanMainFixture"};RegisterClassW(&cls);
    g_window=CreateWindowW(cls.lpszClassName,L"",WS_POPUP,30000,30000,740,550,NULL,NULL,g_instance,NULL);assert(g_window);
    TaskItem tasks[]={
        {.key=L"TEST-4",.summary=L"Concepts",.assigned_to_me=TRUE},
        {.key=L"TEST-3",.summary=L"Winter campaign",.assigned_to_me=TRUE,.plan={L"2026-10-28",L"2026-10-30"},.active=TRUE,.status=1},
        {.key=L"TEST-2",.summary=L"Earlier work",.assigned_to_me=TRUE,.plan={L"2026-09-27",L"2026-10-03"}},
        {.key=L"TEST-1",.summary=L"Outgoing only",.reported_by_me=TRUE},
        {.key=L"TEST-5",.summary=L"Completed",.assigned_to_me=TRUE,.status=2},
        {.key=L"TEST-6",.summary=L"Animation",.assigned_to_me=TRUE,.reported_by_me=TRUE,.plan={L"2026-10-31",L"2026-11-04"}}
    };
    g_tasks=tasks;g_task_count=_countof(tasks);g_status_count=3;g_status_categories[1]=1;g_status_categories[2]=2;
    wcscpy(g_status_names[0],L"To Do");wcscpy(g_status_names[1],L"In Progress");wcscpy(g_status_names[2],L"Done");
    g_snapshot.periods=&tasks[0].plan;g_jira_stale=FALSE;g_reported_scope=TRUE;
    assert(PlanIso(L"2028-03-01")-PlanIso(L"2028-02-28")==2&&!PlanIso(L"2026-02-29"));
    assert(PlanMonday(PlanIso(L"2026-10-29"))==PlanIso(L"2026-10-26"));
    cls.lpszClassName=L"Tasklet.PersonalPlan";cls.lpfnWndProc=PlanProc;RegisterClassW(&cls);
    HWND window=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,30000,30000,1150,480,NULL,NULL,g_instance,NULL);
    assert(window&&g_plan_window==window&&g_plan.count==4&&g_plan.overview);
    assert(!g_plan.unavailable&&!PlanNoticeHeight());
    tasks[0].plan.unavailable=TRUE;RefreshPlan();
    assert(g_plan.unavailable==1&&PlanNoticeHeight()>0&&PlanDatesUnavailable(g_plan.rows));
    RECT plan_rect;GetWindowRect(g_plan.list,&plan_rect);
    MapWindowPoints(NULL,window,(POINT*)&plan_rect,2);
    assert(plan_rect.top==PlanScale(92)+PlanNoticeHeight());
    g_snapshot.periods=NULL;RefreshPlan();assert(g_plan.unavailable==4);
    g_snapshot.periods=&tasks[0].plan;tasks[0].plan.unavailable=FALSE;RefreshPlan();assert(!PlanNoticeHeight());
    assert(g_plan.rows[0].task==0&&g_plan.rows[2].task==2&&PlanSelection()->task==1);
    assert(g_plan.span_count==2&&PlanFolded(PlanScale(500)));
    int wide=PlanScale(1500),short_width=PlanNameWidth(wide);
    assert(short_width>=g_plan.period_width+PlanScale(8)&&short_width<PlanScale(200));
    const wchar_t *summary=tasks[1].summary;
    tasks[1].summary=L"Video - Winter campaign iterations";RefreshPlan();
    assert(PlanNameWidth(wide)>short_width&&PlanNameWidth(wide)==g_plan.title_width+PlanScale(10));
    assert(PlanNameWidth(PlanScale(720))<=PlanScale(720)*26/100);
    tasks[1].summary=L"A very long campaign title that must leave the timeline usable even on a wide display";
    RefreshPlan();assert(PlanNameWidth(wide)==PlanScale(330));
    tasks[1].summary=summary;RefreshPlan();assert(PlanNameWidth(wide)==short_width);
    g_sort_column=1;g_sort_ascending=FALSE;SortTaskList();
    assert(g_plan.rows[0].task==5&&g_plan.rows[3].task==2&&PlanSelection()->task==1);
    wchar_t pins[][BOOKMARK_KEY_CHARS]={L"TEST-2"},dim[][BOOKMARK_KEY_CHARS]={L"TEST-6"};
    g_pin_ready=g_dimmed_ready=TRUE;
    g_pinned.saved=(BookmarkKeySet){pins,1,1};g_dimmed.saved=(BookmarkKeySet){dim,1,1};
    SortTaskList();
    assert(g_plan.rows[0].task==1&&g_plan.rows[1].task==2&&g_plan.rows[3].task==5&&PlanSelection()->task==1);
    g_pin_ready=g_dimmed_ready=FALSE;
    g_pinned.saved=g_dimmed.saved=(BookmarkKeySet){0};
    g_sort_column=-1;g_sort_ascending=TRUE;SortTaskList();
    assert(g_plan.first==PlanIso(L"2026-09-21")&&g_plan.days==49);
    for(int i=0;i<g_plan.count;i++)assert(!PlanOutside(&g_plan.rows[i]));
    assert(!(GetWindowLongW(GetDlgItem(window,PLAN_BACK),GWL_STYLE)&WS_VISIBLE));
    click_plan(PLAN_TWO);assert(!g_plan.overview&&g_plan.days==14);
    assert(PlanNameWidth(wide)==g_plan.title_width+PlanScale(10));
    assert(g_plan.first==PlanIso(L"2026-10-26"));
    click_plan(PLAN_FORWARD);assert(g_plan.first==PlanIso(L"2026-11-02"));
    click_plan(PLAN_FOUR);assert(g_plan.days==28&&g_plan.first==PlanIso(L"2026-11-02"));
    click_plan(PLAN_TODAY);assert(g_plan.first==PlanIso(L"2026-10-26"));
    click_plan(PLAN_BACK);assert(g_plan.first==PlanIso(L"2026-10-19"));
    SendMessageW(g_plan.list,LB_SETCURSEL,2,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(PLAN_ROWS,LBN_SELCHANGE),0);
    assert(g_plan.first==PlanIso(L"2026-10-19")&&PlanOutside(PlanSelection()));
    RECT row;SendMessageW(g_plan.list,LB_GETITEMRECT,2,(LPARAM)&row);
    int w=row.right-row.left,y=(row.top+row.bottom)/2;
    SendMessageW(g_plan.list,WM_LBUTTONDOWN,0,MAKELPARAM(PlanScale(130),y));
    assert(g_plan.first==PlanIso(L"2026-10-19"));
    int jump=PlanScale(96)+PlanNameWidth(w)+PlanScale(116)+2*PlanDateWidth(w)+PlanScale(40);
    SendMessageW(g_plan.list,WM_LBUTTONDOWN,0,MAKELPARAM(jump,y));
    assert(g_plan.first==PlanIso(L"2026-09-21"));
    click_plan(PLAN_ALL);assert(g_plan.overview&&g_plan.days==49);
    click_plan(PLAN_TWO);assert(g_plan.days==14&&g_plan.first==PlanIso(L"2026-10-26"));
    for(int i=0;i<2;i++){
        g_dark=i;g_russian=!i;g_density=!i;RefreshPlan();click_plan(PLAN_TODAY);
        int dpi=GetDpiForWindow(window);
        SetWindowPos(window,NULL,0,0,MulDiv(i?740:1150,dpi,96),MulDiv(480,dpi,96),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        ShowWindow(window,SW_SHOWNOACTIVATE);UpdateWindow(window);
        assert(PlanSelection()->task==2);
        wchar_t label[64];GetWindowTextW(window,label,64);assert(wcsstr(label,i?L"My plan":L"Мой план"));
        RECT r;GetClientRect(g_plan.list,&r);r.bottom=PlanScale(40);
        HDC dc=CreateCompatibleDC(NULL);HDC screen=GetDC(NULL);HBITMAP image=CreateCompatibleBitmap(screen,r.right,r.bottom);
        HGDIOBJ old=SelectObject(dc,image);DrawPlanRow(dc,r,g_plan.rows+1,FALSE);
        int blue=0;for(int x=r.right/2;x<r.right;x++)if(GetPixel(dc,x,r.bottom/2)==AccentColor())blue++;
        assert(blue>=PlanScale(12)&&"Active task must have a visible duration bar");
        SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);ReleaseDC(NULL,screen);
        LayoutFooterControls(D(i?480:740),D(520));
        RECT timer,link,stamp,refresh;
        GetWindowRect(g_timer,&timer);GetWindowRect(g_plan_button,&link);
        GetWindowRect(g_updated,&stamp);GetWindowRect(g_refresh,&refresh);
        assert(timer.right==link.left&&link.right<stamp.left&&stamp.right<refresh.left);
        assert(link.right-link.left>D(32)&&"Show the plan label at normal widths");
    }
    click_plan(PLAN_ALL);
    tasks[0].plan=(JiraPlanPeriod){L"2026-12-25",L"2026-12-25"};RefreshPlan();
    assert(g_plan.days==98&&!PlanOutside(&g_plan.rows[0]));
    assert(g_plan.span_count==3&&g_plan.spans[2].last==PlanIso(L"2026-12-26"));
    check_plan_resize(window);
    g_dark=FALSE;g_density=1;RefreshPlan();click_plan(PLAN_FOUR);
    check_plan_resize(window);
    click_plan(PLAN_ALL);
    int width=PlanScale(560);
    assert(PlanFolded(width)&&!PlanFolded(PlanScale(90)));
    assert(PlanSpanX(width,0,g_plan.spans[0].first)==0&&PlanSpanX(width,2,g_plan.spans[2].last+1)==width);
    assert(PlanSpanX(width,1,g_plan.spans[1].first)-PlanSpanX(width,0,g_plan.spans[0].last+1)==PlanGap());
    assert(PlanSpanX(width,1,PlanIso(L"2026-10-31"))-PlanSpanX(width,1,PlanIso(L"2026-10-28"))>=PlanScale(55));
    for(int i=0;i<g_plan.count;i++)assert(g_plan.rows[i].start>=g_plan.first&&g_plan.rows[i].end<g_plan.first+g_plan.days);
    tasks[0].plan=(JiraPlanPeriod){L"2026-09-28",L"2026-12-25"};RefreshPlan();
    assert(g_plan.span_count==1&&!PlanFolded(width));
    g_snapshot.periods=NULL;g_tasks=NULL;g_task_count=0;RefreshPlan();
    assert(!g_plan.count&&!IsWindowVisible(g_plan.list)&&!PlanSelection());
    DestroyWindow(window);assert(!g_plan_window);DestroyWindow(g_window);DeleteFileW(g_settings_path);
    puts("Personal plan: scope, dates, selection, navigation, dark/light, compact/wide and sign-out passed");
}
