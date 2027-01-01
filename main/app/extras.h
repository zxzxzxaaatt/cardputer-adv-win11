#pragma once

#include <string>

namespace win11 {

// Raw ADC pin voltage in mV (the board's battery divider ratio is not yet
// calibrated on real hardware; est_battery_mv applies a provisional 1:2).
int batt_pin_mv();
int batt_est_mv();

// Persistent memo store (NVS), up to 8 slots.
void note_save(const std::string &text);
std::string note_list();          // multi-line summary; empty if none
std::string note_show(int slot);  // full text; empty if invalid
bool note_delete(int slot);
void note_clear_all();

// Expression evaluator: + - * / ( ) and decimals. Returns NaN on error.
double calc_eval(const std::string &expr, bool &ok);

}  // namespace win11
