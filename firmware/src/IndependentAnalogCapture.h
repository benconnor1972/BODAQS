#pragma once
#include "AdcAcquisitionPlan.h"
#include "BdqV2Format.h"

// These outcomes separate a participant failure from shared recorder integrity.
enum class AnalogConversionState { Pending, Complete, SourceFailed, SharedFault };
class IndependentAnalogHardware {
public:
  virtual ~IndependentAnalogHardware() = default;
  virtual bool start(uint8_t adc, uint8_t channel) = 0;
  virtual AnalogConversionState poll(uint8_t adc, uint8_t channel, uint64_t startedUs,
      uint64_t nowUs, int32_t& counts, uint64_t& observedUs) = 0;
  virtual bool gpio(int16_t pin, int32_t& counts, uint64_t& observedUs) = 0;
};

// One hardware owner services this prepared immutable plan. No acquisition,
// allocation, waiting or publication occurs in begin(). Each ADC has only one
// conversion in flight; completed values are read and published once.
class IndependentAnalogCapture {
public:
  using Publisher = void (*)(void*, uint8_t sensorIndex, int32_t counts, uint64_t observedUs,
      uint16_t status, uint32_t sequence, uint64_t startedUs);
  bool begin(const LocalAnalogRecordingPlan& plan, uint64_t originUs, uint32_t timeoutUs, uint32_t minimumConversionUs = 500) {
    if (minimumConversionUs > timeoutUs || !timeoutUs || !cadence_.begin(plan, originUs)) return false;
    plan_ = &plan; timeoutUs_ = timeoutUs; minimumConversionUs_ = minimumConversionUs; failedAdcs_ = 0; fault_ = false;
    flight_[0] = {}; flight_[1] = {}; return true;
  }
  bool service(uint64_t nowUs, IndependentAnalogHardware& hardware, Publisher publish, void* context) {
    if (!plan_ || fault_ || !publish) return false;
    for (uint8_t adc = 0; adc < 2; ++adc) {
      auto& flight = flight_[adc];
      if (!flight.active) continue;
      const auto& column = plan_->column(flight.input);
      int32_t counts = 0; uint64_t observedUs = 0;
      const auto result = hardware.poll(adc, column.channel, flight.startedUs, nowUs, counts, observedUs);
      if (result == AnalogConversionState::SharedFault) { fault_ = true; return false; }
      if (result == AnalogConversionState::Pending) {
        if (nowUs - flight.startedUs < timeoutUs_) {
          if (nowUs >= flight.nextPollUs) flight.nextPollUs = flight.startedUs + timeoutUs_;
          continue;
        }
        flight.active = false; failedAdcs_ |= uint8_t(1u << adc); continue;
      }
      flight.active = false;
      if (result == AnalogConversionState::SourceFailed) { failedAdcs_ |= uint8_t(1u << adc); continue; }
      if (observedUs < flight.startedUs) { fault_ = true; return false; }
      publish(context, column.sensorIndex, counts, observedUs, flight.status | BdqV2Format::NativeTickEstimated,
          flight.sequence, flight.startedUs);
    }
    for (uint8_t adc = 0; adc < 2; ++adc) {
      if (flight_[adc].active || (failedAdcs_ & (1u << adc))) continue;
      const uint8_t input = cadence_.nextForAdc(adc);
      if (input == 255) continue;
      const auto due = cadence_.claim(input, nowUs);
      if (!due.ready) continue;
      const auto& column = plan_->column(input);
      if (!hardware.start(adc, column.channel)) { fault_ = true; return false; }
      flight_[adc] = {true, input, uint16_t(due.skipped ? BdqV2Format::DiscontinuityBefore | BdqV2Format::TimingDegraded : 0), due.sequence, nowUs, nowUs + minimumConversionUs_};
    }
    for (unsigned input = 0; input < plan_->inputs(); ++input) {
      const auto& column = plan_->column(input);
      if (column.external) continue;
      const auto due = cadence_.claim(input, nowUs);
      if (!due.ready) continue;
      int32_t counts = 0; uint64_t observedUs = 0;
      if (!hardware.gpio(column.pin, counts, observedUs) || observedUs < nowUs) { fault_ = true; return false; }
      publish(context, column.sensorIndex, counts, observedUs, uint16_t(due.skipped ? BdqV2Format::DiscontinuityBefore | BdqV2Format::TimingDegraded : 0), due.sequence, nowUs);
    }
    return true;
  }
  uint64_t nextDeadline() const {
    uint64_t next = UINT64_MAX;
    if (!plan_ || fault_) return next;
    for (uint8_t adc = 0; adc < 2; ++adc) {
      if (failedAdcs_ & (1u << adc)) continue;
      if (flight_[adc].active) {
        const uint64_t deadline = flight_[adc].nextPollUs;
        if (deadline < next) next = deadline;
      } else {
        const auto input = cadence_.nextForAdc(adc);
        if (cadence_.deadline(input) < next) next = cadence_.deadline(input);
      }
    }
    for (unsigned input = 0; input < plan_->inputs(); ++input)
      if (!plan_->column(input).external && cadence_.deadline(input) < next) next = cadence_.deadline(input);
    return next;
  }
  uint8_t failedAdcs() const { return failedAdcs_; }
  bool fault() const { return fault_; }
private:
  struct Flight { bool active = false; uint8_t input = 0; uint16_t status = 0; uint32_t sequence = 0; uint64_t startedUs = 0, nextPollUs = 0; };
  const LocalAnalogRecordingPlan* plan_ = nullptr;
  IndependentCaptureCadence cadence_;
  Flight flight_[2];
  uint32_t timeoutUs_ = 0, minimumConversionUs_ = 0;
  uint8_t failedAdcs_ = 0;
  bool fault_ = false;
};
