<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Deadline Tide

Deadline Tide is an offline-first AI Passport demo that turns approaching deadlines into a rising tide instead of a continuously ticking countdown.

## Current firmware scope

The first firmware phase includes:

- Built-in sample tasks for first boot, replaced by browser-synchronized task snapshots.
- Privacy-aware title rendering: full title, category only, busy only, or hidden.
- The nearest visible unfinished task as the default screen.
- Temporary UP/DOWN browsing with an eight-second return to the nearest task.
- OK click to return to the nearest task.
- OK double-click to open task detail.
- OK click from detail to enter completion confirmation, then OK click again to complete.
- OK long-press remains the repository-wide action for returning to the demo menu.
- Completion state persisted in an isolated NVS namespace by a worker task.
- Battery percentage in the header when the gauge is available.
- Host tests for tide stages, ordering, cycling, hidden tasks, and privacy labels.

The firmware now implements physically authorized Web Bluetooth task synchronization. Calendar authorization is still simulated in the companion browser; real Lark calendar authorization is the next backend integration.

## Bluetooth synchronization

1. Enter `Tide` on the device.
2. Long-press UP until `SYNC READY` appears.
3. Open the web configurator in desktop Chrome/Edge or Android Chrome over HTTPS or localhost.
4. Select `DeadlineTide`, then send up to eight privacy-filtered tasks.
5. The device validates CRC32, stores the complete snapshot in NVS, and reports success before the page confirms completion.

The authorization window closes after 60 seconds. Hidden tasks are never transferred. The current font supports ASCII; non-ASCII full titles are downgraded to their category label by the configurator.

## Controls

| State | UP click | DOWN click | OK click | OK double-click | OK long-press |
| --- | --- | --- | --- | --- | --- |
| Main | Previous visible task | Next visible task | Return to nearest task | Open detail | Return to menu |
| Detail | Return to main | Return to main | Open completion confirmation | No action | Return to menu |
| Confirmation | Cancel | Cancel | Complete task | No action | Return to menu |

## Build and validation

The project follows the upstream AI Passport requirements: ESP32-C3, 8 MB Flash, no PSRAM, and ESP-IDF 5.5.3.

```bash
./tools/validate.sh --static
./tools/validate.sh --firmware
```

The installable community artifact is:

```text
build/FoloToy-AI-Passport-full.bin
```

Do not upload the app-only `FoloToy-AI-Passport.bin` as a community installer.

## Install with the official Web Flasher

After `./tools/validate.sh --firmware` succeeds, open the official AI Passport Web Flasher:

```text
https://ai-passport.folotoy.cn/tools/web-flasher/
```

1. Connect the AI Passport with a data-capable USB cable.
2. In the browser device picker, select the entry containing `USB JTAG/serial debug unit`.
3. Select `build/FoloToy-AI-Passport-full.bin`.
4. Use a baud rate such as 460800 and start writing.
5. Do not enable full-device erase or clear-device-data options on a provisioned device.

The browser writes and verifies the firmware locally; the firmware file is not uploaded. `idf.py flash` is reserved for incremental developer debugging, not the normal installation path.

## Companion prototype and product specification

A companion browser prototype was used to validate multi-task editing, the desktop Gantt view, simulated system/Lark calendar import, and per-task disclosure settings. It is maintained separately from this firmware repository so the upstream-compatible source tree remains self-contained.

## Current verification

```text
Repository checks: PASS
Deadline Tide host tests: PASS
Firmware build: PASS (ESP-IDF 5.5.3)
Device tests: NOT RUN (Web Flasher verification pending)
```
