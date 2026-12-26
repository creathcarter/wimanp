#include "core/playlist_io.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "core/util.h"

namespace wimanp {

static Track makeTrack(const std::string& location) {
  Track t;
  t.location = location;
  t.isStream = isUrl(location);
  if (t.isStream) t.infoLoaded = true;  // nothing to probe for live streams
  return t;
}

static std::string resolveEntry(const std::string& entry, const fs::path& baseDir) {
  std::string e = trim(entry);
  if (e.empty()) return e;
  if (startsWithNoCase(e, "file:///")) {
    // file:///C:/x.mp3 -> C:/x.mp3 (percent-decoding of common escapes)
    std::string p = e.substr(8), out;
    for (size_t i = 0; i < p.size(); ++i) {
      if (p[i] == '%' && i + 2 < p.size()) {
        out += (char)std::strtol(p.substr(i + 1, 2).c_str(), nullptr, 16);
        i += 2;
      } else {
        out += p[i];
      }
    }
    e = out;
  }
  if (isUrl(e)) return e;
  fs::path p = u8path(e);
  if (p.is_relative()) p = baseDir / p;
  std::error_code ec;
  fs::path norm = fs::weakly_canonical(p, ec);
  return pathToUtf8((ec ? p : norm).make_preferred());
}

static bool readLines(const std::string& path, std::vector<std::string>& lines) {
  std::vector<char> data;
  if (!readFileBytes(path, data)) return false;
  std::string text(data.begin(), data.end());
  if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
      (unsigned char)text[2] == 0xBF)
    text.erase(0, 3);
  text = ensureUtf8(text);
  std::string line;
  std::istringstream in(text);
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(line);
  }
  return true;
}

static void parsePls(const std::vector<std::string>& lines, const fs::path& base, std::vector<Track>& out) {
  std::map<int, std::string> files, titles;
  std::map<int, double> lengths;
  for (auto& raw : lines) {
    std::string l = trim(raw);
    auto eq = l.find('=');
    if (eq == std::string::npos) continue;
    std::string key = toLower(trim(l.substr(0, eq))), val = trim(l.substr(eq + 1));
    auto num = [&](const char* prefix) -> int {
      size_t n = std::char_traits<char>::length(prefix);
      if (key.compare(0, n, prefix) != 0 || key.size() == n) return -1;
      return std::atoi(key.c_str() + n);
    };
    int i;
    if ((i = num("file")) >= 0) files[i] = val;
    else if ((i = num("title")) >= 0) titles[i] = val;
    else if ((i = num("length")) >= 0) lengths[i] = std::atof(val.c_str());
  }
  for (auto& [i, f] : files) {
    std::string loc = resolveEntry(f, base);
    if (loc.empty()) continue;
    Track t = makeTrack(loc);
    if (titles.count(i)) t.listTitle = titles[i];
    if (lengths.count(i) && lengths[i] > 0) t.duration = lengths[i];
    out.push_back(std::move(t));
  }
}

static void parseM3u(const std::vector<std::string>& lines, const fs::path& base, std::vector<Track>& out) {
  std::string pendingTitle;
  double pendingLen = -1;
  for (auto& raw : lines) {
    std::string l = trim(raw);
    if (l.empty()) continue;
    if (l[0] == '#') {
      if (startsWithNoCase(l, "#EXTINF:")) {
        std::string rest = l.substr(8);
        auto comma = rest.find(',');
        pendingLen = std::atof(rest.c_str());
        pendingTitle = comma == std::string::npos ? "" : trim(rest.substr(comma + 1));
      }
      continue;
    }
    std::string loc = resolveEntry(l, base);
    Track t = makeTrack(loc);
    t.listTitle = pendingTitle;
    if (pendingLen > 0) t.duration = pendingLen;
    out.push_back(std::move(t));
    pendingTitle.clear();
    pendingLen = -1;
  }
}

bool loadPlaylistFile(const std::string& path, std::vector<Track>& out) {
  std::vector<std::string> lines;
  if (!readLines(path, lines)) return false;
  fs::path base = u8path(path).parent_path();
  bool pls = extensionOf(path) == "pls";
  for (auto& l : lines) {
    std::string t = trim(l);
    if (t.empty()) continue;
    if (toLower(t) == "[playlist]") pls = true;
    break;
  }
  if (pls)
    parsePls(lines, base, out);
  else
    parseM3u(lines, base, out);
  return true;
}

bool savePlaylistFile(const std::string& path, const std::vector<Track>& tracks) {
  std::ofstream f(u8path(path), std::ios::binary | std::ios::trunc);
  if (!f) return false;
  auto entryTitle = [](const Track& t) {
    if (!t.artist.empty() && !t.title.empty()) return t.artist + " - " + t.title;
    if (!t.title.empty()) return t.title;
    return t.listTitle;
  };
  if (extensionOf(path) == "pls") {
    f << "[playlist]\r\n";
    int i = 1;
    for (auto& t : tracks) {
      f << "File" << i << "=" << t.location << "\r\n";
      std::string title = entryTitle(t);
      if (!title.empty()) f << "Title" << i << "=" << title << "\r\n";
      f << "Length" << i << "=" << (t.duration > 0 ? (long)std::lround(t.duration) : -1L) << "\r\n";
      ++i;
    }
    f << "NumberOfEntries=" << tracks.size() << "\r\nVersion=2\r\n";
  } else {
    f << "#EXTM3U\r\n";
    for (auto& t : tracks) {
      std::string title = entryTitle(t);
      if (!title.empty() || t.duration > 0)
        f << "#EXTINF:" << (t.duration > 0 ? (long)std::lround(t.duration) : -1L) << ","
          << title << "\r\n";
      f << t.location << "\r\n";
    }
  }
  return (bool)f;
}

static void addFolder(const fs::path& dir, std::vector<Track>& out) {
  std::vector<std::pair<std::string, std::string>> found;  // (sort key, path)
  std::error_code ec;
  for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    std::error_code ec2;
    if (!it->is_regular_file(ec2)) continue;
    std::string p = pathToUtf8(it->path());
    if (isAudioExtension(extensionOf(p))) found.emplace_back(toLower(p), p);
  }
  std::sort(found.begin(), found.end());
  for (auto& f : found) out.push_back(makeTrack(f.second));
}

std::vector<Track> expandLocations(const std::vector<std::string>& locations) {
  std::vector<Track> out;
  for (auto& loc : locations) {
    if (loc.empty()) continue;
    if (isUrl(loc)) {
      if (isPlaylistExtension(extensionOf(loc))) {
        // Remote playlist files are not fetched; treat the URL as a stream.
      }
      out.push_back(makeTrack(loc));
      continue;
    }
    fs::path p = u8path(loc);
    std::error_code ec;
    if (fs::is_directory(p, ec)) {
      addFolder(p, out);
    } else if (isPlaylistExtension(extensionOf(loc))) {
      loadPlaylistFile(loc, out);
    } else if (fs::exists(p, ec)) {
      fs::path abs = fs::absolute(p, ec);
      out.push_back(makeTrack(pathToUtf8((ec ? p : abs).make_preferred())));
    }
  }
  return out;
}

}  // namespace wimanp
