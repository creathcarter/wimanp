#include "core/playlist.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_set>

#include "core/util.h"

namespace wimanp {

std::string Track::displayName() const {
  if (!artist.empty() && !title.empty()) return artist + ", " + title;
  if (!title.empty()) return title;
  if (!listTitle.empty()) return listTitle;
  return fileNameOf(location);
}

size_t Playlist::add(std::vector<Track> items, size_t pos) {
  if (pos > tracks_.size()) pos = tracks_.size();
  for (auto& t : items) {
    t.id = nextId_++;
    t.selected = false;
  }
  tracks_.insert(tracks_.begin() + pos, std::make_move_iterator(items.begin()),
                 std::make_move_iterator(items.end()));
  return pos;
}

void Playlist::clear() {
  tracks_.clear();
  currentId_ = 0;
  history_.clear();
}

int Playlist::indexOfId(uint64_t id) const {
  if (!id) return -1;
  for (size_t i = 0; i < tracks_.size(); ++i)
    if (tracks_[i].id == id) return (int)i;
  return -1;
}

int Playlist::currentIndex() const { return indexOfId(currentId_); }

void Playlist::setCurrentIndex(int index) {
  if (index < 0 || index >= (int)tracks_.size()) {
    currentId_ = 0;
    return;
  }
  currentId_ = tracks_[index].id;
  if (history_.empty() || history_.back() != currentId_) history_.push_back(currentId_);
  if (history_.size() > 10000) history_.erase(history_.begin(), history_.begin() + 5000);
}

void Playlist::removeSelected() {
  tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(),
                               [](const Track& t) { return t.selected; }),
                tracks_.end());
}

void Playlist::removeAt(size_t index) {
  if (index < tracks_.size()) tracks_.erase(tracks_.begin() + index);
}

void Playlist::moveSelected(size_t insertBefore) {
  if (insertBefore > tracks_.size()) insertBefore = tracks_.size();
  std::vector<Track> moved, rest;
  size_t newPos = 0;
  for (size_t i = 0; i < tracks_.size(); ++i) {
    if (i == insertBefore) newPos = rest.size();
    if (tracks_[i].selected)
      moved.push_back(std::move(tracks_[i]));
    else
      rest.push_back(std::move(tracks_[i]));
  }
  if (insertBefore >= tracks_.size()) newPos = rest.size();
  rest.insert(rest.begin() + newPos, std::make_move_iterator(moved.begin()),
              std::make_move_iterator(moved.end()));
  tracks_ = std::move(rest);
}

void Playlist::selectOnly(int index) {
  for (size_t i = 0; i < tracks_.size(); ++i) tracks_[i].selected = ((int)i == index);
}

void Playlist::selectAll(bool on) {
  for (auto& t : tracks_) t.selected = on;
}

int Playlist::selectedCount() const {
  int n = 0;
  for (auto& t : tracks_) n += t.selected;
  return n;
}

int Playlist::nextIndex(bool shuffle, bool repeat) {
  if (tracks_.empty()) return -1;
  int cur = currentIndex();
  if (!shuffle) {
    if (cur + 1 < (int)tracks_.size()) return cur + 1;
    return repeat ? 0 : -1;
  }
  // Shuffle: random track not yet played in this cycle.
  std::unordered_set<uint64_t> played;
  // The cycle starts after the last time every track had been played; approximate by
  // looking back at most size() unique ids in the history.
  for (auto it = history_.rbegin(); it != history_.rend() && played.size() < tracks_.size(); ++it)
    played.insert(*it);
  std::vector<int> candidates;
  for (size_t i = 0; i < tracks_.size(); ++i)
    if (!played.count(tracks_[i].id)) candidates.push_back((int)i);
  if (candidates.empty()) {
    if (!repeat) return -1;
    history_.clear();
    if (currentId_) history_.push_back(currentId_);
    for (size_t i = 0; i < tracks_.size(); ++i)
      if ((int)i != cur || tracks_.size() == 1) candidates.push_back((int)i);
  }
  std::uniform_int_distribution<size_t> d(0, candidates.size() - 1);
  return candidates[d(rng_)];
}

int Playlist::prevIndex(bool shuffle, bool repeat) {
  if (tracks_.empty()) return -1;
  int cur = currentIndex();
  if (shuffle) {
    // Walk back through history to the previous track that still exists.
    if (!history_.empty() && history_.back() == currentId_) history_.pop_back();
    while (!history_.empty()) {
      uint64_t id = history_.back();
      history_.pop_back();
      int idx = indexOfId(id);
      if (idx >= 0) return idx;  // setCurrentIndex will push it again
    }
    return cur >= 0 ? cur : 0;
  }
  if (cur > 0) return cur - 1;
  if (cur == 0 && repeat) return (int)tracks_.size() - 1;
  return 0;
}

}  // namespace wimanp
