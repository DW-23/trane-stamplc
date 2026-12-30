#include "trane_zone_climate.h"
#include <cstdarg>
#include "esphome/core/log.h"

namespace esphome {
namespace trane_zone {

static const char *const TAG = "trane_zone";

static bool same(float a, float b) {
  if (std::isnan(a) && std::isnan(b))
    return true;
  return std::fabs(a - b) < 0.05f;
}

void TraneZoneClimate::setup() {
  // Nothing is restored: until the bus reports, the entity shows unknown values
  // instead of stale numbers from flash.
  this->mode = climate::CLIMATE_MODE_OFF;
  this->action = climate::CLIMATE_ACTION_IDLE;
  this->current_temperature = NAN;
  this->target_temperature_low = NAN;
  this->target_temperature_high = NAN;
  this->preset = climate::CLIMATE_PRESET_NONE;
  this->status_("waiting for bus");
}

void TraneZoneClimate::dump_config() {
  LOG_CLIMATE("", "Trane UX360 zone", this);
  ESP_LOGCONFIG(TAG, "  Zone: %u\n  Setpoint range: %.0f-%.0f F, deadband %.0f F\n  Verify timeout: %u ms, retries %u",
                this->zone_, this->min_sp_, this->max_sp_, this->deadband_, (unsigned) this->verify_timeout_ms_,
                this->max_retries_);
}

climate::ClimateTraits TraneZoneClimate::traits() {
  auto traits = climate::ClimateTraits();
  traits.set_temperature_unit(TemperatureUnit::FAHRENHEIT);
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE |
                           climate::CLIMATE_REQUIRES_TWO_POINT_TARGET_TEMPERATURE | climate::CLIMATE_SUPPORTS_ACTION);
  // Always advertised: traits are sent once at API connect, before humidity arrives.
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_HUMIDITY);
  traits.add_supported_mode(climate::CLIMATE_MODE_OFF);
  traits.add_supported_mode(climate::CLIMATE_MODE_HEAT);
  // v8.13: COOL is back: its ZoneMode code ("3") was captured (north_v8_12_cool.log). HEAT_COOL (Auto) stays off unless
  // supports_heat_cool is set: its ZoneMode code has never been captured, so nothing could be written for it.
  traits.add_supported_mode(climate::CLIMATE_MODE_COOL);
  if (this->supports_heat_cool_)
    traits.add_supported_mode(climate::CLIMATE_MODE_HEAT_COOL);
  if (this->supports_presets_) {
    traits.add_supported_preset(climate::CLIMATE_PRESET_NONE);
    traits.add_supported_preset(climate::CLIMATE_PRESET_HOME);
    traits.add_supported_preset(climate::CLIMATE_PRESET_AWAY);
    traits.add_supported_preset(climate::CLIMATE_PRESET_SLEEP);
  }
  traits.set_visual_min_temperature(this->min_sp_);
  traits.set_visual_max_temperature(this->max_sp_);
  traits.set_visual_target_temperature_step(1.0f);
  traits.set_visual_current_temperature_step(0.5f);
  return traits;
}

void TraneZoneClimate::status_(const char *fmt, ...) {
  char buf[96];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  if (this->write_status_ != nullptr && this->write_status_->state != buf)
    this->write_status_->publish_state(buf);
}

// ---------------------------------------------------------------------------
// Commands from Home Assistant
// ---------------------------------------------------------------------------
void TraneZoneClimate::control(const climate::ClimateCall &call) {
  if (!this->bus_ok_) {
    ESP_LOGW(TAG, "Zone %u: command rejected, CAN bus data is stale", this->zone_);
    this->status_("rejected: bus offline");
    this->publish_state();  // push the real (unchanged) state back to HA
    return;
  }

  if (call.get_mode().has_value()) {
    auto m = *call.get_mode();
    if (!this->traits().supports_mode(m)) {
      ESP_LOGW(TAG, "Zone %u: mode %s not supported", this->zone_, LOG_STR_ARG(climate::climate_mode_to_string(m)));
    } else if (!this->have_mode_ || m != this->mode) {
      this->mode_want_ = m;
      this->mode_pending_ = true;
      this->mode_retries_ = 0;
      this->mode_deadline_ = millis() + this->verify_timeout_ms_;
      ESP_LOGI(TAG, "Zone %u: request mode %s", this->zone_, LOG_STR_ARG(climate::climate_mode_to_string(m)));
      this->status_("mode %s: sent", LOG_STR_ARG(climate::climate_mode_to_string(m)));
      this->set_mode_trigger_.trigger(m);
    }
  }

  bool want_sp = false;
  float hsp = this->target_temperature_low;
  float csp = this->target_temperature_high;
  bool low_changed = false;

  if (call.get_preset().has_value() && this->supports_presets_) {
    auto p = *call.get_preset();
    if (p != climate::CLIMATE_PRESET_NONE) {
      if (std::isnan(this->preset_hsp_[p]) || std::isnan(this->preset_csp_[p])) {
        ESP_LOGW(TAG, "Zone %u: preset values not yet received from the UX360", this->zone_);
        this->status_("rejected: preset values unknown");
      } else {
        hsp = this->preset_hsp_[p];
        csp = this->preset_csp_[p];
        want_sp = true;
      }
    }
  }
  if (call.get_target_temperature_low().has_value()) {
    hsp = *call.get_target_temperature_low();
    want_sp = true;
    low_changed = !same(hsp, this->target_temperature_low);
  }
  if (call.get_target_temperature_high().has_value()) {
    csp = *call.get_target_temperature_high();
    want_sp = true;
  }

  if (want_sp) {
    if (std::isnan(hsp) || std::isnan(csp)) {
      ESP_LOGW(TAG, "Zone %u: setpoints unknown, need both heat and cool values", this->zone_);
      this->status_("rejected: setpoints unknown");
    } else {
      hsp = roundf(clamp(hsp, this->min_sp_, this->max_sp_));
      csp = roundf(clamp(csp, this->min_sp_, this->max_sp_));
      if (csp - hsp < this->deadband_) {
        // keep the value the user moved, push the other one out
        if (low_changed)
          csp = std::min(this->max_sp_, hsp + this->deadband_);
        else
          hsp = std::max(this->min_sp_, csp - this->deadband_);
        if (csp - hsp < this->deadband_) {
          ESP_LOGW(TAG, "Zone %u: cannot satisfy %.0f F deadband", this->zone_, this->deadband_);
          this->status_("rejected: deadband");
          this->publish_state();
          return;
        }
      }
      this->sp_retries_ = 0;
      this->send_setpoints_(hsp, csp, "sent");
    }
  }
  // Do NOT publish optimistic state; the bus confirmation will publish it.
  this->publish_state();
}

void TraneZoneClimate::send_setpoints_(float hsp, float csp, const char *why) {
  this->sp_want_hsp_ = hsp;
  this->sp_want_csp_ = csp;
  this->sp_pending_ = true;
  this->sp_deadline_ = millis() + this->verify_timeout_ms_;
  ESP_LOGI(TAG, "Zone %u: setpoints %.0f/%.0f F %s", this->zone_, hsp, csp, why);
  this->status_("%.0f/%.0f: %s", hsp, csp, why);
  this->set_setpoints_trigger_.trigger(hsp, csp);
}

// ---------------------------------------------------------------------------
// Verification / retry, and coalesced publishing
// ---------------------------------------------------------------------------
void TraneZoneClimate::loop() {
  const uint32_t now = millis();
  if (this->sp_pending_) {
    if (same(this->target_temperature_low, this->sp_want_hsp_) &&
        same(this->target_temperature_high, this->sp_want_csp_)) {
      this->sp_pending_ = false;
      ESP_LOGI(TAG, "Zone %u: setpoints confirmed by UX360", this->zone_);
      this->status_("%.0f/%.0f: confirmed", this->sp_want_hsp_, this->sp_want_csp_);
    } else if ((int32_t) (now - this->sp_deadline_) > 0) {
      if (this->bus_ok_ && this->sp_retries_ < this->max_retries_) {
        this->sp_retries_++;
        char why[24];
        snprintf(why, sizeof(why), "retry %u", this->sp_retries_);
        this->send_setpoints_(this->sp_want_hsp_, this->sp_want_csp_, why);
      } else {
        this->sp_pending_ = false;
        ESP_LOGW(TAG, "Zone %u: setpoints %.0f/%.0f NOT confirmed (bus shows %.0f/%.0f)", this->zone_,
                 this->sp_want_hsp_, this->sp_want_csp_, this->target_temperature_low, this->target_temperature_high);
        this->status_("%.0f/%.0f: FAILED", this->sp_want_hsp_, this->sp_want_csp_);
      }
    }
  }
  if (this->mode_pending_) {
    if (this->have_mode_ && this->mode == this->mode_want_) {
      this->mode_pending_ = false;
      this->status_("mode %s: confirmed", LOG_STR_ARG(climate::climate_mode_to_string(this->mode_want_)));
    } else if ((int32_t) (now - this->mode_deadline_) > 0) {
      if (this->bus_ok_ && this->mode_retries_ < this->max_retries_) {
        this->mode_retries_++;
        this->mode_deadline_ = now + this->verify_timeout_ms_;
        ESP_LOGW(TAG, "Zone %u: mode not confirmed, retry %u", this->zone_, this->mode_retries_);
        this->set_mode_trigger_.trigger(this->mode_want_);
      } else {
        this->mode_pending_ = false;
        ESP_LOGW(TAG, "Zone %u: mode change NOT confirmed", this->zone_);
        this->status_("mode %s: FAILED", LOG_STR_ARG(climate::climate_mode_to_string(this->mode_want_)));
      }
    }
  }
  if (this->dirty_) {
    this->dirty_ = false;
    this->publish_state();
  }
}

// ---------------------------------------------------------------------------
// Bus -> entity
// ---------------------------------------------------------------------------
void TraneZoneClimate::update_current_temperature(float f) {
  if (!same(f, this->current_temperature)) {
    this->current_temperature = f;
    this->dirty_ = true;
  }
}
void TraneZoneClimate::update_current_humidity(float rh) {
  if (!same(rh, this->current_rh_)) {
    this->current_rh_ = rh;
    this->current_humidity = rh;
    this->dirty_ = true;
  }
}
void TraneZoneClimate::update_setpoints(float hsp_f, float csp_f) {
  if (std::isnan(hsp_f) || std::isnan(csp_f))
    return;
  this->have_setpoints_ = true;
  if (!same(hsp_f, this->target_temperature_low) || !same(csp_f, this->target_temperature_high)) {
    this->target_temperature_low = hsp_f;
    this->target_temperature_high = csp_f;
    this->refresh_preset_();
    this->dirty_ = true;
  }
}
void TraneZoneClimate::update_mode(climate::ClimateMode m) {
  if (!this->have_mode_ || m != this->mode) {
    this->mode = m;
    this->have_mode_ = true;
    this->dirty_ = true;
  }
}
void TraneZoneClimate::update_action(climate::ClimateAction a) {
  if (a != this->action) {
    this->action = a;
    this->dirty_ = true;
  }
}
void TraneZoneClimate::update_preset_values(climate::ClimatePreset p, float hsp_f, float csp_f) {
  if (p >= 8)
    return;
  this->preset_hsp_[p] = hsp_f;
  this->preset_csp_[p] = csp_f;
  this->refresh_preset_();
}
void TraneZoneClimate::refresh_preset_() {
  if (!this->supports_presets_)
    return;
  climate::ClimatePreset found = climate::CLIMATE_PRESET_NONE;
  for (auto p : {climate::CLIMATE_PRESET_HOME, climate::CLIMATE_PRESET_AWAY, climate::CLIMATE_PRESET_SLEEP}) {
    // v8.11: unset (NAN) targets / preset values never match (v8.10 showed Preset HOME on a card without targets)
    if (preset_matches(this->preset_hsp_[p], this->preset_csp_[p], this->target_temperature_low,
                       this->target_temperature_high)) {
      found = p;
      break;
    }
  }
  if (!this->preset.has_value() || *this->preset != found) {
    this->preset = found;
    this->dirty_ = true;
  }
}
void TraneZoneClimate::set_bus_ok(bool ok) {
  if (ok == this->bus_ok_)
    return;
  this->bus_ok_ = ok;
  if (!ok) {
    ESP_LOGW(TAG, "Zone %u: CAN data stale - marking unknown", this->zone_);
    this->current_temperature = NAN;
    this->action = climate::CLIMATE_ACTION_IDLE;
    this->status_("bus offline");
  } else {
    this->status_("bus online");
  }
  this->dirty_ = true;
}

}  // namespace trane_zone
}  // namespace esphome
