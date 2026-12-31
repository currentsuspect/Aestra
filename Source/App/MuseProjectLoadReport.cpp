// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "MuseProjectLoadReport.h"

#include <string>

namespace Aestra {
namespace {

const char* issueCode(const LoadIssue& issue) {
    if (issue.category == "integrity") return "integrity_mismatch";
    if (issue.category == "clip") return "missing_pattern_reference";
    if (issue.category == "unit") return "missing_unit_reference";
    if (issue.category == "routing") return "routing_repaired";
    return "project_load_issue";
}

JSON globalEvidence() {
    JSON evidence = JSON::object();
    evidence.set("stableIdentityAvailable", JSON(false));
    evidence.set("positionalIdentityAvailable", JSON(false));
    evidence.set("identityKind", JSON("none"));
    return evidence;
}

JSON issueEvidence(const LoadIssue& issue) {
    if (issue.objectId == 0) {
        return globalEvidence();
    }

    JSON evidence = JSON::object();
    evidence.set("stableIdentityAvailable", JSON(true));
    evidence.set("positionalIdentityAvailable", JSON(false));
    evidence.set("identityKind", JSON("stable_id"));
    evidence.set("objectId", JSON(std::to_string(issue.objectId)));
    if (!issue.referenceId.empty()) evidence.set("referenceId", JSON(issue.referenceId));
    if (!issue.context.empty()) evidence.set("context", JSON(issue.context));
    return evidence;
}

JSON assetEvidence(const std::string& path) {
    JSON evidence = JSON::object();
    evidence.set("stableIdentityAvailable", JSON(false));
    evidence.set("positionalIdentityAvailable", JSON(false));
    evidence.set("identityKind", JSON("asset_path"));
    evidence.set("assetPath", JSON(path));
    return evidence;
}

JSON pluginEvidence(const std::string& location) {
    JSON evidence = JSON::object();
    evidence.set("stableIdentityAvailable", JSON(false));
    evidence.set("positionalIdentityAvailable", JSON(false));
    evidence.set("identityKind", JSON("owner_label"));
    evidence.set("ownerLabel", JSON(location));
    return evidence;
}

JSON makeIssueEntry(const char* code, const std::string& message, const JSON& evidence) {
    JSON entry = JSON::object();
    entry.set("issueCode", JSON(code));
    entry.set("message", JSON(message));
    entry.set("evidence", evidence);
    return entry;
}

const char* integrityName(ProjectSerializer::LoadIntegrity integrity) {
    switch (integrity) {
    case ProjectSerializer::LoadIntegrity::Unchecked: return "unchecked";
    case ProjectSerializer::LoadIntegrity::Verified: return "verified";
    case ProjectSerializer::LoadIntegrity::Mismatch: return "mismatch";
    }
    return "unchecked";
}

const char* migrationName(MigrationOutcome outcome) {
    switch (outcome) {
    case MigrationOutcome::None: return "none";
    case MigrationOutcome::Transformed: return "transformed";
    case MigrationOutcome::Failed: return "failed";
    }
    return "none";
}

const char* originName(MuseProjectLoadOrigin origin) {
    switch (origin) {
    case MuseProjectLoadOrigin::Canonical: return "canonical";
    case MuseProjectLoadOrigin::Recovery: return "recovery";
    case MuseProjectLoadOrigin::Snapshot: return "snapshot";
    }
    return "canonical";
}

const char* recoveryName(MuseProjectLoadOrigin origin, bool ok) {
    switch (origin) {
    case MuseProjectLoadOrigin::Canonical: return "not_attempted";
    case MuseProjectLoadOrigin::Recovery: return ok ? "recovered" : "recovery_failed";
    case MuseProjectLoadOrigin::Snapshot: return ok ? "snapshot_restored" : "snapshot_restore_failed";
    }
    return "not_attempted";
}

bool isDegraded(const ProjectSerializer::LoadResult& result, MuseProjectLoadOrigin origin) {
    return result.schemaVersionAdvanced() ||
           result.migrationOutcome != MigrationOutcome::None ||
           origin == MuseProjectLoadOrigin::Recovery ||
           result.integrity == ProjectSerializer::LoadIntegrity::Mismatch ||
           !result.missingAssets.empty() || !result.changedAssets.empty() || !result.missingPlugins.empty() ||
           // A slot left empty by a plugin that rejected its state is a degraded
           // load even though the blob parsed cleanly: those settings are not
           // being applied right now (#1014).
           !result.unreadablePluginState.empty() ||
           (result.report && !result.report->issues.empty());
}

} // namespace

JSON makeMuseProjectLoadReport(const ProjectSerializer::LoadResult& result,
                               MuseProjectLoadOrigin origin) {
    JSON warnings = JSON::array();
    JSON errors = JSON::array();
    JSON missingPlugins = JSON::array();
    JSON unreadablePluginState = JSON::array();
    JSON missingAssets = JSON::array();
    JSON changedAssets = JSON::array();
    JSON unrestoredState = JSON::array();

    if (!result.ok) {
        errors.push(makeIssueEntry("project_load_failed", result.errorMessage, globalEvidence()));
    }

    if (result.report) {
        for (const auto& issue : result.report->issues) {
            JSON entry = makeIssueEntry(issueCode(issue), issue.message, issueEvidence(issue));
            entry.set("category", JSON(issue.category));
            if (issue.severity == LoadIssueSeverity::Error) {
                errors.push(entry);
            } else {
                warnings.push(entry);
            }

            if (issue.category == "clip" || issue.category == "unit") {
                JSON unrestored = JSON::object();
                unrestored.set("issueCode", JSON(issueCode(issue)));
                unrestored.set("stateKind",
                               JSON(issue.category == "clip" ? "pattern_reference" : "unit_reference"));
                unrestored.set("restored", JSON(false));
                unrestored.set("referencePreserved", JSON(true));
                unrestored.set("evidence", issueEvidence(issue));
                unrestoredState.push(unrestored);
            }
        }
    }

    for (const auto& plugin : result.missingPlugins) {
        const JSON evidence = pluginEvidence(plugin.location);

        JSON missing = JSON::object();
        missing.set("pluginId", JSON(plugin.pluginId));
        missing.set("location", JSON(plugin.location));
        missing.set("placeholderPreserved", JSON(true));
        missing.set("issueCode", JSON("missing_plugin_placeholder"));
        missing.set("evidence", evidence);
        missingPlugins.push(missing);

        warnings.push(makeIssueEntry(
            "missing_plugin_placeholder",
            "Plugin could not be instantiated; its stored slot and opaque state were preserved",
            evidence));

        JSON unrestored = JSON::object();
        unrestored.set("issueCode", JSON("missing_plugin_placeholder"));
        unrestored.set("stateKind", JSON("plugin_instance"));
        unrestored.set("restored", JSON(false));
        unrestored.set("placeholderPreserved", JSON(true));
        unrestored.set("evidence", evidence);
        unrestoredState.push(unrestored);
    }

    // A plugin that IS installed but rejected its own state (#1014). Structurally
    // identical to the block above and semantically the opposite: a missing
    // plugin is not on this machine, this one IS installed and simply could not
    // read what it was given. placeholderPreserved is false on the rejection
    // entry because it is the STATE that was rejected, not the plugin.
    for (const auto& plugin : result.unreadablePluginState) {
        const JSON evidence = pluginEvidence(plugin.location);

        JSON rejected = JSON::object();
        rejected.set("pluginId", JSON(plugin.pluginId));
        rejected.set("location", JSON(plugin.location));
        rejected.set("placeholderPreserved", JSON(false));
        rejected.set("issueCode", JSON("plugin_state_rejected"));
        rejected.set("evidence", evidence);
        unreadablePluginState.push(rejected);

        warnings.push(makeIssueEntry(
            "plugin_state_rejected",
            "Plugin rejected its saved settings; the slot was left empty and the settings preserved on save",
            evidence));

        JSON unrestored = JSON::object();
        unrestored.set("issueCode", JSON("plugin_state_rejected"));
        // NOT "plugin_instance": the slot is empty, but the reason is that the
        // saved state would not load -- not that the plugin is absent. A
        // consumer keying off plugin_instance would report the user as missing
        // a plugin they have installed, and tell them to install it.
        unrestored.set("stateKind", JSON("plugin_state"));
        unrestored.set("restored", JSON(false));
        unrestored.set("placeholderPreserved", JSON(false));
        unrestored.set("evidence", evidence);
        unrestoredState.push(unrestored);
    }

    for (const auto& path : result.missingAssets) {
        const JSON evidence = assetEvidence(path);

        JSON missing = JSON::object();
        missing.set("path", JSON(path));
        missing.set("issueCode", JSON("missing_or_unreadable_asset"));
        missing.set("evidence", evidence);
        missingAssets.push(missing);

        warnings.push(makeIssueEntry("missing_or_unreadable_asset",
                                     "Audio asset was missing or unreadable during project load",
                                     evidence));

        JSON unrestored = JSON::object();
        unrestored.set("issueCode", JSON("missing_or_unreadable_asset"));
        unrestored.set("stateKind", JSON("audio_asset_content"));
        unrestored.set("restored", JSON(false));
        unrestored.set("evidence", evidence);
        unrestoredState.push(unrestored);
    }

    // A file that is there but is not the one the project was saved with (#264): its clips play what it holds now.
    for (const auto& path : result.changedAssets) {
        const JSON evidence = assetEvidence(path);
        JSON changed = JSON::object();
        changed.set("path", JSON(path));
        changed.set("issueCode", JSON("changed_since_saved_asset"));
        changed.set("evidence", evidence);
        changedAssets.push(changed);
        warnings.push(makeIssueEntry("changed_since_saved_asset",
                                     "Audio asset differs from the file the project was saved with", evidence));
    }

    JSON format = JSON::object();
    format.set("encounteredVersion", JSON(static_cast<double>(result.sourceSchemaVersion)));
    format.set("resultingVersion", JSON(static_cast<double>(result.resultingSchemaVersion)));

    JSON migration = JSON::object();
    migration.set("state", JSON(migrationName(result.migrationOutcome)));
    migration.set("schemaVersionAdvanced", JSON(result.schemaVersionAdvanced()));
    migration.set("legacyAudioPatternsSplit", JSON(static_cast<double>(result.legacyAudioPatternsSplit)));

    JSON recovery = JSON::object();
    recovery.set("state", JSON(recoveryName(origin, result.ok)));
    recovery.set("loadOrigin", JSON(originName(origin)));

    JSON report = JSON::object();
    report.set("status", JSON(!result.ok ? "failed" : isDegraded(result, origin) ? "degraded" : "clean"));
    report.set("observed", JSON(true));
    report.set("format", format);
    report.set("migration", migration);
    report.set("recovery", recovery);
    report.set("integrity", JSON(integrityName(result.integrity)));
    report.set("missingPlugins", missingPlugins);
    report.set("unreadablePluginState", unreadablePluginState);
    report.set("missingAssets", missingAssets);
    report.set("changedAssets", changedAssets);
    report.set("unrestoredState", unrestoredState);
    report.set("warnings", warnings);
    report.set("errors", errors);
    return report;
}

} // namespace Aestra
