// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/AddChannelCommand.h"
#include "Commands/RoutingCommands.h"

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief "Send to a new return": make the channel and the send into it, as one undo step.
 *
 * The send is made for the channel's id once it exists; redo brings back the same channel, so the id holds.
 */
class SendToNewReturnCommand : public ICommand {
public:
    SendToNewReturnCommand(TrackManager& manager, uint32_t sourceId, const std::string& name, float gain)
        : m_manager(manager), m_sourceId(sourceId), m_gain(gain), m_add(manager, name) {}

    void execute() override {
        m_add.execute();
        const uint32_t target = m_add.getCreatedChannelId();
        if (target == 0) throw std::runtime_error("SendToNewReturn: the channel could not be made");
        AudioRoute route{};
        route.targetChannelId = target;
        route.gain = m_gain;
        m_send = std::make_unique<AddSendCommand>(m_manager, m_sourceId, route);
        try {
            m_send->execute();
        } catch (...) {
            m_add.undo(); // no half of it stays behind
            throw;
        }
    }
    void undo() override {
        if (m_send) m_send->undo();
        m_add.undo();
    }
    void redo() override {
        m_add.redo();
        if (m_send) m_send->redo();
    }

    /// The new channel; 0 when the command failed or is undone.
    uint32_t getCreatedChannelId() const { return m_add.getCreatedChannelId(); }

    std::string getName() const override { return "Send to New Return"; }
    bool changesProjectState() const override { return true; }
    std::string type() const override { return "send_to_new_return"; }

private:
    TrackManager& m_manager;
    uint32_t m_sourceId;
    float m_gain;
    AddChannelCommand m_add;
    std::unique_ptr<AddSendCommand> m_send;
};

} // namespace Audio
} // namespace Aestra
