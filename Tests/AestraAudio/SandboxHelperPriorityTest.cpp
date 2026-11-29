// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxHelperPriorityTest — the helper's audio thread runs at real-time priority where the system allows it.
//
// The app runs its own sandbox worker at SCHED_FIFO so it is never held back by ordinary work. The helper's audio thread, which
// does the plugin's processing on the other side of that hand-over, ran at normal priority and lost to everything else on a busy
// machine, including the plugin's own GUI threads: a Vital editor open with the CPU busy made 10% of blocks late.
//
// The audio thread is the one named "aestra-audio". The helper asks for SCHED_FIFO at (max + min) / 2 - 2; where the system
// allows that priority this thread must have it. This test starts the helper from a normal-policy baseline, so a policy the
// helper merely inherited cannot pass it. Where that priority is not allowed, the test skips.

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include <poll.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
// Fields of /proc/<pid>/task/<tid>/stat: 40 is rt_priority, 41 the policy (0 other, 1 FIFO, 2 RR). The command name sits in
// parentheses and may contain spaces, so count from the closing parenthesis.
bool schedOf(const std::string& statPath, int& priority, int& policy) {
    std::ifstream in(statPath);
    std::string line;
    if (!std::getline(in, line)) return false;
    const size_t close = line.rfind(')');
    if (close == std::string::npos) return false;
    std::istringstream rest(line.substr(close + 2));
    std::string field;
    for (int i = 3; i <= 41; ++i) {
        if (!(rest >> field)) return false;
        if (i == 40) priority = std::atoi(field.c_str());
    }
    policy = std::atoi(field.c_str());
    return true;
}

std::string commOf(const std::string& path) {
    std::ifstream in(path);
    std::string name;
    std::getline(in, name);
    return name;
}

bool readLine(int fd, std::string& line, int timeoutMs) {
    line.clear();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, 10) <= 0) continue;
        char ch;
        if (read(fd, &ch, 1) != 1) return false;
        if (ch == '\n') return true;
        line += ch;
    }
    return false;
}
} // namespace

int main() {
    std::signal(SIGPIPE, SIG_IGN);
    const int wanted = (sched_get_priority_max(SCHED_FIFO) + sched_get_priority_min(SCHED_FIFO)) / 2 - 2;
    rlimit rt{};
    const bool allowed = geteuid() == 0 || (getrlimit(RLIMIT_RTPRIO, &rt) == 0 && rt.rlim_cur >= static_cast<rlim_t>(wanted));
    if (!allowed) {
        std::cout << "SCHED_FIFO priority " << wanted << " is not allowed here (RLIMIT_RTPRIO " << rt.rlim_cur << "); skipping.\n";
        return 77;
    }
    // A normal-policy baseline: the helper must not pass by inheriting real-time scheduling from this process.
    sched_param normal{};
    sched_setscheduler(0, SCHED_OTHER, &normal);

    int in[2] = {-1, -1}, out[2] = {-1, -1};
    if (pipe(in) != 0) return 1;
    if (pipe(out) != 0) {
        close(in[0]); close(in[1]);
        return 1;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        std::cerr << "fork failed\n";
        return 1;
    }
    if (pid == 0) {
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        execl(HELPER_PATH, HELPER_PATH, "--stdio", static_cast<char*>(nullptr));
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    const auto cleanup = [&] {
        close(in[1]);
        close(out[0]);
        kill(pid, SIGKILL);
        int s = 0;
        waitpid(pid, &s, 0);
    };

    // PING is answered only once the helper is up and its threads exist.
    std::string reply;
    if (write(in[1], "PING\n", 5) != 5 || !readLine(out[0], reply, 5000) || reply != "OK PONG") {
        std::cerr << "FAIL: the helper did not answer PING (got \"" << reply << "\")\n";
        cleanup();
        return 1;
    }

    int audioThreads = 0, audioPolicy = -1, audioPriority = -1;
    const std::string taskDir = "/proc/" + std::to_string(pid) + "/task";
    if (DIR* dir = opendir(taskDir.c_str())) {
        while (const dirent* entry = readdir(dir)) {
            if (entry->d_name[0] == '.') continue;
            const std::string task = taskDir + "/" + entry->d_name;
            if (commOf(task + "/comm") != "aestra-audio") continue;
            ++audioThreads;
            schedOf(task + "/stat", audioPriority, audioPolicy);
        }
        closedir(dir);
    }

    // EXIT is answered before stdout closes (closing it first could kill the helper with SIGPIPE), and must end it cleanly.
    std::string exitReply;
    const bool exitAnswered = write(in[1], "EXIT\n", 5) == 5 && readLine(out[0], exitReply, 5000) && exitReply == "OK EXIT";
    close(in[1]);
    close(out[0]);
    int status = 0;
    bool exited = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline && !(exited = waitpid(pid, &status, WNOHANG) == pid)) {
        usleep(5000);
    }
    if (!exited) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
    }

    std::cout << "audio thread: " << audioThreads << " found, policy " << audioPolicy << ", priority " << audioPriority
              << " (wanted FIFO at " << wanted << ")\n";
    int failures = 0;
    const auto check = [&](bool ok, const std::string& label) {
        std::cout << (ok ? "PASS: " : "FAIL: ") << label << "\n";
        if (!ok) ++failures;
    };
    check(audioThreads == 1, "the helper has one audio thread, named aestra-audio");
    check(audioPolicy == 1 && audioPriority == wanted, "and it runs at SCHED_FIFO at the priority the helper asks for");
    check(exitAnswered && exited && WIFEXITED(status) && WEXITSTATUS(status) == 0, "EXIT is answered and the helper ends with status 0");
    return failures ? 1 : 0;
}
