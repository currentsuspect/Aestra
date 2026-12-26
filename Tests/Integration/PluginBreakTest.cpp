// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Tries to break every VST3 and CLAP plugin installed on this computer, through the same sandbox the app uses. Where
// PluginCompatTest asks "does it work when treated well", this asks what happens when it is not: odd block sizes, other
// sample rates, wild knobs, every note at once, damaged saved settings, its window opened again and again, its helper
// killed while it plays, several copies together. A fault is a crash, a hang, sound that is not a number, a note that
// never stops, or settings that do not come back.
//
//   AestraPluginBreakTest [--only part-of-name] [--format vst3|clap] [--check name] [--shard i/n] [--out report.txt]
//
// Not part of ctest: it needs plugins installed. One line per check: mark | format | plugin | check | what was seen.

#include "HostTransport.h"
#include "OfflineRenderMode.h"
#include "OutOfProcessPluginInstance.h"
#include "PluginManager.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#else
#include <unistd.h>
#endif

using namespace Aestra::Audio;
using Clock = std::chrono::steady_clock;

namespace {

std::ofstream g_out;
int g_failures = 0;
std::string g_check; ///< one check by name, or empty for all

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
std::string num(double v, int places = 1) {
    std::ostringstream o;
    o.setf(std::ios::fixed);
    o.precision(places);
    o << v;
    return o.str();
}
double db(float peak) { return peak > 0.0f ? 20.0 * std::log10(peak) : -200.0; }

/// Runs blocks as fast as the helper answers them (an export does the same), so a long wait is not a real one.
struct Player {
    double rate;
    uint32_t channels = 2;
    double phase = 0.0;
    int64_t position = 0;
    bool finite = true;
    std::vector<float> in[2], out[2];

    explicit Player(double r) : rate(r) {}

    float block(IPluginInstance& p, uint32_t frames, bool tone, const MidiBuffer* midi = nullptr) {
        for (auto* b : {&in[0], &in[1], &out[0], &out[1]}) b->assign(frames, 0.0f);
        for (uint32_t i = 0; tone && i < frames; ++i, phase += 6.283185307 * 440.0 / rate)
            in[0][i] = in[1][i] = 0.25f * static_cast<float>(std::sin(phase));
        const float* ins[2] = {in[0].data(), in[1].data()};
        float* outs[2] = {out[0].data(), out[1].data()};
        HostTransportClock::publish(HostTransport::at(position, rate, 120.0, 4, true, false, 0.0, 4.0));
        position += frames;
        p.process(ins, outs, 2, 2, frames, midi, nullptr);
        float peak = 0.0f;
        for (auto& c : out)
            for (const float v : c) {
                if (!std::isfinite(v)) finite = false;
                else peak = std::max(peak, std::fabs(v));
            }
        return peak;
    }
    float seconds(IPluginInstance& p, double s, uint32_t frames, bool tone) {
        float peak = 0.0f;
        for (int64_t left = static_cast<int64_t>(s * rate); left > 0; left -= frames) peak = std::max(peak, block(p, frames, tone));
        return peak;
    }
};

void midi(MidiBuffer& b, uint8_t status, uint8_t d1, uint8_t d2, uint32_t at = 0) {
    const uint8_t bytes[3] = {status, d1, d2};
    b.addEvent(at, bytes, 3, 1);
}

#ifdef _WIN32
using ProcessId = DWORD;
std::set<ProcessId> helpers() {
    std::set<ProcessId> out;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e))
        if (e.th32ParentProcessID == GetCurrentProcessId() && std::wstring(e.szExeFile) == L"AestraPluginHost.exe") out.insert(e.th32ProcessID);
    CloseHandle(all);
    return out;
}
void killHelper(ProcessId id) {
    if (const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, id)) {
        TerminateProcess(h, 9);
        CloseHandle(h);
    }
}
bool hasScreen() { return true; }
void setVariable(const char* name, const char* value) {
    if (!std::getenv(name)) _putenv_s(name, value);
}
#else
using ProcessId = pid_t;
std::set<ProcessId> helpers() {
    std::set<ProcessId> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator("/proc", ec)) {
        const std::string n = e.path().filename().string();
        if (n.empty() || !std::isdigit(static_cast<unsigned char>(n[0]))) continue;
        std::ifstream f(e.path() / "stat");
        std::string line;
        std::getline(f, line);
        const auto close = line.rfind(')');
        if (close == std::string::npos || line.find("AestraPluginHos") == std::string::npos) continue;
        std::istringstream rest(line.substr(close + 1));
        char state = 0;
        int parent = 0;
        rest >> state >> parent;
        if (parent == getpid() && state != 'Z') out.insert(std::stoi(n));
    }
    return out;
}
void killHelper(ProcessId id) { kill(id, SIGKILL); }
bool hasScreen() { return std::getenv("DISPLAY") != nullptr; }
void setVariable(const char* name, const char* value) { setenv(name, value, 0); }
#endif

struct Bench {
    PluginManager& manager;
    PluginInfo info;
    bool inst;
    std::string who;
    std::vector<uint8_t> goodState;

    void say(const char* mark, const std::string& what, const std::string& seen) {
        const std::string line = std::string(mark) + " | " + who + " | " + what + " | " + seen;
        std::cout << line << std::endl;
        if (g_out) g_out << line << std::endl;
        if (std::string(mark) == "FAIL") ++g_failures;
    }
    void verdict(bool ok, const std::string& what, const std::string& seen) { say(ok ? "ok" : "FAIL", what, seen); }

    PluginInstancePtr open(double rate = 48000.0, uint32_t block = 512) {
        auto p = manager.createInstance(info);
        if (!p || !p->initialize(rate, block)) return nullptr;
        p->activate();
        if (info.name.rfind("A/B Tester", 0) == 0) // starts with no channel chosen, which is silence by design: choose the first
            for (const auto& k : p->getParameters())
                if (k.name == "Channel selector") p->setParameter(k.id, 1.0f / static_cast<float>(info.name[info.name.find('x') + 1] - '0'));
        return p->isCrashed() ? nullptr : p;
    }
    static void close(PluginInstancePtr& p) {
        if (!p) return;
        p->deactivate();
        p->shutdown();
        p.reset();
    }
    /// Is there sound? A held chord for an instrument, a tone for an effect.
    float sound(IPluginInstance& p, Player& run, uint32_t frames = 256, double s = 0.6) {
        MidiBuffer on, off;
        for (const uint8_t n : {48, 60, 67}) midi(on, 0x90, n, 100), midi(off, 0x80, n, 0);
        float peak = run.block(p, frames, !inst, inst ? &on : nullptr);
        peak = std::max(peak, run.seconds(p, s, frames, !inst));
        run.block(p, frames, !inst, inst ? &off : nullptr);
        return peak;
    }

    void run();
    void blocksAndRates();
    void wildKnobs();
    void everyNote();
    void allSettings();
    void damagedSettings();
    void windowAgainAndAgain();
    void windowWhilePlaying();
    void savedWhilePlaying();
    void killed();
    void together();
    void onAndOff();
};

template <class F> double ms(F&& f) {
    const auto t = Clock::now();
    f();
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

void Bench::blocksAndRates() {
    std::string seen;
    bool ok = true;
    for (const double rate : {44100.0, 96000.0, 192000.0}) {
        auto p = open(rate, 1024);
        if (!p) return verdict(false, "sample rates", "did not start at " + num(rate, 0));
        Player run(rate);
        float peak = sound(*p, run);
        for (const uint32_t f : {1u, 7u, 64u, 333u, 1024u, 15u, 512u}) peak = std::max(peak, run.seconds(*p, 0.02, f, !inst));
        const bool good = run.finite && !p->isCrashed() && db(peak) > -70.0;
        ok = ok && good;
        seen += num(rate / 1000.0) + "k " + num(db(peak)) + " dB" + (run.finite ? "" : " NOT FINITE") + (p->isCrashed() ? " CRASHED" : "") + "; ";
        close(p);
    }
    verdict(ok, "odd blocks, 44.1/96/192k", seen);
}

void Bench::wildKnobs() {
    auto p = open();
    if (!p) return verdict(false, "wild knobs", "did not start");
    const auto params = p->getParameters();
    Player run(48000.0);
    std::mt19937 rng(7);
    float loudest = 0.0f;
    const float wild[] = {0.0f, 1.0f, -1.0f, 2.0f, 1e9f, NAN, INFINITY, 0.5f};
    MidiBuffer on;
    midi(on, 0x90, 60, 100);
    run.block(*p, 256, !inst, inst ? &on : nullptr);
    std::string culprit;
    for (int i = 0; i < 400 && !params.empty(); ++i) {
        const auto& prm = params[rng() % params.size()];
        if (prm.isReadOnly) continue;
        p->setParameter(prm.id, wild[rng() % 8]);
        loudest = std::max(loudest, run.block(*p, 256, !inst));
        if ((!run.finite || p->isCrashed()) && culprit.empty()) culprit = prm.name;
    }
    const bool crashed = p->isCrashed();
    int lost = 0;
    for (const auto& prm : params)
        if (!std::isfinite(p->getParameter(prm.id))) ++lost;
    verdict(run.finite && !crashed && lost == 0, "wild knobs",
            std::to_string(params.size()) + " knobs, loudest " + num(db(loudest)) + " dB" + (run.finite ? "" : ", NOT FINITE") +
                (crashed ? ", CRASHED" : "") + (culprit.empty() ? "" : " after \"" + culprit + "\"") +
                (lost ? ", " + std::to_string(lost) + " knobs read as not a number" : ""));
    close(p);
}

void Bench::everyNote() {
    if (!inst) return;
    auto p = open();
    if (!p) return verdict(false, "every note at once", "did not start");
    Player run(48000.0);
    MidiBuffer on, off, bad;
    for (int n = 0; n < 128; ++n) midi(on, 0x90, static_cast<uint8_t>(n), 127);
    for (int n = 0; n < 128; ++n) midi(off, 0x80, static_cast<uint8_t>(n), 0, static_cast<uint32_t>(n % 200));
    midi(bad, 0xF7, 0xFF, 0xFF), midi(bad, 0xB0, 120, 200), midi(bad, 0xE0, 255, 255);
    float peak = 0.0f;
    for (int k = 0; k < 5; ++k) {
        peak = std::max(peak, run.block(*p, 256, false, &on));
        run.block(*p, 256, false, &bad);
        peak = std::max(peak, run.seconds(*p, 0.1, 256, false));
        run.block(*p, 256, false, &off);
    }
    run.seconds(*p, 12.0, 512, false); // release and reverb
    const float after = run.seconds(*p, 0.5, 512, false);
    verdict(run.finite && !p->isCrashed() && db(after) < -50.0, "every note at once, then silence",
            "playing " + num(db(peak)) + " dB, 12 s after the last key " + num(db(after)) + " dB" + (run.finite ? "" : ", NOT FINITE") +
                (p->isCrashed() ? ", CRASHED" : ""));
    close(p);
}

void Bench::allSettings() {
    auto p = open();
    if (!p) return verdict(false, "all settings saved", "did not start");
    const auto params = p->getParameters();
    Player run(48000.0);
    std::mt19937 rng(11);
    int moved = 0;
    for (const auto& prm : params) {
        if (prm.isReadOnly || prm.isBypass || !prm.isAutomatable || moved >= 300) continue;
        const std::string n = lower(prm.name);
        if (n.find("program") != std::string::npos || n.rfind("midi", 0) == 0) continue; // these change the others
        float v = static_cast<float>(rng() % 1000) / 999.0f;
        if (prm.stepCount) v = std::round(v * static_cast<float>(prm.stepCount)) / static_cast<float>(prm.stepCount);
        p->setParameter(prm.id, v);
        if (++moved % 40 == 0) run.seconds(*p, 0.02, 256, !inst);
    }
    run.seconds(*p, 0.4, 256, !inst);
    std::vector<uint8_t> blob;
    const double save = ms([&] { blob = p->saveState(); });
    struct Was {
        const PluginParameter* prm;
        float value;
        std::string shown;
    };
    std::vector<Was> was;
    for (const auto& prm : params) was.push_back({&prm, p->getParameter(prm.id), p->getParameterDisplay(prm.id)});
    auto q = open();
    if (!q || blob.empty()) return verdict(false, "all settings saved", blob.empty() ? "nothing was saved" : "second copy did not start");
    bool took = false;
    const double load = ms([&] { took = q->loadState(blob); });
    for (int i = 0; i < 100 && q->isStillLoading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    run.seconds(*q, 0.4, 256, !inst);
    int different = 0;
    std::string which;
    for (const auto& [prm, v, shown] : was) {
        const std::string n = lower(prm->name);
        if (n == "bpm" || n == "tempo" || n == "beats per minute" || prm->isReadOnly) continue;
        const float back = q->getParameter(prm->id);
        if (std::fabs(back - v) <= 0.011f || q->getParameterDisplay(prm->id) == shown) continue; // the same setting
        if (++different <= 3) which += " \"" + prm->name + "\" " + num(v, 3) + "->" + num(back, 3) + " (" + shown + " -> " + q->getParameterDisplay(prm->id) + ")";
    }
    // A knob can be a button (it springs back), or one the plugin itself moved when another changed: worth a look, not a fault.
    // What must hold is that a sound once saved survives being saved again, below.
    say(!took || !run.finite ? "FAIL" : different ? "look" : "ok", "all settings saved",
            std::to_string(moved) + " moved, " + std::to_string(different) + " came back different" + which + "; " +
                std::to_string(blob.size() / 1024) + " KB, save " + num(save, 0) + " ms, load " + num(load, 0) + " ms" + (run.finite ? "" : ", NOT FINITE"));
    // saved again at once, the second copy must give settings that load as well
    const auto again = q->saveState();
    auto r = open();
    if (again.empty() || !r || !r->loadState(again)) {
        verdict(false, "saved a second time", again.empty() ? "nothing" : "did not load");
    } else {
        for (int i = 0; i < 100 && r->isStillLoading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        run.seconds(*r, 0.4, 256, !inst);
        const bool alive = !p->isCrashed() && !q->isCrashed() && !r->isCrashed() && !r->isStillLoading();
        int lost = 0;
        std::string names;
        for (const auto& prm : params)
            if (std::fabs(r->getParameter(prm.id) - q->getParameter(prm.id)) > 0.011f && r->getParameterDisplay(prm.id) != q->getParameterDisplay(prm.id) && ++lost <= 3)
                names += " \"" + prm.name + "\"";
        verdict(lost == 0 && alive && run.finite, "saved a second time",
                std::to_string(lost) + " came back different" + names + (alive ? "" : ", CRASHED or still loading") + (run.finite ? "" : ", NOT FINITE"));
    }
    close(r);
    goodState = blob;
    close(p);
    close(q);
}

void Bench::damagedSettings() {
    std::vector<uint8_t> base = goodState;
    if (base.empty()) {
        auto p = open();
        if (p) base = p->saveState();
        close(p);
    }
    std::vector<std::pair<std::string, std::vector<uint8_t>>> cases = {{"one byte", {0}}, {"text", {'h', 'e', 'l', 'l', 'o'}}};
    std::mt19937 rng(3);
    std::vector<uint8_t> noise(5000);
    for (auto& b : noise) b = static_cast<uint8_t>(rng());
    cases.push_back({"noise", noise});
    if (base.size() > 8) {
        cases.push_back({"first half", {base.begin(), base.begin() + static_cast<long>(base.size() / 2)}});
        auto flipped = base;
        for (int i = 0; i < 30; ++i) flipped[rng() % flipped.size()] ^= static_cast<uint8_t>(1 + rng() % 255);
        cases.push_back({"30 wrong bytes", flipped});
    }
    std::string seen;
    bool ok = true;
    for (auto& [name, blob] : cases) {
        auto p = open();
        if (!p) {
            ok = false;
            seen += name + ": did not start; ";
            continue;
        }
        bool took = false;
        const double t = ms([&] {
            took = p->loadState(blob);
            for (int i = 0; i < 200 && p->isStillLoading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        });
        Player run(48000.0);
        run.seconds(*p, 0.2, 256, !inst);
        const bool dead = p->isCrashed();
        // A plugin that dies of a damaged save is its own fault; the app must say so and carry on, at once.
        if (!run.finite || t > 3000.0) ok = false;
        seen += name + ": " + (dead ? "plugin DIED" : took ? "took it" : "refused") + (run.finite ? "" : " NOT FINITE") +
                (t > 1000.0 ? " " + num(t, 0) + " ms" : "") + "; ";
        close(p);
    }
    verdict(ok, "damaged settings", seen);
}

void Bench::windowAgainAndAgain() {
    if (!hasScreen()) return;
    auto p = open();
    if (!p) return verdict(false, "window", "did not start");
    if (!p->hasEditor()) {
        say("-", "window", "has none");
        return close(p);
    }
    Player run(48000.0);
    double slowest = 0.0;
    int failed = 0;
    std::pair<int, int> size{0, 0};
    for (int i = 0; i < 8 && !p->isCrashed(); ++i) {
        slowest = std::max(slowest, ms([&] { failed += p->openEditor(nullptr) ? 0 : 1; }));
        size = p->getEditorSize();
        run.seconds(*p, i == 0 ? 0.6 : 0.05, 256, !inst);
        if (i == 3) p->saveState();
        if (i % 2) p->openEditor(nullptr); // asked twice
        slowest = std::max(slowest, ms([&] { p->closeEditor(); }));
    }
    const bool afterCycles = !p->isCrashed();
    if (afterCycles && !p->openEditor(nullptr)) ++failed; // and the plugin is removed with its window up
    const double gone = ms([&] { close(p); });
    verdict(failed == 0 && afterCycles && run.finite && size.first > 0 && size.second > 0 && gone < 3000.0, "window opened 8 times, removed while open",
            std::to_string(size.first) + "x" + std::to_string(size.second) + ", slowest open or close " + num(slowest, 0) + " ms, removed in " +
                num(gone, 0) + " ms" + (failed ? ", " + std::to_string(failed) + " did not open" : "") + (afterCycles ? "" : ", CRASHED") + (run.finite ? "" : ", NOT FINITE"));
}

/// Played live, at the pace of a sound card, while its window opens, is asked about a knob, and closes.
void Bench::windowWhilePlaying() {
    if (!hasScreen()) return;
    auto p = open(48000.0, 512);
    auto* sandboxed = dynamic_cast<OutOfProcessPluginInstance*>(p.get());
    if (!sandboxed || !p->hasEditor()) return close(p);
    const auto params = p->getParameters();
    OfflineRenderMode::setActive(false);
    std::atomic<bool> stop{false};
    Player run(48000.0); // the audio thread's until it is joined
    std::thread audio([&] {
        auto next = Clock::now();
        while (!stop) {
            run.block(*p, 512, !inst);
            next += std::chrono::microseconds(10667);
            if (next < Clock::now()) next = Clock::now(); // this thread was held up itself: no racing to catch up
            std::this_thread::sleep_until(next);
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const uint64_t dry = sandboxed->dryBlockCount(), wet = sandboxed->helperBlockCount();
    bool up = false;
    const double opened = ms([&] { up = p->openEditor(nullptr); });
    const auto until = Clock::now() + std::chrono::milliseconds(700);
    while (Clock::now() < until) {
        for (size_t i = 0; i < std::min<size_t>(4, params.size()); ++i) (void)p->getParameterApproximate(params[i].id); // as the app's own panel does
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    p->closeEditor();
    const uint64_t lost = sandboxed->dryBlockCount() - dry, played = sandboxed->helperBlockCount() - wet;
    stop = true;
    audio.join();
    OfflineRenderMode::setActive(true);
    verdict(up && !p->isCrashed() && run.finite && lost * 20 <= lost + played, "window opened while playing",
            std::to_string(lost) + " of " + std::to_string(lost + played) + " blocks lost, window " + (up ? "up" : "NOT up") + " in " + num(opened, 0) + " ms" + (run.finite ? "" : ", NOT FINITE"));
    close(p);
}

// An autosave: the song plays on. Each save follows a knob change, and a plugin that rebuilds its sound for that knob loses
// blocks over it whether it is saved or not (RF-2A and RF-67, in both formats).
void Bench::savedWhilePlaying() {
    auto p = open(48000.0, 512);
    auto* sandboxed = dynamic_cast<OutOfProcessPluginInstance*>(p.get());
    if (!sandboxed) return close(p);
    const auto params = p->getParameters();
    OfflineRenderMode::setActive(false);
    std::atomic<bool> stop{false};
    Player run(48000.0); // the audio thread's until it is joined
    std::thread audio([&] {
        auto next = Clock::now();
        for (int i = 0; !stop; ++i) {
            MidiBuffer notes;
            if (inst && i % 20 == 0) midi(notes, i % 40 ? 0x80 : 0x90, 60, 100);
            run.block(*p, 512, !inst, &notes);
            next += std::chrono::microseconds(10667);
            if (next < Clock::now()) next = Clock::now();
            std::this_thread::sleep_until(next);
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const uint64_t dry = sandboxed->dryBlockCount(), wet = sandboxed->helperBlockCount();
    int saved = 0;
    double slowest = 0.0;
    size_t bytes = 0;
    for (int i = 0; i < 30 && !p->isCrashed(); ++i) {
        if (!params.empty()) p->setParameter(params[static_cast<size_t>(i) % params.size()].id, 0.5f); // a knob is on its way too
        std::vector<uint8_t> state;
        slowest = std::max(slowest, ms([&] { saved += p->saveStateWithResult(state); }));
        bytes = state.size();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const uint64_t lost = sandboxed->dryBlockCount() - dry, played = sandboxed->helperBlockCount() - wet;
    stop = true;
    audio.join();
    OfflineRenderMode::setActive(true);
    verdict(!p->isCrashed() && run.finite && saved == 30 && lost * 10 <= lost + played, "saved 30 times while playing",
            std::to_string(lost) + " of " + std::to_string(lost + played) + " blocks lost, " + std::to_string(saved) + " saved, " + std::to_string(bytes / 1024) +
                " KB, slowest " + num(slowest, 0) + " ms" + (p->isCrashed() ? ", CRASHED" : "") + (run.finite ? "" : ", NOT FINITE"));
    close(p);
}

void Bench::killed() {
    const auto before = helpers();
    auto p = open();
    if (!p) return verdict(false, "helper killed", "did not start");
    ProcessId mine = 0;
    for (const ProcessId h : helpers())
        if (!before.count(h)) mine = h;
    if (!mine) {
        say("-", "helper killed", "no helper found");
        return close(p);
    }
    Player run(48000.0);
    sound(*p, run, 256, 0.1);
    killHelper(mine);
    const double t = ms([&] { run.seconds(*p, 0.5, 256, !inst); });
    const bool known = p->isCrashed();
    double calls = ms([&] {
        p->saveState();
        p->getParameters();
        p->setParameter(0, 0.5f);
        if (p->hasEditor()) p->openEditor(nullptr);
        p->loadState({1, 2, 3});
    });
    const double gone = ms([&] { close(p); });
    verdict(run.finite && known && t < 8000.0 && calls < 2000.0 && gone < 2000.0, "helper killed while playing",
            std::string(known ? "noticed" : "NOT NOTICED") + ", playing took " + num(t, 0) + " ms, other calls " + num(calls, 0) + " ms, removed in " + num(gone, 0) + " ms");
}

void Bench::together() {
    std::vector<PluginInstancePtr> copies;
    for (int i = 0; i < 4; ++i)
        if (auto p = open()) copies.push_back(std::move(p));
    float quietest = 10.0f;
    bool ok = copies.size() == 4;
    for (auto& p : copies) {
        Player run(48000.0);
        quietest = std::min(quietest, sound(*p, run));
        ok = ok && run.finite && !p->isCrashed();
    }
    // knobs of one must not move the others
    int leaked = 0;
    if (ok) {
        for (const auto& prm : copies[0]->getParameters()) {
            if (prm.isReadOnly || !prm.isAutomatable || prm.isBypass) continue;
            const float was = copies[1]->getParameter(prm.id);
            copies[0]->setParameter(prm.id, was < 0.5f ? 0.9f : 0.1f);
            Player run(48000.0);
            run.seconds(*copies[0], 0.05, 256, !inst);
            run.seconds(*copies[1], 0.05, 256, !inst);
            leaked = std::fabs(copies[1]->getParameter(prm.id) - was) > 0.01f ? 1 : 0;
            ok = run.finite && !copies[0]->isCrashed() && !copies[1]->isCrashed();
            break;
        }
    }
    verdict(ok && db(quietest) > -70.0 && !leaked, "four copies together",
            std::to_string(copies.size()) + " started, quietest " + num(db(quietest)) + " dB" + (leaked ? ", ONE MOVED ANOTHER'S KNOB" : ""));
    for (auto& p : copies) close(p);
}

void Bench::onAndOff() {
    auto p = open();
    if (!p) return verdict(false, "switched on and off", "did not start");
    Player run(48000.0);
    double slowest = 0.0;
    for (int i = 0; i < 25 && !p->isCrashed(); ++i) {
        slowest = std::max(slowest, ms([&] {
            p->deactivate();
            if (i % 5 == 0) p->initialize(i % 2 ? 44100.0 : 48000.0, i % 2 ? 256 : 512);
            p->activate();
        }));
        run.seconds(*p, 0.02, 256, !inst);
        if (std::getenv("AESTRA_BREAK_TRACE") && i < 7) say("..", "after switch " + std::to_string(i), num(db(run.seconds(*p, 0.3, 256, !inst))) + " dB");
    }
    p->deactivate();
    p->initialize(48000.0, 512);
    p->activate();
    const float peak = sound(*p, run);
    verdict(!p->isCrashed() && run.finite && db(peak) > -70.0, "switched on and off 25 times",
            "then " + num(db(peak)) + " dB, slowest " + num(slowest, 0) + " ms" + (p->isCrashed() ? ", CRASHED" : ""));
    close(p);
}

void Bench::run() {
    PluginInstancePtr p;
    const double t = ms([&] { p = open(); });
    if (!p) return verdict(false, "starts", "no");
    Player player(48000.0);
    const float peak = sound(*p, player);
    verdict(player.finite && db(peak) > -70.0, "starts and sounds",
            num(t, 0) + " ms, " + num(db(peak)) + " dB, latency " + std::to_string(p->getLatencySamples()));
    close(p);
    const std::pair<const char*, void (Bench::*)()> checks[] = {
        {"blocks", &Bench::blocksAndRates}, {"knobs", &Bench::wildKnobs},      {"notes", &Bench::everyNote},
        {"settings", &Bench::allSettings},  {"damaged", &Bench::damagedSettings}, {"window", &Bench::windowAgainAndAgain}, {"live", &Bench::windowWhilePlaying}, {"saves", &Bench::savedWhilePlaying},
        {"killed", &Bench::killed},         {"copies", &Bench::together},      {"switched", &Bench::onAndOff}};
    for (const auto& [name, check] : checks)
        if (g_check.empty() || g_check == name) (this->*check)();
    const size_t left = helpers().size();
    if (left) verdict(false, "nothing left behind", std::to_string(left) + " helper(s) still running");
}

} // namespace

int main(int argc, char** argv) {
    const auto usage = [](const std::string& what) { // a slip here would otherwise be a run that tests nothing and says OK
        std::cerr << "not understood: " << what << std::endl;
        return 2;
    };
    std::string only, format;
    size_t shard = 0, shards = 1;
    if (argc % 2 == 0) return usage(std::string(argv[argc - 1]) + " (every option takes a value)");
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--only") only = lower(v);
        else if (a == "--format") format = lower(v);
        else if (a == "--check") g_check = v; // blocks knobs notes settings damaged window live saves killed copies switched
        else if (a == "--shard") {
            char more = 0;
            if (std::sscanf(v.c_str(), "%zu/%zu%c", &shard, &shards, &more) != 2 || shard >= shards) return usage("--shard " + v);
        }
        else if (a == "--out") g_out.open(v);
        else return usage(a);
    }
    const std::set<std::string> known = {"", "blocks", "knobs", "notes", "settings", "damaged", "window", "live", "saves", "killed", "copies", "switched"};
    if (!known.count(g_check)) return usage("--check " + g_check);
    if (!format.empty() && format != "vst3" && format != "clap") return usage("--format " + format);
#ifdef HELPER_PATH
    setVariable("AESTRA_PLUGIN_HOST_PATH", HELPER_PATH);
#endif
    auto& manager = PluginManager::getInstance();
    if (!manager.initialize()) return 1;
    auto& scanner = manager.getScanner();
    scanner.setFirstLoadWarningCallback([](const std::filesystem::path&, const std::string&) { return true; });
    OfflineRenderMode::setActive(true);
    std::map<std::string, int> perFile, listed;
    for (const auto& info : scanner.scanBlocking()) {
        if (info.format == PluginFormat::Internal) continue;
        const std::string f = info.format == PluginFormat::VST3 ? "vst3" : "clap";
        if ((!only.empty() && lower(info.name).find(only) == std::string::npos) || (!format.empty() && f != format)) continue;
        if (only.empty() && ++perFile[info.path.u8string()] > 4) continue; // a file can hold two hundred plugins: four of each
        if (++listed[f + " " + info.id] == 2) {
            std::cout << "FAIL | " << f << " | " << info.name << " | listed once | twice" << std::endl;
            if (g_out) g_out << "FAIL | " << f << " | " << info.name << " | listed once | twice" << std::endl;
            ++g_failures;
        }
        if (listed[f + " " + info.id] > 1) continue;
        size_t name = 0; // by name, not by place in the list: a file one run fails to scan would move all the others
        for (const char c : f + info.id) name = name * 31 + static_cast<unsigned char>(c);
        if (name % shards != shard) continue;
        Bench{manager, info, info.type == PluginType::Instrument, f + " | " + info.name, {}}.run();
    }
    manager.shutdown();
    std::cout << (g_failures ? "FAILED " : "OK ") << g_failures << std::endl;
    return g_failures ? 1 : 0;
}
