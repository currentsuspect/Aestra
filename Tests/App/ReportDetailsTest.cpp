// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The text people paste into a bug report: every line is there, and what is not known says so.
#include "App/ReportDetails.h"

#include <iostream>

int main() {
    using namespace Aestra;
    int failures = 0;
    const auto check = [&](const std::string& got, const std::string& want, const char* label) {
        std::cout << (got == want ? "PASS: " : "FAIL: ") << label << "\n";
        if (got != want) { std::cout << "got:\n" << got << "want:\n" << want; ++failures; }
    };
    ReportDetails d;
    d.version = "0.9.0-beta.2";
    d.system = "Windows 11 (build 22631)";
    d.processors = 4;
    d.memoryBytes = 8469549056ull; // an "8 GB" PC, less what the hardware keeps
    d.windowWidth = 1920;
    d.windowHeight = 1032;
    d.scale = 1.25f;
    d.graphics = "Intel(R) HD Graphics 4000, OpenGL 4.0";
    d.sound = "WASAPI Shared";
    d.sampleRate = 48000;
    d.bufferFrames = 480;
    d.outputs = 2;
    d.inputs = 1;
    check(toText(d),
          "Aestra: 0.9.0-beta.2\nSystem: Windows 11 (build 22631)\nProcessor threads: 4\nMemory: 7.9 GB\n"
          "Graphics: Intel(R) HD Graphics 4000, OpenGL 4.0\nWindow: 1920 x 1032, display scale 125%\n"
          "Sound: WASAPI Shared, 48000 Hz, 480 samples\nSound devices: 2 to play on, 1 to record from\n", "a computer with sound");
    d.soundStarting = true;
    check(toText(d).substr(toText(d).find("Sound")), "Sound: still starting\n", "asked before the sound is up");
    check(toText(ReportDetails{}),
          "Aestra: unknown\nSystem: unknown\nProcessor threads: unknown\nMemory: unknown\nGraphics: unknown\n"
          "Window: 0 x 0, display scale 100%\nSound: none\nSound devices: 0 to play on, 0 to record from\n", "nothing known");
    return failures == 0 ? 0 : 1;
}
