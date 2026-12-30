# Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
"""Pretend to be a phone app so the PC side can be tested without hardware.

Serves real H.264 (made by ffmpeg) and a 440 Hz tone on 127.0.0.1. It tests the
receiver only; it says nothing about whether the iOS or Android apps work.
"""
import argparse
import json
import math
import random
import socket
import struct
import subprocess
import sys
import threading
import time

HEADER = struct.Struct(">IBQ")


def encode_video(width, height, fps, seconds):
    """Returns a list of Annex-B access units that loops seamlessly."""
    data = subprocess.run(
        ["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
         f"testsrc2=size={width}x{height}:rate={fps}:duration={seconds}",
         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-tune", "zerolatency",
         "-x264-params", f"aud=1:repeat-headers=1:keyint={fps}:min-keyint={fps}:scenecut=0",
         "-f", "h264", "-"],
        check=True, capture_output=True).stdout
    marker = b"\x00\x00\x00\x01\x09"
    return [marker + part for part in data.split(marker)[1:]]


def split_parameter_sets(unit):
    """Splits one access unit into (SPS+PPS, everything else)."""
    starts, i = [], unit.find(b"\x00\x00\x01")
    while i != -1:
        starts.append(i - 1 if i > 0 and unit[i - 1] == 0 else i)
        i = unit.find(b"\x00\x00\x01", i + 3)
    config, rest = bytearray(), bytearray()
    for begin, end in zip(starts, starts[1:] + [len(unit)]):
        nal = unit[begin:end]
        kind = nal[nal.find(b"\x00\x00\x01") + 3] & 0x1F
        (config if kind in (7, 8) else rest).extend(nal)
    return bytes(config), bytes(rest)


def send(conn, lock, kind, timestamp, payload, fragment):
    data = HEADER.pack(len(payload), kind, timestamp) + payload
    with lock:
        if not fragment:
            conn.sendall(data)
            return
        offset = 0
        while offset < len(data):
            step = random.choice((1, 3, 7, 1500, 9000))
            conn.sendall(data[offset:offset + step])
            offset += step


def read_controls(conn, args):
    buffer = b""
    try:
        while True:
            chunk = conn.recv(4096)
            if not chunk:
                return
            buffer += chunk
            while len(buffer) >= HEADER.size:
                length, kind, _ = HEADER.unpack(buffer[:HEADER.size])
                if len(buffer) < HEADER.size + length:
                    break
                print(f"control type={kind}: {buffer[HEADER.size:HEADER.size + length].decode()}", flush=True)
                buffer = buffer[HEADER.size + length:]
    except OSError:
        pass


def serve(conn, units, args):
    if args.pin:
        conn.settimeout(5)
        head = conn.recv(HEADER.size, socket.MSG_WAITALL)
        length, kind, _ = HEADER.unpack(head)
        message = json.loads(conn.recv(min(length, 256), socket.MSG_WAITALL))
        if kind != 3 or message.get("command") != "auth" or message.get("pin") != args.pin:
            print("wrong PIN", flush=True)
            conn.close()
            return
        print("PIN accepted", flush=True)
        conn.settimeout(None)
    lock = threading.Lock()
    threading.Thread(target=read_controls, args=(conn, args), daemon=True).start()
    if args.android_like:
        # Current Section 3 behaviour: no telemetry, and SPS/PPS sent once when
        # the encoder starts, which is before any receiver can have connected.
        units = [split_parameter_sets(u)[1] for u in units]
    else:
        config = {
            "event": "stream_configuration", "platform": "test",
            "video": {"codec": "h264", "width": args.width, "height": args.height, "fps": args.fps},
            "audio": {"enabled": True, "codec": "pcm_s16le",
                      "sample_rate": args.sample_rate, "channels": args.channels},
            "controls": {"bitrate": True, "video_mode": True, "microphone": True,
                         "zoom": True, "torch": True, "camera": True},
        }
        if args.audio_only:
            config["video"]["enabled"] = False
        send(conn, lock, 4, 0, json.dumps(config).encode(), args.fragment)

    base = int(time.monotonic() * 1e6)
    chunk = args.sample_rate // 50  # 20 ms
    start = time.monotonic()
    frame = audio_chunk = 0
    while not args.disconnect_after or time.monotonic() - start < args.disconnect_after:
        video_at, audio_at = frame / args.fps, audio_chunk * chunk / args.sample_rate
        due = min(video_at, audio_at)
        time.sleep(max(0.0, start + due - time.monotonic()))
        if video_at <= audio_at:
            if not args.audio_only:
                send(conn, lock, 1, base + int(video_at * 1e6), units[frame % len(units)], args.fragment)
            frame += 1
        else:
            first = audio_chunk * chunk
            samples = [int(8000 * math.sin(2 * math.pi * 440 * (first + n) / args.sample_rate))
                       for n in range(chunk) for _ in range(args.channels)]
            send(conn, lock, 2, base + int((audio_at + args.audio_clock_offset) * 1e6),
                 struct.pack(f"<{len(samples)}h", *samples), args.fragment)
            audio_chunk += 1


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--port", type=int, default=8554)
    p.add_argument("--width", type=int, default=1280)
    p.add_argument("--height", type=int, default=720)
    p.add_argument("--fps", type=int, default=30)
    p.add_argument("--sample-rate", type=int, default=48000)
    p.add_argument("--channels", type=int, choices=[1, 2], default=2)
    p.add_argument("--fragment", action="store_true", help="split packets into tiny TCP writes")
    p.add_argument("--android-like", action="store_true", help="copy the current Android app's gaps")
    p.add_argument("--audio-clock-offset", type=float, default=0.0, help="seconds added to audio timestamps")
    p.add_argument("--disconnect-after", type=float, default=0.0, help="drop each session after N seconds")
    p.add_argument("--pin", default="", help="require this PIN first, like Wi-Fi mode")
    p.add_argument("--audio-only", action="store_true", help="behave like the microphone-only mode")
    p.add_argument("--corrupt-first", action="store_true", help="send garbage to the first client")
    args = p.parse_args()

    units = encode_video(args.width, args.height, args.fps, 2)
    server = socket.socket()
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("127.0.0.1", args.port))
    server.listen(1)
    print(f"fake phone ready on {args.port}", flush=True)
    sessions = 0
    while True:
        conn, _ = server.accept()
        sessions += 1
        print(f"receiver connected (session {sessions}) at {time.time():.2f}", flush=True)
        with conn:
            try:
                if args.corrupt_first and sessions == 1:
                    conn.sendall(b"\xff" * 64)
                    time.sleep(1)
                else:
                    serve(conn, units, args)
            except OSError:
                pass
            try:
                # Without this the control-reader thread keeps the socket open.
                conn.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
        print(f"receiver disconnected at {time.time():.2f}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(0)
