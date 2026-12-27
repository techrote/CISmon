#include <cassert>
#include <cstdint>
#include <iostream>
#include <unordered_map>
#include <vector>

#include "cismon/analyzer.hpp"
#include "cismon/dashboard.hpp"
#include "cismon/glob.hpp"
#include "cismon/poll_policy.hpp"
#include "cismon/tracker.hpp"
#include "cismon/transfer_budget.hpp"
#include "cismon/ui_layout.hpp"
#include "cismon/ui_animation.hpp"
#include "cismon/ui_slots.hpp"
#include "cismon/ui_palette.hpp"

using namespace cismon;

class MemoryHistory final : public IHistoryStore {
 public:
  std::unordered_map<std::uint64_t, std::vector<StageSample>> byKey;

  std::vector<StageSample> samples(std::uint64_t keyHash, std::size_t limit) const override {
    auto it = byKey.find(keyHash);
    if (it == byKey.end()) return {};
    auto result = it->second;
    if (result.size() > limit) result.erase(result.begin(), result.end() - limit);
    return result;
  }
  bool hasRun(const std::string&, std::uint64_t) const override { return false; }
  bool recordRun(const RunSnapshot&) override { return true; }
};

static void addSuccess(MemoryHistory& h, const BaselineKey& key, std::uint64_t ms) {
  h.byKey[key.hash()].push_back({1, key.hash(), ms, true, 1});
}

int main() {
  const auto stats = robustStats({1000, 1100, 1200, 1300, 50000});
  assert(stats.samples == 5);
  assert(stats.median == 1200);
  assert(stats.mad == 100);
  assert(stats.maximum == 50000);

  MemoryHistory history;
  RunSnapshot run;
  run.repository = "techrote/CISmon";
  run.workflowId = 42;
  run.runId = 100;
  run.event = "pull_request";
  run.state = RunState::InProgress;
  run.startedAtEpoch = 1000;
  const auto key = BaselineKey::forRun(run);
  for (auto ms : {9000ULL, 10000ULL, 10500ULL, 11000ULL, 9500ULL, 10000ULL}) addSuccess(history, key, ms);

  RuntimeAnalyzer analyzer(history);
  auto normal = analyzer.analyze(key, 8000, false, Conclusion::Unknown);
  assert(normal.attention == AttentionLevel::Normal);
  assert(normal.estimatedRemainingMs > 0);

  auto suspicious = analyzer.analyze(key, 30000, false, Conclusion::Unknown);
  assert(suspicious.attention == AttentionLevel::Suspicious);
  assert(suspicious.possiblyStalled);

  auto failed = analyzer.analyze(key, 5000, true, Conclusion::Failure);
  assert(failed.attention == AttentionLevel::ActionRequired);

  RunTracker tracker;
  tracker.upsert(run, 100);
  assert(tracker.visible(100).size() == 1);
  run.state = RunState::Completed;
  run.conclusion = Conclusion::Failure;
  tracker.upsert(run, 200);
  assert(tracker.visible(201).size() == 1);
  assert(tracker.acknowledge(run.repository, run.runId));
  assert(tracker.visible(201).empty());

  RunTracker bounded(3);
  RunSnapshot active = run;
  active.runId = 1;
  active.state = RunState::InProgress;
  active.conclusion = Conclusion::Unknown;
  bounded.upsert(active, 1);
  RunSnapshot failure = run;
  failure.runId = 2;
  bounded.upsert(failure, 2);
  RunSnapshot success = run;
  success.state = RunState::Completed;
  success.conclusion = Conclusion::Success;
  for (unsigned i = 3; i < 1000; ++i) {
    success.runId = i;
    bounded.upsert(success, i);
    assert(bounded.all().size() == 3);
    assert(bounded.find(active.repository, 1));
    assert(bounded.find(failure.repository, 2));
  }
  assert(!bounded.find(success.repository, 3));
  assert(bounded.find(success.repository, 999));
  assert(bounded.acknowledge(failure.repository, 2));
  success.runId = 1000;
  bounded.upsert(success, 1000);
  assert(!bounded.find(failure.repository, 2));

  RunTracker dashboardTracker;
  run.state = RunState::InProgress;
  run.conclusion = Conclusion::Unknown;
  run.startedAtEpoch = 1000;
  dashboardTracker.upsert(run, 100);
  auto dashboard = buildDashboard(dashboardTracker, analyzer, 30100, 1030, 5);
  assert(dashboard.size() == 1);
  assert(dashboard.front().attention == AttentionLevel::Suspicious);

  JobSnapshot buildJob;
  buildJob.id = 501;
  buildJob.name = "build";
  buildJob.state = RunState::InProgress;
  buildJob.startedAtEpoch = 1700001000;
  buildJob.steps.push_back({"compile", 1, RunState::InProgress, Conclusion::Unknown, 1700001000, 0});
  JobSnapshot testJob = buildJob;
  testJob.id = 502;
  testJob.name = "test";
  testJob.state = RunState::Completed;
  testJob.conclusion = Conclusion::Failure;
  run.jobs = {buildJob, testJob};
  dashboardTracker.upsert(run, 100);
  dashboard = buildDashboard(dashboardTracker, analyzer, 30100, 1030, 5);
  const auto tiles = buildJobDashboard(dashboardTracker, analyzer, dashboard, 1700001030);
  assert(tiles.size() == 2);
  assert(tiles[0].jobId == 502);
  assert(tiles[0].attention == AttentionLevel::ActionRequired);
  assert(tiles[1].jobId == 501);
  assert(tiles[1].workflow == "build");
  assert(tiles[1].stage == "compile");
  assert(tiles[1].runId == run.runId);
  assert(tiles[1].workflowName == run.workflowName);
  assert(buildJobDashboard(dashboardTracker, analyzer, dashboard, 1030, 1).size() == 1);
  assert(buildJobDashboard(dashboardTracker, analyzer, dashboard, 1030, 0).empty());
  const auto emptyTiles = buildJobDashboard(dashboardTracker, analyzer, {}, 1700001030);
  assert(emptyTiles.empty() && emptyTiles.capacity() == 0);

  TransferBudget budget(32768);
  assert(budget.reserve(1024, 0) == 31250);
  assert(budget.reserve(1024, 31250) == 31250);
  assert(budget.reserve(32768, 10000000) == 1000000);
  assert(budget.reserve(32768, 10000000) == 2000000);

  for (int columns = 2; columns <= 4; ++columns) {
    for (int rows = 4; rows <= 6; ++rows) {
      for (int logs : {0, 2, 4, 6}) {
        UiGrid grid{columns, rows, logs};
        assert(grid.y(rows) == grid.footer - logs * 10);
        assert(grid.hit(0, grid.header - 1) == -1);
        assert(grid.hit(239, grid.y(rows)) == -1);
        for (int r = 0; r < rows; ++r)
          for (int c = 0; c < columns; ++c) {
            assert(grid.hit(grid.x(c), grid.y(r)) == r * columns + c);
            assert(grid.hit(grid.x(c + 1) - 1, grid.y(r + 1) - 1) == r * columns + c);
          }
      }
    }
  }
  assert(pageDestination(0, 4, -1) == 3);
  assert(pageDestination(3, 4, 1) == 0);
  assert(pageDestination(0, 1, -1) == 0);
  assert(pageDestination(0, 0, 1) == 0);
  UiGrid laneGrid{3, 6, 2, 10};
  assert(laneGrid.y(0) == 10 && laneGrid.y(6) == 278);
  assert(laneGrid.hit(0, 9) == -1);
  for (int row = 0; row < 6; ++row) assert(laneGrid.hit(0, laneGrid.y(row)) == row * 3);
  UiSlots slots;
  UiSlotEntry original[] = {{11,0,0},{22,1,0},{33,2,0}};
  slots.update(original, 3, 1, true);
  UiSlotEntry removedReordered[] = {{33,0,0},{22,1,0}};
  slots.update(removedReordered, 2, 1, true);
  assert(slots.item(0,0) == -1 && slots.item(0,1) == 1 && slots.item(0,2) == 0);
  UiSlotEntry filled[] = {{33,0,0},{22,1,0},{44,2,0}};
  slots.update(filled, 3, 1, true);
  assert(slots.item(0,0) == 2 && slots.item(0,1) == 1 && slots.item(0,2) == 0);
  assert(slots.pages(1,2) == 2);
  slots.update(filled, 3, 1, false);
  assert(slots.item(0,0) == 0 && slots.item(0,2) == 2);
  UiSlotEntry lanes[] = {{11,0,0},{22,1,1},{33,2,1},{44,3,-1}};
  slots.update(lanes, 4, 2, true);
  assert(slots.item(0,0) == 0 && slots.item(1,0) == 1 && slots.item(1,1) == 2);
  slots.update(nullptr, 0, 2, true);
  assert(slots.pages(2,3) == 1 && slots.item(1,0) == -1);
  assert(uiJobKey(5,0) && uiJobKey(5,1) != uiJobKey(5,0));
  for (int hue = 0; hue < 360; hue += 15) {
    const auto palette = generatePalette(hue);
    assert(palette[0] == 0 && palette[1] != palette[0]);
    assert(palette[10] != palette[11] && palette[13] != palette[14]);
    assert(palette == generatePalette(hue + 360));
  }
  assert(uiHsv(0,1,1) == uiRgb(255,0,0));
  assert(uiHsv(120,1,1) == uiRgb(0,255,0));
  JobBody chamfer; chamfer.sides = 8; chamfer.radius = 10;
  const auto corner = bodyVertex(chamfer, 0);
  assert(std::abs(corner.x - 4.8f) < .001f && std::abs(corner.y + 7.2f) < .001f);
  JobBody left, right;
  left.x = 100; left.y = 100; left.radius = 12; left.angle = .785398f;
  right = left; right.x = 110;
  collideBodies(left, right);
  assert(right.x - left.x > 10.1f);
  JobBody bodies[18];
  for (int i = 0; i < 18; ++i) {
    bodies[i].x = 20 + (i % 6) * 38;
    bodies[i].y = 20 + (i / 6) * 30;
    bodies[i].sides = 8;
    bodies[i].radius = 12 + i % 5;
    bodies[i].spin = .1f;
  }
  for (int step = 0; step < 300; ++step) stepJobPile(bodies, 18, .04f, 240, 224);
  for (const auto& body : bodies) {
    assert(std::isfinite(body.x) && std::isfinite(body.y));
    assert(body.x >= body.radius && body.x <= 240 - body.radius);
    assert(body.y >= body.radius && body.y <= 224 - body.radius);
  }

  PollPolicy policy;
  assert(policy.nextInterval(true, false, 0, 0) == policy.activeMs);
  assert(policy.nextInterval(false, true, 0, 0) == policy.queuedMs);
  assert(policy.nextInterval(false, false, policy.warmWindowMs * 10, 0) == policy.coldMs);
  assert(policy.nextInterval(false, false, 0, 3) == policy.errorBaseMs * 4);

  assert(globMatch("techrote/*", "techrote/CISmon"));
  assert(globMatch("*Doom*", "techrote/ShadeDoomVK"));
  assert(!globMatch("foo/*", "techrote/CISmon"));

  std::cout << "CISmon portable core tests passed\n";
  return 0;
}
