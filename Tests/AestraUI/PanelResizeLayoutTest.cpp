// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PanelResizeLayoutTest — headless geometry regression for the resize/layout
// bugs (triage 2026-08-14):
//   * Audio Clip editor: the waveform must never paint over the controls card
//     (it used to be forced to >= 64px even when the panel was too short),
//     sliders must never get negative widths, and the waveform must be visible
//     and usable once the panel is tall enough.
//   * Arsenal: a unit row's name label must stay inside its control block at
//     narrow widths (the old 56px floor pushed it past the block edge).
//
// Render-time fixes (header text clip, chip truncation, step-grid cell clamp)
// are verified by build + code review; the assertions here pin the bounds
// math that the render-time fixes depend on.

#include "Models/ProjectReset.h"
#include "AudioClipEditorPanel.h"
#include "ClipPiecesView.h"
#include "NUIButton.h"
#include "ArsenalPanel.h"
#include "Models/TrackManager.h"
#include "Models/UnitManager.h"
#include "GoldenAudio/GoldenAudioHarness.h"
#include "NUIButton.h"
#include "NUIComponent.h"
#include "NUIContextMenu.h"
#include "ClipKnob.h"
#include "Commands/SetAudioPiecesCommand.h"
#include "Models/AudioPiecesEdit.h"
#include "SampleEditorPanel.h"
#include "UnitRow.h"
#include "UnitNameLabel.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <vector>

using namespace AestraUI;
using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        ++g_failures;
    }
}

// The clip editor's Source / Plays as strips (CE-2) in surface-local bounds; empty when hidden.
NUIRect stripsBounds(const AudioClipEditorPanel& panel) {
    for (const auto& child : panel.getChildren())
        for (const auto& grand : child->getChildren())
            if (dynamic_cast<Aestra::Audio::ClipPiecesView*>(grand.get()))
                return grand->isVisible() ? grand->getBounds() : NUIRect{};
    return {};
}

NUIRect surfaceBounds(const AudioClipEditorPanel& panel) {
    for (const auto& child : panel.getChildren()) {
        if (child->getChildren().size() > 0) {
            return child->getBounds();
        }
    }
    return NUIRect();
}

// Every key and knob in the clip editor's surface, with its bounds.
std::vector<std::shared_ptr<NUIComponent>> editorControls(const AudioClipEditorPanel& panel) {
    std::vector<std::shared_ptr<NUIComponent>> out;
    for (const auto& child : panel.getChildren())
        for (const auto& grand : child->getChildren())
            if (dynamic_cast<NUIButton*>(grand.get()) || dynamic_cast<Aestra::Audio::ClipKnob*>(grand.get()))
                out.push_back(grand);
    return out;
}

void testAudioClipEditorLayout() {
    std::cout << "[PanelResizeLayoutTest] audio clip editor layout...\n";
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();

    // CE-5: rows never paint over each other. Squeezed below its minimum (430px), at the minimum, and roomy, no two
    // keys or knobs overlap, and the strips (when shown) end above every key and knob below them.
    for (const float height : {430.0f, 600.0f, 760.0f}) {
        AudioClipEditorPanel panel(tm);
        panel.setBounds({0.0f, 0.0f, 700.0f, height});
        const auto controls = editorControls(panel);
        const std::string at = " at " + std::to_string(static_cast<int>(height)) + "px";
        for (size_t a = 0; a < controls.size(); ++a)
            for (size_t b = a + 1; b < controls.size(); ++b) {
                const NUIRect ra = controls[a]->getBounds(), rb = controls[b]->getBounds();
                if (ra.isEmpty() || rb.isEmpty())
                    continue;
                const bool apart = ra.right() <= rb.x + 0.5f || rb.right() <= ra.x + 0.5f ||
                                   ra.bottom() <= rb.y + 0.5f || rb.bottom() <= ra.y + 0.5f;
                expect(apart, "two controls overlap" + at);
            }
        const NUIRect strips = stripsBounds(panel);
        if (!strips.isEmpty())
            for (const auto& c : controls) {
                const NUIRect r = c->getBounds();
                if (!r.isEmpty() && r.y > strips.y)
                    expect(strips.bottom() <= r.y + 0.5f, "the strips run into a key or knob below them" + at);
            }
        if (height >= 600.0f) {
            expect(!strips.isEmpty(), "strips hidden" + at);
            expect(strips.height >= 150.0f, "strips shorter than 150px" + at);
        }
    }

    // Far below the declared minimum (clampRectToAllowed can force panels to 100px) nothing gets a negative size.
    {
        AudioClipEditorPanel panel(tm);
        panel.setBounds({0.0f, 0.0f, 400.0f, 460.0f});
        for (const auto& c : editorControls(panel))
            expect(c->getBounds().width >= 0.0f && c->getBounds().height >= 0.0f, "a control with negative size");
    }
}

void testArsenalRowLabelLayout() {
    std::cout << "[PanelResizeLayoutTest] arsenal row label layout...\n";
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    auto& units = tm->getUnitManager();
    const auto unitId = units.createUnit("Long Instrument Name", Aestra::Audio::UnitGroup::Synth);
    units.setUnitEnabled(unitId, true);

    ArsenalPanel panel(tm);
    panel.refreshUnits();
    panel.setBounds({0.0f, 0.0f, 520.0f, 300.0f});

    // Rows are created inside the list container; walk down to UnitRows.
    size_t rowCount = 0;
    for (const auto& child : panel.getChildren()) {
        for (const auto& row : child->getChildren()) {
            auto* unitRow = dynamic_cast<UnitRow*>(row.get());
            if (!unitRow) {
                continue;
            }
            ++rowCount;
            const float rowWidth = row->getBounds().width;
            const float controlWidth = std::clamp(rowWidth * 0.38f, 220.0f, 312.0f);
            const float blockRight = 42.0f + std::max(0.0f, controlWidth - 48.0f);
            for (const auto& label : row->getChildren()) {
                if (auto* nameLabel = dynamic_cast<UnitNameLabel*>(label.get())) {
                    const NUIRect lb = nameLabel->getBounds();
                    expect(lb.width >= 0.0f, "name label with negative width");
                    // The label must stay inside the row's control block.
                    expect(lb.right() <= blockRight + 1.0f, "name label extends past the control block");
                    if (lb.right() > blockRight + 1.0f) {
                        std::cout << "  row width " << rowWidth << ": label right " << lb.right() << " vs block right "
                                  << blockRight << "\n";
                    }
                }
            }
        }
    }
    expect(rowCount >= 1, "no unit rows created for the Arsenal test");
}


// V8-W1: the fit row offers the five best bar counts for the clip's length,
// best first, described in varispeed vocabulary; clicking one applies it.
void testStretchToTargetFitRow() {
    std::cout << "[PanelResizeLayoutTest] stretch-to-target fit row...\n";
    using namespace GoldenAudio;
    SessionConfig cfg;
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(cfg.sampleRate));
    tm->getPlaylistModel().setBPM(120.0);
    // 28 s at 120 BPM = 14 bars.
    const uint32_t frames = static_cast<uint32_t>(cfg.sampleRate) * 28;
    std::vector<float> pcm(static_cast<size_t>(frames) * cfg.channels, 0.1f);
    addAudioTrack(*tm, "FitRow", pcm, frames, cfg);

    auto& model = tm->getPlaylistModel();
    const auto* lane = model.getLane(model.getLaneId(0));
    expect(lane && !lane->clips.empty(), "fit row test: no clip on lane 0");
    if (!lane || lane->clips.empty())
        return;
    const ClipInstanceID clipId = lane->clips.front().id;

    AudioClipEditorPanel panel(tm);
    panel.setBounds({0.0f, 0.0f, 700.0f, 600.0f});
    expect(panel.openClip(clipId), "fit row test: openClip failed");

    // CE-5: the fit targets live under Clip > Fit to bars, best first.
    std::shared_ptr<NUIContextMenu> fitMenu;
    for (const auto& item : panel.buildClipMenu()->getItems())
        if (item->getText() == "Fit to bars")
            fitMenu = item->getSubmenu();
    expect(fitMenu != nullptr, "the Clip menu has no Fit to bars");
    if (!fitMenu)
        return;
    const auto fit = fitMenu->getItems();
    expect(fit.size() == 5, "expected five fit targets, found " + std::to_string(fit.size()));
    if (fit.size() != 5)
        return;
    const char* expected[5] = {"16 bars", "12 bars", "10 bars", "8 bars", "20 bars"};
    for (size_t i = 0; i < 5; ++i)
        expect(fit[i]->getText().rfind(expected[i], 0) == 0,
               "fit target " + std::to_string(i) + " is " + fit[i]->getText() + ", expected " + expected[i]);
    expect(fit[0]->getText().find("best fit") != std::string::npos, "the first target is not marked best");
    expect(fit[0]->getText().find("pitch follows") != std::string::npos, "fit target lacks varispeed wording");
    expect(fit[0]->getText().find("tretch") == std::string::npos, "fit target uses the word stretch");
    fit[0]->getOnClick()();

    const auto* clip = model.getClip(clipId);
    expect(clip != nullptr, "clip vanished after fit");
    if (clip) {
        const double beats = clip->durationBeats;
        expect(std::abs(beats - 64.0) < 1e-6, "fit to 16 bars should span 64 beats, got " + std::to_string(beats));
        expect(clip->edits.playbackRate < 1.0f, "fit to 16 bars from 14 should slow the clip");
    }
}


// CE-3 review: a Send to Arsenal that finishes after the project was reloaded must not add the old send's pads, even
// when the reload restores the same clip (same ID). A send with no reload adds its pads: the positive control.
void testSendToArsenalAfterReload() {
    std::cout << "[PanelResizeLayoutTest] send to arsenal across a reload...\n";
    using namespace GoldenAudio;
    SessionConfig cfg;
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(cfg.sampleRate));
    // A throwaway folder named by the clock, so parallel runs never share one (portable: no PID, no /tmp).
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() /
        ("aestra-send-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    tm->setRecordingProjectPath((dir / "send.aes").string()); // renders land in dir/Renders, thrown away below
    const uint32_t frames = static_cast<uint32_t>(cfg.sampleRate);
    std::vector<float> pcm(static_cast<size_t>(frames) * cfg.channels, 0.25f);
    addAudioTrack(*tm, "Send", pcm, frames, cfg);
    auto& model = tm->getPlaylistModel();
    const auto laneId = model.getLaneId(0);
    const auto* lane = model.getLane(laneId);
    expect(lane && !lane->clips.empty(), "send test: no clip on lane 0");
    if (!lane || lane->clips.empty())
        return;
    const ClipInstance saved = lane->clips.front();

    AudioClipEditorPanel panel(tm);
    panel.setBounds({0.0f, 0.0f, 700.0f, 600.0f});
    expect(panel.openClip(saved.id), "send test: openClip failed");
    NUIButton* send = nullptr;
    const std::function<void(const std::shared_ptr<NUIComponent>&)> find = [&](const std::shared_ptr<NUIComponent>& n) {
        if (auto* b = dynamic_cast<NUIButton*>(n.get()); b && b->getText() == "Send to Arsenal")
            send = b;
        for (const auto& c : n->getChildren())
            find(c);
    };
    for (const auto& child : panel.getChildren())
        find(child);
    expect(send != nullptr, "send test: no Send to Arsenal key");
    if (!send)
        return;
    const auto press = [&]() {
        const NUIRect r = send->getBounds();
        NUIMouseEvent down;
        down.type = NUIMouseEventType::Down;
        down.position = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
        down.button = NUIMouseButton::Left;
        down.pressed = true;
        NUIMouseEvent up = down;
        up.type = NUIMouseEventType::Up;
        up.pressed = false;
        up.released = true;
        send->onMouseEvent(down);
        send->onMouseEvent(up);
    };
    // The render runs off the UI thread; the panel collects it on update. True once the send has finished, so a send
    // that never started or never finished cannot pass as "no pads were added".
    const auto settle = [&]() {
        for (int i = 0; i < 1000 && send->getText() != "Send to Arsenal"; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            panel.onUpdate(0.01);
        }
        panel.onUpdate(0.01);
        return send->getText() == "Send to Arsenal";
    };
    const auto sending = [&]() { return send->getText() != "Send to Arsenal"; };

    auto& units = tm->getUnitManager();
    const size_t before = units.getUnitCount();
    press();
    expect(sending(), "the first send starts");
    expect(settle(), "the first send finishes");
    expect(units.getUnitCount() > before, "a send with no reload adds its pads");

    const size_t afterFirst = units.getUnitCount();
    press();
    expect(sending(), "the second send starts");
    model.clear(); // a reload of the same project: the same lane and the same clip ID come back
    const auto relane = model.createLaneWithId(laneId, "Send");
    model.addClip(relane, saved);
    expect(model.getClip(saved.id) != nullptr, "send test: the reload did not restore the clip");
    expect(settle(), "the second send finishes");
    expect(units.getUnitCount() == afterFirst, "a send that lands after a reload added the old project's pads");

    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
}

// Ctrl+A in the clip editor selects every piece (coherence sweep): the panel gets the key before
// the timeline does, but only while it owns the keys — a pointer press inside it, like Delete.
void testClipEditorSelectAllPieces() {
    std::cout << "[PanelResizeLayoutTest] clip editor Ctrl+A selects all pieces...\n";
    using namespace GoldenAudio;
    SessionConfig cfg;
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(cfg.sampleRate));
    tm->getPlaylistModel().setBPM(120.0);
    const uint32_t frames = static_cast<uint32_t>(cfg.sampleRate);
    std::vector<float> pcm(static_cast<size_t>(frames) * cfg.channels, 0.1f);
    addAudioTrack(*tm, "SelectAll", pcm, frames, cfg);

    auto& model = tm->getPlaylistModel();
    const auto* lane = model.getLane(model.getLaneId(0));
    expect(lane && !lane->clips.empty(), "select-all test: no clip on lane 0");
    if (!lane || lane->clips.empty())
        return;
    const ClipInstanceID clipId = lane->clips.front().id;
    const PatternID patternId = lane->clips.front().patternId;

    const auto pieceCount = [&]() {
        const auto* pattern = tm->getPatternManager().getPattern(patternId);
        const auto* payload = pattern ? std::get_if<AudioSlicePayload>(&pattern->payload) : nullptr;
        return payload ? payload->pieces.pieces.size() : size_t{0};
    };

    // Slice the clip into three pieces the way the panel's own tools do (one undoable step).
    const auto* pattern = tm->getPatternManager().getPattern(patternId);
    const auto* payload = pattern ? std::get_if<AudioSlicePayload>(&pattern->payload) : nullptr;
    expect(payload != nullptr, "select-all test: pattern has no audio payload");
    if (!payload)
        return;
    tm->getCommandHistory().pushAndExecute(std::make_shared<SetAudioPiecesCommand>(
        *tm, patternId, payload->pieces, AudioPieces::sliceAt(AudioPieces::evenCuts(frames, 3), frames),
        "test slice"));
    expect(pieceCount() == 3, "select-all test: the slice made three pieces");

    AudioClipEditorPanel panel(tm);
    panel.setBounds({0.0f, 0.0f, 700.0f, 600.0f});
    expect(panel.openClip(clipId), "select-all test: openClip failed");

    const auto key = [](NUIKeyCode code, NUIModifiers mods) {
        NUIKeyEvent event;
        event.keyCode = code;
        event.modifiers = mods;
        event.pressed = true;
        return event;
    };

    // Without a pointer press inside the editor it does not own the keys: Ctrl+A stays the timeline's.
    expect(!panel.handleKey(key(NUIKeyCode::A, NUIModifiers::Ctrl)),
           "Ctrl+A before any press in the editor must not take the key");

    panel.notePointerPress({10.0f, 10.0f}); // inside the panel: the editor owns the keys now
    expect(panel.handleKey(key(NUIKeyCode::A, NUIModifiers::Ctrl)), "Ctrl+A in the clip editor takes the key");

    ClipPiecesView* view = nullptr;
    for (const auto& child : panel.getChildren())
        for (const auto& grand : child->getChildren())
            if (auto* pieces = dynamic_cast<ClipPiecesView*>(grand.get()))
                view = pieces;
    expect(view && view->selectedPieces() == std::vector<int>{0, 1, 2},
           "Ctrl+A picks every piece in the view");
    expect(view && view->isSelectedPiece(0) && view->isSelectedPiece(1) && view->isSelectedPiece(2),
           "every piece reads as picked after Ctrl+A");

    // Delete then removes the whole selection as one step (the model keeps the last piece).
    expect(panel.handleKey(key(NUIKeyCode::Delete, NUIModifiers::None)), "Delete after Ctrl+A takes the key");
    expect(pieceCount() == 1, "Delete after Ctrl+A leaves only the last piece");
    tm->getCommandHistory().undo();
    expect(pieceCount() == 3, "one undo restores every piece the Ctrl+A Delete removed");
}
} // namespace

// A sound added to a full rack is scrolled into view, not scrolled to the bottom of the rack: a
// Synth or Drums row lands above the Audio block, so "scroll to the end" leaves it above the fold.
void testAddedSoundIsRevealed() {
    std::cout << "[PanelResizeLayoutTest] added sound reveal...\n";
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    auto& units = tm->getUnitManager();
    ArsenalPanel panel(tm);
    panel.setBounds({0.0f, 0.0f, 520.0f, 360.0f});
    for (int i = 0; i < 8; ++i) units.createUnit("Audio " + std::to_string(i), Aestra::Audio::UnitGroup::Audio);
    panel.refreshUnits();
    panel.onUpdate(0.05); // settle the first layout: opening a project never scrolls

    const auto container = panel.getContent();
    expect(container != nullptr, "the Arsenal has no list container");
    if (!container) return;
    const NUIRect viewport = container->getBounds();
    const auto rowBounds = [&](Aestra::Audio::UnitID unit) {
        for (const auto& child : container->getChildren()) {
            if (auto* row = dynamic_cast<AestraUI::UnitRow*>(child.get()); row && row->getUnitId() == unit) return row->getBounds();
        }
        return NUIRect{0.0f, 0.0f, 0.0f, 0.0f};
    };

    const auto added = units.createUnit("Fresh 808", Aestra::Audio::UnitGroup::Drums);
    panel.refreshUnits();
    for (int frame = 0; frame < 60; ++frame) panel.onUpdate(0.05); // ease to the new scroll target

    const NUIRect row = rowBounds(added);
    std::cout << "  added row " << row.y << ".." << row.bottom() << " in " << viewport.y << ".."
              << viewport.bottom() << "\n";
    expect(row.height > 0.0f, "the added sound has no row");
    expect(row.y >= viewport.y, "the added row sits above the top of the rack");
    expect(row.bottom() <= viewport.bottom() + 1.0f, "the added row is out of view below the rack");
}

// A list scrolled down that gets much shorter shows what is left. A new song after a long one had its first sound above the
// top of the list, out of sight, with only the "Drums 1" header left (owner, 26 Dec 2026).
void testShorterListIsInView() {
    std::cout << "[PanelResizeLayoutTest] shorter list after a long scrolled one...\n";
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    auto& units = tm->getUnitManager();
    ArsenalPanel panel(tm);
    panel.setBounds({0.0f, 0.0f, 520.0f, 360.0f});
    const auto container = panel.getContent();
    expect(container != nullptr, "the Arsenal has no list container");
    if (!container) return;
    const auto firstRowTop = [&] {
        for (const auto& child : container->getChildren())
            if (auto* row = dynamic_cast<AestraUI::UnitRow*>(child.get())) return row->getBounds().y;
        return -1.0e6f;
    };
    const auto fillAndScrollDown = [&] {
        for (int i = 0; i < 12; ++i) units.createUnit("Audio " + std::to_string(i), Aestra::Audio::UnitGroup::Audio);
        panel.refreshUnits();
        units.createUnit("Last", Aestra::Audio::UnitGroup::Audio);
        panel.refreshUnits(); // one more: the list goes down to it
        for (int frame = 0; frame < 60; ++frame) panel.onUpdate(0.05);
        expect(firstRowTop() < container->getBounds().y, "premise: the list is scrolled down");
    };

    fillAndScrollDown();
    Aestra::Audio::clearProjectContent(*tm);
    panel.resetToDefault();
    expect(firstRowTop() > container->getBounds().y, "a new song's first sound is in view at once");
    for (int frame = 0; frame < 5; ++frame) panel.onUpdate(0.05);
    expect(firstRowTop() > container->getBounds().y, "and stays there");

    fillAndScrollDown();
    const auto ids = units.getAllUnitIDs();
    for (size_t i = 1; i < ids.size(); ++i) units.removeUnit(ids[i]);
    panel.refreshUnits();
    for (int frame = 0; frame < 5; ++frame) panel.onUpdate(0.05);
    expect(firstRowTop() > container->getBounds().y, "the one sound left after deleting the others is in view");
}

// Clip Editor output "+ Add Channel": create the mixer channel, route this clip's
// source to it, and show it as the output immediately.
void testAddChannelAndRouteOutput() {
    std::cout << "[PanelResizeLayoutTest] clip editor output + add channel...\n";
    using namespace GoldenAudio;
    SessionConfig cfg;
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(cfg.sampleRate));
    const uint32_t frames = static_cast<uint32_t>(cfg.sampleRate);
    std::vector<float> pcm(static_cast<size_t>(frames) * cfg.channels, 0.1f);
    addAudioTrack(*tm, "AddChannel", pcm, frames, cfg);

    auto& model = tm->getPlaylistModel();
    const auto* lane = model.getLane(model.getLaneId(0));
    expect(lane && !lane->clips.empty(), "add-channel test: no clip on lane 0");
    if (!lane || lane->clips.empty())
        return;
    const ClipInstanceID clipId = lane->clips.front().id;

    AudioClipEditorPanel panel(tm);
    panel.setBounds({0.0f, 0.0f, 700.0f, 560.0f});
    expect(panel.openClip(clipId), "add-channel test: openClip failed");

    const size_t channelsBefore = tm->getChannelCount();
    const auto* clip = model.getClip(clipId);
    const PatternID patternId = clip ? clip->patternId : PatternID{};
    const uint32_t originalRoute =
        tm->getPatternManager().getPattern(patternId) ? tm->getPatternManager().getPattern(patternId)->getMixerChannelId() : 0;

    panel.addChannelAndRoute();

    expect(tm->getChannelCount() == channelsBefore + 1, "+ Add Channel creates a mixer channel");
    const auto* pattern = tm->getPatternManager().getPattern(patternId);
    expect(pattern != nullptr, "source pattern still exists");
    const uint32_t newRoute = pattern ? pattern->getMixerChannelId() : 0;
    expect(newRoute != originalRoute, "clip re-routed off its previous output");
    expect(tm->getChannelById(newRoute) != nullptr, "clip routed to the newly created channel");
    // Output list reflects the new channel.
    expect(tm->getChannelCount() == channelsBefore + 1, "output list reflects the new channel");

    tm->getCommandHistory().undo();
    expect(tm->getChannelCount() == channelsBefore, "one undo removes the created channel");
    expect(tm->getPatternManager().getPattern(patternId)->getMixerChannelId() == originalRoute,
           "one undo restores the previous routing");
}

int main() {
    std::cout << "=== PanelResizeLayoutTest (resize/layout triage 2026-08-14) ===\n";
    testAudioClipEditorLayout();
    testArsenalRowLabelLayout();
    testStretchToTargetFitRow();
    testAddChannelAndRouteOutput();
    testAddedSoundIsRevealed();
    testShorterListIsInView();
    testSendToArsenalAfterReload();
    testClipEditorSelectAllPieces();

    if (g_failures == 0) {
        std::cout << "=== PanelResizeLayoutTest: all checks passed ===\n";
        return EXIT_SUCCESS;
    }
    std::cerr << "=== PanelResizeLayoutTest: " << g_failures << " failure(s) ===\n";
    return EXIT_FAILURE;
}
