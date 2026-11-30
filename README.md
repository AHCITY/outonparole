# Out on Parole

Small open-world crime game in C and raylib. 

## build

Run GNU Make from the project root. The release uses the raylib source tree in
`raw/raylib`, including its bundled GLFW and OpenGL loader. Use Python 3 with
NumPy for model packing and FFmpeg with libvorbis for audio packing. Both
packers generate C sources under `build/`; the game links their data into the
executable.

The Windows build was tested with raylib 6.2
(`02566453880e06bec97f5b8160fa6fe1e98397ca`), GNU Make 4.4.1 and GCC 16.2.

- Windows (MSYS2 MINGW64 shell): install GNU Make and MinGW-w64 GCC 12 or
  newer, then run `make win`. The output is `dist/OutOnParole.exe`.
  `WIN_GCC`, `WIN_AR`, `WINCC`, and `WIN_RES` override the default tools. With
  w64devkit, run `make win WIN_RAYLIB_LTO=` because its GCC omits LTO.
  Use `WIN_EXE=dist/windows-x64/OutOnParole.exe` to build beside a running copy.
- Linux (x86-64): install Clang, LLD, LLVM, GNU Make and the OpenGL, X11,
  ALSA and related development packages listed in `tools/linux.Dockerfile`.
  Run `make linux-native` or use `make linux` with Docker. The output is
  `dist/OutOnParole-linux`.
- macOS: `make` uses the existing Homebrew raylib development setup.
  `make mac` builds the arm64 release. `make dist` builds all three releases
  from the macOS cross-build environment.

Use `make PYTHON=/path/to/python3` with the desired target to select a Python
executable. Set `BLENDER` to the Blender executable if Blender is outside
`PATH`. The source archive includes the Ogg files under `assets/sfx`.

### Model inputs

The public source archive omits the prepared models and `build/assets.c`.
To recreate the local build, obtain the verified
[browser binary](https://outonparole-web.vercel.app/outonparole.wasm) and run
`python3 tools/pack.py --from-web-wasm /path/to/outonparole.wasm`. The tool
verifies the binary's SHA-256 and extracts its embedded model data unchanged.
All five sections match the desktop loader. The browser build's exact
equivalence to the original desktop model pack is unverified.

If you have the author's `build/assets.c` from the same source revision,
place it in `build/` and run `touch build/assets.c`. To regenerate it from
the prepared model files, arrange them as follows and run `make assets`.

- `raw/cars/` contains the eight prepared `car_*.glb` files
  (sedan, compact, hatchback, minivan, pickup, SUV, wagon, offroad).
  Set `CAR_MODELS` to use a different directory. The credited Sketchfab
  download requires the original preparation step before these scripts
  can use it.
- `raw/ual/Universal Animation Library[Standard]/Unreal-Godot/` contains
  `UAL1_Standard.glb`.
- `raw/ubc/Universal Base Characters[Standard]/` contains the
  `Base Characters/Godot - UE` and
  `Hairstyles/Rigged to Head Bone/glTF (Godot -Unreal)` folders with their
  glTF files and sidecars.
- `raw/guns/OBJ/` contains the Pistol_1, SubmachineGun_1 and Shotgun_1
  models and their materials. Put the helicopter at `raw/heli/heli.glb`.

### Release size

Run `make check-size SIZE_EXE=dist/OutOnParole.exe` after building a release.
Pass any accompanying files in `SIZE_FILES`, including required notices,
to measure the complete distribution. The check reports both sizes in bytes,
warns above 1,000,000 bytes and fails at 1,500,000 bytes by default.
Set `SIZE_LIMIT` to enforce a different limit.

## controls

WASD move / drive, mouse aim, LMB shoot, F get in/out, shift sprint, space jump / handbrake,
R reload, Q/E weapons, C crouch, H horn, M map, V camera, tab radio, esc pause. Gamepad works too.

The title and pause menus support the mouse, arrow keys and Enter, or
gamepad D-pad and A. Escape backs out or resumes from the pause menu.
Losing window focus pauses gameplay. Settings include volume, camera
distance, and windowed or borderless fullscreen display.

The original SVG icon in `assets/icon.svg` can also serve as a favicon
for a web port. The Windows build embeds 16, 32 and 48 pixel variants.

## Progress

Normal play saves every 30 seconds and on exit. The save restores your
location on foot, completed story missions, cash, health, armor, stashes,
inventory, time of day, camera distance and volume. An unfinished mission restarts
from its start marker. The default save is
`%LOCALAPPDATA%/OutOnParole/progress.sav` on Windows and inside
`$XDG_DATA_HOME/OutOnParole` (or `~/.local/share/OutOnParole`) on Linux.
Use `--save-file PATH` to select a separate save for a custom seed or replay.

## credits

- Characters, animations, guns: Quaternius (CC0)
- Cars: [Generic passenger car pack](https://sketchfab.com/3d-models/20f9af9b8a404d5cb022ac6fe87f21f5) by comrade1280, simplified and repainted by the original project. [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- Police helicopter: kazuma, Poly Pizza (CC0)
- Sounds: Kenney and OpenGameArt (Tabasco / Vincent Sevedge, kurt, rubberduck, StarNinjas, Joth, TinyWorlds, Till Behrend, Nocturnal_Vanguard, WuxiaScrub), CC0. Engines, sirens and ambience are synthesized in `src/audio.c`.
