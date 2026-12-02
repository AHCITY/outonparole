"""Exercise the internal UDP probe against local peers only."""
import socket
import struct
import subprocess
import sys
import time

EXE = sys.argv[1]
FLAGS = getattr(subprocess, "CREATE_NO_WINDOW", 0)
ADDRESS = "127.0.0.1"


def packet(version, kind, player, value=0, session=0):
    return struct.pack("!4sBBHIII", b"OOPN", version, kind, 0, session, player, value)


def port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind((ADDRESS, 0))
        return sock.getsockname()[1]


def join(host, number):
    return subprocess.run([EXE, "join", host, str(number)], timeout=8,
                          capture_output=True, text=True, creationflags=FLAGS)


listen = port()
with subprocess.Popen([EXE, "host", str(listen)], text=True, stdout=subprocess.PIPE,
                      stderr=subprocess.PIPE, creationflags=FLAGS) as host:
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.settimeout(.15)
            for _ in range(8):
                probe.sendto(b"OOPN" * 20, (ADDRESS, listen))
                probe.sendto(packet(1, 1, 37829), (ADDRESS, listen))
                try:
                    response, _ = probe.recvfrom(128)
                except (TimeoutError, ConnectionResetError):
                    time.sleep(.05)
                    continue
                assert response == packet(2, 6, 37829, 4), response
                break
            else:
                raise AssertionError("Host did not reject the legacy version")
        conflict = subprocess.run([EXE, "host", str(listen)], capture_output=True,
                                  text=True, timeout=3, creationflags=FLAGS)
        assert conflict.returncode == 1 and "Port already in use" in conflict.stderr, conflict
        client = join(ADDRESS, listen)
        out, err = host.communicate(timeout=7)
        assert host.returncode == 0 and client.returncode == 0, (out, err, client)
        assert client.stdout.splitlines()[0] == out.splitlines()[0], (client, out)
        assert "RTT " in client.stdout and "Disconnected" in out, (client, out)
    finally:
        if host.poll() is None:
            host.terminate()

invalid = join("bad-address", port())
assert invalid.returncode == 1 and "Invalid IPv4" in invalid.stderr, invalid

with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as silent:
    silent.bind((ADDRESS, 0))
    timeout = join(ADDRESS, silent.getsockname()[1])
    assert timeout.returncode == 1 and "Timed out" in timeout.stdout, timeout

listen = port()
with subprocess.Popen([EXE, "host", str(listen)], stdout=subprocess.PIPE,
                      text=True, creationflags=FLAGS) as host:
    target = (ADDRESS, listen)
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as first, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as second:
            first.settimeout(.15)
            second.settimeout(.75)
            for _ in range(8):
                first.sendto(packet(2, 1, 1234), target)
                try:
                    accept, _ = first.recvfrom(128)
                except (TimeoutError, ConnectionResetError):
                    time.sleep(.05)
                    continue
                break
            else:
                raise AssertionError("Host did not accept the first peer")
            session = struct.unpack("!4sBBHIII", accept)[4]
            assert accept == packet(2, 2, 1234, session=session) and session
            second.sendto(packet(2, 1, 3456), target)
            busy, _ = second.recvfrom(128)
            assert busy == packet(2, 6, 3456, 5), busy
            time.sleep(.30)
            first.sendto(packet(2, 3, 1234, 1000, session), target)
            pong, _ = first.recvfrom(128)
            assert pong == packet(2, 4, 1234, 1000, session), pong
            time.sleep(.30)
            first.sendto(packet(2, 3, 1234, 1000, session), target)
            first.sendto(packet(2, 3, 1234, 999, session), target)
            try:
                first.recvfrom(128)
            except TimeoutError:
                pass
            else:
                raise AssertionError("Host answered stale heartbeat")
            first.sendto(packet(2, 5, 1234, session=session), target)
        assert host.wait(timeout=2) == 0
    finally:
        if host.poll() is None:
            host.terminate()

print("UDP loopback, latency, disconnect, version, busy host, stale heartbeat, malformed length, port conflict, and timeout passed.")
