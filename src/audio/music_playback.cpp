#include "music_playback.h"
#include "music_decoder.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>

#include <array>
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
    return status_;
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

    const auto releaseTrack = [&] {
        stream.reset();
        audibleUntil_.store(0, std::memory_order_relaxed);
        decoder.close();
        ffmpeg.close();
        started = receivedAudio = paused = ended = false;
        previousQueue = 0;
        outputUntil = {};
    };
    const auto fail = [&](MusicText text, std::string detail = {}) {
        releaseTrack();
        publish({Phase::Error, track, {text, std::move(detail)}});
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
            fail({"The selected music file is unavailable.", "El archivo seleccionado no está disponible."});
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
                    fail({"Could not open this file with FFmpeg.", "No se pudo abrir el archivo con FFmpeg."});
                    return;
                }
                decoderDeadline = Clock::now() + std::chrono::seconds(10);
            } else {
                fail({"Could not open this audio format.", "No se pudo abrir este formato de audio."},
                     nativeError ? nativeError : "");
                return;
            }
        }
        const SDL_AudioSpec spec{SDL_AUDIO_F32, Decoder::channels, Decoder::sampleRate};
        stream.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                               nullptr, nullptr));
        if (!stream) {
            fail({"Could not open the music device.", "No se pudo abrir el dispositivo de música."}, SDL_GetError());
            return;
        }
        if (!SDL_SetAudioStreamGain(stream.get(), volume)) {
            fail({"Could not set music volume.", "No se pudo ajustar el volumen de la música."}, SDL_GetError());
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
                        fail({"Could not pause music.", "No se pudo pausar la música."}, SDL_GetError());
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
                fail({"Could not set music volume.", "No se pudo ajustar el volumen de la música."}, SDL_GetError());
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
            fail({"The music device is unavailable.", "El dispositivo de música no está disponible."});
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
                    fail({"FFmpeg could not decode the file.", "FFmpeg no pudo decodificar el archivo."});
                } else {
                    fail({"Could not decode the file.", "No se pudo decodificar el archivo."}, decoded.error);
                }
                break;
            }
            if (ffmpeg && decoded.frames == 0 && !decoded.end) {
                if (Clock::now() >= decoderDeadline) {
                    fail({"FFmpeg stopped sending audio.", "FFmpeg dejó de enviar audio."});
                }
                break;
            }
            decoderDeadline = Clock::now() + std::chrono::seconds(10);
            const int bytes = static_cast<int>(decoded.frames) * bytesPerFrame;
            if (bytes > 0 && !SDL_PutAudioStreamData(stream.get(), pcm.data(), bytes)) {
                fail({"Could not queue music audio.", "No se pudo enviar la música al dispositivo."}, SDL_GetError());
                break;
            }
            if (decoded.end) {
                if (!SDL_FlushAudioStream(stream.get())) {
                    fail({"Could not finish playback.", "No se pudo finalizar la reproducción."}, SDL_GetError());
                    break;
                }
                ended = true;
                decoder.close();
                ffmpeg.close();
            }
            queued += bytes;
        }
        if (!stream) {
            continue;
        }
        if (queued < 0) {
            fail({"Could not read the music queue.", "No se pudo consultar la cola de audio."}, SDL_GetError());
            continue;
        }
        const int beforeDrain = queued;
        queued = SDL_GetAudioStreamQueued(stream.get());
        if (queued < 0) {
            fail({"Could not read the music queue.", "No se pudo consultar la cola de audio."}, SDL_GetError());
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
                fail({"Could not start music.", "No se pudo iniciar la música."}, SDL_GetError());
                continue;
            }
            started = true;
            receivedAudio = true;
            publish({Phase::Playing, track, {}});
        }
        if (ended && !receivedAudio) {
            fail({"The file contains no playable audio.", "El archivo no contiene audio reproducible."});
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
