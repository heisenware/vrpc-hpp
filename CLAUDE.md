# vrpc-hpp

Header-only C++14 library that makes existing C++ code callable over MQTT.
Public repository: no customer names, hosts or internals in code, docs or
commit messages.

- `include/vrpc/adapter.hpp`: macros that bind code, `LocalFactory` that keeps
  and calls it
- `include/vrpc/agent.hpp`: `VrpcAgent`, the MQTT side
- `include/vrpc/{boost,mqtt,json.hpp,mqtt.hpp}`: third-party, do not edit or
  reformat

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
| `test/meta/test.sh` | meta data, no broker |
| `test/worker/test.sh` | threads, hooks, command line, no broker. Takes compiler flags, e.g. `-g -fsanitize=address,undefined` |
| `cmake -S test -B build && cmake --build build && ctest --test-dir build` | both of them through the CMake target |
| `test/windows/test.sh` | both of them for Windows, 32 and 64 bit, MinGW and Wine in Docker |
| `test/agent/test.sh` | agents, broker and the JavaScript client in Docker |

`-fsanitize=thread` needs `setarch -R` in front where the kernel randomizes
more address bits than GCC 13 knows.

Windows matters: Visual Studio builds run in CI only, so look at that job after
a push. Guard Windows code with `_WIN32`, not with `_MSC_VER`.

## Style

`clang-format` with the repository's `.clang-format`, for the files touched.
C++14 only. Comments say why, not what.

## Releasing

1. Version in `include/vrpc/adapter.hpp` (`VRPC_VERSION_*`) and twice in
   `CMakeLists.txt`
2. `CHANGELOG.md`: what a user of the library notices, with the date
3. All tests above
4. Tag `v<version>` on master

Work happens on master. Commit only when the maintainer says so; pushing is
theirs.
