#!/bin/sh
# The move of the internal storage when the flash is divided anew (src/sys/move.h), on folders. Usage: sh tests/move.sh
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; mkdir "$T/w"
${CXX:-c++} -std=c++17 -O1 -Wall -Wextra -o "$T/move" tests/move.cpp && "$T/move" "$T/w"
