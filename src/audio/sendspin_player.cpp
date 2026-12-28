// Backstreet Billiards PC port by djultra64.
#include "sendspin_player.h"
#include "sendspin_discovery.h"
#include "sendspin_output.h"
#include "sendspin_store.h"

#include "sendspin/artwork_role.h"
#include "sendspin/client.h"
#include "sendspin/controller_role.h"
#include "sendspin/metadata_role.h"
#include "sendspin/player_role.h"

#define STBI_NO_STDIO
#include "stb_image.h" // implemented in the runtime's window icon code

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <utility>

namespace backstreet::audio {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using detail::networkText;
using detail::SendspinOutput;
using detail::SendspinServer;
using sendspin::SendspinControllerCommand;

enum class Request { Enable, Disable, Pair, Forget, Choose, Use, Retry, Toggle, Previous, Next,
                     Volume, Yield };

} // namespace

// Every library callback arrives on the worker thread, except the audio and the picture decoding.
struct SendspinPlayer::Impl final : sendspin::SendspinClientListener,
                                    sendspin::PlayerRoleListener,
                                    sendspin::MetadataRoleListener,
                                    sendspin::ControllerRoleListener,
                                    sendspin::ArtworkRoleListener,
                                    sendspin::SendspinNetworkProvider {
    // Shared with other threads.
    mutable std::mutex mutex;
    std::condition_variable wake, done;
    std::vector<std::pair<Request, int>> requests;
    Snapshot published;
    std::shared_ptr<const Artwork> decoded;
    bool finished = false;
    std::atomic<std::shared_ptr<SendspinOutput>> output;
    std::atomic<bool> quit{false}, interrupt{false};
    std::atomic<bool> streaming{false}, discard{false};
    std::atomic<std::uint64_t> serial{0};

    // The worker's own.
    const std::filesystem::path settingsFile;
    const std::string version, fixedUrl;
    detail::SendspinSettings settings;
    detail::SendspinKeys keys;
    std::unique_ptr<sendspin::SendspinClient> client;
    std::vector<SendspinServer> servers;
    std::string pending, serverName, code, notice, title, artist, album;
    std::shared_ptr<const Artwork> artwork;
    Clock::time_point lastConnected{}, attemptUntil{}, nextSearch{}, noticeUntil{};
    int misses = 0;
    bool connectedOnce = false, asking = false, approve = false, gate = false, failed = false;
    bool canPlay = false, canPause = false, canStop = false, canPrevious = false, canNext = false;

    Impl(const std::filesystem::path& directory, std::string buildVersion)
        : settingsFile(directory / "music-assistant.ini"),
          version(std::move(buildVersion)),
          fixedUrl([] {
              // Development only: connect to this server and search for none.
              const char* url = std::getenv("BB_SENDSPIN_URL");
              return std::string(url ? url : "");
          }()),
          settings(detail::readSendspinSettings(settingsFile)),
          keys(directory / "music-assistant.keys") {
        publish();
    }

    void post(Request request, int value = 0) {
        {
            std::lock_guard lock(mutex);
            requests.emplace_back(request, value);
            interrupt.store(true);
        }
        wake.notify_one();
    }

    void save() const { detail::writeSendspinSettings(settingsFile, settings); }

    float gain() const {
        return settings.muted ? 0.0f : std::pow(static_cast<float>(settings.volume) / 100, 1.5f);
    }

    void applyVolume() {
        if (auto out = output.load()) out->setGain(gain());
    }

    void startSession() {
        using namespace sendspin;
        SendspinClient::set_log_level(LogLevel::WARN);
        SendspinClientConfig config;
        config.name = "Backstreet Billiards";
        config.product_name = "Backstreet Billiards Recompiled";
        config.manufacturer = "djultra64";
        config.software_version = version;
        config.accept_inbound_connections = false;
        config.pairing_code_out_channels = {SendspinPairingCodeChannel::DISPLAY};
        config.pairing_code_formats = {SendspinPairingCodeFormat::DIGITS};
        client = std::make_unique<SendspinClient>(std::move(config));

        PlayerRoleConfig audio;
        for (const auto codec : {SendspinCodecFormat::FLAC, SendspinCodecFormat::PCM})
            for (const std::uint32_t rate : {48000u, 44100u})
                audio.audio_formats.push_back({codec, 2, rate, 16});
        auto& player = client->add_player(std::move(audio));
        auto created = std::make_shared<SendspinOutput>(
            &SendspinClient::now_us, [&player](std::uint32_t frames, std::int64_t finish) {
                player.notify_audio_played(frames, finish);
            });
        output.store(created);
        created->setGain(gain());
        player.set_listener(this);
        player.set_output_delay_adjustable(true);
        player.update_volume(static_cast<std::uint8_t>(settings.volume));
        player.update_muted(settings.muted);
        client->add_controller().set_listener(this);
        client->add_metadata({.album_artist = false, .artwork_url = false}).set_listener(this);
        ArtworkRoleConfig pictures;
        ImageSlotPreference cover;
        cover.source = SendspinImageSource::ALBUM;
        cover.format = SendspinImageFormat::JPEG;
        cover.width = cover.height = 480;
        cover.max_image_bytes = 512 * 1024;
        pictures.preferred_formats = {cover};
        client->add_artwork(std::move(pictures)).set_listener(this);
        client->set_listener(this);
        client->set_network_provider(this);
        client->set_persistence_provider(&keys);
        failed = !client->start();
        if (failed) {
            say("Could not start the network player.", Clock::time_point::max());
            return;
        }
        // Turning the feature on is the approval: a code appears as soon as the server asks.
        if (std::exchange(approve, false) && !keys.paired()) client->confirm_pairing_window();
    }

    void endSession() {
        if (!client) return;
        auto out = output.load();
        if (out) out->close();
        client->stop();
        client.reset();
        output.store(nullptr);
        streaming.store(false);
        discard.store(false);
        lastConnected = attemptUntil = nextSearch = {};
        misses = 0;
        connectedOnce = gate = false;
        canPlay = canPause = canStop = canPrevious = canNext = false;
        code.clear();
        pending.clear();
        serverName.clear();
        clearTrack();
    }

    void say(const char* text, Clock::time_point until = Clock::now() + 8s) {
        notice = text;
        noticeUntil = until;
    }

    void clearTrack() {
        title.clear();
        artist.clear();
        album.clear();
        artwork.reset();
    }

    void send(SendspinControllerCommand command) {
        if (auto* controller = client ? client->controller() : nullptr)
            controller->send_command({.command = command});
    }

    bool groupPlaying() const {
        return client && client->group_state().playback_state
                             == sendspin::SendspinPlaybackState::PLAYING;
    }

    void connect(const std::string& url) {
        client->connect_to(url);
        attemptUntil = Clock::now() + 10s;
    }

    void handle(Request request, int value) {
        switch (request) {
        case Request::Enable:
            if (!settings.enabled) {
                settings.enabled = approve = true;
                notice.clear();
                save();
            }
            break;
        case Request::Disable:
            settings.enabled = asking = false;
            save();
            endSession();
            notice.clear();
            break;
        case Request::Forget:
            endSession();
            keys.forget();
            settings.server.clear();
            save();
            approve = true;
            say("Pairing forgotten.");
            break;
        case Request::Choose:
            endSession();
            asking = true;
            break;
        case Request::Use:
            if (client && value >= 0 && static_cast<std::size_t>(value) < servers.size()) {
                const auto& server = servers[static_cast<std::size_t>(value)];
                asking = false;
                misses = 0;
                pending = settings.server = server.id;
                serverName = server.name;
                save();
                connect(server.url);
            }
            break;
        case Request::Retry:
            endSession();
            notice.clear();
            break;
        case Request::Pair:
            if (client) client->confirm_pairing_window();
            gate = false;
            break;
        case Request::Toggle:
            if (!groupPlaying()) send(SendspinControllerCommand::PLAY);
            else send(canPause ? SendspinControllerCommand::PAUSE : SendspinControllerCommand::STOP);
            break;
        case Request::Previous: send(SendspinControllerCommand::PREVIOUS); break;
        case Request::Next: send(SendspinControllerCommand::NEXT); break;
        case Request::Volume:
            settings.volume = std::clamp(value, 0, 100);
            settings.muted = false;
            if (auto* player = client ? client->player() : nullptr) {
                player->update_volume(static_cast<std::uint8_t>(settings.volume));
                player->update_muted(false);
            }
            applyVolume();
            save();
            break;
        case Request::Yield:
            if (client && (streaming.load() || groupPlaying())) {
                // Silent at once. The server stops the group when it hears about it.
                discard.store(true);
                streaming.store(false);
                if (auto out = output.load()) out->clear();
                client->leave();
            }
            break;
        }
    }

    // Finds the server and keeps the connection up, backing off while there is none.
    void maintain() {
        const auto now = Clock::now();
        if (client->is_connected()) {
            lastConnected = now;
            connectedOnce = true;
            attemptUntil = {};
            misses = 0;
            if (!pending.empty()) {
                settings.server = std::exchange(pending, {});
                save();
            }
            return;
        }
        // The connection is rebuilt once right after pairing.
        if (connectedOnce && now - lastConnected < 5s) return;
        if (now < attemptUntil || now < nextSearch) return;
        if (!fixedUrl.empty()) {
            connect(fixedUrl);
        } else {
            auto found = detail::discoverSendspinServers(1500ms, interrupt);
            if (interrupt.load()) return;
            servers = std::move(found);
            const auto known = std::find_if(servers.begin(), servers.end(), [&](const auto& s) {
                return s.id == settings.server;
            });
            const bool only = settings.server.empty() && servers.size() == 1;
            if (!asking && (known != servers.end() || only)) {
                const auto& server = only ? servers.front() : *known;
                pending = server.id;
                serverName = server.name;
                connect(server.url);
            }
        }
        misses = std::min(misses + 1, 5);
        nextSearch = std::max(Clock::now(), attemptUntil) + std::chrono::seconds(
            asking ? 5 : std::min(1 << misses, 30));
    }

    State state() const {
        if (!settings.enabled) return State::Off;
        if (failed) return State::Error;
        if (!code.empty()) return State::PairingCode;
        if (gate) return State::PairingRequest;
        const auto now = Clock::now();
        if (client && client->is_connected()) {
            if (!client->is_paired()) return State::Setup;
            if (streaming.load() || groupPlaying()) return State::Playing;
            return title.empty() ? State::Ready : State::Paused;
        }
        // A link that has only just dropped may be back at once, as it is after pairing.
        if (connectedOnce && now - lastConnected < 5s) return State::Connecting;
        // A remembered server that stays away leaves the choice to the player.
        if (!servers.empty() && fixedUrl.empty() && now >= attemptUntil
            && (asking || (settings.server.empty() && servers.size() > 1) || misses >= 3)
            && std::none_of(servers.begin(), servers.end(),
                            [&](const auto& s) { return s.id == settings.server && !asking; }))
            return State::Choosing;
        if (connectedOnce) return State::Lost;
        return now < attemptUntil ? State::Connecting : State::Searching;
    }

    void publish() {
        Snapshot next;
        next.state = state();
        if (client) {
            if (const auto server = client->server_information())
                if (client->is_connected()) serverName = networkText(server->name, 64);
            if (auto* metadata = client->metadata()) {
                next.position = metadata->get_track_progress_ms() / 1000.0;
                next.duration = metadata->get_track_duration_ms() / 1000.0;
            }
        }
        next.server = serverName;
        for (const auto& server : servers) next.servers.push_back(server.name);
        next.code = code;
        if (Clock::now() < noticeUntil) next.notice = notice;
        if (auto out = output.load(); out && out->failed())
            next.notice = "Could not open the audio device.";
        next.title = title;
        next.artist = artist;
        next.album = album;
        next.volume = settings.volume;
        next.muted = settings.muted;
        next.canPlay = canPlay;
        next.canPause = canPause || canStop;
        next.canPrevious = canPrevious;
        next.canNext = canNext;
        next.artwork = artwork;
        std::lock_guard lock(mutex);
        published = std::move(next);
    }

    void run() {
        while (!quit.load()) {
            std::vector<std::pair<Request, int>> batch;
            {
                std::lock_guard lock(mutex);
                batch.swap(requests);
                interrupt.store(quit.load());
            }
            for (const auto& [request, value] : batch) handle(request, value);
            if (settings.enabled) {
                if (!client) startSession();
                if (!failed) {
                    client->loop();
                    maintain();
                }
            }
            publish();
            std::unique_lock lock(mutex);
            const auto ready = [&] { return quit.load() || !requests.empty(); };
            if (settings.enabled) wake.wait_for(lock, 10ms, ready);
            else wake.wait(lock, ready);
        }
        endSession();
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        done.notify_all();
    }

    bool is_network_ready() override { return true; }

    size_t on_audio_output(std::span<const std::uint8_t> pcm, const sendspin::AudioFormat& format,
                           std::uint32_t timeoutMs) override {
        if (discard.load() || format.bits_per_sample != 16) return pcm.size();
        const auto out = output.load();
        return out ? out->write(pcm, format.sample_rate, format.channels, timeoutMs) : 0;
    }
    void on_stream_start() override {
        discard.store(false);
        if (!streaming.exchange(true)) ++serial;
    }
    void on_stream_end() override {
        streaming.store(false);
        if (auto out = output.load()) out->clear();
    }
    void on_volume_changed(std::uint8_t value) override {
        settings.volume = std::min<int>(value, 100);
        applyVolume();
        save();
    }
    void on_mute_changed(bool value) override {
        settings.muted = value;
        applyVolume();
        save();
    }

    void on_track_metadata(const sendspin::TrackMetadata& data) override {
        title = networkText(data.title.value_or(""));
        artist = networkText(data.artist.value_or(""));
        album = networkText(data.album.value_or(""));
    }
    void on_metadata_clear() override {
        title.clear();
        artist.clear();
        album.clear();
    }

    void on_controller_state(const sendspin::ServerStateControllerObject& state) override {
        const auto has = [&](SendspinControllerCommand command) {
            return std::find(state.supported_commands.begin(), state.supported_commands.end(),
                             command) != state.supported_commands.end();
        };
        canPlay = has(SendspinControllerCommand::PLAY);
        canPause = has(SendspinControllerCommand::PAUSE);
        canStop = has(SendspinControllerCommand::STOP);
        canPrevious = has(SendspinControllerCommand::PREVIOUS);
        canNext = has(SendspinControllerCommand::NEXT);
    }
    void on_controller_state_clear() override {
        canPlay = canPause = canStop = canPrevious = canNext = false;
    }

    // Runs on the library's decode thread.
    void on_image_decode(std::uint8_t, const std::uint8_t* data, size_t length,
                         sendspin::SendspinImageFormat) override {
        std::shared_ptr<Artwork> image;
        int width = 0, height = 0, channels = 0;
        const int size = static_cast<int>(length);
        if (length && length <= 512 * 1024
            && stbi_info_from_memory(data, size, &width, &height, &channels) && width > 0
            && height > 0 && width <= 2048 && height <= 2048) {
            if (auto* pixels = stbi_load_from_memory(data, size, &width, &height, &channels, 4)) {
                image = std::make_shared<Artwork>();
                image->width = width;
                image->height = height;
                image->rgba.assign(pixels, pixels + std::size_t{4} * width * height);
                stbi_image_free(pixels);
            }
        }
        std::lock_guard lock(mutex);
        decoded = std::move(image);
    }
    void on_image_display(std::uint8_t, std::uint32_t) override {
        std::lock_guard lock(mutex);
        artwork = decoded;
    }
    void on_image_clear(std::uint8_t) override { artwork.reset(); }

    void on_pairing_attempt(std::string_view) override { notice.clear(); }
    void on_open_pairing_window() override { gate = true; }
    void on_close_pairing_window() override { gate = false; }
    void on_pairing_code(std::string_view value, sendspin::SendspinPairingCodeFormat) override {
        code = networkText(value, 12);
    }
    void on_clear_pairing_code() override { code.clear(); }
    void on_paired(std::string_view) override { notice.clear(); }
    void on_pairing_aborted(std::string_view, sendspin::SendspinPairAbortReason) override {
        say("Pairing did not finish. Start it again on the server.");
    }
};

SendspinPlayer::SendspinPlayer(std::filesystem::path settingsDirectory, std::string version)
    : impl_(std::make_shared<Impl>(settingsDirectory, std::move(version))),
      worker_([impl = impl_] { impl->run(); })
{
}

SendspinPlayer::~SendspinPlayer() {
    impl_->quit.store(true);
    impl_->interrupt.store(true);
    {
        std::lock_guard lock(impl_->mutex);
    }
    impl_->wake.notify_one();
    // SDL audio may shut down right after this. Silence the device before anything can block.
    if (auto out = impl_->output.load()) out->close();
    std::unique_lock lock(impl_->mutex);
    const bool stopped = impl_->done.wait_for(lock, 1500ms, [&] { return impl_->finished; });
    lock.unlock();
    // A connection attempt the server never answered can hold the library for half a minute.
    // Leave that thread behind rather than the player. It keeps its own state alive.
    if (stopped) worker_.join();
    else worker_.detach();
}

SendspinPlayer::Snapshot SendspinPlayer::snapshot() const {
    Snapshot result;
    {
        std::lock_guard lock(impl_->mutex);
        result = impl_->published;
    }
    if (auto out = impl_->output.load()) out->levels(result.leftLevel, result.rightLevel);
    return result;
}

void SendspinPlayer::setEnabled(bool enabled) {
    impl_->post(enabled ? Request::Enable : Request::Disable);
}
void SendspinPlayer::allowPairing() { impl_->post(Request::Pair); }
void SendspinPlayer::forgetPairing() { impl_->post(Request::Forget); }
void SendspinPlayer::chooseServer() { impl_->post(Request::Choose); }
void SendspinPlayer::useServer(std::size_t index) {
    impl_->post(Request::Use, static_cast<int>(index));
}
void SendspinPlayer::retry() { impl_->post(Request::Retry); }
void SendspinPlayer::playPause() { impl_->post(Request::Toggle); }
void SendspinPlayer::previous() { impl_->post(Request::Previous); }
void SendspinPlayer::next() { impl_->post(Request::Next); }
void SendspinPlayer::setVolume(int value) { impl_->post(Request::Volume, value); }
void SendspinPlayer::yield() { impl_->post(Request::Yield); }

std::uint64_t SendspinPlayer::streamSerial() const noexcept { return impl_->serial.load(); }
bool SendspinPlayer::streaming() const noexcept { return impl_->streaming.load(); }
bool SendspinPlayer::isPlaying() const noexcept {
    const auto out = impl_->output.load();
    return out && out->audible();
}

} // namespace backstreet::audio
