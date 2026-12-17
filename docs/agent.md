# C++ Agent

- Defined in header `<vrpc/agent.hpp>`
- Provides class: `vrpc::VrpcAgent`

The `vrpc::VrpcAgent` establishes a connection to an MQTT broker and makes
all classes and functions that are bound (see [Binding your code](adapter.md))
remotely available.

* * *

## Options Struct


```cpp
struct Options {
  std::string agent;
  std::string username;
  std::string password;
  std::string version;
  std::string plugin;
  std::string domain = "vrpc";
  bool best_effort = true;
  // without TLS: "mqtt://broker.hivemq.com:1883"
  std::string broker = "mqtts://broker.hivemq.com:8883";

  // see "The connection"
  bool verify_broker = false;
  std::string ca_file;
  std::chrono::milliseconds presence_window = std::chrono::seconds(90);

  // see "Calls that block"
  std::function<void()> on_worker_start;
  std::function<void()> on_worker_stop;
  std::chrono::milliseconds call_timeout{0};
  std::size_t max_queued_calls = 0;
  std::chrono::milliseconds stuck_after{0};
  std::function<bool(const CallInfo&)> on_stuck;
};
```

Simple struct holding configuration options needed for `VrpcAgent` construction.

`broker` needs a scheme: `ssl://` or `mqtts://` for TLS, otherwise `tcp://` or
`mqtt://`. The default is a public test broker, the same as in vrpc-js: anybody
can call an agent there and read what travels. Use a broker of your own for
anything real. An agent without a name is named
`<user>-<path id>@<hostname>-<platform>-cpp`. Name agents explicitly in
production. The names of domain and agent must not contain `/`, `+`, `#`, `*` or
control characters.

`plugin` (`-l` on the command line) names a shared library with further bindings,
which is loaded when the agent is created. Only on Linux, and only if compiled with
`VRPC_WITH_DL`: in CMake `-DVRPC_WITH_DL=ON`, otherwise `-DVRPC_WITH_DL -rdynamic
-ldl`.

## The connection

With TLS the connection is encrypted, but by default **the agent does not check
who it talks to**, and says so when it starts. Anybody on the way could take the
broker's place, and read the password. These options prevent it:

| Option | Command line | Meaning |
| --- | --- | --- |
| `verify_broker` | `--verify-broker` | The broker needs a valid certificate for the host name in `broker`, from an authority the system trusts. |
| `ca_file` | `--ca-file <file>` | Trusts the certificates in this file (PEM) instead, e.g. that of a company's authority, or a broker's self-signed one. Implies `verify_broker`. |

A broker that does not pass is not told anything, the log has the reason, and the
agent tries again. What "the system trusts" is up to OpenSSL: usually the
certificates of the distribution, and on Windows those of the Windows certificate
store, for which OpenSSL 3.2 is needed. With an older one name a file.

Whatever ends the connection, the agent connects again after three seconds. A
broker that does not answer for 10 seconds while connecting, or for about 30
seconds later on, counts as lost.

Subscriptions a broker refuses are tried again until they are granted, after 1
second first and every 30 seconds in the end. Until then calls to those
functions do not arrive; the log names them.

What clients leave behind - isolated instances, subscriptions - goes when they
go. The agent does not hear of that while it has no connection itself. Once it is
back it asks those it has something of, and lets go of it when they do not answer
within `presence_window`. Zero turns that off. Clients that can not answer are
never judged; vrpc-js can from 3.20.0 on.

## What an agent answers

The agent answers clients of its own domain only, and publishes nothing but
below their connection ids. A broker that permits a client certain topics
therefore confines it to those instances and functions.

An exception of a bound function becomes the error its caller gets. Text in
results and callbacks has to be UTF-8, as JSON requires it: a result in another
encoding is answered with an error, and so is a callback to clients that know
how to handle it (protocol 4). Older ones do not hear of it.

## Calls that block

An agent works on two threads:

- The **worker** is the thread that calls `serve()`. Every bound constructor,
  function and destructor runs here, one at a time.
- The **MQTT thread** keeps the connection. It never runs a bound function.

A function may therefore block for as long as it likes: the agent stays online,
and the calls behind it wait. Objects that belong to a thread - COM objects of a
single-threaded apartment, the handles of many vendor libraries - are created,
used and released on the worker only.

By default a call may take forever. These options limit that:

| Option | Command line | Meaning |
| --- | --- | --- |
| `call_timeout` | `--call-timeout <seconds>` | A call that runs longer is answered with the error `call to 'Klass::function' timed out after N s`. C++ can not cancel it: it goes on, and its late result is dropped. Until it returns, all other calls - those waiting already included - are answered at once with an error that begins with `agent is busy` and are never executed. |
| `max_queued_calls` | `--max-queued-calls <n>` | While this many calls are waiting, further ones are answered with an error that begins with `agent is busy`. |
| `stuck_after` | `--stuck-after <seconds>` | A call that runs longer ends the process with exit code 70 (`VRPC_EXIT_CODE_STUCK`), without running destructors. Nothing else resets a library that does not return. Use it when a service manager (systemd, NSSM, Docker) restarts the agent. |
| `on_stuck` | | Is called on the MQTT thread before `stuck_after` ends the process. Return `true` to keep the process; it is asked again after another `stuck_after`. |

Two hooks run on the worker, e.g. for a library that is initialized per thread:

| Option | Meaning |
| --- | --- |
| `on_worker_start` | Runs before the agent connects. An exception leaves `serve()`. |
| `on_worker_stop` | Runs after the agent ended. All instances are deleted before, on the worker as well. |

```cpp
vrpc::VrpcAgent::Options options;
options.on_worker_start = [] {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
};
options.on_worker_stop = [] { CoUninitialize(); };
options.call_timeout = std::chrono::seconds(30);
options.stuck_after = std::chrono::minutes(5);

// The command line may change them and adds the rest
auto agent = vrpc::VrpcAgent::from_commandline(argc, argv, options);
if (agent) agent->serve();
```

A bound function may call the callbacks and listeners it was given from any
thread. Once their instance is deleted they are silent.

## Static functions

```cpp
std::shared_ptr<vrpc::VrpcAgent> vrpc::VrpcAgent::from_commandline( int argc, char** argv );
```

Creates a VrpcAgent instance from commandline parameters. The corresponding
arguments of the `main` function can simply be handed over.

**Parameters**

`argc` - Argument count

`argv` - Array of argument values

**Return Value**

Shared pointer to an VrpcAgent instance. Will be a null pointer in case
of wrong commandline arguments or if the help function was triggered.

* * *

```cpp
std::shared_ptr<vrpc::VrpcAgent> vrpc::VrpcAgent::from_commandline( int argc, char** argv, const Options& defaults );
```

As above. What the commandline does not say is taken from `defaults`.

* * *

```cpp
std::shared_ptr<vrpc::VrpcAgent> vrpc::VrpcAgent::create( const Options& options );
```

Creates a VrpcAgent instance from provided options.

**Parameters**

`options` - Option object providing configuration information

**Return Value**

Shared pointer to an VrpcAgent instance.

## Member functions

```cpp
void serve();
```

Tries to establish a connection to the configured MQTT broker and if successful
starts an underlying event-loop.

If not successful, `serve` tries re-connecting to the broker.

**NOTE**: This function blocks until `end` is called. The thread that calls it
executes all calls, see "Calls that block".

**Example**

```cpp
#include <vrpc/agent.hpp>

int main(int argc, char** argv) {
  auto agent = VrpcAgent::from_commandline(argc, argv);
  if (agent) agent->serve();
  return EXIT_SUCCESS;
}
```

* * *

```cpp
void end();
```

Takes the agent offline and lets `serve` return, once the call that is running
has returned. May be called from any thread, but not from a signal handler.
