// Backstreet Billiards PC port by djultra64.
#include "save_texts.hpp"

#include "mod_plugins.h"

#include <cstdint>
#include <cstring>

namespace billiards::native {
namespace {

// The original is recognised by its length and FNV-1a hash. 0xB9 is the button arrow.
struct SaveText {
    std::uint32_t address, length, hash;
    const char *text;
};

// Messages of CAROM2.EXE from SLUS-00659. None is longer than the one it replaces.
constexpr SaveText kTexts[]{
    {0x8001AF98u, 37, 0x37A9EBD6u, "Do you want to save your game?"},
    {0x8001B0D4u, 61, 0xE30D8F65u, "Adjust game functions, view records,\nsave and load games."},
    {0x8001B448u, 40, 0xE19AC192u, "Load a saved game."},
    {0x8001B6E4u, 31, 0x2AE9384Du, "Load a saved game."},
    {0x8001B704u, 29, 0xAC7A3BC5u, "Save your game."},
    {0x8001BAB0u, 28, 0x97F67B81u, "The save data is damaged.\xb9 "},
    {0x8001BBD8u, 21, 0xC9E5B06Cu, "Checking saved games."},
    {0x8001BBF0u, 77, 0x63C3C2AEu, "Loading game..."},
    {0x8001BC40u, 74, 0x17A87EB5u, "Saving game..."},
    {0x8001BC8Cu, 66, 0x2C902224u, "Preparing save data..."},
    {0x8001BCF8u, 49, 0x635B4C55u, "There is no space left for\nanother save.\xb9 "},
    {0x8001BD2Cu, 35, 0xB93E46DEu, "Save data is not available.\xb9 "},
    {0x8001BD50u, 38, 0xDE2BD11Au, "Could not prepare the save data.\xb9 "},
    {0x8001BD78u, 37, 0x0A153F04u, "The save data is not ready.\xb9 "},
    {0x8001BDA0u, 55, 0xADA35F2Eu, "The save data is not ready.\nPrepare it now?"},
    {0x8001BDE4u, 15, 0x68197389u, "No saved games."},
    {0x8001BE04u, 33, 0xFF6E9B3Bu, "Loading saved game........."},
};

bool isOriginal(const SaveText &entry) {
    if (psx_mod_read_byte(entry.address + entry.length) != 0)
        return false;
    std::uint32_t hash = 2166136261u;
    for (std::uint32_t i = 0; i < entry.length; ++i)
        hash = (hash ^ psx_mod_read_byte(entry.address + i)) * 16777619u;
    return hash == entry.hash;
}

} // namespace

void updateSaveTexts() {
    for (const SaveText &entry : kTexts) {
        if (!isOriginal(entry))
            continue;
        // The rest is cleared, so a half typed message cannot run into old words.
        const std::size_t size = std::strlen(entry.text);
        for (std::uint32_t i = 0; i < entry.length; ++i)
            psx_mod_write_byte(entry.address + i,
                               i < size ? static_cast<std::uint8_t>(entry.text[i]) : 0);
    }
}

} // namespace billiards::native
