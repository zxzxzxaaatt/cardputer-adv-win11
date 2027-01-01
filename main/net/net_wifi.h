#pragma once

#include <cstdint>

namespace win11 {

enum class NetState {
    Idle = 0,
    Provisioning,
    Connecting,
    Online,
    Failed,
};

struct NetStatus {
    NetState state = NetState::Idle;
    char ssid[33] = {};
    char ip[16] = {};
    bool time_synced = false;
};

// Initializes NVS/WiFi/event loop. If credentials exist it connects as STA,
// otherwise it opens the "Cardputer-Win11" provisioning AP + web page.
void net_init();

// Ctrl+W: (re)open the provisioning AP and web config page.
void net_start_provisioning();

NetStatus net_get_status();
const char *net_state_name(NetState s);

}  // namespace win11
