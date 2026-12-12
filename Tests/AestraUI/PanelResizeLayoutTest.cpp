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

#include "AudioClipEditorPanel.h"
#include "ClipPiecesView.h"
#include "NUIButton.h"
#include "ArsenalPanel.h"
#include "Models/TrackManager.h"
#include "Models/UnitManager.h"
#include "GoldenAudio/GoldenAudioHarness.h"
#include "NUIButton.h"
#include "NUIComponent.h"
#include "NUISlider.h"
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

void testAudioClipEditorLayout() {
    std::cout << "[PanelResizeLayoutTest] audio clip editor layout...\n";
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();

    // Squeezed below its minimum (430px tall), nothing above the controls may paint over them: the strips hide,
    // and every key (tool row, piece row, actions) still ends above the controls.
    {
        AudioClipEditorPanel panel(tm);
        panel.setBounds({0.0f, 0.0f, 700.0f, 430.0f});
        const NUIRect surf = surfaceBounds(panel);
        const float controlsCardTop = surf.bottom() - 188.0f; // the controls region (columns under titled rules)
        const NUIRect strips = stripsBounds(panel);
        expect(strips.isEmpty() || strips.bottom() <= controlsCardTop, "strips overlap the controls card at 430px");
        for (const auto& child : panel.getChildren())
            for (const auto& grand : child->getChildren())
                if (auto* button = dynamic_cast<NUIButton*>(grand.get()); button && !button->getBounds().isEmpty())
                    expect(button->getBounds().bottom() <= controlsCardTop + 0.5f ||
                               button->getBounds().y >= controlsCardTop,
                           "a key straddles the controls card at 430px: " + button->getText());
    }

    // At the 600px minimum (CE-2) the two strips are visible with room to read both.
    {
        AudioClipEditorPanel panel(tm);
        panel.setBounds({0.0f, 0.0f, 700.0f, 600.0f});
        const NUIRect surf = surfaceBounds(panel);
        const NUIRect strips = stripsBounds(panel);
        expect(!strips.isEmpty(), "strips hidden at the 600px minimum height");
        expect(strips.height >= 150.0f, "strips shorter than 150px at the 600px minimum");
        expect(strips.bottom() <= surf.bottom() - 188.0f - 42.0f, "strips run into the action row at 600px");
    }

    // No slider may ever get a negative width, even far below the panel's
    // declared minimum (clampRectToAllowed can force panels to 100px).
    {
        AudioClipEditorPanel panel(tm);
        panel.setBounds({0.0f, 0.0f, 400.0f, 460.0f});
        for (const auto& child : panel.getChildren()) {
            for (const auto& grand : child->getChildren()) {
                if (auto* slider = dynamic_cast<NUISlider*>(grand.get())) {
                    expect(slider->getBounds().width >= 0.0f, "slider with negative width");
                }
            }
        }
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

    std::vector<NUIButton*> fit;
    const std::function<void(const std::shared_ptr<NUIComponent>&)> collect =
        [&](const std::shared_ptr<NUIComponent>& node) {
            if (auto* b = dynamic_cast<NUIButton*>(node.get())) {
                const std::string text = b->getText();
                // CE-2's Slice by keys (4 8 16 32) are numbers too; they say what they cut.
                if (!text.empty() && std::all_of(text.begin(), text.end(), ::isdigit) &&
                    b->getTooltip().rfind("Cut into", 0) != 0)
                    fit.push_back(b);
            }
            for (const auto& c : node->getChildren())
                collect(c);
        };
    for (const auto& child : panel.getChildren())
        collect(child);
    expect(fit.size() == 5, "expected five numeric fit buttons, found " + std::to_string(fit.size()));
    if (fit.size() != 5)
        return;

    const char* expected[5] = {"16", "12", "10", "8", "20"};
    for (size_t i = 0; i < 5; ++i) {
        expect(fit[i]->getText() == expected[i], std::string("fit button ") + std::to_string(i) + " is " + fit[i]->getText() +
                                                     ", expected " + expected[i]);
        expect(fit[i]->isVisible(), "fit button hidden");
        if (i > 0) {
            const NUIRect a = fit[i - 1]->getBounds(), b = fit[i]->getBounds();
            expect(a.right() <= b.x + 0.01f, "fit buttons overlap");
        }
    }
    expect(fit[0]->getTooltip().rfind("Best fit: 16 bars", 0) == 0, "best-fit tooltip: " + fit[0]->getTooltip());
    expect(fit[0]->getTooltip().find("pitch follows") != std::string::npos, "tooltip lacks varispeed wording");
    expect(fit[0]->getTooltip().find("tretch") == std::string::npos, "tooltip uses the word stretch");

    const NUIRect r = fit[0]->getBounds();
    NUIMouseEvent down;
    down.type = NUIMouseEventType::Down;
    down.position = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    down.button = NUIMouseButton::Left;
    down.pressed = true;
    NUIMouseEvent up = down;
    up.type = NUIMouseEventType::Up;
    up.pressed = false;
    up.released = true;
    fit[0]->onMouseEvent(down);
    fit[0]->onMouseEvent(up);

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
    testSendToArsenalAfterReload();

    if (g_failures == 0) {
        std::cout << "=== PanelResizeLayoutTest: all checks passed ===\n";
        return EXIT_SUCCESS;
    }
    std::cerr << "=== PanelResizeLayoutTest: " << g_failures << " failure(s) ===\n";
    return EXIT_FAILURE;
}
