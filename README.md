# All-Seeing Eye

A fiery all-seeing eye with a slit pupil, for an ESP32-C3 Super Mini and a 240×240 round GC9A01 display (same hardware and wiring as `clock`, `statusled` and `arduino-space-display`).

The eye wakes from darkness, bursts into full flame, looks left and right, then dies away to nothing. The show loops about every 24 seconds. Pressing the BOOT button starts it again.

| Kindle | Open | Blaze | Look left | Look right | Die |
|---|---|---|---|---|---|
| ![Kindle](screenshots/kindle.png) | ![Open](screenshots/open.png) | ![Blaze](screenshots/blaze.png) | ![Look left](screenshots/look_left.png) | ![Look right](screenshots/look_right.png) | ![Die](screenshots/die.png) |

(Rendered on a PC by `tools/preview.js`, which uses the same maths as the sketch.)

## Setup

1. Board: **ESP32C3 Dev Module**, **USB CDC On Boot: Enabled**.
2. Libraries: **LovyanGFX**.
3. Upload.

There is no WiFi and no `secrets.h`: plug it in and it runs.

## Settings

Timings, eye size, pupil width and flame length are at the top of `arduino-all-seeing-eye.ino`. If the picture looks like a photo negative, flip `INVERT_COLORS`. If the fire looks blue, flip `SWAP_RED_BLUE`.

## Tools

- `tools/build.ps1` compiles and uploads.
- `tools/preview.js` draws the show on a PC with Node.js, no board needed.
- `tools/screenshot.ps1` saves a PNG of what the board is drawing, over USB serial.

## License

GPL-3.0. See [LICENSE](LICENSE).
