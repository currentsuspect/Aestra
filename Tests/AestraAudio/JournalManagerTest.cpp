// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// JournalCodec tests (SPEC-033): diff/apply exactness, frame torn-tail
// handling, and replay hash-chain verification. Manager-level tests live
// further down in this file as the manager grows.

#include "Core/JournalManager.h"

#include "../Support/TestTempDirectory.h"
#include "AestraJSON.h"
#include "Core/JournalCodec.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace {

// This test binary's own path, for re-execing the crash stand-in child. /proc/self/exe does not exist
// on macOS; dyld has the real API there.
#ifndef _WIN32  // only the crash stand-in sub-tests (themselves non-Windows) call this
std::string selfExePath() {
    char buf[4096];
#ifdef __APPLE__
    uint32_t size = sizeof(buf);
    return _NSGetExecutablePath(buf, &size) == 0 ? std::string(buf) : std::string();
#else
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return {};
    buf[n] = '\0';
    return std::string(buf);
#endif
}
#endif  // _WIN32

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

using namespace Aestra::Audio;
using Aestra::JSON;

JSON parseOrDie(const std::string& text) {
    JSON root = JSON::parse(text);
    require(root.isObject(), "test fixture JSON must parse");
    return root;
}

bool applyEq(const std::string& baseText, const std::string& targetText) {
    JSON base = parseOrDie(baseText);
    const JSON target = parseOrDie(targetText);
    const JSON patch = JournalCodec::diffTrees(base, target);
    if (!JournalCodec::applyPatch(base, patch))
        return false;
    return base.toString(0) == target.toString(0);
}

void testCodecDiffApplyExactness() {
    require(applyEq(R"({"a":1,"nested":{"x":[1,2,3],"y":"s"},"gone":true})",
                    R"({"a":2,"nested":{"x":[1,9,3],"z":null},"new":[true]})"),
            "object diff covers set, delete, add and nested array element");
    require(applyEq(R"({"arr":[1,2]})", R"({"arr":[1,2,3]})"), "array resize replaces wholesale and applies exact");
    require(applyEq(R"({"a":1})", R"({"a":"s"})"), "type change applies exact");
    require(applyEq(R"({"a":{"b":{"c":[true,false,null]}}})", R"({"a":{"b":{"c":[true,true,null],"d":2.5}}})"),
            "deep nested diff applies exact");
    require(applyEq(R"({"same":1})", R"({"same":1})"), "identical trees produce an empty exact patch");

    JSON base = parseOrDie(R"({"tempo":120,"mixerChannels":[{"id":1,"effectChainStateHex":"aabb"}]})");
    JSON target = parseOrDie(R"({"tempo":121,"mixerChannels":[{"id":1,"effectChainStateHex":"ccdd"}]})");
    const JSON patch = JournalCodec::diffTrees(base, target);
    require(JournalCodec::patchTouchesPluginState(patch), "plugin state hex change must be detected");
    target = parseOrDie(R"({"tempo":122,"mixerChannels":[{"id":1,"effectChainStateHex":"aabb"}]})");
    require(!JournalCodec::patchTouchesPluginState(JournalCodec::diffTrees(base, target)),
            "a tempo-only change must not trip plugin-state detection");
    std::cout << "[PASS] codec diff/apply exactness + plugin-state detection\n";
}

void testCodecFramesAndReplay() {
    const Aestra::Tests::ScopedTempDirectory dir{"JournalCodec"};
    const std::string journal = (dir.path() / "journal.aesj").string();

    JSON snap1 = parseOrDie(R"({"tempo":120,"v":1})");
    snap1.set("integrity", JSON::object());
    snap1["integrity"].set("algo", JSON("fnv1a64"));
    snap1["integrity"].set("hash", JSON(JournalCodec::canonicalHashHex(snap1)));
    const std::string snap1Text = snap1.toString(0);

    JSON snap2 = parseOrDie(R"({"tempo":121,"v":2})");
    snap2.set("integrity", JSON::object());
    snap2["integrity"].set("algo", JSON("fnv1a64"));
    snap2["integrity"].set("hash", JSON(JournalCodec::canonicalHashHex(snap2)));
    const JSON patch = JournalCodec::diffTrees(snap1, snap2);

    JournalCodec::Frame full;
    full.kind = JournalCodec::kFullFrame;
    full.seq = 7;
    full.baseHash = JournalCodec::canonicalHash(snap1);
    full.wallMs = 1000;
    full.payload = snap1Text;
    require(JournalCodec::appendFrame(journal, full), "append full frame");

    JournalCodec::Frame diff;
    diff.kind = JournalCodec::kDiffFrame;
    diff.seq = 8;
    diff.baseHash = JournalCodec::canonicalHash(snap1);
    diff.wallMs = 2000;
    diff.payload = patch.toString(0);
    require(JournalCodec::appendFrame(journal, diff), "append diff frame");

    bool torn = false;
    auto frames = JournalCodec::readFrames(journal, torn);
    require(!torn && frames.size() == 2, "both frames read back clean");

    std::string out;
    uint64_t upTo = 0;
    require(JournalCodec::replayToSnapshot(journal, out, upTo), "replay succeeds");
    require(upTo == 2000, "replay reports the last applied frame time");
    require(out == snap2.toString(0), "replayed snapshot equals the target tree exactly");

    // Torn tail: truncating the last frame mid-payload replays to the full frame only.
    const auto fullSize = std::filesystem::file_size(journal);
    std::filesystem::resize_file(journal, fullSize - 3);
    frames = JournalCodec::readFrames(journal, torn);
    require(torn && frames.size() == 1, "torn tail stops at the last valid frame");
    require(JournalCodec::replayToSnapshot(journal, out, upTo), "replay survives a torn tail");
    require(out == snap1Text && upTo == 1000, "torn replay yields the base snapshot");

    // Hash-chain break: a diff against the wrong base is not applied.
    JournalCodec::Frame wrongBase = diff;
    wrongBase.seq = 8;
    wrongBase.baseHash = 999;
    wrongBase.wallMs = 3000;
    const std::string journal2 = (dir.path() / "journal2.aesj").string();
    require(JournalCodec::appendFrame(journal2, full), "append full frame (chain break fixture)");
    require(JournalCodec::appendFrame(journal2, wrongBase), "append wrong-base diff");
    require(JournalCodec::replayToSnapshot(journal2, out, upTo), "replay stops at the hash-chain break");
    require(out == snap1Text && upTo == 1000, "hash-chain break yields the base snapshot");

    std::cout << "[PASS] codec frames, torn tail and hash-chain replay\n";
}

std::string stampedJson(int n, const std::string& pluginHex = "") {
    // A large unchanged field keeps real diffs far below the half-size
    // fallback threshold, so frame-kind assertions test the diff path.
    std::string text = "{\"tempo\":120,\"n\":" + std::to_string(n) + ",\"pad\":\"" + std::string(400, 'x') + "\"";
    if (!pluginHex.empty())
        text += ",\"effectChainStateHex\":\"" + pluginHex + "\"";
    text += "}";
    JSON root = JSON::parse(text);
    root.set("integrity", JSON::object());
    root["integrity"].set("algo", JSON("fnv1a64"));
    root["integrity"].set("hash", JSON(JournalCodec::canonicalHashHex(root)));
    return root.toString(0);
}

bool waitForFrames(const std::string& journal, size_t atLeast) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        bool torn = false;
        if (JournalCodec::readFrames(journal, torn).size() >= atLeast)
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

JournalManager::Config managerConfig(const std::string& journal, JournalManager::SerializerFunc serializer) {
    JournalManager::Config cfg;
    cfg.serializer = std::move(serializer);
    cfg.journalPath = journal;
    cfg.tickInterval = std::chrono::milliseconds(100);
    cfg.debounce = std::chrono::milliseconds(10);
    return cfg;
}

void testJournalManagerTicksAndReplays(const std::filesystem::path& dir) {
    std::cout << "[manager] coalesced ticks journal state and replay is exact\n";
    const std::string journal = (dir / "journal.aesj").string();
    std::atomic<int> counter{1};
    JournalManager manager;
    manager.initialize(managerConfig(journal, [&counter](std::string& out) {
        out = stampedJson(counter.load());
        return true;
    }));

    manager.markDirty();
    require(waitForFrames(journal, 1), "first journal frame written within deadline");
    counter.store(2);
    manager.markDirty();
    require(waitForFrames(journal, 2), "second journal frame written within deadline");
    counter.store(3);
    manager.markDirty();
    require(waitForFrames(journal, 3), "third journal frame written within deadline");
    manager.shutdown();

    bool torn = false;
    const auto frames = JournalCodec::readFrames(journal, torn);
    require(!torn && frames.size() >= 3, "journal frames read back clean");
    require(frames[0].kind == JournalCodec::kFullFrame && frames[1].kind == JournalCodec::kDiffFrame,
            "first frame is full, the next is a diff");

    std::string snapshot;
    uint64_t upTo = 0;
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo), "manager journal replays");
    require(snapshot == stampedJson(3), "replayed snapshot is the latest capture");

    manager.clearJournal();
    require(!std::filesystem::exists(journal), "clearJournal deletes the journal");
}

void testJournalManagerPluginStateForcesFullFrame(const std::filesystem::path& dir) {
    std::cout << "[manager] plugin-state edits journal as full frames\n";
    const std::string journal = (dir / "journal-plugin.aesj").string();
    std::atomic<int> stage{0};
    JournalManager manager;
    manager.initialize(managerConfig(journal, [&stage](std::string& out) {
        const int s = stage.load();
        out = stampedJson(1, s == 0 ? "" : (s == 1 ? "aabb" : "ccdd"));
        return true;
    }));

    manager.markDirty();
    require(waitForFrames(journal, 1), "base frame written");
    stage.store(1);
    manager.markDirty();
    require(waitForFrames(journal, 2), "plugin-state frame written");
    stage.store(2);
    manager.markDirty();
    require(waitForFrames(journal, 3), "second plugin-state frame written");
    manager.shutdown();

    bool torn = false;
    const auto frames = JournalCodec::readFrames(journal, torn);
    require(frames.size() >= 3 && frames[1].kind == JournalCodec::kFullFrame &&
                frames[2].kind == JournalCodec::kFullFrame,
            "plugin-state changes fall back to full frames");

    std::string snapshot;
    uint64_t upTo = 0;
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo), "plugin-state journal replays");
    require(snapshot == stampedJson(1, "ccdd"), "replay lands on the latest plugin state");
}

void testJournalManagerOversizeSkips(const std::filesystem::path& dir) {
    std::cout << "[manager] oversize snapshots are not journaled\n";
    const std::string journal = (dir / "journal-big.aesj").string();
    JournalManager manager;
    auto cfg = managerConfig(journal, [](std::string& out) {
        out = stampedJson(1);
        return true;
    });
    cfg.maxProjectBytes = 16;
    manager.initialize(cfg);
    manager.markDirty();
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    manager.shutdown();
    require(!std::filesystem::exists(journal), "oversize snapshot produced no journal file");
}

void testNextSessionIsTheOneRecovered(const std::filesystem::path& dir) {
    std::cout << "[manager] after a crash the newest session comes back, not one left from before (AUD-10)\n";
    const std::string journal = (dir / "journal-sessions.aesj").string();
    // Each session ends without clearJournal(): a quit with Don't Save, or a crash.
    const auto session = [&journal](int first, int last) {
        std::atomic<int> state{first};
        JournalManager manager;
        manager.initialize(managerConfig(journal, [&state](std::string& out) {
            out = stampedJson(state.load());
            return true;
        }));
        for (int n = first; n <= last; ++n) {
            state.store(n);
            manager.markDirty();
            require(waitForFrames(journal, static_cast<size_t>(n - first + 1)), "the session journals each change");
            std::string now;
            uint64_t upTo = 0;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while ((!JournalCodec::replayToSnapshot(journal, now, upTo) || now != stampedJson(n)) &&
                   std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            require(now == stampedJson(n), "what would be recovered is the newest change");
        }
        manager.shutdown();
    };
    session(1, 3);   // yesterday's work, left with Don't Save
    session(11, 12); // today's work, then a crash

    std::string snapshot;
    uint64_t upTo = 0;
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo), "the journal replays");
    require(snapshot == stampedJson(12), "today's last change is recovered");

    // A session with nothing to journal leaves the earlier one alone.
    {
        JournalManager manager;
        manager.initialize(managerConfig(journal, [](std::string&) { return false; }));
        manager.shutdown();
    }
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo) && snapshot == stampedJson(12),
            "opening the song again without a change keeps it");
}

void testTwoSessionsInOneFile(const std::filesystem::path& dir) {
    std::cout << "[codec] a file an older version left with two sessions in it gives back the second (AUD-10)\n";
    const std::string journal = (dir / "journal-two.aesj").string();
    const auto append = [&journal](uint64_t seq, int base, int n) {
        const JSON root = JSON::parse(stampedJson(n));
        JournalCodec::Frame frame;
        frame.seq = seq;
        frame.wallMs = static_cast<uint64_t>(n) * 1000;
        if (base == 0) {
            frame.kind = JournalCodec::kFullFrame;
            frame.baseHash = JournalCodec::canonicalHash(root);
            frame.payload = stampedJson(n);
        } else {
            const JSON from = JSON::parse(stampedJson(base));
            frame.kind = JournalCodec::kDiffFrame;
            frame.baseHash = JournalCodec::canonicalHash(from);
            frame.payload = JournalCodec::diffTrees(from, root).toString(0);
        }
        require(JournalCodec::appendFrame(journal, frame), "append a frame");
    };
    append(1, 0, 1);
    append(2, 1, 2);
    append(1, 0, 11);
    append(2, 11, 12);
    std::string snapshot;
    uint64_t upTo = 0;
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo), "the file replays");
    require(snapshot == stampedJson(12) && upTo == 12000, "up to the second session's last change");

    append(7, 12, 13); // a gap is still where trust ends
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo) && snapshot == stampedJson(12), "a gap still stops replay");
}

#ifndef _WIN32
[[noreturn]] void crashAfterJournal(const std::string& journalPath) {
    std::atomic<int> counter{0};
    JournalManager manager;
    manager.initialize(managerConfig(journalPath, [&counter](std::string& out) {
        out = stampedJson(counter.fetch_add(1) + 1);
        return true;
    }));
    for (int i = 0; i < 5; ++i) {
        manager.markDirty();
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    std::_Exit(7);
}

void testKillNineJournalReplays(const std::filesystem::path& dir) {
    std::cout << "[manager] kill -9 mid-journal replays to the last tick\n";
    const std::string journal = (dir / "journal-crash.aesj").string();
    const std::string exe = selfExePath();
    require(!exe.empty(), "self executable resolved");
    const std::string cmd = "\"" + exe + "\" --crash-after-journal \"" + journal + "\"";
    const int rc = std::system(cmd.c_str());
    require(WIFEXITED(rc) && WEXITSTATUS(rc) == 7, "child died without destructors (kill -9 stand-in)");

    std::string snapshot;
    uint64_t upTo = 0;
    require(JournalCodec::replayToSnapshot(journal, snapshot, upTo), "crashed journal replays");
    const JSON recovered = JSON::parse(snapshot);
    require(recovered.isObject() && recovered.has("n") && recovered["n"].asNumber() >= 2.0,
            "replay reached at least the second captured state");
}
#endif

} // namespace

void testJournalManagerShutdownDoesNotWaitOutAHop(const std::filesystem::path& dir) {
    std::cout << "[manager] shutdown lets a capture waiting on the UI thread give up at once\n";
    // Opening a project re-initializes the journal on the UI thread. A capture
    // waiting on a UI-thread hop used to hold that join until the 10 s hop
    // timeout (Dylan's log, 17 Dec 2026).
    JournalManager manager;
    std::atomic<bool> entered{false};
    manager.initialize(managerConfig((dir / "hop.aesj").string(), [&manager, &entered](std::string& out) {
        entered.store(true, std::memory_order_release);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!manager.isStopRequested() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        out.clear();
        return false;
    }));
    manager.markDirty();
    const auto enterDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!entered.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < enterDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    require(entered.load(std::memory_order_acquire), "the journal worker reaches the serializer");
    const auto started = std::chrono::steady_clock::now();
    manager.shutdown();
    const auto tookMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    require(tookMs < 1000, "journal shutdown returns promptly while a capture waits on a hop");
}

int main(int argc, char** argv) {
#ifndef _WIN32
    if (argc == 3 && std::strcmp(argv[1], "--crash-after-journal") == 0) {
        crashAfterJournal(argv[2]);
    }
#else
    (void)argc;
    (void)argv;
#endif
    const Aestra::Tests::ScopedTempDirectory dir{"JournalManager"};
    testCodecDiffApplyExactness();
    testCodecFramesAndReplay();
    testJournalManagerTicksAndReplays(dir.path());
    testJournalManagerPluginStateForcesFullFrame(dir.path());
    testJournalManagerOversizeSkips(dir.path());
    testTwoSessionsInOneFile(dir.path());
    testNextSessionIsTheOneRecovered(dir.path());
    testJournalManagerShutdownDoesNotWaitOutAHop(dir.path());
#ifndef _WIN32
    testKillNineJournalReplays(dir.path());
#endif
    std::cout << "[PASS] JournalManagerTest\n";
    return 0;
}
