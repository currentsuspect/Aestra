// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Windows only: the page of memory Aestra and AestraCrashHelper.exe share. Aestra fills it in as it crashes.
#pragma once

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iterator>

namespace Aestra {

/// Not a fault but a decision: abort(), an exception nobody caught, a broken call into the C library.
inline constexpr DWORD kEndedOnPurpose = 0xE0AE57A1;

struct CrashHandover {
    uint32_t thread;    ///< the one that crashed
    uint32_t unused;
    uint64_t exception; ///< its EXCEPTION_POINTERS, an address in Aestra's memory
    char message[256];
    char version[64];
};

} // namespace Aestra
#endif
