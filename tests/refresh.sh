#!/bin/sh
# Refresh policy and input handling, checked in the simulator. Usage: sh tests/refresh.sh build/sim
# Landscape Home: the Settings tile is at 350,180. Landscape Settings rows sit at y = 68, 108, 148, 188.
SIM=${1:-build/sim}
set -e

# a minute passing changes one digit: a small partial update; a minute with nothing to show sends nothing
$SIM tick expect:fast
$SIM open:settings tick:0 expect:none

# opening a screen and turning its pages are large partial updates; a switch is a small one
$SIM tap:350,180 expect:text key:next expect:text swipe:down expect:text tap:380,148 expect:fast

# back: the header chevron, a swipe right, or the Select button; none of them does anything on Home
$SIM tap:350,180 tap:20,34 expect:text tap:350,180 swipe:right expect:text tap:350,180 key:select expect:text key:select expect:none

# turning the device redraws with a full refresh, unless rotation is locked or auto-rotate is off
$SIM rot:1 expect:full rot:1 expect:none rot:0 expect:full
$SIM tap:350,180 tap:380,188 rot:1 expect:none
$SIM tap:350,180 tap:380,148 rot:1 expect:none

# the ghosting budget: after 20 partial refreshes the next one is full, then partials resume
T=""; i=0; while [ $i -lt 20 ]; do T="$T tick expect:fast"; i=$((i + 1)); done
$SIM $T tick expect:full tick expect:fast

# dark mode inverts the whole frame: full refresh. It is the second row of the second Settings page.
$SIM tap:350,180 key:next tap:380,108 expect:full

# a long press is not a tap, and a touch on nothing does nothing
$SIM long:350,180 expect:none tap:5,235 expect:none

echo "refresh tests passed"
