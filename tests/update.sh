#!/bin/sh
# Updates over the air (src/sys/update.h), in the simulator against the stand-in service: <cloud>/firmware/sticky.json
# says what the newest is, <build>.bin is its image, and "firmware-cut" cuts answers short. Usage: sh tests/update.sh build/sim
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; mkdir -p "$T/r" "$T/c/firmware"; F="$T/c/firmware"
is() { [ "$1" = "$2" ] || { echo "update test: $3: expected \"$2\", got \"$1\""; exit 1; }; }
has() { case "$1" in *"$2"*) ;; *) echo "update test: $3: expected \"$2\" in \"$1\""; exit 1;; esac; }
S="$SIM -root $T/r -keep -cloud $T/c"; st() { echo "$1" | tail -1; }
head -c 100000 /dev/urandom > "$F/142.bin"; SHA=$(shasum -a 256 "$F/142.bin" | cut -d' ' -f1)
offer() { printf '{"board":"%s","build":%s,"version":"%s","size":%s,"sha256":"%s","n1":"Four text sizes","n2":"Faster pages"}' "${1:-sticky}" "${2:-142}" "${3:-0.10.0}" "${4:-100000}" "${5:-$SHA}" > "$F/sticky.json"; }

is "$(st "$($S build:100 update:check)")" "update=current build=100 offer=0 - got=0 slot=no updated=0" "no firmware there: this one is current"
offer; has "$(st "$($S build:100 update:check)")" "update=available build=100 offer=142 0.10.0" "a newer build is offered"
has "$(st "$($S build:142 update:check)")" "update=current" "the same build is not"
has "$(st "$($S build:150 update:check)")" "update=current" "an older one is not: there is no going back over the air"
grep -q '^upchecked ' "$T/r/perch.cfg" || { echo "update test: when it was last checked is kept"; exit 1; }
[ ! -e "$F/fetched.log" ] || { echo "update test: checking downloads nothing"; exit 1; }

# installing: written whole, made to start next, and the new firmware knows it arrived; a start of the old one means it went back
has "$(st "$($S build:100 update:check update:install)")" "update=restarting build=100 offer=142 0.10.0 got=100000 slot=starts" "install writes it and restarts"
is "$(cat "$F/fetched.log")" "/v1/firmware/sticky/142.bin" "the image is fetched once"
cp "$T/r/perch.cfg" "$T/after"
is "$($S build:142 update: | tail -1 | grep -o 'updated=.')" "updated=1" "the new firmware's first start"
has "$($S build:142 update: | tail -1)" "updated=0" "said once"
cp "$T/after" "$T/r/perch.cfg"; has "$(st "$($S build:100 update:)")" "update=problem:went-back" "the old firmware running again says the new one did not start"
has "$(st "$($S build:100 update:)")" "update=idle" "and says that once"

cp "$T/after" "$T/r/perch.cfg"; $S trial:142 update: >/dev/null; has "$(st "$($S build:100 update:)")" "update=problem:went-back" "the new firmware started, but failed before it was kept"
cp "$T/after" "$T/r/perch.cfg"; $S trial:142 kept: >/dev/null; has "$(st "$($S build:142 update:)")" "updated=0" "once kept, there is nothing more to say"

# a download that is cut short is started again, twice; then it says so, and trying again works
echo "2 50000" > "$T/c/firmware-cut"; has "$(st "$($S build:100 update:check update:install)")" "got=100000 slot=starts" "two cuts are ridden out"
echo "3 50000" > "$T/c/firmware-cut"; B=$($S build:100 update:check update:install update:retry); has "$(echo "$B" | sed -n 2p)" "update=problem:stopped" "three are not"; has "$(echo "$B" | sed -n 2p)" "slot=no" "and nothing is set to start"; has "$(st "$B")" "slot=starts" "try again installs"

# an image that is not the one named never starts
offer sticky 142 0.10.0 100000 "$(printf '%064d' 1)"; has "$(st "$($S build:100 update:check update:install)")" "update=problem:damaged" "a wrong checksum"; has "$(st "$($S build:100 update:check update:install)")" "slot=no" "is not started"
offer sticky 142 0.10.0 90000; has "$(st "$($S build:100 update:check update:install)")" "slot=no" "more bytes than were named"
offer sticky 142 0.10.0 110000; has "$(st "$($S build:100 update:check update:install)")" "slot=no" "fewer bytes than were named"
offer sticky 142 0.10.0 2000000; has "$(st "$($S build:100 update:check update:install)")" "update=problem:no-room" "larger than the place for it"
# an answer that makes no sense offers nothing
offer lcd; has "$(st "$($S build:100 update:check)")" "update=problem:no-answer build=100 offer=0" "another board's firmware"
offer sticky 142 '1.0 beta'; has "$(st "$($S build:100 update:check)")" "offer=0" "a version that is not one"
offer sticky 142 0.10.0 100000 ABC; has "$(st "$($S build:100 update:check)")" "offer=0" "no checksum"
echo '<html>' > "$F/sticky.json"; has "$(st "$($S build:100 update:check)")" "update=problem:no-answer" "a page in its place"
offer; touch "$T/c/down"; has "$(st "$($S build:100 update:check)")" "update=problem:no-answer" "a service that is down"; rm "$T/c/down"

# what has to be right before it begins
has "$(st "$($S build:100 update:check battery:29 update:install)")" "update=problem:battery" "a low battery"
has "$(st "$($S build:100 update:check battery:29+ update:install)")" "slot=starts" "on USB it does not matter"
has "$(st "$($S build:100 update:check wifi:0 update:install)")" "update=problem:no-wifi" "no Wi-Fi"
has "$(st "$($S build:100 wifi:0 update:check)")" "update=problem:no-wifi" "nor to check"
# the screen: Settings > About > the Version row opens it and it asks at once; its button installs, or tries again
rm -f "$T/r/perch.cfg"; U="build:100 open:about tap:200,220"; offer
has "$(st "$($S $U update:)")" "update=available" "opening Software update checks"
has "$(st "$($S $U tap:200,400 update:)")" "update=restarting" "Install installs"; rm "$T/r/perch.cfg"
has "$(st "$($S rot:1 build:100 open:about tap:200,210 tap:200,720 update:)")" "update=restarting" "and upright"; rm "$T/r/perch.cfg"
has "$(st "$($S $U tap:600,400 update:)")" "update=available" "a tap beside the button does nothing"
has "$(st "$($S $U battery:20 tap:200,400 battery:20+ tap:200,400 update:)")" "update=restarting" "Try again goes on with the install"; rm "$T/r/perch.cfg"
$S $U net:0 tap:200,400 expect:text updategot:9000 expect:text updategot:11000 expect:fast shot:$T/a.png updategot:19000 shot:$T/b.png updategot:21000 shot:$T/c.png >/dev/null
cmp -s "$T/a.png" "$T/b.png" && ! cmp -s "$T/b.png" "$T/c.png" || { echo "update test: the glass is redrawn once a tenth"; exit 1; }
echo "update: ok"
