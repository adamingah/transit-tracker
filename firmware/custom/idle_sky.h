#pragma once
// Moon + twinkling stars, shown in place of "No upcoming departures/arrivals".

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>

#include "esphome/core/color.h"
#include "esphome/components/network/util.h"
#include "esphome/components/transit_tracker/transit_tracker.h"

namespace idle_sky {

struct Star {
  uint8_t x, y;
  uint16_t period_ms;  // one full twinkle
  uint16_t phase_ms;   // so they don't all blink together
  bool big;            // draws a small "+" sparkle at its brightest
};

static const Star STARS[] = {
    {4, 6, 3100, 0, false},      {11, 22, 4300, 900, false},  {17, 11, 5200, 2100, true},
    {24, 27, 3700, 1500, false}, {29, 4, 4700, 3300, false},  {36, 17, 3300, 700, false},
    {43, 8, 5900, 4100, false},  {47, 25, 4900, 2600, true},  {55, 13, 3500, 1900, false},
    {60, 3, 4100, 300, false},   {66, 20, 5300, 3700, false}, {71, 29, 3900, 1100, false},
    {75, 8, 6100, 5000, true},   {82, 17, 3200, 2400, false}, {87, 26, 4500, 600, false},
    {90, 4, 3800, 2900, false},  {120, 5, 4400, 1700, false}, {123, 19, 3600, 200, false},
    {116, 28, 5100, 3000, false},
};

inline esphome::Color shade(float r, float g, float b, float level) {
  level = std::clamp(level, 0.0f, 1.0f);
  return esphome::Color(uint8_t(r * level), uint8_t(g * level), uint8_t(b * level));
}

template<typename DisplayT> void draw_sky(DisplayT &it, uint32_t now_ms) {
  for (const Star &s : STARS) {
    float t = float((now_ms + s.phase_ms) % s.period_ms) / s.period_ms;
    float wave = 0.5f - 0.5f * std::cos(t * 6.2831853f);
    float level = 0.2f + 0.8f * wave * wave;
    it.draw_pixel_at(s.x, s.y, shade(215, 225, 255, level));
    if (s.big && level > 0.6f) {
      esphome::Color arm = shade(215, 225, 255, (level - 0.6f) * 1.2f);
      it.draw_pixel_at(s.x - 1, s.y, arm);
      it.draw_pixel_at(s.x + 1, s.y, arm);
      it.draw_pixel_at(s.x, s.y - 1, arm);
      it.draw_pixel_at(s.x, s.y + 1, arm);
    }
  }

  // Crescent: a disc with a second, offset disc cut out of it. Edges are softened.
  const float cx = 103.5f, cy = 15.5f, r = 10.5f;
  const float cut_x = cx + 5.0f, cut_y = cy - 2.5f, cut_r = 9.0f;
  for (int y = 4; y <= 27; y++) {
    for (int x = 92; x <= 115; x++) {
      float in_disc = std::clamp(r - std::hypot(x - cx, y - cy) + 0.5f, 0.0f, 1.0f);
      float in_cut = std::clamp(cut_r - std::hypot(x - cut_x, y - cut_y) + 0.5f, 0.0f, 1.0f);
      float level = in_disc * (1.0f - in_cut);
      if (level > 0.05f)
        it.draw_pixel_at(x, y, shade(255, 214, 130, level));
    }
  }
}

// The trip list is a protected member; deriving from the class is the legal way to name it.
struct TrackerAccess : esphome::transit_tracker::TransitTracker {
  static bool has_no_trips(esphome::transit_tracker::TransitTracker *tracker) {
    if (!(tracker->*(&TrackerAccess::has_ever_connected_)).load())
      return false;
    auto &state = tracker->*(&TrackerAccess::schedule_state_);
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.trips.empty();
  }
};

// Only true when everything is working and there is simply nothing running,
// so network and server problems still show their normal messages.
inline bool is_idle(esphome::transit_tracker::TransitTracker *tracker, bool clock_valid) {
  return clock_valid && esphome::network::is_connected() && !tracker->status_has_error() &&
         TrackerAccess::has_no_trips(tracker);
}

}  // namespace idle_sky
