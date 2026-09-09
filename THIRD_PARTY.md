# Third-party sources

TouchpadNX is distributed under GPL-2.0-only; see `LICENSE`.

| Project | Use | Source / revision | License |
| --- | --- | --- | --- |
| Atmosphère | Linked libstratosphere, build templates, modern HID MITM framework and PID-forwarding reference | [Atmosphere-NX/Atmosphere](https://github.com/Atmosphere-NX/Atmosphere/tree/cb4b882e3b176480ac57a1161a85ff175c3f162c) | GPL-2.0; retain upstream notices and bundled dependency licenses |
| MissionControl | Starting point for the sysmodule Makefile, system_module.mk and NPDM description, modified for TouchpadNX | [ndeadly/MissionControl](https://github.com/ndeadly/MissionControl/tree/d3941d433f15827de8aea116d61ea17bb61d0bcc) | GPL-2.0 |
| libtesla | Header implementation and overlay/diagnostic Makefile starting point; locally patched for caller-selected HUD geometry, input passthrough, frame delay and single buffering | [WerWolv/libtesla](https://github.com/WerWolv/libtesla/tree/f766e9b607a05e9756843cbd62b3bfb98be1646c) | GPL-2.0; see `LICENSE-libtesla` |
| libnx | Linked Switch library, HID layouts and public service functions | [switchbrew/libnx, v4.12.0](https://github.com/switchbrew/libnx/tree/v4.12.0) | zlib |
| devkitPro tools and runtime | devkitA64 compiler, newlib, switch-tools, general-tools, rules and JPEG build dependency | [devkitPro](https://devkitpro.org/) / exact package files and hashes in `dependencies.lock.json` | Individual upstream package licenses; toolchain binaries are not redistributed in the archives |

The source archive includes tracked Atmosphère, libtesla and libnx 4.12.0 source files at the above revisions, including their own notices. The libnx release commit is `7644c9b26099aa2d2145bc72a21ee24190e92085`; its license is also included as `LICENSE-libnx.md`. The diagnostic's Makefile is an adaptation of the overlay build recipe. Source code of the separately distributed compiler runtime is available from the respective upstream projects and devkitPro packages.

No Nintendo firmware, game assets, keys or game files are included. Neither Atmosphère, MissionControl nor libtesla upstream has reviewed or endorsed this prototype.
