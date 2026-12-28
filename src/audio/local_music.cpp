#include "local_music.h"
#include "music_browser.h"
#include "music_playback.h"

#include <imgui.h>

#include <algorithm>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>

namespace backstreet::audio {
namespace {

namespace fs = std::filesystem;
using detail::MusicBrowser;
using detail::MusicNotice;
using detail::MusicText;
using detail::pathText;
using detail::Playback;
using detail::Playlist;

bool pathRow(int index, const std::string& label, const std::string& path, bool selected = false)
{
    // Keep ImGui IDs independent of filenames, including names containing "##".
    ImGui::PushID(index);
    const auto textPosition = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::Selectable("##path", selected, ImGuiSelectableFlags_None,
                                           ImVec2(0.0f, ImGui::GetTextLineHeight()));
    const auto itemMax = ImGui::GetItemRectMax();
    const ImVec4 clip(textPosition.x, textPosition.y, itemMax.x, itemMax.y);
    if (ImGui::IsItemVisible()) {
        ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textPosition,
                                           ImGui::GetColorU32(ImGuiCol_Text), label.c_str(),
                                           nullptr, 0.0f, &clip);
        ImGui::SetItemTooltip("%s", path.c_str());
    }
    ImGui::PopID();
    return pressed;
}

MusicText phaseLabel(Playback::Phase phase)
{
    switch (phase) {
    case Playback::Phase::Opening: return {"Opening", "Abriendo"};
    case Playback::Phase::Playing: return {"Playing", "En reproducción"};
    case Playback::Phase::Paused:  return {"Paused", "En pausa"};
    case Playback::Phase::Error:   return {"Playback error", "Error de reproducción"};
    case Playback::Phase::Stopped: return {"Stopped", "Detenida"};
    }
    return {};
}

void compactText(const std::string& text)
{
    const auto pos = ImGui::GetCursorScreenPos();
    const auto size = ImGui::CalcTextSize(text.c_str());
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float height = ImGui::GetTextLineHeight();
    ImGui::Dummy(ImVec2(width, height));
    const ImVec4 clip(pos.x, pos.y, pos.x + width, pos.y + height);
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos,
                                       ImGui::GetColorU32(ImGuiCol_Text), text.c_str(),
                                       nullptr, 0.0f, &clip);
    if (size.x > width || size.y > height) {
        ImGui::SetItemTooltip("%s", text.c_str());
    }
}

void fitOnButtonRow(const char* label)
{
    const auto& style = ImGui::GetStyle();
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float width = ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * style.FramePadding.x;
    if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right) {
        ImGui::SameLine();
    }
}

ImVec2 listSize()
{
    return ImVec2(0, std::max(ImGui::GetContentRegionAvail().y,
                             3.0f * ImGui::GetTextLineHeightWithSpacing()));
}

} // namespace

struct LocalMusic::Impl {
    explicit Impl(fs::path startDirectory) : initialDirectory(std::move(startDirectory)) {}

    void draw();
    void drawTransport(const Playback::Status& status);
    void drawPlaylist(const Playback::Status& status);
    void drawBrowser();
    void browse(MusicBrowser::Action action, fs::path path = {});
    void acceptBrowserResult();
    void updateFfmpeg();
    std::size_t append(Playlist paths);
    const char* tr(MusicText text) const { return text.get(spanish); }

    fs::path initialDirectory;
    fs::path directory;
    std::vector<MusicBrowser::Entry> entries;
    MusicNotice browserMessage;
    std::size_t folderTracksAdded = 0;
    std::optional<MusicBrowser::Action> pendingBrowse;
    bool browserStarted = false;
    bool resetBrowserScroll = false;
    bool spanish = false;
    fs::path ffmpegExecutable;
    detail::FfmpegConfig ffmpeg;
    bool refreshFormats = false;
    int volume = 70;
    std::shared_ptr<const Playlist> playlist = std::make_shared<Playlist>();
    std::unordered_set<fs::path> trackPaths;
    MusicBrowser browser;
    Playback playback{static_cast<float>(volume) / 100.0f};
};

LocalMusic::LocalMusic(fs::path initialDirectory)
    : impl_(std::make_unique<Impl>(std::move(initialDirectory)))
{
}

LocalMusic::~LocalMusic() = default;

void LocalMusic::setLanguage(bool spanish)
{
    impl_->spanish = spanish;
}

void LocalMusic::setFfmpegExecutable(fs::path executable)
{
    if (impl_->ffmpegExecutable == executable) {
        return;
    }
    impl_->ffmpegExecutable = executable;
    impl_->browser.setFfmpegExecutable(std::move(executable));
    impl_->updateFfmpeg();
}

void LocalMusic::drawPanel()
{
    impl_->draw();
}

void LocalMusic::stop()
{
    impl_->playback.request(Playback::Action::Stop);
}

bool LocalMusic::isPlaying() const noexcept
{
    return impl_->playback.isPlaying();
}

void LocalMusic::Impl::draw()
{
    acceptBrowserResult();
    updateFfmpeg();
    const auto status = playback.status();
    ImGui::PushID(this);
    if (ImGui::BeginChild("Local music panel", ImVec2(0, 0), ImGuiChildFlags_NavFlattened)) {
        drawTransport(status);
        if (ImGui::BeginTabBar("Local music views")) {
            if (ImGui::BeginTabItem(tr({"Browse files###FilesTab", "Explorar###FilesTab"}))) {
                drawBrowser();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(tr({"Playlist###TracksTab", "Lista de reproducción###TracksTab"}))) {
                drawPlaylist(status);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::EndChild();
    ImGui::PopID();
}

void LocalMusic::Impl::drawTransport(const Playback::Status& status)
{
    using Action = Playback::Action;
    using Phase = Playback::Phase;
    const bool listed = status.track && *status.track < playlist->size();
    const auto current = listed ? *status.track : 0;
    if (listed) {
        const auto name = pathText((*playlist)[current].filename());
        compactText(std::string(tr(phaseLabel(status.phase))) + "  " + name);
    } else {
        compactText(tr({"No track playing", "Sin música en reproducción"}));
    }
    if (!status.error.empty()) {
        compactText(status.error.get(spanish));
    }

    ImGui::BeginDisabled(!listed || current == 0);
    if (ImGui::Button(tr({"Previous###Previous", "Anterior###Previous"}))) {
        playback.request(Action::Play, current - 1);
    }
    ImGui::EndDisabled();
    const char* toggle = status.phase == Phase::Playing
        ? tr({"Pause###PlayPause", "Pausa###PlayPause"})
        : tr({"Play###PlayPause", "Reproducir###PlayPause"});
    fitOnButtonRow(toggle);

    ImGui::BeginDisabled(playlist->empty() || status.phase == Phase::Opening);
    if (ImGui::Button(toggle)) {
        if (status.phase == Phase::Playing) {
            playback.request(Action::Pause);
        } else if (status.phase == Phase::Paused) {
            playback.request(Action::Resume);
        } else {
            playback.request(Action::Play, current);
        }
    }
    ImGui::EndDisabled();
    const char* next = tr({"Next###Next", "Siguiente###Next"});
    fitOnButtonRow(next);

    ImGui::BeginDisabled(!listed || current + 1 >= playlist->size());
    if (ImGui::Button(next)) {
        playback.request(Action::Play, current + 1);
    }
    ImGui::EndDisabled();
    const char* stop = tr({"Stop###Stop", "Detener###Stop"});
    fitOnButtonRow(stop);

    ImGui::BeginDisabled(status.phase == Phase::Stopped);
    if (ImGui::Button(stop)) {
        playback.request(Action::Stop);
    }
    ImGui::EndDisabled();

    const char* volumeLabel = tr({"Music volume###Volume", "Volumen de música###Volume"});
    const auto& style = ImGui::GetStyle();
    const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float labelWidth = ImGui::CalcTextSize(volumeLabel, nullptr, true).x + style.ItemInnerSpacing.x;
    ImGui::SetNextItemWidth(std::clamp(available - labelWidth, 1.0f, available * 0.6f + 1.0f));
    if (ImGui::SliderInt(volumeLabel, &volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
        playback.setVolume(static_cast<float>(volume) / 100.0f);
    }
}

void LocalMusic::Impl::drawPlaylist(const Playback::Status& status)
{
    ImGui::BeginDisabled(playlist->empty());
    if (ImGui::Button(tr({"Clear playlist###ClearList", "Vaciar lista###ClearList"}))) {
        if (pendingBrowse == MusicBrowser::Action::AddFolder) {
            browser.cancel();
            pendingBrowse.reset();
            browserMessage = {};
            folderTracksAdded = 0;
        }
        playlist = std::make_shared<Playlist>();
        trackPaths.clear();
        playback.setPlaylist(playlist, true);
    }
    ImGui::EndDisabled();
    if (playlist->empty()) {
        compactText(tr({"Add music in Browse files.", "Añade música en Explorar."}));
        return;
    }

    if (ImGui::BeginChild("Tracks", listSize(), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(playlist->size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto index = static_cast<std::size_t>(row);
                const auto& path = (*playlist)[index];
                if (pathRow(row, pathText(path.filename()), pathText(path), status.track == index)) {
                    playback.request(Playback::Action::Play, index);
                }
            }
        }
    }
    ImGui::EndChild();
}

void LocalMusic::Impl::drawBrowser()
{
    using Action = MusicBrowser::Action;
    if (!browserStarted) {
        browserStarted = true;
        browse(Action::Open, std::move(initialDirectory));
    }
    const bool adding = pendingBrowse == Action::AddFolder;

    ImGui::BeginDisabled(adding || (directory.empty() && !pendingBrowse));
    if (ImGui::Button(tr({"Locations###Locations", "Ubicaciones###Locations"}))) {
        browse(Action::Locations);
    }
    ImGui::EndDisabled();
    const char* up = tr({"Up###Up", "Subir###Up"});
    fitOnButtonRow(up);

    ImGui::BeginDisabled(adding || directory.empty());
    if (ImGui::Button(up)) {
        const auto parent = directory.parent_path();
        if (parent.empty() || parent == directory) {
            browse(Action::Locations);
        } else {
            browse(Action::Open, parent);
        }
    }
    ImGui::EndDisabled();
    const char* refresh = tr({"Refresh###Refresh", "Actualizar###Refresh"});
    fitOnButtonRow(refresh);

    ImGui::BeginDisabled(adding);
    if (ImGui::Button(refresh)) {
        if (directory.empty()) {
            browse(Action::Locations);
        } else {
            browse(Action::Open, directory);
        }
    }
    ImGui::EndDisabled();

    if (!directory.empty()) {
        const char* folderAction = adding
            ? tr({"Cancel scan###FolderAction", "Cancelar análisis###FolderAction"})
            : tr({"Add folder###FolderAction", "Añadir carpeta###FolderAction"});
        fitOnButtonRow(folderAction);
        if (adding) {
            if (ImGui::Button(folderAction)) {
                browser.cancel();
                pendingBrowse.reset();
                browserMessage = {{"Folder scan canceled.", "Análisis de carpeta cancelado."}, {}};
            }
        } else {
            ImGui::BeginDisabled(pendingBrowse.has_value());
            if (ImGui::Button(folderAction)) {
                browse(Action::AddFolder, directory);
            }
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("%s", tr({"Includes subfolders.", "Incluye subcarpetas."}));
        }
        compactText(pathText(directory));
    }

    if (pendingBrowse) {
        compactText(*pendingBrowse == Action::AddFolder
            ? tr({"Scanning for music...", "Buscando música..."})
            : tr({"Reading folder...", "Leyendo carpeta..."}));
    } else if (folderTracksAdded != 0 || !browserMessage.empty()) {
        std::string message;
        if (folderTracksAdded != 0) {
            const auto countLabel = folderTracksAdded == 1
                ? tr({" track added.", " pista añadida."})
                : tr({" tracks added.", " pistas añadidas."});
            message = std::to_string(folderTracksAdded) + countLabel;
        }
        if (!browserMessage.empty()) {
            if (!message.empty()) {
                message += ' ';
            }
            message += browserMessage.get(spanish);
        }
        compactText(message);
    } else if (entries.empty()) {
        compactText(tr({"No folders or supported music files here.",
                        "No hay carpetas ni archivos de música compatibles."}));
    } else if (!directory.empty()) {
        compactText(tr({"Select a file to add it.", "Selecciona un archivo para añadirlo."}));
    }

    if (ImGui::BeginChild("Files", listSize(), ImGuiChildFlags_Borders)) {
        if (resetBrowserScroll) {
            ImGui::SetScrollY(0.0f);
            resetBrowserScroll = false;
        }
        ImGui::BeginDisabled(pendingBrowse.has_value());
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(entries.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& entry = entries[static_cast<std::size_t>(row)];
                const auto name = entry.location.empty() ? entry.label : tr(entry.location);
                const auto label = entry.folder && !directory.empty() ? "> " + name : name;
                const bool added = !entry.folder && trackPaths.count(entry.path) != 0;
                if (pathRow(row, label, pathText(entry.path), added)) {
                    if (entry.folder) {
                        browse(Action::Open, entry.path);
                    } else if (append({entry.path}) != 0) {
                        folderTracksAdded = 0;
                        browserMessage = {{"Added", "Añadido"}, entry.label};
                    } else {
                        folderTracksAdded = 0;
                        browserMessage = {{"Already in the playlist.", "Ya está en la lista."}, {}};
                    }
                }
            }
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
}

void LocalMusic::Impl::browse(MusicBrowser::Action action, fs::path path)
{
    pendingBrowse = action;
    browserMessage = {};
    folderTracksAdded = 0;
    browser.request(action, std::move(path));
}

void LocalMusic::Impl::acceptBrowserResult()
{
    auto result = browser.poll();
    if (!result) {
        return;
    }
    pendingBrowse.reset();
    browserMessage = std::move(result->message);
    if (result->action == MusicBrowser::Action::AddFolder) {
        folderTracksAdded = append(std::move(result->tracks));
        if (folderTracksAdded == 0 && browserMessage.empty()) {
            browserMessage = {{"No new tracks found.", "No se encontraron pistas nuevas."}, {}};
        }
    } else {
        resetBrowserScroll = directory != result->directory;
        directory = std::move(result->directory);
        entries = std::move(result->entries);
    }
}

void LocalMusic::Impl::updateFfmpeg()
{
    auto current = browser.ffmpeg();
    if (ffmpeg.formats != current.formats || ffmpeg.executable != current.executable) {
        ffmpeg = std::move(current);
        playback.setFfmpeg(ffmpeg);
        refreshFormats = true;
    }
    if (refreshFormats && !pendingBrowse) {
        refreshFormats = false;
        if (!directory.empty()) {
            entries.clear();
            browse(MusicBrowser::Action::Open, directory);
        }
    }
}

std::size_t LocalMusic::Impl::append(Playlist paths)
{
    std::shared_ptr<Playlist> updated;
    for (auto& path : paths) {
        const auto format = detail::musicFormat(path);
        const bool available = format == detail::MusicFormat::Native || format == detail::MusicFormat::Ogg
            || ffmpeg.supports(format);
        if (available && trackPaths.insert(path).second) {
            if (!updated) {
                updated = std::make_shared<Playlist>(*playlist);
            }
            updated->push_back(std::move(path));
        }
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
