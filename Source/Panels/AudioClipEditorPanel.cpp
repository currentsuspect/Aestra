// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AudioClipEditorPanel.h"

#include "ChannelDisplayName.h"
#include "ClipPiecesView.h"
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
#include "NUISegmentedControl.h"
#include "ClipKnob.h"
#include "NUIThemeSystem.h"
#include "SampleEditorPanel.h"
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
constexpr float kMinPanelWidth = 660.0f;
// CE-5: the strips need >= 150 px at the minimum; above them the header and the tool row, below them the picked
// piece's row, the whole clip's knobs and the results row (the layout in onResize).
constexpr float kMinPanelHeight = 600.0f;
constexpr size_t kWaveformBuckets = 768;
constexpr float kNormalizeTargetLinear = 0.89125094f; // -1 dBFS peak
constexpr float kPad = 16.0f;
constexpr float kHeaderHeight = 58.0f;    // name over the facts line; Link and Play at the right
constexpr float kToolRowHeight = 38.0f;   // Select | Slice, Slice by, Snap
constexpr float kPieceRowHeight = 72.0f;  // the picked piece: its knobs and its actions
constexpr float kClipRowHeight = 104.0f;  // WHOLE CLIP and its knobs
constexpr float kResultRowHeight = 44.0f; // Clip, Bounce, Send to Arsenal
constexpr float kMaxGainDb = 6.0206f;     // the clip's gain tops out at 2x
constexpr float kMinGainDb = -36.0f;

NUIColor canvasColor() {
    return NUIThemeManager::getInstance().getColor("backgroundPrimary");
}

NUIColor themeColor(const char* name) {
    return NUIThemeManager::getInstance().getColor(name);
}

// One panel colour, and one hairline between the work (strips, the picked piece) and the whole clip.
class AudioClipEditorSurface final : public NUIComponent {
public:
    float ruleY{-1.0f};
    void onRender(NUIRenderer& renderer) override {
        if (!isVisible())
            return;
        const auto bounds = getBounds();
        renderer.fillRect(bounds, canvasColor());
        if (ruleY > bounds.y)
            renderer.fillRect({bounds.x + kPad, ruleY, bounds.width - kPad * 2.0f, 1.0f}, themeColor("borderSubtle"));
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
    m_surface = std::make_shared<AudioClipEditorSurface>();
    m_sourceNameLabel = std::make_shared<NUILabel>("No audio clip selected");
    m_sourceNameLabel->setFontSize(16.0f);
    m_sourceNameLabel->setTextColor(themeColor("textPrimary"));
    m_sourceNameLabel->setEllipsize(true);
    m_sourceMetaLabel = std::make_shared<NUILabel>("");
    m_sourceMetaLabel->setFontSize(11.0f);
    m_sourceMetaLabel->setTextColor(themeColor("textMuted"));
    m_sourceMetaLabel->setEllipsize(true);
    m_routeLabel = std::make_shared<NUILabel>("plays on");
    m_routeLabel->setFontSize(11.0f);
    m_routeLabel->setTextColor(themeColor("textMuted"));
    m_routePicker = std::make_shared<UIInsertRoutePicker>();
    m_routePicker->setCompactChipStyle(true);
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
    m_clipKnobs[kSliceFadesKnob] =
        std::make_shared<ClipKnob>("Slice fades", 0.0f, 20.0f, 2.0f, false, [fixed](float v) {
            return v < 0.05f ? std::string("Off") : fixed(v, v < 10.0f ? 1 : 0, " ms");
        });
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
    }, true);
    m_clipKnobs[kSliceFadesKnob]->setTooltip("A short fade at both ends of every piece, so cuts never click");
    m_wholeClipLabel = std::make_shared<NUILabel>("WHOLE CLIP");
    m_wholeClipLabel->setFontSize(9.5f);
    m_wholeClipLabel->setTextColor(themeColor("textMuted"));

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
             m_sourceNameLabel, m_sourceMetaLabel, m_routeLabel, m_routePicker, m_piecesView, m_wholeClipLabel,
             m_clipMenuButton, m_bounceButton})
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
    reset->setOnClick([this]() { applyDiscreteEdit(ClipEdits::forNewAudioClip()); });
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

void AudioClipEditorPanel::onRender(NUIRenderer& renderer) {
    renderer.drawShadow(getBounds(), 0.0f, 8.0f, 20.0f, NUIColor::black().withAlpha(0.65f));
    WindowPanel::onRender(renderer);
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
    std::string meta = formatFixed(clipBars, std::fabs(clipBars - std::round(clipBars)) < 0.01 ? 0 : 2) +
                       (std::fabs(clipBars - 1.0) < 0.01 ? " bar" : " bars") + "  \xC2\xB7  " +
                       formatFixed(buffer->durationSeconds(), 2) + " s";
    if (linkedInstances > 1)
        meta += "  \xC2\xB7  " + std::to_string(linkedInstances) + " copies share these edits";
    m_sourceMetaLabel->setText(meta);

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
    const float values[kClipKnobCount] = {gainDb,
                                          e.pan,
                                          e.pitchSemitones,
                                          e.playbackRate,
                                          e.fadeInBeats,
                                          e.fadeOutBeats,
                                          static_cast<float>(std::max(0.0, e.sourceStart) / projectRate),
                                          m_clipKnobs[kSliceFadesKnob]->value()};
    for (int k = 0; k < kSliceFadesKnob; ++k)
        if (!m_clipKnobs[k]->isTurning())
            m_clipKnobs[k]->setValue(values[k]);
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
    contentSeconds = static_cast<double>(region.frameCount) / static_cast<double>(buffer->sampleRate);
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

void AudioClipEditorPanel::onResize(int width, int height) {
    WindowPanel::onResize(width, height);
    if (!m_surface)
        return;
    const auto bounds = m_surface->getBounds();
    const float x = bounds.x + kPad, w = std::max(0.0f, bounds.width - kPad * 2.0f);

    // 1 · Header: the name over its facts and its output at the left; Linked and Play at the right.
    const float playW = 104.0f, linkW = 84.0f, keyY = bounds.y + 14.0f;
    m_playButton->setBounds({x + w - playW, keyY, playW, 30.0f});
    m_linkButton->setBounds({x + w - playW - 8.0f - linkW, keyY + 1.0f, linkW, 28.0f});
    const float textW = std::max(0.0f, w - playW - linkW - 24.0f);
    m_sourceNameLabel->setBounds({x + 4.0f, bounds.y + 10.0f, textW, 22.0f});
    const float chipW = std::min(140.0f, textW * 0.4f), onW = 50.0f;
    const float metaW = std::max(0.0f, textW - chipW - onW - 8.0f);
    m_sourceMetaLabel->setBounds({x + 4.0f, bounds.y + 34.0f, std::min(metaW, 230.0f), 16.0f});
    const float onX = x + 4.0f + std::min(metaW, 230.0f) + 8.0f;
    m_routeLabel->setBounds({onX, bounds.y + 34.0f, onW, 16.0f});
    m_routePicker->setTriggerBounds({onX + onW, bounds.y + 30.0f, chipW, 24.0f});

    // 6 · Results, at the foot; 5 · the whole clip above it; 4 · the picked piece above that; the strips take the rest.
    const float resultY = bounds.bottom() - kResultRowHeight + 4.0f;
    const float clipY = resultY - kClipRowHeight;
    const float pieceY = clipY - kPieceRowHeight;
    const float toolY = bounds.y + kHeaderHeight;
    layoutPiecesUI(x, toolY, w, toolY + kToolRowHeight, pieceY - 4.0f, pieceY);

    static_cast<AudioClipEditorSurface*>(m_surface.get())->ruleY = clipY;
    m_wholeClipLabel->setBounds({x + 4.0f, clipY + 12.0f, 120.0f, 12.0f});
    // Eight knobs spread across the row; at the minimum width they still fit (8 x 56 + gaps < 628).
    const float knobW = 56.0f, knobH = 66.0f;
    const float step = std::max(knobW, (w - knobW) / static_cast<float>(kClipKnobCount - 1));
    for (int k = 0; k < kClipKnobCount; ++k)
        m_clipKnobs[k]->setBounds({x + std::min(step * static_cast<float>(k), w - knobW), clipY + 30.0f, knobW, knobH});

    m_clipMenuButton->setBounds({x, resultY, 78.0f, 28.0f});
    const float sendW = 128.0f, bounceW = 146.0f;
    m_sendButton->setBounds({x + w - sendW, resultY, sendW, 28.0f});
    m_bounceButton->setBounds({x + w - sendW - 8.0f - bounceW, resultY, bounceW, 28.0f});
}

void AudioClipEditorPanel::onThemeChanged(const AestraUI::NUIThemeProperties& themeProps) {
    m_sourceNameLabel->setTextColor(themeColor("textPrimary"));
    for (const auto& label : {m_sourceMetaLabel, m_routeLabel, m_wholeClipLabel})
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
    show(m_clipMenuButton, "Clip", "Denoising\xE2\x80\xA6", job.active && !bounce);
    show(m_bounceButton, "Bounce to new clip", "Bouncing\xE2\x80\xA6", bounce);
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
