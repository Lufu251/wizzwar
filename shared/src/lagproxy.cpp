#include "lagproxy.hpp"
#include <chrono>
#include <enet/enet.h>
#include <map>
#include <random>
#include <stdexcept>
#include <vector>

namespace wz {
using Clock = std::chrono::steady_clock;

struct LagProxy::Impl {
    ENetSocket inner = ENET_SOCKET_NULL, outer = ENET_SOCKET_NULL;
    ENetAddress server{}, client{};
    bool haveClient = false;
    struct Held { bool toServer; std::vector<u8> data; };
    std::multimap<Clock::time_point, Held> queue;
    std::mt19937 rng{std::random_device{}()};
};

static ENetSocket openSocket(const char* bindHost) {
    ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if (s == ENET_SOCKET_NULL) throw std::runtime_error("lag simulator: cannot create a socket");
    ENetAddress a{};
    a.port = 0;
    if (bindHost) enet_address_set_host_ip(&a, bindHost);
    else a.host = ENET_HOST_ANY;
    enet_socket_set_option(s, ENET_SOCKOPT_NONBLOCK, 1);
    if (enet_socket_bind(s, &a) < 0) throw std::runtime_error("lag simulator: cannot bind a socket");
    return s;
}

LagProxy::LagProxy(const std::string& host, u16 targetPort, std::shared_ptr<LagSettings> settings)
    : m(std::make_unique<Impl>()), m_settings(std::move(settings)) {
    if (enet_address_set_host(&m->server, host.c_str()) < 0) throw std::runtime_error("cannot find host \"" + host + "\"");
    m->server.port = targetPort;
    m->inner = openSocket("127.0.0.1");
    m->outer = openSocket(nullptr);
    ENetAddress a{};
    enet_socket_get_address(m->inner, &a);
    m_port = a.port;
    m_thread = std::thread([this] { run(); });
}

LagProxy::~LagProxy() {
    m_stop = true;
    if (m_thread.joinable()) m_thread.join();
    enet_socket_destroy(m->inner);
    enet_socket_destroy(m->outer);
}

void LagProxy::run() {
    std::uniform_real_distribution<float> u(0, 1);
    std::vector<u8> buf(65536);
    while (!m_stop) {
        for (int dir = 0; dir < 2; ++dir) {
            bool toServer = dir == 0;
            for (int n = 0; n < 200; ++n) {
                ENetBuffer b{};
                b.data = buf.data();
                b.dataLength = buf.size();
                ENetAddress from{};
                int len = enet_socket_receive(toServer ? m->inner : m->outer, &from, &b, 1);
                if (len <= 0) break;
                if (toServer) {
                    m->client = from;
                    m->haveClient = true;
                }
                if (u(m->rng) < m_settings->loss) continue;
                float ms = m_settings->latencyMs * 0.5f + m_settings->jitterMs * u(m->rng);
                m->queue.emplace(Clock::now() + std::chrono::microseconds(int(ms * 1000)), Impl::Held{toServer, {buf.begin(), buf.begin() + len}});
            }
        }
        auto now = Clock::now();
        while (!m->queue.empty() && m->queue.begin()->first <= now) {
            Impl::Held& h = m->queue.begin()->second;
            ENetBuffer b{};
            b.data = h.data.data();
            b.dataLength = h.data.size();
            if (h.toServer) enet_socket_send(m->outer, &m->server, &b, 1);
            else if (m->haveClient) enet_socket_send(m->inner, &m->client, &b, 1);
            m->queue.erase(m->queue.begin());
        }
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
}

} // namespace wz
