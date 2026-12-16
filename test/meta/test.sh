#!/bin/bash
# Compiles and runs the meta data checks against the headers of this checkout
set -euo pipefail
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CXX:-g++} -std=c++14 -Wall -I ../../include nosideeffects.cpp -o "$OUT/nosideeffects"
"$OUT/nosideeffects"
