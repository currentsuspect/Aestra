// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once
// An audio pattern's clip-editor pieces as project JSON (AudioPieces.h). Kept out of ProjectSerializer.cpp, which is
// size-pinned. Absent or malformed input loads as "no pieces": the clip then plays its source as before.
#include "AestraJSON.h"
#include "Models/AudioPieces.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Aestra {
namespace Audio {

/// Null JSON when there are no pieces, so untouched projects stay byte-identical.
inline JSON audioPiecesToJson(const AudioPieceList& list) {
    if (!list.active())
        return JSON();
    JSON out = JSON::object();
    JSON cuts = JSON::array();
    for (uint64_t c : list.cuts)
        cuts.push(JSON(static_cast<double>(c)));
    out.set("cuts", cuts);
    JSON items = JSON::array();
    for (const AudioPiece& p : list.pieces) {
        JSON it = JSON::object();
        it.set("start", JSON(static_cast<double>(p.start)));
        it.set("length", JSON(static_cast<double>(p.length)));
        if (p.reversed)
            it.set("reversed", JSON(true));
        if (p.gainDb != 0.0f)
            it.set("gainDb", JSON(static_cast<double>(p.gainDb)));
        if (p.pitchSemitones != 0.0f)
            it.set("pitch", JSON(static_cast<double>(p.pitchSemitones)));
        items.push(it);
    }
    out.set("pieces", items);
    out.set("sliceFadeMs", JSON(static_cast<double>(list.sliceFadeMs)));
    return out;
}

/// Read the "pieces" object of an audio pattern. Pieces past the source's end are dropped.
inline AudioPieceList audioPiecesFromJson(const JSON& patternJson, uint64_t sourceFrames) {
    constexpr size_t kMaxPieces = 4096;
    AudioPieceList list;
    if (!patternJson.has("pieces") || !patternJson["pieces"].isObject())
        return list;
    const JSON& j = patternJson["pieces"];
    const auto num = [](const JSON& o, const char* key, double lo, double hi, double def) {
        if (!o.has(key) || !o[key].isNumber())
            return def;
        const double v = o[key].asNumber();
        return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : def;
    };
    const double maxFrame = sourceFrames > 0 ? static_cast<double>(sourceFrames) : 1.0e15;
    if (j.has("cuts") && j["cuts"].isArray()) {
        const JSON& cuts = j["cuts"];
        for (size_t i = 0; i < cuts.size() && i < kMaxPieces; ++i)
            if (cuts[i].isNumber() && std::isfinite(cuts[i].asNumber()) && cuts[i].asNumber() > 0.0 &&
                cuts[i].asNumber() < maxFrame)
                list.cuts.push_back(static_cast<uint64_t>(cuts[i].asNumber()));
        std::sort(list.cuts.begin(), list.cuts.end());
        list.cuts.erase(std::unique(list.cuts.begin(), list.cuts.end()), list.cuts.end());
    }
    if (j.has("pieces") && j["pieces"].isArray()) {
        const JSON& items = j["pieces"];
        for (size_t i = 0; i < items.size() && list.pieces.size() < kMaxPieces; ++i) {
            if (!items[i].isObject())
                continue;
            AudioPiece p;
            p.start = static_cast<uint64_t>(num(items[i], "start", 0.0, maxFrame, 0.0));
            p.length = static_cast<uint64_t>(num(items[i], "length", 0.0, maxFrame, 0.0));
            if (p.length == 0 || (sourceFrames > 0 && p.end() > sourceFrames))
                continue;
            p.reversed = items[i].has("reversed") && items[i]["reversed"].isBool() && items[i]["reversed"].asBool();
            p.gainDb = static_cast<float>(num(items[i], "gainDb", -60.0, 24.0, 0.0));
            p.pitchSemitones = static_cast<float>(num(items[i], "pitch", -24.0, 24.0, 0.0));
            list.pieces.push_back(p);
        }
    }
    list.sliceFadeMs = static_cast<float>(num(j, "sliceFadeMs", 0.0, 100.0, 2.0));
    return list;
}

} // namespace Audio
} // namespace Aestra
