# HoloBox C3 · FreeRTOS 串口打印与板载灯

这是 HoloBox 在 ESP32-C3 上的起始工程。用一根 USB 数据线连接[合宙 CORE-ESP32-C3 外置 Flash 版](https://docs.openluat.com/esp32/esp32c3/board/)，即可观察三个 FreeRTOS 任务的运行情况。当前版本无需外接屏幕、传感器或网络，也没有实现 Wi-Fi 重连。

| FreeRTOS 任务 | 预期行为 |
| --- | --- |
| `hello` | 每秒打印一次，复位后计数从 1 重新开始 |
| `blink` | D4（GPIO12）亮 0.5 秒、灭 0.5 秒 |
| `breathe` | D5（GPIO13）渐亮 1.5 秒、渐暗 1.5 秒，使用 LEDC 定时器 0 和通道 0 |

两个板载灯均为高电平点亮。呼吸灯使用 5 kHz、12 位 PWM，每 20 ms 按平方曲线调整占空比，使暗部变化更平滑。任务实现见 [main/main.c](main/main.c)。

## 开发环境与板型

- 使用 ESP-IDF 5.4.2，目标为 `esp32c3`。工程默认配置见 [sdkconfig.defaults](sdkconfig.defaults)。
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

## 常见问题

- **切换 ESP-IDF 后提示 `Tool doesn't match supported version`**。从 5.3.4 切换到 5.4.2 后，旧构建目录可能仍引用 GCC 13.2.0。确认终端和 VS Code 使用同一套 5.4.2 环境，运行 `idf.py fullclean` 清理旧构建缓存，再运行 `idf.py build`。
- **怀疑板子重启**。观察串口计数是否回到 `#1`，同时检查启动日志中的复位原因。仅凭电脑端的重连提示无法判断板子重启。

## 迁移到 SuperMini

保留串口任务和 ESP32-C3 目标，先移除或改配两个板载灯任务。GPIO12、13 在其他 C3 板上可能连接 Flash，不能直接沿用。若使用原生 USB 下载和查看日志，请保留 GPIO18、19。在将 GPIO20 改作屏幕复位之前，先将主控制台切换到 USB Serial/JTAG。
