# PULSE

A DIY pocket-sized ESP32-S3 wireless and infrared toolkit with a monochrome OLED interface. Built around inexpensive maker components, using Arduino IDE.

![Hardware: ESP32-S3, SSD1306, joystick and IR receiver](docs/wiring.svg)

## Features

- Animated startup, a grouped launcher and responsive joystick navigation.
- Passive BLE advertisement discovery and Wi-Fi network discovery (2.4 GHz).
- Signal-strength display and aggregate packet/channel activity monitor.
- Infrared live decoder, waveform viewer with zoom, remote tester and history.
- Save up to 12 IR records in flash, learn five navigation buttons from your own remote, and export IR pulse durations over USB.
- Automatic screen dimming, joystick calibration and device information.
- Live Wi-Fi RSSI history for one locally selected access point, with missing-sample gaps and pause/resume.
- Local Nordic UART BLE text terminal with joystick-selected messages and USB text input.
- Persistent settings for OLED contrast, dim timer, inverted display, animations and joystick orientation.
- Arcade with six original OLED mini-games, adjustable difficulty, pause/resume and per-round scores (not saved).

PULSE is an independent maker project. It is not affiliated with commercial handheld wireless tools. The public edition does not capture or export Wi-Fi authentication frames, retain packet payloads, inject packets or transmit IR.

## Hardware

| Part | Quantity |
|---|---:|
| ESP32-S3 development board (prototype: N16R8) | 1 |
| 0.96-inch 128×64 SSD1306 I²C OLED | 1 |
| Five-pin analog joystick module | 1 |
| 3.3 V-compatible demodulating infrared receiver | 1 |
| Breadboard or perfboard, jumper wires, USB cable | As needed |

## Required Arduino libraries

Install these from **Tools → Manage Libraries** (or the Library Manager sidebar):

| Library | Required version |
|---|---|
| [Adafruit SSD1306](https://github.com/adafruit/Adafruit_SSD1306) | Current compatible release |
| [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library) | Current compatible release |
| [Adafruit BusIO](https://github.com/adafruit/Adafruit_BusIO) | Current compatible release |
| [IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote) by Armin Joachimsmeyer | 4.6.1 or newer (4.x) |

In **Boards Manager**, install **esp32 by Espressif Systems** (3.x) and select **ESP32S3 Dev Module**. WiFi, BLE, Wire, Preferences and FreeRTOS are included in the ESP32 package; no separate installations are needed.

## Quick start

1. Follow the [build and wiring guide](docs/BUILD.md).
2. Install the ESP32 Arduino board package and required libraries.
3. Open [PULSE/PULSE.ino](PULSE/PULSE.ino) in Arduino IDE. All firmware and games are in this single sketch file.
4. Select **ESP32S3 Dev Module**, configure your flash size and PSRAM, then upload.
5. Leave the joystick centered during boot. Move up/down to browse categories, click or move right to open a category or tool, and move left to go back.

## Documentation

- [Contributing](CONTRIBUTING.md)

- [Build and wiring guide](docs/BUILD.md)
- [Using PULSE](docs/USAGE.md)
- [Firmware source](PULSE/PULSE.ino)

## Status

Experimental v3.4 development build. The launcher now groups all existing tools under Wi-Fi, Bluetooth, Infrared, Games and System. No wiring changes or new libraries. The arcade is included in the single sketch file and does not save scores. Hardware verification of the grouped launcher is pending.
