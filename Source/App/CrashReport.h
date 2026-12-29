// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What Aestra offers to send after a crash: built from what CrashCatcher and that run's log left behind. Built and shown
// first; sending is a separate step that only the person's own click reaches.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace Aestra {
namespace License { class IHttpTransport; }

/// The text without the person: their home folder becomes "~" and their account name "(you)", however they are written.
std::string withoutPerson(std::string text, const std::string& home);

struct CrashReport {
    std::string id; ///< made up here, says nothing about the computer; sending twice stores it once
    std::string version, platform, system, where, plugin, details, log;
    std::string dump; ///< base64 of the Windows memory dump: the threads and their stacks. Empty elsewhere

    std::string toJson() const; ///< what is sent, exactly
    std::string toText() const; ///< the same for reading; the dump as one line that says what it is
};

/// The newest crash written down in @p logs, if any.
std::optional<std::filesystem::path> findCrash(const std::filesystem::path& logs);

/// @p home as the system writes it; may be empty.
CrashReport buildCrashReport(const std::filesystem::path& record, const std::string& home);

/// The crash asked about and any older ones go, with their dumps. A newer one (this run, while the question was open) is for
/// the next start. The logs stay: they are the person's own.
void forgetCrashes(const std::filesystem::path& upTo);

/// Blocks for up to 30 s; not for the main thread. True when the server has it.
bool sendCrashReport(License::IHttpTransport& transport, const std::string& baseUrl, const CrashReport& report);

} // namespace Aestra
