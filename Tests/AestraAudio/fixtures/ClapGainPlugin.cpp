// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A CLAP effect with one parameter, Gain, that the helper can load, play and move: the fixture for
// parameters through the sandbox (V82-H7). Output = input x gain. Two read-only parameters report the transport the
// host gave the last block: Host Tempo (bpm / 1000) and Host Playing (1 or 0), so a test can see tempo arrive.
// Its saved state is "gain overlaps strays": what the gain is, how often a flush met a block, and how often one came on a
// thread that is not the audio thread. AESTRA_TEST_GAIN_BLOCK_MS makes a block take that long, AESTRA_TEST_GAIN_NEEDS_BLOCK
// makes Gain a knob that only a block may bring (CLAP_PARAM_REQUIRES_PROCESS). AESTRA_TEST_GAIN_WINDOW: see windowMoves().
#include <atomic>
#include <chrono>
#include <clap/clap.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace {
constexpr clap_id kGainId = 7;
constexpr clap_id kTempoId = 8;
constexpr clap_id kPlayingId = 9;
const char* const kFeatures[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, nullptr};
const clap_plugin_descriptor_t kDescriptor = {
    CLAP_VERSION_INIT, "test.aestra.gain", "Gain Fixture", "Aestra Tests", nullptr, nullptr, nullptr, "1.0.0", "",
    kFeatures};

struct Gain {
    clap_plugin_t plugin;
    double gain = 0.5;
    double hostTempo = 0.0; // 0: no transport yet
    double hostPlaying = 0.0;
    const clap_host_t* host = nullptr;
    std::atomic<bool> inBlock{false};
    std::atomic<int> overlaps{0}, strays{0};
    std::atomic<bool> presetPicked{false};
};
Gain* self(const clap_plugin_t* p) {
    return static_cast<Gain*>(p->plugin_data);
}

void applyEvents(Gain* g, const clap_input_events_t* in) {
    if (!in)
        return;
    for (uint32_t i = 0, n = in->size(in); i < n; ++i) {
        const clap_event_header_t* e = in->get(in, i);
        if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_PARAM_VALUE) {
            const auto* v = reinterpret_cast<const clap_event_param_value_t*>(e);
            if (v->param_id == kGainId)
                g->gain = v->value;
        }
    }
}

// --- params ---
uint32_t paramCount(const clap_plugin_t*) {
    return 3;
}
bool paramInfo(const clap_plugin_t*, uint32_t index, clap_param_info_t* info) {
    if (index > 2)
        return false;
    std::memset(info, 0, sizeof(*info));
    info->min_value = 0.0;
    info->max_value = 1.0;
    if (index == 0) {
        info->id = kGainId;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        if (std::getenv("AESTRA_TEST_GAIN_NEEDS_BLOCK")) info->flags |= CLAP_PARAM_REQUIRES_PROCESS;
        std::snprintf(info->name, sizeof(info->name), "Gain");
        info->default_value = 0.5;
    } else {
        info->id = index == 1 ? kTempoId : kPlayingId;
        info->flags = CLAP_PARAM_IS_READONLY;
        std::snprintf(info->name, sizeof(info->name), index == 1 ? "Host Tempo" : "Host Playing");
    }
    return true;
}
bool paramValue(const clap_plugin_t* p, clap_id id, double* out) {
    const Gain* g = self(p);
    if (id == kGainId)
        *out = g->gain;
    else if (id == kTempoId)
        *out = g->hostTempo / 1000.0;
    else if (id == kPlayingId)
        *out = g->hostPlaying;
    else
        return false;
    return true;
}
bool valueToText(const clap_plugin_t*, clap_id id, double value, char* out, uint32_t size) {
    if (id != kGainId && id != kTempoId && id != kPlayingId)
        return false;
    std::snprintf(out, size, "%.2f", value);
    return true;
}
bool textToValue(const clap_plugin_t*, clap_id id, const char* text, double* out) {
    if (id != kGainId)
        return false;
    *out = std::atof(text);
    return true;
}
void flush(const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t*) {
    Gain* g = self(p);
    if (g->inBlock) ++g->overlaps;
    const auto* threads = static_cast<const clap_host_thread_check_t*>(g->host->get_extension(g->host, CLAP_EXT_THREAD_CHECK));
    if (threads && !threads->is_audio_thread(g->host)) ++g->strays;
    applyEvents(g, in);
}
bool save(const clap_plugin_t* p, const clap_ostream_t* stream) {
    char text[64];
    const int n = std::snprintf(text, sizeof text, "%.4f %d %d", self(p)->gain, self(p)->overlaps.load(), self(p)->strays.load());
    return stream->write(stream, text, static_cast<uint64_t>(n)) == n;
}
bool restore(const clap_plugin_t* p, const clap_istream_t* stream) {
    char text[64] = {};
    if (stream->read(stream, text, sizeof text - 1) <= 0) return false;
    self(p)->gain = std::atof(text);
    return true;
}
const clap_plugin_state_t kState = {save, restore};
const clap_plugin_params_t kParams = {paramCount, paramInfo, paramValue, valueToText, textToValue, flush};

// --- audio ports: one stereo in, one stereo out ---
uint32_t portCount(const clap_plugin_t*, bool) {
    return 1;
}
bool portInfo(const clap_plugin_t*, uint32_t index, bool isInput, clap_audio_port_info_t* info) {
    if (index != 0)
        return false;
    std::memset(info, 0, sizeof(*info));
    info->id = isInput ? 0 : 1;
    std::snprintf(info->name, sizeof(info->name), isInput ? "In" : "Out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports_t kPorts = {portCount, portInfo};

// --- the plugin ---
bool init(const clap_plugin_t*) {
    return true;
}
void destroy(const clap_plugin_t* p) {
    delete self(p);
}
bool activate(const clap_plugin_t*, double, uint32_t, uint32_t) {
    return true;
}
void deactivate(const clap_plugin_t*) {}
bool startProcessing(const clap_plugin_t*) {
    return true;
}
void stopProcessing(const clap_plugin_t*) {}
void reset(const clap_plugin_t*) {}
// AESTRA_TEST_GAIN_WINDOW: setting Gain to one of these stands for the user doing something in the plugin's own window.
constexpr double kTurnsTheKnob = 0.8125, kPicksAPreset = 0.875, kOnlyMetersMove = 0.9375;
void sendValue(const clap_output_events_t* out, clap_id id, double value) {
    clap_event_param_value_t e;
    std::memset(&e, 0, sizeof e);
    e.header.size = sizeof e;
    e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e.header.type = CLAP_EVENT_PARAM_VALUE;
    e.param_id = id;
    e.note_id = e.port_index = e.channel = e.key = -1;
    e.value = value;
    out->try_push(out, &e.header);
}
void windowMoves(Gain* g, const clap_output_events_t* out) {
    if (!std::getenv("AESTRA_TEST_GAIN_WINDOW")) return;
    if (g->gain != kTurnsTheKnob && g->gain != kPicksAPreset && g->gain != kOnlyMetersMove) return;
    if (g->gain == kTurnsTheKnob) sendValue(out, kGainId, 0.25);
    if (g->gain == kOnlyMetersMove) sendValue(out, kTempoId, 0.5);
    if (g->gain == kPicksAPreset) {
        g->presetPicked = true;
        g->host->request_callback(g->host); // mark_dirty() belongs to the main thread
    }
    g->gain = 0.25;
}
clap_process_status process(const clap_plugin_t* p, const clap_process_t* proc) {
    Gain* g = self(p);
    struct Inside {
        std::atomic<bool>& flag;
        explicit Inside(std::atomic<bool>& f) : flag(f) { flag = true; }
        ~Inside() { flag = false; }
    } inside(g->inBlock);
    if (const char* work = std::getenv("AESTRA_TEST_GAIN_BLOCK_MS")) { // busy, not asleep: a Windows sleep lasts up to 15.6 ms
        const auto done = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::atoi(work));
        while (std::chrono::steady_clock::now() < done) {}
    }
    applyEvents(g, proc->in_events);
    windowMoves(g, proc->out_events);
    if (proc->transport && (proc->transport->flags & CLAP_TRANSPORT_HAS_TEMPO)) {
        g->hostTempo = proc->transport->tempo;
        g->hostPlaying = (proc->transport->flags & CLAP_TRANSPORT_IS_PLAYING) ? 1.0 : 0.0;
    } else {
        g->hostTempo = 0.0;
        g->hostPlaying = 0.0;
    }
    if (proc->audio_inputs_count < 1 || proc->audio_outputs_count < 1)
        return CLAP_PROCESS_CONTINUE;
    const auto& in = proc->audio_inputs[0];
    const auto& out = proc->audio_outputs[0];
    for (uint32_t c = 0; c < out.channel_count; ++c) {
        const float* src = c < in.channel_count ? in.data32[c] : nullptr;
        for (uint32_t i = 0; i < proc->frames_count; ++i) {
            out.data32[c][i] = src ? static_cast<float>(src[i] * g->gain) : 0.0f;
        }
    }
    return CLAP_PROCESS_CONTINUE;
}
const void* extension(const clap_plugin_t*, const char* id) {
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0)
        return &kParams;
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0)
        return &kPorts;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)
        return &kState;
    return nullptr;
}
void onMainThread(const clap_plugin_t* p) {
    Gain* g = self(p);
    if (!g->presetPicked.exchange(false)) return;
    if (const auto* state = static_cast<const clap_host_state_t*>(g->host->get_extension(g->host, CLAP_EXT_STATE)))
        state->mark_dirty(g->host);
}

uint32_t count(const clap_plugin_factory_t*) {
    return 1;
}
const clap_plugin_descriptor_t* descriptor(const clap_plugin_factory_t*, uint32_t i) {
    return i == 0 ? &kDescriptor : nullptr;
}
const clap_plugin_t* create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    if (std::strcmp(id, kDescriptor.id) != 0)
        return nullptr;
    auto* g = new Gain();
    g->host = host;
    g->plugin = {&kDescriptor,   g,     init,    destroy,   activate,    deactivate, startProcessing,
                 stopProcessing, reset, process, extension, onMainThread};
    return &g->plugin;
}

const clap_plugin_factory_t kFactory = {count, descriptor, create};
bool entryInit(const char*) {
    return true;
}
void entryDeinit() {}
const void* getFactory(const char* id) {
    return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &kFactory : nullptr;
}
} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, entryInit, entryDeinit, getFactory};
