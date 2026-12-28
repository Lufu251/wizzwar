// Finding games in the same network. The question goes to everyone there, on the port of the game itself, so no other port has to be open.
// These packets are not part of the connection: they look different from everything ENet sends, and servers answer only their own network.
#pragma once
#include "protocol.hpp"

namespace wz {

constexpr size_t kFindSize = 256; // of a question. An answer is never longer, so nobody can use a server to flood others

struct FindMsg {
    u32 version = kProtocolVersion;
    u32 nonce = 0; // comes back in the answer
    template <class A> void serialize(A& a) { a.raw(version); a.raw(nonce); }
};
struct FoundMsg { // everything a server tells about itself to somebody who has not joined
    u32 version = kProtocolVersion;
    u32 nonce = 0;
    std::string name, map;
    u8 people = 0, places = 8;
    Mode mode = Mode::TeamDeathmatch;
    u8 inMatch = 0, password = 0; // only whether there is one
    u32 id = 0; // by chance: the same server can be reached at several addresses
    template <class A> void serialize(A& a) {
        a.raw(version);
        a.raw(nonce);
        a.str(name, 64);
        a.str(map, 64);
        a.raw(people);
        a.raw(places);
        a.en(mode, kModeCount);
        a.en(inMatch, 2);
        a.en(password, 2);
        a.raw(id);
    }
};
std::vector<u8> encodeFind(FindMsg m);
std::vector<u8> encodeFound(FoundMsg m);
std::optional<FindMsg> decodeFind(const u8* d, size_t n); // of any version: the answer tells which one the server has
std::optional<FoundMsg> decodeFound(const u8* d, size_t n);

// Addresses are in network order, like in ENetAddress
bool inOwnNetwork(u32 address); // private, link-local or this computer
std::string addressText(u32 address);
std::string plainText(const std::string& s, size_t most); // from strangers: without control characters and damaged or half letters

} // namespace wz
