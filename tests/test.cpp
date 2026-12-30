// v8 host test. Real 0x649 frame patterns from the South v6 log (12/8 18:30-18:32 CST) and REAL 0x641 messages
// from the v7 log (12/9 11:02:46 CST), see real_frames.h.
#include <cstdio>
#include <string>
#include "../components/trane_zone/trane_json.h"
#include "real_frames.h"
#include "real_zone_on.h"
#include "real_zones_off.h"
#include "real_zones_cool.h"
#include "real_spoverride_v815.h"
#include "real_alarms.h"
using namespace esphome::trane_zone;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static std::vector<RF> seq(std::initializer_list<std::vector<RF>> parts) {
  std::vector<RF> out;
  for (auto &p : parts) for (auto &f : p) out.push_back(f);
  return out;
}
static int run(CanJsonReassembler &r, const std::vector<RF> &fr, std::vector<std::string> &msgs) {
  int n = 0;
  std::string out;
  for (auto &f : fr)
    if (r.feed(f, out, true)) { n++; msgs.push_back(out); }
  return n;
}

static bool same_frames_v815(const std::vector<std::vector<uint8_t>> &enc, const std::vector<RF> &real) {
  if (enc.size() != real.size()) return false;
  for (size_t k = 0; k < enc.size(); k++) {
    if (enc[k].size() != 8 || real[k].size() != 8) return false;
    if (k + 1 == enc.size()) { if (enc[k][0] != real[k][0]) return false; continue; }   // end marker: byte 0 only
    bool after_nul = false;
    for (int b = 0; b < 8; b++) {
      if (k + 2 == enc.size() && b >= 1 && real[k][b - 1] == 0) after_nul = true;       // final frame: stale bytes after NUL
      if (!after_nul && enc[k][b] != real[k][b]) return false;
    }
  }
  return true;
}

static const RF H_HC1 = {0xC2, 0x0A, 0x30, 0x00, 0x31, 0x00, 0x00, 0x00};
static const RF F_HC1 = {0x87, 0x31, 0x22, 0x7D, 0x7D, 0x7D, 0x7D, 0x00};
static const RF M_HC1_END = {0xC1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const RF H_SOP = {0xC2, 0x0A, 0x30, 0x00, 0x55, 0x00, 0x00, 0x00};
static const RF F_SOP = {0x8D, 0x00, 0x30, 0x30, 0x22, 0x7D, 0x7D, 0x7D};
static const RF D9 = {0xD9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const RF D1 = {0xD1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const RF H_ZS = {0xC2, 0x0A, 0x30, 0x00, 0x2E, 0x00, 0x00, 0x00};
static const RF F_ZS = {0x87, 0x7D, 0x7D, 0x7D, 0x00, 0x30, 0x22, 0x7D};
static const RF CD = {0xCD, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const RF H_EMPTY = {0xC2, 0x0A, 0x30, 0x00, 0x3C, 0x00, 0x00, 0x00};
static const RF F_EMPTY = {0x80, 0x0A, 0x30, 0x00, 0x00, 0x00, 0x04, 0x05};
static const std::string P_HC1 = "{\"ZoneStatus\":{\"Update\":{\"1\":{\"HcStatus\":\"1\"}}}}";
static const std::string P_SOP = "{\"SystemOpStatus\":{\"Update\":{\"A\":\"A\",\"B\":\"A\",\"C\":\"HP Stage 1\",\"D\":\"6\",\"E\":\"45.00\"}}}";
static const std::string P_ZS = "{\"ZoneStatus\":{\"Update\":{\"1\":{\"H\":\"71.00\"}}}}";

int main() {
  {  // HcStatus message followed by the zero-filled C1 marker (18:31:54.66-54.72): 1 ok, 0 dropped
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    auto fr = build_msg(H_HC1, P_HC1, F_HC1, {M_HC1_END});
    CHECK(run(r, fr, m) == 1 && m[0] == P_HC1);
    CHECK(r.dropped_count() == 0);
  }
  {  // SystemOpStatus followed by D9 marker (18:32:45.57-45.64): 1 ok, 0 dropped
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    auto fr = build_msg(H_SOP, P_SOP, F_SOP, {D9});
    CHECK(run(r, fr, m) == 1 && m[0] == P_SOP);
    CHECK(r.dropped_count() == 0);
    CHECK(r.ignored_count() == 1);
  }
  {  // ZoneStatus + CD marker
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    auto fr = build_msg(H_ZS, P_ZS, F_ZS, {CD});
    CHECK(run(r, fr, m) == 1 && m[0] == P_ZS);
    CHECK(r.dropped_count() == 0);
  }
  {  // header-only exchange (18:31:17.40-17.91), four times: nothing delivered, not counted as message
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    std::vector<RF> fr;
    for (int i = 0; i < 4; i++) { fr.push_back(H_EMPTY); fr.push_back(F_EMPTY); }
    CHECK(run(r, fr, m) == 0);
    CHECK(r.ok_count() == 0 && r.dropped_count() == 0 && r.empty_count() == 4);
  }
  {  // sequence: cert-free burst: HcStatus(+C1), SystemOpStatus(+D9), ZoneStatus(+CD), empty x2
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    auto fr = seq({build_msg(H_HC1, P_HC1, F_HC1, {M_HC1_END}), build_msg(H_SOP, P_SOP, F_SOP, {D9}),
                   build_msg(H_ZS, P_ZS, F_ZS, {CD}), {H_EMPTY, F_EMPTY, H_EMPTY, F_EMPTY}});
    CHECK(run(r, fr, m) == 3);
    CHECK(m[0] == P_HC1 && m[1] == P_SOP && m[2] == P_ZS);
    CHECK(r.dropped_count() == 0);
  }
  {  // certificate blob: >1536 bytes, skipped and counted as ignored (v7), next message OK
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    std::string cert = std::string("{\"5\":\"-----BEGIN ") + std::string(1900, 'A');
    auto fr = build_msg({0xC2, 0x0A, 0x30, 0x00, 0x8F, 0x07, 0x00, 0x00}, cert, D1, {});
    run(r, fr, m);
    CHECK(r.dropped_count() == 0 && r.ignored_count() == 1);
    auto ok = build_msg(H_SOP, P_SOP, F_SOP, {D9});
    CHECK(run(r, ok, m) == 1 && m.back() == P_SOP);
  }
  {  // dropped-frame detection kept: remove a middle frame from a long message -> dropped
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    std::string big = "{\"X\":\"" + std::string(300, 'q') + "\"}";
    RF fin(8, 0);
    // build with generated final: compute final as v2 would (used+1 | 0x80)
    auto fr = build_msg(H_ZS, big, {0x80, 0, 0, 0, 0, 0, 0, 0}, {});
    fr.erase(fr.begin() + 3);
    run(r, fr, m);
    CHECK(r.dropped_count() >= 1);
  }

  // ---------------- v8: real 0x641 messages (UX360 UnitID, v7 log 11:02:46, frames #1-#26) ----------------
  struct RealMsg { const char *json; std::vector<RF> frames; };
  const std::vector<RealMsg> real = {
    {"{\"UnitID\":{\"ModelNumber\":\"THUI2360A200UGA\"}}",
     {{0xC2,0x0A,0x30,0x00,0x2D,0x00,0x00,0x00},{0x01,0x7B,0x22,0x55,0x6E,0x69,0x74,0x49},{0x02,0x44,0x22,0x3A,0x7B,0x22,0x4D,0x6F},
      {0x03,0x64,0x65,0x6C,0x4E,0x75,0x6D,0x62},{0x04,0x65,0x72,0x22,0x3A,0x22,0x54,0x48},{0x05,0x55,0x49,0x32,0x33,0x36,0x30,0x41},
      {0x06,0x32,0x30,0x30,0x55,0x47,0x41,0x22},{0x87,0x7D,0x7D,0x00,0x55,0x47,0x41,0x22},{0xD1,0,0,0,0,0,0,0}}},
    {"{\"UnitID\":{\"SerialNumber\":\"SERIAL0001\"}}",
     {{0xC2,0x0A,0x30,0x00,0x29,0x00,0x00,0x00},{0x01,0x7B,0x22,0x55,0x6E,0x69,0x74,0x49},{0x02,0x44,0x22,0x3A,0x7B,0x22,0x53,0x65},
      {0x03,0x72,0x69,0x61,0x6C,0x4E,0x75,0x6D},{0x04,0x62,0x65,0x72,0x22,0x3A,0x22,0x53},{0x05,0x45,0x52,0x49,0x41,0x4C,0x30,0x30},
      {0x86,0x30,0x31,0x22,0x7D,0x7D,0x00,0x55},{0xC5,0,0,0,0,0,0,0}}},
    {"{\"UnitID\":{\"BuildInfo\":\"09.04.00.260420\"}}",
     {{0xC2,0x0A,0x30,0x00,0x2B,0x00,0x00,0x00},{0x01,0x7B,0x22,0x55,0x6E,0x69,0x74,0x49},{0x02,0x44,0x22,0x3A,0x7B,0x22,0x42,0x75},
      {0x03,0x69,0x6C,0x64,0x49,0x6E,0x66,0x6F},{0x04,0x22,0x3A,0x22,0x30,0x39,0x2E,0x30},{0x05,0x34,0x2E,0x30,0x30,0x2E,0x32,0x36},
      {0x06,0x30,0x34,0x32,0x30,0x22,0x7D,0x7D},{0x87,0x00,0x34,0x32,0x30,0x22,0x7D,0x7D},{0xD9,0,0,0,0,0,0,0}}}};
  for (auto &rm : real) {
    {  // the reassembler returns exactly the JSON and counts nothing as dropped
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      CHECK(run(r, rm.frames, m) == 1 && m[0] == rm.json);
      CHECK(r.dropped_count() == 0 && r.ignored_count() == 1);  // the end marker is the one ignored frame
    }
    // our native encoder reproduces the real frames byte for byte (bytes after the NUL in the final frame are
    // stale copies of the previous frame on the real node; we send zeros there, so compare up to the NUL)
    auto enc = encode_json_frames(rm.json, true);
    CHECK(enc.size() == rm.frames.size());
    for (size_t i = 0; i < enc.size(); i++) {
      if (i + 2 == enc.size()) {  // final frame
        CHECK(enc[i][0] == rm.frames[i][0]);
        for (int k = 1; k < 8; k++) {
          CHECK(enc[i][k] == rm.frames[i][k] || (k > 1 && rm.frames[i][k - 1] == 0) || rm.frames[i][k - 1] == 0 ||
                (enc[i][k] == 0 && k > 1 && enc[i][k - 1] == 0));
          if (rm.frames[i][k] == 0) break;
        }
      } else {
        CHECK(enc[i] == rm.frames[i]);
      }
    }
  }
  {  // regression: v7 truncated {"GetProfile":"ODSETTINGS"} (final frame full, byte0 = 0x84) to ...ODSETTING
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    const std::string gp = "{\"GetProfile\":\"ODSETTINGS\"}";
    auto fr = encode_json_frames(gp, true);
    CHECK(fr[0][4] == 0x1C && fr[fr.size() - 2][0] == 0x84);  // declared 28 (seen on the bus), final = 4th data frame
    CHECK(run(r, fr, m) == 1 && m[0] == gp && r.dropped_count() == 0);
  }
  {  // our request: {"GetProfile":"SYSOP"} - exact frames (checked against the real framing rules above)
    auto f = encode_json_frames("{\"GetProfile\":\"SYSOP\"}", true);
    const std::vector<RF> want = {{0xC2,0x0A,0x30,0x00,0x17,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},
                                  {0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},{0x03,0x22,0x53,0x59,0x53,0x4F,0x50,0x22},
                                  {0x84,0x7D,0x00,0x00,0x00,0x00,0x00,0x00},{0xD5,0,0,0,0,0,0,0}};
    CHECK(f == want);
    auto l = encode_json_frames("{\"GetProfile\":\"SYSOP\"}", false);  // legacy kept as it was in v7
    const std::vector<RF> lw = {{0xC2,0x16,0x00,0x00,0x00,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},
                                {0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},{0x03,0x22,0x53,0x59,0x53,0x4F,0x50,0x22},
                                {0x82,0x7D,0x00,0x00,0x00,0x00,0x00,0x00}};
    CHECK(l == lw);
  }
  {  // end-marker rule 0xC1 + 4*(7 - bytes_in_final) and round trip through the reassembler for many lengths
    int bad = 0;
    for (int n = 0; n <= 700; n++) {
      std::string js = "{\"k\":\"" + std::string(n, 'v') + "\"}";
      auto fr = encode_json_frames(js, true);
      const int declared = (int) js.size() + 1;
      const int fin_bytes = declared % 7 ? declared % 7 : 7;
      if (fr.back()[0] != 0xC1 + 4 * (7 - fin_bytes)) bad++;
      if (fr[0][4] != (declared & 0xFF) || fr[0][5] != ((declared >> 8) & 0xFF)) bad++;
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      if (run(r, fr, m) != 1 || m[0] != js || r.dropped_count() != 0) bad++;
    }
    CHECK(bad == 0);
  }

  // ---------------- v8 log (12/9 11:32:18): the UX360's own GetProfile requests, complete, from 0x641 ----------------
  const std::vector<RealMsg> req = {
    {"{\"GetProfile\":\"THERMOSETTINGS\"}",
     {{0xC2,0x0A,0x30,0x00,0x20,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},{0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},
      {0x03,0x22,0x54,0x48,0x45,0x52,0x4D,0x4F},{0x04,0x53,0x45,0x54,0x54,0x49,0x4E,0x47},{0x85,0x53,0x22,0x7D,0x00,0x49,0x4E,0x47},
      {0xCD,0,0,0,0,0,0,0}}},
    {"{\"GetProfile\":\"TECHAPPSETTINGS\"}",
     {{0xC2,0x0A,0x30,0x00,0x21,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},{0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},
      {0x03,0x22,0x54,0x45,0x43,0x48,0x41,0x50},{0x04,0x50,0x53,0x45,0x54,0x54,0x49,0x4E},{0x85,0x47,0x53,0x22,0x7D,0x00,0x49,0x4E},
      {0xC9,0,0,0,0,0,0,0}}},
    {"{\"GetProfile\":\"WEATHERDATA\"}",
     {{0xC2,0x0A,0x30,0x00,0x1D,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},{0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},
      {0x03,0x22,0x57,0x45,0x41,0x54,0x48,0x45},{0x04,0x52,0x44,0x41,0x54,0x41,0x22,0x7D},{0x85,0x00,0x44,0x41,0x54,0x41,0x22,0x7D},
      {0xD9,0,0,0,0,0,0,0}}},
    {"{\"GetProfile\":\"SYSOP\"}",
     {{0xC2,0x0A,0x30,0x00,0x17,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},{0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},
      {0x03,0x22,0x53,0x59,0x53,0x4F,0x50,0x22},{0x84,0x7D,0x00,0x59,0x53,0x4F,0x50,0x22},{0xD5,0,0,0,0,0,0,0}}},
    {"{\"GetProfile\":\"ODSETTINGS\"}",
     {{0xC2,0x0A,0x30,0x00,0x1C,0x00,0x00,0x00},{0x01,0x7B,0x22,0x47,0x65,0x74,0x50,0x72},{0x02,0x6F,0x66,0x69,0x6C,0x65,0x22,0x3A},
      {0x03,0x22,0x4F,0x44,0x53,0x45,0x54,0x54},{0x84,0x49,0x4E,0x47,0x53,0x22,0x7D,0x00},{0xC1,0,0,0,0,0,0,0}}}};
  for (auto &rm : req) {
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    CHECK(run(r, rm.frames, m) == 1 && m[0] == rm.json && r.dropped_count() == 0);
    auto enc = encode_json_frames(rm.json, true);
    CHECK(enc.size() == rm.frames.size());
    for (size_t i = 0; i < enc.size(); i++) {
      if (i + 2 != enc.size()) { CHECK(enc[i] == rm.frames[i]); continue; }
      CHECK(enc[i][0] == rm.frames[i][0]);  // final frame: identical up to and including the NUL
      for (int k = 1; k < 8; k++) {
        CHECK(enc[i][k] == rm.frames[i][k]);
        if (rm.frames[i][k] == 0) break;
      }
    }
  }

  {  // v8.4 boot-request state machine (2nd arg = already_sent)
    CHECK(!boot_req_step(99999, true, 1000, 8000, 60000));                   // already sent -> never
    for (uint32_t t = 0; t < 60000; t += 1000) CHECK(!boot_req_step(t, false, 0, 8000, 60000));  // nothing received
    CHECK(boot_req_step(60000, false, 0, 8000, 60000));                      // give up at 60 s
    CHECK(!boot_req_step(25000, false, 25000, 8000, 60000));                 // first rx at 25 s
    CHECK(!boot_req_step(32999, false, 25000, 8000, 60000));
    CHECK(boot_req_step(33000, false, 25000, 8000, 60000));                  // +8 s
    const uint32_t f = 0xFFFFFFF0u;                                         // millis wrap
    CHECK(!boot_req_step(f + 7999u, false, f, 8000, 60000));
    CHECK(boot_req_step(f + 8000u, false, f, 8000, 60000));
  }

  {  // v8.4: the 20 s retry may only fire after the boot request was sent
    auto retry_ok = [](bool boot_sent, bool bus_ok, bool mode_known, int tries) {
      return boot_sent && bus_ok && !mode_known && tries < 4;
    };
    CHECK(!retry_ok(false, true, false, 0));   // before the boot request: never
    CHECK(retry_ok(true, true, false, 0));     // after it, mode unknown
    CHECK(!retry_ok(true, true, true, 0));     // mode known -> stop
    CHECK(!retry_ok(true, false, false, 0));   // bus down -> no send
  }

  {  // v12 (North UX360 FW 12.02, log 14:05-14:15 12/9): the wall unit's own SpOverride Put messages on 0x641
    const auto &puts = ux360_puts_v12();
    CHECK(puts.size() == 7);
    for (auto &pm : puts) {
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      CHECK(run(r, pm.frames, m) == 1 && m[0] == pm.json);                 // reassembles to exactly the JSON
      CHECK(r.dropped_count() == 0 && r.ignored_count() == 1);
      CHECK(pm.frames.size() == 14 && pm.frames[0][4] == 0x51);              // declared 81 = 80 chars + NUL
      auto enc = encode_json_frames(pm.json, true);                          // our native encoder, byte for byte
      CHECK(enc.size() == pm.frames.size());
      for (size_t i = 0; i < enc.size(); i++) {
        if (i + 2 == enc.size()) {  // final: identical up to and including the NUL (the node leaves stale bytes after it)
          CHECK(enc[i][0] == pm.frames[i][0]);
          for (int k = 1; k < 8; k++) { CHECK(enc[i][k] == pm.frames[i][k]); if (pm.frames[i][k] == 0) break; }
        } else {
          CHECK(enc[i] == pm.frames[i]);
        }
      }
    }
    // the payload in the field order the UX360 itself uses (Csp, Hsp, HoldType, Source) reproduces puts[0]
    char buf[160];
    snprintf(buf, sizeof(buf), "{\"SpOverride\":{\"Put\":{\"%d\":{\"Csp\":\"%.0f\",\"Hsp\":\"%.0f\",\"HoldType\":\"%s\",\"Source\":\"1\"}}}}",
             1, 76.0f, 70.0f, "1");
    CHECK(std::string(buf) == puts[0].json);
    // SC360 -> UX360 answers on 0x649 (middle frames were not logged; rebuilt by the counter pattern)
    const std::vector<std::pair<std::string, RF>> ans = {
      {"{\"ZoneStatus\":{\"Update\":{\"2\":{\"Hsp\":\"73\"}}}}", {0x87, 0x7D, 0x7D, 0x00, 0x33, 0x22, 0x7D, 0x7D}},
      {"{\"SpOverride\":{\"Update\":{\"2\":{\"Csp\":\"76\",\"Hsp\":\"73\",\"Source\":\"1\",\"HoldType\":\"1\"}}}}",
       {0x8C, 0x31, 0x22, 0x7D, 0x7D, 0x7D, 0x7D, 0x00}}};
    const RF H_A1 = {0xC2, 0x0A, 0x30, 0x00, 0x2D, 0x00, 0x00, 0x00};
    const RF H_A2 = {0xC2, 0x0A, 0x30, 0x00, 0x54, 0x00, 0x00, 0x00};
    const RF E_A1 = {0xD1, 0, 0, 0, 0, 0, 0, 0};
    const RF E_A2 = {0xC1, 0, 0, 0, 0, 0, 0, 0};
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    CHECK(run(r, build_msg(H_A1, ans[0].first, ans[0].second, {E_A1}), m) == 1 && m[0] == ans[0].first);
    CHECK(run(r, build_msg(H_A2, ans[1].first, ans[1].second, {E_A2}), m) == 1 && m[1] == ans[1].first);
    CHECK(r.dropped_count() == 0);
    // our encoder reproduces those answer headers/markers too (same framing rules for 0x649 and 0x641)
    auto e1 = encode_json_frames(ans[0].first, true);
    CHECK(e1.front() == H_A1 && e1.back() == E_A1);
    auto e2 = encode_json_frames(ans[1].first, true);
    CHECK(e2.front() == H_A2 && e2.back() == E_A2);
  }

  {  // v12 boot log (14:32:59-14:38:45 CST 12/9): Bedrooms heat setpoint 71 and the North zone OFF (ZoneSettings Put)
    const auto &pm2 = ux360_puts_v12_modeoff();
    CHECK(pm2.size() == 2);
    CHECK(std::string(pm2[0].json) == "{\"SpOverride\":{\"Put\":{\"2\":{\"Csp\":\"79\",\"Hsp\":\"71\",\"HoldType\":\"1\",\"Source\":\"1\"}}}}");
    CHECK(std::string(pm2[1].json) == "{\"ZoneSettings\":{\"Put\":{\"1\":{\"ZoneMode\":\"0\"}}}}");
    CHECK(pm2[1].frames.size() == 9 && pm2[1].frames[0][4] == 0x30 && pm2[1].frames[7][0] == 0x87 && pm2[1].frames[8][0] == 0xC5);
    for (auto &pm : pm2) {
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      CHECK(run(r, pm.frames, m) == 1 && m[0] == pm.json && r.dropped_count() == 0);
      auto enc = encode_json_frames(pm.json, true);
      CHECK(enc.size() == pm.frames.size());
      for (size_t i = 0; i < enc.size(); i++) {
        if (i + 2 == enc.size()) {
          CHECK(enc[i][0] == pm.frames[i][0]);
          for (int k = 1; k < 8; k++) { CHECK(enc[i][k] == pm.frames[i][k]); if (pm.frames[i][k] == 0) break; }
        } else {
          CHECK(enc[i] == pm.frames[i]);
        }
      }
    }
    // SC360 answer on 0x649: {"ZoneSettings":{"Update":{"1":{"ZoneMode":"0"}}}} = HDR C2 0A 30 00 33, FIN 88 7D 00 30 22 7D 7D 7D, D5
    const std::string zs = "{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"0\"}}}}";
    const RF H = {0xC2, 0x0A, 0x30, 0x00, 0x33, 0x00, 0x00, 0x00}, F = {0x88, 0x7D, 0x00, 0x30, 0x22, 0x7D, 0x7D, 0x7D},
             E = {0xD5, 0, 0, 0, 0, 0, 0, 0};
    CanJsonReassembler r("t");
    std::vector<std::string> m;
    CHECK(run(r, build_msg(H, zs, F, {E}), m) == 1 && m[0] == zs);
    auto e = encode_json_frames(zs, true);
    CHECK(e.front() == H && e.back() == E);
    // our current mode write ({"SystemMode":{"Put":{"B":"A"}}}) is a different message type; it was never seen on the bus
    CHECK(std::string("{\"SystemMode\":{\"Put\":{\"B\":\"A\"}}}") != pm2[1].json);
  }

  {  // v8.6 ZoneSettings.N.ZoneMode parser (same loop as stamplc-base.yaml) on the real messages
    auto parse = [](const std::string &j, int zm[7]) {
      size_t s, e;
      std::string v;
      if (!jsection(j, "ZoneSettings", s, e)) return;
      junwrap(j, s, e);
      for (int z = 1; z <= 6; z++) {
        char key[2] = {(char) ('0' + z), 0};
        size_t zs, ze;
        if (!jsection(j, key, s, e + 1, zs, ze)) continue;
        if (jstr(j, zs, ze, "ZoneMode", v) && v.size() == 1 && v[0] >= '0' && v[0] <= '9') zm[z] = v[0] - '0';
      }
    };
    int zm[7] = {-1, -1, -1, -1, -1, -1, -1};
    parse("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\",\"A\":\"B\"},\"2\":{\"ZoneMode\":\"2\",\"A\":\"B\"},\"3\":{\"ZoneMode\":\"0\",\"A\":\"B\"},\"4\":{\"ZoneMode\":\"0\",\"A\":\"B\"},\"5\":{\"ZoneMode\":\"0\",\"A\":\"B\"},\"6\":{\"ZoneMode\":\"0\",\"A\":\"B\"}}}}", zm);
    CHECK(zm[1] == 2 && zm[2] == 2 && zm[3] == 0 && zm[6] == 0);
    parse("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"0\"}}}}", zm);   // North OFF: only zone 1 changes
    CHECK(zm[1] == 0 && zm[2] == 2);
    parse("{\"ZoneSettings\":{\"Update\":{\"2\":{\"ZoneMode\":\"0\"}}}}", zm);   // a zone-2-only update must not touch zone 1
    CHECK(zm[1] == 0 && zm[2] == 0);
    parse("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\"}}}}", zm);   // back on
    CHECK(zm[1] == 2 && zm[2] == 0);
  }

  {  // v8.7 bug report (North v8.6 log 15:08-15:12 CST 12/9): after the board reboot the SC360 sent only two
    // 0x649 messages, neither carries ZoneSettings/ZoneMode or SystemOpStatus.B. The Bedrooms card showed OFF.
    auto pzs = [](const std::string &j) { parse_zone_settings(j, 5000); };  // v8.8: the real shared parser
    for (auto &z : g_zone) z.zone_mode = -1;                 // boot: nothing known
    const char *seq_log[] = {"{\"ScheduleSettings\":{\"Update\":{\"WeeklySchEnable\":\"0\"}}}",
                             "{\"ZoneStatus\":{\"Update\":{\"2\":{\"HoldText\":\"\"}}}}"};
    for (auto *m : seq_log) pzs(m);
    CHECK(g_zone[1].zone_mode == -1 && g_zone[2].zone_mode == -1);
    // nothing known -> both cards "unknown" (the card keeps its startup OFF; the bus gave no mode information)
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, false, ZMODE_OFF) == ZMODE_UNKNOWN);
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, false, ZMODE_OFF) == ZMODE_UNKNOWN);

    // Same log sequence, but the board had learned the state earlier (no reboot): zone 1 explicit "0",
    // zone 2 "2", system HEAT -> zone 1 OFF, zone 2 HEAT.
    pzs("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"0\"}}}}");
    pzs("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\",\"A\":\"B\"},\"2\":{\"ZoneMode\":\"2\",\"A\":\"B\"},\"3\":{\"ZoneMode\":\"0\"}}}}");
    pzs("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"0\"}}}}");   // North OFF from 14:37:47
    for (auto *m : seq_log) pzs(m);          // the log's two messages change nothing
    CHECK(g_zone[1].zone_mode == 0 && g_zone[2].zone_mode == 2);
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, ZMODE_HEAT) == ZMODE_OFF);
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, ZMODE_HEAT) == ZMODE_HEAT);

    // rules
    CHECK(resolve_zone_mode(-1, true, ZMODE_HEAT) == ZMODE_HEAT);    // unknown zone mode -> system mode
    CHECK(resolve_zone_mode(2, true, ZMODE_HEAT) == ZMODE_HEAT);
    CHECK(resolve_zone_mode(0, true, ZMODE_HEAT) == ZMODE_OFF);      // explicit own 0 -> OFF
    CHECK(resolve_zone_mode(0, false, ZMODE_UNKNOWN) == ZMODE_OFF);  // explicit own 0 -> OFF even if system unknown
    CHECK(resolve_zone_mode(-1, false, ZMODE_HEAT) == ZMODE_UNKNOWN);
    // v8.13: a card shows ITS OWN zone mode (wire codes 0 off, 2 heat, 3 cool); only unmapped codes / "not seen" use the system mode
    CHECK(resolve_zone_mode(2, true, ZMODE_COOL) == ZMODE_HEAT);     // zone heating while the system reports cool (mixed zones)
    CHECK(resolve_zone_mode(3, true, ZMODE_HEAT) == ZMODE_COOL);     // zone cooling while the system reports heat (mixed zones)
    CHECK(resolve_zone_mode(3, false, ZMODE_UNKNOWN) == ZMODE_COOL); // own code needs no system mode
    CHECK(resolve_zone_mode(2, false, ZMODE_UNKNOWN) == ZMODE_HEAT);
    CHECK(resolve_zone_mode(1, true, ZMODE_COOL) == ZMODE_COOL);     // unmapped code (Auto?) -> system mode
    CHECK(resolve_zone_mode(1, false, ZMODE_UNKNOWN) == ZMODE_UNKNOWN);
    CHECK(resolve_zone_mode(4, true, ZMODE_HEAT) == ZMODE_HEAT);
    CHECK(zone_card_mode_from_code(0) == ZMODE_OFF && zone_card_mode_from_code(2) == ZMODE_HEAT &&
          zone_card_mode_from_code(3) == ZMODE_COOL && zone_card_mode_from_code(-1) == ZMODE_UNKNOWN &&
          zone_card_mode_from_code(1) == ZMODE_UNKNOWN);
    // UX360 Put on 0x641 (wall unit) for zone 1 OFF, parsed by the same loop
    for (auto &z : g_zone) z.zone_mode = -1;
    pzs("{\"ZoneSettings\":{\"Put\":{\"1\":{\"ZoneMode\":\"0\"}}}}");
    CHECK(g_zone[1].zone_mode == 0 && g_zone[2].zone_mode == -1);
  }

  // =================================================================================================================
  // v8.8: persistence + fallback requests
  // =================================================================================================================
  auto reset_all = []() {
    for (auto &z : g_zone) z = ZoneData();
    g_pr = PersistRuntime();
    g_save_gate = SaveGate();
    g_fb = FallbackState();
  };
  auto make_saved = []() {
    SavedState s;
    s.magic = SAVED_STATE_MAGIC;
    s.sys_mode = ZMODE_HEAT;
    s.zone_mode[1] = 0;  s.hsp[1] = 68; s.csp[1] = 78;   // North zone OFF
    s.zone_mode[2] = 2;  s.hsp[2] = 73; s.csp[2] = 80;   // Bedrooms on
    s.saved_epoch = 1800000000u;
    return s;
  };

  {  // seeding
    reset_all();
    SavedState s = make_saved();
    CHECK(saved_state_valid(s));
    seed_state(s);
    CHECK(g_pr.restored && g_pr.sys_mode == ZMODE_HEAT && !g_pr.sys_mode_live);
    CHECK(g_zone[1].zone_mode == 0 && g_zone[2].zone_mode == 2 && g_zone[3].zone_mode == -1);
    CHECK(g_zone[1].zone_mode_str == "0" && g_zone[2].zone_mode_str == "2");
    CHECK(g_zone[2].hsp_f == 73.0f && g_zone[2].csp_f == 80.0f && std::isnan(g_zone[3].hsp_f));
    CHECK(g_zone[1].zone_mode_ms == 0 && g_zone[1].setpoint_ms == 0 && g_pr.live_update_ms == 0);  // seeded != live
    // invalid records are ignored
    reset_all();
    SavedState bad = make_saved(); bad.magic = 0x12345678u;
    CHECK(!saved_state_valid(bad)); seed_state(bad);
    CHECK(!g_pr.restored && g_pr.sys_mode == -1 && g_zone[2].zone_mode == -1);
    bad = make_saved(); bad.hsp[2] = 500; CHECK(!saved_state_valid(bad));
    bad = make_saved(); bad.sys_mode = 7; CHECK(!saved_state_valid(bad));
    SavedState blank; CHECK(!saved_state_valid(blank));  // magic 0 (never written / erased)
  }
  {  // priority: live overrides restored, in either order
    reset_all();
    seed_state(make_saved());
    // live ZoneSettings for zone 1 = "2" (turned back on) and zone 2 = "0"
    CHECK(parse_zone_settings("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\"},\"2\":{\"ZoneMode\":\"0\"}}}}", 7000));
    CHECK(g_zone[1].zone_mode == 2 && g_zone[2].zone_mode == 0 && g_zone[1].zone_mode_ms == 7000 && g_pr.live_update_ms == 7000);
    note_sys_mode_live(ZMODE_COOL, 7100);
    CHECK(g_pr.sys_mode == ZMODE_COOL && g_pr.sys_mode_live);
    // live hsp only for zone 2 (csp stays restored)
    g_zone[2].hsp_f = 70; g_zone[2].setpoint_ms = 7200;
    // a (late / repeated) seed must never undo live values
    seed_state(make_saved());
    CHECK(g_zone[1].zone_mode == 2 && g_zone[2].zone_mode == 0);
    CHECK(g_pr.sys_mode == ZMODE_COOL);
    CHECK(g_zone[2].hsp_f == 70.0f && g_zone[2].csp_f == 80.0f);
    // live first, then seed (seed arrives late): same result
    reset_all();
    parse_zone_settings("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\"}}}}", 3000);
    note_sys_mode_live(ZMODE_OFF, 3000);
    g_zone[1].hsp_f = 71; g_zone[1].csp_f = 76; g_zone[1].setpoint_ms = 3000;
    seed_state(make_saved());
    CHECK(g_zone[1].zone_mode == 2 && g_pr.sys_mode == ZMODE_OFF && g_pr.sys_mode_live);
    CHECK(g_zone[1].hsp_f == 71.0f && g_zone[1].csp_f == 76.0f);
    CHECK(g_zone[2].zone_mode == 2 && g_zone[2].hsp_f == 73.0f);   // zones without live data still get the restored values
  }
  {  // snapshot / change detection / SaveGate (flash wear)
    reset_all();
    SavedState stored = make_saved();
    seed_state(stored);
    SavedState snap = build_snapshot(stored, true, 1800000500u);
    CHECK(!state_differs(snap, stored));                       // restored values alone never cause a write
    SaveGate g;
    CHECK(!g.tick(snap, stored, true, 100000, 20000, 300000)); // identical -> no write
    // first-ever boot (nothing stored): data arrives, must settle 20 s, then exactly one write
    reset_all();
    SavedState none; bool none_valid = false;
    note_sys_mode_live(ZMODE_HEAT, 1000);
    parse_zone_settings("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\"}}}}", 1000);
    SaveGate g2;
    SavedState s1 = build_snapshot(none, none_valid, 0);
    CHECK(s1.sys_mode == ZMODE_HEAT && s1.zone_mode[1] == 2 && s1.zone_mode[2] == -1 && s1.hsp[1] == -1);
    CHECK(!g2.tick(s1, none, none_valid, 1000, 20000, 300000));      // dirty, settling
    g_zone[1].hsp_f = 71; g_zone[1].csp_f = 76; g_zone[1].setpoint_ms = 9000;   // more of the burst arrives
    SavedState s2 = build_snapshot(none, none_valid, 0);
    CHECK(!g2.tick(s2, none, none_valid, 9000, 20000, 300000));      // changed again: settle timer restarts
    CHECK(!g2.tick(s2, none, none_valid, 28000, 20000, 300000));     // only 19 s stable
    CHECK(g2.tick(s2, none, none_valid, 29000, 20000, 300000));      // 20 s stable -> write
    g2.saved(29000);
    stored = s2; bool sv = true;
    CHECK(!g2.tick(build_snapshot(stored, sv, 0), stored, sv, 30000, 20000, 300000));   // nothing changed
    // a setpoint change right after: settles, but the 300 s minimum interval holds the write back
    g_zone[1].hsp_f = 72; g_zone[1].setpoint_ms = 31000;
    SavedState s3 = build_snapshot(stored, sv, 0);
    CHECK(state_differs(s3, stored));
    CHECK(!g2.tick(s3, stored, sv, 31000, 20000, 300000));
    CHECK(!g2.tick(s3, stored, sv, 60000, 20000, 300000));
    CHECK(!g2.tick(s3, stored, sv, 328000, 20000, 300000));          // 299 s after the last write
    CHECK(g2.tick(s3, stored, sv, 329000, 20000, 300000));           // 300 s after -> write
    // flapping value: writes never closer than the minimum interval, and a flap that returns to the stored value writes nothing
    g2.saved(329000); stored = s3;
    g_zone[1].hsp_f = 73; SavedState s4 = build_snapshot(stored, sv, 0);
    CHECK(!g2.tick(s4, stored, sv, 340000, 20000, 300000));
    g_zone[1].hsp_f = 72; SavedState s5 = build_snapshot(stored, sv, 0);
    CHECK(!state_differs(s5, stored));
    CHECK(!g2.tick(s5, stored, sv, 700000, 20000, 300000) && !g2.dirty);
    // unknown never overwrites a stored value
    reset_all();
    SavedState keep = build_snapshot(make_saved(), true, 5);
    CHECK(keep.zone_mode[1] == 0 && keep.hsp[2] == 73 && keep.sys_mode == ZMODE_HEAT);   // nothing currently known, stored kept
  }
  {  // State Source diagnostic
    reset_all();
    CHECK(state_source_text(5000, 1800000100u).find("none") == 0);
    seed_state(make_saved());
    std::string r = state_source_text(85000, 1800001680u);
    CHECK(r.find("restored (saved 28 min ago)") == 0 && r.find("no live update since boot") != std::string::npos);
    CHECK(r.find("mode restored") != std::string::npos);
    std::string r2 = state_source_text(85000, 0);
    CHECK(r2.find("save time unknown") != std::string::npos);
    note_sys_mode_live(ZMODE_HEAT, 90000);
    std::string l = state_source_text(140000, 1800001900u);
    CHECK(l.find("live (last live update <1 min ago)") == 0 && l.find("mode live") != std::string::npos);
    CHECK(l.find("some values still restored") != std::string::npos);   // zone modes / setpoints not yet live
    std::string l2 = state_source_text(90000 + 5 * 60000 + 1000, 1800002000u);
    CHECK(l2.find("5 min ago") != std::string::npos);
  }

  {  // the no-data boot of logs/north_v8_6.log: only two 0x649 messages arrive, neither has state
    reset_all();
    // flash content as left by an earlier good session: zone 1 (North) OFF, zone 2 (Bedrooms) on, system HEAT
    seed_state(make_saved());
    std::vector<std::string> logmsgs;   // the real 0x649 messages of the log, in order
    {
      FILE *f = fopen("fixtures/north_v8_6_649_msgs.log", "r");  // repo: only the two "649 msg ok" lines of logs/north_v8_6.log;
      CHECK(f != nullptr);
      char line[2048];
      while (fgets(line, sizeof line, f)) {
        const char *p = strstr(line, "[trane_raw:");
        if (!p || !strstr(line, "649 msg ok#")) continue;
        const char *js = strstr(line, ": {");
        if (!js) continue;
        std::string m(js + 2);
        while (!m.empty() && (m.back() == '\n' || m.back() == '\r')) m.pop_back();
        logmsgs.push_back(m);
      }
      fclose(f);
    }
    CHECK(logmsgs.size() == 2);
    CHECK(logmsgs[0].find("ScheduleSettings") != std::string::npos && logmsgs[1].find("HoldText") != std::string::npos);
    for (auto &m : logmsgs) CHECK(!parse_zone_settings(m, 99000));      // no ZoneSettings in either message
    CHECK(g_pr.live_update_ms == 0 && !g_pr.sys_mode_live);              // nothing live: the cards still show restored data
    CHECK(state_missing());                                              // -> the fallback requests are due
    // what the cards show (same rule as the zone package: own ZoneMode 0 -> OFF, else the system mode)
    const bool sys_known = g_pr.sys_mode >= 0;
    CHECK(sys_known && g_pr.sys_mode == ZMODE_HEAT);
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, sys_known, g_pr.sys_mode) == ZMODE_OFF);    // North OFF
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, sys_known, g_pr.sys_mode) == ZMODE_HEAT);   // Bedrooms HEAT
    CHECK(g_zone[2].hsp_f == 73.0f && g_zone[2].csp_f == 80.0f);
    CHECK(state_source_text(40000, 1800000600u).find("restored") == 0);
    // and when the SYSOP reply / burst finally arrives the live values take over
    note_sys_mode_live(ZMODE_COOL, 100000);
    parse_zone_settings("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"3\"},\"2\":{\"ZoneMode\":\"2\"}}}}", 100100);
    CHECK(!state_missing());
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, g_pr.sys_mode) == ZMODE_COOL);   // own code 3
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, g_pr.sys_mode) == ZMODE_HEAT);   // own code 2 (v8.13: not the system mode)
  }

  {  // fallback request scheduling
    CHECK(split_profiles("ZONESTATE,THERMOSETTINGS,INDOORSTATE,ODSTATE").size() == 4);
    auto pl = split_profiles(" zonestate , THERMO SETTINGS,bad\"name,,ODSTATE,{x},ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    CHECK(pl.size() == 3 && pl[0] == "ZONESTATE" && pl[1] == "THERMOSETTINGS" && pl[2] == "ODSTATE");
    CHECK(profile_request_json("ZONESTATE") == "{\"GetProfile\":\"ZONESTATE\"}");
    CHECK(profile_request_json("THERMOSETTINGS") == "{\"GetProfile\":\"THERMOSETTINGS\"}");   // = the UX360's bytes (frames compared above)
    CHECK(profile_request_json("SYSOP") == "{\"GetProfile\":\"SYSOP\"}");

    const uint32_t T0 = 20000;   // our boot SYSOP request (up 20 s)
    auto run_fb = [&](bool boot_sent, bool bus_ok, bool missing, int maxn, int nprof, uint32_t until_ms, std::vector<std::pair<uint32_t, int>> &sends,
                      uint32_t stop_at = 0xFFFFFFFFu) {
      reset_all();
      for (uint32_t t = T0; t <= until_ms; t += 1000) {   // time only runs forward from the boot request
        bool miss = missing && t < stop_at;      // the state arrives at stop_at
        int i = fallback_step(g_fb, t, boot_sent, T0, bus_ok, miss, 30000, 15000, maxn, nprof);
        if (i >= 0) { sends.push_back({t, i}); g_fb.sent++; g_fb.last_send_ms = t; }
      }
    };
    std::vector<std::pair<uint32_t, int>> s;
    run_fb(true, true, true, 4, 4, 600000, s);       // nothing ever arrives: 4 requests, 30 s after T0, then every 15 s, then stop
    CHECK(s.size() == 4);
    CHECK(s[0].first == 50000 && s[1].first == 65000 && s[2].first == 80000 && s[3].first == 95000);
    for (int i = 0; i < 4; i++) CHECK(s[i].second == i);
    s.clear(); run_fb(true, true, true, 4, 2, 600000, s);   CHECK(s.size() == 2);   // list shorter than the cap
    s.clear(); run_fb(true, true, true, 2, 4, 600000, s);   CHECK(s.size() == 2);   // cap lower than the list
    s.clear(); run_fb(true, true, true, 0, 4, 600000, s);   CHECK(s.empty());       // cap 0 = off
    s.clear(); run_fb(false, true, true, 4, 4, 600000, s);  CHECK(s.empty());       // boot request not sent yet
    s.clear(); run_fb(true, false, true, 4, 4, 600000, s);  CHECK(s.empty());       // bus silent: never transmit
    s.clear(); run_fb(true, true, false, 4, 4, 600000, s);  CHECK(s.empty());       // state present (healthy boot): nothing sent
    s.clear(); run_fb(true, true, true, 4, 4, 600000, s, 70000);                    // state arrives at 70 s: only the 50 s and 65 s requests
    CHECK(s.size() == 2 && s[1].first == 65000);
    s.clear(); run_fb(true, true, true, 4, 4, 49000, s);    CHECK(s.empty());       // not before fallback_after_s
    // wrap-safe: boot request sent shortly before the 32-bit millis() wrap
    {
      reset_all();
      const uint32_t b = 0xFFFFFFFFu - 10000u;
      int n = 0; uint32_t t = b;
      for (int k = 0; k < 120; k++, t += 1000) {
        int i = fallback_step(g_fb, t, true, b, true, true, 30000, 15000, 4, 4);
        if (i >= 0) { n++; g_fb.sent++; g_fb.last_send_ms = t; }
      }
      CHECK(n == 4);
    }
    // state_missing() definition: both the live system mode and a live zone-1 ZoneMode are needed
    reset_all(); CHECK(state_missing());
    note_sys_mode_live(ZMODE_HEAT, 1000); CHECK(state_missing());
    parse_zone_settings("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\"}}}}", 1100); CHECK(!state_missing());
    reset_all(); seed_state(make_saved()); CHECK(state_missing());    // restored data does NOT count as live
  }

  // =================================================================================================================
  // v8.9: zone turned ON at the wall unit while the system mode is unknown (North v8.8 log 15:36:23)
  // =================================================================================================================
  {
    reset_all();
    // real frames: reassemble, compare with the encoder, parse
    CanJsonReassembler r641("t"), r649("t");
    std::vector<std::string> m1, m2;
    CHECK(run(r641, ZONE_ON_PUT_FRAMES, m1) == 1 && m1[0] == ZONE_ON_PUT_JSON && r641.dropped_count() == 0);
    CHECK(run(r649, ZONE_ON_UPDATE_FRAMES, m2) == 1 && m2[0] == ZONE_ON_UPDATE_JSON && r649.dropped_count() == 0);
    for (auto *pair : {&ZONE_ON_PUT_JSON, &ZONE_ON_UPDATE_JSON}) {
      auto enc = encode_json_frames(*pair, true);
      const std::vector<RF> &fr = pair == &ZONE_ON_PUT_JSON ? ZONE_ON_PUT_FRAMES : ZONE_ON_UPDATE_FRAMES;
      CHECK(enc.size() == fr.size());
      for (size_t i = 0; i < enc.size(); i++) {
        if (i + 2 != enc.size()) { CHECK(enc[i] == fr[i]); continue; }
        CHECK(enc[i][0] == fr[i][0]);
        for (int k = 1; k < 8; k++) { CHECK(enc[i][k] == fr[i][k]); if (fr[i][k] == 0) break; }
      }
    }
    // the log: nothing known (first boot, saved record empty), then the wall unit turns zone 1 on
    CHECK(parse_zone_settings(m1[0], 100000));
    CHECK(g_zone[1].zone_mode == 2 && g_zone[1].zone_mode_ms == 100000 && g_pr.live_update_ms == 100000);
    CHECK(parse_zone_settings(m2[0], 100750));
    CHECK(g_zone[1].zone_mode == 2 && g_zone[2].zone_mode == -1);
    CHECK(g_pr.sys_mode == -1 && !g_pr.sys_mode_live);
    // v8.8 rule: zone on + system unknown = unknown -> the card stayed OFF (the bug). v8.13: the zone's own code 2 = heat is enough.
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, false, -1) == ZMODE_HEAT);
    CHECK(resolve_zone_mode(1, false, -1) == ZMODE_UNKNOWN);                  // an unmapped "on" code still needs a system mode
    // v8.9: evidence from the log: outdoor air 59.9 F, stage idle, no HcStatus
    ModeEvidence ev;
    ev.stage = "--";
    ev.outdoor_f = 59.9f;
    std::string basis;
    int im = infer_system_mode(ev, 65.0f, basis);
    CHECK(im == ZMODE_HEAT && basis.find("outdoor air 60 F < 65 F") == 0);
    g_pr.inferred_mode = im; g_pr.mode_basis = basis;
    CHECK(resolve_zone_mode_inferred(g_zone[1].zone_mode, false, -1, g_pr.inferred_mode) == ZMODE_HEAT);   // North card = HEAT
    CHECK(resolve_zone_mode_inferred(g_zone[2].zone_mode, false, -1, g_pr.inferred_mode) == ZMODE_UNKNOWN); // Bedrooms: no zone mode known -> untouched
    CHECK(resolve_zone_mode_inferred(0, false, -1, g_pr.inferred_mode) == ZMODE_OFF);                       // explicit OFF always OFF
    CHECK(resolve_zone_mode_inferred(1, false, -1, -1) == ZMODE_UNKNOWN);                                  // unmapped code, nothing to infer from
    CHECK(resolve_zone_mode_inferred(1, false, -1, ZMODE_HEAT) == ZMODE_HEAT);                             // inference is only for an unmapped "on" code (v8.13)
    CHECK(resolve_zone_mode_inferred(3, false, -1, ZMODE_HEAT) == ZMODE_COOL);                             // own code 3 = cool beats the inference
    // a real system mode (live, restored or last known) wins over the inference for an unmapped code; a mapped code uses its own mode
    CHECK(resolve_zone_mode_inferred(1, true, ZMODE_COOL, ZMODE_HEAT) == ZMODE_COOL);
    CHECK(resolve_zone_mode_inferred(2, true, ZMODE_COOL, ZMODE_HEAT) == ZMODE_HEAT);
    CHECK(resolve_zone_mode_inferred(0, true, ZMODE_COOL, ZMODE_HEAT) == ZMODE_OFF);
    // evidence order: Cool stage > HcStatus 3 > outdoor temperature
    ModeEvidence e2; e2.stage = "Cool Stage 1"; e2.hc_heating = true; e2.outdoor_f = 30;
    CHECK(infer_system_mode(e2, 65.0f, basis) == ZMODE_COOL);
    e2.stage = "HP Stage 1"; CHECK(infer_system_mode(e2, 65.0f, basis) == ZMODE_HEAT && basis.find("HcStatus") != std::string::npos);
    e2.hc_heating = false; e2.outdoor_f = 80; CHECK(infer_system_mode(e2, 65.0f, basis) == ZMODE_COOL);
    e2.outdoor_f = 64.9f; CHECK(infer_system_mode(e2, 65.0f, basis) == ZMODE_HEAT);
    e2.outdoor_f = 65.0f; CHECK(infer_system_mode(e2, 65.0f, basis) == ZMODE_COOL);
    e2.outdoor_f = NAN; CHECK(infer_system_mode(e2, 65.0f, basis) == ZMODE_UNKNOWN && basis.empty());
    // the inferred mode is NOT saved and NOT live
    SavedState snap = build_snapshot(SavedState(), false, 0);
    CHECK(snap.sys_mode == -1 && snap.zone_mode[1] == 2);
    CHECK(!g_pr.sys_mode_live && state_missing());
    // State Source says so
    CHECK(state_source_text(190000, 0).find("mode INFERRED (outdoor air 60 F < 65 F)") != std::string::npos);
    // the real SystemOpStatus.B arrives later: it takes over
    note_sys_mode_live(ZMODE_COOL, 200000);
    CHECK(resolve_zone_mode_inferred(g_zone[1].zone_mode, true, g_pr.sys_mode, g_pr.inferred_mode) == ZMODE_HEAT);   // v8.13: zone code 2 = heat
  }
  {  // v8.8 wrote an all-unknown record at its first boot (log 15:33:09): never again
    reset_all();
    SavedState none; bool valid = false;
    SaveGate g;
    SavedState empty = build_snapshot(none, valid, 0);
    CHECK(!state_has_data(empty));
    CHECK(!g.tick(empty, none, valid, 5000, 20000, 300000));
    CHECK(!g.tick(empty, none, valid, 500000, 20000, 300000) && !g.dirty);
    parse_zone_settings(ZONE_ON_UPDATE_JSON, 600000);             // first real data: now it is saved (after the settle time)
    SavedState one = build_snapshot(none, valid, 0);
    CHECK(state_has_data(one) && one.zone_mode[1] == 2);
    CHECK(!g.tick(one, none, valid, 600000, 20000, 300000));
    CHECK(g.tick(one, none, valid, 620000, 20000, 300000));
    // restoring that record on the next boot: zone 1 on, system unknown -> the card shows the inferred mode, not OFF
    reset_all();
    one.magic = SAVED_STATE_MAGIC;
    seed_state(one);
    CHECK(g_zone[1].zone_mode == 2 && g_pr.sys_mode == -1 && g_zone[1].zone_mode_ms == 0);
    CHECK(resolve_zone_mode_inferred(g_zone[1].zone_mode, false, -1, ZMODE_HEAT) == ZMODE_HEAT);
  }

  // =================================================================================================================
  // v8.10: UX360 SpOverride Put on 0x641 -> zone setpoints; restored setpoints; setpoint-only save; UnitID replay
  // =================================================================================================================
  {
    reset_all();
    int k = 0;
    for (auto &p : ux360_puts_v12()) {
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      CHECK(run(r, p.frames, m) == 1 && m[0] == p.json && r.dropped_count() == 0);   // real 0x641 frames
      const int n = parse_zone_setpoints(m[0], 5000 + k);
      CHECK(n == 2);                                                                  // Hsp and Csp
      k++;
    }
    // last Put per zone in the real vectors: zone 1 -> Hsp 71 Csp 76 (14:08:09), zone 2 -> Hsp 73 Csp 79 (14:13:57)
    CHECK(g_zone[1].hsp_f == 71.0f && g_zone[1].csp_f == 76.0f);
    CHECK(g_zone[2].hsp_f == 73.0f && g_zone[2].csp_f == 79.0f);
    CHECK(g_zone[1].setpoint_ms != 0 && g_pr.live_update_ms != 0);                   // live
    CHECK(std::isnan(g_zone[3].hsp_f));
    // card setpoints: own known -> own; unknown -> unset (NAN), nothing invented
    CardSetpoints c1 = card_setpoints(g_zone[1]);
    CHECK(c1.known && c1.hsp == 71.0f && c1.csp == 76.0f);
    CardSetpoints c3 = card_setpoints(g_zone[3]);
    CHECK(!c3.known && std::isnan(c3.hsp) && std::isnan(c3.csp));
    // a Put for one zone never touches another zone; partial Put (only Hsp) keeps the other value
    reset_all();
    parse_zone_setpoints("{\"SpOverride\":{\"Put\":{\"2\":{\"Hsp\":\"72\"}}}}", 100);
    CHECK(g_zone[2].hsp_f == 72.0f && std::isnan(g_zone[2].csp_f) && std::isnan(g_zone[1].hsp_f));
    CHECK(!card_setpoints(g_zone[2]).known);
    // source attribute for zone 1
    std::string src;
    parse_zone_setpoints(ux360_puts_v12()[0].json, 200, &src);
    CHECK(src == "1");
  }
  {  // restored / saved setpoints seed the card targets at boot; setpoint-only save (mode unknown)
    reset_all();
    SavedState s;
    s.magic = SAVED_STATE_MAGIC;
    s.hsp[1] = 71; s.csp[1] = 76; s.hsp[2] = 73; s.csp[2] = 79;   // system mode unknown, zone modes unknown
    CHECK(saved_state_valid(s) && state_has_data(s));
    seed_state(s);
    CHECK(g_pr.sys_mode == -1 && g_zone[1].zone_mode == -1);
    CardSetpoints c1 = card_setpoints(g_zone[1]);
    CHECK(c1.known && c1.hsp == 71.0f && c1.csp == 76.0f);
    CHECK(g_zone[1].setpoint_ms == 0);                                               // restored, not live
    CHECK(state_missing());
    // setpoint-only save: a snapshot has the setpoints, no mode; equal to stored -> no rewrite
    SavedState snap = build_snapshot(s, true, 0);
    CHECK(snap.hsp[1] == 71 && snap.csp[2] == 79 && snap.sys_mode == -1 && !state_differs(snap, s));
    // saving from nothing: setpoint only -> write after settle
    reset_all();
    g_zone[1].hsp_f = 71; g_zone[1].csp_f = 76; g_zone[1].setpoint_ms = 1000;
    SaveGate g;
    SavedState none;
    SavedState sp = build_snapshot(none, false, 0);
    CHECK(state_has_data(sp) && sp.sys_mode == -1 && sp.hsp[1] == 71 && sp.csp[1] == 76);
    CHECK(!g.tick(sp, none, false, 1000, 20000, 300000));
    CHECK(g.tick(sp, none, false, 21000, 20000, 300000));
    // live SpOverride Put after a restore overrides the restored setpoints
    reset_all();
    seed_state(s);
    parse_zone_setpoints("{\"SpOverride\":{\"Put\":{\"1\":{\"Csp\":\"76\",\"Hsp\":\"70\",\"HoldType\":\"1\",\"Source\":\"1\"}}}}", 9000);
    CHECK(g_zone[1].hsp_f == 70.0f && g_zone[1].setpoint_ms == 9000 && g_zone[2].hsp_f == 73.0f);
  }
  {  // UnitID replay (opt-in experiment)
    // exact bytes: the captured North UnitID frames (logs/north_modeoff.log 14:33:19.866-20.097) and our encoder output
    const char *json[3] = {"{\"UnitID\":{\"ModelNumber\":\"THUI2360A200UGA\"}}", "{\"UnitID\":{\"SerialNumber\":\"SERIAL0002\"}}",
                           "{\"UnitID\":{\"BuildInfo\":\"12.02.00.261103\"}}"};
    int total = 0;
    for (int m = 0; m < 3; m++) {
      const RawCanMsg &msg = NORTH_UNITID_REPLAY[m];
      total += msg.n;
      CanJsonReassembler r("t");
      std::string out; int n = 0;
      for (int k = 0; k < msg.n; k++) {
        std::vector<uint8_t> f(msg.f[k], msg.f[k] + 8);
        if (r.feed(f, out, true)) n++;
      }
      CHECK(n == 1 && out == json[m] && r.dropped_count() == 0);
      auto enc = encode_json_frames(json[m], true);
      CHECK(enc.size() == msg.n);
      for (int k = 0; k < msg.n; k++) {
        if (k + 1 == msg.n) { CHECK(enc[k][0] == msg.f[k][0]); continue; }   // end marker: compare byte0 only (payload is zero)
        bool after_nul = false;
        for (int b = 0; b < 8; b++) {
          if (k + 2 == msg.n && b >= 1 && msg.f[k][b - 1] == 0) after_nul = true;   // final frame: bytes after the NUL are stale
          if (!after_nul) CHECK(enc[k][b] == msg.f[k][b]);
        }
      }
    }
    CHECK(total == 26);

    // disabled (default): never due, even long after boot and with no burst
    UnitIdReplayState st;
    for (uint32_t t = 0; t < 600000; t += 1000) CHECK(!unitid_replay_tick(st, t, false, 45000));
    CHECK(!st.pending && !st.finished);
    // enabled but not the North board: never
    st = UnitIdReplayState(); st.enabled = true; st.board_ok = false;
    for (uint32_t t = 0; t < 600000; t += 1000) CHECK(!unitid_replay_tick(st, t, false, 45000));
    // enabled, North, no burst: due once at 45 s, and never again
    st = UnitIdReplayState(); st.enabled = true; st.board_ok = true;
    int due = 0; uint32_t due_at = 0;
    for (uint32_t t = 0; t < 600000; t += 1000)
      if (unitid_replay_tick(st, t, false, 45000)) { due++; due_at = t; }
    CHECK(due == 1 && due_at == 45000 && st.pending);
    // quiet-bus gate: not quiet -> wait; quiet -> send; never quiet for 30 s -> give up
    CHECK(unitid_replay_quiet(st, 45100, 45050, 150, 30000) == 0);
    CHECK(unitid_replay_quiet(st, 45500, 45050, 150, 30000) == 1);
    CHECK(unitid_replay_quiet(st, 75000, 74990, 150, 30000) == -1);
    // burst already arrived before 45 s: not sent, and a later absence of traffic does not re-arm it
    st = UnitIdReplayState(); st.enabled = true; st.board_ok = true;
    for (uint32_t t = 0; t < 30000; t += 1000) CHECK(!unitid_replay_tick(st, t, false, 45000));
    CHECK(!unitid_replay_tick(st, 30000, true, 45000));
    for (uint32_t t = 31000; t < 600000; t += 1000) CHECK(!unitid_replay_tick(st, t, false, 45000));
    CHECK(st.finished && !st.pending);
    // burst seen at exactly the due time: not sent
    st = UnitIdReplayState(); st.enabled = true; st.board_ok = true;
    CHECK(!unitid_replay_tick(st, 45000, true, 45000) && !st.pending);
  }
  // ---- v8.11 -----------------------------------------------------------------------------------------------------------
  {
    // Preset must not match unset (NAN) targets or unset preset values (v8.10 card showed Preset HOME with no targets)
    const float nan = NAN;
    CHECK(!preset_matches(nan, nan, nan, nan));            // the logged bug: NAN == NAN counted as a match
    CHECK(!preset_matches(70, 78, nan, nan));              // targets unset
    CHECK(!preset_matches(nan, nan, 70, 78));              // preset values unset (PresetSettings not received)
    CHECK(!preset_matches(70, nan, 70, 78));
    CHECK(!preset_matches(70, 78, 70, nan));
    CHECK(preset_matches(70, 78, 70, 78));                 // real vector: PresetSettings Home Hsp 70 / Csp 78 (v8.10 log 16:07:44.95)
    CHECK(preset_matches(70, 78, 70.02f, 77.99f));
    CHECK(!preset_matches(70, 78, 71, 76));                // zone 1 live targets 71/76 are not Home
    CHECK(!preset_matches(62, 85, 71, 79));                // Away vs zone 2 71/79

    // SYSOP read budget re-arm (v8.11)
    GetProfileRearm st;
    const int mx = 4;
    CHECK(getprofile_rearm(4, mx, false, false, false, st) == 4);          // nothing happened
    CHECK(getprofile_rearm(4, mx, false, false, true, st) == 3);           // first burst, budget used up -> one extra try
    CHECK(getprofile_rearm(3, mx, false, false, true, st) == 3);           // only once per session
    CHECK(getprofile_rearm(4, mx, false, false, true, st) == 4);           // (used) a second burst does not re-arm again
    CHECK(getprofile_rearm(4, mx, false, true, false, st) == 0);           // UnitID: a fresh budget
    CHECK(getprofile_rearm(4, mx, false, false, true, st) == 3);           // and a new burst gets its one extra try again
    CHECK(getprofile_rearm(2, mx, false, false, true, st) == 2);           // budget not used up -> untouched (and burst_used now set)
    GetProfileRearm st2;
    CHECK(getprofile_rearm(4, mx, true, true, false, st2) == 4);           // mode already live: never re-arm
    CHECK(getprofile_rearm(4, mx, true, false, true, st2) == 4);
    CHECK(getprofile_rearm(1, mx, false, false, true, st2) == 1);          // budget left: untouched, flag stays free
    CHECK(getprofile_rearm(4, mx, false, false, true, st2) == 3);          // later, used up -> extra try
    CHECK(getprofile_rearm(0, 0, false, false, true, st2) == 0);           // max_retries 0 = retries disabled: stay disabled
  }
  // ---- v8.12: zone-mode write (ZoneSettings Put) and setpoint write (SpOverride Put), byte-exact against captured UX360 frames ----
  {
    auto same_frames = [](const std::vector<std::vector<uint8_t>> &enc, const std::vector<RF> &real) {
      if (enc.size() != real.size()) return false;
      for (size_t k = 0; k < enc.size(); k++) {
        if (enc[k].size() != 8 || real[k].size() != 8) return false;
        if (k + 1 == enc.size()) { if (enc[k][0] != real[k][0]) return false; continue; }   // end marker: byte 0 only
        bool after_nul = false;
        for (int b = 0; b < 8; b++) {
          if (k + 2 == enc.size() && b >= 1 && real[k][b - 1] == 0) after_nul = true;       // final frame: stale bytes after NUL
          if (!after_nul && enc[k][b] != real[k][b]) return false;
        }
      }
      return true;
    };
    int n = 0;
    for (const auto &v : zones_off_puts_641()) {
      const int want = v.code == 0 ? ZMODE_OFF : ZMODE_HEAT;  // (2 = heat; code 3 is in real_zones_cool.h)
      const std::string j = zone_mode_put_json(v.zone, want);
      CHECK(j == v.json);
      CHECK(same_frames(encode_json_frames(j, true), v.frames));
      n++;
    }
    CHECK(n == 4);
    // v8.13: COOL -> "3", byte-exact vs the captured cooling Puts (north_v8_12_cool.log 16:54-16:55)
    {
      int nc = 0;
      for (const auto &v : zones_cool_puts_641()) {
        CHECK(v.code == 3);
        const std::string j = zone_mode_put_json(v.zone, ZMODE_COOL);
        CHECK(j == v.json);
        CHECK(same_frames(encode_json_frames(j, true), v.frames));
        nc++;
      }
      CHECK(nc == 2);
    }
    // unverified modes / bad zones: nothing is built (HEAT_COOL = Auto: code never captured)
    CHECK(zone_mode_put_json(2, ZMODE_HEAT_COOL).empty());
    CHECK(zone_mode_put_json(1, ZMODE_UNKNOWN).empty());
    CHECK(zone_mode_put_json(0, ZMODE_OFF).empty());
    CHECK(zone_mode_put_json(7, ZMODE_HEAT).empty());
    CHECK(zone_mode_write_code(ZMODE_OFF) == 0 && zone_mode_write_code(ZMODE_HEAT) == 2 && zone_mode_write_code(ZMODE_COOL) == 3 && zone_mode_write_code(ZMODE_HEAT_COOL) == -1 &&
          zone_mode_write_code(ZMODE_UNKNOWN) == -1);
    // SC360 echoes (0x649) parse to the right zone mode
    for (const auto &v : zones_off_updates_649()) {
      for (int z = 1; z <= 6; z++) { g_zone[z].zone_mode = -1; g_zone[z].zone_mode_ms = 0; }
      CHECK(parse_zone_settings(v.json, 1000));
      CHECK(g_zone[v.zone].zone_mode == v.code);
      CHECK(g_zone[v.zone == 1 ? 2 : 1].zone_mode == -1);
    }
    // setpoint write: UX360 template (Csp before Hsp, HoldType "1", Source "1"), byte-exact vs the captured Put
    {
      const auto &pm = ux360_puts_v12_modeoff();
      const std::string j = sp_override_put_json(2, 79, 71);
      CHECK(j == std::string(pm[0].json));
      CHECK(same_frames(encode_json_frames(j, true), pm[0].frames));
      const auto &p12 = ux360_puts_v12();
      int matched = 0;
      for (const auto &u : p12) {
        if (std::string(u.json).find("SpOverride") == std::string::npos) continue;
        // parse zone, Csp, Hsp from the captured json and rebuild it
        std::string s = u.json;
        size_t pz = s.find("\"Put\":{\"") + 8;
        int zone = s[pz] - '0';
        auto num = [&](const char *k) { size_t p = s.find(k); p = s.find(':', p) + 2; return (float) atoi(s.c_str() + p); };
        const std::string built = sp_override_put_json(zone, num("\"Csp\""), num("\"Hsp\""));
        CHECK(built == s);
        CHECK(same_frames(encode_json_frames(built, true), u.frames));
        matched++;
      }
      CHECK(matched >= 1);
      CHECK(sp_override_put_json(1, NAN, 71).empty());
    }
  }

  // =================================================================================================================
  // v8.13: cooling capture (north_v8_12_cool.log 16:54-16:55): per-zone ZoneMode 0 off / 2 heat / 3 cool, mixed zones
  // =================================================================================================================
  {
    reset_all();
    // the SC360 echoes: reassemble the JSON as logged from the encoder output (+ captured FIN frame) and parse it
    for (const auto &e : zones_cool_updates_649()) {
      const auto enc = encode_json_frames(e.json, true);
      CHECK(enc.size() == 10 && enc[9][0] == 0xD5);
      CHECK(enc[8][0] == e.fin[0] && enc[8][1] == e.fin[1] && enc[8][2] == e.fin[2]);   // FIN frame as captured up to the NUL (the stale byte after it = the mode digit, not reproduced)
      CHECK(e.fin[3] == (uint8_t) ('0' + e.code));
      CHECK(enc[0][0] == 0xC2 && enc[0][4] == 0x33);                                                           // HDR: 51 bytes declared, as captured
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      CHECK(run(r, enc, m) == 1 && m[0] == e.json && r.dropped_count() == 0);
      CHECK(parse_zone_settings(m[0], 1000));
      CHECK(g_zone[e.zone].zone_mode == e.code);
    }
    // timeline of the capture: each echo updates one zone; the cards follow THEIR OWN code whatever the system mode says
    reset_all();
    note_sys_mode_live(ZMODE_HEAT, 1000);                                                                     // SystemOpStatus.B = "A" (heat)
    parse_zone_settings("{\"ZoneSettings\":{\"Update\":{\"1\":{\"ZoneMode\":\"2\"},\"2\":{\"ZoneMode\":\"2\"}}}}", 1001);
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, g_pr.sys_mode) == ZMODE_HEAT);
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, g_pr.sys_mode) == ZMODE_HEAT);
    parse_zone_settings(zones_cool_updates_649()[0].json, 2000);                                               // 16:54:51 zone 1 -> cool, B still "A"
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, g_pr.sys_mode) == ZMODE_COOL);                          // v8.12 showed HEAT here
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, g_pr.sys_mode) == ZMODE_HEAT);
    parse_zone_settings(zones_cool_updates_649()[1].json, 3000);                                               // 16:55:21 zone 2 -> cool
    note_sys_mode_live(ZMODE_COOL, 3100);                                                                      // 16:55:22 B -> "B"
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, g_pr.sys_mode) == ZMODE_COOL);
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, g_pr.sys_mode) == ZMODE_COOL);
    parse_zone_settings(zones_cool_updates_649()[2].json, 4000);                                               // 16:55:34 zone 1 -> heat (zone 2 still cool)
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, g_pr.sys_mode) == ZMODE_HEAT);                          // mixed: B is still "B" for 1 s, the card does not wait
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, g_pr.sys_mode) == ZMODE_COOL);
    note_sys_mode_live(ZMODE_HEAT, 4100);                                                                      // 16:55:35 B -> "A" (mixed = heat)
    CHECK(resolve_zone_mode(g_zone[1].zone_mode, true, g_pr.sys_mode) == ZMODE_HEAT);
    CHECK(resolve_zone_mode(g_zone[2].zone_mode, true, g_pr.sys_mode) == ZMODE_COOL);                          // still COOL although the system says heat
    // saved state round trip with a cool zone (zone_mode is stored as the wire digit) and restore on the next boot
    SavedState snap = build_snapshot(SavedState(), false, 1800000000u);
    CHECK(snap.zone_mode[1] == 2 && snap.zone_mode[2] == 3 && snap.sys_mode == ZMODE_HEAT);
    CHECK(saved_state_valid(snap) && state_has_data(snap));
    reset_all();
    seed_state(snap);
    CHECK(g_zone[2].zone_mode == 3 && g_zone[2].zone_mode_str == "3" && g_zone[1].zone_mode_str == "2");
    CHECK(resolve_zone_mode_inferred(g_zone[2].zone_mode, true, g_pr.sys_mode, -1) == ZMODE_COOL);
    CHECK(resolve_zone_mode_inferred(g_zone[1].zone_mode, true, g_pr.sys_mode, -1) == ZMODE_HEAT);
    // an unmapped code (Auto?, never captured) is accepted by the saved state and follows the system mode
    snap.zone_mode[1] = 1;
    CHECK(saved_state_valid(snap));
    CHECK(resolve_zone_mode(1, true, ZMODE_COOL) == ZMODE_COOL && resolve_zone_mode(1, false, -1) == ZMODE_UNKNOWN);
    // HA mode -> ZoneMode write code, all three verified codes (writes themselves stay blocked by the TX gate)
    CHECK(zone_mode_put_json(1, ZMODE_COOL) == zones_cool_puts_641()[0].json);
    CHECK(zone_mode_put_json(2, ZMODE_COOL) == zones_cool_puts_641()[1].json);
    CHECK(zone_mode_put_json(1, ZMODE_HEAT_COOL).empty());
  }

  // =================================================================================================================
  // v8.14: per-zone call from ZoneStatus.N.HcStatus (logs north_modeoff / north_v8_12_cool / north_zones_off)
  // =================================================================================================================
  {
    CHECK(zone_call_from_hcstatus("3") == 1);
    for (const char *c : {"0", "1", "4", "9", "C"}) CHECK(zone_call_from_hcstatus(c) == 0);
    CHECK(zone_call_from_hcstatus("") == -1 && zone_call_from_hcstatus("2") == -1 && zone_call_from_hcstatus("X") == -1);
    // same lookup as the 0x649 handler in stamplc-base.yaml (ZoneStatus -> zone object -> HcStatus)
    auto parse_zone_status = [&](const std::string &j, uint32_t) {
      int n = 0;
      size_t s, e;
      if (!jsection(j, "ZoneStatus", s, e)) return 0;
      junwrap(j, s, e);
      for (int z = 1; z <= 6; z++) {
        char key[2] = {(char) ('0' + z), 0};
        size_t zs, ze;
        if (!jsection(j, key, s, e + 1, zs, ze)) continue;
        std::string v;
        if (jstr(j, zs, ze, "HcStatus", v)) { g_zone[z].hc_status = v; n++; }
      }
      return n;
    };
    // real messages: 14:33:23 burst (system HP Stage 1): North "1" (not calling), Bedrooms "3" (calling); 14:34:05 North "3"
    reset_all();
    CHECK(parse_zone_status(R"J({"ZoneStatus":{"Update":{"1":{"Csp":"76","Hsp":"71","HcStatus":"1","HoldText":"","E":"0","F":"B","G":"","H":"-99.00"},"2":{"Csp":"79","Hsp":"71","HcStatus":"3","HoldText":"","E":"100","F":"A","G":"89","H":"72.00"}}}})J", 1000) >= 2);
    CHECK(zone_call_from_hcstatus(g_zone[1].hc_status) == 0 && zone_call_from_hcstatus(g_zone[2].hc_status) == 1);
    CHECK(parse_zone_status(R"J({"ZoneStatus":{"Update":{"1":{"HcStatus":"3"}}}})J", 2000) >= 1);
    CHECK(zone_call_from_hcstatus(g_zone[1].hc_status) == 1 && zone_call_from_hcstatus(g_zone[2].hc_status) == 1);
    // 16:53:53: North satisfied while Bedrooms still heats
    CHECK(parse_zone_status(R"J({"ZoneStatus":{"Update":{"1":{"HcStatus":"C"}}}})J", 3000) >= 1);
    CHECK(zone_call_from_hcstatus(g_zone[1].hc_status) == 0 && zone_call_from_hcstatus(g_zone[2].hc_status) == 1);
  }

  // =================================================================================================================
  // v8.15: last-known zone temperatures (North v8.14 flash 2: no burst after the restart -> Bedrooms card had no temperature)
  // =================================================================================================================
  {
    // the real ZoneStatus burst of north_v8_14_flash1.log (17:51:20): zone 2 H = 71.00, zone 1 / 3-6 H = -99.00, both zones HcStatus "1"
    const std::string burst = R"J({"ZoneStatus":{"Update":{"1":{"Csp":"76","Hsp":"71","HcStatus":"1","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"2":{"Csp":"79","Hsp":"71","HcStatus":"1","HoldText":"","E":"59","F":"A","G":"89","H":"71.00"},"3":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"4":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"5":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"6":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"}}}})J";
    auto apply_h = [&](const std::string &j) {   // same lookup as the 0x649 handler: H of zones 2-6 when plausible
      size_t s, e;
      if (!jsection(j, "ZoneStatus", s, e)) return false;
      junwrap(j, s, e);
      for (int z = 1; z <= 6; z++) {
        char key[2] = {(char) ('0' + z), 0};
        size_t zs, ze;
        if (!jsection(j, key, s, e + 1, zs, ze)) continue;
        const float h = jnum(j, zs, ze, "H");
        if (z >= 2 && h > 40 && h < 110) g_zone[z].temp_f = h;
        std::string v;
        if (jstr(j, zs, ze, "HcStatus", v)) g_zone[z].hc_status = v;
      }
      return true;
    };
    reset_all();
    g_temp_restore = TempRestore();
    g_temps_stored = SavedTemps(); g_temps_stored_valid = false; g_temp_gate = TempGate();
    CHECK(apply_h(burst));
    CHECK(g_zone[2].temp_f == 71.0f && std::isnan(g_zone[1].temp_f) && std::isnan(g_zone[3].temp_f));
    CHECK(zone_call_from_hcstatus(g_zone[1].hc_status) == 0 && zone_call_from_hcstatus(g_zone[2].hc_status) == 0);   // both idle: the cards' Idle was right
    // snapshot + gate: not before the settle time, not without a valid clock, then one write
    const uint32_t T0 = 1800000000u;
    SavedTemps t1 = build_temps(g_temps_stored, g_temps_stored_valid, T0);
    CHECK(t1.magic == SAVED_TEMPS_MAGIC && t1.tenths[2] == 710 && t1.tenths[1] == 0 && t1.tenths[3] == 0 && saved_temps_valid(t1));
    CHECK(!g_temp_gate.tick(t1, g_temps_stored, false, 20000, T0, 120000, 3600000, 10800000, 10));          // just got a live value
    CHECK(!g_temp_gate.tick(t1, g_temps_stored, false, 100000, T0, 120000, 3600000, 10800000, 10));         // still settling
    CHECK(!g_temp_gate.tick(t1, g_temps_stored, false, 150000, 0, 120000, 3600000, 10800000, 10));          // clock not valid -> never
    CHECK(g_temp_gate.tick(t1, g_temps_stored, false, 150000, T0, 120000, 3600000, 10800000, 10));
    g_temps_stored = t1; g_temps_stored_valid = true; g_temp_gate.saved(150000);
    // nothing changed -> no write; 0.5 F -> no write; 1 F -> write only after the minimum interval; refresh after 3 h
    CHECK(!g_temp_gate.tick(build_temps(g_temps_stored, true, T0 + 60), g_temps_stored, true, 210000, T0 + 60, 120000, 3600000, 10800000, 10));
    g_zone[2].temp_f = 71.5f;
    CHECK(!g_temp_gate.tick(build_temps(g_temps_stored, true, T0 + 120), g_temps_stored, true, 270000, T0 + 120, 120000, 3600000, 10800000, 10));
    g_zone[2].temp_f = 72.0f;
    CHECK(!g_temp_gate.tick(build_temps(g_temps_stored, true, T0 + 180), g_temps_stored, true, 330000, T0 + 180, 120000, 3600000, 10800000, 10));   // < 1 h since the last write
    CHECK(g_temp_gate.tick(build_temps(g_temps_stored, true, T0 + 3700), g_temps_stored, true, 3800000, T0 + 3700, 120000, 3600000, 10800000, 10));
    g_zone[2].temp_f = 71.0f;                                                                                // back to the stored value
    CHECK(!g_temp_gate.tick(build_temps(g_temps_stored, true, T0 + 7000), g_temps_stored, true, 7100000, T0 + 7000, 120000, 3600000, 10800000, 10));
    CHECK(g_temp_gate.tick(build_temps(g_temps_stored, true, T0 + 11000), g_temps_stored, true, 11100000, T0 + 11000, 120000, 3600000, 10800000, 10));  // refresh (3 h)
    // the next boot: no burst yet, the card gets the restored value; live data replaces it; staleness limit; clock rules
    SavedTemps rec = t1;
    CHECK(saved_temps_valid(rec));
    reset_all();
    g_temp_restore = TempRestore();
    seed_temps(rec);
    CHECK(std::isnan(g_zone[2].temp_f));                                                                     // the sensor entity stays live-only
    bool r = false;
    const uint32_t MAXAGE = 12 * 3600u;
    CHECK(card_temperature(2, T0 + 600, MAXAGE, &r) == 71.0f && r);                                          // 10 min old
    CHECK(card_temperature(2, T0 + MAXAGE, MAXAGE, &r) == 71.0f && r);
    CHECK(std::isnan(card_temperature(2, T0 + MAXAGE + 1, MAXAGE, &r)) && !r);                               // too old -> NaN, not a stale value
    CHECK(std::isnan(card_temperature(2, 0, MAXAGE, &r)) && !r);                                              // clock not valid now
    CHECK(std::isnan(card_temperature(2, T0 - 5, MAXAGE, &r)) && !r);                                         // clock went backwards
    CHECK(std::isnan(card_temperature(1, T0 + 600, MAXAGE, &r)) && !r);                                      // zone 1 was unknown in the record
    CHECK(std::isnan(card_temperature(0, T0 + 600, MAXAGE)) && std::isnan(card_temperature(7, T0 + 600, MAXAGE)));
    CHECK(count_restored_temps(T0 + 600, MAXAGE) == 1 && count_restored_temps(T0 + MAXAGE + 5, MAXAGE) == 0);
    g_zone[2].temp_f = 72.0f;                                                                                // live wins at once
    CHECK(card_temperature(2, T0 + 600, MAXAGE, &r) == 72.0f && !r);
    CHECK(count_restored_temps(T0 + 600, MAXAGE) == 0);
    // record with no epoch is never used; corrupt records are rejected
    SavedTemps noep = t1; noep.saved_epoch = 0;
    g_temp_restore = TempRestore(); seed_temps(noep); g_zone[2].temp_f = NAN;
    CHECK(std::isnan(card_temperature(2, T0 + 600, MAXAGE, &r)) && !r);
    SavedTemps bad = t1; bad.tenths[2] = 5; CHECK(!saved_temps_valid(bad));
    bad = t1; bad.magic = 0; CHECK(!saved_temps_valid(bad));
    bad = t1; bad.tenths[3] = 2000; CHECK(!saved_temps_valid(bad));
    // SpOverride of the burst after the schedule was turned off: HoldType "1" / Source "1" for the two zones in use (unchanged vs 14:33)
    const std::string spo = R"J({"SpOverride":{"Update":{"1":{"Csp":"76","Hsp":"71","Source":"1","HoldType":"1"},"2":{"Csp":"79","Hsp":"71","Source":"1","HoldType":"1"},"3":{"Csp":"75","Hsp":"70","Source":"1","HoldType":"0"}}}})J";
    CHECK(spo.find("\"HoldType\":\"1\"") != std::string::npos);
    CHECK(sp_override_put_json(2, 79, 71).find("\"HoldType\":\"1\",\"Source\":\"1\"") != std::string::npos);
  }

  // =================================================================================================================
  // v8.15: North log north_v8_15_setpoints.log (18:18:53-18:19:22): UX360 SpOverride Puts with scheduling off
  // =================================================================================================================
  {
    int n = 0;
    for (const auto &v : v815_spoverride_puts_641()) {
      const std::string j = sp_override_put_json(v.zone, (float) v.csp, (float) v.hsp);
      CHECK(j == v.json);
      const auto enc = encode_json_frames(j, true);
      CHECK(enc.size() == 14);                                       // HDR + 11 data + FIN + END
      CHECK(enc[0][4] == 0x51 && enc[0][5] == 0x00);                  // declared length 81 (80 chars + NUL), as captured
      CHECK(same_frames_v815(enc, v.frames));                              // byte-exact, stale bytes after NUL / in the end marker ignored
      CHECK((enc[12][0] & 0x80) && enc[12][4] == 0x00);               // final frame 0x8C with the NUL
      CHECK(enc[13][0] == 0xCD);                                      // end marker C1 + 4*(7-4)
      CanJsonReassembler r("t");
      std::vector<std::string> m;
      CHECK(run(r, enc, m) == 1 && m[0] == j && r.dropped_count() == 0);
      n++;
    }
    CHECK(n == 4);
  }

  // =================================================================================================================
  // v8.15a: readable zone status from HcStatus (North logs; "C" = probably "Relieving air" on the UX360)
  // =================================================================================================================
  {
    CHECK(zone_status_from_hcstatus("3") == ZSTAT_CALLING && zone_status_text("3") == "calling");
    CHECK(zone_status_from_hcstatus("C") == ZSTAT_RELIEF && zone_status_text("C") == "relieving air");
    CHECK(zone_status_from_hcstatus("1") == ZSTAT_IDLE && zone_status_text("1") == "idle");
    CHECK(zone_status_from_hcstatus("4") == ZSTAT_CYCLE_END && zone_status_from_hcstatus("0") == ZSTAT_ZONE_OFF &&
          zone_status_from_hcstatus("9") == ZSTAT_STARTUP);
    CHECK(zone_status_from_hcstatus("") == ZSTAT_UNKNOWN && zone_status_text("") == "unknown");
    CHECK(zone_status_text("7") == "unknown (code 7)");
    // v8.18: HcStatus "6" is auxiliary heat and counts as calling, like "3".
    CHECK(zone_status_text("6") == "auxiliary heat");
    CHECK(zone_status_from_hcstatus("6") == ZSTAT_CALLING);
    CHECK(zone_call_from_hcstatus("6") == 1);
    CHECK(zone_call_from_hcstatus("3") == 1);
    for (const char *c : {"0", "1", "4", "9", "C"}) CHECK(zone_call_from_hcstatus(c) == 0);
    CHECK(zone_status_text("3") == "calling");
    CHECK(zone_status_text("1") == "idle");
    CHECK(zone_status_text("4") == "end of cycle");
    CHECK(zone_status_text("0") == "zone off");
    CHECK(zone_status_text("9") == "starting up");
    CHECK(zone_status_text("C") == "relieving air");
    // v8.17e: HcStatus "A" is a display-only change.
    CHECK(zone_status_text("A") == "waiting to start");
    CHECK(zone_call_from_hcstatus("A") == -1);
    // the action rule is unchanged: "C" is not calling -> the card shows idle (never heating)
    CHECK(zone_call_from_hcstatus("C") == 0 && zone_call_from_hcstatus("3") == 1);
    // real messages: 12/9 14:33:23 burst (system heating "HP Stage 1"): North "1", Bedrooms "3"; 14:33:26 North "C", E 26 %
    CHECK(zone_status_text("C") == "relieving air");
  }

  // =================================================================================================================
  // v8.16: "Request Full Status (experimental)" probe. Real answer to the UX360's RemoveProfile+GetProfile ZONESTATE/SYSOP
  // (logs/north_v8_12_cool.log 16:49:43-16:49:45 CST).
  // =================================================================================================================
  {
    const std::string ZS = R"J({"ZoneStatus":{"Update":{"1":{"Csp":"76","Hsp":"71","HcStatus":"3","HoldText":"","E":"100","F":"B","G":"","H":"72.00"},"2":{"Csp":"79","Hsp":"71","HcStatus":"3","HoldText":"","E":"47","F":"A","G":"89","H":"71.00"},"3":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"4":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"5":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"},"6":{"Csp":"85","Hsp":"62","HcStatus":"0","HoldText":"","E":"100","F":"B","G":"","H":"-99.00"}}}})J";
    const std::string ZSET = R"J({"ZoneSettings":{"Update":{"1":{"ZoneMode":"2","A":"B"},"2":{"ZoneMode":"2","A":"B"},"3":{"ZoneMode":"0","A":"B"},"4":{"ZoneMode":"0","A":"B"},"5":{"ZoneMode":"0","A":"B"},"6":{"ZoneMode":"0","A":"B"}}}})J";
    const std::string SOP = R"J({"SystemOpStatus":{"Update":{"A":"A","B":"A","C":"HP Stage 1","D":"6","E":"44.00","F":"TA_INV_HI"}}})J";
    ZoneData z1{};
    // option names round-trip, unknown -> -1
    for (int i = 0; i < PROBE_COUNT; i++) CHECK(probe_index(probe_option_name(i)) == i);
    CHECK(probe_index("nope") == -1);
    // message lists: Removes first, then Gets (UX360 order); exact JSON
    std::string why;
    auto m = probe_messages(PROBE_ZONESTATE_REFRESH, z1, &why);
    CHECK(m.size() == 2 && m[0] == R"J({"RemoveProfile":"ZONESTATE"})J" && m[1] == R"J({"GetProfile":"ZONESTATE"})J");
    m = probe_messages(PROBE_ZONE_SYSOP_REFRESH, z1, &why);
    CHECK(m.size() == 4 && m[0] == R"J({"RemoveProfile":"ZONESTATE"})J" && m[1] == R"J({"RemoveProfile":"SYSOP"})J" &&
          m[2] == R"J({"GetProfile":"ZONESTATE"})J" && m[3] == R"J({"GetProfile":"SYSOP"})J");
    m = probe_messages(PROBE_SYSOP_REFRESH, z1, &why);
    CHECK(m.size() == 2 && m[0] == R"J({"RemoveProfile":"SYSOP"})J" && m[1] == R"J({"GetProfile":"SYSOP"})J");
    m = probe_messages(PROBE_GETPROFILE_ZONESTATE, z1, &why);
    CHECK(m.size() == 1 && m[0] == R"J({"GetProfile":"ZONESTATE"})J");
    // the RemoveProfile frames are the same framing as the captured UX360 RemoveProfile (header length = json + NUL)
    {
      const auto enc = encode_json_frames(R"J({"RemoveProfile":"ZONESTATE"})J", true);
      CHECK(enc[0][0] == 0xC2 && enc[0][4] == 30 && enc[0][5] == 0);  // 29 chars + NUL
      CanJsonReassembler r("t");
      std::vector<std::string> mm;
      CHECK(run(r, enc, mm) == 1 && mm[0] == R"J({"RemoveProfile":"ZONESTATE"})J");
    }
    // byte-exact vs the UX360's own RemoveProfile frames (north_v8_12_cool.log 16:49:29.371 / .420), stale bytes ignored
    {
      const std::vector<std::vector<uint8_t>> UX_RM_ZONE = {{0xC2,0x0A,0x30,0x00,0x1E,0x00,0x00,0x00},{0x01,0x7B,0x22,0x52,0x65,0x6D,0x6F,0x76},
        {0x02,0x65,0x50,0x72,0x6F,0x66,0x69,0x6C},{0x03,0x65,0x22,0x3A,0x22,0x5A,0x4F,0x4E},{0x04,0x45,0x53,0x54,0x41,0x54,0x45,0x22},
        {0x85,0x7D,0x00,0x54,0x41,0x54,0x45,0x22},{0xD5,0x00,0x00,0x00,0x00,0x00,0x00,0x00}};
      const std::vector<std::vector<uint8_t>> UX_RM_SYSOP = {{0xC2,0x0A,0x30,0x00,0x1A,0x00,0x00,0x00},{0x01,0x7B,0x22,0x52,0x65,0x6D,0x6F,0x76},
        {0x02,0x65,0x50,0x72,0x6F,0x66,0x69,0x6C},{0x03,0x65,0x22,0x3A,0x22,0x53,0x59,0x53},{0x84,0x4F,0x50,0x22,0x7D,0x00,0x59,0x53},
        {0xC9,0x00,0x00,0x00,0x00,0x00,0x00,0x00}};
      CHECK(same_frames_v815(encode_json_frames(remove_profile_json("ZONESTATE"), true), UX_RM_ZONE));
      CHECK(same_frames_v815(encode_json_frames(remove_profile_json("SYSOP"), true), UX_RM_SYSOP));
    }
    // no-op Put: refused without LIVE zone-1 setpoints (restored ones could be stale -> a real change)
    why.clear();
    z1.hsp_f = 71; z1.csp_f = 76; z1.setpoint_ms = 0;
    CHECK(probe_messages(PROBE_NOOP_PUT_ZONE1, z1, &why).empty() && why.find("not seen live") != std::string::npos);
    z1.setpoint_ms = 1234;
    m = probe_messages(PROBE_NOOP_PUT_ZONE1, z1, &why);
    CHECK(m.size() == 1 && m[0] == R"J({"SpOverride":{"Put":{"1":{"Csp":"76","Hsp":"71","HoldType":"1","Source":"1"}}}})J");
    // press gate: both flags, candidate, rate limit 30 s
    ProbeState st;
    CHECK(probe_press_check(st, 1000, false, true, 0, 30000, why) == 1);
    CHECK(probe_press_check(st, 1000, true, false, 0, 30000, why) == 2);
    CHECK(probe_press_check(st, 1000, true, true, -1, 30000, why) == 3);
    CHECK(probe_press_check(st, 1000, true, true, 0, 30000, why) == 0);
    probe_start(st, PROBE_ZONESTATE_REFRESH, 1000);
    CHECK(probe_press_check(st, 2000, true, true, 0, 30000, why) == 4);  // still watching
    // the real answer: ZoneSettings (all zones) then ZoneStatus (all zones) -> ANSWERED after the 3 s settle
    probe_note_649(st, ZSET);
    probe_note_649(st, ZS);
    CHECK(st.full_zone_settings && st.full_zone_status && probe_expected_seen(st));
    CHECK(probe_tick(st, 2500, 6000) == 0);   // settle
    CHECK(probe_tick(st, 4100, 6000) == 2 && !st.active);
    CHECK(st.result.find("ANSWERED") != std::string::npos && st.result.find("ZoneStatus(596)") != std::string::npos);
    CHECK(probe_press_check(st, 20000, true, true, 0, 30000, why) == 5 && why.find("rate limit") == 0);
    CHECK(probe_press_check(st, 31001, true, true, 0, 30000, why) == 0);
    // the full ZoneStatus carries what the cards miss: setpoints, HcStatus and zone 2 temperature
    for (auto &z : g_zone) z = ZoneData{};
    CHECK(parse_zone_setpoints(ZS, 5000) >= 4);
    CHECK(g_zone[2].hsp_f == 71 && g_zone[2].csp_f == 79 && g_zone[1].hsp_f == 71 && g_zone[1].csp_f == 76);
    {
      size_t s, e, zs, ze;
      CHECK(jsection(ZS, "ZoneStatus", s, e));
      junwrap(ZS, s, e);
      CHECK(jsection(ZS, "2", s, e + 1, zs, ze) && jnum(ZS, zs, ze, "H") == 71.0f);
    }
    // ZONE+SYSOP: needs both; SystemOpStatus with B arrives after ZoneStatus
    probe_start(st, PROBE_ZONE_SYSOP_REFRESH, 40000);
    probe_note_649(st, ZSET);
    probe_note_649(st, ZS);
    CHECK(!probe_expected_seen(st));
    probe_note_649(st, SOP);
    CHECK(st.sysop_mode && probe_expected_seen(st));
    // no answer: refresh candidate re-sends the GetProfile ONCE after the window, then gives up after a second window
    probe_start(st, PROBE_ZONESTATE_REFRESH, 100000);
    probe_note_649(st, R"J({"ZoneStatus":{"Update":{"2":{"E":"52"}}}})J");  // a partial update is not the full answer
    CHECK(!st.full_zone_status);
    CHECK(probe_tick(st, 105000, 6000) == 0);
    CHECK(probe_tick(st, 106000, 6000) == 1 && st.get_resent);
    CHECK(probe_tick(st, 110000, 6000) == 0);
    CHECK(probe_tick(st, 112000, 6000) == 2);
    CHECK(st.result.find("no expected answer") != std::string::npos && st.result.find("re-sent") != std::string::npos);
    // control candidate (GetProfile only) and the no-op Put never re-send
    probe_start(st, PROBE_GETPROFILE_ZONESTATE, 200000);
    CHECK(probe_tick(st, 206000, 6000) == 2 && !st.get_resent);
    probe_start(st, PROBE_NOOP_PUT_ZONE1, 300000);
    probe_note_649(st, R"J({"ZoneStatus":{"Update":{"1":{"Hsp":"72"}}}})J");
    CHECK(st.sp_echo && probe_tick(st, 303000, 6000) == 2 && st.result.find("ANSWERED") != std::string::npos);
    // placeholder temperature (opt-in): heat -> Hsp, cool -> Csp, other -> midpoint, unknown -> NAN
    CHECK(placeholder_temperature(ZMODE_HEAT, 71, 79) == 71 && placeholder_temperature(ZMODE_COOL, 71, 79) == 79);
    CHECK(placeholder_temperature(ZMODE_UNKNOWN, 71, 79) == 75 && std::isnan(placeholder_temperature(ZMODE_HEAT, NAN, NAN)));
    for (auto &z : g_zone) z = ZoneData{};
  }

  // =================================================================================================================
  // v8.16a / v8.17g: automatic status probe once per boot
  // =================================================================================================================
  {
    ProbeBootState b;
    // disabled -> done, never sends
    CHECK(!probe_boot_tick(b, 60000, false, true, 20000, true, false, false, 0, false, 30000, 10000) && b.done);
    // enabled, before after_ms -> wait
    b = ProbeBootState{};
    CHECK(!probe_boot_tick(b, 40000, true, true, 20000, true, false, false, 0, false, 30000, 10000) && !b.done);
    CHECK(!probe_boot_tick(b, 49999, true, true, 20000, true, false, false, 0, false, 30000, 10000) && !b.done);
    // due at 30 s after the boot request
    CHECK(probe_boot_tick(b, 50000, true, true, 20000, true, false, false, 0, false, 30000, 10000));
    CHECK(b.done && !probe_boot_tick(b, 90000, true, true, 20000, true, false, false, 0, false, 30000, 10000));  // once
    // zone state already live -> not needed
    b = ProbeBootState{};
    CHECK(!probe_boot_tick(b, 90000, true, true, 20000, true, true, false, 0, false, 30000, 10000) && b.done);
    // UX360 announced itself 5 s ago -> wait (its dump may follow)
    b = ProbeBootState{};
    CHECK(!probe_boot_tick(b, 90000, true, true, 20000, true, false, false, 85000, true, 30000, 10000) && !b.done);
    CHECK(probe_boot_tick(b, 96000, true, true, 20000, true, false, false, 85000, true, 30000, 10000));
    // no CAN traffic -> skip
    b = ProbeBootState{};
    CHECK(!probe_boot_tick(b, 90000, true, true, 20000, false, false, false, 0, false, 30000, 10000) && b.done);
    // boot request not sent yet -> wait
    b = ProbeBootState{};
    CHECK(!probe_boot_tick(b, 90000, true, false, 0, true, false, false, 0, false, 30000, 10000) && !b.done);
    // zone_state_live: restored-only values are not live
    for (auto &z : g_zone) z = ZoneData{};
    g_zone[2].hsp_f = 71; g_zone[2].zone_mode = 2;
    CHECK(!zone_state_live(2) && !zone_state_live(3));
    g_zone[3].setpoint_ms = 5;
    CHECK(!zone_state_live(2) && zone_state_live(3));   // South counts zone 3, North does not
    for (auto &z : g_zone) z = ZoneData{};
  }
  {  // v8.17g: refresh when either live zone state or live SystemOpStatus is missing, after fallback
    const PersistRuntime saved_pr = g_pr;
    for (int n : {2, 3}) {
      for (auto &z : g_zone) z = ZoneData{};
      g_pr.sys_mode_live = false;
      CHECK(!probe_boot_state_live(n));                       // neither
      g_pr.sys_mode_live = true;
      CHECK(!probe_boot_state_live(n));                       // SystemOpStatus only
      ProbeBootState b;
      CHECK(probe_boot_tick(b, 110000, true, true, 20000, true, probe_boot_state_live(n), false, 0, false, 30000, 10000, true));
      CHECK(b.sent);

      g_pr.sys_mode_live = false;
      g_zone[1].zone_mode_ms = 1000;
      CHECK(!probe_boot_state_live(n));                       // zone state only
      b = ProbeBootState{};
      CHECK(!probe_boot_tick(b, 110000, true, true, 20000, true, probe_boot_state_live(n), false, 0, false, 30000, 10000, false));
      CHECK(!b.done && !b.sent);                              // fallback still running
      CHECK(!probe_boot_tick(b, 111000, true, true, 20000, true, probe_boot_state_live(n), true, 0, false, 30000, 10000, true));
      CHECK(!b.done);                                         // another probe active
      CHECK(probe_boot_tick(b, 112000, true, true, 20000, true, probe_boot_state_live(n), false, 0, false, 30000, 10000, true));
      CHECK(!probe_boot_tick(b, 200000, true, true, 20000, true, false, false, 0, false, 30000, 10000, true));  // once

      g_pr.sys_mode_live = true;
      CHECK(probe_boot_state_live(n));                        // both live
      b = ProbeBootState{};
      CHECK(!probe_boot_tick(b, 50000, true, true, 20000, true, probe_boot_state_live(n), false, 0, false, 30000, 10000, false));
      CHECK(b.done && !b.sent);
      g_pr.sys_mode_live = false;                             // later bus loss does not re-arm the boot refresh
      CHECK(!probe_boot_tick(b, 200000, true, true, 20000, true, probe_boot_state_live(n), false, 0, false, 30000, 10000, true));
    }
    FallbackState f;
    CHECK(probe_boot_fallback_done(f, 50000, false, true, 4, 4, 15000));   // fallback disabled
    CHECK(!probe_boot_fallback_done(f, 50000, true, true, 4, 4, 15000));
    f.sent = 3; f.last_send_ms = 80000; f.judged = true;
    CHECK(!probe_boot_fallback_done(f, 300000, true, true, 4, 4, 15000));
    f.sent = 4; f.last_send_ms = 95000; f.judged = false;
    CHECK(!probe_boot_fallback_done(f, 96000, true, true, 4, 4, 15000));
    f.judged = true;
    CHECK(!probe_boot_fallback_done(f, 109999, true, true, 4, 4, 15000));
    CHECK(probe_boot_fallback_done(f, 110000, true, true, 4, 4, 15000));
    f.judged = false;
    CHECK(!probe_boot_fallback_done(f, 110000, true, true, 4, 4, 15000));
    f.judged = true;
    CHECK(probe_boot_fallback_done(f, 110000, true, true, 8, 4, 15000));   // profile list exhausted
    f.sent = 1;
    CHECK(probe_boot_fallback_done(f, 110000, true, false, 4, 4, 15000));  // fallback stopped, state arrived

    auto m = probe_messages(PROBE_ZONE_SYSOP_REFRESH, g_zone[1]);
    const std::vector<std::string> want = {"{\"RemoveProfile\":\"ZONESTATE\"}", "{\"RemoveProfile\":\"SYSOP\"}",
                                           "{\"GetProfile\":\"ZONESTATE\"}", "{\"GetProfile\":\"SYSOP\"}"};
    CHECK(m == want);

    for (auto &z : g_zone) z = ZoneData{};
    g_pr = saved_pr;
  }
  {  // v8.16c: SystemOpStatus.B = mode, A = activity; unknown codes are safe
    CHECK(sysop_mode_from_code("A") == ZMODE_HEAT);
    CHECK(sysop_mode_from_code("B") == ZMODE_COOL);
    CHECK(sysop_mode_from_code("C") == ZMODE_OFF);
    CHECK(sysop_mode_from_code("D") == ZMODE_UNKNOWN);
    CHECK(sysop_mode_from_code("") == ZMODE_UNKNOWN);
    CHECK(sysop_mode_text("A") == "heat" && sysop_mode_text("B") == "cool" && sysop_mode_text("C") == "off");
    CHECK(sysop_mode_text("D") == "unknown (code D)");
    CHECK(sysop_mode_text("") == "unknown (code )");
    CHECK(sysop_activity_text("A") == "running" && sysop_activity_text("D") == "idle");
    CHECK(sysop_activity_text("E") == "ending cycle" && sysop_activity_text("C") == "system off" && sysop_activity_text("I") == "starting up");
    CHECK(zone_status_text("C") == "relieving air");
  }
  {  // v8.17: ActiveAlarms parser, real messages from the logs
    // 1. the example from the brief (v7.log 11:02:50, South SC360)
    {
      AlarmMsg m;
      CHECK(parse_active_alarms("{\"ActiveAlarms\":{\"Update\":{\"1796835762.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796835762\",\"Level\":\"2\",\"B\":\"1\"},\"1796835762.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796835762\",\"Level\":\"2\",\"B\":\"1\"}}}}", m));
      CHECK(m.update && !m.deleted && !m.empty_update && m.entries.size() == 2);
      CHECK(m.entries[0].key == "1796835762.000" && m.entries[0].id == "SOP 004.00" && m.entries[0].origin == "SERIAL0001");
      CHECK(m.entries[0].reported == 1796835762u && m.entries[0].level == 2 && m.entries[0].b == "1");
      CHECK(m.entries[1].key == "1796835762.001" && m.entries[1].id == "SOP 004.02");
      CHECK(alarm_text(m.entries[1]) == "SOP 004.02 L2");
      CHECK(iso_utc_from_epoch(m.entries[0].reported) == "2026-12-09T17:02:42+00:00");   // 11:02:42 CST
      CHECK(iso_utc_from_epoch(0).empty());
    }
    // 2. every real Update in the logs: two alarms SOP 004.00 + SOP 004.02, level 2, B = 1, serial = UX360 serial, key = Reported.index
    {
      int events = 0, empty = 0;
      for (const auto &r : REAL_ALARM_UPDATES) {
        AlarmMsg m;
        CHECK(parse_active_alarms(r.json, m));
        if (m.empty_update) { CHECK(m.entries.empty() && !m.update && !m.deleted); empty++; continue; }
        CHECK(m.update && !m.deleted && m.entries.size() == 2);
        CHECK(m.entries[0].id == "SOP 004.00" && m.entries[1].id == "SOP 004.02");
        for (int i = 0; i < 2; i++) {
          const auto &a = m.entries[i];
          CHECK(a.level == 2 && a.b == "1" && a.reported > 1796000000u);
          CHECK(a.origin == "SERIAL0001" || a.origin == "SERIAL0002");   // South / North
          char key[32];
          snprintf(key, sizeof(key), "%u.%03d", (unsigned) a.reported, i);
          CHECK(a.key == key);
        }
        CHECK(m.entries[0].reported == m.entries[1].reported && m.entries[0].origin == m.entries[1].origin);
        events++;
      }
      CHECK(events == 11 && empty == 1);
    }
    // 3. every real Deleted message names exactly the two keys of the update before it
    {
      int n = 0;
      for (const auto &r : REAL_ALARM_DELETES) {
        AlarmMsg m;
        CHECK(parse_active_alarms(r.json, m));
        CHECK(m.deleted && !m.update && m.entries.empty() && m.deleted_keys.size() == 2);
        CHECK(m.deleted_keys[0].size() == 14 && m.deleted_keys[0].substr(10) == ".000" && m.deleted_keys[1].substr(10) == ".001");
        CHECK(m.deleted_keys[0].substr(0, 10) == m.deleted_keys[1].substr(0, 10));
        n++;
      }
      CHECK(n == 9);
    }
    // 4. tracker with a real pair (v8_3.log 12:11:49 Update, 12:12:00 Deleted): count, last alarm, active -> cleared
    {
      AlarmTracker t;
      const uint32_t W = 60u * 60000u;
      CHECK(!t.active(1000, W, false) && !t.active(1000, W, true));            // nothing yet
      AlarmMsg u, d;
      const char *uj = nullptr, *dj = nullptr;
      for (const auto &r : REAL_ALARM_UPDATES) if (std::string(r.log) == "v8_3.log") uj = r.json;
      for (const auto &r : REAL_ALARM_DELETES) if (std::string(r.log) == "v8_3.log") dj = r.json;
      CHECK(uj && dj && parse_active_alarms(uj, u) && parse_active_alarms(dj, d));
      CHECK(t.on_message(u, 20000));
      CHECK(t.count == 2 && t.messages == 1 && t.last_text == "SOP 004.02 L2" && t.last_origin == "SERIAL0001");
      CHECK(t.last_level == 2 && t.last_reported == 1796839905u && t.open_keys.size() == 2);
      CHECK(t.active(20000, W, false) && t.active(25000, W, false));
      CHECK(t.on_message(d, 31000));
      CHECK(t.open_keys.empty() && t.cleared_msgs == 1 && t.count == 2);          // the count does not drop on a clear
      CHECK(!t.active(32000, W, false));                                           // cleared -> off (default mode)
      CHECK(t.active(32000, W, true));                                             // window mode: still on 12 s after the alarm
      CHECK(t.active(20000 + W, W, true) && !t.active(20000 + W + 1, W, true));    // window edge
      CHECK(t.last_text == "SOP 004.02 L2");                                       // "last" survives a clear
      // a second event (v7 had two, 65 s apart) adds 2 more
      AlarmMsg u2;
      CHECK(parse_active_alarms(REAL_ALARM_UPDATES[5].json, u2) && t.on_message(u2, 90000) && t.count == 4);
    }
    // 5. a missed Deleted: the open alarm expires after the window (default mode)
    {
      AlarmTracker t;
      AlarmMsg u;
      CHECK(parse_active_alarms(REAL_ALARM_UPDATES[2].json, u) && t.on_message(u, 1000));
      CHECK(t.active(1000 + 59u * 60000u, 60u * 60000u, false));
      CHECK(!t.active(1000 + 61u * 60000u, 60u * 60000u, false));
      // millis() wrap: received 10 s before the wrap, checked 10 s after
      AlarmTracker w;
      CHECK(parse_active_alarms(REAL_ALARM_UPDATES[2].json, u) && w.on_message(u, 0xFFFFFFFFu - 10000u));
      CHECK(w.active(10000, 60000, false));
    }
    // 6. empty Update (real, after the UX360 reboot) clears anything open; garbage / truncated messages are rejected
    {
      AlarmTracker t;
      AlarmMsg u, z;
      CHECK(parse_active_alarms(REAL_ALARM_UPDATES[2].json, u) && t.on_message(u, 1000) && t.open_keys.size() == 2);
      CHECK(parse_active_alarms("{\"ActiveAlarms\":{\"Update\":{}}}", z) && z.empty_update && z.entries.empty());
      CHECK(t.on_message(z, 2000) && t.open_keys.empty() && t.count == 2);
      AlarmMsg g;
      CHECK(!parse_active_alarms("{\"ZoneStatus\":{\"Update\":{\"1\":{\"Hsp\":\"70\"}}}}", g));
      CHECK(!parse_active_alarms("{\"ActiveAlarms\":{\"Update\":{\"1796839905.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"2511D", g));
      CHECK(!parse_active_alarms("", g));
      // unknown extras / a different level / B = 0 are carried through unchanged
      CHECK(parse_active_alarms("{\"ActiveAlarms\":{\"Update\":{\"1796900000.000\":{\"AlarmId\":\"SOP 001.05\",\"Origin\":\"X\",\"Reported\":\"1796900000\",\"Level\":\"3\",\"B\":\"0\"}}}}", g));
      CHECK(g.entries.size() == 1 && g.entries[0].level == 3 && g.entries[0].b == "0" && alarm_text(g.entries[0]) == "SOP 001.05 L3");
      // missing Level -> no " L" suffix
      CHECK(parse_active_alarms("{\"ActiveAlarms\":{\"Update\":{\"5.000\":{\"AlarmId\":\"SOP 9\"}}}}", g) && alarm_text(g.entries[0]) == "SOP 9" && g.entries[0].reported == 0);
    }
  }
  {  // v8.17: data freshness (counts, boot grace, bus, millis wrap)
    const uint32_t G = 5u * 60000u, S = 720u * 60000u;
    // never a message since boot: not stale inside the grace, stale after it
    CHECK(!data_stale(10000, true, false, 0, S, G) && !data_stale(G - 1, false, false, 0, S, G));
    CHECK(data_stale(G, true, false, 0, S, G) && data_stale(G + 1000, false, false, 0, S, G));
    // message received: fresh for stale_after, stale beyond it
    CHECK(!data_stale(20000, true, true, 18000, S, G));
    CHECK(!data_stale(18000 + S, true, true, 18000, S, G) && data_stale(18000 + S + 1, true, true, 18000, S, G));
    // bus lost after data: stale at once
    CHECK(data_stale(100000, false, true, 99000, S, G));
    // the 12/10 South idle: last message 10:06, still healthy at 12:45 (159 min) with the default, false alarm with a 10 min window
    CHECK(!data_stale(159u * 60000u, true, true, 0, S, G) && data_stale(159u * 60000u, true, true, 0, 10u * 60000u, G));
    // millis() wrap
    CHECK(!data_stale(5000, true, true, 0xFFFFFFFFu - 5000u, S, G));
    CHECK(data_age_min(0, false, 0) != data_age_min(0, false, 0));          // NAN
    CHECK(data_age_min(600000, true, 0) == 10.0f);
    g_json_have = false;
    note_json_complete(1234);
    CHECK(g_json_have && g_json_last_ms == 1234);
    g_json_have = false;
  }

  {  // v8.19: last-known blower / compressor values, EquipGate (flash wear)
    const uint32_t SETTLE = 30000, MINI = 15u * 60000u, ZSETTLE = 10000, ZMIN = 60000;
    auto mk = [](int b, int d, int f) { SavedEquip s; s.magic = SAVED_EQUIP_MAGIC; s.v[0] = (int16_t) b; s.v[1] = (int16_t) d; s.v[2] = (int16_t) f; return s; };
    // validation: 0 is valid, -1 unknown, out of range rejected, wrong magic rejected
    SavedEquip ok0 = mk(0, 0, 0);
    CHECK(saved_equip_valid(ok0) && equip_has_data(ok0));
    CHECK(saved_equip_valid(mk(-1, 45, 199)));
    CHECK(!saved_equip_valid(mk(-1, -1, -1)) == false);          // all unknown but right magic is structurally valid
    CHECK(!equip_has_data(mk(-1, -1, -1)));
    CHECK(!saved_equip_valid(mk(101, 0, 0)) && !saved_equip_valid(mk(0, 101, 0)) && !saved_equip_valid(mk(0, 0, 200)));
    CHECK(!saved_equip_valid(mk(0, -2, 0)));
    SavedEquip bad = mk(1, 1, 1); bad.magic = 0x54523A01u;
    CHECK(!saved_equip_valid(bad));
    // live tracking: only valid decoded values; snapshot overlays live on stored
    g_equip = EquipState();
    equip_note_live(EQ_BLOWER, NAN);
    equip_note_live(EQ_COMP_DEMAND, 150);
    equip_note_live(EQ_COMP_FREQ, 200);
    CHECK(g_equip.live[0] == -1 && g_equip.live[1] == -1 && g_equip.live[2] == -1);
    CHECK(equip_restored_value(g_equip, EQ_BLOWER) == -1);
    g_equip.stored = mk(42, 0, 60); g_equip.stored_valid = true;
    CHECK(equip_restored_value(g_equip, EQ_BLOWER) == 42 && equip_restored_value(g_equip, EQ_COMP_DEMAND) == 0);
    SavedEquip snap = build_equip(g_equip);
    CHECK(!equip_differs(snap, g_equip.stored));                 // restored values alone never cause a write
    equip_note_live(EQ_BLOWER, 0);                               // live 0 overrides the stored 42
    snap = build_equip(g_equip);
    CHECK(snap.v[0] == 0 && snap.v[1] == 0 && snap.v[2] == 60 && snap.magic == SAVED_EQUIP_MAGIC);
    equip_note_live(EQ_COMP_DEMAND, 55.4f);
    CHECK(build_equip(g_equip).v[1] == 55);
    // first boot, nothing stored, nothing live: no write
    EquipGate g;
    SavedEquip none; bool nv = false;
    CHECK(!g.tick(mk(-1, -1, -1), none, nv, 1000, SETTLE, MINI, ZSETTLE, ZMIN));
    // first live values: settle 30 s, first write after boot not delayed by the minimum interval
    SavedEquip s1 = mk(40, 50, 70);
    CHECK(!g.tick(s1, none, nv, 2000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g.tick(s1, none, nv, 31000, SETTLE, MINI, ZSETTLE, ZMIN));   // 29 s stable
    CHECK(g.tick(s1, none, nv, 32000, SETTLE, MINI, ZSETTLE, ZMIN));    // 30 s stable -> write
    g.saved(32000);
    SavedEquip stored = s1; bool sv = true;
    CHECK(!g.tick(stored, stored, sv, 40000, SETTLE, MINI, ZSETTLE, ZMIN));
    // normal change: settle, then held by the 15 min minimum
    SavedEquip s2 = mk(45, 50, 70);
    CHECK(!g.tick(s2, stored, sv, 50000, SETTLE, MINI, ZSETTLE, ZMIN));
    SavedEquip s2b = mk(46, 50, 70);
    CHECK(!g.tick(s2b, stored, sv, 60000, SETTLE, MINI, ZSETTLE, ZMIN));  // changed again: settle restarts
    CHECK(!g.tick(s2b, stored, sv, 89000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g.tick(s2b, stored, sv, 90000, SETTLE, MINI, ZSETTLE, ZMIN));  // settled, but < 15 min since last write
    CHECK(!g.tick(s2b, stored, sv, 32000 + MINI - 1000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(g.tick(s2b, stored, sv, 32000 + MINI, SETTLE, MINI, ZSETTLE, ZMIN));
    g.saved(32000 + MINI); stored = s2b;
    const uint32_t W = 32000 + MINI;
    // change to 0 (end of a run): saved after 10 s stable and >= 60 s after the previous write
    SavedEquip z = mk(0, 0, 0);
    CHECK(!g.tick(z, stored, sv, W + 5000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g.tick(z, stored, sv, W + 14000, SETTLE, MINI, ZSETTLE, ZMIN));   // 9 s stable
    CHECK(!g.tick(z, stored, sv, W + 15000, SETTLE, MINI, ZSETTLE, ZMIN));   // stable, but 20 s after the last write < 60 s
    CHECK(!g.tick(z, stored, sv, W + ZMIN - 1000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(g.tick(z, stored, sv, W + ZMIN, SETTLE, MINI, ZSETTLE, ZMIN));
    g.saved(W + ZMIN); stored = z;
    CHECK(!g.tick(z, stored, sv, W + ZMIN + 10000, SETTLE, MINI, ZSETTLE, ZMIN));  // 0 stays 0: no write
    // start of a run (0 -> nonzero) is a normal change: 15 min minimum applies
    SavedEquip run = mk(44, 52, 75);
    CHECK(!g.tick(run, stored, sv, W + ZMIN + 20000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g.tick(run, stored, sv, W + ZMIN + 60000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g.tick(run, stored, sv, W + ZMIN + MINI - 1000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(g.tick(run, stored, sv, W + ZMIN + MINI, SETTLE, MINI, ZSETTLE, ZMIN));
    g.saved(W + ZMIN + MINI); stored = run;
    // a change to 0 long after the last write: written 10 s after it settled
    const uint32_t L = W + ZMIN + MINI + 3600000u;
    CHECK(!g.tick(z, stored, sv, L, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(g.tick(z, stored, sv, L + 10000, SETTLE, MINI, ZSETTLE, ZMIN));
    // a flap back to the stored value writes nothing
    EquipGate g3;
    g3.saved(1000);
    CHECK(!g3.tick(mk(30, 0, 0), stored, sv, 2000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g3.tick(run, stored, sv, 5000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(!g3.tick(run, stored, sv, 5000 + MINI + 1000, SETTLE, MINI, ZSETTLE, ZMIN));
    // only one field to 0 counts as end of run (blower stops, others unchanged)
    EquipGate g4; g4.saved(0);
    SavedEquip b0 = mk(0, 52, 75);
    CHECK(!g4.tick(b0, run, true, 100000, SETTLE, MINI, ZSETTLE, ZMIN));
    CHECK(g4.tick(b0, run, true, 110000, SETTLE, MINI, ZSETTLE, ZMIN));
    g_equip = EquipState();
  }
  printf("all host tests passed\n");
  return 0;
}
