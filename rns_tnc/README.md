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
  `~/.reticulum/interfaces/UV5RInterface.py` and use the snippet in
  `config-snippet.rns` (RNS loads it through its official external-interface
  mechanism: `type = UV5RInterface` → that file → its `interface_class`).
  It declares **MTU 224** (payload + 2 B FCS must fit the radio's RX modem
  FIFO, `FSKRX_LEN` = 250 B, with bit-stuffing headroom; RNS's absolute
  minimum MTU is 219), paces its serial writes (≤192 bytes per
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

Written against the documented firmware APIs (`app/userapp.h`, `app/serial.h`,
`radio/radio.h`, `radio/fskrx.h`, `radio/ax25.h`). Verified so far:

* `gcc -std=c11 -Wall -Wextra` clean against the firmware's own headers and
  host stubs (`tests/`, `tests/stubs/`, `src/`), on the current `main` and on
  `v1.0.22`, the oldest system the app installs on (`APP_TxRefusal` and
  `SerialFeature_t` appear there).
* Static RAM 384 B of the 1536 B an app gets (the frame buffer is 256 B).
* The app renders with the firmware's own preview harness
  (`tests/extra_preview.c`, a stand-in LCD): title, `LINK`, the RX mode line,
  the KISS parameters, `IDLE` and the counters; `*` switches 1200/1800 ↔
  1200/2400. That is where the card's picture was taken from. No transmission,
  no drawing outside the screen.
* A host↔radio KISS round-trip simulation (`validation/kiss_simtest.py`:
  escape/FCS/param/flow-control edge cases) and the host interface with a fake
  serial port (`validation/uv5r_iface_simtest.py`) pass.

**Not hardware-tested yet.** Bench sequence:

1. KISS loopback over the cable with `tnc_probe.py` (counters move, no RF).
2. TX check with a second receiver / direwolf (tones, FCS, preamble length).
3. RX check: Bell 202 from a reference TNC vs the BK4819 modem modes
   (1200/1800 and 1200/2400) — the modem's tone pair is not exactly Bell 202;
   this is the main open risk.
4. Max-size frame (~2 s on air) and the cable TX gate: the core refuses an
   app's own TX while the cable is in use (`APP_TxRefusal` → `SERIALGUARD`,
   40 ms of quiet after the last cable byte, `app/serialguard.c:66-70`). The
   app waits it out before keying; bench-verify the added latency per frame.

## Notes for the maintainer

* No `manifest.json` `id`: the app was never part of the firmware, so the page
  gives it one from 30 up.
* `system: 1.0.22` is the oldest system with the serial feature table and
  `APP_TxRefusal`; the app compiles against those headers, and not against
  1.0.20's.
* If the cable TX interlock cannot be relaxed for claimed serial sessions, a
  Bluetooth-serial variant (like BT SERIAL) would sidestep it entirely.
