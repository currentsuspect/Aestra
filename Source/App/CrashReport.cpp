// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "CrashReport.h"

#include "../../AestraCore/include/AestraJSON.h"
#include "../../AestraCore/include/OldText.h"
#include "../../AestraLicense/include/HttpTransport.h"
#include "../../tools/crash/CrashRecord.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <deque>
#include <fstream>
#include <random>
#include <sstream>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace Aestra {
namespace {

// The server takes 4 MB and refuses longer fields (tools/update/worker/src/reports.mjs).
constexpr size_t kMaxLogBytes = 60 * 1024;
constexpr size_t kMaxDetails = 8 * 1024 - 1;
constexpr uintmax_t kMaxDumpBytes = 2 * 1024 * 1024;

#ifdef _WIN32
std::wstring wide(const std::string& text) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
    return out;
}
std::string narrow(const std::wstring& text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}
/// Windows' own idea of the same name: \xC9 and \xE9 are one folder, and so are \ and /.
void replaceAll(std::string& text, const std::string& what, const std::string& with, bool wholeWord) {
    std::wstring in = wide(text), compare = in, find = wide(what);
    const std::wstring put = wide(with);
    std::replace(compare.begin(), compare.end(), L'/', L'\\');
    std::replace(find.begin(), find.end(), L'/', L'\\');
    std::wstring out;
    size_t from = 0;
    for (size_t look = 0; look < compare.size();) {
        const int at = FindStringOrdinal(FIND_FROMSTART, compare.data() + look, static_cast<int>(compare.size() - look), find.data(), static_cast<int>(find.size()), TRUE);
        if (at < 0) break;
        const size_t hit = look + static_cast<size_t>(at), end = hit + find.size();
        look = hit + 1;
        if (wholeWord && ((hit > 0 && IsCharAlphaNumericW(compare[hit - 1])) || (end < compare.size() && IsCharAlphaNumericW(compare[end])))) continue;
        out.append(in, from, hit - from).append(put);
        from = look = end;
    }
    text = narrow(out.append(in, from, std::wstring::npos));
}
#else
void replaceAll(std::string& text, const std::string& what, const std::string& with, bool wholeWord) {
    const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80; };
    for (size_t at = 0; (at = text.find(what, at)) != std::string::npos;) {
        const size_t end = at + what.size();
        if (wholeWord && ((at > 0 && letter(text[at - 1])) || (end < text.size() && letter(text[end])))) {
            ++at;
            continue;
        }
        text.replace(at, what.size(), with);
        at += with.size();
    }
}
#endif

/// What is not text would be refused by the server or break the JSON: control characters go, broken UTF-8 becomes "?".
std::string onlyText(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        const auto c = static_cast<unsigned char>(in[i]);
        size_t length = c < 0x80 ? 1 : (c >= 0xC2 && c < 0xE0) ? 2 : (c >= 0xE0 && c < 0xF0) ? 3 : (c >= 0xF0 && c < 0xF5) ? 4 : 0;
        for (size_t k = 1; k < length; ++k)
            if (i + k >= in.size() || (static_cast<unsigned char>(in[i + k]) & 0xC0) != 0x80) length = 0;
        if (length >= 3) { // right in shape, but too long a way to write it, half of a pair, or past the last character there is
            const auto second = static_cast<unsigned char>(in[i + 1]);
            if ((c == 0xE0 && second < 0xA0) || (c == 0xED && second > 0x9F) || (c == 0xF0 && second < 0x90) || (c == 0xF4 && second > 0x8F)) length = 0;
        }
        if (length == 0) { out += '?'; ++i; continue; }
        if (length > 1 || c >= 0x20 || c == '\n' || c == '\t') out.append(in, i, length);
        i += length;
    }
    return out;
}

std::string base64(const std::string& bytes) {
    static const char* const letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t i = 0; i < bytes.size(); i += 3) {
        uint32_t three = static_cast<unsigned char>(bytes[i]) << 16;
        if (i + 1 < bytes.size()) three |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[i + 1])) << 8;
        if (i + 2 < bytes.size()) three |= static_cast<unsigned char>(bytes[i + 2]);
        out += letters[three >> 18 & 63];
        out += letters[three >> 12 & 63];
        out += i + 1 < bytes.size() ? letters[three >> 6 & 63] : '=';
        out += i + 2 < bytes.size() ? letters[three & 63] : '=';
    }
    return out;
}

std::string newId() {
    std::random_device random;
    std::string id;
    for (int i = 0; i < 4; ++i) {
        char part[9];
        std::snprintf(part, sizeof(part), "%08x", static_cast<unsigned>(random()));
        id += part;
    }
    return id;
}

bool isCrashRecord(const fs::path& path) { return path.extension() == ".crash" && path.filename().string().rfind("aestra-", 0) == 0; }

/// At most @p max bytes, and no character cut in half.
std::string cut(const std::string& text, size_t max) {
    if (text.size() <= max) return text;
    size_t end = max;
    while (end > 0 && max - end < 3 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    return text.substr(0, end);
}

} // namespace

std::string withoutPerson(std::string text, const std::string& home) {
    if (home.size() < 2) return text;
    replaceAll(text, home, "~", false);
    // Also elsewhere, such as /run/media/amina/USB. A name of one or two letters would hit ordinary words.
    const std::string name = CrashText::fileName(home);
    if (name.size() >= 3) replaceAll(text, name, "(you)", true);
    return text;
}

std::optional<fs::path> findCrash(const fs::path& logs) {
    std::optional<fs::path> newest;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(logs, ec))
        if (isCrashRecord(entry.path()) && (!newest || entry.path().filename() > newest->filename())) newest = entry.path();
    return newest;
}

void forgetCrashes(const fs::path& upTo) {
    std::error_code ec;
    std::vector<fs::path> gone;
    for (const auto& entry : fs::directory_iterator(upTo.parent_path(), ec))
        if (isCrashRecord(entry.path()) && entry.path().filename() <= upTo.filename()) gone.push_back(entry.path());
    for (fs::path path : gone) {
        fs::remove(path, ec);
        fs::remove(path.replace_extension(".dmp"), ec);
    }
}

CrashReport buildCrashReport(const fs::path& recordPath, const std::string& home) {
    CrashReport report;
    report.id = newId();
#if defined(_WIN32)
    report.platform = "windows-x64";
#elif defined(__APPLE__)
    report.platform = "macos-arm64";
#else
    report.platform = "linux-x64";
#endif
    std::ifstream recordFile(recordPath);
    const CrashRecord record = readCrashRecord(recordFile);
    report.version = record.version;
    report.where = cut(onlyText(withoutPerson(whereItCrashed(record), home)), 200);

    std::ostringstream details;
    details << "Reason: " << (record.reason.empty() ? "unknown" : record.reason) << "\n";
    if (!record.message.empty()) details << "Message: " << record.message << "\n";
    for (const std::string& frame : record.frames) details << "  at " << frame << "\n";

    // The log of the run that crashed, not of this one. Its "[Computer]" lines are the details a bug report needs.
    std::ifstream logFile(fs::path(recordPath).replace_extension(".log"));
    std::deque<std::string> tail;
    size_t tailBytes = 0;
    for (std::string line; std::getline(logFile, line);) {
        line = cut(line, 2000);
        line = asUtf8(std::move(line)); // some lines are in Windows' older encoding: a name with an accent would be missed
        constexpr const char* kComputer = "[Computer] ";
        if (const size_t at = line.find(kComputer); at != std::string::npos) {
            const std::string fact = line.substr(at + std::char_traits<char>::length(kComputer));
            details << fact << "\n";
            if (fact.rfind("System: ", 0) == 0) report.system = cut(onlyText(withoutPerson(fact.substr(8), home)), 120);
        }
        // The last plugin that went down in that run may have nothing to do with it, but it is the first thing to ask.
        const size_t host = line.find("[PluginHost] "), crashed = line.find(" marked crashed");
        if (host != std::string::npos && crashed != std::string::npos && crashed > host) report.plugin = cut(onlyText(withoutPerson(line.substr(host + 13, crashed - host - 13), home)), 120);
        tailBytes += line.size() + 1;
        tail.push_back(std::move(line));
        while (tailBytes > kMaxLogBytes) {
            tailBytes -= tail.front().size() + 1;
            tail.pop_front();
        }
    }
    std::string log;
    for (const std::string& line : tail) log += line + "\n";
    report.log = onlyText(withoutPerson(log, home));
    report.details = onlyText(cut(withoutPerson(details.str(), home), kMaxDetails));

    const fs::path dump = fs::path(recordPath).replace_extension(".dmp");
    std::error_code ec;
    if (const auto size = fs::file_size(dump, ec); !ec && size > 0 && size <= kMaxDumpBytes) {
        std::ifstream in(dump, std::ios::binary);
        std::ostringstream bytes;
        bytes << in.rdbuf();
        report.dump = base64(bytes.str());
    }
    return report;
}

std::string CrashReport::toJson() const {
    JSON doc = JSON::object();
    doc["version"] = version;
    doc["platform"] = platform;
    doc["system"] = system;
    doc["where"] = where;
    doc["plugin"] = plugin;
    doc["details"] = details;
    doc["log"] = log;
    doc["dump"] = dump;
    return doc.toString();
}

std::string CrashReport::toText() const {
    std::string text = "Aestra " + version + " (" + platform + ")\n";
    if (!where.empty()) text += "Closed in: " + where + "\n";
    if (!plugin.empty()) text += "Plugin that stopped in the same session: " + plugin + "\n";
    text += details;
    if (!dump.empty()) text += "Memory dump: " + std::to_string(dump.size() * 3 / 4 / 1024) + " KB, what each part of Aestra was doing\n";
    return text + "\nThe end of the log:\n" + log;
}

bool sendCrashReport(License::IHttpTransport& transport, const std::string& baseUrl, const CrashReport& report) {
    License::HttpRequest request;
    request.method = "PUT";
    request.url = baseUrl + "/reports/" + report.id;
    request.headers["Content-Type"] = "application/json";
    request.body = report.toJson();
    request.timeoutMs = 30000;
    request.followRedirects = false;
    return transport.send(request).status == 200;
}

} // namespace Aestra
