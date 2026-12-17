// What an agent takes from its command line and its options, no broker needed
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <vrpc/adapter.hpp>
#include <vrpc/agent.hpp>

#include <cerrno>
#include <cstdio>
#include <regex>
#include <sstream>

using vrpc::VrpcAgent;

#ifdef __linux__
// Takes the place of the C library's, to test with and without a login
static bool has_login = true;
extern "C" int getlogin_r(char* name, size_t size) {
  std::snprintf(name, size, "%s", has_login ? "somebody" : "garbage");
  // Without a login the content is not specified
  return has_login ? 0 : ENXIO;
}
#endif

// Collects what is printed while it lives, warnings included
class Printed {
 public:
  Printed()
      : _cout(std::cout.rdbuf(_out.rdbuf())),
        _cerr(std::cerr.rdbuf(_out.rdbuf())) {}
  ~Printed() {
    std::cout.rdbuf(_cout);
    std::cerr.rdbuf(_cerr);
  }
  std::string text() const { return _out.str(); }

 private:
  std::ostringstream _out;
  std::streambuf* _cout;
  std::streambuf* _cerr;
};

static std::shared_ptr<VrpcAgent> parse(
    std::vector<std::string> arguments,
    const VrpcAgent::Options& defaults = VrpcAgent::Options()) {
  arguments.insert(arguments.begin(), "agent");
  std::vector<char*> argv;
  for (auto& argument : arguments) argv.push_back(&argument[0]);
  return VrpcAgent::from_commandline(static_cast<int>(argv.size()), argv.data(),
                                     defaults);
}

// What an agent says about itself when it starts. It ends at once, and nobody
// listens on that port.
static std::string introduction(std::vector<std::string> arguments,
                                VrpcAgent::Options defaults = {}) {
  std::shared_ptr<VrpcAgent> agent;
  defaults.on_worker_start = [&] { agent->end(); };
  arguments.insert(arguments.end(), {"-b", "tcp://127.0.0.1:1"});
  agent = parse(arguments, defaults);
  REQUIRE(agent);
  Printed printed;
  agent->serve();
  return printed.text();
}

static bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

TEST_CASE("the command line names the agent") {
  const std::string text =
      introduction({"-d", "some.domain", "-a", "some-agent", "-u", "me"});
  CAPTURE(text);
  CHECK(contains(text, "Domain : some.domain\n"));
  CHECK(contains(text, "Agent  : some-agent\n"));
  CHECK(contains(text, "Broker : tcp://127.0.0.1:1\n"));
  CHECK(contains(text, "Username : me\n"));
}

TEST_CASE("the command line goes before the program's options") {
  VrpcAgent::Options defaults;
  defaults.domain = "programmed.domain";
  defaults.agent = "programmed-agent";
  const std::string text = introduction({"-a", "another-agent"}, defaults);
  CAPTURE(text);
  CHECK(contains(text, "Domain : programmed.domain\n"));
  CHECK(contains(text, "Agent  : another-agent\n"));
}

TEST_CASE("the password is not printed") {
  const std::string text = introduction({"-u", "me", "-p", "s3cret"});
  CHECK_FALSE(contains(text, "s3cret"));
  CHECK(contains(text, "Password : ***\n"));
}

TEST_CASE("--help and --version print and create no agent") {
  Printed printed;
  SUBCASE("--help") {
    CHECK_FALSE(parse({"--help"}));
    for (const auto& option :
         {"-d ", "-a ", "-u ", "-p ", "-b ", "-v ", "--bestEffort",
          "--no-bestEffort", "--verify-broker", "--ca-file", "--call-timeout",
          "--max-queued-calls", "--stuck-after"}) {
      CAPTURE(option);
      CHECK(contains(printed.text(), option));
    }
  }
  SUBCASE("--version") {
    CHECK_FALSE(parse({"--version"}));
    std::ostringstream version;
    version << VRPC_VERSION_MAJOR << "." << VRPC_VERSION_MINOR << "."
            << VRPC_VERSION_PATCH << "\n";
    CHECK(printed.text() == version.str());
  }
}

TEST_CASE("the defaults are those the documentation names") {
  const VrpcAgent::Options options;
  CHECK(options.domain == "vrpc");
#ifdef VRPC_USE_TLS
  CHECK(options.broker == "mqtts://broker.hivemq.com:8883");
#else
  CHECK(options.broker == "mqtt://broker.hivemq.com:1883");
#endif
  CHECK(options.best_effort);
  CHECK(options.call_timeout.count() == 0);
  CHECK(options.max_queued_calls == 0);
  CHECK(options.stuck_after.count() == 0);
  CHECK_FALSE(options.verify_broker);
  CHECK(options.ca_file.empty());
  CHECK(options.presence_window == std::chrono::seconds(90));
}

TEST_CASE("a broker needs a scheme") {
  CHECK_THROWS_AS(parse({"-b", "localhost"}), std::runtime_error);
  CHECK_THROWS_AS(parse({"-b", "localhost:1883"}), std::runtime_error);
  for (const auto& scheme : {"tcp", "mqtt", "ssl", "mqtts"}) {
    CAPTURE(scheme);
    CHECK_NOTHROW(parse({"-b", std::string(scheme) + "://localhost"}));
    CHECK_NOTHROW(parse({"-b", std::string(scheme) + "://localhost:1883"}));
  }
}

#ifdef VRPC_USE_TLS
TEST_CASE("an agent says so when it does not check the broker") {
  const std::string warning = "certificate is not checked";
  CHECK(contains(introduction({}), warning));
  CHECK_FALSE(contains(introduction({"--verify-broker"}), warning));
  VrpcAgent::Options defaults;
  defaults.verify_broker = true;
  CHECK_FALSE(contains(introduction({}, defaults), warning));
}

TEST_CASE("a file without certificates is an error, not a risk") {
  for (const std::string file : {"no-such-file", "."}) {
    CAPTURE(file);
    CHECK_THROWS_WITH_AS(
        parse({"-b", "ssl://localhost", "--ca-file", file}),
        doctest::Contains(("No certificates in \"" + file + "\"").c_str()),
        std::invalid_argument);
  }
}
#else
TEST_CASE("an agent without TLS does not pretend to have it") {
  // Nothing but the port follows from the address
  VrpcAgent::Options options;
  options.agent = "agent";
  const std::string warning = "is not encrypted";
  const auto introduce = [&](const std::string& broker) {
    std::shared_ptr<VrpcAgent> agent;
    options.broker = broker;
    options.on_worker_start = [&] { agent->end(); };
    agent = VrpcAgent::create(options);
    Printed printed;
    agent->serve();
    return printed.text();
  };
  CHECK(contains(introduce("ssl://127.0.0.1:1"), warning));
  CHECK(contains(introduce("mqtts://127.0.0.1:1"), warning));
  CHECK_FALSE(contains(introduce("tcp://127.0.0.1:1"), warning));
  CHECK_FALSE(contains(introduce("mqtt://127.0.0.1:1"), warning));

  CHECK_THROWS_AS(parse({"--verify-broker"}), std::invalid_argument);
  CHECK_THROWS_AS(parse({"--ca-file", "cert.pem"}), std::invalid_argument);
}
#endif

TEST_CASE("--ca-file needs a file") {
  Printed printed;
  CHECK_FALSE(parse({"--ca-file"}));
  CHECK_FALSE(parse({"--ca-file", ""}));
  CHECK(contains(printed.text(), "--ca-file needs"));
}

TEST_CASE("domain and agent have to be levels of an MQTT topic") {
  for (const std::string name : {"a/b", "a+", "#", "*", "a\n"}) {
    CAPTURE(name);
    CHECK_THROWS_WITH_AS(parse({"-d", name}),
                         ("Invalid domain: " + vrpc::json(name).dump()).c_str(),
                         std::invalid_argument);
    CHECK_THROWS_WITH_AS(parse({"-a", name}),
                         ("Invalid agent: " + vrpc::json(name).dump()).c_str(),
                         std::invalid_argument);
  }
  CHECK_THROWS_AS(parse({"-d", ""}), std::invalid_argument);
  CHECK_NOTHROW(parse({"-d", "some.domain", "-a", "me@host-linux: 1"}));
}

#ifdef _WIN32
TEST_CASE("an agent without a name gets one that tells where it runs") {
  const std::string text = introduction({});
  CAPTURE(text);
  CHECK(std::regex_search(
      text, std::regex("Agent  : unknown-\\d+@[^\\n]+-win32-cpp\\n")));
  CHECK(introduction({}) == text);
}
#endif

#ifndef VRPC_WITH_DL
TEST_CASE("an agent that can not load plugins refuses to") {
  CHECK_THROWS_WITH_AS(
      parse({"-l", "plugin.so"}),
      "Cannot load \"plugin.so\": compiled without VRPC_WITH_DL",
      std::invalid_argument);
}
#endif

#ifdef __linux__
TEST_CASE("an agent without a name gets one that tells where it runs") {
  has_login = true;
  SUBCASE("with a login") {
    const std::string text = introduction({});
    CAPTURE(text);
    CHECK(std::regex_search(
        text, std::regex("Agent  : somebody-\\d+@[^\\n]+-linux-cpp\\n")));
    // and keeps it
    CHECK(introduction({}) == text);
  }
  SUBCASE("without a login, as in a container or a service") {
    has_login = false;
    const std::string text = introduction({});
    CAPTURE(text);
    CHECK(std::regex_search(
        text, std::regex("Agent  : [^-\\n]+-\\d+@[^\\n]+-linux-cpp\\n")));
    CHECK_FALSE(contains(text, "garbage"));
  }
}
#endif

TEST_CASE("an exception of on_worker_start leaves serve()") {
  VrpcAgent::Options options;
  options.agent = "agent";
  options.broker = "tcp://127.0.0.1:1";
  options.on_worker_start = [] { throw std::runtime_error("no library"); };
  Printed printed;
  const auto agent = VrpcAgent::create(options);
  CHECK_THROWS_WITH_AS(agent->serve(), "no library", std::runtime_error);
}
