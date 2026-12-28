#pragma once

#include "music_ffmpeg.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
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
        std::string error;
        double elapsed = 0; // seconds already heard, frozen while paused
        // Linear RMS of the track itself at that moment, 0..1, before the volume is applied.
        // Zero unless audio is playing.
        float leftLevel = 0;
        float rightLevel = 0;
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

    // What status() needs to know where the listener is. Guarded by mutex_.
    struct Meter {
        static constexpr int framesPerBlock = 512;
        static constexpr int capacity = 64; // about 0.7 s, more than can be queued
        static constexpr int window = 4;    // blocks per reading, about 43 ms
        struct Power {
            float left, right; // mean square
        };

        std::array<Power, capacity> blocks{};
        std::int64_t blockCount = 0; // measured since the track began
        bool running = false;
        Clock::time_point since; // when `base` was heard
        double base = 0;         // seconds, like the next two
        double end = 0;          // all that has been queued
        double held = 0;         // never report less than this

        double position(Clock::time_point now) const;
    };

    void run();
    std::optional<std::filesystem::path> pathAt(std::size_t track) const;
    void publish(Status status);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::shared_ptr<const Playlist> playlist_;
    Status status_;
    Meter meter_;
    std::optional<Command> command_;
    FfmpegConfig ffmpeg_;
    float volume_;
    bool shuttingDown_ = false;
    std::atomic<Clock::rep> audibleUntil_{0};
    std::thread worker_;
};

} // namespace backstreet::audio::detail
