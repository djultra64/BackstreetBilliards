// Backstreet Billiards PC port by djultra64.
#pragma once

#include <SDL3/SDL_audio.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <span>
#include <vector>

namespace backstreet::audio::detail {

// The SDL stream of the network player. The decoder thread writes into a short queue and the device
// pulls from it, so what reaches the speakers can be reported for synchronisation.
class SendspinOutput {
public:
    // Frames just handed to the device and the time they will have been heard.
    using Played = std::function<void(std::uint32_t frames, std::int64_t finishUs)>;
    // Time source, in microseconds, shared with the server clock.
    using Now = std::int64_t (*)();

    SendspinOutput(Now now, Played played);
    ~SendspinOutput();

    // Takes 16-bit PCM, blocking up to `timeoutMs` for room. Returns the bytes taken.
    std::size_t write(std::span<const std::uint8_t> pcm, std::uint32_t rate, std::uint8_t channels,
                      std::uint32_t timeoutMs);
    void clear();
    void setGain(float gain);
    void close(); // for good: later writes are refused
    bool failed() const noexcept { return failed_.load(); }
    bool audible() const noexcept;
    // RMS of the track, before the volume, of what is being heard now.
    void levels(float& left, float& right) const;

private:
    struct Block {
        std::int64_t heard;
        float left, right; // mean square
    };
    static constexpr int framesPerBlock = 512;

    static void SDLCALL pull(void* self, SDL_AudioStream* stream, int wanted, int total);
    bool open(std::uint32_t rate, std::uint8_t channels);
    std::int64_t schedule(std::int64_t arrival, std::int64_t duration);
    void measure(const std::uint8_t* data, std::size_t frames, std::int64_t heard);

    const Now now_;
    const Played played_;
    std::mutex device_; // guards stream_; taken before mutex_
    SDL_AudioStream* stream_ = nullptr;
    mutable std::mutex mutex_;
    std::condition_variable room_;
    std::vector<std::uint8_t> ring_;
    std::size_t head_ = 0, used_ = 0;
    std::vector<std::uint8_t> scratch_;
    std::uint32_t rate_ = 0;
    std::uint8_t channels_ = 0;
    std::int64_t periodUs_ = 20000;
    std::int64_t playedUntil_ = 0;
    int steadyPulls_ = 0; // 0: the next pull starts the clock again
    float gain_ = 1;
    std::array<Block, 64> blocks_{};
    std::size_t blockCount_ = 0;
    double leftPower_ = 0, rightPower_ = 0;
    int measured_ = 0;
    bool closed_ = false;
    std::atomic<std::int64_t> audibleUntil_{0};
    std::atomic<bool> failed_{false};
};

} // namespace backstreet::audio::detail
