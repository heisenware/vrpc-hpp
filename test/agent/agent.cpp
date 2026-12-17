// The agent under test. Its classes behave like the code people bind: some of
// it calls back, some of it throws, some of it blocks.
#include <vrpc/adapter.hpp>
#include <vrpc/agent.hpp>

#include <cstdlib>
#include <map>
#include <stdexcept>

struct Reading {
  std::string unit;
  double value;
};

typedef std::vector<Reading> Readings;

class Counter {
 public:
  Counter() { ++_alive; }
  explicit Counter(int value) : _value(value) {
    if (value < 0) throw std::invalid_argument("counts from zero");
    ++_alive;
  }
  ~Counter() { --_alive; }

  int increment() {
    ++_value;
    for (const auto& listener : _listeners) listener(_value);
    return _value;
  }
  int add(int amount) { return _value += amount; }
  int value() const { return _value; }
  int listeners() const { return static_cast<int>(_listeners.size()); }

  // Calls back with every change
  void onValue(const std::function<void(int)>& listener) {
    _listeners.push_back(listener);
  }
  void on(const std::string& event, const std::function<void(int)>& listener) {
    if (event == "value") _listeners.push_back(listener);
  }
  // Calls back once, from a thread of its own
  void later(const std::function<void(int)>& done, int ms) const {
    const int value = _value;
    std::thread([=] {
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
      done(value);
    }).detach();
  }

  static int next(int value) { return value + 1; }
  static void countdown(const std::function<void(int)>& tick, int from) {
    for (int i = from; i > 0; --i) tick(i);
  }
  // How many there are, isolated ones included
  static int alive() { return _alive; }

 private:
  int _value = 0;
  std::vector<std::function<void(int)>> _listeners;
  static int _alive;
};
int Counter::_alive = 0;

class Echo {
 public:
  std::string text(const std::string& v) const { return v; }
  Readings readings(const Readings& v) const { return v; }
};

// Behaves like a vendor's library that talks to a device
class Device {
 public:
  int block(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    return ms;
  }
  int ping() const { return 42; }
  void fail() { throw std::runtime_error("no such device"); }
  void fail_oddly() { throw 42; }
  // ISO 8859-1, which JSON can not represent
  std::string name() const { return "Fr\xe4se"; }
  void tell(const std::function<void(const std::string&)>& f,
            bool is_readable) const {
    f(is_readable ? "Fraese" : name());
  }
};

// Lets go of its listeners, unlike a Counter
class Thermometer {
 public:
  Thermometer() = default;
  vrpc::Registration onValue(const std::function<void(int)>& listener) {
    const int id = _next++;
    _listeners[id] = listener;
    return vrpc::Registration([this, id] { _listeners.erase(id); },
                              [this, listener] { listener(_value); });
  }
  void set(int value) {
    _value = value;
    for (const auto& kv : _listeners) kv.second(value);
  }
  int listeners() const { return static_cast<int>(_listeners.size()); }

 private:
  int _next = 0;
  int _value = 0;
  std::map<int, std::function<void(int)>> _listeners;
};

// Has nothing to create
class Tools {
 public:
  static int twice(int v) { return 2 * v; }
};

class Process {
 public:
  static std::shared_ptr<vrpc::VrpcAgent> agent;
  Process() = default;
  int unused() { return 0; }
  // What a program does with instances without being asked by a client
  static void change(const std::string& function, const std::string& name) {
    change_of("Counter", function, name);
  }
  static void change_of(const std::string& class_name,
                        const std::string& function,
                        const std::string& name) {
    vrpc::json call{{"c", class_name}, {"f", function}};
    call["a"] = vrpc::json::array({name});
    vrpc::LocalFactory::call(call);
  }
  static void end() { agent->end(); }
};
std::shared_ptr<vrpc::VrpcAgent> Process::agent;

namespace vrpc {
VRPC_DEFINE_TYPE(Reading, unit, value)

VRPC_CTOR(Counter)
VRPC_CTOR(Counter, int)
VRPC_MEMBER_FUNCTION(Counter, int, increment)
// clang-format off
VRPC_MEMBER_FUNCTION_X(Counter,
                       int, "the new value",
                       add, "adds to the value",
                       int, "amount", 1, "how much")
// clang-format on
VRPC_CONST_MEMBER_FUNCTION(Counter, int, value)
VRPC_CONST_MEMBER_FUNCTION(Counter, int, listeners)
VRPC_MEMBER_FUNCTION(Counter, void, onValue, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Counter, void, on, const std::string&, VRPC_CALLBACK(int))
VRPC_CONST_MEMBER_FUNCTION(Counter, void, later, VRPC_CALLBACK(int), int)
VRPC_STATIC_FUNCTION(Counter, int, next, int)
VRPC_STATIC_FUNCTION(Counter, void, countdown, VRPC_CALLBACK(int), int)
VRPC_STATIC_FUNCTION(Counter, int, alive)

VRPC_CTOR(Echo)
VRPC_CONST_MEMBER_FUNCTION(Echo, std::string, text, const std::string&)
VRPC_CONST_MEMBER_FUNCTION(Echo, Readings, readings, const Readings&)

VRPC_CTOR(Device)
VRPC_MEMBER_FUNCTION(Device, int, block, int)
VRPC_CONST_MEMBER_FUNCTION(Device, int, ping)
VRPC_MEMBER_FUNCTION(Device, void, fail)
VRPC_MEMBER_FUNCTION(Device, void, fail_oddly)
VRPC_CONST_MEMBER_FUNCTION(Device, std::string, name)
VRPC_CONST_MEMBER_FUNCTION(Device,
                           void,
                           tell,
                           VRPC_CALLBACK(const std::string&),
                           bool)

VRPC_CTOR(Thermometer)
VRPC_MEMBER_FUNCTION(Thermometer, Registration, onValue, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer, void, set, int)
VRPC_CONST_MEMBER_FUNCTION(Thermometer, int, listeners)

VRPC_STATIC_FUNCTION(Tools, int, twice, int)

VRPC_CTOR(Process)
VRPC_MEMBER_FUNCTION(Process, int, unused)
VRPC_STATIC_FUNCTION(Process, void, end)
VRPC_STATIC_FUNCTION(Process,
                     void,
                     change,
                     const std::string&,
                     const std::string&)
}  // namespace vrpc

// What only a program can set is switched on by the environment:
//   TEST_INSTANCE=<name>  makes a Counter of that name before it connects, and
//                         a Thermometer named t-<name>
//   TEST_KEEP_STUCK=1     goes on when a call is stuck
//   TEST_PRESENCE_WINDOW  how long clients have to show up, in milliseconds
int main(int argc, char** argv) {
  vrpc::VrpcAgent::Options options;
  const char* const instance = std::getenv("TEST_INSTANCE");
  if (instance) {
    options.on_worker_start = [instance] {
      Process::change("__createShared__", instance);
      Process::change_of("Thermometer", "__createShared__",
                         std::string("t-") + instance);
    };
  }
  if (std::getenv("TEST_KEEP_STUCK")) {
    options.on_stuck = [](const vrpc::VrpcAgent::CallInfo& call) {
      std::cout << "kept in spite of " << call.class_name << "/"
                << call.instance << "/" << call.function << std::endl;
      return true;
    };
  }
  const char* const window = std::getenv("TEST_PRESENCE_WINDOW");
  if (window) {
    options.presence_window = std::chrono::milliseconds(std::atoi(window));
  }
  Process::agent = vrpc::VrpcAgent::from_commandline(argc, argv, options);
  if (!Process::agent) return EXIT_FAILURE;
  Process::agent->serve();
  Process::agent.reset();
  return EXIT_SUCCESS;
}
