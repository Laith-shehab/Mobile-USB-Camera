# Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
"""Forward the phone's TCP port 8554 to this PC over USB and keep it forwarded.

Android uses `adb forward`; iPhone uses `iproxy` from libimobiledevice.
Unplugging removes an adb forward, so this script watches and restores it.
Leave it running while you use OBS; press Ctrl+C to remove the forwarding.
"""
import argparse
import shutil
import subprocess
import sys
import time

PHONE_PORT = 8554


def run(command):
    try:
        return subprocess.run(command, capture_output=True, text=True, timeout=20)
    except (OSError, subprocess.TimeoutExpired) as error:
        return subprocess.CompletedProcess(command, 1, "", str(error))


def android_devices():
    """Returns (ready serials, problem descriptions)."""
    if not shutil.which("adb"):
        return [], []
    ready, problems = [], []
    for line in run(["adb", "devices"]).stdout.splitlines()[1:]:
        fields = line.split()
        if len(fields) < 2:
            continue
        serial, state = fields[0], fields[1]
        if state == "device":
            ready.append(serial)
        elif state == "unauthorized":
            problems.append(f"{serial}: accept the USB debugging prompt on the phone")
        else:
            problems.append(f"{serial}: adb reports '{state}'")
    return ready, problems


def ios_devices():
    if not shutil.which("idevice_id"):
        return []
    return [line.split()[0] for line in run(["idevice_id", "-l"]).stdout.splitlines() if line.strip()]


class Forwarder:
    def __init__(self, args):
        self.args = args
        self.active = None  # (platform, device id)
        self.iproxy = None
        self.message = None

    def say(self, message):
        if message != self.message:
            print(message, flush=True)
            self.message = message

    def pick(self):
        found, problems = [], []
        if self.args.platform in ("auto", "android"):
            ready, problems = android_devices()
            found += [("android", d) for d in ready]
        if self.args.platform in ("auto", "ios"):
            found += [("ios", d) for d in ios_devices()]
        if self.args.device:
            found = [item for item in found if item[1] == self.args.device]
        if self.active in found:
            return self.active
        if len(found) == 1:
            return found[0]
        if found:
            listing = ", ".join(f"{p} {d}" for p, d in found)
            self.say(f"Several phones are connected ({listing}). Choose one with --device ID.")
        else:
            self.say("; ".join(problems) if problems else "No phone found. Connect it with a data cable.")
        return None

    def forward(self, platform, device):
        local = self.args.port
        if platform == "android":
            result = run(["adb", "-s", device, "forward", f"tcp:{local}", f"tcp:{self.args.port}"])
            if result.returncode != 0:
                self.say(f"adb forward failed: {result.stderr.strip()}")
                return False
        else:
            if not shutil.which("iproxy"):
                self.say("iproxy was not found on PATH (install libimobiledevice).")
                return False
            self.iproxy = subprocess.Popen(["iproxy", "-u", device, str(local), str(self.args.port)])
            time.sleep(0.5)
            if self.iproxy.poll() is not None:
                self.say(f"iproxy exited. Is port {local} already in use?")
                self.iproxy = None
                return False
        self.say(f"Forwarding 127.0.0.1:{local} to the {platform} phone {device}")
        return True

    def healthy(self):
        platform, device = self.active
        if platform == "ios":
            return self.iproxy is not None and self.iproxy.poll() is None
        listing = run(["adb", "forward", "--list"]).stdout.split("\n")
        return f"{device} tcp:{self.args.port} tcp:{self.args.port}" in [line.strip() for line in listing]

    def drop(self):
        if self.active and self.active[0] == "android":
            run(["adb", "-s", self.active[1], "forward", "--remove", f"tcp:{self.args.port}"])
        if self.iproxy:
            self.iproxy.terminate()
            try:
                self.iproxy.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.iproxy.kill()
            self.iproxy = None
        self.active = None

    def step(self):
        target = self.pick()
        if self.active and (target != self.active or not self.healthy()):
            self.drop()
        if target and not self.active and self.forward(*target):
            self.active = target


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--platform", choices=["auto", "android", "ios"], default="auto")
    parser.add_argument("--device", help="adb serial or iPhone UDID")
    parser.add_argument("--port", type=int, default=PHONE_PORT, help="port (same as on the phone and in OBS)")
    parser.add_argument("--once", action="store_true", help="Android only: forward once and exit")
    args = parser.parse_args()

    if not shutil.which("adb") and not shutil.which("idevice_id"):
        sys.exit("Neither adb nor idevice_id is on PATH. See windows/README.md.")

    forwarder = Forwarder(args)
    if args.once:
        target = forwarder.pick()
        if not target:
            sys.exit(1)
        if target[0] == "ios":
            sys.exit("iproxy has to keep running; omit --once for iPhone.")
        sys.exit(0 if forwarder.forward(*target) else 1)
    try:
        while True:
            forwarder.step()
            time.sleep(2)
    except KeyboardInterrupt:
        pass
    finally:
        forwarder.drop()


if __name__ == "__main__":
    main()
