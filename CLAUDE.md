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
python tools/preview/preview.py                  # render the screen layout to PNG on the host
```

- Claude can build the firmware to make sure that it compiles.
- Do not upload firmware (`-t upload`). Do not open the serial monitor. The user does these steps.
- There are no tests. The build and the host preview are the only automatic checks.
- The host preview needs Python with the `ziglang` and `pillow` packages. It compiles `src/ui.cpp` with Adafruit GFX (32-bit target) and writes PNG files to `tools/preview/out/`. Sample data is in `tools/preview/preview.cpp`.
- After each change to the layout, run the preview and examine the PNG files.

## Program flow

The program runs once in `setup()`. `loop()` is empty.

- `src/main.cpp`: WiFi, HTTPS requests, JSON parsing, sleep. It fills the `UiData` struct.
- `src/ui.h`, `src/ui.cpp`: the screen layout. These files use only `Adafruit_GFX` and `UiData` (no JSON, no Arduino `String`). Thus the host preview can compile them.

1. Wake up from deep sleep. Wait 1 s for the serial monitor. Increment `bootCount` (kept in RTC memory).
2. Set the default deep sleep time (`deepSleepSeconds` = `TIME_TO_SLEEP`). The failure paths use this time.
3. Initialize the display with `init_display()`. Connect to WiFi (15 s timeout).
4. Synchronize time with NTP (`sync_clock_for_tls()`). TLS certificate validation needs the correct time.
5. Get AQI data (POST) and weather data (GET) with `fetch_data()`. Each request has 3 attempts.
6. Get the 24-hour forecast (GET `forecast/hours:lookup`, 2 attempts). `forecast_url()` makes the URL from `WEATHER_URL`. An ArduinoJson filter keeps only the chart fields. If this request fails, the chart shows "FORECAST N/A".
7. Turn off WiFi. Adjust the wake-up timer with `configure_wakeup_timer()`. Fill `UiData`. Draw the screen with `ui_draw_dashboard()`.
8. Refresh the display with `display.display(true)`.
9. Go to deep sleep with `begin_sleep()`: `TIME_TO_SLEEP` (600 s), or 8 hours between 00:00 and 04:00.

If WiFi fails, the device shows `ui_draw_offline()`. If the AQI or weather request fails, it shows `ui_draw_error()`. Then it goes to sleep for `TIME_TO_SLEEP`.

## Screen layout

Terminal / HUD style, 480x800 portrait, black and white only. Dither patterns replace gray. From top to bottom:

- Header bar (inverted): date and time of the data.
- NOW: condition icon, large temperature, feels-like (half size), condition text (2 lines maximum), 24 h high/low, 24 h precipitation.
- SENSORS: 2x2 grid with segmented gauges: humidity, cloud cover, precipitation probability, wind (with compass and gust).
- NEXT 24H: temperature line with min/max markers, precipitation probability bars, night shading.
- AIR QUALITY: Universal AQI (100 = best), category, dominant pollutant, 6 pollutants with level pips.
- Status bar (inverted): battery, RSSI, boot count, next update time.

All y positions are constants at the top of `ui.cpp`.

## Configuration

- `src/config.h` has the WiFi credentials, API keys, and coordinates. This file is in `.gitignore`.
- Do not commit `src/config.h`. Do not show its values in output.
- `src/config.example.h` is the template. When you add a new setting, add it to the template too.
- `GOOGLE_ROOT_CA` contains the Google Trust Services root certificates (GTS R1, R4).

## Display modes

- The firmware uses only the 3-color driver `GxEPD2_750c_Z08`, through the subclass `EPD_750c_Z08` in `main.cpp`.
- This panel revision needs approximately 40 s for a full refresh at room temperature (not 18 s as in the library comments).
- The busy wait stops at 20 s (`EPD_REFRESH_STOP_US`). Then `begin_sleep()` sends power off (0x02) while the refresh continues. "Busy Timeout!" in the log is correct.
- The controller then continues the waveform to the end (BUSY stays LOW, `_PowerOff` takes approximately 20 s), but the drive voltages are off. Thus the last part of the waveform, which makes black areas gray, has no effect.
- Result: sharp black text. The firmware does not use red. Do not increase the timeout.
- Tests with a full 40 s refresh gave a gray image: forced temperature (0xE0/0xE5), PLL (0x30), VCOM DC (0x82), and booster (0x06). PLL, VCOM DC, and booster had no effect.
- Partial mode (`display(true)`) and full mode (`display(false)`) have the same refresh time.
- The MCU goes to light sleep while BUSY is LOW (`epd_busy_light_sleep`). USB serial output can stop during this time.
- Do not use the B/W driver `GxEPD2_750_T7` on this panel. The panel OTP has only the 3-color waveform. The test result was a black background, red text, and no decrease in refresh time.
- A custom B/W LUT in the controller registers (KWR mode, REG = 1, shake + drive, 2.5-12 s) was tested. The image quality was not acceptable.

## Constraints

- **Battery life is important.** Keep the awake time and the WiFi-on time to a minimum. For each change, think about the power consumption.
- **Partition table is `huge_app.csv`** (3 MB application, no OTA). Flash use is approximately 40% (1 264 289 of 3 145 728 bytes). Examine the flash usage after each build.
- **The time zone is hard-coded to UTC+1** in `parse_iso_datetime()`. There is no DST correction. This is a known limitation. The forecast hours use `displayDateTime` from the API (local time of the location).
- **Commit only when the user tells you to.** Do not push without a user instruction.

## Assets

- `src/weather_icons.h`: weather icons, 128x128, 1 bit. `ui.cpp` draws them in `draw_condition_icon()`.
  - Generator: `python tools/icons/gen_icons.py` (needs `pillow`). It writes `src/weather_icons.h` and the review sheet `tools/icons/out/sheet.png`.
  - Do not edit `weather_icons.h` manually. Change the generator and run it again. Then examine the sheet and the host preview.
  - Style: line icons similar to the Ubuntu (Yaru) symbolic icons. One stroke width (9 px), round caps, a 6 px gap around each front shape. A filled cloud means heavy precipitation.
  - The generator draws at 4x scale, then reduces the image and applies a 50% threshold.
  - Icons: clear, partly cloudy, mostly cloudy, showers (each with a night version), cloudy, windy, light rain, rain, heavy rain, thunder, light snow, snow, heavy snow, rain and snow, hail.
- `src/images.h`: other 1-bit icons in PROGMEM. Include this file only in `ui.cpp` (it defines arrays). Draw them with `bitmap_inv()` in `ui.cpp`.
  - 32x32: humidity, cloud cover, wind, precipitation icons (not used now).
  - 122x122: `offline` (WiFi error screen).
  - Converter: https://www.e-paper-display.com/imagetoepd.html
- `src/fonts/UM_*.h`: Adafruit GFX fonts from Ubuntu Mono (Ubuntu Font Licence 1.0). Include them only in `ui.cpp`.
  - `UM_Temp`: 166 px Bold, only `+ , - . / 0-9`, zero without the dot. The degree sign is a ring that `ui.cpp` draws.
  - `UM_Feels`: 83 px Bold, same glyphs as `UM_Temp` (half size) for the feels-like value.
  - `UM_Bold42`, `UM_Bold26`, `UM_Reg21`, `UM_Reg16`: 0x20-0x7F. Glyph 0x7F is the degree sign (`DEG` in `ui.cpp`).
  - The pixel sizes give the same cap height and advance as the old JetBrains Mono fonts (36, 22, 18, 14 px). `ui.cpp` gets the digit height from the font (`cap_h()`).
  - Generator: `tools/fonts/gen_font.py <ttf_dir> src/fonts` (needs `freetype-py`). The TTF files are in https://github.com/google/fonts/tree/main/ufl/ubuntumono.
  - The generator uses the hinted monochrome render. Do not use a threshold on the anti-aliased render: it gives stems of different widths.
- `src/JetBrainsMono_*.h`: old fonts. They are not used. They can be removed.
- `res/img/`: source BMP files of the old weather icons. They are not used. They can be removed.
- `src/image800.h` (4.6 MB) and `src/image800r.h` are not used. Do not read these files completely. They can be removed.

## Known work items

- The `offline` icon is not in the style of the weather icons. It can be added to `tools/icons/gen_icons.py`.
