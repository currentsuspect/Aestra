// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Phase-3 workspace-state roundtrip: the optional viewFocus/pianoRollOpen/
// sequencerOpen UIState fields must survive serialize -> load, and legacy
// files (no workspace keys) must load with the historical defaults (empty
// viewFocus = Timeline, overlays closed) without failing.

#include "../../Source/Core/ProjectSerializer.h"
#include "../../Source/Core/UIState.h"
#include "../Support/TestTempDirectory.h"
#include "AestraPlatform.h"
#include "Models/TrackManager.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

namespace {

void require(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

// Runs the block with @p path as the current directory, restoring the old one on scope exit: the
// UIState loader resolves its file through the current directory when no platform utils are installed.
class CurrentPathScope {
public:
    explicit CurrentPathScope(const std::filesystem::path& path) : m_previous(std::filesystem::current_path()) {
        std::filesystem::current_path(path);
    }
    ~CurrentPathScope() {
        std::error_code ec;
        std::filesystem::current_path(m_previous, ec);
    }
    CurrentPathScope(const CurrentPathScope&) = delete;
    CurrentPathScope& operator=(const CurrentPathScope&) = delete;

private:
    std::filesystem::path m_previous;
};

std::string serializeWithUI(const std::shared_ptr<Aestra::Audio::TrackManager>& tm,
                            const ProjectSerializer::UIState& ui) {
    auto ser = ProjectSerializer::serialize(tm, 120.0, 0.0, 2, &ui);
    require(ser.ok, "serialize with UIState failed");
    require(!ser.contents.empty(), "serialize produced empty contents");
    return ser.contents;
}

} // namespace

int main() {
    using namespace Aestra;
    using namespace Aestra::Audio;

    const Tests::ScopedTempDirectory tempDirScope{"WorkspaceStateRoundTrip"};
    const auto& tempDir = tempDirScope.path();

    auto makeManager = []() {
        auto tm = std::make_shared<TrackManager>();
        tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
        return tm;
    };

    // --- Roundtrip: timeline workspace + remembered-open editor flags.
    {
        ProjectSerializer::UIState ui;
        ui.viewFocus = "timeline";
        ui.pianoRollOpen = true;
        ui.sequencerOpen = true;

        const std::string contents = serializeWithUI(makeManager(), ui);
        const auto path = tempDir / "timeline-editors.aes";
        require(ProjectSerializer::writeAtomically(path.string(), contents), "atomic write failed");

        auto tm = makeManager();
        const auto result = ProjectSerializer::load(path.string(), tm);
        require(result.ok, "load failed for timeline editors file");
        require(result.ui.has_value(), "UIState missing from load result");
        require(result.ui->viewFocus == "timeline", "viewFocus did not roundtrip");
        require(result.ui->pianoRollOpen, "pianoRollOpen did not roundtrip");
        require(result.ui->sequencerOpen, "sequencerOpen did not roundtrip");
    }

    // --- Roundtrip: every persisted focus name.
    for (const std::string focusName : {"arsenal", "timeline", "audition", "routingMap"}) {
        ProjectSerializer::UIState ui;
        ui.viewFocus = focusName;
        const std::string contents = serializeWithUI(makeManager(), ui);
        const auto path = tempDir / ("focus-" + focusName + ".aes");
        require(ProjectSerializer::writeAtomically(path.string(), contents), "atomic write failed");

        auto tm = makeManager();
        const auto result = ProjectSerializer::load(path.string(), tm);
        require(result.ok, "load failed for focus name " + focusName);
        require(result.ui.has_value() && result.ui->viewFocus == focusName,
                "focus name " + focusName + " did not roundtrip");
    }

    // --- Legacy compatibility: file with no ui/workspace keys -> defaults.
    {
        // serialize(..., /*uiState=*/nullptr) omits the whole "ui" section —
        // exactly what a pre-phase-3 file looks like.
        auto ser = ProjectSerializer::serialize(makeManager(), 120.0, 0.0, 2, nullptr);
        require(ser.ok, "legacy serialize failed");
        const auto path = tempDir / "legacy-no-ui.aes";
        require(ProjectSerializer::writeAtomically(path.string(), ser.contents), "legacy atomic write failed");

        auto tm = makeManager();
        const auto result = ProjectSerializer::load(path.string(), tm);
        require(result.ok, "legacy file (no ui section) must load cleanly");
        require(!result.ui.has_value() || result.ui->viewFocus.empty(),
                "legacy file must not restore a workspace focus");
        require(!result.ui.has_value() || (!result.ui->pianoRollOpen && !result.ui->sequencerOpen),
                "legacy file must keep overlays closed");
    }

    // --- Each project keeps its own timeline loop; a damaged one falls back to the whole song.
    {
        ProjectSerializer::UIState ui;
        ui.loop = {5, 8.0, 24.0};
        const std::string contents = serializeWithUI(makeManager(), ui);
        const auto path = tempDir / "loop.aes";
        require(ProjectSerializer::writeAtomically(path.string(), contents), "atomic write failed");
        const auto result = ProjectSerializer::load(path.string(), makeManager());
        require(result.ok && result.ui.has_value(), "load failed for loop file");
        require(result.ui->loop.preset == 5 && result.ui->loop.startBeat == 8.0 && result.ui->loop.endBeat == 24.0,
                "the loop did not roundtrip");

        Aestra::JSON damaged = Aestra::JSON::object();
        Aestra::timelineLoopToJson(damaged, {5, 24.0, 8.0});
        require(Aestra::timelineLoopFromJson(damaged).preset == 6, "a backwards loop must open as the whole song");
        require(Aestra::timelineLoopFromJson(Aestra::JSON::object()).preset == 6, "a file without a loop must open as the whole song");
    }

    // --- Legacy phase-3 file: viewFocus "pianoRoll" must degrade, not resurrect.
    {
        // Serialize with the phase-3 protocol string, which the loader no
        // longer recognizes as a workspace focus (the piano roll is now a
        // contextual editor, not a workspace).
        ProjectSerializer::UIState ui;
        ui.viewFocus = "pianoRoll";
        ui.pianoRollOpen = true;
        const std::string contents = serializeWithUI(makeManager(), ui);
        const auto focusKey = contents.find("\"viewFocus\"");
        require(focusKey != std::string::npos &&
                    contents.find("\"pianoRoll\"", focusKey) != std::string::npos,
                "legacy fixture must contain viewFocus = pianoRoll before load");
        const auto path = tempDir / "legacy-pianoRoll-focus.aes";
        require(ProjectSerializer::writeAtomically(path.string(), contents), "atomic write failed");

        auto tm = makeManager();
        const auto result = ProjectSerializer::load(path.string(), tm);
        require(result.ok, "legacy pianoRoll-focus file must load cleanly");
        require(result.ui.has_value() && result.ui->viewFocus.empty(),
                "legacy pianoRoll focus must be dropped (default Timeline)");
        require(result.ui->pianoRollOpen, "remembered-open editor flag must survive alongside the dropped focus");
    }

    // --- Malformed focus name still restores flags (focus falls back to Timeline).
    {
        ProjectSerializer::UIState ui;
        ui.viewFocus = "notAFocus";
        ui.pianoRollOpen = true;
        const std::string contents = serializeWithUI(makeManager(), ui);
        const auto path = tempDir / "bad-focus.aes";
        require(ProjectSerializer::writeAtomically(path.string(), contents), "atomic write failed");

        auto tm = makeManager();
        const auto result = ProjectSerializer::load(path.string(), tm);
        require(result.ok, "file with malformed focus must load cleanly");
        require(!result.ui.has_value() || result.ui->viewFocus.empty(),
                "malformed focus must be dropped (default Timeline)");
        // The app restore path (AestraApp::applyUIState) is not headless;
        // the serializer contract is that the flag still survives alongside a
        // malformed focus, so the caller can apply it with the Timeline fallback.
        require(result.ui.has_value() && result.ui->pianoRollOpen,
                "pianoRollOpen must survive alongside a malformed focus");
    }


    {   // The app window geometry: an out-of-range saved size must keep the 1280x720 default, not become
        // a zero-sized window (the checked integer read's 0 fallback must not overwrite the default). The
        // loader resolves ui_state.json through the current directory (no platform utils in this harness),
        // so run inside the temp dir and never touch the real one.
        const Tests::ScopedTempDirectory geometryDir{"UIStateGeometry"};
        const CurrentPathScope currentPathScope{geometryDir.path()};
        require(Platform::getUtils() == nullptr, "test uses the current-directory ui_state path");
        const std::string statePath = Aestra::UIState::getUIStatePath();
        // Compare canonicalized paths: on macOS the temp root is a symlink (/var -> /private/var), so a
        // string-prefix check against the unresolved temp path fails spuriously (nightly, 15 Dec 2026).
        const std::string canonDir = std::filesystem::canonical(geometryDir.path()).string();
        const std::string canonState = std::filesystem::canonical(std::filesystem::path(statePath).parent_path()).string();
        require(canonState == canonDir, "the ui_state fixture stays inside the temp dir");
        const auto writeState = [&statePath](const char* contents) {
            std::ofstream out(statePath, std::ios::binary | std::ios::trunc);
            require(static_cast<bool>(out), "ui_state fixture opened");
            out << contents;
            out.close();
            require(static_cast<bool>(out), "ui_state fixture written");
        };

        writeState(R"({"window":{"x":1e1000,"y":50,"width":1e1000,"height":1e1000}})");
        Aestra::UIState geometry;
        geometry.load();
        require(geometry.windowWidth == 1280 && geometry.windowHeight == 720,
                "an out-of-range saved window size keeps the default size");
        require(geometry.windowX == 100, "an out-of-range saved x keeps the default position");
        require(geometry.windowY == 50, "in-range saved values still apply");

        writeState(R"({"window":{"x":10,"y":20,"width":800,"height":600}})");
        Aestra::UIState valid;
        valid.load();
        require(valid.windowX == 10 && valid.windowY == 20 && valid.windowWidth == 800 && valid.windowHeight == 600,
                "valid saved geometry applies unchanged");

        // The float fields follow the same rule: non-finite or past float range keeps the default.
        writeState(R"({"panels":{"browserWidth":1e1000,"mixerHeight":300},"trackView":{"horizontalZoom":1e1000,"verticalZoom":2.5,"scrollX":1e300,"scrollY":-40}})");
        Aestra::UIState floats;
        floats.load();
        require(floats.browserWidth == 250.0f && floats.mixerHeight == 300.0f,
                "an out-of-range saved panel size keeps its default, a valid one applies");
        require(floats.horizontalZoom == 1.0f && floats.verticalZoom == 2.5f && floats.scrollPositionX == 0.0f &&
                    floats.scrollPositionY == -40.0f,
                "out-of-range zooms/scrolls keep defaults, valid ones apply");
        std::filesystem::remove(statePath);
    }

    std::cout << "[PASS] WorkspaceStateRoundTripTest\n";
    return 0;
}
