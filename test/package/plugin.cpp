// Brings a class along when an agent loads it (option -l)
#include <vrpc/adapter.hpp>

class Plugged {
 public:
  int answer() const { return 42; }
};

namespace vrpc {
VRPC_CTOR(Plugged)
VRPC_CONST_MEMBER_FUNCTION(Plugged, int, answer)
}  // namespace vrpc
