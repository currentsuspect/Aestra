// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// What the window shows while a project opens: the screen dimmed, the Aestra mark animating (ProjectLoadingMark),
// the project's name and a progress bar. The app keeps drawing frames during the load, so the window answers
// instead of hanging; the overlay takes every click and key until the project is in.

#include "AestraMarkPainter.h"
#include "NUIComponent.h"

#include "IO/ProjectAssetDecode.h"

#include <chrono>
#include <memory>
#include <string>

namespace Aestra {

class ProjectLoadingOverlay : public AestraUI::NUIComponent {
public:
    ProjectLoadingOverlay();

    /// Show for @p projectName; the bar and the file count follow @p progress (written by the decode worker).
    void show(const std::string& projectName, std::shared_ptr<const Audio::ProjectAssetDecodeProgress> progress);
    void hide();
    bool isDialogVisible() const { return m_isVisible; }

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

private:

    bool m_isVisible{false};
    std::string m_projectName;
    std::shared_ptr<const Audio::ProjectAssetDecodeProgress> m_progress;
    float m_shownFraction{0.0f}; ///< eases toward the decoded share so the bar glides between files
    std::chrono::steady_clock::time_point m_shownAt{};
    std::chrono::steady_clock::time_point m_lastFrame{};
    AestraMarkPainter m_mark;
};

} // namespace Aestra
