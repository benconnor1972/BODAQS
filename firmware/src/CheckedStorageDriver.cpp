#include "RecordingFeatures.h"
#include "StoragePathProbe.h"
#include "StoragePersistence.h"

#if defined(ARDUINO_ARCH_ESP32) && !BODAQS_PRODUCTION_RECORDING && !BODAQS_STORAGE_PATH_PROBE
#include "sdmmc_cmd.h"
extern "C" esp_err_t __real_sdmmc_write_sectors(sdmmc_card_t*, const void*, size_t, size_t);
extern "C" esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t* card, const void* bytes, size_t start, size_t count) {
  const auto result = __real_sdmmc_write_sectors(card, bytes, start, count);
  if (result != ESP_OK) StoragePersistence::noteDriverFailure();
  return result;
}
#endif
