#pragma once
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace cismon {
struct UiSlotEntry { std::uint64_t key; int item; int lane; };
class UiSlots {
 public:
  static constexpr int maxLanes = 6, slotsPerLane = 64;
  void clear() {
    std::fill(keys_, keys_ + maxLanes * slotsPerLane, 0);
    std::fill(items_, items_ + maxLanes * slotsPerLane, -1);
  }
  UiSlots() { clear(); }
  void update(const UiSlotEntry* entries, std::size_t count, int lanes, bool stable) {
    lanes = std::min(maxLanes, lanes);
    if (!stable) clear();
    for (int lane = 0; lane < maxLanes; ++lane) {
      for (int slot = 0; slot < slotsPerLane; ++slot) {
        const int index = lane * slotsPerLane + slot;
        items_[index] = -1;
        if (lane >= lanes) { keys_[index] = 0; continue; }
        for (std::size_t i = 0; i < count; ++i)
          if (entries[i].lane == lane && entries[i].key == keys_[index] && keys_[index]) {
            items_[index] = entries[i].item; break;
          }
        if (items_[index] < 0) keys_[index] = 0;
      }
    }
    for (std::size_t i = 0; i < count; ++i) {
      const auto& entry = entries[i];
      if (!entry.key || entry.lane < 0 || entry.lane >= lanes) continue;
      const int base = entry.lane * slotsPerLane;
      bool found = false;
      for (int slot = 0; slot < slotsPerLane; ++slot)
        if (keys_[base + slot] == entry.key) { found = true; break; }
      if (found) continue;
      for (int slot = 0; slot < slotsPerLane; ++slot)
        if (!keys_[base + slot]) {
          keys_[base + slot] = entry.key; items_[base + slot] = entry.item; break;
        }
    }
  }
  int item(int lane, int ordinal) const {
    if (lane < 0 || lane >= maxLanes || ordinal < 0 || ordinal >= slotsPerLane) return -1;
    return items_[lane * slotsPerLane + ordinal];
  }
  int pages(int lanes, int capacityPerLane) const {
    int extent = 0;
    for (int lane = 0; lane < lanes; ++lane)
      for (int slot = 0; slot < slotsPerLane; ++slot)
        if (item(lane, slot) >= 0) extent = std::max(extent, slot + 1);
    return std::max(1, (extent + capacityPerLane - 1) / capacityPerLane);
  }
 private:
  std::uint64_t keys_[maxLanes * slotsPerLane];
  std::int16_t items_[maxLanes * slotsPerLane];
};
inline std::uint64_t uiJobKey(std::uint64_t runId, std::uint64_t jobId) {
  auto key = runId ^ (jobId + 0x9e3779b97f4a7c15ULL + (runId << 6) + (runId >> 2));
  return key ? key : 1;
}
}
