// FFT spectrum analyser: turns recent output samples into log-frequency bar heights (0..1).
#pragma once
#include <complex>
#include <vector>

namespace wimanp {

class SpectrumAnalyzer {
 public:
  static constexpr int kFftSize = 2048;

  void setBarCount(int n);
  int barCount() const { return (int)bars_.size(); }
  // `samples` must hold kFftSize mono samples (oldest first). dt = seconds since last update.
  void update(const float* samples, int sampleRate, float dt);
  const std::vector<float>& bars() const { return bars_; }

 private:
  std::vector<float> bars_;
  std::vector<std::complex<float>> buf_;
  std::vector<float> window_, mags_;
};

}  // namespace wimanp
