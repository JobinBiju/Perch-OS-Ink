#!/bin/sh
# The reader, checked in the simulator with the sample book. Usage: sh tests/reader.sh build/sim
# Coordinates are pixels, landscape: the Books tile is at 530,150; the first Library card at 200,200.
# Reading menu (landscape): Font row 600,140; text size − 630,196 and + 754,196; weight + 754,252; line height − 630,308 and + 754,308; gap + 754,364; Chapters 480,434; Notes 680,434; the progress line (Go to) 200,336; Continue reading 192,434.
# Page: right third 700,240; left third 100,240; middle 400,240. Home's continue card is at 200,400.
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# only the sample book, whatever else is in sim-data; a later -root in a command takes over
# (without its picture: these checks count pages and words of text; the picture has its own checks at the end)
mkdir -p "$T/base/books"; cp sim-data/flash/books/welcome.* "$T/base/books/"; rm -f "$T/base/books/welcome.img"; RAW="$SIM"; SIM="$SIM -root $T/base"
mkdir -p "$T/flash/books" "$T/card/books" "$T/empty"
cp sim-data/flash/books/welcome.txt "$T/flash/books/"
printf '\002Card Book\nSomeone\n\001Only chapter\nA single short paragraph.\n' > "$T/card/books/card.txt"
OPEN="tap:530,150 tap:200,200"
is() { [ "$1" = "$2" ] || { echo "reader test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
field() { echo "$1" | tr ' ' '\n' | grep "^$2=" | cut -d= -f2; }

# Home > Library > page one of chapter one; a page turn is a large partial update
is "$($SIM $OPEN book)" "$($SIM $OPEN key:next key:prev book)" "next then prev returns to the same page"
$SIM $OPEN expect:text key:next expect:text key:prev expect:text key:prev expect:none
is "$(field "$($SIM $OPEN book)" page | cut -d/ -f1)" 1 "a new book opens on page 1"
# Next on the Reading menu starts reading as well
is "$($SIM $OPEN tap:400,240 key:next book)" "$($SIM $OPEN book)" "Next from the menu opens the page"

# touch: right third and swipe left go forward, left third and swipe right go back
A=$($SIM $OPEN key:next book)
is "$($SIM $OPEN tap:700,240 book)" "$A" "tap right = next"
is "$($SIM $OPEN swipe:left book)" "$A" "swipe left = next"
is "$($SIM $OPEN key:next key:next tap:100,240 book)" "$A" "tap left = previous"
is "$($SIM $OPEN key:next key:next swipe:right book)" "$A" "swipe right = previous"
# as on the LCD Perch: the middle opens the Reading menu over the page, and Continue closes it again
is "$($SIM $OPEN key:next tap:400,240 tap:192,434 book)" "$A" "the menu closes onto the same page"
# the chapter name at the top opens the Reading menu too
is "$($SIM $OPEN key:next tap:60,28 tap:192,434 book)" "$A" "the chapter name opens the menu over the page"
# a swipe from the left edge and Select leave for the Library, which reopens the book at the same place
for back in swipe:back key:select; do is "$($SIM $OPEN key:next $back tap:200,200 book)" "$A" "$back returns to the Library"; done

# pages run on into the next chapter and stop at the end of the book
N=""; i=0; while [ $i -lt 60 ]; do N="$N key:next"; i=$((i + 1)); done
is "$(field "$($SIM $OPEN $N book)" ch)" 2 "reading to the end lands in the last chapter"
$SIM $OPEN $N key:next expect:none

# the chapter list (third row of its first column) opens that chapter on the page
is "$(field "$($SIM $OPEN tap:400,240 tap:480,434 tap:200,270 book)" ch)" 2 "chapter list opens chapter 3"
is "$(field "$($SIM $OPEN tap:400,240 tap:480,434 tap:200,270 key:prev book)" ch)" 1 "prev from a chapter's first page"

# changing the text size or turning the device keeps the place: the same text is still on the page
B=$(field "$($SIM $OPEN key:next key:next book)" off)
for change in "tap:400,240 tap:754,196 tap:192,434" "rot:1"; do
  S=$($SIM $OPEN key:next key:next $change book); P=$(field "$S" off); S2=$($SIM $OPEN key:next key:next $change key:next book)
  [ "$P" -le "$B" ] && { [ "$(field "$S2" off)" -gt "$B" ] || [ "$(field "$S" ch)" != "$(field "$S2" ch)" ]; } || { echo "reader test: place lost after $change ($P, $B)"; exit 1; }
done
$SIM $OPEN rot:1 expect:full

# the place survives a restart, and Home's continue card goes straight back to it
S1=$($SIM -root "$T/flash" -keep $OPEN key:next key:next key:next key:select book)
is "$(field "$($SIM -root "$T/flash" -keep $OPEN book)" off)" "$(field "$S1" off)" "reopened from the Library at the saved place"
is "$(field "$($SIM -root "$T/flash" -keep tap:200,400 book)" off)" "$(field "$S1" off)" "Home's continue card opens the saved place"
# so do the reader's settings: Large text chosen in one run is still chosen in the next
$SIM -root "$T/flash" -keep $OPEN tap:400,240 tap:754,196
grep -q '^tsize 2$' "$T/flash/perch.cfg" || { echo "reader test: text size not saved"; exit 1; }
is "$(field "$($SIM -root "$T/flash" -keep $OPEN book)" size)" 2 "saved text size is used after a restart"
# the four sizes are 22, 24, 28, 32; a size saved when there were three (22, 26, 32) carries over, 26 as 24
mkdir -p "$T/ts/books"; cp sim-data/flash/books/welcome.txt "$T/ts/books/"
for old in "0 0" "1 1" "2 3"; do set -- $old; echo "bookfont $1" > "$T/ts/perch.cfg"; is "$(field "$($SIM -root $T/ts -keep $OPEN book)" size)" "$2" "an old text size $1 is size $2"; done
is "$(field "$($SIM -root $T/ts -keep $OPEN tap:400,240 tap:754,196 tap:754,196 tap:754,196 tap:192,434 book)" size)" 3 "+ stops at 32"

# a card adds its books to the same list; an empty device says so and ignores taps
is "$(field "$($SIM -root "$T/flash" -card "$T/card" $OPEN book)" lib)" 2 "card books are listed"
is "$($SIM -root "$T/empty" tap:530,150 tap:200,200 expect:none book)" "closed lib=0" "empty library"

# tilt to turn pages (Settings > Tilt to turn pages): only a deliberate flick and back turns, one page per flick
mkdir -p "$T/tilt/books"; cp sim-data/flash/books/welcome.txt "$T/tilt/books/"; echo "tilt 1" > "$T/tilt/perch.cfg"
TL() { field "$($SIM -root "$T/tilt" -keep $OPEN key:next "$@" book)" page | cut -d/ -f1; }
is "$(TL tilt:next)" 3 "a flick of the right edge turns forward"
is "$(TL tilt:prev)" 1 "a flick of the left edge turns back"
for g in slow hold far small shake touch; do is "$(TL tilt:$g)" 2 "tilt:$g must not turn a page"; done
echo "tilt 0" > "$T/tilt/perch.cfg"; is "$(TL tilt:next)" 2 "tilt off: no turn"

# bookmarks: tap the top right corner of a page to add one (a small update for the ribbon), again to take it away
mkdir -p "$T/bm/books"; cp sim-data/flash/books/welcome.txt "$T/bm/books/"; BM="-root $T/bm -keep"
$SIM $BM $OPEN tap:700,28 expect:fast >/dev/null
grep -q '^m[0-9a-f]* 0 ' "$T/bm/perch.cfg" || { echo "reader test: a held page is bookmarked"; exit 1; }
# the Notes list jumps to one and closes onto the page; the bin removes it
P1=$($SIM $BM $OPEN book)
is "$($SIM $BM $OPEN key:next key:next tap:400,240 tap:680,434 tap:200,260 book)" "$P1" "a bookmark opens its page"
$SIM $BM $OPEN tap:400,240 tap:680,434 tap:370,208 >/dev/null
! grep -q '^m' "$T/bm/perch.cfg" || { echo "reader test: the bin removes a bookmark"; exit 1; }
$SIM $BM $OPEN tap:700,28 tap:700,28 >/dev/null; ! grep -q '^m' "$T/bm/perch.cfg" || { echo "reader test: tapping again removes it"; exit 1; }

# highlights: hold a word, tap a later word to stretch the selection, Highlight. It is saved, shaded and clipped
mkdir -p "$T/hl/books"; cp sim-data/flash/books/welcome.txt "$T/hl/books/"; HL="-root $T/hl -keep"
$SIM $HL $OPEN long:60,220 expect:text tap:300,260 expect:text key:next expect:none tap:600,428 expect:text >/dev/null
grep -q '^h[0-9a-f]* 0 ' "$T/hl/perch.cfg" || { echo "reader test: a highlight is saved"; exit 1; }
grep -q '^==========$' "$T/hl/clippings.txt" || { echo "reader test: a highlight is clipped"; exit 1; }
# while selecting, page turns are held back; the close button leaves no highlight
mkdir -p "$T/hl2/books"; cp sim-data/flash/books/welcome.txt "$T/hl2/books/"
is "$(field "$($SIM -root "$T/hl2" -keep $OPEN long:60,220 key:next tap:56,432 book)" page | cut -d/ -f1)" 1 "no page turn while selecting"
! grep -q '^h' "$T/hl2/perch.cfg" || { echo "reader test: Cancel saves nothing"; exit 1; }
# holding a highlighted word offers Remove, which takes it away; the clipping stays
$SIM $HL $OPEN long:60,220 tap:600,428 >/dev/null
! grep -q '^h' "$T/hl/perch.cfg" || { echo "reader test: Remove takes the highlight away"; exit 1; }
grep -q '^==========$' "$T/hl/clippings.txt" || { echo "reader test: the clipping stays"; exit 1; }
# Go to: +10 five times from the start, then Go, lands within the page holding 50%
G=$(field "$($SIM $OPEN tap:400,240 tap:200,336 tap:690,172 tap:690,172 tap:690,172 tap:690,172 tap:690,172 tap:600,412 book)" pct)
[ "$G" -ge 30 ] && [ "$G" -le 50 ] || { echo "reader test: go to 50% landed at $G%"; exit 1; }

# bookmarks and highlights sync between devices through the same service: two devices, one -cloud folder
mkdir -p "$T/na/books" "$T/nb/books" "$T/ncloud"; cp sim-data/flash/books/welcome.txt "$T/na/books/"; cp sim-data/flash/books/welcome.txt "$T/nb/books/"
NA() { $SIM -root "$T/na" -keep -cloud "$T/ncloud" $OPEN "$@" >/dev/null; }; NB() { $SIM -root "$T/nb" -keep -cloud "$T/ncloud" $OPEN "$@" >/dev/null; }
notes() { grep -E "^[mh][0-9a-f]+ " "$T/$1/perch.cfg" | tr ',' '\n' | grep -c . || true; }
NA tap:700,28; NB key:next tap:700,28   # each bookmarks a different page while apart
NA; is "$(notes na)" 2 "both bookmarks reach the first device"; is "$(notes nb)" 2 "and the second"
NA long:60,220 tap:600,428; NB; is "$(notes nb)" 3 "a highlight reaches the other device"
# each item carries its words ("q") for the portal; a note written there ("n"), quotes and braces and all, is read
# past without harm and kept when the device posts again without it
NF="$T/ncloud/welcome.txt.notes.json"
grep -q '"k":"h"[^}]*"q":"[A-Za-z]' "$NF" || { echo "reader test: a highlight is sent with its words"; exit 1; }
grep -q '"k":"m"[^}]*"q":"[A-Za-z]' "$NF" || { echo "reader test: a bookmark is sent with its first words"; exit 1; }
sed -i.bak 's/"k":"h"/"n":"She said \\"yes\\" {twice}, \\"t\\":9","k":"h"/' "$NF" && rm -f "$NF.bak"
NA; is "$(notes na)" 3 "a portal note with quotes and braces does not upset the reader"
grep -q '{twice}' "$NF" || { echo "reader test: the portal note is kept"; exit 1; }
NB tap:700,28; NA; is "$(notes na)" 2 "a removed bookmark is removed on the other device"
grep -q '^x' "$T/na/perch.cfg" || { echo "reader test: the removal is kept as a tombstone"; exit 1; }
# a highlight made while the clock ran fast carries a time still ahead of now; removing it must stick all the same
# (the service keeps the newer of two entries for an id, so the removal is stamped after the highlight)
FUT=$(( $(date +%s) + 600 ))
sed -i.bak -E "s/^(h[0-9a-f]+ [0-9]+ [0-9]+ [0-9]+ [0-9]+ [0-9]+ [0-9]+) [0-9]+$/\\1 $FUT/" "$T/na/perch.cfg" && rm -f "$T/na/perch.cfg.bak"
grep -q "^h.* $FUT$" "$T/na/perch.cfg" || { echo "reader test: could not set the highlight's time"; exit 1; }
NA; NA long:60,220 tap:600,428; NA; is "$(notes na)" 1 "a highlight from a fast clock stays removed"
NB; is "$(notes nb)" 1 "and is removed on the other device"

# dictionary (a StarDict made from tests/wordnet-sample by tools/wordnet_dict.py): words are found in their base forms
mkdir -p "$T/dict/books"; cp sim-data/flash/books/welcome.txt "$T/dict/books/"
python3 tools/wordnet_dict.py tests/wordnet-sample "$T/dict/dict" >/dev/null
DF() { $SIM -root "$T/dict" define:"$1" | cut -d= -f2; }
is "$(DF page)" page "a word as written"; is "$(DF Pages)" page "plural and capital"; is "$(DF 'page,')" page "trailing punctuation"
is "$(DF turning)" turn "-ing"; is "$(DF mice)" mice "an irregular plural has its own entry"; is "$(DF went)" went "an irregular past"
is "$(DF books.)" book "plural with a full stop"; is "$(DF zebra)" "(not found)" "a missing word"
is "$($SIM define:page | cut -d= -f2)" "(no dictionary)" "no dictionary installed"
# on a page: hold a word, Define (the middle button), and back
$SIM -root "$T/dict" $OPEN long:60,220 expect:text tap:400,432 expect:text key:select expect:text >/dev/null

# cloud sync (-cloud: a folder stands in for the Worker). Leaving the page pushes its place with the time it was read
mkdir -p "$T/sync/books" "$T/cloud"; cp sim-data/flash/books/welcome.txt "$T/sync/books/"
CL="-root $T/sync -keep -cloud $T/cloud"
$SIM $CL $OPEN key:next swipe:back >/dev/null
grep -q '"ch":0' "$T/cloud/welcome.txt.json" || { echo "reader test: leaving the page pushes the place"; exit 1; }
# opening and leaving without a turn pushes nothing
rm "$T/cloud/welcome.txt.json"; $SIM $CL $OPEN swipe:back >/dev/null
[ ! -e "$T/cloud/welcome.txt.json" ] || { echo "reader test: opening is not reading"; exit 1; }
# a newer place from another device moves the reader when the book opens; an older one does not
printf '{"ch":2,"rel":0,"len":100,"pct":50,"t":4000000000,"dev":"Perch LCD"}' > "$T/cloud/welcome.txt.json"
is "$(field "$($SIM $CL $OPEN book)" ch)" 2 "a newer cloud place is taken"
printf '{"ch":0,"rel":0,"len":100,"pct":0,"t":1600000000,"dev":"Old"}' > "$T/cloud/welcome.txt.json"
is "$(field "$($SIM $CL $OPEN book)" ch)" 2 "an older cloud place is ignored"
# a synced place opened and left untouched is not pushed back
printf '{"ch":1,"rel":0,"len":100,"pct":20,"t":4000000001,"dev":"Perch"}' > "$T/cloud/welcome.txt.json"
$SIM $CL $OPEN swipe:back >/dev/null; grep -q '"dev":"Perch"' "$T/cloud/welcome.txt.json" || { echo "reader test: synced place pushed back"; exit 1; }

# pictures: the sample book has one before its third paragraph (welcome.img). Its page is drawn in the four greys and
# refreshed in full; the pages around it turn as text. The text is the same bytes with or without the pack.
mkdir -p "$T/pic/books"; cp sim-data/flash/books/welcome.* "$T/pic/books/"; PIC="$RAW -root $T/pic"
# (the page after a grey one is refreshed in full, to clear the greys)
$PIC $OPEN expect:text key:next expect:grey key:next expect:full key:next expect:text key:prev key:prev expect:grey
is "$(field "$($PIC $OPEN key:next book)" page | cut -d/ -f1)" 2 "the picture is on page 2"
# leaving and coming back stays on the picture's page
is "$(field "$($PIC -keep $OPEN key:next key:select tap:200,200 book)" page | cut -d/ -f1)" 2 "reopens on the picture's page"
# a pack that is cut short or not a pack is ignored: the book reads as text
printf 'PI' > "$T/pic/books/welcome.img"; $PIC $OPEN key:next expect:text
printf 'not a pack at all' > "$T/pic/books/welcome.img"; $PIC $OPEN key:next expect:text
# the Reading menu's steppers: line height lays the page out again and is kept; weight draws the same layout heavier;
# a − at the end of its range does nothing; Tight, Normal and Loose saved before are line heights 1, 3 and 5
mkdir -p "$T/st/books"; cp sim-data/flash/books/welcome.txt "$T/st/books/"; ST="$SIM -root $T/st -keep"
A=$($ST $OPEN key:next shot:$T/w1.png book); B=$($ST $OPEN tap:400,240 tap:754,308 tap:192,434 book)
[ "$(field "$A" off)" != "$(field "$B" off)" ] || { echo "reader test: a taller line height lays the page out again"; exit 1; }
grep -q '^lineh 3$' "$T/st/perch.cfg" || { echo "reader test: the line height is saved"; exit 1; }
mkdir -p "$T/wt/books"; cp sim-data/flash/books/welcome.txt "$T/wt/books/"; WT="$SIM -root $T/wt -keep"
A=$($WT $OPEN key:next shot:$T/w1.png book)
is "$($WT $OPEN tap:400,240 tap:754,252 tap:192,434 key:next shot:$T/w2.png book)" "$A" "weight keeps the layout"
! cmp -s "$T/w1.png" "$T/w2.png" || { echo "reader test: a heavier weight is drawn heavier"; exit 1; }
$WT $OPEN tap:400,240 tap:630,252 tap:630,252 tap:192,434 >/dev/null; grep -q '^weight 0$' "$T/wt/perch.cfg" || { echo "reader test: − stops at weight 1"; exit 1; }
mkdir -p "$T/sp/books"; cp sim-data/flash/books/welcome.txt "$T/sp/books/"; echo "booksp 0" > "$T/sp/perch.cfg"
mkdir -p "$T/sq/books"; cp sim-data/flash/books/welcome.txt "$T/sq/books/"   # a fresh book: a saved place would pick another page
is "$($SIM -root $T/sp -keep $OPEN key:next book)" "$($SIM -root $T/sq -keep $OPEN tap:400,240 tap:630,308 tap:630,308 tap:630,308 tap:192,434 key:next book)" "Tight saved before is line height 1"

# paragraph gap: space before each paragraph spreads the chapter over more pages; back to 0 it is laid out as before
mkdir -p "$T/gp/books"; cp sim-data/flash/books/welcome.txt "$T/gp/books/"; GP="$SIM -root $T/gp -keep"
N0=$(field "$($GP $OPEN key:next book)" off); N3=$(field "$($GP $OPEN tap:400,240 tap:754,364 tap:754,364 tap:754,364 tap:192,434 key:next book)" off)
[ "$N3" -lt "$N0" ] || { echo "reader test: with a paragraph gap a page holds less ($N0, then $N3)"; exit 1; }
grep -q '^pgap 3$' "$T/gp/perch.cfg" || { echo "reader test: the paragraph gap is saved"; exit 1; }
is "$(field "$($GP $OPEN tap:400,240 tap:630,364 tap:630,364 tap:630,364 tap:192,434 key:next book)" off)" "$N0" "gap 0 is laid out as before"

# typefaces: the Reading menu names the one in use beside TEXT SIZE (680,140 in landscape); the list is two columns of
# four rows from y 112, 80 px each. Choosing one lays the chapter out again at the same place and is remembered.
A="$($SIM $OPEN key:next key:next key:next book)"; B="$($SIM $OPEN key:next key:next key:next tap:400,240 tap:680,140 tap:600,152 key:next book)"   # Atkinson Hyperlegible
# the page that holds the old page's first words: it starts at or before them, and well past the chapter's start
[ "$(field "$B" off)" -le "$(field "$A" off)" ] && [ "$(field "$B" off)" -gt 300 ] || { echo "reader test: a new typeface keeps the place: was $(field "$A" off), now $(field "$B" off)"; exit 1; }
is "$(field "$($SIM $OPEN book)" face)" 0 "Literata is the default typeface"
is "$(field "$($SIM $OPEN tap:400,240 tap:680,140 tap:600,232 key:next book)" face)" 5 "the list sets the typeface (Lexend)"
is "$(field "$($SIM -root $T/base -keep $OPEN tap:400,240 tap:680,140 tap:600,232 key:next key:select $OPEN book)" face)" 5 "the typeface is remembered"
# a choice saved while there were eight typefaces carries over: Lexend was 6, Roboto (gone) 7 -> Atkinson Hyperlegible
mkdir -p "$T/old/books"; cp sim-data/flash/books/welcome.txt "$T/old/books/"
echo "bookface 6" > "$T/old/perch.cfg"; is "$(field "$($SIM -root $T/old -keep $OPEN book)" face)" 5 "an old Lexend stays Lexend"
# (Atkinson Hyperlegible is a font pack: a stand-in service has it, and the book is set in it once it is fetched)
mkdir -p "$T/oldc/fonts"; cp build/fonts/atkinson.v2.pfp "$T/oldc/fonts/"
echo "bookface 7" > "$T/old/perch.cfg"; is "$(field "$($SIM -root $T/old -keep -cloud $T/oldc $OPEN book)" face)" 4 "an old Roboto becomes Atkinson Hyperlegible"
rm -f "$T/base/perch.cfg"
# the cloud shelf (-cloud: <dir>/shelf holds the files and index.json the list): books arrive when the library is opened
mkdir -p "$T/sh/books" "$T/shc/shelf"; SB=sim-data/flash/books; SH="$SIM -root $T/sh -keep -cloud $T/shc"
for e in txt img cov; do cp $SB/welcome.$e "$T/shc/shelf/"; done
sz() { wc -c < "$1" | tr -d ' '; }
index() { printf '{"items":[{"f":"welcome.txt","size":%s,"t":%s},{"f":"welcome.img","size":%s,"t":%s},{"f":"welcome.cov","size":%s,"t":%s},{"f":"x.exe","size":3,"t":5},{"f":"../evil.txt","size":3,"t":5}%s]}' "$(sz $SB/welcome.txt)" "$1" "$(sz $SB/welcome.img)" "$1" "$(sz $SB/welcome.cov)" "$1" "$2" > "$T/shc/shelf/index.json"; }
index 100; echo old > "$T/sh/books/gone.txt"; echo c > "$T/sh/books/gone.cov"
index 100 ',{"f":"gone.txt","del":1,"t":7}'; $SH open:books >/dev/null
cmp -s "$T/sh/books/welcome.txt" $SB/welcome.txt && cmp -s "$T/sh/books/welcome.img" $SB/welcome.img || { echo "reader test: a shelf book is downloaded with its sidecars"; exit 1; }
[ ! -e "$T/sh/books/gone.txt" ] && [ ! -e "$T/sh/books/gone.cov" ] || { echo "reader test: a book removed on the shelf is removed here, with its sidecars"; exit 1; }
[ ! -e "$T/sh/books/x.exe" ] && [ ! -e "$T/sh/evil.txt" ] || { echo "reader test: only book files with plain names are taken"; exit 1; }
grep -q '"f":"welcome.txt","pct":-1' "$T/shc/dev.json" || { echo "reader test: the device reports its books"; exit 1; }
rm "$T/sh/books/welcome.txt"; $SH open:books >/dev/null
[ ! -e "$T/sh/books/welcome.txt" ] || { echo "reader test: a book deleted on the device is not fetched again"; exit 1; }
index 101; $SH open:books >/dev/null
[ -e "$T/sh/books/welcome.txt" ] || { echo "reader test: uploading a book again brings it back"; exit 1; }
echo short > "$T/shc/shelf/welcome.txt"; index 102; $SH open:books >/dev/null   # the list promises more bytes than arrive
cmp -s "$T/sh/books/welcome.txt" $SB/welcome.txt && [ ! -e "$T/sh/books/welcome.txt.part" ] || { echo "reader test: a download of the wrong size is thrown away"; exit 1; }
$SH $OPEN key:next >/dev/null   # read a page, so Home's card opens the book without passing the library
cp $SB/welcome.txt "$T/shc/shelf/"; printf '\n' >> "$T/shc/shelf/welcome.txt"
printf '{"items":[{"f":"welcome.txt","size":%s,"t":103}]}' "$(sz "$T/shc/shelf/welcome.txt")" > "$T/shc/shelf/index.json"
$SH tap:200,400 shelf >/dev/null; cmp -s "$T/sh/books/welcome.txt" $SB/welcome.txt || { echo "reader test: the open book is not replaced under the reader"; exit 1; }
$SH open:books >/dev/null; cmp -s "$T/sh/books/welcome.txt" "$T/shc/shelf/welcome.txt" || { echo "reader test: a replaced book arrives once it is closed"; exit 1; }
# one bookmark a place: the same page under two ids becomes one (the lower id), and the other is removed on the service
mkdir -p "$T/dm/books" "$T/dmc"; cp sim-data/flash/books/welcome.txt "$T/dm/books/"
printf '{"items":[{"id":900,"k":"m","ch":0,"rel":0,"len":100,"pct":0,"t":1700000100},{"id":500,"k":"m","ch":0,"rel":0,"len":100,"pct":0,"t":1700000000},{"id":700,"k":"m","ch":1,"rel":0,"len":100,"pct":40,"t":1700000200}]}' > "$T/dmc/welcome.txt.notes.json"
$SIM -root "$T/dm" -keep -cloud "$T/dmc" $OPEN tick swipe:back >/dev/null; $SIM -root "$T/dm" -keep -cloud "$T/dmc" $OPEN tick >/dev/null
DM="$(cat "$T/dmc/welcome.txt.notes.json")"
echo "$DM" | grep -q '"id":900,"del":1' || { echo "reader test: the second id of a doubled bookmark is removed on the service: $DM"; exit 1; }
echo "$DM" | grep -q '"id":500,"k":"m"' && echo "$DM" | grep -q '"id":700,"k":"m"' || { echo "reader test: the first id and other bookmarks stay: $DM"; exit 1; }
# a cover that landed on the internal volume while its book went to the card is moved beside the book at the next
# shelf check, and a new book's files all go to the card
mkdir -p "$T/ru/books" "$T/ruc/books" "$T/rucl/shelf"; cp $SB/welcome.txt "$T/ruc/books/"; cp $SB/welcome.cov "$T/ru/books/"
cp $SB/welcome.txt "$T/rucl/shelf/late.txt"; cp $SB/welcome.cov "$T/rucl/shelf/late.cov"
printf '{"items":[{"f":"late.txt","size":%s,"t":7},{"f":"late.cov","size":%s,"t":7}]}' "$(sz $SB/welcome.txt)" "$(sz $SB/welcome.cov)" > "$T/rucl/shelf/index.json"
$SIM -root "$T/ru" -card "$T/ruc" -keep -cloud "$T/rucl" open:books >/dev/null
[ -e "$T/ruc/books/welcome.cov" ] && [ ! -e "$T/ru/books/welcome.cov" ] || { echo "reader test: a cover apart from its book is moved beside it"; exit 1; }
[ -e "$T/ruc/books/late.txt" ] && [ -e "$T/ruc/books/late.cov" ] || { echo "reader test: a shelf book and its cover go to the same volume"; exit 1; }
# folders, the order and search: books in books/<folder>/ show as a folder row first, inside it the folder's books
mkdir -p "$T/fo/books/Classics" "$T/fo/books/.cache"
mk() { printf '\002%s\n%s\n\001One\nText.\n' "$2" "$3" > "$T/fo/books/$1"; }
mk a.txt "The Zebra" "Bee Author"; mk b.txt "Apple" "Cee Author"; mk Classics/c.txt "Mango" "Aye Author"; mk .cache/x.txt "Hidden" "No One"
FO="$SIM -root $T/fo -keep"
L=$($FO open:books lib)
is "$(field "$L" folders)" "Classics:1" "a folder and its count; a dot folder is not one"
is "$(echo "$L" | grep '^shown=' | cut -d= -f2)" "[Classics]|Apple|The Zebra" "folders first, then the books outside them, by title when none was opened"
is "$(echo "$($FO open:books tap:200,200 lib)" | grep '^shown=' | cut -d= -f2)" "Mango" "a folder shows its own books"
# the order: Author goes by author, Title ignores "The", and the choice is kept
$FO open:books tap:690,88 tap:400,372 >/dev/null
is "$(echo "$($FO open:books lib)" | grep '^lib=' | cut -d= -f2)" "Classics/Mango|The Zebra|Apple" "sorted by author, and the order is kept"
$FO open:books tap:690,88 tap:400,300 >/dev/null
is "$(echo "$($FO open:books lib)" | grep '^lib=' | cut -d= -f2)" "Apple|Classics/Mango|The Zebra" "sorted by title, \"The\" set aside"
# search: every word, in the title or the author, case ignored, across folders
is "$(echo "$($FO open:books search:mango lib)" | grep '^shown=' | cut -d= -f2)" "Mango" "a search finds a book in a folder"
is "$(echo "$($FO open:books search:'bee zebra' lib)" | grep '^shown=' | cut -d= -f2)" "The Zebra" "every word must match, in title or author"
is "$(echo "$($FO open:books search:nothing lib)" | grep '^shown=' | cut -d= -f2)" "" "no match"
# the shelf files a book in its folder, and a book whose folder changed is moved there, keeping its place
mkdir -p "$T/sf/books" "$T/sfc/shelf"; SF="$SIM -root $T/sf -keep -cloud $T/sfc"
for e in txt cov; do cp $SB/welcome.$e "$T/sfc/shelf/"; done
fidx() { printf '{"items":[{"f":"welcome.txt","size":%s,"t":%s,"dir":"%s"},{"f":"welcome.cov","size":%s,"t":%s,"dir":"%s"}]}' "$(sz $SB/welcome.txt)" "$1" "$2" "$(sz $SB/welcome.cov)" "$1" "$2" > "$T/sfc/shelf/index.json"; }
fidx 10 "Self Help"; $SF open:books >/dev/null
[ -e "$T/sf/books/Self Help/welcome.txt" ] && [ -e "$T/sf/books/Self Help/welcome.cov" ] || { echo "reader test: a shelf book goes into its folder with its cover"; exit 1; }
P1=$($SF open:books tap:200,200 tap:200,200 key:next key:next book swipe:back swipe:back swipe:back)
fidx 11 "Later"; $SF open:books >/dev/null
[ -e "$T/sf/books/Later/welcome.txt" ] && [ -e "$T/sf/books/Later/welcome.cov" ] && [ ! -e "$T/sf/books/Self Help/welcome.txt" ] || { echo "reader test: a book whose folder changed is moved"; exit 1; }
is "$(field "$($SF tap:200,400 book)" page)" "$(field "$P1" page)" "a moved book keeps its place, and the Home card finds it"
fidx 12 "../up"; $SF open:books >/dev/null
[ -e "$T/sf/books/welcome.txt" ] && [ ! -e "$T/up/welcome.txt" ] || { echo "reader test: a folder name that climbs out of books/ is not taken"; exit 1; }
# "check now" in the library, with a cloud shelf: the shelf is asked again and the header says what came. Search and
# the order move over for the button; without a shelf there is none and they stay where they were.
R="$T/rf"; mkdir -p "$R/sh/books" "$R/shc/shelf"; for e in txt img cov; do cp $SB/welcome.$e "$R/sh/books/"; done
N="$SIM -root $R/sh -keep -cloud $R/shc rot:3"
printf '{"items":[]}' > "$R/shc/shelf/index.json"; $N open:books >/dev/null
cp $SB/welcome.txt "$R/shc/shelf/second.txt"; printf '{"items":[{"f":"second.txt","size":%s,"t":200}]}' "$(sz $SB/welcome.txt)" > "$R/shc/shelf/index.json"
O=$($N net:0 open:books shot:$R/b-rest.png tap:428,80 said shot:$R/b-checking.png net:1 work:1 said shot:$R/b-new.png tap:428,80 work:1 said ms:4100 work:1 said | tr '\n' ' ')
[ "$O" = "said=Checking… said=1 new book* said=Up to date said=- " ] || { echo "reader test: the library's check says checking, what is new, nothing new, then nothing: $O"; exit 1; }
[ -s "$R/sh/books/second.txt" ] || { echo "reader test: the check brings the new book"; exit 1; }
O=$($N net:0 open:books keylong:next key:next key:next shot:$R/b-focus.png key:select said | tr '\n' ' ')
[ "$O" = "said=Checking… " ] || { echo "reader test: the outline goes to the button after the last book, and OK presses it: $O"; exit 1; }
touch "$R/shc/down"
[ "$($N net:0 open:books tap:428,80 net:1 work:1 said)" = "said=Couldn't check" ] || { echo "reader test: a check the shelf refuses says so"; exit 1; }
rm "$R/shc/down"
$SIM -root $R/sh -keep -cloud $R/shc net:0 open:books tap:748,80 shot:$R/b-land-checking.png >/dev/null
[ -z "$SHOTS" ] || cp "$R"/b-*.png "$SHOTS/"
echo "reader tests passed"
