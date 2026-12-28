// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SPEC 3 section 1.1: each floating panel is Floating or Docked, and Contextual or Keep Open.
// Kept out of AestraContent.cpp, which is at its size pin.
#include "AestraContent.h"
#include "TakesPanel.h"

#include "../AestraUI/Widgets/PanelModeMenu.h"
#include "../AestraUI/Widgets/PluginUIController.h"
#include "FloatingPanelDescriptors.h"
#include "PanelPlacement.h"
#include "UISurfaceResolution.h"
#include "Panels/ArsenalPanel.h"
#include "Panels/WindowPanel.h"

#include <algorithm>

using namespace Aestra;

namespace {
const Content::FloatingPanelGeometry* specFor(Audio::ViewType view) {
    for (const auto& g : Content::kFloatingPanelGeometry)
        if (g.view == view)
            return &g;
    return nullptr;
}
} // namespace

AestraUI::PanelMode AestraContent::panelMode(Audio::ViewType view) const {
    const auto* spec = specFor(view);
    return spec ? readPanelMode(surfaceStore(), spec->storeKey, /*isPluginEditor=*/false) : defaultPanelMode(false);
}

void AestraContent::toggleTakesPanel() {
    if (!m_takesPanel)
        return;
    bool show = !m_takesPanel->isVisible();
    m_takesPanel->setVisible(show);
    if (show) {
        applyPanelPreference(Audio::ViewType::Takes);
        m_takesPanel->bringToFrontPriority();
        m_takesPanel->refreshTakes();
    }
    onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
}

void AestraContent::applyPanelMode(Audio::ViewType view) {
    auto panel = panelForView(view);
    if (!panel)
        return;
    const AestraUI::PanelMode mode = panelMode(view);
    panel->setLocked(mode.docked);
    panel->setContextual(!mode.keepOpen);
}

void AestraContent::wireEditorMode() {
    if (!m_pluginController)
        return;
    m_pluginController->setEditorModeProvider(
        [this]() { return readPanelMode(surfaceStore(), kPluginEditorsModeKey, /*isPluginEditor=*/true); },
        [this](const AestraUI::PanelMode& next) { writePanelMode(surfaceStore(), kPluginEditorsModeKey, next); });
    wirePluginPresets(); // every plugin window also gets the preset bar
}

void AestraContent::wirePanelMode(const std::shared_ptr<Audio::WindowPanel>& panel, Audio::ViewType view) {
    panel->setOnMenuRequested([this, view](const AestraUI::NUIPoint& at) { showPanelMenu(view, at); });
    panel->setOnOutsidePress([this, view]() { noteOutsidePress(view); });
    applyPanelMode(view);
    if (view == Audio::ViewType::Sequencer)
        if (auto arsenal = std::dynamic_pointer_cast<Audio::ArsenalPanel>(panel))
            arsenal->setOnPlaceInTimeline([this](Audio::PatternID id) { placePatternInTimeline(id); });
}

void AestraContent::showPanelMenu(Audio::ViewType view, const AestraUI::NUIPoint& at) {
    const auto* spec = specFor(view);
    if (!spec || !m_overlayLayer)
        return;
    AestraUI::PanelModeMenuActions actions;
    actions.setMode = [this, view, key = std::string(spec->storeKey)](AestraUI::PanelMode next) {
        writePanelMode(surfaceStore(), key, next);
        applyPanelMode(view);
    };
    actions.resetPosition = [this, view, spec]() {
        savePanelPreference(view, defaultSurfacePreference(spec->defaultWidth, spec->defaultHeight,
                                                           spec->defaultAnchorX, spec->defaultAnchorY, spec->defaultMaximized));
        applyPanelPreference(view);
        setDirty(true);
    };
    auto menu = AestraUI::buildPanelModeMenu(panelMode(view), std::move(actions));
    menu->setOnHide([this, weak = std::weak_ptr<AestraUI::NUIContextMenu>(menu)]() {
        if (auto shown = weak.lock(); shown && m_overlayLayer)
            m_overlayLayer->removeChild(shown);
    });
    menu->setAlwaysOnTop(true); // above plugin windows, which are always-on-top in this layer (owner, 13 Dec 2026)
    m_overlayLayer->addChild(menu);
    menu->showAt(at);
}

// A contextual panel sees EVERY left press (the overlay forwards them all), including the click on its own
// toggle button in the transport. So it only notes the press; closeContextualPanels() decides a frame
// later, after whatever the press did (opening or closing a view) has happened.
void AestraContent::noteOutsidePress(Audio::ViewType view) {
    if (m_outsidePressViews.empty())
        m_outsidePressSerial = m_viewChangeSerial;
    if (std::find(m_outsidePressViews.begin(), m_outsidePressViews.end(), view) == m_outsidePressViews.end())
        m_outsidePressViews.push_back(view);
}

void AestraContent::closeContextualPanels() {
    if (m_outsidePressViews.empty())
        return;
    const auto noted = std::move(m_outsidePressViews);
    m_outsidePressViews.clear();
    const auto toClose = contextualViewsToClose(noted, m_viewChangeSerial != m_outsidePressSerial, [this](Audio::ViewType view) {
        auto panel = panelForView(view);
        return panel && panel->isVisible() && panel->isContextual();
    });
    for (const auto view : toClose)
        setViewOpen(view, false);
}

// A panel button, F-key or open request on a panel that is open but under another one raises it instead of closing
// it (owner report, 2026-10-18: the Arsenal button closed an Arsenal that sat behind the piano roll). Only a panel
// nothing overlaps from above counts as in front, so the button still closes the panel you are looking at.
bool AestraContent::isCovered(Audio::ViewType view) {
    auto panel = panelForView(view);
    if (!panel || !panel->isVisible() || !m_overlayLayer)
        return false;
    const auto& layer = m_overlayLayer->getChildren();
    auto it = std::find(layer.begin(), layer.end(), std::static_pointer_cast<AestraUI::NUIComponent>(panel));
    if (it == layer.end())
        return false;
    return std::any_of(std::next(it), layer.end(), [&panel](const auto& above) {
        return std::dynamic_pointer_cast<Audio::WindowPanel>(above) && above->isVisible() &&
               above->getBounds().intersects(panel->getBounds());
    });
}

bool AestraContent::raiseIfCovered(Audio::ViewType view) {
    if (!isCovered(view))
        return false;
    ++m_viewChangeSerial; // a raise is a view change: the button press must not then close a contextual panel
    panelForView(view)->bringToFrontPriority();
    setDirty(true);
    return true;
}

// The transport's panel keys show Closed / Covered / Front. Polled per frame because the stacking changes from
// places that never call back here: a press raises its own panel, and bringToFrontPriority() drains after the
// event dispatch. The transport only redraws when a presence actually changes, so an idle app stays idle.
void AestraContent::syncPanelPresence() {
    if (!m_transportBar)
        return;
    const auto presence = [this](Audio::ViewType view, bool open) {
        return WorkspaceFocusModel::panelPresence(open, isCovered(view));
    };
    m_transportBar->setViewPresence(Audio::ViewType::Mixer, presence(Audio::ViewType::Mixer, m_viewState.mixerOpen));
    m_transportBar->setViewPresence(Audio::ViewType::PianoRoll,
                                    presence(Audio::ViewType::PianoRoll, m_viewState.pianoRollOpen));
    m_transportBar->setViewPresence(Audio::ViewType::Sequencer,
                                    presence(Audio::ViewType::Sequencer, m_viewState.sequencerOpen));
}

void AestraContent::gatherPanels() {
    for (const auto& g : Content::kFloatingPanelGeometry) {
        auto panel = panelForView(g.view);
        if (panel && panel->isVisible())
            applyPanelPreference(g.view);
    }
    if (m_pluginController)
        m_pluginController->gatherEditors();
    setDirty(true);
}

void AestraContent::resetPanelPositions() {
    for (const auto& g : Content::kFloatingPanelGeometry) {
        savePanelPreference(g.view, defaultSurfacePreference(g.defaultWidth, g.defaultHeight, g.defaultAnchorX,
                                                             g.defaultAnchorY, g.defaultMaximized));
        if (auto panel = panelForView(g.view); panel && panel->isVisible())
            applyPanelPreference(g.view);
    }
    if (m_pluginController)
        m_pluginController->resetEditorPositions();
    setDirty(true);
}

bool AestraContent::placeFullWindowPanel(Audio::WindowPanel& panel) {
    if (!panel.isFullWindow()) return false;
    // Owner, 31 Oct: under the transport, so play, stop, record and the position stay where the hand expects them;
    // and over the browser. The browser keeps its state underneath and is there as it was when the editor closes.
    // (A panel that uses the browser should not take this mode; bound it beside the browser like the mixer.)
    const AestraUI::NUIRect whole = computeSafeRect();
    const AestraUI::NUIRect now = panel.getBounds();
    if (now.x != whole.x || now.y != whole.y || now.width != whole.width || now.height != whole.height)
        panel.setBounds(whole);
    return true;
}

void AestraContent::chooseWorkspace(ViewFocus newFocus) {
    // Read before the switch moves anything (WorkspaceFocusModel::panelOpenForTabClick has the rule).
    const auto open = [this, newFocus](Audio::ViewType view) {
        const auto state = getViewOpenState(view);
        return WorkspaceFocusModel::panelOpenForTabClick(newFocus, state.visible, state.requestedOpen);
    };
    const bool pianoRollOpen = open(Audio::ViewType::PianoRoll);
    const bool arsenalOpen = open(Audio::ViewType::Sequencer);

    // This is the user's choice: setViewFocus() mirrors programmatic switches into the tabs with
    // syncSelectedIndex(), which does not land here, so a mode change alone never opens a panel.
    setViewFocus(newFocus);

    switch (WorkspaceFocusModel::panelRequestForTabClick(newFocus, pianoRollOpen, arsenalOpen)) {
    case WorkspaceFocusModel::TabPanelRequest::ShowArsenal:
        setArsenalPanelVisible(true); // opens it, or raises it when it is open but covered
        break;
    case WorkspaceFocusModel::TabPanelRequest::HideArsenalPanels:
        setViewOpen(Audio::ViewType::PianoRoll, false); // the piano roll is an Arsenal editor, not a workspace
        setArsenalPanelVisible(false);
        break;
    case WorkspaceFocusModel::TabPanelRequest::None:
        break;
    }
}

void AestraContent::choosePanel(Audio::ViewType view) {
    // Audition and the routing map hide the panels but remember them, so a plain toggle there would close a panel
    // nobody can see. Choosing one goes to where it lives and shows it.
    if (WorkspaceFocusModel::hidesPanels(m_viewFocus) && !isPanelInFront(view)) { // the routing map leaves an open mixer on screen
        setViewFocus(WorkspaceFocusModel::homeOfPanel(view == Audio::ViewType::Sequencer));
        if (view == Audio::ViewType::Sequencer) setArsenalPanelVisible(true);
        else setViewOpen(view, true);
        return;
    }
    toggleView(view);
}
