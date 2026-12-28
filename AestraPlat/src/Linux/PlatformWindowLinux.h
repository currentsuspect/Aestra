#pragma once
#include <unordered_map>
#include <cstdint>
#include <memory>
#include <set>
#include "../../include/AestraPlatform.h"

#include <SDL2/SDL.h>
#include <string>

namespace Aestra {

class PlatformWindowLinux : public IPlatformWindow {
public:
    PlatformWindowLinux();
    ~PlatformWindowLinux() override;

    // Window lifecycle
    bool create(const WindowDesc& desc) override;
    void destroy() override;
    bool isValid() const override { return m_window != nullptr; }

    // Event processing
    bool pollEvents() override;
    void swapBuffers() override;

    // Window properties
    void setTitle(const std::string& title) override;
    void setSize(int width, int height) override;
    void getSize(int& width, int& height) const override;
    void setPosition(int x, int y) override;
    void getPosition(int& x, int& y) const override;
    WindowPlacement::Rect usableScreenArea(const WindowPlacement::Rect& window) const override;

    // Window state
    void show() override;
    void hide() override;
    bool isVisible() const override { return m_isWindowVisible; }
    bool isMapped() const override { return m_isWindowMapped; }
    void minimize() override;
    void maximize() override;
    void restore() override;
    bool isMaximized() const override;
    bool getRestoreBounds(int& x, int& y, int& width, int& height) const override;
    bool isMinimized() const override;
    void requestClose() override;

    // Fullscreen
    void setFullscreen(bool fullscreen) override;
    bool isFullscreen() const override;

    // OpenGL context
    bool createGLContext() override;
    bool makeContextCurrent() override;
    void setVSync(bool enabled) override;
    int refreshRate() const override;
    bool presentsWithoutTearing() const override; // a Wayland desktop, XWayland included

    // Native handles
    void* getNativeHandle() const override;
    bool placeChildWindow(std::uintptr_t child, int x, int y, int width, int height, bool visible) override;
    bool applyArrowCursorToSubtree(std::uintptr_t child) override;
    bool getChildWindowSize(std::uintptr_t child, int& width, int& height) const override;
    void* getNativeDisplayHandle() const override;

    // DPI support
    float getDPIScale() const override;

    // Cursor control
    void setCursorVisible(bool visible) override;
    bool drawsCursorPictures() const override; ///< only with AESTRA_SYSTEM_CURSOR set: to try here what Windows does
    void setCursorPicture(const CursorPicture* picture) override;
    void setCursorPosition(int x, int y) override;
    void getCursorPosition(int& x, int& y) const override;

    // Mouse Capture
    void setMouseCapture(bool captured) override;

    // Cursor Clip
    void setCursorClip(bool clipped) override;
    void setCursorClipRect(int x, int y, int w, int h) override;
    bool isRelativePointerLocked() const override { return m_pointerLocked; }

    // Modifier key state query
    KeyModifiers getCurrentModifiers() const override;

    // Event callbacks
    void setHitTestCallback(HitTestCallback callback) override { m_hitTestCallback = callback; }
    void setMouseMoveCallback(std::function<void(int x, int y)> callback) override { m_mouseMoveCallback = callback; }
    void setMouseEnterCallback(std::function<void()> callback) override { m_mouseEnterCallback = callback; }
    void setMouseLeaveCallback(std::function<void()> callback) override { m_mouseLeaveCallback = callback; }
    uint64_t lastMouseButtonTimeMs() const override { return m_lastButtonTimeMs; }
    void setMouseButtonCallback(std::function<void(MouseButton button, bool pressed, int x, int y)> callback) override {
        m_mouseButtonCallback = callback;
    }
    void setMouseWheelCallback(std::function<void(float delta)> callback) override { m_mouseWheelCallback = callback; }
    void setKeyCallback(std::function<void(KeyCode key, bool pressed, const KeyModifiers& mods)> callback) override {
        m_keyCallback = callback;
    }
    void setCharCallback(std::function<void(unsigned int codepoint)> callback) override { m_charCallback = callback; }
    void setResizeCallback(std::function<void(int width, int height)> callback) override {
        m_resizeCallback = callback;
    }
    void setCloseCallback(std::function<void()> callback) override { m_closeCallback = callback; }
    void setFocusCallback(std::function<void(bool focused)> callback) override { m_focusCallback = callback; }
    void requestFocus() override;
    void reclaimInputFocus() override;
    bool queryPointer(int& x, int& y, bool& anythingHeld) const override;
    bool inputFocusInsideChild(std::uintptr_t child) const override;
    void setFileDropCallback(std::function<void(const std::vector<std::string>&, int, int)> callback) override { m_fileDropCallback = std::move(callback); }
    void setDPIChangeCallback(std::function<void(float dpiScale)> callback) override { m_dpiChangeCallback = callback; }

private:
    bool m_pointerLocked = false; // relative mode for a knob drag (setCursorClipRect .. setCursorClip(false))
    int m_lockedX = 0, m_lockedY = 0; // the virtual position reported while locked
    /// Ends a drag's pointer lock (relative mode, grab, clip). Also on focus loss and on a press while "locked".
    void releasePointerLock();
    SDL_Window* m_window = nullptr;
    const CursorPicture* m_cursorPicture = nullptr;
    struct FreeCursor { void operator()(SDL_Cursor* cursor) const; };
    std::unordered_map<const CursorPicture*, std::unique_ptr<SDL_Cursor, FreeCursor>> m_pictureCursors;
    SDL_GLContext m_glContext = nullptr;

    // Restore (non-maximized) geometry, tracked from window events (#655).
    // SDL_GetWindowSize reports the maximized rect while maximized, so the
    // user's chosen size has to be remembered separately or it is lost on save.
    // Also tracks maximized state from SDL_WINDOWEVENT_MAXIMIZED/RESTORED rather
    // than SDL_GetWindowFlags: a maximize initiated by the window manager (a
    // keybind, a titlebar double-click, a tiling compositor) was observed NOT to
    // update the flag, so the app recorded "not maximized" for a window the WM
    // had genuinely maximized.
    int m_restoreX = 0;
    int m_restoreY = 0;
    int m_restoreW = 0;
    int m_restoreH = 0;
    bool m_hasRestoreBounds = false;
    bool m_maximized = false;
    bool m_maximizeHeldBack = false; ///< saved maximised, but not requested at create (XWayland): the window floats

    void rememberRestoreBoundsIfNormal();

    // X input focus: diagnosis lines (AESTRA_INPUT_TRACE) and taking it back from an embedded plugin editor.
    std::string describeInputFocus() const;
    void traceInputEvent(const SDL_Event& e);
    void traceFocusOwnerChange();
    /// A key held when a plugin's window took the keyboard comes up unheard there: says so to the app once nothing is down.
    void releaseKeysHeardElsewhere();
    std::vector<KeyCode> m_keysDown; ///< pressed here and not yet released here
    bool pressUnderChild(int x, int y) const;
    void reclaimFocusForPress(int x, int y);
    unsigned long m_lastTracedFocusWindow = ~0ul;
    bool m_isWindowVisible = true;
    bool m_isWindowMapped = true;
    float m_dpiScale = 1.0f;
    mutable bool m_syntheticShiftForHorizontalWheel = false;

    // Callbacks
    HitTestCallback m_hitTestCallback;
    std::function<void(int, int)> m_mouseMoveCallback;
    std::function<void()> m_mouseEnterCallback;
    std::function<void()> m_mouseLeaveCallback;
    std::function<void(MouseButton, bool, int, int)> m_mouseButtonCallback;
    std::function<void(float)> m_mouseWheelCallback;
    std::function<void(KeyCode, bool, const KeyModifiers&)> m_keyCallback;
    std::function<void(unsigned int)> m_charCallback;
    std::function<void(int, int)> m_resizeCallback;
    std::function<void()> m_closeCallback;
    std::function<void(bool)> m_focusCallback;
    std::function<void(float)> m_dpiChangeCallback;
    std::function<void(const std::vector<std::string>&, int, int)> m_fileDropCallback;
    std::vector<std::string> m_droppedFiles; ///< collected between SDL's drop begin and complete
    bool m_dropWaitsForPointer = false;      ///< Wayland: where it was let go is only known from the next motion
    void collectDrop(const SDL_Event& e);
    void deliverDrop(int x, int y);

    // Helpers
    KeyCode translateKey(SDL_Keycode key);
    KeyModifiers getModifiers(Uint16 mod) const;
    uint64_t m_lastButtonTimeMs = 0; ///< SDL timestamp of the button event being delivered
};

} // namespace Aestra
