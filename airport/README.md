# AIRPORT

Listens to air traffic control at the world's large airports on a Baofeng UV-5R Mini running
[Open-UV5R-Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini). AM, receive only. Pick a country, then an airport, and it scans
that airport's frequencies. The scan, squelch, monitor and skip marks work as in [RAILROAD](../railroad), by @TrimbleSoftware.

> Version 1.0 tested on real radio hardware "UV5RMINI NRF V0.26, Hardware:V1.0".

![The countries, the airports, a scan holding on a tower](airport-screens.png)

## What is in it

1,074 airports in 215 countries, 4,401 frequencies: the airports [OurAirports](https://ourairports.com) calls "large" that have
an IATA code and at least one airband frequency there. 95 others have none in its data, so they are left out. Many of those are in
China and India.

**The data is made by volunteers and can be wrong or out of date. Do not use it for flying.**

## Install

You need Chrome or Edge, and system 1.0.22 or newer on the radio.

1. Open the [Make an app](https://megathelegend.github.io/Open-UV5R-Mini/remote.html#make) page.
2. Click **Open files** and choose `airport.c`, `airports.h` and `manifest.json` together.
3. Click **Build** and check that there are no errors.
4. Connect the radio by cable or Bluetooth, then click **Build and install**.
5. Press MENU on the radio. It restarts, and AIRPORT is in MENU → APPS.

It takes about 39 KB, so it runs from the big run slot.

## Keys

In the lists of countries and airports:

| Key | What it does |
| --- | --- |
| `UP` / `DOWN` | move; held, it repeats |
| `2`-`9` | jump to a letter, as on a phone: `8` goes to T, again to U, again to V |
| `*` | a page on |
| `MENU` | open |
| `EXIT` | back, or leave the app |

On an airport's frequencies:

| Key | What it does |
| --- | --- |
| `UP` / `DOWN` | the frequency above or below; while scanning, the direction of the scan (and on from a signal it is holding on) |
| `*` | start the scan, stop it, or go on from a signal it is holding on |
| `MENU` | skip this frequency in the scan, or stop skipping it |
| `MENU` held 1 second | all of them: clear every skip if there are any, otherwise skip all |
| `=` held 1 second | monitor: the squelch is open until you let go |
| `EXIT` | back to the airports |

On every screen:

| Key | What it does |
| --- | --- |
| `LAMP` | the flashlight, on or off (no flashing mode while the app is open) |
| `LAMP` twice | a QR code that opens this page on a phone. Any key, or `LAMP` twice again, goes back. The scan goes on meanwhile |
| `LAMP` held | the radio's help page |

PTT leaves the app and acts on the radio's selected side as usual, not on the airport's frequency.

## Scan

- It starts when you open an airport. A green box means that the scan takes the frequency, an empty one that it skips it.
- **ATIS, weather and VOLMET are skipped at first.** They never stop talking, so the scan would never leave them. Tune them by hand, or press
  `MENU` on them to scan them too. (Where an airport has nothing else, they are not skipped.)
- It holds on a signal, and for 3 seconds after it, to catch the reply.
- While the scan runs between frequencies, `MENU` only says `STOP FIRST`.
- It needs a squelch of 1 to 9. At 0 the squelch is always open, so the app shows `SQ0 NO SCAN`.
- Skips are kept for each airport, for the last 31 airports where you changed any. They are saved 5 seconds after a change, or
  when you leave. The app also opens its lists at the airport you used last.

## Names

| On the screen | What it is |
| --- | --- |
| `CLEARANCE`, `CLNC/GND` | clearance delivery; delivery and ground on one frequency |
| `TWR/CTAF` | the tower, and the common traffic frequency when it is closed |
| `APP/DEP`, `APP/TWR` | two services on one frequency |
| `PRECISION` | precision approach radar |
| `N` `S` `E` `W` | that side |
| `R08` | runway 08/26; only the lower number is shown |
| `ARR` `DEP` `FIN` `ALT` `VFR` | arrivals, departures, final, alternate, visual traffic |

Frequencies show as on a chart. In Europe a name such as `121.935` is an 8.33 kHz channel, and the radio is tuned to its real
carrier, 121.9333 MHz. Military UHF is left out. An ATIS between 108 and 118 MHz is sent by a VOR navigation beacon.

## Still to check on a radio

- [ ] The squelch opens on AM signals at the level the setting suggests
- [ ] A strong, close signal sounds clean (the app sets the gain itself, as AM FIX does)
- [ ] An ATIS between 108 and 118 MHz can be heard

## New data, and corrections

`airports.h` is made by a script, from OurAirports' files:

```
git clone --depth 1 https://github.com/davidmegginson/ourairports-data
python mkairports.py ourairports-data
```

It prints what it left out. City names and service names are corrected in the tables at its top. A wrong frequency is best corrected at
[ourairports.com](https://ourairports.com); it is in the data the next day. Raise `APP_VERSION` and the manifest's version after a new run.

## Files

| File | What |
| --- | --- |
| `airport.c` | the app |
| `airports.h` | the airports, made by `mkairports.py` |
| `manifest.json` | its name, version and description for the Apps page |
| `airport.png` | the picture on its card |

## Sources

Airports and frequencies: [OurAirports](https://ourairports.com/data/), public domain, files of 1 January 2027. The scan is made after
RAILROAD. The gain steps are those of the firmware's AM FIX (`src/radio/radio.c`).
