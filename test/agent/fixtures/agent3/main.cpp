#include <vrpc/adapter.hpp>
#include <vrpc/agent.hpp>

#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

// Behaves like a vendor's library that talks to a device
class Device {
 public:
  Device() = default;
  explicit Device(const std::string& address) {
    if (address == "unknown") throw std::runtime_error("no such device");
  }
  int block(int seconds) {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    return seconds;
  }
  int ping() const { return 42; }
  // ISO 8859-1, which JSON can not represent
  std::string name() const { return "Fr\xe4se"; }
};

namespace vrpc {
VRPC_CTOR(Device)
VRPC_CTOR(Device, const std::string&)
VRPC_MEMBER_FUNCTION(Device, int, block, int)
VRPC_CONST_MEMBER_FUNCTION(Device, int, ping)
VRPC_CONST_MEMBER_FUNCTION(Device, std::string, name)
}  // namespace vrpc

int main(int argc, char** argv) {
  auto agent = vrpc::VrpcAgent::from_commandline(argc, argv);
  if (agent) agent->serve();
  return EXIT_SUCCESS;
}
