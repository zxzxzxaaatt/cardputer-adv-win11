#include "app/gui_apps.h"

#include <cctype>
#include <cmath>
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
static constexpr uint32_t C_PANEL = 0x101418;
static constexpr uint32_t C_BLUE = 0x8AB4F8;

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

static lv_obj_t *make_box(lv_obj_t *p, int x, int y, int w, int h,
                          uint32_t color, lv_opa_t opa, int radius) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    if (radius > 0) lv_obj_set_style_radius(o, radius, 0);
    return o;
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
                   "Ctrl+1..5 switch apps", C_DIM);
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

// ---------------- Calculator ----------------

static std::string s_calc_expr;
static std::string s_calc_result = "0";
static bool s_calc_done = false;
static lv_obj_t *s_calc_expr_lbl = nullptr;
static lv_obj_t *s_calc_res_lbl = nullptr;

static void calc_refresh() {
    if (s_calc_expr_lbl && lv_obj_is_valid(s_calc_expr_lbl)) {
        lv_label_set_text(s_calc_expr_lbl,
                          s_calc_expr.empty() ? "0" : s_calc_expr.c_str());
    }
    if (s_calc_res_lbl && lv_obj_is_valid(s_calc_res_lbl)) {
        std::string t = "= " + s_calc_result;
        lv_label_set_text(s_calc_res_lbl, t.c_str());
    }
}

static void calc_build(lv_obj_t *content) {
    lv_obj_clean(content);
    lv_obj_set_scroll_dir(content, LV_DIR_NONE);

    make_box(content, 0, 0, GUI_W, 32, C_PANEL, LV_OPA_COVER, 4);
    s_calc_expr_lbl = make_label(content, 6, 4, GUI_W - 12, "0", C_WHITE);
    lv_obj_set_style_text_align(s_calc_expr_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    s_calc_res_lbl = make_label(content, 6, 18, GUI_W - 12, "= 0", C_BLUE);
    lv_obj_set_style_text_align(s_calc_res_lbl, LV_TEXT_ALIGN_RIGHT, 0);

    make_label(content, 0, 40, GUI_W, "0-9 . + - * / ( )", C_DIM);
    make_label(content, 0, 54, GUI_W, "Enter calculate   Backspace", C_DIM);
    make_label(content, 0, 68, GUI_W, "Esc clear   Ctrl+Q close", C_DIM);
    calc_refresh();
}

static bool calc_allowed(char c) {
    return (c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' ||
           c == '*' || c == '/' || c == '(' || c == ')';
}

static bool calc_key(uint8_t code, char ch) {
    if (code == 0x29) {  // Esc: clear
        s_calc_expr.clear();
        s_calc_result = "0";
        s_calc_done = false;
        calc_refresh();
        return true;
    }
    if (code == 0x2A) {  // Backspace
        if (!s_calc_done && !s_calc_expr.empty()) {
            s_calc_expr.pop_back();
        }
        s_calc_done = false;
        calc_refresh();
        return true;
    }
    if (code == 0x28) {  // Enter: evaluate
        bool ok = false;
        double v = calc_eval(s_calc_expr, ok);
        if (ok && std::isfinite(v)) {
            char num[40];
            snprintf(num, sizeof(num), "%.10g", v);
            s_calc_result = num;
        } else {
            s_calc_result = "Error";
        }
        s_calc_done = true;
        calc_refresh();
        return true;
    }
    if (ch && calc_allowed(ch)) {
        if (s_calc_done) {
            bool is_number = (ch >= '0' && ch <= '9') || ch == '.';
            if (is_number) {
                s_calc_expr.clear();
            } else if (s_calc_result != "Error") {
                s_calc_expr = s_calc_result;
            } else {
                s_calc_expr.clear();
            }
            s_calc_done = false;
        }
        if (s_calc_expr.size() < 40) s_calc_expr.push_back(ch);
        calc_refresh();
    }
    return true;  // calculator consumes all keys
}

// ---------------- Memo / Notes ----------------

enum NoteMode { NOTE_LIST, NOTE_VIEW, NOTE_EDIT };

static NoteMode s_note_mode = NOTE_LIST;
static std::vector<std::string> s_note_rows;
static int s_note_sel = 0;
static int s_note_slot = -1;
static std::string s_note_view;
static std::string s_note_edit;
static lv_obj_t *s_note_scroll = nullptr;

static int note_parse_slot(const std::string &line) {
    size_t p = line.find('[');
    if (p == std::string::npos) return -1;
    ++p;
    int value = 0;
    bool any = false;
    while (p < line.size() && std::isdigit(static_cast<unsigned char>(line[p]))) {
        value = value * 10 + (line[p] - '0');
        any = true;
        ++p;
    }
    return any ? value : -1;
}

static void note_reload() {
    s_note_rows.clear();
    std::string raw = note_list();
    size_t start = 0;
    while (start <= raw.size()) {
        size_t e = raw.find('\n', start);
        std::string line = (e == std::string::npos)
            ? raw.substr(start) : raw.substr(start, e - start);
        if (note_parse_slot(line) >= 0) s_note_rows.push_back(line);
        if (e == std::string::npos) break;
        start = e + 1;
    }
    if (s_note_sel >= static_cast<int>(s_note_rows.size())) {
        s_note_sel = static_cast<int>(s_note_rows.size()) - 1;
    }
    if (s_note_sel < 0) s_note_sel = 0;
}

static void note_render_list() {
    make_label(g_content, 0, 0, GUI_W, "Notes", C_INK);
    if (s_note_rows.empty()) {
        make_label(g_content, 0, TOP_H + 2, GUI_W,
                   "(no notes)", C_DIM);
    }
    for (int i = 0; i < ROWS; ++i) {
        int idx = s_note_sel + i;
        if (idx >= static_cast<int>(s_note_rows.size())) break;
        int y = TOP_H + i * ROW_H;
        bool selected = (idx == s_note_sel);
        lv_obj_t *row = lv_obj_create(g_content);
        lv_obj_remove_style_all(row);
        lv_obj_set_pos(row, 0, y);
        lv_obj_set_size(row, GUI_W, ROW_H);
        if (selected) {
            lv_obj_set_style_bg_color(row, lv_color_hex(C_ACCENT), 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        }
        make_label(row, 2, 0, GUI_W - 4, s_note_rows[idx].c_str(),
                   selected ? C_WHITE : C_INK);
    }
    make_label(g_content, 0, HINT_Y, GUI_W,
               "Enter open  N new  D delete  Esc", C_DIM);
}

static void note_render_view() {
    char title[48];
    snprintf(title, sizeof(title), "Note %d", s_note_slot);
    make_label(g_content, 0, 0, GUI_W, title, C_INK);
    s_note_scroll = lv_obj_create(g_content);
    lv_obj_remove_style_all(s_note_scroll);
    lv_obj_set_pos(s_note_scroll, 0, 14);
    lv_obj_set_size(s_note_scroll, GUI_W, 64);
    lv_obj_set_scroll_dir(s_note_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_note_scroll, LV_SCROLLBAR_MODE_OFF);
    lv_obj_t *tx = make_label(s_note_scroll, 0, 0, GUI_W - 8,
                              s_note_view.c_str(), C_INK);
    lv_label_set_long_mode(tx, LV_LABEL_LONG_WRAP);
    make_label(g_content, 0, HINT_Y, GUI_W,
               "Backspace/Esc back to list", C_DIM);
}

static void note_render_edit() {
    make_label(g_content, 0, 0, GUI_W, "New note (Enter saves)", C_INK);
    lv_obj_t *box = make_box(g_content, 0, 14, GUI_W, 56, C_WHITE,
                             LV_OPA_COVER, 4);
    lv_obj_set_style_border_color(box, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_t *tx = make_label(box, 4, 4, GUI_W - 12,
                              s_note_edit.c_str(), C_INK);
    lv_label_set_long_mode(tx, LV_LABEL_LONG_WRAP);
    make_label(g_content, 0, HINT_Y, GUI_W,
               "Enter save  Esc cancel", C_DIM);
}

static void note_render() {
    if (!g_content) return;
    lv_obj_clean(g_content);
    lv_obj_set_scroll_dir(g_content, LV_DIR_NONE);
    s_note_scroll = nullptr;
    if (s_note_mode == NOTE_VIEW) note_render_view();
    else if (s_note_mode == NOTE_EDIT) note_render_edit();
    else note_render_list();
}

static bool note_key(uint8_t code, char ch) {
    if (s_note_mode == NOTE_EDIT) {
        if (code == 0x28) {  // Enter: save
            if (!s_note_edit.empty()) {
                note_save(s_note_edit);
            }
            s_note_edit.clear();
            s_note_mode = NOTE_LIST;
            note_reload();
            note_render();
            return true;
        }
        if (code == 0x29) {  // Esc: cancel
            s_note_edit.clear();
            s_note_mode = NOTE_LIST;
            note_render();
            return true;
        }
        if (code == 0x2A) {
            if (!s_note_edit.empty()) s_note_edit.pop_back();
            note_render();
            return true;
        }
        if (ch && s_note_edit.size() < 200) {
            s_note_edit.push_back(ch);
            note_render();
        }
        return true;
    }

    if (s_note_mode == NOTE_VIEW) {
        if (code == 0x29 || code == 0x2A) {
            s_note_mode = NOTE_LIST;
            note_render();
            return true;
        }
        if (code == 0x52 || code == 0x51) {
            if (s_note_scroll && lv_obj_is_valid(s_note_scroll)) {
                lv_obj_scroll_by(s_note_scroll, 0,
                                 code == 0x52 ? -18 : 18, LV_ANIM_OFF);
            }
        }
        return true;
    }

    // LIST
    if (code == 0x52) {
        if (s_note_sel > 0) { --s_note_sel; note_render(); }
        return true;
    }
    if (code == 0x51) {
        if (s_note_sel + 1 < static_cast<int>(s_note_rows.size())) {
            ++s_note_sel; note_render();
        }
        return true;
    }
    if (code == 0x28) {  // Enter: open
        if (s_note_sel < 0 ||
            s_note_sel >= static_cast<int>(s_note_rows.size())) {
            return true;
        }
        s_note_slot = note_parse_slot(s_note_rows[s_note_sel]);
        s_note_view = note_show(s_note_slot);
        s_note_mode = NOTE_VIEW;
        note_render();
        return true;
    }
    if (code == 0x11) {  // N: new note
        s_note_edit.clear();
        s_note_mode = NOTE_EDIT;
        note_render();
        return true;
    }
    if (code == 0x07) {  // D: delete selected
        if (s_note_sel >= 0 &&
            s_note_sel < static_cast<int>(s_note_rows.size())) {
            int slot = note_parse_slot(s_note_rows[s_note_sel]);
            if (slot >= 0) note_delete(slot);
            note_reload();
            note_render();
        }
        return true;
    }
    if (code == 0x29 || code == 0x2A) {
        return false;  // root list: let the shell close the window
    }
    return true;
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
    } else if (id == 3) {
        calc_build(content);
    } else if (id == 4) {
        s_note_mode = NOTE_LIST;
        note_reload();
        note_render();
    }
}

bool gui_app_key(int id, uint8_t code, char ch) {
    if (id == 1) return files_key(code, ch);
    if (id == 3) return calc_key(code, ch);
    if (id == 4) return note_key(code, ch);
    return false;
}

void gui_app_hide(int id) {
    if (id == 2 && s_set_timer) {
        lv_timer_delete(s_set_timer);
        s_set_timer = nullptr;
    }
}

}  // namespace win11
