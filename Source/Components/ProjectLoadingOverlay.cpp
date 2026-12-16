// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "ProjectLoadingOverlay.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "ProjectLoadingMark.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Aestra {

namespace {
namespace Mark = ProjectLoadingMark;

constexpr float kMarkSize = 112.0f;
constexpr float kBarWidth = 220.0f;
constexpr float kBarHeight = 3.0f;

std::shared_ptr<AestraUI::NUISVGDocument> markDocument(const char* path) {
    return AestraUI::NUISVGParser::parse(std::string("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"-20 -20 1040 1040\">"
                                                     "<path fill=\"#8B5CF6\" d=\"") +
                                         path + "\"/></svg>");
}

const std::vector<Mark::Point>& mainOutline() {
    static const std::vector<Mark::Point> pts = Mark::parsePath(Mark::kMainPath);
    return pts;
}
const std::vector<Mark::Point>& cutLine() {
    static const std::vector<Mark::Point> pts = Mark::parsePath(Mark::kCutPath);
    return pts;
}
} // namespace

ProjectLoadingOverlay::ProjectLoadingOverlay() {
    setVisible(false);
}

void ProjectLoadingOverlay::show(const std::string& projectName,
                                 std::shared_ptr<const Audio::ProjectAssetDecodeProgress> progress) {
    m_projectName = projectName;
    m_progress = std::move(progress);
    m_shownFraction = 0.0f;
    m_shownAt = m_lastFrame = std::chrono::steady_clock::now();
    m_isVisible = true;
    setVisible(true);
    setDirty(true);
}

void ProjectLoadingOverlay::hide() {
    m_isVisible = false;
    m_progress.reset();
    setVisible(false);
    setDirty(true);
}

void ProjectLoadingOverlay::drawMark(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect, double seconds,
                                     float visibility) {
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const Mark::Frame f = Mark::frameAt(seconds);
    const float unit = rect.width / Mark::kViewSize;
    const auto toScreen = [&](const Mark::Point& p) {
        return AestraUI::NUIPoint(rect.x + (p.x - Mark::kViewMin) * unit, rect.y + (p.y - Mark::kViewMin) * unit);
    };
    const auto stroke = [&](const std::vector<Mark::Point>& pts, float width, const AestraUI::NUIColor& color) {
        if (pts.size() < 2 || color.a <= 0.0f)
            return;
        std::vector<AestraUI::NUIPoint> screen;
        screen.reserve(pts.size());
        for (const auto& p : pts)
            screen.push_back(toScreen(p));
        renderer.drawPolyline(screen.data(), static_cast<int>(screen.size()), width, color);
    };

    // The settle: scale about the mark's centre (p = s * p + t, so t = c - s * c).
    const float cx = rect.x + rect.width * 0.5f;
    const float cy = rect.y + rect.height * 0.5f;
    renderer.pushTransform(cx - f.scale * cx, cy - f.scale * cy, f.scale);

    if (!m_fill)
        m_fill = markDocument(Mark::kMainPath);
    if (!m_shard)
        m_shard = markDocument(Mark::kShardPath);
    if (m_fill && f.fillOpacity > 0.0f) {
        renderer.setOpacity(f.fillOpacity * visibility);
        AestraUI::NUISVGRenderer::render(renderer, *m_fill, rect);
    }
    if (m_shard && f.shardOpacity > 0.0f) {
        renderer.setOpacity(f.shardOpacity * visibility);
        const float d = f.shardOffset * unit;
        AestraUI::NUISVGRenderer::render(renderer, *m_shard, AestraUI::NUIRect(rect.x + d, rect.y + d, rect.width, rect.height));
    }
    renderer.setOpacity(1.0f);

    // Hairline outline (website: 7 units), drawn on from the mark's first point.
    stroke(Mark::polylineSpan(mainOutline(), 0.0f, f.outlineDrawn), std::max(1.0f, 7.0f * unit),
           theme.textPrimary.withAlpha(f.outlineOpacity * visibility));
    // The light along the cut: a soft wide glow under a bright core.
    const auto light = Mark::polylineSpan(cutLine(), f.cutFrom, f.cutTo);
    stroke(light, std::max(4.0f, 20.0f * unit * 1.6f), theme.textPrimary.withAlpha(0.22f * f.cutOpacity * visibility));
    stroke(light, std::max(1.5f, 7.0f * unit), theme.textPrimary.withAlpha(f.cutOpacity * visibility));

    renderer.popTransform();
}

void ProjectLoadingOverlay::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_isVisible)
        return;
    setDirty(true); // keep frames coming while the mark animates

    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - m_shownAt).count();
    const double dt = std::chrono::duration<double>(now - m_lastFrame).count();
    m_lastFrame = now;
    const float visibility = Mark::overlayVisibility(seconds);
    if (visibility <= 0.0f)
        return; // a load this short shows nothing (it still takes input, so nothing lands mid-load)

    const float target = m_progress ? m_progress->fraction() : 0.0f;
    m_shownFraction += (target - m_shownFraction) * static_cast<float>(std::min(1.0, dt * 10.0));

    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const AestraUI::NUIRect bounds = getBounds();
    renderer.fillRect(bounds, theme.overlay.withAlpha(theme.overlay.a * visibility));

    const float nameFont = theme.fontSizeL;
    const float lineFont = theme.fontSizeS;
    const float blockHeight = kMarkSize + 24.0f + nameFont + 14.0f + kBarHeight + 10.0f + lineFont;
    float y = bounds.y + std::max(0.0f, (bounds.height - blockHeight) * 0.5f);
    const float cx = bounds.x + bounds.width * 0.5f;

    // The mark animates in time since the overlay appeared, so it always starts from its first stroke.
    drawMark(renderer, AestraUI::NUIRect(cx - kMarkSize * 0.5f, y, kMarkSize, kMarkSize), seconds - 0.12, visibility);
    y += kMarkSize + 24.0f;

    const std::string title = m_projectName.empty() ? std::string("Opening project") : "Opening " + m_projectName;
    renderer.drawTextCentered(title, AestraUI::NUIRect(bounds.x, y, bounds.width, nameFont),
                              nameFont, theme.textPrimary.withAlpha(visibility));
    y += nameFont + 14.0f;

    const AestraUI::NUIRect bar(cx - kBarWidth * 0.5f, y, kBarWidth, kBarHeight);
    renderer.fillRoundedRect(bar, kBarHeight * 0.5f, theme.textPrimary.withAlpha(0.12f * visibility));
    if (m_shownFraction > 0.0f) {
        renderer.setOpacity(visibility); // fades with the overlay; the fill itself is the theme's opaque accent
        renderer.fillRoundedRect(AestraUI::NUIRect(bar.x, bar.y, std::max(kBarHeight, bar.width * m_shownFraction), bar.height),
                                 kBarHeight * 0.5f, theme.primary);
        renderer.setOpacity(1.0f);
    }
    y += kBarHeight + 10.0f;

    const std::string line =
        m_progress ? Mark::progressLine(m_progress->filesDone.load(), m_progress->filesTotal.load()) : std::string();
    if (!line.empty()) {
        renderer.drawTextCentered(line, AestraUI::NUIRect(bounds.x, y, bounds.width, lineFont), lineFont,
                                  theme.textSecondary.withAlpha(visibility));
    }
}

bool ProjectLoadingOverlay::onMouseEvent(const AestraUI::NUIMouseEvent&) {
    return m_isVisible; // the project is being replaced: nothing underneath takes a click meanwhile
}

bool ProjectLoadingOverlay::onKeyEvent(const AestraUI::NUIKeyEvent&) {
    return m_isVisible;
}

} // namespace Aestra
