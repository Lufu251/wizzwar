// The launcher without window and network: releases, packages, updates that keep what is the player's, repairs, interruptions
#include "test.hpp"
#include "install.hpp"
#include "sha256.hpp"
#include "system.hpp"
#include "updater.hpp"
#include <chrono>
#include <miniz.h>
#include <random>
using namespace wz::launcher;
namespace fs = std::filesystem;

namespace {
struct Folder {
    fs::path path = fs::temp_directory_path() / ("wizzwar_launcher_ü " + std::to_string(std::random_device{}()));
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
};
using Files = std::vector<std::pair<std::string, std::string>>; // name, content. A name with / at the end is a folder

std::string zip(const Files& files) {
    mz_zip_archive z{};
    REQUIRE(mz_zip_writer_init_heap(&z, 0, 0));
    for (auto [n, c] : files) {
        if (n[0] == '/') n[0] = '@'; // miniz does not write such names. They are put in below
        REQUIRE(mz_zip_writer_add_mem(&z, n.c_str(), c.data(), c.size(), MZ_BEST_SPEED));
    }
    void* p = nullptr;
    size_t n = 0;
    REQUIRE(mz_zip_writer_finalize_heap_archive(&z, &p, &n));
    std::string s(static_cast<char*>(p), n);
    mz_zip_writer_end(&z);
    mz_free(p);
    for (const auto& f : files)
        if (f.first[0] == '/')
            for (size_t at; (at = s.find('@' + f.first.substr(1))) != s.npos;) s[at] = '/';
    return s;
}
std::string tarEntry(const std::string& name, const std::string& content, char kind, const char* mode = "0000644") {
    std::string h(512, '\0');
    auto put = [&](size_t at, const std::string& s) { h.replace(at, s.size(), s); };
    char size[13];
    std::snprintf(size, sizeof size, "%011o", unsigned(content.size()));
    put(0, name), put(100, mode), put(124, size), put(148, "        "), put(257, "ustar  ");
    h[156] = kind;
    unsigned sum = 0;
    for (const char c : h) sum += static_cast<unsigned char>(c);
    char text[8];
    std::snprintf(text, sizeof text, "%06o", sum);
    put(148, std::string(text, 7));
    return h + content + std::string((512 - content.size() % 512) % 512, '\0');
}
std::string gzip(const std::string& data) {
    size_t n = 0;
    void* p = tdefl_compress_mem_to_heap(data.data(), data.size(), &n, TDEFL_DEFAULT_MAX_PROBES);
    std::string s("\x1f\x8b\x08\0\0\0\0\0\0\x03", 10);
    s.append(static_cast<char*>(p), n);
    mz_free(p);
    for (const unsigned v : {unsigned(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(data.data()), data.size())), unsigned(data.size())})
        for (int i = 0; i < 4; ++i) s += char(v >> (i * 8));
    return s;
}
std::string tar(const Files& files) {
    std::string t;
    for (const auto& [n, c] : files) {
        if (n.size() > 99) t += tarEntry("././@LongLink", n + '\0', 'L');
        t += tarEntry(n.substr(0, 99), c, n.back() == '/' ? '5' : '0', n.ends_with("/wizzwar") ? "0000755" : "0000644");
    }
    return gzip(t + std::string(1024, '\0'));
}
#ifdef _WIN32
const std::string kProgram = "wizzwar.exe";
#else
const std::string kProgram = "wizzwar";
#endif

// A small game: version V with the given content of its files
Files gameFiles(const std::string& v, const std::string& bots, const std::string& extra = {}) {
    const std::string top = "wizzwar-" + v + "/";
    Files f = {{top, ""}, {top + kProgram, "program " + v}, {top + "data/", ""}, {top + "data/balance/bots.json", bots}, {top + "data/balance/match.json", "match"}, {top + "data/maps/span.json", "span"}, {top + "shaders/a.spv", "shader " + v}};
    if (!extra.empty()) f.push_back({top + extra, "extra " + v});
    return f;
}
Release release(const std::string& v, const std::string& package) { return {*parseVersion(v), "https://example/" + v, package.size(), sha256(package), "- news of " + v}; }

struct Installation : Folder {
    Game game{path};
    void install(const std::string& v, const std::string& bots, bool repair = false, const std::string& extra = {}) {
        const std::string p = tar(gameFiles(v, bots, extra));
        last = game.install(release(v, p), p, repair);
    }
    Game::Result last;
    std::string read(const std::string& f) const {
        const fs::path p = game.folder() / fromUtf8(f);
        return fs::exists(p) ? wz::readTextFile(p) : "-";
    }
    void write(const std::string& f, const std::string& s) const {
        fs::create_directories((game.folder() / fromUtf8(f)).parent_path());
        writeFile(game.folder() / fromUtf8(f), s);
    }
    std::string version() const { return game.installed() ? toText(game.installed()->version) : "-"; }
};
std::string all(const std::vector<std::string>& v) {
    std::string s;
    for (const auto& x : v) s += x + ";";
    return s;
}
template <class F> std::string error(F&& f) {
    try {
        f();
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}
} // namespace

TEST(launcher_versions) {
    CHECK(parseVersion("v2.6.0") == (Version{2, 6, 0}));
    CHECK(parseVersion("10.0.12") == (Version{10, 0, 12}));
    for (const char* s : {"", "v", "2.6", "2.6.0-beta", "2..0", "2.6.0.1", "-1.0.0", "a.b.c", "2.6.99999999999"}) CHECK(!parseVersion(s));
    CHECK(*parseVersion("2.10.0") > *parseVersion("2.9.9"));
    CHECK(*parseVersion("2.1.0") < *parseVersion("2.6.0"));
    CHECK(toText({2, 6, 1}) == "2.6.1");
}
TEST(launcher_checksum) {
    CHECK(sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
TEST(launcher_reads_the_answer_of_github) {
    const std::string a = R"({"tag_name":"v2.6.0","body":"text","assets":[
        {"name":"wizzwar-launcher-windows-x64.zip","size":1,"browser_download_url":"wrong"},
        {"name":"wizzwar-2.6.0-windows-x64.zip","state":"uploaded","size":12,"digest":"sha256:abcd","browser_download_url":"https://w"},
        {"name":"wizzwar-2.6.0-linux-x64.tar.gz","state":"starter","size":13,"digest":null,"browser_download_url":"https://l"}]})";
    const Release w = parseRelease(a, "windows-x64.zip"), l = parseRelease(a, "linux-x64.tar.gz");
    CHECK(w.version == (Version{2, 6, 0}) && w.url == "https://w" && w.size == 12 && w.sha256 == "abcd" && w.notes == "text");
    CHECK(l.url.empty()); // still being uploaded
    CHECK(parseRelease(R"({"tag_name":"v1.0.0","body":null})").url.empty());
    CHECK(!error([] { parseRelease("<html>"); }).empty());
    CHECK(!error([] { parseRelease(R"({"message":"Not Found"})"); }).empty());
}
TEST(launcher_shows_the_notes) {
    const auto n = readNotes("## What's new\r\n\r\nBig *news* today.\r\n\r\n**Bots**\r\n- **They notice.** With `a*b` and [more](docs/x.md) \r\n  - inside 2 * 3\r\n| a | b |\r\n### Maps\r\ntext\r\n## Download\r\n- hidden\r\n");
    REQUIRE(n.size() == 6);
    CHECK(n[0].kind == NoteLine::Text && n[0].text() == "Big news today.");
    CHECK(n[1].kind == NoteLine::Heading && n[1].text() == "Bots");
    CHECK(n[2].kind == NoteLine::Bullet && n[2].depth == 0 && n[2].pieces.size() == 2 && n[2].pieces[0].strong && n[2].text() == "They notice. With a*b and more");
    CHECK(n[3].depth == 1 && n[3].text() == "inside 2 * 3");
    CHECK(n[4].kind == NoteLine::Heading && n[4].text() == "Maps");
    for (const char* s : {"", "[", "[a](", "**", "`", "*", "#", "- ", "\\"}) readNotes(s); // half of everything
}
TEST(launcher_unpacks_both_kinds) {
    const std::string deep = "a folder/ü/" + std::string(120, 'x') + ".json";
    std::string large;
    for (int i = 0; i < 100000; ++i) large += std::to_string(i * 7919);
    const Files files = {{"top/", ""}, {"top/wizzwar", "program"}, {"top/data/", ""}, {"top/data/large", large}, {"top/" + deep, "deep"}, {"top/empty", ""}};
    for (const std::string& p : {zip(files), tar(files)}) {
        Folder f;
        std::uint64_t done = 0, total = 0;
        const FileList l = unpack(p, f.path / "x", [&](std::uint64_t d, std::uint64_t t) {
            CHECK(d >= done && d <= t);
            done = d, total = t;
        });
        CHECK(done == total && total == p.size());
        CHECK(l.size() == 4);
        CHECK(l.at("data/large") == (FileInfo{large.size(), sha256(large)}));
        CHECK(wz::readTextFile(f.path / "x/data/large") == large);
        CHECK(wz::readTextFile(f.path / "x" / fromUtf8(deep)) == "deep");
        CHECK(fs::file_size(f.path / "x/empty") == 0);
#ifndef _WIN32
        if (p[0] != 'P') CHECK((fs::status(f.path / "x/wizzwar").permissions() & fs::perms::owner_exec) != fs::perms::none);
        CHECK((fs::status(f.path / "x/data/large").permissions() & fs::perms::owner_exec) == fs::perms::none);
#endif
    }
}
TEST(launcher_refuses_bad_packages) {
    Folder f;
    auto fails = [&](const std::string& p) { return !error([&] { unpack(p, f.path / "in/x"); }).empty(); };
    for (const char* name : {"top/../../out", "../out", "/out", "top//out", "top/./out", "top/a\\..\\out", "top/C:out", "other/out", "out", "top/a\nb"}) {
        CHECK(fails(zip({{"top/a", "a"}, {name, "bad"}})));
        CHECK(fails(tar({{"top/a", "a"}, {name, "bad"}})));
    }
    CHECK(!fs::exists(f.path / "out") && !fs::exists(f.path / "in/out"));
    CHECK(fails(gzip(tarEntry("top/link", "", '2') + std::string(1024, '\0'))));
    CHECK(fails(gzip(tarEntry("top/link", "", '1') + std::string(1024, '\0'))));
    for (const std::string& p : {zip(gameFiles("1.0.0", "b")), tar(gameFiles("1.0.0", "b"))}) {
        CHECK(!fails(p));
        for (size_t n : {size_t(0), size_t(1), size_t(10), size_t(20), p.size() / 2, p.size() - 1}) CHECK(fails(p.substr(0, n)));
    }
    std::mt19937 rng(5); // nothing may crash, whatever is in it
    for (const std::string& p : {zip(gameFiles("1.0.0", "b")), tar(gameFiles("1.0.0", "b"))})
        for (int i = 0; i < 300; ++i) {
            std::string q = p;
            for (int k = 0; k < 3; ++k) q[rng() % q.size()] = char(rng());
            fails(q);
        }
}
TEST(launcher_updates_and_keeps_what_is_the_players) {
    Installation i;
    i.install("1.0.0", "bots 1", false, "data/maps/old.json");
    CHECK(i.version() == "1.0.0" && i.read(kProgram) == "program 1.0.0" && i.game.check().empty());
    i.write("data/maps/mine ü.json", "my map");
    i.write("matches/one.json", "match");
    i.write("records/nights.json", "best");
    i.write("my-server.json", "server");
    i.write("data/balance/bots.json", "my bots");
    i.write("shaders/a.spv", "broken");
    fs::remove(i.game.folder() / "data/balance/match.json");
    const auto d = i.game.check();
    REQUIRE(d.size() == 3); // what was added is not a difference
    CHECK(d[0].file == "data/balance/bots.json" && !d[0].missing && d[1].file == "data/balance/match.json" && d[1].missing && d[2].file == "shaders/a.spv");

    i.install("1.1.0", "bots 2");
    CHECK(i.version() == "1.1.0" && i.read(kProgram) == "program 1.1.0" && i.read("shaders/a.spv") == "shader 1.1.0" && i.read("data/balance/match.json") == "match");
    CHECK(i.read("data/maps/mine ü.json") == "my map" && i.read("matches/one.json") == "match" && i.read("records/nights.json") == "best" && i.read("my-server.json") == "server");
    CHECK(i.read("data/balance/bots.json") == "my bots");
    CHECK(all(i.last.kept) == "data/balance/bots.json;" && i.last.setAside.empty());
    CHECK(i.read("data/maps/old.json") == "-"); // came with the old one, and nobody has changed it
    CHECK(!fs::exists(i.path / "game.old") && !fs::exists(i.path / "game.new"));

    i.install("1.2.0", "bots 3"); // and the next time again
    CHECK(i.read("data/balance/bots.json") == "my bots" && i.last.kept.size() == 1);
    i.install("1.3.0", "my bots"); // now it is the same as the original
    CHECK(i.last.kept.empty() && i.game.check().empty());
}
TEST(launcher_repairs) {
    Installation i;
    i.install("1.0.0", "bots 1");
    i.write("data/balance/bots.json", "my bots");
    i.write("data/maps/mine.json", "my map");
    i.write(kProgram, "damaged");
    for (int n = 1; n < 3; ++n) {
        i.install("1.0.0", "bots 1", true);
        CHECK(i.game.check().empty() && i.read("data/balance/bots.json") == "bots 1" && i.read(kProgram) == "program 1.0.0" && i.read("data/maps/mine.json") == "my map");
        REQUIRE(all(i.last.setAside) == "data/balance/bots.json;"); // not the program
        CHECK(i.last.aside == i.path / "my changes" / (n == 1 ? "1.0.0" : "1.0.0 (2)"));
        CHECK(wz::readTextFile(i.last.aside / "data/balance/bots.json") == "my bots");
        i.write("data/balance/bots.json", "my bots");
    }
    // Without the list nobody knows what is changed: the new files win, what is the player's stays
    writeFile(i.game.folder() / "installed.json", "{ nonsense");
    CHECK(i.version() == "-");
    i.install("1.1.0", "bots 2");
    CHECK(i.read("data/balance/bots.json") == "bots 2" && i.read("data/maps/mine.json") == "my map" && i.last.setAside.size() == 1);
}
TEST(launcher_an_own_file_in_the_way_of_a_new_folder) {
    Installation i;
    i.install("1.0.0", "bots 1");
    i.write("data/new", "mine");           // the next version has a folder with this name
    i.write("data/other/file.json", "mine"); // and here a file where I have a folder
    i.install("1.1.0", "bots 2", false, "data/new/a.json");
    CHECK(i.version() == "1.1.0" && i.read("data/new/a.json") == "extra 1.1.0" && all(i.last.setAside) == "data/new;");
    i.install("1.2.0", "bots 2", false, "data/other");
    CHECK(i.version() == "1.2.0" && i.read("data/other") == "extra 1.2.0" && all(i.last.setAside) == "data/other/file.json;");
}
TEST(launcher_survives_interruptions) {
    for (const std::string step : {"unpack", "keep", "list", "replace", "between", "clean"}) {
        Installation i;
        i.install("1.0.0", "bots 1");
        i.write("data/maps/mine.json", "my map");
        i.game.before = [&](const char* s) {
            if (s == step) throw std::runtime_error("power cut");
        };
        CHECK(error([&] { i.install("1.1.0", "bots 2"); }) == "power cut");
        Game next(i.path); // the next start
        next.recover();
        REQUIRE(next.installed().has_value());
        CHECK(toText(next.installed()->version) == (step == "between" || step == "clean" ? "1.1.0" : "1.0.0"));
        CHECK(next.check().empty() && i.read("data/maps/mine.json") == "my map");
        CHECK(!fs::exists(i.path / "game.old") && !fs::exists(i.path / "game.new"));
        i.game.before = {};
        i.install("1.1.0", "bots 2");
        CHECK(i.version() == "1.1.0" && i.read("data/maps/mine.json") == "my map");
    }
    Installation i; // half of the new one, and nothing else but the old one
    i.install("1.0.0", "bots 1");
    fs::rename(i.path / "game", i.path / "game.old");
    fs::create_directories(i.path / "game.new");
    i.game.recover();
    CHECK(i.version() == "1.0.0");
}
TEST(launcher_a_bad_download_changes_nothing) {
    Installation i;
    i.install("1.0.0", "bots 1");
    const std::string p = tar(gameFiles("1.1.0", "bots 2"));
    std::string q = p;
    q[q.size() / 2] ^= 1;
    CHECK(error([&] { i.game.install(release("1.1.0", p), q, false); }).find("damaged") != std::string::npos);
    CHECK(error([&] { i.game.install(release("1.1.0", p), p.substr(1), false); }).find("not complete") != std::string::npos);
    const std::string empty = tar({{"top/readme", "x"}});
    CHECK(error([&] { i.game.install(release("1.1.0", empty), empty, false); }).find("the game is not in it") != std::string::npos);
    CHECK(i.version() == "1.0.0" && i.game.check().empty());
}

namespace {
// GitHub without a network
struct Internet {
    std::map<std::string, std::string> packages; // by version
    std::string latest;
    bool on = true, running = false;
    int status = 200, downloads = 0;
    std::function<void()> during;

    Answer answer(const std::string& url, const std::function<void(std::uint64_t)>& got) {
        if (!on) throw NoConnection("no network");
        if (status != 200) return {status, "{}"};
        const std::string v = url.ends_with("/latest") ? latest : url.substr(url.find_last_of("/v") + 1);
        if (url.starts_with("get/")) {
            ++downloads;
            if (during) during();
            got(packages.at(v).size() / 2), got(packages.at(v).size());
            return {200, packages.at(v)};
        }
        if (!v.empty() && !packages.contains(v) && url.find("/tags/") != std::string::npos) return {404, "{}"};
        nlohmann::json j = {{"tag_name", "v" + v}, {"body", "- news of " + v}, {"assets", nlohmann::json::array()}};
        if (packages.contains(v))
            j["assets"].push_back({{"name", "wizzwar-" + v + "-" + kSystem}, {"size", packages[v].size()}, {"digest", "sha256:" + sha256(packages[v])}, {"browser_download_url", "get/" + v}});
        return {200, j.dump()};
    }
    void add(const std::string& v, const std::string& bots) { packages[v] = tar(gameFiles(v, bots)), latest = v; }
};
struct Launched : Folder {
    Internet net;
    std::unique_ptr<Updater> u;
    void start() {
        u.reset();
        u = std::make_unique<Updater>(path, "api", [this](const std::string& url, std::uint64_t, const std::function<void(std::uint64_t)>& got) { return net.answer(url, got); }, [this](const fs::path&) { return net.running; });
    }
    State wait() {
        for (int i = 0; i < 1000 && u->state().busy(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return u->state();
    }
    State update() { return u->update(), wait(); }
    Launched() { start(); }
};
std::string text(const std::optional<Version>& v) { return v ? toText(*v) : "-"; }
} // namespace

TEST(launcher_from_the_first_start_to_a_repair) {
    Launched l;
    l.net.on = false;
    State s = l.update();
    CHECK(s.kind == State::Offline && !s.canPlay());
    l.net.on = true, l.net.add("1.0.0", "bots 1");
    s = l.update();
    CHECK(s.kind == State::Ready && s.canPlay() && text(s.version) == "1.0.0" && s.notes == "- news of 1.0.0" && s.message == "Wizzwar 1.0.0 is installed.");
    s = l.update();
    CHECK(s.kind == State::Ready && l.net.downloads == 1); // nothing to do
    l.net.add("1.1.0", "bots 2");
    writeFile(l.path / "game/data/balance/bots.json", "my bots");
    l.start();
    s = l.update();
    CHECK(text(s.version) == "1.1.0" && s.message == "Updated to 1.1.0." && s.more.starts_with("1 file that you changed is still in use") && s.notes == "- news of 1.1.0");
    l.net.latest = "1.0.0"; // an old one, published again
    s = l.update();
    CHECK(s.kind == State::Ready && text(s.version) == "1.1.0" && s.notes == "- news of 1.1.0" && l.net.downloads == 2);
    l.net.on = false;
    l.start();
    s = l.update();
    CHECK(s.kind == State::Offline && s.canPlay() && text(s.version) == "1.1.0" && s.notes == "- news of 1.1.0");

    l.u->check();
    s = l.wait();
    REQUIRE(s.kind == State::Different && s.differences.size() == 1);
    l.u->enough();
    CHECK(l.u->state().kind == State::Ready);
    l.u->repair();
    CHECK(l.wait().kind == State::Offline);
    l.net.on = true; // the newest is 1.0.0, but this one is repaired with its own version
    l.u->repair();
    s = l.wait();
    CHECK(s.kind == State::Ready && text(s.version) == "1.1.0" && s.message == "Wizzwar 1.1.0 is repaired." && s.more.find("my changes") != std::string::npos);
    CHECK(wz::readTextFile(l.path / "game/data/balance/bots.json") == "bots 2");
    l.u->check();
    CHECK(l.wait().kind == State::Ready);
    CHECK(l.u->state().message == "All 5 files are as they should be.");
}
TEST(launcher_when_something_is_in_the_way) {
    Launched l;
    l.net.add("1.0.0", "bots 1");
    l.update();
    l.net.add("1.1.0", "bots 2");
    l.net.running = true;
    State s = l.update();
    CHECK(s.kind == State::Failed && s.canPlay() && text(s.version) == "1.0.0" && s.message.find("still running") != std::string::npos);
    l.net.running = false;
    s = l.update();
    CHECK(text(s.version) == "1.1.0" && l.net.downloads == 2); // not downloaded again
    l.net.latest = "1.2.0"; // without a package
    s = l.update();
    CHECK(s.kind == State::Ready && s.canPlay() && s.message.find("not yet for your computer") != std::string::npos);
    l.net.status = 403;
    s = l.update();
    CHECK(s.kind == State::Offline && s.canPlay() && s.more.find("within an hour") != std::string::npos);
    l.net.status = 200, l.net.add("1.3.0", "bots 3");
    l.net.during = [&] { throw std::runtime_error("the cable"); };
    s = l.update();
    CHECK(s.kind == State::Failed && s.message == "The cable." && text(s.version) == "1.1.0");
    // Closed in the middle of a download
    std::atomic<bool> begun = false;
    l.net.during = [&] { begun = true, std::this_thread::sleep_for(std::chrono::milliseconds(100)); };
    l.u->update();
    while (!begun) std::this_thread::yield();
    l.net.during = {};
    l.start();
    CHECK(text(l.u->game().installed()->version) == "1.1.0");
    CHECK(text(l.update().version) == "1.3.0");
}
TEST(launcher_only_one_at_a_time) {
    Folder f;
    auto a = Lock::take(f.path);
    CHECK(a && !Lock::take(f.path));
    a.reset();
    CHECK(Lock::take(f.path));
}
TEST(launcher_menu_entry) {
    const std::string e = menuEntry("/home/a b/50%/$x`y\"z\\/wizzwar-launcher");
    CHECK(e.find("Exec=\"/home/a b/50%%/\\\\$x\\\\`y\\\\\"z\\\\\\\\/wizzwar-launcher\"\n") != std::string::npos);
}
