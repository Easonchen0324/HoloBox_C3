#include "lcd_test.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* 合宙 CORE-ESP32-C3 飞线版。避开启动配置脚 GPIO2、8、9 和下载串口。 */
#define LCD_SCL GPIO_NUM_6
#define LCD_SDA GPIO_NUM_7
#define LCD_RST GPIO_NUM_10
#define LCD_DC  GPIO_NUM_4
#define LCD_CS  GPIO_NUM_3
#define LCD_BLK GPIO_NUM_5  /* 仅接自带驱动的高电平背光控制输入。 */

/* 240×240 RGB565，每次传 8 行，单块占 3840 字节。 */
#define LCD_SIZE 240
#define STRIP_ROWS 8

/* 1 为棱镜上下反射补偿，0 为裸屏直视。两个模式都保留左右方向。 */
#define HOLOBOX_PRISM_MODE 1
/* 模组正向使用 ST7789 的前 240 行，翻转后可视窗口从第 80 行开始。 */
#define LCD_PRISM_Y_GAP (320 - LCD_SIZE)

static DMA_ATTR uint16_t strip[STRIP_ROWS][LCD_SIZE];
static esp_lcd_panel_io_handle_t io;
static esp_lcd_panel_handle_t panel;
_Static_assert(LCD_SIZE==CLOCK_SIZE && STRIP_ROWS==BLOCK_ROWS, "LCD geometry mismatch");

/* HELLO C3 的 5×7 点阵，每行低五位由左至右，高位在左。 */
static const uint8_t message[][7] = {
    {17, 17, 17, 31, 17, 17, 17},
    {31, 16, 16, 30, 16, 16, 31},
    {16, 16, 16, 16, 16, 16, 31},
    {16, 16, 16, 16, 16, 16, 31},
    {14, 17, 17, 17, 17, 17, 14},
    {0},
    {14, 17, 16, 16, 16, 17, 14},
    {30, 1, 1, 14, 1, 1, 30},
};

/**
 * @brief 根据屏幕坐标生成白框、文字和 RGB 色条，用于检查裁切、方向和色序。
 * @param x 列坐标，0 至 239。
 * @param y 行坐标，0 至 239。
 * @return RGB565 像素值。
 */
static uint16_t test_pixel(int x, int y)
{
    if (x < 2 || y < 2 || x >= LCD_SIZE - 2 || y >= LCD_SIZE - 2) {
        return 0xffff;
    }

    /* 字形放大四倍，字距一列，整行宽 (8 × 6 - 1) × 4 = 188 像素。 */
    if (x >= 26 && x < 214 && y >= 82 && y < 110) {
        int col = (x - 26) / 4;
        int row = (y - 82) / 4;
        if (message[col / 6][row] & (0x10 >> (col % 6))) {
            return 0xffff;
        }
    }
    if (x >= 30 && x < 210 && y >= 134 && y < 158) {
        return x < 90 ? 0xf800 : (x < 150 ? 0x07e0 : 0x001f);
    }
    return 0x0000;
}

/**
 * @brief 初始化 SPI2 和 ST7789，写完画面再开启背光，屏幕自行保持显示。
 * @return ESP_OK 表示写入完成，出错返回首个驱动错误。仅在启动时调用一次。
 */
esp_err_t lcd_test_show(void)
{
    const char *tag = "lcd_test";
    const gpio_config_t backlight = {
        .pin_bit_mask = 1ULL << LCD_BLK,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&backlight), tag, "BLK");
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_BLK, 0), tag, "backlight off");

    const spi_bus_config_t bus = {
        .sclk_io_num = LCD_SCL,
        .mosi_io_num = LCD_SDA,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof(strip),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), tag, "SPI2");

    const esp_lcd_panel_io_spi_config_t spi = {
        .dc_gpio_num = LCD_DC,
        .cs_gpio_num = LCD_CS,
        .pclk_hz = 20 * 1000 * 1000,  /* 飞线测试先用 20 MHz。 */
        .spi_mode = 0,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .trans_queue_depth = 1,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &spi, &io), tag, "panel IO");

    const esp_lcd_panel_dev_config_t config = {
        .reset_gpio_num = LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &config, &panel), tag, "ST7789");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), tag, "reset");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), tag, "init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, true), tag, "invert");

#if HOLOBOX_PRISM_MODE
    /* 首帧前统一调整扫描方向和行起点，测试图、配网、表盘和局部动画共用逻辑坐标。 */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, false, true), tag, "mirror Y");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_set_gap(panel, 0, LCD_PRISM_Y_GAP), tag, "prism offset");
#endif

    for (int y = 0; y < LCD_SIZE; y += STRIP_ROWS) {
        for (int row = 0; row < STRIP_ROWS; ++row) {
            for (int x = 0; x < LCD_SIZE; ++x) {
                /* ST7789 默认先接收 RGB565 的高字节。 */
                strip[row][x] = __builtin_bswap16(test_pixel(x, y + row));
            }
        }
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_SIZE, y + STRIP_ROWS, strip),
                            tag, "draw");
        /* 无命令的同步传输等待 DMA 读完缓冲区，再填下一块。 */
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, -1, NULL, 0), tag, "wait DMA");
    }
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), tag, "display on");
    return gpio_set_level(LCD_BLK, 1);
}

/** 仅显示任务调用。动画帧只发右下角，秒变化或页面切换时更新全屏。 */
esp_err_t lcd_clock_draw(const clock_frame_t *frame, bool animation_only)
{
    const int left=animation_only?152:0;
    for (int y=animation_only?152:0; y<LCD_SIZE; y+=STRIP_ROWS) {
        clock_render(frame,y,strip);
        /* 就地压紧矩形并交换字节序。每个目标地址都在对应的源像素之前或相同。 */
        uint16_t *dst=(uint16_t *)strip;
        for (int row=0; row<STRIP_ROWS; row++)
            for (int x=left; x<LCD_SIZE; x++)
                *dst++=__builtin_bswap16(strip[row][x]);
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(panel,left,y,LCD_SIZE,y+STRIP_ROWS,strip),
                            "clock","draw");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io,-1,NULL,0),"clock","wait DMA");
    }
    return ESP_OK;
}
