// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace Aestra {

/// The sound files Aestra opens, in one place: a row that takes .ogg but not .opus, or .aiff but not .aif, came from
/// each place having its own list.
struct AudioFileTypes {
    /// Opened by Aestra itself on every system.
    static constexpr std::array<std::string_view, 10> kEverywhere{".wav", ".wave", ".flac", ".mp3", ".ogg", ".oga", ".opus", ".aif", ".aiff", ".aifc"};
    /// Opened by Windows' own decoder, so only there.
    static constexpr std::array<std::string_view, 4> kWindowsOnly{".m4a", ".mp4", ".aac", ".wma"};

    /// For a system file dialog.
#ifdef _WIN32
    static constexpr char kDialog[] = "Audio\0*.wav;*.flac;*.mp3;*.ogg;*.oga;*.opus;*.aif;*.aiff;*.aifc;*.m4a;*.aac\0All Files\0*.*\0";
#else
    static constexpr char kDialog[] = "Audio\0*.wav;*.flac;*.mp3;*.ogg;*.oga;*.opus;*.aif;*.aiff;*.aifc\0All Files\0*.*\0";
#endif
    static std::string dialogFilter() { return std::string(kDialog, sizeof(kDialog) - 1); }

    /// A sound this computer can open, by the ending of @p name (a file name or a whole path; capitals count too).
    static bool opensHere(std::string_view name) {
#ifdef _WIN32
        return isOneOf(kEverywhere, name) || isOneOf(kWindowsOnly, name);
#else
        return isOneOf(kEverywhere, name);
#endif
    }
    /// A sound on some computer: a song made on Windows can name an .m4a.
    static bool isSound(std::string_view name) { return isOneOf(kEverywhere, name) || isOneOf(kWindowsOnly, name); }
    static bool isNotes(std::string_view name) { return isOneOf(std::array<std::string_view, 2>{".mid", ".midi"}, name); }

private:
    template <size_t N> static bool isOneOf(const std::array<std::string_view, N>& endings, std::string_view name) {
        const size_t dot = name.find_last_of("./\\");
        if (dot == std::string_view::npos || name[dot] != '.') return false;
        std::string ending(name.substr(dot));
        for (char& c : ending) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return std::find(endings.begin(), endings.end(), ending) != endings.end();
    }
};

} // namespace Aestra
