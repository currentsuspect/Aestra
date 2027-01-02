// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The swap and its way back (tools/updater/UpdateApply.h): the old version moves aside whole, the new one moves in, and
// any step that fails puts things back exactly as they were. Each filesystem operation can be made to fail on demand.

#include "UpdateApply.h"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace AestraUpdater;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "failed: " << what << "\n";
        ++g_failures;
    }
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
void put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

struct World {
    fs::path root;
    Plan plan;
    World() {
        root = fs::temp_directory_path() / ("aestra-updater-test-" + std::to_string(std::rand()) + "-" + std::to_string(reinterpret_cast<uintptr_t>(this)));
        fs::create_directories(root);
        plan.appDir = root / "Aestra";
        plan.stagedDir = root / "Aestra.new";
        plan.backupDir = root / "Aestra.old";
        plan.exeName = "Aestra";
        put(plan.appDir / "Aestra", "OLD program");
        put(plan.appDir / "AestraAssets" / "a.txt", "old asset");
        put(plan.appDir / "my-own-notes.txt", "a file the user added");
        put(plan.stagedDir / "Aestra", "NEW program");
        put(plan.stagedDir / "AestraAssets" / "a.txt", "new asset");
    }
    ~World() {
        std::error_code ec;
        fs::permissions(root, fs::perms::owner_all, fs::perm_options::replace, ec);
        fs::remove_all(root, ec);
    }
    bool oldIsInPlace() const { return slurp(plan.appDir / "Aestra") == "OLD program" && slurp(plan.appDir / "AestraAssets" / "a.txt") == "old asset" && fs::exists(plan.appDir / "my-own-notes.txt"); }
};

Ops fast() {
    Ops ops;
    ops.sleep = [](int) {};
    return ops;
}

} // namespace

int main() {
    // The good case.
    {
        World w;
        const Result r = applyUpdate(w.plan, fast());
        check(r.ok(), "the swap succeeds: " + r.message);
        check(slurp(w.plan.appDir / "Aestra") == "NEW program" && slurp(w.plan.appDir / "AestraAssets" / "a.txt") == "new asset", "the new version is in place");
        check(slurp(w.plan.backupDir / "Aestra") == "OLD program" && fs::exists(w.plan.backupDir / "my-own-notes.txt"), "the old version, and the user's own file, wait in the backup");
        check(!fs::exists(w.plan.stagedDir), "the staging folder was moved in, not copied");
    }
    // The backup of an earlier update does not get in the way.
    {
        World w;
        put(w.plan.backupDir / "stale.txt", "from two updates ago");
        check(applyUpdate(w.plan, fast()).ok() && !fs::exists(w.plan.backupDir / "stale.txt") && slurp(w.plan.backupDir / "Aestra") == "OLD program", "an older backup is replaced by this one");
    }
    // Up to beta.2, Windows put the takes of a never-saved song inside the program folder. The new version brings them back
    // to the path songs name them by, and the old folder can then go without taking them along.
    {
        namespace Audio = Aestra::ReplacedVersionAudio;
        World w;
        const fs::path take = w.plan.appDir / "Recordings" / "track_0_take.wav", bounce = w.plan.appDir / "Renders" / "Kick Bounced.wav";
        put(take, "a take");
        put(bounce, "a bounce");
        put(w.plan.appDir / "Untitled.WAV", "an export");
        check(applyUpdate(w.plan, fast()).ok() && !fs::exists(take), "the update moves the takes aside with the old version");
        check(Audio::bringBack(w.plan.appDir, w.plan.backupDir) && slurp(take) == "a take" && slurp(bounce) == "a bounce", "the new version puts them back where songs look");
        check(fs::exists(w.plan.backupDir / "Recordings" / "track_0_take.wav"), "and the old version still has them, for a rollback");
        check(Audio::bringBack(w.plan.appDir, w.plan.backupDir), "a second start finds nothing left to do");
        fs::remove_all(w.plan.backupDir);
        check(slurp(take) == "a take" && slurp(bounce) == "a bounce" && slurp(w.plan.appDir / "Untitled.WAV") == "an export", "deleting the old version leaves them, and an export beside the program");
        check(Audio::bringBack(w.plan.appDir, w.plan.backupDir), "no old version, nothing to bring back");
    }
    // A rollback after they were brought back.
    {
        World w;
        put(w.plan.appDir / "Recordings" / "take.wav", "a take");
        applyUpdate(w.plan, fast());
        Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir);
        check(rollbackUpdate(w.plan, fast()).ok() && w.oldIsInPlace() && slurp(w.plan.appDir / "Recordings" / "take.wav") == "a take", "a rollback keeps the takes");
    }
    // A backup with the only copy of a take: the next update brings it along instead of deleting it.
    {
        World w;
        put(w.plan.backupDir / "Recordings" / "take.wav", "only copy");
        check(applyUpdate(w.plan, fast()).ok() && slurp(w.plan.backupDir / "Recordings" / "take.wav") == "only copy", "a take in an older backup outlives the next update");
    }
    // Two sounds with one name: neither is replaced, and the folder holding the other one is never deleted.
    {
        World w;
        put(w.plan.backupDir / "Renders" / "Kick.wav", "older sound");
        put(w.plan.appDir / "Renders" / "Kick.wav", "newer");
        check(!Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir) && slurp(w.plan.appDir / "Renders" / "Kick.wav") == "newer", "a sound is never written over");
        check(applyUpdate(w.plan, fast()).ok() && slurp(w.plan.backupDir / "Renders" / "Kick.wav") == "newer", "the update goes ahead");
        check(slurp(w.root / "Aestra.old.kept" / "Renders" / "Kick.wav") == "older sound", "and the older sound is set aside, not deleted");
    }
    // The same length and the same time don't make two sounds the same.
    {
        World w;
        const fs::path older = w.plan.backupDir / "Renders" / "Kick.wav", newer = w.plan.appDir / "Renders" / "Kick.wav";
        put(older, "older");
        put(newer, "newer");
        fs::last_write_time(newer, fs::last_write_time(older));
        check(!Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir), "another sound of the same length and time is not taken for a copy");
        put(newer, "older");
        check(Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir), "a real copy is");
    }
    // A link into the old folder: what comes back is the sound, not a link that breaks when that folder goes.
    {
        World w;
        put(w.plan.backupDir / "Cache" / "take.wav", "a take");
        fs::create_directories(w.plan.backupDir / "Recordings");
        std::error_code ec;
        fs::create_symlink(fs::path("..") / "Cache" / "take.wav", w.plan.backupDir / "Recordings" / "take.wav", ec);
        if (!ec) { // Windows lets only some accounts make links
            check(Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir), "a linked take is brought back");
            fs::remove_all(w.plan.backupDir);
            check(slurp(w.plan.appDir / "Recordings" / "take.wav") == "a take", "and is there without the old folder");
            put(w.plan.backupDir / "Cache" / "b.wav", "b");
            fs::create_directories(w.plan.backupDir / "Renders");
            fs::create_directory_symlink(fs::path("..") / "Cache", w.plan.backupDir / "Renders" / "linked", ec);
            check(ec || !Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir), "a linked folder keeps the old folder");
        }
    }
    // The app's own Recordings is a link into the old folder: a take there would go with it, so the old folder stays.
    {
        World w;
        put(w.plan.backupDir / "Recordings" / "take.wav", "a take");
        std::error_code ec;
        fs::create_directory_symlink(w.plan.backupDir / "Recordings", w.plan.appDir / "Recordings", ec);
        check(ec || !Aestra::ReplacedVersionAudio::bringBack(w.plan.appDir, w.plan.backupDir), "takes aren't kept by a link into the old folder");
    }
    // Nothing changes when the new copy is not a program.
    {
        World w;
        fs::remove(w.plan.stagedDir / "Aestra");
        const Result r = applyUpdate(w.plan, fast());
        check(r.outcome == Outcome::StagedInvalid && w.oldIsInPlace() && fs::exists(w.plan.stagedDir), "a staged copy without the program changes nothing");
    }
    // The install location cannot be written.
    {
        World w;
        bool changed = false;
        std::error_code ec;
        fs::permissions(w.root, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace, ec);
        {
            std::ofstream probe(w.root / "probe");
            changed = !probe; // the permission change took (it does not when run as root)
        }
        if (changed) {
            const Result r = applyUpdate(w.plan, fast());
            check(r.outcome == Outcome::NotWritable, "a read-only install location is refused (no elevation tried)");
            fs::permissions(w.root, fs::perms::owner_all, fs::perm_options::replace, ec);
            check(w.oldIsInPlace(), "and nothing changed");
        }
    }
    // The old copy is busy for a while, then free: retried.
    {
        World w;
        int failures = 3, calls = 0;
        Ops ops = fast();
        const auto real = ops.rename;
        ops.rename = [&](const fs::path& from, const fs::path& to) {
            ++calls;
            if (from == w.plan.appDir && failures-- > 0) return false; // "in use"
            return real(from, to);
        };
        check(applyUpdate(w.plan, ops).ok() && calls >= 5, "a busy folder is retried until it is free");
    }
    // The old copy never frees up: nothing changed.
    {
        World w;
        Ops ops = fast();
        ops.renameAttempts = 4;
        const auto real = ops.rename;
        ops.rename = [&](const fs::path& from, const fs::path& to) { return from == w.plan.appDir ? false : real(from, to); };
        const Result r = applyUpdate(w.plan, ops);
        check(r.outcome == Outcome::BackupFailed && w.oldIsInPlace() && fs::exists(w.plan.stagedDir / "Aestra"), "a folder that stays busy changes nothing");
    }
    // The new copy cannot be moved in: the old one comes back exactly.
    {
        World w;
        Ops ops = fast();
        ops.renameAttempts = 3;
        const auto real = ops.rename;
        ops.rename = [&](const fs::path& from, const fs::path& to) { return from == w.plan.stagedDir ? false : real(from, to); };
        const Result r = applyUpdate(w.plan, ops);
        check(r.outcome == Outcome::InstallFailed, "a failed install says so");
        check(w.oldIsInPlace() && !fs::exists(w.plan.backupDir), "the old version is back exactly as it was");
        check(fs::exists(w.plan.stagedDir / "Aestra"), "and the staged copy is still there to try again");
    }
    // The worst case: the old copy cannot come back either. Nothing is deleted; the backup holds it.
    {
        World w;
        Ops ops = fast();
        ops.renameAttempts = 2;
        const auto real = ops.rename;
        ops.rename = [&](const fs::path& from, const fs::path& to) { return (from == w.plan.stagedDir || from == w.plan.backupDir) ? false : real(from, to); };
        const Result r = applyUpdate(w.plan, ops);
        check(r.outcome == Outcome::RollbackFailed && r.message.find(w.plan.backupDir.string()) != std::string::npos, "the worst case says where the old version is");
        check(slurp(w.plan.backupDir / "Aestra") == "OLD program", "and it is intact there");
    }
    // Going back after a finished swap.
    {
        World w;
        check(applyUpdate(w.plan, fast()).ok(), "(setup) swapped");
        const Result r = rollbackUpdate(w.plan, fast());
        check(r.ok() && w.oldIsInPlace(), "rollback restores the old version exactly");
        check(!fs::exists(w.plan.backupDir) && !fs::exists(w.plan.appDir.string() + ".failed"), "and leaves no litter");
    }
    {
        World w;
        check(rollbackUpdate(w.plan, fast()).outcome == Outcome::RollbackFailed && w.oldIsInPlace(), "rollback with no backup does nothing and says so");
    }
    // Waiting for the app to close.
    {
        check(waitForExit(2147483000L, 200), "a process that is not running counts as closed");
#ifndef _WIN32
        check(!waitForExit(static_cast<long>(getpid()), 150), "a process that is still running is waited for, then reported as running");
#endif
    }
    // The note the app reads next time.
    {
        World w;
        writeResultFile(w.root / "u" / "last.json", "0.8.1", "0.8.2", "/home/u/.local/share/aestra-app/Aestra", false, true, "said \"no\"\nnewline");
        const std::string text = slurp(w.root / "u" / "last.json");
        check(text.find("\"ok\":false") != std::string::npos && text.find("\"rolledBack\":true") != std::string::npos && text.find("\\\"no\\\"\\nnewline") != std::string::npos, "the result file is valid and escaped");
        check(text.find("\"appDir\":\"/home/u/.local/share/aestra-app/Aestra\"") != std::string::npos, "the result file names the folder it updated");
        writeResultFile(w.root / "u" / "odd.json", "0.8.1", "0.8.2", std::string("/home/u/odd\x01" "dir/Aestra"), true, false, "updated");
        check(slurp(w.root / "u" / "odd.json").find("odd\\u0001dir") != std::string::npos, "a control byte in the folder is kept as \\u0001, not replaced");
    }

    if (g_failures == 0) std::cout << "updater apply: all checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
