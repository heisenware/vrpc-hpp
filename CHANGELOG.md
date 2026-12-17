# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

## [3.2.0] - 2026-12-17

This version speaks protocol 4 of VRPC, as vrpc-js does since 3.15.0. Clients of protocol 3 keep working with it, vrpc-js before 3.7 except for its events.

### Added

- **An event function is called once, however many clients listen**: each client used to add a listener of its own, that was called forever, also when the client was long gone. Now one listener serves all, and the subscriptions of a client go with it.
- **`vrpc::Registration`** (`<vrpc/registration.hpp>`): what an event function may return to let go of its listener when nobody listens any more, and to greet those who begin to. See "Events" in docs/adapter.md.
- **All instances can be called at once** (`callAll`), or those a selection has (protocol, section 11). Events of all instances need a single subscription. Without a selection such a call was not answered before.
- **Subscriptions survive**: clients of protocol 4 renew them when the agent was restarted, and hear of every event once.
- **Registrations can be listed and ended** by clients, and everybody who listened is told.
- **The broker's certificate can be checked**: `--verify-broker` (`verify_broker`) accepts a broker only with a valid certificate for its host name, `--ca-file` (`ca_file`) names the certificates to trust. Still off by default, but an agent that does not check warns when it starts.
- **Clients that leave while the agent has no connection are noticed**: their isolated instances and subscriptions used to stay forever. Once it is back the agent asks clients whether they are still there, and gives them 90 seconds (`presence_window`). Needs clients that can answer, vrpc-js from 3.20.0 on.
- **Refused subscriptions are tried again** until the broker grants them, and reported. An agent whose broker could not check permissions for a moment looked online and did not answer until its next connect.
- **A const member function declares that calling it changes nothing**: its meta data carries `"nosideeffects": true` (VRPC protocol, section 16.3), by the language's own promise - `VRPC_CONST_MEMBER_FUNCTION`, `VRPC_VOID_MEMBER_FUNCTION_CONST` and the documented variant alike. An overload of the same signature that is not const takes the declaration back. A broker that reads class infos can then let a connection call exactly such functions.
- **`find_package(vrpc)` works** after an installation, as the CMake file has always said. The bundled Boost is not installed when the system's is used, and projects that contain vrpc-hpp do not install it along with themselves (`VRPC_INSTALL`).
- **The agent's option `-l` (`plugin`) loads a plugin**: it was listed but had no effect. Needs Linux and `VRPC_WITH_DL`, an agent without refuses the option.
- **`VRPC_CONST_MEMBER_FUNCTION_X`**: a const member function with documentation. The variants existed inside the header, but no public macro reached them.
- **`VRPC_SIDE_EFFECTS(Klass, Function)`**: for a const member function that acts nonetheless - on a device behind a pointer member, say - no overload of the name is declared.
- **A call that blocks does not take the agent offline any more** (#4): a bound function ran on the thread that also keeps the MQTT connection. One that took longer than the keepalive lost the connection, and its caller never got an answer. MQTT has a thread of its own now. Bound code still runs on the thread that calls `serve()`, one call at a time, so libraries that are bound to a thread work as before.
- **`call_timeout`** (`--call-timeout`): a call that runs longer is answered with an error. Until it returns, other calls are answered as busy instead of waiting behind it.
- **`max_queued_calls`** (`--max-queued-calls`): how many calls may wait.
- **`stuck_after`** and **`on_stuck`** (`--stuck-after`): a call that runs longer ends the process with exit code 70, for a service manager to restart it.
- **`on_worker_start`** and **`on_worker_stop`**: run on the thread that executes the calls, e.g. to initialize COM.
- **`from_commandline(argc, argv, options)`**: sets in the program what the command line does not say.

### Changed

- **The default broker is `broker.hivemq.com`**, as in vrpc-js: `vrpc.io` is no broker any more, an agent without `-b` never connected. It is a public one, for trying things: anybody can call an agent there.
- The agent does not print its password any more when it starts.
- **Of the system's Boost only the headers are needed**, 1.71 or newer. CMake asked for compiled libraries nobody used, and took the bundled Boost without them.
- **Unnamed agents on Windows have another name**: `unknown-` instead of `unkown-`, and a number that tells the programs of a computer apart. Two of them used to push each other off the broker.
- `<vrpc/agent.hpp>` does not put `std::chrono_literals` into the global namespace any more. Code that writes `30s` outside the `vrpc` namespace has to do that itself.
- With TLS the agent tells the host name it looks for (SNI), which brokers behind a shared address need.
- An agent without TLS warns when the broker's address says `ssl://` or `mqtts://`: its connection is not encrypted.
- `--version` prints the version of the library. It always printed 3.0.0.
- **A number that does not fit its parameter is an error**: 3000000000 arrived as -1294967296 at an `int`, and 1.9 as 1. This holds within containers and types of `VRPC_DEFINE_TYPE`, too. 2.0 still is a 2.
- **An isolated instance belongs to the connection that created it** (protocol, INST-3): everybody who knew its name could call and delete it.
- **An instance stays shared or isolated**: creating it as the other kind is an error. Creating one that exists ignores the arguments, also those no constructor takes.
- **An instance is deleted through its own class**: deleting it through another one is an error.
- **An instance can not be named like a class** (protocol, TOP-4), and not with `/`, `+`, `#`, `*` or a control character: creating it is answered with an error. Deleting an instance that was named like a class made the class unreachable until the agent was restarted.
- **Answers carry the result or the error, the request's id and the protocol version, nothing else**. They repeated the whole request, arguments included, and the same went for callbacks and events. An error is an object `{ message }` instead of a text, as JavaScript agents send it since long. The answer of a function that returns nothing has no result instead of `null`.
- **Only clients of its own domain are answered**, and an event has to lie below the connection id of who asks for it (protocol, MSG-2 and EV-1): a request could make an agent publish anywhere. All versions of vrpc-js and vrpc-py comply, vrpc-js before 3.7 except for its events.
- **A function that calls its listener right away reaches the first client only**, as it is not called again for the others. Return a `vrpc::Registration` with a greeting instead.
- **Functions named like a remover are not called with a listener of a client**: `off`, `removeListener`, `off<Name>` and `removeAllListeners` withdraw the client's own subscriptions.
- **An overload for a text and one for a callback are told apart** by the argument.
- **The names of domain and agent are checked**: `/`, `+`, `#`, `*` and control characters are refused.
- **A broker needs its scheme**, also with a port: `localhost:1883` connected to another host than `localhost`.

### Fixed

- **Custom types work with Visual Studio**: `VRPC_DEFINE_TYPE` in the `vrpc` namespace, where the documentation wants it, did not compile with its default settings.
- **`<vrpc/agent.hpp>` can be included more than once** in a file.
- The headers of this library compile without warnings with `-Wall -Wextra -Wpedantic`, with C++20 as well.
- The license of Boost and mqtt_cpp is included, as it asks for.
- **The macros work with Visual Studio** as they do elsewhere. The forms that name the number of their arguments, e.g. `_VRPC_MEMBER_FUNCTION_5`, are not needed any more, and still work.
- **A broker that fell silent kept the agent offline**: a connection that ended without a word - an unplugged cable, a firewall - was not noticed for minutes, if at all, and one that was accepted but never answered not at all. The agent connects anew now.
- **Classes of an earlier version stayed visible**: when a program does not offer a class any more, its description is removed from the broker.
- **An instance named `#` took the agent offline**, as did every other name that can not be part of an MQTT topic, and a request from a sender that is none.
- **The agent announced itself before it could be called**: calls sent at once were lost. It waits until the broker has answered all subscriptions now.
- **Overloads for `int` and `double` replaced each other**: the value decides now, 1 goes to the `int` and 1.5 to the `double`. The same holds for other overloads JSON has one type for, e.g. `std::vector<int>` and `std::vector<std::string>`.
- **A class with nothing but static functions was not offered.**
- **A callback without arguments** sent `null` instead of an empty list, as did the meta data of a documented function without parameters. A class without documentation has an empty object as meta data.
- **The default agent name was random without a login**, e.g. in a container or a service. It names the user the agent runs as now.
- **A constructor that throws ended the agent**: the caller gets the error now.
- **A result that is not UTF-8 ended the agent**, e.g. an umlaut in ISO 8859-1: the caller gets an error now. A callback with such a text threw into the code that called it.
- **An isolated instance stayed forever when its client left before it was created**, e.g. because it waited for a call that blocks.
- **Instances the program itself creates or deletes while the agent is online** were offered and withdrawn only after the next connect.
- Class infos are published when something changed, and not for every create and delete.
- **A function that an instance does not have was not answered**, its caller waited for nothing. An error that says the arguments do not fit names those that do.
- **A callback called by several threads at once** could mix up its arguments.
- **Callbacks of a deleted instance** went on when somebody else had kept them.
- The agent's info told its version only while it was online.
- **A malformed message ended the agent**: it is ignored with a warning now.
- **Instances could not be reached after a reconnect**: the agent subscribed the topics of static functions again, but not those of existing instances.
- **An exception not derived from `std::exception` ended the agent**: the caller gets `Unknown exception` now.
- **Deleting an instance did not unsubscribe its topics**, and an isolated instance that its client had deleted was still deleted when that client went offline - even if the name belonged to another instance by then.
- **`--no-bestEffort` read an uninitialized value**: it stands for QoS 1 now.
- **Callbacks from another thread wrote to the connection unsynchronized**: the MQTT thread sends them now.
- **A documented function with four or more parameters did not compile**: the fourth parameter's name was spelled `A4NAme` in the `_X` macros.

## [3.1.3] - 2026-06-09

### Fixed

- Compilation on Windows

## [3.1.2] - 2026-06-09

### Fixed

- Compilation, which 3.1.1 had broken

## [3.1.1] - 2026-06-09

### Changed

- The compiler attribute `used` is gone, which Visual Studio does not know

## [3.1.0] - 2026-06-09

### Added

- Integration via CMake, and a bundled Boost

### Changed

- The headers are in `include/vrpc`
- Adapted to vrpc-js

### Fixed

- Compilation problems on Windows

## [1.0.0] - Sep 29 2025

This is the first official release of vrpc-hpp