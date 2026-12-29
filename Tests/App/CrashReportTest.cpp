// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What a crash report holds, that it never names the person, and that only sending sends.

#include "App/CrashReport.h"

#include "../../AestraCore/include/AestraJSON.h"
#include "../../AestraLicense/include/HttpTransport.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

using namespace Aestra;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

struct FakeServer final : License::IHttpTransport {
    int answer = 200, calls = 0;
    License::HttpRequest last;
    License::HttpResponse send(const License::HttpRequest& request) override {
        ++calls;
        last = request;
        License::HttpResponse r;
        r.status = answer;
        return r;
    }
};

void testNames() {
    const std::string home = "/home/amina";
    check(withoutPerson("open /home/amina/Songs/a.aes", home) == "open ~/Songs/a.aes", "the home folder");
    check(withoutPerson("/run/media/amina/USB/kick.wav", home) == "/run/media/(you)/USB/kick.wav", "the name in another folder");
    check(withoutPerson("laminate", home) == "laminate", "not inside another word");
    check(withoutPerson("jo joins", "/home/jo") == "jo joins", "a very short name is left in ordinary words");
    check(withoutPerson("nothing", "") == "nothing", "no home folder known");
#ifdef _WIN32
    const std::string windows = "C:\\Users\\Jos\xC3\xA9";
    check(withoutPerson("c:/users/JOS\xC3\x89/Music/a.wav", windows) == "~/Music/a.wav", "Windows: another case, an accent and the other slash");
    check(withoutPerson("D:\\backup\\JOS\xC3\x89\\b.wav", windows) == "D:\\backup\\(you)\\b.wav", "Windows: the name alone, with an accent");
#endif
}

fs::path scratch() {
    const fs::path dir = fs::temp_directory_path() / "aestra-crash-report-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void testReport() {
    const fs::path dir = scratch();
    std::ofstream(dir / "aestra-20261229-100000.crash") << "aestra-crash 1\nversion: 0.0.1\nreason: older\n";
    std::ofstream(dir / "aestra-20261229-110000.crash") << "aestra-crash 1\nversion: 0.9.0-beta.2.2\nreason: SIGSEGV\nmessage: could not read /home/amina/x\nframe: libc.so.6+0x1\nframe: Aestra+0x20\n";
    std::ofstream(dir / "notes.crash") << "mine";
    {
        std::ofstream log(dir / "aestra-20261229-110000.log", std::ios::binary);
        log << "[t] [INFO]  first line of all\n[t] [INFO]  [Computer] System: Linux (Arch Linux)\n[t] [INFO]  [Computer] Memory: 15.5 GB\n";
        for (int i = 0; i < 3000; ++i) log << "[t] [INFO]  line " << i << " /home/amina/Songs/thing.wav\n";
        log << "[t] [WARN]  [PluginHost] Vital (audio.vital.synth) marked crashed: helper is no longer running\nbroken \xFF\x01 bytes\n";
        log << "half a pair \xED\xA0\x80, too long \xE0\x80\x80, past the end \xF4\x90\x80\x80, fine \xE2\x82\xAC\nlast line\n";
    }
    std::ofstream(dir / "aestra-20261229-110000.dmp", std::ios::binary) << "MDMP!";

    const auto crash = findCrash(dir);
    check(crash && crash->filename() == "aestra-20261229-110000.crash", "the newest crash is the one to ask about");
    const CrashReport r = buildCrashReport(*crash, "/home/amina");
    check(r.version == "0.9.0-beta.2.2", "the version that crashed, not this one");
    check(r.where == "Aestra+0x20", "where: " + r.where);
    check(r.system == "Linux (Arch Linux)" && has(r.details, "Memory: 15.5 GB"), "the computer, from the log of that run");
    check(r.plugin == "Vital (audio.vital.synth)", "the plugin that stopped: " + r.plugin);
    check(r.log.size() <= 62 * 1024 && has(r.log, "last line") && !has(r.log, "first line of all"), "the end of the log, " + std::to_string(r.log.size()) + " bytes");
#ifdef _WIN32 // reads such a line in its older encoding first (asUtf8), so other characters stand there: real ones
    check(has(r.log, "half a pair ") && !has(r.log, "\xED\xA0\x80") && !has(r.log, "\xE0\x80\x80") && !has(r.log, "\xF4\x90\x80\x80"), "only real characters are sent");
#else
    check(has(r.log, "half a pair ???, too long ???, past the end ????, fine \xE2\x82\xAC\n"), "only real characters are sent");
#endif
    check(r.dump == "TURNUCE=", "the dump as base64: " + r.dump);
    check(r.id.size() == 32 && r.id.find_first_not_of("0123456789abcdef") == std::string::npos && r.id != buildCrashReport(*crash, "").id, "a new id each time");
    const std::string json = r.toJson(), text = r.toText();
    check(!has(json, "amina") && !has(text, "amina"), "the name is nowhere in what is sent or shown");
    const JSON back = JSON::parse(json);
    check(back["log"].asString() == r.log && back["details"].asString() == r.details, "what is sent reads back the same, odd bytes and all");
    check(has(text, r.log) && has(text, r.details) && has(text, r.where) && has(text, r.plugin) && has(text, "Memory dump"), "what is shown is what is sent");

    FakeServer server;
    check(sendCrashReport(server, "https://example.invalid", r), "sent");
    check(server.calls == 1 && server.last.method == "PUT" && server.last.url == "https://example.invalid/reports/" + r.id && server.last.body == json, "one PUT, to its own address");
    for (const int answer : {0, 302, 429, 503}) {
        server.answer = answer;
        check(!sendCrashReport(server, "https://example.invalid", r), "not sent when the server says " + std::to_string(answer));
    }
    check(findCrash(dir).has_value(), "building and sending delete nothing");
    const fs::path later = dir / "aestra-20261229-120000.crash";
    std::ofstream(later) << "aestra-crash 1\nversion: 0.9.0\nreason: SIGABRT\n"; // this run, while the question was open
    forgetCrashes(*crash);
    check(findCrash(dir) == later, "a crash that came later is kept for the next start");
    forgetCrashes(later);
    check(!findCrash(dir) && !fs::exists(dir / "aestra-20261229-110000.dmp") && !fs::exists(dir / "aestra-20261229-100000.crash"), "forgotten: the crash asked about, the older one and the dump");
    check(fs::exists(dir / "aestra-20261229-110000.log") && fs::exists(dir / "notes.crash"), "the logs and other files stay");
    fs::remove_all(dir);
    check(!findCrash(dir), "no folder, no crash");
}

/// A plugin or a program file can carry the name too, and a long text is cut between two characters.
void testNamesInTheShortLines() {
    const fs::path dir = scratch();
    std::ofstream(dir / "aestra-20261229-110000.crash") << "aestra-crash 1\nversion: 0.9.0\nreason: SIGSEGV\nframe: amina Synth.so+0x20\n";
    std::string longName;
    for (int i = 0; i < 100; ++i) longName += "\xC3\xA9";
    std::ofstream(dir / "aestra-20261229-110000.log", std::ios::binary)
        << "[t] [WARN]  [PluginHost] amina Synth marked crashed: gone\n[t] [INFO]  [Computer] System: x" << longName << "\n";
    const CrashReport r = buildCrashReport(dir / "aestra-20261229-110000.crash", "/home/amina");
    std::ofstream(dir / "aestra-20261229-110000.log", std::ios::app) << "[t] [INFO]  plugin [Computer] System: amina\n";
    check(buildCrashReport(dir / "aestra-20261229-110000.crash", "/home/amina").system == "(you)", "nor through a plugin named like the system line");
    check(!has(r.toJson(), "amina") && r.plugin == "(you) Synth" && r.where == "(you) Synth.so+0x20", "the name is taken out of the plugin and the place: " + r.plugin);
    check(r.system.size() == 119 && r.system == "x" + longName.substr(0, 118), "a long text ends with a whole character, " + std::to_string(r.system.size()) + " bytes");
    fs::remove_all(dir);
}
} // namespace

int main() {
    testNames();
    testNamesInTheShortLines();
    testReport();
    return failures ? 1 : 0;
}
