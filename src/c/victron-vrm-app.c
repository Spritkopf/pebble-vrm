/*
 * App shell shared by all platform targets: window lifecycle, AppMessage
 * handling (JS -> watch telemetry, watch -> JS refresh requests) and button
 * handling. All rendering goes through the display interface (display.h),
 * whose implementation is selected per platform by screen width:
 * display_small.c / display_large.c.
 */

#include <pebble.h>
#include "display.h"

// --- AppMessage: JS -> Watch ---
static void inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *t;

  t = dict_find(iter, MESSAGE_KEY_PV_PRODUCTION);
  if (t) display_set_value(CELL_PV, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_LOAD);
  if (t) display_set_value(CELL_LOAD, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_IMPORT);
  if (t) display_set_value(CELL_IMPORT, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_EXPORT);
  if (t) display_set_value(CELL_EXPORT, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_BATTERY_SOC);
  if (t) display_set_value(CELL_SOC, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_BATTERY_POWER);
  if (t) display_set_value(CELL_BATTERY, t->value->cstring);

  t = dict_find(iter, MESSAGE_KEY_STATUS);
  if (t) display_set_status(t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_UPDATED);
  if (t) display_set_updated(t->value->cstring);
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
  display_set_status("Refreshing...");
  send_refresh();
}

static void click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_handler);
}

static void window_load(Window *window) {
  display_build(window);

  // Best-effort refresh request on launch; pkjs also fetches proactively on
  // 'ready' so a lost startup message (pkjs race) does not matter.
  send_refresh();
}

static void window_unload(Window *window) {
  display_destroy();
}

static Window *s_window;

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