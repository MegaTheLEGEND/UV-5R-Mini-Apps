# NXDN96 (two-way)

Receive and talk from the built-in microphone, with the 450-470 MHz sweep (key 1) and trunk following (key 6). A call
is sent as a header, then by turns a frame with voice and a frame with the signaling, then a release (NXDN TS 1-B, 4.1).

License: GPL-3.0-or-later. The voice coder is this project's AMBE quantizer over the analyzer of OP25's
`imbe_vocoder` (GPL-3.0-or-later); the decoder is mbelib (ISC, `MBELIB-COPYRIGHT`). AMBE is covered by patents of
Digital Voice Systems in some countries.

The transmission is read by DSDcc on a PC. **Not yet tried on the air or with another radio.**

Notice and added terms: `../LICENSE-DIGITAL.md`. By @MegaTheLEGEND. Free at github.com/MegaTheLEGEND.
