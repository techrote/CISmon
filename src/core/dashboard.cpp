#include "cismon/dashboard.hpp"

#include <algorithm>

namespace cismon {
namespace {
int attentionRank(AttentionLevel level) {
  switch (level) {
    case AttentionLevel::ActionRequired: return 4;
    case AttentionLevel::Suspicious: return 3;
    case AttentionLevel::Interesting: return 2;
    default: return 1;
  }
}

void applyAnalysis(DashboardItem& item, const AnalysisResult& analysis) {
  if (attentionRank(analysis.attention) > attentionRank(item.attention))
    item.attention = analysis.attention;
  item.possiblyStalled = item.possiblyStalled || analysis.possiblyStalled;
  if (analysis.baseline.samples > 0) {
    item.confidence = analysis.confidence;
    item.baselineMedianMs = static_cast<std::uint64_t>(analysis.baseline.median);
    item.estimatedRemainingMs = analysis.estimatedRemainingMs;
    item.ratio = analysis.ratio;
  }
}

int score(const DashboardItem& item) {
  int result = attentionRank(item.attention) * 1000;
  if (item.state == RunState::InProgress) result += 300;
  else if (item.state == RunState::Queued) result += 200;
  if (item.manualWatch) result += 100;
  result += static_cast<int>(std::min<std::uint64_t>(item.elapsedMs / 60000ULL, 99ULL));
  return result;
}
}  // namespace

std::vector<DashboardItem> buildDashboard(const RunTracker& tracker,
                                          const RuntimeAnalyzer& analyzer,
                                          std::uint64_t nowMs,
                                          std::uint64_t nowEpoch,
                                          std::size_t limit) {
  std::vector<DashboardItem> result;
  for (const auto* tracked : tracker.visible(nowMs)) {
    const auto& run = tracked->snapshot;
    DashboardItem item;
    item.repository = run.repository;
    item.workflow = run.workflowName;
    item.workflowName = run.workflowName;
    item.runId = run.runId;
    item.runNumber = run.runNumber;
    item.state = run.state;
    item.conclusion = run.conclusion;
    item.manualWatch = tracked->manualWatch;
    item.acknowledged = tracked->acknowledged;

    AnalysisResult runAnalysis;
    if (nowEpoch > 1000000000ULL) {
      runAnalysis = analyzer.analyzeRun(run, nowEpoch);
      item.elapsedMs = runAnalysis.elapsedMs;
    } else {
      const std::uint64_t localElapsed = isTerminal(run.state) && tracked->terminalSinceMs
                                             ? tracked->terminalSinceMs - tracked->firstSeenMs
                                             : nowMs - tracked->firstSeenMs;
      runAnalysis = analyzer.analyze(BaselineKey::forRun(run), localElapsed,
                                     isTerminal(run.state), run.conclusion);
      item.elapsedMs = localElapsed;
    }
    applyAnalysis(item, runAnalysis);

    const JobSnapshot* currentJob = nullptr;
    const StepSnapshot* currentStep = nullptr;
    for (const auto& job : run.jobs) {
      if (job.state == RunState::InProgress) {
        currentJob = &job;
        break;
      }
    }
    if (!currentJob) {
      for (const auto& job : run.jobs) {
        if (job.state == RunState::Queued) {
          currentJob = &job;
          break;
        }
      }
    }

    if (currentJob) {
      item.stage = currentJob->name;
      for (const auto& step : currentJob->steps) {
        if (step.state == RunState::InProgress) {
          currentStep = &step;
          break;
        }
      }
      if (nowEpoch > 1000000000ULL) {
        if (currentStep) {
          item.stage = currentStep->name;
          applyAnalysis(item, analyzer.analyzeStep(run, *currentJob, *currentStep, nowEpoch));
        } else {
          applyAnalysis(item, analyzer.analyzeJob(run, *currentJob, nowEpoch));
        }
      }
    }

    result.push_back(std::move(item));
  }

  std::stable_sort(result.begin(), result.end(), [](const DashboardItem& a, const DashboardItem& b) {
    const int as = score(a), bs = score(b);
    if (as != bs) return as > bs;
    return a.elapsedMs > b.elapsedMs;
  });
  if (result.size() > limit) result.resize(limit);
  return result;
}

std::vector<DashboardItem> buildJobDashboard(const RunTracker& tracker,
                                             const RuntimeAnalyzer& analyzer,
                                             const std::vector<DashboardItem>& runs,
                                             std::uint64_t nowEpoch,
                                             std::size_t limit) {
  std::vector<DashboardItem> tiles;
  std::size_t tileCount = 0;
  for (const auto& item : runs) {
    const auto* tracked = tracker.find(item.repository, item.runId);
    tileCount += tracked && !tracked->snapshot.jobs.empty() ? tracked->snapshot.jobs.size() : 1;
  }
  tiles.reserve(std::min(limit, tileCount));
  for (const auto& item : runs) {
    const auto* tracked = tracker.find(item.repository, item.runId);
    if (!tracked || tracked->snapshot.jobs.empty()) {
      if (tiles.size() < limit) tiles.push_back(item);
      continue;
    }
    for (const auto& job : tracked->snapshot.jobs) {
      DashboardItem tile = item;
      tile.jobId = job.id;
      tile.workflow = job.name;
      tile.state = job.state;
      tile.conclusion = job.conclusion;
      tile.attention = needsAttention(job.conclusion) ? AttentionLevel::ActionRequired
                                                    : AttentionLevel::Normal;
      tile.stage = toString(job.state);
      tile.baselineMedianMs = 0;
      tile.estimatedRemainingMs = 0;
      tile.ratio = 0;
      if (nowEpoch > 1000000000ULL) {
        const auto analysis = analyzer.analyzeJob(tracked->snapshot, job, nowEpoch);
        tile.elapsedMs = analysis.elapsedMs;
        applyAnalysis(tile, analysis);
      }
      for (const auto& step : job.steps) {
        if (step.state == RunState::InProgress) { tile.stage = step.name; break; }
      }
      if (tiles.size() < limit) tiles.push_back(std::move(tile));
      else {
        // Keep the most actionable jobs even when many older jobs exist.
        const auto lowest = std::min_element(tiles.begin(), tiles.end(),
            [](const auto& a, const auto& b) { return score(a) < score(b); });
        if (lowest != tiles.end() && score(tile) > score(*lowest)) *lowest = std::move(tile);
      }
    }
  }
  std::stable_sort(tiles.begin(), tiles.end(),
      [](const auto& a, const auto& b) { return score(a) > score(b); });
  return tiles;
}

}  // namespace cismon
