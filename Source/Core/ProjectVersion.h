#pragma once

#include "AestraJSON.h"

#include <cmath>

namespace Aestra {

/// The project file versions this Aestra opens, and how a file's version is read: one rule for the project loader
/// and for anything that must know, without loading it, whether the loader would open a file.
namespace ProjectVersion {

constexpr int kCurrent = 4; // v4: automation tension is audible (V8-A6)
constexpr int kMinSupported = 1;

/// The version kept in @p root (a parsed project file), read as the loader reads it: 0 when it has none.
inline int of(const JSON& root) {
    if (root.isObject() && root.has("version") && root["version"].isNumber() &&
        std::isfinite(root["version"].asNumber()))
        return root["version"].asInt();
    return 0;
}

/// True when the loader opens a project file of version @p version.
inline bool isSupported(int version) {
    return version >= kMinSupported && version <= kCurrent;
}

} // namespace ProjectVersion
} // namespace Aestra
