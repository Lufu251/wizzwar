#include "install.hpp"
#include "json_util.hpp"
#include "sha256.hpp"
#include <format>
#include <thread>

namespace wz::launcher {
namespace fs = std::filesystem;

static constexpr const char* kList = "installed.json";
static bool mayBeChanged(const std::string& file) { return file.starts_with("data/"); } // docs/modding.md invites to it. Anywhere else a difference is damage

fs::path Game::program() const {
#ifdef _WIN32
    return folder() / "wizzwar.exe";
#else
    return folder() / "wizzwar";
#endif
}

static std::optional<Installed> readList(const fs::path& folder) {
    try {
        const json j = parseJson(readTextFile(folder / kList), kList);
        Installed r;
        const auto v = parseVersion(j.at("version").get<std::string>());
        if (!v) return {};
        r.version = *v;
        r.notes = j.value("notes", "");
        for (const auto& [name, f] : j.at("files").items()) r.files[name] = {f.at("size").get<std::uint64_t>(), f.at("sha256").get<std::string>()};
        return r;
    } catch (const std::exception&) {
        return {};
    }
}
static void writeList(const fs::path& folder, const Release& r, const FileList& files) {
    json j = {{"version", toText(r.version)}, {"notes", r.notes}, {"files", json::object()}};
    for (const auto& [name, f] : files) j["files"][name] = {{"size", f.size}, {"sha256", f.sha256}};
    writeFile(folder / kList, j.dump(1, ' ', false, json::error_handler_t::replace) + "\n");
}
std::optional<Installed> Game::installed() const { return readList(folder()); }

static std::optional<FileInfo> look(const fs::path& f) { // nothing: there is no such file
    std::error_code ec;
    if (!fs::is_regular_file(f, ec)) return {};
    std::string content;
    try {
        content = readTextFile(f);
    } catch (const std::exception&) {
        return FileInfo{0, "unreadable"};
    }
    return FileInfo{content.size(), sha256(content)};
}

// Windows refuses this for a moment while a virus scanner looks at new files
static void renameSoon(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    for (int i = 0; i < 40; ++i) {
        fs::rename(from, to, ec);
        if (!ec) return;
#ifndef _WIN32
        break;
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    throw std::runtime_error("cannot replace the folder " + toUtf8(from) + ". Close Wizzwar and every window that shows this folder, then try again.");
}
static void removeAll(const fs::path& p) {
    std::error_code ec;
    fs::remove_all(p, ec); // what is left goes the next time
}

void Game::recover() {
    const fs::path now = folder(), next = m_root / "game.new", old = m_root / "game.old";
    std::error_code ec;
    if (!fs::exists(now, ec)) {
        if (readList(next)) renameSoon(next, now);
        else if (fs::exists(old, ec)) renameSoon(old, now);
    }
    removeAll(next);
    if (fs::exists(now, ec)) removeAll(old);
}

std::vector<Game::Difference> Game::check(const Progress& progress) const {
    std::vector<Difference> all;
    const auto have = installed();
    if (!have) return all;
    std::uint64_t done = 0, total = 0;
    for (const auto& [name, f] : have->files) total += f.size;
    for (const auto& [name, f] : have->files) {
        const auto is = look(folder() / fromUtf8(name));
        if (!is) all.push_back({name, true});
        else if (*is != f) all.push_back({name, false});
        if (progress) progress(done += f.size, total);
    }
    return all;
}

Game::Result Game::install(const Release& release, std::string_view package, bool repair, const Progress& progress) {
    auto step = [&](const char* s) {
        if (before) before(s);
    };
    if (release.size && package.size() != release.size) throw std::runtime_error("the download is not complete. Please try again.");
    if (!release.sha256.empty() && sha256(package) != release.sha256) throw std::runtime_error("the download is damaged. Please try again.");

    const fs::path now = folder(), next = m_root / "game.new", old = m_root / "game.old";
    std::error_code ec;
    fs::remove_all(next, ec);
    step("unpack");
    const FileList files = unpack(package, next, progress);
    if (!files.contains(toUtf8(program().filename()))) throw std::runtime_error("the package is damaged: the game is not in it");

    step("keep");
    Result r;
    if (fs::exists(now)) {
        const auto had = readList(now); // nothing: a folder of unknown origin. Then only what is new to the release stays
        auto setAside = [&](const std::string& name) {
            if (r.aside.empty()) {
                const std::string base = had ? toText(had->version) : "unknown version";
                r.aside = m_root / "my changes" / base;
                for (int i = 2; fs::exists(r.aside); ++i) r.aside = m_root / "my changes" / std::format("{} ({})", base, i);
            }
            const fs::path to = r.aside / fromUtf8(name);
            fs::create_directories(to.parent_path());
            fs::copy_file(now / fromUtf8(name), to, fs::copy_options::overwrite_existing);
            r.setAside.push_back(name);
        };
        for (const auto& e : fs::recursive_directory_iterator(now)) {
            const std::string name = toUtf8(e.path().lexically_relative(now));
            const fs::path to = next / fromUtf8(name);
            if (name == kList) continue;
            if (e.is_symlink()) { // somebody has their own maps elsewhere
                if (!fs::exists(fs::symlink_status(to))) fs::create_directories(to.parent_path()), fs::copy_symlink(e.path(), to);
                continue;
            }
            if (!e.is_regular_file()) continue;
            const auto original = had ? had->files.find(name) : FileList::const_iterator();
            const bool came = had && original != had->files.end(), comes = files.contains(name);
            if (came || comes) {
                if (!mayBeChanged(name)) continue; // the program and what belongs to it
                const auto is = look(e.path());
                if ((came && *is == original->second) || (comes && *is == files.at(name))) continue; // nobody has changed it
                if (repair || !had) {
                    setAside(name);
                    continue;
                }
                r.kept.push_back(name);
            }
            // It stays. Where the new version has a folder in its place, or the other way round, it cannot
            fs::create_directories(to.parent_path(), ec);
            if (ec || fs::is_directory(to)) {
                if (came || comes) r.kept.pop_back();
                setAside(name);
                continue;
            }
            fs::copy_file(e.path(), to, fs::copy_options::overwrite_existing);
            fs::last_write_time(to, e.last_write_time(), ec);
        }
    }
    std::sort(r.kept.begin(), r.kept.end());
    std::sort(r.setAside.begin(), r.setAside.end());
    step("list");
    writeList(next, release, files);

    step("replace");
    removeAll(old);
    if (fs::exists(now)) renameSoon(now, old);
    step("between");
    try {
        renameSoon(next, now);
    } catch (...) {
        if (fs::exists(old)) renameSoon(old, now);
        throw;
    }
    step("clean");
    removeAll(old);
    return r;
}

} // namespace wz::launcher
