# vrpc-hpp

Header-only C++14 library that makes existing C++ code callable over MQTT.
Public repository: no customer names, hosts or internals in code, docs or
commit messages.

- `include/vrpc/adapter.hpp`: macros that bind code, `LocalFactory` that keeps
  and calls it
- `include/vrpc/events.hpp`: the book of who listens to which event
- `include/vrpc/registration.hpp`: what an event function may return, for users'
  classes to include
- `include/vrpc/agent.hpp`: `VrpcAgent`, the MQTT side
- `include/vrpc/{boost,mqtt,json.hpp,mqtt.hpp}`, `test/doctest`: third-party
  (`include/vrpc/THIRD_PARTY.md`), do not edit or reformat

How the library is used is described in `README.md`, `docs/adapter.md` (binding
code) and `docs/agent.md` (the agent and its options). Start there when you want to
write an agent rather than change the library.

## The protocol

vrpc-js is the reference implementation, its
[docs/spec/protocol.md](https://github.com/heisenware/vrpc-js/blob/master/docs/spec/protocol.md)
is the specification. This library speaks version 4 (`VRPC_PROTOCOL_VERSION`).
Check every change of topics or messages against it.

## Threads

The thread that calls `serve()` is the worker and runs all bound code, one call
at a time. A second thread runs MQTT and takes all decisions about calls.

- Bound code never runs on the MQTT thread, destructors included.
- The client (`_client`) is used on the MQTT thread only. From elsewhere use
  `publish()`.
- Nothing may keep the MQTT thread: connecting is asynchronous, and nothing is
  sent before the broker accepted the connection (`send()`).
- `LocalFactory` and its events are shared: no mutex is held while bound code
  runs or a message is sent. Listeners may be called by any thread.

## Tests

| Command | What it covers |
| --- | --- |
| `test/adapter/test.sh` | types, overloads, callbacks, errors, instances, events, every macro, what `docs/adapter.md` promises |
| `test/meta/test.sh` | which functions are declared to change nothing |
| `test/worker/test.sh` | threads, hooks, command line and options |
| `cmake -S test -B build && cmake --build build && ctest --test-dir build` | the three above through the CMake target |
| `test/package/test.sh` | an installed library, `find_package(vrpc)`, plugins |
| `test/windows/test.sh` | the first three for Windows, 32 and 64 bit, MinGW and Wine in Docker |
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
a push. By default it looks names in templates up when they are used, not where
they are written. Clang can do the same, try that before:
`CXX=clang++ test/adapter/test.sh -fdelayed-template-parsing`. Guard Windows code
with `_WIN32`, not with `_MSC_VER`.

## Style

`clang-format` with the repository's `.clang-format`, for the files touched.
C++14 only. Our headers compile without warnings with `-Wall -Wextra -Wpedantic`.
Comments say why, not what.

## Releasing

1. Version in `include/vrpc/adapter.hpp` (`VRPC_VERSION_*`), twice in
   `CMakeLists.txt`, and once in `README.md` (`GIT_TAG`). The docs describe the
   upcoming version.
2. `CHANGELOG.md`: what a user of the library notices, with the date
3. All tests above
4. Tag `v<version>` on master

Work happens on master. Commit only when the maintainer says so; pushing is
theirs.
