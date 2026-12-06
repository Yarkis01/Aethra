<p align="center">
  <img src="assets/logo.svg" alt="Aethra" width="96">
</p>

<h1 align="center">Aethra</h1>

<p align="center"><b>Yet another homebrew menu, minus the menus.</b></p>

<p align="center">A homebrew menu for the Nintendo Switch, made to keep the common tasks within two presses.</p>

<p align="center">
  <img src="docs/screenshots/homebrew.jpg" alt="The Homebrew tab: favorites and all the homebrews of the microSD" width="800">
</p>

Aethra brings together what a modded console is used for every day: launching homebrews, copying files from the PC, installing games and checking the system. Every feature sits on one of four tabs, works with the controller and the touch screen, and asks for no submenu to reach.

<table>
  <tr>
    <td><img src="docs/screenshots/transfers.jpg" alt="The Transfers tab: MTP, FTP and UMS"></td>
    <td><img src="docs/screenshots/mtp.jpg" alt="The MTP page, connected to the PC, with its activity"></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/forwarder.jpg" alt="Customizing a forwarder before adding it to the HOME menu"></td>
    <td><img src="docs/screenshots/system.jpg" alt="The System tab: console, storage, network and performance"></td>
  </tr>
</table>

## Features

### Homebrew

- Grid of the `.nro` files of the microSD, with favorites and hidden homebrews.
- **Forwarders**: adds a homebrew to the HOME menu of the Switch, with its own name, icon (the homebrew's or a picture of the microSD), launch arguments, and an optional user choice at launch.

### Transfers

- **FTP** over Wi-Fi, with an optional user name and password and a read only mode. The root shows three folders:
  - `microSD`: the whole card; files past 4 GB are written as split files, as FAT32 requires.
  - `Install (NSP, XCI)`: a game, update or DLC dropped here is installed as it arrives, to the microSD.
  - `Album`: the screenshots and videos, one folder per game, read only.
- **MTP** over USB: the console shows up in the file explorer of the PC with the same three drives. Games can be installed to the microSD or to the console memory.
- **microSD as a USB drive**: restarts into Hekate and opens the card to the PC (UMS).
- Each page shows the transfers as they go, with their speed, and what an installed package held (game, update and its version, DLC).
- Transfers keep running behind the HOME menu when Aethra runs as an application.

### System

- Console, firmware, Atmosphère and Hekate versions, storage, battery, network and performance.
- Restart into a Hekate boot entry, or into the Hekate menu.

### Settings

- Dark, OLED and light themes, English and French, animations, sound effects, startup tab, and screen off delay.

<table>
  <tr>
    <td><img src="docs/screenshots/settings-oled.jpg" alt="The Settings tab in the OLED theme"></td>
    <td><img src="docs/screenshots/settings-light.jpg" alt="The Settings tab in the light theme"></td>
  </tr>
</table>

## Requirements

- A Switch running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
- [Hekate](https://github.com/CTCaer/hekate) for the reboot entries and the USB drive mode.
- Up-to-date sigpatches to install forwarders and games.

## Disclaimer

Aethra is provided as is, without any warranty. Modding a console, installing forwarders or games, and going online with Nintendo afterwards all carry risks: a ban from Nintendo's online services, lost or damaged data, a corrupted microSD, or a console that no longer starts. You use Aethra at your own risk, and neither its author nor its contributors can be held responsible for any ban, data loss, brick or other damage. Keep a backup of your NAND and of your microSD.

Aethra does not support piracy: only install games you own and dumped yourself.

Aethra is not affiliated with or endorsed by Nintendo. Nintendo Switch is a trademark of Nintendo.

## Installation

1. Download `aethra.nro` from the [releases](https://github.com/Yarkis01/Aethra/releases).
2. Copy it to the `switch` folder of the microSD.
3. Launch it from the homebrew menu, ideally as an application (hold R while starting a game): Aethra then has the whole memory of the console, and its transfers keep running behind the HOME menu.

Settings are kept in `sdmc:/config/Aethra/settings.ini`, next to `logs.txt`.

## Building

Aethra is written in C17 with SDL2, and built with CMake.

### Switch

With [devkitPro](https://devkitpro.org/wiki/Getting_Started) and its `switch-dev`, `switch-sdl2`, `switch-sdl2_ttf` and `switch-sdl2_image` packages:

```sh
cmake -S . -B build-switch -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-switch
```

This gives `build-switch/aethra.nro`.

### Simulator

The same code runs on a PC, where the features of the Switch are simulated. It needs SDL2, SDL2_ttf and SDL2_image:

```sh
cmake -S . -B build-pc
cmake --build build-pc
ctest --test-dir build-pc
```

## Credits

- [libnx](https://github.com/switchbrew/libnx) and [devkitPro](https://devkitpro.org), for the Switch.
- [SDL](https://www.libsdl.org), for the display, the input and the sound.
- The forwarders run a modified copy of [nx-hbloader](https://github.com/switchbrew/nx-hbloader), under the ISC license: see [loader/README.md](loader/README.md).

## License

Aethra is free software under the [GNU General Public License, version 3](LICENSE).
