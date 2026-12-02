// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// PluginPaletteCatalog: what the mixer's plugin finder lists, built from the scanned catalog. Header-only and
// std-only, in the MixerPluginListPolicy mould, so the rules are table-tested without a window.
//
// A scan lists builds, not plugins. On a real Linux machine (2026-11-29, 260 entries) LSP listed one equalizer
// twelve times (x8/x16/x32 by Mono/Stereo/LeftRight/MidSide), every Riverflux and Airwindows plugin came twice
// (VST3 and CLAP), and the VST3 rows carried no vendor and the category "Effect", so VST3 builds of instruments
// (Vital, Dexed, Surge XT) passed as effects. The finder lists one row per plugin:
//
//   1. Formats fold. A VST3 build whose file shares its name with a CLAP file is the same plugin; the CLAP row
//      stays (it carries the vendor, the feature tags and the real plugin type) and the family notes both.
//      This runs before the effects filter, so a VST3 instrument mistyped as an effect leaves with its twin.
//   2. Only audio effects are inserts (isMixerInsertPlugin, unchanged).
//   3. Builds fold. Rows from one maker and format whose names differ only in trailing variant words
//      (Mono, Stereo, LeftRight, MidSide, DirectOut, xN) are one plugin with variants. Stereo with the fewest
//      bands is the default. A name that matches no sibling keeps every word.
//   4. Every plugin gets a kind, from its CLAP feature tags or, failing that, its name (the VST3 rows and
//      LSP's Gate/Expander rows carry no kind tag).

#pragma once

#include "Helpers/MixerPluginListPolicy.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

namespace Aestra::Components {

enum class PluginKind : uint8_t {
    Dynamics,
    EQ,
    Filter,
    Saturation,
    Reverb,
    Delay,
    Modulation,
    ChannelStrip,
    Analysis,
    Utility,
    MultiEffect
};

inline const char* pluginKindLabel(PluginKind kind) {
    switch (kind) {
    case PluginKind::Dynamics:
        return "Dynamics";
    case PluginKind::EQ:
        return "EQ";
    case PluginKind::Filter:
        return "Filter";
    case PluginKind::Saturation:
        return "Saturation";
    case PluginKind::Reverb:
        return "Reverb";
    case PluginKind::Delay:
        return "Delay";
    case PluginKind::Modulation:
        return "Modulation";
    case PluginKind::ChannelStrip:
        return "Channel strip";
    case PluginKind::Analysis:
        return "Analysis";
    case PluginKind::Utility:
        return "Utility";
    case PluginKind::MultiEffect:
        return "Multi-effect";
    }
    return "Utility";
}

namespace palette_detail {

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            if (!cur.empty())
                out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty())
        out.push_back(cur);
    return out;
}

/// Name words, lowercased, split on spaces and dashes ("RF-76 COMP" -> rf, 76, comp).
inline std::vector<std::string> words(const std::string& name) {
    std::string spaced = lower(name);
    std::replace(spaced.begin(), spaced.end(), '-', ' ');
    return split(spaced, ' ');
}

inline bool hasWord(const std::vector<std::string>& ws, std::initializer_list<const char*> any) {
    for (const auto& w : ws)
        for (const char* a : any)
            if (w == a)
                return true;
    return false;
}

/// One feature tag or internal category, lowercased; Utility for a tag that names no kind (stereo, mono, ...).
inline bool kindForTag(const std::string& tag, PluginKind& out) {
    static const std::map<std::string, PluginKind> kTags = {
        {"compressor", PluginKind::Dynamics},
        {"limiter", PluginKind::Dynamics},
        {"de-esser", PluginKind::Dynamics},
        {"expander", PluginKind::Dynamics},
        {"gate", PluginKind::Dynamics},
        {"transient", PluginKind::Dynamics},
        {"dynamics", PluginKind::Dynamics},
        {"mastering", PluginKind::Dynamics},
        {"equalizer", PluginKind::EQ},
        {"eq", PluginKind::EQ},
        {"filter", PluginKind::Filter},
        {"distortion", PluginKind::Saturation},
        {"saturation", PluginKind::Saturation},
        {"reverb", PluginKind::Reverb},
        {"delay", PluginKind::Delay},
        {"chorus", PluginKind::Modulation},
        {"flanger", PluginKind::Modulation},
        {"phaser", PluginKind::Modulation},
        {"tremolo", PluginKind::Modulation},
        {"vibrato", PluginKind::Modulation},
        {"rotary speaker", PluginKind::Modulation},
        {"frequency-shifter", PluginKind::Modulation},
        {"pitch-shifter", PluginKind::Modulation},
        {"pitch shifter", PluginKind::Modulation},
        {"ring-modulator", PluginKind::Modulation},
        {"modulation", PluginKind::Modulation},
        {"analyzer", PluginKind::Analysis},
        {"utility", PluginKind::Utility},
        {"mixing", PluginKind::Utility},
    };
    const auto it = kTags.find(tag);
    if (it == kTags.end())
        return false;
    out = it->second;
    return true;
}

} // namespace palette_detail

/// The kind of plugin, for its icon and its filter chip. `category` is the scanned category: CLAP feature tags
/// joined by '|' ("audio-effect|compressor|stereo"), an internal plugin's category ("Equalizer"), or a VST3
/// row's placeholder ("Effect").
inline PluginKind inferPluginKind(const std::string& name, const std::string& category) {
    using namespace palette_detail;
    const auto tags = split(lower(category), '|');
    const auto ws = words(name);
    if (std::find(tags.begin(), tags.end(), "multi-effects") != tags.end())
        return PluginKind::MultiEffect;
    // The name outranks the tags where the tags describe the parts, not the plugin: a channel strip is tagged
    // equalizer|compressor, LSP's Filter is tagged equalizer, its Delay Compensator is tagged delay.
    if (hasWord(ws, {"strip"}))
        return PluginKind::ChannelStrip;
    if (hasWord(ws, {"compensator"}))
        return PluginKind::Utility;
    if (hasWord(ws, {"filter"}))
        return PluginKind::Filter;
    for (const auto& tag : tags) { // the first tag that names a kind: a tape echo is delay|reverb
        PluginKind kind;
        if (kindForTag(tag, kind))
            return kind;
    }
    if (hasWord(ws, {"compressor", "comp", "limiter", "limit", "gate", "expander", "dynamics", "transient", "ott",
                     "deesser", "clipper"}))
        return PluginKind::Dynamics;
    if (hasWord(ws, {"eq", "equalizer", "equaliser"}))
        return PluginKind::EQ;
    if (hasWord(ws, {"reverb", "rvrb", "verb", "room", "hall", "plate"}))
        return PluginKind::Reverb;
    if (hasWord(ws, {"delay", "dly", "echo"}))
        return PluginKind::Delay;
    if (hasWord(ws, {"sat", "saturation", "saturator", "tape", "distortion", "drive", "overdrive", "fuzz"}))
        return PluginKind::Saturation;
    if (hasWord(ws, {"chorus", "flanger", "phaser", "tremolo", "lfo", "vibrato"}))
        return PluginKind::Modulation;
    if (hasWord(ws, {"analyzer", "analyser", "scope", "oscilloscope", "meter", "spectrum"}))
        return PluginKind::Analysis;
    return PluginKind::Utility;
}

/// A vendor the way a producer says it: no format word ("LSP CLAP" -> "LSP"), Aestra's own as "Aestra",
/// and nothing at all for a VST3 row's "Unknown".
inline std::string displayMaker(const std::string& vendor) {
    if (vendor.empty() || vendor == "Unknown")
        return {};
    if (vendor == "Aestra Studios")
        return "Aestra";
    for (const char* suffix : {" CLAP", " VST3", " VST"}) {
        const std::string s(suffix);
        if (vendor.size() > s.size() && vendor.compare(vendor.size() - s.size(), s.size(), s) == 0)
            return vendor.substr(0, vendor.size() - s.size());
    }
    return vendor;
}

struct PluginVariant {
    std::string id;
    std::string label; // "x16 Stereo"; empty for a plugin with no variants
};

struct PluginFamily {
    std::string name;  // "Parametric Equalizer", "RF-76 COMP"
    std::string maker; // displayMaker()
    PluginKind kind{PluginKind::Utility};
    std::vector<PluginVariant> variants; // never empty; ordered by band count, then Stereo/Mono/LeftRight/MidSide
    size_t defaultVariant{0};
    std::vector<std::string> formats; // "Internal", or the formats it is installed as: "CLAP", "VST3"
    const std::string& defaultId() const { return variants[defaultVariant].id; }
};

namespace palette_detail {

inline bool isChannelWord(const std::string& w) {
    return w == "Mono" || w == "Stereo" || w == "LeftRight" || w == "MidSide" || w == "DirectOut";
}
/// "x16" -> 16; -1 for anything else.
inline int bandCount(const std::string& w) {
    if (w.size() < 2 || w[0] != 'x')
        return -1;
    int n = 0;
    for (size_t i = 1; i < w.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(w[i])) || n > 9999)
            return -1;
        n = n * 10 + (w[i] - '0');
    }
    return n;
}
/// Split "Delay Compensator x2 Stereo" into base "Delay Compensator" and variant "x2 Stereo".
inline void splitVariant(const std::string& name, std::string& base, std::string& variant) {
    auto ws = split(name, ' ');
    size_t keep = ws.size();
    while (keep > 1 && (isChannelWord(ws[keep - 1]) || bandCount(ws[keep - 1]) >= 0))
        --keep;
    base.clear();
    variant.clear();
    for (size_t i = 0; i < ws.size(); ++i) {
        std::string& out = i < keep ? base : variant;
        if (!out.empty())
            out += ' ';
        out += ws[i];
    }
}
/// Sort key for a variant label: band count, then channel layout (Stereo first), then text.
inline std::tuple<int, int, std::string> variantKey(const std::string& label) {
    int bands = 0, channel = 9;
    for (const auto& w : split(label, ' ')) {
        if (const int n = bandCount(w); n >= 0)
            bands = n;
        else if (w == "Stereo")
            channel = 0;
        else if (w == "Mono")
            channel = 1;
        else if (w == "LeftRight")
            channel = 2;
        else if (w == "MidSide")
            channel = 3;
        else if (w == "DirectOut")
            channel = 4;
    }
    return {bands, channel, label};
}
/// The default build: Stereo if there is one, then the fewest bands.
inline std::tuple<int, int, std::string> defaultKey(const std::string& label) {
    auto [bands, channel, text] = variantKey(label);
    return {channel == 0 ? 0 : 1, bands, text};
}

} // namespace palette_detail

/// The finder's list: one family per plugin, sorted by name (case-insensitive), then maker. Deterministic for
/// any scan order; duplicate ids keep the first row, as groupForMixerDropdown does.
inline std::vector<PluginFamily> buildPluginPalette(std::vector<MixerPluginEntry> entries) {
    using namespace palette_detail;

    // Scan order must not matter, and a duplicate id keeps the first row in a stable order.
    std::stable_sort(entries.begin(), entries.end(), [](const MixerPluginEntry& a, const MixerPluginEntry& b) {
        return std::tie(a.format, a.id, a.name) < std::tie(b.format, b.id, b.name);
    });

    // 1. Formats fold: a VST3 file with a CLAP twin is that plugin.
    std::set<std::string> clapBundles;
    std::map<std::string, std::set<std::string>>
        clapBundleNames; // bundle -> distinct names, to credit VST3 to a one-plugin file
    for (const auto& e : entries) {
        if (e.format == "CLAP" && !e.bundle.empty()) {
            clapBundles.insert(lower(e.bundle));
            clapBundleNames[lower(e.bundle)].insert(e.name);
        }
    }
    std::set<std::string> alsoVst3; // CLAP bundles that are also installed as VST3
    std::vector<MixerPluginEntry> kept;
    std::unordered_set<std::string> seenIds;
    for (auto& e : entries) {
        if (e.format == "VST3" && !e.bundle.empty() && clapBundles.count(lower(e.bundle))) {
            alsoVst3.insert(lower(e.bundle));
            continue;
        }
        if (!isMixerInsertPlugin(e) || !seenIds.insert(e.id).second)
            continue; // 2. only effects are inserts
        kept.push_back(std::move(e));
    }

    // 3. Builds fold, within one maker and format; a base shared by a single row keeps its full name.
    struct Row {
        const MixerPluginEntry* e;
        std::string base, variant;
    };
    std::map<std::tuple<std::string, std::string, std::string>, std::vector<Row>> groups;
    for (const auto& e : kept) {
        Row r{&e, {}, {}};
        if (e.format == "Internal")
            r.base = e.name;
        else
            splitVariant(e.name, r.base, r.variant);
        groups[{e.vendor, e.format, r.base}].push_back(r);
    }
    std::vector<PluginFamily> out;
    for (auto& [key, rows] : groups) {
        if (rows.size() == 1 && !rows[0].variant.empty()) { // a lone "Inverse Stereo" is a name, not a variant
            rows[0].base = rows[0].e->name;
            rows[0].variant.clear();
        }
        std::sort(rows.begin(), rows.end(),
                  [](const Row& a, const Row& b) { return variantKey(a.variant) < variantKey(b.variant); });
        PluginFamily f;
        f.name = rows[0].base;
        f.maker = displayMaker(rows[0].e->vendor);
        f.kind = inferPluginKind(f.name, rows[0].e->category);
        for (const auto& r : rows)
            f.variants.push_back({r.e->id, r.variant});
        f.defaultVariant = static_cast<size_t>(
            std::min_element(rows.begin(), rows.end(),
                             [](const Row& a, const Row& b) { return defaultKey(a.variant) < defaultKey(b.variant); }) -
            rows.begin());
        const auto& e0 = *rows[0].e;
        f.formats.push_back(e0.format);
        const std::string b = lower(e0.bundle);
        // A VST3 twin is credited only where the CLAP file holds this one plugin: lsp-plugins.vst3 is one opaque
        // row, so it cannot be said which LSP plugin it duplicates.
        if (e0.format == "CLAP" && alsoVst3.count(b) && clapBundleNames[b].size() == 1)
            f.formats.push_back("VST3");
        out.push_back(std::move(f));
    }
    std::sort(out.begin(), out.end(), [](const PluginFamily& a, const PluginFamily& b) {
        return std::make_tuple(lower(a.name), a.maker, a.defaultId()) <
               std::make_tuple(lower(b.name), b.maker, b.defaultId());
    });
    return out;
}

} // namespace Aestra::Components
