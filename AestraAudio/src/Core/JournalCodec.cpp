#include "Core/JournalCodec.h"

#include "AestraFile.h"
#include "AestraLog.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <utility>

namespace Aestra::Audio {

namespace {

uint64_t fnv1a64Bytes(const std::string& data) {
    uint64_t hash = 1469598103934665603ull;
    for (const unsigned char c : data) {
        hash ^= c;
        hash *= 1099511628211ull;
    }
    return hash;
}

uint32_t crc32Of(const std::string& data) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (const unsigned char c : data)
        crc = table[(crc ^ c) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

bool jsonEqual(const JSON& a, const JSON& b) {
    if (a.isObject() && b.isObject()) {
        if (a.size() != b.size())
            return false;
        for (const auto& [key, value] : a.asObject()) {
            if (!b.has(key) || !jsonEqual(value, b[key]))
                return false;
        }
        return true;
    }
    if (a.isArray() && b.isArray()) {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (!jsonEqual(a[i], b[i]))
                return false;
        }
        return true;
    }
    if (a.isString() && b.isString())
        return a.asString() == b.asString();
    if (a.isNumber() && b.isNumber())
        return a.asNumber() == b.asNumber();
    if (a.isBool() && b.isBool())
        return a.asBool() == b.asBool();
    return a.isNull() && b.isNull();
}

JSON deepCopy(const JSON& v) {
    if (v.isObject()) {
        JSON out = JSON::object();
        for (const auto& [k, val] : v.asObject())
            out.set(k, deepCopy(val));
        return out;
    }
    if (v.isArray()) {
        JSON out = JSON::array();
        for (const JSON& e : v.asArray())
            out.push(deepCopy(e));
        return out;
    }
    return v;
}

JSON setOp(const JSON& path, const JSON& value) {
    JSON op = JSON::object();
    op.set("op", JSON("set"));
    op.set("path", deepCopy(path));
    op.set("value", deepCopy(value));
    return op;
}

JSON delOp(const JSON& path) {
    JSON op = JSON::object();
    op.set("op", JSON("del"));
    op.set("path", deepCopy(path));
    return op;
}

void diffInto(const JSON& base, const JSON& target, JSON& path, JSON& ops) {
    if (jsonEqual(base, target))
        return;
    if (base.isObject() && target.isObject()) {
        for (const auto& [key, baseValue] : base.asObject()) {
            JSON childPath = deepCopy(path);
            childPath.push(JSON(key));
            if (!target.has(key))
                ops.push(delOp(childPath));
            else
                diffInto(baseValue, target[key], childPath, ops);
        }
        for (const auto& [key, targetValue] : target.asObject()) {
            if (base.has(key))
                continue;
            JSON childPath = deepCopy(path);
            childPath.push(JSON(key));
            ops.push(setOp(childPath, targetValue));
        }
        return;
    }
    if (base.isArray() && target.isArray() && base.size() == target.size()) {
        for (size_t i = 0; i < base.size(); ++i) {
            JSON childPath = deepCopy(path);
            childPath.push(JSON(static_cast<double>(i)));
            diffInto(base[i], target[i], childPath, ops);
        }
        return;
    }
    ops.push(setOp(path, target));
}

bool applyInto(JSON& node, const JSON& path, size_t index, const JSON& op) {
    const bool isSet = op["op"].asString() == "set";
    if (index == path.size()) {
        if (!isSet)
            return false;
        node = op["value"];
        return true;
    }
    const JSON& seg = path[index];
    const bool last = index + 1 == path.size();
    if (node.isObject()) {
        if (!seg.isString())
            return false;
        const std::string& key = seg.asString();
        if (last) {
            if (isSet) {
                node.set(key, op["value"]);
                return true;
            }
            if (!node.has(key))
                return false;
            JSON copy = JSON::object();
            for (const auto& [k, v] : node.asObject()) {
                if (k != key)
                    copy.set(k, v);
            }
            node = copy;
            return true;
        }
        if (!node.has(key))
            return false;
        JSON child = node[key];
        if (!applyInto(child, path, index + 1, op))
            return false;
        node.set(key, child);
        return true;
    }
    if (node.isArray()) {
        if (!seg.isNumber())
            return false;
        const size_t i = static_cast<size_t>(seg.asNumber());
        if (i >= node.size())
            return false;
        if (last) {
            if (!isSet)
                return false;
            JSON copy = JSON::array();
            for (size_t j = 0; j < node.size(); ++j)
                copy.push(j == i ? op["value"] : node[j]);
            node = copy;
            return true;
        }
        JSON child = node[i];
        if (!applyInto(child, path, index + 1, op))
            return false;
        JSON copy = JSON::array();
        for (size_t j = 0; j < node.size(); ++j)
            copy.push(j == i ? child : node[j]);
        node = copy;
        return true;
    }
    return false;
}

void putU32(std::string& out, uint32_t v) {
    out.append(reinterpret_cast<const char*>(&v), sizeof(v));
}

void putU64(std::string& out, uint64_t v) {
    out.append(reinterpret_cast<const char*>(&v), sizeof(v));
}

uint32_t getU32(const std::string& data, size_t at) {
    uint32_t v = 0;
    std::memcpy(&v, data.data() + at, sizeof(v));
    return v;
}

uint64_t getU64(const std::string& data, size_t at) {
    uint64_t v = 0;
    std::memcpy(&v, data.data() + at, sizeof(v));
    return v;
}

std::string encodeFrame(const JournalCodec::Frame& frame) {
    std::string out;
    out += "AJR1";
    out.push_back(frame.kind);
    putU64(out, frame.seq);
    putU64(out, frame.baseHash);
    putU64(out, frame.wallMs);
    putU32(out, static_cast<uint32_t>(frame.payload.size()));
    putU32(out, crc32Of(frame.payload));
    out += frame.payload;
    return out;
}

} // namespace

uint64_t JournalCodec::canonicalHash(const JSON& root) {
    JSON copy = deepCopy(root);
    JSON integrity = JSON::object();
    integrity.set("algo", JSON("fnv1a64"));
    integrity.set("hash", JSON(""));
    copy.set("integrity", integrity);
    return fnv1a64Bytes(copy.toString(0));
}

std::string JournalCodec::canonicalHashHex(const JSON& root) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(canonicalHash(root)));
    return buf;
}

JSON JournalCodec::diffTrees(const JSON& base, const JSON& target) {
    JSON patch = JSON::object();
    JSON ops = JSON::array();
    JSON path = JSON::array();
    diffInto(base, target, path, ops);
    patch.set("ops", ops);
    return patch;
}

bool JournalCodec::applyPatch(JSON& root, const JSON& patch) {
    if (!patch.isObject() || !patch.has("ops") || !patch["ops"].isArray())
        return false;
    for (const JSON& op : patch["ops"].asArray()) {
        if (!op.isObject() || !op.has("op") || !op["op"].isString() || !op.has("path") || !op["path"].isArray())
            return false;
        const std::string kind = op["op"].asString();
        if (kind != "set" && kind != "del")
            return false;
        if (kind == "set" && !op.has("value"))
            return false;
        if (!applyInto(root, op["path"], 0, op))
            return false;
    }
    return true;
}

bool JournalCodec::patchTouchesPluginState(const JSON& patch) {
    if (!patch.isObject() || !patch.has("ops") || !patch["ops"].isArray())
        return false;
    for (const JSON& op : patch["ops"].asArray()) {
        if (!op.isObject() || !op.has("path") || !op["path"].isArray())
            continue;
        for (const JSON& seg : op["path"].asArray()) {
            if (!seg.isString())
                continue;
            const std::string& s = seg.asString();
            if (s == "pluginStateHex" || s == "effectChainStateHex")
                return true;
        }
    }
    return false;
}

namespace {
// A new song's folder is made by whoever writes there first, and that is often the journal.
void makeFolderFor(const std::string& path) {
    std::error_code ec; // if it cannot be made, opening the file fails and is reported
    if (const auto folder = std::filesystem::path(path).parent_path(); !folder.empty())
        std::filesystem::create_directories(folder, ec);
}
} // namespace

bool JournalCodec::appendFrame(const std::string& path, const Frame& frame) {
    makeFolderFor(path);
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (!out)
        return false;
    const std::string bytes = encodeFrame(frame);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out)
        return false;
    return syncOfstream(out, path);
}

bool JournalCodec::writeFrameFile(const std::string& path, const Frame& frame) {
    const std::string tmpPath = path + ".tmp";
    makeFolderFor(path);
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        const std::string bytes = encodeFrame(frame);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out || !syncOfstream(out, tmpPath))
            return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmpPath, path, ec);
    if (ec) {
        std::error_code rmEc;
        std::filesystem::remove(tmpPath, rmEc);
        return false;
    }
    return true;
}

std::vector<JournalCodec::Frame> JournalCodec::readFrames(const std::string& path, bool& tornTail) {
    tornTail = false;
    std::vector<Frame> frames;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        return frames;
    const std::streamoff size = in.tellg();
    constexpr std::streamoff kMaxJournalBytes = 64 * 1024 * 1024;
    if (size < 0 || size > kMaxJournalBytes) {
        tornTail = true;
        return frames;
    }
    in.seekg(0);
    std::string data(static_cast<size_t>(size), '\0');
    if (size > 0 && !in.read(data.data(), size)) {
        tornTail = true;
        return frames;
    }
    size_t at = 0;
    while (at < data.size()) {
        if (data.size() - at < kHeaderBytes || data.compare(at, 4, "AJR1") != 0) {
            tornTail = true;
            break;
        }
        const char kind = data[at + 4];
        const uint32_t len = getU32(data, at + 29);
        const uint32_t crc = getU32(data, at + 33);
        if ((kind != kFullFrame && kind != kDiffFrame) || at + kHeaderBytes + len > data.size()) {
            tornTail = true;
            break;
        }
        Frame frame;
        frame.kind = kind;
        frame.seq = getU64(data, at + 5);
        frame.baseHash = getU64(data, at + 13);
        frame.wallMs = getU64(data, at + 21);
        frame.payload = data.substr(at + kHeaderBytes, len);
        if (crc32Of(frame.payload) != crc) {
            tornTail = true;
            break;
        }
        frames.push_back(std::move(frame));
        at += kHeaderBytes + len;
    }
    return frames;
}

bool JournalCodec::replayToSnapshot(const std::string& journalPath, std::string& outSnapshotJson,
                                    uint64_t& outRecoveredUpToMs) {
    outRecoveredUpToMs = 0;
    bool tornTail = false;
    const std::vector<Frame> frames = readFrames(journalPath, tornTail);
    JSON current;
    uint64_t currentHash = 0;
    uint64_t lastSeq = 0;
    bool haveBase = false;
    bool haveSeq = false;
    uint64_t appliedUpTo = 0;
    for (const Frame& frame : frames) {
        // Files from before AUD-10 can hold one session after another: frame 1 with a whole song starts the next one.
        const bool nextSession = frame.seq == 1 && frame.kind == kFullFrame;
        if (haveSeq && frame.seq != lastSeq + 1 && !nextSession)
            break;
        JSON root;
        if (frame.kind == kFullFrame) {
            try {
                root = JSON::parse(frame.payload);
            } catch (...) {
                break;
            }
            if (!root.isObject())
                break;
            const uint64_t hash = canonicalHash(root);
            if (hash != frame.baseHash)
                break;
            if (root.has("integrity") && root["integrity"].isObject() && root["integrity"].has("hash") &&
                root["integrity"]["hash"].isString()) {
                char buf[17];
                std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
                if (root["integrity"]["hash"].asString() != buf)
                    break;
            }
            current = root;
            currentHash = hash;
            haveBase = true;
        } else {
            if (!haveBase || frame.baseHash != currentHash)
                break;
            JSON patch;
            try {
                patch = JSON::parse(frame.payload);
            } catch (...) {
                break;
            }
            if (!applyPatch(current, patch))
                break;
            currentHash = canonicalHash(current);
        }
        haveSeq = true;
        lastSeq = frame.seq;
        appliedUpTo = frame.wallMs;
    }
    if (!haveBase)
        return false;
    outSnapshotJson = current.toString(0);
    outRecoveredUpToMs = appliedUpTo;
    return true;
}

} // namespace Aestra::Audio
