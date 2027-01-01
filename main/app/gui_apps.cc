#include "app/gui_apps.h"

#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include "app/extras.h"
#include "net/net_wifi.h"
#include "storage/sd_card.h"

namespace win11 {

namespace {

// Content area of the window framework is about 232x93 after padding.
constexpr int GUI_W = 232;
constexpr int ROWS = 5;
constexpr int ROW_H = 13;
constexpr int TOP_H = 13;
constexpr int HINT_Y = 80;

static constexpr uint32_t C_INK = 0x1B1B1B;
static constexpr uint32_t C_DIM = 0x6B6B6B;
static constexpr uint32_t C_ACCENT = 0x0067C0;
static constexpr uint32_t C_WHITE = 0xFFFFFF;

static lv_obj_t *g_content = nullptr;

static lv_obj_t *make_label(lv_obj_t *p, int x, int y, int w,
                           const char *text, uint32_t color) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_width(l, w);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    return l;
}

// ---------------- Files browser state ----------------

static std::vector<std::string> s_stack;
static std::vector<SdEntry> s_entries;
static int s_sel = 0;
static int s_top = 0;
static bool s_view = false;
static std::string s_view_title;
static std::string s_view_text;
static lv_obj_t *s_text_scroll = nullptr;

static std::string current_rel_path() {
    std::string p;
    for (const auto &d : s_stack) {
        if (!p.empty()) p += '/';
        p += d;
    }
    return p;
}

static void clamp_selection() {
    int n = static_cast<int>(s_entries.size());
    if (s_sel < 0) s_sel = 0;
    if (s_sel >= n) s_sel = n - 1;
    if (s_sel < s_top) s_top = s_sel;
    if (s_sel >= s_top + ROWS) s_top = s_sel - ROWS + 1;
    if (s_top < 0) s_top = 0;
}

static void reload_entries() {
    s_entries.clear();
    sd_scan(current_rel_path(), s_entries);
    clamp_selection();
}

static void render_files() {
    if (!g_content) return;
    lv_obj_clean(g_content);
    lv_obj_set_scroll_dir(g_content, LV_DIR_NONE);

    if (!sd_ready()) {
        make_label(g_content, 0, 4, GUI_W, "No SD card.", C_INK);
        make_label(g_content, 0, 20, GUI_W,
                   "Insert a FAT32 card and reboot.", C_DIM);
        make_label(g_content, 0, HINT_Y, GUI_W,
                   "Ctrl+1/2/3 switch apps", C_DIM);
        return;
    }

    if (s_view) {
        make_label(g_content, 0, 0, GUI_W, s_view_title.c_str(), C_INK);
        s_text_scroll = lv_obj_create(g_content);
        lv_obj_remove_style_all(s_text_scroll);
        lv_obj_set_pos(s_text_scroll, 0, 14);
        lv_obj_set_size(s_text_scroll, GUI_W, 64);
        lv_obj_set_scroll_dir(s_text_scroll, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(s_text_scroll, LV_SCROLLBAR_MODE_OFF);
        lv_obj_t *tx = make_label(s_text_scroll, 0, 0, GUI_W - 8,
                                  s_view_text.c_str(), C_INK);
        lv_label_set_long_mode(tx, LV_LABEL_LONG_WRAP);
        make_label(g_content, 0, HINT_Y, GUI_W,
                   "Up/Down scroll  Backspace/Esc back", C_DIM);
        return;
    }

    std::string path = "/sd";
    for (const auto &d : s_stack) { path += '/'; path += d; }
    make_label(g_content, 0, 0, GUI_W, path.c_str(), C_DIM);

    if (s_entries.empty()) {
        make_label(g_content, 0, TOP_H + 2, GUI_W, "(empty)", C_DIM);
    }

    for (int i = 0; i < ROWS; ++i) {
        int idx = s_top + i;
        if (idx >= static_cast<int>(s_entries.size())) break;
        const SdEntry &e = s_entries[idx];
        int y = TOP_H + i * ROW_H;
        bool selected = (idx == s_sel);

        lv_obj_t *row = lv_obj_create(g_content);
        lv_obj_remove_style_all(row);
        lv_obj_set_pos(row, 0, y);
        lv_obj_set_size(row, GUI_W, ROW_H);
        if (selected) {
            lv_obj_set_style_bg_color(row, lv_color_hex(C_ACCENT), 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        }

        char name[64];
        snprintf(name, sizeof(name), "%s%.28s",
                 e.is_dir ? "[D] " : "    ", e.name.c_str());
        make_label(row, 2, 0, GUI_W - 4, name,
                   selected ? C_WHITE : C_INK);
    }

    make_label(g_content, 0, HINT_Y, GUI_W,
               "Up/Down select  Enter open  Backspace up", C_DIM);
}

static void activate_entry() {
    if (s_sel < 0 || s_sel >= static_cast<int>(s_entries.size())) return;
    const SdEntry &e = s_entries[s_sel];
    if (e.is_dir) {
        s_stack.push_back(e.name);
        s_sel = 0;
        s_top = 0;
        reload_entries();
        render_files();
        return;
    }

    std::string rel = current_rel_path();
    if (!rel.empty()) rel += '/';
    rel += e.name;
    std::string err;
    std::string text = sd_read_text(rel, 4096, err);
    s_view_title = e.name;
    if (!err.empty()) {
        s_view_text = "Cannot open: " + err;
    } else if (text.empty()) {
        s_view_text = "(empty file)";
    } else {
        s_view_text = text;
    }
    s_view = true;
    render_files();
}

static bool files_key(uint8_t code, char ch) {
    (void)ch;
    if (!sd_ready()) return true;

    if (s_view) {
        if (code == 0x52 || code == 0x51) {
            if (s_text_scroll && lv_obj_is_valid(s_text_scroll)) {
                lv_obj_scroll_by(s_text_scroll, 0,
                                 code == 0x52 ? -18 : 18, LV_ANIM_OFF);
            }
            return true;
        }
        if (code == 0x2A || code == 0x29) {
            s_view = false;
            render_files();
            return true;
        }
        return true;
    }

    if (code == 0x52) {  // Up
        if (s_sel > 0) { --s_sel; clamp_selection(); render_files(); }
        return true;
    }
    if (code == 0x51) {  // Down
        if (s_sel + 1 < static_cast<int>(s_entries.size())) {
            ++s_sel; clamp_selection(); render_files();
        }
        return true;
    }
    if (code == 0x28) {  // Enter
        activate_entry();
        return true;
    }
    if (code == 0x2A || code == 0x29) {  // Backspace / Esc
        if (!s_stack.empty()) {
            s_stack.pop_back();
            s_sel = 0;
            s_top = 0;
            reload_entries();
            render_files();
            return true;
        }
        return false;  // at root: let the shell close the window
    }
    return false;
}

// ---------------- Settings page ----------------

static lv_obj_t *s_set[6] = {};
static lv_timer_t *s_set_timer = nullptr;

static std::string mb_text(uint64_t bytes) {
    char b[32];
    snprintf(b, sizeof(b), "%llu MB",
             static_cast<unsigned long long>(bytes / (1024ULL * 1024ULL)));
    return b;
}

static void settings_update() {
    if (!s_set[0] || !lv_obj_is_valid(s_set[0])) {
        if (s_set_timer) {
            lv_timer_delete(s_set_timer);
            s_set_timer = nullptr;
        }
        return;
    }

    NetStatus st = net_get_status();
    char b[128];

    snprintf(b, sizeof(b), "WiFi: %s", net_state_name(st.state));
    lv_label_set_text(s_set[0], b);

    snprintf(b, sizeof(b), "SSID: %s", st.ssid[0] ? st.ssid : "-");
    lv_label_set_text(s_set[1], b);

    snprintf(b, sizeof(b), "IP: %s", st.ip[0] ? st.ip : "-");
    lv_label_set_text(s_set[2], b);

    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_year < 125) {
        lv_label_set_text(s_set[3], "Time: --:--:--");
    } else {
        strftime(b, sizeof(b), "Time: %H:%M:%S", &tm);
        lv_label_set_text(s_set[3], b);
    }

    int mv = batt_est_mv();
    if (mv < 0) {
        lv_label_set_text(s_set[4], "Batt: n/a");
    } else {
        snprintf(b, sizeof(b), "Batt: %.2f V (%d mV, provisional)",
                 mv / 1000.0, mv);
        lv_label_set_text(s_set[4], b);
    }

    if (!sd_ready()) {
        lv_label_set_text(s_set[5], "SD: not mounted");
    } else {
        SdInfo info = sd_info();
        snprintf(b, sizeof(b), "SD: %s free of %s",
                 mb_text(info.free_bytes).c_str(),
                 mb_text(info.total_bytes).c_str());
        lv_label_set_text(s_set[5], b);
    }
}

static void settings_build(lv_obj_t *content) {
    if (s_set_timer) {
        lv_timer_delete(s_set_timer);
        s_set_timer = nullptr;
    }
    lv_obj_clean(content);
    lv_obj_set_scroll_dir(content, LV_DIR_NONE);
    for (int i = 0; i < 6; ++i) {
        s_set[i] = make_label(content, 0, 2 + i * 15, GUI_W, "", C_INK);
    }
    settings_update();
    s_set_timer = lv_timer_create(
        [](lv_timer_t *) { settings_update(); }, 1000, nullptr);
}

}  // namespace

void gui_app_show(int id, lv_obj_t *content) {
    if (!content) return;
    g_content = content;
    if (id == 1) {
        s_view = false;
        reload_entries();
        render_files();
    } else if (id == 2) {
        settings_build(content);
    }
}

bool gui_app_key(int id, uint8_t code, char ch) {
    if (id == 1) return files_key(code, ch);
    return false;
}

void gui_app_hide(int id) {
    if (id == 2 && s_set_timer) {
        lv_timer_delete(s_set_timer);
        s_set_timer = nullptr;
    }
}

}  // namespace win11
