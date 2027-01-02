#include "Core/JournalManager.h"

#include "AestraLog.h"
#include "Core/JournalCodec.h"

#include <filesystem>

namespace Aestra::Audio {

namespace {

int64_t steadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

uint64_t systemNowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
}

} // namespace

JournalManager::JournalManager() = default;

JournalManager::~JournalManager() {
    shutdown();
}

void JournalManager::initialize(Config config) {
    shutdown();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_config = std::move(config);
        m_haveBase = false;
        m_lastRoot = JSON();
        m_lastHash = 0;
        m_nextSeq = 1;
        ++m_generation;
        m_sizeWarned = false;
        m_failed = false;
        m_lastFrameTime = {};
    }
    m_isDirty.store(false, std::memory_order_release);
    m_forceCapture.store(false, std::memory_order_release);
    m_enabled.store(m_config.enabled, std::memory_order_release);
    m_shouldStop.store(false, std::memory_order_release);
    m_initialized.store(true, std::memory_order_release);
    m_thread = std::make_unique<std::thread>([this]() { threadFunc(); });
}

void JournalManager::shutdown() {
    m_shouldStop.store(true, std::memory_order_release);
    m_cv.notify_all();
    if (m_thread && m_thread->joinable())
        m_thread->join();
    m_thread.reset();
    m_initialized.store(false, std::memory_order_release);
}

std::string JournalManager::journalPath() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_config.journalPath;
}

void JournalManager::markDirty() {
    m_lastDirtyMs.store(steadyNowMs(), std::memory_order_release);
    m_isDirty.store(true, std::memory_order_release);
    m_cv.notify_all();
}

void JournalManager::flushNow() {
    if (!m_isDirty.load(std::memory_order_acquire))
        return;
    m_forceCapture.store(true, std::memory_order_release);
    m_cv.notify_all();
}

void JournalManager::clearJournal() {
    std::string path;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_generation;
        m_haveBase = false;
        m_lastRoot = JSON();
        m_lastHash = 0;
        m_nextSeq = 1;
        m_sizeWarned = false;
        m_failed = false;
        m_isDirty.store(false, std::memory_order_release);
        m_forceCapture.store(false, std::memory_order_release);
        path = m_config.journalPath;
    }
    if (path.empty())
        return;
    std::error_code ec;
    std::filesystem::remove(path, ec);
    ec.clear();
    std::filesystem::remove(path + ".recovery", ec);
}

bool JournalManager::captureAndAppend() {
    SerializerFunc serializer;
    std::string path;
    uint64_t generation = 0;
    size_t maxProjectBytes = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        serializer = m_config.serializer;
        path = m_config.journalPath;
        generation = m_generation;
        maxProjectBytes = m_config.maxProjectBytes;
    }
    if (!serializer || path.empty())
        return false;

    std::string data;
    if (!serializer(data) || data.empty())
        return false;

    if (data.size() > maxProjectBytes) {
        bool warn = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_sizeWarned) {
                m_sizeWarned = true;
                warn = true;
            }
        }
        if (warn) {
            Log::warning("[Journal] snapshot is " + std::to_string(data.size()) +
                         " bytes; journaling paused for this document (autosave remains the guarantee)");
        }
        return true;
    }

    JSON root;
    try {
        root = JSON::parse(data);
    } catch (...) {
        return false;
    }
    if (!root.isObject())
        return false;

    const uint64_t rootHash = JournalCodec::canonicalHash(root);
    JournalCodec::Frame frame;
    frame.wallMs = systemNowMs();
    bool wrote = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (generation != m_generation)
            return true;
        if (m_failed)
            return false;
        if (m_haveBase && rootHash == m_lastHash) {
            return true; // dirty flag without a state change: nothing to journal
        }
        if (!m_haveBase) {
            frame.kind = JournalCodec::kFullFrame;
            frame.baseHash = rootHash;
            frame.payload = data;
        } else {
            const JSON patch = JournalCodec::diffTrees(m_lastRoot, root);
            const std::string patchText = patch.toString(0);
            if (JournalCodec::patchTouchesPluginState(patch) || patchText.size() * 2 >= data.size()) {
                frame.kind = JournalCodec::kFullFrame;
                frame.baseHash = rootHash;
                frame.payload = data;
            } else {
                frame.kind = JournalCodec::kDiffFrame;
                frame.baseHash = m_lastHash;
                frame.payload = patchText;
            }
        }
        frame.seq = m_nextSeq;
        // A session's first frame is a whole song and starts the file again. One left by an earlier session (a quit with
        // Don't Save keeps it) counts from 1 too, so replay stopped where the two met and gave back the earlier one (AUD-10).
        if (!(m_haveBase ? JournalCodec::appendFrame(path, frame) : JournalCodec::writeFrameFile(path, frame))) {
            m_failed = true;
            Log::warning("[Journal] could not append to " + path + "; journaling stopped for this document");
            return false;
        }
        ++m_nextSeq;
        m_lastRoot = root;
        m_lastHash = rootHash;
        m_haveBase = true;
        m_lastFrameTime = std::chrono::steady_clock::now();
        wrote = true;

        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (!ec && size > m_config.maxJournalBytes) {
            JournalCodec::Frame full;
            full.kind = JournalCodec::kFullFrame;
            full.seq = frame.seq;
            full.baseHash = rootHash;
            full.wallMs = frame.wallMs;
            full.payload = data;
            if (!JournalCodec::writeFrameFile(path, full))
                Log::warning("[Journal] compaction rewrite failed for " + path);
        }
    }
    if (wrote) {
        CommittedCallback cb;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            cb = m_config.onCommitted;
        }
        if (cb) {
            try {
                cb(path);
            } catch (...) {}
        }
    }
    return wrote;
}

void JournalManager::threadFunc() {
    while (!m_shouldStop.load(std::memory_order_acquire)) {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait_for(lock, std::chrono::milliseconds(100), [this] {
            return m_shouldStop.load(std::memory_order_acquire) ||
                   (m_enabled.load(std::memory_order_acquire) && !m_failed &&
                    (m_forceCapture.load(std::memory_order_acquire) || m_isDirty.load(std::memory_order_acquire)));
        });
        if (m_shouldStop.load(std::memory_order_acquire))
            break;
        if (!m_enabled.load(std::memory_order_acquire) || m_failed)
            continue;
        const bool force = m_forceCapture.load(std::memory_order_acquire);
        if (!force) {
            if (!m_isDirty.load(std::memory_order_acquire))
                continue;
            const auto now = std::chrono::steady_clock::now();
            const int64_t sinceDirty = steadyNowMs() - m_lastDirtyMs.load(std::memory_order_acquire);
            const auto sinceFrame =
                std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastFrameTime).count();
            if (sinceDirty < m_config.debounce.count() || sinceFrame < m_config.tickInterval.count())
                continue;
        }
        m_isDirty.exchange(false, std::memory_order_acq_rel);
        m_forceCapture.store(false, std::memory_order_release);
        lock.unlock();

        if (!captureAndAppend()) {
            std::lock_guard<std::mutex> guard(m_mutex);
            if (!m_failed) {
                m_lastDirtyMs.store(steadyNowMs(), std::memory_order_release);
                m_isDirty.store(true, std::memory_order_release);
            }
        }
    }
}

} // namespace Aestra::Audio
