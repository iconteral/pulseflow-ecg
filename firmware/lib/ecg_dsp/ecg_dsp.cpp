#include "ecg_dsp.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ecg {

namespace {
constexpr double kPi = 3.14159265358979323846;
// Exact 4th-order Butterworth cascade Q factors: 1/(2*cos(pi/8)) and 1/(2*cos(3*pi/8))
constexpr double kButterworth4Q1 = 0.5411961001461970;
constexpr double kButterworth4Q2 = 1.3065629648763766;
} // namespace

void Biquad::reset() {
  z1_ = 0.0;
  z2_ = 0.0;
}

double Biquad::process(double x) {
  double y = b0_ * x + z1_;
  z1_ = b1_ * x - a1_ * y + z2_;
  z2_ = b2_ * x - a2_ * y;
  return y;
}

void Biquad::configureHighPass(double fs, double fc, double q) {
  double w0 = 2.0 * kPi * fc / fs;
  double cosw = std::cos(w0);
  double alpha = std::sin(w0) / (2.0 * q);
  double a0 = 1.0 + alpha;
  b0_ = ((1.0 + cosw) * 0.5) / a0;
  b1_ = -(1.0 + cosw) / a0;
  b2_ = ((1.0 + cosw) * 0.5) / a0;
  a1_ = (-2.0 * cosw) / a0;
  a2_ = (1.0 - alpha) / a0;
}

void Biquad::configureLowPass(double fs, double fc, double q) {
  double w0 = 2.0 * kPi * fc / fs;
  double cosw = std::cos(w0);
  double alpha = std::sin(w0) / (2.0 * q);
  double a0 = 1.0 + alpha;
  b0_ = ((1.0 - cosw) * 0.5) / a0;
  b1_ = (1.0 - cosw) / a0;
  b2_ = ((1.0 - cosw) * 0.5) / a0;
  a1_ = (-2.0 * cosw) / a0;
  a2_ = (1.0 - alpha) / a0;
}

void Biquad::configureNotch(double fs, double f0, double q) {
  double w0 = 2.0 * kPi * f0 / fs;
  double cosw = std::cos(w0);
  double alpha = std::sin(w0) / (2.0 * q);
  double a0 = 1.0 + alpha;
  b0_ = 1.0 / a0;
  b1_ = (-2.0 * cosw) / a0;
  b2_ = 1.0 / a0;
  a1_ = (-2.0 * cosw) / a0;
  a2_ = (1.0 - alpha) / a0;
}

EcgProcessor::EcgProcessor() {
  configure(50.0f, FilterMode::Diagnostic);
}

void EcgProcessor::configure(float notchFreqHz, FilterMode mode) {
  notchFreqHz_ = (notchFreqHz > 55.0f) ? 60.0f : 50.0f;
  filterMode_ = mode;

  double hpCut = (mode == FilterMode::Diagnostic) ? 0.5 : 1.0;
  double lpCut = (mode == FilterMode::Diagnostic) ? 40.0 : 30.0;

  hpDisplay_.configureHighPass(kSampleRateHz, hpCut);
  notchFundamental_.configureNotch(kSampleRateHz, notchFreqHz_, 30.0);
  notchHarmonic_.configureNotch(kSampleRateHz, notchFreqHz_ * 2.0, 30.0);
  lpStage1_.configureLowPass(kSampleRateHz, lpCut, kButterworth4Q1);
  lpStage2_.configureLowPass(kSampleRateHz, lpCut, kButterworth4Q2);

  // Pan-Tompkins 5-15 Hz bandpass
  ptHp_.configureHighPass(kSampleRateHz, 5.0);
  ptLp_.configureLowPass(kSampleRateHz, 15.0);

  reset();
}

void EcgProcessor::reset() {
  hpDisplay_.reset();
  notchFundamental_.reset();
  notchHarmonic_.reset();
  lpStage1_.reset();
  lpStage2_.reset();
  ptHp_.reset();
  ptLp_.reset();

  std::memset(diffBuf_, 0, sizeof(diffBuf_));
  std::memset(mwiBuf_, 0, sizeof(mwiBuf_));
  mwiIdx_ = 0;
  mwiSum_ = 0.0f;

  spki_ = 0.05f;
  npki_ = 0.005f;
  thresholdI1_ = 0.016f;
  prevPeakSlope_ = 0.0f;
  currentMaxMwi_ = 0.0f;
  currentMaxSlope_ = 0.0f;
  prevMwi_ = 0.0f;
  prevPrevMwi_ = 0.0f;
  currentPeakSample_ = 0;
  inPeak_ = false;
  lastPeakExactSample_ = static_cast<double>(sampleIndex_);
  settleSamples_ = 125; // 0.5 s filter settling blanking

  sqiCount_ = 0;
  sqiSatCount_ = 0;
  sqiCleanSqSum_ = 0.0;
  sqiNoiseSqSum_ = 0.0;
  sqiMaxAbs_ = 0.0f;
  motionArtifact_ = false;

  std::memset(rrBuf_, 0, sizeof(rrBuf_));
  rrCount_ = 0;
  rrWriteIdx_ = 0;

  metrics_ = Metrics{};
}

SampleResult EcgProcessor::processSample(float rawAdcMv, bool hardwareLeadOff) {
  sampleIndex_++;
  SampleResult res{};
  res.leadOff = hardwareLeadOff;

  if (hardwareLeadOff) {
    if (metrics_.rhythm != RhythmClass::LeadOff) {
      reset();
      metrics_.rhythm = RhythmClass::LeadOff;
      metrics_.sqi = 0;
    }
    return res;
  }

  if (metrics_.rhythm == RhythmClass::LeadOff) {
    reset();
  }

  // Convert ADC voltage (centered near 1650 mV) to input-referred ECG mV
  bool saturated = (rawAdcMv < 80.0f) || (rawAdcMv > 3220.0f);
  double inputReferredMv = static_cast<double>(rawAdcMv - 1650.0f) / kAd8232Gain;

  // Stage 1: Remove DC & respiratory baseline wander
  double hpOut = hpDisplay_.process(inputReferredMv);

  // Stage 2: Dual-harmonic powerline notch (50/100 Hz or 60/120 Hz)
  double y = notchFundamental_.process(hpOut);
  y = notchHarmonic_.process(y);

  // Stage 3: 4th-order Butterworth low-pass (40 Hz or 30 Hz)
  y = lpStage1_.process(y);
  y = lpStage2_.process(y);

  float cleanMv = static_cast<float>(y);
  updateSqi(static_cast<float>(hpOut), cleanMv, saturated);

  if (settleSamples_ > 0) {
    settleSamples_--;
  } else {
    res.rPeakDetected = runPanTompkins(cleanMv);
  }

  res.filteredMv = cleanMv;
  res.motionArtifact = motionArtifact_;

  // Encode in 10 uV units (1 mV = 100 units)
  float scaled = cleanMv * 100.0f;
  if (scaled > 32767.0f) scaled = 32767.0f;
  if (scaled < -32768.0f) scaled = -32768.0f;
  res.encodedUv10 = static_cast<int16_t>(std::lround(scaled));

  return res;
}

void EcgProcessor::updateSqi(float rawHpMv, float cleanMv, bool saturated) {
  if (saturated) sqiSatCount_++;
  float noise = rawHpMv - cleanMv;
  sqiCleanSqSum_ += static_cast<double>(cleanMv) * cleanMv;
  sqiNoiseSqSum_ += static_cast<double>(noise) * noise;
  float absVal = std::fabs(cleanMv);
  if (absVal > sqiMaxAbs_) sqiMaxAbs_ = absVal;

  sqiCount_++;
  if (sqiCount_ >= kSqiWindow) {
    double cleanRms = std::sqrt(sqiCleanSqSum_ / sqiCount_);
    double noiseRms = std::sqrt(sqiNoiseSqSum_ / sqiCount_);

    float score = 100.0f;
    // Penalize ADC saturation
    if (sqiSatCount_ > 0) {
      score -= static_cast<float>(sqiSatCount_) * 4.0f;
    }
    // Flatline check (disconnected or dead battery)
    if (sqiMaxAbs_ < 0.08f) {
      score = 10.0f;
    }
    // Extreme motion spike check (> 4.5 mV input-referred is typically motion artifact)
    if (sqiMaxAbs_ > 4.5f) {
      score -= 45.0f;
    }
    // Out-of-band noise ratio penalty
    if (cleanRms > 1e-4) {
      double ratio = noiseRms / cleanRms;
      if (ratio > 1.5) {
        score -= static_cast<float>((ratio - 1.5) * 18.0);
      }
    }

    score = std::max(0.0f, std::min(100.0f, score));
    metrics_.sqi = static_cast<uint8_t>(std::lround(score));
    motionArtifact_ = (metrics_.sqi < 35);
    if (motionArtifact_) {
      metrics_.rhythm = RhythmClass::Artifact;
    }

    sqiCount_ = 0;
    sqiSatCount_ = 0;
    sqiCleanSqSum_ = 0.0;
    sqiNoiseSqSum_ = 0.0;
    sqiMaxAbs_ = 0.0f;
  }
}

bool EcgProcessor::runPanTompkins(float cleanMv) {
  // 1. 5-15 Hz bandpass isolated for QRS detection
  double bp = ptHp_.process(cleanMv);
  bp = ptLp_.process(bp);

  // 2. 5-point derivative
  for (int i = 4; i > 0; i--) diffBuf_[i] = diffBuf_[i - 1];
  diffBuf_[0] = static_cast<float>(bp);
  float deriv = (2.0f * diffBuf_[0] + diffBuf_[1] - diffBuf_[3] - 2.0f * diffBuf_[4]) * 0.125f;

  // 3. Squaring
  float sq = deriv * deriv;

  // 4. 150 ms moving window integration
  mwiSum_ -= mwiBuf_[mwiIdx_];
  mwiBuf_[mwiIdx_] = sq;
  mwiSum_ += sq;
  mwiIdx_ = (mwiIdx_ + 1) % kMwiLen;
  float mwi = mwiSum_ / static_cast<float>(kMwiLen);

  // 5. Adaptive dual-threshold peak detection with refractory period (200 ms = 50 samples)
  bool rDetected = false;
  double sinceLast = static_cast<double>(sampleIndex_) - lastPeakExactSample_;

  if (!motionArtifact_ && mwi > thresholdI1_ && sinceLast > 50.0) {
    inPeak_ = true;
    if (mwi > currentMaxMwi_) {
      currentMaxMwi_ = mwi;
      currentPeakSample_ = sampleIndex_;
    }
    float absDeriv = std::fabs(deriv);
    if (absDeriv > currentMaxSlope_) {
      currentMaxSlope_ = absDeriv;
    }
  } else if (inPeak_ && mwi < thresholdI1_ * 0.55f) {
    inPeak_ = false;

    // Parabolic sub-sample peak refinement
    double fracOffset = 0.0;
    double denom = (prevPrevMwi_ - 2.0 * prevMwi_ + mwi);
    if (std::fabs(denom) > 1e-9) {
      fracOffset = 0.5 * (prevPrevMwi_ - mwi) / denom;
      fracOffset = std::max(-0.5, std::min(0.5, fracOffset));
    }
    double exactPeak = static_cast<double>(currentPeakSample_) + fracOffset;
    double rrSamples = exactPeak - lastPeakExactSample_;
    float rrMs = static_cast<float>(rrSamples * kSamplePeriodMs);

    // T-wave discrimination: if RR < 360 ms and slope < 50% of previous QRS slope, reject as T-wave
    bool isTWave = (rrMs < 360.0f && prevPeakSlope_ > 0.0f && currentMaxSlope_ < 0.5f * prevPeakSlope_);

    if (!isTWave) {
      spki_ = 0.125f * currentMaxMwi_ + 0.875f * spki_;
      prevPeakSlope_ = 0.25f * currentMaxSlope_ + 0.75f * prevPeakSlope_;
      lastPeakExactSample_ = exactPeak;

      if (rrMs >= 280.0f && rrMs <= 2000.0f) {
        recordRrInterval(rrMs);
        rDetected = true;
      }
    } else {
      npki_ = 0.125f * currentMaxMwi_ + 0.875f * npki_;
    }

    currentMaxMwi_ = 0.0f;
    currentMaxSlope_ = 0.0f;
  } else if (!inPeak_) {
    npki_ = 0.05f * mwi + 0.95f * npki_;
  }

  // Decay SPKI gently if no beat seen for > 1.8 s (prevents stuck threshold after artifact)
  if (sinceLast > 450.0) {
    spki_ *= 0.996f;
  }

  thresholdI1_ = npki_ + 0.25f * (spki_ - npki_);
  if (thresholdI1_ < 1e-4f) thresholdI1_ = 1e-4f;

  prevPrevMwi_ = prevMwi_;
  prevMwi_ = mwi;
  return rDetected;
}

void EcgProcessor::recordRrInterval(float rrMs) {
  metrics_.totalBeats++;
  metrics_.lastRrMs = static_cast<uint16_t>(std::lround(rrMs));

  rrBuf_[rrWriteIdx_] = rrMs;
  rrWriteIdx_ = (rrWriteIdx_ + 1) % kRrBufLen;
  if (rrCount_ < kRrBufLen) rrCount_++;

  computeHrvAndRhythm();
}

void EcgProcessor::computeHrvAndRhythm() {
  if (rrCount_ < 3) {
    metrics_.rhythm = RhythmClass::Calibrating;
    return;
  }

  // Collect chronological RR intervals
  float ordered[kRrBufLen];
  int start = (rrCount_ == kRrBufLen) ? rrWriteIdx_ : 0;
  for (int i = 0; i < rrCount_; i++) {
    ordered[i] = rrBuf_[(start + i) % kRrBufLen];
  }

  // Median RR for ectopic/artifact outlier rejection (+/- 25%)
  float sorted[kRrBufLen];
  std::memcpy(sorted, ordered, rrCount_ * sizeof(float));
  std::sort(sorted, sorted + rrCount_);
  float medianRr = sorted[rrCount_ / 2];

  float valid[kRrBufLen];
  int validCount = 0;
  float sum = 0.0f;
  for (int i = 0; i < rrCount_; i++) {
    if (std::fabs(ordered[i] - medianRr) <= 0.25f * medianRr) {
      valid[validCount++] = ordered[i];
      sum += ordered[i];
    }
  }
  if (validCount < 2) {
    metrics_.bpm = static_cast<uint8_t>(std::max(30.0f, std::min(220.0f, std::round(60000.0f / medianRr))));
    return;
  }

  float mean = sum / static_cast<float>(validCount);
  metrics_.bpm = static_cast<uint8_t>(std::max(30.0f, std::min(220.0f, std::round(60000.0f / mean))));

  // SDNN
  float varSum = 0.0f;
  for (int i = 0; i < validCount; i++) {
    float d = valid[i] - mean;
    varSum += d * d;
  }
  float sdnn = std::sqrt(varSum / static_cast<float>(validCount));

  // RMSSD & pNN50 on consecutive valid intervals
  float diffSqSum = 0.0f;
  int nn50Count = 0;
  for (int i = 1; i < validCount; i++) {
    float diff = valid[i] - valid[i - 1];
    diffSqSum += diff * diff;
    if (std::fabs(diff) > 50.0f) nn50Count++;
  }
  float rmssd = std::sqrt(diffSqSum / static_cast<float>(validCount - 1));
  float pnn50 = 100.0f * static_cast<float>(nn50Count) / static_cast<float>(validCount - 1);

  metrics_.sdnnX10 = static_cast<uint16_t>(std::min(65535.0f, std::round(sdnn * 10.0f)));
  metrics_.rmssdX10 = static_cast<uint16_t>(std::min(65535.0f, std::round(rmssd * 10.0f)));
  metrics_.pnn50 = static_cast<uint8_t>(std::min(100.0f, std::round(pnn50)));

  // Rhythm classification
  float cv = sdnn / mean;
  if (motionArtifact_) {
    metrics_.rhythm = RhythmClass::Artifact;
  } else if (cv > 0.16f && validCount >= 6) {
    metrics_.rhythm = RhythmClass::Irregular;
  } else if (metrics_.bpm < 60) {
    metrics_.rhythm = RhythmClass::Bradycardia;
  } else if (metrics_.bpm > 100) {
    metrics_.rhythm = RhythmClass::Tachycardia;
  } else {
    metrics_.rhythm = RhythmClass::NormalSinus;
  }
}

} // namespace ecg
