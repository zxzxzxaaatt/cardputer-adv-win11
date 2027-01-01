#include "bsp_display.h"
#include "bsp_keyboard.h"
#include "net/net_wifi.h"
#include "storage/sd_card.h"
#include "ui_shell.h"

#include <cstdlib>
#include <ctime>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "win11_main";

// GO / BOOT button on GPIO0: short press returns to desktop.
static void go_button_task(void *arg) {
    (void)arg;
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << 0;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&io);

    bool last = true;
    for (;;) {
        bool level = gpio_get_level(GPIO_NUM_0) != 0;
        if (last && !level) {
            vTaskDelay(pdMS_TO_TICKS(50));
            if (gpio_get_level(GPIO_NUM_0) == 0) {
                ESP_LOGI(TAG, "GO pressed -> home");
                win11::go_home();
                while (gpio_get_level(GPIO_NUM_0) == 0) {
                    vTaskDelay(pdMS_TO_TICKS(20));
                }
            }
        }
        last = level;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

extern "C" void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    setenv("TZ", "CST-8", 1);
    tzset();

    ESP_LOGI(TAG, "Cardputer Win11 desktop starting");
    bsp_display_init();
    win11::start();
    bsp_keyboard_init([](const KeyEvent &e) { win11::on_key(e); });

    // WiFi is non-blocking: saved network connects + SNTP, else AP setup.
    win11::net_init();

    // MicroSD mounts in a background task (no card is non-fatal).
    win11::sd_init();

    xTaskCreatePinnedToCore(go_button_task, "go_btn", 2048, nullptr, 3, nullptr, 0);
}
