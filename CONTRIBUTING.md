# Contributing to TouchpadNX

TouchpadNX is experimental Switch homebrew. Hardware results, focused bug reports and source review are useful even without a code contribution.

## Hardware test reports

Use the hardware test issue template and include:

- Switch model: original/V1, revised/V2, OLED or Lite.
- HOS and Atmosphère versions.
- Whether the test uses sysMMC or emuMMC, without sharing keys or private console data.
- Game name and title ID when known.
- `Handheld` or `Player 1` controller target.
- Trackpad or Virtual Stick mode and the relevant settings.
- Other overlays, controller remappers or HID-related sysmodules installed.
- Exact steps, expected behavior and observed behavior.
- The latest Atmosphère crash report when a crash occurred.

Never upload console keys, tickets, copyrighted game data or personally identifying console information.

## Useful test coverage

- Standard Switch and Switch Lite compatibility.
- Slow and fast Trackpad swipes, stops and finger lifts.
- Virtual Stick hold and release behavior.
- Physical right-stick priority and simultaneous button input.
- ZL aiming multiplier, R3 tap and Y inversion.
- Zone position, opacity and color.
- English/Russian selection and profile saving.
- HOME, sleep/wake and Joy-Con detach/reattach cycles.
- Interaction with other overlays and HID-related sysmodules.

## Code changes

Keep changes focused and explain the behavior they alter. Run the host suites before opening a pull request:

```sh
c++ -std=c++20 -Wall -Wextra -Werror -Icommon common/core.cpp tests/core_tests.cpp -o build/core_tests
c++ -std=c++20 -Wall -Wextra -Werror -Icommon tests/ring_tests.cpp -o build/ring_tests
./build/core_tests
./build/ring_tests
```

Changes affecting Atmosphère IPC, HID layout handling or overlays also need real-device validation. Disclose substantial generated-code assistance in the pull request so reviewers know where extra scrutiny may be useful.
