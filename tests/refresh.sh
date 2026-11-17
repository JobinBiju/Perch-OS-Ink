#!/bin/sh
# Refresh policy and input handling, checked in the simulator. Usage: sh tests/refresh.sh build/sim
# Coordinates are pixels. Landscape Home: the Settings tile is at 700,360. Landscape Settings rows are centred on
# y = 152, 232, 312, 392, with their switches at x = 700; the page dots are at 400,459.
SIM=${1:-build/sim}
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
SET="tap:700,360"

# a minute passing changes one digit: a small partial update; a minute with nothing to show sends nothing
$SIM tick expect:fast
$SIM open:settings tick:0 expect:none

# opening a screen and turning its pages are large partial updates; a switch is a small one
$SIM $SET expect:text key:next expect:text swipe:down expect:text tap:700,312 expect:fast
# tapping the dots turns the page too
$SIM $SET tap:400,459 expect:text

# back: the header chevron, a swipe right, or the Select button; none of them does anything on Home
$SIM $SET tap:36,80 expect:text $SET swipe:right expect:text $SET key:select expect:text key:select expect:none

# turning the device redraws with a full refresh, unless rotation is locked or auto-rotate is off
$SIM rot:1 expect:full rot:1 expect:none rot:0 expect:full
$SIM $SET tap:700,392 rot:1 expect:none
$SIM $SET tap:700,312 rot:1 expect:none

# the ghosting budget: after 10 partial refreshes the next one is full, then partials resume
N=""; i=0; while [ $i -lt 10 ]; do N="$N tick expect:fast"; i=$((i + 1)); done
$SIM $N tick expect:full tick expect:fast

# dark mode inverts the whole frame: full refresh. It is the second row of the second Settings page.
$SIM $SET key:next tap:700,232 expect:full

# a long press is not a tap, and a touch on nothing does nothing
$SIM long:700,360 expect:none tap:5,470 expect:none

# buttons alone: holding Next brings up the focus outline on the first row, Next moves it down, Select activates.
# Two moves reach Auto-rotate, which Select switches off.
mkdir -p "$T/flash"
$SIM -root "$T/flash" -keep $SET keylong:next key:next key:next key:select
grep -q '^autorot 0$' "$T/flash/perch.cfg" || { echo "refresh test: focus and Select did not switch Auto-rotate off"; exit 1; }
# without the outline, Select still means back
$SIM $SET key:select expect:text

echo "refresh tests passed"
