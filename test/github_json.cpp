#include <cassert>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>

#include "../src/arduino/github_json.hpp"

class LimitedAllocator : public ArduinoJson::Allocator {
 public:
  void* allocate(size_t size) override {
    if (used + size > limit) return nullptr;
    void* pointer = std::malloc(size);
    if (pointer) { allocations[pointer] = size; used += size; }
    return pointer;
  }
  void deallocate(void* pointer) override {
    if (!pointer) return;
    used -= allocations.at(pointer);
    allocations.erase(pointer);
    std::free(pointer);
  }
  void* reallocate(void* pointer, size_t size) override {
    if (!pointer) return allocate(size);
    const auto oldSize = allocations.at(pointer);
    if (used - oldSize + size > limit) return nullptr;
    void* replacement = std::realloc(pointer, size);
    if (replacement) {
      allocations.erase(pointer);
      allocations[replacement] = size;
      used = used - oldSize + size;
    }
    return replacement;
  }
  static constexpr size_t limit = 16384;
  size_t used = 0;
  std::unordered_map<void*, size_t> allocations;
};

class FragmentedStream {
 public:
  explicit FragmentedStream(const std::string& input) : input_(input) {}
  int available() { return calls % 7 == 0 ? 0 : static_cast<int>(std::min<size_t>(73, input_.size() - offset_)); }
  size_t readBytes(char* destination, size_t size) {
    ++calls;
    size = std::min(size, input_.size() - offset_);
    std::memcpy(destination, input_.data() + offset_, size);
    offset_ += size;
    return size;
  }
  size_t calls = 0;
 private:
  const std::string& input_;
  size_t offset_ = 0;
};

int main() {
  // GitHub repository records carry large descriptions and nested metadata.
  // The response exceeds the allocator budget, but the fields we use fit easily.
  std::string repositories = "[";
  for (int i = 0; i < 10; ++i) {
    if (i) repositories += ',';
    repositories += "{\"full_name\":\"owner/repo-" + std::to_string(i) +
        "\",\"description\":\"" + std::string(40000, 'x') +
        "\",\"owner\":{\"login\":\"owner\",\"ignored\":[1,2,3]}}";
  }
  repositories += ']';
  LimitedAllocator allocator;
  JsonDocument document(&allocator);
  auto filter = githubJsonFilter(GitHubPayload::Repositories);
  std::istringstream stream(repositories);
  assert(!deserializeJson(document, stream, DeserializationOption::Filter(filter)));
  assert(githubJsonShapeValid(document, GitHubPayload::Repositories));
  assert(document.size() == 10);
  assert(document[9]["full_name"] == "owner/repo-9");
  assert(document[0].size() == 1);
  assert(allocator.used < LimitedAllocator::limit);
  FragmentedStream fragments(repositories);
  BufferedGitHubJsonStream<FragmentedStream> buffered(fragments);
  assert(!deserializeJson(document, buffered, DeserializationOption::Filter(filter)));
  assert(document[9]["full_name"] == "owner/repo-9");
  assert(buffered.received == repositories.size());
  assert(fragments.calls < repositories.size() / 10);
  document.clear();
  std::istringstream unfiltered(repositories);
  assert(deserializeJson(document, unfiltered) == DeserializationError::NoMemory);

  const char* runs = R"({"total_count":1,"workflow_runs":[{"id":12345678901,"workflow_id":42,"name":"CI","run_number":7,"head_branch":"main","event":"push","head_sha":"abc","status":"in_progress","conclusion":null,"run_started_at":"2026-10-24T10:00:00Z","created_at":"2026-10-24T09:59:00Z","updated_at":"2026-10-24T10:01:00Z","repository":{"ignored":true}}]})";
  filter = githubJsonFilter(GitHubPayload::Runs);
  assert(!deserializeJson(document, runs, DeserializationOption::Filter(filter)));
  assert(githubJsonShapeValid(document, GitHubPayload::Runs));
  assert(document["workflow_runs"][0]["id"].as<unsigned long long>() == 12345678901ULL);
  assert(document["workflow_runs"][0].size() == 12);

  const char* jobs = R"({"jobs":[{"id":99,"name":"build","runner_name":"runner","status":"completed","conclusion":"success","started_at":"start","completed_at":"end","labels":["ignored"],"steps":[{"name":"test","number":2,"status":"completed","conclusion":"success","started_at":"start","completed_at":"end","ignored":true}]}]})";
  filter = githubJsonFilter(GitHubPayload::Jobs);
  assert(!deserializeJson(document, jobs, DeserializationOption::Filter(filter)));
  assert(githubJsonShapeValid(document, GitHubPayload::Jobs));
  assert(document["jobs"][0].size() == 8);
  assert(document["jobs"][0]["steps"][0].size() == 6);
  assert(document["jobs"][0]["steps"][0]["number"] == 2);

  assert(!deserializeJson(document, "{\"message\":\"unexpected API object\"}",
                          DeserializationOption::Filter(filter)));
  assert(!githubJsonShapeValid(document, GitHubPayload::Jobs));
  assert(deserializeJson(document, "{\"jobs\":[{", DeserializationOption::Filter(filter)) ==
         DeserializationError::IncompleteInput);
  filter = githubJsonFilter(GitHubPayload::Repositories);
  assert(!deserializeJson(document, "[]", DeserializationOption::Filter(filter)));
  assert(githubJsonShapeValid(document, GitHubPayload::Repositories));
  std::cout << "GitHub JSON tests passed (400 KB stream, 16 KiB allocation limit)\n";
}
