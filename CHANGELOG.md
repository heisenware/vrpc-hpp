# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

## [3.2.0] - Dec 16 2026

### Added

- **A const member function declares that calling it changes nothing**: its meta data carries `"nosideeffects": true` (VRPC protocol, section 16.3), by the language's own promise - `VRPC_CONST_MEMBER_FUNCTION`, `VRPC_VOID_MEMBER_FUNCTION_CONST` and the documented variant alike. An overload of the same signature that is not const takes the declaration back. A broker that reads class infos can then let a connection call exactly such functions.
- **`VRPC_CONST_MEMBER_FUNCTION_X`**: a const member function with documentation. The variants existed inside the header, but no public macro reached them.
- **`VRPC_SIDE_EFFECTS(Klass, Function)`**: for a const member function that acts nonetheless - on a device behind a pointer member, say - no overload of the name is declared.
- **A call that blocks does not take the agent offline any more** (#4): a bound function ran on the thread that also keeps the MQTT connection. One that took longer than the keepalive lost the connection, and its caller never got an answer. MQTT has a thread of its own now. Bound code still runs on the thread that calls `serve()`, one call at a time, so libraries that are bound to a thread work as before.
- **`call_timeout`** (`--call-timeout`): a call that runs longer is answered with an error. Until it returns, other calls are answered as busy instead of waiting behind it.
- **`max_queued_calls`** (`--max-queued-calls`): how many calls may wait.
- **`stuck_after`** and **`on_stuck`** (`--stuck-after`): a call that runs longer ends the process with exit code 70, for a service manager to restart it.
- **`on_worker_start`** and **`on_worker_stop`**: run on the thread that executes the calls, e.g. to initialize COM.
- **`from_commandline(argc, argv, options)`**: sets in the program what the command line does not say.

### Changed

- The agent does not print its password any more when it starts.
- `--version` prints the version of the library. It always printed 3.0.0.
- **A number that does not fit its parameter is an error**: 3000000000 arrived as -1294967296 at an `int`, and 1.9 as 1. This holds within containers and types of `VRPC_DEFINE_TYPE`, too. 2.0 still is a 2.
- **An isolated instance belongs to the connection that created it** (protocol, INST-3): everybody who knew its name could call and delete it.
- **An instance stays shared or isolated**: creating it as the other kind is an error. Creating one that exists ignores the arguments, also those no constructor takes.
- **An instance is deleted through its own class**: deleting it through another one is an error.
- **An instance can not be named like a class** (protocol, TOP-4), and not with `/`, `+`, `#`, `*` or a control character: creating it is answered with an error. Deleting an instance that was named like a class made the class unreachable until the agent was restarted.
- **Answers carry the result or the error, the request's id and the protocol version, nothing else**. They repeated the whole request, arguments included, and the same went for callbacks and events. An error is an object `{ message }` instead of a text, as JavaScript agents send it since long. The answer of a function that returns nothing has no result instead of `null`.
- **Only clients of its own domain are answered**, and an event has to lie below the connection id of who asks for it (protocol, MSG-2 and EV-1): a request could make an agent publish anywhere. All versions of vrpc-js and vrpc-py comply, vrpc-js before 3.7 except for its events.
- **The names of domain and agent are checked**: `/`, `+`, `#`, `*` and control characters are refused.
- **A broker needs its scheme**, also with a port: `localhost:1883` connected to another host than `localhost`.

### Fixed

- **The macros work with Visual Studio** as they do elsewhere. The forms that name the number of their arguments, e.g. `_VRPC_MEMBER_FUNCTION_5`, are not needed any more, and still work.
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
- The agent's info told its version only while it was online.
- **A malformed message ended the agent**: it is ignored with a warning now.
- **Instances could not be reached after a reconnect**: the agent subscribed the topics of static functions again, but not those of existing instances.
- **An exception not derived from `std::exception` ended the agent**: the caller gets `Unknown exception` now.
- **Deleting an instance did not unsubscribe its topics**, and an isolated instance that its client had deleted was still deleted when that client went offline - even if the name belonged to another instance by then.
- **`--no-bestEffort` read an uninitialized value**: it stands for QoS 1 now.
- **Callbacks from another thread wrote to the connection unsynchronized**: the MQTT thread sends them now.
- **A documented function with four or more parameters did not compile**: the fourth parameter's name was spelled `A4NAme` in the `_X` macros.

## [1.0.0] - Sep 29 2025

This is the first official release of vrpc-hpp