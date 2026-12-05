// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "InlineDbEntry.h"
#include "NUIDoubleClick.h"
#include "NUITypes.h"
#include "MixerScale.h"
#include <functional>
#include <memory>
#include <string>

namespace AestraUI {

// Forward declaration
class NUIPlatformBridge;

/**
 * @brief Vertical dB fader widget for the modern mixer UI.
 *
 * - Range: typically -90 dB to +6 dB
 * - Shift drag: fine mode (0.1x sensitivity)
 * - Ctrl/Alt drag: snap mode (0.5 dB increments)
 * - Double-click: reset to 0 dB
 * - Click the master's dB readout, or double-click a channel's gain pill (UIMixerFooter): type an exact value
 *
 * The rail reads as *control state* only: it is deliberately neutral so the
 * adjacent meter stays the sole carrier of live signal colour. The per-channel
 * accent is used sparingly (active handle edge), never as the rail fill.
 */
class UIMixerFader : public NUIComponent {
public:
    UIMixerFader();
    ~UIMixerFader() override; // cancels an active cursor capture (see .cpp)

    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override { cacheThemeColors(); NUIComponent::onThemeChanged(theme); }
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;
    void onMouseEnter() override;
    void onMouseLeave() override;

    void setRangeDb(float minDb, float maxDb);
    void setDefaultDb(float db) { m_defaultDb = db; }

    void setValueDb(float db);
    float getValueDb() const { return m_valueDb; }

    /// Per-channel accent. Tints the active handle edge only — never the rail
    /// fill, which would make the fader read as a level meter.
    void setAccentColor(const NUIColor& color) { m_accent = color; repaint(); }

    /**
     * @brief Overlay look (V81-M1): no track, scale or readout. The cap is a line drawn across the meters beside
     *        this widget (@p lineExtentLeft px to its left) plus a handle, and level and gain share MixerScale.
     *        The widget's own bounds are just the handle column.
     */
    void setOverlay(bool overlay, float lineExtentLeft = 0.0f) { m_overlay = overlay; m_lineExtentLeft = lineExtentLeft; repaint(); }
    bool isOverlay() const { return m_overlay; }
    /// The channel cap's height (Design Spec, Mixer: 20 by 26); an overlay fader's track is inset by half of it.
    static float overlayHandleHeight();
    /// The master's gain readout band above the travel (the strip lays its meter out against it).
    static constexpr float kReadoutBand = 18.0f;

    /// Wider scale/readout treatment for the master strip.
    void setShowScaleLabels(bool show) { m_showScaleLabels = show; repaint(); }

    /// At or below this, a gain readout shows "−∞" rather than a number: the scale's own floor (MixerScale), so −∞
    /// reads only at the bottom of the throw. Public because any readout of the same value has to agree with the
    /// fader — two copies of the threshold drift the moment one is tuned.
    static constexpr float FADER_FLOOR_THRESHOLD = MixerScale::kFloorDb;

    bool isDragging() const { return m_dragging; }
    bool isEditing() const { return m_entry.isOpen(); }

    /**
     * @brief Open the type-a-gain field over @p field (strip coordinates), e.g. the channel's gain pill under the
     *        fader. Enter commits through setValueDb (clamped to the range, one onValueChanged, so one undo step);
     *        Escape cancels; a press elsewhere commits. An empty field means silence.
     */
    void beginEditAt(const NUIRect& field);
    /// Closed (committed or cancelled): the owner can show what the field covered again.
    std::function<void()> onEditClosed;

    /// The cap as drawn, which is also its drag hit-box: centred on the slot (MixerLane::slotCentre), not on the
    /// widget, whose left 21 px are the printed scale.
    NUIRect capRect() const;

    /**
     * @brief Commit an open inline edit when a press lands outside this fader.
     *
     * A press on another strip is never routed to this component, so the editor
     * cannot dismiss itself and would stay open indefinitely. The panel calls
     * this on every press so the mixer has one dismissal path.
     */
    void dismissEditAt(const NUIPoint& position);

    std::function<void(float db)> onValueChanged;

    // Platform bridge for cursor warp (infinite drag)
    void setPlatformBridge(NUIPlatformBridge* bridge);

private:
    float m_minDb{-90.0f};
    float m_maxDb{6.0f};
    float m_defaultDb{0.0f};
    float m_valueDb{0.0f};

    bool m_dragging{false};
    bool m_dragLatched{false};
    NUIPoint m_dragStartPos{};
    float m_dragStartDb{0.0f};

    // Type-a-gain entry, shared with the channel's footer pill (InlineDbEntry.h).
    InlineDbEntry m_entry;

    // The platform never populates NUIMouseEvent::doubleClick.
    NUIDoubleClickTracker m_clickTracker;

    bool m_showScaleLabels{false};
    bool m_overlay{false};
    float m_lineExtentLeft{0.0f};

    // Cursor-warp state (infinite drag)
    NUIPlatformBridge* m_platformBridge = nullptr;
    float m_lastDragY;            // Last cursor Y position for frame-to-frame delta

    // Cached value string (updated only on value change)
    float m_cachedDbValue{1000.0f};
    std::string m_cachedText;

    // Cached theme colors
    NUIColor m_trackBg;
    NUIColor m_railFill;      // neutral "how far up is this set" fill
    NUIColor m_accent;        // per-channel identity, used sparingly
    NUIColor m_handle;
    NUIColor m_handleHover;
    NUIColor m_text;
    NUIColor m_textSecondary;
    NUIColor m_border;
    NUIColor m_tick;
    NUIColor m_textMuted; // small labels: the textSecondary tier, not a tick line's alpha
    NUIColor m_tickUnity;
    NUIColor m_tooltipBg;

    void cacheThemeColors();
    void updateCachedText();
    float clampDb(float db) const;

    /// Drawn width of the handle, and therefore its drag hit-box.
    float handleWidth() const;
    /// The cap's height: 34 (the dished console cap), or the compact overlay cap's 26.
    float capHeight() const;

    /// Readout band at the top of the fader — click target for inline entry.
    NUIRect readoutRect() const;
    float dbToY(float db, float trackTop, float trackHeight) const;
    /// Height fraction of a gain (0 at the bottom): linear in dB normally, MixerScale in overlay.
    float normFromDb(float db) const;
    float dbFromNorm(float norm) const;
    float topPad() const;
    float bottomPad() const;
    /// The drawn handle for a given top edge; the drag hit-box.
    NUIRect handleRectAt(float handleY) const;
    void renderOverlay(NUIRenderer& renderer);
    void renderScale(NUIRenderer& renderer, float trackX, float trackWidth,
                     float trackTop, float trackHeight, bool showLabels);

    void beginEdit();
    /// Top edge of the cap for the current value.
    float capTop() const;
};

} // namespace AestraUI
