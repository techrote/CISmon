#ifdef ARDUINO

#include "github_api.hpp"

#include <algorithm>
#include <esp_timer.h>
#include "cismon/transfer_budget.hpp"
#include "ui_telemetry.hpp"

namespace {
cismon::TransferBudget transferBudget;
void paceTransfer(std::size_t bytes) {
  const auto delayUs = transferBudget.reserve(bytes, esp_timer_get_time());
  vTaskDelay(pdMS_TO_TICKS((delayUs + 999) / 1000) + 1);
}
}

void GitHubApiClient::begin(const String& token) {
  token_ = token;
  // PoC transport: this avoids certificate-chain fragility across Arduino cores.
  // See SECURITY.md before using a token with anything beyond read-only repo scope.
  client_.setInsecure();
  requests_ = xQueueCreate(1, sizeof(Request*));
  if (requests_ && xTaskCreatePinnedToCore(worker, "cismon-http", 12288, this, 1, nullptr, 0) != pdPASS) {
    vQueueDelete(requests_);
    requests_ = nullptr;
  }
}

GitHubResponse GitHubApiClient::get(const String& path, GitHubPayload payload, const String& etag) {
  if (!requests_) return getBlocking(path, payload, etag);
  GitHubResponse response;
  Request request{path, payload, etag, &response, xSemaphoreCreateBinary()};
  if (!request.complete) { response.status = -1; return response; }
  Request* pointer = &request;
  xQueueSend(requests_, &pointer, portMAX_DELAY);
  while (xSemaphoreTake(request.complete, pdMS_TO_TICKS(10)) != pdTRUE) {
    if (serviceCallback_) serviceCallback_();
  }
  vSemaphoreDelete(request.complete);
  return response;
}

void GitHubApiClient::worker(void* context) {
  auto& self = *static_cast<GitHubApiClient*>(context);
  for (;;) {
    Request* request = nullptr;
    if (xQueueReceive(self.requests_, &request, portMAX_DELAY) != pdTRUE) continue;
    *request->response = self.getBlocking(request->path, request->payload, request->etag);
    // Safe GET retry for interrupted transfers through a constrained bridge.
    if (request->response->status < 0 || request->response->jsonError == "IncompleteInput" ||
        request->response->jsonError == "EmptyInput") {
      request->response->document.clear();
      vTaskDelay(pdMS_TO_TICKS(1000));
      *request->response = self.getBlocking(request->path, request->payload, request->etag);
    }
    xSemaphoreGive(request->complete);
  }
}

GitHubResponse GitHubApiClient::getBlocking(const String& path, GitHubPayload payload, const String& etag) {
  // Budget a generous allowance for request headers/TLS as well as body bytes.
  paceTransfer(8192);
  const auto started = millis();
  GitHubResponse response;
  HTTPClient http;
  // A raw HTTP stream must not contain HTTP/1.1 chunk framing.
  http.useHTTP10(true);
  const String url = path.startsWith("http") ? path : "https://api.github.com" + path;
  if (!http.begin(client_, url)) {
    response.status = -1;
    return response;
  }

  const char* headers[] = {"ETag", "X-RateLimit-Remaining", "X-RateLimit-Reset"};
  http.collectHeaders(headers, 3);
  http.setTimeout(12000);
  http.addHeader("Accept", "application/vnd.github+json");
  http.addHeader("X-GitHub-Api-Version", "2022-11-28");
  http.addHeader("User-Agent", "CISmon-ESP32-PoC");
  http.addHeader("Authorization", "Bearer " + token_);
  if (etag.length()) http.addHeader("If-None-Match", etag);

  response.status = http.GET();
  response.etag = http.header("ETag");
  if (http.header("X-RateLimit-Remaining").length())
    response.rateRemaining = http.header("X-RateLimit-Remaining").toInt();
  response.rateResetEpoch = strtoull(http.header("X-RateLimit-Reset").c_str(), nullptr, 10);
  std::size_t received = 0;
  if (response.ok()) {
    const auto filter = githubJsonFilter(payload);
    auto& stream = http.getStream();
    // WiFiClient's timeout is in seconds and hides Stream's millisecond timeout.
    // Set the Stream timeout used by ArduinoJson explicitly (including TLS gaps).
    static_cast<Stream&>(stream).setTimeout(12000);
    BufferedGitHubJsonStream<Stream> buffered(stream, paceTransfer);
    const auto error = deserializeJson(response.document, buffered,
                                      DeserializationOption::Filter(filter));
    received = buffered.received;
    if (error) response.jsonError = error.c_str();
    else if (!githubJsonShapeValid(response.document, payload)) response.jsonError = "unexpected shape";
    if (response.jsonError.length()) response.document.clear();
  }
  // Only transport/parse diagnostics: never log credentials or response bodies.
  Serial.printf("GitHub: HTTP %d, bytes=%u/%d, heap=%u, largest=%u, JSON=%s\n",
                response.status, static_cast<unsigned>(received), http.getSize(), ESP.getFreeHeap(), ESP.getMaxAllocHeap(),
                response.jsonError.length() ? response.jsonError.c_str() : "ok");
  char line[40];
  snprintf(line, sizeof(line), "%s %d %uK %lums %s",
           payload == GitHubPayload::Repositories ? "REPO" : payload == GitHubPayload::Runs ? "RUNS" : "JOBS",
           response.status, static_cast<unsigned>((received + 512) / 1024), millis() - started,
           response.jsonError.length() ? response.jsonError.c_str() : "ok");
  recordUiTelemetry(line, received, true, response.status < 0 || response.status >= 400 || response.jsonError.length());
  http.end();
  return response;
}

#endif
