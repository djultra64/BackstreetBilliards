// Backstreet Billiards PC port by djultra64.
#pragma once

#include "audio/local_music.h"
#include "input/input.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace billiards::port {

// The host keeps this view between visits. The music worker keeps playing
// when the user leaves the screen. No widget ever owns the controller focus.
class MusicScreen {
    using Music = backstreet::audio::LocalMusic;
    using Path = std::filesystem::path;
    using Mask = input::ActionMask;
    using Action = input::Action;
    // Reuse the game's logical controls. The same aliases choose the
    // glyphs, so a remap or a change of active pad also updates the hints.
    static constexpr Action openOrPlay = Action::Confirm, goBack = Action::Cancel;
    static constexpr Action addOrStop = Action::CueContact, more = Action::CueAngle;
    static constexpr Action prevView = Action::ZoomIn, nextView = Action::ZoomOut;
    static constexpr Action prevTrack = Action::BallNumbers, nextTrack = Action::FreeCamera;
    static constexpr Action playPause = Action::Start, exitMusic = Action::TopView;
    enum class Popup { None, Options, AddFolder, Clear };
    enum class Option { Locations, Parent, Add, Refresh, Stop, Clear, Exit };
    struct Cursor {
        int index = 0, first = 0;
        void move(int delta, int count, bool wrap);
        void keepVisible(int count);
    };
    struct Place { Path directory, file; Cursor cursor; };
    static constexpr int visibleRows = 7;
    bool queue = false;
    Cursor files, tracks;
    std::vector<Place> history;
    std::optional<Place> restore;
    Path focusedFile, folderToAdd;
    bool opening = false;
    std::uint64_t revision = 0;
    Popup popup = Popup::None;
    std::vector<Option> options;
    int choice = 0;
    Mask held = 0, pressed = 0, blocked = 0;
    double repeatAt = 0, repeatStart = 0, focusTime = 0, messageUntil = 0;
    Mask repeatKey = 0;
    float leftLevel = 0, rightLevel = 0;
    std::string message;
    bool closing = false;

    Cursor& cursor() { return queue ? tracks : files; }
    int count(const Music& m) const;
    void update(Music& m);
    void navigate(Music& m, const Path& to);
    void previousFolder(Music& m);
    void changeTab(Music& m, bool playlist);
    void move(Music& m, int delta, bool wrap);
    void openOptions(const Music& m);
    void choose(Music& m);
    void extra(Music& m);
    void cancel(Music& m);
    void command(Music& m, Action action, bool repeated = false);
    const char* optionName(Option option) const;

public:
    void enter(Mask down);
    void observe(Mask down);
    // Return true to leave the browser and resume the game's pause menu.
    bool draw(Music& m, ImDrawList& list, ImVec2 size, bool escape);
};
} // namespace billiards::port
