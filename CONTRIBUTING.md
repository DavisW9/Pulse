# Contributing to PULSE

Thanks for helping improve PULSE! Bug reports, documentation fixes, hardware compatibility reports and code contributions are welcome.

## Getting started

1. Fork this repository.
2. Create a feature or fix branch from `dev` (use a name such as `fix/oled-address`).
3. Follow the [build guide](docs/BUILD.md) to install dependencies.
4. Keep changes focused and update documentation when behavior or wiring changes.
5. Open a pull request against `dev` and describe your change, testing and hardware.

The `main` branch is for public releases; `dev` is for ongoing development.

## Local checks

Run these from the repository root:

```sh
python3 scripts/check_repo.py
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=huge_app PULSE
```

The second command assumes Arduino CLI and the core/libraries from the build guide are installed. The CI uses ESP32 Arduino 3.3.12 and IRremote 4.6.1 as its baseline. The N16R8 board configuration is a compile target, not a requirement for every compatible board variant.

The automated checks cover:

- Required documentation and working relative file links.
- Valid wiring SVG and consistency between documented GPIO assignments and firmware constants.
- Matching app menu and description arrays.
- Firmware compilation for ESP32-S3 using Arduino CLI.

## Test on hardware

When available, test these before submitting:

- [ ] ESP32-S3 starts and shows the OLED splash screen.
- [ ] Joystick navigation and select/back work.
- [ ] BLE and Wi-Fi discovery finish without freezing the interface.
- [ ] Aggregate channel monitoring opens and stops normally.
- [ ] IR reception, waveform display, saved signals and remote navigation work.
- [ ] If changing pin assignments, update the wiring guide and diagram.

If you do not have hardware available, state that clearly in your pull request. Passing CI does not prove hardware functionality.

## Code guidelines

Use descriptive names, keep functions focused, preserve responsiveness, and avoid blocking the display loop. Prefer 3.3 V-compatible hardware. Keep the public radio tools limited to non-disruptive discovery and aggregate diagnostics; do not add packet payload retention, authentication capture, traffic injection or features that compromise nearby devices. Receive IR only from equipment you own or are authorized to test.

## Reporting bugs

Include the board model, flash/PSRAM sizes, Arduino core and library versions, reproduction steps, expected and actual behavior, and any relevant serial output. Do not submit Wi-Fi credentials, private device identifiers, or other secrets.

No license has been selected for this repository yet. Ask the maintainer about licensing if you intend to reuse or contribute third-party code.
