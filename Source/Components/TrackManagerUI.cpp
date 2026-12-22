// © 2025 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
#include "TrackManagerUI.h"
#include "NUIMenuIcons.h"

#include "../AestraCore/include/AestraLog.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "AudioFileValidator.h"
#include "ClipSource.h"
#include "Commands/AddClipCommand.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/DeleteLaneCommand.h"
#include "Commands/MoveTrackCommand.h"
#include "Commands/RenameCommand.h"
#include "Commands/RemoveTrackCommand.h"
#include "Commands/DuplicateTrackCommand.h"
#include "Commands/DuplicateClipCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SplitClipCommand.h"
#include "MiniAudioDecoder.h"
#include "MixerChannel.h"
#include "PluginManager.h"
#include "TrackManager.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "TrackManagerUIInternal.h"

namespace Aestra {
namespace Audio {

// The timeline reserves its scrollbar gutter through a dependency-free constant;
// this is where that constant meets the shared one it must match.
static_assert(kTimelineScrollbarWidth == AestraUI::kOverlayScrollbarThickness,
              "Timeline scrollbar gutter drifted from the DAW-wide overlay scrollbar width");


// =============================================================================
// SECTION: Construction & Destruction
// =============================================================================

TrackManagerUI::TrackManagerUI(std::shared_ptr<TrackManager> trackManager)
    : m_trackManager(trackManager), m_cacheId(reinterpret_cast<uint64_t>(this)), m_cacheInvalidated(true),
      m_isRenderingToCache(false) {
    if (!m_trackManager) {
        Log::error("TrackManagerUI created with null track manager");
        return;
    }
    // Names change by command (rename, undo, redo): re-read them on the next update.
    m_trackManager->getCommandHistory().addOnStateChanged([flag = m_namesDirty]() { flag->store(true); });

    // Create add-track icon (SVG) for consistent header styling
    const char* addTrackSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round">
            <path d="M12 5v14M5 12h14"/>
        </svg>
    )";
    m_addTrackIcon = std::make_shared<AestraUI::NUIIcon>(addTrackSvg);
    m_addTrackIcon->setIconSize(16.0f, 16.0f);
    m_addTrackIcon->setColorFromTheme("textPrimary");
    m_addTrackIcon->setColorFromTheme("textPrimary");
    m_addTrackIcon->setVisible(true);

    // Create Follow Playhead icon (Right Arrow in box)
    const char* followSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round">
            <path d="M5 12h14M12 5l7 7-7 7"/>
        </svg>
    )";
    m_followPlayheadIcon = std::make_shared<AestraUI::NUIIcon>(followSvg);
    m_followPlayheadIcon->setIconSize(16.0f, 16.0f);
    m_followPlayheadIcon->setVisible(true);
    m_followPlayheadIcon->setColorFromTheme("textSecondary"); // Default off state

    // Create scrollbar
    m_scrollbar = std::make_shared<AestraUI::NUIScrollbar>(AestraUI::NUIScrollbar::Orientation::Vertical);
    // No styling here: drawOverlayScrollbar() owns how every scrollbar looks
    // (spec 2 §2), and the pixel thumb floor is enforced by the component.
    m_scrollbar->setMinimumThumbSize(0.06);
    m_scrollbar->setOnScroll([this](double position) { onScroll(position); });
    addChild(m_scrollbar);

    // Timeline minimap (overview band above the ruler). The surface starts at
    // the track-controls boundary so it no longer spans the toolbar corner;
    // the bar's internal 5px offset keeps its content on the plane/grid edge.
    m_timelineMinimap = std::make_shared<AestraUI::TimelineMinimapBar>();
    m_timelineMinimap->onRequestCenterView = [this](double centerBeat) { centerTimelineViewAtBeat(centerBeat); };
    m_timelineMinimap->onRequestSetViewStart = [this](double viewStartBeat, bool isFinal) {
        setTimelineViewStartBeat(viewStartBeat, isFinal);
    };
    m_timelineMinimap->onRequestResizeViewEdge = [this](AestraUI::TimelineMinimapResizeEdge edge, double anchorBeat,
                                                        double edgeBeat, bool isFinal) {
        resizeTimelineViewEdgeFromMinimap(edge, anchorBeat, edgeBeat, isFinal);
    };
    m_timelineMinimap->onRequestZoomAround = [this](double anchorBeat, float zoomMultiplier) {
        zoomTimelineAroundBeat(anchorBeat, zoomMultiplier);
    };
    m_timelineMinimap->onModeChanged = [this](AestraUI::TimelineMinimapMode mode) {
        m_minimapMode = mode;
        setDirty(true);
    };
    m_timelineMinimap->setShowModeToggles(false);
    // Cropped: bounds start at the corner boundary, so no leading inset is needed.
    m_timelineMinimap->setLeadingInset(0.0f);
    addChild(m_timelineMinimap);

    // Defer track UI creation to first render for instant startup.
    // refreshTracks() will be called lazily in onRender() via m_needsTrackRefresh.

    // Create tool icons
    createToolIcons();

    // Register as drop target for drag-and-drop
    // Moved to onUpdate to allow shared_from_this() to work
    // AestraUI::NUIDragDropManager::getInstance().registerDropTarget(this);
}

TrackManagerUI::~TrackManagerUI() {
    // Unregister from drag-drop manager
    AestraUI::NUIDragDropManager::getInstance().unregisterDropTarget(this);

    // ⚡ Texture cleanup handled by renderer shutdown
    // Note: NUIRenderer is not a singleton, so manual texture cleanup in destructor
    // is not feasible. The renderer will clean up all textures on shutdown.
    Log::info("TrackManagerUI destroyed");
}

void TrackManagerUI::setPlatformWindow(AestraUI::NUIPlatformBridge* window) {
    m_window = window;
}
void TrackManagerUI::addTrack(const std::string& name) {
    if (!m_trackManager)
        return;

    // Playlist lanes are created independently from mixer inserts.
    //
    // FD-14: the lane AND its owning Track are one operation — "add a track" is
    // a lane plus ownership, and undoing it removes both. A bare createTrack()
    // after a CreateLaneCommand push left an empty Track behind on undo.
    auto laneCmd = std::make_shared<CreateTrackWithLaneCommand>(*m_trackManager, name);
    m_trackManager->getCommandHistory().pushAndExecute(laneCmd);

    if (laneCmd->getLaneId().isValid()) {
        m_showEmptyTracks = true; // the track just asked for is empty: never add it into the folded row, out of sight
        // Rebuild UI from model state
        refreshTracks();
        layoutTracks();
        scheduleTimelineMinimapRebuild();
        invalidateCache();
        Log::info("Added Playlist lane via command: " + name);
    }
}

void TrackManagerUI::refreshTracks() {
    m_needsTrackRefresh = false; // Clear lazy-init flag if we got here directly

    if (!m_trackManager) {
        Log::error("refreshTracks: m_trackManager is null!");
        return;
    }

    Log::info("refreshTracks: starting, laneCount=" +
              std::to_string(m_trackManager->getPlaylistModel().getLaneCount()));

    // v3.0 logic: iterate over PlaylistModel lanes instead of Mixer channels
    auto& playlist = m_trackManager->getPlaylistModel();
    size_t laneCount = playlist.getLaneCount();
    Log::info("refreshTracks: looping over " + std::to_string(laneCount) + " lanes");

    // Stable lane IDs own selection. Raw pointers only describe the current
    // widget generation, so discard that view before destroying any rows.
    m_selectedTracks.clear();
    // V8-A3: a chosen automation target belongs to the lane, not to this row
    // generation, so it survives the rebuild.
    std::vector<std::pair<PlaylistLaneID, AutomationTarget>> chosenTargets;
    for (auto& trackUI : m_trackUIComponents) {
        if (trackUI && trackUI->hasChosenAutomationTarget()) {
            chosenTargets.emplace_back(trackUI->getLaneId(), trackUI->getEditedAutomationTarget());
        }
        removeChild(trackUI);
    }
    m_trackUIComponents.clear();

    // FD-14 §10/§11: render lanes grouped by owning Track — the primary lane
    // row first, then (when expanded) the track's owned lanes nested directly
    // under it. Collapsed tracks show only the primary row; unowned lanes
    // stay in playlist order.
    m_foldableEmptyTracks = 0;
    m_foldedEmptyTracks = 0;
    std::vector<PlaylistLaneID> orderedLaneIds;
    orderedLaneIds.reserve(laneCount);
    std::unordered_set<uint64_t> seenTracks;
    for (size_t i = 0; i < laneCount; ++i) {
        const auto laneId = playlist.getLaneId(i);
        const auto* lane = playlist.getLane(laneId);
        if (!lane) {
            continue;
        }
        const auto* track = lane->trackId != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr;
        if (!track) {
            orderedLaneIds.push_back(laneId);
            continue;
        }
        if (track->laneIds.empty() || laneId != track->laneIds.front()) {
            continue; // Owned lane: rendered nested under its track's primary row.
        }
        if (seenTracks.count(track->trackId)) {
            continue;
        }
        seenTracks.insert(track->trackId);
        // The first row always shows, so a project is never an empty timeline behind "show". (A new project
        // has just the one track; a saved one with a run of untouched tracks keeps the first and folds the rest.)
        if (!orderedLaneIds.empty() && isFoldableEmptyLane(*lane, track->laneIds.size())) {
            ++m_foldableEmptyTracks;
            if (!m_showEmptyTracks) {
                ++m_foldedEmptyTracks; // V82-T2: folded into the last row
                continue;
            }
        }
        // A comped track leads with its comp (master) lane and lists the takes under it, newest first (FD-70, FD-71).
        const PlaylistLaneID primary = track->primaryLaneId();
        orderedLaneIds.push_back(primary);
        if (!isTrackCollapsed(track->trackId)) {
            const std::vector<PlaylistLaneID> nested = track->compLaneId.isValid() ? track->takeLanesNewestFirst() : track->laneIds;
            for (const auto& owned : nested) {
                if (owned != primary) {
                    orderedLaneIds.push_back(owned);
                }
            }
        }
    }

    for (size_t i = 0; i < orderedLaneIds.size(); ++i) {
        auto laneId = orderedLaneIds[i];
        auto lane = playlist.getLane(laneId);
        if (!lane) {
            Log::warning("refreshTracks: lane " + std::to_string(i) + " is null!");
            continue;
        }

        // Playlist lanes are arrangement-only; mixer inserts are managed in
        // the mixer and sources keep their own stable destinations.
        auto trackUI = std::make_shared<TrackUIComponent>(laneId, nullptr, m_trackManager.get());

        // FD-14 §10 nesting: mark owned non-primary rows as nested (no record
        // arm, indented "Lane N" label) and mirror the track's collapse state
        // for the chevron glyph. The expansion toggle lives on the primary
        // row of a multi-lane track.
        const auto* owningTrack = lane->trackId != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr;
        const bool isPrimaryRow = owningTrack && !owningTrack->laneIds.empty() && owningTrack->primaryLaneId() == laneId;
        trackUI->setIsNestedLane(owningTrack != nullptr && !isPrimaryRow);
        trackUI->setTrackCollapsed(isTrackCollapsed(lane->trackId));
        if (owningTrack && isPrimaryRow && owningTrack->laneIds.size() > 1) {
            trackUI->setOnExpandToggled(
                [this, trackId = owningTrack->trackId]() { this->toggleTrackCollapsed(trackId); });
        }
        trackUI->updateUI();

        // Register callbacks
        trackUI->setOnSoloToggled([this](TrackUIComponent* soloedTrack) { this->onTrackSoloToggled(soloedTrack); });

        trackUI->setOnCacheInvalidationNeeded([this]() { this->invalidateCache(); });

        trackUI->setOnClipDeleted(
            [this](TrackUIComponent* trackComp, ClipInstanceID clipId, AestraUI::NUIPoint ripplePos) {
                this->onClipDeleted(trackComp, clipId, ripplePos);
            });

        trackUI->setIsSplitToolActive([this]() { return this->m_currentTool == PlaylistTool::Split; });

        trackUI->setOnSplitRequested(
            [this](TrackUIComponent* trackComp, double splitTime) { this->onSplitRequested(trackComp, splitTime); });

        trackUI->setOnClipSelected([this](TrackUIComponent*, ClipInstanceID clipId) {
            // Pressing a clip that is part of a multi-selection keeps the selection so it can be dragged as a
            // group; on release without a drag it collapses to this clip (resolvePendingGroupClick).
            if (clipId.isValid() && m_clipSelection.size() > 1 && m_clipSelection.contains(clipId)) {
                m_pendingGroupCollapse = clipId;
                return;
            }
            m_pendingGroupCollapse = ClipInstanceID{};
            clearClipSelection(); // a plain click replaces the selection set too (it used to linger behind the single view)
            selectClip(clipId);
            if (clipId.isValid()) {
                Log::info("TrackManagerUI: Clip selected " + clipId.toString());
                // Auto-Picking: Selecting a clip automatically loads it into the clipboard/brush
                copySelectedClip();
            }
        });
        trackUI->setOnClipSelectionAdd([this](TrackUIComponent*, ClipInstanceID clipId) {
            addToClipSelection(clipId);
            if (clipId.isValid()) {
                copySelectedClip(); // keep brush in sync with the newest pick
            }
        });

        trackUI->setOnPatternClipOpenRequested([this](PatternID patternId, double openedFromBeat) {
            if (m_onOpenPatternInPianoRoll) {
                m_onOpenPatternInPianoRoll(patternId, openedFromBeat);
            }
        });
        if (m_clipJobs.status) trackUI->setClipJobStatus(m_clipJobs.status);
        trackUI->setOnAudioClipOpenRequested([this](ClipInstanceID clipId) {
            if (m_onOpenAudioClipEditor) {
                m_onOpenAudioClipEditor(clipId);
            }
        });

        trackUI->setOnTrackSelected([this](TrackUIComponent* trackComp, TrackSelectionIntent intent) {
            this->selectTrack(trackComp, intent);
        });

        trackUI->setOnSendToAudition([this, i, laneId]() {
            // Look the lane up on the press, never keep its address: lanes live in a
            // vector, so a lane added or removed without a rebuild (Muse, an import)
            // moves them all and a kept pointer reads freed memory (#994).
            const auto* current = m_trackManager ? m_trackManager->getPlaylistModel().getLane(laneId) : nullptr;
            if (this->m_onSendToAudition && current) {
                // Lanes and mixer channels are separate domains (#761 review);
                // resolve through the shared helper so the row button and the
                // toolbar menu audition the same channel.
                const uint32_t channelIndex = this->resolveLaneToChannelIndex(current, static_cast<uint32_t>(i));
                this->m_onSendToAudition(channelIndex, current->name);
            }
        });

        // Sync zoom/scroll settings
        trackUI->setPixelsPerBeat(m_pixelsPerBeat);
        trackUI->setBeatsPerBar(m_beatsPerBar);
        trackUI->setTimelineScrollOffset(m_timelineScrollOffset);
        trackUI->setSnapSetting(m_snapSetting); // Sync snap setting for resize
        trackUI->setSnapEnabled(m_snapEnabled); // Sync master snap toggle for resize
        for (const auto& [chosenLane, target] : chosenTargets) {
            if (chosenLane == trackUI->getLaneId()) trackUI->setEditedAutomationTarget(target);
        }

        // Pass platform bridge for cursor capture (volume knob)
        trackUI->setPlatformBridge(m_window);

        // V82-T1: the lane's automation row sits directly under it when shown; when hidden, a lane that holds
        // points marks its name, and a click on the mark brings the row back.
        const bool automationShown = isAutomationLaneShown(laneId);
        const bool hasPoints = std::any_of(lane->automationCurves.begin(), lane->automationCurves.end(),
                                           [](const AutomationCurve& c) { return !c.getPoints().empty(); });
        trackUI->setHasHiddenAutomation(!automationShown && hasPoints);
        trackUI->setOnShowAutomationRequested(
            [this, laneId]() { showAutomationLane(laneId, automationLaneTarget(laneId), true); });
        trackUI->setOnEditedAutomationTargetChanged([this, laneId](AutomationTarget changed) {
            auto& view = automationLaneView(laneId);
            view.target = changed;
            view.chosen = true;
        });

        m_trackUIComponents.push_back(trackUI);
        addChild(trackUI);
        if (automationShown) {
            auto automationRow = makeAutomationRow(trackUI, automationLaneTarget(laneId));
            m_trackUIComponents.push_back(automationRow);
            addChild(automationRow);
        }
    } // Close lane loop

    std::vector<PlaylistLaneID> validLaneIds;
    validLaneIds.reserve(m_trackUIComponents.size());
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            validLaneIds.push_back(trackUI->getLaneId());
        }
    }
    const auto selectedBefore = m_trackSelection.size();
    m_trackSelection.retainOnly(validLaneIds);
    // A deleted lane leaves the model too (no stale ids). Only then: pushing on every refresh (an undo rebuilds the
    // tracks) would replace whatever surface owns the selection, e.g. selected clips, with an empty track set.
    if (m_trackSelection.size() != selectedBefore) pushTrackSelection(Aestra::Reason::Command);
    syncTrackSelectionView();

    // Deleted clips leave the selection (and the shared model) too; surviving clips stay selected.
    bool clipsPruned = false;
    if (m_selectedClipId.isValid() && !playlist.getClip(m_selectedClipId)) {
        m_selectedClipId = ClipInstanceID{};
        clipsPruned = true;
    }
    if (!m_clipSelection.empty()) {
        std::vector<ClipInstanceID> surviving;
        m_clipSelection.forEachClip([&](const ClipInstanceID& id) { if (playlist.getClip(id)) surviving.push_back(id); });
        if (surviving.size() != m_clipSelection.size()) {
            const ClipInstanceID anchor = playlist.getClip(m_clipSelection.anchor()) ? m_clipSelection.anchor()
                                          : (surviving.empty() ? ClipInstanceID{} : surviving.back());
            m_clipSelection.syncFrom(surviving, anchor);
            if (!m_selectedClipId.isValid() || !m_clipSelection.empty()) m_selectedClipId = m_clipSelection.anchor();
            clipsPruned = true;
        }
    }
    if (clipsPruned) pushClipSelection(Aestra::Reason::Command);
    // Otherwise a refresh (undo, rebuild) is not a selection gesture: redraw the selection that exists, keep the
    // multi-clip set, push nothing. (selectClip would clear the set: right for a click, wrong here.)
    for (const auto& trackUI : m_trackUIComponents) {
        if (!trackUI) continue;
        trackUI->setSelectedClipId(m_selectedClipId);
        trackUI->setSelectedClips(m_clipSelection.size() > 1 ? &m_clipSelection : nullptr);
    }

    layoutTracks();

    // Mixer strips are now refreshed by AestraContent when syncing state

    // Update scrollbar after tracks are refreshed (fixes initial glitch)
    scheduleTimelineMinimapRebuild();
    updateTimelineMinimap(0.0);

    invalidateCache(); // Invalidate cache when tracks refreshed

    // #673: rows alive across the app after this rebuild; above the rows shown means an old generation survived.
    Log::info("refreshTracks #" + std::to_string(++m_refreshCount) + ": created " +
              std::to_string(m_trackUIComponents.size()) + " TrackUIs, " +
              std::to_string(TrackUIComponent::liveInstanceCount()) + " alive");
    // The row count just changed (and with it where the folded empty-track row sits, V82-T2): place the rows now
    // rather than on the next resize, which a refresh from paint may never get.
    layoutTracks();
}

uint32_t TrackManagerUI::resolveLaneToChannelIndex(const Audio::PlaylistLane* lane, uint32_t fallbackIndex) const {
    // Lanes and mixer channels are separate domains (a lane can be
    // arrangement-only or its clips routed to any channel), so the lane index
    // is not a valid channel position (#761 review). Use the first clip's
    // mixer channel; fall back to the lane index when unresolved.
    if (!lane) {
        return fallbackIndex;
    }
    for (const auto& clip : lane->clips) {
        if (!clip.patternId.isValid()) {
            continue;
        }
        auto* pattern = m_trackManager->getPatternManager().getPattern(clip.patternId);
        if (!pattern) {
            continue;
        }
        const uint32_t channelId = pattern->getMixerChannelId();
        for (size_t c = 0; c < m_trackManager->getChannelCount(); ++c) {
            if (const auto* channel = m_trackManager->getChannel(c)) {
                if (channel->getChannelId() == channelId) {
                    return static_cast<uint32_t>(c);
                }
            }
        }
        break;
    }
    return fallbackIndex;
}

void TrackManagerUI::toggleTrackCollapsed(uint64_t trackId) {
    if (isTrackCollapsed(trackId)) {
        m_collapsedTrackIds.erase(trackId);
    } else {
        m_collapsedTrackIds.insert(trackId);
    }
    refreshTracks();
}

void TrackManagerUI::revealLane(PlaylistLaneID laneId) {
    // Phase-5: a committed take must be discoverable. Expand the owning track
    // so its lanes render, rebuild rows, then scroll the take lane into view.
    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(laneId) : nullptr;
    if (lane && lane->trackId != 0) {
        expandTrack(lane->trackId);
    }
    refreshTracks();
    // A take that fit the armed lane landed where the producer was already looking: nothing to move to. The view
    // follows only when the take overflowed onto a lane of its own, so the move says "this did not fit".
    const auto* owner = lane && m_trackManager ? m_trackManager->getTrack(lane->trackId) : nullptr;
    if (owner && owner->activeLaneId == laneId) return;
    for (size_t i = 0; i < m_trackUIComponents.size(); ++i) {
        if (m_trackUIComponents[i] && m_trackUIComponents[i]->getLaneId() == laneId) {
            // Bring the row into view only if it is not already, and by the least that does it. It used to put the row at the
            // top of the screen every time, so finishing a recording threw the whole timeline to that lane (owner,
            // 2026-10-21: "when recording on a lane it moves to that lane"; it already sits where you were looking).
            const auto layout = currentTimelineLayout();
            const TimelineRowHeights heights = rowHeights();
            const float rowTop = timelineRowTopY(layout, heights, static_cast<float>(m_trackSpacing), static_cast<int>(i), 0.0f) - layout.rows.y;
            const float rowBottom = rowTop + heights.at(i);
            const float viewHeight = layout.rows.height;
            if (rowTop < m_scrollOffset) {
                setVerticalScroll(rowTop);
            } else if (rowBottom > m_scrollOffset + viewHeight + 0.5f) {
                // No more than it takes: the rows above slide up and every other row stays where the
                // producer left it (owner, 2026-10-31: the screen is full, so move one down, do not focus the take).
                setVerticalScroll(rowBottom - viewHeight);
            }
            break;
        }
    }
}

void TrackManagerUI::onTrackSoloToggled(TrackUIComponent* soloedTrack) {
    if (!m_trackManager || !soloedTrack)
        return;

    // Playlist solos are additive. Refresh every lane because the aggregate
    // solo gate changes the dimmed/audible state of non-soloed lanes.
    for (auto& trackUI : m_trackUIComponents) {
        trackUI->updateUI();
        trackUI->repaint();
    }

    invalidateCache();
    Log::info("Playlist solo set changed (additive mode)");
}

void TrackManagerUI::onClipDeleted(TrackUIComponent* trackComp, ClipInstanceID clipId,
                                   const AestraUI::NUIPoint& rippleCenter) {
    if (!trackComp || !m_trackManager || !clipId.isValid())
        return;

    auto& playlist = m_trackManager->getPlaylistModel();
    const auto* clip = playlist.getClip(clipId);
    if (!clip)
        return;

    // Get clip bounds for animation before we delete
    AestraUI::NUIRect clipBounds = trackComp->getBounds();

    // Start delete animation
    DeleteAnimation anim;
    anim.laneId = trackComp->getLaneId();
    anim.clipId = clipId;
    anim.rippleCenter = rippleCenter;
    anim.clipBounds = clipBounds;
    anim.progress = 0.0f;
    anim.duration = 0.25f;
    m_deleteAnimations.push_back(anim);

    // Core deletion: remove from PlaylistModel using command for undo support
    auto cmd = std::make_shared<RemoveClipCommand>(playlist, clipId);
    m_trackManager->getCommandHistory().pushAndExecute(cmd);
    // m_selectedClipId is left for refreshTracks() below: it prunes the deleted clip and publishes the cleared selection

    // FL-style transport behavior: if we just cleared the last clip while playing,
    // snap back to bar 1.
    if (m_trackManager->isPlaying()) {
        if (playlist.getTotalDurationBeats() <= 1e-6) {
            m_trackManager->setPosition(0.0);
        }
    }

    refreshTracks();
    invalidateCache();
    scheduleTimelineMinimapRebuild();

    Log::info("[TrackManagerUI] Clip deleted via PlaylistModel: " + clipId.toString());
}

void TrackManagerUI::onSplitRequested(TrackUIComponent* trackComp, double splitBeat) {
    if (!trackComp || !m_trackManager)
        return;

    // Find which clip is at this beat position on this lane
    auto& playlist = m_trackManager->getPlaylistModel();
    PlaylistLaneID laneId = trackComp->getLaneId();
    auto lane = playlist.getLane(laneId);
    if (!lane)
        return;

    // Snap split position to grid
    double snappedBeat = snapBeatToGrid(splitBeat);

    ClipInstanceID targetClipId;
    for (const auto& clip : lane->clips) {
        if (snappedBeat > clip.startBeat && snappedBeat < clip.startBeat + clip.durationBeats) {
            targetClipId = clip.id;
            break;
        }
    }

    if (targetClipId.isValid()) {
        auto cmd = std::make_shared<Aestra::Audio::SplitClipCommand>(playlist, targetClipId, snappedBeat);
        m_trackManager->getCommandHistory().pushAndExecute(cmd);

        refreshTracks();
        invalidateCache();
        scheduleTimelineMinimapRebuild();
        Log::info("[TrackManagerUI] Clip split via Command at beat " + std::to_string(snappedBeat));
    }
}

void TrackManagerUI::setPlaylistVisible(bool visible) {
    m_playlistVisible = visible;
    layoutTracks();
    setDirty(true);
}

void TrackManagerUI::onAddTrackClicked() {
    addTrack(); // Add track with auto-generated name
}

TimelineLayout TrackManagerUI::currentTimelineLayout() const {
    const AestraUI::NUIRect bounds = getBounds();
    const auto& dims = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions();
    return resolveTimelineLayout(bounds.width, bounds.height, dims.trackControlsWidth);
}

void TrackManagerUI::layoutTracks() {
    AestraUI::NUIRect bounds = getBounds();

    // V8-X2b: every region and row is resolved in this component's Local space
    // (TrackManagerUILayout.h). Our bounds are window-absolute, so the single
    // conversion is localToWindow() against our own origin, here.
    const AestraUI::Layout::NUIWindowPoint origin(bounds.x, bounds.y);
    const auto toWindow = [&](const AestraUI::Layout::NUILocalRect& local) {
        return AestraUI::Layout::localToWindow(local, origin).raw();
    };
    // AESTRA_LAYOUT_TRACE=timeline records why each region and row lands where it
    // does (V8-X2b criterion 4); nullptr, and free, otherwise.
    auto* trace = AestraUI::Layout::layoutRecorderFor("timeline");
    if (trace) {
        trace->beginPass(origin);
    }
    const auto& layoutDims = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions();
    const TimelineLayout layout =
        resolveTimelineLayout(bounds.width, bounds.height, layoutDims.trackControlsWidth, trace);

    // In v3.1, panels are floating overlays and do not affect workspace viewport directly.
    // If we wanted docking, we'd subtract their space here based on external state pointers.

    // Timeline minimap: top of the time band, above the ruler, cropped to the
    // plane column so the surface never spans the toolbar corner.
    if (m_timelineMinimap) {
        m_timelineMinimap->setBounds(toWindow(layout.minimap));
        updateTimelineMinimap(0.0);
    }

    // Vertical scrollbar: right-hand gutter, below the time band.
    if (m_scrollbar) {
        m_scrollbar->setBounds(toWindow(layout.scrollbar));
        updateScrollbar();
    }

    // === V3.0 LANE LAYOUT (Two-Rect Model) ===
    // FD-14 §10: nested rows keep FULL-WIDTH bounds — the timeline grid must
    // stay globally aligned across lanes (a row-x indent would shift clip
    // snapping); nesting is expressed in the chrome instead.
    // Rows of their own height once any track was resized; the uniform stack (with its layout trace) otherwise.
    const auto rows = m_rowHeightOverrides.empty()
                          ? arrangeTimelineRows(layout, static_cast<float>(m_trackHeight),
                                                static_cast<float>(m_trackSpacing), m_trackUIComponents.size(),
                                                m_scrollOffset, trace)
                          : arrangeTimelineRows(layout, rowHeights(), static_cast<float>(m_trackSpacing),
                                                m_trackUIComponents.size(), m_scrollOffset);
    AestraUI::Layout::finishLayoutPass(trace);
    // V82-T2: the folded empty tracks take the row after the last track, the row where a drop makes a new track.
    {
        const auto withFold =
            arrangeTimelineRows(layout, rowHeights(), static_cast<float>(m_trackSpacing),
                                m_trackUIComponents.size() + 1, m_scrollOffset);
        m_foldedRowRect = withFold.empty() ? AestraUI::NUIRect{} : toWindow(withFold.back().rect);
        layoutFoldButton();
    }
    for (size_t i = 0; i < m_trackUIComponents.size(); ++i) {
        auto trackUI = m_trackUIComponents[i];
        if (!trackUI)
            continue;

        trackUI->setBounds(toWindow(rows[i].rect));
        trackUI->setVisible(m_playlistVisible);

        // Zebra Striping: Ensure index is set during layout (critical for refresh persistence)
        trackUI->setRowIndex(static_cast<int>(i));
    }

    // Panels (Mixer, Piano Roll, Sequencer) now live in OverlayLayer
    // and handle their own layout reacting to visibility changes.
}

void TrackManagerUI::updateTrackPositions() {
    layoutTracks();
}

// Pattern Playback Mode (Arsenal)
void TrackManagerUI::setPatternMode(bool enabled) {
    if (m_patternMode != enabled) {
        m_patternMode = enabled;
        setDirty(true);
        // Playhead visibility changes, but it's not cached usually.
        // But if we hide it, we need to repaint.
    }
}
// =============================================================================
// MULTI-SELECTION METHODS
// =============================================================================

void TrackManagerUI::selectTrack(TrackUIComponent* track, bool addToSelection) {
    selectTrack(track, addToSelection ? TrackSelectionIntent::Add : TrackSelectionIntent::Replace);
}

void TrackManagerUI::selectTrack(TrackUIComponent* track, TrackSelectionIntent intent) {
    if (!track)
        return;

    m_trackSelection.apply(track->getLaneId(), intent);
    syncTrackSelectionView();
    pushTrackSelection(Aestra::Reason::Click);

    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(track->getLaneId()) : nullptr;
    const std::string trackName = lane ? lane->name : "Track";
    Log::info("[TrackManagerUI] Track selection updated: " + trackName +
              " (total selected: " + std::to_string(m_trackSelection.size()) + ")");

    invalidateCache();
}

void TrackManagerUI::deselectTrack(TrackUIComponent* track) {
    if (!track)
        return;

    if (!m_trackSelection.contains(track->getLaneId()))
        return;

    m_trackSelection.apply(track->getLaneId(), TrackSelectionIntent::Toggle);
    syncTrackSelectionView();
    pushTrackSelection(Aestra::Reason::Click);
    invalidateCache();
}

void TrackManagerUI::clearSelection() {
    m_trackSelection.clear();
    syncTrackSelectionView();
    pushTrackSelection(Aestra::Reason::Click);

    Log::info("[TrackManagerUI] Cleared all track selection");
    invalidateCache();
}

bool TrackManagerUI::isTrackSelected(TrackUIComponent* track) const {
    return track && m_trackSelection.contains(track->getLaneId());
}

void TrackManagerUI::selectAllTracks() {
    std::vector<PlaylistLaneID> laneIds;
    laneIds.reserve(m_trackUIComponents.size());
    for (auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            laneIds.push_back(trackUI->getLaneId());
        }
    }
    m_trackSelection.selectAll(laneIds);
    syncTrackSelectionView();
    pushTrackSelection(Aestra::Reason::Key);

    Log::info("[TrackManagerUI] Selected all tracks (" + std::to_string(m_selectedTracks.size()) + ")");
    invalidateCache();
}

void TrackManagerUI::syncTrackSelectionView() {
    m_selectedTracks.clear();
    for (const auto& trackUI : m_trackUIComponents) {
        if (!trackUI) {
            continue;
        }
        const bool selected = m_trackSelection.contains(trackUI->getLaneId());
        trackUI->setSelected(selected);
        if (selected) {
            m_selectedTracks.insert(trackUI.get());
        }
    }
}

void TrackManagerUI::selectClip(ClipInstanceID clipId) {
    m_clipSelection.clear(); // single-select: no multi-clip set stays behind to be pushed as stale ids
    m_selectedClipId = clipId;
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            trackUI->setSelectedClipId(clipId);
            trackUI->setSelectedClips(nullptr); // single-select mode
        }
    }
    pushClipSelection(Aestra::Reason::Click);
    invalidateCache();
}

void TrackManagerUI::selectClips(const std::vector<ClipInstanceID>& clipIds, TrackSelectionIntent intent) {
    // A batched Replace must clear ONCE, then add every clip — calling
    // apply(Replace) per id would retain only the last one (#853 round 1).
    if (intent == TrackSelectionIntent::Replace) {
        m_clipSelection.clear();
    }
    for (const auto& id : clipIds) {
        m_clipSelection.apply(id,
                              intent == TrackSelectionIntent::Replace ? TrackSelectionIntent::Add : intent);
    }

    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            trackUI->setSelectedClipId(m_clipSelection.anchor());
            trackUI->setSelectedClips(&m_clipSelection);
        }
    }

    // The anchor drives legacy single-clip consumers (copy/paste, inspector).
    m_selectedClipId = m_clipSelection.anchor();
    pushClipSelection(Aestra::Reason::Click);
    invalidateCache();
}

void TrackManagerUI::selectAllClips() {
    std::vector<ClipInstanceID> ids;
    std::unordered_set<PlaylistLaneID> ownerLanes;
    if (!m_trackManager) {
        selectAllTracks();
        return;
    }
    auto& playlist = m_trackManager->getPlaylistModel();
    for (size_t li = 0; li < playlist.getLaneCount(); ++li) {
        const auto* lane = playlist.getLane(playlist.getLaneId(li));
        if (!lane || lane->clips.empty()) {
            continue;
        }
        for (const auto& clip : lane->clips) {
            ids.push_back(clip.id);
        }
        ownerLanes.insert(lane->id);
    }

    if (ids.empty()) {
        // Empty timeline keeps the old behavior — nothing to box-select.
        selectAllTracks();
        return;
    }

    m_clipSelection.selectAll(ids);
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            trackUI->setSelectedClips(&m_clipSelection);
        }
    }
    m_selectedClipId = m_clipSelection.anchor();

    // Owner direction 2026-09-19: clip selection no longer drags lane selection
    // along with it (reverses #848 cohesion). Selecting every clip says nothing
    // about which lanes are selected. (Under the one selection model, selecting clips does clear the lanes.)
    pushClipSelection(Aestra::Reason::Key);
    invalidateCache();
}

void TrackManagerUI::addToClipSelection(ClipInstanceID clipId) {
    if (!clipId.isValid()) {
        return;
    }
    m_clipSelection.apply(clipId, TrackSelectionIntent::Add);
    m_selectedClipId = m_clipSelection.anchor();
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            trackUI->setSelectedClipId(m_clipSelection.anchor());
            trackUI->setSelectedClips(&m_clipSelection);
        }
    }
    // No lane propagation: adding a clip to the selection selects that clip, not
    // the lane under it (owner direction 2026-09-19, reverses #848 cohesion).
    pushClipSelection(Aestra::Reason::Click);
    invalidateCache();
}

void TrackManagerUI::clearClipSelection() {
    m_clipSelection.clear();
    m_selectedClipId = ClipInstanceID{};
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI) {
            trackUI->setSelectedClipId(ClipInstanceID{});
            trackUI->setSelectedClips(nullptr);
        }
    }
    pushClipSelection(Aestra::Reason::Click);
}

// Selection query for looping
std::pair<double, double> TrackManagerUI::getSelectionBeatRange() const {
    // Priority 1: Ruler selection (for looping)
    if (m_hasRulerSelection) {
        double start = std::min(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat);
        double end = std::max(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat);
        return {start, end};
    }

    // Priority 2: Single selected clip
    if (m_selectedClipId.isValid() && m_trackManager) {
        const auto* clip = m_trackManager->getPlaylistModel().getClip(m_selectedClipId);
        if (clip) {
            return {clip->startBeat, clip->startBeat + clip->durationBeats};
        }
    }

    // Priority 3: Selection box / Multi-selection (future)
    // For now, if no clip is selected, return invalid range

    return {0.0, 0.0};
}

void TrackManagerUI::openTrackContextMenu(const ::AestraUI::NUIPoint& position,
                                          std::function<void()> onSendToAudition,
                                          TrackUIComponent* target) {
    if (m_activeContextMenu) {
        detachContextMenu(m_activeContextMenu);
    }

    m_activeContextMenu = std::make_shared<AestraUI::NUIContextMenu>();
    auto menu = m_activeContextMenu;
    std::shared_ptr<AestraUI::NUIContextMenuItem> deleteLaneItem; // listed last, behind a divider (P1)
    std::shared_ptr<AestraUI::NUIContextMenuItem> deleteTrackItem;
    uint32_t routingChannel = 0; // the track's mixer channel, for "Show in Routing Graph"

    TrackUIComponent* selectedTrack = target ? target : getSelectedTrackUI();
    auto* lane = selectedTrack && m_trackManager
                     ? m_trackManager->getPlaylistModel().getLane(selectedTrack->getLaneId())
                     : nullptr;
    if (lane && selectedTrack) {
        const PlaylistLaneID laneId = lane->id;
        menu->addCheckbox("Mute track", lane->muted, [this, laneId](bool muted) {
            if (auto* target = m_trackManager->getPlaylistModel().getLane(laneId)) {
                target->muted = muted;
                m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
                m_trackManager->markModified();
                for (const auto& trackUI : m_trackUIComponents) {
                    if (trackUI && trackUI->getLaneId() == laneId) trackUI->updateUI();
                }
                invalidateCache();
            }
        });
        menu->addCheckbox("Solo track", lane->solo, [this, laneId](bool soloed) {
            if (auto* target = m_trackManager->getPlaylistModel().getLane(laneId)) {
                target->solo = soloed;
                m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
                m_trackManager->markModified();
                for (const auto& trackUI : m_trackUIComponents) {
                    if (trackUI && trackUI->getLaneId() == laneId) {
                        onTrackSoloToggled(trackUI.get());
                        break;
                    }
                }
            }
        });
        menu->addSeparator();

        // V8-A3 / V82-T1: choose what this lane's automation edits. Choosing opens its automation row under
        // the track (other tracks stay as they are); the curve itself is created by its first point.
        for (const auto& [label, target] : {std::pair{"Automate Volume", AutomationTarget::Volume},
                                            std::pair{"Automate Pan", AutomationTarget::Pan}}) {
            const bool current = isAutomationLaneShown(laneId) && automationLaneTarget(laneId) == target;
            menu->addRadioItem(label, "automationTarget", current, [this, laneId, target = target]() {
                showAutomationLane(laneId, target);
                invalidateCache();
            });
        }
        menu->addSeparator();

        auto withIcon = [&menu](const char* label, std::shared_ptr<AestraUI::NUIIcon> icon, std::function<void()> fn) {
            auto item = std::make_shared<AestraUI::NUIContextMenuItem>(label);
            item->setIconObject(std::move(icon));
            item->setOnClick(std::move(fn));
            menu->addItem(item);
        };
        // The menu outlives its row: rebuilds run from paint while it is open, so find the lane's row on the click (#994).
        withIcon("Rename Track", AestraUI::MenuIcons::rename(), [this, laneId]() {
            for (const auto& row : m_trackUIComponents)
                if (row && row->getLaneId() == laneId) return beginTrackRename(row.get());
        });
        if (lane->trackId != 0)
            withIcon("Duplicate Track", AestraUI::MenuIcons::duplicate(), [this, laneId]() {
                auto cmd = std::make_shared<DuplicateTrackCommand>(*m_trackManager, laneId);
                m_trackManager->getCommandHistory().pushAndExecute(cmd);
                refreshTracks();
                invalidateCache();
                scheduleTimelineMinimapRebuild();
                if (cmd->newHeadLane().isValid()) revealLane(cmd->newHeadLane());
            });
        // Reorder: the row swaps with its neighbour and the track's lanes travel with it (one undo step).
        std::vector<PlaylistLaneID> shown; // rows the timeline shows: a move steps over folded empty tracks
        for (const auto& row : m_trackUIComponents)
            if (row) shown.push_back(row->getLaneId());
        for (const auto& [label, dir] : {std::pair{"Move Track Up", -1}, std::pair{"Move Track Down", 1}}) {
            auto item = std::make_shared<AestraUI::NUIContextMenuItem>(label);
            item->setIconObject(dir < 0 ? AestraUI::MenuIcons::moveUp() : AestraUI::MenuIcons::moveDown());
            item->setEnabled(MoveTrackCommand::canMove(*m_trackManager, laneId, dir, shown));
            item->setOnClick([this, laneId, dir = dir, shown]() {
                m_trackManager->getCommandHistory().pushAndExecute(
                    std::make_shared<MoveTrackCommand>(*m_trackManager, laneId, dir, shown));
                refreshTracks();
                invalidateCache();
                scheduleTimelineMinimapRebuild();
            });
            menu->addItem(item);
        }
        menu->addSeparator();

        // FD-14 phase-5: take lanes accumulate with no escape hatch. Only the
        // LAST owned lane is protected — a track must keep at least one lane;
        // unowned lanes are always deletable.
        const uint64_t owningTrackId = lane->trackId;
        const auto* owningTrack = owningTrackId != 0 ? m_trackManager->getTrack(owningTrackId) : nullptr;
        const bool deletable = owningTrack == nullptr || owningTrack->laneIds.size() > 1;
        if (owningTrack) routingChannel = owningTrack->channelId;
        deleteLaneItem = std::make_shared<AestraUI::NUIContextMenuItem>("Delete lane");
        deleteLaneItem->setDestructive(true);
        deleteLaneItem->setIconObject(AestraUI::MenuIcons::trash());
        deleteLaneItem->setEnabled(deletable);
        deleteLaneItem->setOnClick([this, laneId]() { deleteLane(laneId); });
        deleteTrackItem = std::make_shared<AestraUI::NUIContextMenuItem>("Delete track");
        deleteTrackItem->setDestructive(true);
        deleteTrackItem->setIconObject(AestraUI::MenuIcons::trash());
        deleteTrackItem->setOnClick([this, laneId]() { deleteTrack(laneId); });
    }

    {
        auto send = std::make_shared<AestraUI::NUIContextMenuItem>("Send track to Audition");
        send->setIconObject(AestraUI::MenuIcons::listen());
        send->setOnClick([onSendToAudition]() {
            if (onSendToAudition)
                onSendToAudition();
        });
        menu->addItem(send);
    }
    addSendSelectionToAudition(*menu);
    if (routingChannel != 0 && m_onShowRoutingGraph)
    {
        auto show = std::make_shared<AestraUI::NUIContextMenuItem>("Show in Routing Graph");
        show->setIconObject(AestraUI::MenuIcons::routing());
        show->setOnClick([this, routingChannel]() { m_onShowRoutingGraph(routingChannel); });
        menu->addItem(show);
    }
    menu->addSeparator();
    auto selectAllItem = std::make_shared<AestraUI::NUIContextMenuItem>("Select all clips");
    selectAllItem->setShortcut("Ctrl+A");
    selectAllItem->setIconObject(AestraUI::MenuIcons::selectAll());
    // Same command as the Ctrl+A keybinding (#848): selects all clips, with
    // the track-row fallback applying on an empty timeline.
    selectAllItem->setOnClick([this]() { selectAllClips(); });
    menu->addItem(selectAllItem);
    if (deleteLaneItem) {
        menu->addSeparator();
        menu->addItem(deleteLaneItem);
        if (deleteTrackItem) menu->addItem(deleteTrackItem);
    }

    attachAndShowContextMenu(this, menu, position);
}

void TrackManagerUI::addSendSelectionToAudition(AestraUI::NUIContextMenu& menu) {
    if (!m_hasRulerSelection || !m_onSendSelectionToAudition) return;
    menu.addItem("Send selection to Audition", [this]() {
        if (m_onSendSelectionToAudition) m_onSendSelectionToAudition(m_loopStartBeat, m_loopEndBeat);
    });
}

void TrackManagerUI::beginTrackRename(TrackUIComponent* row) {
    if (!row || !m_trackManager) return;
    const PlaylistLaneID laneId = row->getLaneId();
    const auto* lane = m_trackManager->getPlaylistModel().getLane(laneId);
    const auto* track = lane && lane->trackId != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr;
    const auto* head = track && !track->laneIds.empty() ? m_trackManager->getPlaylistModel().getLane(track->laneIds.front()) : lane;
    if (!head) return;
    AestraUI::NUIRect field = row->getNameBounds();
    // Room to type, but bounded by the row: it stops 6 px before the M/S/R keys instead of covering them (owner,
    // 13 Dec 2026). The old minimum of 120 px ran over M on a normal-width header.
    const float limit = row->getControlsLeftEdge() - 6.0f - field.x;
    field.width = std::max(field.width, std::min(120.0f, limit));
    field.height = std::max(field.height, 22.0f);
    m_trackRename.begin(field, head->name, [this, laneId](const std::string& name) {
        auto cmd = RenameCommand::forTrack(*m_trackManager, laneId, name);
        if (cmd->empty()) return;
        m_trackManager->getCommandHistory().pushAndExecute(cmd);
        refreshTracks();
        invalidateCache();
    }, [this]() { repaint(); });
}

void TrackManagerUI::deleteTrack(PlaylistLaneID rowLane) {
    if (!m_trackManager) return;
    const auto executeDelete = [this, rowLane]() {
        m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<RemoveTrackCommand>(*m_trackManager, rowLane));
        refreshTracks();
        invalidateCache();
        scheduleTimelineMinimapRebuild();
    };
    // A track that still holds clips is asked about first, as a lane is; an empty one just goes.
    const size_t clips = RemoveTrackCommand::clipCount(*m_trackManager, rowLane);
    if (clips > 0 && m_onConfirmDialogRequest) {
        m_onConfirmDialogRequest("Delete Track",
                                 "This track holds " + std::to_string(clips) + (clips == 1 ? " clip" : " clips") +
                                     ". Deleting it removes them, its lanes and its mixer channel. This can be undone.",
                                 "Delete Track", [executeDelete](bool confirmed) {
                                     if (confirmed) executeDelete();
                                 });
        return;
    }
    executeDelete();
}

void TrackManagerUI::deleteLane(PlaylistLaneID laneId) {
    if (!m_trackManager) {
        return;
    }
    const auto* lane = m_trackManager->getPlaylistModel().getLane(laneId);
    if (!lane) {
        return;
    }
    const auto* track = lane->trackId != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr;
    if (track && track->laneIds.size() <= 1) {
        return;
    }
    const auto executeDelete = [this, laneId]() {
        m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<DeleteLaneCommand>(*m_trackManager, laneId));
        refreshTracks();
        invalidateCache();
        scheduleTimelineMinimapRebuild();
    };

    // Deleting a lane that still holds clips is destructive: ask first when a
    // dialog channel is wired. Headless callers without one proceed directly.
    if (!lane->clips.empty() && m_onConfirmDialogRequest) {
        m_onConfirmDialogRequest(
            "Delete Lane",
            "This lane still contains " + std::to_string(lane->clips.size()) +
                (lane->clips.size() == 1 ? " clip" : " clips") +
                ". Deleting the lane removes them. This can be undone.",
            "Delete Lane", [executeDelete](bool confirmed) {
                if (confirmed) {
                    executeDelete();
                }
            });
        return;
    }
    executeDelete();
}

} // namespace Audio
} // namespace Aestra
