#pragma once

#include <cstdint>
#include <cstddef>

namespace ecg {

constexpr float kSampleRateHz = 250.0f;
constexpr float kSamplePeriodMs = 1000.0f / kSampleRateHz;

enum class FilterMode : uint8_t {
  Diagnostic = 0, // 0.5 Hz - 40 Hz (preserves ST/T morphology)
  Monitor    = 1  // 1.0 Hz - 30 Hz (stronger motion/EMG rejection)
};

enum class RhythmClass : uint8_t {
  Calibrating = 0,
  NormalSinus = 1,
  Bradycardia = 2,
  Tachycardia = 3,
  Irregular   = 4,
  Artifact    = 5,
  LeadOff     = 6
};

// Double-precision Direct Form II Transposed Biquad IIR filter.
// Using IEEE-754 double avoids quantization limit cycles for low-fc (0.5 Hz) poles.
class Biquad {
public:
  void reset();
  double process(double x);

  void configureHighPass(double fs, double fc, double q = 0.7071067811865476);
  void configureLowPass(double fs, double fc, double q = 0.7071067811865476);
  void configureNotch(double fs, double f0, double q = 30.0);

private:
  double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0;
  double a1_ = 0.0, a2_ = 0.0;
  double z1_ = 0.0, z2_ = 0.0;
};

struct SampleResult {
  float filteredMv = 0.0f;     // Clean ECG sample in mV (scaled for AD8232 gain ~1100 V/V)
  int16_t encodedUv10 = 0;     // Encoded as units of 10 uV (0.01 mV), range +/-327.67 mV
  bool rPeakDetected = false;  // True on the sample an R-peak is confirmed
  bool leadOff = false;
  bool motionArtifact = false;
};

struct Metrics {
  uint8_t bpm = 0;
  uint8_t sqi = 0;             // Signal Quality Index: 0 - 100%
  uint8_t pnn50 = 0;           // Percentage of successive |dRR| > 50 ms (0 - 100)
  RhythmClass rhythm = RhythmClass::Calibrating;
  uint16_t lastRrMs = 0;
  uint16_t sdnnX10 = 0;        // SDNN in 0.1 ms units
  uint16_t rmssdX10 = 0;       // RMSSD in 0.1 ms units
  uint32_t totalBeats = 0;
};

class EcgProcessor {
public:
  EcgProcessor();

  void configure(float notchFreqHz = 50.0f, FilterMode mode = FilterMode::Diagnostic);
  void reset();

  // Process one raw ADC reading in millivolts (0..3300 mV from AD8232 OUTPUT)
  // AD8232 total system gain is ~1100 V/V (100x INA + 11x op-amp).
  SampleResult processSample(float rawAdcMv, bool hardwareLeadOff);

  const Metrics& metrics() const { return metrics_; }
  float notchFreqHz() const { return notchFreqHz_; }
  FilterMode filterMode() const { return filterMode_; }

private:
  static constexpr int kMwiLen = 38;       // 152 ms @ 250 Hz
  static constexpr int kRrBufLen = 20;     // Last 20 valid NN intervals
  static constexpr int kSqiWindow = 250;   // 1.0 s window for SQI
  static constexpr float kAd8232Gain = 1100.0f; // Typical SparkFun AD8232 gain

  void updateSqi(float rawHpMv, float cleanMv, bool saturated);
  bool runPanTompkins(float cleanMv);
  void recordRrInterval(float rrMs);
  void computeHrvAndRhythm();

  float notchFreqHz_ = 50.0f;
  FilterMode filterMode_ = FilterMode::Diagnostic;

  // Display path filters
  Biquad hpDisplay_;
  Biquad notchFundamental_;
  Biquad notchHarmonic_;
  Biquad lpStage1_; // 4th-order Butterworth stage 1 (Q = 0.5412)
  Biquad lpStage2_; // 4th-order Butterworth stage 2 (Q = 1.3066)

  // Pan-Tompkins detection path (5-15 Hz bandpass)
  Biquad ptHp_;
  Biquad ptLp_;
  float diffBuf_[5] = {0};
  float mwiBuf_[kMwiLen] = {0};
  int mwiIdx_ = 0;
  float mwiSum_ = 0.0f;

  // Adaptive threshold state
  float spki_ = 0.15f;
  float npki_ = 0.01f;
  float thresholdI1_ = 0.045f;
  float prevPeakSlope_ = 0.0f;
  float currentMaxMwi_ = 0.0f;
  float currentMaxSlope_ = 0.0f;
  float prevMwi_ = 0.0f;
  float prevPrevMwi_ = 0.0f;
  uint32_t currentPeakSample_ = 0;
  bool inPeak_ = false;
  uint32_t sampleIndex_ = 0;
  double lastPeakExactSample_ = 0.0;
  uint32_t settleSamples_ = 0;

  // SQI accumulators
  int sqiCount_ = 0;
  int sqiSatCount_ = 0;
  double sqiCleanSqSum_ = 0.0;
  double sqiNoiseSqSum_ = 0.0;
  float sqiMaxAbs_ = 0.0f;
  bool motionArtifact_ = false;

  // HRV ring buffer
  float rrBuf_[kRrBufLen] = {0};
  int rrCount_ = 0;
  int rrWriteIdx_ = 0;

  Metrics metrics_{};
};

} // namespace ecg
