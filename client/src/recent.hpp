// The servers the player has been on, newest first. Without passwords.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace wz {

struct RecentServer {
    std::string name, address;
    int port = 0;
    bool same(const RecentServer& o) const { return address == o.address && port == o.port; } // the name may have changed
    bool operator==(const RecentServer&) const = default;
};
constexpr size_t kRecentServers = 5;

inline void rememberServer(std::vector<RecentServer>& list, const RecentServer& s) {
    if (s.address.empty() || s.port < 1 || s.port > 65535) return;
    std::erase_if(list, [&](const RecentServer& o) { return o.same(s); });
    list.insert(list.begin(), s);
    if (list.size() > kRecentServers) list.resize(kRecentServers);
}

} // namespace wz
