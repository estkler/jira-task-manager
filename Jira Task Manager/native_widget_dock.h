#ifndef NATIVE_WIDGET_DOCK_H
#define NATIVE_WIDGET_DOCK_H

typedef enum WidgetEdge {
    WIDGET_FLOATING=0, WIDGET_LEFT=1, WIDGET_RIGHT=2, WIDGET_TOP=4, WIDGET_BOTTOM=8
} WidgetEdge;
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

/* Preserve the positions written by versions that stored a single edge. */
static int WidgetSavedEdge(WidgetEdge edges)
{
    if(edges==WIDGET_TOP)return 3;
    if(edges==WIDGET_BOTTOM)return 4;
    return edges;
}

static WidgetEdge WidgetRestoreEdge(int saved)
{
    switch(saved){
    case 3:return WIDGET_TOP;
    case 4:return WIDGET_BOTTOM;
    case WIDGET_LEFT:case WIDGET_RIGHT:
    case WIDGET_LEFT|WIDGET_TOP:case WIDGET_RIGHT|WIDGET_TOP:
    case WIDGET_LEFT|WIDGET_BOTTOM:case WIDGET_RIGHT|WIDGET_BOTTOM:
        return (WidgetEdge)saved;
    default:return WIDGET_FLOATING;
    }
}

static WidgetEdge WidgetEdgesWithin(RECT work,RECT window,WidgetEdge edges,int distance)
{
    WidgetEdge result=WIDGET_FLOATING;
    for(WidgetEdge edge=WIDGET_LEFT;edge<=WIDGET_BOTTOM;edge<<=1)
        if((edges&edge)&&abs(WidgetEdgeGap(work,window,edge))<=distance)result|=edge;
    return result;
}

static WidgetEdge WidgetMagnetAxis(RECT work,RECT window,WidgetEdge current,
    WidgetEdge first,WidgetEdge second,int engage,int release)
{
    int first_gap=abs(WidgetEdgeGap(work,window,first));
    int second_gap=abs(WidgetEdgeGap(work,window,second));
    if((current&first)&&first_gap<=release)return first;
    if((current&second)&&second_gap<=release)return second;
    if(min(first_gap,second_gap)>engage)return WIDGET_FLOATING;
    return first_gap<=second_gap?first:second;
}

static WidgetEdge WidgetMagnetEdge(RECT work,RECT window,WidgetEdge current,int engage,int release)
{
    return WidgetMagnetAxis(work,window,current,WIDGET_LEFT,WIDGET_RIGHT,engage,release)|
        WidgetMagnetAxis(work,window,current,WIDGET_TOP,WIDGET_BOTTOM,engage,release);
}

static RECT WidgetShiftFromEdge(RECT frame,WidgetEdge edge,int distance)
{
    if(edge==WIDGET_LEFT)OffsetRect(&frame,distance,0);
    if(edge==WIDGET_RIGHT)OffsetRect(&frame,-distance,0);
    if(edge==WIDGET_TOP)OffsetRect(&frame,0,distance);
    if(edge==WIDGET_BOTTOM)OffsetRect(&frame,0,-distance);
    return frame;
}

static RECT WidgetMagnetPreview(RECT work,RECT frame,WidgetEdge edges,int engage,int pin)
{
    for(WidgetEdge edge=WIDGET_LEFT;edge<=WIDGET_BOTTOM;edge<<=1){
        if(!(edges&edge))continue;
        int gap=WidgetEdgeGap(work,frame,edge);
        if(gap>=engage)continue;
        int pull=gap<=pin?gap:MulDiv(pin,engage-gap,max(1,engage-pin));
        frame=WidgetShiftFromEdge(frame,edge,-pull);
    }
    return frame;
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
        if(edge&WIDGET_LEFT)to.right=max(to.left+1,min(work.right,to.right+amount));
        if(edge&WIDGET_RIGHT)to.left=min(to.right-1,max(work.left,to.left-amount));
        if(edge&WIDGET_TOP)to.bottom=max(to.top+1,min(work.bottom,to.bottom+amount));
        if(edge&WIDGET_BOTTOM)to.top=min(to.bottom-1,max(work.top,to.top-amount));
        return to;
    }
    return WidgetEaseRect(from,to,elapsed,WIDGET_CONTACT_MS);
}

/* The origin refers to the compact bar. Expansion keeps the touched edges fixed. */
static RECT WidgetPlacement(RECT work,POINT origin,int width,int height,WidgetEdge edge)
{
    int x=max(work.left,min(work.right-width,origin.x));
    int y=max(work.top,min(work.bottom-height,origin.y));
    if(edge&WIDGET_LEFT)x=work.left;
    if(edge&WIDGET_RIGHT)x=work.right-width;
    if(edge&WIDGET_TOP)y=work.top;
    if(edge&WIDGET_BOTTOM)y=work.bottom-height;
    return (RECT){x,y,x+width,y+height};
}

#endif
