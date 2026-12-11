# Internet multiplayer

## Host or join

On the home network, use **Multiplayer → LAN Multiplayer** to host, discover a lobby, or enter the host's IPv4 address. Direct IPv4 can also work across networks when the host is reachable on UDP port 39721.

For internet room codes, the host selects **Host Game**, enters the relay address once, and selects **Create Internet Room**. The lobby's **Copy Room Code** action gives them an invite to share with friends. Guests select **Join Game → Enter Room Code**. Set the join password on the same page before opening a password-protected room. Public rooms can also be found by players using the same relay. Internet visibility is separate from discovery on the home network.

An internet host and guests both initiate outbound UDP connections to the relay. The relay address and room code tell the game where to send packets. Home routers require no inbound configuration in relay mode.

## Run the relay

Use a machine with a reachable IPv4 address and UDP port 39721. The relay only needs Python 3.

    python3 tools/relay.py --advertise YOUR_RELAY_IPV4

The default relay serves up to 64 rooms. Each host generates a room key and a separate owner key. The optional `--private` switch uses the process's single printed invite and disables creation of rooms with other codes. Set `OOP_RELAY` in the game's launch environment to prefill a relay address. A custom port can be set with the relay's `--port` and the game's `--net-port`.

Room passwords gate admission inside the game. Use a password unique to the room. The transport uses UDP without application-layer encryption. Public deployment requires an authorized public endpoint. Keep a relay near your group to reduce latency.

## What the room shares

Rooms hold two to eight players, as configured by the host. The host broadcasts city traffic, time of day, and cooperative mission objectives. Seats are approved by the host, with one driver and one passenger per vehicle. Friends can ride together to complete vehicle missions. The host drives the story delivery vehicle and performs the laundromat objective. Nearby participants can earn mission rewards, and players can join an active objective or reconnect to their reserved slots after a short interruption.

The collision setting controls contact with other players and their occupied vehicles. The friendly fire setting enables host-checked ranged hits between players on foot. These rooms are designed for trusted groups. Character names and colors are saved locally and synchronized. Solo saves, multiplayer saves, and garages remain local to each device. Use **Pause → Save Game** before leaving.

## Design and test coverage

The relay keeps datagrams independent and compact, reuses the game's sockets on Windows and Linux, and leaves simulation authority with the room host. Direct P2P can reduce latency when both networks allow it. ICE improves direct connectivity and relies on a relay or TURN fallback where NAT traversal fails. A dedicated simulation server adds hosting CPU and requires extracting the simulation from the client. WebSocket relays reach networks that permit outbound HTTPS, with TLS integration, ordered delivery, and metered message traffic as tradeoffs. [ICE](https://www.rfc-editor.org/rfc/rfc8445.html) · [TURN](https://www.rfc-editor.org/rfc/rfc8656.html) · [Cloudflare WebSockets](https://developers.cloudflare.com/durable-objects/best-practices/websockets/)

Local controls run immediately. Remote position uses quantized snapshots, velocity-aware interpolation, adaptive buffering, and bounded extrapolation. Session and vehicle generations discard stale observations. Repeated lobby and mission state keeps progress independent of motion packet loss. [Snapshot interpolation](https://gafferongames.com/post/snapshot_interpolation/) · [State synchronization](https://gafferongames.com/post/state_synchronization/)

The local and CI tests exercise relay/direct connections and protocol capacity. A public relay deployment and a playtest through two separate internet providers are still required to verify production internet reachability.
