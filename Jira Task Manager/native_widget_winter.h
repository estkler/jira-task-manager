#include <math.h>

/* Premultiplied resource atlas: the background includes the snowy ribbon.
   Keep the illustrations in separate rectangles so the clock never moves. */
enum { WIDGET_WINTER_RESOURCE=505, WIDGET_WINTER_WIDTH=720, WIDGET_WINTER_HEIGHT=164 };
static HBITMAP g_widget_winter_atlas;
static BOOL g_widget_winter_attempted;
static const RECT winter_branch={0,88,228,164},winter_fruit={230,88,330,160};
static const RECT winter_berries={332,88,392,155},winter_leaf={395,88,477,138};
static const RECT winter_red={480,88,510,132},winter_gold={512,88,538,126};

static HBITMAP WidgetWinterAtlas(void)
{
    if(!g_widget_winter_attempted){
        g_widget_winter_attempted=TRUE;
        UINT width,height;
        HBITMAP bitmap=DecodePngResource(WIDGET_WINTER_RESOURCE,WIDGET_WINTER_WIDTH,WIDGET_WINTER_HEIGHT,&width,&height);
        if(bitmap&&width==WIDGET_WINTER_WIDTH&&height==WIDGET_WINTER_HEIGHT)g_widget_winter_atlas=bitmap;
        else if(bitmap)DeleteObject(bitmap);
    }
    return g_widget_winter_atlas;
}

static void FreeWidgetWinterAtlas(void)
{
    if(g_widget_winter_atlas)DeleteObject(g_widget_winter_atlas);
    g_widget_winter_atlas=NULL;
    g_widget_winter_attempted=FALSE;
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

static BOOL PaintWidgetWinterTrack(HDC dc,RECT bounds,int timer_width,BYTE opacity)
{
    InflateRect(&bounds,-WidgetScale(4),-WidgetScale(3));
    if(IsRectEmpty(&bounds))return FALSE;
    HBITMAP atlas=WidgetWinterAtlas();
    if(!atlas)return FALSE;
    HDC source=CreateCompatibleDC(dc);
    if(!source)return FALSE;
    BOOL painted=FALSE;
    HGDIOBJ previous=SelectObject(source,atlas);
    int saved=SaveDC(dc),diameter=WidgetScale(12);
    HRGN shape=CreateRoundRectRgn(bounds.left,bounds.top,bounds.right,bounds.bottom,diameter,diameter);
    if(saved&&shape&&ExtSelectClipRgn(dc,shape,RGN_AND)!=ERROR){
        int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        if(opacity==255){
            SetStretchBltMode(dc,HALFTONE);SetBrushOrgEx(dc,0,0,NULL);
            painted=StretchBlt(dc,bounds.left,bounds.top,width,height,source,0,0,WIDGET_WINTER_WIDTH,86,SRCCOPY);
        }else{
            BLENDFUNCTION blend={AC_SRC_OVER,0,opacity,0};
            painted=GdiAlphaBlend(dc,bounds.left,bounds.top,width,height,source,0,0,WIDGET_WINTER_WIDTH,86,blend);
        }
        int center=(bounds.left+bounds.right)/2,gap=timer_width/2+WidgetScale(9);
        RECT wings[]={{bounds.left,bounds.top,center-gap,bounds.bottom},
            {center+gap,bounds.top,bounds.right,bounds.bottom}};
        ULONGLONG elapsed=g_widget_winter_started?GetTickCount64()-g_widget_winter_started:0;
        if(painted)for(int side=0;side<_countof(wings);side++){
            RECT wing=wings[side];
            int width=wing.right-wing.left;
            BYTE artwork=(BYTE)max(0,min(opacity,MulDiv(width-WidgetScale(25),opacity,WidgetScale(24))));
            if(!artwork)continue;
            int clip=SaveDC(dc);
            if(!clip)continue;
            IntersectClipRect(dc,wing.left,wing.top,wing.right,wing.bottom);
            if(side)PaintWidgetWinterBranch(dc,source,wing,elapsed,artwork);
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
