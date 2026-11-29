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
    if (needle.empty() || needle.size() > hay.size()) return std::string::npos;
    return lower(hay).find(lower(needle));
}

inline std::string trimmed(const std::string& s) {
    const auto a = s.find_first_not_of(' ');
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

} // namespace palette_detail

/// How well @p f matches @p query: 4 name starts with it, 3 a word of the name does, 2 the name contains it,
/// 1 the maker or kind contains it (or, for several words, name + maker + kind hold every word), 0 no match.
inline int paletteMatchScore(const PluginFamily& f, const std::string& query) {
    using namespace palette_detail;
    const std::string q = lower(trimmed(query));
    if (q.empty()) return 0;
    const std::string name = lower(f.name);
    if (name.rfind(q, 0) == 0) return 4;
    for (size_t i = 1; i < name.size(); ++i)
        if ((name[i - 1] == ' ' || name[i - 1] == '-') && name.compare(i, q.size(), q) == 0) return 3;
    if (name.find(q) != std::string::npos) return 2;
    const std::string rest = lower(f.maker) + " " + lower(pluginKindLabel(f.kind));
    if (rest.find(q) != std::string::npos) return 1;
    const auto qs = split(q, ' ');
    if (qs.size() < 2) return 0;
    const std::string all = name + " " + rest;
    for (const auto& w : qs)
        if (all.find(w) == std::string::npos) return 0;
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
                ranked.emplace_back(-s, families[i].maker == "Aestra" ? 0 : 1, lower(families[i].name), static_cast<int>(i));
        std::sort(ranked.begin(), ranked.end());
        if (ranked.empty()) return rows;
        header("Best match");
        for (const auto& r : ranked) item(std::get<3>(r), q);
        return rows;
    }

    // Any variant's id names its family: a recent "x16 Stereo" brings back the Parametric Equalizer row.
    std::unordered_map<std::string, int> byId;
    for (size_t i = 0; i < families.size(); ++i)
        for (const auto& v : families[i].variants) byId.emplace(v.id, static_cast<int>(i));
    auto section = [&](const std::string& title, const std::vector<std::string>& ids, size_t cap) {
        std::vector<int> picked;
        for (const auto& id : ids) {
            const auto it = byId.find(id);
            if (it == byId.end() || std::find(picked.begin(), picked.end(), it->second) != picked.end()) continue;
            picked.push_back(it->second);
            if (picked.size() == cap) break;
        }
        if (picked.empty()) return false;
        header(title);
        for (int i : picked) item(i, {});
        return true;
    };
    const bool hasRecent = section("Recent", picks.recentIds, maxRecent);
    const bool hasFavorites = section("Favorites", picks.favoriteIds, families.size());
    if (!hasRecent && !hasFavorites) {
        bool any = false;
        for (size_t i = 0; i < families.size(); ++i) {
            if (families[i].maker != "Aestra") continue;
            if (!any) header("Aestra");
            any = true;
            item(static_cast<int>(i), {});
        }
    }
    if (!families.empty())
        rows.push_back({PaletteRow::Type::Hint, "Type to search " + std::to_string(families.size()) + " plugins", -1, 0, 0});
    return rows;
}

} // namespace Aestra::Components
