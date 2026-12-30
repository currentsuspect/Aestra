// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/NUIHoverCursorClaim.h"
#include "InlineDbEntry.h"
#include "NUIComponent.h"
#include "NUIContextMenu.h"
#include "NUIRenderer.h"
#include "RoutingGraphLayout.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
class MixerViewModel;
struct ChannelViewModel;
} // namespace Aestra

namespace AestraUI {

class NUIPlatformBridge;

/**
 * @brief The routing graph (V81-R1, FD-25): opt-in, exceptions only.
 *
 * Opened from the mixer inspector's "Show in routing graph", it draws only what a producer could not assume:
 * custom outputs, sends and sidechains. Channels that simply go to Master are listed on the left, not drawn.
 * Columns follow signal depth and Master is a rail on the right. The graph is still when idle; ports light
 * with level, and wires move only when "Signal flow" is on. Selecting a channel traces its chain and opens a
 * detail strip (output, sends, inserts). Dragging an output patches it: drop to route, Alt to send, Shift to
 * sidechain; channels that would loop refuse the drop and say why.
 *
 * Getting around: drag the background (or hold the middle button anywhere) to move, wheel to zoom at the pointer, Shift and
 * wheel to go sideways, F to fit. Drag a box to put it where you want it: from then on every box stays where it is, the
 * places are saved with the project, and "Tidy up" on the background's menu hands them back to the automatic layout. Pull a
 * wire off its box and drop it on another to move that route. A box or a wire held at the edge scrolls the graph.
 * Zoomed in, the selected box opens into a card with its inserts, output and gain: drag the gain, or click it to type.
 */
class UIRoutingMap : public NUIComponent {
public:
    UIRoutingMap();

    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override {
        cacheThemeColors();
        NUIComponent::onThemeChanged(theme);
    }
    void onUpdate(double deltaTime) override;
    void onResize(int width, int height) override;
    void onMouseLeave() override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

    void setViewModel(Aestra::MixerViewModel* viewModel);

    /// What the graph currently holds, for tests: drawn channel nodes (Master is the rail, not a node) and
    /// drawn wires (outputs, sends, sidechains; an output to Master is a wire to the rail).
    size_t nodeCount() const { return m_nodes.size(); }
    size_t edgeCount() const { return m_edges.size(); }
    /// Channels listed as "Direct to Master" instead of drawn.
    size_t directCount() const { return m_direct.size(); }
    /// Column of a drawn channel, -1 when it is listed or unknown.
    int columnOf(uint32_t channelId) const;
    /// Draw every channel ("All tracks") instead of custom routes only.
    void setShowAllTracks(bool all);
    bool showsAllTracks() const { return m_allTracks; }

    /// Callback fired when a node is clicked (track selection)
    void setOnNodeSelected(std::function<void(uint32_t channelId)> callback) { m_onNodeSelected = std::move(callback); }

    /// Callback fired by the close button and Escape.
    void setOnCollapse(std::function<void()> callback) { m_onCollapse = std::move(callback); }

    /// Callback fired when an output is dropped on another channel or the Master rail. Args: (source, target)
    void setOnRerouteMain(std::function<void(uint32_t, uint32_t)> cb) { m_onRerouteMain = std::move(cb); }

    /// Callback fired when an output is dropped with Alt (send) or Shift (sidechain). Args: (source, target, sidechain)
    void setOnAddSend(std::function<void(uint32_t, uint32_t, bool)> cb) { m_onAddSend = std::move(cb); }

    /// Callback fired from a node's menu to toggle mute.
    void setOnNodeMuteToggle(std::function<void(uint32_t)> cb) { m_onNodeMuteToggle = std::move(cb); }

    /// Callback fired on shift-click of a node to toggle solo.
    void setOnNodeSoloToggle(std::function<void(uint32_t)> cb) { m_onNodeSoloToggle = std::move(cb); }

    /// Callback fired when a send is deleted (wire or send-row menu).
    void setOnRemoveSend(std::function<void(uint32_t channelId, uint64_t sendId)> cb) { m_onRemoveSend = std::move(cb); }

    /// Callback fired when a send level is set from a menu.
    void setOnEditSendLevel(std::function<void(uint32_t channelId, uint64_t sendId, float newDb)> cb) {
        m_onEditSendLevel = std::move(cb);
    }

    /// Callback fired when a send's wire is dropped on another channel.
    void setOnRetargetSend(std::function<void(uint32_t channelId, uint64_t sendId, uint32_t targetId)> cb) {
        m_onRetargetSend = std::move(cb);
    }

    /// For the open and closed hand over the graph. Null: no cursor changes.
    void setPlatformBridge(NUIPlatformBridge* bridge) { m_platformBridge = bridge; }

    /// Where a channel's box is on screen (empty when it is not drawn).
    NUIRect boxRect(uint32_t channelId) const;
    /// The gain on the opened card (empty when no card is open): drag it, or click it to type.
    NUIRect gainRect() const;
    /// The level written beside a send's wire while its channel is picked (empty when not shown). Works like the gain.
    NUIRect sendLevelRect(uint32_t channelId, uint64_t sendId) const;
    bool editingGain() const { return m_gainEntry.isOpen(); }
    /// A point on the wire between two channels (@p target 0 = Master), or nullopt when there is none.
    std::optional<NUIPoint> wireMiddle(uint32_t source, uint32_t target) const;
    /// True once a box was placed by hand.
    bool arranged() const { return m_arranged; }
    /// Escape while something is held, and every key while the search is open, are the map's before the app's.
    bool wantsKeyFirst(bool escape) const { return escape || m_searchOpen; }
    void letGo(); ///< the map is closing: drop what is held, keep a typed gain and close the search
    /// Every box back to the automatic layout, and the view fitted to it.
    void tidyUp();

    /// Refresh live state (mute/solo/levels) from the bound view model. Cheap; call per frame.
    void refreshLiveState();

private:
    Aestra::MixerViewModel* m_viewModel{nullptr};

    struct Node {
        uint32_t id{0};
        RoutingGraph::Role role{RoutingGraph::Role::Track};
        std::string label;
        uint32_t color{0xFF808080};
        int column{0};
        float x{0}, y{0}; // world, top-left
        bool placed{false}; // by the user, not by the layout
        bool muted{false};
        bool soloed{false};
        float peakDb{-144.0f};
    };

    struct Edge {
        uint32_t source{0};
        uint32_t target{0}; // RoutingGraph::kMaster = the rail
        enum Type { Output, Send, Sidechain } type{Output};
        float levelDb{0.0f};
        bool postFader{true};
        uint64_t sendId{0}; // 0 = the main output
    };

    struct DirectRow {
        uint32_t id{0};
        std::string label;
        uint32_t color{0xFF808080};
    };

    /// Screen regions, derived from bounds and state each time they are needed.
    struct Geometry {
        NUIRect header, list, canvas, rail, detail;
    };

    std::vector<RoutingGraph::Channel> m_channels; // the routing as the layout sees it
    std::vector<Node> m_nodes;
    std::vector<Edge> m_edges;
    std::vector<DirectRow> m_direct;
    RoutingGraph::Plan m_plan;
    size_t m_signature{0};
    bool m_allTracks{false};
    bool m_signalFlow{false};
    float m_flowPhase{0.0f};

    // Camera: screen = canvas.origin + camera + world * zoom
    float m_cameraX{40.0f};
    float m_cameraY{64.0f};
    float m_zoom{1.0f};
    bool m_fitPending{true};
    bool m_viewMoved{false}; ///< the user chose this view: a resize keeps it
    bool m_panning{false};
    NUIMouseButton m_panButton{NUIMouseButton::Left};
    NUIPoint m_panStart{0, 0};
    float m_panCamX{0}, m_panCamY{0};
    float m_listScroll{0.0f};

    // Selection and hover
    uint32_t m_selectedId{0}; // 0 = nothing selected (Master is never selected)
    int32_t m_lastVmSelection{-2};
    int m_hoverNode{-1};
    int m_hoverDirect{-1};
    int m_hoverEdge{-1};
    int m_hoverButton{-1}; // header button index, -1 = none
    RoutingGraph::Trace m_trace;

    // Patching: dragging an output
    bool m_patching{false};
    uint32_t m_patchSource{0};
    NUIPoint m_patchStartScreen{0, 0}; // where the wire leaves (an output port or a list row)
    NUIPoint m_patchMouse{0, 0};
    NUIModifiers m_patchMods{NUIModifiers::None};
    std::vector<uint32_t> m_patchRefused; // channels that would loop
    bool m_pressOnNode{false};
    uint32_t m_pressId{0}; // the channel under the press, 0 = none
    NUIPoint m_pressPos{0, 0};

    std::optional<Edge> m_pressWire; ///< the wire under the press
    std::optional<Edge> m_patchWire; ///< the wire being moved; empty when a new one is being drawn

    // Arranging: dragging a box
    bool m_moving{false};
    NUIPoint m_moveGrab{0, 0};  ///< world, from the box's corner to where it is held
    NUIPoint m_moveStart{0, 0}; ///< world, where the box was
    NUIPoint m_dragMouse{0, 0}; ///< the pointer during a box or wire drag
    bool m_edgeArmed{false};    ///< the drag has been inside the graph, so its edge may scroll
    bool m_arranged{false};
    std::vector<std::pair<uint32_t, NUIPoint>> m_beforeTidy; ///< the arrangement "Tidy up" replaced

    // Search
    bool m_searchOpen{false};
    std::string m_search;

    // The opened card: the selected box from 140 %, drawn over its neighbours
    struct Card {
        int node{-1};
        NUIRect rect, gain, bar; // gain = the value and its bar, what a press takes hold of
        float outputY{0.0f};
    };
    std::optional<Card> openCard() const;
    /// A level you can drag or type: a channel's gain on its card, or a send's beside its wire.
    struct GainSpot {
        uint32_t id{0};
        uint64_t sendId{0}; // 0 = the channel's own gain
        NUIRect rect;
    };
    std::vector<GainSpot> m_sendLabels; ///< rebuilt each render
    std::optional<GainSpot> gainAt(const NUIPoint& p) const;
    NUIRect gainField(uint32_t id, uint64_t sendId) const; ///< where its number is typed
    std::optional<float> gainDb(uint32_t id, uint64_t sendId) const;
    void setGain(uint32_t id, uint64_t sendId, float db, bool preview);
    struct GainDrag {
        uint32_t id{0};
        uint64_t sendId{0};
        float db{0.0f};
        bool moved{false};   ///< far enough to be a drag, not a click
        bool changed{false}; ///< and the level followed
        NUIPoint last{0, 0};
    };
    std::optional<GainDrag> m_gainDrag; ///< the level under the press
    std::optional<GainSpot> m_gainHover;
    InlineDbEntry m_gainEntry;
    NUIRect m_gainEntryAt{0, 0, 0, 0};
    GainSpot m_gainEntryFor;
    void dragGain(const NUIMouseEvent& event);
    void cancelGain();
    void typeGain(uint32_t id, uint64_t sendId);
    void closeStrayGainEntry();

    // Detail strip hit rects (rebuilt each render)
    NUIRect m_outputBox{0, 0, 0, 0};
    NUIRect m_addSendRect{0, 0, 0, 0};
    std::vector<std::pair<NUIRect, uint64_t>> m_sendRows;
    // Header hit rects (rebuilt each render): segment Custom, segment All, Signal flow, search, close
    NUIRect m_buttons[5]{};

    std::shared_ptr<NUIContextMenu> m_menu;
    std::shared_ptr<NUIContextMenu> m_shownMenu, m_lastMenu;

    // Live state that decides whether a frame needs painting
    std::vector<bool> m_lit;
    float m_masterPeakL{-144.0f}, m_masterPeakR{-144.0f};

    // Cached colors
    NUIColor m_well; ///< the new look's screen, darker than the ground
    NUIColor m_bg, m_panel, m_node, m_raised, m_border, m_text, m_textSecondary, m_textMuted;
    NUIColor m_accent, m_live, m_sidechain, m_refuse;

    void cacheThemeColors();
    size_t routingSignature() const;
    void rebuildGraph();
    void fitToView();
    void clampCamera();
    /// Extent of every box, in world units.
    NUIRect worldBounds() const;
    void reveal(uint32_t id);
    void beginMove(const NUIPoint& p);
    void updateMove(const NUIPoint& p);
    void commitMove();
    void cancelMove();
    void scrollAtEdge(float seconds);
    void updateCursor(const NUIPoint& p);
    void openBackgroundMenu(const NUIPoint& at);
    std::vector<std::pair<uint32_t, NUIPoint>> placedBoxes() const;
    Geometry geometry() const;
    void showMenu(const NUIPoint& at);
    void selectChannel(uint32_t id);

    // World/screen
    NUIRect nodeRect(const Node& n) const;
    NUIPoint outputPort(const Node& n) const;
    NUIPoint inputPort(const Node& n) const;
    NUIPoint sidechainPort(const Node& n) const;
    float railPortY(float y) const;
    const Node* nodeById(uint32_t id) const;

    int hitNode(const NUIPoint& p) const;
    int hitOutputPort(const NUIPoint& p) const;
    int hitDirect(const NUIPoint& p) const;
    int hitEdge(const NUIPoint& p) const;
    /// The two ends of a wire on screen; false when either is not drawn.
    bool wireEnds(const Edge& e, NUIPoint& a, NUIPoint& b) const;
    bool sameWire(const Edge& a, const Edge& b) const {
        return a.source == b.source && a.type == b.type && a.sendId == b.sendId;
    }
    bool overRail(const NUIPoint& p) const;
    bool refuses(uint32_t id) const;

    // Patching
    void beginPatch(uint32_t source, const NUIPoint& from, const NUIPoint& mouse);
    void finishPatch(const NUIPoint& mouse);
    void findRefused();
    uint32_t patchTarget(const NUIPoint& mouse, bool& isMaster) const;

    // Menus
    void openOutputMenu(const NUIPoint& at, uint32_t channelId);
    void openAddSendMenu(const NUIPoint& at, uint32_t channelId);
    void openSendMenu(const NUIPoint& at, uint32_t channelId, uint64_t sendId);
    void openNodeMenu(const NUIPoint& at, uint32_t channelId);

    // Drawing (UIRoutingMapDraw.cpp)
    void drawHeader(NUIRenderer& r, const Geometry& g);
    void drawDirectList(NUIRenderer& r, const Geometry& g);
    void drawGround(NUIRenderer& r, const Geometry& g);
    void drawColumnHeadings(NUIRenderer& r, const Geometry& g);
    void drawEdges(NUIRenderer& r, const Geometry& g);
    void drawNodes(NUIRenderer& r, const Geometry& g);
    void drawExpanded(NUIRenderer& r, const Card& card);
    void drawRail(NUIRenderer& r, const Geometry& g);
    void drawPatch(NUIRenderer& r, const Geometry& g);
    void drawDetail(NUIRenderer& r, const Geometry& g);
    void drawLegend(NUIRenderer& r, const Geometry& g);
    void drawEmpty(NUIRenderer& r, const Geometry& g);
    void drawWire(NUIRenderer& r, NUIPoint a, NUIPoint b, float thickness, const NUIColor& c, bool dashed,
                  bool vertical = false);

    std::function<void(uint32_t)> m_onNodeSelected;
    std::function<void()> m_onCollapse;
    std::function<void(uint32_t, uint32_t)> m_onRerouteMain;
    std::function<void(uint32_t, uint32_t, bool)> m_onAddSend;
    std::function<void(uint32_t)> m_onNodeMuteToggle;
    std::function<void(uint32_t)> m_onNodeSoloToggle;
    std::function<void(uint32_t, uint64_t)> m_onRemoveSend;
    std::function<void(uint32_t, uint64_t, float)> m_onEditSendLevel;
    std::function<void(uint32_t, uint64_t, uint32_t)> m_onRetargetSend;
    NUIPlatformBridge* m_platformBridge{nullptr};
    NUIHoverCursorClaim m_cursorClaim;
};

} // namespace AestraUI
