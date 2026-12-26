// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "IO/MidiInputService.h"

#include "AestraLog.h"
#include "IO/MidiInputRouter.h"

#if defined(AESTRA_HAS_RTMIDI)
#include "RtMidi.h"
#endif

#include <algorithm>
#include <iterator>
#include <mutex>
#include <set>
#include <utility>

namespace Aestra {
namespace Audio {

#if defined(AESTRA_HAS_RTMIDI)

struct MidiInputService::Impl {
    /// What one port's callback needs. The router is only touched under sinkMutex.
    struct PortInput {
        MidiInputService* service{nullptr};
        MidiInputRouter router;
    };
    struct Port {
        std::unique_ptr<RtMidiIn> in;
        std::string name;
        std::unique_ptr<PortInput> input; ///< the callback's user data: must not move
    };
    std::vector<Port> ports;
    MidiInputService* owner{nullptr};
    // Each open port is its own RtMidiIn with its own callback thread, so with
    // multiple ports rtCallback runs concurrently. The engine's hardware queue
    // is SPSC; this mutex serializes sink invocations so the queue only ever
    // sees one producer at a time. MIDI callback threads only — the audio
    // thread never touches this lock.
    std::mutex sinkMutex;
    std::set<std::string> warnedPorts; ///< ports whose open failed and was already reported
    bool backendWarned = false;

    static void rtCallback(double /*deltaTime*/, std::vector<unsigned char>* message, void* userData) {
        auto* port = static_cast<PortInput*>(userData);
        if (port == nullptr || message == nullptr || !port->service->m_sink) {
            return;
        }
        MidiInputService* self = port->service;
        const auto translated = MidiInputService::translateMessage(message->data(), message->size());
        if (translated.has_value()) {
            const std::lock_guard<std::mutex> lock(self->m_impl->sinkMutex);
            // With no target instrument the router still ends what is held on the last one.
            port->router.handle(translated->status, translated->data1, translated->data2, self->targetUnit(),
                                self->m_sink);
        }
    }

    /// Close one port. Once its callback is cancelled, whatever was held on it is let go, or it would ring forever.
    void close(Port& port) {
        if (!port.in)
            return;
        port.in->cancelCallback();
        port.in->closePort();
        const std::lock_guard<std::mutex> lock(sinkMutex);
        if (port.input->service->m_sink)
            port.input->router.releaseAll(port.input->service->m_sink);
    }

    // Called again every few seconds by the UI (#456), so it also closes ports whose device has gone (a replugged
    // controller would otherwise match by name and keep its dead handle) and warns once per problem, not per poll.
    size_t openAllPorts(MidiInputService* service) {
        size_t opened = 0;
        try {
            RtMidiIn probe;
            const unsigned int count = probe.getPortCount();
            backendWarned = false;
            std::vector<std::string> present;
            for (unsigned int i = 0; i < count; ++i) {
                try {
                    present.push_back(probe.getPortName(i));
                } catch (const RtMidiError&) {
                }
            }
            for (auto it = ports.begin(); it != ports.end();) {
                if (std::find(present.begin(), present.end(), it->name) == present.end()) {
                    Log::info("[MidiInput] MIDI input gone: " + it->name);
                    close(*it);
                    it = ports.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto w = warnedPorts.begin(); w != warnedPorts.end();)
                w = std::find(present.begin(), present.end(), *w) == present.end() ? warnedPorts.erase(w) : std::next(w);
            for (unsigned int i = 0; i < count; ++i) {
                std::string name;
                try {
                    name = probe.getPortName(i);
                } catch (const RtMidiError&) {
                    continue;
                }
                // Skip ports we already hold open.
                bool alreadyOpen = false;
                for (const auto& p : ports) {
                    if (p.name == name) {
                        alreadyOpen = true;
                        break;
                    }
                }
                if (alreadyOpen) {
                    ++opened;
                    continue;
                }
                auto in = std::make_unique<RtMidiIn>();
                auto input = std::make_unique<PortInput>();
                input->service = service;
                try {
                    in->openPort(i, "Aestra In");
                    in->ignoreTypes(true, true, true); // sysex, timecode, active sensing
                    in->setCallback(&rtCallback, input.get());
                } catch (const RtMidiError& e) {
                    if (warnedPorts.insert(name).second)
                        Log::warning("[MidiInput] Failed to open port '" + name + "': " + e.getMessage());
                    continue;
                }
                warnedPorts.erase(name);
                Log::info("[MidiInput] Opened MIDI input: " + name);
                ports.push_back(Port{std::move(in), name, std::move(input)});
                ++opened;
            }
        } catch (const RtMidiError& e) {
            if (!backendWarned)
                Log::warning(std::string("[MidiInput] MIDI backend unavailable: ") + e.getMessage());
            backendWarned = true;
        }
        return opened;
    }

    void closeAll() {
        for (auto& p : ports)
            close(p);
        ports.clear();
    }
};

MidiInputService::MidiInputService() : m_impl(std::make_unique<Impl>()) {}

MidiInputService::~MidiInputService() {
    stop();
}

size_t MidiInputService::start(EventSink sink) {
    m_sink = std::move(sink);
    return m_impl->openAllPorts(this);
}

void MidiInputService::stop() {
    if (m_impl) {
        m_impl->closeAll();
    }
    m_sink = nullptr;
}

size_t MidiInputService::refreshPorts() {
    return m_impl->openAllPorts(this);
}

std::vector<std::string> MidiInputService::openPortNames() const {
    std::vector<std::string> names;
    names.reserve(m_impl->ports.size());
    for (const auto& p : m_impl->ports) {
        names.push_back(p.name);
    }
    return names;
}

#else // !AESTRA_HAS_RTMIDI — headless/core stub: API present, no backend.

struct MidiInputService::Impl {};

MidiInputService::MidiInputService() : m_impl(std::make_unique<Impl>()) {}
MidiInputService::~MidiInputService() = default;

size_t MidiInputService::start(EventSink sink) {
    m_sink = std::move(sink);
    return 0;
}

void MidiInputService::stop() {
    m_sink = nullptr;
}

size_t MidiInputService::refreshPorts() {
    return 0;
}

std::vector<std::string> MidiInputService::openPortNames() const {
    return {};
}

#endif

} // namespace Audio
} // namespace Aestra
