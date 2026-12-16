#!/bin/bash
# Compiles and runs the worker checks against the headers of this checkout.
# Extra compiler flags are passed on, e.g. ./test.sh -fsanitize=address
set -euo pipefail
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
INCLUDE=../../include
${CXX:-g++} -std=c++14 -Wall -I $INCLUDE -isystem $INCLUDE/vrpc/boost \
  worker.cpp "$@" -pthread -o "$OUT/worker"
"$OUT/worker"
