#pragma once
#include <cstddef>
#include <cstring>
inline int mbedtls_base64_encode(unsigned char *out, size_t capacity, size_t *written,
                                 const unsigned char *, size_t length) {
  *written = (length + 2) / 3 * 4;
  if (*written >= capacity) return -1;
  std::memset(out, 'A', *written);
  return 0;
}
