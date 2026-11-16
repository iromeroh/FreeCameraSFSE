# FreeCameraSFSE

A floating camera for Starfield (SFSE) that leaves your character exactly as it is, including seated or dancing in
furniture. Vanilla `tfc` feeds movement to the player, which gets them out of furniture.

- **Toggle**: Home (`toggle_key`). Mouse looks, WASD moves along the view, Space / C go up / down, Shift is 4x.
- Time keeps running. Menus (Esc, inventory) keep working; the camera pauses while the cursor is shown.
- Settings: `Data\SFSE\Plugins\FreeCameraSFSE.ini` (example in `config/`). Log:
  `Documents\My Games\Starfield\SFSE\Logs\FreeCameraSFSE.log`.

Split out of `player_diving` on 2026-11-16 (the diving mod keeps only its third-person underwater camera hook; its
dive keys stand down whenever the game's free-camera flag is set). CONFIRMED in game 2026-11-16 as part of that mod.

## Build, install, retire

```
cmd.exe /d /c build_windows.cmd                 (CommonLibSF/SFSE shared with RadioSFSEPlugin)
python tools\mod.py install | retire | status   (or install.cmd / retire.cmd; game closed)
```

`install` never overwrites the game's INI (restores the newest retired one if the game has none); `retire` keeps the
INI and log in `backups\retired_<date>_<time>\`.

## How it works (Starfield 1.16.244)

1. **Camera state.** `PlayerCamera::ToggleFreeCameraMode` (0x141E8D7B0, Address Library ID 113409),
   `(camera, state, freezeTime)`: enter with state 13 (FreeWalk), leave with **0x18**. Any other state while free
   re-enters free camera with the in-free-camera flag (PlayerCamera +0x2E5) still set, and the player then ignores
   movement. Vanilla `tfc` also pushes `FreeCameraInputContext` (0x1422F2630), which routes movement and exits
   furniture: we don't.
2. **Driving it.** The renderer follows the camera state, not the camera root's scene graph. FreeWalk state =
   `*(PlayerCamera + 0x188 + 8*13)`: position float3 at +0x70, pitch +0x7C (radians, positive = down, stored
   0..2pi), heading +0x80. Written every frame from our own mouse/keyboard handling.
3. **Input.** Starfield reads keyboard and mouse only through `GetRawInputData` (its only input import). An
   import-table hook hands the game zeroed mouse motion/buttons and turns key events into releases (nothing gets
   pressed, nothing sticks); Esc, the console key, the toggle key and F12 pass through, and everything passes through
   while a menu shows the cursor.

Engine evidence and the dead ends (camera root writes, ForceThirdPerson exit) are in
`player_diving/research/FINDINGS.md`, section "Floating camera".
