// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <atomic>
#include <functional>
#include <vector>

#include "../AestraPlat/include/AestraPlatform.h"
#include "../AestraUI/Core/NUIComponent.h"
#include "NUICustomWindow.h"
#include "HeldKeys.h"
#include "../Components/DragChip.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Core/NUIAdaptiveFPS.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "NUIMenuBar.h"
#include "NUIContextMenu.h"
#include "TransportTypes.h"

// Forward declarations
namespace Aestra {
    class SettingsDialog;
    class ConfirmationDialog;
    class AboutPanel;
    class RecoveryDialog;
    class MissingAssetsDialog;
    class ProjectBrowserDialog;
    class ModalSheet;
    class BPMDisplay;
    class ProjectLoadingOverlay;
}
class UnifiedHUD;
class TextDiagnosticOverlay;
class AestraRootComponent;
class AestraContent;

class AestraWindowManager {
public:
    /// Hold input while something renders the live song off the UI thread (an Audition bounce): presses, the wheel,
    /// key presses and typing are dropped; moves and releases are not. The window keeps painting.
    void setInputHold(std::function<bool()> held);
    /** @brief Construct the window manager and its top-level UI services. */
    AestraWindowManager();
    /** @brief Tear down the native window, renderer, and owned UI hierarchy. */
    ~AestraWindowManager();

    struct WindowConfig {
        /** @brief Window title shown by the platform host. */
        std::string title;
        /** @brief Initial window width. */
        int width;
        /** @brief Initial window height. */
        int height;
        /** @brief Whether the window starts in fullscreen mode. */
        bool fullscreen;
        /** @brief Whether the window starts maximized (#655: was hard-coded true). */
        bool startMaximized = true;
    };

    using TransportAction = Aestra::TransportAction;

    /** @brief Initialize the window, renderer, and root component. */
    bool initialize(const WindowConfig& config);
    /** @brief Shut down the window manager and release owned resources: the views first, the window last. */
    void shutdown();
    /**
     * @brief Let go of the content, root and dialogs while the window is still there (#994).
     *
     * Rows and panels keep raw pointers to the window (the platform bridge) and use them as they are destroyed, for
     * instance to cancel a drag's cursor capture. shutdown() calls this first; a caller that holds the content too lets
     * go of it after this and before shutdown(), so the last view is gone before the window.
     */
    void releaseViews();
    /** @brief Pump platform events once. */
    bool processEvents();
    /** @brief Render the current UI frame. */
    void render();

    /** @brief Get the platform bridge/window wrapper. */
    AestraUI::NUIPlatformBridge* getWindow() { return m_window.get(); }
    const std::string& startProblem() const { return m_startProblem; } ///< why initialize() failed, for the user
    /** @brief Get the active renderer. */
    AestraUI::NUIRenderer* getRenderer() { return m_renderer.get(); }
    /** @brief Get the root component attached to the window. */
    AestraRootComponent* getRootComponent() { return m_rootComponent.get(); }

    /// True when some overlay needs rendering every frame regardless of
    /// dirtiness: the performance HUD (needs fresh profiler samples), any
    /// visible dialog, or an open menu. Used by idle frame elision
    /// (labs/perf/idle-frame-elision-spec.md).
    bool requiresContinuousRender() const;
    /** @brief Get the custom window chrome widget. */
    AestraUI::NUICustomWindow* getCustomWindow() { return m_customWindow.get(); }
    /** @brief Get the unified HUD overlay. */
    UnifiedHUD* getUnifiedHUD() { return m_unifiedHUD.get(); }

    /** @brief Get the adaptive-FPS controller. */
    AestraUI::NUIAdaptiveFPS* getAdaptiveFPS() { return m_adaptiveFPS.get(); }

    /** @brief Attach the main content view. */
    void setContent(std::shared_ptr<AestraContent> content);
    /** @brief Attach the settings dialog. */
    void setSettingsDialog(std::shared_ptr<Aestra::SettingsDialog> dialog);
    /// Wire the title bar's membership status cluster ("Signed out" / "Core"). Call at startup.
    void setOnMembershipClicked(std::function<void()> callback);
    /** @brief Attach the confirmation dialog. */
    void setConfirmationDialog(std::shared_ptr<Aestra::ConfirmationDialog> dialog);

    void setAboutPanel(std::shared_ptr<Aestra::AboutPanel> dialog);
    /// The dimmed screen and animated mark shown while a project opens; drawn over everything. Input during the
    /// load is held through setInputHold, not routed here.
    void setProjectLoadingOverlay(std::shared_ptr<Aestra::ProjectLoadingOverlay> overlay) { m_projectLoadingOverlay = std::move(overlay); }
    /** @brief Attach the recovery dialog. */
    void setRecoveryDialog(std::shared_ptr<Aestra::RecoveryDialog> dialog);
    /** @brief Attach the missing-assets dialog (T-7 relink/recovery). */
    void setMissingAssetsDialog(std::shared_ptr<Aestra::MissingAssetsDialog> dialog);
    /** @brief Attach the File > Open Project browser (#19, slice 1). */
    void setProjectBrowserDialog(std::shared_ptr<Aestra::ProjectBrowserDialog> dialog);
    /** @brief Attach a sheet (a whole-window modal: Open a project, the file picker). Routed and drawn as one. */
    void addSheet(std::shared_ptr<Aestra::ModalSheet> sheet);
    /** @brief The sheet taking input now (the newest visible one), or nullptr. */
    Aestra::ModalSheet* visibleSheet() const;
    Aestra::BPMDisplay* tempoDisplay() const;
    /** @brief Recovery, missing audio, confirm or About is up: they block the root and have no field to type in. */
    bool textlessModalVisible() const;
    /** @brief Any dialog, sheet or loading cover is up. */
    bool isModalDialogOpen() const;
    /** @brief Attach the unified HUD overlay. */
    void setUnifiedHUD(std::shared_ptr<UnifiedHUD> hud);
    void setTextDiagnostics(std::shared_ptr<TextDiagnosticOverlay> overlay);

    /** @brief Get the settings dialog. */
    std::shared_ptr<Aestra::SettingsDialog> getSettingsDialog() { return m_settingsDialog; }
    /** @brief Get the confirmation dialog. */
    std::shared_ptr<Aestra::ConfirmationDialog> getConfirmationDialog() { return m_confirmationDialog; }

    std::shared_ptr<Aestra::AboutPanel> getAboutPanel() { return m_aboutPanel; }
    /** @brief Get the recovery dialog. */
    std::shared_ptr<Aestra::RecoveryDialog> getRecoveryDialog() { return m_recoveryDialog; }
    /** @brief Get the missing-assets dialog. */
    std::shared_ptr<Aestra::MissingAssetsDialog> getMissingAssetsDialog() { return m_missingAssetsDialog; }
    /** @brief Get the File > Open Project browser. */
    std::shared_ptr<Aestra::ProjectBrowserDialog> getProjectBrowserDialog() { return m_projectBrowserDialog; }
    /** @brief Show the File > Open Project browser. */
    void showProjectBrowserDialog();
    /** @brief Get the export dialog. */
    std::shared_ptr<class ExportDialog> getExportDialog() { return m_exportDialog; }
    /** @brief Attach the export dialog. */
    void setExportDialog(std::shared_ptr<class ExportDialog> dialog);

    /** @brief Attach the main menu bar. */
    void setMenuBar(std::shared_ptr<AestraUI::NUIMenuBar> menuBar);
    /** @brief Show a dropdown context menu anchored to the title area. */
    void showDropdownMenu(std::shared_ptr<AestraUI::NUIContextMenu> menu, float xOffset);
    /** @brief Hide the active dropdown menu if present. */
    void hideActiveMenu();
    /** @brief Check whether any dropdown menu is open. */
    bool isMenuOpen() const;

    /** @brief Update the native window title. */
    void setWindowTitle(const std::string& title);
    void setProjectStatus(const std::string& name, bool modified, const std::string& note);
    /// The branch and version chip beside the project name; a click calls @p onClick with the chip's left edge.
    void setVersionChip(const std::string& branch, const AestraUI::NUIColor& color, const std::string& version);
    void setOnVersionChip(std::function<void(float)> onClick);
    /** @brief Toggle fullscreen mode. */
    void toggleFullScreen();
    /** @brief Check whether the native window is fullscreen. */
    bool isFullScreen() const;
    /** @brief Swap the renderer backbuffer to screen. */
    double swapBuffers(); ///< Presents the frame; returns the seconds it waited.

    /** @brief Update the title-bar export progress indicator. */
    void setExportProgress(float progress);  // 0-1, -1 for indeterminate
    /** @brief Toggle the title-bar exporting state. */
    void setExporting(bool exporting);
    /** @brief Set the callback fired when the export button is pressed. */
    void setOnExportRequested(std::function<void()> cb);

    /** @brief Load and prepare custom cursor assets. */
    void initializeCustomCursors();
    /** @brief Render the current custom cursor. */
    void renderCustomCursor();
    /** @brief Update cursor visibility and style. */
    // updateCursorState removed — was dead code, never called.
    // If restoring, check cursorCaptureActive in NUIPlatformBridge first:
    // hidden-cursor drag now owns cursor suppression, not this method.

    // Callbacks setters (forwarded to Bridge)
    void setCloseCallback(std::function<void()> cb) { if (m_window) m_window->setCloseCallback(cb); }
    void setResizeCallback(std::function<void(int, int)> cb) { if (m_window) m_window->setResizeCallback(cb); }
    void setTransportCallback(std::function<void(TransportAction)> cb);
    void setSaveCallback(std::function<void()> cb);
    // ... others handled internally or exposed as needed

    /** @brief Get the last known mouse x position. */
    int getLastMouseX() const { return m_lastMouseX; }
    /** @brief Get the last known mouse y position. */
    int getLastMouseY() const { return m_lastMouseY; }

    /** @brief Get the current modifier-key state. */
    AestraUI::NUIModifiers getKeyModifiers() const { return m_keyModifiers; }
    /** @brief Override the cached modifier-key state. */
    void setKeyModifiers(AestraUI::NUIModifiers mods) { m_keyModifiers = mods; }

    /** @brief Mark the start of a rendered frame. */
    void beginFrame();
    /** @brief Finish the current frame and return suggested sleep time. */
    double endFrame(); // Returns sleep time
    /** @brief Get the most recent frame delta in seconds. */
    double getDeltaTime() const { return m_deltaTime; }

    // Window state capture/restore for persistence (Issue #120)
    struct WindowState {
        /** @brief Stored window x position. */
        int x = 100;
        /** @brief Stored window y position. */
        int y = 100;
        /** @brief Stored window width. */
        int width = 1280;
        /** @brief Stored window height. */
        int height = 720;
        /** @brief Stored maximized-state flag. */
        bool maximized = false;
    };
    /** @brief Capture the current native window placement. */
    WindowState captureWindowState() const;
    /** @brief Restore a previously captured native window placement. */
    void applyWindowState(const WindowState& state);

private:
    std::unique_ptr<AestraUI::NUIPlatformBridge> m_window;
    std::string m_startProblem;
    std::unique_ptr<AestraUI::NUIRenderer> m_renderer;
    Aestra::DragChip m_dragChip; ///< what the pointer carries during a drag

    std::shared_ptr<AestraRootComponent> m_rootComponent;
    std::shared_ptr<AestraUI::NUICustomWindow> m_customWindow;

    // Weak pointers to content? No, WindowManager effectively owns the view hierarchy.
    // But AestraContent is the model/view-controller hybrid.
    // For now shared_ptr is fine as AestraApp holds it too.
    std::shared_ptr<AestraContent> m_content;

    std::shared_ptr<Aestra::SettingsDialog> m_settingsDialog;
    bool m_modalWasOpen = false; // for the one-time cursor hand-back when a modal opens
    bool m_popupWasOpen = false; // likewise for a menu/dropdown (File menu over a panel edge)
    std::function<bool()> m_inputHold; // setInputHold: a bounce rendering the live song
    std::shared_ptr<Aestra::ConfirmationDialog> m_confirmationDialog;

    std::shared_ptr<Aestra::AboutPanel> m_aboutPanel;
    std::shared_ptr<Aestra::ProjectLoadingOverlay> m_projectLoadingOverlay;
    bool m_confirmationDialogRaised{false};
    std::shared_ptr<Aestra::RecoveryDialog> m_recoveryDialog;
    std::shared_ptr<Aestra::MissingAssetsDialog> m_missingAssetsDialog;
    std::shared_ptr<Aestra::ProjectBrowserDialog> m_projectBrowserDialog;
    std::vector<std::shared_ptr<Aestra::ModalSheet>> m_sheets; ///< every sheet, oldest first; see visibleSheet()
    std::shared_ptr<UnifiedHUD> m_unifiedHUD;
    std::shared_ptr<TextDiagnosticOverlay> m_textDiagnostics;
    std::shared_ptr<class ExportDialog> m_exportDialog;

    std::unique_ptr<AestraUI::NUIAdaptiveFPS> m_adaptiveFPS;
    AestraUI::NUIThemeManager::ThemeSubscriptionId m_themeSubscriptionId{0};

    // Menus
    std::shared_ptr<AestraUI::NUIMenuBar> m_menuBar;
    std::shared_ptr<AestraUI::NUIContextMenu> m_activeMenu;
    /// A closed menu kept alive until the next frame: it may still be inside its own hide()
    /// or in the middle of a click being dispatched through the root's children.
    std::shared_ptr<AestraUI::NUIContextMenu> m_retiredMenu;
    void retireMenu(std::shared_ptr<AestraUI::NUIContextMenu> menu);
    float m_activeMenuXOffset{-1.0f};
    /// The title-bar menu this press just closed (its x offset), or -1. The press lands outside the open menu, so it
    /// closes it; the release then reaches the menu bar, which would reopen it. This lets that release finish the toggle.
    float m_menuClosedByPressXOffset{-1.0f};

    // Cursor
    bool m_useCustomCursor{true};
    bool m_windowFocused{true};
    /** @brief Centre cursor-state resolution: every frame the cursor resolves to
     *  exactly one known state, and a hidden native pointer without a drawn
     *  custom cursor (the invisible-cursor failure) self-heals. */
    void resolveCursorState();
    /** Combines the pointer position's panel cursor with the widgets' and drag-and-drop's claims,
     *  per frame, after the widgets have handled the latest move (see the mouse-move handler). */
    void resolveActiveCursorStyle();
    AestraUI::NUICursorStyle m_panelCursorStyle{AestraUI::NUICursorStyle::Arrow}; // set per mouse move
    AestraUI::NUICursorStyle m_activeCursorStyle{AestraUI::NUICursorStyle::Arrow}; // the drawn glyph
    bool m_cachedNativeCursorHidden{false};
    AestraUI::NUICursorStyle m_lastResolvedCursorStyle{AestraUI::NUICursorStyle::Arrow}; // for the resize-style trace

    // Input State
    std::function<void(TransportAction)> m_transportCallback;
    std::function<void()> m_saveCallback;
    // SVG overlay cursor position cache. Updated by AWM mouse move callback.
    // Post-warp divergence from SDL getCursorPosition() is intentional —
    // renderCustomCursor now polls the authoritative platform position
    // (getCursorPosition) rather than this cache. This cache is kept for
    // legacy delta computations and fallback if the platform query fails.
    int m_lastMouseX{0};
    int m_lastMouseY{0};
    AestraUI::NUIModifiers m_keyModifiers{AestraUI::NUIModifiers::None};
    Aestra::HeldKeys m_heldKeys; ///< keys down now, so a sheet can tell a held key's repeats from fresh presses

    // Frame state
    std::chrono::time_point<std::chrono::high_resolution_clock> m_frameStart;
    double m_deltaTime{0.0};
    int m_displayRate = 0; ///< the screen's refresh rate last told to m_adaptiveFPS
};
