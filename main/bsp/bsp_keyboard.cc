#include "bsp_keyboard.h"
#include "config.h"
#include "tca8418_keyboard.h"

#include "driver/i2c_master.h"
#include "esp_log.h"

void bsp_keyboard_init(std::function<void(const KeyEvent &)> on_event) {
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = AUDIO_CODEC_I2C_SDA_PIN;
    cfg.scl_io_num = AUDIO_CODEC_I2C_SCL_PIN;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;

    i2c_master_bus_handle_t bus = nullptr;
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));

    auto *kb = new Tca8418Keyboard(bus, KEYBOARD_TCA8418_ADDR, KEYBOARD_INT_PIN);
    kb->Initialize();
    kb->SetKeyEventCallback([cb = std::move(on_event)](const KeyEvent &e) {
        if (cb) cb(e);
    });
    ESP_LOGI("bsp_kb", "keyboard ready");
}
