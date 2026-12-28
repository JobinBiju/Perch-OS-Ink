#!/bin/sh
# Home's two screenfuls and the widgets on the second (src/apps/home_widgets.h, src/sys/widgets.h). Usage: sh tests/home.sh build/sim
# The simulated day is Tuesday 17 November 2026, 10:24, five and a half hours east of UTC.
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; mkdir -p "$T/cloud" "$T/root"
is() { [ "$1" = "$2" ] || { echo "home test: $3: expected '$2', got '$1'"; exit 1; }; }
at() { python3 -c "import datetime as d; print(int(d.datetime(2026,11,$1,$2,$3,tzinfo=d.timezone.utc).timestamp())-19800)"; }   # day hour minute, on the wall
ev() { printf '{"t":%s,"e":%s,"all":0,"n":"%s"}' "$(at $1 $2 $3)" "$(at $1 $4 $5)" "$6"; }
S="$SIM -root $T/root -cloud $T/cloud"
cal() { rm -rf "$T/root/widgets.json"; printf '{"now":1,"claude":{"set":0},"github":{"set":0},"cal":{"set":1,"at":%s,"events":[%s]}}' "$(at 17 10 20)" "$1" > "$T/cloud/widgets.json"; $S widgets | sed 's/.*|cal=1 //'; }

# the whole screen turns, whichever way the swipe goes; the second screenful has its own four tiles and no cards to tap
$SIM -root $T/root swipe:up expect:text tap:680,104 expect:text >/dev/null
$SIM -root $T/root swipe:left tap:200,150 expect:none tap:150,360 expect:none tap:420,360 expect:none swipe:down expect:text swipe:down expect:none swipe:right expect:none >/dev/null
$SIM -root $T/root tap:616,459 expect:text swipe:right expect:text tap:200,280 expect:text >/dev/null   # the dots, and back to the weather card
# up from the bottom edge is always the first screenful: from the second, from an app opened there or two screens deep; there it does nothing
for w in rot:0 rot:1; do
  $SIM -root $T/root $w shot:"$T/h.png" swipe:up expect:text swipe:home expect:text shot:"$T/h1.png" swipe:home expect:none swipe:up open:games open:word swipe:home expect:text shot:"$T/h2.png" >/dev/null
  cmp -s "$T/h.png" "$T/h1.png" && cmp -s "$T/h.png" "$T/h2.png" || { echo "home test: a swipe up from the bottom edge ends on the first screenful"; exit 1; }
done
# by the buttons the focus goes through the first screenful's six items and on to the second's four; there the tenth is the last
$SIM -root $T/root keylong:next key:next key:next key:next key:next key:next key:next shot:"$T/f7.png" key:next key:next key:next expect:fast key:next expect:none >/dev/null
$SIM -root $T/root swipe:up keylong:next shot:"$T/g7.png" >/dev/null; cmp -s "$T/f7.png" "$T/g7.png" || { echo "home test: the seventh item is the second screenful's first tile"; exit 1; }

# without a service, or with one that does not know the route, the cards are still there
$SIM -root $T/root swipe:up expect:text widgets | grep -q "claude=0.*github=0.*cal=0 nothing" || { echo "home test: nothing set up"; exit 1; }
$S swipe:up expect:text >/dev/null; [ ! -e "$T/root/widgets.json" ] || { echo "home test: a refused answer is not kept"; exit 1; }

# which event is shown
is "$(cal "")" "nothing: day=+0 more=0 after=" "no events"
is "$(cal "$(ev 17 11 0 11 45 A),$(ev 17 14 30 15 0 B),$(ev 17 18 0 19 0 C)")" "soon:A day=+0 more=2 after=B" "the next one today"
is "$(cal "$(ev 17 10 0 11 45 A),$(ev 17 14 30 15 0 B)")" "now:A day=+0 more=1 after=B" "one that is running"
is "$(cal "$(ev 17 10 0 11 45 A),$(ev 17 10 35 11 0 B)")" "soon:B day=+0 more=1 after=A" "about to begin comes before running"
is "$(cal "$(ev 17 9 0 10 24 A),$(ev 18 9 30 9 45 B),$(ev 18 11 0 12 0 C)")" "later:B day=+1 more=1 after=C" "one that is over makes way for tomorrow's"
D='{"all":1,"d":"2026-11-16","de":"2026-11-18","n":"D"}'
is "$(cal "$D,$(ev 18 9 30 9 45 B)")" "allday:D day=+0 more=0 after=" "an all-day event that began yesterday"
is "$(cal "$D,$(ev 17 11 0 11 45 A)")" "soon:A day=+0 more=1 after=D" "a timed event comes before an all-day one"
is "$(cal '{"all":1,"d":"2026-11-16","de":"2026-11-17","n":"D"}')" "nothing: day=+0 more=0 after=" "an all-day event ends with its last day"
is "$(cal '{"all":0,"n":"no time"},{"all":1,"d":"soon","n":"no day"},{"t":"x","n":7}')" "nothing: day=+0 more=0 after=" "events without a time are left out"
is "$(cal "$(ev 17 11 0 11 45 'Say \"set\":0, {now}')")" 'soon:Say "set":0, {now} day=+0 more=0 after=' "quotes and braces in a title"

# the answer is kept: with the service gone it is still shown, with its age
printf '{"now":1,"claude":{"set":1,"at":%s,"s":42,"sr":%s,"w":168},"github":{"set":1,"at":%s,"end":"2026-11-17","today":5,"streak":23,"lv":"0123401234"},"cal":{"set":0}}' "$(at 17 10 12)" "$(at 17 11 0)" "$(at 17 10 0)" > "$T/cloud/widgets.json"
rm -f "$T/root/widgets.json"; is "$($S widgets)" "claude=1 s=42 w=100 age=12 min ago|github=1 end=0 days=10|cal=0 nothing: day=+0 more=0 after=" "usage and activity"
# set up, with nothing gathered yet: the card says so, whether or not the source failed
W="$T/w0"; mkdir -p "$W/c" "$W/r"; printf '{"now":1,"claude":{"set":1,"at":0},"github":{"set":1,"at":0,"err":1},"cal":{"set":1,"at":%s,"events":[{"t":%s,"e":%s,"all":1,"d":"2026-11-17","de":"2026-11-18","n":"H"}]}}' "$(at 17 10 0)" "$(at 17 0 0)" "$(at 18 0 0)" > "$W/c/widgets.json"
is "$($SIM -root "$W/r" -cloud "$W/c" swipe:up rot:1 widgets)" "claude=1 s=-1 w=-1 age=|github=1 end=0 days=0|cal=1 allday:H day=+0 more=0 after=" "set up, nothing yet; an all-day event that also has its times"
touch "$T/cloud/down"; is "$($S tick:180 widgetscheck widgets | cut -d'|' -f1)" "claude=1 s=42 w=100 age=3 h ago" "kept through a restart without the service"; rm "$T/cloud/down"
# a copy is asked for again after a quarter of an hour, not sooner; an answer that is no answer changes nothing
sed 's/"s":42/"s":50/' "$T/cloud/widgets.json" > "$T/n" && mv "$T/n" "$T/cloud/widgets.json"
is "$($S tick:5 widgets | cut -d' ' -f2)" "s=42" "a fresh copy is not asked for again"; is "$($S tick:20 widgets | cut -d' ' -f2)" "s=50" "an old one is"
for bad in "" "[]" "<html>" '{"error":"x"}' '{"claude":'; do printf '%s' "$bad" > "$T/cloud/widgets.json"; is "$($S widgetscheck widgets | cut -d' ' -f2)" "s=50" "a bad answer: $bad"; done
for r in 0 1 2 3; do for h in 0 700 3000; do $S rot:$r swipe:up tick:$h >/dev/null; done; done   # drawn every way up, fresh and old
echo "home tests passed"
