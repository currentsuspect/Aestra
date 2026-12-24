// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "PreviewWindow.h"
#include "NUIComponent.h"
#include "NUIIcon.h"
#include "FileBrowser.h" // For FileItem definition
#include <vector>
#include <string>
#include <functional>
#include <mutex>
#include <atomic>
#include <thread>

namespace AestraUI {

class FilePreviewPanel : public NUIComponent {
public:
    FilePreviewPanel();
    ~FilePreviewPanel() override = default;

    void onRender(NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;

    // Data input
    void setFile(const FileItem* file);
    void clear();

    // Playback state
    void setPlaying(bool playing);
    void setLoading(bool loading);

    // Events
    void setOnPlay(std::function<void(const FileItem&)> callback) { onPlay_ = callback; }
    void setOnStop(std::function<void()> callback) { onStop_ = callback; }
    void setOnSeek(std::function<void(double)> callback) { onSeek_ = callback; }
    /// FD-47 dock actions: the Add button and the Auto-play switch. The Add button's label is asked for each time it
    /// is drawn, because where a sound goes follows the mode the user is in (Arsenal row, or the Timeline).
    void setAddAction(std::function<std::string()> label, std::function<void(const FileItem&)> callback) {
        addLabel_ = std::move(label);
        onAdd_ = std::move(callback);
    }
    void setOnAutoPlayChanged(std::function<void(bool)> callback) { onAutoPlayChanged_ = std::move(callback); }
    void setAutoPlay(bool on) { autoPlay_ = on; setDirty(true); }
    bool isAutoPlay() const { return autoPlay_; }
    /// Follow tempo: @p readout gives "92 -> 120 BPM" for a loop, or nothing for a sound that is not one (which
    /// then has no button). Asked on each draw, since the song's tempo can change under an open preview.
    void setFollowTempo(bool on, std::function<std::string(const FileItem&)> readout, std::function<void(bool)> changed) {
        followTempo_ = on;
        tempoReadout_ = std::move(readout);
        onFollowTempoChanged_ = std::move(changed);
    }
    bool followsTempo() const { return followTempo_; }
    void setPlayheadPosition(double seconds);
    void setDuration(double seconds);
    bool hasFileSelection() const { return hasCurrentFile_ && !currentFile_.isDirectory; }

    void onPreviewEnded();

private:
    void generateWaveform(const std::string& path, size_t fileSize);
    void waveformWorker(const std::string& path, uint64_t generation);

    FileItem currentFile_;
    bool hasCurrentFile_ = false;
    std::vector<float> waveformData_;
    mutable std::mutex waveformMutex_;
    
    bool isPlaying_ = false;
    bool isLoading_ = false;
    bool isWaveformLoading_ = false;
    float loadingAnimationTime_ = 0.0f;
    double playheadPosition_ = 0.0;
    double duration_ = 0.0;
    double windowStart_ = 0.0; ///< the seconds the picture shows (PreviewWindow.h)
    double windowSpan_ = 0.0;
    
    // Async control
    std::atomic<uint64_t> currentGeneration_{0};
    std::string pendingWaveformPath_;
    size_t pendingWaveformFileSize_ = 0;
    double pendingWaveformDelay_ = 0.0;
    bool waveformQueued_ = false;
    std::atomic<bool> waveformJustCompleted_{false};
    
    // Layout
    bool isSeekDragging_ = false;
    NUIRect playButtonBounds_;
    NUIRect scrubberBounds_;
    NUIRect autoPlayBounds_;
    NUIRect addBounds_;
    bool autoPlay_ = true;
    NUIRect followBounds_;
    bool followTempo_ = true;
    std::function<std::string(const FileItem&)> tempoReadout_;
    std::function<void(bool)> onFollowTempoChanged_;
    std::function<std::string()> addLabel_;
    std::function<void(const FileItem&)> onAdd_;
    std::function<void(bool)> onAutoPlayChanged_;

    // Callbacks
    std::function<void(const FileItem&)> onPlay_;
    std::function<void()> onStop_;
    std::function<void(double)> onSeek_;

    // Icons
    std::shared_ptr<NUIIcon> folderIcon_;
    std::shared_ptr<NUIIcon> fileIcon_;
    std::shared_ptr<NUIIcon> audioFileIcon_;
    std::shared_ptr<NUIIcon> playIcon_;
    std::shared_ptr<NUIIcon> stopIcon_;

    // File metadata (from browser detection)
    int m_currentFileBpm = 0;
    std::string m_currentFileKey;
    std::string m_currentFilePath;
};

} // namespace AestraUI
