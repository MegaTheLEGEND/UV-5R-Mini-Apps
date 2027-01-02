# dPMR (two-way)

Receive and talk from the built-in microphone, on the radio itself. Channels and zones, recent calls, channel scan (5).

License: GPL-3.0-or-later. The voice coder is this project's AMBE+2 quantizer over the analyzer of OP25's
`imbe_vocoder` (GPL-3.0-or-later); the decoder is mbelib (ISC, `MBELIB-COPYRIGHT`). AMBE is covered by patents of
Digital Voice Systems in some countries.

**Not yet tried with another maker's radio.**
sender or receiver to compare with.

A call now begins with a header frame (who calls whom and the color code). Its layout was taken from DSDcc's dPMR
decoder, not checked against the ETSI text or another radio.

Notice and added terms: `../LICENSE-DIGITAL.md`. By @MegaTheLEGEND. Free at github.com/MegaTheLEGEND.
