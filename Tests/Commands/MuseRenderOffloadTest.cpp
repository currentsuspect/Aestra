// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// MuseRenderOffload (FD-104): the app's snapshot runner, driven with fake helper
// scripts so every outcome is reachable: helper missing, snapshot answered, snapshot
// missing assets, helper crash, timeout, shutdown. The real MuseRepl is exercised by
// MuseReplProjectParityTest.

#include "MuseRenderOffload.h"

#include "AestraJSON.h"
#include "Plugin/PluginHost.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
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
using Aestra::Audio::IPluginInstance;
using Aestra::Audio::MidiBuffer;
using Aestra::Audio::PluginFormat;
using Aestra::Audio::PluginInfo;
using Aestra::Audio::PluginParameter;
using Aestra::Audio::PluginType;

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
    bool empty() {
        std::lock_guard<std::mutex> lock(mutex);
        return got.empty();
    }
    std::string first() {
        std::lock_guard<std::mutex> lock(mutex);
        return got.empty() ? std::string() : got.front();
    }
    size_t size() {
        std::lock_guard<std::mutex> lock(mutex);
        return got.size();
    }
    std::vector<std::string> all() {
        std::lock_guard<std::mutex> lock(mutex);
        return got;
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

class BlockingOopPlugin final : public IPluginInstance {
public:
    BlockingOopPlugin() {
        m_info.id = "test.blocking-oop";
        m_info.name = "test.blocking-oop";
        m_info.vendor = "Aestra Tests";
        m_info.version = "1.0";
        m_info.category = "Test";
        m_info.format = PluginFormat::Internal;
        m_info.type = PluginType::Effect;
        m_info.numAudioInputs = 2;
        m_info.numAudioOutputs = 2;
    }

    bool initialize(double, uint32_t) override { return true; }
    void shutdown() override {}
    void activate() override {}
    void deactivate() override {}
    bool isActive() const override { return true; }

    std::vector<PluginParameter> getParameters() const override { return {}; }
    uint32_t getParameterCount() const override { return 0; }
    float getParameter(uint32_t) const override { return 0.0f; }
    void setParameter(uint32_t, float) override {}
    std::string getParameterDisplay(uint32_t) const override { return {}; }

    bool isOutOfProcess() const noexcept override { return true; }
    void process(const float* const* inputs, float** outputs, uint32_t, uint32_t numOutputChannels, uint32_t numFrames,
                 const MidiBuffer*, MidiBuffer*) override {
        for (uint32_t ch = 0; ch < numOutputChannels; ++ch) {
            for (uint32_t i = 0; i < numFrames; ++i)
                outputs[ch][i] = inputs ? inputs[ch][i] : 0.0f;
        }
    }
    bool saveStateWithResult(std::vector<uint8_t>& out) const override {
        entered.store(true, std::memory_order_release);
        std::unique_lock<std::mutex> lock(mutex);
        wakeCv.wait(lock, [&] { return gate.load(std::memory_order_acquire); });
        out = blob;
        return true;
    }
    std::vector<uint8_t> saveState() const override { return blob; }
    bool loadState(const std::vector<uint8_t>&) override { return true; }

    bool hasEditor() const override { return false; }
    bool openEditor(void*) override { return false; }
    void closeEditor() override {}
    bool isEditorOpen() const override { return false; }
    std::pair<int, int> getEditorSize() const override { return {0, 0}; }
    bool resizeEditor(int, int) override { return false; }

    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    uint32_t getTailSamples() const override { return 0; }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return false; }

    void releaseGate() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            gate.store(true, std::memory_order_release);
        }
        wakeCv.notify_all();
    }

    const std::vector<uint8_t> blob{0x09, 0x09};
    mutable std::atomic<bool> entered{false};
    mutable std::atomic<bool> gate{false};
    mutable std::mutex mutex;
    mutable std::condition_variable wakeCv;

private:
    PluginInfo m_info;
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

bool waitForFile(const fs::path& path, std::chrono::milliseconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    std::error_code ec;
    while (std::chrono::steady_clock::now() < deadline) {
        if (fs::exists(path, ec))
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return fs::exists(path, ec);
}

size_t countFiles(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(dir, ec))
        return 0;
    size_t count = 0;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        (void)entry;
        ++count;
    }
    return count;
}

bool waitForCount(const fs::path& dir, size_t expected, std::chrono::milliseconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline) {
        if (countFiles(dir) >= expected)
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return countFiles(dir) >= expected;
}

fs::path writeGateHelper(const std::string& name, const fs::path& readyDir, const fs::path& startedDir,
                         const fs::path& release) {
    fs::create_directories(readyDir);
    fs::create_directories(startedDir);
    return writeScript(name, "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[],\"missingPlugins\":[]}}'\n"
                             "touch '" +
                                 readyDir.string() +
                                 "/ready-'$$\n"
                                 "read line\n"
                                 "reqid=$(printf '%s' \"$line\" | grep -o '[0-9][0-9]*' | head -n 1)\n"
                                 "[ -n \"$reqid\" ] || reqid=1\n"
                                 "touch '" +
                                 startedDir.string() +
                                 "/started-'$$\n"
                                 "while [ ! -f '" +
                                 release.string() +
                                 "' ]; do sleep 0.01; done\n"
                                 "printf '{\"id\":%s,\"status\":\"ok\",\"verb\":\"render_song\",\"result\":{}}\n' \"$reqid\"\n");
}

std::string renderRequestFor(int id, const fs::path& output) {
    return "{\"id\":" + std::to_string(id) + ",\"verb\":\"render_song\",\"args\":{\"file\":\"" + output.string() +
           "\"}}";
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
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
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
        const fs::path renderStarted = g_dir / "render-started";
        const fs::path renderRelease = g_dir / "render-release";
        const fs::path renderFinished = g_dir / "render-finished";
        const fs::path script =
            writeScript("helper-ok.sh",
                        "echo \"$@\" > '" + argsFile.string() +
                            "'\n"
                            "echo '[12:00:00] [ERROR] the engine logger shares stdout'\n"
                            "echo '" +
                            std::string(kLoadedOk) +
                            "'\n"
                            "read line\n"
                            "touch '" +
                            renderStarted.string() +
                            "'\n"
                            "while [ ! -f '" +
                            renderRelease.string() +
                            "' ]; do sleep 0.01; done\n"
                            "echo '{\"id\":7,\"status\":\"ok\",\"verb\":\"render_song\",\"result\":{\"frames\":99}}'\n"
                            "touch '" +
                            renderFinished.string() + "'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        const fs::path projectFile = g_dir / "proj" / "song.aes";
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, projectFile.string()));
        const int before = g_inAppRuns;
        std::atomic<bool> hookReturned{false};
        std::atomic<bool> taken{false};
        std::thread hookThread([&] {
            taken = runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
            hookReturned = true;
        });
        const bool renderStartedSeen = waitForFile(renderStarted, ms(10000));
        check(renderStartedSeen, "helper: the render started");
        const auto hookDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (!hookReturned.load() && std::chrono::steady_clock::now() < hookDeadline)
            std::this_thread::sleep_for(ms(10));
        check(hookReturned.load(), "helper: the call returned before rendering finished");
        check(replies.empty(), "helper: no answer yet while the render runs");
        check(!fs::exists(renderFinished), "helper: rendering is still blocked at the helper gate");
        { std::ofstream release(renderRelease); }
        hookThread.join();
        check(taken.load(), "helper: the request is taken");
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
        Replies replies;
        auto hooks = makeHooks(queue, "");
        hooks.safetyLimiterEnabled = [] { return false; };
        hooks.dcRemovalEnabled = [] { return true; };
        MuseRenderOffload runner(hooks);
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(replies.wait(1, ms(10000)), "unsaved: the answer arrives");
        std::ifstream in(argsFile);
        std::string args;
        std::getline(in, args);
        check(args.find("--asset-base") == std::string::npos, "unsaved project: no --asset-base");
        check(args.find("--safety-limiter 0") != std::string::npos,
              "unsaved: the live limiter setting reaches the helper");
        check(args.find("--dc-removal 1") != std::string::npos,
              "unsaved: the live DC-removal setting reaches the helper");
    }

    // 3. The snapshot loads with a missing asset: handed back to the UI thread, in-app.
    {
        const fs::path script = writeScript(
            "helper-missing.sh",
            "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[\"kick.wav\"],\"missingPlugins\":[]}}'\nread line\nexec "
            "sleep 5\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        const int before = g_inAppRuns;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 200 && replies.empty(); ++i) {
            queue.drain();
            std::this_thread::sleep_for(ms(50));
        }
        check(!replies.empty(), "missing asset: the render comes back to the UI thread and answers");
        check(g_inAppRuns == before + 1, "missing asset: it ran in-app, on the draining thread");
        check(resultField(replies.first(), "renderedBy") == "in-app", "missing asset: renderedBy is in-app");
        check(resultField(replies.first(), "renderFallback").find("missing 1 asset") != std::string::npos,
              "missing asset: the reason says what is missing");
        const auto t0 = std::chrono::steady_clock::now();
        runner.shutdown();
        check(std::chrono::steady_clock::now() - t0 < ms(5000), "missing asset: the helper was killed, not waited for");
    }

    // 3a. A plugin rejected its saved state: handed back to the UI thread, in-app.
    {
        const fs::path script = writeScript(
            "helper-unreadable-plugin.sh",
            "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[],\"missingPlugins\":[],\"unreadablePluginState\":[{"
            "\"pluginId\":\"com.example.plugin\",\"location\":\"Track 1\"}]}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        const int before = g_inAppRuns;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 200 && replies.empty(); ++i) {
            queue.drain();
            std::this_thread::sleep_for(ms(50));
        }
        check(!replies.empty(), "unreadable plugin state: the render comes back and answers");
        check(g_inAppRuns == before + 1, "unreadable plugin state: it ran in-app");
        check(resultField(replies.first(), "renderFallback").find("saved state could not be read") != std::string::npos,
              "unreadable plugin state: the reason names rejected saved state");
        runner.shutdown();
    }

    // 3b. The snapshot did not load at all.
    {
        const fs::path script =
            writeScript("helper-notok.sh", "echo '{\"loaded\":{\"ok\":false,\"error\":\"corrupt\"}}'\nexit 2\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 200 && replies.empty(); ++i) {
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
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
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
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""), ms(400));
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
        Replies replies;
        auto runner = std::make_unique<MuseRenderOffload>(makeHooks(queue, ""));
        runner->hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        for (int i = 0; i < 100 && !fs::exists(pidFile); ++i)
            std::this_thread::sleep_for(ms(50));
        std::this_thread::sleep_for(ms(300));
        const auto t0 = std::chrono::steady_clock::now();
        runner->shutdown();
        const auto took = std::chrono::duration_cast<ms>(std::chrono::steady_clock::now() - t0);
        check(took < ms(6000), "shutdown: joins promptly (" + std::to_string(took.count()) + " ms)");
        check(replies.empty(), "shutdown: no answer is sent");
        std::ifstream in(pidFile);
        long pid = 0;
        in >> pid;
        check(pid > 0 && ::kill(static_cast<pid_t>(pid), 0) != 0, "shutdown: the helper process is gone");
        check(!runner->hook()("render_song", kLine, [](std::string) {}), "shutdown: later requests are declined");
    }

    // Destination identity: equivalent paths share a lock; distinct outputs do not.
    {
        const fs::path readyDir = g_dir / "same-ready";
        const fs::path startedDir = g_dir / "same-started";
        const fs::path release = g_dir / "same-release";
        const fs::path script = writeGateHelper("helper-same-output.sh", readyDir, startedDir, release);
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        const fs::path output = g_dir / "same-output.wav";
        const fs::path outputSpelling = g_dir / "." / "same-output.wav";
        runner.hook()("render_song", renderRequestFor(1, output), [&](std::string s) { replies.push(std::move(s)); });
        runner.hook()("render_song", renderRequestFor(2, outputSpelling),
                      [&](std::string s) { replies.push(std::move(s)); });
        check(waitForCount(readyDir, 2, ms(10000)), "same output: both helpers loaded");
        check(waitForCount(startedDir, 1, ms(10000)) && countFiles(startedDir) == 1,
              "same output and equivalent spelling: only one render runs");
        const auto contentionDeadline = std::chrono::steady_clock::now() + ms(1000);
        while (countFiles(startedDir) < 2 && std::chrono::steady_clock::now() < contentionDeadline)
            std::this_thread::sleep_for(ms(10));
        check(countFiles(startedDir) == 1,
              "same output: the second worker waits on the destination instead of starting its render");
        { std::ofstream unlock(release); }
        check(replies.wait(2, ms(10000)), "same output: both requests answer after serialization");
        runner.shutdown();
    }
    {
        const fs::path readyDir = g_dir / "distinct-ready";
        const fs::path startedDir = g_dir / "distinct-started";
        const fs::path release = g_dir / "distinct-release";
        const fs::path script = writeGateHelper("helper-distinct-output.sh", readyDir, startedDir, release);
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        runner.hook()("render_song", renderRequestFor(1, g_dir / "distinct-a.wav"),
                      [&](std::string s) { replies.push(std::move(s)); });
        runner.hook()("render_song", renderRequestFor(2, g_dir / "distinct-b.wav"),
                      [&](std::string s) { replies.push(std::move(s)); });
        check(waitForCount(readyDir, 2, ms(10000)), "distinct outputs: both helpers loaded");
        check(waitForCount(startedDir, 2, ms(10000)), "distinct outputs: renders run in parallel");
        { std::ofstream unlock(release); }
        check(replies.wait(2, ms(10000)), "distinct outputs: both requests answer");
        runner.shutdown();
    }

    // A fallback for a destination a helper is already writing must not park the
    // calling (UI) thread on that destination's lock: it queues and runs in-app
    // once the helper's render releases the destination.
    {
        const fs::path readyDir = g_dir / "contended-ready";
        const fs::path startedDir = g_dir / "contended-started";
        const fs::path release = g_dir / "contended-release";
        const fs::path script = writeGateHelper("helper-contended.sh", readyDir, startedDir, release);
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        const fs::path output = g_dir / "contended.wav";
        const int before = g_inAppRuns;
        runner.hook()("render_song", renderRequestFor(1, output), [&](std::string s) { replies.push(std::move(s)); });
        check(waitForCount(startedDir, 1, ms(10000)), "contended fallback: the helper render holds the destination");
        ::setenv("AESTRA_MUSE_REPL_PATH", (g_dir / "does-not-exist").c_str(), 1);
        const auto t0 = std::chrono::steady_clock::now();
        const bool taken = runner.hook()("render_song", renderRequestFor(2, g_dir / "." / "contended.wav"),
                                         [&](std::string s) { replies.push(std::move(s)); });
        const auto took = std::chrono::duration_cast<ms>(std::chrono::steady_clock::now() - t0);
        check(taken, "contended fallback: the request is taken");
        check(took < ms(5000), "contended fallback: the caller did not wait for the destination (" +
                                  std::to_string(took.count()) + " ms)");
        check(replies.empty(), "contended fallback: nothing answered while the helper renders");
        { std::ofstream unlock(release); }
        const auto drainDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (replies.size() < 2 && std::chrono::steady_clock::now() < drainDeadline) {
            queue.drain();
            std::this_thread::sleep_for(ms(10));
        }
        check(replies.size() == 2, "contended fallback: both requests answer");
        check(g_inAppRuns == before + 1,
              "contended fallback: the second render ran in-app after the first finished");
        int snapshot = 0, inApp = 0;
        for (const auto& r : replies.all()) {
            if (resultField(r, "renderedBy") == "snapshot")
                ++snapshot;
            if (resultField(r, "renderedBy") == "in-app")
                ++inApp;
        }
        check(snapshot == 1 && inApp == 1, "contended fallback: one snapshot render, one in-app render");
        runner.shutdown();
    }

    // A diagnostic JSON line from the helper is not the reply: the real envelope after it is.
    {
        const fs::path script =
            writeScript("helper-diagnostic.sh",
                        "echo '" + std::string(kLoadedOk) +
                            "'\nread line\n"
                            "echo '{\"level\":\"info\",\"message\":\"still rendering\"}'\n"
                            "echo '{\"id\":7,\"status\":\"ok\",\"verb\":\"render_song\",\"result\":{\"frames\":5}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(replies.wait(1, ms(10000)), "diagnostic line: an answer arrives");
        check(JSON::parse(replies.first())["result"]["frames"].asNumber() == 5.0,
              "diagnostic line: the answer is the real reply, not the diagnostic");
        runner.shutdown();
    }

    // A non-numeric request id gets the service's parse_error at once: no snapshot, no helper.
    {
        const fs::path script =
            writeScript("helper-id.sh", "echo '" + std::string(kLoadedOk) +
                                            "'\nread line\necho '{\"id\":7,\"status\":\"ok\",\"result\":{}}\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        const int before = g_inAppRuns;
        const std::string badId = "{\"id\":\"seven\",\"verb\":\"render_song\",\"args\":{\"file\":\"out.wav\"}}";
        const bool taken = runner.hook()("render_song", badId, [&](std::string s) { replies.push(std::move(s)); });
        check(taken, "string id: the offload takes the request");
        const JSON r = JSON::parse(replies.first());
        check(r["status"].asString() == "parse_error", "string id: parse_error, like the in-app service");
        check(g_inAppRuns == before, "string id: nothing rendered in-app");
        check(snapshotsLeft() == 0, "string id: no snapshot taken for a helper that never starts");
        runner.shutdown();
    }

    // verify_render reserves its reference file too: while a render is writing the file a
    // verify reads its digest from, the verify's helper does not receive its request yet.
    {
        const fs::path readyDir = g_dir / "verify-ready";
        const fs::path startedDir = g_dir / "verify-started";
        const fs::path release = g_dir / "verify-release";
        const fs::path script = writeGateHelper("helper-verify.sh", readyDir, startedDir, release);
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        const fs::path output = g_dir / "verify-target.wav";
        runner.hook()("render_song", renderRequestFor(1, output), [&](std::string s) { replies.push(std::move(s)); });
        const std::string verify = "{\"id\":2,\"verb\":\"verify_render\",\"args\":{\"file\":\"" +
                                   (g_dir / "verify-out.wav").string() + "\",\"against\":\"" + output.string() +
                                   "\"}}";
        runner.hook()("verify_render", verify, [&](std::string s) { replies.push(std::move(s)); });
        check(waitForCount(readyDir, 2, ms(10000)), "verify reserve: both helpers loaded");
        check(waitForCount(startedDir, 1, ms(10000)), "verify reserve: the render starts");
        const auto verifyDeadline = std::chrono::steady_clock::now() + ms(1000);
        while (countFiles(startedDir) < 2 && std::chrono::steady_clock::now() < verifyDeadline)
            std::this_thread::sleep_for(ms(10));
        check(countFiles(startedDir) == 1,
              "verify reserve: verify_render waits for the reference it reads, not just its output");
        { std::ofstream unlock(release); }
        check(replies.wait(2, ms(10000)), "verify reserve: both requests answer after the render finishes");
        runner.shutdown();
    }

    // A fallback queued under one session must not render against the next one.
    {
        const fs::path script = writeScript(
            "helper-gen.sh",
            "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[\"kick.wav\"],\"missingPlugins\":[]}}'\nread line\nexec "
            "sleep 5\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        auto hooks = makeHooks(queue, "");
        std::atomic<uint64_t> generation{1};
        hooks.documentGeneration = [&generation]() { return generation.load(); };
        MuseRenderOffload runner(hooks);
        const int before = g_inAppRuns;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        std::this_thread::sleep_for(ms(500));
        generation.store(2);
        for (int i = 0; i < 200 && replies.empty(); ++i) {
            queue.drain();
            std::this_thread::sleep_for(ms(50));
        }
        check(!replies.empty(), "generation: an answer still arrives");
        const JSON r = JSON::parse(replies.first());
        check(r["status"].asString() == "execution_error",
              "generation: a session-changed fallback is an error, not a render");
        check(g_inAppRuns == before, "generation: nothing rendered against the new session");
        runner.shutdown();
    }

    // Concurrent jobs are bounded before any snapshot is taken: the fifth request is refused
    // at once with a correlated error while four gated renders hold the slots.
    {
        const fs::path readyDir = g_dir / "busy-ready";
        const fs::path startedDir = g_dir / "busy-started";
        const fs::path release = g_dir / "busy-release";
        const fs::path script = writeGateHelper("helper-busy.sh", readyDir, startedDir, release);
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        MuseRenderOffload runner(makeHooks(queue, ""));
        for (int id = 1; id <= 5; ++id) {
            runner.hook()("render_song", renderRequestFor(id, g_dir / ("busy-" + std::to_string(id) + ".wav")),
                          [&](std::string s) { replies.push(std::move(s)); });
        }
        check(waitForCount(startedDir, 4, ms(10000)), "busy bound: four renders hold the job slots");
        check(replies.size() == 1, "busy bound: the fifth request is refused at once, before any render");
        const JSON busy = JSON::parse(replies.first());
        check(busy["status"].asString() == "execution_error" &&
                  busy["message"].asString().find("queue is full") != std::string::npos,
              "busy bound: the refusal is a correlated execution_error");
        { std::ofstream unlock(release); }
        check(replies.wait(5, ms(10000)), "busy bound: the four admitted renders answer after release");
        runner.shutdown();
    }

    // A fallback queued under one session must not render against the next one.
    {
        const fs::path script = writeScript(
            "helper-gen.sh",
            "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[\"kick.wav\"],\"missingPlugins\":[]}}'\nread line\nexec "
            "sleep 5\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        auto hooks = makeHooks(queue, "");
        std::atomic<uint64_t> generation{1};
        hooks.documentGeneration = [&generation]() { return generation.load(); };
        MuseRenderOffload runner(hooks);
        const int before = g_inAppRuns;
        runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        std::this_thread::sleep_for(ms(500));
        generation.store(2);
        for (int i = 0; i < 200 && replies.empty(); ++i) {
            queue.drain();
            std::this_thread::sleep_for(ms(50));
        }
        check(!replies.empty(), "generation: an answer still arrives");
        const JSON r = JSON::parse(replies.first());
        check(r["status"].asString() == "execution_error",
              "generation: a session-changed fallback is an error, not a render");
        check(g_inAppRuns == before, "generation: nothing rendered against the new session");
        runner.shutdown();
    }

    // Async plugin-state capture (#1548): a wedged out-of-process plugin parks a worker,
    // never the thread that took the request; serialize runs back on the main queue.
    {
        const fs::path script =
            writeScript("helper-async.sh", "echo '" + std::string(kLoadedOk) +
                                               "'\nread line\necho "
                                               "'{\"id\":7,\"status\":\"ok\",\"result\":{\"frames\":5}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        auto plugin = std::make_shared<BlockingOopPlugin>();
        std::atomic<bool> syncSnapshotUsed{false};
        std::atomic<bool> serializeRan{false};
        std::atomic<bool> serializeOnMain{false};
        std::atomic<bool> capturerServedBlob{false};
        const std::thread::id mainThreadId = std::this_thread::get_id();
        auto hooks = makeHooks(queue, "");
        hooks.snapshot = [&syncSnapshotUsed](std::string& out) {
            syncSnapshotUsed.store(true, std::memory_order_release);
            out = "{}";
            return true;
        };
        hooks.collectPluginStateTargets = [plugin]() { return std::vector<Aestra::Audio::PluginInstancePtr>{plugin}; };
        hooks.snapshotWithPluginStates = [&plugin, &serializeRan, &serializeOnMain, &capturerServedBlob, mainThreadId](
                                             const Aestra::Audio::PluginStatePreCapture& pre, std::string& out) {
            serializeRan.store(true, std::memory_order_release);
            serializeOnMain.store(std::this_thread::get_id() == mainThreadId, std::memory_order_release);
            auto capturer = pre.capturer();
            std::vector<uint8_t> blob;
            capturerServedBlob.store(capturer(*plugin, blob) && blob == plugin->blob, std::memory_order_release);
            out = "{\"async\":true}";
            return true;
        };
        MuseRenderOffload runner(hooks);
        const int before = g_inAppRuns;
        const bool taken = runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(taken, "async capture: the request is taken");

        const auto enteredDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (!plugin->entered.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < enteredDeadline)
            std::this_thread::sleep_for(ms(10));
        check(plugin->entered.load(std::memory_order_acquire), "async capture: plugin capture started on a worker");
        check(!serializeRan.load(std::memory_order_acquire),
              "async capture: serialize did not wait for the wedged plugin");
        check(!syncSnapshotUsed.load(std::memory_order_acquire),
              "async capture: the synchronous snapshot hook is not used");

        plugin->releaseGate();
        bool pumped = false;
        const auto pumpDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (std::chrono::steady_clock::now() < pumpDeadline) {
            if (queue.drain() > 0) {
                pumped = true;
                break;
            }
            std::this_thread::sleep_for(ms(10));
        }
        check(pumped, "async capture: serialize was posted back to the main queue");
        check(serializeRan.load(std::memory_order_acquire) && serializeOnMain.load(std::memory_order_acquire),
              "async capture: serialize ran on the main thread");
        check(capturerServedBlob.load(std::memory_order_acquire),
              "async capture: the capturer served the pre-captured blob");
        check(replies.wait(1, ms(10000)), "async capture: the helper answer arrives");
        check(resultField(replies.first(), "renderedBy") == "snapshot", "async capture: renderedBy is snapshot");
        check(g_inAppRuns == before, "async capture: nothing ran in-app");
        runner.shutdown();
        check(snapshotsLeft() == 0, "async capture: the snapshot file is deleted afterwards");
    }

    // Async capture across a session change: the delayed serialize must not run
    // against the new document (PR #1550 review).
    {
        const fs::path script =
            writeScript("helper-async-gen.sh", "echo '" + std::string(kLoadedOk) +
                                                   "'\nread line\necho "
                                                   "'{\"id\":7,\"status\":\"ok\",\"result\":{\"frames\":5}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        auto plugin = std::make_shared<BlockingOopPlugin>();
        std::atomic<uint64_t> generation{1};
        std::atomic<bool> serializeRan{false};
        auto hooks = makeHooks(queue, "");
        hooks.documentGeneration = [&generation]() { return generation.load(); };
        hooks.collectPluginStateTargets = [plugin]() { return std::vector<Aestra::Audio::PluginInstancePtr>{plugin}; };
        hooks.snapshotWithPluginStates = [&serializeRan](const Aestra::Audio::PluginStatePreCapture& pre,
                                                         std::string& out) {
            (void)pre;
            serializeRan.store(true, std::memory_order_release);
            out = "{\"async\":true}";
            return true;
        };
        MuseRenderOffload runner(hooks);
        const bool taken = runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(taken, "async generation: the request is taken");

        const auto enteredDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (!plugin->entered.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < enteredDeadline)
            std::this_thread::sleep_for(ms(10));
        check(plugin->entered.load(std::memory_order_acquire), "async generation: capture started");

        generation.store(2);
        plugin->releaseGate();
        const auto replyDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (replies.empty() && std::chrono::steady_clock::now() < replyDeadline) {
            queue.drain();
            std::this_thread::sleep_for(ms(10));
        }
        check(!replies.empty(), "async generation: an answer still arrives");
        check(!serializeRan.load(std::memory_order_acquire),
              "async generation: serialize did not run against the new session");
        const JSON r = JSON::parse(replies.first());
        check(r["status"].asString() == "execution_error" &&
                  r["message"].asString().find("session changed") != std::string::npos,
              "async generation: the reply is the session-changed error");
        runner.shutdown();
    }

    // Async capture across a same-session edit: plugin state and session state
    // must come from one moment, or the render falls back in-app (#1550 round 2).
    {
        const fs::path script =
            writeScript("helper-async-edit.sh", "echo '" + std::string(kLoadedOk) +
                                                    "'\nread line\necho "
                                                    "'{\"id\":7,\"status\":\"ok\",\"result\":{\"frames\":5}}'\n");
        ::setenv("AESTRA_MUSE_REPL_PATH", script.c_str(), 1);
        MainQueue queue;
        Replies replies;
        auto plugin = std::make_shared<BlockingOopPlugin>();
        std::atomic<uint64_t> revision{1};
        std::atomic<bool> serializeRan{false};
        auto hooks = makeHooks(queue, "");
        hooks.editRevision = [&revision]() { return revision.load(); };
        hooks.collectPluginStateTargets = [plugin]() { return std::vector<Aestra::Audio::PluginInstancePtr>{plugin}; };
        hooks.snapshotWithPluginStates = [&serializeRan](const Aestra::Audio::PluginStatePreCapture& pre,
                                                         std::string& out) {
            (void)pre;
            serializeRan.store(true, std::memory_order_release);
            out = "{\"async\":true}";
            return true;
        };
        MuseRenderOffload runner(hooks);
        const int before = g_inAppRuns;
        const bool taken = runner.hook()("render_song", kLine, [&](std::string s) { replies.push(std::move(s)); });
        check(taken, "async edit: the request is taken");

        const auto enteredDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (!plugin->entered.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < enteredDeadline)
            std::this_thread::sleep_for(ms(10));
        check(plugin->entered.load(std::memory_order_acquire), "async edit: capture started");

        revision.store(2);
        plugin->releaseGate();
        const auto replyDeadline = std::chrono::steady_clock::now() + ms(10000);
        while (replies.empty() && std::chrono::steady_clock::now() < replyDeadline) {
            queue.drain();
            std::this_thread::sleep_for(ms(10));
        }
        check(!replies.empty(), "async edit: an answer still arrives");
        check(!serializeRan.load(std::memory_order_acquire),
              "async edit: serialize did not mix new session state with captured plugin state");
        check(resultField(replies.first(), "renderedBy") == "in-app", "async edit: renderedBy is in-app");
        check(resultField(replies.first(), "renderFallback").find("changed while plugin state was captured") !=
                  std::string::npos,
              "async edit: the fallback reason names the edit during capture");
        check(g_inAppRuns == before + 1, "async edit: the render ran in-app");
        runner.shutdown();
    }

    fs::remove_all(g_dir, ec);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
#endif
