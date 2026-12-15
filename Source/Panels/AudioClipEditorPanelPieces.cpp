// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The clip editor's pieces (CE-2, FD-107): the tool row, the piece actions, Link and Play clip, and the editor's keys.
// The model, sound and undo are CE-1 (AudioPieces.h, SetAudioPiecesCommand); this file only edits through them.
#include "AudioClipEditorPanel.h"
#include "ClipEditorMath.h"
#include "ClipKnob.h"
#include "ClipPiecesView.h"
#include "ClipSwitch.h"
#include "Commands/SendPiecesToArsenalCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/SetAudioPiecesCommand.h"
#include "Commands/SetClipEditsCommand.h"
#include "Commands/TrimClipCommand.h"
#include "IO/SamplePool.h"
#include "Models/AudioPiecesEdit.h"
#include "Models/AudioPiecesHits.h"
#include "Models/AudioPiecesRender.h"
#include "Models/ClipRenderService.h"
#include "NUIButton.h"
#include "NUIContextMenu.h"
#include "NUIIcon.h"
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
constexpr Step kSnapSteps[] = {{"Off", 0.0}, {"1/4", 1.0}, {"1/8", 0.5}, {"1/16", 0.25}, {"1/32", 0.125}};
constexpr int kEvenCounts[] = {4, 8, 16, 32};
constexpr Step kGridSteps[] = {{"bar", 4.0}, {"beat", 1.0}, {"1/8", 0.5}, {"1/16", 0.25}};
enum PieceAction { kReverse, kDuplicate, kRemove, kShuffle, kSourceOrder, kPieceActionCount };
constexpr const char* kPieceActionNames[] = {"Reverse piece", "Duplicate piece", "Remove piece", "Shuffle",
                                             "Back to source order"};
constexpr double kMaxPlaySeconds = 120.0; // Play clip renders at most this much of a long clip

// The piece row's glyphs, 24-unit strokes as NUIIcon's own set draws them.
constexpr const char* kReverseGlyph = R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
    stroke-linecap="round" stroke-linejoin="round"><path d="M19 8H5l3-3M5 16h14l-3 3"/></svg>)";
constexpr const char* kPlayGlyph = R"(<svg viewBox="0 0 24 24" fill="currentColor"><path d="M7 4v16l13-8z"/></svg>)";
constexpr const char* kStopGlyph = R"(<svg viewBox="0 0 24 24" fill="currentColor"><rect x="6" y="6" width="12" height="12" rx="1.5"/></svg>)";
constexpr const char* kMoreGlyph = R"(<svg viewBox="0 0 24 24" fill="currentColor"><circle cx="5" cy="12" r="2"/>
    <circle cx="12" cy="12" r="2"/><circle cx="19" cy="12" r="2"/></svg>)";

NUIColor themed(const char* name) {
    return NUIThemeManager::getInstance().getColor(name);
}

/// The Design Spec pill in a dense row: soft fill, the quiet hover, no outline, no glow.
std::shared_ptr<NUIButton> makePill(const std::string& text, const std::string& tip = {}) {
    auto b = std::make_shared<NUIButton>(text);
    b->setLook(NUIButton::Look::Soft, NUIButton::Tone::Neutral, NUIButton::HoverStrength::Quiet);
    b->setFontSize(11.5f);
    if (!tip.empty())
        b->setTooltip(tip);
    return b;
}

/// An icon button (Design Spec): no fill at rest, one step lighter on hover; its key is in the tooltip.
std::shared_ptr<NUIButton> makeIconKey(std::shared_ptr<NUIIcon> icon, const std::string& tip) {
    auto b = std::make_shared<NUIButton>("");
    b->setLook(NUIButton::Look::Quiet, NUIButton::Tone::Neutral, NUIButton::HoverStrength::Quiet);
    b->setIcon(std::move(icon));
    b->setTooltip(tip);
    return b;
}
} // namespace

void AudioClipEditorPanel::buildPiecesUI() {
    // Space plays: This clip (linked) or Song. It changes only when it is clicked; Play does what it says.
    m_spaceLabel = std::make_shared<NUILabel>("Space plays");
    m_spaceLabel->setFontSize(11.0f);
    m_spaceLabel->setTextColor(themed("textMuted"));
    m_spaceLabel->setAlignment(NUILabel::Alignment::Right);
    m_spaceSwitch = std::make_shared<ClipSwitch>(std::vector<std::string>{"This clip", "Song"});
    m_spaceSwitch->setSelected(1);
    m_spaceSwitch->setTooltip("What Play and Space play: just this clip on a loop, or the whole song");
    m_spaceSwitch->onChange = [this](size_t index) { setSpacePlaysClip(index == 0); };
    // The round violet Play: the panel's one accent action. Quiet hover: nothing grows, lifts or glows.
    m_playButton = std::make_shared<NUIButton>("");
    m_playButton->setLook(NUIButton::Look::Solid, NUIButton::Tone::Accent, NUIButton::HoverStrength::Quiet);
    m_playButton->setOnClick([this]() { togglePlay(); });

    // The tools: two plain text toggles (the chosen one on a fill), then the menus as plain text.
    const auto quiet = [](const std::string& text, const std::string& tip) {
        auto b = std::make_shared<NUIButton>(text);
        b->setLook(NUIButton::Look::Quiet, NUIButton::Tone::Neutral, NUIButton::HoverStrength::Quiet);
        b->setFontSize(12.0f);
        if (!tip.empty())
            b->setTooltip(tip);
        return b;
    };
    m_selectToolButton = quiet("Select", "Select (V) picks pieces and drags them into a new order");
    m_selectToolButton->setOnClick([this]() { setToolSlice(false); });
    m_sliceToolButton = quiet("Slice", "Slice (C) cuts the clip where you click; click a boundary to remove its cut");
    m_sliceToolButton->setOnClick([this]() { setToolSlice(true); });
    m_zoomOutButton = quiet("\xE2\x88\x92", "Zoom out");
    m_zoomOutButton->setOnClick([this]() { m_piecesView->zoomStep(-1); });
    m_zoomInButton = quiet("+", "Zoom in");
    m_zoomInButton->setOnClick([this]() { m_piecesView->zoomStep(+1); });
    m_fitButton = quiet("Fit", "Show the whole clip");
    m_fitButton->setOnClick([this]() { m_piecesView->fit(); });
    m_zoomLabel = std::make_shared<NUILabel>("100%");
    m_zoomLabel->setFontSize(11.0f);
    m_zoomLabel->setTextColor(themed("textSecondary"));
    m_zoomLabel->setAlignment(NUILabel::Alignment::Center);
    m_piecesView->onZoomChanged = [this]() { syncZoomUI(); };
    m_piecesView->onTrimPreview = [this](uint64_t start, uint64_t end) { previewTrim(start, end); };
    m_piecesView->onTrimCommit = [this](ClipPiecesView::Handle handle, uint64_t start, uint64_t end) {
        commitTrim(handle == ClipPiecesView::Handle::End ? 1 : 0, start, end);
    };
    m_sliceByButton = quiet(m_sliceByText, "Cut the whole clip: into even pieces, on the grid, or at drum hits");
    m_sliceByButton->setTrailingChevron(true);
    m_sliceByButton->setOnClick([this]() { showMenu(buildSliceByMenu(), m_sliceByButton); });
    m_snapButton = quiet("Snap", "Where a click cuts: on this grid, then at the nearest silent point");
    m_snapButton->setTrailingChevron(true);
    m_snapButton->setOnClick([this]() { showMenu(buildSnapMenu(), m_snapButton); });

    m_pieceButtons.push_back(makeIconKey(std::make_shared<NUIIcon>(kReverseGlyph), "Reverse   R"));
    m_pieceButtons.push_back(makeIconKey(NUIIcon::createCopyIcon(), "Duplicate   D"));
    m_pieceButtons.push_back(makeIconKey(NUIIcon::createTrashIcon(), "Remove   Del"));
    m_pieceButtons.push_back(makeIconKey(std::make_shared<NUIIcon>(kMoreGlyph), "Shuffle, back to source order"));
    m_pieceButtons[3]->setOpensMenu(true);
    for (int i = 0; i < 3; ++i)
        m_pieceButtons[i]->setOnClick([this, i]() { pieceAction(i); });
    m_pieceButtons[3]->setOnClick([this]() {
        auto menu = std::make_shared<NUIContextMenu>();
        menu->addItem(kPieceActionNames[kShuffle], [this]() { pieceAction(kShuffle); });
        menu->addItem(kPieceActionNames[kSourceOrder], [this]() { pieceAction(kSourceOrder); });
        showMenu(menu, m_pieceButtons[3]);
    });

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
    m_pieceLabel = std::make_shared<NUILabel>("");
    m_pieceLabel->setFontSize(10.0f);
    const auto fmt = [](float v, const char* unit) {
        char text[24];
        std::snprintf(text, sizeof(text), "%+.1f %s", static_cast<double>(v), unit);
        return std::string(std::fabs(v) < 0.05f ? (std::string("0 ") + unit) : text);
    };
    m_pieceGainKnob =
        std::make_shared<ClipKnob>("Gain", -24.0f, 12.0f, 0.0f, true, [fmt](float v) { return fmt(v, "dB"); });
    m_piecePitchKnob =
        std::make_shared<ClipKnob>("Pitch", -24.0f, 24.0f, 0.0f, true, [fmt](float v) { return fmt(v, "st"); });
    // A turn edits every picked piece (Ctrl+A picks them all; a plain pick is a set of one), taken
    // from the selection when the turn began — keys wait while a knob is held, so it cannot drift.
    const auto picked = [this](AudioPieceList& list) {
        std::vector<int> at = m_piecesView->selectedPieces();
        if (at.empty() && m_knobPiece >= 0)
            at = {m_knobPiece}; // the piece the turn began on, if the pick was cleared since
        std::vector<AudioPiece*> out;
        for (const int i : at)
            if (i >= 0 && i < static_cast<int>(list.pieces.size()))
                out.push_back(&list.pieces[i]);
        return out;
    };
    // A setter reports a change only if a value actually moved: a reset where every picked piece
    // already holds the default (or a drag pinned at the knob's end) is not an edit — no write,
    // no dirty flag, no undo step. A mixed pick still resets together.
    wirePiecesKnob(m_pieceGainKnob, "Piece gain", [picked](AudioPieceList& list, float v) {
        bool changed = false;
        for (auto* piece : picked(list)) {
            changed = changed || piece->gainDb != v;
            piece->gainDb = v;
        }
        return changed;
    });
    wirePiecesKnob(m_piecePitchKnob, "Piece pitch", [picked](AudioPieceList& list, float v) {
        bool changed = false;
        for (auto* piece : picked(list)) {
            changed = changed || piece->pitchSemitones != v;
            piece->pitchSemitones = v;
        }
        return changed;
    });
    // Slice fades live on the menu's choice row (AudioClipEditorPanel.cpp); there is no knob for them.
    m_sendButton = makePill("Send to Arsenal", "Every piece becomes a sampler pad in the Arsenal (one undo step)");
    m_sendButton->setOnClick([this]() { sendToArsenal(); });

    for (const auto& c : std::initializer_list<std::shared_ptr<NUIComponent>>{
             m_spaceLabel, m_spaceSwitch, m_playButton, m_selectToolButton, m_sliceToolButton, m_sliceByButton,
             m_snapButton, m_zoomOutButton, m_zoomLabel, m_zoomInButton, m_fitButton, m_pieceLabel, m_pieceGainKnob,
             m_piecePitchKnob, m_sendButton})
        m_surface->addChild(c);
    for (const auto& b : m_pieceButtons)
        m_surface->addChild(b);
    syncToolButtons();
    syncPlayButton();
    syncZoomUI();
}

// The menu system (rule 2): each way to slice is one row of its steps, and the last step used shows lit.
std::shared_ptr<NUIContextMenu> AudioClipEditorPanel::buildSliceByMenu() {
    auto menu = std::make_shared<NUIContextMenu>();
    const auto lit = [this](int row) { return m_slicePickRow == row ? m_slicePickChip : -1; };
    const auto picked = [this](int row, int chip) {
        m_slicePickRow = row;
        m_slicePickChip = chip;
    };
    menu->addChoiceRow("Even pieces", {"4", "8", "16", "32"}, lit(0), [this, picked](int i) {
        picked(0, i);
        sliceBy(i);
    });
    menu->addChoiceRow("On the grid", {"Bar", "Beat", "1/8", "1/16"}, lit(1), [this, picked](int i) {
        picked(1, i);
        sliceBy(4 + i);
    });
    // How readily a hit counts (CE-4): the clear hits, most of them, or every one down to the ghost notes.
    menu->addChoiceRow("At drum hits", {"Clear", "Most", "All"}, lit(2), [this, picked](int i) {
        picked(2, i);
        sliceByHits(i);
    });
    return menu;
}

std::shared_ptr<NUIContextMenu> AudioClipEditorPanel::buildSnapMenu() {
    auto menu = std::make_shared<NUIContextMenu>();
    menu->addChoiceRow("Snap to", {"Off", "1/4", "1/8", "1/16", "1/32"}, m_snapIndex, [this](int i) {
        m_snapIndex = i;
        syncToolButtons();
    });
    menu->addCheckbox("Cut at silent points", m_zeroCross, [this](bool on) {
        m_zeroCross = on;
        syncToolButtons();
    });
    return menu;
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
    const uint64_t clipFrames = clipFramesNow();
    m_shownClipFrames = clipFrames;
    m_shownStartFrames = clipStartFrames();
    m_piecesView->setStart(m_shownStartFrames);
    m_piecesView->setPieces(m_shownPieces, m_workingEdits.playbackRate, m_workingEdits.pitchSemitones, clipFrames);
    syncTrimKnobs();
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
        m_sliceByText = "Slice by " + std::to_string(kEvenCounts[which]) + " even";
    } else {
        cuts = AudioPieces::gridCuts(m_sourceFrames, framesPerBeat() * kGridSteps[which - 4].beats);
        name = std::string("Slice by ") + kGridSteps[which - 4].label;
        m_sliceByText = name;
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
    // Every picked piece (Ctrl+A picks them all); a plain pick is a set of one, as before.
    std::vector<int> sel = m_piecesView->selectedPieces();
    if (sel.empty() && picked >= 0)
        sel = {picked};
    AudioPieceList after = currentPieces();
    bool changed = false;
    int select = picked;
    switch (which) {
    case kReverse:
        for (const int i : sel)
            changed = AudioPieces::reversePiece(after, static_cast<size_t>(i)) || changed;
        break;
    case kDuplicate: {
        int firstCopied = -1; // the smallest pick whose copy was actually made (the piece limit can refuse the rest)
        for (auto it = sel.rbegin(); it != sel.rend(); ++it) { // back to front: earlier picks keep their index
            if (AudioPieces::duplicatePiece(after, static_cast<size_t>(*it))) {
                changed = true;
                firstCopied = *it;
            }
        }
        select = firstCopied >= 0 ? firstCopied + 1 : picked; // its copy, so D D D lays a run
        break;
    }
    case kRemove:
        for (auto it = sel.rbegin(); it != sel.rend(); ++it)
            changed = AudioPieces::removePiece(after, static_cast<size_t>(*it)) || changed;
        select = std::min(picked < 0 ? 0 : picked, static_cast<int>(after.pieces.size()) - 1);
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
    if (changed && applyPieces(after, kPieceActionNames[which])) {
        if (which == kReverse && sel.size() > 1)
            syncToolButtons(); // reversing moves no indices: the whole pick stays picked
        else
            selectPiece(select);
    }
}

void AudioClipEditorPanel::selectPiece(int piece) {
    m_piecesView->setSelected(piece);
    syncToolButtons(); // the knobs show the piece now picked, so the next turn starts from its own values
}

void AudioClipEditorPanel::syncToolButtons() {
    if (!m_selectToolButton)
        return;
    // The chosen tool sits on a fill; the other is plain text (the buttons' own looks, no outlines).
    m_selectToolButton->setLook(m_sliceTool ? NUIButton::Look::Quiet : NUIButton::Look::Soft, NUIButton::Tone::Neutral,
                                NUIButton::HoverStrength::Quiet);
    m_sliceToolButton->setLook(m_sliceTool ? NUIButton::Look::Soft : NUIButton::Look::Quiet, NUIButton::Tone::Neutral,
                               NUIButton::HoverStrength::Quiet);
    m_piecesView->setTool(m_sliceTool ? ClipPiecesView::Tool::Slice : ClipPiecesView::Tool::Select);
    m_snapButton->setText(m_snapIndex == 0 ? std::string("Snap off") : std::string("Snap ") + kSnapSteps[m_snapIndex].label);
    m_sliceByButton->setText(m_sliceByText);
    m_piecesView->setSnapFrames(snapFrames());
    const AudioPieceList list = currentPieces();
    const int pickedIndex = m_piecesView->selected();
    const bool picked = pickedIndex >= 0 && pickedIndex < static_cast<int>(list.pieces.size());
    const size_t pickedCount = m_piecesView->selectedPieces().size();
    // With none picked the row says how to pick one, instead of showing dead keys' names. A pick of
    // several (Ctrl+A) names itself; the knobs still read from the anchor piece. The label stays visible
    // (it carries the instruction); the dead knobs/buttons beside it do not.
    std::string pieceName = "Pick a piece";
    if (picked && pickedCount > 1)
        pieceName = pickedCount == list.pieces.size() ? "All pieces" : std::to_string(pickedCount) + " pieces";
    else if (picked)
        pieceName = "Piece " + std::to_string(pickedIndex + 1);
    m_pieceLabel->setText(pieceName);
    m_pieceLabel->setTextColor(themed(picked ? "textPrimary" : "textMuted"));
    for (const auto& c : std::initializer_list<std::shared_ptr<NUIComponent>>{m_pieceGainKnob, m_piecePitchKnob})
        c->setVisible(picked);
    for (const auto& b : m_pieceButtons)
        b->setVisible(picked);
    m_pieceGainKnob->setEnabled(picked);
    m_piecePitchKnob->setEnabled(picked);
    if (!m_pieceGainKnob->isTurning())
        m_pieceGainKnob->setValue(picked ? list.pieces[pickedIndex].gainDb : 0.0f);
    if (!m_piecePitchKnob->isTurning())
        m_piecePitchKnob->setValue(picked ? list.pieces[pickedIndex].pitchSemitones : 0.0f);
    m_sendButton->setEnabled(!m_sendJob.valid());
    m_pieceButtons[kReverse]->setEnabled(picked);
    m_pieceButtons[kDuplicate]->setEnabled(picked);
    m_pieceButtons[kRemove]->setEnabled(picked && list.pieces.size() > 1);
    m_pieceButtons[3]->setEnabled(list.pieces.size() > 1);
    repaint();
}

// --- CE-3: piece knobs and Send to Arsenal ----------------------------------------------------------------------

// A turn is heard and seen as it happens (the pattern changes live), then lands as one undo step from where it began.
void AudioClipEditorPanel::wirePiecesKnob(const std::shared_ptr<ClipKnob>& knob, const char* name,
                                          std::function<bool(AudioPieceList&, float)> set) {
    knob->onBegin = [this]() {
        m_knobTurning = true;
        m_knobPiece = m_piecesView->selected();
        m_knobBefore = {};
        if (const auto* pattern =
                m_trackManager ? m_trackManager->getPatternManager().getPattern(m_patternId) : nullptr)
            if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
                m_knobBefore = payload->pieces;
    };
    knob->onChange = [this, set](float value) {
        if (m_dragOrphaned)
            return; // held across a clip switch: this turn belongs to the clip it began on
        AudioPieceList list = currentPieces();
        if (!m_trackManager || !set(list, value))
            return;
        SetAudioPiecesCommand::apply(*m_trackManager, m_patternId, list);
        refreshPieces();
        if (m_onClipEditsCommitted)
            m_onClipEditsCommitted();
    };
    knob->onEnd = [this, name]() {
        m_knobTurning = false;
        m_knobPiece = -1;
        if (m_dragOrphaned) {
            m_dragOrphaned = false;
            return;
        }
        AudioPieceList after;
        if (const auto* pattern =
                m_trackManager ? m_trackManager->getPatternManager().getPattern(m_patternId) : nullptr)
            if (const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload))
                after = payload->pieces;
        if (after == m_knobBefore)
            return;
        m_trackManager->getCommandHistory().pushAndExecute(
            std::make_shared<SetAudioPiecesCommand>(*m_trackManager, m_patternId, m_knobBefore, after, name));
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
void AudioClipEditorPanel::sliceByHits(int sensitivity) {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (m_hitsJob.valid() || !resolveClip(clip, pattern))
        return;
    const auto* payload = std::get_if<AudioSlicePayload>(&pattern->payload);
    const auto* source = payload ? m_trackManager->getSourceManager().getSource(payload->audioSourceId) : nullptr;
    std::shared_ptr<const AudioBufferData> buffer = source ? source->getBuffer() : nullptr;
    if (!buffer || !buffer->isValid())
        return;
    const auto rule = static_cast<AudioPieces::HitSensitivity>(std::clamp(sensitivity, 0, 2));
    m_hitsPattern = m_patternId; // the cuts belong to this pattern, in this project (pollHits checks both)
    m_hitsGeneration = m_trackManager->getPlaylistModel().contentGeneration();
    m_sliceByText = "Finding hits\xE2\x80\xA6";
    m_sliceByButton->setEnabled(false);
    syncToolButtons();
    m_hitsJob = std::async(std::launch::async, [buffer, rule]() {
        const uint32_t ch = std::max<uint32_t>(1, buffer->numChannels);
        return AudioPieces::hitCuts(buffer->numFrames, static_cast<double>(buffer->sampleRate), rule,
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
    m_sliceByButton->setEnabled(true);
    m_sliceByText = "Slice by hits";
    syncToolButtons();
    // Another clip opened, or the project changed, while the hits were found: these cuts are not for what is open now.
    if (m_patternId != m_hitsPattern ||
        (m_trackManager && m_trackManager->getPlaylistModel().contentGeneration() != m_hitsGeneration))
        return;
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
    // Ctrl+A selects every piece, ahead of the timeline's own Ctrl+A (AestraContent asks this panel
    // first): it takes the key only while the editor owns the keys, like Delete below.
    if (m_hasKeys && (event.modifiers & NUIModifiers::Ctrl) && event.keyCode == NUIKeyCode::A) {
        m_piecesView->selectAllPieces();
        syncToolButtons();
        return true;
    }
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
    // Play does what "Space plays" says, so the glyph is the state of that: the clip's loop, or the song.
    const bool songPlaying = m_play.songPlaying && m_play.songPlaying();
    const bool stopping = m_linked ? m_clipPlaying : songPlaying;
    static const auto playIcon = std::make_shared<NUIIcon>(kPlayGlyph); // parsed once
    static const auto stopIcon = std::make_shared<NUIIcon>(kStopGlyph);
    m_playButton->setIcon(stopping ? stopIcon : playIcon);
    m_playButton->setTooltip(m_linked ? (m_clipPlaying ? "Stop the clip" : "Play this clip on a loop")
                                      : (songPlaying ? "Stop the song" : "Play the song"));
    m_spaceSwitch->setSelected(m_linked ? 0 : 1); // mirrors m_linked; nothing else moves the switch
    m_lastSongPlaying = songPlaying;
    repaint();
}

void AudioClipEditorPanel::setSpacePlaysClip(bool thisClip) {
    m_linked = thisClip;
    if (!m_linked)
        stopClipPlay();
    syncPlayButton();
}

void AudioClipEditorPanel::setToolSlice(bool slice) {
    m_sliceTool = slice;
    syncToolButtons();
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

void AudioClipEditorPanel::onClipPlaybackTakenOver() {
    // Same UI reset as stopClipPlay, minus the engine stop: the new owner has just started its voice on the
    // shared preview player, and stopping it here would kill that instead of the clip's (already replaced) one.
    if (!m_clipPlaying)
        return;
    m_clipPlaying = false;
    m_renderWanted = false;
    if (m_piecesView)
        m_piecesView->setPlayhead(-1);
    syncPlayButton();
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
    if (m_playButton && !m_clipPlaying) {
        const bool songPlaying = m_play.songPlaying && m_play.songPlaying();
        if (songPlaying != m_lastSongPlaying)
            syncPlayButton(); // the song started or stopped from elsewhere
    }
    if (!m_clipPlaying) {
        feedSongPlayhead();
        return;
    }
    if (!isVisible() || !m_linked || (m_play.songPlaying && m_play.songPlaying())) {
        stopClipPlay(); // the panel closed, "Space plays" went to Song, or the song took over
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
    // The loop begins at the clip's start on the pieces' time.
    m_piecesView->setPlayhead(m_sourceRate > 0.0 ? static_cast<int64_t>(m_shownStartFrames) + static_cast<int64_t>(at * m_sourceRate) : -1);
}

// While the song plays the playhead is where the transport is, on the clip: the same line the clip loop draws.
void AudioClipEditorPanel::feedSongPlayhead() {
    int64_t head = -1;
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (m_piecesView && m_play.songPlaying && m_play.songPlaying() && m_sourceRate > 0.0 && isVisible() &&
        resolveClip(clip, pattern)) {
        const double bpm = std::max(1.0, m_trackManager->getPlaylistModel().getBPM());
        const double song = m_play.songSeconds ? m_play.songSeconds() : m_trackManager->getPosition();
        head = ClipEditorMath::songToClipFrame(song, clip->startBeat * 60.0 / bpm, clip->durationBeats * 60.0 / bpm,
                                               clipStartFrames(), m_sourceRate);
    }
    if (m_piecesView)
        m_piecesView->setPlayhead(head);
}

// --- the clip's two ends on the pieces' time ---------------------------------------------------------------------

uint64_t AudioClipEditorPanel::canonicalStartSamples() const {
    if (!m_trackManager || !m_clipId.isValid())
        return 0;
    auto& playlist = m_trackManager->getPlaylistModel();
    const ClipInstance* clip = playlist.getClip(m_clipId);
    if (!clip)
        return 0;
    const uint64_t total = playlist.getClipSourceStartSamples(*clip);
    const auto mine = static_cast<uint64_t>(std::max(0.0, clip->edits.sourceStart));
    return total > mine ? total - mine : 0; // what the timeline's own left trim owns
}

uint64_t AudioClipEditorPanel::startFramesFor(double editsSourceStart) const {
    if (!m_trackManager || m_sourceRate <= 0.0)
        return 0;
    const double projectRate = std::max(1.0, m_trackManager->getPlaylistModel().getProjectSampleRate());
    const double project = static_cast<double>(canonicalStartSamples()) + std::floor(std::max(0.0, editsSourceStart));
    return static_cast<uint64_t>(std::llround(project * m_sourceRate / projectRate));
}

uint64_t AudioClipEditorPanel::clipStartFrames() const {
    const ClipInstance* clip = m_trackManager && m_clipId.isValid() ? m_trackManager->getPlaylistModel().getClip(m_clipId) : nullptr;
    return clip ? startFramesFor(clip->edits.sourceStart) : 0;
}

uint64_t AudioClipEditorPanel::clipFramesNow() const {
    const ClipInstance* clip = m_trackManager && m_clipId.isValid() ? m_trackManager->getPlaylistModel().getClip(m_clipId) : nullptr;
    if (!clip || m_sourceRate <= 0.0)
        return 0;
    const double bpm = std::max(1.0, m_trackManager->getPlaylistModel().getBPM());
    return static_cast<uint64_t>(std::max(0.0, clip->durationBeats * 60.0 / bpm * m_sourceRate));
}

void AudioClipEditorPanel::syncTrimKnobs() {
    if (!m_piecesView || m_sourceRate <= 0.0 || m_endKnobTurning)
        return;
    const double limit = static_cast<double>(std::max<uint64_t>(m_piecesView->sourceEndFrame(), 1)) / m_sourceRate;
    m_clipKnobs[kEndKnob]->setRange(0.0f, static_cast<float>(limit));
    m_clipKnobs[kEndKnob]->setValue(static_cast<float>(static_cast<double>(m_piecesView->endFrame()) / m_sourceRate));
}

void AudioClipEditorPanel::syncZoomUI() {
    if (!m_zoomLabel)
        return;
    m_zoomLabel->setText(m_piecesView->zoomLabel());
    m_zoomOutButton->setEnabled(m_piecesView->zoom() > 1);
    m_zoomInButton->setEnabled(m_piecesView->zoom() < ClipEditorMath::kZoomSteps[ClipEditorMath::kZoomStepCount - 1]);
    m_fitButton->setEnabled(m_piecesView->zoom() > 1);
}

// A handle held: the knobs follow it; nothing is committed until it lets go.
void AudioClipEditorPanel::previewTrim(uint64_t startFrame, uint64_t endFrame) {
    if (m_sourceRate <= 0.0 || !m_trackManager)
        return;
    const double projectRate = std::max(1.0, m_trackManager->getPlaylistModel().getProjectSampleRate());
    const double startProject = static_cast<double>(startFrame) * projectRate / m_sourceRate;
    const double mine = std::max(0.0, startProject - static_cast<double>(canonicalStartSamples()));
    if (!m_clipKnobs[kStartKnob]->isTurning())
        m_clipKnobs[kStartKnob]->setValue(static_cast<float>(mine / projectRate));
    if (!m_clipKnobs[kEndKnob]->isTurning())
        m_clipKnobs[kEndKnob]->setValue(static_cast<float>(static_cast<double>(endFrame) / m_sourceRate));
}

// The start handle is the Start knob's edit (the clip reads from further in) with the end held where it is, so the
// clip gets shorter by what the start gained; the end handle is the timeline's own right-edge trim. Either lands as
// ONE undo step.
void AudioClipEditorPanel::commitTrim(int handle, uint64_t startFrame, uint64_t endFrame) {
    ClipInstance* clip = nullptr;
    PatternSource* pattern = nullptr;
    if (!resolveClip(clip, pattern) || m_sourceRate <= 0.0 || endFrame <= startFrame) {
        refreshPieces();
        return;
    }
    auto& playlist = m_trackManager->getPlaylistModel();
    auto& history = m_trackManager->getCommandHistory();
    const double bpm = std::max(1.0, playlist.getBPM());
    const double projectRate = std::max(1.0, playlist.getProjectSampleRate());
    const double newEndBeat = clip->startBeat + ClipEditorMath::framesToBeats(static_cast<double>(endFrame - startFrame), m_sourceRate, bpm);
    const bool endMoved = std::fabs(newEndBeat - (clip->startBeat + clip->durationBeats)) > 1.0e-9;
    bool changed = false;
    if (handle == 0) {
        ClipEdits edits = clip->edits;
        const double startProject = static_cast<double>(startFrame) * projectRate / m_sourceRate;
        edits.sourceStart = std::max(0.0, std::floor(startProject - static_cast<double>(canonicalStartSamples()) + 0.5));
        if (edits.sourceStart != clip->edits.sourceStart || endMoved) {
            history.beginTransaction(std::make_shared<CommandTransaction>("Trim clip start"));
            history.pushAndExecute(std::make_shared<SetClipEditsCommand>(playlist, m_clipId, edits));
            if (endMoved)
                history.pushAndExecute(std::make_shared<TrimClipCommand>(playlist, m_clipId, -1.0, newEndBeat));
            history.commitTransaction();
            changed = true;
        }
    } else if (endMoved) {
        history.pushAndExecute(std::make_shared<TrimClipCommand>(playlist, m_clipId, -1.0, newEndBeat));
        changed = true;
    }
    m_piecesView->clearTrimPreview();
    if (changed) {
        m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        m_trackManager->markModified();
        syncControlsFromModel();
        if (m_onClipEditsCommitted)
            m_onClipEditsCommitted();
    }
    refreshPieces();
}

} // namespace Audio
} // namespace Aestra
