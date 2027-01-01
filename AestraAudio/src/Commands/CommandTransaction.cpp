// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "Commands/CommandTransaction.h"
#include "Commands/CommandHistory.h"
#include "AestraLog.h"

namespace Aestra {
namespace Audio {

//==============================================================================
// CommandTransaction
//==============================================================================

CommandTransaction::CommandTransaction(const std::string& name)
    : m_name(name)
{
}

void CommandTransaction::execute() {
    if (m_executed) {
        Log::warning("[CommandTransaction] Transaction already executed");
        return;
    }
    
    // Execute all commands in order
    for (auto& cmd : m_commands) {
        if (cmd) {
            cmd->execute();
        }
    }
    
    m_executed = true;
}

void CommandTransaction::undo() {
    if (!m_executed) {
        Log::warning("[CommandTransaction] Cannot undo - not executed");
        return;
    }
    
    // Undo in reverse order
    for (auto it = m_commands.rbegin(); it != m_commands.rend(); ++it) {
        if (*it) {
            (*it)->undo();
        }
    }
    
    m_executed = false;
}

void CommandTransaction::redo() {
    if (m_executed) {
        Log::warning("[CommandTransaction] Transaction already executed");
        return;
    }
    
    // Re-apply all commands in original order. Transaction tests and history
    // semantics treat redo as replaying the original execute sequence.
    for (auto& cmd : m_commands) {
        if (cmd) {
            cmd->execute();
        }
    }
    
    m_executed = true;
}

std::string CommandTransaction::getName() const {
    return m_name + " (" + std::to_string(m_commands.size()) + " ops)";
}

bool CommandTransaction::isValid() const {
    // Transaction is valid if it has at least one command
    for (const auto& cmd : m_commands) {
        if (cmd) {
            return true;
        }
    }
    return false;
}

void CommandTransaction::add(std::shared_ptr<ICommand> cmd) {
    if (cmd) {
        m_commands.push_back(cmd);
    }
}

} // namespace Audio
} // namespace Aestra
