#!/bin/sh
# Settings sub-screens and text entry, checked in the simulator. Usage: sh tests/screens.sh build/sim
# Landscape. Settings tile 700,360; Settings rows at y = 152, 232, 312, 392.
# Wi-Fi: network rows at 600,204 / 600,284 / 600,364; Forget 105,382; Rescan 748,80.
# Location: Automatic 200,152; first place 200,232. Keyboard rows at y = 273, 329, 385, 441; Done at 710,441.
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cfg() { grep "^$1 " "$T/perch.cfg" | cut -d' ' -f2-; }
is() { [ "$1" = "$2" ] || { echo "screens test: $3: expected \"$2\", got \"$1\""; exit 1; }; }

# every row with its own screen opens it, and Select comes back
for y in 152 232; do $SIM tap:700,360 tap:400,$y expect:text key:select expect:text; done
$SIM tap:700,360 key:next key:next tap:400,392 expect:text key:select expect:text
$SIM tap:700,360 key:next key:next key:next tap:400,152 expect:text key:select tap:400,232 expect:text

# Wi-Fi: an open network connects at a tap (the card changes); a secured one asks for its password first
$SIM tap:700,360 tap:400,152 tap:600,284 expect:fast
$SIM tap:700,360 tap:400,152 tap:600,364 expect:text tap:50,273 tap:710,441 expect:text
# Forget disconnects, and the status bar and card follow
$SIM tap:700,360 tap:400,152 tap:105,382 expect:text

# Location: choosing Automatic is remembered
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:200,152 expect:fast
is "$(cfg autoloc)" 1 "Automatic location saved"
# Other city: type "Ab" (Shift is on for the first letter only), Done; it becomes the city and the first place
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:200,312 tap:88,329 tap:486,385 tap:710,441
is "$(cfg city)" "Ab" "typed city saved"
is "$(cfg place0)" "Ab" "typed city heads the places"
is "$(cfg autoloc)" 0 "a typed city turns Automatic off"
# with two places listed, Other city is the first row of the second column. Backspace removes a letter; 123 gives digits
$SIM -root "$T" -keep tap:700,360 tap:400,232 tap:600,152 tap:88,329 tap:88,329 tap:730,385 tap:66,441 tap:50,273 tap:710,441
is "$(cfg city)" "A1" "backspace and the digit layer"

# Home: the Weather tile (700,150) and the weather card (200,280) open Weather; the Spotify tile (530,360) opens Spotify
$SIM tap:700,150 expect:text key:select expect:text tap:200,280 expect:text
# Spotify: play / pause (576,350) and the volume stepper (752,432) are small updates; buttons reach them through focus
$SIM tap:530,360 expect:text tap:576,350 expect:fast tap:752,432 expect:fast
$SIM tap:530,360 keylong:next key:next key:select expect:fast

echo "screens tests passed"
