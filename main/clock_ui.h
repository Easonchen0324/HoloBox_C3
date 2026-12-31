#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

/* 网络线程发布的完整快照，避免刷新到一半时变更数据。 */
typedef struct {
    int temp, humidity, code, low, high, wind;
    bool day, valid, stale, online, setup, failed;
    char password[9];  /* 本次临时热点密码，不含家庭 Wi-Fi 凭据。 */
} weather_t;

/* 同一帧的分块绘制共享时间和旋转相位。 */
typedef struct {
    weather_t weather;
    struct tm local;
    bool synced, portal;
    int phase;
} clock_frame_t;

#define CLOCK_SIZE 240
#define BLOCK_ROWS 8
void clock_render(const clock_frame_t *frame, int y, uint16_t pixels[][CLOCK_SIZE]);
