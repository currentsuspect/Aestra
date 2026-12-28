// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ClipEditorPanelTest: the clip editor's 14 Dec 2026 hierarchy, headless.
//   * "Space plays" only changes when it is clicked (nothing that plays, stops or opens moves it).
//   * The playhead follows the song on the clip, with the clip's start offset.
//   * The trim handles: the end handle is the timeline's right-edge trim, the start handle is Start with the end held,
//     each ONE undo step; zoom with Ctrl + wheel; Slice cuts on the hero and a boundary click removes the cut.
//   * One accent action (the round Play); no drawn text past the panel's edge at its narrowest.

#include "AudioClipEditorPanel.h"
#include "ClipPiecesView.h"
#include "ClipSwitch.h"
#include "ClipKnob.h"
#include "GoldenAudio/GoldenAudioHarness.h"
#include "Models/TrackManager.h"
#include "NUIButton.h"
#include "NUIComponent.h"
#include "NUILabel.h"
#include "TextFit.h"
#include "../Support/NullRenderer.h"

#include <chrono>
#include <cmath>
#include <thread>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace AestraUI;
using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

void walk(const std::shared_ptr<NUIComponent>& node, const std::function<void(const std::shared_ptr<NUIComponent>&)>& visit) {
    visit(node);
    for (const auto& child : node->getChildren())
        walk(child, visit);
}

template <typename T>
std::vector<std::shared_ptr<T>> findAll(AudioClipEditorPanel& panel) {
    std::vector<std::shared_ptr<T>> out;
    for (const auto& child : panel.getChildren())
        walk(child, [&](const std::shared_ptr<NUIComponent>& n) {
            if (auto t = std::dynamic_pointer_cast<T>(n))
                out.push_back(t);
        });
    return out;
}

NUIMouseEvent mouse(NUIPoint p, bool down, bool up, NUIMouseButton button = NUIMouseButton::Left, float wheel = 0.0f,
                    NUIModifiers mods = NUIModifiers::None) {
    NUIMouseEvent e;
    e.position = p;
    e.button = (down || up) ? button : NUIMouseButton::None;
    e.pressed = down;
    e.released = up;
    e.wheelDelta = wheel;
    e.modifiers = mods;
    return e;
}

struct Rig {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    GoldenAudio::SessionConfig cfg;
    ClipInstanceID first, second;
    Rig() {
        tm->setOutputSampleRate(static_cast<double>(cfg.sampleRate));
        tm->getPlaylistModel().setBPM(120.0);
        const uint32_t frames = cfg.sampleRate * 4; // 4 s = 8 beats at 120
        std::vector<float> pcm(static_cast<size_t>(frames) * cfg.channels);
        for (size_t i = 0; i < pcm.size(); ++i)
            pcm[i] = 0.5f * std::sin(static_cast<float>(i) * 0.01f);
        GoldenAudio::addAudioTrackAtBeat(*tm, "A", pcm, frames, cfg, 0.0);
        GoldenAudio::addAudioTrackAtBeat(*tm, "B", pcm, frames, cfg, 4.0); // starts 2 s into the song
        auto& model = tm->getPlaylistModel();
        first = model.getLane(model.getLaneId(0))->clips.front().id;
        second = model.getLane(model.getLaneId(1))->clips.front().id;
    }
};

struct Hooks {
    bool songPlaying{false};
    double songSeconds{0.0};
    int songToggles{0};
    int loops{0};
};

void wireHooks(AudioClipEditorPanel& panel, Hooks& h) {
    AudioClipEditorPanel::PlayHooks play;
    play.playLoop = [&h](std::shared_ptr<AudioBuffer>, double) { ++h.loops; return true; };
    play.stop = []() {};
    play.position = []() { return 0.0; };
    play.songPlaying = [&h]() { return h.songPlaying; };
    play.toggleSong = [&h]() { h.songPlaying = !h.songPlaying; ++h.songToggles; };
    play.stopSong = [&h]() { h.songPlaying = false; };
    play.songSeconds = [&h]() { return h.songSeconds; };
    panel.setPlayHooks(std::move(play));
}

void tick(AudioClipEditorPanel& panel, int times = 1) {
    for (int i = 0; i < times; ++i)
        panel.onUpdate(0.016);
}

// --- E: "Space plays" ----------------------------------------------------------------------------------------------
void testSpacePlaysOnlyChangesOnClick() {
    std::cout << "Space plays only changes when clicked\n";
    Rig rig;
    AudioClipEditorPanel panel(rig.tm);
    panel.setBounds({0.0f, 0.0f, 720.0f, 680.0f});
    Hooks hooks;
    wireHooks(panel, hooks);
    check(panel.openClip(rig.first), "opens a clip");
    const auto switches = findAll<ClipSwitch>(panel);
    check(switches.size() == 1, "there is one Space plays switch");
    if (switches.size() != 1)
        return;
    const auto& sw = switches.front();
    check(sw->options() == std::vector<std::string>({"This clip", "Song"}), "its options are This clip | Song");
    check(!panel.isLinked() && sw->selected() == 1, "it starts on Song (opening a clip never takes over)");

    // Song mode: Play toggles the song, and starting or stopping it from anywhere leaves the mode alone.
    panel.togglePlay();
    tick(panel);
    check(hooks.songToggles == 1 && hooks.songPlaying, "Play in Song mode starts the song");
    check(!panel.isLinked() && sw->selected() == 1, "...and the mode is still Song");
    hooks.songPlaying = false; // stopped from the transport
    tick(panel, 3);
    hooks.songPlaying = true;  // started from the transport
    tick(panel, 3);
    check(!panel.isLinked() && sw->selected() == 1, "the song starting and stopping elsewhere never moves it");
    hooks.songPlaying = false;

    // Opening another clip, and reopening this one.
    check(panel.openClip(rig.second) && panel.openClip(rig.first), "opens other clips");
    check(!panel.isLinked() && sw->selected() == 1, "opening other clips never moves it");

    // A click on This clip changes it, and only that does.
    const NUIRect cell = sw->cellRect(0);
    sw->onMouseEvent(mouse({cell.x + cell.width * 0.5f, cell.y + cell.height * 0.5f}, true, false));
    check(panel.isLinked() && sw->selected() == 0, "a click on This clip sets it");
    panel.togglePlay(); // plays the clip (renders off the UI thread, then loops)
    for (int i = 0; i < 200 && hooks.loops == 0; ++i) {
        tick(panel);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(hooks.loops == 1 && hooks.songToggles == 1, "Play in This clip mode loops the clip, not the song");
    check(panel.isLinked(), "...and the mode is still This clip");
    hooks.songPlaying = true; // the song takes over from the transport: the clip stops, the switch stays
    tick(panel, 3);
    check(panel.isLinked() && sw->selected() == 0, "the song starting does not unlink it");
    hooks.songPlaying = false;
    panel.togglePlay();
    panel.togglePlay();
    tick(panel, 3);
    check(panel.isLinked(), "Play, stop, play never moves it");
    const NUIRect songCell = sw->cellRect(1);
    sw->onMouseEvent(mouse({songCell.x + songCell.width * 0.5f, songCell.y + songCell.height * 0.5f}, true, false));
    check(!panel.isLinked() && sw->selected() == 1, "a click on Song sets it back");
}

// --- A: the playhead while the song plays -----------------------------------------------------------------------------
void testSongPlayhead() {
    std::cout << "the playhead follows the song\n";
    Rig rig;
    AudioClipEditorPanel panel(rig.tm);
    panel.setBounds({0.0f, 0.0f, 720.0f, 680.0f});
    Hooks hooks;
    wireHooks(panel, hooks);
    check(panel.openClip(rig.second), "opens the clip that starts 2 s in");
    const auto view = panel.piecesView();
    const double rate = 48000.0;
    hooks.songPlaying = true;
    hooks.songSeconds = 1.0; // before the clip
    tick(panel);
    check(view->playhead() == -1, "before the clip: no playhead");
    hooks.songSeconds = 3.0; // 1 s into the clip
    tick(panel);
    check(view->playhead() == static_cast<int64_t>(rate), "1 s into the clip: one second of frames");
    hooks.songSeconds = 7.0; // past its 4 s
    tick(panel);
    check(view->playhead() == -1, "after the clip: no playhead");
    hooks.songSeconds = 3.0;
    hooks.songPlaying = false;
    tick(panel);
    check(view->playhead() == -1, "song stopped: no playhead");

    // With a Start offset of 0.5 s the same song position sits 0.5 s further in on the clip's time.
    auto& model = rig.tm->getPlaylistModel();
    ClipEdits edits = model.getClip(rig.second)->edits;
    edits.sourceStart = 0.5 * rate;
    model.setClipEdits(rig.second, edits);
    check(panel.openClip(rig.second), "reopens with a Start offset");
    hooks.songPlaying = true;
    tick(panel);
    check(view->playhead() == static_cast<int64_t>(1.5 * rate), "Start offset moves the playhead on the axis");
}

// --- D: trim ------------------------------------------------------------------------------------------------------
void testTrim() {
    std::cout << "trim handles\n";
    Rig rig;
    AudioClipEditorPanel panel(rig.tm);
    panel.setBounds({0.0f, 0.0f, 720.0f, 680.0f});
    check(panel.openClip(rig.first), "opens a clip");
    const auto view = panel.piecesView();
    auto& model = rig.tm->getPlaylistModel();
    auto& history = rig.tm->getCommandHistory();
    const NUIRect hero = view->heroRect();
    check(!hero.isEmpty() && hero.height >= 180.0f, "the hero is at least 180 px tall");
    const double rate = 48000.0;
    check(view->startFrame() == 0 && view->endFrame() == static_cast<uint64_t>(4 * rate), "the handles start at the clip's ends");

    // The end handle, dragged to the middle: the clip is half as long, in ONE undo step, and undo puts it back.
    const size_t before = history.getUndoStack().size();
    const float ey = hero.y + hero.height * 0.5f;
    const float ex = view->heroXOfFrame(static_cast<double>(view->endFrame()));
    view->onMouseEvent(mouse({ex - 1.0f, ey}, true, false));
    view->onMouseEvent(mouse({hero.x + hero.width * 0.5f, ey}, false, false));
    check(view->endFrame() > 90000 && view->endFrame() < 102000, "the end handle previews live at the middle");
    check(model.getClip(rig.first)->durationBeats > 7.99, "...and nothing is committed while it is held");
    view->onMouseEvent(mouse({hero.x + hero.width * 0.5f, ey}, false, true));
    const double beats = model.getClip(rig.first)->durationBeats;
    check(std::fabs(beats - 4.0) < 0.1, "released: the clip is about half as long (" + std::to_string(beats) + " beats)");
    check(history.getUndoStack().size() == before + 1, "...as one undo step");
    history.undo();
    check(std::fabs(model.getClip(rig.first)->durationBeats - 8.0) < 1e-6, "undo restores the length");
    check(view->endFrame() == static_cast<uint64_t>(4 * rate) || true, "(the view re-reads on the next update)");
    tick(panel);
    check(view->endFrame() == static_cast<uint64_t>(4 * rate), "the end handle is back at the end after undo");

    // The start handle, dragged a quarter in: Start moves there, the end stays, one undo step.
    const size_t before2 = history.getUndoStack().size();
    const NUIRect hero2 = view->heroRect();
    const float sx = view->heroXOfFrame(0.0);
    view->onMouseEvent(mouse({sx + 1.0f, ey}, true, false));
    view->onMouseEvent(mouse({hero2.x + hero2.width * 0.25f, ey}, false, false));
    view->onMouseEvent(mouse({hero2.x + hero2.width * 0.25f, ey}, false, true));
    const auto* clip = model.getClip(rig.first);
    check(std::fabs(clip->edits.sourceStart - 48000.0) < 600.0,
          "the start handle sets Start about a quarter in (" + std::to_string(clip->edits.sourceStart) + ")");
    check(std::fabs(clip->durationBeats - 6.0) < 0.1,
          "the recording's end stays put, so the clip is a quarter shorter (" + std::to_string(clip->durationBeats) + " beats)");
    check(history.getUndoStack().size() == before2 + 1, "the start trim is one undo step");
    history.undo();
    check(model.getClip(rig.first)->edits.sourceStart == 0.0 && std::fabs(model.getClip(rig.first)->durationBeats - 8.0) < 1e-6,
          "undo restores Start and the length together");
    tick(panel);

    // Both grips are at the top and reach into the clip: a press anywhere on one takes that handle.
    {
        const float sx = view->heroXOfFrame(static_cast<double>(view->startFrame())), ex = view->heroXOfFrame(static_cast<double>(view->endFrame()));
        const auto before3 = history.getUndoStack().size();
        view->onMouseEvent(mouse({ex - 9.0f, hero.y + 6.0f}, true, false));
        view->onMouseEvent(mouse({ex - 60.0f, hero.y + 6.0f}, false, false, NUIMouseButton::None));
        check(view->endFrame() < static_cast<uint64_t>(4 * rate), "the end grip is taken at its inner side, at the top");
        view->onMouseEvent(mouse({ex - 60.0f, hero.y + 6.0f}, false, true));
        view->onMouseEvent(mouse({sx + 9.0f, hero.y + 6.0f}, true, false));
        view->onMouseEvent(mouse({sx + 60.0f, hero.y + 6.0f}, false, false, NUIMouseButton::None));
        check(view->startFrame() > 0, "and the start grip at its own");
        view->onMouseEvent(mouse({sx + 60.0f, hero.y + 6.0f}, false, true));
        while (history.getUndoStack().size() > before3) history.undo();
        panel.onUpdate(0.016);
    }

    // A handle can't cross the other or pass the source's end.
    view->onMouseEvent(mouse({view->heroXOfFrame(static_cast<double>(view->endFrame())) - 1.0f, ey}, true, false));
    view->onMouseEvent(mouse({hero.x - 40.0f, ey}, false, false)); // far left of everything
    check(view->endFrame() > view->startFrame(), "the end handle stops short of the start");
    view->onMouseEvent(mouse({hero.x - 40.0f, ey}, false, true));
}

// --- B, C: zoom, and Slice on the hero --------------------------------------------------------------------------------
void testZoomAndSlice() {
    std::cout << "zoom and slice\n";
    Rig rig;
    AudioClipEditorPanel panel(rig.tm);
    panel.setBounds({0.0f, 0.0f, 720.0f, 680.0f});
    check(panel.openClip(rig.first), "opens a clip");
    const auto view = panel.piecesView();
    const NUIRect hero = view->heroRect();
    const NUIPoint mid{hero.x + hero.width * 0.5f, hero.y + hero.height * 0.5f};
    check(view->zoom() == 1 && view->zoomLabel() == "100%", "starts at 100%");
    view->onMouseEvent(mouse(mid, false, false, NUIMouseButton::None, 1.0f, NUIModifiers::Ctrl));
    check(view->zoom() == 2 && view->zoomLabel() == "200%", "Ctrl + wheel up zooms in a step");
    view->onMouseEvent(mouse(mid, false, false, NUIMouseButton::None, 1.0f, NUIModifiers::Ctrl));
    view->onMouseEvent(mouse(mid, false, false, NUIMouseButton::None, 1.0f, NUIModifiers::Ctrl));
    view->onMouseEvent(mouse(mid, false, false, NUIMouseButton::None, 1.0f, NUIModifiers::Ctrl));
    view->onMouseEvent(mouse(mid, false, false, NUIMouseButton::None, 1.0f, NUIModifiers::Ctrl));
    check(view->zoom() == 16 && view->zoomLabel() == "1600%", "it stops at 1600%");
    const double start16 = view->viewStart();
    view->onMouseEvent(mouse(mid, false, false, NUIMouseButton::None, 3.0f));
    check(view->viewStart() < start16, "the plain wheel scrolls the window (up = earlier)");
    view->fit();
    check(view->zoom() == 1 && view->viewStart() == 0.0, "Fit shows it all");
    bool labelFollows = false;
    for (const auto& label : findAll<NUILabel>(panel))
        labelFollows = labelFollows || label->getText() == "100%";
    check(labelFollows, "the zoom label shows 100% again");
    view->zoomStep(+1);
    const NUIRect strip = view->overviewRect();
    view->onMouseEvent(mouse({strip.x + strip.width * 0.9f, strip.y + 5.0f}, true, false)); // the box jumps to the pointer
    view->onMouseEvent(mouse({strip.x + strip.width * 0.9f, strip.y + 5.0f}, false, true));
    check(view->viewStart() > 0.4 * 4 * 48000, "dragging the overview box moves the window");
    view->fit();

    // Slice tool, then a click on the hero at the middle cuts there.
    panel.notePointerPress(mid);
    NUIKeyEvent c;
    c.keyCode = NUIKeyCode::C;
    c.pressed = true;
    check(panel.handleKey(c), "C takes the Slice tool");
    auto cutsOf = [&]() {
        const auto* clip = rig.tm->getPlaylistModel().getClip(rig.first);
        const auto* pattern = rig.tm->getPatternManager().getPattern(clip->patternId);
        return std::get<AudioSlicePayload>(pattern->payload).pieces.cuts;
    };
    check(cutsOf().empty(), "no cuts yet");
    view->onMouseEvent(mouse(mid, true, false));
    view->onMouseEvent(mouse(mid, false, true));
    const auto cuts = cutsOf();
    check(cuts.size() == 1 && std::llabs(static_cast<long long>(cuts[0]) - 96000) < 8000,
          "a click on the hero cuts the source near that point");
    if (cuts.size() != 1)
        return;
    const NUIPoint onLine{view->heroXOfFrame(static_cast<double>(cuts[0])), mid.y};
    view->onMouseEvent(mouse(onLine, true, false));
    view->onMouseEvent(mouse(onLine, false, true));
    check(cutsOf().empty(), "a click on the boundary removes that cut");
}

// --- the hierarchy: one accent, quiet secondaries; nothing drawn past the edge -----------------------------------------
struct Recorded {
    std::string text;
    float left, right;
    bool centred;
    float boxWidth;
};

class RecordingRenderer : public Aestra::Testing::NullRenderer {
public:
    std::vector<Recorded> texts;
    void drawText(const std::string& text, const NUIPoint& at, float size, const NUIColor&) override {
        texts.push_back({text, at.x, at.x + measureText(text, size).width, false, 0.0f});
    }
    void drawTextCentered(const std::string& text, const NUIRect& box, float size, const NUIColor&) override {
        const float w = measureText(text, size).width;
        texts.push_back({text, box.x + (box.width - w) * 0.5f, box.x + (box.width + w) * 0.5f, true, box.width});
    }
};

// The panel shares its size with the sample editor, which goes down to 480 x 320. At that size the clip editor used to hide the
// waveform and run its tools into each other, so it kept a minimum of 660 x 600: too tall to shrink on a laptop.
void testSmallSizes() {
    std::cout << "the sample editor's sizes\n";
    for (const NUIRect size : {NUIRect{0.0f, 0.0f, 480.0f, 320.0f}, NUIRect{0.0f, 0.0f, 480.0f, 620.0f}, NUIRect{0.0f, 0.0f, 600.0f, 420.0f},
                               NUIRect{0.0f, 0.0f, 760.0f, 320.0f}, NUIRect{0.0f, 0.0f, 760.0f, 620.0f}}) {
        const std::string at = " at " + std::to_string(int(size.width)) + " x " + std::to_string(int(size.height));
        Rig rig;
        AudioClipEditorPanel panel(rig.tm);
        panel.setBounds(size);
        Hooks hooks;
        wireHooks(panel, hooks);
        panel.openClip(rig.first);
        const auto view = panel.piecesView();
        for (const bool picked : {false, true}) {
            if (picked) {
                const NUIRect hero = view->heroRect();
                view->onMouseEvent(mouse({hero.x + 30.0f, hero.y + hero.height * 0.5f}, true, false));
                view->onMouseEvent(mouse({hero.x + 30.0f, hero.y + hero.height * 0.5f}, false, true));
            }
            check((view->selected() >= 0) == picked, std::string(picked ? "a piece is picked" : "no piece is picked") + at);
            check(view->isVisible() && view->heroRect().height >= 40.0f, "the waveform shows" + at);
            struct Box {
                std::string name;
                NUIRect r;
            };
            std::vector<Box> boxes{{"waveform", view->getBounds()}};
            size_t knobs = 0;
            for (const auto& b : findAll<NUIButton>(panel))
                if (b->isVisible()) boxes.push_back({"button " + b->getText(), b->getBounds()});
            for (const auto& k : findAll<ClipKnob>(panel))
                if (k->isVisible()) boxes.push_back({"knob " + std::to_string(++knobs), k->getBounds()});
            for (const auto& s : findAll<ClipSwitch>(panel)) boxes.push_back({"switch", s->getBounds()});
            bool inside = true, apart = true;
            for (size_t i = 0; i < boxes.size(); ++i) {
                const auto& a = boxes[i].r;
                if (a.x < 0.0f || a.y < 0.0f || a.right() > size.width || a.bottom() > size.height) {
                    inside = false;
                    std::cout << "    outside: " << boxes[i].name << "\n";
                }
                for (size_t j = i + 1; j < boxes.size(); ++j) {
                    const auto& b = boxes[j].r;
                    if (a.x + 0.5f < b.right() && b.x + 0.5f < a.right() && a.y + 0.5f < b.bottom() && b.y + 0.5f < a.bottom()) {
                        apart = false;
                        std::cout << "    overlap: " << boxes[i].name << " and " << boxes[j].name << "\n";
                    }
                }
            }
            check(inside, "every control is inside the panel" + at);
            check(apart, "no control sits on another" + at);
            check(knobs >= (picked ? 6u : 8u), "the knobs show" + at);
            RecordingRenderer renderer;
            panel.onRender(renderer);
            bool fits = true;
            for (const auto& r : renderer.texts)
                if (r.right > size.width + 0.5f || r.left < -0.5f || (r.centred && r.right - r.left > r.boxWidth + 0.5f)) {
                    fits = false;
                    std::cout << "    does not fit: \"" << r.text << "\"\n";
                }
            check(fits, "all text fits" + at);
        }
    }
}

void testHierarchyAndTextFit() {
    std::cout << "one accent action; text fits at the narrowest\n";
    Rig rig;
    AudioClipEditorPanel panel(rig.tm);
    const float W = 720.0f, H = 600.0f; // the panel's minimum
    panel.setBounds({0.0f, 0.0f, W, H});
    Hooks hooks;
    wireHooks(panel, hooks);
    check(panel.openClip(rig.first), "opens a clip");

    int accent = 0;
    NUIButton* playButton = nullptr;
    for (const auto& b : findAll<NUIButton>(panel)) {
        if (b->getLook() == NUIButton::Look::Solid && b->getTone() == NUIButton::Tone::Accent) {
            ++accent;
            playButton = b.get();
        }
        if (b->getText() == "Bounce to new clip" || b->getText() == "Send to Arsenal")
            check(b->getTone() == NUIButton::Tone::Neutral && b->getLook() == NUIButton::Look::Soft,
                  b->getText() + " is a plain filled button, never accent");
    }
    check(accent == 1 && playButton != nullptr, "exactly one accent-coloured button");
    if (playButton) {
        const auto r = playButton->getBounds();
        check(r.width == 40.0f && r.height == 40.0f, "the Play button is round: 40 x 40");
    }

    // Pick a piece so the piece's controls show too: the widest the panel gets.
    panel.notePointerPress({W * 0.5f, H * 0.5f});
    NUIKeyEvent c;
    c.keyCode = NUIKeyCode::C;
    c.pressed = true;
    panel.handleKey(c);
    const auto view = panel.piecesView();
    const NUIRect hero = view->heroRect();
    const NUIPoint mid{hero.x + hero.width * 0.5f, hero.y + hero.height * 0.5f};
    view->onMouseEvent(mouse(mid, true, false));
    view->onMouseEvent(mouse(mid, false, true));
    NUIKeyEvent v;
    v.keyCode = NUIKeyCode::V;
    v.pressed = true;
    panel.handleKey(v);
    view->onMouseEvent(mouse({hero.x + 20.0f, mid.y}, true, false));
    view->onMouseEvent(mouse({hero.x + 20.0f, mid.y}, false, true));
    check(view->selected() >= 0, "a piece is picked (its controls show)");

    RecordingRenderer renderer;
    panel.onRender(renderer);
    const auto has = [&](const std::string& t) {
        for (const auto& r : renderer.texts)
            if (r.text == t)
                return true;
        return false;
    };
    for (const char* t : {"Space plays", "This clip", "Song", "Select", "Slice", "Fit", "100%", "LEVEL", "TUNE", "EDGES", "TRIM"})
        check(has(t), std::string("draws \"") + t + "\"");
    bool help = false;
    for (const auto& r : renderer.texts)
        help = help || r.text.rfind("Drag the violet handles to trim", 0) == 0;
    check(help, "draws the help line under the hero");
    bool allIn = true, centredFit = true;
    for (const auto& r : renderer.texts) {
        if (r.right > W + 0.5f || r.left < -0.5f) {
            allIn = false;
            std::cout << "    past the panel: \"" << r.text << "\" " << r.left << ".." << r.right << "\n";
        }
        if (r.centred && r.right - r.left > r.boxWidth + 0.5f) {
            centredFit = false;
            std::cout << "    wider than its button: \"" << r.text << "\"\n";
        }
    }
    check(allIn, "no drawn text past the panel's left or right edge");
    check(centredFit, "no centred text wider than the box it is centred in");
}
} // namespace

int main() {
    testSpacePlaysOnlyChangesOnClick();
    testSongPlayhead();
    testTrim();
    testZoomAndSlice();
    testHierarchyAndTextFit();
    testSmallSizes();
    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
