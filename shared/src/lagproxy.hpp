// Debug tool: a tiny local UDP relay that adds latency, jitter and packet loss in both directions.
// It sits below ENet, so retransmission and ordering behave exactly as they would on a bad connection.
#pragma once
#include "types.hpp"
#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace wz {

struct LagSettings {
    std::atomic<int> latencyMs{0}; // added to the round trip, half each way
    std::atomic<int> jitterMs{0};  // up to this much extra per packet
    std::atomic<float> loss{0};    // 0..1 per packet and direction
};

class LagProxy {
public:
    // Relays 127.0.0.1:port() <-> host:targetPort. Throws std::runtime_error if the host cannot be resolved.
    LagProxy(const std::string& host, u16 targetPort, std::shared_ptr<LagSettings> settings);
    ~LagProxy();
    LagProxy(const LagProxy&) = delete;
    u16 port() const { return m_port; }

private:
    void run();
    struct Impl;
    std::unique_ptr<Impl> m;
    std::shared_ptr<LagSettings> m_settings;
    std::atomic<bool> m_stop{false};
    u16 m_port = 0;
    std::thread m_thread;
};

} // namespace wz
