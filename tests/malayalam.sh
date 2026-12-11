#!/bin/sh
# Malayalam books, checked in the simulator against the stand-in Worker (-cloud: <dir>/fonts holds the font packs
# that `make mlfonts` builds, and a file "fonts-down" holding a code answers every pack request with it).
# The book report's face is 100 + 2 x the Malayalam typeface + 1 when its pack is loaded; a Latin book's is 0..7.
# Usage: sh tests/malayalam.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "malayalam test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
field() { echo "$1" | tr ' ' '\n' | sed -n "s/^$2=//p" | tail -1; }
for f in manjari anek arima notoserif; do [ -s build/fonts/$f.pfp ] || { echo "malayalam test: build/fonts/$f.pfp is missing: make mlfonts"; exit 1; }; done
# a sample book of our own words, a chapter of six paragraphs
P='കേരളത്തിലെ ജനങ്ങൾ മലയാളം സംസാരിക്കുന്നു. ക്ഷേത്രത്തിൽ നിന്ന് കൊണ്ടുവന്ന പൂക്കൾ അമ്മ മേശപ്പുറത്ത് വെച്ചു. രാവിലെ മുതൽ മഴ പെയ്യുന്നുണ്ടായിരുന്നു.'
mkdir -p "$T/root/books" "$T/cloud/fonts"; cp build/fonts/*.pfp "$T/cloud/fonts/"
{ printf '\002മഴക്കാലത്തെ ഓർമ്മകൾ\nPerch\n\0011 ഒന്നാം അദ്ധ്യായം\n'; for i in 1 2 3 4 5 6; do printf '%s\n' "$P"; done; } > "$T/root/books/ml.txt"
M="$SIM -root $T/root -keep -cloud $T/cloud"; OPEN="open:books tap:200,200"
# the first Malayalam book on a device fetches Noto Serif Malayalam, once, and is set in it
B=$($M $OPEN book); is "$(field "$B" face)" 107 "a Malayalam book is set in Noto Serif Malayalam once it is fetched"
is "$(cat "$T/cloud/fonts/fetched.log")" "/v1/fonts/notoserif.pfp" "only the pack wanted is fetched"
cmp -s "$T/root/fonts/notoserif.pfp" build/fonts/notoserif.pfp || { echo "malayalam test: the pack is kept whole"; exit 1; }
[ "$(field "$B" page | cut -d/ -f2)" -ge 2 ] || { echo "malayalam test: the chapter is laid out over pages"; exit 1; }
$M $OPEN book >/dev/null; is "$(wc -l < "$T/cloud/fonts/fetched.log" | tr -d ' ')" 1 "a pack on the device is not fetched again"
# the Font list: a tap on Anek Malayalam (the second row) fetches it and chooses it, and the choice is remembered
is "$(field "$($M $OPEN tap:400,240 tap:680,140 tap:400,232 book)" face)" 103 "the list fetches a typeface and chooses it"
is "$(field "$($M $OPEN book)" face)" 103 "the Malayalam typeface is remembered"
mkdir -p "$T/r4/books"; cp sim-data/flash/books/welcome.txt "$T/r4/books/"; cp -R "$T/root/fonts" "$T/root/perch.cfg"* "$T/r4/" 2>/dev/null || true
is "$(field "$($SIM -root $T/r4 -keep -cloud $T/cloud $OPEN book)" face)" 0 "a Latin book keeps its own typeface"
# a pack the service cannot give: the book waits, says why, and a tap asks again
mkdir -p "$T/r2/books"; cp "$T/root/books/ml.txt" "$T/r2/books/"; M2="$SIM -root $T/r2 -keep -cloud $T/cloud"
echo 503 > "$T/cloud/fonts-down"; is "$(field "$($M2 $OPEN book)" face)" 106 "no pack: the book is not set"
[ ! -e "$T/r2/fonts/notoserif.pfp" ] && [ ! -e "$T/r2/fonts/notoserif.pfp.part" ] || { echo "malayalam test: a failed fetch leaves nothing behind"; exit 1; }
rm "$T/cloud/fonts-down"; is "$(field "$($M2 $OPEN tap:400,240 book)" face)" 107 "a tap on the page asks again"
# a file that is not a pack is thrown away, not kept as one
mkdir -p "$T/r3/books" "$T/c3/fonts"; cp "$T/root/books/ml.txt" "$T/r3/books/"; head -c 4096 /dev/urandom > "$T/c3/fonts/notoserif.pfp"
printf 'PFP1\001\000\000\000\377\377\377\377\377\377\377\377' > "$T/c3/fonts/anek.pfp"
is "$(field "$($SIM -root $T/r3 -keep -cloud $T/c3 $OPEN book)" face)" 106 "a broken pack is not used"
[ ! -e "$T/r3/fonts/notoserif.pfp" ] || { echo "malayalam test: a broken pack is not kept"; exit 1; }
echo "malayalam: ok"
