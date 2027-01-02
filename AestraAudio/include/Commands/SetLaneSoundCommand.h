// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/PlaylistModel.h"

#include <string>

namespace Aestra {
namespace Audio {

/// Says which sound a lane is for, and takes that back on undo.
class SetLaneSoundCommand final : public ICommand {
public:
    SetLaneSoundCommand(PlaylistModel& playlist, PlaylistLaneID lane, UnitID unit, bool solo)
        : m_playlist(playlist), m_lane(lane), m_unit(unit), m_solo(solo) {}
    void execute() override { set(m_unit, m_solo); }
    void undo() override { set(0, false); }
    void redo() override { execute(); }
    std::string getName() const override { return "Name a sound's lane"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

private:
    void set(UnitID unit, bool solo) {
        if (auto* lane = m_playlist.getLane(m_lane)) {
            lane->soundUnit = unit;
            lane->solo = solo;
        }
    }
    PlaylistModel& m_playlist;
    PlaylistLaneID m_lane;
    UnitID m_unit;
    bool m_solo;
};

} // namespace Audio
} // namespace Aestra
