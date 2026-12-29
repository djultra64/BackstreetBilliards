// Backstreet Billiards PC port by djultra64.
// Story screens are flat lists of sprites, rectangles and lines. The game thread reads the
// list, names what it knows and decodes the pictures; a worker enlarges them and publishes.
#include "story.hpp"
#include "display_options.hpp"

#include "gpu.h"
#include "mod_plugins.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <tuple>
#include <utility>

namespace billiards::native {
namespace {

// CAROM2.EXE, SLUS-00659.
constexpr std::uint32_t kMode = 0x800E1BD8u, kDisplayWidth = 0x8016FB00u,
                        kDisplayHeight = 0x80170008u, kDrawEnvironment = 0x801185F0u;
// The pictures of the loaded file, 32 bytes each, in the order of their TIMs.
constexpr std::uint32_t kPictureTable = 0x801736D0u;
// The text tasks: their count, and 0x2C bytes each with x, y, the advance of a space and the
// line pitch, at +0x14 the whole text, at +0x18 the page it shows and at +0x28 its state.
constexpr std::uint32_t kTextCount = 0x800E1AF8u, kTextTasks = 0x80109168u;
constexpr int kCommandSheet = 2, kFontSheet = 3, kStatusSheet = 16, kPictureEntries = 32;
// $ra of the GsDrawOt calls of the story screens.
constexpr std::array<std::uint32_t, 11> kStoryReturns{
    0x8001EDBCu, 0x8001F530u, 0x80027458u, 0x80028620u, 0x8002BF3Cu, 0x8002E844u,
    0x8002EBDCu, 0x8002EEF4u, 0x8002F224u, 0x8002F528u, 0x80034240u};

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int read16(std::uint32_t address) {
    return static_cast<std::int16_t>(psx_mod_read_half(address));
}
int signed11(std::uint32_t value) { return int((value & 0x7FFu) ^ 0x400u) - 0x400; }

// Title, menus, the table and the movies are drawn by others.
bool storyMode(std::uint32_t mode) {
    switch (mode) {
    case 5: case 6: case 9: case 10: case 11: case 12: case 13: case 14:
    case 22: case 25: case 28: case 29: case 32: case 33: case 34:
        return false;
    default:
        return mode >= 3 && mode < 48;
    }
}

struct Prim {
    enum class Kind : std::uint8_t { Sprite, Box, Line } kind = Kind::Sprite;
    StoryBox box; // Line: from (x, y) to (x + w, y + h)
    int u = 0, v = 0;
    std::uint16_t tpage = 0, clut = 0;
    std::array<std::uint8_t, 3> rgb{};
    bool semi = false;

    int depth() const { return (tpage >> 7) & 3; }      // 0: 4 bits, 1: 8, 2: 16
    int blend() const { return (tpage >> 5) & 3; }
    int perWord() const { return depth() == 0 ? 4 : depth() == 1 ? 2 : 1; }
    int texelX() const { return (tpage & 15) * 64 * perWord() + u; }
    int texelY() const { return ((tpage >> 4) & 1) * 256 + v; }
};

struct TextTask {
    int x = 0, y = 0, space = 0, pitch = 0;
    std::uint32_t text = 0, page = 0, state = 0;
};

std::vector<TextTask> textTasks() {
    std::vector<TextTask> out(std::min(read32(kTextCount), 16u));
    for (std::uint32_t i = 0; i < out.size(); ++i) {
        const auto at = kTextTasks + 0x2Cu * i;
        out[i] = {read16(at), read16(at + 4), (int(read32(at + 8)) + 3) >> 2,
                  int(read32(at + 12)), read32(at + 20), read32(at + 24), read32(at + 40)};
    }
    return out;
}

// States 2 to 8, 30 and 31 are the control codes that stop for a button.
bool textWaits(const std::vector<TextTask> &tasks) {
    return std::any_of(tasks.begin(), tasks.end(), [](const TextTask &t) {
        return (t.state >= 2 && t.state <= 8) || t.state == 30 || t.state == 31;
    });
}

// What one press of the button shows: the bytes up to the code that stops for it. Codes 9
// and 18 only set flags, in the middle of a line, and cut the words into pieces.
struct Page {
    std::vector<std::string> parts;
    std::uint32_t next = 0; // of the following page, 0 after the last
};

Page readPage(std::uint32_t at) {
    Page page;
    page.parts.emplace_back();
    for (int i = 0; i < 1024 && at >= 0x80000000u && at < 0x801FFFFDu; ++i) {
        const auto c = psx_mod_read_byte(at++);
        if (c >= 32 || c == '\n') {
            page.parts.back().push_back(char(c));
        } else if (c == 9 || c == 18) {
            at += c == 9 ? 2 : 1;
            if (!page.parts.back().empty()) page.parts.emplace_back();
        } else {
            if (c == 3) page.next = at;
            break;
        }
    }
    if (page.parts.back().empty()) page.parts.pop_back();
    return page;
}

// The cell of the font sheet a byte of the game's text is drawn with.
unsigned char cellOf(unsigned char c) { return c >= 177 ? (c - 158) & 0x7F : c & 0x7F; }

// GP0 words of one ordering table, back to front. False: something that cannot be drawn here.
bool readList(std::uint32_t orderingTable, std::vector<Prim> &out) {
    const auto env = kDrawEnvironment;
    const int offsetX = read16(env + 8) - read16(env);
    const int offsetY = read16(env + 10) - read16(env + 2);
    std::uint32_t at = read32(orderingTable + 16) & 0xFFFFFFu;
    std::uint16_t tpage = 0;
    std::array<std::uint32_t, 255> words{};
    for (int nodes = 0; nodes < 65536; ++nodes) {
        if (at & 0x800000u) return true;
        if ((at & 3u) || at >= 0x200000u) return false;
        const auto header = read32(0x80000000u | at);
        const unsigned count = header >> 24;
        for (unsigned i = 0; i < count; ++i)
            words[i] = read32((0x80000000u | at) + 4 + 4 * i);
        for (unsigned i = 0; i < count;) {
            const auto word = words[i];
            const unsigned op = word >> 24;
            const auto left = count - i;
            const auto point = [&](std::uint32_t xy, int &x, int &y) {
                x = signed11(xy) + offsetX;
                y = signed11(xy >> 16) + offsetY;
            };
            Prim prim;
            prim.tpage = tpage;
            prim.rgb = {std::uint8_t(word), std::uint8_t(word >> 8), std::uint8_t(word >> 16)};
            prim.semi = op & 2;
            if (op == 0x00 || op == 0x01 || op == 0xE6) {
                ++i;
            } else if (op == 0xE1) {
                tpage = std::uint16_t(word);
                ++i;
            } else if (op == 0xE2) {
                if (word & 0xFFFFFu) return false; // texture window
                ++i;
            } else if (op == 0x02 && left >= 3) {
                if (word & 0xFFFFFFu) return false; // the story clears to black
                i += 3;
            } else if (op == 0x80 && left >= 4 && (words[i + 3] & 0xFFFFu) < 4) {
                i += 4; // a tiny VRAM copy that only synchronises
            } else if (op >= 0x60 && op < 0x80) {
                const bool textured = op & 4;
                const int size = (op >> 3) & 3;
                const unsigned need = 2u + textured + (size == 0);
                if (left < need) return false;
                prim.kind = textured ? Prim::Kind::Sprite : Prim::Kind::Box;
                point(words[i + 1], prim.box.x, prim.box.y);
                if (textured) {
                    prim.u = words[i + 2] & 255;
                    prim.v = (words[i + 2] >> 8) & 255;
                    prim.clut = std::uint16_t(words[i + 2] >> 16);
                    if (op & 1) prim.rgb = {128, 128, 128};
                }
                constexpr int fixed[]{0, 1, 8, 16};
                const auto wh = size ? 0u : words[i + need - 1];
                prim.box.w = size ? fixed[size] : int(wh & 0xFFFFu);
                prim.box.h = size ? fixed[size] : int(wh >> 16);
                out.push_back(prim);
                i += need;
            } else if ((op & 0xE8) == 0x40) { // single lines, flat or shaded
                const unsigned need = (op & 0x10) ? 4u : 3u;
                if (left < need) return false;
                prim.kind = Prim::Kind::Line;
                int x = 0, y = 0;
                point(words[i + 1], prim.box.x, prim.box.y);
                point(words[i + need - 1], x, y);
                prim.box.w = x - prim.box.x;
                prim.box.h = y - prim.box.y;
                out.push_back(prim);
                i += need;
            } else {
                return false;
            }
        }
        at = header & 0xFFFFFFu;
    }
    return false;
}

struct Sheet {
    int x = 0, y = 0, width = 0, height = 0; // VRAM words
};

Sheet sheet(int entry) {
    const auto at = kPictureTable + 32u * entry + 16u;
    return {read16(at), read16(at + 2), read16(at + 4), read16(at + 6)};
}

// Position of a 4 bit sprite inside a sheet of the given size.
bool cell(const Prim &p, int entry, int width, int height, int &x, int &y) {
    const Sheet s = sheet(entry);
    if (p.depth() != 0 || s.width != width || s.height != height) return false;
    x = p.texelX() - s.x * 4;
    y = p.texelY() - s.y;
    return x >= 0 && y >= 0 && x + p.box.w <= width * 4 && y + p.box.h <= height;
}

bool command(const Prim &p, StoryCommand &out) {
    int x, y;
    if (p.box.w != 64 || p.box.h != 16 || !cell(p, kCommandSheet, 32, 64, x, y)) return false;
    if ((x != 0 && x != 64) || y > 32 || y % 16) return false;
    using C = StoryCommand;
    constexpr C sheetOrder[2][3]{{C::Look, C::Talk, C::Item}, {C::Save, C::Move, C::Cue}};
    out = sheetOrder[x / 64][y / 16];
    return true;
}

// A 64x64 cue or object picture has a file entry of its own.
bool itemPicture(const Prim &p) {
    if (p.box.w != 64 || p.box.h != 64 || p.depth() != 0) return false;
    for (int i = 0; i < kPictureEntries; ++i) {
        const Sheet s = sheet(i);
        if (s.width == 16 && s.height == 64 && s.x * 4 == p.texelX() && s.y == p.texelY())
            return true;
    }
    return false;
}

struct Piece {
    int x = 0, y = 0, w = 0, h = 0; // texels
    int dx = 0, dy = 0;             // in the composed picture
    std::uint16_t clut = 0;

    bool sameTexels(const Piece &o) const {
        return x == o.x && y == o.y && w == o.w && h == o.h && clut == o.clut;
    }
};

// A picture to prepare: one sprite, or several that the game places side by side or on top.
struct Composite {
    StoryPicture picture;
    std::vector<Piece> pieces;
    int depth = 0, blend = 0;
    bool semi = false;
};

struct Source {
    std::uint64_t key = 0;
    picture::Kind kind = picture::Kind::Photo;
    int factor = 4;
    std::shared_ptr<const MenuImage> image;
};

struct Draft {
    StoryFrame frame;
    std::vector<Source> sources; // one for each StoryPicture, in order
    float aspect = 4.f / 3.f;
    picture::Look look{};
    bool blank = false;          // prepare the pictures, but the screen is still black
    unsigned generation = 0;
};

Composite composite(const Prim &p) {
    Composite c;
    c.picture.box = p.box;
    c.picture.tint = p.rgb;
    c.depth = p.depth();
    c.blend = p.blend();
    c.semi = p.semi;
    if (p.semi && (p.blend() == 1 || p.blend() == 3)) c.picture.blend = StoryBlend::Add;
    if (p.semi && p.blend() == 2) c.picture.blend = StoryBlend::Subtract;
    c.pieces.push_back({p.texelX(), p.texelY(), p.box.w, p.box.h, 0, 0, p.clut});
    return c;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) {
    return (hash ^ value) * 0x100000001B3ull;
}

// Contents of everything the picture is made of, so that it is decoded once.
bool contentKey(const Composite &c, const std::uint16_t *vram, std::uint64_t &key) {
    const int perWord = c.depth == 0 ? 4 : c.depth == 1 ? 2 : 1;
    const int colours = c.depth == 0 ? 16 : c.depth == 1 ? 256 : 0;
    key = mix(mix(0xCBF29CE484222325ull,
                  unsigned(int(c.picture.role) * 64 + c.depth * 16 + c.blend * 2 + c.semi)),
              unsigned(c.picture.box.w * 1024 + c.picture.box.h));
    for (const Piece &piece : c.pieces) {
        const int first = piece.x / perWord, last = (piece.x + piece.w - 1) / perWord;
        const int clutX = (piece.clut & 63) * 16, clutY = (piece.clut >> 6) & 511;
        if (piece.w < 1 || piece.h < 1 || first < 0 || last >= 1024 || piece.y < 0 ||
            piece.y + piece.h > 512 || clutX + colours > 1024)
            return false;
        key = mix(mix(key, unsigned(piece.dx * 4096 + piece.dy)), unsigned(piece.w * 1024 + piece.h));
        for (int i = 0; i < colours; ++i)
            key = mix(key, vram[clutY * 1024 + clutX + i]);
        for (int y = piece.y; y < piece.y + piece.h; ++y)
            for (int x = first; x <= last; ++x)
                key = mix(key, vram[y * 1024 + x]);
    }
    return true;
}

// Some small pictures are painted words. They are known by the texels of their TIM, and by
// their place in it if it is a sheet of several.
std::string paintOf(const Composite &c, const std::uint16_t *vram) {
    const auto &box = c.picture.box;
    if (c.picture.role != StoryPictureRole::Sprite || c.depth != 1 || box.w < 48 || box.h > 64)
        return {};
    const Piece &piece = c.pieces[0];
    for (int i = 0; i < kPictureEntries; ++i) {
        const Sheet s = sheet(i);
        const int u = piece.x - s.x * 2, v = piece.y - s.y;
        if (s.x < 0 || s.y < 0 || s.width < 1 || s.height < 1 || s.x + s.width > 1024 ||
            s.y + s.height > 512 || u < 0 || v < 0 || u >= s.width * 2 || v >= s.height)
            continue;
        std::uint64_t key = 0xCBF29CE484222325ull;
        for (int y = s.y; y < s.y + s.height; ++y)
            for (int x = s.x; x < s.x + s.width; ++x)
                key = mix(key, vram[y * 1024 + x]);
        char out[48];
        const int length = std::snprintf(out, sizeof out, "paint:%016llx",
                                         static_cast<unsigned long long>(key));
        if (u || v) std::snprintf(out + length, sizeof out - length, "@%d,%d", u, v);
        return out;
    }
    return {};
}

std::shared_ptr<const MenuImage> decode(const Composite &c, const std::uint16_t *vram) {
    const int perWord = c.depth == 0 ? 4 : c.depth == 1 ? 2 : 1;
    const int bits = 16 / perWord;
    const auto role = c.picture.role;
    const bool solid = role == StoryPictureRole::Backdrop || role == StoryPictureRole::Map;
    auto image = std::make_shared<MenuImage>();
    image->width = c.picture.box.w;
    image->height = c.picture.box.h;
    image->pixels.assign(std::size_t(image->width) * image->height * 4, 0);
    for (const Piece &piece : c.pieces) {
        const std::uint16_t *clut =
            vram + ((piece.clut >> 6) & 511) * 1024 + (piece.clut & 63) * 16;
        for (int y = 0; y < piece.h; ++y) {
            if (piece.dy + y >= image->height) break;
            const std::uint16_t *line = vram + (piece.y + y) * 1024;
            std::uint8_t *out =
                image->pixels.data() + (std::size_t(piece.dy + y) * image->width + piece.dx) * 4;
            for (int x = 0; x < piece.w && piece.dx + x < image->width; ++x, out += 4) {
                const int texel = piece.x + x;
                unsigned word = line[texel / perWord];
                if (c.depth < 2) word = clut[(word >> (texel % perWord * bits)) & ((1 << bits) - 1)];
                if (!word && !solid) continue;
                // Half transparency is in the texel; added pictures are drawn that way.
                unsigned alpha = 255, share = 1;
                if (c.semi && (word & 0x8000u)) {
                    if (c.blend == 0) alpha = 128, share = 2;
                    else if (c.blend == 3) share = 4;
                }
                for (int i = 0; i < 3; ++i)
                    out[i] = std::uint8_t(((word >> (5 * i)) & 31u) * 255u / 31u / share);
                out[3] = std::uint8_t(alpha);
            }
        }
    }
    return image;
}

picture::Kind kindOf(const Composite &c) {
    using R = StoryPictureRole;
    const auto role = c.picture.role;
    const auto &box = c.picture.box;
    if (role == R::Backdrop || role == R::Map || role == R::Fog || role == R::Item)
        return picture::Kind::Photo;
    if (role == R::Cursor) return picture::Kind::Cutout;
    if (c.picture.blend == StoryBlend::Add || (c.depth == 1 && box.h <= 80 && box.w >= 64))
        return picture::Kind::Ink;
    return picture::Kind::Cutout;
}

// The backgrounds, the panorama and the fog come in slices of one texture page each.
// A slice that is joined to another keeps its place in the list, empty.
void joinSlices(std::vector<Composite> &pictures, const std::vector<bool> &large) {
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < pictures.size(); ++i)
        if (large[i]) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        return pictures[a].picture.box.x < pictures[b].picture.box.x;
    });
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (pictures[order[i]].pieces.empty()) continue;
        Composite joined = std::exchange(pictures[order[i]], {});
        std::size_t earliest = order[i];
        for (std::size_t j = i + 1; j < order.size(); ++j) {
            Composite &next = pictures[order[j]];
            const auto &a = joined.picture, &b = next.picture;
            if (next.pieces.empty() || b.box.x != a.box.x + a.box.w || b.box.y != a.box.y ||
                b.box.h != a.box.h || b.tint != a.tint || b.blend != a.blend ||
                next.depth != joined.depth || next.semi != joined.semi)
                continue;
            for (Piece piece : next.pieces) {
                piece.dx += joined.picture.box.w;
                joined.pieces.push_back(piece);
            }
            joined.picture.box.w += b.box.w;
            next.pieces.clear();
            earliest = std::min(earliest, order[j]);
        }
        pictures[earliest] = std::move(joined);
    }
}

// A strip that shows the same slices over and over is one period of it, repeated.
void findPeriod(Composite &c) {
    const std::size_t n = c.pieces.size();
    for (std::size_t period = 1; period < n; ++period) {
        bool repeats = n % period == 0;
        for (std::size_t i = period; repeats && i < n; ++i)
            repeats = c.pieces[i].sameTexels(c.pieces[i % period]);
        if (!repeats) continue;
        c.picture.box.w = c.pieces[period].dx;
        c.pieces.resize(period);
        c.picture.role = StoryPictureRole::Fog;
        return;
    }
}

float lightOf(const std::array<std::uint8_t, 3> &rgb, float unit) {
    return std::max({rgb[0], rgb[1], rgb[2]}) / unit;
}

bool inside(const StoryBox &outer, const StoryBox &b) {
    return b.x >= outer.x && b.y >= outer.y && b.x + b.w <= outer.x + outer.w &&
           b.y + b.h <= outer.y + outer.h;
}

bool onOutline(const StoryBox &box, const Prim &line) {
    const int right = box.x + box.w - 1, bottom = box.y + box.h - 1;
    const int x = line.box.x, y = line.box.y, u = x + line.box.w, v = y + line.box.h;
    if (std::min(x, u) < box.x || std::max(x, u) > right || std::min(y, v) < box.y ||
        std::max(y, v) > bottom)
        return false;
    return (x == u && (x == box.x || x == right)) || (y == v && (y == box.y || y == bottom));
}

struct Glyph {
    int x = 0, y = 0, w = 0;
    unsigned char code = 0;
    float light = 1;
    std::size_t prim = 0;
};

// Sprites of one line, left to right. The pen moves a pixel less than the width of each
// glyph; a space adds three. A wide gap starts another run at its own place.
std::vector<StoryText> runs(std::vector<Glyph> line) {
    std::stable_sort(line.begin(), line.end(),
                     [](const Glyph &a, const Glyph &b) { return a.x < b.x; });
    std::vector<StoryText> out;
    int pen = 0;
    for (const Glyph &g : line) {
        const int gap = g.x - pen;
        if (out.empty() || gap > 12) out.push_back({g.x, g.y, {}, g.light});
        else if (gap >= 2) out.back().text.append(std::size_t(std::max(1, (gap + 1) / 3)), ' ');
        out.back().text.push_back(char(g.code));
        pen = g.x + g.w - 1;
    }
    return out;
}

class Reader {
public:
    void read(const std::vector<Prim> &prims, const std::vector<TextTask> &tasks);
    bool finish(const std::uint16_t *vram, Draft &draft);

private:
    enum class Role : std::uint8_t { Plain, Glyph, Used, Window, Highlight, Picture, Plaque,
                                     Status, Equipped };
    void findWindows(const std::vector<Prim> &prims);
    void findStatus(const std::vector<Prim> &prims);
    void findSprites(const std::vector<Prim> &prims);
    void findPassages(const std::vector<TextTask> &tasks);
    bool claim(const TextTask &task, const Page &page);
    void emit(const std::vector<Prim> &prims);

    std::vector<Role> roles_;
    std::vector<std::size_t> slot_; // index of the picture or window a primitive became
    std::vector<Composite> pictures_;
    std::vector<bool> large_;
    std::vector<StoryWindow> windows_;
    std::map<int, std::vector<Glyph>> lines_; // the glyphs no task has claimed, by row
    std::vector<StoryPassage> passages_;
    std::optional<StoryStatus> status_;
    std::vector<std::pair<int, int>> digits_; // position key, digit
    // Elements in drawing order; pictures are indices until they are complete.
    struct Pending {
        std::optional<std::size_t> picture;
        StoryElement element;
    };
    std::vector<Pending> out_;
};

void Reader::findWindows(const std::vector<Prim> &prims) {
    for (std::size_t i = 0; i < prims.size(); ++i) {
        const Prim &p = prims[i];
        if (p.kind != Prim::Kind::Box || !p.semi || lightOf(p.rgb, 1) > 16 || p.box.w < 40 ||
            p.box.h < 24)
            continue;
        std::vector<std::size_t> frame;
        for (std::size_t j = 0; j < prims.size(); ++j)
            if (prims[j].kind == Prim::Kind::Line && roles_[j] == Role::Plain &&
                onOutline(p.box, prims[j]))
                frame.push_back(j);
        if (frame.size() < 4) continue;
        roles_[i] = Role::Window;
        slot_[i] = windows_.size();
        windows_.push_back({p.box, lightOf(prims[frame[0]].rgb, 255)});
        for (const auto j : frame) roles_[j] = Role::Used;
    }
    for (std::size_t i = 0; i < prims.size(); ++i) {
        const Prim &p = prims[i];
        if (p.kind != Prim::Kind::Box || !p.semi || p.box.h > 16 || p.rgb[0] < 32 ||
            p.rgb[1] > 8 || p.rgb[2] > 8)
            continue;
        for (const auto &window : windows_)
            if (inside(window.box, p.box)) roles_[i] = Role::Highlight;
    }
}

void Reader::findStatus(const std::vector<Prim> &prims) {
    int x, y;
    for (std::size_t i = 0; i < prims.size(); ++i) {
        const Prim &p = prims[i];
        if (p.kind == Prim::Kind::Sprite && p.box.w == 128 && p.box.h == 48 &&
            cell(p, kStatusSheet, 32, 64, x, y) && x == 0 && y == 0) {
            status_.emplace();
            status_->box = {p.box.x, p.box.y, 144, 48};
            status_->light = lightOf(p.rgb, 128);
            roles_[i] = Role::Status;
        }
    }
    if (!status_) return;
    const StoryBox panel = status_->box;
    for (std::size_t i = 0; i < prims.size(); ++i) {
        const Prim &p = prims[i];
        if (p.kind == Prim::Kind::Box && !p.semi && inside(panel, p.box)) {
            status_->bars.push_back({p.box, p.rgb[1] > p.rgb[0]});
            roles_[i] = Role::Used;
        }
        if (p.kind != Prim::Kind::Sprite || !inside(panel, p.box) ||
            !cell(p, kStatusSheet, 32, 64, x, y) || y < 48)
            continue;
        roles_[i] = Role::Used;
        if (p.box.w == 8 && p.box.h == 8 && x >= 48) {
            const int row = std::clamp((p.box.y - panel.y) / 16, 0, 2);
            digits_.push_back({row * 1024 + p.box.x, (x - 40) / 8 % 10});
        }
    }
    std::sort(digits_.begin(), digits_.end());
    for (const auto &[at, digit] : digits_) {
        const int row = std::clamp(at / 1024, 0, 2);
        status_->value[row] = status_->value[row] * 10 + digit;
    }
}

void Reader::findSprites(const std::vector<Prim> &prims) {
    for (std::size_t i = 0; i < prims.size(); ++i) {
        const Prim &p = prims[i];
        if (p.kind != Prim::Kind::Sprite || roles_[i] != Role::Plain) continue;
        int x, y;
        StoryCommand cmd;
        if (!p.semi && p.box.h == 13 && p.box.w <= 16 && cell(p, kFontSheet, 64, 128, x, y) &&
            x % 16 == 0 && y % 16 == 0) {
            roles_[i] = Role::Glyph;
            lines_[p.box.y].push_back({p.box.x, p.box.y, p.box.w,
                                       static_cast<unsigned char>(y + x / 16),
                                       lightOf(p.rgb, 128), i});
        } else if (command(p, cmd)) {
            roles_[i] = Role::Plaque;
        } else if (p.box.w == 16 && p.box.h == 16 && cell(p, kCommandSheet, 32, 64, x, y) &&
                   y == 48 && x == 64) {
            roles_[i] = Role::Equipped;
        } else {
            const bool cursor = p.box.w == 16 && p.box.h == 16 &&
                                cell(p, kCommandSheet, 32, 64, x, y) && y == 48 && x == 80;
            Composite next = composite(p);
            if (cursor) next.picture.role = StoryPictureRole::Cursor;
            else if (itemPicture(p)) next.picture.role = StoryPictureRole::Item;

            // Eyes and mouth are small sprites on top of the portrait.
            bool patch = false;
            if (p.depth() == 1 && !p.semi && p.box.w <= 64 && p.box.h <= 32) {
                for (Composite &under : pictures_) {
                    const auto &box = under.picture.box;
                    if (under.depth != 1 || under.semi || box.h < 150 || box.w >= 320 ||
                        !inside(box, p.box))
                        continue;
                    Piece piece = next.pieces[0];
                    piece.dx = p.box.x - box.x;
                    piece.dy = p.box.y - box.y;
                    under.pieces.push_back(piece);
                    patch = true;
                    break;
                }
            }
            if (patch) {
                roles_[i] = Role::Used;
                continue;
            }
            roles_[i] = Role::Picture;
            slot_[i] = pictures_.size();
            pictures_.push_back(std::move(next));
            // A wide line of painted words comes in two slices as the backgrounds do.
            large_.push_back(p.box.h >= 128 || (p.depth() == 1 && p.semi && p.box.h == 64));
        }
    }
}

// The game puts each glyph exactly where the pen is, so a page is on screen only if every
// one of its characters is found at its place.
bool Reader::claim(const TextTask &task, const Page &page) {
    std::vector<std::pair<int, std::size_t>> found; // row, index in it
    int x = task.x, y = task.y;
    for (const std::string &part : page.parts) {
        for (const unsigned char c : part) {
            if (c == '\n') {
                x = task.x;
                y += task.pitch;
            } else if (c == ' ') {
                x += task.space;
            } else {
                const auto row = lines_.find(y);
                if (row == lines_.end()) return false;
                const auto &glyphs = row->second;
                const auto at = std::find_if(glyphs.begin(), glyphs.end(), [&](const Glyph &g) {
                    return g.x == x && g.code == cellOf(c);
                });
                if (at == glyphs.end()) return false;
                found.emplace_back(y, std::size_t(at - glyphs.begin()));
                x += at->w - 1;
            }
        }
    }
    if (found.empty()) return false;
    // More glyphs right after it: a longer page that begins the same way.
    if (const auto row = lines_.find(y); row != lines_.end())
        for (const Glyph &g : row->second)
            if (g.x == x) return false;

    StoryPassage passage{task.x, task.y, task.pitch, page.parts, {}};
    std::map<int, std::vector<Glyph>> claimed;
    for (const auto &[row, index] : found) {
        const Glyph &g = lines_[row][index];
        claimed[row].push_back(g);
        slot_[g.prim] = passages_.size() + 1;
    }
    for (auto &[row, glyphs] : claimed) {
        std::erase_if(lines_[row], [&](const Glyph &g) { return slot_[g.prim] != 0; });
        if (lines_[row].empty()) lines_.erase(row);
        for (auto &run : runs(std::move(glyphs))) passage.runs.push_back(std::move(run));
    }
    passages_.push_back(std::move(passage));
    return true;
}

// The task may already point at the next page while its last one is still on screen, so
// the pages before it are tried as well.
void Reader::findPassages(const std::vector<TextTask> &tasks) {
    for (const bool closed : {false, true}) {
        for (const TextTask &task : tasks) {
            if ((task.state == 0) != closed || lines_.empty() || claim(task, readPage(task.page)))
                continue;
            std::uint32_t at = task.text;
            for (int pages = 0; at && pages < 64; ++pages) {
                const Page page = readPage(at);
                if (claim(task, page)) break;
                at = page.next;
            }
        }
    }
}

void Reader::emit(const std::vector<Prim> &prims) {
    const auto add = [&](StoryElement element) { out_.push_back({{}, std::move(element)}); };
    for (std::size_t i = 0; i < prims.size(); ++i) {
        const Prim &p = prims[i];
        switch (roles_[i]) {
        case Role::Window:
            add(windows_[slot_[i]]);
            // Under the words, not over them as the game draws it.
            for (std::size_t j = 0; j < prims.size(); ++j)
                if (roles_[j] == Role::Highlight && inside(p.box, prims[j].box))
                    add(StoryHighlight{prims[j].box});
            break;
        case Role::Picture:
            if (!pictures_[slot_[i]].pieces.empty()) out_.push_back({slot_[i], {}});
            break;
        case Role::Glyph: {
            if (slot_[i]) {
                StoryPassage &passage = passages_[slot_[i] - 1];
                if (!passage.runs.empty()) add(std::move(passage)); // once, at its first glyph
                break;
            }
            const auto line = lines_.find(p.box.y);
            if (line == lines_.end()) break;
            for (auto &run : runs(std::move(line->second))) add(std::move(run));
            lines_.erase(line);
            break;
        }
        case Role::Plaque: {
            StoryCommand cmd{};
            command(p, cmd);
            add(StoryPlaque{p.box, cmd, lightOf(p.rgb, 128)});
            break;
        }
        case Role::Status:
            add(*status_);
            break;
        case Role::Equipped:
            add(StoryEquipped{p.box, lightOf(p.rgb, 128)});
            break;
        case Role::Plain:
            if (p.kind == Prim::Kind::Box) {
                const auto blend = !p.semi                             ? StoryBlend::Over
                                   : p.blend() == 0                    ? StoryBlend::Half
                                   : p.blend() == 2                    ? StoryBlend::Subtract
                                                                       : StoryBlend::Add;
                add(StoryShade{p.box, p.rgb, blend});
            } else if (p.kind == Prim::Kind::Line) {
                add(StoryLine{p.box.x, p.box.y, p.box.x + p.box.w, p.box.y + p.box.h, p.rgb});
            }
            break;
        case Role::Used:
        case Role::Highlight:
            break;
        }
    }
}

void Reader::read(const std::vector<Prim> &prims, const std::vector<TextTask> &tasks) {
    roles_.assign(prims.size(), Role::Plain);
    slot_.assign(prims.size(), 0);
    findWindows(prims);
    findStatus(prims);
    findSprites(prims);
    findPassages(tasks);
    joinSlices(pictures_, large_);
    emit(prims);
}

// What a picture is, once its slices are together, and the texels to prepare.
bool Reader::finish(const std::uint16_t *vram, Draft &draft) {
    using R = StoryPictureRole;
    for (Composite &c : pictures_) {
        if (c.pieces.empty()) continue;
        auto &picture = c.picture;
        const auto &box = picture.box;
        if (picture.role != R::Sprite) continue;
        if (box.h >= 200) findPeriod(c);
        if (picture.role == R::Sprite && box.x <= 0 && box.y <= 0 && box.x + box.w >= 320 &&
            box.y + box.h >= 240) {
            picture.role = box.w > 320 ? R::Map : R::Backdrop;
            draft.frame.map |= picture.role == R::Map;
            // Some are a line taller than the screen, which would spoil their widening.
            if (picture.role == R::Backdrop && box.y == 0) picture.box.h = 240;
        }
    }
    static std::map<std::uint64_t, std::shared_ptr<const MenuImage>> decoded; // this thread's
    if (decoded.size() > 64) decoded.clear();
    for (Pending &pending : out_) {
        if (!pending.picture) {
            draft.frame.elements.push_back(std::move(pending.element));
            continue;
        }
        Composite &c = pictures_[*pending.picture];
        Source source;
        if (!contentKey(c, vram, source.key)) return false;
        source.kind = kindOf(c);
        source.factor = c.picture.role == R::Item || c.picture.role == R::Cursor ? 6 : 4;
        auto &image = decoded[source.key];
        if (!image) image = decode(c, vram);
        source.image = image;
        c.picture.paint = paintOf(c, vram);
        draft.frame.elements.push_back(c.picture);
        draft.sources.push_back(std::move(source));
    }
    return true;
}

std::atomic<std::shared_ptr<const StoryFrame>> published;
std::atomic<float> view{4.f / 3.f};
std::mutex publishing;
unsigned generation = 0; // under publishing
bool active = false;     // game thread

void publish(std::shared_ptr<const StoryFrame> frame, unsigned from) {
    std::lock_guard lock(publishing);
    if (from == generation) published.store(std::move(frame));
}

// Enlarging takes tens of milliseconds, so it has its own thread. Only the newest
// description waits for it, and it is shown complete or not at all.
class Worker {
public:
    void submit(Draft draft) {
        {
            std::lock_guard lock(mutex_);
            next_ = std::move(draft);
        }
        wake_.notify_one();
    }

private:
    struct Prepared {
        std::shared_ptr<const MenuImage> art, wide;
        float aspect = 0;
        std::uint64_t used = 0;
    };

    void run(std::stop_token stop) {
        for (;;) {
            Draft draft;
            {
                std::unique_lock lock(mutex_);
                if (!wake_.wait(lock, stop, [&] { return next_.has_value(); })) return;
                draft = std::move(*next_);
                next_.reset();
            }
            prepare(draft);
            if (draft.blank) draft.frame = {};
            publish(std::make_shared<const StoryFrame>(std::move(draft.frame)), draft.generation);
        }
    }

    void prepare(Draft &draft) {
        std::size_t index = 0;
        ++clock_;
        for (auto &element : draft.frame.elements) {
            auto *picture = std::get_if<StoryPicture>(&element);
            if (!picture) continue;
            const Source &source = draft.sources[index++];
            Prepared &ready = cache_[{source.key, int(source.kind), source.factor, int(draft.look)}];
            if (!ready.art) {
                ready.art = std::make_shared<const MenuImage>(
                    picture::enlarge(*source.image, source.factor, source.kind, draft.look));
                bytes_ += ready.art->pixels.size();
            }
            ready.used = clock_;
            picture->art = ready.art;
            if (picture->role != StoryPictureRole::Backdrop || draft.aspect < 1.34f) continue;
            if (!ready.wide || ready.aspect != draft.aspect) {
                if (ready.wide) bytes_ -= ready.wide->pixels.size();
                ready.wide = std::make_shared<const MenuImage>(
                    picture::widen(*ready.art, draft.aspect));
                ready.aspect = draft.aspect;
                bytes_ += ready.wide->pixels.size();
            }
            picture->wide = ready.wide;
        }
        trim();
    }

    void trim() {
        while (bytes_ > 192u << 20) {
            auto oldest = std::min_element(cache_.begin(), cache_.end(), [](auto &a, auto &b) {
                return a.second.used < b.second.used;
            });
            if (oldest == cache_.end() || oldest->second.used == clock_) return;
            if (oldest->second.art) bytes_ -= oldest->second.art->pixels.size();
            if (oldest->second.wide) bytes_ -= oldest->second.wide->pixels.size();
            cache_.erase(oldest);
        }
    }

    std::map<std::tuple<std::uint64_t, int, int, int>, Prepared> cache_;
    std::size_t bytes_ = 0;
    std::uint64_t clock_ = 0;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<Draft> next_;
    std::jthread thread_{[this](std::stop_token stop) { run(stop); }};
};

Worker &worker() {
    static Worker instance;
    return instance;
}

GpuDisplayInfo display() {
    GpuDisplayInfo info{};
    gpu_get_display_info(&info);
    return info;
}

} // namespace

bool isStoryDraw(std::uint32_t returnAddress) {
    return std::find(kStoryReturns.begin(), kStoryReturns.end(), returnAddress) !=
               kStoryReturns.end() &&
           storyMode(read32(kMode));
}

void captureStory(std::uint32_t orderingTable) {
    std::vector<Prim> prims;
    Reader reader;
    Draft draft;
    const auto *vram = gpu_get_vram();
    if (!vram || psx_mod_read_half(kDisplayWidth) != 320 ||
        psx_mod_read_half(kDisplayHeight) != 240 || !readList(orderingTable, prims)) {
        closeStory();
        return;
    }
    const auto tasks = textTasks();
    reader.read(prims, tasks);
    if (!reader.finish(vram, draft)) {
        closeStory();
        return;
    }
    draft.frame.waiting = textWaits(tasks);
    draft.aspect = view.load();
    draft.look = static_cast<picture::Look>(tableOptions().filter);
    draft.blank = display().disabled;
    {
        std::lock_guard lock(publishing);
        draft.generation = generation;
    }
    active = true;
    worker().submit(std::move(draft));
}

void checkStory() {
    if (!active) return;
    const auto shown = display();
    // Some scenes play a movie by writing to the screen, with no ordering table.
    if (!storyMode(read32(kMode)) || shown.depth24) {
        closeStory();
    } else if (shown.disabled) {
        std::lock_guard lock(publishing);
        ++generation;
        published.store(std::make_shared<const StoryFrame>());
    }
}

void closeStory() {
    if (!active) return;
    active = false;
    std::lock_guard lock(publishing);
    ++generation;
    published.store({});
}

std::shared_ptr<const StoryFrame> currentStory() { return published.load(); }
void setStoryView(float aspect) { view = aspect; }

} // namespace billiards::native
