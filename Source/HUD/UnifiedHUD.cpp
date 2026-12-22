// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UnifiedHUD.h"

#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Core/NUIAdaptiveFPS.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "AudioCommandQueue.h"
#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace AestraUI;

namespace {
constexpr float kPad = 14.0f, kRow = 17.0f, kText = 11.0f, kGraphH = 36.0f, kSection = 12.0f;
constexpr double kTextEvery = 0.25;  // seconds between changes of the written numbers
constexpr size_t kZonesShown = 8;
constexpr float kFrameBudgetMs = 1000.0f / 60.0f;

template <typename... Args> std::string format(const char* pattern, Args... args) {
    char text[160];
    std::snprintf(text, sizeof(text), pattern, args...);
    return text;
}
} // namespace

UnifiedHUD::UnifiedHUD(NUIAdaptiveFPS* adaptiveFPS) : m_adaptiveFPS(adaptiveFPS) {
    setBounds(NUIRect(0, 0, HUD_WIDTH, 0));
    setDropPassThrough(true); // own m_visible shadows isVisible(): never let the hidden HUD swallow drops
}

void UnifiedHUD::setAudioEngine(Aestra::Audio::AudioEngine* engine) {
    m_audioEngine = engine;
    Aestra::UnifiedProfiler::getInstance().setAudioEngine(engine);
}

void UnifiedHUD::setVisible(bool visible) {
    if (visible && !m_visible) { // start clean: old bars would read as a stutter that is not happening
        m_frames.fill(0.0f);
        m_callbacks.fill(0.0f);
        m_zones.clear();
        m_sinceText = kTextEvery;
    }
    m_visible = visible;
}

UnifiedHUD::Reading UnifiedHUD::read() const {
    Reading r;
    if (m_adaptiveFPS) {
        const auto stats = m_adaptiveFPS->getStats();
        r.fps = static_cast<float>(stats.actualFPS);
        r.frameMs = static_cast<float>(stats.averageFrameTime * 1000.0);
        r.targetFps = static_cast<float>(stats.currentTargetFPS);
        switch (m_adaptiveFPS->getMode()) {
        case NUIAdaptiveFPS::Mode::Auto: r.mode = stats.userActive ? "auto" : "auto, resting"; break;
        case NUIAdaptiveFPS::Mode::Locked30: r.mode = "locked"; break;
        case NUIAdaptiveFPS::Mode::Locked60: r.mode = "locked"; break;
        }
    }
    if (m_audioEngine) {
        const auto& tel = m_audioEngine->telemetry();
        const auto& queue = m_audioEngine->commandQueue();
        r.audio = true;
        r.callbackMs = static_cast<float>(tel.getLastCallbackNs()) / 1e6f;
        r.worstMs = static_cast<float>(tel.getMaxCallbackNs()) / 1e6f;
        r.bufferFrames = tel.getLastBufferFrames();
        r.sampleRate = tel.getLastSampleRate();
        if (r.sampleRate > 0) r.budgetMs = 1000.0f * static_cast<float>(r.bufferFrames) / static_cast<float>(r.sampleRate);
        r.dropouts = tel.getXruns();
        r.underruns = tel.getUnderruns();
        if (const auto blocks = tel.getBlocksProcessed()) r.resampling = 100.0f * static_cast<float>(tel.getSrcActiveBlocks()) / static_cast<float>(blocks);
        r.queuePeak = queue.maxDepth();
        r.queueSize = Aestra::Audio::AudioCommandQueue::capacity();
        r.lostCommands = queue.droppedCount();
        const uint32_t priority = tel.getThreadPriorityStatus();
        r.realtime = (priority & 0x01) != 0;
        r.memoryLocked = (priority & 0x02) != 0;
        if (const int error = tel.getLinuxRtPriorityErrno(); !r.realtime && error != 0) r.realtimeError = std::strerror(error);
    }
    r.zones = m_zones;
    std::sort(r.zones.begin(), r.zones.end(), [](const Zone& a, const Zone& b) { return a.ms > b.ms; });
    if (r.zones.size() > kZonesShown) r.zones.resize(kZonesShown);
    return r;
}

/// One frame's zones jump about too fast to read: follow them, and let a zone that stopped running fade out.
void UnifiedHUD::steadyZones() {
    constexpr float kFollow = 0.12f;
    for (auto& zone : m_zones) zone.ms *= 1.0f - kFollow;
    for (const auto& zone : Aestra::UnifiedProfiler::getInstance().getLastCompletedFrame().zones) {
        if (!zone.name) continue;
        auto known = std::find_if(m_zones.begin(), m_zones.end(), [&](const Zone& z) { return z.name == zone.name; });
        if (known == m_zones.end()) known = m_zones.insert(m_zones.end(), Zone{zone.name, 0.0f});
        known->ms += kFollow * static_cast<float>(zone.durationUs) / 1000.0f;
    }
    m_zones.erase(std::remove_if(m_zones.begin(), m_zones.end(), [](const Zone& z) { return z.ms < 0.005f; }), m_zones.end());
}

void UnifiedHUD::onUpdate(double deltaTime) {
    if (!m_visible) return;
    steadyZones();
    m_frames[m_next] = m_adaptiveFPS ? static_cast<float>(m_adaptiveFPS->getStats().averageFrameTime * 1000.0) : 0.0f;
    m_callbacks[m_next] = m_audioEngine ? static_cast<float>(m_audioEngine->telemetry().getLastCallbackNs()) / 1e6f : 0.0f;
    m_next = (m_next + 1) % kSamples;
    m_sinceText += deltaTime;
    if (m_sinceText >= kTextEvery) {
        m_sinceText = 0.0;
        m_shown = read();
    }
}

void UnifiedHUD::drawGraph(NUIRenderer& renderer, const NUIRect& box, const Graph& values, float limit,
                           const std::string& limitLabel) {
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();
    renderer.fillRoundedRect(box, 4.0f, theme.backgroundPrimary);
    if (limit <= 0.0f) return;
    const float top = limit * 2.0f, inner = box.height - 4.0f, step = (box.width - 4.0f) / static_cast<float>(kSamples);
    for (size_t i = 0; i < kSamples; ++i) {
        const float value = values[(m_next + i) % kSamples];
        if (value <= 0.0f) continue;
        const float h = std::max(1.0f, std::min(value / top, 1.0f) * inner);
        const NUIColor ink = value > top ? theme.error : value > limit ? theme.warning : theme.textMuted;
        renderer.fillRect({box.x + 2.0f + static_cast<float>(i) * step, box.bottom() - 2.0f - h, std::max(1.0f, step - 1.0f), h}, ink);
    }
    const float y = std::round(box.bottom() - 2.0f - inner * 0.5f);
    renderer.fillRect({box.x, y, box.width, 1.0f}, theme.divider);
    renderer.drawText(limitLabel, {box.x + 6.0f, y - 14.0f}, 10.0f, theme.textSecondary);
}

void UnifiedHUD::onRender(NUIRenderer& renderer) {
    if (!m_visible) return;
    AESTRA_ZONE("HUD_Render"); // its own cost, in its own list
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();
    const Reading& r = m_shown;

    std::vector<std::string> realtime;
    NUIColor realtimeInk = theme.textSecondary;
    const float inner = HUD_WIDTH - kPad * 2.0f;
    if (r.audio && !(r.realtime && r.memoryLocked)) {
        std::string text = r.realtime ? "Real-time priority is on, but memory is not locked: the system can still make it glitch."
                                      : "No real-time priority" + (r.realtimeError.empty() ? std::string() : " (" + r.realtimeError + ")") +
                                            ": audio can crackle when the computer is busy.";
        realtimeInk = r.realtime ? theme.warning : theme.error;
        realtime = HistorySheet::wrap(renderer, text, inner, kText);
    }
    const float audioRows = r.audio ? 4.0f : 0.0f;
    const float height = kPad + 24.0f + kGraphH + kSection +
                         (r.audio ? kRow + kGraphH + 6.0f + audioRows * kRow + static_cast<float>(realtime.size()) * kRow + kSection : 0.0f) +
                         kRow + static_cast<float>(std::max<size_t>(1, r.zones.size())) * kRow + kPad;

    // Top right, under the transport: the meters and the save state stay readable.
    if (const auto* parent = getParent()) {
        const auto p = parent->getBounds();
        setBounds({std::round(p.right() - HUD_WIDTH - 10.0f), std::round(p.y + 96.0f), HUD_WIDTH, height});
    } else {
        setBounds({getBounds().x, getBounds().y, HUD_WIDTH, height});
    }
    const NUIRect panel = getBounds();
    renderer.drawShadow(panel, 0.0f, 8.0f, 24.0f, NUIColor::black().withAlpha(0.35f));
    renderer.fillRoundedRect(panel, 8.0f, theme.surfaceRaised);

    const float left = panel.x + kPad, right = panel.right() - kPad;
    float y = panel.y + kPad;
    const auto rightText = [&](const std::string& text, float x, float ty, float size, const NUIColor& ink) {
        renderer.drawText(text, {std::round(x - renderer.measureText(text, size).width), ty}, size, ink);
    };
    const auto section = [&](const char* name, const std::string& value) {
        renderer.drawText(name, {left, y}, kText, theme.textPrimary);
        rightText(value, right, y, kText, theme.textSecondary);
        y += kRow;
    };
    // Two readings to a row, name left and number right, in fixed columns.
    const auto pair = [&](const char* nameA, const std::string& a, bool badA, const char* nameB, const std::string& b, bool badB) {
        const float half = (inner - 20.0f) * 0.5f;
        renderer.drawText(nameA, {left, y}, kText, theme.textMuted);
        rightText(a, left + half, y, kText, badA ? theme.error : theme.textSecondary);
        renderer.drawText(nameB, {right - half, y}, kText, theme.textMuted);
        rightText(b, right, y, kText, badB ? theme.error : theme.textSecondary);
        y += kRow;
    };

    // Frames, judged against what Aestra is aiming for right now: resting at 15 is not a stutter.
    const NUIColor fpsInk = r.fps < r.targetFps * 0.5f ? theme.error : r.fps < r.targetFps * 0.8f ? theme.warning : theme.textPrimary;
    const std::string fps = format("%.0f fps", r.fps);
    renderer.drawText(fps, {left, y - 3.0f}, 16.0f, fpsInk);
    renderer.drawText(format("%.1f ms", r.frameMs), {left + 72.0f, y + 1.0f}, kText, theme.textSecondary);
    rightText(format("aiming for %.0f (%s)", r.targetFps, r.mode.empty() ? "fixed" : r.mode.c_str()), right, y + 1.0f, kText, theme.textMuted);
    y += 24.0f;
    drawGraph(renderer, {left, y, inner, kGraphH}, m_frames, kFrameBudgetMs, "16.7 ms");
    y += kGraphH + kSection;

    if (r.audio) {
        const float load = r.budgetMs > 0.0f ? 100.0f * r.callbackMs / r.budgetMs : 0.0f;
        section("Audio engine", format("%.0f%% of its time", load));
        drawGraph(renderer, {left, y, inner, kGraphH}, m_callbacks, r.budgetMs * 0.5f, "50%");
        y += kGraphH + 6.0f;
        pair("Block", format("%.2f ms", r.callbackMs), false, "Worst", format("%.2f ms", r.worstMs), r.budgetMs > 0.0f && r.worstMs > r.budgetMs);
        pair("Dropouts", std::to_string(r.dropouts), r.dropouts > 0, "Late blocks", std::to_string(r.underruns), r.underruns > 0);
        pair("Buffer", std::to_string(r.bufferFrames), false, "Rate", std::to_string(r.sampleRate) + " Hz", false);
        pair("Queue", std::to_string(r.queuePeak) + "/" + std::to_string(r.queueSize), r.lostCommands > 0, "Resampling", format("%.0f%%", r.resampling), false);
        for (const auto& line : realtime) {
            renderer.drawText(line, {left, y}, kText, realtimeInk);
            y += kRow;
        }
        y += kSection;
    }

    section("Where a frame goes", "ms");
    if (r.zones.empty()) renderer.drawText("Measuring", {left, y}, kText, theme.textMuted);
    const float barX = left + 168.0f, barW = 84.0f;
    for (const auto& zone : r.zones) {
        std::string name = zone.name;
        std::replace(name.begin(), name.end(), '_', ' ');
        if (renderer.measureText(name, kText).width > 160.0f) {
            while (!name.empty() && renderer.measureText(name + "...", kText).width > 160.0f) HistorySheet::dropLastCharacter(name);
            name += "...";
        }
        renderer.drawText(name, {left, y}, kText, theme.textSecondary);
        // The bar is the zone's share of a 60 fps frame. Zones sit inside each other, so shares of a total would lie.
        const float share = std::min(1.0f, zone.ms / kFrameBudgetMs);
        renderer.fillRoundedRect({barX, y + 5.0f, barW, 5.0f}, 2.5f, theme.backgroundPrimary);
        if (share > 0.0f) renderer.fillRoundedRect({barX, y + 5.0f, std::max(2.0f, barW * share), 5.0f}, 2.5f,
                                                   share > 0.5f ? theme.error : share > 0.25f ? theme.warning : theme.textMuted);
        rightText(format("%.2f", zone.ms), right, y, kText, theme.textPrimary);
        y += kRow;
    }
}
