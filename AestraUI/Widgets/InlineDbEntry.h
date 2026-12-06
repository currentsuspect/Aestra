// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace AestraUI {

class NUIComponent;
class NUIRenderer;
class NUITextInput;

/**
 * @brief Type-a-gain entry for the mixer: one transient number field, opened over a readout.
 *
 * The master's readout above its fader and a channel's gain pill under it both open this, so every strip edits its
 * gain the same way: type, Enter commits, Escape cancels, a press elsewhere commits. The field only reports the
 * parsed value; clamping and undo stay with the fader, whose setValueDb is the one path a gain change takes.
 */
class InlineDbEntry {
public:
    InlineDbEntry() = default;
    ~InlineDbEntry();
    InlineDbEntry(const InlineDbEntry&) = delete;
    InlineDbEntry& operator=(const InlineDbEntry&) = delete;

    /// Open the field as a child of @p host over @p field, seeded with @p currentDb ("" at or below @p floorDb, since
    /// "−∞" is not something you can type back).
    void open(NUIComponent& host, const NUIRect& field, float currentDb, float floorDb, const NUIColor& focusEdge);
    bool isOpen() const { return m_input != nullptr; }
    /// Where the open field sits (empty when closed). A press inside it is not a press "elsewhere".
    NUIRect fieldRect() const;

    void commit();
    void cancel();

    /// Call at the top of the host's onRender: frees the field closed during the last frame's callbacks.
    void releaseClosed() { m_closed.reset(); }

    bool onMouseEvent(const NUIMouseEvent& event);
    bool onKeyEvent(const NUIKeyEvent& event);
    void render(NUIRenderer& renderer);

    /// The typed value. Empty means silence (the caller's floor); garbage or nan/inf never gets this far.
    std::function<void(std::optional<float> db)> onCommit;
    /// Committed or cancelled: the host can redraw what the field covered.
    std::function<void()> onClosed;

    /// "−6.5" / "-6.5" / "6" / " -12 dB" → the number; "" → nullopt meaning silence; anything else → no value
    /// (@p ok false). Parsed in the C locale: a plugin that calls setlocale(LC_ALL, "") on a comma-decimal system
    /// would otherwise make "-6.5" read as -6.
    static std::optional<float> parse(const std::string& text, bool& ok);

private:
    NUIComponent* m_host{nullptr};
    std::shared_ptr<NUITextInput> m_input;
    /// The closed field lives until the next frame: commit() runs from NUITextInput::onFocusLost(), which touches
    /// its own members after the callback returns, so dropping the last reference there would free it mid-call.
    std::shared_ptr<NUITextInput> m_closed;

    void close();
};

} // namespace AestraUI
