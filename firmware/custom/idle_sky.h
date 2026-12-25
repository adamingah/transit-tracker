#pragma once
// Animated night scenes, shown in place of "No upcoming departures/arrivals".

#include <cstdint>
#include <mutex>

#include "esphome/core/color.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/core/time.h"
#include "esphome/components/network/util.h"
#include "esphome/components/transit_tracker/transit_tracker.h"

#include "night_scenes.h"

namespace idle_sky {

// The panel can still be showing the buffer we are about to draw into. Blanking it first makes dark
// bands flash across the scene, so scenes turn blanking off and paint every pixel instead.
inline bool blanking_off = false;

template<typename DisplayT> void end_scene(DisplayT &it) {
  if (!blanking_off)
    return;
  blanking_off = false;
  it.set_auto_clear(true);
  it.clear();
}

// `choice` is the position in the Night Scene list: 0 is Shuffle, then the scenes in order.
template<typename DisplayT> void draw_scene(DisplayT &it, size_t choice, const esphome::ESPTime &now, uint32_t now_ms) {
  // Count days from noon to noon, local time, so a scene lasts the whole night.
  const int64_t local = int64_t(now.timestamp) + esphome::ESPTime::timezone_offset();
  const auto scene = choice == 0 || choice > night_scenes::SCENE_COUNT
                         ? night_scenes::scene_for_night(int32_t((local - 43200) / 86400))
                         : night_scenes::Scene(choice - 1);
  if (!blanking_off) {
    blanking_off = true;
    it.set_auto_clear(false);
  }
  const uint32_t start = esphome::micros();
  night_scenes::draw(scene, now_ms, now.timestamp, [&it](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    it.draw_pixel_at(x, y, esphome::Color(r, g, b));
  });
  static uint32_t last_log = 0;
  if (now_ms - last_log > 2000) {
    last_log = now_ms;
    ESP_LOGD("night_scenes", "%s drawn in %u us", night_scenes::SCENE_NAMES[scene], unsigned(esphome::micros() - start));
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
