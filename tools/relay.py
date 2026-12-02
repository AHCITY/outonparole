"""Bounded, single-room UDP relay for a private Out on Parole group."""
import argparse
from ipaddress import IPv4Address
import os
import secrets
import socket
import struct
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--listen", default="0.0.0.0", type=IPv4Address)
parser.add_argument("--advertise", required=True, type=IPv4Address)
parser.add_argument("--port", default=39721, type=int)
args = parser.parse_args()
key = bytes.fromhex(os.environ.get("OOP_RELAY_KEY") or secrets.token_hex(16))
if len(key) != 16:
    parser.error("OOP_RELAY_KEY must contain 32 hexadecimal digits")

HEADER = 24
WIRE = struct.Struct("!4sBBBB16s")
GAME = struct.Struct("!4sBBBBIII")
REGISTER, ACK, DATA, HOST_DATA, BYE = range(1, 6)
# The eighth relay channel lets the game's seven guest slots reply "Lobby is full."
PEERS = 8
TIMEOUT = 12

with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as relay:
    relay.bind((str(args.listen), args.port))
    print(f"Invite {args.advertise}/{key.hex()}", flush=True)
    host = None
    host_seen = 0
    clients = {}
    budgets = {}

    def send(endpoint, kind, channel, payload=b""):
        relay.sendto(WIRE.pack(b"OOPR", kind, channel, 0, 0, key) + payload, endpoint)

    def permitted(endpoint, now, limit):
        balance, last = budgets.get(endpoint, (limit, now))
        balance = min(limit, balance + (now - last) * limit)
        budgets[endpoint] = (max(0, balance - 1), now)
        return balance >= 1

    while True:
        try:
            packet, endpoint = relay.recvfrom(1100)
        except ConnectionResetError:
            continue
        if len(packet) < HEADER:
            continue
        magic, kind, channel, reserved1, reserved2, token = WIRE.unpack_from(packet)
        if magic != b"OOPR" or reserved1 or reserved2 or not secrets.compare_digest(key, token):
            continue
        now = time.monotonic()
        if host and now - host_seen > TIMEOUT:
            host = None
            clients.clear()
            budgets.clear()
        for index, (addr, heard) in list(clients.items()):
            if now - heard > TIMEOUT:
                clients.pop(index)
                budgets.pop(addr, None)
        payload = packet[HEADER:]
        if kind == REGISTER and channel == 0 and not payload and (host is None or endpoint == host):
            host = endpoint
            host_seen = now
            if permitted(endpoint, now, 650):
                send(endpoint, ACK, 0)
            continue
        if endpoint == host and kind == BYE and channel == 0 and not payload:
            host = None
            clients.clear()
            budgets.clear()
            continue
        if not host or not 20 <= len(payload) <= 1044 or payload[:4] != b"OOPN":
            continue
        _, _, message, _, _, _, _, _ = GAME.unpack_from(payload)
        if endpoint == host and kind == HOST_DATA and channel in clients:
            if permitted(endpoint, now, 650):
                send(clients[channel][0], DATA, 0, payload)
            continue
        if kind != DATA or channel or endpoint == host:
            continue
        index = next((i for i, (addr, _) in clients.items() if addr == endpoint), 0)
        if not index and message == 1 and len(payload) == 20:
            index = next((i for i in range(1, PEERS + 1) if i not in clients), 0)
        if index and permitted(endpoint, now, 80):
            clients[index] = (endpoint, now)
            send(host, DATA, index, payload)
            if message == 4 and len(payload) == 20:
                clients.pop(index, None)
                budgets.pop(endpoint, None)
