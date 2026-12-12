// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The clip editor's pieces (CE-2, FD-107): the tool row, the piece actions, Link and Play clip, and the editor's keys.
// The model, sound and undo are CE-1 (AudioPieces.h, SetAudioPiecesCommand); this file only edits through them.
#include "AudioClipEditorPanel.h"
#include "ClipKnob.h"
#include "ClipPiecesView.h"
#include "Commands/SendPiecesToArsenalCommand.h"
#include "Commands/SetAudioPiecesCommand.h"
#include "IO/SamplePool.h"
#include "Models/AudioPiecesEdit.h"
#include "Models/AudioPiecesHits.h"
#include "Models/AudioPiecesRender.h"
#include "Models/ClipRenderService.h"
#include "NUIButton.h"
#include "NUILabel.h"
#include "NUIThemeSystem.h"
#include "TrackManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <initializer_list>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
// Snap and the grid slicing, in beats. Bars are 4 beats, as everywhere else in Aestra today.
struct Step {
    const char* label;
    double beats;
};
constexpr Step kSnapSteps[] = {
    {"Snap off", 0.0}, {"Snap 1/4", 1.0}, {"Snap 1/8", 0.5}, {"Snap 1/16", 0.25}, {"Snap 1/32", 0.125}};
constexpr int kEvenCounts[] = {4, 8, 16, 32};
constexpr Step kGridSteps[] = {{"Bar", 4.0}, {"1/4", 1.0}, {"1/8", 0.5}, {"1/16", 0.25}};
constexpr float kSliceFades[] = {0.0f, 2.0f, 5.0f, 10.0f, 20.0f};
enum PieceAction { kReverse, kDuplicate, kRemove, kShuffle, kSourceOrder, kPieceActionCount };
constexpr const char* kPieceActionNames[] = {"Reverse piece", "Duplicate", "Remove", "Shuffle", "Source order"};
constexpr double kMaxPlaySeconds = 120.0; // Play clip renders at most this much of a long clip

NUIColor themed(const char* name) {
    return NUIThemeManager::getInstance().getColor(name);
}

std::shared_ptr<NUIButton> makeKey(const std::string& text, const std::string& tip = {}) {
    auto b = std::make_shared<NUIButton>(text);
    b->setStyle(NUIButton::Style::Text);
    b->setFontSize(12.0f);
    b->setCornerRadius(2.0f);
    b->setGlowEnabled(false);   // owner rule: no glow
    b->setBorderEnabled(false); // flat keys, no outline
    b->setBackgroundColor(themed("surfaceTertiary"));
    b->setHoverColor(themed("surfaceRaised"));
    b->setPressedColor(themed("surfaceRaised"));
    b->setTextColor(themed("textSecondary"));
    if (!tip.empty())
        b->setTooltip(tip);
    return b;
}

/// A key that reads as on: the accent fill, as the Link toggle and the current tool do.
void showOn(const std::shared_ptr<NUIButton>& b, bool on) {
    b->setBackgroundColor(on ? themed("accentPrimary").withAlpha(0.22f) : themed("surfaceTertiary"));
    b->setTextColor(on ? themed("textPrimary") : themed("textSecondary"));
}
} // namespace

void AudioClipEditorPanel::buildPiecesUI() {
    m_linkButton = makeKey("Link", "Linked: Play and Space play this clip. Unlinked: they play the song.");
    m_linkButton->setOnClick([this]() {
        m_linked = !m_linked;
        if (!m_linked)
            stopClipPlay();
        syncPlayButton();
    });
    m_playButton = makeKey("Play song");
    m_playButton->setOnClick([this]() { togglePlay(); });

    m_selectToolButton = makeKey("Select", "Pick pieces (V)");
    m_selectToolButton->setOnClick([this]() {
        m_sliceTool = false;
        syncToolButtons();
    });
    m_sliceToolButton = makeKey("Slice", "Click the source to cut it; click a line to remove it (C)");
    m_sliceToolButton->setOnClick([this]() {
        m_sliceTool = true;
        syncToolButtons();
    });
    m_sliceByLabel = std::make_shared<NUILabel>("Slice by");
    m_sliceByLabel->setFontSize(11.0f);
    m_sliceByLabel->setTextColor(themed("textMuted"));
    for (int i = 0; i < 4; ++i) {
        auto b = makeKey(std::to_string(kEvenCounts[i]), "Cut into " + std::to_string(kEvenCounts[i]) + " even pieces");
        b->setOnClick([this, i]() { sliceBy(i); });
        m_sliceByButtons.push_back(b);
    }
    for (int i = 0; i < 4; ++i) {
        auto b =
            makeKey(kGridSteps[i].label, std::string("Cut on every ") + kGridSteps[i].label + " at the clip's speed");
        b->setOnClick([this, i]() { sliceBy(4 + i); });
        m_sliceByButtons.push_back(b);
    }
    // CE-4: Slice by drum hits, and how readily a hit counts.
    m_hitsButton = makeKey("Hits", "Cut before every drum hit");
    m_hitsButton->setOnClick([this]() { sliceByHits(); });
    m_hitsSensitivityButton =
        makeKey("Med", "How readily a hit counts: Low takes the clear ones, High the ghost notes");
    m_hitsSensitivityButton->setOnClick([this]() {
        m_hitSensitivity = (m_hitSensitivity + 1) % 3;
        m_hitsSensitivityButton->setText(m_hitSensitivity == 0 ? "Low" : m_hitSensitivity == 1 ? "Med" : "High");
    });
    m_snapButton = makeKey(kSnapSteps[m_snapIndex].label, "Where a click cuts: on this grid (click to change)");
    m_snapButton->setOnClick([this]() {
        m_snapIndex = (m_snapIndex + 1) % static_cast<int>(std::size(kSnapSteps));
        syncToolButtons();
    });
    m_zeroCrossButton = makeKey("Zero-cross", "Move every cut to the nearest silent point, so slices never click");
    m_zeroCrossButton->setOnClick([this]() {
        m_zeroCross = !m_zeroCross;
        syncToolButtons();
    });
    m_sliceFadeButton = makeKey("Fades 2 ms", "A short fade at both ends of every piece (click to change)");
    m_sliceFadeButton->setOnClick([this]() {
        AudioPieceList after = currentPieces();
        size_t at = 0;
        while (at < std::size(kSliceFades) && kSliceFades[at] != after.sliceFadeMs)
            ++at;
        after.sliceFadeMs = kSliceFades[(at + 1) % std::size(kSliceFades)];
        applyPieces(after, "Slice fades");
    });
    for (int i = 0; i < kPieceActionCount; ++i) {
        auto b = makeKey(kPieceActionNames[i]);
        b->setOnClick([this, i]() { pieceAction(i); });
        m_pieceButtons.push_back(b);
    }

    m_piecesView->onCut = [this](uint64_t frame) { cutAt(frame); };
    m_piecesView->onRemoveCut = [this](uint64_t cut) {
        AudioPieceList after = currentPieces();
        if (AudioPieces::removeCut(after, cut))
            applyPieces(after, "Remove slice line");
    };
    m_piecesView->onSelect = [this](int) { syncToolButtons(); };
    m_piecesView->onMovePiece = [this](size_t from, size_t slot) {
        AudioPieceList after = currentPieces();
        const size_t to = AudioPieces::movePiece(after, from, slot);
        if (applyPieces(after, "Drag piece"))
            selectPiece(static_cast<int>(to));
    };

    // CE-3: the picked piece's own Gain and Pitch, on top of the clip's.
    m_pieceKnobsLabel = std::make_shared<NUILabel>("PIECE");
    m_pieceKnobsLabel->setFontSize(10.0f);
    m_pieceKnobsLabel->setTextColor(themed("textMuted"));
    const auto fmt = [](float v, const char* unit) {
        char text[24];
        std::snprintf(text, sizeof(text), "%+.1f %s", static_cast<double>(v), unit);
        return std::string(std::fabs(v) < 0.05f ? (std::string("0 ") + unit) : text);
    };
    m_pieceGainKnob =
        std::make_shared<ClipKnob>("Gain", -24.0f, 12.0f, 0.0f, true, [fmt](float v) { return fmt(v, "dB"); });
    m_piecePitchKnob =
        std::make_shared<ClipKnob>("Pitch", -24.0f, 24.0f, 0.0f, true, [fmt](float v) { return fmt(v, "st"); });
    wireKnob(m_pieceGainKnob, true);
    wireKnob(m_piecePitchKnob, false);
    m_sendButton = makeKey("Send to Arsenal", "Every piece becomes a sampler pad in the Arsenal (one undo step)");
    m_sendButton->setBackgroundColor(themed("accentPrimary").withAlpha(0.22f));
    m_sendButton->setTextColor(themed("textPrimary"));
    m_sendButton->setOnClick([this]() { sendToArsenal(); });

    for (const auto& c : std::initializer_list<std::shared_ptr<NUIComponent>>{
             m_linkButton, m_playButton, m_selectToolButton, m_sliceToolButton, m_sliceByLabel, m_snapButton,
             m_zeroCrossButton, m_sliceFadeButton, m_pieceKnobsLabel, m_pieceGainKnob, m_piecePitchKnob, m_sendButton,
             m_hitsButton, m_hitsSensitivityButton})
        m_surface->addChild(c);
    for (const auto& b : m_sliceByButtons)
        m_surface->addChild(b);
    for (const auto& b : m_pieceButtons)
        m_surface->addChild(b);
    syncToolButtons();
    syncPlayButton();
}

void AudioClipEditorPanel::layoutPiecesUI(float x, float toolY, float width, float stripTop, float stripBottom,
                                          float pieceY) {
    const float h = 24.0f, gap = 4.0f;
    // Tools | Slice by 4 8 16 32 Bar 1/4 1/8 1/16 | Snap | Zero-cross | Fades, shrinking together when narrow.
    const float want = 60 * 2 + 54 + 8 * 34 + 80 + 74 + 78 + 76 + gap * 13 + 32;
    const float k = std::clamp(width / want, 0.5f, 1.0f);
    float at = x;
    const auto place = [&](const std::shared_ptr<NUIComponent>& c, float w, float after) {
        c->setBounds({at, toolY, w * k, h});
        at += (w + after) * k;
    };
    place(m_selectToolButton, 60.0f, 1.0f);
    place(m_sliceToolButton, 60.0f, 12.0f);
    place(m_sliceByLabel, 50.0f, gap);
    for (size_t i = 0; i < m_sliceByButtons.size(); ++i)
        place(m_sliceByButtons[i], 34.0f, i == 3 ? 8.0f : 1.0f);
    place(m_hitsButton, 40.0f, 1.0f);
    place(m_hitsSensitivityButton, 40.0f, 8.0f);
    place(m_snapButton, 74.0f, gap);
    place(m_zeroCrossButton, 78.0f, gap);
    place(m_sliceFadeButton, 76.0f, gap);

    // Too short to read (the panel squeezed under its minimum): no strips rather than strips over other rows.
    const bool roomy = stripBottom - stripTop >= 60.0f;
    m_piecesView->setVisible(roomy);
    // The piece knobs stand at the right of Plays as (CE-3); the strips take the rest of the width.
    const float knobW = 56.0f, knobH = 66.0f, knobsW = knobW * 2.0f + 4.0f;
    const bool knobsFit = roomy && stripBottom - stripTop >= knobH + 18.0f && width > knobsW + 300.0f;
    const float stripW = knobsFit ? width - knobsW - 12.0f : width;
    m_piecesView->setBounds(roomy ? NUIRect{x, stripTop, stripW, stripBottom - stripTop} : NUIRect{});
    for (const auto& c :
         std::initializer_list<std::shared_ptr<NUIComponent>>{m_pieceKnobsLabel, m_pieceGainKnob, m_piecePitchKnob})
        c->setVisible(knobsFit);
    if (knobsFit) {
        const float kx = x + width - knobsW;
        m_pieceKnobsLabel->setBounds({kx, stripBottom - knobH - 18.0f, knobsW, 14.0f});
        m_pieceGainKnob->setBounds({kx, stripBottom - knobH, knobW, knobH});
        m_piecePitchKnob->setBounds({kx + knobW + 4.0f, stripBottom - knobH, knobW, knobH});
    }

    // The piece actions under Plays as; the key hint takes what is left of the row.
    at = x;
    const float pieceW[] = {98.0f, 80.0f, 70.0f, 70.0f, 96.0f};
    const float pk = std::clamp(width * 0.62f / (98 + 80 + 70 + 70 + 96 + gap * 4), 0.5f, 1.0f);
    for (int i = 0; i < kPieceActionCount; ++i) {
        m_pieceButtons[i]->setBounds({at, pieceY, pieceW[i] * pk, h});
        at += (pieceW[i] + gap) * pk;
    }
    const float sendW = 120.0f * pk;
    m_sendButton->setBounds({x + width - sendW, pieceY, sendW, h});
    m_waveformHintLabel->setBounds({at + 8.0f, pieceY + 5.0f, std::max(0.0f, x + width - sendW - at - 16.0f), 14.0f});
}

// --- the model ----------------------------------------------------------------------------------------------------

AudioPieceList AudioClipEditorPanel::currentPieces() const {
    AudioPieceList list;
    if (const auto* pattern = m_trackManager ? m_trackManager->getPatternManager().getPattern(m_patternId) : nullptr)
        if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
            list = payload->pieces;
    AudioPieces::ensurePieces(list, m_sourceFrames);
    return list;
}

void AudioClipEditorPanel::refreshPieces() {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern) || m_sourceFrames == 0)
        return;
    if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
        m_shownPieces = payload->pieces;
    const double bpm = std::max(1.0, m_trackManager->getPlaylistModel().getBPM());
    const auto clipFrames = static_cast<uint64_t>(std::max(0.0, clip->durationBeats * 60.0 / bpm * m_sourceRate));
    m_piecesView->setPieces(m_shownPieces, m_workingEdits.playbackRate, m_workingEdits.pitchSemitones, clipFrames);
    m_piecesView->setSnapFrames(snapFrames());
    if (m_clipPlaying)
        m_renderWanted = true; // hear the edit: pollClipPlay re-renders and carries on from the same place
    syncToolButtons();
}

bool AudioClipEditorPanel::applyPieces(const AudioPieceList& after, const std::string& name) {
    if (!m_trackManager || !m_patternId.isValid())
        return false;
    AudioPieceList before;
    if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId))
        if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
            before = payload->pieces;
    if (after == before)
        return false; // nothing changed: no empty undo step
    m_trackManager->getCommandHistory().pushAndExecute(
        std::make_shared<SetAudioPiecesCommand>(*m_trackManager, m_patternId, before, after, name));
    refreshPieces();
    if (m_onClipEditsCommitted)
        m_onClipEditsCommitted(); // the timeline redraws the clip's pieces
    return true;
}

double AudioClipEditorPanel::framesPerBeat() const {
    const double bpm = m_trackManager ? m_trackManager->getPlaylistModel().getBPM() : 120.0;
    return AudioPieces::sourceFramesPerBeat(m_sourceRate, bpm, m_workingEdits.playbackRate,
                                            m_workingEdits.pitchSemitones);
}

double AudioClipEditorPanel::snapFrames() const {
    return framesPerBeat() * kSnapSteps[m_snapIndex].beats;
}

float AudioClipEditorPanel::sourceMono(uint64_t frame) const {
    const auto* pattern = m_trackManager ? m_trackManager->getPatternManager().getPattern(m_patternId) : nullptr;
    const auto* payload = pattern ? std::get_if<AudioSlicePayload>(&pattern->payload) : nullptr;
    const auto* source = payload ? m_trackManager->getSourceManager().getSource(payload->audioSourceId) : nullptr;
    const auto* buffer = source ? source->getRawBuffer() : nullptr;
    if (!buffer || frame >= buffer->numFrames)
        return 0.0f;
    float sum = 0.0f;
    for (uint32_t c = 0; c < buffer->numChannels; ++c)
        sum += buffer->sampleAt(frame * buffer->numChannels + c);
    return sum;
}

void AudioClipEditorPanel::cutAt(uint64_t frame) {
    const uint64_t at = AudioPieces::placeCut(frame, snapFrames(), m_zeroCross, m_sourceRate, m_sourceFrames,
                                              [this](uint64_t f) { return sourceMono(f); });
    AudioPieceList after = currentPieces();
    // The picked piece stays picked: a cut in a piece before it shifts it one place right.
    int picked = m_piecesView->selected();
    for (int i = 0; i < picked && i < static_cast<int>(after.pieces.size()); ++i)
        if (at > after.pieces[i].start && at < after.pieces[i].end()) {
            ++picked;
            break;
        }
    if (AudioPieces::cutAt(after, at, m_sourceFrames) && applyPieces(after, "Cut"))
        selectPiece(picked);
}

void AudioClipEditorPanel::sliceBy(int which) {
    if (m_sourceFrames == 0)
        return;
    std::vector<uint64_t> cuts;
    std::string name;
    if (which < 4) {
        cuts = AudioPieces::evenCuts(m_sourceFrames, kEvenCounts[which]);
        name = "Slice into " + std::to_string(kEvenCounts[which]);
    } else {
        cuts = AudioPieces::gridCuts(m_sourceFrames, framesPerBeat() * kGridSteps[which - 4].beats);
        name = std::string("Slice by ") + kGridSteps[which - 4].label;
    }
    if (m_zeroCross)
        for (auto& c : cuts)
            c = AudioPieces::placeCut(c, 0.0, true, m_sourceRate, m_sourceFrames,
                                      [this](uint64_t f) { return sourceMono(f); });
    const float fades = currentPieces().sliceFadeMs;
    if (applyPieces(AudioPieces::sliceAt(cuts, m_sourceFrames, fades), name))
        selectPiece(-1);
}

void AudioClipEditorPanel::pieceAction(int which) {
    const int picked = m_piecesView->selected();
    AudioPieceList after = currentPieces();
    bool changed = false;
    int select = picked;
    switch (which) {
    case kReverse:
        changed = picked >= 0 && AudioPieces::reversePiece(after, static_cast<size_t>(picked));
        break;
    case kDuplicate:
        changed = picked >= 0 && AudioPieces::duplicatePiece(after, static_cast<size_t>(picked));
        select = picked + 1; // the copy, so D D D lays a run
        break;
    case kRemove:
        changed = picked >= 0 && AudioPieces::removePiece(after, static_cast<size_t>(picked));
        select = std::min(picked, static_cast<int>(after.pieces.size()) - 1);
        break;
    case kShuffle:
        changed = AudioPieces::shufflePieces(
            after, static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
        break;
    case kSourceOrder:
        changed = AudioPieces::sourceOrder(after, m_sourceFrames);
        select = -1;
        break;
    default:
        break;
    }
    if (changed && applyPieces(after, kPieceActionNames[which]))
        selectPiece(select);
}

void AudioClipEditorPanel::selectPiece(int piece) {
    m_piecesView->setSelected(piece);
    syncToolButtons(); // the knobs show the piece now picked, so the next turn starts from its own values
}

void AudioClipEditorPanel::syncToolButtons() {
    if (!m_selectToolButton)
        return;
    showOn(m_selectToolButton, !m_sliceTool);
    showOn(m_sliceToolButton, m_sliceTool);
    m_piecesView->setTool(m_sliceTool ? ClipPiecesView::Tool::Slice : ClipPiecesView::Tool::Select);
    m_snapButton->setText(kSnapSteps[m_snapIndex].label);
    showOn(m_snapButton, m_snapIndex != 0);
    showOn(m_zeroCrossButton, m_zeroCross);
    m_piecesView->setSnapFrames(snapFrames());
    const float fades = currentPieces().sliceFadeMs;
    m_sliceFadeButton->setText(fades <= 0.0f ? "Fades off"
                                             : "Fades " + std::to_string(static_cast<int>(fades)) + " ms");
    const int pickedIndex = m_piecesView->selected();
    const bool picked = pickedIndex >= 0;
    if (m_pieceGainKnob) {
        const AudioPieceList list = currentPieces();
        const bool valid = picked && pickedIndex < static_cast<int>(list.pieces.size());
        m_pieceGainKnob->setEnabled(valid);
        m_piecePitchKnob->setEnabled(valid);
        if (!m_pieceGainKnob->isTurning())
            m_pieceGainKnob->setValue(valid ? list.pieces[pickedIndex].gainDb : 0.0f);
        if (!m_piecePitchKnob->isTurning())
            m_piecePitchKnob->setValue(valid ? list.pieces[pickedIndex].pitchSemitones : 0.0f);
        m_sendButton->setEnabled(!m_sendJob.valid());
    }
    m_pieceButtons[kReverse]->setEnabled(picked);
    m_pieceButtons[kDuplicate]->setEnabled(picked);
    m_pieceButtons[kRemove]->setEnabled(picked && currentPieces().pieces.size() > 1);
    repaint();
}

// --- CE-3: piece knobs and Send to Arsenal ----------------------------------------------------------------------

// A turn is heard and seen as it happens (the pattern changes live), then lands as one undo step from where it began.
void AudioClipEditorPanel::wireKnob(const std::shared_ptr<ClipKnob>& knob, bool gain) {
    knob->onBegin = [this]() {
        m_knobTurning = true;
        m_knobPiece = m_piecesView->selected();
        m_knobBefore = {};
        if (const auto* pattern =
                m_trackManager ? m_trackManager->getPatternManager().getPattern(m_patternId) : nullptr)
            if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
                m_knobBefore = payload->pieces;
    };
    knob->onChange = [this, gain](float value) {
        const int picked = m_knobPiece; // not the selection now: one turn, one piece
        AudioPieceList list = currentPieces();
        if (picked < 0 || picked >= static_cast<int>(list.pieces.size()) || !m_trackManager)
            return;
        (gain ? list.pieces[picked].gainDb : list.pieces[picked].pitchSemitones) = value;
        SetAudioPiecesCommand::apply(*m_trackManager, m_patternId, list);
        refreshPieces();
        if (m_onClipEditsCommitted)
            m_onClipEditsCommitted();
    };
    knob->onEnd = [this, gain]() {
        m_knobTurning = false;
        m_knobPiece = -1;
        AudioPieceList after;
        if (const auto* pattern =
                m_trackManager ? m_trackManager->getPatternManager().getPattern(m_patternId) : nullptr)
            if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
                after = payload->pieces;
        if (after == m_knobBefore)
            return;
        m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<SetAudioPiecesCommand>(
            *m_trackManager, m_patternId, m_knobBefore, after, gain ? "Piece gain" : "Piece pitch"));
        refreshPieces();
    };
}

// Each piece is rendered as it sounds (the clip's speed and pitch, the piece's own, its gain and slice fades) and
// written to its own file off the UI thread; the pads are added when that lands (pollSendToArsenal).
void AudioClipEditorPanel::sendToArsenal() {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (m_sendJob.valid() || !resolveClip(clip, pattern))
        return;
    const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload);
    const auto* source = payload ? m_trackManager->getSourceManager().getSource(payload->audioSourceId) : nullptr;
    std::shared_ptr<const AudioBufferData> buffer = source ? source->getBuffer() : nullptr;
    if (!buffer || !buffer->isValid())
        return;
    const AudioPieceList list = currentPieces();
    const ClipEdits edits = m_workingEdits;
    const std::string dir = m_trackManager->renderRootDirectory();
    const std::string base = clip->name.empty() ? std::string("Clip") : clip->name;
    m_sendClip = m_clipId;
    m_sendGeneration = m_trackManager->getPlaylistModel().contentGeneration();
    m_sendButton->setText("Sending\xE2\x80\xA6");
    m_sendButton->setEnabled(false);
    m_sendJob = std::async(std::launch::async, [buffer, list, edits, dir, base]() {
        std::vector<std::pair<std::string, std::string>> pads;
        for (size_t i = 0; i < list.pieces.size(); ++i) {
            AudioPieceList one = list;
            one.pieces = {list.pieces[i]};
            auto rendered = AudioPieces::renderPieces(*buffer, one, edits.playbackRate, edits.pitchSemitones,
                                                      edits.gainLinear, UINT64_MAX / 4);
            if (rendered.frames == 0)
                continue;
            AudioBufferData out;
            out.sampleRate = rendered.sampleRate;
            out.numChannels = 2;
            out.numFrames = rendered.frames;
            out.interleavedData = std::move(rendered.stereo);
            const std::string name = base + " " + std::to_string(i + 1);
            const std::string path = ClipRenderService::writeRenderedFile(out, dir, name);
            if (!path.empty())
                pads.emplace_back(name, path);
        }
        return pads;
    });
}

void AudioClipEditorPanel::pollSendToArsenal() {
    if (!m_sendJob.valid() || m_sendJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    const auto written = m_sendJob.get();
    m_sendButton->setText("Send to Arsenal");
    m_sendButton->setEnabled(true);
    if (written.empty() || !m_trackManager)
        return;
    // The project changed under the send (New, Open, a reload of the same project, the clip deleted): these pads
    // belong to a project that is gone. A reload restores the same clip IDs, so the generation is what tells.
    auto& playlist = m_trackManager->getPlaylistModel();
    if (playlist.contentGeneration() != m_sendGeneration || !playlist.getClip(m_sendClip)) {
        std::error_code ignored;
        for (const auto& [name, path] : written)
            std::filesystem::remove(path, ignored);
        return;
    }
    std::vector<SendPiecesToArsenalCommand::Pad> pads;
    for (const auto& [name, path] : written)
        pads.push_back({name, path});
    auto command = std::make_shared<SendPiecesToArsenalCommand>(m_trackManager->getUnitManager(), std::move(pads));
    m_trackManager->getCommandHistory().pushAndExecute(command);
    if (m_onSentToArsenal)
        m_onSentToArsenal(command->unitIds().size());
}

// --- CE-4: Slice by drum hits -------------------------------------------------------------------------------------

// The hits are found off the UI thread (the whole recording is read); the cuts land as one "Slice by hits" step.
void AudioClipEditorPanel::sliceByHits() {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (m_hitsJob.valid() || !resolveClip(clip, pattern))
        return;
    const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload);
    const auto* source = payload ? m_trackManager->getSourceManager().getSource(payload->audioSourceId) : nullptr;
    std::shared_ptr<const AudioBufferData> buffer = source ? source->getBuffer() : nullptr;
    if (!buffer || !buffer->isValid())
        return;
    const auto sensitivity = static_cast<AudioPieces::HitSensitivity>(m_hitSensitivity);
    m_hitsButton->setEnabled(false);
    m_hitsPattern = m_patternId; // the cuts belong to this pattern, in this project (pollHits checks both)
    m_hitsGeneration = m_trackManager->getPlaylistModel().contentGeneration();
    m_hitsJob = std::async(std::launch::async, [buffer, sensitivity]() {
        const uint32_t ch = std::max<uint32_t>(1, buffer->numChannels);
        // The loudest channel, not the channels' average: a stereo recording whose channels are opposite in polarity
        // averages to silence, and its hits would vanish (CE-4 review). hitCuts reads levels, never signs.
        return AudioPieces::hitCuts(buffer->numFrames, static_cast<double>(buffer->sampleRate), sensitivity,
                                    [&](uint64_t f) {
                                        float level = 0.0f;
                                        for (uint32_t c = 0; c < ch; ++c)
                                            level = std::max(level, std::fabs(buffer->sampleAt(f * ch + c)));
                                        return level;
                                    });
    });
}

void AudioClipEditorPanel::pollHits() {
    if (!m_hitsJob.valid() || m_hitsJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    auto cuts = m_hitsJob.get();
    m_hitsButton->setEnabled(true);
    // Another clip opened, or the project changed, while the hits were found: these cuts are not for what is open now.
    if (m_patternId != m_hitsPattern ||
        (m_trackManager && m_trackManager->getPlaylistModel().contentGeneration() != m_hitsGeneration))
        return;
    // A hit's cut moves back to a zero crossing, never forward past its onset (the attack stays whole in its piece).
    if (m_zeroCross)
        for (auto& c : cuts)
            c = AudioPieces::zeroCrossBefore(c, static_cast<uint64_t>(m_sourceRate * 0.005),
                                             [this](uint64_t f) { return sourceMono(f); });
    if (cuts.empty() || m_sourceFrames == 0)
        return;
    const float fades = currentPieces().sliceFadeMs;
    if (applyPieces(AudioPieces::sliceAt(cuts, m_sourceFrames, fades), "Slice by hits"))
        selectPiece(-1);
}

// --- keys ---------------------------------------------------------------------------------------------------------

void AudioClipEditorPanel::notePointerPress(const NUIPoint& position) {
    m_hasKeys = isVisible() && getBounds().contains(position);
}

bool AudioClipEditorPanel::handleKey(const NUIKeyEvent& event) {
    if (!isVisible() || !event.pressed)
        return false;
    const bool ctrl = static_cast<bool>(event.modifiers & NUIModifiers::Ctrl) ||
                      static_cast<bool>(event.modifiers & NUIModifiers::Alt);
    if (event.keyCode == NUIKeyCode::Space && m_linked && !ctrl) {
        if (!event.repeat)
            togglePlay();
        return true; // linked: Space is the clip's, the song stays where it is
    }
    if (m_hasKeys && m_knobTurning)
        return true; // a piece knob is held: its turn lands as one step before any key edits the pieces
    if (!m_hasKeys || ctrl)
        return false;
    const bool shift = static_cast<bool>(event.modifiers & NUIModifiers::Shift);
    const int picked = m_piecesView->selected();
    const int count = static_cast<int>(currentPieces().pieces.size());
    switch (event.keyCode) {
    case NUIKeyCode::V:
        m_sliceTool = false;
        syncToolButtons();
        return true;
    case NUIKeyCode::C:
        m_sliceTool = true;
        syncToolButtons();
        return true;
    case NUIKeyCode::Left:
    case NUIKeyCode::Right: {
        const int dir = event.keyCode == NUIKeyCode::Left ? -1 : 1;
        if (shift && picked >= 0) {
            AudioPieceList after = currentPieces();
            const size_t to = AudioPieces::nudgePiece(after, static_cast<size_t>(picked), dir);
            if (applyPieces(after, "Move piece"))
                selectPiece(static_cast<int>(to));
        } else if (count > 0) {
            selectPiece(picked < 0 ? (dir > 0 ? 0 : count - 1) : std::clamp(picked + dir, 0, count - 1));
        }
        return true;
    }
    case NUIKeyCode::R:
        pieceAction(kReverse);
        return true;
    case NUIKeyCode::D:
        pieceAction(kDuplicate);
        return true;
    case NUIKeyCode::Delete:
    case NUIKeyCode::Backspace:
        pieceAction(kRemove);
        return true;
    default:
        return false;
    }
}

// --- Play clip ----------------------------------------------------------------------------------------------------

void AudioClipEditorPanel::syncPlayButton() {
    if (!m_playButton)
        return;
    showOn(m_linkButton, m_linked);
    m_linkButton->setText(m_linked ? "Linked" : "Link");
    const bool songPlaying = m_play.songPlaying && m_play.songPlaying();
    if (m_linked)
        m_playButton->setText(m_clipPlaying ? "Stop clip" : "Play clip");
    else
        m_playButton->setText(songPlaying ? "Stop song" : "Play song");
    repaint();
}

void AudioClipEditorPanel::togglePlay() {
    if (!m_linked) {
        if (m_play.toggleSong)
            m_play.toggleSong();
        syncPlayButton();
        return;
    }
    if (m_clipPlaying) {
        stopClipPlay();
    } else {
        if (m_play.songPlaying && m_play.songPlaying() && m_play.stopSong)
            m_play.stopSong(); // one thing plays at a time
        startClipPlay(0.0);
    }
    syncPlayButton();
}

// Renders the pieces off the UI thread (owner rule: no heavy work there), then loops them in the preview player.
void AudioClipEditorPanel::startClipPlay(double fromSeconds) {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!m_play.playLoop || !resolveClip(clip, pattern))
        return;
    const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload);
    const auto* source = payload ? m_trackManager->getSourceManager().getSource(payload->audioSourceId) : nullptr;
    std::shared_ptr<const AudioBufferData> buffer = source ? source->getBuffer() : nullptr;
    if (!buffer || !buffer->isValid())
        return;
    auto& playlist = m_trackManager->getPlaylistModel();
    const double rate = static_cast<double>(buffer->sampleRate);
    const double bpm = std::max(1.0, playlist.getBPM());
    const double seconds = std::min(kMaxPlaySeconds, clip->durationBeats * 60.0 / bpm);
    const auto clipFrames = static_cast<uint64_t>(std::max(0.0, seconds * rate));
    const double projectRate = std::max(1.0, playlist.getProjectSampleRate());
    const auto skip =
        static_cast<uint64_t>(static_cast<double>(playlist.getClipSourceStartSamples(*clip)) * rate / projectRate);
    const ClipEdits edits = m_workingEdits;
    const AudioPieceList list = payload->pieces;
    m_clipPlaying = true;
    m_renderWanted = false;
    m_playedSeconds = fromSeconds; // where to carry on from once the render lands (resolved in pollClipPlay)
    m_render = std::async(std::launch::async, [buffer, list, edits, clipFrames, skip]() {
        auto rendered = AudioPieces::renderPieces(*buffer, list, edits.playbackRate, edits.pitchSemitones,
                                                  edits.gainLinear, clipFrames, skip);
        auto out = std::make_shared<AudioBuffer>();
        out->channels = 2;
        out->sampleRate = rendered.sampleRate;
        out->numFrames = rendered.frames;
        out->data = std::move(rendered.stereo);
        return out;
    });
}

void AudioClipEditorPanel::stopClipPlay() {
    if (!m_clipPlaying)
        return;
    m_clipPlaying = false;
    m_renderWanted = false;
    if (m_play.stop)
        m_play.stop();
    m_piecesView->setPlayhead(-1);
    syncPlayButton();
}

void AudioClipEditorPanel::pollClipPlay() {
    pollSendToArsenal();
    pollHits();
    if (!m_clipPlaying) {
        if (m_playButton && !m_linked) {
            const bool songPlaying = m_play.songPlaying && m_play.songPlaying();
            if ((m_playButton->getText() == "Stop song") != songPlaying)
                syncPlayButton(); // the song started or stopped from elsewhere
        }
        return;
    }
    if (!isVisible() || !m_linked || (m_play.songPlaying && m_play.songPlaying())) {
        stopClipPlay(); // the panel closed, Link went off, or the song took over
        return;
    }
    if (m_render.valid()) {
        if (m_render.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        auto buffer = m_render.get();
        const double length =
            buffer && buffer->sampleRate > 0 ? static_cast<double>(buffer->numFrames) / buffer->sampleRate : 0.0;
        if (length <= 0.0 || !m_play.playLoop(buffer, std::fmod(m_playedSeconds, length))) {
            stopClipPlay();
            return;
        }
        m_playedSeconds = length;
        return;
    }
    const double at = m_play.position ? m_play.position() : 0.0;
    if (m_renderWanted) {
        startClipPlay(at); // an edit: render it and carry on from here
        return;
    }
    m_piecesView->setPlayhead(m_sourceRate > 0.0 ? static_cast<int64_t>(at * m_sourceRate) : -1);
}

} // namespace Audio
} // namespace Aestra
