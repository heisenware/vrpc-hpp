# C++ Adapter

- Defined in header `<vrpc/adapter.hpp>`
- Provides a set of macros to non-intrusively register existing code

When adapting existing C++ code, you must tell VRPC:

1. all classes and functions you want to use
2. all custom C++ data-types you want to expose

It is recommended to add the adapter code directly to the
file that implements the `main` function.

Put adapter macros and functions into the `vrpc` namespace:

```cpp
namespace vrpc {
  // Adapter code goes here
}
```

There they always find what they need: `required()` (see below), and the types you
expose, whatever namespace those are in. A class in a namespace is bound, and
called by clients, with its full name: `VRPC_CTOR(plant::Axis)`.

## Adapter Macros

VRPC basically uses only five different macro types to adapt existing code:

### 1. Constructors

```cpp
VRPC_CTOR(<className>, <args>)
```

Use this macro to register constructors with arguments. Repeat
this macro for all overloads you need.

### 2. Member functions

```cpp
VRPC_MEMBER_FUNCTION(<className>, <returnValue>, <functionName>[, <args>])
```

Use this macro to register class member functions. Repeat this macro for
all overloads you need.

For **const**ant member functions use:

```cpp
VRPC_CONST_MEMBER_FUNCTION(<className>, <returnValue>, <functionName>[, <args>])
```

### 3. Static functions

```cpp
VRPC_STATIC_FUNCTION(<className>, <returnValue>, <functionName>[, <args>])
```

  Use this macro to register static functions. Repeat this macro for all
  overloads you need.

### 4. Callbacks

```cpp
VRPC_CALLBACK(<args>)
```

Use this macro if an argument of a function you bind reflects a callback.
The provided arguments must match the expected signature of the callback. It stands
for `const std::function<void(<args>)>&`. If your function takes the callback by
value, write its type instead (through a `typedef` when there is a comma in it):

```cpp
VRPC_MEMBER_FUNCTION(Axis, void, onMove, std::function<void(double)>)
```

Functions that call back again and again are described in "Events" below.

### 5. Custom Types

```cpp
VRPC_DEFINE_TYPE(<type>, <member1>, <member2>, ...)
```

Use this macro to expose custom data types, such as structs.

### 6. Enumerations

An `enum` works as it is and travels as a number. To use names instead, add:

```cpp
VRPC_JSON_SERIALIZE_ENUM(Mode, {
  {Mode::manual, "manual"},
  {Mode::automatic, "automatic"}
})
```

A name that is not in the list counts as the first one.

### What can not be bound directly

- **Inherited functions.** A macro takes the class that declares the function. To
  offer a function of `Axis` with instances of `Machine`, bind a class of your own
  that derives from `Machine` and has a function that calls the inherited one. For
  `Machine`'s own functions the same holds: your class needs one for each function
  it offers.
- **Default arguments.** A caller has to pass every argument. An additional
  function with fewer parameters, again in a class of your own, offers the short
  form. Constructors need no such class: repeat `VRPC_CTOR` with fewer arguments.
- **Pointers and references to objects.** Results and arguments travel as copies.
  For a `std::shared_ptr` as result, provide a `to_json` function before the macros
  that need it (see "Adapting custom data types" for `Job` itself):

  ```cpp
  void to_json(json& j, const std::shared_ptr<Job>& job) {
    j = job ? json(*job) : json();  // null when there is none
  }
  ```
- **More than six arguments.** Use a custom type for them.

```cpp
// offers what Machine inherits, and moveTo(position) next to
// moveTo(position, speed)
class Robot : public Machine {
 public:
  using Machine::Machine;
  std::string name() const { return Machine::name(); }
  void moveTo(double position) { Machine::moveTo(position); }
  void moveTo(double position, double speed) { Machine::moveTo(position, speed); }
};
```

## What a caller may send

### Numbers

JSON has one type for all numbers, C++ has many. A call is answered with an
error when a number does not fit the parameter it is for: 3000000000 or 1.9 for
an `int`, -1 for an `unsigned`. This holds within containers and the members of
custom types, too. A whole number may be written as 2 or as 2.0, and a `double`
takes every number.

### Overloads

The arguments' JSON types decide which overload is called: `null`, `boolean`,
`number`, `string`, `array` or `object`. Where they are the same for several
overloads, the values decide. With

```cpp
VRPC_STATIC_FUNCTION(Scale, std::string, weigh, int)
VRPC_STATIC_FUNCTION(Scale, std::string, weigh, double)
```

1 calls the first, 1.5 the second one. When the values do not tell either, the
overload that is registered last is called. Callers see such overloads as one
function, `weigh-number`.

When no overload takes the arguments, the error names those there are, with the
types of all their arguments: `Could not find function: weigh-string, there is
weigh-number`. `moveTo-number, there is moveTo-number:number` means that the second
number is missing.

### Instance names

A name is refused when it is empty, contains `/`, `+`, `#`, `*` or a control
character, or is the name of a class. Instances your own program creates through
`LocalFactory` are treated alike.

## Shared and isolated instances

A client creates an instance either shared or isolated, in JavaScript with
`client.create({ agent, className, instance, args, isIsolated })`. Without the name
`instance` it gets a random one, without `isIsolated` it is shared:

- A **shared** instance is there for every client and is listed. Creating it
  again answers its name and changes nothing.
- An **isolated** instance belongs to the connection that created it. Nobody else
  can call or delete it, and it is deleted when that connection ends.

Your own program may create instances, too, with `LocalFactory::call` and a
request without a sender (`s`). They belong to nobody: every client can use them.
The agent offers them as soon as they are there, and withdraws those your program
deletes:

```cpp
vrpc::json request = {
  {"c", "Foo"}, {"f", "__createShared__"}, {"a", {"my-foo", 41}}
};
vrpc::LocalFactory::call(request);  // adds the result "r" or the error "e"
```

## Calling all instances

A client may call a function of all shared instances of a class at once, or of
those whose names match. This needs no binding of its own. In JavaScript:

```javascript
await client.callAll({
  agent: 'my-agent',
  className: 'Foo',
  functionName: 'increment',
  instances: 'line-*' // or a list of names and patterns, all if left out
})
// [{ id: 'line-1', val: 42 }, { id: 'line-2', err: { message: 'stuck' } }]
```

The instances are called one after the other. One that fails does not keep the
others from being called. Listeners and callbacks get the name of the instance as
their first argument.

That may take longer than clients usually wait for an answer: the agent confirms
the request at once, and the results follow when all instances are through.

## Adding function and parameter documentation

You may want to add function and parameter documentation to the bound functions
in order to help other users to understand how your API works.

This also is the only way to tell others about the **default values** of
arguments. They are documentation: a caller still has to pass every argument (see
"What can not be bound directly").

Use a `_X` suffix to the binding macro which then allows for the following input:

```cpp
VRPC_MEMBER_FUNCTION_X(
  <className>,
  <returnValue>, "<return value description>",
  <functionName>, "<function description>"[,
  <arg1>, "<arg name>", <defaultValue> | required(), "<arg description>"[,
  ...]]
)
```

To e.g. bind this member function of class `Foo`:

```cpp
bool hasUser(const std::string& username, bool onlyLocal = false);
```

use:

```cpp
VRPC_MEMBER_FUNCTION_X(
  Foo,
  bool, "returns true if user was found, false otherwise",
  hasUser, "checks whether a given user exists",
  const std::string&, "username", required(), "the username to be checked",
  bool, "onlyLocal", false, "set true to only check local users"
)
```

**NOTE** Whenever you are using the `_X` suffix you must fully document the
return value, the function and each argument. Use `""` where there is nothing to
say, e.g. for the result of a function that returns `void`.

Clients that want it get all this with the description of the class. In JavaScript
that is `meta` in the `class` event of a client made with `requiresSchema: true`.

A const member function takes `VRPC_CONST_MEMBER_FUNCTION_X` with the same
arguments.

## Declaring what changes nothing

A const member function is published as free of side effects: its meta data
carries `"nosideeffects": true`, and a broker that reads class infos can let a
connection call exactly such functions (VRPC protocol, section 16.3). Calling
it must change nothing another caller, a device or storage could observe. A
const member function that acts nonetheless - it drives a device through a
pointer member, say - takes the declaration back for every overload:

```cpp
VRPC_VOID_MEMBER_FUNCTION_CONST(Valve, open)
VRPC_SIDE_EFFECTS(Valve, open)
```

## Events

An event function takes a listener and calls it again and again. Name it `on`
followed by a capital letter, as clients recognize it by that:

```cpp
void onValue(const std::function<void(int)>& listener) {
  _listeners.push_back(listener);
}
```

```cpp
VRPC_MEMBER_FUNCTION(Thermometer, void, onValue, VRPC_CALLBACK(int))
```

However many clients listen, the function is called **once** for the same
arguments. Its listener passes every event on to all of them. Your object never
sees who they are, and needs to do nothing when one of them leaves.

### When nobody listens any more

Nothing tells the function above to remove its listener. So the listener stays,
silent, and serves whoever comes next. That is fine for most classes. It is not
when

- your object does work for its listeners, e.g. polls a device,
- or there are many different arguments, as in `onAlarm(limit, listener)`: one
  listener stays behind for each of them.

Then return how to undo the call:

```cpp
#include <vrpc/registration.hpp>  // needs nothing else of VRPC

vrpc::Registration onValue(const std::function<void(int)>& listener) {
  const int id = _next++;
  _listeners[id] = listener;
  return vrpc::Registration([this, id] { _listeners.erase(id); });
}
```

```cpp
VRPC_MEMBER_FUNCTION(Thermometer, vrpc::Registration, onValue, VRPC_CALLBACK(int))
```

The function runs when the last client has left, or before the instance is
deleted. It runs like every bound function on the thread that calls `serve()`.
If another thread of yours calls the listeners, guard them. A function that
returns a `vrpc::Registration` is recognized by its meta data, too, whatever its
name.

If you can not change the class, wrap it in one of your own and bind that.

### Greeting those who come later

Since the function is called once, only the first client hears what it tells its
listener right away. If everybody is to know the current value at once, add a
greeting:

```cpp
return vrpc::Registration(
    [this, id] { _listeners.erase(id); },
    [this, listener] { listener(_value); });  // instead of calling it above
```

It runs for every client that begins to listen, the first one included. What it
calls the listener with before it returns reaches that client only.

### Ending it for everybody

A client may list and end registrations (in JavaScript `getRegistrations()` and
`endRegistration()`). Everybody who listened is told.

## Adapting custom data types

Say your existing code had a `struct`:

```cpp
// a simple struct to model a person
struct Person {
  std::string name;
  std::string address;
  int age;
};
```

Then on the top of your adapter file (before all other macros) add:

```cpp
namespace vrpc {
  VRPC_DEFINE_TYPE(Person, name, address, age);
  // other macros follow here...
}
```

Once you exposed your custom data-types you are ready to use them as
arguments in the binding macros (see above). They automatically also work within
all STL containers and even as arguments of callback functions!

This feature is brought in by the library [JSON for Modern
C++](https://github.com/nlohmann/json) which is embedded in VRPC and
depending on your needs you may want instead to define the low-level `to_json`
and `from_json` functions. In that case just see there for more details. Note
that such functions check numbers themselves, see "Numbers" above.
