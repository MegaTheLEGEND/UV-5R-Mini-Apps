# D-STAR: talk and listen

## What it can do

- Calls with MY CALL and UR CALL, and a 20 character message sent along.
- Repeater use: set RPT1 and RPT2 (the module letter last, as `W1ABC B`). With RPT1 empty the call is direct.
- Shows who is calling even if you tune in late, and the message that comes with the call.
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

The header carries the calls and repeaters. Voice frames and slow data (the message, and the header again) follow it.

The app carries its own AMBE voice coder and uses mbelib to decode. AMBE is covered by patents of Digital Voice Systems in some countries.

## What it does not do

- Reflector control from menus.
- Sending positions: the radio has no GPS.

## What more room could add

Ideas, not promises. None of these is built or measured unless a size is given.

- Saved callsigns and repeaters, so they are picked instead of typed. The app has about 700 bytes to spare.
- Showing positions that other radios send (D-PRS).

## Why it stays under 48 KB

This app is 48,404 bytes, and the limit here is 49,152 (48 KB). The system can run apps up to 60 KB from 1.0.30, but I
hold this one to 48 KB on purpose. A bigger app has to run from the radio's shared app cache, where, when there is no free
room, it pushes out copies of other apps, and those then have to be written again. Flash memory wears with writing, and I would rather not spend it
where I don't have to. Staying under 48 KB also means the app's size doesn't require 1.0.30.

## Before you rely on it

- Checked with PC decoders and the emulator only. It has not been tried with another maker's radio.
- Talking transmits with the radio chip's transmit filters off. Check your license and the rules for the frequency.
- Never tested on the NRFB radio.
