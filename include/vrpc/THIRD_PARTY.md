# Third-party software in this folder

vrpc-hpp itself is released under the MIT License, which `adapter.hpp` carries.
These parts come from others:

| Part | What it is | License |
| --- | --- | --- |
| `boost/` | the headers of [Boost](https://www.boost.org) 1.91 that are needed here | Boost Software License 1.0, `LICENSE_1_0.txt` |
| `mqtt/`, `mqtt.hpp` | [mqtt_cpp](https://github.com/redboltz/mqtt_cpp) by Takatoshi Kondo, with adapted include paths and logging | Boost Software License 1.0, `LICENSE_1_0.txt` |
| `json.hpp` | [JSON for Modern C++](https://github.com/nlohmann/json) 3.10.4 by Niels Lohmann, with its names moved to the `vrpc` namespace, and `adl_serializer` adapted to that | MIT License, at the top of the file |
