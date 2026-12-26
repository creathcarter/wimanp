// libopenmpt-based decoder for tracker modules (mod, xm, it, s3m, ...).
#include <libopenmpt/libopenmpt.h>

#include <vector>

#include "core/decoder.h"
#include "core/util.h"

namespace wimanp {

namespace {

openmpt_module* loadModule(const std::string& path) {
  std::vector<char> data;
  if (!readFileBytes(path, data) || data.empty()) return nullptr;
  return openmpt_module_create_from_memory2(data.data(), data.size(), openmpt_log_func_silent, nullptr,
                                            openmpt_error_func_ignore, nullptr, nullptr, nullptr, nullptr);
}

std::string meta(openmpt_module* mod, const char* key) {
  const char* v = openmpt_module_get_metadata(mod, key);
  std::string s = v ? trim(v) : std::string();
  openmpt_free_string(v);
  return s;
}

void fillTags(openmpt_module* mod, TrackTags& t) {
  t.title = meta(mod, "title");
  t.artist = meta(mod, "artist");
  t.duration = openmpt_module_get_duration_seconds(mod);
}

class OpenMptDecoder : public Decoder {
 public:
  ~OpenMptDecoder() override {
    if (mod_) openmpt_module_destroy(mod_);
  }
  bool open(const std::string& location, int outRate, std::string& error) override {
    rate_ = outRate;
    mod_ = loadModule(location);
    if (!mod_) {
      error = "cannot load module";
      return false;
    }
    fillTags(mod_, tags_);
    return true;
  }
  long read(float* out, long frames) override {
    return (long)openmpt_module_read_interleaved_float_stereo(mod_, rate_, (size_t)frames, out);
  }
  bool seek(double seconds) override {
    openmpt_module_set_position_seconds(mod_, seconds);
    return true;
  }
  bool seekable() const override { return true; }
  const TrackTags& tags() const override { return tags_; }

 private:
  openmpt_module* mod_ = nullptr;
  int rate_ = 44100;
  TrackTags tags_;
};

}  // namespace

std::unique_ptr<Decoder> makeOpenMptDecoder() { return std::make_unique<OpenMptDecoder>(); }

bool probeTagsOpenMpt(const std::string& location, TrackTags& out) {
  openmpt_module* mod = loadModule(location);
  if (!mod) return false;
  fillTags(mod, out);
  openmpt_module_destroy(mod);
  return true;
}

bool probeDetailsOpenMpt(const std::string& location, InfoFields& out) {
  openmpt_module* mod = loadModule(location);
  if (!mod) return false;
  auto add = [&](const char* label, const std::string& v) {
    if (!v.empty()) out.emplace_back(label, v);
  };
  add("Title", meta(mod, "title"));
  add("Artist", meta(mod, "artist"));
  add("Date", meta(mod, "date"));
  add("Duration", formatHMS(openmpt_module_get_duration_seconds(mod)));
  std::string type = meta(mod, "type_long");
  add("Format", type.empty() ? "Tracker module" : "Tracker module (" + type + ")");
  add("Codec", "libopenmpt");
  add("Channels", std::to_string(openmpt_module_get_num_channels(mod)) + " (module), rendered as stereo");
  add("Tracker", meta(mod, "tracker"));
  add("Patterns", std::to_string(openmpt_module_get_num_patterns(mod)));
  add("Instruments", std::to_string(openmpt_module_get_num_instruments(mod)));
  add("Samples", std::to_string(openmpt_module_get_num_samples(mod)));
  // Any other metadata keys libopenmpt exposes.
  const char* keys = openmpt_module_get_metadata_keys(mod);
  std::string ks = keys ? keys : "";
  openmpt_free_string(keys);
  size_t pos = 0;
  while (pos <= ks.size()) {
    size_t semi = ks.find(';', pos);
    std::string k = ks.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
    pos = semi == std::string::npos ? ks.size() + 1 : semi + 1;
    if (k.empty() || k == "title" || k == "artist" || k == "date" || k == "type_long" || k == "tracker" ||
        k == "type")
      continue;
    std::string v = meta(mod, k.c_str());
    for (auto& c : v)
      if (c == '\r' || c == '\n') c = ' ';
    add(k.c_str(), v);
  }
  openmpt_module_destroy(mod);
  return true;
}

}  // namespace wimanp
