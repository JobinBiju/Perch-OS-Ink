#!/bin/sh
# Manga, checked in the simulator against the stand-in Worker (-cloud: <dir>/manga holds index.json, the series
# followed, <id>.json its chapters, and page.pg / cover.pg, which every page and cover request is given).
# Usage: sh tests/manga.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
is() { [ "$1" = "$2" ] || { echo "manga test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
A=aaaaaaaa-0000-4000-8000-000000000001; C1=c1c1c1c1-0000-4000-8000-000000000001; C2=c2c2c2c2-0000-4000-8000-000000000002; C3=c3c3c3c3-0000-4000-8000-000000000003
C4=c4c4c4c4-0000-4000-8000-000000000004; C5=c5c5c5c5-0000-4000-8000-000000000005; C6=c6c6c6c6-0000-4000-8000-000000000006
mkdir -p "$T/root" "$T/card" "$T/cloud/manga"; cp sim-data/manga/page.pg sim-data/manga/cover.pg "$T/cloud/manga/"
M="$SIM -root $T/root -card $T/card -keep -cloud $T/cloud"
ch() { printf '{"c":"%s","n":"%s","title":"Chapter %s","pages":%s,"t":%s}' "$1" "$2" "$2" "$3" "$4"; }
printf '{"items":[{"id":"%s","title":"Sample Series","t":1795300000}]}' $A > "$T/cloud/manga/index.json"
printf '{"items":[%s,%s,%s]}' "$(ch $C3 3 3 1795390000)" "$(ch $C2 2 2 1795200000)" "$(ch $C1 1 2 1795100000)" > "$T/cloud/manga/$A.json"
# a new follow: its list of chapters, its cover, and the newest chapter only, every page prepared
is "$($M mangacheck manga)" "series=Sample Series|cover 3:1:3/3/3:0 2:0:0/0/2:0 1:0:0/0/2:0" "a new series brings its newest chapter"
D="$T/card/manga/$A/$C3"
[ -s "$D/01.pp" ] && [ -s "$D/03.pl" ] && [ ! -e "$D/01.pg" ] || { echo "manga test: a page is prepared upright and sideways, and the download goes"; exit 1; }
[ -s "$T/card/manga/$A/cover.pl" ] && [ -s "$T/card/manga/$A/cover.pv" ] && [ ! -e "$T/card/manga/$A/cover.pg" ] || { echo "manga test: the cover is prepared, for the shelf and for the sleep screen"; exit 1; }
head -c 2 "$D/01.pp" | grep -q MP || { echo "manga test: a prepared page starts MP"; exit 1; }
W=$(od -An -tu1 -j2 -N4 "$D/01.pp" | awk 'NF{print $1+$2*256 "x" $3+$4*256}'); is "$W" "480x681" "an upright page fills the width"
W=$(od -An -tu1 -j2 -N4 "$D/01.pl" | awk 'NF{print $1+$2*256 "x" $3+$4*256}'); is "$W" "800x1136" "sideways, the page fills the width"
# a cover is fetched again only when the service says it was set anew (cv), not on every check
CV="$T/card/manga/$A/cover.pl"; K0=$(cksum < "$CV"); cp sim-data/manga/page.pg "$T/cloud/manga/cover.pg"
$M mangacheck >/dev/null; is "$(cksum < "$CV")" "$K0" "a cover on the card is kept while cv is unchanged"
printf '{"items":[{"id":"%s","title":"Sample Series","t":1795300000,"cv":1795310000}]}' $A > "$T/cloud/manga/index.json"
$M mangacheck >/dev/null; K1=$(cksum < "$CV"); [ -s "$CV" ] && [ "$K1" != "$K0" ] || { echo "manga test: a new cv brings the new cover"; exit 1; }
cp sim-data/manga/cover.pg "$T/cloud/manga/cover.pg"
$M mangacheck >/dev/null; is "$(cksum < "$CV")" "$K1" "the same cv again leaves the cover alone"
grep -q '^cover 1795310000$' "$T/card/manga/$A/series" || { echo "manga test: cv is kept in the series file"; exit 1; }
rm "$T/card/manga/$A/cover.pv"; $M mangacheck >/dev/null   # a card from before the sleep screen's cover
[ -s "$T/card/manga/$A/cover.pv" ] || { echo "manga test: a card without the screen-sized cover fetches it once"; exit 1; }
rm "$T/card/manga/$A/cover.pv"; cp sim-data/manga/cover.pg "$T/card/manga/$A/cover.pg"; touch "$T/cloud/down"   # a download a restart left unprepared
$M mangacheck >/dev/null; rm "$T/cloud/down"
[ -s "$T/card/manga/$A/cover.pv" ] && [ ! -e "$T/card/manga/$A/cover.pg" ] || { echo "manga test: a cover download left by a restart is prepared, with no fetch"; exit 1; }
# an imported series' cover is a JPEG, decoded aside: both sizes made, the download gone
cp sim-data/manga/imported.jpg "$T/cloud/manga/cover.pg"; K2=$(cksum < "$CV")
printf '{"items":[{"id":"%s","title":"Sample Series","t":1795300000,"cv":1795320000}]}' $A > "$T/cloud/manga/index.json"
$M mangacheck >/dev/null
[ -s "$T/card/manga/$A/cover.pv" ] && [ ! -e "$T/card/manga/$A/cover.pg" ] && [ "$(cksum < "$CV")" != "$K2" ] || { echo "manga test: a JPEG cover is prepared, for the shelf and the sleep screen"; exit 1; }
cp sim-data/manga/cover.pg "$T/cloud/manga/cover.pg"
# a chapter that comes out after the follow is fetched by itself; an older one waits to be asked for
printf '{"items":[%s,%s,%s,%s]}' "$(ch $C4 4 1 1795395000)" "$(ch $C3 3 3 1795390000)" "$(ch $C2 2 2 1795200000)" "$(ch $C1 1 2 1795100000)" > "$T/cloud/manga/$A.json"
sed -i.x 's/^checked .*/checked 2/' "$T/card/manga/$A/series"
is "$($M mangacheck manga)" "series=Sample Series|cover 4:1:1/1/1:0 3:1:3/3/3:0 2:0:0/0/2:0 1:0:0/0/2:0" "a new chapter comes by itself"
is "$($M mangaask:1 manga)" "series=Sample Series|cover 4:1:1/1/1:0 3:1:3/3/3:0 2:0:0/0/2:0 1:1:2/2/2:0" "an older chapter comes when asked for"
# a wider page is shorter sideways
mkdir -p "$T/cloud/manga/$C2"; cp sim-data/manga/spread.pg "$T/cloud/manga/$C2/1.pg"
$M mangaask:2 >/dev/null
W=$(od -An -tu1 -j2 -N4 "$T/card/manga/$A/$C2/01.pl" | awk 'NF{print $1+$2*256 "x" $3+$4*256}'); is "$W" "800x568" "a spread sideways"
# only the three chapters finished last keep their pages
$M mangadone:1 mangadone:2 mangadone:3 >/dev/null
[ -d "$T/card/manga/$A/$C1" ] || { echo "manga test: three finished chapters all stay"; exit 1; }
$M mangadone:4 >/dev/null
[ ! -d "$T/card/manga/$A/$C1" ] && [ -d "$T/card/manga/$A/$C2" ] && [ -d "$T/card/manga/$A/$C4" ] || { echo "manga test: a fourth finished chapter takes the oldest finished one's pages"; exit 1; }
# a page that is not a picture is tried three times, then the chapter waits to be asked for again
printf '{"items":[%s,%s]}' "$(ch $C5 5 1 1795398000)" "$(ch $C4 4 1 1795395000)" > "$T/cloud/manga/$A.json"; sed -i.x 's/^checked .*/checked 2/' "$T/card/manga/$A/series"
mkdir -p "$T/cloud/manga/$C5"; echo "not a picture" > "$T/cloud/manga/$C5/1.pg"
$M mangacheck manga | grep -q " 5:5:0/0/1:" || { echo "manga test: a chapter that cannot be had is marked failed: $($M manga)"; exit 1; }
# unfollowed: the series leaves the card
printf '{"items":[{"id":"%s","del":1,"t":1795399000}]}' $A > "$T/cloud/manga/index.json"
is "$($M mangacheck manga)" "series=" "an unfollowed series is removed"
[ ! -d "$T/card/manga/$A" ] || { echo "manga test: its files go too"; exit 1; }
# the screens (landscape, the simulator's way up): the series, its chapters, the page in grey, right to left
U="$T/ui"; mkdir -p "$U/root" "$U/card" "$U/cloud/manga"; cp sim-data/manga/page.pg sim-data/manga/cover.pg "$U/cloud/manga/"
printf '{"items":[{"id":"%s","title":"Sample Series","t":1795300000}]}' $A > "$U/cloud/manga/index.json"
printf '{"items":[%s,%s]}' "$(ch $C3 3 3 1795390000)" "$(ch $C2 2 2 1795200000)" > "$U/cloud/manga/$A.json"
MU="$SIM -root $U/root -card $U/card -keep -cloud $U/cloud"
OPENM="open:manga tap:110,200 tap:200,160"; OPENP="open:manga tap:110,200 tap:200,312"   # upright, the series details come first
$MU $OPENM expect:grey >/dev/null
# sideways, a page is read in three screens at the full width: Next three times reaches page 2; a tap on the left goes on as well
is "$($MU $OPENM key:next key:next key:next swipe:back manga | sed 's/.*|cover //' | cut -d' ' -f1)" "3:1:3/3/3:1" "sideways, Next goes down the page, then to the next"
is "$($MU $OPENM tap:100,240 tap:100,240 tap:100,240 swipe:back manga | sed 's/.*|cover //' | cut -d' ' -f1)" "3:1:3/3/3:2" "a tap on the left goes on (right to left), and the place is kept"
is "$($MU $OPENM tap:700,240 tap:700,240 swipe:back manga | sed 's/.*|cover //' | cut -d' ' -f1)" "3:1:3/3/3:1" "a tap on the right goes back, to the foot of the page before"
# upright, one view a page; the last page leads to the end, which finishes the chapter
is "$($MU rot:1 $OPENP key:next swipe:back manga | sed 's/.*|cover //' | cut -d' ' -f1)" "3:1:3/3/3:2" "upright, Next is the next page, from where reading stopped"
is "$($MU rot:1 $OPENP key:next swipe:back manga | sed 's/.*|cover //' | cut -d' ' -f1)" "3:1:3/3/3:read" "past the last page the chapter is finished"
# Home's card goes back to the chapter
$MU rot:0 open:manga tap:110,200 tap:200,208 >/dev/null   # chapter 2: not here, so asked for; it arrives
is "$($MU manga | sed 's/.*|cover //' | cut -d' ' -f2)" "2:1:2/2/2:0" "a chapter not on the card is fetched when tapped"
$MU rot:1 open:manga tap:90,200 tap:200,376 key:next swipe:back swipe:back swipe:back >/dev/null   # upright: page 2 of chapter 2, then Home
$MU rot:1 tap:240,470 expect:grey >/dev/null
is "$($MU rot:1 tap:240,470 key:next swipe:back manga | sed 's/.*|cover //' | cut -d' ' -f2)" "2:1:2/2/2:read" "Home's card opens the chapter at its page"
# Settings > Manga: how often to look for chapters while asleep; the sleep before it, at 10:24
is "$($MU mangasleep)" "mangasleep=21600" "every six hours by default"
$MU open:settings key:next key:next key:next tap:400,152 tap:200,272 >/dev/null
grep -q '^mangachk 1' "$U/root/perch.cfg" || { echo "manga test: Nightly is kept"; exit 1; }
is "$($MU mangasleep)" "mangasleep=59760" "nightly: until three in the morning"
$MU open:settings key:next key:next key:next tap:400,152 tap:200,352 >/dev/null; is "$($MU mangasleep)" "mangasleep=0" "off: no waking"
# the sleep screen's count of new chapters goes once the app is opened
echo "manganew 2" >> "$U/root/perch.cfg"; $MU sleep expect:grey open:manga >/dev/null
grep -q '^manganew 0' "$U/root/perch.cfg" || { echo "manga test: opening the app clears the new-chapter count"; exit 1; }
# reading sessions: leaving a chapter, finishing it or sleeping sends where reading started and stopped
rm -f "$U/cloud/manga/sessions.log"
$MU rot:1 open:manga tap:90,200 tap:200,312 key:next key:next swipe:back >/dev/null
L=$(tail -1 "$U/cloud/manga/sessions.log")
echo "$L" | grep -q "^/v1/manga/$A/session " && echo "$L" | grep -q "\"c\":\"$C3\",\"n\":\"3\",\"from\":1,\"to\":3,\"pages\":3,\"done\":0" || { echo "manga test: a session says the chapter and the pages read: $L"; exit 1; }
$MU rot:1 open:manga tap:90,200 tap:200,312 key:next sleep >/dev/null
tail -1 "$U/cloud/manga/sessions.log" | grep -q '"from":3,"to":3,"pages":3,"done":1' || { echo "manga test: finishing ends a session, read to the end: $(tail -1 "$U/cloud/manga/sessions.log")"; exit 1; }
[ ! -s "$U/root/manga.sess" ] || { echo "manga test: sent sessions are not kept"; exit 1; }
# an imported chapter's pages are JPEGs, prepared the same way
printf '{"items":[%s]}' "$(ch $C6 1 2 1795399500)" > "$U/cloud/manga/$A.json"; sed -i.x 's/^checked .*/checked 2/' "$U/card/manga/$A/series"
mkdir -p "$U/cloud/manga/$C6"; cp sim-data/manga/imported.jpg "$U/cloud/manga/$C6/1.pg"; cp sim-data/manga/imported.jpg "$U/cloud/manga/$C6/2.pg"
$MU mangacheck >/dev/null
[ -s "$U/card/manga/$A/$C6/01.pp" ] && [ -s "$U/card/manga/$A/$C6/02.pl" ] || { echo "manga test: JPEG pages are prepared"; exit 1; }
# a page that came deflated (as the board asks for when it can inflate) is the same page
python3 -I -c "
import sys, zlib
b = open(sys.argv[1], 'rb').read(); c = zlib.compressobj(9, zlib.DEFLATED, -15)
open(sys.argv[2], 'wb').write(b[:3] + bytes([1]) + b[4:8] + c.compress(b[8:]) + c.flush())" sim-data/manga/page.pg "$U/cloud/manga/page-z.pg"
printf '{"items":[%s,%s]}' "$(ch $C5 5 1 1795399800)" "$(ch $C6 1 2 1795399500)" > "$U/cloud/manga/$A.json"; sed -i.x 's/^checked .*/checked 2/' "$U/card/manga/$A/series"
mkdir -p "$U/cloud/manga/$C5"; cp "$U/cloud/manga/page-z.pg" "$U/cloud/manga/$C5/1.pg"
$MU mangacheck >/dev/null
[ -s "$U/card/manga/$A/$C5/01.pp" ] || { echo "manga test: a deflated page is inflated and prepared"; exit 1; }
cmp -s "$U/card/manga/$A/$C5/01.pp" "$U/card/manga/$A/$C3/01.pp" 2>/dev/null || [ ! -e "$U/card/manga/$A/$C3/01.pp" ] || { echo "manga test: deflated or not, the page comes out the same"; exit 1; }
# the chapters keep the order the service lists them in, not their times: a reordered imported series reads in its new order
printf '{"items":[%s,%s]}' "$(ch $C6 1 2 1795399500)" "$(ch $C5 5 1 1795399800)" > "$U/cloud/manga/$A.json"; sed -i.x 's/^checked .*/checked 2/' "$U/card/manga/$A/series"
$MU mangacheck >/dev/null
is "$(grep '^ch ' "$U/card/manga/$A/series" | head -2 | cut -d' ' -f6 | tr '\n' ' ')" "1 5 " "the service's order stands"
# "check now", the button at the end of the title: the lists are asked for again whatever their age, and the header
# says how it went. net:0 holds the stand-in service, as a request still out would; SHOTS=<dir> keeps the pictures.
R="$T/rf"; mkdir -p "$R/root" "$R/card" "$R/cloud/manga"; cp sim-data/manga/page.pg sim-data/manga/cover.pg "$R/cloud/manga/"
N="$SIM -root $R/root -card $R/card -keep -cloud $R/cloud rot:3"
printf '{"items":[{"id":"%s","title":"Sample Series","t":1795300000}]}' $A > "$R/cloud/manga/index.json"
printf '{"items":[%s]}' "$(ch $C1 1 1 1795100000)" > "$R/cloud/manga/$A.json"
$N mangacheck >/dev/null
printf '{"items":[%s,%s]}' "$(ch $C2 2 1 1795200000)" "$(ch $C1 1 1 1795100000)" > "$R/cloud/manga/$A.json"
O=$($N net:0 open:manga shot:$R/m-rest.png tap:428,80 said shot:$R/m-checking.png net:1 work:1 said shot:$R/m-new.png tap:428,80 work:1 said ms:4100 work:1 said | tr '\n' ' ')
is "$O" "said=Checking… said=1 new chapter* said=Up to date said=- " "the library's check: checking, what is new, nothing new, then at rest"
printf '{"items":[%s,%s,%s]}' "$(ch $C3 3 1 1795300000)" "$(ch $C2 2 1 1795200000)" "$(ch $C1 1 1 1795100000)" > "$R/cloud/manga/$A.json"
O=$($N net:0 open:manga tap:128,300 tap:428,80 said shot:$R/m-series-checking.png net:1 work:1 said shot:$R/m-series-new.png manga | tr '\n' ' ')
case "$O" in "said=Checking… said=1 new chapter* series=Sample Series|cover 3:"*) ;; *) echo "manga test: a series' own check lists its new chapter: $O"; exit 1;; esac
# the buttons reach it after the last card; OK presses it
O=$($N net:0 open:manga keylong:next key:next shot:$R/m-focus.png key:select said | tr '\n' ' '); is "$O" "said=Checking… " "the outline goes to the button after the last series, and OK presses it"
# no answer: the service refuses, never answers, or the radio is off
touch "$R/cloud/down"
is "$($N net:0 open:manga tap:428,80 net:1 work:1 said shot:$R/m-failed.png)" "said=Couldn't check" "a check the service refuses says so"
is "$($N net:0 open:manga tap:428,80 ms:30000 work:1 said ms:20000 work:1 said | tr '\n' ' ')" "said=Checking… said=Couldn't check " "a check with no answer gives up after 45 s"
rm "$R/cloud/down"
echo "wifion 0" >> "$R/root/perch.cfg"; is "$($N open:manga tap:428,80 said)" "said=No Wi-Fi" "with the radio off there is nothing to wait for"
# when the way pages are prepared changes, chapters not read yet are fetched again, once; a finished one stays
L="$T/look"; mkdir -p "$L/root" "$L/card" "$L/cloud/manga"; cp sim-data/manga/page.pg sim-data/manga/cover.pg "$L/cloud/manga/"
printf '{"items":[{"id":"%s","title":"Sample Series","t":1795300000}]}' $A > "$L/cloud/manga/index.json"
printf '{"items":[%s,%s]}' "$(ch $C3 3 3 1795390000)" "$(ch $C2 2 2 1795200000)" > "$L/cloud/manga/$A.json"
ML="$SIM -root $L/root -card $L/card -keep -cloud $L/cloud"
$ML mangacheck mangaask:2 >/dev/null; $ML mangadone:2 >/dev/null
sed -i.x 's/^mangalook .*/mangalook 1/' "$L/root/perch.cfg"
is "$($SIM -root $L/root -card $L/card -keep manga)" "series=Sample Series|cover 3:1:0/0/3:0 2:1:2/2/2:read" "an unread chapter is dropped to be fetched again, a finished one kept"
is "$($ML mangacheck manga)" "series=Sample Series|cover 3:1:3/3/3:0 2:1:2/2/2:read" "and it comes back"
grep -q '^mangalook 2$' "$L/root/perch.cfg" || { echo "manga test: the new look is remembered, so it happens once"; exit 1; }
# a list that gets no answer does not hold up the pages already wanted
sed -i.x 's/^mangalook .*/mangalook 1/' "$L/root/perch.cfg"; touch "$L/cloud/manga/list-down"
is "$($ML mangacheck manga)" "series=Sample Series|cover 3:1:3/3/3:0 2:1:2/2/2:read" "pages come while the list gets no answer"
rm "$L/cloud/manga/list-down"
[ -z "$SHOTS" ] || cp "$R"/m-*.png "$SHOTS/"
echo "manga tests passed"
