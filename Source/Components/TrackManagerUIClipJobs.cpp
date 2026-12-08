// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FD-106: the timeline's side of the long clip jobs (Denoise, Bounce in Place). The menu rows are their own progress
// bars; the clips show a thin fill along their bottom edge if the menu is dismissed while a job runs. Nothing here
// runs a job: it asks the hooks the app filled in.
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"

#include <algorithm>

namespace Aestra {
namespace Audio {

void TrackManagerUI::setClipJobHooks(ClipJobUiHooks hooks) {
    m_clipJobs = std::move(hooks);
    for (const auto& track : m_trackUIComponents)
        if (track)
            track->setClipJobStatus(m_clipJobs.status);
}

void TrackManagerUI::afterClipJobApplied() {
    if (!m_trackManager)
        return;
    clearClipSelection();
    m_trackManager->refreshTimelinePatternInstances();
    refreshTracks();
    invalidateCache();
    scheduleTimelineMinimapRebuild();
}

void TrackManagerUI::addClipJobMenuItems(::AestraUI::NUIContextMenu& menu, ClipInstanceID clip, bool audio,
                                         bool bounceable) {
    using Item = ::AestraUI::NUIContextMenuItem;
    const auto status = m_clipJobs.status;
    // One provider shape for both rows: the clip's job, as the menu row reports it.
    const auto provider = [status, clip]() {
        Item::Progress p;
        if (!status)
            return p;
        const ClipJobStatus s = status(clip);
        p.active = s.active;
        p.fraction = s.fraction;
        p.label = s.label;
        return p;
    };
    if (audio && m_clipJobs.denoise) {
        auto item = std::make_shared<Item>("Denoise");
        const std::string unavailable = m_clipJobs.denoiseUnavailable ? m_clipJobs.denoiseUnavailable() : std::string();
        item->setEnabled(unavailable.empty());
        item->setProgressProvider(provider);
        item->setOnClick([this, clip]() {
            if (m_clipJobs.denoise)
                m_clipJobs.denoise(clip);
        });
        menu.addItem(item);
    }
    if (bounceable) {
        auto item = std::make_shared<Item>("Bounce in Place");
        item->setProgressProvider(provider);
        item->setOnClick([this]() { bounceSelectedClipsInPlace(); });
        menu.addItem(item);
    }
}

// A thin fill along the bottom edge of each clip whose job is running: the progress stays on the clip after the menu
// that started it is dismissed. Flat, no glow.
void TrackUIComponent::drawClipJobFills(AestraUI::NUIRenderer& renderer) {
    if (!m_clipJobStatus)
        return;
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    for (const auto& entry : m_allClipBounds) {
        const ClipJobStatus status = m_clipJobStatus(entry.first);
        if (!status.active)
            continue;
        const AestraUI::NUIRect& r = entry.second;
        constexpr float kThickness = 3.0f;
        const float width = std::max(1.0f, r.width * std::clamp(status.fraction, 0.0f, 1.0f));
        renderer.fillRect(AestraUI::NUIRect(r.x, r.y + r.height - kThickness, r.width, kThickness),
                          theme.primary.withAlpha(0.25f));
        renderer.fillRect(AestraUI::NUIRect(r.x, r.y + r.height - kThickness, width, kThickness), theme.primary);
    }
}

} // namespace Audio
} // namespace Aestra
