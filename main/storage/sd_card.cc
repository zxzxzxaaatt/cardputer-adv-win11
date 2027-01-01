#include "storage/sd_card.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <utility>

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "driver/spi_master.h"
#include "driver/sdspi_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

namespace win11 {

static const char *TAG = "sd_card";

// Cardputer ADV microSD wiring (official M5 docs / schematic).
static constexpr gpio_num_t SD_PIN_SCK = GPIO_NUM_40;
static constexpr gpio_num_t SD_PIN_MOSI = GPIO_NUM_14;
static constexpr gpio_num_t SD_PIN_MISO = GPIO_NUM_39;
static constexpr gpio_num_t SD_PIN_CS = GPIO_NUM_12;
static constexpr const char *MOUNT_POINT = "/sd";

static volatile bool s_mounted = false;
static sdmmc_card_t *s_card = nullptr;

static void mount_task(void *arg) {
    (void)arg;
    // Let the boot sequence finish before the (possibly slow) card probe.
    vTaskDelay(pdMS_TO_TICKS(1200));

    // The SD card shares the SPI2 bus (separate from the display's SPI3).
    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num = SD_PIN_MOSI;
    bus_cfg.miso_io_num = SD_PIN_MISO;
    bus_cfg.sclk_io_num = SD_PIN_SCK;
    bus_cfg.quadwp_io_num = GPIO_NUM_NC;
    bus_cfg.quadhd_io_num = GPIO_NUM_NC;
    bus_cfg.max_transfer_sz = 4096;

    esp_err_t ret = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "spi bus init failed: %s", esp_err_to_name(ret));
        vTaskDelete(nullptr);
        return;
    }

    // IDF v5.2+/v6.x: the convenience mount takes an sdmmc_host_t and the
    // SPI bus must already be initialized (the bus_config is no longer a
    // parameter of esp_vfs_fat_sdspi_mount).
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.host_id = SPI2_HOST;
    slot_cfg.gpio_cs = SD_PIN_CS;

    esp_vfs_fat_mount_config_t mount_cfg = {};
    mount_cfg.format_if_mount_failed = false;
    mount_cfg.max_files = 4;
    mount_cfg.allocation_unit_size = 16 * 1024;

    ret = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot_cfg,
                                 &mount_cfg, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "mount failed: %s (no FAT32 card?)", esp_err_to_name(ret));
        spi_bus_free(SPI2_HOST);
        vTaskDelete(nullptr);
        return;
    }
    s_mounted = true;
    ESP_LOGI(TAG, "mounted at %s, card=%s", MOUNT_POINT,
             s_card ? s_card->cid.name : "?");
    vTaskDelete(nullptr);
}

void sd_init() {
    static bool started = false;
    if (started) return;
    started = true;
    xTaskCreatePinnedToCore(mount_task, "sd_mount", 4096, nullptr, 2,
                            nullptr, 0);
}

bool sd_ready() { return s_mounted; }

SdInfo sd_info() {
    SdInfo info;
    info.mounted = s_mounted;
    if (!s_mounted) return info;
    if (s_card) {
        snprintf(info.card_type, sizeof(info.card_type), "SD");
    }
    uint64_t total = 0, freeb = 0;
    if (esp_vfs_fat_info(MOUNT_POINT, &total, &freeb) == ESP_OK) {
        info.total_bytes = total;
        info.free_bytes = freeb;
    }
    return info;
}

std::string sd_resolve(const std::string &user_path) {
    std::string q = user_path;
    size_t a = q.find_first_not_of(" ");
    if (a == std::string::npos) q.clear();
    else q = q.substr(a);
    while (!q.empty() && (q[0] == '/' || q[0] == '\\')) q.erase(q.begin());
    if (q.find("..") != std::string::npos) return "";
    if (q.empty()) return MOUNT_POINT;
    return std::string(MOUNT_POINT) + "/" + q;
}

bool sd_scan(const std::string &path, std::vector<SdEntry> &out) {
    out.clear();
    std::string full = sd_resolve(path);
    if (full.empty()) return false;
    DIR *dir = opendir(full.c_str());
    if (!dir) return false;

    struct dirent *ent;
    while ((ent = readdir(dir)) != nullptr) {
        if (strcmp(ent->d_name, ".") == 0 ||
            strcmp(ent->d_name, "..") == 0)
            continue;
        std::string p = full;
        if (p.back() != '/') p += '/';
        p += ent->d_name;
        struct stat st;
        SdEntry e;
        e.name = ent->d_name;
        if (stat(p.c_str(), &st) == 0) {
            e.is_dir = S_ISDIR(st.st_mode);
            e.size = static_cast<uint64_t>(st.st_size);
        }
        out.push_back(std::move(e));
        if (out.size() >= 64) break;
    }
    closedir(dir);
    return true;
}

static std::string human_size(off_t bytes) {
    char buf[24];
    if (bytes >= 1024 * 1024)
        snprintf(buf, sizeof(buf), "%lldM", (long long)(bytes / (1024 * 1024)));
    else if (bytes >= 1024)
        snprintf(buf, sizeof(buf), "%lldK", (long long)(bytes / 1024));
    else
        snprintf(buf, sizeof(buf), "%lld", (long long)bytes);
    return buf;
}

std::string sd_list(const std::string &path) {
    std::string out;
    std::string full = sd_resolve(path);
    if (full.empty()) return "invalid path (no '..' allowed)";
    DIR *dir = opendir(full.c_str());
    if (!dir) return "cannot open dir: " + full + " (errno " +
                    std::to_string(errno) + ")";

    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != nullptr && count < 40) {
        if (strcmp(ent->d_name, ".") == 0 ||
            strcmp(ent->d_name, "..") == 0)
            continue;
        std::string p = full;
        if (p.back() != '/') p += '/';
        p += ent->d_name;
        struct stat st;
        char name[40];
        snprintf(name, sizeof(name), "%.30s", ent->d_name);
        char line[128];
        if (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(line, sizeof(line), "[D] %s", name);
        } else {
            snprintf(line, sizeof(line), "    %s  %s", name,
                     human_size(st.st_size).c_str());
        }
        out += line;
        out += "\n";
        ++count;
    }
    closedir(dir);
    if (count == 0) out = "(empty)";
    return out;
}

std::string sd_read_text(const std::string &path, int max_bytes,
                        std::string &err) {
    err.clear();
    std::string full = sd_resolve(path);
    if (full.empty()) { err = "invalid path"; return "";
    }
    FILE *f = fopen(full.c_str(), "rb");
    if (!f) { err = "open failed (errno " + std::to_string(errno) + ")"; return ""; }
    std::string buf;
    buf.resize(max_bytes + 1);
    size_t n = fread(buf.data(), 1, max_bytes, f);
    fclose(f);
    buf.resize(n);
    return buf;
}

bool sd_write_text(const std::string &path, const std::string &content,
                   std::string &err) {
    err.clear();
    std::string full = sd_resolve(path);
    if (full.empty()) { err = "invalid path"; return false; }
    FILE *f = fopen(full.c_str(), "wb");
    if (!f) { err = "create failed (errno " + std::to_string(errno) + ")"; return false; }
    size_t w = fwrite(content.data(), 1, content.size(), f);
    fclose(f);
    if (w != content.size()) {
        err = "short write (card full?)";
        return false;
    }
    return true;
}

}  // namespace win11
