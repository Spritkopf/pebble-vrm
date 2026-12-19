/*
 * Display variant for high-resolution screens (width >= 200):
 * emery (200x228) and gabbro (260x260, round).
 *
 * Layout: title/status header on top, then a 2x2 grid of telemetry cards
 * (Grid, Load, Bat, PV); the Bat card stacks SOC above battery power.
 * Each cell is a "card" with its own hue (Grid red, Load green, Bat blue,
 * PV yellow) on a charcoal page, so the cells read as raised coloured
 * panels instead of holes in a pure-black canvas.
 *
 * Emulator colour constraints (verified by calibration captures):
 *  - GColor carries only 2 bits per channel on this SDK (GColorFromRGB
 *    shifts every channel >>6), so each channel has four steps. Card hues
 *    are muted (hue mixed with grey); frame plates lighten the same hue one
 *    step in every channel so the border stays visible against the page.
 *  - Only window/layer background colours and text colours render reliably
 *    on this emulator build; graphics primitives (fills with corner radii,
 *    rounded-rect strokes, nested fills) mis-render. Cards are therefore
 *    built from opaque TextLayer backgrounds: a border plate with the card
 *    surface layered inside it.
 *  - TextLayer backgrounds default to opaque white on this platform, so
 *    every text layer (including header text) gets an explicit background.
 */

#if PBL_DISPLAY_WIDTH < 200

/* Not selected for this platform; keep the translation unit non-empty. */
typedef int display_large_not_selected_t;

#else

#include "display.h"

// --- Grid geometry / cell styling ----------------------------------------
#define HEADER_H 52            // title + status header height
#define CELL_GUTTER 2          // gap between a card and its grid-slot edge
#define CELL_FRAME_W 2         // visible border thickness of the card frame
#define TEXT_PAD_X 5           // horizontal breathing room inside each card

// Surfaces: the page is charcoal; each card is a saturated hue with a
// lighter tint of the same hue as its frame plate (see header comment).
#define PAGE_BG    GColorFromRGB(0xC0, 0xC0, 0xC0)  // charcoal page
#define HEADER_INK GColorBlack                      // header ink on page

// Per-cell card colours, indexed by CellIndex (GRID, LOAD, BAT, PV).
// Muted (desaturated) hues: each surface mixes its hue with grey so the
// cards stay colourful without shouting. Frame plates are the same hue
// lightened one step in every channel; ink is white on all surfaces for
// contrast (the muted surfaces are mid-dark).
static const GColor s_card_fill[NUM_CELLS] = {
    [CELL_GRID] = GColorFromRGB(0xAA, 0x55, 0x55), // muted brick red
    [CELL_LOAD] = GColorFromRGB(0x55, 0xAA, 0x55), // muted sage green
    [CELL_BAT]  = GColorFromRGB(0x55, 0x55, 0xAA), // muted slate blue
    [CELL_PV]   = GColorFromRGB(0xAA, 0xAA, 0x55), // muted mustard
};
static const GColor s_plate_color[NUM_CELLS] = {
    [CELL_GRID] = GColorFromRGB(0xFF, 0xAA, 0xAA), // rose plate
    [CELL_LOAD] = GColorFromRGB(0xAA, 0xFF, 0xAA), // mint plate
    [CELL_BAT]  = GColorFromRGB(0xAA, 0xAA, 0xFF), // periwinkle plate
    [CELL_PV]   = GColorFromRGB(0xFF, 0xFF, 0xAA), // pale yellow plate
};
static const GColor s_card_ink[NUM_CELLS] = {
    [CELL_GRID] = GColorBlack,
    [CELL_LOAD] = GColorBlack,
    [CELL_BAT]  = GColorBlack,
    [CELL_PV]   = GColorBlack,
};

static TextLayer *s_title_layer;
static TextLayer *s_updated_layer;
static TextLayer *s_status_layer;
static TextLayer *s_value_layers[NUM_CELLS];
static TextLayer *s_sub_layers[NUM_CELLS]; // second line, Bat card only
static TextLayer *s_plate_layers[NUM_CELLS];
static TextLayer *s_filler_layers[NUM_CELLS];

static const char *const s_labels[NUM_CELLS] = {
    "Grid", "Load", "Bat", "PV",
};

// Absolute screen rectangle of grid slot `index` for a screen of size (w, h).
static GRect cell_slot(int index, int w, int h) {
  const int col_w = w / 2;
  const int row_h = (h - HEADER_H) / 2;
  return GRect((index % 2) * col_w,
               HEADER_H + (index / 2) * row_h,
               col_w, row_h);
}

void display_build(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);
  const int w = bounds.size.w;
  const int h = bounds.size.h;

  const int col_w = w / 2;

  // Charcoal page; the coloured cards sit on top of it.
  window_set_background_color(window, PAGE_BG);

  GFont f_title = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont f_small = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  GFont f_value = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);

  s_title_layer = text_layer_create(GRect(4, 2, col_w, 20));
  text_layer_set_font(s_title_layer, f_title);
  text_layer_set_background_color(s_title_layer, PAGE_BG);
  text_layer_set_text_color(s_title_layer, HEADER_INK);
  text_layer_set_text(s_title_layer, "Victron VRM");
  layer_add_child(window_layer, text_layer_get_layer(s_title_layer));

  s_updated_layer = text_layer_create(GRect(col_w, 3, col_w - 4, 18));
  text_layer_set_font(s_updated_layer, f_small);
  text_layer_set_background_color(s_updated_layer, PAGE_BG);
  text_layer_set_text_color(s_updated_layer, HEADER_INK);
  text_layer_set_text_alignment(s_updated_layer, GTextAlignmentRight);
  text_layer_set_text(s_updated_layer, "");
  layer_add_child(window_layer, text_layer_get_layer(s_updated_layer));

  s_status_layer = text_layer_create(GRect(4, 22, w - 8, 18));
  text_layer_set_font(s_status_layer, f_small);
  text_layer_set_background_color(s_status_layer, PAGE_BG);
  text_layer_set_text_color(s_status_layer, HEADER_INK);
  text_layer_set_text(s_status_layer, "Loading...");
  layer_add_child(window_layer, text_layer_get_layer(s_status_layer));

  // Vertical placement inside each cell: label on top, value(s) below, the
  // block centred within the card surface. The Bat card stacks two values
  // (SOC above battery power); every other card has a single value.
  const int label_h = 16;
  const int value_h = 32;
  const int bat_value_h = 30;

  for (int i = 0; i < NUM_CELLS; i++) {
    const GRect slot = cell_slot(i, w, h);
    const GRect frame = grect_inset(slot, GEdgeInsets(CELL_GUTTER));
    const GRect surface = grect_inset(frame, GEdgeInsets(CELL_FRAME_W));
    const bool has_sub = (i == CELL_BAT);
    const int v1_h = has_sub ? bat_value_h : value_h;
    const int content_h = label_h + v1_h + (has_sub ? bat_value_h : 0);
    const int top = surface.origin.y + (surface.size.h - content_h) / 2;

    // Border plate: opaque lighter tint of the card hue behind the surface.
    TextLayer *plate = text_layer_create(frame);
    text_layer_set_background_color(plate, s_plate_color[i]);
    text_layer_set_text(plate, "");
    layer_add_child(window_layer, text_layer_get_layer(plate));
    s_plate_layers[i] = plate;

    // Card surface: opaque rectangles tiling the inset area exactly
    // (head filler + label band + value band), leaving the plate visible as
    // a frame around the card.
    TextLayer *filler = text_layer_create(
        GRect(surface.origin.x, surface.origin.y,
              surface.size.w, top - surface.origin.y));
    text_layer_set_background_color(filler, s_card_fill[i]);
    text_layer_set_text(filler, "");
    layer_add_child(window_layer, text_layer_get_layer(filler));
    s_filler_layers[i] = filler;

    TextLayer *label = text_layer_create(
        GRect(surface.origin.x, top, surface.size.w, label_h));
    text_layer_set_background_color(label, s_card_fill[i]);
    text_layer_set_text_color(label, s_card_ink[i]);
    text_layer_set_font(label, f_small);
    text_layer_set_text_alignment(label, GTextAlignmentCenter);
    text_layer_set_text(label, s_labels[i]);
    layer_add_child(window_layer, text_layer_get_layer(label));

    TextLayer *value = text_layer_create(
        GRect(surface.origin.x, top + label_h, surface.size.w, v1_h));
    text_layer_set_background_color(value, s_card_fill[i]);
    text_layer_set_text_color(value, s_card_ink[i]);
    text_layer_set_font(value, f_value);
    text_layer_set_text_alignment(value, GTextAlignmentCenter);
    text_layer_set_text(value, "--");
    layer_add_child(window_layer, text_layer_get_layer(value));
    s_value_layers[i] = value;

    if (has_sub) {
      // Second line of the Bat card: battery power below the SOC.
      TextLayer *sub = text_layer_create(
          GRect(surface.origin.x, top + label_h + v1_h, surface.size.w,
                surface.origin.y + surface.size.h - top - label_h - v1_h));
      text_layer_set_background_color(sub, s_card_fill[i]);
      text_layer_set_text_color(sub, s_card_ink[i]);
      text_layer_set_font(sub, f_value);
      text_layer_set_text_alignment(sub, GTextAlignmentCenter);
      text_layer_set_text(sub, "--");
      layer_add_child(window_layer, text_layer_get_layer(sub));
      s_sub_layers[i] = sub;
    }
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
    if (s_plate_layers[i]) {
      text_layer_destroy(s_plate_layers[i]);
      s_plate_layers[i] = NULL;
    }
    if (s_filler_layers[i]) {
      text_layer_destroy(s_filler_layers[i]);
      s_filler_layers[i] = NULL;
    }
    if (s_sub_layers[i]) {
      text_layer_destroy(s_sub_layers[i]);
      s_sub_layers[i] = NULL;
    }
    if (s_value_layers[i]) {
      text_layer_destroy(s_value_layers[i]);
      s_value_layers[i] = NULL;
    }
  }
}

void display_set_value(int cell, const char *text) {
  text_layer_set_text(s_value_layers[cell], text);
}

void display_set_sub_value(int cell, const char *text) {
  if (cell < 0 || cell >= NUM_CELLS || !s_sub_layers[cell]) return;
  text_layer_set_text(s_sub_layers[cell], text);
}

void display_set_status(const char *text) {
  text_layer_set_text(s_status_layer, text);
}

void display_set_updated(const char *text) {
  text_layer_set_text(s_updated_layer, text);
}

#endif /* PBL_DISPLAY_WIDTH >= 200 */
