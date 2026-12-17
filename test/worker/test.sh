#!/bin/bash
# Compiles and runs the worker and options checks against the headers of this
# checkout. Extra compiler flags are passed on, e.g.
# ./test.sh -fsanitize=address
set -euo pipefail
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
INCLUDE=../../include
FAILED=0
for test in worker options; do
  ${CXX:-g++} -std=c++14 -Wall -I $INCLUDE -isystem $INCLUDE/vrpc/boost -I .. \
    $test.cpp "$@" -pthread -o "$OUT/$test"
  echo "$test:"
  "$OUT/$test" || FAILED=1
done
exit $FAILED
