# P25 (Phase 1): talk and listen

## What it can do

- Group calls, private calls and all calls, with your unit ID and NAC.
- Six saved talkgroups with names. Press 1 on a recent call to save its talkgroup.
- Find control channels, show the site, and follow calls on a trunked system (needs the wire mod).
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
| MENU | settings: talkgroup, ID, NAC, call type, squelch, power |
| 1 | talkgroups (MENU uses one, 1 types its number, 2 names it) |
| 2 | recent calls; MENU answers, 1 saves the talkgroup |
| 3 / 4 | zone / channel or VFO |
| 5 | scan (needs the wire mod); while following, hold a talkgroup |
| 6 | sweep (needs the wire mod); while following, skip |
| 9 | follow the control channel |
| 7 / 8 | wire level |
| EXIT | back, or leave |

## How it works

The decoder finds the P25 frame sync, corrects errors, and turns the IMBE voice frames into sound. Talking works the other
way: the microphone is coded as IMBE (from OP25's imbe_vocoder), framed with the NAC and talkgroup, and sent as four tones.
IMBE is covered by patents in some countries.

## What it does not do

- Encrypted calls: shown, but silent. (P25-E is a separate, listen-only app.)
- Phase 2 voice. (P25-P2 is a separate, listen-only app.)

## What more room could add

Ideas, not promises. None of these is built or measured unless a size is given.

- More than six talkgroups, and longer names.
- A recent-calls list that is kept after leaving the app.
- Caller names: a small list of unit IDs and who they are.

## Why it stays under 48 KB

This app is 49,136 bytes, and the limit here is 49,152 (48 KB). The system can run apps up to 60 KB from 1.0.30, but I
hold this one to 48 KB on purpose. A bigger app has to run from the radio's shared app cache, where, when there is no free
room, it pushes out copies of other apps, and those then have to be written again. Flash memory wears with writing, and I would rather not spend it
where I don't have to. Staying under 48 KB also means the app's size doesn't require 1.0.30.

## Before you rely on it

- Transmitting was received by a second radio. Talkgroup saving, scanning and following calls have not been tried on a radio.
- Talking transmits with the radio chip's transmit filters off. Check your license and the rules for the frequency.
- Never tested on the NRFB radio.
