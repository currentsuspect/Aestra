// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// MuseRenderOffload (FD-104): the app's snapshot runner, driven with fake helper
// scripts so every outcome is reachable: helper missing, snapshot answered, snapshot
// missing assets, helper crash, timeout, shutdown. The real MuseRepl is exercised by
// MuseReplProjectParityTest.

#include "MuseRenderOffload.h"

#include "AestraJSON.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
int main() {
    std::cout << "SKIP: POSIX-only (Windows renders in-app)\n";
    return 0;
}
#else
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

using Aestra::JSON;
using Aestra::MuseRenderOffload;
using Aestra::MuseRenderOffloadHooks;

namespace {

namespace fs = std::filesystem;
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << "\n";
    if (!condition)
        ++g_failures;
}

struct Replies {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::string> got;

    void push(std::string s) {
        // Notify while holding the lock: the waiter can then only wake (and destroy this object) after the notify
        // has finished. Notifying after unlocking raced with ~Replies under TSan.
        std::lock_guard<std::mutex> lock(mutex);
        got.push_back(std::move(s));
        cv.notify_all();
    }
    bool wait(size_t n, std::chrono::milliseconds budget) {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, budget, [&] { return got.size() >= n; });
    }
    std::string first() {
        std::lock_guard<std::mutex> lock(mutex);
        return got.empty() ? std::string() : got.front();
    }
};

// A queue standing in for the app's main-thread task queue.
struct MainQueue {
    std::mutex mutex;
    std::vector<std::function<void()>> tasks;
    bool post(std::function<void()> t) {
        std::lock_guard<std::mutex> lock(mutex);
        tasks.push_back(std::move(t));
        return true;
    }
    size_t drain() {
        std::vector<std::function<void()>> now;
        {
            std::lock_guard<std::mutex> lock(mutex);
            now.swap(tasks);
        }
        for (auto& t : now)
            t();
        return now.size();
    }
};

fs::path g_dir;
std::atomic<int> g_inAppRuns{0};

MuseRenderOffloadHooks makeHooks(MainQueue& queue, const std::string& projectPath) {
    MuseRenderOffloadHooks hooks;
    hooks.snapshot = [](std::string& out) {
        out = "{\"snapshot\":true}";
        return true;
    };
    hooks.projectPath = [projectPath]() { return projectPath; };
    hooks.sampleRate = []() { return 44100u; };
    hooks.postToMain = [&queue](std::function<void()> t) { return queue.post(std::move(t)); };
    hooks.renderInApp = [](const std::string&) {
        ++g_inAppRuns;
        return std::string(R"({"id":7,"status":"ok","verb":"render_song","result":{"frames":1}})");
    };
    return hooks;
}

fs::path writeScript(const std::string& name, const std::string& body) {
    const fs::path path = g_dir / name;
    {
        std::ofstream out(path);
        out << "#!/bin/sh\n" << body;
    }
    ::chmod(path.c_str(), 0755);
    return path;
}

const char* kLine = R"({"id":7,"verb":"render_song","args":{"file":"out.wav"}})";
const char* kLoadedOk = R"({"loaded":{"ok":true,"missingAssets":[],"missingPlugins":[]}})";

std::string resultField(const std::string& response, const char* field) {
    const JSON parsed = JSON::parse(response);
    if (!parsed.has("result") || !parsed["result"].has(field))
        return {};
    const JSON& v = parsed["result"][field];
    return v.isString() ? v.asString() : std::string("<non-string>");
}

size_t snapshotsLeft() {
    size_t n = 0;
    for (const char* base : {"XDG_RUNTIME_DIR"}) {
        const char* root = std::getenv(base);
        if (!root)
            continue;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(root) / "aestra", ec)) {
            if (e.path().filename().string().rfind("muse-render-", 0) == 0)
                ++n;
        }
    }
    return n;
}

} // namespace

int main() {
    std::error_code ec;
    g_dir = fs::temp_directory_path(ec) / ("aestra-render-offload-test-" + std::to_string(::getpid()));
    fs::create_directories(g_dir, ec);
    ::setenv("XDG_RUNTIME_DIR", (g_dir / "run").c_str(), 1);
    fs::create_directories(g_dir / "run", ec);
    using ms = std::chrono::milliseconds;

    // annotate(): ok responses gain the fields; errors and junk pass through.
    check(resultField(MuseRenderOffload::annotate(R"({"status":"ok","result":{"a":1}})", "snapshot"), "renderedBy") ==
              "snapshot",
          "annotate adds renderedBy to an ok result");
    const std::string errResp = R"({"status":"validation_error","message":"x"})";
    check(MuseRenderOffload::annotate(errResp, "snapshot") == errResp, "annotate leaves an error response alone");
    check(MuseRenderOffload::annotate("not json", "snapshot") == "not json", "annotate leaves non-JSON alone");

    // 1. Helper missing: runs in-app on the calling thread, says so, returns true.
    {
        ::setenv("AESTRA_MUSE_REPL_PATH", (g_dir / "does-not-exist").c_str(), 1);
        MainQueue queue;
        MuseRenderOffload runner(makeHooks(queue, ""));
        Replies replies;
        const int before = g_inAppRuns;
        const bool taken = runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(taken, "missing helper: the offload still takes the request");
        check(g_inAppRuns == before + 1, "missing helper: the render ran in-app");
        const std::string reply = replies.first();
        check(resultField(reply, "renderedBy") == "in-app", "missing helper: renderedBy is in-app");
        check(!resultField(reply, "renderFallback").empty() &&
                  resultField(reply, "renderFallback").find("helper") != std::string::npos,
              "missing helper: renderFallback names the reason");
    }

    // 2. A healthy helper: the call returns at once, the answer comes later, from the helper.
    {
        const fs::path argsFile = g_dir / "args.txt";
        const fs::path script = writeScript(
            "helper-ok.sh",
            "echo \"$@\" > '" + argsFile.string() +
                "'\n"
                "echo '[12:00:00] [ERROR] the engine logger shares stdout'\n"
                "echo '" +
                std::string(kLoadedOk) +
                "'\n"
                "read line\n"
                "sleep 1\n"
                "echo '{\"id\":7,\"status\":\"ok\",\"verb\":\"render_song\",\"result\":{\"frames\":99}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        const fs::path projectFile = g_dir / "proj" / "song.aes";
        MuseRenderOffload runner(makeHooks(queue, projectFile.string()));
        Replies replies;
        const int before = g_inAppRuns;
        const auto start = std::chrono::steady_clock::now();
        const bool taken = runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        const auto took = std::chrono::duration_cast<ms>(std::chrono::steady_clock::now() - start);
        check(taken, "helper: the request is taken");
        check(took < ms(50),
              "helper: the call returns to the caller in under 50 ms (took " + std::to_string(took.count()) + " ms)");
        check(replies.got.empty(), "helper: no answer yet while the render runs");
        check(replies.wait(1, ms(10000)), "helper: the answer arrives");
        const std::string reply = replies.first();
        check(resultField(reply, "renderedBy") == "snapshot", "helper: renderedBy is snapshot");
        check(JSON::parse(reply)["result"]["frames"].asNumber() == 99.0, "helper: the answer is the helper's");
        check(g_inAppRuns == before, "helper: nothing ran in-app");
        std::ifstream in(argsFile);
        std::string args;
        std::getline(in, args);
        check(args.find("--project ") != std::string::npos && args.find("muse-render-") != std::string::npos,
              "helper: started with --project <snapshot> (" + args + ")");
        check(args.find("--asset-base " + projectFile.parent_path().string()) != std::string::npos,
              "helper: asset base is the open project's folder");
        check(args.find("--sample-rate 44100") != std::string::npos, "helper: sample rate handed over");
        runner.shutdown();
        check(snapshotsLeft() == 0, "helper: the snapshot file is deleted afterwards");
    }

    // 2b. An unsaved project has no asset base to give.
    {
        const fs::path argsFile = g_dir / "args2.txt";
        const fs::path script =
            writeScript("helper-args.sh", "echo \"$@\" > '" + argsFile.string() +
                                              "'\n"
                                              "echo '" +
                                              std::string(kLoadedOk) +
                                              "'\nread line\n"
                                              "echo '{\"id\":7,\"status\":\"ok\",\"result\":{}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        MuseRenderOffload runner(makeHooks(queue, ""));
        Replies replies;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(replies.wait(1, ms(10000)), "unsaved: the answer arrives");
        std::ifstream in(argsFile);
        std::string args;
        std::getline(in, args);
        check(args.find("--asset-base") == std::string::npos, "unsaved project: no --asset-base");
    }

    // 3. The snapshot loads with a missing asset: handed back to the UI thread, in-app.
    {
        const fs::path script = writeScript(
            "helper-missing.sh",
            "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[\"kick.wav\"],\"missingPlugins\":[]}}'\nread line\nexec "
            "sleep 5\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        MuseRenderOffload runner(makeHooks(queue, ""));
        Replies replies;
        const int before = g_inAppRuns;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 200 && replies.got.empty(); ++i) {
            queue.drain();
            std::this_thread::sleep_for(ms(50));
        }
        check(!replies.got.empty(), "missing asset: the render comes back to the UI thread and answers");
        check(g_inAppRuns == before + 1, "missing asset: it ran in-app, on the draining thread");
        check(resultField(replies.first(), "renderedBy") == "in-app", "missing asset: renderedBy is in-app");
        check(resultField(replies.first(), "renderFallback").find("missing 1 asset") != std::string::npos,
              "missing asset: the reason says what is missing");
        const auto t0 = std::chrono::steady_clock::now();
        runner.shutdown();
        check(std::chrono::steady_clock::now() - t0 < ms(5000), "missing asset: the helper was killed, not waited for");
    }

    // 3b. The snapshot did not load at all.
    {
        const fs::path script =
            writeScript("helper-notok.sh", "echo '{\"loaded\":{\"ok\":false,\"error\":\"corrupt\"}}'\nexit 2\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        MuseRenderOffload runner(makeHooks(queue, ""));
        Replies replies;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 200 && replies.got.empty(); ++i) {
            queue.drain();
            std::this_thread::sleep_for(ms(50));
        }
        check(resultField(replies.first(), "renderFallback").find("corrupt") != std::string::npos,
              "load failure: falls back in-app and carries the loader's error");
    }

    // 4. The helper dies mid-render: one execution_error with the exit status.
    {
        const fs::path script =
            writeScript("helper-crash.sh", "echo '" + std::string(kLoadedOk) + "'\nread line\nexit 3\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        MuseRenderOffload runner(makeHooks(queue, ""));
        Replies replies;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(replies.wait(1, ms(10000)), "crash: an answer still arrives");
        const JSON r = JSON::parse(replies.first());
        check(r["status"].asString() == "execution_error", "crash: status is execution_error");
        check(r["id"].asNumber() == 7.0, "crash: the request id is echoed");
        check(r["message"].asString().find("status 3") != std::string::npos, "crash: the exit status is reported");
        runner.shutdown();
        check(snapshotsLeft() == 0, "crash: the snapshot file is deleted");
    }

    // 5. Timeout: killed, execution_error.
    {
        const fs::path script =
            writeScript("helper-hang.sh", "echo '" + std::string(kLoadedOk) + "'\nread line\nexec sleep 60\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        MuseRenderOffload runner(makeHooks(queue, ""), ms(400));
        Replies replies;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(replies.wait(1, ms(15000)), "timeout: an answer arrives");
        const JSON r = JSON::parse(replies.first());
        check(r["status"].asString() == "execution_error" &&
                  r["message"].asString().find("stopped") != std::string::npos,
              "timeout: execution_error saying the render was stopped");
    }

    // 6. Shutdown mid-render kills the helper, joins promptly and answers nobody.
    {
        const fs::path pidFile = g_dir / "pid.txt";
        const fs::path script =
            writeScript("helper-long.sh", "echo $$ > '" + pidFile.string() + "'\necho '" + std::string(kLoadedOk) +
                                              "'\nread line\nexec sleep 60\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        auto runner = std::make_unique<MuseRenderOffload>(makeHooks(queue, ""));
        Replies replies;
        runner->hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 100 && !fs::exists(pidFile); ++i)
            std::this_thread::sleep_for(ms(50));
        std::this_thread::sleep_for(ms(300));
        const auto t0 = std::chrono::steady_clock::now();
        runner->shutdown();
        const auto took = std::chrono::duration_cast<ms>(std::chrono::steady_clock::now() - t0);
        check(took < ms(6000), "shutdown: joins promptly (" + std::to_string(took.count()) + " ms)");
        check(replies.got.empty(), "shutdown: no answer is sent");
        std::ifstream in(pidFile);
        long pid = 0;
        in >> pid;
        check(pid > 0 && ::kill(static_cast<pid_t>(pid), 0) != 0, "shutdown: the helper process is gone");
        check(!runner->hook()("render_song", kLine, [](std::string) {}), "shutdown: later requests are declined");
    }

    fs::remove_all(g_dir, ec);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
#endif
