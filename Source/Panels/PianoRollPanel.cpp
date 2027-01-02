// © 2025 Aestra Studios – All Rights Reserved. Licensed for personal & educational use only.
#include "PianoRollPanel.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "Playback/PlaybackContextController.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "AudioEngine.h"
#include "AudioCommandQueue.h"
#include "PatternManager.h"
#include "Models/EditingUnit.h"
#include "Commands/AddNoteCommand.h"
#include "Commands/RemoveNoteCommand.h"
#include "Commands/MoveNoteCommand.h"
#include "Commands/ResizeNoteCommand.h"
#include "Commands/UpdateNoteCommand.h"
#include "Commands/NoteDiff.h"
#include "Commands/CommandHistory.h"
#include "Commands/CommandTransaction.h"
#include "Commands/SetPatternLengthCommand.h"
#include "Commands/GrowClipToNote.h"
#include "Commands/TrimClipCommand.h"
#include "Commands/SoloOnlyUnitCommand.h"
#include "../AestraCore/include/AestraLog.h"
#include "Music/ScaleContext.h"
#include "Harmony/HarmonyAnalysis.h"
#include "Harmony/HarmonyGather.h"
#include "PianoRollHarmonyNotes.h"
#include <cmath>
#include <unordered_map>
#include <random>
#include <algorithm>
#include <limits>
#include <utility>

using namespace Aestra::Audio;

namespace {
// Round pattern length up to whole bars of the CURRENT time signature,
// minimum one bar. (Was hardcoded 2 bars of 4/4 = 8 beats, which both locked
// non-4/4 signatures out and forced a 2-bar minimum.)
double quantizePatternLengthBeats(double contentEndBeat, int beatsPerBar) {
    const double barBeats = static_cast<double>(std::max(1, beatsPerBar));
    const double safeContentEnd = std::max(0.0, contentEndBeat);
    // Note times are floats: a note that ends on the bar line can end a hair past it, which is not another bar.
    constexpr double kHairBeats = 1.0e-3;
    const double barsNeeded = std::max(1.0, std::ceil((safeContentEnd - kHairBeats) / barBeats));
    return barsNeeded * barBeats;
}
// Space reserved left of the tool strip for the "PIANO ROLL" title on the panel shell.
constexpr float kPianoRollTitleZoneWidth = 96.0f;
} // namespace

PianoRollPanel::PianoRollPanel(std::shared_ptr<TrackManager> trackManager)
    : WindowPanel("PIANO ROLL")
    , m_trackManager(trackManager)
    , m_currentPatternId(0)  // Initialize as invalid
{
    setKeyOwnerRole(WorkspaceFocusModel::KeyOwner::PianoRoll); // its header carries the key-owner tick while it owns the keys
    // Create piano roll view
    m_pianoRoll = std::make_shared<AestraUI::PianoRollView>();
    m_pianoRoll->setLocalMinimapVisible(true); // the overview strip stays (owner, 31 Oct), above the chord ruler
    m_pianoRoll->setBeatsPerBar(4);
    m_pianoRoll->setPixelsPerBeat(66.0f); // FD-63 board: four bars across a 1366 px screen
    
    // Start with empty notes (will load when pattern is opened)
    m_pianoRoll->setNotes({});
    m_pianoRoll->setOnNotesChanged([this](const std::vector<AestraUI::MidiNote>&) {
        savePattern();
    });
    m_pianoRoll->setOnHarmonyContextChanged([this](int rootKey, AestraUI::ScaleType scaleType, bool snapToScale) {
        if (!m_trackManager || !m_currentPatternId.isValid()) return;

        ScaleContext context;
        context.rootKey = clampRootKey(rootKey);
        context.scaleKind = static_cast<ScaleKind>(static_cast<int>(scaleType));
        context.snapToScale = snapToScale;

        auto& patternManager = m_trackManager->getPatternManager();
        const auto* pattern = patternManager.getPattern(m_currentPatternId);
        if (!pattern || !pattern->isMidi()) return;

        std::optional<ScaleContext> desired;
        assignScaleContextOverride(desired, context);
        const bool unchanged = (!desired && !pattern->scaleOverride) ||
                               (desired && pattern->scaleOverride &&
                                desired->rootKey == pattern->scaleOverride->rootKey &&
                                desired->scaleKind == pattern->scaleOverride->scaleKind &&
                                desired->snapToScale == pattern->scaleOverride->snapToScale);
        if (unchanged) return;

        patternManager.applyPatch(m_currentPatternId, [desired](PatternSource& mutablePattern) {
            mutablePattern.scaleOverride = desired;
        });
        if (m_onPatternEdited) {
            m_onPatternEdited(m_currentPatternId);
        }
    });
    m_pianoRoll->setPatternLengthBeats(m_patternDurationBeats);
    m_pianoRoll->setOnAdjustPatternLength([this](int barsDelta) {
        adjustPatternLengthBars(barsDelta);
    });
    m_pianoRoll->setOnPatternChoiceSelected([this](int patternValue) {
        if (patternValue < 0) {
            return;
        }
        choosePattern(PatternID(static_cast<uint64_t>(patternValue)));
    });

    m_pianoRoll->setOnUnitChoiceSelected([this](int unitValue) {
        if (unitValue <= 0 || !m_trackManager) {
            return;
        }
        chooseUnit(static_cast<UnitID>(unitValue));
    });
    m_pianoRoll->setOnSoloToggled([this]() { toggleSolo(); });
    m_pianoRoll->setOnGhostNoteOpened([this](uint64_t patternId, uint64_t unitId) {
        choosePattern(PatternID(patternId)); // nothing to do when it is another sound in this pattern
        chooseUnit(static_cast<UnitID>(unitId));
    });

    // Setup playback state check and note preview
    m_pianoRoll->setIsPlayingCallback([this]() {
        return m_trackManager && m_trackManager->isPlaying();
    });
    // Follow-playhead is opt-in (0.7.0 triage): the playhead always moves,
    // the viewport tracks only when enabled; "Center on playhead" jumps once.
    m_pianoRoll->setOnFollowPlayheadChanged([this](bool on) {
        m_followPlayhead = on;
    });
    m_pianoRoll->setOnCenterOnPlayhead([this]() {
        m_pianoRoll->centerOnPlayhead();
    });
    connectMuse();
    m_pianoRoll->setOnPreviewNote([this](int pitch, int velocity) {
        if (m_trackManager && m_trackManager->isPlaying()) return;
        if (m_audioEngine && m_editingUnitId != 0) {
            AudioQueueCommand cmd;
            cmd.type = AudioQueueCommandType::AuditionUnit;
            cmd.trackIndex = static_cast<uint32_t>(m_editingUnitId);
            cmd.value1 = static_cast<float>(pitch);
            // The engine expects value2 normalized 0..1 (it scales by 127 and
            // clamps to [1,127]); raw MIDI velocity here pinned every audition
            // to full velocity.
            cmd.value2 = static_cast<float>(velocity) / 127.0f;
            cmd.samplePos = 0;
            m_audioEngine->commandQueue().push(cmd);
        }
    });
    // Ruler loop zone (SPEC 3 §5.2): pattern playback loops only that range of this pattern;
    // in song mode the same zone loops the song, in the clip being edited. The timeline loop
    // the zone replaces is saved here and restored when the zone clears, so drawing a zone in
    // the editor never silently destroys the loop set on the timeline.
    m_pianoRoll->setOnLoopZoneChanged([this](std::optional<std::pair<double, double>> zone) {
        if (!m_trackManager || !m_currentPatternId.isValid())
            return;
        if (!zone) {
            // Clearing the zone hands the timeline its loop back in ANY mode (a zone drawn in
            // song mode, cleared from the Arsenal, must not strand the saved state). Restoring
            // writes only the timeline region; an active pattern override stays effective.
            restoreSavedTimelineLoop();
        } else if (!onPatternClock() && m_playbackContext) {
            const double hint = m_trackManager->getPlaylistModel().secondsToBeats(m_trackManager->getPosition());
            const std::optional<double> lastHint = m_lastArrangementBeatInPattern >= 0.0
                                                       ? std::optional<double>(m_lastArrangementBeatInPattern)
                                                       : std::nullopt;
            const auto instances = mappingInstances();
            if (const auto song = Aestra::Audio::arrangementLoopZoneBeatAt(instances, m_currentPatternId, zone->first,
                                                                           zone->second, hint, lastHint,
                                                                           openedClipBeat(instances))) {
                // Snapshot the loop this zone replaces — unless a snapshot is already held
                // AND the loop still is ours, in which case a redraw of the zone keeps the
                // original. If the timeline loop changed under us (its own ruler wrote a
                // new range), that newer loop is what clearing must restore.
                if (!m_hasSavedTimelineLoop || !timelineLoopIsInstalledZone()) {
                    saveCurrentTimelineLoop();
                }
                m_installedSongLoopStart = song->first;
                m_installedSongLoopEnd = song->second;
                m_playbackContext->setTimelineLoopZone(song->first, song->second);
            }
        }
        if (!m_playbackContext)
            return;
        std::optional<TrackManager::ArsenalLoopZone> arsenalZone;
        if (zone) {
            arsenalZone = TrackManager::ArsenalLoopZone{m_currentPatternId, zone->first, zone->second};
        }
        double patternLength = 8.0;
        if (auto* pattern = m_trackManager->getPatternManager().getPattern(m_currentPatternId)) {
            patternLength = std::max(0.25, pattern->lengthBeats);
        }
        m_playbackContext->setArsenalLoopZone(m_currentPatternId, arsenalZone, patternLength);
    });
    m_pianoRoll->setOnPlayheadScrubbed([this](double beat, bool active) {
        if (!m_trackManager) return;

        m_trackManager->setUserScrubbing(active);
        m_heldScrubBeat.reset();
        double positionSeconds = 0.0;
        bool applyScrub = true;
        if (onPatternClock()) {
            if (m_playbackContext) m_playbackContext->setArsenalCue(beat); // Stop comes back here
            const double bpm = std::max(1.0, m_trackManager->getTimelineClock().getCurrentTempo());
            // Inside a loop zone the transport runs from the zone's start (beat 0 = zone start):
            // the zone this playback was scheduled with, or, stopped, the one the next play uses.
            double transportBeat = beat;
            const auto zone = m_trackManager->isPlaying() ? m_trackManager->scheduledArsenalLoopZone()
                                                          : m_trackManager->activeArsenalLoopZone(m_currentPatternId);
            if (zone) {
                transportBeat = std::clamp(beat - zone->startBeat, 0.0, zone->endBeat - zone->startBeat);
            }
            positionSeconds = transportBeat * (60.0 / bpm);
        } else if (const auto songBeat = arrangementBeatForLocal(beat)) {
            // `beat` is pattern-local (the editor's axis): land it inside the clip being
            // edited. Feeding the local beat to the playlist clock sent the song to the
            // pattern's first beats — where this pattern may not play at all, so the
            // editor playhead vanished and the scrub looked like it did nothing.
            positionSeconds = m_trackManager->getPlaylistModel().beatToSeconds(*songBeat);
            m_lastArrangementBeatInPattern = *songBeat;
            if (active) m_heldScrubBeat = beat;
        } else {
            // No clip of this pattern to land in: leave the song position alone. The toast
            // fires once, on release, not on every drag motion.
            applyScrub = false;
            if (!active && m_onShowToast) {
                m_onShowToast("This pattern isn't on the timeline");
            }
        }
        if (!applyScrub)
            return;
        positionSeconds = std::max(0.0, positionSeconds);

        m_trackManager->setPosition(positionSeconds);
        m_trackManager->setPlayStartPosition(positionSeconds);
        if (m_audioEngine && !m_trackManager->isPlaying()) { // playing, the app's ScrubSeek moves it
            const uint32_t sampleRate = m_audioEngine->getSampleRate();
            const uint64_t samplePosition = static_cast<uint64_t>(positionSeconds * sampleRate);
            m_audioEngine->setGlobalSamplePos(samplePosition);
        }
    });

    // Wire CommandHistory state-changed callback to reload pattern into UI on undo/redo.
    // savePattern() sets m_applyingUndoRedo while it pushes its own commands, so a
    // state change with that flag already set is our own save in progress — the UI
    // already reflects the edit, and reloading would rebuild every note with
    // selected=false, wiping the user's selection after the first committed edit.
    // Only reload when the state change came from outside (undo/redo elsewhere).
    if (m_trackManager) {
        m_trackManager->getCommandHistory().addOnStateChanged([this]() {
            if (!m_currentPatternId.isValid()) return;
            if (m_applyingUndoRedo) return;
            m_applyingUndoRedo = true;
            loadPattern(m_currentPatternId);
            m_applyingUndoRedo = false;
        });
    }

    setContent(m_pianoRoll);

    // The tool strip moves into the title bar (owner direction 2026-09-19). The
    // panel used to stack a mostly-empty 28px title bar on top of a 42px
    // toolbar; sharing one row hands that band back to the editing canvas, which
    // is the thing the piano roll is actually for.
    //
    // The title stays the bare "PIANO ROLL": the pattern name it used to append
    // is already shown by the Pattern dropdown now sitting a few pixels to its
    // right, and repeating it would cost width the strip needs.
    if (auto toolbar = m_pianoRoll->detachToolbarForHost()) {
        toolbar->setHostedInTitleBar(true);
        // Same panel shell as the rest of the floating panels; the tool strip is its 40 px header row.
        setTitleBarAccessory(toolbar, 32.0f, kPianoRollTitleZoneWidth);
    }
}

void PianoRollPanel::setPlatformBridge(AestraUI::NUIPlatformBridge* bridge) {
    if (m_pianoRoll) m_pianoRoll->setPlatformBridge(bridge);
}

bool PianoRollPanel::handleKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_pianoRoll) return false;
    return m_pianoRoll->onKeyEvent(event);
}

bool PianoRollPanel::onPatternClock() const {
    return m_playbackContext ? m_playbackContext->onPatternClock() : m_trackManager && m_trackManager->isPatternMode();
}

std::vector<MidiClipPlaybackInstance> PianoRollPanel::mappingInstances() const {
    if (!m_trackManager)
        return {};
    // While the song plays, resolve against what the scheduler was given (the display path's
    // rule): a clip mid-drag still sounds where it was scheduled.
    // Stopped, the scheduled set is stale or empty, so resolve against the model.
    if (m_trackManager->isPlaying() && !m_trackManager->isPatternMode()) {
        return m_trackManager->getScheduledTimelineInstances();
    }
    return m_trackManager->getPlaylistModel().collectMidiClipInstances(m_trackManager->getPatternManager());
}

std::optional<double> PianoRollPanel::arrangementBeatForLocal(double localBeat) const {
    if (!m_trackManager || !m_currentPatternId.isValid())
        return std::nullopt;
    const double hint = m_trackManager->getPlaylistModel().secondsToBeats(m_trackManager->getPosition());
    const std::optional<double> lastHint =
        m_lastArrangementBeatInPattern >= 0.0 ? std::optional<double>(m_lastArrangementBeatInPattern) : std::nullopt;
    const auto instances = mappingInstances();
    return Aestra::Audio::arrangementBeatForPatternBeat(instances, m_currentPatternId, localBeat, hint, lastHint,
                                                        openedClipBeat(instances));
}

// The clip the editor was opened from. Opened another way (F7, the pattern menu) no clip was named: the one nearest the
// song's playhead, so the ruler still moves the song.
std::optional<double> PianoRollPanel::openedClipBeat(const std::vector<MidiClipPlaybackInstance>& instances) const {
    if (m_openedFromArrangementBeat &&
        Aestra::Audio::patternInstanceForHint(instances, m_currentPatternId, *m_openedFromArrangementBeat))
        return m_openedFromArrangementBeat;
    const double now = m_trackManager->getPlaylistModel().secondsToBeats(m_trackManager->getPosition());
    std::optional<double> nearest;
    double nearestGap = 0.0;
    for (const auto& clip : instances) {
        if (clip.patternId != m_currentPatternId) continue;
        const double gap = std::max({0.0, clip.startBeat - now, now - clip.endBeat()});
        if (nearest && gap >= nearestGap) continue;
        nearest = clip.startBeat;
        nearestGap = gap;
    }
    return nearest;
}

bool PianoRollPanel::timelineLoopIsInstalledZone() const {
    if (!m_playbackContext)
        return false;
    const auto now = m_playbackContext->timelineLoopZone();
    return now.enabled && std::abs(now.startBeat - m_installedSongLoopStart) < 1e-9 &&
           std::abs(now.endBeat - m_installedSongLoopEnd) < 1e-9;
}

void PianoRollPanel::saveCurrentTimelineLoop() {
    if (!m_playbackContext)
        return;
    const auto saved = m_playbackContext->timelineLoopZone();
    m_savedTimelineLoopStart = saved.startBeat;
    m_savedTimelineLoopEnd = saved.endBeat;
    m_savedTimelineLoopEnabled = saved.enabled;
    m_hasSavedTimelineLoop = true;
}

void PianoRollPanel::restoreSavedTimelineLoop() {
    if (!m_hasSavedTimelineLoop || !m_playbackContext)
        return;
    // Restore only if the loop still is the one this zone installed: a newer timeline edit
    // (the timeline ruler writing its own range) since then wins over our snapshot.
    if (timelineLoopIsInstalledZone()) {
        m_playbackContext->setTimelineLoopZone(PlaybackContextController::TimelineLoopZone{
            m_savedTimelineLoopStart, m_savedTimelineLoopEnd, m_savedTimelineLoopEnabled});
    }
    m_hasSavedTimelineLoop = false;
}

void PianoRollPanel::setPixelsPerBeat(float ppb) {
    if (m_pianoRoll) {
        m_pianoRoll->setPixelsPerBeat(ppb);
    }
}

int PianoRollPanel::beatsPerBar() const {
    return m_trackManager ? m_trackManager->getTimelineClock().getBeatsPerBar() : 4;
}

void PianoRollPanel::setBeatsPerBar(int bpb) {
    if (m_pianoRoll) {
        m_pianoRoll->setBeatsPerBar(bpb);
    }
}

void PianoRollPanel::applyHarmonyContextEdit(int rootKey, AestraUI::ScaleType scaleType, bool snapToScale) {
    if (m_pianoRoll) {
        m_pianoRoll->applyHarmonyContextEdit(rootKey, scaleType, snapToScale);
    }
}

ScaleContext PianoRollPanel::getHarmonyContext() const {
    ScaleContext context;
    if (m_pianoRoll) {
        context.rootKey = m_pianoRoll->getRootKey();
        context.scaleKind = static_cast<ScaleKind>(static_cast<int>(m_pianoRoll->getScaleType()));
        context.snapToScale = m_pianoRoll->getSnapToScale();
    }
    return context;
}

void PianoRollPanel::onResize(int width, int height) {
    WindowPanel::onResize(width, height);
}

void PianoRollPanel::chooseUnit(UnitID unitId) {
    if (!m_trackManager || unitId == m_editingUnitId || !m_trackManager->getUnitManager().getUnit(unitId)) return;
    setEditingUnit(unitId);
    // Let the rest of the app follow the switch (Arsenal selection, hardware
    // MIDI + musical-typing target) via the same choke point Arsenal uses.
    if (m_onEditingUnitChanged) m_onEditingUnitChanged(unitId);
}

bool PianoRollPanel::isUnitSoloed() const {
    return m_trackManager && m_editingUnitId != 0 && isOnlySolo(m_trackManager->getUnitManager(), m_editingUnitId);
}

void PianoRollPanel::toggleSolo() {
    if (!m_trackManager) return;
    auto& units = m_trackManager->getUnitManager();
    if (!units.getUnit(m_editingUnitId)) return;
    const bool on = !isUnitSoloed();
    m_applyingUndoRedo = true; // own push, and no note changed: a reload would drop the selection
    m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<SoloOnlyUnitCommand>(units, on ? m_editingUnitId : 0));
    m_applyingUndoRedo = false;
    m_pianoRoll->setUnitSoloed(on);
}

void PianoRollPanel::moveSoloTo(UnitID unitId) {
    auto& units = m_trackManager->getUnitManager();
    auto session = units.soloSession();
    if (!session.follows) return;
    if (units.getUnit(unitId) && session.unit == m_editingUnitId && isUnitSoloed()) return soloOnly(units, unitId);
    session.follows = false; // no unit to go to, or the solo is on one that was not on screen
    units.setSoloSession(session);
}

void PianoRollPanel::choosePattern(PatternID patternId) {
    if (!m_trackManager || !patternId.isValid() || patternId == m_currentPatternId) return;
    savePattern();
    // Never a unit the rack no longer has, or new notes would be written under it and play nothing.
    const UnitID resolvedUnitId = editingUnitForPattern(
        m_trackManager->getUnitManager(), m_trackManager->getPatternManager().getPattern(patternId), patternId);
    if (resolvedUnitId != 0 && resolvedUnitId != m_editingUnitId) {
        setEditingUnit(resolvedUnitId);
    }
    loadPattern(patternId);
    // What is on screen is what plays: the Arsenal and the engine follow the menu.
    if (m_currentPatternId == patternId && m_onPatternChosen) m_onPatternChosen(patternId);
}

void PianoRollPanel::loadPattern(PatternID patternId) {
    if (!m_trackManager || !patternId.isValid()) return;
    
    auto& pm = m_trackManager->getPatternManager();
    auto pattern = pm.getPattern(patternId);
    
    if (pattern && pattern->isMidi()) {
        // The loop zone belongs to the pattern it was drawn on: switching patterns ends it.
        // TrackManager also scopes it to that pattern, so this keeps the ruler honest; the old
        // pattern's length is passed because that is the loop the cleared zone was shaping.
        const bool switchedPattern = m_currentPatternId != patternId;
        if (switchedPattern && m_pianoRoll->getLoopZone()) {
            m_pianoRoll->setLoopZone(std::nullopt);
            // A song-mode zone held the timeline loop: switching patterns ends the zone
            // (the setLoopZone above does not notify), so hand the timeline its loop back.
            restoreSavedTimelineLoop();
            if (m_playbackContext) {
                double oldLength = std::max(0.25, pattern->lengthBeats);
                if (auto* oldPattern = pm.getPattern(m_currentPatternId)) {
                    oldLength = std::max(0.25, oldPattern->lengthBeats);
                }
                m_playbackContext->setArsenalLoopZone(m_currentPatternId, std::nullopt, oldLength);
            }
        }
        if (m_currentPatternId != patternId) {
            m_lastEditTransaction.reset(); // a continuing edit never spans patterns
            m_lastArrangementBeatInPattern = -1.0; // scrub hints belong to the pattern they were in
            m_openedFromArrangementBeat.reset();   // re-set by the opener right after this load
        }
        m_currentPatternId = patternId;

        // Load scale context if present
        if (pattern->scaleOverride.has_value()) {
            const auto& ctx = pattern->scaleOverride.value();
            m_pianoRoll->setScale(ctx.rootKey, static_cast<AestraUI::ScaleType>(static_cast<int>(ctx.scaleKind)));
            m_pianoRoll->setSnapToScale(ctx.snapToScale);
        } else {
            m_pianoRoll->setScale(0, AestraUI::ScaleType::Chromatic);
            m_pianoRoll->setSnapToScale(m_snapNewPatternsToScale);
        }

        // Convert backend notes to UI notes. Only the editing unit's notes are
        // editable in the roll; other units' notes are stashed and rendered as
        // colored unit ghosts (and merged back untouched on save), so switching
        // the unit dropdown visibly switches what you're editing.
        const auto& midiPayload = std::get<MidiPayload>(pattern->payload);
        std::vector<AestraUI::MidiNote> uiNotes;
        m_otherUnitNotes.clear();
        const bool filterByUnit = m_editingUnitId != 0;

        for (const auto& vn : midiPayload.notes) {
            if (filterByUnit && vn.unitId != 0 && vn.unitId != m_editingUnitId) {
                m_otherUnitNotes.push_back(vn);
                continue;
            }
            AestraUI::MidiNote uiNote;
            uiNote.pitch = vn.pitch;
            uiNote.startBeat = vn.startBeat;
            uiNote.durationBeats = vn.durationBeats;
            uiNote.velocity = vn.velocity;
            uiNote.pan = vn.pan;
            uiNote.chance = vn.chance;
            uiNote.ratchet = vn.ratchet;
            uiNote.unitId = vn.unitId;
            uiNote.selected = false;
            uiNote.isDeleted = false;
            uiNotes.push_back(uiNote);
        }
        
        std::string sourceLabel = pattern->name;
        if (m_editingUnitId != 0) {
            if (const auto* unit = m_trackManager->getUnitManager().getUnit(m_editingUnitId)) {
                if (!unit->name.empty()) {
                    sourceLabel += " • " + unit->name;
                }
            }
        }

        m_pianoRoll->setDefaultUnitId(m_editingUnitId);
        m_pianoRoll->setPansNotesTogether([this] {
            const auto plugin = m_trackManager ? m_trackManager->getUnitManager().getUnitPlugin(m_editingUnitId) : nullptr;
            return plugin && plugin->pansNotesTogether();
        });
        m_pianoRoll->setNotes(uiNotes);
        refreshHarmony();
        if (switchedPattern) m_pianoRoll->frameNotesVertically(); // FD-63: open on the notes, not a fixed octave
        // Opening is not an edit: show the stored length (at least a bar, as savePattern's no-edit path
        // does) and never write it. Growing it here to fit a note's tail changed what was playing (an 808
        // rang on past the loop end) and, mid-play, made the scheduler replan: the "refresh" heard on open.
        // A real note edit still grows the pattern to fit (savePattern).
        m_patternDurationBeats = std::max(static_cast<double>(beatsPerBar()), pattern->lengthBeats);
        if (switchedPattern) m_pianoRoll->forgetScrollRoom(); // after setNotes, which still measures the old length
        m_pianoRoll->setPatternLengthBeats(m_patternDurationBeats);
        m_pianoRoll->setTotalDurationBeats(m_patternDurationBeats);
        m_pianoRoll->setPatternName(sourceLabel);
        rebuildPatternSwitcher();
        // Title stays bare: the Pattern dropdown in the title bar shows which
        // pattern this is, and duplicating it would crowd the strip.
        (void)pattern;

        // Capture note state for undo/redo diff detection
        m_notesBeforeEdit = midiPayload.notes;

        Log::info("[PianoRollPanel] Loaded pattern " + std::to_string(patternId.value) +
                  " with " + std::to_string(uiNotes.size()) + " notes");
    }
}

void PianoRollPanel::savePattern() {
    if (!m_trackManager || !m_currentPatternId.isValid()) return;

    // Guard: skip if we're applying undo/redo (reload triggered by CommandHistory callback)
    if (m_applyingUndoRedo) return;

    auto& pm = m_trackManager->getPatternManager();
    auto& history = m_trackManager->getCommandHistory();

    // Get current UI notes and convert to backend MidiNotes
    const auto& uiNotes = m_pianoRoll->getNotes();
    std::vector<MidiNote> currentNotes;
    for (const auto& uiNote : uiNotes) {
        if (uiNote.isDeleted) continue;
        MidiNote backendNote;
        backendNote.pitch = uiNote.pitch;
        backendNote.startBeat = uiNote.startBeat;
        backendNote.durationBeats = uiNote.durationBeats;
        backendNote.velocity = uiNote.velocity;
        backendNote.pan = uiNote.pan;
        backendNote.chance = uiNote.chance;
        backendNote.ratchet = uiNote.ratchet;
        backendNote.unitId = uiNote.unitId != 0 ? uiNote.unitId : m_editingUnitId;
        currentNotes.push_back(backendNote);
    }

    // Other units' notes are hidden from the editor but still belong to the
    // pattern — merge them back so the diff/revert below can't drop them.
    currentNotes.insert(currentNotes.end(), m_otherUnitNotes.begin(), m_otherUnitNotes.end());

    // Diff the before/after states using the dedicated diff function.
    // diffNotes handles same-position/different-duration disambiguation via
    // a two-pass algorithm: exact full-field matching first, then position
    // grouping for move/resize inference.
    NoteDiffResult diff = diffNotes(m_notesBeforeEdit, currentNotes);

    // Only a continuation may reuse the last entry. A fresh commit forgets it even
    // when its diff is empty (a scrub's clamped first notch), or the gesture's
    // next notch would fold into an older, unrelated entry.
    if (!m_pianoRoll->isContinuingEdit()) m_lastEditTransaction.reset();

    // Only a real note edit may drive the pattern length. savePattern() also runs
    // when nothing was edited — setEditingUnit() commits pending edits before every
    // unit switch — and recomputing the length there rewrote the user's pattern:
    // adding or selecting a unit collapsed an empty 2-bar pattern to 1 bar, and an
    // explicitly-sized 4-bar pattern to 1 bar, silently halving the audible loop
    // while the Arsenal grid still displayed the old bar count.
    double newLengthBeats = m_patternDurationBeats;
    if (!diff.empty()) {
        double longestBeat = 0.0;
        const auto count = [&longestBeat](const MidiNote& note) { longestBeat = std::max(longestBeat, note.startBeat + note.durationBeats); };
        const auto* sized = pm.getPattern(m_currentPatternId);
        if (sized && std::abs(sized->lengthBeats - sized->explicitLengthBeats) < 0.001) {
            // Cut to this length by hand: the notes left past its end do not make it longer again, only one that is put
            // there now does. A new key for a note is a note removed and one added at the same time and length.
            const auto fits = [end = sized->lengthBeats + 0.001](const MidiNote& note) { return note.startBeat + note.durationBeats <= end; };
            const auto wasThere = [&diff](const MidiNote& note) {
                return std::any_of(diff.removed.begin(), diff.removed.end(), [&note](const MidiNote& old) {
                    return std::abs(old.startBeat - note.startBeat) < 0.001 && std::abs(old.durationBeats - note.durationBeats) < 0.001;
                });
            };
            for (const auto& note : currentNotes) if (fits(note)) count(note);
            for (const auto& note : diff.added) if (!wasThere(note)) count(note);
            for (const auto* changed : {&diff.moved, &diff.resized})
                for (const auto& [before, after] : *changed) count(after);
        } else {
            for (const auto& note : currentNotes) count(note);
        }
        // Keep patterns musical in whole bars, sized to their notes: an edit
        // grows the pattern to fit, and removing the notes that grew it
        // shrinks it back — floor 2 bars and the Arsenal's 8-beat minimum
        // loop (so the screen keeps matching the sound in any signature).
        // A length someone chose is recorded in explicitLengthBeats
        // and is never shrunk past.
        newLengthBeats = quantizePatternLengthBeats(longestBeat, beatsPerBar());
        if (const auto* storedPattern = pm.getPattern(m_currentPatternId)) {
            const double chosen = storedPattern->explicitLengthBeats; // one bar, or half of one, stays that until a note passes its end
            if (chosen > 0.0)
                newLengthBeats = longestBeat <= chosen + 0.001 ? chosen : std::max(chosen, newLengthBeats);
            else
                newLengthBeats = std::max({8.0, 2.0 * static_cast<double>(beatsPerBar()), newLengthBeats});
        }
    } else if (const auto* storedPattern = pm.getPattern(m_currentPatternId)) {
        // Nothing changed: adopt the stored length instead of rewriting it, so an
        // explicit length set via the bars control survives a unit switch.
        newLengthBeats = std::max(static_cast<double>(beatsPerBar()), storedPattern->lengthBeats);
    }

    if (!diff.empty()) {
        // Guard against CommandHistory OnStateChanged reloading the UI mid-save
        m_applyingUndoRedo = true;

        // Revert pattern data to the "before" state so commands execute cleanly.
        // The UI already shows the correct "after" state (user edited it).
        pm.applyPatch(m_currentPatternId, [this](PatternSource& pattern) {
            if (pattern.isMidi()) {
                auto& midiPayload = std::get<MidiPayload>(pattern.payload);
                midiPayload.notes = m_notesBeforeEdit;
            }
        });

        // Commands run in a safe order:
        // 1. Remove first — removes notes that no longer exist
        // 2. Move/Resize — operates on notes that still exist in the pattern
        // 3. Add last — adds new notes
        // This ordering ensures commands never interfere with each other.
        std::vector<std::shared_ptr<ICommand>> commands;
        for (const auto& note : diff.removed) {
            commands.push_back(std::make_shared<RemoveNoteCommand>(pm, m_currentPatternId, note));
        }
        for (const auto& [oldNote, newNote] : diff.moved) {
            commands.push_back(
                std::make_shared<MoveNoteCommand>(pm, m_currentPatternId, oldNote, newNote.startBeat, newNote.pitch));
        }
        for (const auto& [oldNote, newNote] : diff.resized) {
            commands.push_back(
                std::make_shared<ResizeNoteCommand>(pm, m_currentPatternId, oldNote, newNote.durationBeats));
        }
        for (const auto& [oldNote, newNote] : diff.modified) {
            commands.push_back(std::make_shared<UpdateNoteCommand>(pm, m_currentPatternId, oldNote, newNote.velocity,
                                                                   newNote.pan, newNote.chance, newNote.ratchet));
        }
        for (const auto& note : diff.added) {
            commands.push_back(std::make_shared<AddNoteCommand>(pm, m_currentPatternId, note));
        }
        // The length follows the notes, so it belongs to the same undo step.
        if (const auto* storedPattern = pm.getPattern(m_currentPatternId);
            storedPattern && std::abs(storedPattern->lengthBeats - newLengthBeats) > 0.001) {
            commands.push_back(std::make_shared<SetPatternLengthCommand>(pm, m_currentPatternId, newLengthBeats));
        }

        if (const auto [clip, clipEnd] = clipEndAfter(diff, newLengthBeats); clip.isValid())
            commands.push_back(std::make_shared<TrimClipCommand>(m_trackManager->getPlaylistModel(), clip, -1.0, clipEnd));

        // One user gesture is one CommandHistory entry (ownership contract §3.5).
        // A continuing edit (an Alt+wheel velocity scrub) folds into the entry
        // it started, as long as nothing else has been recorded since.
        const auto& undoStack = history.getUndoStack();
        const bool continuing = m_pianoRoll->isContinuingEdit() && m_lastEditTransaction && !undoStack.empty() &&
                                undoStack.back() == m_lastEditTransaction;
        if (continuing) {
            for (const auto& cmd : commands) {
                cmd->execute();
                m_lastEditTransaction->add(cmd);
            }
        } else {
            auto transaction = std::make_shared<CommandTransaction>("Edit Notes");
            for (const auto& cmd : commands) {
                transaction->add(cmd);
            }
            transaction->execute();
            history.pushExecuted(transaction);
            m_lastEditTransaction = transaction;
        }

        Log::info("[PianoRollPanel] Saved pattern " + std::to_string(m_currentPatternId.value) +
                  " with " + std::to_string(currentNotes.size()) + " notes" +
                  " (added:" + std::to_string(diff.added.size()) +
                  " removed:" + std::to_string(diff.removed.size()) +
                  " moved:" + std::to_string(diff.moved.size()) +
                  " resized:" + std::to_string(diff.resized.size()) +
                  " modified:" + std::to_string(diff.modified.size()) + ")");

        m_applyingUndoRedo = false;
    }

    // Update captured state for next edit — BEFORE notifying listeners, so a
    // reentrant savePattern (Arsenal refresh echo) diffs as empty and stops.
    m_notesBeforeEdit = currentNotes;

    // Only notify when something actually changed: unconditional notification
    // caused an Arsenal-refresh/refreshTracks storm on every no-op save and
    // fed the setEditingUnit recursion.
    if (!diff.empty()) refreshHarmony(); // the chords follow every committed edit
    if (!diff.empty() && m_onPatternEdited) {
        m_onPatternEdited(m_currentPatternId);
    }

    m_patternDurationBeats = newLengthBeats;
    m_pianoRoll->setPatternLengthBeats(m_patternDurationBeats);
    m_pianoRoll->setTotalDurationBeats(m_patternDurationBeats);

    // During Arsenal pattern playback, update the engine's loop length immediately so the
    // next restart uses the correct boundary. The context decides whether that is Arsenal:
    // TrackManager's pattern flag alone is also set during a timeline clip preview.
    if (m_playbackContext && m_trackManager && m_trackManager->isPatternMode()) {
        m_playbackContext->resizeArsenalLoop(newLengthBeats);
    }
}

// The pattern's only clip and where it ends on the timeline after this edit; no clip when it stays as it is.
std::pair<ClipInstanceID, double> PianoRollPanel::clipEndAfter(const NoteDiffResult& diff, double newLengthBeats) {
    const auto clip = onlyClipOf(m_trackManager->getPlaylistModel(), m_currentPatternId);
    if (!clip) return {};
    constexpr double kHair = 0.001;
    const auto past = [&](const MidiNote& note) { return note.startBeat + note.durationBeats > clip->end + kHair; };
    double last = 0.0; // the end of the last note this edit put past the clip; one that was there already says nothing
    const auto count = [&](const MidiNote& note) { last = std::max(last, note.startBeat + note.durationBeats); };
    for (const auto& note : diff.added) // a new key is a note taken away and one put in at the same place
        if (past(note) && std::none_of(diff.removed.begin(), diff.removed.end(), [&](const MidiNote& old) {
                return std::abs(old.startBeat - note.startBeat) < kHair && std::abs(old.durationBeats - note.durationBeats) < kHair;
            }))
            count(note);
    for (const auto* changed : {&diff.moved, &diff.resized})
        for (const auto& [before, after] : *changed)
            if (past(after) && !past(before)) count(after);

    double end = clip->end;
    auto& ends = m_grownClips[clip->id];
    const auto at = [&](double beat) { return std::find_if(ends.begin(), ends.end(), [&](const GrownEnd& e) { return std::abs(e.to - beat) < kHair; }); };
    const auto here = at(clip->end);
    const bool grewHere = here != ends.end(); // and nobody changed it since
    const double from = grewHere ? here->from : clip->end;
    const auto remember = [&](double to) {
        if (const auto known = at(to); known != ends.end()) known->from = from;
        else ends.push_back({to, from});
    };
    if (last > 0.0) {
        end = std::min(clip->room, std::max(last, std::min(newLengthBeats, quantizePatternLengthBeats(last, beatsPerBar()))));
        if (end > clip->end + kHair) remember(end);
    } else if (grewHere && newLengthBeats < clip->end - kHair) {
        // The notes it grew for are gone and the pattern is short again: left long, the clip would play its start twice.
        end = std::max(from, newLengthBeats);
        if (end > from + kHair) remember(end);
    }
    if (std::abs(end - clip->end) <= kHair) return {};
    return {clip->id, clip->timelineEnd(end)};
}

void PianoRollPanel::adjustPatternLengthBars(int barsDelta) {
    if (!m_trackManager || !m_currentPatternId.isValid() || barsDelta == 0) return;

    auto& pm = m_trackManager->getPatternManager();
    auto* pattern = pm.getPattern(m_currentPatternId);
    if (!pattern || !pattern->isMidi()) return;

    // Not held at the last note, which made "-" do nothing (owner, 26 Dec 2026); the Arsenal's never was.
    // 8 beats is the shortest the roll shows. A pattern that is shorter already stays as it is.
    const double shortest = std::min(8.0, m_patternDurationBeats);
    const double newLengthBeats =
        std::max(shortest, m_patternDurationBeats + static_cast<double>(barsDelta) * static_cast<double>(beatsPerBar()));

    if (std::abs(newLengthBeats - m_patternDurationBeats) <= 0.001) {
        m_pianoRoll->setPatternLengthBeats(m_patternDurationBeats);
        m_pianoRoll->setTotalDurationBeats(m_patternDurationBeats);
        return;
    }

    m_patternDurationBeats = newLengthBeats;
    m_applyingUndoRedo = true; // own push: keep the view lengths below, no reload
    m_trackManager->getCommandHistory().pushAndExecute(
        std::make_shared<SetPatternLengthCommand>(pm, m_currentPatternId, newLengthBeats, true));
    m_applyingUndoRedo = false;

    m_pianoRoll->setPatternLengthBeats(m_patternDurationBeats);
    m_pianoRoll->setTotalDurationBeats(m_patternDurationBeats);

    if (m_playbackContext && m_trackManager->isPatternMode()) {
        m_playbackContext->resizeArsenalLoop(newLengthBeats);
    }

    if (m_onPatternEdited) {
        m_onPatternEdited(m_currentPatternId);
    }
}

void PianoRollPanel::setEditingUnit(UnitID unitId) {
    // Hard reentrancy guard: savePattern() below fires onPatternEdited, which
    // walks through Arsenal refreshUnits -> onSelectedUnitChanged and back
    // into setEditingUnit while m_editingUnitId is still the old id — without
    // this flag that echo recurses until the stack blows (SIGSEGV in the wild).
    if (m_switchingUnit) {
        return;
    }
    if (m_trackManager) unitId = liveUnitOrNone(m_trackManager->getUnitManager(), unitId); // a gone unit is no unit
    const bool changed = unitId != m_editingUnitId;
    if (changed && m_currentPatternId.isValid()) {
        m_switchingUnit = true;
        savePattern(); // Commit pending edits under the old unit before re-filtering
        m_switchingUnit = false;
    }
    if (changed && m_trackManager && isVisible()) moveSoloTo(unitId);
    m_editingUnitId = unitId;
    if (m_pianoRoll) {
        m_pianoRoll->setDefaultUnitId(unitId);
    }
    if (changed && m_currentPatternId.isValid()) {
        // Re-split foreground notes vs unit ghosts for the new editing unit.
        loadPattern(m_currentPatternId);
        updateGhostChannels();
    }
    // Keep the toolbar's unit + pattern switchers reflecting the active unit.
    rebuildUnitSwitcher();
    rebuildPatternSwitcher();
}

void PianoRollPanel::rebuildUnitSwitcher() {
    if (!m_trackManager || !m_pianoRoll) {
        return;
    }

    std::vector<AestraUI::PianoRollToolbar::PatternChoice> choices;
    const auto unitIds = m_trackManager->getUnitManager().getAllUnitIDs();
    choices.reserve(unitIds.size());
    for (const auto unitId : unitIds) {
        if (unitId == 0 || unitId > static_cast<UnitID>(std::numeric_limits<int>::max())) {
            continue;
        }
        const auto* unit = m_trackManager->getUnitManager().getUnit(unitId);
        std::string label = (unit && !unit->name.empty()) ? unit->name
                                                          : ("Unit " + std::to_string(unitId));
        choices.push_back({static_cast<int>(unitId), std::move(label)});
    }

    const int selectedValue = (m_editingUnitId != 0 &&
                               m_editingUnitId <= static_cast<UnitID>(std::numeric_limits<int>::max()))
                                  ? static_cast<int>(m_editingUnitId)
                                  : -1;
    m_pianoRoll->setUnitChoices(choices, selectedValue);
}

void PianoRollPanel::onUpdate(double deltaTime) {
    WindowPanel::onUpdate(deltaTime);
    syncNoteSelection();  // a click, a marquee, Ctrl+A or Escape in the grid changed which notes are selected
    // Muse Quiet (FD-63): ideas come after a short pause in the writing, never while playing.
    if (m_museWanted && isVisible() && m_pianoRoll && m_pianoRoll->getMuseMode() != AestraUI::MuseMode::Off) {
        m_museIdle += deltaTime;
        const bool playing = m_trackManager && m_trackManager->isPlaying();
        if (!playing && m_museIdle >= 1.2) {
            m_museWanted = false;
            refreshMuseIdeas();
        }
    }
    followHeardIdea();
    if (isVisible() && !m_wasVisible) {
        rebuildPatternSwitcher();
        rebuildUnitSwitcher();
    }
    m_wasVisible = isVisible();
    if (isVisible()) {
        m_pianoRoll->setUnitSoloed(isUnitSoloed()); // the Arsenal, undo and Muse change it too
        updateGhostChannels();
        if (m_trackManager && m_pianoRoll) {
            double playheadBeat = 0.0;
            bool follow = false;
            bool thisPatternPlaying = false; // lights the keys under the playhead (SPEC 3 §5.1)

            if (m_currentPatternId.isValid()) {
                if (auto* pattern = m_trackManager->getPatternManager().getPattern(m_currentPatternId)) {
                    const double bpm = m_trackManager->getTimelineClock().getCurrentTempo();
                    const double patternLength = std::max(0.25, pattern->lengthBeats);
                    const double positionSeconds = m_audioEngine ? m_audioEngine->getPositionSeconds()
                                                                 : m_trackManager->getUIPosition();
                    const double currentBeat = positionSeconds * (bpm / 60.0);

                    if (onPatternClock()) {
                        // With a ruler loop zone the transport loops the zone's length from the
                        // zone's start (SPEC 3 §5.2); the editor shows pattern beats.
                        double loopStart = 0.0;
                        double loopLength = patternLength;
                        // While playing, the zone this playback was scheduled with; stopped, the zone
                        // the next play would use. The scheduled one only resets on the next play, so
                        // reading it while stopped pinned the playhead to a range the user had cleared.
                        const auto zone = m_trackManager->isPlaying()
                                              ? m_trackManager->scheduledArsenalLoopZone()
                                              : m_trackManager->activeArsenalLoopZone(m_currentPatternId);
                        if (zone && zone->pattern == m_currentPatternId) {
                            loopStart = zone->startBeat;
                            loopLength = std::max(0.25, zone->endBeat - zone->startBeat);
                        }
                        playheadBeat = std::fmod(currentBeat, loopLength);
                        if (playheadBeat < 0.0) playheadBeat += loopLength;
                        playheadBeat += loopStart;
                        // Follow is opt-in (0.7.0 triage): the playhead always
                        // moves, but the viewport only tracks it when the user
                        // enabled "Follow playhead" — editing while playing
                        // must not yank the viewport back.
                        follow = m_followPlayhead && m_trackManager->isPlaying();
                        // The transport is in pattern mode whichever pattern Arsenal plays; only
                        // this editor's own pattern lights its keys.
                        thisPatternPlaying = m_trackManager->isPlaying() &&
                                             m_trackManager->scheduledArsenalPattern() == m_currentPatternId;
                    } else {
                        // Timeline mode. This editor's X axis is PATTERN-LOCAL beats and the transport reports
                        // ARRANGEMENT beats, so the playhead goes through the clip of this pattern the song is in
                        // (SPEC 3 §2.1), playing or stopped (owner, 27 Dec 2026: a seek here must stay where it was
                        // put). With the song outside every clip of this pattern it parks at 0 rather than invent a
                        // position.
                        const bool playing = m_trackManager->isPlaying();
                        const double seconds = playing ? positionSeconds : m_trackManager->getUIPosition();
                        // Beats to seconds and back can land a hair before the clip's first beat.
                        const double arrangementBeat = m_trackManager->getPlaylistModel().secondsToBeats(seconds) + 1e-9;
                        // Playing, what the scheduler was given: a clip mid-drag still sounds where it was.
                        if (!playing && m_heldScrubBeat) playheadBeat = *m_heldScrubBeat;
                        else if (const auto local = Aestra::Audio::patternLocalBeatAt(mappingInstances(), m_currentPatternId,
                                                                                 arrangementBeat)) {
                            playheadBeat = *local;
                            follow = playing && m_followPlayhead;
                            thisPatternPlaying = playing;
                            m_lastArrangementBeatInPattern = arrangementBeat; // a seek from here lands back in this clip
                        }
                    }
                }
            }

            m_pianoRoll->setPlaybackKeysActive(thisPatternPlaying);
            m_pianoRoll->setPlayheadBeat(playheadBeat, follow);
            // Only force a redraw when the playhead is actually moving. Editing
            // gestures (placing/dragging notes, hover) trigger their own
            // repaints, so an unconditional per-frame repaint just pins a core
            // at 100% while the panel sits idle. This was the Piano Roll heat.
            const bool playheadMoved = std::abs(playheadBeat - m_lastPlayheadBeat) > 1e-6;
            if (follow || playheadMoved) {
                m_pianoRoll->repaint();
            }
            m_lastPlayheadBeat = playheadBeat;
        }
    }
}

void PianoRollPanel::rebuildPatternSwitcher() {
    if (!m_trackManager || !m_pianoRoll) {
        return;
    }

    std::vector<AestraUI::PianoRollToolbar::PatternChoice> choices;
    auto patterns = m_trackManager->getPatternManager().getAllPatterns();
    choices.reserve(patterns.size());
    const auto* editingUnit = m_editingUnitId != 0 ? m_trackManager->getUnitManager().getUnit(m_editingUnitId) : nullptr;
    for (const auto& pattern : patterns) {
        if (!pattern || !pattern->isMidi()) {
            continue;
        }
        if (m_editingUnitId != 0 && pattern->id != m_currentPatternId &&
            (!editingUnit || editingUnit->defaultPatternId != pattern->id)) {
            const auto& midiPayload = std::get<MidiPayload>(pattern->payload);
            const bool hasEditingUnitNotes = std::any_of(midiPayload.notes.begin(), midiPayload.notes.end(),
                                                         [this](const MidiNote& note) {
                                                             return note.unitId == m_editingUnitId;
                                                         });
            if (!hasEditingUnitNotes) {
                continue;
            }
        }
        if (pattern->id.value > static_cast<uint64_t>(std::numeric_limits<int>::max())) {
            Log::warning("[PianoRollPanel] Skipping pattern with ID outside dropdown range: " +
                         std::to_string(pattern->id.value));
            continue;
        }
        std::string label = pattern->name.empty() ? ("Pattern " + std::to_string(pattern->id.value)) : pattern->name;
        choices.push_back({static_cast<int>(pattern->id.value), std::move(label)});
    }

    std::sort(choices.begin(), choices.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.label != rhs.label) {
            return lhs.label < rhs.label;
        }
        return lhs.value < rhs.value;
    });
    const int selectedValue = m_currentPatternId.value <= static_cast<uint64_t>(std::numeric_limits<int>::max())
                                  ? static_cast<int>(m_currentPatternId.value)
                                  : -1;
    m_pianoRoll->setPatternChoices(choices, selectedValue);
}

void PianoRollPanel::layoutTimelineMinimap() {
    // PianoRollView manages its own local minimap layout.
}

void PianoRollPanel::rebuildTimelineMinimap() {
    // Dedicated local piano minimap renders directly from note data.
}

void PianoRollPanel::updateGhostChannels() {
    if (!m_trackManager || !m_pianoRoll) return;
    auto& pm = m_trackManager->getPatternManager();
    auto allPatterns = pm.getAllPatterns();

    std::vector<AestraUI::PianoRollNoteLayer::GhostPattern> ghosts;
    
    // Other patterns, shown only when "Show Other Patterns" is on: one neutral outline, because a colour per pattern
    // (it was a hash of the id) meant nothing and competed with the notes being written.
    const auto otherInk = AestraUI::NUIThemeManager::getInstance().getColor("textSecondary");

    for (const auto& p : allPatterns) {
        if (!p->isMidi()) continue;
        
        // Skip the current pattern being edited (it's already shown as foreground), and every other while they are
        // hidden: this runs every frame and copies all their notes
        if (p->id == m_currentPatternId || !m_pianoRoll->showsOtherPatterns()) continue;
        
        AestraUI::PianoRollNoteLayer::GhostPattern gp;
        gp.color = otherInk;
        gp.strokeAlpha = 0.32f;
        gp.otherPattern = true;
        gp.patternId = p->id.value;

        const auto& midiPayload = std::get<MidiPayload>(p->payload);
        for (const auto& vn : midiPayload.notes) {
            AestraUI::MidiNote uiNote;
            uiNote.pitch = vn.pitch;
            uiNote.startBeat = vn.startBeat;
            uiNote.durationBeats = vn.durationBeats;
            uiNote.velocity = vn.velocity; // already 0..1 (was divided by 127 twice, F19)
            uiNote.selected = false;
            uiNote.isDeleted = false;
            uiNote.unitId = vn.unitId;
            gp.notes.push_back(uiNote);
        }
        ghosts.push_back(gp);
    }

    // Same-pattern notes belonging to other units: draw them in their unit's
    // Arsenal color, stronger than cross-pattern ghosts, so switching the unit
    // dropdown reads instantly (foreground = editing unit, tinted = the rest).
    if (!m_otherUnitNotes.empty()) {
        auto& unitMgr = m_trackManager->getUnitManager();
        std::unordered_map<UnitID, AestraUI::PianoRollNoteLayer::GhostPattern> unitGhosts;
        for (const auto& vn : m_otherUnitNotes) {
            auto& gp = unitGhosts[vn.unitId];
            if (gp.notes.empty()) {
                uint32_t colorValue = 0x8892a6; // fallback slate
                if (const auto* unit = unitMgr.getUnit(vn.unitId)) {
                    colorValue = unit->color;
                }
                const float scale = 1.0f / 255.0f;
                gp.color = AestraUI::NUIColor(((colorValue >> 16) & 0xff) * scale,
                                              ((colorValue >> 8) & 0xff) * scale,
                                              (colorValue & 0xff) * scale, 1.0f);
                gp.fillAlpha = 0.30f;
                gp.strokeAlpha = 0.45f;
                gp.patternId = m_currentPatternId.value;
            }
            AestraUI::MidiNote uiNote;
            uiNote.pitch = vn.pitch;
            uiNote.startBeat = vn.startBeat;
            uiNote.durationBeats = vn.durationBeats;
            uiNote.velocity = vn.velocity;
            uiNote.selected = false;
            uiNote.isDeleted = false;
            uiNote.unitId = vn.unitId;
            gp.notes.push_back(uiNote);
        }
        for (auto& [unitId, gp] : unitGhosts) {
            ghosts.push_back(std::move(gp));
        }
    }

    m_pianoRoll->setGhostPatterns(ghosts);

    // The notes being edited take the unit's colour (a pattern with no unit keeps the view's default).
    if (m_editingUnitId != 0) {
        if (const auto* unit = m_trackManager->getUnitManager().getUnit(m_editingUnitId)) {
            const float scale = 1.0f / 255.0f;
            m_pianoRoll->setNoteColor(AestraUI::NUIColor(((unit->color >> 16) & 0xff) * scale, ((unit->color >> 8) & 0xff) * scale,
                                                         (unit->color & 0xff) * scale, 1.0f));
        }
    }
}

// V83-HS1 (FD-63): the harmony of the whole pattern, every pitched unit, re-read after each load and committed edit. The
// analysis is a few hundred notes of arithmetic, so it runs here on the UI thread; the audio thread never sees it.
void PianoRollPanel::refreshHarmony() {
    if (!m_trackManager || !m_pianoRoll || !m_currentPatternId.isValid()) return;
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_currentPatternId);
    if (!pattern || !pattern->isMidi()) {
        m_pianoRoll->setHarmony({}, {});
        return;
    }
    namespace H = Aestra::Audio::Harmony;
    m_harmony = H::analyzeHarmony(harmonyNotes(*pattern, m_trackManager->getUnitManager()), m_pianoRoll->getBeatsPerBar());
    const H::HarmonyTimeline& timeline = m_harmony;
    // The notes changed: ideas for the old notes are stale (typing over an idea ignores it, FD-63); new ones come
    // after a pause.
    m_pianoRoll->clearMuseIdeas();
    m_museWanted = true;
    m_museIdle = 0.0;
    std::vector<AestraUI::PianoRollChord> chords;
    chords.reserve(timeline.chords.size());
    for (const auto& span : timeline.chords) {
        if (span.isNoChord()) continue;
        AestraUI::PianoRollChord c;
        c.startBeat = span.startBeat;
        c.endBeat = span.endBeat;
        c.name = span.name; // "Bb", in ASCII: no bundled font has the flat sign, and it drew as an empty box
        c.roman = span.roman;
        c.root = span.root;
        c.userSet = span.userSet;
        for (const int pc : H::chordTones(span.root, span.quality)) c.toneMask |= static_cast<uint16_t>(1u << pc);
        chords.push_back(std::move(c));
    }
    AestraUI::PianoRollKeyGuess key;
    key.valid = timeline.key.valid();
    key.tonic = std::max(0, timeline.key.tonic);
    key.minor = timeline.key.mode == H::KeyMode::Minor;
    m_pianoRoll->setHarmony(std::move(chords), key);
}

// Selection System Spec slice 4 (decision 7): the selected notes are the one selection. The grid keeps its own
// `selected` flags (drawing and every note command read them); this panel pushes them into the model when they change
// and clears them when another surface takes the selection. The unit being edited is a target, not a selection: it
// stays when the notes take the selection from the Arsenal.
uint64_t PianoRollPanel::noteSelectionKey(const AestraUI::MidiNote& note) {
    const auto tick = static_cast<uint64_t>(std::llround(std::max(0.0, note.startBeat) * 960.0));
    uint64_t z = (tick << 7) ^ static_cast<uint64_t>(note.pitch & 0x7F) ^ (note.unitId * 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return z == 0 ? 1 : z;
}

void PianoRollPanel::setSelectionModel(Aestra::SelectionModel* model) {
    if (model == m_selectionModel) return;
    m_selectionSub.reset();
    m_selectionModel = model;
    m_syncedNoteIds.clear();
    if (!m_selectionModel) return;
    m_selectionSub = m_selectionModel->subscribe([this](const Aestra::SelectionChange&) { onSelectionModelChanged(); });
    syncNoteSelection();
}

void PianoRollPanel::syncNoteSelection() {
    if (!m_selectionModel || !m_pianoRoll) return;
    std::vector<uint64_t> ids;
    for (const auto& note : m_pianoRoll->getNotes())
        if (note.selected && !note.isDeleted) ids.push_back(noteSelectionKey(note));
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    if (ids == m_syncedNoteIds) return;
    m_syncedNoteIds = ids;
    const auto& active = m_selectionModel->active();
    m_pushingSelection = true;
    if (!ids.empty())
        m_selectionModel->select(Aestra::SelectionSurface::PianoRollNotes, ids, Aestra::SelectMode::Replace, Aestra::Reason::Click);
    else if (active && active->surface == Aestra::SelectionSurface::PianoRollNotes)
        m_selectionModel->clear(Aestra::Reason::Click);
    m_pushingSelection = false;
}

void PianoRollPanel::onSelectionModelChanged() {
    if (m_pushingSelection || !m_selectionModel) return;
    const auto& active = m_selectionModel->active();
    if (active && active->surface == Aestra::SelectionSurface::PianoRollNotes) return;  // ours
    m_syncedNoteIds.clear();
    if (m_pianoRoll) m_pianoRoll->deselectAllNotes();  // another surface took it, or it was cleared (decision 1)
}
