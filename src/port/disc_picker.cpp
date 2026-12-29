// Backstreet Billiards PC port by djultra64.
#include "language.hpp"
#include "preferences.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <string>

namespace {
// SDL can answer from another thread, so the result is ready only once done is set.
struct Answer {
    std::string path;
    std::string error;
    std::atomic<bool> done{false};
};

void SDLCALL receive(void* data, const char* const* files, int) {
    auto& answer = *static_cast<Answer*>(data);
    if (!files) answer.error = SDL_GetError();
    else if (*files) answer.path = *files;
    answer.done.store(true);
}

void explain(const std::string& error) {
    using billiards::i18n::tr;
    std::fprintf(stderr, "Disc picker unavailable: %s\n", error.c_str());
    const auto place = billiards::preferenceDirectory() / "disc" / "Backstreet Billiards (USA).chd";
    const std::string text = std::string(tr("Put your disc image here and open the game again.")) +
                             "\n\n" + place.string();
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Backstreet Billiards", text.c_str(), nullptr);
}
} // namespace

// Linux only. Returns null when the player cancels or no file window can open.
extern "C" const char* bb_pick_disc() {
    static Answer answer;
    answer.path.clear();
    answer.error.clear();
    answer.done = false;
    if (!SDL_InitSubSystem(SDL_INIT_EVENTS)) {
        explain(SDL_GetError());
        return nullptr;
    }
    const SDL_DialogFileFilter filters[]{
        {"PlayStation (chd, cue, bin, iso)", "chd;cue;bin;iso"}};
    const auto properties = SDL_CreateProperties();
    SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_TITLE_STRING,
        billiards::i18n::tr("Choose your Backstreet Billiards disc (USA, SLUS-00659)"));
    SDL_SetPointerProperty(properties, SDL_PROP_FILE_DIALOG_FILTERS_POINTER,
        const_cast<SDL_DialogFileFilter*>(filters));
    SDL_SetNumberProperty(properties, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, SDL_arraysize(filters));
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, receive, &answer, properties);
    while (!answer.done.load()) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    SDL_DestroyProperties(properties);
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    if (!answer.error.empty()) explain(answer.error);
    return answer.path.empty() ? nullptr : answer.path.c_str();
}
