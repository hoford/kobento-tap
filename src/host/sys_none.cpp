// No native SystemService on this platform (yet): Taps needing system.* do not load.
#include "host/services.h"

namespace taphost {
std::shared_ptr<SystemService> nativeSystem() { return nullptr; }
}  // namespace taphost
