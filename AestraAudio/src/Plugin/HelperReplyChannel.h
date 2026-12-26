// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The sandbox helper's answers to the app, on a channel only the helper can write to.
//
// The app reads one line per command from the helper's standard output. Anything else printed there was read as an answer:
// a plugin's own printf, or our own log line, made the app take "[ERROR] ..." for the reply to an audio block, mark the plugin
// crashed, and be one answer out of step from then on. So the helper takes the pipe for itself before it loads anything, and
// points standard output at standard error, where prints are harmless.

#include <mutex>
#include <string>

#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace AestraHelper {

class ReplyChannel {
public:
    /// First thing in main(), before any other output and before a plugin is loaded.
    static void open() {
#ifdef _WIN32
        // A stream with nothing behind it has no descriptor (-2), and handing that to the runtime ends the process.
        if (_fileno(stdout) < 0) return;
        const int own = _dup(_fileno(stdout));
        if (own < 0) return; // answers keep going to standard output, as before
        _setmode(own, _O_BINARY); // a binary protocol: no "\r\n"
        if (_fileno(stderr) < 0 || _dup2(_fileno(stderr), _fileno(stdout)) != 0) {
            const int nowhere = _open("NUL", _O_WRONLY);
            if (nowhere >= 0) {
                _dup2(nowhere, _fileno(stdout));
                _close(nowhere);
            }
        }
        // A plugin with a C runtime of its own asks Windows for the handle, not our runtime.
        const intptr_t print = _get_osfhandle(_fileno(stdout));
        if (print != -1) SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(print));
#else
        const int own = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3); // not handed to programs a plugin starts
        if (own < 0) return;
        if (dup2(STDERR_FILENO, STDOUT_FILENO) < 0) {
            const int nowhere = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
            if (nowhere >= 0) {
                dup2(nowhere, STDOUT_FILENO);
                ::close(nowhere);
            }
        }
#endif
        descriptor() = own;
    }

    /// True for the one descriptor open() made: a check for descriptors inherited from the app (TESTFDS, #710) must not count it.
    static bool ownsFd(int fd) { return fd > 2 && fd == descriptor(); }

    /// Two threads answer: the pipe thread (audio blocks) and the main thread (everything else). One at a time, never one
    /// reply cut into the middle of another.
    static void send(const std::string& bytes) {
        static std::mutex one;
        std::lock_guard<std::mutex> lock(one);
        const char* data = bytes.data();
        size_t left = bytes.size();
        while (left > 0) {
#ifdef _WIN32
            const int n = _write(descriptor(), data, static_cast<unsigned>(left < 65536 ? left : 65536));
            if (n <= 0) return; // the app is gone
#else
            const ssize_t n = ::write(descriptor(), data, left);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return;
#endif
            data += n;
            left -= static_cast<size_t>(n);
        }
    }

private:
    static int& descriptor() {
#ifdef _WIN32
        static int fd = _fileno(stdout);
#else
        static int fd = STDOUT_FILENO;
#endif
        return fd;
    }
};

} // namespace AestraHelper
