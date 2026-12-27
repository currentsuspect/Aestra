// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SecSystemCurl — on Linux, Aestra runs without libcurl and uses the system's copy when there is one.
//
// 0.9.0-beta.1 for Linux could not go online at all: its build had no libcurl and said nothing. It is now loaded when first
// needed. A missing or wrong library must read as "not there", never as a crash.
#include "SystemCurl.h"

#include <iostream>

using Aestra::License::SystemCurl;

int main() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char* what) {
        std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
        if (!ok) ++failures;
    };
    check(!SystemCurl::load({"libaestra-no-such-library.so.4"}).loaded, "a library that is not there is not loaded");
    const SystemCurl wrong = SystemCurl::load({"libm.so.6"});
    check(!wrong.loaded && !wrong.easyInit, "a library without curl's functions is refused");
    if (!SystemCurl::get().loaded) {
        std::cout << "SKIP: this computer has no libcurl\n";
        return failures ? 1 : 77;
    }
    check(SystemCurl::load({"libaestra-no-such-library.so.4", "libcurl.so.4", "libcurl-gnutls.so.4"}).loaded,
          "the next name is tried when the first is missing");
    CURL* handle = curl_easy_init();
    check(handle != nullptr, "the system's libcurl answers");
    if (handle) curl_easy_cleanup(handle);
    return failures ? 1 : 0;
}
