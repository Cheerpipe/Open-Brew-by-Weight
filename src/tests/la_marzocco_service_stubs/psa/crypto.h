#pragma once
// Signatures are not checked by the simulated cloud: fixed bytes stand in.
#include <cstddef>
#include <cstdint>
#include <cstring>
using mbedtls_svc_key_id_t = uint32_t;
struct psa_key_attributes_t { int unused = 0; };
constexpr int PSA_ECC_FAMILY_SECP_R1 = 1;  // PSA_SUCCESS and PSA_ALG_SHA_256: persistence stubs.
constexpr uint32_t PSA_KEY_USAGE_EXPORT = 1, PSA_KEY_USAGE_SIGN_HASH = 2;
#define PSA_KEY_TYPE_ECC_KEY_PAIR(family) (family)
#define PSA_ALG_ECDSA(hash) (hash)
#define PSA_KEY_ATTRIBUTES_INIT {}
#define MBEDTLS_SVC_KEY_ID_INIT 0
inline int psa_crypto_init() { return PSA_SUCCESS; }
inline void psa_set_key_type(psa_key_attributes_t *, int) {}
inline void psa_set_key_bits(psa_key_attributes_t *, size_t) {}
inline void psa_set_key_usage_flags(psa_key_attributes_t *, uint32_t) {}
inline void psa_set_key_algorithm(psa_key_attributes_t *, uint32_t) {}
inline void psa_reset_key_attributes(psa_key_attributes_t *) {}
inline int psa_fixed(uint8_t *out, size_t length, size_t *written) {
  std::memset(out, 4, length);
  *written = length;
  return PSA_SUCCESS;
}
inline int psa_hash_compute(uint32_t, const uint8_t *, size_t, uint8_t *out, size_t, size_t *written) {
  return psa_fixed(out, 32, written);
}
inline int psa_import_key(const psa_key_attributes_t *, const uint8_t *, size_t, uint32_t *key) { *key = 1; return PSA_SUCCESS; }
inline int psa_generate_key(const psa_key_attributes_t *, uint32_t *key) { *key = 1; return PSA_SUCCESS; }
inline int psa_export_key(uint32_t, uint8_t *out, size_t length, size_t *written) { return psa_fixed(out, length, written); }
inline int psa_export_public_key(uint32_t, uint8_t *out, size_t length, size_t *written) { return psa_fixed(out, length, written); }
inline int psa_sign_hash(uint32_t, uint32_t, const uint8_t *, size_t, uint8_t *out, size_t length, size_t *written) { return psa_fixed(out, length, written); }
inline int psa_destroy_key(uint32_t) { return PSA_SUCCESS; }
