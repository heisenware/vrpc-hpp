# Example 1 - "Foo'ed again"

This is a very simple example demonstrating the basic steps needed to
make existing C++ code remotely callable.

> In order to follow this example from scratch, create a new directory (e.g.
> vrpc-foo-agent) and cd into it.
>
> ```bash
> mkdir vrpc-foo-agent
> cd vrpc-foo-agent
> ```
>
> Next, get the VRPC headers:
>
> ```bash
> git clone --depth 1 https://github.com/heisenware/vrpc-hpp.git
> cp -r vrpc-hpp/include/vrpc .
> ```
>
> Finally create a directory `src` and you are good to go.

## STEP 1: Existing C++ code

We pretend that the code below already existed and should be made remotely
accessible.

*src/Foo.hpp*

```cpp
class Foo {
  int _value = 0;

 public:
  Foo() = default;

  int getValue() const { return _value; }

  void setValue(int value) { _value = value; }
};
```

## STEP 2: Make it accessible from remote

We are going to produce an executable that starts an agent and sits waiting
until it receives remote requests to call functions. Hence, we have to provide
a `main.cpp` file.

*src/main.cpp*

```cpp
#include <vrpc/adapter.hpp>
#include <vrpc/agent.hpp>

#include "Foo.hpp"

// always define the adapter macros in the vrpc namespace
namespace vrpc {

// Adapt constructor
// Needs: class, [arg1-type, [arg2-type...]]
VRPC_CTOR(Foo);

// Adapt const member function
// Needs: class, return-type, function, [arg1-type, [arg2-type...]]
VRPC_CONST_MEMBER_FUNCTION(Foo, int, getValue)

// Adapt non-const member function
// Needs: class, return-type, function, [arg1-type, [arg2-type...]]
VRPC_MEMBER_FUNCTION(Foo, void, setValue, int)
}  // namespace vrpc

int main(int argc, char** argv) {
  auto agent = vrpc::VrpcAgent::from_commandline(argc, argv);
  if (agent) agent->serve();
  return EXIT_SUCCESS;
}
```

Making functions remotely available takes nothing more than filling in some
macros. See the reference documentation for all details.

**IMPORTANT**: Always define the macros in the `vrpc` namespace.

## STEP 3: Compilation

This very simple example can be compiled using a single command. Make sure you
are sitting in the root of the example directory, then run:

```bash
g++ -std=c++14 -I. -Ivrpc/boost -pthread -o vrpc-foo-agent src/main.cpp
```

As you can see we are telling the compiler to add the current working directory
to the include path. This is needed to find the VRPC headers in the `vrpc`
folder. That's already it! After some time your agent should be built and be
ready to use.

Run it, and choose a domain nobody else has in place of `my-domain`:

```bash
./vrpc-foo-agent -d my-domain -a foo-agent
```

Once you see the line

```bash
Connecting to message broker... [OK]
```

appearing in your terminal, you made it and your C++ code is remotely callable!

> **NOTE**
>
> Agents and clients use the public test broker `broker.hivemq.com` unless they
> are told otherwise. Anybody can call your code there and read what travels.
> That is convenient for an example like this, and not an option for anything
> else: see "Use a broker of your own" below.

## STEP 4: Call it

From any language VRPC has a client for, here from Node.js:

```bash
npm install vrpc
```

*client.js*

```javascript
const { VrpcClient } = require('vrpc')

async function main () {
  const client = new VrpcClient({ domain: 'my-domain' })
  await client.connect()

  const foo = await client.create({ agent: 'foo-agent', className: 'Foo' })
  await foo.setValue(42)
  console.log(await foo.getValue()) // 42

  await client.end()
}

main()
```

```bash
node client.js
```

## Encrypt the connection

With OpenSSL the agent can use TLS:

```bash
g++ -std=c++14 -I. -Ivrpc/boost -DVRPC_USE_TLS -pthread -o vrpc-foo-agent src/main.cpp -lssl -lcrypto
./vrpc-foo-agent -d my-domain -a foo-agent --verify-broker
```

`--verify-broker` makes sure that it really is the broker who answers. See
[the agent's documentation](../../docs/agent.md#the-connection) for brokers with a
certificate of your own.

## Use a broker of your own

Any MQTT broker will do. To run Mosquitto on your computer, reachable from there
only:

```bash
docker run --rm -p 127.0.0.1:1883:1883 eclipse-mosquitto:2 mosquitto -c /mosquitto-no-auth.conf
```

Then tell the agent

```bash
./vrpc-foo-agent -d my-domain -a foo-agent -b mqtt://localhost:1883
```

and the client:

```javascript
const client = new VrpcClient({
  domain: 'my-domain',
  broker: 'mqtt://localhost:1883'
})
```

A broker that asks who connects gets its answer from `-u <user> -p <password>`,
and from `username` and `password` of the client. See
[Security](https://vrpc.io/docs/guides/security) for how a broker controls who may
call what.
