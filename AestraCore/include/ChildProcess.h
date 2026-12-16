// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// ChildProcess — start a helper program, talk to it over pipes, and always reap it.
//
// Extracted from MuseRenderOffload (FD-104) so the next helper that needs a child process (Denoise, FD-105) does not
// copy fork/exec. Two levels:
//
//   ChildProcess::start()  the pieces: pipes to the child's stdin/stdout/(stderr), a reap ladder (ask, wait, insist).
//                          For protocols that go back and forth (the snapshot render helper).
//   runChildProcess()      one call: feed stdin text, collect stdout and stderr, a timeout, a stop flag that kills the
//                          child (app shutdown). For a program that is run once to completion.
//
// POSIX only. On Windows nothing starts and ChildProcess::supported() is false, so callers say "unsupported" instead of
// guessing.

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace Aestra {

struct ChildProcessOptions {
    std::vector<std::string> argv; ///< argv[0] is the program, started as given (no PATH search)
    bool pipeStdin = true;         ///< false: the child inherits no stdin (/dev/null is not opened; it just gets none)
    bool pipeStdout = true;
    bool pipeStderr = false; ///< false: the child's stderr stays ours
    /// Added to the child's niceness before it runs anything (0 = leave it). A helper that crunches for minutes must
    /// never starve the owner's audio and UI threads: +10 (FD-105 / FD-106). Set in the child, before exec, so every
    /// thread the helper later starts inherits it.
    int niceness = 0;
};

class ChildProcess {
public:
    ChildProcess() = default;
    ~ChildProcess(); ///< closes the pipes and, if still running, kills and reaps the child
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    /// Whether this platform can start a child at all.
    static bool supported();

    /// Start the program. False sets @p error (a plain sentence, with the system's reason).
    bool start(const ChildProcessOptions& options, std::string* error);

    bool running() const { return m_pid > 0; }
    int stdinFd() const { return m_stdin; }
    int stdoutFd() const { return m_stdout; }
    int stderrFd() const { return m_stderr; }
    void closeStdin();
    void closeStdout();
    void closeStderr();

    /// Wait up to @p budget for the child to exit. True once it has (the child is then reaped and @p status is its
    /// wait status); false if it is still running.
    bool waitForExit(std::chrono::milliseconds budget, int& status);

    /// Ask, wait, then insist: wait @p graceBeforeTerm, then SIGTERM, one second, then SIGKILL. Always reaps.
    /// Returns the wait status. No-op (0) when the child is already gone.
    int reap(std::chrono::milliseconds graceBeforeTerm);

    /// "exited with status 3", "killed by signal 9", or "ended".
    static std::string describeStatus(int status);
    static bool exitedNormally(int status);
    static int exitCode(int status);

    /// A write() to the pipe @p fd whose reader is gone fails with EPIPE and raises no SIGPIPE at all. Call it on
    /// every write end that leads to a helper, as soon as the pipe exists.
    ///
    /// ScopedSigpipeBlock alone is not enough on macOS: XNU raises a pipe's SIGPIPE on the whole process, not on the
    /// writing thread, so a thread that blocked it does not catch it and the kernel hands it to another thread that
    /// did not (the UI thread, a test's main thread), and the default action kills the process. Linux raises it on
    /// the writing thread. No-op where the platform has no per-descriptor switch (it returns true there).
    static bool noSigpipeOnWrite(int fd);

    /// Raise by write() to a dead child must not kill the process: block SIGPIPE on this thread for the scope and
    /// drain what it raised. On macOS this only covers the calling thread: pair it with noSigpipeOnWrite().
    class ScopedSigpipeBlock {
    public:
        ScopedSigpipeBlock();
        ~ScopedSigpipeBlock();
        ScopedSigpipeBlock(const ScopedSigpipeBlock&) = delete;
        ScopedSigpipeBlock& operator=(const ScopedSigpipeBlock&) = delete;

    private:
        alignas(8) unsigned char m_previous[256]{};
        bool m_valid = false;
    };

private:
    int m_pid = -1;
    int m_stdin = -1;
    int m_stdout = -1;
    int m_stderr = -1;
};

struct ChildProcessRun {
    std::vector<std::string> argv;
    std::string stdinText;
    std::chrono::milliseconds timeout = std::chrono::minutes(5);
    /// Checked every tick; when it becomes true the child is killed and the run ends with stopped = true.
    const std::atomic<bool>* stop = nullptr;
    size_t maxOutputBytes =
        8u << 20;     ///< per stream; more than this is dropped (the child is not blocked: it is drained)
    int niceness = 0; ///< see ChildProcessOptions::niceness
    /// Called on the calling thread about four times a second while the child runs (progress polling).
    std::function<void()> onTick;
};

struct ChildProcessResult {
    bool started = false;
    std::string startError; ///< why it did not start (started == false)
    bool exited = false;    ///< it ended by itself (not killed by us)
    int exitStatus = -1;    ///< the exit code when exited and not signalled; -1 otherwise
    int signal = 0;         ///< the signal that ended it, if any
    bool timedOut = false;
    bool stopped = false;
    std::string stdoutText;
    std::string stderrText;

    bool ok() const { return started && exited && !timedOut && !stopped && signal == 0 && exitStatus == 0; }
};

/// Run to completion. Never throws; never leaves a child behind.
ChildProcessResult runChildProcess(const ChildProcessRun& run);

} // namespace Aestra
