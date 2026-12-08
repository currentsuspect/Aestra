// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ChildProcess (FD-105, extracted from MuseRenderOffload): exit status, stdout/stderr capture, stdin feed, timeout
// kill, stop-flag kill, a program that is not there.

#include "ChildProcess.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#ifdef _WIN32
int main() {
    std::cout << "SKIP: POSIX-only\n";
    return 0;
}
#else
using namespace Aestra;
using namespace std::chrono_literals;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& label) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << label << "\n";
    if (!ok)
        ++g_failures;
}
ChildProcessRun sh(const std::string& script) {
    ChildProcessRun r;
    r.argv = {"/bin/sh", "-c", script};
    return r;
}
} // namespace

int main() {
    {
        auto r = runChildProcess(sh("echo out; echo err 1>&2; exit 3"));
        check(r.started && r.exited && r.exitStatus == 3 && !r.ok(), "exit status 3 is reported, not ok");
        check(r.stdoutText == "out\n", "stdout captured");
        check(r.stderrText == "err\n", "stderr captured");
    }
    {
        auto r = runChildProcess(sh("exit 0"));
        check(r.ok(), "exit 0 is ok");
    }
    {
        auto run = sh("cat");
        run.stdinText = std::string(300000, 'x'); // bigger than a pipe: needs the interleaved write/read
        auto r = runChildProcess(run);
        check(r.ok() && r.stdoutText.size() == 300000, "stdin larger than a pipe round-trips through cat");
    }
    {
        auto run = sh("sleep 30");
        run.timeout = 300ms;
        const auto t0 = std::chrono::steady_clock::now();
        auto r = runChildProcess(run);
        const auto took = std::chrono::steady_clock::now() - t0;
        check(r.timedOut && !r.ok(), "a child that outlives its timeout is flagged timedOut");
        check(took < 5s, "...and is killed, not waited for");
    }
    {
        auto run = sh("sleep 30");
        std::atomic<bool> stop{false};
        run.stop = &stop;
        std::thread flip([&] {
            std::this_thread::sleep_for(200ms);
            stop = true;
        });
        const auto t0 = std::chrono::steady_clock::now();
        auto r = runChildProcess(run);
        flip.join();
        check(r.stopped && !r.ok(), "the stop flag kills the child");
        check(std::chrono::steady_clock::now() - t0 < 5s, "...promptly");
    }
    {
        auto run = sh("kill -9 $$");
        auto r = runChildProcess(run);
        check(r.started && r.signal == 9 && !r.ok(), "a child killed by a signal reports it and is not ok");
    }
    {
        ChildProcessRun run;
        run.argv = {"/nonexistent/helper"};
        auto r = runChildProcess(run);
        check(!r.started && !r.startError.empty() && !r.ok(), "a missing program does not start, with a reason");
    }
    return g_failures == 0 ? 0 : 1;
}
#endif
