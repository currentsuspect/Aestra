// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Minimap ghost lanes: a collapsed track's take lanes still hold clips and still sound, but the
// timeline shows no row for them. The minimap used to paint them exactly like a lane you can see,
// which advertised material the arrangement hid. They must stay on the map (the map describes the
// project, not the viewport) and read as unmistakably different at 2-3 px: dashed, half height,
// desaturated. This pins the paint contract, not just the flag plumbing.

#include "../../Source/Components/TimelineMinimapRenderer.h"
#include "../../Source/Components/TimelineMinimapModel.h"
#include "../../Source/Components/TimelineSummaryCache.h"
#include "../../AestraUI/Graphics/NUIRenderer.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        ++g_failures;
    }
}

void expectNear(float actual, float wanted, float eps, const std::string& message) {
    if (std::fabs(actual - wanted) > eps) {
        std::cerr << "[FAIL] " << message << " (got " << actual << ", wanted " << wanted << ")\n";
        ++g_failures;
    }
}

struct PaintCall {
    std::string kind;
    NUIRect rect{};
    NUIColor color{};
};

class RecordingRenderer : public NUIRenderer {
public:
    std::vector<PaintCall> calls;

    bool initialize(int, int) override { return true; }
    void shutdown() override {}
    void resize(int, int) override {}
    void beginFrame() override {}
    void endFrame() override {}
    void clear(const NUIColor&) override {}
    void pushTransform(float, float, float = 1.0f) override {}
    void popTransform() override {}
    void setClipRect(const NUIRect&) override {}
    void clearClipRect() override {}
    void setOpacity(float) override {}
    void fillRect(const NUIRect& rect, const NUIColor& color) override { calls.push_back({"fillRect", rect, color}); }
    void fillRoundedRect(const NUIRect& rect, float, const NUIColor& color) override {
        calls.push_back({"fillRoundedRect", rect, color});
    }
    void strokeRect(const NUIRect&, float, const NUIColor&) override {}
    void strokeRoundedRect(const NUIRect&, float, float, const NUIColor&) override {}
    void fillCircle(const NUIPoint&, float, const NUIColor&) override {}
    void strokeCircle(const NUIPoint&, float, float, const NUIColor&) override {}
    void drawLine(const NUIPoint&, const NUIPoint&, float, const NUIColor&) override {}
    void drawPolyline(const NUIPoint*, int, float, const NUIColor&) override {}
    void fillWaveform(const NUIPoint*, const NUIPoint*, int, const NUIColor&) override {}
    void fillWaveformGradient(const NUIPoint*, const NUIPoint*, int, const NUIColor&, const NUIColor&) override {}
    void fillRectGradient(const NUIRect&, const NUIColor&, const NUIColor&, bool = true) override {}
    void fillCircleGradient(const NUIPoint&, float, const NUIColor&, const NUIColor&) override {}
    void drawGlow(const NUIRect&, float, float, const NUIColor&) override {}
    void drawShadow(const NUIRect&, float, float, float, const NUIColor&) override {}
    void drawText(const std::string&, const NUIPoint&, float, const NUIColor&) override {}
    void drawTextCentered(const std::string&, const NUIRect&, float, const NUIColor&) override {}
    NUISize measureText(const std::string& text, float fontSize) override {
        return {static_cast<float>(text.size()) * fontSize * 0.6f, fontSize};
    }
    void drawTexture(uint32_t, const NUIRect&, const NUIRect&) override {}
    void drawTexture(const NUIRect&, const unsigned char*, int, int) override {}
    uint32_t loadTexture(const std::string&) override { return 0; }
    uint32_t createTexture(const uint8_t*, int, int) override { return 0; }
    void deleteTexture(uint32_t) override {}
    void beginBatch() override {}
    void endBatch() override {}
    void flush() override {}
    void setCachingEnabled(bool) override {}
    NUIRenderCache* getRenderCache() override { return nullptr; }
    void invalidateCache(uint64_t) override {}
    bool renderCachedOrUpdate(uint64_t, const NUIRect&, const std::function<void()>&) override { return false; }
    int getWidth() const override { return 1366; }
    int getHeight() const override { return 768; }
    const char* getBackendName() const override { return "record"; }
};

// 64 buckets wide over 64 px so one pixel column is exactly one bucket: dash parity is predictable.
constexpr int kBuckets = 64;
constexpr float kMapWidth = 64.0f;
constexpr float kMapHeight = 30.0f;

TimelineSummary makeSummary() {
    TimelineSummary s;
    s.domainStartBeat = 0.0;
    s.domainEndBeat = static_cast<double>(kBuckets);
    s.bucketCount = static_cast<uint32_t>(kBuckets);
    s.buckets.resize(kBuckets);
    for (auto& b : s.buckets) {
        b.audioCount = 1;     // a band behind the lane lines, as a real summary has
        b.trackCounts[0] = 1; // lane 0: the visible row
        b.trackCounts[1] = 1; // lane 1: the lane under test
    }
    s.maxAudio = 1;
    s.maxMidi = 1;
    s.maxAutomation = 1;
    s.maxEnergySum = 1.0f;
    s.maxPeakSum = 1.0f;
    s.version = 1;
    return s;
}

TimelineMinimapRenderColors makeColors() {
    TimelineMinimapRenderColors c;
    c.glassFill = NUIColor(0.1f, 0.1f, 0.1f, 1.0f);
    c.glassBorder = NUIColor(0.2f, 0.2f, 0.2f, 1.0f);
    c.audioTint = NUIColor(0.5f, 0.5f, 0.5f, 1.0f);
    c.midiTint = NUIColor(0.5f, 0.5f, 0.5f, 1.0f);
    c.automationTint = NUIColor(0.5f, 0.5f, 0.5f, 1.0f);
    c.densityTint = NUIColor(0.4f, 0.4f, 0.4f, 1.0f);
    c.viewOutline = NUIColor(1.0f, 1.0f, 1.0f, 0.5f);
    c.viewHandle = NUIColor(1.0f, 1.0f, 1.0f, 0.8f);
    c.selectionFill = NUIColor(1.0f, 1.0f, 1.0f, 0.1f);
    c.loopFill = NUIColor(1.0f, 1.0f, 1.0f, 0.1f);
    c.playheadBright = NUIColor(1.0f, 1.0f, 1.0f, 1.0f);
    c.text = NUIColor(1.0f, 1.0f, 1.0f, 1.0f);
    return c;
}

struct Run {
    TimelineSummary summary;
    TimelineSummarySnapshot snapshot;
    TimelineMinimapModel model;
    NUIColor laneColors[2];
    uint8_t laneFlags[2]{0, 0};
    RecordingRenderer renderer;
};

// Lane ink, one entry per pixel column it covers (a solid lane is painted as one rectangle per run), at most a full
// lane height tall. Filters out the glass shell, the density band (full map height) and the viewport overlays.
std::vector<PaintCall> laneTicks(const RecordingRenderer& r) {
    std::vector<PaintCall> out;
    for (const auto& c : r.calls) {
        if (c.kind != "fillRect") continue;
        if (c.rect.height > 3.5f) continue;
        for (int column = 0; column < static_cast<int>(std::lround(c.rect.width)); ++column) {
            PaintCall tick = c;
            tick.rect.x += static_cast<float>(column);
            tick.rect.width = 1.0f;
            out.push_back(tick);
        }
    }
    return out;
}

std::vector<PaintCall> ticksAt(const std::vector<PaintCall>& ticks, float y, float eps = 0.01f) {
    std::vector<PaintCall> out;
    for (const auto& c : ticks) {
        if (std::fabs(c.rect.y - y) <= eps) out.push_back(c);
    }
    return out;
}

Run makeRun(bool publishFlags, uint8_t lane1Flags) {
    Run run;
    run.summary = makeSummary();
    run.snapshot.summary = &run.summary;
    run.snapshot.version = run.summary.version;
    run.laneColors[0] = NUIColor(0.22f, 0.52f, 0.95f, 1.0f); // visible lane: blue
    run.laneColors[1] = NUIColor(0.95f, 0.22f, 0.22f, 1.0f); // ghost lane: red (chroma makes desat visible)
    run.laneFlags[0] = 0;
    run.laneFlags[1] = lane1Flags;

    run.model.summary = &run.snapshot;
    run.model.view = {0.0, static_cast<double>(kBuckets)};
    run.model.beatsPerBar = 4;
    run.model.showSelection = false;
    run.model.showLoop = false;
    run.model.showMarkers = false;
    run.model.showDiagnostics = false;
    run.model.showPlayhead = false;
    run.model.laneColors = run.laneColors;
    run.model.laneColorCount = 2;
    run.model.laneColorsHash = 0xC0105ull;
    if (publishFlags) {
        run.model.laneFlags = run.laneFlags;
        run.model.laneFlagCount = 2;
        run.model.laneFlagsHash = 0xF1A65ull;
    }

    TimelineMinimapLayout layout;
    layout.bounds = NUIRect(0.0f, 0.0f, kMapWidth, kMapHeight);
    layout.mapRect = NUIRect(0.0f, 0.0f, kMapWidth, kMapHeight);

    const TimelineMinimapRenderColors colors = makeColors();
    TimelineMinimapRenderer().render(run.renderer, layout, run.model, colors);
    return run;
}

float chroma(const NUIColor& c) {
    const float hi = std::max(c.r, std::max(c.g, c.b));
    const float lo = std::min(c.r, std::min(c.g, c.b));
    return hi - lo;
}

void testGhostLaneIsDashedHalfHeightAndDesaturated() {
    const Run run = makeRun(/*publishFlags=*/true, TimelineMinimapModel::kLaneHidden);
    const auto ticks = laneTicks(run.renderer);

    // Two lanes share the map: 0 is visible (top row), 1 is the ghost (next row). 30 px tall map,
    // 2 px kept clear at the top and bottom for the view frame, 2 rows -> rowH 13, lane height 3, row 0 at y = 2, row 1 at y = 15.
    const auto visible = ticksAt(ticks, 2.0f);
    const auto ghost = ticksAt(ticks, 15.0f) ;         // full-height ticks would sit here
    const auto ghostCentred = ticksAt(ticks, 15.5f);   // half-height ticks centre here

    expect(!visible.empty(), "the visible lane still paints");
    expect(ghost.empty(), "the ghost lane never paints at full-row height (it is half height, centred)");
    expect(!ghostCentred.empty(), "the ghost lane is still on the map (it sounds, so it must be represented)");

    // The visible lane keeps its old contract: solid, full height, unobstructed alpha.
    expect(visible.size() == static_cast<size_t>(kBuckets),
           "the visible lane is solid on every column (got " + std::to_string(visible.size()) + ")");
    for (const auto& c : visible) {
        expectNear(c.rect.height, 3.0f, 1e-4f, "the visible lane keeps the full lane height");
        expectNear(c.color.a, 0.9f, 1e-3f, "the visible lane keeps its unghosted alpha");
    }

    // The ghost lane paints every other column, half height, centred in its row, dimmer and greyer.
    expect(ghostCentred.size() == static_cast<size_t>(kBuckets / 2),
           "the ghost lane is dashed (half the columns, got " + std::to_string(ghostCentred.size()) + ")");
    for (const auto& c : ghostCentred) {
        expectNear(c.rect.height, 2.0f, 1e-4f, "the ghost lane's tick is half the lane height (rounded, min 1 px)");
        expectNear(c.rect.y + c.rect.height * 0.5f, 15.0f + 1.5f, 1e-3f,
                   "the ghost tick is vertically centred in its row");
    }

    // Dash pattern, not just fewer ticks: the painted columns alternate.
    for (size_t i = 0; i < ghostCentred.size(); ++i) {
        expectNear(ghostCentred[i].rect.x, static_cast<float>(i * 2), 1e-3f,
                   "the ghost dashes alternate column by column, so the gap survives at minimap scale");
    }

    const float visibleAlpha = visible.front().color.a;
    const float ghostAlpha = ghostCentred.front().color.a;
    expect(ghostAlpha < visibleAlpha * 0.5f, "ghost ink is clearly dimmer than a visible lane's");
    expect(chroma(ghostCentred.front().color) < chroma(visible.front().color) * 0.6f,
           "ghost ink is desaturated (it reads as an echo, not a second lane)");
}

void testNoFlagsKeepsEveryLaneSolid() {
    // The old model shape (no per-lane hints published): nothing may be ghosted by accident.
    const Run run = makeRun(/*publishFlags=*/false, 0);
    const auto ticks = laneTicks(run.renderer);
    const auto second = ticksAt(ticks, 15.0f);
    expect(second.size() == static_cast<size_t>(kBuckets),
           "without lane hints every lane paints solid (got " + std::to_string(second.size()) + ")");
    for (const auto& c : second) {
        expectNear(c.rect.height, 3.0f, 1e-4f, "without lane hints the lane keeps its full height");
        expectNear(c.color.a, 0.9f, 1e-3f, "without lane hints the lane keeps its normal alpha");
    }
}

void testUnhiddenLaneWithFlagsIsSolid() {
    // Flags published, lane 1 explicitly visible: the decision is per lane, not "any flags present
    // means ghost the whole map".
    const Run run = makeRun(/*publishFlags=*/true, 0);
    const auto ticks = laneTicks(run.renderer);
    const auto second = ticksAt(ticks, 15.0f);
    expect(second.size() == static_cast<size_t>(kBuckets),
           "a lane with no hidden bit still paints solid (got " + std::to_string(second.size()) + ")");
    for (const auto& c : second) {
        expectNear(c.rect.height, 3.0f, 1e-4f, "a lane with no hidden bit keeps its full height");
    }
}

// A solid lane costs one rectangle, not one per column; and lanes in a crowded map sit on whole pixels with a gap,
// so four takes read as four lines and not as one bar.
void testCrowdedLanesStayApartAndCheap() {
    TimelineSummary summary = makeSummary();
    for (auto& b : summary.buckets)
        for (int lane = 0; lane < 5; ++lane) b.trackCounts[lane] = 1;
    TimelineSummarySnapshot snapshot;
    snapshot.summary = &summary;
    snapshot.version = summary.version;
    TimelineMinimapModel model;
    model.summary = &snapshot;
    model.showSelection = model.showLoop = model.showMarkers = model.showDiagnostics = model.showPlayhead = false;
    TimelineMinimapLayout layout;
    layout.bounds = layout.mapRect = NUIRect(0.0f, 0.0f, kMapWidth, 22.0f); // five lanes in 18 px: 3.6 px each
    RecordingRenderer renderer;
    TimelineMinimapRenderer().render(renderer, layout, model, makeColors());

    std::vector<NUIRect> lanes;
    for (const auto& c : renderer.calls)
        if (c.kind == "fillRect" && c.rect.height <= 3.5f) lanes.push_back(c.rect);
    expect(lanes.size() == 5, "one rectangle per solid lane (got " + std::to_string(lanes.size()) + ")");
    std::sort(lanes.begin(), lanes.end(), [](const NUIRect& a, const NUIRect& b) { return a.y < b.y; });
    for (size_t i = 0; i < lanes.size(); ++i) {
        expectNear(lanes[i].y, std::round(lanes[i].y), 1e-4f, "a lane starts on a whole pixel");
        expectNear(lanes[i].height, std::round(lanes[i].height), 1e-4f, "a lane is whole pixels tall");
        if (i > 0) expect(lanes[i].y - lanes[i - 1].bottom() >= 1.0f, "neighbouring lanes keep a gap");
    }
}

} // namespace

int main() {
    testCrowdedLanesStayApartAndCheap();
    testGhostLaneIsDashedHalfHeightAndDesaturated();
    testNoFlagsKeepsEveryLaneSolid();
    testUnhiddenLaneWithFlagsIsSolid();

    if (g_failures == 0) {
        std::cout << "[PASS] TimelineMinimapGhostTest\n";
        return 0;
    }
    std::cerr << g_failures << " failure(s)\n";
    return 1;
}
