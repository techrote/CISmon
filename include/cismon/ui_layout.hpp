#pragma once

#include <algorithm>
#include <cstddef>

namespace cismon {
struct UiGrid {
  static constexpr int width = 240, height = 320, header = 0, footer = 298;
  int columns = 3, rows = 4, logLines = 6;
  int topInset = 0;
  int contentHeight() const { return footer - header - logLines * 10 - topInset; }
  int capacity() const { return columns * rows; }
  int x(int column) const { return column * width / columns; }
  int y(int row) const { return header + topInset + row * contentHeight() / rows; }
  int hit(int px, int py) const {
    if (px < 0 || px >= width || py < header + topInset || py >= header + topInset + contentHeight()) return -1;
    return (((py - header - topInset + 1) * rows - 1) / contentHeight()) * columns + px * columns / width;
  }
};
inline std::size_t pageDestination(std::size_t page, std::size_t count, int delta) {
  if (!count) return 0;
  return delta < 0 ? (page + count - 1) % count : (page + 1) % count;
}
}
