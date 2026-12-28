// Backstreet Billiards PC port by djultra64.
#include "hud_labels.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace billiards::native {
namespace {

using Kind = HudLabelKind;
using Variant = HudLabelVariant;
using Icon = HudLabelIcon;

// SLUS-00659, CAROM2.EXE. 80026D48 calls 80024CE4 with this array
// of { sprite list pointer, count }. Each 16-byte entry supplies its texture
// index, position and UV rectangle to the sprite sorter at 80024A48.
constexpr std::uint32_t kGroups = 0x800C3940u;
constexpr std::uint32_t kTextures = 0x801736D0u;
constexpr std::uint32_t kPage = 0x800E1A84u;
constexpr std::uint32_t kRule = 0x800E12B4u;
constexpr std::uint32_t kArena = 0x800EF968u, kArenaBytes = 48000;
constexpr std::uint32_t kMiniBodies = 0x8017CE28u;
constexpr std::uint32_t kMiniModels = 0x8017C938u;
constexpr std::uint32_t kBallCluts = 0x80184470u;
constexpr int kFront = 1023;
constexpr int kBallCount = 16;

struct Caption {
    int group;
    Kind kind;
    const char* text;
    Variant variant = Variant::Normal;
    int number = -1;
    Icon icon = Icon::None;
};

// Labels and grouping checked against the original sprite lists and atlases.
// Order compound notices before components that also occur on their own.
constexpr Caption captions[] = {
    {168, Kind::Foul, "FOUL\n- ball not hit -"},
    {169, Kind::Foul, "FOUL\n- own ball not hit first -"},
    {170, Kind::Foul, "FOUL\n- lowest ball not hit first -"},
    {171, Kind::Foul, "FOUL\n- miscall -"},
    {172, Kind::Foul, "FOUL\n- out of bounds -"},
    {173, Kind::Foul, "FOUL\n- 8-ball not hit first -"},
    {174, Kind::Foul, "FOUL\n- illegal shot -"},
    {175, Kind::Foul, "FOUL\n- 3 foul -"},
    {176, Kind::Foul, "FOUL\n- no cushion -"},
    {177, Kind::Foul, "FOUL\n- rail not hit -"},
    {178, Kind::Foul, "FOUL\n- 4 balls did not hit rails -"},
    {179, Kind::Foul, "FOUL\n- 3 rails not hit -"},
    {180, Kind::Foul, "FOUL\n- try again -"},
    {1, Kind::Foul, "FOUL\n- ball not hit -"},
    {25, Kind::Foul, "FOUL\n- no cushion -"},
    {26, Kind::Foul, "FOUL\n- 2 balls did not hit rails -"},
    {140, Kind::Foul, "FOUL\n- miscall -"},
    {22, Kind::Heading, "PLAYER 1 WINS", Variant::Normal, 1},
    {23, Kind::Heading, "PLAYER 2 WINS", Variant::Normal, 2},
    {181, Kind::Heading, "PLAYER 3 WINS", Variant::Normal, 3},
    {182, Kind::Heading, "PLAYER 4 WINS", Variant::Normal, 4},
    {192, Kind::Heading, "STAGE CLEAR"},
    {30, Kind::PlayerName, "Player 2", Variant::Normal, 2},
    {31, Kind::PlayerName, "Player 3", Variant::Normal, 3},
    {32, Kind::PlayerName, "Player 4", Variant::Normal, 4},
    {29, Kind::PlayerName, "Player 1", Variant::Normal, 1},
    {159, Kind::PlayerName, "Renaldo"}, {160, Kind::PlayerName, "Gina"},
    {161, Kind::PlayerName, "Bryan"}, {162, Kind::PlayerName, "Teresa"},
    {163, Kind::PlayerName, "Carol"}, {164, Kind::PlayerName, "May"}, {165, Kind::PlayerName, "Won"},
    {166, Kind::PlayerName, "Oscar"}, {167, Kind::PlayerName, "Dean"},
    {197, Kind::Mode, "practice"},
    {126, Kind::Mode, "nine ball"},
    {129, Kind::Mode, "eight ball"},
    {130, Kind::Mode, "rotation"},
    {128, Kind::Mode, "cut throat"},
    {131, Kind::Mode, "14.1 continuous"},
    {132, Kind::Mode, "5 - 9"}, {133, Kind::Mode, "bowlliards"},
    {134, Kind::Mode, "one pocket"},
    {135, Kind::Mode, "4 balls"}, {136, Kind::Mode, "3 balls"},
    {138, Kind::Mode, "1 cushion"}, {139, Kind::Mode, "3 cushion"},
    {127, Kind::Mode, "basic"}, {137, Kind::Mode, "free"},
    {196, Kind::Mode, "trick shot"},
    {198, Kind::Mode, "technical"}, {199, Kind::Mode, "speed"},
    {200, Kind::Mode, "demonstration"},
    {0, Kind::Foul, "SCRATCH"}, {109, Kind::Foul, "Foul"},
    {110, Kind::Foul, "Scratch"},
    {2, Kind::Turn, "PLAYER CHANGE"},
    {27, Kind::Turn, "NEXT INNINGS"},
    {183, Kind::Turn, "NEXT FRAME"},
    {184, Kind::Turn, "SERVE"},
    {20, Kind::Break, "BANKING"},
    {21, Kind::Break, "BREAK SHOT"},
    {34, Kind::BallInHand, "Ball In Hand", Variant::Orange},
    {4, Kind::BallInHand, "Ball In Hand", Variant::Orange},
    {6, Kind::Notice, "CALL SHOT"},
    {13, Kind::Notice, "Call Your Shot", Variant::Orange},
    {19, Kind::Notice, "Call Your Pocket", Variant::Orange},
    {7, Kind::Notice, "SOLIDS"}, {8, Kind::Notice, "STRIPES"},
    {17, Kind::Notice, "-first ball-"},
    {18, Kind::Notice, "-second ball-"},
    {15, Kind::Notice, "STRIKE"}, {16, Kind::Notice, "SPARE"},
    {141, Kind::Notice, "TURKEY"}, {142, Kind::Notice, "PUNCH OUT"},
    {3, Kind::Heading, "YOU WIN"}, {5, Kind::Heading, "YOU LOSE"},
    {24, Kind::Heading, "SET OVER"}, {28, Kind::Heading, "DRAW"},
    {190, Kind::Heading, "READY"}, {191, Kind::Heading, "GO"},
    {193, Kind::Heading, "FINISH"}, {194, Kind::Heading, "FAILURE"},
    {195, Kind::Heading, "EXCELLENT"},
    {107, Kind::Indicator, "CAMERA", Variant::Light, -1, Icon::Camera},
    {108, Kind::Indicator, "CAMERA", Variant::Dark, -1, Icon::Camera},
    {105, Kind::Indicator, "REPLAY", Variant::Light, -1, Icon::Play},
    {106, Kind::Indicator, "REPLAY", Variant::Dark, -1, Icon::Play},
    {251, Kind::Indicator, "DEMO PLAY", Variant::Light},
    {12, Kind::Indicator, "", Variant::Red, -1, Icon::DownOutlineArrow},
    {14, Kind::Indicator, "", Variant::Blue, -1, Icon::DownOutlineArrow},
};

constexpr Caption badges[] = {
    {205, Kind::Free, "free"},
    {48, Kind::TargetBall, "next"},
    {201, Kind::TargetBall, "call"},
    {202, Kind::TargetBall, "stripe"},
    {203, Kind::TargetBall, "solid"},
    {204, Kind::TargetBall, "open table"},
};

std::uint32_t word(std::uint32_t address) { return psx_mod_read_word(address); }
int half(std::uint32_t address) { return psx_mod_read_half(address); }
int signedHalf(std::uint32_t address) { return static_cast<std::int16_t>(half(address)); }

bool validRam(std::uint32_t address, std::uint32_t bytes) {
    return address >= 0x80000000u && address < 0x80200000u && bytes <= 0x80200000u - address;
}

bool empty(LayerRect r) { return r.left > r.right || r.top > r.bottom; }

LayerRect unite(LayerRect a, LayerRect b) {
    if (empty(a))
        return b;
    if (empty(b))
        return a;
    return {std::min(a.left, b.left), std::min(a.top, b.top),
            std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
}

bool sameRect(LayerRect a, LayerRect b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

LayerRect move(LayerRect r, int dx, int dy) {
    return {r.left + dx, r.top + dy, r.right + dx, r.bottom + dy};
}

struct Sprite {
    LayerRect position;
    LayerRect uv;
    int tpage = 0, clut = 0;
    std::array<std::uint8_t, 3> modulation{};
    std::size_t index = 0;
    LayerBlend blend = LayerBlend::Opaque;
};

struct Group {
    std::array<Sprite, 4> pieces;
    std::size_t count = 0;
};

Group readGroup(int id) {
    const auto entry = kGroups + std::uint32_t(id) * 8;
    const auto list = word(entry), count = word(entry + 4);
    Group result{};
    if (!count || count > result.pieces.size() || !validRam(list, count * 16))
        return result;

    for (std::uint32_t i = 0; i < count; ++i) {
        const auto p = list + i * 16;
        const int atlas = half(p);
        if (atlas != 4 && atlas != 36 && atlas != 37)
            return {};
        const auto texture = kTextures + std::uint32_t(atlas) * 32;
        const int u = signedHalf(p + 10) + ((half(texture + 16) & 63) * 4);
        const int v = (half(texture + 18) + signedHalf(p + 12)) & 255;
        const int w = half(p + 6), h = half(p + 8);
        const int x = signedHalf(p + 2), y = signedHalf(p + 4);
        if (u < 0 || u > 511 || w < 1 || h < 1 || u % 256 + w > 256 || v + h > 256)
            return {};
        auto& piece = result.pieces[i];
        piece.position = {x, y, x + w - 1, y + h - 1};
        piece.uv = {u % 256, v, u % 256 + w - 1, v + h - 1};
        piece.tpage = half(texture + 24) + (u >= 256);
        piece.clut = half(texture + 26);
    }
    result.count = count;
    return result;
}

bool at(const LayerVertex& v, float x, float y, float u, float t) {
    return v.x == x && v.y == y && v.u == u && v.v == t;
}

bool extractSprite(const std::vector<LayerPrimitive>& primitives, std::size_t index,
                   std::uint32_t arena, Sprite& out) {
    const auto& a = primitives[index];
    const auto& b = primitives[index + 1];
    if (a.source < arena || a.source >= arena + kArenaBytes || a.source != b.source ||
        a.bucket != kFront || b.bucket != kFront || a.role != LayerRole::Hud || b.role != LayerRole::Hud ||
        a.topology != LayerTopology::Triangle || b.topology != LayerTopology::Triangle ||
        !a.material.textured || !b.material.textured || a.material.rawTexture || a.material.gouraud ||
        a.material.tpage != b.material.tpage || a.material.clut != b.material.clut ||
        a.material.textureWindow || a.material.blend != b.material.blend ||
        (a.material.blend != LayerBlend::Opaque && a.material.blend != LayerBlend::Add))
        return false;

    const auto& av = a.vertices;
    const auto& bv = b.vertices;
    const auto uv = a.material.uvLimits;
    const float x = av[0].x, y = av[0].y, right = bv[2].x, bottom = bv[2].y;
    const float u = float(uv.left) - 0.5f, v = float(uv.top) - 0.5f;
    const float uEnd = float(uv.right) + 0.5f, vEnd = float(uv.bottom) + 0.5f;
    if (right - x != uEnd - u || bottom - y != vEnd - v ||
        !at(av[0], x, y, u, v) || !at(av[1], right, y, uEnd, v) || !at(av[2], x, bottom, u, vEnd) ||
        !at(bv[0], x, bottom, u, vEnd) || !at(bv[1], right, y, uEnd, v) ||
        !at(bv[2], right, bottom, uEnd, vEnd))
        return false;

    out = {{int(x), int(y), int(right) - 1, int(bottom) - 1}, uv,
           a.material.tpage, a.material.clut, av[0].rgb, index, a.material.blend};
    return true;
}

bool sameTexture(const Sprite& sprite, const Sprite& descriptor) {
    // GP0 texture-page bits 5–6 select blending; the remaining bits select
    // the atlas and depth. The notice sorter adds bit 5 to the base page.
    const int tpage = sprite.blend == LayerBlend::Add ? sprite.tpage & ~0x60 : sprite.tpage;
    return tpage == descriptor.tpage && sprite.clut == descriptor.clut && sameRect(sprite.uv, descriptor.uv);
}

struct Match {
    std::array<const Sprite*, 4> pieces{};
    std::size_t count = 0;
};

Match findGroup(const Group& group, const Sprite& first, const std::vector<Sprite>& sprites,
                const std::vector<bool>& hidden) {
    if (!group.count || !sameTexture(first, group.pieces[0]) || hidden[first.index] || hidden[first.index + 1])
        return {};
    const int dx = first.position.left - group.pieces[0].position.left;
    const int dy = first.position.top - group.pieces[0].position.top;
    Match result{};
    result.pieces[0] = &first;
    for (std::size_t i = 1; i < group.count; ++i) {
        const auto& expected = group.pieces[i];
        const auto position = move(expected.position, dx, dy);
        // The sorter submits adjacent pieces from this descriptor in reverse
        // order in its OT. Keep unrelated copies of the same atlas cell intact.
        const auto found = std::find_if(sprites.begin(), sprites.end(), [&](const Sprite& s) {
            return s.index + 2 == result.pieces[i - 1]->index && !hidden[s.index] && !hidden[s.index + 1] &&
                   s.blend == first.blend && s.modulation == first.modulation &&
                   sameTexture(s, expected) && sameRect(s.position, position);
        });
        if (found == sprites.end())
            return {};
        result.pieces[i] = &*found;
    }
    result.count = group.count;
    return result;
}

void addSingleLabel(HudLabels& out, HudLabel label) {
    auto sameKind = std::find_if(out.items.begin(), out.items.end(), [&](const HudLabel& item) {
        return item.kind == label.kind;
    });
    if (sameKind == out.items.end())
        out.items.push_back(std::move(label));
    else if (label.order > sameKind->order)
        *sameKind = std::move(label);
}

void collectTimer(int groupId, Kind kind, const char* name, const std::vector<Sprite>& sprites,
                  HudLabels& out, std::vector<bool>& hidden) {
    // Speed's timer calls (800619CC and 80061A38) draw six additive digits,
    // followed by descriptor 206 or 207 for the separators and the label.
    // The OT reverses that order. Replacing the row requires every piece.
    const auto heading = readGroup(groupId);
    const auto zero = readGroup(58);
    const auto three = readGroup(61);
    if (!heading.count || zero.count != 1 || three.count != 2)
        return;
    constexpr std::array<int, 6> digitX{72, 80, 104, 112, 136, 144};
    for (std::size_t i = 0; i < sprites.size(); ++i) {
        const auto& start = sprites[i];
        if (start.blend != LayerBlend::Opaque || !sameRect(start.position, heading.pieces[0].position))
            continue;
        const auto labelPieces = findGroup(heading, start, sprites, hidden);
        if (!labelPieces.count)
            continue;

        auto next = i + 1;
        auto expectedIndex = start.index + 2;
        const auto take = [&](Sprite descriptor) -> bool {
            if (next >= sprites.size())
                return false;
            const auto& s = sprites[next];
            if (s.index != expectedIndex || hidden[s.index] || hidden[s.index + 1] ||
                s.blend != LayerBlend::Add || s.modulation != start.modulation ||
                !sameRect(s.position, descriptor.position) || !sameTexture(s, descriptor))
                return false;
            ++next;
            expectedIndex += 2;
            return true;
        };

        std::array<char, digitX.size()> digits{};
        const int y = start.position.top;
        for (int slot = int(digits.size()) - 1; slot >= 0 && next < sprites.size(); --slot) {
            const int offset = sprites[next].uv.left - zero.pieces[0].uv.left;
            if (offset < 0 || offset > 72 || offset % 8 != 0)
                break;
            auto digit = zero.pieces[0];
            digit.uv = move(digit.uv, offset, 0);
            const int x = digitX[slot];
            digit.position = {x, y, x + 7, y + 7};
            if (!take(digit))
                break;
            if (offset == 24) {
                // Descriptor 61 submits a second atlas cell at the same
                // position as 3. It belongs to the digit, not another count.
                auto extra = three.pieces[0];
                extra.position = digit.position;
                if (!take(extra))
                    break;
            }
            digits[slot] = char('0' + offset / 8);
        }
        if (!digits.front())
            continue;

        HudLabel label;
        label.kind = kind;
        label.text = name;
        label.value.assign(digits.data(), 2);
        label.value.append("' ").append(digits.data() + 2, 2);
        label.value.append("\" ").append(digits.data() + 4, 2);
        label.modulation = start.modulation;
        label.order = sprites[next - 1].index + 1;
        const auto hide = [&](const Sprite& s) {
            label.bounds = unite(label.bounds, s.position);
            hidden[s.index] = hidden[s.index + 1] = true;
        };
        for (std::size_t j = 0; j < labelPieces.count; ++j)
            hide(*labelPieces.pieces[j]);
        for (std::size_t j = i + 1; j < next; ++j)
            hide(sprites[j]);
        addSingleLabel(out, std::move(label));
    }
}

LayerRect bounds(const LayerPrimitive& primitive) {
    LayerRect result;
    for (const auto& v : primitive.vertices) {
        const int x = int(std::floor(v.x)), y = int(std::floor(v.y));
        result = unite(result, {x, y, x, y});
    }
    return result;
}

bool insideBallHud(LayerRect r) {
    return r.left >= 432 && r.right <= 480 && r.top >= 5 && r.bottom <= 52;
}

struct Miniature {
    std::vector<std::size_t> indices;
    LayerRect rect;
    int number = -1;
};

Miniature findMiniature(const Layers& layers) {
    Miniature icon;
    for (std::size_t i = 0; i < layers.foreground.size(); ++i) {
        const auto& layer = layers.foreground[i];
        if (layer.bucket != kFront || !layer.material.textured ||
            !insideBallHud(bounds(layer)))
            continue;
        const int number = hudMiniatureBall(layer.source, layer.material);
        if (number < 0)
            continue;
        if (icon.number >= 0 && icon.number != number)
            return {};
        icon.number = number;
        icon.indices.push_back(i);
        icon.rect = unite(icon.rect, bounds(layer));
    }
    return icon;
}

bool positionMatches(const Caption& c, const Sprite& sprite, const Group& group) {
    const auto a = sprite.position, b = group.pieces[0].position;
    if (sprite.blend == LayerBlend::Add) {
        // 8005EF58 submits these notices via 80026F10. Its x offset is -160
        // instead of -256, and its fade uses a uniform 0..128 RGB modulation.
        const auto& rgb = sprite.modulation;
        if (rgb[0] != rgb[1] || rgb[0] != rgb[2] || rgb[0] > 128 ||
            !sameRect(a, move(b, 96, 0)))
            return false;
        return c.kind == Kind::Heading || c.kind == Kind::StageNumber || c.kind == Kind::Break || c.kind == Kind::Turn ||
               c.kind == Kind::Foul || c.kind == Kind::Notice;
    }
    switch (c.kind) {
    case Kind::PlayerName:
        return a.top >= 3 && a.bottom < 65;
    case Kind::Mode:
    case Kind::BallInHand:
    case Kind::Free:
    case Kind::TargetBall:
        return sameRect(a, b);
    case Kind::Indicator:
        return c.variant == Variant::Red || c.variant == Variant::Blue || sameRect(a, b);
    default:
        return std::abs(a.left - b.left) <= 64 && std::abs(a.top - b.top) <= 48;
    }
}

void collect(const Caption& caption, const std::vector<Sprite>& sprites, const Miniature& mini,
             HudLabels& out, std::vector<bool>& hidden) {
    const auto group = readGroup(caption.group);
    if (!group.count)
        return;
    for (const auto& first : sprites) {
        if (!positionMatches(caption, first, group))
            continue;
        const auto matched = findGroup(group, first, sprites, hidden);
        if (!matched.count)
            continue;

        HudLabel label;
        label.kind = caption.kind;
        label.text = caption.text;
        label.variant = caption.variant;
        label.iconKind = caption.icon;
        label.number = caption.number;
        label.modulation = first.modulation;
        label.order = first.index + 1;
        if (first.blend == LayerBlend::Add)
            label.opacity = float(first.modulation[0]) / 128.0f;
        const bool badge = caption.kind == Kind::Free || caption.kind == Kind::TargetBall;
        if (badge) {
            // The sorter receives the upcoming/lowest ball for group 48 and
            // the called or eligible ball for the other framed groups.
            const auto expected = word(caption.group == 48 ? 0x800E1D78u : 0x800E1C58u);
            if (mini.number <= 0 || expected != std::uint32_t(mini.number))
                continue;
            label.number = mini.number;
            label.icon = mini.rect;
        }
        for (std::size_t j = 0; j < matched.count; ++j) {
            const auto& s = *matched.pieces[j];
            auto& region = badge && j > 0 ? label.panel : label.bounds;
            region = unite(region, s.position);
            hidden[s.index] = hidden[s.index + 1] = true;
        }
        if (badge) {
            for (auto i : mini.indices) {
                hidden[i] = true;
                label.order = std::max(label.order, i);
            }
        }
        if (label.opacity <= 0)
            continue;
        if (label.kind == Kind::StageNumber)
            addSingleLabel(out, std::move(label));
        else
            out.items.push_back(std::move(label));
    }
}

} // namespace

int hudMiniatureBall(std::uint32_t source, const LayerMaterial& material) {
    const auto page = word(kPage);
    if (page > 1 || !material.textured)
        return -1;
    // Dedicated flat illuminated ball body, one FT4 per ball and OT page.
    const auto firstBody = kMiniBodies + page * (kBallCount * 40) + 4;
    const bool bodyPage = material.tpage == 0x28 || material.tpage == 0x29 || material.tpage == 0x38;
    if (bodyPage && source >= firstBody && source < firstBody + kBallCount * 40) {
        const auto offset = source - firstBody;
        const int ball = int(offset / 40);
        if (offset % 40 == 0 && material.clut == half(kBallCluts + 2 * std::uint32_t(ball)))
            return ball;
    }

    // The numbered faces use their own model array, different from the
    // table-ball array. Gs emits a GT4 at +64 or +116 of each 168-byte record.
    if (!material.gouraud || source < 0x80180000u)
        return -1;
    for (int ball = 0; ball < kBallCount; ++ball) {
        const auto model = word(kMiniModels + 16 * std::uint32_t(ball) + 8);
        if (!validRam(model, 12))
            continue;
        const auto firstFace = model + 12 + 64 + page * 52 + 4;
        if (source < firstFace || (source - firstFace) % 168 != 0)
            continue;
        const auto count = word(model + 8);
        if (count && count <= 64 && validRam(model, 12 + count * 168) &&
            (source - firstFace) / 168 < count &&
            material.clut == half(source + 10) && material.tpage == (half(source + 22) & 0x1FF))
            return ball;
    }
    return -1;
}

void readHudLabels(const Layers& layers, HudLabels& out, std::vector<bool>& hidden) {
    out.items.clear();
    hidden.resize(layers.foreground.size(), false);
    const auto page = word(kPage);
    if (layers.error != LayerCaptureError::None || layers.width != 512 || layers.height != 240 ||
        page > 1 || word(0x8007C528u) != 0x27BDFF70u)
        return;

    std::vector<Sprite> sprites;
    for (std::size_t i = 0; i + 1 < layers.foreground.size(); ++i) {
        Sprite sprite;
        if (extractSprite(layers.foreground, i, kArena + page * kArenaBytes, sprite)) {
            sprites.push_back(sprite);
            ++i;
        }
    }
    if (sprites.empty())
        return;

    if (word(kRule) == 20u) {
        collectTimer(206, Kind::TotalTime, "TOTAL", sprites, out, hidden);
        collectTimer(207, Kind::StageTime, "TIME", sprites, out, hidden);
    }

    const auto mini = findMiniature(layers);
    for (const auto& entry : badges)
        collect(entry, sprites, mini, out, hidden);
    for (const auto& entry : captions)
        collect(entry, sprites, mini, out, hidden);
    for (int stage = 1; stage <= 5; ++stage) {
        const auto text = "STAGE " + std::to_string(stage);
        collect({184 + stage, Kind::StageNumber, text.c_str(), Variant::Normal, stage},
                sprites, mini, out, hidden);
    }
    for (int number = 1; number <= 15; ++number) {
        const auto text = "-Ball Pocket " + std::to_string(number) + "-";
        collect({110 + number, Kind::Notice, text.c_str(), Variant::Normal, number},
                sprites, mini, out, hidden);
    }
    std::sort(out.items.begin(), out.items.end(), [](const HudLabel& a, const HudLabel& b) {
        return a.order < b.order;
    });
}

} // namespace billiards::native
