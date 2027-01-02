// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIRoutingMap.h"
#include "NUIWheel.h"

#include "ChannelDisplayName.h"
#include "MixerViewModel.h"
#include "../Platform/NUIPlatformBridge.h"
#include "NUIThemeSystem.h"
#include "RoutingDestinationMenu.h"
#include "RoutingWire.h"
#include "TrackColorPalette.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <unordered_set>
#include <utility>

namespace AestraUI {

namespace {
constexpr float kHeaderH = 48.0f;
constexpr float kListW = 232.0f;
constexpr float kListHeadH = 76.0f;
constexpr float kListRowH = 30.0f;
constexpr float kDetailH = 152.0f;
constexpr float kRailW = 44.0f;
constexpr float kRailInset = 40.0f;
constexpr float kNodeW = 184.0f;
constexpr float kNodeH = 36.0f;
constexpr float kColStride = 288.0f;
constexpr float kRowPitch = 56.0f;
constexpr float kOriginX = 40.0f;
constexpr float kOriginY = 64.0f;
constexpr float kPortHit = 8.0f;
constexpr float kWireHit = 6.0f;
constexpr float kDragStart = 5.0f;   // a press that travels less is a click
constexpr float kSnap = 8.0f;        // boxes settle on an 8 unit grid (rows and columns are multiples of it)
constexpr float kWorldLimit = 8000.0f;
// The opened card, in pixels
constexpr float kCardMinW = 280.0f;
constexpr float kCardHeadH = 48.0f;
constexpr float kCardLabelH = 26.0f;
constexpr float kCardRowH = 32.0f;
constexpr float kCardOutputH = 62.0f;
constexpr float kCardBarW = 72.0f;
constexpr float kBarFloorDb = -60.0f; // the bar's left end
constexpr float kFaderFloorDb = -90.0f; // silence, as on the mixer's faders
constexpr float kFaderTopDb = 6.0f;
constexpr float kSendTopDb = 12.0f; // as on the mixer's send cards
constexpr float kEdgeZone = 36.0f;   // a drag this close to the edge scrolls
constexpr float kEdgeSpeed = 900.0f; // px per second at the very edge
constexpr uint32_t kNoOutput = 0xFFFFFFFFu;

float gainToDb(float g) { return g <= 0.0f ? -144.0f : 20.0f * std::log10(g); }

RoutingGraph::Role roleOf(const Aestra::ChannelViewModel& ch) {
    using R = Aestra::ChannelViewModel::Role;
    if (ch.role == R::Bus) return RoutingGraph::Role::Bus;
    if (ch.role == R::Return) return RoutingGraph::Role::Return;
    return RoutingGraph::Role::Track;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
} // namespace

UIRoutingMap::UIRoutingMap() { cacheThemeColors(); }

void UIRoutingMap::setViewModel(Aestra::MixerViewModel* viewModel) {
    if (m_viewModel == viewModel) return;
    m_viewModel = viewModel;
    m_signature = 0;
    m_fitPending = true;
    repaint();
}

void UIRoutingMap::setShowAllTracks(bool all) {
    if (m_allTracks == all) return;
    m_allTracks = all;
    m_signature = 0;
    m_fitPending = true;
    if (m_viewModel) rebuildGraph();
    repaint();
}

int UIRoutingMap::columnOf(uint32_t channelId) const {
    const Node* n = nodeById(channelId);
    return n ? n->column : -1;
}

void UIRoutingMap::cacheThemeColors() {
    auto& tm = NUIThemeManager::getInstance();
    m_bg = tm.getColor("backgroundPrimary");
    m_well = tm.getColor("meterBackground");
    m_panel = tm.getColor("backgroundSecondary");
    m_node = tm.getColor("surfaceTertiary");
    m_raised = tm.getColor("surfaceRaised");
    m_border = tm.getColor("border");
    m_text = tm.getColor("textPrimary");
    m_textSecondary = tm.getColor("textSecondary");
    m_textMuted = tm.getColor("textMuted");
    m_accent = tm.getColor("selected");
    m_live = tm.getColor("accentCyan");
    m_sidechain = tm.getColor("warning");
    m_refuse = tm.getColor("error");
}

// ---------------------------------------------------------------------------------------------------------------
// Model

size_t UIRoutingMap::routingSignature() const {
    if (!m_viewModel) return 0;
    size_t h = 1469598103934665603ull;
    auto mix = [&h](size_t v) { h = (h ^ v) * 1099511628211ull; };
    for (size_t i = 0; i < m_viewModel->getChannelCount(); ++i) {
        const auto* ch = m_viewModel->getChannelByIndex(i);
        if (!ch) continue;
        mix(ch->id);
        mix(ch->mainOutputId);
        mix(ch->masterSendEnabled ? 1 : 2);
        mix(static_cast<size_t>(ch->role));
        mix(static_cast<size_t>(ch->trackColorIndex + 7));
        mix(std::hash<std::string>{}(ch->name));
        mix(static_cast<size_t>(ch->fxCount));
        if (ch->routingPosition) {
            mix(static_cast<size_t>(std::lround(ch->routingPosition->x) + 100000));
            mix(static_cast<size_t>(std::lround(ch->routingPosition->y) + 300000));
        }
        for (const auto& s : ch->sends) {
            mix(s.sendId);
            mix(s.targetId);
            mix(s.sidechainOnly ? 3 : 4);
            mix(s.postFader ? 5 : 6);
            mix(static_cast<size_t>(std::lround(gainToDb(s.gain) * 10.0f) + 2000));
        }
    }
    mix(m_allTracks ? 11 : 12);
    return h == 0 ? 1 : h;
}

void UIRoutingMap::rebuildGraph() {
    m_channels.clear();
    m_nodes.clear();
    m_edges.clear();
    m_direct.clear();
    if (!m_viewModel) return;

    std::unordered_map<uint32_t, const Aestra::ChannelViewModel*> byId;
    for (size_t i = 0; i < m_viewModel->getChannelCount(); ++i) {
        const auto* ch = m_viewModel->getChannelByIndex(i);
        if (!ch || ch->id == 0) continue;
        byId[ch->id] = ch;
        RoutingGraph::Channel c;
        c.id = ch->id;
        c.output = ch->mainOutputId == kNoOutput ? RoutingGraph::kMaster : ch->mainOutputId;
        c.outputAudible = c.output != RoutingGraph::kMaster || ch->masterSendEnabled;
        c.role = roleOf(*ch);
        for (const auto& s : ch->sends)
            c.sends.push_back({s.targetId == kNoOutput ? RoutingGraph::kMaster : s.targetId, s.sidechainOnly});
        m_channels.push_back(std::move(c));
    }

    m_plan = RoutingGraph::plan(m_channels, m_allTracks);
    for (const auto& p : m_plan.nodes) {
        const auto* ch = byId[p.id];
        Node n;
        n.id = p.id;
        n.role = roleOf(*ch);
        n.label = channelDisplayName(ch->id, ch->name);
        n.color = trackPaintARGB(paletteIndexToARGB(ch->trackColorIndex));
        n.column = p.column;
        n.x = static_cast<float>(p.column) * kColStride;
        n.y = p.row * kRowPitch;
        if (ch->routingPosition) {
            n.x = ch->routingPosition->x;
            n.y = ch->routingPosition->y;
            n.placed = true;
        }
        n.muted = ch->muted;
        n.soloed = ch->soloed;
        n.peakDb = std::max(ch->smoothedPeakL, ch->smoothedPeakR);
        m_nodes.push_back(n);

        const uint32_t out = ch->mainOutputId == kNoOutput ? RoutingGraph::kMaster : ch->mainOutputId;
        if (out != RoutingGraph::kMaster || ch->masterSendEnabled) m_edges.push_back({p.id, out, Edge::Output});
        for (const auto& s : ch->sends) {
            Edge e;
            e.source = p.id;
            e.target = s.targetId == kNoOutput ? RoutingGraph::kMaster : s.targetId;
            e.type = s.sidechainOnly ? Edge::Sidechain : Edge::Send;
            e.levelDb = gainToDb(s.gain);
            e.postFader = s.postFader;
            e.sendId = s.sendId;
            m_edges.push_back(e);
        }
    }
    for (uint32_t id : m_plan.direct) {
        const auto* ch = byId[id];
        m_direct.push_back({id, channelDisplayName(ch->id, ch->name), trackPaintARGB(paletteIndexToARGB(ch->trackColorIndex))});
    }
    // A box the layout places never lands on one the user placed: it goes to the first free row below.
    m_arranged = std::any_of(m_nodes.begin(), m_nodes.end(), [](const Node& n) { return n.placed; });
    if (m_arranged) {
        std::vector<const Node*> settled;
        for (const auto& n : m_nodes)
            if (n.placed) settled.push_back(&n);
        for (auto& n : m_nodes) {
            if (n.placed) continue;
            const auto taken = [&] {
                return std::any_of(settled.begin(), settled.end(), [&](const Node* o) {
                    return std::abs(o->x - n.x) < kNodeW + 16.0f && std::abs(o->y - n.y) < kNodeH + 12.0f;
                });
            };
            for (int tries = 0; tries < 512 && taken(); ++tries) n.y += kRowPitch;
            settled.push_back(&n);
        }
    }
    if (m_moving) { // the routing changed under a held box: it stays in the hand
        if (byId.count(m_pressId) && nodeById(m_pressId)) updateMove(m_dragMouse);
        else m_moving = false, m_pressId = 0;
    }
    if (m_nodes.empty()) m_viewMoved = false;
    if (m_selectedId != 0 && !byId.count(m_selectedId)) m_selectedId = 0;
    // The project can change under a held button (undo, Muse, a load): a press or wire on a track that went away ends.
    if (m_pressId != 0 && !byId.count(m_pressId)) m_pressId = 0;
    if (m_patching && !byId.count(m_patchSource)) m_patching = false;
    const auto gone = [&](const std::optional<Edge>& w) {
        return w && std::none_of(m_edges.begin(), m_edges.end(), [&](const Edge& e) { return sameWire(e, *w); });
    };
    if (gone(m_pressWire)) m_pressWire.reset();
    if (gone(m_patchWire)) m_patchWire.reset(), m_patching = false;
    if (m_patching) findRefused();
    else m_patchRefused.clear();
    m_trace = m_selectedId ? RoutingGraph::trace(m_channels, m_selectedId) : RoutingGraph::Trace{};
    m_lit.assign(m_nodes.size(), false);
    m_hoverNode = m_hoverEdge = m_hoverDirect = -1;
}

void UIRoutingMap::selectChannel(uint32_t id) {
    m_selectedId = id;
    m_trace = id ? RoutingGraph::trace(m_channels, id) : RoutingGraph::Trace{};
    repaint();
}

void UIRoutingMap::onUpdate(double deltaTime) {
    if (!m_viewModel) return;

    const int32_t vmSel = m_viewModel->getSelectedChannelId();
    const size_t sig = routingSignature();
    if (sig != m_signature) {
        m_signature = sig;
        rebuildGraph();
        // A view nobody moved follows the graph as it grows, so nothing new hides behind the rail.
        if (!m_viewMoved && !m_moving && !m_patching && !m_panning) m_fitPending = true;
        repaint();
    }
    if (vmSel != m_lastVmSelection) {
        m_lastVmSelection = vmSel;
        selectChannel(vmSel > 0 ? static_cast<uint32_t>(vmSel) : 0);
    }
    closeStrayGainEntry();
    refreshLiveState();
    scrollAtEdge(static_cast<float>(deltaTime));

    if (m_signalFlow) {
        bool any = false;
        for (bool l : m_lit) any |= l;
        if (any) {
            m_flowPhase = std::fmod(m_flowPhase + static_cast<float>(deltaTime) * 0.8f, 1.0f);
            repaint();
        }
    }
    if (m_fitPending && !getBounds().isEmpty()) {
        fitToView();
        repaint();
    }
}

void UIRoutingMap::refreshLiveState() {
    if (!m_viewModel) return;
    bool changed = false;
    if (m_lit.size() != m_nodes.size()) m_lit.assign(m_nodes.size(), false);
    for (size_t i = 0; i < m_nodes.size(); ++i) {
        auto& n = m_nodes[i];
        const auto* ch = m_viewModel->getChannelById(n.id);
        if (!ch) continue;
        n.peakDb = std::max(ch->smoothedPeakL, ch->smoothedPeakR);
        const bool lit = n.peakDb > -60.0f && !ch->muted;
        if (lit != m_lit[i] || n.muted != ch->muted || n.soloed != ch->soloed) changed = true;
        m_lit[i] = lit;
        n.muted = ch->muted;
        n.soloed = ch->soloed;
    }
    if (const auto* m = m_viewModel->getMaster()) {
        if (std::abs(m->smoothedPeakL - m_masterPeakL) > 0.5f || std::abs(m->smoothedPeakR - m_masterPeakR) > 0.5f) {
            m_masterPeakL = m->smoothedPeakL;
            m_masterPeakR = m->smoothedPeakR;
            changed = true;
        }
    }
    if (changed) repaint();
}

// ---------------------------------------------------------------------------------------------------------------
// Geometry and camera

UIRoutingMap::Geometry UIRoutingMap::geometry() const {
    const NUIRect b = getBounds();
    Geometry g;
    g.header = {b.x, b.y, b.width, kHeaderH};
    const bool list = !m_allTracks && !m_direct.empty();
    g.list = {b.x, b.y + kHeaderH, list ? kListW : 0.0f, std::max(0.0f, b.height - kHeaderH)};
    const float cx = g.list.right();
    const float detailH = (m_selectedId != 0 && !m_patching) ? kDetailH : 0.0f;
    const float fullH = std::max(0.0f, b.bottom() - g.header.bottom());
    g.detail = {cx, b.bottom() - detailH, std::max(0.0f, b.right() - cx), detailH};
    g.canvas = {cx, g.header.bottom(), std::max(0.0f, b.right() - cx), std::max(0.0f, fullH - detailH)};
    g.rail = {g.canvas.right() - kRailInset - kRailW, g.canvas.y + 16.0f, kRailW,
              std::max(40.0f, g.canvas.height - 16.0f - 24.0f)};
    return g;
}

NUIRect UIRoutingMap::worldBounds() const {
    if (m_nodes.empty()) return {0.0f, 0.0f, kNodeW, kNodeH};
    float x0 = m_nodes[0].x, y0 = m_nodes[0].y, x1 = x0, y1 = y0;
    for (const auto& n : m_nodes) {
        x0 = std::min(x0, n.x);
        y0 = std::min(y0, n.y);
        x1 = std::max(x1, n.x);
        y1 = std::max(y1, n.y);
    }
    return {x0, y0, x1 - x0 + kNodeW, y1 - y0 + kNodeH};
}

void UIRoutingMap::fitToView() {
    m_fitPending = false;
    m_viewMoved = false;
    const Geometry g = geometry();
    m_cameraX = kOriginX;
    m_cameraY = kOriginY;
    m_zoom = 1.0f;
    if (m_nodes.empty()) return;
    const NUIRect w = worldBounds();
    const float availW = g.rail.x - g.canvas.x - kOriginX - 64.0f;
    const float availH = g.canvas.height - kOriginY - 48.0f;
    // Never below 65 %: names stay readable and the rest pans.
    if (availW > 0 && availH > 0)
        m_zoom = std::clamp(std::min({1.0f, availW / w.width, availH / w.height}), 0.65f, 1.0f);
    m_cameraX = kOriginX - w.x * m_zoom;
    m_cameraY = kOriginY - w.y * m_zoom;
}

void UIRoutingMap::clampCamera() {
    const Geometry g = geometry();
    const NUIRect w = worldBounds();
    // Keep at least 80 px of the graph on screen in each direction.
    const auto keep = [](float camera, float first, float last, float view, float zoom) {
        const float lo = 80.0f - last * zoom;
        return std::clamp(camera, lo, std::max(lo, std::max(80.0f, view - 80.0f) - first * zoom));
    };
    m_cameraX = keep(m_cameraX, w.x, w.right(), g.canvas.width, m_zoom);
    m_cameraY = keep(m_cameraY, w.y, w.bottom(), g.canvas.height, m_zoom);
}

void UIRoutingMap::reveal(uint32_t id) {
    const Node* n = nodeById(id);
    if (!n) return;
    const Geometry g = geometry();
    const NUIRect r = nodeRect(*n);
    const float left = g.canvas.x + 16.0f, right = g.rail.x - 24.0f, top = g.canvas.y + 16.0f, bottom = g.canvas.bottom() - 16.0f;
    const float dx = r.right() > right ? right - r.right() : 0.0f, dy = r.bottom() > bottom ? bottom - r.bottom() : 0.0f;
    m_cameraX += r.x + dx < left ? left - r.x : dx;
    m_cameraY += r.y + dy < top ? top - r.y : dy;
    repaint();
}

void UIRoutingMap::onResize(int width, int height) {
    NUIComponent::onResize(width, height);
    // A view the user moved to stays; one nobody touched is fitted to the new size.
    if (m_viewMoved) clampCamera();
    else m_fitPending = true;
}

NUIRect UIRoutingMap::boxRect(uint32_t channelId) const {
    const Node* n = nodeById(channelId);
    return n ? nodeRect(*n) : NUIRect{0, 0, 0, 0};
}

bool UIRoutingMap::wireEnds(const Edge& e, NUIPoint& a, NUIPoint& b) const {
    const Node* s = nodeById(e.source);
    if (!s) return false;
    a = outputPort(*s);
    if (e.target == RoutingGraph::kMaster) {
        b = {geometry().rail.x, railPortY(a.y)};
        return true;
    }
    const Node* t = nodeById(e.target);
    if (!t) return false;
    b = e.type == Edge::Sidechain ? sidechainPort(*t) : inputPort(*t);
    return true;
}

std::optional<NUIPoint> UIRoutingMap::wireMiddle(uint32_t source, uint32_t target) const {
    NUIPoint a, b;
    for (const auto& e : m_edges)
        if (e.source == source && e.target == target && wireEnds(e, a, b))
            return wirePoints(a, b, e.type == Edge::Sidechain)[kWireSteps / 2];
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------------------------
// Arranging

void UIRoutingMap::beginMove(const NUIPoint& p) {
    const auto it = std::find_if(m_nodes.begin(), m_nodes.end(), [this](const Node& n) { return n.id == m_pressId; });
    if (it == m_nodes.end()) return;
    const Geometry g = geometry();
    m_moving = true;
    m_edgeArmed = false;
    m_moveStart = {it->x, it->y};
    m_moveGrab = {(m_pressPos.x - g.canvas.x - m_cameraX) / m_zoom - it->x, (m_pressPos.y - g.canvas.y - m_cameraY) / m_zoom - it->y};
    // The held box is drawn over the others.
    m_lit.resize(m_nodes.size(), false);
    const auto i = it - m_nodes.begin();
    std::rotate(it, it + 1, m_nodes.end());
    std::rotate(m_lit.begin() + i, m_lit.begin() + i + 1, m_lit.end());
    m_hoverNode = static_cast<int>(m_nodes.size()) - 1;
    updateMove(p);
}

void UIRoutingMap::updateMove(const NUIPoint& p) {
    m_dragMouse = p;
    const Geometry g = geometry();
    const auto settle = [](float v) { return std::clamp(std::round(v / kSnap) * kSnap, -kWorldLimit, kWorldLimit); };
    for (auto& n : m_nodes)
        if (n.id == m_pressId) {
            n.x = settle((p.x - g.canvas.x - m_cameraX) / m_zoom - m_moveGrab.x);
            n.y = settle((p.y - g.canvas.y - m_cameraY) / m_zoom - m_moveGrab.y);
        }
    repaint();
}

void UIRoutingMap::commitMove() {
    m_moving = false;
    m_viewMoved = true;
    m_beforeTidy.clear();
    if (!m_viewModel) return;
    // Placing one box settles them all: from here on, nothing on the graph moves unless the user moves it.
    std::vector<Aestra::MixerViewModel::RoutingPlacement> boxes;
    for (const auto& n : m_nodes) boxes.push_back({n.id, Aestra::Audio::MixerChannel::RoutingPosition{n.x, n.y}});
    m_viewModel->arrangeRouting(boxes);
    m_signature = 0;
    repaint();
}

void UIRoutingMap::letGo() {
    cancelGain();
    m_gainEntry.commit();
    if (m_moving) cancelMove();
    m_patching = m_panning = m_searchOpen = false;
    m_patchWire.reset();
    m_patchRefused.clear();
    m_search.clear();
    setFocused(false);
}

void UIRoutingMap::cancelMove() {
    for (auto& n : m_nodes)
        if (n.id == m_pressId) n.x = m_moveStart.x, n.y = m_moveStart.y;
    m_moving = false;
    m_pressId = 0;
    repaint();
}

std::vector<std::pair<uint32_t, NUIPoint>> UIRoutingMap::placedBoxes() const {
    std::vector<std::pair<uint32_t, NUIPoint>> boxes;
    if (!m_viewModel) return boxes;
    for (size_t i = 0; i < m_viewModel->getChannelCount(); ++i)
        if (const auto* ch = m_viewModel->getChannelByIndex(i); ch && ch->routingPosition)
            boxes.push_back({ch->id, {ch->routingPosition->x, ch->routingPosition->y}});
    return boxes;
}

void UIRoutingMap::tidyUp() {
    auto placed = placedBoxes();
    if (placed.empty() || !m_viewModel) return;
    std::vector<Aestra::MixerViewModel::RoutingPlacement> boxes;
    for (const auto& box : placed) boxes.push_back({box.first, std::nullopt});
    m_viewModel->arrangeRouting(boxes);
    m_beforeTidy = std::move(placed);
    m_signature = 0;
    m_fitPending = true;
    repaint();
}

void UIRoutingMap::scrollAtEdge(float seconds) {
    if (!m_moving && !m_patching) {
        m_edgeArmed = false;
        return;
    }
    const NUIRect c = geometry().canvas;
    const NUIPoint p = m_dragMouse;
    const NUIRect inner{c.x + kEdgeZone, c.y + kEdgeZone, c.width - 2 * kEdgeZone, c.height - 2 * kEdgeZone};
    if (inner.contains(p)) {
        m_edgeArmed = true; // a drag that starts at the edge does not run off before it has gone anywhere
        return;
    }
    if (!m_edgeArmed || inner.width <= 0 || inner.height <= 0) return;
    if (m_patching && (!c.contains(p) || overRail(p))) return; // over the list or the rail the wire has arrived
    const auto push = [](float before, float after) {
        return (std::clamp(before, 0.0f, kEdgeZone) - std::clamp(after, 0.0f, kEdgeZone)) / kEdgeZone;
    };
    const float x0 = m_cameraX, y0 = m_cameraY;
    m_cameraX += push(inner.x - p.x, p.x - inner.right()) * kEdgeSpeed * seconds;
    m_cameraY += push(inner.y - p.y, p.y - inner.bottom()) * kEdgeSpeed * seconds;
    clampCamera();
    if (m_cameraX == x0 && m_cameraY == y0) return;
    m_viewMoved = true;
    if (m_moving) updateMove(p);
    else if (const Node* s = nodeById(m_patchSource)) m_patchStartScreen = outputPort(*s);
    repaint();
}

void UIRoutingMap::updateCursor(const NUIPoint& p) {
    if (!m_platformBridge) return;
    const Geometry g = geometry();
    std::optional<NUICursorStyle> style;
    if (m_gainDrag || (!m_moving && !m_panning && !m_patching && gainAt(p))) style = m_cursorClaim.inside(NUICursorStyle::ResizeEW);
    else if (m_moving || m_panning || m_patching) style = m_cursorClaim.inside(NUICursorStyle::Grabbing);
    else if (g.canvas.contains(p) && !overRail(p))
        style = m_cursorClaim.inside(hitOutputPort(p) >= 0 ? NUICursorStyle::Crosshair : NUICursorStyle::Grab);
    else style = m_cursorClaim.outside();
    if (style) m_platformBridge->setCursorStyle(*style);
}

void UIRoutingMap::onMouseLeave() {
    if (m_platformBridge && !m_moving && !m_panning && !m_patching && !m_gainDrag)
        if (const auto style = m_cursorClaim.outside()) m_platformBridge->setCursorStyle(*style);
    NUIComponent::onMouseLeave();
}

const UIRoutingMap::Node* UIRoutingMap::nodeById(uint32_t id) const {
    for (const auto& n : m_nodes)
        if (n.id == id) return &n;
    return nullptr;
}

NUIRect UIRoutingMap::nodeRect(const Node& n) const {
    const Geometry g = geometry();
    return {g.canvas.x + m_cameraX + n.x * m_zoom, g.canvas.y + m_cameraY + n.y * m_zoom, kNodeW * m_zoom,
            kNodeH * m_zoom};
}

NUIPoint UIRoutingMap::outputPort(const Node& n) const {
    const NUIRect r = nodeRect(n);
    return {r.right(), r.y + r.height * 0.5f};
}

NUIPoint UIRoutingMap::inputPort(const Node& n) const {
    const NUIRect r = nodeRect(n);
    return {r.x, r.y + r.height * 0.5f};
}

NUIPoint UIRoutingMap::sidechainPort(const Node& n) const {
    const NUIRect r = nodeRect(n);
    return {r.x + 25.0f * m_zoom, r.y};
}

float UIRoutingMap::railPortY(float y) const {
    const Geometry g = geometry();
    return std::clamp(y, g.rail.y + 12.0f, g.rail.bottom() - 12.0f);
}

int UIRoutingMap::hitNode(const NUIPoint& p) const {
    if (!geometry().canvas.contains(p)) return -1;
    if (const auto card = openCard(); card && card->rect.contains(p)) return card->node; // it lies over its neighbours
    for (int i = static_cast<int>(m_nodes.size()) - 1; i >= 0; --i)
        if (nodeRect(m_nodes[i]).contains(p)) return i;
    return -1;
}

int UIRoutingMap::hitOutputPort(const NUIPoint& p) const {
    if (!geometry().canvas.contains(p)) return -1;
    const auto card = openCard();
    const int only = card && card->rect.contains(p) ? card->node : -1; // no port behind the card answers
    for (int i = 0; i < static_cast<int>(m_nodes.size()); ++i) {
        if (only >= 0 && i != only) continue;
        const NUIPoint o = outputPort(m_nodes[i]);
        if (std::abs(p.x - o.x) <= kPortHit && std::abs(p.y - o.y) <= kPortHit) return i;
    }
    return -1;
}

int UIRoutingMap::hitDirect(const NUIPoint& p) const {
    const Geometry g = geometry();
    if (g.list.width <= 0 || !g.list.contains(p)) return -1;
    const float y0 = g.list.y + kListHeadH - m_listScroll;
    if (p.y < g.list.y + kListHeadH) return -1;
    const int i = static_cast<int>(std::floor((p.y - y0) / kListRowH));
    return (i >= 0 && i < static_cast<int>(m_direct.size())) ? i : -1;
}

int UIRoutingMap::hitEdge(const NUIPoint& p) const {
    const Geometry g = geometry();
    if (!g.canvas.contains(p)) return -1;
    int best = -1;
    float nearest = kWireHit;
    NUIPoint a, b;
    for (int i = 0; i < static_cast<int>(m_edges.size()); ++i) {
        if (!wireEnds(m_edges[i], a, b)) continue;
        const float d = wireDistance(wirePoints(a, b, m_edges[i].type == Edge::Sidechain), p);
        if (d < nearest) {
            nearest = d;
            best = i;
        }
    }
    return best;
}

bool UIRoutingMap::overRail(const NUIPoint& p) const {
    const NUIRect r = geometry().rail;
    return NUIRect{r.x - 12.0f, r.y, r.width + 24.0f, r.height}.contains(p);
}

bool UIRoutingMap::refuses(uint32_t id) const {
    return std::find(m_patchRefused.begin(), m_patchRefused.end(), id) != m_patchRefused.end();
}

// ---------------------------------------------------------------------------------------------------------------
// The opened card

std::optional<UIRoutingMap::Card> UIRoutingMap::openCard() const {
    if (m_zoom < 1.4f || m_patching || m_selectedId == 0 || !m_viewModel) return std::nullopt;
    const auto* ch = m_viewModel->getChannelById(m_selectedId);
    Card card;
    for (size_t i = 0; i < m_nodes.size(); ++i)
        if (m_nodes[i].id == m_selectedId) card.node = static_cast<int>(i);
    if (!ch || card.node < 0) return std::nullopt;
    size_t inserts = 0;
    for (const auto& ins : ch->inserts) inserts += !ins.isEmpty && !ins.name.empty();
    const NUIRect box = nodeRect(m_nodes[static_cast<size_t>(card.node)]);
    card.outputY = kCardHeadH + kCardLabelH + static_cast<float>(std::max<size_t>(1, inserts)) * kCardRowH;
    card.rect = {box.x, box.y, std::max(box.width, kCardMinW), card.outputY + kCardOutputH};
    card.outputY += box.y;
    card.bar = {card.rect.right() - 16.0f - kCardBarW, card.outputY + 38.0f, kCardBarW, 6.0f};
    card.gain = {card.bar.x - 82.0f, card.outputY + 27.0f, kCardBarW + 90.0f, 28.0f};
    return card;
}

NUIRect UIRoutingMap::gainRect() const {
    const auto card = openCard();
    return card ? card->gain : NUIRect{0, 0, 0, 0};
}

void UIRoutingMap::dragGain(const NUIMouseEvent& event) {
    auto& drag = *m_gainDrag;
    const NUIPoint& p = event.position;
    if (!drag.moved) { // a press that travels less is a click, which types
        drag.moved = std::abs(p.x - drag.last.x) + std::abs(p.y - drag.last.y) > kDragStart;
        if (drag.moved) drag.last = p;
        return;
    }
    // Right and up are louder. Shift is fine. The bottom of the bar is silence.
    const float travel = (p.x - drag.last.x) - (p.y - drag.last.y);
    drag.last = p;
    // Settled since the last move (saved, or undone): the drag goes on from the level there is now.
    if (drag.changed && m_viewModel && !m_viewModel->dragsLevel(drag.id, drag.sendId))
        drag.db = std::max(gainDb(drag.id, drag.sendId).value_or(drag.db), kBarFloorDb);
    const float before = drag.db;
    drag.db = std::clamp(drag.db + travel * ((event.modifiers & NUIModifiers::Shift) ? 0.05f : 0.25f), kBarFloorDb,
                         drag.sendId ? kSendTopDb : kFaderTopDb);
    if (drag.db == before) return; // a level below the bar's floor is not silenced by a move that went nowhere
    drag.changed = true;
    setGain(drag.id, drag.sendId, drag.db <= kBarFloorDb ? kFaderFloorDb : drag.db, true);
    repaint();
}

void UIRoutingMap::cancelGain() {
    if (!m_gainDrag) return;
    const GainDrag drag = *std::exchange(m_gainDrag, std::nullopt);
    // The mixer knows where the drag began: at the press, or at the last save if that came later.
    if (m_viewModel && m_viewModel->dragsLevel(drag.id, drag.sendId))
        drag.sendId ? m_viewModel->cancelSendLevel() : m_viewModel->cancelFader();
    repaint();
}

NUIRect UIRoutingMap::sendLevelRect(uint32_t channelId, uint64_t sendId) const {
    for (const auto& label : m_sendLabels)
        if (label.id == channelId && label.sendId == sendId) return label.rect;
    return {0, 0, 0, 0};
}

std::optional<UIRoutingMap::GainSpot> UIRoutingMap::gainAt(const NUIPoint& p) const {
    if (!geometry().canvas.contains(p) || overRail(p)) return std::nullopt;
    if (const auto card = openCard(); card && card->gain.contains(p)) return GainSpot{m_selectedId, 0, card->gain};
    if (hitNode(p) >= 0) return std::nullopt; // boxes lie over the labels
    for (const auto& label : m_sendLabels)
        if (label.rect.contains(p)) return label;
    return std::nullopt;
}

NUIRect UIRoutingMap::gainField(uint32_t id, uint64_t sendId) const {
    if (sendId == 0) {
        const auto card = m_selectedId == id ? openCard() : std::nullopt;
        return card ? NUIRect{card->gain.x, card->gain.y, 78.0f, card->gain.height} : NUIRect{0, 0, 0, 0};
    }
    const NUIRect label = sendLevelRect(id, sendId);
    if (label.isEmpty()) return label;
    return {label.x + label.width * 0.5f - 39.0f, label.y + label.height * 0.5f - 14.0f, 78.0f, 28.0f};
}

std::optional<float> UIRoutingMap::gainDb(uint32_t id, uint64_t sendId) const {
    const auto* ch = m_viewModel ? m_viewModel->getChannelById(id) : nullptr;
    if (!ch) return std::nullopt;
    if (sendId == 0) return ch->faderGainDb;
    for (const auto& s : ch->sends)
        if (s.sendId == sendId) return gainToDb(s.gain);
    return std::nullopt;
}

void UIRoutingMap::setGain(uint32_t id, uint64_t sendId, float db, bool preview) {
    if (!m_viewModel) return;
    if (sendId == 0) return preview ? m_viewModel->previewFader(id, db) : m_viewModel->setFader(id, db);
    const float gain = db <= kFaderFloorDb ? 0.0f : std::pow(10.0f, std::min(db, kSendTopDb) / 20.0f);
    if (preview) m_viewModel->previewSendLevel(id, sendId, gain);
    else m_viewModel->setSendLevel(id, sendId, gain);
}

void UIRoutingMap::typeGain(uint32_t id, uint64_t sendId) {
    const auto db = gainDb(id, sendId);
    const NUIRect field = gainField(id, sendId);
    if (!db || field.isEmpty()) return;
    m_gainEntryAt = field;
    m_gainEntryFor = {id, sendId, field};
    m_gainEntry.onCommit = [this, id, sendId](std::optional<float> typed) {
        setGain(id, sendId, typed.value_or(kFaderFloorDb), false);
    };
    m_gainEntry.open(*this, m_gainEntryAt, *db, kFaderFloorDb, m_accent);
}

void UIRoutingMap::closeStrayGainEntry() {
    if (!m_gainEntry.isOpen()) return;
    // The view moved, zoomed out or another track was picked: keep what was typed.
    const NUIRect at = gainField(m_gainEntryFor.id, m_gainEntryFor.sendId);
    if (std::abs(at.x - m_gainEntryAt.x) > 0.5f || std::abs(at.y - m_gainEntryAt.y) > 0.5f) m_gainEntry.commit();
}

// ---------------------------------------------------------------------------------------------------------------
// Patching

void UIRoutingMap::beginPatch(uint32_t source, const NUIPoint& from, const NUIPoint& mouse) {
    m_patching = true;
    m_patchSource = source;
    m_patchStartScreen = from;
    m_patchMouse = m_dragMouse = mouse;
    m_edgeArmed = false;
    findRefused();
    repaint();
}

void UIRoutingMap::findRefused() {
    m_patchRefused.clear();
    if (!m_viewModel) return;
    // Anything not offered as a destination would loop (the view model asks the engine's routing authority).
    std::unordered_set<uint32_t> ok;
    for (const auto& d : m_viewModel->getAvailableDestinations(m_patchSource)) ok.insert(d.id);
    for (const auto& c : m_channels)
        if (c.id != m_patchSource && !ok.count(c.id)) m_patchRefused.push_back(c.id);
}

uint32_t UIRoutingMap::patchTarget(const NUIPoint& mouse, bool& isMaster) const {
    isMaster = overRail(mouse);
    if (isMaster) return RoutingGraph::kMaster;
    uint32_t id = 0;
    if (const int i = hitNode(mouse); i >= 0) id = m_nodes[static_cast<size_t>(i)].id;
    else if (const int row = hitDirect(mouse); row >= 0) id = m_direct[static_cast<size_t>(row)].id;
    return id == 0 || id == m_patchSource ? kNoOutput : id;
}

void UIRoutingMap::finishPatch(const NUIPoint& mouse) {
    bool isMaster = false;
    const uint32_t target = patchTarget(mouse, isMaster);
    const uint32_t source = m_patchSource;
    const bool alt = (static_cast<int>(m_patchMods) & static_cast<int>(NUIModifiers::Alt)) != 0;
    const bool shift = (static_cast<int>(m_patchMods) & static_cast<int>(NUIModifiers::Shift)) != 0;
    const auto moved = std::exchange(m_patchWire, std::nullopt);
    m_patching = false;
    m_patchSource = 0;
    if (target != kNoOutput && !(target != RoutingGraph::kMaster && refuses(target))) {
        if (moved) { // an existing wire goes to its new box; a send may not go to Master
            if (moved->type == Edge::Output) {
                if (target != moved->target && m_onRerouteMain) m_onRerouteMain(source, target);
            } else if (!isMaster && target != moved->target && m_onRetargetSend) {
                m_onRetargetSend(source, moved->sendId, target);
            }
        } else if (isMaster || (!alt && !shift)) {
            if (m_onRerouteMain) m_onRerouteMain(source, target);
        } else if (m_onAddSend) {
            m_onAddSend(source, target, shift);
        }
        m_signature = 0; // rebuild from the new routing next frame
    }
    m_patchRefused.clear();
    repaint();
}

// ---------------------------------------------------------------------------------------------------------------
// Menus

void UIRoutingMap::showMenu(const NUIPoint& at) {
    // One at a time: closed menus do not pile up under the window. The old one is kept until the next, since a choice in
    // it can be what opens this one ("Route output to...").
    if (m_shownMenu) m_shownMenu->hide();
    NUIContextMenu::detach(m_shownMenu);
    std::swap(m_shownMenu, m_lastMenu);
    m_shownMenu = m_menu;
    NUIContextMenu::attachAndShow(this, m_menu, at);
}

void UIRoutingMap::openOutputMenu(const NUIPoint& at, uint32_t channelId) {
    if (!m_viewModel) return;
    const auto* ch = m_viewModel->getChannelById(channelId);
    RoutingDestinationMenu list;
    list.source = channelId;
    list.offerMaster = true;
    list.current = ch && ch->mainOutputId != kNoOutput ? ch->mainOutputId : RoutingGraph::kMaster;
    list.onPick = [this, channelId](uint32_t target) {
        if (m_onRerouteMain) m_onRerouteMain(channelId, target);
        m_signature = 0;
    };
    m_menu = list.build(*m_viewModel);
    showMenu(at);
}

void UIRoutingMap::openAddSendMenu(const NUIPoint& at, uint32_t channelId) {
    if (!m_viewModel) return;
    const auto to = [&](bool sidechain) {
        RoutingDestinationMenu list;
        list.source = channelId;
        list.onPick = [this, channelId, sidechain](uint32_t target) {
            if (m_onAddSend) m_onAddSend(channelId, target, sidechain);
            m_signature = 0;
        };
        return list.build(*m_viewModel);
    };
    m_menu = to(false);
    m_menu->addSeparator();
    m_menu->addSubmenu("Sidechain into", to(true));
    showMenu(at);
}

void UIRoutingMap::openBackgroundMenu(const NUIPoint& at) {
    m_menu = std::make_shared<NUIContextMenu>();
    m_menu->setCloseOnSelection(true);
    auto fit = std::make_shared<NUIContextMenuItem>("Fit to view");
    fit->setShortcut("F");
    fit->setOnClick([this]() {
        m_fitPending = true;
        repaint();
    });
    m_menu->addItem(fit);
    auto tidy = std::make_shared<NUIContextMenuItem>("Tidy up");
    tidy->setEnabled(!placedBoxes().empty());
    tidy->setOnClick([this]() { tidyUp(); });
    m_menu->addItem(tidy);
    if (!m_beforeTidy.empty())
        m_menu->addItem("Put my layout back", [this]() {
            std::vector<Aestra::MixerViewModel::RoutingPlacement> boxes;
            for (const auto& [id, p] : m_beforeTidy) boxes.push_back({id, Aestra::Audio::MixerChannel::RoutingPosition{p.x, p.y}});
            m_beforeTidy.clear();
            if (m_viewModel) m_viewModel->arrangeRouting(boxes);
            m_signature = 0;
            m_fitPending = true;
            repaint();
        });
    showMenu(at);
}

void UIRoutingMap::openSendMenu(const NUIPoint& at, uint32_t channelId, uint64_t sendId) {
    m_menu = std::make_shared<NUIContextMenu>();
    m_menu->setCloseOnSelection(true);
    auto level = std::make_shared<NUIContextMenu>();
    static const float kLevels[] = {-144.0f, -24.0f, -12.0f, -6.0f, 0.0f, 6.0f};
    static const char* kNames[] = {"-inf dB", "-24 dB", "-12 dB", "-6 dB", "0 dB", "+6 dB"};
    for (size_t i = 0; i < 6; ++i) {
        const float db = kLevels[i];
        level->addItem(kNames[i], [this, channelId, sendId, db]() {
            if (m_onEditSendLevel) m_onEditSendLevel(channelId, sendId, db);
            m_signature = 0;
        });
    }
    m_menu->addSubmenu("Set level", level);
    m_menu->addSeparator();
    auto remove = std::make_shared<NUIContextMenuItem>("Delete send");
    remove->setDestructive(true);
    remove->setOnClick([this, channelId, sendId]() {
        if (m_onRemoveSend) m_onRemoveSend(channelId, sendId);
        m_signature = 0;
    });
    m_menu->addItem(remove);
    showMenu(at);
}

void UIRoutingMap::openNodeMenu(const NUIPoint& at, uint32_t channelId) {
    m_menu = std::make_shared<NUIContextMenu>();
    m_menu->setCloseOnSelection(true);
    m_menu->addItem("Solo", [this, channelId]() {
        if (m_onNodeSoloToggle) m_onNodeSoloToggle(channelId);
    });
    m_menu->addItem("Mute", [this, channelId]() {
        if (m_onNodeMuteToggle) m_onNodeMuteToggle(channelId);
    });
    m_menu->addSeparator();
    m_menu->addItem("Route output to...", [this, channelId, at]() { openOutputMenu(at, channelId); });
    m_menu->addItem("Add a Send...", [this, channelId, at]() { openAddSendMenu(at, channelId); });
    showMenu(at);
}

// ---------------------------------------------------------------------------------------------------------------
// Input

bool UIRoutingMap::onMouseEvent(const NUIMouseEvent& event) {
    const NUIPoint& p = event.position;
    if (m_gainEntry.isOpen()) {
        if (m_gainEntry.onMouseEvent(event)) return true;
        if (event.type == NUIMouseEventType::Scroll) m_gainEntry.commit();
    }
    if (m_gainDrag) { // a level is held: it owns the pointer until it is let go
        if (event.type == NUIMouseEventType::Move) {
            dragGain(event);
        } else if (event.pressed && event.button == NUIMouseButton::Right) {
            cancelGain();
        } else if (event.released && event.button == NUIMouseButton::Left) {
            const GainDrag drag = *std::exchange(m_gainDrag, std::nullopt);
            if (!drag.moved) typeGain(drag.id, drag.sendId);
            else if (drag.changed && m_viewModel && m_viewModel->dragsLevel(drag.id, drag.sendId)) // not undone meanwhile
                setGain(drag.id, drag.sendId, drag.db <= kBarFloorDb ? kFaderFloorDb : drag.db, false);
            updateCursor(p);
            repaint();
        }
        return true;
    }
    if (!getBounds().contains(p) && !m_patching && !m_panning && m_pressId == 0 && !m_pressWire) return false; // a press owns its release
    if (event.pressed && !isFocused()) setFocused(true); // so F fits, and Escape puts back what is held
    const Geometry g = geometry();
    const bool left = event.button == NUIMouseButton::Left;

    if ((event.type == NUIMouseEventType::Move && !m_moving && !m_panning) || event.pressed) {
        const int hn = hitNode(p);
        const int hd = hitDirect(p);
        auto level = m_patching ? std::nullopt : gainAt(p);
        const int he = hn < 0 && !level ? hitEdge(p) : -1;
        if (level.has_value() != m_gainHover.has_value() ||
            (level && (level->id != m_gainHover->id || level->sendId != m_gainHover->sendId)))
            repaint();
        m_gainHover = level;
        showHints(event, {{m_buttons[0], "Only channels with their own routing"},
                          {m_buttons[1], "Every channel"},
                          {m_buttons[2], "Signal flow\nWires move while sound goes through"},
                          {m_buttons[3], "Find a channel"},
                          {m_buttons[4], "Close (Esc)"},
                          {g.detail.height > 0 ? m_outputBox : NUIRect{}, "Where this channel goes"},
                          {level ? level->rect : NUIRect{},
                           level && level->sendId ? "Send level\nDrag it, or click to type" : "Gain\nDrag it, or click to type"}});
        int hb = -1;
        for (int i = 0; i < 5; ++i)
            if (m_buttons[i].contains(p)) hb = i;
        if (hn != m_hoverNode || hd != m_hoverDirect || he != m_hoverEdge || hb != m_hoverButton) {
            m_hoverNode = hn;
            m_hoverDirect = hd;
            m_hoverEdge = he;
            m_hoverButton = hb;
            repaint();
        }
    }

    if (event.type == NUIMouseEventType::Move) {
        updateCursor(p);
        if (m_patching) {
            m_patchMouse = m_dragMouse = p;
            m_patchMods = event.modifiers;
            repaint();
            return true;
        }
        if (m_moving) {
            updateMove(p);
            return true;
        }
        const bool travelled = std::abs(p.x - m_pressPos.x) + std::abs(p.y - m_pressPos.y) > kDragStart;
        if (m_pressId != 0 && m_pressOnNode) {
            if (travelled) beginMove(p);
            return true;
        }
        if (m_pressWire) {
            if (travelled) { // pull the wire off its box
                const Edge wire = *m_pressWire;
                m_pressWire.reset();
                if (const Node* from = nodeById(wire.source)) {
                    m_patchWire = wire;
                    beginPatch(wire.source, outputPort(*from), p);
                }
            }
            return true;
        }
        if (m_pressId != 0 && !m_pressOnNode) {
            // A press on a Direct row turns into a patch once it moves.
            if (travelled) {
                const uint32_t id = m_pressId;
                m_pressId = 0;
                beginPatch(id, {g.list.right() - 8.0f, m_pressPos.y}, p);
                m_patchMods = event.modifiers;
            }
            return true;
        }
        if (m_panning) {
            m_cameraX = m_panCamX + (p.x - m_panStart.x);
            m_cameraY = m_panCamY + (p.y - m_panStart.y);
            m_viewMoved = true;
            clampCamera();
            repaint();
            return true;
        }
        return false;
    }

    if (event.type == NUIMouseEventType::Scroll) {
        if (g.list.contains(p)) {
            const float content = static_cast<float>(m_direct.size()) * kListRowH;
            const float view = g.list.height - kListHeadH;
            m_listScroll = std::clamp(m_listScroll - event.wheelDelta * kWheelNotchPx, 0.0f, std::max(0.0f, content - view));
            repaint();
            return true;
        }
        if (g.canvas.contains(p) && (static_cast<int>(event.modifiers) & static_cast<int>(NUIModifiers::Shift)) != 0) {
            m_cameraX += event.wheelDelta * kWheelNotchPx;
            m_viewMoved = true;
            clampCamera();
            repaint();
            return true;
        }
        if (g.canvas.contains(p)) {
            m_viewMoved = true;
            const float old = m_zoom;
            m_zoom = std::clamp(m_zoom * (1.0f + event.wheelDelta * 0.08f), 0.35f, 2.0f);
            const float wx = (p.x - g.canvas.x - m_cameraX) / old;
            const float wy = (p.y - g.canvas.y - m_cameraY) / old;
            m_cameraX = p.x - g.canvas.x - wx * m_zoom;
            m_cameraY = p.y - g.canvas.y - wy * m_zoom;
            clampCamera();
            repaint();
            return true;
        }
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Right) {
        if (m_moving) {
            cancelMove();
            return true;
        }
        if (m_patching) {
            m_patching = false;
            m_patchWire.reset();
            m_patchRefused.clear();
            repaint();
            return true;
        }
        for (const auto& [rect, sendId] : m_sendRows)
            if (g.detail.height > 0 && rect.contains(p)) {
                openSendMenu(p, m_selectedId, sendId);
                return true;
            }
        if (m_gainHover && m_gainHover->sendId) {
            openSendMenu(p, m_gainHover->id, m_gainHover->sendId);
            return true;
        }
        if (m_hoverNode >= 0) {
            openNodeMenu(p, m_nodes[m_hoverNode].id);
            return true;
        }
        if (m_hoverEdge >= 0) {
            const Edge& e = m_edges[m_hoverEdge];
            if (e.type == Edge::Output) openOutputMenu(p, e.source);
            else openSendMenu(p, e.source, e.sendId);
            return true;
        }
        if (g.canvas.contains(p) && !overRail(p)) openBackgroundMenu(p);
        return true;
    }

    const auto startPan = [&](NUIMouseButton button) {
        m_panning = true;
        m_panButton = button;
        m_panStart = p;
        m_panCamX = m_cameraX;
        m_panCamY = m_cameraY;
        updateCursor(p);
    };
    if (event.pressed && event.button == NUIMouseButton::Middle) {
        if (g.canvas.contains(p) && !m_moving && !m_patching && !m_panning) startPan(NUIMouseButton::Middle);
        return true;
    }
    if (event.released && event.button == NUIMouseButton::Middle && m_panning && m_panButton == NUIMouseButton::Middle) {
        m_panning = false;
        updateCursor(p);
        return true;
    }

    if (event.pressed && left) {
        switch (m_hoverButton) {
        case 0: setShowAllTracks(false); return true;
        case 1: setShowAllTracks(true); return true;
        case 2: m_signalFlow = !m_signalFlow; repaint(); return true;
        case 3:
            m_searchOpen = !m_searchOpen;
            m_search.clear();
            if (m_searchOpen) setFocused(true);
            repaint();
            return true;
        case 4:
            if (m_onCollapse) m_onCollapse();
            return true;
        default: break;
        }
        if (g.header.contains(p)) return true;
        if (g.detail.height > 0 && g.detail.contains(p)) {
            if (m_outputBox.contains(p)) openOutputMenu({m_outputBox.x, m_outputBox.bottom()}, m_selectedId);
            else if (m_addSendRect.contains(p)) openAddSendMenu({m_addSendRect.x, m_addSendRect.bottom()}, m_selectedId);
            else
                for (const auto& [rect, sendId] : m_sendRows)
                    if (rect.contains(p)) openSendMenu(p, m_selectedId, sendId);
            return true;
        }
        if (m_hoverDirect >= 0) {
            m_pressId = m_direct[static_cast<size_t>(m_hoverDirect)].id;
            m_pressOnNode = false;
            m_pressPos = p;
            return true;
        }
        if (m_gainHover) {
            const float db = gainDb(m_gainHover->id, m_gainHover->sendId).value_or(0.0f);
            m_gainDrag = GainDrag{m_gainHover->id, m_gainHover->sendId, std::max(db, kBarFloorDb), false, false, p};
            return true;
        }
        const int port = hitOutputPort(p);
        if (port >= 0) {
            beginPatch(m_nodes[port].id, outputPort(m_nodes[port]), p);
            m_patchMods = event.modifiers;
            return true;
        }
        if (m_hoverNode >= 0) {
            if ((static_cast<int>(event.modifiers) & static_cast<int>(NUIModifiers::Shift)) != 0) {
                if (m_onNodeSoloToggle) m_onNodeSoloToggle(m_nodes[m_hoverNode].id);
                return true;
            }
            m_pressId = m_nodes[static_cast<size_t>(m_hoverNode)].id;
            m_pressOnNode = true;
            m_pressPos = p;
            return true;
        }
        if (m_hoverEdge >= 0 && !overRail(p)) {
            m_pressWire = m_edges[static_cast<size_t>(m_hoverEdge)];
            m_pressPos = p;
            return true;
        }
        if (g.canvas.contains(p) && !m_panning) startPan(NUIMouseButton::Left);
        return true;
    }

    if (event.released && left) {
        if (m_patching) {
            m_patchMods = event.modifiers;
            finishPatch(p);
            updateCursor(p);
            return true;
        }
        if (m_moving) {
            m_pressId = 0;
            commitMove();
            updateCursor(p);
            return true;
        }
        if (m_pressWire) { // a click on a wire picks the channel it leaves
            const uint32_t id = m_pressWire->source;
            m_pressWire.reset();
            if (!getBounds().contains(p)) return true;
            selectChannel(id);
            if (m_onNodeSelected) m_onNodeSelected(id);
            return true;
        }
        if (m_pressId != 0) {
            const uint32_t id = m_pressId;
            m_pressId = 0;
            if (!getBounds().contains(p)) return true; // let go somewhere else: not a pick
            selectChannel(id);
            reveal(id); // the strip that opens at the bottom must not cover what was picked
            if (m_onNodeSelected) m_onNodeSelected(id);
            return true;
        }
        if (m_panning && m_panButton == NUIMouseButton::Left) {
            m_panning = false;
            updateCursor(p);
            if (std::abs(p.x - m_panStart.x) + std::abs(p.y - m_panStart.y) < 4.0f) selectChannel(0);
            return true;
        }
    }
    return getBounds().contains(p);
}

bool UIRoutingMap::onKeyEvent(const NUIKeyEvent& event) {
    if (m_patching) {
        // Holding or letting go of Alt / Shift changes what the drop will do; show it at once.
        m_patchMods = event.modifiers;
        repaint();
    }
    if (!event.pressed || !isVisible()) return false;
    if (m_gainEntry.isOpen()) return m_gainEntry.onKeyEvent(event);

    if (m_searchOpen) {
        if (event.keyCode == NUIKeyCode::Escape) {
            m_searchOpen = false;
            m_search.clear();
            repaint();
            return true;
        }
        if (event.keyCode == NUIKeyCode::Backspace) {
            if (!m_search.empty()) m_search.pop_back();
            repaint();
            return true;
        }
        if (event.keyCode == NUIKeyCode::Enter) {
            const std::string q = lower(m_search);
            for (const auto& n : m_nodes)
                if (!q.empty() && lower(n.label).find(q) != std::string::npos) {
                    const uint32_t id = n.id;
                    selectChannel(id);
                    reveal(id);
                    m_viewMoved = true;
                    if (m_onNodeSelected) m_onNodeSelected(id);
                    break;
                }
            m_searchOpen = false;
            m_search.clear();
            repaint();
            return true;
        }
        if (event.character >= 32 && event.character < 127) {
            m_search.push_back(event.character);
            repaint();
            return true;
        }
        // The letter itself arrives as a character. Its key must not go on to the app: R records, Space plays.
        return !(event.modifiers & NUIModifiers::Ctrl);
    }

    if (event.keyCode == NUIKeyCode::Escape) {
        if (m_gainDrag) {
            cancelGain();
            return true;
        }
        if (m_moving) {
            cancelMove();
            return true;
        }
        if (m_patching) {
            m_patching = false;
            m_patchWire.reset();
            m_patchRefused.clear();
            repaint();
            return true;
        }
        if (m_selectedId != 0) {
            selectChannel(0);
            return true;
        }
        if (m_onCollapse) m_onCollapse();
        return true;
    }
    if (event.keyCode == NUIKeyCode::F && !(event.modifiers & NUIModifiers::Ctrl)) {
        m_fitPending = true;
        repaint();
        return true;
    }
    return false;
}

} // namespace AestraUI
