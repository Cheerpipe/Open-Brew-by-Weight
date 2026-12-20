#pragma once

// How the flow of a preset's shots evolves as the cup fills, learned from
// their stored curves for the shot predictor: k = flow now * time left /
// weight left, in permille. At 1000 the flow stays as it is, below it still
// rises. Grind mostly scales the whole flow, which cancels in k, so the shape
// outlives a grind change that moves every shot time. Pure integer math, no
// globals, no heap.

#include "OpenBrewByWeightShotCurve.h"

#include <algorithm>

namespace openbrewbyweight {
namespace predictor {

constexpr uint8_t FLOW_SHAPE_NODES = 6;  // at 2/8, 3/8 .. 7/8 of the target
constexpr uint8_t FLOW_SHAPE_SHOTS = 5;
constexpr uint8_t FLOW_SHAPE_MIN_SHOTS = 3;
constexpr int32_t FLOW_SHAPE_MIN_PERMILLE = 200;
constexpr int32_t FLOW_SHAPE_MAX_PERMILLE = 3000;
constexpr int32_t FLOW_SHAPE_MIN_LEFT_CG = 100;

struct FlowShape {
  int16_t kPermille[FLOW_SHAPE_NODES] = {};  // 0 = not learned
};

// One finished shot's k at each node, 0 where it has none; false if it has
// none at all. The flow is the slope over the rate estimator's window. Time
// and weight left run to the last sample before the stop, not to the stop,
// which a slow scale never sees. A segment break may hide a weight step, so
// what came before the last one does not count.
inline bool flowShapeRow(const ShotCurveRecord &curve, int32_t goalDg,
                         int16_t (&row)[FLOW_SHAPE_NODES]) {
  if (!shotCurveEventPresent(curve.firstDrop) || !shotCurveEventPresent(curve.ended)) return false;
  struct {
    int32_t atMs, weightCg, rateX100;
  } nodes[FLOW_SHAPE_NODES];
  uint8_t crossed = 0;
  int32_t atMs = 0, weightCg = 0;
  ShotCurveReader head;
  (void)shotCurveSeek(curve, 0, head);
  ShotCurveReader tail = head;  // the window's oldest sample
  size_t walked = 0;            // points tail has read
  for (size_t i = 0; i < curve.count && head.next() && head.atMs <= curve.ended.atMs; ++i) {
    if (shotCurveHeld(curve, i)) continue;
    if (walked == 0 || shotCurveBreakBefore(curve, i)) {
      tail = head;
      walked = i + 1U;
      crossed = 0;
    }
    for (; shotCurveHeld(curve, walked - 1U) ||
           head.atMs - tail.atMs > corridor::RATE_WINDOW_MS; ++walked)
      (void)tail.next();
    atMs = head.atMs;
    weightCg = head.weightCg;
    const int32_t spanMs = atMs - tail.atMs;
    for (; crossed < FLOW_SHAPE_NODES && atMs >= curve.firstDrop.atMs &&
           weightCg * 8 >= (crossed + 2) * goalDg * 10; ++crossed)
      nodes[crossed] = {atMs, weightCg,
                        spanMs < corridor::RATE_MIN_SPAN_MS
                            ? 0 : (weightCg - tail.weightCg) * 10000 / spanMs};
  }
  bool measured = false;
  for (uint8_t i = 0; i < FLOW_SHAPE_NODES; ++i) {
    row[i] = 0;
    if (i >= crossed || nodes[i].rateX100 < corridor::MIN_PREDICTION_RATE_X100 ||
        weightCg - nodes[i].weightCg < FLOW_SHAPE_MIN_LEFT_CG)
      continue;
    row[i] = static_cast<int16_t>(std::clamp<int64_t>(
        static_cast<int64_t>(nodes[i].rateX100) * (atMs - nodes[i].atMs) /
            ((weightCg - nodes[i].weightCg) * 10),
        FLOW_SHAPE_MIN_PERMILLE, FLOW_SHAPE_MAX_PERMILLE));
    measured = true;
  }
  return measured;
}

// The preset's shape: per node, the median of its newest weight cuts since the
// epoch that have a cached curve. Like the first drop it ignores the window,
// which moves the stop and not the flow. rowAt gives the log oldest first.
template <typename RowAt>
inline FlowShape flowShapeOf(size_t count, RowAt rowAt, const corridor::StatsScope &scope,
                             const ShotCurveCache &curves) {
  int16_t rows[FLOW_SHAPE_SHOTS][FLOW_SHAPE_NODES];
  uint8_t shots = 0;
  for (size_t i = count; i > 0 && shots < FLOW_SHAPE_SHOTS; --i) {
    const corridor::ArrivalRecord r = rowAt(i - 1U);
    if (r.recordId < scope.epoch || !corridor::weightCutReason(r.endReason) ||
        !corridor::sameRecipe(r, scope))
      continue;
    const ShotCurveRecord *curve = curves.findNewestById(r.recordId);
    if (curve != nullptr && flowShapeRow(*curve, r.goalDg, rows[shots])) ++shots;
  }
  FlowShape shape;
  for (uint8_t node = 0; node < FLOW_SHAPE_NODES; ++node) {
    int32_t k[FLOW_SHAPE_SHOTS];
    uint8_t n = 0;
    for (uint8_t shot = 0; shot < shots; ++shot)
      if (rows[shot][node] > 0) k[n++] = rows[shot][node];
    corridor::sortSmall(k, n);
    if (n >= FLOW_SHAPE_MIN_SHOTS)
      shape.kPermille[node] = static_cast<int16_t>(corridor::medianOfSorted(k, n));
    else if (node > 0)  // held past the last node learned
      shape.kPermille[node] = shape.kPermille[node - 1];
  }
  return shape;
}

// k at a weight, interpolated between the nodes; 0 = not learned, or below the
// first node, where the flow is still too young to tell.
inline int32_t flowShapePermille(const FlowShape &shape, int32_t weightDg, int32_t goalDg) {
  if (goalDg <= 0 || weightDg * 4 < goalDg) return 0;
  const int32_t at = std::min<int32_t>(std::min(weightDg, goalDg) * 8000 / goalDg - 2000,
                                       (FLOW_SHAPE_NODES - 1) * 1000);
  const int32_t lo = shape.kPermille[at / 1000];
  if (lo == 0 || at % 1000 == 0) return lo;
  return lo + (shape.kPermille[at / 1000 + 1] - lo) * (at % 1000) / 1000;
}

}  // namespace predictor
}  // namespace openbrewbyweight
