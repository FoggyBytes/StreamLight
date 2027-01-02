# Shared microphone tests (9.5.0)

`tst_mic` builds `app/streaming/micpacket.cpp`, `micrecorder.cpp` and `micsender.cpp` on their own, with `mic.pro`, and needs
`SDL2.dll`, `SDL3.dll` and `libcrypto-3-x64.dll` beside it.

- `tst_mic` checks the packets against reference ones made with Node's crypto, the same as StreamTweak's test M01, then the
  sender against a socket on this PC: muted packets, their pace, unmuting, stopping. The sender runs on Steam's virtual microphone,
  which records silence, and is skipped where there is none. It never opens a real one.
- `tst_mic --no-device` leaves the sender out, and with it every device.
- `tst_mic --list` prints this PC's microphones, id first.
- `tst_mic --send <port> <key hex> <sid hex> <seconds> <id>` records a real microphone and sends it to 127.0.0.1. With a
  StreamTweak `MicShare` listening there it is the whole path but the bridge.

`tst_micsender`, with `sender.pro`, runs `micsender.cpp` on a microphone the test makes up: what is heard during a mute or a stop
never leaves, also when it is pressed in the middle of a read, and when a pad combination counts (`input/padcombo.h`, for all of them). It needs the same
three DLLs as `tst_mic`, and no microphone.

`tst_micshare`, with `share.pro`, runs `micshare.cpp` and `HostMetricsPoller.cpp` against a scripted StreamTweak: refusals, retries,
a session lost or taken over, approval taken back, no answer for ten seconds, mute kept across all of them, and what is said when
nothing reaches the host (9.5.1). `tst_micshare 1` to `7` run a part each, and can run together: under a minute instead of over two. It needs `Qt6Core.dll` and `Qt6Network.dll` as well, and opens no microphone.
