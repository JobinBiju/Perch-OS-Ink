#!/bin/sh
# Sudoku, checked in the simulator: a puzzle is made (the same for a seed), a clash is marked and undone, notes,
# hints, a game carried over two runs, a move by the buttons alone, a full win and the sounds of each.
# Usage: sh tests/games_sudoku.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT
is() { [ "$1" = "$2" ] || { echo "sudoku test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
has() { case "$1" in *"$2"*) ;; *) echo "sudoku test: $3: no \"$2\" in \"$1\""; exit 1;; esac; }
ROOT=a; m() { mkdir -p "$T/$ROOT"; "$SIM" -root "$T/$ROOT" -keep sounds:2 rot:3 "$@"; }                # ROOT: a fresh device when it changes
field() { printf '%s\n' "$1" | sed -n 1p | tr ' ' '\n' | sed -n "s/^$2=//p"; }   # a field of the dump's first line
line() { printf '%s\n' "$1" | sed -n "$2p"; }
heard() { printf '%s\n' "$1" | grep '^heard' | tr '\n' ' '; }
cell() { echo "tap:$((48 + 48 * $2)),$((144 + 48 * $1))"; }                       # the cell at row, column
digit() { echo "tap:$((64 + 88 * (($1 - 1) % 5))),$((626 + 64 * (($1 - 1) / 5)))"; }
ERASE=tap:416,690; NOTES=tap:92,754; UNDO=tap:240,754; HINT=tap:388,754
EASY=tap:240,360; MEDIUM=tap:240,440; DAILY=tap:240,190
LEVELS="tap:448,80 tap:240,232"   # the list button, then "Change level"
# the taps that fill the empty cells of a dump with their solution, leaving the last `skip` of them empty
solve() { printf '%s\n' "$1" | awk -v skip="${2:-0}" 'NR==3{v=$0} NR==4{s=$0} END{n=0; for(i=1;i<=81;i++) if(substr(v,i,1)==".") n++; k=0; for(i=1;i<=81;i++) if(substr(v,i,1)=="."){ if(++k>n-skip) break; r=int((i-1)/9); c=(i-1)%9; d=substr(s,i,1); printf "tap:%d,%d tap:%d,%d ", 48+48*c, 144+48*r, 64+88*((d-1)%5), 626+64*int((d-1)/5) } }'; }
# the first empty cell of a dump with a given in its row, and that given's digit: "row col digit"
clash() { printf '%s\n' "$1" | awk 'NR==2{g=$0} NR==3{v=$0} END{for(i=1;i<=81;i++) if(substr(v,i,1)=="."){ r=int((i-1)/9); for(c=0;c<9;c++){ d=substr(g,r*9+c+1,1); if(d!="."){ print r, (i-1)%9, d; exit } } } }'; }

# the picker, and a puzzle made for a seed: the same one every time, sound, mirrored, Medium by its givens
is "$(m open:sudoku game)" "sudoku screen=levels daily=none easy=none medium=none hard=none expert=none focus=- best=0,0,0,0" "a first start shows the levels"
A=$(m seed:7 open:sudoku $MEDIUM game work game)
is "$(line "$A" 1)" "sudoku slot=medium state=making" "a new game is first being made"
P=$(printf '%s\n' "$A" | sed -n '2,$p')
is "$(field "$P" state) $(field "$P" hints) $(field "$P" notes) $(field "$P" sel)" "play 0 off -" "a new game is in play"
ROOT=b; B=$(m seed:7 open:sudoku $MEDIUM work game)
is "$(printf '%s\n' "$B" | sed -n '2,4p')" "$(printf '%s\n' "$P" | sed -n '2,4p')" "a seed gives one puzzle"
printf '%s\n' "$P" | awk -v left="$(field "$P" left)" 'NR==2{g=$0} NR==3{v=$0} NR==4{s=$0} END{ if(g!=v) exit 1; n=0
  for(i=1;i<=81;i++){ d=substr(g,i,1); if(d!="."){ n++; if(d!=substr(s,i,1)) exit 1 } if((d==".")!=(substr(g,82-i,1)==".")) exit 1 }
  for(u=0;u<9;u++){ split("",a); split("",b); split("",c); for(k=0;k<9;k++){ a[substr(s,u*9+k+1,1)]=1; b[substr(s,k*9+u+1,1)]=1; c[substr(s,(int(u/3)*3+int(k/3))*9+(u%3)*3+k%3+1,1)]=1 }
    na=0; for(x in a) na++; nb=0; for(x in b) nb++; nc=0; for(x in c) nc++; if(na!=9||nb!=9||nc!=9) exit 1 }
  if(n<28||n>34||81-n!=left) exit 1 }' || { echo "sudoku test: the puzzle is sound, mirrored, and Medium by its givens"; exit 1; }
E=$(m seed:7 open:sudoku $LEVELS $EASY work game)
[ "$(field "$E" slot)" = easy ] && [ "$(field "$E" left)" -le 45 ] || { echo "sudoku test: Easy has at least 36 givens: $E"; exit 1; }

# a clash is let in, named by its sound, and undone; a given is not written over
ROOT=c; set -- $(clash "$P"); R=$1; C=$2; D=$3; G0=$(field "$P" left)
O=$(m seed:7 open:sudoku $MEDIUM work heard $(cell $R $C) heard game $(digit $D) heard game $UNDO heard game)
is "$(heard "$O")" "heard= heard= heard=bad heard=tick " "selecting is silent, a clash sounds bad, undo ticks"
is "$(field "$(printf '%s\n' "$O" | sed -n '8,11p')" left)" "$((G0 - 1))" "the clashing digit is on the board all the same"
is "$(printf '%s\n' "$O" | tail -2 | sed -n 1p)" "$(line "$P" 3)" "undo takes it off again"
GR=$(printf '%s\n' "$P" | awk 'NR==2{for(i=1;i<=81;i++) if(substr($0,i,1)!="."){ print int((i-1)/9), (i-1)%9; exit }}')
O=$(m open:sudoku $(cell $GR) $(digit 5) heard $ERASE heard game)
is "$(heard "$O")" "heard=bad heard=bad " "a given is not written over or erased"
is "$(printf '%s\n' "$O" | tail -2 | sed -n 1p)" "$(line "$P" 3)" "and the grid is as it was"

# notes are small digits and not entries; erase ticks; a hint fills the selected cell and is counted
O=$(m open:sudoku $(cell $R $C) $NOTES $(digit 1) $(digit 2) heard game $NOTES $ERASE heard $HINT heard game)
is "$(heard "$O")" "heard=tick tick tick heard=tick tick heard=good " "notes and erase tick, a hint sounds good"
is "$(field "$(line "$O" 2)" notes) $(field "$(line "$O" 2)" left)" "on $G0" "notes are not entries"
H=$(printf '%s\n' "$O" | tail -4)
is "$(field "$H" hints) $(field "$H" left) $(field "$H" sel)" "1 $((G0 - 1)) $R,$C" "the hint filled the selected cell"
is "$(line "$H" 3 | cut -c$((R * 9 + C + 1)))" "$(line "$H" 4 | cut -c$((R * 9 + C + 1)))" "with its solution"

# a digit entered takes itself out of the notes of its row; undo puts the note back, in a later run too
ROOT=n; N=$(m seed:7 open:sudoku $MEDIUM work game)
set -- $(printf '%s\n' "$N" | awk 'NR==3{v=$0} NR==4{s=$0} END{for(r=0;r<9;r++){ a=-1; for(c=0;c<9;c++) if(substr(v,r*9+c+1,1)=="."){ if(a<0) a=c; else { print r, a, c, substr(s,r*9+c+1,1); exit } } } }'); NR_=$1; CA=$2; CB=$3; ND=$4   # two empty cells of a row, and the second one's digit
O=$(m open:sudoku $(cell $NR_ $CA) $NOTES $(digit $ND) game $NOTES $(cell $NR_ $CB) $(digit $ND) game)
is "$(field "$O" marks) $(field "$(printf '%s\n' "$O" | tail -4)" marks)" "1 0" "the entry clears the note beside it"
O=$(m open:sudoku game $UNDO game)
is "$(field "$O" marks) $(field "$(printf '%s\n' "$O" | tail -4)" marks) $(field "$(printf '%s\n' "$O" | tail -4)" left)" "0 1 $(field "$N" left)" "undo, after a restart, puts the note back and takes the digit off"
is "$(field "$(m open:sudoku game)" marks)" "1" "notes are saved"
# Hard and Expert are made too, and a game left while it is being made leaves the one before as it was
is "$(field "$(m seed:31 open:sudoku $LEVELS tap:240,520 work game)" slot) $(field "$(m open:sudoku game)" state)" "hard play" "Hard is made"
is "$(field "$(m seed:32 open:sudoku $LEVELS tap:240,600 work game)" slot) $(field "$(m open:sudoku game)" state)" "expert play" "Expert is made"
H1=$(m open:sudoku game | sed -n '2,4p'); m seed:33 open:sudoku tap:448,80 tap:240,152 swipe:back >/dev/null
is "$(m open:sudoku game | sed -n '2,4p')" "$H1" "a new game left before it is made changes nothing"
ROOT=c

# saved after every move: another run goes straight back into the game; each level keeps its own
N=$(m open:sudoku game)
is "$(printf '%s\n' "$N" | sed -n '2,4p')" "$(printf '%s\n' "$H" | sed -n '2,4p')" "the game is carried to the next run"
is "$(field "$N" state) $(field "$N" hints) $(field "$N" left)" "play 1 $((G0 - 1))" "with its hints and what is left"
is "$(m open:sudoku $LEVELS game | cut -d' ' -f1-5)" "sudoku screen=levels daily=none easy=none medium=play:$((G0 - 1))" "the picker shows it in play"
O=$(m seed:9 open:sudoku $LEVELS $EASY work $HINT $LEVELS game)
has "$O" " easy=play:" "Easy is in play"; has "$O" " medium=play:$((G0 - 1))" "and Medium beside it"
O=$(m open:sudoku $LEVELS $MEDIUM game); is "$(field "$O" slot) $(field "$O" left)" "medium $((G0 - 1))" "Medium opens where it was"

# the buttons alone: Down brings the ring to the first empty cell, OK goes to the keys, Down to the digit, OK places it
N=$(m open:sudoku game); F=$(printf '%s\n' "$N" | awk 'NR==3{print index($0,".")-1}'); FD=$(line "$N" 4 | cut -c$((F + 1)))
K=""; i=1; while [ $i -lt $FD ]; do K="$K key:next"; i=$((i + 1)); done
O=$(m open:sudoku heard key:next game key:select game $K game heard key:select heard game)
is "$(field "$(printf '%s\n' "$O" | sed -n '2,5p')" sel)" "$((F / 9)),$((F % 9))" "Down brings the ring to the first empty cell"
is "$(field "$(printf '%s\n' "$O" | sed -n '6,9p')" focus)" "1" "OK takes the outline to the keys"
is "$(field "$(printf '%s\n' "$O" | sed -n '10,13p')" focus)" "$FD" "Down moves along the keys"
L=$(printf '%s\n' "$O" | tail -4)
is "$(field "$L" focus) $(field "$L" left) $(line "$L" 3 | cut -c$((F + 1)))" "- $((G0 - 2)) $FD" "OK places the digit and returns to the board"
case "$(heard "$O")" in "heard= heard= heard=place "|"heard= heard= heard=good ") ;; *) echo "sudoku test: moving the ring is silent and the entry sounds: $(heard "$O")"; exit 1;; esac
O=$(m open:sudoku key:next game keylong:next keylong:next game keylong:prev game); S0=$(field "$O" sel)
is "$(field "$(printf '%s\n' "$O" | sed -n '5,8p')" sel) $(field "$(printf '%s\n' "$O" | sed -n '9,12p')" sel)" "$((${S0%,*} + 2)),${S0#*,} $((${S0%,*} + 1)),${S0#*,}" "a held Down or Up jumps a row"
is "$(field "$(m open:sudoku key:select key:select key:prev game)" focus)" "-" "Up from 1 goes back to the board"
O=$(m open:sudoku key:select key:select key:next key:next key:next key:next key:next key:next key:next key:next key:next key:next key:next key:next key:next game key:select keylong:next key:next key:select game)
is "$(field "$O" focus)" "menu" "the list button is the last stop of the buttons"
has "$O" "sudoku screen=levels" "and Change level is reached by them"
is "$(field "$(m open:sudoku tap:448,80 keylong:next key:select game)" state)" "making" "New game, by the buttons, makes another puzzle"   # not worked, so nothing is saved over the game

# a full win: right digits sound place or good, the last one wins; the time becomes the best time
N=$(m open:sudoku game)
O=$(m open:sudoku $(solve "$N" 1) heard game $(solve "$N" 0 | awk '{print $(NF-1), $NF}') heard game)
W=$(printf '%s\n' "$O" | grep '^heard' | sed -n 1p)
case "$W" in *bad*|*win*|*lose*|*tick*) echo "sudoku test: right digits sound place or good: $W"; exit 1;; esac
has "$W" "good" "a finished row, column or box sounds good"; has "$W" "place" "a plain entry sounds place"
is "$(printf '%s\n' "$O" | grep '^heard' | sed -n 2p)" "heard=win" "the last digit wins, with that one sound"
S=$(printf '%s\n' "$O" | tail -4)
is "$(field "$S" state) $(field "$S" left) $(field "$S" hints)" "solved 0 1" "the game is solved"
is "$(line "$S" 3)" "$(line "$S" 4)" "the grid is the solution"
[ "$(field "$S" best)" -gt 0 ] && is "$(field "$S" best)" "$(field "$S" secs)" "the time is the best time"
O=$(m open:sudoku game)
has "$O" "screen=levels" "a solved game is over: the next run shows the levels"; has "$O" "medium=solved" "Medium is solved"; has "$O" "best=0,$(field "$S" best),0,0" "and its best time is kept"
is "$(field "$(m seed:11 open:sudoku $MEDIUM game)" state)" "making" "a solved level starts a new game"

# the daily puzzle: the same on every board whatever the seed, and solved for the day
D1=$(m seed:3 open:sudoku $DAILY work game | sed -n '2,4p')
ROOT=d; D2=$(m seed:99 open:sudoku $DAILY work game)
is "$(printf '%s\n' "$D2" | sed -n '2,4p')" "$D1" "the daily puzzle does not depend on the seed"
O=$(m open:sudoku $(solve "$D2" 1) heard $(solve "$D2" 0 | awk '{print $(NF-1), $NF}') heard game $LEVELS game $DAILY game)   # heard keeps only so many sounds, so it is emptied before the last digit
has "$O" "heard=win" "the daily is won"; has "$O" "screen=levels daily=solved" "and stays solved for the day"
is "$(field "$(printf '%s\n' "$O" | tail -4)" state)" "solved" "opening it shows it solved"

# a damaged file is no game, not a crash; lying down, nothing is pressed
ROOT=e; mkdir -p "$T/e/games"; printf 'v1 1 5 0 0\n12345\n' > "$T/e/games/sudoku-hard.sav"; printf 'v1 2 x\n' > "$T/e/games/sudoku.sav"; head -c 300 /dev/urandom > "$T/e/games/sudoku-expert.sav"
has "$(m open:sudoku game)" "hard=none expert=none" "a damaged save is no game"
is "$("$SIM" -root "$T/e" -keep rot:0 open:sudoku tap:240,200 game | cut -d' ' -f1-2)" "sudoku screen=levels" "nothing is pressed lying down"
echo "sudoku: ok"
