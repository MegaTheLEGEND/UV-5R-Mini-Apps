# Near Rptrs

Find and scan nearby FM repeaters without programming channels. Your Android phone uses its GPS and a cached repeater list. Once connected, you can put the phone away.

<img src="nearby.png" width="192" alt="Near Rptrs List mode with four sample repeaters, bands, score badges and distances in miles">

The screenshot is rendered from the app’s List screen with sample repeater data.

## Pair once

1. On a Bluetooth build of Open UV-5R Mini 1.0.25 or later, install **Nearby repeaters** from [Mini Apps → Listen](https://megathelegend.github.io/Open-UV5R-Mini/remote.html#apps). Open **Apps → NEAR RPTRS** on the radio.
2. Install [RS-NearRepeater for Android](https://mini5r.repeater-scores.app/#phone). Tap **Choose radio**, allow the requested permissions and select your Mini.
3. Enter the radio’s pairing code on the phone. Reopen **NEAR RPTRS** if needed.

## On the radio

- **List** shows distance, band and score. Press **MENU** for details, then **MENU** again to tune. **EXIT** returns to the list.
- **Scan** checks the nearest 40 matches by default. **MENU** stops or resumes. **0** skips temporarily and **1** clears skips.
- **Settings** lets you change the count, minimum score, name length and distance units or refresh the list. Choose distance or score sorting on the phone.

Both PTT buttons use the current repeater when tuned or scanning. PTT is disabled while browsing. Saved channels stay unchanged.

**Offline** uses the last known distances. The full list stays available while cached. With app storage, up to five entries survive a restart.

## Credits

Based on [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini) and [UV-5R Mini Apps](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps) by MegaTheLEGEND and contributors. See the [scanner and skip code licence](LICENSE-Open-UV5R-Mini.md) and [apps licence](../LICENSE.md).

Repeater data courtesy of [RepeaterBook](https://www.repeaterbook.com/). Scores and names by [Repeater Scores](https://repeater-scores.app/).

<details>
<summary>Developer notes</summary>

Uses the existing Bluetooth, background and storage APIs. The app borrows 4,836 bytes of scratch space and uses 20 bytes of shared static memory. It stores a 224-byte backup only when the list changes.

From the `nearby` directory on Linux with GCC, run `python3 tests/run.py /path/to/Open-UV5R-Mini` for the sanitizer tests.

</details>
