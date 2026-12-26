// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// One running AestraPluginHost and the line-by-line conversation with it. Used to play a plugin (OutOfProcessPluginInstance,
// where the functions are) and to scan one (PluginScanner). Internal to AestraAudio.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/types.h>
#endif

namespace Aestra {
namespace Audio {

#ifdef _WIN32
// Owns one Win32 HANDLE. start() juggles five of them across four exit paths, and
// every future early return would otherwise have to remember the right subset of
// CloseHandle calls by hand.
class ScopedHandle {
public:
    ScopedHandle() = default;
    explicit ScopedHandle(HANDLE handle) : m_handle(handle) {}
    ~ScopedHandle() { reset(); }

    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    void reset(HANDLE handle = nullptr) {
        if (m_handle && m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
        }
        m_handle = handle;
    }

    HANDLE get() const { return m_handle; }
    HANDLE* put() { return &m_handle; }

    // Hand ownership to a long-lived member once the call has fully succeeded.
    HANDLE release() {
        HANDLE handle = m_handle;
        m_handle = nullptr;
        return handle;
    }

    explicit operator bool() const { return m_handle && m_handle != INVALID_HANDLE_VALUE; }

private:
    HANDLE m_handle = nullptr;
};
#endif

class PluginHostProcess {
public:
    explicit PluginHostProcess(std::string executablePath) : m_executablePath(std::move(executablePath)) {}
    ~PluginHostProcess() { stop(); }

    bool start();
    void stop();
    bool isRunning();
    bool sendLine(const std::string& line);
    /// @p comingBack: a reply still half here at the timeout is kept for the next call, which must come. Otherwise it is
    /// given up, and the framing with it.
    bool readLine(std::string& line, std::chrono::milliseconds timeout, bool comingBack = false);

    // True once a command or a response was truncated part-way through a line.
    // The newline framing cannot be recovered from that: the next read returns the
    // tail of the abandoned response, so every later request/response pair is
    // mismatched. Callers must fail the instance instead of continuing to talk.
    //
    // A reply that arrives complete but late is sendCommandLocked()'s business: the
    // helper answers every command with one line, in order, so it counts the replies
    // still owed and drops them before it reads its own.
    bool framingLost() const { return m_framingLost; }
    /// Gives up on a reply of which only a part came. @return false when there is no such part.
    bool abandonHalfReply() { return !m_readCarry.empty() && (m_framingLost = true); }

    /// How many times the reply pipe was read. A reply costs a read or two however long it is; the test that
    /// pins this is ClapSandboxParamsTest (one read per byte made a hex block reply cost about 4,100).
    uint64_t readCalls() const { return m_readCalls.load(std::memory_order_relaxed); }

private:
    static constexpr size_t kMaxLineBytes = 128ull << 20; // one saved state in hex; longer: a broken child

    std::string m_executablePath;
    bool m_framingLost = false;
    // Bytes read past the current line. A bulk read can cross a response boundary,
    // so the remainder is kept here rather than thrown away. Both platforms read in bulk.
    std::string m_readCarry;
    std::atomic<uint64_t> m_readCalls{0};
#ifdef _WIN32
    ScopedHandle m_process;     // child process
    ScopedHandle m_stdinWrite;  // our end of the child's stdin
    ScopedHandle m_stdoutRead;  // our end of the child's stdout
#else
    // Written when the helper is reaped, read from the worker and the UI without a lock (isRunning): atomic.
    std::atomic<pid_t> m_pid{-1};
    int m_stdinFd = -1;
    int m_stdoutFd = -1;
#endif
};

} // namespace Audio
} // namespace Aestra
