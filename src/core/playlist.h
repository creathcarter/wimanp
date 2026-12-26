// Playlist model: tracks, current track, selection, ordering, shuffle/repeat navigation.
#pragma once
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace wimanp {

struct Track {
  uint64_t id = 0;           // unique within the session, assigned by Playlist
  std::string location;      // UTF-8 file path or URL
  std::string title, artist, album, trackNumber;
  std::string listTitle;     // title given by a playlist file (EXTINF / PLS TitleN)
  double duration = -1;      // seconds, < 0 = unknown
  bool isStream = false;
  bool infoLoaded = false;   // tags/duration have been probed
  bool selected = false;

  // "artist, title" when both are known, else the best available name.
  std::string displayName() const;
};

class Playlist {
 public:
  std::vector<Track>& tracks() { return tracks_; }
  const std::vector<Track>& tracks() const { return tracks_; }
  size_t size() const { return tracks_.size(); }
  bool empty() const { return tracks_.empty(); }

  // Adds tracks at the end (or before index `pos`), assigning ids. Returns index of first.
  size_t add(std::vector<Track> items, size_t pos = SIZE_MAX);
  void clear();

  int currentIndex() const;          // -1 when there is no current track
  uint64_t currentId() const { return currentId_; }
  void setCurrentIndex(int index);   // also records shuffle history
  int indexOfId(uint64_t id) const;

  void removeSelected();
  void removeAt(size_t index);
  // Moves all selected tracks so they sit before the track currently at `insertBefore`
  // (size() = end). Order among the moved tracks is kept.
  void moveSelected(size_t insertBefore);

  void selectOnly(int index);
  void selectAll(bool on);
  int selectedCount() const;

  // Navigation. Return -1 when playback should stop.
  int nextIndex(bool shuffle, bool repeat);
  int prevIndex(bool shuffle, bool repeat);

 private:
  std::vector<Track> tracks_;
  uint64_t nextId_ = 1;
  uint64_t currentId_ = 0;
  std::vector<uint64_t> history_;  // ids in play order (shuffle "previous" and "already played")
  std::mt19937 rng_{std::random_device{}()};
};

}  // namespace wimanp
