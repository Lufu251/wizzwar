// The local network: which addresses this computer has there, and which games are open.
#pragma once
#include "find.hpp"
#include <enet/enet.h>

namespace wz {

// The best one for friends first. main: the one that leads out of here, 0 = none
std::vector<u32> usefulAddresses(u32 main, std::vector<u32> all);
std::vector<u32> ownAddresses(); // useful ones of this computer. Nothing is sent. Empty without a network

class LanSearch {
public:
    struct Game {
        u32 host = 0;
        u16 port = 0;
        FoundMsg info;
        double seen = 0;
        std::string address() const { return addressText(host); }
        bool fits() const { return info.version == kProtocolVersion; }
    };
    explicit LanSearch(std::vector<ENetAddress> ask = {}); // tests ask one address. Otherwise everyone in the network, at the usual port
    ~LanSearch();
    LanSearch(const LanSearch&) = delete;
    void update(double now); // while the list is on the screen: asks every second
    const std::vector<Game>& games() const { return m_games; } // the same order all the time
    bool works() const { return m_socket != ENET_SOCKET_NULL; }

private:
    ENetSocket m_socket;
    std::vector<ENetAddress> m_ask;
    std::vector<Game> m_games;
    u32 m_nonce;
    double m_askedAt = -100;
};

} // namespace wz
