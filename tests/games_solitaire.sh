#!/bin/sh
# Solitaire, checked in the simulator: the deal, drawing and Undo, the rules of a move (a made-up table is written
# straight into the saved game, whose format is at the top of src/apps/games_solitaire.h), the buttons, a game
# played to its end, Finish, and a game carried over from one run to the next.
# Usage: sh tests/games_solitaire.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "solitaire test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
has() { case "$1" in *"$2"*) ;; *) echo "solitaire test: $3: \"$2\" is not in \"$1\""; exit 1;; esac; }
mkdir -p "$T/root/games" "$T/same" "$T/other"
M="$SIM -root $T/root -keep rot:0 sounds:1"
G="open:solitaire"
field() { echo "$1" | head -1 | tr ' ' '\n' | grep "^$2=" | cut -d= -f2; }   # one name=value of the first line
row() { echo "$1" | grep "^$2: " | cut -d' ' -f2-; }                          # one pile
# places on the landscape screen
STOCK=tap:62,170; WASTE=tap:146,170; FS=tap:62,290; FH=tap:146,290; UNDO=tap:556,80; NEW=tap:660,80; DEAL=tap:400,400
C1=tap:234,300; C2=tap:318,300; C3=tap:402,300; C4=tap:486,300; C5=tap:570,300; C6=tap:654,300; C7=tap:738,300

# ---- the first opening asks which game, and Deal lays out 52 different cards: columns of 1 to 7 with the last face up
D=$($M seed:7 $G game); is "$(field "$D" state) $(field "$D" view)" "new options" "nothing dealt yet"
D=$($M seed:7 $G $DEAL game)
is "$(echo "$D" | head -1)" "solitaire draw=1 state=play moves=0 secs=0 stock=24 sel=none focus=none view=game finish=0" "a new deal"
is "$(echo "$D" | sed 1d | cut -d' ' -f2- | tr ' ' '\n' | tr -d '#' | grep -c '^[A0-9JQK]*[SHDC]$')" "52" "52 cards on the table"
is "$(echo "$D" | sed 1d | cut -d' ' -f2- | tr ' ' '\n' | tr -d '#' | grep '[SHDC]$' | sort -u | wc -l | tr -d ' ')" "52" "all of them different"
for c in 1 2 3 4 5 6 7; do
  R=$(row "$D" c$c); is "$(echo "$R" | wc -w | tr -d ' ') $(echo "$R" | tr ' ' '\n' | grep -c '^#')" "$c $((c - 1))" "column $c has $c cards, the last face up"
done
# the same seed deals the same cards; another seed does not
is "$($SIM -root $T/same -keep rot:0 seed:7 $G $DEAL game)" "$D" "a seed fixes the deal"
[ "$($SIM -root $T/other -keep rot:0 seed:8 $G $DEAL game)" != "$D" ] || { echo "solitaire test: another seed, another deal"; exit 1; }

# ---- drawing, Undo, and the game kept from one run to the next
TOP=$(row "$D" stock | awk '{print $NF}')
A=$($M $G $STOCK $STOCK heard game)
is "$(echo "$A" | head -1)" "heard=tick tick" "drawing ticks"
is "$(field "$(echo "$A" | sed 1d)" moves) $(field "$(echo "$A" | sed 1d)" stock)" "2 22" "two cards drawn"
is "$(row "$A" waste | awk '{print $1}')" "$TOP" "the top of the stock is drawn first"
B=$($M $G game); is "$(echo "$B" | sed 1d)" "$(echo "$A" | sed 1,2d)" "the game is there again in the next run"
is "$(field "$B" moves)" "2" "and its count of moves"
A=$($M $G $UNDO $UNDO heard $UNDO heard game)
is "$(echo "$A" | head -2 | tr '\n' ' ')" "heard=tick tick heard=bad " "Undo ticks, and is refused when nothing is left to take back"
is "$(echo "$A" | sed 1,3d)" "$(echo "$D" | sed 1d)" "Undo twice gives the deal back"
is "$(field "$(echo "$A" | sed 1,2d)" moves)" "0" "and the count of moves"
# all 24 drawn, the stock takes the waste back in the same order
A=$($M $G $(for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25; do printf '%s ' $STOCK; done) game)
is "$(row "$A" stock)" "$(row "$D" stock)" "the waste turned over is the stock as it was"
is "$(field "$A" moves)" "25" "each draw and the turning over count as moves"

# ---- Draw 3, chosen on the new-game screen
A=$($M $G $NEW tap:590,200 $DEAL $STOCK game)
is "$(field "$A" draw) $(field "$A" stock) $(row "$A" waste | wc -w | tr -d ' ')" "3 21 3" "Draw 3 draws three"
A=$($M $G $NEW tap:770,80 game); is "$(field "$A" view) $(field "$A" moves)" "game 1" "closing the new-game screen keeps the game"

# ---- the rules, on a table written into the saved game
table() { cat > "$T/root/games/solitaire.sav" <<'E'
solitaire 1 draw=1 state=play moves=0 secs=0 counted=0
stock: 2S 3S 4S 6S 7S 9S 10S JS QS KS 2H 3H 4H 5H 7H 8H 10H JH QH KH 2D 3D 4D 5D 6D 8D 9D 10D JD QD
waste: AD 6C 7C 8C 9C 10C JC QC KC AC AH
found: 0 0 0 0
c1: 5S
c2: #2C 9H
c3: 6H
c4: #3C 8S 7D
c5:
c6: #4C KD
c7: #5C AS
hist:
E
}
table
A=$($M $G $C1 $C2 heard game)
is "$(echo "$A" | head -1) $(field "$(echo "$A" | sed 1d)" sel)" "heard=bad c1:1" "a five does not go on a nine: refused, and still taken"
A=$($M $G $C1 $C3 heard game)
is "$(echo "$A" | head -1)|$(row "$A" c1)|$(row "$A" c3)" "heard=place|-|6H 5S" "black five on red six"
A=$($M $G $C4 game); is "$(field "$A" sel)" "c4:2" "a tap takes the whole run"
A=$($M $G $C4 $C4 game); is "$(field "$A" sel)" "c4:1" "a second tap takes one card fewer"
A=$($M $G $C4 $C4 $C4 game); is "$(field "$A" sel)" "none" "a third, none"
A=$($M $G $C4 $C2 heard game)
is "$(echo "$A" | head -1)|$(row "$A" c2)|$(row "$A" c4)" "heard=place|#2C 9H 8S 7D|3C" "a run moves, and the card under it is turned"
A=$($M $G $UNDO game); is "$(row "$A" c2)|$(row "$A" c4)|$(field "$A" moves)" "#2C 9H|#3C 8S 7D|1" "Undo turns it back"
A=$($M $G $C3 $C5 heard tap:300,80 $C6 $C5 heard game)   # a tap beside the piles puts the refused cards back
is "$(echo "$A" | head -2 | tr '\n' ' ')|$(row "$A" c5)|$(row "$A" c6)" "heard=bad heard=place |KD|4C" "only a king goes to an empty column"
A=$($M $G $WASTE $WASTE heard $C7 $FH heard game)
is "$(echo "$A" | head -2 | tr '\n' ' ')|$(row "$A" fH)|$(row "$A" fS)|$(row "$A" c7)" "heard=good heard=good |AH|AS|5C" "aces go up: the waste by a second tap, a column's by any foundation slot"
A=$($M $G $FS $C2 heard $WASTE $FS heard game)
is "$(echo "$A" | head -2 | tr '\n' ' ')|$(row "$A" fS)|$(row "$A" waste | awk '{print $NF}')" "heard=bad heard=bad |AS|AC" "an ace does not come down onto a nine, nor a second ace go up before its turn"

# ---- the buttons alone: draw, then carry the five to the six
table
A=$($M $G key:next game); is "$(field "$A" focus)" "stock" "Down brings the outline to the stock"
A=$($M $G key:prev game); is "$(field "$A" focus)" "menu" "Up, to the list button"
A=$($M $G key:next keylong:next game); is "$(field "$A" focus)" "fS" "held, Down jumps to the foundations"
A=$($M $G key:next keylong:next keylong:next keylong:next game); is "$(field "$A" focus)" "undo" "and on to the columns and the buttons"
K="key:next key:next key:next key:next key:next key:next key:next"   # stock, waste, four foundations, column 1
A=$($M $G key:next key:select heard game)
is "$(echo "$A" | head -1) $(field "$(echo "$A" | sed 1d)" stock)" "heard=tick 29" "OK on the stock draws"
A=$($M $G $UNDO $K key:select game); is "$(field "$A" sel) $(field "$A" focus)" "c1:1 c1" "OK picks the five up"
A=$($M $G $K key:select key:next game); is "$(field "$A" focus)" "c3" "the only stop is the six"
A=$($M $G $K key:select key:next key:next key:select game); is "$(field "$A" sel) $(row "$A" c1)" "none 5S" "OK on its own pile puts it back"
A=$($M $G $K key:select key:next key:select heard game)
is "$(echo "$A" | head -1)|$(row "$A" c1)|$(row "$A" c3)|$(field "$(echo "$A" | sed 1d)" focus)" "heard=place|-|6H 5S|c3" "OK places it"
# column 4's run: the nine takes both cards; nothing takes the seven alone, so that is the only stop besides itself
A=$($M $G $K key:next key:next key:next key:select key:next game); is "$(field "$A" focus) $(field "$A" sel)" "c2 c4:2" "a run is carried whole to where it fits"
A=$($M $G $K key:next key:select heard game); is "$(echo "$A" | head -1) $(field "$(echo "$A" | sed 1d)" sel)" "heard=bad none" "a nine with nowhere to go is not picked up"

# ---- a game played to its end by taps, and the statistics
endgame() { cat > "$T/root/games/solitaire.sav" <<'E'
solitaire 1 draw=1 state=play moves=128 secs=840 counted=0
stock:
waste:
found: 12 12 12 12
c1: KS
c2: KH
c3: KD
c4: KC
c5:
c6:
c7:
hist:
E
}
endgame; rm -f "$T/root/games/solitaire-stats.sav"   # the statistics start again here
A=$($M $G game); is "$(field "$A" finish) $(field "$A" state)" "1 play" "with every card face up and the stock gone, Finish is offered"
A=$($M $G $C1 $FS $C2 $FS $C3 $FS $C4 $FS heard game)
is "$(echo "$A" | head -1)" "heard=good good good win" "the last king wins"
is "$(echo "$A" | sed -n 2p | cut -d' ' -f1-4)" "solitaire draw=1 state=won moves=132" "solved in 132 moves"
is "$(row "$A" fS) $(row "$A" fH) $(row "$A" fD) $(row "$A" fC)" "KS KH KD KC" "four kings on top"
is "$(cut -d' ' -f1-3,5- "$T/root/games/solitaire-stats.sav")" "1 1 1 132 0 0 0 0" "one game played and won with Draw 1"
A=$($M $G game); is "$(field "$A" state) $(field "$A" view)" "won won" "the solved game is still there in the next run"
A=$($M seed:3 $G tap:618,408 game); is "$(field "$A" state) $(field "$A" moves) $(field "$A" stock)" "play 0 24" "New game deals again"
# Finish moves the rest up in one step
endgame
A=$($M $G $STOCK heard game)
is "$(echo "$A" | head -1) $(field "$(echo "$A" | sed 1d)" state) $(field "$(echo "$A" | sed 1d)" moves)" "heard=win won 132" "Finish"
is "$(cut -d' ' -f1-3,5- "$T/root/games/solitaire-stats.sav")" "1 2 2 132 0 0 0 0" "two wins"
endgame
A=$($M $G key:next game); is "$(field "$A" focus)" "finish" "the buttons reach Finish first"
A=$($M $G key:next key:select key:select game); is "$(field "$A" state) $(field "$A" stock)" "play 24" "OK on Finish, then OK on New game"

# ---- portrait plays the same
table
A=$($SIM -root $T/root -keep rot:3 sounds:1 $G tap:48,160 tap:48,300 tap:176,300 heard game)
is "$(echo "$A" | head -1)|$(row "$A" c3)" "heard=tick place|6H 5S" "portrait: a draw and a move"

# ---- a damaged saved game is a fresh one, not a crash
printf 'solitaire 1 draw=3 state=play moves=4 secs=9 counted=1\nstock: AS AS\n' > "$T/root/games/solitaire.sav"
A=$($M $G game); is "$(field "$A" state) $(field "$A" view)" "new options" "a table without its 52 cards is thrown away"
printf '\377\376 nonsense' > "$T/root/games/solitaire.sav"
A=$($M $G game); is "$(field "$A" state)" "new" "so is nonsense"
echo "solitaire: ok"
