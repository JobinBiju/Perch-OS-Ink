#!/bin/sh
# Minesweeper, played in the simulator: a win, a loss, flags and chording, the buttons alone, sounds, and the game
# carried from one run to the next. The mines are read from the `game` dump's last line (mines=<row>,<col> ...), so
# the test digs or avoids them on purpose whatever the seed lays.
# Usage: sh tests/games_mines.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT
is() { [ "$1" = "$2" ] || { echo "mines test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
has() { case "$1" in *"$2"*) ;; *) echo "mines test: $3: no \"$2\" in \"$1\""; exit 1;; esac; }
mkdir -p "$T/root" "$T/root2" "$T/root3"
R="$T/root"; M="$SIM -root $R -keep rot:3 sounds:2"
head1() { head -1 "$1" | sed 's/ secs=[0-9]*//'; }   # the first line without the clock: every command takes simulated time
field() { head -1 "$2" | tr ' ' '\n' | sed -n "s/^$1=//p"; }
# taps (or long presses) on the Small board, worked out from a dump: every safe cell, each followed by `heard`; one
# mine; or an opened number with its mines to flag first and a covered safe neighbour to gain
plan() { awk -v want="$1" '
  NR == 1 { next }
  /^mines=/ { sub("mines=", ""); n = split($0, m, " "); for (i = 1; i <= n; i++) mine[m[i]] = 1; last = m[n]; next }
  { row[rows++] = $0; cols = length($0) }
  function at(verb, r, c) { printf "%s:%d,%d ", verb, 48 + c * 48, 152 + r * 48 }
  END {
    if (want == "mine") { split(last, p, ","); at("tap", p[1], p[2]); exit }
    if (want == "safe") { for (r = 0; r < rows; r++) for (c = 0; c < cols; c++) if (!((r "," c) in mine)) { at("tap", r, c); printf "heard " } exit }
    for (r = 0; r < rows; r++) for (c = 0; c < cols; c++) {   # chord: a number, at least one covered safe cell beside it
      if (substr(row[r], c + 1, 1) !~ /[1-8]/) continue; gain = 0; out = ""
      for (dr = -1; dr <= 1; dr++) for (dc = -1; dc <= 1; dc++) { rr = r + dr; cc = c + dc; if (rr < 0 || cc < 0 || rr >= rows || cc >= cols || substr(row[rr], cc + 1, 1) != "#") continue
        if ((rr "," cc) in mine) out = out sprintf("long:%d,%d ", 48 + cc * 48, 152 + rr * 48); else gain++ }
      if (gain) { printf "%s", out; at("tap", r, c); exit }
    } }' "$2"; }

# nothing saved: the sizes, and a Small board with no mines until the first dig
is "$($M open:mines game)" "mines state=none view=sizes" "the first opening shows the sizes"
$M open:mines tap:240,200 game > "$T/d"
is "$(head1 "$T/d")" "mines size=0 state=new mode=dig flags=10 open=0" "Small is chosen"
is "$(tail -1 "$T/d")" "mines=-" "no mines before the first dig"
# flags before the first dig; then the first dig is safe and opens a space, with one tick however many cells open
$M seed:7 open:mines long:48,152 heard tap:240,344 heard game > "$T/d"
is "$(sed -n 1p "$T/d")" "heard=place" "a long press flags"
is "$(sed -n 2p "$T/d")" "heard=tick" "one sound for a dig"
sed 1,2d "$T/d" > "$T/d1"; is "$(field state "$T/d1")" "play" "the first dig starts the game"
[ "$(field open "$T/d1")" -ge 9 ] || { echo "mines test: the first dig opens a space"; exit 1; }
is "$(tail -1 "$T/d1" | sed 's/mines=//' | tr ' ' '\n' | grep -c '^[345],[345]$' || true)" "0" "no mine on the first cell or around it"
is "$(tail -1 "$T/d1" | tr ' ' '\n' | wc -l | tr -d ' ')" "10" "ten mines are laid"
# a second run continues the same board; the flag from before the dig is still there
$M open:mines game > "$T/d2"; is "$(sed 's/ secs=[0-9]*//' "$T/d2")" "$(sed 's/ secs=[0-9]*//' "$T/d1")" "the game is resumed as it was left"
# taps that do nothing make no sound: an opened empty cell, a flagged cell in Dig mode; Flag mode and a long press both flag
is "$($M open:mines tap:240,344 tap:48,152 heard | tail -1)" "heard=" "a tap that does nothing is silent"
$M open:mines long:48,152 tap:160,80 tap:48,152 heard tap:48,152 tap:60,80 game > "$T/d"
is "$(sed -n 1p "$T/d")" "heard=place tick place" "the switch, and a flag by tap in Flag mode"
sed 1d "$T/d" > "$T/d1"; is "$(head1 "$T/d1" | cut -d' ' -f4,5)" "mode=dig flags=10" "the flag is taken away again and the switch is back on Dig"
# chording: flag a number's mines, tap the number, and its other neighbours open
C=$(plan chord "$T/d1")
[ -n "$C" ] || { echo "mines test: no number to chord on with this seed"; exit 1; }
$M open:mines heard $C heard game > "$T/d"; sed 1,2d "$T/d" > "$T/d2"
[ "$(field open "$T/d2")" -gt "$(field open "$T/d1")" ] || { echo "mines test: a chord opens the other neighbours ($C)"; exit 1; }
has "$(sed -n 2p "$T/d")" "place" "the flags of a chord"; cp "$T/d2" "$T/d1"
# the win: every safe cell dug; the last one makes the only "win", the mines become flags, the best time is kept
$M open:mines heard $(plan safe "$T/d1") game > "$T/d"
is "$(grep -c '^heard=win$' "$T/d")" "1" "one win sound"; is "$(grep -c 'lose\|bad' "$T/d" || true)" "0" "no loss on the way"
grep -v '^heard=' "$T/d" > "$T/d1"
is "$(head1 "$T/d1")" "mines size=0 state=won mode=dig flags=0 open=71" "all safe cells open is a win"
is "$(sed '1d;$d' "$T/d1" | tr -cd 'F' | wc -c | tr -d ' ')" "10" "the mines are flagged at the end"
grep -q '^best [1-9][0-9]* 0 0$' "$R/games/mines.sav" || { echo "mines test: the best time of Small is saved"; exit 1; }
# buttons alone: the outline comes up on New game, OK starts one; Down then lands on the first cell and OK digs it
$M seed:21 open:mines key:next game key:select game key:next game key:select heard game > "$T/d"
has "$(sed -n 1p "$T/d")" "state=won" "the won game is still there in the next run"; has "$(sed -n 1p "$T/d")" "focus=again" "the outline starts on New game"
has "$(grep 'state=new' "$T/d" | head -1)" "focus=0,0" "after New game the outline is on the first cell"
is "$(grep '^heard=' "$T/d")" "heard=tick" "OK digs the focused cell"
awk '/^heard=/ { f = 1; next } f' "$T/d" > "$T/d1"; is "$(field state "$T/d1")" "play" "a game played with the buttons"
# Up from the first cell: the list button, the switch (OK flips it), then the outline is put away; held, Down jumps a row
$M open:mines key:next key:prev game key:prev game key:select game key:prev game keylong:next keylong:next keylong:next game > "$T/d"
is "$(grep '^mines size' "$T/d" | sed 's/.*secs=[0-9]*//' | tr '\n' '|')" " focus=menu| focus=switch| focus=switch|| focus=1,0|" "the stops before the first cell, and a row jumped"
is "$(grep -c 'mode=flag' "$T/d")" "3" "OK on the switch turns it to Flag"
$M open:mines game > "$T/d1"
# the loss: digging a mine; the dump shows the one that was hit and the others
$M open:mines tap:60,80 heard $(plan mine "$T/d1") heard game > "$T/d"
is "$(sed -n 2p "$T/d")" "heard=lose" "a mine makes the losing sound"
sed 1,2d "$T/d" > "$T/d2"; is "$(field state "$T/d2")" "lost" "digging a mine loses"
is "$(sed '1d;$d' "$T/d2" | tr -cd '!' | wc -c | tr -d ' ')$(sed '1d;$d' "$T/d2" | tr -cd '*' | wc -c | tr -d ' ')" "19" "the mine hit and the nine others are shown"
# after the end the board takes no more moves; Change size goes to the sizes
is "$($M open:mines tap:48,152 heard tap:120,720 game | sed 's/ secs=[0-9]*//' | sed -n '1p;2p' | tr '\n' '|')" "heard=|mines size=0 state=lost mode=dig flags=10 open=$(field open "$T/d2") view=sizes|" "Change size"
# a wrong flag beside a number: the chord digs the mine and loses, and the flag is crossed out in the dump
R="$T/root2"; M="$SIM -root $R -keep rot:3 sounds:2"
$M seed:5 open:mines tap:240,200 tap:240,344 game > "$T/d1"
W=$(awk 'NR == 1 { next } /^mines=/ { sub("mines=", ""); n = split($0, m, " "); for (i = 1; i <= n; i++) mine[m[i]] = 1; next } { row[rows++] = $0; cols = length($0) }
  END { for (r = 0; r < rows; r++) for (c = 0; c < cols; c++) { if (substr(row[r], c + 1, 1) != "1") continue; s = ""; k = 0
    for (dr = -1; dr <= 1; dr++) for (dc = -1; dc <= 1; dc++) { rr = r + dr; cc = c + dc; if (rr < 0 || cc < 0 || rr >= rows || cc >= cols || substr(row[rr], cc + 1, 1) != "#") continue
      if (!((rr "," cc) in mine) && s == "") s = sprintf("long:%d,%d", 48 + cc * 48, 152 + rr * 48); k++ }
    if (s != "" && k >= 2) { printf "%s tap:%d,%d", s, 48 + c * 48, 152 + r * 48; exit } } }' "$T/d1")
[ -n "$W" ] || { echo "mines test: no number to put a wrong flag by with this seed"; exit 1; }
$M open:mines heard $W heard game > "$T/d"; is "$(sed -n 2p "$T/d")" "heard=place lose" "a chord on a wrong flag loses"
is "$(sed '1,3d;$d' "$T/d" | tr -cd 'x' | wc -c | tr -d ' ')" "1" "the wrong flag is marked"
# a file written by hand: a Medium game 14 minutes in, with best times; then a damaged one, which is a fresh start that keeps them
{ printf 'mines1 1 1 1 845 -1\n'; awk 'BEGIN { for (i = 0; i < 117; i++) printf "%s", (i < 20 ? "b" : (i == 116 ? "c" : "a")); printf "\n" }'; printf 'best 540 0 77\n'; } > "$R/games/mines.sav"
is "$($M open:mines game | head -1)" "mines size=1 state=play mode=flag flags=20 open=1 secs=845" "a saved game is read"
printf 'mines1 1 1 1 845 -1\nabcabc\nbest 540 0 77\n' > "$R/games/mines.sav"
is "$($M open:mines game)" "mines state=none view=sizes" "a damaged board is no game"
$M open:mines tap:240,536 > /dev/null; grep -q '^best 540 0 77$' "$R/games/mines.sav" || { echo "mines test: the best times outlive a damaged board"; exit 1; }
is "$($M open:mines game | head -1 | sed 's/ secs=[0-9]*//')" "mines size=2 state=new mode=dig flags=40 open=0" "Large is chosen"
printf 'rubbish' > "$R/games/mines.sav"; is "$($M open:mines game)" "mines state=none view=sizes" "rubbish is no game"
# the Large board's end: no room for buttons, so a tap on the board offers the two choices
large() { { printf 'mines1 2 3 0 100 0\n'; awk 'BEGIN { for (i = 0; i < 216; i++) printf "%s", (i < 40 ? "b" : "a"); printf "\n" }'; printf 'best 540 0 77\n'; } > "$R/games/mines.sav"; }
large; is "$($M open:mines game | head -1)" "mines size=2 state=lost mode=dig flags=40 open=0 secs=100" "a lost Large game is read"
is "$($M open:mines tap:240,400 game)" "game=none" "a tap on the finished Large board opens the choices"
is "$($M open:mines tap:240,400 tap:240,232 game | head -1 | sed 's/ secs=[0-9]*//')" "mines size=2 state=new mode=dig flags=40 open=0" "New game from the choices"
large; has "$($M open:mines tap:240,400 tap:240,152 game | head -1)" "state=lost mode=dig flags=40 open=0 secs=100 view=sizes" "Change size from the choices"
large; has "$($M open:mines key:next game key:select key:next key:next key:select game | sed -n '1p;$p' | tr '\n' '|')" "focus=choices" "the choices by the buttons"
# landscape: a message, and touches do nothing
R="$T/root3"; $SIM -root $R -keep rot:3 open:mines tap:240,200 > /dev/null
is "$($SIM -root $R -keep rot:0 open:mines tap:400,240 tap:100,200 game | head -1 | sed 's/ secs=[0-9]*//')" "mines size=0 state=new mode=dig flags=10 open=0" "nothing is played in landscape"
echo "mines: ok"
