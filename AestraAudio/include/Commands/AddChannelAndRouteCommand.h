// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/AddChannelCommand.h"
#include "Commands/ICommand.h"
#include "Models/TrackManager.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace Aestra {
namespace Audio {

/** Conventional name for the next added mixer channel, matching the mixer's own "+ Channel". */
inline std::string nextAddedChannelName(const TrackManager& manager) {
    return "Channel " + std::to_string(manager.getChannelCount() + 1);
}

/**
 * One undoable step: create a new mixer channel AND route a source to it.
 *
 * The routing command is built once the created channel id is known; it is the
 * caller's choice which routing command applies (audio pattern, Arsenal unit,
 * ...). Undo restores the previous routing first, then removes the channel;
 * redo reinserts the same channel (stable id) and re-applies the routing.
 */
class AddChannelAndRouteCommand final : public ICommand {
public:
    /// Builds the routing command for the created channel id. Returning null skips routing.
    using RouteCommandFactory = std::function<std::shared_ptr<ICommand>(uint32_t channelId)>;

    /**
     * @param manager Track manager that owns the mixer channels.
     * @param makeRouteCommand Factory producing the routing command once the channel exists.
     * @param channelName Channel name; empty uses @ref nextAddedChannelName.
     */
    AddChannelAndRouteCommand(TrackManager& manager, RouteCommandFactory makeRouteCommand, std::string channelName = {})
        : m_manager(manager), m_makeRouteCommand(std::move(makeRouteCommand)), m_channelName(std::move(channelName)) {}

    void execute() override {
        if (m_executed)
            return;
        const std::string name = m_channelName.empty() ? nextAddedChannelName(m_manager) : m_channelName;
        m_addChannel = std::make_shared<AddChannelCommand>(m_manager, name);
        m_addChannel->execute();
        const uint32_t channelId = m_addChannel->getCreatedChannelId();
        if (channelId == 0) {
            m_addChannel.reset();
            return;
        }
        if (m_makeRouteCommand) {
            m_route = m_makeRouteCommand(channelId);
            if (m_route)
                m_route->execute();
        }
        m_manager.markModified();
        m_executed = true;
    }

    void undo() override {
        if (!m_executed)
            return;
        if (m_route)
            m_route->undo();
        if (m_addChannel)
            m_addChannel->undo();
        m_manager.markModified();
        m_executed = false;
    }

    void redo() override {
        if (m_executed)
            return;
        if (!m_addChannel)
            return;
        m_addChannel->redo();
        if (m_route)
            m_route->redo();
        m_manager.markModified();
        m_executed = true;
    }

    std::string getName() const override { return "Add Channel"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }

    /// The mixer channel this command created; 0 until it has executed.
    uint32_t getCreatedChannelId() const { return m_addChannel ? m_addChannel->getCreatedChannelId() : 0; }

private:
    TrackManager& m_manager;
    RouteCommandFactory m_makeRouteCommand;
    std::string m_channelName;
    std::shared_ptr<AddChannelCommand> m_addChannel;
    std::shared_ptr<ICommand> m_route;
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra
