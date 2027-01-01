// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file AestraUnifiedProfiler.cpp
 * @brief Unified performance profiler implementation
 */

#include "AestraUnifiedProfiler.h"

#include "AestraLog.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <thread>

namespace Aestra {

// Static member initialization
std::atomic<uint32_t> UnifiedZoneEntry::s_nextZoneId{1};

//==============================================================================
// ScopedTimer Implementation
//==============================================================================

ScopedTimer::ScopedTimer(const char* name) : m_name(name), m_start(std::chrono::steady_clock::now()) {
    UnifiedProfiler::getInstance().beginZone(name);
}

ScopedTimer::~ScopedTimer() {
    UnifiedProfiler::getInstance().endZone(m_name);
}

//==============================================================================
// UnifiedProfiler Implementation
//==============================================================================

UnifiedProfiler& UnifiedProfiler::getInstance() {
    static UnifiedProfiler instance;
    return instance;
}

UnifiedProfiler::UnifiedProfiler()
    : m_frameStart(std::chrono::steady_clock::now()), m_renderEnd(m_frameStart), m_swapEnd(m_frameStart),
      m_lastFrameEnd(m_frameStart), m_fpsTimer(m_frameStart) {
    m_history.reserve(HISTORY_SIZE);
    m_zoneStack.reserve(16);  // Typical max nesting depth
    m_threadStats.reserve(8); // Typical thread count

    // Initialize export metadata
    m_exportMetadata.buildInfo = "AESTRA-2025-Core";
    m_exportMetadata.exportTime = std::chrono::steady_clock::now();

    Log::info("Unified Profiler initialized");
}

void UnifiedProfiler::beginZone(const char* name, uint32_t threadId, const char* threadName) {
    if (!m_enabled)
        return;

    uint32_t actualThreadId = threadId;
    std::string actualThreadName = threadName ? threadName : "";

    if (threadId == 0) {
        actualThreadId = getCurrentThreadId();
        if (threadName == nullptr) {
            actualThreadName = getCurrentThreadName();
        }
    }

    pushZone(name, actualThreadId, actualThreadName.c_str());
}

void UnifiedProfiler::endZone(const char* name) {
    if (!m_enabled)
        return;

    popZone(name);
}

void UnifiedProfiler::pushZone(const char* name, uint32_t threadId, const char* threadName) {
    UnifiedZoneEntry entry;
    entry.name = name;
    entry.startUs = getMicroseconds();
    entry.threadId = threadId;
    entry.threadName = threadName ? threadName : "";
    entry.zoneId = UnifiedZoneEntry::s_nextZoneId.fetch_add(1);

    // Set parent zone ID if we have a current zone
    if (!m_zoneStack.empty()) {
        entry.parentZoneId = m_zoneStack.back().zone.zoneId;
    }

    ZoneStackEntry stackEntry;
    stackEntry.zone = entry;
    stackEntry.startTime = std::chrono::steady_clock::now();

    m_zoneStack.push_back(stackEntry);

    // Update thread stats
    ThreadStats& threadStats = getOrCreateThreadStats(threadId, threadName);
    threadStats.zoneCount++;
}

void UnifiedProfiler::popZone(const char* name) {
    if (m_zoneStack.empty())
        return;

    uint64_t endUs = getMicroseconds();

    // Find matching zone in stack (pop until found)
    for (auto it = m_zoneStack.rbegin(); it != m_zoneStack.rend(); ++it) {
        if (it->zone.name == name) {
            it->zone.endUs = endUs;
            it->zone.durationUs = endUs - it->zone.startUs;

            // Accumulate to current frame stats by zone name
            double durationUs = static_cast<double>(it->zone.durationUs);
            if (std::string(name) == "UI_Update") {
                m_currentFrame.uiUpdateUs += durationUs;
            } else if (std::string(name) == "Render_Prep") {
                m_currentFrame.renderPrepUs += durationUs;
            } else if (std::string(name) == "GPU_Submit") {
                m_currentFrame.gpuSubmitUs += durationUs;
            } else if (std::string(name) == "Input_Poll") {
                m_currentFrame.inputPollUs += durationUs;
            }

            // Update thread-specific CPU time
            ThreadStats& threadStats = getOrCreateThreadStats(it->zone.threadId, it->zone.threadName.c_str());
            threadStats.cpuTimeMs += durationUs / 1000.0;

            // Record the finished zone into the current frame's zone list so it can be exported
            UnifiedZoneEntry finished = it->zone;
            if (m_currentFrame.zones.size() < 10000) { // safety cap
                m_currentFrame.zones.push_back(finished);
            }

            // Remove from stack
            m_zoneStack.erase(std::next(it).base());
            break;
        }
    }
}

void UnifiedProfiler::beginFrame() {
    if (!m_enabled)
        return;

    m_frameStart = std::chrono::steady_clock::now();
    m_renderEnd = m_frameStart;
    m_swapEnd = m_frameStart;

    // Reset current frame
    m_currentFrame = AdvancedFrameStats();
    m_currentFrame.frameStartUs = getMicroseconds();

    // Clear active alerts for this frame
    m_currentFrame.alerts.clear();
}

void UnifiedProfiler::endFrame() {
    if (!m_enabled)
        return;

    auto frameEnd = std::chrono::steady_clock::now();

    // Calculate total frame time
    auto frameDuration = std::chrono::duration_cast<std::chrono::microseconds>(frameEnd - m_frameStart);
    m_currentFrame.totalTimeMs = frameDuration.count() / 1000.0;

    // Calculate breakdown times (from NUIFrameProfiler logic)
    m_currentFrame.renderTimeMs = std::chrono::duration<double, std::milli>(m_renderEnd - m_frameStart).count();
    m_currentFrame.swapTimeMs = std::chrono::duration<double, std::milli>(m_swapEnd - m_renderEnd).count();

    // Sleep time = total - render - swap
    m_currentFrame.sleepTimeMs = m_currentFrame.totalTimeMs - m_currentFrame.renderTimeMs - m_currentFrame.swapTimeMs;

    // Calculate CPU time (zone timings)
    m_currentFrame.cpuTimeMs =
        (m_currentFrame.uiUpdateUs + m_currentFrame.renderPrepUs + m_currentFrame.inputPollUs) / 1000.0;

    // GPU time is approximated by submit time (actual GPU time needs GL queries)
    m_currentFrame.gpuTimeMs = m_currentFrame.gpuSubmitUs / 1000.0;

    // Update performance alerts
    updatePerformanceAlerts();

    // Detect performance regressions
    if (m_regressionDetectionEnabled) {
        detectPerformanceRegressions();
    }

    // Add to history
    if (m_history.size() < HISTORY_SIZE) {
        m_history.push_back(m_currentFrame);
    } else {
        m_history[m_historyIndex] = m_currentFrame;
        m_historyIndex = (m_historyIndex + 1) % HISTORY_SIZE;
    }

    // Update running averages
    updateAverages();

    // Update FPS counter (every second)
    m_fpsFrameCount++;
    auto fpsDuration = std::chrono::duration_cast<std::chrono::milliseconds>(frameEnd - m_fpsTimer);
    if (fpsDuration.count() >= 1000) {
        m_fps = m_fpsFrameCount * 1000.0 / fpsDuration.count();
        m_fpsFrameCount = 0;
        m_fpsTimer = frameEnd;
    }

    m_frameCount++;
    m_lastFrameEnd = frameEnd;
}

void UnifiedProfiler::recordMemoryAllocation(size_t bytes) {
    if (!m_enabled)
        return;

    m_currentFrame.memory.allocationCount++;
    m_currentFrame.memory.currentBytes += bytes;

    if (m_currentFrame.memory.currentBytes > m_currentFrame.memory.peakBytes) {
        m_currentFrame.memory.peakBytes = m_currentFrame.memory.currentBytes;
    }

    // Update average allocation size
    double totalAllocated = static_cast<double>(m_currentFrame.memory.currentBytes);
    double totalAllocs = static_cast<double>(m_currentFrame.memory.allocationCount);
    if (totalAllocs > 0) {
        m_currentFrame.memory.averageAllocationSize = totalAllocated / totalAllocs;
    }
}

void UnifiedProfiler::recordMemoryDeallocation(size_t bytes) {
    if (!m_enabled)
        return;

    m_currentFrame.memory.deallocationCount++;
    if (bytes <= m_currentFrame.memory.currentBytes) {
        m_currentFrame.memory.currentBytes -= bytes;
    }
}

void UnifiedProfiler::setAudioEngine(Audio::AudioEngine* engine) {
    m_audioEngine = engine;
}

ThreadStats& UnifiedProfiler::getOrCreateThreadStats(uint32_t threadId, const char* threadName) {
    auto it = m_threadStats.find(threadId);
    if (it != m_threadStats.end()) {
        return it->second;
    }

    ThreadStats stats;
    stats.threadId = threadId;
    stats.threadName = threadName ? threadName : "Unknown";
    m_threadStats[threadId] = stats;
    return m_threadStats[threadId];
}

std::string UnifiedProfiler::getCurrentThreadName() const {
    auto threadId = std::this_thread::get_id();

    // Map common thread IDs to names
    std::hash<std::thread::id> hasher;
    uint32_t id = static_cast<uint32_t>(hasher(threadId));

    if (id == 1)
        return "Main";
    if (id == 2)
        return "Audio";
    if (id == 3)
        return "Render";

    return "Worker_" + std::to_string(id);
}

uint32_t UnifiedProfiler::getCurrentThreadId() const {
    std::hash<std::thread::id> hasher;
    return static_cast<uint32_t>(hasher(std::this_thread::get_id()));
}

void UnifiedProfiler::updateAverages() {
    if (m_history.empty())
        return;

    // Calculate averages over last 60 frames (1 second at 60fps)
    size_t sampleCount = std::min(size_t(60), m_history.size());
    AdvancedFrameStats avg{};

    for (size_t i = 0; i < sampleCount; ++i) {
        size_t idx = (m_historyIndex + HISTORY_SIZE - i - 1) % m_history.size();
        if (idx >= m_history.size())
            continue;

        const auto& frame = m_history[idx];

        // Basic timing
        avg.cpuTimeMs += frame.cpuTimeMs;
        avg.gpuTimeMs += frame.gpuTimeMs;
        avg.totalTimeMs += frame.totalTimeMs;
        avg.renderTimeMs += frame.renderTimeMs;
        avg.swapTimeMs += frame.swapTimeMs;
        avg.sleepTimeMs += frame.sleepTimeMs;

        // Audio
        avg.audioLoadPercent += frame.audioLoadPercent;
        avg.audioXruns += frame.audioXruns;

        // Rendering
        avg.drawCalls += frame.drawCalls;
        avg.widgetCount += frame.widgetCount;
        avg.triangles += frame.triangles;

        // Memory
        avg.memory.peakBytes = std::max(avg.memory.peakBytes, frame.memory.peakBytes);
        avg.memory.allocationCount += frame.memory.allocationCount;
        avg.memory.deallocationCount += frame.memory.deallocationCount;
    }

    double scale = 1.0 / sampleCount;
    avg.cpuTimeMs *= scale;
    avg.gpuTimeMs *= scale;
    avg.totalTimeMs *= scale;
    avg.renderTimeMs *= scale;
    avg.swapTimeMs *= scale;
    avg.sleepTimeMs *= scale;
    avg.audioLoadPercent *= scale;
    avg.audioXruns = static_cast<uint32_t>(avg.audioXruns * scale);
    avg.drawCalls = static_cast<uint32_t>(avg.drawCalls * scale);
    avg.widgetCount = static_cast<uint32_t>(avg.widgetCount * scale);
    avg.triangles = static_cast<uint32_t>(avg.triangles * scale);

    // Average allocation size
    if (avg.memory.allocationCount > 0) {
        avg.memory.averageAllocationSize = static_cast<double>(avg.memory.currentBytes) / avg.memory.allocationCount;
    }

    m_averageStats = avg;
}

void UnifiedProfiler::updatePerformanceAlerts() {
    // Frame time spike detection
    if (m_currentFrame.totalTimeMs > m_thresholds.frameTimeMs) {
        PerformanceAlertData alert;
        alert.type = PerformanceAlert::FrameTimeSpike;
        alert.message = "Frame time spike: " + std::to_string(m_currentFrame.totalTimeMs) +
                        "ms (threshold: " + std::to_string(m_thresholds.frameTimeMs) + "ms)";
        alert.value = m_currentFrame.totalTimeMs;
        alert.threshold = m_thresholds.frameTimeMs;
        alert.timestamp = std::chrono::steady_clock::now();
        m_currentFrame.alerts.push_back(alert);
        m_activeAlerts.push_back(alert);
    }

    // High audio load detection
    if (m_currentFrame.audioLoadPercent > m_thresholds.audioLoadPercent) {
        PerformanceAlertData alert;
        alert.type = PerformanceAlert::HighAudioLoad;
        alert.message = "High audio load: " + std::to_string(m_currentFrame.audioLoadPercent) +
                        "% (threshold: " + std::to_string(m_thresholds.audioLoadPercent) + "%)";
        alert.value = m_currentFrame.audioLoadPercent;
        alert.threshold = m_thresholds.audioLoadPercent;
        alert.timestamp = std::chrono::steady_clock::now();
        m_currentFrame.alerts.push_back(alert);
        m_activeAlerts.push_back(alert);
    }

    // Audio xrun detection
    if (m_currentFrame.audioXruns > 0) {
        PerformanceAlertData alert;
        alert.type = PerformanceAlert::AudioXrun;
        alert.message = "Audio xrun detected: " + std::to_string(m_currentFrame.audioXruns) + " underruns";
        alert.value = static_cast<double>(m_currentFrame.audioXruns);
        alert.threshold = 0.0;
        alert.timestamp = std::chrono::steady_clock::now();
        m_currentFrame.alerts.push_back(alert);
        m_activeAlerts.push_back(alert);
    }
}

void UnifiedProfiler::detectPerformanceRegressions() {
    // Only check every 300 frames (5 seconds at 60fps) to avoid noise
    if (m_frameCount % 300 != 0)
        return;

    const auto& current = m_averageStats;

    // Check frame time regression
    auto baselineIt = m_baselines.find("frameTimeMs");
    if (baselineIt != m_baselines.end()) {
        double regression = ((current.totalTimeMs - baselineIt->second) / baselineIt->second) * 100.0;
        if (regression > 20.0) { // 20% regression threshold
            PerformanceRegression pr;
            pr.currentAvg = current.totalTimeMs;
            pr.baselineAvg = baselineIt->second;
            pr.regressionPercent = regression;
            pr.metricName = "Frame Time";
            pr.detectedAt = std::chrono::steady_clock::now();
            m_regressions.push_back(pr);
        }
    }

    // Check audio load regression
    baselineIt = m_baselines.find("audioLoadPercent");
    if (baselineIt != m_baselines.end()) {
        double regression = ((current.audioLoadPercent - baselineIt->second) / baselineIt->second) * 100.0;
        if (regression > 30.0) { // 30% regression threshold for audio
            PerformanceRegression pr;
            pr.currentAvg = current.audioLoadPercent;
            pr.baselineAvg = baselineIt->second;
            pr.regressionPercent = regression;
            pr.metricName = "Audio Load";
            pr.detectedAt = std::chrono::steady_clock::now();
            m_regressions.push_back(pr);
        }
    }
}

uint64_t UnifiedProfiler::getMicroseconds() const {
    auto now = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch());
    return duration.count();
}

} // namespace Aestra