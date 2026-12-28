#include "find.hpp"
#include <format>

namespace wz {

static constexpr char kAsk[] = "WIZZWAR?", kAnswer[] = "WIZZWAR!"; // ENet takes the first two bytes for a peer it does not know and drops them

template <class M> static std::vector<u8> pack(const char* magic, M m) {
    Writer w;
    w.data.assign(magic, magic + 8);
    m.serialize(w);
    return std::move(w.data);
}
std::vector<u8> encodeFind(FindMsg m) {
    std::vector<u8> d = pack(kAsk, m);
    d.resize(kFindSize);
    return d;
}
std::vector<u8> encodeFound(FoundMsg m) { return pack(kAnswer, std::move(m)); }

std::optional<FindMsg> decodeFind(const u8* d, size_t n) {
    if (n != kFindSize || std::memcmp(d, kAsk, 8)) return {};
    FindMsg m;
    Reader r(d + 8, n - 8);
    m.serialize(r);
    return m;
}
std::optional<FoundMsg> decodeFound(const u8* d, size_t n) {
    if (n < 16 || n > kFindSize || std::memcmp(d, kAnswer, 8)) return {};
    FoundMsg m;
    Reader r(d + 8, n - 8);
    m.serialize(r);
    if (m.version != kProtocolVersion) { // the rest may look different there
        Reader head(d + 8, n - 8);
        FoundMsg other;
        head.raw(other.version);
        head.raw(other.nonce);
        return other;
    }
    if (!r.done() || m.places < 1 || m.places > kMaxPlayers || m.people > kMaxPlayers) return {};
    m.name = plainText(m.name, 32);
    m.map = plainText(m.map, 32);
    return m;
}

static std::array<u8, 4> bytes(u32 address) {
    std::array<u8, 4> b{};
    std::memcpy(b.data(), &address, 4);
    return b;
}
bool inOwnNetwork(u32 address) {
    const auto b = bytes(address);
    return b[0] == 127 || b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] < 32) || (b[0] == 192 && b[1] == 168) || (b[0] == 169 && b[1] == 254) || (b[0] == 100 && b[1] >= 64 && b[1] < 128);
}
std::string addressText(u32 address) {
    const auto b = bytes(address);
    return std::format("{}.{}.{}.{}", b[0], b[1], b[2], b[3]);
}
// Bytes of the character that starts here, 0 if it is damaged
static size_t characterAt(const std::string& s, size_t i) {
    auto byte = [&](size_t k) { return i + k < s.size() ? u8(s[i + k]) : u8(0); };
    const u8 a = byte(0), b = byte(1);
    if (a < 0x80) return 1;
    const size_t n = a >= 0xC2 && a <= 0xDF ? 2 : (a >> 4) == 14 ? 3 : a >= 0xF0 && a <= 0xF4 ? 4 : 0;
    for (size_t k = 1; k < n; ++k)
        if ((byte(k) & 0xC0) != 0x80) return 0;
    if ((a == 0xE0 && b < 0xA0) || (a == 0xED && b > 0x9F) || (a == 0xF0 && b < 0x90) || (a == 0xF4 && b > 0x8F)) return 0; // too long, half of a pair, too large
    return n;
}
std::string plainText(const std::string& s, size_t most) {
    std::string t;
    for (size_t i = 0; i < s.size();) {
        const size_t n = characterAt(s, i);
        if (n == 0 || u8(s[i]) < 32 || s[i] == 127) { ++i; continue; }
        if (t.size() + n > most) break;
        t.append(s, i, n);
        i += n;
    }
    return t;
}

} // namespace wz
