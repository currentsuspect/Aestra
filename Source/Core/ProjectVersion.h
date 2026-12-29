#pragma once

#include "AestraJSON.h"

#include <cmath>

namespace Aestra {

/// The project file versions this Aestra opens, and how a file's version is read: one rule for the project loader
/// and for anything that must know, without loading it, whether the loader would open a file.
namespace ProjectVersion {

constexpr int kCurrent = 4; // v4: automation tension is audible (V8-A6)
constexpr int kMinSupported = 1;

/// The oldest version whose Aestra opens what this one saves, kept in the file: an older Aestra has no way to know
/// what a later version changed, so the later one says it. Leave it alone when a new version only adds; raise it to
/// kCurrent when an older Aestra would play the song wrong.
constexpr int kOpensWith = 4;
/// Raise it when a save gains something and kCurrent stays: an older Aestra opens the song but would drop that part,
/// so it must not save over the file.
constexpr int kRevision = 1;

constexpr const char* kOpensWithKey = "opensWith";
constexpr const char* kRevisionKey = "revision";

/// The version kept in @p root (a parsed project file), read as the loader reads it: 0 when it has none.
inline int of(const JSON& root) {
    if (root.isObject() && root.has("version") && root["version"].isNumber() &&
        std::isfinite(root["version"].asNumber()))
        return root["version"].asInt();
    return 0;
}

/// True when the loader opens the project file @p root: one of its own versions, or a newer one that says this
/// Aestra is new enough.
inline bool opens(const JSON& root) {
    const int version = of(root);
    if (version < kMinSupported) return false;
    if (version <= kCurrent) return true;
    if (!root.has(kOpensWithKey) || !root[kOpensWithKey].isNumber()) return false;
    const double oldest = root[kOpensWithKey].asNumber();
    return oldest >= kMinSupported && oldest <= kCurrent; // false for a NaN
}

/// True when a newer Aestra saved @p root, so it may hold what this one would drop on save.
inline bool isFromNewer(const JSON& root) {
    const int version = of(root);
    if (version != kCurrent) return version > kCurrent;
    return root.has(kRevisionKey) && root[kRevisionKey].isNumber() && root[kRevisionKey].asNumber() > kRevision;
}

/// Marks a file this Aestra is saving.
inline void write(JSON& root) {
    root.set("version", JSON(static_cast<double>(kCurrent)));
    root.set(kOpensWithKey, JSON(static_cast<double>(kOpensWith)));
    root.set(kRevisionKey, JSON(static_cast<double>(kRevision)));
}

} // namespace ProjectVersion
} // namespace Aestra
