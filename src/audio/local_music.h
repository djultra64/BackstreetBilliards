#pragma once

#include <filesystem>
#include <memory>

namespace backstreet::audio {

class LocalMusic final {
public:
    // Create on the UI thread after SDL audio initialization. An empty path starts in Music.
    explicit LocalMusic(std::filesystem::path initialDirectory = {});
    // Join the workers and close the music stream before the host shuts down SDL audio.
    ~LocalMusic();

    LocalMusic(const LocalMusic&) = delete;
    LocalMusic& operator=(const LocalMusic&) = delete;

    void setLanguage(bool spanish);
    // Optional trusted local FFmpeg executable. Pass an absolute path, or {} to disable.
    // Detection runs on the browser worker. Call these setters on the UI thread.
    void setFfmpegExecutable(std::filesystem::path executable);

    // Call inside the host's active Dear ImGui window and frame. Uses the remaining height.
    // Closing or hiding the panel leaves playback running.
    void drawPanel();
    // Requests an asynchronous stop. Call on the UI thread.
    void stop();

    // Safe to poll on the game audio thread while this object is alive. True while
    // the unpaused, non-muted SDL stream is delivering decoded audio to the device.
    bool isPlaying() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace backstreet::audio
