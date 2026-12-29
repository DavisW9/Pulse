# PULSE

A DIY pocket-sized ESP32-S3 wireless and infrared toolkit with a monochrome OLED interface. Built around inexpensive maker components, using Arduino IDE.

![Hardware: ESP32-S3, SSD1306, joystick and IR receiver](docs/wiring.svg)

## Features

- Animated startup, sliding app carousel and responsive joystick navigation.
- Passive BLE advertisement discovery and Wi-Fi network discovery (2.4 GHz).
- Signal-strength display and aggregate packet/channel activity monitor.
- Infrared live decoder, waveform viewer with zoom, remote tester and history.
- Save up to 12 IR records in flash, learn five navigation buttons from your own remote, and export IR pulse durations over USB.
- Automatic screen dimming, joystick calibration and device information.

PULSE is an independent maker project. It is not affiliated with commercial handheld wireless tools. The public edition does not capture or export Wi-Fi authentication frames, retain packet payloads, inject packets or transmit IR.

## Hardware

| Part | Quantity |
|---|---:|
| ESP32-S3 development board (prototype: N16R8) | 1 |
| 0.96-inch 128×64 SSD1306 I²C OLED | 1 |
| Five-pin analog joystick module | 1 |
| 3.3 V-compatible demodulating infrared receiver | 1 |
| Breadboard or perfboard, jumper wires, USB cable | As needed |

## Quick start

1. Follow the [build and wiring guide](docs/BUILD.md).
2. Install the ESP32 Arduino board package and required libraries.
3. Open [PULSE/PULSE.ino](PULSE/PULSE.ino) in Arduino IDE.
4. Select **ESP32S3 Dev Module**, configure your flash size and PSRAM, then upload.
5. Leave the joystick centered during boot. Move up/down to browse, click or move right to open, and move left to go back.

## Documentation

- [Build and wiring guide](docs/BUILD.md)
- [Using PULSE](docs/USAGE.md)
- [Firmware source](PULSE/PULSE.ino)

## Status

Experimental v3.1 public edition. The IR and animation logic has been exercised with simulated data in earlier development; this public sketch has not been fully compiled against the board libraries or verified on hardware. Build reports and hardware compatibility feedback are welcome.
