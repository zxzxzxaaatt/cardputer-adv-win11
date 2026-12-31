#include "tca8418_keyboard.h"
#include <esp_log.h>

#define TAG "TCA8418"

#define TCA8418_REG_GPIO_INT_EN_1   0x1A
#define TCA8418_REG_GPIO_INT_EN_2   0x1B
#define TCA8418_REG_GPIO_INT_EN_3   0x1C
#define TCA8418_REG_GPIO_DAT_STAT_1 0x14
#define TCA8418_REG_GPIO_DAT_STAT_2 0x15
#define TCA8418_REG_GPIO_DAT_STAT_3 0x16
#define TCA8418_REG_GPIO_DAT_OUT_1  0x17
#define TCA8418_REG_GPIO_DAT_OUT_2  0x18
#define TCA8418_REG_GPIO_DAT_OUT_3  0x19
#define TCA8418_REG_GPIO_INT_LVL_1  0x20
#define TCA8418_REG_GPIO_INT_LVL_2  0x21
#define TCA8418_REG_GPIO_INT_LVL_3  0x22
#define TCA8418_REG_DEBOUNCE_DIS_1  0x29
#define TCA8418_REG_DEBOUNCE_DIS_2  0x2A
#define TCA8418_REG_DEBOUNCE_DIS_3  0x2B
#define TCA8418_REG_GPIO_PULL_1     0x2C
#define TCA8418_REG_GPIO_PULL_2     0x2D
#define TCA8418_REG_GPIO_PULL_3     0x2E

#define TCA8418_CFG_AI              0x80
#define TCA8418_CFG_GPI_E_CFG       0x40
#define TCA8418_CFG_OVR_FLOW_M      0x20
#define TCA8418_CFG_INT_CFG         0x10
#define TCA8418_CFG_OVR_FLOW_IEN    0x08
#define TCA8418_CFG_K_LCK_IEN       0x04
#define TCA8418_CFG_GPI_IEN         0x02

#define TCA8418_INT_STAT_CAD_INT    0x10
#define TCA8418_INT_STAT_OVR_FLOW   0x08
#define TCA8418_INT_STAT_K_LCK_INT  0x04
#define TCA8418_INT_STAT_GPI_INT    0x02
#define TCA8418_INT_STAT_K_INT      0x01

struct KeyValue {
    const char* normal;
    uint8_t normal_code;
    const char* shifted;
    uint8_t shifted_code;
};

// Punctuation that is easy to mangle in transport is written as hex escapes.
static const KeyValue KEY_MAP[4][14] = {
    {{"\x60", KC_GRAVE, "\x7e", KC_GRAVE},
     {"1", KC_1, "!", KC_1}, {"2", KC_2, "@", KC_2}, {"3", KC_3, "#", KC_3},
     {"4", KC_4, "$", KC_4}, {"5", KC_5, "%", KC_5}, {"6", KC_6, "^", KC_6},
     {"7", KC_7, "&", KC_7}, {"8", KC_8, "*", KC_8}, {"9", KC_9, "(", KC_9},
     {"0", KC_0, ")", KC_0}, {"-", KC_MINUS, "_", KC_MINUS},
     {"=", KC_EQUAL, "+", KC_EQUAL}, {"", KC_BACKSPACE, "", KC_BACKSPACE}},
    {{"", KC_TAB, "", KC_TAB},
     {"q", KC_Q, "Q", KC_Q}, {"w", KC_W, "W", KC_W}, {"e", KC_E, "E", KC_E},
     {"r", KC_R, "R", KC_R}, {"t", KC_T, "T", KC_T}, {"y", KC_Y, "Y", KC_Y},
     {"u", KC_U, "U", KC_U}, {"i", KC_I, "I", KC_I}, {"o", KC_O, "O", KC_O},
     {"p", KC_P, "P", KC_P}, {"[", KC_LBRACKET, "{", KC_LBRACKET},
     {"]", KC_RBRACKET, "}", KC_RBRACKET}, {"", KC_BACKSLASH, "", KC_BACKSLASH}},
    {{"", KC_LSHIFT, "", KC_LSHIFT},
     {"", KC_CAPSLOCK, "", KC_CAPSLOCK},
     {"a", KC_A, "A", KC_A}, {"s", KC_S, "S", KC_S}, {"d", KC_D, "D", KC_D},
     {"f", KC_F, "F", KC_F}, {"g", KC_G, "G", KC_G}, {"h", KC_H, "H", KC_H},
     {"j", KC_J, "J", KC_J}, {"k", KC_K, "K", KC_K}, {"l", KC_L, "L", KC_L},
     {"\x3b", KC_SEMICOLON, "\x3a", KC_SEMICOLON},
     {"\x27", KC_APOSTROPHE, "\x22", KC_APOSTROPHE},
     {"", KC_ENTER, "", KC_ENTER}},
    {{"", KC_LCTRL, "", KC_LCTRL},
     {"", KC_LOPT, "", KC_LOPT}, {"", KC_LALT, "", KC_LALT},
     {"z", KC_Z, "Z", KC_Z}, {"x", KC_X, "X", KC_X}, {"c", KC_C, "C", KC_C},
     {"v", KC_V, "V", KC_V}, {"b", KC_B, "B", KC_B}, {"n", KC_N, "N", KC_N},
     {"m", KC_M, "M", KC_M}, {",", KC_COMMA, "<", KC_COMMA},
     {".", KC_DOT, ">", KC_DOT}, {"/", KC_SLASH, "?", KC_SLASH},
     {" ", KC_SPACE, " ", KC_SPACE}}
};

static inline bool RemapRawKeyToLogical(uint8_t& row, uint8_t& col) {
    if (row >= 7 || col >= 8) return false;
    uint8_t mapped_col = (row * 2) + ((col > 3) ? 1 : 0);
    uint8_t mapped_row = (col + 4) % 4;
    row = mapped_row;
    col = mapped_col;
    return true;
}

static inline uint64_t LogicalKeyMask(uint8_t row, uint8_t col) {
    uint8_t idx = (row * 14) + col;
    if (idx >= 64) return 0;
    return 1ULL << idx;
}

Tca8418Keyboard::Tca8418Keyboard(i2c_master_bus_handle_t i2c_bus, uint8_t addr, gpio_num_t int_pin)
    : I2cDevice(i2c_bus, addr), int_pin_(int_pin) {}

Tca8418Keyboard::~Tca8418Keyboard() {
    if (task_handle_) { vTaskDelete(task_handle_); task_handle_ = nullptr; }
    gpio_isr_handler_remove(int_pin_);
}

void Tca8418Keyboard::Initialize() {
    ESP_LOGI(TAG, "Initializing TCA8418 keyboard");
    ConfigureMatrix();
    FlushEvents();
    EnableInterrupts();

    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_ANYEDGE;
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pin_bit_mask = (1ULL << int_pin_);
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&io_conf);

    gpio_install_isr_service(0);
    gpio_isr_handler_add(int_pin_, GpioIsrHandler, this);
    xTaskCreate(KeyboardTask, "keyboard_task", 4096, this, 5, &task_handle_);
    ESP_LOGI(TAG, "TCA8418 keyboard initialized");
}

void Tca8418Keyboard::ConfigureMatrix() {
    WriteReg(TCA8418_REG_KP_GPIO_1, 0x7F);
    WriteReg(TCA8418_REG_KP_GPIO_2, 0xFF);
    WriteReg(TCA8418_REG_KP_GPIO_3, 0x00);
}

void Tca8418Keyboard::EnableInterrupts() {
    uint8_t cfg = TCA8418_CFG_KE_IEN | TCA8418_CFG_OVR_FLOW_M | TCA8418_CFG_INT_CFG;
    WriteReg(TCA8418_REG_CFG, cfg);
}

void Tca8418Keyboard::FlushEvents() {
    uint8_t event;
    int count = 0;
    while ((event = GetEvent()) != 0 && count < 10) count++;
    WriteReg(TCA8418_REG_INT_STAT, 0x1F);
}

uint8_t Tca8418Keyboard::GetEvent() { return ReadReg(TCA8418_REG_KEY_EVENT_A); }

void Tca8418Keyboard::UpdateModifierState(uint8_t row, uint8_t col, bool pressed) {
    if (row == 2 && col == 0) {
        if (pressed) modifier_mask_ |= KEY_MOD_SHIFT; else modifier_mask_ &= ~KEY_MOD_SHIFT;
    } else if (row == 3 && col == 0) {
        if (pressed) modifier_mask_ |= KEY_MOD_CTRL; else modifier_mask_ &= ~KEY_MOD_CTRL;
    } else if (row == 3 && col == 2) {
        if (pressed) modifier_mask_ |= KEY_MOD_ALT; else modifier_mask_ &= ~KEY_MOD_ALT;
    } else if (row == 3 && col == 1) {
        if (pressed) modifier_mask_ |= KEY_MOD_OPT; else modifier_mask_ &= ~KEY_MOD_OPT;
    } else if (row == 2 && col == 1 && pressed) {
        caps_lock_on_ = !caps_lock_on_;
    }
}

LegacyKeyCode Tca8418Keyboard::MapLegacyKeyCode(uint8_t row, uint8_t col) {
    if (row == 2 && col == 11) return KEY_UP;
    if (row == 3 && col == 11) return KEY_DOWN;
    if (row == 3 && col == 10) return KEY_LEFT;
    if (row == 3 && col == 12) return KEY_RIGHT;
    if (row == 2 && col == 13) return KEY_ENTER;
    return KEY_OTHER;
}

KeyEvent Tca8418Keyboard::MapKeyEvent(uint8_t row, uint8_t col, bool pressed) {
    KeyEvent event;
    event.pressed = pressed;
    event.is_modifier = false;
    event.key_code = KC_NONE;
    event.key_char = "";
    if (row >= 4 || col >= 14) return event;

    const KeyValue& kv = KEY_MAP[row][col];
    event.key_code = kv.normal_code;

    if (event.key_code == KC_LSHIFT || event.key_code == KC_LCTRL ||
        event.key_code == KC_LALT || event.key_code == KC_LOPT ||
        event.key_code == KC_CAPSLOCK) {
        event.is_modifier = true;
        event.key_char = "";
        return event;
    }

    bool use_shifted = false;
    bool is_letter = (event.key_code >= KC_A && event.key_code <= KC_Z);
    if (is_letter) {
        bool shift = (modifier_mask_ & KEY_MOD_SHIFT) != 0;
        use_shifted = shift != caps_lock_on_;
    } else {
        use_shifted = (modifier_mask_ & KEY_MOD_SHIFT) != 0;
    }
    event.key_char = use_shifted ? kv.shifted : kv.normal;
    return event;
}

void IRAM_ATTR Tca8418Keyboard::GpioIsrHandler(void* arg) {
    Tca8418Keyboard* kb = static_cast<Tca8418Keyboard*>(arg);
    kb->isr_flag_ = true;
    BaseType_t hpw = pdFALSE;
    if (kb->task_handle_) vTaskNotifyGiveFromISR(kb->task_handle_, &hpw);
    portYIELD_FROM_ISR(hpw);
}

void Tca8418Keyboard::KeyboardTask(void* arg) {
    Tca8418Keyboard* kb = static_cast<Tca8418Keyboard*>(arg);
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(5));

        for (int guard = 0; guard < 128; guard++) {
            uint8_t int_stat = kb->ReadReg(TCA8418_REG_INT_STAT);
            if ((int_stat & TCA8418_INT_STAT_K_INT) == 0) {
                kb->isr_flag_ = false;
                break;
            }
            uint8_t event = kb->GetEvent();
            if (event == 0) {
                kb->WriteReg(TCA8418_REG_INT_STAT, 0x1F);
                vTaskDelay(pdMS_TO_TICKS(1));
                continue;
            }
            bool pressed = (event & 0x80) != 0;
            uint8_t key_code = event & 0x7F;
            if (key_code == 0) continue;

            uint8_t raw_row = (key_code - 1) / 10;
            uint8_t raw_col = (key_code - 1) % 10;
            uint8_t row = raw_row, col = raw_col;
            if (!RemapRawKeyToLogical(row, col)) continue;

            const uint64_t mask = LogicalKeyMask(row, col);
            if (mask != 0) {
                bool was = (kb->key_state_mask_ & mask) != 0;
                if (pressed == was) continue;
                if (pressed) kb->key_state_mask_ |= mask;
                else kb->key_state_mask_ &= ~mask;
            }

            kb->UpdateModifierState(row, col, pressed);
            if (kb->key_event_callback_) {
                kb->key_event_callback_(kb->MapKeyEvent(row, col, pressed));
            }
            if (pressed && kb->key_callback_) {
                LegacyKeyCode mk = kb->MapLegacyKeyCode(row, col);
                if (mk != KEY_OTHER && mk != KEY_NONE) kb->key_callback_(mk);
            }
        }
        kb->WriteReg(TCA8418_REG_INT_STAT, 0x1F);
    }
}
