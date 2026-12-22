// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The clip editor's layout (the 14 Dec 2026 hierarchy): header, tools, overview and hero, the knob groups, results.
#include "AudioClipEditorPanel.h"
#include "ClipKnob.h"
#include "ClipPiecesView.h"
#include "ClipSwitch.h"
#include "NUIButton.h"
#include "NUILabel.h"
#include "NUIRenderer.h"
#include "UIInsertRoutePicker.h"

#include <algorithm>
#include <cmath>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
constexpr float kPad = 16.0f;
// A short panel (it goes down to the sample editor's 480 x 320) closes these up and drops the help line, so the waveform stays.
constexpr float kShortPanel = 380.0f;
constexpr float kHeaderH = 64.0f;     // name over the facts line; Space plays and the round Play at the right
constexpr float kToolRowH = 36.0f;    // Select | Slice, Slice by, Snap; the zoom controls at the right
constexpr float kMinHeroH = 40.0f;    // shorter than this (a panel squeezed under its minimum): no strips at all
constexpr float kHelpH = 18.0f;
constexpr float kSettingsBelowRule = 140.0f; // from the settings divider to the panel's foot: knobs, then the results row
constexpr float kKnobW = 56.0f, kKnobH = 66.0f;
constexpr float kGroupGap = 12.0f;
constexpr float kPieceGap = 16.0f;
} // namespace

void AudioClipEditorPanel::onResize(int width, int height) {
    WindowPanel::onResize(width, height);
    if (!m_surface)
        return;
    const auto bounds = m_surface->getBounds();
    const float x = bounds.x + kPad, w = std::max(0.0f, bounds.width - kPad * 2.0f);
    const float top = bounds.y;

    const bool isShort = bounds.height < kShortPanel;
    const float headerH = isShort ? 50.0f : kHeaderH, lift = isShort ? 6.0f : 0.0f;

    // 1 · Header: the name over the facts line at the left; "Space plays", its switch and the round Play at the right.
    constexpr float playD = 40.0f, switchW = 168.0f, labelW = 84.0f;
    const float playX = x + w - playD;
    m_playButton->setBounds({playX, top + 12.0f - lift, playD, playD});
    const float switchX = playX - 12.0f - switchW;
    m_spaceSwitch->setBounds({switchX, top + 16.0f - lift, switchW, 32.0f});
    const bool sayIt = w >= 560.0f; // narrower, the switch speaks for itself and the name keeps the room
    const float labelX = sayIt ? switchX - 8.0f - labelW : switchX;
    m_spaceLabel->setVisible(sayIt);
    m_spaceLabel->setBounds(sayIt ? NUIRect{labelX, top + 25.0f - lift, labelW, 14.0f} : NUIRect{});
    const float textW = std::max(0.0f, labelX - 12.0f - (x + 4.0f));
    m_sourceNameLabel->setBounds({x + 4.0f, top + 10.0f - lift, textW, 22.0f});
    m_rules.headerLine = {x + 4.0f, top + 38.0f - lift * 1.5f, textW, 16.0f};
    m_sourceMetaLabel->setBounds(m_rules.headerLine);        // layoutHeaderLine places the rest as it paints
    m_routePicker->setTriggerBounds({});
    m_copiesLabel->setBounds({});

    // 2 · Tools.
    const float toolY = top + headerH + (isShort ? 0.0f : 4.0f);
    const float viewTop = top + headerH + kToolRowH;
    const float settingsY = bounds.bottom() - (isShort ? 124.0f : kSettingsBelowRule);
    const float helpY = settingsY - 8.0f - kHelpH;
    const float viewBottom = isShort ? settingsY - 6.0f : helpY - 4.0f;
    const float knobY = settingsY + (isShort ? 20.0f : 24.0f);
    const float groupGap = std::clamp((w - 8.0f * kKnobW) / 3.0f, 0.0f, kGroupGap);
    const float groupsRight = x + 8.0f * kKnobW + 3.0f * groupGap;
    layoutPiecesUI(x, toolY, w, viewTop, viewBottom, knobY, groupsRight);

    // The help line sits under the hero; the strips and their help go together when there is no room for them.
    const bool roomy = m_piecesView->isVisible() && !isShort;
    m_helpLabel->setVisible(roomy);
    m_helpLabel->setBounds(roomy ? NUIRect{x + 4.0f, helpY, std::max(0.0f, w - 8.0f), kHelpH} : NUIRect{});

    // 5 · Settings below a hairline: four groups of two knobs under their small labels.
    m_rules.settingsY = settingsY;
    for (int k = 0; k < kClipKnobCount; ++k) {
        const int group = k / 2;
        const float gx = x + static_cast<float>(group) * (2.0f * kKnobW + groupGap);
        m_clipKnobs[k]->setBounds({gx + static_cast<float>(k % 2) * kKnobW, knobY, kKnobW, kKnobH});
        if (k % 2 == 0)
            m_groupLabels[static_cast<size_t>(group)]->setBounds({gx + 4.0f, settingsY + (isShort ? 3.0f : 10.0f), 2.0f * kKnobW - 4.0f, 12.0f});
    }

    // 6 · Results, bottom right: Clip (plain text), then Bounce and Send as fills. Secondary: never accent.
    const float resultY = bounds.bottom() - (isShort ? 8.0f : 14.0f) - 28.0f;
    constexpr float sendW = 128.0f, bounceW = 146.0f, clipW = 70.0f;
    m_sendButton->setBounds({x + w - sendW, resultY, sendW, 28.0f});
    m_bounceButton->setBounds({x + w - sendW - 8.0f - bounceW, resultY, bounceW, 28.0f});
    m_clipMenuButton->setBounds({x + w - sendW - 8.0f - bounceW - 8.0f - clipW, resultY, clipW, 28.0f});
    const NUIRect piece = m_pieceLabel->getBounds(); // on the same line as the groups' names
    m_pieceLabel->setBounds({piece.x, m_groupLabels[0]->getBounds().y, piece.width, piece.height});
    placePieceTurn();
}

// "2.50 bars · 5.00 s · plays on" then the output as quiet text with a chevron, then the copies note: each placed
// where the one before it ends, by what it measures, and never past the line's right end.
void AudioClipEditorPanel::layoutHeaderLine(NUIRenderer& renderer) {
    const NUIRect line = m_rules.headerLine;
    if (line.width <= 0.0f || !m_routePicker)
        return;
    const std::string& text = m_sourceMetaLabel->getText();
    const bool hasRoute = text.size() >= 8 && text.compare(text.size() - 8, 8, "plays on") == 0;
    // + the label's own inset: with only 2 px it ellipsized "plays on" to "plays…" (seen 14 Dec 2026)
    const float metaW = std::min(line.width, std::ceil(renderer.measureText(text, 11.0f).width) + 10.0f);
    m_sourceMetaLabel->setBounds({line.x, line.y, metaW, line.height});
    float next = line.x + metaW + 5.0f;
    NUIRect trigger{};
    NUIRect copies{};
    if (hasRoute && next < line.right() - 24.0f) {
        const float pickW = std::min(std::ceil(m_routePicker->quietTextWidth(renderer)) + 2.0f, line.right() - next);
        trigger = {next, line.y - 2.0f, pickW, line.height + 4.0f};
        next += pickW + 6.0f;
        if (!m_copiesLabel->getText().empty() && next < line.right() - 30.0f)
            copies = {next, line.y, line.right() - next, line.height};
    }
    m_routePicker->setTriggerBounds(trigger);
    m_copiesLabel->setBounds(copies);
}

void AudioClipEditorPanel::layoutPiecesUI(float x, float toolY, float width, float viewTop, float viewBottom,
                                          float knobY, float groupsRight) {
    // 2 · Tools: Select, Slice, a hairline, then the menus as plain text; the zoom controls at the right.
    m_selectToolButton->setBounds({x, toolY, 64.0f, 28.0f});
    m_sliceToolButton->setBounds({x + 68.0f, toolY, 60.0f, 28.0f});
    // Too narrow for all of it, the menus close up and the zoom's percentage goes; its buttons stay.
    const bool narrow = width < 619.0f;
    const float dividerX = x + (narrow ? 131.0f : 136.0f);
    const float menuX = dividerX + (narrow ? 4.0f : 9.0f);
    const float sliceByW = narrow ? 114.0f : 168.0f, menuGap = narrow ? 2.0f : 8.0f;
    m_rules.toolDivider = {dividerX, toolY + 6.0f, 1.0f, 16.0f};
    m_sliceByButton->setBounds({menuX, toolY, sliceByW, 28.0f});
    m_snapButton->setBounds({menuX + sliceByW + menuGap, toolY, narrow ? 84.0f : 104.0f, 28.0f});
    float zx = x + width;
    zx -= 44.0f;
    m_fitButton->setBounds({zx, toolY, 44.0f, 28.0f});
    zx -= 30.0f;
    m_zoomInButton->setBounds({zx, toolY, 28.0f, 28.0f});
    if (!narrow)
        zx -= 54.0f;
    m_zoomLabel->setVisible(!narrow);
    m_zoomLabel->setBounds(narrow ? NUIRect{} : NUIRect{zx, toolY + 6.0f, 52.0f, 16.0f});
    zx -= 30.0f;
    m_zoomOutButton->setBounds({zx, toolY, 28.0f, 28.0f});

    // 3 · Overview and hero (one view): too short to read (the panel squeezed under its minimum), none rather than
    // strips over rows.
    const bool roomy = viewBottom - viewTop >= kMinHeroH;
    m_piecesView->setVisible(roomy);
    m_piecesView->setBounds(roomy ? NUIRect{x, viewTop, width, viewBottom - viewTop} : NUIRect{});

    // 4 · The picked piece, beside the groups: its name over its two knobs and its four actions in a block of two
    // by two. With no room beside them it takes the place of Edges and Trim while a piece is picked (syncPieceRoom).
    const float pieceW = 124.0f + 56.0f;
    m_piecesTakeTurns = groupsRight + kPieceGap + pieceW > x + width + 0.5f;
    const float pieceX = m_piecesTakeTurns ? x + width - pieceW - 8.0f : groupsRight + kPieceGap;
    m_pieceLabel->setBounds({pieceX + 4.0f, knobY - 14.0f, 100.0f, 12.0f});
    m_pieceGainKnob->setBounds({pieceX, knobY, kKnobW, kKnobH});
    m_piecePitchKnob->setBounds({pieceX + 60.0f, knobY, kKnobW, kKnobH});
    for (size_t i = 0; i < m_pieceButtons.size(); ++i) {
        const float bx = pieceX + 124.0f + static_cast<float>(i % 2) * 30.0f;
        const float by = knobY + 6.0f + static_cast<float>(i / 2) * 30.0f;
        m_pieceButtons[i]->setBounds({bx, by, 28.0f, 28.0f});
    }
}

// In a narrow panel Edges and Trim and the picked piece share one place: the piece has it while one is picked. Unpick it and
// Edges and Trim are back. Whichever is away has no bounds, so nothing unseen takes a click.
void AudioClipEditorPanel::syncPieceRoom() {
    const bool piece = m_piecesView->selected() >= 0;
    if (m_piecesTakeTurns && piece != m_pieceHasRoom)
        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height)); // hand the place over
    else
        placePieceTurn();
}

void AudioClipEditorPanel::placePieceTurn() {
    m_pieceHasRoom = m_piecesView->selected() >= 0;
    const bool groupsAway = m_piecesTakeTurns && m_pieceHasRoom, pieceAway = m_piecesTakeTurns && !m_pieceHasRoom;
    const auto away = [](NUIComponent& c, bool isAway) {
        if (isAway)
            c.setBounds(NUIRect{});
    };
    for (size_t k = kFadeInKnob; k < kClipKnobCount; ++k)
        away(*m_clipKnobs[k], groupsAway);
    away(*m_groupLabels[2], groupsAway);
    away(*m_groupLabels[3], groupsAway);
    for (size_t k = kFadeInKnob; k < kClipKnobCount; ++k)
        m_clipKnobs[k]->setVisible(!groupsAway);
    m_groupLabels[2]->setVisible(!groupsAway);
    m_groupLabels[3]->setVisible(!groupsAway);
    away(*m_pieceLabel, pieceAway);
    m_pieceLabel->setVisible(!pieceAway);
    away(*m_pieceGainKnob, pieceAway);
    away(*m_piecePitchKnob, pieceAway);
    for (const auto& b : m_pieceButtons)
        away(*b, pieceAway);
}

} // namespace Audio
} // namespace Aestra
