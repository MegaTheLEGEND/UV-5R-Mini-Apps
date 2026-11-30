# Apps for the UV-5R Mini

The apps of [Open-UV5R-Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini) that are not part of the firmware. Each one is a
single C file. Install them from the [Apps page](https://megathelegend.github.io/Open-UV5R-Mini/remote.html#apps): they go into
the radio's external flash and leave the main flash alone.

| App | What | Category |
| --- | --- | --- |
| [AES TEXT](aestext.c) | **Research only, for a dummy load.** Encrypted text in servers and channels | Digital |
| [ANTENNA](antenna.c) | antenna lengths for a frequency | Tools |
| [BITCHAT](bitchat.c) | the [Bitchat](https://github.com/permissionlesstech/bitchat) mesh over Bluetooth: public and private chats | Bluetooth |
| [BREAKOUT](breakout.c) | a game | Games |
| [CALC](calc.c) | a calculator | Tools |
| [CW BEACON](cwbeacon.c) | a line of Morse, once or every few minutes | Digital |
| [DODGE](dodge.c) | a game | Games |
| [GLASS](glass.c) | hundreds of MHz on one screen; receive only | Listen |
| [LEVEL](level.c) | signal levels, to compare antennas | Tools |
| [MDC ID](mdcid.c) | MDC1200 unit numbers; receive only | Digital |
| [METRONOME](metronome.c) | 30 to 240 beats a minute | Tools |
| [MINES](mines.c) | a game | Games |
| [REFLEX](reflex.c) | how fast are you | Games |
| [SAT](sat.c) | FM satellites with the Doppler shift followed; receive only | Listen |
| [TONECALL](tonecall.c) | tone bursts for repeaters | Tools |

Most of these have only been tried on a PC and in an emulator. What was tried on a radio is in the firmware's
[testing.md](https://github.com/MegaTheLEGEND/Open-UV5R-Mini/blob/main/testing.md).

## How the page finds them

Every `.c` file here with a `USER_APP` line is an app. The site has a copy and looks at this repository when you open it, so a
change here shows up on the Apps page within minutes. New versions of the copy are made once a day.

| In the file | What it does |
| --- | --- |
| the first comment | the text on the card |
| `#define APP_VERSION "1.0"` | raise it with every change: the page offers an update when it is higher than the radio's |
| `#define APP_TITLE "Calc"` | the name on the card |
| `#define APP_CATEGORY "Tools"` | Tools, Listen, Digital, Games, Bluetooth or Other |
| `#define APP_NEWS "..."` | what this version brought, in a few words |
| `#define APP_NEEDS "..."` | a system function that an older system may not have |
| `#define APP_WARN "..."` | a warning on the card |
| `#define APP_QUIET 1` | its keys leave dual watch alone (games) |
| `pictures/NAME.png` | the picture on the card |

How to write one: [MAKE-APPS.md](https://github.com/MegaTheLEGEND/Open-UV5R-Mini/blob/main/docs/MAKE-APPS.md). Pull requests are
welcome. Your own apps can also stay in your own repository: paste its link on the Apps page.

## Checking a change

The tests are in the firmware's repository, which expects this one next to it (or its folder in `UV5R_APPS`):
`python tests/extra_host.py`, `node tests/userapp_host.mjs`, `node tests/bitchat_host.mjs`.
