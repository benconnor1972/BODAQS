#include <cassert>
#include <cstring>
#include <string>
#include <array>
#include "RecordingReadiness.h"
#include "ConfigManager.h"
#include "SensorCaptureChoice.h"
#include "SensorAssignment.h"
#include "BoardSelect.h"
// ACTUAL_CONFIG_ACCESS
namespace board {BoardProfile fixtureBoard{};const BoardProfile* gBoard=&fixtureBoard;}
enum class SensorIssueCode {DuplicateSensorName,DuplicateSensorIdentity,EndpointConflict,ReservedEndpoint,
  UnknownSensorType,InvalidEndpoint,CapabilityMismatch,RuntimeConfigurationDiffers,SensorAbsent};
struct SensorDiagnosticIssue {SensorIssueCode code=SensorIssueCode::SensorAbsent;uint8_t sensorIndex=255,relatedSensorIndex=255;};
struct DiagnosticList {
  bool block=false,overflow=false;uint32_t excluded=0;SensorDiagnosticIssue issue;bool issuePresent=false;
  bool excludesSensor(uint8_t i) const {return excluded&(1u<<i);}
  bool blocksSession() const {return block;}bool truncated() const {return overflow;}
  uint8_t count() const {return issuePresent?1:0;}const SensorDiagnosticIssue* at(uint8_t) const {return &issue;}
};
struct Sensor {bool ready=true;bool muted() const {return false;}
  bool observeLoggingReadiness(const LoggerConfig&,uint16_t,char*,size_t) const {return ready;}};
namespace SensorManager {
  static std::array<Sensor,4> sensors;static DiagnosticList diagnostics;
  static Sensor* s_list[4]={&sensors[0],&sensors[1],&sensors[2],&sensors[3]};
  static bool runtimeOverride=false;static uint32_t runtimeMuted=0;
  const DiagnosticList& configurationDiagnostics(const LoggerConfig&) {return diagnostics;}
  bool getMuted(uint8_t i,bool& muted) {if(!runtimeOverride)return false;muted=runtimeMuted&(1u<<i);return true;}
  // ACTUAL_CONFIGURED_ACCESS
}
namespace ConfigurationObservation {static bool migration=false,invalid=false;}
bool ConfigManager::migrationPending() {return ConfigurationObservation::migration;}
String ConfigManager::configurationBlocker() {return ConfigurationObservation::invalid?"unsupported source":"";}
namespace LoggingManager {static bool owned=false;bool configurationLocked(){return owned;}}
namespace CanMasterManager {static uint8_t ready=1;bool configurationReconciled(uint8_t n){return ready&(1u<<n);}
  bool acquisitionLinkCompatible(uint8_t){return true;}}
#include "Lsm6dso32xConfig.h"
// ACTUAL_READINESS
using namespace RecordingAdmission;
static Qualification fixtureCoverage(const LoggerConfig& config,uint32_t) {
  return config.sampleRateHz<=500?Qualification::Covered:Qualification::Rejected;
}
int main() {
  LoggerConfig config;config.sensorN=4;config.sampleRateHz=500;config.recordingBestEffort=false;
  board::fixtureBoard.name="fixture_board";
  ParamStore stores[4];
  for(uint8_t i=0;i<4;++i) {
    config.sensors[i].type=SensorType::AnalogPot;config.sensors[i].params.bind(&stores[i]);
    config.sensors[i].params.set("pin",i ? "2" : "1");
  }
  for(uint8_t i=2;i<4;++i) {config.sensors[i].type=SensorType::LSM6DSO32XImu;
    config.sensors[i].params.set("provider",i==2?"can:0":"can:1");
    config.sensors[i].params.set("endpoint","imu");
    config.sensors[i].params.set("profile",Lsm6dso32xConfig::profile);}
  RecordingReadiness::QualificationProfile profile{"host_fixture_only",1,"fixture_board",RecordingReadiness::kAcquisitionContract,fixtureCoverage};
  assert(RecordingReadiness::setQualificationProfile(&profile));
  auto result=RecordingReadiness::observe(config);
  assert(result.decision.blocker==Blocker::ParticipantUnavailable && result.unavailable==8);
  config.recordingBestEffort=true;result=RecordingReadiness::observe(config);
  assert(result.decision.selected==7 && result.decision.excluded==8 && result.decision.mayPrepare && !result.decision.mayRecord);
  assert(result.profileRevision==1 && !strcmp(result.profileId,"host_fixture_only"));
  assert(RecordingReadiness::beginPreparation(config));
  assert(RecordingReadiness::selected(2) && !RecordingReadiness::selected(3));
  assert(RecordingReadiness::freezeMembership(config,5));
  assert(RecordingReadiness::session().decision.selected==5);
  RecordingReadiness::setReservation(Reservation::Acquired);
  assert(RecordingReadiness::session().decision.mayRecord);
  RecordingReadiness::setReservation(Reservation::Failed);
  assert(!RecordingReadiness::session().decision.mayRecord);
  ConfigurationObservation::migration=true;assert(!RecordingReadiness::beginPreparation(config));
  assert(RecordingReadiness::session().decision.blocker==Blocker::MigrationRequired);ConfigurationObservation::migration=false;
  SensorManager::diagnostics.excluded=1;SensorManager::diagnostics.issuePresent=true;
  SensorManager::diagnostics.issue={SensorIssueCode::UnknownSensorType,0,255};
  assert(RecordingReadiness::observe(config).decision.blocker==Blocker::InvalidConfiguration);
  SensorManager::diagnostics={};config.sampleRateHz=1000;
  assert(RecordingReadiness::observe(config).decision.blocker==Blocker::QualificationRejected);
  config.sampleRateHz=500;LoggingManager::owned=true;
  assert(!RecordingReadiness::setQualificationProfile(nullptr));
  assert(RecordingReadiness::observe(config).decision.blocker==Blocker::OwnershipRetained);
  LoggingManager::owned=false;assert(RecordingReadiness::setQualificationProfile(nullptr));
  result=RecordingReadiness::observe(config);
#if BODAQS_UNQUALIFIED_INTEGRATION_CANDIDATE
  assert(result.decision.candidate && result.decision.mayPrepare && !result.decision.qualified);
#else
  assert(!result.decision.mayPrepare && result.decision.blocker==Blocker::Unqualified);
#endif
  assert(RecordingReadiness::setQualificationProfile(&profile));
  config.sensors[0].mutedDefault=true;
  assert(!(RecordingReadiness::observe(config).decision.requested&1));
  SensorManager::runtimeOverride=true;
  assert(RecordingReadiness::observe(config).decision.requested&1); // Explicit runtime unmute.
  SensorManager::runtimeOverride=false;config.sensors[0].mutedDefault=false;
  std::array<SensorSpec,4> previous;for(uint8_t i=0;i<4;++i)previous[i]=config.sensors[i];
  config.sensors[0]=previous[2];config.sensors[1]=previous[3];
  config.sensors[2]=previous[0];config.sensors[3]=previous[1];
  SensorManager::s_list[0]=SensorManager::s_list[1]=nullptr;
  assert(RecordingReadiness::observe(config).decision.selected==13); // CAN slots do not compress local indices.
  profile.boardProfile="wrong_board";assert(RecordingReadiness::setQualificationProfile(&profile));
  assert(!RecordingReadiness::observe(config).decision.mayPrepare);
  // Recording-profile policy treats board capacity qualification as evidence,
  // and incompatible/absent participants as exclusions under best effort.
  strcpy(config.recordingProfileId,"road"); config.recordingBestEffort=true;
  result=RecordingReadiness::observe(config);
  assert(result.decision.mayPrepare && !result.decision.qualified && result.decision.selected==13);
  config.sensors[2].params.set("capture_mode","unsupported_on_this_board");
  result=RecordingReadiness::observe(config);
  assert(result.decision.mayPrepare && result.decision.selected==9 && (result.invalid&4));
  assert(RecordingReadiness::beginPreparation(config));
  const auto frozen=RecordingReadiness::session().decision.selected;
  assert(!RecordingReadiness::noteRuntimeFailure(config,2,false)); // Excluded source cannot affect this recording.
  assert(RecordingReadiness::session().runtimeFailedMask==0);
  assert(!RecordingReadiness::noteRuntimeFailure(config,1,false)); // Best effort retains other sources.
  assert(RecordingReadiness::session().runtimeFailedMask==1 && RecordingReadiness::session().decision.selected==frozen);
  config.recordingBestEffort=false;
  assert(RecordingReadiness::noteRuntimeFailure(config,0,false)); // Failure history remains visible.
  config.recordingBestEffort=true;
  assert(RecordingReadiness::noteRuntimeFailure(config,0,true)); // Shared integrity is mandatory under both policies.
  config.sensors[2].mutedDefault=true;
  assert(!(RecordingReadiness::observe(config).decision.requested&4));
  for(uint8_t i=0;i<4;++i)config.sensors[i].mutedDefault=true;
  result=RecordingReadiness::observe(config);
  assert(result.decision.mayPrepare && result.decision.diagnosticOnly && result.decision.requested==0);
  config.recordingBestEffort=false;
  assert(RecordingReadiness::observe(config).decision.blocker==Blocker::NoParticipants);
  config.recordingBestEffort=true;ConfigurationObservation::invalid=true;
  assert(RecordingReadiness::observe(config).decision.blocker==Blocker::InvalidConfiguration);

}
