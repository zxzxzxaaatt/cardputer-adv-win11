#pragma once
#include "cardputer_keyboard.h"

#include <functional>

void bsp_keyboard_init(std::function<void(const KeyEvent &)> on_event);
