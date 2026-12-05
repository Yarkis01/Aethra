# Aethra — Nintendo Switch homebrew menu

## Goal

Homebrew utility (.nro) for modded Switch consoles, designed from scratch, with a modern and simple UX to bring together the common console management tasks. Born from a frustration with existing homebrew menus: their graphical interface is well made, but navigation is complex and features are buried in menus. Aethra is a complementary alternative, not a replacement.

**Top priority: the UX.** Common features in 2 steps at most, consistent controller + touch navigation, no needless submenus.

## Planned features (in roadmap order)

1. SDL2 graphics foundation + design system (tiles, light/dark theme, animations)
2. Navigation (controller + touch)
3. Home + system information (storage, battery, firmware, environment)
4. Reboot to Hekate UMS (Erista and Mariko)
5. FTP
6. MTP (essential feature, but the riskiest: integrate `libhaze` rather than rewrite the protocol; check the licenses of existing projects before reusing code)
7. Game management (installed titles, updates, required versions)
8. microSD file explorer
9. Save management (export, import, restore)

## Stack

- C17, SDL2 + SDL2_ttf + SDL2_image (no SDL2_gfx: rounded corners, shadows and gradients through pre-rendered textures and 9-slice)
- libnx, devkitPro (devkitA64), CMake
- GitHub Actions to build the .nro files
- Switch target + PC simulator (Switch features are simulated on desktop)

## Architecture (deliberately light at first)

```
src/
├── app/
├── features/        (one folder per feature, empty at first)
├── ui/              (components, layouts, rendering, navigation, theme)
├── platform/        (switch/ and desktop/: init, input, paths, system)
├── shared/
└── main.c
```

Mandatory separations from the start: `platform/` (Switch or desktop) and `ui/`. No abstraction layers (ports/interfaces) per feature before there is a second real backend. Explicit memory management, KISS/YAGNI.

## Environment (already installed, Windows + MSYS2)

- **MSYS shell**: Switch build. devkitPro installed in `/opt/devkitpro`, `DEVKITPRO` and `PATH` (devkitA64/bin, tools/bin) set in `~/.bashrc`. Installed packages: `switch-dev`, `switch-sdl2`, `switch-sdl2_ttf`, `switch-sdl2_image`, `make`, `cmake`, `git`, `zip`. Building a sample (.nro) was validated and tested on the console.
- **UCRT64 shell**: PC simulator build. Installed packages: gcc, cmake, ninja, pkgconf, SDL2, SDL2_ttf, SDL2_image.
- Do not mix the two shells (wrong toolchain otherwise). Builds in separate folders: `build-switch/` and `build-pc/`.
- Project on a different drive than MSYS2: reachable through `/d/...` in both shells. No spaces or accents in the path.

## Points of attention

- On PC, MSYS2 provides `sdl2-compat` (SDL2 API on top of SDL3), while the Switch uses the real SDL2 2.28.5. Rendering and events may differ slightly: only use the classic SDL2 API, and validate on the console.
- When launched from a homebrew menu in applet mode, available memory is limited: keep the application light.

## First step (to do)

Create the skeleton: a single `CMakeLists.txt` that detects Switch/PC, `src/main.c` with an SDL2 window and main loop, a minimal `platform/` layer (desktop + Switch), and a home page with a grid of rounded tiles (pre-rendered textures), animated focus with the controller and touch, light/dark theme. Check that the same code builds and runs on PC (UCRT64 shell) and on Switch (MSYS shell, `.nro`).

## Working preferences

Propose changes in discussion before modifying existing files. Be frank when an idea is bad rather than accommodating.
