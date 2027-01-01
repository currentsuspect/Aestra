// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraCore/include/AestraJSON.h"
#include "AudioPiecesJson.h" // clip-editor pieces (FD-107), kept out of the size-pinned .cpp
#include "Plugin/PluginHost.h"
#include "ProjectMigrations.h"
#include "ProjectVersion.h"
#include "TrackHeightsJson.h"
#include "TrackManager.h"

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {
class DecodedProjectAssets; // IO/ProjectAssetDecode.h
}

enum class LoadIssueSeverity {
    Warning,
    Error
};

struct LoadIssue {
    LoadIssueSeverity severity;
    std::string category;
    std::string message;
    uint64_t objectId{0};
    std::string referenceId;
    std::string context;
};

struct ProjectLoadReport {
    std::vector<LoadIssue> issues;
    bool hasErrors() const {
        for (const auto& i : issues) {
            if (i.severity == LoadIssueSeverity::Error) return true;
        }
        return false;
    }
    bool hasWarnings() const {
        for (const auto& i : issues) {
            if (i.severity == LoadIssueSeverity::Warning) return true;
        }
        return false;
    }
};

}

class ProjectSerializer {
public:
    static constexpr int PROJECT_VERSION_CURRENT = ::Aestra::ProjectVersion::kCurrent; // see ProjectVersion.h
    static constexpr int PROJECT_VERSION_MIN_SUPPORTED = ::Aestra::ProjectVersion::kMinSupported;

    struct PanelState {
        std::string title;
        double x{0.0};
        double y{0.0};
        double width{0.0};
        double height{0.0};
        double expandedHeight{0.0};
        bool minimized{false};
        bool maximized{false};
        bool userPositioned{false};
    };

    struct UIState {
        bool settingsDialogVisible{false};
        std::string settingsDialogActivePage;
        std::vector<PanelState> panels;

        // Phase-3 workspace state. All three are OPTIONAL in project files:
        // files saved before they existed load with the historical defaults
        // (Timeline workspace, overlays closed) — see the loader's has() guards.
        // `viewFocus` matches WorkspaceFocusModel::workspaceFocusName
        // ("arsenal|timeline|audition|routingMap"); empty means the loader
        // keeps the default Timeline focus. The piano roll is a contextual
        // editor, not a workspace: its remembered-open flag is `pianoRollOpen`,
        // and the legacy "pianoRoll" focus value (phase-3 builds) is rejected
        // by the loader and degrades to Timeline.
        std::string viewFocus;
        bool pianoRollOpen{false};
        bool sequencerOpen{false};
        // Timeline track heights (TrackHeightsJson.h): the shared height (0 = not saved) and the resized rows.
        float trackHeight{0.0f};
        std::vector<std::pair<std::string, float>> trackHeights;
        Aestra::TimelineLoopState loop; ///< each project keeps its own; a file without one loops the whole song
    };

    /**
     * @brief Content-integrity verdict for a loaded project file (#263).
     *
     * Corruption detection, NOT tamper-proofing: the checksum is keyless, so
     * anyone can recompute it. It exists to catch disk corruption, truncated
     * writes, and accidental edits — never to authenticate a file.
     * - Unchecked: file predates the integrity field (or unknown algo) — no warning.
     * - Verified:  stored checksum matches the recomputed one.
     * - Mismatch:  content changed since save; load proceeds non-destructively
     *              with a loud warning (structural corruption still hard-fails
     *              through the existing validators).
     */
    enum class LoadIntegrity { Unchecked, Verified, Mismatch };

    /**
     * @brief A plugin referenced by the project that could not be instantiated (#647).
     *
     * Deliberately NOT folded into `missingAssets`, which carries filesystem
     * paths for samples. A plugin id is not a path, cannot be relinked by
     * browsing for a file, and its slot state is retained in the project rather
     * than dropped — so giving both the same collection would make the API lie
     * about what a caller can do with the entry.
     */
    struct MissingPlugin {
        std::string pluginId; ///< The id as stored in the project file.
        std::string location; ///< Human-readable owner: mixer channel or lane name.
    };

    struct LoadResult {
        bool ok{false};
        double tempo{120.0};
        double playhead{0.0};
        int sourceSchemaVersion{0};
        int resultingSchemaVersion{0};
        /// Combined verdict: migration functions AND loader-side interpretation.
        /// See Aestra::combineMigrationOutcome.
        Aestra::MigrationOutcome migrationOutcome{Aestra::MigrationOutcome::None};

        /// Pre-v3 audio patterns the loader had to split into one pattern per
        /// destination channel. Non-zero means patterns exist in memory that are
        /// not in the file, which is why such a load reports `Transformed`.
        size_t legacyAudioPatternsSplit{0};

        /// Audio clips whose persisted source offset was negative. Source
        /// material before time zero cannot be reconstructed, so load clamps
        /// these offsets to zero, reports a warning, and requires a resave.
        size_t negativeAudioClipOffsetsCorrected{0};

        /// A newer Aestra saved this file: it may hold what this one would drop, so Save must not replace it.
        bool savedByNewer{false};
        /// Not opened, because it says this Aestra is too old for it. Any other failure is the file's.
        bool needsNewer{false};

        std::string errorMessage;
        std::vector<std::string> missingAssets;
        /// Stored paths of audio files that are there but are not the files the project was saved with: another
        /// size, or other content at their start or end (SampleFingerprint.h says exactly what is checked), or they
        /// could not be read to tell. Their clips play whatever the file holds now (#264). A file in missingAssets is
        /// not listed here too. Older projects, saved without fingerprints, report nothing until they are saved again.
        std::vector<std::string> changedAssets;
        std::vector<MissingPlugin> missingPlugins;

        /// Plugins that WERE installed but rejected their own saved state. The
        /// slot is left EMPTY rather than run on defaults -- defaults would sound
        /// plausible, so the user would not notice, and the next save would
        /// overwrite their settings -- and the rejected blob is preserved
        /// verbatim, so nothing is lost. Distinct from missingPlugins, which
        /// means "not installed" at all. Neither loses data, but the diagnosis
        /// and the fix are different, which is why they cannot share a list
        /// (#1014).
        std::vector<MissingPlugin> unreadablePluginState;

        /// Arsenal units that play nothing: an instrument that is not installed, or one that refused its settings (AUD-09).
        void noteSilentUnits(const Aestra::Audio::UnitManager& units) {
            for (const auto& [pluginId, unit] : units.instrumentsNotRestored()) missingPlugins.push_back({pluginId, unit});
            for (const auto& [pluginId, unit] : units.instrumentsThatRefusedTheirState())
                unreadablePluginState.push_back({pluginId, unit});
        }

        LoadIntegrity integrity{LoadIntegrity::Unchecked};

        std::optional<UIState> ui;
        std::unique_ptr<::Aestra::ProjectLoadReport> report;

        bool schemaVersionAdvanced() const noexcept {
            return sourceSchemaVersion > 0 && resultingSchemaVersion > sourceSchemaVersion;
        }

        /// True only when an actual transformation occurred. A schema version
        /// bump alone must never make this true — see schemaVersionAdvanced().
        bool requiresSaveAfterLoad() const noexcept {
            return migrationOutcome == Aestra::MigrationOutcome::Transformed;
        }
    };

    struct SerializeResult {
        bool ok{false};
        std::string contents;
        /// A plugin's state could not be captured during serialize (its record carries the
        /// last-good blob). Save keeps today's behaviour; the FD-104 snapshot render treats
        /// this as snapshot failure and renders in-app instead.
        bool pluginStateCaptureFailed{false};
        std::vector<std::string> pluginsNotRead; ///< of those, the running ones by name (PluginSaveNotice.h)

        /// Takes in what a chain or the Arsenal reports about the save it just made.
        template <typename Source> void noteCapture(const Source& source, bool failed) {
            pluginStateCaptureFailed |= failed;
            pluginsNotRead.insert(pluginsNotRead.end(), source.pluginsNotRead().begin(), source.pluginsNotRead().end());
        }
    };

    struct CandidateLoadResult {
        LoadResult result;
        std::string loadedPath;
    };

    struct HistoryEntry {
        std::string path;
        std::string label;
        uint64_t sizeBytes{0};
        std::chrono::system_clock::time_point timestamp{};
    };

    static bool save(const std::string& path,
                     const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager,
                     double tempo,
                     double playheadSeconds,
                     const UIState* uiState = nullptr,
                     std::vector<std::string>* pluginsNotRead = nullptr); ///< added to: plugins saved with older settings

    /// Write the content checksum into a project's JSON: the last thing done to it before it is written.
    static void stampIntegrity(Aestra::JSON& root);

    // Serialize project state into a JSON string (used for async autosave).
    // indentSpaces=0 produces compact output (faster + smaller).
    static SerializeResult serialize(const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager, double tempo,
                                     double playheadSeconds, int indentSpaces = 2, const UIState* uiState = nullptr,
                                     const Aestra::Audio::PluginStateCaptureFn* capturer = nullptr);

    static std::vector<Aestra::Audio::PluginInstancePtr>
    collectPluginStateTargets(const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager);

    using MainThreadPoster = std::function<bool(std::function<void()>)>;

    // (tempo, playheadSeconds) sampled on the model thread at serialize time.
    // When set, it overrides the tempo/playheadSeconds arguments for the
    // final snapshot so the values cannot go stale across the async hops.
    using TempoPlayheadSampler = std::function<std::pair<double, double>()>;

    // Polled while waiting on a main-thread hop; true means stop waiting now.
    using AbandonCheck = std::function<bool()>;

    static SerializeResult
    serializeWithAsyncPluginCapture(const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager, double tempo,
                                    double playheadSeconds, int indentSpaces = 2, const UIState* uiState = nullptr,
                                    const MainThreadPoster& postToMain = {},
                                    std::chrono::seconds hopTimeout = std::chrono::seconds(10),
                                    const TempoPlayheadSampler& tempoPlayheadSampler = {},
                                    const AbandonCheck& shouldAbandon = {});

    // Wait for a hop to the main thread, giving up early once shouldAbandon()
    // says the caller is shutting down. The caller's owner may be shutting down
    // on that very main thread, so the hop can never run; waiting out the full
    // timeout there froze every project open for ~10 s (Dylan's log, 17 Dec 2026).
    template <typename T>
    static bool waitForHop(std::future<T>& future, std::chrono::seconds timeout, const AbandonCheck& shouldAbandon) {
        if (!shouldAbandon)
            return future.wait_for(timeout) == std::future_status::ready;
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (future.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready) {
            if (shouldAbandon() || std::chrono::steady_clock::now() >= deadline)
                return false;
        }
        return true;
    }

    // Write file using a temp file + replace to reduce corruption risk.
    static bool writeAtomically(const std::string& path, const std::string& contents);

    static bool verifyWrittenProject(const std::string& path);
    static std::vector<std::string> listOrphanedRollbacks(const std::string& projectPath);

    // SPEC-033: replay an append-only state journal to a snapshot JSON string.
    // Stops at the first invalid frame (torn tail / CRC / hash-chain break);
    // on success outRecoveredUpToMs is the last applied frame's wall time.
    static bool replayJournalFile(const std::string& journalPath, std::string& outSnapshotJson,
                                  uint64_t& outRecoveredUpToMs);

    static LoadResult load(const std::string& path,
                           const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager);

    // Load with explicit asset base path (used for rollback loads where the
    // file is in a temp directory but assets are relative to the original project).
    // @p predecoded: audio the caller already decoded (the app's opener decodes it on a background thread
    // while the loading animation runs); a file it lacks, or that changed since, is decoded here.
    static LoadResult load(const std::string& path,
                           const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager,
                           const std::string& assetBasePath,
                           const Aestra::Audio::DecodedProjectAssets* predecoded = nullptr);

    // Recovery files are ordered newest-first. Try them without requiring the
    // application layer to replicate serializer failure handling.
    static CandidateLoadResult
    loadFirstValid(const std::vector<std::string>& candidatePaths,
                   const std::shared_ptr<Aestra::Audio::TrackManager>& trackManager,
                   const std::string& assetBasePath);

    static std::string getHistoryDirectory(const std::string& projectPath);
    static std::vector<HistoryEntry> listHistory(const std::string& projectPath);

    /**
     * @brief Configure the .history directory caps (issue #274).
     *
     * History snapshots are pruned so the directory keeps at most @p maxEntries
     * snapshots AND stays within @p maxTotalBytes on disk, whichever is hit
     * first; the newest snapshot is always retained. Defaults are 50 entries /
     * 512 MB. Applies to subsequent saves. Thread-safe.
     */
    static void setHistoryLimits(size_t maxEntries, uintmax_t maxTotalBytes);
};
