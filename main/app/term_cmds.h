#pragma once

#include <string>

namespace win11 {

// Handle M2 utility terminal commands (sd/ls/cat/calc/note/batt).
// Returns true when the command was recognized; `out` is the multi-line
// human-readable result.
bool term_extra_exec(const std::string &cmd, std::string &out);

// Save an already-assembled terminal session to a file on the SD card.
// `name` may be empty (defaults to terminal.txt). Fills `msg`.
bool term_save_session(const std::string &name, const std::string &text,
                        std::string &msg);

}  // namespace win11
