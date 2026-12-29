// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "OggDecoders.h"

#include <opusfile.h>
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <vector>

namespace Aestra {
namespace Audio {
namespace {

constexpr std::streamoff kMaxFileBytes = 512ll << 20; // days of music; and what stb_vorbis can count in an int

/// One open Ogg file as a miniaudio data source. The file is held compressed in memory, so both libraries read it the
/// same way on every system, whatever is in its name.
struct OggSource {
    ma_data_source_base base; ///< first: miniaudio casts to it
    std::vector<unsigned char> file;
    stb_vorbis* vorbis = nullptr;
    OggOpusFile* opus = nullptr;
    ma_uint32 channels = 0, rate = 0;
    ma_uint64 cursor = 0, length = 0;

    ~OggSource() {
        if (vorbis) stb_vorbis_close(vorbis);
        if (opus) op_free(opus);
    }

    bool open() {
        if (opus = op_open_memory(file.data(), file.size(), nullptr); opus) {
            const ogg_int64_t total = op_pcm_total(opus, -1);
            channels = 2; // opusfile mixes anything to stereo, also a stream that changes on the way
            rate = 48000; // Opus is always decoded at this rate
            length = total > 0 ? static_cast<ma_uint64>(total) : 0;
        } else if (vorbis = stb_vorbis_open_memory(file.data(), static_cast<int>(file.size()), nullptr, nullptr); vorbis) {
            const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
            channels = static_cast<ma_uint32>(std::max(0, info.channels));
            rate = info.sample_rate;
            length = stb_vorbis_stream_length_in_samples(vorbis);
        }
        return length > 0 && rate > 0 && channels > 0 && channels <= MA_MAX_CHANNELS;
    }

    ma_uint64 read(float* out, ma_uint64 frames) {
        ma_uint64 done = 0;
        while (done < frames) {
            const int space = static_cast<int>(std::min<ma_uint64>((frames - done) * channels, 1 << 16));
            int got = 0;
            if (vorbis) got = stb_vorbis_get_samples_float_interleaved(vorbis, static_cast<int>(channels), out, space);
            else do got = op_read_float_stereo(opus, out, space); while (got == OP_HOLE); // a missing page: go on after it
            if (got <= 0) break;
            out += static_cast<size_t>(got) * channels;
            done += static_cast<ma_uint64>(got);
        }
        cursor += done;
        return done;
    }

    bool seek(ma_uint64 frame) {
        frame = std::min(frame, length);
        const bool ok = vorbis ? stb_vorbis_seek(vorbis, static_cast<unsigned>(std::min<ma_uint64>(frame, length - 1))) != 0
                               : op_pcm_seek(opus, static_cast<ogg_int64_t>(frame)) == 0;
        if (ok) cursor = frame;
        return ok;
    }
};

OggSource* self(ma_data_source* source) { return static_cast<OggSource*>(source); }

ma_result onRead(ma_data_source* source, void* out, ma_uint64 frames, ma_uint64* read) {
    const ma_uint64 got = self(source)->read(static_cast<float*>(out), frames);
    if (read) *read = got;
    return got == 0 ? MA_AT_END : MA_SUCCESS;
}
ma_result onSeek(ma_data_source* source, ma_uint64 frame) { return self(source)->seek(frame) ? MA_SUCCESS : MA_ERROR; }
ma_result onFormat(ma_data_source* source, ma_format* format, ma_uint32* channels, ma_uint32* rate, ma_channel* map, size_t mapCap) {
    if (format) *format = ma_format_f32;
    if (channels) *channels = self(source)->channels;
    if (rate) *rate = self(source)->rate;
    if (map) ma_channel_map_init_standard(ma_standard_channel_map_vorbis, map, mapCap, self(source)->channels);
    return MA_SUCCESS;
}
ma_result onCursor(ma_data_source* source, ma_uint64* cursor) {
    *cursor = self(source)->cursor;
    return MA_SUCCESS;
}
ma_result onLength(ma_data_source* source, ma_uint64* length) {
    *length = self(source)->length;
    return MA_SUCCESS;
}

ma_data_source_vtable g_source = {onRead, onSeek, onFormat, onCursor, onLength, nullptr, 0};

ma_result openPath(const std::filesystem::path& path, ma_data_source** out) {
    *out = nullptr;
    try {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
        if (size <= 0 || size > kMaxFileBytes) return MA_INVALID_FILE;
        auto source = std::make_unique<OggSource>();
        source->file.resize(static_cast<size_t>(size));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(source->file.data()), size) || !source->open()) return MA_INVALID_FILE;
        ma_data_source_config config = ma_data_source_config_init();
        config.vtable = &g_source;
        if (const ma_result result = ma_data_source_init(&config, &source->base); result != MA_SUCCESS) return result;
        *out = source.release();
        return MA_SUCCESS;
    } catch (const std::bad_alloc&) {
        return MA_OUT_OF_MEMORY;
    }
}

ma_result openFile(void*, const char* path, const ma_decoding_backend_config*, const ma_allocation_callbacks*, ma_data_source** out) {
    return openPath(std::filesystem::path(path), out);
}
ma_result openFileW(void*, const wchar_t* path, const ma_decoding_backend_config*, const ma_allocation_callbacks*, ma_data_source** out) {
    return openPath(std::filesystem::path(path), out);
}
void closeFile(void*, ma_data_source* source, const ma_allocation_callbacks*) {
    ma_data_source_uninit(&self(source)->base);
    delete self(source);
}

ma_decoding_backend_vtable g_ogg = {nullptr, openFile, openFileW, nullptr, closeFile};
ma_decoding_backend_vtable* g_backends[] = {&g_ogg};

} // namespace

void addOggDecoders(ma_decoder_config& config, const std::string& path) {
    const size_t dot = path.find_last_of('.');
    std::string ending = dot == std::string::npos ? std::string() : path.substr(dot + 1);
    std::transform(ending.begin(), ending.end(), ending.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ending != "ogg" && ending != "oga" && ending != "opus") return;
    config.ppCustomBackendVTables = g_backends;
    config.customBackendCount = 1;
}

} // namespace Audio
} // namespace Aestra
