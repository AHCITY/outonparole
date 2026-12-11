"""Bounded IPv4 UDP room relay for Out on Parole."""
import argparse
from dataclasses import dataclass, field
from ipaddress import IPv4Address
import os
import secrets
import socket
import struct
import time

WIRE = struct.Struct("!4sBBBB16s")
GAME = struct.Struct("!4sBBBBIII")
REGISTER, ACK, DATA, HOST_DATA, BYE, FIND, FOUND, CLOSED = range(1, 9)
PEERS = 8
TIMEOUT = 12
EMPTY_KEY = bytes(16)


@dataclass
class Room:
    host: tuple
    seen: float
    public: bool
    owner: bytes
    capacity: int
    joined: int
    clients: dict = field(default_factory=dict)
    budgets: dict = field(default_factory=dict)

    def permit(self, endpoint, now, limit):
        balance, last = self.budgets.get(endpoint, (limit, now))
        balance = min(limit, balance + (now - last) * limit)
        self.budgets[endpoint] = (max(0, balance - 1), now)
        return balance >= 1


def packet(kind, channel, key, payload=b""):
    return WIRE.pack(b"OOPR", kind, channel, 0, 0, key) + payload


def serve(relay, args, reserved):
    rooms = {}
    sweep = 0
    print(f"Invite {args.advertise}/{reserved.hex()}", flush=True)
    while True:
        try:
            raw, endpoint = relay.recvfrom(1100)
        except OSError as error:
            if isinstance(error, ConnectionResetError) or getattr(error, "winerror", None) == 10040:
                continue
            raise
        if len(raw) < WIRE.size:
            continue
        magic, kind, channel, reserved1, reserved2, key = WIRE.unpack_from(raw)
        if magic != b"OOPR" or (kind != REGISTER and (reserved1 or reserved2)):
            continue
        now = time.monotonic()
        if now >= sweep:
            for room_key, entry in list(rooms.items()):
                if now - entry.seen > TIMEOUT:
                    del rooms[room_key]
                    continue
                for index, (address, heard) in list(entry.clients.items()):
                    if now - heard > TIMEOUT:
                        del entry.clients[index]
                        entry.budgets.pop(address, None)
            sweep = now + 1
        payload = raw[WIRE.size:]
        if kind == FIND and not channel and not payload and key == EMPTY_KEY:
            found = next((token for token, entry in rooms.items()
                          if entry.public and entry.joined < entry.capacity), None)
            if found:
                relay.sendto(packet(FOUND, 0, found), endpoint)
            continue
        if key == EMPTY_KEY or (args.private and not secrets.compare_digest(key, reserved)):
            continue
        room = rooms.get(key)
        if (kind == REGISTER and channel in (0, 1) and len(payload) == 16 and
                2 <= reserved1 <= PEERS and 1 <= reserved2 <= reserved1):
            if room is None:
                if (len(rooms) >= 64 or
                        sum(entry.host[0] == endpoint[0] for entry in rooms.values()) >= 4):
                    continue
                room = rooms[key] = Room(endpoint, now, bool(channel), payload, reserved1, reserved2)
            if endpoint == room.host and secrets.compare_digest(room.owner, payload) and room.permit(endpoint, now, 650):
                room.seen = now
                room.public = bool(channel)
                room.capacity, room.joined = reserved1, reserved2
                relay.sendto(packet(ACK, 0, key), endpoint)
            continue
        if room is None:
            continue
        if endpoint == room.host and kind == BYE and not channel and not payload:
            for address, _ in room.clients.values():
                relay.sendto(packet(CLOSED, 0, key), address)
            del rooms[key]
            continue
        if not GAME.size <= len(payload) <= 1044 or payload[:4] != b"OOPN":
            continue
        _, _, message, _, _, _, _, _ = GAME.unpack_from(payload)
        if endpoint == room.host and kind == HOST_DATA and channel in room.clients:
            if room.permit(endpoint, now, 650):
                relay.sendto(packet(DATA, 0, key, payload), room.clients[channel][0])
            continue
        if kind != DATA or channel or endpoint == room.host:
            continue
        index = next((i for i, (address, _) in room.clients.items() if address == endpoint), 0)
        if not index and message == 1 and GAME.size <= len(payload) <= GAME.size + 16:
            index = next((i for i in range(1, PEERS + 1) if i not in room.clients), 0)
        if index and room.permit(endpoint, now, 80):
            room.clients[index] = (endpoint, now)
            relay.sendto(packet(DATA, index, key, payload), room.host)
            if message == 4 and len(payload) == GAME.size:
                del room.clients[index]
                room.budgets.pop(endpoint, None)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--listen", default="0.0.0.0", type=IPv4Address)
    parser.add_argument("--advertise", required=True, type=IPv4Address)
    parser.add_argument("--port", default=39721, type=int)
    parser.add_argument("--private", action="store_true", help="Accept only the relay's printed invite")
    args = parser.parse_args()
    key = bytes.fromhex(os.environ.get("OOP_RELAY_KEY") or secrets.token_hex(16))
    if len(key) != 16 or key == EMPTY_KEY:
        parser.error("OOP_RELAY_KEY must contain 32 hexadecimal digits and be nonzero")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as relay:
        relay.bind((str(args.listen), args.port))
        serve(relay, args, key)
