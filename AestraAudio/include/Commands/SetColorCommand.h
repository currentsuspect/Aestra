// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/TrackManager.h"
#include "Models/UnitManager.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Give channels, tracks and sounds a colour from the palette, as one undo step.
 *
 * A channel keeps its colour as a palette index, a lane and a sound as ARGB, so a step carries both forms of the one colour
 * picked and what each thing had before. Things that are gone by the time of an undo are skipped.
 */
class SetColorCommand : public ICommand {
public:
    SetColorCommand(TrackManager& tracks, int paletteIndex, uint32_t argb) : m_tracks(tracks), m_index(paletteIndex), m_argb(argb) {}

    SetColorCommand& channel(uint32_t id) { m_channels.push_back({id, -1}); return *this; }
    SetColorCommand& lane(PlaylistLaneID id) { m_lanes.push_back({id, 0}); return *this; }
    SetColorCommand& unit(UnitID id) { m_units.push_back({id, 0}); return *this; }

    void execute() override {
        if (m_executed) return;
        for (auto& [id, before] : m_channels)
            if (auto* c = m_tracks.getChannelById(id)) { before = c->getTrackColorIndex(); c->setTrackColorIndex(m_index); }
        for (auto& [id, before] : m_lanes)
            if (auto* l = m_tracks.getPlaylistModel().getLane(id)) { before = l->colorRGBA; l->colorRGBA = m_argb; }
        for (auto& [id, before] : m_units)
            if (auto* u = m_tracks.getUnitManager().getUnit(id)) { before = u->color; u->color = m_argb; }
        m_executed = true;
    }
    void undo() override {
        if (!m_executed) return;
        for (const auto& [id, before] : m_channels)
            if (auto* c = m_tracks.getChannelById(id)) c->setTrackColorIndex(before);
        for (const auto& [id, before] : m_lanes)
            if (auto* l = m_tracks.getPlaylistModel().getLane(id)) l->colorRGBA = before;
        for (const auto& [id, before] : m_units)
            if (auto* u = m_tracks.getUnitManager().getUnit(id)) u->color = before;
        m_executed = false;
    }
    void redo() override { execute(); }

    std::string getName() const override { return "Change Color"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_channels.size() * 8 + m_lanes.size() * sizeof(m_lanes[0]) + m_units.size() * 16; }
    bool changesProjectState() const override { return true; }

private:
    TrackManager& m_tracks;
    int m_index;
    uint32_t m_argb;
    std::vector<std::pair<uint32_t, int>> m_channels;
    std::vector<std::pair<PlaylistLaneID, uint32_t>> m_lanes;
    std::vector<std::pair<UnitID, uint32_t>> m_units;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra
