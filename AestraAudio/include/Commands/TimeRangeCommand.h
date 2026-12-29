// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Commands/MacroCommand.h"
#include "Models/PlaylistModel.h"

#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

class TrackManager;

/// What to do with a stretch of song time.
enum class TimeEdit {
    Add,    ///< open the stretch: everything from its start on moves later by its length
    Delete, ///< take the stretch out: what is in it goes, and everything after it moves earlier
    Clear,  ///< empty the stretch and leave the gap
};

/**
 * @brief Add, delete or clear a stretch of time across the whole song, one undo step (owner, 22 Dec 2026).
 *
 * Clips on every lane, automation, markers and comps move together, so the song stays in sync. Clips that cross an edge
 * of the stretch are split there. Automation keeps the value it had: added time holds it, and deleted time joins the two
 * sides with a step. Clear touches clips only.
 *
 * Composed from the ordinary clip, automation, marker and comp commands inside a MacroCommand, as Delete Silence is: the
 * first execute() builds and runs them in turn (a split's second half only gets its id when it runs), redo() replays.
 */
class TimeRangeCommand final : public ICommand {
public:
    /// @p lanes limits Clear to those lanes (a comp's own lane stands for its whole track); empty means every lane. Add
    /// and Delete always move the whole song, or it would fall out of time with itself.
    TimeRangeCommand(TrackManager& manager, TimeEdit edit, double startBeat, double endBeat, std::vector<PlaylistLaneID> lanes = {});

    void execute() override;
    void undo() override { m_macro.undo(); }
    void redo() override { m_macro.redo(); }

    std::string getName() const override;
    size_t getSizeInBytes() const override { return sizeof(*this) + m_macro.getSizeInBytes(); }
    bool changesProjectState() const override { return true; }
    /// False when there was nothing in the way to move or remove.
    bool isUndoable() const override { return !m_macro.empty(); }

private:
    void run(std::shared_ptr<ICommand> command);
    void editClips();
    void editAutomation();
    void editMarkers();

    TrackManager& m_manager;
    TimeEdit m_edit;
    double m_start;
    double m_end;
    std::vector<PlaylistLaneID> m_lanes;
    MacroCommand m_macro;
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra
