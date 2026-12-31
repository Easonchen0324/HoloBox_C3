/* 主机端验证实际 RGB565 渲染器，无需连接开发板。 */
#include "clock_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    clock_frame_t f={
        .synced=true,
        .local={.tm_hour=10,.tm_min=28,.tm_sec=36,.tm_mon=5,.tm_mday=18,.tm_wday=4,.tm_year=126},
        .weather={.temp=28,.humidity=78,.code=2,.low=24,.high=31,.wind=15,.day=true,.valid=true,.online=true,.password="12345678"}
    };
    if(argc>1) {
        f.phase=atoi(argv[1]);
        f.local.tm_sec+=f.phase/10;
    }
    if(argc>2) {
        if(!strcmp(argv[2],"setup")) f.portal=true;
        if(!strcmp(argv[2],"demo")) f.weather.setup=true;
        if(!strcmp(argv[2],"rain")) {
            f.local.tm_sec=59; f.weather.humidity=100; f.weather.temp=-12;
            f.weather.code=95; f.weather.low=-17; f.weather.high=-10;
        }
        if(!strcmp(argv[2],"offline")) f.synced=f.weather.valid=f.weather.online=false;
    }
    uint16_t block[BLOCK_ROWS][CLOCK_SIZE];
    FILE *out=fopen("build/display.ppm","wb");
    if(!out) return 1;
    fprintf(out,"P6\n240 240\n255\n");
    for(int y=0;y<CLOCK_SIZE;y+=BLOCK_ROWS) {
        clock_render(&f,y,block);
        for(int row=0;row<BLOCK_ROWS;row++) for(int x=0;x<CLOCK_SIZE;x++) {
            uint16_t c=block[row][x];
            fputc((c>>11)*255/31,out); fputc(((c>>5)&63)*255/63,out); fputc((c&31)*255/31,out);
        }
    }
    return fclose(out);
}
