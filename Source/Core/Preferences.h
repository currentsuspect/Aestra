// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraJSON.h"
#include "FirstRun.h"
#include <string>
#include <vector>
#include <filesystem>

namespace Aestra {

// =============================================================================
// User Preferences - Persisted across sessions
// =============================================================================
class Preferences {
public:
    static Preferences& instance();
    
    // WHICH OF THESE ACTUALLY GOVERN ANYTHING
    //
    // A persisted field that nothing reads is worse than a missing one: it makes
    // a setting look configurable, and any code written against it validates,
    // persists, reports success and changes nothing. Each field below says which
    // it is. Keep this accurate — the audit that produced it is in
    // docs/technical/settings_view_state_map.md (B4).

    // --- Audio settings: NOT WIRED, and now a DUPLICATE ----------------------
    // Nothing reads these. audio_settings.conf is the persisted authority — one
    // parser, AudioSettingsStore — and AudioDeviceManager is the runtime one.
    //
    // Device, sample rate and buffer size DO survive a restart as of #649; they
    // are applied at startup from that file, before any settings UI exists. So
    // these fields are not an unimplemented feature waiting to be wired: they
    // are a second, dead copy of settings that already work elsewhere, and the
    // two have already drifted (this said bufferSize 512 while the live config
    // said 256).
    //
    // Do not wire them. Removing them is tracked in #652; until then, anything
    // written against these would silently override a working setting.
    std::string audioDeviceId = "default";
    int sampleRate = 48000;
    int bufferSize = 512;
    bool exclusiveMode = false;

    // --- UI settings ----------------------------------------------------------
    // showGrid / snapToGrid / gridSize: NOT WIRED. Shadowed by TrackManagerUI's
    // own m_snapEnabled / m_snapSetting, which are the live authority. Snap
    // choice does not survive a restart.
    bool showGrid = true;
    bool snapToGrid = true;
    float gridSize = 0.25f;  // beats
    // theme: LIVE. Written by AppearanceSettingsPage::applyChanges, read at
    // startup by AestraWindowManager. The live authority is NUIThemeManager, so
    // anything changing the theme must write both.
    std::string skin = "classic"; ///< how things are shaped: "classic", "tactile" or "flat" (NUISkin.h); apart from the colours. Classic here is for a file from before skins; load() starts a new copy in Tactile
    float trackHeaderWidth = 0.0f; ///< the new look's track headers, as last dragged; 0 is the narrow one (AestraApp, AestraWindowManager)
    std::string theme = "monolith-dark"; ///< a new copy starts in Monolith (owner, 29 Dec 2026); a saved "Aestra-dark" stays Ink

    // timelineTool: LIVE. The tool the timeline starts with: "select" or "draw" (Settings > General).
    std::string timelineTool = "select";

    // --- Auto-save: LIVE ------------------------------------------------------
    // Both are read at startup by AestraApp and applied to AutosaveManager.
    //
    // load() stores whatever the file says, unvalidated. The clamp to
    // [10, 3600] happens in AestraApp::resolveAutosaveInterval(), which is the
    // single place the interval is resolved for both autosave initialisation
    // and reinitialisation, and which writes the corrected value back. So an
    // out-of-range value can exist in memory between load() and that call.
    bool autoSaveEnabled = true;
    int autoSaveIntervalSeconds = 30;

    // State journal location (SPEC-033): "appdata" (default, beside the
    // per-project autosave) or "project" (opt-in, <project>.history/).
    std::string journalLocation = "appdata";

    // --- Questions: LIVE ------------------------------------------------------
    // Ask before Arsenal paste replaces a unit's pads. "Don't ask me again" in that question turns it off;
    // Settings > General turns it back on.
    bool confirmArsenalPaste = true;

    // What someone told Muse the first time Aestra opened, and what it set (SPEC-021). LIVE: read at startup, by
    // FirstRunSetup.cpp.
    FirstRunAnswers firstRun;

    // What Muse has learned from the ideas that were kept and passed over (Muse::IdeaTaste::toText). LIVE: read and
    // written by FirstRunSetup.cpp; saved with the rest at shutdown.
    std::string museTaste;

    // --- Recent files ----------------------------------------------------------
    // Filled by AestraApp::rememberRecentProject (a project opened, or saved as the
    // document) and listed by File > Open Recent (ProjectLifecycle.cpp).
    std::vector<std::string> recentFiles;
    static constexpr size_t MAX_RECENT_FILES = 10;
    
    // Load/save
    void load();
    void save();
    void addRecentFile(const std::string& path);
    void clearRecentFiles();
    
    // Path helpers
    static std::string getPreferencesPath();
    static std::string getRecentFilesPath();
    
private:
    Preferences() = default;
    ~Preferences() = default;
    Preferences(const Preferences&) = delete;
    Preferences& operator=(const Preferences&) = delete;
    
    void createDefaults();
    bool loadFromJson(const std::string& jsonStr);
    JSON toJson() const;
    void fromJson(const JSON& json);
};

} // namespace Aestra
