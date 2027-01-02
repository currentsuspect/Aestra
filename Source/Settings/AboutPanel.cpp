// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AboutPanel.h"

#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "ProjectLoadingMark.h"
#include "TextFit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <utility>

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
    "I hope you make your best music here, and that Aestra becomes a home for you.";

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

std::string findAsset(const std::string& relative) {
    namespace fs = std::filesystem;
    std::error_code ec;

    if (const char* fontDir = std::getenv("AESTRA_FONT_DIR")) {
        const fs::path candidate = fs::path(fontDir).parent_path() / relative;
        if (fs::exists(candidate, ec))
            return candidate.string();
    }

    std::vector<fs::path> roots;
    roots.push_back(fs::current_path(ec));
    const fs::path exeDir = executableDir();
    if (!exeDir.empty())
        roots.push_back(exeDir);

    const fs::path rel = fs::path("AestraAssets") / relative;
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

namespace HS = AestraUI::HistorySheet;
constexpr float kWidth = 760.0f, kHeight = 420.0f, kPad = 18.0f, kLeftW = 250.0f, kGutter = 30.0f, kRowH = 28.0f;
constexpr int kTimesPlayed = 2; // the logo's animation, each time About opens (owner, 30 Dec 2026)

/// What Aestra is built with and has to name. The whole notices are in AestraAssets/third-party/Licences.txt.
struct Part {
    const char* name;
    const char* by;
    const char* licence;
};
constexpr Part kParts[] = {
    {"VST 3 SDK", "Steinberg Media Technologies", "MIT"},
    {"CLAP", "Alexandre Bique", "MIT"},
    {"RtAudio, RtMidi", "Gary P. Scavone", "MIT"},
    {"Signalsmith Stretch, Linear", "Signalsmith Audio", "MIT"},
    {"Opus, Opusfile, Ogg", "Xiph.Org and others", "BSD"},
    {"miniaudio", "David Reid", "MIT-0"},
    {"stb", "Sean Barrett", "Public domain"},
    {"FreeType", "The FreeType Project", "FreeType"},
    {"ThorVG", "ThorVG Project", "MIT"},
    {"SDL", "Sam Lantinga and others", "zlib"},
    {"libsodium", "Frank Denis", "ISC"},
    {"Archivo, the typeface", "Omnibus-Type", "Open Font"},
    {"DeepFilterNet, downloaded for Denoise", "Hendrik Schr\xC3\xB6ter", "MIT"},
};

} // namespace

const std::string& AboutPanel::bodyText() {
    return kBodyText;
}

AboutPanel::AboutPanel() {
    setVisible(false);
}

void AboutPanel::show() {
    m_isVisible = true;
    m_licences = false;
    m_hovered = m_pressed = -1;
    m_shownAt = std::chrono::steady_clock::now();
    setVisible(true);
    setDirty(true);
}

void AboutPanel::hide() {
    m_isVisible = false;
    setVisible(false);
    setDirty(true);
}

// One list for painting and clicking: a button is where it is drawn.
void AboutPanel::layout() {
    const auto b = getBounds();
    const float w = std::min(kWidth, std::max(320.0f, b.width - 32.0f)), h = kHeight;
    m_dialogRect = {std::round(b.x + (b.width - w) * 0.5f), std::round(b.y + std::max(0.0f, (b.height - h) * 0.5f)), w, h};
    const float left = m_dialogRect.x + kPad, foot = m_dialogRect.bottom() - 14.0f - kRowH;
    m_logoRect = {left, m_dialogRect.y + 46.0f, kLeftW, 190.0f};
    m_buttons.clear();
    m_buttons.push_back({HS::closeRect(m_dialogRect), "", [this] { hide(); }});
    m_buttons.push_back({{left, foot, kLeftW, kRowH}, "Copy for a bug report", [this] { if (onCopyDetails) onCopyDetails(); }});
    float x = left + kLeftW + kGutter;
    const auto key = [&](const char* label, std::function<void()> action) {
        const float width = HS::buttonWidth(label, HS::ButtonKind::Quiet) + 4.0f;
        m_buttons.push_back({{x, foot, width, kRowH}, label, std::move(action)});
        x += width + 8.0f;
    };
    const auto link = [this](const char* address) { return [this, address] { if (onOpen) onOpen(address); }; };
    if (m_licences) {
        key("Back", [this] { m_licences = false; });
        key("Read the full text", [this] {
            const std::string file = findAsset("third-party/Licences.txt");
            if (onOpen && !file.empty()) onOpen(file);
        });
        return;
    }
    key("What\xE2\x80\x99s new", link("https://aestra.studio/changelog"));
    key("Website", link("https://aestra.studio"));
    key("Discord", link("https://discord.gg/WW4JSNex4u"));
    key("YouTube", link("https://www.youtube.com/@aestrastudios"));
    key("Licences", [this] { m_licences = true; });
}

void AboutPanel::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_isVisible)
        return;
    namespace Mark = ProjectLoadingMark;
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    layout();
    HS::drawSheet(renderer, getBounds(), m_dialogRect);
    const auto& d = m_dialogRect;
    renderer.drawText("About Aestra", {d.x + kPad + 2.0f, d.y + 15.0f}, 14.0f, t.textPrimary);
    HS::drawClose(renderer, m_buttons[0].rect, m_hovered == 0);

    // The logo draws itself, then stays still: no frame is asked for after that, so an open About costs nothing.
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_shownAt).count();
    if (!Mark::resting(seconds, kTimesPlayed)) setDirty(true);
    AestraUI::Depth::bed(renderer, m_logoRect, 9.0f, AestraUI::Depth::Cut::Deep);
    constexpr float kMark = 144.0f;
    m_mark.draw(renderer, {std::round(m_logoRect.x + (m_logoRect.width - kMark) * 0.5f), std::round(m_logoRect.y + (m_logoRect.height - kMark) * 0.5f), kMark, kMark},
                Mark::playThenRest(seconds, kTimesPlayed), 1.0f);

    renderer.drawText(kProductName, {m_logoRect.x + 2.0f, d.y + 252.0f}, 24.0f, t.textPrimary);
    const AestraUI::NUIRect well{m_logoRect.x, d.y + 292.0f, kLeftW, 76.0f};
    AestraUI::Depth::bed(renderer, well, 8.0f);
    float y = well.y + 9.0f;
    for (const auto& [name, value] : {std::pair<const char*, std::string>{"Version", facts.version}, {"System", facts.system}, {"Sound", facts.sound}}) {
        renderer.drawText(name, {well.x + 12.0f, y}, 12.0f, t.textMuted);
        renderer.drawText(AestraUI::ellipsizeEnd(renderer, value, 12.0f, well.width - 96.0f), {well.x + 84.0f, y}, 12.0f, t.textPrimary);
        y += 21.0f;
    }

    const AestraUI::NUIRect right{m_logoRect.right() + kGutter, d.y + 46.0f, d.right() - kPad - m_logoRect.right() - kGutter, 318.0f};
    if (m_licences) renderLicences(renderer, right);
    else renderLetter(renderer, right);
    renderer.fillRect({right.x, right.bottom(), right.width, 1.0f}, t.borderSubtle);
    for (size_t i = 1; i < m_buttons.size(); ++i)
        HS::drawButton(renderer, m_buttons[i].rect, m_buttons[i].label, HS::ButtonKind::Secondary, m_hovered == static_cast<int>(i),
                       m_pressed == static_cast<int>(i));
}

void AboutPanel::renderLetter(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& area) {
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    renderer.drawText(kTagline, {area.x, area.y + 2.0f}, 24.0f, t.textPrimary);
    constexpr float kFont = 14.0f, kLine = 21.0f;
    const auto measure = [&renderer](const std::string& s) { return renderer.measureText(s, kFont).width; };
    float y = area.y + 52.0f;
    for (const JustifiedLine& line : wrapJustifiedParagraphs(kBodyText, area.width, measure)) {
        std::string words;
        for (const auto& word : line.words) words += (words.empty() ? "" : " ") + word;
        renderer.drawText(words, {area.x, y}, kFont, t.textPrimary.withAlpha(0.9f));
        y += kLine + (line.lastInParagraph ? 11.0f : 0.0f);
    }
    renderer.drawText("Dylan Makori", {area.x, y + 5.0f}, kFont, t.textPrimary);
}

void AboutPanel::renderLicences(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& area) {
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    renderer.drawText("Built with", {area.x, area.y + 2.0f}, 24.0f, t.textPrimary);
    float y = area.y + 46.0f;
    for (const Part& part : kParts) {
        const float licenceW = renderer.measureText(part.licence, 12.0f).width;
        renderer.drawText(part.name, {area.x, y}, 12.0f, t.textPrimary);
        renderer.drawText(part.by, {area.x + 218.0f, y}, 12.0f, t.textSecondary);
        renderer.drawText(part.licence, {area.right() - licenceW, y}, 12.0f, t.textMuted);
        y += 20.0f;
    }
}

int AboutPanel::buttonAt(const AestraUI::NUIPoint& p) const {
    for (size_t i = 0; i < m_buttons.size(); ++i)
        if (m_buttons[i].rect.contains(p)) return static_cast<int>(i);
    return -1;
}

bool AboutPanel::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible)
        return false;
    layout();
    const int at = buttonAt(event.position);
    if (at != m_hovered) {
        m_hovered = at;
        setDirty(true);
    }
    if (event.button != AestraUI::NUIMouseButton::Left) return true;
    if (event.pressed) {
        m_pressed = at;
        if (at < 0 && !m_dialogRect.contains(event.position)) hide();
        else if (m_logoRect.contains(event.position)) m_shownAt = std::chrono::steady_clock::now(); // play it again
        setDirty(true);
    } else if (event.released) {
        const int pressed = std::exchange(m_pressed, -1);
        setDirty(true);
        if (pressed >= 0 && pressed == at) {
            const auto action = m_buttons[static_cast<size_t>(at)].action; // a copy: Licences changes the list
            action();
        }
    }
    return true;
}

bool AboutPanel::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible)
        return false;
    if (event.pressed && event.keyCode == AestraUI::NUIKeyCode::Escape) {
        if (m_licences) m_licences = false;
        else hide();
        setDirty(true);
    }
    return true;
}

} // namespace Aestra
