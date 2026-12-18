#pragma once

// Shared by every fuzz target. FUZZ_CHECK states an invariant of the code
// under test; a violation aborts so libFuzzer keeps the input, and the replay
// driver fails its test.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#define FUZZ_CHECK(condition)                                                  \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "%s:%d: invariant failed: %s\n", __FILE__,          \
                   __LINE__, #condition);                                      \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

// Splits the input into a selector byte and the remaining bytes.
struct FuzzInput {
  uint8_t selector = 0;
  const uint8_t *data = nullptr;
  size_t size = 0;

  FuzzInput(const uint8_t *bytes, size_t length) {
    if (length == 0) return;
    selector = bytes[0];
    data = bytes + 1;
    size = length - 1;
  }
  // The payload as a NUL-terminated string, cut at its first NUL as a C
  // string field would be.
  std::string text() const {
    return std::string(reinterpret_cast<const char *>(data), size).c_str();
  }
};

// True when `text` holds a NUL within its first `capacity` bytes.
inline bool fuzzTerminated(const char *text, size_t capacity) {
  for (size_t index = 0; index < capacity; ++index)
    if (text[index] == '\0') return true;
  return false;
}
