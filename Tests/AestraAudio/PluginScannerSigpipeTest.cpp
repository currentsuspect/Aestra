// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "Plugin/PluginScanner.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#ifndef _WIN32
#include "../Support/TestTempDirectory.h"

#include <csignal>
#include <pthread.h>
#include <thread>
#include <unistd.h>
#endif

namespace {
void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

#ifndef _WIN32
std::string findFalseExecutable() {
    const char* candidates[] = {"/bin/false", "/usr/bin/false", "/usr/local/bin/false"};
    for (const char* candidate : candidates) {
        if (access(candidate, X_OK) == 0) {
            return candidate;
        }
    }
    return {};
}
#endif
} // namespace

int main() {
#ifdef _WIN32
    std::cout << "[SKIP] PluginScannerSigpipeTest is Unix-only\n";
    return 0;
#else
    const Aestra::Tests::ScopedTempDirectory dirScope{"PluginScannerSigpipe"};
    const auto& dir = dirScope.path();
    const auto clapPath = dir / "broken.clap";
    {
        std::ofstream out(clapPath, std::ios::binary);
        out << "not a clap plugin";
    }

    const std::string falseExecutable = findFalseExecutable();
    if (falseExecutable.empty()) {
        std::cout << "[SKIP] PluginScannerSigpipeTest: no false executable found\n";
        return 0;
    }

    const char* previous = std::getenv("AESTRA_PLUGIN_HOST_PATH");
    const std::string previousValue = previous ? previous : "";
    setenv("AESTRA_PLUGIN_HOST_PATH", falseExecutable.c_str(), 1);

    // The default action must be live for this to prove anything: an ignored SIGPIPE would hide the bug.
    std::signal(SIGPIPE, SIG_DFL);
    {
        sigset_t unblock;
        sigemptyset(&unblock);
        sigaddset(&unblock, SIGPIPE);
        pthread_sigmask(SIG_UNBLOCK, &unblock, nullptr);
    }

    Aestra::Audio::PluginScanner scanner;
    const auto plugins = scanner.rescanPlugin(clapPath);

    // The app scans on a worker thread while the UI thread runs with SIGPIPE unblocked. Every scan against a helper
    // that has already exited writes to a closed pipe (its EXIT, at the least). On macOS the kernel raises that
    // SIGPIPE on the process, not on the writing thread, so the worker's own signal block did not catch it and this
    // thread took it and died: PluginFirstLoadApprovalTest's scanAsync case, on the nightly macOS lane. Several
    // rounds, because which thread the kernel picks is its choice; with the fix there is no signal to pick a thread
    // for.
    {
        bool workerFinished = false;
        std::thread worker([&] {
            for (int i = 0; i < 20; ++i) {
                (void)scanner.rescanPlugin(clapPath);
            }
            workerFinished = true;
        });
        worker.join();
        require(workerFinished, "Worker-thread scans against a dead helper finish without killing the process");
    }

    if (previous) {
        setenv("AESTRA_PLUGIN_HOST_PATH", previousValue.c_str(), 1);
    } else {
        unsetenv("AESTRA_PLUGIN_HOST_PATH");
    }

#ifdef AESTRA_TEST_HAS_CLAP
    require(plugins.empty(), "Broken out-of-process CLAP scan should not return plugin metadata");
#else
    if (!plugins.empty()) {
        require(plugins.front().format == Aestra::Audio::PluginFormat::CLAP, "Fallback plugin format should be CLAP");
        require(plugins.front().id == "broken", "Core fallback should only use the broken CLAP filename");
    }
#endif

    std::cout << "[PASS] PluginScannerSigpipeTest\n";
    return 0;
#endif
}
