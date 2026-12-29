// ¶¸ 2025 Aestra Studios ƒ?" All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"
#include "TrackColorPalette.h"
#include "NUIContextMenu.h"
#include "InlineRename.h"
#include <string>

namespace AestraUI {

/**
 * @brief Mixer strip header: color chip + track name + routing label.
 */
class UIMixerHeader : public NUIComponent {
public:
    UIMixerHeader();

    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override { cacheThemeColors(); NUIComponent::onThemeChanged(theme); }
    bool onMouseEvent(const NUIMouseEvent& event) override;

    void setTrackName(std::string name);
    void setRouteName(std::string route);
    void setTrackColor(uint32_t argb);
    void setTrackColorIndex(int index);
    void setSelected(bool selected);
    /// A muted strip lays a dimming overlay over the name; a selected name then uses textPrimary, not the accent,
    /// so it stays legible (CodeRabbit, #1570: the accent fell to ~2:1 under the overlay).
    void setMuted(bool muted);
    void setIsMaster(bool isMaster);
    /// Narrow density: tight padding, a smaller face, long names split over two lines.
    void setCompact(bool compact) { if (compact != m_compact) { m_compact = compact; repaint(); } }

    // Fired when user picks a color from the context menu
    std::function<void(int colorIndex)> onColorChanged;
    /// Double-click the name, or "Rename" in the right-click menu: the panel opens the rename field over the plate.
    std::function<void()> onRenameRequested;
    /// "Delete channel" in the right-click menu. The master has none.
    std::function<void()> onDeleteRequested;
    /// The tag under the name was clicked. Only a tag that leads somewhere sets it ("No sound here").
    std::function<void()> onTagClicked;
    /// The channel's menu (rename, colour, delete); the strip opens it for a right-click on its own background too.
    void showMenu(const NUIPoint& at);

private:
    std::string m_name;
    std::string m_route;
    NUIRect m_tagRect; ///< where the tag was drawn
    int m_colorIndex{-1};
    uint32_t m_trackColorArgb{0xFF808080};
    bool m_selected{false};
    bool m_muted{false};
    bool m_isMaster{false};
    bool m_compact{false};

    std::shared_ptr<NUIContextMenu> m_colorMenu;
    DoubleClickTimer m_doubleClick; ///< double-click the name to rename

    // Cached theme colors
    NUIColor m_text;
    NUIColor m_textSecondary;
    NUIColor m_selectedText;

    void cacheThemeColors();
    static NUIColor colorFromARGB(uint32_t argb);
};

} // namespace AestraUI
