#!/bin/sh
# Word, played in the simulator (its date is Tuesday 17 November 2026). The day's answer is read from the game's
# own dump, so the test does not depend on the word lists.
# Usage: sh tests/games_word.sh build/sim-word
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "word test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
has() { case "$1" in *"$2"*) ;; *) echo "word test: $3: no \"$2\" in \"$1\""; exit 1;; esac; }
field() { echo "$1" | tr ' ' '\n' | sed -n "s/^$2=//p"; }
# the taps that type a word and press Enter: the keys are 48 px apart in three rows
taps() {
  echo "$1" | tr 'a-z' 'A-Z' | fold -w1 | while read -r c; do
    r1=QWERTYUIOP; r2=ASDFGHJKL; r3=ZXCVBNM
    case $c in
      [QWERTYUIOP]) p=${r1%%"$c"*}; printf 'tap:%d,628 ' $((24 + ${#p} * 48));;
      [ASDFGHJKL]) p=${r2%%"$c"*}; printf 'tap:%d,692 ' $((48 + ${#p} * 48));;
      *) p=${r3%%"$c"*}; printf 'tap:%d,756 ' $((96 + ${#p} * 48));;
    esac
  done
  [ -n "$2" ] || printf 'tap:36,756 '
}
ENTER=tap:36,756; DEL=tap:444,756; DATE=tap:300,80; LIST=tap:448,80
W="rot:3 sounds:2 open:word"
run() { r=$1; shift; "$SIM" -root "$T/$r" -keep "$@"; }
mkdir "$T/a" "$T/b" "$T/c"

# a new day: nothing played; the answer is one of our words and the same on every run
D=$(run a $W game); A=$(field "$D" answer)
has "$D" "word day=20261117 guesses=- typing=- state=play answer=" "a fresh game"
has "$D" " streak=0 best=0 played=0 dist=0,0,0,0,0,0 marks=- view=board focus=- note=-" "a fresh game's statistics"
is "$(run b $W game | tr ' ' '\n' | sed -n 's/^answer=//p')" "$A" "every device has the same word"
is "$(run a rot:3 open:games shot:$T/m.png >/dev/null; echo ok)" "ok" "the Games menu draws"
# seven list words, of which at least six are not the answer
WRONG=""; for w in stare cloud minty about plumb vixen globe; do [ "$(echo $w | tr a-z A-Z)" = "$A" ] || WRONG="$WRONG $w"; done
set -- $WRONG; W1=$1; W2=$2; W3=$3; W4=$4; W5=$5; W6=$6
U1=$(echo $W1 | tr a-z A-Z); U2=$(echo $W2 | tr a-z A-Z)

# typing, deleting, a guess too short, a guess not in the list: refused with a sound, and the letters stay
O=$(run a $W $(taps zzzzz x) heard $DEL heard $ENTER game heard $(taps q x) $ENTER game heard tap:24,628 heard)
has "$O" "heard=tick tick tick tick tick" "five letters typed"
has "$O" "guesses=- typing=ZZZZ state=play" "a letter deleted, and a short guess stays"
has "$O" "note=short" "too short says so"
has "$O" "guesses=- typing=ZZZZQ state=play" "an unknown word stays to be corrected"
has "$O" "note=unknown" "not in the word list says so"
is "$(echo "$O" | grep -c '^heard=.*bad$')" "3" "refusals sound bad (short, unknown, a sixth letter)"
# saved after every key: a second run has the letters; they are deleted and a real guess is accepted
O=$(run a $W game $DEL $DEL $DEL $DEL $DEL heard $(taps $W1) heard game)
has "$O" "typing=ZZZZQ" "the letters typed are kept across a restart"
has "$O" "heard=tick tick tick tick tick place" "a guess accepted"
has "$O" "guesses=$U1 typing=- state=play" "the first guess"
is "$(run a rot:3 open:games >/dev/null; run a $W game | tr ' ' '\n' | sed -n 's/^guesses=//p')" "$U1" "the guess is kept across a restart"
# the buttons alone: Down walks the keys, a long press jumps a row, OK types; then up to the header
O=$(run a $W key:next game key:next key:next key:select keylong:next game key:select keylong:next keylong:next game keylong:prev keylong:prev keylong:prev game key:prev game heard)
has "$O" "focus=Q note" "Down brings the outline to the first key"
has "$O" "typing=E state=play" "OK types the key under the outline"
has "$O" "focus=S note" "a long press goes a row down"
has "$O" "typing=ES state" "OK types again"
has "$O" "focus=DATE" "past the last row is the header"
has "$O" "focus=Y note" "long presses come back up"
has "$O" "focus=T note" "Up steps back a key"
has "$O" "heard=tick tick" "the keys typed by button tick"
O=$(run a $W key:prev game key:prev game key:select)
has "$O" "focus=LIST" "Up from nothing is the list button"
has "$O" "focus=DATE" "then the date"
# a touch puts the outline away; the second guess, then the answer: solved in three, on its own day
O=$(run a $W key:next $DEL $DEL game $(taps $W2) heard $(taps $A) heard game shot:$T/won.png)
has "$O" "typing=- state=play answer=$A streak=0 best=0 played=0 dist=0,0,0,0,0,0 marks=" "a touch puts the outline away"
has "$O" "tick tick tick tick tick place" "the second guess"
has "$O" "heard=tick tick tick tick tick win" "the answer wins, with one sound"
has "$O" "guesses=$U1,$U2,$A typing=- state=won answer=$A streak=1 best=1 played=1 dist=0,0,1,0,0,0" "solved in three and counted"
has "$O" ",PPPPP view=result" "the result shows"
is "$(run a rot:3 open:games >/dev/null; run a $W game | tr ' ' '\n' | sed -n 's/^state=//p;s/^view=//p' | tr '\n' ' ')" "won result " "a finished day opens on its result"
# a finished board takes no more letters; See board and the menu
O=$(run a $W tap:128,696 game tap:24,628 heard game $LIST tap:240,152 game $LIST tap:240,312 game tap:240,696 game)
has "$O" "view=board" "See board"
has "$O" "heard=
" "a finished board is silent"
has "$O" "view=result" "the menu's Result"
has "$O" "view=stats" "the menu's Statistics"
# How to play and Past days are screens of their own, closed again by their own buttons
O=$(run a $W $LIST tap:240,152 shot:$T/how.png game tap:240,736 game $LIST tap:240,152 game key:select game $DATE shot:$T/past.png game swipe:back game)
is "$(echo "$O" | grep -c '^game=none$')" "3" "How to play and Past days open"
is "$(echo "$O" | grep -c '^word day=20261117')" "3" "and close back to the game (Got it, OK, back)"

# a past day: yesterday, played and lost; it is kept but not counted
O=$(run a $W $DATE tap:240,232 game $(taps $W1) $(taps $W2) $(taps $W3) $(taps $W4) $(taps $W5) heard game)
has "$O" "word day=20261116 guesses=- typing=- state=play" "yesterday's word opens from the date"
YA=$(field "$(echo "$O" | head -1)" answer)
if [ "$YA" = "$U1" ] || [ "$YA" = "$U2" ] || [ "$YA" = "$(echo $W3 | tr a-z A-Z)" ] || [ "$YA" = "$(echo $W4 | tr a-z A-Z)" ] || [ "$YA" = "$(echo $W5 | tr a-z A-Z)" ] || [ "$YA" = "$(echo $W6 | tr a-z A-Z)" ]; then echo "word test: yesterday's answer is one of the test's wrong words; pick others"; exit 1; fi
O=$(run a $W $DATE tap:240,232 game $(taps $W6) heard game shot:$T/lost.png)
has "$O" "day=20261116 guesses=$U1,$U2," "a half-played past day is kept"
has "$O" "heard=tick tick tick tick tick lose" "the sixth wrong guess loses"
has "$O" "state=lost answer=$YA streak=1 best=1 played=1 dist=0,0,1,0,0,0" "a past day is not counted"
O=$(run a $W game)
has "$O" "word day=20261117" "the game opens on today again"
has "$O" "state=won" "today is still solved"

# a loss on its own day: six wrong guesses, counted as missed; the Games menu line follows
is "$(run b rot:3 open:games >/dev/null; echo ok)" "ok" "menu"
O=$(run b $W $(taps $W1) $(taps $W2) $(taps $W3) $(taps $W4) $(taps $W5) heard $(taps $W6) heard game)
has "$O" "heard=tick tick tick tick tick lose" "six wrong guesses lose"
has "$O" "state=lost answer=$A streak=0 best=0 played=1 dist=0,0,0,0,0,0" "a miss is counted"
has "$O" "view=result" "and its result shows"

# repeated letters: a letter is "elsewhere" only as often as the answer still has it (checked on a saved game)
mkdir -p "$T/c/games"
printf 'word 1\nstats streak=6 best=11 ended=0 last=20261116 missed=0 dist=0,2,7,9,4,1\nday 20261117 STORE,REACH PE 0\n' > "$T/c/games/word.sav"
O=$(run c $W shot:$T/mid.png game)
if [ "$A" != "PERCH" ]; then echo "word test: 17 November 2026 is no longer PERCH (the lists changed): choose new words for the checks below"; exit 1; else
  has "$O" "guesses=STORE,REACH typing=PE state=play answer=PERCH streak=6 best=11 played=23 dist=0,2,7,9,4,1 marks=---EE,EP-PP" "the board of the design"
  printf 'word 1\nday 20261117 EERIE,CHEEP,PEPPY - 0\n' > "$T/c/games/word.sav"
  has "$(run c $W game)" "marks=-PP--,EEE-E,PP---" "repeated letters"
  printf 'word 1\nstats streak=6 best=11 ended=0 last=20261116 missed=0 dist=0,2,7,9,4,1\nday 20261117 STORE,REACH PE 0\n' > "$T/c/games/word.sav"
  O=$(run c $W $DEL $DEL $(taps mouth) $(taps perch) heard game shot:$T/won4.png)
  has "$O" "state=won answer=PERCH streak=7 best=11 played=24 dist=0,2,7,10,4,1" "a streak grows by a day"
fi
# a damaged file is a fresh game
printf 'word 1\nstats streak=x\nday 20261117 STORE,REAC PE 0\nday nonsense\n\377\376' > "$T/c/games/word.sav"
has "$(run c $W game)" "guesses=- typing=- state=play" "a damaged file is a fresh game"
# landscape: the game asks to be turned upright, and takes no keys
has "$(run c rot:0 sounds:2 open:word tap:24,400 tap:400,300 game heard shot:$T/land.png)" "typing=- state=play" "landscape takes no letters"
# our own name only: the other game's is not written anywhere, here either
OTHER=$(printf '%s%s' word le)
if grep -il "$OTHER" tests/games_word.sh src/apps/games_word.h src/apps/games_word_data.h tools/word_lists.py >/dev/null 2>&1; then echo "word test: another game's name is used"; exit 1; fi
[ -n "$KEEP" ] && cp "$T"/*.png "$KEEP"/
echo "word: ok"
