#!/bin/sh
# Articles, checked in the simulator against the stand-in Worker (-cloud: <dir>/articles holds index.json, the
# sources followed, <id>.json a source's posts, and <id>/<post>.txt and .img, a post's text and pictures).
# Usage: sh tests/articles.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "articles test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
A=0a1b2c3d4e; B=1122334455
mkdir -p "$T/root" "$T/card" "$T/cloud/articles/$A" "$T/cloud/articles/$B"
M="$SIM -root $T/root -card $T/card -keep -cloud $T/cloud"
post() { printf '{"p":"%s","title":"%s","by":"A Writer","date":%s,"words":%s,"pics":%s,"gate":%s}' "$1" "$2" "$3" "$4" "$5" "$6"; }
text() { printf '\002%s\nA Writer \302\267 The Paper\n\001%s\nThe first paragraph of the post, long enough to wrap onto a second line of the page.\n\005A quoted paragraph, set in from the body.\n\006\342\200\242 A list item.\n* * *\n\001A second part\nIts last paragraph.\n' "$1" "$1"; }
printf '{"items":[{"id":"%s","kind":"substack","title":"The Paper","url":"https://paper.example","fav":1,"t":1795300000},{"id":"%s","kind":"feed","title":"Another Feed","url":"https://feed.example/rss","fav":0,"t":1795300001}]}' $A $B > "$T/cloud/articles/index.json"
printf '{"items":[%s,%s,%s,%s,%s]}' "$(post 105 'Post five' 1795390005 900 0 0)" "$(post 104 'Post four, for subscribers' 1795390004 700 0 1)" "$(post 103 'Post three' 1795390003 2300 1 0)" "$(post 102 'Post two' 1795390002 500 0 0)" "$(post 101 'Post one' 1795390001 400 0 0)" > "$T/cloud/articles/$A.json"
printf '{"items":[%s]}' "$(post f00000000b1 'A feed item' 1795380000 300 0 0)" > "$T/cloud/articles/$B.json"
for p in 101 102 103 105; do text "Post $p" > "$T/cloud/articles/$A/$p.txt"; done; text "A feed item" > "$T/cloud/articles/$B/f00000000b1.txt"
printf 'PI\001\002\000\000\000\000' > "$T/cloud/articles/$A/103.img"
# a favourite brings its three newest open posts by themselves; the gated one is listed and not fetched; another source brings none
is "$($M articlescheck articles)" "The Paper*|105:here:new 104:gate 103:here:new 102:here:new 101:-
Another Feed|f00000000b1:-" "a favourite's newest posts come by themselves"
D="$T/card/articles/$A"
[ -s "$D/art-105.txt" ] && [ -s "$D/art-103.img" ] && [ ! -e "$D/art-105.img" ] && [ ! -e "$D/art-104.txt" ] && [ ! -e "$D/art-101.txt" ] || { echo "articles test: the posts and the one pack are on the card, and nothing else"; exit 1; }
grep -q "/post/104/" "$T/cloud/articles/fetched.log" && { echo "articles test: a gated post is never asked for"; exit 1; }
# asked for, a post is fetched; kept, it stays when the service stops listing it, and the others go
is "$($M articlesask:101 articles | head -1)" "The Paper*|105:here:new 104:gate 103:here:new 102:here:new 101:here:new" "a post asked for is fetched"
$M articleskeep:102 >/dev/null
printf '{"items":[%s,%s]}' "$(post 106 'Post six' 1795390006 800 0 0)" "$(post 105 'Post five' 1795390005 900 0 0)" > "$T/cloud/articles/$A.json"; text "Post 106" > "$T/cloud/articles/$A/106.txt"
is "$($M articlesrecheck articles | head -1)" "The Paper*|106:here:new 105:here:new 102:here:kept:new" "a kept post outlives the feed; the others leave the device"
[ ! -e "$D/art-103.txt" ] && [ ! -e "$D/art-103.img" ] && [ -s "$D/art-102.txt" ] || { echo "articles test: dropped posts leave the card, the kept one stays"; exit 1; }
# a post opens in the reader, and its place makes it read
$M rot:3 open:articles tap:240,300 tap:240,180 >/dev/null
is "$($M articles | head -1)" "The Paper*|106:here:18 105:here:new 102:here:kept:new" "an opened post has a place"
$M rot:3 open:articles tap:240,300 tap:240,180 tap:400,400 >/dev/null
is "$($M articles | head -1)" "The Paper*|106:here:100 105:here:new 102:here:kept:new" "a post turned to its last page is read"
# unfollowed: gone with everything in it
printf '{"items":[{"id":"%s","del":1,"t":1795400000},{"id":"%s","kind":"feed","title":"Another Feed","fav":0,"t":1795300001}]}' $A $B > "$T/cloud/articles/index.json"
is "$($M articlescheck articles)" "Another Feed|f00000000b1:-" "an unfollowed source leaves the list"
[ ! -e "$D" ] || { echo "articles test: an unfollowed source leaves the card"; exit 1; }
# with no card the posts are kept in the flash storage
rm -rf "$T/card"; M2="$SIM -root $T/root -keep -cloud $T/cloud"
$M2 articlescheck articlesask:f00000000b1 >/dev/null; [ -s "$T/root/articles/$B/art-f00000000b1.txt" ] || { echo "articles test: with no card, a post is kept in the flash storage"; exit 1; }
echo "articles: ok"
