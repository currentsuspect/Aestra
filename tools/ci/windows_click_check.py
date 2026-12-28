#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Click the workspace tabs of a finished Windows build with a real mouse at a display scale (Settings > Display >
Scale), and fail when a click does not reach them.

Beta report, 26 Dec 2026: at 125 % Windows took clicks on Timeline and Arsenal as dragging the title bar, so nobody
could leave Audition. A runner at 100 % never shows that. Windows only; standard library only.

    windows_click_check.py --app <folder with Aestra.exe> --scale 125 --out <folder for screenshots>
"""
import argparse
import ctypes
import glob
import os
import shutil
import struct
import subprocess
import sys
import time
import zlib
from ctypes import wintypes

STEPS = [100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500]
WM_NCHITTEST, SW_MAXIMIZE, SRCCOPY = 0x84, 3, 0x00CC0020
MOUSE_MOVE, MOUSE_DOWN, MOUSE_UP = 1, 2, 4
HIT_NAMES = {1: "control", 2: "TITLE BAR"}


def load():
    user, gdi = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("gdi32")
    ptr = ctypes.c_void_p
    user.SetProcessDpiAwarenessContext.argtypes = [ptr]
    user.SendMessageW.argtypes, user.SendMessageW.restype = [ptr, wintypes.UINT, ptr, ptr], ctypes.c_ssize_t
    user.GetDC.argtypes, user.GetDC.restype = [ptr], ptr
    user.ReleaseDC.argtypes = [ptr, ptr]
    for name in ("GetWindowRect", "GetDpiForWindow", "ShowWindow", "SetForegroundWindow", "IsWindowVisible",
                 "GetWindowThreadProcessId"):
        getattr(user, name).argtypes = {
            "GetWindowRect": [ptr, ptr], "ShowWindow": [ptr, ctypes.c_int], "GetWindowThreadProcessId": [ptr, ptr],
        }.get(name, [ptr])
    user.mouse_event.argtypes = [wintypes.DWORD, ctypes.c_int, ctypes.c_int, wintypes.DWORD, ptr]
    user.GetCursorInfo.argtypes = [ptr]
    user.GetIconInfo.argtypes = [ptr, ptr]
    user.LoadCursorW.argtypes, user.LoadCursorW.restype = [ptr, ptr], ptr
    user.DrawIconEx.argtypes = [ptr, ctypes.c_int, ctypes.c_int, ptr, ctypes.c_int, ctypes.c_int, wintypes.UINT, ptr, wintypes.UINT]
    gdi.CreateCompatibleDC.argtypes, gdi.CreateCompatibleDC.restype = [ptr], ptr
    gdi.CreateCompatibleBitmap.argtypes, gdi.CreateCompatibleBitmap.restype = [ptr, ctypes.c_int, ctypes.c_int], ptr
    gdi.SelectObject.argtypes, gdi.SelectObject.restype = [ptr, ptr], ptr
    gdi.BitBlt.argtypes = [ptr] + [ctypes.c_int] * 4 + [ptr, ctypes.c_int, ctypes.c_int, wintypes.DWORD]
    gdi.GetDIBits.argtypes = [ptr, ptr, wintypes.UINT, wintypes.UINT, ptr, ptr, wintypes.UINT]
    gdi.DeleteObject.argtypes, gdi.DeleteDC.argtypes = [ptr], [ptr]
    return user, gdi


def set_scale(user, percent):
    """The call Settings itself makes. A path entry is 72 bytes and starts with the source's adapter id and id."""
    paths, modes = wintypes.UINT(), wintypes.UINT()
    if rc := user.GetDisplayConfigBufferSizes(2, ctypes.byref(paths), ctypes.byref(modes)):
        return rc
    path_buf, mode_buf = ctypes.create_string_buffer(paths.value * 72), ctypes.create_string_buffer(modes.value * 64)
    if rc := user.QueryDisplayConfig(2, ctypes.byref(paths), path_buf, ctypes.byref(modes), mode_buf, None):
        return rc
    source = path_buf.raw[:12]
    get = ctypes.create_string_buffer(struct.pack("<iI", -3, 32) + source + bytes(12), 32)
    if rc := user.DisplayConfigGetDeviceInfo(get):
        return rc
    lowest = struct.unpack_from("<i", get.raw, 20)[0]  # 100 %, counted in steps from the recommended scale
    put = ctypes.create_string_buffer(struct.pack("<iI", -4, 24) + source + struct.pack("<i", STEPS.index(percent) + lowest), 24)
    return user.DisplayConfigSetDeviceInfo(put)


def set_resolution(user, width, height):
    mode = ctypes.create_string_buffer(220)  # DEVMODEW: dmSize at 68, dmFields at 72, width at 172, height at 176
    struct.pack_into("<H", mode, 68, 220)
    struct.pack_into("<I", mode, 72, 0x180000)
    struct.pack_into("<II", mode, 172, width, height)
    return user.ChangeDisplaySettingsW(mode, 0)


def pointer(user):
    """The pointer Windows shows: (handle, x, y), or None when it is hidden."""
    info = ctypes.create_string_buffer(struct.pack("<IIQii", 24, 0, 0, 0, 0), 24)  # CURSORINFO
    if not user.GetCursorInfo(info):
        raise RuntimeError("Windows does not say which pointer it shows")
    _, flags, handle, x, y = struct.unpack("<IIQii", info.raw)
    return (handle, x, y) if flags == 1 and handle else None


def is_stock(user, handle):
    """One of Windows' own pointers (arrow, text, wait, cross, sizes, no, hand, starting), not a picture of Aestra's."""
    return handle in [user.LoadCursorW(None, i) for i in (32512, 32513, 32514, 32515, *range(32642, 32647), 32648, 32649, 32650)]


class Screen:
    def __init__(self, user, gdi, out):
        self.user, self.gdi, self.out, self.count, self.last = user, gdi, out, 0, None

    def shot(self, what):
        """Saves a screenshot; returns how much of the upper half changed since the one before (0..1)."""
        width, height = self.user.GetSystemMetrics(0), self.user.GetSystemMetrics(1)
        screen = self.user.GetDC(None)
        memory = self.gdi.CreateCompatibleDC(screen)
        bitmap = self.gdi.CreateCompatibleBitmap(screen, width, height)
        old = self.gdi.SelectObject(memory, bitmap)
        self.gdi.BitBlt(memory, 0, 0, width, height, screen, 0, 0, SRCCOPY)
        self.draw_pointer(memory)  # a copy of the screen has none
        self.gdi.SelectObject(memory, old)
        header = struct.pack("<IiiHHIIiiII", 40, width, -height, 1, 32, 0, 0, 0, 0, 0, 0)
        pixels = ctypes.create_string_buffer(width * height * 4)
        rows = self.gdi.GetDIBits(memory, bitmap, 0, height, pixels, ctypes.create_string_buffer(header, 44), 0)
        self.gdi.DeleteObject(bitmap)
        self.gdi.DeleteDC(memory)
        self.user.ReleaseDC(None, screen)
        if rows != height:
            raise RuntimeError("the screen could not be read")
        bgra, stride = pixels.raw, width * 4
        rgb = bytearray(width * height * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = bgra[2::4], bgra[1::4], bgra[0::4]
        self.count += 1
        write_png(os.path.join(self.out, f"{self.count:02d}-{what}.png"), width, height, bytes(rgb))
        now = [bgra[y * stride + x * 4:y * stride + x * 4 + 3] for y in range(40, height // 2, 16) for x in range(0, width, 16)]
        changed = sum(a != b for a, b in zip(now, self.last)) / len(now) if self.last else 0.0
        self.last = now
        return changed


    def draw_pointer(self, dc):
        if shown := pointer(self.user):
            handle, x, y = shown
            icon = ctypes.create_string_buffer(32)  # ICONINFO: the point at 4 and 8, two bitmaps at 16 and 24
            if self.user.GetIconInfo(handle, icon):
                hot_x, hot_y, mask, colour = struct.unpack_from("<II4xQQ", icon.raw, 4)
                self.user.DrawIconEx(dc, x - hot_x, y - hot_y, handle, 0, 0, 0, None, 3)
                for bitmap in filter(None, (mask, colour)):
                    self.gdi.DeleteObject(bitmap)


def write_png(path, width, height, rgb):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    lines = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(lines, 6)) + chunk(b"IEND", b""))


def main_window(user, pid):
    """The process's largest visible window (a splash or helper window is smaller)."""
    found = []

    def visit(hwnd, _):
        owner, rect = wintypes.DWORD(), wintypes.RECT()
        user.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user.IsWindowVisible(hwnd) and user.GetWindowRect(hwnd, ctypes.byref(rect)):
            found.append(((rect.right - rect.left) * (rect.bottom - rect.top), hwnd))
        return True
    user.EnumWindows(ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)(visit), None)
    return max(found)[1] if found and max(found)[0] > 400 * 300 else None


def check(user, screen, app, hwnd, scale):
    failures = []

    def hit(x, y):
        return user.SendMessageW(hwnd, WM_NCHITTEST, None, (y & 0xFFFF) << 16 | (x & 0xFFFF))

    def click(x, y):
        user.SetCursorPos(x - 4, y)
        time.sleep(0.15)
        user.SetCursorPos(x, y)
        time.sleep(0.25)
        user.mouse_event(MOUSE_DOWN, 0, 0, 0, None)
        time.sleep(0.09)
        user.mouse_event(MOUSE_UP, 0, 0, 0, None)
        time.sleep(2)

    user.SetForegroundWindow(hwnd)
    user.ShowWindow(hwnd, SW_MAXIMIZE)
    time.sleep(3)
    dpi = user.GetDpiForWindow(hwnd)
    if dpi != 96 * scale // 100:
        return [f"the window is at {dpi} dpi, not at {scale} %"]
    rect = wintypes.RECT()
    user.GetWindowRect(hwnd, ctypes.byref(rect))
    cx, cy = (rect.left + rect.right) // 2, (rect.top + rect.bottom) // 2
    screen.shot("opened")
    click(cx - 12, cy + 69)  # the welcome: "Skip, set me up with the usual"
    click(cx + 160, cy + 130)  # then "Start"
    screen.shot("welcomed")
    y = rect.top + 16
    for tab, name in ((2, "audition"), (1, "timeline"), (2, "audition"), (0, "arsenal"), (1, "timeline")):
        x = cx + (tab - 1) * 103
        answer = hit(x, y)
        click(x, y)
        changed = screen.shot(name)
        print(f"{name:9s} at {x},{y}: Windows says {HIT_NAMES.get(answer, answer)}, {changed:.0%} of the view changed")
        if answer != 1:
            failures.append(f"{name}: the click goes to the title bar")
        if changed < 0.02:
            failures.append(f"{name}: nothing changed on screen")
    # Windows moves the pointer, with Aestra's picture: the arrow over a tab, the resize arrows on the sound browser's edge.
    seen = []
    for where, px, py in (("a tab", cx, y), ("the edge", rect.left + 260, cy)):
        user.SetCursorPos(px - 4, py)
        time.sleep(0.2)
        user.SetCursorPos(px, py)
        user.mouse_event(MOUSE_MOVE, 1, 0, 0, None)  # Windows shows no pointer on a runner until the mouse itself moves
        time.sleep(1)
        shown = pointer(user)
        screen.shot("pointer-over-" + where.split()[-1])
        if not shown:
            failures.append(f"no pointer over {where}")
        elif is_stock(user, shown[0]):
            failures.append(f"over {where} it is Windows' own pointer, not Aestra's")
        else:
            seen.append(shown[0])
        print(f"pointer over {where}: {'none' if not shown else 'stock' if is_stock(user, shown[0]) else 'Aestra picture'}")
    if len(seen) == 2 and seen[0] == seen[1]:
        failures.append("the edge of the sound browser has the same pointer as a tab")
    # Close, maximize, minimize: 34 px wide, 38 px apart, from 8 px off the right edge.
    for i, name in enumerate(("close", "maximize", "minimize")):
        if hit(rect.right - 25 - 38 * i, y) != 1:
            failures.append(f"{name}: the click goes to the title bar")
    if app.poll() is not None:
        failures.append("Aestra stopped by itself")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app", required=True)
    parser.add_argument("--scale", type=int, default=125, choices=STEPS)
    parser.add_argument("--out", default="click-check")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("this check drives a Windows desktop")
    os.makedirs(args.out, exist_ok=True)
    folder = os.path.abspath(args.app)
    user, gdi = load()
    user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    if rc := set_resolution(user, 1920, 1080):
        print(f"the resolution stays as it is ({rc})")
    time.sleep(2)
    if rc := set_scale(user, args.scale):
        print(f"::error::could not set the display scale ({rc})")
        return 1
    time.sleep(3)
    app = subprocess.Popen([os.path.join(folder, "Aestra.exe")], cwd=folder, env={**os.environ, "GALLIUM_DRIVER": "llvmpipe"})
    try:
        hwnd = None
        for _ in range(40):
            time.sleep(1)
            if hwnd := main_window(user, app.pid):
                break
        time.sleep(15)
        hwnd = main_window(user, app.pid) or hwnd
        failures = check(user, Screen(user, gdi, args.out), app, hwnd, args.scale) if hwnd else ["Aestra opened no window"]
    finally:
        app.kill()
        for log in glob.glob(os.path.join(os.environ["LOCALAPPDATA"], "Aestra", "logs", "aestra-*.log")):
            shutil.copy(log, args.out)
    for failure in failures:
        print(f"::error::at {args.scale} %: {failure}")
    if not failures:
        print(f"Every tab and window button gets its clicks at {args.scale} %.")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
