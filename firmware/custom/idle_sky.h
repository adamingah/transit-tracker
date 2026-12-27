#pragma once
// Animated night scenes, shown in place of "No upcoming departures/arrivals".

#include <cstdint>
#include <mutex>

#include "esphome/core/color.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/core/time.h"
#include "esphome/components/font/font.h"
#include "esphome/components/network/util.h"
#include "esphome/components/transit_tracker/transit_tracker.h"

#include "night_scenes.h"

namespace idle_sky {

static const esphome::Color LEAVE_COLOR(0xFF, 0xA0, 0x00);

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
// With `holidays`, a holiday's own scene replaces the choice from noon until noon the next day.
template<typename DisplayT>
void draw_scene(DisplayT &it, size_t choice, const esphome::ESPTime &now, uint32_t now_ms, bool holidays, int weather) {
  // Count days from noon to noon, local time, so a scene lasts the whole night.
  const int64_t local = int64_t(now.timestamp) + esphome::ESPTime::timezone_offset();
  auto scene = choice == 0 || choice > night_scenes::SCENE_COUNT
                         ? night_scenes::scene_for_night(int32_t((local - 43200) / 86400))
                         : night_scenes::Scene(choice - 1);
  if (holidays) {
    const auto evening = esphome::ESPTime::from_epoch_local(now.timestamp - 43200);
    const auto special = night_scenes::holiday_scene(evening.month, evening.day_of_month);
    if (special != night_scenes::SCENE_COUNT)
      scene = special;
  }
  if (!blanking_off) {
    blanking_off = true;
    it.set_auto_clear(false);
  }
  const uint32_t start = esphome::micros();
  night_scenes::draw(scene, now_ms, now.timestamp, [&it](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    it.draw_pixel_at(x, y, esphome::Color(r, g, b));
  }, night_scenes::Weather(weather));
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
  static const std::string &schedule(esphome::transit_tracker::TransitTracker *tracker) {
    return tracker->*(&TrackerAccess::schedule_string_);
  }
  // Repaints the route and time of every trip that is due within `minutes`, over what draw_schedule drew.
  template<typename DisplayT>
  static void draw_leave_alerts(DisplayT &it, esphome::transit_tracker::TransitTracker *tracker, int minutes, int64_t now) {
    auto &state = tracker->*(&TrackerAccess::schedule_state_);
    std::lock_guard<std::mutex> lock(state.mutex);
    auto *font = tracker->*(&TrackerAccess::font_);
    const int limit = tracker->*(&TrackerAccess::limit_), line = font->get_ascender() + font->get_descender();
    int y = (it.get_height() % (limit * font->get_ascender() + (limit - 1) * font->get_descender())) / 2;
    if (!(tracker->*(&TrackerAccess::header_text_)).empty())
      y += line;
    for (const auto &trip : state.trips) {
      const auto when = tracker->*(&TrackerAccess::display_departure_times_) ? trip.departure_time : trip.arrival_time;
      if (int64_t(when) - now < (minutes + 1) * 60) {
        const auto text = (tracker->*(&TrackerAccess::localization_)).fmt_duration_from_now(when, now);
        it.print(0, y, font, LEAVE_COLOR, esphome::display::TextAlign::TOP_LEFT, trip.route_name.c_str());
        it.print(it.get_width() + 1, y, font, LEAVE_COLOR, esphome::display::TextAlign::TOP_RIGHT, text.c_str());
      }
      y += line;
    }
  }
};

// Scrolls a service alert once across the bottom line, then leaves the times alone for a minute.
template<typename DisplayT> void draw_alert(DisplayT &it, esphome::font::Font *font, const std::string &text, uint32_t now_ms) {
  static std::string current;
  static uint32_t started = 0;
  if (text != current) {
    current = text;
    started = now_ms;
  }
  if (text.empty())
    return;
  int width, unused;
  font->measure(text.c_str(), &width, &unused, &unused, &unused);
  const uint32_t pass = uint32_t(width + it.get_width()) * 1000 / 30;  // 30 pixels a second
  const uint32_t t = (now_ms - started) % (pass + 60000);
  if (t >= pass)
    return;
  it.filled_rectangle(0, 22, it.get_width(), it.get_height() - 22, esphome::Color(0, 0, 0));
  it.print(it.get_width() - int(t * 30 / 1000), 22, font, LEAVE_COLOR, esphome::display::TextAlign::TOP_LEFT, text.c_str());
}

// Only true when everything is working and there is simply nothing running,
// so network and server problems still show their normal messages.
inline bool is_idle(esphome::transit_tracker::TransitTracker *tracker, bool clock_valid) {
  return clock_valid && esphome::network::is_connected() && !tracker->status_has_error() &&
         TrackerAccess::has_no_trips(tracker);
}

}  // namespace idle_sky
