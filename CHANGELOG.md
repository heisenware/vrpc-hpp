# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

## [3.2.0] - Dec 16 2026

### Added

- **A const member function declares that calling it changes nothing**: its meta data carries `"nosideeffects": true` (VRPC protocol, section 16.3), by the language's own promise - `VRPC_CONST_MEMBER_FUNCTION`, `VRPC_VOID_MEMBER_FUNCTION_CONST` and the documented variant alike. A broker that reads class infos can then let a connection call exactly such functions.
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

### Fixed

- **A constructor that throws ended the agent**: the caller gets the error now.
- **A result that is not UTF-8 ended the agent**, e.g. an umlaut in ISO 8859-1: the caller gets an error now.
- **A malformed message ended the agent**: it is ignored with a warning now.
- **Instances could not be reached after a reconnect**: the agent subscribed the topics of static functions again, but not those of existing instances.
- **An exception not derived from `std::exception` ended the agent**: the caller gets `Unknown exception` now.
- **Deleting an instance did not unsubscribe its topics**, and an isolated instance that its client had deleted was still deleted when that client went offline - even if the name belonged to another instance by then.
- **`--no-bestEffort` read an uninitialized value**: it stands for QoS 1 now.
- **Callbacks from another thread wrote to the connection unsynchronized**: the MQTT thread sends them now.
- **A documented function with four or more parameters did not compile**: the fourth parameter's name was spelled `A4NAme` in the `_X` macros.

## [1.0.0] - Sep 29 2025

This is the first official release of vrpc-hpp