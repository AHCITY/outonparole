# Out on Parole

**A GTA-inspired open-world game under 1.5 MB.**

Built in C with raylib. Explore the city on foot or by car, play story missions, pick up taxi fares, and follow a route to your objective or to a waypoint you place.

![The waterfront in daylight](docs/screenshots/coast.webp)

## Launch

Download the executable for your system from [GitHub Releases](https://github.com/AHCITY/outonparole/releases). On Windows, run the `.exe`. On Linux x64, run `chmod +x OutOnParole-linux-x64` and then `./OutOnParole-linux-x64` from a graphical session. Required game assets are embedded. The [build instructions](docs/build.md) cover Windows, Linux, and macOS.

Choose **New Game** to start at the police station. To create a checkpoint, use **Pause â†’ Save Game**. **Continue** restores saved progress and applies any outstanding hospital or arrest recovery. Graphics and audio settings are saved separately.

Look for the garage icon near the police station. Stop nearby and press **G**, then use the arrows and **Enter** to store or retrieve a car. Each save has its own two slots, including vehicle condition, paint, and headlight setting. Double-click the garage icon on the full map for directions.

Stop near any **Respray** marker to change your car’s paint for **$55**. A nearby pursuit can block service.

A full in-game day takes about seven minutes of active play. All graphics presets render at native resolution. Lower presets reduce shadow, lighting, and effects work.

## Controls

| Input | Action |
| --- | --- |
| WASD, mouse | Move or drive, look and aim |
| F, Space | Enter or exit a vehicle, jump or handbrake |
| Shift, C or Ctrl | Sprint, crouch |
| Left or right mouse, R, Q or E | Fire or aim, reload, switch weapons on foot |
| E, H while driving | Horn, toggle headlights |
| G, V | Open the nearby garage, camera distance |
| M, Esc or P, F11 | Hold to view the map, pause, fullscreen |
| F2 | Open the optional sandbox cheat prompt |

Open **Map** from the pause menu. Drag with the left mouse button to pan, scroll to zoom, double-click a location or road to set a waypoint, and right-click to clear it. Hover over a location icon to see its name. Enable **Show FPS** under Settings to display a live frame-rate counter. The game also supports a gamepad.

## Multiplayer

Host a two- to eight-player room or join with a room code. Choose your character's name, outfit, and skin tone before entering the city. The host sets the player limit, visibility, password, collision, and friendly fire.

Players share traffic, time of day, and host-led mission objectives. Enter an occupied player vehicle to ride as a passenger. Press **F3** for a personal car. Save your own progress and garage through **Pause → Save Game**.

LAN discovery works on the home network. Internet room codes use a reachable UDP relay. See the [internet setup guide](docs/relay.md), [v2.4 changes](docs/v2.4.0.md), and [1080p benchmarks](docs/performance-v2.2.md).

## Screenshots

| On foot | Driving |
| --- | --- |
| ![Walking downtown with the HUD visible](docs/screenshots/on-foot.webp) | ![Driving past Pawn Kings with the HUD visible](docs/screenshots/driving.webp) |
| ![Traffic with the HUD hidden](docs/screenshots/vehicle-clear.webp) | ![Downtown under warm streetlights](docs/screenshots/night-street.webp) |

## Credits

Original game and engine by [shaydex-codes](https://github.com/shaydex-codes/outonparole). The upstream source has no published license. Fork development, gameplay expansion, and technical refinement by [AHCITY](https://github.com/AHCITY).

- Quaternius created the characters, animations, and guns (CC0).
- comrade1280 created the [Generic Passenger Car Pack](https://sketchfab.com/3d-models/20f9af9b8a404d5cb022ac6fe87f21f5). The original project simplified and recolored the cars. [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- kazuma created the police helicopter model via Poly Pizza (CC0).
- Sound effects come from Kenney and OpenGameArt contributors Tabasco (Vincent Sevedge), kurt, rubberduck, StarNinjas, Joth, TinyWorlds, Till Behrend, Nocturnal_Vanguard, and WuxiaScrub (CC0). Engines, sirens, and ambience are synthesized.
- The v2.0 release icon adapts the [Tabler car icon](https://github.com/tabler/tabler-icons/blob/main/icons/outline/car.svg). [MIT license](assets/LICENSE-Tabler.txt)
