// Power cuts during a dual-slot store save (flashStoreStep): a simulated NOR
// flash loses power at every erase and program operation, before it, halfway
// through it and right after it, and the next boot must find the log of the
// last completed save, then save the change again over whatever was left.
#include "persistence_host_stubs.h"
#include "../OpenBrewByWeightShotLog.h"

#include <iostream>
#include <memory>
#include <vector>

using namespace openbrewbyweight;

namespace {

int failures = 0;
#define CHECK(expression)                                                          \
  do {                                                                             \
    if (!(expression)) {                                                           \
      std::cerr << __FILE__ << ':' << __LINE__ << " CHECK failed: " << #expression \
                << '\n';                                                           \
      ++failures;                                                                  \
    }                                                                              \
  } while (false)

struct Log : ShotLog {
  using ShotLog::prepareSave;
  using ShotLog::savedGeneration_;
  using ShotLog::store_;
};
constexpr size_t SLOT = Log::kEraseBytes;

enum class Cut { BEFORE, HALFWAY, AFTER };

struct Flash {
  std::vector<uint8_t> bytes = std::vector<uint8_t>(2 * SLOT, 0xFF);
  size_t operations = 0, erases = 0, cutAt = SIZE_MAX;
  Cut cut = Cut::BEFORE;
  bool dead = false, programmedTwice = false;

  // How much of an operation of `length` bytes takes effect.
  size_t applied(size_t length) {
    if (dead) return 0;
    if (operations++ != cutAt) return length;
    dead = true;
    return cut == Cut::BEFORE ? 0 : cut == Cut::HALFWAY ? length / 2 : length;
  }
  bool erase(size_t offset) {
    CHECK(offset % FLASH_IO_SECTOR_BYTES == 0);
    ++erases;
    memset(&bytes[offset], 0xFF, applied(FLASH_IO_SECTOR_BYTES));
    return !dead;
  }
  bool write(size_t offset, const uint8_t *source, size_t length) {
    CHECK(length > 0 && length <= FLASH_IO_CHUNK_BYTES);
    const size_t count = applied(length);
    for (size_t i = 0; i < count; ++i) {
      programmedTwice |= bytes[offset + i] != 0xFF;
      bytes[offset + i] &= source[i];
    }
    return !dead;
  }
  bool same(size_t offset, const uint8_t *source, size_t length) {
    return memcmp(&bytes[offset], source, length) == 0;
  }
};

const ShotLogStore &slotOf(const Flash &flash, size_t slot) {
  return *reinterpret_cast<const ShotLogStore *>(&flash.bytes[slot * SLOT]);
}

// The slot a boot would load, or -1.
int bootSlot(const Flash &flash) {
  const DualSlotChoice choice = chooseNewerRevision(
      validShotLogStore(slotOf(flash, 0)), slotOf(flash, 0).header.generation,
      validShotLogStore(slotOf(flash, 1)), slotOf(flash, 1).header.generation);
  return choice == DualSlotChoice::NONE ? -1 : choice == DualSlotChoice::SECOND ? 1 : 0;
}

// Saves an image of `log` the way the worker does; false once the power is cut.
bool save(Flash &flash, Log &log, const Log &live) {
  log = live;
  log.prepareSave();
  const int active = bootSlot(flash);
  FlashStoreTransaction tx;
  beginFlashStoreTransaction(tx, {.targetOffset = active == 0 ? SLOT : 0,
                                  .headerBytes = DualSlotFlashLogTraits<ShotLogStore>::kHeaderBytes,
                                  .totalBytes = sizeof(ShotLogStore)});
  FlashStoreStepResult result = FlashStoreStepResult::MORE;
  while (result == FlashStoreStepResult::MORE)
    result = flashStoreStep(flash, reinterpret_cast<const uint8_t *>(&log.store_), tx);
  return result == FlashStoreStepResult::COMPLETE;
}

bool holds(const Flash &flash, const Log &log) {
  const int slot = bootSlot(flash);
  return slot >= 0 && memcmp(&slotOf(flash, static_cast<size_t>(slot)), &log.store_,
                             sizeof(ShotLogStore)) == 0;
}

void append(Log &log, unsigned count) {
  for (unsigned i = 0; i < count; ++i) {
    ShotLogRecord record = {};
    record.durationDs = static_cast<uint16_t>(200 + log.nextRecordId() % 100);
    record.actualWeightCg = 3600;
    CHECK(log.append(record, false));
  }
}

// Saves `live` after `change`, cutting the power at every operation of it.
// Returns how many sectors the uninterrupted save erased.
template <typename Change>
size_t cutEverywhere(Flash &flash, Log &live, Change change) {
  auto before = std::make_unique<Log>(live), image = std::make_unique<Log>();
  before->prepareSave();
  before->store_ = slotOf(flash, static_cast<size_t>(bootSlot(flash)));
  change(live);
  CHECK(live.store_.header.generation != live.savedGeneration_);

  Flash whole = flash;
  whole.operations = whole.erases = 0;
  CHECK(save(whole, *image, live) && holds(whole, *image) && !whole.programmedTwice);
  const uint32_t generation = live.store_.header.generation;
  CHECK(image->store_.header.generation == generation);
  for (size_t at = 0; at < whole.operations; ++at) {
    // A whole rewrite repeats the same steps: its ends and a sample suffice.
    if (at > 8 && at + 8 < whole.operations && whole.operations > 40 && at % 13 != 0) continue;
    for (const Cut cut : {Cut::BEFORE, Cut::HALFWAY, Cut::AFTER}) {
      Flash cutFlash = flash;
      cutFlash.operations = 0;
      cutFlash.cutAt = at;
      cutFlash.cut = cut;
      CHECK(!save(cutFlash, *image, live));
      // Only a header that reached the flash whole may carry the change.
      const bool committed = at + 1 == whole.operations && cut == Cut::AFTER;
      CHECK(holds(cutFlash, committed ? *image : *before));
      if (committed) continue;
      // The next boot saves over the leftovers.
      cutFlash.cutAt = SIZE_MAX;
      cutFlash.dead = false;
      CHECK(save(cutFlash, *image, live) && holds(cutFlash, *image));
      CHECK(!cutFlash.programmedTwice);
      if (failures > 20) return 0;
    }
  }
  flash = whole;
  live.savedGeneration_ = generation;
  return whole.erases;
}

}  // namespace

int main() {
  constexpr size_t ALL = SLOT / FLASH_IO_SECTOR_BYTES;
  Flash flash;
  auto live = std::make_unique<Log>(), image = std::make_unique<Log>();
  CHECK(live->load());
  append(*live, 500);
  CHECK(save(flash, *image, *live) && holds(flash, *image));
  live->savedGeneration_ = live->store_.header.generation;

  // The other slot is empty: everything is written once.
  CHECK(cutEverywhere(flash, *live, [](Log &log) { append(log, 1); }) == ALL);
  // From then on a stored shot costs the header's sector, the one or two of
  // the records since that slot's last save, and the marks'.
  for (int i = 0; i < 3; ++i)
    CHECK(cutEverywhere(flash, *live, [](Log &log) { append(log, 1); }) <= 4);
  // A shot that crosses into the next sector.
  CHECK(cutEverywhere(flash, *live, [](Log &log) { append(log, 31); }) <= 5);
  // A rating touches its own record's sectors.
  CHECK(cutEverywhere(flash, *live, [](Log &log) { CHECK(log.updateRating({7, 4}, false)); }) <= 6);
  // A deletion moves every later record.
  CHECK(cutEverywhere(flash, *live, [](Log &log) {
    CHECK(log.removeById(400, false));
    log.noteDeleted(400);
  }) < ALL);
  // A full ring is stored oldest first, so each shot moves every record.
  append(*live, 600);
  CHECK(save(flash, *image, *live));
  live->savedGeneration_ = live->store_.header.generation;
  CHECK(cutEverywhere(flash, *live, [](Log &log) { append(log, 1); }) <= ALL);
  CHECK(cutEverywhere(flash, *live, [](Log &log) { CHECK(log.clear(false, true)); }) <= ALL);

  // Saving again without a change still beats the active slot.
  CHECK(save(flash, *image, *live) && holds(flash, *image));
  CHECK(image->store_.header.generation == live->store_.header.generation + 1);

  if (failures == 0) std::cout << "flash store power cuts: ok\n";
  return failures == 0 ? 0 : 1;
}
