#!/bin/sh
# Articles, checked in the simulator against the stand-in Worker (-cloud: <dir>/articles holds index.json, the
# sources followed, <id>.json a source's posts, and <id>/<post>.txt and .img, a post's text and pictures).
# The screens are driven upright (rot:3). Hub: tabs Reading list 120,80 and Following 300,80; first publication card
# 240,208; the order 400,152. A list of posts: four cards 132 px apart from y 188, a card's "more" button at 416, card + 92.
# The sheet over a list (three rows): 240,604 / 676 / 748. The hub is kept on Following unless a test says otherwise.
# Usage: sh tests/articles.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "articles test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
A=0a1b2c3d4e; B=1122334455
mkdir -p "$T/root" "$T/card" "$T/cloud/articles/$A" "$T/cloud/articles/$B" "$T/cloud/reading"
M="$SIM -root $T/root -card $T/card -keep -cloud $T/cloud"
rows() { sed 's/.* \(rows=.*;\) page=.*/\1/'; }
first() { sed -n '1s/ 104:.*//p'; }
cfg() { grep "^$1 " "$T/root/perch.cfg" | cut -d' ' -f2-; }
post() { printf '{"p":"%s","title":"%s","by":"A Writer","date":%s,"words":%s,"pics":%s,"gate":%s}' "$1" "$2" "$3" "$4" "$5" "$6"; }
text() { printf '\002%s\nA Writer \302\267 The Paper\n\001%s\nThe first paragraph of the post, long enough to wrap onto a second line of the page.\n\005A quoted paragraph, set in from the body.\n\006\342\200\242 A list item.\n* * *\n\001A second part\nIts last paragraph.\n' "$1" "$1"; }
printf '{"items":[{"id":"%s","kind":"substack","title":"The Paper","url":"https://paper.example","fav":1,"t":1795300000},{"id":"%s","kind":"feed","title":"Another Feed","url":"https://feed.example/rss","fav":0,"t":1795300001}]}' $A $B > "$T/cloud/articles/index.json"
printf '{"items":[%s,%s,%s,%s,%s]}' "$(post 105 'Post five' 1795390005 900 0 0 | sed 's/"by"/"sub":"What the fifth post is about","by"/')" "$(post 104 'Post four, for subscribers' 1795390004 700 0 1)" "$(post 103 'Post three' 1795390003 2300 1 0)" "$(post 102 'Post two' 1795390002 500 0 0)" "$(post 101 'Post one' 1795390001 400 0 0)" > "$T/cloud/articles/$A.json"
printf '{"items":[%s]}' "$(post f00000000b1 'A feed item' 1795380000 300 0 0)" > "$T/cloud/articles/$B.json"
for p in 101 102 103 105; do text "Post $p" > "$T/cloud/articles/$A/$p.txt"; done; text "A feed item" > "$T/cloud/articles/$B/f00000000b1.txt"
# this one's last page of words is nearly full at the default 24 px, so its end card has a page to itself
LONG="One sentence of the last part, written out at some length so that it fills a line and runs on to the next."; printf '%s %s %s %s\n' "$LONG" "$LONG" "$LONG" "$LONG" >> "$T/cloud/articles/$B/f00000000b1.txt"
printf 'PI\001\002\000\000\000\000' > "$T/cloud/articles/$A/103.img"
{ printf 'PG\010\000\060\000\060\000'; head -c 2304 /dev/zero | tr '\000' '\200'; } > "$T/cloud/articles/$A/logo.av"   # The Paper has a picture; Another Feed has none
# a favourite brings its three newest open posts by themselves; the gated one is listed and not fetched; another source brings none
is "$($M articlescheck articles)" "The Paper*|105:here:new 104:gate 103:here:new 102:here:new 101:-
Another Feed|f00000000b1:-" "a favourite's newest posts come by themselves"
D="$T/card/articles/$A"; echo "arttab 1" >> "$T/root/perch.cfg"
[ -s "$D/art-105.txt" ] && [ -s "$D/art-103.img" ] && [ ! -e "$D/art-105.img" ] && [ ! -e "$D/art-104.txt" ] && [ ! -e "$D/art-101.txt" ] || { echo "articles test: the posts and the one pack are on the card, and nothing else"; exit 1; }
[ -s "$D/logo.av" ] && [ -e "$T/card/articles/$B/logo.no" ] || { echo "articles test: a publication's picture comes once, and one without is not asked again"; exit 1; }
sed -i.bak 's/"title":"Another Feed",/"title":"Another Feed","lv":2,/' "$T/cloud/articles/index.json"; { printf 'PG\010\000\060\000\060\000'; head -c 2304 /dev/zero; } > "$T/cloud/articles/$B/logo.av"
$M articlesrecheck >/dev/null; [ -s "$T/card/articles/$B/logo.av" ] && [ ! -e "$T/card/articles/$B/logo.no" ] || { echo "articles test: a changed picture (lv) is fetched again"; exit 1; }
mv "$T/cloud/articles/index.json.bak" "$T/cloud/articles/index.json"; rm "$T/cloud/articles/$B/logo.av"
grep -q "/post/104/" "$T/cloud/articles/fetched.log" && { echo "articles test: a gated post is never asked for"; exit 1; }
# a subtitle is kept on a line of its own, so the first firmware still reads a post's line to its title
is "$(grep -c '^po ' "$D/source") $(grep '^ps ' "$D/source") $(grep '^po 105 ' "$D/source" | cut -f3)" "5 ps 105	What the fifth post is about Post five" "a subtitle is stored beside the posts"
# the hub: how fresh the list is; offline it says so, with the age
is "$($M articleshub)" "tab=following|status=Updated just now|sort=Recent" "the hub's tab, line and order"
sed -i.bak -e 's/^artlisted .*/artlisted 1795392800/' "$T/root/perch.cfg"; echo "wifion 0" >> "$T/root/perch.cfg"
is "$($M articleshub | cut -d'|' -f2)" "status=(offline) Offline · updated 2 h ago" "offline, the hub says how old the list is"
mv "$T/root/perch.cfg.bak" "$T/root/perch.cfg"
# the reading list is empty; its tab says what fills it
is "$($M rot:3 open:articles tap:120,80 articleshub)" "tab=reading|status=|sort=-" "an empty reading list"
echo "arttab 1" >> "$T/root/perch.cfg"
# the sheet, by touch: add to the reading list, take it off, remove the download (it does not come back by itself), download
P="rot:3 open:articles tap:240,208"; MORE="$P tap:416,280"
is "$($M $MORE articlesscreen)" "screen=posts sheet=105 focus=-1 rows=Open;Add to Reading list;Remove download:size; page=1/2 focus=-1" "a post's button opens its sheet"
is "$($M $MORE tap:240,676 articlesscreen | rows)" "rows=Open;Remove from Reading list;Remove download:size;" "Add to Reading list, and the sheet stays to say so"
is "$($M articles | first)" "The Paper*|105:here:kept:new" "the sheet keeps a post"
is "$($M readinglist)" "105:The Paper" "a kept post is on the reading list"
grep -qx '105 {"src":"'$A'"}' "$T/cloud/reading/put.log" || { echo "articles test: a kept post is put on the service's reading list, naming its source"; exit 1; }
is "$($M $MORE tap:240,676 articles | first)" "The Paper*|105:here:new" "the sheet stops keeping it"
is "$($M $MORE tap:240,748 articlesscreen articles | head -2 | sed 's/ focus=.*//; s/ 104:.*//' | tr '\n' ' ')" "screen=posts page=1/2 The Paper*|105:- " "Remove download takes it off the device and closes the sheet"
[ ! -e "$D/art-105.txt" ] || { echo "articles test: a removed download leaves the card"; exit 1; }
is "$($M articlesrecheck articles | first)" "The Paper*|105:-" "a removed download does not come back by itself"
is "$($M $MORE articlesscreen | rows)" "rows=Download;Add to Reading list;" "a post that is not here offers Download"
is "$($M $MORE tap:240,676 articles | first)" "The Paper*|105:here:new" "Download fetches it"
# the same with the buttons alone: hold Down for the outline, Down to the publication, OK; Down to the post, Down to its button, OK
K="rot:3 open:articles keylong:next key:select keylong:next key:next key:select"
is "$($M $K articlesscreen)" "screen=posts sheet=105 focus=0 rows=Open;Add to Reading list;Remove download:size; page=1/2 focus=1" "the buttons reach the sheet"
is "$($M $K key:next key:select articles | first)" "The Paper*|105:here:kept:new" "Down and OK in the sheet keep the post"
is "$($M $K key:next key:select key:next key:next key:select articlesscreen articles | head -2 | sed 's/ focus=.*//; s/ 104:.*//' | tr '\n' ' ')" "screen=posts page=1/2 The Paper*|105:here:new " "OK again stops keeping, and the close button is the last stop"
# a post for subscribers opens the explanation, and Select goes back to the list
is "$($M $P tap:240,360 articlesscreen key:select articlesscreen | tr '\n' ' ')" "screen=gated screen=posts page=1/2 focus=-1 " "a locked post explains itself"
# asked for, a post is fetched; kept, it stays when the service stops listing it, and the others go
is "$($M articlesask:101 articles | head -1)" "The Paper*|105:here:new 104:gate 103:here:new 102:here:new 101:here:new" "a post asked for is fetched"
# converted again by the service ("v" in its list), a post already here is fetched again, in the same file, so its place
# is kept; its pictures and writer come again with it
cp "$T/cloud/articles/$A.json" "$T/a.json"; text "Post 102, converted again" > "$T/cloud/articles/$A/102.txt"
sed -i.bak 's/{"p":"102"/{"v":1,"p":"102"/' "$T/cloud/articles/$A.json"
is "$($M articlesrecheck articles | head -1)" "The Paper*|105:here:new 104:gate 103:here:new 102:here:new 101:here:new" "a post converted again is still here"
grep -q "converted again" "$D/art-102.txt" || { echo "articles test: a post converted again is fetched again"; exit 1; }
grep -q '^pv 102 1 1$' "$D/source" || { echo "articles test: the conversion fetched is remembered"; exit 1; }
N1=$(grep -c "/post/102/text" "$T/cloud/articles/fetched.log"); $M articlesrecheck >/dev/null
[ "$(grep -c "/post/102/text" "$T/cloud/articles/fetched.log")" = "$N1" ] || { echo "articles test: a post is fetched again once per conversion"; exit 1; }
mv "$T/a.json" "$T/cloud/articles/$A.json"; rm -f "$T/cloud/articles/$A.json.bak"; text "Post 102" > "$T/cloud/articles/$A/102.txt"
$M articlesrecheck >/dev/null   # back as it was: its list without a "v" is another conversion, so the first words come again
grep -q "converted again" "$D/art-102.txt" && { echo "articles test: back to the first conversion"; exit 1; }
$M articleskeep:102 >/dev/null
printf '{"items":[%s,%s]}' "$(post 106 'Post six' 1795390006 800 0 0)" "$(post 105 'Post five' 1795390005 900 0 0 | sed 's/"by"/"sub":"What the fifth post is about","by"/')" > "$T/cloud/articles/$A.json"; text "Post 106" > "$T/cloud/articles/$A/106.txt"
is "$($M articlesrecheck articles | head -1)" "The Paper*|106:here:new 105:here:new 102:here:kept:new" "a kept post outlives the feed; the others leave the device"
[ ! -e "$D/art-103.txt" ] && [ ! -e "$D/art-103.img" ] && [ -s "$D/art-102.txt" ] || { echo "articles test: dropped posts leave the card, the kept one stays"; exit 1; }
# a post opens in the reader, and its place makes it read
$M rot:3 open:articles tap:240,208 tap:240,220 >/dev/null
is "$($M articles | head -1)" "The Paper*|106:here:18 105:here:new 102:here:kept:new" "an opened post has a place"
$M rot:3 open:articles tap:240,208 tap:240,220 tap:400,400 >/dev/null
is "$($M articles | head -1)" "The Paper*|106:here:100 105:here:new 102:here:kept:new" "a post turned to its last page is read"
# the reader sets a post's head from the list: the publication, the subtitle, who and when; Home's card knows it is a post
is "$($M $P tap:240,360 article last | tr '\n' ' ')" "pub=The Paper|sub=What the fifth post is about|by=A Writer|when=NOV 22, 2026 · 4 MIN|next=Post two|kept=0 last=2|Post 105|The Paper|18 " "a post's head, and the continue card's kind"
# its last page ends with the card: Back to list (Down three times, OK), Keep (Down twice, OK), Read next (a tap)
END="$P tap:240,360 swipe:left"   # a swipe turns to the last page, and does nothing more when the post opens on it
is "$($M $END key:next key:next key:next key:select articlesscreen)" "screen=posts page=1/1 focus=-1" "Back to list, with the buttons"
is "$($M $END tap:348,540 articlesscreen)" "screen=posts page=1/1 focus=-1" "Back to list, by touch"
is "$($M $END key:next key:next key:select article | cut -d'|' -f6)" "kept=1" "Keep on the end card"
is "$($M $END tap:132,540 article | cut -d'|' -f6)" "kept=0" "and Stop keeping"
is "$($M $END tap:240,460 last articlesscreen | tr '\n' ' ')" "last=2|Post 102|The Paper|18 screen=page " "Read next opens the next unread post of the publication"
is "$($M articles | head -1)" "The Paper*|106:here:100 105:here:100 102:here:kept:18" "the post left for the next one is read"
# Home's card opens the post again, and from there Back to list is its publication's posts
is "$($M rot:3 tap:240,476 article | cut -d'|' -f1)" "pub=The Paper" "Home's continue card opens the post"
is "$($M rot:3 tap:240,476 swipe:left key:next key:next key:select articlesscreen swipe:back articlesscreen | tr '\n' ' ')" "screen=posts page=1/1 focus=-1 screen=hub page=1/1 focus=-1 " "Back to list after Home's card"
# Settings > Articles (second page of Settings, sixth row). Remove read posts: the read ones that are not kept go, and stay gone
SET="rot:3 open:settings swipe:up tap:240,552"
is "$($M $SET articlesscreen)" "screen=settings" "Settings has an Articles row"
is "$($M $SET tap:240,692 articles | head -1)" "The Paper*|106:- 105:- 102:here:kept:100" "Remove read posts takes the read ones that are not kept"
[ ! -e "$D/art-106.txt" ] && [ ! -e "$D/art-105.txt" ] && [ -s "$D/art-102.txt" ] || { echo "articles test: read posts leave the card, the kept one stays"; exit 1; }
# how many of a favourite's newest come by themselves: Off brings none, and 3 then asks for those within it
is "$($M $SET tap:402,192 >/dev/null; cfg artnew)" "3" "Off is kept in the settings"
printf '{"items":[%s,%s,%s,%s]}' "$(post 108 'Post eight' 1795390008 800 0 0)" "$(post 107 'Post seven' 1795390007 800 0 0)" "$(post 106 'Post six' 1795390006 800 0 0)" "$(post 105 'Post five' 1795390005 900 0 0)" > "$T/cloud/articles/$A.json"; text "Post 107" > "$T/cloud/articles/$A/107.txt"; text "Post 108" > "$T/cloud/articles/$A/108.txt"
is "$($M articlesrecheck articles | head -1)" "The Paper*|108:- 107:- 106:- 105:- 102:here:kept:100" "with Off, nothing comes by itself"
is "$($M $SET tap:78,192 articles | head -1)" "The Paper*|108:here:new 107:here:new 106:- 105:- 102:here:kept:100" "back to 3, the newest come; the ones removed stay away"
is "$(cfg artnew)" "0" "and 3 is kept in the settings"
# unfollowed: gone with everything in it
printf '{"items":[{"id":"%s","del":1,"t":1795400000},{"id":"%s","kind":"feed","title":"Another Feed","fav":0,"t":1795300001}]}' $A $B > "$T/cloud/articles/index.json"
is "$($M articlescheck articles)" "Another Feed|f00000000b1:-" "an unfollowed source leaves the list"
[ ! -e "$D" ] || { echo "articles test: an unfollowed source leaves the card"; exit 1; }
# with no card the posts are kept in the flash storage
rm -rf "$T/card"; M2="$SIM -root $T/root -keep -cloud $T/cloud"
$M2 articlescheck articlesask:f00000000b1 >/dev/null; [ -s "$T/root/articles/$B/art-f00000000b1.txt" ] || { echo "articles test: with no card, a post is kept in the flash storage"; exit 1; }
# a post whose end card is on a page of its own is read at its last words, the page before
# up and down turn an article's pages too, as left and right do (no -keep: each run starts on its first page)
M3="$SIM -root $T/root -cloud $T/cloud rot:3 open:articles tap:240,208 tap:240,220"
is "$($M3 swipe:up book | cut -d' ' -f1,2)" "$($M3 swipe:left book | cut -d' ' -f1,2)" "a swipe up turns an article's page"
is "$($M3 swipe:up swipe:up swipe:down book | cut -d' ' -f1,2)" "$($M3 swipe:left swipe:left swipe:right book | cut -d' ' -f1,2)" "and a swipe down turns back"
[ "$($M3 book | cut -d' ' -f1,2)" != "$($M3 swipe:up book | cut -d' ' -f1,2)" ] || { echo "articles test: a swipe up moves the page"; exit 1; }
is "$($M2 rot:3 open:articles tap:240,208 tap:240,220 swipe:left book | cut -d' ' -f1,2,6)" "ch=1 page=1/2 pct=100" "the last words are the end, whatever page the card is on"
# a post that opens with its subtitle in italics, which the head already shows: the head says it once. Soft hyphens
# and a subtitle cut short by the service still match; a different opening line is kept.
S="$T/sb"; mkdir -p "$S/root" "$S/cloud/articles/$A"; MS="$SIM -root $S/root -keep -cloud $S/cloud"
printf '{"items":[{"id":"%s","kind":"substack","title":"The Paper","url":"https://paper.example","fav":0,"t":1795300000}]}' $A > "$S/cloud/articles/index.json"
sp() { post "$1" "$2" 1795390001 900 0 0 | sed "s/\"by\"/\"sub\":\"$3\",\"by\"/"; }
printf '{"items":[%s,%s,%s]}' "$(sp 201 'Same' 'Why the role grows so fast in tech')" "$(sp 202 'Cut' 'Why the role grows so fast in tech today, and what the people in it do all day long…')" "$(sp 203 'Other' 'Something else entirely')" > "$S/cloud/articles/$A.json"
st() { printf '\002%s\nA Writer \302\267 The Paper\n\001%s\n\003%b\003\nThe body begins here.\n' "$1" "$1" "$2"; }
st Same 'Why the role grows so fast in te\302\255ch' > "$S/cloud/articles/$A/201.txt"
st Cut 'Why the role grows so fast in tech today, and what the people in it do all day long, every day of the week.' > "$S/cloud/articles/$A/202.txt"
st Other 'Why the role grows so fast in tech' > "$S/cloud/articles/$A/203.txt"
$MS articlescheck articlesask:201 articlesask:202 articlesask:203 >/dev/null
is "$($MS bookopen:$S/root/articles/$A/art-201.txt)" "first=The body begins here." "an opening line that only says the subtitle again is left out"
is "$($MS bookopen:$S/root/articles/$A/art-202.txt)" "first=The body begins here." "and when the service cut the subtitle short"
is "$($MS bookopen:$S/root/articles/$A/art-203.txt | cut -c1-30)" "first=Why the role grows so fa" "an opening line that is not the subtitle stays"
# "check now", the button at the end of the title: the lists are asked for again whatever their age, and the line
# under the title says how it went. net:0 holds the stand-in service; SHOTS=<dir> keeps the pictures.
R="$T/rf"; mkdir -p "$R/root" "$R/card" "$R/cloud/articles/$A"
N="$SIM -root $R/root -card $R/card -keep -cloud $R/cloud rot:3"
printf '{"items":[{"id":"%s","kind":"substack","title":"The Paper","url":"https://paper.example","fav":0,"t":1795300000}]}' $A > "$R/cloud/articles/index.json"
printf '{"items":[%s]}' "$(post 101 'Post one' 1795390001 900 0 0)" > "$R/cloud/articles/$A.json"
$N articlescheck >/dev/null
printf '{"items":[%s,%s,%s]}' "$(post 103 'Post three' 1795390003 900 0 0)" "$(post 102 'Post two' 1795390002 900 0 0)" "$(post 101 'Post one' 1795390001 900 0 0)" > "$R/cloud/articles/$A.json"
O=$($N net:0 open:articles shot:$R/a-rest.png tap:428,80 said shot:$R/a-checking.png net:1 work:1 said shot:$R/a-new.png tap:428,80 work:1 said ms:4100 work:1 said | tr '\n' ' ')
is "$O" "said=Checking… said=2 new posts* said=Up to date said=- " "the hub's check: checking, what is new, nothing new, then at rest"
printf '{"items":[%s,%s,%s,%s]}' "$(post 104 'Post four' 1795390004 900 0 0)" "$(post 103 'Post three' 1795390003 900 0 0)" "$(post 102 'Post two' 1795390002 900 0 0)" "$(post 101 'Post one' 1795390001 900 0 0)" > "$R/cloud/articles/$A.json"
O=$($N net:0 open:articles tap:240,208 tap:428,80 said shot:$R/a-posts-checking.png net:1 work:1 said shot:$R/a-posts-new.png | tr '\n' ' ')
is "$O" "said=Checking… said=1 new post* " "a publication's own check lists its new post"
O=$($N net:0 open:articles keylong:prev shot:$R/a-focus.png key:select said | tr '\n' ' '); is "$O" "said=Checking… " "the button is the last stop of the page, and OK presses it"
touch "$R/cloud/down"
is "$($N net:0 open:articles tap:428,80 net:1 work:1 said)" "said=Couldn't check" "a check the service refuses says so"
rm "$R/cloud/down"
# a request with no answer at all is asked again once: one lost answer goes unnoticed; two say so, and the list keeps
# the time it last came, not the time it was asked for
printf '{"items":[%s,%s,%s,%s,%s]}' "$(post 105 'Post five' 1795390005 900 0 0)" "$(post 104 'Post four' 1795390004 900 0 0)" "$(post 103 'Post three' 1795390003 900 0 0)" "$(post 102 'Post two' 1795390002 900 0 0)" "$(post 101 'Post one' 1795390001 900 0 0)" > "$R/cloud/articles/$A.json"
echo 1 > "$R/cloud/drop"
is "$($N net:0 open:articles tap:240,208 tap:428,80 net:1 work:1 said)" "said=1 new post*" "one request without an answer is asked again"
printf '{"items":[%s]}' "$(post 106 'Post six' 1795390006 900 0 0)" > "$R/cloud/articles/$A.json"; echo 2 > "$R/cloud/drop"
O=$($N net:0 open:articles tap:240,208 ms:1200000 tap:428,80 net:1 work:1 said articlesage | tr '\n' ' ')
is "$O" "said=Couldn't check The Paper|Updated 20 min ago " "two without an answer say so, and the list's age stays"
rm "$R/cloud/drop"
# one source that fails does not spoil the check: the others' posts come, the check says what is new, and the failed
# one says so on its own row. A 404 means it is gone from its site, which is not a failed check at all. Only when every
# list of posts fails does the check say it could not
printf '{"items":[{"id":"%s","kind":"substack","title":"The Paper","fav":0,"t":1795300000},{"id":"%s","kind":"substack","title":"Renamed","fav":0,"t":1795300001}]}' $A $B > "$R/cloud/articles/index.json"
printf '{"items":[%s]}' "$(post 107 'Post seven' 1795390007 900 0 0)" > "$R/cloud/articles/$A.json"; echo 500 > "$R/cloud/articles/$B.down"
is "$($N net:0 open:articles tap:428,80 net:1 work:1 said articles | tr '\n' ' ')" "said=1 new post* Renamed (failed)| The Paper|107:- " "one source failing leaves the check to the others, and its row says so"
echo 404 > "$R/cloud/articles/$B.down"
is "$($N net:0 open:articles tap:428,80 net:1 work:1 said articles | tr '\n' ' ')" "said=Up to date Renamed (gone)| The Paper|107:- " "one gone from its site is not a failed check"
is "$($N articles | head -1)" "Renamed (gone)|" "gone is kept across a restart"
is "$($N net:0 open:articles tap:428,80 tap:240,300 tap:428,80 net:1 work:1 said)" "said=No longer at its address" "its own check says it is gone"
echo 500 > "$R/cloud/articles/$B.down"
is "$($N net:0 open:articles tap:428,80 tap:240,300 tap:428,80 net:1 work:1 said)" "said=Couldn't check" "its own check failing says so, whatever the others did"
echo 500 > "$R/cloud/articles/$A.down"; echo 500 > "$R/cloud/articles/$B.down"
is "$($N net:0 open:articles tap:428,80 net:1 work:1 said)" "said=Couldn't check" "every source failing is a failed check"
rm "$R/cloud/articles/$A.down"; printf '{"items":[]}' > "$R/cloud/articles/$B.json"; rm "$R/cloud/articles/$B.down"
is "$($N net:0 open:articles tap:428,80 net:1 work:1 said articles | head -2 | tr '\n' ' ')" "said=Up to date Renamed| " "a source that answers again loses its mark" 
printf '{"items":[{"id":"%s","kind":"substack","title":"The Paper","fav":0,"t":1795300000}]}' $A > "$R/cloud/articles/index.json"
# a download that gets no answer, or a 5xx, is asked again on a later pass and never counts against the post; one the
# service refuses three times gives up ("Couldn't download"), and Check now tries it again
printf '{"items":[%s]}' "$(post 108 'Post eight' 1795390008 900 0 0)" > "$R/cloud/articles/$A.json"; text "Post 108" > "$R/cloud/articles/$A/108.txt"
flags() { grep "^po 108 " "$R/card/articles/$A/source" | cut -f1 | cut -d' ' -f7; }
echo -11 > "$R/cloud/fetch-down"; $N articlesrecheck articlesask:108 >/dev/null; is "$(flags)" "1" "no answer leaves the post wanted, not failed"
echo 503 > "$R/cloud/fetch-down"; $N articlescheck >/dev/null; is "$(flags)" "1" "a 5xx leaves the post wanted, not failed"
echo 403 > "$R/cloud/fetch-down"; $N articlescheck >/dev/null; is "$(flags)" "3" "refused three times, it gives up"
rm "$R/cloud/fetch-down"; $N articlescheck >/dev/null; is "$(flags)" "3" "given up, it is not asked again by itself"
is "$($N net:0 open:articles tap:428,80 net:1 work:1 said articles | tr '\n' ' ')" "said=Up to date The Paper|108:here:new " "Check now tries it again"
$SIM -root $R/root -card $R/card -keep -cloud $R/cloud net:0 open:articles tap:748,80 shot:$R/a-land-checking.png >/dev/null
echo "wifion 0" >> "$R/root/perch.cfg"; is "$($N open:articles tap:428,80 said)" "said=No Wi-Fi" "with the radio off there is nothing to wait for"
[ -z "$SHOTS" ] || cp "$R"/a-*.png "$SHOTS/"
# the hub's order: favourites first in every one; by newest post, or by title; chosen from a sheet and kept
R="$T/so"; C=aabbccddee; mkdir -p "$R/root" "$R/card" "$R/cloud/articles"
N="$SIM -root $R/root -card $R/card -keep -cloud $R/cloud rot:3"
printf '{"items":[{"id":"%s","kind":"feed","title":"Beta","fav":0,"t":1},{"id":"%s","kind":"feed","title":"Alpha","fav":0,"t":2},{"id":"%s","kind":"feed","title":"Gamma","fav":1,"t":3}]}' $A $B $C > "$R/cloud/articles/index.json"
printf '{"items":[%s]}' "$(post 301 'Newest' 1795390300 900 0 1)" > "$R/cloud/articles/$A.json"
printf '{"items":[%s]}' "$(post 101 'Older' 1795390100 900 0 1)" > "$R/cloud/articles/$B.json"
printf '{"items":[%s]}' "$(post 51 'Oldest' 1795390050 900 0 1)" > "$R/cloud/articles/$C.json"
is "$($N articlescheck articlesorder)" "order=Recent:Gamma|Beta|Alpha" "by newest post, the favourite first"
O=$($N open:articles shot:$R/a-sort-home.png tap:400,152 shot:$R/a-sort-sheet.png tap:240,764 shot:$R/a-sort-title.png articlesorder)
is "$O" "order=Title:Gamma|Alpha|Beta" "Title, chosen from the sheet"
is "$($N articlesorder)" "order=Title:Gamma|Alpha|Beta" "the order is kept"
is "$($N open:articles tap:400,152 tap:240,200 articlesorder)" "order=Title:Gamma|Alpha|Beta" "a tap outside the sheet changes nothing"
is "$($N open:articles keylong:prev key:prev key:select key:prev key:prev key:select articlesorder)" "order=Recent:Gamma|Beta|Alpha" "by the buttons: the pill is the stop before the button, and OK takes the row under the outline"
$SIM -root $R/root -card $R/card -keep -cloud $R/cloud rot:0 open:articles shot:$R/a-sort-land.png tap:640,80 shot:$R/a-sort-land-sheet.png >/dev/null
[ -z "$SHOTS" ] || cp "$R"/a-sort-*.png "$SHOTS/"
# the reading list: the posts saved by their links come from /v1/reading, every one to the device; one the service
# cannot give is marked; taken off here, it leaves the device and the service is told
R="$T/rl"; mkdir -p "$R/root" "$R/card" "$R/cloud/articles" "$R/cloud/reading"
N="$SIM -root $R/root -card $R/card -keep -cloud $R/cloud rot:3"
ri() { printf '{"id":"%s","title":"%s","by":"W","pub":"%s","date":%s,"added":%s,"words":800,"pics":0,"gate":0}' "$1" "$2" "$3" "$4" "$5"; }
printf '{"items":[%s,%s,%s,{"id":"204","del":1}]}' "$(ri 201 'Boring software' 'Ridgeline' 1795300000 1795400003)" "$(ri 202 'A tide table' 'The Margin' 1795200000 1795400002)" "$(ri 203 'Absent maps' 'Saltmarsh' 1795100000 1795400001)" > "$R/cloud/reading/index.json"
for p in 201 202; do text "Saved $p" > "$R/cloud/reading/$p.txt"; done
is "$($N articlescheck articles)" "Reading list|201:here:new 202:here:new 203:-" "every saved post comes; one the service cannot give does not"
grep -q "^/v1/reading/201/text$" "$R/cloud/reading/fetched.log" || { echo "articles test: a saved post comes from /v1/reading"; exit 1; }
is "$($N open:articles articleshub)" "tab=reading|status=3 posts · 3 unread|sort=Newest" "the first time, the hub opens on a reading list that has posts"
is "$($N readinglist)" "201:Ridgeline 202:The Margin 203:Saltmarsh" "newest added first"
echo "rlsort 1" >> "$R/root/perch.cfg"; is "$($N readinglist)" "203:Saltmarsh 202:The Margin 201:Ridgeline" "Oldest"
echo "rlsort 3" >> "$R/root/perch.cfg"; is "$($N readinglist)" "202:The Margin 203:Saltmarsh 201:Ridgeline" "Title"
is "$($N articlesorder)" "order=Recent:" "the reading list is not a publication"
echo "rlsort 0" >> "$R/root/perch.cfg"
is "$($N open:articles tap:416,280 articlesscreen | rows)" "rows=Open;Remove from Reading list;Remove download:size;" "a saved post's sheet"
is "$($N open:articles tap:416,280 tap:240,676 readinglist)" "202:The Margin 203:Saltmarsh" "Remove from Reading list"
[ ! -e "$R/card/articles/_reading/art-201.txt" ] && grep -qx 201 "$R/cloud/reading/deleted.log" || { echo "articles test: a post taken off the reading list leaves the card, and the service is told"; exit 1; }
printf '{"items":[%s]}' "$(ri 203 'Absent maps' 'Saltmarsh' 1795100000 1795400001)" > "$R/cloud/reading/index.json"
is "$($N articlesrecheck readinglist)" "203:Saltmarsh" "taken off elsewhere, a post leaves the device too"
[ ! -e "$R/card/articles/_reading/art-202.txt" ] || { echo "articles test: a post taken off elsewhere leaves the card"; exit 1; }
$N open:articles shot:$R/a-reading.png tap:400,152 shot:$R/a-reading-sort.png >/dev/null
[ -z "$SHOTS" ] || cp "$R"/a-reading*.png "$SHOTS/"
echo "articles: ok"
