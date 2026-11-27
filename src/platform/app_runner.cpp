/*
 * SPDX-License-Identifier: MIT
 */

#include "app_runner.h"

#include <cerrno>
#include <cstring>

#if !USE_DESKTOP
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace platform {

RunResult run_blocking(const std::string& command) {
    RunResult result;
#if USE_DESKTOP
    result.error = "simulator: would run '" + command + "'";
    return result;
#else
    const pid_t pid = fork();
    if (pid < 0) {
        result.error = std::string("fork failed: ") + std::strerror(errno);
        return result;
    }
    if (pid == 0) {
        execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    result.started = true;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            result.error = std::string("waitpid failed: ") + std::strerror(errno);
            return result;
        }
    }
    if (WIFEXITED(status)) result.exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) result.exit_code = 128 + WTERMSIG(status);
    if (result.exit_code == 127) result.error = "command not found";
    return result;
#endif
}

} // namespace platform
