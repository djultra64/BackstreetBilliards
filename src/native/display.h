/* Native table renderer for Backstreet Billiards. Copyright djultra64. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The composing thread owns the GL context and the current display image.
 * A time of zero takes the latest completed state. A positive time evaluates
 * the current shot, and never consumes another game step or updates input. */
int bb_native_pending(void);
int bb_native_has_motion(void);
int bb_native_draw(int width, int height, double time_in_tick);
void bb_native_shutdown_gl(void);

/* The composition and swap threads may differ. Carry the exact HUD sample
 * in its own display slot, and publish it only when that slot is shown. */
uint64_t bb_native_power_stamp(void);
void bb_native_power_visible(uint64_t stamp);

/* Main thread. */
void bb_native_vblank(void);

#ifdef __cplusplus
}
#endif
