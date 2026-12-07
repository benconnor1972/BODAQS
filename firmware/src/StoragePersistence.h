#pragma once
#include <cstdint>

namespace StoragePersistence {
// A conservative card-wide epoch observes sector-write errors even when the
// pinned FatFs FSInfo sync path ignores disk_write's result. It does not repair
// dirty flags or make retry/durability claims after an uncertain write.
uint32_t driverFailureEpoch();
void noteDriverFailure();
}
