"""Start two muted production games and validate a shared city over UDP."""
import argparse
import heapq
import os
from pathlib import Path
import re
import select
import socket
import subprocess
import tempfile
import threading
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("game", type=Path)
parser.add_argument("--impaired", action="store_true")
parser.add_argument("--relay", action="store_true")
parser.add_argument("--directory", action="store_true")
parser.add_argument("--reconnect", action="store_true")
args = parser.parse_args()
game = args.game.resolve()
if sum((args.relay, args.impaired, args.directory, args.reconnect)) > 1:
    parser.error("Choose one test path")
use_relay = args.relay or args.directory
use_proxy = args.impaired or args.reconnect
flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
address = "127.0.0.1"


def available_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind((address, 0))
        return sock.getsockname()[1]


def proxy(sock, server, stop):
    peer = None
    queue = []
    counters = [0, 0]
    order = 0
    connected = None
    while not stop.is_set():
        now = time.monotonic()
        while queue and queue[0][0] <= now:
            _, _, destination, packet = heapq.heappop(queue)
            sock.sendto(packet, destination)
        wait = min(.02, max(0, queue[0][0] - now)) if queue else .02
        if not select.select([sock], [], [], wait)[0]:
            continue
        try:
            packet, src = sock.recvfrom(1200)
        except ConnectionResetError:
            continue
        side = int(src == server)
        if args.reconnect:
            if side and len(packet) == 20 and packet[5] == 8 and connected is None:
                connected = time.monotonic()
            if connected is not None and 2 <= time.monotonic() - connected < 10.5:
                continue
        if not side:
            peer = src
        if peer is None:
            continue
        order += 1
        counters[side] += 1
        count = counters[side]
        if count % 23 == 0:
            continue
        delay = .024 + ((count * 13) % 28) * .001
        if count % 13 == 0:
            delay += .061
        heapq.heappush(queue, (time.monotonic() + delay, order, peer if side else server, packet))


def wait_text(proc, path, text, timeout=35):
    stop_at = time.monotonic() + timeout
    while time.monotonic() < stop_at:
        log = path.read_text(errors="replace")
        if text in log:
            return
        if proc.poll() is not None:
            raise AssertionError(log)
        time.sleep(.1)
    raise AssertionError(f"Timed out waiting for {text}\n{log}")


scene = re.compile(r"net scene peers (\d+) traffic (\d+) rtt (\d+) buffer (\d+)")
host_port = available_port()
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind((address, 0))
client_port = sock.getsockname()[1] if use_proxy else host_port
stop = threading.Event()
link = threading.Thread(target=proxy, args=(sock, (address, host_port), stop), daemon=True)
if use_proxy:
    link.start()
with tempfile.TemporaryDirectory(prefix="oop-net-") as temp:
    tmp = Path(temp)
    env = dict(os.environ, OOP_NET_STATS="1")
    common = [str(game), "--hidden", "--fast", "--mute", "--size", "480x270", "--quality", "0"]
    running = []

    def launch(name, options):
        log = tmp / f"{name}.log"
        with log.open("w") as error:
            proc = subprocess.Popen([*common, "--save-inputs", str(tmp/f"{name}.inp"), *options],
                                    cwd=tmp, env=env, stderr=error, stdout=subprocess.DEVNULL,
                                    creationflags=flags)
        running.append(proc)
        return proc, log

    try:
        host_mode = ["--host"]
        guest_mode = ["--join", address]
        if use_relay:
            tool = Path(__file__).with_name("relay.py")
            relay = subprocess.Popen([__import__("sys").executable, str(tool), "--listen", address,
                                      "--advertise", address, "--port", str(host_port)],
                                     stdout=subprocess.PIPE, text=True, creationflags=flags)
            running.append(relay)
            invite = relay.stdout.readline().removeprefix("Invite ").strip()
            assert invite.startswith(address + "/"), invite
            host_mode = ["--create-room", address] if args.directory else ["--host-relay", invite]
            guest_mode = ["--find-public", address] if args.directory else ["--join-relay", invite]
        host, hlog = launch("host", [*host_mode, "--net-port", str(host_port)])
        wait_text(host, hlog, "net roster 01 slot 0")
        guest, glog = launch("guest", [*guest_mode, "--net-port", str(client_port), "--seconds", "16" if args.reconnect else "7"])
        wait_text(guest, glog, "net scene peers 1 traffic")
        if guest.wait(timeout=35) != 0:
            raise AssertionError(glog.read_text(errors="replace"))
        wait_text(host, hlog, "net scene peers 1 traffic")
        before, after = hlog.read_text(errors="replace"), glog.read_text(errors="replace")
        host_samples = [tuple(map(int, row)) for row in scene.findall(before) if row[0] == "1"]
        guest_samples = [tuple(map(int, row)) for row in scene.findall(after) if row[0] == "1"]
        assert len(guest_samples) >= 3, after
        host_traffic = {r[1] for r in host_samples if r[1] >= 15}
        assert any(r[1] in host_traffic for r in guest_samples), (before, after)
        rtt = [r[2] for r in guest_samples if r[2]]
        delay = [r[3] for r in guest_samples]
        if args.reconnect:
            entered = re.search(r"net reconnecting 1 slot (\d+)", after)
            assert entered and f"net reconnecting 0 slot {entered[1]}" in after, after
        if args.impaired:
            assert rtt and min(rtt) > 40, after
        path = "Reconnection" if args.reconnect else "Public relay room" if args.directory else "Relayed" if args.relay else "Impaired" if args.impaired else "Direct"
        print(f"{path} connection: "
              f"traffic {sorted(host_traffic)}, RTT {rtt}, interpolation {delay} ms.")
    finally:
        for proc in reversed(running):
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=8)
        stop.set()
        if use_proxy:
            link.join(timeout=1)
        sock.close()
