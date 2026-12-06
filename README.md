# All-Seeing Eye

A fiery all-seeing eye with a slit pupil, for an ESP32-C3 Super Mini and a 240×240 round GC9A01 display (same hardware and wiring as `clock`, `statusled` and `arduino-space-display`).

The eye wakes from darkness, blazes, looks about, and dies away again, in a loop of about 24 seconds:

| Part | What you see |
|---|---|
| **Dark** | Nothing at all. |
| **Kindle** | A thin ember line appears, flickers and spreads sideways. |
| **Open** | The lids snap open with a flash and the fire catches. The pupil narrows to a slit. |
| **Blaze** | The eye in full flame: burning iris, slit pupil, flames licking out from the lids. |
| **Look** | It looks to one side, sweeps across to the other, then stares straight ahead again. |
| **Die** | The fire gutters and cools to red, the lids sink, and the last ember fades to nothing. |

| Kindle | Open | Blaze | Look left | Look right | Die |
|---|---|---|---|---|---|
| ![Kindle](screenshots/kindle.png) | ![Open](screenshots/open.png) | ![Blaze](screenshots/blaze.png) | ![Look left](screenshots/look_left.png) | ![Look right](screenshots/look_right.png) | ![Die](screenshots/die.png) |

(Rendered on a PC by `tools/preview.js`, which uses the same maths as the sketch.)

Pressing the BOOT button starts the show again from the dark.

## How it works

- **No pictures are stored.** Every frame is worked out pixel by pixel. Each pixel gets a "heat" from 0 to 255, and a palette turns heat into colour: black, deep red, orange, yellow, nearly white.
- **Flames:** outside the lids, heat falls away with distance and is broken up by a noise pattern that slides outward.
- **Iris:** inside the lids, heat is highest round the pupil, and the same noise is stretched into streaks that run out from it.
- **Dying:** the whole picture is simply turned down, so it cools through orange to red on its way out.
- **Speed:** the ESP32-C3 has no floating-point hardware, so the pixel loop uses only integers and a few lookup tables built at startup.
- **Memory:** each frame is drawn and sent in two half-height bands, which halves the frame buffer.
- **No WiFi.** There is nothing to configure and no `secrets.h`.

## Setup

1. Board: **ESP32C3 Dev Module**, **USB CDC On Boot: Enabled**.
2. Libraries: **LovyanGFX**.
3. Upload. Or run `powershell -File tools\build.ps1`, which compiles and uploads with the right settings.

## Settings (top of `arduino-all-seeing-eye.ino`)

| Setting | Default | |
|---|---|---|
| `DARK_MS`, `KINDLE_MS`, `OPEN_MS`, `BLAZE_MS`, `DIE_MS` | 1.5 s, 3 s, 2.2 s, 5 s, 5 s | How long each part lasts |
| `TURN_MS`, `HOLD_MS`, `SWEEP_MS`, `SETTLE_MS` | 0.6 s, 1.6 s, 0.9 s, 1.5 s | Timing of the look to each side |
| `LOOK_PIXELS` | 30 | How far the pupil travels |
| `LOOK_LEFT_FIRST` | true | |
| `EYE_HALF_W` / `EYE_HALF_H` | 94 / 40 | Size of the eye |
| `PUPIL_SLIT` / `PUPIL_WIDE` | 6 / 15 | Pupil half-width in full flame, and when the fire is low |
| `FLAME_REACH` | 46 | How far the flames lick out from the lids |
| `INVERT_COLORS` | true | Flip this if the picture looks like a photo negative |
| `SWAP_RED_BLUE` | false | Flip this if the fire looks blue |

## Tools

- `tools/build.ps1` compiles and uploads (`-NoUpload` to only compile, `-Port COM5` for another port).
- `tools/preview.js` draws the eye on a PC with Node.js, no board needed. `node tools/preview.js` writes a contact sheet of the whole show to `tools/preview/sheet.png`; `node tools/preview.js frame 10000 out.png` writes the frame 10 seconds in. It is a copy of the sketch's maths, so if you change the settings or the renderer in one, change the other.
- `tools/screenshot.ps1` talks to the board over USB serial. It can save a PNG of what the board is drawing and send test commands: `r` restart the show, `h` hold or release it, `T<ms>` jump to a time in the show, `i` print the state and frame time, `v` flip colour inversion. Example:

  ```
  powershell -File tools\screenshot.ps1 -Steps "T10000,h,wait:300,shot:blaze.png,h"
  ```

## Files

| File | |
|---|---|
| `arduino-all-seeing-eye.ino` | The sketch |
| `tools/` | Build, preview and screenshot scripts |
| `screenshots/` | The pictures above |

## License

GPL-3.0, the same as `clock`, `statusled` and `arduino-space-display`. See [LICENSE](LICENSE).
