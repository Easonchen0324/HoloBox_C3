#include "weather.h"
#include "weather_data.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "lwip/sockets.h"
#include <stdio.h>
#include <string.h>

#define TAG "xiamen"
#define CONNECTED BIT0
#define LOST BIT1
#define RECONFIG BIT2
#define AP_NAME "HoloBox-C3"

/* 单个生产者发布天气快照。家庭 Wi-Fi 凭证只在配置队列与驱动之间传递。 */
static QueueHandle_t snapshots, credentials;
static EventGroupHandle_t events;
static httpd_handle_t server;
static const char url[] =
    "https://api.open-meteo.com/v1/forecast?latitude=24.48&longitude=118.09"
    "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
    "&daily=temperature_2m_max,temperature_2m_min&timezone=Asia%2FShanghai&forecast_days=1";

/* HTTP 分块传输可能跨多次回调，限制总长度并保留结尾的零字节。 */
typedef struct {
    char data[3072];
    size_t used;
    bool overflow;
} response_t;

static esp_err_t receive(esp_http_client_event_t *evt)
{
    response_t *r=evt->user_data;
    if (evt->event_id==HTTP_EVENT_ON_DATA && evt->data_len>0) {
        if ((size_t)evt->data_len >= sizeof(r->data)-r->used) {
            r->overflow=true;
            return ESP_FAIL;
        }
        memcpy(r->data+r->used,evt->data,evt->data_len);
        r->used+=evt->data_len;
    }
    return ESP_OK;
}

/* 校时成功后才发 HTTPS 请求，使用 ESP-IDF 内置 CA 校验证书。 */
static bool fetch(weather_t *w)
{
    static response_t body;
    memset(&body,0,sizeof(body));
    esp_http_client_config_t config={
        .url=url, .crt_bundle_attach=esp_crt_bundle_attach, .timeout_ms=10000,
        .event_handler=receive, .user_data=&body, .disable_auto_redirect=true,
    };
    esp_http_client_handle_t client=esp_http_client_init(&config);
    if (!client) return false;
    esp_err_t err=esp_http_client_perform(client);
    int status=esp_http_client_get_status_code(client);
    bool ok=err==ESP_OK && status==200 && !body.overflow && weather_parse(body.data,w);
    if (!ok) ESP_LOGW(TAG,"Weather unavailable (%s, HTTP %d)",esp_err_to_name(err),status);
    else ESP_LOGI(TAG,"Xiamen %d C, %d%% RH, WMO %d",w->temp,w->humidity,w->code);
    esp_http_client_cleanup(client);
    return ok;
}

/* 只接受发往本机临时热点的请求。 */
static bool from_ap(httpd_req_t *req)
{
    struct sockaddr_storage addr={0};
    socklen_t len=sizeof(addr);
    if (getsockname(httpd_req_to_sockfd(req),(struct sockaddr *)&addr,&len)!=0) return false;
    if (addr.ss_family==AF_INET)
        return ((struct sockaddr_in *)&addr)->sin_addr.s_addr==inet_addr("192.168.4.1");
#if CONFIG_LWIP_IPV6
    /* 双栈监听器可能将热点地址报告为映射后的 IPv6 地址。 */
    if (addr.ss_family==AF_INET6) {
        struct in6_addr ap6;
        return inet_pton(AF_INET6,"::ffff:192.168.4.1",&ap6)==1 &&
               !memcmp(&((struct sockaddr_in6 *)&addr)->sin6_addr,&ap6,sizeof(ap6));
    }
#endif
    return false;
}

static esp_err_t page(httpd_req_t *req)
{
    extern const char html[] asm("_binary_setup_html_start");
    if (!from_ap(req)) return httpd_resp_send_404(req);
    httpd_resp_set_type(req,"text/html; charset=utf-8");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req,html);
}

/* 仅接收 JSON 提交。HTTP 线程不阻塞等待 Wi-Fi，也不回显凭证。 */
static esp_err_t submit(httpd_req_t *req)
{
    char body[512], type[40];
    if (!from_ap(req)) return httpd_resp_send_404(req);
    if (!req->content_len || req->content_len>=sizeof(body) ||
        httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK ||
        strcmp(type,"application/json")!=0) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"JSON");
    size_t len=0;
    while(len<req->content_len) {
        int count=httpd_req_recv(req,body+len,req->content_len-len);
        if (count<=0) return ESP_FAIL;
        len+=count;
    }
    body[len]=0;
    cJSON *obj=cJSON_ParseWithOpts(body,NULL,true);
    const char *ssid=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,"ssid"));
    const char *pass=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,"pass"));
    bool ok=ssid && pass && strlen(ssid)>0 && strlen(ssid)<=32 &&
            strlen(pass)>=8 && strlen(pass)<=63;
    if (ok) {
        wifi_config_t cfg={0};
        memcpy(cfg.sta.ssid,ssid,strlen(ssid));
        memcpy(cfg.sta.password,pass,strlen(pass));
        cfg.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
        xQueueOverwrite(credentials,&cfg);
    }
    cJSON_Delete(obj);
    if (!ok) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid length");
    return httpd_resp_sendstr(req,"OK");
}

/* 没有凭证或长按 BOOT 时进入热点模式，每次启动使用新的随机密码。 */
static esp_err_t open_portal(weather_t *w)
{
    wifi_config_t ap={.ap={.ssid=AP_NAME,.channel=1,.max_connection=2,.authmode=WIFI_AUTH_WPA2_PSK}};
    snprintf(w->password,sizeof(w->password),"%08u",(unsigned)(esp_random()%100000000));
    memcpy(ap.ap.password,w->password,8);
    esp_err_t err=esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err!=ESP_OK) return err;
    err=esp_wifi_set_config(WIFI_IF_AP,&ap);
    if (err!=ESP_OK) return err;
    httpd_config_t config=HTTPD_DEFAULT_CONFIG();
    config.stack_size=6144;
    config.lru_purge_enable=true;
    err=httpd_start(&server,&config);
    if (err!=ESP_OK) return err;
    const httpd_uri_t home={.uri="/",.method=HTTP_GET,.handler=page};
    const httpd_uri_t wifi={.uri="/wifi",.method=HTTP_POST,.handler=submit};
    err=httpd_register_uri_handler(server,&home);
    if (err==ESP_OK) err=httpd_register_uri_handler(server,&wifi);
    if (err==ESP_OK) w->setup=true;
    return err;
}

/* Wi-Fi 回调只传递事件，重试与 HTTP 操作均在独立任务中处理。 */
static void link_change(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
    if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        xEventGroupClearBits(events,LOST);
        xEventGroupSetBits(events,CONNECTED);
    } else if (base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(events,CONNECTED);
        xEventGroupSetBits(events,LOST);
    }
}

/* 单线程管理连接和更新。断网保留最近天气，恢复后立即刷新。 */
static void network_task(void *arg)
{
    weather_t w={0};
    wifi_config_t cfg={0};
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA,&cfg));
    bool connect=cfg.sta.ssid[0]!=0;
    bool clock_started=false;
    int64_t retry=0, update=0;
    if (!connect) ESP_ERROR_CHECK(open_portal(&w));

    for (;;) {
        int64_t now=esp_timer_get_time()/1000000;
        EventBits_t flags=xEventGroupWaitBits(events,CONNECTED|LOST|RECONFIG,pdTRUE,pdFALSE,0);
        if ((flags&RECONFIG) && !w.setup) {
            connect=false;
            w.online=false;
            w.failed=false;
            esp_wifi_disconnect();
            ESP_ERROR_CHECK(open_portal(&w));
            flags=0;
        }
        if (flags&LOST) {
            w.online=false;
            w.failed=connect && w.setup;
            retry=now+6;
            update=0;
        }
        if ((flags&CONNECTED) && connect) {
            w.online=true;
            w.failed=false;
            if (w.setup) {
                httpd_stop(server);
                server=NULL;
                ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
                w.setup=false;
                memset(w.password,0,sizeof(w.password));
            }
            if (!clock_started) {
                esp_sntp_config_t sntp=ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
                    2, ESP_SNTP_SERVER_LIST("ntp.aliyun.com","ntp.tencent.com"));
                ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp));
                clock_started=true;
            } else {
                esp_netif_sntp_start();
            }
        }
        if (w.setup && xQueueReceive(credentials,&cfg,0)==pdTRUE) {
            esp_wifi_disconnect();
            ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg));
            connect=true;
            w.failed=false;
            retry=now;
        }
        if (connect && !w.online && now>=retry) {
            esp_wifi_connect();
            retry=now+20;
        }
        xQueueOverwrite(snapshots,&w);
        if (w.online && time(NULL)>1704067200 && now>=update) {
            bool ok=fetch(&w);
            w.stale=!ok && w.valid;
            w.failed=!ok;
            update=now+(ok?900:60);
            xQueueOverwrite(snapshots,&w);
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void weather_start(void)
{
    snapshots=xQueueCreate(1,sizeof(weather_t));
    credentials=xQueueCreate(1,sizeof(wifi_config_t));
    events=xEventGroupCreate();
    ESP_ERROR_CHECK(snapshots && credentials && events ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,link_change,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,link_change,NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(xTaskCreate(network_task,"weather",9216,NULL,3,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
}

weather_t weather_read(void)
{
    weather_t w={0};
    xQueuePeek(snapshots,&w,0);
    return w;
}

void weather_reconfigure(void)
{
    xEventGroupSetBits(events,RECONFIG);
}
