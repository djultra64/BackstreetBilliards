#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>

struct ma_decoder;

namespace backstreet::audio::detail {

// Owned by the playback worker. Output is interleaved native-endian stereo float PCM.
class Decoder {
public:
    static constexpr int sampleRate = 48000;
    static constexpr int channels = 2;

    struct ReadResult {
        std::size_t frames;
        bool end;
        const char* error;
    };

    const char* open(const std::filesystem::path& path);
    ReadResult read(float* pcm, std::size_t maxFrames);
    void close();

private:
    struct Deleter {
        void operator()(ma_decoder*) const;
    };
    std::unique_ptr<ma_decoder, Deleter> decoder_;
};

} // namespace backstreet::audio::detail
