#define OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST
#include "../OpenBrewByWeightBbwLearning.h"
#include "../OpenBrewByWeightBbwQuickStart.h"
#include "../OpenBrewByWeightPersistence.h"
#include "../OpenBrewByWeightShotLog.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace openbrewbyweight;

int main() {
  uint8_t parsedAlgorithm = 2;
  assert(!parseBbwAlgorithm("legacy", parsedAlgorithm));
  assert(!parseBbwAlgorithm("linear_ewma", parsedAlgorithm));
  assert(!parseBbwAlgorithm("regression", parsedAlgorithm));
  assert(!parseBbwAlgorithm(nullptr, parsedAlgorithm));
  assert(parseBbwAlgorithm("corridor", parsedAlgorithm) && parsedAlgorithm == 1);
  assert(bbwAlgorithmVersion(0) == BBW_PROFILE_VERSION &&
         bbwAlgorithmVersion(1) == BBW_PROFILE_VERSION);
  float next = 0;
  assert(bbwEwma::learn(1.5f, 1.7f, 30, true, next));
  assert(std::fabs(next - 1.56f) < 1e-5f);
  assert(!bbwEwma::learn(1.5f, 1.7f, 30, false, next));
  assert(!bbwEwma::learn(1.5f, 7.5f, 10, true, next));
  assert(!bbwEwma::learn(NAN, 1.5f, 30, true, next));
  assert(!bbwEwma::learn(1.5f, 1.5f, 0, true, next));
  for (uint8_t gain : {1, 30, 37, 100}) {
    assert(bbwEwma::learn(1.5f, 1.7f, gain, true, next));
    assert(fabsf(next - (1.5f + gain * .002f)) < 1e-5f);
    uint8_t parsed = 0;
    assert(parseBbwAlphaBaseline(gain / 100.0, parsed) && parsed == gain);
    bbwEwma::Evidence custom;
    uint8_t active = gain;
    for (int i = 0; i < 100; ++i) active = custom.observe(1.5f, 1.5f, active);
    assert(active == gain);  // Equal evidence never replaces a custom incumbent.
    custom = {};
    for (int i = 0; i < 25; ++i) {
      active = custom.observe(3.0f, 1.5f, active);
      if (i < 24) assert(active == gain);
    }
    assert(active == 100);
  }
  for (double invalid : {-1.0, 0.0, 0.001, 0.375, 1.01, double(INFINITY), double(NAN)}) {
    uint8_t parsed = 50;
    assert(!parseBbwAlphaBaseline(invalid, parsed) && parsed == 50);
  }
  assert(bbwEwma::learn(0, -1, 30, true, next) && next == 0);
  assert(bbwEwma::learn(5, 5, 30, true, next) && next == 5);
  bbwEwma::Evidence constant, noisy, changed;
  uint8_t alpha = 30;
  for (int i = 0; i < 100; ++i) assert(constant.observe(1.5f, 1.5f, 30) == 30);
  for (int i = 0; i < 100; ++i) {
    const uint8_t selected = noisy.observe(i % 2 ? 2 : 1, 1.5f, alpha);
    if (i < 24) assert(selected == 30);
    alpha = selected;
  }
  assert(alpha == 10);
  const auto beforeInvalid = noisy;
  assert(noisy.observe(NAN, 1.5f, alpha) == alpha);
  assert(memcmp(&beforeInvalid, &noisy, sizeof(noisy)) == 0);
  alpha = 30;
  for (int i = 0; i < 25; ++i) {
    alpha = changed.observe(3, 1.5f, alpha);
    if (i < 24) assert(alpha == 30);
  }
  assert(alpha == 100);
  assert(changed.anchors[0] < changed.anchors[3]);
  bbwEwma::Evidence noLookAhead;
  assert(noLookAhead.observe(2.5f, 1.5f, 30) == 30);
  for (float anchor : noLookAhead.anchors) assert(anchor == 1.5f);
  // Anchors represent the complete discarded prefix, never a reseeded window.
  bbwEwma::Evidence replay;
  std::vector<float> observations;
  uint8_t replayAlpha = 37;
  for (int n = 0; n < 80; ++n) {
    observations.push_back(1.5f + 0.7f * std::sin(n * .23f));
    replayAlpha = replay.observe(observations.back(), 1.5f, replayAlpha);
    for (int i = 0; i < 5; ++i) {
      const float gain = (i < 4 ? BBW_ALPHA_CANDIDATES[i] : 37) / 100.0f;
      float referenceAnchor = 1.5f;
      for (int j = 0; j <= n - 20; ++j)
        referenceAnchor = bbwEwma::clampOffset(referenceAnchor + gain * (observations[j] - referenceAnchor));
      assert(fabsf(replay.anchors[i] - referenceAnchor) < 1e-6f);
    }
  }

  PersistedSettings settings;
  assert(initializeDefaultSettings(settings));
  for (const auto &preset : settings.presets.presets) {
    assert(preset.bbwEwmaAlpha == 30);
  }
  assert(validPersistedSettings(settings));

  ShotPresetBank bank = settings.presets;
  BbwLearningBank learning;
  auto &state = learning.forPreset(bank.presets[0].id, bank);
  const uint32_t generation = state.generation;
  state.evidence = noisy;
  learning.invalidate(bank.presets[0].id, bank);
  assert(state.generation != generation && state.evidence.count == 0);
  uint8_t duplicate = 0;
  bank.presets[0].bbwAlphaBaseline = 37;
  assert(duplicateShotPreset(bank, bank.presets[0].id, duplicate));
  assert(mutableShotPreset(bank, duplicate)->bbwEwmaAlpha == 30);
  assert(mutableShotPreset(bank, duplicate)->bbwAlphaBaseline == 37);
  uint8_t created = 0;
  assert(createUntitledShotPreset(bank, created));
  assert(findShotPreset(bank, created)->bbwAlphaBaseline == 30);
  assert(restoreFactoryShotPresetValues(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE));
  assert(findShotPreset(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE)->bbwAlphaBaseline == 30);
  assert(learning.forPreset(duplicate, bank).evidence.count == 0);
  state.evidence = noisy;
  unsigned char beforeOther[sizeof(state.evidence)];
  memcpy(beforeOther, &state.evidence, sizeof(beforeOther));
  auto &otherState = learning.forPreset(bank.presets[1].id, bank);
  otherState.evidence.observe(3.0f, 3.10f, 10);
  assert(memcmp(&state.evidence, beforeOther, sizeof(beforeOther)) == 0);
  assert(otherState.evidence.count == 1);

  ShotLogStore store;
  resetShotLogStore(store);
  store.header.count = 1;
  store.header.writeIndex = 1;
  auto &record = store.records[0];
  record.offsetUsedCg = 0;
  record.sideFlags = shotLogPackRating(3, 5);
  record.extractionExtended = 3;
  record.shotType = static_cast<uint8_t>(ShotLogType::AUTO);
  record.cutType = static_cast<uint8_t>(ShotLogCut::LIMIT);
  for (unsigned id = 0; id <= 255; ++id) {
    shotLogSetPresetId(record, static_cast<uint8_t>(id));
    assert(shotLogPresetId(record) == id);
    assert(shotLogType(record) == ShotLogType::AUTO);
    assert(shotLogCut(record) == ShotLogCut::LIMIT);
  }
  for (uint8_t gain = 1; gain <= 100; ++gain) {
    shotLogSetBbw(record, {.algorithm = 1, .version = BBW_PROFILE_VERSION, .alpha = gain,
                           .learningApplied = true});
    for (unsigned id = 0; id <= 255; ++id) {
      shotLogSetPresetId(record, static_cast<uint8_t>(id));
      assert(shotLogBbwAlpha(record) == gain && shotLogPresetId(record) == id);
      assert(shotLogCut(record) == ShotLogCut::LIMIT);
    }
    assert(strcmp(shotLogBbwVersion(record), "1") == 0);
    record.sideFlags = shotLogPackRating(record.sideFlags, 4);
    assert(shotLogRating(record.sideFlags) == 4);
    assert(shotLogFastGuardEnabled(record.sideFlags));
    assert(shotLogSlowExtended(record.extractionExtended));
    assert(shotLogBbwAlpha(record) == gain);
    assert(strcmp(shotLogBbwLearningApplied(record), "true") == 0);
    finalizeShotLogStore(store);
    ShotLogStore decoded = store;
    assert(validShotLogStore(decoded));
    assert(decoded.records[0].offsetUsedCg == 0);
    assert(shotLogPresetId(decoded.records[0]) == 255);
    assert(decoded.records[0].extractionExtended == record.extractionExtended);
    decoded.header.checksum ^= 1;
    assert(!validShotLogStore(decoded));
    decoded.header.checksum ^= 1;
    decoded.header.schemaVersion = 5;
    assert(!validShotLogStore(decoded));
  }
  // Per-protocol sensor-lag priors feed the cut's in-flight lead.
  {
    assert(kScaleProtocolAcaiaLegacy.features.sensorLagMs ==
           kScaleProtocolAcaia.features.sensorLagMs);
    // Every shipping protocol carries a prior: a zero would drop the
    // in-flight lead from that scale's cut.
    for (const ScaleProtocol *protocol : {&kScaleProtocolLmz,
                                          &kScaleProtocolAcaiaLegacy,
                                          &kScaleProtocolAcaia,
                                          &kScaleProtocolGenericFf11,
                                          &kScaleProtocolFelicita,
                                          &kScaleProtocolEclair,
                                          &kScaleProtocolDecent,
                                          &kScaleProtocolDifluid,
                                          &kScaleProtocolMyscale,
                                          &kScaleProtocolWeighMyBru,
                                          &kScaleProtocolVaria,
                                          &kScaleProtocolEureka}) {
      assert(protocol->features.sensorLagMs >= 200 &&
             protocol->features.sensorLagMs <= 1000);
    }
  }

  // Drip quick start: the first shot sets the drip, the second the mean of
  // both, and the third the median of the three.
  {
    ShotPresetBank bank;
    seedDefaultShotPresetBank(bank);
    const uint8_t id = bank.presets[0].id;
    QuickStartRecord record;
    int16_t jump = -1;
    assert(!observeQuickStart(record, bank, id, {50, 1}, jump));  // never armed
    armQuickStart(record, bank, id, {1.2f, 40});
    assert(observeQuickStart(record, bank, id, {48, 40}, jump) && jump == 48);
    assert(observeQuickStart(record, bank, id, {53, 41}, jump) && jump == 50);
    assert(observeQuickStart(record, bank, id, {51, 42}, jump) && jump == 51);
    const QuickStartEntry *entry = quickStartEntry(record, bank, id, false);
    assert(entry != nullptr && entry->state == static_cast<uint8_t>(QuickStartState::APPLIED) &&
           entry->setCg == 120 && entry->setAtId == 40 && entry->quickCg == 51 &&
           entry->quickAtId == 42);
    assert(!observeQuickStart(record, bank, id, {50, 43}, jump));  // decided once
    // Shots that disagree still leave the median, and say so.
    armQuickStart(record, bank, id, {1.2f, 50});
    assert(observeQuickStart(record, bank, id, {63, 50}, jump) && jump == 63);
    assert(observeQuickStart(record, bank, id, {-5, 50}, jump) && jump == 29);
    assert(observeQuickStart(record, bank, id, {10, 50}, jump) && jump == 10);
    assert(entry->state == static_cast<uint8_t>(QuickStartState::DISAGREED) &&
           entry->quickCg == 10);
    // One odd shot never decides, whether it comes first, second or third.
    for (const std::array<int16_t, 3> &shots :
         {std::array<int16_t, 3>{150, 30, 32}, {30, 150, 32}, {30, 32, 150}}) {
      armQuickStart(record, bank, id, {0.1f, 55});
      for (const int16_t cg : shots) assert(observeQuickStart(record, bank, id, {cg, 55}, jump));
      assert(jump == 32);
    }
    // The verdict turns at 0.40 g.
    for (const int16_t last : {int16_t{70}, int16_t{71}}) {
      armQuickStart(record, bank, id, {0.1f, 58});
      for (const int16_t cg : {int16_t{30}, int16_t{50}, last})
        assert(observeQuickStart(record, bank, id, {cg, 58}, jump));
      assert(jump == 50 && entry->state == static_cast<uint8_t>(
          last == 70 ? QuickStartState::APPLIED : QuickStartState::DISAGREED));
    }
    // Raw observations decide; the drip itself never goes below zero.
    armQuickStart(record, bank, id, {0.5f, 60});
    for (const int16_t cg : {-10, -20})
      assert(observeQuickStart(record, bank, id, {cg, 60}, jump) && jump == 0);
    assert(observeQuickStart(record, bank, id, {-15, 62}, jump) && jump == 0);
    // A damaged count can never index past the three observations.
    quickStartEntry(record, bank, id, false)->state = static_cast<uint8_t>(QuickStartState::ARMED);
    assert(!observeQuickStart(record, bank, id, {50, 63}, jump));
    // Any preset without history is due, whichever it is: never quick started,
    // still at its starting drip and with no shot behind it.
    for (uint8_t i = 0; i < bank.count; ++i) {
      ShotPreset &preset = bank.presets[i];
      QuickStartRecord none;
      assert(quickStartDue(none, bank, preset, 0));
      assert(!quickStartDue(none, bank, preset, 1));
      QuickStartRecord had;
      armQuickStart(had, bank, preset.id, {preset.bbwEwmaOffsetG, 0});
      assert(!quickStartDue(had, bank, preset, 0));
      const float start = preset.bbwEwmaOffsetG;
      preset.bbwEwmaOffsetG = start + 0.2f;
      assert(!quickStartDue(none, bank, preset, 0));
      preset.bbwEwmaOffsetG = start;
    }
    // A fresh install quick starts every brew-by-weight preset, not Manual.
    const QuickStartRecord fresh = armedQuickStart(bank);
    for (uint8_t i = 0; i < bank.count; ++i) {
      QuickStartRecord copy = fresh;
      const QuickStartEntry *e = quickStartEntry(copy, bank, bank.presets[i].id, false);
      assert((e != nullptr && e->state == static_cast<uint8_t>(QuickStartState::ARMED) &&
              e->setAtId == 0) == bank.presets[i].brewByWeight);
    }
    // The record round-trips through NVS; a damaged one is rejected.
    QuickStartRecord loaded;
    assert(saveQuickStart(record) && loadQuickStart(loaded));
    assert(memcmp(loaded.entries, record.entries, sizeof(record.entries)) == 0);
    loaded.checksum ^= 1;
    assert(!validQuickStart(loaded));
    // Boot: fresh settings or no record (fresh install, factory reset) arm;
    // a normal boot keeps the stored record.
    QuickStartRecord booted;
    assert(bootQuickStart(booted, true, bank, &record));
    assert(memcmp(&booted, &fresh, sizeof(booted)) == 0);
    assert(bootQuickStart(booted, false, bank, nullptr));
    assert(memcmp(&booted, &fresh, sizeof(booted)) == 0);
    assert(!bootQuickStart(booted, false, bank, &record));
    assert(memcmp(&booted, &record, sizeof(booted)) == 0);
    // A lost record never quick starts a preset whose drip already learned.
    ShotPresetBank trained = bank;
    trained.presets[0].bbwEwmaOffsetG += 0.2f;
    assert(bootQuickStart(booted, false, trained, nullptr));
    for (uint8_t i = 0; i < trained.count; ++i)
      assert((quickStartEntry(booted, trained, trained.presets[i].id, false) != nullptr) ==
             (i != 0 && trained.presets[i].brewByWeight));
    // Status JSON: no markers, an empty history and a buffer too small.
    ControlStatusSnapshot fields;
    char json[512];
    assert(formatDripChartJson(json, sizeof(json), fields) > 0);
    assert(strstr(json, "\"bbwRecentAfterSet\":-1,\"bbwRecentAfterQuick\":-1,\"bbwRecentG\":[]") != nullptr);
    assert(formatDripChartJson(json, 40, fields) == 0);
    // A trained shot keeps a negative value; a skipped one below zero is null,
    // and so is a yield the shot never measured.
    fields.bbwRecentCount = 3;
    fields.bbwRecentSkipped = 6;
    fields.bbwRecent[0] = {1, 1, 1800000000U, 285, 360, -1, 3640, 20, 0};
    fields.bbwRecent[1] = {2, 2, 0, 250, 360, -80, SHOT_LOG_WEIGHT_MISSING, 20, 3};
    fields.bbwRecent[2].neededCg = 320;
    assert(formatDripChartJson(json, sizeof(json), fields) > 0);
    assert(strstr(json, "\"bbwRecentG\":[-0.01,null,3.20]") != nullptr);
    assert(strstr(json, "\"bbwRecentNote\":[0,3,0],\"bbwRecentShot\":[[1,1800000000,285,3640,"
                        "360,20],[2,0,250,null,360,20],[0,0,0,0,0,0]]") != nullptr);
  }

  // Drip learning memory: exact NVS round trip, damaged or foreign records
  // rejected, and stale entries (deleted preset, moved drip) dropped.
  {
    ShotPresetBank bank;
    seedDefaultShotPresetBank(bank);
    BbwLearningBank memory;
    BbwLearningBank::State &a = memory.forPreset(bank.presets[0].id, bank);
    BbwLearningBank::State &b = memory.forPreset(bank.presets[1].id, bank);
    for (const float observation : {0.71f, 0.6943f, 0.73f}) a.evidence.observe(observation, 0.7f, 30);
    a.pendingOutlier = true;
    a.pendingCg = 131;
    b.evidence.observe(0.42f, 0.4f, 50);
    BbwLearningRecord record;
    BbwLearningRecord loaded;
    assert(loadBbwLearning(loaded) == SettingsBlobLoad::MISSING);
    snapshotBbwLearning(record, memory, bank);
    assert(saveBbwLearning(record) && loadBbwLearning(loaded) == SettingsBlobLoad::LOADED);
    BbwLearningBank restarted;
    assert(restoreBbwLearning(restarted, loaded, bank) == 2);
    const BbwLearningBank::State &a2 = restarted.forPreset(bank.presets[0].id, bank);
    assert(a2.pendingOutlier && a2.pendingCg == 131 && a2.generation != 0);
    assert(memcmp(a2.evidence.observations, a.evidence.observations,
                  sizeof(a.evidence.observations)) == 0 &&
           memcmp(a2.evidence.anchors, a.evidence.anchors, sizeof(a.evidence.anchors)) == 0 &&
           a2.evidence.count == 3 && a2.evidence.position == 3 &&
           a2.evidence.initialAlpha == 30);
    assert(restarted.forPreset(bank.presets[1].id, bank).evidence.count == 1);
    // A drip that moved without the record, or a deleted preset, drops it.
    ShotPresetBank moved = bank;
    moved.presets[1].bbwEwmaOffsetG += 0.01f;
    BbwLearningBank partial;
    assert(restoreBbwLearning(partial, loaded, moved) == 1);
    assert(partial.forPreset(bank.presets[1].id, moved).evidence.count == 0);
    BbwLearningRecord gone = loaded;
    gone.entries[0].presetId = 200;  // no such preset
    BbwLearningBank none;
    assert(restoreBbwLearning(none, gone, bank) == 1);
    // A damaged, foreign-version or out-of-window record is never loaded.
    for (int damage = 0; damage < 3; ++damage) {
      BbwLearningRecord bad = record;
      if (damage == 0) bad.entries[0].pendingCg ^= 1;
      if (damage == 1) bad.version = BBW_LEARNING_VERSION + 1;
      if (damage == 2) bad.entries[0].evidence.position = bbwEwma::Evidence::WINDOW;
      if (damage != 0) bad.checksum = bbwLearningChecksum(bad);
      assert(!validBbwLearning(bad));
    }
    BbwLearningRecord foreign = record;
    foreign.version = BBW_LEARNING_VERSION + 1;
    foreign.checksum = bbwLearningChecksum(foreign);
    assert(saveSettingsBlob(NvsSubsystem::SETTINGS, BBW_LEARNING_KEY, foreign));
    assert(loadBbwLearning(loaded) == SettingsBlobLoad::INVALID);
    assert(std::all_of(std::begin(loaded.entries), std::end(loaded.entries),
                       [](const BbwLearningEntry &entry) { return entry.presetId == 0; }));
  }

  std::cout << "BBW numeric, adaptation, state, and history checks passed\n";
}
