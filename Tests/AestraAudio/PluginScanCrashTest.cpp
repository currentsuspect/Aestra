// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginScanCrashTest — a plugin that crashes while it is scanned does not take Aestra with it, on any system.
//
// A beta user reported that Aestra closed at every start, right after it scanned their plugins (26 Dec 2026). On Windows every
// plugin was scanned inside the app; on Linux a CLAP that crashed the helper was then loaded in the app as well. If either comes
// back, this test does not fail a check: it ends with exit code 3, the plugin's own.

#include "../Support/TestTempDirectory.h"
#include "Plugin/PluginScanner.h"
#include "PluginHostProcess.h"

#include <cerrno>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++g_failures;
}
void setVariable(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const fs::path helper = argv[1], fixture = argv[2];
    const Aestra::Tests::ScopedTempDirectory scope{"PluginScanCrash"};
    const fs::path plugins = scope.path() / "plugins", mark = scope.path() / "loaded";
    fs::create_directories(plugins);
    fs::copy_file(fixture, plugins / "Boom.clap");
#if defined(__linux__) && defined(__x86_64__)
    const fs::path inside = plugins / "Boom.vst3" / "Contents" / "x86_64-linux";
    fs::create_directories(inside);
    fs::copy_file(fixture, inside / "Boom.so");
#elif defined(_WIN32)
    fs::copy_file(fixture, plugins / "Boom.vst3");
#endif
    setVariable("AESTRA_TEST_CRASH_MARK", mark.string());

    const auto scan = [&](const fs::path& file) {
        std::error_code ec;
        fs::remove(mark, ec);
        PluginScanner scanner;
        return scanner.rescanPlugin(file);
    };
    setVariable("AESTRA_PLUGIN_HOST_PATH", helper.string());
    check(scan(plugins / "Boom.clap").empty(), "a CLAP that crashes when loaded is left out");
    check(fs::exists(mark), "premise: it was loaded, and ended the process that loaded it");
#if defined(AESTRA_TEST_HAS_VST3) && (defined(_WIN32) || (defined(__linux__) && defined(__x86_64__)))
    check(scan(plugins / "Boom.vst3").empty(), "a VST3 that crashes when loaded is left out");
    check(fs::exists(mark), "premise: it was loaded too");
#endif

    // The way the app does it: a whole folder, on the scanner's own thread's code.
    {
        PluginScanner scanner;
        scanner.clearSearchPaths();
        scanner.addSearchPath(plugins);
        scanner.setFirstLoadWarningCallback([](const fs::path&, const std::string&) { return true; });
        const auto found = scanner.scanBlocking();
        bool any = false;
        for (const auto& info : found) any = any || info.path.parent_path() == plugins;
        check(!found.empty() && !any, "a scan of the folder goes on to its end, with Aestra's own plugins in the list");
    }

    // No helper: the app does not try it itself.
    setVariable("AESTRA_PLUGIN_HOST_PATH", (scope.path() / "no-such-helper").string());
    check(scan(plugins / "Boom.clap").empty() && !fs::exists(mark), "without the helper a CLAP is not loaded at all");
    check(scan(plugins / "Boom.vst3").empty() && !fs::exists(mark), "nor a VST3");

#ifndef _WIN32
    // A helper can die between the check that it runs and the write. The write must fail, not end the app with SIGPIPE.
    {
        const fs::path deaf = scope.path() / "deaf-helper";
        std::ofstream(deaf) << "#!/bin/sh\nexec 0<&-\necho deaf\nexec sleep 5\n"; // still running, and nobody reads
        fs::permissions(deaf, fs::perms::owner_all);
        PluginHostProcess process(deaf);
        const bool started = process.start();
        std::string said;
        check(started && process.readLine(said, std::chrono::seconds(10)) && said == "deaf" && process.isRunning(),
              "premise: the helper runs and has stopped listening");
        check(!process.sendLine("PING"), "a command to a helper that is gone fails, and the app lives");
    }
    // A long answer can come in pieces, with the scanner looking for a cancel in between.
    {
        const fs::path slow = scope.path() / "slow-helper";
        std::ofstream(slow) << "#!/bin/sh\nread command\nprintf 'OK 612e62,'\nsleep 1\nprintf '536c6f77,,,\\n'\nread command\n";
        fs::permissions(slow, fs::perms::owner_all);
        setVariable("AESTRA_PLUGIN_HOST_PATH", slow.string());
        const auto found = scan(plugins / "Boom.clap");
        check(found.size() == 1 && found[0].name == "Slow", "an answer that comes in two parts is read whole");
        PluginScanner scanner;
        scanner.cancelAndJoin();
        check(scanner.rescanPlugin(plugins / "Boom.clap").size() == 1, "a folder scan cancelled earlier does not cut a single file's short");
    }
    // A plugin can hold off the polite way to end its helper.
    {
        const fs::path stubborn = scope.path() / "stubborn-helper";
        std::ofstream(stubborn) << "#!/bin/sh\ntrap '' TERM\necho $$\nexec sleep 20\n";
        fs::permissions(stubborn, fs::perms::owner_all);
        PluginHostProcess process(stubborn);
        std::string said;
        check(process.start() && process.readLine(said, std::chrono::seconds(10)) && !said.empty(), "premise: a helper that will not end");
#ifdef __linux__
        // Filled from the side and without waiting, because a pipe is not 64 KiB everywhere.
        const int pipe = open(("/proc/" + said + "/fd/0").c_str(), O_WRONLY | O_NONBLOCK);
        while (pipe >= 0 && write(pipe, "x", 1) == 1) {}
        check(pipe >= 0 && errno == EAGAIN, "premise: its pipe is full, and it reads nothing");
        if (pipe >= 0) close(pipe);
#endif
        const auto start = std::chrono::steady_clock::now();
        process.stop();
        check(std::chrono::steady_clock::now() - start < std::chrono::seconds(5), "is ended all the same, in good time");
    }
#endif

    std::cout << (g_failures ? "FAILED" : "plugin scan crash passed") << std::endl;
    return g_failures ? 1 : 0;
}
