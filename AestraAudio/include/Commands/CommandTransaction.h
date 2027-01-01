// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ICommand.h"
#include <vector>
#include <memory>
#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief Groups multiple commands into a single undoable transaction (v1.0)
 * 
 * Use CommandTransaction to group related edits into a single undo step.
 * This is essential for operations that touch multiple parts of the project.
 * 
 * Example:
 *   auto transaction = std::make_shared<CommandTransaction>("Move Clips");
 *   transaction->add(clipMoveCommand1);
 *   transaction->add(clipMoveCommand2);
 *   transaction->add(clipMoveCommand3);
 *   history.pushAndExecute(transaction);  // Undoes all 3 as one step
 */
class CommandTransaction : public ICommand {
public:
    explicit CommandTransaction(const std::string& name = "Transaction");
    ~CommandTransaction() override = default;
    
    // ICommand interface
    void execute() override;
    void undo() override;
    void redo() override;
    std::string getName() const override;
    
    // Check if transaction is valid (has at least one valid command)
    bool isValid() const;
    
    // Transaction interface
    void add(std::shared_ptr<ICommand> cmd);

    /**
     * @brief Adopt members that were already executed one-by-one.
     *
     * For stepwise batch execution (each member validated against the state
     * its predecessors produced): the caller executes members itself, then
     * marks the transaction executed so undo/redo treat it as one applied
     * step. Pair with CommandHistory::pushExecuted().
     */
    void markExecuted() { m_executed = true; }

    size_t size() const { return m_commands.size(); }
    bool isEmpty() const { return m_commands.empty(); }
    void clear() { m_commands.clear(); }
    
    // Set display name
    void setName(const std::string& name) { m_name = name; }
    
private:
    std::vector<std::shared_ptr<ICommand>> m_commands;
    std::string m_name;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra
