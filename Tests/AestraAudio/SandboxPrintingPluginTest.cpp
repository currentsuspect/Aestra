// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxPrintingPluginTest — a plugin that prints text does not break its conversation with the app.
//
// The helper answers the app on a pipe that used to be its standard output, so anything printed there (a plugin's printf, our
// own log) was read as the answer to the command in progress. Seen on Vital and the RF plugins: one log line in the middle of
// an audio block marked a working plugin crashed. This prints both ways inside a command and checks the answers stay in step.

#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginFactory.h"
#include "Plugin/PluginHostTestHooks.h"

#include <filesystem>
#include <iostream>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++g_failures;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "AestraPluginHost not given or not found; skipping.\n";
        return 77;
    }
    PluginInfo info;
    info.id = info.name = "__aestra_test_echo__";
    info.vendor = "Aestra Test";
    info.format = PluginFormat::VST3;
    info.type = PluginType::Effect;
    info.path = "/tmp/aestra-test-plugin.vst3";
    info.numAudioInputs = info.numAudioOutputs = 2;

    OutOfProcessPluginFactory factory(argv[1]);
    PluginInstancePtr created;
    factory.createPluginAsync(info, [&](PluginInstancePtr instance) { created = std::move(instance); });
    if (!created || !created->initialize(48000.0, 256)) {
        std::cerr << "could not start the echo plugin\n";
        return 1;
    }
    created->activate();
    auto& instance = dynamic_cast<OutOfProcessPluginInstance&>(*created);
    for (int i = 0; i < 3; ++i) {
        const std::string answer = instance.sendRawCommandForTest("TESTPRINT");
        check(answer == "OK TESTPRINT", "the answer is the helper's, not the printed text (got \"" + answer + "\")");
    }
    const std::string ping = instance.sendRawCommandForTest("PING");
    check(ping.rfind("OK", 0) == 0 && ping.find("plugin") == std::string::npos, "the next command gets its own answer (got \"" + ping + "\")");
    check(!instance.isCrashed(), "the plugin is not marked crashed");
    created->deactivate();
    created->shutdown();
    std::cout << (g_failures ? "FAILED\n" : "All checks passed\n");
    return g_failures ? 1 : 0;
}
