#include "core/decoder.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/log.h>
}

#include "core/util.h"

namespace wimanp {

void initDecoders() {
  static bool done = false;
  if (done) return;
  done = true;
  av_log_set_level(AV_LOG_ERROR);
  avformat_network_init();
}

std::unique_ptr<Decoder> createDecoder(const std::string& location, std::atomic<bool>* abortFlag) {
  if (!isUrl(location) && isModuleExtension(extensionOf(location))) return makeOpenMptDecoder();
  return makeFFmpegDecoder(abortFlag);
}

bool probeTags(const std::string& location, TrackTags& out) {
  if (isUrl(location)) return false;
  if (isModuleExtension(extensionOf(location))) {
    if (probeTagsOpenMpt(location, out)) return true;
  }
  return probeTagsFFmpeg(location, out);
}

bool probeDetails(const std::string& location, InfoFields& out) {
  if (isUrl(location)) return false;
  if (isModuleExtension(extensionOf(location)) && probeDetailsOpenMpt(location, out)) return true;
  return probeDetailsFFmpeg(location, out);
}

bool splitArtistTitle(const std::string& s, std::string& artist, std::string& title) {
  auto p = s.find(" - ");
  if (p == std::string::npos) return false;
  artist = trim(s.substr(0, p));
  title = trim(s.substr(p + 3));
  return !artist.empty() && !title.empty();
}

}  // namespace wimanp
