#include "bsp_display.h"
#include "config.h"

#include <cstring>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_disp";

#define LCD_H_RES 240
#define LCD_V_RES 135
#define LCD_OFFSET_X 40
#define LCD_OFFSET_Y 53
#define LCD_DRAW_BUF_LINES 20

static esp_lcd_panel_handle_t s_panel = nullptr;
static lv_display_t *s_disp = nullptr;

static bool on_color_trans_done(esp_lcd_panel_io_handle_t io,
                               esp_lcd_panel_io_event_data_t *edata,
                               void *user_ctx) {
    (void)io; (void)edata;
    lv_display_flush_ready(static_cast<lv_display_t *>(user_ctx));
    return false;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
    esp_lcd_panel_draw_bitmap(s_panel, area->x1, area->y1,
                              area->x2 + 1, area->y2 + 1, px);
}

static void tick_cb(void *arg) { (void)arg; lv_tick_inc(5); }

static void lvgl_task(void *arg) {
    (void)arg;
    for (;;) { lv_timer_handler(); vTaskDelay(pdMS_TO_TICKS(5)); }
}

// Paint one full screen using a single horizontal line buffer (low RAM).
static void paint_full(uint16_t color) {
    static uint16_t line[LCD_H_RES];
    for (int x = 0; x < LCD_H_RES; ++x) line[x] = color;
    for (int y = 0; y < LCD_V_RES; ++y) {
        esp_lcd_panel_draw_bitmap(s_panel, 0, y, LCD_H_RES, y + 1, line);
    }
}

lv_display_t *bsp_display_init(void) {
    spi_bus_config_t buscfg = {};
    buscfg.mosi_io_num = DISPLAY_SPI_MOSI_PIN;
    buscfg.miso_io_num = GPIO_NUM_NC;
    buscfg.sclk_io_num = DISPLAY_SPI_SCLK_PIN;
    buscfg.quadwp_io_num = GPIO_NUM_NC;
    buscfg.quadhd_io_num = GPIO_NUM_NC;
    buscfg.max_transfer_sz = LCD_H_RES * LCD_DRAW_BUF_LINES * sizeof(uint16_t);
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_panel_io_spi_config_t io_config = {};
    io_config.cs_gpio_num = DISPLAY_SPI_CS_PIN;
    io_config.dc_gpio_num = DISPLAY_DC_PIN;
    io_config.spi_mode = 0;
    io_config.pclk_hz = 40 * 1000 * 1000;
    io_config.trans_queue_depth = 10;
    io_config.lcd_cmd_bits = 8;
    io_config.lcd_param_bits = 8;
    io_config.flags.sio_mode = 1;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &io_config, &io));

    esp_lcd_panel_dev_config_t pc = {};
    pc.reset_gpio_num = DISPLAY_RST_PIN;
    pc.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    pc.bits_per_pixel = 16;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &pc, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(s_panel, true, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel, LCD_OFFSET_X, LCD_OFFSET_Y));

    // Backlight: high-active on GPIO38 (official board uses 256Hz PWM, but
    // a solid GPIO high is 100% duty and is enough to verify the panel).
    gpio_config_t bl = {};
    bl.pin_bit_mask = 1ULL << DISPLAY_BACKLIGHT_PIN;
    bl.mode = GPIO_MODE_OUTPUT;
    gpio_config(&bl);
    gpio_set_level(DISPLAY_BACKLIGHT_PIN, 1);

    // ST7789 powers up with display output OFF. Match the official BSP:
    // paint a white frame first, then explicitly turn the panel on.
    paint_full(0xFFFF);
    esp_err_t de = esp_lcd_panel_disp_on_off(s_panel, true);
    if (de == ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "disp_on_off unsupported, assuming ON");
    } else {
        ESP_ERROR_CHECK(de);
    }
    ESP_LOGI(TAG, "panel initialized and display ON");

    lv_init();
    s_disp = lv_display_create(LCD_H_RES, LCD_V_RES);
    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);

    size_t bytes = LCD_H_RES * LCD_DRAW_BUF_LINES * sizeof(uint16_t);
    void *buf = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(buf);
    lv_display_set_buffers(s_disp, buf, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_disp, flush_cb);

    esp_lcd_panel_io_callbacks_t cbs = {};
    cbs.on_color_trans_done = on_color_trans_done;
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io, &cbs, s_disp));

    esp_timer_create_args_t ta = {};
    ta.callback = tick_cb;
    ta.name = "lv_tick";
    esp_timer_handle_t tt = nullptr;
    ESP_ERROR_CHECK(esp_timer_create(&ta, &tt));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tt, 5000));

    // LVGL 9 rendering + std::string terminal formatting needs more stack.
    xTaskCreatePinnedToCore(lvgl_task, "lvgl", 8192, nullptr, 2, nullptr, 0);
    ESP_LOGI(TAG, "display ready");
    return s_disp;
}
