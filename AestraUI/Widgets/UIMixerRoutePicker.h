// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace AestraUI {

class NUITextInput;

/**
 * Search-first mixer destination picker.
 *
 * Channel numbers are presentation only; selection callbacks always return the
 * stable mixer channel ID.
 */
class UIMixerRoutePicker : public NUIComponent {
public:
    struct Route {
        uint32_t id{0};
        int channelNumber{0};
        std::string name;
        uint32_t colorArgb{0};
    };

    UIMixerRoutePicker();

    void setRoutes(std::vector<Route> routes, uint32_t selectedRouteId);
    void setSelectedRoute(uint32_t routeId);
    uint32_t getSelectedRoute() const { return m_selectedRouteId; }
    void setTriggerBounds(const NUIRect& bounds);
    void setCompactChipStyle(bool compact) { m_compactChipStyle = compact; repaint(); }
    /// Plain muted text, the route's name and a chevron, no fill: for a line of facts (the clip editor's header).
    void setQuietTextStyle(bool quiet) { m_quietTextStyle = quiet; repaint(); }
    float quietTextWidth(NUIRenderer& renderer) const; ///< what the quiet style needs: the name, a gap, the chevron
    std::string selectedName() const;
    void setOnRouteSelected(std::function<void(uint32_t)> callback) { m_onRouteSelected = std::move(callback); }

    /**
     * Offer a "+ Add Channel" action at the bottom of the popup.
     * The picker only renders it and reports the click; creating the channel
     * and routing to it is the owner's job.
     */
    void setOnAddChannelRequested(std::function<void()> callback) {
        m_onAddChannelRequested = std::move(callback);
        updatePopupBounds();
        repaint();
    }
    bool hasAddChannelAction() const { return static_cast<bool>(m_onAddChannelRequested); }

    void setSearchQuery(const std::string& query);
    std::vector<uint32_t> getFilteredRouteIds() const;
    bool routeFirstMatch();

    bool isOpen() const { return m_open; }
    void close();

    void onRender(NUIRenderer& renderer) override;
    void renderPopupOverlay(NUIRenderer& renderer) override;
    NUIRect popupOverlayBounds() const override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

private:
    static constexpr float kPopupWidth = 340.0f;
    static constexpr float kSearchHeight = 42.0f;
    static constexpr float kRowHeight = 36.0f;
    static constexpr float kFooterHeight = 30.0f;
    static constexpr float kAddChannelWidth = 104.0f;
    static constexpr int kVisibleRows = 6;

    std::vector<Route> m_routes;
    std::vector<size_t> m_filteredIndices;
    uint32_t m_selectedRouteId{0};
    std::string m_searchQuery;
    NUIRect m_triggerBounds;
    NUIRect m_popupBounds;
    int m_firstVisible{0};
    int m_hoveredVisibleRow{-1};
    bool m_open{false};
    bool m_compactChipStyle{false};
    bool m_quietTextStyle{false};

    std::shared_ptr<NUITextInput> m_searchInput;
    std::function<void(uint32_t)> m_onRouteSelected;
    std::function<void()> m_onAddChannelRequested;
    NUIRect m_addChannelBounds;

    void open();
    void rebuildFilter();
    void updatePopupBounds();
    void selectRoute(uint32_t routeId);
    const Route* selectedRoute() const;
    int hitTestVisibleRow(const NUIPoint& point) const;
};

} // namespace AestraUI
