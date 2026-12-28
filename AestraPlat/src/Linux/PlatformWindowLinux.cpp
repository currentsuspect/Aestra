#include "PlatformWindowLinux.h"

#include <SDL2/SDL_syswm.h>
#include <algorithm>
#include "../../include/LinuxVideoDriver.h"
#include "../../include/TypedText.h"
#include "../../include/WindowMaximizePolicy.h"
#include <cstdlib>
#include <iostream>
#include <vector>
#if defined(SDL_VIDEO_DRIVER_X11)
#include <X11/Xlib.h>
#include <X11/cursorfont.h>
#include "InputFocusPolicy.h"
#include "XErrorGuard.h"
#include "XFullscreen.h"
#include "XInputFocus.h"
#endif
#include "AestraInputTrace.h"

namespace Aestra {

namespace {
bool getX11WindowInfo(SDL_Window* window, Display*& display, ::Window& x11Window) {
    display = nullptr;
    x11Window = 0;
    if (!window) return false;

    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info)) return false;
    if (info.subsystem != SDL_SYSWM_X11) return false;

    display = info.info.x11.display;
    x11Window = info.info.x11.window;
    return (display != nullptr && x11Window != 0);
}

// Whether the desktop session is Wayland, read from the environment (the decision itself is LinuxVideo::isWaylandSession).
bool runningInWaylandSession() {
    Aestra::LinuxVideo::LinuxSessionEnv env;
    if (const char* sessionType = std::getenv("XDG_SESSION_TYPE")) env.xdgSessionType = sessionType;
    if (const char* waylandDisplay = std::getenv("WAYLAND_DISPLAY")) env.waylandDisplay = waylandDisplay;
    return Aestra::LinuxVideo::isWaylandSession(env);
}

} // namespace

PlatformWindowLinux::PlatformWindowLinux() {
    // SDL_Init should be called by Platform::initialize()
}

PlatformWindowLinux::~PlatformWindowLinux() {
    destroy();
}

bool PlatformWindowLinux::create(const WindowDesc& desc) {
    // Convert flags
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI;
    if (desc.resizable)
        flags |= SDL_WINDOW_RESIZABLE;
    // Under XWayland the maximise request is a ~1 s wait for nothing (see WindowMaximizePolicy.h); create at the
    // saved size and let the compositor place the window. m_maximized below still records the intent, so the state
    // persists as maximised and applyWindowState does not ask again.
    {
        const char* driver = SDL_GetCurrentVideoDriver();
        const bool driverIsX11 = driver && std::string(driver) == "x11";
        const bool requestMaximize = Aestra::WindowMaximize::shouldRequestMaximizeAtCreate(
            desc.startMaximized, driverIsX11, runningInWaylandSession());
        if (requestMaximize)
            flags |= SDL_WINDOW_MAXIMIZED;
        // Held back, the window floats: its moves and resizes are the size to save (shouldRememberRestoreBounds).
        m_maximizeHeldBack = desc.startMaximized && !requestMaximize;
    }
    if (desc.startFullscreen)
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    if (!desc.decorated)
        flags |= SDL_WINDOW_BORDERLESS;

    // Position
    int x = (desc.x == -1) ? SDL_WINDOWPOS_CENTERED : desc.x;
    int y = (desc.y == -1) ? SDL_WINDOWPOS_CENTERED : desc.y;

    // GL Attributes - Request generic 3.3 Core, can be upgraded by user config if needed
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    // No multisampling, as on Windows: the renderer softens its own lines, shapes and text, and on an HD 4000 it cost a fifth of
    // every frame to blur whole-pixel lines. A virtual machine or an old card may not offer sRGB either, and asking anyway made
    // the window, and so the app, fail to open (QA-009): ask for less until it does. The renderer never turns sRGB writes on.
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
    for (const int srgb : {1, 0}) {
        SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, srgb);
        m_window = SDL_CreateWindow(desc.title.c_str(), x, y, desc.width, desc.height, flags);
        if (m_window) break;
        std::cerr << "No window with sRGB " << srgb << ": " << SDL_GetError() << std::endl;
    }

    if (!m_window) {
        std::cerr << "SDL_CreateWindow Error: " << SDL_GetError() << std::endl;
        return false;
    }

    m_isWindowVisible = true;
    m_isWindowMapped = true;
    m_maximized = desc.startMaximized;

    // Seed the restore geometry from what was requested. Without this, a session
    // that starts maximized and is never un-maximized has no restore bounds to
    // save, and the maximized size would win by default (#655).
    m_restoreX = (x == SDL_WINDOWPOS_CENTERED) ? 0 : x;
    m_restoreY = (y == SDL_WINDOWPOS_CENTERED) ? 0 : y;
    m_restoreW = desc.width;
    m_restoreH = desc.height;
    m_hasRestoreBounds = desc.width > 0 && desc.height > 0;

    // Initial DPI check
    int dw, dh;
    SDL_GL_GetDrawableSize(m_window, &dw, &dh);
    int w, h;
    SDL_GetWindowSize(m_window, &w, &h);
    if (w > 0) {
        m_dpiScale = (float)dw / w;
    }

    return true;
}

void PlatformWindowLinux::FreeCursor::operator()(SDL_Cursor* cursor) const {
    SDL_FreeCursor(cursor);
}

void PlatformWindowLinux::destroy() {
    if (!m_pictureCursors.empty()) {
        SDL_SetCursor(SDL_GetDefaultCursor());
        m_pictureCursors.clear();
        m_cursorPicture = nullptr;
    }
    if (m_glContext) {
        SDL_GL_DeleteContext(m_glContext);
        m_glContext = nullptr;
    }
    if (m_window) {
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
    }
}

bool PlatformWindowLinux::pollEvents() {
    SDL_Event e;
    traceFocusOwnerChange();
    releaseKeysHeardElsewhere();
    while (SDL_PollEvent(&e)) {
        traceInputEvent(e);
        switch (e.type) {
        case SDL_QUIT:
            if (m_closeCallback) {
                m_closeCallback();
                return true;
            }
            return false;

        case SDL_WINDOWEVENT:
            if (e.window.windowID == SDL_GetWindowID(m_window)) {
                switch (e.window.event) {
                case SDL_WINDOWEVENT_MAXIMIZED:
                    m_maximized = true;
                    m_maximizeHeldBack = false;
                    break;
                case SDL_WINDOWEVENT_MOVED:
                    rememberRestoreBoundsIfNormal();
                    break;
                case SDL_WINDOWEVENT_RESIZED:
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                    rememberRestoreBoundsIfNormal();
                    if (m_resizeCallback)
                        m_resizeCallback(e.window.data1, e.window.data2);
                    {
                        // Check DPI change
                        int dw, dh;
                        SDL_GL_GetDrawableSize(m_window, &dw, &dh);
                        float newScale = (float)dw / e.window.data1;
                        if (abs(newScale - m_dpiScale) > 0.01f) {
                            m_dpiScale = newScale;
                            if (m_dpiChangeCallback)
                                m_dpiChangeCallback(m_dpiScale);
                        }
                    }
                    break;
                case SDL_WINDOWEVENT_CLOSE:
                    if (m_closeCallback)
                        m_closeCallback();
                    break;
                case SDL_WINDOWEVENT_FOCUS_GAINED:
                    if (m_focusCallback)
                        m_focusCallback(true);
                    break;
                case SDL_WINDOWEVENT_FOCUS_LOST:
                    // A drag's pointer lock never outlives focus: the release that ends the drag may go to another
                    // window, and a lock left on makes presses land a row away from the pointer (owner, 14 Dec 2026).
                    releasePointerLock();
                    if (m_focusCallback)
                        m_focusCallback(false);
                    break;
                case SDL_WINDOWEVENT_SHOWN:
                    m_isWindowVisible = true;
                    m_isWindowMapped = true;
                    break;
                case SDL_WINDOWEVENT_HIDDEN:
                    m_isWindowVisible = false;
                    m_isWindowMapped = false;
                    break;
                case SDL_WINDOWEVENT_MINIMIZED:
                    m_isWindowMapped = false;
                    break;
                case SDL_WINDOWEVENT_RESTORED:
                    m_maximized = false;
                    m_maximizeHeldBack = false;
                    if (m_isWindowVisible) {
                        m_isWindowMapped = true;
                    }
                    rememberRestoreBoundsIfNormal();
                    break;
                case SDL_WINDOWEVENT_ENTER:
                    if (m_mouseEnterCallback)
                        m_mouseEnterCallback();
                    break;
                case SDL_WINDOWEVENT_LEAVE:
                    if (m_mouseLeaveCallback)
                        m_mouseLeaveCallback();
                    break;
                }
            }
            break;

        case SDL_DROPBEGIN:
        case SDL_DROPFILE:
        case SDL_DROPTEXT:
        case SDL_DROPCOMPLETE:
            collectDrop(e);
            break;

        case SDL_MOUSEMOTION:
            if (m_dropWaitsForPointer)
                deliverDrop(e.motion.x, e.motion.y);
            if (m_pointerLocked) {
                // Locked (a knob drag): the absolute position is meaningless, the hand's motion is in xrel/yrel.
                // Report a virtual position that starts at the anchor and follows the hand.
                m_lockedX += e.motion.xrel;
                m_lockedY += e.motion.yrel;
                if (m_mouseMoveCallback)
                    m_mouseMoveCallback(m_lockedX, m_lockedY);
                break;
            }
            if (m_mouseMoveCallback)
                m_mouseMoveCallback(e.motion.x, e.motion.y);
            break;

        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            // A plugin editor may hold X input focus; a left press on Aestra's own surface takes it back.
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
                e.button.windowID == SDL_GetWindowID(m_window))
                reclaimFocusForPress(e.button.x, e.button.y);
            m_lastButtonTimeMs = e.button.timestamp; // when it happened (SDL ticks), for double-click pairing
            // A lock lives only while the drag's button is held, so a new press of THAT button means the drag
            // ended unseen: drop the stale lock before the press is handled. An unrelated button (Right/Middle
            // during a Left drag) must not drop it — the dispatcher keeps the original drag owner for those,
            // and dropping relative mode mid-drag would mix virtual and absolute readings (CodeRabbit, #1570).
            // While a real lock is on (its release), the button reports the same virtual position as the
            // motion did, so hover and press can never point at different places.
            if (e.type == SDL_MOUSEBUTTONDOWN && m_pointerLocked && e.button.button == SDL_BUTTON_LEFT)
                releasePointerLock();
            if (m_mouseButtonCallback && m_pointerLocked) {
                MouseButton btn = e.button.button == SDL_BUTTON_RIGHT ? MouseButton::Right
                                  : e.button.button == SDL_BUTTON_MIDDLE ? MouseButton::Middle : MouseButton::Left;
                m_mouseButtonCallback(btn, e.type == SDL_MOUSEBUTTONDOWN, m_lockedX, m_lockedY);
            } else if (m_mouseButtonCallback) {
                MouseButton btn = MouseButton::Left;
                if (e.button.button == SDL_BUTTON_RIGHT)
                    btn = MouseButton::Right;
                else if (e.button.button == SDL_BUTTON_MIDDLE)
                    btn = MouseButton::Middle;
                m_mouseButtonCallback(btn, e.type == SDL_MOUSEBUTTONDOWN, e.button.x, e.button.y);
            }
            break;

        case SDL_MOUSEWHEEL:
            if (m_mouseWheelCallback) {
                // Preserve high-resolution touchpad deltas. SDL's integer x/y
                // fields may round a fractional gesture to zero, which leaves
                // drag scrollbars working while two-finger scrolling appears dead.
#if SDL_VERSION_ATLEAST(2, 0, 18)
                const float verticalDelta = e.wheel.preciseY;
                const float horizontalDelta = e.wheel.preciseX;
#else
                const float verticalDelta = static_cast<float>(e.wheel.y);
                const float horizontalDelta = static_cast<float>(e.wheel.x);
#endif
                float delta = verticalDelta;
                // Use magnitude comparison to detect horizontal vs vertical gestures
                // This handles touchpads that may report both axes for the same gesture
                const bool horizontalGesture = (std::abs(horizontalDelta) > std::abs(verticalDelta));
                if (horizontalGesture) {
                    // SDL wheel.x > 0 means scroll right, map to negative delta so consumers
                    // that do target -= wheelDelta move view content to the right.
                    delta = -horizontalDelta;
                    m_syntheticShiftForHorizontalWheel = true;
                }
                if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
                    delta = -delta;
                m_mouseWheelCallback(delta);
                m_syntheticShiftForHorizontalWheel = false;
            }
            break;

        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (m_keyCallback) {
                KeyCode key = translateKey(e.key.keysym.sym);
                KeyModifiers mods = getModifiers(e.key.keysym.mod);
                m_keysDown.erase(std::remove(m_keysDown.begin(), m_keysDown.end(), key), m_keysDown.end());
                if (e.type == SDL_KEYDOWN) m_keysDown.push_back(key);
                m_keyCallback(key, e.type == SDL_KEYDOWN, mods);
            }
            break;

        case SDL_TEXTINPUT:
            // Every typed character goes on, accented letters included; the app decides what each field can take.
            if (m_charCallback)
                TypedText::forEachCharacter(e.text.text, [this](unsigned int cp) { m_charCallback(cp); });
            break;
        }
    }
    return true;
}

void PlatformWindowLinux::swapBuffers() {
    if (m_window)
        SDL_GL_SwapWindow(m_window);
}

void PlatformWindowLinux::setTitle(const std::string& title) {
    if (m_window)
        SDL_SetWindowTitle(m_window, title.c_str());
}

void PlatformWindowLinux::setSize(int width, int height) {
    if (m_window)
        SDL_SetWindowSize(m_window, width, height);
}

void PlatformWindowLinux::getSize(int& width, int& height) const {
    if (m_window)
        SDL_GetWindowSize(m_window, &width, &height);
}

WindowPlacement::Rect PlatformWindowLinux::usableScreenArea(const WindowPlacement::Rect& window) const {
    std::vector<WindowPlacement::Rect> screens(static_cast<size_t>(std::max(0, SDL_GetNumVideoDisplays())));
    for (size_t i = 0; i < screens.size(); ++i) {
        SDL_Rect r{};
        if (SDL_GetDisplayBounds(static_cast<int>(i), &r) == 0) screens[i] = {r.x, r.y, r.w, r.h};
    }
    const int best = std::max(0, WindowPlacement::screenFor(window, screens));
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(best, &usable) != 0) return {};
    return {usable.x, usable.y, usable.w, usable.h};
}

void PlatformWindowLinux::setPosition(int x, int y) {
    if (m_window)
        SDL_SetWindowPosition(m_window, x, y);
}

void PlatformWindowLinux::getPosition(int& x, int& y) const {
    if (m_window)
        SDL_GetWindowPosition(m_window, &x, &y);
}

void PlatformWindowLinux::show() {
    if (m_window) {
#if defined(SDL_VIDEO_DRIVER_X11)
        Display* display = nullptr;
        ::Window x11Window = 0;
        if (getX11WindowInfo(m_window, display, x11Window)) {
            XMapWindow(display, x11Window);
            XFlush(display);
        }
#endif
        SDL_ShowWindow(m_window);
        m_isWindowVisible = true;
        m_isWindowMapped = true;
    }
}

void PlatformWindowLinux::requestFocus() {
    if (m_window) {
#if defined(SDL_VIDEO_DRIVER_X11)
        Display* display = nullptr;
        ::Window x11Window = 0;
        if (getX11WindowInfo(m_window, display, x11Window)) {
            XRaiseWindow(display, x11Window);
            XSetInputFocus(display, x11Window, RevertToNone, CurrentTime);
            XFlush(display);
        }
#endif
        SDL_RaiseWindow(m_window);
    }
}

void PlatformWindowLinux::hide() {
    if (m_window) {
#if defined(SDL_VIDEO_DRIVER_X11)
        Display* display = nullptr;
        ::Window x11Window = 0;
        if (getX11WindowInfo(m_window, display, x11Window)) {
            XUnmapWindow(display, x11Window);
            XFlush(display);
        }
#endif
        SDL_HideWindow(m_window);
        m_isWindowVisible = false;
        m_isWindowMapped = false;
    }
}

void PlatformWindowLinux::minimize() {
    if (m_window)
        SDL_MinimizeWindow(m_window);
}

void PlatformWindowLinux::maximize() {
    if (m_window) {
        rememberRestoreBoundsIfNormal(); // capture before the rect becomes the maximized one
        SDL_MaximizeWindow(m_window);
        m_maximized = true;
        m_maximizeHeldBack = false;
    }
}

void PlatformWindowLinux::restore() {
    if (m_window) {
        SDL_RestoreWindow(m_window);
        m_maximized = false;
        m_maximizeHeldBack = false;
    }
}

bool PlatformWindowLinux::isMaximized() const {
    if (!m_window)
        return false;
    // Union of the tracked state and the SDL flag. The flag alone missed
    // WM-initiated maximize (#655): a window with _NET_WM_STATE_MAXIMIZED_VERT
    // and _HORZ set reported false, so shutdown persisted "not maximized"
    // together with the maximized dimensions.
    if (m_maximized)
        return true;
    Uint32 flags = SDL_GetWindowFlags(m_window);
    return (flags & SDL_WINDOW_MAXIMIZED) != 0;
}

bool PlatformWindowLinux::getRestoreBounds(int& x, int& y, int& width, int& height) const {
    if (!m_hasRestoreBounds)
        return false;
    x = m_restoreX;
    y = m_restoreY;
    width = m_restoreW;
    height = m_restoreH;
    return true;
}

void PlatformWindowLinux::rememberRestoreBoundsIfNormal() {
    if (!m_window)
        return;
    const bool flagMaximized = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED) != 0;
    if (!Aestra::WindowMaximize::shouldRememberRestoreBounds(m_maximized, m_maximizeHeldBack, flagMaximized,
                                                             isFullscreen()))
        return;
    int w = 0, h = 0, x = 0, y = 0;
    SDL_GetWindowSize(m_window, &w, &h);
    SDL_GetWindowPosition(m_window, &x, &y);
    if (w <= 0 || h <= 0)
        return;
    m_restoreX = x;
    m_restoreY = y;
    m_restoreW = w;
    m_restoreH = h;
    m_hasRestoreBounds = true;
}

bool PlatformWindowLinux::isMinimized() const {
    if (!m_window)
        return false;
    Uint32 flags = SDL_GetWindowFlags(m_window);
    return (flags & SDL_WINDOW_MINIMIZED) != 0;
}

void PlatformWindowLinux::requestClose() {
    if (m_closeCallback)
        m_closeCallback();
}

void PlatformWindowLinux::setFullscreen(bool fullscreen) {
    if (m_window) {
        SDL_SetWindowFullscreen(m_window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#if defined(SDL_VIDEO_DRIVER_X11)
        Display* display = nullptr;
        ::Window x11Window = 0;
        if (getX11WindowInfo(m_window, display, x11Window) && XFullscreen::managed(display) &&
            XFullscreen::isFullscreen(display, x11Window) != fullscreen)
            XFullscreen::request(display, x11Window, fullscreen);
#endif
    }
}

bool PlatformWindowLinux::isFullscreen() const {
    if (!m_window)
        return false;
#if defined(SDL_VIDEO_DRIVER_X11)
    // The desktop's own shortcut changes this without going through Aestra, so ask, never remember.
    Display* display = nullptr;
    ::Window x11Window = 0;
    if (getX11WindowInfo(m_window, display, x11Window) && XFullscreen::managed(display))
        return XFullscreen::isFullscreen(display, x11Window);
#endif
    return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

bool PlatformWindowLinux::createGLContext() {
    if (!m_window)
        return false;
    m_glContext = SDL_GL_CreateContext(m_window);
    if (!m_glContext) {
        std::cerr << "SDL_GL_CreateContext Error: " << SDL_GetError() << std::endl;
        return false;
    }
    return true;
}

bool PlatformWindowLinux::makeContextCurrent() {
    if (!m_window || !m_glContext)
        return false;
    return SDL_GL_MakeCurrent(m_window, m_glContext) == 0;
}

void PlatformWindowLinux::setVSync(bool enabled) {
    SDL_GL_SetSwapInterval(enabled ? 1 : 0);
}

int PlatformWindowLinux::refreshRate() const {
    SDL_DisplayMode mode{};
    const int display = m_window ? SDL_GetWindowDisplayIndex(m_window) : -1;
    return display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0 ? mode.refresh_rate : 0;
}

bool PlatformWindowLinux::presentsWithoutTearing() const {
    static const bool wayland = runningInWaylandSession();
    return wayland;
}

void* PlatformWindowLinux::getNativeHandle() const {
    if (!m_window)
        return nullptr;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(m_window, &info)) {
        if (info.subsystem == SDL_SYSWM_X11) {
            return (void*)(uintptr_t)info.info.x11.window;
        }
    }
    return nullptr;
}

bool PlatformWindowLinux::placeChildWindow(std::uintptr_t child, int x, int y, int width, int height, bool visible) {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window parent = 0;
    if (!child || !getX11WindowInfo(m_window, display, parent))
        return false;
    // The child belongs to the plugin helper's connection, but X lets any client move a window it can name. Doing it
    // here, on the app's own connection, keeps the plugin glued to its panel while the panel is dragged, with no round
    // trip to the helper. The helper sees the new size (ConfigureNotify) and tells the plugin.
    const auto id = static_cast<::Window>(child);
    // The helper may already have destroyed the window (force-close, plugin close, helper crash); BadWindow must not
    // reach Xlib's exiting default handler. Same guard as getChildWindowSize.
    XErrorGuard guard(display);
    if (!visible) {
        XUnmapWindow(display, id);
        return true;
    }
    XMoveResizeWindow(display, id, x, y, static_cast<unsigned>(std::max(1, width)), static_cast<unsigned>(std::max(1, height)));
    XMapRaised(display, id);
    return true;
#else
    (void)child; (void)x; (void)y; (void)width; (void)height; (void)visible;
    return false;
#endif
}

bool PlatformWindowLinux::applyArrowCursorToSubtree(std::uintptr_t child) {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window parent = 0;
    if (!child || !getX11WindowInfo(m_window, display, parent))
        return false;
    // Aestra hides the native pointer on its own window (it draws one); a child inherits that blank cursor, and its
    // own drawing covers Aestra's, so over a plugin the pointer vanished. The plugin makes inner windows of its own
    // (JUCE, for one) under the helper's container, and XWayland takes the cursor from the window under the pointer,
    // so every window in the subtree gets the arrow. A plugin that sets its own cursor later simply replaces it.
    // Windows can vanish under us (helper closing); the guard keeps BadWindow from reaching Xlib's exiting handler.
    XErrorGuard guard(display);
    const ::Cursor arrow = XCreateFontCursor(display, XC_left_ptr);
    std::vector<::Window> pending{static_cast<::Window>(child)};
    bool any = false;
    while (!pending.empty()) {
        const ::Window w = pending.back();
        pending.pop_back();
        ::Window root = 0, par = 0;
        ::Window* kids = nullptr;
        unsigned count = 0;
        if (!XQueryTree(display, w, &root, &par, &kids, &count))
            continue; // gone
        XDefineCursor(display, w, arrow);
        any = true;
        for (unsigned i = 0; i < count; ++i)
            pending.push_back(kids[i]);
        if (kids)
            XFree(kids);
    }
    XFreeCursor(display, arrow);
    XFlush(display);
    return any;
#else
    (void)child;
    return false;
#endif
}

bool PlatformWindowLinux::getChildWindowSize(std::uintptr_t child, int& width, int& height) const {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window parent = 0;
    if (!child || !getX11WindowInfo(m_window, display, parent))
        return false;
    // A window the helper has already destroyed would raise BadWindow through Xlib's default handler, which exits.
    bool ok = false;
    {
        XErrorGuard guard(display);
        ::Window root = 0;
        int gx = 0, gy = 0;
        unsigned w = 0, h = 0, border = 0, depth = 0;
        ok = XGetGeometry(display, static_cast<::Window>(child), &root, &gx, &gy, &w, &h, &border, &depth) != 0;
        if (ok) {
            width = static_cast<int>(w);
            height = static_cast<int>(h);
        }
    }
    return ok;
#else
    (void)child; (void)width; (void)height;
    return false;
#endif
}

void* PlatformWindowLinux::getNativeDisplayHandle() const {
    if (!m_window)
        return nullptr;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(m_window, &info)) {
        if (info.subsystem == SDL_SYSWM_X11) {
            return (void*)info.info.x11.display;
        }
    }
    return nullptr;
}

float PlatformWindowLinux::getDPIScale() const {
    return m_dpiScale;
}

bool PlatformWindowLinux::drawsCursorPictures() const {
    static const bool asked = std::getenv("AESTRA_SYSTEM_CURSOR") != nullptr;
    return asked;
}

void PlatformWindowLinux::setCursorPicture(const CursorPicture* picture) {
    if (picture == m_cursorPicture) return;
    SDL_Cursor* cursor = nullptr;
    if (picture && picture->rgba.size() == static_cast<size_t>(picture->width) * picture->height * 4) {
        auto& known = m_pictureCursors[picture];
        if (!known) {
            SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<std::uint8_t*>(picture->rgba.data()), picture->width,
                                                                      picture->height, 32, picture->width * 4, SDL_PIXELFORMAT_RGBA32);
            if (surface) known.reset(SDL_CreateColorCursor(surface, picture->hotX, picture->hotY));
            SDL_FreeSurface(surface);
        }
        cursor = known.get();
    }
    m_cursorPicture = cursor ? picture : nullptr; // one that could not be made is tried again
    SDL_SetCursor(cursor ? cursor : SDL_GetDefaultCursor());
}

void PlatformWindowLinux::setCursorVisible(bool visible) {
    SDL_ShowCursor(visible ? SDL_ENABLE : SDL_DISABLE);
}

void PlatformWindowLinux::setCursorPosition(int x, int y) {
    if (m_window) {
        SDL_WarpMouseInWindow(m_window, x, y); // window-relative, matches getCursorPosition()
    }
}

void PlatformWindowLinux::getCursorPosition(int& x, int& y) const {
    SDL_GetMouseState(&x, &y);
}

void PlatformWindowLinux::setMouseCapture(bool captured) {
    // No-op — cursor capture handled via warp in NUISlider
    // Relative mode is taken per drag in setCursorClipRect (pointer lock), not here.
    (void)captured;
}

void PlatformWindowLinux::setCursorClip(bool clipped) {
    if (m_window) {
        if (clipped) {
            int w, h;
            SDL_GetWindowSize(m_window, &w, &h);
            SDL_Rect rect = {0, 0, w, h};
            SDL_SetWindowMouseRect(m_window, &rect);
        } else {
            SDL_SetWindowMouseRect(m_window, nullptr);
            releasePointerLock();
        }
    }
}

void PlatformWindowLinux::setCursorClipRect(int x, int y, int w, int h) {
    if (m_window) {
        SDL_Rect rect = {x, y, w, h}; // window-relative, matches SDL_WarpMouseInWindow
        SDL_SetWindowMouseRect(m_window, &rect);
        // Lock the pointer for the drag (relative mode). Measured 13 Dec 2026 on the owner's Hyprland (XWayland)
        // with AESTRA_CURSOR_TRACE: without a lock every warp is ignored, so the hidden pointer travelled with the
        // hand and the release warp never landed (a grab alone changed nothing). Locked, the release warp lands.
        // Motion comes as xrel/yrel then; the event loop turns it into a virtual position from the anchor.
        if (!m_pointerLocked) {
            m_lockedX = x + w / 2;
            m_lockedY = y + h / 2;
            SDL_SetWindowMouseGrab(m_window, SDL_TRUE);
            m_pointerLocked = SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
            if (!m_pointerLocked) SDL_SetWindowMouseGrab(m_window, SDL_FALSE);
        }
    }
}

void PlatformWindowLinux::releasePointerLock() {
    if (!m_window || !m_pointerLocked) return;
    SDL_SetRelativeMouseMode(SDL_FALSE);
    SDL_SetWindowMouseGrab(m_window, SDL_FALSE);
    SDL_SetWindowMouseRect(m_window, nullptr);
    m_pointerLocked = false;
}

KeyModifiers PlatformWindowLinux::getCurrentModifiers() const {
    KeyModifiers mods = getModifiers(SDL_GetModState());
    if (m_syntheticShiftForHorizontalWheel) {
        mods.shift = true;
    }
    return mods;
}

// Helpers
KeyCode PlatformWindowLinux::translateKey(SDL_Keycode key) {
    // Map SDL keys to Aestra KeyCode
    if (key >= 'a' && key <= 'z')
        return (KeyCode)((int)KeyCode::A + (key - 'a'));
    if (key >= '0' && key <= '9')
        return (KeyCode)((int)KeyCode::Num0 + (key - '0'));

    switch (key) {
    case SDLK_ESCAPE:
        return KeyCode::Escape;
    case SDLK_TAB:
        return KeyCode::Tab;
    case SDLK_CAPSLOCK:
        return KeyCode::CapsLock;
    case SDLK_SPACE:
        return KeyCode::Space;
    case SDLK_RETURN:
        return KeyCode::Enter;
    case SDLK_BACKSPACE:
        return KeyCode::Backspace;
    case SDLK_DELETE:
        return KeyCode::Delete;
    case SDLK_INSERT:
        return KeyCode::Insert;
    case SDLK_HOME:
        return KeyCode::Home;
    case SDLK_END:
        return KeyCode::End;
    case SDLK_PAGEUP:
        return KeyCode::PageUp;
    case SDLK_PAGEDOWN:
        return KeyCode::PageDown;
    case SDLK_UP:
        return KeyCode::Up;
    case SDLK_DOWN:
        return KeyCode::Down;
    case SDLK_LEFT:
        return KeyCode::Left;
    case SDLK_RIGHT:
        return KeyCode::Right;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT:
        return KeyCode::Shift;
    case SDLK_LCTRL:
    case SDLK_RCTRL:
        return KeyCode::Control;
    case SDLK_LALT:
    case SDLK_RALT:
        return KeyCode::Alt;
    case SDLK_a: case SDLK_b: case SDLK_c: case SDLK_d: case SDLK_e:
    case SDLK_f: case SDLK_g: case SDLK_h: case SDLK_i: case SDLK_j:
    case SDLK_k: case SDLK_l: case SDLK_m: case SDLK_n: case SDLK_o:
    case SDLK_p: case SDLK_q: case SDLK_r: case SDLK_s: case SDLK_t:
    case SDLK_u: case SDLK_v: case SDLK_w: case SDLK_x: case SDLK_y:
    case SDLK_z:
        return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (key - SDLK_a));
    case SDLK_0: case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4:
    case SDLK_5: case SDLK_6: case SDLK_7: case SDLK_8: case SDLK_9:
        return static_cast<KeyCode>(static_cast<int>(KeyCode::Num0) + (key - SDLK_0));
    case SDLK_F1: case SDLK_F2: case SDLK_F3: case SDLK_F4:
    case SDLK_F5: case SDLK_F6: case SDLK_F7: case SDLK_F8:
    case SDLK_F9: case SDLK_F10: case SDLK_F11: case SDLK_F12:
        return static_cast<KeyCode>(static_cast<int>(KeyCode::F1) + (key - SDLK_F1));
    default:
        return KeyCode::Unknown;
    }
}

KeyModifiers PlatformWindowLinux::getModifiers(Uint16 mod) const {
    KeyModifiers m;
    m.shift = (mod & KMOD_SHIFT);
    m.control = (mod & KMOD_CTRL);
    m.alt = (mod & KMOD_ALT);
    m.super = (mod & KMOD_GUI);
    m.capsLock = (mod & KMOD_CAPS);
    return m;
}

} // namespace Aestra
