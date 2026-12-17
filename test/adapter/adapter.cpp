// What bound code can be called with, what it answers, and how long its
// instances live. No agent and no broker needed.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <vrpc/adapter.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <mutex>
#include <set>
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

// Every way to hold a number that is smaller than JSON's
struct Packet {
  std::uint8_t id;
  signed char offset;
  float scale;
  int range[2];
  std::array<short, 2> pair;
  std::pair<int, std::string> entry;
  std::tuple<int, bool, unsigned> triple;
  std::set<int> set;
  Counts counts;
  std::map<int, int> table;
  std::vector<std::vector<int>> matrix;
  Mode mode;
  Reading reading;
  json any;
};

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
  static Packet packet(const Packet& v) { return v; }
  static std::uint8_t byte(std::uint8_t v) { return v; }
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
  static std::string heard(const std::string&) { return "a text"; }
  static std::string heard(const std::function<void()>&) {
    return "a callback";
  }
  static std::string whole(int) { return "int"; }
  static std::string whole(unsigned) { return "unsigned"; }
  static std::string list(const std::vector<int>&) { return "numbers"; }
  static std::string list(const std::vector<std::string>&) { return "texts"; }
};

// JSON knows a single type for all its numbers
class Scale {
 public:
  explicit Scale(double) : _made("double") {}
  explicit Scale(int) : _made("int") {}
  const std::string& made() const { return _made; }
  std::string weigh(int) const { return "int"; }
  std::string weigh(double) { return "double"; }
  std::string both(int, int) const { return "int, int"; }
  std::string both(double, double) const { return "double, double"; }

 private:
  std::string _made;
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
  void odd() { throw 42; }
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
VRPC_DEFINE_TYPE(Packet,
                 id,
                 offset,
                 scale,
                 range,
                 pair,
                 entry,
                 triple,
                 set,
                 counts,
                 table,
                 matrix,
                 mode,
                 reading,
                 any)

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
VRPC_STATIC_FUNCTION(Echo, Packet, packet, const Packet&)
VRPC_STATIC_FUNCTION(Echo, std::uint8_t, byte, std::uint8_t)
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
VRPC_STATIC_FUNCTION(Overloaded, std::string, heard, VRPC_CALLBACK())
VRPC_STATIC_FUNCTION(Overloaded, std::string, heard, const std::string&)
VRPC_STATIC_FUNCTION(Overloaded, std::string, whole, int)
VRPC_STATIC_FUNCTION(Overloaded, std::string, whole, unsigned)
VRPC_STATIC_FUNCTION(Overloaded, std::string, list, const std::vector<int>&)
VRPC_STATIC_FUNCTION(Overloaded,
                     std::string,
                     list,
                     const std::vector<std::string>&)

VRPC_CTOR(Scale, int)
VRPC_CTOR(Scale, double)
VRPC_CONST_MEMBER_FUNCTION(Scale, const std::string&, made)
VRPC_CONST_MEMBER_FUNCTION(Scale, std::string, weigh, int)
VRPC_MEMBER_FUNCTION(Scale, std::string, weigh, double)
VRPC_CONST_MEMBER_FUNCTION(Scale, std::string, both, int, int)
VRPC_CONST_MEMBER_FUNCTION(Scale, std::string, both, double, double)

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
VRPC_MEMBER_FUNCTION(Failing, void, odd)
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

// Only what the call adds: {"r": <result>} or {"e": <error>}. Without a sender
// it is the program itself that calls.
static json call_as(const std::string& sender,
                    const std::string& context,
                    const std::string& function,
                    const json& arguments = args()) {
  json j{{"c", context}, {"f", function}, {"a", arguments}};
  if (!sender.empty()) j["s"] = sender;
  LocalFactory::call(j);
  json answer = json::object();
  for (const auto& key : {"r", "e"}) {
    if (j.contains(key)) answer[key] = j[key];
  }
  return answer;
}

static json call(const std::string& context,
                 const std::string& function,
                 const json& arguments = args()) {
  return call_as("d/h/c", context, function, arguments);
}

static json result(const json& value) {
  json j = json::object();
  j["r"] = value;
  return j;
}

// What a function that returns nothing answers
static const json nothing = json::object();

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
  ~Fixture() {
    LocalFactory::register_instance_handler(nullptr);
    LocalFactory::delete_instances();
  }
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
  SUBCASE("too large for 64 bits") {
    CHECK(is_error(call("Echo", "large", args(9223372036854775808u))));
    CHECK(is_error(call("Echo", "large", args(9223372036854775808.0))));
  }
  SUBCASE("too large for a float") {
    CHECK(is_error(call("Echo", "single", args(1e300))));
  }
  SUBCASE("within a list or a defined type") {
    CHECK(is_error(call("Echo", "list", args(json::array({1, 1.9})))));
    const json reading{{"unit", ""}, {"value", 1}, {"raw", {3000000000}}};
    CHECK(is_error(call("Echo", "reading", args(reading))));
  }
  SUBCASE("and the error tells why") {
    CHECK(call("Echo", "integer", args(1.9)) ==
          error("1.9 does not fit, allowed are whole numbers from -2147483648 "
                "to 2147483647"));
  }
}

TEST_CASE("a number that does not fit is found wherever it is") {
  const json packet = json::parse(R"({
    "id": 255, "offset": -128, "scale": 0.5, "range": [1, 2],
    "pair": [1, 2], "entry": [1, "a"], "triple": [1, true, 2],
    "set": [1, 2], "counts": {"a": 1}, "table": [[1, 2], [3, 4]],
    "matrix": [[1], [2, 3]], "mode": 1,
    "reading": {"unit": "bar", "value": 1e300, "raw": [1]},
    "any": [1.5, 1e300, {"a": 18446744073709551615}]
  })");
  REQUIRE(call("Echo", "packet", args(packet)) == result(packet));

  for (const std::string path :
       {"/id", "/offset", "/scale", "/range/1", "/pair/0", "/entry/0",
        "/triple/2", "/set/0", "/counts/a", "/table/0/0", "/table/1/1",
        "/matrix/1/1", "/mode", "/reading/raw/0"}) {
    CAPTURE(path);
    json wrong = packet;
    wrong[json::json_pointer(path)] = 1e300;
    const json answer = call("Echo", "packet", args(wrong));
    REQUIRE(is_error(answer));
    CHECK(answer["e"].get<std::string>().find("1e+300 does not fit") == 0);
  }
}

TEST_CASE("a small number is named as a number") {
  CHECK(call("Echo", "byte", args(255)) == result(255));
  CHECK(call("Echo", "byte", args(256)) ==
        error("256 does not fit, allowed are whole numbers from 0 to 255"));
}

TEST_CASE("a number that does fit is taken, however it is written") {
  const int min = std::numeric_limits<int>::min();
  const int max = std::numeric_limits<int>::max();
  CHECK(call("Echo", "integer", args(min)) == result(min));
  CHECK(call("Echo", "integer", args(max)) == result(max));
  // some languages write whole numbers this way
  CHECK(call("Echo", "integer", args(2.0)) == result(2));
  CHECK(call("Echo", "natural", args(0)) == result(0));
  CHECK(call("Echo", "single", args(0.1)) == result(0.1f));
  CHECK(call("Echo", "real", args(1e300)) == result(1e300));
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
  CHECK(call("Overloaded", "number", args(3000000000)) == result("double"));
  CHECK(is_error(call("Overloaded", "number", args("1"))));

  SUBCASE("constructors and member functions neither") {
    Fixture fixture;
    for (const std::string create :
         {"__createShared__", "__createIsolated__"}) {
      CAPTURE(create);
      CHECK(call("Scale", create, args("i", 1)) == result("i"));
      CHECK(call("Scale", create, args("d", 1.5)) == result("d"));
      CHECK(call("i", "made") == result("int"));
      CHECK(call("d", "made") == result("double"));
      CHECK(call("d", "weigh", args(1)) == result("int"));
      CHECK(call("d", "weigh", args(1.5)) == result("double"));
      CHECK(call("d", "both", args(1, 1)) == result("int, int"));
      CHECK(call("d", "both", args(1, 1.5)) == result("double, double"));
      LocalFactory::delete_instances();
    }
  }
}

TEST_CASE("among overloads that fit alike the last one is called") {
  CHECK(call("Overloaded", "whole", args(1)) == result("unsigned"));
  CHECK(call("Overloaded", "whole", args(-1)) == result("int"));
}

TEST_CASE("a text is no callback, and the id of a callback no text") {
  CHECK(call("Overloaded", "heard", args("x")) == result("a text"));
  CHECK(call("Overloaded", "heard", args("__f__1")) == result("a callback"));
}

TEST_CASE("what a list holds decides between overloads, too") {
  CHECK(call("Overloaded", "list", args(json::array({1, 2}))) ==
        result("numbers"));
  CHECK(call("Overloaded", "list", args(json::array({"a"}))) ==
        result("texts"));
  // neither: an error as for any other wrong argument
  CHECK(is_error(call("Overloaded", "list", args(json::array({true, "a"})))));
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
        error("Could not find function: integer-string, there is "
              "integer-number"));
  CHECK(call("Echo", "integer") ==
        error("Could not find function: integer, there is integer-number"));
  CHECK(call("Echo", "integer", args(1, 2)) ==
        error("Could not find function: integer-number:number, there is "
              "integer-number"));
  CHECK(call("Echo", "nope", args(1)) ==
        error("Could not find function: nope"));
  // as it is listed, not as it is called
  CHECK(call("Echo", "integer-number") ==
        error("Could not find function: integer-number"));
  CHECK(is_error(call("Echo", "text", args(nullptr))));
  CHECK(is_error(call("Echo", "list", args(json::array({1, "x"})))));
  const std::vector<json> no_lists{json{{"v", 1}}, json("x"), json(1), json()};
  for (const json& no_list : no_lists) {
    CHECK(call("Echo", "integer", no_list) ==
          error("The arguments of a request must be an array"));
  }
}

TEST_CASE("an error names every way to call the function") {
  Fixture fixture;
  REQUIRE(call("Account", "__createShared__", args("a")) == result("a"));
  CHECK(call("Account", "__createShared__", args("b", true)) ==
        error("Could not find function: __createShared__-string:boolean, "
              "there is __createShared__-string, "
              "__createShared__-string:number, "
              "__createShared__-string:string:number"));
}

TEST_CASE("a request's own result or error does not come back") {
  json j{{"c", "Echo"}, {"f", "integer"}, {"a", {1}}, {"r", 2}, {"e", "x"}};
  LocalFactory::call(j);
  CHECK(j["r"] == 1);
  CHECK_FALSE(j.contains("e"));
  j["a"] = {"x"};
  LocalFactory::call(j);
  CHECK(j.contains("e"));
  CHECK_FALSE(j.contains("r"));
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
  CHECK(call("a", "withdraw", args(2)) == nothing);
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
    CHECK(call("c", "number", args("__f__1")) == nothing);
    REQUIRE(callbacks.size() == 1);
    // and nothing else of the request, which may be large
    CHECK(callbacks[0] == json{{"a", {7}}, {"i", "__f__1"}, {"s", "d/h/c"}});
  }
  SUBCASE("the version its receiver speaks, when the request has one") {
    json j{{"c", "c"}, {"f", "number"}, {"a", {"__f__1"}}, {"v", 4}};
    LocalFactory::call(j);
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0] == json{{"a", {7}}, {"i", "__f__1"}, {"v", 4}});
  }
  SUBCASE("taken by value") {
    CHECK(call("c", "copied", args("__f__1")) == nothing);
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array({7}));
  }
  SUBCASE("several arguments, a defined type among them") {
    CHECK(call("c", "several", args("__f__1")) == nothing);
    REQUIRE(callbacks.size() == 1);
    const json reading{{"unit", "bar"}, {"value", 1.5}, {"raw", {1, 2}}};
    CHECK(callbacks[0]["a"] == json::array({"x", reading}));
  }
  SUBCASE("no argument: an empty list") {
    CHECK(call("c", "nothing", args("__f__1")) == nothing);
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array());
  }
  SUBCASE("between other arguments") {
    CHECK(call("c", "between", args(1, "__f__1", 2)) == nothing);
    REQUIRE(callbacks.size() == 1);
    CHECK(callbacks[0]["a"] == json::array({3}));
    CHECK(callbacks[0]["i"] == "__f__1");
  }
  SUBCASE("kept and called again and again, from any thread") {
    CHECK(call("c", "keep", args("__f__1")) == nothing);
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

TEST_CASE("a callback may be called by several threads at once") {
  Fixture fixture;
  std::mutex mutex;
  std::map<int, int> counts;
  vrpc::Callback::register_callback_handler([&](const json& j) {
    std::lock_guard<std::mutex> lock(mutex);
    ++counts[j["a"][0].get<int>()];
  });
  REQUIRE(call("Caller", "__createShared__", args("c")) == result("c"));
  REQUIRE(call("c", "keep", args("__f__1")) == nothing);
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i) {
    threads.emplace_back([i] {
      for (int k = 0; k < 200; ++k) call("c", "use", args(i));
    });
  }
  for (auto& thread : threads) thread.join();
  CHECK(counts == std::map<int, int>{{0, 200}, {1, 200}, {2, 200}, {3, 200}});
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

TEST_CASE("a create of a name that exists ignores everything else (INST-4)") {
  Fixture fixture;
  call("Account", "__createShared__", args("a", 5));
  // there is no such constructor
  CHECK(call("Account", "__createShared__", args("a", true)) == result("a"));
  // and it stays what it is
  CHECK(call("Caller", "__createShared__", args("a")) == result("a"));
  CHECK(LocalFactory::get_instances("Caller").empty());
  CHECK(call("a", "balance") == result(5));
}

TEST_CASE("an instance stays shared or isolated (INST-4)") {
  Fixture fixture;
  call("Account", "__createShared__", args("a"));
  call("Account", "__createIsolated__", args("b"));
  CHECK(call("Account", "__createIsolated__", args("a")) ==
        error("Instance 'a' exists as a shared instance"));
  CHECK(call("Account", "__createShared__", args("b")) ==
        error("Instance 'b' exists as an isolated instance"));
  CHECK(Account::alive == 2);
}

TEST_CASE("an isolated instance belongs to who created it (INST-3)") {
  Fixture fixture;
  const std::string owner = "d/h/owner";
  const std::string other = "d/h/other";
  const json refusal = error("Instance 'i' is isolated to another connection");
  CHECK(call_as(owner, "Account", "__createIsolated__", args("i", 5)) ==
        result("i"));
  CHECK(call_as(owner, "i", "deposit", args(1)) == result(6));

  CHECK(call_as(other, "i", "deposit", args(1)) == refusal);
  // also for what it does not have
  CHECK(call_as(other, "i", "nope") == refusal);
  CHECK(call_as(other, "Account", "__createIsolated__", args("i")) == refusal);
  CHECK(call_as(other, "Account", "__delete__", args("i")) == refusal);

  // the program itself may do everything
  CHECK(call_as("", "i", "balance") == result(6));
  CHECK(call_as(owner, "Account", "__createIsolated__", args("i")) ==
        result("i"));
  CHECK(call_as(owner, "i", "balance") == result(6));
  CHECK(call_as(owner, "Account", "__delete__", args("i")) == result(true));
  // the name is free for anybody
  CHECK(call_as(other, "Account", "__createIsolated__", args("i")) ==
        result("i"));
  CHECK(call_as(owner, "i", "balance") == refusal);
}

TEST_CASE("an isolated instance of the program is open to everybody") {
  Fixture fixture;
  CHECK(call_as("", "Account", "__createIsolated__", args("i", 5)) ==
        result("i"));
  CHECK(call("i", "balance") == result(5));
  CHECK(LocalFactory::get_instances("Account").empty());
  CHECK(call("Account", "__delete__", args("i")) == result(true));
}

TEST_CASE("an instance is deleted through its own class (INST-6)") {
  Fixture fixture;
  call("Account", "__createShared__", args("a"));
  CHECK(call("Caller", "__delete__", args("a")) ==
        error("Instance 'a' is not of class 'Caller'"));
  CHECK(call("a", "balance") == result(0));
  CHECK(call("Caller", "__delete__", args("nobody")) == result(false));
}

TEST_CASE("everything a connection holds can be deleted at once (INST-7)") {
  Fixture fixture;
  call_as("d/h/1", "Account", "__createIsolated__", args("a"));
  call_as("d/h/1", "Caller", "__createIsolated__", args("b"));
  call_as("d/h/1", "Account", "__createShared__", args("shared"));
  call_as("d/h/2", "Account", "__createIsolated__", args("c"));
  call_as("", "Account", "__createIsolated__", args("d"));
  LocalFactory::release_connection("d/h/1");
  CHECK(call("a", "balance") == error("Could not find context: a"));
  CHECK(call("b", "nope") == error("Could not find context: b"));
  CHECK(call("shared", "balance") == result(0));
  CHECK(call_as("d/h/2", "c", "balance") == result(0));
  CHECK(call("d", "balance") == result(0));
}

TEST_CASE("every instance that comes or goes is told, once") {
  Fixture fixture;
  std::vector<std::string> told;
  LocalFactory::register_instance_handler(
      [&](const LocalFactory::InstanceInfo& i, bool is_there) {
        told.push_back(std::string(is_there ? "+" : "-") + i.name + " " +
                       i.class_name + (i.is_isolated ? " isolated " : "") +
                       i.owner);
        // the factory may be asked meanwhile
        CHECK(has(LocalFactory::get_instances(i.class_name), i.name) ==
              (is_there && !i.is_isolated));
      });
  typedef std::vector<std::string> Texts;
  call("Account", "__createShared__", args("a"));
  CHECK(told == Texts{"+a Account"});
  call("Account", "__createShared__", args("a"));
  call("Account", "__createIsolated__", args("a"));
  call("Account", "__createShared__", args("bad", -1));
  call("Account", "__delete__", args("nobody"));
  call("Caller", "__delete__", args("a"));
  CHECK(told.size() == 1);
  call("Account", "__delete__", args("a"));
  CHECK(told.back() == "-a Account");
  call_as("d/h/1", "Account", "__createIsolated__", args("i"));
  CHECK(told.back() == "+i Account isolated d/h/1");
  LocalFactory::release_connection("d/h/1");
  CHECK(told.back() == "-i Account isolated d/h/1");
  call("Account", "__createShared__", args("b"));
  LocalFactory::delete_instances();
  CHECK(told.back() == "-b Account");
  CHECK(told.size() == 6);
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
  // its name would stand for both
  CHECK(call("Account", "__createShared__", args("Echo")) ==
        error(R"(Invalid instance name: "Echo" is the name of a class)"));
  CHECK(call("Account", "__createIsolated__", args("Account")) ==
        error(R"(Invalid instance name: "Account" is the name of a class)"));
  CHECK(Account::alive == 0);
  CHECK(call("Echo", "integer", args(1)) == result(1));
  call("Account", "__delete__", args("Echo"));
  CHECK(call("Echo", "integer", args(1)) == result(1));
}

TEST_CASE("an instance name has to be a level of an MQTT topic") {
  Fixture fixture;
  for (const std::string& name :
       {std::string(), std::string("a/b"), std::string("#"), std::string("a#"),
        std::string("+"), std::string("a+"), std::string("*"),
        std::string("a*"), std::string("__static__"), std::string("a\n"),
        std::string("a\0b", 3), std::string("\x7f"), std::string("\xc2\x85"),
        std::string("\xef\xbf\xbe"), std::string("\xef\xb7\x90"),
        std::string("\xf0\x9f\xbf\xbf")}) {
    CAPTURE(name);
    CHECK(call("Account", "__createShared__", args(name)) ==
          error("Invalid instance name: " + json(name).dump()));
    CHECK(is_error(call("Account", "__createIsolated__", args(name))));
  }
  CHECK(Account::alive == 0);
  for (const std::string name :
       {"a b", "a.b", "a:b", "Z\xc3\xa4hler", "\xf0\x9f\x99\x82",
        "\xe6\x97\xa5\xe6\x9c\xac", "__a__", "$"}) {
    CAPTURE(name);
    CHECK(call("Account", "__createShared__", args(name)) == result(name));
  }
}

// A deadlock would end in the test's time limit
TEST_CASE("bound code may use the factory") {
  Fixture fixture;
  CHECK(call("Curious", "__createShared__", args("c")) == result("c"));
  CHECK(call("c", "look") == result(1));
  CHECK(call("Curious", "__delete__", args("c")) == result(true));
}

// ####################### Calling all instances #######################

// An entry of the answer
static json entry(const std::string& id, const json& value) {
  return {{"id", id}, {"val", value}};
}

static json failed(const std::string& id, const std::string& message) {
  return {{"id", id}, {"err", {{"message", message}}}};
}

TEST_CASE("all shared instances of a class are called (ALL-1, ALL-2)") {
  Fixture fixture;
  CHECK(call("Account", "__callAll__", args("balance")) ==
        result(json::array()));
  call("Account", "__createShared__", args("b", 2));
  call("Account", "__createShared__", args("a", 1));
  call("Account", "__createShared__", args("c", 30));
  call("Account", "__createIsolated__", args("i", 9));
  call("Caller", "__createShared__", args("other"));
  CHECK(call("Account", "__callAll__", args("balance")) ==
        result({entry("a", 1), entry("b", 2), entry("c", 30)}));
  CHECK(call("Account", "__callAll__", args("deposit", 1)) ==
        result({entry("a", 2), entry("b", 3), entry("c", 31)}));
  // each for itself
  CHECK(call("Account", "__callAll__", args("withdraw", 3)) ==
        result({failed("a", "not enough money"), json{{"id", "b"}},
                json{{"id", "c"}}}));
  CHECK(call("i", "balance") == result(9));
}

TEST_CASE("only what the class lists can be called on all (ALL-1)") {
  Fixture fixture;
  call("Account", "__createShared__", args("a"));
  for (const std::string name :
       {"nope", "__delete__", "__registrations__", "__end__", "__callAll__",
        "__unsubscribe__", "deposit-number", ""}) {
    CAPTURE(name);
    for (const json& arguments : {args(name), args(name, "a")}) {
      CHECK(call("Account", "__callAll__", arguments) ==
            error("Could not find function: " + name));
    }
  }
  CHECK(call("Account", "__callAll__", args("deposit", "x")) ==
        error("Could not find function: deposit-string, there is "
              "deposit-number"));
  for (const json& arguments : {args(), args(1), args(nullptr)}) {
    CHECK(call("Account", "__callAll__", arguments) ==
          error("The function to call must be a string"));
  }
  CHECK(call("a", "__callAll__", args("balance")) ==
        error("Could not find function: __callAll__"));
  CHECK(call("a", "balance") == result(0));
}

TEST_CASE("an odd exception concerns its instance only") {
  Fixture fixture;
  call("Failing", "__createShared__", args("a"));
  call("Failing", "__createShared__", args("b"));
  CHECK(call("Failing", "__callAll__", args("odd")) ==
        result({failed("a", "Unknown exception"),
                failed("b", "Unknown exception")}));
}

TEST_CASE("a selection calls those it matches (ALL-4, ALL-5)") {
  Fixture fixture;
  for (const std::string name :
       {"line-1", "line-2", "line-", "pump-1", "a.b", "Line-1"}) {
    call("Account", "__createShared__", args(name));
  }
  call("Account", "__createIsolated__", args("line-3"));
  const auto select = [](const json& selection) {
    const json answer =
        call("Account", "__callMatching__", args(selection, "balance"));
    REQUIRE(answer.contains("r"));
    std::string names;
    for (const auto& e : answer["r"]) names += e["id"].get<std::string>() + " ";
    return names;
  };
  CHECK(select("*") == "Line-1 a.b line- line-1 line-2 pump-1 ");
  CHECK(select("line-*") == "line- line-1 line-2 ");
  CHECK(select("*-1") == "Line-1 line-1 pump-1 ");
  CHECK(select("l*n*-*1") == "line-1 ");
  CHECK(select("**") == select("*"));
  CHECK(select("line-1") == "line-1 ");
  CHECK(select("line") == "");
  // nothing else is special
  CHECK(select("line-?") == "");
  CHECK(select("a?b") == "");
  CHECK(select("line-[12]") == "");
  // a list, of which one may match
  CHECK(select(json::array({"pump-1", "line-*", "line-1"})) ==
        "line- line-1 line-2 pump-1 ");
  CHECK(select(json::array({"x"})) == "");
  // no backtracking a name could make explode
  call("Account", "__createShared__", args(std::string(20000, 'a')));
  std::string pattern;
  for (int i = 0; i < 1000; ++i) pattern += "a*";
  CHECK(select(pattern + "b") == "");
}

TEST_CASE("what is no selection is an error") {
  Fixture fixture;
  call("Account", "__createShared__", args("a"));
  for (const json& selection :
       {json(""), json::array(), json::array({""}), json::array({"a", 1}),
        json(42), json(), json{{"a", 1}}}) {
    CHECK(call("Account", "__callMatching__", args(selection, "balance")) ==
          error("Invalid selection: " + selection.dump() +
                " (a pattern or a list of them)"));
  }
  CHECK(call("Account", "__callMatching__") ==
        error("Invalid selection: null (a pattern or a list of them)"));
  CHECK(call("Account", "__callMatching__", args("*")) ==
        error("The function to call must be a string"));
  CHECK(call("Account", "__callMatching__", args("*", "nope")) ==
        error("Could not find function: nope"));
}

TEST_CASE("callbacks of all name their instance first (ALL-3)") {
  Fixture fixture;
  call("Caller", "__createShared__", args("a"));
  call("Caller", "__createShared__", args("b"));
  CHECK(call("Caller", "__callAll__", args("number", "__f__1")) ==
        result({json{{"id", "a"}}, json{{"id", "b"}}}));
  const json expected{{"i", "__f__1"}, {"s", "d/h/c"}};
  REQUIRE(fixture.callbacks.size() == 2);
  for (std::size_t i = 0; i < 2; ++i) {
    json callback = fixture.callbacks[i];
    CHECK(callback["a"] == json::array({i == 0 ? "a" : "b", 7}));
    callback.erase("a");
    CHECK(callback == expected);
  }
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
            "__callAll__", "__callMatching__", "__createIsolated__-string",
            "__createIsolated__-string:number",
            "__createIsolated__-string:string:number",
            "__createShared__-string", "__createShared__-string:number",
            "__createShared__-string:string:number", "__delete__-string"});

  CHECK(has(LocalFactory::get_member_functions("Caller"),
            "between-number:string:number"));
}

TEST_CASE("a class with nothing but static functions is listed") {
  CHECK(has(LocalFactory::get_classes(), "Echo"));
  // without instances there is nothing to call them all
  const auto statics = LocalFactory::get_static_functions("Echo");
  CHECK_FALSE(has(statics, "__callAll__"));
  CHECK_FALSE(has(statics, "__callMatching__"));
  CHECK(call("Echo", "__callAll__", args("integer", 1)) ==
        error("Could not find function: __callAll__"));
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
}

TEST_CASE("what is not documented has no meta data: an empty object") {
  CHECK(LocalFactory::get_meta_data("Caller") == json::object());
  CHECK(LocalFactory::get_meta_data("Nope") == json::object());
}

TEST_CASE("a documented function without parameters has an empty list") {
  const json meta = LocalFactory::get_meta_data("Documented");
  CHECK(meta["refresh"]["params"] == json::array());
}

TEST_CASE("only what changes nothing in any overload is declared so") {
  const json meta = LocalFactory::get_meta_data("Scale");
  CHECK(meta["both-number:number"]["nosideeffects"] == true);
  // one of the two is not const, and the name stands for both
  CHECK_FALSE(meta["weigh-number"].contains("nosideeffects"));
}
