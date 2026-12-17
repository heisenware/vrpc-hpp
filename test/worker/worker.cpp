// The worker's side of an agent, no broker needed: the hooks, every instance
// and the calls belong to the thread that calls serve(), and end() lets it
// return. On Windows the instance is a COM object of a single-threaded
// apartment, which fails on any other thread.
#include <vrpc/adapter.hpp>
#include <vrpc/agent.hpp>

#ifdef _WIN32
#include <objbase.h>
#include <shlobj.h>
#endif

static std::vector<std::string> events;
static std::thread::id worker;
static int failures = 0;

static void expect(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << std::endl;
    ++failures;
  }
}

static void log_event(const std::string& event) {
  events.push_back(event);
  expect(std::this_thread::get_id() == worker, event + " runs on the worker");
}

class Device {
 public:
  Device() {
    log_event("constructor");
#ifdef _WIN32
    const HRESULT hr =
        CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                         IID_IShellLinkA, reinterpret_cast<void**>(&_link));
    if (FAILED(hr)) throw std::runtime_error("no COM object");
#endif
  }
  ~Device() {
#ifdef _WIN32
    if (_link) _link->Release();
#endif
    log_event("destructor");
  }
  int read() {
    log_event("function");
#ifdef _WIN32
    int hotkey = 0;
    WORD value = 0;
    if (FAILED(_link->SetHotkey(42))) return -1;
    if (FAILED(_link->GetHotkey(&value))) return -1;
    hotkey = value;
    return hotkey;
#else
    return 42;
#endif
  }

 private:
#ifdef _WIN32
  IShellLinkA* _link = nullptr;
#endif
};

namespace vrpc {
VRPC_CTOR(Device)
VRPC_MEMBER_FUNCTION(Device, int, read)
}  // namespace vrpc

static vrpc::json call(const std::string& context,
                       const std::string& function,
                       const vrpc::json& args) {
  vrpc::json j{{"c", context}, {"f", function}, {"a", args}};
  vrpc::LocalFactory::call(j);
  return j;
}

int main() {
  worker = std::this_thread::get_id();

  vrpc::VrpcAgent::Options options;
  options.agent = "worker-test";
  options.broker = "tcp://127.0.0.1:1";  // nobody listens
  options.on_worker_start = [] {
    log_event("start");
#ifdef _WIN32
    expect(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)),
           "COM initializes on the worker");
#endif
    call("Device", "__createShared__", {"device1"});
    expect(call("device1", "read", vrpc::json::array())["r"] == 42,
           "an instance made by the hook can be called");
  };
  options.on_worker_stop = [] {
    log_event("stop");
#ifdef _WIN32
    CoUninitialize();
#endif
  };
  auto agent = vrpc::VrpcAgent::create(options);
  std::thread other([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    agent->end();
  });
  agent->serve();
  other.join();

  const std::vector<std::string> expected{"start", "constructor", "function",
                                          "destructor", "stop"};
  expect(events == expected, "everything happens once and in order");
  expect(vrpc::LocalFactory::get_instances("Device").empty(),
         "no instance outlives the worker's stop hook");

  // a broker that takes the connection and says nothing: the system accepts it
  boost::asio::io_context ioc;
  const auto address = boost::asio::ip::address_v4::loopback();
  boost::asio::ip::tcp::acceptor silent(ioc, {address, 0});
  options = vrpc::VrpcAgent::Options();
  options.agent = "worker-test";
  options.broker =
      "tcp://127.0.0.1:" + std::to_string(silent.local_endpoint().port());
  agent = vrpc::VrpcAgent::create(options);
  std::thread impatient([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    agent->end();
  });
  const auto start = std::chrono::steady_clock::now();
  agent->serve();
  impatient.join();
  expect(std::chrono::steady_clock::now() - start < std::chrono::seconds(3),
         "the agent ends although the broker is silent");

  // the command line completes what the program sets
  const auto parse = [](std::vector<std::string> args) {
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(&arg[0]);
    return bool(vrpc::VrpcAgent::from_commandline(static_cast<int>(argv.size()),
                                                  argv.data()));
  };
  expect(parse({"agent", "--call-timeout", "2.5", "--stuck-after", "60",
                "--max-queued-calls", "3"}),
         "numbers are taken");
  expect(!parse({"agent", "--call-timeout", "soon"}), "a word is refused");
  expect(!parse({"agent", "--stuck-after", "-1"}), "less than zero is refused");
  expect(!parse({"agent", "--stuck-after"}), "a missing number is refused");

  if (failures == 0) std::cout << "all passed" << std::endl;
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
