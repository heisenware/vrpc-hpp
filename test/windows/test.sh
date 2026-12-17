#!/bin/bash
# Compiles the tests for Windows, 32 and 64 bit, with and without TLS, and runs
# them in Wine. Needs Docker only.
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

docker build -q --target build -t vrpc-hpp-windows-build . > /dev/null
docker build -q --target run -t vrpc-hpp-windows-run . > /dev/null

compile() { # <architecture> <output> <source> <further arguments>...
  local arch=$1 out=$2 source=$3
  shift 3
  echo "compiling $out"
  # -mbig-obj is what /bigobj is for Visual Studio
  docker run --rm -u "$(id -u):$(id -g)" -v "$ROOT":/repo:ro -v "$OUT":/out \
    vrpc-hpp-windows-build \
    "$arch-w64-mingw32-g++" -std=c++14 -O1 -Wa,-mbig-obj -D_WIN32_WINNT=0x0A00 \
    -I/repo/include -isystem /repo/include/vrpc/boost -I/repo/test \
    "/repo/test/$source" -o "/out/$out" -static "$@" \
    -lole32 -luuid -lws2_32 -lmswsock
}

run() { # <executable>
  docker run --rm --init -v "$OUT":/out:ro vrpc-hpp-windows-run \
    timeout 120 wine "/out/$1" | tr -d '\r'
}

FAILED=()
for arch in i686 x86_64; do
  for test in meta/nosideeffects adapter/adapter adapter/events \
              adapter/macros adapter/docs worker/worker worker/options; do
    name=$(basename $test)-$arch
    compile $arch "$name.exe" $test.cpp
    run "$name.exe" || FAILED+=("$name")
  done
  # Compiled only: the one needs a broker, and OpenSSL comes as DLLs, which are
  # not at hand where Wine is
  compile $arch agent-$arch.exe agent/agent.cpp
  compile $arch tls-$arch.exe agent/agent.cpp -DVRPC_USE_TLS \
    -Wl,-Bdynamic -lssl -lcrypto
done

if [ ${#FAILED[@]} -gt 0 ]; then
  echo "failed: ${FAILED[*]}"
  exit 1
fi
echo "all passed"
