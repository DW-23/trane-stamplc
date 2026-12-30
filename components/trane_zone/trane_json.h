#pragma once
// Helpers shared by the StampPLC Trane YAML lambdas.
//  - CanJsonReassembler: rebuilds the multi-frame JSON messages seen on 0x641/0x649
//    and REJECTS a message when a frame is missing (sequence gap), the header was
//    missed, or it overflows.  The old code silently concatenated whatever arrived,
//    which produced strings like "Bedroo3" and {"GetPr"ODSETTING.
//  - Bounded JSON lookups: jsection()/jstr()/jnum() only search inside one object,
//    so a field from another section/zone can no longer be picked up by mistake.
// v6: this reassembler is the v2 code (the only version proven to parse on the South board,
// log 12/8 16:59) UNCHANGED in behaviour. Additions are observation-only: an "ignored frame"
// counter, partial()/looks_sensitive() for the raw-frame diagnostic, and redaction of
// certificate/secret-looking text in the discard warning.
// Framing (v8, from the 12/9 v7 raw log: 60+ real headers on 0x641 and 0x649, 47/47 end markers):
//   header frame : C2 0A 30 00 <declared LE16> 00 00   (declared = JSON length + 1 for the NUL; NO payload in the header)
//   middle frames: byte0 = counter 1,2,3..63 (wraps to 1), payload bytes 1..7
//   final frame  : byte0 = 0x80 | ceil(declared/7), payload = remaining bytes incl. the NUL terminator
//   end marker   : zero-filled frame, byte0 = 0xC1 + 4*(7 - bytes_in_final_frame)  (C1 D9 D5 D1 CD C9 C5)
//   Note: the old "payload bytes 5..7 of the header" were really the high byte of the length (0x01/0x02/0x07 seen
//   as a 'prefix byte'), and the old "(byte0&0x7F)-1 bytes used" rule truncated short messages whose final frame
//   was full (seen live: Last JSON 641 = {"GetProfile":"ODSETTING). v8 reads the final frame up to the NUL.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome {
namespace trane_zone {

// ---------------------------------------------------------------------------
// Shared decoded state (written by the 0x649/0x641/0x490 lambdas in
// stamplc-base.yaml, read by the per-zone package). Index 1..6 = zone number.
// ---------------------------------------------------------------------------
struct ZoneData {
  float temp_f{NAN};
  float hsp_f{NAN};
  float csp_f{NAN};
  float airflow{NAN};
  float demand{NAN};
  std::string state;
  int zone_mode{-1};      // v8.7: ZoneSettings.N.ZoneMode (0 = zone OFF, 2 = zone on); -1 = not seen yet / not reported
  std::string zone_mode_str;
  std::string hc_status;  // v8.5: ZoneStatus.N.HcStatus per zone (North v12 log: zone 1 "C", zone 2 "3" while zone 2 heated)
  bool calling{true};  // v7: per-zone hysteresis state for the derived zone action
  uint32_t setpoint_ms{0};  // millis() of the last setpoint update from the bus (0 = never, i.e. none or only restored values)
  uint32_t zone_mode_ms{0};  // v8.8: millis() of the last ZoneMode seen on the bus (0 = never; a restored value leaves it 0)
};
inline ZoneData g_zone[7];

// ---------------------------------------------------------------------------
// v8.7: which mode a zone card shows. Plain ints so the host test can use it (no ESPHome climate headers):
//   0 = OFF, 1 = HEAT, 2 = COOL, 3 = HEAT_COOL, -1 = NOT KNOWN (nothing received yet; the card keeps its
//   startup value, which is OFF - see README).
// v8.13: a card shows ITS OWN zone's mode (ZoneSettings.N.ZoneMode). Captured wire codes (north_v8_12_cool.log 16:54-16:55):
//   "0" = off, "2" = heating, "3" = cooling. The wall unit allows mixed zones (one heat, one cool); the SC360 then reports
//   SystemOpStatus.B = "A" (heat) - B is cool only when every zone that is on is cooling, so B is NOT a per-zone mode.
// "Auto" has not been captured: any other code (and "not seen yet", -1) is not mapped and falls back to the system mode
// (SystemOpStatus.B) when it is known; otherwise the card is left as it is.
// NOTE: the ZMODE_* values below are CARD mode codes, not the wire ZoneMode codes (see zone_card_mode_from_code).
enum { ZMODE_UNKNOWN = -1, ZMODE_OFF = 0, ZMODE_HEAT = 1, ZMODE_COOL = 2, ZMODE_HEAT_COOL = 3 };
inline int zone_card_mode_from_code(int zone_mode_code) {
  switch (zone_mode_code) {
    case 0: return ZMODE_OFF;
    case 2: return ZMODE_HEAT;
    case 3: return ZMODE_COOL;
    default: return ZMODE_UNKNOWN;  // -1 (not seen), "1"/"4".. (Auto? never captured)
  }
}
inline int resolve_zone_mode(int zone_mode_code, bool sys_mode_known, int sys_mode) {
  const int own = zone_card_mode_from_code(zone_mode_code);
  if (own != ZMODE_UNKNOWN) return own;
  if (sys_mode_known) return sys_mode;
  return ZMODE_UNKNOWN;
}

// ---------------------------------------------------------------------------
inline bool bus_fresh(uint32_t last_ms, uint32_t max_age_ms) {
  return last_ms != 0 && (millis() - last_ms) < max_age_ms;
}

// ---------------------------------------------------------------------------
// Multi-frame reassembly
// ---------------------------------------------------------------------------
class CanJsonReassembler {
 public:
  explicit CanJsonReassembler(const char *tag, size_t max_len = 1536) : tag_(tag), max_len_(max_len) {}

  // Feed one CAN frame. Returns true when a complete, consistent message is in `out`.
  bool feed(const std::vector<uint8_t> &x, std::string &out, bool strict_seq) {
    if (x.empty())
      return false;
    const uint8_t seq = x[0];
    // v7: ONLY 0xC2 starts a message. The v6 raw log (12/8 18:30-18:32) shows every real header is
    // "C2 0A 30 00 <len LE> 00 00"; the zero-filled frames C1/C5/CD 00.. right after a message are
    // end-of-message markers. v2-v6 treated them as headers (mask 0xF0), which left an empty
    // message open, so the zero-filled D1/D5/D9 00.. marker after it was counted as
    // "Final frame without header" (= most of CAN JSON Dropped). Now they are ignored.
    // v8: a FINAL frame of a 66-frame message (456-462 bytes) is also 0xC2 (0x80 | 66); headers always have 0A 30 in
    // bytes 1-2 (JSON text never contains 0x0A), so require that to tell them apart.
    if (seq == 0xC2 && x.size() >= 3 && x[1] == 0x0A && x[2] == 0x30) {  // header
      if (this->active_ && !this->buf_.empty()) {
        this->dropped_++;
        ESP_LOGW(this->tag_, "Header received before previous message finished (%u bytes discarded)",
                 (unsigned) this->buf_.size());
      }
      this->buf_.clear();
      this->active_ = true;
      this->corrupt_ = false;
      this->next_seq_ = 1;
      // v8: declared length is bytes 4-5 (LE); bytes 1-2 are the constant 0A 30. The header carries no payload.
      this->declared_ = x.size() >= 6 ? (uint16_t) (x[4] | (x[5] << 8)) : 0;
      return false;
    }
    if (seq & 0x80) {  // final
      if (!this->active_) {
        this->ignored_++;  // v7: zero-filled end-of-message marker (D1/D5/D9 00..): counted as ignored
        return false;
      }
      if (this->buf_.empty()) {  // v7: header-only exchange (C2 0A 30 00 3C 00 00 00 / 80 0A 30 ...): no JSON
        this->active_ = false;
        this->empty_++;
        return false;
      }
      // v8: read up to 7 payload bytes and stop at the NUL terminator (byte0 low bits are the frame count,
      // not a byte count; bytes after the NUL are stale copies of the previous frame).
      for (int i = 1; i < 8 && i < (int) x.size(); i++) {
        if (x[i] == 0)
          break;
        this->append_(x[i]);
      }
      this->active_ = false;
      if (this->corrupt_ && looks_sensitive(this->buf_)) {
        this->bulk_++;  // v7: the ~1.8 KB certificate blob is skipped on purpose -> ignored, not dropped
        this->buf_.clear();
        return false;
      }
      if (this->corrupt_) {
        this->dropped_++;
        ESP_LOGW(this->tag_, "Discarded corrupt message (%u bytes): %.60s...", (unsigned) this->buf_.size(),
                 looks_sensitive(this->buf_) ? "[certificate/secret-like content not logged]" : this->buf_.c_str());
        this->buf_.clear();
        return false;
      }
      if (this->declared_ != 0 && this->declared_ != this->buf_.size() + 1) {
        ESP_LOGV(this->tag_, "Length field %u != assembled %u + NUL (informational)", this->declared_,
                 (unsigned) this->buf_.size());
      }
      this->ok_++;
      out.swap(this->buf_);
      this->buf_.clear();
      return true;
    }
    // middle frame
    if (!this->active_) {
      this->ignored_++;  // v6: counted only; behaviour as v2
      return false;      // header was missed; ignore until next header
    }
    if (strict_seq && this->next_seq_ <= 0x3F && seq != this->next_seq_) {
      if (!this->corrupt_)
        ESP_LOGW(this->tag_, "Frame sequence gap: expected %u got %u", this->next_seq_, seq);
      this->corrupt_ = true;
    }
    this->next_seq_ = seq + 1;
    for (size_t i = 1; i < x.size(); i++)
      this->append_(x[i]);
    return false;
  }

  uint32_t ok_count() const { return this->ok_; }
  uint32_t dropped_count() const { return this->dropped_; }
  // v6/v7: middle frames that arrived with no message in progress + zero-filled end-of-message
  // markers (D1/D5/D9 00..) + certificate blobs skipped at the 1536-byte cap. Harmless.
  uint32_t ignored_count() const { return this->ignored_ + this->bulk_; }
  // v7: header-only exchanges with no JSON payload (not counted as messages any more).
  uint32_t empty_count() const { return this->empty_; }
  const std::string &partial() const { return this->buf_; }
  bool in_progress() const { return this->active_; }

  // True for text that must never reach the log (PEM blocks, keys, passwords, tokens).
  static bool looks_sensitive(const std::string &t) {
    static const char *const pats[] = {"-----BEGIN", "PRIVATE", "assword", "ASSWORD", "ecret", "ECRET",
                                       "oken", "OKEN", "psk", "PSK", "apikey", "ApiKey", "api_key"};
    for (const char *p : pats)
      if (t.find(p) != std::string::npos)
        return true;
    return false;
  }

 protected:
  void append_(uint8_t c) {
    if (c == 0)
      return;
    if (this->buf_.size() >= this->max_len_) {
      this->corrupt_ = true;  // never parse a truncated message
      return;
    }
    this->buf_ += (char) c;
  }
  const char *tag_;
  size_t max_len_;
  std::string buf_;
  bool active_{false};
  bool corrupt_{false};
  uint8_t next_seq_{1};
  uint16_t declared_{0};
  uint32_t ok_{0};
  uint32_t dropped_{0};
  uint32_t ignored_{0};
  uint32_t empty_{0};
  uint32_t bulk_{0};

};

// ---------------------------------------------------------------------------
// v8: TX encoder. "native" = exactly what the other nodes put on the bus (see the framing comment at the top);
// "legacy" = the pre-v8 encoding (C2 <len LE> 00.., 0x80|(remaining+1) final, no marker) kept only so it can be
// switched back with can_tx_framing: "legacy". Returns the frames in send order.
// ---------------------------------------------------------------------------
inline std::vector<std::vector<uint8_t>> encode_json_frames(const std::string &json, bool native) {
  std::vector<std::vector<uint8_t>> out;
  const int total = (int) json.size();
  if (!native) {
    out.push_back({0xC2, (uint8_t) (total & 0xFF), (uint8_t) ((total >> 8) & 0xFF), 0, 0, 0, 0, 0});
    int off = 0;
    uint8_t seq = 1;
    while (off < total) {
      const int rem = total - off;
      std::vector<uint8_t> f(8, 0);
      if (rem <= 7) {
        f[0] = 0x80 | (uint8_t) (rem + 1);
        for (int i = 0; i < rem; i++) f[i + 1] = (uint8_t) json[off + i];
        out.push_back(f);
        break;
      }
      f[0] = seq++;
      for (int i = 0; i < 7; i++) f[i + 1] = (uint8_t) json[off + i];
      out.push_back(f);
      off += 7;
    }
    return out;
  }
  const int declared = total + 1;  // JSON + NUL
  out.push_back({0xC2, 0x0A, 0x30, 0x00, (uint8_t) (declared & 0xFF), (uint8_t) ((declared >> 8) & 0xFF), 0, 0});
  const int frames = (declared + 6) / 7;  // data frames incl. the final one
  int off = 0;
  for (int k = 1; k <= frames; k++) {
    std::vector<uint8_t> f(8, 0);
    const int n = (k < frames) ? 7 : declared - 7 * (frames - 1);  // bytes (incl. NUL) in this frame
    f[0] = (k < frames) ? (uint8_t) (((k - 1) % 63) + 1) : (uint8_t) (0x80 | (frames & 0x7F));
    for (int i = 0; i < n; i++) f[1 + i] = (off + i < total) ? (uint8_t) json[off + i] : 0;  // last byte = NUL
    off += n;
    out.push_back(f);
    if (k == frames) {
      std::vector<uint8_t> m(8, 0);
      m[0] = (uint8_t) (0xC1 + 4 * (7 - n));
      out.push_back(m);
    }
  }
  return out;
}

// Last time ANY frame was seen on 0x641 or 0x649 (set by both on_frame lambdas); the TX script waits for a quiet
// bus before sending. g_last_tx_ms = when our last message started (used to log the reply window).
inline uint32_t g_last_641_649_ms = 0;
inline uint32_t g_first_json_rx_ms = 0;  // v8.2: first frame RECEIVED on 0x641/0x649 (set by the RX handlers only)
inline bool g_boot_req_sent = false;  // v8.3/v8.4: the boot request has been sent (boot_req_step never waits for on_boot)
inline uint32_t g_boot_req_sent_ms = 0;  // v8.8: millis() when it was sent (the fallback requests wait fallback_after_s after this)
inline uint32_t g_tx_starts = 0;           // v8.4: number of messages passed to the TX encoder
inline uint32_t g_skip_quiet_bus = 0;      // v8.4: sends skipped because the bus never went quiet
inline uint32_t g_blocked_by_tx_gate = 0;  // v8.4: sends refused by can_tx_enabled/can_request_state
inline uint32_t g_last_tx_ms = 0;          // when our last message started (used to log the reply window)

// v8.4 boot-request state machine (1 s interval). Send when not yet sent AND (the first received 0x641/0x649 frame is
// >= quiet_ms old, or uptime >= max_ms (give up waiting)). Wrap-safe for the (now - first_rx) difference.
inline bool boot_req_step(uint32_t now, bool already_sent, uint32_t first_rx, uint32_t quiet_ms, uint32_t max_ms) {
  if (already_sent)
    return false;
  const bool ready = first_rx != 0 && (now - first_rx) >= quiet_ms;
  const bool give_up = now >= max_ms;
  return ready || give_up;
}

inline CanJsonReassembler g_rx_649("can649");
inline CanJsonReassembler g_rx_641("can641");

// ---------------------------------------------------------------------------
// Bounded JSON helpers (the UX360 JSON is flat-ish and all values are strings)
// ---------------------------------------------------------------------------
static const size_t JNPOS = std::string::npos;

// Find "key":{ ... } within [from, to) and return the brace positions in s/e.
inline bool jsection(const std::string &j, const char *key, size_t from, size_t to, size_t &s, size_t &e) {
  if (to > j.size())
    to = j.size();
  std::string pat = std::string("\"") + key + "\":";
  size_t p = j.find(pat, from);
  while (p != JNPOS && p < to) {
    size_t q = p + pat.size();
    while (q < to && j[q] == ' ')
      q++;
    if (q < to && j[q] == '{') {
      int depth = 0;
      bool in_str = false;
      for (size_t i = q; i < to; i++) {
        char c = j[i];
        if (in_str) {
          if (c == '\\')
            i++;
          else if (c == '"')
            in_str = false;
          continue;
        }
        if (c == '"')
          in_str = true;
        else if (c == '{')
          depth++;
        else if (c == '}') {
          if (--depth == 0) {
            s = q;
            e = i;
            return true;
          }
        }
      }
      return false;  // unbalanced -> truncated message, do not guess
    }
    p = j.find(pat, p + 1);
  }
  return false;
}
inline bool jsection(const std::string &j, const char *key, size_t &s, size_t &e) {
  return jsection(j, key, 0, j.size(), s, e);
}

// Find "key":"value" within [s, e]. Returns false if absent.
inline bool jstr(const std::string &j, size_t s, size_t e, const char *key, std::string &out) {
  std::string pat = std::string("\"") + key + "\":\"";
  size_t p = j.find(pat, s);
  if (p == JNPOS || p > e)
    return false;
  p += pat.size();
  size_t q = j.find('"', p);
  if (q == JNPOS || q > e)
    return false;
  out = j.substr(p, q - p);
  return true;
}
// Same, anywhere in the message (keeps the old behaviour for fields whose
// containing section is not known, e.g. HoldText / HcStatus).
inline bool jstr_any(const std::string &j, const char *key, std::string &out) {
  return jstr(j, 0, j.size(), key, out);
}

// Numeric string value; NAN if absent, empty, or not a number ("--", "TA_INV_HI").
inline float jnum(const std::string &j, size_t s, size_t e, const char *key) {
  std::string v;
  if (!jstr(j, s, e, key, v) || v.empty())
    return NAN;
  char *end = nullptr;
  float f = strtof(v.c_str(), &end);
  if (end == v.c_str() || (end != nullptr && *end != '\0'))
    return NAN;
  return f;
}

// Many sections arrive wrapped as {"Section":{"Update":{...}}} or {"Put":{...}}.
// Narrow [s,e] to the wrapper if present so field searches stay inside it.
inline void junwrap(const std::string &j, size_t &s, size_t &e) {
  static const char *const WRAPPERS[] = {"Update", "Put", "Set", "Response", "Get"};
  for (const char *w : WRAPPERS) {
    size_t ws, we;
    if (jsection(j, w, s, e + 1, ws, we)) {
      s = ws;
      e = we;
      return;
    }
  }
}

// ===========================================================================
// v8.8: persistence of the last-known state + fallback GetProfile requests.
// Everything below is plain C++ (no ESPHome climate/preferences headers) so hosttest/test.cpp runs the real code.
// The YAML only does the I/O (ESPPreferenceObject load/save, publishing text sensors, sending the request).
// ===========================================================================

// What is kept in flash. -1 = unknown. Whole degrees F (the UX360 uses whole degrees). Small on purpose.
struct SavedState {
  uint32_t magic{0};
  int8_t sys_mode{-1};         // ZMODE_* (0 off, 1 heat, 2 cool, 3 heat_cool) from SystemOpStatus.B
  int8_t zone_mode[7];         // ZoneSettings.N.ZoneMode digit (0 off, 2 heat, 3 cool), index 1..6
  int16_t hsp[7];              // ZoneStatus.N / SpOverride.N Hsp
  int16_t csp[7];              // Csp
  uint32_t saved_epoch{0};     // wall-clock time of the save (0 = clock not valid at that time)
  SavedState() {
    for (int i = 0; i < 7; i++) { zone_mode[i] = -1; hsp[i] = -1; csp[i] = -1; }
  }
};
static const uint32_t SAVED_STATE_MAGIC = 0x54523801u;  // "TR8" + layout version 1; a changed struct layout must change this

inline bool saved_state_valid(const SavedState &s) {
  if (s.magic != SAVED_STATE_MAGIC) return false;
  if (s.sys_mode < -1 || s.sys_mode > 3) return false;
  for (int z = 1; z <= 6; z++) {
    if (s.zone_mode[z] < -1 || s.zone_mode[z] > 9) return false;
    if (s.hsp[z] != -1 && (s.hsp[z] <= 30 || s.hsp[z] >= 100)) return false;
    if (s.csp[z] != -1 && (s.csp[z] <= 30 || s.csp[z] >= 100)) return false;
  }
  return true;
}

// Runtime bookkeeping that is not per zone. sys_mode mirrors g_sys.mode as a plain int (ZMODE_*).
struct PersistRuntime {
  int sys_mode{-1};            // current system mode (live or restored); -1 unknown
  bool sys_mode_live{false};   // true only after SystemOpStatus.B arrived on the bus (cleared when the bus goes silent)
  uint32_t live_update_ms{0};  // millis() of the last LIVE state update (mode, zone mode or setpoints); 0 = none since boot
  bool restored{false};        // a saved state was loaded and seeded at boot
  bool stored_valid{false};    // `stored` holds what is in flash
  SavedState stored;           // last state known to be in flash
  uint32_t saved_epoch{0};     // when the restored state was saved (0 = unknown)
  int inferred_mode{-1};       // v8.9: system mode INFERRED from evidence while sys_mode is unknown (never saved, never "live")
  std::string mode_basis;      // v8.9: why (text for State Source), empty when not inferred
};
inline PersistRuntime g_pr;

// v8.9: a zone whose own ZoneMode is "on" needs a system mode (heat/cool) to show on its card. v8.8 North log 15:36:24: the
// wall unit turned zone 1 on (ZoneMode "2" seen live) while the system mode was unknown (first boot after the flash, no
// SystemOpStatus reply) -> the card stayed OFF. When no live/restored/last-known system mode exists, infer it:
//   1. SystemOpStatus.C stage text contains "Cool"            -> COOL
//   2. any zone's HcStatus is "3" (heating, seen while the North zone heated) -> HEAT
//   3. outdoor air temperature known: below heat_below_f      -> HEAT, otherwise COOL
//   4. nothing                                                -> -1 (unknown, the card is left as it is)
// An inferred mode is shown but never saved to flash and never counts as live (SYSOP retries / fallback keep running);
// the real SystemOpStatus.B replaces it as soon as it arrives.
struct ModeEvidence {
  std::string stage;           // SystemOpStatus.C text ("--" idle, "HP Stage 1", ...)
  bool hc_heating{false};      // any zone HcStatus == "3"
  float outdoor_f{NAN};
};
inline int infer_system_mode(const ModeEvidence &ev, float heat_below_f, std::string &basis) {
  if (ev.stage.find("Cool") != std::string::npos) { basis = "stage '" + ev.stage + "'"; return ZMODE_COOL; }
  if (ev.hc_heating) { basis = "zone HcStatus 3 (heating)"; return ZMODE_HEAT; }
  if (!std::isnan(ev.outdoor_f) && ev.outdoor_f > -50 && ev.outdoor_f < 150) {
    char b[64];
    snprintf(b, sizeof b, "outdoor air %.0f F %s %.0f F", ev.outdoor_f, ev.outdoor_f < heat_below_f ? "<" : ">=", heat_below_f);
    basis = b;
    return ev.outdoor_f < heat_below_f ? ZMODE_HEAT : ZMODE_COOL;
  }
  basis.clear();
  return ZMODE_UNKNOWN;
}
// Effective mode of one zone card. Like resolve_zone_mode, plus the inferred system mode, which is only used for a zone whose own
// ZoneMode is on (> 0) but is not a mapped code (v8.13: 2 and 3 are mapped, so this is only an unknown/Auto code): a zone with no
// ZoneMode known is never turned on by an inference.
inline int resolve_zone_mode_inferred(int zone_mode_code, bool sys_mode_known, int sys_mode, int inferred_mode) {
  const int r = resolve_zone_mode(zone_mode_code, sys_mode_known, sys_mode);
  if (r != ZMODE_UNKNOWN) return r;
  if (zone_mode_code > 0 && inferred_mode >= 0) return inferred_mode;
  return ZMODE_UNKNOWN;
}

inline void note_live_update(uint32_t now) { g_pr.live_update_ms = now ? now : 1; }
inline void note_sys_mode_live(int code, uint32_t now) {
  g_pr.sys_mode = code;
  g_pr.sys_mode_live = true;
  note_live_update(now);
}

// Seed anything that has NO live value yet from the saved state. Live bus data always wins: a field that already has a
// live value (setpoint_ms/zone_mode_ms != 0, sys_mode_live) is never touched, and the parsers overwrite seeded values.
inline void seed_state(const SavedState &s) {
  if (!saved_state_valid(s)) return;
  if (!g_pr.sys_mode_live && g_pr.sys_mode < 0 && s.sys_mode >= 0) g_pr.sys_mode = s.sys_mode;
  for (int z = 1; z <= 6; z++) {
    ZoneData &zd = g_zone[z];
    if (zd.zone_mode_ms == 0 && zd.zone_mode < 0 && s.zone_mode[z] >= 0) {
      zd.zone_mode = s.zone_mode[z];
      zd.zone_mode_str = std::string(1, (char) ('0' + s.zone_mode[z]));
    }
    if (zd.setpoint_ms == 0) {
      if (std::isnan(zd.hsp_f) && s.hsp[z] > 0) zd.hsp_f = (float) s.hsp[z];
      if (std::isnan(zd.csp_f) && s.csp[z] > 0) zd.csp_f = (float) s.csp[z];
    }
  }
  g_pr.saved_epoch = s.saved_epoch;
  g_pr.restored = true;
}

// Build what should be in flash now: start from what is stored (so fields we do not know yet are kept) and overlay every
// value we currently have (live or restored - restored ones equal the stored ones, so they never cause a write).
inline SavedState build_snapshot(const SavedState &prev, bool prev_valid, uint32_t epoch) {
  SavedState s;
  if (prev_valid) s = prev;
  s.magic = SAVED_STATE_MAGIC;
  if (g_pr.sys_mode >= 0 && g_pr.sys_mode <= 3) s.sys_mode = (int8_t) g_pr.sys_mode;
  for (int z = 1; z <= 6; z++) {
    const ZoneData &zd = g_zone[z];
    if (zd.zone_mode >= 0 && zd.zone_mode <= 9) s.zone_mode[z] = (int8_t) zd.zone_mode;
    if (!std::isnan(zd.hsp_f) && zd.hsp_f > 30 && zd.hsp_f < 100) s.hsp[z] = (int16_t) lroundf(zd.hsp_f);
    if (!std::isnan(zd.csp_f) && zd.csp_f > 30 && zd.csp_f < 100) s.csp[z] = (int16_t) lroundf(zd.csp_f);
  }
  s.saved_epoch = epoch;
  return s;
}

// Compares the persisted fields only (not saved_epoch).
inline bool state_differs(const SavedState &a, const SavedState &b) {
  if (a.sys_mode != b.sys_mode) return true;
  for (int z = 1; z <= 6; z++)
    if (a.zone_mode[z] != b.zone_mode[z] || a.hsp[z] != b.hsp[z] || a.csp[z] != b.csp[z]) return true;
  return false;
}

// v8.9: true if the record holds at least one known value. v8.8 wrote an all-unknown record on its very first boot (15:33:09 log).
inline bool state_has_data(const SavedState &s) {
  if (s.sys_mode >= 0) return true;
  for (int z = 1; z <= 6; z++)
    if (s.zone_mode[z] >= 0 || s.hsp[z] > 0 || s.csp[z] > 0) return true;
  return false;
}

// Flash-wear protection (write only on change, coalesced):
//  - nothing is written while the snapshot equals what is stored;
//  - a change must be stable for settle_ms (the boot burst delivers mode/setpoints in many messages -> one write);
//  - after a write, at least min_interval_ms pass before the next one (the first write after boot is not delayed).
// Worst case = 1 write / min_interval_ms and only while the wall unit keeps changing the state.
struct SaveGate {
  bool dirty{false};
  SavedState pending;
  uint32_t last_change_ms{0};
  uint32_t last_save_ms{0};
  bool ever_saved{false};
  bool tick(const SavedState &snap, const SavedState &stored, bool stored_valid, uint32_t now, uint32_t settle_ms,
            uint32_t min_interval_ms) {
    if (!stored_valid && !state_has_data(snap)) {  // v8.9: never write an all-unknown record
      dirty = false;
      return false;
    }
    if (stored_valid && !state_differs(snap, stored)) {
      dirty = false;
      return false;
    }
    if (!dirty || state_differs(snap, pending)) {
      dirty = true;
      pending = snap;
      last_change_ms = now;
    }
    if ((now - last_change_ms) < settle_ms) return false;
    if (ever_saved && (now - last_save_ms) < min_interval_ms) return false;
    return true;
  }
  void saved(uint32_t now) {
    ever_saved = true;
    last_save_ms = now;
    dirty = false;
  }
};
inline SaveGate g_save_gate;

// ---- v8.15: last-known zone room temperatures (separate flash record, own write gate) --------------------------------
// Zones 2-6 get their room temperature only from ZoneStatus.N.H in the SC360 boot burst / on change (zone 1: 0x490, every few
// seconds). After a board restart with no burst (North v8.14 flash 2: 63 s with no JSON at all) a zone's temperature is NaN
// and the HA thermostat card shows the mode text ("Heat") instead of a temperature. The last temperature seen is kept in
// flash (tenths of a degree F, 0 = unknown) and shown on the CARD only while the zone has no live value and the record is not
// older than a limit. The "Zone Temp" sensor stays live-only. Never used for control logic.
struct SavedTemps {
  uint32_t magic{0};
  uint32_t saved_epoch{0};       // wall-clock time of the save (0 = clock not valid then -> never used)
  int16_t tenths[7]{0, 0, 0, 0, 0, 0, 0};   // index 1..6, 0 = unknown
};
static const uint32_t SAVED_TEMPS_MAGIC = 0x54523A01u;
inline bool saved_temps_valid(const SavedTemps &t) {
  if (t.magic != SAVED_TEMPS_MAGIC) return false;
  for (int z = 1; z <= 6; z++)
    if (t.tenths[z] != 0 && (t.tenths[z] < 400 || t.tenths[z] > 1100)) return false;
  return true;
}
struct TempRestore {
  bool have{false};
  uint32_t epoch{0};
  float temp_f[7]{NAN, NAN, NAN, NAN, NAN, NAN, NAN};
};
inline TempRestore g_temp_restore;
inline void seed_temps(const SavedTemps &t) {
  if (!saved_temps_valid(t)) return;
  g_temp_restore.have = true;
  g_temp_restore.epoch = t.saved_epoch;
  for (int z = 1; z <= 6; z++) g_temp_restore.temp_f[z] = t.tenths[z] ? t.tenths[z] / 10.0f : NAN;
}
// The temperature for a zone card: live value if there is one, otherwise the restored one if it is fresh enough
// (needs a valid wall clock now and when it was saved), otherwise NaN. used_restored tells which one it is.
inline float card_temperature(int z, uint32_t now_epoch, uint32_t max_age_s, bool *used_restored = nullptr) {
  if (used_restored) *used_restored = false;
  if (z < 1 || z > 6) return NAN;
  const float live = g_zone[z].temp_f;
  if (!std::isnan(live)) return live;
  if (!g_temp_restore.have || std::isnan(g_temp_restore.temp_f[z])) return NAN;
  if (now_epoch == 0 || g_temp_restore.epoch == 0 || now_epoch < g_temp_restore.epoch) return NAN;
  if ((now_epoch - g_temp_restore.epoch) > max_age_s) return NAN;
  if (used_restored) *used_restored = true;
  return g_temp_restore.temp_f[z];
}
inline int count_restored_temps(uint32_t now_epoch, uint32_t max_age_s) {
  int n = 0;
  for (int z = 1; z <= 6; z++) {
    bool r = false;
    card_temperature(z, now_epoch, max_age_s, &r);
    if (r) n++;
  }
  return n;
}
// Snapshot of the live temperatures, overlaid on what is stored (zones without a live value keep the stored one).
inline SavedTemps build_temps(const SavedTemps &prev, bool prev_valid, uint32_t epoch) {
  SavedTemps t;
  if (prev_valid) t = prev;
  t.magic = SAVED_TEMPS_MAGIC;
  for (int z = 1; z <= 6; z++) {
    const float v = g_zone[z].temp_f;
    if (!std::isnan(v) && v >= 40.0f && v <= 110.0f) t.tenths[z] = (int16_t) lroundf(v * 10.0f);
  }
  t.saved_epoch = epoch;
  return t;
}
// Flash-wear gate for the temperature record: first write after boot needs a live temperature that the record lacks (a few
// minutes after the burst, settle_ms); afterwards a write only when a zone moved by >= min_delta_tenths, but at most every
// min_interval_ms, plus a refresh every refresh_ms so the record's age stays below the staleness limit while nothing changes.
// Never writes without a valid clock (an undated record would be unusable). Worst case: min_interval 1 h -> 24 writes a day.
struct TempGate {
  uint32_t first_live_ms{0};
  uint32_t last_save_ms{0};
  bool ever_saved{false};
  bool tick(const SavedTemps &snap, const SavedTemps &stored, bool stored_valid, uint32_t now_ms, uint32_t now_epoch,
            uint32_t settle_ms, uint32_t min_interval_ms, uint32_t refresh_ms, int min_delta_tenths) {
    bool any_live = false;
    for (int z = 1; z <= 6; z++) if (!std::isnan(g_zone[z].temp_f)) any_live = true;
    if (!any_live || now_epoch == 0) return false;
    if (first_live_ms == 0) first_live_ms = now_ms ? now_ms : 1;
    if ((now_ms - first_live_ms) < settle_ms) return false;
    bool need = !stored_valid;
    bool refresh = false;
    if (stored_valid) {
      for (int z = 1; z <= 6; z++) {
        const int a = snap.tenths[z], b = stored.tenths[z];
        if ((a == 0) != (b == 0)) need = true;
        else if (a != 0 && std::abs(a - b) >= min_delta_tenths) need = true;
      }
      if (stored.saved_epoch == 0 || (now_epoch > stored.saved_epoch && (uint64_t) (now_epoch - stored.saved_epoch) * 1000ull >= (uint64_t) refresh_ms)) refresh = true;
    }
    if (!need && !refresh) return false;
    if (ever_saved && (now_ms - last_save_ms) < min_interval_ms) return false;
    return true;
  }
  void saved(uint32_t now_ms) { ever_saved = true; last_save_ms = now_ms; }
};
inline TempGate g_temp_gate;
inline SavedTemps g_temps_stored;     // what is in flash (valid only if g_temps_stored_valid)
inline bool g_temps_stored_valid{false};

// ---- fallback GetProfile requests ----------------------------------------------------------------
// Used when neither SystemOpStatus.B nor the ZoneSettings of the boot burst has arrived (UX360 reboot-less SC360 stays
// silent: v8.6 North log, SYSOP Acked but unanswered). Only GetProfile reads (allowed with can_tx_enabled=false).
inline bool profile_name_ok(const std::string &n) {
  if (n.empty() || n.size() > 24) return false;
  for (char c : n)
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
  return true;
}
// "ZONESTATE, THERMOSETTINGS,..." -> list of valid upper-case names (invalid entries are skipped, never sent).
inline std::vector<std::string> split_profiles(const std::string &csv) {
  std::vector<std::string> out;
  std::string cur;
  for (size_t i = 0; i <= csv.size(); i++) {
    char c = i < csv.size() ? csv[i] : ',';
    if (c == ',') {
      std::string n;
      for (char ch : cur)
        if (ch != ' ' && ch != '\t') n += (char) ((ch >= 'a' && ch <= 'z') ? ch - 32 : ch);
      if (profile_name_ok(n)) out.push_back(n);
      cur.clear();
    } else {
      cur += c;
    }
  }
  return out;
}
inline std::string profile_request_json(const std::string &name) { return std::string("{\"GetProfile\":\"") + name + "\"}"; }

// Do we still lack the state the boot burst normally delivers? (system mode never answered, or no ZoneMode ever seen)
inline bool state_missing() { return !g_pr.sys_mode_live || g_zone[1].zone_mode_ms == 0; }

struct FallbackState {
  int sent{0};                 // requests sent so far this boot (bounded by max_requests and the list length)
  uint32_t last_send_ms{0};
  uint32_t last_msgs{0};       // g_rx_649 ok_count when the last request was sent
  bool judged{true};           // the last request's answered/unanswered verdict was already logged
  std::string last_name;
  std::string summary;         // "ZONESTATE:answered THERMOSETTINGS:no reply ..."
};
inline FallbackState g_fb;

// Returns the index into the profile list to request now, or -1. Called every second.
//  - only after the boot SYSOP request was sent and the bus carries traffic;
//  - only while state_missing; waits after_ms after the boot request; gap_ms between requests (the TX script
//    additionally waits for a quiet bus); at most max_requests (and at most one per profile) per boot.
inline int fallback_step(FallbackState &st, uint32_t now, bool boot_sent, uint32_t boot_sent_ms, bool bus_ok, bool missing,
                         uint32_t after_ms, uint32_t gap_ms, int max_requests, int n_profiles) {
  if (!boot_sent || !bus_ok || !missing) return -1;
  if (st.sent >= max_requests || st.sent >= n_profiles) return -1;
  if ((now - boot_sent_ms) < after_ms) return -1;
  if (st.sent > 0 && (now - st.last_send_ms) < gap_ms) return -1;
  return st.sent;
}

// ---- diagnostic text ("State Source") -------------------------------------------------------------
inline std::string age_text(uint32_t sec) {
  char b[24];
  if (sec < 60) snprintf(b, sizeof b, "<1 min");
  else if (sec < 3600) snprintf(b, sizeof b, "%u min", (unsigned) (sec / 60));
  else snprintf(b, sizeof b, "%u h %u min", (unsigned) (sec / 3600), (unsigned) ((sec % 3600) / 60));
  return b;
}
// Coarse ages on purpose (minutes), so the text changes rarely and does not flood the HA recorder.
// now_epoch = 0 when the clock is not valid.
inline std::string state_source_text(uint32_t now_ms, uint32_t now_epoch) {
  int zm_live = 0, zm_rest = 0, sp_live = 0, sp_rest = 0;
  for (int z = 1; z <= 6; z++) {
    const ZoneData &zd = g_zone[z];
    if (zd.zone_mode >= 0) (zd.zone_mode_ms ? zm_live : zm_rest)++;
    if (!std::isnan(zd.hsp_f) || !std::isnan(zd.csp_f)) (zd.setpoint_ms ? sp_live : sp_rest)++;
  }
  const bool any_known = g_pr.sys_mode >= 0 || zm_live + zm_rest + sp_live + sp_rest > 0;
  char det[200];
  snprintf(det, sizeof det, "mode %s; zone modes live %d restored %d; setpoints live %d restored %d",
           g_pr.sys_mode < 0 ? "unknown" : (g_pr.sys_mode_live ? "live" : "restored"), zm_live, zm_rest, sp_live, sp_rest);
  if (g_pr.sys_mode < 0 && g_pr.inferred_mode >= 0 && !g_pr.mode_basis.empty())
    snprintf(det, sizeof det, "mode INFERRED (%s); zone modes live %d restored %d; setpoints live %d restored %d",
             g_pr.mode_basis.c_str(), zm_live, zm_rest, sp_live, sp_rest);
  std::string out;
  if (g_pr.live_update_ms != 0) {
    out = "live (last live update " + age_text((now_ms - g_pr.live_update_ms) / 1000u) + " ago); " + det;
    if (zm_rest || sp_rest || (g_pr.sys_mode >= 0 && !g_pr.sys_mode_live)) out += " - some values still restored";
  } else if (any_known) {
    out = "restored";
    if (g_pr.saved_epoch != 0 && now_epoch > g_pr.saved_epoch) out += " (saved " + age_text(now_epoch - g_pr.saved_epoch) + " ago)";
    else out += " (save time unknown)";
    out += "; no live update since boot (up " + age_text(now_ms / 1000u) + "); " + det;
  } else {
    out = "none (nothing saved, no live data yet)";
  }
  return out;
}

// ZoneSettings parser shared by the 0x649 and 0x641 handlers (and the host test): sets ZoneMode per zone and marks it live.
// Returns true if any ZoneMode was found; zone1_str receives zone 1's raw value (legacy sensor), if given.
inline bool parse_zone_settings(const std::string &j, uint32_t now, std::string *zone1_str = nullptr) {
  size_t s, e;
  if (!jsection(j, "ZoneSettings", s, e)) return false;
  junwrap(j, s, e);
  bool any = false;
  std::string v;
  for (int z = 1; z <= 6; z++) {
    char key[2] = {(char) ('0' + z), 0};
    size_t zs, ze;
    if (!jsection(j, key, s, e + 1, zs, ze)) continue;
    if (jstr(j, zs, ze, "ZoneMode", v)) {
      g_zone[z].zone_mode_str = v;
      if (v.size() == 1 && v[0] >= '0' && v[0] <= '9') g_zone[z].zone_mode = v[0] - '0';
      else g_zone[z].zone_mode = -1;  // v8.7: empty / non-numeric = not reported -> follow the system mode
      if (g_zone[z].zone_mode >= 0) {
        g_zone[z].zone_mode_ms = now ? now : 1;
        note_live_update(now);
      }
      if (z == 1 && zone1_str) *zone1_str = v;
      any = true;
    }
  }
  return any;
}

// v8.10: setpoint parser shared by the 0x649 (SpOverride/ZoneStatus Update) and 0x641 (the UX360 wall unit's own
// SpOverride Put) handlers, and by the host test. Sets Hsp/Csp per zone and marks them LIVE. Returns the number of values set.
inline int parse_zone_setpoints(const std::string &j, uint32_t now, std::string *source_zone1 = nullptr) {
  int n = 0;
  for (const char *sec : {"SpOverride", "ZoneStatus"}) {
    size_t s, e;
    if (!jsection(j, sec, s, e)) continue;
    junwrap(j, s, e);
    for (int z = 1; z <= 6; z++) {
      char key[2] = {(char) ('0' + z), 0};
      size_t zs, ze;
      if (!jsection(j, key, s, e + 1, zs, ze)) continue;
      ZoneData &zd = g_zone[z];
      const float h = jnum(j, zs, ze, "Hsp");
      const float c = jnum(j, zs, ze, "Csp");
      if (h > 30 && h < 100) { zd.hsp_f = h; zd.setpoint_ms = now ? now : 1; note_live_update(now); n++; }
      if (c > 30 && c < 100) { zd.csp_f = c; zd.setpoint_ms = now ? now : 1; note_live_update(now); n++; }
      if (z == 1 && source_zone1 != nullptr) jstr(j, zs, ze, "Source", *source_zone1);
    }
  }
  return n;
}

// v8.10: what a zone card should use as its target setpoints.
//  - the zone's own Hsp/Csp (live, or restored from flash) when BOTH are known;
//  - otherwise nothing: NAN/NAN, the target stays unset (never a made-up number).
struct CardSetpoints { float hsp{NAN}; float csp{NAN}; bool known{false}; };
inline CardSetpoints card_setpoints(const ZoneData &zd) {
  CardSetpoints r;
  if (!std::isnan(zd.hsp_f) && !std::isnan(zd.csp_f)) { r.hsp = zd.hsp_f; r.csp = zd.csp_f; r.known = true; }
  return r;
}

// ===========================================================================
// v8.10: OPT-IN experiment "UnitID replay" (substitution unitid_replay, default "false"; NOT enabled).
// Groundwork only: after a boot with no burst by unitid_replay_after_s, replay ONCE the three UnitID messages the North
// UX360 sent at its own boot (North log 12/9 14:33:19.866-20.097 CST, logs/north_modeoff.log), byte-identical frames.
// North's own UnitID only: the sender refuses unless zone_label is "North".
// ===========================================================================
struct RawCanMsg {
  uint8_t n;
  uint8_t f[10][8];
};
// 1: {"UnitID":{"ModelNumber":"THUI2360A200UGA"}}  2: {"UnitID":{"SerialNumber":"SERIAL0002"}}  3: {"UnitID":{"BuildInfo":"12.02.00.261103"}}
inline const RawCanMsg NORTH_UNITID_REPLAY[3] = {
  {9, {{0xC2,0x0A,0x30,0x00,0x2D,0x00,0x00,0x00},{0x01,0x7B,0x22,0x55,0x6E,0x69,0x74,0x49},{0x02,0x44,0x22,0x3A,0x7B,0x22,0x4D,0x6F},
       {0x03,0x64,0x65,0x6C,0x4E,0x75,0x6D,0x62},{0x04,0x65,0x72,0x22,0x3A,0x22,0x54,0x48},{0x05,0x55,0x49,0x32,0x33,0x36,0x30,0x41},
       {0x06,0x32,0x30,0x30,0x55,0x47,0x41,0x22},{0x87,0x7D,0x7D,0x00,0x55,0x47,0x41,0x22},{0xD1,0x00,0x00,0x00,0x00,0x00,0x00,0x00}}},
  {8, {{0xC2,0x0A,0x30,0x00,0x29,0x00,0x00,0x00},{0x01,0x7B,0x22,0x55,0x6E,0x69,0x74,0x49},{0x02,0x44,0x22,0x3A,0x7B,0x22,0x53,0x65},
       {0x03,0x72,0x69,0x61,0x6C,0x4E,0x75,0x6D},{0x04,0x62,0x65,0x72,0x22,0x3A,0x22,0x53},{0x05,0x45,0x52,0x49,0x41,0x4C,0x30,0x30},
       {0x86,0x30,0x32,0x22,0x7D,0x7D,0x00,0x36},{0xC5,0x00,0x00,0x00,0x00,0x00,0x00,0x00}}},
  {9, {{0xC2,0x0A,0x30,0x00,0x2B,0x00,0x00,0x00},{0x01,0x7B,0x22,0x55,0x6E,0x69,0x74,0x49},{0x02,0x44,0x22,0x3A,0x7B,0x22,0x42,0x75},
       {0x03,0x69,0x6C,0x64,0x49,0x6E,0x66,0x6F},{0x04,0x22,0x3A,0x22,0x31,0x32,0x2E,0x30},{0x05,0x32,0x2E,0x30,0x30,0x2E,0x32,0x36},
       {0x06,0x31,0x31,0x30,0x33,0x22,0x7D,0x7D},{0x87,0x00,0x31,0x30,0x33,0x22,0x7D,0x7D},{0xD9,0x00,0x00,0x00,0x00,0x00,0x00,0x00}}},
};

struct UnitIdReplayState {
  bool enabled{false};       // unitid_replay "true"
  bool board_ok{false};      // this is the North board
  bool finished{false};      // decided: replayed, or burst/state arrived first, or gave up (never sends again this boot)
  bool pending{false};       // due, waiting for the quiet-bus gate
  bool sent{false};          // the replay frames were actually transmitted
  uint32_t pending_since_ms{0};
  uint32_t sent_ms{0};
  bool judged{false};        // burst-after-replay verdict logged
  std::string status{"off"};
};
inline UnitIdReplayState g_ur;
inline bool g_unitid_seen = false;  // v8.10: a UnitID message was RECEIVED on 0x641 (the thermostat announced itself)
inline uint32_t g_unitid_ms = 0;    // v8.16a: millis() of the last UnitID received

// v8.11: re-arm of the SYSOP GetProfile retry budget (read-only; the 20 s retry interval does the actual sending).
// North reboot test (logs/north_ux360_reboot.log, 16:02-16:06 CST): the SC360 answered our SYSOP only in a fresh UX360 session
// (after its UnitID + burst); the budget (4 x 20 s) was already used up long before. So: a received UnitID (the thermostat
// started a new session) gives a fresh budget, and the first ZoneSettings burst after that gives ONE extra try if the budget is
// used up and the system mode is still not live. Never sends anything itself; nothing here depends on or changes can_tx_enabled.
struct GetProfileRearm {
  bool burst_used{false};
};
inline GetProfileRearm g_gp_rearm;
inline int getprofile_rearm(int tries, int max_tries, bool sys_mode_live, bool unitid_event, bool burst_event, GetProfileRearm &st) {
  if (sys_mode_live) return tries;
  if (unitid_event) {
    st.burst_used = false;
    return 0;
  }
  if (burst_event && !st.burst_used && tries >= max_tries && max_tries > 0) {
    st.burst_used = true;
    return max_tries - 1;
  }
  return tries;
}

// v8.11: does the card's target pair equal a preset's pair? Unset (NAN) never matches (v8.10 showed Preset HOME on a card with
// no targets because NAN == NAN counted as equal).
// v8.12: write templates copied from the UX360 wall unit (0x641). DRAFT ONLY: every send still passes the TX gate, which
// blocks all writes while can_tx_enabled is "false".
//   zone mode : {"ZoneSettings":{"Put":{"<zone>":{"ZoneMode":"<code>"}}}}   code "0" = off, "2" = heat, "3" = cool
//   setpoints : {"SpOverride":{"Put":{"<zone>":{"Csp":"..","Hsp":"..","HoldType":"1","Source":"1"}}}}   (Csp BEFORE Hsp)
// zone_mode_write_code: the ZoneMode code for a wanted card mode. -1 = not verified -> nothing is sent.
//   OFF -> "0", HEAT -> "2", COOL -> "3" (all captured). HEAT_COOL (Auto): code never captured -> -1.
inline int zone_mode_write_code(int wanted_card_mode) {
  if (wanted_card_mode == ZMODE_OFF) return 0;
  if (wanted_card_mode == ZMODE_HEAT) return 2;
  if (wanted_card_mode == ZMODE_COOL) return 3;
  return -1;
}
inline std::string zone_mode_put_json(int zone, int wanted_card_mode) {
  const int code = zone_mode_write_code(wanted_card_mode);
  if (code < 0 || zone < 1 || zone > 6) return std::string();
  char buf[80];
  snprintf(buf, sizeof(buf), "{\"ZoneSettings\":{\"Put\":{\"%d\":{\"ZoneMode\":\"%d\"}}}}", zone, code);
  return std::string(buf);
}
inline std::string sp_override_put_json(int zone, float csp_f, float hsp_f) {
  if (zone < 1 || zone > 6 || std::isnan(csp_f) || std::isnan(hsp_f)) return std::string();
  char buf[128];
  snprintf(buf, sizeof(buf), "{\"SpOverride\":{\"Put\":{\"%d\":{\"Csp\":\"%.0f\",\"Hsp\":\"%.0f\",\"HoldType\":\"1\",\"Source\":\"1\"}}}}",
           zone, csp_f, hsp_f);
  return std::string(buf);
}

// v8.14: per-zone call from ZoneStatus.N.HcStatus (North logs, system heating "HP Stage 1"):
//   "3" = this zone is calling (heating; its damper opens: ZoneStatus.N.E rises to 100 %)
//   "C" = satisfied while the system still runs for another zone (damper closing; 12/9 16:53:53 North "1" -> "C" while
//         Bedrooms stayed "3"), "1" = idle (system idle), "4" = end of cycle (both zones, SystemOpStatus.A "E"),
//   "0" = zone off, "9" = wall unit starting up.
// Returns 1 = calling, 0 = not calling, -1 = unknown/unseen code (then the setpoint rule is used). The HcStatus for a
// COOLING call has not been captured; if it is a new code it falls back to the setpoint rule.
inline int zone_call_from_hcstatus(const std::string &hc) {
  if (hc == "3" || hc == "6") return 1;  // v8.18: "6" = calling with auxiliary heat.
  if (hc == "0" || hc == "1" || hc == "4" || hc == "9" || hc == "C") return 0;
  return -1;
}

// v8.15a: readable per-zone status from ZoneStatus.N.HcStatus (codes seen in the North logs):
//   "3" calling          - the SC360 heats/cools this zone (its damper opens to 100 %, zone 2 "89" damper demand in G)
//   "C" relieving air?   - the zone is satisfied while the system keeps running for another zone and its damper (E) is partly open
//                          (25-29 %); the UX360 shows "Relieving air" for North in that situation (the owner, 12/9 18:2x). PROBABLE, not proven:
//                          no log caught HcStatus and the UX360 text at the same moment.
//   "1" idle, "4" end of cycle, "0" zone off, "9" wall unit starting up.
enum { ZSTAT_UNKNOWN = 0, ZSTAT_IDLE, ZSTAT_CALLING, ZSTAT_RELIEF, ZSTAT_CYCLE_END, ZSTAT_ZONE_OFF, ZSTAT_STARTUP };
inline int zone_status_from_hcstatus(const std::string &hc) {
  if (hc == "3" || hc == "6") return ZSTAT_CALLING;
  if (hc == "C") return ZSTAT_RELIEF;
  if (hc == "1") return ZSTAT_IDLE;
  if (hc == "4") return ZSTAT_CYCLE_END;
  if (hc == "0") return ZSTAT_ZONE_OFF;
  if (hc == "9") return ZSTAT_STARTUP;
  return ZSTAT_UNKNOWN;
}
// Plain-language text for the "Zone N Status" sensor. Unknown / unseen codes give "unknown (code X)" or "unknown".
inline std::string zone_status_text(const std::string &hc) {
  if (hc == "6") return "auxiliary heat";  // v8.18: heat pump and electric heat together.
  if (hc == "A") return "waiting to start";  // v8.17e: pre-start wait, usually the 5 min compressor minimum off time.
  switch (zone_status_from_hcstatus(hc)) {
    case ZSTAT_CALLING: return "calling";
    case ZSTAT_RELIEF: return "relieving air";
    case ZSTAT_IDLE: return "idle";
    case ZSTAT_CYCLE_END: return "end of cycle";
    case ZSTAT_ZONE_OFF: return "zone off";
    case ZSTAT_STARTUP: return "starting up";
    default: return hc.empty() ? "unknown" : "unknown (code " + hc + ")";
  }
}

inline bool preset_matches(float preset_hsp, float preset_csp, float target_low, float target_high) {
  if (std::isnan(preset_hsp) || std::isnan(preset_csp) || std::isnan(target_low) || std::isnan(target_high)) return false;
  return std::fabs(preset_hsp - target_low) < 0.05f && std::fabs(preset_csp - target_high) < 0.05f;
}

// 1 s tick. Returns true exactly when the replay becomes due (the caller then waits for a quiet bus and sends).
// burst_seen = the SC360 sent at least one 0x649 message, or the thermostat announced itself (UnitID on 0x641).
inline bool unitid_replay_tick(UnitIdReplayState &st, uint32_t now, bool burst_seen, uint32_t after_ms) {
  if (!st.enabled || !st.board_ok || st.finished) return false;
  if (burst_seen) {
    st.finished = true;
    st.status = "not needed: burst/UnitID already seen";
    return false;
  }
  if (now < after_ms) return false;
  st.finished = true;   // one decision per boot: it will be sent once the bus is quiet (or dropped after the wait limit)
  st.pending = true;
  st.pending_since_ms = now;
  st.status = "due: waiting for quiet bus";
  return true;
}
// Called while pending. 1 = send now (bus quiet), 0 = keep waiting, -1 = give up (bus never quiet within give_up_ms).
inline int unitid_replay_quiet(UnitIdReplayState &st, uint32_t now, uint32_t last_bus_ms, uint32_t quiet_ms, uint32_t give_up_ms) {
  if (!st.pending) return 0;
  if ((now - last_bus_ms) >= quiet_ms) return 1;
  if ((now - st.pending_since_ms) >= give_up_ms) return -1;
  return 0;
}


// ===========================================================================
// v8.16: OPT-IN "Request Full Status (experimental)" probe (substitution status_probe_enabled, default "false", AND
// can_tx_enabled "true"). One candidate per HA button press, chosen with the "Status Probe Candidate" select; at most one
// send every 30 s; the automatic boot refresh below reuses the same path.
// Evidence (logs/north_v8_12_cool.log 16:49:29-16:49:44 CST, North UX360 12.02): the UX360 sent
//   {"RemoveProfile":"ZONESTATE"},{"RemoveProfile":"SYSOP"} ... {"GetProfile":"ZONESTATE"},{"GetProfile":"SYSOP"}
// and the SC360 answered within 0.9 s with the FULL ZoneSettings (all zone modes), the FULL ZoneStatus (Csp/Hsp/HcStatus/H
// for every zone) and the full SystemOpStatus. A GetProfile for a profile that is still subscribed gets no reply (every
// boot fallback ZONESTATE/SYSOP/INDOORSTATE: "no reply"), so GetProfile behaves like "subscribe" and RemoveProfile like
// "unsubscribe". The UX360 and this board share CAN ID 0x641, so the SC360 cannot tell them apart: a RemoveProfile from us
// also stops the updates to the UX360 until the GetProfile that follows. In that log ZoneStatus updates stopped between the
// Remove (16:49:29) and the Get (16:49:43). We send the Get right after the Remove (~0.2 s, after the SC360's Ack), and
// re-send the GetProfile if the expected answer has not arrived after the watch window (GetProfile of a subscribed profile
// is harmless - we have sent it many times).
// ===========================================================================
enum {
  PROBE_ZONESTATE_REFRESH = 0,  // RemoveProfile ZONESTATE + GetProfile ZONESTATE (UX360 sequence; best evidence)
  PROBE_ZONE_SYSOP_REFRESH,     // RemoveProfile ZONESTATE, SYSOP + GetProfile ZONESTATE, SYSOP (the exact UX360 pair)
  PROBE_SYSOP_REFRESH,          // RemoveProfile SYSOP + GetProfile SYSOP (system mode / stage only)
  PROBE_GETPROFILE_ZONESTATE,   // GetProfile ZONESTATE only (harmless; expected: no reply while subscribed - control test)
  PROBE_NOOP_PUT_ZONE1,         // SpOverride Put zone 1 with its CURRENT LIVE setpoints (a write; echo of unchanged values?)
  PROBE_COUNT
};
inline const char *probe_option_name(int i) {
  switch (i) {
    case PROBE_ZONESTATE_REFRESH: return "1 ZONESTATE refresh (Remove+Get)";
    case PROBE_ZONE_SYSOP_REFRESH: return "2 ZONESTATE+SYSOP refresh (Remove+Get)";
    case PROBE_SYSOP_REFRESH: return "3 SYSOP refresh (Remove+Get)";
    case PROBE_GETPROFILE_ZONESTATE: return "4 GetProfile ZONESTATE only";
    case PROBE_NOOP_PUT_ZONE1: return "5 No-op setpoint Put zone 1";
    default: return "";
  }
}
inline int probe_index(const std::string &opt) {
  for (int i = 0; i < PROBE_COUNT; i++)
    if (opt == probe_option_name(i)) return i;
  return -1;
}
inline std::string remove_profile_json(const std::string &name) { return std::string("{\"RemoveProfile\":\"") + name + "\"}"; }
// The profiles a candidate (re)subscribes; empty for the no-op Put.
inline std::vector<std::string> probe_profiles(int cand) {
  switch (cand) {
    case PROBE_ZONESTATE_REFRESH: case PROBE_GETPROFILE_ZONESTATE: return {"ZONESTATE"};
    case PROBE_ZONE_SYSOP_REFRESH: return {"ZONESTATE", "SYSOP"};
    case PROBE_SYSOP_REFRESH: return {"SYSOP"};
    default: return {};
  }
}
// The messages to send, in order. Refresh candidates: all Removes first, then the Gets (UX360 order). The no-op Put needs the
// zone's LIVE setpoints (seen on the bus this boot); restored values could be stale, so a Put of them would be a real change
// -> nothing is sent (empty list, why set).
inline std::vector<std::string> probe_messages(int cand, const ZoneData &z1, std::string *why = nullptr) {
  std::vector<std::string> out;
  if (cand == PROBE_NOOP_PUT_ZONE1) {
    if (z1.setpoint_ms == 0 || std::isnan(z1.hsp_f) || std::isnan(z1.csp_f)) {
      if (why) *why = "zone 1 setpoints not seen live this boot";
      return out;
    }
    out.push_back(sp_override_put_json(1, z1.csp_f, z1.hsp_f));
    return out;
  }
  const auto prof = probe_profiles(cand);
  if (prof.empty()) { if (why) *why = "unknown candidate"; return out; }
  if (cand != PROBE_GETPROFILE_ZONESTATE)
    for (const auto &p : prof) out.push_back(remove_profile_json(p));
  for (const auto &p : prof) out.push_back(profile_request_json(p));
  return out;
}

// What the SC360 answered after a probe (0x649 messages seen in the watch window).
struct ProbeState {
  int cand{-1};
  bool active{false};          // watch window open
  uint32_t sent_ms{0};         // when the probe was sent (0 = never this boot)
  uint32_t msgs{0};            // 0x649 messages in the window
  bool full_zone_status{false};   // ZoneStatus with Csp+Hsp for zones 1 AND 2
  bool full_zone_settings{false}; // ZoneSettings with ZoneMode for zones 1 AND 2
  bool sysop_mode{false};         // SystemOpStatus carrying B (system mode)
  bool sp_echo{false};            // SpOverride Update or ZoneStatus Hsp/Csp for zone 1
  bool get_resent{false};
  std::string kinds;           // "ZoneStatus(596) ZoneSettings(203) ..."
  std::string result;
};
inline ProbeState g_probe;
// Press handling: 0 = send, else refused with a reason. min_gap_ms = rate limit (30 s).
inline int probe_press_check(const ProbeState &st, uint32_t now, bool probe_enabled, bool tx_enabled, int cand,
                             uint32_t min_gap_ms, std::string &why) {
  if (!probe_enabled) { why = "disabled (status_probe_enabled is false)"; return 1; }
  if (!tx_enabled) { why = "disabled (can_tx_enabled is false)"; return 2; }
  if (cand < 0 || cand >= PROBE_COUNT) { why = "no candidate selected"; return 3; }
  if (st.active) { why = "previous probe still being watched"; return 4; }
  if (st.sent_ms != 0 && (now - st.sent_ms) < min_gap_ms) {
    why = "rate limit: wait " + std::to_string((min_gap_ms - (now - st.sent_ms) + 999) / 1000) + " s";
    return 5;
  }
  return 0;
}
inline void probe_start(ProbeState &st, int cand, uint32_t now) {
  st = ProbeState{};
  st.cand = cand;
  st.active = true;
  st.sent_ms = now ? now : 1;
}
// Has zone z its own {...} with the given key inside the section sec?
inline bool section_zone_has(const std::string &j, const char *sec, int z, const char *key) {
  size_t s, e;
  if (!jsection(j, sec, s, e)) return false;
  junwrap(j, s, e);
  char k[2] = {(char) ('0' + z), 0};
  size_t zs, ze;
  if (!jsection(j, k, s, e + 1, zs, ze)) return false;
  std::string v;
  return jstr(j, zs, ze, key, v);
}
inline std::string json_top_key(const std::string &j) {
  const size_t a = j.find('"');
  if (a == std::string::npos) return "?";
  const size_t b = j.find('"', a + 1);
  if (b == std::string::npos || b - a > 40) return "?";
  return j.substr(a + 1, b - a - 1);
}
// Feed every reassembled 0x649 message while the window is open.
inline void probe_note_649(ProbeState &st, const std::string &j) {
  if (!st.active) return;
  st.msgs++;
  if (st.kinds.size() < 200) st.kinds += (st.kinds.empty() ? "" : " ") + json_top_key(j) + "(" + std::to_string(j.size()) + ")";
  if (section_zone_has(j, "ZoneStatus", 1, "Csp") && section_zone_has(j, "ZoneStatus", 2, "Csp")) st.full_zone_status = true;
  if (section_zone_has(j, "ZoneSettings", 1, "ZoneMode") && section_zone_has(j, "ZoneSettings", 2, "ZoneMode"))
    st.full_zone_settings = true;
  if (j.find("\"SystemOpStatus\"") != std::string::npos) {
    size_t s, e;
    std::string v;
    if (jsection(j, "SystemOpStatus", s, e)) { junwrap(j, s, e); if (jstr(j, s, e, "B", v)) st.sysop_mode = true; }
  }
  if (section_zone_has(j, "SpOverride", 1, "Hsp") || section_zone_has(j, "SpOverride", 1, "Csp") ||
      section_zone_has(j, "ZoneStatus", 1, "Hsp"))
    st.sp_echo = true;
}
// Did the candidate get what it asks for?
inline bool probe_expected_seen(const ProbeState &st) {
  switch (st.cand) {
    case PROBE_ZONESTATE_REFRESH: case PROBE_GETPROFILE_ZONESTATE: return st.full_zone_status;
    case PROBE_ZONE_SYSOP_REFRESH: return st.full_zone_status && st.sysop_mode;
    case PROBE_SYSOP_REFRESH: return st.sysop_mode;
    case PROBE_NOOP_PUT_ZONE1: return st.sp_echo;
    default: return false;
  }
}
// 1 s tick while active. Returns: 0 = keep watching, 1 = re-send the GetProfile(s) now (refresh candidate, expected answer
// missing after window_ms - restores the subscription the UX360 needs), 2 = done (st.result set).
inline int probe_tick(ProbeState &st, uint32_t now, uint32_t window_ms) {
  if (!st.active) return 0;
  const uint32_t age = now - st.sent_ms;
  const bool refresh = st.cand == PROBE_ZONESTATE_REFRESH || st.cand == PROBE_ZONE_SYSOP_REFRESH || st.cand == PROBE_SYSOP_REFRESH;
  if (probe_expected_seen(st) && age >= 3000u) {
    // short settle so the follow-on messages (SystemOpStatus after ZoneStatus) are listed too
  } else if (age < window_ms) {
    return 0;
  } else if (refresh && !st.get_resent && !probe_expected_seen(st)) {
    st.get_resent = true;
    return 1;
  } else if (refresh && st.get_resent && age < 2 * window_ms && !probe_expected_seen(st)) {
    return 0;
  }
  st.active = false;
  std::string r = std::string(probe_option_name(st.cand)) + ": " + (probe_expected_seen(st) ? "ANSWERED" : "no expected answer");
  r += "; " + std::to_string(st.msgs) + " msg(s)";
  if (!st.kinds.empty()) r += ": " + st.kinds;
  if (st.get_resent) r += "; GetProfile re-sent";
  st.result = r.size() > 250 ? r.substr(0, 250) : r;
  return 2;
}

// v8.16a / v8.17g: automatic status probe ONCE per boot (substitution status_probe_on_boot, default "true"; still needs
// status_probe_enabled AND can_tx_enabled "true"). Timing anchor = our boot SYSOP request. After after_ms (default 30 s) AND
// after the fallback GetProfile sequence has finished, if no LIVE zone mode / setpoint for this board's zones (n_zones) OR no
// live SystemOpStatus.B has arrived, send candidate 2 (RemoveProfile+GetProfile ZONESTATE and SYSOP) once. The probe itself
// re-sends GetProfile once if the expected answer is missing; there is no second automatic RemoveProfile.
// A UX360 re-announce fills the zone state within ~2 s of its UnitID, so a re-announce seen shortly before defers it
// (burst_guard_ms, 10 s).
inline bool zone_state_live(int n_zones) {
  for (int z = 1; z <= n_zones && z <= 6; z++)
    if (g_zone[z].zone_mode_ms != 0 || g_zone[z].setpoint_ms != 0) return true;
  return false;
}
struct ProbeBootState { bool done{false}; bool sent{false}; std::string status{"off"}; };
inline ProbeBootState g_probe_boot;
inline bool probe_boot_state_live(int n_zones) { return zone_state_live(n_zones) && g_pr.sys_mode_live; }

// The automatic refresh runs after the fallback GetProfile sequence: disabled, exhausted, or stopped because the state
// arrived. After the last fallback request, also wait gap_ms and for its verdict, so a late answer is not overlapped.
inline bool probe_boot_fallback_done(const FallbackState &fb, uint32_t now, bool fallback_enabled, bool missing,
                                     int max_requests, int n_profiles, uint32_t gap_ms) {
  if (!fallback_enabled) return true;
  if (fb.sent < max_requests && fb.sent < n_profiles && missing) return false;
  if (fb.sent > 0 && (!fb.judged || now - fb.last_send_ms < gap_ms)) return false;
  return true;
}

// Returns true exactly once when the automatic probe is due (caller sends candidate 2 through the normal probe path).
// all_live = live zone state AND live SystemOpStatus.B.
inline bool probe_boot_tick(ProbeBootState &st, uint32_t now, bool enabled, bool boot_sent, uint32_t boot_sent_ms,
                            bool bus_ok, bool all_live, bool probe_active, uint32_t last_unitid_ms, bool unitid_seen,
                            uint32_t after_ms, uint32_t burst_guard_ms, bool fallback_done = true) {
  if (st.done) return false;
  if (!enabled) { st.done = true; st.status = "off"; return false; }
  if (all_live) { st.done = true; st.status = "not needed: zone state and SystemOpStatus live"; return false; }
  if (!boot_sent || now - boot_sent_ms < after_ms) return false;
  if (!fallback_done) return false;
  if (unitid_seen && (now - last_unitid_ms) < burst_guard_ms) return false;  // UX360 just announced itself: its dump may follow
  if (probe_active) return false;
  st.done = true;
  if (!bus_ok) { st.status = "skipped: no CAN traffic"; return false; }
  st.sent = true;
  st.status = "sent automatically";
  return true;
}

// v8.16 OPT-IN (zone_temp_placeholder, default "false"): what the card shows as current temperature when the zone's
// temperature is unknown. Default: NAN (HA then shows the mode text). With the option: the active setpoint (heat -> Hsp,
// cool -> Csp, else the midpoint), so the thermostat card draws a number. NOT a measurement - see README.
inline float placeholder_temperature(int card_mode, float hsp, float csp) {
  if (card_mode == ZMODE_HEAT && !std::isnan(hsp)) return hsp;
  if (card_mode == ZMODE_COOL && !std::isnan(csp)) return csp;
  if (!std::isnan(hsp) && !std::isnan(csp)) return roundf((hsp + csp) / 2.0f);
  return NAN;
}

// v8.16c: SystemOpStatus field codes. B = system MODE (A heat, B cool, C off); A = system ACTIVITY (not the mode):
//   A running (heating call), D idle / standby, E short end-of-cycle phase (~2 s) after the last zone stopped calling,
//   C system off, I startup after a UX360 reboot.
inline int sysop_mode_from_code(const std::string &b) {
  if (b == "A") return ZMODE_HEAT;
  if (b == "B") return ZMODE_COOL;
  if (b == "C") return ZMODE_OFF;
  return ZMODE_UNKNOWN;   // empty or any other code: not a mode -> the caller keeps the last known mode / zone modes
}
inline std::string sysop_mode_text(const std::string &b) {
  switch (sysop_mode_from_code(b)) {
    case ZMODE_HEAT: return "heat";
    case ZMODE_COOL: return "cool";
    case ZMODE_OFF:  return "off";
    default: return "unknown (code " + b + ")";
  }
}
inline std::string sysop_activity_text(const std::string &a) {
  if (a == "A") return "running";
  if (a == "D") return "idle";
  if (a == "E") return "ending cycle";
  if (a == "C") return "system off";
  if (a == "I") return "starting up";
  return a.empty() ? "unknown" : "unknown (code " + a + ")";
}


// ===========================================================================================================
// v8.17: SC360 alarms ("ActiveAlarms" on 0x649) and data freshness.
// Real messages (logs v7 ... north_v8_16_probe_c2, 11 events, both boards):
//   {"ActiveAlarms":{"Update":{"1796842056.000":{"AlarmId":"SOP 004.00","Origin":"SERIAL0001","Reported":"1796842056","Level":"2","B":"1"},
//                              "1796842056.001":{"AlarmId":"SOP 004.02","Origin":"SERIAL0001","Reported":"1796842056","Level":"2","B":"1"}}}}
//   {"ActiveAlarms":{"Deleted":["1796842056.000","1796842056.001"]}}          <- the alarms are cleared 2-76 s later
//   {"ActiveAlarms":{"Update":{}}}                                           <- no active alarms (once, after a UX360 reboot)
// Key = Reported epoch + "." + index. Reported = unix epoch (UX360/SC360 clock, matches wall time). Origin = unit serial.
// B was "1" in all 11 Update messages (never seen otherwise); a clear is the separate "Deleted" list, not B.
// ===========================================================================================================
struct AlarmEntry {
  std::string key;        // "1796842056.000"
  std::string id;         // "SOP 004.00"
  std::string origin;     // "SERIAL0001"
  uint32_t reported{0};   // unix epoch seconds, 0 = missing
  int level{-1};          // -1 = missing / not numeric
  std::string b;          // "1" in every message seen
};
struct AlarmMsg {
  bool update{false};
  bool deleted{false};
  bool empty_update{false};   // {"ActiveAlarms":{"Update":{}}} = no active alarms (seen once, after a UX360 reboot: logs/north_ux360_reboot.log 16:05:25)
  std::vector<AlarmEntry> entries;
  std::vector<std::string> deleted_keys;
};

// Parse an {"ActiveAlarms":{...}} message. Returns true when it holds at least one alarm (Update), a Deleted list, or an empty Update.
// A truncated/unbalanced message returns false (jsection does not guess).
inline bool parse_active_alarms(const std::string &j, AlarmMsg &out) {
  out = AlarmMsg();
  size_t s, e;
  if (!jsection(j, "ActiveAlarms", s, e))
    return false;
  const size_t d = j.find("\"Deleted\":[", s);
  if (d != JNPOS && d < e) {
    const size_t close = j.find(']', d);
    if (close != JNPOS && close <= e) {
      out.deleted = true;
      size_t p = d + 11;
      while (p < close) {
        const size_t q1 = j.find('"', p);
        if (q1 == JNPOS || q1 >= close)
          break;
        const size_t q2 = j.find('"', q1 + 1);
        if (q2 == JNPOS || q2 > close)
          break;
        out.deleted_keys.push_back(j.substr(q1 + 1, q2 - q1 - 1));
        p = q2 + 1;
      }
    }
  }
  size_t p = s;
  while (true) {
    const size_t k = j.find("\"AlarmId\":\"", p);
    if (k == JNPOS || k > e)
      break;
    const size_t ob = j.rfind('{', k);
    const size_t cb = j.find('}', k);
    if (ob == JNPOS || ob < s || cb == JNPOS || cb > e)
      break;
    AlarmEntry a;
    if (ob >= 3 && j[ob - 1] == ':' && j[ob - 2] == '"') {
      const size_t q1 = j.rfind('"', ob - 3);
      if (q1 != JNPOS)
        a.key = j.substr(q1 + 1, ob - 2 - q1 - 1);
    }
    jstr(j, ob, cb, "AlarmId", a.id);
    jstr(j, ob, cb, "Origin", a.origin);
    jstr(j, ob, cb, "B", a.b);
    std::string v;
    if (jstr(j, ob, cb, "Reported", v) && !v.empty()) {
      char *end = nullptr;
      const unsigned long r = strtoul(v.c_str(), &end, 10);
      if (end != v.c_str() && *end == '\0')
        a.reported = (uint32_t) r;
    }
    if (jstr(j, ob, cb, "Level", v) && !v.empty()) {
      char *end = nullptr;
      const long l = strtol(v.c_str(), &end, 10);
      if (end != v.c_str() && *end == '\0')
        a.level = (int) l;
    }
    if (!a.id.empty()) {
      out.entries.push_back(a);
      out.update = true;
    }
    p = cb + 1;
  }
  if (!out.update && !out.deleted) {
    const size_t u = j.find("\"Update\":{}", s);
    if (u != JNPOS && u < e)
      out.empty_update = true;
  }
  return out.update || out.deleted || out.empty_update;
}

// "SOP 004.02 L2" (level omitted when unknown).
inline std::string alarm_text(const AlarmEntry &a) {
  std::string t = a.id;
  if (a.level >= 0)
    t += " L" + std::to_string(a.level);
  return t;
}

// ISO 8601 UTC ("2026-12-09T17:47:36+00:00") for a unix epoch; empty for 0. Used by the timestamp text sensor.
inline std::string iso_utc_from_epoch(uint32_t epoch) {
  if (epoch == 0)
    return "";
  time_t t = (time_t) epoch;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  char buf[80];  // v8.17a: sized for the compiler's worst case (silences -Wformat-truncation)
  snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d+00:00", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
           tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
  return buf;
}

// Alarm bookkeeping (since boot). "open" = received and not yet listed in a Deleted message.
struct AlarmTracker {
  uint32_t count{0};          // alarm entries received since boot (one UX360 event = 2 entries: SOP 004.00 + 004.02)
  uint32_t messages{0};       // Update messages received
  uint32_t cleared_msgs{0};   // Deleted messages received
  bool any{false};
  uint32_t last_rx_ms{0};     // millis() of the last Update
  std::string last_text;      // "SOP 004.02 L2"
  std::string last_id, last_origin, last_key;
  int last_level{-1};
  uint32_t last_reported{0};
  std::vector<std::string> open_keys;

  // returns true when anything the entities show changed
  bool on_message(const AlarmMsg &m, uint32_t now_ms) {
    bool changed = false;
    if (m.empty_update) {   // "no active alarms": nothing can still be open
      if (!open_keys.empty())
        changed = true;
      open_keys.clear();
    }
    for (const auto &a : m.entries) {
      count++;
      any = true;
      last_rx_ms = now_ms;
      last_text = alarm_text(a);
      last_id = a.id;
      last_origin = a.origin;
      last_level = a.level;
      last_reported = a.reported;
      last_key = a.key;
      bool known = false;
      for (const auto &k : open_keys)
        if (k == a.key)
          known = true;
      if (!known)
        open_keys.push_back(a.key);
      changed = true;
    }
    if (!m.entries.empty())
      messages++;
    if (m.deleted) {
      cleared_msgs++;
      for (const auto &dk : m.deleted_keys)
        for (size_t i = 0; i < open_keys.size(); i++)
          if (open_keys[i] == dk) {
            open_keys.erase(open_keys.begin() + i);
            break;
          }
      changed = true;
    }
    return changed;
  }
  // by_window = false (default): on while an alarm is open (received, not Deleted), but never longer than window_ms
  //   after the last Update (guards against a missed Deleted message).
  // by_window = true: on for window_ms after any Update, whether it was Deleted or not.
  bool active(uint32_t now_ms, uint32_t window_ms, bool by_window) const {
    if (!any)
      return false;
    const bool within = (uint32_t) (now_ms - last_rx_ms) <= window_ms;
    if (by_window)
      return within;
    return !open_keys.empty() && within;
  }
};
inline AlarmTracker g_alarm;

// Data freshness. The SC360/UX360 JSON traffic is EVENT driven (HA statistics 12/9-12/10: idle stretches of 2-2.5 h with
// zero complete messages on a healthy bus), so "no message for N minutes" needs a large N; the reliable failure signal is
// "no complete message at all since boot" (the stuck South session of 12/9 evening).
inline bool g_json_have = false;       // at least one complete 0x641/0x649 JSON message since boot
inline uint32_t g_json_last_ms = 0;    // millis() of the last complete message
inline void note_json_complete(uint32_t now_ms) {
  g_json_have = true;
  g_json_last_ms = now_ms;
}
// stale = bus not OK (after the boot grace), or never a message since boot (after the grace), or the last message older
// than stale_after_ms. Within the boot grace (uptime < grace_ms) and without a message it is NOT stale yet.
inline bool data_stale(uint32_t now_ms, bool bus_ok, bool have_msg, uint32_t last_msg_ms, uint32_t stale_after_ms,
                       uint32_t grace_ms) {
  if (!have_msg)
    return now_ms >= grace_ms;
  if (!bus_ok)
    return true;
  return (uint32_t) (now_ms - last_msg_ms) > stale_after_ms;
}
// minutes since the last complete message, NAN when none since boot
inline float data_age_min(uint32_t now_ms, bool have_msg, uint32_t last_msg_ms) {
  if (!have_msg)
    return NAN;
  return (uint32_t) (now_ms - last_msg_ms) / 60000.0f;
}


// ---- v8.19: last-known Indoor Blower Speed / Compressor Demand / Compressor Frequency -------------------------------
// After a board reboot these three sensors stayed unknown until the SC360 next sent IndoorStatus / OdStatus, which only
// happens when the system starts, changes or stops. The last decoded values are kept in flash and published once CAN
// traffic is confirmed after boot, until a live value arrives. Live values always win. The NAN published on bus loss is
// never saved. Never used for control logic beyond what the sensor state already feeds.
enum { EQ_BLOWER = 0, EQ_COMP_DEMAND = 1, EQ_COMP_FREQ = 2, EQ_COUNT = 3 };
struct SavedEquip {
  uint32_t magic{0};
  int16_t v[EQ_COUNT]{-1, -1, -1};   // blower %, compressor demand %, compressor Hz; -1 = unknown, 0 is a real value
};
static const uint32_t SAVED_EQUIP_MAGIC = 0x54523B01u;
inline bool equip_value_ok(int i, int v) {
  if (v < 0) return false;
  if (i == EQ_COMP_FREQ) return v < 200;
  return v <= 100;
}
inline bool saved_equip_valid(const SavedEquip &s) {
  if (s.magic != SAVED_EQUIP_MAGIC) return false;
  for (int i = 0; i < EQ_COUNT; i++)
    if (s.v[i] != -1 && !equip_value_ok(i, s.v[i])) return false;
  return true;
}
inline bool equip_has_data(const SavedEquip &s) {
  for (int i = 0; i < EQ_COUNT; i++) if (s.v[i] >= 0) return true;
  return false;
}
inline bool equip_differs(const SavedEquip &a, const SavedEquip &b) {
  for (int i = 0; i < EQ_COUNT; i++) if (a.v[i] != b.v[i]) return true;
  return false;
}
struct EquipState {
  SavedEquip stored;             // what is in flash (valid only if stored_valid)
  bool stored_valid{false};
  int16_t live[EQ_COUNT]{-1, -1, -1};   // last value decoded from the bus THIS boot (-1 = none yet)
  bool restore_done{false};      // restored values were published (once per boot) or a live value made it unnecessary
};
inline EquipState g_equip;
inline void equip_note_live(int i, float v) {
  if (i < 0 || i >= EQ_COUNT || std::isnan(v)) return;
  const long r = lroundf(v);
  if (r < 0 || r > 32767 || !equip_value_ok(i, (int) r)) return;
  g_equip.live[i] = (int16_t) r;
}
// Snapshot to save: live values of this boot, fields without a live value keep the stored one.
inline SavedEquip build_equip(const EquipState &e) {
  SavedEquip s;
  if (e.stored_valid) s = e.stored;
  s.magic = SAVED_EQUIP_MAGIC;
  for (int i = 0; i < EQ_COUNT; i++)
    if (e.live[i] >= 0) s.v[i] = e.live[i];
  return s;
}
// Value to publish from flash for field i, or -1 if none.
inline int equip_restored_value(const EquipState &e, int i) {
  if (!e.stored_valid || i < 0 || i >= EQ_COUNT) return -1;
  return e.stored.v[i];
}
// Flash-wear gate (same idea as SaveGate):
//  - nothing is written while the snapshot equals what is stored, and never an all-unknown record;
//  - a change must be stable for settle_ms (coalesces bursts of updates);
//  - a normal change is written at most every min_interval_ms;
//  - a change TO 0 (end of a run) is written promptly: after settle_zero_ms and at least zero_min_interval_ms after the
//    previous write. The first write after boot is not delayed by either minimum.
struct EquipGate {
  bool dirty{false};
  SavedEquip pending;
  uint32_t last_change_ms{0};
  uint32_t last_save_ms{0};
  bool ever_saved{false};
  bool tick(const SavedEquip &snap, const SavedEquip &stored, bool stored_valid, uint32_t now, uint32_t settle_ms,
            uint32_t min_interval_ms, uint32_t settle_zero_ms, uint32_t zero_min_interval_ms) {
    if (!equip_has_data(snap)) { dirty = false; return false; }
    if (stored_valid && !equip_differs(snap, stored)) { dirty = false; return false; }
    if (!dirty || equip_differs(snap, pending)) {
      dirty = true;
      pending = snap;
      last_change_ms = now;
    }
    bool to_zero = false;
    for (int i = 0; i < EQ_COUNT; i++) {
      const int before = stored_valid ? stored.v[i] : -1;
      if (snap.v[i] == 0 && before != 0) to_zero = true;
    }
    if ((now - last_change_ms) < (to_zero ? settle_zero_ms : settle_ms)) return false;
    if (ever_saved && (now - last_save_ms) < (to_zero ? zero_min_interval_ms : min_interval_ms)) return false;
    return true;
  }
  void saved(uint32_t now) {
    ever_saved = true;
    last_save_ms = now;
    dirty = false;
  }
};
inline EquipGate g_equip_gate;

}  // namespace trane_zone
}  // namespace esphome
