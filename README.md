# Out on Parole

A compact, early-2000s-style open-world game built in C with raylib. Explore the city on foot or by car, play story missions, pick up taxi fares, and follow a route to your objective or to a waypoint you place.

![The waterfront in daylight](docs/screenshots/coast.webp)

## Launch

Extract the Windows x64 build and run **OutOnParole.exe**. The complete build, including credits and license notices, is **1,172,872 bytes** unpacked or **832,019 bytes** as a ZIP. Required game assets are embedded. See the [build instructions](docs/build.md) for Windows, Linux, and macOS.

Choose **New Game** to start at the police station. To create a checkpoint, use **Pause → Save Game**. **Continue** restores saved progress and applies any outstanding hospital or arrest recovery. Graphics and audio settings are saved separately.

## Controls

| Input | Action |
| --- | --- |
| WASD, mouse | Move or drive, look and aim |
| F, Space | Enter or exit a vehicle, jump or handbrake |
| Shift, C or Ctrl | Sprint, crouch |
| Left or right mouse, R, Q or E | Fire or aim, reload, switch weapons |
| H, V | Horn, camera distance |
| M, Esc or P, F11 | Hold to view the map, pause, fullscreen |
| F2 | Open the optional sandbox cheat prompt |

Open **Map** from the pause menu to zoom with the wheel, pan with the middle mouse button, and set or clear a road waypoint with left or right click. The game also supports a gamepad.

## Screenshots

| On foot | Driving |
| --- | --- |
| ![Walking downtown with the HUD visible](docs/screenshots/on-foot.webp) | ![Driving past Pawn Kings with the HUD visible](docs/screenshots/driving.webp) |
| ![Traffic with the HUD hidden](docs/screenshots/vehicle-clear.webp) | ![Downtown under warm streetlights](docs/screenshots/night-street.webp) |

## Credits

Original game by [shaydex-codes](https://github.com/shaydex-codes/outonparole). The upstream source has no published license.

- Quaternius created the characters, animations, and guns (CC0).
- comrade1280 created the [Generic Passenger Car Pack](https://sketchfab.com/3d-models/20f9af9b8a404d5cb022ac6fe87f21f5). The original project simplified and recolored the cars. [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- kazuma created the police helicopter model via Poly Pizza (CC0).
- Sound effects come from Kenney and OpenGameArt contributors Tabasco (Vincent Sevedge), kurt, rubberduck, StarNinjas, Joth, TinyWorlds, Till Behrend, Nocturnal_Vanguard, and WuxiaScrub (CC0). Engines, sirens, and ambience are synthesized.
