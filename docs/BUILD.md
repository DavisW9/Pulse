# Build PULSE

## Parts and safety

Disconnect USB power before wiring. Confirm the OLED and IR module operate at 3.3 V and check their printed pin labels against their datasheets. ESP32-S3 GPIO pins are not 5 V tolerant. Do not connect 5 V to an ADC or signal input.

## Wiring

Use the ESP32-S3 development board's **3.3 V** output for the positive rail and **GND** for the negative rail. Join split breadboard rails with jumpers if necessary.

| Module | Pin label | ESP32-S3 |
|---|---|---|
| OLED | VCC | 3.3 V |
| OLED | GND | GND |
| OLED | SDA | GPIO 8 |
| OLED | SCL | GPIO 9 |
| Joystick | VCC or +5V | 3.3 V (not 5 V) |
| Joystick | GND | GND |
| Joystick | VRx | GPIO 4 |
| Joystick | VRy | GPIO 5 |
| Joystick | SW | GPIO 6 |
| IR receiver | G / GND | GND |
| IR receiver | R / VCC | 3.3 V |
| IR receiver | Y / OUT | GPIO 11 |

The G/R/Y labels are for the prototype receiver; module pinouts vary. If your receiver has different markings, verify the pinout before applying power.

## Software

1. Install Arduino IDE 2.x.
2. In Boards Manager, install **esp32 by Espressif Systems**, version 3.x.
3. In Library Manager install **Adafruit GFX Library**, **Adafruit SSD1306** and **IRremote by Armin Joachimsmeyer** (4.6.1 or newer, 4.x). Allow Arduino IDE to install dependencies.
4. Open `PULSE/PULSE.ino`. Select the serial port and **ESP32S3 Dev Module**.
5. For N16R8 boards use 16 MB flash and OPI PSRAM, if those match your hardware. Enable USB CDC on boot where supported. Other variants need their actual flash/PSRAM settings.
6. If the program exceeds the default application partition, choose a larger application partition supported by your board. A partition change can erase previously stored settings, so back up any saved IR records first.
7. Upload, then leave the joystick at rest for automatic calibration during boot.

## Troubleshooting

| Symptom | Check |
|---|---|
| OLED blank | Confirm power, SDA/SCL, common GND, SSD1306 controller, and I²C address (default 0x3C; some modules use 0x3D). |
| Joystick reversed | Set INVERT_X or INVERT_Y to true in the sketch as needed. |
| Joystick stuck | Power it from 3.3 V, confirm ADC pins and reboot with stick centered. |
| No IR signals | Check receiver orientation, power and GPIO 11. Test using a known working conventional IR remote (not a Bluetooth-only remote). |
| Missing BLE/Wi-Fi results | Scan nearby devices you own; devices may not be advertising and scans only cover 2.4 GHz Wi-Fi. |
| Compile error | Confirm ESP32 core 3.x and IRremote 4.6.1+; share the full compiler error and library versions. |

The public firmware does not require a buzzer, transmitter, SD card or external battery.
