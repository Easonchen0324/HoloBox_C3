/* 用实际 Open-Meteo 响应测试取值，并检查损坏响应不会覆盖旧数据。 */
#include "weather_data.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    FILE *in=fopen("build/xiamen.json","rb");
    assert(in);
    char raw[3072]={0};
    size_t n=fread(raw,1,sizeof(raw)-1,in);
    fclose(in);
    weather_t w={.online=true};
    assert(weather_parse(raw,&w) && w.valid && w.online);
    printf("parsed %d C, %d%%, code %d, min/max %d/%d, wind %d\n",
           w.temp,w.humidity,w.code,w.low,w.high,w.wind);
    weather_t saved=w;
    assert(!weather_parse("{}",&w));
    assert(!weather_parse("{\"current\":null}",&w));
    raw[n/2]=0;
    assert(!weather_parse(raw,&w));
    assert(!memcmp(&saved,&w,sizeof(w)));
    return 0;
}
