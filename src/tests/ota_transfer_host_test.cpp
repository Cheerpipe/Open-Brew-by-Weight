#define OPEN_BREW_BY_WEIGHT_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_OTA_HOST_TEST

#include "../OpenBrewByWeightOta.cpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace openbrewbyweight {
struct OtaHostTestAccess {
  static std::unique_ptr<OpenBrewByWeightOta> fresh() {
    std::unique_ptr<OpenBrewByWeightOta> ota(new OpenBrewByWeightOta);
    ota->begin();
    // Host tests must not regenerate the tracked version header to pick a board.
    std::strcpy(ota->runningTag_.arch, "n16r8");
    std::strcpy(ota->runningTag_.hardware, FW_HARDWARE_COMPAT_STRING);
    std::strcpy(ota->runningTag_.machine, FW_MACHINE_COMPAT_STRING);
    return ota;
  }
  // serviceBoot stops before this once rejected; the guard inside stays covered.
  static bool confirm(OpenBrewByWeightOta &ota) {
    TaskLockGuard lock(ota.mutex_);
    return ota.confirmRunningImageLocked();
  }
};
}  // namespace openbrewbyweight

using namespace openbrewbyweight;
const char *const kTransfer = "test-transfer-012345";

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __func__ << ':' << __LINE__ << ": " << #condition << '\n'; \
  std::exit(EXIT_FAILURE); \
} } while (false)

void reset(esp_ota_img_states_t state = ESP_OTA_IMG_VALID) {
  ota_host::reset();
  persistence_host::reset();
  ota_host::state = state;
  g_hostFlashIoMutexAvailable = true;
  hostMillis = 100;
  otaHostFullSlotHashes = 0;
}

struct Image {
  std::vector<uint8_t> bytes;
  OtaSessionIdentity identity;
  explicit Image(size_t size = 65536, const char *machine = FW_MACHINE_COMPAT_STRING,
                 const char *hardware = FW_HARDWARE_COMPAT_STRING,
                 const char *packed = FW_VERSION_PACKED_STRING, const char *arch = "n16r8")
      : bytes(size, 0xA5) {
    std::fill(bytes.begin(), bytes.begin() + OTA_IMAGE_PREFIX_BYTES, 0);
    bytes[0] = OTA_ESP_IMAGE_MAGIC;
    bytes[12] = 9;
    const uint32_t magic = OTA_APP_DESC_MAGIC;
    std::memcpy(bytes.data() + OTA_APP_DESC_OFFSET, &magic, sizeof(magic));
    std::strcpy(reinterpret_cast<char *>(bytes.data() + OTA_APP_DESC_PROJECT_NAME_OFFSET),
                OTA_EXPECTED_PROJECT_NAME);
    char prefix[OTA_TAG_PREFIX_CAPACITY];
    otaTagPrefix(prefix, sizeof(prefix));
    const std::string tag = std::string(prefix) + "arch=" + arch + "|hw=" + hardware +
        "|machine=" + machine + "|ver=" + FW_VERSION_STRING + "|packed=" + packed + "|END";
    std::memcpy(bytes.data() + 512, tag.data(), tag.size());
    identity.size = static_cast<uint32_t>(size);
    std::strcpy(identity.arch, arch);
    std::strcpy(identity.hardware, hardware);
    std::strcpy(identity.machine, machine);
    std::strcpy(identity.version, FW_VERSION_STRING);
    std::strcpy(identity.transferId, "test-transfer-012345");
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    psa_hash_setup(&hash, PSA_ALG_SHA_256);
    psa_hash_update(&hash, bytes.data(), bytes.size());
    uint8_t digest[32];
    size_t digestLength = 0;
    psa_hash_finish(&hash, digest, sizeof(digest), &digestLength);
    sha256Hex(digest, identity.sha256);
  }
};

struct Stream {
  const std::vector<uint8_t> &bytes;
  size_t position = 0;
  size_t readLimit = 4096;
  size_t failAt = SIZE_MAX;
  bool safe = true;
  bool unsafeAfterRead = false;
  static int read(void *context, uint8_t *out, size_t capacity) {
    auto &s = *static_cast<Stream *>(context);
    if (s.position >= s.failAt) return 0;
    const size_t length = std::min({capacity, s.readLimit,
        s.bytes.size() - s.position, s.failAt - s.position});
    std::memcpy(out, s.bytes.data() + s.position, length);
    s.position += length;
    if (s.unsafeAfterRead) s.safe = false;
    return static_cast<int>(length);
  }
  static bool stillSafe(void *context) { return static_cast<Stream *>(context)->safe; }
  OtaStreamIo io() { return {read, stillSafe, nullptr, this}; }
};

void testFragmentedHeaderAndTail() {
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image image(65536 + 31);
  OtaSessionIdentity other = image.identity;
  std::strcpy(other.machine, FW_MACHINE_COMPAT_STRING "-r2");
  CHECK(ota->createSession(other, hostMillis) == OtaResult::REVISION_MISMATCH);
  std::strcpy(other.hardware, "another-board");
  CHECK(ota->createSession(other, hostMillis) == OtaResult::ARCH_MISMATCH);
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::OK);
  CHECK(ota->publishedState().busy && !ota->publishedState().imagePending);
  Stream stream{image.bytes};
  stream.readLimit = 100;
  CHECK(ota->writeRange(kTransfer, 0, 65536, stream.io(), hostMillis) == OtaResult::OK);
  CHECK(ota_host::writes == 16);
  // The id is rechecked under the OTA mutex: a foreign range writes nothing.
  CHECK(ota->writeRange("other-transfer-01234", 65536, 31, stream.io(), hostMillis) ==
        OtaResult::SESSION_IDENTITY_MISMATCH);
  CHECK(ota_host::writes == 16 && stream.position == 65536);
  CHECK(ota->writeRange(kTransfer, 65536, 31, stream.io(), hostMillis) == OtaResult::OK);
  CHECK(ota->snapshot().state == OtaState::STAGED);
  // A staged or committed image keeps a scheduled restart away.
  CHECK(!ota->publishedState().busy && ota->publishedState().imagePending);
  CHECK(ota_host::ends == 1 && ota_host::aborts == 0);
  CHECK(std::equal(image.bytes.begin(), image.bytes.end(), ota_host::flash.begin()));
  CHECK(ota->commit() == OtaResult::OK);
  CHECK(ota->snapshot().state == OtaState::COMMITTED);
  CHECK(ota->publishedState().imagePending);
  // After a commit only a restart remains; every retry path says so.
  CHECK(ota->commit() == OtaResult::COMMITTED);
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::COMMITTED);
  CHECK(ota->discard() == OtaResult::COMMITTED);
  CHECK(std::string(otaResultName(OtaResult::COMMITTED)) == "OTA_ALREADY_FLASHED");
}

void testInterruptedRangeAndAlignment() {
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image image;
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::OK);
  Stream stream{image.bytes};
  CHECK(ota->writeRange(kTransfer, 0, 5000, stream.io(), hostMillis) == OtaResult::INVALID_RANGE);
  CHECK(ota_host::begins == 0 && stream.position == 0);
  stream.failAt = 4096 + 100;
  CHECK(ota->writeRange(kTransfer, 0, image.identity.size, stream.io(), hostMillis) == OtaResult::RECEIVE_FAILED);
  auto status = ota->snapshot();
  CHECK(status.sessionActive && status.nextOffset == 4096 && status.busy);
  CHECK(status.lastResult == OtaResult::RECEIVE_FAILED && ota_host::aborts == 0);
  CHECK(ota_host::flash[4096] == 0xFF);
  stream.position = status.nextOffset;
  stream.failAt = SIZE_MAX;
  CHECK(ota->writeRange(kTransfer, 4096, image.identity.size - 4096, stream.io(), hostMillis) == OtaResult::OK);
  CHECK(ota->snapshot().stagedValid);
}

void testSafetyAndFatalFailures() {
  for (int failure = 0; failure < 5; ++failure) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    Image image;
    if (failure == 3) image.identity.sha256[0] = image.identity.sha256[0] == 'a' ? 'b' : 'a';
    CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::OK);
    Stream stream{image.bytes};
    if (failure == 0) stream.unsafeAfterRead = true;
    if (failure == 1) ota_host::writeError = ESP_FAIL;
    if (failure == 2) ota_host::endError = ESP_FAIL;
    if (failure == 4) image.bytes[0] = 0;
    const OtaResult expected[] = {OtaResult::SAFETY_LOST, OtaResult::WRITE_FAILED,
        OtaResult::VERIFY_FAILED, OtaResult::HASH_MISMATCH, OtaResult::BAD_IMAGE};
    CHECK(ota->writeRange(kTransfer, 0, image.identity.size, stream.io(), hostMillis) == expected[failure]);
    CHECK(!ota->snapshot().sessionActive && !ota->snapshot().stagedValid);
    CHECK(!ota_host::active && ota_host::invalidHandles == 0);
    if (failure == 0 || failure == 4) CHECK(ota_host::begins == 0 && ota_host::writes == 0);
    if (failure == 1) CHECK(ota_host::aborts == 1);
    if (failure == 2 || failure == 3) CHECK(ota_host::ends == 1 && ota_host::aborts == 0);
  }
}

void testCheckpointRecovery() {
  for (bool corrupt : {false, true}) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    Image image(OTA_JOURNAL_CHECKPOINT_BYTES + 2 * OTA_TRANSFER_CHUNK_BYTES);
    CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::OK);
    Stream stream{image.bytes};
    for (uint32_t offset = 0; offset < OTA_JOURNAL_CHECKPOINT_BYTES + OTA_TRANSFER_CHUNK_BYTES;
         offset += OTA_TRANSFER_CHUNK_BYTES) {
      CHECK(ota->writeRange(kTransfer, offset, OTA_TRANSFER_CHUNK_BYTES, stream.io(), hostMillis) == OtaResult::OK);
    }
    ota.reset();  // Volatile state dies; flash and journal survive.
    if (corrupt) ota_host::flash[8000] ^= 1;
    else std::fill(ota_host::flash.begin() + OTA_JOURNAL_CHECKPOINT_BYTES,
                  ota_host::flash.begin() + image.bytes.size(), 0);
    ota = OtaHostTestAccess::fresh();
    if (corrupt) {
      CHECK(!ota->snapshot().sessionActive && ota_host::resumes == 0);
      CHECK(persistence_host::records.empty());
      continue;
    }
    CHECK(ota->snapshot().nextOffset == OTA_JOURNAL_CHECKPOINT_BYTES);
    CHECK(ota_host::resumes == 1 && ota_host::resumeMode == OTA_WITH_SEQUENTIAL_WRITES);
    stream.position = OTA_JOURNAL_CHECKPOINT_BYTES;
    for (uint32_t offset = OTA_JOURNAL_CHECKPOINT_BYTES; offset < image.bytes.size();
         offset += OTA_TRANSFER_CHUNK_BYTES) {
      CHECK(ota->writeRange(kTransfer, offset, OTA_TRANSFER_CHUNK_BYTES, stream.io(), hostMillis) == OtaResult::OK);
    }
    CHECK(ota->snapshot().stagedValid && ota_host::invalidHandles == 0);
    // Boot and staging read the appended digest instead of re-hashing slots.
    CHECK(otaHostFullSlotHashes == 0 && std::strlen(ota->snapshot().stagedImageSha256) == 64);
    CHECK(std::equal(image.bytes.begin(), image.bytes.end(), ota_host::flash.begin()));
    CHECK(persistence_host::records.empty());
  }
}

void testAbandonedSessionExpiresAndErasesLazily() {
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image image;
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::OK);
  CHECK(ota->busy() && !persistence_host::records.empty());
  const uint32_t expired = hostMillis + OTA_SESSION_TTL_MS;
  ota->expireSession(expired, false, false);  // A pour forbids the erase.
  CHECK(!ota->busy() && !persistence_host::records.empty());
  ota->expireSession(expired, true, false);
  CHECK(persistence_host::records.empty());
  CHECK(ota->createSession(image.identity, expired) == OtaResult::OK);
  ota->discard();  // Abort leaves the erase to the next allowed tick.
  CHECK(!ota->busy() && !persistence_host::records.empty());
  ota->expireSession(expired, true, false);
  CHECK(persistence_host::records.empty());
}

// A removal that fails is tried again every 5 s, not on every network pass; a
// new session still clears the record at once.
void testFailedJournalRemovalWaitsBeforeRetrying() {
  for (const bool wraps : {false, true}) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    Image image;
    uint32_t now = wraps ? UINT32_MAX - 2000U : hostMillis;
    CHECK(ota->createSession(image.identity, now) == OtaResult::OK);
    ota->discard();
    g_hostFlashIoMutexAvailable = false;
    const uint32_t before = ota->snapshot().journalFailures;
    for (uint32_t pass = 0; pass < 100; ++pass, now += 50)
      ota->expireSession(now, true, false);
    CHECK(ota->snapshot().journalFailures == before + 1);
    now += 50;
    ota->expireSession(now, true, false);
    CHECK(ota->snapshot().journalFailures == before + 2);
    g_hostFlashIoMutexAvailable = true;
    ota->expireSession(now + 50, true, false);
    CHECK(!persistence_host::records.empty());
    ota->expireSession(now + 5050, true, false);
    CHECK(persistence_host::records.empty());
    // A later leftover is removed on its first pass again.
    CHECK(ota->createSession(image.identity, now) == OtaResult::OK);
    ota->discard();
    ota->expireSession(now + 5100, true, false);
    CHECK(persistence_host::records.empty());
  }
}

void testStaleTickDoesNotExpireFreshSession() {
  // The network task samples `now` before a range ends and refreshes activity.
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image image(2 * OTA_TRANSFER_CHUNK_BYTES);
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::OK);
  const uint32_t staleTick = hostMillis;
  hostMillis += 50;
  Stream stream{image.bytes};
  CHECK(ota->writeRange(kTransfer, 0, OTA_TRANSFER_CHUNK_BYTES, stream.io(), hostMillis) == OtaResult::OK);
  ota->expireSession(staleTick, true, false);
  CHECK(ota->snapshot().sessionActive && ota->snapshot().nextOffset == OTA_TRANSFER_CHUNK_BYTES);
  CHECK(ota->createSession(image.identity, staleTick) == OtaResult::OK);
  CHECK(ota->writeRange(kTransfer, OTA_TRANSFER_CHUNK_BYTES, OTA_TRANSFER_CHUNK_BYTES,
                        stream.io(), staleTick) == OtaResult::OK);
  CHECK(ota->snapshot().stagedValid);
}

void testNewSessionClearsStaleJournal() {
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image first(OTA_JOURNAL_CHECKPOINT_BYTES + 2 * OTA_TRANSFER_CHUNK_BYTES);
  CHECK(ota->createSession(first.identity, hostMillis) == OtaResult::OK);
  Stream stream{first.bytes};
  for (uint32_t offset = 0; offset <= OTA_JOURNAL_CHECKPOINT_BYTES;
       offset += OTA_TRANSFER_CHUNK_BYTES) {
    CHECK(ota->writeRange(kTransfer, offset, OTA_TRANSFER_CHUNK_BYTES, stream.io(), hostMillis) == OtaResult::OK);
  }
  CHECK(persistence_host::records.size() == 2);
  ota.reset();  // The next boot cannot restore before confirmation.
  ota_host::state = ESP_OTA_IMG_PENDING_VERIFY;
  ota = OtaHostTestAccess::fresh();
  CHECK(ota->serviceBoot(15000, true, false, false, false, {15000, 180000}).state ==
        ESP_OTA_IMG_VALID);
  Image second;
  std::strcpy(second.identity.transferId, "second-transfer-0123");
  CHECK(ota->createSession(second.identity, hostMillis) == OtaResult::OK);
  CHECK(persistence_host::records.size() == 1);
  ota.reset();
  ota = OtaHostTestAccess::fresh();
  CHECK(ota->snapshot().sessionActive);
  CHECK(std::string(ota->snapshot().session.transferId) == "second-transfer-0123");
}

OtaBootStatus service(OpenBrewByWeightOta &ota, uint32_t now, bool http = true,
                      bool cycle = false, bool relay = false, bool ble = false) {
  return ota.serviceBoot(now, http, cycle, relay, ble, {15000, 180000});
}

void testConfirmationGatesAndDiagnostics() {
  reset(ESP_OTA_IMG_PENDING_VERIFY);
  auto ota = OtaHostTestAccess::fresh();
  CHECK(ota->snapshot().pendingVerify && !ota->snapshot().confirmed);
  CHECK(!settingsSchemaWritesAdmitted.load());
  Image image;
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::PENDING_VERIFY);
  std::strcpy(image.identity.transferId, "different-transfer-012345");
  image.identity.sha256[0] = image.identity.sha256[0] == 'a' ? 'b' : 'a';
  CHECK(ota->createSession(image.identity, hostMillis) == OtaResult::PENDING_VERIFY);
  CHECK(std::string(service(*ota, 14999).reason) == "WAIT_UPTIME");
  CHECK(std::string(service(*ota, 15000, false).reason) == "WAIT_HTTP");
  CHECK(std::string(service(*ota, 15000, true, true).reason) == "WAIT_CYCLE");
  CHECK(std::string(service(*ota, 15000, true, false, true).reason) == "WAIT_RELAY");
  CHECK(std::string(service(*ota, 179999, true, false, false, true).reason) == "WAIT_BLE");
  CHECK(ota_host::confirms == 0);
  CHECK(service(*ota, 180000, true, true, false, true).attempts == 0);
  CHECK(service(*ota, 180000, true, false, false, true).state == ESP_OTA_IMG_VALID);
  const auto status = ota->snapshot();
  CHECK(status.confirmed && !status.pendingVerify && status.confirmAttempts == 1);
  CHECK(settingsSchemaWritesAdmitted.load());
  CHECK(status.confirmLastError == ESP_OK && std::string(status.confirmBlockReason) == "CONFIRMED");
  CHECK(std::strlen(status.runningImageSha256) == 64);
  CHECK(service(*ota, 200000).attempts == 1 && ota_host::confirms == 1);
  reset(ESP_OTA_IMG_PENDING_VERIFY);
  ota = OtaHostTestAccess::fresh();
  CHECK(service(*ota, 15000).state == ESP_OTA_IMG_VALID);
}

void testJournalFailureHasDistinctResult() {
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image image;
  persistence_host::failNextWrite = true;
  CHECK(ota->createSession(image.identity, hostMillis) ==
        OtaResult::JOURNAL_FAILED);
  CHECK(std::string(otaResultName(OtaResult::JOURNAL_FAILED)) ==
        "OTA_JOURNAL_FAILED");
  const NvsDiagnosticSnapshot nvs = captureNvsDiagnostics();
  CHECK(nvs.lastFailure.present);
  CHECK(nvs.lastFailure.subsystem == NvsSubsystem::OTA_JOURNAL);
}

void testConfirmationRetryAndStateRecovery() {
  for (bool flashBusy : {false, true}) {
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    auto ota = OtaHostTestAccess::fresh();
    if (flashBusy) g_hostFlashIoMutexAvailable = false;
    else ota_host::confirmError = ESP_FAIL;
    const auto first = service(*ota, 15000);
    CHECK(first.attempts == 1 && first.lastError == (flashBusy ? ESP_ERR_TIMEOUT : ESP_FAIL));
    CHECK(!ota->snapshot().confirmed && ota->snapshot().pendingVerify);
    CHECK(std::string(first.reason) == (flashBusy ? "FLASH_BUSY" : "CONFIRM_ERROR"));
    g_hostFlashIoMutexAvailable = true;
    ota_host::confirmError = ESP_OK;
    CHECK(service(*ota, 15999).attempts == 1);
    CHECK(service(*ota, 16000).attempts == 2);
    CHECK(ota->snapshot().confirmed && ota->snapshot().confirmLastError == ESP_OK);
  }
  reset(ESP_OTA_IMG_PENDING_VERIFY);
  ota_host::stateError = ESP_FAIL;
  auto ota = OtaHostTestAccess::fresh();
  CHECK(ota->snapshot().bootState == -2 && ota->snapshot().pendingVerify);
  CHECK(std::string(service(*ota, 15000).reason) == "STATE_ERROR");
  ota_host::stateError = ESP_OK;
  CHECK(!ota->snapshot().confirmed && service(*ota, 15999).state == -2);
  CHECK(service(*ota, 16000).state == ESP_OTA_IMG_VALID);
}

void testRolledBackImageIsReportedFromTheSpareSlot() {
  reset();
  auto ota = OtaHostTestAccess::fresh();
  CHECK(std::string(ota->rolledBackImage()).empty());
  for (const auto state : {ESP_OTA_IMG_ABORTED, ESP_OTA_IMG_INVALID}) {
    reset();
    ota_host::spareState = state;
    ota = OtaHostTestAccess::fresh();
    // The stub gives every partition the same appended digest.
    CHECK(std::string(ota->rolledBackImage()) == ota->snapshot().runningImageSha256);
  }
  reset();
  ota_host::spareState = ESP_OTA_IMG_ABORTED;
  ota_host::stateError = ESP_FAIL;
  ota = OtaHostTestAccess::fresh();
  CHECK(std::string(ota->rolledBackImage()).empty());
}

void testRollbackDoesNotConfirmOnFailure() {
  for (bool flashBusy : {false, true}) {
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    auto ota = OtaHostTestAccess::fresh();
    if (flashBusy) g_hostFlashIoMutexAvailable = false;
    else ota_host::rollbackError = ESP_FAIL;
    const auto status = service(*ota, 180000, false);
    CHECK(std::string(status.reason) == (flashBusy ? "FLASH_BUSY" : "ROLLBACK_ERROR"));
    CHECK(ota_host::confirms == 0 && ota->snapshot().pendingVerify);
    g_hostFlashIoMutexAvailable = true;
    ota_host::rollbackError = ESP_OK;
    CHECK(service(*ota, 180999, false).attempts == 1);
    CHECK(service(*ota, 181000, false).state == ESP_OTA_IMG_INVALID);
    CHECK(ota->snapshot().rejected && !OtaHostTestAccess::confirm(*ota));
    CHECK(service(*ota, 200000).state == ESP_OTA_IMG_INVALID);
    CHECK(ota_host::confirms == 0 && ota->snapshot().rejected);
  }
  reset(ESP_OTA_IMG_PENDING_VERIFY);
  ota_host::rollbackPossible = false;
  auto ota = OtaHostTestAccess::fresh();
  CHECK(std::string(service(*ota, 180000, false).reason) == "NO_ROLLBACK");
  CHECK(ota_host::rollbacks == 0 && ota_host::confirms == 1);
  CHECK(ota->snapshot().confirmed);
}

OtaResult sendAll(OpenBrewByWeightOta &ota, const Image &image) {
  Stream stream{image.bytes};
  return ota.writeRange(kTransfer, 0, image.identity.size, stream.io(), hostMillis);
}

void testOwnRiskSkipsOnlyTheMachineAndTheVersion() {
  const char *const other = "another-machine-r1", *const revision = FW_MACHINE_COMPAT_STRING "-r9";
  const char *const board = FW_HARDWARE_COMPAT_STRING, *const now = FW_VERSION_PACKED_STRING;
  const struct { const char *machine, *packed; OtaResult session; } allowed[] = {
      {other, now, OtaResult::ARCH_MISMATCH},
      {revision, now, OtaResult::REVISION_MISMATCH},
      {FW_MACHINE_COMPAT_STRING, "1", OtaResult::OK},
      {other, "1", OtaResult::ARCH_MISMATCH},
  };
  for (const auto &file : allowed) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    const Image image(65536, file.machine, board, file.packed);
    // Without the permission nothing changes: an older one is refused by its own tag.
    CHECK(ota->createSession(image.identity, hostMillis) == file.session);
    if (file.session == OtaResult::OK) CHECK(sendAll(*ota, image) == OtaResult::DOWNGRADE);
    CHECK(!ota->snapshot().sessionActive);
    CHECK(ota->createSession(image.identity, hostMillis, true) == OtaResult::OK);
    CHECK(sendAll(*ota, image) == OtaResult::OK && ota->snapshot().stagedValid);
    CHECK(ota->commit() == OtaResult::OK);
  }
  // Another board, another revision of it or another memory never goes in.
  const struct { const char *hardware, *arch; OtaResult result; } refused[] = {
      {"another-board-r1", "n16r8", OtaResult::ARCH_MISMATCH},
      {FW_HARDWARE_COMPAT_STRING "-r9", "n16r8", OtaResult::REVISION_MISMATCH},
      {board, "n8r2", OtaResult::ARCH_MISMATCH},
  };
  for (const auto &file : refused) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    const Image image(65536, other, file.hardware, "1", file.arch);
    CHECK(ota->createSession(image.identity, hostMillis, true) == file.result);
    // Nor when the session declares the right one and the file doesn't.
    Image lying(65536, other, file.hardware, now, file.arch);
    std::strcpy(lying.identity.hardware, board);
    std::strcpy(lying.identity.arch, "n16r8");
    CHECK(ota->createSession(lying.identity, hostMillis, true) == OtaResult::OK);
    CHECK(sendAll(*ota, lying) == file.result && !ota->snapshot().stagedValid);
  }
  // What was accepted is what gets installed: the file must be the declared machine's.
  reset();
  auto ota = OtaHostTestAccess::fresh();
  Image swapped(65536, other);
  std::strcpy(swapped.identity.machine, "a-third-machine-r1");
  CHECK(ota->createSession(swapped.identity, hostMillis, true) == OtaResult::OK);
  CHECK(sendAll(*ota, swapped) == OtaResult::SESSION_IDENTITY_MISMATCH);
  // The file itself is checked as always.
  Image image(65536, other);
  for (const OtaResult expected : {OtaResult::HASH_MISMATCH, OtaResult::BAD_IMAGE,
                                   OtaResult::TOO_LARGE, OtaResult::VERIFY_FAILED}) {
    reset();
    ota = OtaHostTestAccess::fresh();
    Image broken = image;
    if (expected == OtaResult::HASH_MISMATCH) broken.bytes.back() ^= 1;
    if (expected == OtaResult::BAD_IMAGE) broken.bytes[OTA_APP_DESC_PROJECT_NAME_OFFSET] = 'x';
    if (expected == OtaResult::TOO_LARGE) broken.identity.size = 5U * 1024U * 1024U;
    if (expected == OtaResult::VERIFY_FAILED) ota_host::endError = ESP_FAIL;
    const OtaResult session = ota->createSession(broken.identity, hostMillis, true);
    CHECK((session == OtaResult::OK ? sendAll(*ota, broken) : session) == expected);
  }
}

void testOwnRiskEndsWithItsSession() {
  const Image other(OTA_JOURNAL_CHECKPOINT_BYTES + 2 * OTA_TRANSFER_CHUNK_BYTES, "another-machine-r1");
  const auto send = [&other](OpenBrewByWeightOta &ota, uint32_t offset) {
    Stream stream{other.bytes};
    stream.position = offset;
    return ota.writeRange(kTransfer, offset, OTA_TRANSFER_CHUNK_BYTES, stream.io(), hostMillis);
  };
  const auto upload = [&](OpenBrewByWeightOta &ota) {
    CHECK(ota.createSession(other.identity, hostMillis, true) == OtaResult::OK);
    for (uint32_t offset = 0; offset <= OTA_JOURNAL_CHECKPOINT_BYTES;
         offset += OTA_TRANSFER_CHUNK_BYTES) CHECK(send(ota, offset) == OtaResult::OK);
  };
  for (bool acceptedAgain : {false, true}) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    upload(*ota);
    ota.reset();  // A restart keeps the bytes, not the permission.
    ota = OtaHostTestAccess::fresh();
    CHECK(ota->snapshot().nextOffset == OTA_JOURNAL_CHECKPOINT_BYTES);
    CHECK(ota->createSession(other.identity, hostMillis) == OtaResult::ARCH_MISMATCH);
    if (acceptedAgain) CHECK(ota->createSession(other.identity, hostMillis, true) == OtaResult::OK);
    CHECK(send(*ota, OTA_JOURNAL_CHECKPOINT_BYTES) ==
          (acceptedAgain ? OtaResult::OK : OtaResult::ARCH_MISMATCH));
    CHECK(ota->snapshot().sessionActive == acceptedAgain);
  }
  // The next request decides again, also for the same session.
  const Image older(65536, FW_MACHINE_COMPAT_STRING, FW_HARDWARE_COMPAT_STRING, "1");
  for (int end = 0; end < 4; ++end) {
    reset();
    auto ota = OtaHostTestAccess::fresh();
    CHECK(ota->createSession(older.identity, hostMillis, true) == OtaResult::OK);
    if (end == 1) CHECK(ota->discard() == OtaResult::OK);
    if (end == 2) {
      ota_host::writeError = ESP_FAIL;
      CHECK(sendAll(*ota, older) == OtaResult::WRITE_FAILED);
      ota_host::writeError = ESP_OK;
    }
    if (end == 3) ota->expireSession(hostMillis + 15U * 60U * 1000U, true);
    CHECK(ota->createSession(older.identity, hostMillis) == OtaResult::OK);
    CHECK(sendAll(*ota, older) == OtaResult::DOWNGRADE);
  }
}

int main() {
  testFragmentedHeaderAndTail();
  testInterruptedRangeAndAlignment();
  testSafetyAndFatalFailures();
  testCheckpointRecovery();
  testAbandonedSessionExpiresAndErasesLazily();
  testFailedJournalRemovalWaitsBeforeRetrying();
  testStaleTickDoesNotExpireFreshSession();
  testNewSessionClearsStaleJournal();
  testJournalFailureHasDistinctResult();
  testConfirmationGatesAndDiagnostics();
  testConfirmationRetryAndStateRecovery();
  testRolledBackImageIsReportedFromTheSpareSlot();
  testRollbackDoesNotConfirmOnFailure();
  testOwnRiskSkipsOnlyTheMachineAndTheVersion();
  testOwnRiskEndsWithItsSession();
  std::cout << "OTA functional transfer, checkpoint and boot service tests passed\n";
}
