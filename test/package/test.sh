#!/bin/bash
# Installs the library and builds a project with it, the way others do:
# find_package(vrpc), with the bundled Boost and, if there is one, the system's
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

try() { # <name> <options>...
  local dir=$OUT/$1
  shift
  cmake -S "$ROOT" -B "$dir/vrpc" -DCMAKE_INSTALL_PREFIX="$dir/installed" "$@" \
    | grep "vrpc-hpp:"
  cmake --install "$dir/vrpc" > /dev/null
  cmake -S . -B "$dir/build" -DCMAKE_PREFIX_PATH="$dir/installed" > /dev/null
  cmake --build "$dir/build" --parallel > /dev/null
  (cd "$dir/build" && ./program -l ./plugin.so)
}

fail() {
  echo "FAILED: $*"
  exit 1
}

PLUGIN=$(try plugin -DVRPC_USE_BUNDLED_BOOST=ON -DVRPC_WITH_DL=ON)
echo "$PLUGIN"
[[ $PLUGIN == *"called: 42" ]] || fail "the plugin is not there"

PLAIN=$(try plain)
echo "$PLAIN"
[[ $PLAIN == *'refused: Cannot load "./plugin.so"'* ]] || fail "not refused"
if [[ $PLAIN == *system-installed* ]]; then
  [ ! -e "$OUT/plain/installed/include/vrpc/boost" ] || fail "two Boosts"
fi
echo "all passed"
