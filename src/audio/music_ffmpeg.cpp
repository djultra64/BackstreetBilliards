#include "music_ffmpeg.h"
#include "music_browser.h"

#include <SDL3/SDL_endian.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>

#include <chrono>
#include <cstring>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace backstreet::audio::detail {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
constexpr char rawFormat[] = "f32be";
constexpr char pcmCodec[] = "pcm_f32be";
#else
constexpr char rawFormat[] = "f32le";
constexpr char pcmCodec[] = "pcm_f32le";
#endif

constexpr unsigned bit(MusicFormat format) { return 1u << static_cast<unsigned>(format); }

bool localAbsolute(const fs::path& path)
{
    if (!path.is_absolute()) {
        return false;
    }
#ifdef _WIN32
    const auto drive = path.root_name().native();
    if (drive.size() != 2 || drive[1] != L':') {
        return false;
    }
    const auto type = GetDriveTypeW(path.root_path().c_str());
    return type != DRIVE_REMOTE && type != DRIVE_UNKNOWN && type != DRIVE_NO_ROOT_DIR;
#else
    return true;
#endif
}

fs::path checkedPath(const fs::path& requested)
{
    if (!localAbsolute(requested)) {
        return {};
    }
    std::error_code error;
    const auto path = fs::canonical(requested, error);
    if (error || !localAbsolute(path) || !fs::is_regular_file(path, error)) {
        return {};
    }
    return path;
}

struct InputFile {
    SDL_IOStream* io = nullptr;
#ifndef _WIN32
    int fd = -1;
#endif

    ~InputFile()
    {
        if (io) {
            SDL_CloseIO(io);
        }
#ifndef _WIN32
        if (fd >= 0) {
            ::close(fd);
        }
#endif
    }

    bool open(const fs::path& path)
    {
#ifdef _WIN32
        io = SDL_IOFromFile(pathText(path).c_str(), "rb");
        if (!io) {
            return false;
        }
        const auto handle = SDL_GetPointerProperty(SDL_GetIOProperties(io),
                                                   SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        return handle && GetFileType(handle) == FILE_TYPE_DISK
            && GetFileInformationByHandle(handle, &info)
            && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
#else
        fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
        struct stat info{};
        if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
            return false;
        }
        // SDL's process redirect uses this property to duplicate the descriptor.
        SDL_IOStreamInterface interface{};
        SDL_INIT_INTERFACE(&interface);
        io = SDL_OpenIO(&interface, nullptr);
        return io && SDL_SetNumberProperty(SDL_GetIOProperties(io),
                                           SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, fd);
#endif
    }
};

SDL_Process* launch(const fs::path& executable, const std::vector<const char*>& options,
                    SDL_IOStream* input = nullptr)
{
    const auto program = pathText(executable);
    std::vector<const char*> args{program.c_str(), "-hide_banner", "-nostdin"};
    args.insert(args.end(), options.begin(), options.end());
    args.push_back(nullptr);

    const auto props = SDL_CreateProperties();
    if (!props) {
        return nullptr;
    }
    bool configured = SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data())
        && SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP)
        && SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    if (input) {
        configured = configured
            && SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_REDIRECT)
            && SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_POINTER, input);
    }
#ifdef _WIN32
    // Windows uses this flag to suppress the console window.
    configured = configured && SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    auto* process = configured ? SDL_CreateProcessWithProperties(props) : nullptr;
    SDL_DestroyProperties(props);
    return process;
}

bool exited(SDL_Process* process, int& code)
{
    if (!SDL_WaitProcess(process, false, &code)) {
        return false;
    }
#ifdef _WIN32
    // SDL masks the exit code for background processes. Its process handle
    // keeps the Windows process object alive until SDL_DestroyProcess().
    const auto pid = SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0);
    const auto handle = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid)) : nullptr;
    DWORD nativeCode = 1;
    if (handle) {
        GetExitCodeProcess(handle, &nativeCode);
        CloseHandle(handle);
    }
    code = nativeCode == 0 ? 0 : 1;
#endif
    return true;
}

void closeProcess(SDL_Process* process)
{
    if (!SDL_WaitProcess(process, false, nullptr)) {
        SDL_KillProcess(process, true);
        const auto deadline = Clock::now() + 100ms;
        while (!SDL_WaitProcess(process, false, nullptr) && Clock::now() < deadline) {
            std::this_thread::sleep_for(1ms);
        }
    }
    SDL_DestroyProcess(process);
}

std::string readHelp(const fs::path& executable, const char* option,
                     const std::atomic<std::uint64_t>& generation, std::uint64_t expected)
{
    if (generation != expected) {
        return {};
    }
    const std::unique_ptr<SDL_Process, decltype(&closeProcess)> process(
        launch(executable, {option}), closeProcess);
    if (!process) {
        return {};
    }
    auto* output = SDL_GetProcessOutput(process.get());
    if (!output) {
        return {};
    }
    constexpr std::size_t maxOutput = 512 * 1024;
    const auto deadline = Clock::now() + 2s;
    std::string text;
    char chunk[4096];
    while (generation == expected && Clock::now() < deadline && text.size() < maxOutput) {
        const auto count = SDL_ReadIO(output, chunk, sizeof(chunk));
        if (count != 0) {
            text.append(chunk, count);
        } else if (SDL_GetIOStatus(output) == SDL_IO_STATUS_EOF) {
            int status;
            if (exited(process.get(), status)) {
                return status == 0 ? text : std::string{};
            }
            std::this_thread::sleep_for(4ms);
        } else if (SDL_GetIOStatus(output) == SDL_IO_STATUS_NOT_READY) {
            std::this_thread::sleep_for(4ms);
        } else {
            break;
        }
    }
    return {};
}

bool hasComponent(const std::string& table, char capability, std::string_view name)
{
    std::istringstream lines(table);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream row(line);
        std::string flags;
        std::string names;
        if (!(row >> flags >> names) || flags.find(capability) == std::string::npos) {
            continue;
        }
        std::istringstream aliases(names);
        while (std::getline(aliases, names, ',')) {
            if (names == name) {
                return true;
            }
        }
    }
    return false;
}

bool hasProtocol(std::string_view list, bool forInput, std::string_view protocol)
{
    std::istringstream words{std::string(list)};
    bool input = false;
    std::string word;
    while (words >> word) {
        if (word == "Input:" || word == "Output:") {
            input = word == "Input:";
        } else if (input == forInput && word == protocol) {
            return true;
        }
    }
    return false;
}

const char* demuxer(MusicFormat format)
{
    switch (format) {
    case MusicFormat::Ogg:
    case MusicFormat::Opus: return "ogg";
    case MusicFormat::M4a: return "mov";
    case MusicFormat::Aac: return "aac";
    case MusicFormat::Wma: return "asf";
    case MusicFormat::Aiff: return "aiff";
    default: return nullptr;
    }
}

} // namespace

MusicFormat musicFormat(const fs::path& path)
{
    auto extension = pathText(path.extension());
    for (char& letter : extension) {
        if (letter >= 'A' && letter <= 'Z') {
            letter = static_cast<char>(letter - 'A' + 'a');
        }
    }
    if (extension == ".mp3" || extension == ".wav" || extension == ".wave"
        || extension == ".flac" || extension == ".vorbis") {
        return MusicFormat::Native;
    }
    if (extension == ".ogg" || extension == ".oga") return MusicFormat::Ogg;
    if (extension == ".m4a") return MusicFormat::M4a;
    if (extension == ".aac") return MusicFormat::Aac;
    if (extension == ".opus") return MusicFormat::Opus;
    if (extension == ".wma") return MusicFormat::Wma;
    if (extension == ".aiff" || extension == ".aif" || extension == ".aifc") return MusicFormat::Aiff;
    return MusicFormat::Unsupported;
}

bool FfmpegConfig::supports(MusicFormat format) const noexcept
{
    return (formats & bit(format)) != 0;
}

FfmpegConfig probeFfmpeg(const fs::path& executable,
                        const std::atomic<std::uint64_t>& generation, std::uint64_t expected)
{
    const auto program = checkedPath(executable);
    if (program.empty()) {
        return {};
    }
#ifdef _WIN32
    if (CompareStringOrdinal(program.extension().c_str(), -1, L".exe", -1, TRUE) != CSTR_EQUAL) {
        return {};
    }
#endif
    const auto protocols = readHelp(program, "-protocols", generation, expected);
    if (!hasProtocol(protocols, true, "fd") || !hasProtocol(protocols, false, "pipe")) {
        return {};
    }
    const auto formats = readHelp(program, "-formats", generation, expected);
    const auto codecs = readHelp(program, "-codecs", generation, expected);
    if (!hasComponent(formats, 'E', rawFormat) || !hasComponent(codecs, 'E', pcmCodec)) {
        return {};
    }
    const auto decodes = [&](const char* codec) { return hasComponent(codecs, 'D', codec); };
    FfmpegConfig config{program, 0};
    const auto enable = [&](MusicFormat format, bool codecAvailable) {
        if (codecAvailable && hasComponent(formats, 'D', demuxer(format))) {
            config.formats |= bit(format);
        }
    };
    const bool aac = decodes("aac");
    const bool opus = decodes("opus");
    enable(MusicFormat::M4a, aac || decodes("alac"));
    enable(MusicFormat::Aac, aac);
    enable(MusicFormat::Ogg, opus);
    enable(MusicFormat::Opus, opus);
    enable(MusicFormat::Wma, decodes("wmav1") || decodes("wmav2") || decodes("wmapro")
                                || decodes("wmalossless") || decodes("wmavoice"));
    enable(MusicFormat::Aiff, decodes("pcm_s16be") || decodes("pcm_s24be") || decodes("pcm_s32be"));
    return config;
}

FfmpegDecoder::~FfmpegDecoder()
{
    close();
}

bool FfmpegDecoder::open(const FfmpegConfig& config, MusicFormat format, const fs::path& path)
{
    close();
    if (!config.supports(format)) {
        return false;
    }
    const auto localFile = checkedPath(path);
    InputFile input;
    if (localFile.empty() || !input.open(localFile)) {
        return false;
    }
    std::vector<const char*> options{"-loglevel", "error", "-xerror", "-protocol_whitelist", "fd",
                                      "-f", demuxer(format)};
    if (format == MusicFormat::M4a) {
        options.insert(options.end(), {"-enable_drefs", "0", "-use_absolute_path", "0"});
    }
    if (format == MusicFormat::Ogg || format == MusicFormat::Opus) {
        options.insert(options.end(), {"-codec_whitelist", "opus,libopus"});
    }
    options.insert(options.end(), {"-i", "fd:", "-map", "0:a:0", "-vn", "-sn", "-dn",
                                   "-ac", "2", "-ar", "48000", "-c:a", pcmCodec, "-f", rawFormat,
                                   "pipe:1"});
    process_ = launch(config.executable, options, input.io);
    return process_ && SDL_GetProcessOutput(process_);
}

Decoder::ReadResult FfmpegDecoder::read(float* pcm, std::size_t maxFrames)
{
    auto* output = SDL_GetProcessOutput(process_);
    auto* bytes = reinterpret_cast<unsigned char*>(pcm);
    std::memcpy(bytes, partial_.data(), partialBytes_);
    const auto available = SDL_ReadIO(output, bytes + partialBytes_,
                                      maxFrames * partial_.size() - partialBytes_);
    if (available == 0) {
        switch (SDL_GetIOStatus(output)) {
        case SDL_IO_STATUS_NOT_READY:
            return {0, false, nullptr};
        case SDL_IO_STATUS_EOF: {
            int status;
            if (!exited(process_, status)) {
                return {0, false, nullptr};
            }
            return status == 0 && partialBytes_ == 0 ? Decoder::ReadResult{0, true, nullptr}
                                                    : Decoder::ReadResult{0, false, "FFmpeg"};
        }
        default:
            return {0, false, "FFmpeg"};
        }
    }
    const auto size = partialBytes_ + available;
    const auto frames = size / partial_.size();
    partialBytes_ = size % partial_.size();
    std::memcpy(partial_.data(), bytes + frames * partial_.size(), partialBytes_);
    return {frames, false, nullptr};
}

void FfmpegDecoder::close()
{
    if (process_) {
        closeProcess(process_);
        process_ = nullptr;
    }
    partialBytes_ = 0;
}

} // namespace backstreet::audio::detail
