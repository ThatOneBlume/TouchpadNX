# Development notes

Version: 0.3.2 experimental. Partial hardware validation is complete.

## Layout and architecture

- `common/core.*`: platform-independent gesture engine and versioned configuration.
- `common/ring.hpp`: coherent snapshots of HID ring history and publication through a separate destination cursor.
- `sysmodule/`: libstratosphere HID MITM, per-resource mirrored shared memory, profile loading, control service.
- `overlay/`: libtesla settings client, SD profile writer, expiring pause lease while the menu is visible, and a non-interactive HUD mode.
- `diagnostic/`: independent touchscreen application using the same gesture engine, without controller injection.
- `tests/`: host tests for gesture behaviour and ring history.

The module intercepts `hid` command 0 for application program IDs. It forwards resource creation using the original ARUID and Atmosphere's MITM PID tag. The returned object preserves the original domain object ID. `IAppletResource::GetSharedMemoryHandle` returns a read-only client mapping of a 0x40000-byte mirror; the original mapping is read-only. Other HID commands are forwarded by the MITM framework. The module activates touchscreen input for the original application.

Up to four live applet resources are supported. Exhaustion or mapping errors currently fail resource creation; there is no transparent fallback to the original shared memory. Source layout assumptions have compile-time assertions against libnx 4.12.0, but are not proof of the firmware's runtime layout.

The worker runs approximately every 4 ms. Touch conversion uses elapsed time; interpolation is used for buffered touch samples. All known ring histories are copied, not only the newest controller sample. Destination state is written before atomic sample and header publication. Raced source reads are retried on subsequent iterations. Transformations affect only the selected controller slot, and only FullKey, Handheld, JoyDual and SystemExt common states. Single Joy-Con and Palma styles are passed through. No second controller is registered.

The global touchscreen gesture stream cannot be separated per finger. With consume-touch enabled, combined gesture states are conservatively suppressed during a captured touch and for 100 ms after it. A disabled module still mirrors HID state; removing the module is needed to restore a direct HID path.

The settings overlay can chainload the same binary in HUD mode. HUD mode uses a full-width VI strip at the configured zone height, draws the rectangle at its configured horizontal position, returns HID foreground to the game after the first draw, and disables normal libtesla input dispatch. It reads the active combo from `config/ultrahand/config.ini`, falls back to the Tesla config and then to `ZL+ZR+Down`. Current nx-ovlloader automatically restores `ovlmenu.ovl` after HUD exit. The HUD uses two RGBA4444 framebuffers. The main loop is limited to 10 Hz; after both buffers are populated, pixel drawing is skipped until enabled state, color or density changes. Disabling TouchpadNX with its sysmodule chord also closes HUD independently of overlay combo handling. The settings UI and guide are bilingual. English is used when `config/TouchpadNX/ui.ini` is absent. The settings overlay mounts `sdmc` during service initialization and unmounts it on exit; language and profile writes are rejected when mounting failed. Selecting Russian writes `language=ru` without changing live UI state or requesting any overlay lifecycle action; the user exits with B and reopens TouchpadNX.

The local libtesla source has a small functional patch: caller-provided layer geometry, optional input dispatch, an optional frame delay, selectable framebuffer count, close-before-hide handling, and Ultrahand combo parsing. Pause applies while the settings menu is visible. Other overlays do not renew its lease. There is no explicit foreground-app notification handler yet, so HOME, sleep, controller reassignment and coexistence with other HID interception modules require device tests.

## Configuration and IPC

Module ID: `00FF54504E580001`. Control service: `tpnx:cfg`.

| Command | Direction / payload |
| --- | --- |
| 0 | Output MapAlias buffer containing `Config` |
| 1 | Input MapAlias buffer containing validated `Config` |
| 2 | Output MapAlias buffer containing `Status` |
| 3 | Input uint32 pause flag, with a 1.5-second lease |

Config version 3 is an 88-byte little-endian structure shared by both Switch binaries. It appends HUD density and color to the 80-byte version 2 layout. File loading checks size, version, rectangle bounds, finite floats and supported enum values. Version 2 profiles migrate in memory with 25% cyan HUD defaults; version 1 profiles remain ignored so the 0.1.2 filtering defaults take effect. Profile filenames are uppercase 16-digit title IDs under `sdmc:/config/TouchpadNX/profiles/`. Global defaults are in `default.bin`. New application sessions start disabled; profiles also save with enabled=0. No profile binary is shipped: the compiled defaults are the initial profile, and the overlay creates files on request.

## Rebuilding

Pinned source revisions and Windows package hashes are recorded in `dependencies.lock.json`. `THIRD_PARTY.md` lists upstream licenses and sources. The source archive includes tracked Atmosphere, libtesla and libnx release sources at those revisions under `.research/`, without their build products.

On a normal devkitPro installation with devkitA64, libnx, switch-tools, general-tools and switch-libjpeg-turbo installed, set `DEVKITPRO`, `DEVKITA64` and `PORTLIBS_PATH` as usual. GNU Make, Python 3 and a POSIX shell are required. From the project root:

```sh
make -C sysmodule -j6
make -C overlay -j6
make -C diagnostic -j6
```

If using the authored-source directory without bundled dependencies, run `scripts/fetch-sources.ps1` first to obtain the three pinned source repositories. It does not overwrite an existing checkout at a different revision.

The tested build used Windows x86_64 packages, GCC 16.1.0, binutils 2.46.0, libnx 4.12.0 and GNU Make 4.4.1. `scripts/fetch-toolchain.ps1` downloads hash-pinned devkitPro packages into a portable `.toolchain/root` directory. The local `scripts/build-switch.ps1` wrapper additionally expects GNU Make in `.toolchain/root/usr/bin`, a Git for Windows shell and Python; parameters allow overriding their paths. It does not install or alter a system-wide toolchain.

Host tests can be built with any suitable C++20 compiler:

```sh
mkdir -p build
c++ -std=c++20 -Wall -Wextra -Werror -Icommon common/core.cpp tests/core_tests.cpp -o build/core_tests
c++ -std=c++20 -Wall -Wextra -Werror -Icommon tests/ring_tests.cpp -o build/ring_tests
./build/core_tests
./build/ring_tests
```

The local Windows test wrapper uses the installed MSVC 14.44 and Windows SDK 10.0.26100.0. Two suites passed: 59 core assertions and 5,497 ring assertions (many assertions exercise repeated wraparound; these are not thousands of independent scenarios).

After building, `python scripts/package.py` creates the SD archive, standalone diagnostic, complete project/upstream source archive and SHA-256 manifest in `dist/`. It verifies PFS0/NSO0/NRO0 headers, NPDM identity and required archive paths before reporting success. Packaging does not copy anything onto a Switch.

## Limits of verification

Host tests do not execute Atmosphere IPC, kernel handle transfer, native game input readers or Tesla. Successful linking does not establish compatibility with HOS 22.5.0 / AMS 1.11.2. Device testing must cover the checklist in `HARDWARE-CHECK.md`, especially domain IPC, cold boot, passthrough, sleep and concurrent input readers. Physical touch-to-camera latency and game-specific calibration remain unmeasured.

The first device boot with 0.1.0 produced two identical relative traces. Both aborted at `ams::Main()` while creating the worker thread, with SVC result `0xE001` (`InvalidPriority`). The code had passed Horizon priority 44 to `os::CreateThread`; libstratosphere expects its user scale and adds 28, resulting in invalid Horizon priority 72. Version 0.1.1 passes `os::DefaultThreadPriority` (16), resulting in the intended Horizon priority 44. This fixes the demonstrated boot abort; a subsequent device boot is still required to expose any later initialization failure.

The subsequent 0.1.1 test booted successfully and connected to S.T.A.L.K.E.R.; both input modes produced camera movement. Device feedback reported that Trackpad was visibly jerky while Virtual Stick was acceptable. The original Trackpad centered output on every repeated integer coordinate, producing a +1/0/+1/0 pulse train during slow swipes. Version 0.1.2 bridges these quantization gaps for up to 40 ms, defaults to a 24 ms low-pass time constant, reduces default acceleration to 0.20, and applies acceleration after velocity filtering. A lift still centers immediately. Version 0.2.0 added the first HUD, which did not appear on the test console and left Ultrahand inaccessible because the stock libtesla fallback combo differed from Ultrahand's default. Version 0.2.1 applies the HUD and combo changes described above; the corrected HUD has now been confirmed visible on the target console. Opening Ultrahand closes the HUD because both use the same overlay slot, and the user relaunches it from TouchpadNX after leaving the menu. Version 0.2.2 adds an in-overlay usage guide. Version 0.3.0 adds English and Russian UI selection with English as the default. Versions 0.3.0 and 0.3.1 both crashed during language selection. The first report's PC offset `0x3BA94` resolves to `pthread_mutex_lock`, adjacent to `mkdir` at `0x3BA14`, confirming that the failure occurred on the unmounted `sdmc` filesystem path before overlay lifecycle handling. Version 0.3.2 mounts the card and keeps the normal B-button exit. Device validation of the revised Trackpad response and corrected language switch remains pending.
