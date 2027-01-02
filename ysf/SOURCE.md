# YSF (two-way)

Receive and talk from the built-in microphone, on the radio itself. Channels and zones, recent calls, channel scan (5).

- Receive: the narrow voice (DN) and the wide voice (VW). The app tells them apart by itself.
- Talk: the narrow voice (DN) only.
- Received voice is cleaned up before it is played.

The app is 59,220 bytes. It needs a system with apps up to 60 KB (MAP_APP_MAX).

License: GPL-3.0-or-later. The voice coder is this project's AMBE+2 quantizer over the analyzer of OP25's
`imbe_vocoder` (GPL-3.0-or-later); the decoder is mbelib (ISC, `MBELIB-COPYRIGHT`). AMBE is covered by patents of
Digital Voice Systems in some countries.

**Not yet tried with another maker's radio.**

Notice and added terms: `../LICENSE-DIGITAL.md`. By @MegaTheLEGEND. Free at github.com/MegaTheLEGEND.
