#ifdef ARDUINO

#include "cyd_display.hpp"

#include <algorithm>

#ifndef CISMON_TOUCH_MIN_X
#define CISMON_TOUCH_MIN_X 200
#endif
#ifndef CISMON_TOUCH_MAX_X
#define CISMON_TOUCH_MAX_X 3900
#endif
#ifndef CISMON_TOUCH_MIN_Y
#define CISMON_TOUCH_MIN_Y 200
#endif
#ifndef CISMON_TOUCH_MAX_Y
#define CISMON_TOUCH_MAX_Y 3900
#endif

namespace {
constexpr int kBacklightPin = 21;
constexpr int kLedRed = 4;
constexpr int kLedGreen = 16;
constexpr int kLedBlue = 17;
constexpr int kTouchCs = 33;
constexpr int kTouchMosi = 32;
constexpr int kTouchMiso = 39;
constexpr int kTouchClk = 25;
constexpr int kScreenWidth = 240;
constexpr int kScreenHeight = 320;
constexpr uint16_t rgb565(unsigned r, unsigned g, unsigned b) {
  return ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3);
}
// A 16-colour ember palette halves the framebuffer RAM needed alongside TLS.
constexpr uint16_t kPalette[] = {
  0, rgb565(255,224,192), rgb565(160,128,96), rgb565(255,192,64),
  rgb565(255,96,0), rgb565(224,64,0), rgb565(64,32,0), rgb565(32,0,0),
  rgb565(192,160,96), rgb565(48,24,0), rgb565(32,16,0), rgb565(16,0,0),
  rgb565(160,48,0), rgb565(192,64,0), rgb565(224,128,32), rgb565(255,224,96)
};
constexpr uint16_t kCream = 1, kMuted = 2, kGold = 3, kFlame = 4;
constexpr uint16_t kEmber = 5, kDivider = 6, kErrorBackground = 7, kSoftGold = 8;
constexpr int kFrameRowBytes = kScreenWidth / 2;


}

CydDisplay::CydDisplay()
    : frame_(&tft_), touchSpi_(VSPI), touch_(kTouchCs) {}

void CydDisplay::begin() {
  pinMode(kBacklightPin, OUTPUT);
  digitalWrite(kBacklightPin, HIGH);
  pinMode(kLedRed, OUTPUT);
  pinMode(kLedGreen, OUTPUT);
  pinMode(kLedBlue, OUTPUT);
  rgb(false, false, false);

  tft_.init();
  tft_.setRotation(0);
  tft_.fillScreen(TFT_BLACK);
  // Indexed colour keeps the entire flicker-free frame within 37.5 KiB.
  frame_.setColorDepth(4);
  frameReady_ = frame_.createSprite(kScreenWidth, kScreenHeight) != nullptr;
  frame_.createPalette(kPalette, 16);
  if (!frameReady_) {
    tft_.setTextColor(kPalette[kCream], TFT_BLACK);
    tft_.drawString("Display buffer allocation failed", 5, 5, 2);
    Serial.println("CISmon: display buffer allocation failed");
  }
  frame_.setTextWrap(false);
  loadSettings();

  touchSpi_.begin(kTouchClk, kTouchMiso, kTouchMosi, kTouchCs);
  touch_.begin(touchSpi_);
  touch_.setRotation(0);
}

void CydDisplay::present() {
  const auto* pixels = static_cast<const std::uint8_t*>(frame_.getPointer());
  int dirtyStart = -1;
  for (int y = 0; y < kScreenHeight; ++y) {
    // Hash the rendered pixels so an idle dashboard performs no SPI writes.
    std::uint32_t hash = 2166136261U;
    for (int x = 0; x < kFrameRowBytes; ++x) {
      hash = (hash ^ pixels[y * kFrameRowBytes + x]) * 16777619U;
    }
    const bool changed = !presented_ || hash != rowHashes_[y];
    rowHashes_[y] = hash;
    if (changed && dirtyStart < 0) dirtyStart = y;
    if (!changed && dirtyStart >= 0) {
      frame_.pushSprite(0, dirtyStart, 0, dirtyStart, kScreenWidth, y - dirtyStart);
      dirtyStart = -1;
    }
  }
  if (dirtyStart >= 0) {
    frame_.pushSprite(0, dirtyStart, 0, dirtyStart, kScreenWidth, kScreenHeight - dirtyStart);
  }
  presented_ = true;
}

void CydDisplay::rgb(bool red, bool green, bool blue) {
  // Common ESP32-2432S028R CYD RGB LED is active-low.
  digitalWrite(kLedRed, red ? LOW : HIGH);
  digitalWrite(kLedGreen, green ? LOW : HIGH);
  digitalWrite(kLedBlue, blue ? LOW : HIGH);
}

void CydDisplay::setBeacon(bool actionRequired, bool suspiciousOrQueued, bool running) {
  if (actionRequired) rgb(true, false, false);
  else if (suspiciousOrQueued) rgb(true, true, false);
  else if (running) rgb(false, false, true);
  else rgb(false, true, false);
}

void CydDisplay::showBoot(const String& line1, const String& line2) {
  if (!frameReady_) return;
  frame_.fillScreen(TFT_BLACK);
  header("CISmon");
  text(line1, 2, 32, kGold);
  for (unsigned offset = 0; offset < line2.length(); offset += 39)
    text(line2.substring(offset, offset + 39), 2, 48 + (offset / 39) * 10, kMuted);
  present();
}

String CydDisplay::duration(std::uint64_t ms) {
  const auto totalSeconds = ms / 1000ULL;
  const auto hours = totalSeconds / 3600ULL;
  const auto minutes = (totalSeconds / 60ULL) % 60ULL;
  const auto seconds = totalSeconds % 60ULL;
  char out[20];
  if (hours) snprintf(out, sizeof(out), "%lluh%02llum",
                      static_cast<unsigned long long>(hours),
                      static_cast<unsigned long long>(minutes));
  else if (minutes) snprintf(out, sizeof(out), "%llum%02llus",
                             static_cast<unsigned long long>(minutes),
                             static_cast<unsigned long long>(seconds));
  else snprintf(out, sizeof(out), "%llus", static_cast<unsigned long long>(seconds));
  return String(out);
}

String CydDisplay::shortRepo(const std::string& repository) {
  const auto slash = repository.find('/');
  return String((slash == std::string::npos ? repository : repository.substr(slash + 1)).c_str());
}

String CydDisplay::clip(const String& value, std::size_t chars) {
  return value.substring(0, chars);
}

uint16_t CydDisplay::attentionColor(cismon::AttentionLevel level) {
  switch (level) {
    case cismon::AttentionLevel::ActionRequired: return kEmber;
    case cismon::AttentionLevel::Suspicious: return kFlame;
    case cismon::AttentionLevel::Interesting: return kGold;
    default: return kSoftGold;
  }
}

char CydDisplay::stateGlyph(cismon::RunState state, cismon::Conclusion conclusion) {
  if (state == cismon::RunState::InProgress) return '>';
  if (state == cismon::RunState::Queued) return 'Q';
  if (conclusion == cismon::Conclusion::Success) return '+';
  if (cismon::needsAttention(conclusion)) return 'X';
  if (conclusion == cismon::Conclusion::Cancelled) return '-';
  return '?';
}


#endif
