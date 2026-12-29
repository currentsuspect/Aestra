// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraPanelWindow.h"
#include "EmberControls.h"
#include "NUITypes.h"
#include "PluginHost.h"
#include "PluginPicture.h"

#include <memory>
#include <vector>

namespace AestraUI {

/// Aestra De-Esser editor — dedicated UI for com.Aestrastudios.deesser.
///
/// Two pictures: which sounds were caught over the last seconds (Sensitivity), and where on the spectrum they
/// were turned down (Frequency, which can be dragged there).
class AestraDeEsserEditor : public AestraPanelWindow {
public:
    explicit AestraDeEsserEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);

    void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    using AestraPanelWindow::onResize;
    void onResize(int width, int height) override;

protected:
    void collectHints(std::vector<Hint>& hints) const override;

private:
    void layoutControls();
    void drawVoice(NUIRenderer& renderer, bool bypassed);
    void drawSpectrum(NUIRenderer& renderer, bool bypassed, bool listening);

    std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    EditorKit::PictureHistory m_history;
    EditorKit::PictureSides m_sides;
    EditorKit::PictureHandle m_handle; ///< on the spectrum: left and right sets Frequency
    EditorKit::EmberKnobBoard m_board;
    EditorKit::EmberSegments m_listen;

    std::vector<bool> m_takenAway; ///< for each column of m_history: what was heard then was what is taken away
    uint64_t m_marked = 0;         ///< columns of m_history marked so far

    NUIRect m_voiceWell, m_spectrumWell, m_plot;
    float m_loudest = 0.1f;     ///< what fills the voice picture, so a quiet voice is as easy to read
    float m_turnedDownDb = 0.0f;
    double m_meterTimer = 0.0;

    static constexpr float kWinW = 640.0f;
    static constexpr float kContentH = 370.0f;
    static constexpr float kWinH = kContentH + 2.0f * AestraPanelWindow::TITLE_BAR_H; // two-row header
};

} // namespace AestraUI
