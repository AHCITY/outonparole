# Experimental networking

The development probe opens a nonblocking IPv4 UDP socket for one local host and one client. It is separate from the game executable and adds zero bytes to the playable distribution. The probe binds to loopback.

Build with `cc -std=c11 -O2 tools/net_session.c tools/net_probe.c -o net_probe` on Linux. Use MinGW with the same sources and add `-lws2_32` on Windows. Run `net_probe host 39581`, then `net_probe join 127.0.0.1 39581` in a second terminal.

The fixed-length protocol uses an explicit version, big-endian fields, endpoint and ID checks, a retried handshake, ping and reply, expiry, and a best-effort disconnect. Session and player numbers correlate packets. Authentication, encryption, gameplay replication, and public internet connectivity are future work.

For gameplay, use a player-hosted authoritative session. The host can accept inputs and broadcast versioned snapshots of player and vehicle transforms, occupancy, movement state, and world time. Old snapshots can be discarded when newer ones arrive. Important events will need acknowledgement and deduplication.

Internet hosting will require an authenticated rendezvous channel and ICE connectivity checks. STUN can discover candidate addresses. Some carrier-grade NATs and firewalls will require a TURN relay. Self-hosted coturn and community-hosted signaling are options for development. Relay bandwidth and public availability remain deployment considerations. See [ICE](https://www.rfc-editor.org/rfc/rfc8445), [STUN](https://www.rfc-editor.org/rfc/rfc8489), [TURN](https://www.rfc-editor.org/rfc/rfc8656), and [UDP guidelines](https://www.rfc-editor.org/rfc/rfc8085).
