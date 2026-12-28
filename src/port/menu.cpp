// Backstreet Billiards PC port by djultra64
#include "bridge.hpp"
#include "audio/local_music.h"
#include "input/input_detail.hpp"
#include "input/hud_font.hpp"
#include "wide/bb_wide.h"
#include "video/cadence.h"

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
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace billiards::port {
namespace {
namespace fs = std::filesystem;
using backstreet::audio::LocalMusic;
using input::Action;
using input::actionBit;

enum class Page { Closed, Display, Controls, Music, Quit, Restart };

struct Display {
    bool ultra = false;
    bool fullscreen = false;
    bool spanish = false;
    int scale = 2;
    int filter = 1;
    int smoothing = 2;
    int rate = BB_CADENCE_AUTO;
    bool operator==(const Display&) const = default;
};

// ImGui belongs to this session. Keep any launcher context separate.
struct Context {
    ImGuiContext *previous = ImGui::GetCurrentContext();
    explicit Context(ImGuiContext *next) { ImGui::SetCurrentContext(next); }
    ~Context() { ImGui::SetCurrentContext(previous); }
};

struct Option {
    const char *value;
    const char *en;
    const char *es;
};
constexpr std::array screens{
    Option{"16:9", "Wide  (16:9)", "Wide  (16:9)"},
    Option{"21:9", "Ultrawide  (21:9)", "Ultrawide  (21:9)"}
};
constexpr std::array scales{
    Option{"2x", "2x", "2x"}, Option{"3x", "3x", "3x"}, Option{"4x", "4x", "4x"},
    Option{"5x", "5x", "5x"}, Option{"6x", "6x", "6x"}, Option{"8x", "8x", "8x"},
    Option{"10x", "10x", "10x"}, Option{"12x", "12x", "12x"}
};
constexpr std::array filters{
    Option{"nearest", "Nearest", "Sin filtro"},
    Option{"bilinear", "Bilinear", "Bilineal"},
    Option{"stable", "Bilinear (stable)", "Bilineal estable"},
    Option{"xbr", "xBR", "xBR"}
};
constexpr std::array smoothing{
    Option{"off", "Off", "Desactivado"}, Option{"fxaa", "FXAA", "FXAA"},
    Option{"fxaa_hq", "FXAA HQ", "FXAA HQ"}
};
constexpr std::array rates{
    Option{"original", "Original", "Original"}, Option{"auto", "Match display", "Igualar al monitor"},
    Option{"120", "120 Hz", "120 Hz"}, Option{"uncapped", "Unlimited", "Sin límite"}
};
constexpr std::array languages{
    Option{"en", "English", "English"}, Option{"es", "Español", "Español"}
};

const ImVec4 lavender{0.77f, 0.71f, 1.0f, 1.0f};
const ImVec4 dark{0.095f, 0.084f, 0.135f, 1.0f};
const ImVec4 muted{0.69f, 0.68f, 0.76f, 1.0f};
const ImVec4 selected{0.31f, 0.25f, 0.48f, 1.0f};

ImGuiStyle theme() {
    ImGuiStyle s;
    ImGui::StyleColorsDark(&s);
    s.WindowPadding = {24, 19};
    s.ItemSpacing = {12, 9};
    s.FramePadding = {12, 7};
    s.WindowRounding = 16;
    s.PopupRounding = 9;
    s.FrameRounding = 7;
    s.GrabRounding = 6;
    s.ScrollbarSize = 12;
    s.WindowBorderSize = 1;
    s.ChildBorderSize = 0;
    s.CellPadding = {4, 4};
    auto *c = s.Colors;
    c[ImGuiCol_Text] = {0.965f, 0.96f, 0.995f, 1};
    c[ImGuiCol_TextDisabled] = muted;
    c[ImGuiCol_WindowBg] = dark;
    c[ImGuiCol_PopupBg] = {0.14f, 0.13f, 0.18f, 1};
    c[ImGuiCol_Separator] = c[ImGuiCol_Border] = {0.28f, 0.25f, 0.36f, 1};
    c[ImGuiCol_Button] = c[ImGuiCol_FrameBg] = {0.18f, 0.17f, 0.24f, 1};
    c[ImGuiCol_Header] = selected;
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered] =
        c[ImGuiCol_HeaderHovered] = {0.29f, 0.25f, 0.43f, 1};
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] =
        c[ImGuiCol_HeaderActive] = {0.4f, 0.34f, 0.57f, 1};
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_NavCursor] = lavender;
    c[ImGuiCol_SliderGrabActive] = {0.95f, 0.91f, 1, 1};
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = c[ImGuiCol_Button];
    c[ImGuiCol_TabHovered] = c[ImGuiCol_ButtonHovered];
    c[ImGuiCol_TabSelected] = c[ImGuiCol_TabDimmedSelected] = selected;
    c[ImGuiCol_TabSelectedOverline] = c[ImGuiCol_TabDimmedSelectedOverline] = lavender;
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
        auto local = fs::u8path(base) / "tools" / "ffmpeg.exe";
#else
        auto local = fs::u8path(base) / "tools" / "ffmpeg";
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
    ImFont *heading = nullptr;
    bool hadCursor = false;
    Uint64 lastFrame = 0;
    std::shared_ptr<LocalMusic> music;
    fs::path languagePath;
    Page page = Page::Closed;
    Page pending = Page::Closed;
    Display saved, draft;
    bool restart = false;
    bool chordHeld = false;
    bool back = false;
    bool focusFirst = false;
    bool confirm = false;
    bool error = false;
    bool spanish = false;
    float unit = 1;
    Uint64 hintUntil = 0;
    int fontHeight = 0;
    input::ActionMask previous = 0;

    const char *tr(const char *en, const char *es) const { return spanish ? es : en; }
    const char *label(Option o) const { return tr(o.en, o.es); }
    std::string setting(const char *key) const {
        char value[96]{};
        return host->setting_get(key, value, sizeof value) ? value : "";
    }
    template <size_t N>
    int indexOf(const char *key, const std::array<Option, N>& options, int fallback) const {
        const auto value = setting(key);
        for (size_t i = 0; i < N; ++i)
            if (value == options[i].value) return static_cast<int>(i);
        return fallback;
    }

    void useLanguage(bool es) {
        spanish = es;
        input::setLanguage(es ? input::Language::Spanish : input::Language::English);
        if (music) music->setLanguage(es);
    }

    void load() {
        saved.ultra = bb_wide_is_ultrawide() != 0;
        saved.rate = static_cast<int>(bb_cadence_get());
        const auto full = setting("video.fullscreen");
        saved.fullscreen = full == "1" || full == "2";
        saved.spanish = spanish;
        saved.scale = indexOf("video.internal_resolution", scales, 2);
        saved.filter = indexOf("video.texture_filtering", filters, 1);
        saved.smoothing = indexOf("video.antialiasing_mode", smoothing, 2);
        draft = saved;
    }

    bool apply() {
        error = false;
        if (page == Page::Controls) {
            input::detail::applyControlsEdits();
            return !(error = input::controlsDirty());
        }
        if (page != Page::Display) return true;
        auto update = [&](const char *name, auto& old, const auto& next, const char *value) {
            if (old == next) return;
            const int result = host->setting_set(name, value);
            if (result == PSX_MENU_SETTING_REFUSED) { error = true; return; }
            old = next;
            restart |= result == PSX_MENU_SETTING_AT_RESTART;
        };
        update("video.fullscreen", saved.fullscreen, draft.fullscreen, draft.fullscreen ? "1" : "0");
        update("video.internal_resolution", saved.scale, draft.scale, scales[draft.scale].value);
        update("video.texture_filtering", saved.filter, draft.filter, filters[draft.filter].value);
        update("video.antialiasing_mode", saved.smoothing, draft.smoothing,
               smoothing[draft.smoothing].value);
        if (draft.rate != saved.rate) {
            restart |= !host->mod_set("bb.high-refresh", "high-refresh", "cadence", rates[draft.rate].value);
            saved.rate = draft.rate;
        }
        if (draft.ultra != saved.ultra) {
            // Committed in host_pause_service on the main thread, before unpausing.
            restart |= !host->mod_set("bb.native-widescreen", "widescreen", "view",
                                      screens[draft.ultra].value);
            saved.ultra = draft.ultra;
        }
        if (draft.spanish != saved.spanish) {
            std::ofstream out(languagePath, std::ios::trunc);
            out << languages[draft.spanish].value << '\n';
            out.close();
            if (!out) error = true;
            else useLanguage(saved.spanish = draft.spanish);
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
            psx_host_set_ui_capture(1);
            load();
        }
        confirm = error = back = false;
        focusFirst = true;
        if (target == Page::Quit || target == Page::Restart) {
            host->request_exit(target == Page::Quit ? PSX_MENU_EXIT_QUIT : PSX_MENU_EXIT_RELAUNCH);
            target = Page::Closed;
        }
        page = target;
        if (page == Page::Closed) {
            host->set_paused(0);
            // The next main-thread service restores the cursor state.
        }
        if (page == Page::Music && !music) {
            music = std::make_shared<LocalMusic>();
            music->setLanguage(spanish);
            music->setFfmpegExecutable(ffmpegPath());
            connectMusic(music);
        }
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
        if (ImGui::BeginPopupModal(tr("Unsaved changes###pending", "Cambios pendientes###pending"),
                                  nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(tr("Apply your changes before leaving?",
                                      "¿Quieres aplicar los cambios antes de salir?"));
            if (primary(tr("Apply", "Aplicar")) && apply()) {
                ImGui::CloseCurrentPopup();
                show(pending);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Discard", "Descartar"))) {
                if (page == Page::Controls) input::discardControlsEdits();
                draft = saved;
                ImGui::CloseCurrentPopup();
                show(pending);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Keep editing", "Seguir editando")) || back)
                ImGui::CloseCurrentPopup();
            back = false;
            if (error) failure();
            ImGui::EndPopup();
        }
    }
    void failure() const {
        ImGui::TextColored({1, 0.63f, 0.56f, 1}, "%s",
                           tr("Some settings could not be saved.", "No se pudieron guardar algunos ajustes."));
    }
    bool primary(const char *name) const {
        ImGui::PushStyleColor(ImGuiCol_Text, dark);
        ImGui::PushStyleColor(ImGuiCol_Button, lavender);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.91f, 0.86f, 1, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.64f, 0.57f, 0.9f, 1));
        const bool clicked = ImGui::Button(name);
        ImGui::PopStyleColor(4);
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
        if (ImGui::BeginCombo("##choice", label(options[value]))) {
            for (size_t i = 0; i < N; ++i) {
                const bool active = static_cast<size_t>(value) == i;
                if (ImGui::Selectable(label(options[i]), active)) value = static_cast<T>(i);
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
            select(tr("View", "Vista"), screens, draft.ultra);
            static constexpr std::array modes{
                Option{"0", "Windowed", "En ventana"}, Option{"1", "Borderless fullscreen", "Pantalla completa"}
            };
            select(tr("Window", "Ventana"), modes, draft.fullscreen);
            select(tr("Internal resolution", "Resolución interna"), scales, draft.scale);
            select(tr("Frame rate", "Tasa de cuadros"), rates, draft.rate);
            select(tr("Texture filter", "Filtro de texturas"), filters, draft.filter);
            select(tr("Edge smoothing", "Suavizado de bordes"), smoothing, draft.smoothing);
            select(tr("Menu language", "Idioma del menú"), languages, draft.spanish);
            ImGui::EndTable();
        }
        ImGui::Spacing();
        ImGui::TextColored(muted, "%s", tr("PGXP   /   Perspective-correct textures   /   16x anisotropic",
                                          "PGXP   /   Perspectiva corregida   /   Anisotrópico 16x"));
        if (error) failure();
    }
    void drawPanel(ImVec2 size) {
        const bool player = page == Page::Music;
        const float w = std::min(size.x - 28 * unit, (player ? 1000 : 862) * unit);
        const float h = std::min(size.y - 24 * unit, (player ? 700 : 626) * unit);
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, size, IM_COL32(8, 6, 17, 163));
        ImGui::SetNextWindowSize({w, h});
        ImGui::SetNextWindowPos({size.x/2, size.y/2}, ImGuiCond_Always, {0.5f,0.5f});
        ImGui::Begin("##bb", nullptr, ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
        const ImVec2 anchor = ImGui::GetCursorScreenPos();
        const ImVec2 ball{anchor.x + 17*unit, anchor.y + 18*unit};
        auto *draw = ImGui::GetWindowDrawList();
        draw->AddCircleFilled(ball, 16*unit, ImGui::GetColorU32(lavender));
        draw->AddCircleFilled(ball, 10.5f*unit, ImGui::GetColorU32(dark));
        const auto eight = ImGui::CalcTextSize("8");
        draw->AddText({ball.x - eight.x/2, ball.y - eight.y/2}, IM_COL32_WHITE, "8");
        ImGui::SetCursorPosX(ImGui::GetCursorPosX()+46*unit);
        if (heading) ImGui::PushFont(heading);
        ImGui::TextUnformatted(player ? tr("Music", "Música") : "Backstreet Billiards");
        if (heading) ImGui::PopFont();
        ImGui::SameLine();
        const char *credit = "v" BB_VERSION "   /   djultra64";
        const float right = ImGui::GetWindowContentRegionMax().x;
        float creditX = right - ImGui::CalcTextSize(credit).x;
        if (creditX > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(creditX);
            ImGui::TextColored(muted, "%s", credit);
        } else ImGui::NewLine();
        ImGui::Spacing();
        if (!player) {
            auto tab = [&](Page dest, const char *text) {
                const bool active = page == dest;
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, selected);
                if (ImGui::Button(text, {143*unit, 0})) request(dest);
                if (active) ImGui::PopStyleColor();
            };
            tab(Page::Display, tr("Display", "Pantalla"));
            ImGui::SameLine();
            tab(Page::Controls, tr("Controls", "Controles"));
            ImGui::SameLine();
            const auto *text = tr("Quit game", "Salir del juego");
            ImGui::SetCursorPosX(right - ImGui::CalcTextSize(text).x - 2*ImGui::GetStyle().FramePadding.x);
            if (ImGui::Button(text)) request(Page::Quit);
        }
        ImGui::Separator();
        const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y*2;
        if (ImGui::BeginChild("##body", {0, -footer})) {
            switch (page) {
            case Page::Music: music->drawPanel(); break;
            case Page::Controls: input::drawControlsEditor(); break;
            case Page::Display: drawDisplay(); break;
            default: break;
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        if (primary(player ? tr("Back to pause menu", "Volver a la pausa")
                           : tr("Resume", "Continuar"))) request(Page::Closed);
        if (page == Page::Controls) {
            ImGui::SameLine();
            input::drawControlsFooter();
        } else if (page == Page::Display) {
            ImGui::SameLine();
            ImGui::BeginDisabled(!dirty());
            if (ImGui::Button(tr("Apply", "Aplicar"))) apply();
            ImGui::EndDisabled();
            if (restart) {
                ImGui::SameLine();
                const auto *text = tr("Restart to apply", "Reiniciar para aplicar");
                if (ImGui::Button(text)) request(Page::Restart);
            }
        }
        if (!player && w > 670*unit && !restart) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(right - 255*unit);
            input::drawMenuPrompt(Action::Confirm, tr("Select", "Elegir"));
            ImGui::SameLine();
            input::drawMenuPrompt(Action::Cancel, tr("Back", "Volver"));
        }
        confirmEdits();
        ImGui::End();
    }

    void drawHud(ImVec2 size) {
        // The original labels are centred inside the *rendered* view. Ultra
        // on a 16:9 panel also has black bars above and below the table.
        const float aspect = input::detail::presentingTable()
            ? bb_wide_aspect(size.x / size.y) : 4.f / 3.f;
        const float half = std::min(size.x / aspect, size.y) * 2.f / 3.f;
        const float cy = size.y * 0.5f;
        const float cx = size.x * 0.5f;
        auto *draw = ImGui::GetForegroundDrawList();
        input::drawGameplayPrompts(*draw, {cx-half, cy-0.75f*half}, {cx+half, cy+0.75f*half});
        if (SDL_GetTicks() < hintUntil) {
            const std::string shortcut = input::menuShortcut() + tr("  Settings", "  Ajustes");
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
        auto add = [&](const char *name, float factor) -> ImFont* {
            const auto file = fs::u8path(host->assets_dir) / "fonts" / name;
            std::ifstream in(file, std::ios::binary | std::ios::ate);
            const auto bytes = in.tellg();
            if (!in || bytes <= 0 || bytes > 8*1024*1024) return nullptr;
            void *data = ImGui::MemAlloc(size_t(bytes));
            if (!in.seekg(0).read(static_cast<char*>(data), bytes)) {
                ImGui::MemFree(data);
                return nullptr;
            }
            return atlas->AddFontFromMemoryTTF(data, int(bytes), px*factor);
        };
        if (!add("LatoLatin-Regular.ttf", 1.f)) atlas->AddFontDefault();
        heading = add("LatoLatin-Bold.ttf", 1.45f);
        hud::install(*atlas);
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
        if (auto *pref = SDL_GetPrefPath("djultra64", "Backstreet Billiards")) {
            languagePath = fs::u8path(pref) / "language.txt";
            SDL_free(pref);
        }
        std::string language;
        std::ifstream(languagePath) >> language;
        useLanguage(language == "es");
        hintUntil = SDL_GetTicks() + 5500;
        bb_scene_reset();
        return 1;
    }
    void detach() {
        connectMusic({});
        music.reset();
        auto *old = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(context);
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
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !e.key.repeat) back = true;
        return (e.type >= SDL_EVENT_KEY_DOWN && e.type <= SDL_EVENT_KEYMAP_CHANGED)
            || (e.type >= SDL_EVENT_MOUSE_MOTION && e.type <= SDL_EVENT_MOUSE_WHEEL)
            || (e.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && e.type <= SDL_EVENT_GAMEPAD_BUTTON_UP);
    }
    void service() {
        if (!context) return;
        Context ctx(context);
        if (takeMusicRequest()) show(Page::Music);
        if (visible()) {
            ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
            ImGui_ImplSDL3_NewFrame();
            input::feedMenuNavigation(true);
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
        if (visible()) {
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
