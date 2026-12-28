// Backstreet Billiards PC port by djultra64.
#include "music_menu.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <utility>

#include "cpu_state.h"
#include "mod_plugins.h"

// All addresses belong to CAROM2.EXE from SLUS-00659. See README.md.
namespace billiards::scenes {
namespace {

constexpr const char* kPlugin = "bb.music-menu"; // package and plugin id

// sltiu v0, v1, 10: the bounds check on the confirmed pause row. Rows from 10
// up do nothing, so the disc player's code is never reached.
constexpr std::uint32_t kRowCheck = 0x8006DCD4, kRowCheckWord = 0x2C62000A;
constexpr std::uint32_t kDiscRow = 5, kNoRow = 10;
constexpr int kRowRegister = 3; // v1

// The row's label is sprite 0xED: a pointer to its parts and their count.
constexpr std::uint32_t kLabel = 0x800C40A8, kDiscParts = 0x800C3850;
constexpr std::uint32_t kDiscPart[] = {0x00700003, 0x00600078, 0x00A00010, 0x000000E0};

// End of the disc player's track list. Only that player uses it.
constexpr std::uint32_t kMusicParts = 0x80172650;

struct Glyph {
    std::uint16_t x, width, u, v;
};

// "Music" from the words already in the menu's own texture:
// Menu, Pause, Quit and Recall. Centred like the other rows.
constexpr Glyph kMusic[] = {
    {133, 18, 0, 0x20},   // M
    {151, 20, 224, 0xB0}, // us
    {172, 5, 25, 0x70},   // i
    {177, 10, 76, 0x30},  // c
};
constexpr std::uint32_t kTexture = 3, kY = 0x78, kHeight = 16;

bool requested = false;

void onRowConfirmed(CPUState* cpu, std::uint32_t) {
    if (cpu->gpr[kRowRegister] != kDiscRow) return;
    cpu->gpr[kRowRegister] = kNoRow;
    requested = true;
}

void setWord(std::uint32_t address, std::uint32_t value) {
    if (psx_mod_read_word(address) != value) psx_mod_write_word(address, value);
}

// The game reloads this table and clears the track list when it starts, so the
// label is checked every time. Nothing is written over unknown data.
void updateLabel() {
    const auto parts = psx_mod_read_word(kLabel);
    if (parts != kDiscParts && parts != kMusicParts) return;
    for (std::size_t i = 0; i < std::size(kDiscPart); ++i)
        if (psx_mod_read_word(kDiscParts + i * 4) != kDiscPart[i]) return;

    auto out = kMusicParts;
    for (const auto& glyph : kMusic) {
        setWord(out, std::uint32_t{glyph.x} << 16 | kTexture);
        setWord(out + 4, std::uint32_t{glyph.width} << 16 | kY);
        setWord(out + 8, std::uint32_t{glyph.u} << 16 | kHeight);
        setWord(out + 12, glyph.v);
        out += 16;
    }
    setWord(kLabel, kMusicParts);
    setWord(kLabel + 4, static_cast<std::uint32_t>(std::size(kMusic)));
}

PSX_MOD_CONSTRUCTOR(registerMusicMenu) {
    if (!psx_mod_register_instruction_plugin(kPlugin, kRowCheck, kRowCheckWord, onRowConfirmed))
        std::fprintf(stderr, "music menu: could not register the pause menu hook\n");
}

} // namespace

bool updateMusicMenu() {
    updateLabel();
    return std::exchange(requested, false);
}

void resetMusicMenu() { requested = false; }

} // namespace billiards::scenes
