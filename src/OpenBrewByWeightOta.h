#pragma once

// Wi-Fi firmware updates for the Open Brew by Weight controller.
//
// The design goal is that no reachable failure can leave the machine without a
// bootable application:
//
//  * A transfer only ever writes the OTA slot that is NOT running, so the
//    working firmware survives a mid-upload power cut, reset or abort.
//  * The boot selection is changed only by an explicit, separate commit, after
//    the whole image passed header, identity and SHA-256 checks.
//  * A committed image boots as ESP_OTA_IMG_PENDING_VERIFY. It becomes
//    permanent once the new firmware proves it can serve its Web UI (HTTP up
//    for the confirm uptime) and the scale radio is idle so the otadata write
//    does not drop GATT. A firmware that crashes, hangs or cannot bring
//    up HTTP is rolled back to the previous slot by the bootloader — except
//    when no other slot is bootable, in which case this image is confirmed so
//    the machine is not left without an application. USB recovery remains.

#include "OpenBrewByWeightOtaImage.h"
#include "OpenBrewByWeightOtaResult.h"
#include "OpenBrewByWeightResourceOwner.h"
#include "OpenBrewByWeightTaskMutex.h"

#include <stddef.h>
#include <stdint.h>
#include <atomic>

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
#include <sdkconfig.h>
// The last line of defence is the bootloader, not this firmware: it is what
// still recovers an image too broken to run any of the code below. Losing that
// silently, because a future core version ships a different configuration, is
// exactly the failure this whole module exists to prevent.
#if !defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE)
#error "Wi-Fi updates require CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE"
#endif
#if !defined(CONFIG_APP_ROLLBACK_ENABLE)
#error "Wi-Fi updates require CONFIG_APP_ROLLBACK_ENABLE"
#endif
// An image that boots into an infinite loop before the task watchdog is armed
// is only ever recovered by the bootloader's own timer.
#if !defined(CONFIG_BOOTLOADER_WDT_ENABLE)
#error "Wi-Fi updates require CONFIG_BOOTLOADER_WDT_ENABLE"
#endif
#endif

namespace openbrewbyweight {

struct OtaHandleAborter {
  void operator()(uint32_t handle) const;
};

struct OtaSha256Deleter {
  void operator()(void *context) const;
};

enum class OtaState : uint8_t {
  UNAVAILABLE = 0,  // partition table has no usable second app slot
  IDLE,
  RECEIVING,
  STAGED,
  COMMITTED,  // boot partition switched; waiting for the restart
};

constexpr size_t OTA_TRANSFER_ID_CAPACITY = 65;
constexpr size_t OTA_SHA256_HEX_CAPACITY = 65;
constexpr uint16_t OTA_PROTOCOL_VERSION = 3;
constexpr uint32_t OTA_TRANSFER_CHUNK_BYTES = 64U * 1024U;
constexpr uint32_t OTA_WRITE_ALIGNMENT = 4096;
// Journal at most twice per MiB. A 3.5 MiB image therefore performs at most
// seven durable writes (the empty record plus six progress checkpoints), not
// one write and a full-prefix rehash for every HTTP range.
constexpr uint32_t OTA_JOURNAL_CHECKPOINT_BYTES = 512U * 1024U;
// Largest OTA app slot in the supported partition table (n16r8). Keep the
// endurance budget coupled to that upper bound: adding a larger supported
// slot must deliberately update the budget and its tests.
constexpr uint32_t OTA_SUPPORTED_MAX_SLOT_BYTES = 0x380000U;
constexpr uint32_t OTA_JOURNAL_ERASE_KEYS_PER_SESSION = 2U;

// One initial record plus one record for every full checkpoint strictly before
// image completion. Completion is intentionally not journaled: esp_ota_end()
// owns final validation, after which both alternating keys are removed.
constexpr uint32_t otaJournalMaxDurableWrites(uint32_t imageBytes) {
  return imageBytes == 0
             ? 0
             : 1U + (imageBytes - 1U) / OTA_JOURNAL_CHECKPOINT_BYTES;
}

constexpr uint32_t OTA_JOURNAL_MAX_WRITES_PER_SESSION =
    otaJournalMaxDurableWrites(OTA_SUPPORTED_MAX_SLOT_BYTES);

static_assert(OTA_JOURNAL_MAX_WRITES_PER_SESSION == 7U,
              "OTA NVS endurance budget changed; review P2 qualification");

inline bool otaJournalCheckpointDue(uint32_t received, uint32_t persisted,
                                    uint32_t expected) {
  return received >= persisted &&
         received < expected &&
         received - persisted >= OTA_JOURNAL_CHECKPOINT_BYTES;
}

// Supplied by the client before any flash operation.  The SHA-256 makes the
// session identity independent of a human version string: a rebuild with the
// same version cannot inherit another image's prefix.
struct OtaSessionIdentity {
  uint32_t size = 0;
  char sha256[OTA_SHA256_HEX_CAPACITY] = {};
  char arch[OTA_ARCH_CAPACITY] = {};
  char hardware[OTA_PROFILE_COMPAT_CAPACITY] = {};
  char machine[OTA_PROFILE_COMPAT_CAPACITY] = {};
  char version[OTA_VERSION_CAPACITY] = {};
  char transferId[OTA_TRANSFER_ID_CAPACITY] = {};
};

// PENDING_VERIFY policy. Pure: no I/O, no heap. `rollbackPossible` is ignored
// until the confirm deadline with HTTP still down.
// `flashWriteSafe` is false while a scale GATT session is connecting or
// linked: its flash path may disable cache and disrupt BLE despite XIP. At the
// deadline the image must still settle, even if that costs the radio.
enum class OtaPendingVerifyAction : uint8_t {
  NONE = 0,     // not pending, already settled, or busy
  WAIT,         // still inside the confirm window
  CONFIRM,      // HTTP has been serving long enough
  REJECT,       // deadline; a previous slot can take over
  KEEP_RUNNING  // deadline; rollback would leave no bootable app
};

// Uptime window for settling a pending image: confirm once HTTP has served
// from minUptimeMs on; at deadlineMs the image settles regardless.
struct OtaConfirmWindow {
  uint32_t minUptimeMs = 0;
  uint32_t deadlineMs = 0;
};

struct OtaPendingVerifyInput {
  bool pendingVerify = false;
  bool alreadySettled = false;
  bool httpReady = false;
  uint32_t uptimeMs = 0;
  OtaConfirmWindow window;
  bool rollbackPossible = false;
  bool flashWriteSafe = true;
};

inline OtaPendingVerifyAction decideOtaPendingVerify(
    const OtaPendingVerifyInput &in) {
  if (in.alreadySettled || !in.pendingVerify) {
    return OtaPendingVerifyAction::NONE;
  }
  if (in.httpReady && in.uptimeMs >= in.window.minUptimeMs) {
    if (!in.flashWriteSafe && in.uptimeMs < in.window.deadlineMs) {
      return OtaPendingVerifyAction::WAIT;
    }
    return OtaPendingVerifyAction::CONFIRM;
  }
  if (in.uptimeMs < in.window.deadlineMs) {
    return OtaPendingVerifyAction::WAIT;
  }
  return in.rollbackPossible ? OtaPendingVerifyAction::REJECT
                             : OtaPendingVerifyAction::KEEP_RUNNING;
}

struct OtaStatusSnapshot {
  bool available = false;
  bool busy = false;
  OtaState state = OtaState::UNAVAILABLE;
  uint32_t slotBytes = 0;
  uint32_t receivedBytes = 0;
  uint32_t expectedBytes = 0;
  // Failure diagnostics are retained after the active counters are reset, so
  // a client can distinguish a cut transport from a validation failure.
  OtaResult lastResult = OtaResult::OK;
  uint32_t lastReceivedBytes = 0;
  uint32_t lastExpectedBytes = 0;
  bool stagedValid = false;
  OtaImageTag staged = {};
  // The running image was booted by an OTA commit and has not been confirmed.
  bool pendingVerify = false;
  bool confirmed = false;
  bool rejected = false;
  OtaImageTag running = {};
  bool sessionActive = false;
  uint32_t nextOffset = 0;
  uint32_t chunkBytes = OTA_TRANSFER_CHUNK_BYTES;
  uint32_t sessionExpiresInMs = 0;
  uint32_t abortFailures = 0;
  uint32_t journalFailures = 0;
  OtaSessionIdentity session = {};
  char lastChunkSha256[OTA_SHA256_HEX_CAPACITY] = {};
  char runningImageSha256[OTA_SHA256_HEX_CAPACITY] = {};
  char stagedImageSha256[OTA_SHA256_HEX_CAPACITY] = {};
  int32_t bootState = -2;  // unknown; IDF's UNDEFINED is -1
  const char *confirmBlockReason = "NOT_CHECKED";
  uint32_t confirmAttempts = 0;
  int32_t confirmLastError = 0;
};

// Small boot diagnostic/result, also used by the host tests of the real service.
struct OtaBootStatus {
  int32_t state = -2;
  const char *reason = "NOT_CHECKED";
  uint32_t attempts = 0;
  int32_t lastError = 0;
};

// Lock-free publication consumed by network_manager. Long HTTP socket waits
// remain under the OTA transition mutex, but must never make the watchdog-
// supervised manager wait behind an upload.
struct OtaPublishedState {
  bool available = false;
  bool busy = false;
  bool pendingVerify = false;
  bool confirmed = false;
  bool rejected = false;
  bool imagePending = false;  // STAGED or COMMITTED, waiting for its restart
};

// Transport hooks supplied by the HTTP layer. Keeping them as plain function
// pointers keeps this module free of any dependency on esp_http_server.
struct OtaStreamIo {
  // Returns the number of bytes read, 0 if the peer closed early, or a
  // negative value on a transport error.
  int (*read)(void *context, uint8_t *buffer, size_t capacity) = nullptr;
  // Polled on every chunk. Returning false aborts immediately: a shot (or
  // even just the paddle) always wins over an in-flight firmware transfer.
  bool (*stillSafe)(void *context) = nullptr;
  void (*progress)(void *context, uint32_t received, uint32_t expected) =
      nullptr;
  void *context = nullptr;
};

class OpenBrewByWeightOta {
  public:
  static OpenBrewByWeightOta &instance();

  // Discovers the slot pair and records whether this boot is awaiting
  // confirmation. Safe to call more than once.
  void begin();

  static bool busy();
  // With `wait` false a reader never blocks behind an erase, range write or
  // commit holding the OTA mutex; it gets the copy published at that
  // operation's last state change or written sector instead.
  OtaStatusSnapshot snapshot(bool wait = true) const;
  static OtaPublishedState publishedState();

  // Starts (or reconnects to) a resumable transfer.  This does not erase or
  // write flash; the first range validates the image header before begin().
  // `atOwnRisk` lets this session install another machine's image or an older
  // one. Every accepted request sets it again, and a restart forgets it.
  OtaResult createSession(const OtaSessionIdentity &identity, uint32_t now,
                          bool atOwnRisk = false);
  // Writes exactly one contiguous range. `offset` must be nextOffset(). A
  // completed duplicate is reported as OFFSET_MISMATCH to the HTTP layer,
  // which answers 208 without touching flash.
  // `transferId` is re-checked under the OTA mutex against the active session.
  OtaResult writeRange(const char *transferId, uint32_t offset,
                       uint32_t contentLength, const OtaStreamIo &io,
                       uint32_t now);
  // Expires an abandoned session. When flash writes are allowed it also
  // erases a journal left by a discard or failure. With `wait` false it never
  // blocks behind an HTTP upload holding the OTA mutex.
  void expireSession(uint32_t now, bool flashAllowed, bool wait = true);
  bool isDuplicateRange(uint32_t offset, uint32_t contentLength) const;
  // Points the bootloader at the staged image. The caller performs the
  // restart, so machine circuit can be opened first.
  OtaResult commit();
  OtaResult discard();

  static bool runningImageConfirmed();
  static bool runningImageRejected();
  // Confirms a pending image (the running image becomes permanent) or rejects
  // it: selects the previous slot without rebooting, so the caller can restart
  // through the normal machine circuit-safe path. Without another bootable
  // slot, staying on this image is the only option that keeps the machine
  // usable, so it is confirmed. After a confirm or reject every later call is
  // a no-op, so a later tick cannot silently cancel the armed rollback.
  OtaBootStatus serviceBoot(uint32_t now, bool httpReady, bool activeCycle,
                           bool relayClosed, bool bleUp, OtaConfirmWindow window);

  OtaImageTag stagedTag() const;

  // Digest of the image a rollback left behind, empty when none did. Written
  // once in begin(), before the network task starts, so it needs no lock.
  const char *rolledBackImage() const { return rolledBackImageSha256_; }
  // Likewise written once in begin().
  const char *runningImage() const { return runningImageSha256_; }

  static const char *stateName(OtaState state);

  private:
#if defined(OPEN_BREW_BY_WEIGHT_OTA_HOST_TEST)
  friend struct OtaHostTestAccess;
#endif
  OpenBrewByWeightOta() = default;

  OtaResult finishFailure(OtaResult result) OBBW_REQUIRES(mutex_);
  bool sessionExpiredLocked(uint32_t now) const OBBW_REQUIRES(mutex_);
  bool reconfirmStagedTag() OBBW_REQUIRES(mutex_);
  bool verifySessionSha256() const OBBW_REQUIRES(mutex_);
  bool startSessionSha256() OBBW_REQUIRES(mutex_);
  bool updateSessionSha256(const uint8_t *bytes, size_t length) OBBW_REQUIRES(mutex_);
  void clearSessionSha256() OBBW_REQUIRES(mutex_);
  void clearSession(bool abortHandle) OBBW_REQUIRES(mutex_);
  bool persistSession() OBBW_REQUIRES(mutex_);
  bool removeSessionJournal() OBBW_REQUIRES(mutex_);
  void restoreSessionJournal() OBBW_REQUIRES(mutex_);
  void publishState() const OBBW_REQUIRES(mutex_);
  void publishSnapshotLocked() const OBBW_REQUIRES(mutex_);
  bool readBootState() OBBW_REQUIRES(mutex_);
  bool confirmRunningImageLocked() OBBW_REQUIRES(mutex_);
  enum class RejectResult : uint8_t { REJECTED, NO_ALTERNATIVE, FAILED };
  RejectResult rejectRunningImageLocked() OBBW_REQUIRES(mutex_);

  bool started_ OBBW_GUARDED_BY(mutex_) = false;
  bool available_ OBBW_GUARDED_BY(mutex_) = false;
  bool busy_ OBBW_GUARDED_BY(mutex_) = false;
  bool pendingVerify_ OBBW_GUARDED_BY(mutex_) = false;
  bool confirmed_ OBBW_GUARDED_BY(mutex_) = false;
  bool rejected_ OBBW_GUARDED_BY(mutex_) = false;
  bool stagedValid_ OBBW_GUARDED_BY(mutex_) = false;
  // A discarded or failed session's journal awaits erasure: discard and
  // SAFETY_LOST can happen during a pour, when flash erases are not allowed.
  bool journalStale_ OBBW_GUARDED_BY(mutex_) = false;
  uint32_t journalRetryAtMs_ OBBW_GUARDED_BY(mutex_) = 0;  // 0: at once.
  OtaBootStatus bootStatus_ OBBW_GUARDED_BY(mutex_);
  uint32_t bootLastAttemptMs_ OBBW_GUARDED_BY(mutex_) = 0;
  bool bootAttempted_ OBBW_GUARDED_BY(mutex_) = false;
  char runningImageSha256_[OTA_SHA256_HEX_CAPACITY] = {};
  char rolledBackImageSha256_[OTA_SHA256_HEX_CAPACITY] = {};
  char stagedImageSha256_[OTA_SHA256_HEX_CAPACITY] OBBW_GUARDED_BY(mutex_) = {};
  OtaState state_ OBBW_GUARDED_BY(mutex_) = OtaState::UNAVAILABLE;
  uint32_t slotBytes_ OBBW_GUARDED_BY(mutex_) = 0;
  uint32_t receivedBytes_ OBBW_GUARDED_BY(mutex_) = 0;
  uint32_t expectedBytes_ OBBW_GUARDED_BY(mutex_) = 0;
  OtaResult lastResult_ OBBW_GUARDED_BY(mutex_) = OtaResult::OK;
  uint32_t lastReceivedBytes_ OBBW_GUARDED_BY(mutex_) = 0;
  uint32_t lastExpectedBytes_ OBBW_GUARDED_BY(mutex_) = 0;
  uint32_t stagedTagOffset_ OBBW_GUARDED_BY(mutex_) = 0;
  OtaImageTag stagedTag_ OBBW_GUARDED_BY(mutex_) = {};
  OtaImageTag runningTag_ OBBW_GUARDED_BY(mutex_) = {};
  const void *targetPartition_ OBBW_GUARDED_BY(mutex_) = nullptr;
  bool sessionActive_ OBBW_GUARDED_BY(mutex_) = false;
  uint32_t sessionLastActivityMs_ OBBW_GUARDED_BY(mutex_) = 0;
  uint32_t sessionGeneration_ OBBW_GUARDED_BY(mutex_) = 0;
  OtaSessionIdentity session_ OBBW_GUARDED_BY(mutex_) = {};
  bool atOwnRisk_ OBBW_GUARDED_BY(mutex_) = false;
  char lastChunkSha256_[OTA_SHA256_HEX_CAPACITY] OBBW_GUARDED_BY(mutex_) = {};
  uint32_t lastChunkOffset_ OBBW_GUARDED_BY(mutex_) = 0;
  uint32_t lastChunkLength_ OBBW_GUARDED_BY(mutex_) = 0;
  UniqueResource<uint32_t, OtaHandleAborter> otaHandle_ OBBW_GUARDED_BY(mutex_);
  OtaImageTagScanner scanner_ OBBW_GUARDED_BY(mutex_) = {};
  // Owned psa_hash_operation_t. Kept opaque here so this public header does
  // not force every consumer to include PSA Crypto internals.
  UniqueResource<void *, OtaSha256Deleter> sessionSha256_ OBBW_GUARDED_BY(mutex_);
  uint32_t journaledBytes_ OBBW_GUARDED_BY(mutex_) = 0;
  mutable OtaStatusSnapshot publishedSnapshot_ OBBW_GUARDED_BY(publishedSnapshotMutex_) = {};
  // Kernel/atomic state stays in internal DRAM while the singleton's bulk
  // state (identity, tags, journal, scanner) lives in PSRAM BSS.
  static std::atomic<uint32_t> publishedFlags_;
  static TaskMutex mutex_;
  // Guards only publishedSnapshot_; never held while taking mutex_.
  static TaskMutex publishedSnapshotMutex_;
};

}  // namespace openbrewbyweight
