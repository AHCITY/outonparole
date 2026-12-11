"""Exercise the production lobby transport over localhost."""
import socket
import struct
import subprocess
import sys
import time

exe = sys.argv[1]
flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as reserve:
    reserve.bind(("127.0.0.1", 0))
    port = reserve.getsockname()[1]
target = ("127.0.0.1", port)
header = struct.Struct("!4sBBBBIII")


def datagram(kind, token, slot=0, session=0, value=0, version=4):
    return header.pack(b"OOPN", version, kind, slot, 0, session, token, value)


def expect(sock, wanted, timeout=1):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        sock.settimeout(end - time.monotonic())
        data = sock.recv(1200)
        _, _, kind, slot, _, session, token, value = header.unpack_from(data)
        if kind == wanted:
            return slot, session, token, value, data[header.size:]
    raise AssertionError(f"Missing message {wanted}")


def connect(sock, token, expected=2, password=b"", **extra):
    sock.sendto(datagram(1, token, value=1, **extra) + password, target)
    response = expect(sock, expected)
    if expected == 2:
        slot, session, _, challenge, _ = response
        sock.sendto(datagram(7, token, slot, session, challenge), target)
        ready = expect(sock, 8)
        assert ready[0] == slot and ready[1] == session, ready
        return ready
    return response


peers = [socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(8)]
host = subprocess.Popen([exe, str(port)], stdout=subprocess.PIPE, text=True, creationflags=flags)
try:
    assert host.stdout.readline().strip() == "ready"
    seats = [connect(sock, 100 + idx) for idx, sock in enumerate(peers[:7])]
    assert [s[0] for s in seats] == list(range(1, 8)), seats
    for idx, sock in enumerate(peers[:7]):
        roster = expect(sock, 16)
        while roster[3] != 255:
            roster = expect(sock, 16)
        assert roster[1] == seats[0][1] and roster[-1] == b"\1\2\3\4"
        sock.sendto(datagram(17, 100 + idx, idx+1, seats[0][1]) + bytes([idx, 1, 2, 3]), target)
        assert expect(sock, 18)[-1] == bytes([idx, 1, 2, 3])
    assert connect(peers[7], 123, 3)[3] == 3
    first = seats[0]
    peers[0].sendto(datagram(4, first[2], first[0], first[1]), target)
    time.sleep(.14)
    assert connect(peers[7], 123)[0] == 1
    time.sleep(.14)
    assert connect(peers[0], 555, 3, version=2)[3] == 1
    print("8/8 roster, payload echo, full lobby, version mismatch, leave and slot reuse passed.")
finally:
    host.terminate()
    host.wait(timeout=5)
    for sock in peers:
        sock.close()

host = subprocess.Popen([exe, str(port), "4", "pavement"], stdout=subprocess.PIPE,
                        text=True, creationflags=flags)
peers = [socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(4)]
try:
    assert host.stdout.readline().strip() == "ready"
    assert connect(peers[0], 709, 3, password=b"wrong")[3] == 4
    for i in range(3):
        assert connect(peers[i], 800 + i, password=b"pavement")[0] == i + 1
    time.sleep(.14)
    assert connect(peers[3], 999, 3, password=b"pavement")[3] == 3
    print("Host enforced waiting-room password and configured four-player limit.")
finally:
    host.terminate()
    host.wait(timeout=5)
    for sock in peers:
        sock.close()
