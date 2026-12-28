// © 2025 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
// TrackManagerUI — drop target (IDropTarget) and how a clip arrives: held, loading, landed. Also the delete animation.
// Split out of the former monolithic TrackManagerUI.cpp — bodies moved verbatim.
#include "TrackManagerUI.h"

#include "../AestraCore/include/AestraLog.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Widgets/TrackColorPalette.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "AudioFileValidator.h"
#include "ClipSource.h"
#include "Commands/AddChannelCommand.h"
#include "Commands/AddClipCommand.h"
#include "Commands/ClipFollowsTrackCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/DuplicateClipCommand.h"
#include "Commands/ImportMidiPatternsCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SplitClipCommand.h"
#include "MiniAudioDecoder.h"
#include "MixerChannel.h"
#include "PluginManager.h"
#include "TimelineClipPaint.h"
#include "TimelineLanding.h"
#include "TrackManager.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>

#include "TrackManagerUIInternal.h"

namespace Aestra {
namespace Audio {

// =============================================================================
// Drop Target Implementation (IDropTarget)
// =============================================================================

AestraUI::DropFeedback TrackManagerUI::onDragEnter(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    Log::info("[TrackManagerUI] Drag entered");

    // Accept source content, patterns, and MIDI clips. Effects belong to the
    // mixer and never imply a Playlist-lane/mixer-insert association. (Timeline clip
    // moves are an internal mouse drag, not a DragData transfer — see
    // m_draggedClipId.)
    if (data.type == AestraUI::DragDataType::Project) return AestraUI::DropFeedback::Copy; // opens; it has no place on a track
    if (data.type != AestraUI::DragDataType::File && data.type != AestraUI::DragDataType::MidiClip &&
        data.type != AestraUI::DragDataType::Pattern) {
        return AestraUI::DropFeedback::Invalid;
    }

    // Early reject unsupported formats (cheap extension check; full validation happens on drop).
    if (data.type == AestraUI::DragDataType::File && !AudioFileValidator::hasValidAudioExtension(data.filePath)) {
        m_showDropPreview = false;
        setDirty(true);
        return AestraUI::DropFeedback::Invalid;
    }

    // Calculate target track and time
    m_dropTargetTrack = getTrackAtPosition(position.y);
    m_dropTargetTime = getTimeAtPosition(position.x);

    // Allow dropping on existing tracks OR appending a new track
    int trackCount = static_cast<int>(m_trackUIComponents.size());

    // If dragging below last track, target the next available slot
    if (m_dropTargetTrack >= trackCount) {
        m_dropTargetTrack = trackCount;
    }

    if (m_dropTargetTrack >= 0 && m_dropTargetTrack <= trackCount) {
        m_showDropPreview = true;
        setDirty(true);
        return AestraUI::DropFeedback::Copy;
    }

    return AestraUI::DropFeedback::Invalid;
}

AestraUI::DropFeedback TrackManagerUI::onDragOver(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    // Same payload allowlist as onDragEnter. Without it, dragging an effect across
    // the timeline showed Copy feedback for the whole traverse — onDragEnter refused
    // it and onDrop refuses it, but the cursor said it would land.
    if (data.type == AestraUI::DragDataType::Project) return AestraUI::DropFeedback::Copy;
    if (data.type != AestraUI::DragDataType::File && data.type != AestraUI::DragDataType::MidiClip &&
        data.type != AestraUI::DragDataType::Pattern) {
        if (m_showDropPreview) {
            m_showDropPreview = false;
            setDirty(true);
        }
        return AestraUI::DropFeedback::Invalid;
    }

    // Keep feedback "Invalid" for unsupported formats while hovering.
    if (data.type == AestraUI::DragDataType::File && !AudioFileValidator::hasValidAudioExtension(data.filePath)) {
        if (m_showDropPreview) {
            m_showDropPreview = false;
            setDirty(true);
        }
        return AestraUI::DropFeedback::Invalid;
    }

    // Update target track and time as mouse moves
    int newTrack = getTrackAtPosition(position.y);

    // Explicit mapping: Workspace -> Grid -> Beat
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    float controlWidth = theme.getLayoutDimensions().trackControlsWidth;
    float gridStartX = getBounds().x + controlWidth + kTimelineGridInsetX;

    // REJECTION: If dropping on the control area
    if (position.x < gridStartX) {
        if (m_showDropPreview) {
            m_showDropPreview = false;
            setDirty(true);
            Log::info("[TrackManagerUI] Drag over rejected: Cursor in control area");
        }
        return AestraUI::DropFeedback::Invalid;
    }

    double rawTimeBeats = gridOffsetToBeat(position.x - gridStartX);
    double snappedBeats = snapPlacementToGrid(rawTimeBeats); // the cell under the pointer, so the preview shows where it lands
    double newTime = m_trackManager->getPlaylistModel().beatToSeconds(snappedBeats);

    int trackCount = static_cast<int>(m_trackUIComponents.size());

    // If dragging below last track, target the next available slot
    if (newTrack >= trackCount) {
        newTrack = trackCount;
    }

    // Only update if changed (performance optimization)
    if (newTrack != m_dropTargetTrack || std::abs(newTime - m_dropTargetTime) > 0.001) {
        m_dropTargetTrack = newTrack;
        m_dropTargetTime = std::max(0.0, newTime); // Don't allow negative time

        if (m_dropTargetTrack >= 0 && m_dropTargetTrack <= trackCount) {
            m_showDropPreview = true;
            setDirty(true);
            return AestraUI::DropFeedback::Copy;
        } else {
            m_showDropPreview = false;
            setDirty(true);
            return AestraUI::DropFeedback::Invalid;
        }
    }

    // Return appropriate feedback based on preview state
    if (m_showDropPreview) {
        return AestraUI::DropFeedback::Copy;
    }
    return AestraUI::DropFeedback::Invalid;
}

void TrackManagerUI::onDragLeave() {
    Log::info("[TrackManagerUI] Drag left");
    clearDropPreview();
    setDirty(true);
}

AestraUI::DropResult TrackManagerUI::onDrop(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    AestraUI::DropResult result = placeDrop(data, position);
    // A drop that lands is the user's attention moving to the timeline. Keyboard focus stayed on the library the
    // drag came from, so the timeline's keys (1-4 tools, Delete) did nothing until the next click on the grid.
    if (result.accepted) setFocused(true);
    return result;
}

std::optional<AestraUI::DropResult> TrackManagerUI::onDropAnother(const AestraUI::DragData& data, const AestraUI::NUIPoint& position, int index) {
    // Several files at once: the same moment, each on the next track down.
    AestraUI::NUIPoint at = position;
    const auto heights = rowHeights();
    const int first = std::max(0, getTrackAtPosition(position.y));
    for (int row = first; row < first + index; ++row)
        at.y += heights.at(static_cast<size_t>(row)) + static_cast<float>(m_trackSpacing);
    return onDrop(data, at);
}

AestraUI::DropResult TrackManagerUI::placeDrop(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    AestraUI::DropResult result;
    if (data.type == AestraUI::DragDataType::Project) {
        clearDropPreview();
        result.accepted = static_cast<bool>(m_onProjectDropped);
        result.message = result.accepted ? "Opening the project" : "Nothing opens projects here";
        if (result.accepted) m_onProjectDropped(data.filePath);
        return result;
    }

    // 1. Calculate drop location
    int laneIndex = getTrackAtPosition(position.y);
    double rawTimeSeconds = std::max(0.0, getTimeAtPosition(position.x));

    // v3.0: We work strictly in beats for arrangement
    double rawTimeBeats = m_trackManager->getPlaylistModel().secondsToBeats(rawTimeSeconds);

    // Snap-to-grid logic (Canonical Beat-Space)
    double timePositionBeats = snapPlacementToGrid(rawTimeBeats);

    auto& playlist = m_trackManager->getPlaylistModel();
    const int displayRows = static_cast<int>(m_trackUIComponents.size());
    // Anywhere below the last track is "under the last track", as onDragOver previews it. Only the first row's height of
    // that space used to count here, so a drop further down showed where it would land and then placed nothing.
    laneIndex = std::min(laneIndex, displayRows);

    Log::info("[TrackManagerUI] onDrop: position.y=" + std::to_string(position.y) +
              ", laneIndex=" + std::to_string(laneIndex) + ", displayRows=" + std::to_string(displayRows));

    if (laneIndex < 0) {
        result.accepted = false;
        result.message = "Invalid track position";
        clearDropPreview();
        return result;
    }

    // Set target track index for logging
    result.targetTrackIndex = laneIndex;

    // Reject unsupported payloads before appending a lane.
    if (data.type == AestraUI::DragDataType::Plugin) {
        result.accepted = false;
        result.message = "Drop effects on a mixer channel";
        clearDropPreview();
        return result;
    }
    if (data.type == AestraUI::DragDataType::MidiClip) {
        clearDropPreview();
        result.accepted = m_onMidiDropped && m_onMidiDropped(data.filePath, laneIndex, timePositionBeats);
        result.message = result.accepted ? "MIDI added: " + data.displayName : "No notes were added";
        return result;
    }
    if (data.type == AestraUI::DragDataType::File && !AudioFileValidator::isValidAudioFile(data.filePath)) {
        result.accepted = false;
        result.message = "Unsupported file format";
        clearDropPreview();
        return result;
    }
    // Catch-all for every payload the playlist cannot handle (None, Custom,
    // AudioSourceRoute): the append branch below would otherwise create a lane
    // and a Track for a payload no handler consumes, and a rejected drop must
    // leave no objects behind. This must run BEFORE the lane-creation branch.
    if (data.type != AestraUI::DragDataType::File && data.type != AestraUI::DragDataType::Pattern) {
        result.accepted = false;
        result.message = "Unsupported drop payload";
        clearDropPreview();
        return result;
    }

    // 2. Resolve target lane
    //
    // A drop that has to append a lane must undo as ONE step: the lane is part of
    // the edit, not scaffolding around it. Creating it through CreateTrackWithLaneCommand
    // rather than calling playlist.createLane() directly is what lets it join the
    // clip in a single transaction — otherwise Ctrl+Z removes the clip and leaves
    // an empty orphan lane the user never asked for and cannot undo away.
    PlaylistLaneID targetLaneId;
    std::shared_ptr<CreateTrackWithLaneCommand> laneCommand;
    if (laneIndex == displayRows) {
        // A drop under the last track fills the first untouched one, shown or folded, so a new project's first drop
        // lands on Track 1 and the next on Track 2 (owner, 2026-11-08). It appended a track after all of them before.
        // Undo takes the clip off; there is nothing else to roll back.
        targetLaneId = firstFoldedEmptyLane();
    }
    if (targetLaneId.isValid()) {
        Log::info("[TrackManagerUI] Drop fills the first empty track.");
    } else if (laneIndex == displayRows) {
        // When a new lane is created for a file drop, name it from the sample
        // rather than "Track N" — the moment a clip lands on a track, the track
        // should inherit the content name.  MIDI patterns keep the sequential
        // default until the user renames it.
        std::string laneName = "Track " + std::to_string(laneIndex + 1);
        if (data.type == AestraUI::DragDataType::File && !data.filePath.empty()) {
            namespace fs = std::filesystem;
            laneName = fs::path(data.filePath).stem().string();
        }
        // FD-14: the lane and its owning Track are ONE command, so a failed
        // import rolls both back and an undo removes both — never an orphaned
        // Track left behind when its lane disappears.
        laneCommand = std::make_shared<CreateTrackWithLaneCommand>(*m_trackManager, laneName);
        laneCommand->execute();
        targetLaneId = laneCommand->getLaneId();
        if (!targetLaneId.isValid()) {
            laneCommand.reset();
            result.accepted = false;
            result.message = "Could not make a track";
            clearDropPreview();
            return result;
        }

        Log::info("[TrackManagerUI] Created new lane " + std::to_string(laneIndex) + " for drop.");
    } else {
        // Display-row index, not playlist index: rows are track-grouped
        // (FD-14 §10), so the lane must come from the row widget itself.
        targetLaneId = m_trackUIComponents[laneIndex]->getLaneId();
    }

    // Undo the appended lane without recording anything: a drop that failed is not
    // history. Reused lanes are left alone.
    auto rollbackLane = [&laneCommand]() {
        if (laneCommand) {
            laneCommand->undo();
        }
    };

    // Adopt an already-executed clip command, plus the lane it needed, as one undo
    // step. The members were executed stepwise — each validated against the state
    // its predecessor produced — so the transaction is adopted with
    // markExecuted()/pushExecuted() rather than replayed by the history.
    auto commitDrop = [this, &laneCommand](const std::string& name,
                                           const std::shared_ptr<ICommand>& clipCommand) {
        auto transaction = std::make_shared<CommandTransaction>(name);
        if (laneCommand) {
            transaction->add(laneCommand);
        }
        transaction->add(clipCommand);
        transaction->markExecuted();
        return m_trackManager->getCommandHistory().pushExecuted(transaction);
    };

    // 3. Handle Pattern Drop
    if (data.type == AestraUI::DragDataType::Pattern) {
        PatternID pid;

        // Try to extract PatternID from customData
        try {
            if (data.customData.has_value()) {
                pid = std::any_cast<PatternID>(data.customData);
            }
        } catch (const std::bad_any_cast&) {
            Log::error("[TrackManagerUI] Failed to cast pattern ID from drag data");
        }

        if (pid.isValid()) {
            auto pattern = m_trackManager->getPatternManager().getPattern(pid);
            if (pattern) {
                double duration = pattern->lengthBeats;
                // Create clip instance manually and use command for undo support
                ClipInstance clip;
                clip.id = ClipInstanceID::generate();
                clip.startBeat = timePositionBeats;
                clip.durationBeats = duration;
                clip.patternId = pid;
                clip.sourceId = pid.value;
                if (pattern->isAudio()) {
                    clip.edits = ClipEdits::forNewAudioClip();
                }

                auto cmd = std::make_shared<AddClipCommand>(playlist, targetLaneId, clip);
                cmd->execute();

                if (!playlist.getClip(clip.id)) {
                    rollbackLane();
                    result.accepted = false;
                    result.message = "Could not place the pattern";
                    clearDropPreview();
                    return result;
                }

                commitDrop("Add Pattern Clip", cmd);

                result.accepted = true;
                result.message = "Pattern added: " + pattern->name;
                Log::info("[TrackManagerUI] Pattern added to timeline: " + pattern->name);

                // A drop that lands while playing must reschedule: the new
                // clip is not in the play()-time instance set (same staleness
                // duplicate + paint already refresh for).
                m_trackManager->refreshTimelinePatternInstances();

                refreshTracks();
                invalidateCache();
                scheduleTimelineMinimapRebuild();
                noteClipLanded(targetLaneId, timePositionBeats, duration);
            } else {
                rollbackLane();
                result.accepted = false;
                result.message = "Pattern not found";
            }
        } else {
            rollbackLane();
            result.accepted = false;
            result.message = "Invalid pattern ID";
        }
        clearDropPreview();
        return result;
    }

    // 4. Handle File Drop (New Audio Content)
    if (data.type == AestraUI::DragDataType::File) {
        Log::info("[TrackManagerUI] File drop received: " + data.filePath);

        // Register file with SourceManager
        auto& sourceManager = m_trackManager->getSourceManager();
        ClipSourceID sourceId = sourceManager.getOrCreateSource(data.filePath);
        ClipSource* source = sourceManager.getSource(sourceId);

        if (source) {
            std::weak_ptr<AestraUI::NUIComponent> weakSelf = weak_from_this();

            // Helper to create clip once source is ready. Async decode and queued tasks capture only weakSelf so
            // they cannot call back into a destroyed TrackManagerUI.
            //
            // Returns whether a clip was actually placed. The already-decoded branch
            // below calls this synchronously and used to report success no matter what
            // happened inside — a file whose duration decoded as zero, or whose pattern
            // could not be created, still told the user "Imported".
            auto createClipFromSource = [weakSelf, sourceId, displayName = data.displayName, targetLaneId,
                                         laneCommand, timePositionBeats]() -> bool {
                auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                if (!self || !self->m_trackManager)
                    return false;

                auto& sourceManager = self->m_trackManager->getSourceManager();
                ClipSource* source = sourceManager.getSource(sourceId);

                // Remove from pending imports (animation cleanup)
                auto it = std::remove_if(
                    self->m_pendingImports.begin(), self->m_pendingImports.end(), [&](const PendingImport& pi) {
                        return pi.laneId == targetLaneId && std::abs(pi.startBeat - timePositionBeats) < 0.001 &&
                               pi.displayName == displayName;
                    });
                if (it != self->m_pendingImports.end()) {
                    self->m_pendingImports.erase(it, self->m_pendingImports.end());
                    self->setDirty(true);
                }

                if (self->m_onClipLibraryChanged) {
                    self->m_onClipLibraryChanged();
                }

                auto rollbackCreatedLane = [&]() {
                    if (!laneCommand) {
                        return;
                    }
                    laneCommand->undo();
                    self->refreshTracks();
                    self->invalidateCache();
                    self->scheduleTimelineMinimapRebuild();
                };

                // Same one-undo-step contract as the synchronous paths: the lane the
                // import had to append belongs to the import, so it is adopted into the
                // transaction alongside the clip rather than left outside history.
                auto commitImport = [&](const std::shared_ptr<ICommand>& clipCommand, const ClipInstanceID& clipId) {
                    auto transaction = std::make_shared<CommandTransaction>("Import Audio Clip");
                    if (laneCommand) {
                        transaction->add(laneCommand);
                    }
                    transaction->add(clipCommand);
                    auto follow = std::make_shared<ClipFollowsTrackCommand>(
                        *self->m_trackManager, std::vector<ClipFollowsTrackCommand::Landed>{{clipId, {}}});
                    follow->execute();
                    transaction->add(follow);
                    transaction->markExecuted();
                    self->m_trackManager->getCommandHistory().pushExecuted(transaction);
                };

                if (!source || !source->isReady()) {
                    rollbackCreatedLane();
                    return false;
                }

                double durationSeconds = source->getDurationSeconds();
                double durationBeats = self->secondsToBeats(durationSeconds);
                if (!std::isfinite(durationSeconds) || durationSeconds <= 0.0 ||
                    !std::isfinite(durationBeats) || durationBeats <= 0.0) {
                    rollbackCreatedLane();
                    Log::error("[TrackManagerUI] Invalid decoded duration for imported source");
                    return false;
                }
                Log::info("[TrackManagerUI] Duration: " + std::to_string(durationSeconds) +
                          "s, beats: " + std::to_string(durationBeats));

                // Create Audio Pattern
                AudioSlicePayload payload;
                payload.audioSourceId = sourceId;
                payload.durationSeconds = durationSeconds;
                // Populate the sample-domain fields the serializer persists
                // (startSamples/lengthSamples). The old {0.0, numFrames} form set
                // startOffset/duration instead, so the slice saved as start:0 length:0.
                AudioSlice fullSlice;
                fullSlice.startSamples = 0.0;
                fullSlice.lengthSamples = static_cast<double>(source->getNumFrames());
                payload.slices.push_back(fullSlice);

                auto& patternManager = self->m_trackManager->getPatternManager();
                PatternID patternId = patternManager.createAudioPattern(displayName, durationBeats, payload);

                if (patternId.isValid()) {
                    auto& playlist = self->m_trackManager->getPlaylistModel();

                    // Create clip instance manually and use command for undo support
                    ClipInstance clip;
                    clip.id = ClipInstanceID::generate();
                    clip.startBeat = timePositionBeats;
                    clip.durationBeats = durationBeats;
                    clip.durationSeconds = durationSeconds;
                    clip.patternId = patternId;
                    clip.sourceId = patternId.value;
                    clip.edits = ClipEdits::forNewAudioClip();
                    if (const auto loop = self->followingLoop(source->getFilePath(), durationSeconds)) {
                        TempoFollow::makeFollow(clip, *loop);
                        durationBeats = loop->beats;
                    }

                    auto cmd = std::make_shared<AddClipCommand>(playlist, targetLaneId, clip);
                    cmd->execute();
                    if (!playlist.getClip(clip.id)) {
                        patternManager.removePattern(patternId);
                        rollbackCreatedLane();
                        Log::error("[TrackManagerUI] Failed to add imported clip to target lane; removed orphan audio pattern");
                        return false;
                    }

                    commitImport(cmd, clip.id);

                    self->refreshTracks();
                    self->invalidateCache();
                    self->scheduleTimelineMinimapRebuild();
                    self->noteClipLanded(targetLaneId, timePositionBeats, durationBeats);
                    Log::info("[TrackManagerUI] Clip added successfully via command");
                    return true;
                }

                rollbackCreatedLane();
                Log::error("[TrackManagerUI] PatternManager::createAudioPattern failed");
                return false;
            };

            if (!source->isReady()) {
                Log::info("[TrackManagerUI] Decoding new source (ASYNC): " + data.filePath);

                // Add to pending imports for visualizer
                PendingImport pending;
                pending.displayName = data.displayName;
                pending.laneId = targetLaneId;
                pending.startBeat = timePositionBeats;
                pending.durationBeats = draggedLengthBeats(data);
                m_pendingImports.push_back(pending);
                setDirty(true);

                // Capture necessary data for async thread
                std::string filePath = data.filePath;
                std::string displayName = data.displayName;
                std::shared_ptr<TrackManager> tm = m_trackManager;

                // Launch decoding in background thread to prevent UI freeze
                std::thread([weakSelf, tm, sourceId, filePath, displayName, createClipFromSource, targetLaneId,
                             timePositionBeats]() {
                    std::vector<float> decodedData;
                    uint32_t sampleRate = 0;
                    uint32_t numChannels = 0;

                    auto lastUpdate =
                        std::make_shared<std::chrono::steady_clock::time_point>(std::chrono::steady_clock::now());

                    // Capture by value for the progress callback to avoid reference lifetime issues
                    auto progressCb = [weakSelf, targetLaneId, timePositionBeats, displayName, lastUpdate](float p) {
                        auto now = std::chrono::steady_clock::now();
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - *lastUpdate).count() < 16 &&
                            p < 1.0f)
                            return;
                        *lastUpdate = now;

                        auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                        if (!self)
                            return;

                        std::lock_guard<std::mutex> lock(self->m_pendingTasksMutex);
                        self->m_pendingTasks.push_back([weakSelf, targetLaneId, timePositionBeats, displayName, p]() {
                            auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                            if (!self)
                                return;

                            for (auto& pi : self->m_pendingImports) {
                                if (pi.laneId == targetLaneId && std::abs(pi.startBeat - timePositionBeats) < 0.001 &&
                                    pi.displayName == displayName) {
                                    pi.progress = p;
                                    self->setDirty(true);
                                    break;
                                }
                            }
                        });
                    };

                    // Heavy IO/Decoding operation
                    bool success = decodeAudioFile(filePath, decodedData, sampleRate, numChannels, progressCb);

                    // Build (and compact) the buffer here, off the UI thread; it is not published yet.
                    std::shared_ptr<AudioBufferData> decodedBuffer;
                    if (success && numChannels > 0) {
                        decodedBuffer = std::make_shared<AudioBufferData>();
                        decodedBuffer->interleavedData = std::move(decodedData);
                        decodedBuffer->sampleRate = sampleRate;
                        decodedBuffer->numChannels = numChannels;
                        decodedBuffer->numFrames = decodedBuffer->interleavedData.size() / numChannels;
                        if (numChannels <= 2)
                            decodedBuffer->tryCompact();
                    }

                    // Post completion task to main thread
                    if (auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock())) {
                        std::lock_guard<std::mutex> lock(self->m_pendingTasksMutex);
                        self->m_pendingTasks.push_back([weakSelf, tm, sourceId, success,
                                                        decodedBuffer = std::move(decodedBuffer),
                                                        displayName, createClipFromSource, filePath]() mutable {
                            auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                            if (!self)
                                return;

                            auto& sm = tm->getSourceManager();
                            ClipSource* src = sm.getSource(sourceId);
                            if (!src)
                                return;

                            if (success && decodedBuffer) {
                                src->setBuffer(std::move(decodedBuffer));
                                const uint64_t sourceRevision = src->getContentRevision();

                                Log::info("[TrackManagerUI] Async load complete for: " + filePath);

                                // Trigger waveform cache build
                                self->m_waveformBuilder.buildAsync(
                                    *src, [weakSelf, sourceId,
                                           sourceRevision](std::shared_ptr<Aestra::Audio::WaveformCache> cache) {
                                        if (cache) {
                                            auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                                            if (!self)
                                                return;

                                            std::lock_guard<std::mutex> lock(self->m_pendingTasksMutex);
                                            self->m_pendingTasks.push_back([weakSelf, sourceId, sourceRevision, cache]() {
                                                auto self = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                                                if (!self)
                                                    return;
                                                if (!self->m_trackManager)
                                                    return;

                                                auto* src = self->m_trackManager->getSourceManager().getSource(sourceId);
                                                if (!src)
                                                    return;
                                                if (src->getContentRevision() != sourceRevision)
                                                    return;

                                                src->setWaveformCache(cache);
                                                Log::info("Waveform cache ready for: " + src->getName());
                                                self->invalidateCache();
                                                self->m_backgroundNeedsUpdate = true;
                                                self->setDirty(true);
                                            });
                                        }
                                    });

                                // Queue clip creation to main thread via pending tasks
                                // This ensures UI updates happen on the main thread, not the background decode thread
                                std::lock_guard<std::mutex> lock(self->m_pendingTasksMutex);
                                self->m_pendingTasks.push_back([createClipFromSource]() { createClipFromSource(); });

                            } else {
                                Log::error("[TrackManagerUI] Failed to decode file async: " + filePath);
                                // Queue cleanup to main thread
                                std::lock_guard<std::mutex> lock(self->m_pendingTasksMutex);
                                self->m_pendingTasks.push_back([weakSelf, displayName, createClipFromSource]() {
                                    createClipFromSource(); // Cleanup UI
                                    auto ui = std::dynamic_pointer_cast<TrackManagerUI>(weakSelf.lock());
                                    if (ui && ui->m_onImportFailed) ui->m_onImportFailed("Could not load " + displayName);
                                });
                            }
                        });
                    }
                }).detach();

                result.accepted = true;
                result.message = "Importing...";
            } else {
                // Already loaded, proceed immediately — and report what actually
                // happened. createClipFromSource rolls back the appended lane on every
                // failure path, so a false here means nothing was left behind either.
                if (createClipFromSource()) {
                    result.accepted = true;
                    result.message = "Imported: " + data.displayName;
                } else {
                    result.accepted = false;
                    result.message = "Could not import " + data.displayName;
                }
            }
        } else {
            rollbackLane();
            result.accepted = false;
            result.message = "Could not add that sound";
        }

        clearDropPreview();
        return result;
    }

    result.accepted = false;
    result.message = "Unknown drop type";
    clearDropPreview();
    return result;
}

void TrackManagerUI::clearDropPreview() {
    m_showDropPreview = false;
    m_dropPreviewRow = -1;
    m_dropTargetTrack = -1;
    m_dropTargetTime = 0.0;
}

double TrackManagerUI::snapBeatToGrid(double beat) const {
    if (!m_snapEnabled || m_snapSetting == AestraUI::SnapGrid::None) {
        return beat;
    }

    double grid = AestraUI::MusicTheory::getSnapDuration(m_snapSetting);
    if (grid <= 0.00001)
        return beat;

    // Round to nearest grid line
    double snappedBeats = std::round(beat / grid) * grid;

    return std::max(0.0, snappedBeats);
}

double TrackManagerUI::snapPlacementToGrid(double beat) const {
    if (!m_snapEnabled || m_snapSetting == AestraUI::SnapGrid::None) {
        return beat;
    }
    const double grid = AestraUI::MusicTheory::getSnapDuration(m_snapSetting);
    if (grid <= 0.00001) {
        return beat;
    }
    // The epsilon keeps a pointer sitting exactly on a line (in floating point, a hair under it) in that line's cell
    // rather than the one before.
    return std::max(0.0, std::floor(beat / grid + 1e-9) * grid);
}

double TrackManagerUI::snapBeatToGridForward(double beat) const {
    if (!m_snapEnabled || m_snapSetting == AestraUI::SnapGrid::None) {
        return beat;
    }

    double grid = AestraUI::MusicTheory::getSnapDuration(m_snapSetting);
    if (grid <= 0.00001)
        return beat;

    // Snap forward to next grid line
    double snappedBeats = std::floor(beat / grid) * grid + grid;

    return std::max(0.0, snappedBeats);
}

// =============================================================================
// Helper Methods for Drop Target
// =============================================================================

int TrackManagerUI::getTrackAtPosition(float y) const {
    // y arrives window-absolute; the timeline layout answers in our Local space.
    // -1 above the first row; may be >= the row count below the last one.
    return timelineRowSlotAt(currentTimelineLayout(), rowHeights(), static_cast<float>(m_trackSpacing), m_scrollOffset,
                             y - getBounds().y);
}

double TrackManagerUI::getTimeAtPosition(float x) const {
    AestraUI::NUIRect bounds = getBounds();
    auto& themeManager = AestraUI::NUIThemeManager::getInstance();

    // Get control area width (where track buttons are)
    float controlAreaWidth = themeManager.getLayoutDimensions().trackControlsWidth;
    float gridStartX = controlAreaWidth + kTimelineGridInsetX;

    // Same conversion the drag and zoom paths use; this one then clamps and
    // converts to seconds, which is why it could not simply be called from them.
    const double beats = gridOffsetToBeat(x - bounds.x - gridStartX);

    if (beats < 0.0) {
        return 0.0; // Before grid start
    }

    // beats / beatsPerMinute * 60 = seconds
    double bpm = std::max(m_trackManager->getPlaylistModel().getBPM(), 1.0);
    double seconds = (beats / bpm) * 60.0;

    return seconds;
}

bool TrackManagerUI::placeImportedPatterns(const std::shared_ptr<ImportMidiPatternsCommand>& import, int row, double beat) {
    if (!m_trackManager || !import) return false;
    import->execute();
    if (import->createdIds().empty()) return false;

    auto& playlist = m_trackManager->getPlaylistModel();
    const int rows = static_cast<int>(m_trackUIComponents.size());
    // Undone last to first: the clips and the tracks made for them go before the patterns they play.
    auto step = std::make_shared<CommandTransaction>("Add MIDI File");
    step->add(import);
    for (size_t i = 0; i < import->createdIds().size(); ++i) {
        const PatternID id = import->createdIds()[i];
        const auto* pattern = m_trackManager->getPatternManager().getPattern(id);
        if (!pattern) continue;
        PlaylistLaneID laneId;
        if (const int at = row + static_cast<int>(i); at >= 0 && at < rows && m_trackUIComponents[at]) {
            laneId = m_trackUIComponents[at]->getLaneId();
            const auto* lane = playlist.getLane(laneId);
            if (i > 0 && (!lane || !lane->clips.empty())) laneId = {}; // only the first part goes where it was dropped
        }
        if (!laneId.isValid()) laneId = firstFoldedEmptyLane();
        if (!laneId.isValid()) {
            auto track = std::make_shared<CreateTrackWithLaneCommand>(
                *m_trackManager, "Track " + std::to_string(playlist.getLaneCount() + 1));
            track->execute();
            laneId = track->getLaneId();
            if (!laneId.isValid()) continue;
            step->add(track);
        }
        ClipInstance clip;
        clip.id = ClipInstanceID::generate();
        clip.startBeat = beat;
        clip.durationBeats = pattern->lengthBeats;
        clip.patternId = id;
        clip.sourceId = id.value;
        auto add = std::make_shared<AddClipCommand>(playlist, laneId, clip);
        add->execute();
        if (!playlist.getClip(clip.id)) continue;
        step->add(add);
        noteClipLanded(laneId, beat, clip.durationBeats);
    }
    step->markExecuted();
    m_trackManager->getCommandHistory().pushExecuted(step);
    m_trackManager->refreshTimelinePatternInstances(); // a drop while playing is heard on this pass
    refreshTracks();
    invalidateCache();
    scheduleTimelineMinimapRebuild();
    return true;
}

double TrackManagerUI::draggedLengthBeats(const AestraUI::DragData& data) const {
    if (!m_trackManager) return 0.0;
    if (data.type == AestraUI::DragDataType::Pattern) {
        const auto* id = std::any_cast<PatternID>(&data.customData);
        const auto pattern = id ? m_trackManager->getPatternManager().getPattern(*id) : nullptr;
        return pattern ? pattern->lengthBeats : 0.0;
    }
    if (data.contentSeconds <= 0.0) return 0.0;
    if (data.filePath != m_draggedLoopPath) { // asked every frame of a drag; the file is read once
        m_draggedLoopPath = data.filePath;
        m_draggedLoop = followingLoop(data.filePath, data.contentSeconds);
    }
    return m_draggedLoop ? m_draggedLoop->beats : m_trackManager->getPlaylistModel().secondsToBeats(data.contentSeconds);
}

std::optional<TempoFollow::Loop> TrackManagerUI::followingLoop(const std::string& path, double seconds) const {
    if (!m_loopsFollowTempo || !m_loopTempoOf || !m_trackManager) return std::nullopt;
    return TempoFollow::readLoop(m_loopTempoOf(path), seconds, m_trackManager->getPlaylistModel().getBPM());
}

namespace {
/// A clip on its way in, painted as the clip it becomes (TimelineClipPaint). @p filled is how much has loaded, 0..1.
void paintArrivingClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& full, const AestraUI::NUIRect& grid,
                       const AestraUI::NUIColor& identity, const std::string& name, float filled, float waiting) {
    const float left = std::max(full.x, grid.x), right = std::min(full.right(), grid.right());
    if (right <= left) return;
    const AestraUI::NUIRect visible(left, full.y, right - left, full.height);
    const float edge = std::clamp(full.x + full.width * filled, left, right);
    if (edge < right) {
        renderer.setOpacity(waiting);
        ClipPaint::paintBody(renderer, visible, identity, false);
        renderer.setOpacity(1.0f);
    }
    if (edge > left) ClipPaint::paintBody(renderer, {left, full.y, edge - left, full.height}, identity, false);
    if (!ClipPaint::showsHeaderBand(visible)) return;
    const float font = AestraUI::NUIThemeManager::getInstance().getFontSize("xs");
    ClipPaint::paintHeaderBand(renderer, visible, identity, name, font);
}
} // namespace

void TrackManagerUI::renderDropPreview(AestraUI::NUIRenderer& renderer) {
    // A clip already on the timeline moves itself (issue #50): there is nothing to stand in for.
    if (!m_showDropPreview || m_dropTargetTrack < 0 || m_isDraggingClipInstant) return;
    auto& dragManager = AestraUI::NUIDragDropManager::getInstance();
    if (!dragManager.isDragging()) return;

    const AestraUI::NUIRect bounds = getBounds();
    const float controlAreaWidth = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
    const float gridStartX = bounds.x + controlAreaWidth + kTimelineGridInsetX;
    const float gridTop = bounds.y + kTimelineTimeBandHeight;
    const AestraUI::NUIRect grid(gridStartX, gridTop, bounds.right() - kTimelineScrollbarWidth - gridStartX,
                                 bounds.bottom() - gridTop);

    // The row the clip will land on. Under the last track that is the first empty track when one is in view (placeDrop's
    // rule), so the preview never promises a spot the clip will not take.
    int row = m_dropTargetTrack;
    if (row == static_cast<int>(m_trackUIComponents.size())) {
        const PlaylistLaneID landing = firstFoldedEmptyLane();
        for (size_t i = 0; landing.isValid() && i < m_trackUIComponents.size(); ++i)
            if (m_trackUIComponents[i] && m_trackUIComponents[i]->getLaneId() == landing) row = static_cast<int>(i);
    }
    // Its top, from the same layout layoutTracks() places rows with.
    const TimelineRowHeights heights = rowHeights();
    const float rowH = heights.at(static_cast<size_t>(row));
    const float trackY = bounds.y + timelineRowTopY(currentTimelineLayout(), heights,
                                                    static_cast<float>(m_trackSpacing), row, m_scrollOffset);

    // The track's own colour; a track that does not exist yet has none, so the next palette slot stands in.
    const PlaylistLane* lane = nullptr;
    if (row < static_cast<int>(m_trackUIComponents.size()) && m_trackUIComponents[row])
        lane = m_trackManager->getPlaylistModel().getLane(m_trackUIComponents[row]->getLaneId());
    const AestraUI::NUIColor identity =
        lane ? ClipPaint::laneIdentity(m_trackManager.get(), *lane)
             : ClipPaint::identityFromARGB(AestraUI::laneIdentityARGB(0, -1, 0, static_cast<size_t>(row)));

    const double beats = m_trackManager->getPlaylistModel().secondsToBeats(m_dropTargetTime);
    const float targetX = gridStartX + static_cast<float>(beats * m_pixelsPerBeat) - m_timelineScrollOffset;
    // Along a row it glides from one snap position to the next; onto another row it is simply there.
    m_dropPreviewX = m_dropPreviewRow == row ? TimelineLanding::glide(m_dropPreviewX, targetX, m_landingDt) : targetX;
    m_dropPreviewRow = row;
    if (m_dropPreviewX != targetX) setDirty(true);

    const auto& data = dragManager.getDragData();
    const AestraUI::NUIRect clip(m_dropPreviewX, trackY + 2.0f, // where TrackUIComponent draws a clip in its row
                                 TimelineLanding::widthFor(draggedLengthBeats(data), m_pixelsPerBeat), rowH - 4.0f);
    renderer.setClipRect(grid);
    renderer.fillRect({grid.x, trackY, grid.width, rowH}, identity.withAlpha(0.07f));
    // Held just above the row until it is let go.
    renderer.drawShadow(clip, 0.0f, 4.0f, 8.0f, AestraUI::NUIThemeManager::getInstance().getCurrentTheme().shadow);
    paintArrivingClip(renderer, clip, grid, identity, data.displayName, 1.0f, 1.0f);
    renderer.clearClipRect();
}

void TrackManagerUI::renderPendingImports(AestraUI::NUIRenderer& renderer) {
    if (m_pendingImports.empty() || !m_playlistVisible) return;
    const AestraUI::NUIRect bounds = getBounds();
    const float gridX = bounds.x + AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth +
                        kTimelineGridInsetX;
    const float gridTop = bounds.y + kTimelineTimeBandHeight;
    const AestraUI::NUIRect grid(gridX, gridTop, bounds.right() - kTimelineScrollbarWidth - gridX, bounds.bottom() - gridTop);
    renderer.setClipRect(grid);
    for (auto& item : m_pendingImports) {
        item.shownProgress = TimelineLanding::glide(item.shownProgress, std::clamp(item.progress, 0.0f, 1.0f),
                                                    m_landingDt, 14.0f, 0.002f);
        const PlaylistLane* lane = m_trackManager->getPlaylistModel().getLane(item.laneId);
        const auto row = std::find_if(m_trackUIComponents.begin(), m_trackUIComponents.end(),
                                      [&](const auto& t) { return t && t->getLaneId() == item.laneId; });
        if (!lane || row == m_trackUIComponents.end()) continue;
        const AestraUI::NUIRect rowBounds = (*row)->getBounds();
        const AestraUI::NUIRect clip(gridX + static_cast<float>(item.startBeat * m_pixelsPerBeat) - m_timelineScrollOffset,
                                     rowBounds.y + 2.0f, TimelineLanding::widthFor(item.durationBeats, m_pixelsPerBeat),
                                     rowBounds.height - 4.0f);
        // What has not loaded yet breathes slowly, so a decoder that reports nothing still reads as working.
        const float waiting = 0.42f + 0.08f * std::sin(item.animationTime * 4.0f);
        paintArrivingClip(renderer, clip, grid, ClipPaint::laneIdentity(m_trackManager.get(), *lane), item.displayName,
                          item.shownProgress, waiting);
    }
    renderer.clearClipRect();
}

void TrackManagerUI::noteClipLanded(const PlaylistLaneID& lane, double startBeat, double durationBeats) {
    m_landedClips.push_back({lane, startBeat, durationBeats, 0.0f});
    setDirty(true);
}

void TrackManagerUI::renderLandedClips(AestraUI::NUIRenderer& renderer) {
    m_landedClips.erase(std::remove_if(m_landedClips.begin(), m_landedClips.end(),
                                       [](const LandedClip& c) { return TimelineLanding::settleLight(c.age) <= 0.0f; }),
                        m_landedClips.end());
    if (m_landedClips.empty() || !m_playlistVisible) return;
    const AestraUI::NUIRect bounds = getBounds();
    const float gridX = bounds.x + AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth +
                        kTimelineGridInsetX;
    const float gridTop = bounds.y + kTimelineTimeBandHeight;
    renderer.setClipRect({gridX, gridTop, bounds.right() - kTimelineScrollbarWidth - gridX, bounds.bottom() - gridTop});
    for (const auto& c : m_landedClips) {
        for (const auto& row : m_trackUIComponents) {
            if (!row || row->getLaneId() != c.laneId) continue;
            const AestraUI::NUIRect r = row->getBounds();
            renderer.fillRect({gridX + static_cast<float>(c.startBeat * m_pixelsPerBeat) - m_timelineScrollOffset, r.y + 2.0f,
                               TimelineLanding::widthFor(c.durationBeats, m_pixelsPerBeat), r.height - 4.0f},
                              AestraUI::NUIColor(1.0f, 1.0f, 1.0f, TimelineLanding::settleLight(c.age)));
            break;
        }
    }
    renderer.clearClipRect();
}

void TrackManagerUI::renderDeleteAnimations(AestraUI::NUIRenderer& renderer) {
    if (m_deleteAnimations.empty()) {
        return;
    }

    // Update and render each animation
    auto it = m_deleteAnimations.begin();
    while (it != m_deleteAnimations.end()) {
        DeleteAnimation& anim = *it;

        anim.progress = std::chrono::duration<float>(std::chrono::steady_clock::now() - anim.start).count() / anim.duration;

        if (anim.progress >= 1.0f) {
            // Animation complete, remove it
            it = m_deleteAnimations.erase(it);
            continue;
        }

        // Subtle red ripple expanding from click point

        // Calculate ripple radius (smaller, more subtle)
        float maxRadius = 50.0f;
        float currentRadius = anim.progress * maxRadius;

        // Ripple alpha fades out as it expands
        float rippleAlpha = (1.0f - anim.progress) * 0.4f;

        // Draw single subtle expanding ring
        if (currentRadius > 0) {
            AestraUI::NUIColor ringColor(1.0f, 0.3f, 0.3f, rippleAlpha);

            // Draw a circle using lines
            const int segments = 24;
            for (int i = 0; i < segments; i++) {
                float angle1 = (float)i / segments * 2.0f * 3.14159f;
                float angle2 = (float)(i + 1) / segments * 2.0f * 3.14159f;

                AestraUI::NUIPoint p1(anim.rippleCenter.x + std::cos(angle1) * currentRadius,
                                      anim.rippleCenter.y + std::sin(angle1) * currentRadius);
                AestraUI::NUIPoint p2(anim.rippleCenter.x + std::cos(angle2) * currentRadius,
                                      anim.rippleCenter.y + std::sin(angle2) * currentRadius);

                renderer.drawLine(p1, p2, 1.5f, ringColor);
            }
        }

        // Force continuous redraw during animation
        invalidateCache();

        ++it;
    }
}

} // namespace Audio
} // namespace Aestra
