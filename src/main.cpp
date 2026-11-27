/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "wallpaper.h"

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    // Launcher-start hook (ExecStartPre of APPLaunch.service): re-pick the Random wallpaper, no UI. Always
    // exits 0 so it can never stop the launcher from starting.
    if (argc > 1 && std::strcmp(argv[1], "--at-launcher-start") == 0) {
        std::string error;
        if (!model::at_launcher_start(model::default_paths(), &error))
            std::fprintf(stderr, "czwall: %s\n", error.c_str());
        return 0;
    }
    app::Application application;
    return application.run();
}
