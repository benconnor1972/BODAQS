#include "StoragePersistence.h"
#include <atomic>

namespace StoragePersistence {
namespace { std::atomic<uint32_t> failures{0}; }
uint32_t driverFailureEpoch() { return failures.load(std::memory_order_acquire); }
void noteDriverFailure() { failures.fetch_add(1, std::memory_order_release); }
}
