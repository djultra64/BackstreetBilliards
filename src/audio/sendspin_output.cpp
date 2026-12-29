// Backstreet Billiards PC port by djultra64.
#include "sendspin_output.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

namespace backstreet::audio::detail {

SendspinOutput::SendspinOutput(Now now, Played played) : now_(now), played_(std::move(played)) {}

SendspinOutput::~SendspinOutput() { close(); }

bool SendspinOutput::open(std::uint32_t rate, std::uint8_t channels) {
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    {
        std::lock_guard lock(mutex_);
        rate_ = rate;
        channels_ = channels;
        ring_.assign(rate * channels * sizeof(std::int16_t) / 5, 0); // 200 ms
        head_ = used_ = 0;
        measured_ = 0;
        steadyPulls_ = 0;
        leftPower_ = rightPower_ = 0;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE, channels, static_cast<int>(rate)};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull, this);
    if (!stream_) return false;
    SDL_AudioSpec output{};
    int frames = 0;
    std::int64_t period = 20000;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &output, &frames)
        && frames > 0 && output.freq > 0) {
        period = std::int64_t{1000000} * frames / output.freq;
    }
    float gain;
    {
        std::lock_guard lock(mutex_);
        periodUs_ = period;
        gain = gain_;
    }
    SDL_SetAudioStreamGain(stream_, gain);
    return SDL_ResumeAudioStreamDevice(stream_);
}

std::size_t SendspinOutput::write(std::span<const std::uint8_t> pcm, std::uint32_t rate,
                                  std::uint8_t channels, std::uint32_t timeoutMs) {
    if (!rate || rate > 192000 || !channels || channels > 2) return 0;
    {
        std::lock_guard device(device_);
        bool reopen;
        {
            std::lock_guard lock(mutex_);
            if (closed_) return 0;
            reopen = !stream_ || rate != rate_ || channels != channels_;
        }
        if (reopen) {
            const bool opened = open(rate, channels);
            failed_.store(!opened);
            if (!opened) return 0;
        }
    }
    const std::size_t frame = channels * sizeof(std::int16_t);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::size_t taken = 0;
    std::unique_lock lock(mutex_);
    while (taken < pcm.size()) {
        std::size_t n = std::min(ring_.size() - used_, pcm.size() - taken);
        n -= n % frame;
        if (!n) {
            if (!room_.wait_until(lock, deadline, [&] {
                    return closed_ || ring_.size() - used_ >= frame;
                }) || closed_)
                break;
            continue;
        }
        const std::size_t tail = (head_ + used_) % ring_.size();
        const std::size_t first = std::min(n, ring_.size() - tail);
        std::memcpy(ring_.data() + tail, pcm.data() + taken, first);
        std::memcpy(ring_.data(), pcm.data() + taken + first, n - first);
        used_ += n;
        taken += n;
    }
    return taken;
}

void SDLCALL SendspinOutput::pull(void* self, SDL_AudioStream* stream, int wanted, int) {
    auto& out = *static_cast<SendspinOutput*>(self);
    std::uint32_t frames = 0;
    std::int64_t finish = 0;
    {
        std::lock_guard lock(out.mutex_);
        const std::size_t frame = out.channels_ * sizeof(std::int16_t);
        std::size_t n = std::min(out.used_, static_cast<std::size_t>(std::max(wanted, 0)));
        n -= n % frame;
        if (!n) {
            out.steadyPulls_ = 0;
            return;
        }
        out.scratch_.resize(n);
        const std::size_t first = std::min(n, out.ring_.size() - out.head_);
        std::memcpy(out.scratch_.data(), out.ring_.data() + out.head_, first);
        std::memcpy(out.scratch_.data() + first, out.ring_.data(), n - first);
        out.head_ = (out.head_ + n) % out.ring_.size();
        out.used_ -= n;
        SDL_PutAudioStreamData(stream, out.scratch_.data(), static_cast<int>(n));
        frames = static_cast<std::uint32_t>(n / frame);
        // The device plays what it already holds, then this.
        const std::int64_t duration = std::int64_t{1000000} * frames / out.rate_;
        const std::int64_t start = out.schedule(out.now_() + out.periodUs_, duration);
        finish = start + duration;
        if (static_cast<int>(n) < wanted) out.steadyPulls_ = 0; // silence follows
        out.measure(out.scratch_.data(), frames, start);
        if (out.gain_ > 0) out.audibleUntil_.store(finish + out.periodUs_);
    }
    out.room_.notify_one();
    out.played_(frames, finish);
}

// Sound servers ask in bursts, so a request says little about when its audio is heard. The audio
// itself is continuous: count its frames and only lean on the average of the arrivals.
std::int64_t SendspinOutput::schedule(std::int64_t arrival, std::int64_t duration) {
    constexpr std::int64_t lost = 100000;
    constexpr int memory = 256;
    const std::int64_t error = arrival - playedUntil_;
    if (!steadyPulls_ || error > lost || error < -lost) {
        steadyPulls_ = 1;
        playedUntil_ = arrival;
    } else {
        steadyPulls_ = std::min(steadyPulls_ + 1, memory);
        playedUntil_ += error / steadyPulls_;
    }
    const std::int64_t start = playedUntil_;
    playedUntil_ += duration;
    return start;
}

void SendspinOutput::measure(const std::uint8_t* data, std::size_t frames, std::int64_t heard) {
    for (std::size_t i = 0; i < frames; ++i) {
        std::int16_t sample[2]{};
        std::memcpy(sample, data + i * channels_ * sizeof(std::int16_t),
                    channels_ * sizeof(std::int16_t));
        const double left = sample[0] / 32768.0;
        const double right = sample[channels_ - 1] / 32768.0;
        leftPower_ += left * left;
        rightPower_ += right * right;
        if (++measured_ == framesPerBlock) {
            blocks_[blockCount_++ % blocks_.size()] = {
                heard + static_cast<std::int64_t>(i) * 1000000 / rate_,
                static_cast<float>(leftPower_ / measured_),
                static_cast<float>(rightPower_ / measured_)};
            leftPower_ = rightPower_ = 0;
            measured_ = 0;
        }
    }
}

void SendspinOutput::levels(float& left, float& right) const {
    const auto now = now_();
    std::lock_guard lock(mutex_);
    double l = 0, r = 0;
    int count = 0;
    // The newest blocks already heard, about 43 ms of them.
    for (std::size_t i = 0; i < std::min(blockCount_, blocks_.size()) && count < 4; ++i) {
        const auto& block = blocks_[(blockCount_ - 1 - i) % blocks_.size()];
        if (block.heard > now) continue;
        if (now - block.heard > 150000) break;
        l += block.left;
        r += block.right;
        ++count;
    }
    left = count ? static_cast<float>(std::min(std::sqrt(l / count), 1.0)) : 0.0f;
    right = count ? static_cast<float>(std::min(std::sqrt(r / count), 1.0)) : 0.0f;
}

bool SendspinOutput::audible() const noexcept { return now_() < audibleUntil_.load(); }

void SendspinOutput::clear() {
    {
        std::lock_guard lock(mutex_);
        head_ = used_ = 0;
        steadyPulls_ = 0;
        blockCount_ = 0;
    }
    audibleUntil_.store(0);
    room_.notify_one();
}

void SendspinOutput::setGain(float gain) {
    std::lock_guard device(device_);
    {
        std::lock_guard lock(mutex_);
        gain_ = gain;
    }
    if (gain <= 0) audibleUntil_.store(0);
    if (stream_) SDL_SetAudioStreamGain(stream_, gain);
}

void SendspinOutput::close() {
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
    }
    room_.notify_all();
    std::lock_guard device(device_);
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    audibleUntil_.store(0);
}

} // namespace backstreet::audio::detail
