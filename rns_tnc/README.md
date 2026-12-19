# RNS TNC

A KISS modem app for Open-UV5R-Mini: a PC or phone runs
[Reticulum](https://reticulum.network) (Sideband, LXMF) and this app moves its
packets over AFSK on the air. Proposal and feasibility analysis:
[issue #16](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/issues/16).

```
PC / phone (RNS, Sideband)
      │  KISS over the programming cable, 115200 8N1
      ▼
UV-5R Mini: RNS TNC app ── CSMA, HDLC flags, NRZI, CRC-16 FCS
      ▼
BK4819: AFSK 1200/2200 out (tone generator), FSK modem in
      ▼
144-148 MHz
```

The radio only adds FCS + flags + NRZI + tones and reverses it on receive;
frames ride **raw** (no AX.25 header): the radio's AX.25 receiver validates
only HDLC framing, a minimum length (18 B) and the FCS — it does not parse
addresses (`radio/ax25.c`, `AX25_RxBit`). The host path is the bundled
`UV5RInterface` module: the stock `KISSInterface`/`AX25KISSInterface` cannot
be configured for this radio (their `HW_MTU = 564` is hardcoded with no `mtu`
config option, and each frame leaves in a single serial burst).

## Radio side

1. Build and install the app with the web builder ("Make an app"), or flash a
   system build that includes it.
2. Tune the radio to your packet frequency (the app uses the current VFO).
3. Connect the programming cable and open **RNS TNC** from the apps menu.

| Key | Action |
|---|---|
| `*` | RX modem mode 1200/1800 ↔ 1200/2400 (saved in appdata, the only flash write) |
| `5` | send KISS READY to the host by hand (resync a stalled host) |
| `0` | reset counters |
| `EXIT` | close the app (modem stops: a background app has no serial session) |

The screen shows the RX mode, the KISS parameters the host sent, the state
(IDLE / CSMA WAIT), and counters: `RX` frames from the air, `IN` KISS frames
accepted from the host, `AIR` transmitted, `DRP` dropped, `DEN` TX denied,
`WFAIL` cable write failures.

## Host side (in `host/`)

* `uv5r_interface.py` — Reticulum interface module. Save it as
  `~/.reticulum/interfaces/UV5RInterface.py` and add the snippet in
  `config-snippet.rns` under the top-level `[interfaces]` section (RNS loads
  it through its official external-interface
  mechanism: `type = UV5RInterface` → that file → its `interface_class`).
  It declares **MTU 224** (payload + 2 B FCS must fit the radio's RX modem
  FIFO, `FSKRX_LEN` = 250 B, with bit-stuffing headroom; RNS's absolute
  minimum MTU is 219) and `FIXED_MTU = True`, so RNS clamps link/resource
  traffic to 224 (without it, link requests signal RNS's global MTU 500);
  plain single-packet traffic is still sized by RNS's global MTU, so only
  frames up to 224 B fit on the air. It paces its serial writes (≤192 bytes per
  20 ms; the radio's serial ring is 256 bytes), and uses Reticulum's KISS READY
  flow control so exactly one frame is in flight. `id_callsign`/`id_interval`
  send a station ID beacon for ham licensing. On Android, subclass and
  override `_open_serial()` to plug in `usb-serial-for-android`.
* `tnc_probe.py` — bench tool that speaks plain KISS without RNS: sets the TNC
  parameters, transmits an AX.25 UI test frame (the radio appends the FCS, so
  direwolf or another receiver can verify it), and prints everything received:

```
python3 tnc_probe.py --port /dev/ttyUSB0 --call N0CALL-1 --repeat 5
python3 tnc_probe.py --port /dev/ttyUSB0 --listen-only
```

## Why it is built like this

* **RAM only, no flash wear**: the KISS payload + FCS never exceeds 226 B
  because the host caps the MTU at 224, so frames live
  in RAM; the 1-byte RX mode is the only thing ever saved (on user action).
  Per-packet flash writes would exhaust a sector in hours-to-days — see the
  wear analysis in [UV-5R-Mini-Apps issue #16](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/issues/16).
* **One frame in flight**: with flow control the host waits for READY after
  each frame; drops (busy/oversize) also answer READY, so the host can never
  deadlock against the radio.
* **~400 B of app RAM** (256 B frame buffer + small state), no malloc, all
  work per tick bounded (KISS drain capped per tick, CSMA deadline-based,
  TX via `RADIO_SendAfsk` like the APRS app).

## Status and bench plan

An app may only call the names the system links into it (`src/module/modules.def`):
the serial session comes from `SYS_Feature(SYS_FEATURE_SERIAL, SERIAL_FEATURE_REV)`
(`app/serial.h`: claim/read/write/release) and transmit control from
`radio/radio.h` (`RADIO_TxRefusal`, `RADIO_StartTx`, `RADIO_SendAfsk`,
`RADIO_EndTx`), with the CRC computed locally. Verified so far:

* `gcc -std=c11 -Wall -Wextra` clean against the firmware's own headers and
  host stubs (`tests/`, `tests/stubs/`, `src/`), on the current `main` and on
  `v1.0.22`, the oldest system with the serial feature and `RADIO_TxRefusal`
  in its `modules.def`.
* Static RAM 384 B of the 1536 B an app gets (the frame buffer is 256 B).
* The app renders with the firmware's own preview harness
  (`tests/extra_preview.c`, a stand-in LCD): title, `LINK`, the RX mode line,
  the KISS parameters, `IDLE` and the counters; `*` switches 1200/1800 ↔
  1200/2400. That is where the card's picture was taken from. No transmission,
  no drawing outside the screen.
* A host↔radio KISS round-trip simulation (`validation/kiss_simtest.py`:
  escape/FCS/param/flow-control edge cases) and the host interface with a fake
  serial port (`validation/uv5r_iface_simtest.py`) pass.
* The host interface loaded by a real RNS 1.6.2 instance, two nodes over a
  simulated radio that enforces the app's KISS rules (224 B cap, READY flow
  control): announce, link request/proof, packets up to the negotiated 143 B
  link MDU and a 1000 B resource transfer all pass, every KISS frame ≤ 211 B;
  link MTU negotiation signals 224 (`FIXED_MTU`).
* **Hardware serial/KISS path** (UV-5R Mini running the app, `/dev/ttyUSB0`,
  2026-12-16): the four TNC parameter frames are accepted silently; a 24 B KISS
  frame gets `READY 0x01` after 0.81 s and a 224 B frame after 1.98 s (on-air
  time at 1200 baud plus the 300 ms `TXDELAY`); a 225 B frame is dropped with
  `READY` in 0.11 s and not transmitted. Loaded by real RNS 1.6.2,
  `UV5RInterface` starts on `/dev/ttyUSB0` with MTU 224, and a 185 B announce
  is answered by `READY` 1.72 s later (RNS 1.6.2 stamps announces by default,
  adding a few seconds before the frame is written). The radio uses the current
  VFO; the successful TX timings show it was an amateur-band frequency. During
  RF TX the serial line shows ~20 bytes of `0xEE`/`0x66` noise outside any KISS
  frame; the interface ignores it.
* **End to end in the firmware's own emulator** (`validation/rns_tnc_emu.mjs`):
  the app is built with the Apps page's wasm toolchain, installed on a
  simulated external flash, opened with a key, and driven over the wired link
  with exact bytes — so the whole shipped app runs, not a host stand-in. Checks:
  KISS parameters reach the screen; a data frame goes on the air and the tone
  pairs the transmitter is keyed with are read back and compared **bit for
  bit** with payload + FCS + `TXDELAY` preamble flags; the host gets
  `READY 0x01`; a frame injected at the BK4819's modem comes out of the KISS
  port as the payload with the FCS stripped; one frame in flight, the 224/225 B
  MTU edge, `EXIT`, a frequency outside the amateur bands (denied with the
  reason on the screen and READY, so the host never stalls) and a CHIRP hello
  taking the cable mid-session all behave as described above. The harness needs
  two things from `emu/boot_chain.py`: a `SYSTEM_Raw` clock (without it
  `RADIO_SendAfsk`'s pacing loop never ends) and the `#tone` line, so it skips
  itself on an emulator without them.

**Not hardware-tested yet:** the KISS serial path and TX start above are
verified, but RF reception, the on-air waveform and a full link still need a
second receiver/station. Bench sequence:

1. TX check with a second receiver / direwolf (tones, FCS, preamble length);
   the READY timing above only shows that the radio transmitted.
2. RX check: Bell 202 from a reference TNC vs the BK4819 modem modes
   (1200/1800 and 1200/2400) — the modem's tone pair is not exactly Bell 202;
   this is the main open risk — and confirm received frames leave the KISS
   port.
3. Full Reticulum link over RF between two nodes on the same amateur frequency
   (the app does not retune: it uses the current VFO, and its screen does not
   show the frequency).
4. Max-size frame waveform (~2 s on air) and the cable: the app keys the radio
   itself (`RADIO_StartTx` runs the radio's own checks — band, TX lock,
   calibration, AM/USB, air band) and waits 40 ms of cable quiet before each
   frame; a CHIRP hello ends the serial session at once and programming takes
   over. The core's own cable interlock (`APP_TxRefusal` → `SERIALGUARD`) is
   internal to `app.c` and not part of what a module may call, so bench-verify
   that the two agree on a real radio: programming must always win, and a KISS
   session must keep transmitting.

## Notes for the maintainer

* No `manifest.json` `id`: the app was never part of the firmware, so the page
  gives it one from 30 up.
* `system: 1.0.22` is the oldest system with the serial feature table
  (`SYS_FEATURE_SERIAL`) and `RADIO_TxRefusal` in `modules.def`; the app
  compiles against those headers, and not against 1.0.20's.
* If the core's cable interlock turns out to block an app's own TX on a real
  radio (it does not in the emulator: the session claims the cable and the app
  keys the radio), a Bluetooth-serial variant (like BT SERIAL) would sidestep
  it entirely.
