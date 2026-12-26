// Decoder interface: produces interleaved stereo float frames at a requested sample rate.
#pragma once
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace wimanp {

struct TrackTags {
  std::string title, artist, album, trackNumber;
  double duration = -1;  // seconds, < 0 unknown
  // ReplayGain in dB / linear peak; NAN when absent.
  float rgTrackGain = NAN, rgTrackPeak = NAN, rgAlbumGain = NAN, rgAlbumPeak = NAN;
};

struct StreamMeta {
  std::string station;  // icy-name
  std::string title;    // StreamTitle (often "Artist - Title")
  std::string url;      // icy-url (station website)
};

class Decoder {
 public:
  virtual ~Decoder() = default;
  virtual bool open(const std::string& location, int outRate, std::string& error) = 0;
  // Reads up to `frames` stereo frames into out. >0 frames read, 0 = end, <0 = error.
  virtual long read(float* out, long frames) = 0;
  virtual bool seek(double seconds) = 0;
  virtual bool seekable() const = 0;
  virtual const TrackTags& tags() const = 0;
  virtual bool isStream() const { return false; }
  // Copies current stream metadata; returns true if it changed since the last call.
  virtual bool pollStreamMeta(StreamMeta& out) { return false; }
};

// Global one-time init (network, logging).
void initDecoders();

// Creates the right decoder for a location (libopenmpt for modules, FFmpeg otherwise).
// `abortFlag` (may be null) interrupts blocking network I/O when set.
std::unique_ptr<Decoder> createDecoder(const std::string& location, std::atomic<bool>* abortFlag);

// Reads tags and duration without decoding audio. Local files only.
bool probeTags(const std::string& location, TrackTags& out);

// Implementation factories (decoder_ffmpeg.cpp / decoder_openmpt.cpp).
std::unique_ptr<Decoder> makeFFmpegDecoder(std::atomic<bool>* abortFlag);
std::unique_ptr<Decoder> makeOpenMptDecoder();
bool probeTagsFFmpeg(const std::string& location, TrackTags& out);
bool probeTagsOpenMpt(const std::string& location, TrackTags& out);

// Detailed metadata for the Track Info panel as (label, value) pairs: common tags first,
// then technical details, ReplayGain, any other tags. Local files only.
using InfoFields = std::vector<std::pair<std::string, std::string>>;
bool probeDetails(const std::string& location, InfoFields& out);
bool probeDetailsFFmpeg(const std::string& location, InfoFields& out);
bool probeDetailsOpenMpt(const std::string& location, InfoFields& out);

// Parses "Artist - Title" stream titles. Returns false if there is no separator.
bool splitArtistTitle(const std::string& s, std::string& artist, std::string& title);

}  // namespace wimanp
