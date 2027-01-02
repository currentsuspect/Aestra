// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Plays Aestra for tools/updater/updater_e2e_test.py, on every system. "stand-in.txt" beside the program says what to do:
//
//   run <marker> <seconds> <exit code>   write <marker> beside itself, stay open, then end with that code
//   update                               unpack a package and hand over to the updater the way Aestra does, then end
//   <package>                            (each path on a line of its own)
//   <result file>

#include "UpdateInstall.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

int main() {
    namespace fs = std::filesystem;
    using namespace Aestra::License;
    const fs::path self(currentExecutablePath()), dir = self.parent_path();
    std::ifstream plan(dir / "stand-in.txt");
    std::string what;
    plan >> what;
    if (what == "run") {
        std::string marker;
        int seconds = 0, code = 0;
        plan >> marker >> seconds >> code;
        std::ofstream(dir / marker, std::ios::app) << "started\n";
        std::this_thread::sleep_for(std::chrono::seconds(seconds));
        return code;
    }
    if (what == "update") {
        std::string package, result, error;
        std::getline(plan >> std::ws, package);
        std::getline(plan >> std::ws, result);
        UpdateLayout layout; // as UpdateNotifier::makeLayout
        layout.appDir = dir.string();
        layout.executableName = self.filename().string();
        layout.updaterName = "AestraUpdater" + self.extension().string();
        if (extractUpdatePackage(package, layout.stagedDir(), layout.executableName, &error)
            && launchUpdater(layout, result, "0.8.1", "0.8.2", currentProcessId(), &error)) return 0;
        std::cerr << "stand-in: " << error << "\n";
    }
    return 70;
}
