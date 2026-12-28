// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Paths as text without a throw. On Windows, path::string() narrows through the ANSI code page and throws
// std::system_error for a name that page cannot map (a folder in a script the system locale does not cover), so a
// listing that calls it on a user's files can take the whole dialog down. Display text is UTF-8 everywhere.

#include <filesystem>
#include <string>
#include <system_error>

namespace Aestra::PathText {

/// UTF-8 text for showing a path or one of its parts. Never throws, on any platform.
inline std::string utf8(const std::filesystem::path& p) { return p.u8string(); }

/// The text the app's string-based path plumbing expects: the native narrow form (what path::string() gives, and
/// what path(std::string) reads back), or UTF-8 for a name the narrow form cannot hold. Never throws.
inline std::string nativeOrUtf8(const std::filesystem::path& p) {
    try {
        return p.string();
    } catch (const std::system_error&) {
        return p.u8string();
    }
}

} // namespace Aestra::PathText
