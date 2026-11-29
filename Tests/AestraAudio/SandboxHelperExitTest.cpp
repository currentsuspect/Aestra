// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxHelperExitTest — the sandbox helper exits promptly when it is told to, however its input arrives.
//
// The helper has a pipe thread that reads commands and hands most of them to the main thread. EXIT used to `return` from
// main() while the pipe thread was blocked waiting for EXIT to finish, so main()'s locals (the hand-over's mutex and
// condition variable) were destroyed under a waiting thread and the process never exited. ClapScanAllTest hit it in CI: it
// sends "SCANALL ...\nEXIT\n" in one write, closes stdin and waits for the helper to end.

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) {
        ++g_failures;
    }
}

struct Outcome {
    bool launched = false;
    bool exited = false;
    int status = -1;
    std::vector<std::string> lines;
    bool cleanExit() const { return exited && WIFEXITED(status) && WEXITSTATUS(status) == 0; }
};

// Starts the helper, writes @p input, closes stdin only when @p closeStdin, collects reply lines and waits up to @p limitMs.
Outcome run(const std::string& input, bool closeStdin, int limitMs) {
    Outcome result;
    int in[2] = {-1, -1}, out[2] = {-1, -1};
    if (pipe(in) != 0) return result;
    if (pipe(out) != 0) {
        close(in[0]); close(in[1]);
        return result;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        return result; // never write to a pipe nobody reads, never wait on an invalid pid
    }
    if (pid == 0) {
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        execl(HELPER_PATH, HELPER_PATH, "--stdio", static_cast<char*>(nullptr));
        _exit(127);
    }
    result.launched = true;
    close(in[0]);
    close(out[1]);
    const bool wrote = write(in[1], input.data(), input.size()) == static_cast<ssize_t>(input.size());
    if (closeStdin || !wrote) close(in[1]);

    // Read replies and watch for the exit together, so a helper that answers but never ends, or ends without answering, shows.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(limitMs);
    std::string line;
    int status = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        pollfd p{out[0], POLLIN, 0};
        if (::poll(&p, 1, 5) > 0) {
            char ch;
            const ssize_t n = read(out[0], &ch, 1);
            if (n == 1) {
                if (ch == '\n') { result.lines.push_back(line); line.clear(); }
                else line += ch;
                continue;
            }
        }
        if (waitpid(pid, &status, WNOHANG) == pid) {
            result.exited = true;
            result.status = status;
            break;
        }
    }
    if (!result.exited) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
    }
    if (!closeStdin && wrote) close(in[1]);
    close(out[0]);
    return result;
}
} // namespace

int main() {
    std::signal(SIGPIPE, SIG_IGN); // a helper that dies must fail a check, not kill the test

    // Pipelined commands then end of input, as ClapScanAllTest sends them. Several runs, because it is a race. Both commands
    // must be answered, so a helper that drops the second one cannot pass.
    int hung = 0, bad = 0;
    for (int i = 0; i < 12; ++i) {
        const Outcome o = run("PING\nEXIT\n", true, 3000);
        if (!o.launched || !o.exited) ++hung;
        else if (!o.cleanExit() || o.lines.size() < 2 || o.lines[0] != "OK PONG" || o.lines[1] != "OK EXIT") ++bad;
    }
    check(hung == 0, "EXIT right behind another command, then end of input, always lets the helper exit (hung: " +
                         std::to_string(hung) + " of 12)");
    check(bad == 0, "answering OK PONG then OK EXIT, and exiting with status 0 (" + std::to_string(bad) + " wrong of 12)");

    // EXIT with stdin left OPEN: the helper must stop because of EXIT, not because its input ended.
    const Outcome alone = run("EXIT\n", false, 3000);
    check(alone.cleanExit() && !alone.lines.empty() && alone.lines[0] == "OK EXIT",
          "EXIT on its own, stdin still open, answers OK EXIT and the helper exits with status 0");

    // End of input without EXIT also ends the helper, cleanly, after answering what it had.
    const Outcome eof = run("PING\n", true, 3000);
    check(eof.cleanExit() && !eof.lines.empty() && eof.lines[0] == "OK PONG",
          "end of input alone ends the helper with status 0, after answering the pending PING");

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "sandbox helper exit passed\n";
    return 0;
}
