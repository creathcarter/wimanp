#include "core/metadata_loader.h"

namespace wimanp {

MetadataLoader::MetadataLoader() {
  initDecoders();
  thread_ = std::thread([this] { run(); });
}

MetadataLoader::~MetadataLoader() {
  {
    std::lock_guard<std::mutex> lk(mtx_);
    quit_ = true;
    queue_.clear();
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void MetadataLoader::request(uint64_t id, const std::string& location) {
  {
    std::lock_guard<std::mutex> lk(mtx_);
    queue_.emplace_back(id, location);
  }
  cv_.notify_one();
}

void MetadataLoader::cancelAll() {
  std::lock_guard<std::mutex> lk(mtx_);
  queue_.clear();
}

std::vector<MetadataLoader::Result> MetadataLoader::takeResults() {
  std::lock_guard<std::mutex> lk(mtx_);
  std::vector<Result> r;
  r.swap(results_);
  return r;
}

bool MetadataLoader::busy() {
  std::lock_guard<std::mutex> lk(mtx_);
  return working_ || !queue_.empty() || !results_.empty();
}

void MetadataLoader::run() {
  for (;;) {
    std::pair<uint64_t, std::string> job;
    {
      std::unique_lock<std::mutex> lk(mtx_);
      working_ = false;
      cv_.wait(lk, [&] { return quit_ || !queue_.empty(); });
      if (quit_) return;
      job = std::move(queue_.front());
      queue_.pop_front();
      working_ = true;
    }
    Result r{job.first, false, {}};
    r.ok = probeTags(job.second, r.tags);
    std::lock_guard<std::mutex> lk(mtx_);
    results_.push_back(std::move(r));
  }
}

}  // namespace wimanp
