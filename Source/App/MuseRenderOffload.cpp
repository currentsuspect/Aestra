// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "MuseRenderOffload.h"

#include "AestraJSON.h"
#include "AestraLog.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits.h>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
extern char** environ;
#endif

namespace Aestra {

namespace {

constexpr size_t kMaxLoadedLineBytes = 1u << 20;
constexpr size_t kMaxResponseBytes = 64u << 20;
constexpr int kMaxConcurrentRenderJobs = 4;
constexpr auto kPollTick = std::chrono::milliseconds(100);

std::string requestVerb(const std::string& line) {
    try {
        const JSON request = JSON::parse(line);
        if (request.isObject() && request.has("verb") && request["verb"].isString()) {
            return request["verb"].asString();
        }
    } catch (...) {}
    return {};
}

std::string errorResponse(const std::string& line, const std::string& message) {
    double id = 0.0;
    try {
        const JSON request = JSON::parse(line);
        if (request.isObject() && request.has("id") && request["id"].isNumber())
            id = request["id"].asNumber();
    } catch (...) {}
    JSON response = JSON::object();
    response.set("id", JSON(id));
    response.set("status", JSON("execution_error"));
    const std::string verb = requestVerb(line);
    if (!verb.empty())
        response.set("verb", JSON(verb));
    response.set("message", JSON(message));
    return response.toString();
}

std::string destinationKeyForPath(const std::string& file) {
    namespace fs = std::filesystem;
    try {
        if (file.empty())
            return {};
        fs::path output(file);
        fs::path absolute = output;
        std::error_code ec;
        if (!output.is_absolute()) {
            const fs::path cwd = fs::current_path(ec);
            if (!ec)
                absolute = cwd / output;
        }
        ec.clear();
        fs::path canonical = fs::weakly_canonical(absolute, ec);
        if (ec || canonical.empty())
            canonical = absolute.lexically_normal();
        std::string key = canonical.string();
#ifdef _WIN32
        for (char& c : key)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
#endif
        return key;
    } catch (...) {
        return {};
    }
}

// Every file a render request touches: its output, plus verify_render's reference, whose digest
// read must not race another render writing it. Sorted and deduped so multi-key waits cannot
// deadlock against a request naming the same files in the opposite roles.
std::vector<std::string> renderDestinationKeys(const std::string& line) {
    std::vector<std::string> keys;
    try {
        const JSON request = JSON::parse(line);
        if (!request.isObject() || !request.has("args") || !request["args"].isObject())
            return keys;
        const JSON& args = request["args"];
        const auto addKey = [&keys, &args](const char* argName) {
            if (!args.has(argName) || !args[argName].isString())
                return;
            std::string key = destinationKeyForPath(args[argName].asString());
            if (!key.empty() && std::find(keys.begin(), keys.end(), key) == keys.end())
                keys.push_back(std::move(key));
        };
        addKey("file");
        addKey("against");
    } catch (...) {}
    std::sort(keys.begin(), keys.end());
    return keys;
}

// The exact staging path this job's helper will write its WAV to, generated here so the worker
// can own its cleanup even when the helper is killed mid-render (it cannot remove the file
// itself). Empty when the request names no output file.
std::string stagingPathForLine(const std::string& line) {
    std::string file;
    try {
        const JSON request = JSON::parse(line);
        if (request.isObject() && request.has("args") && request["args"].isObject() &&
            request["args"].has("file") && request["args"]["file"].isString())
            file = request["args"]["file"].asString();
    } catch (...) {}
    if (file.empty())
        return {};
    const std::string key = destinationKeyForPath(file);
    if (key.empty())
        return {};
    namespace fs = std::filesystem;
    fs::path dir = fs::path(key).parent_path();
    if (dir.empty())
        dir = ".";
    std::random_device random;
    std::ostringstream name;
    name << ".aestra-part-" << std::hex << random() << random();
    return (dir / name.str()).string();
}

bool isValidReplyEnvelope(const std::string& response, const std::string& line) {
    try {
        const JSON parsed = JSON::parse(response);
        if (!parsed.isObject() || !parsed.has("status") || !parsed["status"].isString())
            return false;
        const JSON request = JSON::parse(line);
        if (request.isObject() && request.has("id") && request["id"].isNumber()) {
            return parsed.has("id") && parsed["id"].isNumber() && parsed["id"].asNumber() == request["id"].asNumber();
        }
        return true;
    } catch (...) {
        return false;
    }
}

struct DestinationEntry {
    std::mutex mutex;
    int users = 0;
};

std::atomic<unsigned long long> g_snapshotJobCounter{0};

std::mutex renderDestinationRegistryMutex;
std::unordered_map<std::string, std::shared_ptr<DestinationEntry>> renderDestinationRegistry;

class DestinationGuard {
public:
    DestinationGuard() = default;
    DestinationGuard(const DestinationGuard&) = delete;
    DestinationGuard& operator=(const DestinationGuard&) = delete;
    ~DestinationGuard() { release(); }

    // Non-blocking when @p blocking is false (the UI thread must never wait), plain wait otherwise.
    bool acquire(const std::string& line, bool blocking) {
        release();
        for (const std::string& key : renderDestinationKeys(line)) {
            if (!acquireKey(key, blocking, nullptr, nullptr)) {
                m_releasedPartially = release();
                return false;
            }
        }
        m_active = true;
        return true;
    }

    // Worker wait: poll the destinations until acquired, the job deadline passes, or the app stops,
    // so a worker queued behind a slow render still reports its own timeout/stop outcome.
    bool acquire(const std::string& line, std::chrono::steady_clock::time_point deadline,
                 const std::atomic<bool>& stopping) {
        release();
        for (const std::string& key : renderDestinationKeys(line)) {
            if (!acquireKey(key, true, &deadline, &stopping)) {
                m_releasedPartially = release();
                return false;
            }
        }
        m_active = true;
        return true;
    }

    // True when the last failed acquire had to free a partial reservation, so a parked
    // fallback for one of those destinations may now be runnable.
    bool releasedPartially() const { return m_releasedPartially; }

    bool release() {
        m_active = false;
        m_releasedPartially = false;
        const bool held = !m_held.empty();
        for (auto& heldKey : m_held) {
            heldKey.second->mutex.unlock();
            finishUse(heldKey.second, heldKey.first);
        }
        m_held.clear();
        return held;
    }

private:
    bool acquireKey(const std::string& key, bool blocking,
                    const std::chrono::steady_clock::time_point* deadline,
                    const std::atomic<bool>* stopping) {
        std::shared_ptr<DestinationEntry> entry;
        {
            std::lock_guard<std::mutex> registryLock(renderDestinationRegistryMutex);
            auto& slot = renderDestinationRegistry[key];
            if (!slot)
                slot = std::make_shared<DestinationEntry>();
            entry = slot;
            ++entry->users;
        }
        bool locked = false;
        if (!blocking) {
            locked = entry->mutex.try_lock();
        } else if (deadline) {
            while (!locked) {
                locked = entry->mutex.try_lock();
                if (locked || stopping->load() || std::chrono::steady_clock::now() >= *deadline)
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        } else {
            entry->mutex.lock();
            locked = true;
        }
        if (!locked) {
            finishUse(entry, key);
            return false;
        }
        struct Reservation {
            std::shared_ptr<DestinationEntry> entry;
            std::string key;
            bool transferred{false};
            ~Reservation() {
                if (!transferred) {
                    entry->mutex.unlock();
                    finishUse(entry, key);
                }
            }
        };
        Reservation reservation;
        reservation.entry = std::move(entry);
        reservation.key = key;
        m_held.push_back({reservation.key, reservation.entry});
        reservation.transferred = true;
        return true;
    }

    static void finishUse(const std::shared_ptr<DestinationEntry>& entry, const std::string& key) {
        std::lock_guard<std::mutex> registryLock(renderDestinationRegistryMutex);
        if (--entry->users <= 0) {
            const auto it = renderDestinationRegistry.find(key);
            if (it != renderDestinationRegistry.end() && it->second == entry)
                renderDestinationRegistry.erase(it);
        }
    }

    std::vector<std::pair<std::string, std::shared_ptr<DestinationEntry>>> m_held;
    bool m_active = false;
    bool m_releasedPartially = false;
};

#ifndef _WIN32

bool isExecutableFile(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && ::access(path.c_str(), X_OK) == 0;
}

// The snapshot holds the owner's whole session: a private folder, a private file.
std::filesystem::path snapshotDirectory() {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path base;
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime)
        base = runtime;
    if (base.empty())
        base = fs::temp_directory_path(ec);
    return base / "aestra";
}

bool ensurePrivateSnapshotDirectory(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (dir.parent_path().empty())
        return false;
    fs::create_directories(dir.parent_path(), ec);
    if (ec)
        return false;
    bool created = false;
    if (::mkdir(dir.c_str(), 0700) == 0) {
        created = true;
    } else if (errno != EEXIST) {
        return false;
    }
    struct stat info{};
    if (::lstat(dir.c_str(), &info) != 0)
        return false;
    if (!S_ISDIR(info.st_mode) || info.st_uid != ::geteuid())
        return false;
    if (created && ::chmod(dir.c_str(), 0700) != 0)
        return false;
    if (::lstat(dir.c_str(), &info) != 0)
        return false;
    return S_ISDIR(info.st_mode) && info.st_uid == ::geteuid() && (info.st_mode & 0777) == 0700;
}

bool writePrivateFile(const std::filesystem::path& path, const std::string& contents, bool& created) {
    created = false;
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    created = true;
    size_t done = 0;
    while (done < contents.size()) {
        const ssize_t n = ::write(fd, contents.data() + done, contents.size() - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            ::close(fd);
            return false;
        }
        done += static_cast<size_t>(n);
    }
    return ::close(fd) == 0;
}

// A helper that dies before reading its request must not turn our write() into a
// process-killing SIGPIPE: block it on the worker thread and drain what it raised.
class ScopedSigpipeBlock {
public:
    ScopedSigpipeBlock() {
        sigset_t mask;
        sigemptyset(&mask);
        sigaddset(&mask, SIGPIPE);
        m_valid = pthread_sigmask(SIG_BLOCK, &mask, &m_previous) == 0;
    }
    ~ScopedSigpipeBlock() {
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
        pthread_sigmask(SIG_SETMASK, &m_previous, nullptr);
    }

private:
    sigset_t m_previous{};
    bool m_valid = false;
};

void closeFd(int& fd) {
    if (fd >= 0)
        ::close(fd);
    fd = -1;
}

bool waitForExit(pid_t pid, int& status, std::chrono::milliseconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    for (;;) {
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid)
            return true;
        if (r < 0 && errno != EINTR)
            return true; // already reaped / not ours
        if (std::chrono::steady_clock::now() >= deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// Same ladder as the plugin scanner: ask, wait, then insist; always reap.
int reapChild(pid_t pid, std::chrono::milliseconds graceBeforeTerm) {
    int status = 0;
    if (waitForExit(pid, status, graceBeforeTerm))
        return status;
    ::kill(pid, SIGTERM);
    if (waitForExit(pid, status, std::chrono::milliseconds(1000)))
        return status;
    ::kill(pid, SIGKILL);
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return status;
}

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

std::string describeStatus(int status) {
    if (WIFEXITED(status))
        return "exited with status " + std::to_string(WEXITSTATUS(status));
    if (WIFSIGNALED(status))
        return "killed by signal " + std::to_string(WTERMSIG(status));
    return "ended";
}

#endif // !_WIN32

} // namespace

struct MuseRenderOffload::State {
    MuseRenderOffloadHooks hooks;
    std::chrono::milliseconds jobTimeout;
    std::atomic<bool> stopping{false};

    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex workersMutex;
    std::vector<Worker> workers;

    struct PendingInApp {
        std::string line;
        Audio::MuseService::Reply reply;
        std::string reason;
        uint64_t generation{0};
    };
    std::mutex pendingMutex;
    std::vector<PendingInApp> pendingInApp;
    std::atomic<int> activeWorkers{0};

    bool sessionChanged(uint64_t generation) const {
        return generation != 0 && hooks.documentGeneration && hooks.documentGeneration() != generation;
    }

    void replySessionChanged(const std::string& line, const Audio::MuseService::Reply& reply) {
        try {
            reply(errorResponse(line, "the session changed while the render was queued"));
        } catch (...) {}
    }

    // UI thread: run the request in-app, say so and why, answer. A destination another
    // render is writing to must never park the UI thread on its lock, so a contended
    // fallback waits in pendingInApp until drainPendingInApp runs it on the UI thread.
    void runInAppNow(const std::string& line, const Audio::MuseService::Reply& reply, const std::string& reason,
                     uint64_t generation) {
        if (sessionChanged(generation)) {
            replySessionChanged(line, reply);
            return;
        }
        DestinationGuard guard;
        if (!guard.acquire(line, false)) {
            std::lock_guard<std::mutex> lock(pendingMutex);
            pendingInApp.push_back(PendingInApp{line, reply, reason, generation});
            return;
        }
        reply(annotate(hooks.renderInApp(line), "in-app", reason));
        guard.release();
        drainPendingInApp();
    }

    void drainPendingInApp() {
        for (;;) {
            PendingInApp next;
            DestinationGuard guard;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pendingMutex);
                for (size_t i = 0; i < pendingInApp.size(); ++i) {
                    if (guard.acquire(pendingInApp[i].line, false)) {
                        next = std::move(pendingInApp[i]);
                        pendingInApp.erase(pendingInApp.begin() + static_cast<std::ptrdiff_t>(i));
                        found = true;
                        break;
                    }
                }
            }
            if (!found || stopping.load())
                return;
            if (sessionChanged(next.generation)) {
                replySessionChanged(next.line, next.reply);
                guard.release();
                continue;
            }
            next.reply(annotate(hooks.renderInApp(next.line), "in-app", next.reason));
            guard.release();
        }
    }

    void postDrainPendingInApp(const std::shared_ptr<State>& self) {
        if (!hooks.postToMain)
            return;
        try {
            hooks.postToMain([self]() {
                if (!self->stopping.load())
                    self->drainPendingInApp();
            });
        } catch (...) {}
    }

    // Any thread: hand the request back to the UI thread to run in-app.
    void fallBackToUiThread(const std::shared_ptr<State>& self, const std::string& line,
                            const Audio::MuseService::Reply& reply, const std::string& reason,
                            uint64_t generation) {
        bool queued = false;
        try {
            Log::info("[MuseRender] rendering in-app: " + reason);
        } catch (...) {}
        if (hooks.postToMain) {
            try {
                queued = hooks.postToMain([self, line, reply, reason, generation]() {
                    if (self->stopping.load())
                        return;
                    self->runInAppNow(line, reply, reason, generation);
                });
            } catch (...) {}
        }
        if (!queued && !stopping.load()) {
            try {
                reply(errorResponse(line, "render could not run: " + reason + " and the app cannot take it back"));
            } catch (...) {}
        }
    }

#ifndef _WIN32
    struct Outcome {
        enum Kind { Answered, FallBack, Failed, Aborted } kind = Failed;
        std::string text; // the response, the fallback reason, or the failure message
    };

    // Read one line from fd into line. Returns false on EOF, error, timeout or stop.
    enum class ReadEnd { Line, Eof, Timeout, Stopped, TooLong };
    ReadEnd readLine(int fd, std::string& buffer, std::string& line, size_t cap,
                     std::chrono::steady_clock::time_point deadline) {
        for (;;) {
            const size_t newline = buffer.find('\n');
            if (newline != std::string::npos) {
                if (newline > cap)
                    return ReadEnd::TooLong;
                if (std::chrono::steady_clock::now() >= deadline)
                    return ReadEnd::Timeout;
                line = buffer.substr(0, newline);
                buffer.erase(0, newline + 1);
                return ReadEnd::Line;
            }
            if (buffer.size() > cap)
                return ReadEnd::TooLong;
            if (stopping.load())
                return ReadEnd::Stopped;
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline)
                return ReadEnd::Timeout;
            const auto remaining = deadline - now;
            const int waitMs = remaining < kPollTick ? static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count()) : static_cast<int>(kPollTick.count());
            pollfd pfd{fd, POLLIN, 0};
            const int ready = ::poll(&pfd, 1, waitMs);
            if (ready < 0 && errno != EINTR)
                return ReadEnd::Eof;
            if (ready <= 0)
                continue;
            char chunk[65536];
            const ssize_t n = ::read(fd, chunk, sizeof(chunk));
            if (n < 0 && (errno == EINTR || errno == EAGAIN))
                continue;
            if (n <= 0)
                return ReadEnd::Eof;
            buffer.append(chunk, static_cast<size_t>(n));
        }
    }

    // The next JSON line from the helper. The engine's logger shares stdout with the
    // protocol (it prints, say, a missing plugin host as "[time] [ERROR] ..."), so
    // anything that is not a JSON object is skipped.
    ReadEnd readJsonLine(int fd, std::string& buffer, std::string& line, size_t cap,
                         std::chrono::steady_clock::time_point deadline) {
        for (;;) {
            const ReadEnd end = readLine(fd, buffer, line, cap, deadline);
            if (end != ReadEnd::Line || (!line.empty() && line.front() == '{'))
                return end;
        }
    }

    // Worker thread: one helper process, one request.
    void runJob(const std::shared_ptr<State>& self, const std::string& line, const Audio::MuseService::Reply& reply,
                const std::vector<std::string>& argv, const std::filesystem::path& snapshotFile,
                const std::string& stagingFile, uint64_t generation) {
        ScopedSigpipeBlock noSigpipe;
        Outcome outcome;
        int toChild[2] = {-1, -1};
        int fromChild[2] = {-1, -1};
        pid_t pid = -1;
        bool replyAttempted = false;
        DestinationGuard renderGuard;

        const auto cleanup = [&]() noexcept {
            closeFd(toChild[0]);
            closeFd(toChild[1]);
            closeFd(fromChild[0]);
            closeFd(fromChild[1]);
            std::error_code ec;
            std::filesystem::remove(snapshotFile, ec);
            if (!stagingFile.empty())
                std::filesystem::remove(stagingFile, ec);
        };

        try {
            if (!pipeCloexec(toChild) || !pipeCloexec(fromChild)) {
                cleanup();
                replyAttempted = true;
                fallBackToUiThread(self, line, reply, "could not start the render helper (pipe failed)", generation);
                return;
            }
            const int toChildFlags = ::fcntl(toChild[1], F_GETFL, 0);
            if (toChildFlags < 0 || ::fcntl(toChild[1], F_SETFL, toChildFlags | O_NONBLOCK) < 0) {
                cleanup();
                replyAttempted = true;
                fallBackToUiThread(self, line, reply, "could not start the render helper (pipe failed)", generation);
                return;
            }

            std::vector<char*> args;
            args.reserve(argv.size() + 1);
            for (const auto& a : argv)
                args.push_back(const_cast<char*>(a.c_str()));
            args.push_back(nullptr);

            posix_spawn_file_actions_t actions;
            posix_spawnattr_t attr;
            bool actionsInitialized = false;
            bool attrInitialized = false;
            int spawnError = ::posix_spawn_file_actions_init(&actions);
            if (spawnError == 0) {
                actionsInitialized = true;
                spawnError = ::posix_spawn_file_actions_adddup2(&actions, toChild[0], STDIN_FILENO);
            }
            if (spawnError == 0)
                spawnError = ::posix_spawn_file_actions_adddup2(&actions, fromChild[1], STDOUT_FILENO);
            if (spawnError == 0) {
                spawnError = ::posix_spawnattr_init(&attr);
                if (spawnError == 0) {
                    attrInitialized = true;
#if defined(POSIX_SPAWN_CLOEXEC_DEFAULT)
                    short flags = 0;
                    spawnError = ::posix_spawnattr_getflags(&attr, &flags);
                    if (spawnError == 0)
                        spawnError = ::posix_spawnattr_setflags(&attr, flags | POSIX_SPAWN_CLOEXEC_DEFAULT);
#endif
                }
            }
            if (spawnError == 0) {
                // No chdir: the helper inherits the app's working directory, so a relative
                // "file" in the request means the same place it does for an in-app render.
                spawnError = ::posix_spawn(&pid, argv[0].c_str(), &actions, &attr, args.data(), environ);
            }
            if (actionsInitialized)
                posix_spawn_file_actions_destroy(&actions);
            if (attrInitialized)
                posix_spawnattr_destroy(&attr);
            if (spawnError != 0) {
                cleanup();
                replyAttempted = true;
                fallBackToUiThread(self, line, reply,
                                   "could not start the render helper (" + std::string(std::strerror(spawnError)) +
                                       ")",
                                   generation);
                return;
            }
            closeFd(toChild[0]);
            closeFd(fromChild[1]);

            const auto deadline = std::chrono::steady_clock::now() + jobTimeout;
            std::string buffer;
            std::string text;

            // 1. What did the snapshot load?
            bool fallBack = false;
            std::string reason;
            ReadEnd end = readJsonLine(fromChild[0], buffer, text, kMaxLoadedLineBytes, deadline);
            if (end == ReadEnd::Line) {
                JSON loaded;
                bool parsed = false;
                try {
                    loaded = JSON::parse(text);
                    parsed = loaded.isObject() && loaded.has("loaded") && loaded["loaded"].isObject();
                } catch (...) {}
                if (!parsed) {
                    fallBack = true;
                    reason = "the render helper did not report what it loaded";
                } else {
                    const JSON& l = loaded["loaded"];
                    const bool ok = l.has("ok") && l["ok"].isBool() && l["ok"].asBool();
                    const size_t assets = l.has("missingAssets") ? l["missingAssets"].size() : 0;
                    const size_t plugins = l.has("missingPlugins") ? l["missingPlugins"].size() : 0;
                    const size_t unreadable = l.has("unreadablePluginState") ? l["unreadablePluginState"].size() : 0;
                    if (!ok) {
                        fallBack = true;
                        reason = "the snapshot did not load" +
                                 (l.has("error") && l["error"].isString() && !l["error"].asString().empty()
                                      ? ": " + l["error"].asString()
                                      : std::string());
                    } else if (assets > 0 || plugins > 0) {
                        fallBack = true;
                        reason = "the snapshot is missing " + std::to_string(assets) + " asset(s) and " +
                                 std::to_string(plugins) + " plugin(s), so it cannot render faithfully";
                    } else if (unreadable > 0) {
                        fallBack = true;
                        reason = "the snapshot has " + std::to_string(unreadable) +
                                 " plugin(s) whose saved state could not be read";
                    }
                }
            } else if (end == ReadEnd::Stopped) {
                outcome.kind = Outcome::Aborted;
            } else {
                fallBack = true;
                reason = end == ReadEnd::Timeout ? "the render helper did not start in time"
                                                 : "the render helper ended before it loaded the snapshot";
                if (end == ReadEnd::Eof) {
                    // Exit status explains an early death far better than "ended".
                    int status = 0;
                    if (waitForExit(pid, status, std::chrono::milliseconds(500))) {
                        reason += " (" + describeStatus(status) + ")";
                        pid = -1;
                    }
                }
            }

            const bool proceed = end == ReadEnd::Line && !fallBack;

            // 2. Send the request, take the one answer.
            if (proceed) {
                const bool acquired = renderGuard.acquire(line, deadline, stopping);
                std::string framed = line + "\n";
                size_t written = 0;
                bool sent = acquired;
                while (acquired && written < framed.size()) {
                    if (stopping.load() || std::chrono::steady_clock::now() >= deadline) {
                        sent = false;
                        break;
                    }
                    const ssize_t n = ::write(toChild[1], framed.data() + written, framed.size() - written);
                    if (n > 0) {
                        written += static_cast<size_t>(n);
                        continue;
                    }
                    if (n == 0) {
                        sent = false;
                        break;
                    }
                    if (errno == EINTR)
                        continue;
                    if (errno != EAGAIN && errno != EWOULDBLOCK) {
                        sent = false;
                        break;
                    }
                    pollfd pfd{toChild[1], POLLOUT, 0};
                    int waitMs = static_cast<int>(kPollTick.count());
                    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                        deadline - std::chrono::steady_clock::now());
                    if (remaining < kPollTick)
                        waitMs = static_cast<int>(remaining.count());
                    if (waitMs < 0)
                        waitMs = 0;
                    const int ready = ::poll(&pfd, 1, waitMs);
                    if (ready < 0 && errno != EINTR) {
                        sent = false;
                        break;
                    }
                }
                std::string response;
                ReadEnd answerEnd = ReadEnd::Eof;
                if (sent) {
                    answerEnd = readJsonLine(fromChild[0], buffer, response, kMaxResponseBytes, deadline);
                    while (answerEnd == ReadEnd::Line && !isValidReplyEnvelope(response, line))
                        answerEnd = readJsonLine(fromChild[0], buffer, response, kMaxResponseBytes, deadline);
                } else if (stopping.load()) {
                    answerEnd = ReadEnd::Stopped;
                } else if (std::chrono::steady_clock::now() >= deadline) {
                    answerEnd = ReadEnd::Timeout;
                }
                if (answerEnd == ReadEnd::Line) {
                    outcome.kind = Outcome::Answered;
                    outcome.text = std::move(response);
                } else if (answerEnd == ReadEnd::Stopped) {
                    outcome.kind = Outcome::Aborted;
                } else if (answerEnd == ReadEnd::Timeout) {
                    outcome.kind = Outcome::Failed;
                    outcome.text =
                        "the render took longer than " +
                        std::to_string(std::chrono::duration_cast<std::chrono::minutes>(jobTimeout).count()) +
                        " minutes and was stopped";
                } else {
                    outcome.kind = Outcome::Failed;
                    outcome.text = "the render helper ended without answering";
                    int status = 0;
                    if (pid > 0 && waitForExit(pid, status, std::chrono::milliseconds(500))) {
                        outcome.text += " (" + describeStatus(status) + ")";
                        pid = -1;
                    }
                }
            }

            // 3. Hang up, reap. Closing stdin lets a healthy helper exit by itself.
            closeFd(toChild[1]);
            closeFd(fromChild[0]);
            if (pid > 0) {
                const bool clean = outcome.kind == Outcome::Answered;
                reapChild(pid, clean ? std::chrono::milliseconds(2000) : std::chrono::milliseconds(0));
                pid = -1;
            }
            cleanup();

            const bool partialRelease = renderGuard.releasedPartially();
            const bool releasedNow = renderGuard.release();
            const bool heldDestination = partialRelease || releasedNow;
            if (stopping.load() || outcome.kind == Outcome::Aborted)
                return; // app is shutting down
            if (heldDestination)
                postDrainPendingInApp(self);
            replyAttempted = true;
            if (fallBack) {
                fallBackToUiThread(self, line, reply, reason, generation);
            } else if (outcome.kind == Outcome::Answered) {
                reply(annotate(outcome.text, "snapshot"));
            } else {
                reply(errorResponse(line, outcome.text));
            }
        } catch (...) {
            if (pid > 0) {
                try {
                    reapChild(pid, std::chrono::milliseconds(0));
                } catch (...) {}
                pid = -1;
            }
            cleanup();
            const bool partialRelease = renderGuard.releasedPartially();
            const bool releasedNow = renderGuard.release();
            const bool heldDestination = partialRelease || releasedNow;
            if (!stopping.load() && !replyAttempted) {
                try {
                    reply(errorResponse(line, "the render helper failed unexpectedly"));
                } catch (...) {}
            }
            if (heldDestination)
                postDrainPendingInApp(self);
        }
    }

    void reapFinishedWorkers() {
        std::lock_guard<std::mutex> lock(workersMutex);
        for (auto it = workers.begin(); it != workers.end();) {
            if (it->done->load()) {
                if (it->thread.joinable())
                    it->thread.join();
                it = workers.erase(it);
            } else {
                ++it;
            }
        }
    }
#endif // !_WIN32
};

MuseRenderOffload::MuseRenderOffload(MuseRenderOffloadHooks hooks, std::chrono::milliseconds jobTimeout)
    : m_state(std::make_shared<State>()) {
    m_state->hooks = std::move(hooks);
    m_state->jobTimeout = jobTimeout;
}

MuseRenderOffload::~MuseRenderOffload() {
    shutdown();
}

void MuseRenderOffload::shutdown() {
    m_state->stopping.store(true);
    std::vector<State::Worker> workers;
    {
        std::lock_guard<std::mutex> lock(m_state->workersMutex);
        workers.swap(m_state->workers);
    }
    // Workers poll the stop flag every tick, then kill their helper themselves.
    for (auto& worker : workers) {
        if (worker.thread.joinable())
            worker.thread.join();
    }
}

std::string MuseRenderOffload::helperPath() {
    if (const char* env = std::getenv("AESTRA_MUSE_REPL_PATH"); env && *env)
        return env;
#ifdef _WIN32
    return "MuseRepl";
#elif defined(__APPLE__)
    char exePath[PATH_MAX] = {};
    uint32_t size = sizeof(exePath);
    if (_NSGetExecutablePath(exePath, &size) == 0)
        return (std::filesystem::path(exePath).parent_path() / "MuseRepl").string();
    return "MuseRepl";
#else
    char exePath[4096] = {};
    const ssize_t len = ::readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    if (len > 0) {
        exePath[len] = '\0';
        return (std::filesystem::path(exePath).parent_path() / "MuseRepl").string();
    }
    return "MuseRepl";
#endif
}

std::string MuseRenderOffload::annotate(const std::string& response, const std::string& renderedBy,
                                        const std::string& fallbackReason) {
    try {
        JSON parsed = JSON::parse(response);
        if (!parsed.isObject() || !parsed.has("status") || !parsed["status"].isString() ||
            parsed["status"].asString() != "ok" || !parsed.has("result") || !parsed["result"].isObject()) {
            return response;
        }
        JSON result = parsed["result"];
        result.set("renderedBy", JSON(renderedBy));
        if (!fallbackReason.empty())
            result.set("renderFallback", JSON(fallbackReason));
        parsed.set("result", result);
        return parsed.toString();
    } catch (...) {
        return response;
    }
}

Audio::MuseService::RenderOffload MuseRenderOffload::hook() {
    const std::shared_ptr<State> state = m_state;
    return [state](const std::string& /*verb*/, const std::string& line, Audio::MuseService::Reply reply) -> bool {
        if (state->stopping.load())
            return false;
        try {
            const JSON request = JSON::parse(line);
            if (request.isObject() && request.has("id") && !request["id"].isNumber()) {
                JSON response = JSON::object();
                response.set("id", JSON(0.0));
                response.set("status", JSON("parse_error"));
                response.set("message", JSON("id must be a number"));
                try {
                    reply(response.toString());
                } catch (...) {}
                return true;
            }
        } catch (...) {
            return false;
        }
        const uint64_t generation = state->hooks.documentGeneration ? state->hooks.documentGeneration() : 0;
        if (state->activeWorkers.fetch_add(1, std::memory_order_relaxed) >= kMaxConcurrentRenderJobs) {
            state->activeWorkers.fetch_sub(1, std::memory_order_relaxed);
            try {
                reply(errorResponse(line, "render queue is full; try again shortly"));
            } catch (...) {}
            return true;
        }
        struct JobReservation {
            explicit JobReservation(State* s) : state(s) {}
            ~JobReservation() { state->activeWorkers.fetch_sub(1, std::memory_order_relaxed); }
            JobReservation(const JobReservation&) = delete;
            JobReservation& operator=(const JobReservation&) = delete;
            State* state;
        };
        auto jobReservation = std::make_shared<JobReservation>(state.get());
#ifdef _WIN32
        // No process launch for the helper yet (as with the plugin scanner).
        state->runInAppNow(line, reply, "snapshot rendering is not available on this platform yet", generation);
        return true;
#else
        namespace fs = std::filesystem;
        const std::string helper = MuseRenderOffload::helperPath();
        if (!isExecutableFile(helper)) {
            state->runInAppNow(line, reply, "the render helper was not found (" + helper + ")", generation);
            return true;
        }

        std::string contents;
        if (!state->hooks.snapshot || !state->hooks.snapshot(contents)) {
            state->runInAppNow(line, reply, "the session could not be snapshotted", generation);
            return true;
        }

        const fs::path dir = snapshotDirectory();
        if (!ensurePrivateSnapshotDirectory(dir)) {
            state->runInAppNow(line, reply, "the snapshot directory is not private (" + dir.string() + ")", generation);
            return true;
        }
        const fs::path file = dir / ("muse-render-" + std::to_string(::getpid()) + "-" +
                                     std::to_string(g_snapshotJobCounter.fetch_add(1)) + ".aes");
        bool snapshotCreated = false;
        if (!writePrivateFile(file, contents, snapshotCreated)) {
            if (snapshotCreated) {
                std::error_code ec;
                fs::remove(file, ec);
            }
            state->runInAppNow(line, reply, "the snapshot could not be written (" + file.string() + ")", generation);
            return true;
        }

        auto removeSnapshot = [&file]() noexcept {
            std::error_code ec;
            std::filesystem::remove(file, ec);
        };
        auto launchFailed = [&](const std::string& reason) {
            removeSnapshot();
            try {
                state->fallBackToUiThread(state, line, reply, reason, generation);
            } catch (...) {}
            return true;
        };
        try {
            std::vector<std::string> argv{helper, "--project", file.string()};
            const std::string projectPath = state->hooks.projectPath ? state->hooks.projectPath() : std::string();
            if (!projectPath.empty()) {
                argv.push_back("--asset-base");
                argv.push_back(fs::path(projectPath).parent_path().string());
            }
            if (state->hooks.sampleRate) {
                argv.push_back("--sample-rate");
                argv.push_back(std::to_string(state->hooks.sampleRate()));
            }
            if (state->hooks.safetyLimiterEnabled) {
                argv.push_back("--safety-limiter");
                argv.push_back(state->hooks.safetyLimiterEnabled() ? "1" : "0");
            }
            if (state->hooks.dcRemovalEnabled) {
                argv.push_back("--dc-removal");
                argv.push_back(state->hooks.dcRemovalEnabled() ? "1" : "0");
            }
            const std::string stagingFile = stagingPathForLine(line);
            if (!stagingFile.empty()) {
                argv.push_back("--staging-file");
                argv.push_back(stagingFile);
            }

            state->reapFinishedWorkers();
            auto done = std::make_shared<std::atomic<bool>>(false);
            std::unique_lock<std::mutex> lock(state->workersMutex);
            state->workers.push_back(State::Worker{});
            State::Worker& worker = state->workers.back();
            worker.done = done;
            try {
                worker.thread = std::thread([state, line, reply, argv, file, stagingFile, generation,
                                             jobReservation, done]() noexcept {
                    try {
                        state->runJob(state, line, reply, argv, file, stagingFile, generation);
                    } catch (...) {
                        std::error_code ec;
                        std::filesystem::remove(file, ec);
                    }
                    done->store(true);
                });
            } catch (...) {
                state->workers.pop_back();
                lock.unlock();
                return launchFailed("could not start the render helper (worker launch failed)");
            }
            return true;
        } catch (...) {
            removeSnapshot();
            try {
                state->fallBackToUiThread(state, line, reply, "could not start the render helper (worker failed)", generation);
            } catch (...) {}
            return true;
        }
#endif
    };
}

} // namespace Aestra
