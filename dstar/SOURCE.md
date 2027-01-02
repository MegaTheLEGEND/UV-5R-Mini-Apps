# D-STAR (two-way)

Receive and talk from the built-in microphone, on the radio itself, with a short message sent along. Channels and
zones, recent calls, channel scan (5). RPT1 and RPT2 in the settings send a call through a repeater (the module letter last, as
`W1ABC B`; RPT2 empty means its gateway, module G). With RPT1 empty a call goes DIRECT. The offset and tone come
from the channel.

License: GPL-3.0-or-later. The voice coder is this project's AMBE quantizer over the analyzer of OP25's
`imbe_vocoder` (GPL-3.0-or-later); the decoder is mbelib (ISC, `MBELIB-COPYRIGHT`). AMBE is covered by patents of
Digital Voice Systems in some countries.

**Not yet tried with another maker's radio.**

Notice and added terms: `../LICENSE-DIGITAL.md`. By @MegaTheLEGEND. Free at github.com/MegaTheLEGEND.
