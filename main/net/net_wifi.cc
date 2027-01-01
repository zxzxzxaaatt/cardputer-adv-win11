#include "net/net_wifi.h"

#include <cstring>
#include <ctime>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace win11 {

static const char *TAG = "win11_net";

static NetState s_state = NetState::Idle;
static char s_ssid[33] = {};
static char s_ip[16] = {};
static int s_retry = 0;
static bool s_sntp_started = false;
static httpd_handle_t s_httpd = nullptr;

static const char *const STATE_NAME[5] = {
    "idle", "provisioning", "connecting", "online", "failed"};

const char *net_state_name(NetState s) {
    int i = static_cast<int>(s);
    if (i < 0 || i > 4) return "?";
    return STATE_NAME[i];
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// In-place URL-decode (handles %XX and '+').
static void url_decode(char *s) {
    char *r = s;
    while (*s) {
        if (*s == '%' && s[1] && s[2]) {
            int hi = hex_val(s[1]);
            int lo = hex_val(s[2]);
            if (hi >= 0 && lo >= 0) {
                *r++ = static_cast<char>(hi * 16 + lo);
                s += 3;
                continue;
            }
        }
        if (*s == '+') *r++ = ' ';
        else *r++ = *s;
        ++s;
    }
    *r = '\0';
}

static void save_creds(const char *ssid, const char *pass) {
    nvs_handle_t h;
    if (nvs_open("win11wifi", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_commit(h);
    nvs_close(h);
}

static bool load_creds(char *ssid, size_t ssid_len, char *pass, size_t pass_len) {
    nvs_handle_t h;
    if (nvs_open("win11wifi", NVS_READONLY, &h) != ESP_OK) return false;
    size_t a = ssid_len, b = pass_len;
    esp_err_t e1 = nvs_get_str(h, "ssid", ssid, &a);
    esp_err_t e2 = nvs_get_str(h, "pass", pass, &b);
    nvs_close(h);
    return e1 == ESP_OK && ssid[0] != '\0';
}

static const char *PROV_HTML = R"HTML(
<!doctype html><html><head><meta charset='utf-8'>
<meta name='viewport' content='width=device-width,initial-scale=1'>
<title>Cardputer Win11 WiFi</title>
<style>
body{font-family:system-ui,sans-serif;background:#0a2a6b;color:#fff;margin:0;padding:24px}
.card{max-width:340px;margin:20px auto;background:rgba(255,255,255,.1);border:1px solid #3a3a3a;border-radius:12px;padding:20px}
h2{margin:0 0 14px;font-weight:600}label{font-size:13px;color:#cfe0ff;display:block;margin:10px 0 4px}
input{width:100%;box-sizing:border-box;padding:10px;border-radius:8px;border:1px solid #555;background:#111;color:#fff;font-size:15px}
button{width:100%;margin-top:16px;padding:11px;border:0;border-radius:8px;background:#2d7dd2;color:#fff;font-size:15px;font-weight:600}
small{color:#9fb6e8}
</style></head><body><div class='card'>
<h2>Cardputer Win11 setup</h2>
<form method='post' action='/save'>
<label>Wi-Fi name (SSID)</label><input name='ssid' autocomplete='off' required>
<label>Password</label><input name='pass' type='password' autocomplete='off'>
<button type='submit'>Connect &amp; save</button>
</form>
<p><small>The device reboots and joins this network. Time is synced via NTP (UTC+8).</small></p>
</div></body></html>
)HTML";

static esp_err_t h_root(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, PROV_HTML);
}

static esp_err_t h_save(httpd_req_t *req) {
    char body[512] = {};
    int len = req->content_len;
    if (len > static_cast<int>(sizeof(body)) - 1) len = sizeof(body) - 1;
    int got = httpd_req_recv(req, body, len);
    if (got <= 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "read failed");
        return ESP_FAIL;
    }
    body[got] = '\0';

    char ssid[33] = {};
    char pass[65] = {};
    httpd_query_key_value(body, "ssid", ssid, sizeof(ssid));
    httpd_query_key_value(body, "pass", pass, sizeof(pass));
    url_decode(ssid);
    url_decode(pass);

    if (ssid[0] == '\0') {
        httpd_resp_sendstr(req, "<h2>SSID is empty.</h2>");
        return ESP_OK;
    }
    save_creds(ssid, pass);
    ESP_LOGI(TAG, "credentials saved for %s", ssid);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
        "<h2>Saved.</h2><p>Rebooting and connecting...</p>");
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
    return ESP_OK;
}

static void start_httpd() {
    if (s_httpd) return;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.max_uri_handlers = 4;
    cfg.lru_purge_enable = true;
    if (httpd_start(&s_httpd, &cfg) != ESP_OK) {
        ESP_LOGW(TAG, "httpd start failed");
        return;
    }
    httpd_uri_t root = {};
    root.uri = "/";
    root.method = HTTP_GET;
    root.handler = h_root;
    httpd_register_uri_handler(s_httpd, &root);

    httpd_uri_t save = {};
    save.uri = "/save";
    save.method = HTTP_POST;
    save.handler = h_save;
    httpd_register_uri_handler(s_httpd, &save);
    ESP_LOGI(TAG, "provisioning web server on :80");
}

static void start_ap() {
    s_state = NetState::Provisioning;
    esp_wifi_stop();  // ignore error if not started
    esp_wifi_set_mode(WIFI_MODE_APSTA);

    wifi_config_t ap = {};
    std::strcpy(reinterpret_cast<char *>(ap.ap.ssid), "Cardputer-Win11");
    ap.ap.ssid_len = 16;
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    esp_wifi_start();
    start_httpd();
    ESP_LOGI(TAG, "AP 'Cardputer-Win11' open, join it then open http://192.168.4.1");
}

static void on_wifi_event(void *arg, esp_event_base_t base,
                          int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_START) {
            esp_wifi_connect();
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            s_ip[0] = '\0';
            if (s_retry < 5) {
                ++s_retry;
                s_state = NetState::Connecting;
                esp_wifi_connect();
            } else {
                ESP_LOGW(TAG, "STA connect failed, opening provisioning AP");
                start_ap();
            }
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *ev = static_cast<const ip_event_got_ip_t *>(data);
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_state = NetState::Online;
        s_retry = 0;
        ESP_LOGI(TAG, "got IP %s", s_ip);
        if (!s_sntp_started) {
            s_sntp_started = true;
            esp_sntp_config_t sn = ESP_NETIF_SNTP_DEFAULT_CONFIG("ntp.aliyun.com");
            esp_netif_sntp_init(&sn);
            ESP_LOGI(TAG, "SNTP started (ntp.aliyun.com)");
        }
    }
}

static void fallback_task(void *arg) {
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(20000));
    if (s_state != NetState::Online) {
        ESP_LOGW(TAG, "no network after 20s, entering provisioning");
        start_ap();
    }
    vTaskDelete(nullptr);
}

void net_init() {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wc));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi_event, nullptr, nullptr));

    char ssid[33] = {};
    char pass[65] = {};
    if (load_creds(ssid, sizeof(ssid), pass, sizeof(pass))) {
        std::strncpy(s_ssid, ssid, sizeof(s_ssid) - 1);
        wifi_config_t st = {};
        std::strncpy(reinterpret_cast<char *>(st.sta.ssid), ssid, sizeof(st.sta.ssid) - 1);
        std::strncpy(reinterpret_cast<char *>(st.sta.password), pass,
                     sizeof(st.sta.password) - 1);
        st.sta.threshold.authmode = WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &st));
        ESP_ERROR_CHECK(esp_wifi_start());
        s_state = NetState::Connecting;
        xTaskCreate(fallback_task, "net_fallback", 2048, nullptr, 2, nullptr);
        ESP_LOGI(TAG, "connecting to saved SSID '%s'", ssid);
    } else {
        ESP_LOGI(TAG, "no credentials, start provisioning");
        start_ap();
    }
}

void net_start_provisioning() {
    ESP_LOGI(TAG, "manual provisioning requested (Ctrl+W)");
    start_ap();
}

NetStatus net_get_status() {
    NetStatus st;
    st.state = s_state;
    std::strncpy(st.ssid, s_ssid, sizeof(st.ssid) - 1);
    std::strncpy(st.ip, s_ip, sizeof(st.ip) - 1);
    st.time_synced = (time(nullptr) > 1700000000);
    return st;
}

}  // namespace win11
