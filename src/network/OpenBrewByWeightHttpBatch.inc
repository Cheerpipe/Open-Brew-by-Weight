// ESP-IDF writes every response header in four socket sends, so a response
// left as a lone status line whose ACK, delayed by modem sleep, held the rest
// back (Nagle). The httpd task batches what a handler sends into whole TCP
// segments instead; the last, partial one leaves when the handler returns.
// Only one handler runs at a time, so one buffer serves them all. A request
// handed to ota_worker leaves the batch first: that task sends unbatched.
constexpr size_t kHttpBatchBytes = 1440;  // CONFIG_LWIP_TCP_MSS
OPEN_BREW_BY_WEIGHT_PSRAM_BSS char httpBatch[kHttpBatchBytes];
size_t httpBatchUsed = 0;
bool httpBatchSplit = false, httpBatchFailed = false;
std::atomic<int> httpBatchFd{-1};  // ota_worker compares its own socket

int httpSocketSend(int fd, const char *data, size_t length) {
  const ssize_t sent = send(fd, data, length, 0);
  if (sent >= 0) return static_cast<int>(sent);
  const int error = errno;
  ESP_LOG_LEVEL(ESP_LOG_WARN, "httpd_txrx", "error in send : %d", error);
  return error == EAGAIN || error == EINTR ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

bool httpBatchWrite(int fd, const char *data, size_t length) {
  while (length > 0 && !httpBatchFailed) {
    const int sent = httpSocketSend(fd, data, length);
    httpBatchFailed = sent <= 0;
    if (httpBatchFailed) break;
    data += sent;
    length -= static_cast<size_t>(sent);
  }
  return !httpBatchFailed;
}

// The httpd send function of every plain HTTP session.
int httpBatchSend(httpd_handle_t, int fd, const char *data, size_t length, int) {
  if (data == nullptr) return HTTPD_SOCK_ERR_INVALID;
  if (fd != httpBatchFd.load(std::memory_order_relaxed)) return httpSocketSend(fd, data, length);
  if (httpBatchFailed) return HTTPD_SOCK_ERR_FAIL;
  size_t taken = 0;
  if (httpBatchUsed + length > kHttpBatchBytes) {
    if (httpBatchUsed > 0) {
      taken = kHttpBatchBytes - httpBatchUsed;
      memcpy(httpBatch + httpBatchUsed, data, taken);
      httpBatchUsed = 0;
      if (!httpBatchWrite(fd, httpBatch, kHttpBatchBytes)) return HTTPD_SOCK_ERR_FAIL;
    }
    // Whole segments of a large body go straight from their source.
    const size_t whole = (length - taken) / kHttpBatchBytes * kHttpBatchBytes;
    if (!httpBatchWrite(fd, data + taken, whole)) return HTTPD_SOCK_ERR_FAIL;
    taken += whole;
    httpBatchSplit = true;
  }
  memcpy(httpBatch + httpBatchUsed, data + taken, length - taken);
  httpBatchUsed += length - taken;
  return static_cast<int>(length);
}

void httpBatchBegin(httpd_handle_t server, int fd) {
  httpBatchUsed = 0;
  httpBatchSplit = httpBatchFailed = false;
  httpBatchFd.store(
      httpd_sess_set_send_override(server, fd, httpBatchSend) == ESP_OK ? fd : -1,
      std::memory_order_relaxed);
}

// Sends what is left and reports whether the whole response was accepted.
bool httpBatchEnd(int fd) {
  if (httpBatchFd.exchange(-1, std::memory_order_relaxed) != fd) return true;
  if (httpBatchUsed > 0 && httpBatchSplit) {
    // Earlier segments may be unacknowledged: do not let Nagle hold the tail.
    const int noDelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &noDelay, sizeof(noDelay));
  }
  return httpBatchWrite(fd, httpBatch, httpBatchUsed);
}

// ota_worker writes its small pieces one by one: Nagle must gather them.
void httpBatchRelease(int fd) {
  (void)httpBatchEnd(fd);
  const int noDelay = 0;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &noDelay, sizeof(noDelay));
}
