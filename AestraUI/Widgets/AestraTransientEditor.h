// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraPanelWindow.h"
#include "EmberControls.h"
#include "NUITypes.h"
#include "PluginHost.h"
#include "PluginPicture.h"

#include <array>
#include <memory>
#include <string>

namespace AestraUI {

/// Aestra Transient editor — dedicated UI for com.Aestrastudios.transient.
///
/// Attack and Sustain are bipolar (centre = neutral), so they draw as bidirectional arcs; Output is bipolar
/// too. The well holds the last hit, large and measured, as it came in and as it left.
class AestraTransientEditor : public AestraPanelWindow {
public:
    explicit AestraTransientEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);

    void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onResize(int width, int height) override;
    using AestraPanelWindow::onResize;
    void onResize() { layoutControls(); }
    void setPlatformBridge(NUIPlatformBridge* bridge) override;

protected:
    void collectHints(std::vector<Hint>& hints) const override;

private:
    // Param IDs the editor binds against the plugin instance.
    static constexpr uint32_t kAttack = 0;
    static constexpr uint32_t kSustain = 1;
    static constexpr uint32_t kOutput = 2;
    static constexpr uint32_t kMix = 3;
    static constexpr uint32_t kBypass = 4;

    static constexpr float kWinW = 600.0f;
    static constexpr float kContentH = 370.0f;
    static constexpr float kWinH = kContentH + 2.0f * AestraPanelWindow::TITLE_BAR_H; // two-row header

    void layoutControls();
    void drawPicture(NUIRenderer& renderer, bool bypassed);
    void drawMeters(NUIRenderer& renderer, bool bypassed);

    void followHit(); ///< takes the columns that arrived since the last frame into the held hit

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    static constexpr size_t kHeld = 420; ///< columns of a millisecond
    EditorKit::PictureHistory m_history;
    EditorKit::HitFinder m_finder;
    std::array<float, kHeld> m_heldIn{}, m_heldOut{};
    uint64_t m_gaps = 0;     ///< the history's, when last looked at
    size_t m_heldAt = kHeld; ///< next column of the hit being drawn; kHeld when it is complete
    uint64_t m_seen = 0;     ///< columns of the history already taken
    float m_followIn = 0.0f, m_followOut = 0.0f;
    float m_scale = 1.0f; ///< loudest level of the held hit
    float m_hitDb = 0.0f, m_tailDb = 0.0f; ///< measured change of the last whole hit
    EditorKit::EmberKnobBoard m_board;

    NUIRect m_well;
    NUIRect m_meterRects[2]; // In, Out
    float m_inputDisplay = 0.0f;
    float m_outputDisplay = 0.0f;
    double m_meterTimer = 0.0;
};

} // namespace AestraUI
