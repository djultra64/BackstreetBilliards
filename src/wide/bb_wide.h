/* Table view state for the title UI and renderers. */
#ifndef BB_WIDE_H
#define BB_WIDE_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 for Ultrawide, 0 for Wide, as the current game session runs it.
 * Any thread. */
int bb_wide_is_ultrawide(void);

/* Aspect of the table picture on an output of the given width/height: 16:9 for
 * Wide, the output's own aspect from 21:9 to 12:5 for Ultrawide. Follows the
 * view in effect, so it changes with the picture. 4:3 when no session is
 * running or widescreen could not start. Any thread. */
float bb_wide_aspect(float output_aspect);

/* Saves the choice. Returns 1 when the running game changes at its next
 * VBlank. Returns 0 when it does not: the saved choice, if it was accepted,
 * applies at the next start, so ask the player to restart. Main thread. */
int bb_wide_set_ultrawide(int enabled);

/* Blanks the idle light gun cursor in the packets about to be drawn. Runs at
 * GsDrawOt by itself; code that copies the scene there calls it first. Safe to
 * call twice. Guest thread. */
void bb_wide_hide_idle_cursor(void);

#ifdef __cplusplus
}
#endif

#endif
