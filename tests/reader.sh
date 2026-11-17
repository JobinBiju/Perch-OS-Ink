#!/bin/sh
# The reader, checked in the simulator with the sample book. Usage: sh tests/reader.sh build/sim
# Landscape: the Books tile is at 274,78; the first Library row at 200,70; the page's middle at 200,120.
# Reading menu, landscape: Large text 162,88; Chapters row 200,132; Lock rotation row 200,172.
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/flash/books" "$T/card/books" "$T/empty"
cp sim-data/flash/books/welcome.txt "$T/flash/books/"
printf '\002Card Book\nSomeone\n\001Only chapter\nA single short paragraph.\n' > "$T/card/books/card.txt"
OPEN="tap:274,78 tap:200,70"
is() { [ "$1" = "$2" ] || { echo "reader test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
field() { echo "$1" | tr ' ' '\n' | grep "^$2=" | cut -d= -f2; }

# opening: Home > Library > page one of chapter one; a page turn is a large partial update
is "$($SIM $OPEN book)" "$($SIM $OPEN key:next key:prev book)" "next then prev returns to the same page"
$SIM $OPEN expect:text key:next expect:text key:prev expect:text key:prev expect:none
is "$(field "$($SIM $OPEN book)" page | cut -d/ -f1)" 1 "a new book opens on page 1"

# touch: right third and swipe left go forward, left third and swipe right go back, the middle opens the menu
A=$($SIM $OPEN key:next book)
is "$($SIM $OPEN tap:380,120 book)" "$A" "tap right = next"
is "$($SIM $OPEN swipe:left book)" "$A" "swipe left = next"
is "$($SIM $OPEN key:next key:next tap:20,120 book)" "$A" "tap left = previous"
is "$($SIM $OPEN key:next key:next swipe:right book)" "$A" "swipe right = previous"

# pages run on into the next chapter and stop at the end of the book
N=""; i=0; while [ $i -lt 60 ]; do N="$N key:next"; i=$((i + 1)); done
END=$($SIM $OPEN $N book)
is "$(field "$END" ch)" 2 "reading to the end lands in the last chapter"
$SIM $OPEN $N key:next expect:none

# the chapter list jumps to a chapter and returns to the page
is "$(field "$($SIM $OPEN tap:200,120 tap:200,132 tap:200,148 book)" ch)" 2 "chapter list opens chapter 3"
is "$(field "$($SIM $OPEN tap:200,120 tap:200,132 tap:200,148 key:prev book)" ch)" 1 "prev from a chapter's first page"

# changing the text size or turning the device keeps the place: the same text is still on the page
B=$(field "$($SIM $OPEN key:next key:next book)" off)
for change in "tap:200,120 tap:162,88 key:select" "rot:1"; do
  S=$($SIM $OPEN key:next key:next $change book); P=$(field "$S" off)
  Q=$(field "$($SIM $OPEN key:next key:next $change key:next book)" off)
  [ "$P" -le "$B" ] && { [ "$Q" -gt "$B" ] || [ "$(field "$S" ch)" != "$(field "$($SIM $OPEN key:next key:next $change key:next book)" ch)" ]; } || { echo "reader test: place lost after $change ($P, $B, $Q)"; exit 1; }
done
$SIM $OPEN rot:1 expect:full
# with Lock rotation on, the page stays put; the rest of the system still turns
$SIM $OPEN tap:200,120 tap:200,172 key:select rot:1 expect:none key:select rot:0 rot:1 expect:full

# the place is saved and survives a restart; the Library lists the opened book with its progress
S1=$($SIM -root "$T/flash" -keep $OPEN key:next key:next key:next key:next key:select book)
S2=$($SIM -root "$T/flash" -keep $OPEN book)
is "$(field "$S2" off)" "$(field "$S1" off)" "reopened at the saved place"
# so do the reader's settings: Large text chosen in one run is still chosen in the next
$SIM -root "$T/flash" -keep $OPEN tap:200,120 tap:162,88
grep -q '^bookfont 2$' "$T/flash/perch.cfg" || { echo "reader test: text size not saved"; exit 1; }
is "$(field "$($SIM -root "$T/flash" -keep $OPEN book)" page | cut -d/ -f2)" "$(field "$($SIM -root "$T/flash" $OPEN tap:200,120 tap:162,88 key:select book)" page | cut -d/ -f2)" "saved text size is used after a restart"

# a card adds its books to the same list; an empty device says so and ignores taps
is "$(field "$($SIM -root "$T/flash" -card "$T/card" $OPEN book)" lib)" 2 "card books are listed"
is "$($SIM -root "$T/empty" tap:274,78 tap:200,70 expect:none book)" "closed lib=0" "empty library"

echo "reader tests passed"
