// Reading/writing M3U, M3U8 and PLS playlists, and turning dropped/argument paths into tracks.
#pragma once
#include <string>
#include <vector>

#include "core/playlist.h"

namespace wimanp {

// Loads an M3U/M3U8/PLS file. Relative entries are resolved against the playlist's folder.
bool loadPlaylistFile(const std::string& path, std::vector<Track>& out);

// Saves by extension: ".pls" writes PLS, anything else writes extended M3U in UTF-8.
bool savePlaylistFile(const std::string& path, const std::vector<Track>& tracks);

// Expands files, folders (recursively, sorted), playlist files and URLs into tracks.
std::vector<Track> expandLocations(const std::vector<std::string>& locations);

}  // namespace wimanp
