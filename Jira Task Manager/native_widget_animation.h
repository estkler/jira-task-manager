/* A release frame is submitted as a single layer so Windows cannot display a
   resized background before the timer, buttons or feed are ready. */
typedef struct WidgetAnimationBitmap {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    DWORD *pixels;
    int width,height;
} WidgetAnimationBitmap;

static struct {
    HWND window;
    WidgetAnimationBitmap source,frame;
} g_widget_animation;

static void FreeWidgetAnimationBitmap(WidgetAnimationBitmap *buffer)
{
    if(buffer->previous)SelectObject(buffer->dc,buffer->previous);
    if(buffer->bitmap)DeleteObject(buffer->bitmap);
    if(buffer->dc)DeleteDC(buffer->dc);
    *buffer=(WidgetAnimationBitmap){0};
}

static BOOL CreateWidgetAnimationBitmap(WidgetAnimationBitmap *buffer,int width,int height)
{
    buffer->dc=CreateCompatibleDC(NULL);
    if(!buffer->dc)return FALSE;
    BITMAPINFO info={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=width,
        .biHeight=-height,.biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    buffer->bitmap=CreateDIBSection(buffer->dc,&info,DIB_RGB_COLORS,(void**)&buffer->pixels,NULL,0);
    if(!buffer->bitmap)return FALSE;
    buffer->previous=SelectObject(buffer->dc,buffer->bitmap);
    buffer->width=width;
    buffer->height=height;
    return buffer->previous!=NULL;
}

static void EndWidgetAnimation(void)
{
    if(g_widget_animation.window)DestroyWindow(g_widget_animation.window);
    g_widget_animation.window=NULL;
    FreeWidgetAnimationBitmap(&g_widget_animation.source);
    FreeWidgetAnimationBitmap(&g_widget_animation.frame);
}

static LRESULT CALLBACK WidgetAnimationProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    if(message==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(message==WM_LBUTTONDOWN||message==WM_RBUTTONDOWN||message==WM_MOUSEWHEEL){
        HWND widget=g_desktop_widget;
        POINT pointer;
        if(!widget||!GetCursorPos(&pointer))return 0;
        CompleteWidgetMotion(widget);
        ScreenToClient(widget,&pointer);
        HWND target=widget,child;
        while((child=ChildWindowFromPointEx(target,pointer,CWP_SKIPINVISIBLE|CWP_SKIPDISABLED))&&child!=target){
            MapWindowPoints(target,child,&pointer,1);
            target=child;
        }
        if(target!=widget)SendMessageW(target,message,wp,message==WM_MOUSEWHEEL?lp:MAKELPARAM(pointer.x,pointer.y));
        return 0;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static BOOL BeginWidgetAnimation(HWND widget,int stretch)
{
    RECT bounds;
    GetClientRect(widget,&bounds);
    WidgetAnimationBitmap *source=&g_widget_animation.source;
    WidgetAnimationBitmap *target=&g_widget_animation.frame;
    if(bounds.right<=0||bounds.bottom<=0||
        !CreateWidgetAnimationBitmap(source,bounds.right,bounds.bottom)||
        !CreateWidgetAnimationBitmap(target,bounds.right+stretch,bounds.bottom+stretch))return FALSE;

    SetStretchBltMode(target->dc,HALFTONE);
    SetBrushOrgEx(target->dc,0,0,NULL);
    LayoutDesktopWidget(widget);
    WidgetFill(source->dc,bounds,WidgetBackground());
    PaintWidgetFeedHeader(source->dc,bounds);
    PaintWidgetResizeGrip(source->dc,bounds);
    for(HWND child=GetWindow(widget,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){
        if(!(GetWindowLongPtrW(child,GWL_STYLE)&WS_VISIBLE))continue;
        RECT area;
        GetWindowRect(child,&area);
        MapWindowPoints(NULL,widget,(POINT*)&area,2);
        int saved=SaveDC(source->dc);
        if(!saved)continue;
        RECT local={0,0,area.right-area.left,area.bottom-area.top};
        SetViewportOrgEx(source->dc,area.left,area.top,NULL);
        IntersectClipRect(source->dc,0,0,local.right,local.bottom);
        int control=GetDlgCtrlID(child);
        if(control==WIDGET_EDIT||control==WIDGET_FEED)
            SendMessageW(child,WM_PRINT,(WPARAM)source->dc,PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND|PRF_CHILDREN);
        else{
            DRAWITEMSTRUCT draw={.CtlID=control,.hwndItem=child,.hDC=source->dc,.rcItem=local};
            PaintWidgetButton(&draw);
        }
        RestoreDC(source->dc,saved);
    }

    WNDCLASSW cls={.lpfnWndProc=WidgetAnimationProcedure,.hInstance=g_instance,
        .hCursor=LoadCursorW(NULL,IDC_HAND),.lpszClassName=L"Tasklet.WidgetAnimation"};
    RegisterClassW(&cls);
    g_widget_animation.window=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        cls.lpszClassName,L"",WS_POPUP,0,0,0,0,NULL,NULL,g_instance,NULL);
    return g_widget_animation.window!=NULL;
}

static void MaskWidgetSystemCorners(WidgetAnimationBitmap *target,SIZE size)
{
    const COLORREF border=WidgetBorder();
    const DWORD solid_border=0xFF000000|((DWORD)GetRValue(border)<<16)|
        ((DWORD)GetGValue(border)<<8)|GetBValue(border);
    /* The live window asks DWM for small corners. Use the same fixed radius in
       the layered snapshots, which DWM cannot round on our behalf. */
    const int radius=WidgetScale(WIDGET_SYSTEM_CORNER_RADIUS);
    for(int y=0;y<size.cy;y++){
        DWORD *row=target->pixels+(size_t)y*target->width;
        int inset_y=min(y,size.cy-1-y);
        for(int x=0;x<size.cx;x++){
            int inset_x=min(x,size.cx-1-x);
            if(inset_x>=radius||inset_y>=radius){
                row[x]=(inset_x&&inset_y)?row[x]|0xFF000000:solid_border;
                continue;
            }
            double dx=radius-inset_x-0.5,dy=radius-inset_y-0.5;
            double boundary=radius+0.5-sqrt(dx*dx+dy*dy);
            DWORD outer=(DWORD)lround(255*max(0.0,min(1.0,boundary)));
            DWORD inner=(DWORD)lround(255*max(0.0,min(1.0,boundary-1.0)));
            DWORD rim=outer-inner,pixel=row[x];
            DWORD blue=((pixel&255)*inner+GetBValue(border)*rim+127)/255;
            DWORD green=(((pixel>>8)&255)*inner+GetGValue(border)*rim+127)/255;
            DWORD red=(((pixel>>16)&255)*inner+GetRValue(border)*rim+127)/255;
            row[x]=(outer<<24)|(red<<16)|(green<<8)|blue;
        }
    }
}

static BOOL MaskWidgetLegacyCorners(WidgetAnimationBitmap *target,SIZE size)
{
    int corner=WidgetScale(WIDGET_CORNER_DIAMETER);
    HRGN shape=WidgetRegion(size.cx,size.cy,corner);
    if(!shape)return FALSE;
    HBRUSH border=CreateSolidBrush(WidgetBorder());
    FrameRgn(target->dc,shape,border,1,1);
    DeleteObject(border);
    GdiFlush();
    for(int y=0;y<size.cy;y++){
        int left=0,right=size.cx;
        if(y<corner||y>=size.cy-corner){
            while(left<right&&!PtInRegion(shape,left,y))left++;
            while(right>left&&!PtInRegion(shape,right-1,y))right--;
        }
        DWORD *row=target->pixels+(size_t)y*target->width;
        for(int x=0;x<left;x++)row[x]=0;
        for(int x=left;x<right;x++)row[x]|=0xFF000000;
        for(int x=right;x<size.cx;x++)row[x]=0;
    }
    DeleteObject(shape);
    return TRUE;
}

static BOOL PresentWidgetAnimationFrame(HWND widget,RECT frame,int stretch)
{
    BOOL first=!g_widget_animation.window;
    if(first&&!BeginWidgetAnimation(widget,stretch))return FALSE;
    WidgetAnimationBitmap *source=&g_widget_animation.source,*target=&g_widget_animation.frame;
    SIZE size={frame.right-frame.left,frame.bottom-frame.top};
    if(size.cx<=0||size.cy<=0||size.cx>target->width||size.cy>target->height)return FALSE;
    if(!StretchBlt(target->dc,0,0,size.cx,size.cy,source->dc,0,0,source->width,source->height,SRCCOPY))return FALSE;
    if(g_widget_system_corners){
        GdiFlush();
        MaskWidgetSystemCorners(target,size);
    }else if(!MaskWidgetLegacyCorners(target,size))return FALSE;
    POINT position={frame.left,frame.top},origin={0};
    BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    HWND layer=g_widget_animation.window;
    if(!UpdateLayeredWindow(layer,NULL,&position,&size,target->dc,&origin,0,&blend,ULW_ALPHA))return FALSE;
    if(first){
        if(!SetWindowPos(layer,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW))return FALSE;
        KillTimer(widget,WIDGET_FADE_TIMER);
        g_widget_fade_started=0;
        return SetLayeredWindowAttributes(widget,0,0,LWA_ALPHA);
    }
    return TRUE;
}
