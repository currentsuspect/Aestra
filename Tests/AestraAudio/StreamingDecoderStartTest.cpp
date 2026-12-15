// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// StreamingDecoderStartTest — start() must fail cleanly (false + onError), never throw, for a path no
// filesystem can represent (#1487). The throwing std::filesystem::exists overload escaped as
// std::filesystem::filesystem_error on an overlong name.

#include "IO/StreamingDecoder.h"

#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check(bool condition, const std::string& label) {
    if (condition) {
        std::cout << "PASS: " << label << "\n";
    } else {
        std::cout << "FAIL: " << label << "\n";
        ++g_failures;
    }
}

} // namespace

int main() {
    Aestra::Audio::StreamingDecoder decoder;
    std::string error;
    decoder.setOnError([&error](const std::string& e) { error = e; });

    const std::string overlong(6000, 'x');
    bool threw = false;
    bool started = true;
    try {
        started = decoder.start(overlong + ".wav", 1.0, 10.0);
    } catch (const std::exception& e) {
        threw = true;
        std::cout << "threw: " << e.what() << "\n";
    }
    check(!threw, "an overlong path does not throw out of start()");
    check(!started, "an overlong path does not start a stream");
    check(error.rfind("File not found", 0) == 0, "the failure is reported through onError");

    // An ordinary missing file takes the same clean path.
    error.clear();
    check(!decoder.start("/nonexistent/definitely-missing.wav", 1.0, 10.0) && !error.empty(),
          "a missing file fails cleanly with onError");
    decoder.stop();

    if (g_failures == 0) {
        std::cout << "StreamingDecoderStartTest: all checks passed\n";
        return 0;
    }
    std::cout << g_failures << " check(s) failed\n";
    return 1;
}
