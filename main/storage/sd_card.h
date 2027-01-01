#pragma once

#include <cstdint>
#include <string>

namespace win11 {

struct SdInfo {
    bool mounted = false;
    char card_type[12] = {};
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
};

// Mount the onboard microSD over SPI2 (SCK=40 MOSI=14 MISO=39 CS=12).
// Spawns a delayed background mount task; never blocks boot and never
// aborts if no card is present.
void sd_init();
bool sd_ready();
SdInfo sd_info();

// List a directory as one multi-line text block (D/F marker + size).
std::string sd_list(const std::string &path);

// Read a text file bounded by max_bytes. Returns "" on failure and sets err.
std::string sd_read_text(const std::string &path, int max_bytes,
                         std::string &err);

// Overwrite a text file. Returns false and sets err on failure.
bool sd_write_text(const std::string &path, const std::string &content,
                   std::string &err);

// Resolve a user-supplied path/name under the /sd mount root and reject
// parent-directory traversal. Returns "" if the path is unsafe.
std::string sd_resolve(const std::string &user_path);

}  // namespace win11
