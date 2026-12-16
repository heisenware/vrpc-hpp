# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

## [3.2.0] - Dec 16 2026

### Added

- **A const member function declares that calling it changes nothing**: its meta data carries `"nosideeffects": true` (VRPC protocol, section 16.3), by the language's own promise - `VRPC_CONST_MEMBER_FUNCTION`, `VRPC_VOID_MEMBER_FUNCTION_CONST` and the documented variant alike. A broker that reads class infos can then let a connection call exactly such functions.
- **`VRPC_CONST_MEMBER_FUNCTION_X`**: a const member function with documentation. The variants existed inside the header, but no public macro reached them.
- **`VRPC_SIDE_EFFECTS(Klass, Function)`**: for a const member function that acts nonetheless - on a device behind a pointer member, say - no overload of the name is declared.

### Fixed

- **A documented function with four or more parameters did not compile**: the fourth parameter's name was spelled `A4NAme` in the `_X` macros.

## [1.0.0] - Sep 29 2025

This is the first official release of vrpc-hpp