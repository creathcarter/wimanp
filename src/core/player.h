// Playback engine: a decode thread fills a ring buffer that the miniaudio output callback drains.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/decoder.h"
#include "core/settings.h"

namespace wimanp {

enum class PlayState { Stopped, Opening, Playing };

struct PlayerEvent {
  enum Type { TrackEnded, TrackFailed } type;
  std::string message;
};

struct OutputDevice {
  std::string name;
  bool isDefault = false;
};

class Player {
 public:
  Player();
  ~Player();
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;

  // Opens the output device (empty name = system default). Returns false if no output.
  bool init(const std::string& deviceName);
  std::vector<OutputDevice> devices();
  bool setDevice(const std::string& deviceName);
  bool outputOk() const { return deviceOk_; }
  int sampleRate() const { return rate_; }

  // Starts playing a location asynchronously (opening a stream may take a while).
  void play(const std::string& location, double startSeconds = 0, bool startPaused = false);
  void stop();
  void setPaused(bool paused) { paused_ = paused; }
  bool paused() const { return paused_; }
  void seek(double seconds);

  PlayState state() const { return (PlayState)state_.load(); }
  bool active() const { return state() != PlayState::Stopped; }
  double position() const;
  double duration() const;
  bool isStream() const;
  bool seekable() const;
  std::string location() const;
  TrackTags tags() const;
  StreamMeta streamMeta() const;
  uint64_t infoVersion() const { return infoVersion_; }  // bumps when tags/meta change

  void setVolume(float v) { volume_ = v < 0 ? 0 : v > 1 ? 1 : v; }
  float volume() const { return volume_; }
  void setReplayGainMode(ReplayGainMode m);

  bool pollEvent(PlayerEvent& ev);

  // Copies the newest `count` mono samples sent to the output (pre-volume).
  void spectrumSamples(float* out, int count) const;

 private:
  struct Cmd {
    enum Type { Open, Stop, Seek } type;
    std::string location;
    double seconds = 0;
    bool paused = false;
  };

  static void dataCallback(void* device, void* out, const void* in, unsigned frames);
  void render(float* out, unsigned frames);
  void pushCmd(Cmd c, bool abortCurrent);
  void threadMain();
  void handleCmd(const Cmd& c);
  void fillRing(std::vector<float>& tmp);
  void clearRing(int64_t framesPlayed);
  size_t ringCount();
  void postEvent(PlayerEvent::Type t, const std::string& msg);
  void updateReplayGain();
  bool openDevice(const std::string& name);
  void closeDevice();

  // miniaudio objects (opaque here to keep the header light)
  struct Audio;
  std::unique_ptr<Audio> audio_;
  bool deviceOk_ = false;
  std::atomic<int> rate_{48000};

  // ring buffer, interleaved stereo
  std::mutex ringMtx_;
  std::vector<float> ring_;
  size_t ringRead_ = 0, ringCount_ = 0;
  std::atomic<int64_t> framesPlayed_{0};

  // spectrum tap
  static constexpr int kSpecSize = 8192;
  float spec_[kSpecSize] = {};
  std::atomic<uint32_t> specWrite_{0};

  std::atomic<int> state_{(int)PlayState::Stopped};
  std::atomic<bool> paused_{false};
  std::atomic<float> volume_{0.8f};
  std::atomic<float> rgLinear_{1.0f};
  std::atomic<int> rgMode_{0};

  // decode thread
  std::thread thread_;
  std::mutex cmdMtx_;
  std::condition_variable cv_;
  std::deque<Cmd> cmds_;
  bool quit_ = false;
  std::atomic<bool> abort_{false};
  std::unique_ptr<Decoder> dec_;  // decode thread only
  bool decEof_ = false;
  bool decError_ = false;
  int64_t decodedFrames_ = 0;

  // track info shared with the UI
  mutable std::mutex infoMtx_;
  std::string location_;
  TrackTags tags_;
  StreamMeta meta_;
  bool isStream_ = false, seekable_ = false;
  std::atomic<uint64_t> infoVersion_{0};

  std::mutex evMtx_;
  std::deque<PlayerEvent> events_;
};

}  // namespace wimanp
