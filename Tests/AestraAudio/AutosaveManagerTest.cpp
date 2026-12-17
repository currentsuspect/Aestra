// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "Core/AutosaveManager.h"

#include "../../Source/Core/ProjectDocumentState.h"
#include "../Support/TestTempDirectory.h"
#include "AestraLog.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

namespace {

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    using namespace Aestra::Audio;

    const Aestra::Tests::ScopedTempDirectory tempDirScope{"AutosaveManager"};
    const auto& tempDir = tempDirScope.path();
    const auto autosavePath = tempDir / "override.autosave.aes";

    std::cout << "[INFO] TempDir: " << tempDir.string() << "\n";

    // --- Test 1: Autosave with path override ---
    {
        AutosaveManager manager;
        int serializeCount = 0;

        AutosaveManager::Config config;
        config.enabled = true;
        config.autosaveInterval = std::chrono::seconds(1);
        config.minDirtyDelay = std::chrono::seconds(0);
        config.autosavePathOverride = autosavePath.string();
        config.serializer = [&](std::string& outData) -> bool {
            outData = "test autosave data";
            ++serializeCount;
            return true;
        };

        manager.initialize((tempDir / "some_project.aes").string(), std::move(config));
        require(manager.getAutosavePath() == autosavePath.string(), "autosavePathOverride should be respected");

        manager.markDirty();
        std::this_thread::sleep_for(std::chrono::seconds(2));
        manager.shutdown();

        require(std::filesystem::exists(autosavePath), "Autosave file should exist after background save");
        std::ifstream in(autosavePath, std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(contents == "test autosave data", "Autosave contents mismatch");
        std::cout << "[INFO] Autosave with override passed.\n";
    }

    // --- Test 2: markClean suppresses a due autosave ---
    // Driven synchronously via autosaveIfDue() rather than sleeping against the
    // background thread: the previous version raced markClean() vs. the 1s autosave
    // timer, which flaked under ThreadSanitizer's 5-15x slowdown (issue #437). Here
    // there is no timing dependency at all. A dedicated path keeps Test 1's file
    // untouched.
    {
        const auto suppressPath = tempDir / "suppress.autosave.aes";
        AutosaveManager manager;
        int serializeCount = 0;

        AutosaveManager::Config config;
        config.enabled = false; // no background thread; we drive the gate explicitly
        config.autosaveInterval = std::chrono::seconds(1);
        config.minDirtyDelay = std::chrono::seconds(0);
        config.autosavePathOverride = suppressPath.string();
        config.serializer = [&](std::string& outData) -> bool {
            outData = "updated data";
            ++serializeCount;
            return true;
        };

        manager.initialize((tempDir / "project2.aes").string(), std::move(config));

        // markClean() after markDirty() must clear the pending-change state so a
        // due autosave is suppressed.
        manager.markDirty();
        manager.markClean();
        require(!manager.autosaveIfDue(), "markClean should have suppressed autosave");
        require(serializeCount == 0, "suppressed autosave must not serialize");
        require(!std::filesystem::exists(suppressPath), "suppressed autosave must not write a file");

        // Sanity: with changes genuinely pending, the same gate does autosave —
        // proving the suppression above was due to markClean(), not a dead path.
        manager.markDirty();
        require(manager.autosaveIfDue(), "a dirty project should autosave when due");
        require(serializeCount == 1, "exactly one serialize after the due autosave");
        std::ifstream in(suppressPath, std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(contents == "updated data", "due autosave should write serialized data");

        manager.shutdown();
        std::cout << "[INFO] markClean suppression passed.\n";
    }

    // --- Test 3: forceAutosave writes immediately ---
    // forceAutosave() runs performAutosave() synchronously on the calling thread and
    // does not depend on the background worker, so we leave the worker disabled here.
    // Running it would only spin up a thread whose sole activity during this test is a
    // startup-banner log; its heap allocation races this thread's rotateBackups() free
    // under TSan (different mutexes → no happens-before) even though the production
    // write+rotate path is itself serialized by m_commitMutex (issue #564).
    {
        AutosaveManager manager;

        AutosaveManager::Config config;
        config.enabled = false;
        config.autosaveInterval = std::chrono::seconds(60);
        config.minDirtyDelay = std::chrono::seconds(5);
        config.autosavePathOverride = autosavePath.string();
        config.serializer = [&](std::string& outData) -> bool {
            outData = "forced data";
            return true;
        };

        manager.initialize((tempDir / "project3.aes").string(), std::move(config));
        bool ok = manager.forceAutosave();
        require(ok, "forceAutosave should succeed");
        manager.shutdown();

        std::ifstream in(autosavePath, std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(contents == "forced data", "forceAutosave should write immediately");
        std::cout << "[INFO] forceAutosave passed.\n";
    }

    // --- Test 4: Backup rotation ---
    // Driven synchronously through forceAutosave() (see Test 3): the background worker
    // is left disabled so its startup-banner log cannot race these rotateBackups() frees
    // under TSan (issue #564). Rotation itself is fully exercised on the calling thread.
    {
        AutosaveManager manager;

        AutosaveManager::Config config;
        config.enabled = false;
        config.autosaveInterval = std::chrono::seconds(60);
        config.minDirtyDelay = std::chrono::seconds(0);
        config.maxBackupFiles = 2;
        config.autosavePathOverride = autosavePath.string();
        config.serializer = [&](std::string& outData) -> bool {
            outData = "rotation data";
            return true;
        };

        manager.initialize((tempDir / "project4.aes").string(), std::move(config));
        manager.forceAutosave();
        manager.forceAutosave();
        manager.forceAutosave();
        manager.shutdown();

        auto backupDir = tempDir / "override.autosave.autosave";
        int backupCount = 0;
        if (std::filesystem::exists(backupDir)) {
            for (const auto& entry : std::filesystem::directory_iterator(backupDir)) {
                if (entry.is_regular_file() && entry.path().extension() == ".aes") {
                    ++backupCount;
                }
            }
        }
        require(backupCount <= 2, "Backup rotation should limit to maxBackupFiles");
        const auto recoveryBackups = AutosaveManager::listBackupsForAutosavePath(autosavePath.string());
        require(!recoveryBackups.empty(), "rotated backups must be discoverable from the explicit autosave path");
        require(static_cast<int>(recoveryBackups.size()) == backupCount,
                "recovery backup discovery should match the files retained by rotation");
        std::cout << "[INFO] Backup rotation passed (" << backupCount << " backups).\n";
    }

    // --- Test 5: a change made during the save must not be lost ---
    // The autosave path claims the dirty flag before the (slow) serialize. If a
    // markDirty() lands mid-save, the project must stay dirty so the next cycle
    // catches it — rather than being cleared by an unconditional markClean().
    {
        const auto concurrentPath = tempDir / "concurrent.autosave.aes";
        AutosaveManager manager;
        bool markedDuringSave = false;

        AutosaveManager::Config config;
        config.enabled = false; // drive synchronously; no background thread
        config.minDirtyDelay = std::chrono::seconds(0);
        config.autosavePathOverride = concurrentPath.string();
        config.serializer = [&](std::string& outData) -> bool {
            outData = "concurrent data";
            // Simulate a user edit arriving while the save is in flight.
            if (!markedDuringSave) {
                markedDuringSave = true;
                manager.markDirty();
            }
            return true;
        };

        manager.initialize((tempDir / "project5.aes").string(), std::move(config));
        manager.markDirty();
        require(manager.autosaveIfDue(), "autosave should run for a dirty project");
        require(markedDuringSave, "serializer should have observed the save in progress");
        require(manager.isDirty(), "a change made during the save must keep the project dirty");
        manager.shutdown();
        std::cout << "[INFO] concurrent-dirty preservation passed.\n";
    }

    // --- Test 6: mutable model capture stays on its owner thread ---
    // Aestra's ProjectSerializer traverses TrackManager and related mutable
    // models. The autosave worker may write the captured string, but it must
    // never invoke that traversal concurrently with active edits.
    {
        const auto ownerCapturePath = tempDir / "owner-capture.autosave.aes";
        const auto ownerThread = std::this_thread::get_id();
        std::thread::id serializerThread;
        std::thread::id commitThread;
        std::mutex commitMutex;
        std::condition_variable commitCv;
        bool committed = false;
        bool markedDuringCapture = false;

        AutosaveManager manager;
        AutosaveManager::Config config;
        config.enabled = true;
        config.autosaveInterval = std::chrono::seconds(60);
        config.minDirtyDelay = std::chrono::seconds(0);
        config.autosavePathOverride = ownerCapturePath.string();
        config.captureSnapshotOnCallingThread = true;
        config.serializer = [&](std::string& outData) -> bool {
            serializerThread = std::this_thread::get_id();
            outData = "immutable owner-thread snapshot";
            markedDuringCapture = true;
            manager.markDirty();
            return true;
        };
        config.onAutosaveCommitted = [&](const std::string&) {
            {
                std::lock_guard<std::mutex> lock(commitMutex);
                commitThread = std::this_thread::get_id();
                committed = true;
            }
            commitCv.notify_one();
        };

        manager.initialize((tempDir / "project6.aes").string(), std::move(config));
        manager.markDirty();
        require(manager.captureSnapshotIfDue(), "owner thread should capture a due autosave snapshot");
        require(serializerThread == ownerThread, "serializer must run on the model-owner thread");
        require(markedDuringCapture && manager.isDirty(), "an edit during snapshot capture must remain pending");

        {
            std::unique_lock<std::mutex> lock(commitMutex);
            require(commitCv.wait_for(lock, std::chrono::seconds(5), [&] { return committed; }),
                    "background autosave commit timed out");
        }
        manager.shutdown();

        require(commitThread != ownerThread, "immutable snapshot file commit should run on the worker thread");
        std::ifstream in(ownerCapturePath, std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(contents == "immutable owner-thread snapshot", "owner-thread snapshot contents mismatch");
        std::cout << "[INFO] owner-thread snapshot capture passed.\n";
    }

    // --- Test: per-project autosave identity (#1349) ---
    {
        const std::string root = (tempDir / "autosaves").string();
        const std::string a1 = Aestra::ProjectDocumentState::autosavePathForProject(root, "/music/angel-dust.aes");
        const std::string a2 = Aestra::ProjectDocumentState::autosavePathForProject(root, "/music/angel-dust.aes");
        const std::string b = Aestra::ProjectDocumentState::autosavePathForProject(root, "/music/other.aes");
        require(a1 == a2, "per-project autosave path must be stable across calls");
        require(a1 != b, "different projects must not share an autosave path");
        require(a1.size() > 13 && a1.compare(a1.size() - 13, 13, "/autosave.aes") == 0,
                "per-project path ends in /autosave.aes");
        require(Aestra::ProjectDocumentState::autosavePathForProject(root + "/", "/music/angel-dust.aes") == a1,
                "a trailing slash on the root must not change the path");
        const std::string spaced =
            Aestra::ProjectDocumentState::autosavePathForProject(root, "/music/my song (final).aes");
        require(spaced.find(' ') == std::string::npos, "project stem is sanitized for path use");

        const std::string u1 = Aestra::ProjectDocumentState::autosavePathForUntitled(root, "tok123", 0);
        const std::string u2 = Aestra::ProjectDocumentState::autosavePathForUntitled(root, "tok123", 1);
        const std::string u3 = Aestra::ProjectDocumentState::autosavePathForUntitled(root, "tok999", 0);
        require(u1 != u2 && u1 != u3 && u1 != a1, "untitled identities are distinct per index and session");
        std::cout << "[INFO] per-project autosave identity passed.\n";
    }

    // --- Test: autosave file enumeration (#1349) ---
    {
        const auto root = tempDir / "autosave-root";
        const auto older = root / "oldproj" / "autosave.aes";
        const auto newer = root / "newproj" / "autosave.aes";
        std::filesystem::create_directories(older.parent_path());
        std::filesystem::create_directories(newer.parent_path());
        std::filesystem::create_directories(root / "nofile");
        { std::ofstream(older) << "x"; }
        { std::ofstream(newer) << "y"; }
        { std::ofstream(root / "newproj" / "other.aes") << "z"; }
        const auto now = std::filesystem::file_time_type::clock::now();
        std::error_code ec;
        std::filesystem::last_write_time(older, now - std::chrono::hours(2), ec);
        require(!ec, "setting older autosave mtime failed");
        std::filesystem::last_write_time(newer, now - std::chrono::hours(1), ec);
        require(!ec, "setting newer autosave mtime failed");

        const auto listed = AutosaveManager::listAutosaveFiles(root.string());
        require(listed.size() == 2, "only subdir autosave.aes files are listed");
        require(listed.size() == 2 && listed[0] == newer.string() && listed[1] == older.string(),
                "autosave files are listed newest first");
        require(AutosaveManager::listAutosaveFiles((tempDir / "does-not-exist").string()).empty(),
                "a missing root lists nothing");
        std::cout << "[INFO] autosave file enumeration passed.\n";
    }

    // --- Test: replacing the manager on project open must not stall the UI (Dylan's log, 17 Dec 2026) ---
    // Opening a project re-initializes autosave on the UI thread. The old worker
    // was asleep in the 5 s debounce, so the join cost every open ~5 s; and a
    // serializer waiting on a UI-thread hop could only end by timing out.
    {
        AutosaveManager manager;
        AutosaveManager::Config config;
        config.enabled = true;
        config.autosaveInterval = std::chrono::seconds(1);
        config.minDirtyDelay = std::chrono::seconds(5);
        config.autosavePathOverride = (tempDir / "debounce.autosave.aes").string();
        config.serializer = [](std::string& outData) -> bool {
            outData = "debounce data";
            return true;
        };
        manager.initialize((tempDir / "debounce.aes").string(), std::move(config));
        manager.markDirty();
        std::this_thread::sleep_for(std::chrono::milliseconds(300)); // worker is now inside the debounce
        const auto started = std::chrono::steady_clock::now();
        manager.shutdown();
        const auto tookMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started).count();
        require(tookMs < 1000, "shutdown during the debounce wait must return promptly, not after the debounce");
        std::cout << "[INFO] shutdown during debounce took " << tookMs << " ms.\n";
    }
    {
        AutosaveManager manager;
        std::atomic<bool> entered{false};
        AutosaveManager::Config config;
        config.enabled = true;
        config.autosaveInterval = std::chrono::seconds(1);
        config.minDirtyDelay = std::chrono::seconds(0);
        config.autosavePathOverride = (tempDir / "hop.autosave.aes").string();
        config.serializer = [&manager, &entered](std::string& outData) -> bool {
            // Stand-in for a capture that waits on a UI-thread hop: it can only
            // finish early by seeing that its manager is being stopped.
            entered.store(true, std::memory_order_release);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (!manager.isStopRequested() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            outData = "hop data";
            return false;
        };
        manager.initialize((tempDir / "hop.aes").string(), std::move(config));
        manager.markDirty();
        const auto enterDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!entered.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < enterDeadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        require(entered.load(std::memory_order_acquire), "the autosave worker must reach the serializer");
        const auto started = std::chrono::steady_clock::now();
        manager.shutdown();
        const auto tookMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started).count();
        require(tookMs < 1000, "a serializer must be able to see the stop request and give up");
        std::cout << "[INFO] shutdown during a blocked serializer took " << tookMs << " ms.\n";
    }

    std::cout << "[PASS] AutosaveManagerTest\n";
    return 0;
}
