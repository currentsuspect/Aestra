// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Deferred replies (FD-104): a render handed to MuseService's offload is answered later,
// from another thread, without freezing the pump and without reordering a client's replies.
// Drives a real loopback socket with a fake RenderOffload that parks the Reply.

#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Commands/MuseSocketServer.h"
#include "Models/TrackManager.h"
#include "MuseSocketToken.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
int main() {
    std::cout << "SKIP: loopback deferred-reply test is POSIX-only\n";
    return 0;
}
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using Aestra::Audio::CommandRegistry;
using Aestra::Audio::MuseService;
using Aestra::Audio::MuseSocketServer;
using Aestra::Audio::TrackManager;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << "\n";
    if (!condition)
        ++g_failures;
}

// The offload under test: parks every render's Reply until the test completes it.
struct FakeOffload {
    std::mutex mutex;
    std::vector<MuseService::Reply> parked;
    std::vector<std::string> lines;

    MuseService::RenderOffload hook() {
        return [this](const std::string&, const std::string& line, MuseService::Reply reply) {
            std::lock_guard<std::mutex> lock(mutex);
            lines.push_back(line);
            parked.push_back(std::move(reply));
            return true;
        };
    }
    size_t count() {
        std::lock_guard<std::mutex> lock(mutex);
        return parked.size();
    }
    MuseService::Reply take(size_t index) {
        std::lock_guard<std::mutex> lock(mutex);
        return parked.at(index);
    }
};

int connectLoopback(uint16_t port) {
    const int sock = ::socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0)
        return -1;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(sock, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        ::close(sock);
        return -1;
    }
    return sock;
}

void sendLine(int sock, const std::string& line) {
    const std::string data = line + "\n";
    ::send(sock, data.data(), data.size(), MSG_NOSIGNAL);
}

// Pump the server on this thread until `wantLines` lines arrived or `timeoutMs` passed.
std::string pumpAndRead(MuseSocketServer& server, MuseService& service, int sock, size_t wantLines, int timeoutMs) {
    std::string received;
    size_t lines = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline && lines < wantLines) {
        server.processPending(service);
        char chunk[4096];
        const auto n = ::recv(sock, chunk, sizeof(chunk), MSG_DONTWAIT);
        if (n > 0) {
            received.append(chunk, static_cast<size_t>(n));
            lines = 0;
            for (char c : received)
                lines += c == '\n' ? 1 : 0;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    return received;
}

int connectAuthed(MuseSocketServer& server, MuseService& service, const std::string& token) {
    const int sock = connectLoopback(server.port());
    sendLine(sock, Aestra::MuseToken::authLine(token));
    const std::string reply = pumpAndRead(server, service, sock, 1, 5000);
    check(reply.find("authenticated") != std::string::npos, "test client authenticates");
    return sock;
}

size_t countOf(const std::string& haystack, const std::string& needle) {
    size_t count = 0;
    for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + 1))
        ++count;
    return count;
}

const char* kRenderA = R"({"id":1,"verb":"render_song","args":{"file":"a.wav"}})";
const char* kRenderReply = R"({"id":1,"status":"ok","verb":"render_song","result":{"renderedBy":"fake"}})";

} // namespace

int main() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path tokenRoot = fs::temp_directory_path(ec) / ("aestra-deferred-test-" + std::to_string(::getpid()));
    fs::create_directories(tokenRoot, ec);
    ::setenv("XDG_RUNTIME_DIR", tokenRoot.string().c_str(), 1);

    auto trackManager = std::make_shared<TrackManager>();
    trackManager->getUnitManager().setPatternManager(&trackManager->getPatternManager());
    CommandRegistry::initialize();
    MuseService service(trackManager.get(), nullptr);
    FakeOffload offload;
    service.setRenderOffload(offload.hook());

    {
        MuseSocketServer server;
        std::string error;
        check(server.start(0, error), "server starts (" + error + ")");
        std::string token;
        std::string tokenError;
        check(Aestra::MuseToken::loadToken(server.port(), "", token, tokenError), "token readable");

        const int a = connectAuthed(server, service, token);
        const int b = connectAuthed(server, service, token);

        // (a) A's render is parked; nothing comes back until the offload completes it.
        sendLine(a, kRenderA);
        std::string early = pumpAndRead(server, service, a, 1, 300);
        check(offload.count() == 1, "the render reached the offload");
        check(early.empty(), "no reply while the render is outstanding");

        // (b) B is served while A waits.
        sendLine(b, R"({"id":2,"verb":"list_tracks"})");
        const std::string bReply = pumpAndRead(server, service, b, 1, 3000);
        check(bReply.find("\"id\":2") != std::string::npos && bReply.find("\"ok\"") != std::string::npos,
              "client B's list_tracks is answered while A's render is pending");
        check(offload.count() == 1, "list_tracks did not go to the offload");

        // (c) A's next request waits behind its render, then answers in order.
        sendLine(a, R"({"id":3,"verb":"list_tracks"})");
        const std::string stillWaiting = pumpAndRead(server, service, a, 1, 300);
        check(stillWaiting.empty(), "A's second request is not answered before A's render reply");

        const MuseService::Reply reply = offload.take(0);
        std::thread finisher([reply] {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            reply(kRenderReply);
        });
        const std::string aReplies = pumpAndRead(server, service, a, 2, 5000);
        finisher.join();
        const size_t renderAt = aReplies.find("\"renderedBy\":\"fake\"");
        const size_t listAt = aReplies.find("\"id\":3");
        check(renderAt != std::string::npos, "A's render reply arrives after the offload completes it");
        check(listAt != std::string::npos && renderAt != std::string::npos && renderAt < listAt,
              "A's second reply follows A's render reply, in order");
        check(countOf(aReplies, "\n") == 2, "exactly one reply per request");

        // (d) Stop with a render outstanding, complete it afterwards: dropped, no crash.
        sendLine(b, R"({"id":4,"verb":"render_song","args":{"file":"b.wav"}})");
        pumpAndRead(server, service, b, 1, 300);
        check(offload.count() == 2, "second render parked");
        const MuseService::Reply late = offload.take(1);
        server.stop();
        late(kRenderReply);
        check(true, "a reply after stop() is dropped without crashing");

        // (e) A reply after the server object is destroyed is dropped too.
        MuseService::Reply orphan;
        {
            MuseSocketServer shortLived;
            std::string error2;
            shortLived.start(0, error2);
            std::string token2;
            Aestra::MuseToken::loadToken(shortLived.port(), "", token2, tokenError);
            const int c = connectAuthed(shortLived, service, token2);
            sendLine(c, kRenderA);
            pumpAndRead(shortLived, service, c, 1, 300);
            orphan = offload.take(2);
            ::close(c);
        }
        orphan(kRenderReply);
        check(true, "a reply after the server is destroyed is dropped without crashing");
        ::close(a);
        ::close(b);
    }

    fs::remove_all(tokenRoot, ec);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
#endif
