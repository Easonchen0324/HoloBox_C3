# HoloBox C3 · 厦门太空人天气时钟

适用于[合宙 CORE-ESP32-C3 外置 Flash 版](https://docs.openluat.com/esp32/esp32c3/board/)和下表所列的 ST7789 模组。界面参考[旋转太空人天气时钟](https://github.com/217heidai/AstronautsClock)，用 ESP-IDF 重新实现。下图由固件绘图代码生成，时间、日期、天气均为示例。

![表盘演示](docs/clock-preview.gif)

## 棱镜与裸屏方向

默认使用分光棱镜模式，裸屏上的画面会上下翻转。透过棱镜看，开机白框应四边完整，`HELLO C3` 在色条上方，表盘的厦门在左上角、太空人在右下角。直接看裸屏时，将 [lcd_test.c](main/lcd_test.c) 的 `HOLOBOX_PRISM_MODE` 改为 `0` 后重新编译烧录，改回 `1` 即可恢复棱镜模式。

## 第一次使用

1. 断电接线，首次完整烧录后看屏幕。启动先显示约一秒的 HELLO C3 色条测试图。
2. 未配网时，带“演示”标识的表盘显示约 6 秒，配网页面显示约 18 秒，循环切换。用手机连接热点 `HoloBox-C3`，输入屏幕上的八位随机密码。手机提示无互联网时保持连接。
3. 手机浏览器打开 [http://192.168.4.1](http://192.168.4.1)，填写家庭 2.4 GHz Wi-Fi 名称和密码。请使用 WPA2 或兼容模式，密码长度为 8 至 63 字节。设备将网络配置保存在本机 NVS 中，未启用 Flash 加密。
4. 取得 IP 后热点自动关闭。网络时间同步完成前表盘显示短横线。要换网络或修正已保存的错误密码，在正常运行时按住 BOOT 约三秒再松开。无需按复位键。

## 如何读表盘

- 24 小时制北京时间，秒数上方六段指示当前十秒区间。日期、星期、年份显示 8 秒，再显示当天最低和最高温及风速 4 秒。太空人每 12 秒转一圈。
- 下方显示厦门户外温度和相对湿度。天气数据来自 [Open-Meteo](https://open-meteo.com/)（[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)），使用市区参考坐标 24.48°N、118.09°E，数值四舍五入。每 15 分钟请求一次，失败后约 60 秒重试。
- 顶部绿色图标表示联网且天气获取成功。“校时”表示等待网络时间，“更新”表示首次请求中，“失败”表示暂未获取天气，“缓存”表示更新失败但保留旧数据，“离线”表示 Wi-Fi 已断开。断网后时钟继续走时，重启后需重新校时。

## 合宙开发板接屏

使用 1.54 英寸、240 × 240、8 针四线 SPI 的 ST7789 模组。拔掉 USB 后按丝印接线。为避开启动配置脚，飞线测试的 RES 和 CS 与定制 C3 主板 J2 不同。

| 屏幕丝印 | 合宙板引脚 | 用途 |
| --- | --- | --- |
| GND | GND | 共地 |
| VCC | 3.3V | 模组供电 |
| SCL / SCK | IO06 | SPI 时钟 |
| SDA / MOSI | IO07 | SPI 数据 |
| RES / RST | IO10 | 屏幕复位 |
| DC | IO04 | 数据与命令切换 |
| CS | IO03 | 片选 |
| BLK / BL | IO05 | 仅限高电平点亮的 3.3 V 逻辑输入 |

如果 BL 是背光供电端，不能用 IO05 直接供电。未确认时先留空，屏幕可能没有背光。

上电后应看到黑底白框、白色 `HELLO C3` 和从左到右的红、绿、蓝三段色条。图像只在启动时写入一次。串口出现 `ST7789 test image sent: HELLO C3` 表示主控已发送数据，断开屏幕也可能出现这行日志。测试图与引脚定义见 [main/lcd_test.c](main/lcd_test.c)。

## 原有任务

| FreeRTOS 任务 | 预期行为 |
| --- | --- |
| `hello` | 每秒打印一次，复位后计数从 1 重新开始 |
| `blink` | D4（GPIO12）亮 0.5 秒、灭 0.5 秒 |
| `breathe` | D5（GPIO13）渐亮 1.5 秒、渐暗 1.5 秒，使用 LEDC 定时器 0 和通道 0 |

两个板载灯均为高电平点亮。呼吸灯使用 5 kHz、12 位 PWM，每 20 ms 按平方曲线调整占空比，使暗部变化更平滑。任务实现见 [main/main.c](main/main.c)。

## 开发环境与板型

- 使用 ESP-IDF 5.4.2，目标为 `esp32c3`。工程默认配置见 [sdkconfig.defaults](sdkconfig.defaults)。
- 使用 1500 KiB 单应用分区和体积优化。旧版 1 MiB 应用分区放不下此固件，升级时须同时烧录新分区表。已有本地配置需要同步 `sdkconfig.defaults` 中的分区、优化、HTTP 头长度及两个 SNTP 服务器设置。
- Flash 按 4 MB、DIO、40 MHz 配置。合宙这款板在 DIO 模式下将 GPIO12 和 GPIO13 留给板载灯。请勿切换为 QIO。
- UART0（GPIO20、21）以 115200 波特输出日志，同时启用原生 USB Serial/JTAG（GPIO18、19）辅助输出。调试时保留这四个引脚。

## 编译和烧录

在 ESP-IDF 5.4.2 的 PowerShell 中进入仓库根目录，再运行以下命令。首次构建会自动生成本地 `sdkconfig` 和 `build/`。

```powershell
idf.py build
python -m serial.tools.list_ports -v
```

把下面的 `COMx` 换成接入开发板时新增的串口。烧录会覆盖板上原有的启动程序、分区表和应用。

```powershell
idf.py -p COMx flash monitor
```

若一直停在 Connecting，按住 BOOT，短按 RST，再松开 BOOT。按 `Ctrl+]` 退出监视器。

## 预期输出

```text
Hello World! ESP32-C3 FreeRTOS #1
Hello World! ESP32-C3 FreeRTOS #2
Hello World! ESP32-C3 FreeRTOS #3
```

## 绘图与验证

显示驱动和分块发送见 [lcd_test.c](main/lcd_test.c)，表盘布局见 [clock_ui.c](main/clock_ui.c)，联网和配网见 [weather.c](main/weather.c)。[clock_assets.h](main/clock_assets.h) 已包含字模和原创太空人图案，正常编译无需额外下载字体。

开发时可使用 [Noto Sans SC](https://fonts.google.com/noto/specimen/Noto+Sans+SC) Bold 字体文件和 Pillow，通过 `python tools/assets.py 字体路径` 重建资源。字体许可见 [OFL-SC.txt](OFL-SC.txt)。主机端可用 C 编译器编译 `tools/preview.c` 和 `main/clock_ui.c`，加入头文件路径 `main` 并输出到 `build/preview.exe`，再执行 `python tools/preview.py` 生成预览。预览使用同一套绘制代码，不验证硬件接线、色序或网络。

## 常见问题

- **切换 ESP-IDF 后提示 `Tool doesn't match supported version`**。从 5.3.4 切换到 5.4.2 后，旧构建目录可能仍引用 GCC 13.2.0。确认终端和 VS Code 使用同一套 5.4.2 环境，运行 `idf.py fullclean` 清理旧构建缓存，再运行 `idf.py build`。
- **怀疑板子重启**。观察串口计数是否回到 `#1`，同时检查启动日志中的复位原因。仅凭电脑端的重连提示无法判断板子重启。

## 迁移到 SuperMini

保留串口任务和 ESP32-C3 目标，先移除或改配两个板载灯任务。GPIO12、13 在其他 C3 板上可能连接 Flash，不能直接沿用。若使用原生 USB 下载和查看日志，请保留 GPIO18、19。在将 GPIO20 改作屏幕复位之前，先将主控制台切换到 USB Serial/JTAG。
