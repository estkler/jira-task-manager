#ifndef NATIVE_WIDGET_DOCK_H
#define NATIVE_WIDGET_DOCK_H

typedef enum WidgetEdge { WIDGET_FLOATING, WIDGET_LEFT, WIDGET_RIGHT, WIDGET_TOP, WIDGET_BOTTOM } WidgetEdge;
enum { WIDGET_CONTACT_MS=65,WIDGET_STRETCH_MS=95,WIDGET_SQUASH_MS=85,
    WIDGET_SETTLE_MS=WIDGET_CONTACT_MS+WIDGET_STRETCH_MS+WIDGET_SQUASH_MS };

static int WidgetEdgeGap(RECT work,RECT window,WidgetEdge edge)
{
    switch(edge){
    case WIDGET_LEFT:return window.left-work.left;
    case WIDGET_RIGHT:return work.right-window.right;
    case WIDGET_TOP:return window.top-work.top;
    case WIDGET_BOTTOM:return work.bottom-window.bottom;
    default:return 0;
    }
}

static WidgetEdge WidgetEdgeNear(RECT work,RECT window,int distance)
{
    WidgetEdge nearest=WIDGET_FLOATING;
    for(WidgetEdge edge=WIDGET_LEFT;edge<=WIDGET_BOTTOM;edge++){
        int gap=abs(WidgetEdgeGap(work,window,edge));
        if(gap<=distance){nearest=edge;distance=gap-1;}
    }
    return nearest;
}

static WidgetEdge WidgetMagnetEdge(RECT work,RECT window,WidgetEdge current,int engage,int release)
{
    if(current!=WIDGET_FLOATING&&abs(WidgetEdgeGap(work,window,current))<=release)return current;
    return WidgetEdgeNear(work,window,engage);
}

static RECT WidgetShiftFromEdge(RECT frame,WidgetEdge edge,int distance)
{
    if(edge==WIDGET_LEFT)OffsetRect(&frame,distance,0);
    if(edge==WIDGET_RIGHT)OffsetRect(&frame,-distance,0);
    if(edge==WIDGET_TOP)OffsetRect(&frame,0,distance);
    if(edge==WIDGET_BOTTOM)OffsetRect(&frame,0,-distance);
    return frame;
}

static RECT WidgetMagnetPreview(RECT work,RECT frame,WidgetEdge edge,int engage,int pin)
{
    int gap=WidgetEdgeGap(work,frame,edge);
    if(edge==WIDGET_FLOATING||gap>=engage)return frame;
    if(gap<=pin)return WidgetShiftFromEdge(frame,edge,-gap);
    int pull=MulDiv(pin,engage-gap,max(1,engage-pin));
    return WidgetShiftFromEdge(frame,edge,-pull);
}

static int WidgetDeformation(int amount,int elapsed,int duration)
{
    return MulDiv(amount,4*elapsed*(duration-elapsed),duration*duration);
}

static RECT WidgetEaseRect(RECT from,RECT to,int elapsed,int duration)
{
    int remaining=MulDiv(duration-elapsed,1000,duration);
    int weight=1000-(remaining*remaining*remaining)/1000000;
    from.left+=MulDiv(to.left-from.left,weight,1000);
    from.right+=MulDiv(to.right-from.right,weight,1000);
    from.top+=MulDiv(to.top-from.top,weight,1000);
    from.bottom+=MulDiv(to.bottom-from.bottom,weight,1000);
    return from;
}

static RECT WidgetReleaseFrame(RECT work,RECT from,RECT to,WidgetEdge edge,unsigned elapsed,int stretch)
{
    if(elapsed>=WIDGET_SETTLE_MS)return to;
    if(elapsed>=WIDGET_CONTACT_MS){
        int tail=(int)elapsed-WIDGET_CONTACT_MS;
        int amount=tail<WIDGET_STRETCH_MS?WidgetDeformation(stretch,tail,WIDGET_STRETCH_MS):
            -WidgetDeformation(stretch/3,tail-WIDGET_STRETCH_MS,WIDGET_SQUASH_MS);
        switch(edge){
        case WIDGET_LEFT:to.right=max(to.left+1,min(work.right,to.right+amount));break;
        case WIDGET_RIGHT:to.left=min(to.right-1,max(work.left,to.left-amount));break;
        case WIDGET_TOP:to.bottom=max(to.top+1,min(work.bottom,to.bottom+amount));break;
        case WIDGET_BOTTOM:to.top=min(to.bottom-1,max(work.top,to.top-amount));break;
        default:break;
        }
        return to;
    }
    return WidgetEaseRect(from,to,elapsed,WIDGET_CONTACT_MS);
}

/* The origin refers to the compact bar. Expansion keeps the touched edge fixed. */
static RECT WidgetPlacement(RECT work,POINT origin,int width,int height,WidgetEdge edge)
{
    int x=max(work.left,min(work.right-width,origin.x));
    int y=max(work.top,min(work.bottom-height,origin.y));
    if(edge==WIDGET_LEFT)x=work.left;
    if(edge==WIDGET_RIGHT)x=work.right-width;
    if(edge==WIDGET_TOP)y=work.top;
    if(edge==WIDGET_BOTTOM)y=work.bottom-height;
    return (RECT){x,y,x+width,y+height};
}

#endif
