// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AboutPanel.h"

#include "AestraPanelWindow.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace Aestra {

namespace {

const std::string kBodyText =
    "Aestra is a Digital Audio Workstation built for flow.\n"
    "\n"
    "I built this DAW because I couldn’t find one that worked the way I wanted (and was free). So here we are today.\n"
    "\n"
    "It’s lightweight, and it’s working its way toward becoming a tool you find yourself picking up more and more each day.\n"
    "\n"
    "I hope you make your best music here, and that Aestra becomes a home for you.\n"
    "\n"
    "~ Dylan Makori.";

std::filesystem::path executableDir() {
#ifdef _WIN32
    char buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (len == 0 || len == MAX_PATH)
        return {};
    return std::filesystem::path(std::string(buf, len)).parent_path();
#else
    std::error_code ec;
    auto p = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec)
        return {};
    return p.parent_path();
#endif
}

std::string findBrandAsset(const std::string& relative) {
    namespace fs = std::filesystem;
    std::error_code ec;

    if (const char* fontDir = std::getenv("AESTRA_FONT_DIR")) {
        const fs::path candidate = fs::path(fontDir).parent_path() / "brand" / relative;
        if (fs::exists(candidate, ec))
            return candidate.string();
    }

    std::vector<fs::path> roots;
    roots.push_back(fs::current_path(ec));
    const fs::path exeDir = executableDir();
    if (!exeDir.empty())
        roots.push_back(exeDir);

    const fs::path rel = fs::path("AestraAssets") / "brand" / relative;
    for (fs::path probe : roots) {
        while (!probe.empty()) {
            const fs::path candidate = probe / rel;
            if (fs::exists(candidate, ec) && !ec)
                return candidate.string();
            const fs::path parent = probe.parent_path();
            if (parent == probe)
                break;
            probe = parent;
        }
    }
    return {};
}

} // namespace

const std::string& AboutPanel::bodyText() {
    return kBodyText;
}

AboutPanel::AboutPanel() {
    setVisible(false);
}

void AboutPanel::show() {
    m_isVisible = true;
    m_closeHovered = false;
    setVisible(true);
    setDirty(true);
}

void AboutPanel::hide() {
    m_isVisible = false;
    setVisible(false);
    setDirty(true);
}

void AboutPanel::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_isVisible)
        return;

    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const AestraUI::NUIRect parentBounds = getBounds();

    renderer.fillRect(parentBounds, theme.overlay);

    const float pad = theme.spacingL;
    const float bodyFont = theme.fontSizeM;
    const float lineHeight = std::round(bodyFont * 1.5f);
    const float paragraphGap = std::round(lineHeight * 0.55f);
    const float taglineFont = theme.fontSizeXXL;
    const float headerRowHeight = taglineFont;
    const float logoHeight = 64.0f;
    const float logoWidth = logoHeight * (932.0f / 1000.0f);
    const float dividerGap = theme.spacingM;

    const float maxDialogWidth = std::max(240.0f, parentBounds.width - 48.0f);
    const float dialogWidth = std::min(480.0f, maxDialogWidth);
    const float bodyWidth = dialogWidth - pad * 2.0f;

    if (!m_logo) {
        const std::string logoPath = findBrandAsset("aestra-mark.svg");
        if (!logoPath.empty())
            m_logo = AestraUI::NUISVGParser::parseFile(logoPath);
    }

    auto measure = [&renderer, bodyFont](const std::string& s) { return renderer.measureText(s, bodyFont).width; };

    const std::vector<JustifiedLine> lines = wrapJustifiedParagraphs(kBodyText, bodyWidth, measure);
    float bodyHeight = 0.0f;
    for (const JustifiedLine& line : lines) {
        bodyHeight += lineHeight;
        if (line.lastInParagraph)
            bodyHeight += paragraphGap;
    }
    if (!lines.empty())
        bodyHeight -= paragraphGap;

    const float titleBarHeight = 32.0f;
    const float dialogHeight = titleBarHeight + pad + logoHeight + theme.spacingM + headerRowHeight + theme.spacingM +
                               dividerGap + bodyHeight + pad;

    AestraUI::NUIRect dialog(parentBounds.x + (parentBounds.width - dialogWidth) * 0.5f,
                             parentBounds.y + std::max(0.0f, (parentBounds.height - dialogHeight) * 0.5f), dialogWidth,
                             dialogHeight);
    m_dialogRect = dialog;

    AestraUI::DialogChrome chrome;
    chrome.panel = dialog;
    chrome.title = kTitle;
    chrome.showClose = true;
    chrome.closeHovered = m_closeHovered;
    const AestraUI::NUIRect content = AestraUI::drawDialogChrome(renderer, chrome);

    const float x0 = content.x + pad;
    const float innerWidth = content.width - pad * 2.0f;
    float y = content.y + pad;

    if (m_logo) {
        const AestraUI::NUIRect logoRect(x0 + (innerWidth - logoWidth) * 0.5f, y, logoWidth, logoHeight);
        AestraUI::NUISVGRenderer::render(renderer, *m_logo, logoRect);
    }
    y += logoHeight + theme.spacingM;

    const AestraUI::NUISize taglineSize = renderer.measureText(kTagline, taglineFont);
    renderer.drawText(
        kTagline,
        AestraUI::NUIPoint(x0 + (innerWidth - taglineSize.width) * 0.5f,
                           renderer.calculateTextY(AestraUI::NUIRect(x0, y, innerWidth, headerRowHeight), taglineFont)),
        taglineFont, theme.textPrimary);

    y += headerRowHeight + theme.spacingM;

    renderer.drawLine(AestraUI::NUIPoint(x0, y), AestraUI::NUIPoint(x0 + innerWidth, y), theme.layout.dividerWidth,
                      theme.borderSubtle);
    y += dividerGap;

    const AestraUI::NUIRect bodyArea(x0, y, innerWidth, bodyHeight);
    drawJustified(renderer, kBodyText, bodyArea, bodyFont, lineHeight, theme.textPrimary);
}

void AboutPanel::drawJustified(AestraUI::NUIRenderer& renderer, const std::string& text, const AestraUI::NUIRect& area,
                               float fontSize, float lineHeight, const AestraUI::NUIColor& color) {
    auto measure = [&renderer, fontSize](const std::string& s) { return renderer.measureText(s, fontSize).width; };

    const std::vector<JustifiedLine> lines = wrapJustifiedParagraphs(text, area.width, measure);
    const float sp = spaceWidth(measure);

    float y = area.y;
    for (const JustifiedLine& line : lines) {
        const size_t gaps = line.words.size() > 1 ? line.words.size() - 1 : 0;
        float extra = 0.0f;
        if (!line.lastInParagraph && gaps > 0) {
            const float slack = area.width - line.naturalWidth;
            if (slack > 0.0f)
                extra = slack / static_cast<float>(gaps);
        }

        float x = area.x;
        for (size_t w = 0; w < line.words.size(); ++w) {
            renderer.drawText(line.words[w], AestraUI::NUIPoint(x, y), fontSize, color);
            x += measure(line.words[w]) + sp + extra;
        }
        y += lineHeight;
        if (line.lastInParagraph)
            y += std::round(lineHeight * 0.55f);
    }
}

bool AboutPanel::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible)
        return false;

    const AestraUI::NUIRect closeRect = AestraUI::dialogCloseButtonRect(m_dialogRect);

    if (event.type == AestraUI::NUIMouseEventType::Move) {
        const bool hovered = closeRect.contains(event.position);
        if (hovered != m_closeHovered) {
            m_closeHovered = hovered;
            setDirty(true);
        }
        return true;
    }

    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        if (closeRect.contains(event.position)) {
            hide();
            return true;
        }
        if (!m_dialogRect.contains(event.position)) {
            hide();
            return true;
        }
        return true;
    }

    return true;
}

bool AboutPanel::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible)
        return false;
    if (event.pressed && event.keyCode == AestraUI::NUIKeyCode::Escape) {
        hide();
    }
    return true;
}

} // namespace Aestra
