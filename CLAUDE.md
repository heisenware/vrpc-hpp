# vrpc-hpp

Header-only C++14 library that makes existing C++ code callable over MQTT.
Public repository: no customer names, hosts or internals in code, docs or
commit messages.

- `include/vrpc/adapter.hpp`: macros that bind code, `LocalFactory` that keeps
  and calls it
- `include/vrpc/agent.hpp`: `VrpcAgent`, the MQTT side
- `include/vrpc/{boost,mqtt,json.hpp,mqtt.hpp}`, `test/doctest`: third-party, do
  not edit or reformat

## The protocol

vrpc-js is the reference implementation, its `docs/spec/protocol.md` is the
specification. This library speaks version 3 (`VRPC_PROTOCOL_VERSION`). Check
every change of topics or messages against it.

## Threads

The thread that calls `serve()` is the worker and runs all bound code, one call
at a time. A second thread runs MQTT and takes all decisions about calls.

- Bound code never runs on the MQTT thread, destructors included.
- The client (`_client`) is used on the MQTT thread only. From elsewhere use
  `publish()`.
- `LocalFactory` is shared: its mutex is never held while bound code runs.

## Tests

| Command | What it covers |
| --- | --- |
| `test/adapter/test.sh` | types, overloads, callbacks, errors, instances, every macro |
| `test/meta/test.sh` | which functions are declared to change nothing |
| `test/worker/test.sh` | threads, hooks, command line and options |
| `cmake -S test -B build && cmake --build build && ctest --test-dir build` | the three above through the CMake target |
| `test/windows/test.sh` | the same for Windows, 32 and 64 bit, MinGW and Wine in Docker |
| `test/agent/test.sh` | an agent and a broker: what is on the wire, and the JavaScript client. Needs Node.js, and mosquitto or Docker |

The scripts for adapter and worker take compiler flags, e.g.
`-g -fsanitize=address,undefined`. `test/agent/test.sh` takes them from
`CXXFLAGS`, and arguments for mocha, e.g. `--grep isolated`.

C++ tests use doctest (`test/doctest`, third-party). Specs in `test/agent/spec`
check messages in plain MQTT (`harness.js`); only `client.spec.js` uses vrpc-js.
A new feature needs a test that fails without it.

`-fsanitize=thread` needs `setarch -R` in front where the kernel randomizes
more address bits than GCC 13 knows.

Windows matters: Visual Studio builds run in CI only, so look at that job after
a push. Guard Windows code with `_WIN32`, not with `_MSC_VER`.

## Style

`clang-format` with the repository's `.clang-format`, for the files touched.
C++14 only. Comments say why, not what.

## Releasing

1. Version in `include/vrpc/adapter.hpp` (`VRPC_VERSION_*`), twice in
   `CMakeLists.txt`, and once in `README.md` (`GIT_TAG`, the latest tag until
   then)
2. `CHANGELOG.md`: what a user of the library notices, with the date
3. All tests above
4. Tag `v<version>` on master

Work happens on master. Commit only when the maintainer says so; pushing is
theirs.
