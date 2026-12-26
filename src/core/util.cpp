#include "core/util.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace wimanp {

fs::path u8path(const std::string& utf8) {
#if defined(__cpp_char8_t)
  return fs::path(reinterpret_cast<const char8_t*>(utf8.c_str()));
#else
  return fs::u8path(utf8);
#endif
}

std::string pathToUtf8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

std::string toLower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

std::string trim(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && std::isspace((unsigned char)s[b])) ++b;
  while (e > b && std::isspace((unsigned char)s[e - 1])) --e;
  return s.substr(b, e - b);
}

bool startsWithNoCase(const std::string& s, const std::string& prefix) {
  if (s.size() < prefix.size()) return false;
  return toLower(s.substr(0, prefix.size())) == toLower(prefix);
}

bool isUrl(const std::string& location) {
  auto p = location.find("://");
  if (p == std::string::npos || p < 2) return false;
  for (size_t i = 0; i < p; ++i)
    if (!std::isalpha((unsigned char)location[i])) return false;
  return !startsWithNoCase(location, "file://");
}

static std::string stripQuery(const std::string& location) {
  if (!isUrl(location)) return location;
  auto q = location.find_first_of("?#");
  return q == std::string::npos ? location : location.substr(0, q);
}

std::string fileNameOf(const std::string& location) {
  std::string s = stripQuery(location);
  while (!s.empty() && (s.back() == '/' || s.back() == '\\')) s.pop_back();
  auto p = s.find_last_of("/\\");
  return p == std::string::npos ? s : s.substr(p + 1);
}

std::string extensionOf(const std::string& location) {
  std::string name = fileNameOf(location);
  auto p = name.find_last_of('.');
  if (p == std::string::npos || p == 0) return "";
  return toLower(name.substr(p + 1));
}

std::string formatHMS(double seconds) {
  if (!(seconds >= 0)) seconds = 0;
  long t = (long)seconds;
  char buf[32];
  std::snprintf(buf, sizeof buf, "%02ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
  return buf;
}

static const std::vector<std::string> kModuleExts = {
    "mod", "xm", "it", "s3m", "mptm", "stm", "669", "mtm", "med", "okt", "far", "ult",
    "dmf", "amf", "ams", "dbm", "dsm", "mdl", "psm", "ptm", "umx", "mo3", "imf", "j2b"};

static const std::vector<std::string> kAudioExts = {
    "mp3", "mp2", "mp1", "aac", "m4a", "m4b", "mp4", "flac", "ogg", "oga", "opus", "wav",
    "wave", "aif", "aiff", "aifc", "wma", "asf", "alac", "wv", "ape", "mpc", "tta", "ac3",
    "eac3", "dts", "caf", "au", "snd", "w64", "mka", "webm", "spx", "tak", "ra", "amr", "3gp"};

bool isModuleExtension(const std::string& ext) {
  return std::find(kModuleExts.begin(), kModuleExts.end(), ext) != kModuleExts.end();
}

bool isAudioExtension(const std::string& ext) {
  return isModuleExtension(ext) ||
         std::find(kAudioExts.begin(), kAudioExts.end(), ext) != kAudioExts.end();
}

bool isPlaylistExtension(const std::string& ext) {
  return ext == "m3u" || ext == "m3u8" || ext == "pls";
}

const std::vector<std::string>& audioExtensions() {
  static std::vector<std::string> all = [] {
    std::vector<std::string> v = kAudioExts;
    v.insert(v.end(), kModuleExts.begin(), kModuleExts.end());
    return v;
  }();
  return all;
}

static bool validUtf8(const std::string& s) {
  size_t i = 0, n = s.size();
  while (i < n) {
    unsigned char c = (unsigned char)s[i];
    int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!len || i + len > n) return false;
    for (int k = 1; k < len; ++k)
      if (((unsigned char)s[i + k] >> 6) != 2) return false;
    i += len;
  }
  return true;
}

std::string ensureUtf8(const std::string& s) {
  if (validUtf8(s)) return s;
  std::string out;
  out.reserve(s.size() * 2);
  for (unsigned char c : s) {
    if (c < 0x80) {
      out += (char)c;
    } else {
      out += (char)(0xC0 | (c >> 6));
      out += (char)(0x80 | (c & 0x3F));
    }
  }
  return out;
}

bool readFileBytes(const std::string& path, std::vector<char>& out) {
  std::ifstream f(u8path(path), std::ios::binary);
  if (!f) return false;
  f.seekg(0, std::ios::end);
  auto size = f.tellg();
  if (size < 0) return false;
  f.seekg(0);
  out.resize((size_t)size);
  if (size > 0) f.read(out.data(), size);
  return (bool)f;
}

}  // namespace wimanp
