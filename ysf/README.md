# YSF (System Fusion): talk and listen

## What it can do

- Calls by callsign, with the repeater links shown.
- Receives both the narrow voice (DN) and the wide voice (VW), and tells them apart by itself.
- Talks in DN.
- **Talking:** hold PTT. The radio's built-in microphone is turned into digital voice on the radio itself, and the radio
  chip sends it. No wire or computer is needed.
- **Receiving:** the app reads the signal and shows who is calling. Hearing the voice on the radio's speaker needs the
  wire mod. Without it, voice can go to a phone or Bluetooth speaker where the system supports that.

## How to use it

- **From the main screen:** set the channel or VFO's MODULATION to this mode. The app listens there, and PTT opens it. An app
  opened by PTT closes after 10 seconds of quiet (system 1.0.30).
- **From the apps menu:** it stays open until you press EXIT.

| Key | Does |
|---|---|
| PTT | talk |
| UP / DOWN | channel or frequency |
| MENU | settings |
| 2 | recent calls; MENU on one answers it |
| 3 | zone |
| 4 | channel or VFO |
| 5 | scan the memory channels (needs the wire mod) |
| 7 / 8 | wire level |
| * | flip the signal levels |
| EXIT | back, or leave |

## How it works

The app finds the YSF sync, reads the call header and the voice frames, and cleans up the voice before playing it. It sends DN frames.

The app carries its own AMBE voice coder and uses mbelib to decode. AMBE is covered by patents of Digital Voice Systems in some countries.

## What it does not do

- Talking in VW.
- Encrypted calls: silent.

## What more room could add

Ideas, not promises. None of these is built or measured unless a size is given.

- Talking in wide voice (VW).
- A DG-ID setting.
- A saved list of callsigns.

## Why this one is over 48 KB

I try to keep apps within 48 KB (49,152 bytes). A bigger app has to run from the radio's shared app cache, where, when
there is no free room, it pushes out copies of other apps, and those then have to be written again. Flash memory wears with writing. This app is
59,260 bytes, over that line, because I could not fit everything it does in less. It needs system 1.0.30 or later, and the
limit there is 60 KB.

## Before you rely on it

- Checked with PC decoders and the emulator only. It has not been tried with another maker's radio.
- Talking transmits with the radio chip's transmit filters off. Check your license and the rules for the frequency.
- Never tested on the NRFB radio.
