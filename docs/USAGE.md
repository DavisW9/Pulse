# Using PULSE

## Controls

| Input | Action |
|---|---|
| Up/down | Navigate menus and results |
| Right or click | Open selected app |
| Left | Return |
| Click within scanner | Refresh scan |

## Infrared

Open **Infrared** to find the six IR tools:

- **Live decoder:** aim your remote, then press a button. See its protocol, address, command and bit/pulse count. Click to save.
- **Waveform:** visualize the demodulated envelope (not the optical carrier frequency). Use up/down to zoom, click to save. Longer frames may be truncated.
- **Saved remotes:** browse up to 12 records in device flash. Click to view a record, click again to confirm deletion, or move left to cancel.
- **Signal history:** browse the eight most recent distinct received signals in RAM.
- **Remote control:** click to learn five distinct remote buttons in order (up, down, left, right, select). Move right to toggle remote navigation after learning. Navigation is inactive on measurement screens to avoid interfering with testing.
- **Remote tester:** check signal reception and reset its counter with a click.

A demodulating IR receiver is receive-only. It cannot transmit or replay remote commands.

### Serial commands

Open Serial Monitor at 115200 baud with newline termination.

| Command | Purpose |
|---|---|
| IRLIST | List saved records and slot numbers |
| IRNAME 1 TV Power | Rename saved slot 1 |
| IRRAW | Print the last received IR envelope in microseconds |
| IRRAW 1 | Print the envelope saved in slot 1 |

## Wireless diagnostics

BLE and Wi-Fi discovery provide visible signal strength and standard discovery information. Packet Monitor and Channel Scan show aggregate packet counts or recent packet rates by 2.4 GHz channel. Neither monitor stores frame contents. Only use radio diagnostics where you have permission, and respect nearby people's privacy.
