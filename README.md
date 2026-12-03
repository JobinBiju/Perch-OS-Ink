# Perch OS Ink

Perch OS for e-paper devices, written for e-paper from the start: screens draw once and stay, lists turn pages, and the
device sleeps between interactions. The first target is the Seeed Studio reTerminal Sticky (ESP32-S3, 3.97" 800 x 480
four-grey panel). The M5Stack PaperMono uses the same panel and is planned next.

The colour-LCD original is [Perch OS](https://github.com/JobinBiju/Perch-OS).

<p>
  <img src="docs/home-portrait.png" alt="Home" width="32%">
  <img src="docs/library-portrait.png" alt="Library" width="32%">
  <img src="docs/page-portrait.png" alt="A page" width="32%">
</p>
<p>
  <img src="docs/reading-portrait.png" alt="Reading menu" width="32%">
  <img src="docs/settings-portrait.png" alt="Settings" width="32%">
  <img src="docs/control-portrait.png" alt="Control centre" width="32%">
</p>
<p>
  <img src="docs/weather-portrait.png" alt="Weather" width="32%">
  <img src="docs/spotify-portrait.png" alt="Spotify" width="32%">
  <img src="docs/portal-portrait.png" alt="Portal" width="32%">
</p>
<p>
  <img src="docs/battery-portrait.png" alt="Battery" width="32%">
  <img src="docs/storage-portrait.png" alt="Storage" width="32%">
  <img src="docs/sleep-portrait.png" alt="Sleep screen" width="32%">
</p>
<p>
  <img src="docs/highlight-portrait.png" alt="Highlighting" width="32%">
  <img src="docs/notes-portrait.png" alt="Notes" width="32%">
  <img src="docs/goto-portrait.png" alt="Go to" width="32%">
</p>

These pictures come from the desktop simulator.

## Status

Perch OS boots on the reTerminal Sticky (`pio run -e sticky`): the panel, touch, buttons, battery gauge, clock, room
sensor and books on the flash have drivers; Wi-Fi, sleep, the microSD card and auto-rotation do not yet. What exists:

- the canvas, fonts and icons, all 1-bit and drawn at the sizes the design boards use
- the hardware interfaces
- events and the gesture recogniser (tap, long press, swipe, short and long button presses)
- navigation and the refresh manager
- a desktop simulator: clickable in a browser, and scriptable for tests
- every screen on the design boards, in both orientations and responding to touch and buttons: Home, Settings,
  Library, the Reading menu, the reader page, Chapters, Weather, Spotify, Wi-Fi, Location, the keyboard, Battery,
  Storage, Portal, About and the control centre
- justified, hyphenated book pages in three text sizes and three line spacings, with saved places
- settings and reading places saved to a file on the internal volume
- bookmarks (tap a page's top right corner) and highlights (hold a word, tap another to stretch the selection,
  Highlight; highlights are shaded light grey); both are listed under Notes in the Reading menu, filtered All,
  Highlights or Bookmarks, with a bin on each. Every highlight is also added to
  `clippings.txt` on the internal volume, in the Kindle's "My Clippings" layout
- dictionary lookup: hold a word, then Define. It reads StarDict dictionaries from a `dict` folder on the card or
  the internal volume, and finds words in their base forms ("turning" under "turn", "books." under "book")
- Go to a percentage (tap the progress line in the Reading menu): steppers of 1 and 10, or tap the chapter track to
  jump to the start of a chapter
- book covers from the portal's sidecar files (`name.cov`: `PC`, width, height, RGB565, 160x240), dithered to ink;
  books without one show their initials. A larger `name.cvl` (`PL`, 16-bit width and height, 8-bit grey, 480x720)
  is used for the sleep screen when it is there
- pictures in books, from a pack beside the book (`name.img`, made by `tools/book_convert.py`; the layout is at the
  top of that file): each already scaled for the page in four greys, placed before the paragraph it belongs to and
  never split across pages. The text holds no trace of them, so it is the same bytes on every Perch. A page with a
  picture is drawn in greys and refreshed in full; the sample book has one
- tilt to turn pages (off by default): a quick dip of the right or left edge and back. It ignores slow leans, a held
  tilt, putting the device down, small movements, walking about and anything during a touch (`src/sys/tilt.h`)
- eight reading typefaces, chosen from the Reading menu (tap the name beside Text size): Literata, Source Serif 4, Lora,
  Newsreader, Alegreya Sans, Atkinson Hyperlegible, Lexend and Roboto, each in three sizes with italic and bold. They
  are 1-bit bitmaps made by `tools/fontgen.py` from `fonts/` (about 300 KB of flash each)
- kerning, from the fonts' own kerning tables, in the interface and in book pages
- a sleep screen: the cover of the book being read, edge to edge in four greys, or the time without one
- cloud sync of reading positions with the LCD Perch, through [Perch Cloud](https://github.com/JobinBiju/Perch-Cloud)
  (its README is the contract): the place is pushed when you leave a book after turning a page, and pulled when one
  opens; the most recently read wins and the footer says "Synced from …" until the next page turn. Every device holds
  the same home key; the portal's Cloud sync dialog will set it. Without the time, nothing is pushed or applied.
  Bookmarks and highlights sync the same way: the book's whole set goes up when it opens and after each change, and
  the merged set comes back; a removal travels as a tombstone
- the cloud shelf: books added in the portal served by Perch Cloud wait on the Worker, and the device downloads them
  (with covers and pictures) when the library is opened, removes the ones deleted there, and reports its battery,
  free space and books for the portal to show. A book deleted on the device is not fetched again (`src/sys/shelf.h`)
- pairing for the portal, the same scheme as Perch on the LCD board: Settings > Portal shows a 6-digit code that
  changes every minute, a browser that sends it gets a token (kept 30 days on request), Unpair all revokes them

The screens are ahead of the services behind them. In the simulator the weather, the Wi-Fi scan, the Spotify track
and the battery figures are fixed sample values; connecting, forgetting a network and the Spotify controls change
only what is shown. Album art is a placeholder on grey. Pairing and cloud sync work in code, but the web server and
the HTTPS transport come with Wi-Fi; in the simulator `-cloud <dir>` stands in for the Worker, and
`-sync <address> <key>` talks to a real one through curl (use a throwaway key for testing). The shelf's download needs the
board's network service too: until Wi-Fi exists it runs only in the simulator.

Still to come, in order: Sticky bring-up (panel driver, touch, buttons), power and auto-rotation from the IMU, then
the services: Wi-Fi, time, weather, Spotify and the web portal for uploading books (the same API as the LCD
Perch, so one portal page lists and fills both). The board's server must report `"type":"epaper"` in `/api/info`,
since the portal page sends the large `name.cvl` cover only to such devices, accept `.cvl` uploads, and delete
`name.cvl` with its book.

The Perch phone app joins a home by scanning a code: Settings > Portal > Connect the Perch app shows a QR code that
says `perch://connect?u=<sync address>&k=<home key>`, both values percent-encoded (`src/gfx/qr.h` draws it). It holds
the home key, so it is on that screen only, and gone when the screen is left.

## The Sticky's own web server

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

## Layout

```
src/
  gfx/      canvas (800 x 480, 2 bits per pixel, rotation built in), generated fonts and icons
  hal/      what the OS needs from a board: Panel, Touch, Keys, Power, Clock, Motion, Storage, Buzzer, Env, Light
  ui/       widgets, paged screens with button focus, events and gestures, navigation, the refresh manager
  sys/      settings and status shared by the screens, the key-value store
  apps/     home, settings, reader (book.h is the format and layout engine), weather, spotify, network, info
  boards/   one folder per board; sim is the desktop simulator
tools/      fontgen.py and svgicon.py (fonts and icons), book_convert.py (EPUB to the book format), simview.py
icons/      the Lucide icons the screens use, as SVG
sim-data/   the simulator's internal volume, with the sample book
fonts/      Plus Jakarta Sans, Literata (OFL), Lucide icons (ISC)
```

Apps and UI code never name a pin or a driver. A board file wires drivers into the `hal` interfaces; a part the board
lacks is a null pointer, and the UI leaves its controls out (Brightness appears only with a frontlight).

## Design rules

The screens follow the e-paper boards of the Perch design file.

- **Ink or paper.** Every glyph, line and control is black or white, so screens update with a fast partial refresh.
  The two greys appear only in covers, album art and bar tracks; on a mono screen they are drawn as dither.
- **Pixels on an 8 px grid.** 24 px margins, 2 px card outlines with 20 px corners, 1 px hairlines, touch targets of
  at least 64 px, and no text under 20 px.
- **Pages, not scrolling.** Lists are pages of 80 px rows, four in landscape and eight in portrait, with dots.
- **No sliders or drags, no animation.** Values step or cycle; a frame is drawn whole, shown, and left.
- **Screens never touch the panel.** A screen redraws its frame; the refresh manager compares it with what the glass
  shows and sends nothing, a small fast update, a large partial update or a full refresh. After a set number of
  partial updates (Settings > Full refresh) the next one is full, to clear ghosting. Turning the device and switching
  dark mode are always full. Dark mode is the same frame inverted.
- **Books live on the internal flash**, with a microSD card as a second, optional library.

## Input

| | Touch | Buttons |
|---|---|---|
| Open | tap | hold Prev or Next for a focus outline, move it with Prev / Next, Select |
| Back | swipe right from the left edge (or from anywhere, where swipes aren't used) | Select (when no outline is showing) |
| Next / previous page of a list | swipe up / down, or tap the dots | Next / Prev |
| Reader: next / previous page | tap the right / left third, or swipe left / right | Next / Prev |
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
