/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>

namespace platform {

struct RunResult {
    bool started = false;
    int exit_code = -1;   // exit status, or 128 + signal number if it was killed
    std::string error;
};

// Runs `command` with /bin/sh -c and waits for it, like the launcher's ExecBlocking.
// The child stays in our process group on purpose: the launcher's hold-ESC watchdog kills our whole
// group, so a stuck child can never outlive us. The caller must stop drawing before and redraw after.
// In the desktop simulator nothing is run; it only reports what would have been started.
RunResult run_blocking(const std::string& command);

} // namespace platform
