// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ChildProcess.h"

#include <cstring>
#include <thread>

#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace Aestra {

#ifdef _WIN32

ChildProcess::~ChildProcess() = default;
bool ChildProcess::supported() {
    return false;
}
bool ChildProcess::start(const ChildProcessOptions&, std::string* error) {
    if (error)
        *error = "starting a helper program is not supported on this platform yet";
    return false;
}
void ChildProcess::closeStdin() {}
void ChildProcess::closeStdout() {}
void ChildProcess::closeStderr() {}
bool ChildProcess::waitForExit(std::chrono::milliseconds, int&) {
    return true;
}
int ChildProcess::reap(std::chrono::milliseconds) {
    return 0;
}
std::string ChildProcess::describeStatus(int) {
    return "ended";
}
bool ChildProcess::exitedNormally(int) {
    return false;
}
int ChildProcess::exitCode(int) {
    return -1;
}
bool ChildProcess::noSigpipeOnWrite(int) {
    return true;
}
ChildProcess::ScopedSigpipeBlock::ScopedSigpipeBlock() {}
ChildProcess::ScopedSigpipeBlock::~ScopedSigpipeBlock() {}
ChildProcessResult runChildProcess(const ChildProcessRun&) {
    ChildProcessResult result;
    result.startError = "starting a helper program is not supported on this platform yet";
    return result;
}

#else

namespace {

void closeFd(int& fd) {
    if (fd >= 0)
        ::close(fd);
    fd = -1;
}

constexpr auto kTick = std::chrono::milliseconds(50);

// Close-on-exec from birth where the kernel offers it: a second worker spawning between pipe()
// and an F_SETFD loop could inherit the first job's pipe ends and hold them open past exec.
bool pipeCloexec(int fds[2]) {
#if defined(__linux__)
    if (::pipe2(fds, O_CLOEXEC) == 0)
        return true;
    if (errno != ENOSYS && errno != EINVAL)
        return false;
#endif
    if (::pipe(fds) != 0)
        return false;
    for (int fd : {fds[0], fds[1]}) {
        const int flags = ::fcntl(fd, F_GETFD, 0);
        if (flags < 0 || ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0) {
            ::close(fds[0]);
            ::close(fds[1]);
            fds[0] = -1;
            fds[1] = -1;
            return false;
        }
    }
    return true;
}

} // namespace

bool ChildProcess::noSigpipeOnWrite(int fd) {
#if defined(__APPLE__) && defined(F_SETNOSIGPIPE)
    return fd >= 0 && ::fcntl(fd, F_SETNOSIGPIPE, 1) == 0;
#else
    (void)fd;
    return true;
#endif
}

static_assert(sizeof(sigset_t) <= 256, "ScopedSigpipeBlock storage must hold a sigset_t");

ChildProcess::ScopedSigpipeBlock::ScopedSigpipeBlock() {
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    m_valid = pthread_sigmask(SIG_BLOCK, &mask, reinterpret_cast<sigset_t*>(m_previous)) == 0;
}

ChildProcess::ScopedSigpipeBlock::~ScopedSigpipeBlock() {
    if (!m_valid)
        return;
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
#if defined(__APPLE__)
    sigset_t pending;
    while (sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE) == 1) {
        int sig = 0;
        const int result = sigwait(&mask, &sig);
        if (result == EINTR)
            continue;
        if (result != 0)
            break;
    }
#else
    const timespec none{0, 0};
    while (sigtimedwait(&mask, nullptr, &none) > 0) {}
#endif
    pthread_sigmask(SIG_SETMASK, reinterpret_cast<sigset_t*>(m_previous), nullptr);
}

ChildProcess::~ChildProcess() {
    closeStdin();
    closeStdout();
    closeStderr();
    if (m_pid > 0)
        reap(std::chrono::milliseconds(0));
}

bool ChildProcess::supported() {
    return true;
}

bool ChildProcess::start(const ChildProcessOptions& options, std::string* error) {
    const auto fail = [&](const std::string& why) {
        if (error)
            *error = why;
        closeStdin();
        closeStdout();
        closeStderr();
        return false;
    };
    if (m_pid > 0)
        return fail("a helper is already running");
    if (options.argv.empty() || options.argv[0].empty())
        return fail("no program to start");

    int toChild[2] = {-1, -1};
    int fromChild[2] = {-1, -1};
    int errChild[2] = {-1, -1};
    const auto closeAll = [&]() {
        for (int* p : {toChild, fromChild, errChild}) {
            closeFd(p[0]);
            closeFd(p[1]);
        }
    };
    if ((options.pipeStdin && !pipeCloexec(toChild)) || (options.pipeStdout && !pipeCloexec(fromChild)) ||
        (options.pipeStderr && !pipeCloexec(errChild))) {
        closeAll();
        return fail("could not start the helper (pipe failed)");
    }

    std::vector<char*> args;
    for (const auto& a : options.argv)
        args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    // No chdir: the child inherits our working directory.
    pid_t pid = -1;
    if (options.niceness == 0) {
        posix_spawn_file_actions_t actions;
        posix_spawnattr_t attr;
        bool actionsReady = ::posix_spawn_file_actions_init(&actions) == 0;
        bool attrReady = ::posix_spawnattr_init(&attr) == 0;
        int setupError = 0;
        if (!actionsReady || !attrReady)
            setupError = ENOMEM;
#if defined(POSIX_SPAWN_CLOEXEC_DEFAULT)
        if (setupError == 0) {
            short flags = 0;
            setupError = ::posix_spawnattr_getflags(&attr, &flags);
            if (setupError == 0)
                setupError = ::posix_spawnattr_setflags(&attr, static_cast<short>(flags | POSIX_SPAWN_CLOEXEC_DEFAULT));
        }
#endif
        if (setupError == 0 && options.pipeStdin)
            setupError = ::posix_spawn_file_actions_adddup2(&actions, toChild[0], STDIN_FILENO);
        if (setupError == 0 && options.pipeStdout)
            setupError = ::posix_spawn_file_actions_adddup2(&actions, fromChild[1], STDOUT_FILENO);
        if (setupError == 0 && options.pipeStderr)
            setupError = ::posix_spawn_file_actions_adddup2(&actions, errChild[1], STDERR_FILENO);
        const int spawnError =
            setupError == 0 ? ::posix_spawn(&pid, options.argv[0].c_str(), &actions, &attr, args.data(), environ)
                            : setupError;
        if (actionsReady)
            posix_spawn_file_actions_destroy(&actions);
        if (attrReady)
            posix_spawnattr_destroy(&attr);
        if (spawnError != 0) {
            closeAll();
            return fail("could not start the helper (" + std::string(std::strerror(spawnError)) + ")");
        }
    } else {
        // posix_spawn cannot change niceness, and doing it from the parent afterwards would leave a window in which the
        // helper has already started threads at normal priority. fork, set it, exec. Only async-signal-safe calls in
        // the child; a failed exec reports its errno through a close-on-exec pipe.
        int report[2] = {-1, -1};
        if (!pipeCloexec(report)) {
            closeAll();
            return fail("could not start the helper (pipe failed)");
        }
        const int in = toChild[0], out = fromChild[1], err = errChild[1];
        const int nice = options.niceness;
        pid = ::fork();
        if (pid < 0) {
            const int e = errno;
            closeFd(report[0]);
            closeFd(report[1]);
            closeAll();
            return fail("could not start the helper (" + std::string(std::strerror(e)) + ")");
        }
        if (pid == 0) {
            if (options.pipeStdin)
                ::dup2(in, STDIN_FILENO);
            if (options.pipeStdout)
                ::dup2(out, STDOUT_FILENO);
            if (options.pipeStderr)
                ::dup2(err, STDERR_FILENO);
            ::setpriority(PRIO_PROCESS, 0, ::getpriority(PRIO_PROCESS, 0) + nice);
            ::execv(args[0], args.data());
            const int e = errno;
            const ssize_t ignored = ::write(report[1], &e, sizeof(e));
            (void)ignored;
            ::_exit(127);
        }
        closeFd(report[1]);
        int childErrno = 0;
        ssize_t got;
        do {
            got = ::read(report[0], &childErrno, sizeof(childErrno));
        } while (got < 0 && errno == EINTR);
        closeFd(report[0]);
        if (got == static_cast<ssize_t>(sizeof(childErrno))) {
            int status = 0;
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            closeAll();
            return fail("could not start the helper (" + std::string(std::strerror(childErrno)) + ")");
        }
    }
    m_pid = static_cast<int>(pid);
    closeFd(toChild[0]);
    closeFd(fromChild[1]);
    closeFd(errChild[1]);
    m_stdin = toChild[1];
    noSigpipeOnWrite(m_stdin); // a helper that exits before reading all of its stdin must not kill us
    m_stdout = fromChild[0];
    m_stderr = errChild[0];
    return true;
}

void ChildProcess::closeStdin() {
    closeFd(m_stdin);
}
void ChildProcess::closeStdout() {
    closeFd(m_stdout);
}
void ChildProcess::closeStderr() {
    closeFd(m_stderr);
}

bool ChildProcess::waitForExit(std::chrono::milliseconds budget, int& status) {
    if (m_pid <= 0)
        return true;
    const auto deadline = std::chrono::steady_clock::now() + budget;
    for (;;) {
        const pid_t r = ::waitpid(m_pid, &status, WNOHANG);
        if (r == m_pid) {
            m_pid = -1;
            return true;
        }
        if (r < 0 && errno != EINTR) {
            m_pid = -1; // already reaped / not ours
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// Same ladder as the plugin scanner: ask, wait, then insist; always reap.
int ChildProcess::reap(std::chrono::milliseconds graceBeforeTerm) {
    int status = 0;
    if (m_pid <= 0)
        return status;
    if (waitForExit(graceBeforeTerm, status))
        return status;
    ::kill(m_pid, SIGTERM);
    if (waitForExit(std::chrono::milliseconds(1000), status))
        return status;
    ::kill(m_pid, SIGKILL);
    while (::waitpid(m_pid, &status, 0) < 0 && errno == EINTR) {}
    m_pid = -1;
    return status;
}

std::string ChildProcess::describeStatus(int status) {
    if (WIFEXITED(status))
        return "exited with status " + std::to_string(WEXITSTATUS(status));
    if (WIFSIGNALED(status))
        return "killed by signal " + std::to_string(WTERMSIG(status));
    return "ended";
}

bool ChildProcess::exitedNormally(int status) {
    return WIFEXITED(status);
}
int ChildProcess::exitCode(int status) {
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

ChildProcessResult runChildProcess(const ChildProcessRun& run) {
    ChildProcessResult result;
    ChildProcess::ScopedSigpipeBlock noSigpipe;
    ChildProcess child;
    try {
    ChildProcessOptions options;
    options.argv = run.argv;
    options.niceness = run.niceness;
    options.pipeStdin = true;
    options.pipeStdout = true;
    options.pipeStderr = true;
    if (!child.start(options, &result.startError))
        return result;
    result.started = true;

    ::fcntl(child.stdinFd(), F_SETFL, ::fcntl(child.stdinFd(), F_GETFL) | O_NONBLOCK);
    const auto deadline = std::chrono::steady_clock::now() + run.timeout;
    size_t written = 0;
    if (run.stdinText.empty())
        child.closeStdin();

    const auto drain = [&](int& fd, std::string& into, bool isErr) {
        char chunk[65536];
        const ssize_t n = ::read(fd, chunk, sizeof(chunk));
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            return;
        if (n <= 0) {
            isErr ? child.closeStderr() : child.closeStdout();
            return;
        }
        if (into.size() < run.maxOutputBytes)
            into.append(chunk, std::min(static_cast<size_t>(n), run.maxOutputBytes - into.size()));
    };

    bool killed = false;
    auto lastTick = std::chrono::steady_clock::now();
    while (child.stdoutFd() >= 0 || child.stderrFd() >= 0) {
        if (run.onTick && std::chrono::steady_clock::now() - lastTick >= std::chrono::milliseconds(250)) {
            lastTick = std::chrono::steady_clock::now();
            run.onTick();
        }
        if (run.stop && run.stop->load()) {
            result.stopped = true;
            killed = true;
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            result.timedOut = true;
            killed = true;
            break;
        }
        pollfd fds[3];
        int count = 0;
        int outIdx = -1, errIdx = -1, inIdx = -1;
        if (child.stdoutFd() >= 0) {
            outIdx = count;
            fds[count++] = {child.stdoutFd(), POLLIN, 0};
        }
        if (child.stderrFd() >= 0) {
            errIdx = count;
            fds[count++] = {child.stderrFd(), POLLIN, 0};
        }
        if (child.stdinFd() >= 0) {
            inIdx = count;
            fds[count++] = {child.stdinFd(), POLLOUT, 0};
        }
        const int ready = ::poll(fds, static_cast<nfds_t>(count), static_cast<int>(kTick.count()));
        if (ready < 0 && errno != EINTR)
            break;
        if (ready <= 0)
            continue;
        if (inIdx >= 0 && (fds[inIdx].revents & (POLLOUT | POLLERR | POLLHUP))) {
            const ssize_t n = ::write(child.stdinFd(), run.stdinText.data() + written, run.stdinText.size() - written);
            if (n > 0)
                written += static_cast<size_t>(n);
            else if (n < 0 && errno != EINTR && errno != EAGAIN)
                written = run.stdinText.size(); // the child closed its stdin: nothing more to give
            if (written >= run.stdinText.size())
                child.closeStdin();
        }
        if (outIdx >= 0 && (fds[outIdx].revents & (POLLIN | POLLHUP | POLLERR))) {
            int fd = child.stdoutFd();
            drain(fd, result.stdoutText, false);
        }
        if (errIdx >= 0 && (fds[errIdx].revents & (POLLIN | POLLHUP | POLLERR))) {
            int fd = child.stderrFd();
            drain(fd, result.stderrText, true);
        }
    }

    int status = 0;
    if (killed) {
        status = child.reap(std::chrono::milliseconds(0));
        result.exited = false;
        if (WIFSIGNALED(status))
            result.signal = WTERMSIG(status);
        return result;
    }
    // Both streams are closed; the child is ending (or has a descendant keeping nothing open). Give it the rest of
    // the time, then insist — in slices, so cancellation still lands during this wait (a helper that closes its
    // streams and keeps running must not outwait the stop flag).
    bool exitedNow = false;
    while (!exitedNow) {
        if (run.stop && run.stop->load()) {
            result.stopped = true;
            status = child.reap(std::chrono::milliseconds(0));
            result.exited = false;
            if (WIFSIGNALED(status))
                result.signal = WTERMSIG(status);
            return result;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            result.timedOut = true;
            status = child.reap(std::chrono::milliseconds(0));
            if (WIFSIGNALED(status))
                result.signal = WTERMSIG(status);
            return result;
        }
        exitedNow = child.waitForExit(kTick, status);
    }
    result.exited = true;
    if (WIFEXITED(status))
        result.exitStatus = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
        result.signal = WTERMSIG(status);
    return result;
    } catch (...) {
        try {
            if (child.running())
                child.reap(std::chrono::milliseconds(0));
        } catch (...) {}
        result.exited = false;
        return result;
    }
}

#endif // _WIN32

} // namespace Aestra
