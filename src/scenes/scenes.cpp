// Backstreet Billiards PC port by djultra64.
#include "scenes.hpp"

#include <cstdint>

#include "psx_memory.h"

// All addresses belong to CAROM2.EXE from SLUS-00659. See README.md.
namespace billiards::scenes {
namespace {

using input::GameplayScene;

// The mode change routine and the mode handler tables identify CAROM2.EXE.
// The boot program overlaps the first range, so a reset is noticed too.
constexpr std::uint32_t kModeCode = 0x8001F730, kModeCodeEnd = 0x8001F77C;
constexpr std::uint32_t kModeCodeHash = 0x10481A04;
constexpr std::uint32_t kModeTables = 0x800B3138, kModeTablesEnd = 0x800B31F0;
constexpr std::uint32_t kModeTablesHash = 0x789FC719;

constexpr std::uint32_t kMode = 0x800E1BD8;
constexpr std::uint32_t kModeFrames = 0x800E1BAC;   // 0 until the mode has loaded
constexpr std::uint32_t kFade = 0x800E1704;         // s16 level, then s16 step

constexpr std::uint32_t kTitleStep = 0x800E170C;    // 1: waiting for Start
constexpr std::uint32_t kTitleLeaving = 0x800E1700;

constexpr std::uint32_t kMenuStep = 0x800E17EC;     // -1: interactive
constexpr std::uint32_t kMenuAutoload = 0x800E14E0;
constexpr std::uint32_t kMenuSlide = 0x800E1814;
constexpr std::uint32_t kMenuLeaving = 0x800E17F4;
constexpr std::uint32_t kMenuCardBusy = 0x800E1D70;

constexpr std::uint32_t kReplay = 0x800E1A64;
constexpr std::uint32_t kIris = 0x800E1C40;
constexpr std::uint32_t kPause = 0x800E1D60;        // 1: menu, 2: confirm, 3: music
constexpr std::uint32_t kPausePad = 0x800E1C64;
constexpr std::uint32_t kPauseWindow = 0x800E18F4;
constexpr std::uint32_t kWindows = 0x800E3168, kWindowSize = 0x6C, kWindowLimit = 8;

constexpr std::uint32_t kBallsMoving = 0x1F800000;
constexpr std::uint32_t kTurnEvent = 0x800E153C;
constexpr std::uint32_t kNotice = 0x800E1CC8, kNotice2 = 0x800E1CCC;
constexpr std::uint32_t kScriptedShot = 0x800E1538;
constexpr std::uint32_t kBankCamera = 0x800E1C18;
constexpr std::uint32_t kCameraMove = 0x800E1CF8;

constexpr std::uint32_t kPlayer = 0x800E1544;
constexpr std::uint32_t kPlayerIsCpu = 0x800C57E8;  // u32[4]
constexpr std::uint32_t kPlayerPad = 0x800B3128;    // u32[4]
constexpr std::uint32_t kPadHeld = 0x80172138;      // u16[8]
constexpr std::uint32_t kTriangle = 0x10;

constexpr std::uint32_t kPhase = 0x800E12B8;
constexpr std::uint32_t kPowerStep = 0x800E1DD0;    // 0: gauge accepts input
constexpr std::uint32_t kFreeCamera = 0x800E1D58;
constexpr std::uint32_t kBallInHand = 0x800E1B74;

std::uint32_t word(std::uint32_t address) {
    std::uint32_t value = 0;
    psx_peek_word(address, &value);
    return value;
}

std::uint32_t hashWords(std::uint32_t begin, std::uint32_t end) {
    std::uint32_t hash = 0x811C9DC5;
    for (; begin != end; begin += 4) hash = (hash ^ word(begin)) * 0x01000193;
    return hash;
}

template <typename... Address>
bool allZero(Address... address) {
    return ((word(address) == 0) && ...);
}

// Fully visible and not fading. Matches do not use this fade.
bool fadeSettled() { return word(kFade) == 128; }

// Game pads 0-3 are port 1 (multitap A-D) and 4-7 are port 2.
// Only the first pad of each port has a known seat.
int seatForPad(std::uint32_t pad) {
    return pad == 0 ? 0 : pad == 4 ? 1 : -1;
}

SceneState show(GameplayScene scene, int seat, bool cueBallInHand = false) {
    return {{scene, seat}, cueBallInHand};
}

SceneState readTitle() {
    if (word(kTitleStep) != 1 || !allZero(kTitleLeaving) || !fadeSettled()) return {};
    return show(GameplayScene::PressStart, input::kMenuSeat);
}

SceneState readMenu() {
    if (word(kMenuStep) != 0xFFFFFFFF || !fadeSettled() ||
        !allZero(kMenuAutoload, kMenuSlide, kMenuLeaving, kMenuCardBusy))
        return {};
    return show(GameplayScene::Menu, input::kMenuSeat);
}

SceneState readPause(std::uint32_t page) {
    const auto window = word(kPauseWindow);
    const int seat = seatForPad(word(kPausePad));
    if (page > 2 || window >= kWindowLimit || seat < 0) return {};
    // The game ignores input until the window is in use and fully open.
    const auto entry = kWindows + window * kWindowSize;
    if (word(entry) == 0 || word(entry + 8) != 1) return {};
    return show(GameplayScene::Menu, seat);
}

SceneState readMatch() {
    if (!allZero(kReplay, kIris)) return {};
    if (const auto page = word(kPause)) return readPause(page);
    // The two lag shots are independent. Their meter is already accepting
    // input while the BANKING notice is fading (0x800721F8).
    if (word(kPhase) == 0 && allZero(kCameraMove, kBankCamera)) {
        for (unsigned i=0; i<2; ++i) {
            if (!allZero(kPowerStep+i*4, kPlayerIsCpu+i*4)) continue;
            const int seat = seatForPad(word(kPlayerPad+i*4));
            if (seat>=0) return show(GameplayScene::ShotPower,seat);
        }
        return {};
    }
    if (!allZero(kBallsMoving, kTurnEvent, kNotice, kNotice2, kScriptedShot, kCameraMove))
        return {};

    const auto player = word(kPlayer);
    if (player >= 4 || word(kPlayerIsCpu + player * 4) != 0) return {};
    const auto pad = word(kPlayerPad + player * 4);
    const int seat = seatForPad(pad);
    if (seat < 0) return {};

    switch (word(kPhase)) {
    case 2: case 3: case 4: {
        if (word(kFreeCamera) != 0) return show(GameplayScene::FreeCamera, seat);
        const bool inHand = word(kBallInHand) != 0;
        // Pads 0 and 4 are both in the low half of an aligned word.
        if (inHand && (word(kPadHeld + pad * 2) & kTriangle) != 0)
            return show(GameplayScene::BallPlacement, seat);
        return show(GameplayScene::Aim, seat, inHand);
    }
    case 5:
        return word(kPowerStep) == 0 ? show(GameplayScene::ShotPower, seat) : SceneState{};
    default:
        return {};
    }
}

bool sameScene(const SceneState& a, const SceneState& b) {
    return a.prompts.scene == b.prompts.scene && a.prompts.seat == b.prompts.seat &&
           a.cueBallInHand == b.cueBallInHand;
}

} // namespace

bool pastFirstLoad() {
    // Only CAROM2.EXE owns these mode variables. The tail of SLUS_006.59
    // overlaps its code while the game is loading.
    if (word(kModeCode)!=0x3C02800Bu || word(kModeTables)!=0x800271E0u) return false;
    const auto mode = word(kMode);
    return mode>1 || (mode==1 && word(kModeFrames) && word(kTitleStep)==1 &&
                      !word(kTitleLeaving) && fadeSettled());
}

SceneState readScene() {
    if (hashWords(kModeCode, kModeCodeEnd) != kModeCodeHash ||
        hashWords(kModeTables, kModeTablesEnd) != kModeTablesHash || word(kModeFrames) == 0)
        return {};
    switch (word(kMode)) {
    case 1: return readTitle();
    case 2: return readMenu();
    case 5: return readMatch();
    // Trick Shot shares the player loop after leaving the setup screen.
    // Its guided examples are filtered by readMatch's scripted-shot check.
    case 10: return word(0x800E1C04) != 0 ? readMatch() : SceneState{};
    default: return {};
    }
}

SceneState SceneDetector::update() {
    const SceneState current = readScene();
    const bool stable = sameScene(current, candidate_);
    candidate_ = current;
    return stable ? current : SceneState{};
}

} // namespace billiards::scenes
