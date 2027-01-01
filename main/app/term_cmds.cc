#include "app/term_cmds.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "app/extras.h"
#include "storage/sd_card.h"

namespace win11 {

static std::string trim_ws(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static std::string lower(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return s;
}

// Split first token; `rest` is the trimmed remainder (spaces preserved).
static std::string first_word(const std::string &line, std::string &rest) {
    size_t a = line.find_first_not_of(" \t");
    if (a == std::string::npos) { rest.clear(); return ""; }
    size_t b = line.find_first_of(" \t", a);
    if (b == std::string::npos) {
        rest.clear();
        return lower(line.substr(a));
    }
    rest = trim_ws(line.substr(b));
    return lower(line.substr(a, b - a));
}

static std::string mb(uint64_t bytes) {
    char b[32];
    snprintf(b, sizeof(b), "%llu MB", (unsigned long long)(bytes / (1024ULL * 1024ULL)));
    return b;
}

bool term_extra_exec(const std::string &cmd, std::string &out) {
    std::string rest;
    std::string word = first_word(cmd, rest);
    if (word.empty()) return false;

    if (word == "sd" || word == "sdcard") {
        SdInfo info = sd_info();
        if (!info.mounted) {
            out = "SD not mounted. Insert a FAT32 microSD and reboot.";
        } else {
            char b[160];
            snprintf(b, sizeof(b),
                     "SD ready (%s)\n total %s  free %s\n mount /sd",
                     info.card_type, mb(info.total_bytes).c_str(),
                     mb(info.free_bytes).c_str());
            out = b;
        }
        return true;
    }

    if (word == "ls" || word == "dir") {
        out = sd_ready() ? sd_list(rest) : "SD not mounted.";
        return true;
    }

    if (word == "cat" || word == "type") {
        if (rest.empty()) { out = "usage: cat <file>"; return true; }
        if (!sd_ready()) { out = "SD not mounted."; return true; }
        std::string err;
        std::string txt = sd_read_text(rest, 4096, err);
        if (!err.empty()) out = "cat: " + err;
        else if (txt.empty()) out = "(empty file)";
        else out = txt;
        return true;
    }

    if (word == "calc") {
        if (rest.empty()) { out = "usage: calc 1+2*3"; return true; }
        bool ok = false;
        double v = calc_eval(rest, ok);
        if (!ok) out = "calc: invalid expression";
        else {
            char b[64];
            snprintf(b, sizeof(b), "%.6g", v);
            out = b;
        }
        return true;
    }

    if (word == "note") {
        std::string sub;
        std::string arg = first_word(rest, sub);
        if (arg == "save") {
            if (sub.empty()) { out = "usage: note save <text>"; return true; }
            note_save(sub);
            out = "note saved (NVS, 8 slots). use 'note list'.";
        } else if (arg == "list") {
            out = note_list();
        } else if (arg == "show") {
            int slot = atoi(sub.c_str());
            out = note_show(slot);
        } else if (arg == "del" || arg == "delete") {
            int slot = atoi(sub.c_str());
            out = note_delete(slot) ? "deleted" : "delete failed (bad slot?)";
        } else if (arg == "clear") {
            note_clear_all();
            out = "all notes cleared";
        } else {
            out = "usage: note save|list|show <n>|del <n>|clear";
        }
        return true;
    }

    if (word == "batt" || word == "battery") {
        int mv = batt_est_mv();
        if (mv < 0) out = "battery ADC unavailable";
        else {
            char b[96];
            snprintf(b, sizeof(b), "battery ~%d mV (%.2f V, provisional 2:1 divider)",
                     mv, mv / 1000.0);
            out = b;
        }
        return true;
    }

    return false;
}

bool term_save_session(const std::string &name, const std::string &text,
                        std::string &msg) {
    if (!sd_ready()) {
        msg = "SD not mounted; cannot save.";
        return false;
    }
    std::string safe = name;
    if (safe.empty()) safe = "terminal.txt";
    // Keep only filename-safe chars and strip any path components.
    std::string cleaned;
    for (char c : safe) {
        if (c == '/' || c == '\\') { cleaned.clear(); continue; }
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        cleaned.push_back(ok ? c : '_');
    }
    if (cleaned.empty() || cleaned == ".") cleaned = "terminal.txt";

    std::string err;
    if (!sd_write_text(cleaned, text, err)) {
        msg = "save failed: " + err;
        return false;
    }
    msg = "saved " + std::to_string(text.size()) + " bytes to /sd/" + cleaned;
    return true;
}

}  // namespace win11
