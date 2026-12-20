// Flow shape kernel: one shot's row, the preset's medians and the lookup.
#include "../OpenBrewByWeightFlowShape.h"
#include "shot_curve_test_helpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace openbrewbyweight;
using namespace openbrewbyweight::predictor;

namespace {

int failures = 0;

#define CHECK(condition)                                                     \
  do {                                                                       \
    if (!(condition)) {                                                      \
      ++failures;                                                            \
      std::cerr << __func__ << ":" << __LINE__ << ": check failed: "         \
                << #condition << "\n";                                       \
    }                                                                        \
  } while (false)

using Row = std::array<int, FLOW_SHAPE_NODES>;
constexpr int32_t kGoalDg = 360;
constexpr int32_t kDropMs = 5000;

// A shot that reaches 36 g at 25 s at a constant 1.8 g/s.
int32_t steadyCg(int32_t atMs) { return atMs < kDropMs ? 0 : (atMs - kDropMs) * 180 / 1000; }

// The curve of weightCg(t) sampled every stepMs, stopped at endMs, with 3 s of
// drips that add 2 g after it.
template <typename Weight>
ShotCurveRecord curveOf(Weight weightCg, int32_t endMs = 25000, int32_t stepMs = 100) {
  ShotCurveRecord curve = emptyShotCurveRecord();
  curve.shotId = 1;
  for (int32_t t = 0; t <= endMs + 3000; t += stepMs)
    CHECK(appendShotCurvePoint(
        curve, static_cast<int16_t>(t <= endMs ? weightCg(t) : weightCg(endMs) + 200),
        static_cast<uint32_t>(t), false));
  curve.firstDrop = {kDropMs, 0};
  curve.ended = {static_cast<uint16_t>(endMs), static_cast<int16_t>(weightCg(endMs))};
  return curve;
}

Row rowOf(const ShotCurveRecord &curve, int32_t goalDg = kGoalDg) {
  int16_t row[FLOW_SHAPE_NODES];
  std::fill(std::begin(row), std::end(row), int16_t{-1});
  Row out{};
  if (flowShapeRow(curve, goalDg, row)) std::copy(std::begin(row), std::end(row), out.begin());
  return out;
}

bool near(const Row &row, const Row &expected, int tolerance) {
  for (size_t i = 0; i < row.size(); ++i)
    if (std::abs(row[i] - expected[i]) > tolerance) return false;
  return true;
}

constexpr Row kSteady = {1000, 1000, 1000, 1000, 1000, 1000};

void testConstantFlowGives1000() {
  // Also fails if the drips after the stop count as weight or time left.
  CHECK(near(rowOf(curveOf(steadyCg)), kSteady, 5));
  // Half the flow, twice the time: grind cancels.
  CHECK(near(rowOf(curveOf([](int32_t t) { return steadyCg(t) / 2; }, 45000)), kSteady, 5));
}

// 2.7 g/s to half the target, then 0.9 g/s.
ShotCurveRecord halvingCurve() {
  return curveOf([](int32_t t) {
    return t < kDropMs ? 0 : t < 11667 ? (t - kDropMs) * 27 / 100 : 1800 + (t - 11667) * 9 / 100;
  }, 31667);
}

void testRisingAndDecliningFlow() {
  // W grows as t^2: at W = x * target the flow of the last 3 s is
  // (2u - 3) a, so k = (2u - 3)(U - u) / (U^2 - u^2) = (2u - 3) / (U + u).
  const Row rising = rowOf(curveOf([](int32_t t) {
    return t < kDropMs ? 0 : (t - kDropMs) / 100 * ((t - kDropMs) / 100) * 9 / 100;
  }));
  for (int i = 0; i < FLOW_SHAPE_NODES; ++i) {
    const double u = 20.0 * std::sqrt((i + 2) / 8.0);
    CHECK(std::abs(rising[static_cast<size_t>(i)] - 1000.0 * (2 * u - 3) / (20 + u)) < 15);
  }
  // At 9 g, 2.7 g/s with 27 g and 23.3 s left; at 31.5 g the flow has settled.
  const Row falling = rowOf(halvingCurve());
  CHECK(std::abs(falling[0] - 2333) < 15 && std::abs(falling[5] - 1000) < 15);
}

void testASlowScaleMeasuresToItsLastSample() {
  // 2 Hz, stopped 400 ms after the last sample: measured to the stop, every
  // node would read 2 to 16 % high.
  CHECK(near(rowOf(curveOf(steadyCg, 25400, 500)), kSteady, 15));
}

void testHeldPointsDoNotCount() {
  // A press of +50 g held by the touch classifier for a second.
  ShotCurveRecord pressed = emptyShotCurveRecord(), skipped = emptyShotCurveRecord();
  for (int32_t t = 0; t <= 25000; t += 100) {
    const bool held = t >= 6500 && t < 7500;
    CHECK(appendShotCurvePoint(pressed, static_cast<int16_t>(steadyCg(t) + (held ? 5000 : 0)),
                               static_cast<uint32_t>(t), false, held));
    if (!held)
      CHECK(appendShotCurvePoint(skipped, static_cast<int16_t>(steadyCg(t)),
                                 static_cast<uint32_t>(t), false));
  }
  pressed.firstDrop = skipped.firstDrop = {kDropMs, 0};
  pressed.ended = skipped.ended = {25000, 3600};
  // The window of 2/8, crossed at 10 s, would start inside the press.
  CHECK(rowOf(pressed) == rowOf(skipped) && near(rowOf(pressed), kSteady, 5));
}

// The steady shot with extraCg(t) added, a segment break wherever it changes.
template <typename Extra>
ShotCurveRecord steppedCurve(Extra extraCg) {
  ShotCurveRecord curve = emptyShotCurveRecord();
  for (int32_t t = 0; t <= 25000; t += 100)
    CHECK(appendShotCurvePoint(curve, static_cast<int16_t>(steadyCg(t) + extraCg(t)),
                               static_cast<uint32_t>(t), extraCg(t) != extraCg(t - 100)));
  curve.firstDrop = {kDropMs, 0};
  curve.ended = {25000, 3600};
  return curve;
}

void testABreakDropsTheNodesBeforeIt() {
  // +4 g between 3/8 (12.5 s) and 4/8, which the step itself crosses: the
  // weight left of the first nodes is wrong, and 4/8 has no flow yet. 5/8
  // comes 1.8 s after the break, short of the 2 s a slope needs.
  const Row step = rowOf(steppedCurve([](int32_t t) { return t >= 13500 ? 400 : 0; }));
  CHECK(near(step, {0, 0, 0, 0, 1000, 1000}, 5));
  // A load that comes and goes: the nodes it crossed count again after it.
  const Row load = rowOf(steppedCurve([](int32_t t) { return t >= 8000 && t < 9500 ? 2500 : 0; }));
  CHECK(near(load, {0, 1000, 1000, 1000, 1000, 1000}, 5));
}

void testOnlyWeightAfterTheFirstDropCounts() {
  ShotCurveRecord cup = curveOf([](int32_t t) { return t >= 1000 && t < 3000 ? 3000 : steadyCg(t); });
  CHECK(near(rowOf(cup), kSteady, 5));
  ShotCurveRecord curve = curveOf(steadyCg);
  curve.firstDrop = missingShotCurveEvent();
  CHECK(rowOf(curve) == Row{});
  curve = curveOf(steadyCg);
  curve.ended = missingShotCurveEvent();
  CHECK(rowOf(curve) == Row{});
  CHECK(rowOf(emptyShotCurveRecord()) == Row{});
}

void testLimits() {
  // 0.4 g/s to 9 g, then 10 g/s; and 4 g/s, then 0.5 g/s.
  const Row surge = rowOf(curveOf([](int32_t t) {
    return t < kDropMs ? 0 : t < 27500 ? (t - kDropMs) / 25 : 900 + (t - 27500);
  }, 30200));
  CHECK(surge[0] == FLOW_SHAPE_MIN_PERMILLE);
  const Row stall = rowOf(curveOf([](int32_t t) {
    return t < kDropMs ? 0 : t < 7250 ? (t - kDropMs) * 2 / 5 : 900 + (t - 7250) / 20;
  }, 50000));
  CHECK(stall[0] == FLOW_SHAPE_MAX_PERMILLE);
  // Below 0.3 g/s the predictor has no forecast, so a node teaches nothing.
  const Row trickle = rowOf(curveOf([](int32_t t) {
    return t < kDropMs ? 0 : t < 50000 ? (t - kDropMs) / 50 : 900 + (t - 50000) * 27 / 50;
  }, 55000));
  CHECK(trickle[0] == 0 && trickle[5] > 0);
}

corridor::ArrivalRecord shotRow(uint32_t id) {
  corridor::ArrivalRecord r;
  r.recordId = id;
  r.presetId = 1;
  r.endReason = static_cast<uint8_t>(EndReason::SCALE_THRESHOLD);
  r.goalDg = kGoalDg;
  return r;
}

constexpr corridor::StatsScope kScope{
    .presetId = 1, .epoch = 1, .fastBeforeMs = 27000, .slowAfterMs = 36000, .goalDg = kGoalDg};

FlowShape shapeOf(const std::vector<corridor::ArrivalRecord> &rows, const ShotCurveCache &curves,
                  const corridor::StatsScope &scope = kScope) {
  return flowShapeOf(rows.size(), [&rows](size_t i) { return rows[i]; }, scope, curves);
}

ShotCurveCache &emptyCache() {
  static ShotCurveCache curves;
  curves.clear();
  return curves;
}

void appendCurve(ShotCurveCache &curves, uint32_t id, ShotCurveRecord curve) {
  curve.shotId = id;
  CHECK(curves.append(curve));
}

void testMedianOfTheNewestFive() {
  ShotCurveCache &curves = emptyCache();
  std::vector<corridor::ArrivalRecord> rows;
  const auto add = [&](const ShotCurveRecord &curve) {
    rows.push_back(shotRow(static_cast<uint32_t>(rows.size() + 1U)));
    appendCurve(curves, rows.back().recordId, curve);
  };
  const ShotCurveRecord steady = curveOf(steadyCg), outlier = halvingCurve();
  add(outlier);
  add(outlier);
  CHECK(shapeOf(rows, curves).kPermille[0] == 0);
  add(outlier);
  CHECK(shapeOf(rows, curves).kPermille[0] > 2300);
  // Two outliers in the newest five do not move the median; the third, sixth
  // from the end, no longer counts.
  for (int i = 0; i < 3; ++i) add(steady);
  CHECK(std::abs(shapeOf(rows, curves).kPermille[0] - 1000) <= 5);
  add(outlier);
  add(outlier);
  CHECK(std::abs(shapeOf(rows, curves).kPermille[0] - 1000) <= 5);
  add(outlier);
  CHECK(shapeOf(rows, curves).kPermille[0] > 2300);
}

void testAdmission() {
  const auto learns = [](auto &&change, uint32_t epoch = 10) {
    ShotCurveCache &curves = emptyCache();
    std::vector<corridor::ArrivalRecord> rows;
    for (uint32_t id = 10; id < 13; ++id) {
      rows.push_back(shotRow(id));
      appendCurve(curves, id, curveOf(steadyCg));
    }
    change(rows[0]);
    return shapeOf(rows, curves, {.presetId = 1, .epoch = epoch, .fastBeforeMs = 27000,
                                  .slowAfterMs = 36000, .goalDg = kGoalDg}).kPermille[0] != 0;
  };
  using Shot = corridor::ArrivalRecord;
  CHECK(learns([](Shot &) {}));
  // The window moves the stop, not the flow; a target within 1 g is the same.
  CHECK(learns([](Shot &r) { r.fastBeforeMs = 20000; r.slowAfterMs = 25000; }));
  CHECK(learns([](Shot &r) { r.goalDg = kGoalDg - 10; }));
  CHECK(!learns([](Shot &r) { r.goalDg = kGoalDg - 11; }));
  CHECK(learns([](Shot &r) {
    r.endReason = static_cast<uint8_t>(EndReason::SLOW_EXTRACTION_MIN_WEIGHT);
  }));
  CHECK(!learns([](Shot &r) { r.endReason = static_cast<uint8_t>(EndReason::ACTIVATOR); }));
  CHECK(!learns([](Shot &r) { r.presetId = 2; }));
  CHECK(!learns([](Shot &) {}, 11));  // Relearn after the first one
  CHECK(!learns([](Shot &r) { r.verdict = corridor::VERDICT_CHANNELING_BIT; }));
  CHECK(!learns([](Shot &r) { r.verdict = corridor::VERDICT_BLIND_BIT; }));
  CHECK(!learns([](Shot &r) { r = Shot{}; }));  // how the log reads a bad shot
}

void testAShotWithoutACurveYieldsToAnOlderOne() {
  ShotCurveCache &curves = emptyCache();
  std::vector<corridor::ArrivalRecord> rows;
  for (uint32_t id = 1; id <= 9; ++id) {
    rows.push_back(shotRow(id));
    ShotCurveRecord curve = curveOf(steadyCg);
    if (id == 9) curve.firstDrop = missingShotCurveEvent();
    if (id % 2 == 1) appendCurve(curves, id, curve);
  }
  // Curves 1, 3, 5, 7 and the useless 9; none is cached for 2, 4, 6 and 8.
  CHECK(shapeOf(rows, curves).kPermille[0] != 0);
  CHECK(curves.removeById(1) && shapeOf(rows, curves).kPermille[0] != 0);
  CHECK(curves.removeById(3) && shapeOf(rows, curves).kPermille[0] == 0);
  CHECK(curves.findNewestById(3) == nullptr && curves.findNewestById(5)->shotId == 5 &&
        curves.findNewestById(6) == nullptr && curves.findNewestById(9)->shotId == 9 &&
        curves.findNewestById(10) == nullptr && curves.findNewestById(0) == nullptr);
  CHECK(emptyCache().findNewestById(5) == nullptr);
}

void testASmallTargetHoldsItsLastNode() {
  // An 8 g target stopped at 7.5 g: 7/8 has under 1 g left, so it has no k.
  const ShotCurveRecord curve = curveOf([](int32_t t) { return steadyCg(t) * 750 / 3600; });
  const Row row = rowOf(curve, 80);
  CHECK(row[4] > 0 && row[5] == 0);
  ShotCurveCache &curves = emptyCache();
  std::vector<corridor::ArrivalRecord> rows;
  for (uint32_t id = 1; id <= 3; ++id) {
    rows.push_back(shotRow(id));
    rows.back().goalDg = 80;
    appendCurve(curves, id, curve);
  }
  corridor::StatsScope scope = kScope;
  scope.goalDg = 80;
  const FlowShape shape = shapeOf(rows, curves, scope);
  CHECK(shape.kPermille[4] == row[4] && shape.kPermille[5] == row[4]);
  CHECK(flowShapePermille(shape, 75, 80) == row[4]);
}

void testLookup() {
  FlowShape shape;
  CHECK(flowShapePermille(shape, 200, 360) == 0);
  const int16_t k[FLOW_SHAPE_NODES] = {500, 700, 800, 600, 1000, 1200};
  std::copy(std::begin(k), std::end(k), shape.kPermille);
  CHECK(flowShapePermille(shape, 89, 360) == 0 && flowShapePermille(shape, 90, 360) == 500);
  for (int i = 0; i < FLOW_SHAPE_NODES; ++i)
    CHECK(flowShapePermille(shape, 45 * (i + 2), 360) == k[i]);
  CHECK(flowShapePermille(shape, 100, 320) == 600);  // halfway from 2/8 to 3/8
  CHECK(flowShapePermille(shape, 180 + 9, 360) == 760);  // a fifth of the way down
  CHECK(flowShapePermille(shape, 340, 360) == 1200 && flowShapePermille(shape, 900, 360) == 1200);
  CHECK(flowShapePermille(shape, -20, 360) == 0 && flowShapePermille(shape, 100, 0) == 0);
  // Not learned at 2/8: no k until the first node that has one.
  shape.kPermille[0] = 0;
  CHECK(flowShapePermille(shape, 130, 360) == 0 && flowShapePermille(shape, 135, 360) == 700);
}

}  // namespace

int main() {
  testConstantFlowGives1000();
  testRisingAndDecliningFlow();
  testASlowScaleMeasuresToItsLastSample();
  testHeldPointsDoNotCount();
  testABreakDropsTheNodesBeforeIt();
  testOnlyWeightAfterTheFirstDropCounts();
  testLimits();
  testMedianOfTheNewestFive();
  testAdmission();
  testAShotWithoutACurveYieldsToAnOlderOne();
  testASmallTargetHoldsItsLastNode();
  testLookup();
  if (failures != 0) {
    std::cerr << failures << " flow shape check(s) failed\n";
    return 1;
  }
  std::cout << "flow shape host test passed\n";
  return 0;
}
