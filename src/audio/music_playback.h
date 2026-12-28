#pragma once

#include "music_ffmpeg.h"
#include "music_text.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace backstreet::audio::detail {

using Playlist = std::vector<std::filesystem::path>;

class Playback {
public:
    enum class Action { Play, Pause, Resume, Stop, Clear };
    enum class Phase { Stopped, Opening, Playing, Paused, Error };

    struct Status {
        Phase phase = Phase::Stopped;
        std::optional<std::size_t> track;
        MusicNotice error;
    };

    explicit Playback(float volume);
    ~Playback();

    void setPlaylist(std::shared_ptr<const Playlist> playlist, bool stop = false);
    void setVolume(float volume);
    void setFfmpeg(FfmpegConfig config);
    void request(Action action, std::size_t track = 0);
    Status status() const;
    bool isPlaying() const noexcept;

private:
    using Clock = std::chrono::steady_clock;
    struct Command {
        Action action;
        std::size_t track;
    };

    void run();
    std::optional<std::filesystem::path> pathAt(std::size_t track) const;
    void publish(Status status);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::shared_ptr<const Playlist> playlist_;
    Status status_;
    std::optional<Command> command_;
    FfmpegConfig ffmpeg_;
    float volume_;
    bool shuttingDown_ = false;
    std::atomic<Clock::rep> audibleUntil_{0};
    std::thread worker_;
};

} // namespace backstreet::audio::detail
