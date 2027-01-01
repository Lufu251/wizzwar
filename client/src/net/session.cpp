#include "session.hpp"
#include "log.hpp"
#include "json_util.hpp"
#include "find.hpp"
#include <thread>

namespace wz {

static constexpr const char* kNoAnswer = "The server did not answer. Check the address and the port, and whether the server is running.";

Session::Session() = default;
Session::~Session() {
    disconnect();
    for (int i = 0; i < 60 && !m_leaving.empty(); ++i) { // the game closes: now or never, but at most 300 ms
        finishLeaving();
        if (!m_leaving.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (Leaving& l : m_leaving) enet_host_destroy(l.host);
}

template <class M> void Session::send(const M& m, u8 channel, bool reliable) {
    if (!m_peer) return;
    auto d = encode(m);
    ENetPacket* p = enet_packet_create(d.data(), d.size(), reliable ? ENET_PACKET_FLAG_RELIABLE : 0);
    if (enet_peer_send(m_peer, channel, p) < 0) enet_packet_destroy(p);
}

void Session::connect(const std::string& host, u16 port, const std::string& name, const std::string& password, bool simulateLag, bool local, Token hostKey) {
    disconnect();
    error.clear();
    wrongPassword = wantsPassword = false;
    m_name = name;
    m_password = password;
    m_local = local;
    m_hostKey = hostKey;
    m_simulateLag = simulateLag;
    m_address = host;
    m_port = port;
    m_resolved = {};
    state = State::Connecting;
    startConnection();
}

void Session::comeBack(const Place& p, const std::string& password, double secondsLeft) {
    connect(p.host, p.port, p.name, password, false);
    if (state != State::Connecting) return;
    place = p;
    state = State::Lost;
    m_deadline = m_now + secondsLeft;
}

void Session::startConnection() {
    m_connectStart = -1; // the clock starts with the next update
    ENetAddress addr{};
    if (!m_simulateLag && (m_resolved.port || enet_address_set_host_ip(&addr, m_address.c_str()) == 0)) {
        if (!m_resolved.port) m_resolved.host = addr.host, m_resolved.port = m_port;
        return openConnection(m_resolved);
    }
    // Looking up a host name can block for seconds, so do it in the background. Not with std::async: nobody should have to wait for it when giving up
    std::packaged_task<Resolved()> task([host = m_address, port = m_port, simulateLag = m_simulateLag, lagSettings = lag]() -> Resolved {
        Resolved r;
        try {
            if (simulateLag) {
                r.proxy = std::make_unique<LagProxy>(host, port, lagSettings);
                enet_address_set_host_ip(&r.addr, "127.0.0.1");
                r.addr.port = r.proxy->port();
            } else {
                if (enet_address_set_host(&r.addr, host.c_str()) < 0) r.error = "Cannot find the server \"" + host + "\". Check the address for typing errors.";
                r.addr.port = port;
            }
        } catch (const std::exception& e) {
            r.error = e.what();
        }
        return r;
    });
    m_resolving = task.get_future();
    std::thread(std::move(task)).detach();
}

void Session::openConnection(const ENetAddress& addr) {
    ENetAddress here{};
    enet_address_set_host_ip(&here, "127.0.0.1");
    m_host = enet_host_create(m_local ? &here : nullptr, 1, kChannels, 0, 0); // training stays within this computer
    if (!m_host) return fail("Cannot open a network socket.");
    m_host->maximumPacketSize = 2 * 1024 * 1024;
    m_peer = enet_host_connect(m_host, &addr, kChannels, kProtocolVersion);
    if (!m_peer) return fail("Cannot start the connection.");
    if (m_local) enet_peer_timeout(m_peer, 0, kLocalTimeout, kLocalTimeout);
    else enet_peer_timeout(m_peer, 0, kEnetTimeout, kEnetTimeout); // update() notices the silence earlier
    m_heardPackets = 0;
}

void Session::hangUp() {
    if (m_host) enet_host_destroy(m_host);
    m_host = nullptr;
    m_peer = nullptr;
    m_proxy.reset();
    m_resolving = {};
    m_welcome = false;
}

// The connection is gone. The match stays on the screen, but nothing in it goes on.
void Session::lose() {
    hangUp();
    if (state != State::Lost) {
        logInfo("lost the connection, trying to come back");
        state = State::Lost;
        // The server notices it after the same silence, and only then the time starts to run
        m_deadline = std::max(m_heardAt + kMaxSilence + place.seconds, m_now + 3);
        while (m_snaps.size() > 1) m_snaps.pop_front();
        if (!m_snaps.empty()) {
            for (ActorState& a : m_snaps.back().actors) a.cast = CastState::None;
            m_snaps.back().projectiles.clear();
        }
        self.cast = CastState::None;
        m_events.clear();
        m_flying.clear();
        m_ended.clear();
        ghosts.clear();
        ghostWalls.clear();
    }
    m_tryAt = m_now + 1;
}

void Session::close() {
    hangUp();
    place = {};
    everyone.clear();
    state = State::Offline;
    arena.reset();
    m_snaps.clear();
    m_events.clear();
    m_pending.clear();
    m_predicted.clear();
    m_rejected.clear();
    m_shownImpacts.clear();
    m_flying.clear();
    m_ended.clear();
    m_shownBolts.clear();
    m_wallBorn.clear();
    ghosts.clear();
    ghostWalls.clear();
    presentationLag = 0;
    lastDeath = {};
    roster = {};
    records = {};
    rules.reset();
    awards.clear();
    lines.clear();
    m_signals.clear();
    m_startsAt = -1;
}

void Session::fail(const std::string& why) {
    logInfo("connection ended: {}", why);
    close();
    error = why;
}

// Nobody waits for the goodbye: it is finished in update(). Without it the place would stay reserved
void Session::disconnect() {
    if (m_peer && state != State::Offline) {
        const bool answers = m_peer->state == ENET_PEER_STATE_CONNECTED || m_peer->state == ENET_PEER_STATE_DISCONNECT_LATER;
        enet_peer_disconnect(m_peer, kGoodbye);
        enet_host_flush(m_host);
        if (!m_local && (answers || m_proxy)) { // a server in this program has it already, and one that never answered will not do so now
            m_leaving.push_back({m_host, std::move(m_proxy), std::chrono::steady_clock::now() + std::chrono::seconds(2)});
            m_host = nullptr;
        }
    }
    close();
}

void Session::finishLeaving() {
    std::erase_if(m_leaving, [](Leaving& l) {
        bool done = std::chrono::steady_clock::now() > l.until;
        for (ENetEvent ev; !done && enet_host_service(l.host, &ev, 0) > 0;) {
            if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
            done = ev.type == ENET_EVENT_TYPE_DISCONNECT;
        }
        if (done) enet_host_destroy(l.host);
        return done;
    });
}

void Session::update(double now) {
    double dt = std::clamp(now - m_now, 0.0, 0.25);
    m_now = now;
    m_smooth *= float(std::exp(-dt * 12));
    finishLeaving();
    if (state == State::Offline) return;
    if (state == State::Lost && !m_host && !m_resolving.valid()) {
        if (now >= m_deadline) return fail("The connection could not be restored in time.");
        if (now < m_tryAt) return;
        startConnection();
    }
    if (m_connectStart < 0) m_connectStart = now;

    if (m_resolving.valid()) {
        if (m_resolving.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        Resolved r = m_resolving.get();
        if (!r.error.empty()) return state == State::Lost ? lose() : fail(r.error); // without a network no name can be found
        if (!m_simulateLag) m_resolved = r.addr;
        m_proxy = std::move(r.proxy);
        m_connectStart = now;
        openConnection(r.addr);
        if (!m_host) return;
    }

    // Anything that comes is a sign of life, also a mere answer to what we have sent
    auto listen = [&] {
        if (m_host && m_host->totalReceivedPackets != m_heardPackets) m_heardPackets = m_host->totalReceivedPackets, m_heardAt = now;
    };
    ENetEvent ev;
    while (m_host && enet_host_service(m_host, &ev, 0) > 0) {
        if (ev.type == ENET_EVENT_TYPE_CONNECT) {
            enet_peer_throttle_configure(m_peer, 5000, 32, 0);
            m_connectStart = m_heardAt = now; // from here on it may take a little longer
            if (state != State::Lost) state = State::Joining;
            HelloMsg h;
            h.name = m_name;
            h.password = m_password;
            h.token = place.token;
            h.magicks = m_knownMagicks = m_magicks;
            h.look = m_knownLook = m_look;
            h.hostKey = m_hostKey;
            send(h, kChControl, true);
        } else if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
            onPacket(ev.packet->data, ev.packet->dataLength);
            enet_packet_destroy(ev.packet);
        } else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) {
            m_peer = nullptr;
            bool reserved = state == State::Match && place.token && matchInfo.mode != Mode::Sandbox;
            if (error.empty() && (state == State::Lost || reserved)) lose();
            else fail(!error.empty() ? error : state == State::Connecting ? kNoAnswer : "Lost the connection to the server.");
        }
    }
    listen();
    if ((m_magicks != m_knownMagicks || m_look != m_knownLook) && (state == State::Lobby || state == State::Match)) {
        MagicksMsg m;
        m.magicks = m_knownMagicks = m_magicks;
        m.look = m_knownLook = m_look;
        send(m, kChControl, true);
    }
    if ((state == State::Connecting || state == State::Joining) && now - m_connectStart > 8) fail(kNoAnswer);
    if (!m_local && (state == State::Match || state == State::Lobby) && now - m_heardAt > kMaxSilence) {
        if (state == State::Lobby || !place.token || matchInfo.mode == Mode::Sandbox) return fail("Lost the connection to the server.");
        lose();
    }
    if (state == State::Lost && m_host && now - m_connectStart > (m_peer && m_peer->state == ENET_PEER_STATE_CONNECTED ? 8 : 3)) lose(); // try once more
}

void Session::onPacket(const u8* data, size_t n) {
    if (n == 0) return;
    switch (Msg(data[0])) {
    case Msg::Reject:
        if (auto m = decode<RejectMsg>(data, n)) { // the disconnect follows
            error = m->reason;
            wrongPassword = error == kWrongPassword;
            wantsPassword = wrongPassword || error.starts_with("This server needs a password");
            if (m->version < kProtocolVersion) error = "This server runs an older version of Wizzwar than you. Ask its host to update it."; // older servers say it with numbers
            if (m->version > kProtocolVersion) error = "This server runs a newer version of Wizzwar than you. Update your game to play here.";
        }
        break;
    case Msg::Welcome:
        if (auto m = decode<WelcomeMsg>(data, n)) {
            slot = m->slot;
            serverName = plainText(m->serverName, 64);
            try {
                rules = std::make_unique<GameData>(parseGameData(m->balance));
            } catch (const std::exception& e) {
                logInfo("the rules of this server cannot be shown: {}", e.what()); // the start of a match says so to the player
            }
            serverMaps = std::move(m->maps);
            place = {m_address, m_name, m_port, m->token, m->reconnectSeconds, !m_password.empty()};
            if (state == State::Lost) m_welcome = true; // the roster or the match says where we are
            else state = State::Lobby;
        }
        break;
    case Msg::Roster:
        if (auto m = decode<RosterMsg>(data, n)) {
            roster = std::move(*m);
            for (const RosterEntry& p : roster.players) {
                std::erase_if(everyone, [&](const RosterEntry& o) { return o.slot == p.slot; });
                everyone.push_back(p);
            }
            const RosterEntry* mine = me();
            const bool playing = roster.inMatch && mine && mine->playing;
            m_startsAt = roster.startsIn == kNoCountdown || roster.inMatch ? -1 : m_now + roster.startsIn / 1000.0;
            if (!playing && (state == State::Match || (state == State::Lost && m_welcome))) {
                state = State::Lobby;
                arena.reset();
                m_snaps.clear();
                m_events.clear();
                ghosts.clear();
            }
        }
        break;
    case Msg::Records:
        if (auto m = decode<RecordsMsg>(data, n)) records = std::move(*m);
        break;
    case Msg::MatchStart:
        if (auto m = decode<MatchStartMsg>(data, n)) onMatchStart(std::move(*m));
        break;
    case Msg::Snapshot:
        if (auto m = decode<SnapshotMsg>(data, n)) onSnapshot(std::move(*m));
        break;
    case Msg::Events:
        if (auto m = decode<EventsMsg>(data, n); m && state == State::Match && m->matchId == matchInfo.matchId) {
            m_events.insert(m_events.end(), m->events.begin(), m->events.end());
            for (const GameEvent& e : m->events) {
                if (e.type == EventType::Death) lastDeath = e;
                if (e.type == EventType::Impact) onImpact(e);
            }
        }
        break;
    case Msg::Awards:
        if (auto m = decode<AwardsMsg>(data, n); m && state == State::Match && m->matchId == matchInfo.matchId) awards = std::move(m->awards), lines = std::move(m->lines), fought = m->seconds;
        break;
    case Msg::Signal:
        if (auto m = decode<SignalMsg>(data, n); m && state == State::Match && m->matchId == matchInfo.matchId && m_signals.size() < 64) m_signals.push_back(*m);
        break;
    default: break;
    }
}

void Session::onMatchStart(MatchStartMsg&& m) {
    records.place = kNoPlace;
    try {
        if (mapChecksum(m.mapJson) != m.mapSum) throw std::runtime_error("the map \"" + m.mapId + "\" arrived damaged");
        gd = std::make_unique<GameData>(parseGameData(m.balance));
        rules = std::make_unique<GameData>(*gd); // the files on the server may have changed since we joined
        arena = std::make_shared<Arena>(parseArena(m.mapId, m.mapJson));
    } catch (const std::exception& e) {
        return fail(std::string("The server sent data this version cannot use: ") + e.what());
    }
    m.mapJson.clear();
    m.balance.clear();
    slot = m.slot; // another one if we took over from a bot
    matchInfo = std::move(m);
    ++matchCounter;
    awards.clear();
    lines.clear();
    m_signals.clear();
    m_startsAt = -1;
    state = State::Match;
    m_snaps.clear();
    m_events.clear();
    m_pending.clear();
    m_predicted.clear();
    m_rejected.clear();
    m_shownImpacts.clear();
    m_flying.clear();
    m_ended.clear();
    m_shownBolts.clear();
    m_wallBorn.clear();
    ghosts.clear();
    ghostWalls.clear();
    presentationLag = 0;
    lastDeath = {};
    m_seq = 0;
    m_haveClock = false;
    self = m_prevSelf = {};
    m_smooth = {};
}

std::vector<vec2> Session::otherWizards() const {
    std::vector<vec2> v;
    if (!m_snaps.empty())
        for (const ActorState& a : m_snaps.back().actors)
            if (a.id != slot && (a.status & StAlive)) v.push_back(a.pos);
    return v;
}
u32 Session::newestSet(bool mines, u32 before) const {
    u32 cast = 0;
    for (const GhostWall& g : ghostWalls)
        if (g.inputSeq < before && isShield(g.look.kind) != mines) cast = std::max(cast, g.castSeq);
    return cast;
}
// before: only count our own unconfirmed walls that an input older than this one raised
std::vector<Obb> Session::walls(u32 before) const {
    std::vector<Obb> v;
    const u32 newest = newestSet(false, before);
    if (!m_snaps.empty())
        for (const StructureState& s : m_snaps.back().structures)
            if (s.kind == StructureKind::SolidWall && !(newest && s.owner == slot)) v.push_back(s.box);
    for (const GhostWall& g : ghostWalls)
        if (newest && g.castSeq == newest && g.look.kind == StructureKind::SolidWall) v.push_back(g.look.box);
    return v;
}

void Session::onSnapshot(SnapshotMsg&& s) {
    if (state != State::Match || s.matchId != matchInfo.matchId) return;
    if (!m_snaps.empty() && s.tick <= m_snaps.back().tick) return; // out of order

    double sample = double(s.tick) - m_now * kTickRate;
    if (!m_haveClock || std::abs(sample - m_clockOffset) > 30) m_clockOffset = sample;
    else m_clockOffset += (sample - m_clockOffset) * 0.05;
    m_haveClock = true;

    m_snaps.push_back(std::move(s));
    while (m_snaps.size() > 75) m_snaps.pop_front();
    const SnapshotMsg& snap = m_snaps.back();

    // Rewind to the server's state, then replay every input it has not seen yet.
    while (!m_pending.empty() && m_pending.front().seq <= snap.ackSeq) m_pending.pop_front();
    std::erase_if(m_predicted, [&](const Predicted& p) {
        if (p.inputSeq > snap.ackSeq) return false;
        if (snap.self.castSeq < p.castSeq) { // the server has seen that input and did not cast
            m_rejected.push_back(p.castSeq);
            std::erase_if(ghosts, [&](const Ghost& g) { return g.castSeq == p.castSeq; });
            std::erase(m_shownBolts, p.castSeq);
            m_wallBorn.erase(p.castSeq);
        }
        return true;
    });
    std::erase_if(ghostWalls, [&](const GhostWall& g) { return g.inputSeq <= snap.ackSeq; }); // the snapshot shows the real ones, if there are any
    m_lead += (float(m_pending.size()) - m_lead) * (m_snaps.size() < 3 ? 1.f : 0.1f);
    for (const ProjectileState& p : snap.projectiles)
        if (p.owner != slot && !flying(p.owner, p.castSeq, p.index)) takeOff(p, snap.tick, snap);
    for (Flying& f : m_flying)
        if (f.gone > 1e17 && std::none_of(snap.projectiles.begin(), snap.projectiles.end(), [&](const ProjectileState& p) { return p.owner == f.look.owner && p.castSeq == f.look.castSeq && p.index == f.look.index; })) f.gone = snap.tick;
    std::erase_if(m_flying, [&](const Flying& f) { return f.gone + 2 * kTickRate < double(snap.tick); });
    vec2 before = self.pos;
    bool wasAlive = self.alive;
    PlayerCore prev = snap.self;
    self = snap.self;
    std::vector<CastEvent> casts;
    m_others = otherWizards();
    std::vector<Obb> w;
    for (InputCmd in : m_pending) {
        // Every input meets the walls that stood when it was made
        if (in.seq == m_pending.front().seq || !ghostWalls.empty()) w = walls(in.seq);
        prev = self;
        maskInput(in, snap.phase);
        casts.clear();
        stepCore(self, in, {*gd, *arena, w, m_others}, casts);
        for (const CastEvent& c : casts) applySwap(m_others, c);
        tickCoreStatus(self);
    }
    vec2 error = before - self.pos;
    m_lastCorrection = glm::length(error);
    resumeGhosts(snap);
    m_prevSelf = prev;
    m_prevSelf.pos = m_pending.empty() ? self.pos : prev.pos;
    if (!wasAlive || m_lastCorrection > 3) m_smooth = {}; // respawn or teleport: jump
    else m_smooth += error;
}

std::vector<CastEvent> Session::step(InputCmd in) {
    std::vector<CastEvent> casts;
    if (state != State::Match || m_snaps.empty() || watching()) return casts;
    in.seq = ++m_seq;
    in.viewTick = u32(std::max(0.0, renderTick() + 0.5));
    // Predict with exactly the precision the server will receive
    in.aim = glm::round(glm::clamp(in.aim, vec2(-127), vec2(127)) * 256.f) / 256.f;
    m_pending.push_back(in);
    if (m_pending.size() > 120) m_pending.pop_front();

    InputsMsg msg;
    msg.matchId = matchInfo.matchId;
    size_t n = std::min<size_t>(m_pending.size(), kMaxInputsPerPacket);
    msg.cmds.assign(m_pending.end() - long(n), m_pending.end());
    send(msg, kChState, false);
    enet_host_flush(m_host);

    m_prevSelf = self;
    maskInput(in, m_snaps.back().phase);
    auto w = walls();
    stepCore(self, in, {*gd, *arena, w, m_others}, casts);
    tickCoreStatus(self);
    for (const CastEvent& c : casts) {
        if (c.kind == CastKind::Fail) continue;
        applySwap(m_others, c);
        m_predicted.push_back({c.seq, in.seq});
        if (c.kind == CastKind::Structure || raisesCircle(c)) predictStructure(c, in.seq);
        if (c.kind == CastKind::Lightning) predictLightning(c);
        if (c.kind == CastKind::Magick && (c.magick == Magick::Teleport || c.magick == Magick::Swap)) m_prevSelf.pos = self.pos;
        if (c.kind != CastKind::Projectile) continue;
        auto shots = projectileShots(c, *gd);
        for (size_t i = 0; i < shots.size(); ++i)
            ghosts.push_back({c.seq, u8(i), shots[i].kind, c.spell, shots[i].pos, shots[i].vel, shots[i].radius, shots[i].life});
    }
    stepGhosts();
    watchIncoming();
    return casts;
}

void Session::predictStructure(const CastEvent& c, u32 inputSeq) {
    StructurePlan plan = planStructure(c.spell, c.pos, c.facing, raisesCircle(c), *gd, *arena, matchInfo.mode == Mode::Capture);
    m_wallBorn[c.seq] = m_now;
    while (m_wallBorn.size() > 64) m_wallBorn.erase(m_wallBorn.begin());
    for (size_t i = 0; i < plan.boxes.size(); ++i) {
        StructureState s;
        s.owner = slot;
        s.kind = plan.kind;
        s.spell = plan.spell;
        s.box = plan.boxes[i];
        s.castSeq = c.seq;
        s.index = u8(i);
        ghostWalls.push_back({c.seq, inputSeq, s, m_now});
    }
}

// Uses the positions on our screen, which is where the server will look for the targets too.
void Session::predictLightning(const CastEvent& c) {
    std::vector<LightningTarget> targets;
    for (const ActorState& a : view(1).actors)
        if (a.id != slot && (a.status & StAlive)) targets.push_back({a.id, a.pos, gd->foeSize(a.foe, a.aspect)});
    for (const LightningBolt& b : planLightning(c, *gd, *arena, walls(), targets)) {
        GameEvent e;
        e.type = EventType::Bolt;
        e.actor = slot;
        e.other = b.target;
        e.pos = b.from;
        e.pos2 = b.to;
        e.elems = c.spell;
        e.castSeq = c.seq;
        m_events.push_back(e);
    }
    m_shownBolts.push_back(c.seq);
    if (m_shownBolts.size() > 32) m_shownBolts.erase(m_shownBolts.begin());
}

static std::vector<LightningTarget> targetsFor(const WorldView& v, u8 slot, const GameData& gd) {
    std::vector<LightningTarget> all;
    for (const ActorState& a : v.actors)
        if (a.id != slot && (a.status & StAlive)) all.push_back({a.id, a.pos, gd.foeSize(a.foe, a.aspect)});
    return all;
}

void Session::stepGhosts() {
    if (ghosts.empty()) return;
    const std::vector<Obb> w = walls();
    const std::vector<LightningTarget> others = targetsFor(view(1), slot, *gd);
    for (Ghost& g : ghosts) {
        if (g.hidden) g.hiddenFor += kDt;
        else flyGhost(g, w, others);
    }
    std::erase_if(ghosts, [](const Ghost& g) { return g.hiddenFor > 1.5f; });
}

// Stops at whatever it hits on this screen and waits for the server's verdict
void Session::flyGhost(Ghost& g, const std::vector<Obb>& w, const std::vector<LightningTarget>& others) {
    std::vector<LightningTarget> targets = others;
    std::erase_if(targets, [&](const LightningTarget& t) { return t.id == g.missed; });
    const Flight f = flyOn(g.pos, g.vel, g.radius, *gd, *arena, w, targets);
    g.life -= kDt;
    if (!f.stop && g.life > 0) {
        g.pos += g.vel * kDt;
        return;
    }
    const float speed = glm::length(g.vel);
    g.pos += g.vel / speed * f.dist;
    g.hidden = true;
    g.hiddenFor = 0;
    g.victim = f.victim;
    g.atWizard = f.victim != kNoActor;
    if (g.atWizard) return;
    // Walls do not move, so there is no need to wait: burst right away
    GameEvent e;
    e.type = EventType::Impact;
    e.actor = slot;
    e.pos = g.pos;
    e.pos2 = g.vel / speed;
    e.a = g.kind == ProjectileKind::Rock ? 1 + glm::clamp((speed - gd->rock.speedMin) / std::max(0.1f, gd->rock.speedMax - gd->rock.speedMin), 0.f, 1.f) : 0.f;
    e.elems = g.spell;
    e.castSeq = g.castSeq;
    e.value = g.index;
    m_events.push_back(e);
    m_shownImpacts.push_back({g.castSeq, g.index});
    if (m_shownImpacts.size() > 64) m_shownImpacts.erase(m_shownImpacts.begin());
}

void Session::resumeGhosts(const SnapshotMsg& snap) {
    std::vector<Obb> w;
    std::vector<LightningTarget> others;
    for (Ghost& g : ghosts) {
        if (!g.hidden) continue;
        const float speed = glm::length(g.vel);
        const vec2 dir = g.vel / speed;
        for (const ProjectileState& p : snap.projectiles) {
            if (p.owner != slot || p.castSeq != g.castSeq || p.index != g.index || glm::dot(p.pos - g.pos, dir) < 0.6f) continue;
            if (w.empty() && others.empty()) w = walls(), others = targetsFor(view(1), slot, *gd);
            const int ticks = std::max(0, int(std::lround((glm::dot(g.pos - p.pos, dir) / speed + g.hiddenFor) / kDt))); // from there to where it would be by now
            std::erase(m_shownImpacts, std::pair{g.castSeq, g.index});
            g.life -= std::max(0.f, g.hiddenFor - float(ticks) * kDt);
            g.missed = g.victim;
            g.pos = p.pos;
            g.hidden = g.atWizard = false;
            g.hiddenFor = 0;
            for (int i = 0; i < ticks && !g.hidden; ++i) flyGhost(g, w, others);
            break;
        }
    }
}

// Our own wizard is ahead of the server and the others are behind it. Whatever comes at us is drawn where it will be when our steps
// arrive there, so that a step aside on this screen is one on the server too. All the rest flies together with the other wizards.
float Session::nearUs(vec2 hand, vec2 dir) const {
    if (!self.alive) return 0;
    const vec2 to = self.pos - hand;
    return (1 - glm::smoothstep(2.5f, 4.5f, std::abs(cross2(dir, to)))) * glm::smoothstep(-0.5f, 1.f, glm::dot(to, dir));
}

Session::Flying* Session::flying(u8 owner, u32 castSeq, int index) {
    auto it = std::find_if(m_flying.begin(), m_flying.end(), [&](const Flying& f) { return f.look.owner == owner && f.look.castSeq == castSeq && f.look.index == index; });
    return it == m_flying.end() ? nullptr : &*it;
}

void Session::takeOff(ProjectileState look, u32 tick, const SnapshotMsg& snap) {
    const float speed = glm::length(look.vel);
    if (speed < 0.01f) return;
    Flying f{look, tick, look.pos, look.vel / speed, 0};
    for (const ActorState& a : snap.actors)
        if (a.id == look.owner) f.flown = glm::clamp(glm::dot(look.pos - a.pos, f.dir) - 0.9f, 0.f, 12.f);
    f.hand -= f.dir * f.flown;
    f.atUs = nearUs(f.hand, f.dir);
    f.start = std::max(double(tick), drawnTick(f.atUs));
    f.ahead = f.flown + float((f.start - tick) * double(kDt)) * speed;
    m_flying.push_back(f);
}

// The push of a hit is felt before the rock is there on the screen: it follows us
float Session::endOf(const Flying& f) const {
    if (!f.onUs || !self.alive) return f.end;
    const vec2 to = self.pos - f.hand;
    const float reach = gd->wizard.radius + (f.look.kind == ProjectileKind::Rock ? gd->rock.radius : gd->shards.radius), side = cross2(f.dir, to);
    return glm::clamp(glm::dot(to, f.dir) - std::sqrt(std::max(0.f, reach * reach - side * side)), f.end, f.end + 4); // a teleport is too far
}

float Session::drawnAt(const Flying& f, double tick) const {
    constexpr double kCatchUp = 7; // ticks
    const float flown = f.flown + float((tick - f.tick) * double(kDt)) * glm::length(f.look.vel) - f.ahead * float(glm::clamp(1 - (tick - f.start) / kCatchUp, 0.0, 1.0));
    return f.end >= 0 ? std::min(flown, endOf(f)) : flown;
}

void Session::onImpact(const GameEvent& e) {
    if (e.actor == slot || m_snaps.empty()) return;
    Flying* f = flying(e.actor, e.castSeq, e.value);
    if (!f) { // so short that no snapshot had it
        ProjectileState p;
        p.id = u16(30000 + (e.castSeq * 16 + e.value + e.actor * 1000) % 10000);
        p.owner = e.actor;
        p.kind = e.a > 0.5f ? ProjectileKind::Rock : ProjectileKind::Shard;
        p.spell = e.elems;
        p.pos = e.pos;
        p.vel = e.pos2 * (e.a > 0.5f ? glm::mix(gd->rock.speedMin, gd->rock.speedMax, glm::clamp(e.a - 1, 0.f, 1.f)) : gd->shards.speedMax);
        p.castSeq = e.castSeq;
        p.index = u8(e.value);
        takeOff(p, e.tick, m_snaps.back());
        f = flying(e.actor, e.castSeq, e.value);
    }
    if (f) f->end = std::max(0.f, glm::dot(e.pos - f->hand, f->dir)), f->onUs = e.other == slot;
}

void Session::watchIncoming() {
    if (!self.alive) return;
    for (Flying& f : m_flying) {
        f.atUs = nearUs(f.hand, f.dir);
        const double tick = drawnTick(f.atUs);
        if (f.burst || f.touched >= 0 || tick < f.start) continue;
        const float radius = f.look.kind == ProjectileKind::Rock ? gd->rock.radius : gd->shards.radius, at = drawnAt(f, tick);
        if (glm::length(f.hand + f.dir * at - self.pos) < radius + gd->wizard.radius) f.touched = tick, f.at = at;
    }
}

void Session::drawFlying(WorldView& v, const SnapshotMsg& a) const {
    for (const Flying& f : m_flying) {
        const double tick = drawnTick(f.atUs);
        if (f.burst || tick < double(f.tick) || (f.end < 0 && tick > f.gone)) continue;
        const bool waits = f.touched >= 0 && tick < f.touched + double(m_lead) + 5;
        ProjectileState p = f.look;
        p.pos = f.hand + f.dir * (waits ? f.at : drawnAt(f, tick));
        v.projectiles.push_back(p);
        if (f.tick > a.tick) // it has left the hand of someone who is still shown with it
            for (ActorState& x : v.actors)
                if (x.id == p.owner && x.cast == CastState::Charging) x.cast = CastState::None;
    }
}

double Session::renderTick() const { return m_now * kTickRate + m_clockOffset - kInterpTicks - presentationLag * kTickRate; }

WorldView Session::view(float alpha) const {
    WorldView v;
    if (m_snaps.empty()) return v;
    double rt = renderTick();
    const SnapshotMsg *a = &m_snaps.front(), *b = nullptr;
    for (const SnapshotMsg& s : m_snaps) {
        if (double(s.tick) <= rt) a = &s;
        else {
            b = &s;
            break;
        }
    }
    if (a == b) b = nullptr;
    float t = b ? float(glm::clamp((rt - a->tick) / double(b->tick - a->tick), 0.0, 1.0)) : 0.f;
    float since = float(glm::clamp((rt - a->tick) * double(kDt), 0.0, 0.1));

    const SnapshotMsg& now = m_snaps.back();
    v.phase = now.phase;
    v.timer = now.timer;
    v.safeRadius = now.safeRadius;
    v.respawnIn = now.respawnIn;
    v.round = now.round;
    v.winner = now.winner;
    v.foesLeft = now.foesLeft;
    v.felled = now.felled;
    v.group = now.group;
    v.twist = now.twist;
    v.teamScore[0] = now.teamScore[0];
    v.teamScore[1] = now.teamScore[1];
    v.points = now.points;

    v.actors = a->actors;
    for (ActorState& x : v.actors) {
        if (x.id == slot || !b) continue;
        for (const ActorState& y : b->actors)
            if (y.id == x.id && glm::length(y.pos - x.pos) < 3) { // further means teleport or respawn
                x.pos = glm::mix(x.pos, y.pos, t);
                x.facing += wrapAngle(y.facing - x.facing) * t;
                if (x.cast == y.cast) x.castTime = glm::mix(x.castTime, y.castTime, t);
            }
    }
    // Ourselves: newest health and statuses, predicted everything else.
    std::erase_if(v.actors, [&](const ActorState& x) { return x.id == slot; });
    for (const ActorState& y : now.actors)
        if (y.id == slot) {
            ActorState me = y;
            me.pos = glm::mix(m_prevSelf.pos, self.pos, alpha) + m_smooth;
            me.facing = m_prevSelf.facing + wrapAngle(self.facing - m_prevSelf.facing) * alpha;
            me.queue = self.queue;
            me.spell = self.spell;
            me.cast = self.cast;
            me.castTime = self.castTime;
            v.actors.push_back(me);
        }

    for (ProjectileState p : a->projectiles) { // ours without a ghost: the connection was gone for a moment
        if (p.owner != slot || std::any_of(ghosts.begin(), ghosts.end(), [&](const Ghost& g) { return g.castSeq == p.castSeq && g.index == p.index; })) continue;
        if (std::any_of(m_ended.begin(), m_ended.end(), [&](const Ended& e) { return e.owner == slot && e.castSeq == p.castSeq && e.index == p.index && e.tick > a->tick; })) continue;
        p.pos += p.vel * since;
        v.projectiles.push_back(p);
    }
    drawFlying(v, *a);
    for (const Ghost& g : ghosts)
        if (!g.hidden || (g.atWizard && g.hiddenFor < 0.25f)) {
            ProjectileState p;
            p.id = u16(40000 + g.castSeq % 1000 * 20 + g.index);
            p.owner = slot;
            p.kind = g.kind;
            p.spell = g.spell;
            p.pos = g.hidden ? g.pos : g.pos + g.vel * (alpha - 1) * kDt;
            p.vel = g.vel;
            p.castSeq = g.castSeq;
            p.index = g.index;
            v.projectiles.push_back(p);
        }
    // Our own walls: the newest state, and as old as they look here. Everyone else's: together with their wizards.
    for (StructureState s : a->structures) {
        if (s.owner == slot) continue;
        if (b && s.kind == StructureKind::Barrier) // a Bulwark carries theirs along
            for (const StructureState& y : b->structures)
                if (y.id == s.id) s.box.pos = glm::mix(s.box.pos, y.box.pos, t), s.box.angle += wrapAngle(y.box.angle - s.box.angle) * t;
        v.structures.push_back(s);
    }
    auto own = [&](StructureState s) {
        if (auto it = m_wallBorn.find(s.castSeq); it != m_wallBorn.end()) s.age = float(m_now - it->second);
        s.id = u16(50000 + s.castSeq % 900 * 16 + s.index); // the same before and after the server has confirmed it
        v.structures.push_back(s);
    };
    const u32 wall = newestSet(false), mines = newestSet(true);
    for (const StructureState& s : now.structures)
        if (s.owner == slot && !(wall && isShield(s.kind)) && !(mines && s.kind == StructureKind::Mine)) s.castSeq ? own(s) : v.structures.push_back(s); // what a mine left behind is not predicted
    for (const GhostWall& g : ghostWalls)
        if (g.castSeq == (isShield(g.look.kind) ? wall : mines)) own(g.look);
    return v;
}

std::vector<GameEvent> Session::takeEvents() {
    std::vector<GameEvent> due;
    double rt = renderTick();
    // The server knows how a rock ends before it gets there on this screen. What it did waits until then
    auto flies = [&](const GameEvent& e) {
        if (e.type != EventType::Impact || e.tick == 0) return false; // tick 0 = our own prediction
        if (e.actor == slot) return double(e.tick) > rt && std::any_of(ghosts.begin(), ghosts.end(), [&](const Ghost& g) { return !g.hidden && g.castSeq == e.castSeq && g.index == e.value; });
        const Flying* f = flying(e.actor, e.castSeq, e.value);
        if (!f || f->touched >= 0) return false;
        const double tick = drawnTick(f->atUs);
        return tick < f->start || drawnAt(*f, tick) < endOf(*f) - 0.05f;
    };
    struct Later { u32 tick; u8 owner, victim; };
    std::vector<Later> later;
    for (const GameEvent& e : m_events)
        if (flies(e)) later.push_back({e.tick, e.actor, e.other});
    std::erase_if(m_events, [&](GameEvent& e) {
        if (flies(e) || (e.type != EventType::Cast && e.type != EventType::Impact && std::any_of(later.begin(), later.end(), [&](const Later& l) { return l.tick == e.tick && (l.owner == e.other || l.victim == e.actor); }))) return false;
        // Anything involving us is shown at once; other wizards' events wait for their moment on screen.
        const bool thrown = e.type == EventType::Cast && e.value == u16(CastKind::Projectile);
        if (e.actor != slot && e.other != slot && e.type != EventType::Impact && double(e.tick) > (thrown ? drawnTick(nearUs(e.pos, dirFromAngle(e.a))) : rt)) return false;
        if (e.type == EventType::Impact && e.tick > 0) {
            if (Flying* f = e.actor == slot ? nullptr : flying(e.actor, e.castSeq, e.value)) {
                f->burst = true;
                if (f->onUs) e.pos = f->hand + f->dir * std::max(f->at, endOf(*f));
            }
            if (e.actor == slot) m_ended.push_back({slot, u8(e.value), e.castSeq, e.tick});
            if (m_ended.size() > 64) m_ended.erase(m_ended.begin());
        }
        if (e.type == EventType::Bolt && e.actor == slot && e.tick > 0 && std::find(m_shownBolts.begin(), m_shownBolts.end(), e.castSeq) != m_shownBolts.end()) return true; // already drawn
        if (e.type == EventType::Impact && e.actor == slot && e.tick > 0) { // tick 0 = our own prediction
            std::erase_if(ghosts, [&](const Ghost& g) { return g.castSeq == e.castSeq && g.index == e.value; });
            if (e.other == kNoActor && std::erase(m_shownImpacts, std::pair{e.castSeq, u8(e.value)})) return true; // already shown
        }
        due.push_back(e);
        return true;
    });
    return due;
}

std::vector<u32> Session::takeRejectedCasts() { return std::exchange(m_rejected, {}); }

void Session::setTeam(int team) {
    SetTeamMsg m;
    m.team = u8(team);
    send(m, kChControl, true);
}
void Session::voteBots(u8 bots, BotLevel level) {
    BotVoteMsg m;
    m.bots = bots;
    m.level = level;
    send(m, kChControl, true);
}
void Session::vote(const std::string& map, u8 mode, bool rematch) {
    VoteMsg m;
    m.map = map;
    m.mode = mode;
    m.rematch = rematch;
    send(m, kChControl, true);
}
void Session::setReady(bool ready) {
    SetReadyMsg m;
    m.ready = ready;
    send(m, kChControl, true);
}
void Session::joinMatch() {
    SetReadyMsg m;
    m.ready = kJoinMatch;
    send(m, kChControl, true);
}
void Session::watch(bool on) {
    WatchMsg m;
    m.on = on;
    send(m, kChControl, true);
}
void Session::toLobby() {
    SetReadyMsg m;
    m.ready = kToLobby;
    send(m, kChControl, true);
}
void Session::kick(u8 id) {
    KickMsg m;
    m.slot = id;
    send(m, kChControl, true);
}
void Session::setup(const SetupMsg& m) { send(m, kChControl, true); }
void Session::shuffleTeams() { send(ShuffleMsg{}, kChControl, true); }
void Session::signal(Signal kind, vec2 pos) {
    SignalMsg m;
    m.matchId = matchInfo.matchId;
    m.kind = kind;
    m.pos = pos;
    send(m, kChControl, true);
}
std::vector<SignalMsg> Session::takeSignals() { return std::exchange(m_signals, {}); }
void Session::leaveSandbox() { send(LeaveSandboxMsg{}, kChControl, true); }
void Session::training(const TrainingOptions& o, int reset) {
    TrainingMsg m;
    m.dummies = u8(glm::clamp(o.dummies, 0, kMaxDummies));
    m.mode = o.mode;
    m.cooldowns = o.cooldowns;
    m.spell = o.spell;
    m.comeBack = o.comeBack;
    m.foe = o.foe;
    m.bot = o.bot;
    m.reset = u8(reset);
    send(m, kChControl, true);
}

NetStats Session::stats() const {
    NetStats s;
    if (m_peer) {
        s.ping = int(m_peer->roundTripTime);
        s.loss = float(m_peer->packetLoss) / float(ENET_PEER_PACKET_LOSS_SCALE);
    }
    s.correction = m_lastCorrection;
    s.pending = int(m_pending.size());
    return s;
}

const RosterEntry* Session::me() const {
    for (const RosterEntry& p : roster.watchers)
        if (p.slot == slot) return &p;
    return player(slot);
}
const RosterEntry* Session::known(u8 id) const {
    for (const RosterEntry& p : everyone)
        if (p.slot == id) return &p;
    return nullptr;
}
const RosterEntry* Session::player(u8 id) const {
    for (const RosterEntry& p : roster.players)
        if (p.slot == id) return &p;
    return nullptr;
}

} // namespace wz
