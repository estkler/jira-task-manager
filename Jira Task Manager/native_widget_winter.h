#include <math.h>

/* Premultiplied resource atlas: the background includes the snowy ribbon.
   Keep the illustrations in separate rectangles so the clock never moves. */
enum { WIDGET_WINTER_RESOURCE=505, WIDGET_WINTER_WIDTH=720, WIDGET_WINTER_HEIGHT=164,
    WIDGET_NIGHT_RESOURCE=506,WIDGET_NIGHT_WIDTH=864,WIDGET_NIGHT_HEIGHT=82,
    WIDGET_RIBBON_GLOW_WIDTH=48,WIDGET_RIBBON_GLOW_HEIGHT=16 };
typedef struct WidgetWinterImage {HBITMAP bitmap;BOOL attempted;} WidgetWinterImage;
static WidgetWinterImage g_widget_winter_atlas,g_widget_night_art;
static HBITMAP g_widget_ribbon_glow;
static const RECT winter_branch={0,88,228,164},winter_fruit={230,88,330,160};
static const RECT winter_berries={332,88,392,155},winter_leaf={395,88,477,138};
static const RECT winter_red={480,88,510,132},winter_gold={512,88,538,126};

static HBITMAP LoadWidgetWinterImage(WidgetWinterImage *image,UINT resource,UINT expected_width,UINT expected_height)
{
    if(!image->attempted){
        image->attempted=TRUE;
        UINT width,height;
        HBITMAP bitmap=DecodePngResource(resource,expected_width,expected_height,&width,&height);
        if(bitmap&&width==expected_width&&height==expected_height)image->bitmap=bitmap;
        else if(bitmap)DeleteObject(bitmap);
    }
    return image->bitmap;
}

static void FreeWidgetWinterAtlas(void)
{
    if(g_widget_winter_atlas.bitmap)DeleteObject(g_widget_winter_atlas.bitmap);
    if(g_widget_night_art.bitmap)DeleteObject(g_widget_night_art.bitmap);
    if(g_widget_ribbon_glow)DeleteObject(g_widget_ribbon_glow);
    g_widget_winter_atlas=(WidgetWinterImage){0};
    g_widget_night_art=(WidgetWinterImage){0};
    g_widget_ribbon_glow=NULL;
}

static double WidgetWinterSwing(ULONGLONG elapsed,int period,int phase)
{
    if(!g_widget_winter_started)return 0.0;
    return sin(((elapsed+(ULONGLONG)phase)%(ULONGLONG)period)*(6.283185307179586/period));
}

static void RotateWidgetArtwork(HDC dc,double degrees,int pivot_x,int pivot_y)
{
    if(!degrees||!SetGraphicsMode(dc,GM_ADVANCED))return;
    double radians=degrees*(3.141592653589793/180.0);
    FLOAT c=(FLOAT)cos(radians),s=(FLOAT)sin(radians);
    XFORM rotation={c,s,-s,c,pivot_x-c*pivot_x+s*pivot_y,pivot_y-s*pivot_x-c*pivot_y};
    ModifyWorldTransform(dc,&rotation,MWT_LEFTMULTIPLY);
}

static void DrawWidgetWinterSprite(HDC dc,HDC atlas,const RECT *sprite,int x,int y,int width,
    double angle,int pivot_x,int pivot_y,BYTE opacity)
{
    if(width<=0)return;
    int source_width=sprite->right-sprite->left,source_height=sprite->bottom-sprite->top;
    int height=max(1,MulDiv(width,source_height,source_width));
    int saved=SaveDC(dc);
    if(saved)RotateWidgetArtwork(dc,angle,pivot_x,pivot_y);
    BLENDFUNCTION blend={AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
    GdiAlphaBlend(dc,x,y,width,height,atlas,sprite->left,sprite->top,source_width,source_height,blend);
    if(saved)RestoreDC(dc,saved);
}

static void PaintWidgetWinterStillLife(HDC dc,HDC atlas,RECT wing,ULONGLONG elapsed,BYTE opacity)
{
    int width=min(wing.right-wing.left,WidgetScale(108)),height=wing.bottom-wing.top;
    int leaf_x=wing.left+width/20,leaf_y=wing.top;
    int leaf_width=min(MulDiv(width,34,100),MulDiv(height,95,100));
    DrawWidgetWinterSprite(dc,atlas,&winter_leaf,leaf_x,leaf_y,leaf_width,
        8*WidgetWinterSwing(elapsed,4400,320),leaf_x+leaf_width-1,leaf_y+MulDiv(leaf_width,56,100),opacity);

    int berry_x=wing.left+MulDiv(width,48,100),berry_width=min(MulDiv(width,29,100),MulDiv(height,71,100));
    int berry_bottom=wing.bottom-WidgetScale(2),berry_y=berry_bottom-MulDiv(berry_width,67,60);
    DrawWidgetWinterSprite(dc,atlas,&winter_berries,berry_x,berry_y,berry_width,
        9*WidgetWinterSwing(elapsed,4800,1350),berry_x+WidgetScale(2),berry_bottom,opacity);

    int fruit_x=wing.left+MulDiv(width,13,100),fruit_width=min(MulDiv(width,48,100),MulDiv(height,122,100));
    double rocking=WidgetWinterSwing(elapsed,4200,860);
    int fruit_bottom=wing.bottom-1-(int)lround(max(0.0,rocking)*WidgetScale(2));
    DrawWidgetWinterSprite(dc,atlas,&winter_fruit,fruit_x,fruit_bottom-MulDiv(fruit_width,72,100),fruit_width,
        -3*rocking,fruit_x+fruit_width/2,fruit_bottom,opacity);
}

static void PaintWidgetWinterBranch(HDC dc,HDC atlas,RECT wing,ULONGLONG elapsed,BYTE opacity)
{
    int width=min(wing.right-wing.left,min(WidgetScale(108),(wing.bottom-wing.top)*3));
    int x=wing.right-width,y=wing.top-1,height=width/3;
    int saved=SaveDC(dc);
    if(!saved)return;
    RotateWidgetArtwork(dc,3.3*WidgetWinterSwing(elapsed,4900,0),wing.right-WidgetScale(3),y+height/4);
    DrawWidgetWinterSprite(dc,atlas,&winter_branch,x,y,width,0,0,0,opacity);
    int gold=x+MulDiv(width,46,100),red=x+MulDiv(width,72,100);
    int gold_y=y+MulDiv(height,44,100),red_y=y+MulDiv(height,37,100);
    int gold_size=WidgetScale(7),red_size=WidgetScale(9);
    DrawWidgetWinterSprite(dc,atlas,&winter_gold,gold,gold_y,gold_size,
        19*WidgetWinterSwing(elapsed,3350,800),gold+gold_size/2,gold_y,opacity);
    DrawWidgetWinterSprite(dc,atlas,&winter_red,red,red_y,red_size,
        19*WidgetWinterSwing(elapsed,3700,2350),red+red_size/2,red_y,opacity);
    RestoreDC(dc,saved);
}

static void PaintWidgetWinterSnow(HDC dc,RECT wing,ULONGLONG elapsed,BYTE opacity)
{
    static const struct {int across,radius,period,phase,drift;} flakes[]={
        {17,3,4800,1500,5},{50,4,6100,3200,-5},{76,3,5300,4100,4},{33,3,5700,300,4}
    };
    int width=min(wing.right-wing.left,WidgetScale(59)),height=wing.bottom-wing.top;
    for(int i=0;i<_countof(flakes);i++){
        double progress=(double)((elapsed+flakes[i].phase)%flakes[i].period)/flakes[i].period;
        double fade=min(1.0,min(progress*6,(0.88-progress)*6));
        if(fade<=0)continue;
        int radius=WidgetScale(flakes[i].radius);
        int x=wing.left+MulDiv(width,flakes[i].across,100)+(int)lround(WidgetScale(flakes[i].drift)*sin(progress*3.14159));
        int y=wing.top-radius+(int)lround(progress*(height+radius));
        int dx=max(1,(radius*7+4)/8),dy=max(1,(radius+1)/2);
        HPEN pen=CreatePen(PS_SOLID,max(1,WidgetScale(1)),
            ProgressBlend(WidgetBackground(),RGB(221,238,255),fade*0.76*opacity/255));
        if(!pen)continue;
        HGDIOBJ previous=SelectObject(dc,pen);
        MoveToEx(dc,x,y-radius,NULL);LineTo(dc,x,y+radius+1);
        MoveToEx(dc,x-dx,y-dy,NULL);LineTo(dc,x+dx,y+dy);
        MoveToEx(dc,x-dx,y+dy,NULL);LineTo(dc,x+dx,y-dy);
        SelectObject(dc,previous);DeleteObject(pen);
    }
}

static HBITMAP WidgetRibbonGlow(void)
{
    if(g_widget_ribbon_glow)return g_widget_ribbon_glow;
    BITMAPINFO info={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=WIDGET_RIBBON_GLOW_WIDTH,
        .biHeight=-WIDGET_RIBBON_GLOW_HEIGHT,.biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    DWORD *pixels=NULL;
    g_widget_ribbon_glow=CreateDIBSection(NULL,&info,DIB_RGB_COLORS,(void**)&pixels,NULL,0);
    if(!g_widget_ribbon_glow)return NULL;
    for(int y=0;y<WIDGET_RIBBON_GLOW_HEIGHT;y++)for(int x=0;x<WIDGET_RIBBON_GLOW_WIDTH;x++){
        double u=(2.0*x+1)/WIDGET_RIBBON_GLOW_WIDTH-1;
        double v=(2.0*y+1)/WIDGET_RIBBON_GLOW_HEIGHT-1+0.65*u;
        double falloff=max(0.0,1.0-u*u-v*v*3.0);
        DWORD alpha=(DWORD)lround(220*falloff*falloff);
        pixels[y*WIDGET_RIBBON_GLOW_WIDTH+x]=alpha<<24|(alpha*249/255)<<16|(alpha*222/255)<<8|alpha;
    }
    return g_widget_ribbon_glow;
}

static void PaintWidgetWinterRibbonGlow(HDC dc,HDC source,RECT bounds,ULONGLONG elapsed,BYTE opacity)
{
    int phase=(int)(elapsed%4800);
    if(phase<=1200||phase>=3650)return;
    HBITMAP glow=WidgetRibbonGlow();
    if(!glow)return;

    /* Sample the center of the purple ribbon in the fixed night artwork. */
    const int height_percent[]={87,84,74,55,32,13,6};
    double progress=(phase-1200)/2450.0;
    double segment=progress*(_countof(height_percent)-1);
    int i=(int)segment;
    double y_percent=height_percent[i]+(height_percent[i+1]-height_percent[i])*(segment-i);
    int x=bounds.left+(int)lround((bounds.right-bounds.left)*(0.72+0.24*progress));
    int y=bounds.top+(int)lround((bounds.bottom-bounds.top)*y_percent/100);
    int width=WidgetScale(37),height=WidgetScale(8);
    double fade=min(1.0,min(progress*5,(1-progress)*5));
    BLENDFUNCTION blend={AC_SRC_OVER,0,(BYTE)lround(opacity*fade),AC_SRC_ALPHA};
    HGDIOBJ previous=SelectObject(source,glow);
    GdiAlphaBlend(dc,x-width/2,y-height/2,width,height,source,0,0,WIDGET_RIBBON_GLOW_WIDTH,WIDGET_RIBBON_GLOW_HEIGHT,blend);
    SelectObject(source,previous);
}

static BOOL PaintWidgetWinterTrack(HDC dc,RECT bounds,int timer_width,BYTE opacity)
{
    InflateRect(&bounds,-WidgetScale(4),-WidgetScale(3));
    if(IsRectEmpty(&bounds))return FALSE;
    HBITMAP backdrop=g_dark?LoadWidgetWinterImage(&g_widget_night_art,WIDGET_NIGHT_RESOURCE,WIDGET_NIGHT_WIDTH,WIDGET_NIGHT_HEIGHT):
        LoadWidgetWinterImage(&g_widget_winter_atlas,WIDGET_WINTER_RESOURCE,WIDGET_WINTER_WIDTH,WIDGET_WINTER_HEIGHT);
    if(!backdrop)return FALSE;
    HDC source=CreateCompatibleDC(dc);
    if(!source)return FALSE;
    BOOL painted=FALSE;
    HGDIOBJ previous=SelectObject(source,backdrop);
    int saved=SaveDC(dc),diameter=WidgetScale(12);
    HRGN shape=CreateRoundRectRgn(bounds.left,bounds.top,bounds.right,bounds.bottom,diameter,diameter);
    if(saved&&shape&&ExtSelectClipRgn(dc,shape,RGN_AND)!=ERROR){
        int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        int source_width=g_dark?WIDGET_NIGHT_WIDTH:WIDGET_WINTER_WIDTH;
        int source_height=g_dark?WIDGET_NIGHT_HEIGHT:86;
        if(opacity==255){
            SetStretchBltMode(dc,HALFTONE);SetBrushOrgEx(dc,0,0,NULL);
            painted=StretchBlt(dc,bounds.left,bounds.top,width,height,source,0,0,source_width,source_height,SRCCOPY);
        }else{
            BLENDFUNCTION blend={AC_SRC_OVER,0,opacity,0};
            painted=GdiAlphaBlend(dc,bounds.left,bounds.top,width,height,source,0,0,source_width,source_height,blend);
        }
        int center=(bounds.left+bounds.right)/2,gap=timer_width/2+WidgetScale(9);
        RECT wings[]={{bounds.left,bounds.top,center-gap,bounds.bottom},
            {center+gap,bounds.top,bounds.right,bounds.bottom}};
        ULONGLONG elapsed=g_widget_winter_started?GetTickCount64()-g_widget_winter_started:0;
        if(painted&&(!g_dark||g_widget_winter_started))for(int side=0;side<_countof(wings);side++){
            RECT wing=wings[side];
            int width=wing.right-wing.left;
            double room=max(0.0,min(1.0,(double)(width-WidgetScale(12))/max(1,WidgetScale(34))));
            BYTE artwork=(BYTE)lround(opacity*room*room*(3.0-2.0*room));
            if(!artwork)continue;
            int clip=SaveDC(dc);
            if(!clip)continue;
            IntersectClipRect(dc,wing.left,wing.top,wing.right,wing.bottom);
            if(g_dark&&side)PaintWidgetWinterRibbonGlow(dc,source,bounds,elapsed,artwork);
            else if(g_dark)PaintWidgetWinterSnow(dc,wing,elapsed,artwork);
            else if(side)PaintWidgetWinterBranch(dc,source,wing,elapsed,artwork);
            else PaintWidgetWinterStillLife(dc,source,wing,elapsed,artwork);
            RestoreDC(dc,clip);
        }
    }
    if(shape)DeleteObject(shape);
    if(saved)RestoreDC(dc,saved);
    if(previous)SelectObject(source,previous);
    DeleteDC(source);
    return painted;
}
