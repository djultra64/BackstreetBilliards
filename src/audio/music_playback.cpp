#include "music_playback.h"
#include "music_decoder.h"

#include <SDL3/SDL_audio.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <system_error>
#include <utility>

namespace backstreet::audio::detail {
namespace {

constexpr int framesPerChunk = 2048;
constexpr int bytesPerFrame = Decoder::channels * sizeof(float);
constexpr int bytesPerSecond = Decoder::sampleRate * bytesPerFrame;
constexpr int targetQueueBytes = bytesPerSecond * 150 / 1000;
constexpr auto feedInterval = std::chrono::milliseconds(10);

using Stream = std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)>;

} // namespace

Playback::Playback(float volume)
    : volume_(volume), worker_(&Playback::run, this)
{
}

Playback::~Playback()
{
    {
        std::lock_guard lock(mutex_);
        shuttingDown_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

void Playback::setPlaylist(std::shared_ptr<const Playlist> playlist, bool stop)
{
    {
        std::lock_guard lock(mutex_);
        playlist_ = std::move(playlist);
        if (stop) {
            command_ = Command{Action::Clear, 0};
        }
    }
    wake_.notify_one();
}

void Playback::setVolume(float volume)
{
    {
        std::lock_guard lock(mutex_);
        volume_ = volume;
    }
    wake_.notify_one();
}

void Playback::setFfmpeg(FfmpegConfig config)
{
    std::lock_guard lock(mutex_);
    ffmpeg_ = std::move(config);
}

void Playback::request(Action action, std::size_t track)
{
    {
        std::lock_guard lock(mutex_);
        command_ = Command{action, track};
    }
    wake_.notify_one();
}

Playback::Status Playback::status() const
{
    std::lock_guard lock(mutex_);
    Status result = status_;
    result.elapsed = meter_.position(Clock::now());
    // At the end of what is queued there is nothing left to hear until more arrives.
    if (meter_.running && result.elapsed < meter_.end) {
        const auto last =
            static_cast<std::int64_t>(result.elapsed * Decoder::sampleRate) / Meter::framesPerBlock;
        double left = 0;
        double right = 0;
        for (auto block = std::max<std::int64_t>(last - Meter::window + 1, 0); block <= last;
             ++block) {
            // Skip what is not measured yet or was already overwritten.
            if (block < meter_.blockCount && block >= meter_.blockCount - Meter::capacity) {
                const auto slot = static_cast<std::size_t>(block % Meter::capacity);
                const auto& power = meter_.blocks[slot];
                left += power.left;
                right += power.right;
            }
        }
        result.leftLevel = static_cast<float>(std::min(std::sqrt(left / Meter::window), 1.0));
        result.rightLevel = static_cast<float>(std::min(std::sqrt(right / Meter::window), 1.0));
    }
    return result;
}

double Playback::Meter::position(Clock::time_point now) const
{
    if (!running) {
        return held;
    }
    const double heard = base + std::chrono::duration<double>(now - since).count();
    return std::max(held, std::min(heard, end));
}

bool Playback::isPlaying() const noexcept
{
    const auto until = audibleUntil_.load(std::memory_order_relaxed);
    return until != 0 && Clock::now().time_since_epoch().count() < until;
}

std::optional<std::filesystem::path> Playback::pathAt(std::size_t track) const
{
    std::lock_guard lock(mutex_);
    if (playlist_ && track < playlist_->size()) {
        return (*playlist_)[track];
    }
    return std::nullopt;
}

void Playback::publish(Status status)
{
    std::lock_guard lock(mutex_);
    if (status.phase == Phase::Paused) {
        meter_.held = meter_.position(Clock::now());
        meter_.running = false;
    } else if (status.phase != Phase::Playing) {
        meter_ = Meter{};
    }
    status_ = std::move(status);
}

void Playback::run()
{
    Decoder decoder;
    FfmpegDecoder ffmpeg;
    Stream stream(nullptr, SDL_DestroyAudioStream);
    std::array<float, framesPerChunk * Decoder::channels> pcm;
    std::optional<std::size_t> track;
    bool started = false;
    bool receivedAudio = false;
    bool paused = false;
    bool ended = false;
    int previousQueue = 0;
    float gain = 0.0f;
    Clock::time_point outputUntil;
    Clock::time_point decoderDeadline;
    Clock::duration devicePeriod{};
    std::int64_t decodedFrames = 0;
    double leftPower = 0; // sums of the block being measured
    double rightPower = 0;
    int measuredFrames = 0;

    const auto finishBlock = [&] {
        if (measuredFrames == 0) {
            return;
        }
        const double left = leftPower / measuredFrames;
        const double right = rightPower / measuredFrames;
        leftPower = rightPower = 0;
        measuredFrames = 0;
        std::lock_guard lock(mutex_);
        meter_.blocks[static_cast<std::size_t>(meter_.blockCount % Meter::capacity)] = {
            std::isfinite(left) ? static_cast<float>(left) : 0.0f,
            std::isfinite(right) ? static_cast<float>(right) : 0.0f};
        ++meter_.blockCount;
    };
    const auto measure = [&](std::size_t frames) {
        for (std::size_t i = 0; i < frames; ++i) {
            const double left = pcm[i * Decoder::channels];
            const double right = pcm[i * Decoder::channels + 1];
            leftPower += left * left;
            rightPower += right * right;
            if (++measuredFrames == Meter::framesPerBlock) {
                finishBlock();
            }
        }
        decodedFrames += static_cast<std::int64_t>(frames);
    };
    const auto releaseTrack = [&] {
        stream.reset();
        audibleUntil_.store(0, std::memory_order_relaxed);
        decoder.close();
        ffmpeg.close();
        started = receivedAudio = paused = ended = false;
        previousQueue = 0;
        outputUntil = {};
        decodedFrames = 0;
        leftPower = rightPower = 0;
        measuredFrames = 0;
    };
    const auto fail = [&](std::string error, const char* decoderError = nullptr) {
        if (decoderError && *decoderError) {
            error += ' ';
            error += decoderError;
        }
        releaseTrack();
        publish({Phase::Error, track, std::move(error)});
    };
    const auto start = [&](std::size_t index, float volume) {
        releaseTrack();
        track = index;
        const auto path = pathAt(index);
        if (!path) {
            track.reset();
            publish({});
            return;
        }
        publish({Phase::Opening, track, {}});
        std::error_code fileError;
        if (!std::filesystem::is_regular_file(*path, fileError)) {
            fail("The selected music file is unavailable.");
            return;
        }
        const auto format = musicFormat(*path);
        const bool native = format == MusicFormat::Native || format == MusicFormat::Ogg;
        const char* nativeError = native ? decoder.open(*path) : nullptr;
        if (!native || nativeError) {
            FfmpegConfig config;
            {
                std::lock_guard lock(mutex_);
                config = ffmpeg_;
            }
            if (config.supports(format)) {
                if (!ffmpeg.open(config, format, *path)) {
                    fail("Could not open this file with FFmpeg.");
                    return;
                }
                decoderDeadline = Clock::now() + std::chrono::seconds(10);
            } else {
                fail("Could not open this audio format.", nativeError);
                return;
            }
        }
        const SDL_AudioSpec spec{SDL_AUDIO_F32, Decoder::channels, Decoder::sampleRate};
        stream.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                               nullptr, nullptr));
        if (!stream) {
            fail("Could not open the music device.");
            return;
        }
        if (!SDL_SetAudioStreamGain(stream.get(), volume)) {
            fail("Could not set music volume.");
            return;
        }
        gain = volume;

        // The stream queue excludes the buffer already handed off to the device.
        SDL_AudioSpec outputSpec{};
        int outputFrames = 0;
        devicePeriod = std::chrono::milliseconds(20);
        if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream.get()), &outputSpec,
                                     &outputFrames)
            && outputFrames > 0 && outputSpec.freq > 0) {
            devicePeriod = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(static_cast<double>(outputFrames) / outputSpec.freq));
        }
    };

    for (;;) {
        std::optional<Command> command;
        float volume;
        {
            std::unique_lock lock(mutex_);
            const auto changed = [&] {
                return shuttingDown_ || command_.has_value() || (stream && volume_ != gain);
            };
            if (stream && !paused) {
                wake_.wait_for(lock, feedInterval, changed);
            } else {
                wake_.wait(lock, changed);
            }
            if (shuttingDown_) {
                break;
            }
            command = std::exchange(command_, std::nullopt);
            volume = volume_;
        }

        if (command) {
            switch (command->action) {
            case Action::Play:
                start(command->track, volume);
                break;
            case Action::Pause:
                if (stream && started && !paused) {
                    if (!SDL_PauseAudioStreamDevice(stream.get())) {
                        fail("Could not pause music.");
                        break;
                    }
                    paused = true;
                    previousQueue = 0;
                    outputUntil = {};
                    audibleUntil_.store(0, std::memory_order_relaxed);
                    publish({Phase::Paused, track, {}});
                }
                break;
            case Action::Resume:
                if (stream && paused) {
                    // Refill and apply any pending gain change before restarting the device.
                    paused = started = false;
                    decoderDeadline = Clock::now() + std::chrono::seconds(10);
                }
                break;
            case Action::Clear:
                track.reset();
                [[fallthrough]];
            case Action::Stop:
                releaseTrack();
                if (track && !pathAt(*track)) {
                    track.reset();
                }
                publish({Phase::Stopped, track, {}});
                break;
            }
        }

        {
            std::lock_guard lock(mutex_);
            if (shuttingDown_ || command_) {
                continue;
            }
            volume = volume_;
        }
        if (!stream) {
            continue;
        }
        if (gain != volume) {
            if (!SDL_SetAudioStreamGain(stream.get(), volume)) {
                fail("Could not set music volume.");
                continue;
            }
            gain = volume;
            if (gain == 0.0f) {
                audibleUntil_.store(0, std::memory_order_relaxed);
            }
        }
        if (paused) {
            continue;
        }

        // Cap work per wake so transport requests can interrupt between small reads.
        if (SDL_GetAudioStreamDevice(stream.get()) == 0) {
            fail("The music device is unavailable.");
            continue;
        }
        int queued = SDL_GetAudioStreamQueued(stream.get());
        bool consumed = queued >= 0 && queued < previousQueue;
        for (int chunk = 0; chunk < 4 && queued >= 0 && queued < targetQueueBytes && !ended;
             ++chunk) {
            const auto decoded = ffmpeg ? ffmpeg.read(pcm.data(), framesPerChunk)
                                        : decoder.read(pcm.data(), framesPerChunk);
            if (decoded.error) {
                if (ffmpeg) {
                    fail("FFmpeg could not decode the file.");
                } else {
                    fail("Could not decode the file.", decoded.error);
                }
                break;
            }
            if (ffmpeg && decoded.frames == 0 && !decoded.end) {
                if (Clock::now() >= decoderDeadline) {
                    fail("FFmpeg stopped sending audio.");
                }
                break;
            }
            decoderDeadline = Clock::now() + std::chrono::seconds(10);
            const int bytes = static_cast<int>(decoded.frames) * bytesPerFrame;
            if (bytes > 0 && !SDL_PutAudioStreamData(stream.get(), pcm.data(), bytes)) {
                fail("Could not queue music audio.");
                break;
            }
            measure(decoded.frames);
            if (decoded.end) {
                if (!SDL_FlushAudioStream(stream.get())) {
                    fail("Could not finish playback.");
                    break;
                }
                ended = true;
                finishBlock();
                decoder.close();
                ffmpeg.close();
            }
            queued += bytes;
        }
        if (!stream) {
            continue;
        }
        if (queued < 0) {
            fail("Could not read the music queue.");
            continue;
        }
        const int beforeDrain = queued;
        queued = SDL_GetAudioStreamQueued(stream.get());
        if (queued < 0) {
            fail("Could not read the music queue.");
            continue;
        }
        consumed = consumed || queued < beforeDrain;
        previousQueue = queued;
        const bool starting = !started && queued > 0;
        if (starting) {
            {
                std::lock_guard lock(mutex_);
                if (shuttingDown_ || command_) {
                    continue;
                }
            }
            if (!SDL_ResumeAudioStreamDevice(stream.get())) {
                fail("Could not start music.");
                continue;
            }
            started = true;
            receivedAudio = true;
            publish({Phase::Playing, track, {}});
        }
        if (ended && !receivedAudio) {
            fail("The file contains no playable audio.");
            continue;
        }

        const auto now = Clock::now();
        if (starting || consumed) {
            // Expire when the stream stalls, including if a later read blocks this worker.
            const auto remaining = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(static_cast<double>(queued) / bytesPerSecond));
            outputUntil = now + remaining + devicePeriod;
            if (gain > 0.0f) {
                audibleUntil_.store(outputUntil.time_since_epoch().count(),
                                    std::memory_order_relaxed);
            }
            // The device has just taken a buffer, which is heard during the next period.
            const double end = static_cast<double>(decodedFrames) / Decoder::sampleRate;
            std::lock_guard lock(mutex_);
            meter_.held = meter_.position(now);
            meter_.running = true;
            meter_.since = now;
            meter_.base = end - std::chrono::duration<double>(outputUntil - now).count();
            meter_.end = end;
        }
        if (ended && queued == 0 && now >= outputUntil) {
            const auto next = *track + 1;
            if (pathAt(next)) {
                start(next, volume);
            } else {
                releaseTrack();
                track.reset();
                publish({});
            }
        }
    }

    releaseTrack();
}

} // namespace backstreet::audio::detail
