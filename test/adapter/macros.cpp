// Every variant of the binding macros, with none to six arguments. They are
// written out by hand in adapter.hpp, each one with its own chance to mix
// something up, and Visual Studio expands them in its own way.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <vrpc/adapter.hpp>

using vrpc::json;
using vrpc::LocalFactory;

// The arguments 1, 2, 3 give 123: that tells which one arrived where
static int last = -1;
static int digits(std::initializer_list<int> arguments) {
  last = 0;
  for (const int argument : arguments) last = last * 10 + argument;
  return last;
}

// clang-format off
#define TAKES_UP_TO_SIX(Static, Ret, name, Const)                              \
  Static Ret name() Const { return Ret(digits({})); }                          \
  Static Ret name(int a) Const { return Ret(digits({a})); }                    \
  Static Ret name(int a, int b) Const { return Ret(digits({a, b})); }          \
  Static Ret name(int a, int b, int c) Const {                                 \
    return Ret(digits({a, b, c}));                                             \
  }                                                                            \
  Static Ret name(int a, int b, int c, int d) Const {                          \
    return Ret(digits({a, b, c, d}));                                          \
  }                                                                            \
  Static Ret name(int a, int b, int c, int d, int e) Const {                   \
    return Ret(digits({a, b, c, d, e}));                                       \
  }                                                                            \
  Static Ret name(int a, int b, int c, int d, int e, int f) Const {            \
    return Ret(digits({a, b, c, d, e, f}));                                    \
  }
// clang-format on

struct Functions {
  TAKES_UP_TO_SIX(, int, member, )
  TAKES_UP_TO_SIX(, int, const_member, const)
  TAKES_UP_TO_SIX(static, int, static_function, )
  TAKES_UP_TO_SIX(, int, member_x, )
  TAKES_UP_TO_SIX(, int, const_member_x, const)
  TAKES_UP_TO_SIX(static, int, static_function_x, )
  TAKES_UP_TO_SIX(, void, void_member, )
  TAKES_UP_TO_SIX(, void, void_const_member, const)
  TAKES_UP_TO_SIX(static, void, void_static_function, )
};

struct Constructed {
  Constructed() { digits({}); }
  explicit Constructed(int a) { digits({a}); }
  Constructed(int a, int b) { digits({a, b}); }
  Constructed(int a, int b, int c) { digits({a, b, c}); }
  Constructed(int a, int b, int c, int d) { digits({a, b, c, d}); }
  Constructed(int a, int b, int c, int d, int e) { digits({a, b, c, d, e}); }
  Constructed(int a, int b, int c, int d, int e, int f) {
    digits({a, b, c, d, e, f});
  }
  int alive() { return 1; }
};

struct ConstructedX : Constructed {
  using Constructed::Constructed;
  int alive() { return 1; }
};

// Older names that are kept for programs that use them
struct Deprecated {
  int value() const { return digits({7}); }
};

namespace vrpc {
// clang-format off
VRPC_CTOR(Constructed)
VRPC_CTOR(Constructed, int)
VRPC_CTOR(Constructed, int, int)
VRPC_CTOR(Constructed, int, int, int)
VRPC_CTOR(Constructed, int, int, int, int)
VRPC_CTOR(Constructed, int, int, int, int, int)
VRPC_CTOR(Constructed, int, int, int, int, int, int)

VRPC_MEMBER_FUNCTION(Constructed, int, alive)

VRPC_CTOR_X(ConstructedX, "constructor 0")
VRPC_CTOR_X(ConstructedX, "constructor 1",
            int, "p1", required(), "parameter 1")
VRPC_CTOR_X(ConstructedX, "constructor 2",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2")
VRPC_CTOR_X(ConstructedX, "constructor 3",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3")
VRPC_CTOR_X(ConstructedX, "constructor 4",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4")
VRPC_CTOR_X(ConstructedX, "constructor 5",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5")
VRPC_CTOR_X(ConstructedX, "constructor 6",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5",
            int, "p6", required(), "parameter 6")

VRPC_MEMBER_FUNCTION(ConstructedX, int, alive)

VRPC_MEMBER_FUNCTION(Functions, int, member)
VRPC_MEMBER_FUNCTION(Functions, int, member, int)
VRPC_MEMBER_FUNCTION(Functions, int, member, int, int)
VRPC_MEMBER_FUNCTION(Functions, int, member, int, int, int)
VRPC_MEMBER_FUNCTION(Functions, int, member, int, int, int, int)
VRPC_MEMBER_FUNCTION(Functions, int, member, int, int, int, int, int)
VRPC_MEMBER_FUNCTION(Functions, int, member, int, int, int, int, int, int)

VRPC_MEMBER_FUNCTION_X(Functions, int, "result 0", member_x, "function 0")
VRPC_MEMBER_FUNCTION_X(Functions, int, "result 1", member_x, "function 1",
            int, "p1", required(), "parameter 1")
VRPC_MEMBER_FUNCTION_X(Functions, int, "result 2", member_x, "function 2",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2")
VRPC_MEMBER_FUNCTION_X(Functions, int, "result 3", member_x, "function 3",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3")
VRPC_MEMBER_FUNCTION_X(Functions, int, "result 4", member_x, "function 4",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4")
VRPC_MEMBER_FUNCTION_X(Functions, int, "result 5", member_x, "function 5",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5")
VRPC_MEMBER_FUNCTION_X(Functions, int, "result 6", member_x, "function 6",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5",
            int, "p6", required(), "parameter 6")

VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member)
VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member, int)
VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member, int, int)
VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member, int, int, int)
VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member, int, int, int, int)
VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member, int, int, int, int, int)
VRPC_CONST_MEMBER_FUNCTION(Functions, int, const_member, int, int, int, int, int, int)

VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 0", const_member_x, "function 0")
VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 1", const_member_x, "function 1",
            int, "p1", required(), "parameter 1")
VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 2", const_member_x, "function 2",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2")
VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 3", const_member_x, "function 3",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3")
VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 4", const_member_x, "function 4",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4")
VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 5", const_member_x, "function 5",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5")
VRPC_CONST_MEMBER_FUNCTION_X(Functions, int, "result 6", const_member_x, "function 6",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5",
            int, "p6", required(), "parameter 6")

VRPC_STATIC_FUNCTION(Functions, int, static_function)
VRPC_STATIC_FUNCTION(Functions, int, static_function, int)
VRPC_STATIC_FUNCTION(Functions, int, static_function, int, int)
VRPC_STATIC_FUNCTION(Functions, int, static_function, int, int, int)
VRPC_STATIC_FUNCTION(Functions, int, static_function, int, int, int, int)
VRPC_STATIC_FUNCTION(Functions, int, static_function, int, int, int, int, int)
VRPC_STATIC_FUNCTION(Functions, int, static_function, int, int, int, int, int, int)

VRPC_STATIC_FUNCTION_X(Functions, int, "result 0", static_function_x, "function 0")
VRPC_STATIC_FUNCTION_X(Functions, int, "result 1", static_function_x, "function 1",
            int, "p1", required(), "parameter 1")
VRPC_STATIC_FUNCTION_X(Functions, int, "result 2", static_function_x, "function 2",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2")
VRPC_STATIC_FUNCTION_X(Functions, int, "result 3", static_function_x, "function 3",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3")
VRPC_STATIC_FUNCTION_X(Functions, int, "result 4", static_function_x, "function 4",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4")
VRPC_STATIC_FUNCTION_X(Functions, int, "result 5", static_function_x, "function 5",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5")
VRPC_STATIC_FUNCTION_X(Functions, int, "result 6", static_function_x, "function 6",
            int, "p1", required(), "parameter 1",
            int, "p2", required(), "parameter 2",
            int, "p3", required(), "parameter 3",
            int, "p4", required(), "parameter 4",
            int, "p5", required(), "parameter 5",
            int, "p6", required(), "parameter 6")

VRPC_VOID_MEMBER_FUNCTION(Functions, void_member)
VRPC_VOID_MEMBER_FUNCTION(Functions, void_member, int)
VRPC_VOID_MEMBER_FUNCTION(Functions, void_member, int, int)
VRPC_VOID_MEMBER_FUNCTION(Functions, void_member, int, int, int)
VRPC_VOID_MEMBER_FUNCTION(Functions, void_member, int, int, int, int)
VRPC_VOID_MEMBER_FUNCTION(Functions, void_member, int, int, int, int, int)
VRPC_VOID_MEMBER_FUNCTION(Functions, void_member, int, int, int, int, int, int)

VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member)
VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member, int)
VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member, int, int)
VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member, int, int, int)
VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member, int, int, int, int)
VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member, int, int, int, int, int)
VRPC_VOID_MEMBER_FUNCTION_CONST(Functions, void_const_member, int, int, int, int, int, int)

VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function)
VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function, int)
VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function, int, int)
VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function, int, int, int)
VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function, int, int, int, int)
VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function, int, int, int, int, int)
VRPC_VOID_STATIC_FUNCTION(Functions, void_static_function, int, int, int, int, int, int)

VRPC_VOID_CTOR(Deprecated)
VRPC_MEMBER_FUNCTION_CONST(Deprecated, int, value)

VRPC_CTOR(Functions)
// clang-format on
}  // namespace vrpc

static json call(const std::string& context,
                 const std::string& function,
                 const json& arguments) {
  json j{{"c", context}, {"f", function}, {"a", arguments}};
  last = -1;
  LocalFactory::call(j);
  REQUIRE_MESSAGE(!j.contains("e"), j.dump());
  return j["r"];
}

// 1, 2, 3 for three arguments, and what digits() makes of them
static json arguments(int count) {
  json a = json::array();
  for (int i = 1; i <= count; ++i) a.push_back(i);
  return a;
}
static int expected(int count) {
  int value = 0;
  for (int i = 1; i <= count; ++i) value = value * 10 + i;
  return value;
}

// What a function with that many int arguments is listed as
static std::string listed(const std::string& name,
                          int count,
                          bool is_constructor = false) {
  std::string signature = is_constructor ? "string" : "";
  for (int i = 0; i < count; ++i) {
    if (!signature.empty()) signature += ":";
    signature += "number";
  }
  return signature.empty() ? name : name + "-" + signature;
}

static void check_documentation(const json& meta,
                                const std::string& description,
                                int count) {
  CAPTURE(meta.dump());
  CHECK(meta["description"] == description);
  const json& params = meta["params"];
  REQUIRE(params.size() == static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    CHECK(params[i]["name"] == "p" + std::to_string(i + 1));
    CHECK(params[i]["description"] == "parameter " + std::to_string(i + 1));
    CHECK(params[i]["optional"] == false);
  }
}

TEST_CASE("constructors") {
  for (int n = 0; n <= 6; ++n) {
    CAPTURE(n);
    for (const std::string name : {"Constructed", "ConstructedX"}) {
      CAPTURE(name);
      json a = arguments(n);
      a.insert(a.begin(), "instance");
      for (const auto& create : {"__createShared__", "__createIsolated__"}) {
        CHECK(call(name, create, a) == "instance");
        CHECK(last == expected(n));
        CHECK(call("instance", "alive", json::array()) == 1);
        CHECK(call(name, "__delete__", {"instance"}) == true);
      }
    }
    check_documentation(
        LocalFactory::get_meta_data(
            "ConstructedX")[listed("__createShared__", n, true)],
        "constructor " + std::to_string(n), n);
  }
}

TEST_CASE("functions") {
  call("Functions", "__createShared__", {"functions"});
  const json meta = LocalFactory::get_meta_data("Functions");
  for (int n = 0; n <= 6; ++n) {
    CAPTURE(n);
    for (const std::string name :
         {"member", "const_member", "member_x", "const_member_x"}) {
      CAPTURE(name);
      CHECK(call("functions", name, arguments(n)) == expected(n));
    }
    for (const std::string name : {"static_function", "static_function_x"}) {
      CAPTURE(name);
      CHECK(call("Functions", name, arguments(n)) == expected(n));
    }
    for (const std::string name : {"void_member", "void_const_member"}) {
      CAPTURE(name);
      CHECK(call("functions", name, arguments(n)) == nullptr);
      CHECK(last == expected(n));
    }
    CHECK(call("Functions", "void_static_function", arguments(n)) == nullptr);
    CHECK(last == expected(n));

    for (const std::string name :
         {"member_x", "const_member_x", "static_function_x"}) {
      CAPTURE(name);
      const json& documentation = meta[listed(name, n)];
      check_documentation(documentation, "function " + std::to_string(n), n);
      CHECK(documentation["ret"]["type"] == "number");
      CHECK(documentation["ret"]["description"] ==
            "result " + std::to_string(n));
    }
    // const functions are declared to change nothing, the others are not
    for (const std::string name :
         {"const_member", "const_member_x", "void_const_member"}) {
      CAPTURE(name);
      CHECK(meta[listed(name, n)]["nosideeffects"] == true);
    }
    for (const std::string name :
         {"member", "member_x", "static_function", "static_function_x",
          "void_member", "void_static_function"}) {
      CAPTURE(name);
      const std::string key = listed(name, n);
      const bool is_declared =
          meta.contains(key) && meta[key].contains("nosideeffects");
      CHECK_FALSE(is_declared);
    }
  }
}

TEST_CASE("deprecated macros") {
  call("Deprecated", "__createShared__", {"deprecated"});
  CHECK(call("deprecated", "value", json::array()) == 7);
}
