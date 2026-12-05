# CLAUDE.md

This file gives instructions to Claude Code for this repository.

## Writing rules

- Write all text in English. Use ASD-STE100 Simplified Technical English.
- This rule applies to CLAUDE.md, code comments, log messages, and commit messages.
- Use short sentences. Use one instruction in each sentence.
- Use the active voice. Use approved STE words where possible.

## Project summary

The device is a battery-powered weather and air-quality display.

- MCU: Seeed XIAO ESP32-C3 (Arduino framework, PlatformIO).
- Display: 7.5" 3-color e-paper (GxEPD2_750c_Z08, 800x480, rotation 3).
- Data: Google Weather API and Google Air Quality API, through HTTPS.
- Libraries: GxEPD2, Adafruit GFX, ArduinoJson v7.

## Commands

`pio` is not in PATH. Use the full path:

```sh
~/.platformio/penv/Scripts/pio.exe run          # build
```

- Claude can build the firmware to make sure that it compiles.
- Do not upload firmware (`-t upload`). Do not open the serial monitor. The user does these steps.
- There are no tests. The build is the only automatic check.

## Program flow

All logic is in `src/main.cpp`. It runs once in `setup()`. `loop()` is empty.

1. Wake up from deep sleep. Wait 1 s for the serial monitor. Increment `bootCount` (kept in RTC memory).
2. Set the default wake-up timer (`TIME_TO_SLEEP`). The failure paths use this timer.
3. Initialize the display with `init_display()`. Connect to WiFi (15 s timeout).
4. Synchronize time with NTP (`sync_clock_for_tls()`). TLS certificate validation needs the correct time.
5. Get AQI data (POST) and weather data (GET) with `fetch_data()`. Each request has 3 attempts.
6. Turn off WiFi. Adjust the wake-up timer with `configure_wakeup_timer()`. Draw the screen.
7. Refresh the display with `display.display(true)`.
8. Go to deep sleep with `begin_sleep()`: `TIME_TO_SLEEP` (600 s), or 8 hours between 00:00 and 04:00.

If WiFi or a request fails, the device shows an error screen and goes to sleep for `TIME_TO_SLEEP`.

## Configuration

- `src/config.h` has the WiFi credentials, API keys, and coordinates. This file is in `.gitignore`.
- Do not commit `src/config.h`. Do not show its values in output.
- `src/config.example.h` is the template. When you add a new setting, add it to the template too.
- `GOOGLE_ROOT_CA` contains the Google Trust Services root certificates (GTS R1, R4).

## Display modes

- The firmware uses only the 3-color driver `GxEPD2_750c_Z08`. A full refresh takes approximately 18 s.
- Do not use the B/W driver `GxEPD2_750_T7` on this panel. The panel OTP has only the 3-color waveform. The test result was a black background, red text, and no decrease in refresh time.
- A faster refresh needs a custom LUT in the controller registers. This is not tested.

## Constraints

- **Battery life is important.** Keep the awake time and the WiFi-on time to a minimum. For each change, think about the power consumption.
- **Flash is 93% full** (1 216 151 of 1 310 720 bytes on `master`). Large bitmaps or fonts can cause the build to fail. Examine the flash usage after each build.
- **The time zone is hard-coded to UTC+1** in `parse_iso_datetime()`. There is no DST correction. This is a known limitation.
- **Commit only when the user tells you to.** Do not push without a user instruction.

## Assets

- `src/images.h`: 1-bit icons in PROGMEM. Draw them with `display.drawInvertedBitmap(...)`.
  - 128x128: main weather condition icons.
  - 32x32: humidity, cloud cover, wind, precipitation icons.
  - Converter: https://www.e-paper-display.com/imagetoepd.html
- `src/JetBrainsMono_*.h`: Adafruit GFX fonts.
- `res/img/`: source BMP files for the icons.
- `src/image800.h` (4.6 MB) and `src/image800r.h` are not used. Do not read these files completely. They can be removed.

## Known work items

- The 50x50 icons (`moderate_rain`, `heavy_rain`, `thunderstorm`, `thunderstorm_n`) must be removed. Replace them with 128x128 icons.
- Icons are missing for `RAIN_AND_SNOW`, `LIGHT_SNOW_SHOWERS`, and `LIGHT_SNOW`. Now these conditions use `cloud_snow`.
- `snow_prob` in `images.h` has an incorrect declaration (`= PROGMEM{`).
