// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "MuseRenderOffload.h"

#include "AestraJSON.h"
#include "AestraLog.h"
#include "ChildProcess.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Aestra {

namespace {

constexpr size_t kMaxLoadedLineBytes = 1u << 20;
constexpr size_t kMaxResponseBytes = 64u << 20;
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

// {"progress": 0.42} with nothing else of a response in it.
bool parseProgressLine(const std::string& line, float& out) {
    try {
        const JSON parsed = JSON::parse(line);
        if (parsed.isObject() && parsed.has("progress") && parsed["progress"].isNumber() && !parsed.has("status") &&
            !parsed.has("loaded")) {
            out = static_cast<float>(parsed["progress"].asNumber());
            return true;
        }
    } catch (...) {}
    return false;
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

bool writePrivateFile(const std::filesystem::path& path, const std::string& contents) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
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

#endif // !_WIN32

} // namespace

struct MuseRenderOffload::State {
    MuseRenderOffloadHooks hooks;
    std::chrono::milliseconds jobTimeout;
    std::atomic<bool> stopping{false};
    std::atomic<unsigned> nextJob{0};

    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex workersMutex;
    std::vector<Worker> workers;

    // UI thread: run the request in-app (or whatever the caller chose), say so and why, answer.
    void runInAppNow(const Request& req, const std::string& reason) { req.fallback(reason); }

    // Any thread: hand the request back to the UI thread to run in-app.
    void fallBackToUiThread(const std::shared_ptr<State>& self, const Request& req, const std::string& reason) {
        Log::info("[MuseRender] rendering in-app: " + reason);
        const bool queued = hooks.postToMain && hooks.postToMain([self, req, reason]() {
            if (self->stopping.load())
                return;
            self->runInAppNow(req, reason);
        });
        if (!queued && !stopping.load()) {
            req.reply(errorResponse(req.line, "render could not run: " + reason + " and the app cannot take it back"));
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
                line = buffer.substr(0, newline);
                buffer.erase(0, newline + 1);
                return ReadEnd::Line;
            }
            if (buffer.size() > cap)
                return ReadEnd::TooLong;
            if (stopping.load())
                return ReadEnd::Stopped;
            if (std::chrono::steady_clock::now() >= deadline)
                return ReadEnd::Timeout;
            pollfd pfd{fd, POLLIN, 0};
            const int ready = ::poll(&pfd, 1, static_cast<int>(kPollTick.count()));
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
    //
    // FD-106: a long render also prints {"progress": 0..1} lines before its answer. Those go to @p progress and are
    // not the answer.
    ReadEnd readJsonLine(int fd, std::string& buffer, std::string& line, size_t cap,
                         std::chrono::steady_clock::time_point deadline,
                         const std::function<void(float)>& progress = nullptr) {
        for (;;) {
            const ReadEnd end = readLine(fd, buffer, line, cap, deadline);
            if (end != ReadEnd::Line)
                return end;
            if (line.empty() || line.front() != '{')
                continue;
            float fraction = 0.0f;
            if (parseProgressLine(line, fraction)) {
                if (progress) progress(fraction);
                continue;
            }
            return end;
        }
    }

    // Worker thread: one helper process, one request.
    void runJob(const std::shared_ptr<State>& self, const Request& req, const std::vector<std::string>& argv,
                const std::filesystem::path& snapshotFile) {
        const std::string& line = req.line;
        ChildProcess::ScopedSigpipeBlock noSigpipe;
        Outcome outcome;
        ChildProcess child;

        const auto cleanup = [&]() {
            child.closeStdin();
            child.closeStdout();
            std::error_code ec;
            std::filesystem::remove(snapshotFile, ec);
        };

        // No chdir: the helper inherits the app's working directory, so a relative
        // "file" in the request means the same place it does for an in-app render.
        ChildProcessOptions options;
        options.argv = argv;
        options.niceness = 10; // a long render must never starve the owner's audio and UI threads (FD-106)
        std::string startError;
        if (!child.start(options, &startError)) {
            cleanup();
            fallBackToUiThread(self, req, startError.empty() ? "could not start the render helper" : startError);
            return;
        }
        const int fromChild = child.stdoutFd();

        const auto deadline = std::chrono::steady_clock::now() + jobTimeout;
        std::string buffer;
        std::string text;

        // 1. What did the snapshot load?
        bool fallBack = false;
        std::string reason;
        ReadEnd end = readJsonLine(fromChild, buffer, text, kMaxLoadedLineBytes, deadline);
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
                }
            }
        } else if (end == ReadEnd::Stopped) {
            outcome.kind = Outcome::Aborted;
        } else {
            outcome.kind = Outcome::Failed;
            outcome.text = end == ReadEnd::Timeout ? "the render helper did not start in time"
                                                   : "the render helper ended before it loaded the snapshot";
            if (end == ReadEnd::Eof) {
                // Exit status explains an early death far better than "ended".
                int status = 0;
                if (child.waitForExit(std::chrono::milliseconds(500), status))
                    outcome.text += " (" + ChildProcess::describeStatus(status) + ")";
            }
        }

        const bool proceed = end == ReadEnd::Line && !fallBack;

        // 2. Send the request, take the one answer.
        if (proceed) {
            std::string framed = line + "\n";
            size_t written = 0;
            bool sent = true;
            while (written < framed.size()) {
                const ssize_t n = ::write(child.stdinFd(), framed.data() + written, framed.size() - written);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0) {
                    sent = false;
                    break;
                }
                written += static_cast<size_t>(n);
            }
            std::string response;
            ReadEnd answerEnd =
                sent ? readJsonLine(fromChild, buffer, response, kMaxResponseBytes, deadline, req.progress) : ReadEnd::Eof;
            if (answerEnd == ReadEnd::Line) {
                outcome.kind = Outcome::Answered;
                outcome.text = std::move(response);
            } else if (answerEnd == ReadEnd::Stopped) {
                outcome.kind = Outcome::Aborted;
            } else if (answerEnd == ReadEnd::Timeout) {
                outcome.kind = Outcome::Failed;
                outcome.text = "the render took longer than " +
                               std::to_string(std::chrono::duration_cast<std::chrono::minutes>(jobTimeout).count()) +
                               " minutes and was stopped";
            } else {
                outcome.kind = Outcome::Failed;
                outcome.text = "the render helper ended without answering";
                int status = 0;
                if (child.running() && child.waitForExit(std::chrono::milliseconds(500), status))
                    outcome.text += " (" + ChildProcess::describeStatus(status) + ")";
            }
        }

        // 3. Hang up, reap. Closing stdin lets a healthy helper exit by itself.
        child.closeStdin();
        child.closeStdout();
        if (child.running()) {
            const bool clean = outcome.kind == Outcome::Answered;
            child.reap(clean ? std::chrono::milliseconds(2000) : std::chrono::milliseconds(0));
        }
        cleanup();

        if (stopping.load() || outcome.kind == Outcome::Aborted)
            return; // app is shutting down
        if (fallBack) {
            fallBackToUiThread(self, req, reason);
        } else if (outcome.kind == Outcome::Answered) {
            req.reply(annotate(outcome.text, "snapshot"));
        } else {
            req.reply(errorResponse(line, outcome.text));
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
#ifndef _WIN32
    char exePath[4096] = {};
    const ssize_t len = ::readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    if (len > 0) {
        exePath[len] = '\0';
        return (std::filesystem::path(exePath).parent_path() / "MuseRepl").string();
    }
#endif
    return "MuseRepl";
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
        Request req;
        req.line = line;
        req.reply = reply;
        req.fallback = [state, line, reply](const std::string& reason) {
            reply(annotate(state->hooks.renderInApp(line), "in-app", reason));
        };
        return submitRequest(state, std::move(req));
    };
}

bool MuseRenderOffload::submit(Request request) {
    return submitRequest(m_state, std::move(request));
}

bool MuseRenderOffload::submitRequest(const std::shared_ptr<State>& state, Request req) {
    if (state->stopping.load())
        return false;
    if (!req.fallback)
        return false;
#ifdef _WIN32
    // No process launch for the helper yet (as with the plugin scanner).
    state->runInAppNow(req, "snapshot rendering is not available on this platform yet");
    return true;
#else
    namespace fs = std::filesystem;
    const std::string helper = MuseRenderOffload::helperPath();
    if (!isExecutableFile(helper)) {
        state->runInAppNow(req, "the render helper was not found (" + helper + ")");
        return true;
    }

    std::string contents;
    if (!state->hooks.snapshot || !state->hooks.snapshot(contents)) {
        state->runInAppNow(req, "the session could not be snapshotted");
        return true;
    }

    std::error_code ec;
    const fs::path dir = snapshotDirectory();
    fs::create_directories(dir, ec);
    ::chmod(dir.c_str(), 0700);
    const fs::path file = dir / ("muse-render-" + std::to_string(::getpid()) + "-" +
                                 std::to_string(state->nextJob.fetch_add(1)) + ".aes");
    if (!writePrivateFile(file, contents)) {
        fs::remove(file, ec);
        state->runInAppNow(req, "the snapshot could not be written (" + file.string() + ")");
        return true;
    }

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

    state->reapFinishedWorkers();
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::lock_guard<std::mutex> lock(state->workersMutex);
    State::Worker worker;
    worker.done = done;
    worker.thread = std::thread([state, req, argv, file, done]() {
        state->runJob(state, req, argv, file);
        done->store(true);
    });
    state->workers.push_back(std::move(worker));
    return true;
#endif
}

} // namespace Aestra
