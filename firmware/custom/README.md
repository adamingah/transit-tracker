# Night-sky Transit Tracker

A personal variant of the stock [Transit Tracker](https://github.com/EastsideUrbanism/transit-tracker) firmware, for the Adafruit Matrix Portal S3. It is not an official Eastside Urbanism release.

## What's different

- **Night sky:** shows a crescent moon and twinkling stars instead of "No upcoming departures/arrivals". Network and server problems still show their normal messages.
- **Bedtime dimming:** fades the display to 30% at 11 PM and back to 100% at 6 AM. If you turned the display off, it stays off at 11 PM, but the 6 AM change turns it back on.

The stock firmware files are unchanged. `transit-tracker.yaml` in this folder loads the official v3.3.4 configuration as a package and adds to it; `idle_sky.h` draws the sky and must stay in the same folder.

To change the hours or brightness, edit `substitutions` at the top of `transit-tracker.yaml`. The time zone is the stock setting, `America/Los_Angeles`.

## Installing

Needs ESPHome 2026.12.1 or newer. Update over Wi-Fi, using your tracker's IP address:

```bash
esphome run transit-tracker.yaml --device <tracker-ip>
```

> [!WARNING]
> **A USB upload with `esphome run` or `esphome upload` can wipe your Wi-Fi and route settings.** Some older trackers store settings at flash address `0x9000`. The full image that ESPHome writes over USB uses a different layout and overwrites that area. Updating over Wi-Fi replaces only the app.

This build does not install official updates automatically. To move to a newer stock release, change the version at the end of the `github://` line in `transit-tracker.yaml` and rebuild.

## Credit and license

Based on [Transit Tracker](https://github.com/EastsideUrbanism/transit-tracker) by Eastside Urbanism. Like the original, these changes are shared under [CC BY-NC-SA 4.0](../../LICENSE).
