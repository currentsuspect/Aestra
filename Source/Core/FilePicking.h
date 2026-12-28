// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "PathText.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {

/**
 * @brief What Aestra's own file picker shows and what it hands back (owner, 16 Dec 2026: opening a MIDI file or a
 * sound should not send you out of Aestra). One rule set for every place that used to open the system picker:
 * importing MIDI, a reference for Audition, relinking missing audio, a folder of sounds for the Arsenal, a folder
 * for the browser's Places.
 *
 * Pure filesystem reads and decisions, so the tests drive the real rules against a temporary folder. The picker
 * sheet only draws this. Audition's Files page lists through it too (one source of truth for "what is audio").
 */
namespace FilePicking {

/// What a picker is for: a sound, a MIDI file, a folder, or an Aestra project.
enum class Kind { Audio, Midi, Folder, Project };

struct Entry {
    std::string name;   ///< UTF-8, as shown
    std::string path;   ///< the app's string form of fsPath (PathText::nativeOrUtf8)
    bool folder = false;
    uint64_t bytes = 0;
    std::filesystem::path fsPath; ///< the entry itself, never round-tripped through a string
};

struct Place {
    std::string name;
    std::string path;
};

inline std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline bool isAudio(const std::filesystem::path& p) {
    static const char* kExt[] = {".wav", ".flac", ".mp3", ".ogg", ".oga", ".opus", ".aif", ".aiff", ".aifc", ".m4a", ".aac"};
    const std::string ext = lower(PathText::utf8(p.extension()));
    return std::any_of(std::begin(kExt), std::end(kExt), [&](const char* e) { return ext == e; });
}

inline bool isMidi(const std::filesystem::path& p) {
    const std::string ext = lower(PathText::utf8(p.extension()));
    return ext == ".mid" || ext == ".midi";
}

inline bool isProject(const std::filesystem::path& p) {
    const std::string ext = lower(PathText::utf8(p.extension()));
    return ext == ".aes" || ext == ".aestra" || ext == ".madproj";
}

/// A file the picker offers for @p kind. A folder picker offers no files: you choose among folders.
inline bool offers(Kind kind, const std::filesystem::path& p) {
    switch (kind) {
    case Kind::Audio: return isAudio(p);
    case Kind::Midi: return isMidi(p);
    case Kind::Folder: return false;
    case Kind::Project: return isProject(p);
    }
    return false;
}

/// Folders first, then the files @p kind offers, each in name order (case-insensitive). Hidden entries and every
/// other file are left out; an unreadable folder lists as empty. Never throws.
inline std::vector<Entry> list(const std::string& dir, Kind kind) {
    namespace fs = std::filesystem;
    std::vector<Entry> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = PathText::utf8(it->path().filename());
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        if (it->is_directory(e2)) out.push_back({name, PathText::nativeOrUtf8(it->path()), true, 0, it->path()});
        else if (it->is_regular_file(e2) && offers(kind, it->path())) out.push_back({name, PathText::nativeOrUtf8(it->path()), false, static_cast<uint64_t>(it->file_size(e2)), it->path()});
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        if (a.folder != b.folder) return a.folder;
        return lower(a.name) < lower(b.name);
    });
    return out;
}

/// The rows whose name holds every word of @p query, case-insensitively. An empty query keeps everything.
inline std::vector<Entry> filter(const std::vector<Entry>& rows, const std::string& query) {
    std::vector<std::string> words;
    std::string word;
    for (char c : lower(query)) {
        if (c == ' ') { if (!word.empty()) words.push_back(word), word.clear(); }
        else word.push_back(c);
    }
    if (!word.empty()) words.push_back(word);
    if (words.empty()) return rows;
    std::vector<Entry> out;
    for (const auto& row : rows) {
        const std::string name = lower(row.name);
        if (std::all_of(words.begin(), words.end(), [&](const std::string& w) { return name.find(w) != std::string::npos; }))
            out.push_back(row);
    }
    return out;
}

/// The folders worth jumping to, the ones that exist, each once: the project's own, the Aestra folder, then the
/// usual places for music. @p extra (the browser's own Places) come after them.
inline std::vector<Place> places(const std::string& projectDir, const std::string& home, const std::string& aestraRoot = {},
                                 const std::vector<Place>& extra = {}) {
    namespace fs = std::filesystem;
    std::vector<Place> out;
    const auto add = [&](const std::string& name, const fs::path& p) {
        std::error_code ec;
        if (!p.empty() && fs::is_directory(p, ec) && std::none_of(out.begin(), out.end(), [&](const Place& e) { return e.path == PathText::nativeOrUtf8(p); })) out.push_back({name, PathText::nativeOrUtf8(p)});
    };
    if (!projectDir.empty()) add("Project", projectDir);
    if (!aestraRoot.empty()) add("Aestra", aestraRoot);
    if (!home.empty()) {
        add("Music", fs::path(home) / "Music");
        add("Downloads", fs::path(home) / "Downloads");
        add("Documents", fs::path(home) / "Documents");
        add("Desktop", fs::path(home) / "Desktop");
        add("Home", home);
    }
    for (const auto& p : extra) add(p.name, p.path);
    return out;
}

/// What pressing the main button (or Enter) does with the row you are on.
struct Activation {
    enum class Action { None, Enter, Pick } action = Action::None;
    std::string path;  ///< the folder to go into, or the path to hand back
};

/// Enter on a folder goes into it, except that a folder picker with nothing chosen picks the folder you are in.
/// Enter on a file picks it. A file picker with nothing chosen does nothing: there is no file to hand back.
/// @p withSounds: a folder picker that also lists sounds (the Arsenal's "Browse a folder"); Enter on a sound picks it.
inline Activation activate(Kind kind, const Entry* selected, const std::string& currentDir, bool withSounds = false) {
    if (selected && selected->folder) return {Activation::Action::Enter, selected->path};
    if (selected && !selected->folder && (kind != Kind::Folder || withSounds)) return {Activation::Action::Pick, selected->path};
    if (kind == Kind::Folder && !currentDir.empty()) return {Activation::Action::Pick, currentDir};
    return {};
}

/// What a picker lists: a folder picker that also offers sounds lists the way a sound picker does (folders, then sounds).
inline Kind listKind(Kind kind, bool withSounds) { return kind == Kind::Folder && withSounds ? Kind::Audio : kind; }

/// A row that is a sound you can hear in this picker.
inline bool isSoundRow(Kind kind, bool withSounds, const Entry& e) { return !e.folder && listKind(kind, withSounds) == Kind::Audio; }

/// What a click on a row does (owner, 16 Dec 2026: "every time you click, it starts again"). A click on a sound, single
/// or double, plays it again from the start and never picks it: only the picker's buttons (or Enter) do. A double
/// click on a folder goes into it, and on any other file picks it, as before.
struct Click {
    bool play = false;      ///< play the row's sound from its start
    bool activate = false;  ///< what Enter does on the row
};
inline Click click(Kind kind, bool withSounds, bool saving, const Entry& e, bool doubleClick) {
    if (!saving && isSoundRow(kind, withSounds, e)) return {true, false};
    return {false, doubleClick};
}

/// The main button's choice for a folder picker: the folder you chose in the list, or else the one you are in.
/// Kept apart from activate() so "Use this folder" picks a chosen subfolder instead of going into it.
inline std::string folderToUse(const Entry* selected, const std::string& currentDir) {
    if (selected && selected->folder) return selected->path;
    return currentDir;
}

/// Where a picker opens: the folder it was asked to start in, else the last folder a picker of this kind was in,
/// else the first place. Only folders that still exist count.
inline std::string startFolder(const std::string& requested, const std::string& last, const std::vector<Place>& placeList) {
    std::error_code ec;
    if (!requested.empty() && std::filesystem::is_directory(requested, ec)) return requested;
    if (!last.empty() && std::filesystem::is_directory(last, ec)) return last;
    return placeList.empty() ? std::string() : placeList.front().path;
}

/// "MIDI files", "Sounds", "Folders": what the list is showing, for the empty line ("No MIDI files here").
inline const char* kindNoun(Kind kind) {
    switch (kind) {
    case Kind::Audio: return "sounds";
    case Kind::Midi: return "MIDI files";
    case Kind::Folder: return "folders";
    case Kind::Project: return "projects";
    }
    return "files";
}

/// Saving: a name Windows keeps for a device (CON, PRN, AUX, NUL, COM1-9, LPT1-9, any case), with or without an
/// extension after it ("nul.aes"). Refused on every system, so a project saved here still opens on Windows.
inline bool reservedName(const std::string& name) {
    std::string stem = lower(name.substr(0, name.find('.')));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return true;
    return stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) && stem[3] >= '1' &&
           stem[3] <= '9';
}

/// Saving: whether a name already ends in ".@p ext" or another ending that kind of file keeps (any case): a project
/// may be ".aestra" or ".madproj" too, a MIDI file ".midi" (PR #1604 review: saving over "song.aestra" wrote
/// "song.aestra.aes" beside it). A name that is only the ending counts, so ".aes" is not doubled.
inline bool endsInSaveExtension(const std::string& name, const std::string& ext) {
    const std::string e = lower(ext);
    std::vector<std::string> endings{e};
    if (e == "aes") { endings.push_back("aestra"); endings.push_back("madproj"); }
    if (e == "mid") endings.push_back("midi");
    const std::string n = lower(name);
    for (const auto& ending : endings) {
        const std::string suffix = "." + ending;
        if (n.size() >= suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) return true;
    }
    return false;
}

/// Saving: the file a name typed in @p dir saves to, with ".@p ext" added when the name doesn't already end in it or
/// another ending that kind keeps (any case). Empty when the name can't be a file name here: blank, "." or "..", holding a folder separator or a
/// character Windows refuses, or a name Windows keeps for a device, so the sheet can say so before anything is written.
inline std::string saveTarget(const std::string& dir, std::string name, const std::string& ext) {
    const auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    name.erase(name.begin(), std::find_if(name.begin(), name.end(), notSpace));
    name.erase(std::find_if(name.rbegin(), name.rend(), notSpace).base(), name.end());
    if (dir.empty() || name.empty() || name == "." || name == "..") return {};
    if (name.find_first_of("/\\<>:\"|?*") != std::string::npos) return {};
    for (unsigned char c : name)
        if (c < 32) return {};
    if (reservedName(name)) return {};
    if (!ext.empty() && !endsInSaveExtension(name, ext)) name += "." + lower(ext);
    return PathText::nativeOrUtf8(std::filesystem::path(dir) / name);
}

/// Saving: what the name field shows for an existing file or a suggested path, without ".@p ext" ("Song.aes" -> "Song").
inline std::string saveName(const std::string& fileOrPath, const std::string& ext) {
    std::string name = PathText::nativeOrUtf8(std::filesystem::path(fileOrPath).filename());
    const std::string suffix = ext.empty() ? std::string() : "." + lower(ext);
    if (!suffix.empty() && name.size() > suffix.size() && lower(name.substr(name.size() - suffix.size())) == suffix)
        name.resize(name.size() - suffix.size());
    return name;
}

/// Exporting MIDI: the file a chosen path is written to. A path whose file name ends in ".mid" or ".midi" (any case)
/// is written as given, also when the name is only that ending; a path with no ending gets ".mid"; any other ending
/// is kept. Matches saveTarget, so the file the sheet checks before replacing is exactly the file written.
inline std::string withMidiExtension(const std::string& path) {
    if (path.empty()) return path;
    const std::filesystem::path p(path);
    const std::string name = lower(PathText::utf8(p.filename()));
    const auto endsWith = [&name](const std::string& tail) {
        return name.size() >= tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0;
    };
    if (endsWith(".mid") || endsWith(".midi") || !p.extension().empty()) return path;
    return path + ".mid";
}

} // namespace FilePicking
} // namespace Aestra
