#!/bin/sh
# Settings sub-screens and text entry, checked in the simulator. Usage: sh tests/screens.sh build/sim
# Landscape. Settings tile 700,360; Settings rows at y = 152, 232, 312, 392.
# Wi-Fi: network rows at 600,204 / 600,284 / 600,364; Forget 105,382; Rescan 748,80.
# Location: Automatic 200,152; first place 200,232. Keyboard rows at y = 273, 329, 385, 441; Done at 710,441.
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# only the sample book, whatever else is in sim-data; a later -root in a command takes over
mkdir -p "$T/base/books"; cp sim-data/flash/books/welcome.* "$T/base/books/"; SIM="$SIM -root $T/base"
cfg() { grep "^$1 " "$T/perch.cfg" | cut -d' ' -f2-; }
is() { [ "$1" = "$2" ] || { echo "screens test: $3: expected \"$2\", got \"$1\""; exit 1; }; }

# every row with its own screen opens it, and Select comes back
for y in 152 232; do $SIM tap:700,360 tap:400,$y expect:text key:select expect:text; done
for y in 312 392; do $SIM tap:700,360 key:next key:next tap:400,$y expect:text key:select expect:text; done   # Battery, Storage
for y in 152 232; do $SIM tap:700,360 key:next key:next key:next tap:400,$y expect:text key:select expect:text; done   # Portal, About
# Tilt to turn pages (page 3, second row) is a switch, saved
rm -f "$T/perch.cfg"; $SIM -root "$T" -keep tap:700,360 key:next key:next tap:400,232 expect:fast
is "$(cfg tilt)" 1 "tilt to turn pages switched on"

# the Portal shows a pairing code, and a minute later a new one: a small partial refresh
$SIM tap:700,360 key:next key:next key:next tap:400,152 tick expect:fast

# Wi-Fi: an open network connects at a tap (the card changes); a secured one asks for its password first
$SIM tap:700,360 tap:400,152 tap:600,284 expect:fast
$SIM tap:700,360 tap:400,152 tap:600,364 expect:text tap:50,273 tap:710,441 expect:text
# Forget disconnects, and the status bar and card follow
$SIM tap:700,360 tap:400,152 tap:105,382 expect:text

# Location: choosing Automatic is remembered
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:200,152 expect:fast
is "$(cfg autoloc)" 1 "Automatic location saved"
# Other city (the last row, after Automatic and the four known places): type "Ab" (Shift is on for the first letter
# only), Done; the cities of that name are listed and nothing is chosen yet
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:600,312 tap:88,329 tap:486,385 tap:710,441 expect:text
is "$(cfg autoloc)" 1 "a search alone changes nothing"
# the second of them (the left column's second row) becomes the city and the first place, with where it is
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:600,312 tap:88,329 tap:486,385 tap:710,441 tap:200,232 expect:text
is "$(cfg city)" "Ab" "chosen city saved"
is "$(cfg pll0)" "33.5597 133.5311" "with the coordinates of the one chosen"
is "$(cfg place0)" "Ab" "typed city heads the places"
is "$(cfg autoloc)" 0 "a chosen city turns Automatic off"
# Other city is still the last row. Backspace removes a letter; 123 gives digits
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:600,312 tap:88,329 tap:88,329 tap:730,385 tap:66,441 tap:50,273 tap:710,441 tap:200,152
is "$(cfg city)" "A1" "backspace and the digit layer"
is "$(cfg pll0)" "9.9399 76.2602" "the first city found"
# a name no city has: the list says so, and the place stays
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:600,312 tap:160,385 tap:160,385 tap:710,441 expect:text tap:200,152
is "$(cfg city)" "A1" "nothing found changes nothing"

# Home: the Weather tile (700,150) and the weather card (200,280) open Weather; the Spotify tile (530,360) opens Spotify
$SIM tap:700,150 expect:text key:select expect:text tap:200,280 expect:text
# Spotify: play / pause (604,318) and the volume stepper (752,408) are small updates; buttons reach them through focus
$SIM tap:530,360 expect:text tap:604,318 expect:fast tap:752,408 expect:fast
# no header: the top-left corner does nothing, a swipe right goes back
$SIM tap:530,360 tap:60,80 expect:none swipe:back expect:text
$SIM tap:530,360 keylong:next key:next key:select expect:fast

# Control centre (landscape): toggles at y = 108, x = 81 Wi-Fi, 208 Bluetooth, 335 Airplane, 462 Dark, 589 Rotate,
# 716 Sounds; pills at y = 200, x = 145 Refresh, 400 Sleep, 655 Settings.
# a swipe down from the status bar opens it over any screen; a swipe up, or a tap below it, closes it
$SIM pull expect:text swipe:up expect:text
$SIM open:settings pull expect:text tap:400,400 expect:text
# the tap that closes it does not reach the tile underneath: still on Home, where Select does nothing
$SIM pull tap:700,400 key:select expect:none
# a toggle is a small update, Dark is a full refresh; the Portal pill opens the Portal, and Select comes back
$SIM pull tap:716,108 expect:fast
$SIM pull tap:462,108 expect:full
$SIM pull tap:145,200 expect:text key:select expect:text
# the Settings pill opens Settings
$SIM pull tap:655,200 expect:text key:select expect:text
# toggles are saved; airplane mode switches both radios off, and switching Wi-Fi back on ends it
rm -f "$T/perch.cfg"
$SIM -root "$T" -keep pull tap:716,108 tap:335,108
is "$(cfg buzzer)$(cfg airplane)$(cfg wifion)$(cfg bt)" "0100" "sounds off, airplane on, radios off"
$SIM -root "$T" -keep pull tap:81,108
is "$(cfg airplane)$(cfg wifion)$(cfg bt)" "010" "Wi-Fi back on ends airplane mode"
# buttons alone: hold Select to open, Next moves the outline to Wi-Fi, Select switches it off, Select with no outline closes
$SIM -root "$T" -keep keylong:select key:next key:select
is "$(cfg wifion)" 0 "focus and Select switch Wi-Fi off"
$SIM keylong:select expect:text key:select expect:text key:select expect:none

# the sleep screen is drawn in greys and refreshed in full; any key wakes to the screen underneath, in full
$SIM sleep expect:grey key:next expect:full
$SIM open:books tap:200,200 key:select sleep expect:grey tap:400,240 expect:full

# Photos. Home's second page of tiles is a swipe sideways (only the tiles change: a partial refresh); its first tile
# is Photos, landscape 530,150. Thumbnails at 96,196 then every 152 px. A picture nobody has looked at is prepared
# first; then the grid is ink and paper (fast or text refreshes) and a picture alone on the screen is in greys.
P="$T/photos"; mkdir -p "$P/photos"; cp sim-data/flash/photos/sample-0[1-3]*.jpg sim-data/flash/photos/sample-1[12]*.jpg "$P/photos/"
PS="${SIM%% -root*} -root $P"
$PS swipe:left expect:text tap:530,150 expect:text work tap:96,196 expect:grey tap:400,240 expect:grey tap:400,240 expect:grey key:next expect:grey key:select expect:full
[ "$(ls "$P/photos/.cache" | grep -c '\.p[vt]$')" = 9 ] || { echo "screens test: five photos prepared: expected 9 files (a view each, a thumbnail for the four that decode)"; exit 1; }
# a picture that has been looked at keeps its finished screen for that way up, 800 x 480 at two bits a pixel
is "$(wc -c < "$P/photos/.cache/sample-01-hills.jpg.vl" | tr -d ' ')" 96000 "a viewed photo keeps its drawn screen"
# the sideways one (stored 1200 x 1600) is turned: its view is wider than tall; the progressive one is remembered as not showable
is "$(od -An -tu1 -j2 -N4 "$P/photos/.cache/sample-11-turned.jpg.pv" | awk 'NF {print ($1+$2*256 > $3+$4*256)}')" 1 "a photo stored sideways is turned upright"
is "$(wc -c < "$P/photos/.cache/sample-12-progressive.jpg.pv" | tr -d ' ')" 6 "a progressive JPEG is marked as one that cannot be shown"

# Signed requests (sys/reqauth.h), with a key made up here. The hashing gives the published values; a signature is
# what Python's own HMAC makes of the same five lines; a nonce works once, for one request, for half a minute; five
# wrong signatures lock it for a minute. Results: 0 accepted, 1 no key, 2 locked, 3 nonce gone, 4 wrong.
K=test-key-made-up-for-the-simulator-0123
A=$(${SIM%% -root*} auth:$K)
is "$(echo "$A" | sed -n 1p)" "selftest=1" "SHA-256 and HMAC give the published values"
is "$(echo "$A" | sed -n 2p)" "mac=$(python3 -c "import hmac,hashlib,sys; print(hmac.new(sys.argv[1].encode(), b'n1\nPOST\n/photo\na.jpg\n00ff', hashlib.sha256).hexdigest())" $K)" "the signature is HMAC-SHA256 of the five lines"
is "$(echo "$A" | sed -n 3p)" "print=$(python3 -c "import hmac,hashlib,sys; print(hmac.new(sys.argv[1].encode(), b'perch-fingerprint', hashlib.sha256).hexdigest()[:8])" $K)" "the home's fingerprint"
is "$(echo "$A" | sed -n 5p)" "good=0 again=3 othername=4 nokey=1 old=3 locked=2 later=0" "nonces, wrong signatures and the lock"

# The code the Perch app scans (Settings > Portal > Connect the Perch app) says the sync address and the home key as
# a link, each percent-encoded; the screen comes up by a full refresh. Without sync set up there is no code.
BARE=${SIM%% -root*}
is "$($BARE -root "$T/inv" -sync https://perch-sync.example.workers.dev/ 'Made+up/key=for the sim&test%0123456789' invite)" "invite=perch://connect?u=https%3A%2F%2Fperch-sync.example.workers.dev&k=Made%2Bup%2Fkey%3Dfor%20the%20sim%26test%250123456789" "the app's invite link"
is "$($BARE -root "$T/inv2" invite)" "invite=" "no invite without sync"
$BARE -root "$T/inv" -sync https://perch-sync.example.workers.dev 'Made+up/key=for the sim&test%0123456789' tap:700,360 key:next key:next key:next tap:400,232 tap:200,280 expect:full key:select expect:text

# A name given in the phone app comes back in the answer to this device's report: it is kept, and reported at once.
# One with a control character in it, or longer than 32 bytes, is not taken.
RN="$BARE -root $T/rn -keep -cloud $T/rcloud"; mkdir -p "$T/rcloud" "$T/rn/books"; cp sim-data/flash/books/welcome.* "$T/rn/books/"
name() { grep "^name " "$T/rn/perch.cfg" | cut -d' ' -f2-; }
$RN shelf >/dev/null; is "$(name)" "" "no name of its own until one is given"
printf '{"ok":true,"rename":"Kitchen Sticky"}' > "$T/rcloud/dev-answer.json"; rm -f "$T/rn/perch.cfg.x"; sed -i.x '/^shrep/d' "$T/rn/perch.cfg"
$RN shelf >/dev/null; is "$(name)" "Kitchen Sticky" "the new name is kept"
grep -q '"name":"Kitchen Sticky"' "$T/rcloud/dev.json" || { echo "screens test: the new name is reported at once"; exit 1; }
grep -q '"fw":"[0-9][0-9.]*"' "$T/rcloud/dev.json" || { echo "screens test: the report says the firmware version"; exit 1; }
printf '{"rename":"Bad\\u0007name"}' > "$T/rcloud/dev-answer.json"; sed -i.x '/^shrep/d' "$T/rn/perch.cfg"; $RN shelf >/dev/null; is "$(name)" "Kitchen Sticky" "a name with a control character is not taken"
printf '{"rename":"A name that goes on for far longer than thirty-two bytes"}' > "$T/rcloud/dev-answer.json"; sed -i.x '/^shrep/d' "$T/rn/perch.cfg"; $RN shelf >/dev/null; is "$(name)" "Kitchen Sticky" "a name that is too long is not taken"

echo "screens tests passed"
