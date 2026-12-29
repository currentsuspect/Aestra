// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Crashes on purpose, in a second copy of this program, and reads what was left behind.

#include "../../Source/App/CrashCatcher.h"
#include "../../tools/crash/CrashRecord.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace Aestra;
namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

volatile int* volatile s_nowhere = reinterpret_cast<volatile int*>(uintptr_t{64}); // no memory there; not null, which UBSan would stop at before the crash

// Recursive on purpose.
#if defined(_MSC_VER)
#pragma warning(disable : 4717)
#elif defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Winfinite-recursion"
#endif
int useUpTheStack(int depth) {
    volatile char room[4096];
    room[depth % 4096] = static_cast<char>(depth);
    return useUpTheStack(depth + 1) + room[(depth * 7) % 4096];
}

int crashAs(const std::string& how, const std::string& record) {
    if (!CrashCatcher::install(fs::path(record), "1.2.3-test")) return 90;
    if (how == "nothing") return 0;
    if (how == "null") *s_nowhere = 1;
    if (how == "thread") std::thread([] { *s_nowhere = 1; }).join();
    if (how == "exception") std::thread([] { throw std::runtime_error("the reason\nin two lines"); }).join();
    if (how == "abort") std::abort();
    if (how == "stack") return useUpTheStack(0);
#if defined(__linux__) && defined(__x86_64__)
    if (how == "ruined") __asm__ volatile("mov $1, %rsp\n\tmov $1, %rbp\n\tud2"); // nothing left to walk
#endif
    return 91;
}

/// Runs this program again with @p how; true when it ended badly. @p signal: which one ended it (not on Windows).
bool endsBadly(const std::string& self, const std::string& how, const fs::path& record, int* signal = nullptr) {
#ifdef _WIN32
    (void)signal;
    std::wstring command = L"\"" + fs::path(self).wstring() + L"\" --crash " + std::wstring(how.begin(), how.end()) + L" \"" + record.wstring() + L"\"";
    STARTUPINFOW start{};
    start.cb = sizeof(start);
    PROCESS_INFORMATION p{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &p)) return false;
    const bool ended = WaitForSingleObject(p.hProcess, 60000) == WAIT_OBJECT_0;
    DWORD code = 0;
    GetExitCodeProcess(p.hProcess, &code);
    if (!ended) TerminateProcess(p.hProcess, 1);
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return ended && code != 0 && code != 90 && code != 91;
#else
    const pid_t child = fork();
    if (child == 0) {
        execl(self.c_str(), self.c_str(), "--crash", how.c_str(), record.c_str(), static_cast<char*>(nullptr));
        _exit(92);
    }
    int status = 0;
    waitpid(child, &status, 0);
    if (signal) *signal = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    return WIFSIGNALED(status); // it must still die of the signal: the system's own core dump depends on that
#endif
}

CrashRecord read(const fs::path& path) {
    std::ifstream in(path);
    return readCrashRecord(in);
}

void testReader() {
    std::istringstream linux_("aestra-crash 1\nreason: SIGSEGV\nmessage: \naddress: 0x7f0000001234\naddress: 0x5000201000\naddress: 0x1\n"
                              "map: 5000000000-5000100000 r--p 00000000 08:02 12 /home/amina/My Apps/Aestra\n"
                              "map: 5000100000-5000900000 r-xp 00100000 08:02 12 /home/amina/My Apps/Aestra\n"
                              "map: 7f0000000000-7f0000100000 r-xp 00000000 08:02 13 /usr/lib/libc.so.6\n"
                              "map: 7f0000200000-7f0000300000 rw-p 00000000 00:00 0 \n");
    const CrashRecord r = readCrashRecord(linux_);
    check(r.valid && r.reason == "SIGSEGV" && r.frames.size() == 3, "a Linux record is read");
    check(r.frames[0] == "libc.so.6+0x1234", "a library's place: " + r.frames[0]);
    check(r.frames[1] == "Aestra+0x201000", "counted from the start of the file, folder left out: " + r.frames[1]);
    check(r.frames[2] == "unknown", "an address in no file is unknown");
    check(whereItCrashed(r) == "Aestra+0x201000", "Aestra's own place is named, not the library's");

    std::istringstream cut("aestra-crash 1\nreason: SIG");
    check(readCrashRecord(cut).valid, "a record cut short still counts");
    std::istringstream other("something else\nreason: x\n");
    check(!readCrashRecord(other).valid, "another file does not");
    std::istringstream windows("aestra-crash 1\r\nreason: access violation\r\nframe: C:\\Users\\Amina\\Aestra.exe+0x10\r\n");
    check(whereItCrashed(readCrashRecord(windows)) == "Aestra.exe+0x10", "Windows line ends and folders are taken off");
}

void testRealCrashes(const std::string& self) {
    const fs::path dir = fs::temp_directory_path() / fs::u8path("aestra crash \xC3\xA9 " + std::to_string(std::hash<std::string>{}(self)));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string me = CrashText::fileName(self);
    const std::string stem = me.substr(0, me.find(".exe"));
    for (const std::string how : {"null", "thread", "exception", "abort", "stack"}) {
        const fs::path record = dir / (how + ".crash");
        check(endsBadly(self, how, record), how + ": the program still ends as a crash");
        const CrashRecord r = read(record);
        check(r.valid && !r.reason.empty() && r.version == "1.2.3-test", how + ": written down, reason \"" + r.reason + "\"");
        bool named = false;
        for (const std::string& frame : r.frames) named = named || frame.rfind(stem, 0) == 0;
        check(named, how + ": names a place in the program, " + std::to_string(r.frames.size()) + " places, first " + (r.frames.empty() ? "none" : r.frames.front()));
        if (how == "exception") check(r.message == "the reason in two lines", "exception: says why, on one line: \"" + r.message + "\"");
#ifdef _WIN32
        std::error_code ec;
        const auto size = fs::file_size(fs::path(record).replace_extension(".dmp"), ec);
        check(!ec && size > 1024 && size < 3 * 1024 * 1024, how + ": a small dump beside it, " + std::to_string(ec ? 0 : size / 1024) + " KB");
#endif
    }
#if defined(__linux__) && defined(__x86_64__)
    const auto begun = std::chrono::steady_clock::now();
#ifdef __SANITIZE_THREAD__
    constexpr bool kSanitized = true; // its runtime puts its own handler in front, and that one dies of the ruined stack first
#else
    constexpr bool kSanitized = false;
#endif
    int signal = 0;
    check(endsBadly(self, "ruined", dir / "ruined.crash", &signal) && (kSanitized || signal == SIGILL), "a ruined stack: the program still ends by the first signal");
    const CrashRecord ruined = read(dir / "ruined.crash");
    check(ruined.reason == "SIGILL" && whereItCrashed(ruined).rfind(stem, 0) == 0, "a ruined stack: the place is known, " + whereItCrashed(ruined));
    check(std::chrono::steady_clock::now() - begun < std::chrono::seconds(8), "and nothing waits for the alarm");
#endif
    const fs::path quiet = dir / "nothing.crash";
    check(!endsBadly(self, "nothing", quiet) && !fs::exists(quiet), "a normal end leaves nothing");
    CrashCatcher::note(quiet, "1.2.3-test", "caught in\nmain");
    check(read(quiet).message == "caught in main", "an error main() caught is written down too");
    std::error_code ec;
    fs::remove_all(dir, ec);
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::strcmp(argv[1], "--crash") == 0) return crashAs(argv[2], argv[3]);
    testReader();
#if defined(__linux__) || defined(_WIN32) // the catcher is not on macOS yet
    testRealCrashes(fs::absolute(argv[0]).string());
#endif
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
