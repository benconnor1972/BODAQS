#include "RecordingProfileMigration.h"
#if defined(ARDUINO_ARCH_ESP32)
#include "RecordingProfileCardStorage.h"
#include "RecordingProfileService.h"
#include "RecordingProfileStorage.h"
#include "RecordingProfileEvidence.h"
#include "ProductionConfigMigration.h"
#include <cstring>
#include <new>

namespace RecordingProfiles {
namespace {
char retirePath[64]={};char retireRevision[17]={};uint32_t retireOperation=0;
}
std::unique_ptr<Input> stageLegacyMigration(const char* expected,char* error,size_t capacity) {
  const auto fail=[&](const char* detail)->std::unique_ptr<Input> {if(error && capacity)snprintf(error,capacity,"%s",detail);return nullptr;};
  if(!ConfigManager::migrationPending() || ConfigManager::usesProfileDocument() ||
      !expected || ConfigManager::migrationRevision()!=expected || !ConfigManager::legacyMigrationValid())return fail("Legacy migration preview changed or requires repair");
  if(!ConfigManager::beginManagedConfigurationChange())return fail("Configuration is locked");
  struct Release {~Release(){ConfigManager::endProfileChange();}} release;
  CardCommitStorage storage;if(!storage.ensureConfigDirectory())return fail("Configuration directory unavailable");
  auto original=storage.read(ConfigManager::legacyConfigurationPath());char revision[17];
  if(!original || !contentRevision(*original,revision) || strcmp(revision,expected))return fail("Original legacy configuration changed; reload configuration");
  // The original remains at its active path until reviewed application succeeds.
  if(!verifyLegacyBackup(storage,*original,expected,error,capacity))return nullptr;
  original->finishReading();original.reset();
  if(storage.exists(kMigrationPath) && !preserveInterruptedFile(storage,kMigrationPath,"migration"))return fail("Cannot preserve previous migration proposal");
  auto output=storage.write(kMigrationPath);if(!output)return fail("Cannot stage migration proposal");
  // Missing policy is best effort. The legacy parsed strict value is retained
  // whenever it was explicit, including an earlier production migration.
  const bool explicitPolicy=ConfigManager::migrationHasExplicitPolicy();
  const bool written=writeLegacyProposal(ConfigManager::get(),expected,explicitPolicy,*output,error,capacity);
  const bool closed=output->close();output.reset();
  if(!written || !closed || !storage.healthy())return fail("Migration proposal persistence failed");
  auto input=storage.read(kMigrationPath);
  std::unique_ptr<Document> proposal(new(std::nothrow) Document);
  std::unique_ptr<LoggerConfig> defaults(new(std::nothrow) LoggerConfig);
  if(!input || !proposal || !defaults)return fail("Migration verification memory unavailable");
  ConfigManager::initializeDefaults(*defaults);
  if(!proposal->load(*input,*defaults))return fail(proposal->error());
  if(!verifyLegacyProposal(ConfigManager::get(),expected,explicitPolicy,*input,error,capacity))return fail("Migration proposal read-back differs");
  if(error && capacity)error[0]=0;
  return input;
}
bool acceptLegacyMigration(const char* revision,CommitResult& result) {
  char error[160];auto replacement=stageLegacyMigration(revision,error,sizeof error);
  if(!replacement) {result=CommitResult{};snprintf(result.detail,sizeof result.detail,"%s",error);return false;}
  const auto legacy=String(ConfigManager::legacyConfigurationPath());
  if(!replaceConfiguration(*replacement,"",true,result))return false;
  snprintf(retirePath,sizeof retirePath,"%s",legacy.c_str());snprintf(retireRevision,sizeof retireRevision,"%s",revision);
  retireOperation=changeOperation();return true;
}
void serviceLegacyRetirement() {
  if(!retirePath[0] || changeOperation()!=retireOperation || changeState()!=ChangeState::Applied)return;
  CardCommitStorage storage;auto original=storage.read(retirePath);char actual[17];
  if(!original || !contentRevision(*original,actual) || strcmp(actual,retireRevision))return;
  char error[160];if(!verifyLegacyBackup(storage,*original,retireRevision,error,sizeof error))return;
  original->finishReading();original.reset();
  if(storage.remove(retirePath)) {retirePath[0]=0;retireRevision[0]=0;}
}
}
#endif
