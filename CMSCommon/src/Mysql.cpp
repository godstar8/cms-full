#include "cms/Mysql.h"
#include "cms/Log.h"

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <cstring>
#include <sstream>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace cms {
namespace {

constexpr uint32_t CLIENT_LONG_PASSWORD = 0x00000001;
constexpr uint32_t CLIENT_LONG_FLAG = 0x00000004;
constexpr uint32_t CLIENT_CONNECT_WITH_DB = 0x00000008;
constexpr uint32_t CLIENT_PROTOCOL_41 = 0x00000200;
constexpr uint32_t CLIENT_TRANSACTIONS = 0x00002000;
constexpr uint32_t CLIENT_SECURE_CONNECTION = 0x00008000;
constexpr uint32_t CLIENT_MULTI_RESULTS = 0x00020000;
constexpr uint32_t CLIENT_PLUGIN_AUTH = 0x00080000;
constexpr uint32_t CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA = 0x00200000;

bool Sha1(const uint8_t* data, size_t len, uint8_t out[20]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD objLen = 0, cb = 0;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, 0))) return false;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
    std::vector<uint8_t> obj(objLen);
    bool ok = NT_SUCCESS(BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0)) &&
              NT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0)) &&
              NT_SUCCESS(BCryptFinishHash(hash, out, 20, 0));
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool Sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD objLen = 0, cb = 0;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) return false;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
    std::vector<uint8_t> obj(objLen);
    bool ok = NT_SUCCESS(BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0)) &&
              NT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0)) &&
              NT_SUCCESS(BCryptFinishHash(hash, out, 32, 0));
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

void XorBuf(uint8_t* a, const uint8_t* b, size_t n) {
    for (size_t i = 0; i < n; ++i) a[i] ^= b[i];
}

uint64_t ReadLenEnc(const uint8_t*& p, const uint8_t* end) {
    if (p >= end) return 0;
    uint8_t b = *p++;
    if (b < 0xFB) return b;
    if (b == 0xFC && p + 2 <= end) {
        uint64_t v = p[0] | (uint64_t(p[1]) << 8);
        p += 2;
        return v;
    }
    if (b == 0xFD && p + 3 <= end) {
        uint64_t v = p[0] | (uint64_t(p[1]) << 8) | (uint64_t(p[2]) << 16);
        p += 3;
        return v;
    }
    if (b == 0xFE && p + 8 <= end) {
        uint64_t v = 0;
        memcpy(&v, p, 8);
        p += 8;
        return v;
    }
    return 0;
}

std::string ReadLenEncStr(const uint8_t*& p, const uint8_t* end) {
    if (p >= end) return {};
    if (*p == 0xFB) {
        ++p;
        return {};
    }
    uint64_t n = ReadLenEnc(p, end);
    if (p + n > end) n = end - p;
    std::string s(reinterpret_cast<const char*>(p), static_cast<size_t>(n));
    p += n;
    return s;
}

bool RsaOaepEncrypt(const std::string& pem, const uint8_t* msg, size_t msgLen, std::vector<uint8_t>& out) {
    DWORD derLen = 0;
    if (!CryptStringToBinaryA(pem.c_str(), 0, CRYPT_STRING_BASE64HEADER, nullptr, &derLen, nullptr, nullptr)) {
        return false;
    }
    std::vector<uint8_t> der(derLen);
    if (!CryptStringToBinaryA(pem.c_str(), 0, CRYPT_STRING_BASE64HEADER, der.data(), &derLen, nullptr, nullptr)) {
        return false;
    }
    CERT_PUBLIC_KEY_INFO* info = nullptr;
    DWORD infoLen = 0;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, der.data(), derLen,
                             CRYPT_DECODE_ALLOC_FLAG, nullptr, &info, &infoLen)) {
        // Try PKCS#1 public key
        return false;
    }
    BCRYPT_KEY_HANDLE key = nullptr;
    BOOL imported = CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, info, 0, nullptr, &key);
    LocalFree(info);
    if (!imported) return false;

    BCRYPT_OAEP_PADDING_INFO pad{};
    pad.pszAlgId = BCRYPT_SHA1_ALGORITHM;
    ULONG outLen = 0;
    NTSTATUS st = BCryptEncrypt(key, const_cast<PUCHAR>(msg), static_cast<ULONG>(msgLen), &pad, nullptr, 0,
                                nullptr, 0, &outLen, BCRYPT_PAD_OAEP);
    if (!NT_SUCCESS(st)) {
        BCryptDestroyKey(key);
        return false;
    }
    out.resize(outLen);
    st = BCryptEncrypt(key, const_cast<PUCHAR>(msg), static_cast<ULONG>(msgLen), &pad, nullptr, 0, out.data(),
                       outLen, &outLen, BCRYPT_PAD_OAEP);
    BCryptDestroyKey(key);
    return NT_SUCCESS(st);
}

}  // namespace

MysqlClient::MysqlClient() = default;
MysqlClient::~MysqlClient() { Close(); }

void MysqlClient::Close() {
    std::lock_guard<std::mutex> lock(mu_);
    if (sock_ != INVALID_SOCKET) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
    connected_ = false;
}

bool MysqlClient::SendPacket(const std::vector<uint8_t>& payload) {
    uint8_t hdr[4];
    uint32_t len = static_cast<uint32_t>(payload.size());
    hdr[0] = static_cast<uint8_t>(len & 0xFF);
    hdr[1] = static_cast<uint8_t>((len >> 8) & 0xFF);
    hdr[2] = static_cast<uint8_t>((len >> 16) & 0xFF);
    hdr[3] = seq_++;
    int sent = 0;
    const char* p = reinterpret_cast<char*>(hdr);
    while (sent < 4) {
        int n = send(sock_, p + sent, 4 - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    sent = 0;
    p = reinterpret_cast<const char*>(payload.data());
    int total = static_cast<int>(payload.size());
    while (sent < total) {
        int n = send(sock_, p + sent, total - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    return true;
}

bool MysqlClient::RecvPacket(std::vector<uint8_t>& payload) {
    uint8_t hdr[4];
    int got = 0;
    while (got < 4) {
        int n = recv(sock_, reinterpret_cast<char*>(hdr) + got, 4 - got, 0);
        if (n <= 0) return false;
        got += n;
    }
    uint32_t len = hdr[0] | (hdr[1] << 8) | (hdr[2] << 16);
    seq_ = static_cast<uint8_t>(hdr[3] + 1);
    payload.resize(len);
    got = 0;
    while (got < static_cast<int>(len)) {
        int n = recv(sock_, reinterpret_cast<char*>(payload.data()) + got, static_cast<int>(len) - got, 0);
        if (n <= 0) return false;
        got += n;
    }
    return true;
}

bool MysqlClient::NativePassword(const std::string& password, const std::vector<uint8_t>& scramble,
                                 std::vector<uint8_t>& out) {
    if (password.empty()) {
        out.clear();
        return true;
    }
    uint8_t stage1[20], stage2[20], stage3[20];
    Sha1(reinterpret_cast<const uint8_t*>(password.data()), password.size(), stage1);
    Sha1(stage1, 20, stage2);
    std::vector<uint8_t> buf(scramble.size() + 20);
    memcpy(buf.data(), scramble.data(), scramble.size());
    memcpy(buf.data() + scramble.size(), stage2, 20);
    Sha1(buf.data(), buf.size(), stage3);
    out.assign(stage1, stage1 + 20);
    XorBuf(out.data(), stage3, 20);
    return true;
}

bool MysqlClient::CachingSha2(const std::string& password, const std::vector<uint8_t>& scramble,
                              std::vector<uint8_t>& out) {
    if (password.empty()) {
        out.clear();
        return true;
    }
    uint8_t p1[32], p2[32], p3[32];
    Sha256(reinterpret_cast<const uint8_t*>(password.data()), password.size(), p1);
    Sha256(p1, 32, p2);
    std::vector<uint8_t> buf(32 + scramble.size());
    memcpy(buf.data(), p2, 32);
    memcpy(buf.data() + 32, scramble.data(), scramble.size());
    Sha256(buf.data(), buf.size(), p3);
    out.assign(p1, p1 + 32);
    XorBuf(out.data(), p3, 32);
    return true;
}

bool MysqlClient::HandleAuthSwitch(const std::vector<uint8_t>& pkt, const std::string& password,
                                   const std::vector<uint8_t>& scramble, std::string& error) {
    if (pkt.empty()) return false;
    if (pkt[0] == 0x00) return true;
    if (pkt[0] == 0xFF) {
        error = pkt.size() > 3 ? std::string(reinterpret_cast<const char*>(pkt.data() + 3), pkt.size() - 3) : "auth error";
        return false;
    }
    if (pkt[0] == 0xFE) {
        std::string plugin(reinterpret_cast<const char*>(pkt.data() + 1));
        std::vector<uint8_t> newScramble;
        size_t z = 1 + plugin.size() + 1;
        if (pkt.size() > z) newScramble.assign(pkt.begin() + z, pkt.end());
        if (!newScramble.empty() && newScramble.back() == 0) newScramble.pop_back();
        const auto& scr = newScramble.empty() ? scramble : newScramble;
        std::vector<uint8_t> resp;
        if (plugin.find("caching_sha2") != std::string::npos) CachingSha2(password, scr, resp);
        else NativePassword(password, scr, resp);
        if (!SendPacket(resp)) {
            error = "auth switch send failed";
            return false;
        }
        std::vector<uint8_t> next;
        if (!RecvPacket(next)) {
            error = "auth switch recv failed";
            return false;
        }
        return HandleAuthSwitch(next, password, scr, error);
    }
    if (pkt[0] == 0x01 && pkt.size() >= 2) {
        if (pkt[1] == 0x03) {
            std::vector<uint8_t> ok;
            if (!RecvPacket(ok) || ok.empty() || ok[0] != 0x00) {
                error = "caching_sha2 fast auth failed";
                return false;
            }
            return true;
        }
        if (pkt[1] == 0x04) {
            std::vector<uint8_t> req{0x02};
            if (!SendPacket(req)) {
                error = "public key request failed";
                return false;
            }
            std::vector<uint8_t> pemPkt;
            if (!RecvPacket(pemPkt) || pemPkt.size() < 2) {
                error = "public key recv failed";
                return false;
            }
            std::string pem(reinterpret_cast<char*>(pemPkt.data() + 1), pemPkt.size() - 1);
            std::vector<uint8_t> plain(password.size() + 1 + scramble.size());
            memcpy(plain.data(), password.data(), password.size());
            plain[password.size()] = 0;
            for (size_t i = 0; i < scramble.size(); ++i) plain[password.size() + 1 + i] = scramble[i] ^ 0; 
            // XOR password+NUL with scramble repeating
            std::vector<uint8_t> xorred(password.size() + 1);
            memcpy(xorred.data(), password.data(), password.size());
            xorred[password.size()] = 0;
            for (size_t i = 0; i < xorred.size(); ++i) xorred[i] ^= scramble[i % scramble.size()];
            std::vector<uint8_t> enc;
            if (!RsaOaepEncrypt(pem, xorred.data(), xorred.size(), enc)) {
                error = "RSA encrypt for caching_sha2 failed";
                return false;
            }
            if (!SendPacket(enc)) {
                error = "RSA auth send failed";
                return false;
            }
            std::vector<uint8_t> ok;
            if (!RecvPacket(ok) || ok.empty() || ok[0] != 0x00) {
                error = "caching_sha2 full auth failed";
                return false;
            }
            return true;
        }
    }
    error = "unexpected auth packet";
    return false;
}

bool MysqlClient::Handshake(const MysqlConfig& cfg, std::string& error) {
    std::vector<uint8_t> greet;
    seq_ = 0;
    if (!RecvPacket(greet) || greet.size() < 20) {
        error = "MySQL greeting failed";
        return false;
    }
    if (greet[0] == 0xFF) {
        error = "MySQL refused connection";
        return false;
    }
    size_t i = 1;
    while (i < greet.size() && greet[i] != 0) ++i;
    ++i;
    i += 4;  // thread id
    std::vector<uint8_t> scramble;
    if (i + 8 > greet.size()) {
        error = "bad greeting";
        return false;
    }
    scramble.insert(scramble.end(), greet.begin() + i, greet.begin() + i + 8);
    i += 8;
    ++i;  // filler
    uint16_t capLow = 0;
    if (i + 2 <= greet.size()) {
        capLow = greet[i] | (greet[i + 1] << 8);
        i += 2;
    }
    i += 1 + 2 + 2;  // charset, status, cap high
    uint8_t authLen = 0;
    if (i < greet.size()) authLen = greet[i++];
    i += 10;
    if (i < greet.size()) {
        size_t part2 = (authLen > 8) ? (authLen - 8) : 12;
        if (i + part2 > greet.size()) part2 = greet.size() - i;
        if (part2 > 0) {
            size_t take = part2;
            if (greet[i + take - 1] == 0 && take > 0) --take;
            scramble.insert(scramble.end(), greet.begin() + i, greet.begin() + i + take);
            i += part2;
        }
    }
    std::string plugin = "mysql_native_password";
    if (i < greet.size()) plugin.assign(reinterpret_cast<char*>(greet.data() + i), greet.size() - i);
    if (!plugin.empty() && plugin.back() == 0) plugin.pop_back();

    uint32_t caps = CLIENT_LONG_PASSWORD | CLIENT_LONG_FLAG | CLIENT_PROTOCOL_41 | CLIENT_TRANSACTIONS |
                    CLIENT_SECURE_CONNECTION | CLIENT_MULTI_RESULTS | CLIENT_PLUGIN_AUTH |
                    CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA;
    if (!cfg.database.empty()) caps |= CLIENT_CONNECT_WITH_DB;

    std::vector<uint8_t> auth;
    if (plugin.find("caching_sha2") != std::string::npos) CachingSha2(cfg.password, scramble, auth);
    else NativePassword(cfg.password, scramble, auth);

    std::vector<uint8_t> resp;
    auto put32 = [&](uint32_t v) {
        resp.push_back(static_cast<uint8_t>(v));
        resp.push_back(static_cast<uint8_t>(v >> 8));
        resp.push_back(static_cast<uint8_t>(v >> 16));
        resp.push_back(static_cast<uint8_t>(v >> 24));
    };
    put32(caps);
    put32(16 * 1024 * 1024);
    resp.push_back(45);  // utf8mb4
    resp.insert(resp.end(), 23, 0);
    resp.insert(resp.end(), cfg.user.begin(), cfg.user.end());
    resp.push_back(0);
    resp.push_back(static_cast<uint8_t>(auth.size()));
    resp.insert(resp.end(), auth.begin(), auth.end());
    if (!cfg.database.empty()) {
        resp.insert(resp.end(), cfg.database.begin(), cfg.database.end());
        resp.push_back(0);
    }
    resp.insert(resp.end(), plugin.begin(), plugin.end());
    resp.push_back(0);

    seq_ = 1;
    if (!SendPacket(resp)) {
        error = "handshake response send failed";
        return false;
    }
    std::vector<uint8_t> reply;
    if (!RecvPacket(reply)) {
        error = "handshake reply failed";
        return false;
    }
    return HandleAuthSwitch(reply, cfg.password, scramble, error);
}

bool MysqlClient::Connect(const MysqlConfig& cfg, std::string& error) {
    Close();
    NetInit();
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    char portStr[16];
    sprintf_s(portStr, "%u", cfg.port);
    if (getaddrinfo(cfg.host.c_str(), portStr, &hints, &res) != 0 || !res) {
        error = "Cannot resolve MySQL host";
        return false;
    }
    sock_ = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock_ == INVALID_SOCKET) {
        freeaddrinfo(res);
        error = "socket failed";
        return false;
    }
    DWORD timeout = 5000;
    setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    setsockopt(sock_, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    if (connect(sock_, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0) {
        freeaddrinfo(res);
        Close();
        error = "Cannot connect to MySQL";
        return false;
    }
    freeaddrinfo(res);
    if (!Handshake(cfg, error)) {
        Close();
        return false;
    }
    connected_ = true;
    timeout = 0;
    setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    return true;
}

bool MysqlClient::ReadResult(std::vector<MysqlRow>* rows, std::string& error) {
    std::vector<uint8_t> pkt;
    if (!RecvPacket(pkt) || pkt.empty()) {
        error = "query response failed";
        connected_ = false;
        return false;
    }
    if (pkt[0] == 0xFF) {
        error = pkt.size() > 3 ? std::string(reinterpret_cast<const char*>(pkt.data() + 3), pkt.size() - 3) : "SQL error";
        return false;
    }
    if (pkt[0] == 0x00 || pkt[0] == 0xFE) {
        return true;  // OK
    }
    const uint8_t* p = pkt.data();
    const uint8_t* end = pkt.data() + pkt.size();
    uint64_t colCount = ReadLenEnc(p, end);
    std::vector<std::string> cols;
    for (uint64_t c = 0; c < colCount; ++c) {
        if (!RecvPacket(pkt)) {
            error = "column read failed";
            return false;
        }
        p = pkt.data();
        end = pkt.data() + pkt.size();
        ReadLenEncStr(p, end);  // catalog
        ReadLenEncStr(p, end);  // schema
        ReadLenEncStr(p, end);  // table
        ReadLenEncStr(p, end);  // org table
        cols.push_back(ReadLenEncStr(p, end));
    }
    if (!RecvPacket(pkt)) return false;  // EOF
    while (true) {
        if (!RecvPacket(pkt) || pkt.empty()) {
            error = "row read failed";
            return false;
        }
        if (pkt[0] == 0xFE && pkt.size() < 9) break;
        if (pkt[0] == 0xFF) {
            error = "row error";
            return false;
        }
        p = pkt.data();
        end = pkt.data() + pkt.size();
        MysqlRow row;
        for (uint64_t c = 0; c < colCount; ++c) {
            std::string name = c < cols.size() ? cols[static_cast<size_t>(c)] : std::to_string(c);
            row[name] = ReadLenEncStr(p, end);
        }
        if (rows) rows->push_back(std::move(row));
    }
    return true;
}

bool MysqlClient::Query(const std::string& sql, std::string& error) {
    std::vector<MysqlRow> dummy;
    return QueryRows(sql, dummy, error);
}

bool MysqlClient::QueryRows(const std::string& sql, std::vector<MysqlRow>& rows, std::string& error) {
    std::lock_guard<std::mutex> lock(mu_);
    rows.clear();
    if (!connected_) {
        error = "MySQL not connected";
        return false;
    }
    seq_ = 0;
    std::vector<uint8_t> payload;
    payload.push_back(0x03);
    payload.insert(payload.end(), sql.begin(), sql.end());
    if (!SendPacket(payload)) {
        error = "SQL send failed";
        connected_ = false;
        return false;
    }
    return ReadResult(&rows, error);
}

std::string MysqlClient::Escape(const std::string& s) const {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        if (c == '\'' || c == '\\') o.push_back('\\');
        o.push_back(c);
    }
    return o;
}

bool MysqlClient::EnsureSchema(std::string& error) {
    const char* stmts[] = {
        "CREATE DATABASE IF NOT EXISTS cms CHARACTER SET utf8mb4",
        "USE cms",
        "CREATE TABLE IF NOT EXISTS cameras ("
        "id INT PRIMARY KEY AUTO_INCREMENT,"
        "name VARCHAR(128) NOT NULL,"
        "host VARCHAR(128) NOT NULL,"
        "port INT NOT NULL DEFAULT 554,"
        "transport VARCHAR(16) NOT NULL DEFAULT 'rtsp_tcp',"
        "main_path VARCHAR(256) NOT NULL DEFAULT '/Streaming/Channels/101',"
        "sub_path VARCHAR(256) NOT NULL DEFAULT '/Streaming/Channels/102',"
        "username VARCHAR(64) DEFAULT '',"
        "password VARCHAR(64) DEFAULT '',"
        "enabled TINYINT NOT NULL DEFAULT 1)",
        "CREATE TABLE IF NOT EXISTS recordings ("
        "id BIGINT PRIMARY KEY AUTO_INCREMENT,"
        "camera_id INT NOT NULL,"
        "path VARCHAR(512) NOT NULL,"
        "start_ms BIGINT NOT NULL,"
        "end_ms BIGINT NOT NULL,"
        "bytes BIGINT NOT NULL,"
        "gop_count INT NOT NULL,"
        "encrypted TINYINT NOT NULL DEFAULT 1,"
        "analyzed TINYINT NOT NULL DEFAULT 0)",
        "CREATE TABLE IF NOT EXISTS detections ("
        "id BIGINT PRIMARY KEY AUTO_INCREMENT,"
        "recording_id BIGINT NOT NULL,"
        "camera_id INT NOT NULL,"
        "track_id INT NOT NULL,"
        "class_id INT NOT NULL,"
        "class_name VARCHAR(64) NOT NULL,"
        "pts_ms BIGINT NOT NULL,"
        "x1 FLOAT NOT NULL, y1 FLOAT NOT NULL, x2 FLOAT NOT NULL, y2 FLOAT NOT NULL,"
        "score FLOAT NOT NULL,"
        "person_id INT DEFAULT NULL)",
        "CREATE TABLE IF NOT EXISTS tubes ("
        "id BIGINT PRIMARY KEY AUTO_INCREMENT,"
        "recording_id BIGINT NOT NULL,"
        "camera_id INT NOT NULL,"
        "track_id INT NOT NULL,"
        "class_id INT NOT NULL,"
        "class_name VARCHAR(64) NOT NULL,"
        "start_ms BIGINT NOT NULL,"
        "end_ms BIGINT NOT NULL,"
        "person_id INT DEFAULT NULL,"
        "embedding MEDIUMBLOB NULL)",
        "CREATE TABLE IF NOT EXISTS persons ("
        "id INT PRIMARY KEY AUTO_INCREMENT,"
        "label VARCHAR(128) DEFAULT '',"
        "embedding MEDIUMBLOB NOT NULL,"
        "updated_ms BIGINT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS users ("
        "id INT PRIMARY KEY AUTO_INCREMENT,"
        "username VARCHAR(64) NOT NULL UNIQUE,"
        "password VARCHAR(128) NOT NULL,"
        "role VARCHAR(32) NOT NULL DEFAULT 'operator')"
    };
    for (auto* sql : stmts) {
        if (!Query(sql, error)) return false;
    }
    return true;
}

}  // namespace cms
