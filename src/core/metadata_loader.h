// Background thread that reads tags and durations for playlist entries.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/decoder.h"

namespace wimanp {

class MetadataLoader {
 public:
  struct Result {
    uint64_t id;
    bool ok;
    TrackTags tags;
  };

  MetadataLoader();
  ~MetadataLoader();
  void request(uint64_t id, const std::string& location);
  void cancelAll();
  std::vector<Result> takeResults();
  bool busy();

 private:
  void run();
  std::thread thread_;
  std::mutex mtx_;
  std::condition_variable cv_;
  std::deque<std::pair<uint64_t, std::string>> queue_;
  std::vector<Result> results_;
  bool quit_ = false;
  bool working_ = false;
};

}  // namespace wimanp
