// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A plugin that ends its process the moment it is loaded (PluginScanCrashTest). It leaves a file behind first, at
// AESTRA_TEST_CRASH_MARK, so the test knows that it was loaded, by whichever process.
#include <cstdio>
#include <cstdlib>

namespace {
struct Boom {
    Boom() {
        if (const char* mark = std::getenv("AESTRA_TEST_CRASH_MARK")) {
            if (std::FILE* f = std::fopen(mark, "w")) std::fclose(f);
            std::_Exit(3); // only for the test: a build tool that opens this file is left alone
        }
    }
} g_boom;
} // namespace
