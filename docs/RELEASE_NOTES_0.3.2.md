# TouchpadNX 0.3.2 — experimental

TouchpadNX converts a configurable region of the Nintendo Switch touchscreen into right-stick HID input. It includes relative Trackpad and anchored Virtual Stick modes, an optional rounded in-game zone indicator, per-game profiles and English/Russian settings.

## Demo

The [real-hardware MP4 demo](https://github.com/Baslim734/TouchpadNX/releases/download/v0.3.2/TouchpadNX-demo.mp4) shows the visible touchpad zone and the in-game camera following finger movement on a Switch OLED.

## Tested configuration

- Switch OLED
- HOS 22.5.0
- Atmosphère 1.11.2
- S.T.A.L.K.E.R.: Shadow of Chornobyl

Earlier builds confirmed boot, game connection, both control modes and the corrected HUD on this configuration. Version 0.3.2 fixes microSD mounting for language and profile writes; this exact fix still needs a device retest.

## Install

Download `TouchpadNX-0.3.2-experimental.zip`, then copy the contents of its `sdcard` folder to the root of the Switch microSD and reboot into Atmosphère.

The archive installs:

```text
atmosphere/contents/00FF54504E580001/exefs.nsp
atmosphere/contents/00FF54504E580001/mitm.lst
atmosphere/contents/00FF54504E580001/flags/boot2.flag
switch/.overlays/TouchpadNX.ovl
switch/TouchpadNX/TouchpadNX-Diagnostic.nro
```

Do not install `exefs.nsp` through a title installer.

## Testing wanted

Reports from original/V1, revised/V2 and Lite consoles are especially useful. Please include the Switch model, HOS and Atmosphère versions, game, controller target, other overlays or HID-related sysmodules, and the exact result.

## Known limitations

- Experimental HID MITM implementation with partial hardware coverage.
- Revised Trackpad smoothing and physical latency need broader testing.
- Other input interception sysmodules, remappers and overlays have not been tested together with TouchpadNX.
- Opening Ultrahand closes the visible touch zone because both use the overlay slot.
- HOME, sleep/wake, controller reassignment, gyro, vibration and detached Joy-Con behavior need testing.
- Right-stick behavior still depends on the game's response curve and maximum turn speed.

## Verification

Installer SHA-256: `dec6db47addb76e22a20bb7d93a048cab81c95b9789342b690b56771e6723d09`

Host validation: 59 gesture-engine checks and 5,497 ring-history assertions passed. ARM64 sysmodule, overlay and diagnostic builds were produced and structurally verified.

The same host suites are run on Linux/GCC by GitHub Actions.

## AI disclosure

TouchpadNX was developed with substantial OpenAI Codex assistance. The project owner supplied the idea, behavior requirements, hardware tests and failure reports. Much of the implementation and documentation was AI-assisted. Independent review and testing are welcome.
