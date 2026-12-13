#pragma once

#include "AestraJSON.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Aestra::Audio {

// SPEC-033: append-only state journal frames over canonical project JSON.
// A journal is a chain of frames: a full snapshot ('F'), then diffs ('D')
// whose baseHash pins the canonical hash of the tree they apply to. Replay
// stops at the first invalid frame (torn tail, CRC mismatch, hash-chain
// break) and yields the last valid state — exact by construction.
class JournalCodec {
public:
    struct Frame {
        char kind{'F'};
        uint64_t seq{0};
        uint64_t baseHash{0};
        uint64_t wallMs{0};
        std::string payload;
    };

    static constexpr char kFullFrame = 'F';
    static constexpr char kDiffFrame = 'D';
    static constexpr size_t kHeaderBytes = 37;

    // FNV-1a64 over the canonical compact form with the integrity slot
    // pinned to "" — identical computation to the serializer's integrity
    // hash (pinned by test against a serializer-stamped file).
    static uint64_t canonicalHash(const JSON& root);
    static std::string canonicalHashHex(const JSON& root);

    static JSON diffTrees(const JSON& base, const JSON& target);
    static bool applyPatch(JSON& root, const JSON& patch);
    static bool patchTouchesPluginState(const JSON& patch);

    static bool appendFrame(const std::string& path, const Frame& frame);
    static bool writeFrameFile(const std::string& path, const Frame& frame);
    static std::vector<Frame> readFrames(const std::string& path, bool& tornTail);

    static bool replayToSnapshot(const std::string& journalPath, std::string& outSnapshotJson,
                                 uint64_t& outRecoveredUpToMs);
};

} // namespace Aestra::Audio
