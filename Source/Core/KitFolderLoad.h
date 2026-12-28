// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "FilePicking.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {

/**
 * @brief "Browse a folder" in the Arsenal loads a folder of sounds into a sampler (owner, 16 Dec 2026): every sound in
 * the folder, and in the folders inside it, becomes that unit's sounds, and the first one is loaded and plays at once.
 * The unit's arrows and drawer then walk the whole kit.
 *
 * Pure rules, so the screen only draws them (FD-81): which sounds a kit folder holds and in what order, which unit a
 * browse loads into, and whether that replaces sounds the unit already has (the one case that asks first).
 */
struct KitFolderLoad {
    static constexpr size_t kMaxSounds = 1000;    ///< the same ceiling a sound set has
    static constexpr size_t kMaxEntries = 20000;  ///< files and folders looked at, so choosing your whole drive stays quick
    static constexpr int kMaxDepth = 8;           ///< folders inside folders, at most this deep

    /// Every sound under @p folder, nested folders included, in the order you meet them opening the folder: a folder's own
    /// sounds first (by name, ignoring case), then each folder inside it (by name), the same way down. Hidden files and
    /// folders are skipped, links to folders are not followed, an unreadable folder adds nothing. Capped; never throws.
    static std::vector<std::string> sounds(const std::string& folder) {
        std::vector<std::string> out;
        size_t seen = 0;
        std::error_code ec;
        if (!folder.empty() && std::filesystem::is_directory(folder, ec)) walk(folder, 0, seen, out);
        return out;
    }

    /// A unit as the Arsenal lists it, top to bottom.
    struct Row {
        uint64_t id = 0;  ///< a UnitID, 64 bits
        bool sampler = false;   ///< Sampler or 808: a unit a folder of sounds can load into
        bool hasSound = false;  ///< it already plays a sample
    };

    struct Target {
        enum class Kind { Unit, NewSampler } kind = Kind::NewSampler;
        uint64_t unit = 0;      ///< for Kind::Unit
        bool replaces = false;  ///< loading takes the place of the sounds this unit has: ask first
    };

    /// Where a browse loads: the selected unit when it is a sampler (asking first when it already has sounds); otherwise
    /// the first sampler with no sound yet; otherwise a new sampler. So a second sampler browsing a second folder adds a
    /// kit and never touches the first.
    static Target target(const std::vector<Row>& rows, uint64_t selected) {
        for (const auto& r : rows)
            if (r.id != 0 && r.id == selected && r.sampler) return {Target::Kind::Unit, r.id, r.hasSound};
        for (const auto& r : rows)
            if (r.id != 0 && r.sampler && !r.hasSound) return {Target::Kind::Unit, r.id, false};
        return {};
    }

    /// The picker's words: where the folder goes, and that hearing a sound loads nothing.
    static std::string pickerTitle(const std::string& unitName) {
        return unitName.empty() ? "Load sounds into a new sampler" : "Load sounds into " + unitName;
    }
    static constexpr const char* kLoadFolder = "Load this folder";
    static constexpr const char* kLoadSound = "Load this sound";
    static constexpr const char* kHint = "Click a sound to hear it. Nothing loads until you press Load this folder or Load this sound.";

    /// The question before replacing a unit's sounds.
    struct Question {
        std::string title, message, confirm;
    };
    static Question replaceQuestion(const std::string& unitName, const std::string& picked, bool folder) {
        const std::string what = folder ? "the sounds in \xE2\x80\x9C" + picked + "\xE2\x80\x9D" : "\xE2\x80\x9C" + picked + "\xE2\x80\x9D";
        return {"Replace the sounds in " + unitName + "?",
                unitName + " already has sounds. Loading " + what + " replaces them. Undo brings them back.", "Replace"};
    }

    /// The sounds a sampler row plays: the same file types its arrows step through (ArsenalSoundStrip::isAudioFile).
    static bool isKitSound(const std::filesystem::path& p) {
        const std::string ext = FilePicking::lower(p.extension().string());
        return ext == ".wav" || ext == ".flac" || ext == ".mp3" || ext == ".ogg" || ext == ".aif" || ext == ".aiff";
    }

private:
    static void walk(const std::filesystem::path& dir, int depth, size_t& seen, std::vector<std::string>& out) {
        namespace fs = std::filesystem;
        std::vector<fs::path> files, folders;
        std::error_code ec;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (++seen > kMaxEntries) break;
            const std::string name = it->path().filename().string();
            if (name.empty() || name[0] == '.') continue;
            std::error_code e2;
            if (it->is_symlink(e2)) {
                // A linked sound counts; a linked folder is not walked (it could lead back up the tree).
                if (it->is_regular_file(e2) && isKitSound(it->path())) files.push_back(it->path());
                continue;
            }
            if (it->is_directory(e2)) folders.push_back(it->path());
            else if (it->is_regular_file(e2) && isKitSound(it->path())) files.push_back(it->path());
        }
        const auto byName = [](const fs::path& a, const fs::path& b) {
            const auto na = FilePicking::lower(a.filename().string()), nb = FilePicking::lower(b.filename().string());
            return na != nb ? na < nb : a.filename().string() < b.filename().string();
        };
        std::sort(files.begin(), files.end(), byName);
        std::sort(folders.begin(), folders.end(), byName);
        for (const auto& f : files) {
            if (out.size() >= kMaxSounds) return;
            out.push_back(f.string());
        }
        if (depth >= kMaxDepth) return;
        for (const auto& f : folders) {
            if (out.size() >= kMaxSounds || seen > kMaxEntries) return;
            walk(f, depth + 1, seen, out);
        }
    }
};

} // namespace Aestra
