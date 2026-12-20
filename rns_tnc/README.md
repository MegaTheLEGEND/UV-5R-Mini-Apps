# RNS TNC

A KISS modem app for Open-UV5R-Mini: a PC or phone runs
[Reticulum](https://reticulum.network) (Sideband, LXMF) and this app moves its
packets over AFSK on the air. Proposal and feasibility analysis:
[issue #16](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/issues/16).

```
PC / phone (RNS, Sideband)
      │  KISS over the programming cable (115200 8N1)
      │  or the radio's Bluetooth LE serial link (Nordic UART)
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
3. Open **RNS TNC** from the apps menu. Connect the programming cable, or
   press `4` to switch the host link to **Bluetooth LE** (the setting is kept
   in appdata with the RX mode).
4. BLE once: pair the PC or phone with the radio — MENU → BLUETOOTH →
   BLUETOOTH ON (type the six-digit `CODE` shown on the main screen), or use
   BT SERIAL's `5` pairing mode. With the default firmware
   (`ENABLE_BT_PAIRED_ONLY=1`) only a paired host is accepted; after pairing
   it reconnects encrypted without the code. The app screen shows `BLE ...`
   while advertising (`PAIR: BLUETOOTH ON` on the status row), then `BLE OK`
   when the host is connected.

| Key | Action |
|---|---|
| `4` | host link: programming cable ↔ Bluetooth LE (saved in appdata) |
| `*` | RX modem mode Bell 202 1200/2200 ↔ FFSK 1200/2400 (saved in appdata) |
| `5` | send KISS READY to the host by hand (resync a stalled host) |
| `0` | reset counters |
| `EXIT` | close the app (modem stops; BLE is stopped unless BLUETOOTH ON keeps the link) |

The screen title shows the link (`CABLE`, `BLE OK`, `BLE ...` or `NO LINK`),
the current VFO frequency and RX mode (`144.390  RX 1200/2200`), the state
(`IDLE` / `CSMA WAIT`) with RSSI, the frame counters (`RX` from the air, `TX`
transmitted, `IN` KISS frames accepted from the host, `DRP` dropped, `DEN` TX
denied, `WFAIL` host write failures on cable or BLE), the KISS parameters
(`TD/P/SL/T`), the BK4819 FSKRX `SYNC`/`BAD` counters, and the Reticulum logo
at the bottom right. In BLE wait the status row says `PAIR: BLUETOOTH ON`.
With the cable monitor open, `!app stat` prints the full BK4819 FSKRX counters
(`syncs done words frames bad order`) and `!app raw` the last 32 FIFO words,
for bench diagnostics.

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
* `ble_bridge.py` — PC bridge for the app's BLE option: connects to the radio's
  Nordic UART Service with `bleak` (`pip install bleak`) and exposes it as a
  TCP port (`127.0.0.1:5005`). Pair the PC once first (step 4 above), then:

```
python3 ble_bridge.py --scan            # list radios with the NUS service
python3 ble_bridge.py                   # bridge localhost:5005
```

  In the RNS config use `port = socket://127.0.0.1:5005`; `UV5RInterface`
  opens it with `pyserial.serial_for_url` and the KISS/READY flow is the same.
  The BLE link carries 20-byte notifications (ATT MTU 23) (ATT MTU 23).
* `tnc_probe.py` — bench tool that speaks plain KISS without RNS: sets the TNC
  parameters, transmits an AX.25 UI test frame (the radio appends the FCS, so
  direwolf or another receiver can verify it), and prints everything received.
  It accepts a serial device or a pyserial URL (the BLE bridge):

```
python3 tnc_probe.py --port /dev/ttyUSB0 --call N0CALL-1 --repeat 5
python3 tnc_probe.py --port /dev/ttyUSB0 --listen-only
python3 tnc_probe.py --port socket://127.0.0.1:5005 --call N0CALL-1
```

## Why it is built like this

* **RAM only, no flash wear**: the KISS payload + FCS never exceeds 226 B
  because the host caps the MTU at 224, so frames live
  in RAM; the 1-byte appdata setting (RX mode + cable/BLE choice) is the only
  thing ever saved (on user action). Per-packet flash writes would exhaust a
  sector in hours-to-days — see the wear analysis in
  [UV-5R-Mini-Apps issue #16](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/issues/16).
* **BLE option without firmware changes**: key `4` switches to the core's
  existing BLE serial service (`bt/bt.h`: `BT_Init`, `BT_Send`,
  `BT_IsConnected`; Nordic UART Service, same as BT SERIAL/BT CHIRP). The
  receive callback copies into a 256-byte app ring drained in the tick, so
  `BT_Send`/`BTLE_Tick` re-entry cannot corrupt the KISS parser. The app stays
  in the APPS section (no `APP_BT` flag); it calls `BT_Init(bt_rx)` every tick
  while BLE is selected, so it also keeps the handler if BLUETOOTH ON lends
  the link to the core monitor between ticks. Flow control is unchanged: one
  KISS frame in flight, the radio answers READY when it is on the air or
  dropped.
* **One frame in flight**: with flow control the host waits for READY after
  each frame; drops (busy/oversize) also answer READY, so the host can never
  deadlock against the radio.
* **~400 B of app RAM** (256 B frame buffer + small state), no malloc, all
  work per tick bounded (KISS drain capped per tick, CSMA deadline-based).
* **TX AFSK workaround for NRFB 1.0.26**: the app does not call
  `RADIO_SendAfsk`, because on NRFB (BK4819 `REG_00 = 0x4829`, firmware
  `v1.0.26`) `BK4819_TxMonitor(true)` writes `REG_48 = 0xB8A2` and that kills
  the tone modulation on the air (an unmodulated carrier). Instead it calls
  `RADIO_TxTone(17, false)` and keys the Bell 202 words on `REG_71`/`REG_72`
  itself with the same HDLC/NRZI bit stream, preamble/post flags, stuffing and
  pacing as `RADIO_SendAfsk`. Root cause and hardware evidence:
  [Open-UV5R-Mini#150 comment](https://github.com/MegaTheLEGEND/Open-UV5R-Mini/issues/150#issuecomment-7887469467).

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
* Static RAM about 650 B of the 1536 B an app gets (256 B frame buffer +
  256 B BLE receive ring + state), no malloc.
* The app renders with the firmware's own preview harness
  (`tests/extra_preview.c`, a stand-in LCD): title, `LINK`, frequency and mode
  (`145.520  RX 1200/2200` in the harness), RSSI, RX/TX/IN/DRP/DEN/WFAIL
  counters, SYNC/BAD, the KISS parameters, `IDLE`, and the 32x32 Reticulum
  logo; `*` switches the RX mode 1200/2200 ↔ 1200/2400. That is where the
  card's picture was taken from. No transmission, no drawing outside the
  screen (the logo is drawn with valid ST7735S windows).
* A host↔radio KISS round-trip simulation (`validation/kiss_simtest.py`:
  escape/FCS/param/flow-control edge cases) and the host interface with a fake
  serial port (`validation/uv5r_iface_simtest.py`) pass.
* The host interface loaded by a real RNS 1.6.2 instance, two nodes over a
  simulated radio that enforces the app's KISS rules (224 B cap, READY flow
  control): announce, link request/proof, packets up to the negotiated 143 B
  link MDU and a 1000 B resource transfer all pass, every KISS frame ≤ 211 B;
  link MTU negotiation signals 224 (`FIXED_MTU`).
* **BLE app link build** (2026-12-20): built against the firmware headers with
  the site wasm toolchain and clean under `gcc -std=c11 -Wall -Wextra` on the
  current tree and on `v1.0.22`; preview harness shows `CABLE`/`BLE ...`,
  `PAIR: BLUETOOTH ON`, and the updated key hints.
* **Hardware BLE host link** (2026-12-20, same UV-5R Mini NRFB unit, firmware
  `v1.0.26-web-9269a36c-cbcbdbe`, no firmware change): paired the PC (Linux
  BlueZ) once with MENU → BLUETOOTH → BLUETOOTH ON (`CODE nnnnnn` on the main
  screen); the app in BLE mode showed `BLE OK` when `ble_bridge.py` connected
  to the Nordic UART Service. Host→radio: `tnc_probe.py --port
  socket://127.0.0.1:5005` set the four KISS parameters and sent a 24 B AX.25
  UI frame; the app showed `IN 000001`, `TX 000001`, `WFAIL 00000`, the host
  received `READY 0x01` (`C0 0F 01 C0`), and a HackRF capture at 144.390 MHz
  decoded the frame (`CQ > LU9XYZ-1`, info `BLE TEST`, FCS `0x1741`). Radio→host:
  a 38 B Bell 202 AX.25 frame sent from the HackRF was received by the radio
  (`RX 000003`) and delivered over BLE as three complete KISS frames to the
  bridge, with `WFAIL 00000`. After pairing, with BLUETOOTH OFF in the menu
  the app still started the BLE link and the paired PC reconnected; the title
  changed `BLE ...` → `BLE OK` → `BLE ...` as the bridge connected/stopped.
  Full 224 B frames over BLE: host→radio sent a worst-case 224 B payload
  (escaped KISS frame 451 B, written in 0.06 s); the app accepted it
  (`IN 2`, `TX 2`, `WFAIL 0`), the host got `READY` after 2.89 s, and a
  HackRF capture decoded the 226 B air frame (224 B payload + FCS `0x9e54`,
  burst 1.829 s). Radio→host received the 224 B Reticulum announce packet
  from `rns_packets.json` on attempt 5/8 (`RX 1`, `WFAIL 0`) and the bridge
  delivered the exact 224 B KISS frame to the host. Other
  firmware/hardware revisions and BLE latency for back-to-back frames were
  not bench-tested.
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
* **On-air AFSK TX waveform with the NRFB workaround** (2026-12-20, UV-5R Mini
  NRFB: `kind=02`, `layout=04`, `api=000100D4`, firmware
  `v1.0.26-web-9269a36c-cbcbdbe`, BK4819 `REG_00 = 0x4829`): a 47 B AX.25 UI
  frame (FCS `0x98C8`) was sent over the radio and captured with a HackRF One
  (144.390 MHz, 2 MS/s). FM demodulation + Bell 202 AFSK decoding recovered
  the complete 49 B frame (payload + FCS) with a valid FCS. Not tested on NRF
  or other firmware/hardware revisions. Before the workaround, the same app
  and same firmware emitted an unmodulated carrier because `RADIO_SendAfsk`
  called `BK4819_TxMonitor(true)` (see issue #150 comment above).
* **Reticulum packet reliability check** (2026-12-20, same UV-5R Mini NRFB
  unit, firmware `v1.0.26-web-9269a36c-cbcbdbe`): real Reticulum 1.6.2 packet
  bytes were generated for 4 sizes (115, 147, 211 and 224 B; data/announce
  headers). **TX: 8/8** packets sent from the radio over KISS were captured by
  HackRF and decoded AFSK bit-exact with valid FCS (two passes over all four
  sizes). **RX: intermittent.** Bell 202 from the HackRF decoded occasionally
  into exact KISS payloads at the host, but single-attempt success was low:
  115 B delivered 2/10 attempts, 147 B 0/10, 211/224 B 0/5; a packet-level
  round-trip (radio TX -> HackRF decode -> HackRF TX -> radio RX -> KISS) took
  6 attempts for the 115 B packet and 13 for the 147 B packet, both exact
  after retries. The modem's `syncs`/`done` counters show it often misses sync
  or ends with bad FCS (`!app stat`), matching the firmware's experimental
  `FSKRX` status. Note: the BK4819 FSK receiver window is 250 B after sync, so
  a 211/224 B frame with the default `TXDELAY = 300 ms` (45 preamble flags)
  exceeds it (211/224 B frames fail with 45 flags; a 224 B frame fits with
  8 flags and decoded once).
* **End to end in the firmware's own emulator** (`validation/rns_tnc_emu.mjs`):
  the app is built with the Apps page's wasm toolchain, installed on a
  simulated external flash, opened with a key, and driven over the wired link
  with exact bytes — so the whole shipped app runs, not a host stand-in. Checks:
  KISS parameters reach the screen; a data frame goes on the air and the tone
  pairs the transmitter is keyed with are read back and compared **bit for
  bit** with payload + FCS + `TXDELAY` preamble flags, and the log is checked
  for no `REG_48 = 0xB8A2` (NRFB workaround) write; the host gets
  `READY 0x01`; a frame injected at the BK4819's modem comes out of the KISS
  port as the payload with the FCS stripped; one frame in flight, the 224/225 B
  MTU edge, `EXIT`, a frequency outside the amateur bands (denied with the
  reason on the screen and READY, so the host never stalls) and a CHIRP hello
  taking the cable mid-session all behave as described above. The harness needs
  two things from `emu/boot_chain.py`: a `SYSTEM_Raw` clock (without it the
  AFSK pacing loop never ends) and the `#tone` line, so it skips itself on an
  emulator without them.

**Not hardware-tested yet:** the KISS serial path, TX start, the on-air AFSK
waveform and a first hardware AFSK RX check are verified on UV-5R Mini NRFB
with firmware `v1.0.26-web-9269a36c-cbcbdbe` (HackRF decode of full TX frames
with valid FCS; HackRF-to-radio Bell 202 RX decoded exact KISS frames but
intermittently), but a full link still needs a second station / more RX
reliability work. Bench sequence:

1. TX check with a second receiver / direwolf (tones, FCS, preamble length) —
   a HackRF capture already decoded a 47 B frame (payload + FCS) from the
   air with the NRFB workaround; a second receiver is still useful for the
   full-size frame and the cable/PTT interlock edge.
2. RX check: Bell 202 from a reference TNC vs the BK4819 modem modes — the
   app's mode 0 is Bell 202 1200/2200 (`REG_58 = 0x3FC3`, TA1JS's values) and
   decoded 1200/2200 from the HackRF, while mode 1 is FFSK 1200/2400;
   reliability is still low/intermittent (the firmware marks `FSKRX`
   experimental), so more bench work is needed before relying on RX.
3. Full Reticulum link over RF between two nodes on the same amateur frequency
   (the app does not retune: it uses the current VFO, shown on the screen).
4. Max-size frame waveform (~2 s on air) and the cable: the app keys the radio
   itself (`RADIO_StartTx` runs the radio's own checks — band, TX lock,
   calibration, AM/USB, air band) and waits 40 ms of cable quiet before each
   frame; a CHIRP hello ends the serial session at once and programming takes
   over. The core's own cable interlock (`APP_TxRefusal` → `SERIALGUARD`) is
   internal to `app.c` and not part of what a module may call, so bench-verify
   that the two agree on a real radio: programming must always win, and a KISS
   session must keep transmitting.

## Notes for the maintainer

* The 32x32 screen logo is a one-bit rendition of the Reticulum logo from
  `markqvist/Reticulum` (`docs/source/graphics/rns_logo_256.webp`), Copyright
  (c) 2016-2026 Mark Qvist, under the Reticulum License; attribution is also
  in the source comment next to `RNS_LOGO`.
* No `manifest.json` `id`: the app was never part of the firmware, so the page
  gives it one from 30 up.
* `system: 1.0.22` is the oldest system with the serial feature table
  (`SYS_FEATURE_SERIAL`) and `RADIO_TxRefusal` in `modules.def`; the app
  compiles against those headers, and not against 1.0.20's.
* BLE is an in-app option (key 4), not a second app: it uses the public
  `bt/bt.h` functions already in `modules.def` since 1.0.22, so no firmware
  change is needed. Pairing is deliberately left to the firmware's own
  BLUETOOTH ON / BT SERIAL flow: a third-party app's pairing mode would be
  closed by the core's passkey display (`bt_pair_tick` only exempts built-in
  BT SERIAL/BT CHIRP), so the app asks the user to pair once in the menu and
  reconnects encrypted afterwards.
* If the core's cable interlock turns out to block an app's own TX on a real
  radio (it does not in the emulator: the session claims the cable and the app
  keys the radio), the BLE option sidesteps it entirely.
