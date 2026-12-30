// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIContextMenu.h"

#include <optional>
#include "../Graphics/NUIDepth.h"
#include "NUIScrollbar.h"
#include "NUIButton.h"
#include "NUISegmentedControl.h"
#include <cctype>
#include <chrono>
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include <algorithm>

#ifdef _WIN32
#include <Windows.h>
#endif
#include <cmath>
#include <iostream>

namespace AestraUI {

namespace {
/** @brief Narrowest a menu is drawn, so a two-word menu still reads as a menu. */
constexpr float kMenuMinWidth = 132.0f;
/** @brief Widest, before long labels would start dominating the window. */
constexpr float kMenuMaxWidth = 380.0f;
/** @brief Clear space between a label and its shortcut. */
constexpr float kMenuShortcutGap = 28.0f;
constexpr float kMenuArrowSize = 12.0f;
// Design Spec, Menu (locked): a floating card, 10 to 12px round, rows inset by its 4 to 6px padding and rounded 6px.
constexpr float kCardRadius = 10.0f;
constexpr float kCardPad = 5.0f;
constexpr float kRowRadius = 6.0f;
constexpr float kSubmenuGap = 4.0f;

// Rule 8: the press that closed a button's menu was on that button. Its release reaches the button, which would open
// the menu again; the button's next attachAndShow() reads this and opens nothing, so the second click closes.
struct OpenerDismissal {
    NUIRect rect{};
    std::chrono::steady_clock::time_point at{};
    bool set = false;
};
OpenerDismissal g_openerDismissal;

bool sameRect(const NUIRect& a, const NUIRect& b) {
    return std::abs(a.x - b.x) < 0.5f && std::abs(a.y - b.y) < 0.5f && std::abs(a.width - b.width) < 0.5f &&
           std::abs(a.height - b.height) < 0.5f;
}

// The front-most visible component under @p p, menus aside: where an outside press would have landed.
NUIComponent* deepestAt(NUIComponent* node, const NUIPoint& p) {
    const auto& children = node->getChildren();
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        NUIComponent* child = it->get();
        if (!child || !child->isVisible() || dynamic_cast<NUIContextMenu*>(child)) continue;
        if (child->getBounds().contains(p)) return deepestAt(child, p);
    }
    return node;
}

} // namespace


// ============================================================================
// NUIContextMenuItem Implementation
// ============================================================================

NUIContextMenuItem::NUIContextMenuItem(const std::string& text, Type type)
    : text_(text)
    , type_(type)
{
}

void NUIContextMenuItem::setText(const std::string& text)
{
    text_ = text;
}

void NUIContextMenuItem::setType(Type type)
{
    type_ = type;
}

void NUIContextMenuItem::setEnabled(bool enabled)
{
    enabled_ = enabled;
}

void NUIContextMenuItem::setVisible(bool visible)
{
    visible_ = visible;
}

void NUIContextMenuItem::setChecked(bool checked)
{
    checked_ = checked;
}

void NUIContextMenuItem::setShortcut(const std::string& shortcut)
{
    shortcut_ = shortcut;
}

void NUIContextMenuItem::setIcon(const std::string& iconPath)
{
    iconPath_ = iconPath;
}

void NUIContextMenuItem::setIconObject(std::shared_ptr<NUIIcon> icon)
{
    icon_ = icon;
}

void NUIContextMenuItem::setSubmenu(std::shared_ptr<NUIContextMenu> submenu)
{
    submenu_ = submenu;
}

void NUIContextMenuItem::setOnClick(std::function<void()> callback)
{
    onClickCallback_ = callback;
}

void NUIContextMenuItem::setRadioGroup(const std::string& group)
{
    radioGroup_ = group;
}

// ============================================================================
// NUIContextMenu Implementation
// ============================================================================

NUIContextMenu::NUIContextMenu()
    : NUIComponent()
{
    setSize(200, 100); // Default size
    setDropPassThrough(true); // isVisible_ shadows isVisible(): a closed menu left in the tree must not swallow drops
    
    // Apply Aestra theme colors - using the new layered system
    auto& themeManager = NUIThemeManager::getInstance();
    // The same values onThemeChanged applies (Design Spec, Menu), so a menu is right before any theme change.
    backgroundColor_ = themeManager.getColor("surfaceTertiary");
    borderRadius_ = kCardRadius;
    itemHeight_ = themeManager.getCurrentTheme().layout.standardMenuRowHeight;
    borderColor_ = themeManager.getColor("borderStrong");
    textColor_ = themeManager.getColor("textPrimary");                // #E5E5E8 - Main text
    // The row hover is an overlay on the menu's elevated surface: a polarity-correct tint
    // (light on dark, dark on light). "controlHover" is a button fill meant for darker surfaces;
    // on this surface it was DARKER than the menu (RGB 23 vs 25), so hover was invisible.
    hoverColor_ = themeManager.getColor("hover");
    separatorColor_ = themeManager.getColor("borderSubtle");          // #2c2c2f - Subtle dividers
    shortcutColor_ = themeManager.getColor("textMuted");
}

namespace {
constexpr float kPopInSeconds = 0.14f;
constexpr float kPopOutSeconds = 0.09f;
float easeOutCubic(float t) { const float u = 1.0f - std::clamp(t, 0.0f, 1.0f); return 1.0f - u * u * u; }
} // namespace

void NUIContextMenu::onRender(NUIRenderer& renderer)
{
    if (!isVisible_ && !closing_) return;

    if (needsMeasure_) measureAndFit(renderer);

    // Pop in from the opening corner; pop out in place.
    const NUIRect card = getBounds();
    const float e = closing_ ? 1.0f - std::clamp(closeElapsed_ / kPopOutSeconds, 0.0f, 1.0f) : easeOutCubic(popProgress_);
    const float scale = closing_ ? 0.98f + 0.02f * e : 0.97f + 0.03f * e;
    const float drop = closing_ ? 0.0f : -4.0f * (1.0f - e);
    const bool animated = e < 0.999f;
    if (animated) {
        renderer.setOpacity(e);
        renderer.pushTransform(card.x * (1.0f - scale), card.y * (1.0f - scale) + drop, scale);
    }

    drawBackground(renderer);

    // Tall menus keep their items inside the popup surface. Submenus are
    // rendered after the clip is cleared so they remain independent popups.
    const NUIRect bounds = getBounds();
    renderer.setClipRect({bounds.x + borderWidth_, bounds.y + borderWidth_,
                          std::max(0.0f, bounds.width - borderWidth_ * 2.0f),
                          std::max(0.0f, bounds.height - borderWidth_ * 2.0f)});
    for (int i = 0; i < getItemCount(); ++i)
    {
        auto item = getItem(i);
        if (item && item->isVisible())
        {
            if (item->getType() == NUIContextMenuItem::Type::Separator)
            {
                drawSeparator(renderer, i);
            }
            else
            {
                drawItem(renderer, item, i);
            }
        }
    }
    renderer.clearClipRect();

    const float contentHeight = calculateContentHeight();
    if (scrollable_ && contentHeight > bounds.height) {
        // A hint, not a control (owner, 5 Dec): a 3 px thumb in muted ink on a hairline track, tucked by the edge.
        const float sbW = 3.0f;
        const NUIRect gutter(bounds.right() - sbW - 4.0f, bounds.y + 10.0f, sbW,
                             std::max(1.0f, bounds.height - 20.0f));
        const float thumbHeight =
            std::max(kOverlayScrollbarMinThumb, gutter.height * (bounds.height / contentHeight));
        const float travel = std::max(0.0f, gutter.height - thumbHeight);
        const float progress = maximumScrollOffset() > 0.0f ? scrollOffset_ / maximumScrollOffset() : 0.0f;
        auto& tm = NUIThemeManager::getInstance();
        renderer.fillRoundedRect(gutter, sbW * 0.5f, tm.getColor("textSecondary").withAlpha(0.08f));
        renderer.fillRoundedRect(NUIRect(gutter.x, gutter.y + travel * progress, sbW, thumbHeight), sbW * 0.5f,
                                 tm.getColor("textSecondary").withAlpha(0.45f));
    }

    if (animated) {
        renderer.popTransform();
        renderer.setOpacity(1.0f);
    }
    if (closing_) return;

    // Render active submenu on top
    if (activeSubmenu_ && activeSubmenu_->isVisible())
    {
        activeSubmenu_->onRender(renderer);
    }
}

void NUIContextMenu::onThemeChanged(const NUIThemeProperties& theme)
{
    if (!customColors_) {
        backgroundColor_ = theme.surfaceTertiary;
        borderColor_ = theme.borderStrong;
        textColor_ = theme.textPrimary;
        hoverColor_ = theme.hover; // overlay tint, see the constructor
        separatorColor_ = theme.borderSubtle;
        shortcutColor_ = theme.textMuted;
        borderRadius_ = kCardRadius;
        itemHeight_ = theme.layout.standardMenuRowHeight;
        iconSize_ = 14.0f;                              // the mock's icon slot
        updateSize();
    }
    NUIComponent::onThemeChanged(theme);
}

bool NUIContextMenu::onMouseEvent(const NUIMouseEvent& event)
{
    if (!isVisible() || !isEnabled()) return false;

    // This UI tree lays popup/menu bounds in the same absolute/window space
    // as incoming mouse events, so hit-test against raw bounds here.
    NUIRect menuBounds = getBounds();
    
    // Give priority to submenu
    if (activeSubmenu_ && activeSubmenu_->isVisible())
    {
        if (activeSubmenu_->onMouseEvent(event))
        {
            return true;
        }
    }

    // Check if mouse is within our global bounds
    if (!menuBounds.contains(event.position)) {
        if (event.pressed) {
            if (isSubmenu_) { // a submenu: the press may be on its parent's rows, which handle it
                hide();
                return false;
            }
            if (openerRect_.width > 0.0f && openerRect_.contains(event.position))
                g_openerDismissal = {openerRect_, std::chrono::steady_clock::now(), true};
            NUIComponent* root = this;
            while (root->getParent()) root = root->getParent();
            const auto* under = dynamic_cast<NUIButton*>(deepestAt(root, event.position));
            hide();
            // Rule 8: a click anywhere else only closes the menu. On another menu's button it goes on through, so
            // that button opens its menu in the same click (Pattern to Unit, File to View).
            return !(under && under->opensMenu());
        }
        return false;
    }

    if (event.wheelDelta != 0.0f && scrollable_ && maximumScrollOffset() > 0.0f) {
        scrollOffset_ += event.wheelDelta > 0.0f ? -itemHeight_ : itemHeight_;
        clampScrollOffset();
        NUIPoint localPos = event.position;
        localPos.x -= menuBounds.x;
        localPos.y -= menuBounds.y;
        hoveredItemIndex_ = getItemAtPosition(localPos);
        setDirty(true);
        return true;
    }

    // Convert absolute/window position to menu-local for item lookup
    NUIPoint localPos = event.position;
    localPos.x -= menuBounds.x;
    localPos.y -= menuBounds.y;

    int itemIndex = getItemAtPosition(localPos);
    lastPointerX_ = event.position.x;
    {
        const auto row = getItem(itemIndex);
        const int chip = row && row->getType() == NUIContextMenuItem::Type::Choice ? choiceAt(itemIndex, lastPointerX_)
                         : row && row->getType() == NUIContextMenuItem::Type::Colors ? colorAt(itemIndex, lastPointerX_) : -1;
        if (chip != hoveredChoice_) {
            hoveredChoice_ = chip;
            setDirty(true);
        }
    }

    if (event.pressed && event.button == NUIMouseButton::Left)
    {
        pressedItemIndex_ = itemIndex;
        setDirty(true);
        return true;
    }
    else if (event.released && event.button == NUIMouseButton::Left)
    {
        if (pressedItemIndex_ == itemIndex && itemIndex >= 0)
        {
            handleItemClick(itemIndex);
        }
        pressedItemIndex_ = -1;
        setDirty(true);
        return true;
    }
    else if (event.button == NUIMouseButton::None)
    {
        if (itemIndex != hoveredItemIndex_)
        {
            hoveredItemIndex_ = itemIndex;
            if (itemIndex >= 0)
            {
                handleItemHover(itemIndex);
            }
            setDirty(true);
        }
        return true;
    }

    return true;
}

bool NUIContextMenu::onKeyEvent(const NUIKeyEvent& event)
{
    if (!isVisible() || !isEnabled()) return false;

    if (event.pressed)
    {
        switch (event.keyCode)
        {
            case NUIKeyCode::Escape:
                hide();
                return true;
            case NUIKeyCode::Up:
                navigateUp();
                return true;
            case NUIKeyCode::Down:
                navigateDown();
                return true;
            case NUIKeyCode::Home:
                keyTo(findSelectableItem(0, 1));
                ensureItemVisible(hoveredItemIndex_);
                setDirty(true);
                return true;
            case NUIKeyCode::End:
                keyTo(findSelectableItem(getItemCount() - 1, -1));
                ensureItemVisible(hoveredItemIndex_);
                setDirty(true);
                return true;
            case NUIKeyCode::Tab:
                if (event.modifiers & NUIModifiers::Shift) navigateUp();
                else navigateDown();
                return true;
            case NUIKeyCode::Right:
                if (stepColor(1)) return true;
                if (isSelectableItem(hoveredItemIndex_)) {
                    auto item = getItem(hoveredItemIndex_);
                    if (item && item->getType() == NUIContextMenuItem::Type::Submenu && item->getSubmenu()) {
                        showSubmenu(hoveredItemIndex_);
                    }
                }
                return true;
            case NUIKeyCode::Left:
                if (stepColor(-1)) return true;
                if (auto previous = previousFocus_.lock()) {
                    if (dynamic_cast<NUIContextMenu*>(previous.get())) {
                        hide();
                    }
                }
                return true;
            case NUIKeyCode::Enter:
            case NUIKeyCode::Space:
                if (isSelectableItem(hoveredItemIndex_))
                {
                    handleItemClick(hoveredItemIndex_);
                }
                return true;
            default:
                break;
        }
    }

    return false;
}

void NUIContextMenu::onMouseEnter()
{
    // Context menu doesn't need mouse enter handling
}

void NUIContextMenu::onMouseLeave()
{
    hoveredItemIndex_ = -1;
    setDirty(true);
}

void NUIContextMenu::addItem(std::shared_ptr<NUIContextMenuItem> item)
{
    items_.push_back(item);
    // Every add path (addSubmenu, addRadioItem, addCheckbox, addSeparator)
    // funnels through here, so a submenu attached after this menu was bound
    // inherits the owner and the attach order stops mattering.
    if (ownerBound_ && item) {
        if (const auto& submenu = item->getSubmenu()) {
            submenu->setOwner(owner_);
        }
    }
    updateLayout();
    setDirty(true);
}

void NUIContextMenu::addItem(const std::string& text, std::function<void()> callback)
{
    auto item = std::make_shared<NUIContextMenuItem>(text);
    item->setOnClick(callback);
    item->setDestructive(text.rfind("Delete", 0) == 0); // every Delete… verb reads the same, in every menu
    addItem(item);
}

void NUIContextMenu::addSeparator()
{
    auto separator = std::make_shared<NUIContextMenuItem>("", NUIContextMenuItem::Type::Separator);
    addItem(separator);
}

void NUIContextMenu::addSubmenu(const std::string& text, std::shared_ptr<NUIContextMenu> submenu)
{
    auto item = std::make_shared<NUIContextMenuItem>(text, NUIContextMenuItem::Type::Submenu);
    item->setSubmenu(submenu);
    
    // Chain Close: If an item in the submenu is clicked, close this parent menu too.
    submenu->setOnItemClick([this](std::shared_ptr<NUIContextMenuItem> clickedItem) {
        if (closeOnSelection_) {
            hide();
        }
        // Propagate the click event up if needed (optional, logic usually handled by leaf callback)
        if (onItemClickCallback_) {
            onItemClickCallback_(clickedItem);
        }
    });
    
    addItem(item);
}

void NUIContextMenu::addCheckbox(const std::string& text, bool checked, std::function<void(bool)> callback)
{
    auto item = std::make_shared<NUIContextMenuItem>(text, NUIContextMenuItem::Type::Checkbox);
    item->setChecked(checked);
    if (callback)
    {
        item->setOnClick([callback, checked]() { callback(!checked); });
    }
    addItem(item);
}

void NUIContextMenu::addRadioItem(const std::string& text, const std::string& group, bool selected, std::function<void()> callback)
{
    auto item = std::make_shared<NUIContextMenuItem>(text, NUIContextMenuItem::Type::Radio);
    item->setRadioGroup(group);
    item->setChecked(selected);
    item->setOnClick(callback);
    addItem(item);
}

void NUIContextMenu::addHeader(const std::string& text)
{
    addItem(std::make_shared<NUIContextMenuItem>(text, NUIContextMenuItem::Type::Header));
}

std::shared_ptr<NUIContextMenuItem> NUIContextMenu::addChoiceRow(const std::string& label,
                                                                 std::vector<std::string> choices, int chosen,
                                                                 std::function<void(int)> onChoose)
{
    auto item = std::make_shared<NUIContextMenuItem>(label, NUIContextMenuItem::Type::Choice);
    item->setChoices(std::move(choices), chosen, std::move(onChoose));
    addItem(item);
    return item;
}

void NUIContextMenu::clear()
{
    items_.clear();
    scrollOffset_ = 0.0f;
    hoveredItemIndex_ = -1;
    pressedItemIndex_ = -1;
    updateLayout();
    setDirty(true);
}

void NUIContextMenu::showAt(const NUIPoint& position)
{
    showAt(static_cast<int>(position.x), static_cast<int>(position.y));
}

void NUIContextMenu::showAt(int x, int y)
{
    if (closing_) finishClose(); // reopened while fading out: finish that close first
    // A menu its owner keeps is usually out of the tree while closed, so a theme change never reached it and it opened in
    // the old theme (the file browser's stayed white, owner 2026-12-22). Every open takes the theme in use.
    onThemeChanged(NUIThemeManager::getInstance().getCurrentTheme());
    popProgress_ = 0.0f;
    if (!exactPlacement_) { x += 6; y += 6; } // the first row opens clear of the pointer, not under it
    exactPlacement_ = false;
    updateLayout();
    scrollOffset_ = 0.0f;
    requestedPosition_ = NUIPoint(static_cast<float>(x), static_cast<float>(y));
    // Fit against the provisional size now so the menu is roughly placed even
    // before a renderer has measured it; measureAndFit() repeats this with real
    // metrics at the top of the first paint.
    fitInsideParent(NUISize(getBounds().width, getBounds().height));

    if (!isVisible_) {
        previousFocus_.reset();
        if (auto* focused = NUIComponent::getFocusedComponent(); focused && focused != this) {
            try {
                previousFocus_ = focused->shared_from_this();
            } catch (const std::bad_weak_ptr&) {
                // Stack-owned focus targets cannot be restored safely.
            }
        }
    }

    isVisible_ = true;
    NUIComponent::setPopupOpen(this, true);
    setDropPassThrough(false);
    keyTo(findSelectableItem(0, 1));
    ensureItemVisible(hoveredItemIndex_);
    pressedItemIndex_ = -1;
    setFocused(true);
    triggerShow();
    setDirty(true);
}

void NUIContextMenu::hide()
{
    const bool ownedFocus = ownsMenuFocus();
    auto previousFocus = previousFocus_.lock();
    // Mark the parent hidden before cascading so a submenu cannot restore focus
    // to an already-hidden menu.
    isVisible_ = false;
    NUIComponent::setPopupOpen(this, false);
    setDropPassThrough(true);
    hoveredItemIndex_ = -1;
    pressedItemIndex_ = -1;
    busyItemIndex_ = -1; // the job (if any) goes on; only this menu stops showing it
    busyFill_.set(-1.0f);
    hideSubmenu();
    // Fade out while still in the tree; the owner's on-hide clean-up (which usually detaches the menu) runs when the
    // fade ends. A menu that is not in a tree, or was never drawn, closes at once.
    if (getParent() && popProgress_ > 0.0f && !closing_) {
        closing_ = true;
        closeElapsed_ = 0.0f;
    } else if (!closing_) {
        triggerHide();
    }
    if (ownedFocus) {
        setFocused(false);
        if (previousFocus && previousFocus.get() != this && previousFocus->isVisible() && previousFocus->isEnabled()) {
            previousFocus->setFocused(true);
        }
    }
    previousFocus_.reset();
    setDirty(true);
}

void NUIContextMenu::setBackgroundColor(const NUIColor& color)
{
    backgroundColor_ = color;
    customColors_ = true;
    setDirty(true);
}

void NUIContextMenu::setBorderColor(const NUIColor& color)
{
    borderColor_ = color;
    customColors_ = true;
    setDirty(true);
}

void NUIContextMenu::setTextColor(const NUIColor& color)
{
    textColor_ = color;
    customColors_ = true;
    setDirty(true);
}

void NUIContextMenu::setHoverColor(const NUIColor& color)
{
    hoverColor_ = color;
    customColors_ = true;
    setDirty(true);
}

void NUIContextMenu::setSeparatorColor(const NUIColor& color)
{
    separatorColor_ = color;
    customColors_ = true;
    setDirty(true);
}

void NUIContextMenu::setShortcutColor(const NUIColor& color)
{
    shortcutColor_ = color;
    customColors_ = true;
    setDirty(true);
}

void NUIContextMenu::setBorderWidth(float width)
{
    borderWidth_ = width;
    setDirty(true);
}

void NUIContextMenu::setBorderRadius(float radius)
{
    borderRadius_ = radius;
    setDirty(true);
}

void NUIContextMenu::setItemHeight(float height)
{
    itemHeight_ = height;
    updateLayout();
    setDirty(true);
}

void NUIContextMenu::setItemPadding(float padding)
{
    itemPadding_ = padding;
    updateLayout();
    setDirty(true);
}

void NUIContextMenu::setIconSize(float size)
{
    iconSize_ = size;
    setDirty(true);
}

void NUIContextMenu::setAutoHide(bool autoHide)
{
    autoHide_ = autoHide;
}

void NUIContextMenu::setCloseOnSelection(bool close)
{
    closeOnSelection_ = close;
}

void NUIContextMenu::setMaxHeight(float height)
{
    maxHeight_ = std::max(1.0f, height);
    clampScrollOffset();
    updateLayout();
    setDirty(true);
}

void NUIContextMenu::setScrollable(bool scrollable)
{
    scrollable_ = scrollable;
    if (!scrollable_) scrollOffset_ = 0.0f;
    clampScrollOffset();
    updateLayout();
    setDirty(true);
}

void NUIContextMenu::setOnShow(std::function<void()> callback)
{
    onShowCallback_ = callback;
}

void NUIContextMenu::setOnHide(std::function<void()> callback)
{
    onHideCallback_ = callback;
}

void NUIContextMenu::setOwner(std::weak_ptr<NUIComponent> owner)
{
    owner_ = std::move(owner);
    // An empty handle (or a component not managed by shared_ptr, whose
    // weak_from_this() is empty) leaves the menu ungated rather than
    // permanently dead.
    ownerBound_ = !owner_.expired();

    // The owner has to reach the whole tree. A submenu is a separate
    // NUIContextMenu that receives mouse input directly (onMouseEvent forwards
    // to activeSubmenu_) and consults its OWN gate, so binding only the parent
    // leaves every submenu ungated while its items capture the same component.
    // Recursing here covers nesting; addItem() covers submenus attached later.
    for (const auto& item : items_) {
        if (!item) {
            continue;
        }
        if (const auto& submenu = item->getSubmenu()) {
            submenu->setOwner(owner_);
        }
    }
}

bool NUIContextMenu::hasLiveOwner() const
{
    return !ownerBound_ || !owner_.expired();
}

bool NUIContextMenu::containsPointInMenuTree(const NUIPoint& point) const
{
    if (getBounds().contains(point)) return true;
    return activeSubmenu_ && activeSubmenu_->isVisible() && activeSubmenu_->containsPointInMenuTree(point);
}

void NUIContextMenu::setOnItemClick(std::function<void(std::shared_ptr<NUIContextMenuItem>)> callback)
{
    onItemClickCallback_ = callback;
}

void NUIContextMenu::navigateUp()
{
    const int start = hoveredItemIndex_ < 0 ? getItemCount() - 1 : hoveredItemIndex_ - 1;
    const int next = findSelectableItem(start, -1);
    if (next >= 0) {
        keyTo(next);
        ensureItemVisible(next);
        setDirty(true);
    }
}

void NUIContextMenu::navigateDown()
{
    const int start = hoveredItemIndex_ < 0 ? 0 : hoveredItemIndex_ + 1;
    const int next = findSelectableItem(start, 1);
    if (next >= 0) {
        keyTo(next);
        ensureItemVisible(next);
        setDirty(true);
    }
}

bool NUIContextMenu::isSelectableItem(int index) const
{
    auto item = getItem(index);
    return item && item->isVisible() && item->isEnabled() &&
           item->getType() != NUIContextMenuItem::Type::Separator &&
           item->getType() != NUIContextMenuItem::Type::Header;
}

int NUIContextMenu::findSelectableItem(int startIndex, int direction) const
{
    if (direction == 0 || getItemCount() == 0) return -1;
    for (int index = startIndex; index >= 0 && index < getItemCount(); index += direction) {
        if (isSelectableItem(index)) return index;
    }
    return -1;
}

bool NUIContextMenu::ownsMenuFocus() const
{
    if (NUIComponent::getFocusedComponent() == this) return true;
    return activeSubmenu_ && activeSubmenu_->ownsMenuFocus();
}

float NUIContextMenu::calculateContentHeight() const
{
    float height = kCardPad * 2.0f;
    for (int i = 0; i < getItemCount(); ++i) height += rowHeight(i);
    return height;
}

std::shared_ptr<NUIContextMenuItem> NUIContextMenu::getItem(int index) const
{
    if (index >= 0 && index < static_cast<int>(items_.size()))
    {
        return items_[index];
    }
    return nullptr;
}

void NUIContextMenu::drawBackground(NUIRenderer& renderer)
{
    NUIRect bounds = getBounds();
    
    // A floating card: no edge, it floats on its shadow.
    Depth::floatingCard(renderer, bounds, borderRadius_, backgroundColor_);
}

void NUIContextMenu::onUpdate(double deltaTime)
{
    NUIComponent::onUpdate(deltaTime);
    if (closing_) {
        closeElapsed_ += static_cast<float>(deltaTime);
        setDirty(true);
        if (closeElapsed_ >= kPopOutSeconds) finishClose();
        return;
    }
    if (!isVisible_) return;
    if (busyItemIndex_ < 0) {
        // A menu opened while a job it offers is already running shows that job at once.
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            if (items_[i] && items_[i]->hasProgressProvider() && items_[i]->progress().active) {
                busyItemIndex_ = i;
                busyFill_.set(0.0f);
                break;
            }
        }
    }
    if (busyItemIndex_ >= 0) {
        // The job's own word on how far it is, every frame; when it is done the menu closes itself.
        const auto row = getItem(busyItemIndex_);
        const auto state = row ? row->progress() : NUIContextMenuItem::Progress{};
        if (!state.active) {
            busyItemIndex_ = -1;
            busyFill_.set(-1.0f);
            hide();
            return;
        }
        busyLabel_ = state.label;
        busyFill_.set(state.fraction);
        busyFill_.update(static_cast<float>(deltaTime));
        setDirty(true);
    }
    if (popProgress_ < 1.0f) {
        popProgress_ = std::min(1.0f, popProgress_ + static_cast<float>(deltaTime) / kPopInSeconds);
        setDirty(true);
    }
    // The hovered row's colour pops in; moving to another row restarts it (group Row: colour only, nothing moves).
    if (rowMotionIndex_ != hoveredItemIndex_) {
        rowMotionIndex_ = hoveredItemIndex_;
        rowMotion_.restartHover();
    }
    const bool wasMoving = rowMotion_.animating();
    rowMotion_.update(static_cast<float>(deltaTime), hoveredItemIndex_ >= 0, false);
    if (wasMoving || rowMotion_.animating()) setDirty(true);
    // The submenu is rendered and hit-tested directly rather than as a child, so it
    // gets no onUpdate of its own: without this its rows' hover motion never advances.
    if (activeSubmenu_ && activeSubmenu_->isVisible()) activeSubmenu_->onUpdate(deltaTime);
}

void NUIContextMenu::drawItem(NUIRenderer& renderer, std::shared_ptr<NUIContextMenuItem> item, int index)
{
    if (!item || !item->isVisible()) return;
    if (item->getType() == NUIContextMenuItem::Type::Header) {
        drawHeader(renderer, item, index);
        return;
    }
    if (item->getType() == NUIContextMenuItem::Type::Choice) {
        drawChoice(renderer, item, index);
        return;
    }
    if (item->getType() == NUIContextMenuItem::Type::Colors) return drawColors(renderer, item, index);

    NUIRect itemRect = getItemRect(index);

    auto& themeManager = NUIThemeManager::getInstance();
    const auto& props = themeManager.getCurrentTheme();
    // FD-106: while a row runs a job, it is the progress bar and every other row waits.
    const bool busyMenu = busyItemIndex_ >= 0;
    const bool busyRow = busyMenu && index == busyItemIndex_;
    if (busyRow) {
        NUIRect fill = itemRect;
        fill.width = std::max(1.0f, itemRect.width * busyFill_.shown());
        renderer.fillRoundedRect(fill, kRowRadius, themeManager.getColor("selectionFill"));
    }
    // Hover is quiet; the row whose submenu is open lays `selected`.
    if (busyMenu) {
        // nothing lights while a job runs
    } else if (index == pressedItemIndex_ && item->isEnabled()) {
        renderer.fillRoundedRect(itemRect, kRowRadius, themeManager.getColor("pressed"));
    } else if (index == submenuItemIndex_ && activeSubmenu_ && activeSubmenu_->isVisible()) {
        renderer.fillRoundedRect(itemRect, kRowRadius, themeManager.getColor("selected"));
    } else if (index == hoveredItemIndex_ && item->isEnabled()) {
        renderer.fillRoundedRect(itemRect, kRowRadius, hoverColor_.withAlpha(hoverColor_.a * rowMotion_.hover()));
    }
    
    // Draw item content
    float x = itemRect.x + itemPadding_ + 4.0f;
    const float itemFontSize = props.fontSizeM;
    float y = std::round(renderer.calculateTextY(itemRect, itemFontSize));
    
    // Draw icon if present
    if (item->getIconObject())
    {
        float iconY = itemRect.y + (itemRect.height - iconSize_) * 0.5f;
        // The glyph takes the row's colour: muted at rest, the label's on hover, red when destructive.
        const bool hotRow = index == hoveredItemIndex_ || index == submenuItemIndex_;
        item->getIconObject()->setColor(!item->isEnabled()     ? themeManager.getColor("textDisabled")
                                        : item->isDestructive() ? themeManager.getColor("error")
                                        : hotRow                ? textColor_
                                                                : themeManager.getColor("textSecondary"));
        item->getIconObject()->setPosition(x, iconY);
        item->getIconObject()->setIconSize(iconSize_, iconSize_);
        item->getIconObject()->onRender(renderer);
        x += iconSize_ + itemPadding_ * 0.5f;
    }
    
    // A check or radio item shows its state as a check mark in the leading slot (no box, no ring),
    // so a ticked and an unticked row keep one left edge.
    const bool hasState = item->getType() == NUIContextMenuItem::Type::Checkbox ||
                          item->getType() == NUIContextMenuItem::Type::Radio;
    if (hasState && item->isChecked())
    {
        auto checkIcon = NUIIcon::createCheckIcon();
        checkIcon->setIconSize(iconSize_, iconSize_);
        checkIcon->setColor(index == submenuItemIndex_ && activeSubmenu_ && activeSubmenu_->isVisible() ? labelOnSelected(themeManager.getColor("accentText")) : themeManager.getColor("accentText"));
        checkIcon->setPosition(x, itemRect.y + (itemRect.height - iconSize_) * 0.5f);
        checkIcon->onRender(renderer);
    }
    if (hasState || (!item->getIconObject() && hasLeadingSlot()))
        x += iconSize_ + itemPadding_ * 0.5f;

    // A colour swatch (a channel's own colour), before the label.
    if (item->hasSwatch()) {
        renderer.fillRect(NUIRect(x, itemRect.y + (itemRect.height - 14.0f) * 0.5f, 4.0f, 14.0f), item->getSwatch());
        x += 4.0f + itemPadding_ * 0.8f;
    }

    // Draw text
    const bool litRow = index == submenuItemIndex_ && activeSubmenu_ && activeSubmenu_->isVisible() && index != pressedItemIndex_;
    NUIColor textColor = (!item->isEnabled() || (busyMenu && !busyRow)) ? themeManager.getColor("textDisabled")
                       : item->isDestructive() ? themeManager.getColor("error")
                       : litRow ? labelOnSelected(textColor_)
                       : textColor_;
    renderer.drawText(busyRow && !busyLabel_.empty() ? busyLabel_ : item->getText(), NUIPoint(x, y), itemFontSize, textColor);
    
    // Draw shortcut
    if (!item->getShortcut().empty())
    {
        const NUIColor ink = litRow ? labelOnSelected(shortcutColor_) : shortcutColor_;
        if (item->hasNote()) drawNote(renderer, item->getShortcut(), itemRect, ink);
        else drawShortcut(renderer, item->getShortcut(), itemRect, ink);
    }
    
    // Draw submenu arrow using NUIIcon
    if (item->getType() == NUIContextMenuItem::Type::Submenu)
    {
        drawSubmenuArrow(renderer, index);
    }
}

void NUIContextMenu::drawSeparator(NUIRenderer& renderer, int index)
{
    NUIRect itemRect = getItemRect(index);
    float centerY = itemRect.y + itemRect.height * 0.5f;
    
    auto& themeManager = NUIThemeManager::getInstance();
    NUIPoint p1(itemRect.x + itemPadding_ + 4.0f, centerY);
    NUIPoint p2(itemRect.x + itemRect.width - itemPadding_ - 4.0f, centerY);
    
    renderer.drawLine(p1, p2, 1.0f, themeManager.getColor("borderSubtle"));
}

void NUIContextMenu::drawSubmenuArrow(NUIRenderer& renderer, int index)
{
    NUIRect itemRect = getItemRect(index);
    float arrowSize = 12.0f;
    // The chevron points at the side the submenu opens on, from that side of the row (the state gutter on the left).
    const bool left = submenuOpensLeft(index);
    float arrowX = left ? itemRect.x + itemPadding_ : itemRect.x + itemRect.width - itemPadding_ - arrowSize - 4.0f;
    float arrowY = itemRect.y + (itemRect.height - arrowSize) * 0.5f;
    
    auto chevronIcon = left ? NUIIcon::createChevronLeftIcon() : NUIIcon::createChevronRightIcon();
    chevronIcon->setIconSize(arrowSize, arrowSize);
    const bool litRow = index == submenuItemIndex_ && activeSubmenu_ && activeSubmenu_->isVisible() && index != pressedItemIndex_;
    chevronIcon->setColor(litRow ? labelOnSelected(shortcutColor_) : shortcutColor_);
    chevronIcon->setPosition(arrowX, arrowY);
    chevronIcon->onRender(renderer);
}

void NUIContextMenu::updateLayout()
{
    updateSize();
}

NUIRect NUIContextMenu::getItemRect(int index) const
{
    if (index < 0 || index >= getItemCount()) return NUIRect();
    
    NUIRect bounds = getBounds();
    float y = bounds.y + kCardPad - scrollOffset_;
    
    // Calculate Y position accounting for separator heights
    for (int i = 0; i < index; ++i)
    {
        auto item = getItem(i);
        if (!item || !item->isVisible()) {
            continue;
        }
        y += rowHeight(i);
    }

    const float height = rowHeight(index);

    return NUIRect(bounds.x + kCardPad, y, bounds.width - kCardPad * 2.0f, height);
}

float NUIContextMenu::calculateMenuHeight() const
{
    // The cap is for rows: the card's own padding never pushes a menu into scrolling.
    const float contentHeight = calculateContentHeight();
    if (!scrollable_ || contentHeight <= maxHeight_ + kCardPad * 2.0f) return contentHeight;

    // Clamp to whole rows. A raw min() left the last visible item sliced in half
    // at the menu's bottom edge, which reads as clipping rather than as "there is
    // more below".
    const float rows = std::floor((maxHeight_ - kCardPad * 2.0f) / std::max(1.0f, itemHeight_));
    return std::max(itemHeight_, rows * itemHeight_) + kCardPad * 2.0f;
}

int NUIContextMenu::getItemAtPosition(const NUIPoint& position) const
{
    // position is now in local coordinates (origin at menu's top-left)
    NUIRect localBounds = getBounds();
    NUIRect localRect(0, 0, localBounds.width, localBounds.height);
    if (!localRect.contains(position)) return -1;
    
    float relativeY = position.y + scrollOffset_ - kCardPad;
    float currentY = 0.0f;
    
    for (int i = 0; i < getItemCount(); ++i)
    {
        auto item = getItem(i);
        if (item && item->isVisible())
        {
            const float itemH = rowHeight(i);

            if (relativeY >= currentY && relativeY < currentY + itemH)
            {
                // A line or a group's name is not something to choose
                if (item->getType() != NUIContextMenuItem::Type::Separator &&
                    item->getType() != NUIContextMenuItem::Type::Header)
                {
                    return i;
                }
                return -1;
            }
            
            currentY += itemH;
        }
    }
    
    return -1;
}

void NUIContextMenu::handleItemClick(int index)
{
    auto item = getItem(index);
    if (!item || !item->isEnabled()) return;
    if (busyItemIndex_ >= 0) return; // a job is running on this menu: its row is the progress bar, the rest wait
    if (item->getType() == NUIContextMenuItem::Type::Header) return;
    if (item->getType() == NUIContextMenuItem::Type::Choice || item->getType() == NUIContextMenuItem::Type::Colors) {
        const int chip = item->getType() == NUIContextMenuItem::Type::Colors ? colorAt(index, lastPointerX_) : choiceAt(index, lastPointerX_);
        if (chip < 0) return; // the row's name, not one of its steps
        item->choose(chip);
        if (closeOnSelection_) hide();
        return;
    }
    
    // Handle radio group selection
    if (item->getType() == NUIContextMenuItem::Type::Radio && !item->getRadioGroup().empty())
    {
        // Uncheck other items in the same group
        for (auto& otherItem : items_)
        {
            if (otherItem && otherItem != item && 
                otherItem->getRadioGroup() == item->getRadioGroup())
            {
                otherItem->setChecked(false);
            }
        }
        item->setChecked(true);
    }
    
    // Handle submenu
    if (item->getType() == NUIContextMenuItem::Type::Submenu && item->getSubmenu() != nullptr)
    {
        showSubmenu(index);
        return;
    }
    
    // Trigger item click
    triggerItemClick(item);

    // FD-106: a row that started a long job stays open as that job's progress bar.
    if (item->hasProgressProvider() && item->progress().active)
    {
        busyItemIndex_ = index;
        const auto state = item->progress();
        busyLabel_ = state.label;
        busyFill_.set(0.0f);
        busyFill_.set(state.fraction);
        setDirty(true);
        return;
    }

    // Close menu if configured to do so
    if (closeOnSelection_)
    {
        hide();
    }
}

void NUIContextMenu::handleItemHover(int index)
{
    auto item = getItem(index);
    if (item && item->getType() == NUIContextMenuItem::Type::Submenu && item->getSubmenu() != nullptr)
    {
        showSubmenu(index);
    }
    else if (activeSubmenu_)
    {
        hideSubmenu();
    }
}

// A menu's width is its content's width. Until a renderer has measured the text
// (measureAndFit, first onRender) this is the provisional estimate that keeps
// showAt()'s edge clamping roughly right; it is never what gets drawn, because
// measurement happens before this menu paints anything.
float NUIContextMenu::estimateItemWidth(const std::shared_ptr<NUIContextMenuItem>& item) const
{
    if (!item) return 0.0f;
    const float em = NUIThemeManager::getInstance().getCurrentTheme().fontSizeM;
    float w = item->getText().size() * em * 0.55f;
    if (!item->getShortcut().empty()) w += item->getShortcut().size() * em * 0.62f + kMenuShortcutGap;
    if (item->getType() == NUIContextMenuItem::Type::Choice) w += 24.0f + choiceWidth(nullptr, item);
    if (item->getType() == NUIContextMenuItem::Type::Colors) w = colorsWidth(item);
    return w;
}

void NUIContextMenu::updateSize()
{
    float widest = 0.0f;
    for (const auto& item : items_) {
        if (!item || !item->isVisible()) continue;
        widest = std::max(widest, estimateItemWidth(item) + decorationWidthFor(item));
    }
    setSize(std::clamp(widest + itemPadding_ * 2.0f + 8.0f + kCardPad * 2.0f, kMenuMinWidth, kMenuMaxWidth),
            calculateMenuHeight());
    clampScrollOffset();
    needsMeasure_ = true;
}

// Everything on a row that is not the label or the shortcut: icon, check/radio
// indicator, submenu chevron. Shared by the estimate and the real measurement so
// the two cannot disagree about what a row has to fit.
bool NUIContextMenu::hasLeadingSlot() const
{
    return true; // rule 3: every menu keeps the state gutter, so labels start on one line in every menu
}

float NUIContextMenu::decorationWidthFor(const std::shared_ptr<NUIContextMenuItem>& item) const
{
    if (!item) return 0.0f;
    float w = 4.0f; // drawItem's leading nudge past the padding
    if (hasLeadingSlot()) w += iconSize_ + itemPadding_ * 0.5f; // every row reserves the same slot
    if (item->hasSwatch()) w += 4.0f + itemPadding_ * 0.8f;
    if (item->getType() == NUIContextMenuItem::Type::Submenu) w += kMenuArrowSize + 4.0f;
    return w;
}

void NUIContextMenu::measureAndFit(NUIRenderer& renderer)
{
    needsMeasure_ = false;

    const auto& props = NUIThemeManager::getInstance().getCurrentTheme();
    float widest = 0.0f;
    for (const auto& item : items_) {
        if (!item || !item->isVisible()) continue;
        if (item->getType() == NUIContextMenuItem::Type::Separator) continue;

        // A header is drawn in capitals, which are wider than the text it was given.
        const bool header = item->getType() == NUIContextMenuItem::Type::Header;
        float row = renderer.measureText(header ? headerCaps(item->getText()) : item->getText(),
                                         header ? props.fontSizeXS : props.fontSizeM).width;
        if (!item->getShortcut().empty()) {
            row += kMenuShortcutGap + (item->hasNote() ? noteWidth(renderer, item->getShortcut()) : shortcutWidth(renderer, item->getShortcut()));
        }
        if (item->getType() == NUIContextMenuItem::Type::Choice) row += 24.0f + choiceWidth(&renderer, item);
        if (item->getType() == NUIContextMenuItem::Type::Colors) row = colorsWidth(item);
        widest = std::max(widest, row + decorationWidthFor(item));
    }

    const float width = std::clamp(widest + itemPadding_ * 2.0f + 8.0f + kCardPad * 2.0f, kMenuMinWidth, kMenuMaxWidth);
    fitInsideParent(NUISize(width, calculateMenuHeight()));
}

void NUIContextMenu::fitInsideParent(const NUISize& size)
{
    float width = size.width;
    float height = size.height;
    float posX = requestedPosition_.x;
    float posY = requestedPosition_.y;

    NUIRect parentBounds{};
    bool haveBounds = false;
    if (NUIComponent* parent = getParent()) {
        parentBounds = parent->getBounds();
        haveBounds = true;
    } else if (viewport_) {
        parentBounds = *viewport_; // a submenu: painted by its owner, which told it where the window is
        haveBounds = true;
    }
    if (haveBounds) {
        // Width yields before height: a menu that has to shrink horizontally is
        // still usable, whereas one pushed off-screen is not.
        width = std::min(width, std::max(kMenuMinWidth, parentBounds.width - 20.0f));
        const float availableHeight = std::max(1.0f, parentBounds.height - 20.0f);
        height = std::min(height, availableHeight);

        // A submenu that does not fit on the right opens on the left of its parent menu, by its real width.
        if (flipsLeft_ && posX + width > parentBounds.right()) posX = flipLeftOf_ - width - kSubmenuGap;
        if (posX + width > parentBounds.right()) posX = parentBounds.right() - width - 10.0f;
        if (posY + height > parentBounds.bottom()) posY = parentBounds.bottom() - height - 10.0f;
        posX = std::max(posX, parentBounds.x + 10.0f);
        posY = std::max(posY, parentBounds.y + 10.0f);
    }

    setSize(width, height);
    setPosition(posX, posY);
    clampScrollOffset();
}

std::optional<NUIRect> NUIContextMenu::windowBounds() const
{
    if (auto* owner = getParent()) return owner->getBounds();
    return viewport_;
}

bool NUIContextMenu::submenuOpensLeft(int index) const
{
    const auto item = getItem(index);
    const auto window = windowBounds();
    if (!item || !item->getSubmenu() || !window) return false;
    const auto& submenu = item->getSubmenu();
    const NUIRect mine = getBounds();
    if (submenu == activeSubmenu_ && submenu->isVisible()) return submenu->getBounds().x < mine.x; // where it did open
    return mine.right() + kSubmenuGap + submenu->getBounds().width > window->right();
}

void NUIContextMenu::showSubmenu(int itemIndex)
{
    auto item = getItem(itemIndex);
    if (!item || item->getSubmenu() == nullptr) return;
    
    hideSubmenu();
    
    activeSubmenu_ = item->getSubmenu();
    submenuItemIndex_ = itemIndex;
    
    // Position submenu to the right of the current menu
    // getItemRect returns rect in parent coords (includes menu's position)
    NUIRect itemRect = getItemRect(itemIndex);
    NUIRect myBounds = getBounds();
    
    // Design Spec, Menu: 4px off its parent, its first row level with the row that opened it.
    float targetX = myBounds.x + myBounds.width + kSubmenuGap;
    float targetY = itemRect.y - kCardPad;

    activeSubmenu_->exactPlacement_ = true;
    activeSubmenu_->isSubmenu_ = true;
    // The window this menu lives in: its parent's bounds for a top-level menu; a submenu has no parent (its owner
    // paints it), so it uses the window it was handed, and hands it on. Without that, a third-level menu was never
    // clamped and opened past the bottom of the window.
    const std::optional<NUIRect> window = windowBounds();
    if (window) {
        activeSubmenu_->viewport_ = window;
        activeSubmenu_->flipsLeft_ = true;
        activeSubmenu_->flipLeftOf_ = myBounds.x;
    }
    activeSubmenu_->showAt(static_cast<int>(targetX), static_cast<int>(targetY));

    // Submenus are rendered by their owning menu rather than attached as root
    // children, so constrain them explicitly to the root viewport. Prefer
    // opening left when the right edge has no room.
    if (window) {
        const NUIRect viewport = *window;
        NUIRect submenuBounds = activeSubmenu_->getBounds();
        const float availableHeight = std::max(1.0f, viewport.height - 20.0f);
        if (submenuBounds.height > availableHeight) {
            activeSubmenu_->setSize(submenuBounds.width, availableHeight);
            activeSubmenu_->clampScrollOffset();
            submenuBounds = activeSubmenu_->getBounds();
        }
        if (targetX + submenuBounds.width > viewport.right()) {
            targetX = myBounds.x - submenuBounds.width - kSubmenuGap;
        }
        if (targetY + submenuBounds.height > viewport.bottom()) {
            targetY = viewport.bottom() - submenuBounds.height - 10.0f;
        }
        targetX = std::max(viewport.x + 10.0f, targetX);
        targetY = std::max(viewport.y + 10.0f, targetY);
        activeSubmenu_->setPosition(targetX, targetY);
    }
}

void NUIContextMenu::hideSubmenu()
{
    if (activeSubmenu_)
    {
        activeSubmenu_->hide();
        activeSubmenu_ = nullptr;
        submenuItemIndex_ = -1;
    }
}

void NUIContextMenu::triggerItemClick(std::shared_ptr<NUIContextMenuItem> item)
{
    // The owner died while this menu was still on screen (it is a child of the
    // root, so nothing dismissed it). Its callbacks captured that owner, so
    // invoking them now is a use-after-free. Dismiss instead.
    if (!hasLiveOwner())
    {
        hide();
        return;
    }

    if (item->getOnClick())
    {
        item->getOnClick()();
    }
    
    if (onItemClickCallback_)
    {
        onItemClickCallback_(item);
    }
}

void NUIContextMenu::finishClose()
{
    if (!closing_) return;
    closing_ = false;
    closeElapsed_ = 0.0f;
    triggerHide();
}

void NUIContextMenu::triggerShow()
{
    if (!hasLiveOwner())
    {
        return;
    }

    if (onShowCallback_)
    {
        onShowCallback_();
    }
}

void NUIContextMenu::triggerHide()
{
    // Deliberately no hide() here: hide() is what calls us. The dead-owner
    // case is exactly the one that used to touch a freed member, because the
    // usual on-hide handler detaches the menu through the owner.
    if (!hasLiveOwner())
    {
        return;
    }

    if (onHideCallback_)
    {
        onHideCallback_();
    }
}

void NUIContextMenu::attachAndShow(NUIComponent* owner, const std::shared_ptr<NUIContextMenu>& menu,
                                   const NUIPoint& at) {
    if (!owner || !menu)
        return;
    NUIComponent* root = owner;
    while (root->getParent())
        root = root->getParent();
    root->addChild(menu);
    menu->setOwner(owner->weak_from_this());
    menu->showAt(at);
    root->repaint();
}

bool NUIContextMenu::attachAndShow(NUIComponent* owner, const std::shared_ptr<NUIContextMenu>& menu, const NUIPoint& at,
                                   const NUIRect& opener) {
    if (g_openerDismissal.set) {
        const bool secondClick = sameRect(g_openerDismissal.rect, opener) &&
                                 std::chrono::steady_clock::now() - g_openerDismissal.at < std::chrono::milliseconds(800);
        g_openerDismissal.set = false;
        if (secondClick) return false; // this press already closed the button's menu
    }
    if (!owner || !menu) return false;
    menu->openerRect_ = opener;
    menu->exactPlacement_ = true; // rule 8: under its button, where it was asked to open
    attachAndShow(owner, menu, at);
    return true;
}

void NUIContextMenu::detach(const std::shared_ptr<NUIContextMenu>& menu) {
    if (menu)
        if (auto* parent = menu->getParent())
            parent->removeChild(menu);
}

} // namespace AestraUI
