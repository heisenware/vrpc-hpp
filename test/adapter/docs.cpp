// What docs/adapter.md says about code that can not be changed: how to bind it,
// and the way around what can not be bound directly
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <vrpc/adapter.hpp>

#include <memory>

using vrpc::json;

namespace plant {
enum class Mode { manual, automatic };

struct Job {
  std::string name;
};

class Axis {
 public:
  explicit Axis(double limit = 100) : _limit(limit) {}
  virtual ~Axis() = default;
  double limit() const { return _limit; }
  std::string name() const { return "axis"; }
  double moveTo(double position, double speed = 2) { return position * speed; }

 private:
  double _limit;
};

class Machine : public Axis {
 public:
  using Axis::Axis;
  Mode mode() const { return _mode; }
  void setMode(Mode mode) { _mode = mode; }
  std::shared_ptr<Job> lastJob() const { return _job; }
  void run(const Job& job) { _job = std::make_shared<Job>(job); }

 private:
  Mode _mode = Mode::manual;
  std::shared_ptr<Job> _job;
};
}  // namespace plant

class Robot : public plant::Machine {
 public:
  using Machine::Machine;
  std::string name() const { return Machine::name(); }
  double moveTo(double position) { return Machine::moveTo(position); }
  double moveTo(double position, double speed) {
    return Machine::moveTo(position, speed);
  }
};

namespace vrpc {
VRPC_DEFINE_TYPE(plant::Job, name)
void to_json(json& j, const std::shared_ptr<plant::Job>& job) {
  j = job ? json(*job) : json();
}
VRPC_JSON_SERIALIZE_ENUM(plant::Mode,
                         {{plant::Mode::manual, "manual"},
                          {plant::Mode::automatic, "automatic"}})

VRPC_CTOR(plant::Axis, double)
VRPC_CONST_MEMBER_FUNCTION(plant::Axis, double, limit)

VRPC_CTOR(plant::Machine)
VRPC_CONST_MEMBER_FUNCTION(plant::Machine, plant::Mode, mode)
VRPC_MEMBER_FUNCTION(plant::Machine, void, setMode, plant::Mode)
VRPC_MEMBER_FUNCTION(plant::Machine, void, run, const plant::Job&)
VRPC_CONST_MEMBER_FUNCTION(plant::Machine, std::shared_ptr<plant::Job>, lastJob)

VRPC_CTOR(Robot)
VRPC_CTOR(Robot, double)
VRPC_CONST_MEMBER_FUNCTION(Robot, std::string, name)
VRPC_MEMBER_FUNCTION(Robot, double, moveTo, double)
VRPC_MEMBER_FUNCTION(Robot, double, moveTo, double, double)
}  // namespace vrpc

static json call(const std::string& context,
                 const std::string& function,
                 const std::vector<json>& arguments = {}) {
  json j{{"c", context}, {"f", function}, {"a", arguments}};
  vrpc::LocalFactory::call(j);
  if (j.contains("e")) return j["e"];
  return j.value("r", json());
}

TEST_CASE("a class in a namespace is called with its full name") {
  CHECK(call("plant::Axis", "__createShared__", {"axis", 12}) == "axis");
  CHECK(call("axis", "limit") == 12);
}

TEST_CASE("an enum may travel as names") {
  REQUIRE(call("plant::Machine", "__createShared__", {"m"}) == "m");
  CHECK(call("m", "mode") == "manual");
  CHECK(call("m", "setMode", {"automatic"}) == json());
  CHECK(call("m", "mode") == "automatic");
  // an unknown one is the first
  CHECK(call("m", "setMode", {"nonsense"}) == json());
  CHECK(call("m", "mode") == "manual");
}

TEST_CASE("a shared pointer is a result with a to_json of its own") {
  REQUIRE(call("plant::Machine", "__createShared__", {"p"}) == "p");
  CHECK(call("p", "lastJob") == json());
  call("p", "run", {json{{"name", "first"}}});
  CHECK(call("p", "lastJob") == json{{"name", "first"}});
}

TEST_CASE("a class of one's own offers what is inherited or has a default") {
  CHECK(call("Robot", "__createShared__", {"r"}) == "r");
  CHECK(call("Robot", "__createShared__", {"limited", 5}) == "limited");
  CHECK(call("r", "name") == "axis");
  CHECK(call("r", "moveTo", {3}) == 6);
  CHECK(call("r", "moveTo", {3, 5}) == 15);
}

TEST_CASE("an error tells the types of all arguments there should be") {
  REQUIRE(call("plant::Machine", "__createShared__", {"e"}) == "e");
  CHECK(call("e", "setMode") ==
        "Could not find function: setMode, there is setMode-string");
}
