#ifndef FTASKS_TIME_INPUT_H
#define FTASKS_TIME_INPUT_H
#include <wchar.h>
static int ParseStartTime(const wchar_t *text,int *hours,int *minutes)
{
    size_t n=wcslen(text); int h=0,m=0;
    if((n==4||n==5) && text[n-3]==L':') {
        for(size_t i=0;i<n;i++)if(i!=n-3 && (text[i]<L'0'||text[i]>L'9'))return 0;
        h=text[n-4]-L'0';if(n==5)h+=(text[0]-L'0')*10;
        m=(text[n-2]-L'0')*10+text[n-1]-L'0';
    } else {
        if(n<1||n>4)return 0;
        for(size_t i=0;i<n;i++){if(text[i]<L'0'||text[i]>L'9')return 0;h=h*10+text[i]-L'0';}
        if(n>2){m=h%100;h/=100;}
    }
    if(h>23||m>59)return 0;
    *hours=h;*minutes=m;return 1;
}
#endif
