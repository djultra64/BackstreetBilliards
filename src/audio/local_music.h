#pragma once

#include "music_browser.h"
#include "music_playback.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace backstreet::audio {

class LocalMusic final {
public:
    // Create on the UI thread after SDL audio initialization. An empty path starts in Music.
    explicit LocalMusic(std::filesystem::path initialDirectory = {});
    // Join the workers and close the music stream before the host shuts down SDL audio.
    ~LocalMusic();

    LocalMusic(const LocalMusic&) = delete;
    LocalMusic& operator=(const LocalMusic&) = delete;

    // Optional trusted local FFmpeg executable. Pass an absolute path, or {} to disable.
    // Detection runs on the browser worker. Call on the UI thread.
    void setFfmpegExecutable(std::filesystem::path executable);

    // Use the model on the UI thread. update() accepts worker results and starts the initial browse.
    void update();

    using Status = detail::Playback::Status;
    Status status() const;

    // The current completed view. An empty directory represents Locations.
    // Row and playlist references are for use until the next model change.
    const std::filesystem::path& directory() const;
    const std::vector<detail::MusicBrowser::Entry>& entries() const;
    const detail::Playlist& playlist() const;
    int volume() const;
    void setVolume(int value);
    bool busy() const;
    bool scanning() const;
    // Advances on a completed view read or a change to the displayed rows.
    std::uint64_t revision() const;
    const std::string& message() const;
    void dismissMessage();
    bool queued(const std::filesystem::path& path) const;

    void open(const std::filesystem::path& path);
    void refresh();
    void cancelScan();
    void addFolder(const std::filesystem::path& folder);
    void add(const std::filesystem::path& path, bool playNow);
    void play(std::size_t index);
    void toggle();
    void pause(); // does nothing unless a track is playing
    void skip(int direction);
    void clear();
    void stop();

    // Safe to poll on the game audio thread while this object is alive. True while
    // the unpaused, non-muted SDL stream is delivering decoded audio to the device.
    bool isPlaying() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace backstreet::audio
