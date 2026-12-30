// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AudioClipEditorPanel.h"

#include "ChannelDisplayName.h"
#include "ClipEditorMath.h"
#include "ClipPiecesView.h"
#include "ClipSwitch.h"
#include "Commands/FollowTempoCommand.h"
#include "Commands/AddChannelAndRouteCommand.h"
#include "Commands/MakeAudioClipUniqueCommand.h"
#include "Commands/RenderAudioClipCommand.h"
#include "Commands/SetAudioPatternMixerChannelCommand.h"
#include "Commands/SetClipEditsCommand.h"
#include "Commands/TrimClipCommand.h"
#include "Commands/CommandTransaction.h"
#include "Models/ClipFit.h"
#include "Models/StretchTargets.h"
#include "Models/ClipRenderService.h"
#include "NUIButton.h"
#include "NUILabel.h"
#include "NUIRenderer.h"
#include "NUIContextMenu.h"
#include "NUIIcon.h"
#include "ClipKnob.h"
#include "NUIThemeSystem.h"
#include "NUIDepth.h"
#include "NUISkin.h"
#include "SampleEditorPanel.h"
#include "TextFit.h"
#include "TrackColorPalette.h"
#include "TrackManager.h"
#include "UIInsertRoutePicker.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
// The knob groups and the piece's controls beside them need ~690 px (the layout is in AudioClipEditorPanelLayout.cpp).
constexpr float kMinPanelWidth = 720.0f;
// The header, the tools, the overview, a hero of at least 180 px, its help line, the settings and the results row.
constexpr float kMinPanelHeight = 600.0f;
constexpr size_t kWaveformBuckets = 768;
constexpr float kNormalizeTargetLinear = 0.89125094f; // -1 dBFS peak
constexpr float kPad = 16.0f;
constexpr float kMaxGainDb = 6.0206f;     // the clip's gain tops out at 2x
constexpr float kMinGainDb = -36.0f;

NUIColor canvasColor() {
    return NUIThemeManager::getInstance().getColor(Skin::dark() ? "backgroundSecondary" : "backgroundPrimary");
}

NUIColor themeColor(const char* name) {
    return NUIThemeManager::getInstance().getColor(name);
}

// One panel colour, and the hairlines: one above the settings, one between the tool toggles and the menus.
class AudioClipEditorSurface final : public NUIComponent {
public:
    const float* settingsY{nullptr};
    const NUIRect* toolDivider{nullptr};
    void onRender(NUIRenderer& renderer) override {
        if (!isVisible())
            return;
        const auto bounds = getBounds();
        renderer.fillRect(bounds, canvasColor());
        if (settingsY && *settingsY > bounds.y && Skin::dark()) // the settings stand on one card, as an inspector does
            Depth::card(renderer, {bounds.x + 8.0f, *settingsY, bounds.width - 16.0f, bounds.bottom() - *settingsY - 8.0f}, 8.0f);
        else if (settingsY && *settingsY > bounds.y)
            renderer.fillRect({bounds.x + kPad, *settingsY, bounds.width - kPad * 2.0f, 1.0f}, themeColor("borderSubtle"));
        if (toolDivider && !toolDivider->isEmpty())
            renderer.fillRect(*toolDivider, themeColor("borderSubtle"));
        renderChildren(renderer);
        setDirty(false);
    }
};

std::string formatFixed(double value, int precision) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}

bool editsEqual(const ClipEdits& a, const ClipEdits& b) {
    return a.fadeInBeats == b.fadeInBeats && a.fadeOutBeats == b.fadeOutBeats && a.gainLinear == b.gainLinear &&
           a.pan == b.pan && a.muted == b.muted && a.playbackRate == b.playbackRate &&
           a.pitchSemitones == b.pitchSemitones && a.sourceStart == b.sourceStart;
}

} // namespace

AudioClipEditorPanel::AudioClipEditorPanel(std::shared_ptr<TrackManager> trackManager)
    : WindowPanel("AUDIO CLIP"), m_trackManager(std::move(trackManager)) {
    setMinimumPanelSize(kMinPanelWidth, kMinPanelHeight);
    buildUI();
}

void AudioClipEditorPanel::buildUI() {
    auto surface = std::make_shared<AudioClipEditorSurface>();
    surface->settingsY = &m_rules.settingsY;
    surface->toolDivider = &m_rules.toolDivider;
    m_surface = surface;
    m_sourceNameLabel = std::make_shared<NUILabel>("No audio clip selected");
    m_sourceNameLabel->setFontSize(16.0f);
    m_sourceNameLabel->setTextColor(themeColor("textPrimary"));
    m_sourceNameLabel->setEllipsize(true);
    m_sourceMetaLabel = std::make_shared<NUILabel>("");
    m_sourceMetaLabel->setFontSize(11.0f);
    m_sourceMetaLabel->setTextColor(themeColor("textMuted"));
    m_sourceMetaLabel->setEllipsize(true);
    m_copiesLabel = std::make_shared<NUILabel>("");
    m_copiesLabel->setFontSize(11.0f);
    m_copiesLabel->setTextColor(themeColor("textMuted"));
    m_copiesLabel->setEllipsize(true);
    m_routePicker = std::make_shared<UIInsertRoutePicker>();
    m_routePicker->setQuietTextStyle(true);
    m_routePicker->setOnRouteSelected([this](uint32_t routeId) { selectRoute(routeId); });
    m_routePicker->setOnAddChannelRequested([this]() { addChannelAndRoute(); });
    m_piecesView = std::make_shared<ClipPiecesView>();

    // The whole clip: every setting a knob (owner, 9 Dec), turned live and landing as one undo step a turn.
    const auto fixed = [](float v, int places, const char* unit) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.*f%s", places, static_cast<double>(v), unit);
        return std::string(text);
    };
    const auto signedFixed = [fixed](float v, int places, const char* unit) {
        return (v > 0.0049f ? "+" : "") + fixed(std::fabs(v) < 0.005f ? 0.0f : v, places, unit);
    };
    m_clipKnobs[kGainKnob] = std::make_shared<ClipKnob>("Gain", kMinGainDb, kMaxGainDb, 0.0f, false,
                                                        [signedFixed](float v) { return signedFixed(v, 1, " dB"); });
    m_clipKnobs[kPanKnob] = std::make_shared<ClipKnob>("Pan", -1.0f, 1.0f, 0.0f, true, [](float v) {
        const int amount = static_cast<int>(std::round(std::fabs(v) * 100.0f));
        return amount == 0 ? std::string("C") : std::string(v < 0.0f ? "L " : "R ") + std::to_string(amount);
    });
    m_clipKnobs[kPitchKnob] =
        std::make_shared<ClipKnob>("Pitch", ClipEdits::kMinPitchSemitones, ClipEdits::kMaxPitchSemitones, 0.0f, true,
                                   [signedFixed](float v) { return signedFixed(v, 1, " st"); });
    m_clipKnobs[kSpeedKnob] = std::make_shared<ClipKnob>("Speed", 0.25f, 4.0f, 1.0f, false,
                                                         [fixed](float v) { return fixed(v, 2, "\xC3\x97"); });
    const auto beats = [fixed](float v) { return v < 0.005f ? std::string("Off") : fixed(v, 2, " beat"); };
    m_clipKnobs[kFadeInKnob] = std::make_shared<ClipKnob>("Fade in", 0.0f, 4.0f, 0.0f, false, beats);
    m_clipKnobs[kFadeOutKnob] = std::make_shared<ClipKnob>("Fade out", 0.0f, 4.0f, 0.0f, false, beats);
    m_clipKnobs[kStartKnob] = std::make_shared<ClipKnob>("Start", 0.0f, 1.0f, 0.0f, false,
                                                         [fixed](float v) { return fixed(v, 2, " s"); });
    m_clipKnobs[kEndKnob] = std::make_shared<ClipKnob>("End", 0.0f, 1.0f, 1.0f, false,
                                                       [fixed](float v) { return fixed(v, 2, " s"); });
    wireEditKnob(m_clipKnobs[kGainKnob], [](ClipEdits& e, float db) {
        e.gainLinear = db <= kMinGainDb + 0.01f ? 0.0f : std::min(2.0f, std::pow(10.0f, db / 20.0f));
    }, false);
    wireEditKnob(m_clipKnobs[kPanKnob], [](ClipEdits& e, float v) { e.pan = v; }, false);
    wireEditKnob(m_clipKnobs[kPitchKnob], [](ClipEdits& e, float v) { e.pitchSemitones = v; }, true);
    wireEditKnob(m_clipKnobs[kSpeedKnob], [](ClipEdits& e, float v) { e.playbackRate = v; }, true);
    wireEditKnob(m_clipKnobs[kFadeInKnob], [](ClipEdits& e, float v) { e.fadeInBeats = v; }, false);
    wireEditKnob(m_clipKnobs[kFadeOutKnob], [](ClipEdits& e, float v) { e.fadeOutBeats = v; }, false);
    wireEditKnob(m_clipKnobs[kStartKnob], [this](ClipEdits& e, float seconds) {
        const double projectRate =
            m_trackManager ? std::max(1.0, m_trackManager->getPlaylistModel().getProjectSampleRate()) : 48000.0;
        e.sourceStart = static_cast<double>(seconds) * projectRate;
        m_piecesView->setStart(startFramesFor(e.sourceStart)); // the hero's start handle follows the turn
    }, true);
    m_clipKnobs[kGainKnob]->setTooltip("Gain\nHow loud this clip is");
    m_clipKnobs[kPanKnob]->setTooltip("Pan\nLeft or right");
    m_clipKnobs[kPitchKnob]->setTooltip("Pitch\nUp or down in semitones");
    m_clipKnobs[kSpeedKnob]->setTooltip("Speed\nFaster or slower");
    m_clipKnobs[kFadeInKnob]->setTooltip("Fade in\nBrings the start up from silence");
    m_clipKnobs[kFadeOutKnob]->setTooltip("Fade out\nTakes the end down to silence");
    m_clipKnobs[kStartKnob]->setTooltip("Where the clip starts in the recording");
    // End is the clip's length on the timeline (the same trim as dragging its right edge there): the turn is previewed
    // on the hero and lands as one undo step when let go.
    m_clipKnobs[kEndKnob]->setTooltip("Where the clip ends in the recording (the same as dragging its right edge)");
    m_clipKnobs[kEndKnob]->onBegin = [this]() { m_endKnobTurning = true; };
    m_clipKnobs[kEndKnob]->onChange = [this](float seconds) {
        if (m_dragOrphaned || m_sourceRate <= 0.0)
            return;
        m_piecesView->setTrimPreview(m_piecesView->startFrame(), static_cast<uint64_t>(std::llround(seconds * m_sourceRate)));
    };
    m_clipKnobs[kEndKnob]->onEnd = [this]() {
        m_endKnobTurning = false;
        if (m_dragOrphaned) {
            m_dragOrphaned = false;
            return;
        }
        const uint64_t end = m_piecesView->endFrame();
        m_piecesView->clearTrimPreview();
        commitTrim(1, m_piecesView->startFrame(), end);
    };
    const char* groupNames[4] = {"LEVEL", "TUNE", "EDGES", "TRIM"};
    for (size_t g = 0; g < m_groupLabels.size(); ++g) {
        m_groupLabels[g] = std::make_shared<NUILabel>(Skin::label(groupNames[g]));
        m_groupLabels[g]->setFontSize(10.0f);
        m_groupLabels[g]->setTextColor(themeColor("textMuted"));
    }
    m_helpLabel = std::make_shared<NUILabel>("Drag the handles to trim \xC2\xB7 Ctrl+Wheel zooms \xC2\xB7 Drag the box above to move");
    m_helpLabel->setFontSize(11.0f);
    m_helpLabel->setTextColor(themeColor("textMuted"));
    m_helpLabel->setEllipsize(true);

    // What leaves the editor: Bounce and Send to Arsenal; everything rarer is under Clip.
    const auto pill = [](const std::string& text, const std::string& tip) {
        auto b = std::make_shared<NUIButton>(text);
        b->setLook(NUIButton::Look::Soft, NUIButton::Tone::Neutral, NUIButton::HoverStrength::Quiet);
        b->setFontSize(11.5f);
        if (!tip.empty())
            b->setTooltip(tip);
        return b;
    };
    m_clipMenuButton = pill("Clip", "Reverse, Denoise, Normalize, Commit, Fit to bars, Mute, Reset");
    m_clipMenuButton->setLook(NUIButton::Look::Quiet, NUIButton::Tone::Neutral, NUIButton::HoverStrength::Quiet);
    m_clipMenuButton->setTrailingChevron(true);
    m_clipMenuButton->setOnClick([this]() { showMenu(buildClipMenu(), m_clipMenuButton); });
    m_bounceButton = pill("Bounce to new clip", "Render this clip as you hear it to a new clip. Undo puts the original back.");
    m_bounceButton->setOnClick([this]() {
        if (m_clipId.isValid() && m_clipJobs.bounce && !(m_clipJobs.status && m_clipJobs.status(m_clipId).active)) {
            m_bounceClip = m_clipId;
            m_clipJobs.bounce({m_clipId});
        }
    });

    for (const auto& child : std::initializer_list<std::shared_ptr<NUIComponent>>{
             m_sourceNameLabel, m_sourceMetaLabel, m_copiesLabel, m_routePicker, m_piecesView, m_helpLabel,
             m_groupLabels[0], m_groupLabels[1], m_groupLabels[2], m_groupLabels[3], m_clipMenuButton, m_bounceButton})
        m_surface->addChild(child);
    for (const auto& knob : m_clipKnobs)
        m_surface->addChild(knob);
    buildPiecesUI(); // CE-2: the tools, the piece row, Link and Play (AudioClipEditorPanelPieces.cpp)
    setContent(m_surface);
}

void AudioClipEditorPanel::wireEditKnob(const std::shared_ptr<ClipKnob>& knob,
                                        std::function<void(ClipEdits&, float)> update, bool updatesWaveform) {
    knob->onBegin = [this]() { beginEditGesture(); };
    knob->onChange = [this, update](float value) {
        if (m_suppressCallbacks || m_dragOrphaned)
            return;
        const ClipEdits before = m_workingEdits;
        update(m_workingEdits, value);
        if (editsEqual(before, m_workingEdits))
            return; // a reset to the value already there is not an edit: the project stays clean
        applyWorkingEdits();
    };
    knob->onEnd = [this, updatesWaveform]() {
        if (m_dragOrphaned) { // held across a clip switch (Bounce's new clip): its turn was never this clip's
            m_dragOrphaned = false;
            return;
        }
        if (updatesWaveform)
            rebuildWaveform();
        commitEditGesture();
    };
}

void AudioClipEditorPanel::showMenu(const std::shared_ptr<NUIContextMenu>& menu,
                                    const std::shared_ptr<NUIButton>& under) {
    if (m_menu)
        NUIContextMenu::detach(m_menu);
    m_menu = nullptr;
    const auto r = under->getBounds();
    if (!NUIContextMenu::attachAndShow(this, menu, {r.x, r.bottom() + 4.0f}, r))
        return; // the second click on its button: the press already closed it
    m_menu = menu;
    under->setHeldOpen(true);
    m_menu->setOnHide([weak = std::weak_ptr<NUIButton>(under)]() {
        if (auto button = weak.lock())
            button->setHeldOpen(false);
    });
}

// The menu system (rules 1, 7): two named groups, the one risky action last and alone.
std::shared_ptr<NUIContextMenu> AudioClipEditorPanel::buildClipMenu() {
    auto menu = std::make_shared<NUIContextMenu>();
    menu->addHeader("Sound");
    menu->addItem("Reverse clip", [this]() { reverseClip(); });
    menu->addItem("Normalize", [this]() { normalizeClip(); });
    {
        auto item = std::make_shared<NUIContextMenuItem>("Denoise");
        const std::string unavailable = m_clipJobs.denoiseUnavailable ? m_clipJobs.denoiseUnavailable() : std::string();
        const bool busy = m_clipJobs.status && m_clipId.isValid() && m_clipJobs.status(m_clipId).active;
        item->setEnabled(unavailable.empty() && !busy && m_clipJobs.denoise);
        item->setOnClick([this]() {
            if (m_clipId.isValid() && m_clipJobs.denoise && !(m_clipJobs.status && m_clipJobs.status(m_clipId).active)) {
                m_clipJobs.denoise(m_clipId);
            } // the work, the download question and the result belong to the app's service
        });
        menu->addItem(item);
    }
    {
        // The short fade at both ends of every piece, so cuts never click (it was a knob; it is rarely touched).
        static constexpr float kFadeMs[] = {0.0f, 1.0f, 2.0f, 5.0f, 10.0f};
        const float now = currentPieces().sliceFadeMs;
        int lit = -1;
        for (int i = 0; i < 5; ++i)
            if (std::fabs(now - kFadeMs[i]) < 0.05f)
                lit = i;
        menu->addChoiceRow("Slice fades", {"Off", "1 ms", "2 ms", "5 ms", "10 ms"}, lit, [this](int i) {
            AudioPieceList after = currentPieces();
            after.sliceFadeMs = kFadeMs[std::clamp(i, 0, 4)];
            applyPieces(after, "Slice fades");
        });
    }
    menu->addHeader("Clip");
    auto fit = std::make_shared<NUIContextMenu>();
    for (size_t i = 0; i < kFitTargetCount; ++i) {
        if (m_fitBars[i] <= 0)
            continue;
        const int bars = m_fitBars[i];
        // The interface describes what the engine does: varispeed, pitch follows (never "stretch").
        fit->addItem(m_fitText[i] + (i == 0 ? "  (best fit)" : ""), [this, bars]() { applyFitToBars(bars); });
    }
    if (!fit->getItems().empty())
        menu->addSubmenu("Fit to bars", fit);
    {
        // "Follow tempo  92 → 120 BPM": what the clip was made at, and what it plays at now.
        const auto bpm = [](double v) { return std::to_string(std::lround(v)); };
        const double song = m_trackManager ? m_trackManager->getPlaylistModel().getBPM() : 0.0;
        std::string text = "Follow tempo";
        if (m_workingEdits.tempoBpm > 0.0f && std::lround(m_workingEdits.tempoBpm) != std::lround(song))
            text += "  " + bpm(m_workingEdits.tempoBpm) + " \xe2\x86\x92 " + bpm(song) + " BPM";
        menu->addCheckbox(text, m_workingEdits.followTempo, [this](bool follow) {
            if (!m_trackManager || !Audio::setClipFollowsTempo(*m_trackManager, m_clipId, follow))
                return;
            syncControlsFromModel();
            if (m_onClipEditsCommitted)
                m_onClipEditsCommitted();
        });
    }
    menu->addCheckbox("Mute clip", m_workingEdits.muted, [this](bool muted) {
        auto edits = m_workingEdits;
        edits.muted = muted;
        applyDiscreteEdit(edits);
    });
    if (m_linkedInstances > 1)
        menu->addItem("Make unique", [this]() { makeUnique(); });
    {
        auto item = std::make_shared<NUIContextMenuItem>("Commit edits to audio");
        const auto& e = m_workingEdits; // nothing baked: nothing to commit
        item->setEnabled(!(e.gainLinear == 1.0f && e.fadeInBeats == 0.0f && e.fadeOutBeats == 0.0f &&
                           e.playbackRate == 1.0f && e.pitchSemitones == 0.0f && e.sourceStart == 0.0));
        item->setOnClick([this]() { commitClip(); });
        menu->addItem(item);
    }
    menu->addSeparator();
    auto reset = std::make_shared<NUIContextMenuItem>("Reset clip");
    reset->setDestructive(true);
    reset->setOnClick([this]() {
        ClipEdits edits = ClipEdits::forNewAudioClip(); // the tempo it was made at is a fact about it, not an edit
        edits.tempoBpm = m_workingEdits.tempoBpm;
        edits.followTempo = m_workingEdits.followTempo;
        edits.tempoStretch = m_workingEdits.tempoStretch;
        applyDiscreteEdit(edits);
    });
    menu->addItem(reset);
    return menu;
}

void AudioClipEditorPanel::reverseClip() {
    if (!m_trackManager || !m_clipId.isValid())
        return;
    m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<ReverseAudioClipCommand>(*m_trackManager, m_clipId));
    openClip(m_clipId); // the clip now points at a different source: re-read it
}

void AudioClipEditorPanel::normalizeClip() {
    if (!std::isfinite(m_sourcePeak) || m_sourcePeak <= 0.000001f)
        return;
    auto edits = m_workingEdits;
    edits.gainLinear = std::clamp(kNormalizeTargetLinear / m_sourcePeak, 0.0f, 2.0f);
    applyDiscreteEdit(edits);
}

void AudioClipEditorPanel::commitClip() {
    if (!m_trackManager || !m_clipId.isValid())
        return;
    const auto& e = m_workingEdits;
    // Nothing baked means nothing to commit: rendering here would write a dead file, mint a source and pattern, and
    // add an undo step that changes nothing audible.
    if (e.gainLinear == 1.0f && e.fadeInBeats == 0.0f && e.fadeOutBeats == 0.0f && e.playbackRate == 1.0f &&
        e.pitchSemitones == 0.0f && e.sourceStart == 0.0)
        return;
    m_trackManager->getCommandHistory().pushAndExecute(
        std::make_shared<CommitAudioClipEditsCommand>(*m_trackManager, m_clipId));
    openClip(m_clipId);
}

void AudioClipEditorPanel::makeUnique() {
    if (!m_trackManager || !m_clipId.isValid())
        return;
    m_trackManager->getCommandHistory().pushAndExecute(
        std::make_shared<MakeAudioClipUniqueCommand>(*m_trackManager, m_clipId));
    openClip(m_clipId);
}

void AudioClipEditorPanel::renderContent(NUIRenderer& renderer) {
    renderer.drawShadow(getBounds(), 0.0f, 8.0f, 20.0f, NUIColor::black().withAlpha(0.65f));
    layoutHeaderLine(renderer); // the line's pieces sit end to end by what they measure
    WindowPanel::renderContent(renderer);
}

bool AudioClipEditorPanel::resolveClip(ClipInstance*& clip, PatternSource*& pattern) const {
    clip = nullptr;
    pattern = nullptr;
    if (!m_trackManager || !m_clipId.isValid())
        return false;
    clip = m_trackManager->getPlaylistModel().getClip(m_clipId);
    if (!clip || !clip->patternId.isValid())
        return false;
    pattern = m_trackManager->getPatternManager().getPattern(clip->patternId);
    return pattern && pattern->isAudio();
}

bool AudioClipEditorPanel::openClip(ClipInstanceID clipId) {
    commitEditGesture(); // V8-W6: an edit in progress on the previous clip ends as its own undo step
    // A knob still held now belongs to the clip it began on: switching clips (the editor following Bounce) must not
    // hand its next move to the new clip (CE-4 review).
    if (clipId != m_clipId) {
        for (const auto& knob : m_clipKnobs)
            m_dragOrphaned = m_dragOrphaned || knob->isTurning();
        m_dragOrphaned = m_dragOrphaned || m_pieceGainKnob->isTurning() || m_piecePitchKnob->isTurning();
    }
    m_clipId = clipId;
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern)) {
        m_clipId = {};
        return false;
    }
    m_patternId = pattern->id;
    m_workingEdits = clip->edits;
    setTitle("AUDIO CLIP");
    rebuildWaveform();
    syncControlsFromModel();
    rebuildRoutes(true);
    repaint();
    return true;
}

void AudioClipEditorPanel::rebuildWaveform() {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern))
        return;
    const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload);
    if (!payload)
        return;
    const auto* source = m_trackManager->getSourceManager().getSource(payload->audioSourceId);
    const auto* buffer = source ? source->getRawBuffer() : nullptr;
    if (!source || !buffer || !buffer->isValid()) {
        m_sourceDurationSeconds = 0.0;
        m_sourcePeak = 0.0f;
        m_sourceNameLabel->setText(clip->name.empty() ? "Audio clip" : clip->name);
        m_sourceMetaLabel->setText("The recording is missing");
        m_copiesLabel->setText("");
        m_sourceFrames = 0;
        m_piecesView->setSource({}, 0, 0.0);
        return;
    }

    size_t linkedInstances = 0;
    auto& playlist = m_trackManager->getPlaylistModel();
    for (size_t laneIndex = 0; laneIndex < playlist.getLaneCount(); ++laneIndex) {
        const auto* lane = playlist.getLane(playlist.getLaneId(laneIndex));
        if (!lane)
            continue;
        linkedInstances += static_cast<size_t>(
            std::count_if(lane->clips.begin(), lane->clips.end(),
                          [pattern](const ClipInstance& candidate) { return candidate.patternId == pattern->id; }));
    }

    m_sourceDurationSeconds = buffer->durationSeconds();
    m_sourcePeak = buffer->peakAbs();

    m_linkedInstances = linkedInstances;
    m_sourceNameLabel->setText(source->getName().empty() ? clip->name : source->getName());
    // The facts a producer reads: how long it is in the song, and whether editing it changes other copies.
    const double clipBars = clip->durationBeats / 4.0; // bars are 4 beats, as everywhere in Aestra today
    const std::string meta = formatFixed(clipBars, std::fabs(clipBars - std::round(clipBars)) < 0.01 ? 0 : 2) +
                             (std::fabs(clipBars - 1.0) < 0.01 ? " bar" : " bars") + " \xC2\xB7 " +
                             formatFixed(buffer->durationSeconds(), 2) + " s \xC2\xB7 plays on";
    m_sourceMetaLabel->setText(meta); // the output picker follows it (layoutHeaderLine), then the copies note
    m_copiesLabel->setText(linkedInstances > 1 ? "\xC2\xB7 " + std::to_string(linkedInstances) + " copies share these edits"
                                               : std::string());

    // The Source strip: the whole recording, unpitched (CE-2). Pitch and speed show in Plays as, on the clip's time.
    // Sampled at most 256 frames a bucket, so opening a long recording stays quick.
    const uint64_t frames = buffer->numFrames;
    const size_t channels = std::max<size_t>(1, buffer->numChannels);
    const uint64_t framesPerBucket = std::max<uint64_t>(1, (frames + kWaveformBuckets - 1) / kWaveformBuckets);
    const uint64_t stride = std::max<uint64_t>(1, framesPerBucket / 256);
    m_waveformData.assign(kWaveformBuckets * 2, 0.0f);
    for (size_t bucket = 0; bucket < kWaveformBuckets; ++bucket) {
        float hi = 0.0f, lo = 0.0f;
        const uint64_t end = std::min<uint64_t>(frames, (bucket + 1) * framesPerBucket);
        for (uint64_t f = bucket * framesPerBucket; f < end; f += stride) {
            float mono = 0.0f;
            for (size_t c = 0; c < channels; ++c)
                mono += buffer->sampleAt(f * channels + c);
            mono /= static_cast<float>(channels);
            hi = std::max(hi, mono);
            lo = std::min(lo, mono);
        }
        m_waveformData[bucket * 2] = hi;
        m_waveformData[bucket * 2 + 1] = lo;
    }
    m_sourceFrames = frames;
    m_sourceRate = static_cast<double>(buffer->sampleRate);
    m_piecesView->setSource(m_waveformData, frames, m_sourceRate);
    m_shownPieces = {}; // force the re-read: the source (or its speed) changed
    refreshPieces();
}

uint64_t AudioClipEditorPanel::calculateRouteFingerprint() const {
    if (!m_trackManager)
        return 0;
    uint64_t fingerprint = 1469598103934665603ull;
    const auto mix = [&fingerprint](uint64_t value) {
        fingerprint ^= value;
        fingerprint *= 1099511628211ull;
    };
    mix(m_trackManager->getChannelCount());
    for (size_t index = 0; index < m_trackManager->getChannelCount(); ++index) {
        const auto* channel = m_trackManager->getChannel(index);
        if (!channel)
            continue;
        mix(channel->getChannelId());
        for (unsigned char c : channel->getName())
            mix(c);
    }
    if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId)) {
        mix(pattern->getMixerChannelId());
    }
    return fingerprint;
}

void AudioClipEditorPanel::rebuildRoutes(bool force) {
    const uint64_t fingerprint = calculateRouteFingerprint();
    if (!force && fingerprint == m_routeFingerprint)
        return;
    m_routeFingerprint = fingerprint;
    m_suppressCallbacks = true;
    std::vector<UIInsertRoutePicker::Route> routes;
    routes.push_back({MASTER_MIXER_CHANNEL_ID, 0, "Master", 0});
    for (size_t index = 0; index < m_trackManager->getChannelCount(); ++index) {
        const auto* channel = m_trackManager->getChannel(index);
        if (!channel)
            continue;
        const std::string name =
            AestraUI::channelDisplayName(channel->getChannelId(), channel->getName());
        routes.push_back({channel->getChannelId(), static_cast<int>(index + 1), name,
                          paletteIndexToARGB(channel->getTrackColorIndex())});
    }
    uint32_t selectedRoute = MASTER_MIXER_CHANNEL_ID;
    if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId)) {
        selectedRoute = pattern->getMixerChannelId();
    }
    // The waveform wears its channel's colour, the same one as that channel's rows and clips; Master has none, so the
    // signal stays the neutral bone.
    NUIColor signal{0.0f, 0.0f, 0.0f, 0.0f};
    for (const auto& route : routes)
        if (route.id == selectedRoute && route.colorArgb != 0)
            signal = NUIColor::fromARGB(route.colorArgb);
    m_piecesView->setInk(signal);
    m_routePicker->setRoutes(std::move(routes), selectedRoute);
    m_suppressCallbacks = false;
}

void AudioClipEditorPanel::syncControlsFromModel() {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern))
        return;
    m_workingEdits = clip->edits;
    const auto& e = m_workingEdits;
    const double projectRate = std::max(1.0, m_trackManager->getPlaylistModel().getProjectSampleRate());
    const float fadeMaximum = static_cast<float>(std::max(0.01, clip->durationBeats));
    m_clipKnobs[kFadeInKnob]->setRange(0.0f, fadeMaximum);
    m_clipKnobs[kFadeOutKnob]->setRange(0.0f, fadeMaximum);
    m_clipKnobs[kStartKnob]->setRange(0.0f, static_cast<float>(std::max(0.001, m_sourceDurationSeconds)));
    const float gainDb = e.gainLinear > 0.0f ? 20.0f * std::log10(e.gainLinear) : kMinGainDb;
    const float values[kEditKnobCount] = {gainDb,
                                          e.pan,
                                          e.pitchSemitones,
                                          e.playbackRate,
                                          e.fadeInBeats,
                                          e.fadeOutBeats,
                                          static_cast<float>(std::max(0.0, e.sourceStart) / projectRate)};
    for (int k = 0; k < kEditKnobCount; ++k)
        if (!m_clipKnobs[k]->isTurning())
            m_clipKnobs[k]->setValue(values[k]);
    syncTrimKnobs();
    refreshFitTargets();
}

void AudioClipEditorPanel::beginEditGesture() {
    if (m_editGestureActive)
        return;
    m_gestureStartEdits = m_workingEdits;
    m_editGestureActive = true;
}

void AudioClipEditorPanel::applyWorkingEdits() {
    if (!m_trackManager || !m_clipId.isValid())
        return;
    if (!m_editGestureActive)
        beginEditGesture();
    m_trackManager->getPlaylistModel().setClipEdits(m_clipId, m_workingEdits);
    m_trackManager->markModified();
}

void AudioClipEditorPanel::commitEditGesture() {
    if (!m_editGestureActive || !m_trackManager)
        return;
    m_editGestureActive = false;
    if (!editsEqual(m_gestureStartEdits, m_workingEdits)) {
        auto command = std::make_shared<SetClipEditsCommand>(m_trackManager->getPlaylistModel(), m_clipId,
                                                             m_gestureStartEdits, m_workingEdits, true);
        m_trackManager->getCommandHistory().pushExecuted(command);
        // The graph rebuild alone doesn't repaint the arrangement: without this
        // the playlist FBO keeps drawing the pre-edit waveform indefinitely.
        if (m_onClipEditsCommitted)
            m_onClipEditsCommitted();
    }
}

bool AudioClipEditorPanel::resolveFitContentSeconds(double& contentSeconds) const {
    if (!m_trackManager || !m_clipId.isValid())
        return false;
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern))
        return false;
    const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload);
    if (!payload)
        return false;
    const auto* source = m_trackManager->getSourceManager().getSource(payload->audioSourceId);
    const auto* buffer = source ? source->getRawBuffer() : nullptr;
    if (!source || !buffer || !buffer->isValid())
        return false;

    // Region-aware content seconds: what the render path actually consumes
    // after trim/offset — same authority rebuildWaveform draws from.
    const double sampleRate = std::max(1.0, m_trackManager->getPlaylistModel().getProjectSampleRate());
    const auto region =
        ClipRenderService(m_trackManager->getSourceManager(), m_trackManager->getPatternManager())
            .resolveClipRegion(*clip, sampleRate);
    if (!region.isValid())
        return false;
    contentSeconds = static_cast<double>(region.frameCount) / static_cast<double>(buffer->sampleRate) /
                     static_cast<double>(clip->edits.tempoStretch); // as long as it is once it follows the tempo
    return true;
}

void AudioClipEditorPanel::refreshFitTargets() {
    double contentSeconds = 0.0;
    const double bpm = m_trackManager ? m_trackManager->getPlaylistModel().getBPM() : 0.0;
    m_fitCachedBpm = bpm;
    Audio::StretchTargetList list;
    if (bpm > 0.0 && resolveFitContentSeconds(contentSeconds)) {
        // L, in bars: the clip's audible length at the project tempo (4/4 today, as ClipFit.h).
        const double lengthBars = contentSeconds * bpm / (60.0 * Audio::FIT_BARS_BEATS_PER_BAR);
        list = Audio::rankStretchTargets(lengthBars);
    }
    for (size_t i = 0; i < kFitTargetCount; ++i) {
        const bool has = i < list.ranked.size();
        m_fitBars[i] = has ? list.ranked[i].bars : 0;
        m_fitText[i] = has ? Audio::formatStretchTarget(list.ranked[i]) : std::string();
    }
}

void AudioClipEditorPanel::applyFitToBars(int bars) {
    double contentSeconds = 0.0;
    if (!resolveFitContentSeconds(contentSeconds))
        return;
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern))
        return;

    const auto fit = Audio::computeFitToBars(contentSeconds, m_trackManager->getPlaylistModel().getBPM(), bars,
                                             clip->edits.pitchSemitones);
    if (!fit)
        return;

    // Span and rate land as ONE undoable step. SetClipEditsCommand is pushed
    // FIRST on purpose: TrimClipCommand derives the canonical durationSeconds
    // from the clip's varispeed live at ITS execute, so the trim must see the
    // post-fit rate — otherwise durationSeconds keeps the pre-fit varispeed
    // and every durationSeconds-fed path (serializer, region preview, render
    // extraction) reads a stale source window.
    ClipEdits edits = clip->edits;
    edits.playbackRate = fit->playbackRate;
    auto& history = m_trackManager->getCommandHistory();
    history.beginTransaction(std::make_shared<CommandTransaction>("Fit clip to bars"));
    history.pushAndExecute(std::make_shared<Audio::SetClipEditsCommand>(
        m_trackManager->getPlaylistModel(), m_clipId, edits));
    history.pushAndExecute(std::make_shared<Audio::TrimClipCommand>(
        m_trackManager->getPlaylistModel(), m_clipId, -1.0, clip->startBeat + fit->durationBeats));
    history.commitTransaction();

    m_trackManager->markModified();
    syncControlsFromModel();
    if (m_onClipEditsCommitted)
        m_onClipEditsCommitted();
}

void AudioClipEditorPanel::applyDiscreteEdit(const ClipEdits& edits) {
    if (!m_trackManager || !m_clipId.isValid())
        return;
    auto command = std::make_shared<SetClipEditsCommand>(m_trackManager->getPlaylistModel(), m_clipId, edits);
    m_trackManager->getCommandHistory().pushAndExecute(command);
    m_trackManager->markModified();
    syncControlsFromModel();
    if (m_onClipEditsCommitted)
        m_onClipEditsCommitted();
}

void AudioClipEditorPanel::addChannelAndRoute() {
    if (!m_trackManager)
        return;
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId);
    if (!pattern || !pattern->isAudio())
        return;

    // Create the mixer channel and route this clip's source pattern to it in one undoable step.
    auto command = std::make_shared<AddChannelAndRouteCommand>(
        *m_trackManager, [this](uint32_t channelId) {
            return std::make_shared<SetAudioPatternMixerChannelCommand>(*m_trackManager, m_patternId, channelId);
        });
    m_trackManager->getCommandHistory().pushAndExecute(command);
    m_trackManager->markModified();
    m_routeFingerprint = 0;
    rebuildRoutes(true); // output selection updates immediately on the new channel
}

void AudioClipEditorPanel::selectRoute(uint32_t routeId) {
    if (m_suppressCallbacks || !m_trackManager)
        return;
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId);
    if (!pattern || !pattern->isAudio() || pattern->getMixerChannelId() == routeId)
        return;
    auto command = std::make_shared<SetAudioPatternMixerChannelCommand>(*m_trackManager, m_patternId, routeId);
    m_trackManager->getCommandHistory().pushAndExecute(command);
    m_routeFingerprint = 0;
    rebuildRoutes(true);
}

void AudioClipEditorPanel::onThemeChanged(const AestraUI::NUIThemeProperties& themeProps) {
    m_sourceNameLabel->setTextColor(themeColor("textPrimary"));
    for (const auto& label : {m_sourceMetaLabel, m_copiesLabel, m_helpLabel, m_groupLabels[0], m_groupLabels[1],
                              m_groupLabels[2], m_groupLabels[3]})
        label->setTextColor(themeColor("textMuted"));
    WindowPanel::onThemeChanged(themeProps);
}

void AudioClipEditorPanel::setClipJobHooks(ClipJobUiHooks hooks) {
    m_clipJobs = std::move(hooks); // Denoise reads its availability when the Clip menu opens
}

// A running job shows on the key that started it (FD-106): Bounce fills as it renders; Denoise, which lives in the
// Clip menu, fills the Clip key. Each says what it is doing, then goes back to what it was.
void AudioClipEditorPanel::syncJobKeys() {
    const ClipJobStatus job = (m_clipJobs.status && m_clipId.isValid()) ? m_clipJobs.status(m_clipId) : ClipJobStatus{};
    // For the clip it was pressed on: a Bounce on clip A never shows on B's keys (CE-4 review). A job started elsewhere
    // shows on the Clip key unless its label says it is a bounce; the marker clears when that clip's own job ends.
    if (m_bounceClip.isValid() && !(m_clipJobs.status && m_clipJobs.status(m_bounceClip).active))
        m_bounceClip = {};
    const bool bounce =
        job.active && ((m_bounceClip.isValid() && m_bounceClip == m_clipId) || job.label.rfind("Bounc", 0) == 0);
    const auto show = [&](const std::shared_ptr<NUIButton>& key, const char* idle, const char* busy, bool active) {
        if (active) {
            key->setText(job.label.empty() ? busy : job.label);
            key->setProgress(job.fraction);
            repaint();
        } else if (key->hasProgress() || key->getText() != idle) {
            key->setText(idle);
            key->setProgress(-1.0f);
            repaint();
        }
    };
    show(m_clipMenuButton, "Clip", "Denoising...", job.active && !bounce);
    show(m_bounceButton, "Bounce to new clip", "Bouncing...", bounce);
    m_clipMenuButton->setTrailingChevron(!(job.active && !bounce));
}

void AudioClipEditorPanel::onUpdate(double deltaTime) {
    WindowPanel::onUpdate(deltaTime);
    syncJobKeys();
    pollClipPlay(); // stops it when the panel is hidden or the song starts
    if (!isVisible())
        return;
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern)) {
        m_editGestureActive = false; // the clip is gone: nothing left to commit
        setVisible(false);
        return;
    }
    // The fit targets depend on the tempo: a BPM change re-ranks them without touching the clip.
    if (m_trackManager && std::abs(m_trackManager->getPlaylistModel().getBPM() - m_fitCachedBpm) > 1.0e-6)
        refreshFitTargets();
    // A trim from the timeline (or an undo of one) moves the clip's ends under the open editor: the hero follows.
    if (m_piecesView && m_sourceRate > 0.0 && !m_endKnobTurning &&
        (clipStartFrames() != m_shownStartFrames || clipFramesNow() != m_shownClipFrames))
        refreshPieces();
    if (pattern->id != m_patternId) {
        m_patternId = pattern->id;
        rebuildWaveform();
        syncControlsFromModel();
        rebuildRoutes(true);
    } else if (!editsEqual(clip->edits, m_workingEdits) && !m_editGestureActive) {
        syncControlsFromModel();
        refreshPieces(); // speed or pitch changed (undo): Plays as follows
    }
    if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload); payload && payload->pieces != m_shownPieces)
        refreshPieces(); // undo / redo of a piece edit

    rebuildRoutes(false);
}

} // namespace Audio
} // namespace Aestra
