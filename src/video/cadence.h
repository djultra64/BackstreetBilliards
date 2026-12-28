/* Presentation cadence for Backstreet Billiards, by djultra64.
 *
 * Chooses how many images per second reach the screen. The game itself always
 * runs at its own 59.94 Hz: physics, input, audio and timers never change.
 *
 * Call from the main thread, which is where the settings menu runs. */
#ifndef BB_CADENCE_H
#define BB_CADENCE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum BBCadence {
    BB_CADENCE_ORIGINAL, /* the game's own images only */
    BB_CADENCE_AUTO,     /* one image per display refresh */
    BB_CADENCE_120,      /* 120 images per second */
    BB_CADENCE_UNCAPPED, /* as many as the GPU and display accept, up to 1000 */
    BB_CADENCE_COUNT
} BBCadence;

/* The player's current choice. */
BBCadence bb_cadence_get(void);

/* Changes the choice now and selects it for the next start. Returns 1 when it
 * took effect, 0 when the feature is not part of this session. As with every
 * mod option, psx_mod_save_selection() writes the selection to disk. */
int bb_cadence_set(BBCadence cadence);

/* Stable option value ("original", "auto", "120", "uncapped"), or NULL. */
const char *bb_cadence_id(BBCadence cadence);
/* Returns 1 and stores the cadence if the text is one of those values. */
int bb_cadence_parse(const char *id, BBCadence *out);

/* Running totals, for a performance panel or a test. */
typedef struct BBCadenceStatus {
    int active;              /* in-between images can be drawn in this session */
    uint64_t scenes;         /* table scenes read */
    uint64_t refused;        /* scenes left at the original cadence */
    uint64_t pairs;          /* consecutive scenes joined */
    uint64_t cuts;           /* camera jumps, never interpolated */
    uint64_t samples;        /* in-between images drawn */
    uint64_t dropped;        /* scenes skipped because the renderer was behind */
    uint32_t moving_objects; /* in the latest pair, relative to the room */
    uint32_t triangles, build_microseconds; /* latest in-between image */
    /* Diagnostics. Each present ends in one of pairs, cuts, late, gaps and
     * mismatched. No presents while scenes grow: the runtime is not asking. */
    uint64_t presents;   /* game images shown while extra images are allowed */
    uint64_t late;       /* no new scene since the previous present */
    uint64_t gaps;       /* the two latest scenes are not consecutive */
    uint64_t mismatched; /* the image shown is not the first scene of the pair */
    uint64_t uncopied;   /* scenes whose textures could not be copied */
} BBCadenceStatus;
void bb_cadence_status(BBCadenceStatus *out);

#ifdef __cplusplus
}
#endif
#endif
