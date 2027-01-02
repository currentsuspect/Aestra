// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraWindowManager.h"
#include "ExternalFileDrop.h"
#include "CharacterRoute.h"
#include "CursorOwnership.h"
#include "../AestraUI/Base/NUITextInput.h"
#include "KeyRouting.h"
#include "AestraRootComponent.h"
#include "AestraContent.h"
#include "UnifiedHUD.h"
#include "SettingsDialog.h"
#include "ConfirmationDialog.h"
#include "../Settings/AboutPanel.h"
#include "../Components/ProjectLoadingOverlay.h"
#include "RecoveryDialog.h"
#include "../Settings/MissingAssetsDialog.h"
#include "../Settings/ProjectBrowserDialog.h"
#include "../Settings/ExportDialog.h"
#include "ViewTypes.h"
#include "TrackManagerUI.h"
#include "FileBrowser.h"
#include "TransportBar.h"
#include "Preferences.h"

#include "../AestraUI/Graphics/OpenGL/NUIRendererGL.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUICursorInk.h"
#include "../AestraUI/Core/NUIPerfProbe.h"
#include "../AestraCore/include/AestraLog.h"
#include "../../AestraPlat/include/WindowMaximizePolicy.h"

#include <optional>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace Aestra;
using namespace AestraUI;

namespace {
    /**
     * @brief Convert Aestra::KeyCode to AestraUI::NUIKeyCode
     */
    AestraUI::NUIKeyCode convertToNUIKeyCode(int key) {
        using KC = Aestra::KeyCode;
        using NUIKC = AestraUI::NUIKeyCode;

        if (key == static_cast<int>(KC::Space)) return NUIKC::Space;
        if (key == static_cast<int>(KC::Enter)) return NUIKC::Enter;
        if (key == static_cast<int>(KC::Escape)) return NUIKC::Escape;
        if (key == static_cast<int>(KC::Tab)) return NUIKC::Tab;
        if (key == static_cast<int>(KC::Backspace)) return NUIKC::Backspace;
        if (key == static_cast<int>(KC::Delete)) return NUIKC::Delete;
        if (key == static_cast<int>(KC::Insert)) return NUIKC::Insert;
        if (key == static_cast<int>(KC::CapsLock)) return NUIKC::CapsLock;
        if (key == static_cast<int>(KC::Home)) return NUIKC::Home;
        if (key == static_cast<int>(KC::End)) return NUIKC::End;
        if (key == static_cast<int>(KC::PageUp)) return NUIKC::PageUp;
        if (key == static_cast<int>(KC::PageDown)) return NUIKC::PageDown;

        // Arrow keys
        if (key == static_cast<int>(KC::Left)) return NUIKC::Left;
        if (key == static_cast<int>(KC::Right)) return NUIKC::Right;
        if (key == static_cast<int>(KC::Up)) return NUIKC::Up;
        if (key == static_cast<int>(KC::Down)) return NUIKC::Down;

        // Letters A-Z
        if (key >= static_cast<int>(KC::A) && key <= static_cast<int>(KC::Z)) {
            int offset = key - static_cast<int>(KC::A);
            return static_cast<NUIKC>(static_cast<int>(NUIKC::A) + offset);
        }

        // Numbers 0-9
        if (key >= static_cast<int>(KC::Num0) && key <= static_cast<int>(KC::Num9)) {
            int offset = key - static_cast<int>(KC::Num0);
            return static_cast<NUIKC>(static_cast<int>(NUIKC::Num0) + offset);
        }

        // Function keys F1-F12
        if (key >= static_cast<int>(KC::F1) && key <= static_cast<int>(KC::F12)) {
            int offset = key - static_cast<int>(KC::F1);
            return static_cast<NUIKC>(static_cast<int>(NUIKC::F1) + offset);
        }

        return NUIKC::Unknown;
    }
}

AestraWindowManager::AestraWindowManager() {
    // Configure adaptive FPS system
    AestraUI::NUIAdaptiveFPS::Config fpsConfig;
    fpsConfig.fps30 = 30.0;
    fpsConfig.fps60 = 60.0;
    fpsConfig.idleTimeout = 2.0;                // 2 seconds idle before lowering FPS
    fpsConfig.performanceThreshold = 0.033;     // only a frame that is already at 30 stops aiming for 60
    fpsConfig.performanceSampleCount = 10;      // Average over 10 frames
    fpsConfig.transitionSpeed = 0.05;           // Smooth transition
    fpsConfig.enableLogging = false;            // Disable by default (can be toggled)

    m_adaptiveFPS = std::make_unique<AestraUI::NUIAdaptiveFPS>(fpsConfig);
}

AestraWindowManager::~AestraWindowManager() {
    shutdown();
}

bool AestraWindowManager::initialize(const WindowConfig& config) {
    // Create window using NUIPlatformBridge
    m_window = std::make_unique<NUIPlatformBridge>();

    WindowDesc desc;
    desc.title = config.title;
    desc.width = config.width;
    desc.height = config.height;
    desc.resizable = true;
    desc.decorated = false;  // Borderless for custom title bar
    // Honour the persisted maximized state instead of forcing it (#655). This
    // was hard-coded true, so every window was born maximized and a stored
    // "not maximized" could never take effect.
    desc.startMaximized = config.startMaximized;

    if (!m_window->create(desc)) {
        Log::error("Failed to create window");
        m_startProblem = "The window could not open. Aestra draws with OpenGL 3.3.";
        return false;
    }

    Log::info("Window created");

    // Create OpenGL context
    if (!m_window->createGLContext()) {
        Log::error("Failed to create OpenGL context");
        m_startProblem = "Aestra draws with OpenGL 3.3, and the graphics driver did not start it.";
        return false;
    }

    if (!m_window->makeContextCurrent()) {
        Log::error("Failed to make OpenGL context current");
        m_startProblem = "Aestra draws with OpenGL 3.3, and the graphics driver did not start it.";
        return false;
    }

    Log::info("OpenGL context created");

    // Initialize UI renderer (this will initialize GLAD internally)
    std::unique_ptr<NUIRendererGL> glRenderer;
    try {
        glRenderer = std::make_unique<NUIRendererGL>();

        // CRITICAL: Get the ACTUAL client size after window creation
        int actualWidth = 0, actualHeight = 0;
        m_window->getSize(actualWidth, actualHeight);
        Log::info("Renderer init with actual client size: " + std::to_string(actualWidth) + "x" + std::to_string(actualHeight));

        if (!glRenderer->initialize(actualWidth, actualHeight)) {
            Log::error("Failed to initialize UI renderer");
            m_startProblem = "Aestra draws with OpenGL 3.3. This computer offers: " + NUIRendererGL::currentDevice() + ".";
            return false;
        }
        Log::info("[Computer] Graphics: " + glRenderer->deviceDescription()); // early: a start that fails later still says it

        // The GL widget cache is enabled on every platform. The Linux
        // divergence that used to sit here was V8-C2, and its blocker was
        // V8-C1's measurement: on this machine, with playback running, the
        // cache cost more than it saved (13.59 vs 10.07 ms/frame).
        //
        // That number no longer reproduces. Re-measured 2026-10-22 on the
        // TARGET CPU (this box is the i5-3337U), the 12-track fixture, two
        // runs each, alternating, same box:
        //
        //   interaction   cache off: 7.14 / 7.36 ms per frame
        //                cache on:  4.36 / 4.32 ms per frame   (-40 %)
        //   playback      cache off: 8.46 / 7.68 ms per frame
        //                cache on:  5.50 / 4.81 ms per frame   (-36 %)
        //   FileBrowser   1.20 / 1.32 ms  ->  0.09 / 0.09 ms    (-93 %)
        //   process CPU   35.2 / 33.6 %   ->  28.2 / 21.8 %
        //
        // The two measurements disagree, and the reason is the cache's value
        // depends on whether the static pass is ACTUALLY static: a cache that
        // never hits is pure overhead (a re-render plus a draw call outside
        // the batcher), and a cache that hits replaces the whole static pass
        // with one blit. In this build it hits, in both workloads — verified
        // by instrumenting `cache->valid` on every frame.
        //
        // The render is unchanged to the eye: a screenshot A/B of the same
        // window state is 99.04 % bit-identical, and the remainder is
        // sub-pixel antialiasing on text and edges, because the cached region
        // is snapped to whole pixels while a direct draw rasterises at the
        // component's fractional position. That is the behaviour Windows and
        // macOS have always shipped; the Linux default was the outlier.
        //
        // The "optimization-sensitive failure that can leave the window
        // blank" that the original comment described was never reproduced when
        // checked (V8-C1): every FBO completes cleanly, glGetError() is
        // silent through the full render/blit cycle, and a pixel read back
        // immediately after each on-screen blit matches the screenshot.
        glRenderer->setCachingEnabled(true);

        // Transfer ownership to member
        m_renderer = std::move(glRenderer);

        Log::info("UI renderer initialized");
    }
    catch (const std::exception& e) {
        Log::error("Exception during renderer initialization: " + std::string(e.what()));
        return false;
    }

    // Initialize the persisted theme before constructing theme-aware widgets.
    auto& themeManager = NUIThemeManager::getInstance();
    auto& preferences = Preferences::instance();
    if (!themeManager.setActiveTheme(preferences.theme)) {
        preferences.theme = "monolith-dark";
        themeManager.setActiveTheme(preferences.theme);
        Log::warning("Unknown saved theme; using Monolith dark");
    }
    // Design previews (tools/ui/theme_preview.sh): AESTRA_THEME_OVERRIDES names a theme JSON ({"colors": {...}}) laid on
    // top of the saved theme, so a colour idea is seen in the real renderer without a rebuild. Unset in normal use.
    if (const char* overrides = std::getenv("AESTRA_THEME_OVERRIDES"); overrides && *overrides) {
        if (themeManager.loadThemeFromFile("preview-overrides", overrides, preferences.theme))
            themeManager.setActiveTheme("preview-overrides");
        else
            Log::warning(std::string("AESTRA_THEME_OVERRIDES: could not load ") + overrides);
    }
    themeManager.setTrackHeaderWidth(preferences.trackHeaderWidth);
    // Settings > Look > Surface; AESTRA_SKIN=tactile, flat or classic wins over it for one run (photographs, comparisons).
    const char* skin = std::getenv("AESTRA_SKIN");
    themeManager.setSkin(AestraUI::Skin::fromName(skin && *skin ? std::string(skin) : preferences.skin));
    Log::info("Theme system initialized");

    // Create root component
    m_rootComponent = std::make_shared<AestraRootComponent>();
    m_rootComponent->setBounds(NUIRect(0, 0, desc.width, desc.height));
    m_window->setRootComponent(m_rootComponent.get()); // WIRED: Events flow to this root
    m_themeSubscriptionId = themeManager.subscribeToThemeChanges(
        [this](const NUIThemeProperties& theme) {
            if (m_rootComponent)
                m_rootComponent->onThemeChanged(theme);
            if (m_adaptiveFPS)
                m_adaptiveFPS->signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::Animation);
        });

    // Create custom window with title bar
    m_customWindow = std::make_shared<NUICustomWindow>();
    m_rootComponent->setCustomWindow(m_customWindow); // WIRED: Window is in the tree
    m_customWindow->setTitle(config.title);
    m_customWindow->setBounds(NUIRect(0, 0, desc.width, desc.height));

    // Wire up precise Hit Test callback logic
    m_window->setHitTestCallback([this](int x, int y) {
        auto titleBar = m_customWindow ? m_customWindow->getTitleBar() : nullptr;
        return titleBar ? titleBar->hitTestWindow(x, y) : Aestra::HitTestResult::Default;
    });

    // Connect window and renderer to bridge
    m_window->setRootComponent(m_rootComponent.get());
    m_window->setRenderer(m_renderer.get());
    m_customWindow->setWindowHandle(m_window.get());

    // Recovery, missing-assets, and confirmation dialogs are routed explicitly
    // below. Stop the bridge from subsequently forwarding the same
    // pointer/text event into the root tree; the release that closes a modal
    // must remain consumed too.
    m_window->setRootInputBlockedCallback([this]() { return visibleSheet() != nullptr || textlessModalVisible(); });

    m_window->setMouseWheelCallback([this](float) { // scrolling with the pointer still counts as hands on
        if (m_adaptiveFPS)
            m_adaptiveFPS->signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::Scroll);
    });
    m_window->setModalWheelCallback([this](float wheelDelta) {
        Aestra::ModalSheet* sheet = visibleSheet();
        if (!sheet)
            return;
        AestraUI::NUIMouseEvent event;
        event.type = AestraUI::NUIMouseEventType::Scroll;
        event.position = AestraUI::NUIPoint(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
        event.button = AestraUI::NUIMouseButton::None;
        event.wheelDelta = wheelDelta;
        AestraUI::NUIComponent::dispatchMouseEvent(sheet, event);
    });

    // Input Callbacks
    // CALLBACK ORDER CONTRACT: This AWM callback fires SECOND on every mouse move.
    // NUIPlatformBridge's internal handler fires FIRST (cache update, flag checks,
    // cursorCaptured setup). That handler is at line 84 of NUIPlatformBridge.cpp.
    // Do not move this registration before the bridge's — bridge state must be
    // current before AWM routing logic reads it.
    m_window->setMouseMoveCallback([this](int x, int y) {
        // Feed the FPS governor: without these signals it never leaves the
        // 30 FPS idle target (the signalActivity wiring only existed in the
        // unused app shell, since removed, so interaction never boosted to 60).
        if (m_adaptiveFPS)
            m_adaptiveFPS->signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::MouseMove);

        m_lastMouseX = x;
        m_lastMouseY = y;

        // The timeline's hover cursor claim is checked against this position:
        // the window sees every move, including ones a popup (clip context menu)
        // consumes before the timeline hears about them.
        if (m_content && m_content->getTrackManagerUI()) {
            m_content->getTrackManagerUI()->setWindowPointerPosition(static_cast<float>(x), static_cast<float>(y));
        }

        // A modal dialog covers the content: surfaces UNDER it do not get to pick the cursor.
        // Panel edges and the browser splitter used to resolve through the dialog, so the pointer
        // over Settings > Appearance showed the browser splitter's resize arrow (owner: "a global
        // issue where the cursor sometimes disappears or forgets to change state").
        // (The one-time hand-back to Arrow when a modal opens lives in resolveCursorState(), which
        // runs every frame: a modal opened from the keyboard produces no mouse move.)
        // Only the position-dependent part is resolved here. The widgets' own cursors are set while
        // THIS move is dispatched to them, below, so combining them here drew the previous move's
        // cursor: a single jump onto the play button drew the arrow, and a jump off it left the
        // hand behind, each until the next move. resolveActiveCursorStyle() combines per frame.
        const bool modalOpen = isModalDialogOpen();
        if (m_content && AestraUI::panelEdgesMayOwnCursor(modalOpen, AestraUI::NUIComponent::isAnyPopupOpen())) {
            m_panelCursorStyle = m_content->getPanelResizeCursorStyle(
                AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y))
            );
        } else {
            m_panelCursorStyle = AestraUI::NUICursorStyle::Arrow;
        }
        
        // A sheet (Open a project, the file picker) is modal - consume mouse move when visible. First: the file
        // picker opens over the missing-assets dialog when you relink.
        if (Aestra::ModalSheet* sheet = visibleSheet()) {
            AestraUI::NUIMouseEvent event;
            event.type = AestraUI::NUIMouseEventType::Move;
            event.position = AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y));
            event.button = AestraUI::NUIMouseButton::None;
            event.pressed = false;
            AestraUI::NUIComponent::dispatchMouseEvent(sheet, event);
            return;
        }

        // RecoveryDialog is modal - consume mouse move when visible
        if (m_recoveryDialog && m_recoveryDialog->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = AestraUI::NUIMouseEventType::Move;
            event.position = AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y));
            event.button = AestraUI::NUIMouseButton::None;
            event.pressed = false;
            AestraUI::NUIComponent::dispatchMouseEvent(m_recoveryDialog.get(), event);
            return;
        }

        // MissingAssetsDialog is modal - consume mouse move when visible
        if (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = AestraUI::NUIMouseEventType::Move;
            event.position = AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y));
            event.button = AestraUI::NUIMouseButton::None;
            event.pressed = false;
            AestraUI::NUIComponent::dispatchMouseEvent(m_missingAssetsDialog.get(), event);
            return;
        }

        // AboutPanel is modal - consume mouse move when visible
        if (m_aboutPanel && m_aboutPanel->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = AestraUI::NUIMouseEventType::Move;
            event.position = AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y));
            event.button = AestraUI::NUIMouseButton::None;
            event.pressed = false;
            AestraUI::NUIComponent::dispatchMouseEvent(m_aboutPanel.get(), event);
            return;
        }

        if (m_confirmationDialog && m_confirmationDialog->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = AestraUI::NUIMouseEventType::Move;
            event.position = AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y));
            event.button = AestraUI::NUIMouseButton::None;
            event.pressed = false;
            AestraUI::NUIComponent::dispatchMouseEvent(m_confirmationDialog.get(), event);
            return;
        }

        // Drag & Drop (convert to float for NUI)
        if (m_content) {
            AestraUI::NUIDragDropManager::getInstance().updateDrag(AestraUI::NUIPoint(static_cast<float>(x), static_cast<float>(y)));
        }
    });

    // Window enter/exit lifecycle. Leaving the window releases any component
    // cursor style and any drag capture that may have missed its release (e.g.
    // a drag released outside the window), so the next interaction never
    // inherits a stale resize/grab cursor or an invisible pointer. The
    // per-frame resolveCursorState() is the guaranteed backstop.
    m_window->setMouseEnterCallback([this]() {});
    m_window->setMouseLeaveCallback([this]() {
        if (!m_window) {
            return;
        }
        if (m_content) m_content->notePointerLeftWindow();  // a held toast must not freeze when the pointer leaves
        if (m_window->isCursorCaptured()) {
            m_window->cancelCursorCapture();
        }
        m_window->setCursorStyle(AestraUI::NUICursorStyle::Arrow);
    });

    m_window->setMouseButtonCallback([this](int button, bool pressed) { // Fixed signature
        // A press anywhere but on the tempo closes its editor and keeps what was typed (the top bar's keys take no focus).
        if (auto* tempo = pressed ? tempoDisplay() : nullptr;
            tempo && !tempo->getBounds().contains({static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY)}))
            tempo->endBPMEdit(true);
        if (m_adaptiveFPS)
            m_adaptiveFPS->signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::MouseClick);
        // A sheet is modal - consume all mouse events when visible (first: the picker can sit over missing assets)
        if (Aestra::ModalSheet* sheet = visibleSheet()) {
            AestraUI::NUIMouseEvent event;
            event.type = pressed ? AestraUI::NUIMouseEventType::Down : AestraUI::NUIMouseEventType::Up;
            event.position = AestraUI::NUIPoint(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
            event.button = (button == 0)   ? AestraUI::NUIMouseButton::Left
                           : (button == 1) ? AestraUI::NUIMouseButton::Right
                                           : AestraUI::NUIMouseButton::Middle;
            event.pressed = pressed;
            event.released = !pressed;
            AestraUI::NUIComponent::dispatchMouseEvent(sheet, event);
            return; // Block all other mouse handling while a sheet is shown
        }

        // RecoveryDialog is modal - consume all mouse events when visible
        if (m_recoveryDialog && m_recoveryDialog->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = pressed ? AestraUI::NUIMouseEventType::Down : AestraUI::NUIMouseEventType::Up;
            event.position = AestraUI::NUIPoint(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
            event.button = (button == 0)   ? AestraUI::NUIMouseButton::Left
                           : (button == 1) ? AestraUI::NUIMouseButton::Right
                                           : AestraUI::NUIMouseButton::Middle;
            event.pressed = pressed;
            event.released = !pressed;
            AestraUI::NUIComponent::dispatchMouseEvent(m_recoveryDialog.get(), event);
            return; // Block all other mouse handling while recovery dialog is shown
        }

        // MissingAssetsDialog is modal - consume all mouse events when visible
        if (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = pressed ? AestraUI::NUIMouseEventType::Down : AestraUI::NUIMouseEventType::Up;
            event.position = AestraUI::NUIPoint(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
            event.button = (button == 0)   ? AestraUI::NUIMouseButton::Left
                           : (button == 1) ? AestraUI::NUIMouseButton::Right
                                           : AestraUI::NUIMouseButton::Middle;
            event.pressed = pressed;
            event.released = !pressed;
            AestraUI::NUIComponent::dispatchMouseEvent(m_missingAssetsDialog.get(), event);
            return; // Block all other mouse handling while missing-assets dialog is shown
        }

        // AboutPanel is modal - consume all mouse events when visible
        if (m_aboutPanel && m_aboutPanel->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = pressed ? AestraUI::NUIMouseEventType::Down : AestraUI::NUIMouseEventType::Up;
            event.position = AestraUI::NUIPoint(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
            event.button = (button == 0)   ? AestraUI::NUIMouseButton::Left
                           : (button == 1) ? AestraUI::NUIMouseButton::Right
                                           : AestraUI::NUIMouseButton::Middle;
            event.pressed = pressed;
            event.released = !pressed;
            AestraUI::NUIComponent::dispatchMouseEvent(m_aboutPanel.get(), event);
            return;
        }

        if (m_confirmationDialog && m_confirmationDialog->isDialogVisible()) {
            AestraUI::NUIMouseEvent event;
            event.type = pressed ? AestraUI::NUIMouseEventType::Down : AestraUI::NUIMouseEventType::Up;
            event.position = AestraUI::NUIPoint(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
            event.button = (button == 0)   ? AestraUI::NUIMouseButton::Left
                           : (button == 1) ? AestraUI::NUIMouseButton::Right
                                           : AestraUI::NUIMouseButton::Middle;
            event.pressed = pressed;
            event.released = !pressed;
            AestraUI::NUIComponent::dispatchMouseEvent(m_confirmationDialog.get(), event);
            return;
        }

        if (!pressed) { // Release
            if (m_content) {
                AestraUI::NUIDragDropManager::getInstance().endDrag(AestraUI::NUIPoint((float)m_lastMouseX, (float)m_lastMouseY)); // Fixed arg
                // The window hears every release; the timeline does not (one over the transport bar never
                // reaches it), so a gesture it started must be told the button came up.
                if ((button == 0 || button == 1) && m_content->getTrackManagerUI()) {
                    m_content->getTrackManagerUI()->onWindowMouseReleased(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY),
                        button == 0 ? AestraUI::NUIMouseButton::Left : AestraUI::NUIMouseButton::Right);
                }
            }
        }
        if (pressed && button == 0) { // Left click
            m_menuClosedByPressXOffset = -1.0f; // only this press's own release may use it
            // Only hide the menu if clicking OUTSIDE of it
            if (m_activeMenu && m_activeMenu->isVisible()) {
                AestraUI::NUIPoint clickPos(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
                // The menu or a submenu open under it: a submenu lies outside its parent's rect.
                if (!m_activeMenu->containsPointInMenuTree(clickPos)) {
                    m_menuClosedByPressXOffset = m_activeMenuXOffset; // a press on its own title (File again): closed
                    hideActiveMenu();
                }
                // If clicking inside the menu, let the event propagate to the menu component
            }
        }
    });

    m_window->setKeyCallback([this](int key, bool pressed) {
        // The platforms send a held key as press after press with no release between: tell those repeats apart.
        bool repeat = false;
        if (pressed)
            repeat = m_heldKeys.press(key);
        else
            m_heldKeys.release(key);
        if (m_adaptiveFPS)
            m_adaptiveFPS->signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::KeyPress);
        // Track Modifiers
        using NM = AestraUI::NUIModifiers;
        int currentMods = static_cast<int>(m_keyModifiers);
        
        // Use Aestra::KeyCode matching Platform constants
        
        // Use Aestra::KeyCode matching Platform constants
        if (key == static_cast<int>(Aestra::KeyCode::Shift)) { // 16
            if (pressed)
                currentMods |= static_cast<int>(NM::Shift);
            else
                currentMods &= ~static_cast<int>(NM::Shift);
        }
        if (key == static_cast<int>(Aestra::KeyCode::Control)) { // 17
            if (pressed)
                currentMods |= static_cast<int>(NM::Ctrl);
            else
                currentMods &= ~static_cast<int>(NM::Ctrl);
        }
        if (key == static_cast<int>(Aestra::KeyCode::Alt)) { // 18
            if (pressed)
                currentMods |= static_cast<int>(NM::Alt);
            else
                currentMods &= ~static_cast<int>(NM::Alt);
        }
        
        m_keyModifiers = static_cast<NM>(currentMods);
        if (pressed && m_inputHold && m_inputHold()) return; // a bounce holds input; releases still reach latches

        // A sheet is modal - block presses; releases still reach existing content
        // (notes started before opening must not stay latched). Press events go only to the sheet.
        if (Aestra::ModalSheet* sheet = visibleSheet()) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = convertToNUIKeyCode(key);
            event.pressed = pressed;
            event.released = !pressed;
            event.repeat = repeat;
            event.modifiers = m_keyModifiers;
            if (pressed) {
                m_heldKeys.claimForSheet(key);
                sheet->onKeyEvent(event);
            } else if (m_content) {
                m_content->onKeyEvent(event);
            }
            return; // Block all other key handling while a sheet is shown
        }
        // A key still held from a sheet that has closed (Escape on the picker) acts on nothing under it.
        if (pressed && m_heldKeys.repeatOfSheetKey(key, repeat)) return;

        // RecoveryDialog is modal - consume all key events when visible
        if (m_recoveryDialog && m_recoveryDialog->isDialogVisible()) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = convertToNUIKeyCode(key);
            event.pressed = pressed;
            m_recoveryDialog->onKeyEvent(event);
            return; // Block all other key handling while recovery dialog is shown
        }

        // MissingAssetsDialog is modal - consume all key events when visible
        if (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible()) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = convertToNUIKeyCode(key);
            event.pressed = pressed;
            m_missingAssetsDialog->onKeyEvent(event);
            return; // Block all other key handling while missing-assets dialog is shown
        }

        // AboutPanel is modal - consume key presses when visible; key releases
        // still reach the app so a musical-typing note held while opening
        // cannot stick.
        if (m_aboutPanel && m_aboutPanel->isDialogVisible()) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = convertToNUIKeyCode(key);
            event.pressed = pressed;
            event.released = !pressed;
            event.modifiers = m_keyModifiers;
            m_aboutPanel->onKeyEvent(event);
            if (pressed) return;
        }

        if (m_confirmationDialog && m_confirmationDialog->isDialogVisible()) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = convertToNUIKeyCode(key);
            event.pressed = pressed;
            event.released = !pressed;
            event.modifiers = m_keyModifiers;
            m_confirmationDialog->onKeyEvent(event);
            return;
        }

        // Escape closes the tempo's editor first, whoever has the keyboard.
        if (pressed && convertToNUIKeyCode(key) == AestraUI::NUIKeyCode::Escape) {
            if (auto* tempo = tempoDisplay(); tempo && tempo->endBPMEdit(false)) return;
        }

        // Ctrl+S saves. Placed after every modal block: a dialog cannot be saved behind,
        // and a focused text field cannot swallow it. Ctrl+Shift+S stays free for Save As.
        const bool ctrl = (m_keyModifiers & AestraUI::NUIModifiers::Ctrl);
        const bool shift = (m_keyModifiers & AestraUI::NUIModifiers::Shift);
        const bool alt = (m_keyModifiers & AestraUI::NUIModifiers::Alt);
        const bool isS = convertToNUIKeyCode(key) == AestraUI::NUIKeyCode::S;
        if (Aestra::KeyRouting::isSaveChord(pressed, ctrl, shift, alt, isS) && m_saveCallback) {
            m_saveCallback();
            return;
        }

        // Dispatch to Content / Focused widgets for both press and release so
        // key latches and controls can observe the full key lifecycle.
        if (m_content) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = convertToNUIKeyCode(key);
            event.pressed = pressed;
            event.released = !pressed;
            event.repeat = repeat;
            event.modifiers = m_keyModifiers;

            // Global-first bucket mirrors AestraRootComponent: releases (note
            // latches), Space, and Ctrl-chords (app shortcuts like Ctrl+Z must
            // not be swallowed by a focused widget). Content only claims the
            // undo/redo/history chords, so clipboard combos still reach
            // focused text inputs.
            // Space types a space while a text field has focus (renaming a track or a strip, a search box);
            // anywhere else it is play/stop.
            const bool typingInField =
                dynamic_cast<AestraUI::NUITextInput*>(AestraUI::NUIComponent::getFocusedComponent()) != nullptr;
            const bool arsenalSelectionKey = event.keyCode == AestraUI::NUIKeyCode::Escape ||
                event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace ||
                event.keyCode == AestraUI::NUIKeyCode::F2;
            // A field being typed in hears Space, Escape, Delete and Backspace before the app (KeyRouting.h).
            if (Aestra::KeyRouting::appKeyGoesFirst(
                    event.released, (event.modifiers & AestraUI::NUIModifiers::Ctrl),
                    event.keyCode == AestraUI::NUIKeyCode::Space, arsenalSelectionKey, typingInField)) {
                if (m_content->onKeyEvent(event))
                    return;
            }

            if (auto* focused = AestraUI::NUIComponent::getFocusedComponent()) {
                if (focused->onKeyEvent(event)) {
                    return;
                }
            }

            if (m_content->onKeyEvent(event))
                return;
        }

        if (pressed) { // Press-only globals

            // F12: HUD
            // F12: HUD
            if (key == static_cast<int>(Aestra::KeyCode::F12)) { // 123
                if (m_unifiedHUD)
                    m_unifiedHUD->setVisible(!m_unifiedHUD->isVisible());
            }
            // Esc
            if (key == static_cast<int>(Aestra::KeyCode::Escape)) { // 27
                if (m_unifiedHUD && m_unifiedHUD->isVisible())
                    m_unifiedHUD->setVisible(false);
                this->hideActiveMenu();
                if (m_content) m_content->clearMixerSelection(); // nothing else wanted it
            }

            // Shortcuts (Undo/Redo) — fallback only: AestraContent consumes these
            // chords (and refreshes) when the history actually changed.
            bool ctrl = (currentMods & static_cast<int>(NM::Ctrl));
            if (ctrl) {
                if (key == static_cast<int>(Aestra::KeyCode::Z) && !(currentMods & static_cast<int>(NM::Shift)) && m_content && m_content->getTrackManager()) { // Z
                    if (m_content->getTrackManager()->getCommandHistory().undo())
                        m_content->refreshAfterHistoryChange();
                }
                if (key == static_cast<int>(Aestra::KeyCode::Y) && m_content && m_content->getTrackManager()) { // Y
                    if (m_content->getTrackManager()->getCommandHistory().redo())
                        m_content->refreshAfterHistoryChange();
                }
            }
        }
    });

    m_window->setCharCallback([this](unsigned int codepoint) {
        // An explicit character route keeps a sheet's fields usable while root-component input is blocked.
        Aestra::ModalSheet* sheet = visibleSheet();
        const auto to = Aestra::CharacterRoute::route(codepoint, sheet != nullptr, textlessModalVisible(),
                                                      m_inputHold && m_inputHold());
        if (to == Aestra::CharacterRoute::To::Sheet) {
            sheet->onCharacter(codepoint, m_keyModifiers);
            return; // nothing reaches components underneath this modal
        }
        if (to != Aestra::CharacterRoute::To::Focused)
            return;
        if (auto* focused = AestraUI::NUIComponent::getFocusedComponent()) {
            AestraUI::NUIKeyEvent event;
            event.keyCode = AestraUI::NUIKeyCode::Unknown;
            event.character = static_cast<char>(codepoint);
            event.pressed = true;
            event.modifiers = m_keyModifiers;
            focused->onKeyEvent(event);
        }
    });

    m_window->setFileDropCallback([this](const std::vector<std::string>& paths, int x, int y) {
        if (!m_content || (m_recoveryDialog && m_recoveryDialog->isDialogVisible())) return;
        const auto note = Aestra::ExternalFileDrop::land(paths, {static_cast<float>(x), static_cast<float>(y)}, m_content->getTrackManagerUI().get());
        if (!note.empty()) m_content->showToast(note);
    });

    m_window->setFocusCallback([this](bool focused) {
         m_windowFocused = focused;
         Log::info(std::string("[Cursor] window focus ") + (focused ? "gained" : "lost")); // read with the native flips
         if (!focused)
             m_heldKeys.clear(); // releases made while away never arrive
         if (!focused && m_content) {
             m_content->releaseMusicalTypingNotes();
         }
         if (m_useCustomCursor && m_window) {
             m_window->setCursorVisible(!focused || m_window->drawsCursorPictures()); // hidden where Aestra draws it
         }
    });

    return true;
}

void AestraWindowManager::shutdown() {
    if (m_themeSubscriptionId != 0) {
        NUIThemeManager::getInstance().unsubscribeFromThemeChanges(m_themeSubscriptionId);
        m_themeSubscriptionId = 0;
    }
    releaseViews(); // the views use the window as they go
    if (m_window) {
        m_window->destroy();
    }
    m_renderer.reset();
    m_window.reset();
}

void AestraWindowManager::releaseViews() {
    m_content.reset();
    m_rootComponent.reset();
    m_customWindow.reset();
    m_settingsDialog.reset();
    m_confirmationDialog.reset();
    m_recoveryDialog.reset();
    m_missingAssetsDialog.reset();
    m_projectBrowserDialog.reset();
    m_sheets.clear();
    m_unifiedHUD.reset();
}

bool AestraWindowManager::processEvents() {
    return m_window && m_window->processEvents();
}

void AestraWindowManager::setTransportCallback(std::function<void(TransportAction)> cb) {
    m_transportCallback = std::move(cb);
    if (m_rootComponent) {
        m_rootComponent->setTransportCallback([this](TransportAction action) {
            if (m_transportCallback) {
                m_transportCallback(action);
            }
        });
    }
}

void AestraWindowManager::setSaveCallback(std::function<void()> cb) {
    m_saveCallback = std::move(cb);
    if (m_rootComponent) {
        m_rootComponent->setSaveCallback([this]() {
            if (m_saveCallback) m_saveCallback();
        });
    }
}

void AestraWindowManager::setContent(std::shared_ptr<AestraContent> content) {
    m_content = content;
    if (m_rootComponent) {
        m_rootComponent->setContent(m_content.get());
        if (m_transportCallback) {
            m_rootComponent->setTransportCallback([this](TransportAction action) {
                m_transportCallback(action);
            });
        }
        if (m_saveCallback) {
            m_rootComponent->setSaveCallback([this]() {
                if (m_saveCallback) m_saveCallback();
            });
        }
    }
    if (m_customWindow) {
        m_customWindow->setContent(m_content.get());
    }

    // Pass platform window to TrackManagerUI
    if (m_content && m_content->getTrackManagerUI() && m_window) {
        m_content->getTrackManagerUI()->setPlatformWindow(m_window.get());
    }

    // Pass platform bridge to content (for plugin editors)
    if (m_content && m_window) {
        m_content->setPlatformBridge(m_window.get());
    }

    if (m_window) {
        m_window->setMousePositionFilter([this](int& x, int& y) {
            if (!m_content) return;
            auto trackUI = m_content->getTrackManagerUI();
            if (!trackUI || !trackUI->isInstantClipDragActive()) return;

            AestraUI::NUIPoint pos(static_cast<float>(x), static_cast<float>(y));
            if (trackUI->clampInstantClipDragPosition(pos)) {
                x = static_cast<int>(std::lround(pos.x));
                y = static_cast<int>(std::lround(pos.y));
                if (m_window) {
                    m_window->setCursorPosition(x, y);
                }
            }
        });
    }

    if (m_content && m_content->getTrackManagerUI()) {
        m_content->getTrackManagerUI()->setOnCursorVisibilityChanged([this](bool visible) {
            if (m_window && !m_useCustomCursor) {
                m_window->setCursorVisible(visible);
            }
        });
    }

    // If View Toggle exists, add to title bar
    if (m_content && m_content->getViewToggle() && m_customWindow) {
        if (auto titleBar = m_customWindow->getTitleBar()) {
            titleBar->addChild(m_content->getViewToggle());
        }
    }
}

void AestraWindowManager::setSettingsDialog(std::shared_ptr<Aestra::SettingsDialog> dialog) {
    m_settingsDialog = dialog;
    if (m_rootComponent) {
        m_rootComponent->addChild(m_settingsDialog);
        m_rootComponent->setSettingsDialog(m_settingsDialog);
    }
}

void AestraWindowManager::setOnMembershipClicked(std::function<void()> callback) {
    // The "Signed out" / "Core" status cluster is a control, not a label. It used to be wired
    // inside setSettingsDialog(), but the Settings dialog is built LAZILY (first File -> Settings),
    // so until then the cluster had no handler at all and clicking it did nothing (SPEC 3 §2.2).
    // The app wires it at startup to the same open-settings path the menu uses.
    if (m_customWindow && m_customWindow->getTitleBar()) {
        m_customWindow->getTitleBar()->setOnMembershipClicked(std::move(callback));
    }
}

void AestraWindowManager::setConfirmationDialog(std::shared_ptr<Aestra::ConfirmationDialog> dialog) {
    m_confirmationDialog = dialog;
    m_confirmationDialogRaised = false;
    if (m_rootComponent && m_confirmationDialog) m_rootComponent->addChild(m_confirmationDialog);
}

void AestraWindowManager::setAboutPanel(std::shared_ptr<Aestra::AboutPanel> dialog) {
    m_aboutPanel = dialog;
    // Same manual render treatment as RecoveryDialog: drawn last so it sits
    // on top of everything while visible.
}

void AestraWindowManager::setRecoveryDialog(std::shared_ptr<Aestra::RecoveryDialog> dialog) {
    m_recoveryDialog = dialog;
    // Note: RecoveryDialog is NOT added as a child - it's rendered manually
    // at the end of the render loop to ensure it appears on top of all UI
}

void AestraWindowManager::setMissingAssetsDialog(std::shared_ptr<Aestra::MissingAssetsDialog> dialog) {
    m_missingAssetsDialog = dialog;
    // Same manual render treatment as RecoveryDialog: drawn last so it sits
    // on top of everything while visible.
}

void AestraWindowManager::setProjectBrowserDialog(std::shared_ptr<Aestra::ProjectBrowserDialog> dialog) {
    m_projectBrowserDialog = dialog;
    addSheet(std::move(dialog));
}

void AestraWindowManager::addSheet(std::shared_ptr<Aestra::ModalSheet> sheet) {
    // Same manual render treatment as MissingAssetsDialog: drawn last so it sits
    // on top of everything while visible. Bounds follow the window each frame.
    if (sheet) m_sheets.push_back(std::move(sheet));
}

bool AestraWindowManager::textlessModalVisible() const {
    return (m_recoveryDialog && m_recoveryDialog->isDialogVisible()) ||
           (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible()) ||
           (m_confirmationDialog && m_confirmationDialog->isDialogVisible()) ||
           (m_aboutPanel && m_aboutPanel->isDialogVisible());
}

Aestra::BPMDisplay* AestraWindowManager::tempoDisplay() const {
    auto* bar = m_content ? m_content->getTransportBar() : nullptr;
    auto* info = bar ? bar->getInfoContainer() : nullptr;
    return info ? info->getBPMDisplay() : nullptr;
}

Aestra::ModalSheet* AestraWindowManager::visibleSheet() const {
    // The newest sheet wins: the file picker opened from the missing-assets dialog sits over it.
    for (auto it = m_sheets.rbegin(); it != m_sheets.rend(); ++it)
        if (*it && (*it)->isDialogVisible()) return it->get();
    return nullptr;
}

void AestraWindowManager::setExportDialog(std::shared_ptr<ExportDialog> dialog) {
    m_exportDialog = std::move(dialog);
    if (m_rootComponent && m_exportDialog) {
        // Export is built lazily from a menu callback, after the root's initial
        // resize pass. Give it the current window coordinate space before it
        // computes its centered dialog rect; otherwise a default 0x0 bounds
        // places most of the panel off-screen at the top-left.
        m_exportDialog->setBounds(m_rootComponent->getBounds());
        m_rootComponent->addChild(m_exportDialog);
    }
}

bool AestraWindowManager::requiresContinuousRender() const {
    if (m_unifiedHUD && m_unifiedHUD->isVisible())
        return true; // profiler needs fresh samples
    if (m_activeMenu)
        return true;
    if (m_recoveryDialog && m_recoveryDialog->isDialogVisible())
        return true;
    if (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible())
        return true;
    if (visibleSheet())
        return true;
    if (m_confirmationDialog && m_confirmationDialog->isDialogVisible())
        return true;
    if (m_settingsDialog && m_settingsDialog->isVisible())
        return true;
    if (m_exportDialog && m_exportDialog->isVisible())
        return true;
    return false;
}

void AestraWindowManager::setUnifiedHUD(std::shared_ptr<UnifiedHUD> hud) {
    m_unifiedHUD = hud;
    if (m_rootComponent) m_rootComponent->setUnifiedHUD(m_unifiedHUD);
}

void AestraWindowManager::setTextDiagnostics(std::shared_ptr<TextDiagnosticOverlay> overlay) {
    m_textDiagnostics = overlay;
    if (m_rootComponent) m_rootComponent->setTextDiagnostics(m_textDiagnostics);
}

void AestraWindowManager::setMenuBar(std::shared_ptr<AestraUI::NUIMenuBar> menuBar) {
    m_menuBar = menuBar;
    if (m_customWindow) {
        if (auto titleBar = m_customWindow->getTitleBar()) {
            titleBar->addChild(m_menuBar);
        }
    }
}

void AestraWindowManager::showDropdownMenu(std::shared_ptr<AestraUI::NUIContextMenu> menu, float xOffset) {
    if (!menu || !m_rootComponent || !m_customWindow) return;

    // Toggle behavior: if clicking the same menu button, just close it
    if (m_activeMenu && m_activeMenu->isVisible() && m_activeMenuXOffset == xOffset) {
        hideActiveMenu();
        return;
    }
    // The same toggle when the press already closed it (a press outside the menu closes it before this release
    // reaches the bar): the second click on File closes File, it does not reopen it.
    if (m_menuClosedByPressXOffset >= 0.0f && m_menuClosedByPressXOffset == xOffset) {
        m_menuClosedByPressXOffset = -1.0f;
        return;
    }

    // Close any existing active menu first
    hideActiveMenu();

    // Add and show the new menu
    m_rootComponent->addChild(menu);
    menu->showAt(static_cast<int>(xOffset), 32);
    m_activeMenu = menu;
    m_activeMenuXOffset = xOffset;

    // Clear m_activeMenu when it hides. Retire, never destroy: this runs inside the
    // menu's own hide(), and dropping the last reference here freed the menu while
    // hide() was still using it (a crash after clicking outside the version picker).
    menu->setOnHide([this, menuPtr = menu.get()]() {
        if (m_activeMenu.get() == menuPtr) {
            retireMenu(std::move(m_activeMenu));
            m_activeMenuXOffset = -1.0f;
        }
    });
}

void AestraWindowManager::hideActiveMenu() {
    if (m_activeMenu && m_activeMenu->isVisible()) {
        auto menu = m_activeMenu; // keeps it alive through hide() and its callback
        menu->hide();
        retireMenu(std::move(menu));
        m_activeMenu = nullptr;
    }
}

void AestraWindowManager::retireMenu(std::shared_ptr<AestraUI::NUIContextMenu> menu) {
    if (!menu) return;
    if (m_retiredMenu && m_retiredMenu != menu && m_rootComponent) m_rootComponent->removeChild(m_retiredMenu);
    m_retiredMenu = std::move(menu); // removed from the root at the start of the next frame
}

bool AestraWindowManager::isMenuOpen() const {
    return m_activeMenu && m_activeMenu->isVisible();
}

void AestraWindowManager::setProjectStatus(const std::string& name, bool modified, const std::string& note) {
    if (m_customWindow && m_customWindow->getTitleBar()) {
        m_customWindow->getTitleBar()->setProjectStatus(name, modified, note);
    }
}

void AestraWindowManager::setVersionChip(const std::string& branch, const AestraUI::NUIColor& color, const std::string& version) {
    if (m_customWindow && m_customWindow->getTitleBar()) m_customWindow->getTitleBar()->setVersionChip(branch, color, version);
}

void AestraWindowManager::setOnVersionChip(std::function<void(float)> onClick) {
    if (m_customWindow && m_customWindow->getTitleBar()) m_customWindow->getTitleBar()->setOnVersionChip(std::move(onClick));
}

void AestraWindowManager::setWindowTitle(const std::string& title) {
    if (m_customWindow) m_customWindow->setTitle(title);
}

void AestraWindowManager::setExportProgress(float progress) {
    if (m_customWindow) {
        if (auto titleBar = m_customWindow->getTitleBar()) {
            titleBar->setExportProgress(progress);
        }
    }
}

void AestraWindowManager::setExporting(bool exporting) {
    if (m_customWindow) {
        if (auto titleBar = m_customWindow->getTitleBar()) {
            titleBar->setExporting(exporting);
        }
    }
}

void AestraWindowManager::setOnExportRequested(std::function<void()> cb) {
    if (m_customWindow) {
        if (auto titleBar = m_customWindow->getTitleBar()) {
            titleBar->setOnExportRequested(std::move(cb));
        }
    }
}

void AestraWindowManager::toggleFullScreen() {
    if (m_customWindow) m_customWindow->toggleFullScreen();
}

bool AestraWindowManager::isFullScreen() const {
    return m_customWindow && m_customWindow->isFullScreen();
}

double AestraWindowManager::swapBuffers() {
    const auto swapStart = std::chrono::steady_clock::now();
    if (m_window) {
        // Under the hands, show the picture when it is ready: waiting for the next refresh turns a 19 ms frame into 33.
        m_window->waitForRefresh(!(m_adaptiveFPS && m_adaptiveFPS->handsOn()));
        m_window->swapBuffers();
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - swapStart).count();
    if (AestraUI::PerfProbe::enabled())
        AestraUI::PerfProbe::recordPhase(AestraUI::PerfProbe::Phase::Swap, seconds * 1000.0);
    return seconds;
}

void AestraWindowManager::beginFrame() {
    static auto lastTime = std::chrono::high_resolution_clock::now();
    auto currentTime = std::chrono::high_resolution_clock::now();
    m_deltaTime = std::chrono::duration<double>(currentTime - lastTime).count();
    lastTime = currentTime;

    // Start FPS tracking
    if (m_adaptiveFPS) {
        if (const int rate = m_window ? m_window->refreshRate() : 0; rate != m_displayRate) {
            m_displayRate = rate;
            m_adaptiveFPS->setDisplayRate(rate);
            Log::info("Screen: " + std::to_string(rate) + " Hz");
        }
        m_frameStart = m_adaptiveFPS->beginFrame();
    }

    if (m_rootComponent) {
        m_rootComponent->onUpdate(m_deltaTime);
    }
}

double AestraWindowManager::endFrame() {
    if (m_adaptiveFPS) {
        return m_adaptiveFPS->endFrame(m_frameStart, m_deltaTime);
    }
    return 0.0;
}

void AestraWindowManager::render() {
    if (!m_renderer || !m_rootComponent) return;
    if (m_retiredMenu) { // safe here: no event or update is walking the root's children
        m_rootComponent->removeChild(m_retiredMenu);
        m_retiredMenu.reset();
    }

    resolveCursorState();

    auto& themeManager = NUIThemeManager::getInstance();
    // CRITICAL: Force alpha = 1.0 to prevent DWM "Sheet of Glass" transparency.
    // The custom title bar uses DwmExtendFrameIntoClientArea which makes alpha < 1 transparent.
    NUIColor bgColor = themeManager.getColor("background").withAlpha(1.0f);

    m_renderer->clear(bgColor);
    // Dark-on-light text lacks the bloom light-on-dark gets; thicken strokes
    // on light themes so labels keep the same perceived weight in both modes.
    {
        const auto& themeBg = themeManager.getCurrentTheme().backgroundPrimary;
        const float bgLuma = 0.2126f * themeBg.r + 0.7152f * themeBg.g + 0.0722f * themeBg.b;
        m_renderer->setTextContrast(bgLuma < 0.5f ? 1.0f : 0.88f);
    }
    m_renderer->beginFrame();
    if (m_confirmationDialog && m_confirmationDialog->isDialogVisible()) {
        m_confirmationDialog->setBounds(m_rootComponent->getBounds());
        if (!m_confirmationDialogRaised) {
            m_rootComponent->removeChild(m_confirmationDialog);
            m_rootComponent->addChild(m_confirmationDialog);
            m_confirmationDialogRaised = true;
        }
    } else {
        m_confirmationDialogRaised = false;
    }
    // While the confirmation is up, open popup lists stay painted underneath
    // it: the root overlay pass runs after the whole tree, confirmation
    // included. (Input needs no suspension: presses route to the dialog.)
    AestraUI::NUIComponent::setPopupOverlayPaintSuspended(m_confirmationDialog &&
                                                           m_confirmationDialog->isDialogVisible());
    // AESTRA_FRAME_STATS=2: widget tree / submit / swap per frame ([Phase]).
    const bool probe = AestraUI::PerfProbe::enabled();
    const auto treeStart = std::chrono::steady_clock::now();
    m_rootComponent->onRender(*m_renderer);
    m_dragChip.render(*m_renderer, m_rootComponent->getBounds());

    // Render RecoveryDialog on top of everything if visible
    // This ensures the modal dialog blocks interaction with main UI
    if (m_recoveryDialog && m_recoveryDialog->isDialogVisible()) {
        // Set bounds to full window size so dialog centers correctly
        if (m_rootComponent) {
            m_recoveryDialog->setBounds(m_rootComponent->getBounds());
        }
        m_recoveryDialog->onRender(*m_renderer);
    }

    // About panel renders on top of everything while visible.
    if (m_aboutPanel && m_aboutPanel->isDialogVisible()) {
        if (m_rootComponent) {
            m_aboutPanel->setBounds(m_rootComponent->getBounds());
        }
        m_aboutPanel->onRender(*m_renderer);
    }

    // Same treatment for the missing-assets dialog (T-7).
    if (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible()) {
        if (m_rootComponent) {
            m_missingAssetsDialog->setBounds(m_rootComponent->getBounds());
        }
        m_missingAssetsDialog->onRender(*m_renderer);
    }

    // Same treatment for the sheets: File > Open Project (#19, slice 1) and Aestra's file picker.
    for (const auto& sheet : m_sheets) {
        if (!sheet || !sheet->isDialogVisible()) continue;
        if (m_rootComponent) sheet->setBounds(m_rootComponent->getBounds());
        sheet->onRender(*m_renderer);
    }

    // A project opening: the dimmed screen and the animated mark cover everything, dialogs included.
    if (m_projectLoadingOverlay && m_projectLoadingOverlay->isDialogVisible()) {
        if (m_rootComponent) {
            m_projectLoadingOverlay->setBounds(m_rootComponent->getBounds());
        }
        m_projectLoadingOverlay->onRender(*m_renderer);
        if (m_rootComponent) {
            m_rootComponent->setDirty(true); // the mark animates: keep presenting frames until the load ends
        }
    }

    const Aestra::CursorPicture* picture = nullptr;
    if (m_useCustomCursor && m_windowFocused) {
        // Windows moves the pointer itself, given the picture: drawn here it could only move with a frame (beta report,
        // 28 Dec 2026).
        std::optional<AestraUI::NUICursorHandover> handover;
        if (m_window && m_window->drawsCursorPictures())
            handover.emplace([&picture](const Aestra::CursorPicture& chosen) { picture = &chosen; });
        // Ensure cursor is not clipped by previous UI elements
        m_renderer->clearClipRect();

        // An active drag-and-drop shows the closed hand; no tool cursor claims it.
        // A modal owns the cursor: the timeline's tool-cursor claim does not reach through it.
        bool trackManagerHasCustomCursor = false;
        if (m_content && m_content->getTrackManagerUI() && !AestraUI::NUIDragDropManager::getInstance().isDragging() &&
            !isModalDialogOpen()) {
            trackManagerHasCustomCursor = m_content->getTrackManagerUI()->isCustomCursorActive();
        }

        if (trackManagerHasCustomCursor) {
            m_content->getTrackManagerUI()->renderCursorOverlay(*m_renderer);
        } else {
            renderCustomCursor();
        }
    }
    if (m_window) m_window->setCursorPicture(picture);

    if (probe) { // the tree, the drag ghost, modal dialogs and the cursor: all UI drawing
        AestraUI::PerfProbe::recordPhase(AestraUI::PerfProbe::Phase::Tree,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - treeStart).count());
    }
    const auto submitStart = std::chrono::steady_clock::now();
    m_renderer->endFrame();
    if (probe) {
        AestraUI::PerfProbe::recordPhase(AestraUI::PerfProbe::Phase::Submit,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitStart).count());
    }
}

// ==============================
// Custom Software Cursor
// ==============================

void AestraWindowManager::resolveCursorState() {
    // A modal covers the content, and the content stops receiving moves while it is open, so
    // whatever it last set (resize, hand) would stick over the dialog. Hand the cursor back to
    // Arrow once, on open. This runs every frame, so a modal opened from the keyboard with the
    // pointer still is covered too, and it runs before the native-cursor early return.
    const bool modalOpen = isModalDialogOpen();
    const bool popupOpen = AestraUI::NUIComponent::isAnyPopupOpen();
    if (AestraUI::shouldHandCursorBack(modalOpen, m_modalWasOpen) ||
        AestraUI::shouldHandCursorBack(popupOpen, m_popupWasOpen)) {
        // The panel's style is recombined every frame (resolveActiveCursorStyle) and the content
        // gets no moves under a modal, so its last style would come straight back: clear it too.
        m_panelCursorStyle = AestraUI::NUICursorStyle::Arrow;
        m_activeCursorStyle = AestraUI::NUICursorStyle::Arrow;
        if (m_window) {
            m_window->setCursorStyle(AestraUI::NUICursorStyle::Arrow);
            // Native-cursor mode: the timeline hides the OS cursor while its tool cursor is active
            // (setOnCursorVisibilityChanged). Show it again, or the dialog has no pointer at all.
            // Custom-cursor mode manages native visibility below, in the hideNative sync.
            if (!m_useCustomCursor) {
                m_window->setCursorVisible(true);
            }
        }
    }
    m_modalWasOpen = modalOpen;
    m_popupWasOpen = popupOpen;

    if (!m_useCustomCursor || !m_window) {
        return;
    }

    // Self-heal a stranded Hidden style: a drag capture that lost its release
    // leaves the bridge style Hidden with no active capture — no custom cursor
    // draws and the native cursor stays hidden (= the invisible-pointer
    // failure). Reset to Arrow so every frame resolves to a known state.
    if (m_window->getCursorStyle() == AestraUI::NUICursorStyle::Hidden && !m_window->isCursorCaptured()) {
        m_window->setCursorStyle(AestraUI::NUICursorStyle::Arrow);
    }

    resolveActiveCursorStyle();

    const AestraUI::NUICursorStyle style = m_window->getCursorStyle();
    bool trackManagerHasCustomCursor = false;
    if (m_content && m_content->getTrackManagerUI() && !AestraUI::NUIDragDropManager::getInstance().isDragging() &&
        !modalOpen) {
        trackManagerHasCustomCursor = m_content->getTrackManagerUI()->isCustomCursorActive();
    }

    // Native cursor visibility must exactly track whether the pointer is being
    // drawn (custom overlay or the TrackManager tool cursor) or intentionally
    // hidden by an active drag capture. Any other state shows the native
    // cursor — the guaranteed fallback.
    // Where the system draws Aestra's pictures only a drag that hides the pointer hides it.
    const bool systemDraws = m_window->drawsCursorPictures();
    const bool hideNative = systemDraws ? m_window->isCursorCaptured() || style == AestraUI::NUICursorStyle::Hidden :
        m_window->isCursorCaptured() ||
        (m_windowFocused && (trackManagerHasCustomCursor || style != AestraUI::NUICursorStyle::Hidden));
    if (hideNative != m_cachedNativeCursorHidden) {
        m_cachedNativeCursorHidden = hideNative;
        m_window->setCursorVisible(!hideNative);
        // The owner sees the pointer vanish now and then and it does not reproduce on demand (5 Nov 2026): every
        // flip of the native cursor goes in the log with what decided it, so a live report can be read back.
        const auto pos = m_window->getCursorPosition();
        Log::info(std::string("[Cursor] native ") + (hideNative ? "hidden" : "shown") +
                  " captured=" + std::to_string(m_window->isCursorCaptured()) +
                  " focused=" + std::to_string(m_windowFocused) +
                  " timelineCursor=" + std::to_string(trackManagerHasCustomCursor) +
                  " style=" + std::to_string(static_cast<int>(style)) + " modal=" + std::to_string(modalOpen) +
                  " at=" + std::to_string(static_cast<int>(pos.x)) + "," + std::to_string(static_cast<int>(pos.y)));
    }
}

void AestraWindowManager::setInputHold(std::function<bool()> held) {
    m_inputHold = held;
    if (m_rootComponent) m_rootComponent->setInputHold(std::move(held));
}

bool AestraWindowManager::isModalDialogOpen() const {
    return (m_settingsDialog && m_settingsDialog->isVisible()) || (m_exportDialog && m_exportDialog->isVisible()) ||
           (m_confirmationDialog && m_confirmationDialog->isDialogVisible()) ||
           (m_aboutPanel && m_aboutPanel->isDialogVisible()) ||
           (m_recoveryDialog && m_recoveryDialog->isDialogVisible()) ||
           (m_missingAssetsDialog && m_missingAssetsDialog->isDialogVisible()) ||
           visibleSheet() != nullptr || (m_projectLoadingOverlay && m_projectLoadingOverlay->isDialogVisible());
}

void AestraWindowManager::resolveActiveCursorStyle() {
    m_activeCursorStyle = m_panelCursorStyle;

    // Per-component cursor overrides (e.g. the piano roll's smart cursor) take precedence.
    const auto bridgeStyle = m_window->getCursorStyle();
    if (bridgeStyle != AestraUI::NUICursorStyle::Arrow && bridgeStyle != AestraUI::NUICursorStyle::Hidden) {
        m_activeCursorStyle = bridgeStyle;
    }

    // A drag-and-drop in flight (a file from the browser, a sample onto a
    // lane) is something being carried: the closed hand, wherever the pointer
    // travels. The source only set the open hand on hover, and nothing else
    // owns the cursor between drag start and drop.
    const bool dragging = AestraUI::NUIDragDropManager::getInstance().isDragging();
    if (dragging) {
        m_activeCursorStyle = AestraUI::NUICursorStyle::Grabbing;
    }

    // A resize cursor that sticks while the pointer travels over something else only shows live, so every time the
    // drawn cursor enters or leaves a resize style the log says which source decided it: the position-based panel
    // resolver (re-run on every move) or a style a component left on the bridge (held until something resets it).
    const auto isResize = [](AestraUI::NUICursorStyle s) {
        return s == AestraUI::NUICursorStyle::ResizeNS || s == AestraUI::NUICursorStyle::ResizeEW ||
               s == AestraUI::NUICursorStyle::ResizeNWSE || s == AestraUI::NUICursorStyle::ResizeNESW;
    };
    if (m_activeCursorStyle != m_lastResolvedCursorStyle &&
        (isResize(m_activeCursorStyle) || isResize(m_lastResolvedCursorStyle))) {
        const auto pos = m_window->getCursorPosition();
        const char* source = dragging                                ? "drag-drop"
                             : (m_activeCursorStyle == m_panelCursorStyle) ? "panel-edge (per move)"
                                                                           : "bridge (held by a component)";
        Log::info(std::string("[Cursor] resize style ") + std::to_string(static_cast<int>(m_lastResolvedCursorStyle)) +
                  " -> " + std::to_string(static_cast<int>(m_activeCursorStyle)) + " decided by " + source +
                  " panel=" + std::to_string(static_cast<int>(m_panelCursorStyle)) +
                  " bridge=" + std::to_string(static_cast<int>(bridgeStyle)) +
                  " at=" + std::to_string(static_cast<int>(pos.x)) + "," + std::to_string(static_cast<int>(pos.y)));
    }
    m_lastResolvedCursorStyle = m_activeCursorStyle;
}

void AestraWindowManager::initializeCustomCursors() {
    Log::info("Custom cursors on");
    m_useCustomCursor = true;
    if (m_window) m_window->setCursorVisible(m_window->drawsCursorPictures());
}

void AestraWindowManager::renderCustomCursor() {
    if (!m_renderer) return;
    
    // Skip rendering custom cursor when hidden style is active
    if (m_window && m_window->getCursorStyle() == AestraUI::NUICursorStyle::Hidden) {
        return;
    }

    // The authoritative platform position rather than cached event coordinates: this prevents a stale draw after a
    // programmatic warp (e.g. slider drag-end).
    AestraUI::NUIPoint at(static_cast<float>(m_lastMouseX), static_cast<float>(m_lastMouseY));
    if (m_window) at = m_window->getCursorPosition();
    AestraUI::drawNuiCursor(*m_renderer, m_activeCursorStyle, at);
}

// updateCursorState removed — was dead code, never called.
// Cursor suppression during hidden-cursor drag is now owned by:
//   NUIPlatformBridge::setCursorStyle (sets s_cursorCaptureActive)
//   NUIComponent::setHovered / showRemoteTooltip (check the flag)
//   Individual component onMouseEvent overrides (check event.cursorCaptured)
// See NUIComponent.h for the global flag, NUITypes.h for the event field.

// =============================================================================
// Window State Capture/Restore for Persistence (Issue #120)
// =============================================================================

AestraWindowManager::WindowState AestraWindowManager::captureWindowState() const {
    WindowState state;
    if (m_window) {
        // Persist the RESTORE geometry, not the current rect (#655). While
        // maximized, getSize() returns the maximized rectangle; writing that into
        // width/height destroyed the size the user actually chose, and
        // applyWindowState never reads it back because it skips sizing entirely
        // when the maximized flag is set. Verified under a nested stacking WM:
        // a 500x360 window, maximized and closed, persisted as 640x480.
        state.maximized = m_window->isMaximized();
        if (!m_window->getRestoreBounds(state.x, state.y, state.width, state.height)) {
            m_window->getPosition(state.x, state.y);
            m_window->getSize(state.width, state.height);
        }
    }
    return state;
}

void AestraWindowManager::applyWindowState(const WindowState& state) {
    if (!m_window) return;

    // Restore geometry is applied ALWAYS, then the maximized state is layered on
    // top (#655). Previously the two were exclusive, so a window restored as
    // maximized had no restore geometry to un-maximize back to, and a window
    // restored as non-maximized could not escape the maximized state it was born
    // in (see startMaximized in initialize()).
    if (state.width >= 320 && state.height >= 240) { // smaller than 640 x 480 is what a small screen leaves us
        // All of it on the screen: a first run on a small laptop, or a size saved on a bigger one, went past the edges.
        const WindowPlacement::Rect saved{state.x, state.y, state.width, state.height};
        const auto place = WindowPlacement::inside(saved, m_window->usableScreenArea(saved));
        m_window->setSize(place.width, place.height);
        if (state.x > -1000 && state.y > -1000) {
            m_window->setPosition(place.x, place.y);
        }
    }

    if (state.maximized) {
        // A window born maximised (SDL_WINDOW_MAXIMIZED from initialize()) needs no second request.
        if (Aestra::WindowMaximize::shouldCallMaximize(state.maximized, m_window->isMaximized())) {
            m_window->maximize();
        }
    } else {
        // Explicitly leave the maximized state. The window is created with
        // SDL_WINDOW_MAXIMIZED (see initialize()), so without this a persisted
        // "not maximized" was silently ignored — observed under a nested
        // stacking WM as a 500x360 request rendering full-screen.
        m_window->restore();
    }
}
