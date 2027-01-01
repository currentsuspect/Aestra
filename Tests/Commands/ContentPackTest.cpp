// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The demo song is fetched when asked for, never shipped (owner, 22 Dec 2026): a pack downloads once, is checked against
// its pinned hash, and its project finds its sounds on this computer; offline or a wrong file leaves nothing behind; the
// person's own copy of the project is theirs.

#include "ContentPack.h"

#include "AestraJSON.h"
#include "UpdateInstall.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifdef _WIN32
int main() {
    std::cout << "SKIP: POSIX-only\n";
    return 0;
}
#else
#include <unistd.h>

using namespace Aestra;
namespace fs = std::filesystem;
using Status = ContentPackResult::Status;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}
std::string slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

struct Host final : License::IHttpTransport {
    std::string bytes, url;
    bool online = true;
    int downloads = 0;
    License::HttpResponse send(const License::HttpRequest&) override { return {}; }
    License::DownloadResult download(const License::DownloadRequest& request, const License::DownloadProgress& progress) override {
        ++downloads;
        url = request.url;
        License::DownloadResult result;
        if (!online) {
            result.error = "no route to host";
            return result;
        }
        std::ofstream(request.destPath, std::ios::binary | std::ios::trunc) << bytes;
        if (progress) progress(bytes.size(), bytes.size());
        result.status = 200;
        result.bytesOnDisk = bytes.size();
        return result;
    }
};
} // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("aestra-pack-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    const fs::path made = dir / "made", aestra = dir / "it's \"home\"" / "Aestra";
    write(made / "project.aes", R"({"a":"aestra-pack:/Sounds/Kick - One.wav","b":"aestra-pack:/Sounds/Bell.wav"})");
    write(made / "Sounds" / "Kick - One.wav", "kick");
    write(made / "Sounds" / "Bell.wav", "bell");
    const std::string archive = (dir / "p.tar.gz").string();
    check(std::system(("tar -czf '" + archive + "' -C '" + made.string() + "' project.aes Sounds").c_str()) == 0, "a pack was made");

    Host host;
    host.bytes = slurp(archive);
    ContentPack pack{"test-song", "1.0.0", "Test Song", License::sha256FileHex(archive), host.bytes.size()};
    const std::string base = "https://update.aestra.studio/";
    const auto install = [&] { return installContentPack(host, base, pack, aestra); };

    std::cout << "[1] offline\n";
    host.online = false;
    check(install().status == Status::Offline, "it is told apart from a failure");
    check(installedPackProject(pack, aestra).empty() && !fs::exists(aestra / "Packs" / "Test Song"), "nothing is installed");

    std::cout << "[2] a file that is not the one pinned\n";
    host.online = true;
    host.bytes[host.bytes.size() / 2] ^= 1;
    const auto wrong = install();
    check(wrong.status == Status::Failed && !wrong.error.empty(), "it is refused: " + wrong.error);
    check(installedPackProject(pack, aestra).empty(), "nothing is installed");
    host.bytes = slurp(archive);

    std::cout << "[3] back online\n";
    check(install().status == Status::Ok, "the same request now installs it");
    check(host.url == "https://update.aestra.studio/packs/test-song/1.0.0/test-song-1.0.0.tar.gz", "from " + host.url);
    check(!installedPackProject(pack, aestra).empty(), "and it is found on disk, so nothing downloads again");
    check(!fs::exists(aestra / "Packs" / ".test-song-download"), "the download itself is cleaned up");

    std::cout << "[4] the person's copy\n";
    std::string error;
    const fs::path copy = packProjectCopy(pack, aestra, error);
    const std::string text = slurp(copy);
    check(copy == aestra / "Projects" / "Test Song.aes" && error.empty(), "is made in Projects");
    check(text.find("aestra-pack:") == std::string::npos && text.find("it's \\\"home\\\"/Aestra/Packs/Test Song/Sounds/Kick - One.wav") != std::string::npos,
          "names its sounds where they are, quotes in a folder name included");
    write(copy, "my changes");
    check(slurp(packProjectCopy(pack, aestra, error)) == "my changes", "keeps what they changed when opened again");
    check(slurp(aestra / "Packs" / "Test Song" / "project.aes").find("aestra-pack:/") != std::string::npos, "the pack's own stays as it came");

#ifndef _WIN32
    std::cout << "[4b] a folder name with a tab in it\n";
    {
        const fs::path tabbed = dir / "tab\there" / "Aestra";
        check(installContentPack(host, base, pack, tabbed).status == Status::Ok, "installs there too");
        const std::string tabbedText = slurp(packProjectCopy(pack, tabbed, error));
        bool consumedAll = false;
        const JSON parsed = JSON::parseStrict(tabbedText, consumedAll);
        check(parsed.isObject() && consumedAll, "the person's copy is still strict JSON");
        check(parsed.isObject() && parsed["a"].asString() ==
                                       (tabbed / "Packs" / "Test Song" / "Sounds" / "Kick - One.wav").generic_string(),
              "and names the sound at its real path");
    }
#endif

    std::cout << "[5] a sound was deleted\n";
    fs::remove(aestra / "Packs" / "Test Song" / "Sounds" / "Bell.wav");
    write(aestra / "Packs" / "Test Song" / "mine.txt", "mine");
    check(installedPackProject(pack, aestra).empty(), "the pack counts as missing");
    check(install().status == Status::Ok && !installedPackProject(pack, aestra).empty(), "and is fetched again");
    check(slurp(aestra / "Packs" / "Test Song (old 1)" / "mine.txt") == "mine", "the old folder is kept, not deleted");

    std::cout << "[6] the pack this build offers\n";
    check(demoSongPack().sha256.size() == 64 && demoSongPack().size > 0 && demoSongPack().size < 20000000, "is pinned and small");

    fs::remove_all(dir);
    if (g_failures) std::cerr << g_failures << " failure(s)\n";
    else std::cout << "All content pack checks passed\n";
    return g_failures ? 1 : 0;
}
#endif
