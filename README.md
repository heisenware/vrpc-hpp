# VRPC C++ Agent

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![C++14](https://img.shields.io/badge/C++-14-blue.svg)](https://isocpp.org/)
[![CI](https://github.com/heisenware/vrpc-hpp/actions/workflows/ci.yml/badge.svg)](https://github.com/heisenware/vrpc-hpp/actions/workflows/ci.yml)

**Stop writing API boilerplate.** VRPC (Variadic Remote Procedure Call) allows you to call C++, Node.js, Python, and Arduino classes across any network as if they were local objects. It is perfect for microservices, IoT edge devices, and directly driving React frontends—without the need for REST, GraphQL, or WebSocket boilerplate.

This repository provides the **C++ Agent**, allowing you to non-intrusively bind your existing C++ code and make it remotely controllable in minutes.

---

## Why VRPC for C++?

- **Zero Boilerplate:** No IDL files (like Protobuf or gRPC), no route definitions, and no payload parsing. Just use simple macros to register your class, and VRPC instantly makes its public methods remotely callable.
- **Native Event Proxies:** Don't just fetch data—stream it. VRPC transparently proxies C++ callbacks across the network. When your C++ edge device emits a hardware event, your React UI or Node.js backend updates instantly.
- **MQTT-Powered NAT Traversal:** Built on top of robust MQTT, VRPC agents make outbound connections to your broker. No open firewall ports, no complex reverse proxies, and perfect resilience on unstable edge networks.
- **Header-Only Core:** The binding adapter is lightweight and highly template-driven, seamlessly handling variadic arguments and complex data types via JSON serialization.

## Requirements

- A C++14 compiler. Tested are GCC and Clang on Linux (glibc and musl), Visual Studio and MinGW-w64 on Windows (32 and 64 bit).
- An MQTT broker, e.g. Mosquitto
- OpenSSL for encrypted connections, CMake 3.14 to build as described below

Everything else comes along: Boost, an MQTT client and a JSON library, all of them headers only.

## Quick Start

With VRPC, making a C++ class remotely accessible requires almost zero changes to your actual business logic. As a modern header-only library, integrating it into your project is trivial.

### 1. Integrate via CMake

Add `vrpc-hpp` to your `CMakeLists.txt` using `FetchContent`. The Boost headers it needs are bundled. If your system has Boost 1.71 or newer, its headers are used instead, so that no two versions meet in one program.

```cmake
cmake_minimum_required(VERSION 3.14)
project(vrpc_example LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(
  vrpc
  GIT_REPOSITORY https://github.com/heisenware/vrpc-hpp.git
  GIT_TAG        v3.2.0
)
FetchContent_MakeAvailable(vrpc)

add_executable(my_vrpc_agent main.cpp adapter.cpp)

# Link your target against vrpc::vrpc
# (This automatically configures include paths, Boost, and threading!)
target_link_libraries(my_vrpc_agent PRIVATE vrpc::vrpc)
```

### 2. Write your C++ Class

```cpp
// Foo.hpp
#include <functional>
#include <map>
#include <vrpc/registration.hpp>

class Foo {
  int _value;
  int _next = 0;
  std::map<int, std::function<void(int)>> _listeners;

public:
  Foo(int initial_value) : _value(initial_value) {}

  int increment() {
    ++_value;
    for (const auto& entry : _listeners) entry.second(_value);
    return _value;
  }

  // VRPC supports events out of the box! This is called once, however many
  // clients listen.
  vrpc::Registration onValue(const std::function<void(int)>& listener) {
    const int id = _next++;
    _listeners[id] = listener;
    return vrpc::Registration(
        [this, id] { _listeners.erase(id); },     // when nobody listens any more
        [this, listener] { listener(_value); });  // greets everybody who begins to
  }
};
```

Existing classes whose functions just take a listener and return nothing work as
they are. [docs/adapter.md](docs/adapter.md#events) tells when a `Registration`
is worth it.

### 3. Bind it using VRPC

```cpp
// adapter.cpp
#include <vrpc/adapter.hpp>
#include "Foo.hpp"

namespace vrpc {

// Bind the constructor
VRPC_CTOR(Foo, int)

// Bind the member functions
VRPC_MEMBER_FUNCTION(Foo, int, increment)
VRPC_MEMBER_FUNCTION(Foo, Registration, onValue, VRPC_CALLBACK(int))

}  // namespace vrpc
```

The agent is all that is left to write:

```cpp
// main.cpp
#include <vrpc/agent.hpp>

int main(int argc, char** argv) {
  auto agent = vrpc::VrpcAgent::from_commandline(argc, argv);
  if (agent) agent->serve();
}
```

### 4. Build and Start the Agent

VRPC is designed for the modern web and uses TLS/SSL to connect securely to your broker (`mqtts://` or `ssl://`). This requires OpenSSL.

**1. Install OpenSSL:**

- **Linux (Ubuntu/Debian):** `sudo apt-get install libssl-dev`
- **Linux (Alpine):** `apk add openssl-dev`
- **Windows (via vcpkg):** `vcpkg install openssl:x64-windows`

**2. Configure and Build:**
Tell CMake to enable TLS. (If on Windows, make sure to pass your vcpkg toolchain file so CMake finds OpenSSL).

```bash
mkdir build && cd build
cmake .. -DVRPC_WITH_TLS=ON
make

# Start the agent and connect securely!
./my_vrpc_agent -d my_domain -a cpp_edge_device -b mqtts://broker.hivemq.com:8883 --verify-broker
```

`broker.hivemq.com` is a public test broker and the default of agents and clients. Anybody can call an agent there and read what travels: use a domain of your own, and for anything real a broker of your own.

Without `--verify-broker` the connection is encrypted, but the agent does not check whether it really talks to your broker. For a broker with a certificate of your own use `--ca-file <file>`, see [the agent's documentation](docs/agent.md#the-connection).

_(Note: You can also force VRPC to use its bundled Boost headers by passing `-DVRPC_USE_BUNDLED_BOOST=ON` during configuration)._

### 5. Call it from Anywhere (e.g., Node.js / React)

Once your C++ agent is running, you can interact with it transparently from any VRPC client. Let's create a quick Node.js client!

**1. Set up a new Node.js project:**
Create a new directory and install the VRPC Javascript package.

```bash
mkdir vrpc-client && cd vrpc-client
npm install vrpc
```

**2. Create the client code (`index.js`):**

```javascript
const { VrpcClient } = require('vrpc')

async function main() {
  const client = new VrpcClient({ domain: 'my_domain' })

  await client.connect()

  // Create a remote instance of your C++ class
  const foo = await client.create({
    agent: 'cpp_edge_device',
    className: 'Foo',
    args: [41]
  })

  // Listen to C++ events across the network!
  await foo.onValue(val => {
    console.log(`C++ emitted: ${val}`) // 41, then 42
  })

  // Call functions natively
  const result = await foo.increment()
  console.log(result) // 42
}

main().catch(console.error)
```

**3. Run the client:**

```bash
node index.js
```

It keeps listening until you stop it.

## The VRPC Ecosystem

Write your performance-critical code in **C++**, your data-science scripts in **Python**, your business logic in **Node.js**, and your IoT firmware on **Arduino**. Call them all identically.

- [VRPC for Node.js / Browser](https://github.com/heisenware/vrpc-js)
- [VRPC for Python](https://github.com/heisenware/vrpc-py)
- [VRPC for Arduino / ESP32](https://github.com/heisenware/vrpc-arduino)
- [VRPC for React](https://github.com/heisenware/vrpc-react)

## Documentation

- [Binding your code](docs/adapter.md): all macros, what callers may send, instances and events
- [The agent](docs/agent.md): its options, the connection, and calls that block
- Examples: [a first agent](examples/01-foo/README.md) and [a more realistic one](examples/02-bar/README.md)
- [vrpc.io/docs](https://vrpc.io/docs): how VRPC works, clients, and security

## Contributing

Bug reports, suggestions and small fixes are welcome, see [CONTRIBUTING.md](CONTRIBUTING.md). Please report security issues privately, as [SECURITY.md](SECURITY.md) describes. [AGENTS.md](AGENTS.md) introduces people and AI assistants to the code and its tests.

## License

VRPC is released under the [MIT License](LICENSE). The bundled libraries keep [their own licenses](include/vrpc/THIRD_PARTY.md), which are as permissive.
