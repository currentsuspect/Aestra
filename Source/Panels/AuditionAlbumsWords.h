// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <string>
#include <vector>

namespace Aestra {

/// The words on the album pages, shared by the page and its drawing.
namespace AlbumsWords {

inline constexpr int kFilterCount = 5;
inline const std::vector<std::string>& filters() {
    static const std::vector<std::string> k{"All", "Albums", "EPs", "Singles", "Tapes"}; // in Albums::Filter order
    return k;
}
inline constexpr int kKindCount = 5;
inline constexpr const char* kKinds[kKindCount] = {"album", "ep", "mixtape", "beat tape", "single"};

inline std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline std::string songs(size_t n) { return std::to_string(n) + (n == 1 ? " song" : " songs"); }
/// "a", "a and b", "a, b and 3 more"
inline std::string list(const std::vector<std::string>& names) {
    if (names.empty()) return {};
    if (names.size() == 1) return names[0];
    if (names.size() == 2) return names[0] + " and " + names[1];
    return names[0] + ", " + names[1] + " and " + std::to_string(names.size() - 2) + " more";
}

} // namespace AlbumsWords
} // namespace Aestra
