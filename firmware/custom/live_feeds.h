#pragma once
// Fetches service alerts and the current weather in a background task, so a slow server never
// makes the display stutter. Both sources are public and need no account.

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include <ArduinoJson.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "esphome/core/log.h"

namespace live_feeds {

static const char *const TAG = "live_feeds";
static constexpr size_t MAX_BODY = 768 * 1024;

struct RouteStop {
  std::string agency, route, stop;
};
struct Request {
  bool alerts, weather;
  std::vector<RouteStop> pairs;
  int64_t now;
  float latitude, longitude;
};

inline std::mutex mutex;            // guards the two results
inline std::string alert_result;    // empty when there is nothing to say
inline int weather_result = 0;      // night_scenes::Weather
inline std::atomic<bool> busy{false}, updated{false};

struct SpiRam : ArduinoJson::Allocator {
  void *allocate(size_t n) override { return heap_caps_malloc_prefer(n, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT); }
  void deallocate(void *p) override { heap_caps_free(p); }
  void *reallocate(void *p, size_t n) override { return heap_caps_realloc_prefer(p, n, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT); }
};

// "st:40_100479,st:1_71971,-300;…" becomes agency 40, route 100479, stop 71971.
inline std::vector<RouteStop> parse_schedule(const std::string &text) {
  std::vector<RouteStop> out;
  auto bare = [](const std::string &id, std::string *agency) {
    const size_t colon = id.find(':'), from = colon == std::string::npos ? 0 : colon + 1, bar = id.find('_', from);
    if (bar == std::string::npos)
      return id.substr(from);
    if (agency)
      *agency = id.substr(from, bar - from);
    return id.substr(bar + 1);
  };
  for (size_t at = 0; at < text.size();) {
    const size_t end = std::min(text.find(';', at), text.size());
    const std::string pair = text.substr(at, end - at);
    const size_t comma = pair.find(',');
    if (comma != std::string::npos) {
      RouteStop p;
      p.route = bare(pair.substr(0, comma), &p.agency);
      p.stop = bare(pair.substr(comma + 1, pair.find(',', comma + 1) - comma - 1), nullptr);
      out.push_back(p);
    }
    at = end + 1;
  }
  return out;
}

// The display's font only covers part of Unicode, and alerts are full of curly punctuation.
inline std::string plain(const char *text) {
  std::string out;
  bool gap = false;
  for (const uint8_t *p = reinterpret_cast<const uint8_t *>(text); *p != 0;) {
    if (*p < 0x80) {
      if (*p <= ' ') {
        gap = !out.empty();
      } else {
        if (gap)
          out += ' ';
        gap = false;
        out += char(*p);
      }
      p++;
      continue;
    }
    const uint8_t *start = p++;
    while ((*p & 0xC0) == 0x80)
      p++;
    if (gap)
      out += ' ';
    gap = false;
    if (start[0] == 0xE2 && start[1] == 0x80)
      out += start[2] == 0x98 || start[2] == 0x99 ? "'" : start[2] == 0x9C || start[2] == 0x9D ? "\"" : "-";
    else if (start[0] == 0xC2 && start[1] == 0xA0)
      gap = !out.empty();
    else if (start[0] == 0xC3)
      out.append(reinterpret_cast<const char *>(start), p - start);
  }
  return out;
}

inline bool fetch(const std::string &url, const JsonDocument &filter, JsonDocument &out) {
  esp_http_client_config_t config{};
  config.url = url.c_str();
  config.timeout_ms = 15000;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.user_agent = "transit-tracker-night-sky";
  config.buffer_size = 2048;
  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (client == nullptr)
    return false;
  bool ok = false;
  char *body = nullptr;
  size_t used = 0, room = 0;
  if (esp_http_client_open(client, 0) == ESP_OK) {
    esp_http_client_fetch_headers(client);
    if (esp_http_client_get_status_code(client) == 200) {
      while (true) {
        if (room - used < 4096) {
          room = std::max<size_t>(room * 2, 32768);
          char *bigger = room > MAX_BODY ? nullptr : static_cast<char *>(heap_caps_realloc(body, room, MALLOC_CAP_SPIRAM));
          if (bigger == nullptr)
            break;
          body = bigger;
        }
        const int n = esp_http_client_read(client, body + used, room - used);
        if (n < 0)
          break;
        if (n == 0) {
          ok = esp_http_client_is_complete_data_received(client);
          break;
        }
        used += n;
      }
    }
  }
  if (ok) {
    const auto error = deserializeJson(out, static_cast<const char *>(body), used, DeserializationOption::Filter(filter),
                                       DeserializationOption::NestingLimit(20));
    ok = !error;
  }
  if (!ok)
    ESP_LOGW(TAG, "Could not read %s (status %d, %u bytes)", url.c_str(), esp_http_client_get_status_code(client), unsigned(used));
  heap_caps_free(body);
  esp_http_client_cleanup(client);
  return ok;
}

// Only disruptions to the service itself: elevator, parking and stop notices would never end.
inline bool is_disruption(const char *effect) {
  for (const char *e : {"NO_SERVICE", "REDUCED_SERVICE", "SIGNIFICANT_DELAYS", "DETOUR", "MODIFIED_SERVICE"})
    if (std::string(e) == effect)
      return true;
  return false;
}

inline bool concerns(JsonObjectConst alert, const std::string &agency, const std::vector<RouteStop> &pairs) {
  for (JsonObjectConst who : alert["informed_entity"].as<JsonArrayConst>()) {
    const std::string route = who["route_id"] | "", stop = who["stop_id"] | "", its_agency = who["agency_id"] | "";
    if (!its_agency.empty() && its_agency != agency)
      continue;
    for (auto &p : pairs)
      if (p.agency == agency && p.route == route && (stop.empty() || stop == p.stop))
        return true;
  }
  return false;
}

inline bool in_effect(JsonObjectConst alert, int64_t now) {
  JsonArrayConst periods = alert["active_period"];
  if (periods.isNull() || periods.size() == 0)
    return true;
  for (JsonObjectConst p : periods) {
    const int64_t start = p["start"] | int64_t(0), end = p["end"] | int64_t(0);
    if (now >= start && (end == 0 || now < end))
      return true;
  }
  return false;
}

inline bool read_alerts(const Request &want, std::string &out) {
  static const struct { const char *agency, *url; } SOURCES[] = {
      {"40", "https://s3.amazonaws.com/st-service-alerts-prod/alerts_pb.json"},   // Sound Transit
      {"1", "https://s3.amazonaws.com/kcm-alerts-realtime-prod/alerts_pb.json"},  // King County Metro
  };
  static SpiRam memory;
  JsonDocument filter;
  JsonObject keep = filter["entity"][0]["alert"].to<JsonObject>();
  keep["effect"] = keep["informed_entity"] = keep["active_period"] = true;
  keep["header_text"]["translation"][0]["text"] = keep["header_text"]["translation"][0]["language"] = true;
  int shown = 0;
  bool ok = true;
  for (auto &source : SOURCES) {
    if (std::none_of(want.pairs.begin(), want.pairs.end(), [&](const RouteStop &p) { return p.agency == source.agency; }))
      continue;
    JsonDocument doc(&memory);
    if (!fetch(source.url, filter, doc)) {
      ok = false;
      continue;
    }
    for (JsonObjectConst entity : doc["entity"].as<JsonArrayConst>()) {
      JsonObjectConst alert = entity["alert"];
      if (shown >= 3 || !is_disruption(alert["effect"] | "") || !in_effect(alert, want.now) || !concerns(alert, source.agency, want.pairs))
        continue;
      const char *text = "";
      for (JsonObjectConst t : alert["header_text"]["translation"].as<JsonArrayConst>())
        if (*text == 0 || std::string(t["language"] | "") == "en")
          text = t["text"] | "";
      const std::string clean = plain(text);
      if (clean.empty() || out.find(clean) != std::string::npos)
        continue;
      out += (out.empty() ? "" : "   *   ") + clean.substr(0, 180);
      shown++;
    }
  }
  return ok;
}

inline int weather_from_code(int code) {  // WMO weather codes
  if ((code >= 71 && code <= 77) || code == 85 || code == 86)
    return 2;
  return (code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95 ? 1 : 0;
}

inline void run(void *arg) {
  {
    std::unique_ptr<Request> want(static_cast<Request *>(arg));
    if (want->alerts) {
      std::string text;
      if (read_alerts(*want, text)) {
        std::lock_guard<std::mutex> lock(mutex);
        alert_result = text;
      }
    }
    if (want->weather) {
      char url[160];
      snprintf(url, sizeof(url), "https://api.open-meteo.com/v1/forecast?latitude=%.1f&longitude=%.1f&current=weather_code",
               want->latitude, want->longitude);
      JsonDocument filter, doc;
      filter["current"]["weather_code"] = true;
      if (fetch(url, filter, doc)) {
        std::lock_guard<std::mutex> lock(mutex);
        weather_result = weather_from_code(doc["current"]["weather_code"] | 0);
      }
    }
    ESP_LOGD(TAG, "Checked; %u bytes of stack to spare, %u free internal", unsigned(uxTaskGetStackHighWaterMark(nullptr)),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
  }
  updated = true;
  busy = false;
  vTaskDelete(nullptr);
}

inline void refresh(Request request) {
  if (busy.exchange(true))
    return;
  auto *copy = new Request(std::move(request));
  if (xTaskCreate(run, "live_feeds", 10240, copy, 1, nullptr) != pdPASS) {
    delete copy;
    busy = false;
  }
}

}  // namespace live_feeds
