/*
 * App shell shared by all platform targets: window lifecycle, AppMessage
 * handling (JS -> watch telemetry, watch -> JS refresh requests) and button
 * handling. All rendering goes through the display interface (display.h),
 * whose implementation is selected per platform by screen width:
 * display_small.c / display_large.c.
 */

#include <pebble.h>
#include "display.h"

// --- Backlight timeout (configurable via the settings page) ---
// s_backlight_timeout_s: 0 = "system default" (no override — the watch's own
// backlight setting governs, including wake-on-button-press); otherwise the
// number of seconds (3..10) the backlight is forced on after launch or any
// button press, then automatically handed back to the system.
static uint8_t s_backlight_timeout_s = 0;
static AppTimer *s_backlight_timer = NULL;
static bool s_backlight_forced = false;

static void prv_backlight_stop_timer(void) {
  if (s_backlight_timer) {
    // The timer handler NULLs the handle when it fires, so this only ever
    // cancels a still-pending timer (elapsed timers do not need cancelling).
    // Note: this SDK fork exposes app_timer_cancel, not app_timer_stop.
    app_timer_cancel(s_backlight_timer);
    s_backlight_timer = NULL;
  }
}

static void prv_backlight_timer_handler(void *context) {
  s_backlight_timer = NULL;
  s_backlight_forced = false;
  light_enable(false);
  APP_LOG(APP_LOG_LEVEL_INFO, "Backlight timeout elapsed, back to automatic control");
}

// Force the backlight on and (re)start the auto-off timer. No-op when the
// setting is "system default" (0) — the system already wakes the backlight
// on button presses itself.
static void prv_backlight_rearm(void) {
  prv_backlight_stop_timer();
  if (s_backlight_timeout_s == 0) {
    APP_LOG(APP_LOG_LEVEL_DEBUG, "Backlight re-arm skipped (system default)");
    return;
  }
  light_enable(true);
  s_backlight_forced = true;
  s_backlight_timer = app_timer_register((uint32_t) s_backlight_timeout_s * 1000,
                                         prv_backlight_timer_handler, NULL);
  APP_LOG(APP_LOG_LEVEL_INFO, "Backlight forced on, auto-off after %u s",
           (unsigned) s_backlight_timeout_s);
}

// --- AppMessage: JS -> Watch ---
static void inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *t;

  t = dict_find(iter, MESSAGE_KEY_GRID);
  if (t) display_set_value(CELL_GRID, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_AC_LOAD);
  if (t) display_set_value(CELL_LOAD, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_BATTERY_POWER);
  if (t) display_set_value(CELL_BAT, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_BATTERY_SOC);
  if (t) display_set_sub_value(CELL_BAT, t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_PV_PRODUCTION);
  if (t) display_set_value(CELL_PV, t->value->cstring);

  t = dict_find(iter, MESSAGE_KEY_STATUS);
  if (t) display_set_status(t->value->cstring);
  t = dict_find(iter, MESSAGE_KEY_UPDATED);
  if (t) display_set_updated(t->value->cstring);

  t = dict_find(iter, MESSAGE_KEY_BACKLIGHT_TIMEOUT);
  if (t) {
    uint8_t n = (uint8_t) t->value->uint8;
    // Apply only on change, so duplicate sends (e.g. re-delivered config)
    // do not restart the timer.
    if (n != s_backlight_timeout_s) {
      APP_LOG(APP_LOG_LEVEL_INFO, "Backlight timeout setting changed: %u -> %u s",
              (unsigned) s_backlight_timeout_s, (unsigned) n);
      s_backlight_timeout_s = n;
      if (n > 0) {
        prv_backlight_rearm();  // stops any pending timer internally
      } else {
        prv_backlight_stop_timer();
        if (s_backlight_forced) {
          light_enable(false);
          s_backlight_forced = false;
        }
      }
    }
  }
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

// Button press re-arms the backlight timeout (no-op on system default).
// Applies to UP/DOWN/SELECT only: BACK is deliberately NOT subscribed, so it
// keeps the system default behavior (pop window / leave the app — see the
// "About the Back button" note in pebble.h). Re-arming on BACK would be
// pointless anyway: the app exits immediately and prv_deinit hands the
// backlight back to the system.
static void prv_button_click_handler(ClickRecognizerRef recognizer, void *context) {
  prv_backlight_rearm();
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
  prv_backlight_rearm();
  display_set_status("Refreshing...");
  send_refresh();
}

static void click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_button_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_button_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_handler);
  // BUTTON_ID_BACK intentionally not subscribed: the system default (pop /
  // leave the app) must remain in effect.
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
  prv_backlight_stop_timer();
  if (s_backlight_forced) {
    // Hand the backlight back to the system on app exit.
    light_enable(false);
    s_backlight_forced = false;
  }
  window_destroy(s_window);
}

int main(void) {
  prv_init();

  APP_LOG(APP_LOG_LEVEL_DEBUG, "Done initializing, pushed window: %p", s_window);

  app_event_loop();
  prv_deinit();
}
