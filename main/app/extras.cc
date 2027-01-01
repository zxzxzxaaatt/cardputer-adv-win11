#include "app/extras.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "nvs.h"

namespace win11 {

static const char *TAG = "win11_extras";

// ---------------- Battery (provisional divider) ----------------

int batt_pin_mv() {
    adc_oneshot_unit_handle_t adc = nullptr;
    adc_oneshot_unit_init_cfg_t unit_cfg = {};
    unit_cfg.unit_id = ADC_UNIT_1;
    if (adc_oneshot_new_unit(&unit_cfg, &adc) != ESP_OK) return -1;

    adc_oneshot_chan_cfg_t chan_cfg = {};
    chan_cfg.atten = ADC_ATTEN_DB_12;
    chan_cfg.bitwidth = ADC_BITWIDTH_12;
    adc_oneshot_config_channel(adc, ADC_CHANNEL_9, &chan_cfg);

    int raw = 0;
    adc_oneshot_read(adc, ADC_CHANNEL_9, &raw);
    adc_oneshot_del_unit(adc);
    // 12-bit raw -> pin voltage under a nominal 3.3V full scale.
    return raw * 3300 / 4095;
}

int batt_est_mv() {
    int pin = batt_pin_mv();
    if (pin < 0) return -1;
    // Provisional 1:2 divider; calibrate against a real multimeter later.
    return pin * 2;
}

// ---------------- Persistent notes (NVS) ----------------

static constexpr const char *NOTE_NS = "win11note";
static constexpr int NOTE_SLOTS = 8;

static void note_key(int slot, char *buf, size_t n) {
    snprintf(buf, n, "n%d", slot);
}

void note_save(const std::string &text) {
    if (text.empty()) return;
    nvs_handle_t h;
    if (nvs_open(NOTE_NS, NVS_READWRITE, &h) != ESP_OK) return;

    int32_t seq = 0;
    nvs_get_i32(h, "seq", &seq);
    int slot = static_cast<int>(seq % NOTE_SLOTS);

    char key[16];
    note_key(slot, key, sizeof(key));
    nvs_set_str(h, key, text.c_str());
    nvs_set_i32(h, "seq", seq + 1);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "note saved slot %d (%u bytes)", slot, (unsigned)text.size());
}

static std::string note_read(int slot) {
    nvs_handle_t h;
    if (nvs_open(NOTE_NS, NVS_READONLY, &h) != ESP_OK) return "";
    char key[16];
    note_key(slot, key, sizeof(key));
    size_t len = 0;
    if (nvs_get_str(h, key, nullptr, &len) != ESP_OK || len == 0) {
        nvs_close(h);
        return "";
    }
    std::string out(len, '\0');
    nvs_get_str(h, key, out.data(), &len);
    nvs_close(h);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::string note_list() {
    std::string out;
    int count = 0;
    for (int i = 0; i < NOTE_SLOTS; ++i) {
        std::string t = note_read(i);
        if (t.empty()) continue;
        char line[96];
        const char *preview = t.c_str();
        int plen = static_cast<int>(t.size());
        if (plen > 40) plen = 40;
        snprintf(line, sizeof(line), "[%d] %.40s%s", i, preview,
                 t.size() > 40 ? "..." : "");
        out += line;
        out += "\n";
        ++count;
    }
    if (count == 0) out = "(no notes) use: note save <text>";
    return out;
}

std::string note_show(int slot) {
    if (slot < 0 || slot >= NOTE_SLOTS) return "invalid slot (0-7)";
    std::string t = note_read(slot);
    return t.empty() ? "(empty slot)" : t;
}

bool note_delete(int slot) {
    if (slot < 0 || slot >= NOTE_SLOTS) return false;
    nvs_handle_t h;
    if (nvs_open(NOTE_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    char key[16];
    note_key(slot, key, sizeof(key));
    esp_err_t e = nvs_erase_key(h, key);
    nvs_commit(h);
    nvs_close(h);
    return e == ESP_OK;
}

void note_clear_all() {
    nvs_handle_t h;
    if (nvs_open(NOTE_NS, NVS_READWRITE, &h) != ESP_OK) return;
    for (int i = 0; i < NOTE_SLOTS; ++i) {
        char key[16];
        note_key(i, key, sizeof(key));
        nvs_erase_key(h, key);
    }
    nvs_commit(h);
    nvs_close(h);
}

// ---------------- Calculator (recursive descent) ----------------

namespace {

struct CalcParser {
    const char *p;
    bool ok = true;

    explicit CalcParser(const char *s) : p(s) {}

    void skip_ws() { while (*p == ' ' || *p == '\t') ++p; }

    double parse_expr() {
        double v = parse_term();
        skip_ws();
        while (*p == '+' || *p == '-') {
            char op = *p++;
            double r = parse_term();
            v = (op == '+') ? v + r : v - r;
            skip_ws();
        }
        return v;
    }

    double parse_term() {
        double v = parse_factor();
        skip_ws();
        while (*p == '*' || *p == '/') {
            char op = *p++;
            double r = parse_factor();
            if (op == '/') {
                if (r == 0.0) { ok = false; return 0.0; }
                v /= r;
            } else {
                v *= r;
            }
            skip_ws();
        }
        return v;
    }

    double parse_factor() {
        skip_ws();
        if (*p == '(') {
            ++p;
            double v = parse_expr();
            skip_ws();
            if (*p == ')') ++p;
            else ok = false;
            return v;
        }
        if (*p == '-') { ++p; return -parse_factor(); }
        if (*p == '+') { ++p; return parse_factor(); }
        char *end = nullptr;
        double v = strtod(p, &end);
        if (end == p) { ok = false; return 0.0; }
        p = end;
        return v;
    }
};

}  // namespace

double calc_eval(const std::string &expr, bool &ok) {
    CalcParser parser(expr.c_str());
    double v = parser.parse_expr();
    parser.skip_ws();
    if (*parser.p != '\0') parser.ok = false;
    ok = parser.ok;
    return v;
}

}  // namespace win11
