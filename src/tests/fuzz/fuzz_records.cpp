// F6: records read back from flash, which a power loss or worn sector can
// leave torn: the settings blob (decode, then encode and decode again must be
// stable), a shot curve section, and the binary audit extensions with the
// text they render into the Web UI log.

#include "OpenBrewByWeightLinkAudit.h"
#include "OpenBrewByWeightLoopGapAudit.h"
#include "OpenBrewByWeightSettingsCodec.h"
#include "OpenBrewByWeightShotCurve.h"
#include "fuzz_check.h"

#include <cstring>
#include <memory>
#include <vector>

namespace {

using namespace openbrewbyweight;

std::vector<uint8_t> encoded(const PersistedSettings &settings) {
  std::vector<uint8_t> blob(PERSISTED_SETTINGS_ENCODED_MAX_BYTES);
  blob.resize(encodePersistedSettings(settings, 7, blob.data(), blob.size()));
  return blob;
}

void settingsBlob(const uint8_t *data, size_t size) {
  if (size < SETTINGS_BLOB_MIN_BYTES) return;
  const std::vector<uint8_t> blob(data, data + size);
  uint32_t revision = 0;
  (void)settingsBlobIntact(blob.data(), blob.size(), revision);
  // Decode past the CRC too: the codec must stay inside any framing it reads.
  auto first = std::make_unique<PersistedSettings>();
  uint32_t malformed = 0;
  if (!decodePersistedSettings(blob.data(), blob.size(), *first, malformed)) return;
  const std::vector<uint8_t> once = encoded(*first);
  FUZZ_CHECK(!once.empty());
  auto second = std::make_unique<PersistedSettings>();
  malformed = 0;
  FUZZ_CHECK(decodePersistedSettings(once.data(), once.size(), *second, malformed));
  FUZZ_CHECK(malformed == 0);
  FUZZ_CHECK(encoded(*second) == once);
}

void shotCurve(const uint8_t *data, size_t size) {
  const std::vector<uint8_t> section(data, data + size);
  auto curve = std::make_unique<ShotCurveRecord>();
  const bool valid = decodeShotCurveSection(9, *curve, section.size(),
      [&](size_t at, void *out, size_t count) {
        FUZZ_CHECK(at <= section.size() && count <= section.size() - at);
        std::memcpy(out, section.data() + at, count);
        return true;
      });
  if (!valid) return;
  FUZZ_CHECK(curve->bytes <= SHOT_CURVE_STREAM_BYTES);
  FUZZ_CHECK(curve->count <= SHOT_CURVE_BREAK_BYTES * 8U);
}

void auditExtension(const uint8_t *data, size_t size) {
  // Decoders read exactly AUDIT_EXTENSION_BYTES; shorter input is zero-filled.
  std::vector<uint8_t> extension(AUDIT_EXTENSION_BYTES, 0);
  std::memcpy(extension.data(), data, size < extension.size() ? size : extension.size());
  char text[AUDIT_DETAIL_BYTES];
  std::memset(text, 0, sizeof(text));
  size_t used = 0;
  LoopGapAudit gap;
  LoopGapEpisodeAudit episode;
  BootAudit boot;
  CrashAudit crash;
  LoopStackAudit stack;
  if (decodeLoopGapAudit(extension.data(), gap)) formatLoopGapAudit(gap, text, sizeof(text), used);
  if (decodeLoopGapEpisodeAudit(extension.data(), episode))
    formatLoopGapEpisodeAudit(episode, text, sizeof(text), used);
  if (decodeBootAudit(extension.data(), boot)) formatBootAudit(boot, 3600, text, sizeof(text), used);
  if (decodeCrashAudit(extension.data(), crash)) formatCrashAudit(crash, text, sizeof(text), used);
  if (decodeLoopStackAudit(extension.data(), stack))
    formatLoopStackAudit(stack, text, sizeof(text), used);
  (void)formatLinkAuditExtension(extension.data(), INT32_MAX, text, sizeof(text), used);
  FUZZ_CHECK(used < sizeof(text));
  FUZZ_CHECK(fuzzTerminated(text, sizeof(text)));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  switch (input.selector % 3) {
    case 0:
      settingsBlob(input.data, input.size);
      break;
    case 1:
      shotCurve(input.data, input.size);
      break;
    default:
      auditExtension(input.data, input.size);
      break;
  }
  return 0;
}
