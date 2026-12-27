#ifdef ARDUINO
#include "cyd_display.hpp"

void CydDisplay::drawCreature(int x, int floor, cismon::RunState state,
                             cismon::Conclusion conclusion, uint64_t now, int direction) {
  const bool failed = cismon::needsAttention(conclusion);
  const bool success = conclusion == cismon::Conclusion::Success;
  const bool sleeping = conclusion == cismon::Conclusion::Cancelled || conclusion == cismon::Conclusion::Skipped;
  const bool running = state == cismon::RunState::InProgress;
  const bool queued = state == cismon::RunState::Queued;
  const int bob = running ? (now / 170) % 2 : (now / 900) % 2;
  const int headY = floor - (sleeping ? 10 : failed || queued ? 14 : 17) - bob;
  const int bodyY = floor - (sleeping ? 9 : 11);
  // Soft tail, rounded torso, long asymmetric ears, muzzle and tiny paws.
  frame_.fillEllipse(x - direction * 7, floor - 6 - bob, 4, 3, 11);
  frame_.fillEllipse(x - direction * 8, floor - 7 - bob, 3, 2, 10);
  frame_.fillRoundRect(x - 5, bodyY, 11, sleeping ? 7 : 9, 4, 13);
  frame_.drawFastHLine(x - 3, bodyY + 7, 7, 14);
  frame_.drawFastVLine(x + 3, bodyY + 2, 4, 15);
  const int stride = running && (now / 170) % 2 ? 2 : 0;
  frame_.fillEllipse(x - 3 - stride, floor - 1, 3, 1, 11);
  frame_.fillEllipse(x + 3 + stride, floor - 1, 3, 1, 11);
  frame_.fillEllipse(x - 3, headY - 5, 2, sleeping ? 3 : 5, 10);
  frame_.fillEllipse(x + 3, headY - 5 - bob, 2, sleeping ? 3 : 6, 10);
  frame_.drawFastVLine(x - 3, headY - 8, 3, 12);
  frame_.drawFastVLine(x + 3, headY - 9, 4, 12);
  frame_.fillEllipse(x, headY, 7, 5, 11);
  frame_.fillEllipse(x, headY - 1, 6, 4, 10);
  frame_.fillEllipse(x + direction * 2, headY + 2, 4, 2, 12);
  if (sleeping || queued) {
    frame_.drawFastHLine(x - 3, headY, 2, 0);
    frame_.drawFastHLine(x + 2, headY, 2, 0);
  } else {
    frame_.drawPixel(x - 2, headY - 1, 0); frame_.drawPixel(x + 3, headY - 1, 0);
    frame_.drawPixel(x - 2, headY - 2, 1); frame_.drawPixel(x + 3, headY - 2, 1);
  }
  frame_.drawPixel(x + direction * 3, headY + 1, 0);
  if (success) {
    frame_.drawLine(x + 5, bodyY + 2, x + 9, bodyY - 3 - bob, 10);
    text("+", x + 9, headY - 8, 8, 1);
  } else if (failed) {
    text("!", x + 9, headY - 9, 5, 1);
    frame_.drawLine(x - 3, headY - 3, x - 1, headY - 2, 11);
  } else if (queued || sleeping) text(sleeping ? "-" : "z", x + 9, headY - 8, 2, 1);
  else if (!running) text("?", x + 9, headY - 8, 2, 1);
}
void CydDisplay::drawWalkerLegend() {
  frame_.fillScreen(0);
  header("< WALKER LANGUAGE");
  const char* titles[] = {"Running: paces + bobs", "Queued: waits, sleepy z", "Success: flag + waves +", "Failure: sits with !", "Cancelled/skipped: naps -", "Unknown: ? and waits"};
  const cismon::RunState states[] = {cismon::RunState::InProgress,cismon::RunState::Queued,cismon::RunState::Completed,cismon::RunState::Completed,cismon::RunState::Completed,cismon::RunState::Unknown};
  const cismon::Conclusion outcomes[] = {cismon::Conclusion::Unknown,cismon::Conclusion::Unknown,cismon::Conclusion::Success,cismon::Conclusion::Failure,cismon::Conclusion::Cancelled,cismon::Conclusion::Unknown};
  for (int i = 0; i < 6; ++i) {
    const int floor = 54 + i * 39;
    drawCreature(17, floor, states[i], outcomes[i], 300, 1);
    text(titles[i], 40, floor - 14, 1, 32);
  }
  text("Motion is activity, not % complete", 1, 288, 2);
  text("Tap anywhere to return", 1, 305, 3);
}
#endif
