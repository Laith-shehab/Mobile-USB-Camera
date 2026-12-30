# Mobile USB Camera wire protocol

Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later

## 1. Transport

Each phone runs a TCP server on port `8554`. The Windows computer connects to
`127.0.0.1:8554` through the platform's USB forwarding utility:

- iOS: `iproxy 8554 8554`
- Android: `adb forward tcp:8554 tcp:8554`

TCP is a byte stream, not a message transport. A single `recv()` is not
guaranteed to return a complete header or payload. Implementations MUST read
exactly 13 header bytes and then exactly the declared payload length, handling
partial reads and disconnects.

The initial protocol assumes one active Windows receiver connection per phone.
A phone may close an existing connection when a new receiver connects.

## 2. Header

Every packet begins with a 13-byte header:

| Offset | Bytes | Meaning |
|---:|---:|---|
| 0 | 4 | Payload length, unsigned 32-bit big-endian |
| 4 | 1 | Packet type |
| 5 | 8 | Presentation timestamp in microseconds, unsigned 64-bit big-endian |

The timestamp is monotonic time from the sender's clock domain. It is not Unix
time. The receiver must not assume that phone and PC clocks share an epoch.

Packet types:

| Value | Name | Direction | Payload |
|---:|---|---|---|
| `0x01` | Video | Phone → PC | H.264 Annex-B access unit |
| `0x02` | Audio | Phone → PC | Negotiated audio frame |
| `0x03` | Control | PC → Phone | UTF-8 JSON command |
| `0x04` | Telemetry | Phone → PC | UTF-8 JSON status |

The header has no magic value or version field because the requested wire
layout is fixed at 13 bytes. Consequently, both ends must agree on this
protocol before connecting. A future incompatible protocol should use a new
port or an explicitly negotiated preamble rather than silently changing this
header.

## 3. Payload rules

### Video

The default video codec is H.264. Payloads contain one complete encoded access
unit in Annex-B form. NAL units use `00 00 01` or `00 00 00 01` start codes.
SPS and PPS must be delivered before the first IDR frame and repeated with
IDR frames when the encoder supports it.

A packet may contain multiple NAL units belonging to the same access unit.
Do not split a single access unit into multiple protocol packets.

### Audio

Audio payload interpretation is negotiated in JSON telemetry/control. The
initial required format is interleaved signed 16-bit little-endian PCM. Sample
rate and channel count are configuration values, not inferred from packet size.
AAC may be added as a negotiated format; the receiver must then use the
appropriate FFmpeg decoder.

### Control and telemetry

JSON is UTF-8. Each JSON document occupies exactly one packet payload. Do not
append a newline or NUL terminator unless a future protocol version explicitly
requires it.

Example control:

```json
{
  "command": "set_video",
  "resolution": "1920x1080",
  "fps": 60,
  "codec": "h264",
  "bitrate_bps": 12000000
}
```

Example telemetry:

```json
{
  "event": "stream_configuration",
  "platform": "ios",
  "video": {
    "codec": "h264",
    "width": 1920,
    "height": 1080,
    "fps": 60,
    "bitrate_bps": 12000000
  },
  "audio": {
    "enabled": true,
    "codec": "pcm_s16le",
    "sample_rate": 48000,
    "channels": 2
  }
}
```

These are examples, not a claim that every device supports every setting.
The phone must report the actual configuration applied by its hardware.

## 4. Safety limits

- Reject unknown packet types.
- Reject payload lengths above the configured maximum before allocating memory.
- Use a bounded receive buffer and bounded media queues.
- Treat JSON as untrusted input. Validate command names, types and numeric
  ranges before applying controls.
- Never trust a client-provided bitrate, resolution or payload length.
- Close the connection on malformed framing; TCP does not provide a safe way
  to resynchronize this header after arbitrary corruption.

The C++ reference implementation uses a 16 MiB default maximum packet size.
Each mobile implementation should use the same limit unless the protocol is
deliberately revised across all platforms.

## 5. Timestamp and latency guidance

Use monotonic microseconds captured as close as possible to the media
presentation/capture point. Do not use wall-clock time. The receiver should
preserve timestamps through decode and schedule OBS output using the host
clock. A bounded queue is essential: when overloaded, discard stale video
frames rather than allowing latency to grow without limit.

## 6. Versioning

The 13-byte header itself has no version field. Keep the packet layout and
packet type values stable. Add optional fields to JSON messages in a
backward-compatible way. For incompatible framing changes, define a new
protocol revision and update iOS, Android and Windows together.

## 7. Stream configuration and controls (receiver 0.4)

The 13-byte header and packet types are unchanged.

### Phone requirements

1. Send `stream_configuration` as the first packet to every new receiver, and
   again whenever the applied settings change.
2. `audio` MUST describe the captured data, not the requested settings. When
   `enabled` is true, `codec` is `pcm_s16le` (interleaved), `sample_rate` is
   8000 to 192000 and `channels` is 1 or 2. Each audio packet holds whole
   sample frames.
3. Repeat SPS and PPS in front of every IDR frame. An SPS/PPS-only packet is
   cached by the receiver but is lost if it was sent before the receiver
   connected, so it is not sufficient on its own.
4. Stamp audio and video from the same monotonic clock. The receiver falls back
   to arrival-time alignment when the clocks differ, which is less accurate.

### `controls` object

A phone lists only the commands it implements. The receiver hides the rest.

```json
"controls": { "bitrate": true, "video_mode": false, "microphone": true,
              "zoom": false, "torch": false, "camera": false }
```

If `controls` is absent and `platform` is `ios`, the receiver assumes
`bitrate` and `microphone`.

### Commands

| JSON | Listed as |
|---|---|
| `{"command":"set_video","bitrate_bps":12000000}` | `bitrate` |
| `{"command":"set_video","width":1920,"height":1080,"fps":30}` | `video_mode` |
| `{"command":"set_mic","enabled":true}` | `microphone` |
| `{"command":"set_zoom","factor":2.0}` | `zoom` |
| `{"command":"set_torch","enabled":true}` | `torch` |
| `{"command":"set_camera","position":"back"}` | `camera` |

`set_video` may combine both groups of fields in one message. Focus, exposure,
ISO, shutter speed and white balance commands are not defined yet.
