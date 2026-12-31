#include "weather_data.h"
#include "cJSON.h"
#include <math.h>

/* 拒绝缺字段、无效湿度和异常温度，解析失败时保留上一份有效快照。 */
static bool number(cJSON *obj, const char *key, bool daily, int min, int max, int *value)
{
    cJSON *item=cJSON_GetObjectItemCaseSensitive(obj,key);
    if (daily) item=cJSON_GetArrayItem(item,0);
    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) ||
        item->valuedouble<min || item->valuedouble>max) return false;
    *value=(int)lround(item->valuedouble);
    return true;
}

bool weather_parse(const char *json, weather_t *w)
{
    cJSON *root=cJSON_ParseWithOpts(json,NULL,true);
    if (!root) return false;
    cJSON *now=cJSON_GetObjectItemCaseSensitive(root,"current");
    cJSON *daily=cJSON_GetObjectItemCaseSensitive(root,"daily");
    weather_t next=*w;
    int day;
    bool ok=number(now,"temperature_2m",false,-80,65,&next.temp)
        && number(now,"relative_humidity_2m",false,0,100,&next.humidity)
        && number(now,"weather_code",false,0,99,&next.code)
        && number(now,"wind_speed_10m",false,0,500,&next.wind)
        && number(now,"is_day",false,0,1,&day)
        && number(daily,"temperature_2m_min",true,-80,65,&next.low)
        && number(daily,"temperature_2m_max",true,-80,65,&next.high)
        && next.low<=next.high;
    if (ok) {
        next.day=day;
        next.valid=true;
        next.stale=false;
        *w=next;
    }
    cJSON_Delete(root);
    return ok;
}
