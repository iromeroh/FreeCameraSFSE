# FreeCameraSFSE

A floating camera for Starfield that leaves your character exactly where they are, even while seated or dancing in
furniture. The vanilla free camera (`tfc`) passes movement to your character and pulls them out of furniture; this
one doesn't.

## Features

- One key to detach the view and return to it
- Mouse look and free flight, with a fast mode
- No movement or look input reaches your character while the camera floats
- The HUD is hidden while the camera floats (also seated at the helm or in scanner mode) and comes back when you
  leave it
- Menus (Esc, inventory, ...) keep working; the camera pauses while a cursor is shown
- Time keeps running, so scenes and animations go on while you watch

## Requirements

- Starfield 1.16.244 (Steam)
- [Starfield Script Extender (SFSE)](https://github.com/ianpatt/sfse)
- Address Library for SFSE Plugins

## Installation

With a mod manager, install the release archive as usual. Manually, copy its `Data` folder into your Starfield
folder (next to `Starfield.exe`) and merge it with the existing one:

```
Data\SFSE\Plugins\FreeCameraSFSE.dll
Data\SFSE\Plugins\FreeCameraSFSE.ini
```

To uninstall, delete those files.

## Controls

| Key | Action |
|---|---|
| Home | Toggle the free camera |
| Mouse | Look around |
| W / A / S / D | Move along the view |
| Space / C | Up / down |
| Shift (hold) | 4x faster |

## Configuration

`Data\SFSE\Plugins\FreeCameraSFSE.ini` (see [config/FreeCameraSFSE.ini.example](config/FreeCameraSFSE.ini.example)):

| Key | Meaning | Default |
|---|---|---|
| `enabled` | `true` / `false` | `true` |
| `toggle_key` | a letter, or a virtual-key code | `0x24` (Home) |
| `speed` | flight speed, metres per second | `3.0` |
| `mouse_sensitivity` | radians per mouse count | `0.0025` |
| `hide_hud` | hide the HUD while the camera floats (menus and the console still show) | `true` |

Log: `Documents\My Games\Starfield\SFSE\Logs\FreeCameraSFSE.log`

## Building

Requirements: Windows, Visual Studio 2022 (Desktop development with C++), CMake 3.21+, Git.

1. Get the dependencies into `external/`. These are the revisions the release was built with:

   ```
   git clone https://github.com/libxse/commonlibsf external/commonlibsf
   git -C external/commonlibsf checkout 84f8589b15a6d588d28da16baa7459a1fc414ea7
   git -C external/commonlibsf submodule update --init --recursive
   git -C external/commonlibsf/lib/commonlib-shared checkout af93af74e9a572aa2af9b10ea9fdd73bf80b3c9c

   git clone https://github.com/ianpatt/sfse external/sfse
   git -C external/sfse checkout v0.2.21
   ```

   To use checkouts elsewhere, set `COMMONLIB_DIR` and `SFSE_DIR` before building.

2. Build:

   ```
   build_windows.cmd
   ```

   The plugin is written to `build-vs\Release\FreeCameraSFSE.dll`.

## How it works

1. **Camera state.** `PlayerCamera::ToggleFreeCameraMode` (Address Library ID 113409), `(camera, state,
   freezeTime)`: enter with state 13 (FreeWalk), leave with `0x18`. Any other state while free re-enters free camera
   with the in-free-camera flag (`PlayerCamera` +0x2E5) still set, and the player then ignores movement. Vanilla
   `tfc` also pushes `FreeCameraInputContext`, which routes movement to the player and exits furniture; this plugin
   doesn't.
2. **Driving it.** The renderer follows the camera state. FreeWalk state = `*(PlayerCamera + 0x188 + 8*13)`:
   position float3 at +0x70, pitch +0x7C (radians, positive = down), heading +0x80, written every frame from the
   plugin's own mouse and keyboard handling.
3. **Input.** Starfield reads keyboard and mouse only through `GetRawInputData`. An import-table hook hands the game
   zeroed mouse motion and buttons and turns key events into releases, so nothing gets pressed or sticks. Esc, the
   console key, the toggle key and F12 pass through, and everything passes through while a menu shows the cursor.
4. **HUD.** Hidden the way the console's `ToggleMenus` (`tm`) does it: `UI::ShowMenus` (ID 130443) plus the
   menus-visible event (ID 130602). It shows again while a menu or the console is up, and is restored
   to its previous state when the camera returns.

## License

GPL-3.0. See [LICENSE](LICENSE).
