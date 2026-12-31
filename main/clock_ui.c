#include "clock_ui.h"
#include "clock_assets.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define RGB(r,g,b) (((r)>>3)<<11 | ((g)>>2)<<5 | ((b)>>3))
#define WHITE 0xffff
#define ICE RGB(66,221,255)
#define SUN RGB(255,187,47)
#define MINT RGB(46,235,170)
#define DIM RGB(142,166,193)
#define HOT RGB(255,102,70)
#define LINE RGB(36,51,71)
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))

/* 所有坐标为逻辑屏幕坐标，写入时裁切到当前 8 行。只有显示任务使用本模块。 */
static uint16_t (*buf)[CLOCK_SIZE];
static int top;

static void dot(int x, int y, uint16_t color)
{
    if ((unsigned)x < CLOCK_SIZE && (unsigned)(y-top) < BLOCK_ROWS) buf[y-top][x] = color;
}

static void rect(int x, int y, int w, int h, uint16_t color)
{
    int end = y+h < top+BLOCK_ROWS ? y+h : top+BLOCK_ROWS;
    for (int j = y > top ? y : top; j < end; j++)
        for (int i=x; i<x+w; i++) dot(i,j,color);
}

static void disc(int x, int y, int r, uint16_t color)
{
    for (int j=top; j<top+BLOCK_ROWS; j++) {
        int span = r*r - (j-y)*(j-y);
        if (span >= 0)
            for (int i=-r; i<=r; i++) if (i*i <= span) dot(x+i,j,color);
    }
}

/* 字形使用 4 位抗锯齿覆盖率，可直接叠加在有色底上。 */
static uint16_t mix(uint16_t bg, uint16_t fg, int a)
{
    if (a == 15) return fg;
    int r = ((bg>>11)*(15-a)+(fg>>11)*a)/15;
    int g = (((bg>>5)&63)*(15-a)+((fg>>5)&63)*a)/15;
    int b = ((bg&31)*(15-a)+(fg&31)*a)/15;
    return (r<<11)|(g<<5)|b;
}

typedef struct {
    const glyph_t *items;
    const uint8_t *alpha;
    int count;
} font_t;
#define FONT(f) { f, f##_alpha, COUNT(f) }
static const font_t normal=FONT(small), hours=FONT(big), seconds=FONT(sec), value=FONT(val);

/* 界面文案只有 ASCII 和基本多文种平面的中日韩字符及度数符号。 */
static unsigned next_code(const char **s)
{
    unsigned c = (unsigned char)*(*s)++;
    if (c < 128) return c;
    unsigned t = (unsigned char)*(*s)++ & 63;
    if (c < 224) return ((c & 31)<<6) | t;
    return ((c & 15)<<12) | (t<<6) | ((unsigned char)*(*s)++ & 63);
}

/* 字符串按垂直中心定位，返回末端位置，便于拼接不同颜色的数值和单位。 */
static int text(int x, int cy, const char *s, const font_t *font, uint16_t color)
{
    while (*s) {
        unsigned code = next_code(&s);
        int l=0, r=font->count;
        while (l<r) {
            int mid=(l+r)/2;
            if (font->items[mid].code < code) l=mid+1;
            else r=mid;
        }
        if (l == font->count || font->items[l].code != code) continue;
        const glyph_t *g=&font->items[l];
        int y=cy-g->h/2;
        for (int j=top; j<top+BLOCK_ROWS; j++) {
            if ((unsigned)(j-y)>=g->h) continue;
            for (int i=0; i<g->w; i++) {
                int p=(j-y)*g->w+i;
                int a=(font->alpha[g->offset+p/2] >> (p%2 ? 0 : 4)) & 15;
                if (a && (unsigned)(x+i)<CLOCK_SIZE) {
                    uint16_t *dst=&buf[j-top][x+i];
                    *dst=mix(*dst,color,a);
                }
            }
        }
        x += g->w + (font==&hours ? 4 : 2);
    }
    return x;
}

/* 从 WMO 天气代码选择中文短名和相应图标。 */
static const char *condition(int code)
{
    if (code<0) return "等待";
    if (code==0) return "晴";
    if (code<=2) return "多云";
    if (code==3) return "阴";
    if (code<=48) return "雾";
    if (code>=95) return "雷雨";
    if ((code>=71 && code<=77) || code>=85) return "雪";
    if (code>=80) return "阵雨";
    if (code==65 || code==67) return "大雨";
    return code==63 ? "中雨" : "小雨";
}

static void icon(int code, bool day)
{
    int x=207, y=21;
    if (code<0) return;
    if (code<=2) {
        if (code) { x-=8; y-=3; }
        if (day) {
            disc(x,y,10,SUN);
            for (int i=-1; i<=1; i++)
                for (int j=-1; j<=1; j++)
                    if (i||j) disc(x+i*(j?11:15),y+j*(i?11:15),2,SUN);
        } else {
            disc(x,y,13,SUN);
            disc(x+5,y-5,12,0);
            disc(x+11,y-8,2,WHITE);
        }
    }
    if (code>0) {
        int h=(code<=2)?7:0;
        disc(202,22+h,8,0xbe3f);
        disc(212,17+h,11,WHITE);
        disc(223,23+h,7,0xd71f);
        rect(202,21+h,22,9,0xd71f);
        if (code>=45 && code<=48) {
            rect(198,33,24,2,DIM); rect(204,38,20,2,DIM);
        } else if (code>=95) {
            rect(209,25,7,9,SUN);
            for(int j=0;j<10;j++) rect(213-j/2,32+j,10-j,1,SUN);
        } else if (code>=51) {
            bool snow=(code>=71 && code<=77) || code==85 || code==86;
            for(int i=0;i<3;i++) {
                if (snow) disc(201+i*10,36,2,WHITE);
                else for(int j=0;j<7;j++) rect(202+i*10-j/3,33+j,3,1,ICE);
            }
        }
    }
}

/* 逆向采样使旋转图像没有空洞。仅在右下角计算，避免占用全屏缓冲。 */
static void astronaut(int phase)
{
    const int stars[][2]={{159,177},{172,163},{226,163},{230,215},{164,224},{214,231},{155,204}};
    for (int i=0;i<(int)COUNT(stars);i++) {
        int x=stars[i][0],y=stars[i][1];
        int r=(phase/10+i)%3;
        rect(x-r,y,r*2+1,1,i%2?SUN:ICE);
        rect(x,y-r,1,r*2+1,i%2?SUN:ICE);
    }
    float angle=phase*(6.2831853f/120);
    int cs=lroundf(cosf(angle)*1024), sn=lroundf(sinf(angle)*1024);
    for (int y=top;y<top+BLOCK_ROWS;y++) {
        for(int x=152;x<240;x++) {
            int dx=x-195,dy=y-197;
            int u=40+((dx*cs+dy*sn+512)>>10);
            int v=40+((dy*cs-dx*sn+512)>>10);
            if ((unsigned)u<80 && (unsigned)v<80 && pilot[v*80+u])
                dot(x,y,pilot[v*80+u]);
        }
    }
}

/* 两条彩色刻度分别覆盖 -20 到 50 摄氏度、0 到 100% 相对湿度。 */
static void meter(int y, int number, bool humid, bool valid)
{
    uint16_t color=humid ? ICE : HOT;
    if (humid) {
        for (int j=0;j<13;j++) rect(19-j/2,y-12+j,j+1,1,ICE);
        disc(19,y+2,7,ICE); disc(17,y+4,2,WHITE);
    } else {
        rect(16,y-10,7,12,WHITE); disc(19,y-10,3,WHITE);
        disc(19,y+5,6,WHITE); disc(19,y+5,4,HOT); rect(18,y-7,3,12,HOT);
    }
    char str[16]="--";
    if (valid) snprintf(str,sizeof(str),"%d",number);
    int end=text(36,y,str,&value,WHITE);
    if (!humid) {
        disc(end+3,y-6,3,color); disc(end+3,y-6,1,0);
        end+=9;
    }
    text(end,y,humid?"%":"C",&value,color);
    int fill=valid ? (humid ? number : (number+20)*100/70) : 0;
    int ticks=end>80 || (humid && end>76) ? 9 : 12;
    for(int i=0;i<ticks;i++)
        rect(147-4*(ticks-i),y-5,3,11,i*100<fill*ticks ? mix(humid?0x2bff:SUN,color,i+4) : LINE);
}

/* 热点密码每次重新生成，家庭路由器密码不显示在屏幕或串口。 */
static void setup_screen(const weather_t *w)
{
    text(50,22,"HoloBox", &normal,WHITE); text(136,22,"配网",&normal,ICE);
    rect(12,42,216,1,LINE);
    text(15,66,"热点",&normal,DIM); text(68,66,"HoloBox-C3",&normal,WHITE);
    text(15,98,"密码",&normal,DIM); text(68,98,w->password,&value,SUN);
    text(15,132,"手机浏览器打开",&normal,DIM);
    text(15,161,"192.168.4.1",&normal,ICE);
    rect(12,183,216,1,LINE);
    text(15,204,w->failed?"连接失败 请检查密码":"等待连接 2.4 GHz",&normal,w->failed?HOT:MINT);
    text(15,226,"Open-Meteo",&normal,DIM);
}

/* 绘制一个条带。日期与今日高低温、风速轮播，演示数据始终带标识。 */
void clock_render(const clock_frame_t *f, int y, uint16_t pixels[][CLOCK_SIZE])
{
    buf=pixels;
    top=y;
    memset(buf,0,BLOCK_ROWS*CLOCK_SIZE*sizeof(uint16_t));
    const weather_t *w=&f->weather;
    if (f->portal) { setup_screen(w); return; }
    const struct tm *t=&f->local;
    char tmp[64];
    if (y<48) {
        disc(14,19,6,ICE); disc(14,19,2,0);
        for(int i=0;i<5;i++) rect(10+i,23+i,9-2*i,1,ICE);
        text(27,21,"厦门",&normal,WHITE);
        uint16_t bg=w->valid?MINT:DIM;
        disc(80,21,12,bg); disc(106,21,12,bg); rect(80,9,27,25,bg);
        const char *name=condition(w->valid?w->code:-1);
        text(strlen(name)==3?85:76,21,name,&normal,0);
        const char *status=w->setup?"演示":!w->online?"离线":!f->synced?"校时":
                           w->stale?"缓存":w->failed?"失败":!w->valid?"更新":NULL;
        if(status) text(137,21,status,&normal,SUN);
        else for(int i=0;i<4;i++) rect(140+i*7,26-i*4,5,5+i*4,MINT);
        icon(w->valid?w->code:-1,w->day);
        rect(9,45,222,1,LINE);
    }
    if (y>=48 && y<120) {
        bool show=f->synced||w->setup;
        if(show) snprintf(tmp,sizeof(tmp),"%02d%02d%02d",t->tm_hour,t->tm_min,t->tm_sec);
        else strcpy(tmp,"------");
        text(195,102,tmp+4,&seconds,ICE);
        tmp[4]=0;
        text(108,85,tmp+2,&hours,WHITE);
        tmp[2]=0;
        text(8,85,tmp,&hours,WHITE);
        disc(98,72,4,ICE); disc(98,98,4,ICE);
        for (int i=0;i<6;i++) rect(195+i*6,61,4,13,(show && t->tm_sec/10>=i)?ICE:LINE);
    }
    if (y>=120 && y<160) {
        static const char *week[]={"日","一","二","三","四","五","六"};
        if (w->valid && t->tm_sec%12>=8) {
            snprintf(tmp,sizeof(tmp),"%d/%d°C",w->low,w->high);
            text(10,137,tmp,&normal,SUN);
            snprintf(tmp,sizeof(tmp),"风速 %d km/h",w->wind);
            text(121,137,tmp,&normal,ICE);
        } else if (f->synced || w->setup) {
            snprintf(tmp,sizeof(tmp),"%02d月%02d日",t->tm_mon+1,t->tm_mday);
            text(13,137,tmp,&normal,WHITE);
            snprintf(tmp,sizeof(tmp),"星期%s",week[t->tm_wday]);
            text(108,137,tmp,&normal,ICE);
            snprintf(tmp,sizeof(tmp),"%04d",t->tm_year+1900);
            text(182,137,tmp,&normal,DIM);
        } else {
            text(69,137,w->online?"正在校时":"正在连接网络",&normal,DIM);
        }
        rect(9,154,222,1,LINE);
    }
    if(y>=152) {
        meter(178,w->temp,false,w->valid);
        meter(217,w->humidity,true,w->valid);
        astronaut(f->phase);
    }
}
