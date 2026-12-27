#ifdef ARDUINO
#include "cyd_display.hpp"
#include "cismon/glob.hpp"

int CydDisplay::laneFor(const cismon::DashboardItem& item) const {
  if (!settings_.laneMode) return 0;
  const int count = settings_.laneMode == 1 ? settings_.columns : settings_.rows;
  int automatic[6], automaticCount = 0;
  for (int lane = 0; lane < count; ++lane) {
    const auto& rule = settings_.lanes[lane];
    if (rule.kind == 0) automatic[automaticCount++] = lane;
    else if (rule.kind == 1 && *rule.pattern && cismon::globMatch(rule.pattern, item.repository)) return lane;
    else if (rule.kind == 2 && *rule.pattern && cismon::globMatch(rule.pattern, item.workflowName)) return lane;
  }
  return automaticCount ? automatic[cismon::uiJobKey(item.runId, item.jobId) % automaticCount] : -1;
}
String CydDisplay::laneLabel(int lane) const {
  const auto& rule = settings_.lanes[lane];
  if (rule.kind == 0) return "Other " + String(lane + 1);
  if (rule.kind == 3) return "Disabled";
  const String pattern(rule.pattern);
  return String(rule.kind == 1 ? "R:" : "W:") + (*rule.pattern ? pattern : "(set rule)");
}
void CydDisplay::arrangeTiles(const std::vector<cismon::DashboardItem>& items) {
  cismon::UiSlotEntry entries[64];
  unmatchedLanes_ = 0;
  for (std::size_t i = 0; i < orderedCount_; ++i) {
    const auto index = ordered_[i];
    entries[i] = {cismon::uiJobKey(items[index].runId, items[index].jobId), index, laneFor(items[index])};
    if (entries[i].lane < 0) ++unmatchedLanes_;
  }
  const int lanes = settings_.laneMode == 1 ? settings_.columns : settings_.laneMode == 2 ? settings_.rows : 1;
  tileSlots_.update(entries, orderedCount_, lanes, settings_.stableTiles);
  const int perLane = settings_.laneMode == 1 ? settings_.rows : settings_.laneMode == 2 ? settings_.columns : grid().capacity();
  pageCount_ = tileSlots_.pages(lanes, perLane);
  page_ = std::min(page_, pageCount_ - 1);
}
int CydDisplay::tileItem(int cell) const {
  if (settings_.laneMode == 1) return tileSlots_.item(cell % settings_.columns, page_ * settings_.rows + cell / settings_.columns);
  if (settings_.laneMode == 2) return tileSlots_.item(cell / settings_.columns, page_ * settings_.columns + cell % settings_.columns);
  return tileSlots_.item(0, page_ * grid().capacity() + cell);
}
void CydDisplay::drawLaneMenu() {
  frame_.fillScreen(0);
  header("LANE RULES");
  text("Tap kind on left; edit glob on right", 1, 17, 2);
  const int count = settings_.laneMode == 2 ? settings_.rows : settings_.columns;
  const char* kinds[] = {"Other","Repo","Workflow","Disabled"};
  for (int lane = 0; lane < count; ++lane) {
    const int y = 37 + lane * 40;
    frame_.drawRect(0, y, 240, 40, 6);
    frame_.drawFastVLine(78, y, 40, 6);
    text(String(lane + 1) + " " + kinds[settings_.lanes[lane].kind], 2, y + 4, 3, 12);
    text(settings_.lanes[lane].pattern, 82, y + 4, 1, 26);
    text(settings_.lanes[lane].kind == 0 ? "Unmatched jobs" : settings_.lanes[lane].kind == 3 ? "Reserved empty" : "First matching rule wins", 82, y + 19, 2, 26);
  }
  footer(false);
}
#endif
