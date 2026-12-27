#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace cismon {
// A shared virtual clock prevents catch-up bursts after an idle connection.
class TransferBudget {
 public:
  explicit TransferBudget(std::uint64_t bytesPerSecond = 32768)
      : bytesPerSecond_(bytesPerSecond ? bytesPerSecond : 1) {}
  std::uint64_t reserve(std::size_t bytes, std::uint64_t nowUs) {
    nextUs_ = std::max(nextUs_, nowUs) +
              (bytes * 1000000ULL + bytesPerSecond_ - 1) / bytesPerSecond_;
    return nextUs_ - nowUs;
  }
 private:
  std::uint64_t bytesPerSecond_;
  std::uint64_t nextUs_ = 0;
};
}
