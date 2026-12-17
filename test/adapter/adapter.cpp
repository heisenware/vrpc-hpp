// What bound code can be called with, what it answers, and how long its
// instances live. No agent and no broker needed.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <vrpc/adapter.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <thread>

using vrpc::json;
using vrpc::LocalFactory;

// ####################### Bound code #######################

struct Reading {
  std::string unit;
  double value;
  std::vector<int> raw;
};

enum class Mode { off, on };

typedef std::map<std::string, int> Counts;
typedef std::vector<Reading> Readings;

class Echo {
 public:
  static bool boolean(bool v) { return v; }
  static int integer(int v) { return v; }
  static unsigned natural(unsigned v) { return v; }
  static std::int64_t large(std::int64_t v) { return v; }
  static double real(double v) { return v; }
  static float single(float v) { return v; }
  static std::string text(const std::string& v) { return v; }
  static std::string copied_text(std::string v) { return v; }
  static std::vector<int> list(const std::vector<int>& v) { return v; }
  static Counts map(const Counts& v) { return v; }
  static Reading reading(const Reading& v) { return v; }
  static Readings readings(const Readings& v) { return v; }
  static Mode mode(Mode v) { return v; }
  static std::string joined(int a, const std::string& b, bool c, double d) {
    std::ostringstream ss;
    ss << a << b << c << d;
    return ss.str();
  }
};

class Overloaded {
 public:
  std::string f() { return "nothing"; }
  std::string f(int) { return "a number"; }
  std::string f(const std::string&) { return "a string"; }
  std::string f(bool) { return "a boolean"; }
  std::string f(const std::vector<int>&) { return "an array"; }
  std::string f(const Reading&) { return "an object"; }
  std::string f(int, int) { return "two numbers"; }
  static std::string number(double) { return "double"; }
  static std::string number(int) { return "int"; }
};

class Account {
 public:
  Account() { ++alive; }
  explicit Account(int balance) : _balance(balance) {
    if (balance < 0) throw std::invalid_argument("no debts");
    ++alive;
  }
  Account(const std::string& owner, int balance)
      : _owner(owner), _balance(balance) {
    ++alive;
  }
  ~Account() { --alive; }
  int deposit(int amount) { return _balance += amount; }
  int balance() const { return _balance; }
  const std::string& owner() const { return _owner; }
  void withdraw(int amount) {
    if (amount > _balance) throw std::runtime_error("not enough money");
    _balance -= amount;
  }

  static int alive;

 private:
  std::string _owner = "nobody";
  int _balance = 0;
};
int Account::alive = 0;

class Caller {
 public:
  void nothing(const std::function<void()>& f) { f(); }
  void number(const std::function<void(int)>& f) { f(7); }
  void copied(std::function<void(int)> f) { f(7); }
  void several(
      const std::function<void(const std::string&, const Reading&)>& f) {
    f("x", {"bar", 1.5, {1, 2}});
  }
  void between(int a, const std::function<void(int)>& f, int b) { f(a + b); }
  void keep(const std::function<void(int)>& f) { _kept = f; }
  void use(int v) { _kept(v); }
  void use_elsewhere(int v) {
    std::thread([&] { _kept(v); }).join();
  }

 private:
  std::function<void(int)> _kept;
};

class Failing {
 public:
  Failing() = default;
  explicit Failing(int) { throw std::runtime_error("constructor"); }
  void nothing() { throw std::runtime_error("nothing"); }
  int value() { throw std::runtime_error("value"); }
  static void static_nothing() { throw std::runtime_error("static nothing"); }
  static int static_value() { throw std::runtime_error("static value"); }
};

// Uses the factory while it runs itself
class Curious {
 public:
  Curious() { look(); }
  ~Curious() { look(); }
  int look() {
    return static_cast<int>(LocalFactory::get_instances("Curious").size());
  }
};

class Documented {
 public:
  explicit Documented(int) {}
  bool has_user(const std::string&, bool only_local = false) {
    return only_local;
  }
  void refresh() {}
};

namespace vrpc {
VRPC_DEFINE_TYPE(Reading, unit, value, raw)

VRPC_STATIC_FUNCTION(Echo, bool, boolean, bool)
VRPC_STATIC_FUNCTION(Echo, int, integer, int)
VRPC_STATIC_FUNCTION(Echo, unsigned, natural, unsigned)
VRPC_STATIC_FUNCTION(Echo, std::int64_t, large, std::int64_t)
VRPC_STATIC_FUNCTION(Echo, double, real, double)
VRPC_STATIC_FUNCTION(Echo, float, single, float)
VRPC_STATIC_FUNCTION(Echo, std::string, text, const std::string&)
VRPC_STATIC_FUNCTION(Echo, std::string, copied_text, std::string)
VRPC_STATIC_FUNCTION(Echo, std::vector<int>, list, const std::vector<int>&)
VRPC_STATIC_FUNCTION(Echo, Counts, map, const Counts&)
VRPC_STATIC_FUNCTION(Echo, Reading, reading, const Reading&)
VRPC_STATIC_FUNCTION(Echo, Readings, readings, const Readings&)
VRPC_STATIC_FUNCTION(Echo, Mode, mode, Mode)
VRPC_STATIC_FUNCTION(Echo,
                     std::string,
                     joined,
                     int,
                     const std::string&,
                     bool,
                     double)

VRPC_CTOR(Overloaded)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f, int)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f, const std::string&)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f, bool)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f, const std::vector<int>&)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f, const Reading&)
VRPC_MEMBER_FUNCTION(Overloaded, std::string, f, int, int)
VRPC_STATIC_FUNCTION(Overloaded, std::string, number, double)
VRPC_STATIC_FUNCTION(Overloaded, std::string, number, int)

VRPC_CTOR(Account)
VRPC_CTOR(Account, int)
VRPC_CTOR(Account, const std::string&, int)
VRPC_MEMBER_FUNCTION(Account, int, deposit, int)
VRPC_CONST_MEMBER_FUNCTION(Account, int, balance)
VRPC_CONST_MEMBER_FUNCTION(Account, const std::string&, owner)
VRPC_MEMBER_FUNCTION(Account, void, withdraw, int)

VRPC_CTOR(Caller)
VRPC_MEMBER_FUNCTION(Caller, void, nothing, VRPC_CALLBACK())
VRPC_MEMBER_FUNCTION(Caller, void, number, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Caller, void, copied, std::function<void(int)>)
VRPC_MEMBER_FUNCTION(Caller,
                     void,
                     several,
                     VRPC_CALLBACK(const std::string&, const Reading&))
VRPC_MEMBER_FUNCTION(Caller, void, between, int, VRPC_CALLBACK(int), int)
VRPC_MEMBER_FUNCTION(Caller, void, keep, VRPC_CALLBACK(int))
VRPC_MEMBER_FUNCTION(Caller, void, use, int)
VRPC_MEMBER_FUNCTION(Caller, void, use_elsewhere, int)

VRPC_CTOR(Failing)
VRPC_CTOR(Failing, int)
VRPC_MEMBER_FUNCTION(Failing, void, nothing)
VRPC_MEMBER_FUNCTION(Failing, int, value)
VRPC_STATIC_FUNCTION(Failing, void, static_nothing)
VRPC_STATIC_FUNCTION(Failing, int, static_value)

VRPC_CTOR(Curious)
VRPC_MEMBER_FUNCTION(Curious, int, look)

// clang-format off
VRPC_CTOR_X(Documented, "Opens the directory",
            int, "port", 389, "where it listens")
VRPC_MEMBER_FUNCTION_X(Documented,
                       bool, "true if there is one",
                       has_user, "looks a user up",
                       const std::string&, "name", required(), "whom",
                       bool, "onlyLocal", false, "skips the directory")
VRPC_MEMBER_FUNCTION_X(Documented,
                       void, "nothing",
                       refresh, "reads everything again")
// clang-format on
}  // namespace vrpc

// ####################### Helpers #######################

// The arguments of a call. Unlike json's own braces this never takes a single
// array for the list of arguments.
template <typename... Ts>
static json args(const Ts&... values) {
  json a = json::array();
  const int dummy[] = {0, (a.push_back(json(values)), 0)...};
  (void)dummy;
  return a;
}

// Only what the call adds: {"r": <result>} or {"e": <error>}
static json call(const std::string& context,
                 const std::string& function,
                 const json& arguments = args()) {
  json j{{"c", context}, {"f", function}, {"a", arguments}, {"s", "d/h/c"}};
  LocalFactory::call(j);
  json answer = json::object();
  for (const auto& key : {"r", "e"}) {
    if (j.contains(key)) answer[key] = j[key];
  }
  return answer;
}

static json result(const json& value) {
  json j = json::object();
  j["r"] = value;
  return j;
}

static json error(const std::string& message) {
  json j = json::object();
  j["e"] = message;
  return j;
}

static bool is_error(const json& answer) {
  return answer.contains("e") && !answer.contains("r");
}

static bool has(const std::vector<std::string>& list, const std::string& name) {
  return std::find(list.begin(), list.end(), name) != list.end();
}

// Deletes what a test created, and collects the callbacks it triggers
struct Fixture {
  std::vector<json> callbacks;
  Fixture() {
    vrpc::Callback::register_callback_handler(
        [this](const json& j) { callbacks.push_back(j); });
  }
  ~Fixture() { LocalFactory::delete_instances(); }
};

// ####################### Values #######################

TEST_CASE("values arrive and return unchanged") {
  CHECK(call("Echo", "boolean", args(true)) == result(true));
  CHECK(call("Echo", "boolean", args(false)) == result(false));
  CHECK(call("Echo", "integer", args(-42)) == result(-42));
  CHECK(call("Echo", "natural", args(4000000000u)) == result(4000000000u));
  const std::int64_t max = std::numeric_limits<std::int64_t>::max();
  CHECK(call("Echo", "large", args(max)) == result(max));
  CHECK(call("Echo", "real", args(0.1)) == result(0.1));
  CHECK(call("Echo", "real", args(3)) == result(3.0));
  CHECK(call("Echo", "single", args(0.5)) == result(0.5));
  CHECK(call("Echo", "text", args("")) == result(""));
  CHECK(call("Echo", "text", args("Fr\xc3\xa4se \"1\"\n")) ==
        result("Fr\xc3\xa4se \"1\"\n"));
  CHECK(call("Echo", "copied_text", args("x")) == result("x"));
  CHECK(call("Echo", "mode", args(1)) == result(1));
  CHECK(call("Echo", "joined", args(1, "b", true, 2.5)) == result("1b12.5"));
}

TEST_CASE("containers arrive and return unchanged") {
  const json list{1, 2, 3};
  CHECK(call("Echo", "list", args(list)) == result(list));
  CHECK(call("Echo", "list", args(json::array())) == result(json::array()));
  const json map{{"a", 1}, {"b", 2}};
  CHECK(call("Echo", "map", args(map)) == result(map));
}

TEST_CASE("types of VRPC_DEFINE_TYPE arrive and return unchanged") {
  json reading{{"unit", "bar"}, {"value", 1.5}, {"raw", {1, 2}}};
  CHECK(call("Echo", "reading", args(reading)) == result(reading));
  const json readings = json::array({reading, reading});
  CHECK(call("Echo", "readings", args(readings)) == result(readings));

  SUBCASE("a member too many is ignored") {
    json more = reading;
    more["comment"] = "x";
    CHECK(call("Echo", "reading", args(more)) == result(reading));
  }
  SUBCASE("a missing member is an error") {
    reading.erase("value");
    CHECK(is_error(call("Echo", "reading", args(reading))));
  }
  SUBCASE("a member of another type is an error") {
    reading["value"] = "much";
    CHECK(is_error(call("Echo", "reading", args(reading))));
  }
}

TEST_CASE("a number that does not fit is refused instead of changed") {
  SUBCASE("too large for an int") {
    CHECK(is_error(call("Echo", "integer", args(3000000000))));
  }
  SUBCASE("a fraction for an int") {
    CHECK(is_error(call("Echo", "integer", args(1.9))));
  }
  SUBCASE("a negative one for an unsigned") {
    CHECK(is_error(call("Echo", "natural", args(-1))));
  }
}

// ####################### Choosing the function #######################

TEST_CASE("the arguments choose the overload") {
  Fixture fixture;
  REQUIRE(call("Overloaded", "__createShared__", args("o")) == result("o"));
  CHECK(call("o", "f") == result("nothing"));
  CHECK(call("o", "f", args(1)) == result("a number"));
  CHECK(call("o", "f", args("x")) == result("a string"));
  CHECK(call("o", "f", args(true)) == result("a boolean"));
  CHECK(call("o", "f", args(json::array({1}))) == result("an array"));
  CHECK(call("o", "f", args(1, 2)) == result("two numbers"));
  const json reading{{"unit", ""}, {"value", 1}, {"raw", json::array()}};
  CHECK(call("o", "f", args(reading)) == result("an object"));
}

TEST_CASE("overloads for int and double do not replace each other") {
  CHECK(call("Overloaded", "number", args(1.5)) == result("double"));
  CHECK(call("Overloaded", "number", args(1)) == result("int"));
}

TEST_CASE("what does not exist is an error") {
  Fixture fixture;
  REQUIRE(call("Account", "__createShared__", args("a")) == result("a"));
  CHECK(call("a", "nope") == error("Could not find function: nope"));
  CHECK(call("nope", "balance") == error("Could not find context: nope"));
  CHECK(call("Echo", "nope") == error("Could not find function: nope"));
  // a member function needs an instance, a static one the class
  CHECK(is_error(call("Account", "balance")));
  CHECK(is_error(call("a", "__delete__", args("a"))));
}

TEST_CASE("wrong arguments are an error") {
  CHECK(call("Echo", "integer", args("1")) ==
        error("Could not find function: integer-string"));
  CHECK(call("Echo", "integer") == error("Could not find function: integer"));
  CHECK(call("Echo", "integer", args(1, 2)) ==
        error("Could not find function: integer-number:number"));
  CHECK(is_error(call("Echo", "text", args(nullptr))));
  CHECK(is_error(call("Echo", "list", args(json::array({1, "x"})))));
  CHECK(is_error(call("Echo", "integer", json{{"v", 1}})));
}

TEST_CASE("missing arguments count as none") {
  Fixture fixture;
  REQUIRE(call("Account", "__createShared__", args("a", 5)) == result("a"));
  json j{{"c", "a"}, {"f", "balance"}};
  LocalFactory::call(j);
  CHECK(j["r"] == 5);
}

TEST_CASE("an exception becomes the error, whatever throws it") {
  Fixture fixture;
  CHECK(call("Failing", "__createShared__", args("f", 1)) ==
        error("constructor"));
  REQUIRE(call("Failing", "__createShared__", args("f")) == result("f"));
  CHECK(call("f", "nothing") == error("nothing"));
  CHECK(call("f", "value") == error("value"));
  CHECK(call("Failing", "static_nothing") == error("static nothing"));
  CHECK(call("Failing", "static_value") == error("static value"));
}

TEST_CASE("an instance goes on after an exception") {
  Fixture fixture;
  REQUIRE(call("Account", "__createShared__", args("a", 5)) == result("a"));
  CHECK(call("a", "withdraw", args(9)) == error("not enough money"));
  CHECK(call("a", "withdraw", args(2)) == result(nullptr));
  CHECK(call("a", "balance") == result(3));
}

TEST_CASE("a call as text is answered as text") {
  const json answer = json::parse(LocalFactory::call(
      std::string(R"({"c":"Echo","f":"integer","a":[1],"i":"7"})")));
  CHECK(answer["r"] == 1);
  CHECK(answer["i"] == "7");
  CHECK_THROWS(LocalFactory::call(std::string("no json")));
}

// ####################### Callbacks #######################

TEST_CASE("a callback tells its id, its receiver and its arguments") {
  Fixture fixture;
  auto& callbacks = fixture.callbacks;
  REQUIRE(call("Caller", "__createShared__", args("c")) == result("c"));

  SUBCASE("one argument") {
    CHECK(call("c", "number", args("__f__1")) == result(nullptr));
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array({7}));
    CHECK(callbacks[0]["i"] == "__f__1");
    CHECK(callbacks[0]["s"] == "d/h/c");
  }
  SUBCASE("taken by value") {
    CHECK(call("c", "copied", args("__f__1")) == result(nullptr));
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array({7}));
  }
  SUBCASE("several arguments, a defined type among them") {
    CHECK(call("c", "several", args("__f__1")) == result(nullptr));
    REQUIRE(callbacks.size() == 1);
    const json reading{{"unit", "bar"}, {"value", 1.5}, {"raw", {1, 2}}};
    CHECK(callbacks[0]["a"] == json::array({"x", reading}));
  }
  SUBCASE("no argument: an empty list") {
    CHECK(call("c", "nothing", args("__f__1")) == result(nullptr));
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array());
  }
  SUBCASE("between other arguments") {
    CHECK(call("c", "between", args(1, "__f__1", 2)) == result(nullptr));
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array({3}));
    CHECK(callbacks[0]["i"] == "__f__1");
  }
  SUBCASE("kept and called again and again, from any thread") {
    CHECK(call("c", "keep", args("__f__1")) == result(nullptr));
    CHECK(callbacks.empty());
    call("c", "use", args(1));
    call("c", "use", args(2));
    call("c", "use_elsewhere", args(3));
    REQUIRE(callbacks.size() == 3);
    for (int i = 0; i < 3; ++i) {
      CHECK(callbacks[i]["a"] == json::array({i + 1}));
      CHECK(callbacks[i]["i"] == "__f__1");
    }
  }
}

TEST_CASE("anything but an id is no callback") {
  Fixture fixture;
  REQUIRE(call("Caller", "__createShared__", args("c")) == result("c"));
  CHECK(is_error(call("c", "number", args(1))));
  CHECK(fixture.callbacks.empty());
}

// ####################### Instances #######################

TEST_CASE("every constructor creates") {
  Fixture fixture;
  CHECK(call("Account", "__createShared__", args("a")) == result("a"));
  CHECK(call("Account", "__createShared__", args("b", 5)) == result("b"));
  CHECK(call("Account", "__createIsolated__", args("c", "me", 7)) ==
        result("c"));
  CHECK(call("a", "balance") == result(0));
  CHECK(call("b", "balance") == result(5));
  CHECK(call("c", "balance") == result(7));
  CHECK(call("c", "owner") == result("me"));
  CHECK(is_error(call("Account", "__createShared__", args("d", true))));
}

TEST_CASE("instances do not share their state") {
  Fixture fixture;
  call("Account", "__createShared__", args("a"));
  call("Account", "__createShared__", args("b"));
  CHECK(call("a", "deposit", args(5)) == result(5));
  CHECK(call("a", "deposit", args(5)) == result(10));
  CHECK(call("b", "balance") == result(0));
}

TEST_CASE("shared instances are listed, isolated ones are not") {
  Fixture fixture;
  call("Account", "__createShared__", args("a"));
  call("Account", "__createIsolated__", args("b"));
  call("Caller", "__createShared__", args("c"));
  CHECK(LocalFactory::get_instances("Account") ==
        std::vector<std::string>{"a"});
  CHECK(LocalFactory::get_instances("Caller") == std::vector<std::string>{"c"});
  CHECK(LocalFactory::get_instances("Nope").empty());
}

TEST_CASE("creating under a name that exists keeps the instance") {
  Fixture fixture;
  call("Account", "__createShared__", args("a", 5));
  const int alive = Account::alive;
  CHECK(call("Account", "__createShared__", args("a", 9)) == result("a"));
  CHECK(call("a", "balance") == result(5));
  CHECK(Account::alive == alive);
}

TEST_CASE("a constructor that throws leaves nothing behind") {
  Fixture fixture;
  CHECK(call("Account", "__createShared__", args("a", -1)) ==
        error("no debts"));
  CHECK(LocalFactory::get_instances("Account").empty());
  CHECK(is_error(call("a", "balance")));
  CHECK(call("Account", "__createShared__", args("a", 1)) == result("a"));
}

TEST_CASE("deleting destroys the instance and frees its name") {
  Fixture fixture;
  REQUIRE(Account::alive == 0);
  for (const auto& create : {"__createShared__", "__createIsolated__"}) {
    CAPTURE(create);
    call("Account", create, args("a", 5));
    CHECK(Account::alive == 1);
    CHECK(call("Account", "__delete__", args("a")) == result(true));
    CHECK(Account::alive == 0);
    CHECK(LocalFactory::get_instances("Account").empty());
    CHECK(call("a", "balance") == error("Could not find context: a"));
    CHECK(call("Account", "__delete__", args("a")) == result(false));
    call("Account", create, args("a", 6));
    CHECK(call("a", "balance") == result(6));
    call("Account", "__delete__", args("a"));
  }
}

TEST_CASE("delete_instances() deletes shared and isolated ones") {
  call("Account", "__createShared__", args("a"));
  call("Account", "__createIsolated__", args("b"));
  CHECK(Account::alive == 2);
  LocalFactory::delete_instances();
  CHECK(Account::alive == 0);
  CHECK(is_error(call("b", "balance")));
}

TEST_CASE("an instance named like a class leaves the class alone") {
  Fixture fixture;
  call("Account", "__createShared__", args("Echo"));
  CHECK(call("Echo", "integer", args(1)) == result(1));
  call("Account", "__delete__", args("Echo"));
  CHECK(call("Echo", "integer", args(1)) == result(1));
}

// A deadlock would end in the test's time limit
TEST_CASE("bound code may use the factory") {
  Fixture fixture;
  CHECK(call("Curious", "__createShared__", args("c")) == result("c"));
  CHECK(call("c", "look") == result(1));
  CHECK(call("Curious", "__delete__", args("c")) == result(true));
}

// ####################### What is published #######################

TEST_CASE("classes and functions are listed with their signatures") {
  const auto classes = LocalFactory::get_classes();
  CHECK(has(classes, "Account"));
  CHECK(has(classes, "Caller"));

  auto members = LocalFactory::get_member_functions("Account");
  std::sort(members.begin(), members.end());
  CHECK(members == std::vector<std::string>{"balance", "deposit-number",
                                            "owner", "withdraw-number"});

  auto statics = LocalFactory::get_static_functions("Account");
  std::sort(statics.begin(), statics.end());
  CHECK(statics ==
        std::vector<std::string>{
            "__createIsolated__-string", "__createIsolated__-string:number",
            "__createIsolated__-string:string:number",
            "__createShared__-string", "__createShared__-string:number",
            "__createShared__-string:string:number", "__delete__-string"});

  CHECK(has(LocalFactory::get_member_functions("Caller"),
            "between-number:string:number"));
}

TEST_CASE("a class with nothing but static functions is listed") {
  CHECK(has(LocalFactory::get_classes(), "Echo"));
}

TEST_CASE("documentation is published") {
  const json meta = LocalFactory::get_meta_data("Documented");

  const json& has_user = meta["has_user-string:boolean"];
  CHECK(has_user["description"] == "looks a user up");
  CHECK(has_user["ret"] ==
        json{{"type", "boolean"}, {"description", "true if there is one"}});
  REQUIRE(has_user["params"].size() == 2);
  CHECK(has_user["params"][0] == json{{"name", "name"},
                                      {"optional", false},
                                      {"default", nullptr},
                                      {"description", "whom"}});
  CHECK(has_user["params"][1] == json{{"name", "onlyLocal"},
                                      {"optional", true},
                                      {"default", false},
                                      {"description", "skips the directory"}});

  const json& create = meta["__createShared__-string:number"];
  CHECK(create["description"] == "Opens the directory");
  REQUIRE(create["params"].size() == 1);
  CHECK(create["params"][0]["name"] == "port");
  CHECK(create["params"][0]["default"] == 389);

  CHECK(meta["refresh"]["ret"]["type"] == "void");
  // what is not documented has no meta data
  CHECK(LocalFactory::get_meta_data("Caller").empty());
}

TEST_CASE("a documented function without parameters has an empty list") {
  const json meta = LocalFactory::get_meta_data("Documented");
  CHECK(meta["refresh"]["params"] == json::array());
}
