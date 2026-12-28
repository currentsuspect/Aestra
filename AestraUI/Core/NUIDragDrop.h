// Copyright 2025 Aestra Studios - All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"
#include <vector>
#include <optional>
#include <string>
#include <memory>
#include <functional>
#include <any>

namespace AestraUI {

class NUIComponent;
class NUIRenderer;

/**
 * @brief Types of data that can be dragged
 */
enum class DragDataType {
    None,
    File,           // File from browser (path string)
    Project,        // Aestra project from the browser: dropped on the timeline, it opens
    MidiClip,       // MIDI clip being moved
    Pattern,        // Pattern from browser (to timeline)
    Plugin,         // Plugin from browser
    AudioSourceRoute, // Audio-pattern source being routed to a mixer insert
    Custom          // User-defined data
};

/**
 * @brief Data payload for drag operations
 */
struct DragData {
    DragDataType type = DragDataType::None;
    std::string filePath;           // For file drags
    std::string displayName;        // Shown on the drag chip
    double contentSeconds = 0.0;    // Length of a dragged sound when its header tells it; 0 = not known until decoded
    NUIColor accentColor;           // Visual feedback color
    std::any customData;            // For extensibility

    std::string sourceClipIdString; // Plugin drags carry the plugin identifier here

    // Original dimensions for visual preview
    float previewWidth = 100.0f;
    float previewHeight = 30.0f;
    
    bool isValid() const { return type != DragDataType::None; }
};



/**
 * @brief Result of a drop operation
 */
struct DropResult {
    bool accepted = false;
    int targetTrackIndex = -1;
    double targetTimePosition = 0;
    std::string message;
};

/**
 * @brief Visual feedback during drag over a target
 */
enum class DropFeedback {
    None,           // Not over a valid target
    Copy,           // Will copy (file drop)
    Move,           // Will move (clip reposition)
    Invalid         // Over target but can't drop here
};

/**
 * @brief Interface for components that can receive drops
 */
class IDropTarget {
public:
    virtual ~IDropTarget() = default;
    
    /**
     * Called when drag enters the target area
     * @return Feedback to show to user
     */
    virtual DropFeedback onDragEnter(const DragData& data, const NUIPoint& position) = 0;
    
    /**
     * Called continuously while dragging over target
     * @return Updated feedback based on position
     */
    virtual DropFeedback onDragOver(const DragData& data, const NUIPoint& position) = 0;
    
    /**
     * Called when drag leaves the target area
     */
    virtual void onDragLeave() = 0;
    
    /**
     * Called when drop occurs
     * @return Result of the drop operation
     */
    virtual DropResult onDrop(const DragData& data, const NUIPoint& position) = 0;
    
    /**
     * Get the component's bounds for hit testing
     */
    virtual NUIRect getDropBounds() const = 0;

    /// The next file of a drop of several, whose first landed at @p position (@p index counts from 1). A target that has a
    /// place of its own for each says how it went; one that holds a single thing leaves it to the target around it.
    virtual std::optional<DropResult> onDropAnother(const DragData&, const NUIPoint& /*position*/, int /*index*/) { return std::nullopt; }

    /// True when the target draws the thing itself where it will land (the timeline's clip), so the pointer need not
    /// carry it as well.
    virtual bool drawsLandingPreview() const { return false; }
};

/**
 * @brief Global drag-and-drop manager (singleton)
 * 
 * Coordinates drag operations between components.
 * Handles visual feedback and drop target detection.
 */
class NUIDragDropManager {
public:
    static NUIDragDropManager& getInstance();
    
    // Drag lifecycle
    void beginDrag(const DragData& data, const NUIPoint& startPosition, NUIComponent* source);
    void updateDrag(const NUIPoint& position);
    void endDrag(const NUIPoint& position);

    /// Files let go over the window by another program: no drag to follow, only where they landed. Returns how many
    /// were taken; @p refusal gets the reason of the last one that was not.
    int dropFiles(const std::vector<DragData>& files, const NUIPoint& position, std::string* refusal = nullptr);

    // Why a drop at @p position would land nowhere, in one line for the log: every registered target under the
    // pointer and why it cannot take the drop (hidden, takes no pointer, transparent, covered by what is drawn
    // on top), or that none is there. endDrag logs it whenever a started drag finds no target.
    std::string describeDropPoint(const NUIPoint& position);
    void cancelDrag();
    
    // State queries
    bool isDragging() const { return m_isDragging; }
    const DragData& getDragData() const { return m_dragData; }
    NUIPoint getDragPosition() const { return m_currentPosition; }
    NUIPoint getDragOffset() const { return m_dragOffset; }
    DropFeedback getCurrentFeedback() const { return m_currentFeedback; }
    
    // Drop target registration
    void registerDropTarget(std::weak_ptr<IDropTarget> target);
    void unregisterDropTarget(IDropTarget* target);
    
    // For what the pointer carries (Source/Components/DragChip.h)
    NUIPoint getDragStartPosition() const { return m_startPosition; }
    /// The target under the pointer takes this drop and is drawing it where it will land.
    bool targetShowsLanding() const;
    /// How the last drag ended: taken by a target, or not (refused, released over nothing, cancelled).
    bool lastDropAccepted() const { return m_lastDropAccepted; }
    
    // Callbacks
    void setOnDragStart(std::function<void(const DragData&)> callback) { m_onDragStart = callback; }
    void setOnDragEnd(std::function<void(const DragData&, const DropResult&)> callback) { m_onDragEnd = callback; }
    
    // Drag threshold (minimum distance before drag starts)
    void setDragThreshold(float threshold) { m_dragThreshold = threshold; }
    float getDragThreshold() const { return m_dragThreshold; }
    
    // Check if we've exceeded drag threshold
    bool hasDragStarted() const { return m_dragStarted; }
    
private:
    NUIDragDropManager();
    ~NUIDragDropManager() = default;
    NUIDragDropManager(const NUIDragDropManager&) = delete;
    NUIDragDropManager& operator=(const NUIDragDropManager&) = delete;
    
    /// The target on top on screen at @p position: the nearest registered target holding the topmost component
    /// there (#1328). Targets outside one shared component tree fall back to the most recently registered.
    std::shared_ptr<IDropTarget> findTargetAt(const NUIPoint& position);
    void updateCurrentTarget(const NUIPoint& position);
    
    // State
    bool m_isDragging = false;
    bool m_dragStarted = false;     // True after threshold exceeded
    bool m_lastDropAccepted = false;
    DragData m_dragData;
    NUIPoint m_startPosition;
    NUIPoint m_currentPosition;
    NUIPoint m_dragOffset;          // Offset from mouse to drag origin
    float m_dragThreshold = 5.0f;   // Pixels before drag starts
    
    // Current target
    std::weak_ptr<IDropTarget> m_currentTarget;
    DropFeedback m_currentFeedback = DropFeedback::None;
    
    // Registered targets (weak_ptr to avoid ownership, expired entries are pruned during lookups)
    std::vector<std::weak_ptr<IDropTarget>> m_dropTargets;
    
    // Source component
    std::weak_ptr<NUIComponent> m_sourceComponent;
    
    // Callbacks
    std::function<void(const DragData&)> m_onDragStart;
    std::function<void(const DragData&, const DropResult&)> m_onDragEnd;
};

} // namespace AestraUI
