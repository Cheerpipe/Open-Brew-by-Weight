#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <string>
#include <sys/socket.h>
#include <vector>

namespace {
using httpd_handle_t = void *;
using httpd_send_func_t = int (*)(httpd_handle_t, int, const char *, size_t, int);
constexpr int ESP_OK = 0;
constexpr int HTTPD_SOCK_ERR_FAIL = -1, HTTPD_SOCK_ERR_INVALID = -2, HTTPD_SOCK_ERR_TIMEOUT = -3;

httpd_send_func_t installed = nullptr;
int installResult = ESP_OK;
int httpd_sess_set_send_override(httpd_handle_t, int, httpd_send_func_t fn) {
  if (installResult == ESP_OK) installed = fn;
  return installResult;
}

std::string wire;
std::vector<size_t> sends;
std::deque<ssize_t> results;  // Empty: accept everything; negative: errno.
int noDelay = 0, options = 0, warnings = 0;
ssize_t testSend(int, const char *data, size_t length, int) {
  ssize_t sent = static_cast<ssize_t>(length);
  if (!results.empty()) {
    sent = results.front();
    results.pop_front();
  }
  if (sent < 0) {
    errno = static_cast<int>(-sent);
    return -1;
  }
  wire.append(data, static_cast<size_t>(sent));
  sends.push_back(static_cast<size_t>(sent));
  return sent;
}
int testSetsockopt(int, int level, int name, const void *value, unsigned) {
  assert(level == IPPROTO_TCP && name == TCP_NODELAY);
  noDelay = *static_cast<const int *>(value);
  ++options;
  return 0;
}

#define send testSend
#define setsockopt testSetsockopt
#define ESP_LOG_LEVEL(level, tag, ...) (++warnings)
#define OPEN_BREW_BY_WEIGHT_PSRAM_BSS
#include "network/OpenBrewByWeightHttpBatch.inc"
#undef ESP_LOG_LEVEL
#undef setsockopt
#undef send

void reset() {
  wire.clear(); sends.clear(); results.clear();
  installed = nullptr; installResult = ESP_OK;
  noDelay = options = warnings = 0;
}
// Writes like httpd_send_all(): repeats until everything is taken.
bool put(const std::string &text, int fd = 1) {
  size_t done = 0;
  while (done < text.size()) {
    const int sent = installed(nullptr, fd, text.data() + done, text.size() - done, 0);
    if (sent < 0) return false;
    done += static_cast<size_t>(sent);
  }
  return true;
}
// The pieces httpd_resp_send() issues for six extra headers.
std::string headers() {
  std::string all = "HTTP/1.1 200 OK\r\nContent-Type: text/javascript\r\nContent-Length: 1\r\n";
  assert(put(all));
  for (int i = 0; i < 6; ++i)
    for (const char *piece : {"X-Content-Type-Options", ": ", "nosniff", "\r\n"}) {
      assert(put(piece));
      all += piece;
    }
  assert(put("\r\n"));
  return all + "\r\n";
}
std::string body(size_t length) {
  std::string text(length, '\0');
  for (size_t i = 0; i < length; ++i) text[i] = static_cast<char>('a' + i % 23);
  return text;
}
}  // namespace

int main() {
  // A 304 or a small JSON reply: one send, and no option to set.
  reset();
  httpBatchBegin(nullptr, 1);
  std::string expected = headers();
  assert(sends.empty());
  assert(httpBatchEnd(1) && wire == expected && sends.size() == 1 && options == 0);

  // Every body size around the segment edges arrives intact, in whole
  // segments except the last, whose ACK wait Nagle must not impose.
  for (size_t length : {size_t{1}, size_t{900}, size_t{1439}, size_t{1440}, size_t{1441},
                        size_t{2880}, size_t{4321}, size_t{70815}}) {
    reset();
    httpBatchBegin(nullptr, 1);
    expected = headers() + body(length);
    assert(put(body(length)) && httpBatchEnd(1) && wire == expected);
    assert(sends.size() <= 3);
    for (size_t i = 0; i + 1 < sends.size(); ++i) assert(sends[i] % kHttpBatchBytes == 0);
    const bool tail = expected.size() > kHttpBatchBytes && expected.size() % kHttpBatchBytes != 0;
    assert(noDelay == (tail ? 1 : 0));
  }

  // An exactly full buffer leaves once, at the end.
  reset();
  httpBatchBegin(nullptr, 1);
  assert(put(body(kHttpBatchBytes)) && sends.empty());
  assert(httpBatchEnd(1) && sends.size() == 1 && options == 0);

  // Chunked replies: many small pieces, still whole segments.
  reset();
  httpBatchBegin(nullptr, 1);
  expected.clear();
  for (int i = 0; i < 400; ++i) {
    assert(put("5\r\n") && put("hello") && put("\r\n"));
    expected += "5\r\nhello\r\n";
  }
  assert(httpBatchEnd(1) && wire == expected && sends.size() == 3);

  // A short send is continued, not lost.
  reset();
  httpBatchBegin(nullptr, 1);
  results = {100, 40};
  assert(put(body(500)) && httpBatchEnd(1) && wire == body(500));
  assert((sends == std::vector<size_t>{100, 40, 360}));

  // A failed send fails the rest of the response and its end, and is logged.
  reset();
  httpBatchBegin(nullptr, 1);
  results = {-EAGAIN};
  assert(!put(body(3000)) && !put("more") && !httpBatchEnd(1));
  assert(wire.empty() && warnings == 1);
  // A failure of the last piece reaches the end's result, and the next
  // response starts clean.
  reset();
  httpBatchBegin(nullptr, 1);
  results = {-ECONNRESET};
  assert(put("tail") && !httpBatchEnd(1) && warnings == 1);
  httpBatchBegin(nullptr, 1);
  assert(put("ok") && httpBatchEnd(1) && wire == "ok");

  // ota_worker writes to its own socket while httpd batches another one.
  reset();
  httpBatchBegin(nullptr, 1);
  assert(put("batched") && put("worker", 2) && wire == "worker");
  assert(httpBatchEnd(1) && wire == "workerbatched");
  results = {-EAGAIN};
  assert(installed(nullptr, 2, "x", 1, 0) == HTTPD_SOCK_ERR_TIMEOUT);
  assert(installed(nullptr, 2, nullptr, 1, 0) == HTTPD_SOCK_ERR_INVALID);

  // A released request is sent unbatched, with Nagle gathering its pieces,
  // and the handler's end has nothing left to do.
  reset();
  httpBatchBegin(nullptr, 1);
  assert(put("early"));
  httpBatchRelease(1);
  assert(wire == "early" && noDelay == 0 && options == 1);
  assert(put("late") && wire == "earlylate" && httpBatchEnd(1));

  // Without the override nothing is held back.
  reset();
  installResult = 1;
  httpBatchBegin(nullptr, 1);
  assert(httpBatchFd.load() == -1 && httpBatchEnd(1));
  puts("http batch: ok");
}
