// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../../include/AestraPlatform.h"
#include "WinHeaders.h"

namespace Aestra {

class PlatformWindowWin32 : public IPlatformWindow {
public:
    PlatformWindowWin32();
    ~PlatformWindowWin32() override;

    // Static cleanup method for window class (public for platform shutdown access)
    static void unregisterWindowClass();

    // IPlatformWindow implementation
    bool create(const WindowDesc& desc) override;
    void destroy() override;
    bool isValid() const override { return m_hwnd != nullptr; }

    bool pollEvents() override;
    void swapBuffers() override;

    void setTitle(const std::string& title) override;
    void setSize(int width, int height) override;
    void getSize(int& width, int& height) const override;
    void setPosition(int x, int y) override;
    void getPosition(int& x, int& y) const override;
    WindowPlacement::Rect usableScreenArea(const WindowPlacement::Rect& window) const override;

    void show() override;
    void hide() override;
    bool isVisible() const override;
    bool isMapped() const override;
    void minimize() override;
    void maximize() override;
    void restore() override;
    bool isMaximized() const override;
    bool getRestoreBounds(int& x, int& y, int& width, int& height) const override;
    bool isMinimized() const override;

    void setFullscreen(bool fullscreen) override;
    bool isFullscreen() const override { return m_isFullscreen; }

    bool createGLContext() override;
    bool makeContextCurrent() override;
    void setVSync(bool enabled) override;
    int refreshRate() const override;

    void* getNativeHandle() const override { return m_hwnd; }
    void* getNativeDisplayHandle() const override { return m_hdc; }

    float getDPIScale() const override { return m_dpiScale; }

    void setCursorVisible(bool visible) override;
    bool drawsCursorPictures() const override { return true; }
    void setCursorPicture(const CursorPicture* picture) override;

    // Set cursor position (screen coordinates)
    void setCursorPosition(int x, int y) override;
    bool cursorWarpIsSynchronous() const override { return true; } // SetCursorPos moves it at once
    void setCursorClip(bool clipped) override;
    void setCursorClipRect(int x, int y, int w, int h) override;
    void getCursorPosition(int& x, int& y) const override;

    // Mouse Capture
    void setMouseCapture(bool captured) override;

    KeyModifiers getCurrentModifiers() const override { return getKeyModifiers(); }

    void setHitTestCallback(HitTestCallback callback) override { m_hitTestCallback = callback; }
    void setMouseMoveCallback(std::function<void(int, int)> callback) override { m_mouseMoveCallback = callback; }
    void setMouseEnterCallback(std::function<void()> callback) override { m_mouseEnterCallback = callback; }
    void setMouseLeaveCallback(std::function<void()> callback) override { m_mouseLeaveCallback = callback; }
    void setMouseButtonCallback(std::function<void(MouseButton, bool, int, int)> callback) override {
        m_mouseButtonCallback = callback;
    }
    void setMouseWheelCallback(std::function<void(float)> callback) override { m_mouseWheelCallback = callback; }
    void setKeyCallback(std::function<void(KeyCode, bool, const KeyModifiers&)> callback) override {
        m_keyCallback = callback;
    }
    void setCharCallback(std::function<void(unsigned int)> callback) override { m_charCallback = callback; }
    void setResizeCallback(std::function<void(int, int)> callback) override { m_resizeCallback = callback; }
    void setCloseCallback(std::function<void()> callback) override { m_closeCallback = callback; }
    void setFocusCallback(std::function<void(bool)> callback) override { m_focusCallback = callback; }
    void setFileDropCallback(std::function<void(const std::vector<std::string>&, int, int)> callback) override { m_fileDropCallback = std::move(callback); }
    void setDPIChangeCallback(std::function<void(float)> callback) override { m_dpiChangeCallback = callback; }

    void requestClose() override;
    void requestFocus() override;

private:
    // Window procedure
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    // Helper methods
    bool registerWindowClass();
    bool setupPixelFormat();
    KeyCode translateKeyCode(WPARAM wParam, LPARAM lParam);
    KeyModifiers getKeyModifiers() const;

    // Thread safety
    void assertWindowThread() const;

    // Window handles
    HWND m_hwnd;
    HDC m_hdc;
    HGLRC m_hglrc;
    mutable HMONITOR m_refreshMonitor = nullptr; ///< the monitor m_refreshRate is of; null: ask again
    mutable int m_refreshRate = 0;

    // Window state
    std::string m_title;
    int m_width;
    int m_height;
    bool m_shouldClose;
    bool m_isFullscreen;
    bool m_isBorderless{false}; // Track if we are in custom borderless mode
    float m_dpiScale;

    // Fullscreen restore state
    WINDOWPLACEMENT m_wpPrev;
    DWORD m_styleBackup;

    // Thread affinity tracking (for cursor control and other window-thread-only operations)
    DWORD m_creatingThreadId;

    // Cursor state
    bool m_cursorVisible = true;
    HCURSOR m_pictureCursor = nullptr; ///< what setCursorPicture() asked for
    std::unordered_map<const CursorPicture*, HCURSOR> m_pictureCursors;
    bool m_mouseTrackingLeave = false;

    // Event callbacks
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

    // Static members
    static const wchar_t* WINDOW_CLASS_NAME;
    static bool s_classRegistered;
    static HICON s_hLargeIcon;
    static HICON s_hSmallIcon;
};

} // namespace Aestra
