// FFmpeg-based decoder for all regular audio formats and network streams.
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/decoder.h"
#include "core/util.h"
#include "core/version.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/replaygain.h>
#include <libswresample/swresample.h>
}

namespace wimanp {

namespace {

std::string dictGet(AVDictionary* d, const char* key) {
  AVDictionaryEntry* e = av_dict_get(d, key, nullptr, 0);
  return e && e->value ? trim(ensureUtf8(e->value)) : std::string();
}

float parseGainDb(const std::string& s) {
  if (s.empty()) return NAN;
  char* end = nullptr;
  double v = std::strtod(s.c_str(), &end);
  return end == s.c_str() ? NAN : (float)v;
}

void readTags(AVFormatContext* fmt, int streamIndex, TrackTags& t) {
  AVDictionary* dicts[2] = {fmt->metadata,
                            streamIndex >= 0 ? fmt->streams[streamIndex]->metadata : nullptr};
  auto get = [&](const char* key) {
    for (auto* d : dicts) {
      if (!d) continue;
      std::string v = dictGet(d, key);
      if (!v.empty()) return v;
    }
    return std::string();
  };
  t.title = get("title");
  t.artist = get("artist");
  if (t.artist.empty()) t.artist = get("album_artist");
  if (t.artist.empty()) t.artist = get("author");
  t.album = get("album");
  t.trackNumber = get("track");
  auto slash = t.trackNumber.find('/');
  if (slash != std::string::npos) t.trackNumber.resize(slash);
  t.rgTrackGain = parseGainDb(get("REPLAYGAIN_TRACK_GAIN"));
  t.rgTrackPeak = parseGainDb(get("REPLAYGAIN_TRACK_PEAK"));
  t.rgAlbumGain = parseGainDb(get("REPLAYGAIN_ALBUM_GAIN"));
  t.rgAlbumPeak = parseGainDb(get("REPLAYGAIN_ALBUM_PEAK"));

  // Some demuxers move ReplayGain into side data.
  if (streamIndex >= 0 && std::isnan(t.rgTrackGain) && std::isnan(t.rgAlbumGain)) {
    AVCodecParameters* par = fmt->streams[streamIndex]->codecpar;
    const AVPacketSideData* sd = av_packet_side_data_get(par->coded_side_data, par->nb_coded_side_data,
                                                         AV_PKT_DATA_REPLAYGAIN);
    if (sd && sd->size >= sizeof(AVReplayGain)) {
      const AVReplayGain* rg = (const AVReplayGain*)sd->data;
      if (rg->track_gain != INT32_MIN) t.rgTrackGain = rg->track_gain / 100000.0f;
      if (rg->track_peak) t.rgTrackPeak = rg->track_peak / 100000.0f;
      if (rg->album_gain != INT32_MIN) t.rgAlbumGain = rg->album_gain / 100000.0f;
      if (rg->album_peak) t.rgAlbumPeak = rg->album_peak / 100000.0f;
    }
  }

  t.duration = -1;
  if (fmt->duration != AV_NOPTS_VALUE && fmt->duration > 0)
    t.duration = fmt->duration / (double)AV_TIME_BASE;
  else if (streamIndex >= 0) {
    AVStream* st = fmt->streams[streamIndex];
    if (st->duration != AV_NOPTS_VALUE && st->duration > 0) t.duration = st->duration * av_q2d(st->time_base);
  }
}

class FFmpegDecoder : public Decoder {
 public:
  explicit FFmpegDecoder(std::atomic<bool>* abortFlag) : abort_(abortFlag) {}
  ~FFmpegDecoder() override {
    swr_free(&swr_);
    av_frame_free(&frame_);
    av_packet_free(&pkt_);
    avcodec_free_context(&dec_);
    if (fmt_) avformat_close_input(&fmt_);
  }

  bool open(const std::string& location, int outRate, std::string& error) override {
    outRate_ = outRate;
    stream_ = isUrl(location);
    fmt_ = avformat_alloc_context();
    fmt_->interrupt_callback.callback = &FFmpegDecoder::interruptCb;
    fmt_->interrupt_callback.opaque = this;
    AVDictionary* opts = nullptr;
    if (stream_) {
      av_dict_set(&opts, "icy", "1", 0);
      av_dict_set(&opts, "rw_timeout", "15000000", 0);  // microseconds
      av_dict_set(&opts, "timeout", "15000000", 0);
      av_dict_set(&opts, "user_agent", "WimAnp/" WIMANP_VERSION_STRING, 0);
    }
    int r = avformat_open_input(&fmt_, location.c_str(), nullptr, &opts);
    av_dict_free(&opts);
    if (r < 0) {
      fmt_ = nullptr;  // freed by avformat_open_input on failure
      error = "cannot open: " + errStr(r);
      return false;
    }
    if (stream_) fmt_->probesize = 256 * 1024;
    if ((r = avformat_find_stream_info(fmt_, nullptr)) < 0) {
      error = "cannot read stream info: " + errStr(r);
      return false;
    }
    const AVCodec* codec = nullptr;
    streamIndex_ = av_find_best_stream(fmt_, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (streamIndex_ < 0 || !codec) {
      error = "no audio stream";
      return false;
    }
    for (unsigned i = 0; i < fmt_->nb_streams; ++i)
      if ((int)i != streamIndex_) fmt_->streams[i]->discard = AVDISCARD_ALL;
    dec_ = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(dec_, fmt_->streams[streamIndex_]->codecpar);
    dec_->pkt_timebase = fmt_->streams[streamIndex_]->time_base;
    if ((r = avcodec_open2(dec_, codec, nullptr)) < 0) {
      error = "cannot open codec: " + errStr(r);
      return false;
    }
    pkt_ = av_packet_alloc();
    frame_ = av_frame_alloc();
    readTags(fmt_, streamIndex_, tags_);
    if (stream_) {
      tags_.duration = -1;
      readIcyHeaders();
    }
    return true;
  }

  long read(float* out, long frames) override {
    long produced = 0;
    while (produced < frames) {
      if (bufPos_ < buf_.size()) {
        size_t avail = (buf_.size() - bufPos_) / 2;
        size_t n = std::min<size_t>(avail, (size_t)(frames - produced));
        std::memcpy(out + produced * 2, buf_.data() + bufPos_, n * 2 * sizeof(float));
        bufPos_ += n * 2;
        produced += (long)n;
        continue;
      }
      if (finished_) break;
      int r = decodeMore();
      if (r < 0) return produced > 0 ? produced : -1;
      if (r == 0) finished_ = true;
    }
    if (stream_) pollIcy();
    return produced;
  }

  bool seek(double seconds) override {
    if (stream_ || !fmt_) return false;
    int64_t ts = (int64_t)(seconds * AV_TIME_BASE);
    if (avformat_seek_file(fmt_, -1, INT64_MIN, ts, ts, 0) < 0 &&
        av_seek_frame(fmt_, -1, ts, AVSEEK_FLAG_BACKWARD) < 0)
      return false;
    avcodec_flush_buffers(dec_);
    swr_free(&swr_);
    buf_.clear();
    bufPos_ = 0;
    finished_ = inputDone_ = false;
    return true;
  }

  bool seekable() const override { return !stream_ && fmt_ && fmt_->pb && (fmt_->pb->seekable & AVIO_SEEKABLE_NORMAL); }
  const TrackTags& tags() const override { return tags_; }
  bool isStream() const override { return stream_; }

  bool pollStreamMeta(StreamMeta& out) override {
    out = meta_;
    bool changed = metaChanged_;
    metaChanged_ = false;
    return changed;
  }

 private:
  static int interruptCb(void* p) {
    auto* self = static_cast<FFmpegDecoder*>(p);
    return self->abort_ && self->abort_->load() ? 1 : 0;
  }

  static std::string errStr(int r) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(r, buf, sizeof buf);
    return buf;
  }

  // 1 = produced data, 0 = end of stream, -1 = error
  int decodeMore() {
    for (;;) {
      int r = avcodec_receive_frame(dec_, frame_);
      if (r == 0) {
        if (!convertFrame()) return -1;
        av_frame_unref(frame_);
        if (!buf_.empty()) return 1;
        continue;
      }
      if (r == AVERROR_EOF) {
        flushResampler();
        return buf_.empty() ? 0 : 1;
      }
      if (r != AVERROR(EAGAIN)) return -1;
      if (inputDone_) return 0;
      r = av_read_frame(fmt_, pkt_);
      if (r < 0) {
        if (abort_ && abort_->load()) return -1;
        if (r != AVERROR_EOF && stream_) return -1;  // network failure
        inputDone_ = true;
        avcodec_send_packet(dec_, nullptr);  // drain decoder
        continue;
      }
      if (pkt_->stream_index == streamIndex_) {
        r = avcodec_send_packet(dec_, pkt_);
        // A single corrupt packet is not fatal; keep going.
        (void)r;
      }
      av_packet_unref(pkt_);
    }
  }

  bool ensureResampler() {
    if (swr_ && frame_->sample_rate == swrInRate_ && frame_->format == swrInFmt_ &&
        frame_->ch_layout.nb_channels == swrInChannels_)
      return true;
    swr_free(&swr_);
    AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
    AVChannelLayout inLayout;
    if (frame_->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC || frame_->ch_layout.nb_channels == 0) {
      av_channel_layout_default(&inLayout, frame_->ch_layout.nb_channels > 0 ? frame_->ch_layout.nb_channels : 2);
    } else {
      av_channel_layout_copy(&inLayout, &frame_->ch_layout);
    }
    int r = swr_alloc_set_opts2(&swr_, &outLayout, AV_SAMPLE_FMT_FLT, outRate_, &inLayout,
                                (AVSampleFormat)frame_->format, frame_->sample_rate, 0, nullptr);
    av_channel_layout_uninit(&inLayout);
    if (r < 0 || swr_init(swr_) < 0) {
      swr_free(&swr_);
      return false;
    }
    swrInRate_ = frame_->sample_rate;
    swrInFmt_ = frame_->format;
    swrInChannels_ = frame_->ch_layout.nb_channels;
    return true;
  }

  bool convertFrame() {
    if (!ensureResampler()) return false;
    int maxOut = swr_get_out_samples(swr_, frame_->nb_samples);
    if (maxOut <= 0) maxOut = frame_->nb_samples * 2 + 256;
    buf_.resize((size_t)maxOut * 2);
    uint8_t* outPtr = (uint8_t*)buf_.data();
    int n = swr_convert(swr_, &outPtr, maxOut, (const uint8_t**)frame_->extended_data, frame_->nb_samples);
    if (n < 0) return false;
    buf_.resize((size_t)n * 2);
    bufPos_ = 0;
    return true;
  }

  void flushResampler() {
    buf_.clear();
    bufPos_ = 0;
    if (!swr_) return;
    int maxOut = swr_get_out_samples(swr_, 0);
    if (maxOut <= 0) return;
    buf_.resize((size_t)maxOut * 2);
    uint8_t* outPtr = (uint8_t*)buf_.data();
    int n = swr_convert(swr_, &outPtr, maxOut, nullptr, 0);
    buf_.resize(n > 0 ? (size_t)n * 2 : 0);
  }

  std::string ioOption(const char* name) {
    if (!fmt_ || !fmt_->pb) return "";
    uint8_t* v = nullptr;
    std::string s;
    if (av_opt_get(fmt_->pb, name, AV_OPT_SEARCH_CHILDREN, &v) >= 0 && v) {
      s = (const char*)v;
      av_free(v);
    }
    return s;
  }

  void readIcyHeaders() {
    std::string headers = ioOption("icy_metadata_headers");
    size_t pos = 0;
    while (pos < headers.size()) {
      size_t nl = headers.find('\n', pos);
      std::string line = trim(headers.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
      pos = nl == std::string::npos ? headers.size() : nl + 1;
      auto colon = line.find(':');
      if (colon == std::string::npos) continue;
      std::string key = toLower(trim(line.substr(0, colon)));
      std::string val = ensureUtf8(trim(line.substr(colon + 1)));
      if (key == "icy-name") meta_.station = val;
      else if (key == "icy-url") meta_.url = val;
    }
    if (meta_.station.empty()) meta_.station = dictGet(fmt_->metadata, "icy-name");
    if (meta_.url.empty()) meta_.url = dictGet(fmt_->metadata, "icy-url");
    metaChanged_ = true;
    pollIcy();
  }

  void pollIcy() {
    std::string packet = ioOption("icy_metadata_packet");
    if (packet.empty() || packet == lastIcyPacket_) return;
    lastIcyPacket_ = packet;
    const std::string key = "StreamTitle='";
    auto p = packet.find(key);
    if (p == std::string::npos) return;
    p += key.size();
    auto e = packet.find("';", p);
    if (e == std::string::npos) e = packet.rfind('\'');
    if (e == std::string::npos || e < p) e = packet.size();
    std::string title = ensureUtf8(trim(packet.substr(p, e - p)));
    if (title != meta_.title) {
      meta_.title = title;
      metaChanged_ = true;
    }
  }

  std::atomic<bool>* abort_;
  AVFormatContext* fmt_ = nullptr;
  AVCodecContext* dec_ = nullptr;
  SwrContext* swr_ = nullptr;
  AVPacket* pkt_ = nullptr;
  AVFrame* frame_ = nullptr;
  int streamIndex_ = -1;
  int outRate_ = 44100;
  int swrInRate_ = 0, swrInFmt_ = -1, swrInChannels_ = 0;
  std::vector<float> buf_;
  size_t bufPos_ = 0;
  bool finished_ = false, inputDone_ = false;
  bool stream_ = false;
  TrackTags tags_;
  StreamMeta meta_;
  bool metaChanged_ = false;
  std::string lastIcyPacket_;
};

}  // namespace

std::unique_ptr<Decoder> makeFFmpegDecoder(std::atomic<bool>* abortFlag) {
  return std::make_unique<FFmpegDecoder>(abortFlag);
}

bool probeTagsFFmpeg(const std::string& location, TrackTags& out) {
  AVFormatContext* fmt = nullptr;
  if (avformat_open_input(&fmt, location.c_str(), nullptr, nullptr) < 0) return false;
  int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  if (idx < 0 || fmt->duration == AV_NOPTS_VALUE) {
    avformat_find_stream_info(fmt, nullptr);
    idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  }
  bool ok = idx >= 0;
  if (ok) readTags(fmt, idx, out);
  avformat_close_input(&fmt);
  return ok;
}

bool probeDetailsFFmpeg(const std::string& location, InfoFields& out) {
  AVFormatContext* fmt = nullptr;
  if (avformat_open_input(&fmt, location.c_str(), nullptr, nullptr) < 0) return false;
  avformat_find_stream_info(fmt, nullptr);
  int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  if (idx < 0) {
    avformat_close_input(&fmt);
    return false;
  }
  AVStream* st = fmt->streams[idx];
  AVCodecParameters* par = st->codecpar;

  // Collect every tag from the container and the audio stream (container wins).
  std::vector<std::pair<std::string, std::string>> tags;
  auto addDict = [&](AVDictionary* d) {
    const AVDictionaryEntry* e = nullptr;
    while ((e = av_dict_iterate(d, e))) {
      std::string k = toLower(e->key), v = trim(ensureUtf8(e->value ? e->value : ""));
      if (v.empty()) continue;
      bool dup = false;
      for (auto& t : tags) dup |= t.first == k;
      if (!dup) tags.emplace_back(k, v);
    }
  };
  addDict(fmt->metadata);
  addDict(st->metadata);
  auto take = [&](std::initializer_list<const char*> keys) {
    for (const char* key : keys)
      for (auto it = tags.begin(); it != tags.end(); ++it)
        if (it->first == key) {
          std::string v = it->second;
          tags.erase(it);
          return v;
        }
    return std::string();
  };
  auto add = [&](const char* label, const std::string& v) {
    if (!v.empty()) out.emplace_back(label, v);
  };

  add("Title", take({"title"}));
  add("Artist", take({"artist", "author"}));
  add("Album", take({"album"}));
  add("Album artist", take({"album_artist", "albumartist"}));
  add("Track number", take({"track", "tracknumber"}));
  add("Disc", take({"disc", "discnumber"}));
  add("Date", take({"date", "year", "originaldate"}));
  add("Genre", take({"genre"}));

  TrackTags tt;
  readTags(fmt, idx, tt);
  if (tt.duration > 0) add("Duration", formatHMS(tt.duration));
  if (fmt->iformat) add("Format", fmt->iformat->long_name ? fmt->iformat->long_name : fmt->iformat->name);
  const AVCodecDescriptor* cd = avcodec_descriptor_get(par->codec_id);
  if (cd) add("Codec", cd->long_name ? cd->long_name : cd->name);
  int64_t br = par->bit_rate > 0 ? par->bit_rate : fmt->bit_rate;
  if (br > 0) add("Bitrate", std::to_string((br + 500) / 1000) + " kbps");
  if (par->sample_rate > 0) add("Sample rate", std::to_string(par->sample_rate) + " Hz");
  if (par->ch_layout.nb_channels > 0) {
    char desc[64] = {0};
    av_channel_layout_describe(&par->ch_layout, desc, sizeof desc);
    add("Channels", std::to_string(par->ch_layout.nb_channels) + (desc[0] ? std::string(" (") + desc + ")" : ""));
  }
  int bits = par->bits_per_raw_sample > 0 ? par->bits_per_raw_sample : par->bits_per_coded_sample;
  if (bits > 0) add("Bits per sample", std::to_string(bits));

  char buf[64];
  auto db = [&](float v) { std::snprintf(buf, sizeof buf, "%+.2f dB", v); return std::string(buf); };
  auto pk = [&](float v) { std::snprintf(buf, sizeof buf, "%.6f", v); return std::string(buf); };
  if (!std::isnan(tt.rgTrackGain)) add("ReplayGain track gain", db(tt.rgTrackGain));
  if (!std::isnan(tt.rgTrackPeak)) add("ReplayGain track peak", pk(tt.rgTrackPeak));
  if (!std::isnan(tt.rgAlbumGain)) add("ReplayGain album gain", db(tt.rgAlbumGain));
  if (!std::isnan(tt.rgAlbumPeak)) add("ReplayGain album peak", pk(tt.rgAlbumPeak));
  take({"replaygain_track_gain"});
  take({"replaygain_track_peak"});
  take({"replaygain_album_gain"});
  take({"replaygain_album_peak"});

  for (auto& t : tags) out.emplace_back(t.first, t.second);  // every other tag, as stored
  avformat_close_input(&fmt);
  return true;
}

}  // namespace wimanp
