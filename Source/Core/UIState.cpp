// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIState.h"
#include "AestraFile.h"
#include "AestraLog.h"
#include "AestraPlatform.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

namespace Aestra {

// =============================================================================
// Path Helper
// =============================================================================
std::string UIState::getUIStatePath() {
    IPlatformUtils* utils = Platform::getUtils();
    if (!utils) {
        return (std::filesystem::current_path() / "ui_state.json").string();
    }
    std::string appDataDir = utils->getAppDataPath("Aestra");
    std::error_code ec;
    std::filesystem::create_directories(appDataDir, ec);
    return (std::filesystem::path(appDataDir) / "ui_state.json").string();
}

// =============================================================================
// Load/Save
// =============================================================================
void UIState::load() {
    std::string path = getUIStatePath();
    
    if (!std::filesystem::exists(path)) {
        Log::info("[UIState] No UI state file found, using defaults");
        return;
    }
    
    std::ifstream file(path);
    if (!file) {
        Log::warning("[UIState] Could not open UI state file");
        return;
    }
    
    std::string jsonStr((std::istreambuf_iterator<char>(file)),
                        std::istreambuf_iterator<char>());
    
    try {
        JSON json = JSON::parse(jsonStr);
        fromJson(json);
        Log::info("[UIState] Loaded from: " + path);
    } catch (const std::exception& e) {
        Log::warning("[UIState] Failed to parse UI state file: " + std::string(e.what()));
    }
}

void UIState::save() {
    std::string path = getUIStatePath();
    std::string jsonStr = toJson().toString(2);
    
    std::error_code ec;
    std::filesystem::path tmpPath = path + ".tmp";
    
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            Log::warning("[UIState] Failed to write UI state file");
            return;
        }
        out.write(jsonStr.data(), static_cast<std::streamsize>(jsonStr.size()));
        if (!Aestra::syncOfstream(out, tmpPath.string())) {
            Log::warning("[UIState] Failed to sync UI state file");
            out.close();
            std::filesystem::remove(tmpPath, ec);
            return;
        }
    }
    
    // Replace existing file
#ifdef _WIN32
    if (std::filesystem::exists(path, ec)) {
        std::filesystem::remove(path, ec);
    }
#endif
    ec.clear();
    std::filesystem::rename(tmpPath, path, ec);
    if (ec) {
        Log::warning("[UIState] Failed to replace UI state file: " + ec.message());
        std::filesystem::remove(tmpPath, ec);
        return;
    }

#ifndef _WIN32
    if (!Aestra::fsyncParentDirectory(path)) {
        Log::warning("[UIState] Failed to sync UI state directory");
        return;
    }
#endif
    
    Log::info("[UIState] Saved to: " + path);
}

// =============================================================================
// Private Helpers
// =============================================================================
JSON UIState::toJson() const {
    JSON root = JSON::object();
    
    // Window
    JSON window = JSON::object();
    window.set("x", JSON(static_cast<double>(windowX)));
    window.set("y", JSON(static_cast<double>(windowY)));
    window.set("width", JSON(static_cast<double>(windowWidth)));
    window.set("height", JSON(static_cast<double>(windowHeight)));
    window.set("maximized", JSON(maximized));
    root.set("window", window);
    
    // Panels
    JSON panels = JSON::object();
    panels.set("browserWidth", JSON(static_cast<double>(browserWidth)));
    panels.set("mixerHeight", JSON(static_cast<double>(mixerHeight)));
    panels.set("browserVisible", JSON(browserVisible));
    panels.set("mixerVisible", JSON(mixerVisible));
    root.set("panels", panels);
    
    // File browser
    JSON fileBrowser = JSON::object();
    JSON expanded = JSON::array();
    for (const auto& folder : expandedFolders) {
        expanded.push(JSON(folder));
    }
    fileBrowser.set("expandedFolders", expanded);
    fileBrowser.set("lastPath", JSON(lastBrowsedPath));
    root.set("fileBrowser", fileBrowser);
    
    // Track view
    JSON trackView = JSON::object();
    trackView.set("horizontalZoom", JSON(static_cast<double>(horizontalZoom)));
    trackView.set("verticalZoom", JSON(static_cast<double>(verticalZoom)));
    trackView.set("scrollX", JSON(static_cast<double>(scrollPositionX)));
    trackView.set("scrollY", JSON(static_cast<double>(scrollPositionY)));
    root.set("trackView", trackView);
    
    return root;
}

void UIState::fromJson(const JSON& json) {
    // A saved float applies only when finite and inside float range; anything else (a 1e1000 in a
    // hand-edited or damaged file) keeps the field's existing default instead of an infinite zoom/width.
    const auto checkedFloat = [](const JSON& obj, const char* key, float fallback) {
        if (!obj.has(key) || !obj[key].isNumber()) return fallback;
        const double v = obj[key].asNumber();
        if (!std::isfinite(v) || v > static_cast<double>(std::numeric_limits<float>::max()) ||
            v < static_cast<double>(std::numeric_limits<float>::lowest())) {
            return fallback;
        }
        return static_cast<float>(v);
    };

    // Window
    if (json.has("window") && json["window"].isObject()) {
        const JSON& window = json["window"];
        // Keep the default unless the saved value is a finite, in-range integer: asInt()'s 0 fallback is
        // right for a coordinate but would replace the 1280x720 window size with a zero-sized window.
        const auto checkedInt = [&window](const char* key, int fallback) {
            if (!window.has(key) || !window[key].isNumber()) return fallback;
            const double v = window[key].asNumber();
            if (!std::isfinite(v) || v > static_cast<double>(std::numeric_limits<int>::max()) ||
                v < static_cast<double>(std::numeric_limits<int>::lowest())) {
                return fallback;
            }
            return static_cast<int>(v);
        };
        windowX = checkedInt("x", windowX);
        windowY = checkedInt("y", windowY);
        windowWidth = checkedInt("width", windowWidth);
        windowHeight = checkedInt("height", windowHeight);
        if (window.has("maximized") && window["maximized"].isBool()) {
            maximized = window["maximized"].asBool();
        }
    }
    
    // Panels
    if (json.has("panels") && json["panels"].isObject()) {
        const JSON& panels = json["panels"];
        browserWidth = checkedFloat(panels, "browserWidth", browserWidth);
        mixerHeight = checkedFloat(panels, "mixerHeight", mixerHeight);
        if (panels.has("browserVisible") && panels["browserVisible"].isBool()) {
            browserVisible = panels["browserVisible"].asBool();
        }
        if (panels.has("mixerVisible") && panels["mixerVisible"].isBool()) {
            mixerVisible = panels["mixerVisible"].asBool();
        }
    }
    
    // File browser
    if (json.has("fileBrowser") && json["fileBrowser"].isObject()) {
        const JSON& fileBrowser = json["fileBrowser"];
        if (fileBrowser.has("expandedFolders") && fileBrowser["expandedFolders"].isArray()) {
            expandedFolders.clear();
            for (size_t i = 0; i < fileBrowser["expandedFolders"].size(); ++i) {
                const JSON& item = fileBrowser["expandedFolders"][i];
                if (item.isString()) {
                    expandedFolders.insert(item.asString());
                }
            }
        }
        if (fileBrowser.has("lastPath") && fileBrowser["lastPath"].isString()) {
            lastBrowsedPath = fileBrowser["lastPath"].asString();
        }
    }
    
    // Track view
    if (json.has("trackView") && json["trackView"].isObject()) {
        const JSON& trackView = json["trackView"];
        horizontalZoom = checkedFloat(trackView, "horizontalZoom", horizontalZoom);
        verticalZoom = checkedFloat(trackView, "verticalZoom", verticalZoom);
        scrollPositionX = checkedFloat(trackView, "scrollX", scrollPositionX);
        scrollPositionY = checkedFloat(trackView, "scrollY", scrollPositionY);
    }
}

} // namespace Aestra
