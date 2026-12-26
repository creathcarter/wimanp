// Small string / path helpers shared by the core and the UI. All strings are UTF-8.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace wimanp {

namespace fs = std::filesystem;

fs::path u8path(const std::string& utf8);
std::string pathToUtf8(const fs::path& p);

std::string toLower(std::string s);
std::string trim(const std::string& s);
bool startsWithNoCase(const std::string& s, const std::string& prefix);

// True for http://, https:// and other "scheme://" locations.
bool isUrl(const std::string& location);
// Lower-case extension without the dot ("" if none). Works for paths and URLs.
std::string extensionOf(const std::string& location);
// File name part of a path or URL.
std::string fileNameOf(const std::string& location);

// "HH:MM:SS"
std::string formatHMS(double seconds);

bool isModuleExtension(const std::string& ext);
bool isAudioExtension(const std::string& ext);   // includes module formats
bool isPlaylistExtension(const std::string& ext);
const std::vector<std::string>& audioExtensions(); // every supported audio/module extension

// Returns s if it is valid UTF-8, otherwise interprets it as Latin-1 and converts.
std::string ensureUtf8(const std::string& s);

bool readFileBytes(const std::string& path, std::vector<char>& out);

}  // namespace wimanp
