// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Commands/CommandHistory.h"

#include <algorithm>
#include <cstddef>

#include <iostream>

namespace Aestra {
namespace Audio {

CommandHistory::CommandHistory() {
    m_undoStack.reserve(100);
    m_redoStack.reserve(100);
}

void CommandHistory::addOnStateChanged(StateChangedCallback cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_onStateChangedCallbacks.push_back(std::move(cb));
}

void CommandHistory::beforeChange(bool stepping) {
    if (!m_onBeforeChange || m_inBeforeChange.exchange(true)) return;
    m_onBeforeChange(stepping);
    m_inBeforeChange.store(false);
}

void CommandHistory::notifyStateChanged() {
    // Snapshot under the lock, invoke with it released.
    //
    // Both halves are load-bearing. Callbacks re-enter this class — the history
    // panel asks canUndo()/getUndoName() from inside its own notification — so
    // invoking them under m_mutex deadlocks, which is why every call site already
    // dispatched outside it. But iterating the live vector unlocked races with a
    // registration that reallocates it, and registration is no longer confined to
    // startup now that TrackManager subscribes to its own history.
    std::vector<StateChangedCallback> listeners;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_mutations;
        listeners = m_onStateChangedCallbacks;
    }
    for (const auto& cb : listeners) {
        if (cb) {
            cb();
        }
    }
}

void CommandHistory::pushAndExecute(std::shared_ptr<ICommand> cmd) {
    if (!cmd)
        return;

    // If a transaction is active, add to the transaction instead of executing
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_activeTransaction && m_transactionNestingLevel > 0) {
            m_activeTransaction->add(cmd);
            return;
        }
    }

    beforeChange(false);

    // Execute BEFORE acquiring lock to prevent deadlock if command
    // triggers callbacks that re-enter CommandHistory
    try {
        cmd->execute();
    } catch (const std::exception& e) {
        std::cerr << "Command execution failed: " << e.what() << std::endl;
        return;
    }
    if (!cmd->isUndoable()) {
        return;
    }

    bool stateChanged = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        // Add to undo stack
        m_undoStack.push_back(cmd);

        // Clear redo stack on new action
        m_redoStack.clear();

        // Trim history if needed
        trimHistory();

        stateChanged = true;
    }

    // Notify listeners AFTER releasing lock to prevent deadlock
    // if callback queries CommandHistory state
    if (stateChanged) {
        notifyStateChanged();
    }
}

bool CommandHistory::pushExecuted(std::shared_ptr<ICommand> cmd) {
    if (!cmd || !cmd->isUndoable())
        return false;
    beforeChange(false);

    bool recorded = false;
    {
        // Transaction check and stack insertion under one lock so a
        // transaction beginning on another thread cannot slip between them.
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_activeTransaction && m_transactionNestingLevel > 0) {
            // Deferred-execution transactions would re-run this command at
            // commit; refuse rather than execute it twice.
            std::cerr << "CommandHistory::pushExecuted: not valid inside an active transaction"
                      << std::endl;
        } else {
            m_undoStack.push_back(cmd);
            m_redoStack.clear();
            trimHistory();
            recorded = true;
        }
    }

    if (recorded) {
        notifyStateChanged();
    }
    return recorded;
}

void CommandHistory::beginTransaction(std::shared_ptr<CommandTransaction> transaction) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_transactionNestingLevel == 0) {
        m_activeTransaction = transaction;
    }
    m_transactionNestingLevel++;
}

void CommandHistory::commitTransaction() {
    std::shared_ptr<CommandTransaction> transactionToCommit;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_transactionNestingLevel <= 0) {
            std::cerr << "CommandHistory::commitTransaction: No active transaction" << std::endl;
            return;
        }
        m_transactionNestingLevel--;
        if (m_transactionNestingLevel == 0) {
            transactionToCommit = m_activeTransaction;
            m_activeTransaction.reset();
        }
    }

    if (transactionToCommit && transactionToCommit->isValid()) {
        // Execute the transaction (this executes all commands in it)
        try {
            transactionToCommit->execute();
        } catch (const std::exception& e) {
            std::cerr << "Transaction execution failed: " << e.what() << std::endl;
            return;
        }

        bool stateChanged = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_undoStack.push_back(transactionToCommit);
            m_redoStack.clear();
            trimHistory();
            stateChanged = true;
        }

        if (stateChanged) {
            notifyStateChanged();
        }
    }
}

void CommandHistory::rollbackTransaction() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_transactionNestingLevel <= 0) {
        std::cerr << "CommandHistory::rollbackTransaction: No active transaction" << std::endl;
        return;
    }
    m_transactionNestingLevel--;
    if (m_transactionNestingLevel == 0) {
        m_activeTransaction.reset();
    }
}

bool CommandHistory::isTransactionActive() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_transactionNestingLevel > 0;
}

PickedUndo CommandHistory::undoJust(size_t index, bool withDependants) {
    beforeChange(true);
    PickedUndo out;
    std::lock_guard<std::mutex> opLock(m_operationMutex);

    // Phase 1: decide, and take the steps out of the stack, under lock.
    std::vector<size_t> picked;                    // stack indices, oldest first
    std::vector<std::shared_ptr<ICommand>> steps;  // the same steps
    std::shared_ptr<ICommand> predecessor;         // what sat just before them, to put them back by
    std::shared_ptr<ICommand> successor;           // and just after
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_activeTransaction && m_transactionNestingLevel > 0) {
            out.result = PickResult::Busy;
            return out;
        }
        if (index >= m_undoStack.size()) return out; // NothingThere
        out.dependants = dependantsOf(m_undoStack, index);
        if (!out.dependants.empty() && !withDependants) {
            out.result = PickResult::HasDependants;
            return out;
        }
        picked.push_back(index);
        picked.insert(picked.end(), out.dependants.begin(), out.dependants.end());
        predecessor = picked.front() > 0 ? m_undoStack[picked.front() - 1] : nullptr;
        successor = picked.back() + 1 < m_undoStack.size() ? m_undoStack[picked.back() + 1] : nullptr;
        for (size_t i : picked) steps.push_back(m_undoStack[i]);
        for (auto it = picked.rbegin(); it != picked.rend(); ++it) {
            m_undoStack.erase(m_undoStack.begin() + static_cast<std::ptrdiff_t>(*it));
        }
    }

    // Phase 2: undo them newest first, outside the lock (an undo may re-enter this class). If one fails, redo
    // the ones already undone and put the stack back exactly as it was.
    size_t undone = 0;
    bool failed = false;
    try {
        for (auto it = steps.rbegin(); it != steps.rend(); ++it, ++undone) (*it)->undo();
    } catch (const std::exception& e) {
        std::cerr << "Pickable undo failed: " << e.what() << std::endl;
        failed = true;
    } catch (...) {
        std::cerr << "Pickable undo failed with unknown exception" << std::endl;
        failed = true;
    }
    if (failed) {
        for (size_t k = steps.size() - undone; k < steps.size(); ++k) {
            try {
                steps[k]->redo(); // one that cannot come back must not stop the others coming back
            } catch (...) {
                std::cerr << "Pickable undo: could not restore a step after a failed undo" << std::endl;
            }
        }
        // Put the picked steps back where they were. Only they were ever taken out, so a step another thread recorded
        // while this undo ran is kept rather than dropped with the repair. The place is found by the steps around them
        // and not by index: a step recorded during the repair runs trimHistory(), which drops from the front and moves
        // every index down — and puts the history over its limit when it was full.
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const auto where = [this](const std::shared_ptr<ICommand>& step) {
                return step ? std::find(m_undoStack.begin(), m_undoStack.end(), step) : m_undoStack.end();
            };
            auto at = where(successor);
            if (at == m_undoStack.end()) {
                const auto before = where(predecessor);
                if (before != m_undoStack.end())
                    at = before + 1;
                else if (picked.front() == 0)
                    at = m_undoStack.begin(); // they were the oldest, so they go back in front of what came since
                else
                    at = m_undoStack.end();
            }
            m_undoStack.insert(at, steps.begin(), steps.end());
            trimHistory();
        }
        notifyStateChanged();
        out.result = PickResult::Failed;
        return out;
    }

    // Phase 3: one new step records what was undone; nothing is erased.
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_undoStack.push_back(std::make_shared<PickedSteps>(std::move(steps)));
        m_redoStack.clear();
        trimHistory();
    }
    notifyStateChanged();
    out.result = PickResult::Done;
    return out;
}

bool CommandHistory::undo() {
    beforeChange(true);
    std::shared_ptr<ICommand> cmd;

    std::lock_guard<std::mutex> opLock(m_operationMutex);

    // Phase 1: Pop from undo stack under lock
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_undoStack.empty())
            return false;
        cmd = m_undoStack.back();
        m_undoStack.pop_back();
    }

    // Phase 2: Execute undo outside lock to prevent deadlock
    // if the command's undo triggers code that re-enters CommandHistory
    bool success = false;
    try {
        cmd->undo();
        success = true;
    } catch (const std::exception& e) {
        std::cerr << "Command undo failed: " << e.what() << std::endl;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_undoStack.push_back(cmd);
    } catch (...) {
        std::cerr << "Command undo failed with unknown exception" << std::endl;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_undoStack.push_back(cmd);
    }

    // Phase 3: Push to redo stack under lock
    if (success) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_redoStack.push_back(cmd);
    }

    // Phase 4: Notify listeners outside lock
    if (success) {
        notifyStateChanged();
    }
    return success;
}

bool CommandHistory::redo() {
    beforeChange(true);
    std::shared_ptr<ICommand> cmd;

    std::lock_guard<std::mutex> opLock(m_operationMutex);

    // Phase 1: Pop from redo stack under lock
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_redoStack.empty())
            return false;
        cmd = m_redoStack.back();
        m_redoStack.pop_back();
    }

    // Phase 2: Execute redo outside lock to prevent deadlock
    // if the command's redo triggers code that re-enters CommandHistory
    bool success = false;
    try {
        cmd->redo();
        success = true;
    } catch (const std::exception& e) {
        std::cerr << "Command redo failed: " << e.what() << std::endl;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_redoStack.push_back(cmd);
    } catch (...) {
        std::cerr << "Command redo failed with unknown exception" << std::endl;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_redoStack.push_back(cmd);
    }

    // Phase 3: Push to undo stack under lock
    if (success) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_undoStack.push_back(cmd);
    }

    // Phase 4: Notify listeners outside lock
    if (success) {
        notifyStateChanged();
    }
    return success;
}

bool CommandHistory::canUndo() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_undoStack.empty();
}

bool CommandHistory::canRedo() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_redoStack.empty();
}

std::string CommandHistory::getUndoName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_undoStack.empty())
        return "";
    return m_undoStack.back()->getName();
}

std::string CommandHistory::getRedoName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_redoStack.empty())
        return "";
    return m_redoStack.back()->getName();
}

void CommandHistory::clear() {
    bool stateChanged = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_undoStack.clear();
        m_redoStack.clear();
        stateChanged = true;
    }
    // Notify AFTER releasing lock
    if (stateChanged) {
        notifyStateChanged();
    }
}

void CommandHistory::setMaxHistorySize(size_t size) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_maxHistorySize = size;
    const size_t before = m_undoStack.size();
    trimHistory();
    // A trim removes commands the cached version answer was measured on. Bump the counter callers watch, but
    // keep the listeners out of it: they mark the project modified, and changing a limit is not an edit.
    if (m_undoStack.size() != before) {
        ++m_mutations;
    }
}

void CommandHistory::setMaxHistoryMemory(size_t bytes) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_maxHistoryMemory = bytes;
    const size_t before = m_undoStack.size();
    trimHistoryByMemory();
    if (m_undoStack.size() != before) {
        ++m_mutations;
    }
}

size_t CommandHistory::getHistoryMemoryUsage() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return calculateMemoryUsage();
}

void CommandHistory::trimHistory() {
    if (m_maxHistorySize == 0 && m_maxHistoryMemory == 0)
        return;

    // Trim by count first
    if (m_maxHistorySize > 0 && m_undoStack.size() > m_maxHistorySize) {
        size_t excess = m_undoStack.size() - m_maxHistorySize;
        m_undoStack.erase(m_undoStack.begin(), m_undoStack.begin() + excess);
        m_dropped += excess;
    }

    // Then trim by memory if still over limit
    if (m_maxHistoryMemory > 0) {
        trimHistoryByMemory();
    }
}

void CommandHistory::trimHistoryByMemory() {
    if (m_maxHistoryMemory == 0)
        return;

    while (!m_undoStack.empty() && calculateMemoryUsage() > m_maxHistoryMemory) {
        // Remove oldest commands until under memory limit
        m_undoStack.erase(m_undoStack.begin());
        ++m_dropped;
    }
}

size_t CommandHistory::calculateMemoryUsage() const {
    size_t total = 0;
    for (const auto& cmd : m_undoStack) {
        if (cmd) {
            total += cmd->getSizeInBytes();
        }
    }
    return total;
}

void CommandHistory::undoTo(int targetIndex) {
    beforeChange(true);
    std::vector<std::shared_ptr<ICommand>> cmds;

    std::lock_guard<std::mutex> opLock(m_operationMutex);

    // Phase 1: Pop all commands to undo under lock
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        while (static_cast<int>(m_undoStack.size()) > targetIndex && !m_undoStack.empty()) {
            cmds.push_back(m_undoStack.back());
            m_undoStack.pop_back();
        }
    }

    // Phase 2: Execute all undos outside lock
    std::vector<std::shared_ptr<ICommand>> successfulUndos;
    size_t nextIndex = 0;
    try {
        for (; nextIndex < cmds.size(); ++nextIndex) {
            cmds[nextIndex]->undo();
            successfulUndos.push_back(cmds[nextIndex]);
        }
    } catch (const std::exception& e) {
        std::cerr << "Command undoTo failed: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "Command undoTo failed with unknown exception" << std::endl;
    }

    // Phase 3: Move only successful undos to redo and restore the rest.
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (size_t i = cmds.size(); i > nextIndex; --i) {
            m_undoStack.push_back(cmds[i - 1]);
        }
        for (auto& cmd : successfulUndos) {
            m_redoStack.push_back(cmd);
        }
    }

    // Phase 4: Notify listeners outside lock
    if (!successfulUndos.empty()) {
        notifyStateChanged();
    }
}

void CommandHistory::redoTo(int targetIndex) {
    beforeChange(true);
    std::vector<std::shared_ptr<ICommand>> cmds;

    std::lock_guard<std::mutex> opLock(m_operationMutex);

    // Phase 1: Pop all commands to redo under lock
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        while (static_cast<int>(m_redoStack.size()) > targetIndex && !m_redoStack.empty()) {
            cmds.push_back(m_redoStack.back());
            m_redoStack.pop_back();
        }
    }

    // Phase 2: Execute all redos outside lock
    std::vector<std::shared_ptr<ICommand>> successfulRedos;
    size_t nextIndex = 0;
    try {
        for (; nextIndex < cmds.size(); ++nextIndex) {
            cmds[nextIndex]->redo();
            successfulRedos.push_back(cmds[nextIndex]);
        }
    } catch (const std::exception& e) {
        std::cerr << "Command redoTo failed: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "Command redoTo failed with unknown exception" << std::endl;
    }

    // Phase 3: Move only successful redos to undo and restore the rest.
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (size_t i = cmds.size(); i > nextIndex; --i) {
            m_redoStack.push_back(cmds[i - 1]);
        }
        for (auto& cmd : successfulRedos) {
            m_undoStack.push_back(cmd);
        }
    }

    // Phase 4: Notify listeners outside lock
    if (!successfulRedos.empty()) {
        notifyStateChanged();
    }
}

} // namespace Audio
} // namespace Aestra
