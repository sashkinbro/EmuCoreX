# EmuCoreX

[![License: GPL v3+](https://img.shields.io/badge/License-GPLv3%2B-blue.svg)](LICENSE)
[![Get EmuCoreX on Google Play](https://img.shields.io/badge/Google_Play-100K%2B_Downloads-414141?logo=googleplay&logoColor=white)](https://play.google.com/store/apps/details?id=com.sbro.emucorex)
[![Support EmuCoreX on Patreon](https://img.shields.io/badge/Patreon-Support%20EmuCoreX-ff424d?logo=patreon&logoColor=white)](https://www.patreon.com/c/emucore/membership)
[![Join the EmuCoreX Discord](https://img.shields.io/badge/Discord-Join%20our%20server-5865F2?logo=discord&logoColor=white)](https://discord.gg/c5EBeNRpz2)

EmuCoreX is a PlayStation 2 library, launcher, and emulator frontend for Android. It pairs a purpose-built interface with ECX 0.4, the EmuCoreX emulation core made for Android devices.

Official website: https://emucorex.web.app/

## Highlights

- ECX 0.4 emulation core: ARM64 recompilers, Vulkan and OpenGL renderers, Android only
- Home screen with cover art, game metadata, recent games, and search
- BIOS and game folder setup, with recovery when folders become invalid
- In-game overlay for renderer, aspect ratio, resolution, speedhacks, cheats, FPS, and quick actions
- Save state manager, BIOS boot, and library navigation from the side drawer
- RetroAchievements integration and a dedicated achievements screen
- Cheat management with `.pnach` import, editing, and per-game activation in overlay
- Advanced graphics and GS hack controls, including device-safe defaults for MediaTek
- Physical gamepad remapping and gamepad-aware UI flows

## Recommended Specifications

- **Chipset:** Snapdragon 855 or a comparably powerful MediaTek chipset, such as Dimensity 900 or Dimensity 1080
- **Memory:** at least 4 GB of RAM; 6 GB is recommended for more stable emulation

## Screenshots

In-game captures running on a Snapdragon 8 Elite Gen 5 device with the Vulkan renderer:

| Tekken 5 | Need for Speed: Most Wanted |
| --- | --- |
| ![Tekken 5](Screenshot/tekken-5.jpg?v=2) | ![Need for Speed: Most Wanted](Screenshot/need-for-speed-most-wanted.jpg?v=2) |

| Shadow of the Colossus | SoulCalibur II |
| --- | --- |
| ![Shadow of the Colossus](Screenshot/shadow-of-the-colossus.jpg?v=2) | ![SoulCalibur II](Screenshot/soulcalibur-ii.jpg?v=2) |

| God of War II |
| --- |
| ![God of War II](Screenshot/god-of-war-ii.jpg?v=2) |

## What This Repository Contains

This repository contains the Android app, including its UI, settings, bridge code, and native emulation core integration.

## Tech Stack

- Kotlin + Jetpack Compose
- Android DataStore
- JNI bridge to native C++
- ECX, the native C++ emulation core of EmuCoreX
- Firebase services used by the Android app

## Current App Scope

EmuCoreX version `0.6.1` currently targets Android with:

- `minSdk 29`
- `targetSdk 37`
- package id `com.sbro.emucorex`
- version `0.6.1`

## Building Locally

### Requirements

- Android Studio with Android SDK and NDK configured
- JDK compatible with the Gradle setup in this project
- A device or emulator for Android testing

### Debug Build

```powershell
.\gradlew :app:assembleDebug
```

### Release Build

```powershell
.\gradlew :app:assembleRelease
```

## Project Structure

- `app/` Android application module
- `app/src/main/java/com/sbro/emucorex` Kotlin app code
- `app/src/main/cpp/ecx` ECX emulation core
- `app/src/main/cpp/ARM_ANDROID` Native bridge between the app and the core
- `app/src/main/res` Android resources and translations

## Notes

- BIOS files and game images are not distributed with this project.
- You must use your own legally obtained BIOS files and game dumps.
- Compatibility, performance, and graphics behavior vary by device and renderer.
- Releases marked as "parallel" are identical to the primary build but use an alternate package ID to allow side-by-side installation.

## Credits

The ECX core is based on the open-source [PCSX2](https://github.com/PCSX2/pcsx2) project. Thanks to its developers.

## Support

If you want to support ongoing development:

- Google Play: https://play.google.com/store/apps/details?id=com.sbro.emucorex (100K+ downloads)
- Website: https://emucorex.web.app/
- Patreon: https://www.patreon.com/c/emucore/membership
- Discord: https://discord.gg/c5EBeNRpz2
- More apps by the author: https://play.google.com/store/apps/dev?id=7136622298887775989

## License

ECX contains GPL-licensed code from PCSX2, so this repository is distributed under the GNU General Public License v3.0 or later.

See [LICENSE](LICENSE) for details.
