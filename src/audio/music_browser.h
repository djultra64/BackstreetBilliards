#pragma once

#include "music_ffmpeg.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace backstreet::audio::detail {

std::string pathText(const std::filesystem::path& path);
std::string displayPath(const std::filesystem::path& path);

class MusicBrowser {
public:
    enum class Action { Open, Locations, AddFolder };

    struct Entry {
        std::filesystem::path path;
        bool folder;
        std::string label;
    };

    struct Result {
        Action action;
        std::filesystem::path directory;
        std::vector<Entry> entries;
        std::vector<std::filesystem::path> tracks;
        std::string message;
        unsigned formats;
    };

    MusicBrowser();
    ~MusicBrowser();

    void request(Action action, std::filesystem::path path = {});
    void cancel();
    std::optional<Result> poll();
    void setFfmpegExecutable(std::filesystem::path executable);
    FfmpegConfig ffmpeg() const;

private:
    struct Job {
        Action action;
        std::filesystem::path path;
        std::uint64_t generation;
    };

    void run();
    Result scan(const Job& job, const FfmpegConfig& ffmpeg) const;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Job> job_;
    std::optional<Result> ready_;
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<std::uint64_t> ffmpegGeneration_{0};
    std::optional<std::filesystem::path> ffmpegRequest_;
    FfmpegConfig ffmpeg_;
    bool shuttingDown_ = false;
    std::thread worker_;
};

} // namespace backstreet::audio::detail
