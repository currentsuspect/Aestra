// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"
#include <functional>

namespace AestraUI {

/**
 * @brief Stereo level meter widget for the mixer UI.
 *
 * Displays two vertical bars (L/R) with green/yellow/red zones,
 * peak hold indicators, and clip latch indicators.
 *
 * Accepts dB values (already smoothed by MixerViewModel).
 * Uses quasi-logarithmic scale for better visual feedback.
 *
 * Requirements: 9.1, 9.2, 9.3, 9.4, 9.5, 15.3
 */
class UIMixerMeter : public NUIComponent {
public:
    UIMixerMeter();

    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override { cacheThemeColors(); NUIComponent::onThemeChanged(theme); }
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onMouseLeave() override;

    /**
     * @brief Set meter levels (in dB, already smoothed by ViewModel).
     * @param dbL Left channel level in dB
     * @param dbR Right channel level in dB
     */
    void setLevels(float dbL, float dbR);
    
    /**
     * @brief Set RMS meter levels (in dB).
     * @param dbL Left channel RMS in dB
     * @param dbR Right channel RMS in dB
     */
    void setRmsLevels(float dbL, float dbR);

    /**
     * @brief Set fast peak overlay (in dB).
     *
     * Drawn as a thin marker on top of the energy body to match perceived punch.
     */
    void setPeakOverlay(float peakDbL, float peakDbR);

    /**
     * @brief Set peak hold levels (in dB).
     * @param holdL Left channel peak hold in dB
     * @param holdR Right channel peak hold in dB
     */
    void setPeakHold(float holdL, float holdR);

    /**
     * @brief Set clip latch state.
     * @param clipL Left channel clip latch
     * @param clipR Right channel clip latch
     */
    void setClipLatch(bool clipL, bool clipR);

    /// Render meters in a muted/monochrome style (levels still update).
    /// The track's colour, for the zone below amber. Only the new look draws it (NUISkin.h).
    void setTint(const NUIColor& tint) { m_tint = tint; m_tinted = true; repaint(); }
    void setDimmed(bool dimmed);

    /**
     * @brief Set phase correlation value (-1.0 to 1.0).
     */
    void setCorrelation(float correlation);

    /**
     * @brief Show/Hide correlation meter.
     */
    void setShowCorrelation(bool show);

    /**
     * @brief Set integrated LUFS value (dB).
     *
     * @param lufs Integrated LUFS value (e.g., -14.0)
     */
    void setIntegratedLufs(float lufs);

    /**
     * @brief Master mode: label the bars L/R and suppress the in-meter numbers.
     *
     * The master strip renders an explicitly labelled Peak/LUFS/Gain block
     * instead — at 36 px the stacked readouts here clipped their own text
     * (notably the minus sign on a negative LUFS value, which inverts the
     * meaning of the number).
     */
    void setMasterMode(bool master);

    /// Highest peak currently shown, in dBFS (peak-hold when one is latched).
    float getDisplayPeakDb() const;

    /// Below this the channel is idle and its level readout steps back (hover or a clip still bring it up).
    static constexpr float kReadoutActivityDb = -70.0f;
    /// A track strip's level readout shows while the channel is doing work, so a playing level reads without a
    /// hover. @p displayPeakDb is getDisplayPeakDb(): the held peak holds 1.5 s and then falls, so the number stays
    /// up between hits and leaves a few seconds after the signal stops, instead of flickering on every gap.
    static bool showsLevelReadout(bool hovered, bool clipped, float displayPeakDb)
    {
        return hovered || clipped || displayPeakDb > kReadoutActivityDb;
    }

    /// Where the bars start below the meter's top: the readout band (track strips) plus the clip lamp's band.
    /// The channel fader lines its track up with this, so level and gain read against each other.
    /// The correlation meter as dotted LEDs (CorrelationLeds.h) in @p well: a sunk well, a zero marker, and the
    /// segments between zero and @p correlation (-1..+1) lit. The master's readout card draws the same.
    static void renderCorrelation(NUIRenderer& renderer, const NUIRect& well, float correlation, bool dimmed = false);

    float barsTopOffset() const { return (m_masterMode ? 0.0f : READOUT_BAND) + LAMP_BAND; }

    /// True when either channel has a latched clip.
    bool isClipped() const { return m_clipL || m_clipR; }

    /// Callback when clip indicator is clicked (to clear clip latch)
    std::function<void()> onClipCleared;

private:
    // Current meter state (in dB)
    float m_peakL{-90.0f};
    float m_peakR{-90.0f};
    float m_rmsL{-90.0f};
    float m_rmsR{-90.0f};
    float m_peakOverlayL{-90.0f};
    float m_peakOverlayR{-90.0f};
    float m_peakHoldL{-90.0f};
    float m_peakHoldR{-90.0f};
    float m_correlation{0.0f}; // -1 (180 out), 0 (90 deg), 1 (in phase)
    float m_integratedLufs{-144.0f}; // LUFS
    bool m_clipL{false};
    bool m_clipR{false};
    bool m_dimmed{false};
    bool m_showCorrelation{false};
    bool m_masterMode{false};

    // Cached theme colors (avoid per-frame lookups)
    NUIColor m_tint;
    bool m_tinted = false;
    NUIColor m_colorGreen;
    NUIColor m_colorYellow;
    NUIColor m_colorRed;
    NUIColor m_colorGreenDim;
    NUIColor m_colorYellowDim;
    NUIColor m_colorRedDim;
    NUIColor m_colorBackground;
    NUIColor m_colorRailEdge;   // faint resting outline so the rail reads at silence
    NUIColor m_colorPeakHold;
    NUIColor m_colorPeakOverlay;
    NUIColor m_colorPeakOverlayDim;
    NUIColor m_colorClipOff;

    // Layout constants
    static constexpr float METER_GAP = 2.0f;      // Gap between L and R bars
    static constexpr float CLIP_LAMP = 8.0f;     // the clip lamp's diameter (Design Spec, Mixer)
    static constexpr float LAMP_BAND = 12.0f;    // the band above the bars that holds it
    static constexpr float READOUT_BAND = 24.0f; // a track strip's level readout, above the lamp
    static constexpr float PEAK_OVERLAY_HEIGHT = 2.0f; // Height of fast peak overlay marker
    static constexpr float PEAK_HOLD_HEIGHT = 1.0f; // Height of peak hold line

    // Colour zones are height fractions (MeterZones.h), not dB thresholds.
    static constexpr float DB_MIN = -80.0f; // MixerScale::kFloorDb: at or below it the meter reads silence
    static constexpr float DB_MAX = 6.0f;

    /**
     * @brief Convert dB to normalized value (0.0 to 1.0) for rendering.
     *
     * The mixer's shared scale (MixerScale.h); at or below DB_MIN the bar is empty.
     */
    float dbToNormalized(float db) const;

    /**
     * @brief Render a single meter bar.
     * @param renderer The renderer
     * @param bounds The bounds for this bar
     * @param levelDb Current level in dB
     * @param peakHoldDb Peak hold level in dB
     * @param clip Whether clip latch is active
     */
    void renderMeterBar(NUIRenderer& renderer, const NUIRect& bounds,
                        float peakDb, float rmsDb, float peakOverlayDb, float peakHoldDb, bool clip);

    /**
     * @brief Get the color for a given dB level.
     */
    NUIColor getColorForLevel(float db) const;

    /**
     * @brief Cache theme colors from the theme manager.
     */
    void cacheThemeColors();

    // Cached formatted strings to avoid snprintf + heap alloc in render path
    float m_cachedDbPeak{-200.0f};
    float m_cachedLufs{-200.0f};
    std::string m_cachedDbStr;
    std::string m_cachedLufsStr;
};

} // namespace AestraUI
