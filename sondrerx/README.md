# SONDRE RX

Weather balloon (radiosonde) receiver for the Baofeng UV-5R Mini running
[Open-UV5R-Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini). It tunes 400 to 406 MHz, decodes the telemetry a sonde
sends down and shows it on the screen. Receive only: PTT does nothing while the app is open.

> **Was tested on a real radio and works: UV5RMINI NRF V0.26 Hardware:V1.0.** On January 1, 2027 it decoded two live balloons,
> and the data matched [SondeHub Tracker](https://sondehub.org). See [Testing](#testing).

## Supported sondes

| Sonde | Position, altitude, speed | Temperature | Humidity | Pressure | Battery |
| --- | --- | --- | --- | --- | --- |
| Vaisala RS41-SG, RS41-NG | yes | yes | yes | no | yes |
| Vaisala RS41-SGP | yes | yes | yes | yes | yes |
| GRAW DFM-09, DFM-17 | yes | yes | no | no | yes |
| GRAW DFM-06 | yes | yes | no | no | no |

Both families are decoded at the same time, so there is no type to choose. Meteomodem M10 and M20 are not supported.

## Requirements

- Open-UV5R-Mini 1.0.29 or newer. Systems from 1.0.22 need the
  [receive-audio wire mod](https://github.com/MegaTheLEGEND/Open-UV5R-Mini/blob/main/docs/RX-WIRE.md).
- 16 KB of app space: it fits the ordinary app slot.

## Install

1. Open the site's [Make an app](https://megathelegend.github.io/Open-UV5R-Mini/remote.html#make) page in Chrome or Edge.
2. Press **Open files** and choose `sondrerx.app.txt`, or this folder's `.c` and `.h` files and
   `manifest.json` together.
3. Connect the radio and press **Build and install**.
4. Press MENU on the radio. The app is then under MENU → APPS.

## Keys

| Key | Action |
| --- | --- |
| `*` | Search the band and stop on a sonde; again to stop the search |
| UP / DOWN | Tune 10 kHz |
| 0 to 9 | Type a frequency, six digits: `403210` is 403.210 MHz |
| MENU | Main page / second page |
| V/M | Meters, M/S, C / feet, MPH, F |
| EXIT | Cancel typing, stop the search, or leave |
| LAMP, twice quickly | The **About** page: a QR code that opens this README on a phone. Any key closes it |
| LAMP, once | Flashlight on / off |
| LAMP, held | Help |

## The screen

![The screens of SONDRE RX](sondrerx-screens.png)

Pictures from the emulator, playing recorded flights: the signal level and the empty battery are its own.

**Main page:** frequency and signal level, serial number and model, altitude, climb or fall, latitude and longitude, speed and the
direction it moves **to** in degrees, temperature, humidity, UTC time and the sonde's frame number.

**Second page:** highest altitude heard, pressure, battery, GPS satellites, the frequency the sonde says it sends on (RS41), frames read
(GOOD) and lost (BAD), errors repaired, and samples missed.

- After 5 seconds without data the values turn gray and `LOST` counts the time.
- `TEMP WAIT 12/51`: an RS41 sends its calibration in 51 parts, one a second. Temperature and humidity appear once their parts are in,
  which can take up to 51 seconds of good signal.
- The last position is saved on leaving the app, or about 15 seconds after the signal is lost. It is shown the next time the app opens.
  Switching off while a sonde is still being heard can lose the newest position.

## Notes

- Altitude is GPS height. For the RS41 it is above the WGS84 ellipsoid, which can differ from height above sea level by tens of meters.
- The search looks for signals at least 6 dB over the noise, so tune a weak sonde by hand.
- DFM sondes send no checksum. A position counts only when two in a row agree, so the first takes a second or two.

## Testing

| Test | Result |
| --- | --- |
| A live balloon, received on a radio (UV5RMINI NRF V0.26 Hardware:V1.0) | decoded; matches SondeHub Tracker |
| A live RS41-SGP, serial X4612493, received on the same radio | decoded; matches SondeHub Tracker |
| Two recorded RS41 flights, 180 frames, against `rs41mod` | all read; the same values |
| A recorded DFM-06 flight | all 88 complete frames read |
| Two real frames of the newer RS41 GPS board, 20 bytes spoiled | repaired and read |
| Long RS41 frames, DFM-09, DFM-17 | made-up signals only; read |
| 20 minutes of noise | no false readings |
| Recorded RS41 and DFM-06 in the emulator, on the radio's own build | the same values as on the PC |

So far that is two live flights. DFM-09 and DFM-17 have not been checked against a recording.

## Files

| File | What |
| --- | --- |
| `sondrerx.c` | the app: receiver, keys, search, screen |
| `sonde_rx.c` | sound to bits: filters, sync, timing |
| `sonde_rs41.c` | RS41 frames, error correction, sensors |
| `sonde_dfm.c` | DFM frames, error correction, temperature |
| `sonde_math.c` | math functions, GPS coordinates to latitude and longitude (whole numbers, for size) |
| `sonde.h` | what they share |
| `qr.h` | the QR code, made on a PC: another address needs a new one |
| `manifest.json`, `sondrerx.png` | the app's card on the Apps page |
| `sondrerx-screens.png` | the pictures in this README |

## Credits

The frame layouts and sensor formulas come from the radiosonde community's work, above all
[rs1729/RS](https://github.com/rs1729/RS) and DF9DQ. The code here was written for this app.
