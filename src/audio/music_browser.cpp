#include "music_browser.h"
#include "../port/paths.hpp"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <cstdlib>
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
        return billiards::pathFromUtf8(path);
    }
    return {};
}

fs::path homeFolder()
{
    auto home = userFolder(SDL_FOLDER_HOME);
#ifdef __linux__
    if (home.empty()) {
        if (const char* path = std::getenv("HOME"); path && *path) {
            home = billiards::pathFromUtf8(path);
        }
    }
#endif
    return home;
}

fs::path musicFolder([[maybe_unused]] const fs::path& home)
{
    const auto music = userFolder(SDL_FOLDER_MUSIC);
    std::error_code error;
#ifdef __linux__
    if (fs::is_directory(music, error) && (home.empty() || !fs::equivalent(music, home, error))) {
        return music;
    }
    if (!home.empty()) {
        const auto conventionalMusic = home / "Music";
        if (fs::is_directory(conventionalMusic, error)) {
            return conventionalMusic;
        }
    }
    return {};
#else
    return fs::is_directory(music, error) ? music : fs::path{};
#endif
}

fs::path initialFolder()
{
    std::error_code error;
    const auto home = homeFolder();
    if (auto music = musicFolder(home); !music.empty()) {
        return music;
    }
    if (fs::is_directory(home, error)) {
        return home;
    }
    return fs::current_path(error);
}

std::vector<MusicBrowser::Entry> locations()
{
    std::vector<MusicBrowser::Entry> result;
    const auto addFolder = [&](fs::path path, const char* label) {
        std::error_code error;
        if (fs::is_directory(path, error)) {
            result.push_back({std::move(path), true, label});
        }
    };
    const auto home = homeFolder();
    addFolder(musicFolder(home), "Music");
    addFolder(home, "Home");
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    for (unsigned index = 0; index < 26; ++index) {
        if (drives & (DWORD{1} << index)) {
            const wchar_t root[]{static_cast<wchar_t>(L'A' + index), L':', L'\\', 0};
            result.push_back({root, true, pathText(root)});
        }
    }
#else
    result.push_back({"/", true, "/"});
#endif
    return result;
}

std::string folderError(const char* message, const std::error_code& error)
{
    return std::string(message) + " (OS error " + std::to_string(error.value()) + ").";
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

std::string displayPath(const fs::path& path)
{
    static const fs::path home = homeFolder();
    if (path.empty() || home.empty()) return pathText(path);
    const auto relative = path.lexically_relative(home);
    if (relative.empty() || *relative.begin()=="..") return pathText(path);
    if (relative==".") return "Home";
    std::string label = "Home";
    for (const auto& folder : relative) {
        if (!folder.empty()) label += "  /  " + pathText(folder);
    }
    return label;
}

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

        Result result{job->action, {}, {}, {}, {}, ffmpeg.formats};
        try {
            result = scan(*job, ffmpeg);
        } catch (const fs::filesystem_error& error) {
            result.message = folderError("Could not read the music folder", error.code());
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
    Result result{job.action, {}, {}, {}, {}, ffmpeg.formats};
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
        result.message = folderError("Could not open the folder", error);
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
                    result.entries.push_back({entry.path(), true, pathText(entry.path().filename())});
                } else if (canDescend(entry, entryError)) {
                    directories.push_back(entry.path());
                }
            } else if (fs::is_regular_file(type)) {
                const auto format = musicFormat(entry.path());
                if (format == MusicFormat::Native || format == MusicFormat::Ogg || ffmpeg.supports(format)) {
                    if (recursive) {
                        result.tracks.push_back(entry.path());
                    } else {
                        result.entries.push_back({entry.path(), false, pathText(entry.path().filename())});
                    }
                }
            }
            if (entryError && result.message.empty()) {
                result.message = folderError("Some entries were unavailable", entryError);
            }
            it.increment(error);
        }
        if (error && result.message.empty()) {
            result.message = folderError("Could not read a folder", error);
        }
        if (generation_ != job.generation) {
            return result;
        }
    }

    std::sort(result.tracks.begin(), result.tracks.end());
    std::sort(result.entries.begin(), result.entries.end(), [](const Entry& left, const Entry& right) {
        const bool leftDotfile = !left.label.empty() && left.label.front() == '.';
        const bool rightDotfile = !right.label.empty() && right.label.front() == '.';
        if (leftDotfile != rightDotfile) {
            return !leftDotfile;
        }
        if (left.folder != right.folder) {
            return left.folder;
        }
        return left.label < right.label;
    });
    return result;
}

} // namespace backstreet::audio::detail
