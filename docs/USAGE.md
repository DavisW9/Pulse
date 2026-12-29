# Using PULSE

## Controls

| Input | Action |
|---|---|
| Up/down | Navigate menus and results |
| Right or click | Open selected category or app |
| Left | Return |
| Click within scanner | Refresh scan |

## Main menu (v3.4-dev)

The launcher has five groups, all accessible on one screen.

| Category | Tools |
|---|---|
| Wi-Fi | Network scanner, Signal meter, Signal graph, Channel scan, Packet monitor |
| Bluetooth | Device scanner, BLE terminal |
| Infrared | The six existing infrared tools |
| Games | The six existing arcade games |
| System | Settings, Device info |

Move left from a tool to its parent menu, and left again to the launcher. Infrared and Games open their existing menus directly. Navigation retains the selected category and tool when returning from a tool.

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

## Live Wi-Fi signal graph (v3.2-dev)

Open **Wi-Fi → Signal graph**, wait for the network list, and choose an access point you own or are authorized to diagnose. Click to start tracking. New samples arrive after periodic passive scans; the graph shows up to 60 recent observations in RAM. Missing access point observations appear as gaps, not zero-strength readings. Click to pause/resume; move left to exit. Access point selection and graph history are not persisted.

## BLE text terminal (v3.2-dev)

Open **Bluetooth → BLE terminal** and click to enable the local Nordic UART Service. Use a Bluetooth LE UART-compatible app on your existing phone or computer to connect to **PULSE**. The terminal accepts and displays printable text (up to 20 characters per message), and mirrors it to the USB serial monitor. It does not execute commands and is not an encrypted or authenticated communication channel.

- Up/down: choose a short canned message.
- Click: send the selected message while connected.
- In Serial Monitor at 115200 baud with newline termination, send `BLETEXT Hello PULSE` to send your own text (first 20 printable ASCII characters).
- Left: exit and stop the terminal.
- No BLE client? Click to stop advertising.

Enable it only when you want to exchange non-sensitive text with your own device; do not enter credentials.

## Settings (v3.2-dev)

Open **System → Settings** and move up/down to choose a preference. Click or move right to change it. Display contrast, auto-dim timing (off/15/30/60 seconds), animation toggle, OLED inversion and joystick X/Y inversion are stored in internal flash. Choose **Calibrate** and release the stick; the center is recalculated after a short delay. Live calibration lasts until reboot, when startup calibration is performed again. No extra components are required.

## Arcade (v3.3-dev)

Open **Games** in the launcher. Browse using up/down, then click or move right to choose a game. On the ready screen, use up/down to choose Easy, Normal or Hard; click or move right to play. During gameplay, hold the joystick click for about 0.8 seconds to pause. From the pause screen, click to resume or move left to return to the arcade list. On the result screen, click to retry or move left to return.

| Game | Controls and objective |
|---|---|
| Coil Courier | Steer in four directions, collect outlined charge nodes, wrap around the board edges and avoid your own trail. |
| Rebound Relay | Move left/right to return the ball and clear the targets at the top of the screen. |
| Circuit Run | Click or move up to jump over procedurally spaced circuit gates. |
| Labyrinth | Move in four directions through a freshly generated maze. Find the outlined goal with as few moves as possible. |
| Orbit Guard | Move left/right to defend the base. Click or move up to fire at incoming rocks. Three lives per run. |
| Pulse Reflex | Wait for the direction cue, then move the joystick in that direction quickly. Complete three correct rounds. |

Each game's best score is saved to internal flash when a new record is achieved. Labyrinth generates fresh layouts and scores moves; difficulty mainly adjusts speed or timing in the other games. No additional hardware or Arduino libraries are required.
