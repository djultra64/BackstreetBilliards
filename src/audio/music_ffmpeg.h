#pragma once

#include "music_decoder.h"

#include <array>
#include <atomic>
#include <cstdint>

struct SDL_Process;

namespace backstreet::audio::detail {

enum class MusicFormat : unsigned {
    Unsupported,
    Native,
    Ogg,
    M4a,
    Aac,
    Opus,
    Wma,
    Aiff
};

MusicFormat musicFormat(const std::filesystem::path& path);

struct FfmpegConfig {
    std::filesystem::path executable;
    unsigned formats = 0;

    bool supports(MusicFormat format) const noexcept;
};

FfmpegConfig probeFfmpeg(const std::filesystem::path& executable,
                        const std::atomic<std::uint64_t>& generation, std::uint64_t expected);

class FfmpegDecoder {
public:
    ~FfmpegDecoder();
    bool open(const FfmpegConfig& config, MusicFormat format, const std::filesystem::path& path);
    Decoder::ReadResult read(float* pcm, std::size_t maxFrames);
    void close();
    explicit operator bool() const noexcept { return process_ != nullptr; }

private:
    SDL_Process* process_ = nullptr;
    std::array<unsigned char, Decoder::channels * sizeof(float)> partial_{};
    std::size_t partialBytes_ = 0;
};

} // namespace backstreet::audio::detail
