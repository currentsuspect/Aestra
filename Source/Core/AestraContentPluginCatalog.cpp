// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The mixer's "+ Add Insert" catalog, built from the scanned plugins. Out of AestraContent.cpp to keep it under its size pin.

#include "AestraContent.h"

#include "PluginManager.h"

std::vector<Aestra::Components::MixerPluginEntry> AestraContent::buildMixerCatalogEntries() const {
    const auto& scannedPlugins = Aestra::Audio::PluginManager::getInstance().getScanner().getScannedPlugins();
    std::vector<Aestra::Components::MixerPluginEntry> mixerEntries;
    mixerEntries.reserve(scannedPlugins.size());
    for (const auto& plugin : scannedPlugins) {
        Aestra::Components::MixerPluginEntry entry;
        entry.id = plugin.id;
        entry.name = plugin.name;
        entry.category = plugin.category;
        entry.vendor = plugin.vendor;
        // Format and file name let the finder fold a plugin installed as VST3 and CLAP into one row
        // (PluginPaletteCatalog.h); internal plugins have no file.
        switch (plugin.format) {
        case Aestra::Audio::PluginFormat::CLAP:
            entry.format = "CLAP";
            entry.bundle = plugin.path.stem().string();
            break;
        case Aestra::Audio::PluginFormat::VST3:
            entry.format = "VST3";
            entry.bundle = plugin.path.stem().string();
            break;
        case Aestra::Audio::PluginFormat::Internal:
            entry.format = "Internal";
            break;
        }
        switch (plugin.type) {
        case Aestra::Audio::PluginType::Effect:
            entry.typeName = "Effect";
            break;
        case Aestra::Audio::PluginType::Instrument:
            entry.typeName = "Instrument";
            break;
        case Aestra::Audio::PluginType::MidiEffect:
            entry.typeName = "MidiEffect";
            break;
        case Aestra::Audio::PluginType::Analyzer:
            entry.typeName = "Analyzer";
            break;
        }
        mixerEntries.push_back(std::move(entry));
    }
    return mixerEntries;
}
