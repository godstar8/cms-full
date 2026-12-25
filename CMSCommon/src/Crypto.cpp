#include "cms/Crypto.h"

#include <windows.h>
#include <bcrypt.h>
#include <cstring>

#pragma comment(lib, "bcrypt.lib")

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace cms {

bool RandomBytes(uint8_t* out, size_t len) {
    return NT_SUCCESS(BCryptGenRandom(nullptr, out, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

std::vector<uint8_t> DeriveKey(const std::string& password, const std::vector<uint8_t>& salt) {
    std::vector<uint8_t> key(kAesKeyLen);
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG))) {
        return key;
    }
    NTSTATUS st = BCryptDeriveKeyPBKDF2(
        alg,
        reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())),
        static_cast<ULONG>(password.size()),
        const_cast<PUCHAR>(salt.data()),
        static_cast<ULONG>(salt.size()),
        120000,
        key.data(),
        static_cast<ULONG>(key.size()),
        0);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!NT_SUCCESS(st)) {
        std::fill(key.begin(), key.end(), 0);
    }
    return key;
}

static bool AesGcm(bool encrypt, const uint8_t key[kAesKeyLen], const uint8_t* iv, const uint8_t* input,
                   size_t inputLen, uint8_t* tag, uint8_t* output) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE hkey = nullptr;
    bool ok = false;
    DWORD objLen = 0, cb = 0;
    std::vector<uint8_t> obj;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0))) return false;
    if (!NT_SUCCESS(BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                                      static_cast<ULONG>((wcslen(BCRYPT_CHAIN_MODE_GCM) + 1) * sizeof(wchar_t)), 0))) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    if (!NT_SUCCESS(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0))) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    obj.resize(objLen);
    if (!NT_SUCCESS(BCryptGenerateSymmetricKey(alg, &hkey, obj.data(), objLen, const_cast<PUCHAR>(key), kAesKeyLen, 0))) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = const_cast<PUCHAR>(iv);
    info.cbNonce = kGcmIvLen;
    info.pbTag = tag;
    info.cbTag = kGcmTagLen;

    ULONG outLen = 0;
    NTSTATUS st;
    if (encrypt) {
        st = BCryptEncrypt(hkey, const_cast<PUCHAR>(input), static_cast<ULONG>(inputLen), &info, nullptr, 0,
                           output, static_cast<ULONG>(inputLen), &outLen, 0);
    } else {
        st = BCryptDecrypt(hkey, const_cast<PUCHAR>(input), static_cast<ULONG>(inputLen), &info, nullptr, 0,
                           output, static_cast<ULONG>(inputLen), &outLen, 0);
    }
    ok = NT_SUCCESS(st);
    BCryptDestroyKey(hkey);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool AesGcmEncrypt(const uint8_t key[kAesKeyLen], const uint8_t* plain, size_t plainLen, std::vector<uint8_t>& out) {
    out.resize(kGcmIvLen + kGcmTagLen + plainLen);
    uint8_t* iv = out.data();
    uint8_t* tag = out.data() + kGcmIvLen;
    uint8_t* cipher = out.data() + kGcmIvLen + kGcmTagLen;
    if (!RandomBytes(iv, kGcmIvLen)) return false;
    return AesGcm(true, key, iv, plain, plainLen, tag, cipher);
}

bool AesGcmDecrypt(const uint8_t key[kAesKeyLen], const uint8_t* blob, size_t blobLen, std::vector<uint8_t>& plain) {
    if (blobLen < kGcmIvLen + kGcmTagLen) return false;
    const uint8_t* iv = blob;
    uint8_t tag[kGcmTagLen];
    memcpy(tag, blob + kGcmIvLen, kGcmTagLen);
    const uint8_t* cipher = blob + kGcmIvLen + kGcmTagLen;
    size_t cipherLen = blobLen - kGcmIvLen - kGcmTagLen;
    plain.resize(cipherLen);
    return AesGcm(false, key, iv, cipher, cipherLen, tag, plain.data());
}

}  // namespace cms
