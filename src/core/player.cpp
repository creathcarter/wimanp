#include "core/player.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/util.h"
#include "miniaudio.h"

namespace wimanp {

// miniaudio's WASAPI backend calls CoInitializeEx(MULTITHREADED) and, when opening a device,
// an unconditional CoUninitialize. On the UI thread (an OLE single-threaded apartment,
// which SDL needs for drag-and-drop) that unbalanced CoUninitialize tears OLE down and
// file drops stop working. All miniaudio control calls therefore run on a short-lived
// helper thread with its own COM state, never on the caller's thread.
template <class F>
static void onAudioControlThread(F&& f) {
  // Diagnostic switch to reproduce the old behaviour (calls on the caller's thread).
  static const bool inline_ = std::getenv("WIMANP_AUDIO_ON_UI_THREAD") != nullptr;
  if (inline_) {
    f();
    return;
  }
  std::thread t(std::forward<F>(f));
  t.join();
}

struct Player::Audio {
  ma_context context;
  bool contextOk = false;
  ma_device device;
  bool deviceInit = false;
  std::string deviceName;
};

Player::Player() : audio_(std::make_unique<Audio>()) {
  initDecoders();
  thread_ = std::thread([this] { threadMain(); });
}

Player::~Player() {
  {
    std::lock_guard<std::mutex> lk(cmdMtx_);
    quit_ = true;
    abort_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
  onAudioControlThread([this] {
    closeDevice();
    if (audio_->contextOk) ma_context_uninit(&audio_->context);
  });
}

// ------------------------------------------------------------------ output device

bool Player::init(const std::string& deviceName) {
  onAudioControlThread([&] {
    if (!audio_->contextOk) {
      if (ma_context_init(nullptr, 0, nullptr, &audio_->context) != MA_SUCCESS) {
        std::fprintf(stderr, "[audio] cannot initialise audio context\n");
        return;
      }
      audio_->contextOk = true;
    }
    deviceOk_ = openDevice(deviceName);
    if (!deviceOk_ && !deviceName.empty()) deviceOk_ = openDevice("");
  });
  return deviceOk_;
}

std::vector<OutputDevice> Player::devices() {
  std::vector<OutputDevice> out;
  if (!audio_->contextOk) return out;
  onAudioControlThread([&] {
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&audio_->context, &infos, &count, nullptr, nullptr) != MA_SUCCESS) return;
    for (ma_uint32 i = 0; i < count; ++i) out.push_back({infos[i].name, infos[i].isDefault != 0});
  });
  return out;
}

void Player::dataCallback(void* device, void* out, const void*, unsigned frames) {
  auto* dev = static_cast<ma_device*>(device);
  static_cast<Player*>(dev->pUserData)->render(static_cast<float*>(out), frames);
}

bool Player::openDevice(const std::string& name) {
  closeDevice();
  ma_device_id id;
  bool haveId = false;
  if (!name.empty()) {
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&audio_->context, &infos, &count, nullptr, nullptr) == MA_SUCCESS) {
      for (ma_uint32 i = 0; i < count; ++i)
        if (name == infos[i].name) {
          id = infos[i].id;
          haveId = true;
          break;
        }
    }
    if (!haveId) return false;
  }
  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.playback.pDeviceID = haveId ? &id : nullptr;
  cfg.sampleRate = 0;  // device native rate; decoders resample to it
  cfg.performanceProfile = ma_performance_profile_conservative;
  cfg.dataCallback = reinterpret_cast<ma_device_data_proc>(&Player::dataCallback);
  cfg.pUserData = this;
  if (ma_device_init(&audio_->context, &cfg, &audio_->device) != MA_SUCCESS) {
    std::fprintf(stderr, "[audio] cannot open output device '%s'\n", name.c_str());
    return false;
  }
  audio_->deviceInit = true;
  rate_ = (int)audio_->device.sampleRate;
  {
    std::lock_guard<std::mutex> lk(ringMtx_);
    ring_.assign((size_t)rate_ * 2, 0.0f);  // ~1 second of stereo audio
    ringRead_ = ringCount_ = 0;
  }
  if (ma_device_start(&audio_->device) != MA_SUCCESS) {
    std::fprintf(stderr, "[audio] cannot start output device\n");
    closeDevice();
    return false;
  }
  audio_->deviceName = name;
  std::fprintf(stderr, "[audio] output '%s' at %d Hz\n", audio_->device.playback.name, (int)rate_);
  return true;
}

void Player::closeDevice() {
  if (audio_->deviceInit) {
    ma_device_uninit(&audio_->device);
    audio_->deviceInit = false;
  }
}

bool Player::setDevice(const std::string& deviceName) {
  if (!audio_->contextOk) return false;
  if (deviceOk_ && deviceName == audio_->deviceName) return true;
  std::string loc;
  double pos = 0;
  bool wasActive = active();
  bool wasPaused = paused_;
  if (wasActive) {
    loc = location();
    pos = position();
    stop();
  }
  onAudioControlThread([&] {
    deviceOk_ = openDevice(deviceName);
    if (!deviceOk_) deviceOk_ = openDevice("");
  });
  if (wasActive && !loc.empty()) play(loc, isUrl(loc) ? 0 : pos, wasPaused);
  return deviceOk_;
}

// ------------------------------------------------------------------ audio callback

void Player::render(float* out, unsigned frames) {
  std::memset(out, 0, sizeof(float) * frames * 2);
  size_t n = 0;
  if (state_ == (int)PlayState::Playing && !paused_) {
    std::unique_lock<std::mutex> lk(ringMtx_, std::try_to_lock);
    if (lk.owns_lock() && !ring_.empty()) {
      size_t cap = ring_.size();
      n = std::min<size_t>(ringCount_ / 2, frames);
      size_t first = std::min(n * 2, cap - ringRead_);
      std::memcpy(out, ring_.data() + ringRead_, first * sizeof(float));
      if (first < n * 2) std::memcpy(out + first, ring_.data(), (n * 2 - first) * sizeof(float));
      ringRead_ = (ringRead_ + n * 2) % cap;
      ringCount_ -= n * 2;
      framesPlayed_ += (int64_t)n;
    }
  }
  // Spectrum tap (pre-volume, mono). Silence when nothing is playing so bars fall.
  uint32_t w = specWrite_.load(std::memory_order_relaxed);
  for (unsigned i = 0; i < frames; ++i) {
    spec_[w & (kSpecSize - 1)] = i < n ? 0.5f * (out[i * 2] + out[i * 2 + 1]) : 0.0f;
    ++w;
  }
  specWrite_.store(w, std::memory_order_release);

  if (n) {
    float v = volume_;
    float gain = v * v * rgLinear_;
    for (size_t i = 0; i < n * 2; ++i) {
      float s = out[i] * gain;
      out[i] = s > 1.f ? 1.f : s < -1.f ? -1.f : s;
    }
  }
}

void Player::spectrumSamples(float* out, int count) const {
  uint32_t w = specWrite_.load(std::memory_order_acquire);
  for (int i = 0; i < count; ++i) out[i] = spec_[(w - (uint32_t)count + (uint32_t)i) & (kSpecSize - 1)];
}

// ------------------------------------------------------------------ commands

void Player::pushCmd(Cmd c, bool abortCurrent) {
  {
    std::lock_guard<std::mutex> lk(cmdMtx_);
    if (abortCurrent) {
      // A new open/stop supersedes anything still queued.
      cmds_.clear();
      abort_ = true;
    }
    cmds_.push_back(std::move(c));
  }
  cv_.notify_all();
}

void Player::play(const std::string& location, double startSeconds, bool startPaused) {
  {
    std::lock_guard<std::mutex> lk(evMtx_);
    events_.clear();
  }
  state_ = (int)PlayState::Opening;
  paused_ = startPaused;
  {
    std::lock_guard<std::mutex> lk(infoMtx_);
    location_ = location;
  }
  pushCmd({Cmd::Open, location, startSeconds, startPaused}, true);
}

void Player::stop() {
  {
    std::lock_guard<std::mutex> lk(evMtx_);
    events_.clear();
  }
  state_ = (int)PlayState::Stopped;
  paused_ = false;
  pushCmd({Cmd::Stop, "", 0, false}, true);
}

void Player::seek(double seconds) {
  if (!seekable()) return;
  if (seconds < 0) seconds = 0;
  framesPlayed_ = (int64_t)(seconds * rate_);  // immediate UI feedback
  pushCmd({Cmd::Seek, "", seconds, false}, false);
}

double Player::position() const { return framesPlayed_.load() / (double)rate_.load(); }

double Player::duration() const {
  std::lock_guard<std::mutex> lk(infoMtx_);
  return isStream_ ? -1 : tags_.duration;
}
bool Player::isStream() const {
  std::lock_guard<std::mutex> lk(infoMtx_);
  return isStream_;
}
bool Player::seekable() const {
  std::lock_guard<std::mutex> lk(infoMtx_);
  return seekable_ && state_ != (int)PlayState::Stopped;
}
std::string Player::location() const {
  std::lock_guard<std::mutex> lk(infoMtx_);
  return location_;
}
TrackTags Player::tags() const {
  std::lock_guard<std::mutex> lk(infoMtx_);
  return tags_;
}
StreamMeta Player::streamMeta() const {
  std::lock_guard<std::mutex> lk(infoMtx_);
  return meta_;
}

void Player::setReplayGainMode(ReplayGainMode m) {
  rgMode_ = (int)m;
  updateReplayGain();
}

void Player::updateReplayGain() {
  TrackTags t = tags();
  float gain = NAN, peak = NAN;
  if (rgMode_ == (int)ReplayGainMode::Track) {
    gain = !std::isnan(t.rgTrackGain) ? t.rgTrackGain : t.rgAlbumGain;
    peak = !std::isnan(t.rgTrackGain) ? t.rgTrackPeak : t.rgAlbumPeak;
  } else if (rgMode_ == (int)ReplayGainMode::Album) {
    gain = !std::isnan(t.rgAlbumGain) ? t.rgAlbumGain : t.rgTrackGain;
    peak = !std::isnan(t.rgAlbumGain) ? t.rgAlbumPeak : t.rgTrackPeak;
  }
  float lin = 1.0f;
  if (!std::isnan(gain)) {
    lin = std::pow(10.0f, gain / 20.0f);
    if (!std::isnan(peak) && peak > 0 && lin * peak > 1.0f) lin = 1.0f / peak;  // prevent clipping
  }
  if (lin != rgLinear_.load()) std::fprintf(stderr, "[player] replaygain factor %.3f\n", lin);
  rgLinear_ = lin;
}

bool Player::pollEvent(PlayerEvent& ev) {
  std::lock_guard<std::mutex> lk(evMtx_);
  if (events_.empty()) return false;
  ev = events_.front();
  events_.pop_front();
  return true;
}

void Player::postEvent(PlayerEvent::Type t, const std::string& msg) {
  std::lock_guard<std::mutex> lk(evMtx_);
  events_.push_back({t, msg});
}

// ------------------------------------------------------------------ decode thread

void Player::clearRing(int64_t framesPlayed) {
  std::lock_guard<std::mutex> lk(ringMtx_);
  ringRead_ = ringCount_ = 0;
  framesPlayed_ = framesPlayed;
}

size_t Player::ringCount() {
  std::lock_guard<std::mutex> lk(ringMtx_);
  return ringCount_;
}

void Player::handleCmd(const Cmd& c) {
  switch (c.type) {
    case Cmd::Stop:
      dec_.reset();
      clearRing(0);
      state_ = (int)PlayState::Stopped;
      break;
    case Cmd::Seek:
      if (dec_ && dec_->seekable()) {
        clearRing((int64_t)(c.seconds * rate_));
        dec_->seek(c.seconds);
        decEof_ = false;
      }
      break;
    case Cmd::Open: {
      dec_.reset();
      clearRing(0);
      abort_ = false;
      {
        std::lock_guard<std::mutex> lk(infoMtx_);
        location_ = c.location;
        tags_ = TrackTags();
        meta_ = StreamMeta();
        isStream_ = isUrl(c.location);
        seekable_ = false;
      }
      ++infoVersion_;
      auto d = createDecoder(c.location, &abort_);
      std::string err;
      bool ok = d->open(c.location, rate_, err);
      bool superseded;
      {
        std::lock_guard<std::mutex> lk(cmdMtx_);
        superseded = !cmds_.empty() || quit_;
      }
      if (superseded) return;  // a newer command replaces this one
      if (!ok) {
        std::fprintf(stderr, "[player] failed to open %s: %s\n", c.location.c_str(), err.c_str());
        state_ = (int)PlayState::Stopped;
        postEvent(PlayerEvent::TrackFailed, err);
        return;
      }
      int64_t start = 0;
      if (c.seconds > 0 && d->seekable() && d->seek(c.seconds)) start = (int64_t)(c.seconds * rate_);
      {
        std::lock_guard<std::mutex> lk(infoMtx_);
        tags_ = d->tags();
        isStream_ = d->isStream();
        seekable_ = d->seekable();
        d->pollStreamMeta(meta_);
      }
      ++infoVersion_;
      updateReplayGain();
      clearRing(start);
      dec_ = std::move(d);
      decEof_ = decError_ = false;
      decodedFrames_ = 0;
      state_ = (int)PlayState::Playing;
      std::fprintf(stderr, "[player] playing %s (%s)\n", c.location.c_str(),
                   isUrl(c.location) ? "stream" : "file");
      break;
    }
  }
}

void Player::fillRing(std::vector<float>& tmp) {
  const size_t chunk = tmp.size() / 2;
  for (int iter = 0; iter < 16 && dec_ && !decEof_; ++iter) {
    size_t freeFrames;
    {
      std::lock_guard<std::mutex> lk(ringMtx_);
      freeFrames = (ring_.size() - ringCount_) / 2;
    }
    if (freeFrames < 512) return;
    long want = (long)std::min(freeFrames, chunk);
    long n = dec_->read(tmp.data(), want);
    if (n <= 0) {
      decEof_ = true;
      decError_ = n < 0;
      return;
    }
    decodedFrames_ += n;
    std::lock_guard<std::mutex> lk(ringMtx_);
    size_t cap = ring_.size();
    size_t samples = std::min((size_t)n * 2, cap - ringCount_);
    size_t writePos = (ringRead_ + ringCount_) % cap;
    size_t first = std::min(samples, cap - writePos);
    std::memcpy(ring_.data() + writePos, tmp.data(), first * sizeof(float));
    if (first < samples) std::memcpy(ring_.data(), tmp.data() + first, (samples - first) * sizeof(float));
    ringCount_ += samples;
  }
}

void Player::threadMain() {
  std::vector<float> tmp(4096 * 2);
  for (;;) {
    Cmd cmd;
    bool have = false;
    {
      std::unique_lock<std::mutex> lk(cmdMtx_);
      bool idle = !dec_ || decEof_;
      cv_.wait_for(lk, std::chrono::milliseconds(idle ? 20 : 5), [&] { return quit_ || !cmds_.empty(); });
      if (quit_) break;
      if (!cmds_.empty()) {
        cmd = std::move(cmds_.front());
        cmds_.pop_front();
        have = true;
      }
    }
    if (have) {
      handleCmd(cmd);
      continue;
    }
    if (!dec_) continue;
    if (!decEof_) fillRing(tmp);
    if (dec_ && dec_->isStream()) {
      StreamMeta m;
      if (dec_->pollStreamMeta(m)) {
        std::lock_guard<std::mutex> lk(infoMtx_);
        meta_ = m;
        ++infoVersion_;
      }
    }
    if (decEof_ && ringCount() == 0) {
      // Track finished (or the stream dropped / decoding failed).
      bool failed = decodedFrames_ == 0;  // nothing decoded at all: treat as a failure
      if (decError_) std::fprintf(stderr, "[player] decode/network error, ending track\n");
      dec_.reset();
      state_ = (int)PlayState::Stopped;
      postEvent(failed ? PlayerEvent::TrackFailed : PlayerEvent::TrackEnded, "");
    }
  }
  dec_.reset();
}

}  // namespace wimanp
