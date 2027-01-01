#include "ui_shell.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lvgl.h"
#include "net/net_wifi.h"
#include "app/term_cmds.h"
#include "app/gui_apps.h"
#include "storage/sd_card.h"

namespace win11 {

static const char *TAG = "win11_ui";

// Windows 11 blue palette (Bloom wallpaper / Mica-ish acrylic).
static constexpr uint32_t C_WALL_TOP = 0x2E8BE6;
static constexpr uint32_t C_WALL_BOT = 0x0A4E9C;
static constexpr uint32_t C_TASKBAR = 0xF3F3F3;
static constexpr uint32_t C_ACRYLIC = 0xF6F6F6;
static constexpr uint32_t C_BORDER = 0xD2D2D2;
static constexpr uint32_t C_TEXT = 0xFFFFFF;
static constexpr uint32_t C_TEXT_DIM = 0xB8B8B8;
static constexpr uint32_t C_INK = 0x1B1B1B;       // dark text on light taskbar/menu
static constexpr uint32_t C_INK_DIM = 0x6B6B6B;
static constexpr uint32_t C_ACCENT = 0x0067C0;    // Win11 blue (Start logo / active indicator)
static constexpr uint32_t C_TERM_BG = 0x0C0C0C;
static constexpr uint32_t C_TERM_FG = 0xCCCCCC;
static constexpr uint32_t C_WIN_BG = 0xF3F3F3;
static constexpr uint32_t C_TITLE_BG = 0xFFFFFF;

static constexpr int W = 240, H = 135, TASKBAR_H = 18, TITLE_H = 15;
static constexpr int APP_COUNT = 5, MAX_TERM_LINES = 8;

enum AppId {
    APP_TERM = 0, APP_FILES = 1, APP_SETTINGS = 2,
    APP_CALC = 3, APP_NOTES = 4
};
enum MsgType { MSG_KEY = 0, MSG_GO = 1 };

struct KeyMsg {
    int type;
    uint8_t code;
    bool pressed;
    bool is_modifier;
    char ch;
};

struct AppWin {
    lv_obj_t *root = nullptr;
    lv_obj_t *body = nullptr;
    lv_obj_t *content = nullptr;
    lv_obj_t *indicator = nullptr;
    bool open = false;
};

static QueueHandle_t s_keyq = nullptr;
static lv_obj_t *s_clock = nullptr;
static lv_obj_t *s_start = nullptr;
static lv_obj_t *s_run = nullptr;
static lv_obj_t *s_run_text = nullptr;
static lv_obj_t *s_boot = nullptr;
static lv_obj_t *s_boot_asus = nullptr;
static lv_obj_t *s_boot_win = nullptr;
static lv_obj_t *s_boot_welcome = nullptr;

static AppWin s_app[APP_COUNT];
static int s_active = -1;
static bool s_start_open = false, s_run_open = false, s_boot_done = false;
static bool s_ctrl = false, s_alt = false, s_opt = false, s_opt_combo = false;
static TickType_t s_opt_down_tick = 0;
static std::vector<std::string> s_term_lines;
static std::string s_term_input, s_run_input;

static lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, uint32_t c,
                    lv_opa_t opa, int r) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    if (r > 0) lv_obj_set_style_radius(o, r, 0);
    return o;
}

static lv_obj_t *lbl(lv_obj_t *p, int x, int y, int w, int h, const char *t,
                     uint32_t c, const lv_font_t *f, lv_text_align_t a) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_pos(l, x, y);
    if (w > 0) lv_obj_set_width(l, w);
    if (h > 0) lv_obj_set_height(l, h);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_align(l, a, 0);
    return l;
}

// Tiny low-pixel vector icons (14px). No external image assets / RAM decode.
static void app_icon(lv_obj_t *p, int id, int x, int y) {
    if (id == APP_TERM) {
        lbl(p, x - 1, y - 1, 16, 14, ">_", C_INK,
            &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
    } else if (id == APP_FILES) {
        box(p, x + 1, y + 4, 12, 8, 0xF2C14E, LV_OPA_COVER, 1);
        box(p, x + 1, y + 2, 5, 2, 0xF2C14E, LV_OPA_COVER, 1);
        box(p, x + 1, y + 6, 12, 1, 0xD9A92E, LV_OPA_COVER, 0);
    } else if (id == APP_SETTINGS) {
        lv_obj_t *ring = box(p, x + 2, y + 2, 10, 10, 0x000000,
                             LV_OPA_TRANSP, LV_RADIUS_CIRCLE);
        lv_obj_set_style_border_color(ring, lv_color_hex(0x555555), 0);
        lv_obj_set_style_border_width(ring, 1, 0);
        box(p, x + 6, y + 6, 2, 2, 0x555555, LV_OPA_COVER, LV_RADIUS_CIRCLE);
    } else if (id == APP_CALC) {
        lv_obj_t *fr = box(p, x + 1, y + 1, 12, 12, 0x000000,
                           LV_OPA_TRANSP, 1);
        lv_obj_set_style_border_color(fr, lv_color_hex(0x555555), 0);
        lv_obj_set_style_border_width(fr, 1, 0);
        box(p, x + 3, y + 3, 8, 2, 0x888888, LV_OPA_COVER, 0);
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 3; ++c)
                box(p, x + 3 + c * 3, y + 7 + r * 3, 2, 1, 0x777777,
                    LV_OPA_COVER, 0);
    } else if (id == APP_NOTES) {
        box(p, x + 2, y + 1, 10, 12, 0xFFFFFF, LV_OPA_COVER, 1);
        box(p, x + 4, y + 4, 6, 1, 0x9A9A9A, LV_OPA_COVER, 0);
        box(p, x + 4, y + 6, 6, 1, 0x9A9A9A, LV_OPA_COVER, 0);
        box(p, x + 4, y + 8, 4, 1, 0x9A9A9A, LV_OPA_COVER, 0);
    }
}

static void term_render() {
    if (!s_app[APP_TERM].body) return;
    std::string out;
    for (const auto &ln : s_term_lines) { out += ln; out += "\n"; }
    out += "> ";
    out += s_term_input;
    lv_label_set_text(s_app[APP_TERM].body, out.c_str());
}

static void term_push(const std::string &s) {
    s_term_lines.push_back(s);
    while ((int)s_term_lines.size() > MAX_TERM_LINES) s_term_lines.erase(s_term_lines.begin());
    term_render();
}

static std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// Assemble the visible terminal session (history + current input) and save
// it to the SD card. Used by `save` and Ctrl+S.
static void export_session(const std::string &name) {
    std::string text;
    for (const auto &ln : s_term_lines) { text += ln; text += "\n"; }
    text += "> " + s_term_input;
    std::string msg;
    term_save_session(name, text, msg);
    term_push(msg);
}

static void term_exec() {
    std::string cmd = trim(s_term_input);
    term_push("> " + s_term_input);
    s_term_input.clear();
    if (cmd.empty()) { term_render(); return; }
    if (cmd == "help") {
        term_push("help clear echo date mem ver wifi");
        term_push("sd ls cat save calc note batt");
    } else if (cmd == "clear" || cmd == "cls") s_term_lines.clear();
    else if (cmd.rfind("echo ", 0) == 0) term_push(cmd.substr(5));
    else if (cmd == "date" || cmd == "time") {
        time_t now = time(nullptr); struct tm tm; localtime_r(&now, &tm);
        char b[40]; strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S UTC+8", &tm);
        term_push(b);
    } else if (cmd == "mem") {
        char b[128];
        snprintf(b, sizeof(b), "free=%u min=%u bytes",
                 (unsigned)esp_get_free_heap_size(),
                 (unsigned)esp_get_minimum_free_heap_size());
        term_push(b);
    } else if (cmd == "wifi" || cmd == "ip" || cmd == "net") {
        NetStatus st = net_get_status();
        char b[192];
        snprintf(b, sizeof(b), "state=%s ssid=%s ip=%s ntp=%s",
                 net_state_name(st.state),
                 st.ssid[0] ? st.ssid : "-",
                 st.ip[0] ? st.ip : "-",
                 st.time_synced ? "ok" : "no");
        term_push(b);
        if (st.state == NetState::Provisioning)
            term_push("AP 'Cardputer-Win11' -> http://192.168.4.1");
    } else if (cmd == "ver") term_push("Cardputer Win11 desktop M2 (ESP32-S3)");
    else if (cmd.rfind("save", 0) == 0 || cmd.rfind("export", 0) == 0) {
        std::string name;
        size_t sp = cmd.find(' ');
        if (sp != std::string::npos) name = trim(cmd.substr(sp + 1));
        export_session(name);
    } else {
        std::string extra;
        if (term_extra_exec(cmd, extra)) {
            size_t st = 0;
            while (st <= extra.size()) {
                size_t e = extra.find('\n', st);
                std::string ln = (e == std::string::npos)
                    ? extra.substr(st) : extra.substr(st, e - st);
                if (!ln.empty()) term_push(ln);
                if (e == std::string::npos) break;
                st = e + 1;
            }
        } else {
            term_push("'" + cmd + "' is not recognized. Type 'help'.");
        }
    }
    term_render();
}

static void indicators() {
    for (int i = 0; i < APP_COUNT; ++i) {
        if (!s_app[i].indicator) continue;
        if (s_active == i) {
            lv_obj_set_style_bg_color(s_app[i].indicator, lv_color_hex(C_ACCENT), 0);
            lv_obj_clear_flag(s_app[i].indicator, LV_OBJ_FLAG_HIDDEN);
        } else if (s_app[i].open) {
            lv_obj_set_style_bg_color(s_app[i].indicator, lv_color_hex(0x8A8A8A), 0);
            lv_obj_clear_flag(s_app[i].indicator, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(s_app[i].indicator, LV_OBJ_FLAG_HIDDEN);
    }
}

static void hide_ov() {
    s_start_open = s_run_open = false;
    if (s_start) lv_obj_add_flag(s_start, LV_OBJ_FLAG_HIDDEN);
    if (s_run) lv_obj_add_flag(s_run, LV_OBJ_FLAG_HIDDEN);
}

static void open_app(int id) {
    if (id < 0 || id >= APP_COUNT) return;
    hide_ov();
    if (s_active >= 0) gui_app_hide(s_active);
    s_app[id].open = true; s_active = id;
    for (int i = 0; i < APP_COUNT; ++i)
        if (i == id) lv_obj_clear_flag(s_app[i].root, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_app[i].root, LV_OBJ_FLAG_HIDDEN);
    indicators();
    if (id == APP_TERM) term_render();
    gui_app_show(id, s_app[id].content);
}

static void minimize() {
    if (s_active < 0) return;
    gui_app_hide(s_active);
    lv_obj_add_flag(s_app[s_active].root, LV_OBJ_FLAG_HIDDEN);
    s_active = -1; indicators();
}

static void close_win() {
    if (s_active < 0) return;
    int id = s_active;
    gui_app_hide(id);
    lv_obj_add_flag(s_app[id].root, LV_OBJ_FLAG_HIDDEN);
    s_app[id].open = false; s_active = -1; indicators();
}

static void cycle() {
    int nx = -1;
    for (int st = 1; st <= APP_COUNT; ++st) {
        int c = (s_active + st) % APP_COUNT;
        if (s_app[c].open) { nx = c; break; }
    }
    if (nx >= 0) open_app(nx);
}

static void toggle_start() {
    if (s_start_open) { s_start_open = false; lv_obj_add_flag(s_start, LV_OBJ_FLAG_HIDDEN); }
    else { hide_ov(); s_start_open = true; lv_obj_clear_flag(s_start, LV_OBJ_FLAG_HIDDEN); }
}

static void open_run() {
    hide_ov(); s_run_open = true; s_run_input.clear();
    if (s_run_text) lv_label_set_text(s_run_text, "");
    lv_obj_clear_flag(s_run, LV_OBJ_FLAG_HIDDEN);
}

static void run_exec() {
    std::string c = trim(s_run_input);
    s_run_open = false; lv_obj_add_flag(s_run, LV_OBJ_FLAG_HIDDEN);
    if (c.empty()) return;
    if (c == "cmd" || c == "terminal" || c == "powershell") open_app(APP_TERM);
    else { open_app(APP_TERM); term_push("Run: " + c); term_push("'" + c + "' is not recognized."); }
}

static void go_home_impl() {
    hide_ov();
    for (int i = 0; i < APP_COUNT; ++i) lv_obj_add_flag(s_app[i].root, LV_OBJ_FLAG_HIDDEN);
    s_active = -1; indicators();
}

static bool is_app_digit(uint8_t code) {
    // HID usage codes 0x1E..0x22 = keys 1..5.
    return code >= 0x1E && code <= 0x22;
}

static void handle(const KeyMsg &m) {
    const uint8_t code = m.code;

    // Keep modifier state coherent even while the boot screen is up; UI
    // toggles are deferred until boot finishes.
    if (!s_boot_done) {
        if (m.is_modifier) {
            if (code == 0xE0) s_ctrl = m.pressed;
            else if (code == 0xE2) s_alt = m.pressed;
            else if (code == 0xE3) {
                if (m.pressed) {
                    s_opt = true;
                    s_opt_combo = false;
                    s_opt_down_tick = xTaskGetTickCount();
                } else {
                    s_opt = false;
                }
            }
        }
        return;
    }

    if (m.is_modifier) {
        if (code == 0xE0) {
            s_ctrl = m.pressed;
        } else if (code == 0xE2) {
            s_alt = m.pressed;
        } else if (code == 0xE3) {
            if (m.pressed) {
                s_opt = true;
                s_opt_combo = false;
                s_opt_down_tick = xTaskGetTickCount();
                ESP_LOGI(TAG, "OPT down");
            } else {
                // OPT release arrives here (is_modifier=true). The old code
                // returned early, so the short-press Start toggle was
                // unreachable. Handle the tap right here.
                bool was_opt = s_opt;
                s_opt = false;
                uint32_t held = xTaskGetTickCount() - s_opt_down_tick;
                ESP_LOGI(TAG, "OPT up combo=%d held=%lu ms",
                         (int)s_opt_combo, (unsigned long)(held * portTICK_PERIOD_MS));
                if (was_opt && !s_opt_combo &&
                    held < pdMS_TO_TICKS(600)) {
                    toggle_start();
                }
            }
        }
        return;
    }

    if (m.pressed) {
        if (s_opt) s_opt_combo = true;
        if (s_opt && code == 0x15) { open_run(); return; }
        if (s_ctrl && is_app_digit(code)) { open_app(code - 0x1E); return; }
        if (s_alt && code == 0x2B) { cycle(); return; }
        if (s_ctrl && code == 0x51) { minimize(); return; }
        if (s_alt && code == 0x39) { close_win(); return; }
        if (s_ctrl && code == 0x14) { close_win(); return; }  // Ctrl+Q (Q=0x14)
        if (s_ctrl && code == 0x1A) {  // Ctrl+W: WiFi provisioning
            net_start_provisioning();
            open_app(APP_TERM);
            term_push("WiFi setup: join AP 'Cardputer-Win11'");
            term_push("then open http://192.168.4.1");
            return;
        }
        if (s_ctrl && code == 0x16) {  // Ctrl+S: save session to SD
            export_session("");
            return;
        }
        if (code == 0x29) {
            if (s_run_open || s_start_open) { hide_ov(); return; }
            if (s_active == APP_TERM) { s_term_input.clear(); term_render(); return; }
        }
        if (s_run_open) {
            if (code == 0x28) { run_exec(); return; }
            if (code == 0x2A) {
                if (!s_run_input.empty()) s_run_input.pop_back();
                if (s_run_text) lv_label_set_text(s_run_text, s_run_input.c_str());
                return;
            }
            if (m.ch) { s_run_input.push_back(m.ch); if (s_run_text) lv_label_set_text(s_run_text, s_run_input.c_str()); }
            return;
        }
        // GUI apps (Files/Settings/Calculator/Memo) own their keys.
        // A false return means the app wants the shell to close the window
        // (e.g. Files/Memo at the root list pressing Esc/Backspace).
        if (s_active >= APP_FILES && !s_start_open) {
            bool handled = gui_app_key(s_active, code, m.ch);
            if (handled) return;
            if (code == 0x29 || code == 0x2A) { close_win(); return; }
            return;
        }
        if (s_active == APP_TERM && !s_start_open) {
            if (code == 0x28) { term_exec(); return; }
            if (code == 0x2A) {
                if (!s_term_input.empty()) s_term_input.pop_back();
                term_render(); return;
            }
            if (m.ch) { s_term_input.push_back(m.ch); term_render(); }
            return;
        }
        if (s_start_open) {
            if (is_app_digit(code)) { open_app(code - 0x1E); return; }
            if (code == 0x28) { open_app(APP_TERM); return; }
        }
    } else if (code == 0xE3 && s_opt) {
        // Fallback for keyboards that report OPT release as a normal key.
        s_opt = false;
        if (!s_opt_combo &&
            (xTaskGetTickCount() - s_opt_down_tick) < pdMS_TO_TICKS(600)) {
            toggle_start();
        }
    } else if (code == 0xE0) s_ctrl = false;
    else if (code == 0xE2) s_alt = false;
}

static void key_timer(lv_timer_t *t) {
    (void)t; if (!s_keyq) return;
    KeyMsg m;
    while (xQueueReceive(s_keyq, &m, 0) == pdTRUE)
        m.type == MSG_GO ? go_home_impl() : handle(m);
}

static void clock_timer(lv_timer_t *t) {
    (void)t; if (!s_clock) return;
    time_t now = time(nullptr); struct tm tm; localtime_r(&now, &tm);
    char b[16];
    if (tm.tm_year < 125) snprintf(b, sizeof(b), "--:--");
    else strftime(b, sizeof(b), "%H:%M", &tm);
    lv_label_set_text(s_clock, b);
}

static int bphase = 0, bcount = 0;
static void boot_timer(lv_timer_t *t) {
    // Once finished, delete the whole boot screen and stop this timer so no
    // hidden-object animation or out-of-range phase access can run later.
    if (s_boot_done || !s_boot) {
        lv_timer_delete(t);
        return;
    }
    bcount++;
    static const int dur[3] = {15, 13, 18};
    if (bphase >= 3) {
        s_boot_done = true;
        lv_timer_delete(t);
        return;
    }
    if (bcount < dur[bphase]) return;
    bcount = 0;
    bphase++;
    if (bphase == 1) {
        if (s_boot_asus) lv_obj_add_flag(s_boot_asus, LV_OBJ_FLAG_HIDDEN);
        if (s_boot_win) lv_obj_clear_flag(s_boot_win, LV_OBJ_FLAG_HIDDEN);
    } else if (bphase == 2) {
        if (s_boot_win) lv_obj_add_flag(s_boot_win, LV_OBJ_FLAG_HIDDEN);
        if (s_boot_welcome) lv_obj_clear_flag(s_boot_welcome, LV_OBJ_FLAG_HIDDEN);
    } else {
        s_boot_done = true;
        lv_obj_delete(s_boot);
        s_boot = nullptr;
        s_boot_asus = nullptr;
        s_boot_win = nullptr;
        s_boot_welcome = nullptr;
        ESP_LOGI(TAG, "boot finished");
        lv_timer_delete(t);
    }
}

static lv_obj_t *window(int id, const char *title, const char *body, uint32_t bg, uint32_t fg) {
    lv_obj_t *r = box(lv_scr_act(), 0, 0, W, H - TASKBAR_H, C_WIN_BG, LV_OPA_COVER, 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    box(r, 0, 0, W, TITLE_H, C_TITLE_BG, LV_OPA_COVER, 0);
    box(r, 0, TITLE_H, W, 1, 0xE2E2E2, LV_OPA_COVER, 0);
    lbl(r, 6, 2, 140, TITLE_H - 2, title, 0x1B1B1B, &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);
    lbl(r, W - 34, 2, 10, TITLE_H - 2, "_", 0x555555, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
    lbl(r, W - 16, 2, 12, TITLE_H - 2, "x", 0x555555, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *bd = box(r, 0, TITLE_H + 1, W, H - TASKBAR_H - TITLE_H - 1, bg, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(bd, 4, 0);
    lv_obj_t *tx = lbl(bd, 2, 2, W - 8, H - TASKBAR_H - TITLE_H - 8, body, fg, &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);
    lv_label_set_long_mode(tx, LV_LABEL_LONG_WRAP);
    s_app[id].root = r;
    s_app[id].content = bd;
    s_app[id].body = tx;
    return r;
}

static void taskbar() {
    // Win11 light acrylic taskbar.
    box(lv_scr_act(), 0, H - TASKBAR_H, W, TASKBAR_H, C_TASKBAR, 238, 0);
    box(lv_scr_act(), 0, H - TASKBAR_H, W, 1, 0xD6D6D6, 255, 0);

    // Win11 centered cluster: Start + 5 apps. With 5 compact 22px tiles the
    // whole cluster stays clear of the right-side clock on a 240px screen.
    const int icon_s = 16, app_w = 22, gap = 3;
    const int total = icon_s + gap + APP_COUNT * app_w + (APP_COUNT - 1) * gap;
    const int x0 = (W - total) / 2;
    const int ty = H - TASKBAR_H + 1;

    // Blue Windows logo on the light taskbar.
    lv_obj_t *start = box(lv_scr_act(), x0, ty, icon_s, icon_s, 0xFFFFFF,
                          LV_OPA_TRANSP, 3);
    for (int r = 0; r < 2; ++r) for (int c = 0; c < 2; ++c)
        box(start, 2 + c * 6, 2 + r * 6, 5, 5, C_ACCENT, LV_OPA_COVER, 0);

    for (int i = 0; i < APP_COUNT; ++i) {
        int bx = x0 + icon_s + gap + i * (app_w + gap);
        lv_obj_t *b = box(lv_scr_act(), bx, ty, app_w, icon_s, 0x000000,
                          10, 4);
        app_icon(b, i, (app_w - 14) / 2, 1);
        s_app[i].indicator = box(lv_scr_act(), bx + app_w / 2 - 3, H - 4,
                                 6, 2, 0x8A8A8A, LV_OPA_COVER, 1);
        lv_obj_add_flag(s_app[i].indicator, LV_OBJ_FLAG_HIDDEN);
    }
    s_clock = lbl(lv_scr_act(), W - 40, H - TASKBAR_H + 2, 38, 14, "--:--",
                  C_INK, &lv_font_montserrat_12, LV_TEXT_ALIGN_RIGHT);
}

static void start_menu() {
    // Compact Start menu sized to fit 5 entries on the 240x135 screen.
    const int MW = 176, MH = 114;
    const int MX = (W - MW) / 2, MY = H - TASKBAR_H - MH - 2;
    s_start = box(lv_scr_act(), MX, MY, MW, MH, C_ACRYLIC,
                  248, 8);
    lv_obj_set_style_border_color(s_start, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_border_width(s_start, 1, 0);
    // Search box
    lv_obj_t *search = box(s_start, 10, 8, MW - 20, 16, 0xFFFFFF, LV_OPA_COVER, 6);
    lv_obj_set_style_border_color(search, lv_color_hex(0xD0D0D0), 0);
    lv_obj_set_style_border_width(search, 1, 0);
    lbl(search, 8, 1, MW - 30, 14, "Search", C_INK_DIM,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);
    const char *it[APP_COUNT] = {
        "Terminal", "Files", "Settings", "Calculator", "Memo"
    };
    for (int i = 0; i < APP_COUNT; ++i) {
        lv_obj_t *b = box(s_start, 8, 28 + i * 17, MW - 16, 15, 0x000000,
                          8, 5);
        app_icon(b, i, 4, 1);
        lbl(b, 24, 1, MW - 30, 13, it[i], C_INK,
            &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);
    }
}

static void run_dlg() {
    // Compact Windows 11 Run dialog (Win+R) for the 240x135 screen:
    // centered white card with title bar, hint, focused input and
    // OK/Cancel buttons. Hidden until Opt+R / Ctrl+R opens it.
    const int DW = 204, DH = 92, DX = (W - DW) / 2, DY = 12;
    s_run = box(lv_scr_act(), DX, DY, DW, DH, 0xFFFFFF, 250, 7);
    lv_obj_set_style_border_color(s_run, lv_color_hex(0xD1D1D1), 0);
    lv_obj_set_style_border_width(s_run, 1, 0);

    // Title bar + close glyph.
    lbl(s_run, 10, 4, 120, 14, "Run", C_INK,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);
    lbl(s_run, DW - 20, 4, 12, 14, "x", 0x6B6B6B,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
    box(s_run, 0, 19, DW, 1, 0xECECEC, LV_OPA_COVER, 0);

    // Linear leading glyph (not a filled accent tile).
    lv_obj_t *g = box(s_run, 10, 27, 14, 12, 0xFFFFFF, LV_OPA_COVER, 2);
    lv_obj_set_style_border_color(g, lv_color_hex(0x6B6B6B), 0);
    lv_obj_set_style_border_width(g, 1, 0);
    lbl(g, 0, -1, 14, 12, ">", C_INK,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);

    // Hint line.
    lbl(s_run, 30, 27, DW - 40, 12, "Type a program name.", C_INK_DIM,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);

    // Input field with the Win11 accent focus border.
    lv_obj_t *field = box(s_run, 10, 44, DW - 20, 20, 0xFFFFFF,
                          LV_OPA_COVER, 4);
    lv_obj_set_style_border_color(field, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_border_width(field, 1, 0);
    s_run_text = lbl(field, 6, 3, DW - 32, 14, "", C_INK,
                    &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);

    // Buttons: primary blue OK + secondary outlined Cancel.
    lv_obj_t *ok = box(s_run, DW - 86, DH - 26, 40, 18, C_ACCENT,
                       LV_OPA_COVER, 4);
    lbl(ok, 0, 2, 40, 14, "OK", 0xFFFFFF,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *cancel = box(s_run, DW - 42, DH - 26, 40, 18, 0xFFFFFF,
                           LV_OPA_COVER, 4);
    lv_obj_set_style_border_color(cancel, lv_color_hex(0xD1D1D1), 0);
    lv_obj_set_style_border_width(cancel, 1, 0);
    lbl(cancel, 0, 2, 40, 14, "Cancel", C_INK,
        &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);

    lv_obj_add_flag(s_run, LV_OBJ_FLAG_HIDDEN);
}

static void boot() {
    s_boot = box(lv_scr_act(), 0, 0, W, H, 0x000000, LV_OPA_COVER, 0);

    // ASUS wordmark, enlarged.
    s_boot_asus = box(s_boot, 0, 0, W, H, 0x000000, LV_OPA_COVER, 0);
    lbl(s_boot_asus, 0, H / 2 - 22, W, 28, "ASUS", C_TEXT,
        &lv_font_montserrat_24, LV_TEXT_ALIGN_CENTER);
    box(s_boot_asus, W / 2 - 20, H / 2 + 8, 40, 2, C_TEXT, 180, 1);

    // Windows four-square logo with a spinning loader underneath.
    s_boot_win = box(s_boot, 0, 0, W, H, 0x000000, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_boot_win, LV_OBJ_FLAG_HIDDEN);
    for (int r = 0; r < 2; ++r) for (int c = 0; c < 2; ++c)
        box(s_boot_win, W / 2 - 18 + c * 18, H / 2 - 22 + r * 18,
            15, 15, C_TEXT, LV_OPA_COVER, 0);
    lv_obj_t *sp = lv_spinner_create(s_boot_win);
    lv_obj_set_size(sp, 18, 18);
    lv_obj_align(sp, LV_ALIGN_CENTER, 0, 26);
    lv_obj_set_style_arc_color(sp, lv_color_hex(C_TEXT), LV_PART_MAIN);
    lv_obj_set_style_arc_color(sp, lv_color_hex(C_TEXT), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(sp, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(sp, 2, LV_PART_INDICATOR);

    // Welcome: Win11 blue gradient.
    s_boot_welcome = box(s_boot, 0, 0, W, H, C_WALL_TOP, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_color(s_boot_welcome, lv_color_hex(C_WALL_BOT), 0);
    lv_obj_set_style_bg_grad_dir(s_boot_welcome, LV_GRAD_DIR_VER, 0);
    lv_obj_add_flag(s_boot_welcome, LV_OBJ_FLAG_HIDDEN);
    lbl(s_boot_welcome, 0, H / 2 - 24, W, 20, "Welcome", C_TEXT,
        &lv_font_montserrat_14, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *sp2 = lv_spinner_create(s_boot_welcome);
    lv_obj_set_size(sp2, 16, 16);
    lv_obj_align(sp2, LV_ALIGN_CENTER, 0, 12);
    lv_obj_set_style_arc_color(sp2, lv_color_hex(C_TEXT), LV_PART_MAIN);
    lv_obj_set_style_arc_color(sp2, lv_color_hex(C_TEXT), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(sp2, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(sp2, 2, LV_PART_INDICATOR);
}

extern "C" const uint16_t wallpaper_data[240 * 135];

static lv_image_dsc_t s_wall_dsc;
static bool s_wall_ready = false;

static void desktop() {
    // Real Windows 11 Bloom wallpaper, 240x135 RGB565 compiled into flash.
    // The data is read directly by LVGL (no runtime decode / extra RAM).
    if (!s_wall_ready) {
        std::memset(&s_wall_dsc, 0, sizeof(s_wall_dsc));
        s_wall_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        s_wall_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        s_wall_dsc.header.w = 240;
        s_wall_dsc.header.h = 135;
        s_wall_dsc.header.stride = 240 * 2;
        s_wall_dsc.data_size = 240 * 135 * 2;
        s_wall_dsc.data = reinterpret_cast<const uint8_t *>(wallpaper_data);
        s_wall_ready = true;
    }
    lv_obj_t *img = lv_image_create(lv_scr_act());
    lv_obj_remove_style_all(img);
    lv_image_set_src(img, &s_wall_dsc);
    lv_obj_set_pos(img, 0, 0);
}

static void build() {
    desktop(); taskbar();
    window(APP_TERM, "Terminal", "Cardputer Win11 shell M2\nType 'help'.\nCtrl+W = WiFi setup.", C_TERM_BG, C_TERM_FG);
    window(APP_FILES, "Files", "", C_WIN_BG, 0x333333);
    window(APP_SETTINGS, "Settings", "", C_WIN_BG, 0x333333);
    window(APP_CALC, "Calculator", "", C_WIN_BG, 0x333333);
    window(APP_NOTES, "Memo", "", C_WIN_BG, 0x333333);
    start_menu(); run_dlg(); boot();
    lv_timer_create(clock_timer, 1000, nullptr);
    lv_timer_create(key_timer, 10, nullptr);
    lv_timer_create(boot_timer, 100, nullptr);
    term_push("Cardputer Win11 shell M2");
    term_push("Type 'help' for commands.");
    indicators();
    ESP_LOGI(TAG, "shell built");
}

void start() {
    if (!s_keyq) s_keyq = xQueueCreate(16, sizeof(KeyMsg));
    lv_async_call([](void *) { build(); }, nullptr);
}

void on_key(const KeyEvent &e) {
    if (!s_keyq) return;
    KeyMsg m{};
    m.type = MSG_KEY; m.code = e.key_code; m.pressed = e.pressed; m.is_modifier = e.is_modifier;
    m.ch = (e.key_char && e.key_char[0] >= 32 && e.key_char[0] < 127) ? e.key_char[0] : 0;
    xQueueSend(s_keyq, &m, 0);
}

void go_home() {
    if (!s_keyq) return;
    KeyMsg m{}; m.type = MSG_GO;
    xQueueSend(s_keyq, &m, 0);
}

}  // namespace win11
