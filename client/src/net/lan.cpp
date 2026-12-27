#include "lan.hpp"
#include <algorithm>
#include <random>
#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif

namespace wz {

std::vector<u32> usefulAddresses(u32 main, std::vector<u32> all) {
    std::vector<u32> v;
    if (main) all.insert(all.begin(), main);
    for (u32 a : all) {
        u8 b[4];
        std::memcpy(b, &a, 4);
        const bool nowhere = a == 0 || b[0] == 127 || (b[0] == 169 && b[1] == 254); // this computer, or a card that found no network
        if (!nowhere && std::find(v.begin(), v.end(), a) == v.end()) v.push_back(a);
    }
    return v;
}

std::vector<u32> ownAddresses() {
    // Choosing a destination tells which card would be used. With UDP nothing is sent for that. The address is one that belongs to nobody
    u32 main = 0;
    if (ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM); s != ENET_SOCKET_NULL) {
        ENetAddress nobody{}, me{};
        enet_address_set_host_ip(&nobody, "192.0.2.1");
        nobody.port = 9;
        if (enet_socket_connect(s, &nobody) == 0 && enet_socket_get_address(s, &me) == 0) main = me.host;
        enet_socket_destroy(s);
    }
    std::vector<u32> all;
#ifdef _WIN32
    char name[256] = {};
    addrinfo want{}, *list = nullptr;
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_DGRAM;
    if (gethostname(name, sizeof(name) - 1) == 0 && getaddrinfo(name, nullptr, &want, &list) == 0) {
        for (addrinfo* i = list; i; i = i->ai_next) all.push_back(u32(reinterpret_cast<sockaddr_in*>(i->ai_addr)->sin_addr.s_addr));
        freeaddrinfo(list);
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (ifaddrs* i = list; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP)) continue;
            const std::string card = i->ifa_name;
            if (card.starts_with("docker") || card.starts_with("br-") || card.starts_with("veth") || card.starts_with("virbr")) continue; // only leads to programs on this computer
            sockaddr_in a;
            std::memcpy(&a, i->ifa_addr, sizeof(a));
            all.push_back(a.sin_addr.s_addr);
        }
        freeifaddrs(list);
    }
#endif
    return usefulAddresses(main, std::move(all));
}

LanSearch::LanSearch(std::vector<ENetAddress> ask) : m_socket(enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM)), m_ask(std::move(ask)), m_nonce(std::random_device{}()) {
    if (m_socket == ENET_SOCKET_NULL) return;
    enet_socket_set_option(m_socket, ENET_SOCKOPT_NONBLOCK, 1);
    enet_socket_set_option(m_socket, ENET_SOCKOPT_BROADCAST, 1);
    if (!m_ask.empty()) return;
    ENetAddress here{};
    enet_address_set_host_ip(&here, "127.0.0.1"); // a server program on this computer
    here.port = kDefaultPort;
    m_ask = {{ENET_HOST_BROADCAST, kDefaultPort}, here};
}
LanSearch::~LanSearch() {
    if (m_socket != ENET_SOCKET_NULL) enet_socket_destroy(m_socket);
}

void LanSearch::update(double now) {
    if (m_socket == ENET_SOCKET_NULL) return;
    if (now - m_askedAt > 1) {
        m_askedAt = now;
        FindMsg q;
        q.nonce = m_nonce;
        std::vector<u8> d = encodeFind(q);
        ENetBuffer b{};
        b.data = d.data();
        b.dataLength = d.size();
        for (const ENetAddress& a : m_ask) enet_socket_send(m_socket, &a, &b, 1); // no network: nobody answers either
    }
    for (int i = 0; i < 64; ++i) {
        u8 d[kFindSize + 1];
        ENetBuffer b{};
        b.data = d;
        b.dataLength = sizeof(d);
        ENetAddress from{};
        const int n = enet_socket_receive(m_socket, &from, &b, 1);
        if (n == 0) break;
        if (n < 0) continue; // "nobody there" from one address says nothing about the others
        const auto m = decodeFound(d, size_t(n));
        if (!m || m->nonce != m_nonce || !inOwnNetwork(from.host)) continue;
        auto it = std::find_if(m_games.begin(), m_games.end(), [&](const Game& g) { return g.host == from.host && g.port == from.port; });
        if (it == m_games.end()) {
            if (m->id && std::any_of(m_games.begin(), m_games.end(), [&](const Game& g) { return g.info.id == m->id; })) continue; // the same one at another address
            if (m_games.size() >= 16) continue;
            it = m_games.insert(m_games.end(), Game{});
        }
        *it = {from.host, from.port, *m, now};
    }
    std::erase_if(m_games, [&](const Game& g) { return now - g.seen > 3.5; });
}

} // namespace wz
