/* Native widescreen for Backstreet Billiards (USA, SLUS-00659).
 *
 * Presentation only. The table, ball physics, AI, camera, projection distance
 * and draw order stay stock; the host reveals more of the same projection at
 * each side. Every guest-visible decision changed here or by the sites in
 * game.toml is a render verdict. See README.md for the evidence. */
#include "bb_wide.h"

#include "cpu_state.h"
#include "mod_plugins.h"
#include "psx_sdl.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bb_wide_sites.h"

#define BB_WIDE_PLUGIN  "bb.native-widescreen" /* package and plugin id */
#define BB_WIDE_FEATURE "widescreen"
#define BB_WIDE_OPTION  "view"

/* Must match the [mod_immediate] group in game.toml. */
#define BB_WIDE_IMMEDIATE_GROUP 20u

/* CAROM2.EXE. The boot program SLUS_006.59 shares its load address, so the
 * residency word is checked before any of the variables mean anything. */
#define BB_SECTOR_GATE      0x80078174u
#define BB_SECTOR_GATE_WORD 0x27BDFF68u
#define BB_GAME_STATE       0x800E1BD8u
#define BB_FRAME_WIDTH      0x8016FB00u /* libgs HWD0: 512 only on the table */
#define BB_IRIS_STATE       0x800E1C40u /* 0 idle, 1 opening, 2 closing */
#define BB_SORT_BOX_FILL    0x80081CE4u /* libgs GsSortBoxFill(box, ot, pri) */
#define BB_DRAW_OT          0x80083514u /* libgs GsDrawOt(ot) */

/* Light gun cursor: one TILE_8 packet per frame buffer (tag, colour, position).
 * The position word is (gun X - 260, gun Y - 124) with no gun input. */
#define BB_GUN_CURSOR          0x800E7D50u
#define BB_GUN_CURSOR_SIZE     12u
#define BB_GUN_CURSOR_COLOR    0x70000080u
#define BB_GUN_CURSOR_POSITION 0xFF84FEFCu

#define BB_TABLE_WIDTH  512
#define BB_TABLE_HEIGHT 240

#define BB_SHUTTER_OPEN 65536u
#define BB_SHUTTER_STEP (BB_SHUTTER_OPEN / 16u) /* about a quarter second */

typedef enum { VIEW_NONE, VIEW_WIDE, VIEW_ULTRAWIDE, VIEW_ULTRAWIDE_FIT } BBWideView;

/* The runtime window, exported by patches/input/psxrecomp-controller.patch. */
extern SDL_Window *bb_psx_input_window(void);

static int s_wide; /* this session renders wide; guest thread only */
/* Read from any thread. SDL atomics need no compiler flags on Windows. */
static SDL_AtomicInt s_ultrawide; /* the player's choice */
static SDL_AtomicInt s_view;      /* the BBWideView in effect */
static uint32_t s_shutter = BB_SHUTTER_OPEN;

/* Fixed 21:9 is the floor for Ultrawide: the SDK's adaptive view follows the
 * window all the way down, so on a 16:9 screen it would turn into Wide. It is
 * used only while the window is wider than 21:9, to fill 64:27 and 43:18
 * panels. The 12:5 cap keeps the 922-column view and the widened fade inside
 * the GPU's 1023-pixel primitive limit. */
static BBWideView bb_wide_wanted_view(void) {
    SDL_Window *window;
    int width = 0, height = 0;
    if (!SDL_GetAtomicInt(&s_ultrawide)) return VIEW_WIDE;
    window = bb_psx_input_window();
    if (window) SDL_GetWindowSize(window, &width, &height);
    if (width <= 0 || height <= 0) /* no window yet, or minimized */
        return SDL_GetAtomicInt(&s_view) == VIEW_ULTRAWIDE_FIT ? VIEW_ULTRAWIDE_FIT
                                                               : VIEW_ULTRAWIDE;
    return (int64_t)width * 9 > (int64_t)height * 21 ? VIEW_ULTRAWIDE_FIT : VIEW_ULTRAWIDE;
}

/* Called at activation and at guest VBlank. The runtime refreshes the
 * projection and cull margin right after the VBlank callbacks, the same point
 * where it follows a window resize, so a live change needs nothing else. */
static int bb_wide_apply_view(void) {
    const BBWideView view = bb_wide_wanted_view();
    if ((int)view == SDL_GetAtomicInt(&s_view)) return 1;
    if (!psx_mod_set_fixed_display_aspect(view == VIEW_WIDE ? 16u : 21u, 9u)) return 0;
    if (view == VIEW_ULTRAWIDE_FIT && !psx_mod_set_adaptive_display_aspect(12u, 5u)) return 0;
    (void)SDL_SetAtomicInt(&s_view, view);
    return 1;
}

/* The 512x240 table view is the only 3D scene drawn with a full-width camera.
 * Menus, map, shop, demos and FMV are 320x240 compositions and stay 4:3. */
static int bb_wide_table_scene(void) {
    uint32_t state;
    if (psx_mod_read_word(BB_SECTOR_GATE) != BB_SECTOR_GATE_WORD) return 0;
    state = psx_mod_read_word(BB_GAME_STATE);
    if (state != 5u && state != 6u && state != 9u && state != 10u && state != 11u)
        return 0;
    return (psx_mod_read_word(BB_FRAME_WIDTH) & 0xFFFFu) == BB_TABLE_WIDTH;
}

/* Full-screen fades are one centred 512x240 box. Extend that exact box over the
 * reveal so the sides fade with the picture. Both callers build it on their own
 * stack for this call, and the original framebuffer clips the extra columns. */
static void bb_wide_box_fill(CPUState *cpu, uint32_t address) {
    const uint32_t box = cpu->gpr[4];
    int32_t margin;
    (void)address;
    if (!s_wide || (margin = psx_mod_widescreen_view_x_margin()) <= 0) return;
    if (BB_TABLE_WIDTH + 2 * margin > 1023) margin = (1023 - BB_TABLE_WIDTH) / 2;
    if ((int16_t)psx_mod_read_half(box + 4u) != -(BB_TABLE_WIDTH / 2) ||
        (int16_t)psx_mod_read_half(box + 6u) != -(BB_TABLE_HEIGHT / 2) ||
        psx_mod_read_half(box + 8u) != BB_TABLE_WIDTH ||
        psx_mod_read_half(box + 10u) != BB_TABLE_HEIGHT ||
        !bb_wide_table_scene())
        return;
    psx_mod_write_half(box + 4u, (uint16_t)(-(BB_TABLE_WIDTH / 2) - margin));
    psx_mod_write_half(box + 8u, (uint16_t)(BB_TABLE_WIDTH + 2 * margin));
    psx_mod_counter_add("bb_wide.fade_widened", 1u);
}

/* The game draws the light gun cursor every frame, parked across the top left
 * corner of the original picture when no gun is in use. The reveal would show
 * the half that was never visible. Blank only that exact packet, just before
 * it is drawn: the game writes the whole packet again for every frame, and a
 * cursor moved by a gun no longer matches. */
void bb_wide_hide_idle_cursor(void) {
    uint32_t i;
    if (!s_wide || psx_mod_widescreen_view_x_margin() <= 0 || !bb_wide_table_scene()) return;
    for (i = 0; i < 2u; ++i) {
        const uint32_t packet = BB_GUN_CURSOR + i * BB_GUN_CURSOR_SIZE;
        if (psx_mod_read_word(packet) >> 24 != 2u ||
            psx_mod_read_word(packet + 4u) != BB_GUN_CURSOR_COLOR ||
            psx_mod_read_word(packet + 8u) != BB_GUN_CURSOR_POSITION)
            continue;
        psx_mod_write_word(packet + 4u, 0u); /* GP0 no-operation */
        psx_mod_write_word(packet + 8u, 0u);
        psx_mod_counter_add("bb_wide.idle_cursor_hidden", 1u);
    }
}

static void bb_wide_draw_ot(CPUState *cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    bb_wide_hide_idle_cursor();
}

/* The iris wipe shrinks the draw clip, during which the runtime cannot fill the
 * sides. Hold them closed for the wipe and open them smoothly after it. */
static void bb_wide_vblank(void) {
    if (!s_wide) return;
    (void)bb_wide_apply_view();
    if (!bb_wide_table_scene())
        s_shutter = BB_SHUTTER_OPEN;
    else if (psx_mod_read_word(BB_IRIS_STATE) != 0u)
        s_shutter = 0u;
    else if (s_shutter < BB_SHUTTER_OPEN)
        s_shutter += BB_SHUTTER_STEP;
    psx_mod_set_widescreen_shutter(s_shutter);
}

static void bb_wide_reset(void) {
    s_wide = 0;
    (void)SDL_SetAtomicInt(&s_view, VIEW_NONE);
    s_shutter = BB_SHUTTER_OPEN;
    psx_mod_set_world_scene_predicate(NULL);
    psx_mod_set_native_wide_projection_correction(0);
    psx_mod_set_native_wide_nclip_sites(NULL, NULL, 0);
}

static void bb_wide_activate(void) {
    char view[8];
    (void)SDL_SetAtomicInt(&s_ultrawide,
                           psx_mod_current_option_value(BB_WIDE_OPTION, view, sizeof view) &&
                               strcmp(view, "21:9") == 0);

    /* The relaxed polygon guard needs the matching flag mask. Without it, wide
     * output would show broken faces, so keep the original picture. Both views
     * use the same mask, which is why they can change during a session. */
    if (!psx_mod_set_immediate_selector(BB_WIDE_IMMEDIATE_GROUP, 1u)) {
        fprintf(stderr, "bb_wide: [mod_immediate] sites missing; widescreen is off\n");
        return;
    }
    if (!bb_wide_apply_view()) {
        (void)psx_mod_set_immediate_selector(BB_WIDE_IMMEDIATE_GROUP, 0u);
        return;
    }
    psx_mod_set_world_scene_predicate(bb_wide_table_scene);
    psx_mod_set_native_wide_projection_correction(1);
    psx_mod_set_native_wide_nclip_sites(bb_wide_nclip_address, bb_wide_nclip_expected,
                                        BB_WIDE_NCLIP_COUNT);
    s_wide = 1;
}

/* Only records the choice; the next guest VBlank applies it. */
static int bb_wide_option_changed(const char *option, const char *value) {
    if (!s_wide || strcmp(option, BB_WIDE_OPTION) != 0) return 0;
    (void)SDL_SetAtomicInt(&s_ultrawide, strcmp(value, "21:9") == 0);
    return 1;
}

int bb_wide_is_ultrawide(void) { return SDL_GetAtomicInt(&s_ultrawide); }

/* Same rules as bb_wide_wanted_view(), from the view already in effect. */
float bb_wide_aspect(float output_aspect) {
    const float ultrawide = 21.0f / 9.0f, widest = 12.0f / 5.0f;
    switch (SDL_GetAtomicInt(&s_view)) {
    case VIEW_NONE: return 4.0f / 3.0f;
    case VIEW_WIDE: return 16.0f / 9.0f;
    default:
        if (!(output_aspect > ultrawide)) return ultrawide;
        return output_aspect < widest ? output_aspect : widest;
    }
}

int bb_wide_set_ultrawide(int enabled) {
    const char *value = enabled ? "21:9" : "16:9";
    if (!psx_mod_feature_set_option(BB_WIDE_PLUGIN, BB_WIDE_FEATURE, BB_WIDE_OPTION, value))
        return 0;
    return psx_mod_set_option_live(BB_WIDE_PLUGIN, BB_WIDE_FEATURE, BB_WIDE_OPTION, value) == 1;
}

PSX_MOD_CONSTRUCTOR(bb_wide_register) {
    (void)psx_mod_register_session_reset_plugin(BB_WIDE_PLUGIN, bb_wide_reset);
    (void)psx_mod_register_activation_plugin(BB_WIDE_PLUGIN, bb_wide_activate);
    (void)psx_mod_register_option_changed_plugin(BB_WIDE_PLUGIN, bb_wide_option_changed);
    (void)psx_mod_register_vblank_plugin(BB_WIDE_PLUGIN, bb_wide_vblank);
    (void)psx_mod_register_function_entry_plugin(BB_WIDE_PLUGIN, BB_SORT_BOX_FILL,
                                                 bb_wide_box_fill);
    (void)psx_mod_register_function_entry_plugin(BB_WIDE_PLUGIN, BB_DRAW_OT, bb_wide_draw_ot);
}
