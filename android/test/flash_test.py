#!/usr/bin/env python3
"""Runs the app's flashing code (EspFlasher.java) and Espressif's esptool against the same stand-in ESP32-S31 and
compares what each one sends and writes. Needs a JDK and `pip install esptool==5.7.0`.

    android/test/flash_test.py <full image>
"""
import hashlib
import pathlib
import random
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import zlib

ANDROID = pathlib.Path(__file__).resolve().parent.parent
MAIN = ANDROID / "app/src/main/java/com/crossguide/simulator"


class Chip:
    """Speaks the ROM's and the stub's side of the protocol, on a TCP port."""

    def __init__(self, chip_id=32, flags=0, noise=False, drop_on_reset=False, spoil=False, running=False):
        self.chip_id, self.flags, self.noise, self.spoil = chip_id, flags, noise, spoil
        self.drop_on_reset = drop_on_reset
        self.running = running  # the firmware runs, so nothing answers before the reset
        self.stub = False
        self.flash = bytearray(b"\xaa" * 0x1000000)
        self.ram = {}
        self.log = []  # (command, arguments) after the sync
        self.lines = []
        self.restarted = False
        self.server = socket.create_server(("127.0.0.1", 0))
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            conn, _ = self.server.accept()
            try:
                self.talk(conn)
            except OSError:
                pass
            conn.close()

    def talk(self, conn):
        packet = None
        while chunk := conn.recv(65536):
            for b in chunk:
                if packet is None:
                    if b == 0xC0:
                        packet = bytearray()
                    elif b & 0xF0 == 0xF0:
                        if self.line(b & 3):
                            return
                elif b == 0xC0:
                    if packet:
                        raw = bytes(packet).replace(b"\xdb\xdc", b"\xc0").replace(b"\xdb\xdd", b"\xdb")
                        packet = None
                        self.command(conn, raw)
                    else:
                        packet = bytearray()
                else:
                    packet.append(b)

    def line(self, state):
        """Follows DTR (1) and RTS (2). True: the reader drops off USB."""
        self.lines.append(state)
        if self.lines[-2:] == [2, 0]:  # out of reset
            boot = self.lines[-5:] == [0, 1, 3, 2, 0]
            self.running, self.stub = not boot, False
            self.restarted = not boot
            if self.drop_on_reset:
                self.drop_on_reset = False
                return True
        return False

    def send(self, conn, op, value=0, data=b"", status=b"\0\0"):
        raw = struct.pack("<BBHI", 1, op, len(data) + len(status), value) + data + status
        if self.noise and random.random() < 0.3:
            conn.sendall(b"I (12) boot: some log line\r\n")
        out = b"\xc0" + raw.replace(b"\xdb", b"\xdb\xdd").replace(b"\xc0", b"\xdb\xdc") + b"\xc0"
        for i in range(0, len(out), 7) if self.noise else (0,):
            conn.sendall(out[i : i + 7] if self.noise else out)

    def command(self, conn, raw):
        if self.running:
            return
        _, op, size, check = struct.unpack("<BBHI", raw[:8])
        data = raw[8:]
        assert size == len(data), (op, size, len(data))
        words = struct.unpack(f"<{len(data) // 4}I", data[: len(data) // 4 * 4])
        tail = b"\0\0" if self.stub else b"\0\0\0\0"
        if op in (0x07, 0x11):
            body = data[16:]
            total = 0xEF
            for b in body:
                total ^= b
            assert total == check and words[0] == len(body)
        if op == 0x08:
            for _ in range(8):
                self.send(conn, op, 0 if self.stub else 0x20120707, status=tail)
            return
        self.log.append((op, data if op != 0x11 else words[:4]))
        if op == 0x14:
            info = struct.pack("<IB7xII", self.flags, 0, self.chip_id, 0)
            return self.send(conn, op, 0, info, tail)
        if op == 0x0A:
            return self.send(conn, op, 0x1234, status=tail)
        if op == 0x05:
            self.at, self.block = words[3], words[2]
        elif op == 0x07:
            self.ram[self.at + words[1] * self.block] = data[16:]
        elif op == 0x06:
            self.send(conn, op, status=tail)
            self.stub = True
            self.entry = words[1]
            conn.sendall(b"\xc0OHAI\xc0")
            return
        elif op == 0x10:
            assert self.stub
            self.at, self.left, self.unpack = words[3], words[0], zlib.decompressobj()
            self.want = words[1]
            first, last = self.at // 0x1000 * 0x1000, -(-(self.at + words[0]) // 0x1000) * 0x1000
            self.flash[first:last] = b"\xff" * (last - first)
        elif op == 0x11:
            part = self.unpack.decompress(data[16:])
            self.flash[self.at : self.at + len(part)] = part
            self.at += len(part)
            self.left -= len(part)
            self.want -= 1
            assert (self.want == 0) == (self.left == 0)
            if self.spoil:
                self.flash[self.at - 1] ^= 1
        elif op == 0x13:
            return self.send(conn, op, 0, hashlib.md5(self.flash[words[0] : words[0] + words[1]]).digest(), tail)
        self.send(conn, op, status=tail)


def main():
    image = pathlib.Path(sys.argv[1]).read_bytes()
    work = pathlib.Path(tempfile.mkdtemp())
    subprocess.run([sys.executable, ANDROID / "flasher-stub/pack.py", work / "stub.bin"], check=True)
    sources = [MAIN / f"{n}.java" for n in ("EspFlasher", "Firmware", "FlasherStub")]
    subprocess.run(["javac", "-d", work, *sources, ANDROID / "test/FlashTest.java"], check=True)
    (work / "full.bin").write_bytes(image)
    (work / "app.bin").write_bytes(image[0x10000:])
    (work / "boot.bin").write_bytes(image[0x2000:0x8000])
    backup = bytearray(b"\xff" * 0x1000000)
    backup[: len(image)] = image
    backup[0x9000:0x9004] = b"nvs!"
    (work / "backup.bin").write_bytes(backup)
    for name, start, end in (("a", 0x2000, 0x9000), ("b", 0xE000, len(image))):
        (work / name).write_bytes(image[start:end])

    def app(chip, *files):
        args = ["java", "-cp", work, "com.crossguide.simulator.FlashTest", str(chip.port), work / "stub.bin"]
        done = subprocess.run([*args, *(work / f for f in files)], capture_output=True, text=True, timeout=110)
        return done.returncode == 0, next((l for l in done.stderr.splitlines() if not l.startswith("Picked up")), "")

    def check(name, ok):
        print("ok  " if ok else "FAIL", name, flush=True)
        failed.append(name) if not ok else None

    failed = []
    kept = b"\xaa" * 0x5000

    ours = Chip(running=True)
    ok, error = app(ours, "full.bin")
    print("    " + error if error else "", end="")
    check("full image is written, and the reader's settings kept", ok
          and ours.flash[0x2000:0x9000] == image[0x2000:0x9000] and ours.flash[0x9000:0xE000] == kept
          and ours.flash[0xE000 : len(image)] == image[0xE000:])
    check("the reader restarts", ours.restarted)

    theirs = Chip()
    tool = (
        "import esptool, esptool.loader as l;"
        "l.ESPLoader.get_usb_vid_pid = lambda s: (0x303A, 0x1001);"
        "esptool.main()"
    )
    run = subprocess.run(
        [sys.executable, "-c", tool, "--chip", "esp32s31", "--port", f"socket://127.0.0.1:{theirs.port}",
         "--after", "no-reset", "write-flash", "--flash-size", "16MB", "0x2000", work / "a", "0xe000", work / "b"],
        capture_output=True, text=True)
    if run.returncode:
        print(run.stdout[-1500:], run.stderr[-1500:])
    check("esptool writes the same", run.returncode == 0 and theirs.flash == ours.flash)

    def ram(chip):
        out = {}
        for at, data in chip.ram.items():
            out.update((at + i, b) for i, b in enumerate(data))
        return out

    check("same stub and entry", ram(ours) == ram(theirs) and ours.entry == theirs.entry)
    names = {0x14: "info", 0x09: "write register", 0x0A: "read register", 0x0B: "size", 0x12: "end",
             0x13: "checksum"}
    for op, name in names.items():
        mine = [d for o, d in ours.log if o == op]
        ref = [d for o, d in theirs.log if o == op]
        if op == 0x14:
            mine, ref = mine[:1], ref[:1]
        if op in (0x09, 0x0A):  # esptool also reads the flash's identity
            ref = ref[: len(mine)] if op == 0x09 else [d for d in ref if d in mine][: len(mine)]
        check(f"same commands: {name} ({len(mine)})", mine == ref and mine)
    begins = lambda chip: [(d[:4], d[8:]) for o, d in chip.log if o == 0x10]
    check("same areas", begins(ours) == begins(theirs))

    for name, chip in (("log lines and split answers", Chip(noise=True, running=True)),
                       ("the reader drops off USB when reset", Chip(drop_on_reset=True, running=True))):
        ok, error = app(chip, "full.bin")
        check(name + " " + error, ok and chip.flash == ours.flash)
    stuck = Chip()
    stuck.stub = True
    ok, _ = app(stuck, "full.bin")
    check("a stub left from a broken attempt", ok and stuck.flash == ours.flash)

    chip = Chip(running=True)
    ok, _ = app(chip, "app.bin", "full.bin")
    check("an app alone goes to 0x10000, with the boot choice", ok and chip.flash[0xE000 : len(image)] == image[0xE000:]
          and chip.flash[:0xE000] == b"\xaa" * 0xE000)
    chip = Chip()
    ok, _ = app(chip, "backup.bin")
    check("a full backup brings its settings", ok and chip.flash[0x2000:] == backup[0x2000:])

    for name, chip, file, words in (
        ("another chip is refused", Chip(chip_id=9), "full.bin", "another device"),
        ("a locked reader is refused", Chip(flags=1), "full.bin", "locked"),
        ("a bootloader alone is refused", Chip(), "boot.bin", "not firmware"),
        ("a bad write is noticed", Chip(spoil=True), "full.bin", "does not match"),
    ):
        ok, error = app(chip, file)
        untouched = name.startswith("a bad") or not any(o == 0x10 for o, _ in chip.log)
        check(name, not ok and words in error and untouched)
    print("failed: " + ", ".join(failed) if failed else "all passed")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
