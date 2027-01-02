// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// DriverRegistrationFailureTest — when the platform's real audio driver is missing at startup, the manager keeps
// the cause and reports it with the fallback, so the app can tell the user why there is no sound (#1274).
//
// On Linux, RegisterPlatformDrivers used to swallow every RtAudio failure in an empty catch and then add the
// silent Dummy driver anyway. The app came up with no sound, no log line and nothing to read. Registration
// cannot be forced to fail here, so this drives the manager the way the registry does: record the cause, add
// the Dummy driver, open a stream.

#include "AestraAudio.h"
#include "DummyAudioDriver.h"
#include "OutputChannels.h"

#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl; // flushed: a crash must show the last line reached
    if (!condition) {
        ++g_failures;
    }
}

int silentCallback(float* out, const float*, uint32_t frames, double, void*) {
    for (uint32_t i = 0; i < frames * 2; ++i) {
        out[i] = 0.0f;
    }
    return 0;
}

// A manager with only the silent driver, as the Linux registry leaves it when RtAudio is missing.
std::unique_ptr<AudioDeviceManager> managerWithOnlyTheSilentDriver() {
    auto manager = std::make_unique<AudioDeviceManager>();
    manager->initialize(false); // no platform drivers: only what the test injects
    manager->addDriver(std::make_unique<DummyAudioDriver>());
    return manager;
}

// A driver that says it is available, with the devices it is given: ASIO on a PC without one has none.
class ListedDriver : public DummyAudioDriver {
public:
    ListedDriver(AudioDriverType type, std::vector<AudioDeviceInfo> devices) : m_type(type), m_devices(std::move(devices)) {}
    AudioDriverType getDriverType() const override { return m_type; }
    std::vector<AudioDeviceInfo> getDevices() override { return m_devices; }
    bool isAvailable() const override { return present; }
    bool openStream(const AudioStreamConfig& config, AudioCallback callback, void* userData) override {
        opened = config.deviceId;
        inputs = config.numInputChannels;
        return works && !m_devices.empty() && DummyAudioDriver::openStream(config, callback, userData);
    }
    void unplugFirst() {
        m_devices.erase(m_devices.begin());
        for (auto& device : m_devices) --device.id;
    }
    bool startStream() override { return starts && DummyAudioDriver::startStream(); }
    uint32_t getStreamBufferSize() const override { return gives != 0 ? gives : DummyAudioDriver::getStreamBufferSize(); }
    uint32_t gives = 0; ///< the buffer it runs with, whatever was asked for; 0: what was asked for
    bool works = true;
    bool starts = true;
    bool present = true;
    uint32_t inputs = 999; ///< the input channels it was last asked for
    uint32_t opened = 999; ///< the id it was last asked for

private:
    AudioDriverType m_type;
    std::vector<AudioDeviceInfo> m_devices;
};

AudioStreamConfig silentConfig(AudioDeviceManager& manager) {
    AudioStreamConfig config;
    config.sampleRate = 48000;
    config.bufferSize = 256;
    config.numOutputChannels = 2;
    for (const auto& device : manager.getDevices()) {
        if (device.maxOutputChannels > 0) {
            config.deviceId = device.id;
            break;
        }
    }
    return config;
}
} // namespace

int main() {
    const std::string cause = "RtAudio failed to start: no sound system found";

    {
        // A device a driver lists without setting every field is still a known device: each field has its default, not
        // what was in memory before. Made over bytes that are all 0xAA, so a field left without one shows it every time.
        alignas(AudioDeviceInfo) unsigned char memory[sizeof(AudioDeviceInfo)];
        std::memset(memory, 0xAA, sizeof(memory));
        auto* made = new (memory) AudioDeviceInfo;
        unsigned char defaultInput = 0xAA, defaultOutput = 0xAA;
        std::memcpy(&defaultInput, &made->isDefaultInput, 1); // the byte itself: a bool that is neither 0 nor 1 cannot be read as one
        std::memcpy(&defaultOutput, &made->isDefaultOutput, 1);
        check(defaultInput == 0 && defaultOutput == 0, "a device nobody called the default is not the default input or output");
        check(made->id == 0 && made->maxInputChannels == 0 && made->maxOutputChannels == 0 && made->preferredSampleRate == 0 &&
                  made->systemRate == 0,
              "and its numbers start at 0");
        made->~AudioDeviceInfo();
    }

    {
        auto manager = managerWithOnlyTheSilentDriver();
        check(manager->getDriverRegistrationFailure().empty(), "nothing recorded before a failure is reported");

        manager->setDriverRegistrationFailure(cause);
        check(manager->getDriverRegistrationFailure() == cause, "the registration failure is kept as given");

        const bool opened = manager->openStream(silentConfig(*manager), silentCallback, nullptr);
        check(opened, "the silent driver still opens, so the app keeps running");
        check(manager->getActiveDriverType() == AudioDriverType::DUMMY, "the active driver is the silent one");
        check(manager->getFallbackReason().find(cause) != std::string::npos,
              "the fallback reason carries the cause, not just 'unavailable'");
        manager->closeStream();
    }

    {
        // Negative control: without a recorded failure the reason must not invent one.
        auto manager = managerWithOnlyTheSilentDriver();
        const bool opened = manager->openStream(silentConfig(*manager), silentCallback, nullptr);
        check(opened, "control: the silent driver opens");
        check(manager->getFallbackReason().find("RtAudio") == std::string::npos,
              "control: no cause appears when none was recorded");
        manager->closeStream();
    }

    {
        // A second initialization must not inherit the first one's cause (CodeRabbit, #1491). The cause is recorded
        // while platform drivers register, so it is cleared just before they register again. Whether real
        // registration succeeds here depends on the machine; either way the stale text must be gone, and so must
        // the fallback reason that was derived from it.
        const std::string stale = "STALE-CAUSE-FROM-A-PREVIOUS-INITIALIZE";
        auto manager = managerWithOnlyTheSilentDriver();
        manager->setDriverRegistrationFailure(stale);
        check(manager->openStream(silentConfig(*manager), silentCallback, nullptr), "stale: the silent driver opens");
        check(manager->getFallbackReason().find(stale) != std::string::npos,
              "stale: the first fallback reason carries the first cause (premise)");
        manager->closeStream();

#ifndef _WIN32
        // Registers the real platform drivers a second time. On a Windows CI machine with no audio hardware, shutting those
        // drivers down crashes after every assertion has passed (a separate, older problem; its own backlog item), so this
        // leg runs where the drivers can be torn down cleanly. The fix itself is platform-independent.
        manager->shutdown();
        manager->initialize(true);
        check(manager->getDriverRegistrationFailure().find(stale) == std::string::npos,
              "a new initialization does not report the previous cause");
        check(manager->getFallbackReason().find(stale) == std::string::npos,
              "a new initialization does not keep a fallback reason built from the previous cause");
        manager->shutdown();
#endif
    }

    {
        // Windows without an ASIO driver (beta report, 27 Dec 2026): ASIO comes first, is "available" and lists nothing.
        AudioDeviceInfo speakers;
        speakers.id = 0;
        speakers.name = "Speakers";
        speakers.maxOutputChannels = 2;
        speakers.isDefaultOutput = true;
        speakers.supportedSampleRates = {48000};
        auto manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        manager->addDriver(std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL, std::vector<AudioDeviceInfo>{}));
        manager->addDriver(std::make_unique<ListedDriver>(AudioDriverType::WASAPI_SHARED, std::vector<AudioDeviceInfo>{speakers}));
        manager->addDriver(std::make_unique<DummyAudioDriver>());
        const auto devices = manager->getDevices();
        check(devices.size() == 1 && devices[0].name == "Speakers", "no ASIO driver: Windows' own devices are listed");
        check(manager->getDefaultOutputDevice().name == "Speakers", "and the default output is one of them");
        check(manager->openStream(silentConfig(*manager), silentCallback, nullptr), "and it opens");
        check(manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED, "on the real driver, not the silent one");
        manager->closeStream();
    }

    {
        // An ASIO driver that will not open: the next driver has its own ids, so it gets its own device.
        const auto device = [](uint32_t id, const char* name, bool standard) {
            AudioDeviceInfo d;
            d.id = id;
            d.name = name;
            d.maxOutputChannels = 2;
            d.isDefaultOutput = standard;
            d.supportedSampleRates = {48000};
            return d;
        };
        const ListedDriver* played = nullptr;
        const auto twoDrivers = [&] {
            auto manager = std::make_unique<AudioDeviceManager>();
            manager->initialize(false);
            auto asio = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL,
                                                       std::vector<AudioDeviceInfo>{device(0, "ASIO4ALL", false), device(1, "Headphones", false)});
            asio->works = false;
            auto windows = std::make_unique<ListedDriver>(AudioDriverType::WASAPI_SHARED,
                                                          std::vector<AudioDeviceInfo>{device(0, "Headphones", false), device(1, "Speakers", true)});
            played = windows.get();
            manager->addDriver(std::move(asio));
            manager->addDriver(std::move(windows));
            return manager;
        };
        auto manager = twoDrivers();
        AudioStreamConfig config = silentConfig(*manager);
        check(manager->openStream(config, silentCallback, nullptr) && played->opened == 1,
              "a device the next driver does not have: its default output, not whatever has that number");
        check(manager->setBufferSize(512) && played->opened == 1, "and a new buffer size leaves it playing there");
        manager->closeStream();
        manager = twoDrivers();
        config.deviceId = 1;
        check(manager->openStream(config, silentCallback, nullptr) && played->opened == 0, "one it does have: found by its name");
        // A new buffer size closes and reopens. The device number is the second driver's by now, not the first one's.
        check(manager->setBufferSize(512) && played->opened == 0, "a new buffer size stays on the same device");
        manager->setPreRestartConfigCallback([](const AudioStreamConfig&) { return false; });
        check(!manager->setBufferSize(1024) && played->opened == 0 && manager->getCurrentConfig().bufferSize == 512,
              "one that is refused goes back to it");
        check(!manager->switchDevice(1) && played->opened == 0, "and so does a refused change of device");
        manager->setPreRestartConfigCallback(nullptr);
        manager->closeStream();

        // Something listed before it is unplugged: the same device has another number now.
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        auto only = std::make_unique<ListedDriver>(
            AudioDriverType::WASAPI_SHARED,
            std::vector<AudioDeviceInfo>{device(0, "A", true), device(1, "B", false), device(2, "C", false)});
        ListedDriver* list = only.get();
        manager->addDriver(std::move(only));
        config.deviceId = 1;
        manager->openStream(config, silentCallback, nullptr);
        list->unplugFirst();
        check(manager->setBufferSize(512) && list->opened == 0 && manager->getCurrentConfig().outputName == "B",
              "a device unplugged before it in the list: still the same one after a new buffer size");
        check(manager->setSampleRate(44100) && list->opened == 0, "and after a new sample rate");
        check(manager->switchDevice(1) && list->opened == 1 && manager->getCurrentConfig().outputName == "C", "and the next one can be picked");
        manager->closeStream();
    }

    // The driver picked in Settings is the one that plays (beta report, 28 Dec 2026): ASIO is registered first, so a PC
    // with an ASIO driver always went back to it, and no other program could be heard.
    {
        const auto device = [](uint32_t id, const char* name, bool standard, uint32_t outs, uint32_t ins) {
            AudioDeviceInfo d;
            d.id = id;
            d.name = name;
            d.maxOutputChannels = outs;
            d.maxInputChannels = ins;
            d.isDefaultOutput = standard;
            d.supportedSampleRates = {48000};
            return d;
        };
        ListedDriver *asio = nullptr, *shared = nullptr;
        const auto windowsPc = [&] {
            auto manager = std::make_unique<AudioDeviceManager>();
            manager->initialize(false);
            auto first = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL,
                                                        std::vector<AudioDeviceInfo>{device(0, "ASIO4ALL", true, 2, 2)});
            auto second = std::make_unique<ListedDriver>(
                AudioDriverType::WASAPI_SHARED,
                std::vector<AudioDeviceInfo>{device(0, "Monitor", false, 2, 0), device(1, "Speakers", true, 2, 0)});
            asio = first.get();
            shared = second.get();
            manager->addDriver(std::move(first));
            manager->addDriver(std::move(second));
            manager->addDriver(std::make_unique<DummyAudioDriver>());
            return manager;
        };
        auto manager = windowsPc();
        AudioStreamConfig config = silentConfig(*manager);
        config.numInputChannels = 2;
        manager->openStream(config, silentCallback, nullptr);
        manager->startStream();
        check(manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL, "premise: nothing picked, ASIO plays");
        check(manager->setPreferredDriverType(AudioDriverType::WASAPI_SHARED) &&
                  manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED,
              "WASAPI Shared picked: it plays, not ASIO");
        check(manager->isStreamRunning() && shared->opened == 1, "on its own default output, and running");
        check(!manager->isUsingFallbackDriver() && manager->getFallbackReason().empty(), "and that is no fallback");
        check(manager->getCurrentConfig().numInputChannels == 0, "it has no input, so none is asked for");
        check(manager->getDevices().size() == 2, "the device list is the picked driver's");
        check(manager->setBufferSize(512) && manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED,
              "a new buffer size stays on it");
        check(manager->switchDevice(0) && manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED && shared->opened == 0,
              "and so does another output");
        check(manager->setPreferredDriverType(AudioDriverType::ASIO_EXTERNAL) &&
                  manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL &&
                  manager->getCurrentConfig().numInputChannels == 2,
              "back to ASIO: it plays again, with its inputs");
        shared->works = false;
        manager->setPreferredDriverType(AudioDriverType::WASAPI_SHARED);
        check(manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL && manager->isUsingFallbackDriver(),
              "one that does not open: there is still sound, and it says it is a fallback");
        shared->works = true;
        check(manager->setPreferredDriverType(AudioDriverType::WASAPI_SHARED) &&
                  manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED,
              "picked again once it does: it is tried again");
        check(manager->setPreferredDriverType(AudioDriverType::DUMMY) && manager->getActiveDriverType() == AudioDriverType::DUMMY,
              "No sound picked: no sound");
        check(!manager->isUsingFallbackDriver(), "and that is no fallback either");
        check(manager->switchDevice(1) && manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED && shared->opened == 1,
              "until an output is picked: it plays on the driver that listed it, not on ASIO");
        check(!manager->isUsingFallbackDriver() && manager->getFallbackReason().empty(), "and that driver is the pick now");
        manager->setPreferredDriverType(AudioDriverType::DUMMY);
        manager->setPreRestartConfigCallback([](const AudioStreamConfig&) { return false; });
        check(!manager->switchDevice(0) && manager->getActiveDriverType() == AudioDriverType::DUMMY && !manager->isUsingFallbackDriver(),
              "an output that is refused: still No sound");
        manager->setPreRestartConfigCallback(nullptr);
        manager->closeStream();

        // The next start: the saved driver is set before anything is open.
        manager = windowsPc();
        manager->setPreferredDriverType(AudioDriverType::WASAPI_SHARED);
        check(manager->getDefaultOutputDevice().name == "Speakers", "set before opening: its devices are the ones offered");
        config.deviceId = manager->getDefaultOutputDevice().id;
        config.numInputChannels = 0;
        check(manager->openStream(config, silentCallback, nullptr) && manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED &&
                  shared->opened == 1 && asio->opened == 999,
              "and it opens there without touching ASIO");
        check(manager->setPreferredDriverType(AudioDriverType::ASIO_EXTERNAL) && manager->getCurrentConfig().numInputChannels == 2,
              "ASIO picked after a start without inputs: it can record");
        manager->closeStream();

        // ASIO refuses a larger buffer, the next driver takes it with its own input, and Aestra refuses that: all of the old
        // configuration comes back, the input too, or ASIO's list is searched for the other driver's input (review, #1726).
        for (const int change : {0, 1, 2}) {
            manager = std::make_unique<AudioDeviceManager>();
            manager->initialize(false);
            auto first = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL,
                                                        std::vector<AudioDeviceInfo>{device(0, "ASIO4ALL", true, 2, 2), device(1, "Other", false, 2, 2)});
            asio = first.get();
            manager->addDriver(std::move(first));
            manager->addDriver(std::make_unique<ListedDriver>(
                AudioDriverType::WASAPI_SHARED,
                std::vector<AudioDeviceInfo>{device(0, "Speakers", true, 2, 0), device(3, "Microphone", false, 0, 1)}));
            config = silentConfig(*manager);
            config.numInputChannels = 2;
            manager->openStream(config, silentCallback, nullptr);
            manager->setPreRestartConfigCallback([asio](const AudioStreamConfig&) { asio->works = true; return false; });
            asio->works = false;
            const bool changed = change == 0   ? manager->setBufferSize(1024)
                                 : change == 1 ? manager->setSampleRate(44100)
                                               : manager->switchDevice(1);
            const AudioStreamConfig after = manager->getCurrentConfig();
            check(!changed && manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL && after.numInputChannels == 2 &&
                      after.inputDeviceId == 0 && after.deviceId == 0 && after.bufferSize == 256 && after.sampleRate == 48000,
                  std::string("a refused change that went to another driver: ASIO is back with its input, after a new ") +
                      (change == 0 ? "buffer size" : change == 1 ? "sample rate" : "output"));
            manager->closeStream();
        }

        // The same input under the same number in both lists, with fewer channels in the second one.
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        for (const uint32_t channels : {8u, 2u}) {
            auto driver = std::make_unique<ListedDriver>(channels == 8 ? AudioDriverType::ASIO_EXTERNAL : AudioDriverType::WASAPI_SHARED,
                                                         std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, channels)});
            driver->works = channels == 2;
            (channels == 8 ? asio : shared) = driver.get();
            manager->addDriver(std::move(driver));
        }
        config = silentConfig(*manager);
        config.numInputChannels = 8;
        check(manager->openStream(config, silentCallback, nullptr) && shared->inputs == 2 && manager->getCurrentConfig().numInputChannels == 2,
              "the same input with fewer channels on the next driver: no more than it has are asked for");
        asio->works = true;
        check(manager->setPreferredDriverType(AudioDriverType::ASIO_EXTERNAL) && asio->inputs == 8 &&
                  manager->getCurrentConfig().numInputChannels == 8,
              "and back on the first driver: all eight again");
        manager->closeStream();

        // The interface was lost and is back, but on another driver, which numbers its input another way.
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        {
            auto first = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 2)});
            auto second = std::make_unique<ListedDriver>(
                AudioDriverType::RTAUDIO, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 0), device(2, "Webcam", false, 0, 2), device(3, "Interface", false, 0, 1)});
            asio = first.get();
            shared = second.get();
            manager->addDriver(std::move(first));
            manager->addDriver(std::move(second));
            manager->addDriver(std::make_unique<DummyAudioDriver>());
        }
        config = silentConfig(*manager);
        config.numInputChannels = 2;
        check(manager->openStream(config, silentCallback, nullptr) && manager->startStream() && asio->inputs == 2, "premise: ASIO plays and records");
        manager->stopHealthMonitor(); // the test does the looking
        manager->setRestoreProbeInterval(std::chrono::milliseconds(0));
        check(manager->switchToSafetyDriver() && manager->getActiveDriverType() == AudioDriverType::DUMMY, "premise: it is lost");
        asio->present = false;
        manager->tryRestorePreferredDriver(); // seen once
        check(manager->tryRestorePreferredDriver() && manager->getActiveDriverType() == AudioDriverType::RTAUDIO, "back on the other driver");
        check(manager->getCurrentConfig().inputDeviceId == 3 && shared->inputs == 1, "with the input of the same name and its one channel, not the old number");
        check(manager->getActiveInputName() == "Interface", "and it is known by that name");
        manager->closeStream();

        // The interface is back on both drivers and the first one refuses: the second one plays, not the silent one.
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        for (const auto type : {AudioDriverType::ASIO_EXTERNAL, AudioDriverType::RTAUDIO}) {
            const uint32_t id = type == AudioDriverType::RTAUDIO ? 129 : 0;
            auto driver = std::make_unique<ListedDriver>(type, std::vector<AudioDeviceInfo>{device(id, "Interface", true, 2, 2)});
            (type == AudioDriverType::RTAUDIO ? shared : asio) = driver.get();
            manager->addDriver(std::move(driver));
        }
        manager->addDriver(std::make_unique<DummyAudioDriver>());
        config = silentConfig(*manager);
        config.numInputChannels = 2;
        check(manager->openStream(config, silentCallback, nullptr) && manager->startStream() && manager->getActiveInputName() == "Interface",
              "premise: ASIO plays, and its input is known by name");
        manager->stopHealthMonitor();
        manager->setRestoreProbeInterval(std::chrono::milliseconds(0));
        check(manager->switchToSafetyDriver() && manager->getActiveDriverType() == AudioDriverType::DUMMY, "premise: it is lost");
        asio->works = false;
        manager->tryRestorePreferredDriver(); // seen once
        check(manager->tryRestorePreferredDriver() && manager->getActiveDriverType() == AudioDriverType::RTAUDIO &&
                  manager->getCurrentConfig().deviceId == 129 && manager->isStreamRunning(),
              "the first driver refuses to come back: the next one that has the interface plays");
        manager->switchToSafetyDriver();
        shared->works = false;
        manager->tryRestorePreferredDriver();
        check(!manager->tryRestorePreferredDriver() && manager->getActiveDriverType() == AudioDriverType::DUMMY && manager->isStreamRunning(),
              "both refuse: the silent driver runs again");
        manager->closeStream();

        // Back on a driver with another input: that input's name is the one saved. And a driver that opens but does not start
        // has already given the engine its rate and buffer: the silent driver's are given again (review, #1726).
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        {
            auto first = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 2)});
            auto second = std::make_unique<ListedDriver>(
                AudioDriverType::RTAUDIO, std::vector<AudioDeviceInfo>{device(129, "Interface", true, 2, 0), device(130, "Webcam", false, 0, 1)});
            second->starts = false;
            asio = first.get();
            shared = second.get();
            manager->addDriver(std::move(first));
            manager->addDriver(std::move(second));
            manager->addDriver(std::make_unique<DummyAudioDriver>());
        }
        config = silentConfig(*manager);
        config.numInputChannels = 2;
        manager->openStream(config, silentCallback, nullptr);
        manager->startStream();
        manager->stopHealthMonitor();
        manager->setRestoreProbeInterval(std::chrono::milliseconds(0));
        manager->switchToSafetyDriver();
        asio->present = false;
        AudioStreamConfig told;
        int timesTold = 0;
        manager->setPreRestartConfigCallback([&](const AudioStreamConfig& granted) { told = granted; ++timesTold; return true; });
        manager->tryRestorePreferredDriver();
        check(!manager->tryRestorePreferredDriver() && manager->getActiveDriverType() == AudioDriverType::DUMMY && manager->isStreamRunning(),
              "it opens and does not start: the silent driver runs again");
        check(timesTold == 2 && told.deviceId == manager->getCurrentConfig().deviceId && told.deviceId == 0 && told.numInputChannels == 0,
              "and the engine has the silent driver's settings, not those of the one that did not start");
        shared->starts = true;
        manager->tryRestorePreferredDriver();
        const bool restored = manager->tryRestorePreferredDriver();
        const uint32_t from = manager->getCurrentConfig().inputDeviceId;
        check(restored && manager->getActiveInputName() == (manager->getCurrentConfig().numInputChannels == 0 ? "" : from == 130 ? "Webcam" : "Interface"),
              "once it starts: the input is called what it is");
        manager->setPreRestartConfigCallback(nullptr);
        manager->closeStream();

        // The usual first driver refused at the start and is ready now. A refused change goes back to the one that played.
        for (const int change : {0, 1, 2, 3}) {
            manager = std::make_unique<AudioDeviceManager>();
            manager->initialize(false);
            auto first = std::make_unique<ListedDriver>(
                AudioDriverType::RTAUDIO, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 2), device(1, "Other", false, 2, 2)});
            auto second = std::make_unique<ListedDriver>(
                AudioDriverType::ASIO_EXTERNAL, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 2), device(1, "Other", false, 2, 2)});
            first->works = false;
            ListedDriver* usual = first.get();
            manager->addDriver(std::move(first));
            manager->addDriver(std::move(second));
            config = silentConfig(*manager);
            config.numInputChannels = 2;
            check(manager->openStream(config, silentCallback, nullptr) && manager->startStream() &&
                      manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL, "premise: the second driver plays");
            usual->works = true;
            manager->setPreRestartConfigCallback([](const AudioStreamConfig&) { return false; });
            const bool changed = change == 0   ? manager->setBufferSize(1024)
                                 : change == 1 ? manager->setSampleRate(44100)
                                 : change == 2 ? manager->switchDevice(1)
                                               : manager->switchInputDevice(1);
            const AudioStreamConfig after = manager->getCurrentConfig();
            check(!changed && manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL && after.numInputChannels == 2 &&
                      after.bufferSize == 256 && after.sampleRate == 48000 && after.deviceId == 0 && after.inputDeviceId == 0 &&
                      manager->isStreamRunning() && manager->getActiveInputName() == "Interface",
                  std::string("a refused change stays on the driver that played, after a new ") +
                      (change == 0 ? "buffer size" : change == 1 ? "sample rate" : change == 2 ? "output" : "input"));
            manager->closeStream();
        }

        // The driver from before opens again and has changed: it gives another buffer, or it does not start (review, #1726).
        for (const bool starts : {true, false}) {
            manager = std::make_unique<AudioDeviceManager>();
            manager->initialize(false);
            auto only = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 2)});
            ListedDriver* driver = only.get();
            manager->addDriver(std::move(only));
            manager->addDriver(std::make_unique<DummyAudioDriver>());
            config = silentConfig(*manager);
            config.numInputChannels = 2;
            check(manager->openStream(config, silentCallback, nullptr) && manager->startStream() &&
                      manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL, "premise: it plays");
            uint32_t engineHas = 256, engineInputs = 2;
            int asked = 0;
            manager->setPreRestartConfigCallback([&](const AudioStreamConfig& granted) {
                if (++asked == 1) { // the change itself is refused, and the driver is not the same afterwards
                    if (starts) driver->gives = 512;
                    driver->starts = starts;
                    return false;
                }
                engineHas = granted.bufferSize;
                engineInputs = granted.numInputChannels;
                return true;
            });
            int lost = 0;
            manager->setDriverModeChangeCallback([&](AudioDriverType, AudioDriverType now, const std::string&) { lost += now == AudioDriverType::DUMMY; });
            check(!manager->setBufferSize(1024) && manager->isStreamRunning(), "a refused change never leaves a stopped driver");
            if (starts) {
                check(manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL && engineHas == 512 && asked == 2,
                      "it came back with another buffer: the engine has that one");
            } else {
                check(manager->getActiveDriverType() == AudioDriverType::DUMMY && lost == 1, "it did not start: the silent driver runs, and the app is told");
                check(asked == 2 && engineHas == 256 && engineInputs == 0, "and the engine has the silent driver's settings");
                manager->stopHealthMonitor();
                manager->setRestoreProbeInterval(std::chrono::milliseconds(0));
                driver->starts = true;
                manager->tryRestorePreferredDriver();
                check(manager->tryRestorePreferredDriver() && manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL && manager->isStreamRunning(),
                      "and the sound comes back by itself");
            }
            manager->closeStream();
        }

        // The same without a silent driver to take over: nothing is left open and stopped.
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        {
            auto only = std::make_unique<ListedDriver>(AudioDriverType::ASIO_EXTERNAL, std::vector<AudioDeviceInfo>{device(0, "Interface", true, 2, 2)});
            ListedDriver* driver = only.get();
            manager->addDriver(std::move(only));
            check(manager->openStream(silentConfig(*manager), silentCallback, nullptr) && manager->startStream(), "premise: it plays");
            manager->setPreRestartConfigCallback([&](const AudioStreamConfig&) { return driver->starts = false; });
            check(!manager->setBufferSize(1024) && manager->getActiveDriverType() == AudioDriverType::UNKNOWN && !manager->isStreamRunning(),
                  "no silent driver: the stopped one does not stay open");
        }

        // Exclusive refused, as when another program holds the device.
        manager = std::make_unique<AudioDeviceManager>();
        manager->initialize(false);
        for (const auto type : {AudioDriverType::ASIO_EXTERNAL, AudioDriverType::WASAPI_EXCLUSIVE, AudioDriverType::WASAPI_SHARED}) {
            auto driver = std::make_unique<ListedDriver>(type, std::vector<AudioDeviceInfo>{device(0, "Speakers", true, 2, 0)});
            driver->works = type != AudioDriverType::WASAPI_EXCLUSIVE;
            manager->addDriver(std::move(driver));
        }
        check(manager->openStream(silentConfig(*manager), silentCallback, nullptr) &&
                  manager->getActiveDriverType() == AudioDriverType::ASIO_EXTERNAL, "premise: ASIO plays");
        manager->setPreferredDriverType(AudioDriverType::WASAPI_EXCLUSIVE);
        check(manager->getActiveDriverType() == AudioDriverType::WASAPI_SHARED, "Exclusive refused: Shared plays, not ASIO");
        manager->closeStream();
    }

    // A 7.1 headset takes eight channels and the mix has two: reading eight from two ran past the end (review, #1720).
    {
        const std::vector<float> stereo{0.5f, -0.25f, 1.0f, 0.75f};
        std::vector<float> surround(16, 9.0f);
        fitOutputChannels(stereo.data(), 2, surround.data(), 8, 2);
        check(surround == std::vector<float>{0.5f, -0.25f, 0, 0, 0, 0, 0, 0, 1.0f, 0.75f, 0, 0, 0, 0, 0, 0},
              "on a surround output the mix plays front left and right, the rest is silent");
        std::vector<float> mono(2, 9.0f);
        fitOutputChannels(stereo.data(), 2, mono.data(), 1, 2);
        check(mono == std::vector<float>{0.125f, 0.875f}, "on a mono output both sides are heard");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "driver registration failure passed\n";
    return 0;
}
