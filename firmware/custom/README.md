# Night-sky Transit Tracker

A personal variant of the stock [Transit Tracker](https://github.com/EastsideUrbanism/transit-tracker) firmware, for the Adafruit Matrix Portal S3. It is not an official Eastside Urbanism release.

## What's different

- **Night scenes:** shows a scene instead of "No upcoming departures/arrivals": clear sky, rainy window, city train, drifting clouds, mountain lake, snowy cabin, Seattle skyline, neon city or market street. It shuffles to a different one each night, or you can pick one. The moon follows the real moon's phase. Network and server problems still show their normal messages.
- **Holidays and weather:** fireworks, holiday lights and Halloween scenes take over on their days. Optionally, rain or snow falls in the outdoor scenes when it's falling outside, using [Open-Meteo](https://open-meteo.com).
- **Route profiles:** up to two other sets of routes that take over on chosen days and times.
- **Alerts:** trips turn amber when it's time to leave, and disruptions to your routes scroll along the bottom line. Service alerts cover Sound Transit and King County Metro.
- **USB:** every setting except screen brightness can be changed over USB as well as Wi-Fi.
- **Updates:** checks this fork's releases, not the official ones, which would replace this build.
- **Dimming:** dims at set times (11 PM to 6 AM by default), from sunset to sunrise, or never. Day and night brightness are adjustable. If you turned the display off, it stays off when night starts, but the morning change turns it back on.

Weather and service alerts are off until you turn them on. Change these on the tracker's own web page, at `http://<tracker-ip>`, or in the Mac app. Sunset is worked out on the tracker from the Latitude and Longitude settings, which start at Seattle.

The stock firmware files are unchanged. `transit-tracker.yaml` in this folder loads the official v3.3.4 configuration as a package and adds to it. The `.h` files must stay in the same folder. The time zone is the stock setting, `America/Los_Angeles`.

## Installing

Needs ESPHome 2026.12.1 or newer. Update over Wi-Fi, using your tracker's IP address:

```bash
esphome run transit-tracker.yaml --device <tracker-ip>
```

> [!WARNING]
> **A USB upload with `esphome run` or `esphome upload` can wipe your Wi-Fi and route settings.** Some older trackers store settings at flash address `0x9000`. The full image that ESPHome writes over USB uses a different layout and overwrites that area. Updating over Wi-Fi replaces only the app.

This build does not install official updates. It installs new releases of this fork by itself while Auto-Update is on. To move to a newer stock release, change the version at the end of the `github://` line in `transit-tracker.yaml` and rebuild.

## Credit and license

Based on [Transit Tracker](https://github.com/EastsideUrbanism/transit-tracker) by Eastside Urbanism. Like the original, these changes are shared under [CC BY-NC-SA 4.0](../../LICENSE).
