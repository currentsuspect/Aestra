// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "CrashCatcher.h"

#include "../../tools/crash/CrashHandover.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <string>

#if defined(__linux__)
#include <csignal>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <ucontext.h>
#include <unistd.h>
#endif

namespace Aestra {
namespace CrashCatcher {
namespace {

// Fixed memory: a crash handler must not ask for more.
thread_local char s_message[256] = ""; // each thread its own: a second one that fails must not rewrite the first one's
char s_version[64] = "";

void rememberException() noexcept {
    try {
        if (const auto current = std::current_exception()) std::rethrow_exception(current);
    } catch (const std::exception& e) {
        std::snprintf(s_message, sizeof(s_message), "%s", e.what());
    } catch (...) {
        std::snprintf(s_message, sizeof(s_message), "an exception that is not std::exception");
    }
    for (char& c : s_message)
        if (c == '\n' || c == '\r') c = ' ';
}

} // namespace

void note(const std::filesystem::path& record, const char* version, const char* message) {
    std::string text = message ? message : "";
    for (char& c : text)
        if (c == '\n' || c == '\r') c = ' ';
    std::ofstream out(record, std::ios::trunc);
    out << "aestra-crash 1\nversion: " << version << "\nreason: closed by an error\nmessage: " << text << "\n";
}

#if defined(__linux__)

namespace {

char s_path[4096] = "";
std::atomic<bool> s_crashed{false};
std::atomic<pthread_t> s_writer{};   // the thread that writes, and the signal it is writing down
std::atomic<int> s_signal{0};
alignas(16) char s_stack[64 * 1024]; // the crash may be that the normal stack is full

// Only async-signal-safe calls from here on: no allocation, no locks, no stdio.
void put(int fd, const char* text) {
    size_t left = std::strlen(text);
    while (left > 0) {
        const ssize_t n = write(fd, text, left);
        if (n <= 0) return;
        text += n;
        left -= static_cast<size_t>(n);
    }
}

void putAddress(int fd, const void* address) {
    char text[32] = "address: 0x";
    auto value = reinterpret_cast<uintptr_t>(address);
    char digits[17];
    int count = 0;
    do { digits[count++] = "0123456789abcdef"[value & 15]; value >>= 4; } while (value && count < 16);
    size_t at = std::strlen(text);
    while (count > 0) text[at++] = digits[--count];
    text[at++] = '\n';
    text[at] = '\0';
    put(fd, text);
}

const char* nameOf(int signalNumber) {
    switch (signalNumber) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGFPE: return "SIGFPE";
    case SIGILL: return "SIGILL";
    case SIGABRT: return "SIGABRT";
    default: return "signal";
    }
}

/// Every line of /proc/self/maps, each with "map: " in front.
void putMaps(int fd) {
    const int maps = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (maps < 0) return;
    static char buffer[8192];
    bool lineStart = true;
    for (ssize_t n; (n = read(maps, buffer, sizeof(buffer) - 1)) > 0;) {
        buffer[n] = '\0';
        for (char* at = buffer; *at;) {
            if (lineStart) put(fd, "map: ");
            char* end = std::strchr(at, '\n');
            lineStart = end != nullptr;
            const char kept = end ? end[1] : '\0';
            if (end) end[1] = '\0';
            put(fd, at);
            if (!end) break;
            end[1] = kept;
            at = end + 1;
        }
    }
    close(maps);
}

/// End the way it would have ended without us, so the system's own core dump still happens.
void endBy(int signalNumber) {
    std::signal(signalNumber, SIG_DFL);
    sigset_t only;
    sigemptyset(&only);
    sigaddset(&only, signalNumber);
    pthread_sigmask(SIG_UNBLOCK, &only, nullptr);
    raise(signalNumber);
}

/// The instruction it happened at, from the kernel: right even when the stack is ruined.
const void* placeOf(const void* context) {
    const auto& machine = static_cast<const ucontext_t*>(context)->uc_mcontext;
#if defined(__x86_64__)
    return reinterpret_cast<const void*>(machine.gregs[REG_RIP]);
#elif defined(__aarch64__)
    return reinterpret_cast<const void*>(machine.pc);
#else
    (void)machine;
    return nullptr;
#endif
}

void onCrash(int signalNumber, siginfo_t*, void* context) {
    if (s_crashed.exchange(true)) {
        // The writer itself again: the stack it was walking is ruined. What it has written stays, and it ends as it began.
        if (pthread_equal(s_writer.load(), pthread_self())) return endBy(s_signal.load());
        for (;;) pause(); // another thread is already writing: it ends the process
    }
    s_signal = signalNumber;
    s_writer = pthread_self();
    alarm(10); // if any of this gets stuck, the process still ends
    const int fd = open(s_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) {
        put(fd, "aestra-crash 1\nversion: ");
        put(fd, s_version);
        put(fd, "\nreason: ");
        put(fd, nameOf(signalNumber));
        put(fd, "\nmessage: ");
        put(fd, s_message);
        put(fd, "\n");
        const void* const place = placeOf(context);
        if (place) putAddress(fd, place);
        putMaps(fd);
        // Last, because walking a ruined stack can fail. 0 is this function and 1 is the kernel's return into it.
        static void* frames[64];
        const int count = backtrace(frames, 64);
        for (int i = 2; i < count; ++i)
            if (i > 2 || frames[i] != place) putAddress(fd, frames[i]);
        fsync(fd);
        close(fd);
    }
    endBy(signalNumber);
}

} // namespace

bool install(const std::filesystem::path& record, const char* version) {
    std::snprintf(s_version, sizeof(s_version), "%s", version);
    const std::string path = record.string();
    if (path.empty() || path.size() >= sizeof(s_path)) return false;
    std::memcpy(s_path, path.c_str(), path.size() + 1);

    void* warm[4];
    backtrace(warm, 4); // the first call loads a library, which a handler may not do

    stack_t stack{};
    stack.ss_sp = s_stack;
    stack.ss_size = sizeof(s_stack);
    sigaltstack(&stack, nullptr);

    std::set_terminate([] {
        rememberException();
        std::abort();
    });

    struct sigaction action {};
    action.sa_sigaction = &onCrash;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    bool all = true;
    for (const int signalNumber : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT}) all = sigaction(signalNumber, &action, nullptr) == 0 && all;
    return all;
}

#elif defined(_WIN32)

namespace {

CrashHandover* s_handover = nullptr;
HANDLE s_crashed = nullptr, s_written = nullptr;
std::atomic<bool> s_once{false};

LONG WINAPI onCrash(EXCEPTION_POINTERS* exception) {
    if (s_once.exchange(true)) Sleep(INFINITE); // another thread is already being written down: it ends the process
    s_handover->thread = GetCurrentThreadId();
    s_handover->exception = reinterpret_cast<uint64_t>(exception);
    std::memcpy(s_handover->message, s_message, sizeof(s_handover->message));
    std::memcpy(s_handover->version, s_version, sizeof(s_handover->version));
    SetEvent(s_crashed);
    WaitForSingleObject(s_written, 20000); // a helper that is gone does not keep a dead window on the screen for ever
    return EXCEPTION_CONTINUE_SEARCH;      // Windows' own error reporting still sees it
}

/// abort() and friends end the process without an exception; make them one.
[[noreturn]] void raiseAsCrash() {
    RaiseException(kEndedOnPurpose, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    TerminateProcess(GetCurrentProcess(), 3);
    for (;;) {}
}

} // namespace

bool install(const std::filesystem::path& record, const char* version) {
    std::snprintf(s_version, sizeof(s_version), "%s", version);
    wchar_t self[32768];
    const DWORD length = GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    if (length == 0 || length >= std::size(self)) return false;
    const std::filesystem::path helper = std::filesystem::path(self).parent_path() / L"AestraCrashHelper.exe";

    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    const HANDLE shared = CreateFileMappingW(INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, sizeof(CrashHandover), nullptr);
    s_handover = shared ? static_cast<CrashHandover*>(MapViewOfFile(shared, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CrashHandover))) : nullptr;
    s_crashed = CreateEventW(&inherit, TRUE, FALSE, nullptr);
    s_written = CreateEventW(&inherit, TRUE, FALSE, nullptr);
    HANDLE process = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &process,
                    PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE | SYNCHRONIZE, TRUE, 0);
    if (!s_handover || !s_crashed || !s_written || !process) return false;

    // The helper gets these four handles and no others: a file Aestra has open would otherwise stay open in it.
    HANDLE handles[] = {process, shared, s_crashed, s_written};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::string memory(size, '\0');
    STARTUPINFOEXW start{};
    start.StartupInfo.cb = sizeof(start);
    start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
    if (!InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &size)) return false;
    UpdateProcThreadAttribute(start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), nullptr, nullptr);
    std::wstring command = L"\"" + helper.wstring() + L"\"";
    for (const HANDLE h : handles) command += L" " + std::to_wstring(reinterpret_cast<uintptr_t>(h));
    command += L" \"" + record.wstring() + L"\"";
    PROCESS_INFORMATION started{};
    const BOOL ok = CreateProcessW(helper.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                                   nullptr, nullptr, &start.StartupInfo, &started);
    DeleteProcThreadAttributeList(start.lpAttributeList);
    CloseHandle(process);
    CloseHandle(shared); // the view keeps it alive here
    if (!ok) return false;
    CloseHandle(started.hThread);
    CloseHandle(started.hProcess);

    ULONG reserve = 32 * 1024; // room to say so when the stack is what ran out
    SetThreadStackGuarantee(&reserve);
    SetUnhandledExceptionFilter(&onCrash);
    std::set_terminate([] {
        rememberException();
        raiseAsCrash();
    });
    // Windows keeps the terminate handler per thread: an error nobody caught on another one comes by here instead.
    std::signal(SIGABRT, [](int) {
        rememberException();
        raiseAsCrash();
    });
    _set_purecall_handler([] { raiseAsCrash(); });
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) { raiseAsCrash(); });
    return true;
}

#else

bool install(const std::filesystem::path&, const char*) { return false; }

#endif

} // namespace CrashCatcher
} // namespace Aestra
