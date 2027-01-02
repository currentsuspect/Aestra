// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <memory>
#include <vector>
#include <functional>
#include <string>
#include <unordered_set>
#include <set>
#include <unordered_map>

#include "../AestraUI/Core/NUIComponent.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "PatternSource.h"
#include "ClipSource.h"
#include "Models/ClipInstance.h"
#include "../Core/SelectionModel.h"
#include "PatternIdeas.h"

// Forward declarations to avoid circular deps and build errors
namespace AestraUI {
    class NUISegmentedControl;
    class NUIButton;
    class NUIIcon;
    class NUIContextMenu;
}

namespace Aestra {
namespace Audio {

class TrackManager;

class PatternBrowserPanel : public AestraUI::NUIComponent, public AestraUI::IDropTarget {
public:
    PatternBrowserPanel(TrackManager* trackManager = nullptr);
    ~PatternBrowserPanel() override;

    // Refresh lists
    void refreshPatterns();
    void refreshClips();

    // Callbacks
    void setOnPatternSelected(std::function<void(Aestra::Audio::PatternID)> callback) { m_onPatternSelected = callback; }
    void setOnPatternDragStart(std::function<void(Aestra::Audio::PatternID)> callback) { m_onPatternDragStart = callback; }
    void setOnPatternDoubleClick(std::function<void(Aestra::Audio::PatternID)> callback) { m_onPatternDoubleClick = callback; }
    void setOnPatternPreviewRequested(std::function<void(Aestra::Audio::PatternID)> callback) { m_onPatternPreviewRequested = std::move(callback); }
    void setOnPatternPlaceOnTimelineRequested(std::function<void(Aestra::Audio::PatternID)> callback) { m_onPatternPlaceOnTimelineRequested = std::move(callback); }
    
    // Clip callbacks
    void setOnClipDragStart(std::function<void(Aestra::Audio::ClipSourceID)> callback) { m_onClipDragStart = callback; }
    void setOnClipPreviewRequested(std::function<void(const std::string&)> callback) { m_onClipPreviewRequested = std::move(callback); }
    void setOnClipPlaceOnTimelineRequested(std::function<void(const std::string&, const std::string&)> callback) { m_onClipPlaceOnTimelineRequested = std::move(callback); }
    void setOnClipShowInFileBrowserRequested(std::function<void(const std::string&)> callback) { m_onClipShowInFileBrowserRequested = std::move(callback); }

    // Currently selected item
    Aestra::Audio::PatternID getSelectedPatternId() const { return m_selectedPatternId; }
    Aestra::Audio::ClipSourceID getSelectedClipId() const { return m_selectedClipId; }
    /// notify=false is a mirror of the pattern being edited elsewhere: it shows only while no other surface holds
    /// the one selection (Selection System Spec decision 2, no linked selections).
    void setSelectedPatternId(Aestra::Audio::PatternID patternId, bool notify = false);
    /// Join the one selection (spec slice 3): a pattern or clip picked here is the active selection, and selecting in
    /// any other surface clears this panel's. Null leaves the panel standalone.
    void setSelectionModel(Aestra::SelectionModel* model);
    static uint64_t patternSelectionKey(Aestra::Audio::PatternID id) { return id.value & ~kClipKeyBit; }
    static uint64_t clipSelectionKey(Aestra::Audio::ClipSourceID id) { return id.isValid() ? (id.value | kClipKeyBit) : 0; }
    bool isClipBinEmpty() const;
    bool usesCompactRail() const;
    void showPatternsTab();
    void showClipsTab();
    void setSearchQuery(const std::string& query);

    /// One line of the pattern list.
    struct PatternRow {
        enum class Kind { Idea, Version, Pieces, Piece };
        Kind kind = Kind::Idea;
        size_t idea = 0;    ///< in shownIdeas()
        size_t version = 0; ///< in that idea's versions, or pieces
        float top = 0.0f, height = 0.0f;
        std::vector<uint64_t> patterns; ///< what it stands for; the first is picked, dragged and opened
    };
    const std::vector<PatternRow>& patternRows() const { return m_rows; }
    const std::vector<PatternIdeas::Idea>& shownIdeas() const { return m_shownIdeas; }
    uint32_t ideaColor(size_t shown) const; ///< in shownIdeas()
    void setPatternFilter(PatternIdeas::Filter filter);
    PatternIdeas::Filter patternFilter() const { return m_patternFilter; }
    void toggleRow(size_t row); ///< open or close an idea, or its short pieces

    // IDropTarget Implementation
    AestraUI::DropFeedback onDragEnter(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) override;
    AestraUI::DropFeedback onDragOver(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) override;
    void onDragLeave() override;
    AestraUI::DropResult onDrop(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) override;
    AestraUI::NUIRect getDropBounds() const override;

protected:
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    void onResize(int width, int height) override;
    void onUpdate(double deltaTime) override;
    void onThemeChanged(const AestraUI::NUIThemeProperties& theme) override;

private:
    TrackManager* m_trackManager = nullptr;
    
    enum class BrowserMode {
        Clips = 0,
        Patterns = 1
    };
    BrowserMode m_mode = BrowserMode::Clips; // Default to Clips
    
    std::shared_ptr<AestraUI::NUISegmentedControl> m_modeToggle;

    // Pattern list: one row for each idea; an opened one shows its versions and the pieces cutting left (PatternIdeas.h)
    std::vector<PatternIdeas::Idea> m_ideas;
    std::vector<PatternIdeas::Idea> m_shownIdeas; ///< after the filter and the search
    std::vector<PatternRow> m_rows;
    PatternIdeas::Filter m_patternFilter = PatternIdeas::Filter::All;
    std::set<uint64_t> m_openIdeas, m_openPieces; ///< by Idea::key
    std::set<uint64_t> m_madeHere;                ///< new patterns stay in the list while still empty
    struct NotePicture {
        std::vector<AestraUI::NUIRect> notes; ///< 0..1 across and down
        uint32_t colorArgb = 0;               ///< the channel most of its notes play through (0: none)
    };
    std::unordered_map<uint64_t, NotePicture> m_pictures;
    std::unordered_map<uint64_t, uint32_t> m_ideaColors; ///< by Idea::key (0: none)
    uint32_t laneColor(const PlaylistLaneID& laneId) const;
    std::vector<AestraUI::NUIRect> m_filterRects; ///< the four filters, as last drawn
    double beatsPerBar() const;
    double m_sinceSignature = 0.0;
    size_t m_patternSignature = 0; ///< the notes and places the list was made from
    int m_hoveredRow = -1;

    size_t patternSignature() const;
    void rebuildPatternRows();
    int patternRowAt(float windowY) const;
    AestraUI::NUIRect patternRowRect(size_t row) const;
    bool isRowSelected(const PatternRow& row) const;
    void drawPicture(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& box, uint64_t patternId, double windowBeats, double lengthBeats, bool dim) const;
    void drawPatternRow(AestraUI::NUIRenderer& renderer, const PatternRow& row, const AestraUI::NUIRect& rect, bool hovered);
    void drawPatternFilters(AestraUI::NUIRenderer& renderer);
    bool pressPatternArea(const AestraUI::NUIMouseEvent& event);
    float listContentHeight() const;
    std::string patternName(uint64_t patternId) const;

    // Clip list
    struct ClipEntry {
        Aestra::Audio::ClipSourceID id;
        std::string name;
        std::string filename;
        uint32_t sampleRate;
        uint32_t numChannels;
        double duration;
        bool isPlacedOnTimeline = false;
    };
    std::vector<ClipEntry> m_clips;
    std::string m_searchQuery;
    std::vector<size_t> m_filteredClipIndices;

    Aestra::Audio::PatternID m_selectedPatternId;
    Aestra::Audio::ClipSourceID m_selectedClipId;
    static constexpr uint64_t kClipKeyBit = 1ULL << 63;  // patterns and clips share the surface, never an id
    Aestra::SelectionModel* m_selectionModel = nullptr;
    Aestra::Subscription m_selectionSub;
    bool m_pushingSelection = false;
    void pickPattern(Aestra::Audio::PatternID id, Aestra::Reason reason);  // select here, take the one selection
    void pickClip(Aestra::Audio::ClipSourceID id, Aestra::Reason reason);
    void pushSelection(Aestra::Reason reason);
    void onSelectionModelChanged(const Aestra::SelectionChange* change);
    Aestra::Audio::ClipSourceID m_hoveredClipId;
    
    // UI Layout
    float m_headerHeight = 40.0f; // Header now contains Buttons
    float m_footerHeight = 0.0f;
    float m_itemHeight = 38.0f;
    float m_scrollOffset = 0.0f;
    float m_targetScrollOffset = 0.0f;
    
    // Callbacks
    std::function<void(Aestra::Audio::PatternID)> m_onPatternSelected;
    std::function<void(Aestra::Audio::PatternID)> m_onPatternDragStart;
    std::function<void(Aestra::Audio::PatternID)> m_onPatternDoubleClick;
    std::function<void(Aestra::Audio::PatternID)> m_onPatternPreviewRequested;
    std::function<void(Aestra::Audio::PatternID)> m_onPatternPlaceOnTimelineRequested;
    std::function<void(Aestra::Audio::ClipSourceID)> m_onClipDragStart;
    std::function<void(const std::string&)> m_onClipPreviewRequested;
    std::function<void(const std::string&, const std::string&)> m_onClipPlaceOnTimelineRequested;
    std::function<void(const std::string&)> m_onClipShowInFileBrowserRequested;
    
    // Buttons (Patterns mode)
    std::shared_ptr<AestraUI::NUIButton> m_createButton;
    std::shared_ptr<AestraUI::NUIButton> m_duplicateButton;
    std::shared_ptr<AestraUI::NUIButton> m_deleteButton;
    
    // Icons
    std::shared_ptr<AestraUI::NUIIcon> m_addIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_copyIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_trashIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_midiIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_audioIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_playIcon;
    
    // Theme colors
    AestraUI::NUIColor m_backgroundColor;
    AestraUI::NUIColor m_textColor;
    AestraUI::NUIColor m_borderColor;
    AestraUI::NUIColor m_selectedColor;
    
    // Drag state
    bool m_isDragging = false;
    Aestra::Audio::PatternID m_dragPatternId;
    Aestra::Audio::ClipSourceID m_dragClipId;
    
    // Improved drag logic
    bool m_dragPotential = false;
    AestraUI::NUIPoint m_dragStartPos;
    
    // Double-click detection
    double m_lastClickTime = 0.0;
    Aestra::Audio::PatternID m_lastClickedPatternId;
    Aestra::Audio::ClipSourceID m_lastClickedClipId;
    
    // Drag visual feedback
    bool m_isDragOver = false;
    bool m_dropTargetRegistered = false;
    std::unordered_set<uint64_t> m_removedClipSourceIds;
    std::unordered_set<uint64_t> m_removedPatternIds;
    std::shared_ptr<AestraUI::NUIContextMenu> m_clipContextMenu;
    std::shared_ptr<AestraUI::NUIContextMenu> m_patternContextMenu;

    void renderHeader(AestraUI::NUIRenderer& renderer);
    void renderContent(AestraUI::NUIRenderer& renderer);
    void renderPatternList(AestraUI::NUIRenderer& renderer);
    void renderClipList(AestraUI::NUIRenderer& renderer);
    void rebuildFilteredItems();
    const std::vector<size_t>& getFilteredClipIndices() const { return m_filteredClipIndices; }

    void renderClipItem(AestraUI::NUIRenderer& renderer, const ClipEntry& entry, float y, bool selected, bool hovered);
    
    void switchMode(BrowserMode mode);
    void ensureDropTargetRegistration();
    void showClipContextMenu(const ClipEntry& entry, const AestraUI::NUIPoint& position);
    void showPatternContextMenu(const PatternRow& row, const AestraUI::NUIPoint& position);
};

} // namespace Audio
} // namespace Aestra
