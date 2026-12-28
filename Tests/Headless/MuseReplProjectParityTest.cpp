// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// FD-104: MuseRepl --project renders what the app would render.
//
// Builds a real project (one audio clip of a known tone), then
//   1. renders it in this process the way MuseRepl sets a session up, through
//      MuseService::render_song, and renders it again through the real MuseRepl
//      binary opened with --project: the two WAV files must be byte-identical;
//   2. checks the one-line {"loaded":...} report: ok, a missing asset named, an
//      unreadable project exits 2, and no --project prints no extra line;
//   3. drives MuseRenderOffload with the real MuseRepl: the call returns to the caller
//      at once and the answer arrives later, renderedBy "snapshot", with the same bytes again.

#include "../../Source/App/MuseRenderOffload.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../AestraCore/include/AestraJSON.h"
#include "../Support/TestTempDirectory.h"
#include "AudioEngine.h"
#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Models/ClipSource.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef MUSE_REPL_EXE
#error "MUSE_REPL_EXE must name the MuseRepl binary"
#endif

using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << message << "\n";
    if (!condition)
        ++g_failures;
}

constexpr int kRate = 48000;

bool writeToneWav(const fs::path& path, int numSamples) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t dataSize = static_cast<uint32_t>(numSamples) * 2u;
    out.write("RIFF", 4);
    u32(36u + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    u32(16);
    u16(1);
    u16(1);
    u32(kRate);
    u32(kRate * 2);
    u16(2);
    u16(16);
    out.write("data", 4);
    u32(dataSize);
    for (int i = 0; i < numSamples; ++i) {
        const double x = 0.5 * std::sin(2.0 * 3.14159265358979323846 * 440.0 * i / kRate);
        const auto s = static_cast<int16_t>(std::lround(x * 32767.0));
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
    }
    return static_cast<bool>(out);
}

bool writeProject(const fs::path& wav, const fs::path& project) {
    auto tm = std::make_shared<TrackManager>();
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    ClipSourceID src = tm->getSourceManager().getOrCreateSource(wav.string());
    if (src.value == 0)
        return false;
    AudioSlicePayload payload;
    payload.audioSourceId = src;
    payload.slices.push_back({0.0, static_cast<double>(kRate)});
    PatternID pat = tm->getPatternManager().createAudioPattern("Tone", 2.0, payload);
    if (pat.value == 0)
        return false;
    auto& playlist = tm->getPlaylistModel();
    playlist.setBPM(120.0);
    PlaylistLaneID lane = playlist.createLane("Tone");
    if (!lane.isValid() || tm->addChannel("Tone") == nullptr)
        return false;
    ClipInstanceID clip = playlist.addClipFromPattern(lane, pat, 0.0, 2.0);
    if (!clip.isValid())
        return false;
    return ProjectSerializer::save(project.string(), tm, 120.0, 0.0);
}

std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string requestFor(const fs::path& wavOut) {
    Aestra::JSON args = Aestra::JSON::object();
    args.set("file", Aestra::JSON(wavOut.string()));
    Aestra::JSON request = Aestra::JSON::object();
    request.set("id", Aestra::JSON(5.0));
    request.set("verb", Aestra::JSON("render_song"));
    request.set("args", args);
    return request.toString();
}

// Runs MuseRepl with literal `args` (no shell, so paths survive spaces and metacharacters),
// stdin from `requests` (written to a file), stdout captured.
int runRepl(const fs::path& dir, const std::vector<std::string>& args, const std::string& requests,
            std::string& stdoutText) {
    const fs::path in = dir / "repl-in.jsonl";
    const fs::path out = dir / "repl-out.jsonl";
    const fs::path err = dir / "repl-err.txt";
    {
        std::ofstream f(in, std::ios::trunc);
        f << requests;
    }
    const pid_t pid = ::fork();
    if (pid == 0) {
        const int inFd = ::open(in.c_str(), O_RDONLY);
        const int outFd = ::open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        const int errFd = ::open(err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (inFd >= 0)
            ::dup2(inFd, STDIN_FILENO);
        if (outFd >= 0)
            ::dup2(outFd, STDOUT_FILENO);
        if (errFd >= 0)
            ::dup2(errFd, STDERR_FILENO);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(MUSE_REPL_EXE));
        for (const auto& a : args)
            argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execv(MUSE_REPL_EXE, argv.data());
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    stdoutText = readAll(out);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        // The engine logger shares stdout; only JSON lines are protocol.
        if (!line.empty() && line.front() == '{')
            out.push_back(line);
    }
    return out;
}

// What MuseReplMain does after parsing flags, minus the I/O loop.
struct Session {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    AudioEngine engine;
    std::unique_ptr<MuseService> service;
    ProjectSerializer::LoadResult load;

    explicit Session(const fs::path& project) {
        PluginManager::getInstance().initialize();
        tm->setOutputSampleRate(kRate);
        tm->setInputSampleRate(kRate);
        tm->setInputChannelCount(0);
        tm->getUnitManager().setPatternManager(&tm->getPatternManager());
        engine.setSampleRate(kRate);
        engine.setBufferConfig(4096, 2);
        MuseService::wireHeadlessEngine(tm, engine);
        engine.initialize();
        CommandRegistry::initialize();
        load = ProjectSerializer::load(project.string(), tm);
        engine.setBPM(static_cast<float>(load.tempo));
        service = std::make_unique<MuseService>(tm.get(), &engine);
    }
};

} // namespace

int main() {
    const Aestra::Tests::ScopedTempDirectory dir{"MuseReplParity"};
    const fs::path wav = dir.path() / "tone.wav";
    const fs::path project = dir.path() / "tone.aes";
    check(writeToneWav(wav, kRate), "write the tone sample");
    check(writeProject(wav, project), "build and save the tone project");
    if (g_failures > 0)
        return 1;

    // In-process reference render.
    const fs::path inProcessWav = dir.path() / "inprocess.wav";
    Session session(project);
    check(session.load.ok && session.load.missingAssets.empty(), "reference session loads the project");
    const Aestra::JSON reference = Aestra::JSON::parse(session.service->handleRequest(requestFor(inProcessWav)));
    check(reference["status"].asString() == "ok", "in-process render_song succeeds");
    const double referenceFrames = reference["result"]["frames"].asNumber();
    check(referenceFrames > 0.0, "the render is not empty");

    // 1. The real MuseRepl, opened with --project.
    {
        const fs::path replWav = dir.path() / "repl.wav";
        std::string out;
        const int code = runRepl(dir.path(), {"--project", project.string(), "--sample-rate", "48000"},
                                 requestFor(replWav) + "\n", out);
        const auto got = lines(out);
        check(code == 0, "MuseRepl --project exits 0");
        check(got.size() == 2, "MuseRepl --project prints the loaded line, then one response per request");
        if (got.size() == 2) {
            const Aestra::JSON loaded = Aestra::JSON::parse(got[0]);
            check(loaded.has("loaded") && loaded["loaded"]["ok"].asBool(), "loaded.ok is true");
            check(loaded["loaded"]["missingAssets"].size() == 0 && loaded["loaded"]["missingPlugins"].size() == 0,
                  "nothing missing");
            const Aestra::JSON response = Aestra::JSON::parse(got[1]);
            check(response["status"].asString() == "ok", "MuseRepl render_song succeeds");
            check(response["result"]["frames"].asNumber() == referenceFrames,
                  "same frame count as the in-process render");
            check(std::abs(response["result"]["peakDb"].asNumber() - reference["result"]["peakDb"].asNumber()) < 0.01,
                  "same peak within 0.01 dB");
        }
        const std::string a = readAll(inProcessWav);
        const std::string b = readAll(replWav);
        check(!a.empty() && a == b, "the two WAV files are byte-identical");
    }

    // 2. Without --project nothing extra is printed.
    {
        std::string out;
        const int code =
            runRepl(dir.path(), {"--sample-rate", "48000"}, "{\"id\":1,\"verb\":\"list_tracks\"}\n", out);
        const auto got = lines(out);
        check(code == 0 && got.size() == 1 && got[0].find("\"loaded\"") == std::string::npos,
              "without --project there is no loaded line");
    }

    // 3. A project that cannot be read: reported, exit 2, no requests served.
    {
        std::string out;
        const int code = runRepl(dir.path(), {"--project", (dir.path() / "nope.aes").string()},
                                 "{\"id\":1,\"verb\":\"list_tracks\"}\n", out);
        const auto got = lines(out);
        check(code == 2, "an unreadable project exits 2");
        check(got.size() == 1 && got[0].find("\"ok\":false") != std::string::npos &&
                  got[0].find("error") != std::string::npos,
              "and says so on one line, with the error");
    }

    // 4. The real helper behind the offload: returns at once, answers later, same bytes.
    {
        const fs::path offloadWav = dir.path() / "offload.wav";
        ::setenv("AESTRA_MUSE_REPL_PATH", MUSE_REPL_EXE, 1);
        ::setenv("XDG_RUNTIME_DIR", dir.path().c_str(), 1);
        Aestra::MuseRenderOffloadHooks hooks;
        hooks.snapshot = [&](std::string& out) {
            auto ser = ProjectSerializer::serialize(session.tm, 120.0, 0.0, 0);
            out = std::move(ser.contents);
            return ser.ok;
        };
        hooks.projectPath = [&]() { return project.string(); };
        hooks.sampleRate = []() { return static_cast<uint32_t>(kRate); };
        hooks.postToMain = [](std::function<void()>) { return false; };
        hooks.renderInApp = [&](const std::string& l) { return session.service->handleRequest(l); };

        std::mutex m;
        std::condition_variable cv;
        std::string reply;
        Aestra::MuseRenderOffload runner(std::move(hooks));
        const bool taken = runner.hook()("render_song", requestFor(offloadWav), [&](std::string s) {
            // Notify under the lock so the waiter cannot destroy m/cv while the notify is still running.
            std::lock_guard<std::mutex> lock(m);
            reply = std::move(s);
            cv.notify_all();
        });
        check(taken, "the offload takes the render");
        bool answered = false;
        {
            std::unique_lock<std::mutex> lock(m);
            answered = cv.wait_for(lock, std::chrono::seconds(120), [&] { return !reply.empty(); });
        }
        runner.shutdown();
        check(answered, "the answer arrives later");
        const Aestra::JSON answer = Aestra::JSON::parse(reply);
        check(answer["status"].asString() == "ok", "the offloaded render succeeds (" + reply + ")");
        check(answer["result"]["renderedBy"].asString() == "snapshot", "and says it was rendered from a snapshot");
        check(readAll(offloadWav) == readAll(inProcessWav),
              "and the snapshot render is byte-identical to the in-process one");
    }

    // 5. A missing asset is named in the loaded line (the offload would fall back in-app on it).
    {
        std::error_code ec;
        fs::remove(wav, ec);
        std::string out;
        const int code = runRepl(dir.path(), {"--project", project.string()}, "", out);
        const auto got = lines(out);
        check(code == 0 && got.size() == 1, "a project with a missing asset still opens");
        if (!got.empty()) {
            const Aestra::JSON loaded = Aestra::JSON::parse(got[0]);
            check(loaded["loaded"]["missingAssets"].size() == 1, "and the loaded line names the missing asset");
        }
    }

    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
