// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "ToastStack.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace AestraUI {

/// A toast with buttons: a dot, one sentence, a raised primary button, a text button and a close x. At most one shows
/// (a new one replaces it); it sits in the bottom slot and text toasts stack above it.
struct ActionToastSpec {
    std::string text;
    uint32_t dotRgb = 0x808080; ///< 0xRRGGBB: the colour of the thing the toast is about (never the accent)
    std::string primaryLabel;
    std::string secondaryLabel;
    std::function<void()> onPrimary;
    std::function<void()> onSecondary;
    std::function<void()> onClose; ///< the x, or the time running out
    bool stays = false; ///< no time limit: for a state that lasts (no sound), until a button, the x or dismissAction()
};

/**
 * Transient status pills (toasts). The owner sets an anchor strip via setBounds, tall enough for kMaxToasts slots;
 * the newest pill sits in the bottom slot and older ones stack above it (ToastStack.h has the rules: up to three,
 * one shared wait time, the oldest pushed off by a fourth). It installs no mouse handlers, so it never steals
 * clicks from components beneath it, except on an action toast's own pill (showAction), which takes presses on its
 * buttons and holds its time while the pointer is over it.
 */
class NotificationToast : public NUIComponent {
public:
    /// Height of one slot (a 32 px pill and the gap above it); the owner's strip is kMaxToasts slots tall.
    static constexpr float kSlotHeight = 40.0f;

    NotificationToast();

    void onRender(NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    /** Always mouse-transparent: the toast is a passive overlay and must never
        consume clicks from the panels beneath it, even while it owns the
        top-most z-order. */
    bool onMouseEvent(const NUIMouseEvent& event) override;

    /** Reads the time from @p seconds (a steady clock) instead of adding up onUpdate's steps, so a toast stays its
        full time however often it is updated: the app updates its content twice a frame, which halved it (27 Dec 2026). */
    void setClock(std::function<double()> seconds) { m_clock = std::move(seconds); m_lastTick.reset(); }

    /** Shows @p text as the newest toast. It stays as long as its text takes to read (toastSecondsFor). */
    void show(const std::string& text);

    const ToastStack& stack() const { return stack_; }

    /** Shows @p spec in the bottom slot for kActionToastSeconds; replaces any action toast showing, except that a passing one
        does not push off one that stays. */
    void showAction(ActionToastSpec spec);
    /** Removes the action toast without calling any of its callbacks. */
    void dismissAction();
    /** Removes the action toast if it is one that stays: what it was about is over. */
    void dismissLasting() { if (action_ && action_->stays) dismissAction(); }
    bool lastingShowing() const { return action_ && action_->stays; }
    bool actionShowing() const { return action_.has_value(); }
    /** Tells the toast where the pointer is, for every mouse event the app sees (a move may never reach the overlay itself). */
    void trackPointer(const NUIPoint& position);
    /** The pointer left the window: release every hold (no pill is under it any more). */
    void notePointerLeft();
    /** The pill's top edge, fixed by the strip: the top the owner keeps the list clear of. */
    float actionTop() const;
    /** The pill's rectangle, as last drawn (a centred estimate before the first draw). */
    NUIRect actionRect() const;

private:
    void drawAction(NUIRenderer& renderer);
    void finishAction(const std::function<void()>& callback);
    void applyPointerHold(const NUIPoint& position);
    double secondsSinceLastUpdate(double deltaTime);

    ToastStack stack_;
    std::optional<ActionToastSpec> action_;
    ActionToastTimer actionTimer_;
    NUIRect pill_{}, primaryRect_{}, secondaryRect_{}, closeRect_{};
    std::vector<NUIRect> passivePills_; // where each plain toast was drawn, for the hover hold
    NUIPoint m_lastPointer{};           // last tracked pointer position (hold re-evaluated after a rebuild)
    bool m_hasPointer{false};
    std::function<double()> m_clock;  // empty: onUpdate's own steps
    std::optional<double> m_lastTick; // the clock at the last update; empty while nothing has been shown since
};

} // namespace AestraUI
