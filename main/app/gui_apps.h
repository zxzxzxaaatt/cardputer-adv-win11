#pragma once

#include <cstdint>

#include "lvgl.h"

namespace win11 {

// GUI application ids match ui_shell's AppId enum (1=Files, 2=Settings).
// content is the title-bar-free area created by the window framework.
void gui_app_show(int id, lv_obj_t *content);

// Handle a physical-key press for an open GUI app. Returns true when the
// key was consumed (the caller should not apply generic handling).
// code is the HID usage code; ch is the printable ASCII char (0 for keys).
bool gui_app_key(int id, uint8_t code, char ch);

// Stop internal timers (e.g. Settings refresh) when an app is hidden.
void gui_app_hide(int id);

}  // namespace win11
