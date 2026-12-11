#include <pebble.h>

#define NUM_CELLS 6

static Window *s_window;
static TextLayer *s_title_layer;
static TextLayer *s_updated_layer;
static TextLayer *s_status_layer;
static TextLayer *s_value_layers[NUM_CELLS];

// Cell order: PV, Load, Import, Export, SOC, Battery
static const char *const s_labels[NUM_CELLS] = {
    "PV", "Load", "Import", "Export", "SOC", "Battery",
};

static void set_value(int idx, const char *text) {
  text_layer_set_text(s_value_layers[idx], text);
}

// --- AppMessage: JS -> Watch ---
static void inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *t;

  t = dict_find(iter, MESSAGE_KEY_PV_PRODUCTION);
  if (t) set_value(0, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_LOAD);
  if (t) set_value(1, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_IMPORT);
  if (t) set_value(2, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_EXPORT);
  if (t) set_value(3, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_BATTERY_SOC);
  if (t) set_value(4, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_BATTERY_POWER);
  if (t) set_value(5, t->value->cstring);

  t = dict_find(iter, MESSAGE_KEY_STATUS);
  if (t) text_layer_set_text(s_status_layer, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_UPDATED);
  if (t) text_layer_set_text(s_updated_layer, t->value->cstring);
}

static void inbox_dropped_handler(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_WARNING, "AppMessage inbox dropped, reason: %d", reason);
}

// --- AppMessage: Watch -> JS (refresh request) ---
static void send_refresh(void) {
  DictionaryIterator *iter;
  AppMessageResult result = app_message_outbox_begin(&iter);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Outbox begin failed: %d", result);
    return;
  }
  dict_write_uint8(iter, MESSAGE_KEY_REFRESH, 1);
  result = app_message_outbox_send();
  APP_LOG(APP_LOG_LEVEL_INFO, "Sent refresh request to JS, result: %d", result);
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
  text_layer_set_text(s_status_layer, "Refreshing...");
  send_refresh();
}

static void click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_handler);
}

static void window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);
  const int w = bounds.size.w;
  const int h = bounds.size.h;
  const bool narrow = (w < 200);

  const int col_w = w / 2;
  const int header_h = narrow ? 44 : 52;
  const int grid_top = header_h;
  const int row_h = (h - grid_top) / 3;

  GFont f_title = narrow ? fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD)
                         : fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont f_small = narrow ? fonts_get_system_font(FONT_KEY_GOTHIC_09)
                         : fonts_get_system_font(FONT_KEY_GOTHIC_14);
  GFont f_value = narrow ? fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD)
                         : fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);

  s_title_layer = text_layer_create(GRect(4, 2, col_w, 20));
  text_layer_set_font(s_title_layer, f_title);
  text_layer_set_text(s_title_layer, narrow ? "VRM" : "Victron VRM");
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

  // Vertical placement inside each cell: label on top, value below.
  const int label_h = narrow ? 12 : 16;
  const int value_h = narrow ? 22 : 32;

  for (int i = 0; i < NUM_CELLS; i++) {
    const int col = i % 2;
    const int row = i / 2;
    const int x = col * col_w;
    const int y = grid_top + row * row_h;

    TextLayer *label = text_layer_create(GRect(x, y, col_w, label_h));
    text_layer_set_font(label, f_small);
    text_layer_set_text_alignment(label, GTextAlignmentCenter);
    text_layer_set_text(label, s_labels[i]);
    layer_add_child(window_layer, text_layer_get_layer(label));

    TextLayer *value = text_layer_create(GRect(x, y + label_h, col_w, value_h));
    text_layer_set_font(value, f_value);
    text_layer_set_text_alignment(value, GTextAlignmentCenter);
    text_layer_set_text(value, "--");
    layer_add_child(window_layer, text_layer_get_layer(value));
    s_value_layers[i] = value;
  }

  // Best-effort refresh request on launch; pkjs also fetches proactively on
  // 'ready' so a lost startup message (pkjs race) does not matter.
  send_refresh();
}

static void destroy_layer(TextLayer **layer) {
  if (*layer) {
    text_layer_destroy(*layer);
    *layer = NULL;
  }
}

static void window_unload(Window *window) {
  destroy_layer(&s_title_layer);
  destroy_layer(&s_updated_layer);
  destroy_layer(&s_status_layer);
  for (int i = 0; i < NUM_CELLS; i++) {
    destroy_layer(&s_value_layers[i]);
  }
}

static void prv_init(void) {
  app_message_register_inbox_received(inbox_received_handler);
  app_message_register_inbox_dropped(inbox_dropped_handler);
  app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum());

  s_window = window_create();
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload,
  });
  const bool animated = true;
  window_stack_push(s_window, animated);
}

static void prv_deinit(void) {
  window_destroy(s_window);
}

int main(void) {
  prv_init();

  APP_LOG(APP_LOG_LEVEL_DEBUG, "Done initializing, pushed window: %p", s_window);

  app_event_loop();
  prv_deinit();
}