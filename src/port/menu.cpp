// Backstreet Billiards PC port by djultra64
#include "bridge.hpp"
#include "preferences.hpp"
#include "game_hud.hpp"
#include "canvas.hpp"
#include "music_screen.hpp"
#include "frontend_hud.hpp"
#include "story_hud.hpp"
#include "story_sides.hpp"
#include "game_menus.hpp"
#include "language.hpp"
#include "native/menu_frame.hpp"
#include "audio/local_music.h"
#include "audio/sendspin_player.h"
#include "input/input_detail.hpp"
#include "input/hud_font.hpp"
#include "wide/bb_wide.h"

#include "psx_menu_host.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

namespace billiards::port {
namespace {
namespace fs = std::filesystem;
using backstreet::audio::LocalMusic;
using backstreet::audio::SendspinPlayer;
using input::Action;
using input::actionBit;
using i18n::tr;

enum class Page { Closed, Controls, Music };

// ImGui belongs to this session. Keep any launcher context separate.
struct Context {
    ImGuiContext *previous = ImGui::GetCurrentContext();
    explicit Context(ImGuiContext *next) { ImGui::SetCurrentContext(next); }
    ~Context() { ImGui::SetCurrentContext(previous); }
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
    GameMenus menus;
    Page page = Page::Closed;
    Page pending = Page::Closed;
    bool back = false;
    bool confirm = false;
    float unit = 1;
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

    // False when the controls could not be saved.
    bool apply() {
        input::detail::applyControlsEdits();
        return !input::controlsDirty();
    }
    void show(Page target) {
        if (target == page) return;
        if (page == Page::Controls && !input::closeControlsEditor()) return;
        if (page == Page::Closed) {
            previous = input::menuActionsDown();
            input::setOrbitUiCaptured(true);
            psx_host_set_ui_capture(1);
        }
        confirm = back = false;
        // Only Music Select holds the game. The next service restores the cursor.
        host->set_paused(target == Page::Music);
        page = target;
        if (page == Page::Closed) input::setOrbitUiCaptured(false);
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
        if (page == Page::Controls && input::controlsDirty()) {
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
        const std::string title = std::string(tr("Unsaved changes")) + "###pending";
        if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(tr("Apply your changes before leaving?"));
            if (primary(tr("Apply")) && apply()) {
                ImGui::CloseCurrentPopup();
                show(pending);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Discard"))) {
                input::discardControlsEdits();
                ImGui::CloseCurrentPopup();
                show(pending);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Keep editing")) || back)
                ImGui::CloseCurrentPopup();
            back = false;
            ImGui::EndPopup();
        }
    }
    bool primary(const char *name) const {
        ImGui::PushStyleColor(ImGuiCol_Button,selected);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(0.61f,0.09f,0.07f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(0.74f,0.13f,0.12f,1));
        const bool clicked = ImGui::Button(name);
        ImGui::PopStyleColor(3);
        return clicked;
    }
    void soundControls(input::ActionMask pressed) const {
        constexpr auto directions = actionBit(Action::Up) | actionBit(Action::Down) |
                                    actionBit(Action::Left) | actionBit(Action::Right);
        using Sound = native::MenuSound;
        if (pressed & actionBit(Action::Cancel)) native::playMenuSound(Sound::Back);
        else if (pressed & actionBit(Action::Confirm)) native::playMenuSound(Sound::Confirm);
        else if (pressed & directions) native::playMenuSound(Sound::Move);
    }
    // The bindings editor, over the street of the game's menus.
    void drawControls(ImVec2 size) {
        auto* under = ImGui::GetBackgroundDrawList();
        if (!drawStreet(*under,size)) under->AddRectFilled({0,0},size,IM_COL32_BLACK);
        under->AddRectFilled({0,0},size,IM_COL32(0,0,0,110));
        const float w = std::min(size.x - 28*unit, 900*unit);
        const float top = 96*unit;
        hud::draw(*under,{(size.x-w)/2,38*unit},tr("CONTROLS"),40*unit,IM_COL32_WHITE,
                  false,hud::Face::Display,0.67f);
        ImGui::SetNextWindowSize({w, size.y-top-16*unit});
        ImGui::SetNextWindowPos({size.x/2, top}, ImGuiCond_Always, {0.5f,0});
        ImGui::Begin("##bb", nullptr, ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
        const float right = ImGui::GetWindowContentRegionMax().x;
        const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y*2;
        if (ImGui::BeginChild("##body", {0, -footer}, ImGuiChildFlags_NavFlattened))
            input::drawControlsEditor();
        ImGui::EndChild();
        ImGui::Separator();
        input::drawControlsFooter();
        ImGui::SameLine();
        if (primary(tr("Back"))) request(Page::Closed);
        if (w > 670*unit) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(right - 255*unit);
            input::drawMenuPrompt(Action::Confirm, tr("Select"));
            ImGui::SameLine();
            input::drawMenuPrompt(Action::Cancel, tr("Back"));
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
            const char* loading = tr("NOW LOADING");
            c.text(x,597,loading,22,IM_COL32_WHITE,1,ui::Face::Menu);
            const float phase = (SDL_GetTicks()%900)/900.f;
            const float bar = c.width(loading,22,ui::Face::Menu);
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
        if (drawStory(*draw,size,!menus.modal())) return;
        input::drawGameplayPrompts(*draw, {cx-half, cy-0.75f*half}, {cx+half, cy+0.75f*half});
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
    bool visible() const { return page != Page::Closed || menus.modal(); }
    // The host only ever needs to close: the settings open from the game's Option screen.
    void toggle(bool open) {
        if (open) return;
        menus.close();
        request(Page::Closed);
    }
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
        menus.attach(services, "v" BB_VERSION "   /   djultra64");
        // Created now so that a speaker left on is back as soon as the game starts.
        speaker = std::make_shared<SendspinPlayer>(preferenceDirectory(), BB_VERSION);
        connectSpeaker(speaker);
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
        if (menus.update(page != Page::Closed) == GameMenus::Request::Controls)
            show(Page::Controls);
        if (visible()) {
            ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
            ImGui_ImplSDL3_NewFrame();
            input::feedMenuNavigation(page==Page::Controls);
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
        } else if (page == Page::Controls) {
            const auto current = input::menuActionsDown();
            const auto pressed = current & ~previous;
            if (pressed & actionBit(Action::Cancel)) back = true;
            if (!input::controlsCaptureActive()) soundControls(pressed);
            previous = current;
            if (back && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
                request(Page::Closed);
                back = false;
            }
            if (page == Page::Controls) drawControls(size);
            back = false;
        } else {
            if (back && menus.modal()) menus.back();
            back = false;
            auto& front = *ImGui::GetForegroundDrawList();
            if (!menus.draw(front,size)) drawHud(size);
            menus.drawOverStory(front,size);
        }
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
