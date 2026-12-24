// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraPanelWindow.h"
#include "EmberControls.h"
#include "NUITypes.h"
#include "PluginHost.h"
#include "PluginPicture.h"

#include <cstdint>
#include <memory>
#include <vector>
#include <string>

namespace AestraUI {

class AestraDelayEditor : public AestraPanelWindow {
public:
    explicit AestraDelayEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);
    void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) override;
    void drawOverlay(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onResize(int width, int height) override;
    void onUpdate(double deltaTime) override;
    using AestraPanelWindow::onResize;
    void onResize() { layoutControls(); }
    void setPlatformBridge(NUIPlatformBridge* bridge) override;

private:
    void layoutControls();
    void drawPicture(NUIRenderer& renderer, bool bypassed);
    float effectiveMs() const;

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    struct Hit {
        uint64_t column; ///< of the history
        float level;
    };
    EditorKit::PictureHistory m_history;
    EditorKit::HitFinder m_finder;
    std::vector<Hit> m_hits;
    uint64_t m_seen = 0;
    float m_scale = 0.1f; ///< loudest recent sound: the picture is drawn against it
    EditorKit::EmberKnobBoard m_board;
    EditorKit::EmberSegments m_sync;
    EditorKit::EmberSegments m_stereoMode;
    EditorKit::EmberDropdown m_division;
    EditorKit::EmberSliderControl m_mix;
    std::vector<uint32_t> knobsInHand() const override {
        return m_mix.dragging ? std::vector<uint32_t>{m_mix.param} : AestraPanelWindow::knobsInHand();
    }

    NUIRect m_well;
    double m_repaintTimer = 0.0;

    static constexpr float kWinW = 680.0f;
    static constexpr float kContentH = 426.0f;
    static constexpr float kWinH = kContentH + 2.0f * AestraPanelWindow::TITLE_BAR_H; // two-row header
};

} // namespace AestraUI
