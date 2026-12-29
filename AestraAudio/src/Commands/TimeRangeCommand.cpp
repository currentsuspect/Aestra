// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Commands/TimeRangeCommand.h"

#include "Commands/CompStateCommand.h"
#include "Commands/CompSync.h"
#include "Commands/EditAutomationCurvesCommand.h"
#include "Commands/MarkerCommands.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SplitClipCommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <unordered_set>
#include <vector>

namespace Aestra {
namespace Audio {

namespace {
/// Positions closer than this are the same position.
constexpr double kEps = 1e-6;

const char* nameOf(TimeEdit edit) {
    switch (edit) {
    case TimeEdit::Add: return "Add Time";
    case TimeEdit::Delete: return "Delete Time";
    case TimeEdit::Clear: return "Clear Clips";
    }
    return "Edit Time";
}

/// The curve with [start, end) added as held time, or taken out.
void editCurve(AutomationCurve& curve, TimeEdit edit, double start, double end) {
    const double length = end - start;
    const auto point = [](double beat, float value, float tension) {
        AutomationPoint p;
        p.beat = beat;
        p.value = value;
        p.curve = tension;
        return p;
    };
    const auto& old = curve.points;
    const auto firstAt = [&](double beat) {
        return static_cast<size_t>(std::find_if(old.begin(), old.end(), [&](const auto& p) { return p.beat >= beat - kEps; }) - old.begin());
    };
    const size_t a = firstAt(start);
    std::vector<AutomationPoint> next(old.begin(), old.begin() + static_cast<std::ptrdiff_t>(a));
    if (edit == TimeEdit::Add) {
        // A ramp across the start stops there, holds through the added time and goes on after it.
        if (a > 0 && a < old.size() && old[a].beat > start + kEps) {
            const float held = curve.getValueAtBeat(start);
            next.push_back(point(start, held, 0.0f));
            next.push_back(point(end, held, old[a - 1].curve));
        } else if (a > 0 && a < old.size()) {
            next.push_back(point(start, old[a].value, 0.0f)); // a point on the start: it ends the ramp and holds
        }
        for (size_t i = a; i < old.size(); ++i) {
            next.push_back(old[i]);
            next.back().beat += length;
        }
    } else {
        const size_t b = firstAt(end);
        // Each side keeps its own shape up to the join; where they differ the join is a step.
        if (a > 0 && a < old.size()) next.push_back(point(start, curve.getValueAtBeat(start), 0.0f));
        if (b > 0 && b < old.size() && old[b].beat > end + kEps) next.push_back(point(start, curve.getValueAtBeat(end), old[b - 1].curve));
        else if (b > 0 && b == old.size() && a < b) next.push_back(point(start, old.back().value, 0.0f)); // it ended inside
        for (size_t i = b; i < old.size(); ++i) {
            next.push_back(old[i]);
            next.back().beat -= length;
        }
    }
    const auto map = [&](double beat, bool isEnd) {
        if (edit == TimeEdit::Add) return beat > start + kEps || (!isEnd && beat >= start - kEps) ? beat + length : beat;
        return beat <= start ? beat : beat < end ? start : beat - length;
    };
    std::vector<AutomationRegion> regions;
    for (AutomationRegion r : curve.regions) {
        r.startBeat = map(r.startBeat, false);
        r.endBeat = map(r.endBeat, true);
        if (r.endBeat > r.startBeat + kEps) regions.push_back(r);
    }
    curve.points = std::move(next);
    curve.regions = std::move(regions);
}
} // namespace

TimeRangeCommand::TimeRangeCommand(TrackManager& manager, TimeEdit edit, double startBeat, double endBeat,
                                   std::vector<PlaylistLaneID> lanes)
    : m_manager(manager), m_edit(edit), m_start(std::max(0.0, std::min(startBeat, endBeat))),
      m_end(std::max(startBeat, endBeat)), m_lanes(edit == TimeEdit::Clear ? std::move(lanes) : std::vector<PlaylistLaneID>{}),
      m_macro(nameOf(edit)) {}

std::string TimeRangeCommand::getName() const { return nameOf(m_edit); }

void TimeRangeCommand::run(std::shared_ptr<ICommand> command) {
    command->execute();
    m_macro.addCommand(std::move(command));
}

void TimeRangeCommand::execute() {
    if (m_executed) {
        redo();
        return;
    }
    m_executed = true;
    if (m_end - m_start <= kEps) return;
    editClips();
    if (m_edit == TimeEdit::Clear) return;
    editAutomation();
    editMarkers();
}

void TimeRangeCommand::editClips() {
    auto& playlist = m_manager.getPlaylistModel();
    const double length = m_end - m_start;

    // A comp's master lane is derived from its takes: the takes and the ranges are edited, then it is built again.
    struct Comped {
        uint64_t trackId;
        CompSnapshot before;
    };
    std::vector<Comped> comped;
    std::unordered_set<PlaylistLaneID> derived;
    std::unordered_set<uint64_t> seen;
    std::vector<uint64_t> owners;
    playlist.withLanes([&](const std::vector<PlaylistLane>& lanes) {
        for (const auto& lane : lanes)
            if (lane.trackId != 0 && seen.insert(lane.trackId).second) owners.push_back(lane.trackId);
        return 0;
    });
    std::unordered_set<PlaylistLaneID> only(m_lanes.begin(), m_lanes.end());
    for (const uint64_t id : owners) {
        const Track* track = m_manager.getTrack(id);
        if (!track || !track->compLaneId.isValid()) continue;
        const bool whole = only.count(track->compLaneId) != 0;
        if (whole) only.insert(track->laneIds.begin(), track->laneIds.end()); // its takes, also when no range is left
        if (track->comp.empty()) continue;
        if (!whole && !only.empty() && std::none_of(track->laneIds.begin(), track->laneIds.end(), [&](const auto& l) { return only.count(l) != 0; }))
            continue; // none of its takes are touched
        comped.push_back({id, captureComp(playlist, *track)});
        derived.insert(track->compLaneId);
    }

    struct Found {
        ClipInstanceID id;
        double start, end;
    };
    const auto clips = [&] {
        std::vector<Found> out;
        playlist.withLanes([&](const std::vector<PlaylistLane>& lanes) {
            for (const auto& lane : lanes) {
                if (derived.count(lane.id) != 0 || (!only.empty() && only.count(lane.id) == 0)) continue;
                for (const auto& clip : lane.clips) out.push_back({clip.id, clip.startBeat, clip.endBeat()});
            }
            return 0;
        });
        return out;
    };
    const auto splitAt = [&](double beat) {
        for (const auto& clip : clips())
            if (clip.start < beat - kEps && clip.end > beat + kEps) run(std::make_shared<SplitClipCommand>(playlist, clip.id, beat));
    };

    splitAt(m_start);
    if (m_edit != TimeEdit::Add) {
        splitAt(m_end);
        for (const auto& clip : clips())
            if (clip.start >= m_start - kEps && clip.end <= m_end + kEps) run(std::make_shared<RemoveClipCommand>(playlist, clip.id));
    }
    if (m_edit != TimeEdit::Clear) {
        const double from = m_edit == TimeEdit::Add ? m_start : m_end;
        const double by = m_edit == TimeEdit::Add ? length : -length;
        for (const auto& clip : clips())
            if (clip.start >= from - kEps) run(std::make_shared<MoveClipCommand>(playlist, clip.id, std::max(0.0, clip.start + by)));
    }

    for (const auto& entry : comped) {
        Track* track = m_manager.getTrack(entry.trackId);
        if (!track) continue;
        if (m_edit != TimeEdit::Clear) {
            const auto ranges = track->comp.ranges();
            track->comp.clear();
            for (const auto& r : ranges) {
                if (m_edit == TimeEdit::Add) {
                    track->comp.set(r.startBeat, std::min(r.endBeat, m_start), r.laneId);
                    const double after = std::max(r.startBeat, m_start);
                    track->comp.set(after + length, r.endBeat + length, r.laneId);
                } else {
                    track->comp.set(r.startBeat, std::min(r.endBeat, m_start), r.laneId);
                    const double after = std::max(r.startBeat, m_end);
                    track->comp.set(after - length, r.endBeat - length, r.laneId);
                }
            }
        }
        rebuildComp(playlist, *track);
        m_macro.addCommand(std::make_shared<CompStateCommand>(playlist, m_manager, entry.trackId, entry.before,
                                                              captureComp(playlist, *track)));
    }
}

void TimeRangeCommand::editAutomation() {
    struct Changed {
        PlaylistLaneID lane;
        std::vector<AutomationCurve> before, after;
    };
    std::vector<Changed> changed;
    m_manager.getPlaylistModel().withLanes([&](const std::vector<PlaylistLane>& lanes) {
        for (const auto& lane : lanes) {
            auto after = lane.automationCurves;
            for (auto& curve : after) editCurve(curve, m_edit, m_start, m_end);
            if (!automationCurvesEqual(lane.automationCurves, after)) changed.push_back({lane.id, lane.automationCurves, std::move(after)});
        }
        return 0;
    });
    for (auto& c : changed) {
        // Built as already done (that is what the editor pushes), so step back once and let run() do it.
        auto command = std::make_shared<EditAutomationCurvesCommand>(m_manager, c.lane, std::move(c.before), std::move(c.after), getName());
        command->undo();
        run(std::move(command));
    }
}

void TimeRangeCommand::editMarkers() {
    auto markers = m_manager.markers().markers();
    const double length = m_end - m_start;
    if (m_edit == TimeEdit::Add) {
        // Last first, so a marker never lands on one still to move.
        for (auto it = markers.rbegin(); it != markers.rend(); ++it)
            if (it->beat >= m_start - kEps) run(std::make_shared<MoveMarkerCommand>(m_manager, it->id, it->beat + length));
        return;
    }
    for (const auto& marker : markers) {
        if (marker.beat >= m_start - kEps && marker.beat < m_end - kEps) run(std::make_shared<DeleteMarkerCommand>(m_manager, marker.id));
        else if (marker.beat >= m_end - kEps) run(std::make_shared<MoveMarkerCommand>(m_manager, marker.id, marker.beat - length));
    }
}

} // namespace Audio
} // namespace Aestra
