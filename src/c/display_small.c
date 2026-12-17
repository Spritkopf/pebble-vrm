/*
 * Display variant for low-resolution screens (width < 200):
 * aplite/basalt/diorite/flint (144x168) and chalk (180x180, round).
 *
 * Same 2x2 arrangement as display_large.c: Grid top-left, Load top-right,
 * Bat bottom-left, PV bottom-right. The Bat cell stacks SOC above battery
 * power on two lines; the other cells show a single centred value. Plain
 * text layers on the default background (no card plates) keep the compact
 * look of this variant.
 */

#if PBL_DISPLAY_WIDTH >= 200

/* Not selected for this platform; keep the translation unit non-empty. */
typedef int display_small_not_selected_t;

#else

#include "display.h"

static TextLayer *s_title_layer;
static TextLayer *s_updated_layer;
static TextLayer *s_status_layer;
static TextLayer *s_value_layers[NUM_CELLS];
static TextLayer *s_bat_power_layer;

static const char *const s_labels[NUM_CELLS] = {
    "Grid", "Load", "Bat", "PV",
};

void display_build(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);
  const int w = bounds.size.w;
  const int h = bounds.size.h;

  const int col_w = w / 2;
  const int header_h = 44;
  const int grid_top = header_h;
  const int row_h = (h - grid_top) / 2;

  GFont f_title = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GFont f_small = fonts_get_system_font(FONT_KEY_GOTHIC_09);
  GFont f_value = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont f_stack = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

  s_title_layer = text_layer_create(GRect(4, 2, col_w, 20));
  text_layer_set_font(s_title_layer, f_title);
  text_layer_set_text(s_title_layer, "VRM");
  layer_add_child(window_layer, text_layer_get_layer(s_title_layer));

  s_updated_layer = text_layer_create(GRect(col_w, 3, col_w - 4, 18));
  text_layer_set_font(s_updated_layer, f_small);
  text_layer_set_text_alignment(s_updated_layer, GTextAlignmentRight);
  text_layer_set_text(s_updated_layer, "");
  layer_add_child(window_layer, text_layer_get_layer(s_updated_layer));

  s_status_layer = text_layer_create(GRect(4, 22, w - 8, 18));
  text_layer_set_font(s_status_layer, f_small);
  text_layer_set_text(s_status_layer, "Loading...");
  layer_add_child(window_layer, text_layer_get_layer(s_status_layer));

  // Vertical placement inside each cell: label on top, value(s) below.
  const int label_h = 12;
  const int value_h = 22;
  const int stack_h = 16; /* one line of the stacked Bat cell */

  for (int i = 0; i < NUM_CELLS; i++) {
    // 2x2 grid, same arrangement as display_large.c:
    // Grid TL, Load TR, Bat BL, PV BR.
    const int x = (i & 1) * col_w;
    const int y = grid_top + (i >> 1) * row_h;
    const int cw = col_w;

    if (i == CELL_BAT) {
      // Label, SOC and power: three lines centred in the cell.
      const int content_h = label_h + 2 * stack_h;
      const int ty = y + (row_h - content_h) / 2;

      TextLayer *label = text_layer_create(GRect(x, ty, cw, label_h));
      text_layer_set_font(label, f_small);
      text_layer_set_text_alignment(label, GTextAlignmentCenter);
      text_layer_set_text(label, s_labels[i]);
      layer_add_child(window_layer, text_layer_get_layer(label));

      TextLayer *soc = text_layer_create(GRect(x, ty + label_h, cw, stack_h));
      text_layer_set_font(soc, f_stack);
      text_layer_set_text_alignment(soc, GTextAlignmentCenter);
      text_layer_set_text(soc, "--");
      layer_add_child(window_layer, text_layer_get_layer(soc));
      s_value_layers[CELL_BAT] = soc;

      TextLayer *power =
          text_layer_create(GRect(x, ty + label_h + stack_h, cw, stack_h));
      text_layer_set_font(power, f_stack);
      text_layer_set_text_alignment(power, GTextAlignmentCenter);
      text_layer_set_text(power, "--");
      layer_add_child(window_layer, text_layer_get_layer(power));
      s_bat_power_layer = power;
      continue;
    }

    const int content_h = label_h + value_h;
    const int ty = y + (row_h - content_h) / 2;

    TextLayer *label = text_layer_create(GRect(x, ty, cw, label_h));
    text_layer_set_font(label, f_small);
    text_layer_set_text_alignment(label, GTextAlignmentCenter);
    text_layer_set_text(label, s_labels[i]);
    layer_add_child(window_layer, text_layer_get_layer(label));

    TextLayer *value = text_layer_create(GRect(x, ty + label_h, cw, value_h));
    text_layer_set_font(value, f_value);
    text_layer_set_text_alignment(value, GTextAlignmentCenter);
    text_layer_set_text(value, "--");
    layer_add_child(window_layer, text_layer_get_layer(value));
    s_value_layers[i] = value;
  }
}

void display_destroy(void) {
  if (s_title_layer) {
    text_layer_destroy(s_title_layer);
    s_title_layer = NULL;
  }
  if (s_updated_layer) {
    text_layer_destroy(s_updated_layer);
    s_updated_layer = NULL;
  }
  if (s_status_layer) {
    text_layer_destroy(s_status_layer);
    s_status_layer = NULL;
  }
  for (int i = 0; i < NUM_CELLS; i++) {
    if (s_value_layers[i]) {
      text_layer_destroy(s_value_layers[i]);
      s_value_layers[i] = NULL;
    }
  }
  if (s_bat_power_layer) {
    text_layer_destroy(s_bat_power_layer);
    s_bat_power_layer = NULL;
  }
}

void display_set_value(int cell, const char *text) {
  text_layer_set_text(s_value_layers[cell], text);
}

void display_set_sub_value(int cell, const char *text) {
  if (cell != CELL_BAT || !s_bat_power_layer) return;
  text_layer_set_text(s_bat_power_layer, text);
}

void display_set_status(const char *text) {
  text_layer_set_text(s_status_layer, text);
}

void display_set_updated(const char *text) {
  text_layer_set_text(s_updated_layer, text);
}

#endif /* PBL_DISPLAY_WIDTH < 200 */