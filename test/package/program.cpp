// Creates an agent with the given arguments and calls a class it does not know
// itself. No broker needed, it never connects.
#include <vrpc/agent.hpp>

static vrpc::json call(const std::string& context,
                       const std::string& function,
                       const vrpc::json& args) {
  vrpc::json j{{"c", context}, {"f", function}, {"a", args}};
  vrpc::LocalFactory::call(j);
  return j;
}

int main(int argc, char** argv) {
  try {
    if (!vrpc::VrpcAgent::from_commandline(argc, argv)) return EXIT_FAILURE;
    call("Plugged", "__createShared__", {"plugged"});
    const auto result = call("plugged", "answer", vrpc::json::array());
    std::cout << "called: " << result["r"] << std::endl;
  } catch (const std::exception& e) {
    std::cout << "refused: " << e.what() << std::endl;
  }
}
