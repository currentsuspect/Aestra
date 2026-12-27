// X input focus handling for PlatformWindowLinux: the AESTRA_INPUT_TRACE diagnosis lines and taking focus back from
// an embedded plugin editor. Split out so PlatformWindowLinux.cpp stays about the window.

#include "PlatformWindowLinux.h"
#include <utility>

#include "AestraInputTrace.h"

#include <SDL2/SDL_syswm.h>
#include <string>

#if defined(SDL_VIDEO_DRIVER_X11)
#include "InputFocusPolicy.h"
#include "XInputFocus.h"
#endif

namespace Aestra {

namespace {
#if defined(SDL_VIDEO_DRIVER_X11)
bool x11Handles(SDL_Window* window, Display*& display, ::Window& x11Window) {
    display = nullptr;
    x11Window = 0;
    if (!window) return false;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_X11) return false;
    display = info.info.x11.display;
    x11Window = info.info.x11.window;
    return display && x11Window;
}
#endif
} // namespace

std::string PlatformWindowLinux::describeInputFocus() const {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window win = 0;
    if (x11Handles(m_window, display, win)) return XInputFocus::describe(XInputFocus::query(display, win));
#endif
    return "xfocus=unavailable";
}

void PlatformWindowLinux::traceInputEvent(const SDL_Event& e) {
    using namespace InputTrace;
    if (!enabled()) return;
    const bool ours = m_window && SDL_GetWindowID(m_window) == (e.type == SDL_WINDOWEVENT ? e.window.windowID : 0);
    switch (e.type) {
    case SDL_WINDOWEVENT: {
        const char* what = nullptr;
        switch (e.window.event) {
        case SDL_WINDOWEVENT_FOCUS_GAINED: what = "focus GAINED"; break;
        case SDL_WINDOWEVENT_FOCUS_LOST: what = "focus LOST"; break;
        case SDL_WINDOWEVENT_ENTER: what = "mouse ENTER window"; break;
        case SDL_WINDOWEVENT_LEAVE: what = "mouse LEAVE window"; break;
        default: break;
        }
        if (what && allow("sdl-window", 20))
            log(std::string(what) + (ours ? "" : " (other window)") + " | " + describeInputFocus());
        break;
    }
    case SDL_KEYDOWN:
        if (allow("key", 10))
            log(std::string("key RECEIVED by Aestra sym=") + SDL_GetKeyName(e.key.keysym.sym) +
                " repeat=" + std::to_string(e.key.repeat) + " | " + describeInputFocus());
        break;
    case SDL_MOUSEBUTTONDOWN: {
        const bool underChild = pressUnderChild(e.button.x, e.button.y);
        if (allow("press", 20))
            log("press btn=" + std::to_string(e.button.button) + " at (" + std::to_string(e.button.x) + "," +
                std::to_string(e.button.y) + ") sdlWindow=" + std::to_string(e.button.windowID) +
                (e.button.windowID == SDL_GetWindowID(m_window) ? "(Aestra)" : "(OTHER)") +
                " which=" + std::to_string(e.button.which) +
                " synthetic=" + (e.button.which == SDL_TOUCH_MOUSEID ? "touch" : "no") +
                " clicks=" + std::to_string(e.button.clicks) + " underMappedChild=" + (underChild ? "YES" : "no") +
                " sdlKbdFocusIsAestra=" + (SDL_GetKeyboardFocus() == m_window ? "yes" : "NO") +
                " | " + describeInputFocus());
        break;
    }
    default: break;
    }
}

void PlatformWindowLinux::traceFocusOwnerChange() {
#if defined(SDL_VIDEO_DRIVER_X11)
    if (!InputTrace::enabled()) return;
    Display* display = nullptr;
    ::Window win = 0;
    if (!x11Handles(m_window, display, win)) return;
    const auto snap = XInputFocus::query(display, win);
    if (snap.window == m_lastTracedFocusWindow) return;
    m_lastTracedFocusWindow = snap.window;
    InputTrace::log("X input focus CHANGED | " + XInputFocus::describe(snap));
#endif
}

bool PlatformWindowLinux::pressUnderChild(int x, int y) const {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window win = 0;
    return x11Handles(m_window, display, win) && XInputFocus::childUnder(display, win, x, y);
#else
    (void)x; (void)y;
    return false;
#endif
}

void PlatformWindowLinux::reclaimFocusForPress(int x, int y) {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window win = 0;
    if (!x11Handles(m_window, display, win)) return;
    const auto snap = XInputFocus::query(display, win);
    const bool take = shouldReclaimInputFocus(XInputFocus::known(snap), XInputFocus::isAestra(snap), true,
                                              XInputFocus::childUnder(display, win, x, y));
    if (!take) return;
    // A key is down in the plugin (Vital plays notes from the computer keyboard): taken now, it would never hear the key
    // come up and the note would sound on. The panel gives the keyboard back a moment after the key is let go.
    if (snap.relation == XInputFocus::Relation::Descendant && XInputFocus::anyKeyDown(display)) return;
    XInputFocus::reclaim(display, win);
    if (InputTrace::enabled()) InputTrace::log("press on Aestra while focus was elsewhere: focus RECLAIMED | was " + XInputFocus::describe(snap));
#else
    (void)x; (void)y;
#endif
}

void PlatformWindowLinux::reclaimInputFocus() {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window win = 0;
    if (!x11Handles(m_window, display, win)) return;
    const auto snap = XInputFocus::query(display, win);
    if (!XInputFocus::known(snap) || XInputFocus::isAestra(snap)) return;
    XInputFocus::reclaim(display, win);
    if (InputTrace::enabled()) InputTrace::log("focus RECLAIMED by request (panel closed) | was " + XInputFocus::describe(snap));
#endif
}

void PlatformWindowLinux::releaseKeysHeardElsewhere() {
#if defined(SDL_VIDEO_DRIVER_X11)
    if (m_keysDown.empty()) return;
    Display* display = nullptr;
    ::Window win = 0;
    // SDL says nothing when the keyboard moves to a window inside its own, so the key-up is missed without a focus loss.
    if (!x11Handles(m_window, display, win) || XInputFocus::anyKeyDown(display) ||
        XInputFocus::isAestra(XInputFocus::query(display, win))) return;
    const auto keys = std::move(m_keysDown);
    m_keysDown.clear();
    if (InputTrace::enabled()) InputTrace::log("keys released while a plugin had the keyboard: " + std::to_string(keys.size()));
    for (const KeyCode key : keys)
        if (m_keyCallback) m_keyCallback(key, false, getCurrentModifiers());
#endif
}

bool PlatformWindowLinux::queryPointer(int& x, int& y, bool& anythingHeld) const {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window win = 0;
    if (!x11Handles(m_window, display, win)) return false;
    ::Window root = 0, child = 0;
    int rootX = 0, rootY = 0, winX = 0, winY = 0;
    unsigned int mask = 0;
    if (!XQueryPointer(display, win, &root, &child, &rootX, &rootY, &winX, &winY, &mask)) return false;
    x = winX;
    y = winY;
    anythingHeld = (mask & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)) != 0 ||
                   XInputFocus::anyKeyDown(display);
    return true;
#else
    (void)x; (void)y; (void)anythingHeld;
    return false;
#endif
}

bool PlatformWindowLinux::inputFocusInsideChild(std::uintptr_t child) const {
#if defined(SDL_VIDEO_DRIVER_X11)
    Display* display = nullptr;
    ::Window win = 0;
    if (!child || !x11Handles(m_window, display, win)) return false;
    const auto snap = XInputFocus::query(display, win);
    return XInputFocus::known(snap) && !XInputFocus::isAestra(snap) &&
           XInputFocus::isWithin(display, snap.window, static_cast<::Window>(child));
#else
    (void)child;
    return false;
#endif
}

void PlatformWindowLinux::collectDrop(const SDL_Event& e) {
    const bool ours = e.drop.windowID == 0 || e.drop.windowID == SDL_GetWindowID(m_window);
    if (e.type == SDL_DROPBEGIN) {
        m_droppedFiles.clear();
        m_dropWaitsForPointer = false;
    } else if (e.type == SDL_DROPFILE && ours && e.drop.file) {
        m_droppedFiles.emplace_back(e.drop.file);
    } else if (e.type == SDL_DROPCOMPLETE && !m_droppedFiles.empty()) {
        int x = 0, y = 0;
        bool buttonDown = false;
        if (queryPointer(x, y, buttonDown))
            deliverDrop(x, y);
        else
            m_dropWaitsForPointer = true;
    }
    if ((e.type == SDL_DROPFILE || e.type == SDL_DROPTEXT) && e.drop.file)
        SDL_free(e.drop.file);
}

void PlatformWindowLinux::deliverDrop(int x, int y) {
    m_dropWaitsForPointer = false;
    const auto files = std::exchange(m_droppedFiles, {});
    if (m_fileDropCallback && !files.empty())
        m_fileDropCallback(files, x, y);
}

} // namespace Aestra
