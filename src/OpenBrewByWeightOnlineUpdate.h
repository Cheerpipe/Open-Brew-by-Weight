#pragma once

// Online updates: find a newer version in GitHub Releases and hand its image to
// the OTA service. This header decides what may be installed and drives the
// download through OnlineUpdateLink, so host tests run it against the real OTA
// service and a fake GitHub. The HTTPS client, the task and the routes live in
// network/OpenBrewByWeightOnlineUpdate.inc.

#include "OpenBrewByWeightJsonArena.h"
#include "OpenBrewByWeightOta.h"
#include "OpenBrewByWeightTimingTypes.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace openbrewbyweight {

// scripts/internal/online-update writes smaller ones while versions before 2.9.12,
// which read 12 KB, are in use.
constexpr size_t ONLINE_UPDATE_FILE_MAX = 32768;
constexpr size_t ONLINE_UPDATE_NOTES_CAPACITY = 4096;
constexpr size_t ONLINE_UPDATE_MORE_CAPACITY = 24576;
constexpr size_t ONLINE_UPDATE_NAME_CAPACITY = 160;
constexpr size_t ONLINE_UPDATE_URL_CAPACITY = 2048;
constexpr size_t ONLINE_UPDATE_RELEASES_MAX = 512U * 1024U;
constexpr int ONLINE_UPDATE_NOTES_MAX = 8;
constexpr uint8_t ONLINE_UPDATE_REDIRECTS = 3;
constexpr uint8_t ONLINE_UPDATE_RECENT_RELEASES = 3;
constexpr uint8_t ONLINE_UPDATE_RECONNECTS = 5;  // in a row, without 64 KiB between them
constexpr uint32_t ONLINE_UPDATE_RECONNECT_WAIT_MS = 10000;  // after one that didn't connect
constexpr size_t ONLINE_UPDATE_NOTE_CAPACITY = 112;
constexpr uint32_t ONLINE_UPDATE_STALL_MS = 15000;
constexpr uint32_t ONLINE_UPDATE_DOWNLOAD_MS = 15U * 60U * 1000U;
constexpr uint32_t ONLINE_UPDATE_FIRST_CHECK_MS = 2U * 60U * 1000U;
constexpr uint32_t ONLINE_UPDATE_POSTPONE_MS = 5U * 60U * 1000U;
constexpr uint32_t ONLINE_UPDATE_RETRY_MS = 60U * 60U * 1000U;
constexpr uint32_t ONLINE_UPDATE_DAY_MS = 24U * 60U * 60U * 1000U;

enum class OnlineUpdateJob : uint8_t { IDLE, CHECKING, DOWNLOADING, RESTARTING };

inline const char *onlineUpdateJobName(OnlineUpdateJob job) {
  switch (job) {
    case OnlineUpdateJob::IDLE: return "idle";
    case OnlineUpdateJob::CHECKING: return "checking";
    case OnlineUpdateJob::DOWNLOADING: return "downloading";
    case OnlineUpdateJob::RESTARTING: return "restarting";
  }
  return "idle";
}

enum class OnlineUpdateError : uint8_t {
  NONE,
  CANCELLED,    // someone pressed Cancel
  BUSY,         // a shot, a rinse, a cleaning or the paddle
  NO_INTERNET,  // Wi-Fi lost, or GitHub didn't answer
  NO_CLOCK,     // certificates can't be checked without the date
  SERVER,       // GitHub answered with something else
  BAD_FILE,     // what arrived isn't what was published
  NO_BUILD,     // that version has nothing for this machine
  CHANGED,      // the version the person accepted is no longer the one offered
  WAITING,      // another update is in progress or waiting to be installed
  FAILED        // memory or flash
};

inline const char *onlineUpdateErrorName(OnlineUpdateError error) {
  switch (error) {
    case OnlineUpdateError::NONE: return "";
    case OnlineUpdateError::CANCELLED: return "cancelled";
    case OnlineUpdateError::BUSY: return "busy";
    case OnlineUpdateError::NO_INTERNET: return "no_internet";
    case OnlineUpdateError::NO_CLOCK: return "no_clock";
    case OnlineUpdateError::SERVER: return "server";
    case OnlineUpdateError::BAD_FILE: return "bad_file";
    case OnlineUpdateError::NO_BUILD: return "no_build";
    case OnlineUpdateError::CHANGED: return "changed";
    case OnlineUpdateError::WAITING: return "waiting";
    case OnlineUpdateError::FAILED: return "failed";
  }
  return "failed";
}

// MAJOR.MINOR.PATCH packed like FW_VERSION_PACKED, so versions compare as numbers.
inline bool parseOnlineVersion(const char *text, uint32_t &packed) {
  if (text == nullptr) return false;
  constexpr uint32_t limits[] = {255, 255, 65535};
  uint32_t parts[3] = {};
  for (int part = 0; part < 3; ++part) {
    const char *const start = text;
    while (*text >= '0' && *text <= '9' && text - start < 5)
      parts[part] = parts[part] * 10U + static_cast<uint32_t>(*text++ - '0');
    if (text == start || (*start == '0' && text - start > 1) || parts[part] > limits[part] ||
        *text != (part < 2 ? '.' : '\0'))
      return false;
    ++text;
  }
  packed = parts[0] << 24 | parts[1] << 16 | parts[2];
  return true;
}

// Only this repository, and the storage GitHub sends its downloads to.
inline bool onlineUpdateUrlAllowed(const char *url, const char *repository) {
  char prefix[ONLINE_UPDATE_NAME_CAPACITY];
  for (const char *format : {"https://github.com/%s/releases/",
                             "https://github.com/%s/releases.atom"}) {
    const int length = snprintf(prefix, sizeof(prefix), format, repository);
    if (length > 0 && static_cast<size_t>(length) < sizeof(prefix) &&
        strncmp(url, prefix, static_cast<size_t>(length)) == 0)
      return strstr(url, "..") == nullptr;
  }
  static constexpr char scheme[] = "https://", storage[] = ".githubusercontent.com";
  if (strncmp(url, scheme, sizeof(scheme) - 1) != 0) return false;
  const char *const host = url + sizeof(scheme) - 1;
  const size_t length = strspn(host, "abcdefghijklmnopqrstuvwxyz0123456789.-");
  return host[length] == '/' && length > sizeof(storage) - 1 &&
         strncmp(host + length - (sizeof(storage) - 1), storage, sizeof(storage) - 1) == 0;
}

struct OnlineRelease {
  uint32_t packed = 0, size = 0;
  bool untested = false, beta = false;
  bool notesLost = false;  // some didn't fit or weren't valid
  char version[OTA_VERSION_CAPACITY] = {};
  char build[OTA_VERSION_CAPACITY] = {};
  char released[11] = {};
  char sha256[OTA_SHA256_HEX_CAPACITY] = {};
  char imageSha256[OTA_SHA256_HEX_CAPACITY] = {};
  char file[ONLINE_UPDATE_NAME_CAPACITY] = {};
  char notes[ONLINE_UPDATE_NOTES_CAPACITY] = {};  // JSON, for the Web UI
};

// As it's read. Whoever keeps the release copies only the text there is.
struct OnlineReleaseFile : OnlineRelease {
  char more[ONLINE_UPDATE_MORE_CAPACITY] = {};  // a JSON string, the lines after the notes
};

// In place: assigning an empty one would put 28 KB on the caller's stack.
template <typename Release>
void clearOnlineRelease(Release &release) {
  memset(static_cast<void *>(&release), 0, sizeof(release));
}

namespace detail {

inline bool onlineText(const cJSON *object, const char *name, char *output, size_t capacity,
                       const char *allowed) {
  const cJSON *const item = cJSON_GetObjectItemCaseSensitive(object, name);
  if (!cJSON_IsString(item) || item->valuestring == nullptr) return false;
  const size_t length = strlen(item->valuestring);
  if (length == 0 || length >= capacity || strspn(item->valuestring, allowed) != length)
    return false;
  memcpy(output, item->valuestring, length + 1);
  return true;
}

constexpr char ONLINE_HEX[] = "0123456789abcdef";
constexpr char ONLINE_NAME[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-";

inline bool onlineNotes(const cJSON *notes, char output[ONLINE_UPDATE_NOTES_CAPACITY]) {
  if (!cJSON_IsArray(notes) || cJSON_GetArraySize(notes) > ONLINE_UPDATE_NOTES_MAX) return false;
  const cJSON *note = nullptr;
  cJSON_ArrayForEach(note, notes) {
    if (!cJSON_IsString(cJSON_GetObjectItemCaseSensitive(note, "title")) ||
        !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(note, "text")))
      return false;
  }
  return cJSON_PrintPreallocated(const_cast<cJSON *>(notes), output,
                                 ONLINE_UPDATE_NOTES_CAPACITY, 0) != 0;
}

// Text only: whatever is wrong with it, the version can still be installed.
inline void onlineNews(const cJSON *root, OnlineReleaseFile &out) {
  if (!onlineNotes(cJSON_GetObjectItemCaseSensitive(root, "notes"), out.notes)) {
    memcpy(out.notes, "[]", sizeof("[]"));
    out.notesLost = true;
  }
  const cJSON *const more = cJSON_GetObjectItemCaseSensitive(root, "more");
  if (more != nullptr &&
      (out.notesLost || !cJSON_IsString(more) ||
       !cJSON_PrintPreallocated(const_cast<cJSON *>(more), out.more, sizeof(out.more), 0))) {
    out.more[0] = '\0';
    out.notesLost = true;
  }
  if (out.more[0] == '\0') memcpy(out.more, "\"\"", sizeof("\"\""));
}

inline OnlineUpdateError onlineRelease(const cJSON *root, const OtaImageTag &running,
                                       OnlineReleaseFile &out) {
  const cJSON *const format = cJSON_GetObjectItemCaseSensitive(root, "format");
  const cJSON *const builds = cJSON_GetObjectItemCaseSensitive(root, "builds");
  if (!cJSON_IsNumber(format) || format->valuedouble != 1.0 || !cJSON_IsArray(builds) ||
      !onlineText(root, "version", out.version, sizeof(out.version), "0123456789.") ||
      !parseOnlineVersion(out.version, out.packed) ||
      !onlineText(root, "released", out.released, sizeof(out.released), "0123456789-"))
    return OnlineUpdateError::BAD_FILE;
  onlineNews(root, out);
  const cJSON *build = nullptr, *mine = nullptr;
  cJSON_ArrayForEach(build, builds) {
    char arch[OTA_ARCH_CAPACITY], hardware[OTA_PROFILE_COMPAT_CAPACITY],
        machine[OTA_PROFILE_COMPAT_CAPACITY];
    if (!onlineText(build, "arch", arch, sizeof(arch), ONLINE_NAME) ||
        !onlineText(build, "hardware", hardware, sizeof(hardware), ONLINE_NAME) ||
        !onlineText(build, "machine", machine, sizeof(machine), ONLINE_NAME))
      return OnlineUpdateError::BAD_FILE;
    if (strcmp(arch, running.arch) != 0 || strcmp(hardware, running.hardware) != 0 ||
        strcmp(machine, running.machine) != 0)
      continue;
    if (mine != nullptr) return OnlineUpdateError::BAD_FILE;
    mine = build;
  }
  if (mine == nullptr) return OnlineUpdateError::NO_BUILD;
  const cJSON *const size = cJSON_GetObjectItemCaseSensitive(mine, "size");
  const cJSON *const untested = cJSON_GetObjectItemCaseSensitive(mine, "untested");
  const size_t versionLength = strlen(out.version);
  if (!cJSON_IsNumber(size) || size->valuedouble < 1.0 || size->valuedouble > UINT32_MAX ||
      size->valuedouble != static_cast<uint32_t>(size->valuedouble) || !cJSON_IsBool(untested) ||
      !onlineText(mine, "build", out.build, sizeof(out.build), ONLINE_NAME) ||
      strncmp(out.build, out.version, versionLength) != 0 || out.build[versionLength] != '+' ||
      !onlineText(mine, "sha256", out.sha256, sizeof(out.sha256), ONLINE_HEX) ||
      strlen(out.sha256) != 64 ||
      !onlineText(mine, "imageSha256", out.imageSha256, sizeof(out.imageSha256), ONLINE_HEX) ||
      strlen(out.imageSha256) != 64 ||
      !onlineText(mine, "file", out.file, sizeof(out.file), ONLINE_NAME) ||
      strstr(out.file, "..") != nullptr || out.file[0] == '.')
    return OnlineUpdateError::BAD_FILE;
  out.size = static_cast<uint32_t>(size->valuedouble);
  out.untested = cJSON_IsTrue(untested);
  return OnlineUpdateError::NONE;
}

}  // namespace detail

// Reads online-update.json. On NO_BUILD only the version is filled in.
inline OnlineUpdateError parseOnlineUpdateFile(const char *text, const OtaImageTag &running,
                                               OnlineReleaseFile &out) {
  clearOnlineRelease(out);
  cJSON *const root = parseJsonDocumentWithinLimits(text, ONLINE_UPDATE_FILE_MAX, 512, 6);
  const OnlineUpdateError error =
      root == nullptr ? OnlineUpdateError::BAD_FILE : detail::onlineRelease(root, running, out);
  cJSON_Delete(root);
  return error;
}

// Finds the highest <id>…Repository/123/vX.Y.Z</id> in GitHub's feed of releases as
// it goes by, because the feed is far larger than what's worth keeping. A "<" inside
// a release's text arrives escaped, so it can't imitate the field.
class OnlineTagScanner {
 public:
  void feed(const uint8_t *bytes, size_t length) {
    for (size_t i = 0; i < length; ++i) feed(static_cast<char>(bytes[i]));
  }
  uint8_t releases() const { return releases_; }
  uint32_t highest() const { return highest_; }
  const char *version() const { return version_; }

 private:
  void feed(char c) {
    static constexpr char field[] = "<id>tag:github.com,2008:Repository/";
    if (matched_ < sizeof(field) - 1) {
      matched_ = c == field[matched_] ? matched_ + 1 : c == field[0] ? 1 : 0;
      used_ = 0;
    } else if (c == '/') {
      used_ = 0;  // the repository's number came first
    } else if (c == '<' || used_ + 1 >= sizeof(value_)) {
      value_[used_] = '\0';
      uint32_t packed = 0;
      if (c == '<' && value_[0] == 'v' && parseOnlineVersion(value_ + 1, packed) &&
          packed > highest_) {
        highest_ = packed;
        memcpy(version_, value_ + 1, used_);
      }
      ++releases_;
      matched_ = 0;
    } else {
      value_[used_++] = c;
    }
  }

  size_t matched_ = 0, used_ = 0;
  uint8_t releases_ = 0;
  uint32_t highest_ = 0;
  char value_[20] = {}, version_[20] = {};
};

// One HTTPS GET at a time, and what the download needs to know from outside.
class OnlineUpdateLink {
 public:
  static constexpr int NOTHING_YET = -1, BROKEN = -2;
  virtual ~OnlineUpdateLink() = default;
  // Asks for the file from `offset` on. Returns the HTTP status, 0 if GitHub
  // couldn't be reached. What the previous answer left unread is gone.
  virtual int open(const char *url, uint32_t offset) = 0;
  virtual int64_t length() const = 0;  // of the body; negative if undeclared
  virtual const char *location() const = 0;
  // Bytes read, 0 at the end, NOTHING_YET after a short wait, or BROKEN.
  virtual int read(uint8_t *buffer, size_t capacity) = 0;
  // NONE while the work may go on.
  virtual OnlineUpdateError stop() = 0;
  virtual void rest() = 0;  // a moment, without traffic
  virtual uint32_t now() const = 0;
  virtual void progress(uint32_t received) = 0;
  // One line for the log, up to ONLINE_UPDATE_NOTE_CAPACITY. The error a person sees
  // covers many causes, so each one leaves its own line here.
  [[gnu::format(printf, 3, 4)]] virtual void note(bool problem, const char *format, ...) = 0;
};

struct OnlineUpdateWork {
  char text[ONLINE_UPDATE_FILE_MAX + 1] = {};
  char url[ONLINE_UPDATE_URL_CAPACITY] = {};
  OnlineReleaseFile found[2] = {};
};

struct OnlineUpdateRequest {
  const char *repository = "";
  OtaImageTag running = {};
  bool beta = false;  // also offer versions that aren't finished
};

struct OnlineUpdateCheck {
  OnlineUpdateError error = OnlineUpdateError::NONE;
  bool runningBeta = false;              // newer than the finished version
  const OnlineReleaseFile *offer = nullptr;  // in the work buffer
};

namespace detail {

inline int onlineRead(OnlineUpdateLink &link, uint8_t *buffer, size_t capacity) {
  const uint32_t startedAtMs = link.now();
  int got;
  while ((got = link.read(buffer, capacity)) == OnlineUpdateLink::NOTHING_YET)
    if (link.stop() != OnlineUpdateError::NONE ||
        link.now() - startedAtMs >= ONLINE_UPDATE_STALL_MS)
      break;
  if (got < 0 && link.stop() == OnlineUpdateError::NONE)
    link.note(true, "the connection broke after %lu ms without data",
              static_cast<unsigned long>(link.now() - startedAtMs));
  return got == OnlineUpdateLink::NOTHING_YET ? OnlineUpdateLink::BROKEN : got;
}

// Opens work.url and follows GitHub's redirects. `status` is the last answer.
inline OnlineUpdateError onlineOpen(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                    const char *repository, uint32_t offset, int &status) {
  for (uint8_t hop = 0; hop <= ONLINE_UPDATE_REDIRECTS; ++hop) {
    if (!onlineUpdateUrlAllowed(work.url, repository)) {
      // Without the query: it may carry a signature.
      link.note(true, "address refused: %.*s",
                static_cast<int>(std::min<size_t>(strcspn(work.url, "?"), 80)), work.url);
      return OnlineUpdateError::BAD_FILE;
    }
    OnlineUpdateError stopped = link.stop();
    if (stopped == OnlineUpdateError::NONE) {
      status = link.open(work.url, offset);
      stopped = link.stop();
    }
    if (stopped != OnlineUpdateError::NONE) return stopped;
    if (status == 0) return OnlineUpdateError::NO_INTERNET;
    if (status < 300 || status >= 400) return OnlineUpdateError::NONE;
    const char *const next = link.location();
    if (next == nullptr || strlen(next) >= sizeof(work.url)) break;
    memcpy(work.url, next, strlen(next) + 1);
  }
  link.note(true, "the redirect leads nowhere, http=%d", status);
  return OnlineUpdateError::SERVER;
}

inline OnlineUpdateError onlineUnexpected(OnlineUpdateLink &link, const char *what, int status) {
  link.note(true, "GitHub answered http=%d for %s", status, what);
  return OnlineUpdateError::SERVER;
}

// The version's online-update.json. `missing` when GitHub has none.
inline OnlineUpdateError onlineFetch(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                     const OnlineUpdateRequest &request, OnlineReleaseFile &release,
                                     bool &missing) {
  int status = 0;
  OnlineUpdateError error = onlineOpen(link, work, request.repository, 0, status);
  missing = error == OnlineUpdateError::NONE && status == 404;
  if (error != OnlineUpdateError::NONE || missing) return error;
  if (status != 200) return onlineUnexpected(link, "the version file", status);
  size_t used = 0;
  int got;
  while ((got = onlineRead(link, reinterpret_cast<uint8_t *>(work.text) + used,
                           sizeof(work.text) - used)) > 0) {
    used += static_cast<size_t>(got);
    if (used >= sizeof(work.text)) break;
  }
  error = link.stop();
  if (error != OnlineUpdateError::NONE) return error;
  if (used < sizeof(work.text) &&
      (got < 0 || (link.length() >= 0 && static_cast<int64_t>(used) != link.length()))) {
    link.note(true, "the version file stopped at %u of %lld bytes", static_cast<unsigned>(used),
              static_cast<long long>(link.length()));
    return OnlineUpdateError::NO_INTERNET;
  }
  if (used >= sizeof(work.text) || memchr(work.text, '\0', used) != nullptr) {
    error = OnlineUpdateError::BAD_FILE;
  } else {
    work.text[used] = '\0';
    error = parseOnlineUpdateFile(work.text, request.running, release);
  }
  if (error == OnlineUpdateError::NO_BUILD)
    link.note(true, "%s has nothing for %.40s", release.version, request.running.machine);
  else if (error != OnlineUpdateError::NONE)
    link.note(true, "the version file isn't valid, %u bytes", static_cast<unsigned>(used));
  else if (release.notesLost)
    link.note(true, "%s is offered without all its notes, %u bytes", release.version,
              static_cast<unsigned>(used));
  return error;
}

inline OnlineUpdateError onlineNewestTag(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                         const char *repository, OnlineTagScanner &tags) {
  snprintf(work.url, sizeof(work.url), "https://github.com/%s/releases.atom", repository);
  int status = 0;
  const OnlineUpdateError error = onlineOpen(link, work, repository, 0, status);
  if (error != OnlineUpdateError::NONE) return error;
  if (status != 200) return onlineUnexpected(link, "the list of releases", status);
  size_t total = 0;
  while (tags.releases() < ONLINE_UPDATE_RECENT_RELEASES) {
    const int got = onlineRead(link, reinterpret_cast<uint8_t *>(work.text), 4096);
    if (got == 0) break;
    if (got < 0)
      return link.stop() != OnlineUpdateError::NONE ? link.stop() : OnlineUpdateError::NO_INTERNET;
    total += static_cast<size_t>(got);
    if (total > ONLINE_UPDATE_RELEASES_MAX) {
      link.note(true, "the list of releases doesn't end, %u bytes", static_cast<unsigned>(total));
      return OnlineUpdateError::SERVER;
    }
    tags.feed(reinterpret_cast<const uint8_t *>(work.text), static_cast<size_t>(got));
  }
  return OnlineUpdateError::NONE;
}

}  // namespace detail

inline OnlineUpdateCheck runOnlineCheck(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                        const OnlineUpdateRequest &request) {
  OnlineUpdateCheck check;
  bool missing = false;
  OnlineReleaseFile &finished = work.found[0], &beta = work.found[1];
  clearOnlineRelease(finished);
  snprintf(work.url, sizeof(work.url),
           "https://github.com/%s/releases/latest/download/online-update.json",
           request.repository);
  check.error = detail::onlineFetch(link, work, request, finished, missing);
  if (check.error != OnlineUpdateError::NONE && check.error != OnlineUpdateError::NO_BUILD)
    return check;
  check.runningBeta = finished.packed < request.running.packed;
  if (check.error == OnlineUpdateError::NONE && finished.packed > request.running.packed)
    check.offer = &finished;
  if (!request.beta) return check;

  OnlineTagScanner tags;
  OnlineUpdateError error = detail::onlineNewestTag(link, work, request.repository, tags);
  const uint32_t known =
      finished.packed > request.running.packed ? finished.packed : request.running.packed;
  if (error == OnlineUpdateError::NONE && tags.highest() > known) {
    snprintf(work.url, sizeof(work.url),
             "https://github.com/%s/releases/download/v%s/online-update.json",
             request.repository, tags.version());
    error = detail::onlineFetch(link, work, request, beta, missing);
    if (error == OnlineUpdateError::NONE && !missing) {
      if (beta.packed == tags.highest()) {
        beta.beta = true;
        check.offer = &beta;
        check.error = OnlineUpdateError::NONE;
      } else {
        link.note(true, "the file of %s says %s", tags.version(), beta.version);
        error = OnlineUpdateError::BAD_FILE;
      }
    }
  }
  // A finished version on offer is still good news when the betas can't be read.
  if (check.offer == nullptr && error != OnlineUpdateError::NONE) check.error = error;
  return check;
}

namespace detail {

struct OnlineStream {
  OnlineUpdateLink &link;
  static int read(void *context, uint8_t *buffer, size_t capacity) {
    return onlineRead(static_cast<OnlineStream *>(context)->link, buffer, capacity);
  }
  static bool stillSafe(void *context) {
    return static_cast<OnlineStream *>(context)->link.stop() == OnlineUpdateError::NONE;
  }
  static void progress(void *context, uint32_t received, uint32_t) {
    static_cast<OnlineStream *>(context)->link.progress(received);
  }
};

inline OnlineUpdateError onlineOtaError(OtaResult result) {
  switch (result) {
    case OtaResult::BUSY:
    case OtaResult::PENDING_VERIFY:
    case OtaResult::SESSION_CONFLICT:
    case OtaResult::COMMITTED: return OnlineUpdateError::WAITING;
    case OtaResult::RECEIVE_FAILED: return OnlineUpdateError::NO_INTERNET;
    case OtaResult::BAD_LENGTH:
    case OtaResult::TOO_LARGE:
    case OtaResult::BAD_IMAGE:
    case OtaResult::NO_TAG:
    case OtaResult::ARCH_MISMATCH:
    case OtaResult::REVISION_MISMATCH:
    case OtaResult::DOWNGRADE:
    case OtaResult::VERIFY_FAILED:
    case OtaResult::SESSION_IDENTITY_MISMATCH:
    case OtaResult::HASH_MISMATCH: return OnlineUpdateError::BAD_FILE;
    default: return OnlineUpdateError::FAILED;
  }
}

// Opens the image from `offset` on, only if GitHub offers exactly what's left.
// `status` is GitHub's last answer, 0 for none.
inline OnlineUpdateError onlineOpenImage(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                         const OnlineUpdateRequest &request,
                                         const OnlineRelease &release, uint32_t offset,
                                         int &status) {
  snprintf(work.url, sizeof(work.url), "https://github.com/%s/releases/download/v%s/%s",
           request.repository, release.version, release.file);
  status = 0;
  const OnlineUpdateError error = onlineOpen(link, work, request.repository, offset, status);
  if (error != OnlineUpdateError::NONE) return error;
  if (status != (offset == 0 ? 200 : 206)) {
    const OnlineUpdateError unexpected = onlineUnexpected(link, "the image", status);
    return status == 404 ? OnlineUpdateError::CHANGED : unexpected;
  }
  if (link.length() == static_cast<int64_t>(release.size - offset)) return OnlineUpdateError::NONE;
  link.note(true, "the image has %lld bytes left, expected %lu",
            static_cast<long long>(link.length()),
            static_cast<unsigned long>(release.size - offset));
  return OnlineUpdateError::BAD_FILE;
}

// A status is over a kilobyte: these keep it off the stack while TLS runs.
[[gnu::noinline]] inline uint32_t onlineNextOffset(OpenBrewByWeightOta &ota) {
  return ota.snapshot().nextOffset;
}
[[gnu::noinline]] inline bool onlineSessionIs(OpenBrewByWeightOta &ota, const char *transferId) {
  return strcmp(ota.snapshot().session.transferId, transferId) == 0;
}
[[gnu::noinline]] inline bool onlineStaged(OpenBrewByWeightOta &ota, const char *imageSha256) {
  const OtaStatusSnapshot status = ota.snapshot();
  return status.stagedValid && strcmp(status.stagedImageSha256, imageSha256) == 0;
}

inline OnlineUpdateError onlineTransfer(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                        const OnlineUpdateRequest &request,
                                        const OnlineRelease &release, const char *transferId,
                                        OpenBrewByWeightOta &ota) {
  OnlineStream stream{link};
  OtaStreamIo io;
  io.read = OnlineStream::read;
  io.stillSafe = OnlineStream::stillSafe;
  io.progress = OnlineStream::progress;
  io.context = &stream;
  const uint32_t startedAtMs = link.now();
  uint32_t offset = onlineNextOffset(ota);
  // The connection opened before the session starts at the first byte.
  bool connected = offset == 0;
  uint8_t reconnects = 0;
  int status = 0;
  while (offset < release.size) {
    if (link.now() - startedAtMs >= ONLINE_UPDATE_DOWNLOAD_MS) {
      link.note(true, "too slow, %lu of %lu bytes", static_cast<unsigned long>(offset),
                static_cast<unsigned long>(release.size));
      return OnlineUpdateError::NO_INTERNET;
    }
    if (!connected) {
      const OnlineUpdateError error =
          onlineOpenImage(link, work, request, release, offset, status);
      // No answer, or one that only says to come back later: both may pass.
      const bool passing = error == OnlineUpdateError::NO_INTERNET ||
                           (error == OnlineUpdateError::SERVER && (status == 429 || status >= 500));
      if (passing && ++reconnects <= ONLINE_UPDATE_RECONNECTS) {
        link.note(true, "try %u of %u in 10 s, from byte %lu", reconnects,
                  ONLINE_UPDATE_RECONNECTS, static_cast<unsigned long>(offset));
        const uint32_t failedAtMs = link.now();
        while (link.stop() == OnlineUpdateError::NONE &&
               link.now() - failedAtMs < ONLINE_UPDATE_RECONNECT_WAIT_MS)
          link.rest();
        continue;
      }
      if (error != OnlineUpdateError::NONE) return error;
      connected = true;
    }
    const uint32_t left = release.size - offset;
    const OtaResult result = ota.writeRange(
        transferId, offset, left < OTA_TRANSFER_CHUNK_BYTES ? left : OTA_TRANSFER_CHUNK_BYTES, io,
        link.now());
    if (link.stop() != OnlineUpdateError::NONE) return link.stop();
    if (result == OtaResult::OK) {
      offset += left < OTA_TRANSFER_CHUNK_BYTES ? left : OTA_TRANSFER_CHUNK_BYTES;
      reconnects = 0;
      continue;
    }
    link.note(true, "the update stopped at byte %lu: %s", static_cast<unsigned long>(offset),
              otaResultName(result));
    if (result != OtaResult::RECEIVE_FAILED || ++reconnects > ONLINE_UPDATE_RECONNECTS)
      return onlineOtaError(result);
    offset = onlineNextOffset(ota);
    connected = false;
  }
  link.note(false, "downloaded %lu KiB in %lu ms", static_cast<unsigned long>(release.size / 1024U),
            static_cast<unsigned long>(link.now() - startedAtMs));
  return OnlineUpdateError::NONE;
}

}  // namespace detail

// Downloads and selects exactly the version the person accepted. On NONE the
// controller only has to restart. Any failure leaves the running firmware as it is.
inline OnlineUpdateError runOnlineInstall(OnlineUpdateLink &link, OnlineUpdateWork &work,
                                          const OnlineUpdateRequest &request,
                                          const char *version, OpenBrewByWeightOta &ota,
                                          OnlineUpdateCheck &check) {
  // Read the file again: the version may have been withdrawn or replaced.
  check = runOnlineCheck(link, work, request);
  if (check.error != OnlineUpdateError::NONE) return check.error;
  if (check.offer == nullptr || strcmp(check.offer->version, version) != 0) {
    link.note(true, "GitHub now offers %s instead of %s",
              check.offer == nullptr ? "nothing" : check.offer->version, version);
    return OnlineUpdateError::CHANGED;
  }
  const OnlineRelease &release = *check.offer;

  OtaSessionIdentity identity;
  identity.size = release.size;
  memcpy(identity.sha256, release.sha256, sizeof(identity.sha256));
  memcpy(identity.arch, request.running.arch, sizeof(identity.arch));
  memcpy(identity.hardware, request.running.hardware, sizeof(identity.hardware));
  memcpy(identity.machine, request.running.machine, sizeof(identity.machine));
  memcpy(identity.version, release.build, sizeof(identity.version));
  snprintf(identity.transferId, sizeof(identity.transferId), "online-%.32s", release.sha256);

  // Connect first, so a failure here hasn't erased the previous firmware yet.
  int status = 0;
  OnlineUpdateError error = detail::onlineOpenImage(link, work, request, release, 0, status);
  if (error == OnlineUpdateError::NONE) {
    const OtaResult created = ota.createSession(identity, link.now());
    if (created != OtaResult::OK) {
      link.note(true, "the update can't start: %s", otaResultName(created));
      return detail::onlineOtaError(created);
    }
    error = detail::onlineTransfer(link, work, request, release, identity.transferId, ota);
    if (error == OnlineUpdateError::NONE) {
      if (!detail::onlineSessionIs(ota, identity.transferId) ||
          !detail::onlineStaged(ota, release.imageSha256)) {
        link.note(true, "the stored image isn't the published one");
        error = OnlineUpdateError::BAD_FILE;
      } else if ((error = link.stop()) == OnlineUpdateError::NONE) {
        const OtaResult committed = ota.commit();
        if (committed != OtaResult::OK) {
          link.note(true, "the new image can't be selected: %s", otaResultName(committed));
          error = OnlineUpdateError::FAILED;
        }
      }
    }
    if (error != OnlineUpdateError::NONE &&
        detail::onlineSessionIs(ota, identity.transferId))
      (void)ota.discard();
  }
  return error;
}

// From this local time to the next check, between 2 and 3 AM: nobody is making
// coffee, and spreading it keeps controllers from asking GitHub all at once. One
// that just ran, or is about to, counts as tonight's.
inline uint32_t onlineUpdateNightWaitMs(uint32_t localSec, uint32_t random) {
  constexpr uint32_t hour = 60U * 60U, day = 24U * hour;
  const uint32_t wait = (2U * hour + random % hour + day - localSec % day) % day;
  return (wait < hour ? wait + day : wait) * 1000U;
}

// When to look by itself: soon after starting and then every night. It lives only
// in memory. After a crash it waits a whole day, so a fault in this code could
// never restart the controller again and again.
class OnlineUpdateSchedule {
 public:
  void begin(uint32_t now, bool afterCrash) {
    wait(now, afterCrash ? ONLINE_UPDATE_DAY_MS : ONLINE_UPDATE_FIRST_CHECK_MS);
  }
  void postpone(uint32_t now) { wait(now, ONLINE_UPDATE_POSTPONE_MS); }
  // Stays due until a check ends, however long the setting is off or there's no
  // Wi-Fi: a tick alone reads as the future again after 25 days.
  bool due(uint32_t now) { return due_ = due_ || tickReached(now, dueAtMs_); }
  uint32_t waitMs(uint32_t now) const { return due_ ? 0 : dueAtMs_ - now; }
  void done(uint32_t now, bool ok, uint32_t nightWaitMs) {
    retried_ = !ok && !retried_;
    wait(now, retried_ ? ONLINE_UPDATE_RETRY_MS : nightWaitMs);
  }

 private:
  void wait(uint32_t now, uint32_t ms) {
    dueAtMs_ = now + ms;
    due_ = false;
  }

  uint32_t dueAtMs_ = 0;
  bool retried_ = false, due_ = false;
};

}  // namespace openbrewbyweight
