#include "music_decoder.h"

#define MA_NO_DEVICE_IO
#define MA_NO_THREADING
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_ENCODING

// Expose stb_vorbis to miniaudio, then compile the Vorbis implementation once.
#define STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#undef STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>

namespace backstreet::audio::detail {

const char* Decoder::open(const std::filesystem::path& path)
{
    close();
    const auto config = ma_decoder_config_init(ma_format_f32, channels, sampleRate);
    auto decoder = std::make_unique<ma_decoder>();
#ifdef _WIN32
    // Uses miniaudio's wide-path VFS fallback for the bundled Vorbis decoder.
    const auto result = ma_decoder_init_file_w(path.c_str(), &config, decoder.get());
#else
    const auto result = ma_decoder_init_file(path.c_str(), &config, decoder.get());
#endif
    if (result != MA_SUCCESS) {
        return ma_result_description(result);
    }
    decoder_.reset(decoder.release());
    return nullptr;
}

Decoder::ReadResult Decoder::read(float* pcm, std::size_t maxFrames)
{
    ma_uint64 frames = 0;
    const auto result = ma_decoder_read_pcm_frames(decoder_.get(), pcm, maxFrames, &frames);
    if (result != MA_SUCCESS && result != MA_AT_END) {
        return {0, false, ma_result_description(result)};
    }
    return {static_cast<std::size_t>(frames), result == MA_AT_END || frames == 0, nullptr};
}

void Decoder::close()
{
    decoder_.reset();
}

void Decoder::Deleter::operator()(ma_decoder* decoder) const
{
    ma_decoder_uninit(decoder);
    delete decoder;
}

} // namespace backstreet::audio::detail
