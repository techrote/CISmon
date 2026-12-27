#ifdef ARDUINO
#include "cyd_display.hpp"
#include <Preferences.h>
#include <esp_system.h>
#include <cstring>

namespace {
constexpr int kFooter = cismon::UiGrid::footer;
const char* const roles[] = {"Background","Text","Muted text","Accent","Warning","Failure",
  "Borders","Alert background","Calm","Panel","Fur","Fur shadow","Fur highlight",
  "Clothes","Clothes shadow","Clothes highlight"};
}
void CydDisplay::selectTheme(unsigned theme) {
  settings_.theme = theme % 4;
  settings_.customPalette = 0;
  activeLut_ = cismon::factoryPalette(settings_.theme);
  applyTheme();
}
void CydDisplay::openPalette() {
  entryLut_ = activeLut_;
  entryTheme_ = settings_.theme; entryCustom_ = settings_.customPalette;
  paletteStatus_[0] = 0; paletteConfirm_ = 0; factoryChoice_ = settings_.theme;
  paletteOpen_ = true;
}
void CydDisplay::savePaletteBank() {
  Preferences preferences;
  if (preferences.begin("cismon-ui", false)) {
    const bool ok = preferences.putBytes("lut-bank", &lutBank_, sizeof(lutBank_)) == sizeof(lutBank_);
    preferences.end();
    snprintf(paletteStatus_, sizeof(paletteStatus_), ok ? "Saved palette slot %u" : "Palette save failed", paletteSlot_ + 1);
  } else snprintf(paletteStatus_, sizeof(paletteStatus_), "Palette save failed");
}
void CydDisplay::drawPalette() {
  if (paletteConfirm_) {
    frame_.fillScreen(0);
    const char* names[] = {"Ember", "Gold", "Moss", "Ice"};
    text(paletteConfirm_ == 1 ? "GENERATE PALETTE" : paletteConfirm_ == 2 ? "RANDOM PALETTE" : "FACTORY PALETTE", 4, 24, 3);
    text("Replaces all 16 active colours.", 4, 58, 1);
    text("Saved slots stay unchanged.", 4, 72, 2);
    text("UNDO restores the entry palette.", 4, 86, 2);
    text(paletteConfirm_ == 1 ? "Coordinated colours, hue " + String(paletteHue_) :
         paletteConfirm_ == 2 ? "Choose a random coordinated hue" : String("Preset: ") + names[factoryChoice_], 4, 120, 1);
    if (paletteConfirm_ == 3) {
      frame_.drawRect(0, 153, 120, 34, 6); text("< PRESET", 10, 165, 3);
      frame_.drawRect(120, 153, 120, 34, 6); text("PRESET >", 130, 165, 3);
    }
    frame_.drawRect(0, 220, 120, 42, 6); text("CANCEL", 35, 236, 3);
    frame_.drawRect(120, 220, 120, 42, 6); text("APPLY", 158, 236, 3);
    return;
  }
  frame_.fillScreen(0);
  header("INK / LUT", "SLOT " + String(paletteSlot_ + 1));
  for (int i = 0; i < 16; ++i) {
    const int x = (i % 8) * 30, y = 18 + (i / 8) * 24;
    frame_.fillRect(x + 1, y + 1, 28, 22, i);
    if (i == paletteRole_) { frame_.drawRect(x, y, 30, 24, 1); frame_.drawRect(x + 1, y + 1, 28, 22, 0); }
  }
  char label[40];
  const auto value = activeLut_[paletteRole_];
  snprintf(label, sizeof(label), "%u %s #%04X", paletteRole_, roles[paletteRole_], value);
  text(label, 1, 73, 1);
  const unsigned components[] = {unsigned((value >> 11) & 31), unsigned((value >> 5) & 63), unsigned(value & 31)};
  const unsigned maximum[] = {31,63,31};
  const char names[] = {'R','G','B'};
  for (int i = 0; i < 3; ++i) {
    const int y = 98 + i * 32;
    frame_.drawRect(0, y, 32, 24, 6); text("-", 12, y + 8, 3);
    frame_.drawRect(208, y, 32, 24, 6); text("+", 220, y + 8, 3);
    frame_.drawRect(36, y, 164, 24, 6);
    frame_.fillRect(38, y + 17, components[i] * 160 / maximum[i], 5, 3);
    snprintf(label, sizeof(label), "%c %u/%u", names[i], components[i], maximum[i]);
    text(label, 40, y + 3, 1);
  }
  const String hueLabels[] = {"HUE -", String(paletteHue_), "HUE +", "FACT"};
  for (int i = 0; i < 4; ++i) {
    frame_.drawRect(i * 60, 200, 60, 26, 6); text(hueLabels[i], i * 60 + 3, 209, 3);
  }
  const String bankLabels[] = {"<" + String((paletteSlot_ + 7) % 8 + 1),"SAVE","LOAD",String((paletteSlot_ + 1) % 8 + 1) + ">","UNDO"};
  for (int i = 0; i < 5; ++i) {
    frame_.drawRect(i * 48, 230, 48, 26, 6); text(bankLabels[i], i * 48 + 3, 239, 3);
  }
  text(paletteStatus_, 1, 263, 1, 32);
  text(lutBank_.occupied & (1 << paletteSlot_) ? "Slot occupied" : "Slot empty", 1, 275, 2);
  drawCreature(222, 295, cismon::RunState::InProgress, cismon::Conclusion::Unknown, 300, 1);
  const String buttons[] = {"<" + String((paletteRole_ + 15) % 16),"GEN","RAND","DONE",String((paletteRole_ + 1) % 16) + ">"};
  for (int i = 0; i < 5; ++i) {
    frame_.drawRect(i * 48, kFooter, 48, 22, 6); text(buttons[i], i * 48 + 3, kFooter + 7, 3);
  }
}
CydDisplay::Action CydDisplay::paletteTap(int x, int y) {
  const auto changed = Action{ActionType::UiChanged, -1};
  if (paletteConfirm_) {
    if (paletteConfirm_ == 3 && y >= 153 && y < 187) factoryChoice_ = (factoryChoice_ + (x < 120 ? 3 : 1)) % 4;
    if (y >= 220 && y < 262) {
      if (x >= 120) {
        if (paletteConfirm_ == 3) selectTheme(factoryChoice_);
        else {
          if (paletteConfirm_ == 2) paletteHue_ = esp_random() % 360;
          activeLut_ = cismon::generatePalette(paletteHue_); settings_.customPalette = 1; applyTheme();
        }
      }
      paletteConfirm_ = 0;
    }
    return changed;
  }
  if (y < 14) { paletteOpen_ = false; saveSettings(); return changed; }
  if (y >= kFooter) {
    switch (x / 48) {
      case 0: paletteRole_ = (paletteRole_ + 15) % 16; break;
      case 4: paletteRole_ = (paletteRole_ + 1) % 16; break;
      case 1: paletteConfirm_ = 1; break;
      case 2: paletteConfirm_ = 2; break;
      case 3: paletteOpen_ = false; saveSettings(); break;
    }
    applyTheme(); return changed;
  }
  if (y >= 18 && y < 66) {
    paletteRole_ = ((y - 18) / 24) * 8 + x / 30;
  } else if (y >= 98 && y < 186) {
    const int component = (y - 98) / 32;
    if ((y - 98) % 32 < 24) {
      const auto color = activeLut_[paletteRole_];
      int parts[] = {(color >> 11) & 31, (color >> 5) & 63, color & 31};
      const int maximum = component == 1 ? 63 : 31;
      if (x < 32) parts[component] = std::max(0, parts[component] - 1);
      else if (x >= 208) parts[component] = std::min(maximum, parts[component] + 1);
      else if (x >= 36 && x < 200) parts[component] = (x - 36) * maximum / 163;
      activeLut_[paletteRole_] = (parts[0] << 11) | (parts[1] << 5) | parts[2];
      settings_.customPalette = 1;
    }
  } else if (y >= 200 && y < 226) {
    if (x < 60) paletteHue_ = (paletteHue_ + 345) % 360;
    else if (x < 120) paletteHue_ = (paletteHue_ + 30) % 360;
    else if (x < 180) paletteHue_ = (paletteHue_ + 15) % 360;
    else { factoryChoice_ = settings_.theme; paletteConfirm_ = 3; }
  } else if (y >= 230 && y < 256) {
    switch (x / 48) {
      case 0: paletteSlot_ = (paletteSlot_ + 7) % 8; break;
      case 3: paletteSlot_ = (paletteSlot_ + 1) % 8; break;
      case 1: lutBank_.slots[paletteSlot_] = activeLut_; lutBank_.occupied |= 1 << paletteSlot_; savePaletteBank(); saveSettings(); break;
      case 2:
        if (lutBank_.occupied & (1 << paletteSlot_)) {
          activeLut_ = lutBank_.slots[paletteSlot_]; settings_.customPalette = 1;
          snprintf(paletteStatus_, sizeof(paletteStatus_), "Loaded palette slot %u", paletteSlot_ + 1); saveSettings();
        } else snprintf(paletteStatus_, sizeof(paletteStatus_), "Palette slot is empty");
        break;
      case 4: activeLut_ = entryLut_; settings_.theme = entryTheme_; settings_.customPalette = entryCustom_; break;
    }
  }
  applyTheme();
  return changed;
}
#endif
