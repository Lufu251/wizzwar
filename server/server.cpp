#include "server.hpp"
#include "json_util.hpp"
#include "log.hpp"
#include <random>
#include <thread>

namespace wz {

ServerConfig loadServerConfig(const std::filesystem::path& file) {
    ServerConfig c;
    json j = parseJson(readTextFile(file), file.string());
    try {
        c.name = j.value("name", c.name);
        c.port = u16(num(j, "port", 0, 65535));
        c.password = j.value("password", "");
        if (c.password.size() > kMaxPassword) throw std::runtime_error("\"password\" is longer than 64 characters");
        c.maxPlayers = int(num(j, "maxPlayers", 1, kMaxPlayers));
        c.mode = j.value("mode", "map");
        if (c.mode != "map" && c.mode != "tdm" && c.mode != "lws" && c.mode != "capture") throw std::runtime_error("\"mode\" must be \"map\", \"tdm\", \"lws\" or \"capture\"");
        c.voting = j.value("voting", true);
        for (const json& m : child(j, "mapRotation")) c.rotation.push_back(m.get<std::string>());
        if (c.rotation.empty()) throw std::runtime_error("\"mapRotation\" is empty");
        c.fitPlayers = j.value("fitMapsToPlayers", true);
        if (j.contains("reconnectSeconds")) c.reconnectSeconds = num(j, "reconnectSeconds", 0, kMaxReconnectSeconds);
        if (j.contains("lobbyCountdownSeconds")) c.lobbyCountdown = num(j, "lobbyCountdownSeconds", 0, 60);
        const std::string folder = j.value("matchLog", "matches");
        c.matchLog = std::u8string(folder.begin(), folder.end()); // any language, on Windows too
        if (j.contains("killsToWin")) c.limits.killsToWin = int(num(j, "killsToWin", 0, 1000));
        if (j.contains("timeLimitSeconds")) c.limits.timeLimit = num(j, "timeLimitSeconds", 0, 36000);
        if (j.contains("scoreToWin")) c.limits.scoreToWin = int(num(j, "scoreToWin", 0, 10000));
        if (j.contains("roundsToWin")) c.limits.roundsToWin = int(num(j, "roundsToWin", 0, 100));
    } catch (const std::exception& e) {
        throw std::runtime_error(file.string() + ": " + e.what());
    }
    return c;
}

Server::Server(ServerConfig cfg, std::filesystem::path dataDir) : m_cfg(std::move(cfg)), m_dataDir(std::move(dataDir)), m_seed(std::random_device{}()) {
    loadData();
    if (!m_cfg.matchLog.empty()) m_log = std::make_unique<MatchLog>((m_dataDir / ".." / m_cfg.matchLog).lexically_normal()); // next to the data, unless it is a full path
    ENetAddress addr{};
    addr.host = ENET_HOST_ANY;
    if (m_cfg.localOnly) enet_address_set_host_ip(&addr, "127.0.0.1");
    addr.port = m_cfg.port;
    // A few spare connections so that a full server can still say that it is full.
    m_host = enet_host_create(&addr, size_t(m_cfg.maxPlayers) + 4, kChannels, 0, 0);
    if (!m_host) throw std::runtime_error("cannot open UDP port " + std::to_string(m_cfg.port) + " (is another server running?)");
    m_host->maximumPacketSize = kMaxClientPacket;
    m_host->maximumWaitingData = 64 * 1024;
    enet_socket_get_address(m_host->socket, &m_host->address);
    m_clients.resize(m_host->peerCount);
}

Server::~Server() {
    recordMatch(true);
    if (m_host) enet_host_destroy(m_host);
}

void Server::loadData() {
    std::string balance = loadBalanceText(m_dataDir / "balance");
    GameData gd = parseGameData(balance);
    std::vector<Map> maps;
    for (const std::string& id : m_cfg.rotation) {
        if (id.find_first_of("/\\.") != std::string::npos) throw std::runtime_error("bad map name \"" + id + "\" in mapRotation");
        std::string text = readTextFile(m_dataDir / "maps" / (id + ".json"));
        maps.push_back({text, parseArena(id, text), mapChecksum(text)});
    }
    m_balance = std::move(balance);
    m_gd = gd;
    m_maps = std::move(maps);
}

int Server::playerCount() const {
    return int(std::count_if(m_clients.begin(), m_clients.end(), [](const Client& c) { return c.slot >= 0; }));
}
Server::Client* Server::bySlot(int slot) {
    for (Client& c : m_clients)
        if (c.slot == slot) return &c;
    return nullptr;
}
u8 Server::smallerTeam() const {
    int n[2] = {0, 0};
    for (const Seat& s : m_seats)
        if (s.used) ++n[s.team];
    return n[1] < n[0] ? 1 : 0;
}

template <class M> void Server::send(Client& c, const M& m, u8 channel, bool reliable) {
    std::vector<u8> d = encode(m);
    ENetPacket* p = enet_packet_create(d.data(), d.size(), reliable ? ENET_PACKET_FLAG_RELIABLE : ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT);
    // ENet has one size limit for both directions. Keep it tight for what clients send, and lift it only for our own packets.
    m_host->maximumPacketSize = 1024 * 1024;
    if (enet_peer_send(c.peer, channel, p) < 0) {
        enet_packet_destroy(p);
        logInfo("could not send a {} byte packet", d.size());
    }
    m_host->maximumPacketSize = kMaxClientPacket;
}
template <class M> void Server::broadcast(const M& m) {
    for (Client& c : m_clients)
        if (c.slot >= 0) send(c, m, kChControl, true);
}

// ---------------------------------------------------------------- network

void Server::pump(int waitMs) {
    ENetEvent ev;
    int r = enet_host_service(m_host, &ev, u32(std::max(0, waitMs)));
    m_now = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count();
    for (; r > 0; r = enet_host_check_events(m_host, &ev)) {
        Client& c = m_clients[size_t(ev.peer - m_host->peers)];
        switch (ev.type) {
        case ENET_EVENT_TYPE_CONNECT:
            c = {};
            c.peer = ev.peer;
            c.connectedAt = c.heardAt = m_now;
            c.control.last = c.state.last = c.signals.last = m_now;
            if (m_cfg.localOnly) enet_peer_timeout(ev.peer, 0, kLocalTimeout, kLocalTimeout);
            else enet_peer_timeout(ev.peer, 32, 3000, 8000);
            enet_peer_throttle_configure(ev.peer, 5000, 32, 0); // never drop snapshots on purpose
            break;
        case ENET_EVENT_TYPE_RECEIVE:
            if (c.peer) onPacket(c, ev.packet->data, ev.packet->dataLength);
            enet_packet_destroy(ev.packet);
            break;
        case ENET_EVENT_TYPE_DISCONNECT:
            onDisconnect(c, ev.data == kGoodbye);
            break;
        default: break;
        }
    }
}

void Server::reject(Client& c, const std::string& reason) {
    RejectMsg m;
    m.reason = reason;
    send(c, m, kChControl, true);
    enet_peer_disconnect_later(c.peer, 0);
}

void Server::strike(Client& c, int amount, const char* why) {
    c.strikes += amount;
    if (c.strikes < 100) return;
    logInfo("kicking {}: {}", c.slot < 0 ? "a client" : seat(c).name, why);
    c.strikes = -1000000; // only once
    reject(c, std::string("Kicked: ") + why);
    onDisconnect(c, true);
}

void Server::onDisconnect(Client& c, bool onPurpose) {
    c.peer = nullptr;
    if (c.slot < 0) return; // never got in, was kicked, or came back on another connection
    const int slot = std::exchange(c.slot, -1);
    Seat& s = m_seats[size_t(slot)];
    // It takes a few seconds to notice a loss, and the match may have ended since then
    bool inMatch = s.playing && (m_match ? m_match->mode != Mode::Sandbox : c.heardAt <= m_matchOver);
    if (!onPurpose && m_cfg.reconnectSeconds > 0 && inMatch) {
        logInfo("{} lost the connection (slot {})", s.name, slot);
        s.until = m_now + double(m_cfg.reconnectSeconds);
        if (m_match) m_match->leaveField(u8(slot));
        m_notice = s.name + " lost the connection";
    } else {
        logInfo("{} left (slot {})", s.name, slot);
        m_notice = s.name + " left";
        freeSeat(slot);
    }
    if (playerCount() == 0) m_canRematch = false; // whoever comes next knows nothing about it
    m_rosterDirty = true;
}

void Server::freeSeat(int slot) {
    if (m_match && m_seats[size_t(slot)].playing) m_match->removePlayer(u8(slot));
    m_seats[size_t(slot)] = {};
    m_rosterDirty = true;
}

Token Server::newToken() const {
    if (m_cfg.reconnectSeconds <= 0) return {};
    std::random_device rd; // the one of the operating system: cannot be guessed
    Token t;
    while (!t)
        for (u64& v : t.v) v = u64(rd()) << 32 | rd();
    return t;
}

void Server::onPacket(Client& c, const u8* data, size_t n) {
    if (n == 0 || n > kMaxClientPacket || data[0] >= u8(Msg::Count)) return strike(c, 20, "invalid packets");
    Msg id = Msg(data[0]);
    if (c.slot < 0) {
        if (id == Msg::Hello) onHello(c, data, n);
        else strike(c, 20, "invalid packets");
        return;
    }
    c.heardAt = m_now;
    seat(c).before = {};
    if (id == Msg::Inputs) {
        if (!c.state.take(m_now)) return strike(c, 1, "too many packets");
        auto m = decode<InputsMsg>(data, n);
        if (!m) return strike(c, 20, "invalid packets");
        if (!m_match || !seat(c).playing || m->matchId != m_matchId) return; // late packet from the previous match
        for (const InputCmd& in : m->cmds) {
            if (in.seq <= c.newestSeq) continue; // already have it
            c.newestSeq = in.seq;
            c.inputs.push_back(in);
        }
        while (c.inputs.size() > 30) c.inputs.pop_front();
        return;
    }
    if (!c.control.take(m_now)) return strike(c, 5, "too many packets");
    switch (id) {
    case Msg::SetTeam:
        if (auto m = decode<SetTeamMsg>(data, n)) {
            if (!m_match && seat(c).team != m->team) {
                seat(c).team = m->team;
                if (m_startsAt == 0) c.ready = false; // during the countdown that would only stop it
                m_rosterDirty = true;
            }
            return;
        }
        break;
    case Msg::SetReady:
        if (auto m = decode<SetReadyMsg>(data, n)) {
            if (m_match) {
                if (m->ready && !seat(c).playing && m_match->mode != Mode::Sandbox) joinMatch(c); // also if they got ready a moment too late
            } else if (m->ready != kJoinMatch) c.ready = m->ready;
            m_rosterDirty = true;
            return;
        }
        break;
    case Msg::Shuffle:
        if (decode<ShuffleMsg>(data, n)) return shuffleTeams(c);
        break;
    case Msg::Vote:
        if (auto m = decode<VoteMsg>(data, n)) {
            if (m->mode != kNoVote && (m->mode >= kModeCount || Mode(m->mode) == Mode::Sandbox)) break;
            if (m_match || !m_cfg.voting) return; // too late, or this server does not vote
            // The list may just have changed, so a map that is not in it is no reason to complain
            bool known = m->rematch ? m_offersRematch && m_maps[m_rematchMap].arena.id == m->map : std::any_of(m_candidates.begin(), m_candidates.end(), [&](size_t i) { return m_maps[i].arena.id == m->map; });
            c.mapVote = known ? m->map : "";
            c.rematch = known && m->rematch;
            c.modeVote = m->mode;
            m_rosterDirty = true;
            return;
        }
        break;
    case Msg::Magicks:
        if (auto m = decode<MagicksMsg>(data, n)) {
            seat(c).magicks = m->magicks;
            if (m_match && m_match->mode == Mode::Sandbox && seat(c).playing) m_match->world.setMagicks(u8(c.slot), m_gd.allowedMagicks(m->magicks));
            return;
        }
        break;
    case Msg::Signal:
        if (auto m = decode<SignalMsg>(data, n)) return passOn(c, *m);
        break;
    case Msg::LeaveSandbox:
        if (decode<LeaveSandboxMsg>(data, n)) {
            if (m_match && m_match->mode == Mode::Sandbox) m_match->finish();
            return;
        }
        break;
    case Msg::Training:
        if (auto m = decode<TrainingMsg>(data, n); m && m_cfg.training && m_match && m_match->mode == Mode::Sandbox) {
            m_cfg.training = TrainingOptions{m->dummies, m->mode, m->cooldowns != 0, m->spell, m->comeBack != 0};
            m_match->setTraining(*m_cfg.training);
            if (m->reset) m_match->resetTraining(m->reset == 2);
            return;
        }
        break;
    default: break;
    }
    strike(c, 20, "invalid packets");
}

// Pings are for the own team, emotes for everyone in the match
void Server::passOn(Client& c, SignalMsg m) {
    if (!m_match || !seat(c).playing || m.matchId != m_matchId) return; // too late
    const bool ping = isPing(m.kind), alone = m_match->mode == Mode::Sandbox;
    if (ping && !alone && !isTeamMode(m_match->mode)) return;
    if (!c.signals.take(m_now)) return; // no reason to be angry: the key is easily pressed too often
    m.slot = u8(c.slot);
    const Arena& a = m_match->arena;
    if (ping) a.clampInside(m.pos, 0);
    else m.pos = {0, 0};
    for (Client& o : m_clients)
        if (o.slot >= 0 && seat(o).playing && (!ping || &o == &c || (!alone && seat(o).team == seat(c).team))) send(o, m, kChEvents, true);
}

void Server::onHello(Client& c, const u8* data, size_t n) {
    auto version = helloVersion(data, n);
    if (!version) return strike(c, 100, "invalid packets");
    if (*version != kProtocolVersion)
        return reject(c, *version < kProtocolVersion ? "Your game is older than this server. Get the newest version of Wizzwar to play here." : "This server is older than your game. Its host has to update it.");
    auto m = decode<HelloMsg>(data, n);
    if (!m) return strike(c, 100, "invalid packets");
    if (m->password != m_cfg.password) {
        logInfo("connection refused: wrong password");
        return reject(c, m->password.empty() ? "This server needs a password." : kWrongPassword);
    }
    if (m->token) {
        for (int i = 0; i < kMaxPlayers; ++i)
            if (const Seat& s = m_seats[size_t(i)]; s.used && (m->token == s.token || m->token == s.before)) {
                m_seats[size_t(i)].magicks = m->magicks;
                return onReturn(c, i, m->token);
            }
        logInfo("connection refused: no place is reserved for this player");
        return reject(c, "Your place in the match is no longer reserved.");
    }
    int slot = -1;
    for (int i = 0; i < m_cfg.maxPlayers && slot < 0; ++i)
        if (!m_seats[size_t(i)].used) slot = i;
    if (slot < 0) return reject(c, "The server is full.");

    std::string name = cleanName(m->name), base = name;
    for (int i = 2; std::any_of(m_seats.begin(), m_seats.end(), [&](const Seat& o) { return o.used && o.name == name; }); ++i)
        name = base + " (" + std::to_string(i) + ")";
    const u8 team = smallerTeam();
    m_seats[size_t(slot)] = {true, name, team, newToken(), {}, false, m->magicks, 0};
    c.slot = slot;
    c.ready = false;
    c.late = m_startsAt > 0;
    logInfo("{} joined (slot {})", name, slot);
    welcome(c);
    m_notice = name + " joined";
    if (m_match && m_match->mode == Mode::Sandbox) {
        m_match->finish();
        m_notice = name + " joined: sandbox ended, get ready for a real match!";
    } else if (m_match) {
        joinMatch(c);
    }
}

void Server::clearInputs(Client& c) {
    c.inputs.clear();
    c.newestSeq = c.ackSeq = 0;
    c.budget = 0;
    c.starved = 0;
}

// Somebody new, or somebody from the lobby who was not ready when it started
void Server::joinMatch(Client& c) {
    Seat& s = seat(c);
    if (isTeamMode(m_match->mode)) {
        int n[2] = {0, 0};
        for (const Seat& o : m_seats)
            if (o.used && o.playing) ++n[o.team];
        if (n[0] != n[1]) s.team = n[1] < n[0]; // otherwise they keep theirs
    }
    s.playing = true;
    clearInputs(c);
    m_match->addPlayer(u8(c.slot), s.team, m_gd.allowedMagicks(s.magicks));
    sendMatchStart(c);
    m_notice = s.name + " joined the match";
    m_rosterDirty = true;
}

// Somebody with a valid token. The server may not even have noticed that the old connection is gone.
void Server::onReturn(Client& c, int slot, const Token& token) {
    Seat& s = m_seats[size_t(slot)];
    Client* old = bySlot(slot);
    if (old) {
        c.ready = old->ready;
        c.mapVote = old->mapVote;
        c.modeVote = old->modeVote;
        c.rematch = old->rematch;
        c.late = old->late;
        c.lastAim = old->lastAim;
        old->slot = -1; // whatever still happens to that connection does not concern this player any more
        reject(*old, "You came back on another connection.");
        old->peer = nullptr;
    } else c.late = m_startsAt > 0;
    c.slot = slot;
    s.until = 0;
    s.before = token;
    s.token = newToken();
    logInfo("{} is back (slot {})", s.name, slot);
    welcome(c);
    m_notice = s.name + " is back";
    if (!m_match) return;
    if (m_match->mode == Mode::Sandbox) {
        if (!old) m_match->finish();
        else sendMatchStart(c);
        return;
    }
    if (!old && !m_match->isReserved(u8(slot))) return joinMatch(c); // another match has started in the meantime
    if (!s.playing) return; // was in the lobby
    if (!old) m_match->returnPlayer(u8(slot));
    sendMatchStart(c);
}

void Server::welcome(Client& c) {
    WelcomeMsg w;
    w.slot = u8(c.slot);
    w.token = seat(c).token;
    w.reconnectSeconds = u16(std::ceil(m_cfg.reconnectSeconds));
    w.serverName = m_cfg.name;
    w.balance = m_balance;
    for (const Map& map : m_maps) w.maps.push_back({map.arena.id, map.checksum});
    send(c, w, kChControl, true);
    m_rosterDirty = true;
}

void Server::sendRoster() {
    RosterMsg r;
    r.inMatch = m_match != nullptr;
    const Arena& arena = m_maps[m_mapIndex].arena;
    r.mode = m_match ? m_match->mode : nextMode();
    if (!m_match && m_cfg.voting) {
        auto offer = [&](size_t i, bool rematch) {
            const Arena& a = m_maps[i].arena;
            r.candidates.push_back({a.id, a.title, u8(a.minPlayers), u8(a.maxPlayers), a.size, rematch, m_lastMode});
        };
        if (m_offersRematch) offer(m_rematchMap, true);
        for (size_t i : m_candidates) offer(i, false);
        r.modeVote = m_cfg.mode == "map";
    }
    if (m_match) {
        for (int t = 0; t < 2; ++t) r.teamScore[t] = i16(m_match->teamScore[t]);
        r.timeLeft = m_match->phase == Phase::Playing ? u16(std::clamp(std::ceil(m_match->timer), 0.f, 60000.f)) : 0;
        r.round = u8(std::min(m_match->round, 255));
    } else {
        if (m_startsAt > 0) r.startsIn = u16(std::clamp((m_startsAt - m_now) * 1000, 0.0, 60000.0));
        r.countdown = u8(std::ceil(m_cfg.lobbyCountdown));
        r.rematch = m_rematch;
        r.waitFor = m_waitFor;
        r.shuffleIn = u8(shuffleIn());
    }
    r.mapTitle = arena.title;
    r.mapId = arena.id;
    r.mapMin = u8(arena.minPlayers);
    r.mapMax = u8(arena.maxPlayers);
    r.mapSize = arena.size;
    r.notice = m_notice;
    r.maxPlayers = u8(m_cfg.maxPlayers);
    for (int s = 0; s < kMaxPlayers; ++s)
        if (const Seat& seat = m_seats[size_t(s)]; seat.used) {
            const Client* c = bySlot(s);
            RosterEntry e;
            e.slot = u8(s);
            e.name = seat.name;
            e.team = seat.team;
            if (c) e.ready = c->ready;
            else e.lostFor = u16(std::clamp(std::ceil(seat.until - m_now - 0.01), 1.0, double(kMaxReconnectSeconds)));
            for (size_t i = 0; i < r.candidates.size(); ++i)
                if (c && r.candidates[i].id == c->mapVote && bool(r.candidates[i].rematch) == c->rematch) e.mapVote = u8(i);
            e.modeVote = c && r.modeVote ? c->modeVote : kNoVote;
            if (c) e.ping = u16(std::min<u32>(c->peer->roundTripTime, 9999));
            e.playing = m_match && seat.playing;
            if (e.playing) {
                const PlayerStats& st = m_match->stats[size_t(s)];
                e.kills = i16(st.kills);
                e.deaths = i16(st.deaths);
                e.score = i16(st.score);
            }
            r.players.push_back(e);
        }
    broadcast(r);
    m_rosterDirty = false;
}

void Server::sendMatchStart(Client& c) {
    MatchStartMsg m;
    m.matchId = m_matchId;
    m.mode = m_match->mode;
    m.mapId = m_match->arena.id;
    m.mapJson = m_maps[m_mapIndex].json;
    m.mapSum = m_maps[m_mapIndex].checksum;
    m.balance = m_balance;
    m.killsToWin = u16(m_match->killsToWin);
    m.roundsToWin = u16(m_match->roundsToWin);
    m.scoreToWin = u16(m_match->scoreToWin);
    send(c, m, kChControl, true);
    if (m_match->phase == Phase::MatchEnd) sendAwards(&c);
}

void Server::sendAwards(Client* only) {
    if (m_lines.empty()) return;
    AwardsMsg m;
    m.matchId = m_matchId;
    m.awards = m_awards;
    m.lines = m_lines;
    for (Client& c : m_clients)
        if (c.slot >= 0 && seat(c).playing && (!only || only == &c)) send(c, m, kChControl, true);
}

// ---------------------------------------------------------------- match flow

// Everything that fits, but the map that was just played only as a rematch. If that leaves less than three, the closest in size as well.
void Server::findCandidates() {
    int n = std::max(1, playerCount());
    if (n == m_candidatesFor) return;
    m_candidatesFor = n;
    m_candidates.clear();
    m_rosterDirty = true;
    std::vector<size_t> others;
    std::vector<std::string> seen;
    for (size_t k = 0; k < m_maps.size(); ++k) {
        size_t i = (m_nextMap + k) % m_maps.size();
        const Arena& a = m_maps[i].arena;
        if (std::find(seen.begin(), seen.end(), a.id) != seen.end()) continue; // listed twice in the rotation
        seen.push_back(a.id);
        if (n > 1 && a.id == m_lastMap && m_maps.size() > 1) continue;
        (n == 1 || !m_cfg.fitPlayers || fits(a, n) ? m_candidates : others).push_back(i); // alone it is only practice, any map will do
    }
    std::stable_sort(others.begin(), others.end(), [&](size_t x, size_t y) {
        auto off = [&](const Arena& a) { return std::max({a.minPlayers - n, n - a.maxPlayers, 0}); };
        return off(m_maps[x].arena) < off(m_maps[y].arena);
    });
    for (size_t i = 0; i < others.size() && m_candidates.size() < 3; ++i) m_candidates.push_back(others[i]);
    if (m_candidates.empty()) m_candidates.push_back(m_nextMap % m_maps.size());
    auto last = std::find_if(m_maps.begin(), m_maps.end(), [&](const Map& m) { return m.arena.id == m_lastMap; });
    m_offersRematch = m_canRematch && n > 1 && last != m_maps.end();
    if (m_offersRematch) m_rematchMap = size_t(last - m_maps.begin());
    for (Client& c : m_clients)
        if (c.rematch ? !m_offersRematch : std::none_of(m_candidates.begin(), m_candidates.end(), [&](size_t i) { return m_maps[i].arena.id == c.mapVote; })) c.mapVote.clear(), c.rematch = false;
}

// A tie goes to whichever is listed first, so the lobby always shows what is going to be played.
Mode Server::nextMode() const {
    if (m_cfg.mode == "tdm") return Mode::TeamDeathmatch;
    if (m_cfg.mode == "lws") return Mode::LastWizardStanding;
    if (m_cfg.mode == "capture") return Mode::Capture;
    if (m_rematch) return m_lastMode;
    int votes[kModeCount] = {}, best = 0;
    if (m_cfg.voting)
        for (const Client& c : m_clients)
            if (c.slot >= 0 && c.modeVote < kModeCount) ++votes[c.modeVote];
    for (int i = 1; i < kModeCount; ++i)
        if (votes[i] > votes[best]) best = i;
    return votes[best] ? Mode(best) : m_maps[m_mapIndex].arena.defaultMode;
}

void Server::pickMap() {
    int n = std::max(1, playerCount());
    if (m_cfg.voting) {
        findCandidates();
        size_t best = m_candidates[0];
        long most = 0;
        for (size_t i : m_candidates) {
            long votes = std::count_if(m_clients.begin(), m_clients.end(), [&](const Client& c) { return votedFor(c, i, false); });
            if (votes > most) most = votes, best = i;
        }
        // Something new wins a tie
        const bool rematch = m_offersRematch && std::count_if(m_clients.begin(), m_clients.end(), [&](const Client& c) { return votedFor(c, m_rematchMap, true); }) > most;
        if (rematch) best = m_rematchMap;
        if (best != m_mapIndex || rematch != m_rematch) m_rosterDirty = true;
        m_rematch = rematch;
        m_mapIndex = best;
        return;
    }
    size_t pick = m_nextMap % m_maps.size();
    if (m_cfg.fitPlayers && n > 1) // alone it is only practice, any map will do
        for (size_t i = 0; i < m_maps.size(); ++i) {
            const Arena& a = m_maps[(m_nextMap + i) % m_maps.size()].arena;
            if (!fits(a, n)) continue;
            pick = (m_nextMap + i) % m_maps.size();
            break;
        }
    if (pick != m_mapIndex) m_rosterDirty = true;
    m_mapIndex = pick;
}

// Starts at once when everyone is ready, and after a countdown when more than half are. Then the others stay in the lobby.
void Server::lobbyTick() {
    pickMap();
    int n = 0, ready = 0, early = 0, team[2] = {0, 0}; // early: all but those who came during the countdown and are not ready
    for (const Client& c : m_clients)
        if (c.slot >= 0) {
            ++n;
            ready += c.ready;
            early += c.ready || !c.late;
            team[seat(c).team] += c.ready;
        }
    const bool most = m_cfg.lobbyCountdown > 0 && ready >= 2 && ready * 2 > early, all = n > 0 && ready == n;
    if (most != (m_startsAt > 0)) {
        m_startsAt = most ? m_now + double(m_cfg.lobbyCountdown) : 0;
        for (Client& c : m_clients) c.late = false;
        m_rosterDirty = true;
    }
    u8 waitFor = kNoTeam;
    if ((most || all) && n > 1 && isTeamMode(nextMode())) waitFor = team[0] == 0 ? 0 : team[1] == 0 ? 1 : kNoTeam;
    if (waitFor != m_waitFor) m_rosterDirty = true;
    m_waitFor = waitFor;
    if (waitFor == kNoTeam && (all || (most && m_now >= m_startsAt))) startMatch();
}

int Server::shuffleIn() const {
    if (m_match || playerCount() < 3 || !isTeamMode(nextMode())) return kNoShuffle;
    double wait = m_shuffledAt + 5 - m_now;
    if (double left = m_startsAt - m_now; m_startsAt > 0 && left > 0 && left <= 5) wait = std::max(wait, left); // too late to look for the new friends
    return int(std::ceil(std::max(0.0, wait)));
}

// Ready players are dealt out first, so that the teams are even without the others too.
void Server::shuffleTeams(Client& by) {
    if (shuffleIn() != 0) return;
    m_shuffledAt = m_now;
    std::mt19937 rng(m_seed++);
    std::array<u8, kMaxPlayers> before{};
    std::vector<size_t> order;
    for (size_t i = 0; i < m_seats.size(); ++i)
        if (before[i] = m_seats[i].team; m_seats[i].used) order.push_back(i);
    for (int attempt = 0; attempt < 20; ++attempt) {
        std::shuffle(order.begin(), order.end(), rng);
        auto rank = [&](size_t i) { const Client* c = bySlot(int(i)); return !c ? 2 : c->ready ? 0 : 1; };
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return rank(a) < rank(b); });
        const size_t first = rng() % 2;
        for (size_t k = 0; k < order.size(); ++k) m_seats[order[k]].team = u8((k + first) % 2);
        // The same friends in the other colour would not be mixed
        const bool swapped = m_seats[order[0]].team != before[order[0]];
        if (std::any_of(order.begin(), order.end(), [&](size_t i) { return (m_seats[i].team != before[i]) != swapped; })) break;
    }
    m_notice = seat(by).name + " mixed the teams";
    m_rosterDirty = true;
}

void Server::startMatch() {
    std::vector<Match::Entrant> players;
    for (Seat& s : m_seats) s.playing = false;
    for (Client& c : m_clients)
        if (c.slot >= 0 && c.ready) {
            players.push_back({u8(c.slot), seat(c).team, m_gd.allowedMagicks(seat(c).magicks)});
            seat(c).playing = true;
            clearInputs(c);
        }
    m_startsAt = 0;
    m_waitFor = kNoTeam;
    m_awards.clear();
    m_lines.clear();
    const Arena& arena = m_maps[m_mapIndex].arena;
    Mode mode = players.size() == 1 ? Mode::Sandbox : nextMode();
    m_match = std::make_unique<Match>(m_gd, arena, mode, m_cfg.limits, players, m_seed++);
    m_match->world.tick = m_tick;
    m_matchStarted = std::time(nullptr);
    m_recorded = false;
    if (mode == Mode::Sandbox && m_cfg.training) m_match->setTraining(*m_cfg.training);
    ++m_matchId;
    m_events.clear();
    m_notice.clear();
    logInfo("match {} started: {} on {} with {} player(s)", m_matchId, modeTitle(mode), arena.id, players.size());
    for (Client& c : m_clients)
        if (c.slot >= 0 && seat(c).playing) sendMatchStart(c);
    m_rosterDirty = true;
}

void Server::recordMatch(bool shutdown) {
    if (!m_log || !m_match || m_recorded || m_match->mode == Mode::Sandbox || m_match->record.seconds <= 0) return;
    m_recorded = true;
    MatchReport r;
    r.stats = m_match->record;
    r.mode = m_match->mode;
    r.map = m_match->arena.id;
    r.mapSum = m_maps[m_mapIndex].checksum;
    r.balanceSum = mapChecksum(m_balance);
    for (int t = 0; t < 2; ++t) r.teamScore[t] = m_match->teamScore[t];
    r.rounds = m_match->round;
    r.winner = m_match->winner;
    r.shutdown = shutdown;
    r.started = m_matchStarted;
    m_log->add(std::move(r));
}

void Server::endMatch() {
    logInfo("match {} over", m_matchId);
    const Mode mode = m_match->mode;
    if (mode != Mode::Sandbox && m_match->record.end != MatchEnd::PlayersLeft) m_notice.clear(); // old news, unless it says why the match is over
    m_match.reset();
    m_rematch = false;
    for (Client& c : m_clients) c.ready = c.late = false;
    if (mode != Mode::Sandbox) {
        m_lastMode = mode;
        m_canRematch = playerCount() > 0;
        m_matchOver = m_now;
        m_nextMap = (m_mapIndex + 1) % m_maps.size();
        m_lastMap = m_maps[m_mapIndex].arena.id;
        for (Client& c : m_clients) c.mapVote.clear(), c.rematch = false, c.modeVote = kNoVote;
    }
    m_candidatesFor = -1; // a new list
    try {
        loadData(); // pick up balance changes without a restart
    } catch (const std::exception& e) {
        logInfo("keeping the old data: {}", e.what());
    }
    pickMap(); // now, so that nobody is offered the map they just played
    m_rosterDirty = true;
}

void Server::runInputs(Client& c) {
    c.budget = std::min(c.budget + 1, 10.f);
    int ran = 0;
    // Run whatever has arrived. The budget stops anyone from moving faster than real time.
    while (!c.inputs.empty() && c.budget >= 1 && ran < 6) {
        InputCmd in = c.inputs.front();
        c.inputs.pop_front();
        m_match->applyInput(u8(c.slot), in);
        c.ackSeq = in.seq;
        c.lastAim = in.aim;
        c.budget -= 1;
        ++ran;
    }
    if (ran) {
        c.starved = 0;
    } else if (++c.starved > 12 && c.budget >= 1) {
        // Nothing for 200 ms: keep the wizard subject to knockback and timers instead of freezing them in place.
        InputCmd idle;
        idle.aim = c.lastAim;
        m_match->applyInput(u8(c.slot), idle);
        c.budget -= 1;
    }
}

void Server::tick() {
    ++m_tick;
    for (Client& c : m_clients)
        if (c.peer && c.peer->lastReceiveTime != c.receiveTime) c.receiveTime = c.peer->lastReceiveTime, c.heardAt = m_now;
    for (Client& c : m_clients)
        if (c.peer && c.slot >= 0 && !m_cfg.localOnly && m_now - c.heardAt > kMaxSilence) {
            enet_peer_disconnect_now(c.peer, 0);
            onDisconnect(c, false);
        }
    for (int i = 0; i < kMaxPlayers; ++i)
        if (const Seat& s = m_seats[size_t(i)]; s.used && s.until > 0 && m_now >= s.until) {
            logInfo("{} did not come back (slot {})", s.name, i);
            m_notice = s.name + " did not come back";
            freeSeat(i);
        }
    for (Client& c : m_clients)
        if (c.peer && c.slot < 0 && m_now - c.connectedAt > 5 && c.peer->state == ENET_PEER_STATE_CONNECTED) enet_peer_disconnect(c.peer, 0);

    if (m_match) {
        for (Client& c : m_clients)
            if (c.slot >= 0 && seat(c).playing) runInputs(c);
        Phase before = m_match->phase;
        m_match->tick();
        auto& ev = m_match->world.events;
        if (std::any_of(ev.begin(), ev.end(), [](auto& e) { return e.type == EventType::Death; }) || before != m_match->phase) m_rosterDirty = true;
        m_events.insert(m_events.end(), ev.begin(), ev.end());
        ev.clear();
        if (m_tick % kSnapshotInterval == 0) sendState();
        if (before != Phase::MatchEnd && m_match->phase == Phase::MatchEnd) {
            m_awards = awardsFor(m_match->record);
            m_lines = linesFor(m_match->record);
            sendAwards();
        }
        if (m_match->phase == Phase::MatchEnd || m_match->finished()) recordMatch(false);
        if (m_match->finished()) endMatch();
    } else {
        lobbyTick();
    }
    if (m_rosterDirty || m_tick % kTickRate == 0) sendRoster();
    enet_host_flush(m_host);
}

void Server::sendState() {
    SnapshotMsg s = makeSnapshot(*m_match, m_matchId);
    EventsMsg e;
    e.matchId = m_matchId;
    e.events.swap(m_events);
    for (Client& c : m_clients) {
        if (c.slot < 0 || !seat(c).playing) continue;
        personalize(s, *m_match, u8(c.slot), c.ackSeq);
        send(c, s, kChState, false);
        if (!e.events.empty()) send(c, e, kChEvents, true);
    }
}

void Server::run(const std::atomic<bool>& stop) {
    using Clock = std::chrono::steady_clock;
    const auto step = std::chrono::nanoseconds(1'000'000'000 / kTickRate);
    auto next = Clock::now() + step;
    while (!stop) {
        auto now = Clock::now();
        if (now < next) {
            int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(next - now).count());
            if (ms > 0) pump(ms);
            else std::this_thread::sleep_until(next);
            continue;
        }
        pump(0);
        tick();
        next += step;
        if (now - next > std::chrono::milliseconds(250)) next = now; // the machine was asleep; do not try to catch up
    }
}

void Server::shutdown(const std::string& reason) {
    for (Client& c : m_clients)
        if (c.peer) reject(c, reason);
    for (int i = 0; i < 20; ++i) pump(10); // give the goodbyes time to arrive
}

} // namespace wz
