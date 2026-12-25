#pragma once

#include "cms/Types.h"
#include "cms/Net.h"
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace cms {

using MysqlRow = std::map<std::string, std::string>;

class MysqlClient {
public:
    MysqlClient();
    ~MysqlClient();
    MysqlClient(const MysqlClient&) = delete;
    MysqlClient& operator=(const MysqlClient&) = delete;

    bool Connect(const MysqlConfig& cfg, std::string& error);
    void Close();
    bool Connected() const { return connected_; }
    bool Query(const std::string& sql, std::string& error);
    bool QueryRows(const std::string& sql, std::vector<MysqlRow>& rows, std::string& error);
    bool EnsureSchema(std::string& error);
    std::string Escape(const std::string& s) const;

private:
    bool Handshake(const MysqlConfig& cfg, std::string& error);
    bool SendPacket(const std::vector<uint8_t>& payload);
    bool RecvPacket(std::vector<uint8_t>& payload);
    bool NativePassword(const std::string& password, const std::vector<uint8_t>& scramble,
                        std::vector<uint8_t>& out);
    bool CachingSha2(const std::string& password, const std::vector<uint8_t>& scramble,
                     std::vector<uint8_t>& out);
    bool HandleAuthSwitch(const std::vector<uint8_t>& pkt, const std::string& password,
                          const std::vector<uint8_t>& scramble, std::string& error);
    bool ReadResult(std::vector<MysqlRow>* rows, std::string& error);

    SOCKET sock_ = INVALID_SOCKET;
    uint8_t seq_ = 0;
    bool connected_ = false;
    mutable std::mutex mu_;
};

}  // namespace cms
