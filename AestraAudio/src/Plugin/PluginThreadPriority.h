// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// A plugin may run its own threads at real-time priority, and some do it for drawing: Vital's two render threads ask for
// 50, above the helper's audio thread (48) and level with the app's own. While they drew, the plugin's sound waited.
// Nothing in the helper matters more than the audio, so any other thread at or above it is moved to just below.

#if defined(__linux__)
#include <cstdlib>
#include <dirent.h>
#include <sched.h>
#include <sys/types.h>

namespace AestraHelper {

/// Moves every real-time thread of this process at @p audioPriority or higher, except @p audioThread, to one below it.
/// Its policy is kept. Returns how many were moved. Not for the audio thread: it reads /proc.
inline int keepThreadsBelowAudio(pid_t audioThread, int audioPriority) {
    if (audioThread <= 0 || audioPriority <= 1) return 0;
    DIR* tasks = opendir("/proc/self/task");
    if (!tasks) return 0;
    int moved = 0;
    while (const dirent* entry = readdir(tasks)) {
        const auto thread = static_cast<pid_t>(std::atoi(entry->d_name)); // "." and ".." read as 0
        if (thread <= 0 || thread == audioThread) continue;
        const int policy = sched_getscheduler(thread);
        const int kind = policy & ~SCHED_RESET_ON_FORK;
        sched_param param{};
        if (policy < 0 || (kind != SCHED_FIFO && kind != SCHED_RR) || sched_getparam(thread, &param) != 0) continue;
        if (param.sched_priority < audioPriority) continue;
        param.sched_priority = audioPriority - 1;
        if (sched_setscheduler(thread, policy, &param) == 0) ++moved;
    }
    closedir(tasks);
    return moved;
}

} // namespace AestraHelper
#endif
