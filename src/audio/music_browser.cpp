#include "music_browser.h"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace backstreet::audio::detail {
namespace fs = std::filesystem;

std::string pathText(const fs::path& path)
{
    const auto utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

namespace {

fs::path userFolder(SDL_Folder folder)
{
    if (const char* path = SDL_GetUserFolder(folder)) {
        return fs::u8path(path);
    }
    return {};
}

fs::path initialFolder()
{
    std::error_code error;
    const auto music = userFolder(SDL_FOLDER_MUSIC);
    if (fs::is_directory(music, error)) {
        return music;
    }
    const auto home = userFolder(SDL_FOLDER_HOME);
    if (fs::is_directory(home, error)) {
        return home;
    }
    return fs::current_path(error);
}

std::vector<MusicBrowser::Entry> locations()
{
    std::vector<MusicBrowser::Entry> result;
    const auto addFolder = [&](SDL_Folder folder, MusicText label) {
        auto path = userFolder(folder);
        std::error_code error;
        if (fs::is_directory(path, error)) {
            result.push_back({std::move(path), true, {}, label});
        }
    };
    addFolder(SDL_FOLDER_MUSIC, {"Music", "Música"});
    addFolder(SDL_FOLDER_HOME, {"Home", "Carpeta personal"});
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    for (unsigned index = 0; index < 26; ++index) {
        if (drives & (DWORD{1} << index)) {
            const wchar_t root[]{static_cast<wchar_t>(L'A' + index), L':', L'\\', 0};
            result.push_back({root, true, pathText(root), {}});
        }
    }
#else
    result.push_back({"/", true, "/", {}});
#endif
    return result;
}

bool canDescend(const fs::directory_entry& entry, std::error_code& error)
{
    if (entry.is_symlink(error) || error) {
        return false;
    }
#ifdef _WIN32
    // Junctions and other directory reparse points can also lead back up the tree.
    const DWORD attributes = GetFileAttributesW(entry.path().c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        error.assign(static_cast<int>(GetLastError()), std::system_category());
        return false;
    }
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        return false;
    }
#endif
    return true;
}

} // namespace

MusicBrowser::MusicBrowser() : worker_(&MusicBrowser::run, this)
{
}

MusicBrowser::~MusicBrowser()
{
    {
        std::lock_guard lock(mutex_);
        shuttingDown_ = true;
        ++generation_;
        ++ffmpegGeneration_;
    }
    wake_.notify_one();
    worker_.join();
}

void MusicBrowser::request(Action action, fs::path path)
{
    {
        std::lock_guard lock(mutex_);
        job_ = Job{action, std::move(path), ++generation_};
        ready_.reset();
    }
    wake_.notify_one();
}

void MusicBrowser::cancel()
{
    std::lock_guard lock(mutex_);
    ++generation_;
    job_.reset();
    ready_.reset();
}

std::optional<MusicBrowser::Result> MusicBrowser::poll()
{
    std::lock_guard lock(mutex_);
    return std::exchange(ready_, std::nullopt);
}

void MusicBrowser::setFfmpegExecutable(fs::path executable)
{
    {
        std::lock_guard lock(mutex_);
        ++ffmpegGeneration_;
        ffmpeg_ = {};
        ffmpegRequest_.reset();
        if (!executable.empty()) {
            ffmpegRequest_ = std::move(executable);
        }
    }
    wake_.notify_one();
}

FfmpegConfig MusicBrowser::ffmpeg() const
{
    std::lock_guard lock(mutex_);
    return ffmpeg_;
}

void MusicBrowser::run()
{
    for (;;) {
        std::optional<Job> job;
        std::optional<fs::path> executable;
        std::uint64_t probeGeneration = 0;
        FfmpegConfig ffmpeg;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] { return shuttingDown_ || job_ || ffmpegRequest_; });
            if (shuttingDown_) {
                break;
            }
            job = std::exchange(job_, std::nullopt);
            if (job) {
                ffmpeg = ffmpeg_;
            } else {
                executable = std::exchange(ffmpegRequest_, std::nullopt);
                probeGeneration = ffmpegGeneration_;
            }
        }
        if (executable) {
            FfmpegConfig config;
            try {
                config = probeFfmpeg(*executable, ffmpegGeneration_, probeGeneration);
            } catch (const fs::filesystem_error&) {
                // A stale or unrepresentable executable path disables the optional formats.
            }
            std::lock_guard lock(mutex_);
            if (ffmpegGeneration_ == probeGeneration) {
                ffmpeg_ = std::move(config);
            }
            continue;
        }

        Result result{job->action, {}, {}, {}, {}};
        try {
            result = scan(*job, ffmpeg);
        } catch (const fs::filesystem_error& error) {
            result.message = {{"Could not read the music folder.", "No se pudo leer la carpeta de música."},
                              error.code().message()};
        }
        {
            std::lock_guard lock(mutex_);
            if (generation_ == job->generation) {
                ready_ = std::move(result);
            }
        }
    }
}

MusicBrowser::Result MusicBrowser::scan(const Job& job, const FfmpegConfig& ffmpeg) const
{
    Result result{job.action, {}, {}, {}, {}};
    if (job.action == Action::Locations) {
        result.entries = locations();
        return result;
    }

    const auto requested = job.path.empty() ? initialFolder() : job.path;
    std::error_code error;
    if (requested.empty()) {
        result.entries = locations();
        return result;
    }
    result.directory = fs::absolute(requested, error).lexically_normal();
    if (error) {
        result.message = {{"Could not open the folder.", "No se pudo abrir la carpeta."}, error.message()};
        return result;
    }
    if (result.directory.filename().empty() && result.directory != result.directory.root_path()) {
        result.directory = result.directory.parent_path();
    }

    const bool recursive = job.action == Action::AddFolder;
    std::vector<fs::path> directories{result.directory};
    while (!directories.empty()) {
        auto directory = std::move(directories.back());
        directories.pop_back();
        fs::directory_iterator it(directory, error);
        const fs::directory_iterator end;
        while (!error && it != end) {
            if (generation_ != job.generation) {
                return result;
            }
            const auto& entry = *it;
            std::error_code entryError;
            const auto type = entry.status(entryError);
            if (fs::is_directory(type)) {
                if (!recursive) {
                    result.entries.push_back({entry.path(), true, pathText(entry.path().filename()), {}});
                } else if (canDescend(entry, entryError)) {
                    directories.push_back(entry.path());
                }
            } else if (fs::is_regular_file(type)) {
                const auto format = musicFormat(entry.path());
                if (format == MusicFormat::Native || format == MusicFormat::Ogg || ffmpeg.supports(format)) {
                    if (recursive) {
                        result.tracks.push_back(entry.path());
                    } else {
                        result.entries.push_back({entry.path(), false, pathText(entry.path().filename()), {}});
                    }
                }
            }
            if (entryError && result.message.empty()) {
                result.message = {{"Some entries were unavailable.", "No se pudo acceder a algunas entradas."},
                                  entryError.message()};
            }
            it.increment(error);
        }
        if (error && result.message.empty()) {
            result.message = {{"Could not read a folder.", "No se pudo leer una carpeta."}, error.message()};
        }
        if (generation_ != job.generation) {
            return result;
        }
    }

    std::sort(result.tracks.begin(), result.tracks.end());
    std::sort(result.entries.begin(), result.entries.end(), [](const Entry& left, const Entry& right) {
        if (left.folder != right.folder) {
            return left.folder;
        }
        return left.label < right.label;
    });
    return result;
}

} // namespace backstreet::audio::detail
