#!/bin/sh
# Malayalam books, checked in the simulator against the stand-in Worker (-cloud: <dir>/fonts holds the font packs
# that `make mlfonts` builds, and a file "fonts-down" holding a code answers every pack request with it).
# The book report's face is 100 + 2 x the Malayalam typeface + 1 when its pack is loaded; a Latin book's is 0..5.
# Usage: sh tests/malayalam.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "malayalam test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
field() { echo "$1" | tr ' ' '\n' | sed -n "s/^$2=//p" | tail -1; }
V=$(python3 tools/mlfont.py --names | tr ' ' '\n' | sed -n 's/^notoserif\.v\([0-9]*\)\.pfp$/\1/p'); is "$V" "$(sed -n 's/.*"notoserif", "[^"]*", "[^"]*", \([0-9]*\)}.*/\1/p' src/sys/fontpack.h)" "the device and tools/mlfont.py agree on Noto Serif Malayalam's pack version"
for f in $(python3 tools/mlfont.py --names); do [ -s build/fonts/$f ] || { echo "malayalam test: build/fonts/$f is missing: make mlfonts"; exit 1; }; done
# a sample book of our own words, a chapter of six paragraphs
P='കേരളത്തിലെ ജനങ്ങൾ മലയാളം സംസാരിക്കുന്നു. ക്ഷേത്രത്തിൽ നിന്ന് കൊണ്ടുവന്ന പൂക്കൾ അമ്മ മേശപ്പുറത്ത് വെച്ചു. രാവിലെ മുതൽ മഴ പെയ്യുന്നുണ്ടായിരുന്നു.'
mkdir -p "$T/root/books" "$T/root/fonts" "$T/cloud/fonts"; for f in $(python3 tools/mlfont.py --names) $(python3 tools/fontgen.py --names); do cp build/fonts/$f "$T/cloud/fonts/"; done
VA=$(python3 tools/mlfont.py --names | tr ' ' '\n' | sed -n 's/^anek\.v\([0-9]*\)\.pfp$/\1/p')
{ printf '\002മഴക്കാലത്തെ ഓർമ്മകൾ\nPerch\n\0011 ഒന്നാം അദ്ധ്യായം\n'; for i in 1 2 3 4 5 6; do printf '%s\n' "$P"; done; } > "$T/root/books/ml.txt"
M="$SIM -root $T/root -keep -cloud $T/cloud"; OPEN="open:books tap:200,200"
# Noto Serif Malayalam is built in: the first Malayalam book is set in it with nothing fetched
B=$($M $OPEN book); is "$(field "$B" face)" 107 "a Malayalam book is set in the built-in Noto Serif Malayalam"
[ ! -e "$T/cloud/fonts/fetched.log" ] || { echo "malayalam test: nothing is fetched for the built-in typeface"; exit 1; }
[ "$(field "$B" page | cut -d/ -f2)" -ge 2 ] || { echo "malayalam test: the chapter is laid out over pages"; exit 1; }
# another typeface is fetched once, the first time it is wanted, and kept whole; packs of another version, and a file
# of the built-in one, are dropped
mkdir -p "$T/r1/books" "$T/r1/fonts"; cp "$T/root/books/ml.txt" "$T/r1/books/"; echo "mlface 1" > "$T/r1/perch.cfg"
echo old > "$T/r1/fonts/anek.v0.pfp"; cp build/fonts/notoserif.v$V.pfp "$T/r1/fonts/"; M1="$SIM -root $T/r1 -keep -cloud $T/cloud"
is "$(field "$($M1 $OPEN book)" face)" 103 "Anek Malayalam is set once it is fetched"
is "$(cat "$T/cloud/fonts/fetched.log")" "/v1/fonts/anek.v$VA.pfp" "only the pack wanted is fetched"
cmp -s "$T/r1/fonts/anek.v$VA.pfp" build/fonts/anek.v$VA.pfp || { echo "malayalam test: the pack is kept whole"; exit 1; }
[ ! -e "$T/r1/fonts/anek.v0.pfp" ] || { echo "malayalam test: a pack of another version is dropped"; exit 1; }
[ ! -e "$T/r1/fonts/notoserif.v$V.pfp" ] || { echo "malayalam test: a file of the built-in pack is dropped"; exit 1; }
$M1 $OPEN book >/dev/null; is "$(wc -l < "$T/cloud/fonts/fetched.log" | tr -d ' ')" 1 "a pack on the device is not fetched again"
rm "$T/cloud/fonts/fetched.log"
# the Latin typeface is set to Lexend first, in the Latin sample book, so the Malayalam choice is seen to be its own
cp sim-data/flash/books/welcome.txt "$T/root/books/"; is "$(field "$($M open:books tap:600,200 tap:400,240 tap:680,140 tap:600,232 key:next book)" face)" 5 "Lexend for the Latin book"
rm "$T/root/books/welcome.txt"
# the Font list: a tap on Anek Malayalam (the second row) fetches it and chooses it, and the choice is remembered
is "$(field "$($M $OPEN tap:400,240 tap:680,140 tap:400,232 book)" face)" 103 "the list fetches a typeface and chooses it"
is "$(field "$($M $OPEN book)" face)" 103 "the Malayalam typeface is remembered"
cp sim-data/flash/books/welcome.txt "$T/root/books/"; is "$(field "$($M open:books tap:600,200 book)" face)" 5 "the Latin book keeps Lexend"
rm "$T/root/books/welcome.txt"
# a pack the service cannot give: the book waits, says why, and a tap asks again
mkdir -p "$T/r2/books"; cp "$T/root/books/ml.txt" "$T/r2/books/"; echo "mlface 1" > "$T/r2/perch.cfg"; M2="$SIM -root $T/r2 -keep -cloud $T/cloud"
echo 503 > "$T/cloud/fonts-down"; is "$(field "$($M2 $OPEN book)" face)" 102 "no pack: the book is not set"
[ ! -e "$T/r2/fonts/anek.v$VA.pfp" ] && [ ! -e "$T/r2/fonts/anek.v$VA.pfp.part" ] || { echo "malayalam test: a failed fetch leaves nothing behind"; exit 1; }
rm "$T/cloud/fonts-down"; is "$(field "$($M2 $OPEN tap:400,240 book)" face)" 103 "a tap on the page asks again"
# a file that is not a pack is thrown away, not kept as one
mkdir -p "$T/r3/books" "$T/c3/fonts"; cp "$T/root/books/ml.txt" "$T/r3/books/"; echo "mlface 1" > "$T/r3/perch.cfg"; head -c 4096 /dev/urandom > "$T/c3/fonts/anek.v$VA.pfp"
is "$(field "$($SIM -root $T/r3 -keep -cloud $T/c3 $OPEN book)" face)" 102 "a broken pack is not used"
[ ! -e "$T/r3/fonts/anek.v$VA.pfp" ] || { echo "malayalam test: a broken pack is not kept"; exit 1; }
printf 'PFP1\001\000\000\000\377\377\377\377\377\377\377\377' > "$T/c3/fonts/anek.v$VA.pfp"   # a header that points outside the file
is "$(field "$($SIM -root $T/r3 -keep -cloud $T/c3 $OPEN tap:400,240 book)" face)" 102 "nor one whose offsets point outside it"
printf 'PFP1\001\000\001\000\377\377\377\377\377\377\377\377' > "$T/c3/fonts/anek.v$VA.pfp"   # a Latin pack's header in a Malayalam pack's place
is "$(field "$($SIM -root $T/r3 -keep -cloud $T/c3 $OPEN tap:400,240 book)" face)" 102 "nor a pack of the other kind"
# Latin typefaces that are packs: a book is set in Literata until the pack is here, then in it; the Malayalam packs
# on the device are kept while it is fetched, and a Malayalam book still opens in its own typeface after
mkdir -p "$T/l/books" "$T/l/fonts"; cp sim-data/flash/books/welcome.txt "$T/l/books/"; cp build/fonts/anek.v$VA.pfp "$T/l/fonts/"; echo "face 1" > "$T/l/perch.cfg"
echo 503 > "$T/cloud/fonts-down"; is "$(field "$($SIM -root $T/l -keep -cloud $T/cloud $OPEN book)" face)" 0 "a Latin pack not here: the book is set in Literata"
rm "$T/cloud/fonts-down"; is "$(field "$($SIM -root $T/l -keep -cloud $T/cloud open:books tap:200,200 tap:400,240 tap:680,140 tap:200,232 key:next book)" face)" 1 "the Font list fetches Source Serif 4 and sets the book in it"
[ -e "$T/l/fonts/anek.v$VA.pfp" ] && [ -e "$T/l/fonts/sourceserif.v2.pfp" ] || { echo "malayalam test: Latin and Malayalam packs are kept side by side"; exit 1; }
cp "$T/root/books/ml.txt" "$T/l/books/"; echo "mlface 1" >> "$T/l/perch.cfg"
is "$(field "$($SIM -root $T/l -keep -cloud $T/cloud open:books tap:600,200 book)" face)" 103 "a Malayalam book beside a Latin pack is set in its own"
# a chapter is shaped once: turning pages and changing the text size call HarfBuzz only for the chrome (a line each)
mkdir -p "$T/r6/books"; cp -R "$T/root/fonts" "$T/r6/"; { printf '\002Long\nPerch\n\0011 Long\n'; for i in $(seq 1 60); do printf '%s\n' "$P"; done; } > "$T/r6/books/long.txt"
R6="$SIM -root $T/r6 -cloud $T/cloud"; A=$(field "$($R6 $OPEN book)" shapes); B=$(field "$($R6 $OPEN key:next key:next key:next tap:400,240 tap:754,196 tap:192,434 book)" shapes)
[ $((B - A)) -le 8 ] || { echo "malayalam test: pages and a new size are drawn from the chapter's glyphs: $A then $B HarfBuzz calls"; exit 1; }
# hyphenation: a long Malayalam word breaks between syllables at a line end, never after a virama or before a vowel
# sign (the "split" check), and the line ends in a drawn hyphen
mkdir -p "$T/r7/books"; cp -R "$T/root/fonts" "$T/r7/"; H='ശാസ്ത്രജ്ഞന്മാരുടെ അഭിപ്രായത്തിൽ പ്രപഞ്ചത്തിന്റെ ഉത്ഭവത്തെക്കുറിച്ചുള്ള പഠനങ്ങൾ ഇപ്പോഴും തുടർന്നുകൊണ്ടിരിക്കുകയാണ്. വിദ്യാർത്ഥികൾക്കുവേണ്ടിയുള്ള പുസ്തകങ്ങളിൽ ഈ വിഷയം ലളിതമായി വിശദീകരിക്കപ്പെട്ടിരിക്കുന്നു.'
{ printf '\002H\nPerch\n\0011 H\n'; for i in 1 2 3; do printf '%s\n' "$H"; done; } > "$T/r7/books/h.txt"
B=$($SIM -root $T/r7 -cloud $T/cloud rot:1 $OPEN book); is "$(field "$B" split)" "" "no hyphenated line starts inside a letter"
[ "$(field "$B" hyphens)" -ge 1 ] || { echo "malayalam test: long words break between syllables"; exit 1; }
# one word far wider than a line, at the large size: laid out over lines, cut only between letters
mkdir -p "$T/r5/books"; cp -R "$T/root/fonts" "$T/r5/"; W='ക്ഷേത്രത്തിൽനിന്ന്കൊണ്ടുവന്നപൂക്കൾമേശപ്പുറത്ത്വെച്ചുകേരളത്തിലെജനങ്ങൾമലയാളംസംസാരിക്കുന്നുരാവിലെമുതൽമഴപെയ്യുന്നുണ്ടായിരുന്നു'
{ printf 'Long
Perch
1 Long
'; printf '%s %s
' "$P" "$W"; } > "$T/r5/books/long.txt"
B=$($SIM -root $T/r5 -keep -cloud $T/cloud open:books tap:200,200 tap:400,240 tap:754,196 tap:754,196 key:next book); is "$(field "$B" face) $(field "$B" size)" "107 3" "a very long word at the large size"
is "$(field "$B" split)" "" "no line starts inside a letter"
echo "malayalam: ok"
