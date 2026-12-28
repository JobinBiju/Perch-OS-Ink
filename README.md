<p align="center">
  <img src="docs/icon.svg" alt="Perch" width="96">
</p>

<h1 align="center">Perch OS Ink</h1>

<p align="center">
  An operating system for e-paper, written for it from the start: screens are drawn once and stay,<br>
  lists turn like pages, and the device sleeps between touches.
</p>

<p align="center">
  <a href="#apps">Apps</a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#simulator">Simulator</a> ·
  <a href="#input">Input</a> ·
  <a href="#design-rules">Design rules</a> ·
  <a href="#layout">Layout</a>
</p>

Perch OS Ink runs on the **Seeed Studio reTerminal Sticky**: an ESP32-S3 with a 3.97" 800 × 480 four-grey e-paper
panel, touch, three buttons, a battery, a clock, a room sensor and a microSD slot. The M5Stack PaperMono uses the same
panel and is planned next. The colour-LCD original is [Perch OS](https://github.com/JobinBiju/Perch-OS); both sync
through [Perch Cloud](https://github.com/JobinBiju/Perch-Cloud) and share one web Portal.

| Home | Widgets | Library | Reading |
| :---: | :---: | :---: | :---: |
| ![Home](docs/home-portrait.png) | ![Home's second screen: Claude usage, GitHub activity and the next event over four apps](docs/home-apps-portrait.png) | ![Library](docs/library-portrait.png) | ![The Reading menu](docs/reading-portrait.png) |
| **A page** | **Reading list** | **Following** | **Manga** |
| ![A book page](docs/page-portrait.png) | ![Articles: Reading list](docs/articles-reading-portrait.png) | ![Articles: Following](docs/articles-following-portrait.png) | ![Manga](docs/manga-portrait.png) |
| **Games** | **Photos** | **Settings** | **Control centre** |
| ![Games](docs/games-portrait.png) | ![Photos](docs/photos-portrait.png) | ![Settings](docs/settings-portrait.png) | ![Control centre](docs/control-portrait.png) |

<p align="center">
  <img src="docs/home-landscape.png" alt="Home, sideways" width="49%">
  <img src="docs/page-landscape.png" alt="A page, sideways" width="49%">
</p>

Every screen has an upright and a sideways layout, and the Sticky turns between them by itself. The pictures come from
the desktop simulator, with the sample book and made-up articles and manga.

## Apps

- **Home**: the time, the weather with the room's temperature and humidity, a card to carry on with what you were
  reading, and four apps. A swipe up from the bottom edge comes back here from anywhere. Any other swipe turns the
  whole screen to a second one: how much of your Claude plan is used and when it resets, your GitHub contributions,
  your next calendar event, and the other four apps. The three widgets are set up in the cloud portal; [Perch
  Cloud](https://github.com/JobinBiju/Perch-Cloud) gathers them, so the Sticky never holds an account, a token or a
  calendar address. The last answer is kept and says how old it is.
- **Books**: a library with covers, search, sort and folders, and a reader with justified, hyphenated pages, eight
  typefaces in three sizes, three line spacings, pictures, bookmarks, highlights, a dictionary and Go to. Pages turn
  by tapping, swiping, the buttons or a tilt. Highlights are also written to `clippings.txt` in the Kindle's "My
  Clippings" layout.
- **Articles**, in two tabs. **Reading list** holds the posts you save by their link (shared from your phone or
  pasted in the Portal) and the ones you keep. **Following** holds the Substack publications and RSS or Atom feeds you
  follow, with their logos. Posts are kept on the device as small books, so they read offline with everything the
  reader does, and turn with a swipe up or down as well. Each tab keeps its own order.
- **Manga**: series followed in the Portal. New chapters come by themselves and are prepared as four-grey pages, so a
  page turn is a file read; turned sideways, a page shows as two larger halves. Your own CBZ files can be added in the
  Portal too.
- **Photos**: pictures sent from a browser or the phone app, dithered for the panel.
- **Weather**: now and the coming days, from Open-Meteo, for a saved place.
- **Spotify**: a Spotify Connect remote for whatever is playing.
- **Games**: Word, Minesweeper, Sudoku and Solitaire.
- **Settings and the control centre**: Wi-Fi, location, rotation, dark mode, clock, sleep, refresh, battery, storage,
  the Portal and the phone app. Pull down from the status bar for the quick switches.
- **Sleep screen**: the cover of what you are reading, in four greys, or the time.

### Sync and the Portal

With a home key set (Settings > Portal), the Sticky syncs through [Perch Cloud](https://github.com/JobinBiju/Perch-Cloud):
reading places, bookmarks and highlights with the LCD Perch and the phone app; books added in the Portal, downloaded
with their covers and pictures; the articles and manga you follow; and a report of its battery, free space and books
for the Portal to show. Settings > Portal > Connect the Perch app shows a QR code
(`perch://connect?u=<sync address>&k=<home key>`, both percent-encoded). It holds the home key, so it is shown on that
screen only and gone when the screen is left.

## Getting started

You need [PlatformIO](https://platformio.org). Plug the Sticky in over USB, then build and flash. Always name the port:
with two ESP32 boards connected, PlatformIO may pick the wrong one.

```bash
pio run -e sticky -t upload --upload-port /dev/cu.<sticky>
```

Uploading replaces the factory firmware, so read it out first (`esptool read_flash`) if you may want it back. If the
upload cannot reach the chip, hold the AI button, press reset with a pin, and release. The serial log runs at 115200
baud.

## Simulator

Needs a C++17 compiler, make and Python 3.

```bash
make sim
```

starts the clickable simulator at http://127.0.0.1:8765. Click to tap, hold to long-press, drag to swipe; the three
buttons are above the screen, and Turn left / Turn right hold the device another way up. Under the screen it says
which refresh each action caused, and a full refresh flashes as the glass would. The screen is drawn one panel pixel
to one screen pixel, close to the panel's real size on a high-density display; Enlarge doubles it. Settings and reading places are
kept between runs in `sim-data/flash/perch.cfg`; delete that file for a fresh device. After changing code, press
Rebuild and restart.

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

## Input

| | Touch | Buttons |
|---|---|---|
| Open | tap | hold Prev or Next for a focus outline, move it with Prev / Next, Select |
| Back | swipe right from the left edge (or from anywhere, where swipes aren't used) | Select (when no outline is showing) |
| Next / previous page of a list | swipe up / down, or tap the dots | Next / Prev |
| Reader: next / previous page | tap the right / left third, or swipe left / right (in an article, up / down too) | Next / Prev |
| Reader: the Reading menu | tap the middle, or the chapter name | |
| Reader: back to the Library | swipe right from the left edge | Select |
| Reader: next / previous page by tilting | flick the right edge down and back, or the left edge (Settings > Tilt to turn pages) | |
| Reader: bookmark the page, or remove its mark | tap the top right corner | |
| Reader: look a word up | hold the word, then Define | |
| Reader: highlight | hold a word, tap another word to extend, then Highlight (hold a highlight to Remove it) | Select cancels |
| Reader: go to a percentage | Reading menu, tap the progress line | Prev / Next step by 1 |
| Control centre | swipe down from the status bar; swipe up or tap below it to close | hold Select; Prev / Next move the outline |

On the Sticky, Prev and Next are the Up and Down buttons and Select is the AI button. The focus outline goes away on
any touch, or when moved off the top of the list.

## Design rules

The screens follow the e-paper boards of the Perch design file.

- **Ink or paper.** Every glyph, line and control is black or white, so screens update with a fast partial refresh.
  The two greys appear only in covers, album art and bar tracks; on a mono screen they are drawn as dither.
- **Pixels on a 4 / 8 px grid.** 24 px margins, 2 px card outlines with 20 px corners, 1 px hairlines and large touch
  targets.
- **Pages, not scrolling.** Lists are pages of rows or cards, with dots.
- **No sliders or drags, no animation.** Values step or cycle; a frame is drawn whole, shown, and left.
- **Screens never touch the panel.** A screen redraws its frame; the refresh manager compares it with what the glass
  shows and sends nothing, a small fast update, a large partial update or a full refresh. After a set number of
  partial updates (Settings > Full refresh) the next one is full, to clear ghosting. Turning the device and switching
  dark mode are always full. Dark mode is the same frame inverted.
- **Books live on the internal flash**, with a microSD card as a second library; articles, manga and photos use the
  card when there is one.

## Layout

```
src/
  gfx/      canvas (800 x 480, 2 bits per pixel, rotation built in), generated fonts and icons
  hal/      what the OS needs from a board: Panel, Touch, Keys, Power, Clock, Motion, Storage, Buzzer, Env, Light
  ui/       widgets, paged screens with button focus, events and gestures, navigation, the refresh manager
  sys/      settings and status shared by the screens, the key-value store, sync, the cloud shelf, articles, manga
  apps/     home, settings, reader (book.h is the format and layout engine), articles, manga, gallery, games, weather,
            spotify, network, info
  boards/   one folder per board; sim is the desktop simulator
tools/      fontgen.py and svgicon.py (fonts and icons), book_convert.py (EPUB to the book format), simview.py
icons/      the Lucide icons the screens use, as SVG
sim-data/   the simulator's internal volume, with the sample book
fonts/      Plus Jakarta Sans, Literata (OFL), Lucide icons (ISC)
```

Apps and UI code never name a pin or a driver. A board file wires drivers into the `hal` interfaces; a part the board
lacks is a null pointer, and the UI leaves its controls out (Brightness appears only with a frontlight).

## The Sticky's own web server

<details>
<summary>Routes, and how a request is signed with the home key</summary>

The Sticky answers on port 80 whenever it is awake and on Wi-Fi, as `perch-ink.local`, and advertises a `_perch._tcp`
service (TXT `type=epaper`) for an app to find. It is plain HTTP on the local network. A sleeping Sticky answers
nothing: it has to be woken first.

Two routes answer anybody and say nothing private:

| Route | Answer |
|---|---|
| `GET /info` | JSON: `name`, `type` (`"epaper"`), `firmware`, `host`, `auth` (`"perch-hmac-1"`), `key` (whether a home key is set), `fingerprint`, `open` (whether unsigned requests are being taken now) |
| `GET /auth/nonce` | a nonce as text, 32 hex digits; `429` while signed requests are locked |

`fingerprint` is the first 8 hex digits of `HMAC-SHA256(home key, "perch-fingerprint")`: the same on every device
that holds the same key, so an app can tell that a board belongs to its home before it signs anything.

Every other route is taken in one of two ways:

- **Unsigned**, only while the Portal screen or Photos is open on the device (otherwise `409 closed: ...`). This is
  what the pages at `/` (sync set-up, which also needs the 6-digit code) and `/photos` use from a browser.
- **Signed with the home key**, at any time the board is awake. No code, and no screen has to be open.

| Route | Does | `name` | body hash |
|---|---|---|---|
| `GET /photos/list` | JSON array of the photo file names | empty | empty |
| `GET /photos/thumb?name=<file>` | that photo's thumbnail, an 8-bit grey BMP up to 136 px on its short side; `404` until the board has prepared it | the file name | empty |
| `POST /photo` | takes one JPEG as `multipart/form-data`, field `photo`, up to 1 MB; a baseline JPEG no larger than 800 px on its long side is what the board shows best | the part's file name | SHA-256 of the file's bytes |
| `POST /photos/remove` | form field `name=<file>`: deletes that photo | the file name | empty |

### Signing a request (`perch-hmac-1`)

1. `GET /auth/nonce`. A nonce is good for one request and for 30 seconds; the board keeps the last four.
2. Build the string to sign, five lines joined by `\n` (no trailing newline):

   ```
   <nonce>
   <METHOD>            GET or POST
   <path>              as sent, without the query string, e.g. /photos/thumb
   <name>              the file name the request is about, or empty
   <body hash>         lower-case hex SHA-256 of the uploaded file, or empty
   ```

3. Send the header `X-Perch-Auth: <nonce>.<hex HMAC-SHA256(home key, string to sign)>`. The key itself is never sent.

The query string is not signed as text, because the board's server does not expose it as it was sent; the one
parameter there is, `name`, is signed as its own line. An upload's file name must already be made of letters, digits,
`.`, `-` and `_`, end in `.jpg` or `.jpeg`, and be at most 44 characters: a signed name is never altered, so one that
would need altering is refused with `400`. An upload is held in memory, and its signature and hash are checked before
any file is written, so a refused upload leaves nothing behind.

| Answer | Meaning |
|---|---|
| `401 nonce: ...` | the nonce is unknown, used or older than 30 s: fetch another and sign again. Nothing is held against the caller |
| `401 signature: ...` | the signature does not match (wrong key, or a different method, path, name or body) |
| `401 no-key: ...` | no home key is set on the board (`"key": false` in `/info`) |
| `429 locked: ...` | five wrong signatures in a row: signed requests and nonces are refused for a minute. Unsigned requests from the browser pages are not affected |
| `409 closed: ...` | an unsigned request while neither Photos nor the Portal screen is open |

Every attempt uses up its nonce, right or wrong, so each signed request costs one extra round trip. A request that is
let in keeps the board awake for five minutes; one that is refused does not, and neither do `/info` and `/auth/nonce`.
The code is `src/sys/reqauth.h` (the rules, with a plain SHA-256 and HMAC the simulator uses) and
`src/boards/sticky/net.h` (the routes; the board signs with mbedtls). `tests/screens.sh` checks the rules against
Python's `hmac`, and the serial line `auth-test` checks the board's own hashing against published values.

</details>

## Sticky bring-up

`platformio.ini` builds for the real board: `sticky` is Perch OS (`src/boards/sticky/main.cpp`), `sticky-probe` a
test tool. `src/boards/sticky/pins.h` holds the pins. The probe
keeps the board on, reports the chip, flash and PSRAM, scans both I2C buses, reads the sensors, and guesses which of
the two panel controllers this unit has (SSD1677 or SSD2677) from how BUSY rests. Each part is then tested by a
one-letter command over serial (listed at the top of `src/boards/sticky/probe.cpp`); nothing is drawn until asked.

```bash
pio run -e sticky-probe -t upload --upload-port /dev/cu.<sticky> && pio device monitor --port /dev/cu.<sticky>
```

Always name the port: with two ESP32 boards connected, PlatformIO may pick the wrong one. Uploading replaces the
factory firmware, so read it out first (`esptool read_flash`) if you may want it back. If the upload cannot reach the chip, hold the AI button, press reset with a pin, and release.

## Books

A book is a UTF-8 text file in the `books` folder of a volume: a title and author line, chapters, one paragraph per
line, with markers for italic and bold and soft hyphens where words may break. `src/apps/book.h` describes it. To
convert an EPUB (English text is hyphenated) into the simulator's library:

```bash
python tools/book_convert.py "My Book.epub"
```

Each paragraph's line breaks are chosen together to keep word spacing even, then lines are justified. The place in
each book is saved when you leave it, open the menu, change chapter, and every ten pages.

## Dictionary

Any StarDict dictionary works (`name.ifo`, `name.idx` and `name.dict`; unpack a `name.dict.dz` with
`mv name.dict.dz name.dict.gz && gunzip name.dict.gz`). To make an English one from WordNet (Princeton University,
free to use and share; 151,000 words and forms, 26 MB):

```bash
curl -LO https://wordnetcode.princeton.edu/3.0/WordNet-3.0.tar.gz
python tools/wordnet_dict.py WordNet-3.0.tar.gz sim-data/flash/dict
```

On the device, copy the `dict` folder to the microSD card (or the internal volume, if it has room).

## Fonts

`src/gfx/fonts_data.h` is generated: Plus Jakarta Sans and Literata at each pixel size and weight the design uses,
and the icons in `icons/` drawn at each size with the design's stroke width. After changing `tools/fontgen.py` or
an icon, regenerate it (needs Python with Pillow):

```bash
python tools/fontgen.py
```

Everything is rasterised to 1 bit, without antialiasing.

## Licence

GPL-3.0, see [LICENSE](LICENSE). Font licences are in [fonts/](fonts/).
