// Backstreet Billiards PC port by djultra64
#include "bridge.hpp"
#include "paths.hpp"
#include "game_hud.hpp"
#include "canvas.hpp"
#include "music_screen.hpp"
#include "frontend_hud.hpp"
#include "story_hud.hpp"
#include "story_sides.hpp"
#include "audio/local_music.h"
#include "audio/sendspin_player.h"
#include "input/input_detail.hpp"
#include "input/hud_font.hpp"
#include "wide/bb_wide.h"
#include "video/cadence.h"
#include "native/display_options.hpp"

#include "psx_menu_host.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace billiards::port {
namespace {
namespace fs = std::filesystem;
using backstreet::audio::LocalMusic;
using backstreet::audio::SendspinPlayer;
using input::Action;
using input::actionBit;

enum class Page { Closed, Display, Controls, Music, Quit, Restart };

struct Display {
    bool ultra = false;
    bool fullscreen = false;
    int scale = 0;
    int filter = 2;
    int smoothing = 2;
    int rate = BB_CADENCE_AUTO;
    StorySides sides = StorySides::Extended;
    bool operator==(const Display&) const = default;
};

// ImGui belongs to this session. Keep any launcher context separate.
struct Context {
    ImGuiContext *previous = ImGui::GetCurrentContext();
    explicit Context(ImGuiContext *next) { ImGui::SetCurrentContext(next); }
    ~Context() { ImGui::SetCurrentContext(previous); }
};

using native::Option;
using native::resolutionOptions;
using native::filterOptions;
using native::smoothingOptions;
constexpr std::array screens{
    Option{"16:9", "Wide  (16:9)"},
    Option{"21:9", "Ultrawide  (21:9)"}
};
constexpr std::array storyPictures{
    Option{"extended", "Extended"}, Option{"pool-hall", "Pool hall frame"}
};
constexpr std::array rates{
    Option{"original", "Game clock"}, Option{"auto", "Match display"},
    Option{"120", "120 Hz"}, Option{"uncapped", "Unlimited"}
};

const ImVec4 accent{0.97f,0.24f,0.21f,1};
const ImVec4 dark{0.015f,0.015f,0.020f,0.985f};
const ImVec4 muted{0.68f,0.67f,0.66f,1};
const ImVec4 selected{0.38f,0.060f,0.065f,1};

ImGuiStyle theme() {
    ImGuiStyle s;
    ImGui::StyleColorsDark(&s);
    s.WindowPadding = {24,19};
    s.ItemSpacing = {12,9};
    s.FramePadding = {12,7};
    s.FrameRounding = 2;
    s.ScrollbarSize = 12;
    s.ScrollbarRounding = 2;
    s.WindowBorderSize = 1;
    s.ChildBorderSize = 0;
    s.CellPadding = {4,4};
    auto *c = s.Colors;
    c[ImGuiCol_Text] = {1,1,1,1};
    c[ImGuiCol_TextDisabled] = muted;
    c[ImGuiCol_WindowBg] = dark;
    c[ImGuiCol_PopupBg] = {0.08f,0.08f,0.085f,1};
    c[ImGuiCol_Border] = {0.71f,0.70f,0.70f,1};
    c[ImGuiCol_Separator] = {0.28f,0.27f,0.27f,1};
    c[ImGuiCol_Button] = c[ImGuiCol_FrameBg] = {0.136f,0.132f,0.133f,1};
    c[ImGuiCol_Header] = selected;
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = dark;
    c[ImGuiCol_TitleBgActive] = selected;
    c[ImGuiCol_ModalWindowDimBg] = {0,0,0,0.75f};
    c[ImGuiCol_ScrollbarBg] = dark;
    c[ImGuiCol_ScrollbarGrab] = {0.43f,0.42f,0.43f,1};
    c[ImGuiCol_ScrollbarGrabHovered] = muted;
    c[ImGuiCol_ScrollbarGrabActive] = accent;
    c[ImGuiCol_TableHeaderBg] = c[ImGuiCol_Button];
    c[ImGuiCol_TableBorderStrong] = c[ImGuiCol_TableBorderLight] = c[ImGuiCol_Separator];
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered] =
        c[ImGuiCol_HeaderHovered] = {0.32f,0.29f,0.29f,1};
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] =
        c[ImGuiCol_HeaderActive] = {0.54f,0.09f,0.08f,1};
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_NavCursor] = accent;
    c[ImGuiCol_SliderGrabActive] = c[ImGuiCol_Text];
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = c[ImGuiCol_Button];
    c[ImGuiCol_TabHovered] = c[ImGuiCol_ButtonHovered];
    c[ImGuiCol_TabSelected] = c[ImGuiCol_TabDimmedSelected] = selected;
    c[ImGuiCol_TabSelectedOverline] = c[ImGuiCol_TabDimmedSelectedOverline] = accent;
    return s;
}

// SDL events are processed by the main thread. The OpenGL context moves
// to the rendering thread when high refresh is enabled. Neither can enter
// this ImGui context while the other is modifying it.
std::mutex menuLock;

fs::path ffmpegPath() {
    const char *base = SDL_GetBasePath();
    std::error_code ec;
    if (base) {
#ifdef _WIN32
        auto local = pathFromUtf8(base) / "tools" / "ffmpeg.exe";
#else
        auto local = pathFromUtf8(base) / "tools" / "ffmpeg";
#endif
        if (fs::is_regular_file(local, ec)) return local;
    }
#if defined(__linux__)
    if (fs::is_regular_file("/usr/bin/ffmpeg", ec)) return "/usr/bin/ffmpeg";
#endif
    return {};
}

class Menu {
    const PsxMenuHost *host = nullptr;
    ImGuiContext *context = nullptr;
    bool hadCursor = false;
    Uint64 lastFrame = 0;
    std::shared_ptr<LocalMusic> music;
    std::shared_ptr<SendspinPlayer> speaker;
    std::uint64_t speakerSerial = 0;
    bool speakerOwns = false, localActive = false;
    MusicScreen musicScreen;
    Page page = Page::Closed;
    Page pending = Page::Closed;
    Display saved, draft;
    bool restart = false;
    bool chordHeld = false;
    bool back = false;
    bool focusFirst = false;
    bool confirm = false;
    bool error = false;
    float unit = 1;
    Uint64 hintUntil = 0;
    int fontHeight = 0;
    input::ActionMask previous = 0;

    // One source of music at a time: whichever started last silences the other.
    void arbitrateMusic() {
        using Phase = backstreet::audio::detail::Playback::Phase;
        const auto phase = music ? music->status().phase : Phase::Stopped;
        const bool local = phase==Phase::Opening || phase==Phase::Playing;
        const auto serial = speaker->streamSerial();
        if (serial != speakerSerial) {
            speakerSerial = serial;
            speakerOwns = true;
        } else if (local && !localActive) {
            speakerOwns = false;
            speaker->yield();
        }
        localActive = local;
        if (speakerOwns && phase==Phase::Playing && speaker->streaming()) music->pause();
    }

    std::string setting(const char *key) const {
        char value[96]{};
        return host->setting_get(key, value, sizeof value) ? value : "";
    }
    void load() {
        saved.ultra = bb_wide_is_ultrawide() != 0;
        saved.rate = static_cast<int>(bb_cadence_get());
        const auto full = setting("video.fullscreen");
        saved.fullscreen = full == "1" || full == "2";
        const auto quality = native::tableOptions();
        saved.scale = quality.resolution;
        saved.filter = quality.filter;
        saved.smoothing = quality.smoothing;
        saved.sides = storySides();
        draft = saved;
    }

    bool apply() {
        error = false;
        if (page == Page::Controls) {
            input::detail::applyControlsEdits();
            return !(error = input::controlsDirty());
        }
        if (page != Page::Display) return true;
        if (draft.fullscreen != saved.fullscreen) {
            const int result = host->setting_set("video.fullscreen",draft.fullscreen ? "1" : "0");
            if (result == PSX_MENU_SETTING_REFUSED) error = true;
            else {
                saved.fullscreen = draft.fullscreen;
                restart |= result == PSX_MENU_SETTING_AT_RESTART;
            }
        }
        auto update = [&](const char* name,int& current,int next,const auto& values) {
            if (current == next) return;
            restart |= !host->mod_set("bb.high-refresh","high-refresh",name,values[next].value);
            current = next;
        };
        update("resolution",saved.scale,draft.scale,resolutionOptions);
        update("filter",saved.filter,draft.filter,filterOptions);
        update("smoothing",saved.smoothing,draft.smoothing,smoothingOptions);
        update("cadence",saved.rate,draft.rate,rates);
        if (draft.ultra != saved.ultra) {
            // Committed in host_pause_service on the main thread, before unpausing.
            restart |= !host->mod_set("bb.native-widescreen", "widescreen", "view",
                                      screens[draft.ultra].value);
            saved.ultra = draft.ultra;
        }
        if (draft.sides != saved.sides) {
            restart |= !host->mod_set("bb.native-widescreen", "widescreen", "story-picture",
                                      storyPictures[static_cast<size_t>(draft.sides)].value);
            saved.sides = draft.sides;
        }
        return !error;
    }

    bool dirty() const {
        return page == Page::Controls ? input::controlsDirty()
                                     : page == Page::Display && !(draft == saved);
    }
    void show(Page target) {
        if (target == page) return;
        if (page == Page::Controls && !input::closeControlsEditor()) return;
        if (page == Page::Closed) {
            previous = input::menuActionsDown();
            hintUntil = 0;
            host->set_paused(1);
            input::setOrbitUiCaptured(true);
            psx_host_set_ui_capture(1);
            load();
        }
        // Leaving the page ends the preview of an unsaved choice.
        if (page == Page::Display) setStorySides(saved.sides);
        confirm = error = back = false;
        focusFirst = true;
        if (target == Page::Quit || target == Page::Restart) {
            host->request_exit(target == Page::Quit ? PSX_MENU_EXIT_QUIT : PSX_MENU_EXIT_RELAUNCH);
            target = Page::Closed;
        }
        page = target;
        if (page == Page::Closed) {
            input::setOrbitUiCaptured(false);
            host->set_paused(0);
            // The next main-thread service restores the cursor state.
        }
        if (page == Page::Music && !music) {
            music = std::make_shared<LocalMusic>();
            music->setFfmpegExecutable(ffmpegPath());
            connectMusic(music);
        }
        if (page==Page::Music) musicScreen.enter(input::menuActionsDown());
    }
    void request(Page target) {
        if (page == target) return;
        if (page == Page::Controls && input::controlsCaptureActive()) {
            input::detail::cancelCapture();
            return;
        }
        if (dirty()) {
            pending = target;
            confirm = true;
        } else show(target);
    }
    void confirmEdits() {
        if (confirm) {
            ImGui::OpenPopup("###pending");
            confirm = false;
        }
        const auto center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, {0.5f, 0.5f});
        if (ImGui::BeginPopupModal("Unsaved changes###pending",
                                  nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Apply your changes before leaving?");
            if (primary("Apply") && apply()) {
                ImGui::CloseCurrentPopup();
                show(pending);
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard")) {
                if (page == Page::Controls) input::discardControlsEdits();
                draft = saved;
                ImGui::CloseCurrentPopup();
                show(pending);
            }
            ImGui::SameLine();
            if (ImGui::Button("Keep editing") || back)
                ImGui::CloseCurrentPopup();
            back = false;
            if (error) failure();
            ImGui::EndPopup();
        }
    }
    void failure() const {
        ImGui::TextColored({1, 0.63f, 0.56f, 1}, "%s",
                           "Some settings could not be saved.");
    }
    bool primary(const char *name) const {
        ImGui::PushStyleColor(ImGuiCol_Button,selected);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(0.61f,0.09f,0.07f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(0.74f,0.13f,0.12f,1));
        const bool clicked = ImGui::Button(name);
        ImGui::PopStyleColor(3);
        return clicked;
    }
    template <size_t N, typename T>
    void select(const char *name, const std::array<Option, N>& options, T& value) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(name);
        ImGui::TableNextColumn();
        ImGui::PushID(name);
        ImGui::SetNextItemWidth(-1);
        if (focusFirst) { ImGui::SetKeyboardFocusHere(); focusFirst = false; }
        // All choices fit on the target handheld display. Let ImGui shrink
        // and scroll the popup on a smaller window.
        if (ImGui::BeginCombo("##choice", options[static_cast<size_t>(value)].label,
                              ImGuiComboFlags_HeightLarge)) {
            for (size_t i = 0; i < N; ++i) {
                const bool active = static_cast<size_t>(value) == i;
                if (ImGui::Selectable(options[i].label, active)) value = static_cast<T>(i);
                if (active) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    void drawDisplay() {
        if (ImGui::BeginTable("##display", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
            select("View", screens, draft.ultra);
            select("Story picture", storyPictures, draft.sides);
            setStorySides(draft.sides);
            static constexpr std::array modes{
                Option{"0", "Windowed"}, Option{"1", "Borderless fullscreen"}
            };
            select("Window", modes, draft.fullscreen);
            select("Internal resolution", resolutionOptions, draft.scale);
            select("Frame rate", rates, draft.rate);
            select("Texture filter", filterOptions, draft.filter);
            select("Edge smoothing", smoothingOptions, draft.smoothing);
            ImGui::EndTable();
        }
        ImGui::Spacing();
        ImGui::TextColored(muted, "%s", "Native 3D table   /   Original shot timing");
        if (error) failure();
    }
    void drawPanel(ImVec2 size) {
        const float w = std::min(size.x - 28 * unit, 862 * unit);
        const float h = std::min(size.y - 24 * unit, 626 * unit);
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, size, IM_COL32(0,0,0,167));
        ImGui::SetNextWindowSize({w, h});
        ImGui::SetNextWindowPos({size.x/2, size.y/2}, ImGuiCond_Always, {0.5f,0.5f});
        ImGui::Begin("##bb", nullptr, ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
        const ImVec2 anchor = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        const char* title = "PC OPTIONS";
        hud::draw(*draw,{anchor.x,anchor.y+unit},title,33*unit,IM_COL32_WHITE,
                  false,hud::Face::Display,0.67f);
        ImGui::Dummy({hud::measure(title,33*unit,hud::Face::Display)*0.67f,39*unit});
        ImGui::SameLine();
        const char *credit = "v" BB_VERSION "   /   djultra64";
        const float right = ImGui::GetWindowContentRegionMax().x;
        float creditX = right - ImGui::CalcTextSize(credit).x;
        if (creditX > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(creditX);
            ImGui::TextColored(muted, "%s", credit);
        } else ImGui::NewLine();
        ImGui::Spacing();
        {
            auto tab = [&](Page dest, const char *text) {
                const bool active = page == dest;
                ImGui::PushStyleColor(ImGuiCol_Text,active ? ImVec4(1,1,1,1) : muted);
                ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(0,0,0,0));
                if (ImGui::Button(text,{143*unit,0})) request(dest);
                ImGui::PopStyleColor(2);
                if (active) {
                    const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                    const float half = (ImGui::CalcTextSize(text).x+24*unit)*0.5f;
                    const float x = (a.x+b.x)*0.5f;
                    draw->AddRectFilled({x-half,b.y-4*unit},{x+half,b.y},IM_COL32(209,8,8,255));
                }
            };
            tab(Page::Display, "DISPLAY");
            ImGui::SameLine();
            tab(Page::Controls, "CONTROLS");
            ImGui::SameLine();
            const auto *text = "Quit Game";
            ImGui::SetCursorPosX(right - ImGui::CalcTextSize(text).x - 2*ImGui::GetStyle().FramePadding.x);
            if (ImGui::Button(text)) request(Page::Quit);
        }
        ImGui::Separator();
        const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y*2;
        if (ImGui::BeginChild("##body", {0, -footer})) {
            switch (page) {
            case Page::Controls: input::drawControlsEditor(); break;
            case Page::Display: drawDisplay(); break;
            default: break;
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        if (primary("Resume")) request(Page::Closed);
        if (page == Page::Controls) {
            ImGui::SameLine();
            input::drawControlsFooter();
        } else if (page == Page::Display) {
            ImGui::SameLine();
            ImGui::BeginDisabled(!dirty());
            if (ImGui::Button("Apply")) apply();
            ImGui::EndDisabled();
            if (restart) {
                ImGui::SameLine();
                const auto *text = "Restart to apply";
                if (ImGui::Button(text)) request(Page::Restart);
            }
        }
        if (w > 670*unit && !restart) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(right - 255*unit);
            input::drawMenuPrompt(Action::Confirm, "Select");
            ImGui::SameLine();
            input::drawMenuPrompt(Action::Cancel, "Back");
        }
        confirmEdits();
        ImGui::End();
    }

    void drawHud(ImVec2 size) {
        if (bb_first_load_active()) {
            // Keep the accelerated movie and fades off screen. This overlay
            // never holds the game once the actual title accepts Start.
            const ui::Canvas c(*ImGui::GetForegroundDrawList(),size,bb_wide_aspect(size.x/size.y));
            c.d.AddRectFilled({0,0},size,IM_COL32_BLACK);
            const float x = c.w-96;
            c.text(x,597,"NOW LOADING",22,IM_COL32_WHITE,1,ui::Face::Menu);
            const float phase = (SDL_GetTicks()%900)/900.f;
            const float bar = c.width("NOW LOADING",22,ui::Face::Menu);
            c.line(x-bar,621,x,621,IM_COL32(111,22,17,255),2);
            const float u = x-bar+(bar-32)*(.5f-.5f*std::cos(phase*6.2831853f));
            c.line(u,621,u+32,621,IM_COL32(234,32,22,255),3);
            return;
        }
        // The original labels are centred inside the *rendered* view. Ultra
        // on a 16:9 panel also has black bars above and below the table.
        const float aspect = input::detail::presentingTable()
            ? bb_wide_aspect(size.x / size.y) : 4.f / 3.f;
        const float half = std::min(size.x / aspect, size.y) * 2.f / 3.f;
        const float cy = size.y * 0.5f;
        const float cx = size.x * 0.5f;
        auto *draw = ImGui::GetForegroundDrawList();
        if (drawGameHud(*draw,size) || drawFrontend(*draw,size)) return;
        drawStorySides(*ImGui::GetBackgroundDrawList(),size);
        if (drawStory(*draw,size)) return;
        input::drawGameplayPrompts(*draw, {cx-half, cy-0.75f*half}, {cx+half, cy+0.75f*half});
        if (SDL_GetTicks() < hintUntil) {
            const std::string shortcut = input::menuShortcut() + "  Settings";
            const float cap = 17 * unit;
            const float width = hud::measure(shortcut.c_str(), cap);
            hud::draw(*draw, {size.x - width - 23*unit, 20*unit}, shortcut.c_str(),
                      cap, IM_COL32(248, 248, 248, 255));
        }
    }

    void fonts(float scale) {
        const int px = std::max(12, int(18*scale+0.5f));
        if (fontHeight == px) return;
        fontHeight = px;
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        auto *atlas = ImGui::GetIO().Fonts;
        atlas->Clear();
        hud::build(*atlas,float(px));
        ImGui_ImplOpenGL3_CreateFontsTexture();
    }

public:
    bool visible() const { return page != Page::Closed; }
    void toggle(bool open) { request(open ? Page::Display : Page::Closed); }
    int attach(SDL_Window *sdl, void *gl, const PsxMenuHost *services) {
        if (!sdl || !gl || !services || services->abi_version != PSX_MENU_ABI_VERSION) return 0;
        host = services;
        hadCursor = SDL_CursorVisible();
        auto *old = ImGui::GetCurrentContext();
        context = ImGui::CreateContext();
        ImGui::SetCurrentContext(context);
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad |
                         ImGuiConfigFlags_NoMouseCursorChange;
        bool sdlOk = ImGui_ImplSDL3_InitForOpenGL(sdl, gl);
        if (!sdlOk || !ImGui_ImplOpenGL3_Init("#version 330 core")) {
            if (sdlOk) ImGui_ImplSDL3_Shutdown();
            ImGui::DestroyContext(context);
            context = nullptr;
            ImGui::SetCurrentContext(old);
            std::fprintf(stderr, "Backstreet Billiards: menu initialization failed. %s\n", SDL_GetError());
            return 0;
        }
        ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
        ImGui::SetCurrentContext(old);
        load();
        // Created now so that a speaker left on is back as soon as the game starts.
        char *preferences = SDL_GetPrefPath("djultra64", "Backstreet Billiards");
        speaker = std::make_shared<SendspinPlayer>(
            preferences ? pathFromUtf8(preferences) : fs::path(), BB_VERSION);
        SDL_free(preferences);
        connectSpeaker(speaker);
        hintUntil = SDL_GetTicks() + 5500;
        clearScenePrompts();
        return 1;
    }
    void detach() {
        input::setOrbitUiCaptured(false);
        connectSpeaker({});
        speaker.reset();
        connectMusic({});
        music.reset();
        auto *old = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(context);
        closeFrontend();
        closeStoryHud();
        closeMusicCover();
        closeStorySides();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext(context);
        ImGui::SetCurrentContext(old == context ? nullptr : old);
        *this = {};
    }
    int event(const SDL_Event& e) {
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return 0;
        Context ctx(context);
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
            (e.key.key == SDLK_F10 || (e.key.key == SDLK_L && (e.key.mod & SDL_KMOD_CTRL)))) {
            toggle(!visible());
            return 1;
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            const bool chord = bb_input_menu_chord() > 0;
            const bool pressed = chord && !chordHeld;
            chordHeld = chord;
            if (pressed) { toggle(!visible()); return 1; }
        }
        if (!visible()) {
            if (e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                e.type == SDL_EVENT_WINDOW_FOCUS_LOST) ImGui_ImplSDL3_ProcessEvent(&e);
            return 0;
        }
        ImGui_ImplSDL3_ProcessEvent(&e);
        if (page==Page::Music) musicScreen.observe(input::menuActionsDown());
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !e.key.repeat) back = true;
        return (e.type >= SDL_EVENT_KEY_DOWN && e.type <= SDL_EVENT_KEYMAP_CHANGED)
            || (e.type >= SDL_EVENT_MOUSE_MOTION && e.type <= SDL_EVENT_MOUSE_WHEEL)
            || (e.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && e.type <= SDL_EVENT_GAMEPAD_BUTTON_UP);
    }
    void service() {
        if (!context) return;
        Context ctx(context);
        arbitrateMusic();
        if (takeMusicRequest()) show(Page::Music);
        if (visible()) {
            ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
            ImGui_ImplSDL3_NewFrame();
            input::feedMenuNavigation(page!=Page::Music);
        } else {
            if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange)) {
                if (!hadCursor) SDL_HideCursor();
                ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
                input::feedMenuNavigation(false);
            }
        }
    }
    void draw(int w, int h) {
        if (w <= 0 || h <= 0) return;
        Context ctx(context);
        auto& io = ImGui::GetIO();
        const auto now = SDL_GetTicksNS();
        io.DeltaTime = lastFrame && now > lastFrame
            ? std::min(0.10f, float(now - lastFrame) * 1.0e-9f) : 1.0f / 60.f;
        lastFrame = now;
        if (!visible() || io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0) {
            io.DisplaySize = ImVec2(float(w), float(h));
            io.DisplayFramebufferScale = {1,1};
        }
        const ImVec2 size = io.DisplaySize;
        unit = std::clamp(std::min(size.x/1000.f, size.y/710.f), 0.69f, 2.7f);
        ImGui::GetStyle() = theme();
        ImGui::GetStyle().ScaleAllSizes(unit);
        fonts(unit);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        if (page==Page::Music && music) {
            if (musicScreen.draw(*music,*speaker,*ImGui::GetForegroundDrawList(),size,back))
                request(Page::Closed);
            back = false;
        } else if (visible()) {
            auto* under = ImGui::GetBackgroundDrawList();
            if (!drawFrontend(*under,size)) {
                drawStorySides(*under,size);
                drawStory(*under,size);
            }
            const auto current = input::menuActionsDown();
            if ((current & ~previous) & actionBit(Action::Cancel)) back = true;
            previous = current;
            if (back && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
                request(Page::Closed);
                back = false;
            }
            if (visible()) drawPanel(size);
            back = false;
        } else drawHud(size);
        ImGui::Render();
        if (ImGui::GetDrawData()->TotalVtxCount)
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
};

Menu menu;
const PsxMenuProvider provider {
    PSX_MENU_ABI_VERSION, "Backstreet Billiards", &menu,
    [](void*, void *w, void *gl, const PsxMenuHost *host) {
        return menu.attach(static_cast<SDL_Window*>(w), gl, host);
    },
    [](void*, const void *event) { std::lock_guard lock(menuLock); return menu.event(*static_cast<const SDL_Event*>(event)); },
    [](void*) -> int { std::lock_guard lock(menuLock); return menu.visible(); },
    [](void*, int open) { std::lock_guard lock(menuLock); menu.toggle(open != 0); },
    [](void*, int w, int h) { std::lock_guard lock(menuLock); menu.draw(w, h); },
    [](void*) { menu.detach(); }
};
} // namespace
} // namespace billiards::port

void bb_install_port_menu() {
    psx_menu_set_provider(&billiards::port::provider);
}

void bb_menu_service() {
    std::lock_guard lock(billiards::port::menuLock);
    billiards::port::menu.service();
}
