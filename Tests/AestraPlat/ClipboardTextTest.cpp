// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Copying text on Windows (review, #1722): any letter arrives, and a copy that did not happen says so and costs nothing.
#include "AestraPlatform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <iostream>
#include <string>
#include <thread>

int main() {
    using namespace Aestra;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        std::cout << (ok ? "PASS: " : "FAIL: ") << label << std::endl;
        failures += ok ? 0 : 1;
    };
    if (!Platform::initialize()) {
        std::cout << "FAIL: the platform did not start" << std::endl;
        return 1;
    }
    const auto* utils = Platform::getUtils();
    const std::string first = "Caf\xC3\xA9 \xE2\x99\xAB\nSound: WASAPI Shared";
    check(utils->setClipboardText(first), "text is copied");
    check(utils->getClipboardText() == first, "and comes back as it was, with every letter and line");
    check(utils->setClipboardText("second") && utils->getClipboardText() == "second", "the next copy takes its place");

    std::atomic<int> stage{0};
    std::thread other([&stage] { // another program, with the clipboard open
        const HWND window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        stage = OpenClipboard(window) ? 1 : -1;
        while (stage == 1) Sleep(5);
        CloseClipboard();
        DestroyWindow(window);
    });
    while (stage == 0) Sleep(1);
    check(stage == 1, "premise: another program has the clipboard open");
    check(!utils->setClipboardText("third"), "a copy that cannot happen says so");
    stage = 2;
    other.join();
    check(utils->getClipboardText() == "second", "and what was there is still there");
    check(utils->setClipboardText("third") && utils->getClipboardText() == "third", "then copying works again");

    Platform::shutdown();
    return failures == 0 ? 0 : 1;
}
