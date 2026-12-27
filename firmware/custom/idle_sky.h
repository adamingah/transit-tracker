#pragma once
// Animated night scenes, shown in place of "No upcoming departures/arrivals".

#include <algorithm>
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
static constexpr int BOTTOM_LINE = 22;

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
  // Draws the trips by the stock rules (TransitTracker::draw_schedule), with three differences: every
  // destination starts in the same column, trips due within `minutes` are amber, and the bottom line is
  // left free when `keep_bottom_free` is set. Returns false when there is a stock message to show instead.
  template<typename DisplayT>
  static bool draw_trips(DisplayT &it, esphome::transit_tracker::TransitTracker *tracker, int minutes, int64_t now, uint32_t now_ms,
                         bool keep_bottom_free) {
    if ((tracker->*(&TrackerAccess::base_url_)).empty() || !(tracker->*(&TrackerAccess::has_ever_connected_)).load())
      return false;
    auto &state = tracker->*(&TrackerAccess::schedule_state_);
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.trips.empty())
      return false;
    using esphome::display::TextAlign;
    auto *font = tracker->*(&TrackerAccess::font_);
    auto width_of = [font](const std::string &text) {
      int width, unused;
      font->measure(text.c_str(), &width, &unused, &unused, &unused);
      return width;
    };
    const int right = it.get_width(), limit = tracker->*(&TrackerAccess::limit_), line = font->get_ascender() + font->get_descender();
    int column = 0;
    for (const auto &trip : state.trips)
      column = std::max(column, width_of(trip.route_name) + 3);

    auto when = [&](const auto &trip) {
      return tracker->*(&TrackerAccess::display_departure_times_) ? trip.departure_time : trip.arrival_time;
    };
    auto time_text = [&](const auto &trip) { return (tracker->*(&TrackerAccess::localization_)).fmt_duration_from_now(when(trip), now); };
    auto room_end = [&](const auto &trip, int time_width) { return right - time_width - 2 - (trip.is_realtime ? 8 : 0); };

    int most = 0;  // how far the longest destination sticks out
    if (tracker->*(&TrackerAccess::scroll_headsigns_))
      for (const auto &trip : state.trips)
        most = std::max(most, width_of(trip.headsign) - (room_end(trip, width_of(time_text(trip))) - column));
    const uint32_t cycle = most > 0 ? 6000 + 200 * most : 0;

    int y = (it.get_height() % (limit * font->get_ascender() + (limit - 1) * font->get_descender())) / 2;
    const std::string &header = tracker->*(&TrackerAccess::header_text_);
    if (!header.empty()) {
      it.print(0, y, font, esphome::Color(0x00bdbd), TextAlign::LEFT, header.c_str());
      y += line;
    }
    for (const auto &trip : state.trips) {
      if (keep_bottom_free && y >= BOTTOM_LINE)
        break;
      const std::string time = time_text(trip);
      const int time_width = width_of(time), end = room_end(trip, time_width);
      const bool leave = minutes > 0 && int64_t(when(trip)) - now < (minutes + 1) * 60;
      it.print(0, y, font, leave ? LEAVE_COLOR : trip.route_color, TextAlign::TOP_LEFT, trip.route_name.c_str());
      it.print(right + 1, y, font, leave ? LEAVE_COLOR : trip.is_realtime ? tracker->*(&TrackerAccess::realtime_color_) : esphome::Color(0xa7a7a7),
               TextAlign::TOP_RIGHT, time.c_str());
      if (trip.is_realtime)
        (tracker->*(&TrackerAccess::draw_realtime_icon_))(right - time_width - 2, y + line - 6, now_ms);

      const int overflow = width_of(trip.headsign) - (end - column);
      int shift = 0;
      if (overflow > 0 && cycle > 0) {  // wait 5 s, scroll left, wait 1 s, scroll back, 10 pixels a second
        const uint32_t t = now_ms % cycle, run = overflow * 100;
        if (t >= 5000 && t < 5000 + run)
          shift = (t - 5000) / 100;
        else if (t >= 5000 + run && t < 6000 + run)
          shift = overflow;
        else if (t >= 6000 + run && t < 6000 + 2 * run)
          shift = overflow - int(t - 6000 - run) / 100;
      }
      if (end > column) {
        it.start_clipping(column, 0, end, it.get_height());
        it.print(column - shift, y, font, trip.headsign.c_str());
        it.end_clipping();
      }
      y += line;
    }
    return true;
  }
};

// Where to draw a service alert: it scrolls once across the bottom line, then leaves the times alone
// for a minute. Returns the display's width when there is nothing to draw.
inline int alert_x(esphome::font::Font *font, const std::string &text, uint32_t now_ms, int display_width) {
  static std::string current;
  static uint32_t started = 0;
  if (text != current) {
    current = text;
    started = now_ms;
  }
  if (text.empty())
    return display_width;
  int width, unused;
  font->measure(text.c_str(), &width, &unused, &unused, &unused);
  const uint32_t pass = uint32_t(width + display_width) * 1000 / 30;  // 30 pixels a second
  const uint32_t t = (now_ms - started) % (pass + 60000);
  return t < pass ? display_width - int(t * 30 / 1000) : display_width;
}

// Only true when everything is working and there is simply nothing running,
// so network and server problems still show their normal messages.
inline bool is_idle(esphome::transit_tracker::TransitTracker *tracker, bool clock_valid) {
  return clock_valid && esphome::network::is_connected() && !tracker->status_has_error() &&
         TrackerAccess::has_no_trips(tracker);
}

}  // namespace idle_sky
