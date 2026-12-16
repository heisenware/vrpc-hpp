// What a class publishes about side effects (protocol, section 16.3): a
// const member function is declared free of them by the language's own
// promise, VRPC_SIDE_EFFECTS takes that back for one that acts nonetheless
#include <vrpc/adapter.hpp>

#include <cstdlib>

class Meter {
 public:
  Meter() = default;
  int value() const { return _v; }
  int scaled(int f) const { return _v * f; }
  void print() const {}
  void set(int v) { _v = v; }
  std::string name(const std::string& prefix) const { return prefix + "m"; }
  bool configure(int a, int b, int c, int d) { return a + b + c + d > 0; }
  // const, but it moves a valve through the handle it holds
  void open() const {}

 private:
  int _v = 0;
};

namespace vrpc {
VRPC_CTOR(Meter)
VRPC_CONST_MEMBER_FUNCTION(Meter, int, value)
VRPC_CONST_MEMBER_FUNCTION(Meter, int, scaled, int)
VRPC_VOID_MEMBER_FUNCTION_CONST(Meter, print)
VRPC_MEMBER_FUNCTION(Meter, void, set, int)
VRPC_CONST_MEMBER_FUNCTION_X(Meter,
                             std::string, "the name",
                             name, "names the meter",
                             const std::string&, "prefix", required(), "what goes first")
VRPC_MEMBER_FUNCTION_X(Meter,
                       bool, "whether it took",
                       configure, "sets four parameters",
                       int, "a", required(), "first",
                       int, "b", required(), "second",
                       int, "c", required(), "third",
                       int, "d", required(), "fourth")
VRPC_VOID_MEMBER_FUNCTION_CONST(Meter, open)
VRPC_SIDE_EFFECTS(Meter, open)
}  // namespace vrpc

static int failures = 0;

static void expect(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << std::endl;
    ++failures;
  }
}

static bool declared(const vrpc::json& meta, const std::string& name) {
  return meta.contains(name) && meta[name].contains("nosideeffects") &&
         meta[name]["nosideeffects"] == true;
}

int main() {
  const vrpc::json meta = vrpc::LocalFactory::get_meta_data("Meter");
  std::cout << meta.dump() << std::endl;
  expect(declared(meta, "value"), "a const member function is declared");
  expect(declared(meta, "scaled-number"), "per overload, by its signature");
  expect(declared(meta, "print"), "a void const member function is declared");
  expect(!declared(meta, "set-number"), "a non-const one is not");
  expect(declared(meta, "name-string"), "a documented const member function is declared");
  expect(meta["name-string"]["description"] == "names the meter",
         "and keeps its documentation");
  expect(meta["configure-number:number:number:number"]["params"].size() == 4,
         "a documented function with four parameters names all four");
  expect(!declared(meta, "open"), "VRPC_SIDE_EFFECTS takes the declaration back");
  if (failures == 0) std::cout << "all passed" << std::endl;
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
