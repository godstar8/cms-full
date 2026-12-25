#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cms {

constexpr size_t kAesKeyLen = 32;
constexpr size_t kGcmIvLen = 12;
constexpr size_t kGcmTagLen = 16;

bool RandomBytes(uint8_t* out, size_t len);
std::vector<uint8_t> DeriveKey(const std::string& password, const std::vector<uint8_t>& salt);

// AES-256-GCM. Output layout: iv(12) | tag(16) | ciphertext
bool AesGcmEncrypt(const uint8_t key[kAesKeyLen], const uint8_t* plain, size_t plainLen,
                   std::vector<uint8_t>& out);
bool AesGcmDecrypt(const uint8_t key[kAesKeyLen], const uint8_t* blob, size_t blobLen,
                   std::vector<uint8_t>& plain);

}  // namespace cms
