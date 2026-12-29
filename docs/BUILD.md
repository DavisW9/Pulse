# Build PULSE

This beginner-friendly guide uses an ESP32-S3, a 0.96-inch I²C OLED, an analog joystick and a 3.3 V-compatible IR receiver. You do not need an IR transmitter, buzzer or extra resistors for these specific modules.

## What you need

- ESP32-S3 development board and USB data cable.
- 128 × 64 SSD1306 OLED with four I²C pins.
- Five-pin analog joystick module.
- Three-pin IR receiver rated for 3.3 V.
- Breadboard and jumper wires (choose male/female ends to match your parts).

## Wiring, step by step

**Unplug the ESP32-S3 from USB before connecting or changing wires.** Use GPIO labels printed on the board, not the physical pin number. Do not connect the modules or inputs to 5 V.

![Four-step PULSE wiring chart](wiring.svg)

### Step 1 — Set up the breadboard power rails

| ESP32-S3 pin | Breadboard |
|---|---|
| 3V3 (3.3 V) | Red positive (+) rail |
| GND | Blue/black negative (−) rail |

Every module will share these two rails.

> If your rails are split in the middle or you use both sides of the breadboard, bridge + to + and − to − separately. If you run out of GND holes, connect the negative rail to an unused five-hole strip; the other four holes in that strip become extra ground connections. Never bridge + to −.

### Step 2 — Connect the OLED

Use the labels on the display (the printed pin order varies).

| OLED label | Connect to |
|---|---|
| GND | Negative rail (−) |
| VCC | Positive 3.3 V rail (+) |
| SCL | ESP32-S3 GPIO 9 |
| SDA | ESP32-S3 GPIO 8 |

### Step 3 — Connect the joystick

| Joystick label | Connect to |
|---|---|
| GND | Negative rail (−) |
| VCC / +5V | Positive 3.3 V rail (+) |
| VRx | ESP32-S3 GPIO 4 |
| VRy | ESP32-S3 GPIO 5 |
| SW | ESP32-S3 GPIO 6 |

Even if the standard passive joystick module says +5V, power it from **3.3 V** so its analog outputs stay safe for the ESP32-S3. The sketch uses an internal pull-up for SW.

### Step 4 — Connect the infrared receiver

| Receiver label | Connect to |
|---|---|
| G / GND | Negative rail (−) |
| R / VCC | Positive 3.3 V rail (+) |
| Y / OUT | ESP32-S3 GPIO 11 |

G/R/Y match the prototype's labeled receiver module. Other IR modules can have different pin orders, supply voltage requirements or labels. Verify the actual module's specifications before applying power.

### Step 5 — Check everything before powering on

- [ ] All three modules share the ESP32's GND.
- [ ] All three modules are powered by 3.3 V, not 5 V.
- [ ] OLED SDA and SCL are connected to GPIO 8 and GPIO 9 respectively.
- [ ] Joystick VRx, VRy and SW connect to GPIO 4, 5 and 6.
- [ ] IR receiver OUT connects to GPIO 11.
- [ ] No jumper or component shorts the positive rail to the negative rail.

When the checks pass, plug in USB.

## Install the firmware

1. Install Arduino IDE 2.x.
2. In **Boards Manager**, install **esp32 by Espressif Systems**, version 3.x.
3. In **Library Manager**, install **Adafruit SSD1306**, **Adafruit GFX Library**, **Adafruit BusIO** and **IRremote by Armin Joachimsmeyer** (4.6.1 or newer, 4.x).
4. Open [PULSE.ino](../PULSE/PULSE.ino), select the serial port and choose **ESP32S3 Dev Module**.
5. For the N16R8 board, select 16 MB flash and OPI PSRAM if those match your hardware. Enable USB CDC on boot where supported. Other variants need their actual flash and PSRAM settings.
6. If the firmware exceeds the default partition size, select a larger application partition supported by the board. Back up saved IR records before changing partitions.
7. Click Upload. Keep the joystick centered while the board starts.

## Test your build

1. The PULSE startup animation and home menu should appear on the OLED.
2. Move the joystick up/down to browse; click or move right to select; move left to go back.
3. Open **Infrared → Live decoder**. Aim a working conventional IR remote at the receiver and press a button. A decoded command or signal should appear.
4. If any step fails, unplug USB before checking the wiring.

## Troubleshooting

| Symptom | Check |
|---|---|
| OLED blank | Check 3.3 V, GND, SDA on GPIO 8, SCL on GPIO 9, SSD1306 controller and I²C address (default 0x3C; some modules use 0x3D). |
| Joystick reversed | Set INVERT_X or INVERT_Y to true in the sketch. |
| Joystick stuck | Confirm GPIO 4/5/6, 3.3 V and common GND. Reboot with the stick centered. |
| No IR signals | Check receiver pinout, 3.3 V rating and GPIO 11. Use a conventional infrared remote, not a Bluetooth-only remote. |
| Compile error | Confirm ESP32 core 3.x and IRremote 4.6.1+. Report the full error and library versions. |

See the [user guide](USAGE.md) for all controls and tools. The public firmware is experimental pending complete hardware verification.
