#include <stdio.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd_test.h"
#include "weather.h"
#include "esp_timer.h"
#include "sdkconfig.h"

/* 合宙外置 Flash 版在 DIO 模式下才将这两个引脚留给板载灯。 */
#if !CONFIG_ESPTOOLPY_FLASHMODE_DIO
#error "CORE-ESP32-C3 D4/D5 require DIO flash mode"
#endif

#define BLINK_LED_GPIO  GPIO_NUM_12  /* D4，高电平点亮。 */
#define BREATH_LED_GPIO GPIO_NUM_13  /* D5，高电平点亮。 */

/**
 * @brief 每秒向控制台打印一行，便于观察任务是否持续运行及开发板是否重启。
 * @param arg 未使用，创建时传入 NULL。
 * @return 任务常驻，不返回。
 */
static void hello_task(void *arg)
{
    (void)arg;
    unsigned long count = 0;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        printf("Hello World! ESP32-C3 FreeRTOS #%lu\n", ++count);
        /* 以计划唤醒时间为基准，避免串口打印耗时逐次累加到周期中。 */
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));
    }
}

/**
 * @brief 控制 D4 亮 500 ms、灭 500 ms，每秒闪烁一次。
 * @param arg 未使用，创建时传入 NULL。
 * @return 任务常驻，独占 GPIO12。
 */
static void blink_task(void *arg)
{
    (void)arg;
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << BLINK_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&config));

    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        ESP_ERROR_CHECK(gpio_set_level(BLINK_LED_GPIO, 1));
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(500));
        ESP_ERROR_CHECK(gpio_set_level(BLINK_LED_GPIO, 0));
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(500));
    }
}

/**
 * @brief 用 LEDC 驱动 D5 呼吸灯，渐亮和渐暗各用 1.5 秒。
 * @param arg 未使用，创建时传入 NULL。
 * @return 任务常驻，独占 GPIO13、LEDC 定时器 0 和通道 0。
 */
static void breathe_task(void *arg)
{
    (void)arg;
    /* PWM 由硬件持续输出，任务只需每 20 ms 调整一次亮度。 */
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_12_BIT,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = BREATH_LED_GPIO,
        .speed_mode = timer.speed_mode,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = timer.timer_num,
        .duty = 0,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ESP_ERROR_CHECK(ledc_channel_config(&channel));

    const unsigned steps = 75;  /* 每个半周期为 75 × 20 ms。 */
    const unsigned max_duty = (1U << timer.duty_resolution) - 1U;
    TickType_t last_wake = xTaskGetTickCount();
    for (unsigned phase = 0; ; phase = (phase + 1) % (2 * steps)) {
        const unsigned level = phase <= steps ? phase : 2 * steps - phase;
        /* 用平方曲线减小暗部的亮度跳变，避免刚点亮时显得突兀。 */
        const unsigned duty = max_duty * level * level / (steps * steps);
        ESP_ERROR_CHECK(ledc_set_duty(channel.speed_mode, channel.channel, duty));
        ESP_ERROR_CHECK(ledc_update_duty(channel.speed_mode, channel.channel));
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(20));
    }
}

/** 与网络任务分开运行。按住 BOOT 三秒可以重新配置 Wi-Fi，无需清除 Flash。 */
static void clock_task(void *arg)
{
    const gpio_config_t boot = {
        .pin_bit_mask=1ULL << GPIO_NUM_9, .mode=GPIO_MODE_INPUT,
        .pull_up_en=GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&boot));
    int64_t pressed=-1, last=-1, start=esp_timer_get_time();
    bool previous_portal=false;
    TickType_t wake=xTaskGetTickCount();
    for (;;) {
        int64_t us=esp_timer_get_time()-start;
        if (gpio_get_level(GPIO_NUM_9)) pressed=-1;
        else if (pressed==-1) pressed=us;
        else if (pressed>=0 && us-pressed>=3000000) {
            weather_reconfigure();
            pressed=-2;
        }
        clock_frame_t frame={.weather=weather_read(), .phase=(us/100000)%120};
        time_t now=time(NULL);
        frame.synced=now>1704067200;
        if (frame.weather.setup) {
            /* 未配网时先展示带“演示”标识的表盘，再轮换热点说明。 */
            frame.portal=frame.weather.failed || (us/1000000)%24>=6;
            frame.weather.temp=28;
            frame.weather.humidity=78;
            frame.weather.code=2;
            frame.weather.low=24;
            frame.weather.high=31;
            frame.weather.wind=15;
            frame.weather.day=true;
            frame.weather.valid=true;
            if (!frame.synced) now=1781749716+us/1000000;
        }
        localtime_r(&now,&frame.local);
        bool full=last!=us/1000000 || previous_portal!=frame.portal;
        if (full || !frame.portal) {
            esp_err_t err=lcd_clock_draw(&frame,!full);
            if (err!=ESP_OK) printf("LCD: %s\n",esp_err_to_name(err));
        }
        previous_portal=frame.portal;
        last=us/1000000;
        xTaskDelayUntil(&wake,pdMS_TO_TICKS(100));
    }
}

/** 启动串口、双灯、联网与显示任务。保留一秒开机测试图便于首次接线检查。 */
void app_main(void)
{
    /* ESP-IDF 的栈大小单位为字节，为 printf 预留 4096 字节栈空间。 */
    if (xTaskCreate(hello_task, "hello", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        printf("Failed to create hello task\n");
    }

    /* 两个灯任务各预留 3072 字节栈，用于驱动初始化和周期控制。 */
    if (xTaskCreate(blink_task, "blink", 3072, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        printf("Failed to create blink task\n");
    }
    if (xTaskCreate(breathe_task, "breathe", 3072, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        printf("Failed to create breathe task\n");
    }

    esp_err_t err = lcd_test_show();
    if (err == ESP_OK) {
        printf("ST7789 test image sent: HELLO C3\n");
        setenv("TZ","CST-8",1);
        tzset();
        weather_start();
        vTaskDelay(pdMS_TO_TICKS(1000));
        ESP_ERROR_CHECK(xTaskCreate(clock_task,"clock",5120,NULL,2,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    } else {
        printf("ST7789 test failed: %s\n", esp_err_to_name(err));
    }
}
