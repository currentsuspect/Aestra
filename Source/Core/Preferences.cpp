// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Preferences.h"
#include "AestraFile.h"
#include "AestraPlatform.h"
#include "AestraLog.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace Aestra {

namespace {
int checkedPreferenceInt(const JSON& value, const char* name) {
    const double number = value.asNumber();
    const double truncated = std::trunc(number);
    if (!std::isfinite(number) || truncated < std::numeric_limits<int>::lowest() ||
        truncated > std::numeric_limits<int>::max()) {
        throw std::out_of_range(std::string("Preference ") + name + " is outside the supported integer range");
    }
    return static_cast<int>(number);
}

bool writeTextAtomically(const std::string& path, const std::string& contents, const std::string& label) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path target(path);
    fs::path tmp = target;
    tmp += ".tmp";

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            Log::warning("[Preferences] Failed to open " + label + " temp file");
            return false;
        }
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        if (!Aestra::syncOfstream(out, tmp.string())) {
            Log::warning("[Preferences] Failed to sync " + label + " temp file");
            out.close();
            fs::remove(tmp, ec);
            return false;
        }
    }

#ifdef _WIN32
    if (fs::exists(target, ec)) {
        fs::remove(target, ec);
    }
    ec.clear();
#endif
    fs::rename(tmp, target, ec);
    if (ec) {
        Log::warning("[Preferences] Failed to replace " + label + " file: " + ec.message());
        fs::remove(tmp, ec);
        return false;
    }

#ifndef _WIN32
    if (!Aestra::fsyncParentDirectory(target.string())) {
        Log::warning("[Preferences] Failed to sync " + label + " directory");
        return false;
    }
#endif
    return true;
}
} // namespace

// =============================================================================
// Singleton
// =============================================================================
Preferences& Preferences::instance() {
    static Preferences instance;
    return instance;
}

// =============================================================================
// Path Helpers
// =============================================================================
std::string Preferences::getPreferencesPath() {
    IPlatformUtils* utils = Platform::getUtils();
    if (!utils) {
        return (std::filesystem::current_path() / "preferences.json").string();
    }
    std::string appDataDir = utils->getAppDataPath("Aestra");
    std::error_code ec;
    std::filesystem::create_directories(appDataDir, ec);
    return (std::filesystem::path(appDataDir) / "preferences.json").string();
}

std::string Preferences::getRecentFilesPath() {
    IPlatformUtils* utils = Platform::getUtils();
    if (!utils) {
        return (std::filesystem::current_path() / "recent_files.json").string();
    }
    std::string appDataDir = utils->getAppDataPath("Aestra");
    std::error_code ec;
    std::filesystem::create_directories(appDataDir, ec);
    return (std::filesystem::path(appDataDir) / "recent_files.json").string();
}

// =============================================================================
// Load/Save
// =============================================================================
void Preferences::load() {
    std::string prefPath = getPreferencesPath();
    std::string recentPath = getRecentFilesPath();
    
    // Create defaults if files don't exist
    if (!std::filesystem::exists(prefPath)) {
        Log::info("[Preferences] No preferences file found, creating defaults");
        createDefaults();
        skin = "tactile"; // a new copy starts in Neo-tactile; an updated one has a file, and keeps Classic until it picks (owner, 2 Jan 2027)
        save();
        return;
    }
    
    // Load preferences
    std::ifstream prefFile(prefPath);
    if (prefFile) {
        std::string jsonStr((std::istreambuf_iterator<char>(prefFile)),
                            std::istreambuf_iterator<char>());
        if (!loadFromJson(jsonStr)) {
            Log::warning("[Preferences] Failed to parse preferences, using defaults");
            createDefaults();
        } else {
            Log::info("[Preferences] Loaded from: " + prefPath);
        }
    } else {
        Log::warning("[Preferences] Could not open preferences file, using defaults");
        createDefaults();
    }
    
    // Load recent files separately
    std::ifstream recentFile(recentPath);
    if (recentFile) {
        std::string jsonStr((std::istreambuf_iterator<char>(recentFile)),
                            std::istreambuf_iterator<char>());
        try {
            JSON json = JSON::parse(jsonStr);
            if (json.has("recentFiles") && json["recentFiles"].isArray()) {
                recentFiles.clear();
                for (size_t i = 0; i < json["recentFiles"].size(); ++i) {
                    const JSON& item = json["recentFiles"][i];
                    if (item.isString()) {
                        recentFiles.push_back(item.asString());
                    }
                }
            }
        } catch (const std::exception& e) {
            Log::warning("[Preferences] Failed to parse recent files: " + std::string(e.what()));
        }
    }
}

void Preferences::save() {
    std::string prefPath = getPreferencesPath();
    std::string recentPath = getRecentFilesPath();
    
    // Save preferences atomically
    std::string jsonStr = toJson().toString(2);
    bool savedPreferences = writeTextAtomically(prefPath, jsonStr, "preferences");
    
    // Save recent files separately
    JSON recentJson = JSON::object();
    JSON filesArray = JSON::array();
    for (const auto& path : recentFiles) {
        filesArray.push(JSON(path));
    }
    recentJson.set("recentFiles", filesArray);
    
    std::string recentJsonStr = recentJson.toString(2);
    bool savedRecent = writeTextAtomically(recentPath, recentJsonStr, "recent files");

    if (!savedPreferences || !savedRecent) {
        return;
    }
    
    Log::info("[Preferences] Saved to: " + prefPath);
}

void Preferences::addRecentFile(const std::string& path) {
    if (path.empty()) return;
    
    // Remove if already exists
    auto it = std::find(recentFiles.begin(), recentFiles.end(), path);
    if (it != recentFiles.end()) {
        recentFiles.erase(it);
    }
    
    // Add to front
    recentFiles.insert(recentFiles.begin(), path);
    
    // Trim to max
    if (recentFiles.size() > MAX_RECENT_FILES) {
        recentFiles.resize(MAX_RECENT_FILES);
    }
}

void Preferences::clearRecentFiles() {
    recentFiles.clear();
}

// =============================================================================
// Private Helpers
// =============================================================================
void Preferences::createDefaults() {
    audioDeviceId = "default";
    sampleRate = 48000;
    bufferSize = 512;
    exclusiveMode = false;
    showGrid = true;
    snapToGrid = true;
    gridSize = 0.25f;
    theme = "monolith-dark";
    skin = "classic";
    timelineTool = "select";
    autoSaveEnabled = true;
    autoSaveIntervalSeconds = 30;
    journalLocation = "appdata";
    confirmArsenalPaste = true;
    firstRun = {};
    museTaste.clear();
    recentFiles.clear();
}

bool Preferences::loadFromJson(const std::string& jsonStr) {
    try {
        bool consumedAllInput = false;
        JSON json = JSON::parseStrict(jsonStr, consumedAllInput);
        if (!consumedAllInput || !json.isObject()) {
            return false;
        }
        fromJson(json);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

JSON Preferences::toJson() const {
    JSON root = JSON::object();
    
    // Audio
    JSON audio = JSON::object();
    audio.set("deviceId", JSON(audioDeviceId));
    audio.set("sampleRate", JSON(static_cast<double>(sampleRate)));
    audio.set("bufferSize", JSON(static_cast<double>(bufferSize)));
    audio.set("exclusiveMode", JSON(exclusiveMode));
    root.set("audio", audio);
    
    // UI
    JSON ui = JSON::object();
    ui.set("theme", JSON(theme));
    ui.set("skin", JSON(skin));
    ui.set("trackHeaderWidth", JSON(static_cast<double>(trackHeaderWidth)));
    ui.set("timelineTool", JSON(timelineTool));
    ui.set("showGrid", JSON(showGrid));
    ui.set("snapToGrid", JSON(snapToGrid));
    ui.set("gridSize", JSON(static_cast<double>(gridSize)));
    root.set("ui", ui);
    
    // Auto-save
    JSON autoSave = JSON::object();
    autoSave.set("enabled", JSON(autoSaveEnabled));
    autoSave.set("intervalSeconds", JSON(static_cast<double>(autoSaveIntervalSeconds)));
    autoSave.set("journalLocation", JSON(journalLocation));
    root.set("autoSave", autoSave);

    JSON questions = JSON::object();
    questions.set("arsenalPaste", JSON(confirmArsenalPaste));
    root.set("questions", questions);

    if (!museTaste.empty()) root.set("museTaste", JSON(museTaste));
    if (firstRun.asked()) {
        JSON first = JSON::object();
        first.set("version", JSON(static_cast<double>(firstRun.version)));
        first.set("completedAt", JSON(firstRun.completedAt));
        first.set("skipped", JSON(firstRun.skipped));
        first.set("experience", JSON(firstRun.experience));
        first.set("makeFirst", JSON(firstRun.makeFirst));
        root.set("firstRun", first);
    }
    
    return root;
}

void Preferences::fromJson(const JSON& json) {
    // Audio
    if (json.has("audio") && json["audio"].isObject()) {
        const JSON& audio = json["audio"];
        if (audio.has("deviceId") && audio["deviceId"].isString()) {
            audioDeviceId = audio["deviceId"].asString();
        }
        if (audio.has("sampleRate") && audio["sampleRate"].isNumber()) {
            sampleRate = checkedPreferenceInt(audio["sampleRate"], "audio.sampleRate");
        }
        if (audio.has("bufferSize") && audio["bufferSize"].isNumber()) {
            bufferSize = checkedPreferenceInt(audio["bufferSize"], "audio.bufferSize");
        }
        if (audio.has("exclusiveMode") && audio["exclusiveMode"].isBool()) {
            exclusiveMode = audio["exclusiveMode"].asBool();
        }
    }
    
    // UI
    if (json.has("ui") && json["ui"].isObject()) {
        const JSON& ui = json["ui"];
        if (ui.has("skin") && ui["skin"].isString()) {
            skin = ui["skin"].asString();
        }
        if (ui.has("trackHeaderWidth") && ui["trackHeaderWidth"].isNumber()) {
            trackHeaderWidth = static_cast<float>(ui["trackHeaderWidth"].asNumber());
        }
        if (ui.has("theme") && ui["theme"].isString()) {
            theme = ui["theme"].asString();
        }
        if (ui.has("timelineTool") && ui["timelineTool"].isString())
            timelineTool = ui["timelineTool"].asString() == "draw" ? "draw" : "select";
        if (ui.has("showGrid") && ui["showGrid"].isBool()) {
            showGrid = ui["showGrid"].asBool();
        }
        if (ui.has("snapToGrid") && ui["snapToGrid"].isBool()) {
            snapToGrid = ui["snapToGrid"].asBool();
        }
        if (ui.has("gridSize") && ui["gridSize"].isNumber()) {
            gridSize = static_cast<float>(ui["gridSize"].asNumber());
        }
    }
    
    // Auto-save
    if (json.has("autoSave") && json["autoSave"].isObject()) {
        const JSON& autoSave = json["autoSave"];
        if (autoSave.has("enabled") && autoSave["enabled"].isBool()) {
            autoSaveEnabled = autoSave["enabled"].asBool();
        }
        if (autoSave.has("intervalSeconds") && autoSave["intervalSeconds"].isNumber()) {
            autoSaveIntervalSeconds = checkedPreferenceInt(autoSave["intervalSeconds"], "autoSave.intervalSeconds");
        }
        if (autoSave.has("journalLocation") && autoSave["journalLocation"].isString()) {
            const std::string& loc = autoSave["journalLocation"].asString();
            journalLocation = (loc == "project") ? "project" : "appdata";
        }
    }
    if (json.has("questions") && json["questions"].isObject()) {
        const JSON& questions = json["questions"];
        if (questions.has("arsenalPaste") && questions["arsenalPaste"].isBool())
            confirmArsenalPaste = questions["arsenalPaste"].asBool();
    }
    if (json.has("museTaste") && json["museTaste"].isString()) museTaste = json["museTaste"].asString();
    if (json.has("firstRun") && json["firstRun"].isObject()) {
        const JSON& first = json["firstRun"];
        const auto text = [&first](const char* key, std::string& into) {
            if (first.has(key) && first[key].isString()) into = first[key].asString();
        };
        if (first.has("version") && first["version"].isNumber())
            firstRun.version = checkedPreferenceInt(first["version"], "firstRun.version");
        if (first.has("skipped") && first["skipped"].isBool()) firstRun.skipped = first["skipped"].asBool();
        text("completedAt", firstRun.completedAt);
        text("experience", firstRun.experience);
        text("makeFirst", firstRun.makeFirst);
    }
}

} // namespace Aestra
