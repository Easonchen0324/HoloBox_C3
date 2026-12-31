#pragma once

#include "esp_err.h"
#include "clock_ui.h"

/** 上电后调用一次，占用 SPI2 并写入静态测试图。返回传输结果，无法检测屏幕是否接入。 */
esp_err_t lcd_test_show(void);
esp_err_t lcd_clock_draw(const clock_frame_t *frame, bool animation_only);
