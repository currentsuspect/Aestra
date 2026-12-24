// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"
#include "../../AestraPlat/include/AestraPlatform.h"
#include "NUIIcon.h"
#include <string>
#include <functional>
#include <memory>

namespace AestraUI {

/**
 * Custom title bar for Aestra windows
 * Provides window controls (minimize, maximize, close) and drag functionality
 */
class NUICustomTitleBar : public NUIComponent {
public:
    NUICustomTitleBar();
    ~NUICustomTitleBar() = default;

    // Title bar properties
    void setTitle(const std::string& title);
    std::string getTitle() const { return title_; }
    void setMembershipBadge(const std::string& tier, const std::string& status, bool verified);
    /** @brief The open project and whether its changes are saved. @p note, when set,
        replaces Saved/Unsaved (e.g. "Recovered"). */
    void setProjectStatus(const std::string& name, bool modified, const std::string& note = {});
    /** @brief The open branch and version, shown as a chip beside the project name (empty branch hides it).
        Clicking it calls the handler set with setOnVersionChip, with the chip's left edge. */
    void setVersionChip(const std::string& branch, const NUIColor& branchColor, const std::string& version);
    void setOnVersionChip(std::function<void(float)> callback) { onVersionChip_ = std::move(callback); }
    
    void setHeight(float height);
    float getHeight() const { return height_; }
    
    // Window control callbacks
    void setOnMinimize(std::function<void()> callback) { onMinimize_ = callback; }
    void setOnMaximize(std::function<void()> callback) { onMaximize_ = callback; }
    void setOnClose(std::function<void()> callback) { onClose_ = callback; }
    void setOnDrag(std::function<void(int, int)> callback) { onDrag_ = callback; }
    
    // Menu callbacks
    void setOnFileMenu(std::function<void()> callback) { onFileMenu_ = callback; }
    void setOnEditMenu(std::function<void()> callback) { onEditMenu_ = callback; }
    void setOnViewMenu(std::function<void()> callback) { onViewMenu_ = callback; }
    
    // Context Menu callback
    using ContextCallback = std::function<void(const NUIPoint&)>;
    void setOnContextRequested(ContextCallback callback) { onContextRequested_ = callback; }

    // Export callback
    void setOnExportRequested(std::function<void()> callback) { onExportRequested_ = callback; }

    /// A small "Muse" sign beside the project while an assistant is connected. The project's name makes room for it:
    /// what is connected to the song always shows. The click gets the sign's left edge, to open something under it.
    void setMuseConnected(bool connected);
    void setOnMuseSign(std::function<void(float)> callback) { onMuseSign_ = std::move(callback); }

    // Membership callback
    void setOnMembershipClicked(std::function<void()> callback) { onMembershipClicked_ = callback; }

    // Export progress state
    void setExportProgress(float progress);  // 0.0 - 1.0, -1 for indeterminate
    void setExporting(bool exporting);
    bool isExporting() const { return isExporting_; }

    // Window state
    void setMaximized(bool maximized);
    bool isMaximized() const { return isMaximized_; }

    // Hit Testing
    Aestra::HitTestResult hitTest(const NUIPoint& point);

    // Component overrides
    void onUpdate(double deltaTime) override;
    void onRender(NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;

private:
    // Title bar content
    std::string title_;
    std::string membershipTier_;
    std::string membershipStatus_;
    bool membershipVerified_;
    std::string projectName_;
    std::string projectNote_;
    bool projectModified_ = false;
    std::string chipBranch_, chipVersion_;
    NUIColor chipColor_;
    NUIRect versionChipRect_;
    bool chipHovered_ = false;
    std::function<void(float)> onVersionChip_;
    bool museConnected_ = false;
    bool museHovered_ = false;
    NUIRect museSignRect_;
    std::function<void(float)> onMuseSign_;
    float height_;
    
    // Window controls
    bool isMaximized_;
    NUIRect minimizeButtonRect_;
    NUIRect maximizeButtonRect_;
    NUIRect closeButtonRect_;
    
    // Menu item rects (for hit testing)
    NUIRect menuFileRect_;
    NUIRect menuEditRect_;
    NUIRect menuViewRect_;
    int hoveredMenuIndex_ = -1;  // -1 = none, 0 = File, 1 = Edit, 2 = View
    
    // Window control icons
    std::shared_ptr<NUIIcon> minimizeIcon_;
    std::shared_ptr<NUIIcon> maximizeIcon_;
    std::shared_ptr<NUIIcon> restoreIcon_;
    std::shared_ptr<NUIIcon> closeIcon_;
    // App icon (left side of title bar)
    std::shared_ptr<NUIIcon> appIcon_;
    
    // Hover states
    enum class HoverButton {
        None,
        Minimize,
        Maximize,
        Close
    };
    HoverButton hoveredButton_;
    
    // Drag state
    bool isDragging_;
    NUIPoint dragStartPos_;
    NUIPoint windowStartPos_;
    
    // Callbacks
    std::function<void()> onMinimize_;
    std::function<void()> onMaximize_;
    std::function<void()> onClose_;
    std::function<void(int, int)> onDrag_;
    
    // Menu callbacks
    std::function<void()> onFileMenu_;
    std::function<void()> onEditMenu_;
    std::function<void()> onViewMenu_;
    ContextCallback onContextRequested_;
    std::function<void()> onExportRequested_;

    // Export progress state
    bool isExporting_ = false;
    float exportProgress_ = 0.0f;      // 0.0 - 1.0
    float exportAnimPhase_ = 0.0f;     // For indeterminate animation
    NUIRect exportButtonRect_;
    bool exportHovered_ = false;
    bool exportAnimating_ = false;

    // Membership status cluster
    bool m_statusHovered = false;
    NUIRect m_statusClusterRect;
    std::function<void()> onMembershipClicked_;
    
    // Helper methods
    void updateButtonRects();
    void drawMuseSign(NUIRenderer& renderer, float right, float textY);
    void drawWindowControls(NUIRenderer& renderer);
    bool isPointInButton(const NUIPoint& point, const NUIRect& buttonRect);
    void handleButtonClick(const NUIRect& buttonRect);
    void createIcons();
};

} // namespace AestraUI
