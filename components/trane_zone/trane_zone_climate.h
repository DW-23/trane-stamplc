#pragma once
#include <cmath>
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/components/climate/climate.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "trane_json.h"
#include "can_safety.h"

namespace esphome {
namespace trane_zone {

// System-level state decoded from the bus (one SC360 per board).
struct SystemData {
  climate::ClimateMode mode{climate::CLIMATE_MODE_OFF};
  bool mode_known{false};
  climate::ClimateAction action{climate::CLIMATE_ACTION_IDLE};
  bool bus_ok{false};
  uint32_t last_rx_ms{0};    // any CAN frame
  uint32_t last_json_ms{0};  // last good 0x649 message
  float humidity{NAN};
  // PresetSettings from the UX360, indexed by climate::ClimatePreset
  float preset_hsp[8]{NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};
  float preset_csp[8]{NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};
};
inline SystemData g_sys;

// v8.8: ZMODE_* code (trane_json.h) <-> climate mode, and the mirror of g_pr.sys_mode into g_sys (used for restored values).
inline int code_from_mode(climate::ClimateMode m) {
  switch (m) {
    case climate::CLIMATE_MODE_HEAT: return ZMODE_HEAT;
    case climate::CLIMATE_MODE_COOL: return ZMODE_COOL;
    case climate::CLIMATE_MODE_HEAT_COOL: return ZMODE_HEAT_COOL;
    case climate::CLIMATE_MODE_OFF: return ZMODE_OFF;
    default: return ZMODE_UNKNOWN;
  }
}
inline bool mode_from_code(int c, climate::ClimateMode &m) {
  switch (c) {
    case ZMODE_HEAT: m = climate::CLIMATE_MODE_HEAT; return true;
    case ZMODE_COOL: m = climate::CLIMATE_MODE_COOL; return true;
    case ZMODE_HEAT_COOL: m = climate::CLIMATE_MODE_HEAT_COOL; return true;
    case ZMODE_OFF: m = climate::CLIMATE_MODE_OFF; return true;
    default: return false;
  }
}
// If the system mode is not known (boot, or the bus went silent) but we hold a last-known one (restored from flash or
// from the last live value), use it. g_pr.sys_mode_live stays false, so the SYSOP retries / fallback requests still run.
inline void sync_sys_mode_from_state() {
  if (g_sys.mode_known || g_pr.sys_mode < 0) return;
  climate::ClimateMode m;
  if (mode_from_code(g_pr.sys_mode, m)) {
    g_sys.mode = m;
    g_sys.mode_known = true;
  }
}

// Publish only when the value actually changed (NAN == NAN).
inline void pub_if_changed(sensor::Sensor *s, float v) {
  if (s == nullptr)
    return;
  float o = s->state;
  bool same = (std::isnan(o) && std::isnan(v)) || (!std::isnan(o) && !std::isnan(v) && std::fabs(o - v) < 0.001f);
  if (!same || !s->has_state())
    s->publish_state(v);
}
inline void pub_if_changed(text_sensor::TextSensor *s, const std::string &v) {
  if (s != nullptr && (!s->has_state() || s->state != v))
    s->publish_state(v);
}

// Passive climate entity for one UX360 zone.  All temperatures are in °F.
// State only changes when the bus reports it (no optimistic updates), and every
// write is verified against the next bus report and retried if it did not stick.
class TraneZoneClimate : public climate::Climate, public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // --- configuration ---
  void set_zone(uint8_t zone) { this->zone_ = zone; }
  void set_setpoint_limits(float lo, float hi) {
    this->min_sp_ = lo;
    this->max_sp_ = hi;
  }
  void set_deadband(float db) { this->deadband_ = db; }
  void set_verify_timeout(uint32_t ms) { this->verify_timeout_ms_ = ms; }
  void set_max_retries(uint8_t n) { this->max_retries_ = n; }
  void set_supports_heat_cool(bool v) { this->supports_heat_cool_ = v; }
  void set_supports_presets(bool v) { this->supports_presets_ = v; }
  void set_write_status_sensor(text_sensor::TextSensor *ts) { this->write_status_ = ts; }
  Trigger<climate::ClimateMode> *get_set_mode_trigger() { return &this->set_mode_trigger_; }
  Trigger<float, float> *get_set_setpoints_trigger() { return &this->set_setpoints_trigger_; }

  // --- state fed from the bus by YAML lambdas ---
  void update_current_temperature(float f);
  void update_current_humidity(float rh);
  void update_setpoints(float hsp_f, float csp_f);
  void update_mode(climate::ClimateMode mode);
  void update_action(climate::ClimateAction action);
  // Preset values as configured on the UX360 (PresetSettings). Used for both
  // writing a preset and for reporting which preset the setpoints match.
  void update_preset_values(climate::ClimatePreset p, float hsp_f, float csp_f);
  // Bus lost: show unknown temperature, refuse writes.
  void set_bus_ok(bool ok);
  bool is_bus_ok() const { return this->bus_ok_; }
  uint8_t get_zone() const { return this->zone_; }

 protected:
  climate::ClimateTraits traits() override;
  void control(const climate::ClimateCall &call) override;
  void send_setpoints_(float hsp, float csp, const char *why);
  void refresh_preset_();
  void status_(const char *fmt, ...);

  uint8_t zone_{1};
  float min_sp_{55}, max_sp_{90}, deadband_{3};
  uint32_t verify_timeout_ms_{20000};
  uint8_t max_retries_{2};
  bool supports_heat_cool_{false};
  bool supports_presets_{true};
  text_sensor::TextSensor *write_status_{nullptr};
  Trigger<climate::ClimateMode> set_mode_trigger_;
  Trigger<float, float> set_setpoints_trigger_;

  bool bus_ok_{false};
  bool have_setpoints_{false};
  bool have_mode_{false};
  bool dirty_{false};
  float current_rh_{NAN};

  float preset_hsp_[8]{NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};
  float preset_csp_[8]{NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};

  // pending writes awaiting confirmation from the bus
  bool sp_pending_{false};
  float sp_want_hsp_{NAN}, sp_want_csp_{NAN};
  uint32_t sp_deadline_{0};
  uint8_t sp_retries_{0};
  bool mode_pending_{false};
  climate::ClimateMode mode_want_{climate::CLIMATE_MODE_OFF};
  uint32_t mode_deadline_{0};
  uint8_t mode_retries_{0};
};

}  // namespace trane_zone
}  // namespace esphome
