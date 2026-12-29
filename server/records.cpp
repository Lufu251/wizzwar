#include "records.hpp"
#include "find.hpp"
#include "log.hpp"
#include <algorithm>
#include <fstream>

namespace wz {

namespace fs = std::filesystem;

static std::vector<std::string> sorted(std::vector<std::string> v) {
    std::sort(v.begin(), v.end());
    return v;
}
// Behind everything that is at least as good: whoever was there first stays in front
static int insert(std::vector<NightRecord>& list, NightRecord r) {
    const auto same = std::find_if(list.begin(), list.end(), [&](const NightRecord& o) { return o.bots == r.bots && sorted(o.names) == sorted(r.names); });
    if (same != list.end()) {
        if (!r.beats(*same)) return -1;
        list.erase(same);
    }
    const auto at = std::find_if(list.begin(), list.end(), [&](const NightRecord& o) { return r.beats(o); });
    const int place = int(at - list.begin());
    if (place >= kNightsKept) return -1;
    list.insert(at, std::move(r));
    if (list.size() > size_t(kNightsKept)) list.pop_back();
    return place;
}

NightBook::NightBook(fs::path file) : m_file(std::move(file)) {
    std::error_code ec;
    if (!fs::exists(m_file, ec)) return;
    try {
        read();
    } catch (const std::exception& e) {
        for (auto& l : m_best) l.clear();
        fs::path aside = m_file;
        aside += ".damaged";
        for (int i = 2; fs::exists(aside, ec); ++i) aside = m_file, aside += std::format(".damaged{}", i);
        fs::rename(m_file, aside, ec);
        m_writes = !ec; // never over something that somebody may still want to repair
        logInfo("night records: {}. {}", e.what(), ec ? "Nothing new will be written" : "The file is now " + aside.string());
    }
}

void NightBook::read() {
    const json j = parseJson(readTextFile(m_file), m_file.string());
    if (j.value("format", 0) != 1) throw std::runtime_error("unknown format");
    const json& nights = child(j, "nights");
    for (int n = 1; n <= kMaxPlayers; ++n) {
        const json list = nights.value(std::to_string(n), json::array());
        if (!list.is_array()) throw std::runtime_error("\"nights\" is damaged");
        for (const json& o : list) {
            NightRecord r;
            r.wave = u16(num(o, "wave", 1, 65535));
            r.felled = u16(num(o, "defeated", 0, 65535));
            r.seconds = u16(num(o, "seconds", 0, 65535));
            r.bots = u8(num(o, "bots", 0, kMaxPlayers));
            r.date = plainText(o.value("date", ""), 10);
            for (const json& name : child(o, "names"))
                if (r.names.size() < size_t(kMaxPlayers)) r.names.push_back(cleanName(name.get<std::string>()));
            if (!r.names.empty()) insert(m_best[size_t(n - 1)], std::move(r));
        }
    }
}

int NightBook::add(int wizards, NightRecord r) {
    if (wizards < 1 || wizards > kMaxPlayers || r.names.empty() || r.wave < 1) return -1;
    const int place = insert(m_best[size_t(wizards - 1)], std::move(r));
    if (place < 0 || !m_writes) return place;
    json j = {{"format", 1}, {"nights", json::object()}};
    for (size_t n = 0; n < m_best.size(); ++n)
        for (const NightRecord& o : m_best[n]) j["nights"][std::to_string(n + 1)].push_back({{"wave", o.wave}, {"defeated", o.felled}, {"seconds", o.seconds}, {"bots", o.bots}, {"date", o.date}, {"names", o.names}});
    std::lock_guard lock(m_mutex);
    m_waiting = j.dump(1, '\t', false, json::error_handler_t::replace) + "\n";
    if (!m_thread.joinable()) m_thread = std::thread([this] { work(); });
    m_wake.notify_one();
    return place;
}
void NightBook::finish() {
    std::unique_lock lock(m_mutex);
    m_idle.wait(lock, [&] { return !m_waiting && !m_busy; });
}
NightBook::~NightBook() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
        m_wake.notify_one();
    }
    if (m_thread.joinable()) m_thread.join();
}

void NightBook::work() {
    std::unique_lock lock(m_mutex);
    while (true) {
        m_wake.wait(lock, [&] { return m_stop || m_waiting; });
        if (!m_waiting) return;
        const std::string text = std::move(*m_waiting);
        m_waiting.reset();
        m_busy = true;
        lock.unlock();
        // First under another name, so that the old lists stay until the new ones are complete
        std::error_code ec;
        if (m_file.has_parent_path()) fs::create_directories(m_file.parent_path(), ec);
        fs::path half = m_file;
        half += ".part";
        bool written = false;
        {
            std::ofstream f(half, std::ios::binary);
            f << text;
            f.close();
            written = bool(f);
        }
        if (written) fs::rename(half, m_file, ec);
        if (!written || ec) {
            logInfo("night records: cannot write {}", m_file.string());
            fs::remove(half, ec);
        }
        lock.lock();
        m_busy = false;
        m_idle.notify_all();
    }
}

} // namespace wz
