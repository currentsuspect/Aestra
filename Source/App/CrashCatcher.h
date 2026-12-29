// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Writes down where Aestra crashed (tools/crash/CrashRecord.h), so the next start can offer to send it. Nothing is sent
// from here.
//
// Linux: a signal handler that only does what a handler may do. Windows: AestraCrashHelper.exe waits beside Aestra and
// writes the record from outside, because a process whose memory is damaged cannot be trusted to describe itself.
#pragma once

#include <filesystem>

namespace Aestra {
namespace CrashCatcher {

/// Call once, early, from the main thread. A crash after this leaves @p record; on Windows also a memory dump beside it
/// with the extension .dmp. False when crashes will not be written down (macOS, or the helper is missing).
bool install(const std::filesystem::path& record, const char* version);

/// An error that main() caught: Aestra closes in order, but it is a crash to the person using it.
void note(const std::filesystem::path& record, const char* version, const char* message);

} // namespace CrashCatcher
} // namespace Aestra
