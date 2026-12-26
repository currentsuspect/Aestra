// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SPEC-033 KA-1: right-click a knob in an effect's window to automate it. Its lane opens under the track that plays
// through the effect, named after the knob; the first point drawn there makes the curve. KA-2: with Automation on in the top
// bar, a knob held while the song plays writes its own curve.
#include "AestraContent.h"

#include "NUIContextMenu.h"
#include "../AestraUI/Widgets/PluginUIController.h"
#include "Commands/EditAutomationCurvesCommand.h"
#include "../Components/TrackManagerUI.h"
#include "Core/AutomationRef.h"
#include "Models/KnobAutomation.h"
#include "Models/KnobRecorder.h"
#include "Models/TrackManager.h"
#include "OverlayLayer.h"
#include "../Panels/TransportBar.h"

#include <algorithm>
#include <memory>

using namespace Aestra;

void AestraContent::showKnobMenu(const std::shared_ptr<Audio::IPluginInstance>& plugin, uint32_t param,
                                 const AestraUI::NUIPoint& at) {
    if (!plugin || !m_trackManager || !m_trackManagerUI || !m_pluginController) return;
    const auto place = Audio::findKnob(*m_trackManager, plugin.get(), param);
    if (!place) return;
    auto menu = std::make_shared<AestraUI::NUIContextMenu>();
    menu->setOnHide([this, weak = std::weak_ptr<AestraUI::NUIContextMenu>(menu)]() {
        if (auto shown = weak.lock(); shown && m_overlayLayer) m_overlayLayer->removeChild(shown);
    });

    const auto open = [this, place]() {
        if (!m_trackManager->getPlaylistModel().getLane(place->lane)) return; // deleted while the menu was open
        setViewFocus(ViewFocus::Timeline);
        m_pluginController->closeEditorsNotKept(); // the mixer and the effect's window lie over the lane
        setMixerVisible(false); // also when it is set to stay open, as it is from the start: it floats over the timeline
        m_trackManagerUI->revealAutomationLane(place->lane, place->ref);
    };
    if (place->curveLane.isValid()) {
        menu->addItem("Show automation", open);
        menu->addItem("Clear automation", [this, place]() {
            Audio::clearKnobAutomation(*m_trackManager, place->curveLane, place->ref);
            m_trackManagerUI->refreshTracks();
            m_trackManagerUI->invalidateCache();
        });
    } else {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>("Automate " + place->ref.name);
        if (!place->lane.isValid()) {
            item->setNote("No track here"); // the master, or an insert no track plays through: nowhere to draw it yet
            item->setEnabled(false);
        }
        item->setOnClick(open);
        menu->addItem(item);
    }
    menu->addSeparator();
    menu->addItem("Reset", [plugin, param]() {
        for (const auto& p : plugin->getParameters())
            if (p.id == param) plugin->setParameter(param, std::clamp(p.defaultValue, 0.0f, 1.0f));
    });
    m_pluginController->showEditorMenuOnTop(menu, at);
}

bool AestraContent::recordHeldKnobs(const std::shared_ptr<Audio::IPluginInstance>& plugin,
                                    const std::vector<std::pair<uint32_t, float>>& knobs, double deltaTime) {
    if (!m_trackManager || !m_trackManagerUI) return false;
    if (!m_knobRecorder) m_knobRecorder = std::make_shared<Audio::KnobRecorder>();
    auto& tm = *m_trackManager;
    m_knobRecorder->setArmed(m_transportBar && m_transportBar->isAutomationArmed());
    std::vector<Audio::KnobRecorder::Knob> held;
    for (const auto& [param, before] : knobs) held.push_back({param, before});
    std::optional<double> beat; // a pattern played on its own has no place in the song to write to
    if (tm.isPlaying() && !tm.isPatternMode()) beat = tm.getPlaylistModel().secondsToBeats(std::max(0.0, tm.getPosition()));
    const bool recording = m_knobRecorder->update(tm, plugin, held, beat, deltaTime);
    if (m_knobRecorder->takeNowhere())
        showToast("No track plays through this effect, so there is nowhere to record its knobs.");
    if (const auto written = m_knobRecorder->takeWritten(); !written.empty()) {
        m_trackManagerUI->refreshTracks();
        for (const auto& w : written) m_trackManagerUI->showAutomationLane(w.lane, w.ref);
        m_trackManagerUI->invalidateCache();
    }
    return recording;
}
