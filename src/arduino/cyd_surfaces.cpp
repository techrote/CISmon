#ifdef ARDUINO
#include "cyd_display.hpp"
#include "micro_font.hpp"
#include "ui_telemetry.hpp"
#include <Preferences.h>
#include <WiFi.h>
#include <LittleFS.h>
#include <algorithm>
#include <cstring>

namespace {
constexpr int kHeader = cismon::UiGrid::header, kFooter = cismon::UiGrid::footer;
constexpr uint16_t kCream = 1, kMuted = 2, kGold = 3, kFlame = 4, kEmber = 5, kDivider = 6;
const char* const kSurfaceNames[] = {"Tiles", "Terminal", "Polygon pile", "Walkers"};
const char* const kThemeNames[] = {"Ember", "Gold", "Moss", "Ice"};
const char* const kKeys[] = {
  "abcdefghijklmnopqrstuvwxyz0123456789 _-.",
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/:-_",
  "^$.*+?[](){}|\\dDsSwW0123456789 /:_-=!@#%"
};
String searchable(const cismon::DashboardItem& item) {
  String result = String(cismon::toString(item.state)) + " " + cismon::toString(item.conclusion) +
      " " + item.repository.c_str() + " " + item.workflow.c_str() + " " + item.stage.c_str();
  return result.substring(0, 191);
}
}

cismon::UiGrid CydDisplay::grid() const {
  return {settings_.columns, settings_.rows, settings_.logLines,
          settings_.surface == 0 && settings_.laneMode == 1 ? 10 : 0};
}
unsigned CydDisplay::refreshIntervalMs() const {
  return settings_.surface >= 2 && !menu_ && !paletteOpen_ && !laneMenu_ && !walkerLegend_ && editing_ < 0 ? 80 : 1000;
}
int CydDisplay::pageCapacity() const {
  if (settings_.surface == 1) return grid().contentHeight() / (settings_.terminalStages ? 20 : 10);
  return settings_.surface >= 2 ? std::min(18, grid().capacity()) : grid().capacity();
}
void CydDisplay::loadSettings() {
  Preferences preferences;
  if (preferences.begin("cismon-ui", true)) {
    const auto length = preferences.getBytesLength("settings");
    if (length == sizeof(UiSettings)) {
      UiSettings loaded;
      preferences.getBytes("settings", &loaded, sizeof(loaded));
      if (loaded.version == 2) settings_ = loaded;
    } else if (length == offsetof(UiSettings, rotated)) {
      preferences.getBytes("settings", &settings_, length);
    } else if (length == offsetof(UiSettings, stableTiles)) {
      // Preserve v1 layout/filter rules; use the requested 5x7 default on upgrade.
      preferences.getBytes("settings", &settings_, length);
      settings_.version = 2;
      settings_.font = 0;
    }
    if (settings_.surface > 3 || settings_.theme > 3 || settings_.columns < 2 || settings_.columns > 4 ||
        settings_.rows < 4 || settings_.rows > 6 || settings_.logLines > 6 || settings_.font > 1 ||
        settings_.filter > 2 || settings_.sort > 2 || settings_.telemetry > 1 || settings_.laneMode > 2)
      settings_ = UiSettings{};
    activeLut_ = cismon::factoryPalette(settings_.theme);
    if (settings_.customPalette && preferences.getBytesLength("active-lut") == sizeof(activeLut_))
      preferences.getBytes("active-lut", activeLut_.data(), sizeof(activeLut_));
    if (preferences.getBytesLength("lut-bank") == sizeof(lutBank_)) {
      preferences.getBytes("lut-bank", &lutBank_, sizeof(lutBank_));
      if (lutBank_.version != 1) lutBank_ = UiLutBank{};
    }
    preferences.end();
  }
  settings_.include[63] = settings_.exclude[63] = settings_.highlight[63] = 0;
  for (auto& lane : settings_.lanes) { lane.pattern[47] = 0; if (lane.kind > 3) lane.kind = 0; }
  settings_.rotated = !!settings_.rotated; settings_.terminalStages = !!settings_.terminalStages;
  tft_.setRotation(settings_.rotated ? 2 : 0);
  compileRules();
  applyTheme();
}
void CydDisplay::saveSettings() {
  Preferences preferences;
  if (preferences.begin("cismon-ui", false)) {
    preferences.putBytes("settings", &settings_, sizeof(settings_));
    if (settings_.customPalette) preferences.putBytes("active-lut", activeLut_.data(), sizeof(activeLut_));
    preferences.end();
  }
}
void CydDisplay::compileRules() {
  const char* patterns[] = {settings_.include, settings_.exclude, settings_.highlight};
  for (int i = 0; i < 3; ++i) {
    if (ruleValid_[i]) regfree(&rules_[i]);
    ruleValid_[i] = false;
    if (*patterns[i]) ruleValid_[i] = regcomp(&rules_[i], patterns[i], REG_EXTENDED | REG_ICASE) == 0;
  }
}
void CydDisplay::applyTheme() {
  if (frameReady_) frame_.createPalette(activeLut_.data(), 16);
  presented_ = false;
}
void CydDisplay::text(const String& value, int x, int y, uint16_t color, int maxChars) {
  if (!settings_.font) {
    frame_.setTextColor(color);
    frame_.drawString(value.substring(0, maxChars), x, y, 1);
    return;
  }
  for (int i = 0; i < static_cast<int>(value.length()) && i < maxChars; ++i) {
    const unsigned char c = value[i] >= 32 && value[i] <= 126 ? value[i] : '?';
    for (int row = 0; row < 10; ++row) {
      const auto bits = pgm_read_byte(&kMicroFont[c - 32][row]);
      for (int col = 0; col < 5; ++col)
        if (bits & (1 << (4 - col))) frame_.drawPixel(x + i * 6 + col, y + row, color);
    }
  }
}
void CydDisplay::header(const String& title, const String& summary) {
  text(title, 1, 1, kGold, summary.length() ? 24 : 39);
  text(summary, 239 - summary.length() * 6, 1, kMuted);
}
void CydDisplay::footer(bool detailMode, bool ackAvailable) {
  const auto page = menu_ ? menuPage_ : detailMode ? detailPage_ : page_;
  const auto count = menu_ ? (ruleMenu_ ? 1U : 3U) : detailMode ? detailPageCount_ : pageCount_;
  const String labels[] = {
    "<" + String(cismon::pageDestination(page, count, -1) + 1),
    detailMode ? "HOME" : "VIEW", "INK", ackAvailable && detailMode ? "ACK" : "MENU",
    String(cismon::pageDestination(page, count, 1) + 1) + ">"
  };
  frame_.fillRect(0, kFooter, 240, 22, 0);
  for (int i = 0; i < 5; ++i) {
    frame_.drawRect(i * 48, kFooter, 48, 22, kDivider);
    text(labels[i], i * 48 + (48 - labels[i].length() * 6) / 2, kFooter + 6, kGold);
  }
}
void CydDisplay::telemetry(const String& lastError, int lines) {
  if (lines < 0) lines = settings_.logLines;
  if (!lines) return;
  const auto snapshot = uiTelemetrySnapshot();
  const int top = kFooter - lines * 10;
  frame_.fillRect(0, top, 240, lines * 10, 0);
  frame_.drawFastHLine(0, top, 240, kDivider);
  char stats[40];
  snprintf(stats, sizeof(stats), "UP %lus H%uK R%d CAP32KiB/s", millis() / 1000,
           ESP.getFreeHeap() / 1024, WiFi.RSSI());
  text(stats, 1, top + 1, kMuted);
  for (int row = 1; row < lines; ++row) {
    if (row == lines - 1 && lastError.length()) {
      text(lastError, 1, top + row * 10, kEmber);
    } else if (settings_.telemetry == 1 && row == 1) {
      snprintf(stats, sizeof(stats), "HTTP %u ERR %u RX %lluK", snapshot.requests, snapshot.errors,
               static_cast<unsigned long long>(snapshot.bytes / 1024));
      text(stats, 1, top + row * 10, kGold);
    } else if (row >= lines - static_cast<int>(std::min<unsigned>(snapshot.count, lines - 1))) {
      const auto index = (snapshot.head + 8 - (lines - row)) % 8;
      text(snapshot.lines[index], 1, top + row * 10, kMuted);
    }
  }
}
void CydDisplay::orderItems(const std::vector<cismon::DashboardItem>& items) {
  orderedCount_ = 0;
  for (std::size_t i = 0; i < items.size() && i < 64; ++i) {
    const auto& item = items[i];
    if (settings_.filter == 1 && item.state != cismon::RunState::InProgress && item.state != cismon::RunState::Queued) continue;
    if (settings_.filter == 2 && item.attention == cismon::AttentionLevel::Normal) continue;
    if (settings_.surface == 1) {
      const auto line = searchable(item);
      if (ruleValid_[0] && regexec(&rules_[0], line.c_str(), 0, nullptr, 0)) continue;
      if (ruleValid_[1] && !regexec(&rules_[1], line.c_str(), 0, nullptr, 0)) continue;
    }
    ordered_[orderedCount_++] = i;
  }
  if (settings_.sort) std::sort(ordered_, ordered_ + orderedCount_, [&](uint8_t a, uint8_t b) {
    if (settings_.sort == 1) return items[a].repository < items[b].repository;
    return items[a].elapsedMs > items[b].elapsedMs;
  });
}
void CydDisplay::drawTiles(const std::vector<cismon::DashboardItem>& items) {
  const auto layout = grid();
  for (int cell = 0; cell < layout.capacity(); ++cell) {
    const int index = tileItem(cell);
    if (index < 0 || index >= static_cast<int>(items.size())) continue;
    const auto& item = items[index];
    const int col = cell % layout.columns, row = cell / layout.columns;
    const int x = layout.x(col), y = layout.y(row) + (settings_.laneMode == 2 ? 10 : 0);
    const int right = layout.x(col + 1), bottom = layout.y(row + 1);
    const int chars = (right - x - 3) / 6;
    const auto color = attentionColor(item.attention);
    frame_.drawRect(x, y, right - x, bottom - y, kDivider);
    frame_.drawFastVLine(x, y + 1, bottom - y - 2, color);
    if (bottom - y < 32) {
      if (!settings_.font) text(clip(shortRepo(item.repository), chars), x + 2, y + 1, kGold, chars);
      text(clip(String(item.workflow.c_str()), chars), x + 2, y + (settings_.font ? 1 : 9), kCream, chars);
      text(String(stateGlyph(item.state, item.conclusion)) + " " + duration(item.elapsedMs),
           x + 2, bottom - (settings_.font ? 11 : 9), color, chars);
      continue;
    }
    text(clip(shortRepo(item.repository), chars), x + 2, y + 1, kGold, chars);
    const String job(item.workflow.c_str());
    text(bottom - y >= 52 ? job.substring(0, chars) : clip(job, chars), x + 2, y + 11, kCream, chars);
    if (bottom - y >= 52) {
      if (job.length() > static_cast<unsigned>(chars))
        text(clip(job.substring(chars), chars), x + 2, y + 21, kCream, chars);
      text(clip(String(item.stage.c_str()), chars), x + 2, y + 31, kMuted, chars);
    } else if (bottom - y >= 42) text(clip(String(item.stage.c_str()), chars), x + 2, y + 21, kMuted, chars);
    text(String(stateGlyph(item.state, item.conclusion)) + " " + duration(item.elapsedMs),
         x + 2, bottom - 11, color, chars);
  }
  if (settings_.laneMode == 1) {
    for (int lane = 0; lane < layout.columns; ++lane) {
      frame_.fillRect(layout.x(lane), kHeader, layout.x(lane + 1) - layout.x(lane), 10, 9);
      text(laneLabel(lane), layout.x(lane) + 1, kHeader + 1, 3, (layout.x(lane + 1) - layout.x(lane) - 2) / 6);
    }
  } else if (settings_.laneMode == 2) {
    for (int lane = 0; lane < layout.rows; ++lane) {
      frame_.fillRect(0, layout.y(lane), 240, 10, 9);
      text(laneLabel(lane), 1, layout.y(lane) + 1, 3);
    }
  }
}
void CydDisplay::drawTerminal(const std::vector<cismon::DashboardItem>& items) {
  const int count = pageCapacity();
  for (int row = 0; row < count; ++row) {
    const auto index = page_ * count + row;
    if (index >= orderedCount_) break;
    const auto& item = items[ordered_[index]];
    const String label = String(stateGlyph(item.state, item.conclusion)) + " " +
        clip(shortRepo(item.repository), 10) + "/" + clip(String(item.workflow.c_str()), 17);
    const int y = kHeader + row * (settings_.terminalStages ? 20 : 10);
    if (settings_.terminalStages) text("  " + String(item.stage.empty() ? cismon::toString(item.state) : item.stage.c_str()), 1, y + 10, kMuted);
    text(label, 1, y, kCream, 31);
    text(duration(item.elapsedMs), 239 - duration(item.elapsedMs).length() * 6, y, kMuted);
    text(String(stateGlyph(item.state, item.conclusion)), 1, y, attentionColor(item.attention), 1);
    if (ruleValid_[2]) {
      regmatch_t match;
      if (!regexec(&rules_[2], label.c_str(), 1, &match, 0) && match.rm_so >= 0 && match.rm_so < 31) {
        text(label.substring(match.rm_so, std::min<int>(31, match.rm_eo)),
             1 + match.rm_so * 6, y, kGold, 31 - match.rm_so);
      }
    }
  }
}

void CydDisplay::drawPlay(const std::vector<cismon::DashboardItem>& items) {
  const auto now = static_cast<std::uint64_t>(millis());
  const float dt = lastAnimationMs_ ? std::min(.08f, (now - lastAnimationMs_) / 1000.f) : .04f;
  lastAnimationMs_ = now;
  const auto count = std::min<std::size_t>(pageCapacity(), orderedCount_ - std::min(orderedCount_, page_ * pageCapacity()));
  const int height = grid().contentHeight();
  for (std::size_t i = 0; i < count; ++i) {
    const auto& item = items[ordered_[page_ * pageCapacity() + i]];
    const auto key = item.jobId ? item.jobId : item.runId ^ (1ULL << 63);
    auto& body = bodies_[i];
    if (animationReset_ || body.key != key) {
      body = {};
      body.key = key;
      body.radius = 27;
      body.sides = 8;
      body.x = settings_.surface == 3 ? 22 + (i / 6) * 72 + (key % 9) : 20 + (i % 6) * 39;
      body.y = 20 + (i / 6) * 38;
      body.vx = static_cast<int>(key % 21) - 10;
      body.spin = (static_cast<int>(key % 11) - 5) * .12f;
    }
  }
  animationReset_ = false;
  if (settings_.surface == 2) {
    cismon::stepJobPile(bodies_, count, dt * .5f, 240, height);
    cismon::stepJobPile(bodies_, count, dt * .5f, 240, height);
    for (std::size_t i = 0; i < count; ++i) {
      const auto& item = items[ordered_[page_ * pageCapacity() + i]];
      const auto& body = bodies_[i];
      const auto color = attentionColor(item.attention);
      for (int edge = 0; edge < body.sides; ++edge) {
        const auto a = cismon::bodyVertex(body, edge), b = cismon::bodyVertex(body, (edge + 1) % body.sides);
        frame_.fillTriangle(body.x, kHeader + body.y, a.x, kHeader + a.y, b.x, kHeader + b.y, color == kEmber ? 7 : 9);
        frame_.drawLine(a.x, kHeader + a.y, b.x, kHeader + b.y, color);
      }
      text(clip(String(item.workflow.c_str()), 6), body.x - 18, kHeader + body.y - 4, kCream, 6);
    }
    text("tap a polygon for its job", 2, kHeader + 1, kMuted);
  } else {
    const int lanes = 6;
    for (int lane = 0; lane < lanes; ++lane) {
      const int floor = kHeader + (lane + 1) * height / lanes - 2;
      frame_.drawFastHLine(0, floor, 240, kDivider);
      frame_.drawFastVLine(233, floor - 14, 14, kGold);
      frame_.fillTriangle(233, floor - 14, 239, floor - 11, 233, floor - 8, kGold);
    }
    for (std::size_t i = 0; i < count; ++i) {
      const auto& item = items[ordered_[page_ * pageCapacity() + i]];
      auto& body = bodies_[i];
      const int floor = kHeader + (i % lanes + 1) * height / lanes - 2;
      const bool running = item.state == cismon::RunState::InProgress;
      const bool success = item.conclusion == cismon::Conclusion::Success;
      if (running) {
        const int direction = body.vx < 0 ? -1 : 1;
        body.x += direction * (18 + body.key % 7) * dt;
        if (body.x < 12) { body.x = 12; body.vx = 1; }
        if (body.x > 219) { body.x = 219; body.vx = -1; }
      } else if (success) body.x = std::min(219.f, body.x + 15 * dt);
      const int x = body.x;
      drawCreature(x, floor, item.state, item.conclusion, now, success || body.vx >= 0 ? 1 : -1);
      text(clip(String(item.workflow.c_str()), 9), std::max(0, std::min(186, x - 24)), floor - 34, kMuted, 9);
      body.y = floor - kHeader - 7;
      body.radius = 16;
    }
  }
}

void CydDisplay::drawDashboard(const std::vector<cismon::DashboardItem>& items,
                               std::size_t repositoryCount, int rateRemaining, const String& lastError) {
  if (!frameReady_) return;
  const auto renderStart = micros();
  if (paletteOpen_) { drawPalette(); present(); return; }
  if (walkerLegend_) { drawWalkerLegend(); present(); return; }
  if (editing_ >= 0) { drawEditor(); present(); return; }
  if (laneMenu_) { drawLaneMenu(); present(); return; }
  if (menu_) { drawMenu(); present(); return; }
  orderItems(items);
  if (settings_.surface == 0) arrangeTiles(items);
  const auto count = settings_.surface == 0 ? pageCount_ : std::max<std::size_t>(1, (orderedCount_ + pageCapacity() - 1) / pageCapacity());
  if (count != pageCount_) animationReset_ = true;
  pageCount_ = count;
  page_ = std::min(page_, count - 1);
  frame_.fillScreen(0);
  if (settings_.surface == 0) drawTiles(items);
  else if (settings_.surface == 1) drawTerminal(items);
  else drawPlay(items);

  if (!orderedCount_) {
    text(repositoryCount ? "No jobs match this view" : "Discovering repositories...", 3, 54, kGold);
    text("VIEW changes surface; MENU sets filters", 3, 70, kMuted);
  }
  telemetry(lastError.length() ? lastError : settings_.surface == 0 && unmatchedLanes_ ?
      String(unmatchedLanes_) + " jobs have no matching lane" : String());
  if (lastError.length() && !settings_.logLines) text(clip(lastError, 39), 1, kFooter - 10, kEmber);
  footer(false);
  (void)rateRemaining;
  present();
  renderUs_ = micros() - renderStart; renderMaxUs_ = std::max(renderMaxUs_, renderUs_);
}

void CydDisplay::drawDetail(const cismon::TrackedRun& tracked, const cismon::RuntimeAnalyzer& analyzer,
                            std::uint64_t nowEpoch, std::uint64_t jobId) {
  if (!frameReady_) return;
  if (paletteOpen_) { drawPalette(); present(); return; }
  if (walkerLegend_) { drawWalkerLegend(); present(); return; }
  if (editing_ >= 0) { drawEditor(); present(); return; }
  if (laneMenu_) { drawLaneMenu(); present(); return; }
  if (menu_) { drawMenu(); present(); return; }
  const auto& run = tracked.snapshot;
  frame_.fillScreen(0);
  header("< " + clip(shortRepo(run.repository), 23));
  text(clip(String(run.workflowName.c_str()), 39), 1, 17, kCream);
  const auto analysis = analyzer.analyzeRun(run, nowEpoch);
  text(String(stateGlyph(run.state, run.conclusion)) + " " + duration(analysis.elapsedMs), 1, 29,
       attentionColor(analysis.attention));
  std::size_t line = 0;
  constexpr int perPage = 23;
  const auto first = detailPage_ * perPage;
  const auto drawLine = [&](const String& label, uint16_t color, std::size_t index) {
    if (index >= first && index < first + perPage) text(clip(label, 39), 1, 44 + (index - first) * 10, color);
  };
  for (const auto& job : run.jobs) {
    if (jobId && job.id != jobId) continue;
    const auto ja = analyzer.analyzeJob(run, job, nowEpoch);
    drawLine(String(stateGlyph(job.state, job.conclusion)) + " " + String(job.name.c_str()) + " " + duration(ja.elapsedMs),
             attentionColor(ja.attention), line++);
    for (const auto& step : job.steps)
      drawLine(" " + String(stateGlyph(step.state, step.conclusion)) + " " + String(step.name.c_str()),
               step.state == cismon::RunState::InProgress ? kGold : kMuted, line++);
  }
  if (!line) drawLine("Loading job details...", kMuted, line++);
  detailPageCount_ = std::max<std::size_t>(1, (line + perPage - 1) / perPage);
  detailPage_ = std::min(detailPage_, detailPageCount_ - 1);
  telemetry("", 2);
  footer(true, cismon::needsAttention(run.conclusion) && !tracked.acknowledged);
  present();
}

void CydDisplay::changePage(int delta, bool detailMode) {
  if (menu_) menuPage_ = cismon::pageDestination(menuPage_, ruleMenu_ ? 1 : 3, delta);
  else {
    auto& page = detailMode ? detailPage_ : page_;
    page = cismon::pageDestination(page, detailMode ? detailPageCount_ : pageCount_, delta);
  }
  animationReset_ = true;
}

void CydDisplay::drawMenu() {
  frame_.fillScreen(0);
  header(ruleMenu_ ? "TERMINAL RULES" : "DISPLAY", ruleMenu_ ? "" : String(menuPage_ + 1) + "/3");
  for (int row = 0; row < 8; ++row) {
    const int index = menuPage_ * 8 + row;
    String title, value;
    if (ruleMenu_) {
      if (row >= 5) break;
      const char* names[] = {"Include regex", "Exclude regex", "Highlight regex", "Clear custom rules", "Back"};
      title = names[row];
      value = row == 0 ? settings_.include : row == 1 ? settings_.exclude : row == 2 ? settings_.highlight : "";
      if (row < 3 && !value.length()) value = "(disabled)";
    } else {
      switch (index) {
        case 0: title = "Surface"; value = kSurfaceNames[settings_.surface]; break;
        case 1: title = "Grid columns"; value = String(settings_.columns); break;
        case 2: title = "Grid rows"; value = String(settings_.rows); break;
        case 3: title = "Telemetry lines"; value = String(settings_.logLines); break;
        case 4: title = "Colourway / LUT"; value = kThemeNames[settings_.theme]; break;
        case 5: title = "Font"; value = settings_.font ? "7pt / 9px" : "5x7 pixel"; break;
        case 6: title = "Filter"; value = settings_.filter == 0 ? "All jobs" : settings_.filter == 1 ? "Active / queued" : "Needs attention"; break;
        case 7: title = "Sort"; value = settings_.sort == 0 ? "Priority" : settings_.sort == 1 ? "Repository" : "Elapsed time"; break;
        case 8: title = "Terminal regex / syntax"; value = "Edit include, exclude, highlight"; break;
        case 9: title = "Telemetry"; value = settings_.telemetry ? "Stats + events" : "Event history"; break;
        case 10: title = "Close menu"; value = "Settings are saved automatically"; break;
        case 11: title = "Reset display settings"; value = "Keeps credentials and LUT slots"; break;
        case 12: title = "Tile packing"; value = settings_.stableTiles ? "Static (leave holes)" : "Compact (re-sort)"; break;
        case 13: title = "Tile laneways"; value = settings_.laneMode == 0 ? "Off" : settings_.laneMode == 1 ? "Dedicated columns" : "Dedicated rows"; break;
        case 14: title = "Lane assignments"; value = "Repository / workflow glob rules"; break;
        case 15: title = "Repack tiles now"; value = "Manually reclaim empty spaces"; break;
        case 16: title = "Walker visual language"; value = "Poses, badges and colours"; break;
        case 17: title = "Orientation"; value = settings_.rotated ? "180 degrees" : "Normal"; break;
        case 18: title = "Terminal job lines"; value = settings_.terminalStages ? "1+1: job and active stage" : "1: job only"; break;
        case 19: title = "Close menu"; break;
        default: continue;
      }
    }
    const int y = 18 + row * 32;
    frame_.drawFastHLine(0, y + 30, 240, kDivider);
    text(title, 2, y, kGold);
    text(clip(value, 39), 2, y + 13, kCream);
  }
  footer(false);
}

void CydDisplay::startEditor(int rule) {
  editing_ = rule;
  const char* values[] = {settings_.include, settings_.exclude, settings_.highlight};
  snprintf(editText_, sizeof(editText_), "%s", rule < 3 ? values[rule] : settings_.lanes[rule - 3].pattern);
  editError_[0] = 0;
  keyboard_ = 0;
}
bool CydDisplay::saveEditor() {
  if (editing_ < 3) {
    regex_t trial = {};
    if (*editText_) {
      const auto error = regcomp(&trial, editText_, REG_EXTENDED | REG_ICASE);
      if (error) { regerror(error, &trial, editError_, sizeof(editError_)); return false; }
      regfree(&trial);
    }
    char* values[] = {settings_.include, settings_.exclude, settings_.highlight};
    snprintf(values[editing_], 64, "%s", editText_);
    compileRules();
  } else {
    auto& lane = settings_.lanes[editing_ - 3];
    snprintf(lane.pattern, sizeof(lane.pattern), "%s", editText_);
    if (*lane.pattern && lane.kind == 0) lane.kind = 1;
    tileSlots_.clear();
  }
  saveSettings();
  editing_ = -1;
  return true;
}
void CydDisplay::drawEditor() {
  frame_.fillScreen(0);
  header(editing_ >= 3 ? "LANE " + String(editing_ - 2) + " GLOB" :
      String(editing_ == 0 ? "INCLUDE REGEX" : editing_ == 1 ? "EXCLUDE REGEX" : "HIGHLIGHT REGEX"));
  text(String(editText_).substring(0, 39), 1, 28, kCream);
  text(String(editText_).substring(39) + "_", 1, 39, kCream);
  text(editError_, 1, 62, kEmber);
  text(editing_ >= 3 ? "Glob: * = any, ? = one; 47 chars" : "POSIX ERE, case-insensitive, 63 chars", 1, 77, kMuted);
  for (int key = 0; key < 40; ++key) {
    if (key >= static_cast<int>(strlen(kKeys[keyboard_]))) break;
    const int x = (key % 10) * 24, y = 94 + (key / 10) * 38;
    frame_.drawRect(x, y, 24, 38, kDivider);
    text(String(kKeys[keyboard_][key]), x + 9, y + 13, kGold, 1);
  }
  const char* actions[] = {"DEL", "CLEAR", "SAVE", "CANCEL"};
  for (int i = 0; i < 4; ++i) {
    frame_.drawRect(i * 60, 264, 60, 30, kDivider);
    text(actions[i], i * 60 + 3, 274, kGold);
  }
  const String labels[] = {"<" + String((keyboard_ + 2) % 3 + 1), "abc", "ABC", "SYM", String((keyboard_ + 1) % 3 + 1) + ">"};
  for (int i = 0; i < 5; ++i) {
    frame_.drawRect(i * 48, kFooter, 48, 22, kDivider);
    text(labels[i], i * 48 + 7, kFooter + 6, kGold);
  }
}

CydDisplay::Action CydDisplay::pollAction(bool detailMode, std::size_t visibleRows, bool ackAvailable) {
  const auto now = static_cast<std::uint64_t>(millis());
  if (now - lastTouchMs_ < 20) return {};
  lastTouchMs_ = now;
  const auto point = touch_.getPoint();
  if (point.z < 400) { touchDown_ = false; return {}; }
  if (touchDown_) return {};
  touchDown_ = true;
  int x = constrain(map(point.x, CISMON_TOUCH_MIN_X, CISMON_TOUCH_MAX_X, 0, 239), 0, 239);
  int y = constrain(map(point.y, CISMON_TOUCH_MIN_Y, CISMON_TOUCH_MAX_Y, 0, 319), 0, 319);
  if (settings_.rotated) { x = 239 - x; y = 319 - y; }
  Serial.printf("Touch: raw=%d,%d pressure=%d screen=%d,%d\n", point.x, point.y, point.z, x, y);
  return tapAt(x, y, detailMode, visibleRows, ackAvailable);
}
CydDisplay::Action CydDisplay::tapAt(int x, int y, bool detailMode, std::size_t visibleRows, bool ackAvailable) {
  const auto changed = Action{ActionType::UiChanged, -1};
  if (paletteOpen_) return paletteTap(x, y);
  if (walkerLegend_) { walkerLegend_ = false; return changed; }
  if (editing_ >= 0) {
    if (y < 14) { editing_ = -1; return changed; }
    if (y >= kFooter) {
      const int key = x / 48;
      keyboard_ = key == 0 ? (keyboard_ + 2) % 3 : key == 4 ? (keyboard_ + 1) % 3 : key - 1;
    } else if (y >= 264 && y < 294) {
      const int key = x / 60;
      if (key == 0 && strlen(editText_)) editText_[strlen(editText_) - 1] = 0;
      else if (key == 1) editText_[0] = 0;
      else if (key == 2) saveEditor();
      else if (key == 3) editing_ = -1;
    } else if (y >= 94 && y < 246) {
      const int key = ((y - 94) / 38) * 10 + x / 24;
      const auto length = strlen(editText_);
      if (key < static_cast<int>(strlen(kKeys[keyboard_])) && length < (editing_ >= 3 ? 47U : 63U)) {
        editText_[length] = kKeys[keyboard_][key]; editText_[length + 1] = 0;
      }
    }
    return changed;
  }
  if (laneMenu_) {
    if (y < kHeader || (y >= kFooter && x / 48 != 2)) { laneMenu_ = false; return changed; }
    if (y >= kFooter) { openPalette(); return changed; }
    const int lane = (y - 37) / 40;
    const int count = settings_.laneMode == 2 ? settings_.rows : settings_.columns;
    if (y >= 37 && lane < count) {
      if (x < 78) {
        settings_.lanes[lane].kind = (settings_.lanes[lane].kind + 1) % 4;
        tileSlots_.clear(); saveSettings();
      } else startEditor(3 + lane);
    }
    return changed;
  }
  if (y >= kFooter) {
    const int key = x / 48;
    if (key == 0) return {ActionType::PreviousPage, -1};
    if (key == 4) return {ActionType::NextPage, -1};
    if (key == 1) {
      if (detailMode) return {ActionType::Back, -1};
      settings_.surface = (settings_.surface + 1) % 4;
      menu_ = false; ruleMenu_ = false; page_ = 0; animationReset_ = true;
    } else if (key == 2) {
      openPalette();
    } else if (key == 3) {
      if (detailMode && ackAvailable && !menu_) return {ActionType::Acknowledge, -1};
      menu_ = !menu_; ruleMenu_ = false; menuPage_ = 0;
    }
    saveSettings();
    return changed;
  }
  if (menu_) {
    if (y < 14) {
      if (ruleMenu_) ruleMenu_ = false;
      else menu_ = false;
      return changed;
    }
    if (y < 18 || y >= 274) return {};
    const int row = (y - 18) / 32;
    if (ruleMenu_) {
      if (row < 3) startEditor(row);
      else if (row == 3) {
        settings_.include[0] = settings_.exclude[0] = settings_.highlight[0] = 0;
        compileRules(); saveSettings();
      } else if (row == 4) ruleMenu_ = false;
      return changed;
    }
    switch (menuPage_ * 8 + row) {
      case 0: settings_.surface = (settings_.surface + 1) % 4; break;
      case 1: settings_.columns = settings_.columns == 4 ? 2 : settings_.columns + 1; break;
      case 2: settings_.rows = settings_.rows == 6 ? 4 : settings_.rows + 1; settings_.logLines = settings_.rows == 6 ? 2 : 6; break;
      case 3: settings_.logLines = (settings_.logLines + 2) % 8; break;
      case 4: openPalette(); break;
      case 5: settings_.font = !settings_.font; break;
      case 6: settings_.filter = (settings_.filter + 1) % 3; break;
      case 7: settings_.sort = (settings_.sort + 1) % 3; break;
      case 8: ruleMenu_ = true; menuPage_ = 0; return changed;
      case 9: settings_.telemetry = !settings_.telemetry; break;
      case 10: menu_ = false; break;
      case 11: settings_ = UiSettings{}; tft_.setRotation(0); compileRules(); selectTheme(0); tileSlots_.clear(); menuPage_ = 0; break;
      case 12: settings_.stableTiles = !settings_.stableTiles; break;
      case 13: settings_.laneMode = (settings_.laneMode + 1) % 3; tileSlots_.clear(); break;
      case 14: laneMenu_ = true; return changed;
      case 15: tileSlots_.clear(); break;
      case 16: walkerLegend_ = true; return changed;
      case 17: settings_.rotated = !settings_.rotated; tft_.setRotation(settings_.rotated ? 2 : 0); presented_ = false; break;
      case 18: settings_.terminalStages = !settings_.terminalStages; break;
      case 19: menu_ = false; break;
      default: return {};
    }
    if (menuPage_ * 8 + row >= 1 && menuPage_ * 8 + row <= 3) tileSlots_.clear();
    page_ = 0; animationReset_ = true;
    saveSettings();
    return changed;
  }
  if (detailMode && y < kHeader) return {ActionType::Back, -1};
  if (detailMode || y < kHeader || y >= grid().y(settings_.rows)) return {};
  if (settings_.surface == 0 && settings_.laneMode == 1 && y < kHeader + 10) {
    laneMenu_ = true; return changed;
  }
  int cell = -1;
  if (settings_.surface == 0) {
    cell = grid().hit(x, y);
    if (cell >= 0 && settings_.laneMode == 2 && y - grid().y(cell / settings_.columns) < 10) {
      laneMenu_ = true; return changed;
    }
    const int item = cell >= 0 ? tileItem(cell) : -1;
    if (item >= 0 && item < static_cast<int>(visibleRows)) return {ActionType::SelectRow, item};
    return {};
  }
  else if (settings_.surface == 1) cell = (y - kHeader) / (settings_.terminalStages ? 20 : 10);
  else {
    float nearest = 900;
    for (int i = 0; i < pageCapacity() && page_ * pageCapacity() + i < orderedCount_; ++i) {
      const float dx = x - bodies_[i].x, dy = y - kHeader - bodies_[i].y;
      const float distance = dx * dx + dy * dy;
      if (distance < nearest) { nearest = distance; cell = i; }
    }
  }
  if (cell >= 0) {
    const auto index = page_ * pageCapacity() + cell;
    if (index < orderedCount_ && ordered_[index] < visibleRows)
      return {ActionType::SelectRow, ordered_[index]};
  }
  return {};
}

bool CydDisplay::debugCommand(const String& command) {
  // Local USB diagnostics make every surface reviewable without screen scraping.
  if (command.startsWith("ui surface ")) {
    settings_.surface = constrain(command.substring(11).toInt(), 0, 3);
    menu_ = false; laneMenu_ = false; paletteOpen_ = false; walkerLegend_ = false; editing_ = -1; page_ = 0; animationReset_ = true;
    return true;
  }
  if (command.startsWith("ui tap ")) {
    int x, y;
    if (sscanf(command.c_str(), "ui tap %d %d", &x, &y) == 2 && x >= 0 && x < 240 && y >= 0 && y < 320) {
      const auto action = tapAt(x, y, false, 64, false);
      if (action.type == ActionType::PreviousPage) changePage(-1, false);
      if (action.type == ActionType::NextPage) changePage(1, false);
    }
    return true;
  }
  if (command == "ui ink") { openPalette(); return true; }
  if (command == "ui legend") { walkerLegend_ = true; return true; }
  if (command == "ui save") { saveSettings(); return true; }
  if (command == "ui reload") { loadSettings(); tileSlots_.clear(); return true; }
  if (command.startsWith("ui lanes ")) {
    settings_.laneMode = constrain(command.substring(9).toInt(), 0, 2);
    tileSlots_.clear(); return true;
  }
  if (command.startsWith("ui theme ")) {
    selectTheme(constrain(command.substring(9).toInt(), 0, 3)); return true;
  }
  if (command.startsWith("ui grid ")) {
    int columns, rows, logs;
    if (sscanf(command.c_str(), "ui grid %d %d %d", &columns, &rows, &logs) == 3) {
      settings_.columns = constrain(columns, 2, 4); settings_.rows = constrain(rows, 4, 6);
      settings_.logLines = constrain(logs, 0, 6); page_ = 0; animationReset_ = true;
    }
    return true;
  }
  if (command == "ui menu") { menu_ = !menu_; ruleMenu_ = false; menuPage_ = 0; return true; }
  if (command == "ui keyboard") { startEditor(0); return true; }
  if (command == "ui stats") {
    Serial.printf("UI surface=%u grid=%ux%u logs=%u theme=%u heap=%u largest=%u\n",
        settings_.surface, settings_.columns, settings_.rows, settings_.logLines, settings_.theme,
        ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    Serial.printf("RESOURCE cpu=%uMHz heap-min=%u fs=%u/%u render-us=%u max=%u rotation=%u stages=%u\n", ESP.getCpuFreqMHz(), ESP.getMinFreeHeap(), LittleFS.usedBytes(), LittleFS.totalBytes(), renderUs_, renderMaxUs_, settings_.rotated * 180, settings_.terminalStages);
    Serial.printf("UI font=%u static=%u lanes=%u custom-lut=%u slots=%02x\n", settings_.font,
        settings_.stableTiles, settings_.laneMode, settings_.customPalette, lutBank_.occupied);
  }
  if (command == "ui lut-info") {
    char line[80]; strcpy(line, "LUT:");
    for (int i = 0; i < 16; ++i) snprintf(line + 4 + i * 4, 5, "%04x", activeLut_[i]);
    Serial.println(line);
  }
  if (command == "ui regex-test") {
    regex_t trial = {};
    bool ok = regcomp(&trial, "fail|timed_out", REG_EXTENDED | REG_ICASE) == 0;
    if (ok) {
      ok = !regexec(&trial, "build FAILURE", 0, nullptr, 0) &&
            regexec(&trial, "build success", 0, nullptr, 0) == REG_NOMATCH;
      regfree(&trial);
    }
    const bool invalidRejected = regcomp(&trial, "[", REG_EXTENDED) != 0;
    if (!invalidRejected) regfree(&trial);
    Serial.printf("UI regex-test=%s\n", ok && invalidRejected ? "PASS" : "FAIL");
  }
  if (command == "ui dump" && frameReady_) {
    char line[256];
    strcpy(line, "PAL:");
    for (int i = 0; i < 16; ++i) snprintf(line + 4 + i * 4, 5, "%04x", frame_.getPaletteColor(i));
    Serial.println("UI FRAME 240 320 4"); Serial.println(line);
    const auto* pixels = static_cast<const uint8_t*>(frame_.getPointer());
    const char* hex = "0123456789abcdef";
    for (int y = 0; y < 320; ++y) {
      snprintf(line, sizeof(line), "P%03d:", y);
      for (int i = 0; i < 120; ++i) {
        line[5 + i * 2] = hex[pixels[y * 120 + i] >> 4];
        line[6 + i * 2] = hex[pixels[y * 120 + i] & 15];
      }
      line[245] = '\n'; Serial.write(reinterpret_cast<const uint8_t*>(line), 246);
      delay(1);
    }
    Serial.println("UI FRAME END");
  }
  return false;
}
#endif
