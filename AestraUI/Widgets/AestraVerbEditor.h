// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraPanelWindow.h"
#include "EmberControls.h"
#include "NUITypes.h"
#include "PluginHost.h"
#include "VerbPicture.h"

#include <memory>

namespace AestraUI {

/**
 * @brief The Verb in the Ember look, laid out as the FD-73 mock's Verb tab.
 *
 *   [Mode ▾]                                             [■ FREEZE]
 *   ┌ the room: each sound walks away and fades (VerbPicture) ┐
 *   SPACE  Decay(L) Size Predelay Width   TONE  Damping Diffusion Low Cut High Cut
 *   MOTION Mod Rate Mod Depth  EARLY Attack Shape   TIMING AND CHARACTER  Pre Sync ▾ / Mod Char
 *   Mix ───────────────────────────────────────────────
 *
 * Presets live in the shared preset bar (FD-72); the old library column, its category tabs, SAVE, A/B and the mix
 * lock are gone (the lock is "Keep My Mix While Browsing" in the ··· menu, for every plugin).
 */
class AestraVerbEditor : public AestraPanelWindow {
public:
    explicit AestraVerbEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);
    void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) override;
    void drawOverlay(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onUpdate(double deltaTime) override;
    void onResize(int width, int height) override;
    using AestraPanelWindow::onResize;
    void onResize() { layoutControls(); }

    /// The room's numbers, for tests: what the well draws from the plugin's own values.
    struct DecayView {
        float t60Seconds = 0.0f;  ///< the mid-band T60 the Decay knob reports
        float predelayMs = 0.0f;  ///< Predelay, or the Pre Sync time at the tempo, capped at 500 ms
        bool frozen = false;
    };
    DecayView decayView() const;

private:
    void layoutControls();
    void drawRoom(NUIRenderer& renderer, bool bypassed);

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    VerbPicture m_picture;
    EditorKit::EmberKnobBoard m_space;  ///< Space + Tone row
    EditorKit::EmberKnobBoard m_motion; ///< Motion + Early row
    EditorKit::EmberDropdown m_mode;
    EditorKit::EmberDropdown m_preSync;
    EditorKit::EmberSegments m_modChar;
    EditorKit::EmberSliderControl m_mix;
    std::vector<uint32_t> knobsInHand() const override {
        return m_mix.dragging ? std::vector<uint32_t>{m_mix.param} : AestraPanelWindow::knobsInHand();
    }
    NUIRect m_freeze;
    NUIRect m_well;
    NUIRect m_timingHeader;
    double m_repaintTimer = 0.0;
    static constexpr float kPictureH = 248.0f;

    static constexpr float kWinW = 760.0f;
    static constexpr float kContentH = 576.0f;
    static constexpr float kWinH = kContentH + 2.0f * AestraPanelWindow::TITLE_BAR_H; // two-row header
};

} // namespace AestraUI
