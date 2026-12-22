#pragma once

// Whether an X11 window is full screen, asked of the window manager rather than remembered, because the desktop's own
// shortcut (F11 on Hyprland) changes it without telling Aestra. Works the same under XWayland.

#include <X11/Xatom.h>
#include <X11/Xlib.h>

namespace Aestra::XFullscreen {

/// A window manager that keeps _NET_WM_STATE. Without one nobody updates it, so it says nothing.
inline bool managed(Display* display) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char* data = nullptr;
    const Atom check = XInternAtom(display, "_NET_SUPPORTING_WM_CHECK", False);
    const int got = XGetWindowProperty(display, DefaultRootWindow(display), check, 0, 1, False, XA_WINDOW, &type, &format,
                                       &count, &left, &data);
    if (data) XFree(data);
    return got == Success && count == 1;
}

inline bool isFullscreen(Display* display, ::Window window) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char* data = nullptr;
    const Atom state = XInternAtom(display, "_NET_WM_STATE", False);
    const Atom fullscreen = XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False);
    bool found = false;
    if (XGetWindowProperty(display, window, state, 0, 64, False, XA_ATOM, &type, &format, &count, &left, &data) == Success &&
        data && format == 32) {
        const auto* atoms = reinterpret_cast<const Atom*>(data);
        for (unsigned long i = 0; i < count; ++i) found = found || atoms[i] == fullscreen;
    }
    if (data) XFree(data);
    return found;
}

/// Asks the window manager directly: SDL ignores a request for what it believes is already so.
inline void request(Display* display, ::Window window, bool fullscreen) {
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = window;
    event.xclient.message_type = XInternAtom(display, "_NET_WM_STATE", False);
    event.xclient.format = 32;
    event.xclient.data.l[0] = fullscreen ? 1 : 0; // _NET_WM_STATE_ADD / _NET_WM_STATE_REMOVE
    event.xclient.data.l[1] = static_cast<long>(XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False));
    event.xclient.data.l[3] = 1; // a normal application
    XSendEvent(display, DefaultRootWindow(display), False, SubstructureNotifyMask | SubstructureRedirectMask, &event);
    XFlush(display);
}

} // namespace Aestra::XFullscreen
