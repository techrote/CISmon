#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#include <cstddef>
#include <cstdint>

struct UiTelemetry {
  char lines[8][40] = {};
  unsigned head = 0, count = 0, requests = 0, errors = 0;
  std::uint64_t bytes = 0;
};
void recordUiTelemetry(const char* text, std::size_t bytes = 0, bool request = false, bool error = false);
UiTelemetry uiTelemetrySnapshot();
#endif
