#!/bin/bash
# Compiles the agent under test, with and without TLS, and checks what it does
# on the wire. Needs Node.js, OpenSSL, and mosquitto or Docker.
#
# Arguments go to mocha, e.g. ./test.sh --grep isolated
# Compiler flags come from CXXFLAGS, e.g. CXXFLAGS="-g -fsanitize=address"
set -euo pipefail
cd "$(dirname "$0")"
OUT=$(mktemp -d)
export TEST_LABEL=vrpc-hpp-test-$$
cleanup() {
  rm -rf "$OUT"
  # What a run that was interrupted leaves behind
  if command -v docker > /dev/null; then
    docker ps -q --filter "label=$TEST_LABEL" | xargs -r docker rm -f > /dev/null
  fi
}
trap cleanup EXIT

INCLUDE=../../include
compile() { # <output> <further arguments>...
  local out=$1
  shift
  # shellcheck disable=SC2086
  ${CXX:-g++} -std=c++14 -Wall ${CXXFLAGS:-} -I $INCLUDE \
    -isystem $INCLUDE/vrpc/boost agent.cpp -o "$OUT/$out" -pthread "$@"
}
echo "Compiling the agent"
compile agent &
PLAIN=$!
compile agent-tls -DVRPC_USE_TLS -lssl -lcrypto
wait $PLAIN

# Not older than the list of what it installs
if [ ! node_modules/.package-lock.json -nt package-lock.json ]; then
  npm ci --no-audit --no-fund
fi
export TEST_AGENT=$OUT/agent TEST_AGENT_TLS=$OUT/agent-tls
node_modules/.bin/mocha "$@"
