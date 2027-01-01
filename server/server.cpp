#include "server.hpp"
#include "find.hpp"
#include "json_util.hpp"
#include "log.hpp"
#include <random>
#include <thread>

namespace wz {

static constexpr u32 kFarewell = 3000; // ms to wait for the answer of somebody who has to go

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
        if (c.mode != "map" && c.mode != "tdm" && c.mode != "lws" && c.mode != "capture" && c.mode != "night") throw std::runtime_error("\"mode\" must be \"map\", \"tdm\", \"lws\", \"capture\" or \"night\"");
        c.voting = j.value("voting", true);
        for (const json& m : child(j, "mapRotation")) c.rotation.push_back(m.get<std::string>());
        if (c.rotation.empty()) throw std::runtime_error("\"mapRotation\" is empty");
        c.fitPlayers = j.value("fitMapsToPlayers", true);
        if (j.contains("reconnectSeconds")) c.reconnectSeconds = num(j, "reconnectSeconds", 0, kMaxReconnectSeconds);
        if (j.contains("bots")) c.botPlaces = int(num(j, "bots", 0, kMaxPlayers));
        auto strength = [&](const std::string& key, BotLevel& level) {
            if (!j.contains(key)) return;
            const std::string s = j.at(key).get<std::string>();
            if (s != "easy" && s != "normal" && s != "hard") throw std::runtime_error("\"" + key + "\" must be \"easy\", \"normal\" or \"hard\"");
            level = s == "easy" ? BotLevel::Easy : s == "normal" ? BotLevel::Normal : BotLevel::Hard;
        };
        strength("botStrength", c.bots);
        for (int t = 0; t < 2; ++t) {
            const std::string team = t ? "red" : "blue";
            if (j.contains(team + "Bots")) c.sides[size_t(t)].bots = u8(num(j, (team + "Bots").c_str(), 0, kMaxPlayers - 1));
            strength(team + "Strength", c.sides[size_t(t)].level);
        }
        if (j.contains("lobbyCountdownSeconds")) c.lobbyCountdown = num(j, "lobbyCountdownSeconds", 0, HostSetup::kMostCountdown);
        const std::string folder = j.value("matchLog", "matches");
        c.matchLog = std::u8string(folder.begin(), folder.end()); // any language, on Windows too
        const std::string nights = j.value("nightRecords", "records/nights.json");
        c.nightRecords = std::u8string(nights.begin(), nights.end());
        c.voteBots = j.value("voteBots", true);
        c.watchers = j.contains("watchers") ? int(num(j, "watchers", 0, kMaxWatchers)) : kMaxWatchers;
        if (j.contains("killsToWin")) c.limits.killsToWin = int(num(j, "killsToWin", 0, HostSetup::kMostKills));
        if (j.contains("timeLimitSeconds")) c.limits.timeLimit = num(j, "timeLimitSeconds", 0, HostSetup::kMostSeconds);
        if (j.contains("scoreToWin")) c.limits.scoreToWin = int(num(j, "scoreToWin", 0, HostSetup::kMostScore));
        if (j.contains("roundsToWin")) c.limits.roundsToWin = int(num(j, "roundsToWin", 0, HostSetup::kMostRounds));
    } catch (const std::exception& e) {
        throw std::runtime_error(file.string() + ": " + e.what());
    }
    return c;
}

std::array<int, 2> botsPerTeam(std::array<int, 2> people, std::array<int, 2> wanted, int fillTo, int places) {
    const int all = people[0] + people[1], room = std::max(0, places - all);
    std::array<int, 2> n{};
    auto size = [&](size_t t) { return people[t] + n[t]; };
    if (wanted[0] < 0 && wanted[1] < 0) {
        for (int left = std::min(room, fillTo - all); left > 0; --left) ++n[size(1) < size(0)];
        return n;
    }
    for (size_t t : {0u, 1u}) n[t] = std::max(0, wanted[t]);
    for (size_t t : {0u, 1u})
        if (wanted[t] < 0) n[t] = std::max(0, size(1 - t) - people[t]);
    while (n[0] + n[1] > room) --n[n[1] && (!n[0] || size(1) > size(0) || (size(1) == size(0) && n[1] >= n[0]))];
    return n;
}

Server::Server(ServerConfig cfg, std::filesystem::path dataDir) : m_cfg(std::move(cfg)), m_dataDir(std::move(dataDir)), m_seed(std::random_device{}()) {
    loadData();
    if (!m_cfg.matchLog.empty()) m_log = std::make_unique<MatchLog>((m_dataDir / ".." / m_cfg.matchLog).lexically_normal()); // next to the data, unless it is a full path
    if (!m_cfg.nightRecords.empty()) m_nights = std::make_unique<NightBook>((m_dataDir / ".." / m_cfg.nightRecords).lexically_normal());
    ENetAddress addr{};
    addr.host = ENET_HOST_ANY;
    if (m_cfg.localOnly) enet_address_set_host_ip(&addr, "127.0.0.1");
    addr.port = m_cfg.port;
    // A few spare connections so that a full server can still say that it is full.
    m_host = enet_host_create(&addr, size_t(m_cfg.maxPlayers + m_cfg.watchers) + 4, kChannels, 0, 0);
    if (!m_host) throw std::runtime_error("UDP port " + std::to_string(m_cfg.port) + " is in use already. Is another Wizzwar server running on this computer? Close it, or choose another port.");
    m_host->maximumPacketSize = kMaxClientPacket;
    m_host->maximumWaitingData = 64 * 1024;
    enet_socket_get_address(m_host->socket, &m_host->address);
    if (!m_cfg.localOnly) m_host->intercept = onForeign;
    m_clients.resize(m_host->peerCount);
}

Server::~Server() {
    recordMatch(true);
    recordNight();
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
    if (m_cfg.mode == "night" && std::none_of(maps.begin(), maps.end(), [](const Map& m) { return isNight(m.arena.defaultMode); })) throw std::runtime_error("The Long Night needs a map of its own. Add \"ruined_chapel\" to \"mapRotation\".");
    m_balance = std::move(balance);
    m_gd = gd;
    m_maps = std::move(maps);
}

int Server::playerCount() const {
    return int(std::count_if(m_clients.begin(), m_clients.end(), [](const Client& c) { return c.slot >= 0 && !isWatcher(c.slot); }));
}
bool Server::anyone() const {
    return std::any_of(m_clients.begin(), m_clients.end(), [](const Client& c) { return c.slot >= 0; });
}
Server::Client* Server::bySlot(int slot) {
    for (Client& c : m_clients)
        if (c.slot == slot) return &c;
    return nullptr;
}
std::vector<std::string> mapFiles(const std::filesystem::path& dataDir) {
    std::vector<std::string> v;
    std::error_code ec; // no such folder: no maps
    for (const auto& f : std::filesystem::directory_iterator(dataDir / "maps", ec))
        if (f.path().extension() == ".json") v.push_back(f.path().stem().string());
    std::sort(v.begin(), v.end());
    return v;
}

u8 Server::smallerTeam() const {
    if (const auto side = peoplesSide(); side && people() + 1 < m_cfg.maxPlayers) return *side; // unless the last enemy had to go for them
    int n[2] = {0, 0}, people[2] = {0, 0};
    if (isTeamMode(nextMode())) // the bots who are chosen count too. All others go where they are needed
        for (size_t t : {0u, 1u})
            if (wanted(BotGroup(t)).bots != kNoVote) n[t] = botsWanted(nextMode())[t];
    for (const Seat& s : m_seats)
        if (s.used && s.bot == BotLevel::None) ++n[s.team], ++people[s.team];
    return n[0] != n[1] ? n[1] < n[0] : people[1] < people[0];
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

// ENet gives its callback nothing to find the server with
static thread_local Server* t_server = nullptr;
int Server::onForeign(ENetHost* host, ENetEvent*) {
    if (!t_server || host->receivedDataLength != kFindSize || !decodeFind(host->receivedData, host->receivedDataLength)) return 0;
    t_server->answer();
    return 1;
}
void Server::answer() {
    const ENetAddress to = m_host->receivedAddress;
    const auto q = decodeFind(m_host->receivedData, m_host->receivedDataLength);
    if (!q || !inOwnNetwork(to.host) || !m_answers.take(std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count())) return;
    FoundMsg m;
    m.nonce = q->nonce;
    m.name = plainText(m_cfg.name, 32);
    m.map = plainText(m_maps[m_mapIndex].arena.title, 32);
    m.people = u8(people());
    m.places = u8(m_cfg.maxPlayers);
    m.mode = m_match ? m_match->mode : nextMode();
    m.inMatch = m_match && m_match->mode != Mode::Sandbox;
    m.password = !m_cfg.password.empty();
    m.id = m_id;
    std::vector<u8> d = encodeFound(m);
    ENetBuffer b{};
    b.data = d.data();
    b.dataLength = d.size();
    enet_socket_send(m_host->socket, &to, &b, 1);
}

void Server::pump(int waitMs) {
    t_server = this;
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
            else enet_peer_timeout(ev.peer, 0, kEnetTimeout, kEnetTimeout); // kMaxSilence decides, see tick()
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
    enet_peer_timeout(c.peer, 0, kFarewell, kFarewell); // a dead connection must not keep its place in the host for long
    enet_peer_disconnect_later(c.peer, 0);
}

// One is forgiven per second without a new one
void Server::strike(Client& c, int amount, const char* why) {
    if (c.strikes > 0) c.strikes = std::max(0, c.strikes - int(m_now - c.struckAt));
    c.struckAt = m_now;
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
    Seat& s = seatAt(slot);
    // It takes a few seconds to notice a loss, and the match may have ended since then
    bool inMatch = (s.playing || isWatcher(slot)) && (m_match ? m_match->mode != Mode::Sandbox : c.heardAt <= m_matchOver);
    if (!onPurpose && m_cfg.reconnectSeconds > 0 && inMatch) {
        logInfo("{} lost the connection (slot {})", s.name, slot);
        s.until = m_now + double(m_cfg.reconnectSeconds);
        if (m_match && !isWatcher(slot)) {
            s.standIn = m_fill > 0 && anyone();
            if (s.standIn) m_match->takeOver(u8(slot), m_botLevels[s.team], m_match->world.actors[size_t(slot)].magicks);
            else m_match->leaveField(u8(slot));
        }
        m_notice = s.name + (s.standIn ? " lost the connection, a bot takes over" : " lost the connection");
    } else {
        logInfo("{} left (slot {})", s.name, slot);
        m_notice = s.name + " left";
        freeSeat(slot);
    }
    if (!anyone()) m_canRematch = false; // whoever comes next knows nothing about it
    m_rosterDirty = true;
}

void Server::freeSeat(int slot) {
    Seat& s = seatAt(slot);
    if (isWatcher(slot)) {
        s = {};
        m_rosterDirty = true;
        return;
    }
    const bool inMatch = m_match && s.playing, real = inMatch && m_match->mode != Mode::Sandbox;
    if (real && m_fill > 0 && anyone() && filled() <= m_fill && !m_match->isReserved(u8(slot))) { // a bot goes on with this wizard, if there is one
        const u8 team = s.team;
        const bool already = s.standIn;
        seatBot(slot, team);
        m_seats[size_t(slot)].playing = true;
        if (!already) m_match->takeOver(u8(slot), m_botLevels[team], m_gd.allowedMagicks(m_seats[size_t(slot)].magicks));
        m_rosterDirty = true;
        return;
    }
    if (inMatch) m_match->removePlayer(u8(slot));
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
            if (!m_match && !isWatcher(c.slot) && seat(c).team != m->team) {
                seat(c).team = m->team;
                if (m_startsAt == 0) c.ready = false; // during the countdown that would only stop it
                dealBots();
                m_rosterDirty = true;
            }
            return;
        }
        break;
    case Msg::SetReady:
        if (auto m = decode<SetReadyMsg>(data, n)) {
            if (m_match) {
                if (m_match->phase == Phase::MatchEnd && follows(c)) c.next = m->ready == kJoinMatch ? u8(0) : m->ready;
                else if (m->ready && m->ready != kToLobby && !follows(c) && m_match->mode != Mode::Sandbox) joinMatch(c); // also if they got ready a moment too late
            } else if (m->ready < kJoinMatch) c.ready = m->ready;
            m_rosterDirty = true;
            return;
        }
        break;
    case Msg::Watch:
        if (auto m = decode<WatchMsg>(data, n)) return watch(c, m->on);
        break;
    case Msg::Shuffle:
        if (decode<ShuffleMsg>(data, n)) return shuffleTeams(c);
        break;
    case Msg::Vote:
        if (auto m = decode<VoteMsg>(data, n)) {
            if (m->mode != kNoVote && (m->mode >= kModeCount || Mode(m->mode) == Mode::Sandbox)) break;
            if (m_match || !m_cfg.voting) return; // too late, or this server does not vote
            if (m->mode == u8(Mode::LongNight) && !hasNight()) return; // the game does not offer it here
            // The list may just have changed, so a map that is not in it is no reason to complain
            bool known = m->rematch ? m_offersRematch && m_maps[m_rematchMap].arena.id == m->map : std::any_of(m_candidates.begin(), m_candidates.end(), [&](size_t i) { return m_maps[i].arena.id == m->map; });
            c.mapVote = known ? m->map : "";
            c.rematch = known && m->rematch;
            c.modeVote = m->mode;
            m_rosterDirty = true;
            return;
        }
        break;
    case Msg::BotVote:
        if (auto m = decode<BotVoteMsg>(data, n)) {
            if (!m_cfg.voting || !m_cfg.voteBots || m_cfg.training) return;
            c.botVotes[size_t(m->group)] = m->choice; // during a match for the next one
            dealBots();
            m_rosterDirty = true;
            return;
        }
        break;
    case Msg::Magicks:
        if (auto m = decode<MagicksMsg>(data, n)) {
            seat(c).magicks = m->magicks;
            if (std::exchange(seat(c).look, m->look) != m->look) m_rosterDirty = true;
            if (m_match && m_match->mode == Mode::Sandbox && seat(c).playing) m_match->world.setMagicks(u8(c.slot), m_gd.allowedMagicks(m->magicks));
            return;
        }
        break;
    case Msg::Signal:
        if (auto m = decode<SignalMsg>(data, n)) return passOn(c, *m);
        break;
    case Msg::Kick:
        if (auto m = decode<KickMsg>(data, n); m && c.host) return kick(m->slot);
        break;
    case Msg::Training:
        if (auto m = decode<TrainingMsg>(data, n); m && m_cfg.training && m_match && m_match->mode == Mode::Sandbox) {
            m_cfg.training = TrainingOptions{m->dummies, m->mode, m->cooldowns != 0, m->spell, m->comeBack != 0, m->foe, m->bot};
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
    if (ping && !alone && !hasFriends(m_match->mode)) return;
    if (!c.signals.take(m_now)) return; // no reason to be angry: the key is easily pressed too often
    m.slot = u8(c.slot);
    const Arena& a = m_match->arena;
    if (ping) a.clampInside(m.pos, 0);
    else m.pos = {0, 0};
    for (Client& o : m_clients)
        if (follows(o) && (!ping || &o == &c || (!alone && teamIn(seat(o)) == teamIn(seat(c))))) send(o, m, kChEvents, true);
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
    c.host = m_cfg.hostKey && m->hostKey == m_cfg.hostKey;
    if (c.host) enet_peer_timeout(c.peer, 0, kLocalTimeout, kLocalTimeout); // the same program: its window can hang for a while
    if (m->token) {
        for (int i = 0; i < kFirstWatcher + kMaxWatchers; ++i) {
            if (i >= kMaxPlayers && !isWatcher(i)) continue;
            if (Seat& s = seatAt(i); s.used && (m->token == s.token || m->token == s.before)) {
                s.magicks = m->magicks;
                s.look = m->look;
                return onReturn(c, i, m->token);
            }
        }
        logInfo("connection refused: no place is reserved for this player");
        return reject(c, "Your place in the match is no longer reserved.");
    }
    int slot = m_cfg.onlyBots ? -1 : openPlace();
    if (slot < 0) slot = openStand(); // whoever finds no place can still watch
    if (slot < 0) return reject(c, "The server is full.");

    std::string name = cleanName(m->name), base = name;
    auto taken = [&](const auto& seats, int except) { return std::any_of(seats.begin(), seats.end(), [&](const Seat& o) { return o.used && o.name == name && &o != (except < 0 ? nullptr : &seatAt(except)); }); };
    for (int i = 2; taken(m_seats, slot) || taken(m_stands, -1); ++i) { // except for the bot who makes room
        const std::string number = " (" + std::to_string(i) + ")";
        name = cleanName(base, kMaxName - number.size()) + number;
    }
    Seat mine;
    mine.name = name;
    mine.token = newToken();
    mine.magicks = m->magicks;
    mine.look = m->look;
    logInfo("{} joined (slot {})", name, slot);
    sit(c, slot, mine);
}

// Into a running match over the place of a bot, otherwise on a free one. Bots never keep anybody out
int Server::openPlace() const {
    if (const int bot = openBot(); bot >= 0) return bot;
    for (int i = 0; i < m_cfg.maxPlayers; ++i)
        if (!m_seats[size_t(i)].used) return i;
    for (bool waiting : {true, false}) // one who plays makes room only where everybody fights them
        for (int i = 0; i < m_cfg.maxPlayers; ++i)
            if (const Seat& s = m_seats[size_t(i)]; s.bot != BotLevel::None && (!m_match || !s.playing || (!waiting && m_together))) return i;
    return -1;
}
int Server::openStand() const {
    for (int i = 0; i < m_cfg.watchers; ++i)
        if (!m_stands[size_t(i)].used) return kFirstWatcher + i;
    return -1;
}

// Somebody gets a place, to play or to watch. A match that is running goes on with them
void Server::sit(Client& c, int slot, Seat s) {
    const Seat before = seatAt(slot); // of a bot, if anybody
    const bool fights = before.bot != BotLevel::None && before.playing && m_match && m_match->mode != Mode::Sandbox;
    // All people fight on one side, so a bot of the other one makes room. Only the last one has to be gone on with: a match with an empty side is over
    const bool instead = fights && (!m_together || before.team == *m_together || std::count_if(m_seats.begin(), m_seats.end(), [&](const Seat& o) { return o.used && o.playing && o.team == before.team; }) < 2);
    if (fights && !instead) m_match->removePlayer(u8(slot));
    seatAt(slot) = {};
    s.used = true;
    s.playing = false;
    s.team = isWatcher(slot) ? u8(0) : instead ? before.team : smallerTeam();
    seatAt(slot) = s;
    c.slot = slot;
    c.ready = false;
    c.next = 0;
    c.late = m_startsAt > 0;
    welcome(c);
    if (isWatcher(slot)) {
        m_notice = s.name + " joined the spectators";
        if (m_match) sendMatchStart(c);
        else dealBots();
        return;
    }
    m_notice = s.name + " joined";
    if (instead) {
        takeOver(c);
        m_notice = s.name + " takes over from " + before.name;
    } else if (m_match) {
        joinMatch(c);
    } else dealBots();
}

// From the players to those who watch, or back. What somebody leaves behind in a match goes on as if they had left
void Server::watch(Client& c, bool on) {
    if (on == isWatcher(c.slot) || m_cfg.onlyBots || m_cfg.training) return;
    const int from = c.slot, to = on ? openStand() : openPlace();
    if (to < 0) return; // somebody was faster
    const Seat mine = seat(c);
    if (!on) freeSeat(from);
    sit(c, to, mine);
    if (on) freeSeat(from);
    if (on && !m_match) dealBots(); // now that there is room
}

int Server::people() const {
    return int(std::count_if(m_seats.begin(), m_seats.end(), [](const Seat& s) { return s.used && s.bot == BotLevel::None; }));
}
int Server::filled() const {
    return int(std::count_if(m_seats.begin(), m_seats.end(), [](const Seat& s) { return s.used; }));
}

// On the side with fewer people, so that friends who join one after the other are dealt out evenly
int Server::openBot() const {
    if (!m_match || m_match->mode == Mode::Sandbox) return -1;
    int n[2] = {0, 0}, best = -1;
    for (const Seat& s : m_seats)
        if (s.used && s.playing && s.bot == BotLevel::None) ++n[s.team];
    for (int i = 0; i < kMaxPlayers; ++i)
        if (const Seat& s = m_seats[size_t(i)]; s.used && s.playing && s.bot != BotLevel::None && (!m_together || s.team == *m_together) && (best < 0 || n[s.team] < n[m_seats[size_t(best)].team])) best = i;
    return best;
}

// Most votes win. A tie goes to fewer and to easier bots, so that nobody has to put up with them
BotChoice Server::wanted(BotGroup group) const {
    BotChoice w = group == BotGroup::All ? BotChoice{} : m_cfg.sides[size_t(group)];
    if (w.level == BotLevel::None) w.level = m_cfg.bots;
    if (!m_cfg.voting || !m_cfg.voteBots || m_cfg.training) return w;
    std::array<int, kMaxPlayers> numbers{};
    std::array<int, size_t(BotLevel::Count)> levels{};
    for (const Client& c : m_clients) {
        if (c.slot < 0) continue;
        const BotChoice& v = c.botVotes[size_t(group)];
        if (v.bots < numbers.size()) ++numbers[v.bots];
        if (v.level != BotLevel::None) ++levels[size_t(v.level)];
    }
    const auto number = std::max_element(numbers.begin(), numbers.end()); // the first one of several
    const auto level = std::max_element(levels.begin(), levels.end());
    if (*number) w.bots = u8(number - numbers.begin());
    if (*level) w.level = BotLevel(level - levels.begin());
    return w;
}
bool Server::chosen() const {
    return isTeamMode(nextMode()) ? wanted(BotGroup::Blue).bots != kNoVote || wanted(BotGroup::Red).bots != kNoVote : wanted(BotGroup::All).bots != kNoVote;
}
std::optional<u8> Server::peoplesSide() const {
    if (!isTeamMode(nextMode())) return {};
    int people[2] = {0, 0}, bots[2] = {0, 0};
    for (const Seat& s : m_seats)
        if (s.used) ++(s.bot == BotLevel::None ? people : bots)[s.team];
    for (u8 t : {u8(0), u8(1)})
        if (wanted(BotGroup(t)).bots == 0 && people[t] && !bots[t] && !people[1 - t] && bots[1 - t]) return t;
    return {};
}

void Server::seatBot(int slot, u8 team) {
    Seat s;
    s.used = true;
    s.bot = m_botLevels[team];
    s.team = team;
    s.magicks = botMagicks(m_seed++, m_gd.magickSlots);
    auto taken = [&](const std::string& name) { return std::any_of(m_seats.begin(), m_seats.end(), [&](const Seat& o) { return o.used && o.name == name; }); };
    do s.name = kBotNames[std::random_device{}() % std::size(kBotNames)];
    while (taken(s.name)); // there are more names than places
    m_seats[size_t(slot)] = s;
}

std::array<int, 2> Server::botsWanted(Mode mode) const {
    if (m_cfg.training) return {};
    std::array<int, 2> people{};
    for (const Seat& s : m_seats)
        if (s.used && s.bot == BotLevel::None) ++people[s.team];
    auto number = [&](BotGroup g) { const u8 n = wanted(g).bots; return n == kNoVote ? -1 : int(n); };
    if (isTeamMode(mode)) return botsPerTeam(people, {number(BotGroup::Blue), number(BotGroup::Red)}, m_cfg.botPlaces, m_cfg.maxPlayers);
    const int all = number(BotGroup::All);
    return botsPerTeam(people, {-1, -1}, all < 0 ? m_cfg.botPlaces : people[0] + people[1] + all, m_cfg.maxPlayers); // on both sides, so that little changes with the mode
}

void Server::dealBots() {
    if (m_match) return;
    const bool teams = isTeamMode(nextMode());
    for (size_t t : {0u, 1u}) m_botLevels[t] = wanted(teams ? BotGroup(t) : BotGroup::All).level;
    std::array<int, 2> open = anyone() ? botsWanted(nextMode()) : std::array<int, 2>{};
    // Whoever is here stays, if need be on the other side. From the end: people get the first places
    std::array<bool, kMaxPlayers> stays{};
    for (size_t i = m_seats.size(); i-- > 0;)
        if (const Seat& s = m_seats[i]; s.bot != BotLevel::None && open[s.team] > 0) --open[s.team], stays[i] = true;
    for (size_t i = m_seats.size(); i-- > 0;)
        if (Seat& s = m_seats[i]; s.bot != BotLevel::None && !stays[i]) {
            if (open[1 - s.team] > 0) s.team = 1 - s.team, --open[s.team];
            else s = {};
            m_rosterDirty = true;
        }
    for (int i = m_cfg.maxPlayers - 1; i >= 0 && open[0] + open[1] > 0; --i)
        if (!m_seats[size_t(i)].used) {
            const u8 team = open[1] > open[0];
            seatBot(i, team), --open[team], m_rosterDirty = true;
        }
    for (Seat& s : m_seats)
        if (s.bot != BotLevel::None && s.bot != m_botLevels[s.team]) s.bot = m_botLevels[s.team], m_rosterDirty = true;
}

void Server::kick(int slot) {
    Seat& s = seatAt(slot);
    if (!s.used || s.bot != BotLevel::None) return;
    if (Client* c = bySlot(slot)) {
        if (c->host) return;
        reject(*c, "The host has removed you from the game.");
        onDisconnect(*c, true);
    } else { // whose place is only reserved
        m_notice = s.name + " left";
        freeSeat(slot);
    }
}

// Whatever a bot was doing, this player goes on with it
void Server::takeOver(Client& c) {
    Seat& s = seat(c);
    s.playing = true;
    s.standIn = false;
    clearInputs(c);
    m_match->takeOver(u8(c.slot), BotLevel::None, m_gd.allowedMagicks(s.magicks));
    sendMatchStart(c);
    m_rosterDirty = true;
}

void Server::clearInputs(Client& c) {
    c.inputs.clear();
    c.newestSeq = c.ackSeq = 0;
    c.budget = 0;
    c.starved = c.queued = 0;
}

// Somebody new, or somebody from the lobby who was not ready when it started
void Server::joinMatch(Client& c) {
    int inMatch = 0;
    for (const Seat& o : m_seats) inMatch += o.used && o.playing;
    if (const int bot = openBot(); bot >= 0 && inMatch >= m_fill) { // onto its place, with everything that is theirs
        Seat mine = seat(c);
        mine.team = m_seats[size_t(bot)].team;
        m_notice = mine.name + " takes over from " + m_seats[size_t(bot)].name;
        m_seats[size_t(c.slot)] = {};
        m_seats[size_t(bot)] = mine;
        c.slot = bot;
        return takeOver(c);
    }
    Seat& s = seat(c);
    if (isTeamMode(m_match->mode)) {
        int n[2] = {0, 0};
        for (const Seat& o : m_seats)
            if (o.used && o.playing) ++n[o.team];
        if (m_together) s.team = *m_together;
        else if (n[0] != n[1]) s.team = n[1] < n[0]; // otherwise they keep theirs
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
    Seat& s = seatAt(slot);
    Client* old = bySlot(slot);
    if (old) {
        c.ready = old->ready;
        c.mapVote = old->mapVote;
        c.modeVote = old->modeVote;
        c.botVotes = old->botVotes;
        c.rematch = old->rematch;
        c.late = old->late;
        c.next = old->next;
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
    if (isWatcher(slot)) return sendMatchStart(c);
    if (s.standIn) return takeOver(c);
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
    w.serverName = plainText(m_cfg.name, 64);
    w.balance = m_balance;
    for (const Map& map : m_maps) w.maps.push_back({map.arena.id, map.checksum});
    send(c, w, kChControl, true);
    sendRecords(c);
    m_rosterDirty = true;
}

void Server::sendRoster() {
    RosterMsg r;
    r.inMatch = m_match != nullptr;
    const Arena& arena = m_maps[m_mapIndex].arena;
    r.mode = m_match ? m_match->mode : nextMode();
    r.botPlaces = u8(m_cfg.training ? 0 : m_cfg.botPlaces);
    r.voteBots = m_cfg.voting && m_cfg.voteBots && !m_cfg.training;
    for (size_t g = 0; g < kBotGroups; ++g) r.bots[g] = wanted(BotGroup(g));
    for (const Client& c : m_clients)
        if (c.slot >= 0 && c.host) r.host = u8(c.slot);
    if (!m_match && m_cfg.voting) {
        auto offer = [&](size_t i, bool rematch) {
            const Arena& a = m_maps[i].arena;
            r.candidates.push_back({a.id, a.title, u8(a.minPlayers), u8(a.maxPlayers), a.size, rematch, m_lastMode});
        };
        if (m_offersRematch) offer(m_rematchMap, true);
        for (size_t i : m_candidates) offer(i, false);
        r.modeVote = m_cfg.mode == "map";
        r.nights = hasNight();
        if (m_maps.size() < 2 && !r.modeVote) r.candidates.clear(); // nothing to choose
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
    r.watchPlaces = u8(m_cfg.onlyBots ? 0 : m_cfg.watchers);
    for (int s = 0; s < kFirstWatcher + kMaxWatchers; ++s) {
        if (s >= kMaxPlayers && !isWatcher(s)) continue;
        if (const Seat& seat = seatAt(s); seat.used) {
            const Client* c = bySlot(s);
            RosterEntry e;
            e.slot = u8(s);
            e.name = seat.name;
            e.team = teamIn(seat);
            e.bot = seat.bot;
            e.look = seat.look;
            if (c) e.ready = m_match && m_match->phase == Phase::MatchEnd ? c->next == 1 : c->ready;
            else if (seat.bot != BotLevel::None) e.ready = 1;
            else e.lostFor = u16(std::clamp(std::ceil(seat.until - m_now - 0.01), 1.0, double(kMaxReconnectSeconds)));
            for (size_t i = 0; i < r.candidates.size(); ++i)
                if (c && r.candidates[i].id == c->mapVote && bool(r.candidates[i].rematch) == c->rematch) e.mapVote = u8(i);
            e.modeVote = c && r.modeVote ? c->modeVote : kNoVote;
            if (c && r.voteBots) e.botVotes = c->botVotes;
            if (c) e.ping = u16(std::min<u32>(c->peer->roundTripTime, 9999));
            e.playing = m_match && (seat.playing || isWatcher(s));
            if (e.playing && !isWatcher(s)) {
                const PlayerStats& st = m_match->stats[size_t(s)];
                e.kills = i16(st.kills);
                e.deaths = i16(st.deaths);
                e.score = i16(st.score);
            }
            (isWatcher(s) ? r.watchers : r.players).push_back(e);
        }
    }
    broadcast(r);
    m_rosterDirty = false;
}

void Server::sendMatchStart(Client& c) {
    MatchStartMsg m;
    m.matchId = m_matchId;
    m.slot = u8(c.slot);
    m.mode = m_match->mode;
    m.mapId = m_match->arena.id;
    m.mapJson = m_maps[m_mapIndex].json;
    m.mapSum = m_maps[m_mapIndex].checksum;
    m.balance = m_balance;
    m.killsToWin = u16(m_match->killsToWin);
    m.roundsToWin = u16(m_match->roundsToWin);
    m.scoreToWin = u16(m_match->scoreToWin);
    send(c, m, kChControl, true);
    sendStorms(c);
    if (m_match->phase == Phase::MatchEnd) sendAwards(&c);
}

// The others have seen how these were cast. On the channel of the match start, so that they cannot overtake it
void Server::sendStorms(Client& c) {
    const World& w = m_match->world;
    EventsMsg m;
    m.matchId = m_matchId;
    auto comes = [&](EventType t, auto&& same) { return std::any_of(m_events.begin(), m_events.end(), [&](const GameEvent& e) { return e.type == t && same(e); }); }; // with the next snapshot anyway
    for (const Storm& s : w.storms) {
        if (comes(EventType::MagickCast, [&](const GameEvent& e) { return e.value == u16(s.kind) && e.pos2 == s.pos; })) continue;
        GameEvent& e = m.events.emplace_back();
        e.type = EventType::MagickCast;
        e.tick = w.tick;
        e.actor = s.owner;
        e.pos = e.pos2 = s.pos;
        e.value = u16(s.kind);
        e.a = s.left;
        e.flags = MagickRunning;
    }
    for (const Meteor& r : w.meteors) {
        if (comes(EventType::MeteorFall, [&](const GameEvent& e) { return e.pos == r.pos; })) continue;
        GameEvent& e = m.events.emplace_back();
        e.type = EventType::MeteorFall;
        e.tick = w.tick;
        e.actor = r.owner;
        e.pos = r.pos;
        e.a = r.fall;
    }
    if (!m.events.empty()) send(c, m, kChControl, true);
}

void Server::sendAwards(Client* only) {
    if (m_lines.empty()) return;
    AwardsMsg m;
    m.matchId = m_matchId;
    m.awards = m_awards;
    m.lines = m_lines;
    m.seconds = u16(std::min(m_match->record.seconds, 65535.f));
    for (Client& c : m_clients)
        if (follows(c) && (!only || only == &c)) send(c, m, kChControl, true);
}

// ---------------------------------------------------------------- match flow

int Server::wizardsIn(Mode mode) const {
    const std::array<int, 2> bots = anyone() ? botsWanted(mode) : std::array<int, 2>{};
    return std::max({1, playerCount(), people() + bots[0] + bots[1]});
}

// Everything that fits, but the map that was just played only as a rematch. If that leaves less than three, the closest in size as well.
// A map fits if it does with the bots of its own mode. With those who are here now the lobby would never come to rest: another map, so another mode, so other bots, so another map
void Server::findCandidates() {
    std::pair<u8, std::array<int, kModeCount>> now{m_cfg.mode == "map" ? votedMode() : modeFromKey(m_cfg.mode), {}};
    for (int i = 1; i < kModeCount; ++i) now.second[size_t(i)] = wizardsIn(Mode(i));
    if (now == m_candidatesFor) return;
    m_candidatesFor = now;
    auto wizards = [&](const Arena& a) { return now.second[size_t(modeOn(a))]; };
    const bool night = nightNext();
    m_candidates.clear();
    m_rosterDirty = true;
    std::vector<size_t> others;
    std::vector<std::string> seen;
    for (size_t k = 0; k < m_maps.size(); ++k) {
        size_t i = (m_nextMap + k) % m_maps.size();
        const Arena& a = m_maps[i].arena;
        if (std::find(seen.begin(), seen.end(), a.id) != seen.end()) continue; // listed twice in the rotation
        seen.push_back(a.id);
        if (!suits(m_maps[i])) continue;
        const int n = wizards(a);
        if (!night && n > 1 && a.id == m_lastMap) continue; // comes back below if there is no other
        (n == 1 || !m_cfg.fitPlayers || fits(a, n) ? m_candidates : others).push_back(i); // alone nobody knows yet how many it will be
    }
    std::stable_sort(others.begin(), others.end(), [&](size_t x, size_t y) {
        auto off = [&](const Arena& a) { const int n = wizards(a); return std::max({a.minPlayers - n, n - a.maxPlayers, 0}); };
        return off(m_maps[x].arena) < off(m_maps[y].arena);
    });
    for (size_t i = 0; i < others.size() && m_candidates.size() < 3; ++i) m_candidates.push_back(others[i]);
    for (size_t i = 0; i < m_maps.size() && m_candidates.empty(); ++i) // the one just played after all
        if (suits(m_maps[i])) m_candidates.push_back(i);
    if (m_candidates.empty()) m_candidates.push_back(m_nextMap % m_maps.size());
    auto last = std::find_if(m_maps.begin(), m_maps.end(), [&](const Map& m) { return m.arena.id == m_lastMap; });
    m_offersRematch = m_canRematch && now.second[size_t(m_lastMode)] > 1 && last != m_maps.end() && (m_cfg.mode == "map" || m_cfg.mode == modeKey(u8(m_lastMode))); // the same map in another mode is no rematch
    if (m_offersRematch) m_rematchMap = size_t(last - m_maps.begin());
    for (Client& c : m_clients)
        if (c.rematch ? !m_offersRematch : std::none_of(m_candidates.begin(), m_candidates.end(), [&](size_t i) { return m_maps[i].arena.id == c.mapVote; })) c.mapVote.clear(), c.rematch = false;
}

// A tie goes to whichever is listed first, so the lobby always shows what is going to be played.
u8 Server::votedMode() const {
    int votes[kModeCount] = {}, best = 0;
    if (m_cfg.voting)
        for (const Client& c : m_clients)
            if (c.slot >= 0 && c.modeVote < kModeCount) ++votes[c.modeVote];
    for (int i = 1; i < kModeCount; ++i)
        if (votes[i] > votes[best]) best = i;
    return votes[best] ? u8(best) : kNoVote;
}
Mode Server::nextMode() const { return m_rematch ? m_lastMode : modeOn(m_maps[m_mapIndex].arena); }
Mode Server::modeOn(const Arena& a) const {
    if (m_cfg.mode == "tdm") return Mode::TeamDeathmatch;
    if (m_cfg.mode == "lws") return Mode::LastWizardStanding;
    if (m_cfg.mode == "capture") return Mode::Capture;
    if (m_cfg.mode == "night") return Mode::LongNight;
    const u8 voted = votedMode();
    return voted != kNoVote ? Mode(voted) : a.defaultMode;
}

void Server::pickMap() {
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
    for (size_t i = 0; i < m_maps.size() && !suits(m_maps[pick]); ++i) pick = (pick + 1) % m_maps.size();
    if (m_cfg.fitPlayers)
        for (size_t i = 0; i < m_maps.size(); ++i) {
            const Arena& a = m_maps[(m_nextMap + i) % m_maps.size()].arena;
            const int n = wizardsIn(modeOn(a));
            if (n == 1) break; // alone nobody knows yet how many it will be
            if (!fits(a, n) || !suits(m_maps[(m_nextMap + i) % m_maps.size()])) continue;
            pick = (m_nextMap + i) % m_maps.size();
            break;
        }
    if (pick != m_mapIndex) m_rosterDirty = true;
    m_mapIndex = pick;
}

bool Server::showTime() const { return playerCount() == 0 && anyone() && filled() - people() >= (nextMode() == Mode::LongNight ? 1 : 2); }

// Starts at once when everyone is ready, and after a countdown when more than half are. Then the others stay in the lobby.
void Server::lobbyTick() {
    dealBots();
    pickMap();
    const bool show = showTime(); // then those who watch say when it starts. Otherwise nobody waits for them
    int n = 0, ready = 0, early = 0, team[2] = {0, 0}; // early: all but those who came during the countdown and are not ready
    for (const Client& c : m_clients)
        if (c.slot >= 0 && isWatcher(c.slot) == show) {
            ++n;
            ready += c.ready;
            early += c.ready || !c.late;
            if (!show) team[seat(c).team] += c.ready;
        }
    int fighters = show ? 0 : ready; // with the bots
    for (const Seat& s : m_seats)
        if (s.bot != BotLevel::None) ++team[s.team], ++fighters;
    const bool most = m_cfg.lobbyCountdown > 0 && ready >= 2 && ready * 2 > early, all = n > 0 && ready == n;
    if (most != (m_startsAt > 0)) {
        m_startsAt = most ? m_now + double(m_cfg.lobbyCountdown) : 0;
        for (Client& c : m_clients) c.late = false;
        m_rosterDirty = true;
    }
    u8 waitFor = kNoTeam;
    if ((most || all) && filled() > 1 && isTeamMode(nextMode())) waitFor = team[0] == 0 ? 0 : team[1] == 0 ? 1 : kNoTeam;
    if (waitFor != m_waitFor) m_rosterDirty = true;
    m_waitFor = waitFor;
    const bool enough = fighters > 1 || m_cfg.training || isNight(nextMode()); // nobody fights alone, except against the dead
    if (enough && waitFor == kNoTeam && (all || (most && m_now >= m_startsAt))) startMatch();
}

int Server::shuffleIn() const {
    if (m_match || filled() < 3 || playerCount() < 2 || !isTeamMode(nextMode())) return kNoShuffle;
    double wait = m_shuffledAt + 5 - m_now;
    if (double left = m_startsAt - m_now; m_startsAt > 0 && left > 0 && left <= 5) wait = std::max(wait, left); // too late to look for the new friends
    return int(std::ceil(std::max(0.0, wait)));
}

// Ready players are dealt out first, so that the teams are even without the others too.
void Server::shuffleTeams(Client& by) {
    if (shuffleIn() != 0 || isWatcher(by.slot)) return;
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
        if (std::any_of(order.begin(), order.end(), [&](size_t i) { return m_seats[i].bot == BotLevel::None && (m_seats[i].team != before[i]) != swapped; })) break;
    }
    m_notice = seat(by).name + " mixed the teams";
    m_rosterDirty = true;
}

void Server::startMatch() {
    std::vector<Match::Entrant> players;
    m_together = peoplesSide();
    for (Seat& s : m_seats) s.playing = false;
    for (Client& c : m_clients)
        if (c.slot >= 0 && c.ready && !isWatcher(c.slot)) {
            players.push_back({u8(c.slot), seat(c).team, m_gd.allowedMagicks(seat(c).magicks)});
            seat(c).playing = true;
            clearInputs(c);
        }
    if (!players.empty() || showTime())
        for (int i = 0; i < kMaxPlayers; ++i)
            if (Seat& s = m_seats[size_t(i)]; s.bot != BotLevel::None) {
                players.push_back({u8(i), s.team, m_gd.allowedMagicks(s.magicks), s.bot});
                s.playing = true;
            }
    for (Client& c : m_clients) c.next = 0;
    const bool some = std::any_of(players.begin(), players.end(), [](const Match::Entrant& p) { return p.bot != BotLevel::None; });
    auto voted = [&](BotGroup g) { const u8 n = wanted(g).bots; return n > 0 && n != kNoVote; }; // also if there is no room for them now
    m_fill = m_cfg.training ? 0 : !chosen() ? m_cfg.botPlaces : some || (isTeamMode(nextMode()) ? voted(BotGroup::Blue) || voted(BotGroup::Red) : voted(BotGroup::All)) ? int(players.size()) : 0;
    m_nightWaves.clear();
    m_countedWave = 0;
    m_nightRecorded = false;
    m_nightWizards = 0;
    m_nightPlace = kNoPlace;
    m_startsAt = 0;
    m_waitFor = kNoTeam;
    m_awards.clear();
    m_lines.clear();
    const Arena& arena = m_maps[m_mapIndex].arena;
    Mode mode = nextMode();
    if (isNight(mode) && arena.graves.empty()) { // must not happen: the dead have nowhere to climb out
        logInfo("{} has no graves for The Long Night", arena.id);
        mode = arena.defaultMode;
    }
    if (m_cfg.training) mode = Mode::Sandbox;
    m_match = std::make_unique<Match>(m_gd, arena, mode, m_cfg.limits, players, m_seed++);
    m_match->world.tick = m_tick;
    m_matchStarted = std::time(nullptr);
    m_recorded = false;
    if (m_cfg.training) m_match->setTraining(*m_cfg.training);
    ++m_matchId;
    m_events.clear();
    m_notice.clear();
    logInfo("match {} started: {} on {} with {} player(s)", m_matchId, modeTitle(mode), arena.id, players.size());
    for (Client& c : m_clients)
        if (follows(c)) sendMatchStart(c);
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

// Whoever is there when a wave begins has taken part in it
void Server::countWave() {
    if (!m_nights || !isNight(m_match->mode) || m_match->phase != Phase::Playing || m_match->round == m_countedWave) return;
    m_countedWave = m_match->round;
    for (const Seat& s : m_seats)
        if (s.used && s.playing && s.bot == BotLevel::None) ++m_nightWaves[s.name];
}
void Server::recordNight() {
    if (!m_nights || !m_match || m_nightRecorded || !isNight(m_match->mode) || m_match->group < 1) return;
    m_nightRecorded = true;
    NightRecord r;
    r.wave = u16(std::min(m_match->round, 65535));
    r.felled = u16(std::min(m_match->felled, 65535));
    r.seconds = u16(std::min(m_match->record.seconds, 65535.f));
    r.date = timeText(std::time(nullptr), "%Y-%m-%d", false);
    for (const auto& [name, waves] : m_nightWaves) // not those who only looked in
        if (waves * 2 >= m_match->round && r.names.size() < size_t(m_match->group)) r.names.push_back(name);
    const auto bots = std::count_if(m_seats.begin(), m_seats.end(), [](const Seat& s) { return s.playing && s.bot != BotLevel::None; });
    r.bots = u8(std::min<long>(bots, m_match->group - long(r.names.size())));
    const int place = m_nights->add(m_match->group, std::move(r));
    m_nightWizards = u8(m_match->group);
    m_nightPlace = place < 0 ? kNoPlace : u8(place);
    for (Client& c : m_clients)
        if (c.peer && c.slot >= 0) sendRecords(c);
}
void Server::sendRecords(Client& c) {
    if (!m_nights) return;
    RecordsMsg m;
    m.on = 1;
    m.wizards = m_nightWizards;
    m.place = m_nightPlace;
    m.best = m_nights->best();
    send(c, m, kChControl, true);
}

void Server::endMatch() {
    logInfo("match {} over", m_matchId);
    const Mode mode = m_match->mode;
    if (mode != Mode::Sandbox && m_match->record.end != MatchEnd::PlayersLeft) m_notice.clear(); // old news, unless it says why the match is over
    m_match.reset();
    m_rematch = false;
    for (Client& c : m_clients) c.ready = c.next == 1 && mode != Mode::Sandbox, c.late = false, c.next = 0;
    for (Seat& s : m_seats) s.standIn = false;
    if (mode != Mode::Sandbox) {
        m_lastMode = mode;
        m_canRematch = anyone();
        m_matchOver = m_now;
        m_nextMap = (m_mapIndex + 1) % m_maps.size();
        m_lastMap = m_maps[m_mapIndex].arena.id;
        for (Client& c : m_clients) c.mapVote.clear(), c.rematch = false, c.modeVote = isNight(mode) && c.ready ? u8(mode) : kNoVote; // "Try again" means the night
    }
    m_candidatesFor = {}; // a new list
    try {
        loadData(); // pick up balance changes without a restart
    } catch (const std::exception& e) {
        logInfo("keeping the old data: {}", e.what());
    }
    dealBots();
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
    // After a stall one input arrives and one runs per tick, so a queue would stay for the rest of the match. Skip the oldest ones that say the same as the next
    c.queued = c.inputs.size() > 2 ? c.queued + 1 : 0;
    if (c.queued > 30) {
        const InputCmd &old = c.inputs[0], &next = c.inputs[1];
        if (old.pressCount == 0 && old.buttons == next.buttons && !(old.buttons & ~(BtnMove | BtnCast))) c.inputs.pop_front();
    }
    if (ran) {
        c.starved = 0;
    } else if (++c.starved > 12 && c.budget >= 1) {
        // Nothing for 200 ms: keep the wizard subject to knockback and timers instead of freezing them in place.
        InputCmd idle;
        idle.aim = c.lastAim;
        idle.viewTick = m_match->world.tick; // a rock that is let go of now flies past where the others are, not where they were
        m_match->applyInput(u8(c.slot), idle);
        c.budget -= 1;
    }
}

void Server::tick() {
    ++m_tick;
    for (Client& c : m_clients)
        if (c.peer && c.peer->lastReceiveTime != c.receiveTime) c.receiveTime = c.peer->lastReceiveTime, c.heardAt = m_now;
    for (Client& c : m_clients)
        if (c.peer && c.slot >= 0 && !m_cfg.localOnly && !c.host && m_now - c.heardAt > kMaxSilence) {
            enet_peer_disconnect_now(c.peer, 0);
            onDisconnect(c, false);
        }
    for (int i = 0; i < kFirstWatcher + kMaxWatchers; ++i) {
        if (i >= kMaxPlayers && !isWatcher(i)) continue;
        if (const Seat& s = seatAt(i); s.used && s.until > 0 && m_now >= s.until) {
            logInfo("{} did not come back (slot {})", s.name, i);
            m_notice = s.name + " did not come back";
            freeSeat(i);
        }
    }
    for (Client& c : m_clients)
        if (c.peer && c.slot < 0 && m_now - c.connectedAt > 5 && c.peer->state == ENET_PEER_STATE_CONNECTED) enet_peer_timeout(c.peer, 0, kFarewell, kFarewell), enet_peer_disconnect(c.peer, 0);

    if (m_match) {
        for (Client& c : m_clients)
            if (c.slot >= 0 && seat(c).playing) runInputs(c);
        Phase before = m_match->phase;
        m_match->botsAlone = m_match->mode != Mode::Sandbox && m_match->peopleCount() == 0 && std::any_of(m_clients.begin(), m_clients.end(), [](const Client& c) { return isWatcher(c.slot); }); // as long as somebody watches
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
        if (m_match->phase == Phase::MatchEnd && !m_match->finished()) { // over as soon as everyone has seen enough
            int here = 0, done = 0;
            const bool show = playerCount() == 0; // nobody waits for those who watch, unless they are all there is
            for (const Client& c : m_clients)
                if (follows(c) && isWatcher(c.slot) == show) ++here, done += c.next != 0;
            if (here > 0 && done == here) m_match->finish();
            else if (m_cfg.patient) m_match->timer = std::max(m_match->timer, 1.f);
        }
        countWave();
        if (m_match->phase == Phase::MatchEnd || m_match->finished()) recordMatch(false), recordNight();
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
        if (!follows(c)) continue;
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
    // Until the goodbyes have arrived
    for (int i = 0; i < 40 && std::any_of(m_host->peers, m_host->peers + m_host->peerCount, [](const ENetPeer& p) { return p.state != ENET_PEER_STATE_DISCONNECTED; }); ++i) pump(10);
}

} // namespace wz
