// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign finding QA-010 (Dec 2026): the crash-recovery journal stops for the whole document when its
// folder does not exist yet. In the app this is every fresh profile (the untitled-session folder is made later
// by the first autosave) and every Save As (a new per-project autosave folder): the log reads
// "[Journal] could not append to ...; journaling stopped for this document" about two seconds after launch.
//
// Expected: a journal whose folder is missing still records the session (the folder is created, or the
// append is retried once it exists). Actual on develop: no journal file is ever written for that document.

#include "Core/JournalManager.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>
#include <thread>

using namespace Aestra::Audio;
namespace fs = std::filesystem;

int main() {
    std::random_device rd;
    const fs::path root = fs::temp_directory_path() / "Aestra_tests" / ("QaJournal_" + std::to_string(rd()));
    const fs::path journal = root / "autosaves" / "untitled-session-0" / "journal.aesj"; // folder not created
    std::error_code ec;
    fs::create_directories(root, ec);

    std::atomic<int> version{0};
    JournalManager manager;
    JournalManager::Config config;
    config.journalPath = journal.string();
    config.tickInterval = std::chrono::milliseconds(50);
    config.debounce = std::chrono::milliseconds(10);
    config.enabled = true;
    config.serializer = [&version](std::string& out) {
        out = "{\"version\":4,\"tempo\":" + std::to_string(120 + version.load()) + ",\"tracks\":[]}";
        return true;
    };
    manager.initialize(std::move(config));

    // First edit while the folder is still missing (as in the app's first seconds).
    version = 1;
    manager.markDirty();
    manager.flushNow();
    std::this_thread::sleep_for(std::chrono::milliseconds(400));

    // The autosave then creates the folder; later edits must still be journaled.
    fs::create_directories(journal.parent_path(), ec);
    version = 2;
    manager.markDirty();
    manager.flushNow();
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    manager.shutdown();

    const bool written = fs::exists(journal, ec) && fs::file_size(journal, ec) > 0;
    std::cout << (written ? "  ok   " : "  FAIL ") << "journal written for a document whose folder was missing at first ("
              << journal.string() << ")\n";
    fs::remove_all(root, ec);
    return written ? 0 : 1;
}
