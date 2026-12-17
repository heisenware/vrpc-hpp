// Who listens to bound code (protocol, section 12): event functions are called
// once for all who want their events, and their listeners go when nobody does
// any more. No agent and no broker needed.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#ifdef _WIN32
// Defines min and max as macros, which must not harm what comes after it
#include <windows.h>
#endif

#include <vrpc/adapter.hpp>

#include <map>
#include <stdexcept>
#include <thread>

using vrpc::json;
using vrpc::LocalFactory;

typedef std::function<void(int)> Listener;
typedef std::vector<std::string> Texts;

// ####################### Bound code #######################

static Texts log_;

// Knows no way to remove a listener
class Plain {
 public:
  int onValue(const Listener& listener) {
    _listeners.push_back(listener);
    return 42;
  }
  void on(const std::string& event, const Listener& listener) {
    _named[event].push_back(listener);
  }
  void addListener(const std::string& event, const Listener& listener) {
    on(event, listener);
  }
  // Never to be called for a subscription
  void off(const std::string&, const Listener&) { log_.push_back("off"); }
  void offValue(const Listener&) { log_.push_back("offValue"); }
  void removeAllListeners(const std::string&) { log_.push_back("all"); }
  void set(int value) {
    for (const auto& listener : _listeners) listener(value);
  }
  void emit(const std::string& event, int value) {
    for (const auto& listener : _named[event]) listener(value);
  }
  int held() const { return static_cast<int>(_listeners.size()); }
  int named(const std::string& event) {
    return static_cast<int>(_named[event].size());
  }

 private:
  std::vector<Listener> _listeners;
  std::map<std::string, std::vector<Listener>> _named;
};

struct Range {
  int low;
  int high;
};

// Returns how to let go of a listener, and what to greet it with
class Thermometer {
 public:
  ~Thermometer() {
    log_.push_back("destroyed with " + std::to_string(held()) + " listeners");
  }
  vrpc::Registration onValue(const Listener& listener) {
    const int id = _next++;
    _listeners[id] = listener;
    return vrpc::Registration(
        [this, id] {
          log_.push_back("release");
          _listeners.erase(id);
        },
        [this, listener] { listener(_value); });
  }
  vrpc::Registration onRange(const Range& range, const Listener& listener) {
    log_.push_back("range " + std::to_string(range.low));
    return onValue([=](int value) {
      if (value >= range.low && value <= range.high) listener(value);
    });
  }
  vrpc::Registration onBoth(const Listener& even, const Listener& odd) {
    return onValue([=](int value) { (value % 2 ? odd : even)(value); });
  }
  vrpc::Registration onReady(const Listener& listener,
                             const std::function<void()>& ready) {
    ready();
    return onValue(listener);
  }
  vrpc::Registration onNothing(const Listener&) {
    log_.push_back("failed");
    throw std::runtime_error("no sensor");
  }
  vrpc::Registration onOddError(const Listener&) { throw 42; }
  vrpc::Registration onStubborn(const Listener& listener) {
    _stubborn = listener;
    return vrpc::Registration([] { throw std::runtime_error("stuck"); },
                              [] { throw std::runtime_error("speechless"); });
  }
  void once(const std::string&, const Listener& listener) {
    log_.push_back("once");
    listener(_value);
  }
  // Switches something, and has nothing to do with listeners
  bool off(int, bool is_off) { return is_off; }
  void set(int value) {
    _value = value;
    for (const auto& kv : _listeners) kv.second(value);
    if (_stubborn) _stubborn(value);
  }
  void set_elsewhere(int value) {
    std::thread([&] { set(value); }).join();
  }
  int held() const { return static_cast<int>(_listeners.size()); }

  // Of the class. The listener is kept by somebody else.
  static vrpc::Registration onBroadcast(const Listener& listener) {
    _broadcast = listener;
    return vrpc::Registration([] { _broadcast = nullptr; });
  }
  static void broadcast(int value) {
    if (_broadcast) _broadcast(value);
  }
  static bool is_broadcasting() { return bool(_broadcast); }

  static Listener _leaked;
  void leak(const Listener& listener) { _leaked = listener; }

 private:
  static Listener _broadcast;
  int _next = 0;
  int _value = 0;
  std::map<int, Listener> _listeners;
  Listener _stubborn;
};
Listener Thermometer::_leaked;
Listener Thermometer::_broadcast;

namespace vrpc {
VRPC_DEFINE_TYPE(Range, low, high)

VRPC_CTOR(Plain)
VRPC_MEMBER_FUNCTION(Plain, int, onValue, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Plain, void, on, const std::string&, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Plain,
                     void,
                     addListener,
                     const std::string&,
                     VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Plain, void, off, const std::string&, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Plain, void, offValue, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Plain, void, removeAllListeners, const std::string&)
VRPC_MEMBER_FUNCTION(Plain, void, set, int)
VRPC_MEMBER_FUNCTION(Plain, void, emit, const std::string&, int)
VRPC_CONST_MEMBER_FUNCTION(Plain, int, held)
VRPC_MEMBER_FUNCTION(Plain, int, named, const std::string&)

VRPC_CTOR(Thermometer)
VRPC_MEMBER_FUNCTION(Thermometer, Registration, onValue, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer,
                     Registration,
                     onRange,
                     const Range&,
                     VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer,
                     Registration,
                     onBoth,
                     VRPC_CALLBACK(int),
                     VRPC_CALLBACK(int))
// clang-format off
VRPC_MEMBER_FUNCTION_X(Thermometer,
                       Registration, "lets go of both",
                       onReady, "tells when it listens",
                       VRPC_CALLBACK(int), "listener", required(), "the value",
                       VRPC_CALLBACK(), "ready", required(), "once")
// clang-format on
VRPC_MEMBER_FUNCTION(Thermometer, Registration, onNothing, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer, Registration, onOddError, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer, Registration, onStubborn, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer,
                     void,
                     once,
                     const std::string&,
                     VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Thermometer, bool, off, int, bool)
VRPC_MEMBER_FUNCTION(Thermometer, void, set, int)
VRPC_MEMBER_FUNCTION(Thermometer, void, set_elsewhere, int)
VRPC_CONST_MEMBER_FUNCTION(Thermometer, int, held)
VRPC_MEMBER_FUNCTION(Thermometer, void, leak, VRPC_CALLBACK(int))
VRPC_STATIC_FUNCTION(Thermometer, Registration, onBroadcast, VRPC_CALLBACK(int))
VRPC_STATIC_FUNCTION(Thermometer, void, broadcast, int)
VRPC_STATIC_FUNCTION(Thermometer, bool, is_broadcasting)
}  // namespace vrpc

// ####################### Helpers #######################

static const std::string anna = "d/h/anna";
static const std::string ben = "d/h/ben";

static std::string sub(const std::string& sender, const std::string& id) {
  return "__e__" + sender + "/" + id;
}

static json result(const json& value) {
  json j = json::object();
  j["r"] = value;
  return j;
}

static const json nothing = json::object();

// Only what the call adds
static json call(const std::string& sender,
                 const std::string& context,
                 const std::string& function,
                 const json& args = json::array(),
                 const json& more = {{"v", 4}}) {
  json j = more;
  j["c"] = context;
  j["f"] = function;
  j["a"] = args;
  j["s"] = sender;
  LocalFactory::call(j);
  json answer = json::object();
  for (const auto& key : {"r", "e"}) {
    if (j.contains(key)) answer[key] = j[key];
  }
  return answer;
}

static const json v3 = {{"v", 3}};

struct Fixture {
  std::vector<json> messages;
  Fixture() {
    log_.clear();
    vrpc::Callback::register_callback_handler(
        [this](const json& j) { messages.push_back(j); });
    call(anna, "Plain", "__createShared__", {"p"});
    call(anna, "Thermometer", "__createShared__", {"t"});
  }
  ~Fixture() {
    LocalFactory::delete_instances();
    Thermometer::_leaked = nullptr;
  }
  // What arrived at an id since the last time somebody asked
  json take(const std::string& id) {
    json values = json::array();
    for (auto it = messages.begin(); it != messages.end();) {
      if ((*it)["i"] == id) {
        values.push_back(it->contains("a") ? (*it)["a"] : (*it)["end"]);
        it = messages.erase(it);
      } else {
        ++it;
      }
    }
    return values;
  }
};

static json held(const std::string& context) {
  return call("", context, "held")["r"];
}

// Takes what a warning prints
struct Warnings {
  std::ostringstream text;
  std::streambuf* const old = std::cerr.rdbuf(text.rdbuf());
  ~Warnings() { std::cerr.rdbuf(old); }
};

// ####################### One registration for all #######################

TEST_CASE("an event function is called once, however many listen (EV-4)") {
  Fixture fixture;
  for (const std::string name : {"p", "t"}) {
    CAPTURE(name);
    for (int i = 0; i < 3; ++i) {  // again and again (EV-5)
      call(anna, name, "onValue", {sub(anna, "1")});
      call(anna, name, "onValue", {sub(anna, "2")});
      call(ben, name, "onValue", {sub(ben, "1")});
    }
    CHECK(held(name) == 1);
    fixture.messages.clear();
    call(anna, name, "set", {21});
    // and everybody hears of it once (EV-8)
    CHECK(fixture.messages.size() == 3);
    for (const auto& id : {sub(anna, "1"), sub(anna, "2"), sub(ben, "1")}) {
      CHECK(fixture.take(id) == json{{21}});
    }
  }
}

TEST_CASE("an event says for whom it is") {
  Fixture fixture;
  call(anna, "p", "onValue", {sub(anna, "1")}, v3);
  call(anna, "p", "set", {21});
  REQUIRE(fixture.messages.size() == 1);
  CHECK(fixture.messages[0] ==
        json{{"a", {21}}, {"i", sub(anna, "1")}, {"s", anna}, {"v", 3}});
}

TEST_CASE("everybody gets the first answer (EV-7)") {
  Fixture fixture;
  const json on{"x", sub(anna, "0")};
  CHECK(call(anna, "p", "on", on) == nothing);
  CHECK(call(anna, "p", "on", on) == nothing);
  for (const auto& id : {sub(anna, "1"), sub(anna, "2")}) {
    CHECK(call(anna, "p", "onValue", {id}) == result(42));
    CHECK(call(anna, "t", "onValue", {sub(anna, "3")}) == result(true));
  }
}

TEST_CASE("other arguments are another registration, equal ones are not") {
  Fixture fixture;
  const auto range = [&](const std::string& range, const std::string& id) {
    return call(anna, "t", "onRange", {json::parse(range), sub(anna, id)});
  };
  CHECK(range(R"({"low": 1, "high": 5})", "1") == result(true));
  CHECK(range(R"({"high": 5.0, "low": 1})", "2") == result(true));
  CHECK(held("t") == 1);
  CHECK(range(R"({"low": 4, "high": 9})", "3") == result(true));
  CHECK(held("t") == 2);
  fixture.messages.clear();
  call(anna, "t", "set", {5});
  call(anna, "t", "set", {7});
  CHECK(fixture.take(sub(anna, "1")) == json{{5}});
  CHECK(fixture.take(sub(anna, "2")) == json{{5}});
  CHECK(fixture.take(sub(anna, "3")) == json{{5}, {7}});
}

TEST_CASE("a function may take several listeners") {
  Fixture fixture;
  const json args{sub(anna, "even"), sub(anna, "odd")};
  call(anna, "t", "onBoth", args);
  call(ben, "t", "onBoth", {sub(ben, "even"), sub(ben, "odd")});
  CHECK(held("t") == 1);
  fixture.messages.clear();
  for (int i = 1; i < 4; ++i) call(anna, "t", "set", {i});
  for (const auto& sender : {anna, ben}) {
    CHECK(fixture.take(sub(sender, "even")) == json{{2}});
    CHECK(fixture.take(sub(sender, "odd")) == json{{1}, {3}});
  }
  // it stays until the last listener is gone
  call(anna, "t", "__unsubscribe__", args);
  call(ben, "t", "__unsubscribe__", {sub(ben, "even")});
  CHECK(held("t") == 1);
  call(ben, "t", "__unsubscribe__", {sub(ben, "odd")});
  CHECK(held("t") == 0);

  SUBCASE("one id for both is one subscription, for the first") {
    call(anna, "t", "onBoth", {sub(anna, "1"), sub(anna, "1")});
    fixture.messages.clear();
    for (int i = 1; i < 4; ++i) call(anna, "t", "set", {i});
    CHECK(fixture.take(sub(anna, "1")) == json{{2}});
  }
}

TEST_CASE("a one-shot callback beside a listener is for the first call only") {
  Fixture fixture;
  call(anna, "t", "onReady", {sub(anna, "1"), "__f__1"});
  call(ben, "t", "onReady", {sub(ben, "1"), "__f__2"});
  CHECK(held("t") == 1);
  CHECK(fixture.take("__f__1") == json::array({json::array()}));
  CHECK(fixture.take("__f__2") == json::array());
}

TEST_CASE("a function that fails keeps nothing (EV-7)") {
  Fixture fixture;
  const json error{{"e", "no sensor"}};
  CHECK(call(anna, "t", "onNothing", {sub(anna, "1")}) == error);
  CHECK(call(ben, "t", "onNothing", {sub(ben, "1")}) == error);
  CHECK(log_ == Texts{"failed", "failed"});
  CHECK_THROWS_AS(call(anna, "t", "onOddError", {sub(anna, "1")}), int);
  CHECK(call("", "t", "__registrations__") == result(json::array()));
  CHECK_FALSE(LocalFactory::holds_anything(anna));
}

TEST_CASE("an id stands for one thing per context (EV-6)") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  const json low{{"low", 0}, {"high", 9}};
  const json high{{"low", 5}, {"high", 9}};
  CHECK(call(anna, "t", "onRange", {low, id}) == result(true));
  SUBCASE("for clients of protocol 4") {
    CHECK(call(anna, "t", "onRange", {high, id}) ==
          json{{"e",
                "Subscription id already held here by onRange with other "
                "arguments: every target, function and arguments needs its own "
                "id"}});
    CHECK(call(anna, "t", "onValue", {id}).contains("e"));
    CHECK(held("t") == 1);
    // another context is another matter
    CHECK(call(anna, "p", "onValue", {id}) == result(42));
  }
  SUBCASE("for several with older ones (VER-1)") {
    CHECK(call(anna, "t", "onRange", {high, id}, v3) == result(true));
    CHECK(held("t") == 2);
    fixture.messages.clear();
    call(anna, "t", "set", {7});
    CHECK(fixture.take(id) == json{{7}, {7}});
  }
}

// ####################### Greeting #######################

TEST_CASE("everybody who begins to listen is greeted, and only they (EV-10)") {
  Fixture fixture;
  call(anna, "t", "set", {21});
  call(anna, "t", "onValue", {sub(anna, "1")});
  CHECK(fixture.take(sub(anna, "1")) == json{{21}});
  call(ben, "t", "onValue", {sub(ben, "1")});
  CHECK(fixture.take(sub(ben, "1")) == json{{21}});
  CHECK(fixture.messages.empty());
  // not for a subscription that is there
  call(ben, "t", "onValue", {sub(ben, "1")});
  CHECK(fixture.messages.empty());
  // but after it was gone
  call(ben, "t", "__unsubscribe__", {sub(ben, "1")});
  call(ben, "t", "onValue", {sub(ben, "1")});
  CHECK(fixture.take(sub(ben, "1")) == json{{21}});
  // a greeting is no event
  CHECK(call(ben, "t", "__registrations__")["r"][0]["events"] == 0);
}

TEST_CASE("without a greeting only the first hears what the function says") {
  Fixture fixture;
  // The way it was done before there were greetings
  call(anna, "t", "once", {"x", sub(anna, "1")});
  CHECK(fixture.take(sub(anna, "1")) == json{{0}});
  call(anna, "p", "onValue", {sub(anna, "1")});
  CHECK(fixture.messages.empty());
}

TEST_CASE("a greeting or a release that fails is told and changes nothing") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  {
    Warnings warnings;
    CHECK(call(anna, "t", "onStubborn", {id}) == result(true));
    CHECK(warnings.text.str() ==
          "[WARNING] could not greet 't::onStubborn': speechless\n");
  }
  call(anna, "t", "set", {1});
  CHECK(fixture.take(id) == json{{1}});
  {
    Warnings warnings;
    CHECK(call(anna, "t", "__unsubscribe__", {id}) == result(true));
    CHECK(warnings.text.str() ==
          "[WARNING] could not release 't::onStubborn': stuck\n");
  }
  // it is forgotten nonetheless (EV-13), and silent
  CHECK(call(anna, "t", "__registrations__") == result(json::array()));
  call(anna, "t", "set", {2});
  CHECK(fixture.messages.empty());
}

// ####################### Letting go #######################

TEST_CASE("the last one to leave releases the registration (EV-11)") {
  Fixture fixture;
  call(anna, "t", "onValue", {sub(anna, "1")});
  call(ben, "t", "onValue", {sub(ben, "1")});
  call(anna, "t", "__unsubscribe__", {sub(anna, "1")});
  CHECK(held("t") == 1);
  CHECK(log_.empty());
  fixture.messages.clear();
  call(anna, "t", "set", {1});
  CHECK(fixture.messages.size() == 1);
  CHECK(fixture.take(sub(ben, "1")) == json{{1}});
  call(ben, "t", "__unsubscribe__", {sub(ben, "1")});
  CHECK(held("t") == 0);
  CHECK(log_ == Texts{"release"});
  // and everything can begin again
  call(ben, "t", "onValue", {sub(ben, "1")});
  CHECK(held("t") == 1);
  CHECK(fixture.take(sub(ben, "1")) == json{{1}});
}

TEST_CASE("without a registration the listener is silent and reused (EV-12)") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  call(anna, "p", "onValue", {id});
  call(anna, "p", "__unsubscribe__", {id});
  CHECK(call(ben, "p", "__registrations__")["r"][0]["state"] == "silent");
  call(anna, "p", "set", {1});
  CHECK(fixture.messages.empty());
  for (int i = 0; i < 3; ++i) {
    CHECK(call(anna, "p", "onValue", {id}) == result(42));
    call(anna, "p", "set", {2});
    CHECK(fixture.take(id) == json{{2}});
    call(anna, "p", "__unsubscribe__", {id});
  }
  CHECK(held("p") == 1);
}

TEST_CASE("everybody withdraws their own subscriptions only (EV-14)") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  call(anna, "t", "onValue", {id});
  // answered the same, for it changes nothing
  CHECK(call(ben, "t", "__unsubscribe__", {id}) == result(true));
  CHECK(call(anna, "t", "__unsubscribe__",
             {sub(anna, "unknown"), 5, nullptr}) == result(true));
  CHECK(held("t") == 1);
  // on any class, even on one that does not exist
  CHECK(call(anna, "Nobody", "__unsubscribe__", {id}) == result(true));
  CHECK(held("t") == 0);
}

TEST_CASE("an id is withdrawn everywhere, or on one context") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  call(anna, "p", "onValue", {id});
  call(anna, "t", "onValue", {id});
  fixture.messages.clear();
  call(anna, "Plain", "__unsubscribe__", {{{"id", id}, {"context", "p"}}});
  call(anna, "p", "set", {1});
  CHECK(fixture.messages.empty());
  call(anna, "t", "set", {1});
  CHECK(fixture.take(id) == json{{1}});
  // not understood
  call(anna, "Plain", "__unsubscribe__", {{{"id", id}}});
  CHECK(held("t") == 1);
  call(anna, "p", "onValue", {id});
  call(anna, "Plain", "__unsubscribe__", {id});
  CHECK(held("t") == 0);
  call(anna, "p", "set", {1});
  CHECK(fixture.messages.empty());
}

TEST_CASE("a connection that goes takes its subscriptions along (AG-11)") {
  Fixture fixture;
  call(anna, "t", "onValue", {sub(anna, "1")});
  call(anna, "p", "onValue", {sub(anna, "2")});
  call(ben, "t", "onValue", {sub(ben, "1")});
  CHECK(LocalFactory::holds_anything(anna));
  LocalFactory::release_connection(anna);
  CHECK_FALSE(LocalFactory::holds_anything(anna));
  CHECK(held("t") == 1);
  LocalFactory::release_connection(ben);
  CHECK(held("t") == 0);
  fixture.messages.clear();
  call(anna, "p", "set", {1});
  CHECK(fixture.messages.empty());
}

TEST_CASE("an instance that is deleted takes its registrations along") {
  Fixture fixture;
  call(anna, "t", "onValue", {sub(anna, "1")});
  call(anna, "t", "leak", {"__f__1"});
  fixture.messages.clear();
  call(anna, "Thermometer", "__delete__", {"t"});
  // while the instance is still there
  CHECK(log_ == Texts{"release", "destroyed with 0 listeners"});
  // and tells nobody (INST-6)
  CHECK(fixture.messages.empty());
  CHECK_FALSE(LocalFactory::holds_anything(anna));
  // its callbacks fall silent, whoever kept them
  Thermometer::_leaked(1);
  CHECK(fixture.messages.empty());
}

TEST_CASE("static functions have events, too") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  CHECK(call(anna, "Thermometer", "onBroadcast", {id}) == result(true));
  Thermometer::broadcast(5);
  CHECK(fixture.take(id) == json{{5}});
  CHECK(call("", "Thermometer", "__registrations__")["r"].size() == 1);
  CHECK(call("", "t", "__registrations__")["r"].size() == 0);
  SUBCASE("which go with the last one") {
    call(anna, "Thermometer", "__unsubscribe__", {id});
  }
  SUBCASE("which go at the end") {
    LocalFactory::delete_instances();
  }
  CHECK_FALSE(Thermometer::is_broadcasting());
}

// ####################### Older ways to let go #######################

TEST_CASE("a remover withdraws and never reaches the bound code (EV-16)") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  const auto subscribe = [&] {
    call(anna, "p", "onValue", {id}, v3);
    call(anna, "p", "on", {"x", id}, v3);
    call(anna, "p", "on", {"y", id}, v3);
    call(anna, "p", "addListener", {"x", id}, v3);
  };
  const auto who_speaks = [&] {
    fixture.messages.clear();
    call(anna, "p", "set", {1});
    call(anna, "p", "emit", {"x", 2});
    call(anna, "p", "emit", {"y", 3});
    return fixture.take(id);
  };
  subscribe();
  CHECK(who_speaks() == json{{1}, {2}, {2}, {3}});

  SUBCASE("offValue for onValue") {
    CHECK(call(anna, "p", "offValue", {id}, v3) == result(true));
    CHECK(who_speaks() == json{{2}, {2}, {3}});
  }
  SUBCASE("off with the event") {
    CHECK(call(anna, "p", "off", {"x", id}, v3) == result(true));
    CHECK(who_speaks() == json{{1}, {3}});
  }
  SUBCASE("removeListener, which the class does not have, without one") {
    CHECK(call(anna, "p", "removeListener", {nullptr, id}) == result(true));
    CHECK(who_speaks() == json{{1}});
  }
  SUBCASE("nothing the sender does not have") {
    CHECK(call(ben, "p", "offValue", {id}) == result(true));
    CHECK(call(anna, "p", "offValue", {sub(anna, "2")}) == result(true));
    CHECK(who_speaks().size() == 4);
  }
  SUBCASE("all a connection has on an event (EV-15)") {
    call(ben, "p", "on", {"x", sub(ben, "1")});
    CHECK(call(anna, "p", "removeAllListeners", {"x"}) == result(true));
    CHECK(who_speaks() == json{{1}, {3}});
    CHECK(fixture.take(sub(ben, "1")) == json{{2}});
    CHECK(call(anna, "p", "removeAllListeners") == result(true));
    CHECK(who_speaks() == json{{1}});
  }
  CHECK(log_.empty());
}

TEST_CASE("the removers of old clients are for them only (VER-1)") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  call(anna, "t", "onValue", {id});
  CHECK(call(anna, "t", "removeValue", {id}).contains("e"));
  CHECK(call(anna, "t", "unmonitorValue", {id}).contains("e"));
  CHECK(held("t") == 1);
  // for another function
  CHECK(call(anna, "t", "unmonitorValue", {id}, v3) == result(true));
  CHECK(held("t") == 1);
  CHECK(call(anna, "t", "removeValue", {id}, v3) == result(true));
  CHECK(held("t") == 0);
}

TEST_CASE("removing a listener that never was is no error (CALL-9)") {
  Fixture fixture;
  CHECK(call(anna, "p", "off", {"x", nullptr}) == result(true));
  CHECK(call(anna, "p", "off", {"x", "x"}) == result(true));
  CHECK(log_.empty());
  // what is meant for the function reaches it
  CHECK(call(anna, "p", "off", {"x", "__f__1"}) == nothing);
  CHECK(log_ == Texts{"off"});
  CHECK(call(anna, "t", "off", {1, true}) == result(true));
  CHECK(call(anna, "p", "off", {"x"}).contains("e"));
  CHECK(call(anna, "t", "off", {1, false}) == result(false));
}

TEST_CASE("once is called each time and keeps nothing (EV-21)") {
  Fixture fixture;
  const std::string id = sub(anna, "1");
  call(anna, "t", "once", {"x", id});
  call(anna, "t", "once", {"x", id});
  CHECK(log_ == Texts{"once", "once"});
  CHECK(fixture.take(id) == json{{0}, {0}});
  CHECK_FALSE(LocalFactory::holds_anything(anna));
}

// ####################### Of all instances at once #######################

TEST_CASE("all instances can be listened to with one subscription (ALL-3)") {
  Fixture fixture;
  call(anna, "Thermometer", "__createShared__", {"u"});
  call(anna, "u", "set", {5});
  const std::string id = sub(anna, "1");
  const json entries{{{"id", "t"}, {"val", true}},
                     {{"id", "u"}, {"val", true}}};
  for (int i = 0; i < 2; ++i) {
    CHECK(call(anna, "Thermometer", "__callAll__", {"onValue", id}) ==
          result(entries));
  }
  // greeted by each
  CHECK(fixture.take(id) == json::parse(R"([["t", 0], ["u", 5]])"));
  // who listens to one of them does not hear its name
  call(ben, "t", "onValue", {sub(ben, "1")});
  CHECK(fixture.take(sub(ben, "1")) == json{{0}});
  CHECK(held("t") == 1);
  call(ben, "t", "set", {21});
  CHECK(fixture.take(id) == json::array({json{"t", 21}}));
  CHECK(fixture.take(sub(ben, "1")) == json{{21}});
  CHECK(call("", "t", "__registrations__")["r"][0]["subscriptions"] ==
        json{{{"label", nullptr}, {"callAll", true}},
             {{"label", nullptr}, {"callAll", false}}});

  SUBCASE("and withdrawn with one request") {
    call(anna, "Thermometer", "__unsubscribe__", {id});
    CHECK(held("t") == 1);
    CHECK(held("u") == 0);
  }
  SUBCASE("and withdrawn at one") {
    call(anna, "Thermometer", "__unsubscribe__",
         {{{"id", id}, {"context", "u"}}});
    CHECK(held("u") == 0);
    call(anna, "t", "set", {22});
    CHECK(fixture.take(id) == json::array({json{"t", 22}}));
    // declared again, it is there again
    call(anna, "Thermometer", "__callAll__", {"onValue", id});
    CHECK(held("u") == 1);
    CHECK(fixture.take(id) == json::array({json{"u", 5}}));
  }
  SUBCASE("and withdrawn by a remover") {
    CHECK(call(anna, "Thermometer", "__callAll__", {"offValue", id}) ==
          result(entries));
    CHECK(held("t") == 1);
    CHECK(held("u") == 0);
  }
  SUBCASE("and goes with its connection") {
    LocalFactory::release_connection(anna);
    CHECK(held("t") == 1);
    CHECK(held("u") == 0);
  }
  SUBCASE("or at those that match") {
    call(ben, "Thermometer", "__callMatching__",
         {"u*", "onValue", sub(ben, "2")});
    CHECK(fixture.take(sub(ben, "2")) == json::array({json{"u", 5}}));
    call(anna, "t", "set", {22});
    CHECK(fixture.take(sub(ben, "2")).empty());
  }
}

// ####################### Listing and ending #######################

TEST_CASE("registrations are listed without the ids (EV-19)") {
  Fixture fixture;
  const json range{{"low", 0}, {"high", 9}};
  json more{{"v", 4}, {"l", {{sub(anna, "1"), {{"app", "x"}}}}}};
  call(anna, "t", "onRange", {range, sub(anna, "1")}, more);
  call(ben, "t", "onRange", {range, sub(ben, "1")});
  call(anna, "t", "set", {5});
  call(anna, "t", "set", {50});
  const json list = call(ben, "t", "__registrations__")["r"];
  REQUIRE(list.size() == 1);
  json entry = list[0];
  CHECK(entry["rate"].is_number());
  CHECK(entry["rate"] > 0);
  entry.erase("rate");
  CHECK(entry == json{{"function", "onRange"},
                      {"args", json::array({range})},
                      {"state", "live"},
                      {"subscriptions",
                       {{{"label", {{"app", "x"}}}, {"callAll", false}},
                        {{"label", nullptr}, {"callAll", false}}}},
                      {"events", 1}});
  CHECK(list.dump().find("__e__") == std::string::npos);
  // the latest label counts (CL-7)
  more["l"][sub(anna, "1")] = "y";
  call(anna, "t", "onRange", {range, sub(anna, "1")}, more);
  CHECK(call(ben, "t", "__registrations__")["r"][0]["subscriptions"][0] ==
        json{{"label", "y"}, {"callAll", false}});
}

TEST_CASE("an end is told to everybody who understands it (EV-17, EV-20)") {
  Fixture fixture;
  const json range{{"low", 0}, {"high", 9}};
  const json same{{"low", 0}, {"high", 9.0}};
  call(anna, "t", "onRange", {range, sub(anna, "1")});
  call(ben, "t", "onRange", {range, sub(ben, "1")}, v3);
  call(anna, "t", "onValue", {sub(anna, "2")});
  fixture.messages.clear();
  CHECK(call(ben, "t", "__end__", {"onRange"}) == result(false));
  CHECK(call(ben, "t", "__end__", {"onRange", json::array({5})}) ==
        result(false));
  CHECK(call(ben, "p", "__end__", {"onRange", json::array({range})}) ==
        result(false));
  CHECK(fixture.messages.empty());
  CHECK(call(ben, "t", "__end__", {"onRange", json::array({same}), "ben"}) ==
        result(true));
  REQUIRE(fixture.messages.size() == 1);
  const json end{{"reason", "ended"}, {"by", "ben"}, {"context", "t"}};
  CHECK(fixture.messages[0] ==
        json{{"end", end}, {"i", sub(anna, "1")}, {"s", anna}, {"v", 4}});
  fixture.messages.clear();
  CHECK(held("t") == 1);
  call(anna, "t", "set", {5});
  CHECK(fixture.messages.size() == 1);
  CHECK(call(ben, "t", "__end__", {"onRange", json::array({range})}) ==
        result(false));
  // without arguments and without a name
  CHECK(call(ben, "t", "__end__", {"onValue"}) == result(true));
  CHECK(fixture.messages.back()["end"]["by"] == nullptr);
  CHECK(held("t") == 0);
}

TEST_CASE("the registrations of an isolated instance are its owner's") {
  Fixture fixture;
  call(anna, "Thermometer", "__createIsolated__", {"i"});
  const json refusal{{"e", "Instance 'i' is isolated to another connection"}};
  CHECK(call(ben, "i", "onValue", {sub(ben, "1")}) == refusal);
  CHECK(call(ben, "i", "__registrations__") == refusal);
  CHECK(call(ben, "i", "__end__", {"onValue"}) == refusal);
  CHECK(call(anna, "i", "__registrations__") == result(json::array()));
}

// ####################### What is published #######################

TEST_CASE("the meta data tells which functions have events (CL-8)") {
  const json meta = LocalFactory::get_meta_data("Thermometer");
  for (const std::string name : {"onValue-string", "onBroadcast-string"}) {
    CAPTURE(name);
    CHECK(meta[name]["ret"] ==
          json{{"type", "Registration"}, {"description", ""}});
  }
  CHECK(meta["onReady-string:string"]["ret"] ==
        json{{"type", "Registration"}, {"description", "lets go of both"}});
  CHECK_FALSE(meta.contains("set-number"));
  CHECK_FALSE(LocalFactory::get_meta_data("Plain").contains("onValue-string"));
}

// ####################### Beyond subscriptions #######################

TEST_CASE("a one-shot callback is served without a subscription") {
  Fixture fixture;
  CHECK(call(anna, "t", "onValue", {"__f__1"}) == result(true));
  call(anna, "t", "set", {1});
  CHECK(fixture.take("__f__1") == json{{1}});
  CHECK(call("", "t", "__registrations__") == result(json::array()));
}

TEST_CASE("the program may use the same functions itself") {
  int value = 0;
  Thermometer thermometer;
  // ignored, it goes on listening
  thermometer.onValue([&](int v) { value = v; });
  thermometer.set(1);
  CHECK(value == 1);

  int other = 0;
  vrpc::Registration registration =
      thermometer.onValue([&](int v) { other = v; });
  registration.greet();
  CHECK(other == 1);
  vrpc::Registration moved;
  moved = std::move(registration);
  CHECK_FALSE(registration.can_release());
  registration.release();
  CHECK(thermometer.held() == 2);
  log_.clear();
  moved.release();
  moved.release();
  moved.greet();
  CHECK(log_ == Texts{"release"});
  CHECK(thermometer.held() == 1);
}

TEST_CASE("events come from any thread, while others come and go") {
  Fixture fixture;
  std::atomic<int> received{0};
  vrpc::Callback::register_callback_handler([&](const json&) { ++received; });
  call(anna, "Thermometer", "onBroadcast", {sub(anna, "1")});
  std::atomic<bool> is_over{false};
  const Listener listener = [] {
    // keeps what the class was given, as a device's thread would
    call(anna, "t", "leak", {sub(anna, "leaked")});
    return Thermometer::_leaked;
  }();
  std::vector<std::thread> threads;
  for (int i = 0; i < 3; ++i) {
    threads.emplace_back([&] {
      while (!is_over) listener(1);
    });
  }
  for (int i = 0; i < 300; ++i) {
    const std::string id = sub(ben, std::to_string(i));
    call(ben, "t", "leak", {id});
    call(ben, "t", "__registrations__");
    call(ben, "t", "__unsubscribe__", {id});
  }
  call(ben, "Thermometer", "__delete__", {"t"});
  is_over = true;
  for (auto& thread : threads) thread.join();
  CHECK(received > 0);
  const int before = received;
  listener(1);
  CHECK(received == before);
}
