#ifndef VICTRON_VRM_DISPLAY_H
#define VICTRON_VRM_DISPLAY_H

#include <pebble.h>

/*
 * Display layer for the Victron VRM watchapp.
 *
 * The implementation is selected at compile time by screen width
 * (PBL_DISPLAY_WIDTH is a per-platform -D flag set by the build system):
 *
 *   - display_small.c  (width <  200): aplite/basalt/diorite/flint (144x168),
 *     chalk (180x180, round). Low-resolution / legacy screens.
 *   - display_large.c  (width >= 200): emery (200x228), gabbro (260x260,
 *     round). High-resolution screens; this is where richer emery graphics
 *     can be developed without worrying about the low-res variants.
 *
 * Exactly one implementation is compiled per platform target; the other
 * file compiles to an empty translation unit. The shared app shell
 * (victron-vrm-app.c) only uses the interface below.
 */

#define NUM_CELLS 6

/* Cell order, matching the AppMessage payload: PV, Load, Import, Export,
 * SOC, Battery. */
enum CellIndex {
  CELL_PV = 0,
  CELL_LOAD,
  CELL_IMPORT,
  CELL_EXPORT,
  CELL_SOC,
  CELL_BATTERY,
};

/* Create all layers as children of `window` (called from window_load). */
void display_build(Window *window);

/* Destroy all layers created by display_build() (called from window_unload). */
void display_destroy(void);

void display_set_value(int cell, const char *text);
void display_set_status(const char *text);
void display_set_updated(const char *text);

#endif /* VICTRON_VRM_DISPLAY_H */