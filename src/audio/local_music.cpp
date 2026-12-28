#include "local_music.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <utility>

namespace backstreet::audio {
namespace {

namespace fs = std::filesystem;
using detail::FfmpegConfig;
using detail::MusicBrowser;
using detail::MusicFormat;
using detail::Playback;
using detail::Playlist;
using BrowseAction = MusicBrowser::Action;

bool supported(const fs::path& path, const FfmpegConfig& ffmpeg)
{
    const auto format = detail::musicFormat(path);
    return format == MusicFormat::Native || format == MusicFormat::Ogg || ffmpeg.supports(format);
}

bool removeUnsupported(std::vector<MusicBrowser::Entry>& entries, const FfmpegConfig& ffmpeg)
{
    const auto firstUnsupported = std::remove_if(entries.begin(), entries.end(), [&](const MusicBrowser::Entry& entry) {
        return !entry.folder && !supported(entry.path, ffmpeg);
    });
    if (firstUnsupported == entries.end()) {
        return false;
    }
    entries.erase(firstUnsupported, entries.end());
    return true;
}

} // namespace

struct LocalMusic::Impl {
    explicit Impl(fs::path startDirectory) : initialDirectory(std::move(startDirectory)) {}

    void browse(BrowseAction action, fs::path path = {}, bool clearMessage = true);
    void acceptBrowserResult();
    void updateFfmpeg();
    std::size_t append(Playlist paths);

    fs::path initialDirectory;
    fs::path directory;
    std::vector<MusicBrowser::Entry> entries;
    std::string message;
    std::optional<BrowseAction> pendingBrowse;
    fs::path pendingDirectory;
    bool browserStarted = false;
    std::uint64_t revision = 0;
    fs::path ffmpegExecutable;
    FfmpegConfig ffmpeg;
    bool refreshFormats = false;
    int volume = 70;
    std::shared_ptr<const Playlist> playlist = std::make_shared<Playlist>();
    std::unordered_map<fs::path, std::size_t> trackIndices;
    MusicBrowser browser;
    Playback playback{static_cast<float>(volume) / 100.0f};
};

LocalMusic::LocalMusic(fs::path initialDirectory)
    : impl_(std::make_unique<Impl>(std::move(initialDirectory)))
{
}

LocalMusic::~LocalMusic() = default;

void LocalMusic::setFfmpegExecutable(fs::path executable)
{
    if (impl_->ffmpegExecutable == executable) {
        return;
    }
    impl_->ffmpegExecutable = executable;
    impl_->browser.setFfmpegExecutable(std::move(executable));
    impl_->updateFfmpeg();
}

void LocalMusic::update()
{
    impl_->updateFfmpeg();
    impl_->acceptBrowserResult();
    if (busy()) {
        return;
    }
    if (!impl_->browserStarted) {
        refresh();
    } else if (std::exchange(impl_->refreshFormats, false) && !directory().empty()) {
        impl_->browse(BrowseAction::Open, directory(), false);
    }
}

LocalMusic::Status LocalMusic::status() const
{
    return impl_->playback.status();
}

const fs::path& LocalMusic::directory() const
{
    return impl_->directory;
}

const std::vector<MusicBrowser::Entry>& LocalMusic::entries() const
{
    return impl_->entries;
}

const Playlist& LocalMusic::playlist() const
{
    return *impl_->playlist;
}

int LocalMusic::volume() const
{
    return impl_->volume;
}

void LocalMusic::pause()
{
    impl_->playback.request(detail::Playback::Action::Pause);
}

void LocalMusic::setVolume(int value)
{
    const int volume = std::clamp(value, 0, 100);
    if (impl_->volume != volume) {
        impl_->volume = volume;
        impl_->playback.setVolume(static_cast<float>(volume) / 100.0f);
    }
}

bool LocalMusic::busy() const
{
    return impl_->pendingBrowse.has_value();
}

bool LocalMusic::scanning() const
{
    return impl_->pendingBrowse == BrowseAction::AddFolder;
}

std::uint64_t LocalMusic::revision() const
{
    return impl_->revision;
}

const std::string& LocalMusic::message() const
{
    return impl_->message;
}

void LocalMusic::dismissMessage()
{
    impl_->message.clear();
}

bool LocalMusic::queued(const fs::path& path) const
{
    return impl_->trackIndices.find(path.lexically_normal()) != impl_->trackIndices.end();
}

void LocalMusic::open(const fs::path& path)
{
    impl_->browserStarted = true;
    impl_->browse(path.empty() ? BrowseAction::Locations : BrowseAction::Open, path);
}

void LocalMusic::refresh()
{
    if (!impl_->browserStarted) {
        impl_->browserStarted = true;
        impl_->browse(BrowseAction::Open, std::move(impl_->initialDirectory), false);
    } else if (impl_->pendingBrowse == BrowseAction::Open) {
        impl_->browse(BrowseAction::Open, impl_->pendingDirectory);
    } else if (impl_->pendingBrowse == BrowseAction::Locations) {
        open({});
    } else {
        open(directory());
    }
}

void LocalMusic::cancelScan()
{
    if (!busy()) {
        return;
    }
    impl_->message = scanning() ? "Folder scan canceled." : "Folder read canceled.";
    impl_->browser.cancel();
    impl_->pendingBrowse.reset();
    impl_->pendingDirectory.clear();
    impl_->refreshFormats = false;
}

void LocalMusic::addFolder(const fs::path& folder)
{
    if (folder.empty()) {
        impl_->message = "Choose a folder to add.";
        return;
    }
    impl_->browse(BrowseAction::AddFolder, folder);
}

void LocalMusic::add(const fs::path& path, bool playNow)
{
    const auto normalized = path.lexically_normal();
    auto track = impl_->trackIndices.find(normalized);
    if (track == impl_->trackIndices.end()) {
        if (impl_->append({normalized}) == 0) {
            impl_->message = "Unsupported music file.";
            return;
        }
        track = impl_->trackIndices.find(normalized);
        impl_->message = "Added " + detail::pathText(normalized.filename());
    } else {
        impl_->message = "Already in the playlist.";
    }
    if (playNow) {
        play(track->second);
    }
}

void LocalMusic::play(std::size_t index)
{
    if (index < playlist().size()) {
        impl_->playback.request(Playback::Action::Play, index);
    }
}

void LocalMusic::toggle()
{
    if (playlist().empty()) {
        return;
    }
    const auto current = status();
    switch (current.phase) {
    case Playback::Phase::Opening:
        break;
    case Playback::Phase::Playing:
        impl_->playback.request(Playback::Action::Pause);
        break;
    case Playback::Phase::Paused:
        impl_->playback.request(Playback::Action::Resume);
        break;
    case Playback::Phase::Error:
    case Playback::Phase::Stopped:
        play(current.track && *current.track < playlist().size() ? *current.track : 0);
        break;
    }
}

void LocalMusic::skip(int direction)
{
    const auto track = status().track;
    if (!track || *track >= playlist().size()) {
        return;
    }
    if (direction < 0 && *track > 0) {
        play(*track - 1);
    } else if (direction > 0 && *track + 1 < playlist().size()) {
        play(*track + 1);
    }
}

void LocalMusic::clear()
{
    if (scanning()) {
        cancelScan();
    }
    impl_->playlist = std::make_shared<Playlist>();
    impl_->trackIndices.clear();
    impl_->playback.setPlaylist(impl_->playlist, true);
    impl_->message = "Playlist cleared.";
}

void LocalMusic::stop()
{
    impl_->playback.request(Playback::Action::Stop);
}

bool LocalMusic::isPlaying() const noexcept
{
    return impl_->playback.isPlaying();
}

void LocalMusic::Impl::browse(BrowseAction action, fs::path path, bool clearMessage)
{
    pendingBrowse = action;
    pendingDirectory = path;
    if (clearMessage) {
        message.clear();
    }
    browser.request(action, std::move(path));
}

void LocalMusic::Impl::acceptBrowserResult()
{
    auto result = browser.poll();
    if (!result) {
        return;
    }
    pendingBrowse.reset();
    pendingDirectory.clear();
    if (result->action == BrowseAction::AddFolder) {
        const auto added = append(std::move(result->tracks));
        if (added != 0) {
            message = std::to_string(added) + (added == 1 ? " track added." : " tracks added.");
            if (!result->message.empty()) {
                message += ' ';
                message += result->message;
            }
        } else {
            message = result->message.empty() ? "No new tracks found." : std::move(result->message);
        }
        return;
    }

    if (result->formats & ~ffmpeg.formats) {
        removeUnsupported(result->entries, ffmpeg);
    }
    if (!(ffmpeg.formats & ~result->formats)) {
        refreshFormats = false;
    }
    directory = std::move(result->directory);
    entries = std::move(result->entries);
    ++revision;
    if (!result->message.empty()) {
        message = std::move(result->message);
    }
}

void LocalMusic::Impl::updateFfmpeg()
{
    auto current = browser.ffmpeg();
    const bool formatsChanged = ffmpeg.formats != current.formats;
    if (!formatsChanged && ffmpeg.executable == current.executable) {
        return;
    }
    ffmpeg = std::move(current);
    playback.setFfmpeg(ffmpeg);
    if (formatsChanged) {
        if (removeUnsupported(entries, ffmpeg)) {
            ++revision;
        }
        refreshFormats = true;
    }
}

std::size_t LocalMusic::Impl::append(Playlist paths)
{
    std::shared_ptr<Playlist> updated;
    for (auto& path : paths) {
        path = path.lexically_normal();
        if (!supported(path, ffmpeg) || trackIndices.find(path) != trackIndices.end()) {
            continue;
        }
        if (!updated) {
            updated = std::make_shared<Playlist>(*playlist);
        }
        trackIndices.emplace(path, updated->size());
        updated->push_back(std::move(path));
    }
    if (!updated) {
        return 0;
    }
    const auto added = updated->size() - playlist->size();
    playlist = std::move(updated);
    playback.setPlaylist(playlist);
    return added;
}

} // namespace backstreet::audio
