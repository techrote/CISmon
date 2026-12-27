#pragma once

#include <ArduinoJson.h>
#include <initializer_list>
#include <algorithm>
#include <cstddef>

enum class GitHubPayload { Repositories, Runs, Jobs };

// Share the exact production filters with host regression tests.
inline JsonDocument githubJsonFilter(GitHubPayload payload) {
  JsonDocument filter;
  if (payload == GitHubPayload::Repositories) {
    filter[0]["full_name"] = true;
  } else if (payload == GitHubPayload::Runs) {
    auto run = filter["workflow_runs"][0].to<JsonObject>();
    for (const char* field : {"workflow_id", "name", "id", "run_number", "head_branch",
                              "event", "head_sha", "status", "conclusion", "run_started_at",
                              "created_at", "updated_at"}) run[field] = true;
  } else {
    auto job = filter["jobs"][0].to<JsonObject>();
    for (const char* field : {"id", "name", "runner_name", "status", "conclusion",
                              "started_at", "completed_at"}) job[field] = true;
    auto step = job["steps"][0].to<JsonObject>();
    for (const char* field : {"name", "number", "status", "conclusion",
                              "started_at", "completed_at"}) step[field] = true;
  }
  return filter;
}

inline bool githubJsonShapeValid(const JsonDocument& document, GitHubPayload payload) {
  if (payload == GitHubPayload::Repositories) return document.is<JsonArrayConst>();
  return document[payload == GitHubPayload::Runs ? "workflow_runs" : "jobs"].is<JsonArrayConst>();
}

// Avoid one TLS/socket call per JSON byte. Read only currently available bytes
// so the final partial block doesn't wait for a full buffer after HTTP closes.
template <typename TStream>
class BufferedGitHubJsonStream {
 public:
  explicit BufferedGitHubJsonStream(TStream& stream, void (*beforeRead)(std::size_t) = nullptr)
      : stream_(stream), beforeRead_(beforeRead) {}
  int read() {
    if (position_ == size_) {
      const auto available = stream_.available();
      const auto wanted = std::min<std::size_t>(sizeof(buffer_), available > 0 ? available : 1);
      if (beforeRead_) beforeRead_(wanted);
      size_ = stream_.readBytes(buffer_, wanted);
      received += size_;
      position_ = 0;
      if (!size_) return -1;
    }
    return static_cast<unsigned char>(buffer_[position_++]);
  }
  std::size_t readBytes(char* destination, std::size_t length) {
    std::size_t count = 0;
    while (count < length) {
      const int value = read();
      if (value < 0) break;
      destination[count++] = static_cast<char>(value);
    }
    return count;
  }
  std::size_t received = 0;
 private:
  TStream& stream_;
  void (*beforeRead_)(std::size_t);
  char buffer_[1024];
  std::size_t position_ = 0;
  std::size_t size_ = 0;
};
