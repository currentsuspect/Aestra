// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraMarkPainter.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <string>
#include <vector>

namespace Aestra {

namespace {
namespace Mark = ProjectLoadingMark;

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

void AestraMarkPainter::draw(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect, const Mark::Frame& f, float visibility) {
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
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

} // namespace Aestra
