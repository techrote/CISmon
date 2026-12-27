#ifdef ARDUINO
#include "ui_telemetry.hpp"
namespace {
portMUX_TYPE telemetryLock = portMUX_INITIALIZER_UNLOCKED;
UiTelemetry telemetry;
}
void recordUiTelemetry(const char* text, std::size_t bytes, bool request, bool error) {
  portENTER_CRITICAL(&telemetryLock);
  snprintf(telemetry.lines[telemetry.head], sizeof(telemetry.lines[0]), "%s", text);
  telemetry.head = (telemetry.head + 1) % 8;
  telemetry.count = std::min(8U, telemetry.count + 1);
  telemetry.bytes += bytes;
  telemetry.requests += request;
  telemetry.errors += error;
  portEXIT_CRITICAL(&telemetryLock);
}
UiTelemetry uiTelemetrySnapshot() {
  portENTER_CRITICAL(&telemetryLock);
  auto copy = telemetry;
  portEXIT_CRITICAL(&telemetryLock);
  return copy;
}
#endif
