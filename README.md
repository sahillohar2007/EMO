# EMO Clock 🤖⏰

A desk companion robot built on an ESP32-S3, with an animated OLED "face," touch and button gestures, a buzzer for sound feedback, live weather, a timer, a stopwatch, and battery monitoring.

![Platform](https://img.shields.io/badge/platform-ESP32--S3-blue)
![Framework](https://img.shields.io/badge/framework-Arduino-teal)
![License](https://img.shields.io/badge/license-MIT-green)

---

## ✨ Features

- **Expressive animated face** — a library of procedurally animated eye expressions (blink, happy, angry, surprised, sleepy, confused, saccades, and more), plus a "Show All" demo mode with a synced Jingle Bells jingle
- **Mood mode** — the default idle state, cycling through time-of-day-appropriate animations (morning / day / evening / night), with a boredom sequence after 2 minutes of inactivity
- **Clock** — NTP-synced time and date display, with a manual fallback time if WiFi is unavailable
- **Weather** — live conditions pulled from OpenWeatherMap
- **Timer** — settable countdown with a repeating alarm
- **Stopwatch** — start / stop / reset with touch gestures
- **Battery monitor** — live voltage/percentage via a resistor-divider ADC read, with an automatic low-battery warning
- **Non-blocking buzzer** — melody player built on the ESP32 LEDC peripheral (boot jingle, happy fanfare, hourly chime, Jingle Bells, Happy Birthday, timer alarm)
- **Menu system** — scrollable on-device menu navigated with 4 physical buttons
- **Touch gestures** — single/double tap and long-press actions via a TTP223 touch sensor

## 🛠 Hardware

| Component | Notes |
|---|---|
| ESP32-S3 | Main controller |
| SH1106 128x64 OLED | I2C display |
| TTP223 touch sensor | Digital touch input |
| Passive buzzer | Driven via LEDC (`tone()` does not work on ESP32) |
| 4x push buttons | Selector, Inc, Menu, Set |
| Voltage divider (100k/100k) | Battery voltage sensing |

### Wiring

| Signal | GPIO |
|---|---|
| OLED SDA | 21 |
| OLED SCL | 22 |
| Touch (TTP223) | 5 |
| Buzzer + | 18 |
| Selector button | 1 |
| Inc button | 2 |
| Menu button | 4 |
| Set button | 6 |
| Battery ADC | 7 |

## 📚 Libraries

- [U8g2](https://github.com/olikraus/u8g2) — OLED display driver
- [ArduinoJson](https://arduinojson.org/) — JSON parsing for the weather API response

Install both via the Arduino Library Manager.

## ⚙️ Setup

1. Clone this repo and open `EMO_clean.ino` in the Arduino IDE (or PlatformIO).
2. Install the libraries above.
3. Set your WiFi credentials, OpenWeatherMap API key, and city in the **USER CONFIGURATION** section near the top of the `.ino` file.
4. Select an OLED driver in `config.h` (`USE_U8G2` or `USE_ADAFRUIT_SSD1306`).
5. Flash to your ESP32-S3 and go.

> ⚠️ **Note on secrets:** the WiFi password and weather API key are currently hardcoded for convenience. Before pushing changes or sharing your fork, consider moving them into a separate `secrets.h` file and adding it to `.gitignore`.

## 🕹 Controls

**Menu (long-lived UI):**
- `MENU` — open/close the menu
- `SELECTOR` — move through menu items
- `SET` — confirm selection

**Touch sensor:**
- Single tap — show clock for 5s
- Double tap — happy animation + fanfare
- Hold 5s — enter/exit timer setup, or dismiss the alarm

## 📁 Project structure

```
.
├── EMO_clean.ino        # Main firmware — modes, animations, menu, main loop
├── config.h              # Display library selection & screen dimensions
├── display_wrapper.h     # Hardware-agnostic display API (U8g2 / Adafruit_SSD1306)
└── buzzer.h               # Non-blocking melody player (ESP32 LEDC)
```

