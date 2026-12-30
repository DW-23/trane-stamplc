#pragma once
// v8.14: leave the Trane CAN bus cleanly before an OTA flash / reboot, and start late at boot.
// The config uses ESPHome's esp32_can (ESP-IDF TWAI driver, installed with the _v2 API as controller 0). ESP32Can is `final`
// and keeps its handle private, but the handle-less IDF calls (twai_stop(), twai_start(), twai_get_status_info()) act on
// controller 0, which is the same driver object (twai.c: g_twai_objs[0] is set by twai_driver_install_v2 for controller 0).
// The driver is NOT uninstalled: ESPHome's canbus loop keeps calling it, and a stopped driver just returns no frames.
#ifdef USE_ESP32
#include <driver/gpio.h>
#include <driver/twai.h>
#include <esp_rom_gpio.h>
// v8.17b: the TWAI TX signal id of controller 0. ESP-IDF < 6.0 has it in soc/twai_periph.h as
// twai_controller_periph_signals.controllers[0].tx_sig; ESP-IDF >= 6.0 moved the header to hal/twai_periph.h and renamed the
// table to twai_periph_signals[0].tx_sig. Pick by header presence so both ESPHome 2026.11 (IDF 5.x) and 2026.12 (IDF 6.1) build.
// Last resort: TWAI_TX_IDX from soc/gpio_sig_map.h, which is the value both tables hold (116 on the ESP32-S3).
#if defined(__has_include)
#if __has_include(<soc/twai_periph.h>)
#include <soc/twai_periph.h>
#define TRANE_TWAI0_TX_SIG (twai_controller_periph_signals.controllers[0].tx_sig)
#elif __has_include(<hal/twai_periph.h>)
#include <hal/twai_periph.h>
#define TRANE_TWAI0_TX_SIG (twai_periph_signals[0].tx_sig)
#endif
#endif
#ifndef TRANE_TWAI0_TX_SIG
#include <soc/gpio_sig_map.h>
#define TRANE_TWAI0_TX_SIG (TWAI_TX_IDX)
#endif
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <esp_attr.h>
#include <string>

namespace esphome {
namespace trane_zone {

// v8.15: what the CAN safety code did, as text. The log client attaches ~9 s AFTER a reboot, so the "CAN safe stop (OTA begin)" line
// of the old firmware and the boot-hold lines are never in a log. g_can_events = this run's events (published as "CAN Safety");
// the same text is kept in RTC no-init RAM across a software reset, so the next boot can report what the previous run did
// (g_can_prev_run). Power-on / brownout / garbage RTC RAM fail the magic check and give "".
struct CanNote { uint32_t magic; char text[120]; };
inline CanNote &can_note() { static RTC_NOINIT_ATTR CanNote n; return n; }
static const uint32_t CAN_NOTE_MAGIC = 0xCA5AFE01u;
inline std::string g_can_events;
inline std::string g_can_prev_run;
inline void can_capture_prev_run() {  // call once, early in boot (before the first event)
  CanNote &n = can_note();
  if (n.magic == CAN_NOTE_MAGIC) { n.text[sizeof(n.text) - 1] = 0; g_can_prev_run = n.text; }
  n.magic = 0;
}
inline void can_note_event(const char *what) {
  char b[64];
  snprintf(b, sizeof b, "[up %us] %s; ", (unsigned) (millis() / 1000u), what);
  g_can_events += b;
  CanNote &n = can_note();
  const size_t keep = sizeof(n.text) - 1;
  const std::string tail = g_can_events.size() > keep ? g_can_events.substr(g_can_events.size() - keep) : g_can_events;
  memcpy(n.text, tail.c_str(), tail.size() + 1);
  n.magic = CAN_NOTE_MAGIC;
}

inline bool g_can_stopped = false;       // true while our controller is stopped by can_safe_stop()
inline const char *g_can_stop_reason = "";

// TX pin as a plain GPIO output, driven high (= recessive at the SIT1044 TXD input). Level first, then output enable,
// so the pin never goes low on the way.
inline void can_hold_tx_recessive(int tx_pin) {
  const gpio_num_t p = (gpio_num_t) tx_pin;
  gpio_set_level(p, 1);
  gpio_set_pull_mode(p, GPIO_PULLUP_ONLY);
  gpio_set_direction(p, GPIO_MODE_OUTPUT);  // routes the pin to the plain GPIO output register (no peripheral signal)
  gpio_set_level(p, 1);
}

// Stop our TWAI controller cleanly: wait (bounded) until nothing of ours is queued or in the TX buffer, then twai_stop()
// (controller to reset mode = no ACKs, no error frames, TX recessive), then hold the TX pin high as a GPIO.
// Returns true if the controller was running and is now stopped.
inline bool can_safe_stop(int tx_pin, const char *reason, uint32_t tx_wait_ms = 100) {
  static const char *const TAG = "trane_can";
  if (g_can_stopped) return false;
  twai_status_info_t st{};
  bool stopped = false;
  if (twai_get_status_info(&st) == ESP_OK) {
    const uint32_t t0 = millis();
    while (st.state == TWAI_STATE_RUNNING && st.msgs_to_tx > 0 && (millis() - t0) < tx_wait_ms) {
      delay(1);
      if (twai_get_status_info(&st) != ESP_OK) break;
    }
    const unsigned left = (unsigned) st.msgs_to_tx;
    if (st.state == TWAI_STATE_RUNNING) {
      stopped = twai_stop() == ESP_OK;
    }
    ESP_LOGW(TAG, "CAN safe stop (%s): controller %s, %u frame(s) of ours still queued%s, tx_err %u rx_err %u",
             reason, stopped ? "stopped" : "was not running", left, left ? " (dropped)" : "",
             (unsigned) st.tx_error_counter, (unsigned) st.rx_error_counter);
  } else {
    ESP_LOGW(TAG, "CAN safe stop (%s): no TWAI driver installed - only holding TX high", reason);
  }
  can_hold_tx_recessive(tx_pin);
  {
    char b[64];
    snprintf(b, sizeof b, "%s: stop %s, %u frame(s) left", reason, stopped ? "ok" : "n/a", (unsigned) st.msgs_to_tx);
    can_note_event(b);
  }
  g_can_stopped = true;
  g_can_stop_reason = reason;
  return stopped;
}

// Undo can_safe_stop(): wait (bounded) for an idle bus on the RX pin (recessive for idle_us; 11 bit times at 50 kbps
// = 220 us), give the TX pin back to the TWAI controller and start it. The controller itself also waits for 11
// recessive bits before it takes part (bus integration), so it never joins in the middle of a frame.
inline bool can_resume(int tx_pin, int rx_pin, const char *reason, uint32_t idle_us = 1000, uint32_t max_wait_ms = 500) {
  static const char *const TAG = "trane_can";
  if (!g_can_stopped) return false;
  const gpio_num_t rx = (gpio_num_t) rx_pin;
  const uint32_t t0 = millis();
  uint32_t high_since = micros();
  bool idle = false;
  while ((millis() - t0) < max_wait_ms) {
    if (gpio_get_level(rx) == 0) high_since = micros();
    else if ((micros() - high_since) >= idle_us) { idle = true; break; }
  }
  esp_rom_gpio_connect_out_signal((uint32_t) tx_pin, TRANE_TWAI0_TX_SIG, false, false);
  const bool ok = twai_start() == ESP_OK;
  g_can_stopped = !ok;
  can_note_event((std::string(reason) + ": resume " + (ok ? "ok" : "FAILED") + (idle ? ", bus idle" : ", bus busy")).c_str());
  ESP_LOGI(TAG, "CAN resume (%s): %s, bus %s", reason, ok ? "controller started" : "twai_start FAILED",
           idle ? "idle" : "not idle within the wait (started anyway; the controller waits for bus idle itself)");
  return ok;
}

}  // namespace trane_zone
}  // namespace esphome
#endif
