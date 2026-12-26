// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"

#include <functional>
#include <string>
#include <vector>

namespace AestraUI {

/**
 * @brief The strip's insert chain by name (V81-M1, FD-28 point 3): "Aestra EQ", "Saturator" ...
 *
 * Bypassed inserts stay listed but dim with a strike, so the chain reads as it is. Rows that do not fit
 * collapse into "+N more". An empty chain shows a single quiet "+ Add an effect" row ("+" when narrow). A click anywhere
 * calls @ref onClicked; the owner decides whether that adds or opens the inspector.
 */
class UIMixerInsertList : public NUIComponent {
public:
    struct Row {
        std::string name;
        bool bypassed{false};
        int slot{-1}; ///< the insert's slot in the channel's chain (rows skip empty slots); -1 when unknown
        bool stopped{false}; ///< the plugin crashed: its name and dot are amber
    };

    UIMixerInsertList() = default;

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;

    void setRows(std::vector<Row> rows);
    /// Compressor gain reduction and similar live status, drawn on the right of the first row.
    void setStatusText(std::string text);

    /// Height needed to show @p rowCount rows (an empty chain needs one row for the invitation).
    static float heightForRows(int rowCount);
    static constexpr int kMaxRows = 8; // Wide shows every name; Normal asks for three
    static constexpr float kRowH = 22.0f; // a 20px chip and 2px of strip between rows (board p-mixer2)
    static constexpr float kChipH = 20.0f;
    static constexpr float kPad = 0.0f;

    const std::vector<Row>& rows() const { return m_rows; }
    /// How many insert rows fit in the current bounds (the rest fold into "+N more").
    int visibleRowCapacity() const;
    /// The rows actually drawn (the "+ insert" row for an empty chain), which can be shorter than the bounds.
    /// What a popup opened from the list hangs from.
    NUIRect drawnRowsBounds() const;
    /// Where a click counts (owner, 13 Dec 2026): the insert rows that are drawn, and the "+ insert" words in the
    /// next free row. The rest of the reserved rows is the strip's, so a click there selects the strip instead.
    bool hits(const NUIPoint& p) const;
    /// The "+ insert" words (and a few px around them) in the first free row; empty when the chain fills the list.
    NUIRect addRect() const;

    std::function<void()> onClicked;            ///< "+ insert": add one
    std::function<void(int slot)> onRowClicked; ///< an insert's name: open that insert (owner, 13 Dec 2026)
    std::function<void()> onInvalidateRequested;

private:
    std::vector<Row> m_rows;
    std::string m_status;
    bool m_hovered{false};
    bool m_pressed{false};
    bool m_hoverAdd{false};
    float m_inviteW{0.0f}; // the "+ insert" words' width, measured on the last paint (0 until then)
};

} // namespace AestraUI
