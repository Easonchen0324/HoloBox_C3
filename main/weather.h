#pragma once
#include "clock_ui.h"

/* 启动一次联网任务，之后显示任务通过 weather_read 取得一致的快照。 */
void weather_start(void);
void weather_reconfigure(void);
weather_t weather_read(void);
