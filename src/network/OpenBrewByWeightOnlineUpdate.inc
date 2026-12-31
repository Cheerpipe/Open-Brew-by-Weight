// Online updates (docs/ARCHITECTURE.md#online-updates): the HTTPS client, the
// transient "fw_update" task that checks or installs, the daily check and
// /api/v1/updates. OpenBrewByWeightOnlineUpdate.h decides what may be installed,
// and the OTA service writes it exactly as it writes an uploaded file.

namespace openbrewbyweight {
namespace {

constexpr uint32_t ONLINE_UPDATE_CONNECT_MS = 15000;
// Verifying GitHub's certificates takes most of it.
constexpr uint32_t ONLINE_UPDATE_ANSWER_MS = 30000;
// An open connection answers in well under a second, or GitHub already closed it.
constexpr uint32_t ONLINE_UPDATE_REUSED_ANSWER_MS = 5000;
// What's worth reading of an old answer to keep its connection: the feed, not an image.
constexpr int64_t ONLINE_UPDATE_LEFTOVER_MAX = 128 * 1024;
constexpr char ONLINE_UPDATE_SITE[] = "https://github.com/";
constexpr int ONLINE_UPDATE_POLL_MS = 1000;
// Above SPIRAM_MALLOC_ALWAYSINTERNAL (2048): the client's buffers land in PSRAM.
constexpr int ONLINE_UPDATE_CLIENT_BUFFER = 4096;
constexpr time_t ONLINE_UPDATE_CLOCK_SET = 1700000000;

// Written by the task and read by httpd and the network task under dataMux_.
struct OnlineUpdateState {
  OnlineRelease offer;   // no version when there is nothing newer
  char *more = nullptr;  // its text after the notes, in PSRAM only while there is some
  OnlineUpdateSchedule schedule;
  OnlineUpdateJob job = OnlineUpdateJob::IDLE;
  OnlineUpdateError checkError = OnlineUpdateError::NONE, installError = OnlineUpdateError::NONE;
  bool scheduled = false, automatic = false, runningBeta = false;
  uint32_t checkedAtUtcSec = 0, received = 0, expected = 0;
  char requested[OTA_VERSION_CAPACITY] = {};  // empty for a check
};
OPEN_BREW_BY_WEIGHT_PSRAM_BSS OnlineUpdateState g_online;

// Apart, so the status it reads isn't on the stack while TLS runs.
[[gnu::noinline]] void readRunningImage(OtaImageTag &running) {
  running = OpenBrewByWeightOta::instance().snapshot(false).running;
}

}  // namespace

// Keeps a connection to github.com and another to its storage between requests,
// because verifying github.com's certificates takes this chip over 5 seconds.
class OnlineUpdateHttp final : public OnlineUpdateLink {
 public:
  OnlineUpdateHttp(OpenBrewByWeightNetwork &network, bool automatic, bool install)
      : network_(network), automatic_(automatic), install_(install) {}
  ~OnlineUpdateHttp() override {
    for (esp_http_client_handle_t &client : clients_) close(client);
  }

  int open(const char *url, uint32_t offset) override {
    storage_ = strncmp(url, ONLINE_UPDATE_SITE, sizeof(ONLINE_UPDATE_SITE) - 1) != 0;
    for (bool reuse = true;; reuse = false) {
      // A short gap in the Wi-Fi or a scale being found doesn't end the download.
      const uint32_t waitingAtMs = millis();
      while (!mayConnect()) {
        if (!waiting(waitingAtMs, ONLINE_UPDATE_CONNECT_MS)) return 0;
        rest();
      }
      const bool reused = reuse && finishAnswer() &&
                          esp_http_client_set_url(clients_[storage_], url) == ESP_OK;
      const int status = ask(url, offset, reused);
      // The image takes minutes: github.com doesn't stay connected for nothing.
      if (storage_ && length() > ONLINE_UPDATE_LEFTOVER_MAX) close(clients_[0]);
      if (status != 0 || !reused || stop() != OnlineUpdateError::NONE) return status;
    }
  }

  int64_t length() const override {
    return clients_[storage_] == nullptr
               ? -1 : esp_http_client_get_content_length(clients_[storage_]);
  }
  const char *location() const override { return location_[0] == '\0' ? nullptr : location_; }

  int read(uint8_t *buffer, size_t capacity) override {
    if (clients_[storage_] == nullptr) return BROKEN;
    const int got = esp_http_client_read(
        clients_[storage_], reinterpret_cast<char *>(buffer),
        static_cast<int>(std::min<size_t>(capacity, ONLINE_UPDATE_CLIENT_BUFFER)));
    return got == -ESP_ERR_HTTP_EAGAIN ? NOTHING_YET : got < 0 ? BROKEN : got;
  }

  // Keeps the first reason: a paddle flicked back must not hide why it ended.
  // Asked at least once a second, so an install that waits for the network still
  // keeps Bluetooth with the machine quiet.
  OnlineUpdateError stop() override {
    if (install_) outboundFirmwareUpdateAtMs.store(millis(), std::memory_order_release);
    if (stopped_ != OnlineUpdateError::NONE) return stopped_;
    if (network_.onlineUpdateCancel_.load(std::memory_order_acquire))
      stopped_ = OnlineUpdateError::CANCELLED;
    else if (!network_.onlineUpdateAllowed() || (automatic_ && outboundScaleInhibited()))
      stopped_ = OnlineUpdateError::BUSY;
    return stopped_;
  }

  void rest() override { vTaskDelay(pdMS_TO_TICKS(100)); }
  uint32_t now() const override { return millis(); }

  void progress(uint32_t received) override {
    uint32_t expected;
    {
      TaskLockGuard lock(network_.dataMux_);
      g_online.received = received;
      expected = g_online.expected;
    }
    const uint32_t quarter =
        expected == 0 ? 0 : static_cast<uint32_t>(uint64_t{received} * 4U / expected);
    if (quarter == loggedQuarter_) return;
    loggedQuarter_ = quarter;
    note(false, "received %lu/%lu KiB", static_cast<unsigned long>(received / 1024U),
         static_cast<unsigned long>(expected / 1024U));
  }

  void note(bool problem, const char *format, ...) override {
    char text[ONLINE_UPDATE_NOTE_CAPACITY];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    serialTraceCategoryf(problem ? LogLevel::WARNING : LogLevel::INFO, DebugCategory::UPDATE,
                         "Online update: %s", text);
  }

 private:
  bool mayConnect() const { return network_.stationOnline() && !outboundScaleInhibited(); }
  bool waiting(uint32_t sinceMs, uint32_t limitMs) {
    return stop() == OnlineUpdateError::NONE && millis() - sinceMs < limitMs;
  }

  static void close(esp_http_client_handle_t &client) {
    if (client != nullptr) (void)esp_http_client_cleanup(client);
    client = nullptr;
  }

  // Reads what the last answer left, so its connection can take another request.
  // location_ is free until the next answer.
  bool finishAnswer() {
    if (length() < 0 || length() > ONLINE_UPDATE_LEFTOVER_MAX) return false;
    const uint32_t startedAtMs = millis();
    int got;
    while ((got = read(reinterpret_cast<uint8_t *>(location_), sizeof(location_))) > 0)
      if (!waiting(startedAtMs, ONLINE_UPDATE_REUSED_ANSWER_MS)) return false;
    return got == 0;
  }

  int ask(const char *url, uint32_t offset, bool reused) {
    esp_http_client_handle_t &client = clients_[storage_];
    location_[0] = '\0';
    if (!reused) {
      close(client);
      esp_http_client_config_t config{};
      config.url = url;
      config.timeout_ms = ONLINE_UPDATE_POLL_MS;
      config.disable_auto_redirect = true;
      config.crt_bundle_attach = esp_crt_bundle_attach;
      config.event_handler = httpEvent;
      config.user_data = this;
      config.buffer_size = ONLINE_UPDATE_CLIENT_BUFFER;
      config.buffer_size_tx = ONLINE_UPDATE_CLIENT_BUFFER;
      config.is_async = true;
      client = esp_http_client_init(&config);
    }
    char range[24];
    snprintf(range, sizeof(range), "bytes=%lu-", static_cast<unsigned long>(offset));
    if (client != nullptr) (void)esp_http_client_delete_header(client, "Range");
    if (client == nullptr ||
        esp_http_client_set_header(client, "User-Agent", "OpenBrewByWeight/1") != ESP_OK ||
        (offset != 0 && esp_http_client_set_header(client, "Range", range) != ESP_OK)) {
      close(client);
      return 0;
    }
    // What the log calls this request. The storage's address carries a signature.
    char what[40];
    const char *const path = strstr(url, "/releases");
    if (storage_) snprintf(what, sizeof(what), "storage from %lu", static_cast<unsigned long>(offset));
    else snprintf(what, sizeof(what), "%s", path == nullptr ? "" : path + sizeof("/releases") - 1);
    const uint32_t startedAtMs = millis();
    const uint32_t limitMs = reused ? ONLINE_UPDATE_REUSED_ANSWER_MS : ONLINE_UPDATE_ANSWER_MS;
    esp_err_t opened;
    while ((opened = esp_http_client_open(client, 0)) == ESP_ERR_HTTP_EAGAIN &&
           waiting(startedAtMs, limitMs))
      vTaskDelay(pdMS_TO_TICKS(10));
    const uint32_t connectedMs = millis() - startedAtMs;
    int64_t headers = ESP_FAIL;
    if (opened == ESP_OK)
      while ((headers = esp_http_client_fetch_headers(client)) == -ESP_ERR_HTTP_EAGAIN &&
             waiting(startedAtMs, limitMs)) {
      }
    if (headers >= 0) {
      const int status = esp_http_client_get_status_code(client);
      serialTraceCategoryf(LogLevel::DEBUG, DebugCategory::UPDATE,
                           "Online update: GET %s http=%d %s %lu ms, answered %lu ms, %lldB, "
                           "%luMHz", what, status, reused ? "reused" : "connected",
                           static_cast<unsigned long>(connectedMs),
                           static_cast<unsigned long>(millis() - startedAtMs),
                           static_cast<long long>(length()),
                           static_cast<unsigned long>(cpuFrequencyMhz()));
      return status;
    }
    if (stop() == OnlineUpdateError::NONE) {
      int tlsError = 0, tlsFlags = 0;
      const int socketErrno = esp_http_client_get_errno(client);
      (void)esp_http_client_get_and_clear_last_tls_error(client, &tlsError, &tlsFlags);
      serialTraceCategoryf(reused ? LogLevel::DEBUG : LogLevel::WARNING, DebugCategory::UPDATE,
                           "Online update: %.20s: %s %lu ms (%s errno=%d tls=-0x%x flags=0x%x)",
                           what, reused ? "reconnects after" : "no answer in",
                           static_cast<unsigned long>(millis() - startedAtMs),
                           esp_err_to_name(opened), socketErrno, -tlsError, tlsFlags);
    }
    close(client);
    return 0;
  }

  static esp_err_t httpEvent(esp_http_client_event_t *event) {
    OnlineUpdateHttp &self = *static_cast<OnlineUpdateHttp *>(event->user_data);
    if (event->event_id == HTTP_EVENT_ON_HEADER &&
        strcasecmp(event->header_key, "Location") == 0 &&
        strlen(event->header_value) < sizeof(self.location_))
      strcpy(self.location_, event->header_value);
    return ESP_OK;
  }

  OpenBrewByWeightNetwork &network_;
  const bool automatic_, install_;
  OnlineUpdateError stopped_ = OnlineUpdateError::NONE;
  esp_http_client_handle_t clients_[2] = {};  // github.com, its storage
  bool storage_ = false;                      // which one has the current answer
  uint32_t loggedQuarter_ = 0;
  char location_[ONLINE_UPDATE_URL_CAPACITY] = {};
};

bool OpenBrewByWeightNetwork::stationOnline() const {
  TaskLockGuard lock(dataMux_);
  return status_.staState == StaState::CONNECTED && status_.iface.staIp[0] != '\0';
}

// Never during a shot, a rinse, a cleaning or the wait for the final weight.
bool OpenBrewByWeightNetwork::onlineUpdateAllowed() const {
  return controlAllowsConfiguration(controlGate()) &&
         !outboundShotActive.load(std::memory_order_acquire) &&
         !outboundRinseActive.load(std::memory_order_acquire) &&
         !outboundDripActive.load(std::memory_order_acquire);
}

// With dataMux_ held: how a check ended and when the next one is. Without the time
// there's no night to wait for, so the next one stays as it was.
static void noteOnlineCheck(OnlineUpdateError error, bool ok, const char *timezoneId) {
  g_online.checkError = error;
  const time_t utcSec = time(nullptr);
  if (utcSec < ONLINE_UPDATE_CLOCK_SET) return;
  int16_t offsetMinutes = 0;
  (void)timeZoneOffsetAtOrUtc(timezoneId, static_cast<uint32_t>(utcSec), offsetMinutes);
  g_online.schedule.done(millis(), ok, onlineUpdateNightWaitMs(
      static_cast<uint32_t>(utcSec + offsetMinutes * 60), esp_random()));
}

static void logNextOnlineCheck(uint32_t waitMs) {
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::UPDATE,
                       "Online update: next check in %lu min",
                       static_cast<unsigned long>(waitMs / 60000U));
}

// `version` is the one to install, or empty to only check. False when another
// job is running. Too little memory for the task ends the job at once, as any
// other failure does.
bool OpenBrewByWeightNetwork::startOnlineUpdate(const char *version, bool automatic) {
  if (onlineUpdateRunning_.exchange(true)) return false;
  powerUpdating.store(true, std::memory_order_release);
  onlineUpdateCancel_.store(false, std::memory_order_release);
  {
    TaskLockGuard lock(dataMux_);
    g_online.job = version[0] == '\0' ? OnlineUpdateJob::CHECKING : OnlineUpdateJob::DOWNLOADING;
    g_online.automatic = automatic;
    // A page may still be about to read how the last install ended.
    if (version[0] != '\0') g_online.installError = OnlineUpdateError::NONE;
    g_online.received = 0;
    g_online.expected = version[0] == '\0' ? 0 : g_online.offer.size;
    copyCString(g_online.requested, sizeof(g_online.requested), version);
  }
  if (xTaskCreatePinnedToCore(onlineUpdateTask, "fw_update", HTTP_SERVER_TASK_STACK_SIZE, this,
                              tskIDLE_PRIORITY + FW_UPDATE_TASK_PRIORITY_OFFSET, nullptr,
                              0) == pdPASS)
    return true;
  serialTraceCategory(LogLevel::WARNING, DebugCategory::UPDATE,
                      "Online update: not enough memory to start");
  {
    TaskLockGuard lock(dataMux_);
    g_online.job = OnlineUpdateJob::IDLE;
    if (version[0] != '\0') g_online.installError = OnlineUpdateError::FAILED;
    else noteOnlineCheck(OnlineUpdateError::FAILED, false, settings_.runtime.timezoneId);
  }
  powerUpdating.store(false, std::memory_order_release);
  onlineUpdateRunning_.store(false);
  return true;
}

void OpenBrewByWeightNetwork::onlineUpdateTask(void *context) {
  OpenBrewByWeightNetwork &self = *static_cast<OpenBrewByWeightNetwork *>(context);
  self.runOnlineUpdate();
  powerUpdating.store(false, std::memory_order_release);
  self.onlineUpdateRunning_.store(false);
  vTaskDelete(nullptr);
}

void OpenBrewByWeightNetwork::runOnlineUpdate() {
  struct Job {
    OnlineUpdateWork work;
    OnlineUpdateHttp link;
    OnlineUpdateRequest request;
    Job(OpenBrewByWeightNetwork &network, bool automatic, bool install)
        : link(network, automatic, install) {}
  };
  const uint32_t startedAtMs = millis();
  char version[OTA_VERSION_CAPACITY];
  bool automatic, beta;
  {
    TaskLockGuard lock(dataMux_);
    copyCString(version, sizeof(version), g_online.requested);
    automatic = g_online.automatic;
    beta = settings_.runtime.updateCheckEnabled && settings_.runtime.updateBetaEnabled;
  }
  const bool install = version[0] != '\0';
  OnlineUpdateCheck check;
  check.error = OnlineUpdateError::FAILED;
  uint32_t installedVersion = 0;
  void *const memory = allocExternal(sizeof(Job));
  Job *const job = memory == nullptr ? nullptr : new (memory) Job(*this, automatic, install);
  if (job != nullptr) {
    job->request.repository = FW_UPDATE_REPOSITORY;
    readRunningImage(job->request.running);
    job->request.beta = beta;
    job->link.note(false, "%s %s from %s, betas %s",
                   install ? "install" : automatic ? "daily check" : "check", version,
                   FW_VERSION, beta ? "on" : "off");
    if (time(nullptr) < ONLINE_UPDATE_CLOCK_SET) check.error = OnlineUpdateError::NO_CLOCK;
    else if (!install) check = runOnlineCheck(job->link, job->work, job->request);
  }
  OnlineUpdateError error = check.error;
  if (install && job != nullptr && error != OnlineUpdateError::NO_CLOCK) {
    error = otaRestartPending_.load(std::memory_order_acquire)
                ? OnlineUpdateError::WAITING
                : runOnlineInstall(job->link, job->work, job->request, version,
                                   OpenBrewByWeightOta::instance(), check);
    if (error == OnlineUpdateError::NONE) installedVersion = check.offer->packed;
  }
  const bool restarting = installedVersion != 0 && restartIntoUpdate(installedVersion);
  const HeapCapSnapshot heap = sampleHeapCaps(false);
  serialTraceCategoryf(
      error == OnlineUpdateError::NONE || error == OnlineUpdateError::BUSY ||
              error == OnlineUpdateError::CANCELLED ? LogLevel::INFO : LogLevel::WARNING,
      DebugCategory::UPDATE,
      "Online update: %s%s %s in %lu ms, offered=%s%s",
      install ? "install " : automatic ? "daily check" : "check", version,
      error == OnlineUpdateError::NONE ? "done" : onlineUpdateErrorName(error),
      static_cast<unsigned long>(millis() - startedAtMs),
      check.offer == nullptr ? "none" : check.offer->build,
      check.offer != nullptr && check.offer->beta ? " (beta)" : "");
  serialTraceCategoryf(
      LogLevel::DEBUG, DebugCategory::UPDATE,
      "Online update: internal free=%lu minimum=%lu largest=%lu stack left=%lu",
      static_cast<unsigned long>(heap.internalFree),
      static_cast<unsigned long>(heap.internalMinimum),
      static_cast<unsigned long>(heap.internalLargest),
      static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
  uint32_t nextCheckMs = 0;
  const size_t moreSize = check.offer == nullptr ? 0 : strlen(check.offer->more) + 1;
  char *more = moreSize == 0 ? nullptr : static_cast<char *>(allocExternal(moreSize));
  if (more != nullptr) memcpy(more, check.offer->more, moreSize);
  {
    TaskLockGuard lock(dataMux_);
    const bool checked = check.error == OnlineUpdateError::NONE ||
                         check.error == OnlineUpdateError::NO_BUILD;
    if (checked) {
      g_online.checkedAtUtcSec = static_cast<uint32_t>(time(nullptr));
      g_online.runningBeta = check.runningBeta;
      if (check.offer != nullptr) g_online.offer = *check.offer;
      else clearOnlineRelease(g_online.offer);
      std::swap(g_online.more, more);
    }
    // A daily check that met a shot isn't a problem to show: it runs again soon.
    if (automatic && check.error == OnlineUpdateError::BUSY) {
      g_online.schedule.postpone(millis());
    } else if (!install || checked) {
      noteOnlineCheck(check.error, checked, settings_.runtime.timezoneId);
    }
    nextCheckMs = settings_.runtime.updateCheckEnabled ? g_online.schedule.waitMs(millis()) : 0;
    if (install) g_online.installError = error;
    g_online.job = restarting ? OnlineUpdateJob::RESTARTING : OnlineUpdateJob::IDLE;
  }
  heapCapsFree(more);
  if (nextCheckMs != 0) logNextOnlineCheck(nextCheckMs);
  if (job != nullptr) {
    job->~Job();
    heapCapsFree(memory);
  }
}

// The image is already selected, so it boots on the next restart however it
// happens. As after a file, the restart itself waits for the control task.
bool OpenBrewByWeightNetwork::restartIntoUpdate(uint32_t packedVersion) {
  log(DebugCategory::UPDATE, DebugCode::OTA_FLASH_COMMITTED, static_cast<int32_t>(packedVersion));
  noteRestartCause(RestartCause::UPDATE);
  WebCommand command;
  command.type = WebCommandType::RESTART;
  command.requestId = allocateRequestId();
  for (uint8_t attempt = 0; !callbacks_.enqueueWebCommand(command); ++attempt) {
    if (attempt == 20) return false;
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  otaRestartRequestedAtMs_.store(millis(), std::memory_order_relaxed);
  otaRestartPending_.store(true, std::memory_order_release);
  return true;
}

// Network task: the daily check, only while nothing else needs the radio.
void OpenBrewByWeightNetwork::serviceOnlineUpdate(uint32_t now, bool online) {
  if (FW_UPDATE_REPOSITORY[0] == '\0' || firmwareCompatibilityMode()) return;
  if (!g_online.scheduled) {
    const bool afterCrash = currentSafetyResetIsUnsafe();
    bool enabled;
    {
      TaskLockGuard lock(dataMux_);
      g_online.scheduled = true;
      g_online.schedule.begin(now, afterCrash);
      enabled = settings_.runtime.updateCheckEnabled;
    }
    if (enabled) logNextOnlineCheck(afterCrash ? ONLINE_UPDATE_DAY_MS : ONLINE_UPDATE_FIRST_CHECK_MS);
  }
  {
    TaskLockGuard lock(dataMux_);
    if (!g_online.schedule.due(now) || !settings_.runtime.updateCheckEnabled ||
        g_online.job != OnlineUpdateJob::IDLE)
      return;
  }
  if (!online || time(nullptr) < ONLINE_UPDATE_CLOCK_SET || outboundScaleInhibited() ||
      scaleConnecting_.load(std::memory_order_acquire) || !onlineUpdateAllowed())
    return;
  const OtaPublishedState ota = OpenBrewByWeightOta::publishedState();
  if (!ota.confirmed || ota.busy || ota.imagePending) return;
  (void)startOnlineUpdate("", true);
}

// Home's card: the version on offer, empty when there is nothing to say. A
// version that already failed on this controller isn't announced again.
void OpenBrewByWeightNetwork::onlineUpdateNotice(char (&version)[OTA_VERSION_CAPACITY],
                                                 bool &beta, bool &running) const {
  const bool restartPending = otaRestartPending_.load(std::memory_order_acquire);
  TaskLockGuard lock(dataMux_);
  const RuntimeConfig &config = settings_.runtime;
  const OnlineRelease &offer = g_online.offer;
  running = g_online.job == OnlineUpdateJob::DOWNLOADING ||
            (g_online.job == OnlineUpdateJob::RESTARTING && restartPending);
  const bool shown =
      running || (config.updateCheckEnabled && (!offer.beta || config.updateBetaEnabled) &&
                  strcmp(offer.imageSha256, OpenBrewByWeightOta::instance().rolledBackImage()) != 0);
  beta = shown && offer.beta;
  copyCString(version, sizeof(version), shown ? offer.version : "");
}

esp_err_t OpenBrewByWeightNetwork::sendOnlineUpdate(httpd_req_t *request, const char *httpStatus) {
  constexpr size_t capacity = ONLINE_UPDATE_NOTES_CAPACITY + ONLINE_UPDATE_MORE_CAPACITY + 1024;
  char *const reply = static_cast<char *>(allocExternal(capacity));
  if (reply == nullptr) return workBufBusy(request);
  const OpenBrewByWeightOta &ota = OpenBrewByWeightOta::instance();
  const bool restartPending = otaRestartPending_.load(std::memory_order_acquire);
  // Installed, but the restart never came: only someone's tap is missing.
  const bool installed = ota.snapshot(false).state == OtaState::COMMITTED;
  const auto text = [](bool value) { return value ? "true" : "false"; };
  int written;
  {
    TaskLockGuard lock(dataMux_);
    const OnlineRelease &offer = g_online.offer;
    const bool includeBeta =
        settings_.runtime.updateCheckEnabled && settings_.runtime.updateBetaEnabled;
    const bool idle = g_online.job == OnlineUpdateJob::IDLE ||
                      (g_online.job == OnlineUpdateJob::RESTARTING && !restartPending);
    written = snprintf(
        reply, capacity,
        "{\"supported\":%s,\"job\":\"%s\",\"receivedBytes\":%lu,\"expectedBytes\":%lu,"
        "\"checkedAtUtcSec\":%lu,\"checkError\":\"%s\",\"installError\":\"%s\","
        "\"runningBeta\":%s,\"includeBeta\":%s,\"restartNeeded\":%s,\"offer\":",
        text(FW_UPDATE_REPOSITORY[0] != '\0'),
        onlineUpdateJobName(idle ? OnlineUpdateJob::IDLE : g_online.job),
        static_cast<unsigned long>(g_online.received),
        static_cast<unsigned long>(g_online.expected),
        static_cast<unsigned long>(g_online.checkedAtUtcSec),
        onlineUpdateErrorName(g_online.checkError), onlineUpdateErrorName(g_online.installError),
        text(g_online.runningBeta), text(includeBeta), text(idle && installed));
    if (offer.version[0] == '\0' || (offer.beta && !includeBeta)) {
      written += snprintf(reply + written, capacity - written, "null}");
    } else {
      // The notes are only read before starting: progress polls leave them out.
      written += snprintf(
          reply + written, capacity - written,
          "{\"version\":\"%s\",\"build\":\"%s\",\"beta\":%s,\"untested\":%s,\"size\":%lu,\"released\":\"%s\","
          "\"image\":\"%.16s\",\"rolledBack\":%s,\"notes\":%s,\"more\":%s}}",
          offer.version, offer.build, text(offer.beta), text(offer.untested),
          static_cast<unsigned long>(offer.size), offer.released, offer.imageSha256,
          text(strcmp(offer.imageSha256, ota.rolledBackImage()) == 0), idle ? offer.notes : "[]",
          idle && g_online.more != nullptr ? g_online.more : "\"\"");
    }
  }
  const esp_err_t sent = sendJson(request, httpStatus, reply);
  heapCapsFree(reply);
  return sent;
}

// GET reports; POST {"action":"check"|"cancel"} or {"action":"install","version":"X.Y.Z"}.
esp_err_t OpenBrewByWeightNetwork::onlineUpdateHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (request->method == HTTP_GET) return self.sendOnlineUpdate(request, STATUS_OK);
  const esp_err_t bodyStatus = self.lockJsonBody(request, nullptr, "ONLINE_UPDATE_ACTION_INVALID");
  if (bodyStatus != ESP_OK) return bodyStatus;
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  static const char *const fields[] = {"action", "version"};
  char action[8] = {}, version[OTA_VERSION_CAPACITY] = {};
  uint32_t packed = 0;
  const bool parsed = root != nullptr && jsonHasOnlyUniqueFields(root, fields, 2) &&
                      jsonString(root, "action", action, sizeof(action), false);
  const bool install = parsed && strcmp(action, "install") == 0;
  const bool cancel = parsed && strcmp(action, "cancel") == 0;
  const bool valid = install ? jsonString(root, "version", version, sizeof(version), false) &&
                                   parseOnlineVersion(version, packed)
                             : (cancel || (parsed && strcmp(action, "check") == 0)) &&
                                   !jsonFieldPresent(root, "version");
  if (root != nullptr) cJSON_Delete(root);
  self.unlockJsonBody();
  if (!valid)
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_REQUEST"_api, nullptr,
                     "ONLINE_UPDATE_ACTION_INVALID"_api);
  if ((install || cancel) && !self.authorizeOtaRequest(request))
    return sendError(request, STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api, nullptr,
                     "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  if (cancel) {
    self.onlineUpdateCancel_.store(true, std::memory_order_release);
    return self.sendOnlineUpdate(request, STATUS_ACCEPTED);
  }
  if (FW_UPDATE_REPOSITORY[0] == '\0')
    return sendError(request, STATUS_CONFLICT, "ONLINE_UPDATE_UNAVAILABLE"_api, nullptr,
                     "ONLINE_UPDATE_UNAVAILABLE"_api);
  if (!self.onlineUpdateAllowed())
    return sendError(request, STATUS_CONFLICT, "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api, nullptr,
                     "OTA_UPDATE_REQUIRES_READY"_api);
  if (!self.startOnlineUpdate(version, false))
    return sendError(request, STATUS_CONFLICT, "ONLINE_UPDATE_RUNNING"_api, nullptr,
                     "ONLINE_UPDATE_RUNNING"_api);
  return self.sendOnlineUpdate(request, STATUS_ACCEPTED);
}

}  // namespace openbrewbyweight
