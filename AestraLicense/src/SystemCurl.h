// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// libcurl on Linux, loaded the first time Aestra goes online. Linking it would stop Aestra from starting at all on a
// computer without it, and bundling it would bring its own TLS library and certificate paths, which differ between
// distributions. Loaded this way, the system's own copy is used, and without one only the online parts are missing.
// Include after <curl/curl.h>. The macros below send the ordinary calls to the loaded library.

#include <curl/curl.h>
#include <dlfcn.h>

#include <initializer_list>

namespace Aestra {
namespace License {

struct SystemCurl {
    decltype(&::curl_global_init) globalInit = nullptr;
    decltype(&::curl_easy_init) easyInit = nullptr;
    decltype(&::curl_easy_setopt) easySetopt = nullptr;
    decltype(&::curl_easy_getinfo) easyGetinfo = nullptr;
    decltype(&::curl_easy_perform) easyPerform = nullptr;
    decltype(&::curl_easy_cleanup) easyCleanup = nullptr;
    decltype(&::curl_slist_append) slistAppend = nullptr;
    decltype(&::curl_slist_free_all) slistFreeAll = nullptr;
    bool loaded = false;

    /// Loads the first of @p names that has every function. Never unloaded: libcurl's TLS library leaves threads and
    /// exit handlers behind.
    static SystemCurl load(std::initializer_list<const char*> names) {
        for (const char* name : names) {
            void* library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (!library) continue;
            SystemCurl curl;
            curl.loaded = find(library, "curl_global_init", curl.globalInit) &&
                          find(library, "curl_easy_init", curl.easyInit) &&
                          find(library, "curl_easy_setopt", curl.easySetopt) &&
                          find(library, "curl_easy_getinfo", curl.easyGetinfo) &&
                          find(library, "curl_easy_perform", curl.easyPerform) &&
                          find(library, "curl_easy_cleanup", curl.easyCleanup) &&
                          find(library, "curl_slist_append", curl.slistAppend) &&
                          find(library, "curl_slist_free_all", curl.slistFreeAll);
            if (curl.loaded) return curl;
        }
        return {};
    }

    /// The one Aestra uses. Debian and Ubuntu may have only the GnuTLS build, which answers the same calls.
    static const SystemCurl& get() {
        static const SystemCurl curl = load({"libcurl.so.4", "libcurl-gnutls.so.4"});
        return curl;
    }

private:
    template <typename Function>
    static bool find(void* library, const char* name, Function& function) {
        function = reinterpret_cast<Function>(dlsym(library, name));
        return function != nullptr;
    }
};

} // namespace License
} // namespace Aestra

#undef curl_easy_setopt
#undef curl_easy_getinfo
#define curl_global_init(...) ::Aestra::License::SystemCurl::get().globalInit(__VA_ARGS__)
#define curl_easy_init() ::Aestra::License::SystemCurl::get().easyInit()
#define curl_easy_setopt(...) ::Aestra::License::SystemCurl::get().easySetopt(__VA_ARGS__)
#define curl_easy_getinfo(...) ::Aestra::License::SystemCurl::get().easyGetinfo(__VA_ARGS__)
#define curl_easy_perform(...) ::Aestra::License::SystemCurl::get().easyPerform(__VA_ARGS__)
#define curl_easy_cleanup(...) ::Aestra::License::SystemCurl::get().easyCleanup(__VA_ARGS__)
#define curl_slist_append(...) ::Aestra::License::SystemCurl::get().slistAppend(__VA_ARGS__)
#define curl_slist_free_all(...) ::Aestra::License::SystemCurl::get().slistFreeAll(__VA_ARGS__)
