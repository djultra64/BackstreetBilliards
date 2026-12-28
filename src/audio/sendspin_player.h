// Backstreet Billiards PC port by djultra64.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace backstreet::audio {

// The game as a Sendspin speaker, for example in Music Assistant. It dials the server it finds on
// the local network and listens on no port. All network and protocol work runs on its own thread:
// every call here returns at once. Nothing touches the network while it is off.
class SendspinPlayer final {
public:
    enum class State {
        Off,
        Searching,
        Choosing, // several servers answered
        Connecting,
        Lost,     // the server went away, still trying
        Setup,    // connected, waiting to be paired
        PairingRequest,
        PairingCode,
        Ready,
        Playing,
        Paused,
        Error
    };

    struct Artwork {
        int width = 0, height = 0;
        std::vector<std::uint8_t> rgba;
    };

    // Text has been checked and shortened. It is safe to draw.
    struct Snapshot {
        State state = State::Off;
        std::string server;
        std::vector<std::string> servers;
        std::string code, notice;
        std::string title, artist, album;
        double position = 0, duration = 0; // seconds
        int volume = 100;
        bool muted = false;
        bool canPlay = false, canPause = false, canPrevious = false, canNext = false;
        float leftLevel = 0, rightLevel = 0;
        std::shared_ptr<const Artwork> artwork;
    };

    // Create after SDL audio initialization. Reconnects at once when it was left on.
    SendspinPlayer(std::filesystem::path settingsDirectory, std::string version);
    // Closes the audio device and returns quickly, even with a server that does not answer.
    ~SendspinPlayer();

    SendspinPlayer(const SendspinPlayer&) = delete;
    SendspinPlayer& operator=(const SendspinPlayer&) = delete;

    Snapshot snapshot() const;
    void setEnabled(bool enabled);
    void allowPairing(); // the player's approval to show a pairing code
    void forgetPairing();
    void chooseServer(); // search again and ask
    void useServer(std::size_t index); // into Snapshot::servers
    void retry();
    void playPause();
    void previous();
    void next();
    void setVolume(int value);
    void yield(); // something else is playing now: leave the server's group

    // Advances each time the server starts sending audio.
    std::uint64_t streamSerial() const noexcept;
    bool streaming() const noexcept;
    // Safe to poll on the game audio thread. True while its audio reaches the device.
    bool isPlaying() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
    std::thread worker_;
};

} // namespace backstreet::audio
