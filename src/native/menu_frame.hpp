// Backstreet Billiards PC port by djultra64.
#pragma once

#include "menu_dialogs.hpp"
#include "title_art.hpp"

#include <memory>
#include <vector>

namespace billiards::native {

struct MenuImage {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels; // RGBA8
};

struct MenuFrame {
    bool title = false;
    TitleArt cover;
    std::array<std::shared_ptr<const MenuImage>,5> layers;
    Frontend menu;
    MenuPageKind kind = MenuPageKind::List;
    MenuNotice notice;
    std::array<std::array<int,6>,3> times{};
    bool active = true;
    std::shared_ptr<const MenuImage> photo, portrait;
    // The red scratch, 128x4. Premultiplied, with alpha 0: it is added to the picture.
    std::shared_ptr<const MenuImage> underline;
};

// Called by the game thread. The drawing thread gets one immutable description
// and never has to look at live guest RAM, VRAM or a half-constructed menu.
void captureMenu();
void captureTitle();
void closeMenu();
void checkMenu();
std::shared_ptr<const MenuFrame> currentMenu();

// The game's own menu sounds, by their number in its sound table.
enum class MenuSound : std::uint32_t { None = 0, Move = 3, Confirm = 5, Back = 9 };
// Played before the game draws its next menu image. Any thread.
void playMenuSound(MenuSound sound);
// Keep the street photo for the host music menu after the table replaces VRAM.
std::shared_ptr<const MenuImage> streetImage();

} // namespace billiards::native
