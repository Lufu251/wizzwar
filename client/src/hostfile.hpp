// The last game for friends in settings.json. Its password is never stored.
#pragma once
#include "find.hpp"
#include "json_util.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <optional>

namespace wz {

// Nothing if there is none or if it makes no sense. What is missing, as in files of older versions, stays as it is by default
inline std::optional<HostSetup> readHost(const json& settings) {
    const json p = settings.is_object() ? settings.value("host", json()) : json();
    if (!p.is_object()) return {};
    try {
        HostSetup s;
        auto number = [&]<class V>(const char* key, V& v, int least, int most) { if (p.contains(key)) v = V(std::clamp(wholeNumber(p.at(key)), least, most)); };
        auto flag = [&](const char* key, bool& v) { v = p.value(key, v); };
        s.name = plainText(p.value("name", ""), kMaxServerName);
        number("port", s.port, 1, 65535);
        number("places", s.places, 2, kMaxPlayers);
        number("watchers", s.watchers, 0, kMaxWatchers);
        number("bots", s.botPlaces, 0, kMaxPlayers);
        number("strength", s.bots, int(BotLevel::Easy), int(BotLevel::Hard));
        flag("teamBots", s.teamBots);
        number("blueBots", s.sides[0].bots, 0, kMaxPlayers - 1), number("redBots", s.sides[1].bots, 0, kMaxPlayers - 1);
        number("blueStrength", s.sides[0].level, int(BotLevel::Easy), int(BotLevel::Hard)), number("redStrength", s.sides[1].level, int(BotLevel::Easy), int(BotLevel::Hard));
        int mode = 0; // by vote
        number("mode", mode, 0, kModeCount - 1);
        s.mode = mode ? u8(mode) : kNoVote;
        if (const json maps = p.value("maps", json()); maps.is_array())
            for (const json& id : maps)
                if (id.is_string() && s.maps.size() < 64) s.maps.push_back(plainText(id.get<std::string>(), 64));
        if (const std::string map = plainText(p.value("map", ""), 64); !map.empty() && s.maps.empty()) s.maps = {map}; // up to 2.12.0 it was all or one
        flag("voting", s.voting), flag("voteBots", s.voteBots), flag("fitMaps", s.fitMaps), flag("records", s.nights), flag("statistics", s.matchLog);
        number("kills", s.kills, 0, HostSetup::kMostKills);
        number("score", s.score, 0, HostSetup::kMostScore);
        number("rounds", s.rounds, 0, HostSetup::kMostRounds);
        number("seconds", s.seconds, 0, HostSetup::kMostSeconds);
        number("countdown", s.countdown, 0, HostSetup::kMostCountdown);
        number("reconnect", s.reconnect, 0, kMaxReconnectSeconds);
        return s;
    } catch (const std::exception&) {
        return {};
    }
}
inline json writeHost(const HostSetup& s) {
    return {{"name", s.name}, {"port", s.port}, {"places", s.places}, {"watchers", s.watchers}, {"bots", s.botPlaces}, {"strength", int(s.bots)}, {"teamBots", s.teamBots},
            {"blueBots", s.sides[0].bots}, {"blueStrength", int(s.sides[0].level)}, {"redBots", s.sides[1].bots}, {"redStrength", int(s.sides[1].level)}, {"mode", s.mode == kNoVote ? 0 : int(s.mode)}, {"maps", s.maps},
            {"voting", s.voting}, {"voteBots", s.voteBots}, {"fitMaps", s.fitMaps}, {"records", s.nights}, {"statistics", s.matchLog},
            {"kills", s.kills}, {"score", s.score}, {"rounds", s.rounds}, {"seconds", s.seconds}, {"countdown", s.countdown}, {"reconnect", s.reconnect}};
}

} // namespace wz
