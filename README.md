# Perch OS E-Paper

Perch OS for e-paper devices, written for e-paper from the start: screens draw once and stay, lists turn pages, and the
device sleeps between interactions. The first target is the Seeed Studio reTerminal Sticky (ESP32-S3, 3.97" 800 x 480
four-grey panel). The M5Stack PaperMono uses the same panel and is planned next.

The colour-LCD original is [Perch OS](https://github.com/JobinBiju/Perch-OS).

| Home | Settings |
|---|---|
| ![Home, landscape](docs/home-landscape.png) | ![Settings, landscape](docs/settings-landscape-1.png) |
| ![Home, portrait](docs/home-portrait.png) | ![Settings, portrait](docs/settings-portrait-1.png) |

These pictures come from the desktop simulator.

## Status

Nothing here has run on a device yet. What exists:

- the canvas, fonts and icons
- the hardware interfaces
- events and the gesture recogniser (tap, long press, swipe, short and long button presses)
- navigation and the refresh manager
- a desktop simulator driven by scripted input
- Home and Settings in both orientations, responding to touch and buttons

Still to come, in order: Sticky bring-up (panel driver, touch, buttons), power and auto-rotation from the IMU, the
reader, then weather, WiFi and Spotify. Settings are not saved yet, and the rows that open their own screen (WiFi,
Location, Battery, Storage, About) do nothing.

## Layout

```
src/
  gfx/      canvas (800 x 480, 2 bits per pixel, rotation built in), fonts, icons
  hal/      what the OS needs from a board: Panel, Touch, Keys, Power, Clock, Motion, Storage, Buzzer, Env, Light
  ui/       layout in points, widgets, events and gestures, navigation, the refresh manager
  sys/      settings and status shared by the screens
  apps/     home, settings
  boards/   one folder per board; sim is the desktop simulator
tools/      fontgen.py
fonts/      Plus Jakarta Sans, Literata (OFL), Lucide icons (ISC)
```

Apps and UI code never name a pin or a driver. A board file wires drivers into the `hal` interfaces; a part the board
lacks is a null pointer, and the UI leaves its controls out (Brightness appears only with a frontlight).

## Design rules

- **Points, not pixels.** Layout is in points at 2 px each: 400 x 240 landscape, 240 x 400 portrait, in multiples of 4.
- **Mono by default.** Screens draw in black and white so they can use fast partial refresh; grey inks become dither
  patterns. A screen that needs the four grey levels says so and always gets a full refresh.
- **Pages, not scrolling.** Lists are paged and turn with the Prev and Next buttons.
- **No animation.** A frame is drawn whole, shown, and left.
- **Screens never touch the panel.** A screen redraws its frame; the refresh manager compares it with what the glass
  shows and sends nothing, a small fast update, a large partial update or a full refresh. After a set number of
  partial updates (Settings > Full refresh) the next one is full, to clear ghosting. Turning the device and switching
  dark mode are always full.
- **Books live on the internal flash**, with a microSD card as a second, optional library.

## Input

| | Touch | Buttons |
|---|---|---|
| Open | tap | |
| Back | tap the header chevron, or swipe right | Select |
| Next / previous page | swipe up / down | Next / Prev |

On the Sticky, Prev and Next are the Up and Down buttons and Select is the AI button.

## Simulator

Needs a C++17 compiler and make.

```bash
make shots
```

renders every screen into `sim-out/`, and

```bash
make test
```

checks the refresh policy and input handling. The simulator starts on Home and runs its arguments as a script, through
the same gesture recogniser and refresh manager as the device:

```bash
build/sim log tap:350,180 key:next tap:380,108 shot:dark.png
```

That opens Settings, turns to page 2, switches dark mode on and saves what the glass shows, printing each refresh.
The commands are listed at the top of `src/boards/sim/main.cpp`.

## Fonts

`src/gfx/fonts_data.h` is generated. After changing sizes, glyphs or icons in `tools/fontgen.py`, regenerate it
(needs Python with Pillow):

```bash
python tools/fontgen.py
```

Each glyph is stored as a 1-bit bitmap for mono screens and a 2-bit bitmap for grey ones.

## Licence

GPL-3.0, see [LICENSE](LICENSE). Font licences are in [fonts/](fonts/).
