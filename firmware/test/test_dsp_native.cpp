#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../lib/ecg_dsp/ecg_dsp.h"

namespace {
constexpr double kPi = 3.14159265358979323846;

// Gaussian-sum synthetic P-QRS-T beat (input-referred mV)
double synthBeat(double phaseSec) {
  auto g = [&](double mu, double sigma, double amp) {
    double d = (phaseSec - mu) / sigma;
    return amp * std::exp(-0.5 * d * d);
  };
  return g(0.16, 0.022,  0.14)   // P wave
       + g(0.28, 0.009, -0.15)   // Q wave
       + g(0.30, 0.011,  1.35)   // R wave
       + g(0.32, 0.010, -0.25)   // S wave
       + g(0.50, 0.042,  0.32);  // T wave
}
} // namespace

int main() {
  std::printf("=== PulseFlow ECG DSP Verification Suite ===\n");

  // Test 1: 50 Hz + 100 Hz Notch Attenuation
  {
    ecg::EcgProcessor proc;
    proc.configure(50.0f, ecg::FilterMode::Diagnostic);
    double rms50 = 0.0;
    int count = 0;
    for (int i = 0; i < 1500; i++) {
      double t = i / 250.0;
      // 1.0 mVpp 50 Hz + 0.5 mVpp 100 Hz mains hum
      double humMv = 0.5 * std::sin(2.0 * kPi * 50.0 * t) + 0.25 * std::sin(2.0 * kPi * 100.0 * t);
      float adcMv = static_cast<float>(1650.0 + humMv * 1100.0);
      auto res = proc.processSample(adcMv, false);
      if (i >= 750) { // After settling
        rms50 += res.filteredMv * res.filteredMv;
        count++;
      }
    }
    rms50 = std::sqrt(rms50 / count);
    double inputRms = std::sqrt(0.5 * 0.5 / 2.0 + 0.25 * 0.25 / 2.0);
    double attenDb = 20.0 * std::log10(inputRms / (rms50 + 1e-12));
    std::printf("[TEST 1] Dual-harmonic 50+100 Hz notch attenuation: %.2f dB (RMS %.5f mV)\n", attenDb, rms50);
    assert(attenDb > 40.0);
  }

  // Test 2: Realistic Noisy ECG (72 BPM + 0.25 Hz respiratory drift + 50 Hz hum + 80 Hz EMG)
  {
    ecg::EcgProcessor proc;
    proc.configure(50.0f, ecg::FilterMode::Diagnostic);

    const double targetBpm = 72.0;
    const double rrSec = 60.0 / targetBpm; // 0.8333 s
    int detectedBeats = 0;
    const int totalSamples = 250 * 20; // 20 seconds (~24 beats)

    for (int i = 0; i < totalSamples; i++) {
      double t = i / 250.0;
      double phase = std::fmod(t, rrSec);
      double clean = synthBeat(phase);
      double baselineDrift = 0.45 * std::sin(2.0 * kPi * 0.22 * t);
      double mainsHum = 0.35 * std::sin(2.0 * kPi * 50.0 * t);
      double emgNoise = 0.08 * std::sin(2.0 * kPi * 83.0 * t);

      float adcMv = static_cast<float>(1650.0 + (clean + baselineDrift + mainsHum + emgNoise) * 1100.0);
      auto res = proc.processSample(adcMv, false);
      if (res.rPeakDetected) detectedBeats++;
    }

    auto m = proc.metrics();
    std::printf("[TEST 2] Noisy 72 BPM ECG -> Detected BPM=%u, RR=%u ms, SQI=%u%%, Beats=%d\n",
                m.bpm, m.lastRrMs, m.sqi, detectedBeats);
    assert(m.bpm >= 70 && m.bpm <= 74);
    assert(m.lastRrMs >= 815 && m.lastRrMs <= 850);
    assert(m.sqi >= 70);
    assert(detectedBeats >= 20 && detectedBeats <= 25);
  }

  // Test 3: Lead-Off Safety State
  {
    ecg::EcgProcessor proc;
    auto res = proc.processSample(3300.0f, true);
    assert(res.leadOff);
    assert(proc.metrics().rhythm == ecg::RhythmClass::LeadOff);
    assert(proc.metrics().sqi == 0);
    std::printf("[TEST 3] Lead-Off detection & state reset: PASS\n");
  }

  std::printf("ALL DSP TESTS PASSED!\n");
  return 0;
}
