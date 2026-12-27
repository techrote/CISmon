#pragma once

#ifdef ARDUINO

#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <regex.h>

#include <vector>

#include "cismon/dashboard.hpp"
#include "cismon/ui_layout.hpp"
#include "cismon/ui_animation.hpp"
#include "cismon/ui_slots.hpp"
#include "cismon/ui_palette.hpp"

struct UiLaneRule { uint8_t kind = 0; char pattern[48] = ""; };

struct UiSettings {
  uint8_t version = 2, surface = 0, theme = 0, columns = 3, rows = 4;
  uint8_t logLines = 6, font = 0, filter = 0, sort = 0, telemetry = 0;
  char include[64] = "", exclude[64] = "", highlight[64] = "fail|error|timed_out";
  uint8_t stableTiles = 1, laneMode = 0, customPalette = 0;
  UiLaneRule lanes[6];
  uint8_t rotated = 0, terminalStages = 0;
};

struct UiLutBank {
  uint8_t version = 1, occupied = 0;
  cismon::UiPalette slots[8] = {};
};

class CydDisplay {
 public:
  enum class ActionType { None, SelectRow, Back, Acknowledge, PreviousPage, NextPage, UiChanged };
  struct Action {
    ActionType type = ActionType::None;
    int row = -1;
  };

  CydDisplay();
  void begin();
  void showBoot(const String& line1, const String& line2 = String());
  void drawDashboard(const std::vector<cismon::DashboardItem>& items,
                     std::size_t repositoryCount, int rateRemaining,
                     const String& lastError);
  void drawDetail(const cismon::TrackedRun& tracked,
                  const cismon::RuntimeAnalyzer& analyzer,
                  std::uint64_t nowEpoch, std::uint64_t jobId = 0);
  void changePage(int delta, bool detailMode);
  void resetDetailPage() { detailPage_ = 0; }
  Action pollAction(bool detailMode, std::size_t visibleRows, bool ackAvailable);
  void setBeacon(bool actionRequired, bool suspiciousOrQueued, bool running);
  unsigned refreshIntervalMs() const;
  bool debugCommand(const String& command);

 private:
  static String duration(std::uint64_t ms);
  static String shortRepo(const std::string& repository);
  static uint16_t attentionColor(cismon::AttentionLevel level);
  static char stateGlyph(cismon::RunState state, cismon::Conclusion conclusion);
  static String clip(const String& value, std::size_t chars);
  void rgb(bool red, bool green, bool blue);
  void present();
  void text(const String& value, int x, int y, uint16_t color, int maxChars = 39);
  void header(const String& title, const String& summary = String());
  void footer(bool detailMode, bool ackAvailable = false);
  void telemetry(const String& lastError, int lines = -1);
  void drawMenu();
  void drawEditor();
  void drawTiles(const std::vector<cismon::DashboardItem>& items);
  void drawTerminal(const std::vector<cismon::DashboardItem>& items);
  void drawPlay(const std::vector<cismon::DashboardItem>& items);
  void drawCreature(int x, int floor, cismon::RunState state, cismon::Conclusion conclusion,
                    uint64_t now, int direction = 1);
  void drawWalkerLegend();
  void openPalette();
  void drawPalette();
  Action paletteTap(int x, int y);
  Action tapAt(int x, int y, bool detailMode, std::size_t visibleRows, bool ackAvailable);
  void selectTheme(unsigned theme);
  void savePaletteBank();
  void drawLaneMenu();
  void arrangeTiles(const std::vector<cismon::DashboardItem>& items);
  int tileItem(int cell) const;
  int laneFor(const cismon::DashboardItem& item) const;
  String laneLabel(int lane) const;
  void orderItems(const std::vector<cismon::DashboardItem>& items);
  void saveSettings();
  void loadSettings();
  void applyTheme();
  void compileRules();
  void startEditor(int rule);
  bool saveEditor();
  int pageCapacity() const;
  cismon::UiGrid grid() const;

  TFT_eSPI tft_;
  TFT_eSprite frame_;
  std::uint32_t rowHashes_[320] = {};
  bool frameReady_ = false;
  bool presented_ = false;
  SPIClass touchSpi_;
  XPT2046_Touchscreen touch_;
  std::uint64_t lastTouchMs_ = 0;
  bool touchDown_ = false;
  std::size_t page_ = 0;
  std::size_t detailPage_ = 0;
  std::size_t pageCount_ = 1;
  std::size_t detailPageCount_ = 1;
  UiSettings settings_;
  regex_t rules_[3] = {};
  bool ruleValid_[3] = {};
  uint8_t ordered_[64] = {};
  std::size_t orderedCount_ = 0;
  bool menu_ = false, ruleMenu_ = false;
  std::size_t menuPage_ = 0;
  int editing_ = -1, keyboard_ = 0;
  char editText_[64] = {}, editError_[40] = {};
  cismon::JobBody bodies_[18] = {};
  std::uint64_t lastAnimationMs_ = 0;
  bool animationReset_ = true;
  cismon::UiSlots tileSlots_;
  bool laneMenu_ = false, walkerLegend_ = false, paletteOpen_ = false;
  cismon::UiPalette activeLut_ = cismon::factoryPalette(0), entryLut_ = {};
  UiLutBank lutBank_;
  uint8_t paletteRole_ = 10, paletteSlot_ = 0, entryTheme_ = 0, entryCustom_ = 0;
  int paletteHue_ = 35;
  char paletteStatus_[40] = {};
  unsigned unmatchedLanes_ = 0;
  uint8_t paletteConfirm_ = 0, factoryChoice_ = 0;
  uint32_t renderUs_ = 0, renderMaxUs_ = 0;
};

#endif
