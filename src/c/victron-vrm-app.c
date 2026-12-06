#include <pebble.h>

static Window *s_window;
static TextLayer *s_text_layer;

// --- AppMessage: JS -> Watch ---
static void prv_inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *import_t = dict_find(iter, MESSAGE_KEY_AC_IMPORT);
  if (import_t) {
    text_layer_set_text(s_text_layer, import_t->value->cstring);
    APP_LOG(APP_LOG_LEVEL_INFO, "AppMessage received from JS: AC_IMPORT=%s",
            import_t->value->cstring);
  }
}

static void prv_inbox_dropped_handler(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_WARNING, "AppMessage inbox dropped, reason: %d", reason);
}

// --- AppMessage: Watch -> JS (round-trip verification) ---
static void prv_send_test_to_js(void) {
  DictionaryIterator *iter;
  AppMessageResult result = app_message_outbox_begin(&iter);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Outbox begin failed: %d", result);
    return;
  }
  dict_write_cstring(iter, MESSAGE_KEY_STATUS, "C->JS OK");
  result = app_message_outbox_send();
  APP_LOG(APP_LOG_LEVEL_INFO, "Sent test AppMessage to JS, result: %d", result);
}

static void prv_select_click_handler(ClickRecognizerRef recognizer, void *context) {
  text_layer_set_text(s_text_layer, "Select");
  // Re-send the test message now that pkjs is connected (verifies C->JS).
  prv_send_test_to_js();
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
}

static void prv_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);

  s_text_layer = text_layer_create(GRect(0, bounds.size.h / 2 - 12, bounds.size.w, 20));
  text_layer_set_text(s_text_layer, "Waiting for JS...");
  text_layer_set_text_alignment(s_text_layer, GTextAlignmentCenter);
  layer_add_child(window_layer, text_layer_get_layer(s_text_layer));

  prv_send_test_to_js();
}

static void prv_window_unload(Window *window) {
  text_layer_destroy(s_text_layer);
}

static void prv_init(void) {
  app_message_register_inbox_received(prv_inbox_received_handler);
  app_message_register_inbox_dropped(prv_inbox_dropped_handler);
  app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum());

  s_window = window_create();
  window_set_click_config_provider(s_window, prv_click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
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