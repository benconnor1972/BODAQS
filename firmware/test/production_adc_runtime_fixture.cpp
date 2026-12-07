// BASE_ADC_MODEL

std::vector<RawAdcRecord> captured;
unsigned targetRows = 16;
LocalAnalogRecordingPlan expectedPlan;
int timeoutAdc = -1;
struct Publication {uint8_t sensor;int32_t count;uint64_t tick;uint16_t status;};
std::vector<Publication> publications;
void publishCount(uint8_t sensor,int32_t count,uint64_t tick,uint16_t status,uint32_t,uint64_t) {
  publications.push_back({sensor,count,tick,status});
}
bool captureProductionRow() {
  RawAdcRecord record;
  uint32_t missed = 0;
  uint64_t deadline = 0, observed = 0;
  assert(AnalogInputManager::recordingRowTiming(record.sequence, missed, deadline));
  assert(uint64_t(nowUs) >= deadline);
  publications.clear();
  assert(AnalogInputManager::captureRawPair(record, observed));
  assert(publications.size()==expectedPlan.inputs());
  assert(observed >= deadline);
  unsigned primaryField=0;
  for (unsigned field = 0; field < expectedPlan.inputs(); ++field) {
    const auto& input = expectedPlan.column(field);
    const auto conversion = input.external ? delivered[input.adc][input.channel] : 0;
    if (input.external && input.adc == timeoutAdc && (record.status & (0x1000 << timeoutAdc))) {
      if(input.primary) assert(record.counts[primaryField++] == 65535);
      assert(publications[field].count == 65535);
      assert(publications[field].status & 0x20);
      continue;
    }
    const uint16_t expected = input.external
        ? (conversion < 0 ? 0 : uint16_t(double(conversion) * 4095.0 / 8388607.0 + 0.5)) : 123;
    if(input.primary) assert(record.counts[primaryField++] == expected);
    assert(publications[field].sensor==input.sensorIndex && publications[field].count==expected);
    assert(publications[field].tick==record.tick);
  }
  uint8_t encoded[sizeof(RawAdcRecord)] = {};
  assert(RawAdcRecording::encode(record, encoded, sizeof(encoded), expectedPlan.columns()));
  assert(!memcmp(encoded, &record, RawAdcRecording::recordBytes(expectedPlan.columns())));
  captured.push_back(record);
  if (timeoutAdc >= 0 && captured.size() == 2) chips[timeoutAdc].timeout = true;
  if (captured.size() == targetRows) s_scanRun.store(false);
  return true;
}

void run(const LocalAnalogRecordingPlan& plan, bool delayed = false, bool badReadback = false) {
  auto board = profile();
  AnalogInputManager::begin(board);
  assert(resolution == 12);
  LoggerConfig config;
  config.sampleRateHz = plan.rateHz();
  assert(AnalogInputManager::configureFromConfig(config, plan.rateHz()) == plan.rateHz());
  assert(AnalogInputManager::reserveScanTask());
  assert(AnalogInputManager::setRecordingPlan(plan,publishCount));
  expectedPlan = plan;
  assert(AnalogInputManager::setScanRowCapture(captureProductionRow));
  captured.clear(); notifications = 0;
  AnalogInputManager::onLoggingStart();
  assert(AnalogInputManager::continuousHealthy());
  assert(!s_scanRun.load() && !s_timingWorkers.load()); // preparation cannot publish rows
  assert(AnalogInputManager::activateRecordingPlan());
  wire.clear();
  lateWake = delayed ? 7000 : 0;
  corruptReadback = badReadback;
  earlyHints = true;
  try { concentratedTask_(nullptr); } catch (const Parked&) {}
  assert(!s_timingWorkers.load() && !timer.armed);
  if (badReadback) {
    assert(s_scanFault.load() && captured.empty());
  } else {
    assert(captured.size() == targetRows);
    bool gap = false;
    for (unsigned i = 1; i < captured.size(); ++i) {
      assert(captured[i].sequence > captured[i-1].sequence);
      gap |= captured[i].sequence != captured[i-1].sequence + 1;
    }
    assert(!delayed || gap || captured.front().sequence > 0);
  }
  for (const auto& transaction : wire)
    assert(plan.mask(unsigned(transaction.cs - 10))); // no conversion on idle ADC
  if (timeoutAdc >= 0) {
    assert(AnalogInputManager::continuousHealthy());
    assert(captured.back().status & (0x1000 << timeoutAdc));
    assert(chips[1-timeoutAdc].reads > targetRows/2);
    assert(captured.back().sequence > targetRows-1); // Timeout delay is an explicit gap, not catch-up rows.
    chips[timeoutAdc].timeout = false;
  }
  assert(AnalogInputManager::retireScanRowCapture());
  AnalogInputManager::onLoggingStop();
  const auto* stats=AnalogInputManager::stoppedTimingStats();assert(stats);
  if(timeoutAdc >= 0) {
    assert(stats->adc[timeoutAdc].sourceTimedOut && stats->adc[timeoutAdc].firstTimeoutTickUs);
    assert(stats->adc[timeoutAdc].failedChannelMask==plan.mask(timeoutAdc));
    assert(!stats->adc[1-timeoutAdc].sourceTimedOut);
  }
}

struct IndependentPublication {uint8_t sensor;int32_t count;uint64_t observed,started;uint32_t sequence;};
std::vector<IndependentPublication> independentPublications;
unsigned independentTarget=60;
void publishIndependent(uint8_t sensor,int32_t count,uint64_t observed,uint16_t,uint32_t sequence,uint64_t started) {
  assert(observed>=started && count>=0 && count<=4095);
  independentPublications.push_back({sensor,count,observed,started,sequence});
  if(independentPublications.size()>=independentTarget)s_scanRun.store(false);
}
void runIndependent(bool deviceTimeout=false,bool badImage=false) {
  auto board=profile();AnalogInputManager::begin(board);
  LoggerConfig config;config.sampleRateHz=100;
  assert(AnalogInputManager::configureFromConfig(config,100)==100);
  assert(AnalogInputManager::reserveScanTask());
  LocalAnalogRecordingPlan plan;assert(plan.configureIndependent());
  assert(plan.addExternal(0,0,0,false,100));assert(plan.addExternal(1,1,1,false,200));
  assert(AnalogInputManager::setRecordingPlan(plan,publishIndependent));
  independentPublications.clear();captured.clear();notifications=0;
  AnalogInputManager::onLoggingStart();
  assert(independentPublications.empty() && !s_scanRun.load());
  assert(AnalogInputManager::activateRecordingPlan());wire.clear();
  if(deviceTimeout)chips[0].timeout=true;
  corruptReadback=badImage;earlyHints=false; // Early DRDY/model hints are not required to recheck the conversion guard.
  try {concentratedTask_(nullptr);} catch(const Parked&) {}
  assert(captured.empty()); // Profile acquisition never creates a fake global row.
  assert(!s_timingWorkers.load() && !timer.armed);
  if(badImage)assert(s_scanFault.load() && independentPublications.empty());
  else {
    assert(independentPublications.size()==independentTarget);
    uint32_t seen[2]{};
    for(const auto& sample:independentPublications) {
      assert(sample.sensor<2 && sample.sequence==seen[sample.sensor]++);
      assert(sample.observed-sample.started>=500); // Hardware conversion guard.
    }
    if(deviceTimeout) {assert(seen[0]==0 && s_recordingScan->failedAdcs==1);chips[0].timeout=false;}
    else assert(seen[1]>=2*seen[0]-1 && seen[1]<=2*seen[0]+1);
    for(const auto& transaction:wire)if(transaction.bytes[0]==0x23)assert(transaction.bytes.size()==9); // No automatic next START.
  }
  assert(AnalogInputManager::retireScanRowCapture());AnalogInputManager::onLoggingStop();
}

int main() {
  LocalAnalogRecordingPlan plan;
  assert(plan.configure(500));
  assert(plan.addExternal(0, 0, 0) && plan.addExternal(1, 1, 0));
  run(plan);
  timeoutAdc = 0;
  run(plan); // One device stops responding; healthy rows continue at the admitted rate.
  timeoutAdc = 1;
  run(plan);
  timeoutAdc = -1;
  run(plan); // The next explicit session has no retained device failure.
  assert(!(captured.front().status & 0x3000));
  negativeConversions = true;
  run(plan);
  for (const auto& row : captured) assert(row.counts[0] == 0 && row.counts[1] == 0);
  negativeConversions = false;
  assert(earlyWakeCount > 0); // exercised stale wake hints, not just exact deadlines
  // Deliberately non-diagnostic column order and unequal sparse physical masks.
  assert(plan.configure(650));
  assert(plan.addExternal(7, 0, 3) && plan.addExternal(2, 1, 2) && plan.addExternal(3, 0, 1));
  run(plan);
  run(plan, true);
  assert(plan.configure(1200) && plan.addExternal(0, 1, 3));
  run(plan); // ADC0 idle, fractional row period
  assert(plan.configure(700) && plan.addGpio(0, 12));
  run(plan); // both external ADCs idle
  assert(plan.configure(1000) && plan.addExternal(0, 0, 2));
  run(plan, false, true); // full register proof rejects a wrong channel image
  run(plan); // retired failure must not poison the next explicit session
  assert(plan.configure(500) && plan.addExternal(7,0,3,false) && plan.addGpio(2,12));
  assert(plan.inputs()==2 && plan.columns()==1);
  run(plan); // Native string-pot input publishes without a duplicate primary field.
  assert(plan.configure(500) && plan.addExternal(7,0,3,false) && plan.addExternal(2,1,2));
  timeoutAdc=0;
  run(plan); // Failed native string-pot receives invalid input, not a repeated count.
  timeoutAdc=-1;
  assert(plan.configure(500) && plan.addExternal(7,0,3,false));
  assert(plan.inputs()==1 && plan.columns()==0);
  run(plan); // Native-only analog input still gets real conversion appointments.
  auto board = profile();
  AnalogInputManager::begin(board);
  assert(AnalogInputManager::setRecordingPlan(plan));
  assert(AnalogInputManager::setScanRowCapture(captureProductionRow));
  captured.clear(); notifications = 0;
  AnalogInputManager::onLoggingStart();
  assert(AnalogInputManager::activateRecordingPlan());
  failArm = true;
  try { concentratedTask_(nullptr); } catch (const Parked&) {}
  assert(s_scanFault.load() && !s_timingWorkers.load() && captured.empty());
  failArm = false;
  AnalogInputManager::onLoggingStop();
  runIndependent();runIndependent(true);runIndependent(false,true);
  // A best-effort diagnostic session owns its lifecycle without conversions,
  // including a board on which both optional ADC devices are absent.
  {
    auto emptyBoard=profile();AnalogInputManager::begin(emptyBoard);
    LoggerConfig config;assert(AnalogInputManager::configureFromConfig(config,100)==100);
    LocalAnalogRecordingPlan diagnostic;assert(diagnostic.configureIndependent());
    s_ads[0].present=false;s_ads[1].present=false;
    assert(AnalogInputManager::reserveScanTask());
    assert(AnalogInputManager::setRecordingPlan(diagnostic,publishIndependent));
    independentPublications.clear();captured.clear();notifications=0;
    AnalogInputManager::onLoggingStart();assert(AnalogInputManager::activateRecordingPlan());
    try {concentratedTask_(nullptr);}catch(const Parked&){}
    assert(!s_scanFault.load() && captured.empty() && independentPublications.empty());
    s_scanRun.store(false);xTaskNotifyGive(s_scanTask);
    try {concentratedTask_(nullptr);}catch(const Parked&){}
    assert(!s_timingWorkers.load() && AnalogInputManager::retireScanRowCapture());
    AnalogInputManager::onLoggingStop();
  }
  puts("Production ADC owner: sparse/unequal/idle/direct, device timeout containment, invalid counts/native publication, fractional timer, late/stale wakes, register proof, timer failure and restart passed");
}
