#ifndef NATIVE_TIMER_RENDER_H
#define NATIVE_TIMER_RENDER_H
/* Preserve transparency in trusted PNG resources embedded with the application. */
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <wincodec.h>
static HFONT g_timer_bold_font;
static BOOL g_timer_overrun;
static int g_timer_bar_amount;
static wchar_t g_timer_numbers[48];
static struct {HBITMAP bitmap;UINT width,height;BOOL attempted;} g_timer_emoji;
static void TimerEmojiFree(void)
{
    if(g_timer_emoji.bitmap)DeleteObject(g_timer_emoji.bitmap);
    memset(&g_timer_emoji,0,sizeof(g_timer_emoji));
}
static HBITMAP DecodePngResource(UINT id,UINT max_width,UINT max_height,UINT *decoded_width,UINT *decoded_height)
{
    HRSRC resource=FindResourceW(g_instance,MAKEINTRESOURCEW(id),RT_RCDATA);
    DWORD length=resource?SizeofResource(g_instance,resource):0;
    HGLOBAL loaded=resource?LoadResource(g_instance,resource):NULL;
    const BYTE *bytes=loaded?LockResource(loaded):NULL;
    if(!bytes||!length||length>1024*1024)return NULL;
    HRESULT apartment=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    if(FAILED(apartment)&&apartment!=RPC_E_CHANGED_MODE)return NULL;
    IWICImagingFactory *factory=NULL;IWICStream *stream=NULL;IWICBitmapDecoder *decoder=NULL;
    IWICBitmapFrameDecode *frame=NULL;IWICFormatConverter *converter=NULL;
    HRESULT result=CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,&IID_IWICImagingFactory,(void**)&factory);
    if(SUCCEEDED(result))result=IWICImagingFactory_CreateStream(factory,&stream);
    if(SUCCEEDED(result))result=IWICStream_InitializeFromMemory(stream,(BYTE*)bytes,length);
    if(SUCCEEDED(result))result=IWICImagingFactory_CreateDecoderFromStream(factory,(IStream*)stream,NULL,WICDecodeMetadataCacheOnLoad,&decoder);
    if(SUCCEEDED(result))result=IWICBitmapDecoder_GetFrame(decoder,0,&frame);
    UINT width=0,height=0;
    if(SUCCEEDED(result))result=IWICBitmapFrameDecode_GetSize(frame,&width,&height);
    if(SUCCEEDED(result)&&(!width||!height||width>max_width||height>max_height))result=E_INVALIDARG;
    if(SUCCEEDED(result))result=IWICImagingFactory_CreateFormatConverter(factory,&converter);
    if(SUCCEEDED(result))result=IWICFormatConverter_Initialize(converter,(IWICBitmapSource*)frame,&GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,NULL,0,WICBitmapPaletteTypeCustom);
    void *pixels=NULL;HBITMAP bitmap=NULL;
    if(SUCCEEDED(result)){
        BITMAPINFO info={0};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=(LONG)width;info.bmiHeader.biHeight=-(LONG)height;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        bitmap=CreateDIBSection(NULL,&info,DIB_RGB_COLORS,&pixels,NULL,0);
        if(!bitmap)result=E_OUTOFMEMORY;
    }
    if(SUCCEEDED(result))result=IWICFormatConverter_CopyPixels(converter,NULL,width*4,width*height*4,pixels);
    if(converter)IWICFormatConverter_Release(converter);if(frame)IWICBitmapFrameDecode_Release(frame);
    if(decoder)IWICBitmapDecoder_Release(decoder);if(stream)IWICStream_Release(stream);if(factory)IWICImagingFactory_Release(factory);
    if(SUCCEEDED(apartment))CoUninitialize();
    if(FAILED(result)){if(bitmap)DeleteObject(bitmap);return NULL;}
    *decoded_width=width;*decoded_height=height;
    return bitmap;
}
static BOOL TimerEmojiLoad(void)
{
    if(!g_timer_emoji.attempted){
        g_timer_emoji.attempted=TRUE;
        g_timer_emoji.bitmap=DecodePngResource(501,256,256,&g_timer_emoji.width,&g_timer_emoji.height);
    }
    return g_timer_emoji.bitmap!=NULL;
}
static const wchar_t *TimerHomeCaption(void){return g_russian?L" · Пора домой ":L" · Time to go home ";}
static BOOL TimerShowsProgress(void){return g_bar_time;}
static BOOL TimerShowsOverrun(void){return g_timer_overrun&&!g_timer_countdown;}
static int TimerProgressAmount(void){return g_timer_countdown?1000-g_timer_bar_amount:g_timer_bar_amount;}
static int TimerBarWidth(HDC dc)
{
    const wchar_t *sample=g_russian?L"0ч 00м 00с":L"0h 00m 00s";
    HGDIOBJ old=SelectObject(dc,g_timer_font);SIZE digits={0};
    GetTextExtentPoint32W(dc,sample,(int)wcslen(sample),&digits);SelectObject(dc,old);
    return digits.cx;
}
static int TimerDigitalSlotWidth(HDC dc)
{
    const wchar_t *sample=L"88:88:88";
    HGDIOBJ old=SelectObject(dc,g_timer_font);SIZE normal,bold;
    GetTextExtentPoint32W(dc,sample,(int)wcslen(sample),&normal);SelectObject(dc,g_timer_bold_font);
    GetTextExtentPoint32W(dc,sample,(int)wcslen(sample),&bold);SelectObject(dc,old);
    return max(normal.cx,bold.cx)+D(3);
}
static int TimerNumberSlotWidth(HDC dc){return TimerShowsProgress()?TimerBarWidth(dc):TimerDigitalSlotWidth(dc);}
static int TimerReservedWidth(HDC dc)
{
    if(!TimerShowsOverrun()){
        if(TimerShowsProgress())return TimerBarWidth(dc)+D(4);
        HGDIOBJ old=SelectObject(dc,g_timer_font);SIZE number={0};
        GetTextExtentPoint32W(dc,g_timer_numbers,(int)wcslen(g_timer_numbers),&number);SelectObject(dc,old);
        return number.cx+D(4);
    }
    HGDIOBJ old=SelectObject(dc,g_small_font);SIZE caption;
    const wchar_t *text=TimerHomeCaption();GetTextExtentPoint32W(dc,text,(int)wcslen(text),&caption);SelectObject(dc,old);
    return TimerNumberSlotWidth(dc)+caption.cx+D(16)+D(4);
}
static COLORREF WorkdayProgressTrackColor(void)
{
    return g_dark?RGB(52,58,67):RGB(224,229,235);
}

static void DrawWorkdayProgressSurface(HDC dc,RECT rect,int rounding,COLORREF track_color)
{
    int width=rect.right-rect.left;
    if(width<=0||rect.bottom<=rect.top)return;
    HRGN shape=CreateRoundRectRgn(rect.left,rect.top,rect.right+1,rect.bottom+1,rounding,rounding);
    if(!shape)return;
    HBRUSH track=CreateSolidBrush(track_color);
    COLORREF fill_color=TimerShowsOverrun()?(g_dark?RGB(115,63,70):RGB(245,183,188)):(g_dark?RGB(51,92,125):RGB(182,217,245));
    HBRUSH fill=CreateSolidBrush(fill_color);
    FillRgn(dc,shape,track);
    int saved=SaveDC(dc);
    if(saved){
        IntersectClipRect(dc,rect.left,rect.top,rect.left+MulDiv(width,TimerProgressAmount(),1000),rect.bottom+1);
        FillRgn(dc,shape,fill);RestoreDC(dc,saved);
    }
    wchar_t percent[8];swprintf(percent,_countof(percent),L"%d%%",TimerProgressAmount()/10);
    int label_state=SaveDC(dc);
    if(label_state){
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,TextColor());
        DrawTextW(dc,percent,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        RestoreDC(dc,label_state);
    }
    DeleteObject(track);DeleteObject(fill);DeleteObject(shape);
}

static void DrawWorkdayProgress(HDC dc,RECT rect,int height)
{
    rect.top+=(rect.bottom-rect.top-height)/2;
    rect.bottom=rect.top+height;
    DrawWorkdayProgressSurface(dc,rect,height,WorkdayProgressTrackColor());
}

static void DrawTimerCaption(HDC dc,RECT rect,COLORREF ordinary)
{
    BOOL overrun=TimerShowsOverrun();
    HGDIOBJ old=SelectObject(dc,overrun?g_timer_bold_font:g_timer_font);
    int number_width=TimerNumberSlotWidth(dc);RECT numbers=rect;numbers.right=min(rect.right,rect.left+number_width);
    SetTextColor(dc,overrun?(g_dark?RGB(255,111,116):RGB(190,30,40)):ordinary);
    if(TimerShowsProgress())DrawWorkdayProgress(dc,numbers,D(16));
    else DrawTextW(dc,g_timer_numbers,-1,&numbers,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    if(overrun){
        SelectObject(dc,g_small_font);SetTextColor(dc,TextColor());
        RECT caption=rect;caption.left=min(rect.right,rect.left+number_width);
        const wchar_t *text=TimerHomeCaption();SIZE measured;GetTextExtentPoint32W(dc,text,(int)wcslen(text),&measured);
        int emoji_left=caption.left+measured.cx,emoji_size=D(16);
        DrawTextW(dc,text,-1,&caption,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        if(emoji_left+emoji_size<=rect.right){
            int y=rect.top+(rect.bottom-rect.top-emoji_size)/2;
            if(TimerEmojiLoad()){
                HDC source=CreateCompatibleDC(dc);if(source){
                    HGDIOBJ previous=SelectObject(source,g_timer_emoji.bitmap);BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
                    GdiAlphaBlend(dc,emoji_left,y,emoji_size,emoji_size,source,0,0,(int)g_timer_emoji.width,(int)g_timer_emoji.height,blend);
                    SelectObject(source,previous);DeleteDC(source);
                }
            }else{
                RECT fallback={emoji_left,rect.top,emoji_left+emoji_size,rect.bottom};
                DrawTextW(dc,L"\xD83E\xDD17",2,&fallback,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
            }
        }
    }
    SelectObject(dc,old);
}
#endif
