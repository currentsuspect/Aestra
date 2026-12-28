// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraPanelWindow.h"
#include "EmberControls.h"
#include "NUITypes.h"
#include "PluginHost.h"
#include "PluginPicture.h"

#include <memory>
#include <vector>
#include <string>

namespace AestraUI {

class AestraLFOEditor : public AestraPanelWindow {
public:
    explicit AestraLFOEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);
    void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) override;
    void drawOverlay(NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onResize(int width, int height) override;
    using AestraPanelWindow::onResize;
    void onResize() { layoutControls(); }
    void setPlatformBridge(NUIPlatformBridge* bridge) override;

protected:
    void collectHints(std::vector<Hint>& hints) const override;

private:
    void layoutControls();
    void drawPicture(NUIRenderer& renderer, bool bypassed);

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    EditorKit::PictureHistory m_history;
    std::vector<float> m_levels; ///< the LFO's own level for each column of the history, newest last
    uint64_t m_seen = 0;
    float m_scale = 0.1f; ///< loudest recent input: the sound is drawn against it
    EditorKit::EmberKnobBoard m_board;
    EditorKit::EmberSegments m_target;
    EditorKit::EmberSegments m_sync;
    EditorKit::EmberSegments m_wave;
    EditorKit::EmberDropdown m_division;

    NUIRect m_well;
    float m_level = 0.0f; // 0..1, the LFO's current position
    double m_meterTimer = 0.0;

    static constexpr float kWinW = 560.0f;
    static constexpr float kContentH = 378.0f;
    static constexpr float kWinH = kContentH + 2.0f * AestraPanelWindow::TITLE_BAR_H; // two-row header
};

} // namespace AestraUI
