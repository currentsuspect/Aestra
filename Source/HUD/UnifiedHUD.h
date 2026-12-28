// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"
#include "../AestraUI/Core/NUITypes.h"

#include <array>
#include <string>
#include <vector>

namespace AestraUI {
class NUIAdaptiveFPS;
class NUIRenderer;
}
namespace Aestra::Audio {
class AudioEngine;
}

/**
 * @brief The debug panel (F12, or View > Performance stats): frames, the audio engine, and where the frame time goes.
 *
 * A debug panel on purpose: dense, exact, always the same places. Every number is measured; what nothing measures is
 * not shown. Values are steadied and change a few times a second, so they can be read; the graphs show every frame.
 */
class UnifiedHUD : public AestraUI::NUIComponent {
public:
    static constexpr float HUD_WIDTH = 340.0f;

    /// What the panel says, gathered apart from drawing it.
    struct Zone {
        std::string name;
        float ms = 0.0f;
    };
    struct Reading {
        float fps = 0.0f, frameMs = 0.0f, targetFps = 60.0f;
        std::string mode;
        bool audio = false;
        float callbackMs = 0.0f, worstMs = 0.0f, budgetMs = 0.0f;
        unsigned long long dropouts = 0, underruns = 0, lostCommands = 0;
        unsigned int bufferFrames = 0, sampleRate = 0, queuePeak = 0, queueSize = 0;
        float resampling = 0.0f; ///< percent of blocks
        bool realtime = false, memoryLocked = false;
        std::string realtimeError;
        std::vector<Zone> zones; ///< slowest first
    };

    explicit UnifiedHUD(AestraUI::NUIAdaptiveFPS* adaptiveFPS);

    void setAudioEngine(Aestra::Audio::AudioEngine* engine);
    void toggle() { setVisible(!m_visible); }
    void setVisible(bool visible);
    bool isVisible() const { return m_visible; }
    void show(const Reading& reading) { m_shown = reading; } ///< for tests

    void onUpdate(double deltaTime) override;
    void onRender(AestraUI::NUIRenderer& renderer) override;

private:
    static constexpr size_t kSamples = 100;
    using Graph = std::array<float, kSamples>;

    Reading read() const;
    void steadyZones();
    void drawGraph(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& box, const Graph& values, float limit,
                   const std::string& limitLabel);

    AestraUI::NUIAdaptiveFPS* m_adaptiveFPS;
    Aestra::Audio::AudioEngine* m_audioEngine = nullptr;
    bool m_visible = false;
    Reading m_shown;
    Graph m_frames{};
    Graph m_callbacks{};
    size_t m_next = 0;
    double m_sinceText = 1.0;
    std::vector<Zone> m_zones; ///< steadied, by name
};
