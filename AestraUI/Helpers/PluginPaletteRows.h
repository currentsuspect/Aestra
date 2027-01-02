// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// PluginPaletteRows: the rows the Palette finder shows, from the catalog (PluginPaletteCatalog.h), the search
// query and the producer's recents and favorites. Header-only and std-only so the finder's behaviour is
// table-tested; the widget only draws these rows (FD-81 rule 1).
//
// Palette is type-first. With no query the finder stays short: Recent, then Favorites, then a hint. A fresh
// install has neither, so it shows Aestra's own plugins instead of an empty box. With a query every plugin is
// ranked: name starts with the query, then a word of the name does, then the name contains it, then the maker
// or the kind does; ties put Aestra's own first, then go by name. A query of several words ("rf comp") matches
// a plugin whose name, maker and kind hold every word.

#pragma once

#include "Helpers/PluginPaletteCatalog.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace Aestra::Components {

/// What the producer has used and kept: plugin ids (any variant's id), most recent first. The finder only reads
/// these; the plugin browser owns and stores them.
struct PalettePicks {
    std::vector<std::string> recentIds;
    std::vector<std::string> favoriteIds;
};

struct PaletteRow {
    enum class Type { Header, Item, Hint };
    Type type{Type::Item};
    std::string text;      // Header and Hint: the words shown. Item: empty (the family has the name).
    int family{-1};        // Item: index into the catalog
    size_t matchStart{0};  // Item: where the query sits in the family's name, to highlight it
    size_t matchLength{0}; //       0 when the name does not contain it (a maker or kind match)
};

namespace palette_detail {

inline size_t findNoCase(const std::string& hay, const std::string& needle) {
    if (needle.empty() || needle.size() > hay.size())
        return std::string::npos;
    return lower(hay).find(lower(needle));
}

inline std::string trimmed(const std::string& s) {
    const auto a = s.find_first_not_of(' ');
    if (a == std::string::npos)
        return {};
    return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

} // namespace palette_detail

/// How well @p f matches @p query: 4 name starts with it, 3 a word of the name does, 2 the name contains it,
/// 1 the maker or kind contains it (or, for several words, name + maker + kind hold every word), 0 no match.
inline int paletteMatchScore(const PluginFamily& f, const std::string& query) {
    using namespace palette_detail;
    const std::string q = lower(trimmed(query));
    if (q.empty())
        return 0;
    const std::string name = lower(f.name);
    // "comp" starts Aestra Compressor too: our name in front must not put it behind another maker's Compressor.
    const size_t own = f.maker == "Aestra" && name.rfind("aestra ", 0) == 0 ? 7 : 0;
    if (name.rfind(q, 0) == 0 || (own && name.compare(own, q.size(), q) == 0))
        return 4;
    for (size_t i = 1; i < name.size(); ++i)
        if ((name[i - 1] == ' ' || name[i - 1] == '-') && name.compare(i, q.size(), q) == 0)
            return 3;
    if (name.find(q) != std::string::npos)
        return 2;
    const std::string rest = lower(f.maker) + " " + lower(pluginKindLabel(f.kind));
    if (rest.find(q) != std::string::npos)
        return 1;
    const auto qs = split(q, ' ');
    if (qs.size() < 2)
        return 0;
    const std::string all = name + " " + rest;
    for (const auto& w : qs)
        if (all.find(w) == std::string::npos)
            return 0;
    return 1;
}

/// The finder's rows. @p maxRecent caps the Recent section (the full list shows them all).
inline std::vector<PaletteRow> buildPaletteRows(const std::vector<PluginFamily>& families, const std::string& query,
                                                const PalettePicks& picks, size_t maxRecent = 5) {
    using namespace palette_detail;
    std::vector<PaletteRow> rows;
    auto header = [&](std::string text) { rows.push_back({PaletteRow::Type::Header, std::move(text), -1, 0, 0}); };
    auto item = [&](int index, const std::string& q) {
        PaletteRow r{PaletteRow::Type::Item, {}, index, 0, 0};
        if (const size_t at = findNoCase(families[static_cast<size_t>(index)].name, q); at != std::string::npos) {
            r.matchStart = at;
            r.matchLength = q.size();
        }
        rows.push_back(std::move(r));
    };

    const std::string q = trimmed(query);
    if (!q.empty()) {
        std::vector<std::tuple<int, int, std::string, int>> ranked; // -score, aestra last=1, name, index
        for (size_t i = 0; i < families.size(); ++i)
            if (const int s = paletteMatchScore(families[i], q); s > 0)
                ranked.emplace_back(-s, families[i].maker == "Aestra" ? 0 : 1, lower(families[i].name),
                                    static_cast<int>(i));
        std::sort(ranked.begin(), ranked.end());
        if (ranked.empty())
            return rows;
        header("Best match");
        for (const auto& r : ranked)
            item(std::get<3>(r), q);
        return rows;
    }

    // Any variant's id names its family: a recent "x16 Stereo" brings back the Parametric Equalizer row.
    std::unordered_map<std::string, int> byId;
    for (size_t i = 0; i < families.size(); ++i)
        for (const auto& v : families[i].variants)
            byId.emplace(v.id, static_cast<int>(i));
    auto section = [&](const std::string& title, const std::vector<std::string>& ids, size_t cap) {
        std::vector<int> picked;
        for (const auto& id : ids) {
            const auto it = byId.find(id);
            if (it == byId.end() || std::find(picked.begin(), picked.end(), it->second) != picked.end())
                continue;
            picked.push_back(it->second);
            if (picked.size() == cap)
                break;
        }
        if (picked.empty())
            return false;
        header(title);
        for (int i : picked)
            item(i, {});
        return true;
    };
    const bool hasRecent = section("Recent", picks.recentIds, maxRecent);
    const bool hasFavorites = section("Favorites", picks.favoriteIds, families.size());
    if (!hasRecent && !hasFavorites) {
        bool any = false;
        for (size_t i = 0; i < families.size(); ++i) {
            if (families[i].maker != "Aestra")
                continue;
            if (!any)
                header("Aestra");
            any = true;
            item(static_cast<int>(i), {});
        }
    }
    if (!families.empty())
        rows.push_back(
            {PaletteRow::Type::Hint, "Type to search " + std::to_string(families.size()) + " plugins", -1, 0, 0});
    return rows;
}

// ---- the full list (Tab or "Browse everything" from the finder) ----

/// Where a plugin chosen in the full list goes: the finder that opened it says. @p label names it on the button
/// ("Insert on Vox", "Replace insert 2"); @p insert does it, with the variant's id and a display name.
struct PaletteInsertTarget {
    std::string label;
    std::function<void(const std::string& pluginId, const std::string& displayName)> insert;
};

/// The full list's chips: a scope, then at most one kind and one maker. They combine; a search runs inside them.
struct PaletteFilter {
    enum class Scope { All, Recent, Favorites };
    Scope scope{Scope::All};
    std::optional<PluginKind> kind;
    std::string maker; // empty: any maker
};

/// A plugin is a favorite when any of its variants is: a star given to "x16 Stereo" marks the Parametric Equalizer.
inline bool isFavoriteFamily(const PluginFamily& f, const PalettePicks& picks) {
    for (const auto& v : f.variants)
        if (std::find(picks.favoriteIds.begin(), picks.favoriteIds.end(), v.id) != picks.favoriteIds.end())
            return true;
    return false;
}

/// The full list's rows, as catalog indices. A search ranks (as in the finder); without one, Recent keeps its
/// most-recent-first order and everything else goes by name.
inline std::vector<int> filterPalette(const std::vector<PluginFamily>& families, const std::string& query,
                                      const PaletteFilter& filter, const PalettePicks& picks) {
    using namespace palette_detail;
    std::vector<int> recentOrder; // catalog index by recency
    if (filter.scope == PaletteFilter::Scope::Recent) {
        for (const auto& id : picks.recentIds)
            for (size_t i = 0; i < families.size(); ++i)
                for (const auto& v : families[i].variants)
                    if (v.id == id &&
                        std::find(recentOrder.begin(), recentOrder.end(), static_cast<int>(i)) == recentOrder.end())
                        recentOrder.push_back(static_cast<int>(i));
    }
    auto passes = [&](size_t i) {
        const auto& f = families[i];
        if (filter.kind && f.kind != *filter.kind)
            return false;
        if (!filter.maker.empty() && f.maker != filter.maker)
            return false;
        if (filter.scope == PaletteFilter::Scope::Favorites && !isFavoriteFamily(f, picks))
            return false;
        if (filter.scope == PaletteFilter::Scope::Recent &&
            std::find(recentOrder.begin(), recentOrder.end(), static_cast<int>(i)) == recentOrder.end())
            return false;
        return true;
    };
    std::vector<int> out;
    const std::string q = trimmed(query);
    if (!q.empty()) {
        std::vector<std::tuple<int, int, std::string, int>> ranked;
        for (size_t i = 0; i < families.size(); ++i)
            if (passes(i))
                if (const int s = paletteMatchScore(families[i], q); s > 0)
                    ranked.emplace_back(-s, families[i].maker == "Aestra" ? 0 : 1, lower(families[i].name),
                                        static_cast<int>(i));
        std::sort(ranked.begin(), ranked.end());
        for (const auto& r : ranked)
            out.push_back(std::get<3>(r));
        return out;
    }
    if (filter.scope == PaletteFilter::Scope::Recent) {
        for (int i : recentOrder)
            if (passes(static_cast<size_t>(i)))
                out.push_back(i);
        return out;
    }
    for (size_t i = 0; i < families.size(); ++i) // the catalog is already in name order
        if (passes(i))
            out.push_back(static_cast<int>(i));
    return out;
}

/// Where a plugin scan is, for the finder's "Not finding it? Scan for plugins" offer. The app owns the scan
/// (AestraContent::scanPlugins); the finder and the full list show it and can ask for one.
struct PluginScanState {
    bool scanning{false};
    float progress{0.0f}; // 0..1
};

/// How far a running scan is, as a whole percent (0 for nonsense progress).
inline int scanPercent(const PluginScanState& state) {
    const float p = state.progress > 0.0f && state.progress <= 1.0f ? state.progress : 0.0f;
    return static_cast<int>(p * 100.0f + 0.5f);
}

/// The offer's words: an invitation, or how far a running scan is.
inline std::string scanOfferText(const PluginScanState& state) {
    if (!state.scanning)
        return "Not finding it? Scan for plugins";
    return "Scanning for plugins... " + std::to_string(scanPercent(state)) + "%";
}

/// The kinds that have plugins, in PluginKind order: a chip for each.
inline std::vector<PluginKind> kindsPresent(const std::vector<PluginFamily>& families) {
    std::vector<PluginKind> out;
    for (int k = 0; k <= static_cast<int>(PluginKind::MultiEffect); ++k)
        for (const auto& f : families)
            if (f.kind == static_cast<PluginKind>(k)) {
                out.push_back(f.kind);
                break;
            }
    return out;
}

/// The makers that have plugins: Aestra first, then by name. Plugins with no known maker get no chip.
inline std::vector<std::string> makersPresent(const std::vector<PluginFamily>& families) {
    std::set<std::string> others;
    bool aestra = false;
    for (const auto& f : families) {
        if (f.maker == "Aestra")
            aestra = true;
        else if (!f.maker.empty())
            others.insert(f.maker);
    }
    std::vector<std::string> out;
    if (aestra)
        out.push_back("Aestra");
    out.insert(out.end(), others.begin(), others.end());
    return out;
}

} // namespace Aestra::Components
