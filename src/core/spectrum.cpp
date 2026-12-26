#include "core/spectrum.h"

#include <algorithm>
#include <cmath>

namespace wimanp {

static const float kPi = 3.14159265358979f;

static void fft(std::vector<std::complex<float>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    float ang = -2 * kPi / (float)len;
    std::complex<float> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<float> w(1);
      for (size_t k = 0; k < len / 2; ++k) {
        auto u = a[i + k], v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
}

void SpectrumAnalyzer::setBarCount(int n) {
  if (n < 0) n = 0;
  if ((int)bars_.size() != n) bars_.assign((size_t)n, 0.0f);
}

void SpectrumAnalyzer::update(const float* samples, int sampleRate, float dt) {
  const int N = kFftSize;
  if (window_.empty()) {
    window_.resize(N);
    for (int i = 0; i < N; ++i) window_[i] = 0.5f - 0.5f * std::cos(2 * kPi * i / (N - 1));
    buf_.resize(N);
    mags_.resize(N / 2);
  }
  for (int i = 0; i < N; ++i) buf_[i] = std::complex<float>(samples[i] * window_[i], 0);
  fft(buf_);
  const float norm = 4.0f / N;  // Hann window gain (0.5) and single-sided spectrum
  for (int k = 0; k < N / 2; ++k) mags_[k] = std::abs(buf_[k]) * norm;

  const int nb = (int)bars_.size();
  if (!nb) return;
  const float fmin = 30.f, fmax = std::min(16000.f, sampleRate * 0.5f);
  const float binHz = (float)sampleRate / N;
  const float fall = 1.6f * dt;  // full height falls in ~0.6 s
  for (int i = 0; i < nb; ++i) {
    float f0 = fmin * std::pow(fmax / fmin, (float)i / nb);
    float f1 = fmin * std::pow(fmax / fmin, (float)(i + 1) / nb);
    float k0 = f0 / binHz, k1 = f1 / binHz;
    float m = 0;
    if (k1 - k0 < 1.0f) {
      float kc = 0.5f * (k0 + k1);
      int ki = (int)kc;
      float t = kc - ki;
      if (ki + 1 < N / 2) m = mags_[ki] * (1 - t) + mags_[ki + 1] * t;
    } else {
      for (int k = (int)k0; k <= (int)k1 && k < N / 2; ++k) m = std::max(m, mags_[k]);
    }
    // Tilt so higher frequencies (which carry less energy) remain visible.
    m *= 1.0f + 0.6f * (float)i / nb;
    float db = 20.0f * std::log10(m + 1e-9f);
    float v = (db + 66.0f) / 66.0f;
    v = std::clamp(v, 0.0f, 1.0f);
    bars_[i] = v > bars_[i] ? v : std::max(v, bars_[i] - fall);
  }
}

}  // namespace wimanp
