// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// PluginPaletteCatalogTest: what the mixer's plugin finder lists. Fixtures are rows from a real scan cache
// (2026-11-29, 260 entries) because the problems are in real catalogs: LSP lists one plugin up to 12 times,
// Riverflux and Airwindows are installed as VST3 and CLAP, the VST3 rows come back with vendor "Unknown" and
// category "Effect", and VST3 builds of instruments (Vital, Dexed, Surge XT) are typed Effect and leaked into
// the insert list.

#include "Helpers/PluginPaletteCatalog.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Components;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS: " : "  FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}

MixerPluginEntry clap(const std::string& id, const std::string& name, const std::string& vendor, const std::string& tags,
                      const std::string& bundle, const std::string& type = "Effect") {
    return {id, name, tags, type, vendor, "CLAP", bundle};
}
MixerPluginEntry vst3(const std::string& name) { return {name, name, "Effect", "Effect", "Unknown", "VST3", name}; }
MixerPluginEntry internal(const std::string& id, const std::string& name, const std::string& category,
                          const std::string& type = "Effect") {
    return {id, name, category, type, "Aestra Studios", "Internal", ""};
}

std::vector<MixerPluginEntry> realCatalog() {
    return {
        clap("audio.riverflux.rf76", "RF-76 COMP", "Riverflux Audio", "audio-effect|compressor|stereo", "RF-76"),
        clap("audio.riverflux.rf1073", "RF-73 EQ", "Riverflux Audio", "audio-effect|equalizer|stereo", "RF-73"),
        clap("audio.riverflux.rf201", "RF-201 DLY", "Riverflux Audio", "audio-effect|delay|reverb|stereo", "RF-201"),
        clap("audio.riverflux.rfe", "RF-E STRIP", "Riverflux Audio", "audio-effect|equalizer|compressor|stereo", "RF-E"),
        clap("audio.riverflux.rfaa800", "RF-A80 TAPE", "Riverflux Audio", "audio-effect|distortion|stereo", "RF-A80"),
        clap("com.airwindows.consolidated", "Airwindows Consolidated", "Airwindows",
             "audio-effect|filter|phaser|rotary speaker|equalizer|granular|frequency-shifter|distortion|flanger|chorus|delay|reverb|multi-effects|stereo|free and open source",
             "Airwindows Consolidated"),
        clap("audio.vital.synth", "Vital", "Vital Audio", "instrument|wavetable|spectral", "Vital", "Instrument"),
        clap("com.digital-suburban.dexed", "Dexed", "Digital Suburban", "instrument|FM|DX7", "Dexed", "Instrument"),
        vst3("RF-76"), vst3("RF-73"), vst3("RF-201"), vst3("RF-E"), vst3("RF-A80"), vst3("Airwindows Consolidated"),
        vst3("Vital"), vst3("Dexed"), vst3("lsp-plugins"),
        clap("in.lsp-plug.para_equalizer_x8_stereo", "Parametric Equalizer x8 Stereo", "LSP CLAP", "audio-effect|equalizer|stereo", "lsp-plugins"),
        clap("in.lsp-plug.para_equalizer_x8_mono", "Parametric Equalizer x8 Mono", "LSP CLAP", "audio-effect|equalizer|mono", "lsp-plugins"),
        clap("in.lsp-plug.para_equalizer_x16_stereo", "Parametric Equalizer x16 Stereo", "LSP CLAP", "audio-effect|equalizer|stereo", "lsp-plugins"),
        clap("in.lsp-plug.para_equalizer_x16_ms", "Parametric Equalizer x16 MidSide", "LSP CLAP", "audio-effect|equalizer|stereo", "lsp-plugins"),
        clap("in.lsp-plug.para_equalizer_x32_lr", "Parametric Equalizer x32 LeftRight", "LSP CLAP", "audio-effect|equalizer|stereo", "lsp-plugins"),
        clap("in.lsp-plug.comp_delay_mono", "Delay Compensator Mono", "LSP CLAP", "audio-effect|delay|mono", "lsp-plugins"),
        clap("in.lsp-plug.comp_delay_x2_stereo", "Delay Compensator x2 Stereo", "LSP CLAP", "audio-effect|delay|stereo", "lsp-plugins"),
        clap("in.lsp-plug.crossover_stereo", "Crossover Stereo x8", "LSP CLAP", "audio-effect|utility|stereo", "lsp-plugins"),
        clap("in.lsp-plug.crossover_ms", "Crossover MidSide x8", "LSP CLAP", "audio-effect|utility|stereo", "lsp-plugins"),
        clap("in.lsp-plug.gate_mono", "Gate Mono", "LSP CLAP", "audio-effect|mono", "lsp-plugins"),
        clap("in.lsp-plug.gate_stereo", "Gate Stereo", "LSP CLAP", "audio-effect|stereo", "lsp-plugins"),
        clap("in.lsp-plug.sc_compressor_stereo", "Sidechain Compressor Stereo", "LSP CLAP", "audio-effect|compressor|stereo", "lsp-plugins"),
        clap("in.lsp-plug.sc_compressor_mono", "Sidechain Compressor Mono", "LSP CLAP", "audio-effect|compressor|mono", "lsp-plugins"),
        clap("in.lsp-plug.filter_stereo", "Filter Stereo", "LSP CLAP", "audio-effect|equalizer|stereo", "lsp-plugins"),
        clap("in.lsp-plug.filter_mono", "Filter Mono", "LSP CLAP", "audio-effect|equalizer|mono", "lsp-plugins"),
        clap("in.lsp-plug.spectrum_analyzer_x1", "Spectrum Analyzer x1", "LSP CLAP", "analyzer|utility", "lsp-plugins"),
        clap("in.lsp-plug.spectrum_analyzer_x12", "Spectrum Analyzer x12", "LSP CLAP", "analyzer|utility", "lsp-plugins"),
        clap("in.lsp-plug.spectrum_analyzer_x2", "Spectrum Analyzer x2", "LSP CLAP", "analyzer|utility", "lsp-plugins"),
        clap("in.lsp-plug.latency_meter", "Latency Meter", "LSP CLAP", "analyzer|utility|mono", "lsp-plugins"),
        clap("in.lsp-plug.sampler_stereo", "Sampler Stereo", "LSP CLAP", "instrument|sampler|drum-machine|stereo", "lsp-plugins", "Instrument"),
        clap("in.lsp-plug.sampler_mono", "Sampler Mono", "LSP CLAP", "instrument|sampler|drum-machine|mono", "lsp-plugins", "Instrument"),
        internal("com.Aestrastudios.comp", "Aestra Compressor", "Dynamics"),
        internal("com.Aestrastudios.sat", "Aestra Sat", "Distortion"),
        internal("com.Aestrastudios.eq", "Aestra EQ", "Equalizer"),
        internal("com.Aestrastudios.drift", "Aestra Drift", "Pitch Shifter"),
        internal("com.Aestrastudios.sampler", "Aestra Sampler", "Instrument", "Instrument"),
    };
}

const PluginFamily* find(const std::vector<PluginFamily>& fs, const std::string& name, const std::string& maker = "") {
    for (const auto& f : fs)
        if (f.name == name && (maker.empty() || f.maker == maker)) return &f;
    return nullptr;
}
bool hasFormat(const PluginFamily* f, const std::string& fmt) {
    return f && std::find(f->formats.begin(), f->formats.end(), fmt) != f->formats.end();
}

void testFormatsFold() {
    std::cout << "[1] a plugin installed as VST3 and CLAP is one row, inserting CLAP\n";
    const auto fs = buildPluginPalette(realCatalog());
    const auto* rf76 = find(fs, "RF-76 COMP");
    check(rf76 && rf76->variants.size() == 1 && rf76->defaultId() == "audio.riverflux.rf76", "RF-76 inserts its CLAP build");
    check(hasFormat(rf76, "CLAP") && hasFormat(rf76, "VST3"), "and says it is installed as both");
    check(!find(fs, "RF-76"), "the VST3 row with no metadata is gone");
    check(!find(fs, "lsp-plugins"), "the VST3 bundle of a multi-plugin CLAP is gone");
}

void testInstrumentsNeverLeak() {
    std::cout << "[2] instruments stay out, including VST3 builds typed Effect\n";
    const auto fs = buildPluginPalette(realCatalog());
    check(!find(fs, "Vital") && !find(fs, "Dexed"), "Vital and Dexed (VST3 typed Effect) are not inserts");
    check(!find(fs, "Sampler") && !find(fs, "Aestra Sampler"), "samplers are not inserts");
}

void testVariantsFold() {
    std::cout << "[3] one plugin's builds fold into one row with variants\n";
    const auto fs = buildPluginPalette(realCatalog());
    const auto* peq = find(fs, "Parametric Equalizer", "LSP");
    check(peq && peq->variants.size() == 5, "Parametric Equalizer: 5 scanned rows, one plugin with 5 variants");
    check(peq && peq->variants[peq->defaultVariant].label == "x8 Stereo", "defaults to Stereo with the fewest bands");
    const auto* dc = find(fs, "Delay Compensator");
    check(dc && dc->variants.size() == 2, "band count before the channel word folds (x2 Stereo)");
    const auto* xo = find(fs, "Crossover");
    check(xo && xo->variants.size() == 2 && xo->variants[xo->defaultVariant].label == "Stereo x8",
          "band count after the channel word folds (Stereo x8)");
    const auto* sa = find(fs, "Spectrum Analyzer");
    check(sa && sa->variants.size() == 3 && sa->variants[sa->defaultVariant].label == "x1", "count-only variants default to the smallest");
    check(sa && sa->variants[0].label == "x1" && sa->variants[1].label == "x2" && sa->variants[2].label == "x12",
          "variants are ordered by number, not text (x2 before x12)");
    check(find(fs, "Sidechain Compressor") && find(fs, "Gate"), "different plugins with shared words stay apart");
    check(find(fs, "Latency Meter") != nullptr, "a plugin with no variant words keeps its name");
    const auto* rf = find(fs, "RF-73 EQ");
    check(rf && rf->variants.size() == 1 && rf->variants[0].label.empty(), "a single build has no variant label");
}

void testKinds() {
    std::cout << "[4] every plugin gets a kind, from its tags or its name\n";
    const auto fs = buildPluginPalette(realCatalog());
    auto kind = [&](const std::string& n) { const auto* f = find(fs, n); return f ? f->kind : PluginKind::MultiEffect; };
    check(kind("RF-76 COMP") == PluginKind::Dynamics, "compressor tag -> Dynamics");
    check(kind("RF-73 EQ") == PluginKind::EQ, "equalizer tag -> EQ");
    check(kind("RF-201 DLY") == PluginKind::Delay, "delay|reverb (a tape echo) -> Delay, the first tag");
    check(kind("RF-E STRIP") == PluginKind::ChannelStrip, "STRIP in the name -> Channel strip, over its EQ tag");
    check(kind("RF-A80 TAPE") == PluginKind::Saturation, "distortion tag -> Saturation");
    check(kind("Airwindows Consolidated") == PluginKind::MultiEffect, "multi-effects wins over its first tag (filter)");
    check(kind("Gate") == PluginKind::Dynamics, "no kind tag: Gate by name -> Dynamics");
    check(kind("Filter") == PluginKind::Filter, "LSP Filter (tagged equalizer) -> Filter by name");
    check(kind("Delay Compensator") == PluginKind::Utility, "Delay Compensator (tagged delay) is a utility");
    check(kind("Spectrum Analyzer") == PluginKind::Analysis, "analyzer tag -> Analysis");
    check(kind("Aestra Sat") == PluginKind::Saturation, "internal Distortion -> Saturation");
    check(kind("Aestra Drift") == PluginKind::Modulation, "internal Pitch Shifter -> Modulation");
    check(kind("Aestra EQ") == PluginKind::EQ, "internal Equalizer -> EQ");
    check(inferPluginKind("RF-76", "Effect") == PluginKind::Utility, "a VST3 row with nothing to go on -> Utility");
    check(inferPluginKind("Some RVRB", "Effect") == PluginKind::Reverb, "RVRB in a name -> Reverb");
    check(std::string(pluginKindLabel(PluginKind::ChannelStrip)) == "Channel strip", "kinds have producer-facing labels");
}

void testMakers() {
    std::cout << "[5] makers read the way a producer says them\n";
    check(displayMaker("LSP CLAP") == "LSP", "a format word in the vendor is dropped");
    check(displayMaker("Aestra Studios") == "Aestra", "Aestra's own read as Aestra");
    check(displayMaker("Unknown").empty(), "Unknown is no maker");
    check(displayMaker("Riverflux Audio") == "Riverflux Audio", "other vendors are left alone");
}

void testDeterministic() {
    std::cout << "[6] scan order never changes the list\n";
    auto a = realCatalog();
    auto b = a;
    std::reverse(b.begin(), b.end());
    const auto fa = buildPluginPalette(a), fb = buildPluginPalette(b);
    bool same = fa.size() == fb.size() && !fa.empty();
    for (size_t i = 0; same && i < fa.size(); ++i)
        same = fa[i].name == fb[i].name && fa[i].defaultId() == fb[i].defaultId() && fa[i].variants.size() == fb[i].variants.size();
    check(same, "reversed scan order gives the same families, defaults and variants");
    auto dup = a;
    dup.push_back(dup.front());
    check(buildPluginPalette(dup).size() == fa.size(), "a duplicate id adds nothing");
}
} // namespace

int main() {
    std::cout << "PluginPaletteCatalogTest\n";
    testFormatsFold();
    testInstrumentsNeverLeak();
    testVariantsFold();
    testKinds();
    testMakers();
    testDeterministic();
    if (g_failures) { std::cout << g_failures << " check(s) failed\n"; return 1; }
    std::cout << "All plugin palette catalog checks passed\n";
    return 0;
}
