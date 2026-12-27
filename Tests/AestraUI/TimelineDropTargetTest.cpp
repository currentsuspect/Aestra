// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Dropping into a project with no used tracks lands on Track 1, and the next drop on Track 2.
//
// Owner report (2026-11-08): "dragging in a clip when there is no tracks is flippant, sometimes lands on track 1
// sometimes even track 3". A new project is forty-odd untouched "Track N" tracks, all folded into the "N empty tracks"
// row. A drop on that row appended a brand-new track after all of them, named after the sample, and the number beside
// a track name was read from a trailing digit in the name: "kick 3" showed as track 3, "snare 1" as track 1.

#include "../Support/NullRenderer.h"
#include "Commands/ImportMidiPatternsCommand.h"
#include "NUIComponent.h"
#include "NUIThemeSystem.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TimelineFold.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>

using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

/** @brief Untouched "Track N" tracks, all in view until hidden (a new project has just the one). */
struct Fixture {
    std::shared_ptr<TrackManager> trackManager;
    std::shared_ptr<AestraUI::NUIComponent> root;
    std::shared_ptr<TrackManagerUI> manager;
    PatternID pattern;

    void build(int tracks) {
        trackManager = std::make_shared<TrackManager>();
        trackManager->setCommandSink([](const AudioQueueCommand&) { return true; });
        auto& playlist = trackManager->getPlaylistModel();
        for (int i = 1; i <= tracks; ++i) {
            const std::string name = "Track " + std::to_string(i);
            const PlaylistLaneID laneId = playlist.createLane(name);
            auto* channel = trackManager->addChannel("Channel " + std::to_string(i));
            trackManager->createTrack(laneId, name, channel->getChannelId());
        }
        pattern = trackManager->getPatternManager().createMidiPattern("Beat", 4.0, MidiPayload{});

        manager = std::make_shared<TrackManagerUI>(trackManager);
        manager->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root = std::make_shared<AestraUI::NUIComponent>();
        root->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root->addChild(manager);
        manager->refreshTracks();
        Aestra::Testing::NullRenderer renderer;
        root->onRender(renderer);
    }

    AestraUI::DragData patternDrag() const {
        AestraUI::DragData data;
        data.type = AestraUI::DragDataType::Pattern;
        data.displayName = "Beat";
        data.customData = pattern;
        return data;
    }

    // A point on the folded row: just under the last track row in view, or with none in view, the first point (top
    // down) where the timeline says a drop would land.
    AestraUI::NUIPoint foldRowPoint() {
        const float controls = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
        const float x = controls + 200.0f;
        float below = 0.0f;
        for (const auto& child : manager->getChildren())
            if (auto row = std::dynamic_pointer_cast<TrackUIComponent>(child))
                below = std::max(below, row->getBounds().y + row->getBounds().height);
        for (float y = below; y < 600.0f; y += 2.0f) {
            if (manager->onDragOver(patternDrag(), {x, y}) == AestraUI::DropFeedback::Copy) {
                return {x, y + 4.0f};
            }
        }
        return {x, -1.0f};
    }

    size_t rowsInView() {
        size_t rows = 0;
        for (const auto& child : manager->getChildren())
            if (std::dynamic_pointer_cast<TrackUIComponent>(child))
                ++rows;
        return rows;
    }

    /** @brief Click the words in the row under the last track ("Hide 2 empty tracks" / "Show 2 empty tracks"). */
    bool clickFoldRow(float x) {
        float below = 0.0f;
        for (const auto& child : manager->getChildren())
            if (auto row = std::dynamic_pointer_cast<TrackUIComponent>(child))
                below = std::max(below, row->getBounds().bottom());
        AestraUI::NUIMouseEvent click;
        click.position = {x, below + 24.0f};
        click.button = AestraUI::NUIMouseButton::Left;
        click.pressed = true;
        return manager->onMouseEvent(click);
    }

    // Which track (by its position, 1-based) holds clips, or 0 if none / several.
    int usedTrackNumber() {
        auto& playlist = trackManager->getPlaylistModel();
        int found = 0;
        for (size_t i = 0; i < playlist.getLaneCount(); ++i) {
            const auto* lane = playlist.getLane(playlist.getLaneId(i));
            if (lane && !lane->clips.empty()) {
                if (found != 0)
                    return -1;
                found = static_cast<int>(i) + 1;
            }
        }
        return found;
    }
    size_t laneCount() { return trackManager->getPlaylistModel().getLaneCount(); }
};

// Owner, 2026-12-21: "when I add a new track, it shows up as hidden ... make it that it's shown by default. Then you can
// hide by clicking the button yourself".
void testAnAddedTrackIsInViewUntilHidden() {
    Fixture f;
    f.build(1);
    check(f.rowsInView() == 1, "a new project shows its one track");
    f.manager->addTrack();
    f.manager->addTrack();
    check(f.rowsInView() == 3, "added tracks are in view straight away, got " + std::to_string(f.rowsInView()));

    f.clickFoldRow(44.0f); // on "Hide 2 empty tracks"
    check(f.rowsInView() == 1, "hide folds the empty tracks away, got " + std::to_string(f.rowsInView()));
    check(f.laneCount() == 3, "and deletes nothing");

    f.manager->addTrack();
    check(f.rowsInView() == 4, "adding a track while they are hidden brings it into view, got " + std::to_string(f.rowsInView()));
}

void testFirstDropLandsOnTrackOneAndTheNextOnTrackTwo(bool hidden) {
    Fixture f;
    f.build(5);
    if (hidden)
        f.clickFoldRow(44.0f);
    check(f.rowsInView() == (hidden ? 1u : 5u), "the empty tracks are in the state this case is about");
    const AestraUI::NUIPoint at = f.foldRowPoint();
    check(at.y >= 0.0f, "the row under the last track accepts a drop");

    const auto first = f.manager->onDrop(f.patternDrag(), at);
    check(first.accepted, "the first drop is accepted");
    check(f.laneCount() == 5, "no new track is made while untouched ones are left");
    check(f.usedTrackNumber() == 1, "the first drop lands on Track 1");

    // Dropping under the last track again uses the next empty track.
    f.manager->refreshTracks();
    const auto second = f.manager->onDrop(f.patternDrag(), f.foldRowPoint());
    check(second.accepted, "the second drop is accepted");
    check(f.laneCount() == 5, "still no new track");
    auto& playlist = f.trackManager->getPlaylistModel();
    check(!playlist.getLane(playlist.getLaneId(1))->clips.empty(), "the second drop lands on Track 2");

    // One undo takes the clip back off Track 2.
    f.trackManager->getCommandHistory().undo();
    check(playlist.getLane(playlist.getLaneId(1))->clips.empty(), "undo takes the clip off Track 2");
    check(f.laneCount() == 5, "and leaves no track behind");
}

// Found while checking the owner's 2026-12-22 note: the preview was shown anywhere below the tracks, but a drop more than
// one row's height down was refused.
void testADropFarBelowTheLastTrackStillLands() {
    Fixture f;
    f.build(2);
    const AestraUI::NUIPoint far{f.foldRowPoint().x, 560.0f};
    check(f.manager->onDragOver(f.patternDrag(), far) == AestraUI::DropFeedback::Copy, "the preview accepts it");
    check(f.manager->onDrop(f.patternDrag(), far).accepted, "and so does the drop");
    check(f.usedTrackNumber() == 1 && f.laneCount() == 2, "it fills Track 1");
}

void testWithNoEmptyTrackLeftADropMakesANewOne() {
    Fixture f;
    f.build(1);
    f.manager->onDrop(f.patternDrag(), f.foldRowPoint()); // fills Track 1
    f.manager->refreshTracks();
    const auto result = f.manager->onDrop(f.patternDrag(), f.foldRowPoint());
    check(result.accepted, "a drop below the last track still works with nothing folded");
    check(f.laneCount() == 2, "and makes a new track");
}

// Owner, 2026-12-22: "use the position for track numbers". A default "Track 2" third in the list read 2, beside another 2.
void testTheNumberIsTheTracksPlace() {
    Fixture f;
    f.build(3);
    size_t place = 0;
    for (const auto& child : f.manager->getChildren())
        if (auto row = std::dynamic_pointer_cast<TrackUIComponent>(child))
            check(row->trackNumberForLane() == place++, "row " + std::to_string(place) + " is numbered by its place");
    check(place == 3, "three rows were numbered");
}

// Owner, 2026-12-22: dragging an .aes onto the timeline did nothing. It opens, wherever on the timeline it lands.
void testAProjectDroppedOnTheTimelineOpens() {
    Fixture f;
    f.build(1);
    std::string opened;
    f.manager->setOnProjectDropped([&](const std::string& path) { opened = path; });
    AestraUI::DragData data;
    data.type = AestraUI::DragDataType::Project;
    data.filePath = "/songs/Fiesta.aes";
    const float x = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth + 200.0f;
    for (const float y : {200.0f, 590.0f}) {
        opened.clear();
        check(f.manager->onDragEnter(data, {x, y}) == AestraUI::DropFeedback::Copy &&
                  f.manager->onDragOver(data, {x, y}) == AestraUI::DropFeedback::Copy, "the timeline says yes to a project");
        check(f.manager->onDrop(data, {x, y}).accepted && opened == data.filePath, "and opens it");
        check(f.laneCount() == 1 && f.usedTrackNumber() == 0, "without making a track or a clip of it");
    }
}

// Owner, 2026-12-22: "I can't drag and drop MIDI". Every part of the file lands at the drop, the first on the track under
// the pointer, and one undo takes all of it back.
void testAMidiFileLandsWhereItIsDropped() {
    Fixture f;
    f.build(2);
    auto& playlist = f.trackManager->getPlaylistModel();
    auto& patterns = f.trackManager->getPatternManager();
    auto& history = f.trackManager->getCommandHistory();
    const auto clips = [&] {
        size_t n = 0;
        for (const auto& id : playlist.getLaneIDs()) n += playlist.getLane(id)->clips.size();
        return n;
    };
    // Something already on the second track: the file's second part must not land on it.
    ClipInstance busy;
    busy.id = ClipInstanceID::generate();
    busy.durationBeats = 4.0;
    busy.patternId = f.pattern;
    playlist.addClip(playlist.getLaneId(1), busy);

    std::string dropped;
    int row = -1;
    double beat = -1.0;
    std::shared_ptr<ImportMidiPatternsCommand> import;
    f.manager->setOnMidiDropped([&](const std::string& path, int r, double b) {
        dropped = path; row = r; beat = b;
        std::vector<Midi::ImportedPattern> plan(2);
        plan[0].name = "Keys"; plan[0].lengthBeats = 16.0; plan[0].notes.push_back(MidiNote{});
        plan[1].name = "Bass"; plan[1].lengthBeats = 8.0; plan[1].notes.push_back(MidiNote{});
        import = std::make_shared<ImportMidiPatternsCommand>(patterns, std::move(plan));
        return f.manager->placeImportedPatterns(import, r, b);
    });
    AestraUI::DragData data;
    data.type = AestraUI::DragDataType::MidiClip;
    data.filePath = "/songs/Flow Test.mid";
    const float x = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth + 300.0f;
    const AestraUI::NUIPoint at{x, f.manager->getChildren().empty() ? 100.0f : [&] {
        for (const auto& child : f.manager->getChildren())
            if (auto track = std::dynamic_pointer_cast<TrackUIComponent>(child)) return track->getBounds().y + 10.0f;
        return 100.0f;
    }()};
    check(f.manager->onDragEnter(data, at) == AestraUI::DropFeedback::Copy, "the timeline says yes to a MIDI file");
    check(f.manager->onDrop(data, at).accepted && dropped == data.filePath && row == 0 && beat > 0.0, "it lands on the track under the pointer");
    const auto& first = playlist.getLane(playlist.getLaneId(0))->clips;
    check(first.size() == 1 && first[0].startBeat == beat && first[0].durationBeats == 16.0 &&
              first[0].patternId == import->createdIds()[0], "at the beat it was dropped on, at its full length");
    check(playlist.getLane(playlist.getLaneId(1))->clips.size() == 1, "the second part leaves the busy track below alone");
    check(f.laneCount() == 3 && clips() == 3, "and gets a track of its own");
    const PatternID keys = import->createdIds()[0];
    history.undo();
    check(clips() == 1 && f.laneCount() == 2 && !patterns.getPattern(keys), "one undo takes back clips, track and patterns");
    history.redo();
    check(clips() == 3 && f.laneCount() == 3 && patterns.getPattern(keys), "and one redo brings them all back");

    f.manager->setOnMidiDropped([](const std::string&, int, double) { return false; });
    check(!f.manager->onDrop(data, at).accepted && clips() == 3, "a file with nothing in it is refused and leaves nothing");
}

void writeWav(const std::filesystem::path& path) {
    const uint32_t frames = 4800, rate = 48000, bytes = frames * 2;
    std::ofstream out(path, std::ios::binary);
    const auto put = [&](uint32_t v, int n) { for (int i = 0; i < n; ++i) out.put(static_cast<char>(v >> (8 * i))); };
    out << "RIFF"; put(36 + bytes, 4); out << "WAVEfmt "; put(16, 4); put(1, 2); put(1, 2); put(rate, 4); put(rate * 2, 4); put(2, 2); put(16, 2);
    out << "data"; put(bytes, 4);
    for (uint32_t i = 0; i < frames; ++i) put(i % 100 < 50 ? 4000 : 61536, 2);
}

// 27 Dec 2026: two sounds dropped together under the tracks both landed on Track 1. The first was still loading, so its
// track looked empty to the second.
void testSoundsDroppedTogetherGetATrackEach() {
    const auto dir = std::filesystem::temp_directory_path() / ("aestra-drop-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
    Fixture f;
    f.build(2);
    auto& playlist = f.trackManager->getPlaylistModel();
    const auto at = f.foldRowPoint();
    for (int i = 0; i < 3; ++i) {
        AestraUI::DragData data;
        data.type = AestraUI::DragDataType::File;
        data.displayName = "sound " + std::to_string(i) + ".wav";
        data.filePath = (dir / data.displayName).string();
        writeWav(data.filePath);
        const auto landed = i == 0 ? std::optional(f.manager->onDrop(data, at)) : f.manager->onDropAnother(data, at, i);
        check(landed && landed->accepted, data.displayName + " is taken");
    }
    const auto clipsOn = [&](size_t lane) { return lane < playlist.getLaneCount() ? playlist.getLane(playlist.getLaneId(lane))->clips.size() : size_t{0}; };
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (clipsOn(0) + clipsOn(1) + clipsOn(2) < 3 && std::chrono::steady_clock::now() < until) {
        static_cast<AestraUI::NUIComponent&>(*f.manager).onUpdate(0.016); // finished loads are taken in here
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(clipsOn(0) == 1 && clipsOn(1) == 1 && clipsOn(2) == 1, "three sounds dropped together get a track each, got " +
          std::to_string(clipsOn(0)) + ", " + std::to_string(clipsOn(1)) + ", " + std::to_string(clipsOn(2)));
    check(f.laneCount() == 3, "two empty tracks are filled and one is made, got " + std::to_string(f.laneCount()));
    std::filesystem::remove_all(dir);
}

} // namespace

int main() {
    testSoundsDroppedTogetherGetATrackEach();
    testAMidiFileLandsWhereItIsDropped();
    testAProjectDroppedOnTheTimelineOpens();
    testAnAddedTrackIsInViewUntilHidden();
    testFirstDropLandsOnTrackOneAndTheNextOnTrackTwo(false);
    testFirstDropLandsOnTrackOneAndTheNextOnTrackTwo(true);
    testADropFarBelowTheLastTrackStillLands();
    testWithNoEmptyTrackLeftADropMakesANewOne();
    testTheNumberIsTheTracksPlace();
    if (g_failures == 0) {
        std::cout << "[PASS] drops into an empty project fill Track 1, then 2; numbers are the track's place\n";
        return 0;
    }
    return 1;
}
