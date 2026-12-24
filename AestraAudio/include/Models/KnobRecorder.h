// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KnobRecorder.h — SPEC-033 KA-2: knobs held in an effect's window while the song plays. Armed, what the hand did is written
// into the curves when it lets go, as one undo step. Not armed, the hand is only heard. UI thread only.
#pragma once

#include "Commands/EditAutomationCurvesCommand.h"
#include "Core/KnobsInHand.h"
#include "Models/KnobAutomation.h"
#include "Models/KnobPass.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

class KnobRecorder {
public:
    struct Knob {
        uint32_t param;
        float before; ///< where it stood before the hand took it
    };
    struct Written {
        PlaylistLaneID lane;
        AutomationRef ref;
    };

    ~KnobRecorder() { for (const auto& h : m_held) KnobsInHand::letGo(h.device, h.param); }

    void setArmed(bool armed) { m_armed = armed; }
    bool armed() const { return m_armed; }

    /// Every frame, for each effect window: the knobs of @p plugin in the hand now (none = let go), and where the song is,
    /// nothing when it is not playing. True while moves are being recorded, so they are not knob edits as well.
    bool update(TrackManager& tm, const std::shared_ptr<IPluginInstance>& plugin, const std::vector<Knob>& knobs,
                std::optional<double> beat, double deltaTime) {
        if (!plugin || (plugin != m_plugin && knobs.empty())) return false;
        if (plugin != m_plugin) {
            finish(tm);
            m_plugin = plugin;
        }
        const auto stillHeld = [&](const Held& h) {
            return std::any_of(knobs.begin(), knobs.end(), [&](const Knob& k) { return k.param == h.param; });
        };
        if (!m_held.empty() && !std::all_of(m_held.begin(), m_held.end(), stillHeld)) finish(tm);
        for (const auto& knob : knobs) take(tm, knob);
        if (!m_armed || !beat) {
            write(tm); // stopped, or disarmed, with the knob still in the hand
            return false;
        }
        const double expected = deltaTime * tm.getPlaylistModel().getBPM() / 60.0;
        const bool jumped = m_lastBeat && *beat - *m_lastBeat > expected * 2.0 + 0.5; // the playhead was moved forward
        m_lastBeat = beat;
        bool recording = false;
        for (auto& h : m_held) {
            if (!h.lane.isValid()) continue;
            if (jumped) h.pass.lift();
            const float value = plugin->getParameter(h.param);
            h.moved = h.moved || std::fabs(value - h.before) > 1.0e-4f;
            h.pass.at(*beat, value);
            recording = true;
        }
        return recording;
    }

    /// What the last hold wrote, once.
    std::vector<Written> takeWritten() { return std::exchange(m_written, {}); }
    /// True once after an armed hold of a knob that no track can hold a curve for (the master, an insert nobody plays through).
    bool takeNowhere() { return std::exchange(m_nowhere, false); }

private:
    struct Held {
        uint32_t param;
        float before;
        uint64_t device;
        PlaylistLaneID lane;
        KnobPass pass;
        bool moved = false;
    };

    void take(TrackManager& tm, const Knob& knob) {
        for (const auto& h : m_held)
            if (h.param == knob.param) return;
        Held h{knob.param, knob.before, 0, {}, {}};
        if (const auto place = findKnob(tm, m_plugin.get(), knob.param)) {
            h.device = place->ref.device;
            h.lane = place->lane;
            KnobsInHand::hold(h.device, h.param);
            if (m_armed && !h.lane.isValid()) m_nowhere = true;
        }
        m_held.push_back(std::move(h));
    }

    void finish(TrackManager& tm) {
        write(tm);
        for (const auto& h : m_held) KnobsInHand::letGo(h.device, h.param);
        m_held.clear();
        m_plugin.reset();
    }

    void write(TrackManager& tm) {
        m_lastBeat.reset();
        struct Lane {
            PlaylistLaneID id;
            std::vector<AutomationCurve> before, after;
            std::string name;
        };
        std::vector<Lane> lanes;
        for (auto& h : m_held) {
            const KnobPass pass = std::exchange(h.pass, {});
            const bool moved = std::exchange(h.moved, false);
            const auto place = pass.empty() ? std::nullopt : findKnob(tm, m_plugin.get(), h.param); // again: the song may have changed
            if (!place || !place->lane.isValid()) continue;
            // Holding a knob still overrides its curve. A knob with no curve, or one of a dot's two, was only touched.
            if (!moved && (!place->curveLane.isValid() || m_held.size() > 1)) continue;
            auto lane = std::find_if(lanes.begin(), lanes.end(), [&](const Lane& l) { return l.id == place->lane; });
            if (lane == lanes.end()) {
                const auto* found = tm.getPlaylistModel().getLane(place->lane);
                if (!found) continue;
                lane = lanes.insert(lanes.end(), {place->lane, found->automationCurves, found->automationCurves, {}});
            }
            auto ref = place->ref;
            int index = automationCurveIndexFor(lane->after, ref);
            if (index < 0) {
                ref.rest = h.before;
                lane->after.push_back(makeAutomationCurve(ref));
                index = static_cast<int>(lane->after.size()) - 1;
            }
            auto& curve = lane->after[static_cast<size_t>(index)];
            auto written = pass.writtenInto(curve, h.before);
            if (written.points.empty()) { // too short to have been heard
                lane->after.erase(lane->after.begin() + index);
                continue;
            }
            curve = std::move(written);
            lane->name = lane->name.empty() ? "Record " + ref.name : "Record automation";
            m_written.push_back({place->lane, ref});
        }
        for (auto& lane : lanes) {
            auto* live = tm.getPlaylistModel().getLane(lane.id);
            if (!live || lane.name.empty()) continue;
            live->automationCurves = lane.after;
            tm.getCommandHistory().pushAndExecute(std::make_shared<EditAutomationCurvesCommand>(
                tm, lane.id, std::move(lane.before), std::move(lane.after), lane.name));
            tm.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        }
    }

    bool m_armed = false;
    bool m_nowhere = false;
    std::shared_ptr<IPluginInstance> m_plugin; ///< while one of its knobs is held
    std::vector<Held> m_held;
    std::optional<double> m_lastBeat;
    std::vector<Written> m_written;
};

} // namespace Audio
} // namespace Aestra
