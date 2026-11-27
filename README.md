# Watchy 7_SEG Plus (Forecast + iOS ANCS Notifications)

A customized version of the official [`sqfmi/Watchy`](https://github.com/sqfmi/Watchy) `7_SEG` watchface adding a cached 5-day weather forecast screen, iOS notification counts and previews over BLE (ANCS), runtime dark mode, and optional special-date reminders.

<table>
  <tr>
    <td align="center"><img src="screenshots/watch-face.jpeg" alt="Watch face" width="200"><br><sub>Watch Face & Alerts</sub></td>
    <td align="center"><img src="screenshots/weather.jpeg" alt="Weather forecast" width="200"><br><sub>Weather Forecast</sub></td>
    <td align="center"><img src="screenshots/alert-preview.jpeg" alt="Notification preview" width="200"><br><sub>Notification Preview</sub></td>
  </tr>
</table>

## Features

- **Classic 7-Segment Face:** Time, date, step counter, battery level, Wi-Fi/BLE indicators, and live light/dark mode toggle.
- **5-Day Weather Forecast:** Fetches OpenWeatherMap 3-hour forecast slots, caches them in RTC memory, interpolates the current temperature on the main face, and provides a dedicated forecast screen (today's high/low, calculated sunrise/sunset, next six 3-hour slots, and a 3-day outlook).
- **iOS Notifications (BLE ANCS):** Built-in ANCS implementation using the native ESP32 BLE stack (no extra ANCS library required). Wakes BLE on a deep-sleep sync schedule to fetch unread iPhone calls, messages, and alerts, displaying per-category counts on the main face, a last-3 notification preview screen, and a vibration alert when a new call arrives.
- **Quiet Hours & Battery Management:** Pauses BLE syncs and hourly vibration during configurable quiet hours (default `22:00–08:00`, displaying `Zzz...`), and schedules background forecast refreshes during quiet hours so Wi-Fi and BLE never share the radio.
- **Optional Special Dates:** Configurable birthdays and anniversaries in `settings.h` that replace the step counter with an icon and label on matching dates.

## Controls

From the main watchface:

| Button | Action |
|---|---|
| **UP** *(top-right)* | Open/close the weather forecast screen (fetches immediately if no cached forecast is available; auto-closes after ~2 minutes). |
| **DOWN** *(bottom-right, quick press)* | Open/close the last-3 notification preview screen (closes on any button press or after ~2 minutes). |
| **DOWN** *(bottom-right, hold 1 s)* | Enter **Always-On BLE mode** (`AO`) for initial iPhone pairing or live testing. |
| **BACK** *(top-left)* | Toggle Light / Dark mode. |
| **MENU** *(bottom-left)* | Open the Watchy menu (or exit Always-On BLE mode). |

## Hardware Compatibility

- **Tested on:** **Watchy v2.0** (ESP32).
- **Watchy v3 (ESP32-S3):** Not yet tested. The deep-sleep BLE sync check (`ESP_SLEEP_WAKEUP_EXT0`) and long-press/always-on button reads (`== HIGH`) currently assume ESP32 Watchy v1/v2 wakeups and active-HIGH buttons.

## Setup & Installation (Arduino IDE)

### 1. Prerequisites
- **Arduino IDE**
- **ESP32 Board Package (`esp32` by Espressif):** version **`3.x.x`**
  - *Note:* `ancs_ble.cpp` uses Arduino-ESP32 3.x Bluedroid BLE APIs (incompatible with 2.x), and ESP32 core `4.0.0+` removes `BLE2902.h` which breaks `Watchy 1.4.15`.
- **Libraries (via Arduino Library Manager):**
  - `Watchy` by SQFMI (tested with **`1.4.15`**) and its dependencies (`GxEPD2`, `WiFiManager`, `Arduino_JSON`, `NTPClient`, `Time`, RTC library)

### 2. Configure `settings.h`
Edit `settings.h`:
- Set `OPENWEATHERMAP_APIKEY` (get a free key from [OpenWeatherMap](https://openweathermap.org/api)).
- Set your location using either `CITY_ID` (default) or `LAT`/`LON` coordinates — comment out whichever one you don't use.
- Set `TEMP_UNIT` (`"metric"` for Celsius or `"imperial"` for Fahrenheit) and `GMT_OFFSET_SEC`.
- Optionally adjust `BLE_CYCLE_INTERVAL_MIN`, quiet hours (`BLE_SLEEP_START_HOUR` / `BLE_SLEEP_END_HOUR`), `FORECAST_MIN_LEFT_DAYS`, and `ENABLE_SPECIAL_EVENTS`.

### 3. Board Settings & Flash
Open `Watchy_7_SEG_Plus.ino` in the Arduino IDE and configure under **Tools**:
- **Board:** `esp32` → `Watchy`
- **Board Revision:** `Watchy v2.0`
- **Partition Scheme:** **`Huge APP (3MB No OTA/1MB SPIFFS)`** *(required to fit Wi-Fi + BLE + ANCS)*

Compile and upload over USB. Configure Wi-Fi from the watch menu (`Setup Wifi` → connect to `Watchy AP`).

## Pairing with iPhone (ANCS)

1. From the watchface, hold the **bottom-right button (DOWN)** for 1 second to enter Always-On BLE mode (`AO` appears on the watchface).
2. On your iPhone, go to **Settings → Bluetooth** and tap **`Watchy 7SEG`**.
3. Wait up to **~15 seconds** for the 6-digit passkey screen to appear on the watch, then enter/confirm the code on your iPhone and tap **Allow** if prompted to share system notifications.
4. Once paired, the pairing screen closes automatically and the **Bluetooth icon** appears on the watchface. *(If your iPhone is already paired, it skips the passkey screen and connects directly.)*
5. Press the **bottom-left button (MENU)** to exit Always-On mode and return to normal deep-sleep sync cycles.

<p>
  <img src="screenshots/pairing-mode.jpeg" alt="Always-On BLE connected mode" width="200"><br>
  <sub>Always-On BLE connected (<code>AO</code> + Bluetooth icon)</sub>
</p>

## Project Structure

```text
Watchy_7_SEG_Plus/
├── Watchy_7_SEG_Plus.ino     # Arduino sketch entry point
├── Watchy_7_SEG.h / .cpp     # Watchface UI, forecast, and BLE sync loop
├── ancs_ble.h / .cpp         # iOS ANCS BLE client and notification store
├── settings.h                # User configuration (API key, location, BLE, events)
├── icons.h                   # Status, weather, alert, and special-event bitmaps
├── forecast_icons.h          # 20x20 forecast icons
├── DSEG7_Classic_Bold_25.h   # 7-segment digit font
├── Seven_Segment10pt7b.h     # 7-segment text font
├── screenshots/              # README preview photos
├── LICENSE
└── README.md
```

## Troubleshooting

<details>
<summary><strong>Why does the screen look faded, ghosted, or washed out (especially in Dark Mode)?</strong></summary>

Minute-to-minute updates use fast partial e-ink refreshes to save battery and avoid full-screen flashing. Over time, partial refreshes can cause slight fading or ghosting — most noticeable on a dark background.

**Quick fix:** Press **BACK (top-left)** twice to switch themes (or open and close the forecast screen with **UP**) to clear the display.
</details>

<details>
<summary><strong>Why is the battery draining faster than expected?</strong></summary>

- **Exit Always-On BLE mode (`AO`):** Always-On mode keeps the ESP32 and Bluetooth continuously awake and will drain the battery in hours. Make sure `AO` is not showing on the face — press **MENU (bottom-left)** after pairing to return to deep sleep.
- **Increase the BLE sync interval:** Raise `BLE_CYCLE_INTERVAL_MIN` in `settings.h` (e.g., from `10` to `15` or `30` minutes) so Bluetooth wakes less often.
- **Keep quiet hours enabled:** Set `BLE_SLEEP_START_HOUR` and `BLE_SLEEP_END_HOUR` (default `22` to `8`) so BLE stays off overnight.
</details>

<details>
<summary><strong>Why does weather data sometimes disappear (e.g., on low battery or when plugging in USB)?</strong></summary>

The 5-day forecast is cached in **ESP32 RTC RAM** (not flash memory). RTC RAM survives normal deep sleep, but is cleared on any hardware reset:
- **Low battery voltage dip (brownout):** When the battery is low, turning on Wi-Fi or BLE draws a brief current spike that can dip voltage below the ESP32's brownout threshold and trigger a reset. The separate RTC chip keeps the time intact, so only cached weather/alerts disappear.
- **Plugging in USB:** Watchy v2.0's USB-to-serial auto-reset circuit can briefly reset the ESP32 when connected to a computer or charger.

**Quick fix:** Press **UP (top-right)** to fetch a fresh 5-day forecast immediately, or wait for the next quiet-hours background refresh.
</details>

<details>
<summary><strong>Why does a button press sometimes take a while to respond?</strong></summary>

During a scheduled Bluetooth notification sync window or a Wi-Fi weather fetch, the watch is busy running that network/BLE exchange before returning to deep sleep. Button presses won't be processed until the sync finishes — this is normal. Wait a few seconds and try pressing the button again.
</details>

<details>
<summary><strong>Why aren't iPhone notifications showing up (or why didn't "Allow Notifications" appear)?</strong></summary>

1. **Check iOS notification sharing:** On your iPhone, open **Settings → Bluetooth → `Watchy 7SEG` → (i)** and make sure **Share System Notifications** is enabled.
2. **Wait for a sync cycle:** In normal deep-sleep mode, notifications sync every `BLE_CYCLE_INTERVAL_MIN` minutes (default `10`) and pause during quiet hours (`Zzz...`). Hold **DOWN (bottom-right)** for 1 s to enter `AO` mode if you want to verify live updates immediately.
3. **Re-pair if the toggle is missing:** If **Share System Notifications** doesn't appear under `(i)` (or notifications stay blank), tap **Forget This Device** on your iPhone, hold **DOWN (bottom-right)** on the watch to enter `AO` mode, and pair again.
</details>

## Credits & License

Derived from the official `7_SEG` watchface example in [`sqfmi/Watchy`](https://github.com/sqfmi/Watchy). Licensed under the [MIT License](LICENSE).
