#pragma once

#ifdef ARDUINO

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "github_json.hpp"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

struct GitHubResponse {
  int status = 0;
  JsonDocument document;
  String jsonError;
  String etag;
  int rateRemaining = -1;
  std::uint64_t rateResetEpoch = 0;

  bool ok() const { return status >= 200 && status < 300; }
  bool notModified() const { return status == 304; }
};

class GitHubApiClient {
 public:
  void begin(const String& token);
  void setServiceCallback(void (*callback)()) { serviceCallback_ = callback; }
  GitHubResponse get(const String& path, GitHubPayload payload, const String& etag = String());

 private:
  struct Request {
    String path;
    GitHubPayload payload;
    String etag;
    GitHubResponse* response;
    SemaphoreHandle_t complete;
  };
  static void worker(void* context);
  GitHubResponse getBlocking(const String& path, GitHubPayload payload, const String& etag);
  QueueHandle_t requests_ = nullptr;
  void (*serviceCallback_)() = nullptr;
  String token_;
  WiFiClientSecure client_;
};

#endif
