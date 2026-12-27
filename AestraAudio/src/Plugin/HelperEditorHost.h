// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// V82-H3 / H8: the sandbox helper's plugin window (Linux, X11; Windows, a Win32 window; VST3 and CLAP). It opens the X11 display, makes the window,
// attaches the plugin's view and then runs the X connection plus whatever descriptors and timers the plugin registered
// through its run loop.
// The app drives it with EDITOR OPEN / CLOSE / STATE; closing the window with the title-bar button is noticed on STATE.
//
// Everything here runs on the helper's command thread, between commands (see HelperLineReader.h): no thread of its own.

#include "Plugin/EditorLoopPump.h"
#include "Plugin/EditorWindowIdentity.h"
#include "TypedNoteGuard.h"

#include <cstdint>
#include <functional>

#if (defined(__linux__) && defined(AESTRA_HAS_X11)) || defined(_WIN32)
#define AESTRA_HELPER_HAS_EDITORS 1
#endif

namespace AestraHelper {

/// What a plugin format provides for its editor: the helper's window code does not care which format is inside.
/// Every function runs on the window's thread.
struct EditorBackend {
    /// Makes the top-level window: an X11 Window or an HWND, as an integer wide enough for either (an HWND is 64 bits
    /// on Windows, where unsigned long is 32). 0 = no window.
    using MakeWindow = std::function<std::uintptr_t(int width, int height, bool resizable)>;
    /// Create the editor, ask makeWindow for a window of the size it wants, attach to it. False = no editor.
    std::function<bool(const MakeWindow&, Aestra::Audio::EditorLoopPump&, std::function<void(int, int)>)> open;
    std::function<void()> close;                  ///< detach and destroy the editor (the window is destroyed after)
    std::function<bool()> canResize;
    std::function<void(int, int)> resize;         ///< the user dragged the window edge: tell the editor
    std::function<void()> sync;                   ///< called every loop turn: keep the editor's model current
};

} // namespace AestraHelper

#ifdef AESTRA_HAS_VST3
#include "Plugin/VST3Host.h"
#endif

#if defined(__linux__) && defined(AESTRA_HAS_X11)

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/Xlib.h>
#include <dlfcn.h>
#include <poll.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace AestraHelper {

// Xlib's default error handler exits the process. A plugin's editor makes plenty of requests we do not control (a bad
// atom, a window it already destroyed), and none of them is worth losing the user's session over: log it and go on.
inline int ignoreXError(Display*, XErrorEvent* e) {
    static std::atomic<int> logged{0};
    if (logged++ < 5) // a plugin can repeat the same one every frame
        std::fprintf(stderr, "AestraPluginHost: X error %d (request %d) ignored\n", e->error_code, e->request_code);
    return 0;
}

/// Set when the X server drops the editor's connection: a window manager force-closing the plugin window
/// (XKillClient, as Hyprland and xkill do) or the server going away. Xlib calls that fatal and exits the process,
/// which took the plugin, its sound and the app's chance to reopen it down with the window. The helper runs one
/// editor at a time, on one thread, so one flag is enough.
inline std::atomic<bool>& editorConnectionLost() {
    static std::atomic<bool> lost{false};
    return lost;
}

inline int noteLostConnection(Display*) {
    editorConnectionLost().store(true);
    return 0; // returning is what lets the exit handler below keep the process alive
}

/// XSetIOErrorExitHandler (libX11 1.7+) lets a lost connection return to the caller instead of exiting. It is looked
/// up at run time so a helper built against an older libX11 still loads; there it keeps the old behaviour.
inline void surviveLostConnection(Display* display) {
    using ExitHandler = void (*)(Display*, void*);
    using SetExitHandler = void (*)(Display*, ExitHandler, void*);
    static const auto setExitHandler =
        reinterpret_cast<SetExitHandler>(dlsym(RTLD_DEFAULT, "XSetIOErrorExitHandler"));
    if (!setExitHandler) return;
    XSetIOErrorHandler(noteLostConnection);
    setExitHandler(display, [](Display*, void*) { editorConnectionLost().store(true); }, nullptr);
}

class EditorHost {
public:
    ~EditorHost() { close(); }

    /// Opens the plugin's editor in a new window, on the calling thread. Returns its size. The calling thread is the
    /// helper's command thread, which is also the thread that loaded the plugin: a plugin that insists its window code
    /// runs on "the main thread" (CLAP's thread-check, Surge's included) finds it is. The same thread must then call
    /// pollFds() and service() while the editor is open; the command loop does.
    bool open(EditorBackend backend, const std::string& title, int& width, int& height, std::uintptr_t parent = 0) {
        close();
        if (!backend.open) return false;
        m_display = XOpenDisplay(nullptr);
        if (!m_display) return false;
        XSetErrorHandler(ignoreXError);
        editorConnectionLost().store(false);
        surviveLostConnection(m_display);
        m_screen = DefaultScreen(m_display);
        m_wmDelete = XInternAtom(m_display, "WM_DELETE_WINDOW", False);
        m_backend = std::move(backend);

        auto resizeWindow = [this](int w, int h) {
            if (!m_window) return;
            XResizeWindow(m_display, m_window, static_cast<unsigned>(w), static_cast<unsigned>(h));
            XFlush(m_display);
            m_width = w;
            m_height = h;
        };
        m_embedded = parent != 0;
        auto makeWindow = [this, &title, parent](int w, int h, bool resizable) -> std::uintptr_t {
            // Embedded: a child of the app's window, which the app places inside its plugin panel and maps itself.
            // No title, no size hints, no close protocol: the panel is the window the user sees.
            const ::Window owner = parent ? static_cast<::Window>(parent) : RootWindow(m_display, m_screen);
            m_window = XCreateSimpleWindow(m_display, owner, 0, 0, static_cast<unsigned>(w), static_cast<unsigned>(h), 0, 0,
                                           BlackPixel(m_display, m_screen));
            if (!m_window) return 0;
            m_resizable = resizable;
            if (parent) {
                XSelectInput(m_display, m_window, StructureNotifyMask | KeyPressMask | KeyReleaseMask | FocusChangeMask);
                if (!windowMade()) return 0;
                m_width = w;
                m_height = h;
                return static_cast<std::uintptr_t>(m_window);
            }
            XStoreName(m_display, m_window, title.c_str());
            // Say what this window is: a class a compositor rule can match, and a dialog type so tiling compositors
            // float it at its own size instead of squeezing it into a tile.
            {
                const auto& identity = Aestra::Audio::kStandaloneEditorWindow;
                XClassHint classHint{const_cast<char*>(identity.resName), const_cast<char*>(identity.resClass)};
                XSetClassHint(m_display, m_window, &classHint);
                const Atom typeProperty = XInternAtom(m_display, "_NET_WM_WINDOW_TYPE", False);
                const Atom typeValue = XInternAtom(m_display, identity.windowType, False);
                XChangeProperty(m_display, m_window, typeProperty, XA_ATOM, 32, PropModeReplace,
                                reinterpret_cast<const unsigned char*>(&typeValue), 1);
            }
            // Transient for the app's window: kept above it, minimised and closed with it (see HelperEditorProtocol.h).
            if (m_transientFor) XSetTransientForHint(m_display, m_window, static_cast<::Window>(m_transientFor));
            XSetWMProtocols(m_display, m_window, &m_wmDelete, 1);
            XSelectInput(m_display, m_window, StructureNotifyMask | KeyPressMask | KeyReleaseMask | FocusChangeMask);
            if (Aestra::Audio::editorSizeIsPinned(resizable)) {
                XSizeHints hints{};
                hints.flags = PMinSize | PMaxSize;
                hints.min_width = hints.max_width = w;
                hints.min_height = hints.max_height = h;
                XSetWMNormalHints(m_display, m_window, &hints);
            }
            XMapWindow(m_display, m_window);
            if (!windowMade()) return 0;
            m_width = w;
            m_height = h;
            return static_cast<std::uintptr_t>(m_window);
        };

        if (!m_backend.open(makeWindow, m_pump, resizeWindow)) {
            teardown(false);
            return false;
        }
        width = m_width;
        height = m_height;
        return true;
    }

    /// Whether the window is still on screen (false after the user closes it, or before open).
    bool isOpen() const { return m_display != nullptr && !editorConnectionLost().load(); }
    /// The editor's window id: the app places an embedded one itself.
    std::uintptr_t windowId() const { return static_cast<std::uintptr_t>(m_window); }
    /// Whether the plugin lets its view be resized (the app then offers a resize grip).
    bool resizable() const { return m_resizable; }
    bool embedded() const { return m_embedded; }
    /// The app's X11 window to make the next non-embedded window transient for; 0 = none. Set before open().
    void setTransientParent(std::uintptr_t xid) { m_transientFor = xid; }
    /// Embedding is X11 only for now.
    static constexpr bool windowIdUnsupported() { return false; }
    int width() const { return m_width; }
    int height() const { return m_height; }

    /// Bring the window to the front. The app cannot raise it itself: another process owns it.
    void raise() {
        if (!isOpen() || !m_window) return;
        XRaiseWindow(m_display, m_window);
        XFlush(m_display);
    }

    void close() {
        if (m_display && editorConnectionLost().load()) {
            dropLostConnection();
            return;
        }
        teardown(true);
    }

    /// What the command loop should wait on besides its own input: the X connection, and the plugin's descriptors.
    /// @p timeoutMs is lowered to when the plugin's next timer is due (never raised).
    void pollFds(std::vector<pollfd>& out, int& timeoutMs) {
        if (!m_display) return;
        out.push_back({ConnectionNumber(m_display), POLLIN, 0});
        for (const int fd : m_pump.fds()) out.push_back({fd, POLLIN, 0});
        int wait = m_pump.msUntilNextTimer();
        if (wait < 0 || wait > 30) wait = 30; // also how soon the user closing the window is noticed
        if (timeoutMs < 0 || wait < timeoutMs) timeoutMs = wait;
    }

    /// Run whatever is ready: window events, the plugin's descriptors and due timers. Never blocks.
    void service() {
        if (!m_display) return;
        if (editorConnectionLost().load()) {
            dropLostConnection();
            return;
        }
        while (m_display && XPending(m_display) > 0) {
            if (editorConnectionLost().load()) {
                dropLostConnection();
                return;
            }
            XEvent event;
            XNextEvent(m_display, &event);
            if (event.type == ClientMessage && static_cast<Atom>(event.xclient.data.l[0]) == m_wmDelete) {
                teardown(true); // the user closed the window
                return;
            }
            if (event.type == ConfigureNotify && event.xconfigure.window == m_window && m_backend.canResize() &&
                (event.xconfigure.width != m_width || event.xconfigure.height != m_height)) {
                // The user dragged the window edge: tell the plugin its view has a new size.
                m_width = event.xconfigure.width;
                m_height = event.xconfigure.height;
                m_backend.resize(m_width, m_height);
            }
        }
        std::vector<pollfd> ready;
        for (const int fd : m_pump.fds()) ready.push_back({fd, POLLIN, 0});
        if (!ready.empty() && poll(ready.data(), static_cast<nfds_t>(ready.size()), 0) > 0)
            for (const auto& p : ready)
                if (p.revents & (POLLIN | POLLHUP)) m_pump.dispatchFd(p.fd);
        m_pump.fireDueTimers();
        if (m_backend.sync) m_backend.sync(); // what the processor reported, to the window
    }

    /// Tells @p guard which keys and buttons are down and whether this window has the keyboard. Every loop turn while open;
    /// the focus is only asked for while a key is down.
    void watchKeys(TypedNoteGuard& guard) {
        if (!isOpen() || !m_window) return;
        char keys[32] = {};
        XQueryKeymap(m_display, keys);
        bool keyDown = false;
        for (const char byte : keys) keyDown = keyDown || byte != 0;
        ::Window root = 0, child = 0;
        int x = 0, y = 0, windowX = 0, windowY = 0;
        unsigned mask = 0;
        XQueryPointer(m_display, m_window, &root, &child, &x, &y, &windowX, &windowY, &mask);
        const bool buttonDown = (mask & (Button1Mask | Button2Mask | Button3Mask)) != 0;
        const std::chrono::duration<double> now = std::chrono::steady_clock::now().time_since_epoch();
        guard.watch(now.count(), keyDown, buttonDown, keyDown && hasKeyboard());
    }

private:
    /// Whether the keyboard focus is this window or one inside it.
    bool hasKeyboard() {
        ::Window at = 0;
        int revert = 0;
        XGetInputFocus(m_display, &at, &revert);
        for (int depth = 0; depth < 16 && at > PointerRoot; ++depth) {
            if (at == m_window) return true;
            ::Window root = 0, parent = 0, *children = nullptr;
            unsigned count = 0;
            if (!XQueryTree(m_display, at, &root, &parent, &children, &count)) return false;
            if (children) XFree(children);
            at = parent;
        }
        return false;
    }

    /// Waits until the server has made the window. The plugin draws from a connection of its own, and the server does not
    /// take two connections' requests in the order they were sent: given a window still on its way, the plugin's own inner
    /// window failed (BadWindow) and Vital ended the process. False if the server refused it (the parent is gone).
    bool windowMade() {
        XSync(m_display, False);
        ::Window root = 0;
        int x = 0, y = 0;
        unsigned w = 0, h = 0, border = 0, depth = 0;
        if (XGetGeometry(m_display, m_window, &root, &x, &y, &w, &h, &border, &depth)) return true;
        m_window = 0;
        return false;
    }

    /// The window was force-closed: the connection is dead, so no X call may touch it again. Detach the plugin's view
    /// (the plugin talks to the server on its own connection) and forget the display. Leaking the dead Display is
    /// deliberate: XCloseDisplay on it would write to a closed socket. The plugin, its state and its sound stay; the
    /// app's next EDITOR OPEN makes a new window.
    void dropLostConnection() {
        std::fprintf(stderr, "AestraPluginHost: the editor window was force-closed; the plugin keeps running\n");
        if (m_backend.close) m_backend.close();
        m_display = nullptr;
        m_window = 0;
        m_backend = {};
        editorConnectionLost().store(false);
    }

    void teardown(bool closeBackend) {
        if (!m_display) return;
        if (closeBackend && m_backend.close) m_backend.close();
        if (m_window) XDestroyWindow(m_display, m_window);
        XCloseDisplay(m_display);
        m_display = nullptr;
        m_window = 0;
        m_backend = {};
    }

    EditorBackend m_backend;
    Aestra::Audio::EditorLoopPump m_pump;
    Display* m_display = nullptr;
    Window m_window = 0;
    bool m_resizable = false;
    bool m_embedded = false;
    std::uintptr_t m_transientFor = 0;
    Atom m_wmDelete = 0;
    int m_screen = 0;
    int m_width = 0;
    int m_height = 0;
};


} // namespace AestraHelper

#endif // linux && X11

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

namespace AestraHelper {

/// Windows (V82-H8): the plugin's editor in a top-level window the helper owns. Window messages are pumped by the
/// command loop's reader (HelperLineReader.h) on this same thread, the one that loaded the plugin; the window
/// procedure only notes a close or a new size, and service() acts on it between commands, as on X11.
class EditorHost {
public:
    ~EditorHost() { close(); }

    void setTransientParent(std::uintptr_t) {} // X11 only: Windows owner windows are not used here

    bool open(EditorBackend backend, const std::string& title, int& width, int& height, std::uintptr_t parent = 0) {
        close();
        if (!backend.open || !registerClass()) return false;
        m_backend = std::move(backend);
        m_closeRequested = false;
        m_sizePending = false;

        auto resizeWindow = [this](int w, int h) {
            if (!m_window) return;
            RECT r{0, 0, w, h};
            AdjustWindowRect(&r, static_cast<DWORD>(GetWindowLongPtrW(m_window, GWL_STYLE)), FALSE);
            m_ignoreSize = true; // our own resize, not the user's
            SetWindowPos(m_window, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            m_ignoreSize = false;
            m_width = w;
            m_height = h;
        };
        auto makeWindow = [this, &title](int w, int h, bool resizable) -> std::uintptr_t {
            const DWORD style = resizable ? WS_OVERLAPPEDWINDOW
                                          : (WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX));
            RECT r{0, 0, w, h};
            AdjustWindowRect(&r, style, FALSE);
            const std::wstring wideTitle = widen(title);
            m_window = CreateWindowExW(0, kClassName, wideTitle.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
                                       r.right - r.left, r.bottom - r.top, nullptr, nullptr,
                                       GetModuleHandleW(nullptr), nullptr);
            if (!m_window) return 0;
            SetWindowLongPtrW(m_window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            ShowWindow(m_window, SW_SHOWNORMAL);
            SetForegroundWindow(m_window); // the user asked for it: bring it up, not behind Aestra
            m_width = w;
            m_height = h;
            return reinterpret_cast<std::uintptr_t>(m_window);
        };

        if (!m_backend.open(makeWindow, m_pump, resizeWindow)) {
            teardown(false);
            return false;
        }
        width = m_width;
        height = m_height;
        return true;
    }

    bool isOpen() const { return m_window != nullptr; }
    int width() const { return m_width; }
    int height() const { return m_height; }

    /// Bring the window to the front. The app cannot raise it itself: another process owns it.
    void raise() {
        if (!m_window) return;
        SetForegroundWindow(m_window);
    }

    /// Windows does not embed yet: the editor stays a top-level window the helper owns.
    std::uintptr_t windowId() const { return 0; }
    bool resizable() const { return false; }
    bool embedded() const { return false; }
    static constexpr bool windowIdUnsupported() { return true; }

    void close() { teardown(true); }

    /// Lowers @p timeoutMs to the plugin's next timer, and to 30 ms while open so the editor's model keeps up (sync).
    void limitWait(int& timeoutMs) {
        if (!m_window) return;
        int wait = m_pump.msUntilNextTimer();
        if (wait < 0 || wait > 30) wait = 30;
        if (timeoutMs < 0 || wait < timeoutMs) timeoutMs = wait;
    }

    /// Acts on what the window procedure noted, runs due timers and syncs the editor. Never blocks.
    void service() {
        if (!m_window) return;
        if (m_closeRequested) {
            teardown(true); // the user closed the window
            return;
        }
        if (m_sizePending) {
            m_sizePending = false;
            if (m_backend.canResize && m_backend.canResize() && (m_pendingW != m_width || m_pendingH != m_height)) {
                m_width = m_pendingW;
                m_height = m_pendingH;
                m_backend.resize(m_width, m_height);
            }
        }
        m_pump.fireDueTimers();
        if (m_backend.sync) m_backend.sync();
    }

private:
    static constexpr const wchar_t* kClassName = L"AestraPluginHostEditor";

    static std::wstring widen(const std::string& utf8) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
        if (n <= 0) return L"Plugin";
        std::wstring out(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), n);
        out.resize(static_cast<size_t>(n - 1));
        return out;
    }

    static bool registerClass() {
        static const bool registered = [] {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof wc;
            wc.lpfnWndProc = &EditorHost::windowProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW); // IDC_ARROW follows UNICODE; LoadCursor matches it
            wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            wc.lpszClassName = kClassName;
            return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }();
        return registered;
    }

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<EditorHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) {
            if (msg == WM_CLOSE) {
                self->m_closeRequested = true; // torn down in service(), after the plugin lets go of the window
                return 0;
            }
            if (msg == WM_SIZE && wParam != SIZE_MINIMIZED && !self->m_ignoreSize) {
                self->m_pendingW = LOWORD(lParam);
                self->m_pendingH = HIWORD(lParam);
                self->m_sizePending = true;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    void teardown(bool closeBackend) {
        if (!m_window) return;
        if (closeBackend && m_backend.close) m_backend.close();
        SetWindowLongPtrW(m_window, GWLP_USERDATA, 0);
        DestroyWindow(m_window);
        m_window = nullptr;
        m_backend = {};
    }

    EditorBackend m_backend;
    Aestra::Audio::EditorLoopPump m_pump;
    HWND m_window = nullptr;
    int m_width = 0;
    int m_height = 0;
    bool m_closeRequested = false;
    bool m_sizePending = false;
    bool m_ignoreSize = false;
    int m_pendingW = 0;
    int m_pendingH = 0;
};

} // namespace AestraHelper

#endif // _WIN32

#if defined(AESTRA_HELPER_HAS_EDITORS) && defined(AESTRA_HAS_VST3)
namespace AestraHelper {
/// The VST3 plugin's editor, for EditorHost.
inline EditorBackend vst3EditorBackend(std::shared_ptr<Aestra::Audio::VST3PluginInstance> plugin) {
    EditorBackend b;
    b.open = [plugin](const EditorBackend::MakeWindow& makeWindow, Aestra::Audio::EditorLoopPump& pump,
                      std::function<void(int, int)> resize) { return plugin->openEditorEmbedded(makeWindow, pump, std::move(resize)); };
    b.close = [plugin] { plugin->closeEditor(); };
    b.canResize = [plugin] { return plugin->canResizeEditor(); };
    b.resize = [plugin](int w, int h) { plugin->resizeEditor(w, h); };
    b.sync = [plugin] { plugin->pumpControllerSync(); };
    return b;
}
} // namespace AestraHelper
#endif
