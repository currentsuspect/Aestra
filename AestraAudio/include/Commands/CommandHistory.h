// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "PickableUndo.h"
#include "ICommand.h"
#include "CommandTransaction.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace Aestra {
namespace Audio {

class CommandTransaction;

/**
 * @brief Manages undo/redo stacks for commands
 *
 * Thread-safe implementation with configurable limits.
 * Supports both count-based and memory-based history limits.
 * Supports nested transactions via beginTransaction/commitTransaction.
 */
class CommandHistory {
public:
    CommandHistory();
    ~CommandHistory() = default;

    // Disable copy/move
    CommandHistory(const CommandHistory&) = delete;
    CommandHistory& operator=(const CommandHistory&) = delete;
    CommandHistory(CommandHistory&&) = delete;
    CommandHistory& operator=(CommandHistory&&) = delete;

    /**
     * @brief Execute a command and push it to the undo stack
     * Clears the redo stack.
     * If a transaction is active, adds command to the transaction instead.
     * @param cmd Command to execute and track
     */
    void pushAndExecute(std::shared_ptr<ICommand> cmd);

    /**
     * @brief Push a command that the caller already executed.
     *
     * Same undo/redo bookkeeping as pushAndExecute, without running
     * execute(). For stepwise batches where members were applied one-by-one
     * (see CommandTransaction::markExecuted). Not valid inside an active
     * transaction.
     * @param cmd Already-executed command to track
     * @return true when the command was recorded on the undo stack; false
     *         when it was refused (null, not undoable, or a deferred
     *         transaction is active). Callers must not report the operation
     *         as undoable unless this returns true.
     */
    bool pushExecuted(std::shared_ptr<ICommand> cmd);

    /**
     * @brief Begin a transaction. All pushAndExecute calls until commitTransaction
     * will be batched into the transaction.
     * @param transaction The transaction to populate
     */
    void beginTransaction(std::shared_ptr<CommandTransaction> transaction);

    /**
     * @brief Commit the active transaction, executing all commands and adding
     * the transaction to the undo stack.
     */
    void commitTransaction();

    /**
     * @brief Rollback the active transaction without executing commands.
     */
    void rollbackTransaction();

    /**
     * @brief Check if a transaction is currently active
     */
    bool isTransactionActive() const;

    /**
     * @brief Perform undo
     * @return true if successful, false if nothing to undo
     */
    bool undo();

    /**
     * @brief Perform redo
     * @return true if successful, false if nothing to redo
     */
    bool redo();

    bool canUndo() const;
    bool canRedo() const;

    std::string getUndoName() const;
    std::string getRedoName() const;

    // Public accessors for history panel
    /** @brief Get the undo stack (most recent first). */
    const std::vector<std::shared_ptr<ICommand>>& getUndoStack() const { return m_undoStack; }
    /** @brief Get the redo stack (most recent first). */
    const std::vector<std::shared_ptr<ICommand>>& getRedoStack() const { return m_redoStack; }
    /**
     * @brief Pickable undo (SPEC-026): undo step @p index of the undo stack (0 = oldest) and keep every step
     * after it. If later steps touched what it touched, nothing changes and they are listed, unless
     * @p withDependants, which undoes them too (newest first). The undone steps leave the stack inside one new
     * step ("Undid: ..."), so undoing that brings them back. A failed undo leaves everything as it was.
     */
    PickedUndo undoJust(size_t index, bool withDependants = false);

    /** @brief Undo to a specific position in the undo stack. */
    void undoTo(int targetIndex);
    /** @brief Redo to a specific position in the redo stack. */
    void redoTo(int targetIndex);

    void clear();

    /**
     * @brief Bumped by every change to either stack (push, undo, redo, clear, truncation).
     *
     * Truer than the two depths, which a new command at the history limit leaves unchanged: the
     * oldest command goes and the newest arrives. Callers that cache an answer computed from the
     * history compare this instead of the sizes.
     */
    uint64_t mutationCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_mutations;
    }

    /**
     * @brief How many undo entries a history limit has thrown away, ever.
     *
     * A dropped entry's edit is still applied, so the stack stops describing everything that was done: a count
     * of "steps since the save" measured from it would be short. Callers that cached a count compare this with
     * the value they saw and stop claiming an exact number once it moves past it.
     */
    uint64_t droppedCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_dropped;
    }

    /**
     * @brief Set maximum number of commands in history
     * @param size Maximum number of commands (0 = unlimited)
     */
    void setMaxHistorySize(size_t size);

    /**
     * @brief Set maximum memory usage for history
     * @param bytes Maximum bytes (0 = unlimited, default = 100MB)
     */
    void setMaxHistoryMemory(size_t bytes);

    /**
     * @brief Get current memory usage of history
     * @return Approximate memory usage in bytes
     */
    size_t getHistoryMemoryUsage() const;

    // Callbacks for UI updates
    using StateChangedCallback = std::function<void()>;
    /**
     * @brief Register a state-changed listener.
     *
     * Listeners only ever accumulate: several unrelated subsystems observe this
     * history (project dirty tracking, the history panel, the mixer panel, the
     * piano roll) and none of them can know about the others. There is
     * deliberately no "replace all listeners" entry point — the previous
     * setOnStateChanged() silently destroyed every earlier registration, and
     * whichever subsystem happened to initialise last won.
     */
    void addOnStateChanged(StateChangedCallback cb);

    /**
     * @brief Called just before a step joins the history or an undo/redo runs, on the calling thread and off the locks.
     *
     * For an edit still in progress (a scroll on a plugin knob) to be recorded first, in the order it was made. @p
     * stepping is true for undo and redo. What it pushes does not call it again.
     */
    void setOnBeforeChange(std::function<void(bool stepping)> cb) { m_onBeforeChange = std::move(cb); }

private:
    std::vector<std::shared_ptr<ICommand>> m_undoStack;
    std::vector<std::shared_ptr<ICommand>> m_redoStack;

    std::shared_ptr<CommandTransaction> m_activeTransaction;
    int m_transactionNestingLevel = 0;

    uint64_t m_mutations = 0;
    uint64_t m_dropped = 0; ///< undo entries a limit removed; never reset, so a cached count sees it move
    size_t m_maxHistorySize = 100;
    size_t m_maxHistoryMemory = 100 * 1024 * 1024; // 100MB default

    mutable std::mutex m_mutex;
    mutable std::mutex m_operationMutex;
    std::vector<StateChangedCallback> m_onStateChangedCallbacks;

    std::function<void(bool)> m_onBeforeChange;
    std::atomic<bool> m_inBeforeChange{false};
    void beforeChange(bool stepping);

    void trimHistory();
    void trimHistoryByMemory();
    size_t calculateMemoryUsage() const;

    /**
     * @brief Invoke every state-changed listener, off the lock.
     *
     * Snapshots the listener list under m_mutex and invokes the copies with the
     * lock released. Both halves matter: callbacks re-enter this class to ask
     * canUndo()/getUndoName(), so calling them under the lock deadlocks, and
     * iterating the live vector unlocked races with a registration that
     * reallocates it.
     */
    void notifyStateChanged();
};

} // namespace Audio
} // namespace Aestra
