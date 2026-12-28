// The game's selection screens, by djultra64.
#include "menu_frame.hpp"
#include "gpu.h"
#include "mod_plugins.h"

#include <atomic>
#include <cstring>
#include <utility>

namespace billiards::native {
namespace {
std::atomic<std::shared_ptr<const MenuFrame>> published;
std::atomic<std::shared_ptr<const MenuImage>> street;
unsigned menuMode = 0;
std::array<std::shared_ptr<const MenuImage>,5> titleImages;

struct PictureCache {
    // One photo and one portrait. Compare the actual indices and palette, as
    // unrelated pictures can occupy the same texture page after a load.
    std::array<std::uint16_t,256> palette{};
    std::vector<std::uint8_t> indices;
    std::shared_ptr<const MenuImage> image;

    std::shared_ptr<const MenuImage> read(const FrontendImage& src) {
        if (!src.present || src.width < 1 || src.width > 320 || src.height < 1 || src.height > 240 ||
            src.vramX < 0 || src.vramX + (src.width+1)/2 > 1024 || src.vramY < 0 ||
            src.vramY + src.height > 512 || src.clutX < 0 || src.clutX + 256 > 1024 ||
            src.clutY < 0 || src.clutY >= 512) return {};
        const auto* vram = gpu_get_vram();
        if (!vram) return {};
        const auto* clut = vram + src.clutY*1024 + src.clutX;
        const auto* first = vram + src.vramY*1024 + src.vramX;
        bool dirty = !image || image->width != src.width || image->height != src.height ||
                     std::memcmp(clut,palette.data(),sizeof(palette)) != 0;
        indices.resize(src.width*src.height);
        for (int y=0; y<src.height; ++y) {
            auto* line = indices.data() + y*src.width;
            const auto* words = first + y*1024;
            if (dirty || std::memcmp(line,words,src.width) != 0) {
                std::memcpy(line,words,src.width);
                dirty = true;
            }
        }
        if (!dirty) return image;
        std::memcpy(palette.data(),clut,sizeof(palette));
        auto next = std::make_shared<MenuImage>();
        next->width = src.width;
        next->height = src.height;
        next->pixels.reserve(indices.size()*4);
        auto channel = [](unsigned c) { return (c & 31)*255u/31u; };
        for (const auto index : indices) {
            const unsigned word = palette[index];
            const unsigned alpha = !word ? 0u : src.additive && (word & 0x8000) ? 198u : 255u;
            for (int shift : {0,5,10})
                next->pixels.push_back(std::uint8_t(channel(word>>shift)*alpha/255u));
            next->pixels.push_back(std::uint8_t(alpha));
        }
        image = std::move(next);
        return image;
    }
};
PictureCache background, character;

// Small enough to compare whole: 128 words and 16 colours.
struct ScratchCache {
    std::array<std::uint16_t,16> palette{};
    std::array<std::uint16_t,128> indices{};
    std::shared_ptr<const MenuImage> image;

    std::shared_ptr<const MenuImage> read() {
        FrontendImage src;
        const auto* vram = gpu_get_vram();
        if (!vram || !readMenuScratch(src) || src.vramX < 0 || src.vramX + 32 > 1024 ||
            src.vramY < 0 || src.vramY + 4 > 512 || src.clutX + 16 > 1024) return {};
        std::array<std::uint16_t,16> colours;
        std::array<std::uint16_t,128> words;
        std::memcpy(colours.data(),vram + src.clutY*1024 + src.clutX,sizeof(colours));
        for (int y=0; y<4; ++y)
            std::memcpy(words.data() + y*32,vram + (src.vramY+y)*1024 + src.vramX,64);
        if (image && colours == palette && words == indices) return image;
        palette = colours;
        indices = words;
        auto next = std::make_shared<MenuImage>();
        next->width = 128;
        next->height = 4;
        next->pixels.reserve(128*4*4);
        for (int i=0; i<128*4; ++i) {
            const unsigned word = palette[(indices[i/4] >> (i%4*4)) & 15];
            for (int shift : {0,5,10})
                next->pixels.push_back(std::uint8_t(((word>>shift) & 31)*255u/31u));
            next->pixels.push_back(0);
        }
        image = std::move(next);
        return image;
    }
};
ScratchCache scratch;

bool readPage(MenuFrame& next) {
    if (readFrontend(next.menu)) return true;
    MenuDialog dialog;
    if (!readMenuDialog(dialog)) return false;
    const auto& page = dialog.page;
    next.kind = page.kind;
    next.notice = std::move(dialog.notice);
    next.times = page.times;
    next.active = page.active;
    auto& menu = next.menu;
    menu.screen = page.screen;
    menu.phase = page.phase;
    menu.title = page.title;
    menu.titleBrightness = page.brightness;
    menu.selected = page.selected;
    menu.photo = page.photo;
    menu.description = page.description;
    menu.total = menu.visible = int(page.rows.size());
    menu.titleX = page.titleX;
    menu.titleY = page.titleY;
    menu.prompt = page.prompt;
    menu.titleLetters = page.titleLetters;
    menu.marks = page.marks;
    menu.echoes = page.echoes;
    menu.descriptionText = page.descriptionText;
    menu.promptText = page.promptText;
    for (const auto& src : page.rows) {
        auto& dst = menu.rows.emplace_back();
        dst.text = src.label;
        dst.id = src.id;
        dst.x = src.x;
        dst.y = src.y;
        dst.brightness = src.brightness;
        dst.selected = src.selected;
        dst.enabled = src.enabled;
        dst.letters = src.letters;
        if (*src.value)
            dst.values.push_back({src.value,src.valueX,src.brightness,true,src.valueLetters});
    }
    return true;
}
} // namespace

void captureTitle() {
    if (menuMode != 1) closeMenu();
    menuMode = 1;
    auto next = std::make_shared<MenuFrame>();
    next->title = true;
    if (!readTitleArt(next->cover)) {
        published.store({});
        return;
    }
    if (!titleImages.back()) {
        const auto* words = gpu_get_vram();
        if (!words) return;
        for (std::size_t i=0; i<titleImages.size(); ++i) {
            const auto& layer = next->cover.layers[i];
            auto image = std::make_shared<MenuImage>();
            image->width = layer.tileWidth;
            image->height = layer.height;
            if (!decodeTitleLayer(layer,{words,1024*512},image->pixels)) return;
            titleImages[i] = std::move(image);
        }
    }
    next->layers = titleImages;
    published.store(std::move(next));
}

void captureMenu() {
    if (menuMode != 2) closeMenu();
    menuMode = 2;
    auto next = std::make_shared<MenuFrame>();
    if (readPage(*next)) {
        const auto& menu = next->menu;
        next->photo = background.read(menu.photo);
        next->portrait = character.read(menu.portrait);
        if (next->kind == MenuPageKind::List) next->underline = scratch.read();
        if ((!menu.photo.present || next->photo) && (!menu.portrait.present || next->portrait)) {
            if (menu.screen==0 && next->photo && menu.photo.brightness==128 &&
                street.load()!=next->photo) street.store(next->photo);
            published.store(std::move(next));
            return;
        }
    }
    // Unknown page or assets still being uploaded. Preserve the original.
    published.store({});
}

void closeMenu() {
    if (!menuMode) return;
    menuMode = 0;
    titleImages = {};
    published.store({});
    background = {};
    character = {};
    scratch = {};
}

void checkMenu() {
    if (menuMode && psx_mod_read_word(0x800E1BD8u) != menuMode) closeMenu();
}

std::shared_ptr<const MenuFrame> currentMenu() { return published.load(); }
std::shared_ptr<const MenuImage> streetImage() { return street.load(); }
} // namespace billiards::native
