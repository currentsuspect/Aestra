// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraPanelWindow.h"
#include "EmberControls.h"
#include "NUIComponent.h"
#include "NUIContextMenu.h"
#include "NUITypes.h"
#include "Plugin/AestraEQ.h"
#include "PluginHost.h"

#include <array>
#include <atomic>
#include <chrono>
#include <utility>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace AestraUI {

class AestraEQEditor : public AestraPanelWindow {
public:
    explicit AestraEQEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance);
    ~AestraEQEditor() override;

    void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) override;
    void drawOverlay(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;
    using AestraPanelWindow::onResize;
    void onResize() { layoutControls(); }

protected:
    void collectHints(std::vector<Hint>& hints) const override;

private:
    // onMouseEvent decomposition — called by the dispatcher in this order;
    // bool handlers return true when the event was consumed.
    bool handleRightClickActions(const NUIMouseEvent& event);
    bool handleOpenMenusClick(const NUIMouseEvent& event);
    bool handleTopRowAndTabsClick(const NUIMouseEvent& event);
    bool handleInspectorMouse(const NUIMouseEvent& event);
    bool handleWheel(const NUIMouseEvent& event);
    bool handlePress(const NUIMouseEvent& event);
    bool handleDragUpdate(const NUIMouseEvent& event);
    void handleHoverUpdate(const NUIMouseEvent& event);

    enum class Knob {
        None, Enable, Freq, Gain, Q, Type, Stereo, DynamicEnable, Threshold, Attack, Release, Knee, Range, Slope,
        SidechainLink
    };
    enum class BandMenuAction {
        Reset,
        InvertGain,
        ToggleDynamic,
        SplitLR,
        SplitMS,
        Duplicate,
        Delete,
        Copy,
        Paste,
        ClearAll
    };

    struct Band {
        uint32_t slotIndex = 0;
        bool legacySlot = true;
        uint32_t enableId = 0;
        uint32_t freqId = 0;
        uint32_t gainId = 0;
        uint32_t qId = 0;
        uint32_t typeId = 0;
        uint32_t stereoId = 0;
        std::string name;
        std::string typeName;
        bool enabled = false;
        bool usesGain = true;
        bool usesSlope = false;
        float freq = 0.5f;
        float gain = 0.5f;
        float q = 0.5f;
        float typeNorm = 0.0f;
        float stereoNorm = 0.0f;
        bool dynamicEnabled = false;
        float targetGain = 0.5f;
        float dynamicAmount = 0.0f;
        float dynamicThreshold = 0.5f;
        float dynamicKnee = 0.10f;
        float dynamicAttack = 0.18f;
        float dynamicRelease = 0.36f;
        bool sidechainLinked = true;
        Aestra::Audio::Plugins::FilterType sidechainType = Aestra::Audio::Plugins::FilterType::BandPass;
        float sidechainFreq = 0.5f;
        float sidechainQ = 0.091f;
        NUIRect cardBounds;
        NUIRect freqKnob;
        NUIRect gainKnob;
        NUIRect qKnob;
        NUIRect typeButton;
        NUIRect stereoButton;
        NUIRect enableSwitch;
    };

    /// One control of the band inspector under the tabs (FD-73 mock, EQ tab): a knob, a toggle or a dropdown.
    struct InspectorItem {
        enum class Kind { Knob, Toggle, Dropdown } kind = Kind::Knob;
        Knob knob = Knob::None;
        NUIRect rect;
        bool bipolar = false;
        std::string label;
    };
    struct InspectorHeader {
        NUIRect span;
        std::string label;
    };
    /// The small lists the top row and the graph open (the band type and placement keep their own state).
    enum class LookMenu { None, Range, Slope, Analyzer };

    void buildBands();
    void layoutControls();
    void syncBandsFromPlugin();
    void appendLegacyBand(uint32_t slotIndex);
    void appendDynamicBand(uint32_t slotIndex);

    void drawTopRow(NUIRenderer& renderer, bool bypassed);
    void drawResponseCurve(NUIRenderer& renderer, const NUIRect& bounds);
    void drawGraphNodes(NUIRenderer& renderer, const NUIRect& bounds, bool bypassed);
    void drawBandTabs(NUIRenderer& renderer, bool bypassed);
    void layoutInspector(float x, float y, float width);
    void drawInspector(NUIRenderer& renderer, bool bypassed);
    float inspectorValue(int bandIdx, Knob knob) const;
    std::string inspectorText(int bandIdx, Knob knob) const;
    std::vector<std::string> lookMenuLabels() const;
    int lookMenuCurrent() const;
    void pickLookMenu(int row);
    void drawSpectrumBackdrop(NUIRenderer& renderer, const NUIRect& bounds);
    void drawAnalyzerCollisionOverlay(NUIRenderer& renderer, const NUIRect& bounds);
    void drawDynamicDetectorHandle(NUIRenderer& renderer, const NUIRect& bounds);
    void drawGraphCursorReadout(NUIRenderer& renderer, const NUIRect& bounds);
    void drawAnalyzerReadout(NUIRenderer& renderer, const NUIRect& bounds);
    void drawNodeHoverTooltip(NUIRenderer& renderer, const NUIRect& bounds);
    void drawBandTypeMenu(NUIRenderer& renderer);
    void drawBandStereoMenu(NUIRenderer& renderer);
    void drawNumericEditBox(NUIRenderer& renderer);

    void updateSpectrumSnapshot();
    std::chrono::steady_clock::time_point m_lastFade{}; ///< when the collision display last faded
    void analyzerWorkerMain();

    NUIRect graphInnerBounds(const NUIRect& outer) const;
    NUIPoint graphNodePosition(size_t bandIdx, const NUIRect& graphBounds) const;
    bool createBandAtGraphPoint(const NUIPoint& position);
    bool writeDynamicBandSnapshot(int bandIdx);
    int hitTestGraphNode(float x, float y) const;
    int hitTestDynamicDetectorHandle(float x, float y) const;
    void updateBandFromGraphPosition(int bandIdx, const NUIPoint& position, NUIModifiers modifiers);
    void updateDynamicDetectorFromGraphPosition(int bandIdx, const NUIPoint& position, NUIModifiers modifiers);
    void setBandValue(int bandIdx, Knob target, float normalizedValue);
    void setBandType(int bandIdx, uint32_t typeIndex);
    void setBandStereoMode(int bandIdx, uint32_t modeIndex);
    void resetParameterToDefault(uint32_t parameterId);
    void resetBandToDefault(int bandIdx);
    bool deleteBand(int bandIdx);
    bool resetBandControlToDefault(int bandIdx, Knob target);
    bool resetGraphBandToDefault(int bandIdx);
    void selectAdjacentBand(int direction);
    int adjacentGraphBand(int direction) const;
    void openBandContextMenu(int bandIdx, const NUIPoint& position);
    void closeBandContextMenu();
    bool bandMenuOpen() const;
    void applyBandContextAction(BandMenuAction action, int bandIdx);
    bool canApplyBandContextAction(BandMenuAction action, int bandIdx) const;
    void copyBandToClipboard(int bandIdx);
    bool pasteClipboardToBand(int bandIdx);
    int findDuplicateTargetBand(int bandIdx) const;
    bool duplicateBand(int bandIdx);
    bool clearAllBands();
    bool splitBandStereoPair(int bandIdx, float sourceStereoNorm, float targetStereoNorm);
    bool nudgeSelectedBand(const NUIKeyEvent& event);
    void beginNumericEdit(int bandIdx, Knob target);
    bool handleNumericEditKey(const NUIKeyEvent& event);
    bool commitNumericEdit();
    void cancelNumericEdit();
    std::string numericEditValueString(int bandIdx, Knob target) const;
    NUIRect numericEditBounds() const;
    static float dynamicTypeNormFromClipboardType(float typeNorm, bool legacyDomain);
    static Aestra::Audio::Plugins::FilterType clipboardFilterType(float typeNorm, bool legacyDomain);

    std::string formatFreq(size_t bandIdx, float norm) const;
    std::string formatGain(float norm) const;
    std::string formatQ(float norm) const;
    std::string formatSlope(float norm) const;
    bool isBypassed() const;
    void setBypassed(bool bypassed);
    float outputGain() const;
    void setOutputGain(float normalizedGain);
    bool polarityInverted() const;
    void setPolarityInverted(bool inverted);
    float curveDbRange() const;
    void cycleCurveDbRange();
    void cycleAnalyzerSource();
    Aestra::Audio::Plugins::AestraEQ::StereoMode analyzerStereoMode() const;
    void cycleAnalyzerStereoMode();
    float analyzerTiltDbPerOct() const;
    void cycleAnalyzerTilt();
    void cycleAnalyzerDecay();
    void cycleAnalyzerCollisionStrength();
    float analyzerCollisionStrength() const;
    void setAnalyzerFrozen(bool frozen);
    void setAnalyzerCollisionEnabled(bool enabled);

    const std::shared_ptr<Aestra::Audio::IPluginInstance> m_instance;
    std::vector<Band> m_bands;

    // Render scratch, reused across frames so the response-curve draw path does not
    // allocate per repaint. drawResponseCurve runs on every dirty frame while the
    // editor is open and clips once for the composite curve plus once per enabled
    // band (up to 24), so these are held rather than rebuilt. Same pattern as
    // TrackUIComponent's m_waveformTopPts/m_waveformBottomPts. Contents are only
    // valid within a single draw call.
    std::vector<NUIPoint> m_curveClipScratch;
    std::vector<NUIPoint> m_curveFillTop;
    std::vector<NUIPoint> m_curveFillBottom;

    NUIRect m_graphBounds;
    NUIRect m_analyzerSegRect;
    NUIRect m_viewSegRect;
    std::vector<NUIRect> m_tabRects; ///< one per m_bands entry, in order
    std::vector<InspectorItem> m_inspectorItems;
    std::vector<InspectorHeader> m_inspectorHeaders;
    EditorKit::EmberSliderControl m_outputSlider;
    LookMenu m_lookMenu = LookMenu::None;
    NUIRect m_lookMenuRect;
    int m_slopeMenuSlot = -1;     ///< the slot (not the list position) the Slope menu edits
    int m_inspectorDragSlot = -1; ///< the slot an inspector knob drag started on (Tab mid-drag cannot move it)
    int bandIndexOfSlot(int slot) const;
    bool m_analyzerOff = false;   ///< the top row's Analyzer Off (an editor setting)
    bool m_dynamicView = false;   ///< Static / Dynamic: which half of an added slot the inspector shows
    NUIRect m_lastGraphInner;
    NUIRect m_outputGainRect;
    NUIRect m_polarityRect;
    NUIRect m_curveScaleRect;
    NUIRect m_addBandRect;
    NUIRect m_typeMenuRect;
    std::array<NUIRect, 8> m_typeOptionRects{};
    NUIRect m_stereoMenuRect;
    std::array<NUIRect, 5> m_stereoOptionRects{};
    std::shared_ptr<NUIContextMenu> m_bandMenu; ///< a band's right-click menu

    int m_hoveredBand = -1;
    bool m_hoveredBandFromGraph = false;
    int m_selectedBand = -1;
    int m_typeMenuBand = -1;
    bool m_typeMenuFromNodeQuickAction = false;
    int m_hoveredTypeOption = -1;
    int m_stereoMenuBand = -1;
    bool m_stereoMenuFromNodeQuickAction = false;
    int m_hoveredStereoOption = -1;
    int m_draggingGraphBand = -1;
    int m_draggingDetectorBand = -1;
    int m_draggingCardBand = -1;
    Knob m_draggingKnob = Knob::None;
    NUIPoint m_graphDragStartPosition{};
    float m_graphDragStartFreq = 0.5f;
    float m_graphDragStartGain = 0.5f;
    float m_detectorDragStartFreq = 0.5f;
    float m_detectorDragStartQ = 0.5f;
    bool m_analyzerFrozen = false;
    bool m_analyzerCollisionEnabled = false;
    bool m_numericEditActive = false;
    int m_numericEditBand = -1;
    Knob m_numericEditTarget = Knob::None;
    std::string m_numericEditText;
    bool m_graphCursorVisible = false;
    NUIPoint m_graphCursorPoint{};
    uint32_t m_curveDbRangeIndex = 1;
    uint32_t m_analyzerSourceIndex = 1;
    uint32_t m_analyzerStereoIndex = 0;
    uint32_t m_analyzerDecayIndex = 1;
    std::atomic<uint32_t> m_analyzerCollisionStrengthIndex{1};
    std::atomic<uint32_t> m_analyzerTiltIndex{2};
    struct BandClipboard {
        bool valid = false;
        bool enabled = false;
        bool hasGain = false;
        bool usesSlope = false;
        bool hasType = false;
        bool typeUsesLegacyDomain = false;
        bool hasStereo = false;
        float freq = 0.5f;
        float freqHz = 1000.0f;
        float gain = 0.5f;
        float q = 0.5f;
        float type = 0.0f;
        float stereo = 0.0f;
        bool dynamicEnabled = false;
        float targetGain = 0.5f;
        float dynamicAmount = 0.0f;
        float dynamicThreshold = 0.5f;
        float dynamicKnee = 0.10f;
        float dynamicAttack = 0.18f;
        float dynamicRelease = 0.36f;
        bool sidechainLinked = true;
        Aestra::Audio::Plugins::FilterType sidechainType = Aestra::Audio::Plugins::FilterType::BandPass;
        float sidechainFreq = 0.5f;
        float sidechainQ = 0.091f;
    };
    BandClipboard m_bandClipboard;

    std::array<float, 160> m_spectrumMagnitudes{};
    std::array<float, 160> m_spectrumPeakMagnitudes{};
    std::array<float, 160> m_collisionMagnitudes{};
    std::string m_cachedAnalyzerReadoutFreq;
    std::string m_cachedAnalyzerReadoutDb;
    std::chrono::steady_clock::time_point m_lastAnalyzerReadoutUpdate{};
    std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> m_analyzerWindow{};
    std::array<float, 160> m_workerResultMagnitudes{};
    std::array<float, 160> m_workerResultCollisionMagnitudes{};
    std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> m_workerAnalyzerWindow{};
    std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> m_workerAnalyzerCollisionWindow{};
    std::mutex m_spectrumMutex;
    std::condition_variable m_spectrumCv;
    std::thread m_spectrumWorker;
    bool m_spectrumStop = false;
    bool m_spectrumWorkPending = false;
    bool m_spectrumResultReady = false;
    bool m_spectrumCollisionWorkPending = false;
    bool m_spectrumCollisionResultReady = false;
    uint64_t m_lastAnalyzerSerial = 0;
    uint64_t m_pendingAnalyzerSerial = 0;
    uint64_t m_workerRequestedSerial = 0;
    uint64_t m_workerResultSerial = 0;

    static constexpr float kWinW = 820.0f;
    static constexpr float kContentH = 454.0f;
    static constexpr float kWinH = kContentH + 2.0f * AestraPanelWindow::TITLE_BAR_H; // two-row header
    static constexpr float kPad = 18.0f;
    static constexpr float kCurveH = 220.0f;
    static constexpr size_t kNumBands = Aestra::Audio::Plugins::AestraEQ::kLegacyBandCount;
};

} // namespace AestraUI
